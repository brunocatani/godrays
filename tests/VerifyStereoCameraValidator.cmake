if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyStereoCamera.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR "SOURCE_UNDER_TEST must name StereoCamera.cpp")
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
  invalid_source
  "${valid_source}")
if(invalid_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing camera identity fixture")
endif()

set(unsafe_fixture
  "${VALIDATOR_WORK_DIR}/missing_stereo_camera_identity.cpp")
file(WRITE "${unsafe_fixture}" "${invalid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_CAMERA_SOURCE=${unsafe_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  OUTPUT_VARIABLE validator_output
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "matchesProcessBytes("
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo camera validator did not specifically reject removal of the exact upload-identity gate")
endif()
