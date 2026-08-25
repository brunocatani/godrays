function(godrays_verify_stereo_diagnostic guard_path diagnostic_path shader_path)
  if(NOT EXISTS "${guard_path}")
    message(FATAL_ERROR "D3D11 state guard source is missing: ${guard_path}")
  endif()
  if(NOT EXISTS "${diagnostic_path}")
    message(FATAL_ERROR "Stereo diagnostic source is missing: ${diagnostic_path}")
  endif()
  if(NOT EXISTS "${shader_path}")
    message(FATAL_ERROR "Stereo diagnostic shader source is missing: ${shader_path}")
  endif()

  file(READ "${guard_path}" guard_source)
  file(READ "${diagnostic_path}" diagnostic_source)
  file(READ "${shader_path}" shader_source)

  foreach(required_pair IN ITEMS
      "OMGetRenderTargets|OMSetRenderTargets"
      "IAGetInputLayout|IASetInputLayout"
      "IAGetPrimitiveTopology|IASetPrimitiveTopology"
      "VSGetShader|VSSetShader"
      "PSGetShader|PSSetShader"
      "GSGetShader|GSSetShader"
      "HSGetShader|HSSetShader"
      "DSGetShader|DSSetShader"
      "CSGetShader|CSSetShader"
      "PSGetShaderResources|PSSetShaderResources"
      "PSGetSamplers|PSSetSamplers"
      "PSGetConstantBuffers|PSSetConstantBuffers"
      "CSGetShaderResources|CSSetShaderResources"
      "CSGetSamplers|CSSetSamplers"
      "CSGetConstantBuffers|CSSetConstantBuffers"
      "CSGetUnorderedAccessViews|CSSetUnorderedAccessViews"
      "OMGetBlendState|OMSetBlendState"
      "OMGetDepthStencilState|OMSetDepthStencilState"
      "RSGetState|RSSetState"
      "RSGetViewports|RSSetViewports"
      "GetPredication|SetPredication")
    string(REPLACE "|" ";" pair "${required_pair}")
    foreach(required_text IN LISTS pair)
      string(FIND "${guard_source}" "${required_text}" found_at)
      if(found_at EQUAL -1)
        message(FATAL_ERROR
          "Stereo diagnostic state regression: '${required_text}' is absent from ${guard_path}")
      endif()
    endforeach()
  endforeach()

  foreach(required_text IN ITEMS
      "std::atomic<bool> overlayEnabled{}"
      "setStereoDiagnosticOverlayEnabled("
      "overlayEnabled.store(enabled, std::memory_order_release)"
      "overlayEnabled.load(std::memory_order_acquire)"
      "suppressedDraws.fetch_add(1, std::memory_order_relaxed)"
      "releaseClassInstances"
      "d3d11BootstrapSnapshot()"
      "bootstrap.deviceCaptured"
      "bootstrap.device != reinterpret_cast<std::uintptr_t>"
      "bootstrap.immediateContext != reinterpret_cast<std::uintptr_t>"
      "D3D11StateGuard guard(state.context.Get())"
      "acquireDepthForSubmittedTarget("
      "captureStereoCameraSnapshot()"
      "DFLightGpuBindingSnapshot gpuBinding"
      "acquireDFLightGpuBoundShadowResource("
      "pairedShadowResource"
      "ensureQualifiedShadowResource("
      "shadowProjectionReady"
      "camera.inverseComposite[eye].begin()"
      "camera.inversePrimary.begin()"
      "constants->inversePrimary"
      "camera.origin[eye].begin()"
      "diagnosticModeDFLightProjection = 1.0f"
      "diagnosticModeAbsoluteWorldGrid = 2.0f"
      "activeDiagnosticMode ="
      "constants->parameters[3] = shadowProjectionReady ?"
      "maximumValidatedShadowResources = 8"
      "validatedShadowResources"
      "description.Format != DXGI_FORMAT_R16_UNORM"
      "D3D11_SRV_DIMENSION_TEXTURE2DARRAY"
      "description.Texture2DArray.ArraySize != 4"
      "uploadDiagnosticConstants("
      "D3D11_BIND_RENDER_TARGET"
      "CreateRenderTargetView"
      "renderTargetFormat"
      "D3DCompile"
      "std::scoped_lock lock(state.mutex)"
      "OMSetRenderTargets(1, &target, nullptr)"
      "PSSetShaderResources("
      "PSSetSamplers("
      "PSSetConstantBuffers("
      "std::array<ID3D11ShaderResourceView*, 2> pixelResources"
      "std::array<ID3D11SamplerState*, 2> pixelSamplers"
      "pairedComparisonSampler"
      "pairedNativeDFLightConstantBuffer.Get()"
      "pairedNativeStereoConstantBuffer.Get()"
      "pairedNativeCameraConstantBuffer.Get()"
      "state.depthSampler.Get(),\n                pairedComparisonSampler.Get()"
      "state.context->PSSetConstantBuffers(\n                    2,"
      "state.context->PSSetConstantBuffers(\n                    8,"
      "state.context->PSSetConstantBuffers(\n                    12,"
      "std::array<ID3D11ShaderResourceView*, 2>"
      "nullResources{}"
      "shadowSampleDraws.fetch_add("
      "SetPredication(nullptr, FALSE)"
      "Draw(3, 0)"
      "successfulDraws.fetch_add")
    string(FIND "${guard_source}\n${diagnostic_source}"
      "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo diagnostic contract regression: '${required_text}' is absent from the guarded compositor sources")
    endif()
  endforeach()

  foreach(forbidden_packet_resource_text IN ITEMS
      "acquireQualifiedDFLightShadowResource(")
    string(FIND "${diagnostic_source}"
      "${forbidden_packet_resource_text}" packet_resource_at)
    if(NOT packet_resource_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo diagnostic contract regression: packet-stage shadow resource fallback re-entered the compositor: ${forbidden_packet_resource_text}")
    endif()
  endforeach()

  foreach(required_shader_text IN ITEMS
      "Texture2DArray<float> directionalShadow : register(t1)"
      "column_major float4x4 inversePrimary"
      "cbuffer NativeDFLight : register(b2)"
      "float4 nativeDFLight[46]"
      "cbuffer NativeStereo : register(b8)"
      "float4 nativeStereo[1]"
      "cbuffer NativeCamera : register(b12)"
      "float4 nativeCamera[51]"
      "SamplerComparisonState shadowComparison : register(s1)"
      "nativeShadowJitter[16]"
      "sampleNativeShadowCascade("
      "receiverBiasScale = cascade == 0u ? 0.275f : 1.0f"
      "nativeDFLight[37].z * 3.0f"
      "nativeDFLight[38].zw"
      "nativeDFLight[39].zw"
      "sampleIndex < 16u"
      "SampleCmpLevelZero("
      "visibility * 0.0625f"
      "const float3 absoluteWorldPosition ="
      "relativePosition + eyeOrigin[eye].xyz"
      "worldGridSignal(absoluteWorldPosition)"
      "if (parameters.w >= 1.5f)"
      "absoluteWorldPosition / 64.0f"
      "fwidth(gridCoordinate.x)"
      "const float3 gridColor = float3(0.15f, 1.0f, 0.25f)"
      "projectShadowPosition("
      "const uint shadowEye = eye"
      "const bool compressedNearDepth = depth <= 0.01f"
      "depth * 100.0f"
      "depth * 1.01f - 0.01f"
      "input.position.xy * nativeDFLight[45].xy * nativeDFLight[0].xy"
      "input.position.x * nativeDFLight[0].x * 2.0f - 1.0f"
      "1.0f - input.position.y * nativeDFLight[0].y * 2.0f"
      "eye == 0u ? 0.5f : -0.5f"
      "eyeClipOffset * nativeStereo[0].x"
      "nativeStereo[0].x + 1.0f"
      "compressedNearDepth ? 40u : 32u"
      "dot(nativeCamera[nativeCameraRow + 0u], nativeClip)"
      "dot(nativeCamera[nativeCameraRow + 3u], nativeClip)"
      "shadowHomogeneous.xyz / shadowW"
      "dot(nativeDFLight[13], position)"
      "dot(nativeDFLight[16], position)"
      "dot(nativeDFLight[25], position)"
      "dot(nativeDFLight[28], position)"
      "parameters.w <= 0.5f"
      "const float splitNear = nativeDFLight[11].x"
      "const float splitFar = nativeDFLight[12].x"
      "nativeDepth < splitFar"
      "nativeDepth > splitNear"
      "blendLinear * blendLinear"
      "float3(1.0f, 0.18f, 0.05f)"
      "float3(0.15f, 0.95f, 0.35f)"
      "const float3 shadowClassification ="
      "return float4(shadowClassification, 0.62f)")
    string(FIND "${shader_source}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo diagnostic shadow-sampling regression: '${required_shader_text}' is absent from ${shader_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "ClearState("
      "ClearRenderTargetView("
      "directionalShadow.SampleLevel("
      "smoothstep(-0.0015f, 0.0015f, depthDelta)"
      "insideShadowVolume("
      "absoluteWorldPosition - shadowOrigin"
      "nativeWorldGrid"
      "mul(inverseComposite[eye], nativeClip)"
      "acquireDFLightShadowProjection(shadowProjection)"
      "shadowProjection.reconstructionCamera"
      "constants->nativeViewport"
      "constants->shadowRows"
      "constants->shadowFilter"
      "constants->cascadeDepthRanges")
    string(FIND "${diagnostic_source}\n${shader_source}"
      "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo diagnostic contract regression: forbidden implementation '${forbidden_text}' appears in the compositor sources")
    endif()
  endforeach()
endfunction()

if(DEFINED D3D11_STATE_GUARD_SOURCE AND DEFINED STEREO_DIAGNOSTIC_SOURCE AND
    DEFINED STEREO_DIAGNOSTIC_SHADER_SOURCE)
  godrays_verify_stereo_diagnostic(
    "${D3D11_STATE_GUARD_SOURCE}"
    "${STEREO_DIAGNOSTIC_SOURCE}"
    "${STEREO_DIAGNOSTIC_SHADER_SOURCE}")
endif()
