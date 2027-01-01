// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/tsf/trace.h"
#include "common/support.h"
#include "common/support/comobj.h"
#include "common/config/config.h"
#include "common/platform/fileutil.h"
#include "common/log/logger.h"
#include "common/etw.h"
#include "ime/svc/service.h"
#include "tools/logmonitor/collector.h"
#include "tools/logmonitor/aggregate.h"
#include "common/support/RAII.h"
#include "mocks.h"

#include <evntrace.h>
#include <tdh.h>
#include <filesystem>
#include <cstdlib>
#include <cstdio>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace qiqi::test {
namespace {

constexpr GUID kProvider = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x99}
};

void CheckEtwStatus(ULONG error, std::string_view operation) {
    if (error != ERROR_SUCCESS) {
        std::cerr << "[FAIL] " << operation << " failed (error=" << error << ")\n";
    }
    QIQI_TEST_CHECK(error == ERROR_SUCCESS);
}

struct TraceProperties {
    EVENT_TRACE_PROPERTIES properties{};
    std::array<wchar_t, 1024> file{};
    std::array<wchar_t, 128> name{};
};

TraceProperties MakeTraceProperties(const std::wstring& name, const std::filesystem::path& file) {
    TraceProperties buffer;
    buffer.properties.Wnode.BufferSize = sizeof(buffer);
    buffer.properties.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    buffer.properties.Wnode.ClientContext = 1;
    buffer.properties.LogFileMode = EVENT_TRACE_FILE_MODE_SEQUENTIAL;
    buffer.properties.MaximumFileSize = 8;
    buffer.properties.BufferSize = 64;
    buffer.properties.MinimumBuffers = 2;
    buffer.properties.MaximumBuffers = 8;
    buffer.properties.LogFileNameOffset = offsetof(TraceProperties, file);
    buffer.properties.LoggerNameOffset = offsetof(TraceProperties, name);
    QIQI_TEST_CHECK(wcscpy_s(buffer.file.data(), buffer.file.size(), file.c_str()) == 0);
    QIQI_TEST_CHECK(wcscpy_s(buffer.name.data(), buffer.name.size(), name.c_str()) == 0);
    return buffer;
}

TraceProperties StopSession(TRACEHANDLE session, const std::wstring& name) {
    TraceProperties buffer;
    buffer.properties.Wnode.BufferSize = sizeof(buffer);
    buffer.properties.LogFileNameOffset = offsetof(TraceProperties, file);
    buffer.properties.LoggerNameOffset = offsetof(TraceProperties, name);
    CheckEtwStatus(::ControlTraceW(session, name.c_str(), &buffer.properties, EVENT_TRACE_CONTROL_STOP),
                   "ControlTraceW(STOP)");
    return buffer;
}

ScopedModule LoadImeModule(std::filesystem::path dll = {}) {
    if (dll.empty()) {
        const auto executable = GetModuleFilePath(nullptr);
        QIQI_TEST_CHECK(!executable.empty());
        dll = executable.parent_path() / L"qiqiime.dll";
    }
    ScopedModule module(::LoadLibraryExW(dll.c_str(), nullptr,
                                        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
    QIQI_TEST_CHECK(module);
    return module;
}

ComPtr<IClassFactory> GetImeFactory(HMODULE module) {
    using GetClassObject = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    const auto get_class = reinterpret_cast<GetClassObject>(::GetProcAddress(module, "DllGetClassObject"));
    QIQI_TEST_CHECK(get_class);
    ComPtr<IClassFactory> factory;
    QIQI_TEST_CHECK(get_class(kClsidQiQiTextService, IID_PPV_ARGS(&factory)) == S_OK);
    return factory;
}

void WaitForImeCanUnload(HMODULE module) {
    using DllCanUnloadNowFunction =
        HRESULT(STDAPICALLTYPE*)();
    const auto can_unload =
        reinterpret_cast<
            DllCanUnloadNowFunction>(
                ::GetProcAddress(
                    module,
                    "DllCanUnloadNow"));
    QIQI_TEST_CHECK(can_unload);
    const auto deadline =
        ::GetTickCount64() + 30'000;
    for (;;) {
        const HRESULT result =
            can_unload();
        if (result == S_OK) {
            return;
        }
        QIQI_TEST_CHECK(result == S_FALSE);
        if (::GetTickCount64() >=
            deadline) {
            std::cerr
                << "[FAIL] IME DLL remained "
                   "locked for asynchronous "
                   "COM work.\n";
            QIQI_TEST_CHECK(false);
        }
        ::Sleep(10);
    }
}

thread_local monitor::MetricQueue* focus_metric_queue = nullptr;
thread_local monitor::MetricQueue* input_metric_queue = nullptr;

constexpr size_t kFocusBenchmarkSamples = 10'000;
constexpr size_t kFocusBenchmarkWarmup = 1'000;
struct FocusBenchmarkState {
    std::filesystem::path dll;
    std::vector<uint64_t> durations;
    monitor::MetricAggregator aggregator;
    uint64_t events = 0;
};
thread_local FocusBenchmarkState* focus_benchmark = nullptr;

class ConfigRegistryOverrideScope final {
public:
    explicit ConfigRegistryOverrideScope(
        const wchar_t* subkey) noexcept
        : previous_(
              HasConfigRegistrySubKeyOverride()
                  ? GetActiveConfigRegistrySubKey()
                  : nullptr) {
        SetConfigRegistrySubKeyOverrideForTest(
            subkey);
    }

    ~ConfigRegistryOverrideScope() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(
            previous_);
    }

    ConfigRegistryOverrideScope(
        const ConfigRegistryOverrideScope&) =
        delete;
    ConfigRegistryOverrideScope& operator=(
        const ConfigRegistryOverrideScope&) =
        delete;
    ConfigRegistryOverrideScope(
        ConfigRegistryOverrideScope&&) =
        delete;
    ConfigRegistryOverrideScope& operator=(
        ConfigRegistryOverrideScope&&) =
        delete;

private:
    const wchar_t* const previous_;
};

class FocusTestRegistry final {
public:
    explicit FocusTestRegistry(std::wstring name, HKEY parent = HKEY_CURRENT_USER)
        : name_(L"Software\\" + std::move(name)),
          parent_(parent),
          config_override_(
              kDefaultConfigRegSubKey) {
        DWORD disposition = 0;
        QIQI_TEST_CHECK(::RegCreateKeyExW(parent_, name_.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
            KEY_ALL_ACCESS, nullptr, key_.Put(), &disposition) == ERROR_SUCCESS);
        QIQI_TEST_CHECK(disposition == REG_CREATED_NEW_KEY);
        QIQI_TEST_CHECK(::RegOverridePredefKey(HKEY_CURRENT_USER, key_.Get()) == ERROR_SUCCESS);
    }
    ~FocusTestRegistry() noexcept {
        QIQI_TEST_CHECK_CLEANUP(::RegOverridePredefKey(HKEY_CURRENT_USER,
            parent_ == HKEY_CURRENT_USER ? nullptr : parent_) == ERROR_SUCCESS);
        key_.Reset();
        QIQI_TEST_CHECK_CLEANUP(::RegDeleteTreeW(parent_, name_.c_str()) == ERROR_SUCCESS);
    }
    FocusTestRegistry(const FocusTestRegistry&) = delete;
    FocusTestRegistry& operator=(const FocusTestRegistry&) = delete;
    FocusTestRegistry(FocusTestRegistry&&) = delete;
    FocusTestRegistry& operator=(FocusTestRegistry&&) = delete;
    HKEY Get() const noexcept { return key_.Get(); }
private:
    const std::wstring name_;
    const HKEY parent_; // A nested regression fixture borrows its outer fixture's key.
    ScopedRegKey key_;
    const ConfigRegistryOverrideScope
        config_override_;
};

class FocusTestEnvironment final {
public:
    explicit FocusTestEnvironment(bool show_status_bar, HKEY registry_parent = HKEY_CURRENT_USER)
        : directory(std::filesystem::current_path() /
            std::format(L"qiqi-focus-test-{}-{}", ::GetCurrentProcessId(), ::GetTickCount64())),
          registry_(directory.filename().wstring(), registry_parent) {
        QIQI_TEST_CHECK(std::filesystem::create_directory(directory));
        wchar_t* previous = nullptr;
        size_t length = 0;
        QIQI_TEST_CHECK(_wdupenv_s(&previous, &length, L"LOCALAPPDATA") == 0);
        appdata_.reset(previous);
        QIQI_TEST_CHECK(_wputenv_s(L"LOCALAPPDATA", directory.c_str()) == 0);
        test_local_.emplace(directory.c_str());
        config.primary_dict = PrimaryDict::BuiltinOnly;
        config.enable_jidian_extra = false;
        config.dynamic_phrase_freq = false;
        config.show_status_bar = show_status_bar;
        QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    }
    ~FocusTestEnvironment() noexcept {
        const int environment_error = _wputenv_s(L"LOCALAPPDATA", appdata_ ? appdata_.get() : L"");
        if (environment_error != 0) {
            std::fprintf(stderr, "[FAIL] Restoring focus test environment failed (error=%d).\n", environment_error);
            std::abort();
        }
        std::error_code error;
        try {
            std::filesystem::remove_all(directory, error);
        } catch (const std::bad_alloc&) {
            std::fputs("[FAIL] Focus test directory cleanup allocation failed.\n", stderr);
            std::abort();
        } catch (const std::filesystem::filesystem_error& failure) {
            std::fprintf(stderr, "[FAIL] Focus test cleanup failed (error=%d).\n", failure.code().value());
            std::abort();
        }
        if (error) {
            std::fprintf(stderr, "[FAIL] Focus test cleanup failed (error=%d).\n", error.value());
            std::abort();
        }
    }
    FocusTestEnvironment(const FocusTestEnvironment&) = delete;
    FocusTestEnvironment& operator=(const FocusTestEnvironment&) = delete;
    FocusTestEnvironment(FocusTestEnvironment&&) = delete;
    FocusTestEnvironment& operator=(FocusTestEnvironment&&) = delete;
    const std::filesystem::path directory;
    QiQiConfig config{};
private:
    const FocusTestRegistry registry_;
    std::unique_ptr<wchar_t, decltype(&std::free)> appdata_{nullptr, &std::free};
    std::optional<ScopedTestLocalAppData> test_local_;
};

ULONG ObserveBenchmarkMetric(EVENT_RECORD& record) {
    monitor::MetricRecord decoded;
    const ULONG error = monitor::DecodeMetricEvent(record, 1, decoded);
    if (error != ERROR_SUCCESS) return error;
    if (const auto* event = std::get_if<metrics::Event>(&decoded.payload)) {
        if (event->phase != metrics::Phase::Complete || event->outcome != metrics::Outcome::Success ||
            event->mode != metrics::Mode::FocusGained || event->source != metrics::Source::KeyEvent)
            return ERROR_INVALID_DATA;
        ++focus_benchmark->events;
    }
    return focus_benchmark->aggregator.Consume(decoded);
}

void ExerciseFocusBenchmark() {
    const FocusTestEnvironment environment(false);
    const auto module = LoadImeModule(focus_benchmark->dll);
    const auto factory = GetImeFactory(module.Get());
    ComPtr<ITfTextInputProcessorEx> service;
    QIQI_TEST_CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(&service)) == S_OK);
    const auto manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    const auto deactivate = gsl::finally([&]() noexcept { QIQI_TEST_CHECK(service->Deactivate() == S_OK); });
    ComPtr<ITfKeyEventSink> keys;
    QIQI_TEST_CHECK(service.As(&keys) == S_OK);
    for (size_t index = 0; index < kFocusBenchmarkWarmup; ++index)
        QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK);
    auto& durations = focus_benchmark->durations;
    durations.resize(kFocusBenchmarkSamples);
    for (auto& duration : durations) {
        metrics::ClockReading start{};
        metrics::ClockReading end{};
        QIQI_TEST_CHECK(metrics::ReadClock(start) == S_OK);
        const HRESULT result = keys->OnSetFocus(TRUE);
        QIQI_TEST_CHECK(metrics::ReadClock(end) == S_OK);
        QIQI_TEST_CHECK(result == S_OK);
        QIQI_TEST_CHECK(metrics::ElapsedNanoseconds(start, end, duration) == S_OK);
    }
}

