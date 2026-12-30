# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_ENGINE_SOURCES
    engine/candidatequery.cpp
    engine/candidatequery.h
    engine/charset.cpp
    engine/charset.h
    engine/conversion.cpp
    engine/conversion.h
    engine/dict.cpp
    engine/dict.h
    engine/dictmap.h
    engine/dictstate.cpp
    engine/dictstate.h
    engine/dictstore.h
    engine/dictruntime.h
    engine/dictbridge.cpp
    engine/emoji.cpp
    engine/emoji.h
    engine/inputsession.cpp
    engine/inputsession.h
    fsm/fsm.h
    fsm/keymap.h
    fsm/pagination.h
    fsm/transitions.h
    fsm/types.h
    engine/engine.cpp
    engine/dictdetail.h
    engine/dictutil.cpp
    engine/dictentry.cpp
    engine/dictimport.cpp
    engine/dictfreq.cpp
    engine/dictload.cpp
    engine/dictlookup.cpp
    engine/fullcode.cpp
    engine/fullcode.h
    engine/pinyin.cpp
    engine/pinyin.h
    engine/dictsync.cpp
    engine/dictuser.cpp
    engine/engine.h
    engine/builtindict.h
    fsm/table.h
)
add_library(qiqi_engine STATIC ${QIQI_ENGINE_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_ENGINE_SOURCES})
target_link_libraries(qiqi_engine PUBLIC
    qiqi_backup
    qiqi_cfgmodel
    qiqi_changesync
    qiqi_datawire
    qiqi_dictimports
    qiqi_log
    qiqi_paths
    qiqi_sharedsnapshot
    qiqi_support
    qiqi_win
)
qiqi_forbid_link(qiqi_engine qiqi_ui)
qiqi_forbid_link(qiqi_engine qiqi_config)
qiqi_forbid_link(qiqi_engine qiqi_cfgclient)

add_library(qiqi_dictclient STATIC
    engine/backup.cpp
    engine/backup.h
    engine/dictpublish.cpp
    engine/dictpublish.h)
target_link_libraries(qiqi_dictclient PUBLIC qiqi_engine PRIVATE qiqi_config)
qiqi_forbid_link(qiqi_dictclient qiqi_ui)

set(QIQI_RUNTIME_DATA_INPUTS)
foreach(section IN ITEMS full.idx pinyin.idx conv.idx charset.idx emoji.tsv symbols.tsv wubisplit.tsv)
    set(source_file "${PROJECT_SOURCE_DIR}/data/${section}")
    list(APPEND QIQI_RUNTIME_DATA_INPUTS "${source_file}")
    # Explicit-path test and benchmark fixtures still use the original tables.
    configure_file("${source_file}" "${CMAKE_BINARY_DIR}/data/${section}" COPYONLY)
endforeach()
find_program(QIQI_POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)
set(QIQI_RUNTIME_DATA_SCRIPT "${PROJECT_SOURCE_DIR}/scripts/generate_runtime_data.ps1")
set(QIQI_RUNTIME_DATA_PACK "${CMAKE_BINARY_DIR}/data/qiqiime-data.dat")
add_custom_command(
    OUTPUT "${QIQI_RUNTIME_DATA_PACK}"
    COMMAND "${QIQI_POWERSHELL_EXECUTABLE}" -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${QIQI_RUNTIME_DATA_SCRIPT}"
        -SourceDirectory "${PROJECT_SOURCE_DIR}/data" -OutputPath "${QIQI_RUNTIME_DATA_PACK}"
    DEPENDS "${QIQI_RUNTIME_DATA_SCRIPT}" ${QIQI_RUNTIME_DATA_INPUTS}
    VERBATIM)
add_custom_target(qiqi_runtime_data DEPENDS "${QIQI_RUNTIME_DATA_PACK}")
add_dependencies(qiqi_engine qiqi_runtime_data)

set(QIQIIME_SOURCES
    tsf/dllmain.cpp
    tsf/classfactory.h
    tsf/classfactory.cpp
    tsf/catmgr.h
    comp/attribute.h
    comp/cleanup.h
    comp/cleanup.cpp
    comp/edit.h
    comp/finish.h
    comp/layout.h
    comp/presentation.h
    comp/range.h
    comp/start.h
    comp/state.h
    comp/target.h
    comp/update.h
    tsf/register.h
    tsf/register.cpp
    tsf/shifttap.h
    svc/service.h
    svc/service.cpp
    svc/keys.cpp
    svc/keyhandler.cpp
    svc/ctxaccess.cpp
    svc/composition.cpp
    svc/emoji.cpp
    svc/config.cpp
    tsf/dispattr.h
    tsf/dispattr.cpp
    tsf/editsession.h
    tsf/qiqiime.def
    ui/cadifsm.h
    ui/cadifsm.cpp
    ui/candsearch.h
    ui/candsearch.cpp
    ui/candinputpane.h
    ui/candinputpane.cpp
    ui/candlayout.h
    ui/candobj.h
    ui/candobj.cpp
    ui/candinput.cpp
    ui/candlayout.cpp
    ui/candpaint.cpp
    ui/candgraph.cpp
    ui/candpopup.cpp
    ui/canduia.cpp
    ui/fltbarbtn.h
    ui/fltbarbtn.cpp
    ui/ctxmenu.cpp
    ui/statusbar.h
    ui/statusbar.cpp
    ui/icons.cpp
    ui/tooltips.cpp
)
add_library(qiqiime SHARED
    ${QIQIIME_SOURCES}
    "${QIQIIME_GENERATED_DIR}/common/version.rc"
)
qiqi_forbid_link(qiqiime qiqi_wubi_annotation)
qiqi_forbid_link(qiqiime QiQiIMEWubiAnnotator)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQIIME_SOURCES})
set_target_properties(qiqiime PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
)
if(QIQI_METRICS_BENCHMARK_BASELINE)
    set_target_properties(qiqiime PROPERTIES OUTPUT_NAME qiqiime_metrics_baseline)
endif()
target_link_libraries(qiqiime PRIVATE
    qiqi_engine
    qiqi_dictclient
    qiqi_ui
    qiqi_wubi_glyphs
    dwmapi
    shell32
    ole32
    oleaut32
    uiautomationcore
    uuid
)

add_custom_command(TARGET qiqiime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PROJECT_SOURCE_DIR}/data/wubi86_jidian.txt"
        "$<TARGET_FILE_DIR:qiqiime>/wubi86_jidian.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PROJECT_SOURCE_DIR}/data/wubi86_jidian_extra.txt"
        "$<TARGET_FILE_DIR:qiqiime>/wubi86_jidian_extra.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PROJECT_SOURCE_DIR}/data/wubi86_haifeng.txt"
        "$<TARGET_FILE_DIR:qiqiime>/wubi86_haifeng.txt"
)
