function(godrays_verify_depth_resource_diagnostic source_path patch_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "Depth-resource diagnostic source is missing: ${source_path}")
  endif()
  if(NOT EXISTS "${patch_path}")
    message(FATAL_ERROR "Executable call-patch source is missing: ${patch_path}")
  endif()
  get_filename_component(patch_directory "${patch_path}" DIRECTORY)
  get_filename_component(patch_name "${patch_path}" NAME_WE)
  set(patch_header "${patch_directory}/${patch_name}.h")
  if(NOT EXISTS "${patch_header}")
    message(FATAL_ERROR "Executable call-patch header is missing: ${patch_header}")
  endif()

  file(READ "${source_path}" diagnostic_source)
  file(READ "${patch_path}" patch_source)
  file(READ "${patch_header}" patch_header_source)
  set(combined_source
    "${diagnostic_source}\n${patch_source}\n${patch_header_source}")

  foreach(required_text IN ITEMS
      "commitGraphicsStateRva = 0x1D9B5D0"
      "captureCallsiteRva = 0x1D8E84A"
      "commitGraphicsStatePrologue"
      "captureCallsiteBoundary"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "runtime::matchesProcessBytes"
      "runtime::callTargets(captureCallsite, commitTarget)"
      "callPatch.markPotentiallyInstalled()"
      "write_call<5>"
      "original != commitTarget"
      "callPatch.captureInstalledBytes()"
      "callPatch.rollback()"
      "callPatch.ownsCode()"
      "capturedD3D11Context()"
      "capturedD3D11Device()"
      "OMGetRenderTargets"
      "knownSubmittedTarget"
      "depthExtent"
      "D3D11_BIND_SHADER_RESOURCE"
      "CreateShaderResourceView"
      "maximumCaptureAttempts = 50000"
      "captureRequested.exchange("
      "capturedEpoch.load("
      "cachedDepthView"
      "liveCapture"
      "acquireDepthForSubmittedTarget("
      "currentDepthResourceFrameEpoch()"
      "advanceDepthResourceFrame()"
      "frameEpoch.fetch_add("
      "ReadProcessMemory"
      "VirtualProtect"
      "FlushInstructionCache")
    string(FIND "${combined_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Depth-resource diagnostic contract regression: '${required_text}' is absent from the guarded diagnostic sources")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "RE::BSGraphics"
      "REL::ID("
      "REL::Offset("
      "REL::Relocation")
    string(FIND "${diagnostic_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Depth-resource diagnostic contract regression: forbidden dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED DEPTH_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE)
  godrays_verify_depth_resource_diagnostic(
    "${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}")
endif()
