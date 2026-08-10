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
  "pixelShadowPacketCallsiteRva = 0x029225F4"
  "pixelShadowPacketCallsiteRva = 0x029225F5"
  wrong_binding_callsite_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_binding_callsite"
  "${wrong_binding_callsite_source}"
  "pixelShadowPacketCallsiteRva")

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
  "0xE8, 0xC7, 0xD5, 0x00, 0x00"
  "0xE8, 0xC6, 0xD5, 0x00, 0x00"
  wrong_binding_call_bytes_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_binding_call_bytes"
  "${wrong_binding_call_bytes_source}"
  "0xE8, 0xC7")

string(REPLACE
  "packetPixelResourceEntryBaseOffset = 0xAA8"
  "packetPixelResourceEntryBaseOffset = 0xAA0"
  wrong_packet_entry_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_packet_entry"
  "${wrong_packet_entry_source}"
  "packetPixelResourceEntryBaseOffset")

string(REPLACE
  "auxiliary0 != 0 || auxiliary1 != 4 || auxiliary2 != 0"
  "auxiliary0 != 0 || auxiliary1 != 3 || auxiliary2 != 0"
  wrong_packet_arguments_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_packet_arguments"
  "${wrong_packet_arguments_source}"
  "auxiliary0 != 0")

string(REPLACE
  "payload.packetResourceEntry == payload.resolvedResourceEntry"
  "payload.packetResourceEntry != payload.resolvedResourceEntry"
  wrong_packet_entry_match_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_packet_entry_match"
  "${wrong_packet_entry_match_source}"
  "payload.packetResourceEntry")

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
  "retainQualifiedShadowResource(shaderResourceView)"
  "removedQualifiedShadowResource(shaderResourceView)"
  missing_qualified_shadow_retention_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_qualified_shadow_retention"
  "${missing_qualified_shadow_retention_source}"
  "retainQualifiedShadowResource")

string(REPLACE
  "acquireDFLightShadowProjection("
  "removedDFLightShadowProjection("
  missing_live_projection_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_live_projection"
  "${missing_live_projection_source}"
  "acquireDFLightShadowProjection")

string(REPLACE
  "selectQualifiedShadowResource(shaderResourceView)"
  "removedQualifiedShadowResourceSelection(shaderResourceView)"
  missing_live_resource_selection_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_live_resource_selection"
  "${missing_live_resource_selection_source}"
  "selectQualifiedShadowResource")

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
  "originalPixelResourcePacketStage("
  "removedNativePixelResourcePacketStage("
  missing_binding_original_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_binding_native_call"
  "${missing_binding_original_source}"
  "originalPixelResourcePacketStage")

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
  "ownsTechniqueHook() && ownsPixelShadowPacketCall()"
  "ownsTechniqueHook()"
  missing_binding_ownership_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_binding_ownership"
  "${missing_binding_ownership_source}"
  "ownsPixelShadowPacketCall()")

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
