function(godrays_verify_d3d11_bootstrap source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "D3D11 bootstrap source is missing: ${source_path}")
  endif()

  file(READ "${source_path}" bootstrap_source)

  foreach(required_text IN ITEMS
      "D3D11CreateDeviceAndSwapChain"
      "findMainModuleImport"
      "IMAGE_DIRECTORY_ENTRY_IMPORT"
      "GetModuleHandleW(L\"d3d11.dll\")"
      "GetProcAddress"
      "currentImport != exportedFunction"
      "InterlockedCompareExchangePointer"
      "VirtualProtect"
      "FlushInstructionCache"
      "captureDevice"
      "deviceCreationImportCell"
      "importProtectionRestored")
    string(FIND "${bootstrap_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "D3D11 bootstrap contract regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "REL::Relocation"
      "REL::ID("
      "REL::Offset("
      "MH_CreateHook"
      "MH_Initialize")
    string(FIND "${bootstrap_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "D3D11 bootstrap contract regression: forbidden dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED D3D11_BOOTSTRAP_SOURCE)
  godrays_verify_d3d11_bootstrap("${D3D11_BOOTSTRAP_SOURCE}")
endif()