ULONG ObserveFocusMetric(EVENT_RECORD& record) {
    monitor::MetricRecord decoded;
    const ULONG error = monitor::DecodeMetricEvent(record, 1, decoded);
    if (error != ERROR_SUCCESS) return error;
    return focus_metric_queue->Push(decoded);
}

ULONG ObserveInputMetric(EVENT_RECORD& record) {
    monitor::MetricRecord decoded;
    const ULONG error =
        monitor::DecodeMetricEvent(
            record, 1, decoded);
    if (error != ERROR_SUCCESS) {
        return error;
    }
    return input_metric_queue->Push(
        decoded);
}

void ExerciseInputMetrics() {
    FocusTestEnvironment environment(
        false);
    environment.config.primary_dict =
        PrimaryDict::Jidian;
    QIQI_TEST_CHECK(
        SaveConfigToRegistry(
            environment.config));
    const auto service =
        MakeComObject<QiQiTextService>(
            g_dll_instance);
    const auto manager =
        MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(
        service->Activate(
            manager.Get(),
            1) == S_OK);
    const auto deactivate =
        gsl::finally(
            [&]() noexcept {
                QIQI_TEST_CHECK_CLEANUP(
                    service->Deactivate() ==
                    S_OK);
            });
    ComPtr<ITfKeyEventSink> keys;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            service.As(&keys)));
    const auto context =
        MakeComObject<MockTfContext>();
    bool nested_key_seen = false;
    context->query_interface_observer_ = [&](REFIID iid) {
        if (iid == IID_ITfCompartmentMgr && !std::exchange(nested_key_seen, true)) {
            BOOL nested_eaten = TRUE;
            QIQI_TEST_CHECK(keys->OnKeyDown(nullptr, VK_F24, 0, &nested_eaten) == S_OK && !nested_eaten);
        }
    };
    BOOL eaten = FALSE;
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            'A',
            0,
            &eaten) == S_OK &&
        eaten && nested_key_seen);
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            'B',
            0,
            &eaten) == S_OK &&
        eaten);
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            VK_BACK,
            0,
            &eaten) == S_OK &&
        eaten);
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            VK_SPACE,
            0,
            &eaten) == S_OK &&
        eaten);
    QIQI_TEST_CHECK(
        context->range_->text_ ==
        L"工");
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            'W',
            0,
            &eaten) == S_OK &&
        eaten);
    context->range_->set_text_result_ =
        S_FALSE;
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            VK_SPACE,
            0,
            &eaten) == S_OK &&
        eaten);
    context->range_->set_text_result_ =
        S_OK;
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            'W',
            0,
            &eaten) == S_OK &&
        eaten);
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            VK_CAPITAL,
            0,
            &eaten) == S_OK &&
        !eaten);
    QIQI_TEST_CHECK(
        keys->OnKeyDown(
            context.Get(),
            'W',
            0,
            &eaten) == S_OK &&
        eaten);

    const auto rejected_service =
        MakeComObject<QiQiTextService>(
            g_dll_instance);
    const auto rejected_manager =
        MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(
        rejected_service->Activate(
            rejected_manager.Get(),
            2) == S_OK);
    ComPtr<ITfKeyEventSink>
        rejected_keys;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            rejected_service.As(
                &rejected_keys)));
    const auto rejected_context =
        MakeComObject<MockTfContext>();
    rejected_context
        ->edit_session_request_result_ =
        E_ACCESSDENIED;
    QIQI_TEST_CHECK(
        rejected_keys->OnKeyDown(
            rejected_context.Get(),
            'A',
            0,
            &eaten) == S_OK &&
        eaten);
    QIQI_TEST_CHECK(
        rejected_service
            ->Deactivate() ==
        S_OK);

    const auto stale_queue =
        std::make_shared<
            MockEditSessionQueue>();
    const auto stale_context =
        MakeComObject<MockTfContext>(
            stale_queue);
    const auto stale_service =
        MakeComObject<QiQiTextService>(
            g_dll_instance);
    const auto stale_manager =
        MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(
        stale_service->Activate(
            stale_manager.Get(),
            3) == S_OK);
    ComPtr<ITfKeyEventSink>
        stale_keys;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            stale_service.As(
                &stale_keys)));
    QIQI_TEST_CHECK(
        stale_keys->OnKeyDown(
            stale_context.Get(),
            'A',
            0,
            &eaten) == S_OK &&
        eaten);
    QIQI_TEST_CHECK(
        stale_queue->PendingCount() ==
        1);
    QIQI_TEST_CHECK(
        stale_service->Deactivate() ==
        S_OK);
    QIQI_TEST_CHECK(
        stale_queue->RunNext() ==
            S_OK &&
        stale_queue->PendingCount() ==
            0);

    const auto rejected_edit_queue =
        std::make_shared<
            MockEditSessionQueue>();
    const auto rejected_edit_context =
        MakeComObject<MockTfContext>(
            rejected_edit_queue);
    const auto rejected_edit_service =
        MakeComObject<QiQiTextService>(
            g_dll_instance);
    const auto
        rejected_edit_manager =
            MakeComObject<
                MockTfThreadMgr>();
    QIQI_TEST_CHECK(
        rejected_edit_service->Activate(
            rejected_edit_manager.Get(),
            5) == S_OK);
    ComPtr<ITfKeyEventSink>
        rejected_edit_keys;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            rejected_edit_service.As(
                &rejected_edit_keys)));
    QIQI_TEST_CHECK(
        rejected_edit_keys
                ->OnKeyDown(
                    rejected_edit_context
                        .Get(),
                    'A',
                    0,
                    &eaten) ==
            S_OK &&
        eaten);
    rejected_edit_context
        ->status_read_only_ = true;
    QIQI_TEST_CHECK(
        rejected_edit_queue
                ->RunNext() ==
            S_OK &&
        rejected_edit_queue
                ->PendingCount() ==
            0);
    QIQI_TEST_CHECK(
        rejected_edit_service
            ->Deactivate() ==
        S_OK);

    const auto abandoned_queue =
        std::make_shared<
            MockEditSessionQueue>();
    const auto abandoned_context =
        MakeComObject<MockTfContext>(
            abandoned_queue);
    const auto abandoned_service =
        MakeComObject<QiQiTextService>(
            g_dll_instance);
    const auto abandoned_manager =
        MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(
        abandoned_service->Activate(
            abandoned_manager.Get(),
            4) == S_OK);
    ComPtr<ITfKeyEventSink>
        abandoned_keys;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            abandoned_service.As(
                &abandoned_keys)));
    QIQI_TEST_CHECK(
        abandoned_keys->OnKeyDown(
            abandoned_context.Get(),
            'A',
            0,
            &eaten) == S_OK &&
        eaten);
    QIQI_TEST_CHECK(
        abandoned_queue
                ->PendingCount() ==
            1 &&
        abandoned_queue
                ->ClearForCleanup() ==
            S_OK);
    QIQI_TEST_CHECK(
        abandoned_service
            ->Deactivate() ==
        S_OK);
}

