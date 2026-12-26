// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/log/brokerdiag.h"
#include "common/log/logger.h"
#include "common/config/cfgreg.h"
#include "common/platform/appcontainer.h"
#include "common/platform/brokerctrl.h"
#include "common/platform/fileutil.h"
#include "common/support/RAII.h"
#include "common/support/clioutput.h"

#include <array>
#include <gsl/gsl>
#include <new>
#include <sddl.h>
#include <shellapi.h>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>

#pragma warning(push)
#pragma warning(disable : 26447 26477 26812)
TRACELOGGING_DEFINE_PROVIDER(g_launcher_provider, "QiQiIME.BrokerLauncher.TraceLogging",
    (0x8e7b9d31, 0x5a42, 0x4c81, 0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x12));
#pragma warning(pop)

namespace {

using namespace qiqi;
constexpr std::string_view kLauncherName = "QiQiIMEBrokerLauncher.exe";
constexpr std::string_view kHelp =
    "\r\nUsage:\r\n"
    "  QiQiIMEBrokerLauncher.exe            Wait for a writer request.\r\n"
    "  QiQiIMEBrokerLauncher.exe --shutdown Stop the launcher in this session.\r\n"
    "  QiQiIMEBrokerLauncher.exe --sync-logon Apply the current user's saved logon preference.\r\n"
    "  QiQiIMEBrokerLauncher.exe --suspend-logon Disable the current user's task and stop the launcher.\r\n"
    "  QiQiIMEBrokerLauncher.exe --remove-logon Remove the current user's logon entry.\r\n"
    "  QiQiIMEBrokerLauncher.exe --help     Print this help and the version.\r\n"
    "  QiQiIMEBrokerLauncher.exe --version  Print the version only.\r\n";

enum class Command { Listen, Shutdown, SyncLogon, SuspendLogon, RemoveLogon, Help, Version };

HRESULT OpenWakeToken(ScopedKernelHandle& token) noexcept {
    DWORD session = 0;
    if (!::ProcessIdToSessionId(::GetCurrentProcessId(), &session)) return LastErrorToHResult();
    if (session == 0) return E_ACCESSDENIED;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.Put())) return LastErrorToHResult();
    return config::RequireUnelevatedDesktopToken(token.Get(), SECURITY_MANDATORY_MEDIUM_RID);
}

HRESULT CreateWakeEvent(HANDLE token, const std::wstring& name, ScopedKernelHandle& wake) {
    struct {
        TOKEN_USER user{};
        std::array<BYTE, SECURITY_MAX_SID_SIZE> sid_storage{};
    } token_user;
    DWORD size = 0;
    if (!::GetTokenInformation(token, TokenUser, &token_user, sizeof(token_user), &size)) {
        return LastErrorToHResult();
    }
    LPWSTR raw_sid = nullptr;
    if (!::ConvertSidToStringSidW(token_user.user.User.Sid, &raw_sid)) return LastErrorToHResult();
    const ScopedLocalAlloc sid(raw_sid);
    // The Low label permits only a signal, not access to the writer or its store.
    const std::wstring sddl = std::wstring(L"D:P(A;;GA;;;SY)(A;;0x100002;;;") + raw_sid +
        L")S:(ML;;NW;;;LW)";
    PSECURITY_DESCRIPTOR raw_descriptor = nullptr;
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &raw_descriptor, nullptr)) return LastErrorToHResult();
    const ScopedLocalAlloc descriptor(raw_descriptor);
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), raw_descriptor, FALSE};
    ::SetLastError(ERROR_SUCCESS);
    wake.Reset(::CreateEventExW(&attributes, name.c_str(), 0, SYNCHRONIZE | EVENT_MODIFY_STATE));
    const DWORD error = ::GetLastError();
    if (!wake) return Win32ErrorToHResult(error, E_UNEXPECTED);
    return error == ERROR_ALREADY_EXISTS ? HRESULT_FROM_WIN32(error) : S_OK;
}

