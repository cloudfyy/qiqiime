// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/registration.h"
#include "broker/runtime.h"
#include "broker/server.h"
#include "broker/cfgnotify.h"

#include "common/support/guids.h"
#include "common/log/brokerdiag.h"
#include "common/log/logger.h"
#include "common/support/RAII.h"
#include "common/support/comobj.h"
#include "common/support/clioutput.h"
#include "common/platform/brokerctrl.h"

#include <objbase.h>
#include <shellapi.h>
#include <gsl/gsl>
#include <algorithm>
#include <atomic>
#include <array>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace qiqi {

HINSTANCE g_dll_instance = nullptr;
std::atomic<long> g_com_object_count{0};

} // namespace qiqi

#pragma warning(push)
#pragma warning(disable : 26447 26477 26812)
TRACELOGGING_DEFINE_PROVIDER(g_config_broker_provider, "QiQiIME.ConfigBroker.TraceLogging",
    (0x8e7b9d31, 0x5a42, 0x4c81, 0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x11));
#pragma warning(pop)

namespace {

using qiqi::config::BrokerEndpoint;

#ifdef QIQI_BROKER_LOW_READER
constexpr BrokerEndpoint kExecutableEndpoint = BrokerEndpoint::Reader;
#else
constexpr BrokerEndpoint kExecutableEndpoint = BrokerEndpoint::Desktop;
#endif

constexpr DWORD kIdleWaitMs = 15'000;
constexpr ULONGLONG kShutdownWaitMs = 15'000;
constexpr DWORD kShutdownPollMs = 50;
constexpr DWORD kWriteWorkSignaled = WAIT_OBJECT_0 + 1;

struct BrokerArguments {
    std::wstring store_subkey;
    bool embedding = false;
    bool reader = false;
    bool shutdown_requested = false;
    bool shutdown_all = false;
    bool register_requested = false;
    bool unregister_requested = false;
    bool help_requested = false;
    bool invalid = false;
};

void LogOperationResult(
    std::string_view operation,
    HRESULT result) noexcept {
    const auto level =
        FAILED(result)
            ? qiqi::log::Level::err
            : qiqi::log::Level::info;
    QIQI_LOG_CTX(
        level,
        (qiqi::log::LogContext{
            qiqi::log::Keyword::Config}),
        "Broker operation completed "
        "(operation={}, hr=0x{:08X})",
        operation,
        gsl::narrow_cast<unsigned long>(
            result));
}

bool IsSwitch(
    std::wstring_view argument,
    std::wstring_view expected) noexcept {
    return CompareStringOrdinal(
               argument.data(),
               gsl::narrow_cast<int>(
                   argument.size()),
               expected.data(),
               gsl::narrow_cast<int>(
                   expected.size()),
               TRUE) ==
        CSTR_EQUAL;
}

HRESULT ShowHelp() noexcept {
    constexpr std::string_view desktop_help =
        "\r\n"
        "Usage:\r\n"
        "  QiQiIMEConfigBroker.exe -Embedding|/Embedding "
        "[--store-subkey=KEY]\r\n"
        "  QiQiIMEConfigBroker.exe --register|/RegisterServer\r\n"
        "  QiQiIMEConfigBroker.exe --unregister|/UnregisterServer\r\n"
        "  QiQiIMEConfigBroker.exe --shutdown|/Shutdown "
        "[--reader] [--store-subkey=KEY]\r\n"
        "  QiQiIMEConfigBroker.exe --shutdown-all [--store-subkey=KEY]\r\n"
        "  QiQiIMEConfigBroker.exe --help\r\n"
        "\r\n"
        "Options:\r\n"
        "  -Embedding, /Embedding    Run as the COM local server (used by DCOM).\r\n"
        "  --register, /RegisterServer\r\n"
        "                            Register the Broker CLSID, AppID, and proxy.\r\n"
        "  --unregister, /UnregisterServer\r\n"
        "                            Remove Broker registration.\r\n"
        "  --reader                 With --shutdown, stop only the Low read-only endpoint.\r\n"
        "  --shutdown, /Shutdown     Stop only the selected endpoint in this session.\r\n"
        "  --shutdown-all            Stop both endpoints (installer maintenance).\r\n"
        "  --store-subkey=KEY        Use an isolated test registry subkey.\r\n"
        "                            /store-subkey=KEY is also accepted.\r\n"
        "  -h, --help, /Help, /?     Show this help.\r\n";
    constexpr std::string_view reader_help =
        "\r\n"
        "Usage:\r\n"
        "  QiQiIMEConfigBrokerLow.exe -Embedding|/Embedding [--store-subkey=KEY]\r\n"
        "  QiQiIMEConfigBrokerLow.exe --shutdown|/Shutdown [--store-subkey=KEY]\r\n"
        "  QiQiIMEConfigBrokerLow.exe --help\r\n";
    constexpr bool reader = kExecutableEndpoint == BrokerEndpoint::Reader;
    const HRESULT result = qiqi::WriteVersionedConsoleOutput(
        reader ? "QiQiIME Configuration Broker (Low Reader)" : "QiQiIME Configuration Broker",
        reader ? reader_help : desktop_help);
    std::ignore = qiqi::log::CheckHResult(result, "Broker help output");
    return result;
}

HRESULT ParseArguments(
    BrokerArguments& output) noexcept {
    int argument_count = 0;
    wchar_t** const arguments =
        ::CommandLineToArgvW(
            ::GetCommandLineW(),
            &argument_count);
    if (!arguments) {
        return qiqi::LastErrorToHResult();
    }
    const qiqi::ScopedLocalAlloc owner(
        arguments);
    try {
        output.help_requested =
            argument_count <= 1;
        const std::span<wchar_t*> argument_span(
            arguments,
            gsl::narrow_cast<size_t>(
                argument_count));
        constexpr std::wstring_view prefix =
            L"--store-subkey=";
        constexpr std::wstring_view slash_prefix =
            L"/store-subkey=";
        for (int index = 1;
             index < argument_count;
             ++index) {
            const std::wstring_view value(
                 gsl::at(
                     argument_span,
                     gsl::narrow_cast<size_t>(
                         index)));
            if (value.starts_with(prefix)) {
                output.store_subkey.assign(
                    value.substr(
                        prefix.size()));
                continue;
            }
            if (value.size() >=
                    slash_prefix.size() &&
                CompareStringOrdinal(
                    value.data(),
                    gsl::narrow_cast<int>(
                        slash_prefix.size()),
                    slash_prefix.data(),
                    gsl::narrow_cast<int>(
                        slash_prefix.size()),
                    TRUE) ==
                    CSTR_EQUAL) {
                output.store_subkey.assign(
                    value.substr(
                        slash_prefix.size()));
                continue;
            }
            if (IsSwitch(value, L"-h") ||
                IsSwitch(
                    value,
                    L"--help") ||
                IsSwitch(
                    value,
                    L"/Help") ||
                IsSwitch(
                    value,
                    L"/?")) {
                output.help_requested =
                    true;
            } else if (
                IsSwitch(
                    value,
                    L"-Embedding") ||
                IsSwitch(
                    value,
                    L"/Embedding")) {
                output.embedding = true;
            } else if (IsSwitch(value, L"--reader")) {
                output.reader = true;
            } else if (
                IsSwitch(
                    value,
                    L"--shutdown") ||
                IsSwitch(
                    value,
                    L"/Shutdown")) {
                output.shutdown_requested =
                    true;
            } else if (IsSwitch(value, L"--shutdown-all")) {
                output.shutdown_all = true;
            } else if (
                IsSwitch(
                    value,
                    L"/RegisterServer") ||
                IsSwitch(
                    value,
                    L"--register")) {
                output.register_requested =
                    true;
            } else if (
                IsSwitch(
                    value,
                    L"/UnregisterServer") ||
                IsSwitch(
                    value,
                    L"--unregister")) {
                output.unregister_requested =
                    true;
            } else {
                output.invalid = true;
            }
        }
        if (output.help_requested) {
            return S_OK;
        }
        const int operation_count =
            gsl::narrow_cast<int>(
                output.embedding) +
            gsl::narrow_cast<int>(
                output.shutdown_requested) +
            gsl::narrow_cast<int>(
                output.shutdown_all) +
            gsl::narrow_cast<int>(
                output.register_requested) +
            gsl::narrow_cast<int>(
                output.unregister_requested);
        if (operation_count != 1) {
            output.invalid = true;
        }
        if (!output.invalid &&
            !output.store_subkey.empty() &&
            !output.embedding &&
            !output.shutdown_requested &&
            !output.shutdown_all &&
            !output.register_requested) {
            output.invalid = true;
        }
        if (output.reader && (!output.shutdown_requested || kExecutableEndpoint == BrokerEndpoint::Reader)) {
            output.invalid = true;
        }
        if (kExecutableEndpoint == BrokerEndpoint::Reader &&
            (output.register_requested || output.unregister_requested || output.shutdown_all)) {
            output.invalid = true;
        }
        if (output.invalid) {
            return E_INVALIDARG;
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        return E_UNEXPECTED;
    }
}

HRESULT ServerInstanceMutex(
    std::wstring_view store_subkey,
    BrokerEndpoint endpoint,
    qiqi::ScopedKernelHandle& mutex) noexcept {
    std::wstring name;
    try {
        name =
            qiqi::config::
                BrokerSessionObjectName(
                    L"ConfigBroker",
                    store_subkey,
                    endpoint);
    } catch (const std::system_error& error) {
        return qiqi::SystemErrorToHResult(
            error);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        return E_UNEXPECTED;
    }
    ::SetLastError(ERROR_SUCCESS);
    mutex.Reset(::CreateMutexW(
        nullptr,
        FALSE,
        name.c_str()));
    const DWORD create_error =
        ::GetLastError();
    if (!mutex) {
        return HRESULT_FROM_WIN32(
            create_error);
    }
    return create_error ==
            ERROR_ALREADY_EXISTS
        ? S_FALSE
        : S_OK;
}

HRESULT CreateBrokerEvent(
    std::wstring_view prefix,
    std::wstring_view store_subkey,
    BrokerEndpoint endpoint,
    qiqi::ScopedKernelHandle& output) noexcept {
    std::wstring name;
    try {
        name =
            qiqi::config::
                BrokerSessionObjectName(
                    prefix,
                    store_subkey,
                    endpoint);
    } catch (const std::system_error& error) {
        return qiqi::SystemErrorToHResult(
            error);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        return E_UNEXPECTED;
    }
    output.Reset(::CreateEventW(
        nullptr,
        TRUE,
        FALSE,
        name.c_str()));
    return output
        ? S_OK
        : qiqi::LastErrorToHResult();
}

HRESULT SignalStopEvent(
    std::wstring_view store_subkey,
    BrokerEndpoint endpoint) noexcept {
    std::wstring name;
    try {
        name =
            qiqi::config::
                BrokerSessionObjectName(
                    L"ConfigBrokerStop",
                    store_subkey,
                    endpoint);
    } catch (const std::system_error& error) {
        return qiqi::SystemErrorToHResult(
            error);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        return E_UNEXPECTED;
    }
    qiqi::ScopedKernelHandle event(
        ::OpenEventW(
            EVENT_MODIFY_STATE,
            FALSE,
            name.c_str()));
    if (!event) {
        const DWORD error =
            ::GetLastError();
        const HRESULT result =
            error ==
                ERROR_FILE_NOT_FOUND
                ? S_OK
                : HRESULT_FROM_WIN32(error);
        if (error ==
            ERROR_FILE_NOT_FOUND) {
            QIQI_LOG_CAT_INFO(
                qiqi::log::Keyword::Config,
                "Broker stop event is absent; "
                "no active broker was found");
        } else {
            QIQI_LOG_CAT_ERROR(
                qiqi::log::Keyword::Config,
                "Broker stop event open failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    result));
        }
        return result;
    }
    const HRESULT result =
        ::SetEvent(event.Get())
            ? S_OK
            : qiqi::LastErrorToHResult();
    LogOperationResult(
        "stop-event-signal",
        result);
    return result;
}

HRESULT WaitForBrokerExit(
    std::wstring_view store_subkey,
    BrokerEndpoint endpoint) noexcept {
    std::wstring name;
    try {
        name =
            qiqi::config::
                BrokerSessionObjectName(
                    L"ConfigBroker",
                    store_subkey,
                    endpoint);
    } catch (const std::system_error& error) {
        return qiqi::SystemErrorToHResult(
            error);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        return E_UNEXPECTED;
    }
    const ULONGLONG deadline =
        ::GetTickCount64() +
        kShutdownWaitMs;
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Waiting for Broker process exit "
        "(timeout_ms={})",
        kShutdownWaitMs);
    for (;;) {
        const qiqi::ScopedKernelHandle mutex(
            ::OpenMutexW(
                SYNCHRONIZE,
                FALSE,
                name.c_str()));
        if (!mutex) {
            const DWORD error =
                ::GetLastError();
            const HRESULT result =
                error ==
                    ERROR_FILE_NOT_FOUND
                ? S_OK
                : HRESULT_FROM_WIN32(error);
            return result;
        }
        const ULONGLONG now =
            ::GetTickCount64();
        if (now >= deadline) {
            return HRESULT_FROM_WIN32(
                WAIT_TIMEOUT);
        }
        ::Sleep(
            gsl::narrow_cast<DWORD>(
                std::min(
                    kShutdownPollMs,
                    gsl::narrow_cast<DWORD>(
                        deadline - now))));
    }
}

HRESULT StopServer(std::wstring_view subkey, BrokerEndpoint endpoint) noexcept {
    HRESULT result = SignalStopEvent(subkey, endpoint);
    LogOperationResult("stop-event-command", result);
    if (SUCCEEDED(result)) {
        result = WaitForBrokerExit(subkey, endpoint);
        LogOperationResult("shutdown-exit-wait", result);
    }
    return result;
}

HRESULT RequireLowIntegrity() noexcept {
    qiqi::ScopedKernelHandle token;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.Put())) {
        return qiqi::LastErrorToHResult();
    }
    DWORD integrity = 0;
    const HRESULT result = qiqi::config::TokenIntegrityRid(token.Get(), integrity);
    if (FAILED(result)) return result;
    return integrity == SECURITY_MANDATORY_LOW_RID ? S_OK : E_ACCESSDENIED;
}

