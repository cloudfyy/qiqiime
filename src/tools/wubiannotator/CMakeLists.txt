# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(qiqi_wubi_annotation STATIC model.cpp model.h canvas.cpp canvas.h download.cpp download.h)
target_link_libraries(qiqi_wubi_annotation PUBLIC qiqi_wubi_glyphs dwrite
    PRIVATE qiqi_dictimports nlohmann_json::nlohmann_json winhttp)
qiqi_forbid_link(qiqi_wubi_annotation qiqi_ui)
qiqi_forbid_link(qiqi_wubi_annotation qiqi_engine)
qiqi_forbid_link(QiQiIMEWubiAnnotator qiqiime)
qiqi_forbid_link(QiQiIMEWubiAnnotator qiqi_engine)

add_executable(qiqi_wubi_glyph_pack EXCLUDE_FROM_ALL glyphpack.cpp)
target_link_libraries(qiqi_wubi_glyph_pack PRIVATE qiqi_wubi_annotation)

add_library(qiqi_wubi_annotator_ui STATIC
    window.h internal.h window.cpp controls.cpp worklist.cpp strokes.cpp cursor.cpp)
target_link_libraries(qiqi_wubi_annotator_ui PUBLIC qiqi_support)
target_link_libraries(qiqi_wubi_annotator_ui PRIVATE qiqi_wubi_annotation qiqi_ui comdlg32)

# Supply the same logger implementation with a different provider in these executables only.
add_library(qiqi_wubi_annotator_logger OBJECT "${PROJECT_SOURCE_DIR}/src/common/log/logger.cpp")
target_compile_definitions(qiqi_wubi_annotator_logger PRIVATE QIQI_WUBI_ANNOTATOR_LOGGER)
target_link_libraries(qiqi_wubi_annotator_logger PRIVATE qiqi_log)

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

add_executable(QiQiIMEWubiAnnotator WIN32 main.cpp "${QIQI_ANNOTATOR_RESOURCE}")
target_link_libraries(QiQiIMEWubiAnnotator PRIVATE qiqi_wubi_annotator_ui qiqi_wubi_annotator_logger)
target_link_options(qiqi_wubi_annotator_ui INTERFACE
    "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'")
