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
  "pixelDepthPacketCallsiteRva = 0x029227AC"
  "pixelDepthPacketCallsiteRva = 0x029227AD"
  wrong_depth_callsite_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_depth_callsite"
  "${wrong_depth_callsite_source}"
  "pixelDepthPacketCallsiteRva")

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
  "0xE8, 0x0F, 0xD4, 0x00, 0x00"
  "0xE8, 0x0E, 0xD4, 0x00, 0x00"
  wrong_depth_call_bytes_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_depth_call_bytes"
  "${wrong_depth_call_bytes_source}"
  "0xE8, 0x0F")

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
  "auxiliary1 != expectedAuxiliary1"
  "auxiliary1 == expectedAuxiliary1"
  wrong_packet_arguments_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_packet_arguments"
  "${wrong_packet_arguments_source}"
  "auxiliary1 !=")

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
  "retainQualifiedShadowResource("
  "removedQualifiedShadowResource(shaderResourceView)"
  missing_qualified_shadow_retention_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_qualified_shadow_retention"
  "${missing_qualified_shadow_retention_source}"
  "retainQualifiedShadowResource")

string(REPLACE
  "minimumShadowArraySize = 2"
  "minimumShadowArraySize = 4"
  wrong_active_shadow_array_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_active_shadow_array"
  "${wrong_active_shadow_array_source}"
  "minimumShadowArraySize")

string(REPLACE
  "publishDFLightPacketShadowBinding("
  "removedDFLightPacketShadowBinding("
  missing_packet_shadow_pair_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_packet_shadow_pair"
  "${missing_packet_shadow_pair_source}"
  "publishDFLightPacketShadowBinding")

string(REPLACE
  "acquireDFLightPacketShadowBinding("
  "removedDFLightPacketShadowAcquisition("
  missing_packet_shadow_acquisition_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_packet_shadow_acquisition"
  "${missing_packet_shadow_acquisition_source}"
  "acquireDFLightPacketShadowBinding")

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
  "captureStereoCameraSnapshot()"
  "removedStereoCameraSnapshot()"
  missing_paired_stereo_camera_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_paired_stereo_camera"
  "${missing_paired_stereo_camera_source}"
  "captureStereoCameraSnapshot")

string(REPLACE
  "capturedQualifiedShadowResourceIndex.store("
  "removedPairedShadowResourceIndex.store("
  missing_paired_resource_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_paired_resource"
  "${missing_paired_resource_source}"
  "capturedQualifiedShadowResourceIndex.store")

string(REPLACE
  "(payload.matrixNonZeroMask & activeCascadeMatrixMask)"
  "(payload.matrixNonZeroMask & ((1u << 0) | (1u << dFLightCascadeCount)))"
  weak_producer_matrix_gate_source
  "${valid_source}")
expect_dflight_rejection(
  "weak_dflight_producer_matrix_gate"
  "${weak_producer_matrix_gate_source}"
  "payload.matrixNonZeroMask")

string(REPLACE
  "activeShadowResourceEntry.store("
  "removedActiveShadowResourceEntry.store("
  missing_live_resource_entry_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_live_resource_entry"
  "${missing_live_resource_entry_source}"
  "activeShadowResourceEntry.store")

string(REPLACE
  "selectQualifiedShadowResource("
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
  "viewportScaleMetadataOffset = 0x58"
  "viewportScaleMetadataOffset = 0x57"
  wrong_viewport_scale_metadata_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_viewport_scale_metadata"
  "${wrong_viewport_scale_metadata_source}"
  "viewportScaleMetadataOffset")

string(REPLACE
  "depthUvScaleMetadataOffset = 0x67"
  "depthUvScaleMetadataOffset = 0x66"
  wrong_depth_uv_scale_metadata_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_depth_uv_scale_metadata"
  "${wrong_depth_uv_scale_metadata_source}"
  "depthUvScaleMetadataOffset")

