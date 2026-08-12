if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyGfsdkContextProbe.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR "SOURCE_UNDER_TEST must name GfsdkContextProbe.cpp")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)

function(expect_gfsdk_rejection fixture_name source expected_text)
  set(fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  file(WRITE "${fixture}" "${source}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_CONTEXT_PROBE_SOURCE=${fixture}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK context probe validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

string(REPLACE
  "const auto secondOpenStatus = openDx("
  "const auto secondOpenStatus = removedSecondOpen("
  missing_second_context_source
  "${valid_source}")
expect_gfsdk_rejection(
  "missing_second_context"
  "${missing_second_context_source}"
  "secondOpenStatus = openDx")

string(REPLACE
  "firstContext == secondContext"
  "false"
  missing_alias_gate_source
  "${valid_source}")
expect_gfsdk_rejection(
  "missing_context_alias_gate"
  "${missing_alias_gate_source}"
  "firstContext == secondContext")

set(rendering_entry_source
  "${valid_source}\n// GFSDK_GodraysLib_BeginAccumulation")
expect_gfsdk_rejection(
  "rendering_entry_added"
  "${rendering_entry_source}"
  "GFSDK_GodraysLib_BeginAccumulation")