void ExerciseFocusMetrics() {
    FocusTestEnvironment environment(true);
    auto& config = environment.config;
    // Keep the test override in this module; loaded-DLL behavior is covered
    // separately by RunFocusEnvironmentIsolationTest.
    const auto service =
        MakeComObject<QiQiTextService>(
            g_dll_instance);
    const auto manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    const auto deactivate = gsl::finally([&]() noexcept { QIQI_TEST_CHECK(service->Deactivate() == S_OK); });
    ComPtr<ITfKeyEventSink> keys;
    ComPtr<ITfThreadMgrEventSink> documents;
    QIQI_TEST_CHECK(service.As(&keys) == S_OK && service.As(&documents) == S_OK);
    const auto document = MakeComObject<MockTfDocumentMgr>();
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK);
    QIQI_TEST_CHECK(manager->global_pos_compartment_);
    manager->global_pos_compartment_->last_val_ = gsl::narrow_cast<LONG>(MAKELONG(137, 149));
    QIQI_TEST_CHECK(documents->OnSetFocus(document.Get(), nullptr) == S_OK);
    ++config.page_size;
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK);
    config.user_dict_path = (environment.directory / L"missing.txt").wstring();
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK);
    config.user_dict_path.clear();
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK);
    const auto position = manager->global_pos_compartment_;
    QIQI_TEST_CHECK(position);
    position->get_value_result_ = E_ACCESSDENIED;
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK);
    position->get_value_result_ = S_OK;
    bool nested = false;
    position->get_value_callback_ = [&]() {
        if (std::exchange(nested, true)) return;
        QIQI_TEST_CHECK(keys->OnSetFocus(FALSE) == S_OK);
    };
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK && nested);
    bool cancelled = false;
    position->get_value_callback_ = [&]() {
        if (std::exchange(cancelled, true)) return;
        QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    };
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK && cancelled);
    position->get_value_callback_ = {};
    QIQI_TEST_CHECK(keys->OnSetFocus(TRUE) == S_OK);
}

struct HostProcess {
    ScopedKernelHandle ready;
    ScopedKernelHandle proceed;
    ScopedKernelHandle process;
    ScopedKernelHandle thread;
    ScopedFileHandle output;
    std::filesystem::path output_path;
    DWORD pid = 0;
};

HostProcess StartHost(const std::wstring& base, const std::filesystem::path& directory, HANDLE job) {
    HostProcess host;
    host.ready.Reset(::CreateEventW(nullptr, TRUE, FALSE, (L"Local\\" + base + L".ready").c_str()));
    host.proceed.Reset(::CreateEventW(nullptr, FALSE, FALSE, (L"Local\\" + base + L".proceed").c_str()));
    QIQI_TEST_CHECK(host.ready && host.proceed);
    const auto executable = GetModuleFilePath(nullptr);
    std::wstring command = std::format(L"\"{}\" --etw-host \"{}\" \"{}\"",
                                       executable.wstring(), base, directory.wstring());
    host.output_path =
        directory /
        (base + L".diagnostics.log");
    SECURITY_ATTRIBUTES output_attributes{
        .nLength = sizeof(output_attributes),
        .bInheritHandle = TRUE,
    };
    host.output.Reset(
        ::CreateFileW(
            host.output_path.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ |
                FILE_SHARE_WRITE,
            &output_attributes,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr));
    QIQI_TEST_CHECK(host.output);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput =
        ::GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput =
        host.output.Get();
    startup.hStdError =
        host.output.Get();
    PROCESS_INFORMATION info{};
    QIQI_TEST_CHECK(::CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                                    CREATE_SUSPENDED, nullptr, nullptr, &startup, &info));
    host.process.Reset(info.hProcess);
    host.thread.Reset(info.hThread);
    host.pid = info.dwProcessId;
    QIQI_TEST_CHECK(::AssignProcessToJobObject(job, host.process.Get()));
    return host;
}

