if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR
    "VALIDATOR must name VerifySunbeamsAvailabilityGate.cmake")
endif()
foreach(variable IN ITEMS
    SOURCE_UNDER_TEST
    HEADER_UNDER_TEST
    POLICY_SOURCE
    POLICY_HEADER
    LOADER_UNDER_TEST
    VALIDATOR_WORK_DIR)
  if(NOT DEFINED ${variable})
    message(FATAL_ERROR "${variable} is required")
  endif()
endforeach()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
file(READ "${SOURCE_UNDER_TEST}" original_source)

function(expect_source_rejection name needle)
  string(REPLACE "${needle}" "validator_removed_token" mutated
    "${original_source}")
  if(mutated STREQUAL original_source)
    message(FATAL_ERROR
      "Sunbeams validator fixture '${name}' could not find '${needle}'")
  endif()
  set(fixture "${VALIDATOR_WORK_DIR}/sunbeams_${name}.cpp")
  file(WRITE "${fixture}" "${mutated}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DSUNBEAMS_GATE_SOURCE=${fixture}"
      "-DSUNBEAMS_GATE_HEADER=${HEADER_UNDER_TEST}"
      "-DSUNBEAMS_POLICY_SOURCE=${POLICY_SOURCE}"
      "-DSUNBEAMS_POLICY_HEADER=${POLICY_HEADER}"
      "-DLOADER_SOURCE=${LOADER_UNDER_TEST}"
      -P "${VALIDATOR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  if(result EQUAL 0)
    message(FATAL_ERROR
      "Sunbeams availability validator accepted forbidden fixture '${name}'")
  endif()
endfunction()

expect_source_rejection("setting_record" "sunbeamsSettingRecordRva = 0x037C76E8")
expect_source_rejection("setting_name" "sunbeamsSettingNameRva = 0x02D7A3C0")
expect_source_rejection("availability" "sunbeamsAvailabilityRva = 0x0689AC94")
expect_source_rejection("consumer" "sunbeamsConsumerRva = 0x0288D156")
expect_source_rejection("consumer_opcode" "compareRip{ 0x80, 0x3D }")
expect_source_rejection("setting_restore" "originalSettingValue_ = record[8] != 0")
expect_source_rejection("availability_restore" "originalAvailabilityValue_ = *availability != 0")
expect_source_rejection("requested_policy" "activePolicy_.enabled")
expect_source_rejection("diagnostic_policy" "activePolicy_.stereoDiagnosticOverlay")
expect_source_rejection("config_location" "L\"FO4VRGodrays.ini\"")
