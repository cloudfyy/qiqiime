# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_RESOURCE_FILE_TYPE VFT_DLL)
set(QIQI_RESOURCE_FILE_SUBTYPE VFT2_DRV_INPUTMETHOD)
set(QIQI_RESOURCE_FILENAME "qiqiime.dll")
if(QIQI_METRICS_BENCHMARK_BASELINE)
    set(QIQI_RESOURCE_FILENAME "qiqiime_metrics_baseline.dll")
endif()
set(QIQI_RESOURCE_DESCRIPTION "奇奇五笔输入法 (QiQi Wubi 86 Input Method - ${QIQIIME_ARCH_NAME})")
set(QIQI_RESOURCE_COMMENTS "奇奇五笔 (QiQi Wubi 86 Input Method) - https://github.com/cloudfyy/qiqiime")

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/version.h.in"
    "${QIQIIME_GENERATED_DIR}/common/version.h"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/version.rc.in"
    "${QIQIIME_GENERATED_DIR}/common/version.rc"
    @ONLY
)

set(QIQI_LOG_SOURCES
    logger.cpp
    logger.h
    metric.cpp
    metric.h
    trace.cpp
    trace.h
    etwreg.h
    etwwrite.h
)
add_library(qiqi_log STATIC
    ${QIQI_LOG_SOURCES}
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_LOG_SOURCES})
target_include_directories(qiqi_log PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
    "${QIQIIME_GENERATED_DIR}"
)
target_link_libraries(qiqi_log PUBLIC
    Microsoft.GSL::GSL
    advapi32
    ole32
)
if(QIQI_METRICS_BENCHMARK_BASELINE)
    target_compile_definitions(qiqi_log PRIVATE
        QIQI_METRICS_BENCHMARK_BASELINE)
endif()

set(QIQI_CFGMODEL_SOURCES
    cfgmodel.cpp
    cfgschema.h
    cfgtypes.h
)
add_library(qiqi_cfgmodel STATIC
    ${QIQI_CFGMODEL_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CFGMODEL_SOURCES})
target_include_directories(
    qiqi_cfgmodel
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_cfgmodel
    PUBLIC Microsoft.GSL::GSL)
qiqi_forbid_link(qiqi_cfgmodel qiqi_common)
qiqi_forbid_link(qiqi_cfgmodel qiqi_log)
qiqi_forbid_link(qiqi_cfgmodel qiqi_ui)

set(QIQI_CFGREG_SOURCES
    cfgreg.cpp
    cfgreg.h
)
add_library(qiqi_cfgreg STATIC
    ${QIQI_CFGREG_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CFGREG_SOURCES})
target_include_directories(
    qiqi_cfgreg
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_cfgreg
    PUBLIC
        qiqi_cfgmodel
        qiqi_log
        Microsoft.GSL::GSL
        advapi32
        ktmw32
)
qiqi_forbid_link(qiqi_cfgreg qiqi_common)
qiqi_forbid_link(qiqi_cfgreg qiqi_ui)

set(QIQI_WIN_SOURCES
    appcontainer.cpp
    appcontainer.h
    fileutil.cpp
    fileutil.h
)
add_library(qiqi_win STATIC
    ${QIQI_WIN_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_WIN_SOURCES})
target_include_directories(
    qiqi_win
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_win
    PUBLIC
        qiqi_log
        Microsoft.GSL::GSL
        advapi32
        OneCoreUAP)
qiqi_forbid_link(qiqi_win qiqi_common)
qiqi_forbid_link(qiqi_win qiqi_ui)

set(QIQI_PATHS_SOURCES
    datapath.cpp
    datapath.h
)
add_library(qiqi_paths STATIC
    ${QIQI_PATHS_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_PATHS_SOURCES})
target_include_directories(
    qiqi_paths
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_paths
    PUBLIC qiqi_win)
qiqi_forbid_link(
    qiqi_paths
    qiqi_common)