void ResumeHost(const HostProcess& host) {
    QIQI_TEST_CHECK(::ResumeThread(host.thread.Get()) != std::numeric_limits<DWORD>::max());
    QIQI_TEST_CHECK(::WaitForSingleObject(host.ready.Get(), 30'000) == WAIT_OBJECT_0);
}

void LogEtwHostStage(
    const char* stage) {
    std::cerr
        << "[ETW-HOST-STAGE] "
        << stage
        << '\n';
    std::cerr.flush();
}

void ReadHostDiagnostics(
    HostProcess& host) {
    if (host.output) {
        ::FlushFileBuffers(
            host.output.Get());
        host.output.Reset();
    }
    std::string diagnostics;
    const HRESULT read_result =
        ReadFileToUtf8StringResult(
            host.output_path,
            diagnostics);
    std::cerr
        << "[ETW-HOST-DIAGNOSTICS] pid="
        << host.pid
        << "; ";
    if (SUCCEEDED(
            read_result)) {
        std::cerr
            << diagnostics;
    } else {
        std::cerr
            << "<unavailable hr=0x"
            << std::hex
            << gsl::narrow_cast<
                   uint32_t>(
                   read_result)
            << std::dec
            << '>';
    }
    std::cerr << '\n';
}

void FinishHost(
    HostProcess& host) {
    QIQI_TEST_CHECK(::SetEvent(host.proceed.Get()));
    constexpr DWORD kHostExitGraceMs =
        45'000;
    const DWORD exited =
        ::WaitForSingleObject(
            host.process.Get(),
            kHostExitGraceMs);
    if (exited != WAIT_OBJECT_0) {
        ReadHostDiagnostics(host);
    }
    QIQI_TEST_CHECK(exited == WAIT_OBJECT_0);
    DWORD exit_code = 1;
    QIQI_TEST_CHECK(
        ::GetExitCodeProcess(
            host.process.Get(),
            &exit_code));
    if (exit_code != 0) {
        ReadHostDiagnostics(host);
        std::cerr
            << "[FAIL] ETW child pid="
            << host.pid
            << " exited with 0x"
            << std::hex
            << exit_code
            << std::dec
            << '\n';
    } else {
        host.output.Reset();
    }
    QIQI_TEST_CHECK(exit_code == 0);
}

struct LogRecord {
    DWORD pid;
    UCHAR level;
    UCHAR opcode;
    uint64_t keyword;
    GUID activity_id;
    GUID related_activity_id;
    std::string message;
};

struct Collector {
    std::array<DWORD, 2> pids{};
    std::vector<LogRecord> records;
    ULONG error = ERROR_SUCCESS;
};

void WINAPI CollectEvent(EVENT_RECORD* event) {
    if (!::IsEqualGUID(event->EventHeader.ProviderId, kProvider)) return;
    auto& collector = *static_cast<Collector*>(event->UserContext);
    if (event->EventHeader.ProcessId != gsl::at(collector.pids, 0) &&
        event->EventHeader.ProcessId != gsl::at(collector.pids, 1)) {
        collector.error = ERROR_INVALID_DATA;
        return;
    }
    PROPERTY_DATA_DESCRIPTOR property{};
    property.PropertyName = reinterpret_cast<ULONGLONG>(L"message");
    property.ArrayIndex = std::numeric_limits<ULONG>::max();
    ULONG size = 0;
    ULONG error = ::TdhGetPropertySize(event, 0, nullptr, 1, &property, &size);
    if (error != ERROR_SUCCESS) {
        collector.error = error;
        return;
    }
    std::vector<BYTE> bytes(size);
    error = ::TdhGetProperty(event, 0, nullptr, 1, &property, size, bytes.data());
    if (error != ERROR_SUCCESS) {
        collector.error = error;
        return;
    }
    GUID related_id = GUID_NULL;
    if (event->ExtendedData != nullptr && event->ExtendedDataCount > 0) {
        const std::span<const EVENT_HEADER_EXTENDED_DATA_ITEM> ext_items(
            event->ExtendedData, event->ExtendedDataCount);
        for (const auto& item : ext_items) {
            if (item.ExtType == EVENT_HEADER_EXT_TYPE_RELATED_ACTIVITYID &&
                item.DataSize == sizeof(EVENT_EXTENDED_ITEM_RELATED_ACTIVITYID) &&
                item.DataPtr != 0) {
                const auto* rel = reinterpret_cast<const EVENT_EXTENDED_ITEM_RELATED_ACTIVITYID*>(item.DataPtr);
                related_id = rel->RelatedActivityId;
            }
        }
    }
    QIQI_TEST_CHECK(event->EventHeader.TimeStamp.QuadPart > 0);
    collector.records.push_back({
        event->EventHeader.ProcessId,
        event->EventHeader.EventDescriptor.Level,
        event->EventHeader.EventDescriptor.Opcode,
        event->EventHeader.EventDescriptor.Keyword,
        event->EventHeader.ActivityId,
        related_id,
        std::string(bytes.begin(), bytes.end())});
}

void ExerciseLoadedIme(
    QiQiConfig& config,
    bool multiple_instances,
    bool wait_for_unload) {
    auto module = LoadImeModule();
    const auto wait_for_dll_unload =
        gsl::finally(
            [module_handle =
                 module.Get(),
             wait_for_unload]() {
                if (wait_for_unload) {
                    WaitForImeCanUnload(
                        module_handle);
                }
            });
    auto factory = GetImeFactory(module.Get());
    ComPtr<ITfTextInputProcessorEx> first;
    QIQI_TEST_CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(&first)) == S_OK);
    auto first_manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(first->Activate(first_manager.Get(), 1) == S_OK);
    ComPtr<ITfKeyEventSink> first_keys;
    QIQI_TEST_CHECK(first.As(&first_keys) == S_OK);
    QIQI_TEST_CHECK(first_keys->OnSetFocus(TRUE) == S_OK);
    if (multiple_instances) {
        ComPtr<ITfTextInputProcessorEx> second;
        QIQI_TEST_CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(&second)) == S_OK);
        auto second_manager = MakeComObject<MockTfThreadMgr>();
        QIQI_TEST_CHECK(second->Activate(second_manager.Get(), 2) == S_OK);
        ComPtr<ITfKeyEventSink> second_keys;
        QIQI_TEST_CHECK(second.As(&second_keys) == S_OK);
        QIQI_TEST_CHECK(first->Deactivate() == S_OK);
        QIQI_TEST_CHECK(second_keys->OnSetFocus(TRUE) == S_OK);
        QIQI_TEST_CHECK(first->Activate(first_manager.Get(), 1) == S_OK);
        QIQI_TEST_CHECK(first_keys->OnSetFocus(TRUE) == S_OK);

        ++config.page_size;
        QIQI_TEST_CHECK(SaveConfigToRegistry(config));
        QIQI_TEST_CHECK(first_keys->OnSetFocus(TRUE) == S_OK);
        QIQI_TEST_CHECK(second_keys->OnSetFocus(TRUE) == S_OK);
        QIQI_TEST_CHECK(first->Deactivate() == S_OK);
        QIQI_TEST_CHECK(first->Activate(first_manager.Get(), 1) == S_OK);
        QIQI_TEST_CHECK(first_keys->OnSetFocus(TRUE) == S_OK);
        QIQI_TEST_CHECK(second->Deactivate() == S_OK);
    } else {
        std::array<BYTE, 256> clean_kb{};
        QIQI_TEST_CHECK(::SetKeyboardState(clean_kb.data()));
        auto queue = std::make_shared<MockEditSessionQueue>();
        auto context = MakeComObject<MockTfContext>(queue);
        BOOL eaten = FALSE;
        QIQI_TEST_CHECK(first_keys->OnKeyDown(context.Get(), 'A', 0, &eaten) == S_OK && eaten);
        QIQI_TEST_CHECK(queue->PendingCount() == 1 && queue->RunNext() == S_OK);
        context->allow_sync_edit_sessions_ = false;
        QIQI_TEST_CHECK(first->Deactivate() == S_OK);
        QIQI_TEST_CHECK(queue->PendingCount() == 1 && queue->RunNext() == S_OK);
        return;
    }
    QIQI_TEST_CHECK(first->Deactivate() == S_OK);
}

} // namespace

