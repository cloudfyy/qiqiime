// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/configfixture.h"
#include "common/support/RAII.h"
#include "common/ui/toast.h"
#include "ime/comp/tests.h"
#include "ime/svc/test.h"
#include "ime/tsf/trace.h"
#include "ime/ui/candobj.h"
#include "ime/ui/candidate.h"
#include <windows.h>
#include <objbase.h>
#include <imm.h>
#include <gsl/gsl>
#include <iostream>
#include <span>
#include <sstream>
#include <stdexcept>
#include <filesystem>
#include <fcntl.h>
#include <io.h>

namespace qiqi::test {
void RunTsfCandidateLayoutTests();
void RunTsfImeIconTests();
void RunTsfNativeUilessHostTests();
void RunTsfSearchIntegrationTests();
void RunRestrictedInputContractTests();
void RunRestrictedInputDiagnostics();
int RunFocusMetricsEtwTest();
int RunInputMetricsEtwTest();
void RunFocusEnvironmentIsolationTest();
void RunSkinTests();
int RunFocusBenchmark(const std::filesystem::path& dll, std::wstring_view mode);
}

namespace {

struct DiagnosticStreamFailure final {};

class ThrowingDiagnosticBuffer final : public std::streambuf {
public:
    unsigned int writes = 0;
protected:
    int_type overflow(int_type) override {
        ++writes;
        throw DiagnosticStreamFailure{};
    }
};

struct DiagnosticDescriptorTraits {
    using HandleType = int;
    static constexpr int Invalid() noexcept { return -1; }
    static constexpr bool IsValid(int descriptor) noexcept { return descriptor >= 0; }
    static void Close(int descriptor) noexcept { QIQI_TEST_CHECK_CLEANUP(::_close(descriptor) == 0); }
};

class DiagnosticStderrCapture final {
public:
    explicit DiagnosticStderrCapture(FILE* stream)
        : stream_(stream), descriptor_(::_fileno(stream)), previous_(::_dup(descriptor_)) {
        QIQI_TEST_CHECK(previous_ && std::fflush(stream_) == 0);
        std::array<int, 2> pipe{};
        QIQI_TEST_CHECK(::_pipe(pipe.data(), 4096, _O_BINARY | _O_NOINHERIT) == 0);
        read_.Reset(pipe.front());
        const ScopedDescriptor write(pipe.back());
        QIQI_TEST_CHECK(::_dup2(write.Get(), descriptor_) == 0);
    }
    ~DiagnosticStderrCapture() noexcept { Restore(); }
    DiagnosticStderrCapture(const DiagnosticStderrCapture&) = delete;
    DiagnosticStderrCapture& operator=(const DiagnosticStderrCapture&) = delete;
    DiagnosticStderrCapture(DiagnosticStderrCapture&&) = delete;
    DiagnosticStderrCapture& operator=(DiagnosticStderrCapture&&) = delete;

