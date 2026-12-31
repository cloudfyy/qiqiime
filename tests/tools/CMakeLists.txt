# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_subdirectory(settings)
add_subdirectory(logmonitor)
add_subdirectory(dictmgr)
add_subdirectory(diag)
add_subdirectory(wubiannotator)

set(QIQI_ANNOTATOR_ETW_RESOURCE "${CMAKE_BINARY_DIR}/generated/tools/wubiannotator/version.rc")
add_executable(qiqi_annotator_etw_test
    annotator_etw.cpp
    logemitter.h
    "${PROJECT_SOURCE_DIR}/tests/common/etw.cpp"
    "${QIQI_ANNOTATOR_ETW_RESOURCE}")
target_include_directories(qiqi_annotator_etw_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_annotator_etw_test PRIVATE
    qiqi_wubi_annotator_ui qiqi_wubi_annotator_logger qiqi_log_monitor_metrics)
set_source_files_properties("${QIQI_ANNOTATOR_ETW_RESOURCE}" PROPERTIES
    OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/data/qiqiime-wubi-annotator.ico")
add_test(NAME QiQiWubiAnnotatorEtwDecodeTest
    COMMAND qiqi_annotator_etw_test "${CMAKE_BINARY_DIR}/data/wubisplit.tsv")
add_test(NAME QiQiWubiAnnotatorEtwRealtimeTest
    COMMAND qiqi_annotator_etw_test "${CMAKE_BINARY_DIR}/data/wubisplit.tsv" --realtime)
set_tests_properties(QiQiWubiAnnotatorEtwDecodeTest QiQiWubiAnnotatorEtwRealtimeTest
    PROPERTIES RUN_SERIAL TRUE TIMEOUT 40)
set_tests_properties(QiQiWubiAnnotatorEtwRealtimeTest PROPERTIES SKIP_RETURN_CODE 77)

add_executable(qiqi_tools_benchmark benchmark.cpp)
target_include_directories(qiqi_tools_benchmark PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_tools_benchmark PRIVATE
    qiqi_dict_manager qiqi_log_monitor qiqi_settings_ui
    qiqi_test_support nlohmann_json::nlohmann_json ole32 oleaut32 imm32 uuid)
add_test(NAME QiQiToolsBenchmarkTest
    COMMAND qiqi_tools_benchmark --check --report
        "${CMAKE_BINARY_DIR}/tests/tools/tools-benchmark-check.json")
set_tests_properties(QiQiToolsBenchmarkTest PROPERTIES
    RUN_SERIAL TRUE TIMEOUT 120 LABELS "performance")

find_program(QIQI_POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)
add_test(NAME QiQiStandaloneToolsTest
    COMMAND "${QIQI_POWERSHELL_EXECUTABLE}"
        -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/startup.ps1"
        -BinaryDirectory "$<TARGET_FILE_DIR:QiQiIMESettings>"
)
set_tests_properties(QiQiStandaloneToolsTest PROPERTIES RUN_SERIAL TRUE TIMEOUT 150)