void RunFocusEnvironmentIsolationTest() {
    const TsfTestCaseTrace trace(__func__);
    const FocusTestRegistry outer(std::format(
        L"QiQiIME_FocusIsolationTest_{}_{}", ::GetCurrentProcessId(), ::GetTickCount64()));
    const wchar_t* const previous_subkey = GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(nullptr);
    const auto restore_subkey = gsl::finally([previous_subkey]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous_subkey);
    });
    QIQI_TEST_CHECK(std::wstring_view(GetActiveConfigRegistrySubKey()) == kDefaultConfigRegSubKey);
    QiQiConfig sentinel;
    sentinel.page_size = 9;
    sentinel.underline_style = CompositionUnderlineStyle::Solid;
    QIQI_TEST_CHECK(SaveConfigToRegistry(sentinel));
    ScopedRegKey sentinel_key;
    QIQI_TEST_CHECK(::RegOpenKeyExW(outer.Get(), kDefaultConfigRegSubKey, 0,
        KEY_READ, sentinel_key.Put()) == ERROR_SUCCESS);
    const auto check_sentinel = [&]() {
        DWORD page_size = 0;
        DWORD bytes = sizeof(page_size);
        QIQI_TEST_CHECK(::RegGetValueW(sentinel_key.Get(), nullptr, L"PageSize", RRF_RT_REG_DWORD,
            nullptr, &page_size, &bytes) == ERROR_SUCCESS && page_size == sentinel.page_size);
    };
    for (const bool fail : {false, true}) {
        bool caught = false;
        try {
            FocusTestEnvironment environment(false, outer.Get());
            check_sentinel();
            QiQiConfig active;
            QIQI_TEST_CHECK(LoadConfigFromRegistry(active) && active.page_size == environment.config.page_size);
            environment.config.underline_style = CompositionUnderlineStyle::None;
            QIQI_TEST_CHECK(SaveConfigToRegistry(environment.config));
            const auto module = LoadImeModule();
            const auto factory = GetImeFactory(module.Get());
            ComPtr<ITfDisplayAttributeProvider> provider;
            QIQI_TEST_CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(&provider)) == S_OK);
            ComPtr<ITfDisplayAttributeInfo> info;
            QIQI_TEST_CHECK(provider->GetDisplayAttributeInfo(kGuidDisplayAttributeInput, &info) == S_OK && info);
            TF_DISPLAYATTRIBUTE attribute{};
            // The production DLL uses the durable private registry
            // snapshot even when Broker startup is unavailable.
            QIQI_TEST_CHECK(
                info->GetAttributeInfo(&attribute) ==
                    S_OK &&
                attribute.lsStyle ==
                    TF_LS_NONE);
            check_sentinel();
            if (fail) throw std::runtime_error("injected focus fixture failure");
        } catch (const std::runtime_error& error) {
            QIQI_TEST_CHECK(std::string_view(error.what()) == "injected focus fixture failure");
            caught = true;
        }
        QIQI_TEST_CHECK(caught == fail);
        check_sentinel();
        QiQiConfig restored;
        QIQI_TEST_CHECK(LoadConfigFromRegistry(restored) && restored.page_size == sentinel.page_size);
    }
    std::cout << "[PASS] Focus fixtures isolate the executable and loaded DLL, including failure unwinding.\n";
}

int RunFocusBenchmark(const std::filesystem::path& dll, std::wstring_view mode) {
    if (mode != L"off" && mode != L"file") {
        std::cerr << "[FAIL] Focus benchmark mode must be off or file.\n";
        return 1;
    }
    FocusBenchmarkState state;
    state.dll = dll;
    focus_benchmark = &state;
    const auto reset = gsl::finally([]() noexcept { focus_benchmark = nullptr; });
    if (mode == L"file") {
        QIQI_TEST_CHECK(state.aggregator.BeginCapture(1) == ERROR_SUCCESS);
        const int result = RunMetricsEtwTest(ObserveBenchmarkMetric, ExerciseFocusBenchmark);
        if (result != 0) return result;
        QIQI_TEST_CHECK(state.events == 3 * (kFocusBenchmarkSamples + kFocusBenchmarkWarmup));
        QIQI_TEST_CHECK(state.aggregator.Stop(::GetTickCount64()) == ERROR_SUCCESS);
        QIQI_TEST_CHECK(!state.aggregator.Status().incomplete);
    } else {
        QIQI_TEST_CHECK(log::EnsureInitialized());
        const auto shutdown = gsl::finally([]() noexcept { log::Shutdown(); });
        QIQI_TEST_CHECK(!log::MetricsEnabled());
        const uint64_t generation = log::MetricsCaptureGeneration();
        ExerciseFocusBenchmark();
        QIQI_TEST_CHECK(!log::MetricsEnabled() && log::MetricsCaptureGeneration() == generation);
    }
    auto& durations = state.durations;
    QIQI_TEST_CHECK(durations.size() == kFocusBenchmarkSamples);
    std::sort(durations.begin(), durations.end());
    const auto percentile = [&](size_t percent) noexcept {
        return gsl::at(durations, (durations.size() * percent + 99) / 100 - 1);
    };
    std::cout << std::format(
        "[BENCH] {{\"schema\":1,\"metric\":\"focus-gained\",\"mode\":\"{}\",\"samples\":{},"
        "\"warmup\":{},\"p50_ns\":{},\"p95_ns\":{},\"p99_ns\":{},\"maximum_ns\":{},"
        "\"events\":{},\"incomplete\":false}}\n",
        mode == L"off" ? "off" : "private-etl", durations.size(), kFocusBenchmarkWarmup,
        percentile(50), percentile(95), percentile(99), durations.back(), state.events);
    return 0;
}

