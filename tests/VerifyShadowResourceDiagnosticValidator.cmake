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
