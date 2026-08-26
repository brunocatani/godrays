function(godrays_verify_sunbeams_owned_renderer
    renderer_path
    renderer_header_path
    shader_path
    retained_shader_path
    hook_path
    loader_path)
  foreach(required_path IN ITEMS
      "${renderer_path}"
      "${renderer_header_path}"
      "${shader_path}"
      "${retained_shader_path}"
      "${hook_path}"
      "${loader_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Owned Godrays contract source is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${renderer_path}" renderer_source)
  file(READ "${renderer_header_path}" renderer_header)
  file(READ "${shader_path}" shader_source)
  file(READ "${retained_shader_path}" retained_shader_source)
  file(READ "${hook_path}" hook_source)
  file(READ "${loader_path}" loader_source)

  foreach(required_renderer_text IN ITEMS
      "prepareSunbeamsOwnedRenderer()"
      "setSunbeamsOwnedRendererEnabled("
      "renderSunbeamsOwnedRenderer("
      "rendererEnabled.load(std::memory_order_acquire)"
      "D3D11StateGuard guard(context)"
      "ScopedShadowResourceObservationSuppression suppression"
      "DXGI_FORMAT_R16_FLOAT"
      "DXGI_FORMAT_R32_FLOAT"
      "DXGI_FORMAT_R11G11B10_FLOAT"
      "inspectSceneColor("
      "sceneColor.Get()"
      "state.glareTargetA.Get()"
      "state.receiverDepthTarget.Get()"
      "state.blurHorizontalShader.Get()"
      "state.blurVerticalShader.Get()"
      "state.temporalShader.Get()"
      "state.compositeShader.Get()"
      "state.samplingConstants.Get()"
      "state.froxelVolume.dispatch("
      "state.hybridRaymarchShader.Get()"
      "state.froxelVolume.integratedVolumeSource()"
      "state.historyGlareTargets[writeIndex].Get()"
      "state.historyDepthTargets[writeIndex].Get()"
      "captureStereoCameraSnapshot()"
      "cameraHistoryIsContinuous("
      "uploadTemporalConstants("
      "uploadSamplingConstants(state, context, currentCamera)"
      "static_assert(sizeof(SamplingConstants) == 80)"
      "camera.origin[eye].begin()"
      "values.densityParameters[0] = 0.0125F"
      "values.densityParameters[1] = 0.5F"
      "values.densityParameters[2] = 1.0F / 128.0F"
      "values.densityParameters[3] = 1.8F"
      "values.applyParameters[0] = 0.35F"
      "values.applyParameters[1] = 0.75F"
      "values.applyParameters[2] = 1.2F"
      "values.applyParameters[3] = 0.01F"
      "std::array<ID3D11ShaderResourceView*, 5> compositeInputs"
      "resolvedGlareSource"
      "temporalHistoryReset=true"
      "Applied first owned Godrays temporal history frame"
      "fullWidth % 2u != 0"
      "halfWidth % 2u != 0"
      "PSGetShaderResources("
      "PSGetConstantBuffers("
      "Issued first dual-band scalar VLS frame")
    string(FIND "${renderer_source}"
      "${required_renderer_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned Godrays renderer regression: '${required_renderer_text}' is absent")
    endif()
  endforeach()

  foreach(required_shader_text IN ITEMS
      "float glare : SV_Target0"
      "float receiverDepth : SV_Target1"
      "inline constexpr char hybridRaymarch[]"
      "OpticalSampleCount = 64u"
      "integrateDetailedVisibility("
      "sampleFroxelLighting("
      "lerp("
      "froxelLighting"
      "detailedLighting"
      "detailWeight"
      "float4 CurrentEyeOrigin[2]"
      "float4 DensityParameters"
      "float4 ApplyParameters"
      "densityHash("
      "densityNoise("
      "sampleDensity("
      "visibility * density * max("
      "Texture2DArray<float> DirectionalShadow"
      "Texture3D<float> IntegratedVolume"
      "BLUR_HORIZONTAL"
      "center.x < (dimensions.x >> 1)"
      "fullCoordinate.x < int(fullWidth >> 1u)"
      "clamp(coordinate.x, minimumX, maximumX)"
      "depthDifference > 0.002f"
      "PreviousViewProjection[2]"
      "previousClip = mul("
      "previousEyeUv"
      "expectedPreviousNativeDepth"
      "depthConfidence"
      "currentDepth >= SkyDepthThreshold"
      "previousDepth >= SkyDepthThreshold"
      "input.position.xy * 0.5f - 0.5f"
      "relativeDifference"
      "cbuffer ImageSpaceConstants : register(b0)"
      "cbuffer SamplingData : register(b1)"
      "Texture2D<float> FilteredGlare"
      "Texture2D<float> StructuredGlare : register(t4)"
      "Texture2D<float3> SceneColor : register(t3)"
      "glare - max(DensityParameters.z, 0.0f)"
      "pow("
      "max(DensityParameters.w, 1.0e-4f)"
      "max(ApplyParameters.x, 0.0f)"
      "structuredGlare - glare - max(ApplyParameters.w, 0.0f)"
      "positiveContrast / contrastReference"
      "shaftMask"
      "shaftPower"
      "scene +"
      "(volumePower + shaftPower) * volumeColor * volumeIntensity")
    string(FIND "${shader_source}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned Godrays shader regression: '${required_shader_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_shader_text IN ITEMS
      "dimensions.x / 2"
      "fullWidth / 2u"
      "D3D11_BLEND_ONE"
      "ClearAirSuppression"
      "suppressUniformClearAir"
      "scene * saturate(transmittance)"
      "cbuffer WorldVolume : register(b1)"
      "DXGI_FORMAT_R16G16B16A16_FLOAT"
      "Texture3D<float4> IntegratedVolume"
      "float4 atmosphere : SV_Target0"
      "ShaftScatteringGain")
    string(FIND "${shader_source}" "${forbidden_shader_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned volumetric post shader regression: forbidden implementation '${forbidden_shader_text}' is present")
    endif()
  endforeach()

  foreach(forbidden_phase_text IN ITEMS
      "henyeyGreenstein("
      "InverseFourPi"
      "mediumDirectionalScattering(")
    string(FIND "${shader_source}" "${forbidden_phase_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned VLS regained a gaze-dependent phase lobe: '${forbidden_phase_text}'")
    endif()
  endforeach()

  foreach(required_header_text IN ITEMS
      "struct SunbeamsOwnedRendererSnapshot"
      "bool enabled{}"
      "temporalHistoryValid"
      "temporalFrames"
      "temporalResets"
      "prepareSunbeamsOwnedRenderer()"
      "setSunbeamsOwnedRendererEnabled(bool enabled)"
      "renderSunbeamsOwnedRenderer("
      "sunbeamsOwnedRendererSnapshot()")
    string(FIND "${renderer_header}"
      "${required_header_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned Godrays public contract regression: '${required_header_text}' is absent")
    endif()
  endforeach()

  string(FIND "${retained_shader_source}"
    "return float4(imageColor, 1.0f)" scene_copy_at)
  if(scene_copy_at EQUAL -1)
    message(FATAL_ERROR
      "Retained Sunbeams host must copy scene color before owned composition")
  endif()

  string(REGEX MATCHALL
    "renderSunbeamsOwnedRenderer\\(context\\)"
    owned_draws "${hook_source}")
  list(LENGTH owned_draws owned_draw_count)
  if(NOT owned_draw_count EQUAL 4)
    message(FATAL_ERROR
      "Owned Godrays renderer must run after all four retained draw methods")
  endif()

  string(FIND "${loader_source}"
    "prepareSunbeamsOwnedRenderer()" prepare_at)
  if(prepare_at EQUAL -1)
    message(FATAL_ERROR
      "Owned Godrays shaders must be prepared before renderer interception")
  endif()
endfunction()

if(DEFINED SUNBEAMS_OWNED_RENDERER_SOURCE AND
    DEFINED SUNBEAMS_OWNED_RENDERER_HEADER AND
    DEFINED SUNBEAMS_OWNED_SHADER_SOURCE AND
    DEFINED SUNBEAMS_STEREO_SHADER_SOURCE AND
    DEFINED SHADOW_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED LOADER_SOURCE)
  godrays_verify_sunbeams_owned_renderer(
    "${SUNBEAMS_OWNED_RENDERER_SOURCE}"
    "${SUNBEAMS_OWNED_RENDERER_HEADER}"
    "${SUNBEAMS_OWNED_SHADER_SOURCE}"
    "${SUNBEAMS_STEREO_SHADER_SOURCE}"
    "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${LOADER_SOURCE}")
endif()
