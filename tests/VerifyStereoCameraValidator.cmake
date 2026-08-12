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

string(REPLACE
  "primaryInverseIdentityRva = 0x1D93C65"
  "primaryInverseIdentityRva = 0x1D93C66"
  wrong_primary_identity_source
  "${valid_source}")
if(wrong_primary_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong primary-matrix identity fixture")
endif()

set(wrong_primary_identity_fixture
  "${VALIDATOR_WORK_DIR}/wrong_primary_matrix_identity.cpp")
file(WRITE "${wrong_primary_identity_fixture}"
  "${wrong_primary_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_CAMERA_SOURCE=${wrong_primary_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE primary_identity_validator_result
  OUTPUT_VARIABLE primary_identity_validator_output
  ERROR_VARIABLE primary_identity_validator_error)
string(FIND "${primary_identity_validator_error}"
  "primaryInverseIdentityRva = 0x1D93C65"
  expected_primary_identity_rejection_at)
if(primary_identity_validator_result EQUAL 0 OR
   expected_primary_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo camera validator did not specifically reject the wrong primary-matrix identity address")
endif()

string(REPLACE
  "matrix90ReadIdentityRva = 0x1D93A7C"
  "matrix90ReadIdentityRva = 0x1D93A7D"
  wrong_descriptor_matrix_identity_source
  "${valid_source}")
if(wrong_descriptor_matrix_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong descriptor-matrix identity fixture")
endif()

set(wrong_descriptor_matrix_identity_fixture
  "${VALIDATOR_WORK_DIR}/wrong_descriptor_matrix_identity.cpp")
file(WRITE "${wrong_descriptor_matrix_identity_fixture}"
  "${wrong_descriptor_matrix_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_CAMERA_SOURCE=${wrong_descriptor_matrix_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE descriptor_matrix_identity_validator_result
  ERROR_VARIABLE descriptor_matrix_identity_validator_error)
string(FIND "${descriptor_matrix_identity_validator_error}"
  "matrix90ReadIdentityRva = 0x1D93A7C"
  expected_descriptor_matrix_identity_rejection_at)
if(descriptor_matrix_identity_validator_result EQUAL 0 OR
   expected_descriptor_matrix_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo camera validator did not specifically reject the wrong descriptor-matrix identity address")
endif()

string(REPLACE
  "std::array<std::uint8_t, 17> matrixD0ReadIdentity"
  "std::array<std::uint8_t, 18> matrixD0ReadIdentity"
  wrong_d0_identity_length_source
  "${valid_source}")
if(wrong_d0_identity_length_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong D0 identity-length fixture")
endif()

set(wrong_d0_identity_length_fixture
  "${VALIDATOR_WORK_DIR}/wrong_d0_identity_length.cpp")
file(WRITE "${wrong_d0_identity_length_fixture}"
  "${wrong_d0_identity_length_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_CAMERA_SOURCE=${wrong_d0_identity_length_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE d0_identity_length_validator_result
  ERROR_VARIABLE d0_identity_length_validator_error)
string(FIND "${d0_identity_length_validator_error}"
  "std::array<std::uint8_t, 17>"
  expected_d0_identity_length_rejection_at)
if(d0_identity_length_validator_result EQUAL 0 OR
   expected_d0_identity_length_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo camera validator did not specifically reject the wrong D0 identity byte count")
endif()
