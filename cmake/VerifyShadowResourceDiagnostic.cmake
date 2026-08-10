function(godrays_verify_shadow_resource_diagnostic source_path patch_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR
      "Shadow-resource diagnostic source is missing: ${source_path}")
  endif()
  if(NOT EXISTS "${patch_path}")
    message(FATAL_ERROR
      "Executable call-patch source is missing: ${patch_path}")
  endif()
  get_filename_component(patch_directory "${patch_path}" DIRECTORY)
  get_filename_component(patch_name "${patch_path}" NAME_WE)
  set(patch_header "${patch_directory}/${patch_name}.h")
  if(NOT EXISTS "${patch_header}")
    message(FATAL_ERROR
      "Executable call-patch header is missing: ${patch_header}")
  endif()

  file(READ "${source_path}" diagnostic_source)
  file(READ "${patch_path}" patch_source)
  file(READ "${patch_header}" patch_header_source)
  set(combined_source
    "${diagnostic_source}\n${patch_source}\n${patch_header_source}")

  foreach(required_text IN ITEMS
      "directionalShadowRenderRva = 0x290D640"
      "0x2844099"
      "0x2844154"
      "0x2847921"
      "directionalShadowRenderPrologue"
      "renderCallsiteBoundaries"
      "cascadeCountOffset = 0x190"
      "cascadeEntriesOffset = 0x198"
      "cascadeEntryStride = 0x110"
      "cascadeCameraOffset = 0x40"
      "cascadePrimaryExecutorOffset = 0x50"
      "cascadeSecondaryExecutorOffset = 0x58"
      "cascadeTexelScaleOffset = 0xE0"
      "cascadeRawFieldE8Offset = 0xE8"
      "cascadeRawFieldECOffset = 0xEC"
      "cascadeRawFieldF0Offset = 0xF0"
      "cascadeRawFieldF4Offset = 0xF4"
      "executorDispatchVtableOffset = 0x160"
      "threadedRendererPredicateRva = 0x1D4B6C0"
      "immediateExecutionPredicateRva = 0x27E0D50"
      "secondaryCommandModeRva = 0x27E0DC0"
      "threadedRendererPredicateIdentity"
      "immediateExecutionPredicateIdentity"
      "secondaryCommandModeIdentity"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "runtime::matchesProcessBytes("
      "runtime::callTargets("
      "directionalShadowRenderTarget"
      "callPatches[index].markPotentiallyInstalled()"
      "write_call<5>"
      "original != directionalShadowRenderTarget"
      "callPatches[index].captureInstalledBytes()"
      "rollbackAllCallPatches()"
      "patch.ownsCode()"
      "capturedD3D11Context()"
      "capturedD3D11Device()"
      "CreateDeferredContext("
      "#include <MinHook.h>"
      "outputMergerSetRenderTargetsVtableIndex = 33"
      "GetModuleHandleW(L\"d3d11.dll\")"
      "addressBelongsToModule"
      "MH_QueueEnableHook"
      "MH_ApplyQueued"
      "captureMinHookPatchIdentity"
      "outputMergerDetourPatchesOwned"
      "rollbackOutputMergerDetour()"
      "thread_local const ActiveDirectionalShadowScope*"
      "hookOutputMergerSetRenderTargets"
      "captureDepthBinding("
      "originalOutputMergerFor("
      "D3D11_DEVICE_CONTEXT_IMMEDIATE"
      "D3D11_DEVICE_CONTEXT_DEFERRED"
      "schedulingPathCounts"
      "correlationRearmed.compare_exchange_strong"
      "captureAttempts.store(0"
      "rearmCaptureForLateDirectionalShadow();"
      "outputMergerStrictPassThrough.store("
      "complete native COM vtables remain untouched"
      "prepareShadowResourceDiagnostic()"
      "CreateShaderResourceView"
      "maximumCaptureAttempts = 16384"
      "ReadProcessMemory"
      "observeExecutorIdentity("
      "dispatchOwnedByExecutable"
      "observedArraySliceMask("
      "fullArrayShaderResourceView"
      "latestProducerSequence"
      "shaderResourceViewCreated"
      "retainedResources")
    string(FIND "${combined_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Shadow-resource diagnostic contract regression: '${required_text}' is absent from the guarded diagnostic sources")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "RE::BSGraphics"
      "REL::ID("
      "REL::Offset("
      "REL::Relocation"
      "OMGetRenderTargets")
    string(FIND "${diagnostic_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Shadow-resource diagnostic contract regression: forbidden dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED SHADOW_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE)
  godrays_verify_shadow_resource_diagnostic(
    "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}")
endif()
