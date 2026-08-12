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
      "ReadProcessMemory"
      "InterlockedCompareExchangePointer"
      "VirtualProtect"
      "FlushInstructionCache"
      "captureDevice"
      "#include \"render/ShadowResourceDiagnostic.h\""
      "prepareShadowResourceDiagnostic()"
      "Shader creation begins immediately after this creation call"
      "deviceCreationImportCell"
      "importProtectionRestored")
    string(FIND "${bootstrap_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "D3D11 bootstrap contract regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

  string(FIND "${bootstrap_source}"
    "[[nodiscard]] void* readPointerCell" reader_start)
  string(FIND "${bootstrap_source}"
    "[[nodiscard]] bool isExecutableAddress" reader_end)
  if(reader_start EQUAL -1 OR reader_end EQUAL -1 OR
      reader_end LESS_EQUAL reader_start)
    message(FATAL_ERROR
      "D3D11 bootstrap contract regression: pointer reader boundary could not be isolated in ${source_path}")
  endif()
  math(EXPR reader_length "${reader_end} - ${reader_start}")
  string(SUBSTRING "${bootstrap_source}" "${reader_start}"
    "${reader_length}" reader_source)
  string(FIND "${reader_source}" "ReadProcessMemory" safe_reader_at)
  if(safe_reader_at EQUAL -1)
    message(FATAL_ERROR
      "D3D11 bootstrap contract regression: pointer reader no longer supports read-only IAT pages in ${source_path}")
  endif()
  string(FIND "${reader_source}"
    "InterlockedCompareExchangePointer" unsafe_reader_at)
  if(NOT unsafe_reader_at EQUAL -1)
    message(FATAL_ERROR
      "D3D11 bootstrap contract regression: pointer reader performs a write-class interlocked operation before VirtualProtect in ${source_path}")
  endif()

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
