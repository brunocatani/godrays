if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR
    "VALIDATOR must name VerifyGodraysDataDiagnostic.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR
    "SOURCE_UNDER_TEST must name GodraysDataDiagnostic.cpp")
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
  "runtime::matchesProcessBytes("
  "removedIdentityGate("
  invalid_identity_source
  "${valid_source}")
if(invalid_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing Godrays-data identity fixture")
endif()
set(unsafe_identity_fixture
  "${VALIDATOR_WORK_DIR}/missing_godrays_data_identity.cpp")
file(WRITE "${unsafe_identity_fixture}" "${invalid_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DGODRAYS_DATA_DIAGNOSTIC_SOURCE=${unsafe_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE identity_validator_result
  OUTPUT_VARIABLE identity_validator_output
  ERROR_VARIABLE identity_validator_error)
string(FIND "${identity_validator_error}"
  "runtime::matchesProcessBytes("
  expected_identity_rejection_at)
if(identity_validator_result EQUAL 0 OR
    expected_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Godrays-data validator did not specifically reject removal of the executable identity gate")
endif()

string(REPLACE
  "weatherGodraysSlotsOffset = 0xE38"
  "weatherGodraysSlotsOffset = 0xE40"
  invalid_weather_offset_source
  "${valid_source}")
if(invalid_weather_offset_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong weather Godrays offset fixture")
endif()
set(unsafe_weather_offset_fixture
  "${VALIDATOR_WORK_DIR}/wrong_weather_godrays_offset.cpp")
file(WRITE
  "${unsafe_weather_offset_fixture}"
  "${invalid_weather_offset_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DGODRAYS_DATA_DIAGNOSTIC_SOURCE=${unsafe_weather_offset_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE offset_validator_result
  OUTPUT_VARIABLE offset_validator_output
  ERROR_VARIABLE offset_validator_error)
string(FIND "${offset_validator_error}"
  "weatherGodraysSlotsOffset"
  expected_offset_rejection_at)
if(offset_validator_result EQUAL 0 OR
    expected_offset_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Godrays-data validator did not specifically reject the wrong weather Godrays offset")
endif()

string(REPLACE
  "{ 3, 4, 0, 5, 1 }"
  "{ 3, 0, 4, 5, 1 }"
  invalid_time_slots_source
  "${valid_source}")
if(invalid_time_slots_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong sunrise-slot sequence fixture")
endif()
set(unsafe_time_slots_fixture
  "${VALIDATOR_WORK_DIR}/wrong_sunrise_slot_sequence.cpp")
file(WRITE
  "${unsafe_time_slots_fixture}"
  "${invalid_time_slots_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DGODRAYS_DATA_DIAGNOSTIC_SOURCE=${unsafe_time_slots_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE time_slots_validator_result
  OUTPUT_VARIABLE time_slots_validator_output
  ERROR_VARIABLE time_slots_validator_error)
string(FIND "${time_slots_validator_error}"
  "{ 3, 4, 0, 5, 1 }"
  expected_time_slots_rejection_at)
if(time_slots_validator_result EQUAL 0 OR
    expected_time_slots_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Godrays-data validator did not specifically reject the wrong sunrise-slot sequence")
endif()
