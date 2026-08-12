if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyGfsdkDescriptors.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR "SOURCE_UNDER_TEST must name GfsdkDescriptors.cpp")
endif()
if(NOT DEFINED HEADER_UNDER_TEST OR NOT EXISTS "${HEADER_UNDER_TEST}")
  message(FATAL_ERROR "HEADER_UNDER_TEST must name GfsdkDescriptors.h")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
string(REPLACE
  "translation[12] = -camera.origin[eye][0]"
  "translation[12] = 0.0f"
  invalid_source
  "${valid_source}")
if(invalid_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing absolute-eye-translation fixture")
endif()

set(invalid_fixture
  "${VALIDATOR_WORK_DIR}/missing_gfsdk_eye_translation.cpp")
file(WRITE "${invalid_fixture}" "${invalid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_DESCRIPTORS_SOURCE=${invalid_fixture}"
    "-DGFSDK_DESCRIPTORS_HEADER=${HEADER_UNDER_TEST}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "-camera.origin[eye][0]"
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "GFSDK descriptor validator did not specifically reject removal of absolute eye translation")
endif()

string(REPLACE
  "constexpr float mediumUnitScale = 0.0001f"
  "constexpr float mediumUnitScale = 1.0f"
  invalid_medium_source
  "${valid_source}")
if(invalid_medium_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the invalid GFSDK medium-unit fixture")
endif()

set(invalid_medium_fixture
  "${VALIDATOR_WORK_DIR}/invalid_gfsdk_medium_unit.cpp")
file(WRITE "${invalid_medium_fixture}" "${invalid_medium_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_DESCRIPTORS_SOURCE=${invalid_medium_fixture}"
    "-DGFSDK_DESCRIPTORS_HEADER=${HEADER_UNDER_TEST}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE medium_validator_result
  ERROR_VARIABLE medium_validator_error)
string(FIND "${medium_validator_error}"
  "mediumUnitScale"
  expected_medium_rejection_at)
if(medium_validator_result EQUAL 0 OR
    expected_medium_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "GFSDK descriptor validator did not specifically reject a changed medium-unit conversion")
endif()

string(REPLACE
  "-1.0f, -1.0f, 0.0f, 1.0f"
  "0.0f, 0.0f, 0.0f, 1.0f"
  invalid_shadow_bias_source
  "${valid_source}")
if(invalid_shadow_bias_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the invalid GFSDK shadow-bias fixture")
endif()

set(invalid_shadow_bias_fixture
  "${VALIDATOR_WORK_DIR}/invalid_gfsdk_shadow_bias.cpp")
file(WRITE
  "${invalid_shadow_bias_fixture}"
  "${invalid_shadow_bias_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_DESCRIPTORS_SOURCE=${invalid_shadow_bias_fixture}"
    "-DGFSDK_DESCRIPTORS_HEADER=${HEADER_UNDER_TEST}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE shadow_bias_validator_result
  ERROR_VARIABLE shadow_bias_validator_error)
string(FIND "${shadow_bias_validator_error}"
  "-1.0f, -1.0f"
  expected_shadow_bias_rejection_at)
if(shadow_bias_validator_result EQUAL 0 OR
    expected_shadow_bias_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "GFSDK descriptor validator did not specifically reject a changed shadow-bias inverse")
endif()
