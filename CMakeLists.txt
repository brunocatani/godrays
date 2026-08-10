cmake_minimum_required(VERSION 3.25)

set(NAME "FO4VRGodrays")
set(VERSION 0.1.1)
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
set(D3D11_BOOTSTRAP_SOURCE "${SOURCE_DIR}/render/D3D11Bootstrap.cpp")
include("${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake")
include("${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake")
godrays_verify_fo4vr_loader("${LOADER_SOURCE}")
godrays_verify_d3d11_bootstrap("${D3D11_BOOTSTRAP_SOURCE}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${LOADER_SOURCE}"
  "${D3D11_BOOTSTRAP_SOURCE}"
  "${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake"
  "${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake")

add_custom_target(VerifyFo4VrLoader ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DLOADER_SOURCE=${LOADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake"
  COMMENT "Verifying FO4VR F4SE loader compatibility contract"
  VERBATIM)
add_custom_target(VerifyD3D11Bootstrap ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DD3D11_BOOTSTRAP_SOURCE=${D3D11_BOOTSTRAP_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake"
  COMMENT "Verifying exact D3D11 bootstrap ownership contract"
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

add_library(${PROJECT_NAME} SHARED
  "${SOURCE_DIR}/PCH.h"
  "${LOADER_SOURCE}"
  "${SOURCE_DIR}/exports.def"
  "${D3D11_BOOTSTRAP_SOURCE}"
  "${SOURCE_DIR}/render/D3D11Bootstrap.h"
  "${SOURCE_DIR}/support/Logger.h"
  "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
add_dependencies(${PROJECT_NAME}
  VerifyFo4VrLoader
  VerifyD3D11Bootstrap)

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
  add_test(NAME FO4VRGodrays.LoaderSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DLOADER_SOURCE=${LOADER_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake")
  add_test(NAME FO4VRGodrays.D3D11BootstrapSourceContract
    COMMAND "${CMAKE_COMMAND}"
      "-DD3D11_BOOTSTRAP_SOURCE=${D3D11_BOOTSTRAP_SOURCE}"
      -P "${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake")
  add_test(NAME FO4VRGodrays.LoaderValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyFo4VrLoader.cmake"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyLoaderValidator.cmake")
  add_test(NAME FO4VRGodrays.D3D11BootstrapValidatorRegression
    COMMAND "${CMAKE_COMMAND}"
      "-DVALIDATOR=${ROOT_DIR}/cmake/VerifyD3D11Bootstrap.cmake"
      "-DVALIDATOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/validator-tests"
      -P "${ROOT_DIR}/tests/VerifyD3D11BootstrapValidator.cmake")
endif()