int RunFocusMetricsEtwTest() {
    monitor::MetricQueue queue;
    QIQI_TEST_CHECK(queue.BeginCapture(1) == ERROR_SUCCESS);
    focus_metric_queue = &queue;
    const auto reset = gsl::finally([]() noexcept { focus_metric_queue = nullptr; });
    const int result = RunMetricsEtwTest(ObserveFocusMetric, ExerciseFocusMetrics);
    if (result != 0) return result;
    queue.EndCapture();
    const auto records = queue.Take();
    monitor::MetricAggregator aggregator;
    QIQI_TEST_CHECK(aggregator.BeginCapture(1) == ERROR_SUCCESS);
    std::vector<metrics::Event> events;
    GUID instance{};
    uint64_t service_id = 0;
    for (const auto& record : records) {
        QIQI_TEST_CHECK(record.pid == ::GetCurrentProcessId());
        QIQI_TEST_CHECK(aggregator.Consume(record) == ERROR_SUCCESS);
        if (const auto* event = std::get_if<metrics::Event>(&record.payload)) {
            QIQI_TEST_CHECK(event->phase == metrics::Phase::Complete && event->duration_ns.has_value());
            QIQI_TEST_CHECK(event->operation_id != 0 && event->activity_id != GUID_NULL);
            if (events.empty()) {
                instance = event->instance_id;
                service_id = event->service_id;
            }
            QIQI_TEST_CHECK(event->instance_id == instance && event->service_id == service_id);
            events.push_back(*event);
        }
    }
    QIQI_TEST_CHECK(
        instance ==
            metrics::ModuleInstance().id &&
        service_id != 0);
    QIQI_TEST_CHECK(events.size() == 25);
    size_t successes = 0;
    size_t failures = 0;
    size_t coded_failures = 0;
    size_t stale = 0;
    size_t cancelled = 0;
    for (const auto& event : events) {
        switch (event.outcome) {
            case metrics::Outcome::Success: ++successes; break;
            case metrics::Outcome::Failure:
                ++failures;
                if (event.error_domain == metrics::ErrorDomain::HResult) {
                    ++coded_failures;
                    QIQI_TEST_CHECK(event.error_code == gsl::narrow_cast<uint32_t>(E_ACCESSDENIED));
                } else {
                    QIQI_TEST_CHECK(event.error_domain == metrics::ErrorDomain::None && event.error_code == 0);
                }
                break;
            case metrics::Outcome::Stale: ++stale; break;
            case metrics::Outcome::Cancelled: ++cancelled; break;
            default: QIQI_TEST_CHECK(false); break;
        }
        if (event.metric == metrics::Metric::FocusTotal) {
            QIQI_TEST_CHECK(event.parent_operation_id == 0);
        } else {
            QIQI_TEST_CHECK(event.mode == metrics::Mode::FocusGained);
            const auto parent = std::find_if(events.begin(), events.end(), [&](const auto& candidate) {
                return candidate.operation_id == event.parent_operation_id;
            });
            QIQI_TEST_CHECK(parent != events.end() && parent->metric == metrics::Metric::FocusTotal &&
                parent->source == event.source && parent->mode == event.mode &&
                parent->activity_id == event.activity_id);
        }
    }
    QIQI_TEST_CHECK(successes == 17 && failures == 4 && coded_failures == 2 && stale == 2 && cancelled == 2);
    QIQI_TEST_CHECK(aggregator.Stop(::GetTickCount64()) == ERROR_SUCCESS);
    QIQI_TEST_CHECK(aggregator.UpdateQueueStatus(queue.Status()) == ERROR_SUCCESS);
    QIQI_TEST_CHECK(!aggregator.Status().incomplete && aggregator.Status().remembered_operations == 25);
    const monitor::MetricDimension gained{::GetCurrentProcessId(), instance, service_id,
        metrics::Metric::FocusTotal, metrics::Mode::FocusGained, metrics::Source::KeyEvent};
    const auto summary = aggregator.Snapshot(gained, monitor::MetricView::Cumulative);
    QIQI_TEST_CHECK(summary && summary->intents == 7 && summary->success.Samples() == 3 &&
        summary->failure.Samples() == 2 && summary->Count(metrics::Outcome::Stale) == 1 &&
        summary->Count(metrics::Outcome::Cancelled) == 1 && summary->FailureRate().has_value());
    std::cout << "[PASS] Real IME focus metrics -> TDH -> queue -> aggregation.\n";
    return 0;
}

int RunInputMetricsEtwTest() {
    monitor::MetricQueue queue;
    QIQI_TEST_CHECK(
        queue.BeginCapture(1) ==
        ERROR_SUCCESS);
    input_metric_queue = &queue;
    const auto reset =
        gsl::finally(
            []() noexcept {
                input_metric_queue =
                    nullptr;
            });
    const int result =
        RunMetricsEtwTest(
            ObserveInputMetric,
            ExerciseInputMetrics);
    if (result != 0) {
        return result;
    }
    queue.EndCapture();
    const auto records = queue.Take();
    monitor::MetricAggregator
        aggregator;
    QIQI_TEST_CHECK(
        aggregator.BeginCapture(1) ==
        ERROR_SUCCESS);
    std::vector<metrics::Event> events;
    std::set<uint64_t> edit_begins;
    std::set<uint64_t> edit_ends;
    for (const auto& record : records) {
        QIQI_TEST_CHECK(
            record.pid ==
            ::GetCurrentProcessId());
        QIQI_TEST_CHECK(
            aggregator.Consume(record) ==
            ERROR_SUCCESS);
        if (const auto* event =
                std::get_if<
                    metrics::Event>(
                    &record.payload)) {
            if (event->phase ==
                metrics::Phase::Begin) {
                QIQI_TEST_CHECK(
                    event->metric ==
                        metrics::Metric::
                            EditSession &&
                    event->outcome ==
                        metrics::Outcome::
                            Unspecified &&
                    !event->duration_ns);
                edit_begins.insert(
                    event->operation_id);
            } else {
                QIQI_TEST_CHECK(
                    event->duration_ns
                        .has_value());
                if (event->phase ==
                    metrics::Phase::
                        End) {
                    QIQI_TEST_CHECK(
                        event->metric ==
                        metrics::Metric::
                            EditSession);
                    edit_ends.insert(
                        event
                            ->operation_id);
                }
            }
            events.push_back(*event);
        }
    }
    QIQI_TEST_CHECK(!events.empty());
    const auto find_parent =
        [&](const metrics::Event&
                child) {
            return std::ranges::
                find_if(
                    events,
                    [&](const auto&
                            candidate) {
                        return candidate
                                   .operation_id ==
                               child
                                   .parent_operation_id;
                    });
        };
    std::array<size_t, 10> metric_counts{};
    uint64_t candidate_work = 0;
    uint64_t mapped_cache_hits = 0;
    size_t edit_failures = 0;
    size_t edit_stale = 0;
    size_t edit_incomplete = 0;
    size_t edit_rejected = 0;
    size_t commit_failures = 0;
    for (const auto& event : events) {
        if (event.phase ==
            metrics::Phase::Begin) {
            continue;
        }
        ++gsl::at(
            metric_counts,
            std::to_underlying(
                event.metric));
        QIQI_TEST_CHECK(
            event.instance_id ==
                metrics::
                    ModuleInstance()
                        .id &&
            event.service_id != 0);
        if (event.metric ==
            metrics::Metric::
                CandidateQuery) {
            QIQI_TEST_CHECK(
                event.work
                        .candidate_count >
                    0 &&
                event.work.work_items >
                    0);
            candidate_work +=
                event.work.work_items;
            mapped_cache_hits +=
                event.work.cache_hits;
            QIQI_TEST_CHECK(
                event.outcome ==
                    metrics::Outcome::
                        Success ||
                (event.outcome ==
                     metrics::Outcome::
                         Incomplete &&
                 event.work.truncation ==
                     metrics::TruncationReason::
                         CandidateLimit));
            const auto parent =
                find_parent(event);
            QIQI_TEST_CHECK(
                parent != events.end() &&
                parent->metric ==
                    metrics::Metric::
                        KeyCallback &&
                parent->outcome ==
                    metrics::Outcome::
                        Success);
        } else if (
            event.metric ==
                metrics::Metric::
                    CandidateUpdate ||
            event.metric ==
                metrics::Metric::
                    EditSession ||
            event.metric ==
                metrics::Metric::
                    Commit) {
            QIQI_TEST_CHECK(
                event.outcome ==
                    metrics::Outcome::
                        Success ||
                (event.outcome ==
                     metrics::Outcome::
                         Failure &&
                 (event.metric ==
                      metrics::Metric::
                          EditSession ||
                  event.metric ==
                      metrics::Metric::
                          Commit)) ||
                (event.metric ==
                     metrics::Metric::
                         EditSession &&
                 (event.outcome ==
                      metrics::Outcome::
                          Stale ||
                  event.outcome ==
                      metrics::Outcome::
                          Incomplete ||
                  event.outcome ==
                      metrics::Outcome::
                          Rejected)));
            if (event.metric ==
                    metrics::Metric::
                        EditSession) {
                edit_failures +=
                    event.outcome ==
                    metrics::Outcome::
                        Failure;
                edit_stale +=
                    event.outcome ==
                    metrics::Outcome::
                        Stale;
                edit_incomplete +=
                    event.outcome ==
                    metrics::Outcome::
                        Incomplete;
                edit_rejected +=
                    event.outcome ==
                    metrics::Outcome::
                        Rejected;
                if (event.outcome ==
                        metrics::Outcome::
                            Failure) {
                    QIQI_TEST_CHECK(
                        event.error_domain ==
                            metrics::ErrorDomain::
                                HResult &&
                        event.error_code !=
                            0);
                }
            }
            if (event.metric ==
                    metrics::Metric::
                        Commit &&
                event.outcome ==
                    metrics::Outcome::
                        Failure) {
                ++commit_failures;
                QIQI_TEST_CHECK(
                    event.error_domain ==
                        metrics::ErrorDomain::
                            HResult &&
                    event.error_code ==
                        gsl::narrow_cast<
                            uint32_t>(
                            S_FALSE));
            }
            const auto parent =
                find_parent(event);
            QIQI_TEST_CHECK(
                event.parent_operation_id !=
                    0 &&
                parent != events.end() &&
                parent->metric ==
                    metrics::Metric::
                        KeyCallback);
        }
    }
    for (const auto metric :
         {
             metrics::Metric::
                 KeyCallback,
             metrics::Metric::
                 CandidateQuery,
             metrics::Metric::
                 CandidateUpdate,
             metrics::Metric::
                 EditSession,
             metrics::Metric::Commit,
             metrics::Metric::Cleanup,
         }) {
        QIQI_TEST_CHECK(
            gsl::at(
                metric_counts,
                std::to_underlying(
                    metric)) >
            0);
    }
    QIQI_TEST_CHECK(
        candidate_work > 0 &&
        mapped_cache_hits > 0);
    QIQI_TEST_CHECK(
        edit_failures == 2 &&
        edit_stale == 1 &&
        edit_incomplete == 1 &&
        edit_rejected == 1 &&
        commit_failures == 1);
    QIQI_TEST_CHECK(
        !edit_begins.empty() &&
        edit_begins ==
            edit_ends);
    QIQI_TEST_CHECK(
        aggregator.Stop(
            ::GetTickCount64()) ==
        ERROR_SUCCESS);
    QIQI_TEST_CHECK(
        aggregator.UpdateQueueStatus(
            queue.Status()) ==
        ERROR_SUCCESS);
    const auto metric_status =
        aggregator.Status();
    QIQI_TEST_CHECK(
        metric_status.incomplete &&
        metric_status.pending == 0 &&
        metric_status.unmatched_ends ==
            0 &&
        !metric_status.queue.incomplete);
    std::cout
        << "[PASS] Real IME key/query/edit/presentation/commit/cleanup metrics -> TDH -> queue -> aggregation.\n";
    return 0;
}

