function(godrays_verify_gfsdk_resource_probe
    source_path
    header_path
    compositor_path
    loader_path
    shadow_path
    dflight_path
    dfcomposite_source_path
    dfcomposite_header_path
    dfcomposite_model_path
    hdr_model_path)
  foreach(path IN ITEMS
      "${source_path}"
      "${header_path}"
      "${compositor_path}"
      "${loader_path}"
      "${shadow_path}"
      "${dflight_path}"
      "${dfcomposite_source_path}"
      "${dfcomposite_header_path}"
      "${dfcomposite_model_path}"
      "${hdr_model_path}")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR "GFSDK resource probe input is missing: ${path}")
    endif()
  endforeach()

  file(READ "${source_path}" probe_source)
  file(READ "${header_path}" probe_header)
  file(READ "${compositor_path}" compositor_source)
  file(READ "${loader_path}" loader_source)
  file(READ "${shadow_path}" shadow_source)
  file(READ "${dflight_path}" dflight_source)
  file(READ "${dfcomposite_source_path}" dfcomposite_source)
  file(READ "${dfcomposite_header_path}" dfcomposite_header)
  file(READ "${dfcomposite_model_path}" dfcomposite_model)
  file(READ "${hdr_model_path}" hdr_model)
  set(probe_contract
    "${probe_header}\n${probe_source}\n${dfcomposite_header}\n${dfcomposite_source}\n${dfcomposite_model}\n${hdr_model}")

  foreach(required_text IN ITEMS
      "probeDistanceScale = 1.0F"
      "probeTechnique = 0u"
      "probeBufferSize = 1u"
      "probeEnable = true"
      "probeQuality = 1u"
      "readbackGridWidth = 32u"
      "readbackGridHeight = 32u"
      "readbackAttemptLimit = 120u"
      "DXGI_FORMAT_R11G11B10_FLOAT"
      "DXGI_FORMAT_R24G8_TYPELESS"
      "DXGI_FORMAT_D24_UNORM_S8_UINT"
      "DXGI_FORMAT_R24_UNORM_X8_TYPELESS"
      "D3D11_DSV_DIMENSION_TEXTURE2DMS"
      "D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE"
      "D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE"
      "readbackDescription.Usage = D3D11_USAGE_STAGING"
      "readbackDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ"
      "ID3D11Device1"
      "ID3D11DeviceContext1"
      "CreateDeviceContextState("
      "SwapDeviceContextState("
      "ScopedContextState isolatedState("
      "std::unique_lock lock(state.mutex, std::try_to_lock)"
      "api.beginAccumulation("
      "api.getInternalDepth("
      "api.renderVolume("
      "api.endAccumulation("
      "api.applyLighting("
      "context->CopyResource("
      "context->CopySubresourceRegion("
      "context->Map("
      "D3D11_MAP_FLAG_DO_NOT_WAIT"
      "DXGI_ERROR_WAS_STILL_DRAWING"
      "context->Unmap("
      "sampleReadback("
      "decodeR11G11B10Float("
      "absoluteHdrDifference("
      "sampleSceneTargetReadback("
      "finishDFLightSceneTargetReadback("
      "readbackStatus("
      "snapshot.differingSamples"
      "output.changedSamples"
      "output.maximumInputOutputChannelDelta"
      "state.inputSampledPixels"
      "resources.inputReadbackTexture.Get()"
      "submittedColor"
      "submittedDepth"
      "sceneDepthFrameEpoch"
      "sceneInputsCopied"
      "observeGfsdkDFLightDrawCompletion("
      "dflightSceneDrawCompletions"
      "dflightSceneDrawMethod"
      "drawMethod"
      "context->OMGetRenderTargets("
      "state.dflightSceneReadbackPending"
      "dflightSceneCaptureCompleted"
      "DFLight scene-target capture:"
      "if (output.internalDepthValid)"
      "output.renderVolumeStatus == gfsdkSuccess &&"
      "output.endStatus == gfsdkSuccess"
      "state.shadowSource.Get()"
      "resources.colorTarget.Get()"
      "resources.depthSource.Get()"
      "&state.pass.postProcessEyes[eyeIndex]"
      "state.pass.upsampleQuality"
      "state.pass.applyBlendFactor"
      "ApplyLighting=[upsampleQuality={},blend={},blendState=null]"
      "Qualification completed on plugin-owned eye targets"
      "publishVisibleOutputs("
      "colorSource.GetAddressOf()"
      "inputSource.GetAddressOf()"
      "resources.inputTexture.Get()"
      "resources.colorTexture.Get(),\n                    resources.inputTexture.Get()"
      "observeGfsdkVisibleOutputPixelShaderBinding("
      "ScopedGfsdkVisibleOutputBinding::ScopedGfsdkVisibleOutputBinding("
      "isSunbeamsNativeCompositePixelShader(shader)"
      "visibleOutputActiveContext"
      "visibleInputSources"
      "std::array<ID3D11ShaderResourceView*, 4> outputs"
      "context_->PSSetShaderResources("
      "visibleOutputSources"
      "no Fallout or OpenVR image was modified at the DFComposite stage"
      "state.snapshot.visibleReady"
      "state.snapshot.visibleTerminal"
      "state.snapshot.visibleFrames"
      "std::atomic_uint64_t visibleCompositionFrameEpoch"
      "state.visibleCompositionFrameEpoch.store("
      "visibleCompositionInputOwner"
      "std::atomic<IUnknown*> visibleCompositionInput"
      "state.visibleCompositionInput.store("
      "gfsdkResourceProbeOwnsVisibleFrame("
      "ID3D11DeviceContext* context"
      "context->PSGetShaderResources(0, 1, &rawInputView)"
      "inputResource.As(&inputIdentity)"
      "inputIdentity.Get() != expectedInput"
      "visibleOwnershipInputMismatches"
      "rendererLockContentions"
      "visibleFollowupReportQueued"
      "reportVisibleFollowup("
      "queueVisibleFollowupReport("
      "GFSDK stereo-visible follow-up:"
      "visibleLastInputRejectMask"
      "visibleLastViewerStatus"
      "visibleLastMediumStatus"
      "visibleLastLightStatus"
      "visibleLastPassStatus"
      "visibleViewerInvalid"
      "visibleMediumInvalid"
      "visibleLightInvalid"
      "visiblePassInvalid"
      "acceptVisibleFrameInputs("
      "if (captureInputReadback)"
      "std::atomic_bool sceneInputArmed"
      "state.sceneInputArmed.store(false, std::memory_order_release)"
      "state.sceneInputArmed.store(true, std::memory_order_release)"
      "gfsdkResourceProbeSceneInputArmed()"
      "stageGfsdkVolumeProbe("
      "!state.volumeInputsReady"
      "!shadowMap.valid || !shadowSource || !light.valid || !pass.valid"
      "state.shadowSource = shadowSource;"
      "state.shadowSource.Reset()"
      "state.volumeInputsReady = false"
      "internalDepth->GetResource(&rawResource)"
      "resource.Attach(rawResource)"
      "description.Width == output.viewerWidth / 2"
      "description.Height == output.viewerHeight / 2"
      "description.BindFlags == expectedBindFlags"
      "ScopedShadowResourceObservationSuppression"
      "observationSuppression"
      "first.internalDepthView == second.internalDepthView"
      "first.internalDepthResource == second.internalDepthResource"
      "closeContextsReverse(state, publishCloseStatus)"
      "QueueUserWorkItem(")
    string(FIND "${probe_contract}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: '${required_text}' is absent from ${source_path} / ${header_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "internalDepth->AddRef("
      "internalDepth->Release("
      "Attach(internalDepth)"
      "LoadLibraryExW("
      "GetProcAddress("
      "std::thread"
      "CreateThread("
      "context->Flush("
      "D3D11_MAP_FLAG_NONE"
      "ClearRenderTargetView("
      "ClearDepthStencilView(")
    string(FIND "${probe_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: forbidden renderer/lifetime operation '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()

  string(FIND "${probe_source}" "void runEye(" eye_run_start)
  string(FIND "${probe_source}"
    "GfsdkResourceProbeStatus completedStatus" eye_run_end)
  if(eye_run_start EQUAL -1 OR eye_run_end EQUAL -1 OR
      NOT eye_run_start LESS eye_run_end)
    message(FATAL_ERROR
      "GFSDK resource probe regression: per-eye call sequence cannot be isolated")
  endif()
  math(EXPR eye_run_length "${eye_run_end} - ${eye_run_start}")
  string(SUBSTRING "${probe_source}" ${eye_run_start} ${eye_run_length}
    eye_run_body)
  string(FIND "${eye_run_body}" "api.beginAccumulation(" begin_at)
  string(FIND "${eye_run_body}" "api.getInternalDepth(" depth_at)
  string(FIND "${eye_run_body}" "api.renderVolume(" volume_at)
  string(FIND "${eye_run_body}" "api.endAccumulation(" end_at)
  string(FIND "${eye_run_body}" "api.applyLighting(" apply_at)
  if(begin_at EQUAL -1 OR depth_at EQUAL -1 OR volume_at EQUAL -1 OR
      end_at EQUAL -1 OR apply_at EQUAL -1 OR NOT begin_at LESS depth_at OR
      NOT depth_at LESS volume_at OR NOT volume_at LESS end_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: per-eye calls must remain Begin, GetInternalDepth, RenderVolume, End, ApplyLighting")
  endif()
  if(NOT end_at LESS apply_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: ApplyLighting must remain outside and after EndAccumulation")
  endif()
  string(FIND "${eye_run_body}"
    "state.pass.applyBlendFactor,\n                        nullptr);"
    null_blend_state_at)
  if(null_blend_state_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe regression: ApplyLighting must retain flat's null blend-state argument")
  endif()

  string(FIND "${probe_source}"
    "bool runGfsdkResourceProbeOnRendererThread(" renderer_start)
  string(FIND "${probe_source}"
    "GfsdkResourceProbeSnapshot gfsdkResourceProbeSnapshot()" renderer_end)
  if(renderer_start EQUAL -1 OR renderer_end EQUAL -1 OR
      NOT renderer_start LESS renderer_end)
    message(FATAL_ERROR
      "GFSDK resource probe regression: renderer boundary cannot be isolated")
  endif()
  math(EXPR renderer_length "${renderer_end} - ${renderer_start}")
  string(SUBSTRING "${probe_source}" ${renderer_start} ${renderer_length}
    renderer_body)
  string(FIND "${renderer_body}"
    "ScopedShadowResourceObservationSuppression" suppression_at)
  string(FIND "${renderer_body}"
    "ScopedContextState isolatedState(" isolated_state_at)
  if(suppression_at EQUAL -1 OR isolated_state_at EQUAL -1 OR
      NOT suppression_at LESS isolated_state_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: observation suppression must outlive context-state restoration")
  endif()
  string(FIND "${renderer_body}" "context->CopyResource(" copy_at)
  string(FIND "${renderer_body}" "copySceneInputs(" scene_copy_at)
  string(FIND "${renderer_body}" "runEye(state, context, 0)" first_eye_at)
  string(FIND "${renderer_body}" "runEye(state, context, 1)" second_eye_at)
  string(FIND "${renderer_body}"
    "visibleOutputsPublished =\n                                publishVisibleOutputs("
    visible_publish_at)
  if(scene_copy_at EQUAL -1 OR first_eye_at EQUAL -1 OR
      NOT isolated_state_at LESS scene_copy_at OR
      NOT scene_copy_at LESS first_eye_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: live scene inputs must be copied inside isolated context state before either GFSDK eye runs")
  endif()
  if(copy_at EQUAL -1 OR second_eye_at EQUAL -1 OR
      visible_publish_at EQUAL -1 OR NOT first_eye_at LESS second_eye_at OR
      NOT second_eye_at LESS visible_publish_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: both eye transactions must complete before the plugin-owned visible outputs are published")
  endif()

  string(FIND "${probe_source}"
    "[[nodiscard]] bool publishVisibleOutputs(" visible_publish_start)
  string(FIND "${probe_source}"
    "void sampleReadback(" visible_publish_end)
  if(visible_publish_start EQUAL -1 OR visible_publish_end EQUAL -1 OR
      NOT visible_publish_start LESS visible_publish_end)
    message(FATAL_ERROR
      "GFSDK resource probe regression: visible-output publication boundary cannot be isolated")
  endif()
  math(EXPR visible_publish_length
    "${visible_publish_end} - ${visible_publish_start}")
  string(SUBSTRING "${probe_source}"
    ${visible_publish_start} ${visible_publish_length}
    visible_publish_body)
  foreach(forbidden_visible_publish_text IN ITEMS
      "CopyResource("
      "CopySubresourceRegion(")
    string(FIND "${visible_publish_body}"
      "${forbidden_visible_publish_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK visible-output publication must not mutate a Fallout image-space texture: '${forbidden_visible_publish_text}'")
    endif()
  endforeach()
  string(FIND "${renderer_body}" "if (state.readbackPending)" poll_at)
  string(FIND "${renderer_body}" "if (!state.activePrepared" active_gate_at)
  if(poll_at EQUAL -1 OR active_gate_at EQUAL -1 OR
      NOT poll_at LESS active_gate_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: deferred readback polling must precede the inactive execution gate")
  endif()
  foreach(forbidden_renderer_text IN ITEMS
      "logging::"
      "std::filesystem"
      "LoadLibrary"
      "GetProcAddress"
      "file_size("
      "QueueUserWorkItem(")
    string(FIND "${renderer_body}" "${forbidden_renderer_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: renderer boundary contains '${forbidden_renderer_text}'")
    endif()
  endforeach()

  string(FIND "${compositor_source}"
    "runGfsdkResourceProbeOnRendererThread(" compositor_probe_at)
  if(NOT compositor_probe_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe regression: postprocessed OpenVR submission must not race the exact DFComposite scene-input boundary")
  endif()

  foreach(required_text IN ITEMS
      "sceneRadianceSlot = 10"
      "sceneDepthSlot = 7"
      "maximumAcquisitionAttempts = 512"
      "classifyDFCompositeShader("
      "DFCompositePassState"
      "shouldCompleteDFCompositePass("
      "advanceDFCompositePass("
      "kDFCompositeEnvironmentContracts"
      "kDFCompositeBoundaryContracts"
      "std::array<DFCompositeShaderContract, 41>"
      "std::array<DFCompositeShaderContract, 38>"
      "EnvironmentDrawCandidate"
      "candidate.depthView"
      "retainedSameFamilyCandidate"
      "binding->candidate.contractPlusOne == contract"
      "candidate.contractPlusOne =="
      "previousState.lastEnvironmentContractPlusOne"
      "observeDFCompositePixelShaderTransition("
      "context->PSGetShaderResources("
      "context->OMGetRenderTargets("
      "DXGI_FORMAT_R11G11B10_FLOAT"
      "DXGI_FORMAT_R24_UNORM_X8_TYPELESS"
      "DXGI_FORMAT_R24G8_TYPELESS"
      "runGfsdkResourceProbeOnRendererThread("
      "outputTexture.Get(),"
      "state.sourceAccepted"
      "state.processedFrameEpoch"
      "currentDepthResourceFrameEpoch()"
      "state.processedFrameEpoch.compare_exchange_strong("
      "if (!gfsdkResourceProbeSceneInputArmed())"
      "state.terminal"
      "D3D11_DEVICE_CONTEXT_IMMEDIATE"
      "Accepted complete DFComposite family exit after environment["
      "The qualification frame copied the family-complete composite into plugin-owned eyes without modifying the game image.")
    string(FIND "${dfcomposite_source}\n${dfcomposite_model}"
      "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: DFComposite boundary '${required_text}' is absent")
    endif()
  endforeach()

  string(FIND "${dfcomposite_source}"
    "void observeDFCompositeDrawCompletion(" draw_completion_at)
  string(FIND "${dfcomposite_source}"
    "void observeDFCompositePixelShaderTransition(" transition_at)
  string(FIND "${dfcomposite_source}"
    "DFCompositeSceneProbeSnapshot dfCompositeSceneProbeSnapshot()" transition_end_at)
  if(draw_completion_at EQUAL -1 OR transition_at EQUAL -1 OR
      transition_end_at EQUAL -1 OR
      NOT draw_completion_at LESS transition_at OR
      NOT transition_at LESS transition_end_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: DFComposite draw and complete-family transition boundaries could not be isolated")
  endif()
  math(EXPR draw_completion_length "${transition_at} - ${draw_completion_at}")
  string(SUBSTRING "${dfcomposite_source}"
    ${draw_completion_at} ${draw_completion_length} draw_completion_source)
  math(EXPR transition_length "${transition_end_at} - ${transition_at}")
  string(SUBSTRING "${dfcomposite_source}"
    ${transition_at} ${transition_length} transition_source)
  string(FIND "${draw_completion_source}"
    "runGfsdkResourceProbeOnRendererThread(" draw_completion_run_at)
  if(NOT draw_completion_run_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe regression: GFSDK execution must not occur immediately after an environment draw")
  endif()
  string(FIND "${transition_source}"
    "shouldCompleteDFCompositePass(" complete_family_gate_at)
  string(FIND "${transition_source}"
    "runGfsdkResourceProbeOnRendererThread(" transition_run_at)
  if(complete_family_gate_at EQUAL -1 OR transition_run_at EQUAL -1 OR
      NOT complete_family_gate_at LESS transition_run_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: GFSDK execution must remain behind the complete DFComposite family-exit gate")
  endif()

  string(FIND "${transition_source}"
    "if (!gfsdkResourceProbeSceneInputArmed())" scene_arm_gate_at)
  string(FIND "${transition_source}"
    "state.qualifyingDraws.fetch_add(" qualifying_count_at)
  string(FIND "${transition_source}"
    "state.acquisitionAttempts.fetch_add(" acquisition_count_at)
  if(scene_arm_gate_at EQUAL -1 OR qualifying_count_at EQUAL -1 OR
      acquisition_count_at EQUAL -1 OR
      NOT scene_arm_gate_at LESS qualifying_count_at OR
      NOT scene_arm_gate_at LESS acquisition_count_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: DFComposite acquisition must remain dormant until the complete GFSDK volume packet is armed")
  endif()

  string(FIND "${transition_source}"
    "const auto valid = candidate.depthView.Get() != nullptr" resource_validation_at)
  string(FIND "${transition_source}"
    "state.processedFrameEpoch.compare_exchange_strong(" frame_claim_at)
  string(FIND "${transition_source}"
    "runGfsdkResourceProbeOnRendererThread(" dfcomposite_run_at)
  if(resource_validation_at EQUAL -1 OR frame_claim_at EQUAL -1 OR
      dfcomposite_run_at EQUAL -1 OR
      NOT resource_validation_at LESS frame_claim_at OR
      NOT frame_claim_at LESS dfcomposite_run_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: one real submission-frame epoch must be claimed after exact resource validation and before GFSDK execution")
  endif()

  foreach(forbidden_text IN ITEMS
      "OMSetRenderTargets("
      "ClearRenderTargetView("
      "ClearDepthStencilView("
      "Draw("
      "DrawIndexed(")
    string(FIND "${dfcomposite_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: DFComposite acquisition contains forbidden image mutation '${forbidden_text}'")
    endif()
  endforeach()

  foreach(required_text IN ITEMS
      "stageGfsdkResourceProbe("
      "prepareGfsdkResourceProbe("
      "capturedD3D11Device()"
      "submission.submittedTargetWidth"
      "submission.submittedTargetHeight"
      "gfsdkResourceProbeSnapshot()"
      "dfCompositeSceneProbeSnapshot()"
      "DFComposite scene probe snapshot")
    string(FIND "${loader_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: staging boundary '${required_text}' is absent from ${loader_path}")
    endif()
  endforeach()

  foreach(required_text IN ITEMS
      "acquireGfsdkDirectionalProbeInputs("
      "stageGfsdkVolumeProbe("
      "shadowView.Get()")
    string(FIND "${shadow_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: synchronized shadow boundary '${required_text}' is absent from ${shadow_path}")
    endif()
  endforeach()

  foreach(required_text IN ITEMS
      "assembleGfsdkDirectionalProbeInputs("
      "acquireGfsdkDirectionalProbeInputs("
      "acquireGfsdkDirectionalFrameInputs("
      "qualifiedImmediateDFLightDrawContext"
      "state->packetQualifiedForCurrentShader = false"
      "observeDFLightDrawCompletion("
      "observeGfsdkDFLightDrawCompletion("
      "static_cast<std::uint32_t>(method)"
      "std::scoped_lock lock(gfsdkDirectionalPassInputsMutex)")
    string(FIND "${dflight_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: directional-input boundary '${required_text}' is absent from ${dflight_path}")
    endif()
  endforeach()

  string(FIND "${dflight_source}"
    "bool acquireGfsdkDirectionalFrameInputs(" frame_input_start)
  string(FIND "${dflight_source}"
    "bool installDFLightShadowDiagnostic(" frame_input_end)
  if(frame_input_start EQUAL -1 OR frame_input_end EQUAL -1 OR
      NOT frame_input_start LESS frame_input_end)
    message(FATAL_ERROR
      "GFSDK resource probe regression: live directional frame-input boundary cannot be isolated")
  endif()
  math(EXPR frame_input_length "${frame_input_end} - ${frame_input_start}")
  string(SUBSTRING "${dflight_source}" ${frame_input_start}
    ${frame_input_length} frame_input_body)
  string(FIND "${frame_input_body}"
    "readGpuBindingSnapshot(binding)" live_binding_at)
  string(FIND "${frame_input_body}"
    "dFLightShadowDiagnosticSnapshot()" diagnostic_snapshot_at)
  string(FIND "${frame_input_body}"
    "std::scoped_lock" frame_lock_at)
  if(live_binding_at EQUAL -1 OR NOT diagnostic_snapshot_at EQUAL -1 OR
      NOT frame_lock_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe regression: live directional frame inputs must use the lock-free GPU-binding snapshot without the diagnostic census")
  endif()

  string(FIND "${dflight_source}"
    "void observeDFLightPixelShaderBinding(" dflight_binding_start)
  string(FIND "${dflight_source}"
    "void observeDFLightDrawCompletion(" dflight_draw_start)
  string(FIND "${dflight_source}"
    "bool acquireDFLightGpuBoundShadowResource(" dflight_draw_end)
  if(dflight_binding_start EQUAL -1 OR dflight_draw_start EQUAL -1 OR
      dflight_draw_end EQUAL -1 OR
      NOT dflight_binding_start LESS dflight_draw_start OR
      NOT dflight_draw_start LESS dflight_draw_end)
    message(FATAL_ERROR
      "GFSDK resource probe regression: DFLight shader/draw boundaries cannot be isolated")
  endif()
  math(EXPR dflight_binding_length
    "${dflight_draw_start} - ${dflight_binding_start}")
  string(SUBSTRING "${dflight_source}" ${dflight_binding_start}
    ${dflight_binding_length} dflight_binding_body)
  string(FIND "${dflight_binding_body}"
    "state->pixelShader = verified ? shader : nullptr;"
    dflight_state_publish_at)
  string(FIND "${dflight_binding_body}"
    "state->packetQualifiedForCurrentShader = false;"
    dflight_packet_reset_at)
  string(FIND "${dflight_binding_body}"
    "qualifiedImmediateDFLightDrawContext.compare_exchange_strong("
    dflight_context_reset_at)
  string(FIND "${dflight_binding_body}"
    "dFLightContextBindingWriter.clear(std::memory_order_release);"
    dflight_writer_release_at)
  string(FIND "${dflight_binding_body}"
    "observeGfsdkDFLightDrawCompletion(" premature_capture_at)
  if(dflight_state_publish_at EQUAL -1 OR dflight_packet_reset_at EQUAL -1 OR
      dflight_context_reset_at EQUAL -1 OR
      dflight_writer_release_at EQUAL -1 OR
      NOT premature_capture_at EQUAL -1 OR
      NOT dflight_context_reset_at LESS dflight_state_publish_at OR
      NOT dflight_state_publish_at LESS dflight_packet_reset_at OR
      NOT dflight_packet_reset_at LESS dflight_writer_release_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: shader binding must invalidate the draw witness without capturing at an inferred transition")
  endif()
  math(EXPR dflight_draw_length
    "${dflight_draw_end} - ${dflight_draw_start}")
  string(SUBSTRING "${dflight_source}" ${dflight_draw_start}
    ${dflight_draw_length} dflight_draw_body)
  string(FIND "${dflight_draw_body}"
    "qualifiedImmediateDFLightDrawContext.load("
    dflight_draw_qualification_at)
  string(FIND "${dflight_draw_body}"
    "observeGfsdkDFLightDrawCompletion(" dflight_capture_at)
  string(FIND "${dflight_draw_body}"
    "static_cast<std::uint32_t>(method)" dflight_method_at)
  if(dflight_draw_qualification_at EQUAL -1 OR dflight_capture_at EQUAL -1 OR
      dflight_method_at EQUAL -1 OR
      dflight_capture_at LESS dflight_draw_qualification_at OR
      dflight_method_at LESS dflight_capture_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: scene capture and draw-method identity must follow exact post-draw DFLight context qualification")
  endif()
endfunction()

if(DEFINED GFSDK_RESOURCE_PROBE_SOURCE AND
    DEFINED GFSDK_RESOURCE_PROBE_HEADER AND
    DEFINED STEREO_DIAGNOSTIC_SOURCE AND
    DEFINED LOADER_SOURCE AND
    DEFINED SHADOW_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE AND
    DEFINED DFCOMPOSITE_SCENE_PROBE_SOURCE AND
    DEFINED DFCOMPOSITE_SCENE_PROBE_HEADER AND
    DEFINED DFCOMPOSITE_SCENE_MODEL_HEADER AND
    DEFINED HDR_PACKED_PIXEL_MODEL_HEADER)
  godrays_verify_gfsdk_resource_probe(
    "${GFSDK_RESOURCE_PROBE_SOURCE}"
    "${GFSDK_RESOURCE_PROBE_HEADER}"
    "${STEREO_DIAGNOSTIC_SOURCE}"
    "${LOADER_SOURCE}"
    "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
    "${DFCOMPOSITE_SCENE_PROBE_SOURCE}"
    "${DFCOMPOSITE_SCENE_PROBE_HEADER}"
    "${DFCOMPOSITE_SCENE_MODEL_HEADER}"
    "${HDR_PACKED_PIXEL_MODEL_HEADER}")
endif()
