if(NOT DEFINED VALIDATOR OR NOT EXISTS "${VALIDATOR}")
  message(FATAL_ERROR "VALIDATOR must name VerifyD3D11Bootstrap.cmake")
endif()
if(NOT DEFINED VALIDATOR_WORK_DIR)
  message(FATAL_ERROR "VALIDATOR_WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${VALIDATOR_WORK_DIR}")
set(unsafe_fixture
  "${VALIDATOR_WORK_DIR}/unsafe_read_only_iat_reader.cpp")
file(WRITE "${unsafe_fixture}" [=[
// Required bootstrap contract vocabulary for this negative fixture:
// D3D11CreateDeviceAndSwapChain findMainModuleImport
// IMAGE_DIRECTORY_ENTRY_IMPORT GetModuleHandleW(L"d3d11.dll")
// GetProcAddress currentImport != exportedFunction ReadProcessMemory
// VirtualProtect FlushInstructionCache captureDevice
// #include "render/ShadowResourceDiagnostic.h"
// prepareShadowResourceDiagnostic()
// Shader creation begins immediately after this creation call
// deviceCreationImportCell importProtectionRestored
[[nodiscard]] void* readPointerCell(PointerCell cell) noexcept
{
  ReadProcessMemory(process, cell, output, size, bytesRead);
  return InterlockedCompareExchangePointer(cell, nullptr, nullptr);
}
[[nodiscard]] bool isExecutableAddress(const void* address) noexcept
{
  return address != nullptr;
}
]=])

execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_BOOTSTRAP_SOURCE=${unsafe_fixture}"
    -P "${VALIDATOR}"
  RESULT_VARIABLE validator_result
  OUTPUT_VARIABLE validator_output
  ERROR_VARIABLE validator_error)
string(FIND "${validator_error}"
  "pointer reader performs a write-class"
  expected_rejection_at)
if(validator_result EQUAL 0 OR expected_rejection_at EQUAL -1)
  message(FATAL_ERROR
    "D3D11 bootstrap validator did not specifically reject a write-class interlocked read on a read-only IAT page")
endif()