qiqi_forbid_link(
    qiqi_paths
    qiqi_log)
qiqi_forbid_link(
    qiqi_paths
    qiqi_ui)

set(QIQI_BROKERCTRL_SOURCES
    brokerctrl.cpp
    brokerctrl.h
)
add_library(qiqi_brokerctrl STATIC
    ${QIQI_BROKERCTRL_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_BROKERCTRL_SOURCES})
target_include_directories(
    qiqi_brokerctrl
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_brokerctrl
    PUBLIC
        qiqi_log
        Microsoft.GSL::GSL
        advapi32
        ole32
        OneCoreUAP)
qiqi_forbid_link(
    qiqi_brokerctrl
    qiqi_common)
qiqi_forbid_link(
    qiqi_brokerctrl
    qiqi_ui)

set(QIQI_SKINDATA_SOURCES
    skindata.cpp
    skindata.h
)
add_library(qiqi_skindata STATIC
    ${QIQI_SKINDATA_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_SKINDATA_SOURCES})
target_include_directories(
    qiqi_skindata
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_skindata
    PUBLIC
        qiqi_cfgmodel
        Microsoft.GSL::GSL)
qiqi_forbid_link(
    qiqi_skindata
    qiqi_common)
qiqi_forbid_link(
    qiqi_skindata
    qiqi_log)
qiqi_forbid_link(
    qiqi_skindata
    qiqi_ui)

set(QIQI_CFGWIRE_SOURCES
    configwire.cpp
    configwire.h
)
add_library(qiqi_cfgwire STATIC
    ${QIQI_CFGWIRE_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CFGWIRE_SOURCES})
target_include_directories(
    qiqi_cfgwire
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_cfgwire
    PUBLIC
        qiqi_cfgmodel
        qiqi_skindata
        qiqi_log
        Microsoft.GSL::GSL
        ole32)
qiqi_forbid_link(
    qiqi_cfgwire
    qiqi_common)
qiqi_forbid_link(
    qiqi_cfgwire
    qiqi_cfgreg)
qiqi_forbid_link(
    qiqi_cfgwire
    qiqi_ui)

set(QIQI_SKINREG_SOURCES
    skin.cpp
    skin.h
)
add_library(qiqi_skinreg STATIC
    ${QIQI_SKINREG_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_SKINREG_SOURCES})
target_include_directories(
    qiqi_skinreg
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_skinreg
    PUBLIC
        qiqi_cfgreg
        qiqi_log
        qiqi_skindata
        qiqi_win
        Microsoft.GSL::GSL
        advapi32
        ktmw32)
qiqi_forbid_link(
    qiqi_skinreg
    qiqi_common)
qiqi_forbid_link(
    qiqi_skinreg
    qiqi_ui)

set(QIQI_CFGCLIENT_SOURCES
    configclient.cpp
    configclient.h
    configrpc.h
)
add_library(qiqi_cfgclient STATIC
    ${QIQI_CFGCLIENT_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CFGCLIENT_SOURCES})
target_include_directories(
    qiqi_cfgclient
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_cfgclient
    PUBLIC
        qiqi_brokerctrl
        qiqi_cfgreg
        qiqi_cfgwire
        qiqi_log
        qiqi_skinreg
        qiqi_win
        Microsoft.GSL::GSL
        ole32)
qiqi_forbid_link(
    qiqi_cfgclient
    qiqi_common)
qiqi_forbid_link(
    qiqi_cfgclient
    qiqi_ui)

set(QIQI_CONFIG_SOURCES
    config.cpp
    config.h
)
add_library(qiqi_config STATIC
    ${QIQI_CONFIG_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CONFIG_SOURCES})
target_include_directories(
    qiqi_config
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_config
    PUBLIC
        qiqi_cfgclient
        qiqi_cfgreg
        qiqi_log
        qiqi_paths
        qiqi_skinreg
        qiqi_win
        Microsoft.GSL::GSL)