HRESULT RunServer(
    std::wstring subkey,
    BrokerEndpoint endpoint) noexcept {
    const bool reader = endpoint == BrokerEndpoint::Reader;
    if (reader) {
        const HRESULT result = RequireLowIntegrity();
        if (!qiqi::log::CheckHResult(result, "Broker reader requires Low integrity")) return result;
    }
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Broker server startup requested "
        "(pid={}, apartment=MTA, "
        "test_store={}, reader={})",
        ::GetCurrentProcessId(),
        !subkey.empty(),
        reader);
    qiqi::ScopedKernelHandle
        instance_mutex;
    const HRESULT mutex_result =
        ServerInstanceMutex(
            subkey,
            endpoint,
            instance_mutex);
    if (mutex_result == S_FALSE) {
        QIQI_LOG_INFO(
            "Broker instance already "
            "running in this session "
            "(pid={})",
            ::GetCurrentProcessId());
        return S_OK;
    }
    if (FAILED(mutex_result)) {
        QIQI_LOG_ERROR(
            "Broker singleton mutex failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                mutex_result));
        return mutex_result;
    }
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Broker singleton mutex acquired "
        "(pid={})",
        ::GetCurrentProcessId());
    qiqi::ScopedKernelHandle stop_event;
    const HRESULT event_result =
        CreateBrokerEvent(
            L"ConfigBrokerStop",
            subkey,
            endpoint,
            stop_event);
    if (FAILED(event_result)) {
        QIQI_LOG_ERROR(
            "Broker stop event failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                event_result));
        return event_result;
    }
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Broker stop event created "
        "(pid={})",
        ::GetCurrentProcessId());
    qiqi::ScopedKernelHandle ready_event;
    const HRESULT ready_event_result =
        CreateBrokerEvent(
            L"ConfigBrokerReady",
            subkey,
            endpoint,
            ready_event);
    if (FAILED(ready_event_result)) {
        QIQI_LOG_ERROR(
            "Broker ready event failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                ready_event_result));
        return ready_event_result;
    }
    qiqi::ScopedKernelHandle writable_event;
    const HRESULT writable_event_result = reader
        ? S_OK
        : CreateBrokerEvent(L"ConfigBrokerWritable", subkey, endpoint, writable_event);
    if (FAILED(writable_event_result)) {
        QIQI_LOG_ERROR(
            "Broker writable event failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                writable_event_result));
        return writable_event_result;
    }

    const bool isolated_store = !subkey.empty();
    const auto previous_notification = isolated_store
        ? qiqi::SetStandaloneCompartmentIncrementOverrideForTest(
            [](REFGUID) noexcept -> HRESULT { return S_OK; })
        : nullptr;
    const auto restore_notification = gsl::finally([isolated_store, previous_notification]() noexcept {
        if (isolated_store) {
            qiqi::SetStandaloneCompartmentIncrementOverrideForTest(previous_notification);
        }
    });
    if (isolated_store) {
        QIQI_LOG_CAT_INFO(qiqi::log::Keyword::Config,
            "Isolated Broker store intercepts desktop TSF notifications locally");
    }
    const qiqi::ScopedComInitialization
        com(COINIT_MULTITHREADED);
    const HRESULT co_result = com.Result();
    if (FAILED(co_result)) {
        QIQI_LOG_ERROR(
            "CoInitializeEx failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                co_result));
        return co_result;
    }
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Broker COM apartment initialized "
        "(model=MTA)");
    // EOAC_APPID takes the AppID GUID in pSecDesc and reads its registered policy.
    GUID appid = reader ? qiqi::kAppIdQiQiConfigReader : qiqi::kAppIdQiQiConfigBroker;
    const HRESULT security_result =
        ::CoInitializeSecurity(
            &appid,
            0,
            nullptr,
            nullptr,
            0,
            0,
            nullptr,
            EOAC_APPID,
            nullptr);
    if (FAILED(security_result)) {
        QIQI_LOG_ERROR(
            "CoInitializeSecurity failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                security_result));
        return security_result;
    }
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Broker COM security initialized "
        "(mode=explicit-appid)");

    try {
        qiqi::broker::Runtime runtime(subkey, endpoint);
        const HRESULT initialize_result =
            runtime.InitializeConfiguration();
        if (FAILED(initialize_result)) {
            QIQI_LOG_CAT_ERROR(
                qiqi::log::Keyword::Config,
                "Broker configuration initialization "
                "failed (hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    initialize_result));
            return initialize_result;
        }
        qiqi::ScopedKernelHandle work_event, write_ready_event;
        if (qiqi::config::SupportsBrokerWriteRelay(subkey) && runtime.CanWriteConfiguration()) {
            const HRESULT eligible = qiqi::broker::RequireWritePullWriter(subkey, runtime);
            LogOperationResult("write-pull-writer-token", eligible);
            if (eligible == S_OK) {
                const auto work_name = qiqi::config::BrokerSessionObjectName(qiqi::config::kBrokerWriteWorkSignal, subkey);
                work_event.Reset(::CreateEventW(nullptr, FALSE, FALSE, work_name.c_str()));
                if (!work_event) {
                    const HRESULT result = qiqi::LastErrorToHResult();
                    LogOperationResult("write-work-event-create", result);
                    return result;
                }
                const HRESULT result = CreateBrokerEvent(qiqi::config::kBrokerWriteReadySignal, subkey, endpoint,
                    write_ready_event);
                if (FAILED(result)) {
                    LogOperationResult("write-ready-event-create", result);
                    return result;
                }
            }
        }
        Microsoft::WRL::ComPtr<IClassFactory>
            factory;
        const HRESULT factory_result =
            qiqi::broker::
                CreateConfigBrokerFactory(
                    runtime,
                    factory);
        if (FAILED(factory_result)) {
            QIQI_LOG_CAT_ERROR(
                qiqi::log::Keyword::Config,
                "Broker class factory creation "
                "failed (hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    factory_result));
            return factory_result;
        }
        QIQI_LOG_CAT_INFO(
            qiqi::log::Keyword::Config,
            "Broker class factory created");
        DWORD cookie = 0;
        HRESULT result =
            ::CoRegisterClassObject(
                reader ? qiqi::kClsidQiQiConfigReader : qiqi::kClsidQiQiConfigBroker,
                factory.Get(),
                CLSCTX_LOCAL_SERVER,
                REGCLS_MULTIPLEUSE |
                    REGCLS_SUSPENDED,
                &cookie);
        if (FAILED(result)) {
            QIQI_LOG_ERROR(
                "CoRegisterClassObject failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    result));
            return result;
        }
        const auto revoke =
            gsl::finally(
                [cookie]() noexcept {
                    const HRESULT result =
                        ::CoRevokeClassObject(
                            cookie);
                    LogOperationResult(
                        "class-object-revoke",
                        result);
                });
        result =
            ::CoResumeClassObjects();
        if (FAILED(result)) {
            QIQI_LOG_ERROR(
                "CoResumeClassObjects failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    result));
            return result;
        }
        if (!::SetEvent(
                ready_event.Get())) {
            const HRESULT ready_result =
                qiqi::LastErrorToHResult();
            QIQI_LOG_ERROR(
                "Broker ready event "
                "signaling failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    ready_result));
            return ready_result;
        }
        if (runtime.CanWriteConfiguration() &&
            !::SetEvent(
                writable_event.Get())) {
            const HRESULT writable_result =
                qiqi::LastErrorToHResult();
            QIQI_LOG_ERROR(
                "Broker writable event "
                "signaling failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    writable_result));
            return writable_result;
        }
        if (write_ready_event && !::SetEvent(write_ready_event.Get())) {
            const HRESULT signal_failure = qiqi::LastErrorToHResult();
            LogOperationResult("write-ready-event-signal", signal_failure);
            return signal_failure;
        }
        runtime.Touch();
        QIQI_LOG_INFO(
            "Broker started "
            "(provider={}, "
            "async_interface=true, "
            "reader={}, "
            "integrity_rid={}, "
            "pid={})",
            "QiQiIME.ConfigBroker.TraceLogging",
            reader,
            runtime.IntegrityRid(),
            ::GetCurrentProcessId());

        const std::array events{stop_event.Get(), work_event.Get()};
        for (;;) {
            const DWORD wait = work_event
                ? ::WaitForMultipleObjects(gsl::narrow_cast<DWORD>(events.size()), events.data(), FALSE, kIdleWaitMs)
                : ::WaitForSingleObject(stop_event.Get(), kIdleWaitMs);
            if (wait == WAIT_OBJECT_0) {
                QIQI_LOG_CAT_INFO(
                    qiqi::log::Keyword::Config,
                    "Broker stop event received");
                break;
            }
            if (wait == kWriteWorkSignaled) {
                std::ignore = qiqi::broker::PullWriteRequest(subkey, runtime);
                continue;
            }
            if (wait == WAIT_FAILED) {
                const HRESULT wait_result =
                    qiqi::LastErrorToHResult();
                QIQI_LOG_CAT_ERROR(
                    qiqi::log::Keyword::Config,
                    "Broker stop-event wait failed "
                    "(hr=0x{:08X})",
                    gsl::narrow_cast<unsigned long>(
                        wait_result));
                return wait_result;
            }
            if (runtime.ShouldExit()) {
                QIQI_LOG_CAT_INFO(
                    qiqi::log::Keyword::Config,
                    "Broker idle timeout reached "
                    "(objects=0, locks=0)");
                break;
            }
        }
        QIQI_LOG_INFO(
            "Broker exiting "
            "(pid={})",
            ::GetCurrentProcessId());
        return S_OK;
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "Broker startup allocation "
            "failed");
        return E_OUTOFMEMORY;
    } catch (const std::system_error& error) {
        QIQI_LOG_ERROR(
            "Broker startup failed "
            "(error={})",
            error.code().value());
        return qiqi::SystemErrorToHResult(
            error);
    } catch (const std::exception&) {
        QIQI_LOG_ERROR(
            "Broker startup failed with "
            "an unexpected C++ exception");
        return E_UNEXPECTED;
    }
}

} // namespace

int WINAPI wWinMain(
    HINSTANCE instance,
    HINSTANCE,
    PWSTR,
    int) {
    qiqi::g_dll_instance = instance;
    const HRESULT logging = qiqi::log::brokerdiag::Initialize(g_config_broker_provider,
        kExecutableEndpoint == BrokerEndpoint::Reader
            ? qiqi::log::brokerdiag::ProcessRole::Reader
            : qiqi::log::brokerdiag::ProcessRole::Desktop);
    const auto shutdown_logging =
        gsl::finally(
            []() noexcept {
                qiqi::log::brokerdiag::
                    Shutdown();
            });

    HRESULT result =
        S_OK;
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Broker process starting "
        "(pid={}, logging_hr=0x{:08X})",
        ::GetCurrentProcessId(),
        gsl::narrow_cast<unsigned long>(
            logging));
    BrokerArguments arguments;
    result = ParseArguments(arguments);
    LogOperationResult(
        "argument-parse",
        result);
    if (arguments.help_requested) {
        return SUCCEEDED(ShowHelp()) ? 0 : 1;
    }
    if (FAILED(result)) {
        QIQI_LOG_CAT_ERROR(
            qiqi::log::Keyword::Config,
            "Broker process completed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                result));
        if (result == E_INVALIDARG) {
            std::ignore = ShowHelp();
        }
        return SUCCEEDED(result) ? 0 : 1;
    }
    QIQI_LOG_CAT_INFO(
        qiqi::log::Keyword::Config,
        "Broker command parsed "
        "(embedding={}, register={}, "
        "unregister={}, shutdown={}, "
        "test_store={})",
        arguments.embedding,
        arguments.register_requested,
        arguments.unregister_requested,
        arguments.shutdown_requested,
        !arguments.store_subkey.empty());
    const BrokerEndpoint endpoint = arguments.reader ? BrokerEndpoint::Reader : kExecutableEndpoint;
    if (arguments.shutdown_requested || arguments.shutdown_all) {
        QIQI_LOG_CAT_INFO(
            qiqi::log::Keyword::Config,
            "Broker shutdown command started");
        result = StopServer(arguments.store_subkey, endpoint);
        if (arguments.shutdown_all) {
            const HRESULT reader_result = StopServer(arguments.store_subkey, BrokerEndpoint::Reader);
            if (SUCCEEDED(result)) result = reader_result;
        }
    } else if (
        arguments.register_requested) {
        QIQI_LOG_CAT_INFO(
            qiqi::log::Keyword::Config,
            "Broker registration command "
            "started");
        result =
            qiqi::broker::
                RegisterServer(
                    instance,
                    arguments.store_subkey);
        LogOperationResult(
            "server-register",
            result);
    } else if (
        arguments.unregister_requested) {
        QIQI_LOG_CAT_INFO(
            qiqi::log::Keyword::Config,
            "Broker unregistration command "
            "started");
        result =
            qiqi::broker::
                UnregisterServer();
        LogOperationResult(
            "server-unregister",
            result);
    } else {
        if (!arguments.embedding) {
            QIQI_LOG_WARN(
                "Broker rejected direct launch; "
                "only COM -Embedding is allowed");
            result = E_ABORT;
        } else {
            result = RunServer(
                std::move(
                    arguments.store_subkey),
                endpoint);
        }
    }
    QIQI_LOG_INFO(
        "Broker process completed "
        "(hr=0x{:08X})",
        gsl::narrow_cast<unsigned long>(
            result));
    return SUCCEEDED(result) ? 0 : 1;
}
