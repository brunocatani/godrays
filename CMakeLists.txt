cmake_minimum_required(VERSION 3.25)

set(NAME "FO4VRGodrays")
set(VERSION 0.19.0)
set(ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(SOURCE_DIR "${ROOT_DIR}/src")
get_filename_component(WORKSPACE_ROOT "${ROOT_DIR}/../.." ABSOLUTE)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR "In-source builds are not allowed")
endif()

if(NOT DEFINED VCPKG_ROOT AND DEFINED ENV{VCPKG_ROOT})
  set(VCPKG_ROOT "$ENV{VCPKG_ROOT}")
endif()
if(DEFINED VCPKG_ROOT)
  set(CMAKE_TOOLCHAIN_FILE
    "${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
    CACHE STRING "")
  set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
  set(CMAKE_MSVC_RUNTIME_LIBRARY
    "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    CACHE STRING "")
else()
  message(FATAL_ERROR "VCPKG_ROOT is not set")
endif()

if(DEFINED COMMON_LIB_F4VR_PATH AND
    NOT COMMON_LIB_F4VR_PATH STREQUAL "")
  set(COMMON_LIB_F4VR_PATH_SELECTED
    "${COMMON_LIB_F4VR_PATH}"
    CACHE PATH "" FORCE)
else()
  set(COMMON_LIB_F4VR_PATH_SELECTED
    "${WORKSPACE_ROOT}/libraries_and_tools/CommonLibF4VR"
    CACHE PATH "" FORCE)
endif()
if(NOT EXISTS
    "${COMMON_LIB_F4VR_PATH_SELECTED}/CommonLibF4/include/REL/Relocation.h")
  message(FATAL_ERROR
    "CommonLibF4VR path not found in '${COMMON_LIB_F4VR_PATH_SELECTED}'")
endif()

project(${NAME} VERSION ${VERSION} LANGUAGES CXX RC)

configure_file(
  "${ROOT_DIR}/cmake/Version.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/include/Version.h"
  @ONLY)
configure_file(
  "${ROOT_DIR}/cmake/version.rc.in"
  "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
  @ONLY)

set(LOADER_SOURCE "${SOURCE_DIR}/PluginMain.cpp")
set(GODRAYS_POLICY_SOURCE "${SOURCE_DIR}/config/GodraysPolicy.cpp")
set(GODRAYS_POLICY_HEADER "${SOURCE_DIR}/config/GodraysPolicy.h")
set(SUNBEAMS_GATE_SOURCE
  "${SOURCE_DIR}/runtime/SunbeamsAvailabilityGate.cpp")
set(SUNBEAMS_GATE_HEADER
  "${SOURCE_DIR}/runtime/SunbeamsAvailabilityGate.h")
set(NATIVE_FOG_OWNERSHIP_SOURCE
  "${SOURCE_DIR}/runtime/NativeFogOwnership.cpp")
set(NATIVE_FOG_OWNERSHIP_HEADER
  "${SOURCE_DIR}/runtime/NativeFogOwnership.h")
set(D3D11_BOOTSTRAP_SOURCE "${SOURCE_DIR}/render/D3D11Bootstrap.cpp")
set(D3D11_STATE_GUARD_SOURCE "${SOURCE_DIR}/render/D3D11StateGuard.cpp")
set(D3D11_STATE_GUARD_HEADER "${SOURCE_DIR}/render/D3D11StateGuard.h")
set(DEPTH_RESOURCE_DIAGNOSTIC_SOURCE "${SOURCE_DIR}/render/DepthResourceDiagnostic.cpp")
set(GODRAYS_DATA_DIAGNOSTIC_SOURCE "${SOURCE_DIR}/render/GodraysDataDiagnostic.cpp")
set(GFSDK_CONTEXT_PROBE_SOURCE "${SOURCE_DIR}/render/GfsdkContextProbe.cpp")
set(GFSDK_API_SOURCE "${SOURCE_DIR}/render/GfsdkApi.cpp")
set(GFSDK_API_HEADER "${SOURCE_DIR}/render/GfsdkApi.h")
set(GFSDK_DESCRIPTORS_SOURCE "${SOURCE_DIR}/render/GfsdkDescriptors.cpp")
set(GFSDK_DESCRIPTORS_HEADER "${SOURCE_DIR}/render/GfsdkDescriptors.h")
set(GFSDK_RESOURCE_PROBE_SOURCE "${SOURCE_DIR}/render/GfsdkResourceProbe.cpp")
set(GFSDK_RESOURCE_PROBE_HEADER "${SOURCE_DIR}/render/GfsdkResourceProbe.h")
set(GFSDK_LATE_COMPOSITE_SOURCE
  "${SOURCE_DIR}/render/GfsdkLateComposite.cpp")
set(GFSDK_LATE_COMPOSITE_HEADER
  "${SOURCE_DIR}/render/GfsdkLateComposite.h")
set(GFSDK_LATE_COMPOSITE_SHADER_SOURCE
  "${SOURCE_DIR}/render/GfsdkLateCompositeShaders.h")
set(DFCOMPOSITE_SCENE_PROBE_SOURCE
  "${SOURCE_DIR}/render/DFCompositeSceneProbe.cpp")
set(DFCOMPOSITE_SCENE_PROBE_HEADER
  "${SOURCE_DIR}/render/DFCompositeSceneProbe.h")
set(DFCOMPOSITE_SCENE_MODEL_HEADER
  "${SOURCE_DIR}/render/DFCompositeSceneModel.h")
set(HDR_PACKED_PIXEL_MODEL_HEADER
  "${SOURCE_DIR}/render/HdrPackedPixelModel.h")
set(SHADOW_RESOURCE_DIAGNOSTIC_SOURCE "${SOURCE_DIR}/render/ShadowResourceDiagnostic.cpp")
set(SUNBEAMS_STEREO_FIX_SOURCE "${SOURCE_DIR}/render/SunbeamsStereoFix.cpp")
set(SUNBEAMS_STEREO_FIX_HEADER "${SOURCE_DIR}/render/SunbeamsStereoFix.h")
set(SUNBEAMS_STEREO_SHADER_SOURCE "${SOURCE_DIR}/render/SunbeamsStereoShaders.h")
set(SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE
  "${SOURCE_DIR}/render/SunbeamsDrawDiagnostic.cpp")
set(SUNBEAMS_DRAW_DIAGNOSTIC_HEADER
  "${SOURCE_DIR}/render/SunbeamsDrawDiagnostic.h")
set(SUNBEAMS_WORLD_FIX_SOURCE "${SOURCE_DIR}/render/SunbeamsWorldFix.cpp")
set(SUNBEAMS_WORLD_FIX_HEADER "${SOURCE_DIR}/render/SunbeamsWorldFix.h")
set(SUNBEAMS_PROJECTION_MODEL_HEADER
  "${SOURCE_DIR}/render/SunbeamsProjectionModel.h")
set(SUNBEAMS_WORLD_VOLUME_SOURCE
  "${SOURCE_DIR}/render/SunbeamsWorldVolume.cpp")
set(SUNBEAMS_WORLD_VOLUME_HEADER
  "${SOURCE_DIR}/render/SunbeamsWorldVolume.h")
set(SUNBEAMS_OWNED_RENDERER_SOURCE
  "${SOURCE_DIR}/render/SunbeamsOwnedRenderer.cpp")
set(SUNBEAMS_OWNED_RENDERER_HEADER
  "${SOURCE_DIR}/render/SunbeamsOwnedRenderer.h")
set(SUNBEAMS_OWNED_SHADER_SOURCE
  "${SOURCE_DIR}/render/SunbeamsOwnedShaders.h")
set(SUNBEAMS_FROXEL_VOLUME_SOURCE
  "${SOURCE_DIR}/render/SunbeamsFroxelVolume.cpp")
set(SUNBEAMS_FROXEL_VOLUME_HEADER
  "${SOURCE_DIR}/render/SunbeamsFroxelVolume.h")
set(SUNBEAMS_FROXEL_SHADER_SOURCE
  "${SOURCE_DIR}/render/SunbeamsFroxelShaders.h")
set(DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER
  "${SOURCE_DIR}/render/DirectionalShadowProjectionModel.h")
set(DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE "${SOURCE_DIR}/render/DFLightShadowDiagnostic.cpp")
set(STEREO_CAMERA_SOURCE "${SOURCE_DIR}/render/StereoCamera.cpp")
set(STEREO_DIAGNOSTIC_SOURCE "${SOURCE_DIR}/render/StereoDiagnosticCompositor.cpp")
set(STEREO_DIAGNOSTIC_SHADER_SOURCE "${SOURCE_DIR}/render/StereoDiagnosticShaders.h")
set(STEREO_SUBMISSION_SOURCE "${SOURCE_DIR}/render/StereoSubmission.cpp")
set(EXECUTABLE_CALL_PATCH_SOURCE "${SOURCE_DIR}/runtime/ExecutableCallPatch.cpp")
include("${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake")
include("${ROOT_DIR}/cmake/VerifySunbeamsAvailabilityGate.cmake")
include("${ROOT_DIR}/cmake/VerifyNativeFogOwnership.cmake")
include("${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake")
include("${ROOT_DIR}/cmake/VerifyDepthResourceDiagnostic.cmake")
include("${ROOT_DIR}/cmake/VerifyGodraysDataDiagnostic.cmake")
include("${ROOT_DIR}/cmake/VerifyGfsdkContextProbe.cmake")
include("${ROOT_DIR}/cmake/VerifyGfsdkApi.cmake")
include("${ROOT_DIR}/cmake/VerifyGfsdkDescriptors.cmake")
include("${ROOT_DIR}/cmake/VerifyGfsdkResourceProbe.cmake")
include("${ROOT_DIR}/cmake/VerifyGfsdkLateComposite.cmake")
include("${ROOT_DIR}/cmake/VerifyShadowResourceDiagnostic.cmake")
include("${ROOT_DIR}/cmake/VerifySunbeamsStereoFix.cmake")
include("${ROOT_DIR}/cmake/VerifySunbeamsDrawDiagnostic.cmake")
include("${ROOT_DIR}/cmake/VerifySunbeamsWorldFix.cmake")
include("${ROOT_DIR}/cmake/VerifySunbeamsWorldVolume.cmake")
include("${ROOT_DIR}/cmake/VerifySunbeamsOwnedRenderer.cmake")
include("${ROOT_DIR}/cmake/VerifySunbeamsFroxelVolume.cmake")
include("${ROOT_DIR}/cmake/VerifyDFLightShadowDiagnostic.cmake")
include("${ROOT_DIR}/cmake/VerifyStereoCamera.cmake")
include("${ROOT_DIR}/cmake/VerifyStereoDiagnostic.cmake")
include("${ROOT_DIR}/cmake/VerifyStereoSubmission.cmake")
godrays_verify_fo4vr_loader("${LOADER_SOURCE}")
godrays_verify_sunbeams_availability_gate(
  "${SUNBEAMS_GATE_SOURCE}"
  "${SUNBEAMS_GATE_HEADER}"
  "${GODRAYS_POLICY_SOURCE}"
  "${GODRAYS_POLICY_HEADER}"
  "${LOADER_SOURCE}")
godrays_verify_native_fog_ownership(
  "${NATIVE_FOG_OWNERSHIP_SOURCE}"
  "${NATIVE_FOG_OWNERSHIP_HEADER}"
  "${LOADER_SOURCE}"
  "${SUNBEAMS_OWNED_RENDERER_SOURCE}")
godrays_verify_d3d11_bootstrap("${D3D11_BOOTSTRAP_SOURCE}")
godrays_verify_depth_resource_diagnostic(
  "${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}")
godrays_verify_godrays_data_diagnostic(
  "${GODRAYS_DATA_DIAGNOSTIC_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}")
godrays_verify_gfsdk_context_probe("${GFSDK_CONTEXT_PROBE_SOURCE}")
godrays_verify_gfsdk_api("${GFSDK_API_SOURCE}" "${GFSDK_API_HEADER}")
godrays_verify_gfsdk_descriptors(
  "${GFSDK_DESCRIPTORS_SOURCE}"
  "${GFSDK_DESCRIPTORS_HEADER}")
godrays_verify_gfsdk_resource_probe(
  "${GFSDK_RESOURCE_PROBE_SOURCE}"
  "${GFSDK_RESOURCE_PROBE_HEADER}"
  "${STEREO_DIAGNOSTIC_SOURCE}"
  "${LOADER_SOURCE}"
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
  "${DFCOMPOSITE_SCENE_PROBE_SOURCE}"
  "${DFCOMPOSITE_SCENE_PROBE_HEADER}"
  "${DFCOMPOSITE_SCENE_MODEL_HEADER}"
  "${HDR_PACKED_PIXEL_MODEL_HEADER}")
godrays_verify_gfsdk_late_composite(
  "${GFSDK_LATE_COMPOSITE_SOURCE}"
  "${GFSDK_LATE_COMPOSITE_HEADER}"
  "${GFSDK_LATE_COMPOSITE_SHADER_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}"
  "${LOADER_SOURCE}"
  "${D3D11_STATE_GUARD_HEADER}")
godrays_verify_shadow_resource_diagnostic(
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}")
godrays_verify_sunbeams_stereo_fix(
  "${SUNBEAMS_STEREO_FIX_SOURCE}"
  "${SUNBEAMS_STEREO_FIX_HEADER}"
  "${SUNBEAMS_STEREO_SHADER_SOURCE}"
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${LOADER_SOURCE}")
godrays_verify_sunbeams_draw_diagnostic(
  "${SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE}"
  "${SUNBEAMS_DRAW_DIAGNOSTIC_HEADER}"
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${SUNBEAMS_STEREO_FIX_SOURCE}"
  "${SUNBEAMS_STEREO_FIX_HEADER}"
  "${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${SOURCE_DIR}/render/DepthResourceDiagnostic.h"
  "${STEREO_CAMERA_SOURCE}")
godrays_verify_sunbeams_world_fix(
  "${SUNBEAMS_WORLD_FIX_SOURCE}"
  "${SUNBEAMS_WORLD_FIX_HEADER}"
  "${SUNBEAMS_PROJECTION_MODEL_HEADER}"
  "${STEREO_CAMERA_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}"
  "${LOADER_SOURCE}")
godrays_verify_sunbeams_world_volume(
  "${SUNBEAMS_WORLD_VOLUME_SOURCE}"
  "${SUNBEAMS_WORLD_VOLUME_HEADER}"
  "${DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER}"
  "${SUNBEAMS_STEREO_SHADER_SOURCE}"
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${SOURCE_DIR}/render/ShadowResourceDiagnostic.h"
  "${SUNBEAMS_WORLD_FIX_SOURCE}"
  "${SUNBEAMS_WORLD_FIX_HEADER}")
godrays_verify_sunbeams_owned_renderer(
  "${SUNBEAMS_OWNED_RENDERER_SOURCE}"
  "${SUNBEAMS_OWNED_RENDERER_HEADER}"
  "${SUNBEAMS_OWNED_SHADER_SOURCE}"
  "${SUNBEAMS_STEREO_SHADER_SOURCE}"
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${LOADER_SOURCE}")
godrays_verify_sunbeams_froxel_volume(
  "${SUNBEAMS_FROXEL_VOLUME_SOURCE}"
  "${SUNBEAMS_FROXEL_VOLUME_HEADER}"
  "${SUNBEAMS_FROXEL_SHADER_SOURCE}"
  "${SUNBEAMS_OWNED_RENDERER_SOURCE}"
  "${D3D11_STATE_GUARD_SOURCE}"
  "${D3D11_STATE_GUARD_HEADER}")
godrays_verify_dflight_shadow_diagnostic(
  "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}")
godrays_verify_stereo_camera(
  "${STEREO_CAMERA_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}")
godrays_verify_stereo_diagnostic(
  "${D3D11_STATE_GUARD_SOURCE}"
  "${STEREO_DIAGNOSTIC_SOURCE}"
  "${STEREO_DIAGNOSTIC_SHADER_SOURCE}")
godrays_verify_stereo_submission(
  "${STEREO_SUBMISSION_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${LOADER_SOURCE}"
  "${GODRAYS_POLICY_SOURCE}"
  "${GODRAYS_POLICY_HEADER}"
  "${SUNBEAMS_GATE_SOURCE}"
  "${SUNBEAMS_GATE_HEADER}"
  "${NATIVE_FOG_OWNERSHIP_SOURCE}"
  "${NATIVE_FOG_OWNERSHIP_HEADER}"
  "${D3D11_BOOTSTRAP_SOURCE}"
  "${D3D11_STATE_GUARD_SOURCE}"
  "${D3D11_STATE_GUARD_HEADER}"
  "${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${GODRAYS_DATA_DIAGNOSTIC_SOURCE}"
  "${GFSDK_CONTEXT_PROBE_SOURCE}"
  "${GFSDK_API_SOURCE}"
  "${GFSDK_API_HEADER}"
  "${GFSDK_DESCRIPTORS_SOURCE}"
  "${GFSDK_DESCRIPTORS_HEADER}"
  "${GFSDK_RESOURCE_PROBE_SOURCE}"
  "${GFSDK_RESOURCE_PROBE_HEADER}"
  "${GFSDK_LATE_COMPOSITE_SOURCE}"
  "${GFSDK_LATE_COMPOSITE_HEADER}"
  "${GFSDK_LATE_COMPOSITE_SHADER_SOURCE}"
  "${DFCOMPOSITE_SCENE_PROBE_SOURCE}"
  "${DFCOMPOSITE_SCENE_PROBE_HEADER}"
  "${DFCOMPOSITE_SCENE_MODEL_HEADER}"
  "${HDR_PACKED_PIXEL_MODEL_HEADER}"
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${SUNBEAMS_STEREO_FIX_SOURCE}"
  "${SUNBEAMS_STEREO_FIX_HEADER}"
  "${SUNBEAMS_STEREO_SHADER_SOURCE}"
  "${SUNBEAMS_WORLD_FIX_SOURCE}"
  "${SUNBEAMS_WORLD_FIX_HEADER}"
  "${SUNBEAMS_PROJECTION_MODEL_HEADER}"
  "${SUNBEAMS_WORLD_VOLUME_SOURCE}"
  "${SUNBEAMS_WORLD_VOLUME_HEADER}"
  "${SUNBEAMS_OWNED_RENDERER_SOURCE}"
  "${SUNBEAMS_OWNED_RENDERER_HEADER}"
  "${SUNBEAMS_OWNED_SHADER_SOURCE}"
  "${SUNBEAMS_FROXEL_VOLUME_SOURCE}"
  "${SUNBEAMS_FROXEL_VOLUME_HEADER}"
  "${SUNBEAMS_FROXEL_SHADER_SOURCE}"
  "${DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER}"
  "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
  "${STEREO_CAMERA_SOURCE}"
  "${STEREO_DIAGNOSTIC_SOURCE}"
  "${STEREO_DIAGNOSTIC_SHADER_SOURCE}"
  "${STEREO_SUBMISSION_SOURCE}"
  "${EXECUTABLE_CALL_PATCH_SOURCE}"
  "${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake"
  "${ROOT_DIR}/cmake/VerifySunbeamsAvailabilityGate.cmake"
  "${ROOT_DIR}/cmake/VerifyNativeFogOwnership.cmake"
  "${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake"
  "${ROOT_DIR}/cmake/VerifyDepthResourceDiagnostic.cmake"
  "${ROOT_DIR}/cmake/VerifyGodraysDataDiagnostic.cmake"
  "${ROOT_DIR}/cmake/VerifyGfsdkContextProbe.cmake"
  "${ROOT_DIR}/cmake/VerifyGfsdkApi.cmake"
  "${ROOT_DIR}/cmake/VerifyGfsdkDescriptors.cmake"
  "${ROOT_DIR}/cmake/VerifyGfsdkResourceProbe.cmake"
  "${ROOT_DIR}/cmake/VerifyGfsdkLateComposite.cmake"
  "${ROOT_DIR}/cmake/VerifyShadowResourceDiagnostic.cmake"
  "${ROOT_DIR}/cmake/VerifySunbeamsStereoFix.cmake"
  "${ROOT_DIR}/cmake/VerifySunbeamsWorldFix.cmake"
  "${ROOT_DIR}/cmake/VerifySunbeamsWorldVolume.cmake"
  "${ROOT_DIR}/cmake/VerifySunbeamsOwnedRenderer.cmake"
  "${ROOT_DIR}/cmake/VerifySunbeamsFroxelVolume.cmake"
  "${ROOT_DIR}/cmake/VerifyDFLightShadowDiagnostic.cmake"
  "${ROOT_DIR}/cmake/VerifyStereoCamera.cmake"
  "${ROOT_DIR}/cmake/VerifyStereoDiagnostic.cmake"
  "${ROOT_DIR}/cmake/VerifyStereoSubmission.cmake")

add_custom_target(VerifyFo4VrLoader ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake"
  COMMENT "Verifying FO4VR F4SE loader compatibility contract"
  VERBATIM)
add_custom_target(VerifySunbeamsAvailabilityGate ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSUNBEAMS_GATE_SOURCE=${SUNBEAMS_GATE_SOURCE}"
    "-DSUNBEAMS_GATE_HEADER=${SUNBEAMS_GATE_HEADER}"
    "-DSUNBEAMS_POLICY_SOURCE=${GODRAYS_POLICY_SOURCE}"
    "-DSUNBEAMS_POLICY_HEADER=${GODRAYS_POLICY_HEADER}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySunbeamsAvailabilityGate.cmake"
  COMMENT "Verifying exact FO4VR sunbeams availability contract"
  VERBATIM)
add_custom_target(VerifyNativeFogOwnership ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DNATIVE_FOG_OWNERSHIP_SOURCE=${NATIVE_FOG_OWNERSHIP_SOURCE}"
    "-DNATIVE_FOG_OWNERSHIP_HEADER=${NATIVE_FOG_OWNERSHIP_HEADER}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    "-DSUNBEAMS_OWNED_RENDERER_SOURCE=${SUNBEAMS_OWNED_RENDERER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyNativeFogOwnership.cmake"
  COMMENT "Verifying native fog ownership contract"
  VERBATIM)
add_custom_target(VerifyD3D11Bootstrap ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_BOOTSTRAP_SOURCE=${D3D11_BOOTSTRAP_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake"
  COMMENT "Verifying exact D3D11 bootstrap ownership contract"
  VERBATIM)
add_custom_target(VerifyStereoSubmission ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_SUBMISSION_SOURCE=${STEREO_SUBMISSION_SOURCE}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyStereoSubmission.cmake"
  COMMENT "Verifying exact FO4VR stereo submission contract"
  VERBATIM)
add_custom_target(VerifyStereoDiagnostic ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${D3D11_STATE_GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${STEREO_DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${STEREO_DIAGNOSTIC_SHADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyStereoDiagnostic.cmake"
  COMMENT "Verifying stereo diagnostic state-restoration contract"
  VERBATIM)
add_custom_target(VerifyDepthResourceDiagnostic ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DDEPTH_RESOURCE_DIAGNOSTIC_SOURCE=${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyDepthResourceDiagnostic.cmake"
  COMMENT "Verifying exact FO4VR depth-resource diagnostic contract"
  VERBATIM)
add_custom_target(VerifyGodraysDataDiagnostic ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DGODRAYS_DATA_DIAGNOSTIC_SOURCE=${GODRAYS_DATA_DIAGNOSTIC_SOURCE}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyGodraysDataDiagnostic.cmake"
  COMMENT "Verifying exact FO4VR Godrays-data diagnostic contract"
  VERBATIM)
add_custom_target(VerifyGfsdkContextProbe ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_CONTEXT_PROBE_SOURCE=${GFSDK_CONTEXT_PROBE_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyGfsdkContextProbe.cmake"
  COMMENT "Verifying bounded non-rendering GFSDK context probe contract"
  VERBATIM)
add_custom_target(VerifyGfsdkApi ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_API_SOURCE=${GFSDK_API_SOURCE}"
    "-DGFSDK_API_HEADER=${GFSDK_API_HEADER}"
    -P "${ROOT_DIR}/cmake/VerifyGfsdkApi.cmake"
  COMMENT "Verifying exact GFSDK DLL and export ABI contract"
  VERBATIM)
add_custom_target(VerifyGfsdkDescriptors ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_DESCRIPTORS_SOURCE=${GFSDK_DESCRIPTORS_SOURCE}"
    "-DGFSDK_DESCRIPTORS_HEADER=${GFSDK_DESCRIPTORS_HEADER}"
    -P "${ROOT_DIR}/cmake/VerifyGfsdkDescriptors.cmake"
  COMMENT "Verifying ABI-exact non-rendering GFSDK descriptor assembly"
  VERBATIM)
add_custom_target(VerifyGfsdkResourceProbe ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_RESOURCE_PROBE_SOURCE=${GFSDK_RESOURCE_PROBE_SOURCE}"
    "-DGFSDK_RESOURCE_PROBE_HEADER=${GFSDK_RESOURCE_PROBE_HEADER}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${STEREO_DIAGNOSTIC_SOURCE}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
    "-DDFCOMPOSITE_SCENE_PROBE_SOURCE=${DFCOMPOSITE_SCENE_PROBE_SOURCE}"
    "-DDFCOMPOSITE_SCENE_PROBE_HEADER=${DFCOMPOSITE_SCENE_PROBE_HEADER}"
    "-DDFCOMPOSITE_SCENE_MODEL_HEADER=${DFCOMPOSITE_SCENE_MODEL_HEADER}"
    "-DHDR_PACKED_PIXEL_MODEL_HEADER=${HDR_PACKED_PIXEL_MODEL_HEADER}"
    -P "${ROOT_DIR}/cmake/VerifyGfsdkResourceProbe.cmake"
  COMMENT "Verifying live-scene GFSDK offscreen probe contract"
  VERBATIM)
add_custom_target(VerifyGfsdkLateComposite ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DGFSDK_LATE_COMPOSITE_SOURCE=${GFSDK_LATE_COMPOSITE_SOURCE}"
    "-DGFSDK_LATE_COMPOSITE_HEADER=${GFSDK_LATE_COMPOSITE_HEADER}"
    "-DGFSDK_LATE_COMPOSITE_SHADER_SOURCE=${GFSDK_LATE_COMPOSITE_SHADER_SOURCE}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    "-DD3D11_STATE_GUARD_HEADER=${D3D11_STATE_GUARD_HEADER}"
    -P "${ROOT_DIR}/cmake/VerifyGfsdkLateComposite.cmake"
  COMMENT "Verifying late GFSDK HDR composite contract"
  VERBATIM)
add_custom_target(VerifyStereoCamera ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSTEREO_CAMERA_SOURCE=${STEREO_CAMERA_SOURCE}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyStereoCamera.cmake"
  COMMENT "Verifying exact FO4VR stereo-camera contract"
  VERBATIM)
add_custom_target(VerifyShadowResourceDiagnostic ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyShadowResourceDiagnostic.cmake"
  COMMENT "Verifying exact FO4VR directional-shadow resource contract"
  VERBATIM)
add_custom_target(VerifySunbeamsStereoFix ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSUNBEAMS_STEREO_FIX_SOURCE=${SUNBEAMS_STEREO_FIX_SOURCE}"
    "-DSUNBEAMS_STEREO_FIX_HEADER=${SUNBEAMS_STEREO_FIX_HEADER}"
    "-DSUNBEAMS_STEREO_SHADER_SOURCE=${SUNBEAMS_STEREO_SHADER_SOURCE}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySunbeamsStereoFix.cmake"
  COMMENT "Verifying exact retained Sunbeams stereo correction contract"
  VERBATIM)
add_custom_target(VerifySunbeamsDrawDiagnostic ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSUNBEAMS_DRAW_DIAGNOSTIC_SOURCE=${SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE}"
    "-DSUNBEAMS_DRAW_DIAGNOSTIC_HEADER=${SUNBEAMS_DRAW_DIAGNOSTIC_HEADER}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DSUNBEAMS_STEREO_FIX_SOURCE=${SUNBEAMS_STEREO_FIX_SOURCE}"
    "-DSUNBEAMS_STEREO_FIX_HEADER=${SUNBEAMS_STEREO_FIX_HEADER}"
    "-DDEPTH_RESOURCE_DIAGNOSTIC_SOURCE=${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DDEPTH_RESOURCE_DIAGNOSTIC_HEADER=${SOURCE_DIR}/render/DepthResourceDiagnostic.h"
    "-DSTEREO_CAMERA_SOURCE=${STEREO_CAMERA_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySunbeamsDrawDiagnostic.cmake"
  COMMENT "Verifying exact retained Sunbeams draw-input diagnostic"
  VERBATIM)
add_custom_target(VerifySunbeamsWorldFix ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSUNBEAMS_WORLD_FIX_SOURCE=${SUNBEAMS_WORLD_FIX_SOURCE}"
    "-DSUNBEAMS_WORLD_FIX_HEADER=${SUNBEAMS_WORLD_FIX_HEADER}"
    "-DSUNBEAMS_PROJECTION_MODEL_HEADER=${SUNBEAMS_PROJECTION_MODEL_HEADER}"
    "-DSTEREO_CAMERA_SOURCE=${STEREO_CAMERA_SOURCE}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySunbeamsWorldFix.cmake"
  COMMENT "Verifying retained Sunbeams continuous world-projection contract"
  VERBATIM)
add_custom_target(VerifySunbeamsWorldVolume ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSUNBEAMS_WORLD_VOLUME_SOURCE=${SUNBEAMS_WORLD_VOLUME_SOURCE}"
    "-DSUNBEAMS_WORLD_VOLUME_HEADER=${SUNBEAMS_WORLD_VOLUME_HEADER}"
    "-DDIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER=${DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER}"
    "-DSUNBEAMS_STEREO_SHADER_SOURCE=${SUNBEAMS_STEREO_SHADER_SOURCE}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_HEADER=${SOURCE_DIR}/render/ShadowResourceDiagnostic.h"
    "-DSUNBEAMS_WORLD_FIX_SOURCE=${SUNBEAMS_WORLD_FIX_SOURCE}"
    "-DSUNBEAMS_WORLD_FIX_HEADER=${SUNBEAMS_WORLD_FIX_HEADER}"
    -P "${ROOT_DIR}/cmake/VerifySunbeamsWorldVolume.cmake"
  COMMENT "Verifying retained Sunbeams world-volume reconstruction contract"
  VERBATIM)
add_custom_target(VerifySunbeamsOwnedRenderer ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSUNBEAMS_OWNED_RENDERER_SOURCE=${SUNBEAMS_OWNED_RENDERER_SOURCE}"
    "-DSUNBEAMS_OWNED_RENDERER_HEADER=${SUNBEAMS_OWNED_RENDERER_HEADER}"
    "-DSUNBEAMS_OWNED_SHADER_SOURCE=${SUNBEAMS_OWNED_SHADER_SOURCE}"
    "-DSUNBEAMS_STEREO_SHADER_SOURCE=${SUNBEAMS_STEREO_SHADER_SOURCE}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySunbeamsOwnedRenderer.cmake"
  COMMENT "Verifying owned volumetric post pipeline contract"
  VERBATIM)
add_custom_target(VerifySunbeamsFroxelVolume ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSUNBEAMS_FROXEL_VOLUME_SOURCE=${SUNBEAMS_FROXEL_VOLUME_SOURCE}"
    "-DSUNBEAMS_FROXEL_VOLUME_HEADER=${SUNBEAMS_FROXEL_VOLUME_HEADER}"
    "-DSUNBEAMS_FROXEL_SHADER_SOURCE=${SUNBEAMS_FROXEL_SHADER_SOURCE}"
    "-DSUNBEAMS_OWNED_RENDERER_SOURCE=${SUNBEAMS_OWNED_RENDERER_SOURCE}"
    "-DD3D11_STATE_GUARD_SOURCE=${D3D11_STATE_GUARD_SOURCE}"
    "-DD3D11_STATE_GUARD_HEADER=${D3D11_STATE_GUARD_HEADER}"
    -P "${ROOT_DIR}/cmake/VerifySunbeamsFroxelVolume.cmake"
  COMMENT "Verifying full owned froxel volumetric contract"
  VERBATIM)
add_custom_target(VerifyDFLightShadowDiagnostic ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyDFLightShadowDiagnostic.cmake"
  COMMENT "Verifying exact FO4VR DFLight shadow-constant contract"
  VERBATIM)

add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_DEBUG OFF)
set(F4SE_SUPPORT_XBYAK ON CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_NG OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_F4 OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_VR ON CACHE BOOL "" FORCE)

add_subdirectory(
  "${COMMON_LIB_F4VR_PATH_SELECTED}"
  "CommonLibF4"
  EXCLUDE_FROM_ALL)

find_package(spdlog CONFIG REQUIRED)
find_package(minhook CONFIG REQUIRED)

add_library(${PROJECT_NAME} SHARED
  "${SOURCE_DIR}/PCH.h"
  "${LOADER_SOURCE}"
  "${SOURCE_DIR}/exports.def"
  "${GODRAYS_POLICY_SOURCE}"
  "${GODRAYS_POLICY_HEADER}"
  "${SUNBEAMS_GATE_SOURCE}"
  "${SUNBEAMS_GATE_HEADER}"
  "${NATIVE_FOG_OWNERSHIP_SOURCE}"
  "${NATIVE_FOG_OWNERSHIP_HEADER}"
  "${D3D11_BOOTSTRAP_SOURCE}"
  "${SOURCE_DIR}/render/D3D11Bootstrap.h"
  "${SOURCE_DIR}/render/D3D11StateGuard.cpp"
  "${SOURCE_DIR}/render/D3D11StateGuard.h"
  "${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${SOURCE_DIR}/render/DepthResourceDiagnostic.h"
  "${GODRAYS_DATA_DIAGNOSTIC_SOURCE}"
  "${SOURCE_DIR}/render/GodraysDataDiagnostic.h"
  "${GFSDK_CONTEXT_PROBE_SOURCE}"
  "${SOURCE_DIR}/render/GfsdkContextProbe.h"
  "${GFSDK_API_SOURCE}"
  "${GFSDK_API_HEADER}"
  "${GFSDK_DESCRIPTORS_SOURCE}"
  "${GFSDK_DESCRIPTORS_HEADER}"
  "${GFSDK_RESOURCE_PROBE_SOURCE}"
  "${GFSDK_RESOURCE_PROBE_HEADER}"
  "${GFSDK_LATE_COMPOSITE_SOURCE}"
  "${GFSDK_LATE_COMPOSITE_HEADER}"
  "${GFSDK_LATE_COMPOSITE_SHADER_SOURCE}"
  "${DFCOMPOSITE_SCENE_PROBE_SOURCE}"
  "${DFCOMPOSITE_SCENE_PROBE_HEADER}"
  "${DFCOMPOSITE_SCENE_MODEL_HEADER}"
  "${HDR_PACKED_PIXEL_MODEL_HEADER}"
  "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
  "${SOURCE_DIR}/render/ShadowResourceDiagnostic.h"
  "${SUNBEAMS_STEREO_FIX_SOURCE}"
  "${SUNBEAMS_STEREO_FIX_HEADER}"
  "${SUNBEAMS_STEREO_SHADER_SOURCE}"
  "${SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE}"
  "${SUNBEAMS_DRAW_DIAGNOSTIC_HEADER}"
  "${SUNBEAMS_WORLD_FIX_SOURCE}"
  "${SUNBEAMS_WORLD_FIX_HEADER}"
  "${SUNBEAMS_PROJECTION_MODEL_HEADER}"
  "${SUNBEAMS_WORLD_VOLUME_SOURCE}"
  "${SUNBEAMS_WORLD_VOLUME_HEADER}"
  "${SUNBEAMS_OWNED_RENDERER_SOURCE}"
  "${SUNBEAMS_OWNED_RENDERER_HEADER}"
  "${SUNBEAMS_OWNED_SHADER_SOURCE}"
  "${SUNBEAMS_FROXEL_VOLUME_SOURCE}"
  "${SUNBEAMS_FROXEL_VOLUME_HEADER}"
  "${SUNBEAMS_FROXEL_SHADER_SOURCE}"
  "${DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER}"
  "${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
  "${SOURCE_DIR}/render/DFLightShadowDiagnostic.h"
  "${STEREO_CAMERA_SOURCE}"
  "${SOURCE_DIR}/render/StereoCamera.h"
  "${SOURCE_DIR}/render/StereoDiagnosticCompositor.cpp"
  "${SOURCE_DIR}/render/StereoDiagnosticCompositor.h"
  "${SOURCE_DIR}/render/StereoDiagnosticShaders.h"
  "${STEREO_SUBMISSION_SOURCE}"
  "${SOURCE_DIR}/render/StereoSubmission.h"
  "${EXECUTABLE_CALL_PATCH_SOURCE}"
  "${SOURCE_DIR}/runtime/ExecutableCallPatch.h"
  "${SOURCE_DIR}/support/Logger.h"
  "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
add_dependencies(${PROJECT_NAME}
  VerifyFo4VrLoader
  VerifySunbeamsAvailabilityGate
  VerifyNativeFogOwnership
  VerifyD3D11Bootstrap
  VerifyDepthResourceDiagnostic
  VerifyGodraysDataDiagnostic
  VerifyGfsdkContextProbe
  VerifyGfsdkApi
  VerifyGfsdkDescriptors
  VerifyGfsdkResourceProbe
  VerifyGfsdkLateComposite
  VerifyShadowResourceDiagnostic
  VerifySunbeamsStereoFix
  VerifySunbeamsDrawDiagnostic
  VerifySunbeamsWorldFix
  VerifySunbeamsWorldVolume
  VerifySunbeamsOwnedRenderer
  VerifySunbeamsFroxelVolume
  VerifyDFLightShadowDiagnostic
  VerifyStereoCamera
  VerifyStereoDiagnostic
  VerifyStereoSubmission)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_definitions(${PROJECT_NAME} PRIVATE
  UNICODE
  _UNICODE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
  NOMMNOSOUND)
target_include_directories(${PROJECT_NAME} PRIVATE
  "${SOURCE_DIR}"
  "${CMAKE_CURRENT_BINARY_DIR}/include")
target_link_libraries(${PROJECT_NAME} PRIVATE
  CommonLibF4::CommonLibF4
  d3dcompiler.lib
  minhook::minhook
  spdlog::spdlog)
target_precompile_headers(${PROJECT_NAME} PRIVATE "${SOURCE_DIR}/PCH.h")

if(MSVC)
  target_compile_options(${PROJECT_NAME} PRIVATE
    /sdl
    /utf-8
    /Zi
    /permissive-
    /Zc:__cplusplus
    /Zc:preprocessor
    /W4
    /wd4715
    "$<$<CONFIG:RELEASE>:/Zc:inline;/JMC-;/Ob3>")
  target_link_options(${PROJECT_NAME} PRIVATE
    "/DEF:${SOURCE_DIR}/exports.def"
    "$<$<CONFIG:DEBUG>:/INCREMENTAL;/OPT:NOREF;/OPT:NOICF>"
    "$<$<CONFIG:RELEASE>:/INCREMENTAL:NO;/OPT:REF;/OPT:ICF;/DEBUG:FULL>")
endif()

option(POST_BUILD_COPY_PLUGIN "Copy FO4VR Godrays to a mod root." OFF)
set(COPY_PLUGIN_BASE_PATH "" CACHE STRING
  "Semicolon-separated FO4VR Godrays mod roots.")
if(POST_BUILD_COPY_PLUGIN)
  if(COPY_PLUGIN_BASE_PATH STREQUAL "")
    message(FATAL_ERROR
      "COPY_PLUGIN_BASE_PATH is required when POST_BUILD_COPY_PLUGIN is enabled")
  endif()
  foreach(copy_path IN LISTS COPY_PLUGIN_BASE_PATH)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory
        "${copy_path}/F4SE/Plugins"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:${PROJECT_NAME}>"
        "${copy_path}/F4SE/Plugins/"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_PDB_FILE:${PROJECT_NAME}>"
        "${copy_path}/F4SE/Plugins/"
      COMMENT "Deploying ${PROJECT_NAME} to '${copy_path}'"
      VERBATIM)
  endforeach()
endif()

option(BUILD_GODRAYS_TESTS "Enable FO4VR Godrays source-contract tests." ON)
if(BUILD_GODRAYS_TESTS)
  enable_testing()
  add_executable(FO4VRGodraysPolicyTests
    "${ROOT_DIR}/tests/GodraysPolicyTests.cpp"
    "${GODRAYS_POLICY_SOURCE}"
    "${GODRAYS_POLICY_HEADER}")
  target_compile_features(
    FO4VRGodraysPolicyTests PRIVATE cxx_std_23)
  target_include_directories(
    FO4VRGodraysPolicyTests PRIVATE "${SOURCE_DIR}")

  add_executable(FO4VRGodraysGfsdkDescriptorsTests
    "${ROOT_DIR}/tests/GfsdkDescriptorsTests.cpp"
    "${GFSDK_DESCRIPTORS_SOURCE}"
    "${GFSDK_DESCRIPTORS_HEADER}")
  target_compile_features(
    FO4VRGodraysGfsdkDescriptorsTests PRIVATE cxx_std_23)
  target_include_directories(
    FO4VRGodraysGfsdkDescriptorsTests PRIVATE "${SOURCE_DIR}")

  add_executable(FO4VRGodraysDFCompositeSceneModelTests
    "${ROOT_DIR}/tests/DFCompositeSceneModelTests.cpp"
    "${DFCOMPOSITE_SCENE_MODEL_HEADER}"
    "${HDR_PACKED_PIXEL_MODEL_HEADER}")
  target_compile_features(
    FO4VRGodraysDFCompositeSceneModelTests PRIVATE cxx_std_23)
  target_include_directories(
    FO4VRGodraysDFCompositeSceneModelTests PRIVATE "${SOURCE_DIR}")

  add_executable(FO4VRGodraysStereoDiagnosticShaderCompileTests
    "${ROOT_DIR}/tests/StereoDiagnosticShaderCompileTests.cpp"
    "${SOURCE_DIR}/render/StereoDiagnosticShaders.h")
  target_compile_features(
    FO4VRGodraysStereoDiagnosticShaderCompileTests PRIVATE cxx_std_23)
  target_include_directories(
    FO4VRGodraysStereoDiagnosticShaderCompileTests PRIVATE "${SOURCE_DIR}")
  target_link_libraries(
    FO4VRGodraysStereoDiagnosticShaderCompileTests PRIVATE d3dcompiler.lib)

  add_executable(FO4VRGodraysSunbeamsStereoShaderCompileTests
    "${ROOT_DIR}/tests/SunbeamsStereoShaderCompileTests.cpp"
    "${SUNBEAMS_STEREO_SHADER_SOURCE}")
  target_compile_features(
    FO4VRGodraysSunbeamsStereoShaderCompileTests PRIVATE cxx_std_23)
  target_compile_definitions(
    FO4VRGodraysSunbeamsStereoShaderCompileTests PRIVATE
      WIN32_LEAN_AND_MEAN
      NOMINMAX)
  target_include_directories(
    FO4VRGodraysSunbeamsStereoShaderCompileTests PRIVATE "${SOURCE_DIR}")
  target_link_libraries(
    FO4VRGodraysSunbeamsStereoShaderCompileTests PRIVATE d3dcompiler.lib)

  add_executable(FO4VRGodraysSunbeamsProjectionModelTests
    "${ROOT_DIR}/tests/SunbeamsProjectionModelTests.cpp"
    "${SUNBEAMS_PROJECTION_MODEL_HEADER}")
  target_compile_features(
    FO4VRGodraysSunbeamsProjectionModelTests PRIVATE cxx_std_23)
  target_include_directories(
    FO4VRGodraysSunbeamsProjectionModelTests PRIVATE "${SOURCE_DIR}")

  add_executable(FO4VRGodraysDirectionalShadowProjectionModelTests
    "${ROOT_DIR}/tests/DirectionalShadowProjectionModelTests.cpp"
    "${DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER}")
  target_compile_features(
    FO4VRGodraysDirectionalShadowProjectionModelTests PRIVATE cxx_std_23)
  target_include_directories(
    FO4VRGodraysDirectionalShadowProjectionModelTests PRIVATE "${SOURCE_DIR}")

  add_executable(FO4VRGodraysOutputMergerDetourSmokeTests
    "${ROOT_DIR}/tests/OutputMergerDetourSmokeTests.cpp")
  target_compile_features(
    FO4VRGodraysOutputMergerDetourSmokeTests PRIVATE cxx_std_23)
  target_compile_definitions(
    FO4VRGodraysOutputMergerDetourSmokeTests PRIVATE
      WIN32_LEAN_AND_MEAN
      NOMINMAX)
  target_link_libraries(
    FO4VRGodraysOutputMergerDetourSmokeTests PRIVATE
      d3d11.lib
      minhook::minhook)

  add_executable(FO4VRGodraysDrawDetourSmokeTests
    "${ROOT_DIR}/tests/DrawDetourSmokeTests.cpp")
  target_compile_features(
    FO4VRGodraysDrawDetourSmokeTests PRIVATE cxx_std_23)
  target_compile_definitions(
    FO4VRGodraysDrawDetourSmokeTests PRIVATE
      WIN32_LEAN_AND_MEAN
      NOMINMAX)
  target_link_libraries(
    FO4VRGodraysDrawDetourSmokeTests PRIVATE
      d3d11.lib
      minhook::minhook)

  add_executable(FO4VRGodraysPixelShaderSamplerDetourSmokeTests
    "${ROOT_DIR}/tests/PixelShaderSamplerDetourSmokeTests.cpp")
  target_compile_features(
    FO4VRGodraysPixelShaderSamplerDetourSmokeTests PRIVATE cxx_std_23)
  target_compile_definitions(
    FO4VRGodraysPixelShaderSamplerDetourSmokeTests PRIVATE
      WIN32_LEAN_AND_MEAN
      NOMINMAX)
  target_link_libraries(
    FO4VRGodraysPixelShaderSamplerDetourSmokeTests PRIVATE
      d3d11.lib
      minhook::minhook)

  add_executable(FO4VRGodraysPixelShaderIdentityDetourSmokeTests
    "${ROOT_DIR}/tests/PixelShaderIdentityDetourSmokeTests.cpp")
  target_compile_features(
    FO4VRGodraysPixelShaderIdentityDetourSmokeTests PRIVATE cxx_std_23)
  target_compile_definitions(
    FO4VRGodraysPixelShaderIdentityDetourSmokeTests PRIVATE
      WIN32_LEAN_AND_MEAN
      NOMINMAX)
  target_link_libraries(
    FO4VRGodraysPixelShaderIdentityDetourSmokeTests PRIVATE
      d3d11.lib
      d3dcompiler.lib
      minhook::minhook)

  add_test(NAME FO4VRGodrays.LoaderSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DLOADER_SOURCE=${LOADER_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsAvailabilitySourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_GATE_SOURCE=${SUNBEAMS_GATE_SOURCE}"
      "-DSUNBEAMS_GATE_HEADER=${SUNBEAMS_GATE_HEADER}"
      "-DSUNBEAMS_POLICY_SOURCE=${GODRAYS_POLICY_SOURCE}"
      "-DSUNBEAMS_POLICY_HEADER=${GODRAYS_POLICY_HEADER}"
      "-DLOADER_SOURCE=${LOADER_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifySunbeamsAvailabilityGate.cmake")
  add_test(NAME FO4VRGodrays.D3D11BootstrapSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DD3D11_BOOTSTRAP_SOURCE=${D3D11_BOOTSTRAP_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake")
  add_test(NAME FO4VRGodrays.StereoSubmissionSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSTEREO_SUBMISSION_SOURCE=${STEREO_SUBMISSION_SOURCE}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyStereoSubmission.cmake")
  add_test(NAME FO4VRGodrays.DepthResourceDiagnosticSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DDEPTH_RESOURCE_DIAGNOSTIC_SOURCE=${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyDepthResourceDiagnostic.cmake")
  add_test(NAME FO4VRGodrays.GodraysDataDiagnosticSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DGODRAYS_DATA_DIAGNOSTIC_SOURCE=${GODRAYS_DATA_DIAGNOSTIC_SOURCE}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyGodraysDataDiagnostic.cmake")
  add_test(NAME FO4VRGodrays.GfsdkContextProbeSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_CONTEXT_PROBE_SOURCE=${GFSDK_CONTEXT_PROBE_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyGfsdkContextProbe.cmake")
  add_test(NAME FO4VRGodrays.GfsdkApiSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_API_SOURCE=${GFSDK_API_SOURCE}"
      "-DGFSDK_API_HEADER=${GFSDK_API_HEADER}"
      -P "${ROOT_DIR}/cmake/VerifyGfsdkApi.cmake")
  add_test(NAME FO4VRGodrays.GfsdkDescriptorsSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_DESCRIPTORS_SOURCE=${GFSDK_DESCRIPTORS_SOURCE}"
      "-DGFSDK_DESCRIPTORS_HEADER=${GFSDK_DESCRIPTORS_HEADER}"
      -P "${ROOT_DIR}/cmake/VerifyGfsdkDescriptors.cmake")
  add_test(NAME FO4VRGodrays.GfsdkResourceProbeSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${GFSDK_RESOURCE_PROBE_SOURCE}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${GFSDK_RESOURCE_PROBE_HEADER}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${STEREO_DIAGNOSTIC_SOURCE}"
      "-DLOADER_SOURCE=${LOADER_SOURCE}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyGfsdkResourceProbe.cmake")
  add_test(NAME FO4VRGodrays.ShadowResourceDiagnosticSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyShadowResourceDiagnostic.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsStereoFixSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_STEREO_FIX_SOURCE=${SUNBEAMS_STEREO_FIX_SOURCE}"
      "-DSUNBEAMS_STEREO_FIX_HEADER=${SUNBEAMS_STEREO_FIX_HEADER}"
      "-DSUNBEAMS_STEREO_SHADER_SOURCE=${SUNBEAMS_STEREO_SHADER_SOURCE}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DLOADER_SOURCE=${LOADER_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifySunbeamsStereoFix.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsDrawDiagnosticSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_DRAW_DIAGNOSTIC_SOURCE=${SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE}"
      "-DSUNBEAMS_DRAW_DIAGNOSTIC_HEADER=${SUNBEAMS_DRAW_DIAGNOSTIC_HEADER}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DSUNBEAMS_STEREO_FIX_SOURCE=${SUNBEAMS_STEREO_FIX_SOURCE}"
      "-DSUNBEAMS_STEREO_FIX_HEADER=${SUNBEAMS_STEREO_FIX_HEADER}"
      "-DDEPTH_RESOURCE_DIAGNOSTIC_SOURCE=${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DDEPTH_RESOURCE_DIAGNOSTIC_HEADER=${SOURCE_DIR}/render/DepthResourceDiagnostic.h"
      "-DSTEREO_CAMERA_SOURCE=${STEREO_CAMERA_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifySunbeamsDrawDiagnostic.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsWorldFixSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_WORLD_FIX_SOURCE=${SUNBEAMS_WORLD_FIX_SOURCE}"
      "-DSUNBEAMS_WORLD_FIX_HEADER=${SUNBEAMS_WORLD_FIX_HEADER}"
      "-DSUNBEAMS_PROJECTION_MODEL_HEADER=${SUNBEAMS_PROJECTION_MODEL_HEADER}"
      "-DSTEREO_CAMERA_SOURCE=${STEREO_CAMERA_SOURCE}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      "-DLOADER_SOURCE=${LOADER_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifySunbeamsWorldFix.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsWorldVolumeSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_WORLD_VOLUME_SOURCE=${SUNBEAMS_WORLD_VOLUME_SOURCE}"
      "-DSUNBEAMS_WORLD_VOLUME_HEADER=${SUNBEAMS_WORLD_VOLUME_HEADER}"
      "-DDIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER=${DIRECTIONAL_SHADOW_PROJECTION_MODEL_HEADER}"
      "-DSUNBEAMS_STEREO_SHADER_SOURCE=${SUNBEAMS_STEREO_SHADER_SOURCE}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_HEADER=${SOURCE_DIR}/render/ShadowResourceDiagnostic.h"
      "-DSUNBEAMS_WORLD_FIX_SOURCE=${SUNBEAMS_WORLD_FIX_SOURCE}"
      "-DSUNBEAMS_WORLD_FIX_HEADER=${SUNBEAMS_WORLD_FIX_HEADER}"
      -P "${ROOT_DIR}/cmake/VerifySunbeamsWorldVolume.cmake")
  add_test(NAME FO4VRGodrays.DFLightShadowDiagnosticSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DDFLIGHT_SHADOW_DIAGNOSTIC_SOURCE=${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyDFLightShadowDiagnostic.cmake")
  add_test(NAME FO4VRGodrays.StereoCameraSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DSTEREO_CAMERA_SOURCE=${STEREO_CAMERA_SOURCE}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyStereoCamera.cmake")
  add_test(NAME FO4VRGodrays.StereoDiagnosticSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DD3D11_STATE_GUARD_SOURCE=${D3D11_STATE_GUARD_SOURCE}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${STEREO_DIAGNOSTIC_SOURCE}"
      "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${STEREO_DIAGNOSTIC_SHADER_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyStereoDiagnostic.cmake")
  add_test(NAME FO4VRGodrays.LoaderValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyLoaderValidator.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsAvailabilityValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifySunbeamsAvailabilityGate.cmake"
      "-DSOURCE_UNDER_TEST=${SUNBEAMS_GATE_SOURCE}"
      "-DHEADER_UNDER_TEST=${SUNBEAMS_GATE_HEADER}"
      "-DPOLICY_SOURCE=${GODRAYS_POLICY_SOURCE}"
      "-DPOLICY_HEADER=${GODRAYS_POLICY_HEADER}"
      "-DLOADER_UNDER_TEST=${LOADER_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifySunbeamsAvailabilityGateValidator.cmake")
  add_test(NAME FO4VRGodrays.D3D11BootstrapValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyD3D11BootstrapValidator.cmake")
  add_test(NAME FO4VRGodrays.StereoSubmissionValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyStereoSubmission.cmake"
      "-DSOURCE_UNDER_TEST=${STEREO_SUBMISSION_SOURCE}"
      "-DPATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyStereoSubmissionValidator.cmake")
  add_test(NAME FO4VRGodrays.DepthResourceDiagnosticValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyDepthResourceDiagnostic.cmake"
      "-DSOURCE_UNDER_TEST=${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DPATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyDepthResourceDiagnosticValidator.cmake")
  add_test(NAME FO4VRGodrays.GodraysDataDiagnosticValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyGodraysDataDiagnostic.cmake"
      "-DSOURCE_UNDER_TEST=${GODRAYS_DATA_DIAGNOSTIC_SOURCE}"
      "-DPATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyGodraysDataDiagnosticValidator.cmake")
  add_test(NAME FO4VRGodrays.GfsdkContextProbeValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyGfsdkContextProbe.cmake"
      "-DSOURCE_UNDER_TEST=${GFSDK_CONTEXT_PROBE_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyGfsdkContextProbeValidator.cmake")
  add_test(NAME FO4VRGodrays.GfsdkApiValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyGfsdkApi.cmake"
      "-DSOURCE_UNDER_TEST=${GFSDK_API_SOURCE}"
      "-DHEADER_UNDER_TEST=${GFSDK_API_HEADER}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyGfsdkApiValidator.cmake")
  add_test(NAME FO4VRGodrays.GfsdkDescriptorsValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyGfsdkDescriptors.cmake"
      "-DSOURCE_UNDER_TEST=${GFSDK_DESCRIPTORS_SOURCE}"
      "-DHEADER_UNDER_TEST=${GFSDK_DESCRIPTORS_HEADER}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyGfsdkDescriptorsValidator.cmake")
  add_test(NAME FO4VRGodrays.GfsdkResourceProbeValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyGfsdkResourceProbe.cmake"
      "-DSOURCE_UNDER_TEST=${GFSDK_RESOURCE_PROBE_SOURCE}"
      "-DHEADER_UNDER_TEST=${GFSDK_RESOURCE_PROBE_HEADER}"
      "-DCOMPOSITOR_UNDER_TEST=${STEREO_DIAGNOSTIC_SOURCE}"
      "-DLOADER_UNDER_TEST=${LOADER_SOURCE}"
      "-DSHADOW_UNDER_TEST=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DDFLIGHT_UNDER_TEST=${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
      "-DDFCOMPOSITE_SOURCE_UNDER_TEST=${DFCOMPOSITE_SCENE_PROBE_SOURCE}"
      "-DDFCOMPOSITE_HEADER_UNDER_TEST=${DFCOMPOSITE_SCENE_PROBE_HEADER}"
      "-DDFCOMPOSITE_MODEL_UNDER_TEST=${DFCOMPOSITE_SCENE_MODEL_HEADER}"
      "-DHDR_MODEL_UNDER_TEST=${HDR_PACKED_PIXEL_MODEL_HEADER}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyGfsdkResourceProbeValidator.cmake")
  add_test(NAME FO4VRGodrays.ShadowResourceDiagnosticValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyShadowResourceDiagnostic.cmake"
      "-DSOURCE_UNDER_TEST=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DPATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyShadowResourceDiagnosticValidator.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsStereoFixValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifySunbeamsStereoFix.cmake"
      "-DSOURCE_UNDER_TEST=${SUNBEAMS_STEREO_FIX_SOURCE}"
      "-DHEADER_UNDER_TEST=${SUNBEAMS_STEREO_FIX_HEADER}"
      "-DSHADER_UNDER_TEST=${SUNBEAMS_STEREO_SHADER_SOURCE}"
      "-DHOOK_UNDER_TEST=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DLOADER_UNDER_TEST=${LOADER_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifySunbeamsStereoFixValidator.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsDrawDiagnosticValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifySunbeamsDrawDiagnostic.cmake"
      "-DSOURCE_UNDER_TEST=${SUNBEAMS_DRAW_DIAGNOSTIC_SOURCE}"
      "-DHEADER_UNDER_TEST=${SUNBEAMS_DRAW_DIAGNOSTIC_HEADER}"
      "-DHOOK_UNDER_TEST=${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DFIX_SOURCE_UNDER_TEST=${SUNBEAMS_STEREO_FIX_SOURCE}"
      "-DFIX_HEADER_UNDER_TEST=${SUNBEAMS_STEREO_FIX_HEADER}"
      "-DDEPTH_SOURCE_UNDER_TEST=${DEPTH_RESOURCE_DIAGNOSTIC_SOURCE}"
      "-DDEPTH_HEADER_UNDER_TEST=${SOURCE_DIR}/render/DepthResourceDiagnostic.h"
      "-DCAMERA_UNDER_TEST=${STEREO_CAMERA_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifySunbeamsDrawDiagnosticValidator.cmake")
  add_test(NAME FO4VRGodrays.SunbeamsWorldFixValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifySunbeamsWorldFix.cmake"
      "-DSOURCE_UNDER_TEST=${SUNBEAMS_WORLD_FIX_SOURCE}"
      "-DHEADER_UNDER_TEST=${SUNBEAMS_WORLD_FIX_HEADER}"
      "-DMODEL_UNDER_TEST=${SUNBEAMS_PROJECTION_MODEL_HEADER}"
      "-DCAMERA_UNDER_TEST=${STEREO_CAMERA_SOURCE}"
      "-DPATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      "-DLOADER_UNDER_TEST=${LOADER_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifySunbeamsWorldFixValidator.cmake")
  add_test(NAME FO4VRGodrays.DFLightShadowDiagnosticValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyDFLightShadowDiagnostic.cmake"
      "-DSOURCE_UNDER_TEST=${DFLIGHT_SHADOW_DIAGNOSTIC_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyDFLightShadowDiagnosticValidator.cmake")
  add_test(NAME FO4VRGodrays.StereoCameraValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyStereoCamera.cmake"
      "-DSOURCE_UNDER_TEST=${STEREO_CAMERA_SOURCE}"
      "-DPATCH_SOURCE=${EXECUTABLE_CALL_PATCH_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyStereoCameraValidator.cmake")
  add_test(NAME FO4VRGodrays.StereoDiagnosticValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyStereoDiagnostic.cmake"
      "-DGUARD_SOURCE=${D3D11_STATE_GUARD_SOURCE}"
      "-DDIAGNOSTIC_SOURCE=${STEREO_DIAGNOSTIC_SOURCE}"
      "-DSHADER_SOURCE=${STEREO_DIAGNOSTIC_SHADER_SOURCE}"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyStereoDiagnosticValidator.cmake")
  add_test(NAME FO4VRGodrays.StereoDiagnosticShadersCompile
    COMMAND FO4VRGodraysStereoDiagnosticShaderCompileTests)
  add_test(NAME FO4VRGodrays.SunbeamsStereoShaderCompile
    COMMAND FO4VRGodraysSunbeamsStereoShaderCompileTests)
  add_test(NAME FO4VRGodrays.SunbeamsProjectionModel
    COMMAND FO4VRGodraysSunbeamsProjectionModelTests)
  add_test(NAME FO4VRGodrays.DirectionalShadowProjectionModel
    COMMAND FO4VRGodraysDirectionalShadowProjectionModelTests)
  add_test(NAME FO4VRGodrays.GfsdkDescriptors
    COMMAND FO4VRGodraysGfsdkDescriptorsTests)
  add_test(NAME FO4VRGodrays.DFCompositeSceneModel
    COMMAND FO4VRGodraysDFCompositeSceneModelTests)
  add_test(NAME FO4VRGodrays.GodraysPolicy
    COMMAND FO4VRGodraysPolicyTests)
  add_test(NAME FO4VRGodrays.OutputMergerDetourSmoke
    COMMAND FO4VRGodraysOutputMergerDetourSmokeTests)
  add_test(NAME FO4VRGodrays.DrawDetourSmoke
    COMMAND FO4VRGodraysDrawDetourSmokeTests)
  add_test(NAME FO4VRGodrays.PixelShaderSamplerDetourSmoke
    COMMAND FO4VRGodraysPixelShaderSamplerDetourSmokeTests)
  add_test(NAME FO4VRGodrays.PixelShaderIdentityDetourSmoke
    COMMAND FO4VRGodraysPixelShaderIdentityDetourSmokeTests)
endif()