qiqi_forbid_link(
    qiqi_config
    qiqi_common)
qiqi_forbid_link(
    qiqi_config
    qiqi_ui)

set(QIQI_CHANGESYNC_SOURCES
    changesync.cpp
    changesync.h
)
add_library(qiqi_changesync STATIC
    ${QIQI_CHANGESYNC_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CHANGESYNC_SOURCES})
target_include_directories(
    qiqi_changesync
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_changesync
    PUBLIC
        qiqi_log
        qiqi_paths
        qiqi_win
        Microsoft.GSL::GSL
        advapi32)
qiqi_forbid_link(
    qiqi_changesync
    qiqi_common)
qiqi_forbid_link(
    qiqi_changesync
    qiqi_config)
qiqi_forbid_link(
    qiqi_changesync
    qiqi_ui)

set(QIQI_SHAREDSNAPSHOT_SOURCES
    sharedsnapshot.cpp
    sharedsnapshot.h
)
add_library(qiqi_sharedsnapshot STATIC
    ${QIQI_SHAREDSNAPSHOT_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_SHAREDSNAPSHOT_SOURCES})
target_include_directories(
    qiqi_sharedsnapshot
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_sharedsnapshot
    PUBLIC
        qiqi_changesync
        qiqi_win
        Microsoft.GSL::GSL)
qiqi_forbid_link(
    qiqi_sharedsnapshot
    qiqi_common)
qiqi_forbid_link(
    qiqi_sharedsnapshot
    qiqi_config)
qiqi_forbid_link(
    qiqi_sharedsnapshot
    qiqi_ui)

set(QIQI_CFGJSON_SOURCES
    cfgjson.cpp
    cfgjson.h
)
add_library(qiqi_cfgjson STATIC
    ${QIQI_CFGJSON_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CFGJSON_SOURCES})
target_include_directories(
    qiqi_cfgjson
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_cfgjson
    PUBLIC
        qiqi_cfgmodel
        qiqi_log
        qiqi_win)
target_link_libraries(
    qiqi_cfgjson
    PRIVATE
        Microsoft.GSL::GSL
        nlohmann_json::nlohmann_json)
qiqi_forbid_link(
    qiqi_cfgjson
    qiqi_common)
qiqi_forbid_link(
    qiqi_cfgjson
    qiqi_config)
qiqi_forbid_link(
    qiqi_cfgjson
    qiqi_ui)

set(QIQI_ZIP_SOURCES
    zip.cpp
    zip.h
)
add_library(qiqi_zip STATIC
    ${QIQI_ZIP_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_ZIP_SOURCES})
target_include_directories(
    qiqi_zip
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_zip
    PUBLIC
        qiqi_log
        qiqi_win
        Microsoft.GSL::GSL)
target_link_libraries(
    qiqi_zip
    PRIVATE miniz::miniz)
qiqi_forbid_link(qiqi_zip qiqi_common)
qiqi_forbid_link(qiqi_zip qiqi_ui)

set(QIQI_BACKUP_SOURCES
    backup.cpp
    backup.h
)
add_library(qiqi_backup STATIC
    ${QIQI_BACKUP_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_BACKUP_SOURCES})
target_include_directories(
    qiqi_backup
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_backup
    PUBLIC
        qiqi_cfgjson
        qiqi_log
        qiqi_win
        qiqi_zip)
target_link_libraries(
    qiqi_backup
    PRIVATE
        Microsoft.GSL::GSL
        nlohmann_json::nlohmann_json)
qiqi_forbid_link(
    qiqi_backup
    qiqi_common)
qiqi_forbid_link(qiqi_backup qiqi_ui)

set(QIQI_DICTIMPORTS_SOURCES
    dictimports.cpp
    dictimports.h
)
add_library(qiqi_dictimports STATIC
    ${QIQI_DICTIMPORTS_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_DICTIMPORTS_SOURCES})
