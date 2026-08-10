function(godrays_verify_stereo_submission source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "Stereo submission source is missing: ${source_path}")
  endif()

  file(READ "${source_path}" submission_source)

  foreach(required_text IN ITEMS
      "submitStereoTextureRva = 0x1BABE90"
      "fullSubmitCallsiteRva = 0x1D8DB22"
      "specialSubmitCallsiteRva = 0x1D8DC25"
      "fullSubmitBoundary"
      "specialSubmitBoundary"
      "submitStereoTexturePrologue"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "ReadProcessMemory"
      "callTargets(fullCallsite, submitTarget)"
      "callTargets(specialCallsite, submitTarget)"
      "trampoline.write_call<5>"
      "fullOriginal != submitTarget"
      "specialOriginal != submitTarget"
      "replaceOwnedBytes"
      "FlushInstructionCache"
      "fullPatchEscaped"
      "specialPatchEscaped"
      "ownsCallUnlocked")
    string(FIND "${submission_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo submission contract regression: '${required_text}' is absent from ${source_path}")
    endif()
  endforeach()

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

if(DEFINED STEREO_SUBMISSION_SOURCE)
  godrays_verify_stereo_submission("${STEREO_SUBMISSION_SOURCE}")
endif()
