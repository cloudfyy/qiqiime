// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/benchmark.h"
#include "common/configfixture.h"
#include "common/support/comobj.h"
#include "common/ui/dpi.h"
#include "common/ui/theme.h"
#include "tools/dictmgr/internal.h"
#include "tools/logmonitor/internal.h"
#include "tools/settings/internal.h"

#include <imm.h>
#include <atomic>
#include <cstdio>
#include <iostream>
#include <optional>

namespace qiqi {
HINSTANCE g_dll_instance = nullptr;
std::atomic<long> g_com_object_count{0};
}

namespace qiqi::dict_manager {
struct DictManagerWindowTestAccess {
    static auto& State(const DictManagerWindow& window) {
        test::benchmark::Require(window.impl_ != nullptr, "Missing dictionary window state");
        return *window.impl_;
    }
};
}

namespace qiqi::monitor {
struct MonitorWindowTestAccess {
    static auto& State(const MonitorWindow& window) {
        test::benchmark::Require(window.impl_ != nullptr, "Missing monitor window state");
        return *window.impl_;
    }
};
}

namespace {
using namespace qiqi;
namespace bench = qiqi::test::benchmark;
using bench::CheckResult;
using bench::Json;
using bench::Require;
constexpr size_t kRecords = 1000;

HRESULT IgnoreStandaloneNotification(REFGUID compartment) noexcept {
    return compartment == kGuidCompartmentConfigVersion ? S_OK : E_INVALIDARG;
}

monitor::Event SyntheticEvent(size_t index, size_t message_chars) {
    monitor::Event event;
    event.time = UINT64_C(133000000000000000) + gsl::narrow_cast<uint64_t>(index) * 10000;
    event.pid = 1;
    event.tid = 1;
    event.level = 4;
    event.process = L"benchmark.exe";
    event.name = L"synthetic";
    event.message = index % 2 == 0 ? L"match-" : L"other-";
    event.message.resize(message_chars, L'x');
    event.activity_id.Data1 = gsl::narrow_cast<DWORD>(index + 1);
    if (index != 0) event.related_activity_id.Data1 = gsl::narrow_cast<DWORD>(index);
    return event;
}

void ResetMonitor(const monitor::MonitorWindow& window, size_t records, size_t message_chars, bool queued) {
    auto& state = monitor::MonitorWindowTestAccess::State(window);
    state.events.Clear();
    state.rows.clear();
    state.selected_ids.clear();
    state.selected = 0;
    state.filter = {};
    state.paused = true;
    state.ticks = 0;
    std::ignore = state.pending.Take();
    std::ignore = state.diagnostics.queue.Take();
    for (size_t index = 0; index < records; ++index) {
        if (queued) state.pending.Push(SyntheticEvent(index, message_chars));
        else Require(state.events.Push(SyntheticEvent(index, message_chars)), "Synthetic log event rejected");
    }
    state.RebuildRows();
}

Json RunTools(const bench::Options& options, const std::filesystem::path& directory) {
    const auto dictionary = directory / L"user.txt";
    const auto frequency = directory / L"phrase.qfreq";
    const auto backup = directory / L"benchmark.zip";
    const std::string source = bench::SyntheticDictionary(kRecords, 32);
    CheckResult(WriteFileAtomicallyResult(dictionary,
        {reinterpret_cast<const uint8_t*>(source.data()), source.size()}), "Write synthetic dictionary");
    std::string fingerprint;
    CheckResult(dict_import::Fingerprint(source, fingerprint), "Hash synthetic dictionary");
    dict_import::WordMap entries;
    WubiMappedDict::ParseTextDictEntries(Utf8ToWide(source), entries, true);
    dict_import::State imports;
    imports.present = true;
    imports.protected_entries = dict_import::LiveEntries(entries);
    std::string metadata;
    CheckResult(dict_import::EncodeMetadata(entries, imports, metadata), "Encode synthetic import metadata");
    CheckResult(WriteFileAtomicallyResult(dict_import::MetadataPath(dictionary),
        {reinterpret_cast<const uint8_t*>(metadata.data()), metadata.size()}), "Write synthetic import metadata");
    QiQiConfig config;
    config.primary_dict = PrimaryDict::BuiltinOnly;
    config.output_conversion = OutputConversion::Off;
    config.ui_language = UiLanguage::EnUs;
    config.ui_theme = UiTheme::Light;
    config.user_dict_path = dictionary.wstring();
    CheckResult(SaveConfigToRegistryResult(config), "Save isolated benchmark configuration");

    std::fputs("[SETUP] Creating isolated benchmark windows.\n", stderr);
    std::fflush(stderr);
    dict_manager::DictManagerWindow dictionary_window;
    Require(dictionary_window.Create(g_dll_instance, dictionary, frequency), "Create dictionary benchmark window");
    auto& dict = dict_manager::DictManagerWindowTestAccess::State(dictionary_window);
    Require(dict.model.UserEntryCount() == kRecords, "Synthetic dictionary record count mismatch");
    dict.filter.source = dict_manager::DictEntrySource::UserDict;
    monitor::MonitorWindow monitor_window;
    Require(monitor_window.Create(g_dll_instance, std::nullopt, UiLanguage::EnUs),
        "Create monitor benchmark window");
    auto& logs = monitor::MonitorWindowTestAccess::State(monitor_window);
    Require(!logs.collector.Running(), "Benchmark must not capture live logs");

    Json report = bench::Report("tools_responsiveness", options.profile);
    report["environment"]["window_dpi"] = ::GetDpiForWindow(dictionary_window.Handle());
    report["environment"]["monitor_dpi"] = ::GetDpiForWindow(monitor_window.Handle());
    report["environment"]["ui_language"] = "en-US";
    report["environment"]["theme"] = "light";
    report["environment"]["text_scale_percent"] = 100;
    report["measurement_scope"] =
        "Synchronous production stages with native hidden HWNDs; excludes debounce, timer cadence and painting.";
    report["configuration_route"] = "private registry override; stage times include fixture configuration reads";
    report["cache_condition"] = "warm process and file-cache workload; OS cache is not controlled";
    report["fixture"] = {{"dictionary_records", kRecords}, {"word_chars", 32},
        {"dictionary_sha256", fingerprint}, {"log_records", kRecords},
        {"zip_import_metadata", true}, {"protected_entries", kRecords}};
    auto& cases = report["cases"];
    cases.push_back(bench::Measure("dictionary.search_rebuild", options.profile,
        [&] { dict.filter.SetQuery(L"other-"); dict.RebuildRows(); },
        [&] { dict.filter.SetQuery(L"match-"); dict.RebuildRows(); },
        [&] {
            Require(dict.rows.size() == kRecords / 2, "Dictionary search result mismatch");
            return Json{{"records_scanned", kRecords}, {"visible_records", dict.rows.size()},
                {"dropped", 0}, {"truncated", 0}};
        }));
    cases.push_back(bench::Measure("dictionary.list_rebuild", options.profile,
        [&] { dict.filter.SetQuery({}); dict.RebuildRows(); },
        [&] { dict.RebuildRows(); },
        [&] {
            Require(dict.rows.size() == kRecords, "Dictionary rebuild result mismatch");
            return Json{{"visible_records", dict.rows.size()}, {"dropped", 0}, {"truncated", 0}};
        }));

    cases.push_back(bench::Measure("monitor.search_rebuild", options.profile,
        [&] { ResetMonitor(monitor_window, kRecords, 128, false); },
        [&] { logs.filter.text = L"match-"; logs.RebuildRows(); },
        [&] {
            Require(logs.rows.size() == kRecords / 2, "Monitor search result mismatch");
            return Json{{"records_scanned", kRecords}, {"visible_records", logs.rows.size()},
                {"message_chars", 128}, {"dropped", 0}, {"truncated", 0}};
        }));
    for (const size_t queued : {size_t{128}, size_t{2048}}) {
        uint64_t evicted_before = 0;
        const auto id = queued == 128 ? "monitor.queue_drain" : "monitor.queue_drain_saturated";
        cases.push_back(bench::Measure(id, options.profile,
            [&] {
                evicted_before = logs.pending.Evicted();
                ResetMonitor(monitor_window, queued, 128, true);
            },
            [&] { logs.Tick(); },
            [&] {
                const size_t accepted = std::min(queued, monitor::kEventQueueDefaultRecords);
                const size_t consumed = std::min(accepted, monitor::kMonitorEventConsumeBudget);
                const uint64_t dropped = logs.pending.Evicted() - evicted_before;
                Require(logs.events.Events().size() == consumed && logs.pending.Size() == accepted - consumed &&
                    dropped == queued - accepted && logs.collector.decode_errors.load() == 0,
                    "Monitor queue consumption/loss count mismatch");
                return Json{{"submitted", queued}, {"consumed", consumed}, {"pending", logs.pending.Size()},
                    {"queue_evicted", dropped}, {"decode_errors", logs.collector.decode_errors.load()},
                    {"message_chars", 128}, {"truncated", 0}};
            }));
    }
    uint64_t total_depth = 0;
    cases.push_back(bench::Measure("monitor.trace_depth", options.profile,
        [&] { ResetMonitor(monitor_window, kRecords, 128, false); total_depth = 0; },
        [&] {
            for (const auto& event : logs.events.Events()) total_depth += monitor::TraceDepth(event, logs.events);
        },
        [&] {
            Require(total_depth == 28 + 8 * (kRecords - 8), "TraceDepth work/result mismatch");
            return Json{{"records", kRecords}, {"depth_cap", 8}, {"depth_sum", total_depth}, {"dropped", 0}};
        }));
    size_t clipped = 0;
    size_t preview_chars = 0;
    cases.push_back(bench::Measure("monitor.message_preview", options.profile,
        [&] { ResetMonitor(monitor_window, kRecords, 4096, false); clipped = 0; preview_chars = 0; },
        [&] {
            size_t row = 0;
            for (const auto& event : logs.events.Events()) {
                const auto preview = logs.Cell(event, 6);
                const size_t indentation = std::min(row++, size_t{8}) * 2;
                preview_chars += preview.size();
                if (preview.size() - indentation < event.message.size()) ++clipped;
            }
        },
        [&] {
            Require(clipped == kRecords &&
                preview_chars == kRecords * monitor::kMonitorPreviewChars + 2 * (28 + 8 * (kRecords - 8)),
                "Monitor preview truncation/count mismatch");
            return Json{{"records", kRecords}, {"message_chars", 4096},
                {"preview_limit", monitor::kMonitorPreviewChars}, {"preview_truncated", clipped}, {"dropped", 0}};
        }));

    settings_detail::SettingsSaveWork work;
    work.request.value = config;
    work.request.value.primary_dict = PrimaryDict::Custom;
    work.request.value.primary_dict_path = dictionary.wstring();
    work.baseline_output_conversion = OutputConversion::Off;
    std::optional<settings_detail::SettingsSaveValidationCompletion> validation;
    cases.push_back(bench::Measure("settings.validation", options.profile,
        [&] { validation.reset(); },
        [&] { validation = settings_detail::ValidateSettingsSaveWork(work); },
        [&] {
            Require(validation.has_value(), "Settings validation did not execute");
            CheckResult(validation->result, "Settings benchmark validation");
            Require(validation->stage == settings_detail::SettingsSaveValidationStage::Complete &&
                static_cast<bool>(validation->primary_validation), "Settings primary validation incomplete");
            return Json{{"records", kRecords}, {"scope", "custom primary source validation; no save or index toggles"},
                {"dropped", 0}, {"truncated", 0}};
        }));
    cases.push_back(bench::Measure("zip.export", options.profile,
        [] {},
        [&] { CheckResult(dict.model.CreateBackupBundleResult(backup), "Benchmark ZIP export"); },
        [&] {
            Require(std::filesystem::file_size(backup) > 0, "Empty ZIP benchmark output");
            return Json{{"records", kRecords}, {"dropped", 0}, {"truncated", 0}};
        }));
    cases.push_back(bench::Measure("zip.restore_replace", options.profile,
        [] {},
        [&] {
            const auto restored = dict.model.RestoreBackupBundle(backup, BackupConflictMode::Replace);
            CheckResult(restored.error, "Benchmark ZIP restore");
            Require(restored.status == BackupRestoreStatus::Success, "Incomplete benchmark ZIP restore");
        },
        [&] {
            Require(dict.model.UserEntryCount() == kRecords, "ZIP restore record count mismatch");
            return Json{{"records", kRecords}, {"dropped", 0}, {"truncated", 0}};
        }));
    constexpr size_t legacy_records = 8;
    const auto legacy = directory / L"legacy.txt";
    const auto legacy_backup = directory / L"legacy.zip";
    const std::string legacy_source = bench::SyntheticDictionary(legacy_records, 32);
    CheckResult(WriteFileAtomicallyResult(legacy,
        {reinterpret_cast<const uint8_t*>(legacy_source.data()), legacy_source.size()}), "Write legacy fixture");
    dict_manager::DictManagerModel legacy_model;
    legacy_model.InitializePaths(directory, legacy, frequency);
    CheckResult(legacy_model.CreateBackupBundleResult(legacy_backup), "Create legacy fixture ZIP");
    cases.push_back(bench::Measure("zip.restore_legacy_without_metadata", options.profile,
        [] {},
        [&] {
            const auto restored = legacy_model.RestoreBackupBundle(legacy_backup, BackupConflictMode::Replace);
            CheckResult(restored.error, "Benchmark legacy ZIP restore");
            Require(restored.status == BackupRestoreStatus::Success, "Incomplete legacy ZIP restore");
        },
        [&] {
            Require(legacy_model.UserEntryCount() == legacy_records, "Legacy ZIP record count mismatch");
            return Json{{"records", legacy_records}, {"import_metadata", false},
                {"dropped", 0}, {"truncated", 0}};
        }));
    return report;
}
} // namespace

