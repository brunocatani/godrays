function(godrays_verify_gfsdk_api source_path header_path)
  foreach(path IN ITEMS "${source_path}" "${header_path}")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR "GFSDK API contract input is missing: ${path}")
    endif()
  endforeach()

  file(READ "${source_path}" api_source)
  file(READ "${header_path}" api_header)
  set(api_contract "${api_header}\n${api_source}")
  foreach(required_text IN ITEMS
      "gfsdkExpectedLibraryVersion = 0x00010002"
      "gfsdkExpectedLibraryBytes = 348160"
      "GFSDK_GodraysLib.x64.dll"
      "GFSDK_GodraysLib_GetVersion"
      "GFSDK_GodraysLib_OpenDX"
      "GFSDK_GodraysLib_Close"
      "GFSDK_GodraysLib_BeginAccumulation"
      "GFSDK_GodraysLib_GetInternalDepth"
      "GFSDK_GodraysLib_RenderVolume"
      "GFSDK_GodraysLib_EndAccumulation"
      "GFSDK_GodraysLib_ApplyLighting"
      "GFSDK_GodraysLib_SetDebugMode"
      "using GfsdkBeginAccumulation"
      "using GfsdkGetInternalDepth"
      "using GfsdkRenderVolume"
      "using GfsdkEndAccumulation"
      "using GfsdkApplyLighting"
      "GetModuleFileNameW("
      ".parent_path()"
      "std::filesystem::file_size("
      "LoadLibraryExW("
      "LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR"
      "LOAD_LIBRARY_SEARCH_DEFAULT_DIRS"
      "GetProcAddress("
      "api_.complete()"
      "versionStatus_ = api_.getVersion(&version_)"
      "version_ != gfsdkExpectedLibraryVersion"
      "catch (...)"
      "ERROR_UNHANDLED_EXCEPTION"
      "FreeLibrary(")
    string(FIND "${api_contract}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK API regression: '${required_text}' is absent from ${source_path} / ${header_path}")
    endif()
  endforeach()

  foreach(required_member IN ITEMS
      "getVersion && openDx && close && beginAccumulation"
      "getInternalDepth && renderVolume && endAccumulation"
      "applyLighting && setDebugMode")
    string(FIND "${api_source}" "${required_member}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK API regression: completeness gate '${required_member}' is absent from ${source_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "LoadLibraryW("
      "LoadLibraryA("
      "GetModuleHandleW("
      "GetModuleHandleA(")
    string(FIND "${api_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK API regression: unsafe library fallback '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED GFSDK_API_SOURCE AND DEFINED GFSDK_API_HEADER)
  godrays_verify_gfsdk_api("${GFSDK_API_SOURCE}" "${GFSDK_API_HEADER}")
endif()
