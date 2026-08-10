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
      "passDescriptorOffset = 0x48"
      "directionalDescriptorMask = 0x00000003"
      "ambientDescriptorMask = 0x00020000"
      "characterDescriptorMask = 0x04000000"
      "compiledMetadataOffset = 0x78"
      "compiledConstantGroupOffset = 0x160"
      "constantGroupStagingOffset = 0x10"
      "splitBlendMetadataOffset = 0x5F"
      "splitDistanceMetadataOffset = 0x60"
      "matrixMetadataOffset = 0x61"
      "projectionMetadataOffset = 0x63"
      "techniqueSetupIdentity"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "VirtualQuery("
      "VirtualProtect("
      "InterlockedCompareExchangePointer("
      "std::memcmp("
      "originalTechniqueSetup("
      "captureDirectionalConstants(pass, compiledProgram)"
      "captureWriter.test_and_set"
      "captureSequence.fetch_add"
      "std::array<std::atomic_uint32_t, matrixFloatCount>"
      "QueueUserWorkItem("
      "reportFirstCapture"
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
endfunction()

if(DEFINED DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE)
  godrays_verify_dflight_shadow_diagnostic(
    "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}")
endif()
