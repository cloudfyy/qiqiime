# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_subdirectory(common)
add_subdirectory(broker)
add_subdirectory(ime)
add_subdirectory(tools)
add_subdirectory(skin)
add_subdirectory(installer)

add_test(NAME QiQiDependencyBoundaryTest
    COMMAND "${CMAKE_COMMAND}"
        "-DRULES_PATH=${PROJECT_SOURCE_DIR}/src/linkrules.cmake"
        "-DOUTPUT_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}"
        "-DGENERATOR=${CMAKE_GENERATOR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/common/dependencies.cmake")

find_program(QIQI_POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)
add_test(NAME QiQiWubi86DecompositionDataTest
    COMMAND "${QIQI_POWERSHELL_EXECUTABLE}"
        -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/common/wubi86decomposition.ps1")
add_test(NAME QiQiReleaseNotesTest
    COMMAND "${QIQI_POWERSHELL_EXECUTABLE}"
        -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/installer/notes.ps1"
)
add_test(NAME QiQiInstallerShortcutsTest
    COMMAND "${QIQI_POWERSHELL_EXECUTABLE}"
        -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/installer/shortcuts.ps1"
)
add_test(NAME QiQiRuntimeArchitectureTest
    COMMAND "${QIQI_POWERSHELL_EXECUTABLE}"
        -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/installer/runtime.ps1"
)
add_test(NAME QiQiUwpInstallScriptTest
    COMMAND "${QIQI_POWERSHELL_EXECUTABLE}"
        -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/hosts/uwp/install-test.ps1"
)

qiqi_validate_link_boundaries()
qiqi_validate_directory_dependencies(
    "${PROJECT_SOURCE_DIR}/src;${PROJECT_SOURCE_DIR}/installer"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "Production target depends on a test target")
qiqi_validate_peer_dependencies("${CMAKE_CURRENT_SOURCE_DIR}/tools" "${CMAKE_CURRENT_SOURCE_DIR}/tools")
qiqi_validate_peer_dependencies("${CMAKE_CURRENT_SOURCE_DIR}/tools" "${PROJECT_SOURCE_DIR}/src/tools")
