function(godrays_verify_gfsdk_late_composite
    source_path
    header_path
    shader_path
    patch_path
    loader_path
    state_guard_path)
  foreach(path IN ITEMS
      "${source_path}"
      "${header_path}"
      "${shader_path}"
      "${patch_path}"
      "${loader_path}"
      "${state_guard_path}")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR
        "Late GFSDK HDR composite contract input is missing: ${path}")
    endif()
  endforeach()

  file(READ "${source_path}" source)
  file(READ "${header_path}" header)
  file(READ "${shader_path}" shader)
  file(READ "${patch_path}" patch)
  file(READ "${loader_path}" loader)
  file(READ "${state_guard_path}" state_guard)
  set(contract "${header}\n${source}\n${shader}\n${patch}\n${loader}\n${state_guard}")

  foreach(required_text IN ITEMS
      "waitForStereoWorkCallsiteRva ="
      "0x0284EC8F"
      "waitForStereoWorkTargetRva ="
      "0x028BBAC0"
      "originalWaitCall"
      "waitCallBoundary"
      "waitTargetPrologue"
      "runtime::matchesProcessBytes("
      "runtime::callTargets(callsite, originalTarget)"
      "callPatch.configure(callsite, originalWaitCall)"
      "callPatch.markPotentiallyInstalled()"
      "write_call<5>("
      "callPatch.captureInstalledBytes()"
      "callPatch.rollback()"
      "callPatch.ownsCode()"
      "REL::Module::IsVR()"
      "F4SE::RUNTIME_VR_1_2_72"
      "original(coordinator)"
      "renderLateComposite()"
      "currentDepthResourceFrameEpoch()"
      "acquireGfsdkVisibleLightingFrame(epoch, frame)"
      "std::unique_lock lock(state.mutex, std::try_to_lock)"
      "OMGetRenderTargets(1, &rawTarget, nullptr)"
      "textureDescription.Width == frame.perEyeWidth * 2u"
      "textureDescription.Height == frame.perEyeHeight"
      "textureDescription.Format == DXGI_FORMAT_R11G11B10_FLOAT"
      "viewDescription.Format == DXGI_FORMAT_R11G11B10_FLOAT"
      "D3D11_RTV_DIMENSION_TEXTURE2D"
      "D3D11StateGuard guard(state.context.Get())"
      "D3D11_BLEND_ONE"
      "D3D11_COLOR_WRITE_ENABLE_RED"
      "state.context->Draw(3, 0)"
      "std::array<ID3D11ShaderResourceView*, 4> resources"
      "nullResources"
      "prepareGfsdkLateComposite("
      "installGfsdkLateCompositeHook()"
      "ownsGfsdkLateCompositeHook()"
      "gfsdkLateCompositeSnapshot()"
      "pixelResourceSlots = 5")
    string(FIND "${contract}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Late GFSDK HDR composite regression: '${required_text}' is absent")
    endif()
  endforeach()

  foreach(required_shader_text IN ITEMS
      "inline constexpr char vertex[]"
      "SV_VertexID"
      "inline constexpr char pixel[]"
      "Texture2D NativeEye0 : register(t0)"
      "Texture2D NativeEye1 : register(t1)"
      "Texture2D NativeInput0 : register(t2)"
      "Texture2D NativeInput1 : register(t3)"
      "NativeEye0.GetDimensions(eyeWidth, eyeHeight)"
      "NativeEye1.Load(int3(eyePixel, 0)).rgb"
      "NativeEye0.Load(int3(eyePixel, 0)).rgb"
      "NativeInput1.Load(int3(eyePixel, 0)).rgb"
      "NativeInput0.Load(int3(eyePixel, 0)).rgb"
      "all(isfinite(nativeOutput))"
      "all(isfinite(nativeInput))"
      "all(isfinite(nativeDelta))"
      "max(nativeDelta, 0.0f)")
    string(FIND "${shader}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Late GFSDK additive shader regression: '${required_shader_text}' is absent")
    endif()
  endforeach()

  string(FIND "${source}"
    "void hookWaitForStereoWork(void* coordinator)" hook_at)
  if(hook_at EQUAL -1)
    message(FATAL_ERROR
      "Late GFSDK composite hook boundary cannot be isolated")
  endif()
  string(SUBSTRING "${source}" ${hook_at} -1 hook_source)
  string(FIND "${hook_source}" "original(coordinator)" original_at)
  string(FIND "${hook_source}" "renderLateComposite()" render_at)
  if(original_at EQUAL -1 OR render_at EQUAL -1 OR
      NOT original_at LESS render_at)
    message(FATAL_ERROR
      "Late GFSDK composite must run after the verified FO4VR stereo-work wait")
  endif()

  foreach(forbidden_text IN ITEMS
      "ImageSpace[126]"
      "selectSunbeamsNativeCompositePixelShader"
      "CopyResource("
      "CopySubresourceRegion("
      "ClearRenderTargetView("
      "ClearDepthStencilView("
      "renderStereoDiagnostic("
      "originalSubmit("
      "D3D11_BLEND_ZERO;\n            blend.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO")
    string(FIND "${source}\n${shader}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Late GFSDK HDR composite contains forbidden integration '${forbidden_text}'")
    endif()
  endforeach()
endfunction()

if(DEFINED GFSDK_LATE_COMPOSITE_SOURCE AND
    DEFINED GFSDK_LATE_COMPOSITE_HEADER AND
    DEFINED GFSDK_LATE_COMPOSITE_SHADER_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE AND
    DEFINED LOADER_SOURCE AND
    DEFINED D3D11_STATE_GUARD_HEADER)
  godrays_verify_gfsdk_late_composite(
    "${GFSDK_LATE_COMPOSITE_SOURCE}"
    "${GFSDK_LATE_COMPOSITE_HEADER}"
    "${GFSDK_LATE_COMPOSITE_SHADER_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}"
    "${LOADER_SOURCE}"
    "${D3D11_STATE_GUARD_HEADER}")
endif()
