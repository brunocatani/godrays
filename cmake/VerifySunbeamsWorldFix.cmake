function(godrays_verify_sunbeams_world_fix
    fix_path header_path model_path camera_path patch_path loader_path)
  foreach(required_path IN ITEMS
      "${fix_path}"
      "${header_path}"
      "${model_path}"
      "${camera_path}"
      "${patch_path}"
      "${loader_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Retained Sunbeams world-projection contract input is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${fix_path}" fix_source)
  file(READ "${header_path}" header_source)
  file(READ "${model_path}" model_source)
  file(READ "${camera_path}" camera_source)
  file(READ "${patch_path}" patch_source)
  file(READ "${loader_path}" loader_source)

  foreach(required_fix_text IN ITEMS
      "sunbeamsWriterTailBranchRva = 0x00D04A57"
      "sunbeamsWriterRva = 0x00D84FA0"
      "skyRootPointerRva = 0x05B042C0"
      "imageSpaceManagerPointerRva = 0x068789E8"
      "sunbeamsIntensityRva = 0x0689AC90"
      "sunbeamsAvailabilityRva = 0x0689AC94"
      "sunbeamsPositionRva = 0x0689AC98"
      "sunbeamsGlareColorRva = 0x0689ACA0"
      "sustainedRearReportFrameCount = 60"
      "std::array<std::uint8_t, 20> sunbeamsWriterIdentity"
      "0x48, 0x83, 0xEC, 0x48"
      "sourceNode + 0xA0"
      "runtime::readProcessBytes(writerTailBranch, originalBranch)"
      "runtime::readProcessBytes(writerTarget, observedWriter)"
      "observedWriter == sunbeamsWriterIdentity"
      "runtime::branchTargets(writerTailBranch, writerTarget)"
      "observedBranchTarget = runtime::relativeCallTarget("
      "observedBranchTarget == writerTarget"
      "no unknown hook was chained or overwritten"
      "runtime::ExecutableBranchPatch branchPatch"
      "branchPatch.configure(writerTailBranch, originalBranch)"
      "trampoline.write_branch<5>("
      "branchPatch.captureInstalledBytes()"
      "branchPatch.rollback()"
      "SunbeamsProjectionInput input{"
      ".worldPosition = worldPosition"
      "input.rearLineReferenceValid = loadRearLineReference("
      "captureSunbeamsProjectionEyes(input.eyes)"
      "sunbeams_projection_model::project(input)"
      "rearLineReferenceBits.store("
      "packLineDirection(projection.stableLineDirection)"
      "latestSnapshot.sourceWorldDirection ="
      "projection.sourceWorldDirection"
      "latestSnapshot.stableLineDirection ="
      "projection.stableLineDirection"
      "latestSnapshot.directionalSampling ="
      "projection.directionalSampling"
      "latestSnapshot.eyeProjectiveW ="
      "projection.eyeProjectiveW"
      "position[0] = projection.publishedSunParams[0]"
      "position[1] = projection.publishedSunParams[1]"
      "sustainedRearReportQueued.compare_exchange_strong("
      "QueueUserWorkItem("
      "reportSustainedRearProjection"
      "InterlockedExchange8("
      "std::try_to_lock"
      "ownsSunbeamsWorldFixHook()")
    string(FIND "${fix_source}\n${header_source}"
      "${required_fix_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams world-projection hook regression: '${required_fix_text}' is absent")
    endif()
  endforeach()

  foreach(required_model_text IN ITEMS
      "minimumProjectionDenominator = 1.0e-4f"
      "maximumProjectionOffset = 8.0f"
      "directionalSamplingThreshold = 14.0f"
      "directionalSamplingTag = 16.0f"
      "maximumProjectionOffset + 0.5f <"
      "directionalSamplingThreshold <"
      "directionalSamplingTag - 1.0f"
      "minimumWorldDirectionMagnitude = 1.0e-5f"
      "minimumLineDirectionMagnitude = 1.0e-5f"
      "homogeneousDirectionW = 0.0f"
      "result.stereoCenterOrigin[component] ="
      "input.eyes[0].origin[component] +"
      "input.eyes[1].origin[component]) *"
      "result.sourceWorldDirection[component] ="
      "input.worldPosition[component] -"
      "const std::array<float, 4> worldDirection"
      "homogeneousDirectionW"
      "transformRowVector("
      "result.eyeProjectiveW[eyeIndex] ="
      "result.sharedProjectiveW ="
      "result.rearFacing = result.sharedProjectiveW < 0.0f"
      "input.rearLineReferenceValid &&"
      "candidateDotReference < 0.0f"
      "result.directionalSampling = true"
      "directionalSamplingTag + candidateDirection[0]"
      "result.publishedSunParams = {"
      "std::fabs(clipPosition[3])"
      "maximumComponent > maximumProjectionOffset"
      "result.publishedSunParams[0] +=")
    string(FIND "${model_source}" "${required_model_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams directional projection regression: '${required_model_text}' is absent from ${model_path}")
    endif()
  endforeach()

  foreach(required_camera_text IN ITEMS
      "captureSunbeamsProjectionEyes("
      "result.recordMatrix50[eye]"
      "result.recordMatrix90[eye]"
      "output[eye].view.data()"
      "output[eye].projection.data()")
    string(FIND "${camera_source}" "${required_camera_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams stereo camera regression: '${required_camera_text}' is absent from ${camera_path}")
    endif()
  endforeach()

  foreach(required_patch_text IN ITEMS
      "relativeCallTarget("
      "branchTargets("
      "ExecutableRelativePatch::captureInstalledBytes()"
      "originalOpcode == 0xE8 || originalOpcode == 0xE9"
      "matchesProcessBytes(address, owned)"
      "FlushInstructionCache("
      "VirtualProtect(")
    string(FIND "${patch_source}" "${required_patch_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams callsite ownership regression: '${required_patch_text}' is absent from ${patch_path}")
    endif()
  endforeach()

  foreach(required_loader_text IN ITEMS
      "F4SE::AllocTrampoline(256)"
      "installSunbeamsWorldFix()"
      "setSunbeamsStereoFixEnabled(\n            sunbeamsWorldInstalled)"
      "installStereoSubmissionHooks()"
      "ownsSunbeamsWorldFixHook()")
    string(FIND "${loader_source}" "${required_loader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams world-projection loader regression: '${required_loader_text}' is absent from ${loader_path}")
    endif()
  endforeach()
  string(FIND "${loader_source}"
    "F4SE::AllocTrampoline(256)" trampoline_at)
  string(FIND "${loader_source}"
    "installSunbeamsWorldFix()" world_fix_at)
  string(FIND "${loader_source}"
    "installStereoSubmissionHooks()" submission_at)
  string(FIND "${loader_source}"
    "if (!sunbeamsWorldInstalled)" world_fix_failure_at)
  if(trampoline_at EQUAL -1 OR world_fix_at EQUAL -1 OR
      submission_at EQUAL -1 OR world_fix_failure_at EQUAL -1 OR
      world_fix_at LESS trampoline_at OR
      submission_at LESS world_fix_at)
    message(FATAL_ERROR
      "Retained Sunbeams world-projection hook must be installed after trampoline allocation and before downstream renderer callsites")
  endif()
  math(EXPR world_fix_failure_length
    "${submission_at} - ${world_fix_failure_at}")
  string(SUBSTRING "${loader_source}" "${world_fix_failure_at}"
    "${world_fix_failure_length}" world_fix_failure_source)
  if(world_fix_failure_source MATCHES "return[ \t\r\n]")
    message(FATAL_ERROR
      "Retained Sunbeams identity rejection must not abort the independent renderer pipeline")
  endif()

  foreach(forbidden_fix_text IN ITEMS
      "MH_CreateHook"
      "MH_EnableHook"
      "REL::ID("
      "REL::Offset("
      "REL::Relocation"
      "captureNativeCameraDepth"
      "cameraProjectionOwnerPointerRva"
      "worldToScreenDepthThresholdRva"
      "SunbeamsProjectionPhase"
      "lastStableDirection"
      "rearDirectionLocked")
    string(FIND "${fix_source}" "${forbidden_fix_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams world-projection regression: forbidden implementation '${forbidden_fix_text}' appears in ${fix_path}")
    endif()
  endforeach()

  foreach(forbidden_model_text IN ITEMS
      "behindCameraFallback"
      "sourceBehindCamera"
      "minimumBehindOffset"
      "cameraRelativePosition"
      "input.worldPosition[0] - eye.origin[0]"
      "std::copysign(")
    string(FIND "${model_source}" "${forbidden_model_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams directional projection regression: forbidden implementation '${forbidden_model_text}' appears in ${model_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED SUNBEAMS_WORLD_FIX_SOURCE AND
    DEFINED SUNBEAMS_WORLD_FIX_HEADER AND
    DEFINED SUNBEAMS_PROJECTION_MODEL_HEADER AND
    DEFINED STEREO_CAMERA_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE AND
    DEFINED LOADER_SOURCE)
  godrays_verify_sunbeams_world_fix(
    "${SUNBEAMS_WORLD_FIX_SOURCE}"
    "${SUNBEAMS_WORLD_FIX_HEADER}"
    "${SUNBEAMS_PROJECTION_MODEL_HEADER}"
    "${STEREO_CAMERA_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}"
    "${LOADER_SOURCE}")
endif()
