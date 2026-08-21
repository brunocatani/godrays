function(godrays_verify_sunbeams_draw_diagnostic
    diagnostic_path
    diagnostic_header_path
    hook_path
    fix_path
    fix_header_path
    depth_path
    depth_header_path
    camera_path)
  foreach(required_path IN ITEMS
      "${diagnostic_path}"
      "${diagnostic_header_path}"
      "${hook_path}"
      "${fix_path}"
      "${fix_header_path}"
      "${depth_path}"
      "${depth_header_path}"
      "${camera_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Retained Sunbeams draw diagnostic source is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${diagnostic_path}" diagnostic_source)
  file(READ "${diagnostic_header_path}" diagnostic_header)
  file(READ "${hook_path}" hook_source)
  file(READ "${fix_path}" fix_source)
  file(READ "${fix_header_path}" fix_header)
  file(READ "${depth_path}" depth_source)
  file(READ "${depth_header_path}" depth_header)
  file(READ "${camera_path}" camera_source)

  foreach(required_diagnostic_text IN ITEMS
      "shaderResourceSlots = 16"
      "constantBufferSlots = 14"
      "samplerSlots = 4"
      "renderTargetSlots = 4"
      "viewportSlots = 4"
      "context->PSGetShader("
      "isSunbeamsStereoPixelShader(pixelShader.Get())"
      "context->PSGetShaderResources("
      "context->PSGetConstantBuffers("
      "context->PSGetSamplers("
      "context->OMGetRenderTargets("
      "context->RSGetViewports("
      "inspectCurrentSceneDepth()"
      "captureStereoCameraSnapshot()"
      "capturePredecessorTransition(context, nextShader)"
      "predecessorCaptureCompleted.store(true, std::memory_order_release)"
      "matchingResourceSlot("
      "Retained Sunbeams predecessor transition:"
      "captureCompleted.store(true, std::memory_order_release)"
      "QueueUserWorkItem("
      "reportExactSunbeamsDraw"
      "activeContext.load(std::memory_order_acquire) != context"
      "captureStarted.compare_exchange_strong("
      "SunbeamsDrawDiagnosticSnapshot")
    string(FIND "${diagnostic_source}\n${diagnostic_header}"
      "${required_diagnostic_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams exact-draw regression: '${required_diagnostic_text}' is absent")
    endif()
  endforeach()

  foreach(required_identity_text IN ITEMS
      "Microsoft::WRL::ComPtr<ID3D11PixelShader>"
      "replacementShaderOwner"
      "std::atomic<ID3D11PixelShader*> replacementShader"
      "fix.replacementShader.store("
      "std::memory_order_release"
      "isSunbeamsStereoPixelShader("
      "state().replacementShader.load("
      "std::memory_order_acquire")
    string(FIND "${fix_source}\n${fix_header}"
      "${required_identity_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams shader-identity regression: '${required_identity_text}' is absent")
    endif()
  endforeach()

  foreach(required_depth_text IN ITEMS
      "CurrentSceneDepthObservation"
      "inspectCurrentSceneDepth() noexcept"
      "std::scoped_lock lock(captureMutex)"
      "liveCapture.frameEpoch == result.currentEpoch"
      "liveCapture.shaderResourceView"
      "liveCapture.width != 0"
      "liveCapture.height != 0")
    string(FIND "${depth_source}\n${depth_header}"
      "${required_depth_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams current-depth regression: '${required_depth_text}' is absent")
    endif()
  endforeach()

  foreach(required_hook_text IN ITEMS
      "#include \"render/SunbeamsDrawDiagnostic.h\""
      "shader ? *shader : nullptr"
      "observeSunbeamsPixelShaderTransition(context, boundShader)"
      "observeSunbeamsPixelShaderBinding(context, boundShader)"
      "SunbeamsDrawMethod::drawIndexed"
      "SunbeamsDrawMethod::draw"
      "SunbeamsDrawMethod::drawIndexedInstanced"
      "SunbeamsDrawMethod::drawInstanced")
    string(FIND "${hook_source}" "${required_hook_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams draw-hook regression: '${required_hook_text}' is absent")
    endif()
  endforeach()

  string(FIND "${hook_source}"
    "observeSunbeamsPixelShaderTransition(context, boundShader)" transition_hook_at)
  string(FIND "${hook_source}"
    "observeSunbeamsPixelShaderBinding(context, boundShader)" binding_hook_at)
  if(transition_hook_at EQUAL -1 OR binding_hook_at EQUAL -1 OR
      NOT transition_hook_at LESS binding_hook_at)
    message(FATAL_ERROR
      "Retained Sunbeams transition-order regression: predecessor state must be captured before the replacement shader binding is observed")
  endif()
  string(SUBSTRING "${hook_source}"
    ${transition_hook_at} -1 transition_hook_tail)
  string(FIND "${transition_hook_tail}" "original(" transition_original_at)
  string(FIND "${transition_hook_tail}"
    "observeSunbeamsPixelShaderBinding(context, boundShader)"
    transition_binding_at)
  if(transition_original_at EQUAL -1 OR transition_binding_at EQUAL -1 OR
      NOT transition_original_at LESS transition_binding_at)
    message(FATAL_ERROR
      "Retained Sunbeams transition-order regression: predecessor state must be captured before PSSetShader and binding observation must follow PSSetShader")
  endif()

  foreach(required_camera_text IN ITEMS
      "StereoCameraSnapshot captureStereoCameraSnapshot() noexcept"
      "result.matrixD0EyeDifference"
      "result.determinant")
    string(FIND "${camera_source}" "${required_camera_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams stereo-camera regression: '${required_camera_text}' is absent")
    endif()
  endforeach()

  string(FIND "${diagnostic_source}"
    "void observeSunbeamsDraw(" observe_start)
  string(FIND "${diagnostic_source}"
    "SunbeamsDrawDiagnosticSnapshot\n        sunbeamsDrawDiagnosticSnapshot()"
    observe_end)
  if(observe_start EQUAL -1 OR observe_end EQUAL -1 OR
      NOT observe_start LESS observe_end)
    message(FATAL_ERROR
      "Retained Sunbeams draw observer boundary could not be verified")
  endif()
  math(EXPR observe_length "${observe_end} - ${observe_start}")
  string(SUBSTRING "${diagnostic_source}"
    ${observe_start} ${observe_length} observe_source)
  foreach(forbidden_hot_path_text IN ITEMS
      "logging::"
      "Map("
      "CopyResource("
      "Sleep("
      "std::format")
    string(FIND "${observe_source}" "${forbidden_hot_path_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams draw observer hot-path regression: '${forbidden_hot_path_text}' is forbidden")
    endif()
  endforeach()

  string(FIND "${diagnostic_source}"
    "void observeSunbeamsPixelShaderTransition(" transition_start)
  string(FIND "${diagnostic_source}"
    "void observeSunbeamsPixelShaderBinding(" transition_end)
  if(transition_start EQUAL -1 OR transition_end EQUAL -1 OR
      NOT transition_start LESS transition_end)
    message(FATAL_ERROR
      "Retained Sunbeams transition observer boundary could not be verified")
  endif()
  math(EXPR transition_length "${transition_end} - ${transition_start}")
  string(SUBSTRING "${diagnostic_source}"
    ${transition_start} ${transition_length} transition_source)
  foreach(forbidden_transition_text IN ITEMS
      "logging::"
      "Map("
      "CopyResource("
      "Sleep("
      "std::format")
    string(FIND "${transition_source}" "${forbidden_transition_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams transition observer hot-path regression: '${forbidden_transition_text}' is forbidden")
    endif()
  endforeach()
endfunction()

if(DEFINED SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE AND
    DEFINED SUNBEAMS_DRAW_DIAGNOSTIC_HEADER AND
    DEFINED SHADOW_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED SUNBEAMS_STEREO_FIX_SOURCE AND
    DEFINED SUNBEAMS_STEREO_FIX_HEADER AND
    DEFINED DEPTH_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED DEPTH_RESOURCE_DIAGNOSTIC_HEADER AND
    DEFINED STEREO_CAMERA_SOURCE)
  godrays_verify_sunbeams_draw_diagnostic(
    "${SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE}"
    "${SUNBEAMS_DRAW_DIAGNOSTIC_HEADER}"
    "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${SUNBEAMS_STEREO_FIX_SOURCE}"
    "${SUNBEAMS_STEREO_FIX_HEADER}"
    "${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${DEPTH_RESOURCE_DIAGNOSTIC_HEADER}"
    "${STEREO_CAMERA_SOURCE}")
endif()
