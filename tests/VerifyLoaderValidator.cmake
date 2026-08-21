if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyFo4VrLoader.cmake")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")

set(query_contract [=[
bool F4SEPlugin_Query(const Query* a_f4se) {
  a_f4se->IsEditor();
  REL::Module::IsVR();
  const auto requiredRuntime = F4SE::RUNTIME_1_10_138;
  a_f4se->RuntimeVersion() < requiredRuntime;
  const auto executableVersion = REL::Module::get().version();
  executableVersion != F4SE::RUNTIME_VR_1_2_72;
]=])
set(load_contract [=[
}
bool F4SEPlugin_Load() {
  F4SE::Init(a_f4se, false);
  initializeGodraysDataDiagnostic();
  initializeStereoCameraReader();
  startSunbeamsAvailabilityGate();
  restoreSunbeamsAvailabilityGate();
  refreshSunbeamsAvailabilityGate();
  installEarlyD3D11Bootstrap();
  F4SE::AllocTrampoline(256);
  installSunbeamsWorldFix();
  setSunbeamsStereoFixEnabled();
  installStereoSubmissionHooks();
  installDepthResourceDiagnostic();
  installShadowResourceDiagnostic();
  installDFLightShadowDiagnostic();
  prepareShadowResourceDiagnostic();
  "GFSDK runtime execution is disabled";
  RegisterListener(onF4SEMessage);
  listenerRegistered || ownsD3D11CreationImport();
  ownsD3D11CreationImport();
  ownsSunbeamsWorldFixHook();
  ownsStereoSubmissionHooks();
  ownsDepthResourceDiagnosticHook();
  ownsShadowResourceDiagnosticHooks();
  ownsDFLightShadowDiagnosticHook();
}
]=])

function(expect_validator_rejection name query_body)
  set(fixture "${VALIDATOR_WORK_DIR}/${name}.cpp")
  file(WRITE "${fixture}"
    "${query_contract}${query_body}${load_contract}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DLOADER_SOURCE=${fixture}" -P "${VALIDATOR}"
    RESULT_VARIABLE validator_result
    OUTPUT_VARIABLE validator_output
    ERROR_VARIABLE validator_error)
  if(validator_result EQUAL 0)
    message(FATAL_ERROR
      "Loader validator accepted forbidden fixture '${name}'")
  endif()
endfunction()

expect_validator_rejection(
  "runtime_left_executable_right"
  "a_f4se->RuntimeVersion() == F4SE::RUNTIME_VR_1_2_72;\n")
expect_validator_rejection(
  "executable_left_runtime_right"
  "F4SE::RUNTIME_LATEST_VR != a_f4se->RuntimeVersion();\n")

set(boundary_fixture "${VALIDATOR_WORK_DIR}/query_boundary.cpp")
file(WRITE "${boundary_fixture}" [=[
bool F4SEPlugin_Query(const Query* a_f4se) {
  const auto requiredRuntime = F4SE::RUNTIME_1_10_138;
  a_f4se->RuntimeVersion() < requiredRuntime;
  const auto executableVersion = REL::Module::get().version();
  executableVersion != F4SE::RUNTIME_VR_1_2_72;
}
bool F4SEPlugin_Load() {
  a_f4se->IsEditor();
  REL::Module::IsVR();
  F4SE::Init(a_f4se, false);
  initializeGodraysDataDiagnostic();
  initializeStereoCameraReader();
  startSunbeamsAvailabilityGate();
  restoreSunbeamsAvailabilityGate();
  refreshSunbeamsAvailabilityGate();
  installEarlyD3D11Bootstrap();
  F4SE::AllocTrampoline(256);
  installSunbeamsWorldFix();
  setSunbeamsStereoFixEnabled();
  installStereoSubmissionHooks();
  installDepthResourceDiagnostic();
  installShadowResourceDiagnostic();
  installDFLightShadowDiagnostic();
  prepareShadowResourceDiagnostic();
  "GFSDK runtime execution is disabled";
  RegisterListener(onF4SEMessage);
  listenerRegistered || ownsD3D11CreationImport();
  ownsD3D11CreationImport();
  ownsSunbeamsWorldFixHook();
  ownsStereoSubmissionHooks();
  ownsDepthResourceDiagnosticHook();
  ownsShadowResourceDiagnosticHooks();
  ownsDFLightShadowDiagnosticHook();
}
]=])
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DLOADER_SOURCE=${boundary_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE boundary_result
  OUTPUT_VARIABLE boundary_output
  ERROR_VARIABLE boundary_error)
