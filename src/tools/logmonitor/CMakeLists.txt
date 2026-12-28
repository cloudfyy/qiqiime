# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_MONITOR_METRICS_SOURCES
    model.h model.cpp
    capture.h capture.cpp
    collector.h collector.cpp metric.h metric.cpp
    aggregate.h aggregate.cpp
    export.h export.cpp)
add_library(
    qiqi_log_monitor_metrics
    STATIC
    ${QIQI_MONITOR_METRICS_SOURCES})
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
    ${QIQI_MONITOR_METRICS_SOURCES})
target_link_libraries(
    qiqi_log_monitor_metrics
    PUBLIC
        qiqi_log
        qiqi_support
        qiqi_win
        tdh
        advapi32)

set(QIQI_MONITOR_SOURCES
    permissions.h permissions.cpp
    window.h internal.h window.cpp
    ui.cpp view.cpp actions.cpp metrwnd.cpp
)
add_library(qiqi_log_monitor STATIC ${QIQI_MONITOR_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_MONITOR_SOURCES})
target_link_libraries(qiqi_log_monitor PUBLIC
    qiqi_log
    qiqi_log_monitor_metrics
    qiqi_support
    qiqi_ui
    qiqi_win
    tdh
    comdlg32
    uxtheme)
target_link_options(qiqi_log_monitor INTERFACE
    "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'")

set(QIQI_RESOURCE_FILE_TYPE VFT_APP)
set(QIQI_RESOURCE_FILE_SUBTYPE 0x0L)
set(QIQI_RESOURCE_FILENAME "QiQiIMELogMonitor.exe")
set(QIQI_RESOURCE_DESCRIPTION "QiQi Log Monitor - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_DESCRIPTION_ZH "奇奇五笔日志监视器 - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_COMMENTS "QiQi real-time ETW log monitor")
set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime-monitor.ico")
set(QIQI_MONITOR_RESOURCE "${QIQIIME_GENERATED_DIR}/tools/logmonitor/version.rc")
configure_file("${PROJECT_SOURCE_DIR}/src/common/support/version.rc.in" "${QIQI_MONITOR_RESOURCE}" @ONLY)
set_source_files_properties("${QIQI_MONITOR_RESOURCE}"
    PROPERTIES OBJECT_DEPENDS "${QIQI_RESOURCE_ICON}")
add_executable(QiQiIMELogMonitor WIN32 main.cpp "${QIQI_MONITOR_RESOURCE}")
target_link_libraries(QiQiIMELogMonitor PRIVATE qiqi_log_monitor)
