if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR
    "VALIDATOR must name VerifyShadowResourceDiagnostic.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR
    "SOURCE_UNDER_TEST must name ShadowResourceDiagnostic.cpp")
endif()
if(NOT DEFINED PATCH_SOURCE OR NOT EXISTS "${PATCH_SOURCE}")
  message(FATAL_ERROR "PATCH_SOURCE must name ExecutableCallPatch.cpp")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
string(REPLACE
  "runtime::callTargets("
  "removedExactCallTargetGate("
  invalid_source
  "${valid_source}")
if(invalid_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing shadow call-target fixture")
endif()

set(unsafe_fixture
  "${VALIDATOR_WORK_DIR}/missing_shadow_call_target_gate.cpp")
file(WRITE "${unsafe_fixture}" "${invalid_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  OUTPUT_VARIABLE validator_output
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "runtime::callTargets("
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the exact call-target gate")
endif()

string(REPLACE
  "observeDFLightPixelShaderResourceBinding("
  "removedDFLightPixelShaderResourceBinding("
  invalid_pixel_witness_source
  "${valid_source}")
if(invalid_pixel_witness_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing pixel-resource witness fixture")
endif()
set(unsafe_pixel_witness_fixture
  "${VALIDATOR_WORK_DIR}/missing_pixel_resource_witness.cpp")
file(WRITE "${unsafe_pixel_witness_fixture}"
  "${invalid_pixel_witness_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_pixel_witness_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE pixel_witness_validator_result
  OUTPUT_VARIABLE pixel_witness_validator_output
  ERROR_VARIABLE pixel_witness_validator_error)
string(FIND "${pixel_witness_validator_error}"
  "observeDFLightPixelShaderResourceBinding("
  expected_pixel_witness_rejection_at)
if(pixel_witness_validator_result EQUAL 0 OR
    expected_pixel_witness_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the pixel-resource witness")
endif()

string(REPLACE
  "pixelShaderSetResourcesVtableIndex = 8"
  "pixelShaderSetResourcesVtableIndex = 9"
  invalid_pixel_slot_source
  "${valid_source}")
if(invalid_pixel_slot_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong pixel-resource vtable-slot fixture")
endif()
set(unsafe_pixel_slot_fixture
  "${VALIDATOR_WORK_DIR}/wrong_pixel_resource_vtable_slot.cpp")
file(WRITE "${unsafe_pixel_slot_fixture}" "${invalid_pixel_slot_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_pixel_slot_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE pixel_slot_validator_result
  OUTPUT_VARIABLE pixel_slot_validator_output
  ERROR_VARIABLE pixel_slot_validator_error)
string(FIND "${pixel_slot_validator_error}"
  "pixelShaderSetResourcesVtableIndex = 8"
  expected_pixel_slot_rejection_at)
if(pixel_slot_validator_result EQUAL 0 OR
    expected_pixel_slot_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong pixel-resource vtable slot")
endif()

string(REPLACE
  "observeDFLightPixelShaderSamplerBinding("
  "removedDFLightPixelShaderSamplerBinding("
  invalid_sampler_witness_source
  "${valid_source}")
if(invalid_sampler_witness_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing pixel-sampler witness fixture")
endif()
set(unsafe_sampler_witness_fixture
  "${VALIDATOR_WORK_DIR}/missing_pixel_sampler_witness.cpp")
file(WRITE "${unsafe_sampler_witness_fixture}"
  "${invalid_sampler_witness_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_sampler_witness_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE sampler_witness_validator_result
  OUTPUT_VARIABLE sampler_witness_validator_output
  ERROR_VARIABLE sampler_witness_validator_error)
string(FIND "${sampler_witness_validator_error}"
  "observeDFLightPixelShaderSamplerBinding("
  expected_sampler_witness_rejection_at)
if(sampler_witness_validator_result EQUAL 0 OR
    expected_sampler_witness_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the pixel-sampler witness")
endif()

string(REPLACE
  "pixelShaderSetSamplersVtableIndex = 10"
  "pixelShaderSetSamplersVtableIndex = 9"
  invalid_sampler_slot_source
  "${valid_source}")
if(invalid_sampler_slot_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong pixel-sampler vtable-slot fixture")
endif()
set(unsafe_sampler_slot_fixture
  "${VALIDATOR_WORK_DIR}/wrong_pixel_sampler_vtable_slot.cpp")
file(WRITE "${unsafe_sampler_slot_fixture}" "${invalid_sampler_slot_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_sampler_slot_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE sampler_slot_validator_result
  OUTPUT_VARIABLE sampler_slot_validator_output
  ERROR_VARIABLE sampler_slot_validator_error)
string(FIND "${sampler_slot_validator_error}"
  "pixelShaderSetSamplersVtableIndex = 10"
  expected_sampler_slot_rejection_at)
if(sampler_slot_validator_result EQUAL 0 OR
    expected_sampler_slot_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong pixel-sampler vtable slot")
endif()

string(REPLACE
  "createPixelShaderVtableIndex = 15"
  "createPixelShaderVtableIndex = 16"
  invalid_create_shader_slot_source
  "${valid_source}")
if(invalid_create_shader_slot_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong CreatePixelShader vtable-slot fixture")
endif()
set(unsafe_create_shader_slot_fixture
  "${VALIDATOR_WORK_DIR}/wrong_create_pixel_shader_vtable_slot.cpp")
file(WRITE "${unsafe_create_shader_slot_fixture}"
  "${invalid_create_shader_slot_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_create_shader_slot_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE create_shader_slot_validator_result
  OUTPUT_VARIABLE create_shader_slot_validator_output
  ERROR_VARIABLE create_shader_slot_validator_error)
string(FIND "${create_shader_slot_validator_error}"
  "createPixelShaderVtableIndex = 15"
  expected_create_shader_slot_rejection_at)
if(create_shader_slot_validator_result EQUAL 0 OR
    expected_create_shader_slot_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong CreatePixelShader vtable slot")
endif()

string(REPLACE
  "drawIndexedVtableIndex = 12"
  "drawIndexedVtableIndex = 11"
  invalid_draw_indexed_slot_source
  "${valid_source}")
if(invalid_draw_indexed_slot_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong DrawIndexed vtable-slot fixture")
endif()
set(unsafe_draw_indexed_slot_fixture
  "${VALIDATOR_WORK_DIR}/wrong_draw_indexed_vtable_slot.cpp")
file(WRITE "${unsafe_draw_indexed_slot_fixture}"
  "${invalid_draw_indexed_slot_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_draw_indexed_slot_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE draw_indexed_slot_validator_result
  OUTPUT_VARIABLE draw_indexed_slot_validator_output
  ERROR_VARIABLE draw_indexed_slot_validator_error)
string(FIND "${draw_indexed_slot_validator_error}"
  "drawIndexedVtableIndex"
  expected_draw_indexed_slot_rejection_at)
if(draw_indexed_slot_validator_result EQUAL 0 OR
    expected_draw_indexed_slot_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong DrawIndexed vtable slot")
endif()

string(REPLACE
  "drawVtableIndex = 13"
  "drawVtableIndex = 14"
  invalid_draw_slot_source
  "${valid_source}")
if(invalid_draw_slot_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong Draw vtable-slot fixture")
endif()
set(unsafe_draw_slot_fixture
  "${VALIDATOR_WORK_DIR}/wrong_draw_vtable_slot.cpp")
file(WRITE "${unsafe_draw_slot_fixture}" "${invalid_draw_slot_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_draw_slot_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE draw_slot_validator_result
  OUTPUT_VARIABLE draw_slot_validator_output
  ERROR_VARIABLE draw_slot_validator_error)
string(FIND "${draw_slot_validator_error}"
  "drawVtableIndex"
  expected_draw_slot_rejection_at)
if(draw_slot_validator_result EQUAL 0 OR
    expected_draw_slot_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong Draw vtable slot")
endif()

foreach(slot_contract IN ITEMS
    "drawIndexedInstancedVtableIndex = 20|drawIndexedInstancedVtableIndex = 19|DrawIndexedInstanced"
    "drawInstancedVtableIndex = 21|drawInstancedVtableIndex = 22|DrawInstanced")
  string(REPLACE "|" ";" slot_contract_parts "${slot_contract}")
  list(GET slot_contract_parts 0 expected_slot)
  list(GET slot_contract_parts 1 invalid_slot)
  list(GET slot_contract_parts 2 method_name)
  string(REPLACE
    "${expected_slot}"
    "${invalid_slot}"
    invalid_instanced_slot_source
    "${valid_source}")
  if(invalid_instanced_slot_source STREQUAL valid_source)
    message(FATAL_ERROR
      "Could not construct the wrong ${method_name} vtable-slot fixture")
  endif()
  set(unsafe_instanced_slot_fixture
    "${VALIDATOR_WORK_DIR}/wrong_${method_name}_vtable_slot.cpp")
  file(WRITE "${unsafe_instanced_slot_fixture}"
    "${invalid_instanced_slot_source}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_instanced_slot_fixture}"
      "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE instanced_slot_validator_result
    OUTPUT_VARIABLE instanced_slot_validator_output
    ERROR_VARIABLE instanced_slot_validator_error)
  string(REGEX REPLACE " =.*" "" instanced_slot_contract_name
    "${expected_slot}")
  string(FIND "${instanced_slot_validator_error}"
    "${instanced_slot_contract_name}" expected_instanced_slot_rejection_at)
  if(instanced_slot_validator_result EQUAL 0 OR
      expected_instanced_slot_rejection_at EQUAL -1)
    message(FATAL_ERROR
      "Shadow-resource validator did not specifically reject the wrong ${method_name} vtable slot")
  endif()
endforeach()

string(REPLACE
  "observeDFLightPixelShaderBinding(context, shader);"
  "removedExactPixelShaderBindingWitness(context, shader);"
  invalid_shader_bind_witness_source
  "${valid_source}")
if(invalid_shader_bind_witness_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing exact pixel-shader binding fixture")
endif()

string(REPLACE
  "observeDFLightDrawCompletion("
  "removedDFLightDrawCompletion("
  invalid_draw_witness_source
  "${valid_source}")
if(invalid_draw_witness_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing post-draw DFLight witness fixture")
endif()
set(unsafe_draw_witness_fixture
  "${VALIDATOR_WORK_DIR}/missing_post_draw_dflight_witness.cpp")
file(WRITE "${unsafe_draw_witness_fixture}"
  "${invalid_draw_witness_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_draw_witness_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE draw_witness_validator_result
  OUTPUT_VARIABLE draw_witness_validator_output
  ERROR_VARIABLE draw_witness_validator_error)
string(FIND "${draw_witness_validator_error}"
  "observeDFLightDrawCompletion("
  expected_draw_witness_rejection_at)
if(draw_witness_validator_result EQUAL 0 OR
    expected_draw_witness_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not reject removal of the post-draw DFLight witness")
endif()
set(unsafe_shader_bind_witness_fixture
  "${VALIDATOR_WORK_DIR}/missing_exact_pixel_shader_binding.cpp")
file(WRITE "${unsafe_shader_bind_witness_fixture}"
  "${invalid_shader_bind_witness_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_shader_bind_witness_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE shader_bind_witness_validator_result
  OUTPUT_VARIABLE shader_bind_witness_validator_output
  ERROR_VARIABLE shader_bind_witness_validator_error)
string(FIND "${shader_bind_witness_validator_error}"
  "observeDFLightPixelShaderBinding("
  expected_shader_bind_witness_rejection_at)
if(shader_bind_witness_validator_result EQUAL 0 OR
    expected_shader_bind_witness_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not reject removal of the exact pixel-shader binding witness")
endif()

string(REPLACE
  "captureMinHookPatchIdentity"
  "removedMinHookPatchIdentity"
  invalid_detour_source
  "${valid_source}")
if(invalid_detour_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing output-merger ownership fixture")
endif()

set(unsafe_detour_fixture
  "${VALIDATOR_WORK_DIR}/missing_output_merger_ownership_gate.cpp")
file(WRITE "${unsafe_detour_fixture}" "${invalid_detour_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_detour_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE detour_validator_result
  OUTPUT_VARIABLE detour_validator_output
  ERROR_VARIABLE detour_validator_error)
string(FIND "${detour_validator_error}"
  "captureMinHookPatchIdentity"
  expected_detour_rejection_at)
if(detour_validator_result EQUAL 0 OR
    expected_detour_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the MinHook ownership gate")
endif()

string(REPLACE
  "device->CreateDeferredContext("
  "removedDeferredContextCoverage("
  invalid_deferred_source
  "${valid_source}")
if(invalid_deferred_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing deferred-context coverage fixture")
endif()

set(unsafe_deferred_fixture
  "${VALIDATOR_WORK_DIR}/missing_deferred_context_coverage.cpp")
file(WRITE "${unsafe_deferred_fixture}" "${invalid_deferred_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_deferred_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE deferred_validator_result
  OUTPUT_VARIABLE deferred_validator_output
  ERROR_VARIABLE deferred_validator_error)
string(FIND "${deferred_validator_error}"
  "CreateDeferredContext("
  expected_deferred_rejection_at)
if(deferred_validator_result EQUAL 0 OR
    expected_deferred_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of deferred-context coverage")
endif()

string(REPLACE
  "rearmCaptureForLateDirectionalShadow();"
  "removedLateProducerRearm();"
  invalid_rearm_source
  "${valid_source}")
if(invalid_rearm_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing late-producer rearm fixture")
endif()

set(unsafe_rearm_fixture
  "${VALIDATOR_WORK_DIR}/missing_late_producer_rearm.cpp")
file(WRITE "${unsafe_rearm_fixture}" "${invalid_rearm_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_rearm_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE rearm_validator_result
  OUTPUT_VARIABLE rearm_validator_output
  ERROR_VARIABLE rearm_validator_error)
string(FIND "${rearm_validator_error}"
  "rearmCaptureForLateDirectionalShadow();"
  expected_rearm_rejection_at)
if(rearm_validator_result EQUAL 0 OR
    expected_rearm_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of late-producer rearm")
endif()

string(REPLACE
  "executorDispatchVtableOffset = 0x160"
  "executorDispatchVtableOffset = 0x168"
  invalid_executor_source
  "${valid_source}")
if(invalid_executor_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong executor-dispatch offset fixture")
endif()

set(unsafe_executor_fixture
  "${VALIDATOR_WORK_DIR}/wrong_executor_dispatch_offset.cpp")
file(WRITE "${unsafe_executor_fixture}" "${invalid_executor_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_executor_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE executor_validator_result
  OUTPUT_VARIABLE executor_validator_output
  ERROR_VARIABLE executor_validator_error)
string(FIND "${executor_validator_error}"
  "executorDispatchVtableOffset = 0x160"
  expected_executor_rejection_at)
if(executor_validator_result EQUAL 0 OR
    expected_executor_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong executor-dispatch offset")
endif()

string(REPLACE
  "cascadeSplitDistanceOffset = 0x240"
  "cascadeSplitDistanceOffset = 0x244"
  invalid_split_source
  "${valid_source}")
if(invalid_split_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong cascade-split offset fixture")
endif()

set(unsafe_split_fixture
  "${VALIDATOR_WORK_DIR}/wrong_cascade_split_offset.cpp")
file(WRITE "${unsafe_split_fixture}" "${invalid_split_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_split_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE split_validator_result
  OUTPUT_VARIABLE split_validator_output
  ERROR_VARIABLE split_validator_error)
string(FIND "${split_validator_error}"
  "cascadeSplitDistanceOffset"
  expected_split_rejection_at)
if(split_validator_result EQUAL 0 OR
    expected_split_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong cascade-split offset")
endif()

string(REPLACE
  "cascadeCameraTransformOffset = 0x30"
  "cascadeCameraTransformOffset = 0x38"
  invalid_camera_transform_source
  "${valid_source}")
if(invalid_camera_transform_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong cascade-camera transform offset fixture")
endif()

set(unsafe_camera_transform_fixture
  "${VALIDATOR_WORK_DIR}/wrong_cascade_camera_transform_offset.cpp")
file(WRITE
  "${unsafe_camera_transform_fixture}"
  "${invalid_camera_transform_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_camera_transform_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE camera_transform_validator_result
  OUTPUT_VARIABLE camera_transform_validator_output
  ERROR_VARIABLE camera_transform_validator_error)
string(FIND "${camera_transform_validator_error}"
  "cascadeCameraTransformOffset"
  expected_camera_transform_rejection_at)
if(camera_transform_validator_result EQUAL 0 OR
    expected_camera_transform_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong cascade-camera transform offset")
endif()

string(REPLACE
  "cascadeBoundsWriteIdentity"
  "removedCascadeBoundsWriteIdentity"
  invalid_bounds_identity_source
  "${valid_source}")
if(invalid_bounds_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing cascade-bounds identity fixture")
endif()

set(unsafe_bounds_identity_fixture
  "${VALIDATOR_WORK_DIR}/missing_cascade_bounds_identity.cpp")
file(WRITE
  "${unsafe_bounds_identity_fixture}"
  "${invalid_bounds_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_bounds_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE bounds_identity_validator_result
  OUTPUT_VARIABLE bounds_identity_validator_output
  ERROR_VARIABLE bounds_identity_validator_error)
string(FIND "${bounds_identity_validator_error}"
  "cascadeBoundsWriteIdentity"
  expected_bounds_identity_rejection_at)
if(bounds_identity_validator_result EQUAL 0 OR
    expected_bounds_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the cascade-bounds identity")
endif()

string(REPLACE
  "cascadeNativeProjectionOffset = 0x00"
  "cascadeNativeProjectionOffset = 0x10"
  invalid_native_projection_offset_source
  "${valid_source}")
if(invalid_native_projection_offset_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong native-projection offset fixture")
endif()
set(unsafe_native_projection_offset_fixture
  "${VALIDATOR_WORK_DIR}/wrong_native_projection_offset.cpp")
file(WRITE
  "${unsafe_native_projection_offset_fixture}"
  "${invalid_native_projection_offset_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_native_projection_offset_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE native_projection_offset_validator_result
  OUTPUT_VARIABLE native_projection_offset_validator_output
  ERROR_VARIABLE native_projection_offset_validator_error)
string(FIND "${native_projection_offset_validator_error}"
  "cascadeNativeProjectionOffset = 0x00"
  expected_native_projection_offset_rejection_at)
if(native_projection_offset_validator_result EQUAL 0 OR
    expected_native_projection_offset_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong native-projection offset")
endif()

string(REPLACE
  "cascadeProjectionBasisOffset = 0x70"
  "cascadeProjectionBasisOffset = 0x60"
  invalid_projection_basis_offset_source
  "${valid_source}")
if(invalid_projection_basis_offset_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong projection-basis offset fixture")
endif()
set(unsafe_projection_basis_offset_fixture
  "${VALIDATOR_WORK_DIR}/wrong_projection_basis_offset.cpp")
file(WRITE "${unsafe_projection_basis_offset_fixture}"
  "${invalid_projection_basis_offset_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_projection_basis_offset_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_basis_offset_validator_result
  ERROR_VARIABLE projection_basis_offset_validator_error)
string(FIND "${projection_basis_offset_validator_error}"
  "cascadeProjectionBasisOffset = 0x70"
  expected_projection_basis_offset_rejection_at)
if(projection_basis_offset_validator_result EQUAL 0 OR
    expected_projection_basis_offset_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong projection-basis offset")
endif()

string(REPLACE
  "cascadeProjectionPositionOffset = 0xA0"
  "cascadeProjectionPositionOffset = 0x90"
  invalid_projection_position_offset_source
  "${valid_source}")
if(invalid_projection_position_offset_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the wrong projection-position offset fixture")
endif()
set(unsafe_projection_position_offset_fixture
  "${VALIDATOR_WORK_DIR}/wrong_projection_position_offset.cpp")
file(WRITE "${unsafe_projection_position_offset_fixture}"
  "${invalid_projection_position_offset_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_projection_position_offset_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_position_offset_validator_result
  ERROR_VARIABLE projection_position_offset_validator_error)
string(FIND "${projection_position_offset_validator_error}"
  "cascadeProjectionPositionOffset = 0xA0"
  expected_projection_position_offset_rejection_at)
if(projection_position_offset_validator_result EQUAL 0 OR
    expected_projection_position_offset_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject the wrong projection-position offset")
endif()

string(REPLACE
  "cascadeProjectionBasisReadIdentity"
  "removedCascadeProjectionBasisReadIdentity"
  invalid_projection_basis_identity_source
  "${valid_source}")
if(invalid_projection_basis_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing projection-basis identity fixture")
endif()
set(unsafe_projection_basis_identity_fixture
  "${VALIDATOR_WORK_DIR}/missing_projection_basis_identity.cpp")
file(WRITE "${unsafe_projection_basis_identity_fixture}"
  "${invalid_projection_basis_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_projection_basis_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_basis_identity_validator_result
  ERROR_VARIABLE projection_basis_identity_validator_error)
string(FIND "${projection_basis_identity_validator_error}"
  "cascadeProjectionBasisReadIdentity"
  expected_projection_basis_identity_rejection_at)
if(projection_basis_identity_validator_result EQUAL 0 OR
    expected_projection_basis_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the projection-basis identity")
endif()

string(REPLACE
  "cascadeProjectionPositionReadIdentity"
  "removedCascadeProjectionPositionReadIdentity"
  invalid_projection_position_identity_source
  "${valid_source}")
if(invalid_projection_position_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing projection-position identity fixture")
endif()
set(unsafe_projection_position_identity_fixture
  "${VALIDATOR_WORK_DIR}/missing_projection_position_identity.cpp")
file(WRITE "${unsafe_projection_position_identity_fixture}"
  "${invalid_projection_position_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_projection_position_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_position_identity_validator_result
  ERROR_VARIABLE projection_position_identity_validator_error)
string(FIND "${projection_position_identity_validator_error}"
  "cascadeProjectionPositionReadIdentity"
  expected_projection_position_identity_rejection_at)
if(projection_position_identity_validator_result EQUAL 0 OR
    expected_projection_position_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the projection-position identity")
endif()

string(REPLACE
  "captureCompletedCascadeProjection("
  "removedCompletedCascadeProjectionCapture("
  invalid_completed_projection_capture_source
  "${valid_source}")
if(invalid_completed_projection_capture_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing completed-projection capture fixture")
endif()
set(unsafe_completed_projection_capture_fixture
  "${VALIDATOR_WORK_DIR}/missing_completed_projection_capture.cpp")
file(WRITE "${unsafe_completed_projection_capture_fixture}"
  "${invalid_completed_projection_capture_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_completed_projection_capture_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE completed_projection_capture_validator_result
  OUTPUT_VARIABLE completed_projection_capture_validator_output
  ERROR_VARIABLE completed_projection_capture_validator_error)
string(FIND "${completed_projection_capture_validator_error}"
  "captureCompletedCascadeProjection("
  expected_completed_projection_capture_rejection_at)
if(completed_projection_capture_validator_result EQUAL 0 OR
    expected_completed_projection_capture_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the completed-projection capture")
endif()

string(REPLACE
  "dflightProjectionAfter.captureId"
  "removedSynchronizedDFLightCaptureId"
  invalid_synchronized_dflight_projection_source
  "${valid_source}")
if(invalid_synchronized_dflight_projection_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing synchronized DFLight projection fixture")
endif()
set(unsafe_synchronized_dflight_projection_fixture
  "${VALIDATOR_WORK_DIR}/missing_synchronized_dflight_projection.cpp")
file(WRITE "${unsafe_synchronized_dflight_projection_fixture}"
  "${invalid_synchronized_dflight_projection_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_synchronized_dflight_projection_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE synchronized_dflight_projection_validator_result
  ERROR_VARIABLE synchronized_dflight_projection_validator_error)
string(FIND "${synchronized_dflight_projection_validator_error}"
  "dflightProjectionAfter.captureId"
  expected_synchronized_dflight_projection_rejection_at)
if(synchronized_dflight_projection_validator_result EQUAL 0 OR
    expected_synchronized_dflight_projection_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of synchronized DFLight projection evidence")
endif()

string(REPLACE
  "compareDFLightProjectionReconstruction("
  "removedDFLightProjectionReconstructionComparator("
  invalid_dflight_projection_comparator_source
  "${valid_source}")
if(invalid_dflight_projection_comparator_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing DFLight projection comparator fixture")
endif()
set(unsafe_dflight_projection_comparator_fixture
  "${VALIDATOR_WORK_DIR}/missing_dflight_projection_comparator.cpp")
file(WRITE "${unsafe_dflight_projection_comparator_fixture}"
  "${invalid_dflight_projection_comparator_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_dflight_projection_comparator_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE dflight_projection_comparator_validator_result
  ERROR_VARIABLE dflight_projection_comparator_validator_error)
string(FIND "${dflight_projection_comparator_validator_error}"
  "compareDFLightProjectionReconstruction("
  expected_dflight_projection_comparator_rejection_at)
if(dflight_projection_comparator_validator_result EQUAL 0 OR
    expected_dflight_projection_comparator_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the DFLight projection comparator")
endif()

string(REPLACE
  "isPopulatedNativeProjection("
  "removedPopulatedNativeProjectionValidation("
  invalid_projection_population_validator_source
  "${valid_source}")
if(invalid_projection_population_validator_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing projection-population validator fixture")
endif()
set(unsafe_projection_population_validator_fixture
  "${VALIDATOR_WORK_DIR}/missing_projection_population_validator.cpp")
file(WRITE "${unsafe_projection_population_validator_fixture}"
  "${invalid_projection_population_validator_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_projection_population_validator_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_population_validator_result
  ERROR_VARIABLE projection_population_validator_error)
string(FIND "${projection_population_validator_error}"
  "isPopulatedNativeProjection("
  expected_projection_population_validator_rejection_at)
if(projection_population_validator_result EQUAL 0 OR
    expected_projection_population_validator_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the projection-population validator")
endif()

string(REPLACE
  "cascadeProjectionStoreIdentity"
  "removedCascadeProjectionStoreIdentity"
  invalid_projection_store_identity_source
  "${valid_source}")
if(invalid_projection_store_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing projection-store identity fixture")
endif()
set(unsafe_projection_store_identity_fixture
  "${VALIDATOR_WORK_DIR}/missing_projection_store_identity.cpp")
file(WRITE
  "${unsafe_projection_store_identity_fixture}"
  "${invalid_projection_store_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_projection_store_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_store_identity_validator_result
  OUTPUT_VARIABLE projection_store_identity_validator_output
  ERROR_VARIABLE projection_store_identity_validator_error)
string(FIND "${projection_store_identity_validator_error}"
  "cascadeProjectionStoreIdentity"
  expected_projection_store_identity_rejection_at)
if(projection_store_identity_validator_result EQUAL 0 OR
    expected_projection_store_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the projection-store identity")
endif()

string(REPLACE
  "cascadeProjectionBuilderCallIdentity"
  "removedCascadeProjectionBuilderCallIdentity"
  invalid_projection_builder_identity_source
  "${valid_source}")
if(invalid_projection_builder_identity_source STREQUAL valid_source)
  message(FATAL_ERROR
    "Could not construct the missing projection-builder identity fixture")
endif()
set(unsafe_projection_builder_identity_fixture
  "${VALIDATOR_WORK_DIR}/missing_projection_builder_identity.cpp")
file(WRITE
  "${unsafe_projection_builder_identity_fixture}"
  "${invalid_projection_builder_identity_source}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DSHADOW_RESOURCE_DIAGNOSTIC_SOURCE=${unsafe_projection_builder_identity_fixture}"
    "-DEXECUTABLE_CALL_PATCH_SOURCE=${PATCH_SOURCE}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE projection_builder_identity_validator_result
  OUTPUT_VARIABLE projection_builder_identity_validator_output
  ERROR_VARIABLE projection_builder_identity_validator_error)
string(FIND "${projection_builder_identity_validator_error}"
  "cascadeProjectionBuilderCallIdentity"
  expected_projection_builder_identity_rejection_at)
if(projection_builder_identity_validator_result EQUAL 0 OR
    expected_projection_builder_identity_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "Shadow-resource validator did not specifically reject removal of the projection-builder identity")
endif()
