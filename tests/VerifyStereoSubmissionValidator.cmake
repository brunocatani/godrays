if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyStereoSubmission.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR "SOURCE_UNDER_TEST must name StereoSubmission.cpp")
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
  "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
  "false"
  invalid_source
  "${valid_source}")
if(invalid_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing executable-version-gate fixture")
endif()

set(unsafe_fixture
  "${VALIDATOR_WORK_DIR}/missing_stereo_executable_gate.cpp")
file(WRITE "${unsafe_fixture}" "${invalid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_SUBMISSION_SOURCE=${unsafe_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  OUTPUT_VARIABLE validator_output
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "REL::Module::get().version() !="
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo submission validator did not specifically reject removal of the exact FO4VR executable-version gate")
endif()

string(REPLACE
  "captureSubmittedTargetIdentity(texture);"
  "// Submitted-target identity capture deliberately removed."
  missing_target_capture_source
  "${valid_source}")
if(missing_target_capture_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing submitted-target capture fixture")
endif()

set(missing_target_capture_fixture
  "${VALIDATOR_WORK_DIR}/missing_submitted_target_capture.cpp")
file(WRITE "${missing_target_capture_fixture}"
  "${missing_target_capture_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_SUBMISSION_SOURCE=${missing_target_capture_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE target_capture_validator_result
  OUTPUT_VARIABLE target_capture_validator_output
  ERROR_VARIABLE target_capture_validator_error)
string(FIND "${target_capture_validator_error}"
  "captureSubmittedTargetIdentity(texture)"
  expected_target_capture_rejection_at)
if(target_capture_validator_result EQUAL 0 OR
   expected_target_capture_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo submission validator did not reject removal of submitted-target identity capture")
endif()
