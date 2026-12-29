# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(qiqi_wubi_annotation STATIC model.cpp model.h strokes.cpp strokes.h canvas.cpp canvas.h download.cpp download.h)
target_link_libraries(qiqi_wubi_annotation PUBLIC qiqi_engine d2d1 dwrite
    PRIVATE nlohmann_json::nlohmann_json winhttp)
qiqi_forbid_link(qiqi_wubi_annotation qiqi_ui)

set(QIQI_RESOURCE_FILE_TYPE VFT_APP)
set(QIQI_RESOURCE_FILE_SUBTYPE 0x0L)
set(QIQI_RESOURCE_FILENAME "QiQiIMEWubiAnnotator.exe")
set(QIQI_RESOURCE_DESCRIPTION "Wubi Stroke Annotator - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_DESCRIPTION_ZH "五笔笔画标注工具 - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_COMMENTS "Standalone Wubi stroke annotation")
set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime-wubi-annotator.ico")
set(QIQI_ANNOTATOR_RESOURCE "${QIQIIME_GENERATED_DIR}/tools/wubiannotator/version.rc")
configure_file("${PROJECT_SOURCE_DIR}/src/common/support/version.rc.in" "${QIQI_ANNOTATOR_RESOURCE}" @ONLY)
set_source_files_properties("${QIQI_ANNOTATOR_RESOURCE}" PROPERTIES OBJECT_DEPENDS "${QIQI_RESOURCE_ICON}")

add_executable(QiQiIMEWubiAnnotator WIN32 EXCLUDE_FROM_ALL main.cpp "${QIQI_ANNOTATOR_RESOURCE}")
target_link_libraries(QiQiIMEWubiAnnotator PRIVATE qiqi_wubi_annotation qiqi_ui comdlg32)
target_link_options(QiQiIMEWubiAnnotator PRIVATE
    "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'")