string(REPLACE
  "shadowFilterMetadataOffset = 0x62"
  "shadowFilterMetadataOffset = 0x61"
  wrong_shadow_filter_metadata_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_shadow_filter_metadata"
  "${wrong_shadow_filter_metadata_source}"
  "shadowFilterMetadataOffset")

string(REPLACE
  "viewportScaleIdentityRva = 0x0292286F"
  "viewportScaleIdentityRva = 0x02922870"
  wrong_viewport_scale_identity_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_viewport_scale_identity"
  "${wrong_viewport_scale_identity_source}"
  "viewportScaleIdentityRva")

string(REPLACE
  "depthUvScaleIdentityRva = 0x02922903"
  "depthUvScaleIdentityRva = 0x02922904"
  wrong_depth_uv_scale_identity_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_depth_uv_scale_identity"
  "${wrong_depth_uv_scale_identity_source}"
  "depthUvScaleIdentityRva")

string(REPLACE
  "shadowFilterIdentityRva = 0x02923702"
  "shadowFilterIdentityRva = 0x02923703"
  wrong_shadow_filter_identity_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_shadow_filter_identity"
  "${wrong_shadow_filter_identity_source}"
  "shadowFilterIdentityRva")

string(REPLACE
  "shadowProjectionIdentityRva = 0x02923AD8"
  "shadowProjectionIdentityRva = 0x02923AD9"
  wrong_shadow_projection_identity_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_shadow_projection_identity"
  "${wrong_shadow_projection_identity_source}"
  "shadowProjectionIdentityRva")

string(REPLACE
  "techniqueOriginOffset = 0x390"
  "techniqueOriginOffset = 0x394"
  wrong_technique_origin_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_technique_origin"
  "${wrong_technique_origin_source}"
  "techniqueOriginOffset")

string(REPLACE
  "inlineProducerSelectionIdentityRva =\n            0x0292377F"
  "inlineProducerSelectionIdentityRva =\n            0x02923780"
  wrong_inline_producer_selection_identity_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_inline_producer_selection_identity"
  "${wrong_inline_producer_selection_identity_source}"
  "0x0292377F")

string(REPLACE
  "inlineProducerProviderIdentityRva =\n            0x02922F27"
  "inlineProducerProviderIdentityRva =\n            0x02922F28"
  wrong_inline_producer_provider_identity_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_inline_producer_provider_identity"
  "${wrong_inline_producer_provider_identity_source}"
  "0x02922F27")

string(REPLACE
  "inlineProducerViewOwnerOffset = 0x0"
  "inlineProducerViewOwnerOffset = 0x8"
  wrong_inline_producer_owner_offset_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_inline_producer_owner_offset"
  "${wrong_inline_producer_owner_offset_source}"
  "inlineProducerViewOwnerOffset")

string(REPLACE
  "inlineProducerViewProviderOffset = 0xB8"
  "inlineProducerViewProviderOffset = 0xB0"
  wrong_inline_producer_provider_offset_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_inline_producer_provider_offset"
  "${wrong_inline_producer_provider_offset_source}"
  "inlineProducerViewProviderOffset")

string(REPLACE
  "reinterpret_cast<const void*>(viewOwner),\n                    inlineProducerViewProviderOffset"
  "reinterpret_cast<const void*>(shadowContextHandle),\n                    inlineProducerViewProviderOffset"
  bypassed_inline_producer_owner_source
  "${valid_source}")
expect_dflight_rejection(
  "bypassed_dflight_inline_producer_owner"
  "${bypassed_inline_producer_owner_source}"
  "active alternate")

string(REPLACE
  "alternateInlineProducerDescriptorMask =\n            0x01000000"
  "alternateInlineProducerDescriptorMask =\n            0x00800000"
  wrong_alternate_inline_producer_mask_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_alternate_inline_producer_mask"
  "${wrong_alternate_inline_producer_mask_source}"
  "0x01000000")