if(boundary_result EQUAL 0)
  message(FATAL_ERROR
    "Loader validator accepted Query tokens hidden in the Load boundary")
endif()

set(listener_order_fixture "${VALIDATOR_WORK_DIR}/listener_order.cpp")
file(WRITE "${listener_order_fixture}" [=[
bool F4SEPlugin_Query(const Query* a_f4se) {
  a_f4se->IsEditor();
  REL::Module::IsVR();
  const auto requiredRuntime = F4SE::RUNTIME_1_10_138;
  a_f4se->RuntimeVersion() < requiredRuntime;
  const auto executableVersion = REL::Module::get().version();
  executableVersion != F4SE::RUNTIME_VR_1_2_72;
}
bool F4SEPlugin_Load() {
  RegisterListener(onF4SEMessage);
  F4SE::Init(a_f4se, false);
  initializeGodraysDataDiagnostic();
  initializeStereoCameraReader();
  startSunbeamsAvailabilityGate();
  restoreSunbeamsAvailabilityGate();
  refreshSunbeamsAvailabilityGate();
  installEarlyD3D11Bootstrap();
  F4SE::AllocTrampoline(256);
  installSunbeamsWorldFix();
  setSunbeamsStereoFixEnabled();
  installStereoSubmissionHooks();
  installDepthResourceDiagnostic();
  installShadowResourceDiagnostic();
  installDFLightShadowDiagnostic();
  prepareShadowResourceDiagnostic();
  "GFSDK runtime execution is disabled";
  listenerRegistered || ownsD3D11CreationImport();
  ownsD3D11CreationImport();
  ownsSunbeamsWorldFixHook();
  ownsStereoSubmissionHooks();
  ownsDepthResourceDiagnosticHook();
  ownsShadowResourceDiagnosticHooks();
  ownsDFLightShadowDiagnosticHook();
}
]=])
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DLOADER_SOURCE=${listener_order_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE listener_order_result
  OUTPUT_VARIABLE listener_order_output
  ERROR_VARIABLE listener_order_error)
if(listener_order_result EQUAL 0)
  message(FATAL_ERROR
    "Loader validator accepted listener registration before bootstrap ownership")
endif()

string(REPLACE
  "  startSunbeamsAvailabilityGate();\n  restoreSunbeamsAvailabilityGate();\n  refreshSunbeamsAvailabilityGate();\n  installEarlyD3D11Bootstrap();"
  "  installEarlyD3D11Bootstrap();\n  startSunbeamsAvailabilityGate();\n  restoreSunbeamsAvailabilityGate();\n  refreshSunbeamsAvailabilityGate();"
  sunbeams_order_contract
  "${load_contract}")
set(sunbeams_order_fixture
  "${VALIDATOR_WORK_DIR}/sunbeams_order.cpp")
file(WRITE "${sunbeams_order_fixture}"
  "${query_contract}${sunbeams_order_contract}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DLOADER_SOURCE=${sunbeams_order_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE sunbeams_order_result
  OUTPUT_VARIABLE sunbeams_order_output
  ERROR_VARIABLE sunbeams_order_error)
if(sunbeams_order_result EQUAL 0)
  message(FATAL_ERROR
    "Loader validator accepted sunbeams gate ownership after renderer interception")
endif()

string(REPLACE
  "  \"GFSDK runtime execution is disabled\";"
  "  \"GFSDK runtime execution is disabled\";\n  stageGfsdkDirectionalPassInputs();"
  forbidden_pass_stage_contract
  "${load_contract}")
set(forbidden_pass_stage_fixture
  "${VALIDATOR_WORK_DIR}/forbidden_pass_stage.cpp")
file(WRITE "${forbidden_pass_stage_fixture}"
  "${query_contract}${forbidden_pass_stage_contract}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DLOADER_SOURCE=${forbidden_pass_stage_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE forbidden_pass_stage_result
  OUTPUT_VARIABLE forbidden_pass_stage_output
  ERROR_VARIABLE forbidden_pass_stage_error)
string(FIND "${forbidden_pass_stage_error}"
  "stageGfsdkDirectionalPassInputs(" forbidden_pass_stage_error_at)
if(forbidden_pass_stage_result EQUAL 0 OR
    forbidden_pass_stage_error_at EQUAL -1)
  message(FATAL_ERROR
    "Loader validator did not specifically reject forbidden GFSDK pass staging")
endif()
