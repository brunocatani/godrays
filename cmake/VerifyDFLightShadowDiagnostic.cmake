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
      "pixelShaderShadowSlot = 5"
      "compiledMetadataOffset = 0x78"
      "compiledConstantGroupOffset = 0x160"
      "constantGroupStagingOffset = 0x10"
      "splitBlendMetadataOffset = 0x5F"
      "splitDistanceMetadataOffset = 0x60"
      "matrixMetadataOffset = 0x61"
      "projectionMetadataOffset = 0x63"
      "originalPixelShadowPacketCall"
      "0xE8, 0xC7, 0xD5, 0x00, 0x00"
      "packetSetupIdentity"
      "techniqueSetupIdentity"
      "activeShadowPacketPathIdentity"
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
      "runtime::matchesProcessBytes("
      "runtime::callTargets("
      "pixelShadowPacketPatch.configure("
      "pixelShadowPacketPatch.markPotentiallyInstalled()"
      "F4SE::GetTrampoline().write_call<5>("
      "pixelShadowPacketPatch.captureInstalledBytes()"
      "pixelShadowPacketPatch.rollback()"
      "originalTechniqueSetup("
      "originalPixelResourcePacketStage("
      "captureDirectionalConstants(pass, compiledProgram)"
      "directionalInvocations.fetch_add(1, std::memory_order_relaxed);"
      "buildBindingCapture("
      "publishBindingObservation(payload, failure)"
      "ownsTechniqueHook() && ownsPixelShadowPacketCall()"
      "auxiliary0 != 0 || auxiliary1 != 4 || auxiliary2 != 0"
      "payload.packetResourceEntry == payload.resolvedResourceEntry"
      "payload.resolvedShaderResourceView"
      "maximumQualifiedShadowResources = 8"
      "qualifiedShadowResourceOwners"
      "qualifiedShadowResourceCount.store("
      "currentQualifiedShadowResourceIndex.store("
      "selectQualifiedShadowResource(shaderResourceView)"
      "retainQualifiedShadowResource(shaderResourceView)"
      "acquireQualifiedDFLightShadowResource("
      "output = qualifiedShadowResourceOwners[index]"
      "acquireDFLightShadowProjection("
      "DFLightShadowProjectionSnapshot& output"
      "requiredMatrices"
      "captureWriter.test_and_set"
      "captureSequence.fetch_add"
      "bindingCaptureWriter.test_and_set"
      "bindingCaptureSequence.fetch_add"
      "maximumBindingCaptureAttempts = 16"
      "BindingCaptureFailure"
      "capturedBindingFailureStage.store("
      "queueFirstBindingCaptureReport()"
      "std::array<std::atomic_uint32_t, matrixFloatCount>"
      "QueueUserWorkItem("
      "reportFirstCapture"
      "reportFirstBindingCapture"
      "D3D11_SRV_DIMENSION_TEXTURE2DARRAY"
      "DXGI_FORMAT_R16_TYPELESS"
      "DXGI_FORMAT_R16_UNORM"
      "shadowResourceDiagnosticSnapshot()"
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
      "hookPixelShadowBind"
      "originalPixelResourceStage"
      "settledCaptureInterval"
      "rejectedCaptureInterval"
      "initialCaptureWindow"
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
  if(NOT binding_original_invocation_count EQUAL 1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: the native t5 staging function must be invoked exactly once by the hook")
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
    "captureDirectionalConstants(pass, compiledProgram)" capture_at REVERSE)
  if(hook_at EQUAL -1 OR original_at EQUAL -1 OR capture_at EQUAL -1 OR
      original_at LESS hook_at OR capture_at LESS original_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: observation must occur only after the native slot-3 function returns")
  endif()

  string(FIND "${diagnostic_source}"
    "void __fastcall hookPixelShadowPacketStage(" binding_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "originalPixelResourcePacketStage(" binding_original_at REVERSE)
  string(FIND "${diagnostic_source}"
    "buildBindingCapture(" binding_capture_at REVERSE)
  string(FIND "${diagnostic_source}"
    "publishBindingObservation(payload, failure)" binding_publish_at REVERSE)
  if(binding_hook_at EQUAL -1 OR binding_original_at EQUAL -1 OR
      binding_capture_at EQUAL -1 OR binding_publish_at EQUAL -1 OR
      binding_original_at LESS binding_hook_at OR
      binding_capture_at LESS binding_original_at OR
      binding_publish_at LESS binding_capture_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: t5 observation must occur only after the exact native staging call returns")
  endif()

  string(FIND "${diagnostic_source}"
    "BindingCaptureFailure buildBindingCapture(" binding_builder_at)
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
endfunction()

if(DEFINED DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE)
  godrays_verify_dflight_shadow_diagnostic(
    "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}")
endif()
