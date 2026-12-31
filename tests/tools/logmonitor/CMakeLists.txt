# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(qiqi_log_monitor_test
    main.cpp
    test.h
    about.cpp
    desktop.cpp
    helpers.cpp
    integration.cpp
    menus.cpp
    model.cpp
    version.cpp
    permissions.cpp
    metrics.cpp
    "${CMAKE_BINARY_DIR}/generated/tools/logmonitor/version.rc"
)
target_include_directories(qiqi_log_monitor_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_log_monitor_test PRIVATE qiqi_log_monitor version uiautomationcore)
add_dependencies(qiqi_log_monitor_test QiQiIMELogMonitor QiQiIMEBrokerLauncher qiqi_wubi_annotation_test)
add_test(NAME QiQiLogMonitorTest COMMAND qiqi_log_monitor_test)
add_test(NAME QiQiLogMonitorStartupTest COMMAND qiqi_log_monitor_test --startup)
set_tests_properties(QiQiLogMonitorStartupTest PROPERTIES TIMEOUT 45)
add_test(NAME QiQiLogMonitorIntegrationTest COMMAND qiqi_log_monitor_test --integration)
set_tests_properties(QiQiLogMonitorIntegrationTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 40)

add_executable(qiqi_monitor_metrics_test metric.cpp aggregate.cpp export.cpp "${PROJECT_SOURCE_DIR}/tests/common/etw.cpp")
target_include_directories(qiqi_monitor_metrics_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_monitor_metrics_test PRIVATE qiqi_log_monitor_metrics)
add_test(NAME QiQiMonitorMetricsTest COMMAND qiqi_monitor_metrics_test)
add_test(NAME QiQiMonitorMetricsEtwTest COMMAND qiqi_monitor_metrics_test --etw)
set_tests_properties(QiQiMonitorMetricsTest PROPERTIES TIMEOUT 30)
set_tests_properties(QiQiMonitorMetricsEtwTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
