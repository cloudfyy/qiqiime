# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(qiqi_dict_manager_test
    main.cpp
    test.h
    backup.cpp
    backupfailure.cpp
    backupfixture.cpp
    backupfixture.h
    backuprestore.cpp
    backupzip.cpp
    commands.cpp
    dialogs.cpp
    editor.cpp
    helpers.cpp
    inline.cpp
    import.cpp
    layout.cpp
    model.cpp
    search.cpp
    version.cpp
    window.cpp
    "${PROJECT_SOURCE_DIR}/tests/common/etw.cpp"
    "${CMAKE_BINARY_DIR}/generated/tools/dictmgr/version.rc"
)
target_include_directories(qiqi_dict_manager_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_dict_manager_test PRIVATE
    qiqi_dict_manager miniz::miniz version tdh imm32 uiautomationcore)
add_dependencies(qiqi_dict_manager_test QiQiIMEDictManager)
add_test(NAME QiQiDictManagerTest COMMAND qiqi_dict_manager_test)
add_test(
    NAME QiQiDictManagerDialogTest
    COMMAND qiqi_dict_manager_test
        --dialog-tests)
add_test(
    NAME QiQiDictManagerImportTest
    COMMAND qiqi_dict_manager_test
        --import-sources-test)
add_test(
    NAME QiQiDictManagerBackupTest
    COMMAND qiqi_dict_manager_test
        --backup-restore-test)
