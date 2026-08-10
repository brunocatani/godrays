if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR
    "VALIDATOR must name VerifyDFLightShadowDiagnostic.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR
    "SOURCE_UNDER_TEST must name DFLightShadowDiagnostic.cpp")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)

function(expect_dflight_rejection name source expected_error)
  set(fixture "${VALIDATOR_WORK_DIR}/${name}.cpp")
  file(WRITE "${fixture}" "${source}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${fixture}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE validator_result
    OUTPUT_VARIABLE validator_output
    ERROR_VARIABLE validator_error)
  string(FIND "${validator_error}" "${expected_error}" rejection_at)
  if(validator_result EQUAL 0 OR rejection_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight validator did not specifically reject fixture '${name}'")
  endif()
endfunction()

string(REPLACE
  "dFLightVtableRva = 0x030BF3C8"
  "dFLightVtableRva = 0x030BF3D0"
  wrong_vtable_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_vtable"
  "${wrong_vtable_source}"
  "dFLightVtableRva")

string(REPLACE
  "matrixMetadataOffset = 0x61"
  "matrixMetadataOffset = 0x62"
  wrong_matrix_metadata_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_matrix_metadata"
  "${wrong_matrix_metadata_source}"
  "matrixMetadataOffset")

string(REPLACE
  "originalTechniqueSetup("
  "removedNativeTechniqueSetup("
  missing_original_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_native_call"
  "${missing_original_source}"
  "originalTechniqueSetup")

string(REPLACE
  "QueueUserWorkItem("
  "removedWorkerQueue("
  missing_worker_queue_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_worker_queue"
  "${missing_worker_queue_source}"
  "QueueUserWorkItem")
