function(godrays_verify_dflight_shadow_diagnostic source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR
      "DFLight shadow diagnostic source is missing: ${source_path}")
  endif()

  file(READ "${source_path}" diagnostic_source)
  foreach(required_text IN ITEMS
      "dFLightVtableRva = 0x030BF3C8"
      "packetSetupSlot = 2"
      "packetSetupRva = 0x029223E0"
      "techniqueSetupSlot = 3"
      "techniqueSetupRva = 0x02922810"
      "passDescriptorOffset = 0x48"
      "directionalDescriptorMask = 0x00000003"
      "ambientDescriptorMask = 0x00020000"
      "characterDescriptorMask = 0x04000000"
      "activeShadowPacketPathRva = 0x02922582"
      "pixelShadowPacketCallsiteRva = 0x029225F4"
      "pixelDepthPacketPathRva = 0x02922780"
      "pixelDepthPacketCallsiteRva = 0x029227AC"
      "packetForwardBoundaryRva = 0x029227B1"
      "packetResourceStageLayoutRva = 0x0292FBD5"
      "packetResourceStageResolutionRva ="
      "0x0292FC3A"
      "packetResourceStageRva = 0x0292FBC0"
      "resourceIdRemapRva = 0x01DBB4F0"
      "resourceBindingObjectRva = 0x038AC010"
      "resourceIdRemapOffset = 0x15FC"
      "resourceTableRva = 0x0623B960"
      "resourceTableStride = 0x98"
      "packetPixelResourceEntryBaseOffset = 0xAA8"
      "pixelShaderDepthSlot = 3"
      "pixelShaderShadowSlot = 5"
      "minimumShadowArraySize = 2"
      "maximumShadowArraySize = 4"
      "compiledMetadataOffset = 0x78"
      "compiledConstantGroupOffset = 0x160"
      "constantGroupStagingOffset = 0x10"
      "viewportScaleMetadataOffset = 0x58"
      "splitBlendMetadataOffset = 0x5F"
      "splitDistanceMetadataOffset = 0x60"
      "matrixMetadataOffset = 0x61"
      "shadowFilterMetadataOffset = 0x62"
      "projectionMetadataOffset = 0x63"
      "depthUvScaleMetadataOffset = 0x67"
      "techniqueOriginOffset = 0x390"
      "passShadowContextHandleOffset = 0x38"
      "inlineProducerViewOwnerOffset = 0x0"
      "inlineProducerViewProviderOffset = 0xB8"
      "inlineProducerViewDispatchOffset = 0x20"
      "inlineProducerBaseTransformOffset = 0x250"
      "inlineProducerSourceVectorStride = 0x0C"
      "alternateInlineProducerDescriptorMask ="
      "0x01000000"
      "(descriptor & alternateInlineProducerDescriptorMask) == 0"
      "viewportScaleIdentityRva = 0x0292286F"
      "depthUvScaleIdentityRva = 0x02922903"
      "shadowFilterIdentityRva = 0x02923702"
      "shadowProjectionIdentityRva = 0x02923AD8"
      "inlineProducerSelectionIdentityRva ="
      "0x0292377F"
      "inlineProducerSourceIdentityRva ="
      "0x029237AD"
      "inlineProducerProviderIdentityRva ="
      "0x02922F27"
      "inlineProducerBit18RouteIdentityRva ="
      "0x02922F4F"
      "inlineProducerZeroFlagIdentityRva ="
      "0x02923123"
      "inlineProducerBit24RouteIdentityRva ="
      "0x02923D0F"
      "inlineProducerViewIdentityRva ="
      "0x02923DF0"
      "inlineProducerOutputIdentityRva ="
      "0x02923F02"
      "originalPixelShadowPacketCall"
      "0xE8, 0xC7, 0xD5, 0x00, 0x00"
      "originalPixelDepthPacketCall"
      "0xE8, 0x0F, 0xD4, 0x00, 0x00"
      "packetSetupIdentity"
      "techniqueSetupIdentity"
      "viewportScaleIdentity"
      "depthUvScaleIdentity"
      "shadowFilterIdentity"
      "shadowProjectionIdentity"
      "viewportScaleIdentityRva + viewportScaleIdentity.size()"
      "depthUvScaleIdentityRva + depthUvScaleIdentity.size()"
      "shadowFilterIdentityRva + shadowFilterIdentity.size()"
      "shadowProjectionIdentityRva + shadowProjectionIdentity.size()"
      "viewportScaleIdentityRva,\n                viewportScaleIdentity"
      "depthUvScaleIdentityRva,\n                depthUvScaleIdentity"
      "shadowFilterIdentityRva,\n                shadowFilterIdentity"
      "shadowProjectionIdentityRva,\n                shadowProjectionIdentity"
      "inlineProducerSelectionIdentity"
      "inlineProducerSourceIdentity"
      "inlineProducerProviderIdentity"
      "inlineProducerBit18RouteIdentity"
      "inlineProducerZeroFlagIdentity"
      "inlineProducerBit24RouteIdentity"
      "inlineProducerViewIdentity"
      "inlineProducerOutputIdentity"
      "inlineProducerSelectionIdentityRva +"
      "inlineProducerSourceIdentityRva +"
      "inlineProducerProviderIdentityRva +"
      "inlineProducerBit18RouteIdentityRva +"
      "inlineProducerZeroFlagIdentityRva +"
      "inlineProducerBit24RouteIdentityRva +"
      "inlineProducerViewIdentityRva +"
      "inlineProducerOutputIdentityRva +"
      "inlineProducerSelectionIdentityRva,\n                inlineProducerSelectionIdentity"
      "inlineProducerSourceIdentityRva,\n                inlineProducerSourceIdentity"
      "inlineProducerProviderIdentityRva,\n                inlineProducerProviderIdentity"
      "inlineProducerBit18RouteIdentityRva,\n                inlineProducerBit18RouteIdentity"
      "inlineProducerZeroFlagIdentityRva,\n                inlineProducerZeroFlagIdentity"
      "inlineProducerBit24RouteIdentityRva,\n                inlineProducerBit24RouteIdentity"
      "inlineProducerViewIdentityRva,\n                inlineProducerViewIdentity"
      "inlineProducerOutputIdentityRva,\n                inlineProducerOutputIdentity"
      "activeShadowPacketPathIdentity"
      "pixelDepthPacketPathIdentity"
      "packetForwardBoundaryIdentity"
      "packetResourceStageLayoutIdentity"
      "packetResourceStageResolutionIdentity"
      "resourceIdRemapIdentity"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "VirtualQuery("
      "VirtualProtect("
      "InterlockedCompareExchangePointer("
      "std::memcmp("
      "runtime::ExecutableCallPatch pixelShadowPacketPatch"
      "runtime::ExecutableCallPatch pixelDepthPacketPatch"
      "runtime::matchesProcessBytes("
      "runtime::callTargets("
      "pixelShadowPacketPatch.configure("
      "pixelDepthPacketPatch.configure("
      "pixelShadowPacketPatch.markPotentiallyInstalled()"
      "pixelDepthPacketPatch.markPotentiallyInstalled()"
      "F4SE::GetTrampoline().write_call<5>("
      "pixelShadowPacketPatch.captureInstalledBytes()"
      "pixelDepthPacketPatch.captureInstalledBytes()"
      "pixelShadowPacketPatch.rollback()"
      "pixelDepthPacketPatch.rollback()"
      "originalTechniqueSetup("
      "originalPixelResourcePacketStage("
      "captureDirectionalConstants("
      "captureInlineProducerInputs("
      "techniqueState,\n                    descriptor,\n                    producer"
      "DFLightInlineProducerSnapshot producer;"
      "payload.producer = producer;"
      "descriptorReadable"
      "publishInlineProducerInputs(payload.producer)"
      "readPublishedInlineProducerInputs(output.producer)"
      "capturedInlineProducerValid"
      "capturedInlineProducerViewProvider"
      "capturedInlineProducerViewDispatch"
      "capturedInlineProducerBaseTransformBits"
      "capturedInlineProducerSourceVectorBits"
      "isExecutableRange("
      "captureStereoCameraSnapshot()"
      "payload.viewportScaleLocation"
      "payload.depthUvScaleLocation"
      "payload.shadowFilterLocation"
      "payload.viewportScale.data()"
      "payload.depthUvScale.data()"
      "validNativeScale(payload.viewportScale)"
      "validNativeScale(payload.depthUvScale)"
      "validNativeShadowFilter(payload)"
      "capturedNativeScaleLocations"
      "capturedViewportScale"
      "capturedDepthUvScale"
      "capturedShadowFilter"
      "capturedProjection"
      "output.nativeViewportValid"
      "output.nativeShadowFilterValid"
      "output.viewportScale[index]"
      "output.depthUvScale[index]"
      "payload.reconstructionCamera.valid"
      "capturedOriginBits"
      "payload.origin"
      "output.origin[eye][component]"
      "directionalInvocations.fetch_add(1, std::memory_order_relaxed);"
      "resolveBindingCapture("
      "buildShadowBindingCapture("
      "buildDepthBindingCapture("
      "publishBindingObservation(payload, failure)"
      "publishDepthBindingObservation(payload, failure)"
      "ownsTechniqueHook() && ownsPixelShadowPacketCall()"
      "ownsPixelDepthPacketCall()"
      "auxiliary0 != expectedAuxiliary0"
      "auxiliary1 != expectedAuxiliary1"
      "auxiliary2 != expectedAuxiliary2"
      "payload.packetResourceEntry == payload.resolvedResourceEntry"
      "payload.resolvedShaderResourceView"
      "maximumQualifiedShadowResources = 8"
      "qualifiedShadowResourceOwners"
      "qualifiedShadowResourceCount.store("
      "std::atomic_uintptr_t activeShadowResourceEntry"
      "activeShadowResourceEntry.store("
      "activeShadowResourceEntry.load("
      "qualifyShadowResource("
      "qualifyDepthResource("
      "inspectTextureResource("
      "D3D11_SRV_DIMENSION_TEXTURE2D"
      "isFloatDepthViewFormat("
      "resourcePairingFailures.fetch_add("
      "confirmedShaderResourceView != currentShaderResourceView"
      "payload.qualifiedShadowResourceIndex ="
      "capturedQualifiedShadowResourceIndex.store("
      "output.qualifiedShadowResourceIndex ="
      "selectQualifiedShadowResource("
      "retainQualifiedShadowResource("
      "currentQualifiedShadowResourceIndex.store("
      "acquireQualifiedDFLightShadowResource("
      "output = qualifiedShadowResourceOwners[resourceIndex]"
      "acquireQualifiedDFLightDepthResource("
      "output = qualifiedDepthResourceOwners[resourceIndex]"
      "readGpuBindingSnapshot("
      "gpuBindingSequence.load(std::memory_order_acquire)"
      "gpuBindingWriter.test_and_set(std::memory_order_acquire)"
      "gpuBindingWriter.clear(std::memory_order_release)"
      "observeDFLightPixelShaderResourceBinding("
      "observeDFLightPixelShaderSamplerBinding("
      "observeDFLightPixelShaderCreated("
      "observeDFLightPixelShaderBinding("
      "maximumVerifiedVrDFLightPixelShaders = 8"
      "verifiedVrDFLightPixelShaderBytecodeSize ="
      "26152"
      "verifiedVrDFLightPixelShaderChecksum"
      "std::byte{ 0x12 }, std::byte{ 0x28 }"
      "std::byte{ 0x51 }, std::byte{ 0xC8 }"
      "matchesVerifiedVrDFLightPixelShader("
      "findVerifiedVrDFLightPixelShader("
      "!findVerifiedVrDFLightPixelShader("
      "std::memcmp(bytecode, \"DXBC\", 4)"
      "verifiedVrDFLightPixelShaderOwners[index] = shader"
      "verifiedVrDFLightPixelShaders[index].store("
      "state->pixelShader"
      "verifiedVrDFLightPixelShaderCreations"
      "verifiedVrDFLightPixelShaderBindings"
      "gpuBoundPixelShader"
      "gpuBoundPixelShaderRegistryIndex"
      "gpuBoundPixelShaderBytecodeLength"
      "gpuBoundPixelShaderChecksumWords"
      "queueFirstGpuBindingReport()"
      "nativeDFLightDepthSlot = 3"
      "nativeDFLightShadowSlot = 5"
      "nativeDFLightConstantBufferSlot = 2"
      "nativeDFLightStereoConstantBufferSlot = 8"
      "nativeDFLightCameraConstantBufferSlot = 12"
      "nativeDFLightConstantBufferBytes = 46 * 16"
      "nativeDFLightStereoConstantBufferBytes = 16"
      "nativeDFLightCameraConstantBufferBytes ="
      "51 * 16"
      "directionalLightViewportRegister = 0"
      "directionalLightFirstEyeRegister = 1"
      "directionalLightSecondEyeRegister = 2"
      "directionalLightColorRegister = 3"
      "directionalLightCapturedRegisterCount = 4"
      "advanceDirectionalLightConstantCapture("
      "nativeDescription.ByteWidth !="
      "nativeDFLightConstantBufferBytes"
      "context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE"
      "D3D11_USAGE_STAGING"
      "D3D11_CPU_ACCESS_READ"
      "context->CopyResource("
      "directionalLightCaptureContext.Get() != context"
      "D3D11_MAP_READ"
      "D3D11_MAP_FLAG_DO_NOT_WAIT"
      "context->Map("
      "context->Unmap("
      "validDirectionalLightConstantCapture(values)"
      "capturedDirectionalLightBits"
      "readDirectionalLightConstants(output.directionalLightConstants)"
      "DFLight directional constants [{}]"
      "startSlot > nativeDFLightDepthSlot"
      "endSlot <= nativeDFLightShadowSlot"
      "selectQualifiedDepthResource(depthView, depthIndex)"
      "selectQualifiedShadowResource(shadowView, shadowIndex)"
      "maximumDFLightBindingContexts = 16"
      "DFLightContextBindingState"
      "dFLightContextBindingWriter.test_and_set("
      "contextBindingStateFor(context)"
      "publishDFLightGpuBinding("
      "publishDFLightPacketShadowBinding("
      "packetShadowBindingSequence.fetch_add("
      "packetShadowBindingResourceIndex.store("
      "packetShadowBindingSamplerIndex.store("
      "state->comparisonSampler ="
      "retainQualifiedComparisonSampler("
      "validNativeConstantBufferDescription("
      "retainQualifiedNativeConstantBuffer("
      "maximumQualifiedNativeConstantBuffers = 8"
      "qualifiedNativeDFLightConstantBufferOwners"
      "qualifiedNativeStereoConstantBufferOwners"
      "qualifiedNativeCameraConstantBufferOwners"
      "context->PSGetConstantBuffers("
      "nativeDFLightConstantBuffer.Attach(acquiredDFLightConstantBuffer)"
      "nativeStereoConstantBuffer.Attach(acquiredStereoConstantBuffer)"
      "nativeCameraConstantBuffer.Attach(acquiredCameraConstantBuffer)"
      "gpuBoundNativeDFLightConstantBufferIndex"
      "gpuBoundNativeStereoConstantBufferIndex"
      "gpuBoundNativeCameraConstantBufferIndex"
      "createConstantSnapshotBuffer("
      "description.Usage = D3D11_USAGE_DEFAULT"
      "captureDFLightConstantSnapshots("
      "gpuConstantSnapshotWriter.test_and_set("
      "context->PSGetShader("
      "gpuDFLightConstantSnapshotOwner.Get()"
      "gpuStereoConstantSnapshotOwner.Get()"
      "gpuCameraConstantSnapshotOwner.Get()"
      "gpuConstantSnapshotBindingId.store("
      "gpuConstantSnapshotCopies.fetch_add("
      "captureDFLightConstantSnapshots(context)"
      "D3D11_DECODE_IS_COMPARISON_FILTER"
      "qualifiedComparisonSamplerOwners"
      "gpuBoundComparisonSamplerIndex"
      "gpuQualifiedBindingPairs.fetch_add("
      "acquireDFLightGpuBoundShadowResource("
      "acquireDFLightPacketShadowBinding("
      "DFLightPacketShadowBindingSnapshot& binding"
      "Microsoft::WRL::ComPtr<ID3D11SamplerState>& comparisonSampler"
      "Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeDFLightConstantBuffer"
      "Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeStereoConstantBuffer"
      "Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeCameraConstantBuffer"
      "!readGpuBindingSnapshot(snapshot)"
      "snapshot.constantSnapshotBindingId != snapshot.bindingId"
      "snapshot.dFLightConstantSnapshot"
      "snapshot.stereoConstantSnapshot"
      "snapshot.cameraConstantSnapshot"
      "acquireDFLightShadowProjection("
      "DFLightShadowProjectionSnapshot& output"
      "constexpr std::uint32_t activeCascadeMatrixMask ="
      "(payload.matrixFiniteMask & activeCascadeMatrixMask)"
      "(payload.matrixNonZeroMask & activeCascadeMatrixMask)"
      "(output.matrixFiniteMask & activeCascadeMatrixMask)"
      "(output.matrixNonZeroMask & activeCascadeMatrixMask)"
      "captureWriter.test_and_set"
      "captureSequence.fetch_add"
      "bindingCaptureWriter.test_and_set"
      "bindingCaptureSequence.fetch_add"
      "depthBindingCaptureSequence.fetch_add"
      "maximumBindingCaptureAttempts = 16"
      "BindingCaptureFailure"
      "capturedBindingFailureStage.store("
      "queueFirstBindingCaptureReport()"
      "std::array<std::atomic_uint32_t, matrixFloatCount>"
      "capturedReconstructionInverseBits"
      "capturedReconstructionPrimaryInverseBits"
      "capturedReconstructionOriginBits"
      "capturedReconstructionDeterminantBits"
      "output.reconstructionCamera.valid = true"
      "QueueUserWorkItem("
      "reportFirstCapture"
      "reportFirstBindingCapture"
      "reportFirstDepthBindingCapture"
      "D3D11_SRV_DIMENSION_TEXTURE2DARRAY"
      "DXGI_FORMAT_R16_TYPELESS"
      "DXGI_FORMAT_R16_UNORM"
      "shadowResourceDiagnosticSnapshot()"
      "DFLight inline producer [{}]"
      "DFLight inline producer base transform [{}]"
      "assembleGfsdkDirectionalLightDesc(directionalLightSource)"
      "GFSDK directional LightDesc assembly [{}]"
      "std::mutex gfsdkDirectionalPassInputsMutex;"
      "Renderer hooks never take this lock."
      "stageGfsdkDirectionalPassInputs("
      ".published = true"
      ".qualityIndex = 3u"
      ".gridDivisor = 1u"
      "GfsdkDirectionalProbeInputAssembly"
      "assembleGfsdkDirectionalProbeInputs("
      "directionalPassInputs.published &&"
      "directionalPassInputs.source.valid &&"
      "result.light.valid;"
      "directionalPassInputs.source.fogLight ="
      "result.light.descriptor.lightColor;"
      "assembleGfsdkDirectionalPass("
      "acquireGfsdkDirectionalProbeInputs("
      "return inputs.published && light.valid && pass.valid;"
      "GFSDK directional pass assembly [{}]: staged={}"
      "logDFLightShadowDiagnosticSnapshot("
      "installDFLightShadowDiagnostic()"
      "ownsDFLightShadowDiagnosticHook()"
      "dFLightShadowDiagnosticSnapshot()")
    string(FIND "${diagnostic_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "DFLight shadow diagnostic contract regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

  set(expected_inline_provider_walk [=[!readValue(
                    reinterpret_cast<const void*>(shadowContextHandle),
                    inlineProducerViewOwnerOffset,
                    viewOwner) ||
                !readValue(
                    reinterpret_cast<const void*>(viewOwner),
                    inlineProducerViewProviderOffset,
                    output.viewProvider)]=])
  string(FIND "${diagnostic_source}"
    "${expected_inline_provider_walk}" inline_provider_walk_at)
  if(inline_provider_walk_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: the active alternate provider walk must remain [pass+0x38] -> [0] -> [+0xB8]")
  endif()

  foreach(forbidden_text IN ITEMS
      "REL::ID("
      "REL::Offset("
      "REL::Relocation"
      "MH_CreateHook"
      "shadowOwnerCascadeCountOffset"
      "geometrySetupSlot"
      "geometrySetupRva"
      "hookGeometrySetup"
      "originalGeometrySetup"
      "passShadowOwnerHandleOffset"
      "passCascadeIndexOffset"
      "shadowOwnerEntriesOffset"
      "captureBindingCandidate"
      "0x0291FBED"
      "resourceResolverRva"
      "pixelShaderDirectWrapperRva"
      "activeRendererContextRva"
      "fallbackRendererContextRva"
      "rendererStateOffset"
      "pixelShaderResourceCacheOffset"
      "cachedShaderResourceView"
      "cacheMatches"
      "captureGodraysDataSnapshot()"
      "hookPixelShadowBind"
      "originalPixelResourceStage"
      "settledCaptureInterval"
      "rejectedCaptureInterval"
      "initialCaptureWindow"
      "ThreadResourcePairingState"
      "threadResourcePairingState"
      "consumedPacketGeneration"
      "primaryEyeMask"
      "requiredMatrices"
      "constructionEye0CallsiteRva"
      "constructionEye1CallsiteRva"
      "matrixMultiplyHelperRva"
      "hookConstructionEye0Matrix"
      "hookConstructionEye1Matrix"
      "originalMatrixMultiply"
      "PendingConstructionCall"
      "capturedConstructionCall"
      "constructionMode3SourceIdentity"
      "PSGetSamplers("
      "PSGetShaderResources("
      "spdlog::")
    string(FIND "${diagnostic_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "DFLight shadow diagnostic contract regression: forbidden dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()

  string(REGEX MATCHALL
    "originalTechniqueSetup\\(" original_invocations
    "${diagnostic_source}")
  list(LENGTH original_invocations original_invocation_count)
  if(NOT original_invocation_count EQUAL 1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: the native slot-3 function must be invoked exactly once by the hook")
  endif()

  string(REGEX MATCHALL
    "originalPixelResourcePacketStage\\(" binding_original_invocations
    "${diagnostic_source}")
  list(LENGTH binding_original_invocations
    binding_original_invocation_count)
  if(NOT binding_original_invocation_count EQUAL 2)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: the native staging function must be invoked exactly once by each t3/t5 hook")
  endif()

  set(expected_packet_native_call [=[originalPixelResourcePacketStage(
                packetBuilder,
                slot,
                resourceId,
                auxiliary0,
                auxiliary1,
                auxiliary2);]=])
  string(FIND "${diagnostic_source}"
    "${expected_packet_native_call}" packet_native_call_at)
  if(packet_native_call_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: the exact six-argument packet t5 native call is absent")
  endif()

  string(FIND "${diagnostic_source}"
    "void __fastcall hookTechniqueSetup(" hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "originalTechniqueSetup(" original_at REVERSE)
  string(FIND "${diagnostic_source}"
    "captureInlineProducerInputs(" producer_capture_at REVERSE)
  string(FIND "${diagnostic_source}"
    "captureDirectionalConstants(" capture_at REVERSE)
  if(hook_at EQUAL -1 OR producer_capture_at EQUAL -1 OR
      original_at EQUAL -1 OR capture_at EQUAL -1 OR
      producer_capture_at LESS hook_at OR
      original_at LESS producer_capture_at OR capture_at LESS original_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: producer inputs must be captured before the native slot-3 call and outputs only after it returns")
  endif()

  string(FIND "${diagnostic_source}"
    "void __fastcall hookPixelShadowPacketStage(" binding_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "void __fastcall hookPixelDepthPacketStage(" depth_hook_at REVERSE)
  if(binding_hook_at EQUAL -1 OR depth_hook_at EQUAL -1 OR
      depth_hook_at LESS binding_hook_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: exact t3/t5 hook boundaries could not be isolated")
  endif()
  math(EXPR shadow_hook_length "${depth_hook_at} - ${binding_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${binding_hook_at}" "${shadow_hook_length}" shadow_hook_source)
  string(FIND "${shadow_hook_source}"
    "originalPixelResourcePacketStage(" binding_original_at)
  string(FIND "${shadow_hook_source}"
    "buildShadowBindingCapture(" binding_capture_at)
  string(FIND "${shadow_hook_source}"
    "publishBindingObservation(payload, failure)" binding_publish_at)
  if(binding_original_at EQUAL -1 OR binding_capture_at EQUAL -1 OR
      binding_publish_at EQUAL -1 OR
      binding_capture_at LESS binding_original_at OR
      binding_publish_at LESS binding_capture_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: t5 observation must occur only after the exact native staging call returns")
  endif()

  string(SUBSTRING "${diagnostic_source}" "${depth_hook_at}" -1 depth_hook_tail)
  string(FIND "${depth_hook_tail}" "void readPublishedCapture(" depth_hook_end)
  if(depth_hook_end EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: exact t3 hook boundary could not be isolated")
  endif()
  string(SUBSTRING "${depth_hook_tail}" 0 "${depth_hook_end}" depth_hook_source)
  string(FIND "${depth_hook_source}"
    "originalPixelResourcePacketStage(" depth_original_at)
  string(FIND "${depth_hook_source}"
    "buildDepthBindingCapture(" depth_capture_at)
  string(FIND "${depth_hook_source}"
    "publishDepthBindingObservation(payload, failure)" depth_publish_at)
  if(depth_original_at EQUAL -1 OR depth_capture_at EQUAL -1 OR
      depth_publish_at EQUAL -1 OR
      depth_capture_at LESS depth_original_at OR
      depth_publish_at LESS depth_capture_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: t3 observation must occur only after the exact native staging call returns")
  endif()

  string(FIND "${diagnostic_source}"
    "BindingCaptureFailure resolveBindingCapture(" binding_builder_at)
  string(FIND "${diagnostic_source}"
    "void publishBindingObservation(" binding_builder_end)
  if(binding_builder_at EQUAL -1 OR binding_builder_end EQUAL -1 OR
      binding_builder_end LESS binding_builder_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: exact t5 binding boundary could not be isolated")
  endif()
  math(EXPR binding_builder_length
    "${binding_builder_end} - ${binding_builder_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${binding_builder_at}" "${binding_builder_length}" binding_builder_source)
  foreach(forbidden_binding_filter IN ITEMS
      "directionalDescriptorMask"
      "ambientDescriptorMask"
      "characterDescriptorMask")
    string(FIND "${binding_builder_source}"
      "${forbidden_binding_filter}" binding_filter_at)
    if(NOT binding_filter_at EQUAL -1)
      message(FATAL_ERROR
        "DFLight shadow diagnostic contract regression: exact t5 capture must not reuse slot-3 descriptor masks")
    endif()
  endforeach()

  string(SUBSTRING "${diagnostic_source}" "${hook_at}" -1 hook_tail)
  string(FIND "${hook_tail}" "void readPublishedCapture(" hook_end)
  if(hook_end EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: renderer hook boundary could not be isolated")
  endif()
  string(SUBSTRING "${hook_tail}" 0 "${hook_end}" hook_source)
  string(FIND "${hook_source}" "logging::" renderer_log_at)
  if(NOT renderer_log_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: blocking logging entered a renderer hook boundary")
  endif()

  string(SUBSTRING "${diagnostic_source}"
    "${binding_hook_at}" -1 binding_hook_tail)
  string(FIND "${binding_hook_tail}"
    "void readPublishedCapture(" binding_hook_end)
  if(binding_hook_end EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: exact t5 hook boundary could not be isolated")
  endif()
  string(SUBSTRING "${binding_hook_tail}"
    0 "${binding_hook_end}" binding_hook_source)
  string(FIND "${binding_hook_source}" "logging::" binding_log_at)
  if(NOT binding_log_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: blocking logging entered the exact t5 renderer hook boundary")
  endif()

  string(FIND "${diagnostic_source}"
    "bool acquireDFLightGpuBoundShadowResource(" gpu_acquire_at)
  string(FIND "${diagnostic_source}"
    "bool acquireDFLightShadowProjection(" projection_acquire_at)
  if(gpu_acquire_at EQUAL -1 OR projection_acquire_at EQUAL -1 OR
      projection_acquire_at LESS gpu_acquire_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: GPU-bound shadow acquisition boundary could not be isolated")
  endif()
  math(EXPR gpu_acquire_length
    "${projection_acquire_at} - ${gpu_acquire_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${gpu_acquire_at}" "${gpu_acquire_length}" gpu_acquire_source)
  foreach(forbidden_gpu_acquire_text IN ITEMS
      "dFLightShadowDiagnosticSnapshot()"
      "shadowResourceDiagnosticSnapshot()"
      "scoped_lock")
    string(FIND "${gpu_acquire_source}"
      "${forbidden_gpu_acquire_text}" forbidden_gpu_acquire_at)
    if(NOT forbidden_gpu_acquire_at EQUAL -1)
      message(FATAL_ERROR
        "DFLight shadow diagnostic contract regression: GPU-bound shadow acquisition entered a locking/full-snapshot path: ${forbidden_gpu_acquire_text}")
    endif()
  endforeach()

  string(FIND "${diagnostic_source}"
    "void observeDFLightPixelShaderBinding(" shader_bind_observer_at)
  string(FIND "${diagnostic_source}"
    "bool acquireDFLightGpuBoundShadowResource(" shader_bind_observer_end)
  if(shader_bind_observer_at EQUAL -1 OR
      shader_bind_observer_end EQUAL -1 OR
      shader_bind_observer_end LESS shader_bind_observer_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: pixel-shader binding observer boundary could not be isolated")
  endif()
  math(EXPR shader_bind_observer_length
    "${shader_bind_observer_end} - ${shader_bind_observer_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${shader_bind_observer_at}" "${shader_bind_observer_length}"
    shader_bind_observer_source)
  string(FIND "${shader_bind_observer_source}"
    "publishDFLightGpuBinding(" shader_only_publication_at)
  if(NOT shader_only_publication_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: a shader-only bind published stale t3/t5/s5 state")
  endif()

  string(FIND "${diagnostic_source}"
    "void advanceDirectionalLightConstantCapture(" light_capture_at)
  string(FIND "${diagnostic_source}"
    "struct DFLightContextBindingState" light_capture_end)
  if(light_capture_at EQUAL -1 OR light_capture_end EQUAL -1 OR
      light_capture_end LESS light_capture_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: bounded directional-light constant capture boundary is missing")
  endif()
  math(EXPR light_capture_length
    "${light_capture_end} - ${light_capture_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${light_capture_at}" "${light_capture_length}" light_capture_source)
  string(FIND "${light_capture_source}"
    "context->CopyResource(" light_copy_at)
  string(FIND "${light_capture_source}"
    "context->Map(" light_map_at)
  string(FIND "${light_capture_source}"
    "D3D11_MAP_FLAG_DO_NOT_WAIT" light_nonblocking_at)
  if(light_copy_at EQUAL -1 OR light_map_at EQUAL -1 OR
      light_nonblocking_at EQUAL -1 OR light_map_at LESS light_copy_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: directional-light constants must copy before a non-blocking same-context map")
  endif()
endfunction()

if(DEFINED DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE)
  godrays_verify_dflight_shadow_diagnostic(
    "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}")
endif()
