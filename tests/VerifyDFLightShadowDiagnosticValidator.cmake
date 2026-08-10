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
  "pixelShadowBindCallsiteRva = 0x0291FBED"
  "pixelShadowBindCallsiteRva = 0x0291FBEE"
  wrong_binding_callsite_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_binding_callsite"
  "${wrong_binding_callsite_source}"
  "pixelShadowBindCallsiteRva")

string(REPLACE
  "resourceBindingObjectRva = 0x038AC010"
  "resourceBindingObjectRva = 0x038AC018"
  wrong_binding_object_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_binding_object"
  "${wrong_binding_object_source}"
  "resourceBindingObjectRva")

string(REPLACE
  "resourceIdRemapOffset = 0x15FC"
  "resourceIdRemapOffset = 0x1600"
  wrong_remap_offset_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_remap_offset"
  "${wrong_remap_offset_source}"
  "resourceIdRemapOffset")

string(REPLACE
  "0xE8, 0x7E, 0xA8, 0x49, 0xFF"
  "0xE8, 0x7D, 0xA8, 0x49, 0xFF"
  wrong_binding_call_bytes_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_binding_call_bytes"
  "${wrong_binding_call_bytes_source}"
  "0xE8, 0x7E")

string(REPLACE
  "pixelShaderResourceCacheOffset = 0x3E0"
  "pixelShaderResourceCacheOffset = 0x3D8"
  wrong_pixel_cache_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_pixel_cache"
  "${wrong_pixel_cache_source}"
  "pixelShaderResourceCacheOffset")

string(REPLACE
  "resourceIdRemapOffset = 0x15FC"
  "resourceIdRemapOffset = 0x15FC;\n        constexpr std::size_t shadowOwnerCascadeCountOffset = 0x190"
  unsupported_owner_count_source
  "${valid_source}")
expect_dflight_rejection(
  "unsupported_dflight_owner_count"
  "${unsupported_owner_count_source}"
  "shadowOwnerCascadeCountOffset")

string(REPLACE
  "capturedBindingFailureStage.store("
  "removedBindingFailureStage.store("
  missing_binding_stage_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_binding_stage"
  "${missing_binding_stage_source}"
  "capturedBindingFailureStage.store")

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
  "originalPixelResourceStage("
  "removedNativePixelResourceStage("
  missing_binding_original_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_binding_native_call"
  "${missing_binding_original_source}"
  "originalPixelResourceStage")

string(REPLACE
  "runtime::callTargets("
  "removedCallTargetGate("
  missing_call_target_gate_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_call_target_gate"
  "${missing_call_target_gate_source}"
  "runtime::callTargets")

string(REPLACE
  "ownsTechniqueHook() && ownsPixelShadowBindCall()"
  "ownsTechniqueHook()"
  missing_binding_ownership_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_binding_ownership"
  "${missing_binding_ownership_source}"
  "ownsPixelShadowBindCall()")

string(REPLACE
  "QueueUserWorkItem("
  "removedWorkerQueue("
  missing_worker_queue_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_worker_queue"
  "${missing_worker_queue_source}"
  "QueueUserWorkItem")

string(REPLACE
  "reportFirstBindingCapture"
  "removedFirstBindingCaptureWorker"
  missing_binding_worker_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_binding_worker"
  "${missing_binding_worker_source}"
  "reportFirstBindingCapture")
