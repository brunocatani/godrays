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
      "cascadeProducerRva = 0x290DBD0"
      "cascadeSplitWriteRva = 0x290E781"
      "cascadeBoundsWriteRva = 0x290EA2B"
      "cascadeCameraTransformWriteRva = 0x290EBAC"
      "cascadeQuantizationWriteRva = 0x290EFB1"
      "cascadeCameraCropWriteRva = 0x290F591"
      "cascadeProjectionBuilderCallRva ="
      "0x2932134"
      "cascadeProjectionBuilderInstructionRva ="
      "0x2932153"
      "cascadeProjectionBuilderRva = 0x286F350"
      "originalCascadeProjectionBuilderCall"
      "projectionBuilderCaptureCapacity = 16"
      "normalizedProjectionMinimum = 0.0F"
      "normalizedProjectionMaximum = 1.0F"
      "cascadeProjectionBasisReadRva = 0x286F420"
      "cascadeProjectionPositionReadRva ="
      "0x286F5E7"
      "cascadeProjectionStoreRva = 0x286F74E"
      "cascadeProducerIdentity"
      "cascadeSplitWriteIdentity"
      "cascadeBoundsWriteIdentity"
      "cascadeCameraTransformWriteIdentity"
      "cascadeQuantizationWriteIdentity"
      "cascadeCameraCropWriteIdentity"
      "cascadeProjectionBuilderCallIdentity"
      "cascadeProjectionBasisReadIdentity"
      "cascadeProjectionPositionReadIdentity"
      "cascadeProjectionStoreIdentity"
      "AtomicProjectionBuilderCapture"
      "publishProjectionBuilderCapture("
      "normalizedProjectionBuilderCapture("
      "projectionBuilderCaptureRejects"
      "acquireProjectionBuilderCapture("
      "hookCascadeProjectionBuilder("
      "projectionBuilderCaptured"
      "cascadeProjectionBuilderPatch.configure("
      "cascadeProjectionBuilderPatch.markPotentiallyInstalled()"
      "cascadeProjectionBuilderPatch.captureInstalledBytes()"
      "cascadeProjectionBuilderPatch.rollback()"
      "cascadeProjectionBuilderPatch.ownsCode()"
      "cascadeCountOffset = 0x190"
      "cascadeEntriesOffset = 0x198"
      "cascadeSplitDistanceOffset = 0x240"
      "cascadeLightSpaceBoundsOffset = 0x250"
      "cascadeLightSpaceBoundsStride = 0x18"
      "cascadeEntryStride = 0x110"
      "cascadeNativeProjectionOffset = 0x00"
      "nativeProjectionPopulated"
      "captureCompletedCascadeProjection("
      "postRenderCascadeProjectionCaptured.compare_exchange_strong("
      "acquireDFLightShadowProjection("
      "dflightProjectionBefore.captureId"
      "dflightProjectionAfter.captureId"
      "advancedDuringRetainedRender={}"
      "Directional-shadow/DFLight synchronized matrix eye {} cascade {}"
      "cascadeCameraOffset = 0x40"
      "cascadePrimaryExecutorOffset = 0x50"
      "cascadeSecondaryExecutorOffset = 0x58"
      "cascadeTransformedVector0Offset = 0x70"
      "cascadeTransformedVector1Offset = 0x80"
      "cascadeTexelScaleOffset = 0xE0"
      "cascadeQuantizationDivisorOffset = 0xE4"
      "cascadeQuantizedBoundsOffset = 0xE8"
      "cascadeCameraTransformOffset = 0x30"
      "cascadeCameraPositionOffset = 0x60"
      "cascadeProjectionBasisOffset = 0x70"
      "cascadeProjectionBasisStride = 0x10"
      "cascadeProjectionPositionOffset = 0xA0"
      "cascadeCameraCropOffset = 0x214"
      "nativeProjectionHomogeneousTolerance = 1.0e-4F"
      "nativeProjectionDeterminantTolerance = 1.0e-18F"
      "projectionReconstructionAbsoluteTolerance = 1.0e-5F"
      "projectionReconstructionRelativeTolerance = 1.0e-6F"
      "isPopulatedNativeProjection("
      "std::fabs(values[15] - 1.0F)"
      "std::fabs(determinant) >"
      "compareDFLightProjectionReconstruction("
      "nativeProjection[row * 5]"
      "nativeProjection[12 + row]"
      ".sourceVectors[eye][row]"
      "Directional-shadow/DFLight reconstruction comparator"
      "GfsdkDirectionalShadowSource gfsdkSource"
      "reconstructionComparison.withinTolerance"
      "completedCascade.nativeProjectionPopulated"
      "completedCascade.nativeProjection"
      "acquireQualifiedDFLightShadowResource("
      "dflightProjectionAfter.qualifiedShadowResourceIndex"
      "textureDescription.Width == 8192"
      "textureDescription.Height == 8192"
      "std::popcount(gfsdkSource.cascadeMask)"
      "textureDescription.ArraySize >= activeCascadeCount"
      "textureDescription.ArraySize <= dFLightCascadeCount"
      "textureDescription.Format == DXGI_FORMAT_R16_TYPELESS"
      "viewDescription.Format == DXGI_FORMAT_R16_UNORM"
      "D3D11_SRV_DIMENSION_TEXTURE2DARRAY"
      "viewDescription.Texture2DArray.FirstArraySlice == 0"
      "assembleGfsdkShadowMapDesc(gfsdkSource)"
      "GFSDK ShadowMapDesc assembly"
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
      "matchesCascadeTransformContract("
      "cascadeTransformContractVerified.store("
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
      "pixelShaderSetResourcesVtableIndex = 8"
      "pixelShaderSetSamplersVtableIndex = 10"
      "createPixelShaderVtableIndex = 15"
      "pixelShaderSetShaderVtableIndex = 9"
      "drawIndexedVtableIndex = 12"
      "drawVtableIndex = 13"
      "drawIndexedInstancedVtableIndex = 20"
      "drawInstancedVtableIndex = 21"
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
      "PixelShaderResourceDetour"
      "readPixelShaderResourceTarget("
      "hookPixelShaderSetResources("
      "originalPixelShaderResourceFor("
      "observeDFLightPixelShaderResourceBinding("
      "PixelShaderSamplerDetour"
      "readPixelShaderSamplerTarget("
      "hookPixelShaderSetSamplers("
      "originalPixelShaderSamplerFor("
      "observeDFLightPixelShaderSamplerBinding("
      "PixelShaderCreationDetour"
      "PixelShaderBindDetour"
      "readPixelShaderCreationTarget("
      "readPixelShaderBindTarget("
      "hookCreatePixelShader("
      "hookPixelShaderSetShader("
      "originalPixelShaderBindFor("
      "gfsdkResourceProbeOwnsVisibleFrame("
      "context,"
      "currentDepthResourceFrameEpoch()"
      "isSunbeamsStereoPixelShader(shader)"
      "selectSunbeamsNativeCompositePixelShader(shader)"
      "nativeHandoff ? nullptr : classInstances"
      "nativeHandoff ? 0u : classInstanceCount"
      "observeGfsdkVisibleOutputPixelShaderBinding("
      "ScopedGfsdkVisibleOutputBinding nativeOutputBinding("
      "DrawIndexedDetour"
      "DrawDetour"
      "DrawIndexedInstancedDetour"
      "DrawInstancedDetour"
      "readDrawIndexedTarget("
      "readDrawTarget("
      "readDrawIndexedInstancedTarget("
      "readDrawInstancedTarget("
      "hookDrawIndexed("
      "hookDraw("
      "hookDrawIndexedInstanced("
      "hookDrawInstanced("
      "originalDrawIndexedFor("
      "originalDrawFor("
      "originalDrawIndexedInstancedFor("
      "originalDrawInstancedFor("
      "observeDFLightDrawCompletion("
      "observeDFCompositeDrawCompletion("
      "DFLightDrawMethod::drawIndexed"
      "DFLightDrawMethod::draw"
      "DFLightDrawMethod::drawIndexedInstanced"
      "DFLightDrawMethod::drawInstanced"
      "originalForContext("
      "context->GetType()"
      "(detour.contextTypeMask & contextTypeMask) == 0"
      "matchingOriginal && matchingOriginal != detour.original"
      "contextTypeDispatchFallbacks.fetch_add("
      "ScopedShadowResourceObservationSuppression"
      "shadowResourceObservationSuppressed"
      "observeDFLightPixelShaderCreated("
      "observeDFLightPixelShaderBinding("
      "observeDFCompositePixelShaderCreated("
      "observeDFCompositePixelShaderTransition("
      "observeDFCompositePixelShaderBinding("
      "pixelShaderSamplerPatches"
      "pixelShaderResourceWitnessEnabled.store("
      "pixelShaderResourceWitnessEnabled.load("
      "pixelShaderResourcePatches"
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
      "finiteValues("
      "orderedLightSpaceBounds("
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

  string(FIND "${diagnostic_source}"
    "template <class Detour, std::size_t Capacity>" resolver_start)
  string(FIND "${diagnostic_source}"
    "[[nodiscard]] bool readPixelShaderResourceTarget(" resolver_end)
  if(resolver_start EQUAL -1 OR resolver_end EQUAL -1 OR
      NOT resolver_start LESS resolver_end)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: context-aware trampoline resolver boundary could not be isolated")
  endif()
  math(EXPR resolver_length "${resolver_end} - ${resolver_start}")
  string(SUBSTRING "${diagnostic_source}"
    ${resolver_start} ${resolver_length} resolver_source)
  foreach(required_resolver_text IN ITEMS
      "detours[index].target == target"
      "context->GetType()"
      "const auto contextTypeMask = 1u << contextType"
      "(detour.contextTypeMask & contextTypeMask) == 0"
      "matchingOriginal && matchingOriginal != detour.original"
      "return nullptr"
      "return matchingOriginal")
    string(FIND "${resolver_source}" "${required_resolver_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Shadow-resource diagnostic contract regression: fail-closed context fallback '${required_resolver_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "RE::BSGraphics"
      "REL::ID("
      "REL::Offset("
      "REL::Relocation"
      "cascadeRawField"
      "OMGetRenderTargets"
      "PSGetShader(")
    string(FIND "${diagnostic_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Shadow-resource diagnostic contract regression: forbidden dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()

  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookOutputMergerSetRenderTargets(" om_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookPixelShaderSetResources(" om_hook_end REVERSE)
  if(om_hook_at EQUAL -1 OR om_hook_end EQUAL -1 OR
      NOT om_hook_at LESS om_hook_end)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: output-merger hook boundary could not be isolated")
  endif()
  math(EXPR om_hook_length "${om_hook_end} - ${om_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    ${om_hook_at} ${om_hook_length} om_hook_source)
  foreach(required_om_hook_text IN ITEMS
      "!shadowResourceObservationSuppressed"
      "captureDepthBinding("
      "originalOutputMergerFor(context)"
      "original(")
    string(FIND "${om_hook_source}" "${required_om_hook_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Shadow-resource diagnostic contract regression: output-merger hook contract '${required_om_hook_text}' is absent")
    endif()
  endforeach()

  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookPixelShaderSetResources(" ps_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "class ScopedDirectionalShadowCapture" ps_hook_end)
  if(ps_hook_at EQUAL -1 OR ps_hook_end EQUAL -1 OR
      ps_hook_end LESS ps_hook_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: pixel-resource hook boundary could not be isolated")
  endif()
  math(EXPR ps_hook_length "${ps_hook_end} - ${ps_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${ps_hook_at}" "${ps_hook_length}" ps_hook_source)
  string(FIND "${ps_hook_source}"
    "original(context, startSlot, viewCount, views);" ps_original_at)
  string(FIND "${ps_hook_source}"
    "observeDFLightPixelShaderResourceBinding(" ps_observer_at)
  string(FIND "${ps_hook_source}"
    "!shadowResourceObservationSuppressed" ps_suppression_at)
  if(ps_original_at EQUAL -1 OR ps_observer_at EQUAL -1 OR
      ps_suppression_at EQUAL -1 OR
      ps_observer_at LESS ps_original_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: pixel-resource observation must occur only after the original D3D11 call returns")
  endif()
  math(EXPR ps_original_tail_at "${ps_original_at} + 1")
  string(SUBSTRING "${ps_hook_source}"
    "${ps_original_tail_at}" -1 ps_original_tail)
  string(FIND "${ps_original_tail}"
    "original(context, startSlot, viewCount, views)" ps_second_original_at)
  if(NOT ps_second_original_at EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: pixel-resource hook must forward the original D3D11 call exactly once")
  endif()

  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookPixelShaderSetSamplers(" ps_sampler_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "class ScopedDirectionalShadowCapture" ps_sampler_hook_end)
  if(ps_sampler_hook_at EQUAL -1 OR ps_sampler_hook_end EQUAL -1 OR
      ps_sampler_hook_end LESS ps_sampler_hook_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: pixel-sampler hook boundary could not be isolated")
  endif()
  math(EXPR ps_sampler_hook_length
    "${ps_sampler_hook_end} - ${ps_sampler_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${ps_sampler_hook_at}" "${ps_sampler_hook_length}" ps_sampler_hook_source)
  string(FIND "${ps_sampler_hook_source}"
    "original(context, startSlot, samplerCount, samplers);"
    ps_sampler_original_at)
  string(FIND "${ps_sampler_hook_source}"
    "observeDFLightPixelShaderSamplerBinding(" ps_sampler_observer_at)
  string(FIND "${ps_sampler_hook_source}"
    "!shadowResourceObservationSuppressed" ps_sampler_suppression_at)
  if(ps_sampler_original_at EQUAL -1 OR ps_sampler_observer_at EQUAL -1 OR
      ps_sampler_suppression_at EQUAL -1 OR
      ps_sampler_observer_at LESS ps_sampler_original_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: pixel-sampler observation must occur only after the original D3D11 call returns")
  endif()
  math(EXPR ps_sampler_original_tail_at "${ps_sampler_original_at} + 1")
  string(SUBSTRING "${ps_sampler_hook_source}"
    "${ps_sampler_original_tail_at}" -1 ps_sampler_original_tail)
  string(FIND "${ps_sampler_original_tail}"
    "original(context, startSlot, samplerCount, samplers)"
    ps_sampler_second_original_at)
  if(NOT ps_sampler_second_original_at EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: pixel-sampler hook must forward the original D3D11 call exactly once")
  endif()

  string(FIND "${diagnostic_source}"
    "HRESULT STDMETHODCALLTYPE hookCreatePixelShader(" ps_create_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookPixelShaderSetShader(" ps_bind_hook_at REVERSE)
  if(ps_create_hook_at EQUAL -1 OR ps_bind_hook_at EQUAL -1 OR
      ps_bind_hook_at LESS ps_create_hook_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: CreatePixelShader hook boundary could not be isolated")
  endif()
  math(EXPR ps_create_hook_length
    "${ps_bind_hook_at} - ${ps_create_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${ps_create_hook_at}" "${ps_create_hook_length}" ps_create_hook_source)
  string(FIND "${ps_create_hook_source}"
    "auto result = original(" ps_create_original_at)
  string(FIND "${ps_create_hook_source}"
    "if (selection.replacementSelected && FAILED(result))"
    ps_create_fallback_guard_at)
  if(NOT ps_create_fallback_guard_at EQUAL -1)
    string(SUBSTRING "${ps_create_hook_source}"
      "${ps_create_fallback_guard_at}" -1 ps_create_fallback_tail)
    string(FIND "${ps_create_fallback_tail}"
      "result = original(" ps_create_fallback_relative_at)
    if(NOT ps_create_fallback_relative_at EQUAL -1)
      math(EXPR ps_create_fallback_at
        "${ps_create_fallback_guard_at} + ${ps_create_fallback_relative_at}")
    else()
      set(ps_create_fallback_at -1)
    endif()
  else()
    set(ps_create_fallback_at -1)
  endif()
  string(FIND "${ps_create_hook_source}"
    "observeDFLightPixelShaderCreated(" ps_create_observer_at)
  string(FIND "${ps_create_hook_source}"
    "observeDFCompositePixelShaderCreated(" ps_create_dfcomposite_at)
  string(FIND "${ps_create_hook_source}"
    "!shadowResourceObservationSuppressed" ps_create_suppression_at)
  string(FIND "${ps_create_hook_source}"
    "acquireSunbeamsNativeCompositeBytecode()"
    ps_create_native_composite_acquire_at)
  string(FIND "${ps_create_hook_source}"
    "recordSunbeamsNativeCompositeCreation("
    ps_create_native_composite_record_at)
  if(ps_create_original_at EQUAL -1 OR ps_create_observer_at EQUAL -1 OR
      ps_create_dfcomposite_at EQUAL -1 OR
      ps_create_fallback_guard_at EQUAL -1 OR
      ps_create_fallback_at EQUAL -1 OR
      ps_create_native_composite_acquire_at EQUAL -1 OR
      ps_create_native_composite_record_at EQUAL -1 OR
      ps_create_suppression_at EQUAL -1 OR
      ps_create_fallback_guard_at LESS ps_create_original_at OR
      ps_create_fallback_at LESS ps_create_fallback_guard_at OR
      ps_create_native_composite_acquire_at LESS ps_create_fallback_at OR
      ps_create_native_composite_record_at LESS
        ps_create_native_composite_acquire_at OR
      ps_create_observer_at LESS ps_create_native_composite_record_at OR
      ps_create_dfcomposite_at LESS ps_create_native_composite_record_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: exact shader creation must be observed only after the selected D3D11 call, guarded stock fallback, and guarded native final-composite creation return")
  endif()
  string(LENGTH "result = original(" ps_create_fallback_length)
  math(EXPR ps_create_original_tail_at
    "${ps_create_fallback_at} + ${ps_create_fallback_length}")
  string(SUBSTRING "${ps_create_hook_source}"
    "${ps_create_original_tail_at}" -1 ps_create_original_tail)
  string(FIND "${ps_create_original_tail}"
    "original(" ps_create_native_composite_original_at)
  if(ps_create_native_composite_original_at EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: CreatePixelShader hook is missing the bounded native final-composite creation")
  endif()
  string(LENGTH "original(" ps_create_original_length)
  math(EXPR ps_create_native_composite_tail_at
    "${ps_create_native_composite_original_at} + ${ps_create_original_length}")
  string(SUBSTRING "${ps_create_original_tail}"
    "${ps_create_native_composite_tail_at}" -1
    ps_create_native_composite_original_tail)
  string(FIND "${ps_create_native_composite_original_tail}"
    "original(" ps_create_unbounded_original_at)
  if(NOT ps_create_unbounded_original_at EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: CreatePixelShader hook contains an unbounded call beyond its selected creation, guarded stock fallback, and guarded native final-composite creation")
  endif()

  string(SUBSTRING "${diagnostic_source}"
    "${ps_bind_hook_at}" -1 ps_bind_hook_tail)
  string(FIND "${ps_bind_hook_tail}"
    "void STDMETHODCALLTYPE hookDrawIndexed(" ps_bind_hook_length)
  if(ps_bind_hook_length EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: PSSetShader hook boundary could not be isolated")
  endif()
  string(SUBSTRING "${ps_bind_hook_tail}"
    0 "${ps_bind_hook_length}" ps_bind_hook_source)
  string(FIND "${ps_bind_hook_source}"
    "original(" ps_bind_original_at)
  string(FIND "${ps_bind_hook_source}"
    "observeDFLightPixelShaderBinding(" ps_bind_observer_at)
  string(FIND "${ps_bind_hook_source}"
    "observeDFCompositePixelShaderTransition(" ps_bind_transition_at)
  string(FIND "${ps_bind_hook_source}"
    "observeDFCompositePixelShaderBinding(" ps_bind_dfcomposite_at)
  string(FIND "${ps_bind_hook_source}"
    "!shadowResourceObservationSuppressed" ps_bind_suppression_at)
  if(ps_bind_original_at EQUAL -1 OR ps_bind_observer_at EQUAL -1 OR
      ps_bind_transition_at EQUAL -1 OR
      ps_bind_dfcomposite_at EQUAL -1 OR
      ps_bind_suppression_at EQUAL -1 OR
      NOT ps_bind_transition_at LESS ps_bind_original_at OR
      ps_bind_observer_at LESS ps_bind_original_at OR
      ps_bind_dfcomposite_at LESS ps_bind_original_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: DFComposite family completion must run before the original PSSetShader call, while new shader bindings must be observed only after it returns")
  endif()
  math(EXPR ps_bind_original_tail_at "${ps_bind_original_at} + 1")
  string(SUBSTRING "${ps_bind_hook_source}"
    "${ps_bind_original_tail_at}" -1 ps_bind_original_tail)
  string(FIND "${ps_bind_original_tail}"
    "original(" ps_bind_second_original_at)
  if(NOT ps_bind_second_original_at EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: PSSetShader hook must forward the original D3D11 call exactly once")
  endif()

  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookDrawIndexed(" draw_indexed_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookDraw(" draw_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookDrawIndexedInstanced("
    draw_indexed_instanced_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "void STDMETHODCALLTYPE hookDrawInstanced("
    draw_instanced_hook_at REVERSE)
  string(FIND "${diagnostic_source}"
    "class ScopedDirectionalShadowCapture" draw_hook_end)
  if(draw_indexed_hook_at EQUAL -1 OR draw_hook_at EQUAL -1 OR
      draw_indexed_instanced_hook_at EQUAL -1 OR
      draw_instanced_hook_at EQUAL -1 OR
      draw_hook_end EQUAL -1 OR
      NOT draw_indexed_hook_at LESS draw_hook_at OR
      NOT draw_hook_at LESS draw_indexed_instanced_hook_at OR
      NOT draw_indexed_instanced_hook_at LESS draw_instanced_hook_at OR
      NOT draw_instanced_hook_at LESS draw_hook_end)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: draw-hook boundaries could not be isolated")
  endif()
  math(EXPR draw_indexed_hook_length
    "${draw_hook_at} - ${draw_indexed_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${draw_indexed_hook_at}" "${draw_indexed_hook_length}"
    draw_indexed_hook_source)
  math(EXPR draw_hook_length
    "${draw_indexed_instanced_hook_at} - ${draw_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${draw_hook_at}" "${draw_hook_length}" draw_hook_source)
  math(EXPR draw_indexed_instanced_hook_length
    "${draw_instanced_hook_at} - ${draw_indexed_instanced_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${draw_indexed_instanced_hook_at}"
    "${draw_indexed_instanced_hook_length}"
    draw_indexed_instanced_hook_source)
  math(EXPR draw_instanced_hook_length
    "${draw_hook_end} - ${draw_instanced_hook_at}")
  string(SUBSTRING "${diagnostic_source}"
    "${draw_instanced_hook_at}" "${draw_instanced_hook_length}"
    draw_instanced_hook_source)
  string(FIND "${draw_indexed_hook_source}"
    "original(" draw_indexed_original_at)
  string(FIND "${draw_indexed_hook_source}"
    "DFLightDrawMethod::drawIndexed);" draw_indexed_observer_at)
  string(FIND "${draw_indexed_hook_source}"
    "observeDFCompositeDrawCompletion(" draw_indexed_dfcomposite_at)
  string(FIND "${draw_hook_source}"
    "original(context, vertexCount, startVertexLocation);" draw_original_at)
  string(FIND "${draw_hook_source}"
    "DFLightDrawMethod::draw);" draw_observer_at)
  string(FIND "${draw_hook_source}"
    "observeDFCompositeDrawCompletion(" draw_dfcomposite_at)
  string(FIND "${draw_indexed_instanced_hook_source}"
    "original("
    draw_indexed_instanced_original_at)
  string(FIND "${draw_indexed_instanced_hook_source}"
    "DFLightDrawMethod::drawIndexedInstanced);"
    draw_indexed_instanced_observer_at)
  string(FIND "${draw_indexed_instanced_hook_source}"
    "observeDFCompositeDrawCompletion("
    draw_indexed_instanced_dfcomposite_at)
  string(FIND "${draw_instanced_hook_source}"
    "original(" draw_instanced_original_at)
  string(FIND "${draw_instanced_hook_source}"
    "DFLightDrawMethod::drawInstanced);" draw_instanced_observer_at)
  string(FIND "${draw_instanced_hook_source}"
    "observeDFCompositeDrawCompletion(" draw_instanced_dfcomposite_at)
  if(draw_indexed_original_at EQUAL -1 OR
      draw_indexed_observer_at EQUAL -1 OR
      draw_indexed_dfcomposite_at EQUAL -1 OR
      draw_original_at EQUAL -1 OR draw_observer_at EQUAL -1 OR
      draw_dfcomposite_at EQUAL -1 OR
      draw_indexed_instanced_original_at EQUAL -1 OR
      draw_indexed_instanced_observer_at EQUAL -1 OR
      draw_indexed_instanced_dfcomposite_at EQUAL -1 OR
      draw_instanced_original_at EQUAL -1 OR
      draw_instanced_observer_at EQUAL -1 OR
      draw_instanced_dfcomposite_at EQUAL -1 OR
      draw_indexed_observer_at LESS draw_indexed_original_at OR
      draw_indexed_dfcomposite_at LESS draw_indexed_original_at OR
      draw_observer_at LESS draw_original_at OR
      draw_dfcomposite_at LESS draw_original_at OR
      draw_indexed_instanced_observer_at LESS
        draw_indexed_instanced_original_at OR
      draw_indexed_instanced_dfcomposite_at LESS
        draw_indexed_instanced_original_at OR
      draw_instanced_observer_at LESS draw_instanced_original_at OR
      draw_instanced_dfcomposite_at LESS draw_instanced_original_at)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: DFLight and DFComposite observation must occur only after each original D3D11 draw returns")
  endif()
  math(EXPR draw_indexed_tail_at "${draw_indexed_original_at} + 1")
  string(SUBSTRING "${draw_indexed_hook_source}"
    "${draw_indexed_tail_at}" -1 draw_indexed_tail)
  string(FIND "${draw_indexed_tail}" "original(" draw_indexed_second_at)
  math(EXPR draw_tail_at "${draw_original_at} + 1")
  string(SUBSTRING "${draw_hook_source}"
    "${draw_tail_at}" -1 draw_tail)
  string(FIND "${draw_tail}" "original(" draw_second_at)
  math(EXPR draw_indexed_instanced_tail_at
    "${draw_indexed_instanced_original_at} + 1")
  string(SUBSTRING "${draw_indexed_instanced_hook_source}"
    "${draw_indexed_instanced_tail_at}" -1 draw_indexed_instanced_tail)
  string(FIND "${draw_indexed_instanced_tail}"
    "original(" draw_indexed_instanced_second_at)
  math(EXPR draw_instanced_tail_at "${draw_instanced_original_at} + 1")
  string(SUBSTRING "${draw_instanced_hook_source}"
    "${draw_instanced_tail_at}" -1 draw_instanced_tail)
  string(FIND "${draw_instanced_tail}" "original(" draw_instanced_second_at)
  if(NOT draw_indexed_second_at EQUAL -1 OR
      NOT draw_second_at EQUAL -1 OR
      NOT draw_indexed_instanced_second_at EQUAL -1 OR
      NOT draw_instanced_second_at EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource diagnostic contract regression: each draw hook must forward its original exactly once")
  endif()
endfunction()

if(DEFINED SHADOW_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE)
  godrays_verify_shadow_resource_diagnostic(
    "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}")
endif()
