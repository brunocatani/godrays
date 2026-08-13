if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyGfsdkResourceProbe.cmake")
endif()
foreach(variable IN ITEMS
    SOURCE_UNDER_TEST
    HEADER_UNDER_TEST
    COMPOSITOR_UNDER_TEST
    LOADER_UNDER_TEST)
  if(NOT DEFINED ${variable} OR NOT EXISTS "${${variable}}")
    message(FATAL_ERROR "${variable} must name an existing source")
  endif()
endforeach()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
file(READ "${HEADER_UNDER_TEST}" valid_header)
file(READ "${COMPOSITOR_UNDER_TEST}" valid_compositor)
file(READ "${LOADER_UNDER_TEST}" valid_loader)

function(expect_resource_probe_rejection fixture_name source expected_text)
  set(source_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(header_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  set(compositor_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_compositor.cpp")
  set(loader_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}_loader.cpp")
  file(WRITE "${source_fixture}" "${source}")
  file(WRITE "${header_fixture}" "${valid_header}")
  file(WRITE "${compositor_fixture}" "${valid_compositor}")
  file(WRITE "${loader_fixture}" "${valid_loader}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_RESOURCE_PROBE_SOURCE=${source_fixture}"
      "-DGFSDK_RESOURCE_PROBE_HEADER=${header_fixture}"
      "-DSTEREO_DIAGNOSTIC_SOURCE=${compositor_fixture}"
      "-DLOADER_SOURCE=${loader_fixture}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK resource probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

string(REPLACE
  "probeBufferSize = 1u"
  "probeBufferSize = 2u"
  wrong_buffer_source
  "${valid_source}")
expect_resource_probe_rejection(
  "wrong_begin_buffer"
  "${wrong_buffer_source}"
  "probeBufferSize = 1u")

string(REPLACE
  "internalDepth->GetResource(&rawResource)"
  "internalDepth->AddRef(); internalDepth->GetResource(&rawResource)"
  retained_borrowed_depth_source
  "${valid_source}")
expect_resource_probe_rejection(
  "retained_borrowed_depth"
  "${retained_borrowed_depth_source}"
  "internalDepth->AddRef(")

string(REPLACE
  "ScopedContextState isolatedState("
  "RemovedContextState isolatedState("
  missing_state_isolation_source
  "${valid_source}")
expect_resource_probe_rejection(
  "missing_state_isolation"
  "${missing_state_isolation_source}"
  "ScopedContextState isolatedState(")

set(render_call_source "${valid_source}\n// .renderVolume(")
expect_resource_probe_rejection(
  "render_volume_added"
  "${render_call_source}"
  ".renderVolume(")
