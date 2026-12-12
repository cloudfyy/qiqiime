# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(qiqi_test_support STATIC testutil.h testutil.cpp)
target_include_directories(qiqi_test_support PUBLIC "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_test_support PUBLIC bcrypt Microsoft.GSL::GSL)
qiqi_forbid_link(qiqi_test_support qiqi_engine)
qiqi_forbid_link(qiqi_test_support qiqi_dictclient)
qiqi_forbid_link(qiqi_test_support qiqi_cfgclient)
qiqi_forbid_link(qiqi_test_support qiqi_ui)

# Keep the test logger separate from core/logger.cpp in the MSVC dependency scan.
add_library(qiqi_common_test_logger OBJECT "${PROJECT_SOURCE_DIR}/src/common/log/logger.cpp")
target_compile_definitions(qiqi_common_test_logger PRIVATE QIQI_COMMON_TEST_LOGGER)
target_link_libraries(qiqi_common_test_logger PRIVATE qiqi_log)

set(QIQI_COMMON_TEST_SOURCES
    support.h
    common.cpp
    main.cpp
    core/test.h
    core/config.cpp
    core/datawire.cpp
    core/files.cpp
    core/logger.cpp
    core/resources.cpp
    core/zip.cpp
    etw.cpp
    controltest.h
    controls.cpp
    themetext.cpp
    painting.cpp
    combolist.cpp
    filepick.cpp
    infodlg.cpp
    toolop.cpp
)
add_executable(qiqi_common_test ${QIQI_COMMON_TEST_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_COMMON_TEST_SOURCES})
target_include_directories(qiqi_common_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_common_test PRIVATE
    qiqi_common_test_logger
    qiqi_backup
    qiqi_cfgclient
    qiqi_cfgjson
    qiqi_cfgmodel
    qiqi_cfgreg
    qiqi_cfgwire
    qiqi_changesync
    qiqi_config
    qiqi_contrast
    qiqi_dictimports
    qiqi_log
    qiqi_paths
    qiqi_sharedsnapshot
    qiqi_skindata
    qiqi_skinreg
    qiqi_support
    qiqi_win
    qiqi_zip
    qiqi_ui
    miniz::miniz
    ole32
    oleaut32
    uuid
    tdh
)
add_library(qiqi_module_callback_fixture SHARED core/module_callback_fixture.cpp)
target_link_libraries(qiqi_module_callback_fixture PRIVATE qiqi_support)
add_dependencies(qiqi_common_test qiqi_module_callback_fixture)
add_test(NAME QiQiCommonTest COMMAND qiqi_common_test)
add_test(
    NAME QiQiConfigDataTransportTest
    COMMAND qiqi_common_test
        --config-transport-test)
add_test(NAME QiQiModuleCallbackTest COMMAND qiqi_common_test --module-callback-test)

add_executable(qiqi_change_sync_test
    sync.cpp
    syncutil.h
    journal.cpp
    process.cpp
    appcontainer.cpp
)
target_include_directories(qiqi_change_sync_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_change_sync_test PRIVATE
    qiqi_cfgclient
    qiqi_cfgreg
    qiqi_changesync
    qiqi_config
    qiqi_engine
    qiqi_dictclient
    qiqi_sharedsnapshot
    qiqi_skinreg
    qiqi_support
    qiqi_win
    ole32
    userenv)
add_test(NAME QiQiChangeSyncTest COMMAND qiqi_change_sync_test)
set_tests_properties(QiQiChangeSyncTest PROPERTIES TIMEOUT 90)

add_executable(qiqi_metrics_test metric.cpp etw.cpp)
target_include_directories(qiqi_metrics_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_metrics_test PRIVATE
    qiqi_log
    qiqi_support
    tdh)
add_test(NAME QiQiMetricsTest COMMAND qiqi_metrics_test)
add_test(NAME QiQiMetricsEtwTest COMMAND qiqi_metrics_test --etw)
set_tests_properties(QiQiMetricsTest PROPERTIES TIMEOUT 30)
set_tests_properties(QiQiMetricsEtwTest PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77)
