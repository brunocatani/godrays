function(godrays_verify_gfsdk_context_probe source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "GFSDK context probe source is missing: ${source_path}")
  endif()

  file(READ "${source_path}" probe_source)
  foreach(required_text IN ITEMS
      "expectedLibraryVersion = 0x00010002"
      "expectedLibraryBytes = 348160"
      "GFSDK_GodraysLib.x64.dll"
      "GFSDK_GodraysLib_GetVersion"
      "GFSDK_GodraysLib_OpenDX"
      "GFSDK_GodraysLib_Close"
      "GetModuleFileNameW("
      ".parent_path()"
      "std::filesystem::file_size("
      "LoadLibraryExW("
      "LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR"
      "LOAD_LIBRARY_SEARCH_DEFAULT_DIRS"
      "capturedD3D11Device()"
      "const auto firstOpenStatus = openDx("
      "const auto secondOpenStatus = openDx("
      "firstContext == secondContext"
      "const auto secondCloseStatus = close(secondContext)"
      "close(firstContext)"
      "No accumulation or frame rendering was entered")
    string(FIND "${probe_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK context probe regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "GFSDK_GodraysLib_BeginAccumulation"
      "GFSDK_GodraysLib_GetInternalDepth"
      "GFSDK_GodraysLib_RenderVolume"
      "GFSDK_GodraysLib_EndAccumulation"
      "GFSDK_GodraysLib_ApplyLighting"
      "CreateThread("
      "std::thread")
    string(FIND "${probe_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK context probe regression: forbidden rendering or unmanaged-thread boundary '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED GFSDK_CONTEXT_PROBE_SOURCE)
  godrays_verify_gfsdk_context_probe("${GFSDK_CONTEXT_PROBE_SOURCE}")
endif()
