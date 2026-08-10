if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyStereoDiagnostic.cmake")
endif()
if(NOT DEFINED GUARD_SOURCE OR NOT EXISTS "${GUARD_SOURCE}")
  message(FATAL_ERROR "GUARD_SOURCE must name D3D11StateGuard.cpp")
endif()
if(NOT DEFINED DIAGNOSTIC_SOURCE OR NOT EXISTS "${DIAGNOSTIC_SOURCE}")
  message(FATAL_ERROR "DIAGNOSTIC_SOURCE must name StereoDiagnosticCompositor.cpp")
endif()
if(NOT DEFINED SHADER_SOURCE OR NOT EXISTS "${SHADER_SOURCE}")
  message(FATAL_ERROR "SHADER_SOURCE must name StereoDiagnosticShaders.h")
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
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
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

string(REPLACE
  "acquireQualifiedDFLightShadowResource(candidate)"
  "removedQualifiedDFLightShadowResource(candidate)"
  missing_shadow_acquire_source
  "${valid_source}")
if(missing_shadow_acquire_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing qualified shadow SRV fixture")
endif()
set(missing_shadow_fixture
  "${VALIDATOR_WORK_DIR}/missing_qualified_shadow_resource.cpp")
file(WRITE "${missing_shadow_fixture}" "${missing_shadow_acquire_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_shadow_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE shadow_validator_result
  OUTPUT_VARIABLE shadow_validator_output
  ERROR_VARIABLE shadow_validator_error)
string(FIND "${shadow_validator_error}"
  "acquireQualifiedDFLightShadowResource"
  expected_shadow_rejection_at)
if(shadow_validator_result EQUAL 0 OR expected_shadow_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject removal of qualified shadow SRV acquisition")
endif()

string(REPLACE
  "acquireDFLightShadowProjection(shadowProjection)"
  "removedDFLightShadowProjection(shadowProjection)"
  missing_projection_source
  "${valid_source}")
if(missing_projection_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing live shadow projection fixture")
endif()
set(missing_projection_fixture
  "${VALIDATOR_WORK_DIR}/missing_live_shadow_projection.cpp")
file(WRITE "${missing_projection_fixture}" "${missing_projection_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_projection_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_validator_result
  OUTPUT_VARIABLE projection_validator_output
  ERROR_VARIABLE projection_validator_error)
string(FIND "${projection_validator_error}"
  "acquireDFLightShadowProjection"
  expected_projection_rejection_at)
if(projection_validator_result EQUAL 0 OR
    expected_projection_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject removal of live DFLight projection acquisition")
endif()
