# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_RESOURCE_FILE_TYPE VFT_DLL)
set(QIQI_RESOURCE_FILE_SUBTYPE VFT2_DRV_INPUTMETHOD)
set(QIQI_RESOURCE_FILENAME "qiqiime.dll")
if(QIQI_METRICS_BENCHMARK_BASELINE)
    set(QIQI_RESOURCE_FILENAME "qiqiime_metrics_baseline.dll")
endif()
set(QIQI_RESOURCE_DESCRIPTION "QiQi Wubi 86 Input Method - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_DESCRIPTION_ZH "奇奇五笔输入法 - ${QIQIIME_ARCH_NAME}")
set(QIQI_RESOURCE_COMMENTS "奇奇五笔 (QiQi Wubi 86 Input Method) - https://github.com/cloudfyy/qiqiime")

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/support/version.h.in"
    "${QIQIIME_GENERATED_DIR}/common/version.h"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/support/version.rc.in"
    "${QIQIIME_GENERATED_DIR}/common/version.rc"
    @ONLY
)

set(QIQI_LOG_SOURCES
    log/logger.cpp
    log/logger.h
    log/metric.cpp
    log/metric.h
    log/trace.cpp
    log/trace.h
    log/etwreg.h
    log/etwwrite.h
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

add_library(qiqi_brokerdiag STATIC log/brokerdiag.cpp log/brokerdiag.h)
target_link_libraries(qiqi_brokerdiag PUBLIC qiqi_log)

set(QIQI_CFGMODEL_SOURCES
    config/cfgmodel.cpp
    config/cfgschema.h
    config/cfgtypes.h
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
qiqi_forbid_link(qiqi_cfgmodel qiqi_log)
qiqi_forbid_link(qiqi_cfgmodel qiqi_ui)

set(QIQI_CFGREG_SOURCES
    config/cfgreg.cpp
    config/cfgreg.h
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
qiqi_forbid_link(qiqi_cfgreg qiqi_ui)

set(QIQI_WIN_SOURCES
    platform/appcontainer.cpp
    platform/appcontainer.h
    platform/fileutil.cpp
    platform/fileutil.h
    platform/runtimedata.cpp
    platform/runtimedata.h
    platform/wubisplit.cpp
    platform/wubisplit.h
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
        shell32
        OneCoreUAP)
qiqi_forbid_link(qiqi_win qiqi_ui)

set(QIQI_PATHS_SOURCES
    platform/datapath.cpp
    platform/datapath.h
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
    qiqi_ui)

set(QIQI_BROKERCTRL_SOURCES
    platform/brokerctrl.cpp
    platform/brokerctrl.h
    platform/launchertask.h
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
        oleaut32
        uuid
        OneCoreUAP)
qiqi_forbid_link(
    qiqi_brokerctrl
    qiqi_ui)

set(QIQI_SKINDATA_SOURCES
    appearance/skindata.cpp
    appearance/skindata.h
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
    qiqi_log)
qiqi_forbid_link(
    qiqi_skindata
    qiqi_ui)

set(QIQI_CFGWIRE_SOURCES
    config/configwire.cpp
    config/configwire.h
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
    qiqi_cfgreg)
qiqi_forbid_link(
    qiqi_cfgwire
    qiqi_ui)

set(QIQI_DATAWIRE_SOURCES
    storage/datawire.cpp
    storage/datawire.h
)
add_library(qiqi_datawire STATIC
    ${QIQI_DATAWIRE_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_DATAWIRE_SOURCES})
target_include_directories(
    qiqi_datawire
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_datawire
    PUBLIC
        qiqi_dictimports
        qiqi_log
        Microsoft.GSL::GSL)

set(QIQI_SKINREG_SOURCES
    appearance/skin.cpp
    appearance/skin.h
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
    qiqi_ui)

set(QIQI_CFGPROTO_SOURCES
    config/cfgproto.cpp
    config/cfgproto.h
)
add_library(qiqi_cfgproto STATIC ${QIQI_CFGPROTO_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_CFGPROTO_SOURCES})
target_link_libraries(qiqi_cfgproto
    PUBLIC qiqi_datawire
    PRIVATE qiqi_cfgmodel qiqi_win)

set(QIQI_CFGCLIENT_SOURCES
    config/configclient.cpp
    config/configclient.h
    config/dataclient.h
    config/configrpc.h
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
        qiqi_cfgproto
        qiqi_cfgreg
        qiqi_cfgwire
        qiqi_datawire
        qiqi_log
        qiqi_skinreg
        qiqi_win
        Microsoft.GSL::GSL
        ole32)
qiqi_forbid_link(
    qiqi_cfgclient
    qiqi_ui)

set(QIQI_CFGSYNC_SOURCES
    config/cfgsync.cpp
    config/cfgsync.h
)
add_library(qiqi_cfgsync STATIC
    ${QIQI_CFGSYNC_SOURCES}
)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${QIQI_CFGSYNC_SOURCES})
target_include_directories(
    qiqi_cfgsync
    PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    qiqi_cfgsync
    PUBLIC
        qiqi_cfgreg
        qiqi_log
        qiqi_skinreg
        qiqi_win
        Microsoft.GSL::GSL)
qiqi_forbid_link(
    qiqi_cfgsync
    qiqi_cfgclient)
qiqi_forbid_link(
    qiqi_cfgsync
    qiqi_ui)

set(QIQI_CONFIG_SOURCES
    config/config.cpp
    config/config.h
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
        qiqi_cfgsync
        qiqi_log
        qiqi_paths
        qiqi_skinreg
        qiqi_win
        Microsoft.GSL::GSL)
qiqi_forbid_link(
    qiqi_config
    qiqi_ui)

set(QIQI_CHANGESYNC_SOURCES
    sync/changesync.cpp
    sync/changesync.h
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
    qiqi_config)
qiqi_forbid_link(
    qiqi_changesync
    qiqi_ui)

set(QIQI_SHAREDSNAPSHOT_SOURCES
    sync/sharedsnapshot.cpp
    sync/sharedsnapshot.h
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
    qiqi_config)
qiqi_forbid_link(
    qiqi_sharedsnapshot
    qiqi_ui)

set(QIQI_CFGJSON_SOURCES
    config/cfgjson.cpp
    config/cfgjson.h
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
    qiqi_config)
qiqi_forbid_link(
    qiqi_cfgjson
    qiqi_ui)

set(QIQI_ZIP_SOURCES
    storage/zip.cpp
    storage/zip.h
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
qiqi_forbid_link(qiqi_zip qiqi_ui)

set(QIQI_BACKUP_SOURCES
    storage/backup.cpp
    storage/backup.h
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
        qiqi_dictimports
        qiqi_log
        qiqi_win
        qiqi_zip)
target_link_libraries(
    qiqi_backup
    PRIVATE
        Microsoft.GSL::GSL
        nlohmann_json::nlohmann_json)
qiqi_forbid_link(qiqi_backup qiqi_ui)

set(QIQI_DICTIMPORTS_SOURCES
    storage/dictimports.cpp
    storage/dictimports.h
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
    qiqi_ui)

set(QIQI_CONTRAST_SOURCES
    appearance/contrast.cpp
    appearance/contrast.h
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
    qiqi_ui)

add_library(qiqi_wubi_glyphs STATIC
    appearance/wubigraph.cpp appearance/wubigraph.h
    appearance/wubistroke.cpp appearance/wubistroke.h)
target_link_libraries(qiqi_wubi_glyphs PUBLIC qiqi_win d2d1)
qiqi_forbid_link(qiqi_wubi_glyphs qiqi_ui)

set(QIQI_SUPPORT_SOURCES
    support/dictcodec.h
    support/utf16.h
    support/dicttypes.h
    support/wubicode.h
    support/dictfiles.h
    support/comobj.h
    support/clioutput.h
    support/guids.h
    support/i18n.h
    support/RAII.h
    support/sound.h
    support/threadpool.h
    support/version.h.in
    support/version.rc.in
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
        ${QIQI_SUPPORT_SOURCES}
        "${QIQIIME_GENERATED_DIR}/common/version.h")

set(QIQI_UI_SOURCES
    ui/a11y.cpp
    ui/a11y.h
    ui/dialog.cpp
    ui/dialog.h
    ui/backupui.cpp
    ui/backupui.h
    ui/configwnd.cpp
    ui/configwnd.h
    ui/controls.cpp
    ui/controltheme.cpp
    ui/candidate.cpp
    ui/button.cpp
    ui/toggle.cpp
    ui/combo.cpp
    ui/controls.h
    ui/paintutil.h
    ui/ctrlutil.h
    ui/dlgutil.h
    ui/dpi.h
    ui/dictui.h
    ui/settings.cpp
    ui/settings.h
    ui/settingsuri.h
    ui/toast.cpp
    ui/toast.h
    ui/skinui.cpp
    ui/skinui.h
    ui/theme.h
    ui/window.h
    ui/toolbar.cpp
    ui/toolbar.h
    ui/uiutil.h
    ui/toolop.cpp
    ui/toolop.h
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
    oleacc
    runtimeobject
)
