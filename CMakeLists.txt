# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 4.4.4)

if(NOT DEFINED VCPKG_TARGET_TRIPLET AND CMAKE_GENERATOR MATCHES "Visual Studio")
    if(CMAKE_GENERATOR_PLATFORM STREQUAL "Win32")
        set(VCPKG_TARGET_TRIPLET "x86-windows-static" CACHE STRING "Vcpkg target triplet")
    elseif(CMAKE_GENERATOR_PLATFORM STREQUAL "x64")
        set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "Vcpkg target triplet")
    endif()
endif()

# Automatically locate vcpkg toolchain if not explicitly provided
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{VCPKG_ROOT} AND EXISTS "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
        set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "Vcpkg toolchain file")
    else()
        foreach(_vs_vcpkg_candidate
            "$ENV{ProgramFiles}/Microsoft Visual Studio/18/Enterprise/VC/vcpkg/scripts/buildsystems/vcpkg.cmake"
            "$ENV{ProgramFiles}/Microsoft Visual Studio/18/Professional/VC/vcpkg/scripts/buildsystems/vcpkg.cmake"
            "$ENV{ProgramFiles}/Microsoft Visual Studio/18/Community/VC/vcpkg/scripts/buildsystems/vcpkg.cmake"
            "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/Enterprise/VC/vcpkg/scripts/buildsystems/vcpkg.cmake"
            "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/Professional/VC/vcpkg/scripts/buildsystems/vcpkg.cmake"
            "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/Community/VC/vcpkg/scripts/buildsystems/vcpkg.cmake"
        )
            if(EXISTS "${_vs_vcpkg_candidate}")
                set(CMAKE_TOOLCHAIN_FILE "${_vs_vcpkg_candidate}" CACHE STRING "Vcpkg toolchain file")
                break()
            endif()
        endforeach()
    endif()
endif()

# Read version from VERSION file (single source of truth)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" QIQIIME_VERSION_RAW LIMIT_COUNT 1)
string(STRIP "${QIQIIME_VERSION_RAW}" QIQIIME_VERSION_STRING)