void RunTsfEtwHostScenario(const wchar_t* event_base, const wchar_t* parent_directory) {
    QIQI_TEST_CHECK(!::IsDebuggerPresent());
    LogEtwHostStage("entry");
    const std::wstring base(event_base);
    const ScopedKernelHandle ready(::OpenEventW(EVENT_MODIFY_STATE, FALSE, (L"Local\\" + base + L".ready").c_str()));
    const ScopedKernelHandle proceed(::OpenEventW(SYNCHRONIZE, FALSE, (L"Local\\" + base + L".proceed").c_str()));
    QIQI_TEST_CHECK(ready && proceed);
    const auto directory = std::filesystem::path(parent_directory) / std::to_wstring(::GetCurrentProcessId());
    QIQI_TEST_CHECK(std::filesystem::create_directory(directory));
    QIQI_TEST_CHECK(_wputenv_s(L"LOCALAPPDATA", directory.c_str()) == 0);
    const ScopedTestLocalAppData test_local(directory.c_str());

    const auto key_name = L"Software\\" + base;
    ScopedRegKey isolated_user;
    DWORD disposition = 0;
    QIQI_TEST_CHECK(::RegCreateKeyExW(HKEY_CURRENT_USER, key_name.c_str(), 0, nullptr, 0,
                                     KEY_ALL_ACCESS, nullptr, isolated_user.Put(), &disposition) == ERROR_SUCCESS);
    QIQI_TEST_CHECK(disposition == REG_CREATED_NEW_KEY);
    QIQI_TEST_CHECK(::RegOverridePredefKey(HKEY_CURRENT_USER, isolated_user.Get()) == ERROR_SUCCESS);
    const ConfigRegistryOverrideScope config_override(
        kDefaultConfigRegSubKey);
    const auto restore_registry = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK(::RegOverridePredefKey(HKEY_CURRENT_USER, nullptr) == ERROR_SUCCESS);
        isolated_user.Reset();
        QIQI_TEST_CHECK(::RegDeleteTreeW(HKEY_CURRENT_USER, key_name.c_str()) == ERROR_SUCCESS);
    });
    QiQiConfig config{};
    config.primary_dict = PrimaryDict::BuiltinOnly;
    config.enable_jidian_extra = false;
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    constexpr DWORD legacy_off = std::to_underlying(log::Level::off);
    QIQI_TEST_CHECK(::RegSetKeyValueW(HKEY_CURRENT_USER, GetActiveConfigRegistrySubKey(), L"LogLevel",
        REG_DWORD, &legacy_off, sizeof(legacy_off)) == ERROR_SUCCESS);
    LogEtwHostStage("registry-ready");

    // Load/construct before signalling readiness, so the parent can start ETW after initialization.
    {
        auto module = LoadImeModule();
        const auto wait_for_dll_unload =
            gsl::finally(
                [module_handle =
                     module.Get()]() {
                    WaitForImeCanUnload(
                        module_handle);
                });
        auto factory = GetImeFactory(module.Get());
        ComPtr<ITfTextInputProcessorEx> instance;
        QIQI_TEST_CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(&instance)) == S_OK);
        QIQI_TEST_CHECK(::SetEvent(ready.Get()));
        LogEtwHostStage("ready");
        // Leave room for the parent's trace startup on loaded runners while
        // retaining a child-local bound below CTest's 120-second test timeout.
        QIQI_TEST_CHECK(::WaitForSingleObject(proceed.Get(), 90'000) == WAIT_OBJECT_0);
        LogEtwHostStage("exercise-before-initial");
        ExerciseLoadedIme(
            config,
            true,
            false);
        LogEtwHostStage("exercise-after-initial");
    }
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    LogEtwHostStage("exercise-before-final");
    ExerciseLoadedIme(
        config,
        false,
        true);
    LogEtwHostStage("exercise-after-final");
    QIQI_TEST_CHECK(!log::IsEtwProviderRegistered());
    LogEtwHostStage("exit");
}