string(REPLACE
  "inlineProducerBaseTransformOffset = 0x250"
  "inlineProducerBaseTransformOffset = 0x258"
  wrong_inline_producer_base_offset_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_inline_producer_base_offset"
  "${wrong_inline_producer_base_offset_source}"
  "inlineProducerBaseTransformOffset")

string(REPLACE
  "inlineProducerSourceVectorStride = 0x0C"
  "inlineProducerSourceVectorStride = 0x10"
  wrong_inline_producer_source_stride_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_dflight_inline_producer_source_stride"
  "${wrong_inline_producer_source_stride_source}"
  "inlineProducerSourceVectorStride")

string(REPLACE
  "captureInlineProducerInputs("
  "removedInlineProducerInputCapture("
  missing_inline_producer_capture_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_inline_producer_capture"
  "${missing_inline_producer_capture_source}"
  "captureInlineProducerInputs(")

string(REPLACE
  "captureDirectionalConstants("
  "captureInlineProducerInputs(captureDirectionalConstants("
  late_inline_producer_capture_source
  "${valid_source}")
expect_dflight_rejection(
  "late_dflight_inline_producer_capture"
  "${late_inline_producer_capture_source}"
  "producer inputs must be")

string(REPLACE
  "capturedInlineProducerViewDispatch"
  "removedInlineProducerViewDispatch"
  missing_inline_producer_publication_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_dflight_inline_producer_publication"
  "${missing_inline_producer_publication_source}"
  "capturedInlineProducerViewDispatch")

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

string(REPLACE
  "selectQualifiedDepthResource(depthView, depthIndex)"
  "depthView != nullptr"
  missing_gpu_depth_qualification_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_gpu_depth_qualification"
  "${missing_gpu_depth_qualification_source}"
  "selectQualifiedDepthResource(depthView, depthIndex)")

string(REPLACE
  "contextBindingStateFor(context)"
  "removedContextBindingStateFor(context)"
  missing_native_binding_join_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_native_binding_join"
  "${missing_native_binding_join_source}"
  "contextBindingStateFor(context)")

string(REPLACE
  "capturedReconstructionPrimaryInverseBits"
  "removedCapturedPrimaryInverseBits"
  missing_captured_primary_inverse_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_captured_primary_inverse"
  "${missing_captured_primary_inverse_source}"
  "capturedReconstructionPrimaryInverseBits")

string(REPLACE
  "!readGpuBindingSnapshot(snapshot)"
  "!dFLightShadowDiagnosticSnapshot().gpuBinding.stable"
  locking_gpu_acquire_source
  "${valid_source}")
expect_dflight_rejection(
  "locking_gpu_bound_resource_acquisition"
  "${locking_gpu_acquire_source}"
  "!readGpuBindingSnapshot(snapshot)")

string(REPLACE
  "gpuBindingWriter.test_and_set(std::memory_order_acquire)"
  "false"
  missing_gpu_writer_guard_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_gpu_binding_writer_guard"
  "${missing_gpu_writer_guard_source}"
  "gpuBindingWriter.test_and_set(std::memory_order_acquire)")

string(REPLACE
  "verifiedVrDFLightPixelShaderBytecodeSize =\n            26152"
  "verifiedVrDFLightPixelShaderBytecodeSize =\n            24428"
  wrong_verified_vr_shader_size_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_verified_vr_shader_size"
  "${wrong_verified_vr_shader_size_source}"
  "26152")

string(REPLACE
  "nativeDFLightConstantBufferSlot = 2"
  "nativeDFLightConstantBufferSlot = 1"
  wrong_native_dflight_constant_buffer_slot_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_native_dflight_constant_buffer_slot"
  "${wrong_native_dflight_constant_buffer_slot_source}"
  "nativeDFLightConstantBufferSlot = 2")

