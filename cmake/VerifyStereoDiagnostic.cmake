function(godrays_verify_stereo_diagnostic guard_path diagnostic_path)
  if(NOT EXISTS "${guard_path}")
    message(FATAL_ERROR "D3D11 state guard source is missing: ${guard_path}")
  endif()
  if(NOT EXISTS "${diagnostic_path}")
    message(FATAL_ERROR "Stereo diagnostic source is missing: ${diagnostic_path}")
  endif()

  file(READ "${guard_path}" guard_source)
  file(READ "${diagnostic_path}" diagnostic_source)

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
      "ID3D11ShaderResourceView* nullResource{}"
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

if(DEFINED D3D11_STATE_GUARD_SOURCE AND DEFINED STEREO_DIAGNOSTIC_SOURCE)
  godrays_verify_stereo_diagnostic(
    "${D3D11_STATE_GUARD_SOURCE}"
    "${STEREO_DIAGNOSTIC_SOURCE}")
endif()
