if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR
    "VALIDATOR must name VerifySunbeamsDrawDiagnostic.cmake")
endif()
foreach(required_variable IN ITEMS
    SOURCE_UNDER_TEST
    HEADER_UNDER_TEST
    HOOK_UNDER_TEST
    FIX_SOURCE_UNDER_TEST
    FIX_HEADER_UNDER_TEST
    DEPTH_SOURCE_UNDER_TEST
    DEPTH_HEADER_UNDER_TEST
    CAMERA_UNDER_TEST
    VALIDATOR_WORK_DIR)
  if(NOT DEFINED ${required_variable})
    message(FATAL_ERROR "${required_variable} is required")
  endif()
endforeach()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
file(READ "${HOOK_UNDER_TEST}" valid_hook)
file(READ "${FIX_SOURCE_UNDER_TEST}" valid_fix)
file(READ "${DEPTH_SOURCE_UNDER_TEST}" valid_depth)

function(expect_rejection
    fixture_source
    fixture_hook
    fixture_fix
    fixture_depth
    expected_text
    fixture_name)
  set(source_fixture
    "${VALIDATOR_WORK_DIR}/${fixture_name}_diagnostic.cpp")
  set(hook_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_hook.cpp")
  set(fix_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_fix.cpp")
  set(depth_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_depth.cpp")
  file(WRITE "${source_fixture}" "${fixture_source}")
  file(WRITE "${hook_fixture}" "${fixture_hook}")
  file(WRITE "${fix_fixture}" "${fixture_fix}")
  file(WRITE "${depth_fixture}" "${fixture_depth}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_DRAW_DIAGNOSTIC_SOURCE=${source_fixture}"
      "-DSUNBEAMS_DRAW_DIAGNOSTIC_HEADER=${HEADER_UNDER_TEST}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${hook_fixture}"
      "-DSUNBEAMS_STEREO_FIX_SOURCE=${fix_fixture}"
      "-DSUNBEAMS_STEREO_FIX_HEADER=${FIX_HEADER_UNDER_TEST}"
      "-DDEPTH_RESOURCE_DIAGNOSTIC_SOURCE=${depth_fixture}"
      "-DDEPTH_RESOURCE_DIAGNOSTIC_HEADER=${DEPTH_HEADER_UNDER_TEST}"
      "-DSTEREO_CAMERA_SOURCE=${CAMERA_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "Retained Sunbeams draw validator did not reject ${fixture_name}: ${error}")
  endif()
endfunction()

string(REPLACE
  "isSunbeamsStereoPixelShader(pixelShader.Get())"
  "pixelShader.Get() != nullptr"
  unverified_shader_source
  "${valid_source}")
if(unverified_shader_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct unverified shader fixture")
endif()
expect_rejection(
  "${unverified_shader_source}"
  "${valid_hook}"
  "${valid_fix}"
  "${valid_depth}"
  "Retained Sunbeams exact-draw regression"
  "unverified_shader")

string(REPLACE
  "context->PSGetShaderResources("
  "removedPSGetShaderResources("
  missing_srv_capture_source
  "${valid_source}")
if(missing_srv_capture_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct missing SRV capture fixture")
endif()
expect_rejection(
  "${missing_srv_capture_source}"
  "${valid_hook}"
  "${valid_fix}"
  "${valid_depth}"
  "Retained Sunbeams exact-draw regression"
  "missing_srv_capture")

string(REPLACE
  "observeSunbeamsPixelShaderBinding(context, boundShader)"
  "removedSunbeamsBindingObservation(context, boundShader)"
  missing_binding_hook
  "${valid_hook}")
if(missing_binding_hook STREQUAL valid_hook)
  message(FATAL_ERROR "Could not construct missing binding hook fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${missing_binding_hook}"
  "${valid_fix}"
  "${valid_depth}"
  "Retained Sunbeams draw-hook regression"
  "missing_binding_hook")

string(REPLACE
  "observeSunbeamsPixelShaderTransition(context, boundShader)"
  "removedSunbeamsTransitionObservation(context, boundShader)"
  missing_transition_hook
  "${valid_hook}")
if(missing_transition_hook STREQUAL valid_hook)
  message(FATAL_ERROR "Could not construct missing transition hook fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${missing_transition_hook}"
  "${valid_fix}"
  "${valid_depth}"
  "Retained Sunbeams draw-hook regression"
  "missing_transition_hook")

string(REPLACE
  "observeSunbeamsPixelShaderTransition(context, boundShader)"
  "SUNBEAMS_TRANSITION_PLACEHOLDER(context, boundShader)"
  reordered_transition_hook
  "${valid_hook}")
string(REPLACE
  "observeSunbeamsPixelShaderBinding(context, boundShader)"
  "observeSunbeamsPixelShaderTransition(context, boundShader)"
  reordered_transition_hook
  "${reordered_transition_hook}")
string(REPLACE
  "SUNBEAMS_TRANSITION_PLACEHOLDER(context, boundShader)"
  "observeSunbeamsPixelShaderBinding(context, boundShader)"
  reordered_transition_hook
  "${reordered_transition_hook}")
if(reordered_transition_hook STREQUAL valid_hook)
  message(FATAL_ERROR "Could not construct reordered transition hook fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${reordered_transition_hook}"
  "${valid_fix}"
  "${valid_depth}"
  "Retained Sunbeams transition-order regression"
  "reordered_transition_hook")

string(REPLACE
  "capturePredecessorTransition(context, nextShader)"
  "removedPredecessorTransition(context, nextShader)"
  missing_predecessor_capture_source
  "${valid_source}")
if(missing_predecessor_capture_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct missing predecessor capture fixture")
endif()
expect_rejection(
  "${missing_predecessor_capture_source}"
  "${valid_hook}"
  "${valid_fix}"
  "${valid_depth}"
  "Retained Sunbeams exact-draw regression"
  "missing_predecessor_capture")

string(REPLACE
  "liveCapture.frameEpoch == result.currentEpoch"
  "liveCapture.frameEpoch != 0"
  stale_depth_source
  "${valid_depth}")
if(stale_depth_source STREQUAL valid_depth)
  message(FATAL_ERROR "Could not construct stale depth fixture")
endif()
expect_rejection(
  "${valid_source}"
  "${valid_hook}"
  "${valid_fix}"
  "${stale_depth_source}"
  "Retained Sunbeams current-depth regression"
  "stale_depth")
