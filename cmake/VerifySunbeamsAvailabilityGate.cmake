function(godrays_verify_sunbeams_availability_gate
    gate_source gate_header policy_source policy_header loader_source)
  foreach(path IN ITEMS
      "${gate_source}"
      "${gate_header}"
      "${policy_source}"
      "${policy_header}"
      "${loader_source}")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR
        "Sunbeams availability contract input is missing: ${path}")
    endif()
  endforeach()

  file(READ "${gate_source}" gate)
  file(READ "${gate_header}" gate_declarations)
  file(READ "${policy_source}" policy)
  file(READ "${policy_header}" policy_declarations)
  file(READ "${loader_source}" loader)
  set(contract
    "${gate_declarations}\n${gate}\n${policy_declarations}\n${policy}\n${loader}")

  foreach(required_text IN ITEMS
      "iniSettingVtableRva = 0x02C81230"
      "sunbeamsSettingRecordRva = 0x037C76E8"
      "sunbeamsSettingNameRva = 0x02D7A3C0"
      "sunbeamsAvailabilityRva = 0x0689AC94"
      "sunbeamsConsumerRva = 0x0288D156"
      "bUseSunbeams:Display"
      "GetModuleHandleW(nullptr)"
      "VirtualQuery("
      "writableRange("
      "InterlockedExchange8("
      "compareRip{ 0x80, 0x3D }"
      "consumer + 2"
      "sunbeamsConsumerRva + 7 + displacement"
      "vtable != moduleBase_ + iniSettingVtableRva"
      "namePointer != moduleBase_ + sunbeamsSettingNameRva"
      "record[8] > 1"
      "originalSettingValue_ = record[8] != 0"
      "originalAvailabilityValue_ = *availability != 0"
      "moduleBase_ + sunbeamsSettingRecordRva + 8"
      "moduleBase_ + sunbeamsAvailabilityRva"
      "activePolicy_.enabled"
      "GodraysPolicy"
      "godraysRequested"
      "bEnableGodrays"
      "FOLDERID_Documents"
      "L\"My Games\" / L\"Fallout4VR\""
      "L\"Mods_Config\""
      "L\"FO4VRGodrays\""
      "L\"FO4VRGodrays.ini\""
      "maximumConfigSize = 1024 * 1024"
      "configChangeDebounce = std::chrono::milliseconds(100)"
      "stableWriteTime != writeTime"
      "source.size() != sizeBefore"
      "parseGodraysPolicy("
      "godraysPolicyTemplate()"
      "GodraysPolicyConsumer"
      "ChangeNotification"
      "FindFirstChangeNotificationW("
      "FindNextChangeNotification("
      "WaitForSingleObject("
      "std::jthread"
      "monitorConfigChanges("
      "applyHotReloadFromDisk()"
      "consumer(enabled)"
      "startSunbeamsAvailabilityGate()"
      "startSunbeamsAvailabilityHotReload("
      "restoreSunbeamsAvailabilityGate()"
      "refreshSunbeamsAvailabilityGate()"
      "setSunbeamsOwnedRendererEnabled(")
    string(FIND "${contract}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams availability contract regression: '${required_text}' is absent")
    endif()
  endforeach()

  foreach(removed_policy_text IN ITEMS
      "bUseSunbeams="
      "bShowStereoDiagnosticOverlay"
      "stereoDiagnosticOverlay")
    string(FIND "${policy_declarations}\n${policy}"
      "${removed_policy_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Godrays policy still exposes removed setting '${removed_policy_text}'")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "REL::ID("
      "REL::Offset("
      "REL::Relocation"
      "Data/F4SE/Plugins"
      "profiles/"
      "modlist.txt"
      "CreateThread(")
    string(FIND "${gate}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams availability contract contains forbidden '${forbidden_text}'")
    endif()
  endforeach()

  string(FIND "${gate}" "void applyPolicy() noexcept" apply_at)
  string(FIND "${gate}" "std::mutex mutex_" apply_end)
  if(apply_at EQUAL -1 OR apply_end EQUAL -1 OR
      NOT apply_at LESS apply_end)
    message(FATAL_ERROR
      "Sunbeams availability contract regression: apply boundary could not be isolated")
  endif()
  math(EXPR apply_length "${apply_end} - ${apply_at}")
  string(SUBSTRING "${gate}" ${apply_at} ${apply_length} apply_source)
  string(FIND "${apply_source}"
    "moduleBase_ + sunbeamsSettingRecordRva + 8" setting_at)
  string(FIND "${apply_source}"
    "moduleBase_ + sunbeamsAvailabilityRva" availability_at)
  string(FIND "${apply_source}" "activePolicy_.enabled" requested_at)
  if(setting_at EQUAL -1 OR availability_at EQUAL -1 OR
      requested_at EQUAL -1 OR NOT setting_at LESS availability_at)
    message(FATAL_ERROR
      "Sunbeams availability contract regression: startup capability must be preserved before requested availability is applied")
  endif()

  string(FIND "${loader}"
    "extern \"C\" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Load("
    load_at)
  if(load_at EQUAL -1)
    message(FATAL_ERROR
      "Sunbeams availability contract regression: F4SEPlugin_Load could not be isolated")
  endif()
  string(SUBSTRING "${loader}" ${load_at} -1 load_source)
  string(FIND "${load_source}" "F4SE::Init(a_f4se, false)" init_at)
  string(FIND "${load_source}"
    "startSunbeamsAvailabilityGate()" gate_at)
  string(FIND "${load_source}"
    "setSunbeamsOwnedRendererEnabled(" renderer_policy_at)
  string(FIND "${load_source}"
    "installEarlyD3D11Bootstrap()" bootstrap_at)
  if(init_at EQUAL -1 OR gate_at EQUAL -1 OR renderer_policy_at EQUAL -1 OR
      bootstrap_at EQUAL -1 OR NOT init_at LESS gate_at OR
      NOT gate_at LESS renderer_policy_at OR
      NOT renderer_policy_at LESS bootstrap_at)
    message(FATAL_ERROR
      "Godrays host contract regression: gate and renderer policy must publish after F4SE initialization and before renderer interception")
  endif()

  string(FIND "${load_source}"
    "RegisterListener(onF4SEMessage)" listener_at)
  string(FIND "${load_source}"
    "startSunbeamsAvailabilityHotReload(" hot_reload_at)
  if(listener_at EQUAL -1 OR hot_reload_at EQUAL -1 OR
      NOT listener_at LESS hot_reload_at)
    message(FATAL_ERROR
      "Godrays hot-reload contract regression: the config watcher must start only after F4SE listener ownership is established")
  endif()
endfunction()

if(DEFINED SUNBEAMS_GATE_SOURCE AND
    DEFINED SUNBEAMS_GATE_HEADER AND
    DEFINED SUNBEAMS_POLICY_SOURCE AND
    DEFINED SUNBEAMS_POLICY_HEADER AND
    DEFINED LOADER_SOURCE)
  godrays_verify_sunbeams_availability_gate(
    "${SUNBEAMS_GATE_SOURCE}"
    "${SUNBEAMS_GATE_HEADER}"
    "${SUNBEAMS_POLICY_SOURCE}"
    "${SUNBEAMS_POLICY_HEADER}"
    "${LOADER_SOURCE}")
endif()
