function(godrays_verify_native_fog_ownership
    source_path header_path loader_path renderer_path)
  foreach(path IN ITEMS
      "${source_path}"
      "${header_path}"
      "${loader_path}"
      "${renderer_path}")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR
        "Native fog ownership input is missing: ${path}")
    endif()
  endforeach()

  file(READ "${source_path}" source)
  file(READ "${header_path}" header)
  file(READ "${loader_path}" loader)
  file(READ "${renderer_path}" renderer)

  foreach(required IN ITEMS
      "bFogEnabled:Weather"
      "RE::GetINISetting("
      "RE::Setting::SETTING_TYPE::kBinary"
      "originalFogEnabled_ = setting_->GetBinary()"
      "setting_->SetBinary("
      "enabled ? false : originalFogEnabled_"
      "startNativeFogOwnership("
      "startNativeFogOwnership(false)"
      "setCustomAtmosphereEnabled("
      "restoreNativeFogOwnership()"
      "nativeFogOwnershipSnapshot()"
      "sunbeams.godraysRequested && nativeFogReady"
      "nativeFog.started ||"
      "if (!nativeFog.customAtmosphereEnabled)"
      "if (nativeFog.originalFogEnabled)")
    string(FIND "${source}\n${header}\n${loader}\n${renderer}"
      "${required}" found)
    if(found EQUAL -1)
      message(FATAL_ERROR
        "Native fog ownership regression: '${required}' is absent")
    endif()
  endforeach()

  foreach(forbidden IN ITEMS
      "REL::ID("
      "REL::Offset("
      "REL::Relocation"
      "ReadProcessMemory("
      "WriteProcessMemory(")
    string(FIND "${source}" "${forbidden}" found)
    if(NOT found EQUAL -1)
      message(FATAL_ERROR
        "Native fog ownership guessed engine state through '${forbidden}'")
    endif()
  endforeach()

  string(FIND "${loader}" "startNativeFogOwnership(" start_at)
  string(FIND "${loader}"
    "sunbeams.godraysRequested && nativeFogReady" fail_closed_at)
  if(start_at EQUAL -1 OR fail_closed_at EQUAL -1 OR
      NOT start_at LESS fail_closed_at)
    message(FATAL_ERROR
      "Native fog ownership failure no longer disables custom atmosphere")
  endif()

  string(FIND "${loader}"
    "F4SEPlugin_Load(" load_at)
  if(load_at EQUAL -1 OR NOT start_at LESS load_at)
    message(FATAL_ERROR
      "Native fog ownership is no longer deferred until an F4SE game-data message")
  endif()
endfunction()

if(DEFINED NATIVE_FOG_OWNERSHIP_SOURCE AND
    DEFINED NATIVE_FOG_OWNERSHIP_HEADER AND
    DEFINED LOADER_SOURCE AND
    DEFINED SUNBEAMS_OWNED_RENDERER_SOURCE)
  godrays_verify_native_fog_ownership(
    "${NATIVE_FOG_OWNERSHIP_SOURCE}"
    "${NATIVE_FOG_OWNERSHIP_HEADER}"
    "${LOADER_SOURCE}"
    "${SUNBEAMS_OWNED_RENDERER_SOURCE}")
endif()
