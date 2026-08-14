if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifySunbeamsWorldFix.cmake")
endif()
foreach(required_variable IN ITEMS
    SOURCE_UNDER_TEST
    HEADER_UNDER_TEST
    MODEL_UNDER_TEST
    PHASE_UNDER_TEST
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
file(READ "${PHASE_UNDER_TEST}" valid_phase)
file(READ "${LOADER_UNDER_TEST}" valid_loader)

function(expect_rejection name source_variable model_variable phase_variable loader_variable expected)
  set(source_fixture
    "${VALIDATOR_WORK_DIR}/${name}_SunbeamsWorldFix.cpp")
  set(model_fixture
    "${VALIDATOR_WORK_DIR}/${name}_SunbeamsProjectionModel.h")
  set(phase_fixture
    "${VALIDATOR_WORK_DIR}/${name}_SunbeamsProjectionPhase.h")
  set(loader_fixture
    "${VALIDATOR_WORK_DIR}/${name}_PluginMain.cpp")
  file(WRITE "${source_fixture}" "${${source_variable}}")
  file(WRITE "${model_fixture}" "${${model_variable}}")
  file(WRITE "${phase_fixture}" "${${phase_variable}}")
  file(WRITE "${loader_fixture}" "${${loader_variable}}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_WORLD_FIX_SOURCE=${source_fixture}"
      "-DSUNBEAMS_WORLD_FIX_HEADER=${HEADER_UNDER_TEST}"
      "-DSUNBEAMS_PROJECTION_MODEL_HEADER=${model_fixture}"
      "-DSUNBEAMS_PROJECTION_PHASE_HEADER=${phase_fixture}"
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
  valid_phase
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
  valid_phase
  valid_loader
  "writerTarget' is absent")

string(REPLACE
  "minimumBehindOffset = 1.5f"
  "minimumBehindOffset = 0.0f"
  missing_behind_model
  "${valid_model}")
expect_rejection(
  missing_behind_persistence
  valid_source
  missing_behind_model
  valid_phase
  valid_loader
  "1.5f' is absent")

string(REPLACE
  "direction = input.behindCameraFallbackValid ?"
  "direction = false ?"
  moving_behind_direction_model
  "${valid_model}")
expect_rejection(
  missing_rear_direction_lock
  valid_source
  moving_behind_direction_model
  valid_phase
  valid_loader
  "input.behindCameraFallbackValid ?' is absent")

string(REPLACE
  "std::fabs(clipPosition[3])"
  "clipPosition[3]"
  signed_front_denominator_model
  "${valid_model}")
expect_rejection(
  restored_signed_front_projection
  valid_source
  signed_front_denominator_model
  valid_phase
  valid_loader
  "std::fabs(clipPosition[3]),")

string(REPLACE
  "lastStableDirectionValid = true"
  "lastStableDirectionValid = false"
  missing_stable_direction_source
  "${valid_source}")
expect_rejection(
  missing_stable_direction_publication
  missing_stable_direction_source
  valid_model
  valid_phase
  valid_loader
  "lastStableDirectionValid = true' is absent")

string(REPLACE
  "captureSunbeamsProjectionEyes(input.eyes)"
  "false"
  missing_stereo_source
  "${valid_source}")
expect_rejection(
  missing_stereo_projection
  missing_stereo_source
  valid_model
  valid_phase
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
  valid_phase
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
  valid_phase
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
  valid_phase
  aborting_loader
  "identity rejection must not abort")

string(REPLACE
  "0x05B043B8"
  "0x05B043B9"
  wrong_camera_owner_source
  "${valid_source}")
expect_rejection(
  wrong_camera_owner
  wrong_camera_owner_source
  valid_model
  valid_phase
  valid_loader
  "0x05B043B8' is absent")

string(REPLACE
  ".sourceBehindCamera = rearDirectionLocked"
  ".sourceBehindCamera = false"
  missing_native_phase_source
  "${valid_source}")
expect_rejection(
  missing_native_phase
  missing_native_phase_source
  valid_model
  valid_phase
  valid_loader
  ".sourceBehindCamera =")

string(REPLACE
  "frontReleaseObservationCount = 3"
  "frontReleaseObservationCount = 1"
  missing_phase_hysteresis
  "${valid_phase}")
expect_rejection(
  missing_phase_hysteresis
  valid_source
  valid_model
  missing_phase_hysteresis
  valid_loader
  "frontReleaseObservationCount = 3' is absent")
