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
      "renderSunbeamsOwnedRenderer("
      "D3D11StateGuard guard(context)"
      "ScopedShadowResourceObservationSuppression suppression"
      "DXGI_FORMAT_R16_FLOAT"
      "DXGI_FORMAT_R32_FLOAT"
      "DXGI_FORMAT_R11G11B10_FLOAT"
      "D3D11_BLEND_ONE"
      "state.glareTargetA.Get()"
      "state.receiverDepthTarget.Get()"
      "state.blurHorizontalShader.Get()"
      "state.blurVerticalShader.Get()"
      "state.temporalShader.Get()"
      "state.compositeShader.Get()"
      "state.samplingConstants.Get()"
      "state.historyGlareTargets[writeIndex].Get()"
      "state.historyDepthTargets[writeIndex].Get()"
      "captureStereoCameraSnapshot()"
      "cameraHistoryIsContinuous("
      "uploadTemporalConstants("
      "uploadSamplingConstants("
      "Applied first owned Godrays temporal history frame"
      "fullWidth % 2u != 0"
      "halfWidth % 2u != 0"
      "PSGetShaderResources("
      "PSGetConstantBuffers("
      "Issued first owned Godrays frame")
    string(FIND "${renderer_source}"
      "${required_renderer_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned Godrays renderer regression: '${required_renderer_text}' is absent")
    endif()
  endforeach()

  foreach(required_shader_text IN ITEMS
      "OpticalSampleCount = 64u"
      "terminalTransmittance"
      "worldDirectionNoise("
      "float intervalJitter(float3 worldDirection"
      "SamplingParameters.x"
      "startTransmittance - endTransmittance"
      "out bool inBounds"
      "shadowTexelSize * 16.0f"
      "lerp(1.0f, visibility, edgeCoverage)"
      "!firstInBounds && !secondRequested"
      "!firstInBounds && !secondInBounds"
      "SamplerComparisonState ShadowComparison"
      "DirectionalShadow.SampleCmpLevelZero("
      "float glare : SV_Target0"
      "float receiverDepth : SV_Target1"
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
      "return float4(glare.xxx, 0.0f)")
    string(FIND "${shader_source}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned Godrays shader regression: '${required_shader_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_shader_text IN ITEMS
      "dimensions.x / 2"
      "fullWidth / 2u"
      "float intervalJitter(float2 pixelPosition"
      "normalized * normalized * VolumeData.x")
    string(FIND "${shader_source}" "${forbidden_shader_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned Godrays shader regression: integer division '${forbidden_shader_text}' emits strict-compile warning X3556")
    endif()
  endforeach()

  foreach(required_header_text IN ITEMS
      "struct SunbeamsOwnedRendererSnapshot"
      "temporalHistoryValid"
      "temporalFrames"
      "temporalResets"
      "prepareSunbeamsOwnedRenderer()"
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