HRESULT UpdateLogon(Command command) noexcept {
    if (IsProcessAppContainer()) return E_ACCESSDENIED;
    DWORD session = 0;
    if (!::ProcessIdToSessionId(::GetCurrentProcessId(), &session)) return LastErrorToHResult();
    if (session == 0) {
        QIQI_LOG_CAT_INFO(log::Keyword::Config, "Launcher logon maintenance skipped in service session");
        return S_FALSE;
    }
    if (command == Command::SuspendLogon) return config::SuspendBrokerLauncher();

    const bool remove = command == Command::RemoveLogon;
    bool enabled = false;
    if (!remove) {
        const HRESULT result = ReadRestrictedAppPersistence(enabled);
        if (FAILED(result)) return result;
    }
    const LauncherLogonRegistration
        registration{
            enabled
                ? GetModuleFilePath(
                    nullptr)
                : std::filesystem::
                    path{}};
    const HRESULT task_result =
        remove
            ? config::
                RemoveBrokerLauncherTask()
            : config::
                SyncBrokerLauncherTask(
                    enabled,
                    registration
                        .executable);
    if (!remove &&
        FAILED(task_result)) {
        return task_result;
    }
    const HRESULT legacy_result =
        RemoveLegacyLauncherRunRegistration(
            registration);
    if (FAILED(task_result)) {
        std::ignore =
            log::CheckHResult(
                legacy_result,
                remove
                    ? "Launcher remove legacy "
                      "Run registration"
                    : "Launcher migrate legacy "
                      "Run registration");
        return task_result;
    }
    if (FAILED(legacy_result)) {
        return legacy_result;
    }
    return enabled
        ? config::StartBrokerLauncher()
        : S_OK;
}

HRESULT RunListener(std::wstring_view subkey) {
    ScopedKernelHandle token;
    HRESULT result = OpenWakeToken(token);
    if (FAILED(result)) return result;
    const bool relay = config::SupportsBrokerWriteRelay(subkey);
    const std::wstring key_path(subkey);
    const wchar_t* const preference_path = key_path.empty() ? nullptr : key_path.c_str();
    ScopedKernelHandle changed;
    ScopedRegKey preference;
    const auto watch = [&]() noexcept {
        return HRESULT_FROM_WIN32(::RegNotifyChangeKeyValue(preference.Get(), FALSE, REG_NOTIFY_CHANGE_LAST_SET,
            changed.Get(), TRUE));
    };
    const auto check_enabled = [&]() noexcept -> HRESULT {
        if (!relay) return S_OK;
        bool enabled = false;
        const HRESULT read = ReadRestrictedAppPersistence(enabled, preference_path);
        return FAILED(read) ? read : enabled ? S_OK : S_FALSE;
    };
    if (relay) {
        result = OpenConfigRegistryKeyResult(preference.Put(), KEY_NOTIFY, preference_path);
        if (result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || result == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) {
            return S_FALSE;
        }
        if (FAILED(result)) return result;
        changed.Reset(::CreateEventW(nullptr, FALSE, FALSE, nullptr));
        if (!changed) return LastErrorToHResult();
        result = watch();
        if (FAILED(result)) return result;
        result = check_enabled();
        if (result != S_OK) return result;
    }
    const auto stop_name = config::BrokerSessionObjectName(config::kBrokerLauncherStopSignal, subkey);
    ::SetLastError(ERROR_SUCCESS);
    const ScopedKernelHandle stop(::CreateEventW(nullptr, TRUE, FALSE, stop_name.c_str()));
    const DWORD stop_error = ::GetLastError();
    if (!stop) return Win32ErrorToHResult(stop_error, E_UNEXPECTED);
    if (stop_error == ERROR_ALREADY_EXISTS) return S_FALSE;
    ScopedKernelHandle wake;
    result = CreateWakeEvent(token.Get(), config::BrokerSessionObjectName(config::kBrokerWriteWakeSignal, subkey), wake);
    if (FAILED(result)) return result;
    QIQI_LOG_CAT_INFO(log::Keyword::Config, "Broker wake listener ready (pid={})", ::GetCurrentProcessId());
    const std::array events{stop.Get(), wake.Get(), changed.Get()};
    const DWORD event_count = gsl::narrow_cast<DWORD>(events.size() - (changed ? 0u : 1u));
    for (;;) {
        constexpr DWORD kWakeSignaled = WAIT_OBJECT_0 + 1;
        constexpr DWORD kPreferenceChanged = WAIT_OBJECT_0 + 2;
        const DWORD wait = ::WaitForMultipleObjects(event_count, events.data(), FALSE, INFINITE);
        if (wait == WAIT_OBJECT_0) return S_OK;
        if (wait == WAIT_FAILED) return LastErrorToHResult();
        if (wait == kPreferenceChanged) {
            result = watch();
            if (FAILED(result)) return result;
            result = check_enabled();
            if (result != S_OK) return result;
            continue;
        }
        if (wait != kWakeSignaled) return E_UNEXPECTED;
        result = check_enabled();
        if (result != S_OK) return result;
        result = relay ? config::RequestBrokerWriteHandoff(subkey) : config::RequestBrokerHandoff(subkey);
        const bool ready = log::CheckHResult(result, "Broker wake: start desktop writer");
        const bool notified = ready && (!relay ||
            log::CheckHResult(config::SignalBrokerWriteWork(subkey), "Broker wake: notify desktop writer"));
        if (!notified) {
            const DWORD delay = ::WaitForSingleObject(stop.Get(), 1000);
            if (delay == WAIT_OBJECT_0) return S_OK;
            if (delay == WAIT_FAILED) return LastErrorToHResult();
            if (delay != WAIT_TIMEOUT) return E_UNEXPECTED;
        }
    }
}

