if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyGfsdkResourceProbe.cmake")
endif()
foreach(variable IN ITEMS
    SOURCE_UNDER_TEST
    HEADER_UNDER_TEST
    COMPOSITOR_UNDER_TEST
    LOADER_UNDER_TEST
    SHADOW_UNDER_TEST
    DFLIGHT_UNDER_TEST
    DFCOMPOSITE_SOURCE_UNDER_TEST
    DFCOMPOSITE_HEADER_UNDER_TEST
    DFCOMPOSITE_MODEL_UNDER_TEST
    HDR_MODEL_UNDER_TEST)
  if(NOT DEFINED ${variable} OR NOT EXISTS "${${variable}}")
    message(FATAL_ERROR "${variable} must name an existing source")
  endif()
endforeach()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
file(READ "${HEADER_UNDER_TEST}" valid_header)
file(READ "${COMPOSITOR_UNDER_TEST}" valid_compositor)
file(READ "${LOADER_UNDER_TEST}" valid_loader)
file(READ "${SHADOW_UNDER_TEST}" valid_shadow)
file(READ "${DFLIGHT_UNDER_TEST}" valid_dflight)
file(READ "${DFCOMPOSITE_SOURCE_UNDER_TEST}" valid_dfcomposite)
file(READ "${DFCOMPOSITE_HEADER_UNDER_TEST}" valid_dfcomposite_header)
file(READ "${DFCOMPOSITE_MODEL_UNDER_TEST}" valid_dfcomposite_model)
file(READ "${HDR_MODEL_UNDER_TEST}" valid_hdr_model)

