# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_ANNOTATOR_TEST_RESOURCE "${CMAKE_BINARY_DIR}/generated/tools/wubiannotator/version.rc")
add_executable(qiqi_wubi_annotation_test
    wubiannotation.cpp
    "${PROJECT_SOURCE_DIR}/tests/common/etw.cpp"
    "${QIQI_ANNOTATOR_TEST_RESOURCE}")
target_include_directories(qiqi_wubi_annotation_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_wubi_annotation_test PRIVATE
    qiqi_wubi_annotator_ui qiqi_wubi_annotator_logger qiqi_wubi_annotation
    qiqi_log_monitor_metrics qiqi_ui comdlg32 nlohmann_json::nlohmann_json)
set_source_files_properties("${QIQI_ANNOTATOR_TEST_RESOURCE}" PROPERTIES
    OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/data/qiqiime-wubi-annotator.ico")
add_test(NAME QiQiWubiAnnotationTest
    COMMAND qiqi_wubi_annotation_test "${CMAKE_BINARY_DIR}/data/wubisplit.tsv")
set_tests_properties(QiQiWubiAnnotationTest PROPERTIES RUN_SERIAL TRUE TIMEOUT 40)
