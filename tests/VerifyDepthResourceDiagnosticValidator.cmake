if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyDepthResourceDiagnostic.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR "SOURCE_UNDER_TEST must name DepthResourceDiagnostic.cpp")
endif()
if(NOT DEFINED PATCH_SOURCE OR NOT EXISTS "${PATCH_SOURCE}")
  message(FATAL_ERROR "PATCH_SOURCE must name ExecutableCallPatch.cpp")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
string(REPLACE
  "runtime::callTargets(captureCallsite, commitTarget)"
  "true"
  invalid_source
  "${valid_source}")
if(invalid_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing depth call-target fixture")
endif()

set(unsafe_fixture
  "${VALIDATOR_WORK_DIR}/missing_depth_call_target_gate.cpp")
file(WRITE "${unsafe_fixture}" "${invalid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DDEPTH_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  OUTPUT_VARIABLE validator_output
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "callTargets(captureCallsite, commitTarget)"
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Depth-resource validator did not specifically reject removal of the exact call-target gate")
endif()