HRESULT Run() noexcept {
    int count = 0;
    auto* const arguments = ::CommandLineToArgvW(::GetCommandLineW(), &count);
    if (!arguments) return LastErrorToHResult();
    const ScopedLocalAlloc argv(arguments);
    if (count < 1) return E_UNEXPECTED;
    const std::span<wchar_t* const> args(arguments, gsl::narrow_cast<size_t>(count));
    Command command = Command::Listen;
    std::wstring_view subkey;
    for (const auto* raw : args.subspan(1)) {
        const std::wstring_view argument(raw);
        constexpr std::wstring_view prefix = L"--store-subkey=";
        if (command == Command::Listen && argument == L"--shutdown") {
            command = Command::Shutdown;
        } else if (command == Command::Listen && argument == L"--sync-logon") {
            command = Command::SyncLogon;
        } else if (command == Command::Listen && argument == L"--suspend-logon") {
            command = Command::SuspendLogon;
        } else if (command == Command::Listen && argument == L"--remove-logon") {
            command = Command::RemoveLogon;
        } else if (command == Command::Listen && (argument == L"--help" || argument == L"-h" || argument == L"/?")) {
            command = Command::Help;
        } else if (command == Command::Listen && argument == L"--version") {
            command = Command::Version;
        } else if (subkey.empty() && argument.starts_with(prefix) && argument.size() > prefix.size()) {
            subkey = argument.substr(prefix.size());
        } else {
            return E_INVALIDARG;
        }
    }
    try {
        switch (command) {
            case Command::Listen: return RunListener(subkey);
            case Command::Shutdown: return config::StopBrokerLauncher(subkey);
            case Command::SyncLogon:
            case Command::SuspendLogon:
            case Command::RemoveLogon:
                return subkey.empty() ? UpdateLogon(command) : E_INVALIDARG;
            case Command::Help:
            case Command::Version:
                if (!subkey.empty()) return E_INVALIDARG;
                return WriteVersionedConsoleOutput(kLauncherName, command == Command::Help ? kHelp : std::string_view{});
        }
        return E_UNEXPECTED;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    } catch (const std::system_error& error) {
        return SystemErrorToHResult(error);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::ignore = qiqi::log::brokerdiag::Initialize(g_launcher_provider, qiqi::log::brokerdiag::ProcessRole::Launcher);
    const auto shutdown_logging = gsl::finally([]() noexcept { qiqi::log::brokerdiag::Shutdown(); });
    const HRESULT result = Run();
    return qiqi::log::CheckHResult(result, "Broker wake listener") ? 0 : 1;
}
