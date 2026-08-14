if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifySunbeamsStereoFix.cmake")
endif()
foreach(required_variable IN ITEMS
    SOURCE_UNDER_TEST
    HEADER_UNDER_TEST
    SHADER_UNDER_TEST
    HOOK_UNDER_TEST
    LOADER_UNDER_TEST
    VALIDATOR_WORK_DIR)
  if(NOT DEFINED ${required_variable})
    message(FATAL_ERROR "${required_variable} is required")
  endif()
endforeach()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
file(READ "${SHADER_UNDER_TEST}" valid_shader)
file(READ "${HOOK_UNDER_TEST}" valid_hook)

function(expect_rejection fixture_source fixture_shader fixture_hook expected_text fixture_name)
  set(fix_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(shader_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  set(hook_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_hook.cpp")
  file(WRITE "${fix_fixture}" "${fixture_source}")
  file(WRITE "${shader_fixture}" "${fixture_shader}")
  file(WRITE "${hook_fixture}" "${fixture_hook}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_STEREO_FIX_SOURCE=${fix_fixture}"
      "-DSUNBEAMS_STEREO_FIX_HEADER=${HEADER_UNDER_TEST}"
      "-DSUNBEAMS_STEREO_SHADER_SOURCE=${shader_fixture}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${hook_fixture}"
      "-DLOADER_SOURCE=${LOADER_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "Retained Sunbeams validator did not reject ${fixture_name}: ${error}")
  endif()
endfunction()

string(REPLACE
  "0x08F64FA7FA0F242A"
  "0x08F64FA7FA0F242B"
  wrong_identity_source
  "${valid_source}")
if(wrong_identity_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct wrong Sunbeams identity fixture")
endif()
expect_rejection(
  "${wrong_identity_source}"
  "${valid_shader}"
  "${valid_hook}"
  "0x08F64FA7FA0F242A"
  "wrong_sunbeams_identity")

string(REPLACE
  "(SunParams.x - eyeLocalX) * 0.5f"
  "(SunParams.x - eyeLocalX)"
  packed_domain_shader
  "${valid_shader}")
if(packed_domain_shader STREQUAL valid_shader)
  message(FATAL_ERROR "Could not construct packed-domain Sunbeams fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${packed_domain_shader}"
  "${valid_hook}"
  "Retained Sunbeams eye-local shader regression"
  "missing_eye_pack_scale")

string(REPLACE
  "(SunParams.x - eyeLocalX) * 0.5f"
  "(saturate(SunParams.x) - eyeLocalX) * 0.5f"
  clamped_offscreen_shader
  "${valid_shader}")
if(clamped_offscreen_shader STREQUAL valid_shader)
  message(FATAL_ERROR "Could not construct clamped off-screen Sunbeams fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${clamped_offscreen_shader}"
  "${valid_hook}"
  "Retained Sunbeams eye-local shader regression"
  "clamped_offscreen_source")

string(REPLACE
  "sampleRay * clippedSampleExtent / 128.0f"
  "sampleRay / 128.0f"
  unclipped_offscreen_shader
  "${valid_shader}")
if(unclipped_offscreen_shader STREQUAL valid_shader)
  message(FATAL_ERROR "Could not construct unclipped off-screen Sunbeams fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${unclipped_offscreen_shader}"
  "${valid_hook}"
  "Retained Sunbeams eye-local shader regression"
  "missing_offscreen_path_clip")

string(REPLACE
  "directionalSampling = SunParams.x > 14.0f"
  "directionalSampling = false"
  missing_directional_branch_shader
  "${valid_shader}")
if(missing_directional_branch_shader STREQUAL valid_shader)
  message(FATAL_ERROR "Could not construct missing directional branch fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${missing_directional_branch_shader}"
  "${valid_hook}"
  "Retained Sunbeams eye-local shader regression"
  "missing_directional_branch")

string(REPLACE
  "sampleRay = packedDirectionalVector *\n            rsqrt(directionalLengthSquared)"
  "sampleRay = float2(\n            (SunParams.x - eyeLocalX) * 0.5f,\n            (1.0f - SunParams.y) - packedUv.y)"
  rear_endpoint_sampling_shader
  "${valid_shader}")
if(rear_endpoint_sampling_shader STREQUAL valid_shader)
  message(FATAL_ERROR "Could not construct rear endpoint sampling fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${rear_endpoint_sampling_shader}"
  "${valid_hook}"
  "Retained Sunbeams eye-local shader regression"
  "rear_endpoint_sampling")

string(REPLACE
  "clamp(sampleUv.x, eyeMinX, eyeMaxX)"
  "sampleUv.x"
  cross_eye_shader
  "${valid_shader}")
if(cross_eye_shader STREQUAL valid_shader)
  message(FATAL_ERROR "Could not construct cross-eye off-screen Sunbeams fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${cross_eye_shader}"
  "${valid_hook}"
  "Retained Sunbeams eye-local shader regression"
  "missing_offscreen_eye_guard")

string(REPLACE
  "if (selection.replacementSelected && FAILED(result))"
  "if (false)"
  missing_fallback_hook
  "${valid_hook}")
if(missing_fallback_hook STREQUAL valid_hook)
  message(FATAL_ERROR "Could not construct missing stock fallback fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${valid_shader}"
  "${missing_fallback_hook}"
  "Retained Sunbeams creation/fallback regression"
  "missing_stock_fallback")
