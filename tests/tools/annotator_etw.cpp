// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/configfixture.h"
#include "common/etw.h"
#include "common/platform/fileutil.h"
#include "tools/logemitter.h"
#include "tools/logmonitor/collector.h"
#include "tools/wubiannotator/window.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

using namespace qiqi;

constexpr std::wstring_view kEmitterName = L"qiqi_annotator_etw_test.exe";
constexpr std::wstring_view kStartupMessage = L"Wubi annotator started (version=";

bool IsAnnotatorInfo(const monitor::Event& event, DWORD pid) noexcept {
    return event.pid == pid && event.process == kEmitterName && event.name == L"QiQiLogInfo" &&
        event.level == TRACE_LEVEL_INFORMATION && event.keyword == std::to_underlying(log::Keyword::Lifecycle);
}

int RunHiddenAnnotator(const std::filesystem::path& table) {
    const test::ConfigTestEnvironment environment;
    const auto private_table = environment.AppDataDirectory() / L"wubisplit.tsv";
    if (!std::filesystem::copy_file(table, private_table)) {
        throw std::runtime_error("Could not copy the annotation table into the test fixture");
    }
    const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        if (!::KillTimer(nullptr, id)) {
            std::fprintf(stderr, "KillTimer for hidden annotator failed (error=%lu)\n", ::GetLastError());
        } else if (const HWND window = test::FindThreadWindowByClass(L"QiQiIMEWubiAnnotator")) {
            if (::DestroyWindow(window)) return;
            std::fprintf(stderr, "DestroyWindow for hidden annotator failed (error=%lu)\n", ::GetLastError());
        } else {
            std::fputs("Hidden annotator window not found\n", stderr);
        }
        ::PostQuitMessage(1);
    });
    if (!timer) {
        throw std::runtime_error(std::format("SetTimer for hidden annotator failed (error={})", ::GetLastError()));
    }
    const auto cleanup = gsl::finally([timer]() noexcept { std::ignore = ::KillTimer(nullptr, timer); });
    return wubi_annotation::RunAnnotator(::GetModuleHandleW(nullptr), SW_HIDE, private_table);
}

void TestPrivateDecode(const std::filesystem::path& table) {
    const auto events = test::CaptureLogEvents([&](TRACEHANDLE session) {
        test::SetLogCaptureFilter(session, TRACE_LEVEL_INFORMATION, log::Keyword::Lifecycle);
        const int exit = RunHiddenAnnotator(table);
        if (exit != 0) throw std::runtime_error(std::format("Hidden annotator failed (exit={})", exit));
    }, [](EVENT_RECORD& record) -> ULONG {
        monitor::Event event;
        const ULONG error = monitor::DecodeEvent(record, event);
        if (error != ERROR_SUCCESS) return error;
        return IsAnnotatorInfo(event, ::GetCurrentProcessId()) &&
            (event.message.starts_with(kStartupMessage) || event.message == L"Wubi annotator exited (result=0)")
            ? ERROR_SUCCESS : ERROR_INVALID_DATA;
    });
    QIQI_TEST_CHECK(std::ranges::any_of(events, [](const test::LogEvent& event) {
        return event.message.starts_with("Wubi annotator started (version=");
    }));
}

int TestRealtimeCapture(const std::filesystem::path& table) {
    monitor::Diagnostics diagnostics;
    monitor::EventQueue queue{32, 128 * 1024};
    monitor::Collector collector(queue, diagnostics);
    if (!collector.Start()) {
        for (const auto& error : diagnostics.queue.Take()) std::wcerr << error.message << L'\n';
        const auto& failure = collector.LastStartFailure();
        return failure && failure->IsPermissionDenied() ? 77 : 1;
    }
    const DWORD pid = test::RunLogEmitter(GetModuleFilePath(nullptr), std::format(L"\"{}\" --emit", table.native()));
    const auto from_annotator = [pid](const monitor::Event& event) {
        return IsAnnotatorInfo(event, pid) && event.message.starts_with(kStartupMessage);
    };
    bool received = false;
    for (int i = 0; i < 60 && !received; ++i) {
        received = std::ranges::any_of(queue.Take(), from_annotator);
        if (!received) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    collector.PollLoss();
    const bool stopped = collector.Stop();
    if (!received) received = std::ranges::any_of(queue.Take(), from_annotator);
    if (!received || !stopped || collector.LastStopError() != ERROR_SUCCESS ||
            collector.decode_errors != 0 || collector.events_lost != 0) {
        std::cerr << "[FAIL] Annotator real-time capture: startup=" << received
                  << ", stop_error=" << collector.LastStopError() << ", decode_errors=" << collector.decode_errors.load()
                  << ", events_lost=" << collector.events_lost.load() << '\n';
        for (const auto& error : diagnostics.queue.Take()) std::wcerr << error.message << L'\n';
        return 1;
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) try {
    QIQI_TEST_CHECK((argc == 2 || argc == 3) && argv);
    const std::span<wchar_t*> args(argv, gsl::narrow_cast<size_t>(argc));
    const std::filesystem::path table(gsl::at(args, 1));
    QIQI_TEST_CHECK(log::ProviderId() == kGuidWubiAnnotatorEtwProvider);
    if (args.size() == 3) {
        const std::wstring_view mode(gsl::at(args, 2));
        if (mode == L"--emit") return RunHiddenAnnotator(table);
        QIQI_TEST_CHECK(mode == L"--realtime");
        return TestRealtimeCapture(table);
    }
    TestPrivateDecode(table);
    return 0;
} catch (const std::exception& error) {
    std::cerr << "[FAIL] Annotator ETW integration: " << error.what() << '\n';
    return 1;
}
