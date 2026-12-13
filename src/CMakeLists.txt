# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQIIME_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")

include("${CMAKE_CURRENT_SOURCE_DIR}/linkrules.cmake")

add_subdirectory(common)
add_subdirectory(broker)
add_subdirectory(launcher)
add_subdirectory(ime)
add_subdirectory(tools)

set_source_files_properties("${QIQIIME_GENERATED_DIR}/common/version.rc"
    TARGET_DIRECTORY qiqiime
    PROPERTIES OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/data/qiqiime.ico"
)

qiqi_validate_link_boundaries()