string(REPLACE
  "nativeDFLightStereoConstantBufferSlot = 8"
  "nativeDFLightStereoConstantBufferSlot = 7"
  wrong_native_stereo_constant_buffer_slot_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_native_stereo_constant_buffer_slot"
  "${wrong_native_stereo_constant_buffer_slot_source}"
  "nativeDFLightStereoConstantBufferSlot = 8")

string(REPLACE
  "nativeDFLightCameraConstantBufferSlot = 12"
  "nativeDFLightCameraConstantBufferSlot = 11"
  wrong_native_camera_constant_buffer_slot_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_native_camera_constant_buffer_slot"
  "${wrong_native_camera_constant_buffer_slot_source}"
  "nativeDFLightCameraConstantBufferSlot = 12")

string(REPLACE
  "context->PSGetConstantBuffers("
  "removedNativeConstantBufferCapture("
  missing_native_constant_buffer_capture_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_native_constant_buffer_capture"
  "${missing_native_constant_buffer_capture_source}"
  "context->PSGetConstantBuffers(")

string(REPLACE
  "!findVerifiedVrDFLightPixelShader("
  "false"
  missing_verified_vr_shader_publication_gate_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_verified_vr_shader_publication_gate"
  "${missing_verified_vr_shader_publication_gate_source}"
  "findVerifiedVrDFLightPixelShader")

string(REPLACE
  "state->pixelShader = verified ? shader : nullptr;"
  "state->pixelShader = verified ? shader : nullptr;\n            publishDFLightGpuBinding(context, state->pixelShader, state->depthView.Get(), state->shadowView.Get(), state->comparisonSampler.Get());"
  shader_only_publication_source
  "${valid_source}")
expect_dflight_rejection(
  "shader_only_stale_resource_publication"
  "${shader_only_publication_source}"
  "shader-only bind published")

string(REPLACE
  "qualifiedNativeDFLightConstantBufferOwners"
  "removedNativeDFLightConstantBufferOwners"
  missing_native_dflight_buffer_retention_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_native_dflight_buffer_retention"
  "${missing_native_dflight_buffer_retention_source}"
  "qualifiedNativeDFLightConstantBufferOwners")

string(REPLACE
  "directionalLightColorRegister = 3"
  "directionalLightColorRegister = 4"
  wrong_directional_light_color_register_source
  "${valid_source}")
expect_dflight_rejection(
  "wrong_directional_light_color_register"
  "${wrong_directional_light_color_register_source}"
  "directionalLightColorRegister = 3")

string(REPLACE
  "D3D11_MAP_FLAG_DO_NOT_WAIT"
  "0"
  blocking_directional_light_map_source
  "${valid_source}")
expect_dflight_rejection(
  "blocking_directional_light_map"
  "${blocking_directional_light_map_source}"
  "D3D11_MAP_FLAG_DO_NOT_WAIT")

string(REPLACE
  "stageGfsdkDirectionalPassInputs("
  "removedGfsdkDirectionalPassInputs("
  missing_pass_input_stage_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_gfsdk_directional_pass_input_stage"
  "${missing_pass_input_stage_source}"
  "stageGfsdkDirectionalPassInputs(")

string(REPLACE
  "directionalPassInputs.published &&"
  "true &&"
  missing_pass_publication_gate_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_gfsdk_directional_pass_publication_gate"
  "${missing_pass_publication_gate_source}"
  "directionalPassInputs.published &&")

string(REPLACE
  "directionalPassInputs.source.valid &&"
  "true &&"
  missing_godrays_source_gate_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_gfsdk_directional_pass_godrays_gate"
  "${missing_godrays_source_gate_source}"
  "directionalPassInputs.source.valid &&")

string(REPLACE
  "result.light.valid;"
  "true;"
  missing_directional_light_gate_source
  "${valid_source}")
expect_dflight_rejection(
  "missing_gfsdk_directional_pass_light_gate"
  "${missing_directional_light_gate_source}"
  "result.light.valid;")
