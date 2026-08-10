function(godrays_verify_godrays_data_diagnostic source_path patch_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR
      "Godrays-data diagnostic source is missing: ${source_path}")
  endif()
  if(NOT EXISTS "${patch_path}")
    message(FATAL_ERROR
      "Executable byte-reader source is missing: ${patch_path}")
  endif()
  get_filename_component(patch_directory "${patch_path}" DIRECTORY)
  get_filename_component(patch_name "${patch_path}" NAME_WE)
  set(patch_header "${patch_directory}/${patch_name}.h")
  if(NOT EXISTS "${patch_header}")
    message(FATAL_ERROR
      "Executable byte-reader header is missing: ${patch_header}")
  endif()

  file(READ "${source_path}" diagnostic_source)
  file(READ "${patch_path}" patch_source)
  file(READ "${patch_header}" patch_header_source)
  set(combined_source
    "${diagnostic_source}\n${patch_source}\n${patch_header_source}")

  foreach(required_text IN ITEMS
      "skySingletonCellRva = 0x5A3D000"
      "tesSingletonCellRva = 0x5B042C0"
      "beginSunriseCacheRva = 0x5A3D090"
      "sunriseEndCacheRva = 0x5A3CF8C"
      "sunsetBeginCacheRva = 0x5A3CF90"
      "endSunsetCacheRva = 0x5A3D094"
      "godraysVtableRva = 0x2CB7CF8"
      "skySingletonIdentityRva = 0x12FB50"
      "skyConstructorIdentityRva = 0x6395A5"
      "skyTimeIdentityRva = 0x63E628"
      "skyCurrentWeatherIdentityRva = 0x63E64C"
      "skyBlendIdentityRva = 0x63E6B6"
      "skyOutgoingWeatherIdentityRva = 0x63E7E0"
      "getCurrentCellRva = 0xF5360"
      "tesSingletonUseIdentityRva = 0x639BA5"
      "cellGodraysResolverRva = 0x39BA60"
      "weatherResolveSlotsIdentityRva = 0x47647F"
      "weatherResolveGodraysIdentityRva = 0x4764EE"
      "godraysConstructorIdentityRva = 0x35A07E"
      "beginSunriseIdentityRva = 0x6446FA"
      "sunriseEndIdentityRva = 0x633FED"
      "sunsetBeginIdentityRva = 0x63403D"
      "endSunsetIdentityRva = 0x64487B"
      "skyCurrentWeatherOffset = 0x48"
      "skyOutgoingWeatherOffset = 0x50"
      "skyGameHourOffset = 0x348"
      "skyWeatherBlendOffset = 0x350"
      "skyModeOffset = 0x35C"
      "skyFlagsOffset = 0x384"
      "weatherGodraysSlotsOffset = 0xE38"
      "weatherGodraysSlotCount = 8"
      "boundaryCacheDirtyMask = 0x6C00"
      "cellBypassSkyMode = 3"
      "godraysFormType = 0x9D"
      "scatteringConversion"
      "0.18f, 0.46f, 1.0f"
      "{ 3, 4, 0, 5, 1 }"
      "{ 1, 6, 2, 7, 3 }"
      "skySingletonIdentity"
      "skyConstructorIdentity"
      "skyTimeIdentity"
      "skyCurrentWeatherIdentity"
      "skyBlendIdentity"
      "skyOutgoingWeatherIdentity"
      "getCurrentCellIdentity"
      "tesSingletonUseIdentity"
      "cellGodraysResolverIdentity"
      "weatherResolveSlotsIdentity"
      "weatherResolveGodraysIdentity"
      "godraysConstructorIdentity"
      "beginSunriseIdentity"
      "sunriseEndIdentity"
      "sunsetBeginIdentity"
      "endSunsetIdentity"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "runtime::matchesProcessBytes("
      "ReadProcessMemory"
      "output.vtable != moduleBase + godraysVtableRva"
      "output.formType != godraysFormType"
      "resolveCellGodrays(output.cell)"
      "selectTimeBlend("
      "initializeGodraysDataDiagnostic()"
      "captureGodraysDataSnapshot()")
    string(FIND "${combined_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Godrays-data diagnostic contract regression: '${required_text}' is absent from the guarded sources")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "RE::Sky"
      "RE::TESWeather"
      "RE::TESObjectCELL"
      "RE::BGSGodRays"
      "REL::ID("
      "REL::Offset("
      "REL::Relocation")
    string(FIND "${diagnostic_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Godrays-data diagnostic contract regression: forbidden dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED GODRAYS_DATA_DIAGNOSTIC_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE)
  godrays_verify_godrays_data_diagnostic(
    "${GODRAYS_DATA_DIAGNOSTIC_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}")
endif()
