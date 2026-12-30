# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_ENGINE_TEST_SOURCES
    engine/dict.cpp
    engine/dict/test.h
    engine/dict/binary.cpp
    engine/dict/external.cpp
    engine/dict/lookup.cpp
    engine/dict/query.cpp
    engine/dict/state.cpp
    engine/dict/sync.cpp
    engine/input.cpp
    engine/fsm.cpp
    engine/commit.cpp
    engine/session.cpp
    engine/lookup.cpp
    engine/navigation.cpp
    engine/modes.cpp
    engine/main.cpp
)
add_executable(qiqi_engine_test ${QIQI_ENGINE_TEST_SOURCES})
# Keep the two lookup.cpp files from writing the same MSBuild scan report.
set_property(SOURCE engine/lookup.cpp APPEND PROPERTY
    VS_SETTINGS "ModuleDependenciesFile=$(IntDir)engine-lookup.cpp.module.json")
set_property(SOURCE engine/dict/lookup.cpp APPEND PROPERTY
    VS_SETTINGS "ModuleDependenciesFile=$(IntDir)dict-lookup.cpp.module.json")
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_ENGINE_TEST_SOURCES})
target_include_directories(qiqi_engine_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_engine_test PRIVATE qiqi_engine qiqi_dictclient)
add_test(NAME QiQiEngineTest COMMAND qiqi_engine_test)

add_library(
    qiqi_ime_benchmark_support
    STATIC
        benchmark/support.h
        benchmark/support.cpp)
target_include_directories(
    qiqi_ime_benchmark_support
    PUBLIC "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(
    qiqi_ime_benchmark_support
    PUBLIC
        qiqi_engine
        qiqi_test_support)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
        benchmark/support.h
        benchmark/support.cpp)

add_executable(qiqi_candidate_replay_test
    replay/candidate.cpp)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES replay/candidate.cpp)
target_include_directories(
    qiqi_candidate_replay_test
    PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(
    qiqi_candidate_replay_test
    PRIVATE
        qiqi_engine
        qiqi_test_support
        nlohmann_json::nlohmann_json
)
add_test(
    NAME QiQiCandidateReplayTest
    COMMAND qiqi_candidate_replay_test
        --check
        "${PROJECT_SOURCE_DIR}/data"
        "${CMAKE_CURRENT_SOURCE_DIR}/replay/baseline")
set_tests_properties(
    QiQiCandidateReplayTest
    PROPERTIES
        TIMEOUT 300
        LABELS "candidate-replay")
add_custom_target(
    qiqi_update_candidate_replay_baseline
    COMMAND qiqi_candidate_replay_test
        --update
        "${PROJECT_SOURCE_DIR}/data"
        "${CMAKE_CURRENT_SOURCE_DIR}/replay/baseline"
    DEPENDS qiqi_candidate_replay_test
    USES_TERMINAL
    VERBATIM)

add_executable(
    qiqi_pipeline_benchmark_test
        benchmark/pipeline.cpp)
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
        benchmark/pipeline.cpp)
