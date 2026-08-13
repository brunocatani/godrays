function(godrays_verify_gfsdk_resource_probe source_path header_path compositor_path loader_path)
  foreach(path IN ITEMS
      "${source_path}"
      "${header_path}"
      "${compositor_path}"
      "${loader_path}")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR "GFSDK resource probe input is missing: ${path}")
    endif()
  endforeach()

  file(READ "${source_path}" probe_source)
  file(READ "${header_path}" probe_header)
  file(READ "${compositor_path}" compositor_source)
  file(READ "${loader_path}" loader_source)
  set(probe_contract "${probe_header}\n${probe_source}")

  foreach(required_text IN ITEMS
      "probeDistanceScale = 1.0F"
      "probeTechnique = 0u"
      "probeBufferSize = 1u"
      "probeEnable = true"
      "probeQuality = 1u"
      "DXGI_FORMAT_R8G8B8A8_UNORM"
      "DXGI_FORMAT_R24G8_TYPELESS"
      "DXGI_FORMAT_D24_UNORM_S8_UINT"
      "DXGI_FORMAT_R24_UNORM_X8_TYPELESS"
      "D3D11_DSV_DIMENSION_TEXTURE2DMS"
      "D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE"
      "D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE"
      "ID3D11Device1"
      "ID3D11DeviceContext1"
      "CreateDeviceContextState("
      "SwapDeviceContextState("
      "ScopedContextState isolatedState("
      "std::unique_lock lock(state.mutex, std::try_to_lock)"
      "api.beginAccumulation("
      "api.getInternalDepth("
      "api.endAccumulation("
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
      "QueueUserWorkItem("
      "No RenderVolume or ApplyLighting call was entered")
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
      ".renderVolume("
      ".applyLighting("
      "LoadLibraryExW("
      "GetProcAddress("
      "std::thread"
      "CreateThread(")
    string(FIND "${probe_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: forbidden renderer/lifetime operation '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()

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

  foreach(required_text IN ITEMS
      "runGfsdkResourceProbeOnRendererThread("
      "capturedD3D11Context()")
    string(FIND "${compositor_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: compositor boundary '${required_text}' is absent from ${compositor_path}")
    endif()
  endforeach()

  string(FIND "${compositor_source}"
    "runGfsdkResourceProbeOnRendererThread(" renderer_probe_at)
  string(FIND "${compositor_source}"
    "overlayEnabled.load(std::memory_order_acquire)" overlay_gate_at)
  if(renderer_probe_at EQUAL -1 OR overlay_gate_at EQUAL -1 OR
      NOT renderer_probe_at LESS overlay_gate_at)
    message(FATAL_ERROR
      "GFSDK resource probe regression: renderer-thread probe must run before the optional visual-overlay gate")
  endif()

  foreach(required_text IN ITEMS
      "stageGfsdkResourceProbe("
      "prepareGfsdkResourceProbe("
      "capturedD3D11Device()"
      "submission.submittedTargetWidth"
      "submission.submittedTargetHeight"
      "gfsdkResourceProbeSnapshot()")
    string(FIND "${loader_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK resource probe regression: staging boundary '${required_text}' is absent from ${loader_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED GFSDK_RESOURCE_PROBE_SOURCE AND
    DEFINED GFSDK_RESOURCE_PROBE_HEADER AND
    DEFINED STEREO_DIAGNOSTIC_SOURCE AND
    DEFINED LOADER_SOURCE)
  godrays_verify_gfsdk_resource_probe(
    "${GFSDK_RESOURCE_PROBE_SOURCE}"
    "${GFSDK_RESOURCE_PROBE_HEADER}"
    "${STEREO_DIAGNOSTIC_SOURCE}"
    "${LOADER_SOURCE}")
endif()