function(expect_resource_probe_rejection fixture_name source expected_text)
  set(source_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(header_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  set(compositor_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_compositor.cpp")
  set(loader_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_loader.cpp")
  set(shadow_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_shadow.cpp")
  set(dflight_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_dflight.cpp")
  file(WRITE "${source_fixture}" "${source}")
  file(WRITE "${header_fixture}" "${valid_header}")
  file(WRITE "${compositor_fixture}" "${valid_compositor}")
  file(WRITE "${loader_fixture}" "${valid_loader}")
  file(WRITE "${shadow_fixture}" "${valid_shadow}")
  file(WRITE "${dflight_fixture}" "${valid_dflight}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${source_fixture}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${header_fixture}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${compositor_fixture}"
      "-DLOADER_SOURCE=${loader_fixture}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${shadow_fixture}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${dflight_fixture}"
      "-DDFCOMPOSITE_SCENE_PROBE_SOURCE=${DFCOMPOSITE_SOURCE_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_PROBE_HEADER=${DFCOMPOSITE_HEADER_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_MODEL_HEADER=${DFCOMPOSITE_MODEL_UNDER_TEST}"
      "-DHDR_PACKED_PIXEL_MODEL_HEADER=${HDR_MODEL_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

function(expect_compositor_rejection fixture_name compositor expected_text)
  set(source_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(header_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  set(compositor_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_compositor.cpp")
  set(loader_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_loader.cpp")
  set(shadow_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_shadow.cpp")
  set(dflight_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_dflight.cpp")
  file(WRITE "${source_fixture}" "${valid_source}")
  file(WRITE "${header_fixture}" "${valid_header}")
  file(WRITE "${compositor_fixture}" "${compositor}")
  file(WRITE "${loader_fixture}" "${valid_loader}")
  file(WRITE "${shadow_fixture}" "${valid_shadow}")
  file(WRITE "${dflight_fixture}" "${valid_dflight}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${source_fixture}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${header_fixture}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${compositor_fixture}"
      "-DLOADER_SOURCE=${loader_fixture}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${shadow_fixture}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${dflight_fixture}"
      "-DDFCOMPOSITE_SCENE_PROBE_SOURCE=${DFCOMPOSITE_SOURCE_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_PROBE_HEADER=${DFCOMPOSITE_HEADER_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_MODEL_HEADER=${DFCOMPOSITE_MODEL_UNDER_TEST}"
      "-DHDR_PACKED_PIXEL_MODEL_HEADER=${HDR_MODEL_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

function(expect_loader_rejection fixture_name loader expected_text)
  set(source_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(header_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  set(compositor_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_compositor.cpp")
  set(loader_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_loader.cpp")
  set(shadow_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_shadow.cpp")
  set(dflight_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_dflight.cpp")
  file(WRITE "${source_fixture}" "${valid_source}")
  file(WRITE "${header_fixture}" "${valid_header}")
  file(WRITE "${compositor_fixture}" "${valid_compositor}")
  file(WRITE "${loader_fixture}" "${loader}")
  file(WRITE "${shadow_fixture}" "${valid_shadow}")
  file(WRITE "${dflight_fixture}" "${valid_dflight}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${source_fixture}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${header_fixture}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${compositor_fixture}"
      "-DLOADER_SOURCE=${loader_fixture}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${shadow_fixture}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${dflight_fixture}"
      "-DDFCOMPOSITE_SCENE_PROBE_SOURCE=${DFCOMPOSITE_SOURCE_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_PROBE_HEADER=${DFCOMPOSITE_HEADER_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_MODEL_HEADER=${DFCOMPOSITE_MODEL_UNDER_TEST}"
      "-DHDR_PACKED_PIXEL_MODEL_HEADER=${HDR_MODEL_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

function(expect_shadow_rejection fixture_name shadow expected_text)
  set(source_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(header_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  set(compositor_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_compositor.cpp")
  set(loader_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_loader.cpp")
  set(shadow_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_shadow.cpp")
  set(dflight_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_dflight.cpp")
  file(WRITE "${source_fixture}" "${valid_source}")
  file(WRITE "${header_fixture}" "${valid_header}")
  file(WRITE "${compositor_fixture}" "${valid_compositor}")
  file(WRITE "${loader_fixture}" "${valid_loader}")
  file(WRITE "${shadow_fixture}" "${shadow}")
  file(WRITE "${dflight_fixture}" "${valid_dflight}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${source_fixture}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${header_fixture}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${compositor_fixture}"
      "-DLOADER_SOURCE=${loader_fixture}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${shadow_fixture}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${dflight_fixture}"
      "-DDFCOMPOSITE_SCENE_PROBE_SOURCE=${DFCOMPOSITE_SOURCE_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_PROBE_HEADER=${DFCOMPOSITE_HEADER_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_MODEL_HEADER=${DFCOMPOSITE_MODEL_UNDER_TEST}"
      "-DHDR_PACKED_PIXEL_MODEL_HEADER=${HDR_MODEL_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

function(expect_dflight_rejection fixture_name dflight expected_text)
  set(source_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(header_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  set(compositor_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_compositor.cpp")
  set(loader_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_loader.cpp")
  set(shadow_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_shadow.cpp")
  set(dflight_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_dflight.cpp")
  file(WRITE "${source_fixture}" "${valid_source}")
  file(WRITE "${header_fixture}" "${valid_header}")
  file(WRITE "${compositor_fixture}" "${valid_compositor}")
  file(WRITE "${loader_fixture}" "${valid_loader}")
  file(WRITE "${shadow_fixture}" "${valid_shadow}")
  file(WRITE "${dflight_fixture}" "${dflight}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${source_fixture}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${header_fixture}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${compositor_fixture}"
      "-DLOADER_SOURCE=${loader_fixture}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${shadow_fixture}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${dflight_fixture}"
      "-DDFCOMPOSITE_SCENE_PROBE_SOURCE=${DFCOMPOSITE_SOURCE_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_PROBE_HEADER=${DFCOMPOSITE_HEADER_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_MODEL_HEADER=${DFCOMPOSITE_MODEL_UNDER_TEST}"
      "-DHDR_PACKED_PIXEL_MODEL_HEADER=${HDR_MODEL_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

function(expect_dfcomposite_rejection fixture_name dfcomposite expected_text)
  set(dfcomposite_fixture
    "${VALIDATOR_WORK_DIR}/${fixture_name}_dfcomposite.cpp")
  file(WRITE "${dfcomposite_fixture}" "${dfcomposite}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${SOURCE_UNDER_TEST}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${HEADER_UNDER_TEST}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${COMPOSITOR_UNDER_TEST}"
      "-DLOADER_SOURCE=${LOADER_UNDER_TEST}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_UNDER_TEST}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${DFLIGHT_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_PROBE_SOURCE=${dfcomposite_fixture}"
      "-DDFCOMPOSITE_SCENE_PROBE_HEADER=${DFCOMPOSITE_HEADER_UNDER_TEST}"
      "-DDFCOMPOSITE_SCENE_MODEL_HEADER=${DFCOMPOSITE_MODEL_UNDER_TEST}"
      "-DHDR_PACKED_PIXEL_MODEL_HEADER=${HDR_MODEL_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

string(REPLACE
  "submission.submittedTargetWidth"
  "diagnostic.targetWidth"
  overlay_owned_target_loader
  "${valid_loader}")
if(overlay_owned_target_loader STREQUAL valid_loader)
  message(FATAL_ERROR
    "Could not construct the overlay-owned GFSDK target fixture")
endif()
expect_loader_rejection(
  "overlay_owned_gfsdk_target"
  "${overlay_owned_target_loader}"
  "submission.submittedTargetWidth")

string(REPLACE
  "sceneRadianceSlot = 10"
  "sceneRadianceSlot = 9"
  wrong_dfcomposite_radiance_slot
  "${valid_dfcomposite}")
expect_dfcomposite_rejection(
  "wrong_dfcomposite_radiance_slot"
  "${wrong_dfcomposite_radiance_slot}"
  "DFComposite boundary")

string(REPLACE
  "if (!gfsdkResourceProbeSceneInputArmed())"
  "state.qualifyingDraws.fetch_add(1, std::memory_order_relaxed);\n        if (!gfsdkResourceProbeSceneInputArmed())"
  premature_dfcomposite_acquisition
  "${valid_dfcomposite}")
if(premature_dfcomposite_acquisition STREQUAL valid_dfcomposite)
  message(FATAL_ERROR
    "Could not construct the premature DFComposite acquisition fixture")
endif()
expect_dfcomposite_rejection(
  "premature_dfcomposite_acquisition"
  "${premature_dfcomposite_acquisition}"
  "DFComposite acquisition must remain")

string(REPLACE
  "state.processedFrameEpoch.compare_exchange_strong("
  "removedProcessedFrameEpochClaim("
  missing_dfcomposite_frame_claim
  "${valid_dfcomposite}")
expect_dfcomposite_rejection(
  "missing_dfcomposite_frame_claim"
  "${missing_dfcomposite_frame_claim}"
  "state.processedFrameEpoch.compare_exchange_strong(")

string(REPLACE
  "shouldCompleteDFCompositePass("
  "removedCompleteDFCompositePass("
  missing_dfcomposite_family_gate
  "${valid_dfcomposite}")
expect_dfcomposite_rejection(
  "missing_dfcomposite_family_gate"
  "${missing_dfcomposite_family_gate}"
  "complete DFComposite family-exit gate")

string(REPLACE
  "probeBufferSize = 1u"
  "probeBufferSize = 2u"
  wrong_buffer_source
  "${valid_source}")
expect_resource_probe_rejection(
  "wrong_begin_buffer"
  "${wrong_buffer_source}"
  "probeBufferSize = 1u")

string(REPLACE
  "internalDepth->GetResource(&rawResource)"
  "internalDepth->AddRef(); internalDepth->GetResource(&rawResource)"
  retained_borrowed_depth_source
  "${valid_source}")
expect_resource_probe_rejection(
  "retained_borrowed_depth"
  "${retained_borrowed_depth_source}"
  "internalDepth->AddRef(")

string(REPLACE
  "ScopedContextState isolatedState("
  "RemovedContextState isolatedState("
  missing_state_isolation_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_state_isolation"
  "${missing_state_isolation_source}"
  "ScopedContextState isolatedState(")

string(REPLACE
  "sceneInputStatus = copySceneInputs("
  "sceneInputStatus = copySceneInputsBeforeIsolation("
  scene_copy_before_isolation_source
  "${valid_source}")
string(REPLACE
  "bool isolatedRunEntered{};"
  "sceneInputStatus = copySceneInputs(\n            state,\n            context,\n            submittedColor,\n            submittedDepth,\n            sceneDepthFrameEpoch);\n        bool isolatedRunEntered{};"
  scene_copy_before_isolation_source
  "${scene_copy_before_isolation_source}")
if(scene_copy_before_isolation_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the pre-isolation scene-copy fixture")
endif()
expect_resource_probe_rejection(
  "scene_copy_before_isolation"
  "${scene_copy_before_isolation_source}"
  "live scene inputs must be copied inside")

string(REPLACE
  "api.renderVolume("
  "removedRenderVolume("
  missing_render_volume_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_render_volume"
  "${missing_render_volume_source}"
  "api.renderVolume(")

string(REPLACE
  "if (output.internalDepthValid)"
  "if (true)"
  missing_internal_depth_gate_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_internal_depth_gate"
  "${missing_internal_depth_gate_source}"
  "if (output.internalDepthValid)")

string(REPLACE
  "api.applyLighting("
  "removedApplyLighting("
  missing_apply_lighting_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_apply_lighting"
  "${missing_apply_lighting_source}"
  "api.applyLighting(")

string(REPLACE
  "state.pass.applyBlendFactor,\n                        nullptr);"
  "state.pass.applyBlendFactor,\n                        reinterpret_cast<ID3D11BlendState*>(1));"
  nonnull_apply_blend_state_source
  "${valid_source}")
expect_resource_probe_rejection(
  "nonnull_apply_blend_state"
  "${nonnull_apply_blend_state_source}"
  "blend-state argument")

string(REPLACE
  "D3D11_MAP_FLAG_DO_NOT_WAIT"
  "D3D11_MAP_FLAG_NONE"
  blocking_readback_source
  "${valid_source}")
expect_resource_probe_rejection(
  "blocking_readback"
  "${blocking_readback_source}"
  "D3D11_MAP_FLAG_DO_NOT_WAIT")

string(REPLACE
  "readbackAttemptLimit = 120u"
  "readbackAttemptLimit = 0u"
  unbounded_readback_source
  "${valid_source}")
expect_resource_probe_rejection(
  "unbounded_readback"
  "${unbounded_readback_source}"
  "readbackAttemptLimit = 120u")

string(REPLACE
  "context->CopyResource("
  "removedCopyResource("
  missing_output_copy_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_output_copy"
  "${missing_output_copy_source}"
  "context->CopyResource(")

string(REPLACE
  "context->CopySubresourceRegion("
  "removedCopySubresourceRegion("
  missing_scene_copy_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_scene_copy"
  "${missing_scene_copy_source}"
  "context->CopySubresourceRegion(")

string(REPLACE
  "if (captureInputReadback)"
  "if (true)"
  unconditional_visible_readback_source
  "${valid_source}")
expect_resource_probe_rejection(
  "unconditional_visible_readback"
  "${unconditional_visible_readback_source}"
  "if (captureInputReadback)")

string(REPLACE
  "Microsoft::WRL::ComPtr<IUnknown> inputIdentity;"
  "packedInput->CopyResource(); Microsoft::WRL::ComPtr<IUnknown> inputIdentity;"
  mutated_visible_intermediate_source
  "${valid_source}")
expect_resource_probe_rejection(
  "mutated_visible_intermediate"
  "${mutated_visible_intermediate_source}"
  "must not mutate a Fallout image-space texture")

string(REPLACE
  "visibleOutputsPublished =\n                                publishVisibleOutputs("
  "visibleOutputsPublished = false &&\n                                publishVisibleOutputs("
  missing_visible_publish_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_visible_publish"
  "${missing_visible_publish_source}"
  "both eye transactions must complete")

string(REPLACE
  "runEye(state, context, 0);"
  "context->ClearRenderTargetView(nullptr, nullptr); runEye(state, context, 0);"
  cleared_scene_input_source
  "${valid_source}")
expect_resource_probe_rejection(
  "cleared_scene_input"
  "${cleared_scene_input_source}"
  "ClearRenderTargetView(")

string(REPLACE
  "stageGfsdkVolumeProbe("
  "removedStageGfsdkVolumeProbe("
  missing_shadow_stage
  "${valid_shadow}")
expect_shadow_rejection(
  "missing_shadow_stage"
  "${missing_shadow_stage}"
  "stageGfsdkVolumeProbe(")

string(REPLACE
  "acquireGfsdkDirectionalProbeInputs("
  "removedAcquireGfsdkDirectionalProbeInputs("
  missing_dflight_acquire
  "${valid_dflight}")
expect_dflight_rejection(
  "missing_dflight_acquire"
  "${missing_dflight_acquire}"
  "acquireGfsdkDirectionalProbeInputs(")

string(REPLACE
  "readGpuBindingSnapshot(binding)"
  "dFLightShadowDiagnosticSnapshot()"
  blocking_live_frame_input
  "${valid_dflight}")
expect_dflight_rejection(
  "blocking_live_frame_input"
  "${blocking_live_frame_input}"
  "lock-free GPU-binding snapshot")

string(REPLACE
  "outputTexture.Get(),"
  "colorTexture.Get(),"
  wrong_dfcomposite_output_source
  "${valid_dfcomposite}")
expect_dfcomposite_rejection(
  "wrong_dfcomposite_output"
  "${wrong_dfcomposite_output_source}"
  "outputTexture.Get(),")

string(REPLACE
  "observeGfsdkDFLightDrawCompletion("
  "removedGfsdkDFLightDrawCompletion("
  missing_dflight_scene_capture
  "${valid_dflight}")
expect_dflight_rejection(
  "missing_dflight_scene_capture"
  "${missing_dflight_scene_capture}"
  "observeGfsdkDFLightDrawCompletion(")
