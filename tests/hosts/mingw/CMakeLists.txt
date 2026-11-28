# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 4.0)
project(QiQiImeMinGWHost LANGUAGES CXX)

if(NOT MINGW OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "This standalone host requires MinGW-w64 GCC.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(QIQI_HOST_ARCH x64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(QIQI_HOST_ARCH x86)
else()
    message(FATAL_ERROR "Only x64 and x86 input hosts are supported.")
endif()

add_executable(QiQiImeMinGWHost WIN32 host.cpp)
target_include_directories(QiQiImeMinGWHost PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../src")
target_compile_definitions(QiQiImeMinGWHost PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_compile_options(QiQiImeMinGWHost PRIVATE
    -Wall -Wextra -Wpedantic)
target_link_options(QiQiImeMinGWHost PRIVATE
    -municode -static -static-libgcc -static-libstdc++)
target_link_libraries(QiQiImeMinGWHost PRIVATE user32 gdi32)
set_target_properties(QiQiImeMinGWHost PROPERTIES
    OUTPUT_NAME "QiQiImeMinGWHost-${QIQI_HOST_ARCH}")

enable_testing()
add_test(NAME QiQiMinGWInputSmokeTest
    COMMAND "$<TARGET_FILE:QiQiImeMinGWHost>" --smoke-test)
set_tests_properties(QiQiMinGWInputSmokeTest PROPERTIES
    TIMEOUT 15
    RUN_SERIAL TRUE)
