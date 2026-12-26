// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

#include <filesystem>
#include <string>
#include <string_view>

namespace qiqi::config {

inline constexpr HRESULT
    kBrokerMutationHandoffRequired =
        HRESULT_FROM_WIN32(ERROR_RETRY);

enum class BrokerHandoffReason {
    None,
    MutationRequired,
    ActivationUnavailable,
};

enum class BrokerEndpoint {
    Desktop,
    Reader,
};

inline constexpr std::wstring_view kBrokerWriteWakeSignal = L"ConfigBrokerWriteWake";
inline constexpr std::wstring_view kBrokerLauncherStopSignal = L"ConfigBrokerWriteWakeStop";
inline constexpr const wchar_t* kBrokerLauncherExecutable = L"QiQiIMEBrokerLauncher.exe";
inline constexpr std::wstring_view kBrokerWriteWorkSignal = L"ConfigBrokerWriteWork";
inline constexpr std::wstring_view kBrokerWriteReadySignal = L"ConfigBrokerWriteReady";
inline constexpr std::wstring_view kBrokerWritePullTestPrefix = L"Software\\QiQiIME_BrokerPull_";
inline constexpr std::wstring_view kBrokerLauncherTaskNamePrefix =
    L"QiQiIMEBrokerLauncher-";
inline constexpr std::wstring_view
    kBrokerLauncherTaskRestartInterval =
        L"PT1M";
inline constexpr int
    kBrokerLauncherTaskRestartCount = 999;

constexpr const wchar_t* BrokerExecutableName(BrokerEndpoint endpoint) noexcept {
    return endpoint == BrokerEndpoint::Reader ? L"QiQiIMEConfigBrokerLow.exe" : L"QiQiIMEConfigBroker.exe";
}

BrokerHandoffReason SelectBrokerHandoff(
    bool mutation,
    HRESULT result,
    bool handoff_attempted,
    bool app_container) noexcept;

std::wstring BrokerSessionObjectName(
    std::wstring_view prefix,
    std::wstring_view store_subkey,
    BrokerEndpoint endpoint = BrokerEndpoint::Desktop);

HRESULT TokenIntegrityRid(
    HANDLE token,
    DWORD& output) noexcept;
HRESULT RequireUnelevatedDesktopToken(HANDLE token, DWORD integrity) noexcept;

HRESULT RequestBrokerHandoff() noexcept;
HRESULT RequestBrokerHandoff(std::wstring_view store_subkey) noexcept;
HRESULT RequestBrokerWriteHandoff(std::wstring_view store_subkey) noexcept;
HRESULT StartBrokerLauncher() noexcept;
HRESULT StopBrokerLauncher(std::wstring_view store_subkey = {}) noexcept;
HRESULT SyncBrokerLauncherTask(
    bool enabled,
    const std::filesystem::path& executable =
        {},
    std::wstring_view task_name = {}) noexcept;
HRESULT RemoveBrokerLauncherTask(
    std::wstring_view task_name = {}) noexcept;
HRESULT SignalBrokerWriteWake(std::wstring_view store_subkey) noexcept;
HRESULT SignalBrokerWriteWakeWithStartupGrace(
    std::wstring_view store_subkey,
    DWORD startup_grace_ms) noexcept;
HRESULT SignalBrokerWriteWork(std::wstring_view store_subkey) noexcept;
bool IsBrokerWritePullTestStore(std::wstring_view store_subkey) noexcept;
bool SupportsBrokerWriteRelay(std::wstring_view store_subkey) noexcept;

enum class BrokerLauncherTaskOperation {
    Register,
    Disable,
    Remove,
};

struct BrokerLauncherTaskRequest {
    BrokerLauncherTaskOperation operation =
        BrokerLauncherTaskOperation::Register;
    std::filesystem::path executable;
    std::filesystem::path working_directory;
    std::wstring task_name;
    std::wstring user_sid;
};

using BrokerLauncherTaskApplyOverride =
    HRESULT (*)(const BrokerLauncherTaskRequest&) noexcept;

BrokerLauncherTaskApplyOverride
SetBrokerLauncherTaskApplyOverrideForTest(
    BrokerLauncherTaskApplyOverride apply) noexcept;

} // namespace qiqi::config
