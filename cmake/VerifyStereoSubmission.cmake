function(godrays_verify_stereo_submission source_path patch_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "Stereo submission source is missing: ${source_path}")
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

  file(READ "${source_path}" submission_source)
  file(READ "${patch_path}" patch_source)
  file(READ "${patch_header}" patch_header_source)
  set(combined_source
    "${submission_source}\n${patch_source}\n${patch_header_source}")

  foreach(required_text IN ITEMS
      "submitStereoTextureRva = 0x1BABE90"
      "fullSubmitCallsiteRva = 0x1D8DB22"
      "specialSubmitCallsiteRva = 0x1D8DC25"
      "fullSubmitBoundary"
      "specialSubmitBoundary"
      "submitStereoTexturePrologue"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "runtime::callTargets(fullCallsite, submitTarget)"
      "runtime::callTargets(specialCallsite, submitTarget)"
      "trampoline.write_call<5>"
      "fullOriginal != submitTarget"
      "specialOriginal != submitTarget"
      "fullPatch.markPotentiallyInstalled()"
      "specialPatch.markPotentiallyInstalled()"
      "enum class SubmittedTargetCaptureState"
      "submittedTargetCaptureState.compare_exchange_strong("
      "texture->GetDesc(&description)"
      "SubmittedTargetCaptureState::captured"
      "captureSubmittedTargetIdentity(texture)"
      "noteSubmittedDepthTarget(texture)"
      "renderStereoDiagnostic(texture)"
      "advanceDepthResourceFrame()"
      "captureInstalledBytes()"
      "rollback()"
      "ownsCode()"
      "ReadProcessMemory"
      "replaceOwnedBytes"
      "FlushInstructionCache"
      "VirtualProtect")
    string(FIND "${combined_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo submission contract regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

  string(FIND "${submission_source}"
    "void hookSubmitStereoTexture(" hook_start)
  string(FIND "${submission_source}"
    "bool installStereoSubmissionHooks()" hook_end)
  if(hook_start EQUAL -1 OR hook_end EQUAL -1 OR
      NOT hook_start LESS hook_end)
    message(FATAL_ERROR
      "Stereo submission contract regression: submit wrapper boundary cannot be isolated")
  endif()
  math(EXPR hook_length "${hook_end} - ${hook_start}")
  string(SUBSTRING "${submission_source}" ${hook_start} ${hook_length}
    hook_source)
  string(FIND "${hook_source}"
    "captureSubmittedTargetIdentity(texture)" capture_at)
  string(FIND "${hook_source}"
    "renderStereoDiagnostic(texture)" diagnostic_at)
  string(FIND "${hook_source}"
    "originalSubmit(texture)" submit_at)
  if(capture_at EQUAL -1 OR diagnostic_at EQUAL -1 OR submit_at EQUAL -1 OR
      NOT capture_at LESS diagnostic_at OR
      NOT diagnostic_at LESS submit_at)
    message(FATAL_ERROR
      "Stereo submission contract regression: submitted-target identity must be captured before diagnostics and the original submit")
  endif()

  foreach(forbidden_text IN ITEMS
      "REL::ID("
      "REL::Offset("
      "REL::Relocation")
    string(FIND "${submission_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo submission contract regression: forbidden address dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED STEREO_SUBMISSION_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE)
  godrays_verify_stereo_submission(
    "${STEREO_SUBMISSION_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}")
endif()
