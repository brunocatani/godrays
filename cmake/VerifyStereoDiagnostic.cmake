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
      "PSGetShaderResources|PSSetShaderResources"
      "PSGetSamplers|PSSetSamplers"
      "PSGetConstantBuffers|PSSetConstantBuffers"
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
      "releaseClassInstances"
      "d3d11BootstrapSnapshot()"
      "bootstrap.deviceCaptured"
      "bootstrap.device != reinterpret_cast<std::uintptr_t>"
      "bootstrap.immediateContext != reinterpret_cast<std::uintptr_t>"
      "D3D11StateGuard guard(state.context.Get())"
      "acquireDepthForSubmittedTarget("
      "captureStereoCameraSnapshot()"
      "acquireQualifiedDFLightShadowResource(candidate)"
      "ensureQualifiedShadowResource(state)"
      "acquireDFLightShadowProjection(shadowProjection)"
      "shadowProjectionReady"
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

  foreach(required_shader_text IN ITEMS
      "Texture2DArray<float> directionalShadow : register(t1)"
      "float4 shadowRows[24]"
      "uint4 shadowState"
      "projectShadowPosition("
      "dot(shadowRows[firstRow + 0u], position)"
      "insideShadowVolume("
      "firstMatrixBit = 1u << (eye * 4u)"
      "parameters.w <= 0.5f"
      "directionalShadow.SampleLevel("
      "float3(shadowCoordinate.xy, (float)cascade)"
      "firstInside ? 0u : 1u"
      "shadowCoordinate.xy * 32.0f"
      "(1.0f - shadowDepth) * 512.0f"
      "cascade == 0u")
    string(FIND "${shader_source}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo diagnostic shadow-sampling regression: '${required_shader_text}' is absent from ${shader_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "ClearState("
      "ClearRenderTargetView(")
    string(FIND "${diagnostic_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo diagnostic contract regression: destructive context operation '${forbidden_text}' appears in ${diagnostic_path}")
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