target_include_directories(
    qiqi_dictimports
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_dictimports
    PUBLIC
        qiqi_log
        qiqi_win)
target_link_libraries(
    qiqi_dictimports
    PRIVATE
        Microsoft.GSL::GSL
        nlohmann_json::nlohmann_json
        bcrypt
        ole32)
qiqi_forbid_link(
    qiqi_dictimports
    qiqi_common)
qiqi_forbid_link(
    qiqi_dictimports
    qiqi_ui)

set(QIQI_CONTRAST_SOURCES
    contrast.cpp
    contrast.h
)
add_library(qiqi_contrast STATIC
    ${QIQI_CONTRAST_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CONTRAST_SOURCES})
target_include_directories(
    qiqi_contrast
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
qiqi_forbid_link(
    qiqi_contrast
    qiqi_common)
qiqi_forbid_link(
    qiqi_contrast
    qiqi_ui)

set(QIQI_COMMON_SOURCES
    dictcodec.h
    dicttypes.h
    wubicode.h
    dictfiles.h
    comobj.h
    guids.h
    i18n.h
    RAII.h
    sound.h
    threadpool.h
    version.h.in
    version.rc.in
)
add_library(qiqi_support INTERFACE
)
target_include_directories(
    qiqi_support
    INTERFACE
        "${PROJECT_SOURCE_DIR}/src"
        "${QIQIIME_GENERATED_DIR}")
target_sources(
    qiqi_support
    INTERFACE
        ${QIQI_COMMON_SOURCES}
        "${QIQIIME_GENERATED_DIR}/common/version.h")

add_library(qiqi_common STATIC
    ${QIQI_COMMON_SOURCES}
    "${QIQIIME_GENERATED_DIR}/common/version.h"
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_COMMON_SOURCES})
target_include_directories(qiqi_common PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
    "${QIQIIME_GENERATED_DIR}"
)
target_link_libraries(qiqi_common PUBLIC
    qiqi_backup
    qiqi_brokerctrl
    qiqi_cfgjson
    qiqi_cfgwire
    qiqi_cfgreg
    qiqi_cfgmodel
    qiqi_changesync
    qiqi_config
    qiqi_contrast
    qiqi_dictimports
    qiqi_skindata
    qiqi_skinreg
    qiqi_log
    qiqi_paths
    qiqi_sharedsnapshot
    qiqi_win
    Microsoft.GSL::GSL
    advapi32
    bcrypt
    ole32
    ktmw32
    user32
    OneCoreUAP
)
set(QIQI_UI_SOURCES
    dialog.cpp
    dialog.h
    backupui.cpp
    backupui.h
    configwnd.cpp
    configwnd.h
    controls.cpp
    controltheme.cpp
    candidate.cpp
    button.cpp
    toggle.cpp
    combo.cpp
    controls.h
    paintutil.h
    ctrlutil.h
    dlgutil.h
    dpi.h
    dictui.h
    settings.cpp
    settings.h
    skinui.cpp
    skinui.h
    theme.h
    window.h
    toolbar.cpp
    toolbar.h
    uiutil.h
)
add_library(qiqi_ui STATIC
    ${QIQI_UI_SOURCES}
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_UI_SOURCES})
target_include_directories(qiqi_ui PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
    "${QIQIIME_GENERATED_DIR}"
)
target_link_libraries(qiqi_ui PUBLIC
    qiqi_backup
    qiqi_cfgclient
    qiqi_cfgmodel
    qiqi_config
    qiqi_contrast
    qiqi_log
    qiqi_skindata
    qiqi_skinreg
    qiqi_support
    qiqi_win
    user32
    gdi32
    comctl32
    uxtheme
    d2d1
    dwrite
    dwmapi
    shell32
    ole32
)
qiqi_forbid_link(qiqi_common qiqi_ui)
