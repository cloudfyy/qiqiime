// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"

#include <format>
#include <sstream>
#include <stdexcept>

// Abort would bypass the owned real-time ETW sessions' destructors.
#undef QIQI_TEST_CHECK
#define QIQI_TEST_CHECK(expr) do { \
    if (!(expr)) { \
        ::qiqi::test::ReportTestCleanupFailure(__FILE__, __LINE__, #expr); \
        throw std::runtime_error(std::format("{}:{}: {}", __FILE__, __LINE__, #expr)); \
    } \
} while (false)

namespace qiqi::monitor::tests {
namespace {

void CheckSession(const std::wstring& name, ULONG expected) {
    struct Properties {
        EVENT_TRACE_PROPERTIES trace{};
        std::array<wchar_t, 256> name{};
    } query;
    query.trace.Wnode.BufferSize = sizeof(query);
    query.trace.LoggerNameOffset = offsetof(Properties, name);
    const ULONG error = ::ControlTraceW(0, name.c_str(), &query.trace, EVENT_TRACE_CONTROL_QUERY);
    if (error != expected) {
        std::wcerr << L"ControlTraceW(QUERY " << name << L"): error=" << error
                   << L", expected=" << expected << std::endl;
    }
    QIQI_TEST_CHECK(error == expected);
}

void CheckMetricsCaptureState(const MonitorWindow& window, std::wstring_view expected) {
    QIQI_TEST_CHECK(ControlText(Child(window, MetricSummaryStatus)).starts_with(expected));
    QIQI_TEST_CHECK(ControlText(Child(window, Status)).starts_with(expected));
}

DWORD RunLogEmitter(const std::filesystem::path& executable, std::wstring_view arguments) {
    auto command = std::format(L"\"{}\" {}", executable.native(), arguments);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    QIQI_TEST_CHECK(::CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process));
    const ScopedKernelHandle child(process.hProcess);
    const ScopedKernelHandle thread(process.hThread);
    QIQI_TEST_CHECK(::WaitForSingleObject(child.Get(), 10'000) == WAIT_OBJECT_0);
    DWORD exit = 1;
    QIQI_TEST_CHECK(::GetExitCodeProcess(child.Get(), &exit) && exit == 0);
    return process.dwProcessId;
}

DWORD RunAnnotatorLogEmitter(const std::filesystem::path& executable) {
    const auto table = executable.parent_path().parent_path() / L"data" / L"wubisplit.tsv";
    return RunLogEmitter(executable.parent_path() / L"qiqi_wubi_annotation_test.exe",
        std::format(L"\"{}\" --emit-annotator-etw", table.native()));
}

void TestCaptureFailureUnwind(EventQueue& queue, Diagnostics& diagnostics) {
    Collector independent(queue, diagnostics);
    QIQI_TEST_CHECK(independent.Start());
    const std::wstring independent_session(independent.SessionName());
    std::wstring failed_session;
    std::ostringstream failure_output;
    bool failure_seen = false;
    try {
        auto* const previous = std::cerr.rdbuf(failure_output.rdbuf());
        const auto restore = gsl::finally([previous]() noexcept { std::cerr.rdbuf(previous); });
        Collector failing(queue, diagnostics);
        QIQI_TEST_CHECK(failing.Start());
        failed_session = failing.SessionName();
        QIQI_TEST_CHECK(failing.Start(true));
    } catch (const std::runtime_error& error) {
        if (!std::string_view(error.what()).contains("failing.Start(true)")) {
            std::cerr << failure_output.str();
            throw;
        }
        failure_seen = true;
    }
    QIQI_TEST_CHECK(failure_seen && failure_output.str().contains("failing.Start(true)"));
    CheckSession(failed_session, ERROR_WMI_INSTANCE_NOT_FOUND);
    CheckSession(independent_session, ERROR_SUCCESS);
    QIQI_TEST_CHECK(independent.Stop());
}

} // namespace

int Integration(const wchar_t* peer) try {
    Diagnostics diagnostics;
    EventQueue queue{32, 128 * 1024};
    Collector collector(queue, diagnostics);
    log::InitLogger();
    const auto shutdown = gsl::finally([]() noexcept { log::Shutdown(); });
    if (!collector.Start()) {
        const auto errors = diagnostics.queue.Take();
        for (const auto& error : errors) std::wcerr << error.message << L"\n";
        const auto& failure = collector.LastStartFailure();
        if (failure && failure->IsPermissionDenied()) return 77;
        QIQI_TEST_CHECK(false);
    }
    const std::wstring session_name(collector.SessionName());
    const std::string marker = std::string("QiQi monitor exact UTF-8: \xe4\xbd\xa0\xe5\xa5\xbd\tline\nend") + std::string("\0tail\0", 6);
    const GUID parent_act = log::CreateActivityId();
    const GUID child_act = log::CreateActivityId();
    const GUID trace_id =
        log::CreateActivityId();
    log::WriteLogMessage(
        log::Level::info,
        marker,
        log::LogContext{
            log::Keyword::Sync,
            log::Opcode::Start,
            &child_act,
            &parent_act,
            &trace_id});
    QIQI_LOG_ACT_STOP(log::Level::debug, log::Keyword::Sync, &child_act, "monitor-session-verbose");
    diagnostics.Record(2, L"MONITOR_ONLY_SENTINEL", ERROR_INVALID_DATA);
    log::Shutdown();
    QIQI_TEST_CHECK(log::EnsureInitialized());
    log::WriteLogMessage(log::Level::warn, "after provider re-registration");

    const auto executable = GetModuleFilePath(nullptr);
    const auto emitter = peer ? std::filesystem::path(peer) : executable;
    const DWORD emitter_pid = RunLogEmitter(emitter, L"--emit");
    const DWORD launcher_pid = RunLogEmitter(executable.parent_path() / L"QiQiIMEBrokerLauncher.exe",
        std::format(L"--shutdown --store-subkey=Software\\QiQiIME_LauncherEtw_{}", ::GetCurrentProcessId()));
    const DWORD annotator_pid = RunAnnotatorLogEmitter(executable);
    const auto is_annotator_event = [annotator_pid](const Event& event) {
        return event.pid == annotator_pid && event.name == L"QiQiLogInfo" && event.level == 4 &&
            event.keyword == std::to_underlying(log::Keyword::Lifecycle) &&
            event.process == L"qiqi_wubi_annotation_test.exe" &&
            event.message.starts_with(L"Wubi annotator started (version=");
    };
    const auto is_launcher_event = [launcher_pid](const Event& event) {
        return event.pid == launcher_pid && event.process == L"QiQiIMEBrokerLauncher.exe" &&
            event.message.contains(L"provider=QiQiIME.BrokerLauncher.TraceLogging") &&
            event.keyword == std::to_underlying(log::Keyword::Config);
    };
    std::vector<Event> received;
    for (int i = 0; i < 60; ++i) {
        auto batch = queue.Take();
        for (auto& event : batch) received.push_back(std::move(event));
        const bool own = std::any_of(received.begin(), received.end(), [&](const Event& event) {
            return event.message == Utf8ToWide(marker);
        });
        const bool own_verbose = std::any_of(received.begin(), received.end(), [](const Event& event) {
            return event.message == L"monitor-session-verbose" && event.level == 5;
        });
        const bool remote = std::any_of(received.begin(), received.end(), [&](const Event& event) {
            return event.pid == emitter_pid && event.message == L"child-emitter";
        });
        const bool remote_verbose = std::any_of(received.begin(), received.end(), [&](const Event& event) {
            return event.pid == emitter_pid && event.message == L"child-debug-session-controlled" && event.level == 5;
        });
        if (own && own_verbose && remote && remote_verbose &&
            std::ranges::any_of(received, is_launcher_event) &&
            std::ranges::any_of(received, is_annotator_event)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    collector.PollLoss();
    QIQI_TEST_CHECK(collector.Stop());
    if (collector.decode_errors != 0 || collector.events_lost != 0) {
        std::cerr << "ETW counters: decode=" << collector.decode_errors.load()
                  << ", events_lost=" << collector.events_lost.load()
                  << ", buffers_lost=" << collector.buffers_lost.load() << "\n";
    }
    QIQI_TEST_CHECK(!collector.Running() && collector.decode_errors == 0 && collector.events_lost == 0);
    QIQI_TEST_CHECK(std::ranges::any_of(received, is_launcher_event));
    QIQI_TEST_CHECK(std::ranges::any_of(received, is_annotator_event));
    const auto own = std::find_if(received.begin(), received.end(), [&](const Event& event) {
        return event.message == Utf8ToWide(marker);
    });
    QIQI_TEST_CHECK(own != received.end());
    std::wcout << L"Decoded event: " << own->name << L", UTC=" << FormatTime(own->time)
               << L", now=" << FormatTime(MakeEvent().time) << std::endl;
    QIQI_TEST_CHECK(own->pid == ::GetCurrentProcessId() && own->tid == ::GetCurrentThreadId());
    QIQI_TEST_CHECK(own->level == 4 && !own->process.empty());
    QIQI_TEST_CHECK(own->keyword == std::to_underlying(log::Keyword::Sync));
    QIQI_TEST_CHECK(own->opcode == std::to_underlying(log::Opcode::Start));
    QIQI_TEST_CHECK(own->activity_id == child_act && own->related_activity_id == parent_act);
    QIQI_TEST_CHECK(
        own->trace_id == trace_id);
    QIQI_TEST_CHECK(own->name == L"QiQiLogInfo");
    QIQI_TEST_CHECK(own->time <= MakeEvent().time && MakeEvent().time - own->time < 60ULL * 10'000'000);
    QIQI_TEST_CHECK(std::any_of(received.begin(), received.end(), [&](const Event& event) {
        return event.message == L"monitor-session-verbose" && event.level == 5 &&
               event.keyword == std::to_underlying(log::Keyword::Sync) &&
               event.opcode == std::to_underlying(log::Opcode::Stop) &&
               event.activity_id == child_act && event.related_activity_id == GUID_NULL &&
               event.name == L"QiQiLogVerbose";
    }));
    QIQI_TEST_CHECK(std::any_of(received.begin(), received.end(), [&](const Event& event) {
        return event.pid == emitter_pid && event.message == L"child-emitter" &&
               event.keyword == std::to_underlying(log::Keyword::General) &&
               event.opcode == std::to_underlying(log::Opcode::Info) &&
               event.activity_id == GUID_NULL;
    }));
    QIQI_TEST_CHECK(std::any_of(received.begin(), received.end(), [&](const Event& event) {
        return event.pid == emitter_pid && event.message == L"child-debug-session-controlled" &&
               event.level == 5 && event.keyword == std::to_underlying(log::Keyword::Lifecycle) &&
               event.name == L"QiQiLogVerbose";
    }));
    QIQI_TEST_CHECK(std::none_of(received.begin(), received.end(), [](const Event& event) {
        return event.message.contains(L"MONITOR_ONLY_SENTINEL");
    }));
    CheckSession(session_name, ERROR_WMI_INSTANCE_NOT_FOUND);
    QIQI_TEST_CHECK(std::any_of(received.begin(), received.end(), [](const Event& event) {
        return event.message == L"after provider re-registration" && event.level == 3;
    }));

    {
        MonitorWindow window;
        QIQI_TEST_CHECK(window.Create(::GetModuleHandleW(nullptr)));
        SelectLanguage(window, UiLanguage::EnUs);
        Click(window, Start);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Stop capture (Logs)");
        Click(window, MetricsView);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Stop capture (Logs)");
        CheckMetricsCaptureState(window, L"Metrics capture disabled (Logs only)");
        QIQI_TEST_CHECK(ControlText(Child(window, MetricSummaryStatus)).contains(L"Capturing Logs only"));
        QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, MetricList)) == 0);
        SelectLanguage(window, UiLanguage::ZhCn);
        CheckMetricsCaptureState(window, L"未启用指标采集 (仅 Logs)");
        SelectLanguage(window, UiLanguage::EnUs);
        Click(window, Source);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Stop capture (Logs)");
        GUID gui_activity{};
        QIQI_TEST_CHECK(SUCCEEDED(::CoCreateGuid(&gui_activity)));
        log::WriteLogMessage(log::Level::info, "filter-preface");
        SetProcessFilter(window, own->process.c_str());
        const auto parent_pid = std::to_wstring(::GetCurrentProcessId());
        for (int i = 0; i < 50 && ControlText(Child(window, Pid)) != parent_pid; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        }
        QIQI_TEST_CHECK(::SendMessageW(Child(window, Pid), CB_GETCOUNT, 0, 0) == 1);
        QIQI_TEST_CHECK(!::IsWindowEnabled(Child(window, Pid)));
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == std::to_wstring(::GetCurrentProcessId()));
        const LRESULT name_index = ::SendMessageW(Child(window, Process), CB_FINDSTRINGEXACT,
            gsl::narrow_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(own->process.c_str()));
        QIQI_TEST_CHECK(name_index != CB_ERR);
        QIQI_TEST_CHECK(
            ::SendMessageW(
                Child(window, Process),
                CB_FINDSTRINGEXACT,
                gsl::narrow_cast<WPARAM>(-1),
                reinterpret_cast<LPARAM>(
                    L"All")) == 0);
        ::SendMessageW(Child(window, Process), CB_SETCURSEL, gsl::narrow_cast<WPARAM>(name_index), 0);
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Process), CBN_SELCHANGE), 0);
        QIQI_TEST_CHECK(ControlText(Child(window, Process)) == own->process);
        CheckComboEditCaretAtEnd(Child(window, Process));
        ::SetWindowTextW(Child(window, Search), L"filter-parent");
        QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 0);
        log::WriteLogMessage(log::Level::info, "filter-parent",
            log::LogContext{log::Keyword::Sync, log::Opcode::Start, &gui_activity});
        for (int i = 0; i < 50 && ListView_GetItemCount(Child(window, List)) != 1; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        }
        const int rows = ListView_GetItemCount(Child(window, List));
        if (rows != 1) {
            std::wcerr << L"Target log readiness: expected_rows=1, rows=" << rows
                       << L", pid_choices=" << ::SendMessageW(Child(window, Pid), CB_GETCOUNT, 0, 0)
                       << L", selected_pid=" << ControlText(Child(window, Pid))
                       << L", expected_pid=" << parent_pid
                       << L", metrics_enabled=" << log::MetricsEnabled()
                       << L", logs_enabled=" << log::ShouldLog(log::Level::info) << std::endl;
        }
        QIQI_TEST_CHECK(rows == 1);
        ListView_SetItemState(Child(window, List), 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        QIQI_TEST_CHECK((::GetMenuState(::GetMenu(window.Handle()), std::to_underlying(FilterActivity), MF_BYCOMMAND) & MF_GRAYED) == 0);
        Click(window, FilterActivity);
        QIQI_TEST_CHECK(ControlText(Child(window, Status)).contains(L"Activity filter"));
        QIQI_TEST_CHECK((::GetMenuState(::GetMenu(window.Handle()), std::to_underlying(ClearActivity), MF_BYCOMMAND) & MF_GRAYED) == 0);
        Click(window, ClearActivity);
        QIQI_TEST_CHECK(!ControlText(Child(window, Status)).contains(L"Activity filter"));
        ::SetWindowTextW(Child(window, Search), L"");

        const HWND process_combo = Child(window, Process);
        QIQI_TEST_CHECK(::SetWindowSubclass(process_combo, SimulateOpenDropdown, 92, 0));
        const auto restore_dropdown = gsl::finally([=]() noexcept {
            ::RemoveWindowSubclass(process_combo, SimulateOpenDropdown, 92);
        });
        const DWORD second_pid = RunLogEmitter(emitter, L"--emit");
        // Drain captured child events while refresh is deferred; no new events are needed on close.
        for (int i = 0; i < 30; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        }
        QIQI_TEST_CHECK(::SendMessageW(Child(window, Pid), CB_GETCOUNT, 0, 0) == 1);
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Process), CBN_CLOSEUP), 0);
        QIQI_TEST_CHECK(::RemoveWindowSubclass(process_combo, SimulateOpenDropdown, 92));
        ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        for (int i = 0; i < 50 && ::SendMessageW(Child(window, Pid), CB_GETCOUNT, 0, 0) != 3; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        }
        QIQI_TEST_CHECK(::IsWindowEnabled(Child(window, Pid)));
        QIQI_TEST_CHECK(::SendMessageW(Child(window, Pid), CB_GETCOUNT, 0, 0) == 3);
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == L"All");
        SelectPid(window, second_pid);
        QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 2);
        ::SendMessageW(Child(window, Category), CB_SETCURSEL, 2, 0); // Lifecycle
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Category), CBN_SELCHANGE), 0);
        QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 1);
        ::SendMessageW(Child(window, Category), CB_SETCURSEL, 0, 0); // All
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Category), CBN_SELCHANGE), 0);
        QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 2);
        ::SetWindowTextW(Child(window, Search), L"child-debug");
        QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 1);
        QIQI_TEST_CHECK(::SendMessageW(Child(window, Pid), CB_GETCOUNT, 0, 0) == 3);
        SelectLanguage(window, UiLanguage::ZhCn);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"停止采集 (Logs)");
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == std::to_wstring(second_pid));
        ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == std::to_wstring(second_pid));
        SelectLanguage(window, UiLanguage::EnUs);
        ::SetWindowTextW(Child(window, Search), L"");
        ::SendMessageW(Child(window, Process), CB_SETCURSEL, 0, 0);
        ::SendMessageW(window.Handle(), WM_COMMAND,
            MAKEWPARAM(std::to_underlying(Process), CBN_SELCHANGE), 0);
        QIQI_TEST_CHECK(ControlText(Child(window, Process)) == L"All");
        SetProcessFilter(window, L"");
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == L"All");
        SelectPid(window, second_pid);
        QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 2);
        Click(window, Start);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Start capture (Logs)");
        Click(window, Clear);
        QIQI_TEST_CHECK(::SendMessageW(Child(window, Process), CB_GETCOUNT, 0, 0) == 1);
        QIQI_TEST_CHECK(ControlText(Child(window, Process)) == L"All");
        QIQI_TEST_CHECK(::SendMessageW(Child(window, Pid), CB_GETCOUNT, 0, 0) == 1);
        QIQI_TEST_CHECK(!::IsWindowEnabled(Child(window, Pid)));
        Click(window, DiagnosticsView);
        QIQI_TEST_CHECK(ControlText(Child(window, Process)) == L"All");
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == L"All");
        SetProcessFilter(window, L"QiQiIMELogMonitor.exe");
        QIQI_TEST_CHECK(!::IsWindowEnabled(Child(window, Pid)));
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == std::to_wstring(::GetCurrentProcessId()));
        Click(window, MetricsView);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Start capture (Logs + Metrics)");
        CheckMetricsCaptureState(window, L"No metrics capture yet");
        Click(window, Start);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Stop capture (Logs + Metrics)");
        CheckMetricsCaptureState(window, L"Metrics capturing");
        QIQI_TEST_CHECK((::SendMessageW(Child(window, Toolbar), TB_GETSTATE, std::to_underlying(Start), 0) & TBSTATE_CHECKED) != 0);
        Click(window, Source);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Stop capture (Logs + Metrics)");
        Click(window, MetricsView);
        CheckMetricsCaptureState(window, L"Metrics capturing");
        {
            metrics::Scope metric(metrics::Metric::FocusTotal, 1);
            QIQI_TEST_CHECK(metric.Active());
            metric.SetActivity(gui_activity);
            metric.SetOutcome(metrics::Outcome::Success);
        }
        const HWND metric_list = Child(window, MetricList);
        for (int i = 0; i < 50 && ListView_GetItemCount(metric_list) == 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        }
        QIQI_TEST_CHECK(ListView_GetItemCount(metric_list) == 1);
        std::array<wchar_t, 128> metric_count{};
        ListView_GetItemText(metric_list, 0, 6, metric_count.data(), gsl::narrow_cast<int>(metric_count.size()));
        QIQI_TEST_CHECK(std::wstring_view(metric_count.data()) == L"1");
        Click(window, Start);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Start capture (Logs + Metrics)");
        QIQI_TEST_CHECK((::SendMessageW(Child(window, Toolbar), TB_GETSTATE, std::to_underlying(Start), 0) & TBSTATE_CHECKED) == 0);
        CheckMetricsCaptureState(window, L"Metrics frozen");
        Click(window, Source);
        Click(window, Start);
        Click(window, MetricsView);
        QIQI_TEST_CHECK(CommandName(window, Start) == L"Stop capture (Logs)");
        CheckMetricsCaptureState(window, L"Metrics capture disabled (Logs only)");
        QIQI_TEST_CHECK(ListView_GetItemCount(metric_list) == 1);
        Click(window, Start);
        CheckMetricsCaptureState(window, L"Metrics frozen");
    }

    QIQI_TEST_CHECK(collector.Start());
    for (int i = 0; i < 1024; ++i) log::WriteLogMessage(log::Level::info, "burst-monitor");
    for (int i = 0; i < 30 && queue.Evicted() == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    QIQI_TEST_CHECK(queue.Evicted() > 0 && queue.Take().size() == 32);
    QIQI_TEST_CHECK(collector.Stop());
    QIQI_TEST_CHECK(collector.decode_errors == 0);
    QIQI_TEST_CHECK(collector.Stop());
    TestCaptureFailureUnwind(queue, diagnostics);
    qiqi::monitor::permission_tests::RunCaptureStartupRollbackTests();
    return 0;
} catch (const std::exception& error) {
    std::cerr << "[FAIL] Log monitor integration: " << error.what() << std::endl;
    return 1;
}

} // namespace qiqi::monitor::tests
