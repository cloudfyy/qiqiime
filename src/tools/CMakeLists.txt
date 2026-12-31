# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_subdirectory(settings)
add_subdirectory(logmonitor)
add_subdirectory(dictmgr)
add_subdirectory(diag)
add_subdirectory(wubiannotator)

qiqi_validate_peer_dependencies("${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
