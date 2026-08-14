function(godrays_verify_stereo_camera source_path patch_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "Stereo camera source is missing: ${source_path}")
  endif()
  if(NOT EXISTS "${patch_path}")
    message(FATAL_ERROR "Executable byte-reader source is missing: ${patch_path}")
  endif()
  get_filename_component(patch_directory "${patch_path}" DIRECTORY)
  get_filename_component(patch_name "${patch_path}" NAME_WE)
  set(patch_header "${patch_directory}/${patch_name}.h")
  if(NOT EXISTS "${patch_header}")
    message(FATAL_ERROR "Executable byte-reader header is missing: ${patch_header}")
  endif()

  file(READ "${source_path}" camera_source)
  file(READ "${patch_path}" patch_source)
  file(READ "${patch_header}" patch_header_source)
  set(combined_source
    "${camera_source}\n${patch_source}\n${patch_header_source}")

  foreach(required_text IN ITEMS
      "runtimeRootPointerRva = 0x6235AC8"
      "uploadIdentityRva = 0x1D939AF"
      "firstOriginOffset = 0x2590"
      "recordsPointerOffset = 0x25D0"
      "recordStride = 0x210"
      "matrix50Offset = 0x50"
      "matrix90Offset = 0x90"
      "matrixD0Offset = 0xD0"
      "secondMatrixD0Offset == 0x2E0"
      "uploadIdentity"
      "primaryInverseIdentityRva = 0x1D93C65"
      "primaryInverseIdentity"
      "0x4D, 0x8D, 0x45, 0x50"
      "matrix90ReadIdentityRva = 0x1D93A7C"
      "matrix90ReadIdentity"
      "matrixD0ReadIdentityRva = 0x1D93B75"
      "std::array<std::uint8_t, 17> matrixD0ReadIdentity"
      "matrixD0ReadIdentity"
      "REL::Module::IsVR()"
      "REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72"
      "runtime::matchesProcessBytes("
      "moduleBase + uploadIdentityRva"
      "moduleBase + primaryInverseIdentityRva"
      "moduleBase + matrix90ReadIdentityRva"
      "moduleBase + matrixD0ReadIdentityRva"
      "rootPointerAddress = moduleBase + runtimeRootPointerRva"
      "ReadProcessMemory"
      "plausiblePointer"
      "DirectX::XMMatrixDeterminant"
      "DirectX::XMMatrixInverse"
      "DirectX::XMMatrixMultiply"
      "result.recordMatrix50[eye]"
      "result.recordMatrix90[eye]"
      "result.recordMatrixD0[eye]"
      "result.matrix50Times90Error[eye]"
      "result.matrix90Times50Error[eye]"
      "result.inversePrimary"
      "result.primaryDeterminant"
      "captureStereoCameraSnapshot()"
      "captureSunbeamsProjectionEyes("
      "output[eye].origin"
      "output[eye].view.data()"
      "output[eye].projection.data()")
    string(FIND "${combined_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo camera contract regression: '${required_text}' is absent from the guarded camera sources")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "RE::BSGraphics"
      "REL::ID("
      "REL::Offset("
      "REL::Relocation")
    string(FIND "${camera_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Stereo camera contract regression: forbidden dependency '${forbidden_text}' appears in ${source_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED STEREO_CAMERA_SOURCE AND
    DEFINED EXECUTABLE_CALL_PATCH_SOURCE)
  godrays_verify_stereo_camera(
    "${STEREO_CAMERA_SOURCE}"
    "${EXECUTABLE_CALL_PATCH_SOURCE}")
endif()
