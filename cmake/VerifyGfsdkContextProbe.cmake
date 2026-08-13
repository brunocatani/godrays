function(godrays_verify_gfsdk_context_probe source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "GFSDK context probe source is missing: ${source_path}")
  endif()

  file(READ "${source_path}" probe_source)
  foreach(required_text IN ITEMS
      "GfsdkLibrary library;"
      "if (!library.load())"
      "gfsdkExpectedLibraryBytes"
      "const auto& api = library.api()"
      "capturedD3D11Device()"
      "const auto firstOpenStatus = api.openDx("
      "const auto secondOpenStatus = api.openDx("
      "firstContext == secondContext"
      "const auto secondCloseStatus = api.close(secondContext)"
      "api.close(firstContext)"
      "No accumulation or frame rendering was entered")
    string(FIND "${probe_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK context probe regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      ".beginAccumulation("
      ".getInternalDepth("
      ".renderVolume("
      ".endAccumulation("
      ".applyLighting("
      "LoadLibraryExW("
      "GetProcAddress("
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
