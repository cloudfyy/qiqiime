# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 4.0)
project(QiQiUilessHostBridge LANGUAGES CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The game UILess bridge requires an x64 MSVC build.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(QiQiUilessBridge SHARED
    bridge.cpp
    include/QiQiUilessApi.h)

target_include_directories(QiQiUilessBridge PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../src")
target_compile_definitions(QiQiUilessBridge PRIVATE
    QIQI_UILESS_BRIDGE_BUILD
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX)
target_compile_options(QiQiUilessBridge PRIVATE
    /W4
    /permissive-
    /EHsc
    /bigobj
    /utf-8
    "$<$<CONFIG:Debug>:/Od>"
    "$<$<NOT:$<CONFIG:Debug>>:/O1;/Gy;/Gw;/GL>")
target_link_options(QiQiUilessBridge PRIVATE
    /SUBSYSTEM:WINDOWS
    "$<$<NOT:$<CONFIG:Debug>>:/LTCG;/OPT:REF;/OPT:ICF>")
target_link_libraries(QiQiUilessBridge PRIVATE
    Ole32
    OleAut32
    Uuid
    User32)
set_property(TARGET QiQiUilessBridge PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(QiQiUilessBridgeSmoke smoke.cpp)
target_include_directories(QiQiUilessBridgeSmoke PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(QiQiUilessBridgeSmoke PRIVATE QiQiUilessBridge)
set_property(TARGET QiQiUilessBridgeSmoke PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

enable_testing()
add_test(NAME QiQiUilessBridgeApiSmoke
    COMMAND QiQiUilessBridgeSmoke)
set_tests_properties(QiQiUilessBridgeApiSmoke PROPERTIES
    TIMEOUT 10
    RUN_SERIAL TRUE)