    std::string Read() {
        Restore();
        std::string output;
        std::array<char, 1024> buffer{};
        for (;;) {
            const int count = ::_read(read_.Get(), buffer.data(), gsl::narrow_cast<unsigned int>(buffer.size()));
            QIQI_TEST_CHECK(count >= 0);
            if (count == 0) return output;
            output.append(buffer.data(), gsl::narrow_cast<size_t>(count));
        }
    }
private:
    using ScopedDescriptor = qiqi::ScopedHandle<DiagnosticDescriptorTraits>;
    void Restore() noexcept {
        if (!previous_) return;
        QIQI_TEST_CHECK_CLEANUP(std::fflush(stream_) == 0);
        QIQI_TEST_CHECK_CLEANUP(::_dup2(previous_.Get(), descriptor_) == 0);
        previous_.Reset();
    }
    FILE* const stream_;
    const int descriptor_;
    ScopedDescriptor previous_;
    ScopedDescriptor read_;
};

void TestTraceFailureReporting() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    struct Case {
        bool cleanup = false;
        bool retained = false;
        bool retained_badbit = false;
        bool retained_throws = false;
        bool stderr_failure = false;
        bool stderr_throws = false;
    };
    constexpr std::array cases{
        Case{},
        Case{.retained = true},
        Case{.retained = true, .retained_badbit = true},
        Case{.retained = true, .retained_throws = true},
        Case{.cleanup = true, .retained = true, .retained_throws = true},
        Case{.cleanup = true, .retained = true, .stderr_failure = true, .stderr_throws = true},
        Case{.cleanup = true, .retained = true, .retained_throws = true,
             .stderr_failure = true, .stderr_throws = true},
        Case{.cleanup = true, .retained = true, .stderr_failure = true},
        Case{.cleanup = true, .retained = true, .retained_badbit = true}
    };
    for (const auto& test : cases) {
        std::ostringstream output;
        std::ostringstream retained;
        ThrowingDiagnosticBuffer stderr_buffer;
        ThrowingDiagnosticBuffer retained_buffer;
        std::ostream throwing_retained(&retained_buffer);
        throwing_retained.exceptions(std::ios::badbit);
        if (test.retained_badbit) retained.setstate(std::ios::badbit);
        bool threw = false;
        std::string fallback_output;
        {
            DiagnosticStderrCapture capture(stderr);
            {
                auto* const previous_log = qiqi::test::retained_failure_log;
                const auto previous_exceptions = std::cerr.exceptions();
                auto* const previous_buffer = std::cerr.rdbuf(test.stderr_failure
                    ? static_cast<std::streambuf*>(&stderr_buffer) : output.rdbuf());
                const auto restore = gsl::finally([&]() noexcept {
                    qiqi::test::retained_failure_log = previous_log;
                    try {
                        std::cerr.exceptions(std::ios::goodbit);
                        std::cerr.rdbuf(previous_buffer);
                        std::cerr.exceptions(previous_exceptions);
                    } catch (const std::ios_base::failure&) {
                        std::fputs("[FAIL] Restoring diagnostic stderr stream failed.\n", stderr);
                        std::fflush(stderr);
                        std::abort();
                    }
                });
                std::cerr.exceptions(test.stderr_throws ? std::ios::badbit : std::ios::goodbit);
                qiqi::test::retained_failure_log = !test.retained ? nullptr :
                    test.retained_throws ? &throwing_retained : &retained;
                try {
                    if (test.cleanup) {
                        qiqi::test::ReportTestCleanupFailure("trace-test", 7, "expression");
                    } else {
                        qiqi::test::ReportTestFailure("trace-test", 7, "expression");
                    }
                } catch (const DiagnosticStreamFailure&) {
                    threw = true;
                }
            }
            fallback_output = capture.Read();
        }
        QIQI_TEST_CHECK(threw == (!test.cleanup && test.retained_throws));
        QIQI_TEST_CHECK((fallback_output.find("[FAIL] trace-test:7: expression") != std::string::npos) ==
                        test.stderr_failure);
        if (!test.stderr_failure) {
            QIQI_TEST_CHECK(output.str().find("[FAIL] trace-test:7: expression") != std::string::npos);
        } else {
            QIQI_TEST_CHECK(stderr_buffer.writes != 0);
        }
        if (test.retained && !test.retained_badbit && !test.retained_throws) {
            QIQI_TEST_CHECK(retained.str().find("[FAIL] trace-test:7: expression, shift=") == 0 &&
                            retained.str().find(", ctrl=") != std::string::npos &&
                            retained.str().find(", alt=") != std::string::npos &&
                            retained.str().find(", caps=") != std::string::npos);
        }
        if (test.retained_badbit || (test.cleanup && test.retained_throws)) {
            const auto& diagnostic = test.stderr_failure ? fallback_output : output.str();
            QIQI_TEST_CHECK(diagnostic.find("Writing retained test failure log failed.") != std::string::npos);
        }
        if (test.retained_throws) QIQI_TEST_CHECK(retained_buffer.writes != 0);
    }
}

