function(godrays_verify_fo4vr_loader source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "FO4VR loader source is missing: ${source_path}")
  endif()

  file(READ "${source_path}" loader_source)

  string(FIND "${loader_source}" "F4SEPlugin_Query" query_start)
  string(FIND "${loader_source}" "F4SEPlugin_Load" load_start)
  if(query_start EQUAL -1 OR load_start EQUAL -1 OR
      load_start LESS_EQUAL query_start)
    message(FATAL_ERROR
      "FO4VR loader contract regression: Query/Load boundaries could not be isolated in ${source_path}")
  endif()
  math(EXPR query_length "${load_start} - ${query_start}")
  string(SUBSTRING "${loader_source}" "${query_start}"
    "${query_length}" query_source)

  foreach(required_text IN ITEMS
      "F4SEPlugin_Query"
      "a_f4se->IsEditor()"
      "REL::Module::IsVR()"
      "const auto requiredRuntime = F4SE::RUNTIME_1_10_138"
      "a_f4se->RuntimeVersion() < requiredRuntime"
      "REL::Module::get().version()"
      "executableVersion != F4SE::RUNTIME_VR_1_2_72")
    string(FIND "${query_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "FO4VR Query contract regression: '${required_text}' is absent from the Query boundary in ${source_path}")
    endif()
  endforeach()

  foreach(required_text IN ITEMS
      "F4SEPlugin_Load"
      "F4SE::Init(a_f4se, false)"
      "initializeGodraysDataDiagnostic()"
      "initializeStereoCameraReader()"
      "startSunbeamsAvailabilityGate()"
      "restoreSunbeamsAvailabilityGate()"
      "refreshSunbeamsAvailabilityGate()"
      "installEarlyD3D11Bootstrap()"
      "F4SE::AllocTrampoline(256)"
      "installSunbeamsWorldFix()"
      "setSunbeamsStereoFixEnabled("
      "installStereoSubmissionHooks()"
      "installDepthResourceDiagnostic()"
      "installShadowResourceDiagnostic()"
      "installDFLightShadowDiagnostic()"
      "prepareShadowResourceDiagnostic()"
      "GFSDK runtime execution is disabled"
      "RegisterListener(onF4SEMessage)"
      "listenerRegistered ||"
      "ownsD3D11CreationImport()"
      "ownsSunbeamsWorldFixHook()"
      "ownsStereoSubmissionHooks()"
      "ownsDepthResourceDiagnosticHook()"
      "ownsShadowResourceDiagnosticHooks()"
      "ownsDFLightShadowDiagnosticHook()")
    string(FIND "${loader_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "FO4VR Load contract regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "runGfsdkContextProbe()"
      "stageGfsdkResourceProbe("
      "prepareGfsdkResourceProbe("
      "stageGfsdkDirectionalPassInputs(")
    string(FIND "${loader_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "FO4VR Load contract regression: disabled GFSDK execution call '${forbidden_text}' is present in ${source_path}")
    endif()
  endforeach()

  string(FIND "${loader_source}"
    "assembleGfsdkDirectionalPass(" premature_pass_assembly_at)
  if(NOT premature_pass_assembly_at EQUAL -1)
    message(FATAL_ERROR
      "FO4VR Load contract regression: the directional pass was assembled before the late DFLight GPU-capture boundary.")
  endif()

  string(SUBSTRING "${loader_source}" "${load_start}" -1 load_source)
  string(FIND "${load_source}"
    "F4SE::Init(a_f4se, false)" init_at)
  string(FIND "${load_source}"
    "initializeGodraysDataDiagnostic()" godrays_data_at)
  string(FIND "${load_source}"
    "initializeStereoCameraReader()" camera_at)
  string(FIND "${load_source}"
    "startSunbeamsAvailabilityGate()" sunbeams_at)
  string(FIND "${load_source}"
    "installEarlyD3D11Bootstrap()" bootstrap_at)
  string(FIND "${load_source}"
    "F4SE::AllocTrampoline(256)" trampoline_at)
  string(FIND "${load_source}"
    "installSunbeamsWorldFix()" sunbeams_world_at)
  string(FIND "${load_source}"
    "setSunbeamsStereoFixEnabled(" sunbeams_replacement_at)
  string(FIND "${load_source}"
    "installStereoSubmissionHooks()" submission_at)
  string(FIND "${load_source}"
    "installDepthResourceDiagnostic()" depth_at)
  string(FIND "${load_source}"
    "installShadowResourceDiagnostic()" shadow_at)
  string(FIND "${load_source}"
    "installDFLightShadowDiagnostic()" dflight_at)
  string(FIND "${load_source}"
    "RegisterListener(onF4SEMessage)" listener_at)
  if(init_at EQUAL -1 OR godrays_data_at EQUAL -1 OR
      camera_at EQUAL -1 OR sunbeams_at EQUAL -1 OR
      bootstrap_at EQUAL -1 OR
      trampoline_at EQUAL -1 OR
      sunbeams_world_at EQUAL -1 OR
      sunbeams_replacement_at EQUAL -1 OR
      submission_at EQUAL -1 OR depth_at EQUAL -1 OR
      shadow_at EQUAL -1 OR dflight_at EQUAL -1 OR
      listener_at EQUAL -1 OR
      godrays_data_at LESS init_at OR
      camera_at LESS godrays_data_at OR
      sunbeams_at LESS camera_at OR
      bootstrap_at LESS sunbeams_at OR
      trampoline_at LESS bootstrap_at OR
      sunbeams_world_at LESS trampoline_at OR
      sunbeams_replacement_at LESS sunbeams_world_at OR
      submission_at LESS sunbeams_replacement_at OR
      depth_at LESS submission_at OR
      shadow_at LESS depth_at OR
      dflight_at LESS shadow_at OR
      listener_at LESS dflight_at)
    message(FATAL_ERROR
      "FO4VR Load contract regression: F4SE initialization, Godrays data identity, stereo camera identity, sunbeams gate ownership, D3D bootstrap, trampoline allocation, retained world projection, renderer-hook installation, and listener registration are no longer in their required lifetime-safe order.")
  endif()

  if(query_source MATCHES
      "RuntimeVersion\\(\\)[ \t\r\n]*[=!<>]+[ \t\r\n]*F4SE::RUNTIME_VR")
    message(FATAL_ERROR
      "FO4VR loader contract regression: QueryInterface::RuntimeVersion() was compared with a VR executable-domain constant.")
  endif()

  if(query_source MATCHES
      "RuntimeVersion\\(\\)[ \t\r\n]*[=!<>]+[ \t\r\n]*F4SE::RUNTIME_LATEST_VR")
    message(FATAL_ERROR
      "FO4VR loader contract regression: QueryInterface::RuntimeVersion() was compared with RUNTIME_LATEST_VR.")
  endif()

  if(query_source MATCHES
      "F4SE::RUNTIME_VR_[A-Za-z0-9_]+[ \t\r\n]*[=!<>]+[ \t\r\n]*a_f4se->RuntimeVersion\\(\\)")
    message(FATAL_ERROR
      "FO4VR loader contract regression: a VR executable-domain constant was compared with QueryInterface::RuntimeVersion().")
  endif()

  if(query_source MATCHES
      "F4SE::RUNTIME_LATEST_VR[ \t\r\n]*[=!<>]+[ \t\r\n]*a_f4se->RuntimeVersion\\(\\)")
    message(FATAL_ERROR
      "FO4VR loader contract regression: RUNTIME_LATEST_VR was compared with QueryInterface::RuntimeVersion().")
  endif()
endfunction()

if(DEFINED LOADER_SOURCE)
  godrays_verify_fo4vr_loader("${LOADER_SOURCE}")
endif()
