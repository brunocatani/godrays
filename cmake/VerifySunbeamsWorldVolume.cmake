function(godrays_verify_sunbeams_world_volume
    volume_path
    volume_header_path
    model_path
    shader_path
    shadow_path
    shadow_header_path
    world_fix_path
    world_fix_header_path)
  foreach(required_path IN ITEMS
      "${volume_path}"
      "${volume_header_path}"
      "${model_path}"
      "${shader_path}"
      "${shadow_path}"
      "${shadow_header_path}"
      "${world_fix_path}"
      "${world_fix_header_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Sunbeams world-volume contract source is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${volume_path}" volume_source)
  file(READ "${volume_header_path}" volume_header)
  file(READ "${model_path}" model_source)
  file(READ "${shader_path}" shader_source)
  file(READ "${shadow_path}" shadow_source)
  file(READ "${shadow_header_path}" shadow_header)
  file(READ "${world_fix_path}" world_fix_source)
  file(READ "${world_fix_header_path}" world_fix_header)

  foreach(required_volume_text IN ITEMS
      "worldVolumeContractMagic = 173.0F"
      "worldVolumeVisibleForCurrentRuntime = true"
      "static_assert(sizeof(SunbeamsWorldVolumeConstants) == 112)"
      "DXGI_FORMAT_R24_UNORM_X8_TYPELESS"
      "DXGI_FORMAT_R24G8_TYPELESS"
      "D3D11_SRV_DIMENSION_TEXTURE2D"
      "D3D11_USAGE_DYNAMIC"
      "D3D11_BIND_CONSTANT_BUFFER"
      "receiverDiagnosticFloat4Count"
      "receiverDiagnosticCaptureCapacity = 12"
      "receiverDiagnosticDrawInterval = 60"
      "ScopedComputeDiagnosticState"
      "CSGetShader("
      "CSGetShaderResources(0, 2"
      "CSGetSamplers(0, 1"
      "CSGetConstantBuffers(0, 4"
      "CSGetUnorderedAccessViews(0, 1"
      "CSSetShaderResources("
      "CSSetUnorderedAccessViews("
      "acquireSunbeamsDiagnosticShaderBytecode()"
      "CreateComputeShader("
      "D3D11_BIND_UNORDERED_ACCESS"
      "D3D11_RESOURCE_MISC_BUFFER_STRUCTURED"
      "D3D11_USAGE_STAGING"
      "D3D11_CPU_ACCESS_READ"
      "D3D11_MAP_FLAG_DO_NOT_WAIT"
      "context->Dispatch(1, 1, 1)"
      "context->CopyResource("
      "QueueUserWorkItem("
      "reportReceiverDiagnosticCapture"
      "receiverDiagnosticReady"
      "receiverDiagnosticCompletedCaptures"
      "receiverDiagnosticPendingFrame"
      "capture.frame = state.receiverDiagnosticPendingFrame"
      "shadowFrame.resourceCompletionOrder"
      "shadowFrame.producerSourceIndex"
      "shadowFrame.producerGroup"
      "shadowFrame.producerEntries"
      "projectionBuilderCaptured"
      "issueReceiverDiagnosticLocked("
      "acquireDirectionalShadowFrame(shadow)"
      "acquireDFLightGpuBoundShadowResource("
      "validDirectionalShadowView("
      "nativeShadow.Get()"
      "nativeDFLightConstants.Get()"
      "nativeStereoConstants.Get()"
      "nativeCameraConstants.Get()"
      "nativeComparisonSampler.Get()"
      "nativeBinding.bindingId"
      "acquireSunbeamsWorldSource(sun)"
      "depthResourceDiagnosticSnapshot()"
      "constants->volumeData[1] = 32.0F"
      "captureGodraysDataSnapshot()"
      "mediumRefreshIntervalMilliseconds = 250"
      "mediumUnitScale = 0.0001F"
      "constants->airScatter[component]"
      "constants->forwardScatter[component]"
      "constants->backScatter[component]"
      "constants->mediumData[3] = referenceExtinction"
      "constants->volumeData[2] = 1.0F / referenceExtinction"
      "PSGetShaderResources(2, 2"
      "PSGetConstantBuffers(3, 4"
      "PSSetShaderResources("
      "PSSetSamplers(2, 1"
      "PSSetConstantBuffers("
      "ScopedShadowResourceObservationSuppression"
      "observeSunbeamsWorldVolumeTransition("
      "observeSunbeamsWorldVolumePixelShaderBinding("
      "ScopedSunbeamsWorldVolumeBinding::~ScopedSunbeamsWorldVolumeBinding()")
    string(FIND "${volume_source}\n${volume_header}"
      "${required_volume_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams world-volume binding regression: '${required_volume_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_volume_text IN ITEMS
      "CreateSamplerState("
      "D3D11_COMPARISON_LESS_EQUAL")
    string(FIND "${volume_source}" "${forbidden_volume_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams world-volume path guessed native shadow state: '${forbidden_volume_text}'")
    endif()
  endforeach()

  if(NOT volume_source MATCHES
      "resources\\{[ \t\r\n]*depth\\.Get\\(\\),[ \t\r\n]*nativeShadow\\.Get\\(\\)")
    message(FATAL_ERROR
      "Sunbeams world-volume path no longer binds the exact native DFLight atlas")
  endif()
  if(volume_source MATCHES
      "resources\\{[ \t\r\n]*depth\\.Get\\(\\),[ \t\r\n]*packetShadow\\.Get\\(\\)")
    message(FATAL_ERROR
      "Sunbeams world-volume path regressed to the unproven packet-staged atlas")
  endif()

  foreach(required_shadow_text IN ITEMS
      "pendingCompletedGroupSequence"
      "pendingCompletedSourceIndex"
      "writeProducerSequence"
      "writeSliceMask"
      "resourceCompletionOrder"
      "producerSourceIndex"
      "producerGroup"
      "producerEntries"
      "candidate.writeProducerSequence != producerSequence"
      "pendingCompletedGroup.cascadeMask != 0x3u"
      "DXGI_FORMAT_R16_TYPELESS"
      "DXGI_FORMAT_R16_UNORM"
      "resource.observation.width == 8192u"
      "resource.observation.height == 8192u"
      "publishedDirectionalShadowFrame = std::move(frame)"
      "acquireDirectionalShadowFrame(")
    string(FIND "${shadow_source}\n${shadow_header}"
      "${required_shadow_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams directional-shadow generation pairing regression: '${required_shadow_text}' is absent")
    endif()
  endforeach()

  foreach(required_world_source_text IN ITEMS
      "struct SunbeamsWorldSource"
      "acquireSunbeamsWorldSource("
      "latestSnapshot.sourceWorldDirection")
    string(FIND "${world_fix_source}\n${world_fix_header}"
      "${required_world_source_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams world-source acquisition regression: '${required_world_source_text}' is absent")
    endif()
  endforeach()

  foreach(required_shader_text IN ITEMS
      "cbuffer WorldVolume : register(b3)"
      "cbuffer NativeDFLight : register(b4)"
      "cbuffer NativeStereo : register(b5)"
      "cbuffer NativeCamera : register(b6)"
      "Texture2D<float> SceneDepth : register(t2)"
      "Texture2DArray<float> DirectionalShadow : register(t3)"
      "SamplerComparisonState ShadowComparison : register(s2)"
      "SceneDepth.Load("
      "reconstructNativeRelativePosition("
      "projectNativeShadowPosition("
      "projectNativeDepth("
      "NativeCameraData[cameraRow + 0u]"
      "NativeLight[11].x"
      "NativeLight[12].x"
      "NativeLight[38].zw"
      "0.275f / max(depthRange.y - depthRange.x, 1.0e-7f)"
      "OpticalSampleEdges[33]"
      "opticalSampleEdge(sampleIndex)"
      "intervalStart >= rayLength"
      "opticalTransmittance(eyeDistance)"
      "integratedScattering"
      "!finiteValue3(relativePosition)"
      "!finiteValue(reconstructedDistance)"
      "finiteValue(sampledVisibility)"
      "finiteValue(sampledTransmittance)"
      "finiteValue(sampledReceiverTransmittance)"
      "sunDirectionLengthSquared > 1.0e-8f"
      "finiteValue(rawGlare)"
      "MaximumHdrChannel"
      "sampleIndex < 32u"
      "DirectionalShadow.SampleCmpLevelZero("
      "return float4(imageColor, 1.0f)"
      "sampleIndex < 128u")
    string(FIND "${shader_source}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams world-volume shader regression: '${required_shader_text}' is absent")
    endif()
  endforeach()

  string(FIND "${shader_source}"
    "float sampleNativeWorldShadow(" shadow_sample_start)
  string(FIND "${shader_source}"
    "float worldVolumeGlare(" shadow_sample_end)
  if(shadow_sample_start EQUAL -1 OR shadow_sample_end EQUAL -1 OR
      NOT shadow_sample_start LESS shadow_sample_end)
    message(FATAL_ERROR
      "Sunbeams world-shadow sample boundary could not be isolated")
  endif()
  math(EXPR shadow_sample_length
    "${shadow_sample_end} - ${shadow_sample_start}")
  string(SUBSTRING "${shader_source}"
    ${shadow_sample_start} ${shadow_sample_length} shadow_sample_source)
  foreach(forbidden_shadow_sample_text IN ITEMS
      "shadowCoordinate.z < 0.0f"
      "shadowCoordinate.z > 1.0f"
      "eyeDistance <= CascadeData.x"
      "receiverBiasScale")
    string(FIND "${shadow_sample_source}"
      "${forbidden_shadow_sample_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams world-shadow path clipped the native comparison reference: '${forbidden_shadow_sample_text}'")
    endif()
  endforeach()

  string(FIND "${shader_source}" "float worldVolumeGlare(" world_start)
  string(FIND "${shader_source}" "float4 main(" world_end)
  if(world_start EQUAL -1 OR world_end EQUAL -1 OR
      NOT world_start LESS world_end)
    message(FATAL_ERROR
      "Sunbeams world-volume shader boundary could not be isolated")
  endif()
  math(EXPR world_length "${world_end} - ${world_start}")
  string(SUBSTRING "${shader_source}"
    ${world_start} ${world_length} world_shader_source)
  foreach(forbidden_world_text IN ITEMS
      "Normal.Sample"
      "NormalSampler"
      "SunParams.x - eyeLocalX"
      "integratedVisibility / rayLength"
      "nearSampleStep =")
    string(FIND "${world_shader_source}" "${forbidden_world_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams world-volume path reintroduced camera-relative mask behavior: '${forbidden_world_text}'")
    endif()
  endforeach()

  string(FIND "${shadow_source}"
    "void STDMETHODCALLTYPE hookPixelShaderSetShader(" shader_hook_start REVERSE)
  string(FIND "${shadow_source}"
    "void STDMETHODCALLTYPE hookDrawIndexed(" shader_hook_end REVERSE)
  if(shader_hook_start EQUAL -1 OR shader_hook_end EQUAL -1 OR
      NOT shader_hook_start LESS shader_hook_end)
    message(FATAL_ERROR
      "Sunbeams world-volume shader hook boundary could not be isolated")
  endif()
  math(EXPR shader_hook_length
    "${shader_hook_end} - ${shader_hook_start}")
  string(SUBSTRING "${shadow_source}"
    ${shader_hook_start} ${shader_hook_length} shader_hook_source)
  string(FIND "${shader_hook_source}"
    "observeSunbeamsWorldVolumeTransition(context, shader)" transition_at)
  if(transition_at EQUAL -1)
    message(FATAL_ERROR
      "Sunbeams predecessor-depth transition is absent from the shader hook")
  endif()
  string(SUBSTRING "${shader_hook_source}"
    ${transition_at} -1 post_transition_source)
  string(FIND "${post_transition_source}" "original(" original_at)
  string(FIND "${post_transition_source}"
    "observeSunbeamsWorldVolumePixelShaderBinding("
    binding_at)
  if(original_at EQUAL -1 OR binding_at EQUAL -1 OR
      NOT original_at LESS binding_at)
    message(FATAL_ERROR
      "Sunbeams predecessor-depth transition must precede the native bind and the active binding must follow it")
  endif()

  foreach(draw_method IN ITEMS
      "hookDrawIndexed("
      "hookDraw("
      "hookDrawIndexedInstanced("
      "hookDrawInstanced(")
    string(FIND "${shadow_source}" "${draw_method}" draw_at)
    if(draw_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams world-volume draw wrapper is missing: ${draw_method}")
    endif()
  endforeach()
  string(REGEX MATCHALL
    "ScopedSunbeamsWorldVolumeBinding worldVolumeBinding"
    draw_bindings "${shadow_source}")
  list(LENGTH draw_bindings draw_binding_count)
  if(NOT draw_binding_count EQUAL 4)
    message(FATAL_ERROR
      "Sunbeams world-volume binding must wrap all four draw entry points")
  endif()
  string(REGEX MATCHALL
    "renderSunbeamsOwnedRenderer\\(context\\)"
    owned_draws "${shadow_source}")
  list(LENGTH owned_draws owned_draw_count)
  if(NOT owned_draw_count EQUAL 4)
    message(FATAL_ERROR
      "Owned Godrays renderer must follow all four retained draw entry points")
  endif()
endfunction()

if(DEFINED SUNBEAMS_WORLD_VOLUME_SOURCE AND
    DEFINED SUNBEAMS_WORLD_VOLUME_HEADER AND
    DEFINED DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER AND
    DEFINED SUNBEAMS_STEREO_SHADER_SOURCE AND
    DEFINED SHADOW_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED SHADOW_RESOURCE_DIAGNOSTIC_HEADER AND
    DEFINED SUNBEAMS_WORLD_FIX_SOURCE AND
    DEFINED SUNBEAMS_WORLD_FIX_HEADER)
  godrays_verify_sunbeams_world_volume(
    "${SUNBEAMS_WORLD_VOLUME_SOURCE}"
    "${SUNBEAMS_WORLD_VOLUME_HEADER}"
    "${DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER}"
    "${SUNBEAMS_STEREO_SHADER_SOURCE}"
    "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${SHADOW_RESOURCE_DIAGNOSTIC_HEADER}"
    "${SUNBEAMS_WORLD_FIX_SOURCE}"
    "${SUNBEAMS_WORLD_FIX_HEADER}")
endif()