void RunCompositionComponentTests() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    using qiqi::test::RunTsfTestStage;
    RunTsfTestStage("comp.range", qiqi::test::RunTsfCompositionRangeTests);
    RunTsfTestStage("comp.start", qiqi::test::RunTsfCompositionStartTests);
    RunTsfTestStage("comp.finish", qiqi::test::RunTsfCompositionFinishTests);
    RunTsfTestStage("comp.update", qiqi::test::RunTsfCompositionUpdateTests);
    RunTsfTestStage("comp.state", qiqi::test::RunTsfCompositionStateTests);
    RunTsfTestStage("comp.target", qiqi::test::RunTsfCompositionTargetTests);
    RunTsfTestStage("comp.presentation", qiqi::test::RunTsfCompositionPresentationTests);
    RunTsfTestStage("comp.layout", qiqi::test::RunTsfCompositionLayoutTests);
}

void TestTraceCaseTiming() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    std::ostringstream output;
    std::ostringstream retained;
    {
        auto* const previous_log = qiqi::test::retained_failure_log;
        auto* const previous_buffer = std::cerr.rdbuf(output.rdbuf());
        const auto restore = gsl::finally([&]() noexcept {
            qiqi::test::retained_failure_log = previous_log;
            std::cerr.rdbuf(previous_buffer);
        });
        qiqi::test::retained_failure_log = &retained;
        {
            const qiqi::test::TsfTestCaseTrace outer("timing.outer");
            const qiqi::test::TsfTestCaseTrace inner("timing.inner");
        }
        try {
            const qiqi::test::TsfTestCaseTrace unwind("timing.unwind");
            throw std::runtime_error("test trace unwinding");
        } catch (const std::runtime_error&) {
            QIQI_TEST_CHECK(retained.str().find("[CASE-END] timing.unwind") != std::string::npos);
        }
        qiqi::test::retained_failure_log = nullptr;
        const qiqi::test::TsfTestCaseTrace disabled("timing.disabled");
    }
    const auto text = retained.str();
    QIQI_TEST_CHECK(text == output.str());
    QIQI_TEST_CHECK(text.find("[CASE-BEGIN] timing.outer") < text.find("[CASE-BEGIN] timing.inner"));
    QIQI_TEST_CHECK(text.find("[CASE-END] timing.inner") < text.find("[CASE-END] timing.outer"));
    QIQI_TEST_CHECK(text.find(", unwinding=1") != std::string::npos);
    QIQI_TEST_CHECK(text.find("[CASE-END] timing.unwind") < text.find(", unwinding=1"));
    QIQI_TEST_CHECK(text.find(", elapsed_ms=") != std::string::npos);
    QIQI_TEST_CHECK(text.find("timing.disabled") == std::string::npos);
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    QIQI_TEST_CHECK(argv != nullptr);
    const auto previous_toast_sender = qiqi::SetNativeToastSenderForTest(
        [](std::wstring_view) noexcept {
            return qiqi::NativeToastResult{qiqi::NativeToastStatus::Unsupported};
        });
    const auto restore_toast_sender = gsl::finally([previous_toast_sender]() noexcept {
        qiqi::SetNativeToastSenderForTest(previous_toast_sender);
    });
    const qiqi::test::ConfigTestEnvironment environment;
    QIQI_TEST_CHECK(::ImmDisableIME(static_cast<DWORD>(-1)));
    const auto previous_notification = qiqi::SetStandaloneCompartmentIncrementOverrideForTest(
        [](REFGUID) noexcept -> HRESULT { return S_OK; });
    const auto restore_notification = gsl::finally([previous_notification]() noexcept {
        qiqi::SetStandaloneCompartmentIncrementOverrideForTest(previous_notification);
    });
    QIQI_TEST_CHECK(SUCCEEDED(qiqi::SaveConfigToRegistryResult(qiqi::QiQiConfig{})));
    const std::span<wchar_t* const> args(argv, gsl::narrow_cast<size_t>(argc));
    const HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    qiqi::SetUiAutomationEventsEnabledForTest(false);
    const auto co_cleanup = gsl::finally([co_hr]() noexcept {
        if (SUCCEEDED(co_hr)) {
            ::CoUninitialize();
        }
    });

    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--restricted-input-diagnostics") {
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunRestrictedInputContractTests();
        qiqi::test::RunRestrictedInputDiagnostics();
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--tsf-focus-diagnostics") {
        qiqi::test::RunTsfFocusDiagnosticsScenario();
        return 0;
    }
    if (args.size() == 4 && std::wstring_view(gsl::at(args, 1)) == L"--etw-host") {
        qiqi::test::RunTsfEtwHostScenario(gsl::at(args, 2), gsl::at(args, 3));
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--etw-integration") {
        return qiqi::test::RunTsfEtwIntegrationTests();
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--focus-metrics-etw") {
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        return qiqi::test::RunFocusMetricsEtwTest();
    }
    if (args.size() == 2 &&
        std::wstring_view(
            gsl::at(args, 1)) ==
            L"--input-metrics-etw") {
        QIQI_TEST_CHECK(
            SUCCEEDED(co_hr));
        return qiqi::test::
            RunInputMetricsEtwTest();
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--focus-environment-test") {
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunFocusEnvironmentIsolationTest();
        return 0;
    }
    if (args.size() == 4 && std::wstring_view(gsl::at(args, 1)) == L"--focus-benchmark") {
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        return qiqi::test::RunFocusBenchmark(gsl::at(args, 2), gsl::at(args, 3));
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--test-hang-diagnostics-probe") {
        const qiqi::test::TsfTestTrace trace("hang-probe");
        qiqi::test::RunTsfTestStage("watchdog.completion-probe", [] {
            const qiqi::test::TsfTestCaseTrace completed("watchdog.completed-probe");
            ::Sleep(5000);
        });
        qiqi::test::RunTsfTestStage("watchdog.hang-probe", [] { ::Sleep(INFINITE); });
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--candidate-layout-tests") {
        const qiqi::test::TsfTestTrace trace("candidate-layout");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfCandidateLayoutTests();
        std::cout << "[PASS] QiQi candidate layout tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--skin-tests") {
        const qiqi::test::TsfTestTrace trace("skin");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunSkinTests();
        std::cout << "[PASS] QiQi skin catalog, UI and lifecycle tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--candidate-ui-tests") {
        const qiqi::test::TsfTestTrace trace("candidate-ui");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunCandidateUITests();
        std::cout << "[PASS] QiQi candidate UI tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--wubi-glyph-preview-test") {
        const qiqi::test::TsfTestTrace trace("wubi-glyph-preview");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::candidate_cases::TestWubiGlyphPreview();
        std::cout << "[PASS] QiQi Wubi glyph preview test succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--candidate-input-pane-tests") {
        const qiqi::test::TsfTestTrace trace("candidate-input-pane");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        const auto objects_before = qiqi::g_com_object_count.load();
        qiqi::test::candidate_cases::TestCandidateHostOwnership();
        qiqi::test::candidate_cases::TestCandidateInputPaneAvoidance();
        QIQI_TEST_CHECK(qiqi::g_com_object_count.load() == objects_before);
        std::cout << "[PASS] QiQi candidate input pane tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--touch-keyboard-layout-tests") {
        const qiqi::test::TsfTestTrace trace("touch-keyboard-layout");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        const auto objects_before = qiqi::g_com_object_count.load();
        qiqi::test::service_cases::TestPreferredTouchKeyboardLayout();
        QIQI_TEST_CHECK(qiqi::g_com_object_count.load() == objects_before);
        std::cout << "[PASS] QiQi touch keyboard layout tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--uiless-tests") {
        const qiqi::test::TsfTestTrace trace("uiless");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfNativeUilessHostTests();
        std::cout << "[PASS] QiQi native TSF UILess tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--emoji-picker-tests") {
        const qiqi::test::TsfTestTrace trace("emoji-picker");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfTestStage("service.emoji", qiqi::test::service_cases::TestEmojiSessionRouting);
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--ime-icon-tests") {
        const qiqi::test::TsfTestTrace trace("ime-icons");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfImeIconTests();
        std::cout << "[PASS] QiQi IME icon conformance tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--status-bar-tests") {
        const qiqi::test::TsfTestTrace trace("status-bar");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfTestStage("ui.statusbar", qiqi::test::RunStatusBarUITests);
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--mmc-ui-tests") {
        const qiqi::test::TsfTestTrace trace("mmc-ui");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfTestStage("ui.mmc", qiqi::test::RunMmcUiTests);
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--com-lifetime-tests") {
        const qiqi::test::TsfTestTrace trace("com-lifetime");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfTestStage("tsf.com", qiqi::test::RunTsfComTests);
        return 0;
    }
    if (args.size() == 2 &&
        std::wstring_view(gsl::at(args, 1)) == L"--search-integration-tests") {
        const qiqi::test::TsfTestTrace trace("search-integration");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfSearchIntegrationTests();
        std::cout << "[PASS] QiQi TSF search integration tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--caps-lock-switch-tests") {
        const qiqi::test::TsfTestTrace trace("caps-lock-switch");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::service_cases::TestCapsLockModeSwitch();
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--notification-tests") {
        const qiqi::test::TsfTestTrace trace("notifications");
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        qiqi::test::RunTsfTestStage(
            "service.limitation-notices",
            qiqi::test::service_cases::TestFunctionalLimitationNotifications);
        qiqi::test::RunTsfTestStage(
            "service.dictionary-edit-notices",
            qiqi::test::service_cases::TestExplicitDictionaryFailureNotifications);
        return 0;
    }
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--composition-lifecycle-tests") {
        const qiqi::test::TsfTestTrace trace("composition-lifecycle");
        qiqi::test::RunTsfTestStage("trace.failure-reporting", TestTraceFailureReporting);
        TestTraceCaseTiming();
        QIQI_TEST_CHECK(SUCCEEDED(co_hr));
        RunCompositionComponentTests();
        qiqi::test::RunTsfServiceTests();
        std::cout << "[PASS] QiQi composition components and service lifecycle tests succeeded.\n";
        return 0;
    }
    if (args.size() == 2 &&
        std::wstring_view(
            gsl::at(args, 1)) ==
            L"--composition-boundary-tests") {
        const qiqi::test::TsfTestTrace
            trace("composition-boundary");
        QIQI_TEST_CHECK(
            SUCCEEDED(co_hr));
        qiqi::test::RunTsfTestStage(
            "comp.edit-execution",
            qiqi::test::
                RunTsfCompositionEditExecutionTests);
        qiqi::test::RunTsfTestStage(
            "comp.edit-action",
            qiqi::test::
                RunTsfCompositionEditActionTests);
        qiqi::test::RunTsfTestStage(
            "comp.cleanup",
            qiqi::test::
                RunTsfCompositionCleanupTests);
        qiqi::test::RunTsfTestStage(
            "comp.presentation",
            qiqi::test::
                RunTsfCompositionPresentationTests);
        std::cout
            << "[PASS] QiQi composition boundary tests succeeded.\n";
        return 0;
    }

    const qiqi::test::TsfTestTrace trace("tsf-ui");
    qiqi::test::RunTsfTestStage("trace.failure-reporting", TestTraceFailureReporting);
    TestTraceCaseTiming();
    using qiqi::test::RunTsfTestStage;
    RunTsfTestStage("ui.ime-icons", qiqi::test::RunTsfImeIconTests);
    RunTsfTestStage("tsf.search-integration",
                    qiqi::test::RunTsfSearchIntegrationTests);
    RunTsfTestStage("ui.langbar", qiqi::test::RunLangBarMenuTests);
    RunTsfTestStage("ui.candidate", qiqi::test::RunCandidateUITests);
    RunTsfTestStage("ui.statusbar", qiqi::test::RunStatusBarUITests);
    RunTsfTestStage("tsf.com", qiqi::test::RunTsfComTests);
    RunCompositionComponentTests();
    RunTsfTestStage("tsf.restricted-input", qiqi::test::RunRestrictedInputContractTests);
    qiqi::test::RunTsfServiceTests();
    std::cout << "[PASS] All QiQi TSF & UI unit tests succeeded.\n";
    return 0;
}