target_include_directories(
    qiqi_pipeline_benchmark_test
    PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(
    qiqi_pipeline_benchmark_test
    PRIVATE
        qiqi_engine
        qiqi_ime_benchmark_support
        nlohmann_json::nlohmann_json)
add_test(
    NAME QiQiPipelineBenchmarkTest
    COMMAND qiqi_pipeline_benchmark_test
        --check
        "${PROJECT_SOURCE_DIR}/data"
        --report
        "${CMAKE_CURRENT_BINARY_DIR}/pipeline-benchmark.json")
set_tests_properties(
    QiQiPipelineBenchmarkTest
    PROPERTIES
        TIMEOUT 300
        RUN_SERIAL TRUE
        LABELS "pipeline-benchmark")

add_executable(qiqi_query_benchmark_test
    benchmark/query.cpp
    "${PROJECT_SOURCE_DIR}/tests/common/etw.cpp")
source_group(
    TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES benchmark/query.cpp)
target_include_directories(
    qiqi_query_benchmark_test
    PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(
    qiqi_query_benchmark_test
    PRIVATE
        qiqi_engine
        qiqi_ime_benchmark_support
        qiqi_test_support
        qiqi_log_monitor_metrics
        nlohmann_json::nlohmann_json
        tdh)
add_test(
    NAME QiQiQueryBenchmarkTest
    COMMAND qiqi_query_benchmark_test
        --check
        "${PROJECT_SOURCE_DIR}/data"
        --report
        "${CMAKE_CURRENT_BINARY_DIR}/query-benchmark.json")
set_tests_properties(
    QiQiQueryBenchmarkTest
    PROPERTIES
        TIMEOUT 300
        RUN_SERIAL TRUE
        LABELS "query-benchmark")

set(QIQI_TSF_UI_TEST_SOURCES
    comp/tests.h
    comp/cleanup.cpp
    comp/handoff.cpp
    comp/reset.cpp
    comp/edit.cpp
    comp/action.cpp
    comp/execution.cpp
    comp/entry.cpp
    comp/finish.cpp
    comp/finishstate.cpp
    comp/identity.cpp
    comp/layout.cpp
    comp/layoutentry.cpp
    comp/layoutupdate.cpp
    comp/position.cpp
    comp/presentation.cpp
    comp/presentationentry.cpp
    comp/range.cpp
    comp/start.cpp
    comp/startupdate.cpp
    comp/state.cpp
    comp/target.cpp
    comp/targetentry.cpp
    comp/termination.cpp
    comp/route.cpp
    comp/update.cpp
    tsf/mocks.h
    tsf/mock/base.h
    tsf/mock/compartment.h
    tsf/mock/context.h
    tsf/mock/document.h
    tsf/mock/profile.h
    tsf/mock/range.h
    tsf/mock/thread.h
    tsf/trace.h
    tsf/com.cpp
    tsf/category.cpp
    tsf/logging.cpp
    tsf/scope.h
    tsf/native.cpp
    tsf/policy.cpp
    tsf/diagnose.cpp
    tsf/restricted.cpp
    svc/main.cpp
    svc/test.h
    svc/flowfixture.h
    svc/flowfixture.cpp
    svc/dict.cpp
    svc/flow.cpp
    svc/focus.cpp
    svc/keys.cpp
    svc/action.cpp
    svc/lifecycle.h
    svc/lifecycle.cpp
    svc/cleanup.cpp
    svc/context.cpp
    svc/layout.cpp
    svc/deferred.cpp
    svc/native.cpp
    svc/presentation.cpp
    svc/search.cpp
    svc/reentrancy.cpp
    svc/target.cpp
    svc/windows.cpp
    ui/candidate.h
    ui/automation.h
    ui/paint.h
    ui/candidate.cpp
    ui/lifecycle.cpp
    ui/candidateui.cpp
    ui/repaint.cpp
    ui/skin.cpp
    ui/uia.cpp
    ui/pageaccess.cpp
    ui/pagecontracts.cpp
    ui/uiless.cpp
    ui/langtest.h
    ui/button.cpp
    ui/icons.cpp
    ui/langbar.cpp
    ui/menutest.cpp
    ui/menulayout.cpp
    ui/menufocus.cpp
    ui/statusbar.cpp
    tsf/main.cpp
)
set(QIQI_TSF_UI_IMPL_SOURCES
    "${PROJECT_SOURCE_DIR}/src/ime/comp/cleanup.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/tsf/dllmain.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/tsf/classfactory.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/tsf/register.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/svc/service.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/svc/keys.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/svc/keyhandler.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/svc/ctxaccess.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/svc/composition.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/svc/emoji.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/svc/config.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/tsf/dispattr.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/cadifsm.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candsearch.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candinputpane.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candobj.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candinput.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candlayout.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candpaint.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candgraph.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/candpopup.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/canduia.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/fltbarbtn.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/ctxmenu.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/statusbar.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/icons.cpp"
    "${PROJECT_SOURCE_DIR}/src/ime/ui/tooltips.cpp"
)
add_executable(qiqi_tsf_ui_test
    ${QIQI_TSF_UI_TEST_SOURCES}
    ${QIQI_TSF_UI_IMPL_SOURCES}
    "${PROJECT_SOURCE_DIR}/tests/common/etw.cpp"
)
# MSBuild shares module-scan reports by basename inside a target.
foreach(_source IN ITEMS
    comp/action.cpp svc/action.cpp
    comp/cleanup.cpp svc/cleanup.cpp "${PROJECT_SOURCE_DIR}/src/ime/comp/cleanup.cpp"
    ui/icons.cpp "${PROJECT_SOURCE_DIR}/src/ime/ui/icons.cpp"
    svc/keys.cpp "${PROJECT_SOURCE_DIR}/src/ime/svc/keys.cpp"
    comp/layout.cpp svc/layout.cpp
    svc/lifecycle.cpp ui/lifecycle.cpp
    svc/main.cpp tsf/main.cpp "${PROJECT_SOURCE_DIR}/tests/skin/main.cpp"
    tsf/native.cpp svc/native.cpp
    comp/presentation.cpp svc/presentation.cpp
    ui/statusbar.cpp "${PROJECT_SOURCE_DIR}/src/ime/ui/statusbar.cpp"
    comp/target.cpp svc/target.cpp
)
    cmake_path(ABSOLUTE_PATH _source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE _absolute)
    cmake_path(RELATIVE_PATH _absolute BASE_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE _relative)
    string(REPLACE "/" "-" _report "${_relative}")
    set_property(SOURCE "${_source}" APPEND PROPERTY
        VS_SETTINGS "ModuleDependenciesFile=$(IntDir)${_report}.module.json")
endforeach()
add_library(qiqi_input_benchmark_impl OBJECT ${QIQI_TSF_UI_IMPL_SOURCES})
target_include_directories(qiqi_input_benchmark_impl PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_input_benchmark_impl PRIVATE
    qiqi_dictclient qiqi_ui qiqi_log_monitor_metrics qiqi_wubi_glyphs)
qiqi_forbid_link(qiqi_input_benchmark_impl qiqi_settings_ui)
foreach(_input_benchmark IN ITEMS qiqi_input_memory_baseline qiqi_input_memory_benchmark)
    add_executable(${_input_benchmark}
        benchmark/memory.cpp
        "${PROJECT_SOURCE_DIR}/tests/common/allocations.cpp"
        "${PROJECT_SOURCE_DIR}/tests/common/etw.cpp")
    target_include_directories(${_input_benchmark} PRIVATE "${PROJECT_SOURCE_DIR}/tests")
    target_link_libraries(${_input_benchmark} PRIVATE
        qiqi_input_benchmark_impl qiqi_dictclient qiqi_ui qiqi_log_monitor_metrics qiqi_test_support
        nlohmann_json::nlohmann_json dwmapi shell32 ole32 oleaut32 imm32 uiautomationcore uuid tdh psapi)
    qiqi_forbid_link(${_input_benchmark} qiqi_settings_ui)
endforeach()
target_compile_definitions(qiqi_input_memory_benchmark PRIVATE QIQI_BENCHMARK_TRACK_ALLOCATIONS=1)
if(MSVC)
    target_compile_options(qiqi_tsf_ui_test PRIVATE /Zi)
    target_link_options(qiqi_tsf_ui_test PRIVATE /DEBUG:FULL)
    set_target_properties(qiqi_tsf_ui_test PROPERTIES
        PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
    )
endif()
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${QIQI_TSF_UI_TEST_SOURCES})
source_group(TREE "${PROJECT_SOURCE_DIR}/src/ime" PREFIX "src" FILES ${QIQI_TSF_UI_IMPL_SOURCES})
target_include_directories(qiqi_tsf_ui_test PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(qiqi_tsf_ui_test PRIVATE
    qiqi_dictclient
    qiqi_ui
    qiqi_wubi_glyphs
    qiqi_log_monitor_metrics
    dwmapi
    shell32
    ole32
    oleaut32
    imm32
    uiautomationcore
    uuid
    tdh
    version
)
find_program(QIQI_TEST_POWERSHELL NAMES pwsh powershell REQUIRED)
add_test(NAME QiQiInputMemoryBenchmarkTest
    COMMAND "${QIQI_TEST_POWERSHELL}" -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/benchmark/memory.ps1"
        -BaselineExecutable "$<TARGET_FILE:qiqi_input_memory_baseline>"
        -InstrumentedExecutable "$<TARGET_FILE:qiqi_input_memory_benchmark>"
        -Profile check -Output "${CMAKE_BINARY_DIR}/tests/ime/input-memory-check.json")
set_tests_properties(QiQiInputMemoryBenchmarkTest PROPERTIES
    RUN_SERIAL TRUE TIMEOUT 120 SKIP_RETURN_CODE 77 LABELS "performance")
add_test(NAME QiQiImeIconAssetsTest
    COMMAND "${QIQI_TEST_POWERSHELL}" -NoLogo -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/icons.ps1")
add_test(NAME QiQiImeRuntimeIconTest
    COMMAND qiqi_tsf_ui_test --ime-icon-tests)
set_tests_properties(QiQiImeRuntimeIconTest
    PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
add_test(NAME QiQiSearchIntegrationTest
    COMMAND qiqi_tsf_ui_test --search-integration-tests)
set_tests_properties(QiQiSearchIntegrationTest
    PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
add_test(NAME QiQiNotificationTest
    COMMAND qiqi_tsf_ui_test --notification-tests)
set_tests_properties(QiQiNotificationTest
    PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
find_program(QIQI_TEST_CDB NAMES cdb
    PATHS "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/Debuggers/${QIQIIME_ARCH_NAME}"
    NO_DEFAULT_PATH REQUIRED)
foreach(_mode IN ITEMS full focused)
    if(_mode STREQUAL "full")
        set(_test_name QiQiTsfUiTest)
    else()
        set(_test_name QiQiCompositionLifecycleTest)
    endif()
    add_test(NAME ${_test_name}
        COMMAND "${QIQI_TEST_POWERSHELL}" -NoLogo -NoProfile -ExecutionPolicy Bypass
            -File "${CMAKE_CURRENT_SOURCE_DIR}/watchdog.ps1"
            -TestExecutable "$<TARGET_FILE:qiqi_tsf_ui_test>"
            -Debugger "${QIQI_TEST_CDB}" -Mode "${_mode}")
    if(_mode STREQUAL "full")
        set_tests_properties(${_test_name} PROPERTIES RUN_SERIAL TRUE TIMEOUT 180)
    else()
        set_tests_properties(${_test_name} PROPERTIES RUN_SERIAL TRUE TIMEOUT 150)
    endif()
endforeach()
add_dependencies(qiqi_tsf_ui_test qiqiime)
add_test(NAME QiQiCandidateInputPaneTest
    COMMAND qiqi_tsf_ui_test --candidate-input-pane-tests)
set_tests_properties(QiQiCandidateInputPaneTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiWubiGlyphPreviewTest
    COMMAND qiqi_tsf_ui_test --wubi-glyph-preview-test)
set_tests_properties(QiQiWubiGlyphPreviewTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiTouchKeyboardLayoutTest
    COMMAND qiqi_tsf_ui_test --touch-keyboard-layout-tests)
set_tests_properties(QiQiTouchKeyboardLayoutTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiEtwIntegrationTest COMMAND qiqi_tsf_ui_test --etw-integration)
set_tests_properties(QiQiEtwIntegrationTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
add_test(NAME QiQiUilessTest COMMAND qiqi_tsf_ui_test --uiless-tests)
set_tests_properties(QiQiUilessTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiEmojiPickerTest COMMAND qiqi_tsf_ui_test --emoji-picker-tests)
set_tests_properties(QiQiEmojiPickerTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiMmcUiTest COMMAND qiqi_tsf_ui_test --mmc-ui-tests)
set_tests_properties(QiQiMmcUiTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiCapsLockSwitchTest COMMAND qiqi_tsf_ui_test --caps-lock-switch-tests)
set_tests_properties(QiQiCapsLockSwitchTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiComModuleLifetimeTest COMMAND qiqi_tsf_ui_test --com-lifetime-tests)
set_tests_properties(QiQiComModuleLifetimeTest PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
add_test(NAME QiQiFocusEnvironmentTest COMMAND qiqi_tsf_ui_test --focus-environment-test)
set_tests_properties(QiQiFocusEnvironmentTest PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME QiQiFocusMetricsEtwTest COMMAND qiqi_tsf_ui_test --focus-metrics-etw)
set_tests_properties(QiQiFocusMetricsEtwTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90 RUN_SERIAL TRUE)
add_test(NAME QiQiInputMetricsEtwTest COMMAND qiqi_tsf_ui_test --input-metrics-etw)
set_tests_properties(QiQiInputMetricsEtwTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90 RUN_SERIAL TRUE)
add_test(
    NAME QiQiCompositionBoundaryTest
    COMMAND qiqi_tsf_ui_test
        --composition-boundary-tests)
set_tests_properties(
    QiQiCompositionBoundaryTest
    PROPERTIES
        TIMEOUT 60
        RUN_SERIAL TRUE)

add_executable(QiQiTsfTestHost WIN32
    tsf/host.cpp
    "${PROJECT_SOURCE_DIR}/src/ime/comp/cleanup.cpp"
)
target_include_directories(QiQiTsfTestHost PRIVATE "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(QiQiTsfTestHost PRIVATE
    qiqi_support
    qiqi_ui
    comctl32
    ole32
    oleaut32
    uuid
)