int wmain(int argc, wchar_t* argv[]) {
    try {
        const auto options = bench::ParseOptions(std::span(argv, gsl::narrow_cast<size_t>(argc)));
        bench::CheckStatistics();
        const qiqi::test::ConfigTestEnvironment environment;
        const auto previous_notification =
            SetStandaloneCompartmentIncrementOverrideForTest(&IgnoreStandaloneNotification);
        const auto restore_notification = gsl::finally([previous_notification]() noexcept {
            SetStandaloneCompartmentIncrementOverrideForTest(previous_notification);
        });
        Require(::ImmDisableIME(gsl::narrow_cast<DWORD>(-1)) != FALSE, "Disable benchmark IME activation");
        CheckResult(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "Initialize benchmark COM");
        const auto uninitialize = gsl::finally([]() noexcept { ::CoUninitialize(); });
        g_dll_instance = ::GetModuleHandleW(nullptr);
        const auto previous_dpi = ::SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
        if (!previous_dpi) CheckResult(LastErrorToHResult(), "Set benchmark DPI context");
        const auto restore_dpi = gsl::finally([previous_dpi]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(::SetThreadDpiAwarenessContext(previous_dpi) != nullptr);
        });
        SetThemeDarkOverrideForTest(false);
        SetHighContrastOverrideForTest(false);
        const auto reset_display = gsl::finally([]() noexcept {
            SetThemeDarkOverrideForTest(std::nullopt);
            SetHighContrastOverrideForTest(std::nullopt);
        });
        const auto report = RunTools(options, environment.AppDataDirectory());
        Require(::GetModuleHandleW(L"qiqiime.dll") == nullptr, "Installed IME leaked into tool benchmark");
        bench::WriteReport(options.report, report);
        std::cout << "[BENCH] " << report.dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "[FAIL] Tool benchmark: %s\n", error.what());
        return 1;
    }
}
