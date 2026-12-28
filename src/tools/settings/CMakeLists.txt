# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_SETTINGS_UI_SOURCES
    cleanup.cpp
    cleanup.h
    message.cpp
    window.h
    window.cpp
    windowmsg.cpp
    commands.cpp
    async.cpp
    binding.h
    binding.cpp
    language.cpp
    preview.cpp
    controls.cpp
    skin.cpp
    internal.h
    transfer.cpp
    transfer.h
)
add_library(qiqi_settings_ui STATIC ${QIQI_SETTINGS_UI_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_SETTINGS_UI_SOURCES})
target_link_libraries(qiqi_settings_ui PUBLIC
    qiqi_ui qiqi_dictclient shell32 comdlg32)

set(QIQI_RESOURCE_FILE_TYPE VFT_APP)
set(QIQI_RESOURCE_FILE_SUBTYPE 0x0L)
set(QIQI_RESOURCE_FILENAME "QiQiIMESettings.exe")
set(QIQI_RESOURCE_DESCRIPTION "QiQi Settings - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_DESCRIPTION_ZH "奇奇五笔设置 - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_COMMENTS "奇奇五笔设置 (QiQi Settings) - https://github.com/cloudfyy/qiqiime")
set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime-settings.ico")
set(QIQI_SETTINGS_VERSION_RESOURCE "${QIQIIME_GENERATED_DIR}/tools/settings/version.rc")
configure_file(
    "${PROJECT_SOURCE_DIR}/src/common/support/version.rc.in"
    "${QIQI_SETTINGS_VERSION_RESOURCE}"
    @ONLY
)
set_source_files_properties("${QIQI_SETTINGS_VERSION_RESOURCE}"
    PROPERTIES OBJECT_DEPENDS "${QIQI_RESOURCE_ICON}"
)

add_executable(QiQiIMESettings WIN32
    main.cpp
    "${QIQI_SETTINGS_VERSION_RESOURCE}"
)
target_link_libraries(QiQiIMESettings PRIVATE
    qiqi_settings_ui
    ole32
    oleaut32
    uuid
)
set_target_properties(QiQiIMESettings PROPERTIES OUTPUT_NAME "QiQiIMESettings")
