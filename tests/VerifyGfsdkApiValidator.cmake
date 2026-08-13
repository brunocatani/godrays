if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyGfsdkApi.cmake")
endif()
if(NOT DEFINED SOURCE_UNDER_TEST OR NOT EXISTS "${SOURCE_UNDER_TEST}")
  message(FATAL_ERROR "SOURCE_UNDER_TEST must name GfsdkApi.cpp")
endif()
if(NOT DEFINED HEADER_UNDER_TEST OR NOT EXISTS "${HEADER_UNDER_TEST}")
  message(FATAL_ERROR "HEADER_UNDER_TEST must name GfsdkApi.h")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" valid_source)
file(READ "${HEADER_UNDER_TEST}" valid_header)

function(expect_api_rejection fixture_name source header expected_text)
  set(source_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.cpp")
  set(header_fixture "${VALIDATOR_WORK_DIR}/${fixture_name}.h")
  file(WRITE "${source_fixture}" "${source}")
  file(WRITE "${header_fixture}" "${header}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DGFSDK_API_SOURCE=${source_fixture}"
      "-DGFSDK_API_HEADER=${header_fixture}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  string(FIND "${error}" "${expected_text}" expected_at)
  if(result EQUAL 0 OR expected_at EQUAL -1)
    message(FATAL_ERROR
      "GFSDK API validator did not specifically reject ${fixture_name}")
  endif()
endfunction()

string(REPLACE
  "gfsdkExpectedLibraryVersion = 0x00010002"
  "gfsdkExpectedLibraryVersion = 0x00010003"
  wrong_version_header
  "${valid_header}")
expect_api_rejection(
  "wrong_library_version"
  "${valid_source}"
  "${wrong_version_header}"
  "gfsdkExpectedLibraryVersion = 0x00010002")

string(REPLACE
  "GFSDK_GodraysLib_BeginAccumulation"
  "GFSDK_GodraysLib_RemovedBegin"
  missing_begin_source
  "${valid_source}")
expect_api_rejection(
  "missing_begin_export"
  "${missing_begin_source}"
  "${valid_header}"
  "GFSDK_GodraysLib_BeginAccumulation")

string(REPLACE
  "getVersion && openDx && close && beginAccumulation"
  "getVersion && openDx && close"
  incomplete_gate_source
  "${valid_source}")
expect_api_rejection(
  "incomplete_export_gate"
  "${incomplete_gate_source}"
  "${valid_header}"
  "completeness gate")
