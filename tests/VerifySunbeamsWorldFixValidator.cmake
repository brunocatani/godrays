if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifySunbeamsWorldFix.cmake")
endif()
foreach(required_variable IN ITEMS
    SOURCE_UNDER_TEST
    HEADER_UNDER_TEST
    MODEL_UNDER_TEST
    CAMERA_UNDER_TEST
    PATCH_SOURCE
    LOADER_UNDER_TEST
    VALIDATOR_WORK_DIR)
  if(NOT DEFINED ${required_variable})
    message(FATAL_ERROR "${required_variable} is required")
  endif()
endforeach()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
file(READ "${MODEL_UNDER_TEST}" valid_model)
file(READ "${LOADER_UNDER_TEST}" valid_loader)

function(expect_rejection name source_variable model_variable loader_variable expected)
  set(source_fixture
    "${VALIDATOR_WORK_DIR}/${name}_SunbeamsWorldFix.cpp")
  set(model_fixture
    "${VALIDATOR_WORK_DIR}/${name}_SunbeamsProjectionModel.h")
  set(loader_fixture
    "${VALIDATOR_WORK_DIR}/${name}_PluginMain.cpp")
  file(WRITE "${source_fixture}" "${${source_variable}}")
  file(WRITE "${model_fixture}" "${${model_variable}}")
  file(WRITE "${loader_fixture}" "${${loader_variable}}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_WORLD_FIX_SOURCE=${source_fixture}"
      "-DSUNBEAMS_WORLD_FIX_HEADER=${HEADER_UNDER_TEST}"
      "-DSUNBEAMS_PROJECTION_MODEL_HEADER=${model_fixture}"
      "-DSTEREO_CAMERA_SOURCE=${CAMERA_UNDER_TEST}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
      "-DLOADER_SOURCE=${loader_fixture}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE validator_result
    ERROR_VARIABLE validator_error)
  string(FIND "${validator_error}" "${expected}" expected_at)
  if(validator_result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "Sunbeams world-fix validator did not specifically reject '${name}'")
  endif()
endfunction()

string(REPLACE
  "sunbeamsWriterRva = 0x00D84FA0"
  "sunbeamsWriterRva = 0x00D84FA1"
  wrong_writer_source
  "${valid_source}")
expect_rejection(
  wrong_writer
  wrong_writer_source
  valid_model
  valid_loader
  "0x00D84FA0' is absent")

string(REPLACE
  "observedBranchTarget == writerTarget"
  "true"
  missing_target_source
  "${valid_source}")
expect_rejection(
  missing_call_target_identity
  missing_target_source
  valid_model
  valid_loader
  "writerTarget' is absent")

string(REPLACE
  "sourceNode + 0xA0"
  "sourceNode + 0x60"
  local_source_transform
  "${valid_source}")
expect_rejection(
  local_source_transform
  local_source_transform
  valid_model
  valid_loader
  "sourceNode +")

string(REPLACE
  "homogeneousDirectionW = 0.0f"
  "homogeneousDirectionW = 1.0f"
  finite_point_model
  "${valid_model}")
expect_rejection(
  finite_point_projection
  valid_source
  finite_point_model
  valid_loader
  "homogeneousDirectionW")

string(REPLACE
  "input.eyes[1].origin[component]) *"
  "input.eyes[0].origin[component]) *"
  single_eye_center_model
  "${valid_model}")
expect_rejection(
  single_eye_center
  valid_source
  single_eye_center_model
  valid_loader
  "input.eyes[1].origin")

string(REPLACE
  "directionalSamplingTag = 16.0f"
  "directionalSamplingTag = 8.0f"
  colliding_directional_tag_model
  "${valid_model}")
expect_rejection(
  colliding_directional_tag
  valid_source
  colliding_directional_tag_model
  valid_loader
  "directionalSamplingTag")

string(REPLACE
  "directionalSamplingThreshold = 14.0f"
  "directionalSamplingThreshold = 8.0f"
  colliding_directional_threshold_model
  "${valid_model}")
expect_rejection(
  colliding_directional_threshold
  valid_source
  colliding_directional_threshold_model
  valid_loader
  "directionalSamplingThreshold")

string(REPLACE
  "result.directionalSampling = true"
  "result.directionalSampling = false"
  missing_directional_mode_model
  "${valid_model}")
expect_rejection(
  missing_directional_mode
  valid_source
  missing_directional_mode_model
  valid_loader
  "result.directionalSampling")

string(REPLACE
  "candidateDotReference < 0.0f"
  "candidateDotReference > 0.0f"
  discontinuous_rear_line_model
  "${valid_model}")
expect_rejection(
  discontinuous_rear_line
  valid_source
  discontinuous_rear_line_model
  valid_loader
  "candidateDotReference")

string(REPLACE
  "sustainedRearReportFrameCount = 60"
  "sustainedRearReportFrameCount = 1"
  immediate_rear_report_source
  "${valid_source}")
expect_rejection(
  immediate_rear_report
  immediate_rear_report_source
  valid_model
  valid_loader
  "sustainedRearReportFrameCount")

set(stale_point_model
  "${valid_model}\n// cameraRelativePosition")
expect_rejection(
  stale_point_path
  valid_source
  stale_point_model
  valid_loader
  "cameraRelativePosition")

string(REPLACE
  "captureSunbeamsProjectionEyes(input.eyes)"
  "false"
  missing_stereo_source
  "${valid_source}")
expect_rejection(
  missing_stereo_projection
  missing_stereo_source
  valid_model
  valid_loader
  "captureSunbeamsProjectionEyes(input.eyes)")

string(REPLACE
  "godrays::render::installSunbeamsWorldFix()"
  "true"
  missing_loader_install
  "${valid_loader}")
expect_rejection(
  missing_loader_install
  valid_source
  valid_model
  missing_loader_install
  "installSunbeamsWorldFix()")

string(REPLACE
  "setSunbeamsStereoFixEnabled(\n            sunbeamsWorldInstalled)"
  "setSunbeamsStereoFixEnabled(true)"
  unconditional_stereo_replacement
  "${valid_loader}")
expect_rejection(
  unconditional_stereo_replacement
  valid_source
  valid_model
  unconditional_stereo_replacement
  "sunbeamsWorldInstalled)' is absent")

string(REPLACE
  "if (!sunbeamsWorldInstalled) {"
  "if (!sunbeamsWorldInstalled) { return false;"
  aborting_loader
  "${valid_loader}")
expect_rejection(
  aborting_loader
  valid_source
  valid_model
  aborting_loader
  "identity rejection must not abort")