# Skip redundant vcpkg manifest install on incremental CMake re-runs when packages are already installed
if(EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows-static/share/Microsoft.GSL"
   AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows-static/share/nlohmann_json"
   AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows-static/share/miniz"
   AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows-static/share/ftxui")
    set(VCPKG_MANIFEST_INSTALL OFF)
elseif(EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x86-windows-static/share/Microsoft.GSL"
       AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x86-windows-static/share/nlohmann_json"
       AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x86-windows-static/share/miniz"
       AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x86-windows-static/share/ftxui")
    set(VCPKG_MANIFEST_INSTALL OFF)
endif()

project(QiQiIME VERSION ${QIQIIME_VERSION_STRING} LANGUAGES CXX)
option(QIQI_METRICS_BENCHMARK_BASELINE "Build inert metric scopes for same-source benchmarks only" OFF)
option(QIQI_TOUCH_KEYBOARD_LAYOUT_EXPERIMENT "Request the Windows Simplified Chinese touch-optimized layout" OFF)
option(
    QIQI_NATIVE_COVERAGE
    "Configure isolated native binaries for Visual Studio static coverage instrumentation"
    OFF)
if(QIQI_METRICS_BENCHMARK_BASELINE)
    message(WARNING "Metrics benchmark baseline: do not install or distribute this DLL")
endif()
if(QIQI_TOUCH_KEYBOARD_LAYOUT_EXPERIMENT)
    if(QIQI_METRICS_BENCHMARK_BASELINE)
        message(FATAL_ERROR "Use a separate build tree for the touch-keyboard layout experiment")
    endif()
    message(WARNING "Touch-keyboard layout experiment: keep this build separate from regular releases")
endif()

if(DEFINED PROJECT_VERSION_TWEAK AND NOT "${PROJECT_VERSION_TWEAK}" STREQUAL "")
    set(QIQIIME_VERSION_TWEAK ${PROJECT_VERSION_TWEAK})
else()
    set(QIQIIME_VERSION_TWEAK 0)
endif()

# Query short Git commit hash for build metadata
execute_process(
    COMMAND git rev-parse --short=7 HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE QIQIIME_GIT_COMMIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT QIQIIME_GIT_COMMIT_HASH)
    set(QIQIIME_GIT_COMMIT_HASH "unknown")
endif()
set(QIQIIME_FULL_VERSION "${PROJECT_VERSION}+${QIQIIME_GIT_COMMIT_HASH}")
if(QIQI_METRICS_BENCHMARK_BASELINE)
    string(APPEND QIQIIME_FULL_VERSION ".metrics-baseline")
endif()
if(QIQI_TOUCH_KEYBOARD_LAYOUT_EXPERIMENT)
    string(APPEND QIQIIME_FULL_VERSION ".touch-layout-exp")
endif()
set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime.ico")

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(QIQIIME_ARCH_NAME "x64")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(QIQIIME_ARCH_NAME "x86")
else()
    set(QIQIIME_ARCH_NAME "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
endif()
message(STATUS "QiQiIME target architecture: ${QIQIIME_ARCH_NAME} (${CMAKE_VS_PLATFORM_NAME})")

# Unify build artifact output directory across subdirectories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_definitions(
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    WINVER=0x0A00 _WIN32_WINNT=0x0A00
)

if(MSVC)
    # Statically link the MSVC C/C++ runtime (/MT, /MTd) so qiqiime.dll has zero external VC++ Redistributable dependencies.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

    # CMake does not yet map MSVC's C++26 draft mode.
    if(NOT DEFINED CMAKE_CXX26_STANDARD_COMPILE_OPTION)
        set(CMAKE_CXX26_STANDARD_COMPILE_OPTION "/std:c++latest")
        set(CMAKE_CXX26_EXTENSION_COMPILE_OPTION "/std:c++latest")
        list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
            CMAKE_CXX26_STANDARD_COMPILE_OPTION
            CMAKE_CXX26_EXTENSION_COMPILE_OPTION
        )
    endif()
    add_compile_options(
        /W4 /utf-8 /permissive- /EHsc /Gy /Gw)
    if(QIQI_NATIVE_COVERAGE)
        add_compile_options(
            /Zi /O1 /GL-)
        add_link_options(
            /DEBUG:FULL
            /PROFILE
            /INCREMENTAL:NO
            /OPT:REF
            /OPT:ICF
            /LTCG:OFF)
    else()
        add_compile_options(
            "$<$<NOT:$<CONFIG:Debug>>:/Zi>"
            "$<$<NOT:$<CONFIG:Debug>>:/O1>"
            "$<$<NOT:$<CONFIG:Debug>>:/GL>")
        add_link_options(
            "$<$<NOT:$<CONFIG:Debug>>:/DEBUG:FULL>"
            "$<$<NOT:$<CONFIG:Debug>>:/OPT:REF>"
            "$<$<NOT:$<CONFIG:Debug>>:/OPT:ICF>"
            "$<$<NOT:$<CONFIG:Debug>>:/LTCG>")
    endif()
endif()

# Dependencies managed via vcpkg (vcpkg.json)
find_package(Microsoft.GSL CONFIG REQUIRED)
find_package(ftxui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(miniz CONFIG REQUIRED)
get_target_property(QIQI_MINIZ_TARGET_TYPE miniz::miniz TYPE)
if(NOT QIQI_MINIZ_TARGET_TYPE STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR
        "miniz must use a static vcpkg triplet so packaged executables do not depend on miniz.dll. "
        "Configure with VCPKG_TARGET_TRIPLET=x64-windows-static or x86-windows-static.")
endif()

# Build source and test subdirectories
enable_testing()
add_subdirectory(src)
if(NOT QIQI_METRICS_BENCHMARK_BASELINE)
    add_subdirectory(installer)
    add_subdirectory(tests)
endif()

if(MSVC AND CMAKE_GENERATOR MATCHES "^Visual Studio")
    find_program(QIQI_POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)
    add_custom_target(lint
        COMMAND "${QIQI_POWERSHELL_EXECUTABLE}"
            -NoLogo
            -NoProfile
            -ExecutionPolicy Bypass
            -File "${PROJECT_SOURCE_DIR}/scripts/lint.ps1"
            -BuildDirectory "${CMAKE_BINARY_DIR}"
            -Configuration "$<CONFIG>"
        USES_TERMINAL
        VERBATIM
    )
endif()

# Optional helper target to build the secondary x86 (Win32) tree on demand when packaging dual-arch installers
if(QIQIIME_ARCH_NAME STREQUAL "x64" AND EXISTS "${CMAKE_SOURCE_DIR}/build/x86/CMakeCache.txt")
    add_custom_target(qiqi_build_x86
        COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_SOURCE_DIR}/build/x86" --config $<CONFIG>
        VERBATIM USES_TERMINAL
    )
endif()
