// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/configwire.h"
#include "common/log/trace.h"

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>

namespace qiqi::config::launcher_task {
class Backend;
}

namespace qiqi::broker {

struct LauncherLifecycleOverrideForTest {
    std::filesystem::path executable;
    std::wstring legacy_run_subkey;
    config::launcher_task::Backend& task_backend; // Must outlive the store.
};

class ConfigStore final {
public:
    ConfigStore() noexcept = default;
    explicit ConfigStore(std::wstring subkey) noexcept;
    ConfigStore(std::wstring subkey, LauncherLifecycleOverrideForTest launcher_lifecycle) noexcept;

    ConfigStore(const ConfigStore&) = delete;
    ConfigStore& operator=(const ConfigStore&) = delete;
    ConfigStore(ConfigStore&&) = delete;
    ConfigStore& operator=(ConfigStore&&) = delete;

    HRESULT Initialize(
        config::Snapshot& output) noexcept;
    HRESULT Read(config::Snapshot& output) noexcept;
    HRESULT RequireRestrictedAppPersistence() const noexcept;
    HRESULT Save(
        uint64_t expected_revision,
        const QiQiConfig& value,
        config::Snapshot& output) noexcept;
    HRESULT Save(
        uint64_t expected_revision,
        const QiQiConfig& value,
        const trace::Context& trace,
        const GUID& broker_activity_id,
        config::Snapshot& output,
        bool update_logon = false) noexcept;
    HRESULT Reset(
        uint64_t expected_revision,
        config::Snapshot& output) noexcept;
    HRESULT Reset(
        uint64_t expected_revision,
        const trace::Context& trace,
        const GUID& broker_activity_id,
        config::Snapshot& output,
        bool update_logon = false) noexcept;
    HRESULT PublishSyncDirectory(
        uint64_t expected_revision,
        const std::filesystem::path& directory,
        config::Snapshot& output) noexcept;
    HRESULT PublishSyncDirectory(
        uint64_t expected_revision,
        const std::filesystem::path& directory,
        const trace::Context& trace,
        const GUID& broker_activity_id,
        config::Snapshot& output) noexcept;
    HRESULT PublishSyncDirectory(
        uint64_t expected_revision,
        SharedDictionaryKind kind,
        const std::filesystem::path& directory,
        config::Snapshot& output) noexcept;
    HRESULT PublishSyncDirectory(
        uint64_t expected_revision,
        SharedDictionaryKind kind,
        const std::filesystem::path& directory,
        const trace::Context& trace,
        const GUID& broker_activity_id,
        config::Snapshot& output) noexcept;

private:
    HRESULT InitializeLocked(
        config::Snapshot& output);
    HRESULT ReadLocked(
        config::Snapshot& output);
    HRESULT SaveLocked(
        uint64_t expected_revision,
        const QiQiConfig& value,
        const trace::Context* trace,
        const GUID* broker_activity_id,
        config::Snapshot& output,
        bool update_logon = false);
    HRESULT PublishSyncDirectoryLocked(
        uint64_t expected_revision,
        SharedDictionaryKind kind,
        const std::filesystem::path& directory,
        const trace::Context* trace,
        const GUID* broker_activity_id,
        config::Snapshot& output);

    std::wstring subkey_;
    std::optional<LauncherLifecycleOverrideForTest> launcher_lifecycle_;
    std::mutex mutex_;
};

} // namespace qiqi::broker
