if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyStereoDiagnostic.cmake")
endif()
if(NOT DEFINED GUARD_SOURCE OR NOT EXISTS "${GUARD_SOURCE}")
  message(FATAL_ERROR "GUARD_SOURCE must name D3D11StateGuard.cpp")
endif()
if(NOT DEFINED DIAGNOSTIC_SOURCE OR NOT EXISTS "${DIAGNOSTIC_SOURCE}")
  message(FATAL_ERROR "DIAGNOSTIC_SOURCE must name StereoDiagnosticCompositor.cpp")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${DIAGNOSTIC_SOURCE}" valid_source)
string(REPLACE
  "D3D11StateGuard guard(state.context.Get());"
  "// State restoration deliberately removed by negative fixture."
  invalid_source
  "${valid_source}")
if(invalid_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing D3D11 state-guard fixture")
endif()

set(unsafe_fixture
  "${VALIDATOR_WORK_DIR}/missing_d3d11_state_guard.cpp")
file(WRITE "${unsafe_fixture}" "${invalid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${unsafe_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  OUTPUT_VARIABLE validator_output
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "guard(state.context.Get())"
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject removal of scoped D3D11 state restoration")
endif()
