function(godrays_verify_dflight_shadow_diagnostic source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR
      "DFLight shadow diagnostic source is missing: ${source_path}")
  endif()

  file(READ "${source_path}" diagnostic_source)
  foreach(required_text IN ITEMS
      "dFLightVtableRva = 0x030BF3C8"
      "techniqueSetupSlot = 3"
      "techniqueSetupRva = 0x02922810"
      "geometrySetupSlot = 9"
      "geometrySetupRva = 0x0291DCA0"
      "passDescriptorOffset = 0x48"
      "passShadowOwnerHandleOffset = 0x38"
      "passCascadeIndexOffset = 0x4D"
      "directionalDescriptorMask = 0x00000003"
      "ambientDescriptorMask = 0x00020000"
      "characterDescriptorMask = 0x04000000"
      "ownerSelectionRva = 0x029205CF"
      "shadowBindingPairRva = 0x029208D3"
      "resourceResolverRva = 0x01DBA470"
      "pixelShaderDirectWrapperRva = 0x01D90BE2"
      "shadowOwnerEntriesOffset = 0x198"
      "cascadeEntryStride = 0x110"
      "cascadeEntryResourceIdOffset = 0x60"
      "resourceIdRemapRva = 0x038AD60C"
      "resourceTableRva = 0x0623B960"
      "resourceTableStride = 0x98"
      "activeRendererContextRva = 0x06235AC8"
      "fallbackRendererContextRva = 0x06235AC0"
      "rendererStateOffset = 0x1EE0"
      "pixelShaderResourceCacheOffset = 0x3E0"
      "pixelShaderShadowSlot = 5"
      "compiledMetadataOffset = 0x78"
      "compiledConstantGroupOffset = 0x160"
      "constantGroupStagingOffset = 0x10"
      "splitBlendMetadataOffset = 0x5F"
      "splitDistanceMetadataOffset = 0x60"
      "matrixMetadataOffset = 0x61"
      "projectionMetadataOffset = 0x63"
      "techniqueSetupIdentity"
      "geometrySetupIdentity"
      "ownerSelectionIdentity"
      "shadowBindingPairIdentity"
      "resourceResolverIdentity"
      "pixelShaderDirectWrapperIdentity"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "VirtualQuery("
      "VirtualProtect("
      "InterlockedCompareExchangePointer("
      "std::memcmp("
      "originalTechniqueSetup("
      "originalGeometrySetup("
      "captureDirectionalConstants(pass, compiledProgram)"
      "captureBindingCandidate(pass)"
      "captureWriter.test_and_set"
      "captureSequence.fetch_add"
      "bindingCaptureWriter.test_and_set"
      "bindingCaptureSequence.fetch_add"
      "maximumBindingCaptureAttempts = 16"
      "BindingCaptureFailure"
      "capturedBindingFailureStage.store("
      "publishBindingObservation(payload, failure)"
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
    "originalGeometrySetup\\(" geometry_original_invocations
    "${diagnostic_source}")
  list(LENGTH geometry_original_invocations
    geometry_original_invocation_count)
  if(NOT geometry_original_invocation_count EQUAL 1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: the native slot-9 function must be invoked exactly once by the hook")
  endif()

  string(FIND "${diagnostic_source}"
    "void __fastcall hookTechniqueSetup(" hook_at)
  string(FIND "${diagnostic_source}"
    "originalTechniqueSetup(" original_at)
  string(FIND "${diagnostic_source}"
    "captureDirectionalConstants(pass, compiledProgram)" capture_at)
  if(hook_at EQUAL -1 OR original_at EQUAL -1 OR capture_at EQUAL -1 OR
      original_at LESS hook_at OR capture_at LESS original_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: observation must occur only after the native slot-3 function returns")
  endif()

  string(FIND "${diagnostic_source}"
    "void __fastcall hookGeometrySetup(" geometry_hook_at)
  string(FIND "${diagnostic_source}"
    "originalGeometrySetup(" geometry_original_at)
  string(FIND "${diagnostic_source}"
    "captureBindingCandidate(pass)" binding_capture_at)
  if(geometry_hook_at EQUAL -1 OR geometry_original_at EQUAL -1 OR
      binding_capture_at EQUAL -1 OR
      geometry_original_at LESS geometry_hook_at OR
      binding_capture_at LESS geometry_original_at)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: t5 observation must occur only after the native slot-9 function returns")
  endif()

  string(FIND "${diagnostic_source}"
    "void captureBindingCandidate(" binding_candidate_at)
  if(binding_candidate_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: slot-9 candidate boundary could not be isolated")
  endif()
  string(SUBSTRING "${diagnostic_source}"
    "${binding_candidate_at}" -1 binding_candidate_tail)
  string(FIND "${binding_candidate_tail}"
    "void __fastcall hookTechniqueSetup(" binding_candidate_end)
  if(binding_candidate_end EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: slot-9 candidate boundary could not be isolated")
  endif()
  string(SUBSTRING "${binding_candidate_tail}"
    0 "${binding_candidate_end}" binding_candidate_source)
  foreach(forbidden_candidate_filter IN ITEMS
      "directionalDescriptorMask"
      "ambientDescriptorMask"
      "characterDescriptorMask")
    string(FIND "${binding_candidate_source}"
      "${forbidden_candidate_filter}" candidate_filter_at)
    if(NOT candidate_filter_at EQUAL -1)
      message(FATAL_ERROR
        "DFLight shadow diagnostic contract regression: slot-9 candidate capture must not reuse slot-3 descriptor masks")
    endif()
  endforeach()

  string(SUBSTRING "${diagnostic_source}" "${hook_at}" -1 hook_tail)
  string(FIND "${hook_tail}" "void readPublishedCapture(" hook_end)
  if(hook_end EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: hook boundary could not be isolated")
  endif()
  string(SUBSTRING "${hook_tail}" 0 "${hook_end}" hook_source)
  string(FIND "${hook_source}" "logging::" renderer_log_at)
  if(NOT renderer_log_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: blocking logging entered the renderer hook boundary")
  endif()


  string(SUBSTRING "${diagnostic_source}"
    "${geometry_hook_at}" -1 geometry_hook_tail)
  string(FIND "${geometry_hook_tail}"
    "void readPublishedCapture(" geometry_hook_end)
  if(geometry_hook_end EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: slot-9 hook boundary could not be isolated")
  endif()
  string(SUBSTRING "${geometry_hook_tail}"
    0 "${geometry_hook_end}" geometry_hook_source)
  string(FIND "${geometry_hook_source}" "logging::" geometry_log_at)
  if(NOT geometry_log_at EQUAL -1)
    message(FATAL_ERROR
      "DFLight shadow diagnostic contract regression: blocking logging entered the slot-9 renderer hook boundary")
  endif()
endfunction()

if(DEFINED DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE)
  godrays_verify_dflight_shadow_diagnostic(
    "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}")
endif()
