if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyStereoDiagnostic.cmake")
endif()
if(NOT DEFINED GUARD_SOURCE OR NOT EXISTS "${GUARD_SOURCE}")
  message(FATAL_ERROR "GUARD_SOURCE must name D3D11StateGuard.cpp")
endif()
if(NOT DEFINED DIAGNOSTIC_SOURCE OR NOT EXISTS "${DIAGNOSTIC_SOURCE}")
  message(FATAL_ERROR "DIAGNOSTIC_SOURCE must name StereoDiagnosticCompositor.cpp")
endif()
if(NOT DEFINED SHADER_SOURCE OR NOT EXISTS "${SHADER_SOURCE}")
  message(FATAL_ERROR "SHADER_SOURCE must name StereoDiagnosticShaders.h")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${DIAGNOSTIC_SOURCE}" valid_source)
file(READ "${SHADER_SOURCE}" valid_shader_source)

string(REPLACE
  "overlayEnabled.load(std::memory_order_acquire)"
  "true"
  missing_overlay_gate_source
  "${valid_source}")
if(missing_overlay_gate_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing stereo-overlay gate fixture")
endif()
set(missing_overlay_gate_fixture
  "${VALIDATOR_WORK_DIR}/missing_stereo_overlay_gate.cpp")
file(WRITE "${missing_overlay_gate_fixture}"
  "${missing_overlay_gate_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_overlay_gate_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE overlay_gate_validator_result
  OUTPUT_VARIABLE overlay_gate_validator_output
  ERROR_VARIABLE overlay_gate_validator_error)
string(FIND "${overlay_gate_validator_error}"
  "overlayEnabled.load(std::memory_order_acquire)"
  expected_overlay_gate_rejection_at)
if(overlay_gate_validator_result EQUAL 0 OR
    expected_overlay_gate_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject removal of its runtime overlay gate")
endif()

string(REPLACE
  "acquireDFLightGpuBoundShadowResource("
  "acquireQualifiedDFLightShadowResource("
  packet_resource_fallback_source
  "${valid_source}")
if(packet_resource_fallback_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the packet-stage shadow resource fallback fixture")
endif()
set(packet_resource_fallback_fixture
  "${VALIDATOR_WORK_DIR}/packet_resource_fallback.cpp")
file(WRITE "${packet_resource_fallback_fixture}"
  "${packet_resource_fallback_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${packet_resource_fallback_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE packet_resource_validator_result
  OUTPUT_VARIABLE packet_resource_validator_output
  ERROR_VARIABLE packet_resource_validator_error)
string(FIND "${packet_resource_validator_error}"
  "acquireDFLightGpuBoundShadowResource("
  expected_packet_resource_rejection_at)
if(packet_resource_validator_result EQUAL 0 OR
    expected_packet_resource_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject a packet-stage shadow resource fallback")
endif()

string(REPLACE
  "diagnosticModeAbsoluteWorldGrid = 2.0f"
  "diagnosticModeAbsoluteWorldGrid = 1.0f"
  missing_world_grid_mode_source
  "${valid_source}")
if(missing_world_grid_mode_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing absolute-world grid mode fixture")
endif()
set(missing_world_grid_mode_fixture
  "${VALIDATOR_WORK_DIR}/missing_absolute_world_grid_mode.cpp")
file(WRITE "${missing_world_grid_mode_fixture}"
  "${missing_world_grid_mode_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_world_grid_mode_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE world_grid_mode_validator_result
  OUTPUT_VARIABLE world_grid_mode_validator_output
  ERROR_VARIABLE world_grid_mode_validator_error)
string(FIND "${world_grid_mode_validator_error}"
  "diagnosticModeAbsoluteWorldGrid"
  expected_world_grid_mode_rejection_at)
if(world_grid_mode_validator_result EQUAL 0 OR
   expected_world_grid_mode_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject removal of the absolute-world grid selector")
endif()

string(REPLACE
  "relativePosition + eyeOrigin[eye].xyz"
  "relativePosition"
  missing_absolute_world_source
  "${valid_shader_source}")
if(missing_absolute_world_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the camera-origin-free world-grid fixture")
endif()
set(missing_absolute_world_fixture
  "${VALIDATOR_WORK_DIR}/missing_absolute_world_origin.h")
file(WRITE "${missing_absolute_world_fixture}"
  "${missing_absolute_world_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${missing_absolute_world_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE absolute_world_validator_result
  OUTPUT_VARIABLE absolute_world_validator_output
  ERROR_VARIABLE absolute_world_validator_error)
string(FIND "${absolute_world_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_absolute_world_rejection_at)
if(absolute_world_validator_result EQUAL 0 OR
   expected_absolute_world_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject removal of the camera origin from the absolute-world grid")
endif()

string(REPLACE
  "D3D11StateGuard guard(state.context.Get());"
  "// State restoration deliberately removed by negative fixture."
  invalid_source
  "${valid_source}")
if(invalid_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing D3D11 state-guard fixture")
endif()

set(unsafe_fixture
  "${VALIDATOR_WORK_DIR}/missing_d3d11_state_guard.cpp")
file(WRITE "${unsafe_fixture}" "${invalid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${unsafe_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  OUTPUT_VARIABLE validator_output
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "guard(state.context.Get())"
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject removal of scoped D3D11 state restoration")
endif()

string(REPLACE
  "acquireDFLightGpuBoundShadowResource("
  "removedGpuBoundDFLightShadowResource("
  missing_shadow_acquire_source
  "${valid_source}")
if(missing_shadow_acquire_source STREQUAL valid_source)
  message(FATAL_ERROR "Could not construct the missing qualified shadow SRV fixture")
endif()
set(missing_shadow_fixture
  "${VALIDATOR_WORK_DIR}/missing_qualified_shadow_resource.cpp")
file(WRITE "${missing_shadow_fixture}" "${missing_shadow_acquire_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_shadow_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE shadow_validator_result
  OUTPUT_VARIABLE shadow_validator_output
  ERROR_VARIABLE shadow_validator_error)
string(FIND "${shadow_validator_error}"
  "acquireDFLightGpuBoundShadowResource"
  expected_shadow_rejection_at)
if(shadow_validator_result EQUAL 0 OR expected_shadow_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject removal of GPU-bound shadow SRV acquisition")
endif()

string(REPLACE
  "depth * 1.01f - 0.01f"
  "depth"
  missing_native_depth_remap_source
  "${valid_shader_source}")
if(missing_native_depth_remap_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the missing native ordinary-depth remap fixture")
endif()
set(missing_native_depth_remap_fixture
  "${VALIDATOR_WORK_DIR}/missing_native_depth_remap.h")
file(WRITE "${missing_native_depth_remap_fixture}"
  "${missing_native_depth_remap_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${missing_native_depth_remap_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_depth_remap_validator_result
  OUTPUT_VARIABLE native_depth_remap_validator_output
  ERROR_VARIABLE native_depth_remap_validator_error)
string(FIND "${native_depth_remap_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_native_depth_remap_rejection_at)
if(native_depth_remap_validator_result EQUAL 0 OR
   expected_native_depth_remap_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject removal of the native ordinary-depth remap")
endif()

string(REPLACE
  "return float4(shadowClassification, 0.62f);"
  "const float nativeWorldGrid = worldGridSignal(shadowRelativePosition + eyeOrigin[eye].xyz);\n    return float4(shadowClassification, 0.62f);"
  reintroduced_projection_grid_source
  "${valid_shader_source}")
if(reintroduced_projection_grid_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the reintroduced DFLight projection-grid fixture")
endif()
set(reintroduced_projection_grid_fixture
  "${VALIDATOR_WORK_DIR}/reintroduced_projection_grid.h")
file(WRITE "${reintroduced_projection_grid_fixture}"
  "${reintroduced_projection_grid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${reintroduced_projection_grid_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_grid_validator_result
  OUTPUT_VARIABLE projection_grid_validator_output
  ERROR_VARIABLE projection_grid_validator_error)
string(FIND "${projection_grid_validator_error}"
  "nativeWorldGrid"
  expected_projection_grid_rejection_at)
if(projection_grid_validator_result EQUAL 0 OR
   expected_projection_grid_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject a grid mixed into the isolated DFLight classification")
endif()

string(REPLACE
  "input.position.xy * nativeDFLight[45].xy * nativeDFLight[0].xy"
  "input.atlasUv"
  missing_native_viewport_source
  "${valid_shader_source}")
if(missing_native_viewport_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the normalized-UV native depth fixture")
endif()
set(missing_native_viewport_fixture
  "${VALIDATOR_WORK_DIR}/missing_native_viewport_scale.h")
file(WRITE "${missing_native_viewport_fixture}"
  "${missing_native_viewport_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${missing_native_viewport_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_viewport_validator_result
  OUTPUT_VARIABLE native_viewport_validator_output
  ERROR_VARIABLE native_viewport_validator_error)
string(FIND "${native_viewport_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_native_viewport_rejection_at)
if(native_viewport_validator_result EQUAL 0 OR
   expected_native_viewport_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject normalized UVs in place of native viewport-scaled t3 coordinates")
endif()

string(REPLACE
  "dot(nativeDFLight[13], position)"
  "dot(nativeDFLight[12], position)"
  wrong_native_dflight_matrix_base_source
  "${valid_shader_source}")
if(wrong_native_dflight_matrix_base_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the wrong native b2 matrix-base fixture")
endif()
set(wrong_native_dflight_matrix_base_fixture
  "${VALIDATOR_WORK_DIR}/wrong_native_dflight_matrix_base.h")
file(WRITE "${wrong_native_dflight_matrix_base_fixture}"
  "${wrong_native_dflight_matrix_base_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${wrong_native_dflight_matrix_base_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_dflight_matrix_validator_result
  OUTPUT_VARIABLE native_dflight_matrix_validator_output
  ERROR_VARIABLE native_dflight_matrix_validator_error)
string(FIND "${native_dflight_matrix_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_native_dflight_matrix_rejection_at)
if(native_dflight_matrix_validator_result EQUAL 0 OR
   expected_native_dflight_matrix_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject the wrong native b2 matrix base")
endif()

string(REPLACE
  "compressedNearDepth ? 40u : 32u"
  "compressedNearDepth ? 32u : 40u"
  wrong_native_matrix_source
  "${valid_shader_source}")
if(wrong_native_matrix_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the wrong native ordinary-depth matrix fixture")
endif()
set(wrong_native_matrix_fixture
  "${VALIDATOR_WORK_DIR}/wrong_native_ordinary_matrix.h")
file(WRITE "${wrong_native_matrix_fixture}"
  "${wrong_native_matrix_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${wrong_native_matrix_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_matrix_validator_result
  OUTPUT_VARIABLE native_matrix_validator_output
  ERROR_VARIABLE native_matrix_validator_error)
string(FIND "${native_matrix_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_native_matrix_rejection_at)
if(native_matrix_validator_result EQUAL 0 OR
   expected_native_matrix_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject the wrong ordinary-depth reconstruction matrix")
endif()

string(REPLACE
  "pairedNativeDFLightConstantBuffer.Get()"
  "nullptr"
  missing_native_dflight_buffer_source
  "${valid_source}")
if(missing_native_dflight_buffer_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing native b2 constant-buffer fixture")
endif()
set(missing_native_dflight_buffer_fixture
  "${VALIDATOR_WORK_DIR}/missing_native_dflight_buffer.cpp")
file(WRITE "${missing_native_dflight_buffer_fixture}"
  "${missing_native_dflight_buffer_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_native_dflight_buffer_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_dflight_buffer_validator_result
  OUTPUT_VARIABLE native_dflight_buffer_validator_output
  ERROR_VARIABLE native_dflight_buffer_validator_error)
string(FIND "${native_dflight_buffer_validator_error}"
  "pairedNativeDFLightConstantBuffer"
  expected_native_dflight_buffer_rejection_at)
if(native_dflight_buffer_validator_result EQUAL 0 OR
   expected_native_dflight_buffer_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject removal of the paired native b2 constant buffer")
endif()

string(REPLACE
  "pairedNativeStereoConstantBuffer.Get()"
  "nullptr"
  missing_native_stereo_buffer_source
  "${valid_source}")
if(missing_native_stereo_buffer_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing native b8 constant-buffer fixture")
endif()
set(missing_native_stereo_buffer_fixture
  "${VALIDATOR_WORK_DIR}/missing_native_stereo_buffer.cpp")
file(WRITE "${missing_native_stereo_buffer_fixture}"
  "${missing_native_stereo_buffer_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_native_stereo_buffer_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_stereo_buffer_validator_result
  OUTPUT_VARIABLE native_stereo_buffer_validator_output
  ERROR_VARIABLE native_stereo_buffer_validator_error)
string(FIND "${native_stereo_buffer_validator_error}"
  "pairedNativeStereoConstantBuffer"
  expected_native_stereo_buffer_rejection_at)
if(native_stereo_buffer_validator_result EQUAL 0 OR
   expected_native_stereo_buffer_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject removal of the paired native b8 constant buffer")
endif()

string(REPLACE
  "pairedNativeCameraConstantBuffer.Get()"
  "nullptr"
  missing_native_camera_buffer_source
  "${valid_source}")
if(missing_native_camera_buffer_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing native b12 constant-buffer fixture")
endif()
set(missing_native_camera_buffer_fixture
  "${VALIDATOR_WORK_DIR}/missing_native_camera_buffer.cpp")
file(WRITE "${missing_native_camera_buffer_fixture}"
  "${missing_native_camera_buffer_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_native_camera_buffer_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_camera_buffer_validator_result
  OUTPUT_VARIABLE native_camera_buffer_validator_output
  ERROR_VARIABLE native_camera_buffer_validator_error)
string(FIND "${native_camera_buffer_validator_error}"
  "pairedNativeCameraConstantBuffer"
  expected_native_camera_buffer_rejection_at)
if(native_camera_buffer_validator_result EQUAL 0 OR
   expected_native_camera_buffer_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject removal of the paired native b12 constant buffer")
endif()

string(REPLACE
  "SampleCmpLevelZero("
  "SampleLevel("
  missing_receiver_comparison_source
  "${valid_shader_source}")
if(missing_receiver_comparison_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the missing native comparison-sampling fixture")
endif()
set(missing_receiver_comparison_fixture
  "${VALIDATOR_WORK_DIR}/missing_receiver_depth_comparison.h")
file(WRITE "${missing_receiver_comparison_fixture}"
  "${missing_receiver_comparison_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${missing_receiver_comparison_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE receiver_validator_result
  OUTPUT_VARIABLE receiver_validator_output
  ERROR_VARIABLE receiver_validator_error)
string(FIND "${receiver_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_receiver_rejection_at)
if(receiver_validator_result EQUAL 0 OR
   expected_receiver_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject removal of native comparison sampling")
endif()

string(REPLACE
  "sampleIndex < 16u"
  "sampleIndex < 8u"
  reduced_native_filter_source
  "${valid_shader_source}")
if(reduced_native_filter_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the reduced native shadow-filter fixture")
endif()
set(reduced_native_filter_fixture
  "${VALIDATOR_WORK_DIR}/reduced_native_shadow_filter.h")
file(WRITE "${reduced_native_filter_fixture}"
  "${reduced_native_filter_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${reduced_native_filter_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_filter_validator_result
  OUTPUT_VARIABLE native_filter_validator_output
  ERROR_VARIABLE native_filter_validator_error)
string(FIND "${native_filter_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_native_filter_rejection_at)
if(native_filter_validator_result EQUAL 0 OR
   expected_native_filter_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject reducing the native 16-tap shadow filter")
endif()

string(REPLACE
  "pairedComparisonSampler.Get()"
  "nullptr"
  missing_comparison_sampler_source
  "${valid_source}")
if(missing_comparison_sampler_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing native comparison-sampler fixture")
endif()
set(missing_comparison_sampler_fixture
  "${VALIDATOR_WORK_DIR}/missing_native_comparison_sampler.cpp")
file(WRITE "${missing_comparison_sampler_fixture}"
  "${missing_comparison_sampler_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${missing_comparison_sampler_fixture}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${SHADER_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE comparison_sampler_validator_result
  OUTPUT_VARIABLE comparison_sampler_validator_output
  ERROR_VARIABLE comparison_sampler_validator_error)
string(FIND "${comparison_sampler_validator_error}"
  "pairedComparisonSampler.Get()"
  expected_comparison_sampler_rejection_at)
if(comparison_sampler_validator_result EQUAL 0 OR
   expected_comparison_sampler_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not reject removal of the paired native comparison sampler")
endif()

string(REPLACE
  "const uint shadowEye = eye;"
  "const uint shadowEye = 1u - eye;"
  swapped_shadow_source
  "${valid_shader_source}")
if(swapped_shadow_source STREQUAL valid_shader_source)
  message(FATAL_ERROR
    "Could not construct the swapped DFLight-eye fixture")
endif()
set(swapped_shadow_fixture
  "${VALIDATOR_WORK_DIR}/swapped_dflight_eye.h")
file(WRITE "${swapped_shadow_fixture}" "${swapped_shadow_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_STATE_GUARD_SOURCE=${GUARD_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SOURCE=${DIAGNOSTIC_SOURCE}"
    "-DSTEREO_DIAGNOSTIC_SHADER_SOURCE=${swapped_shadow_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE eye_order_validator_result
  OUTPUT_VARIABLE eye_order_validator_output
  ERROR_VARIABLE eye_order_validator_error)
string(FIND "${eye_order_validator_error}"
  "Stereo diagnostic shadow-sampling regression"
  expected_eye_order_rejection_at)
if(eye_order_validator_result EQUAL 0 OR
   expected_eye_order_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Stereo diagnostic validator did not specifically reject an inverted DFLight eye-order mapping")
endif()