int RunTsfEtwIntegrationTests() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    GUID unique{};
    QIQI_TEST_CHECK(::CoCreateGuid(&unique) == S_OK);
    std::array<wchar_t, 40> guid{};
    QIQI_TEST_CHECK(::StringFromGUID2(unique, guid.data(), gsl::narrow_cast<int>(guid.size())) != 0);
    const std::wstring name = std::format(L"QiQiIME.EtwTest.{}.{}", ::GetCurrentProcessId(), guid.data());
    const auto directory = std::filesystem::temp_directory_path() / name;
    QIQI_TEST_CHECK(std::filesystem::create_directory(directory));
    const auto cleanup = gsl::finally([&]() noexcept {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
        QIQI_TEST_CHECK(!error);
    });
    const auto file = directory / L"capture.etl";
    auto properties = MakeTraceProperties(name, file);
    TRACEHANDLE session = 0;
    const ULONG probe = ::StartTraceW(&session, name.c_str(), &properties.properties);
    if (probe == ERROR_ACCESS_DENIED) {
        std::cerr << "[SKIP] ETW integration requires trace-control permissions (StartTraceW error=5).\n";
        return 77;
    }
    CheckEtwStatus(probe, "StartTraceW(probe)");
    std::ignore = StopSession(session, name);

    const ScopedKernelHandle job(::CreateJobObjectW(nullptr, nullptr));
    QIQI_TEST_CHECK(job);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    QIQI_TEST_CHECK(::SetInformationJobObject(job.Get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)));
    auto late = StartHost(name + L".late", directory, job.Get());
    ResumeHost(late);
    properties = MakeTraceProperties(name, file);
    CheckEtwStatus(::StartTraceW(&session, name.c_str(), &properties.properties), "StartTraceW");
    bool active = true;
    const auto stop = gsl::finally([&]() noexcept {
        if (active) {
            std::ignore = StopSession(session, name);
        }
    });
    auto early = StartHost(name + L".early", directory, job.Get());
    std::array<DWORD, 2> pids{late.pid, early.pid};
    EVENT_FILTER_DESCRIPTOR filter{};
    filter.Ptr = reinterpret_cast<ULONGLONG>(pids.data());
    filter.Size = sizeof(pids);
    filter.Type = EVENT_FILTER_TYPE_PID;
    ENABLE_TRACE_PARAMETERS enable{};
    enable.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
    enable.EnableFilterDesc = &filter;
    enable.FilterDescCount = 1;
    CheckEtwStatus(::EnableTraceEx2(session, &kProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_VERBOSE,
                                   std::to_underlying(log::Keyword::Logs), 0, 5'000, &enable), "EnableTraceEx2");
    ResumeHost(early);
    FinishHost(early);
    FinishHost(late);
    properties = StopSession(session, name);
    active = false;
    if (properties.properties.EventsLost != 0 || properties.properties.LogBuffersLost != 0) {
        std::cerr << "ETW counters: events_lost=" << properties.properties.EventsLost
                  << ", buffers_lost=" << properties.properties.LogBuffersLost
                  << ", buffers=" << properties.properties.NumberOfBuffers
                  << ", minimum=" << properties.properties.MinimumBuffers
                  << ", maximum=" << properties.properties.MaximumBuffers << "\n";
    }
    QIQI_TEST_CHECK(properties.properties.EventsLost == 0 && properties.properties.LogBuffersLost == 0);

    Collector collector{pids};
    // The ETW SDK requires this callback union; ProcessTraceMode selects EventRecordCallback.
#pragma warning(suppress : 26476)
    EVENT_TRACE_LOGFILEW logfile{};
    std::wstring filename = file.wstring();
    logfile.LogFileName = filename.data();
    logfile.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD;
    logfile.EventRecordCallback = CollectEvent;
    logfile.Context = &collector;
    TRACEHANDLE reader = ::OpenTraceW(&logfile);
    QIQI_TEST_CHECK(reader != INVALID_PROCESSTRACE_HANDLE);
    const auto close_reader = gsl::finally([&]() noexcept { QIQI_TEST_CHECK(::CloseTrace(reader) == ERROR_SUCCESS); });
    QIQI_TEST_CHECK(::ProcessTrace(&reader, 1, nullptr, nullptr) == ERROR_SUCCESS);
    CheckEtwStatus(collector.error, "TDH decoding/PID filtering");
    for (const DWORD pid : pids) {
        unsigned int focus_count = 0;
        bool after_instance_deactivation = false;
        bool after_reactivation = false;
        bool after_module_reload = false;
        GUID last_deactivate_activity = GUID_NULL;
        GUID cleanup_activity = GUID_NULL;
        GUID cleanup_related = GUID_NULL;
        bool saw_cleanup_start = false;
        bool saw_cleanup_async = false;
        bool saw_cleanup_stop = false;
        for (const auto& record : collector.records) {
            if (record.pid != pid) continue;
            QIQI_TEST_CHECK(record.keyword != 0);
            if (record.message.contains("QiQiTextService::ActivateEx(")) {
                QIQI_TEST_CHECK(record.keyword == std::to_underlying(log::Keyword::Lifecycle));
                QIQI_TEST_CHECK(record.opcode == std::to_underlying(log::Opcode::Start));
                QIQI_TEST_CHECK(record.activity_id != GUID_NULL);
            }
            if (record.message.contains("stage=deactivate-begin")) {
                QIQI_TEST_CHECK(record.keyword == std::to_underlying(log::Keyword::Lifecycle));
                QIQI_TEST_CHECK(record.opcode == std::to_underlying(log::Opcode::Start));
                QIQI_TEST_CHECK(record.activity_id != GUID_NULL);
                last_deactivate_activity = record.activity_id;
            }
            if (record.message.contains("TsfCleanup(") && record.message.contains("stage=created")) {
                QIQI_TEST_CHECK(record.keyword == std::to_underlying(log::Keyword::Composition));
                QIQI_TEST_CHECK(record.opcode == std::to_underlying(log::Opcode::Start));
                QIQI_TEST_CHECK(record.activity_id != GUID_NULL);
                QIQI_TEST_CHECK(record.related_activity_id == last_deactivate_activity);
                cleanup_activity = record.activity_id;
                cleanup_related = record.related_activity_id;
                saw_cleanup_start = true;
            }
            if (record.message.contains("TsfCleanup(") && record.message.contains("stage=async-result, request_hr=0x00000000, session_hr=0x00040300, queued=true")) {
                QIQI_TEST_CHECK(record.keyword == std::to_underlying(log::Keyword::Composition));
                QIQI_TEST_CHECK(record.opcode == std::to_underlying(log::Opcode::Info));
                QIQI_TEST_CHECK(record.activity_id == cleanup_activity);
                saw_cleanup_async = true;
            }
            if (record.message.contains("TsfCleanup(") && record.message.contains("stage=callback-exit")) {
                QIQI_TEST_CHECK(record.keyword == std::to_underlying(log::Keyword::Composition));
                QIQI_TEST_CHECK(record.opcode == std::to_underlying(log::Opcode::Stop));
                QIQI_TEST_CHECK(record.activity_id == cleanup_activity);
                saw_cleanup_stop = true;
            }
            if (!record.message.contains("FocusPerformance(")) continue;
            QIQI_TEST_CHECK(record.level == TRACE_LEVEL_VERBOSE);
            QIQI_TEST_CHECK(record.keyword == std::to_underlying(log::Keyword::Lifecycle));
            QIQI_TEST_CHECK(record.opcode == std::to_underlying(log::Opcode::Stop));
            QIQI_TEST_CHECK(record.activity_id != GUID_NULL);
            ++focus_count;
            after_instance_deactivation |= record.message.contains("id=2,");
            after_reactivation |= record.message.contains("id=3,");
            after_module_reload |= focus_count == 7 && record.message.contains("id=1,");
        }
        QIQI_TEST_CHECK(focus_count == 7 && after_instance_deactivation && after_reactivation && after_module_reload);
        QIQI_TEST_CHECK(saw_cleanup_start && saw_cleanup_async && saw_cleanup_stop && cleanup_related != GUID_NULL);
    }
    std::cout << "[PASS] ETW captured real IME DLL events without a debugger from PIDs "
              << late.pid << " and " << early.pid << "; late enable, instance/module lifetime and ignored legacy LogLevel verified.\n";
    return 0;
}

} // namespace qiqi::test
