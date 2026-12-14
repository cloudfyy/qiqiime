// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "broker/security.h"
#include "common/platform/brokerctrl.h"

#include "broker/configstore.h"
#include "broker/datastore.h"

#include "common/platform/brokerctrl.h"
#include "common/log/trace.h"
#include "common/storage/datawire.h"

#include <atomic>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi::broker {

namespace cfgproto {
struct QuickSettingsChange;
struct QuickSettingReceipt;
}

enum class DataMutationSource { Desktop, RestrictedApp };

class Runtime final {
public:
    explicit Runtime(
        std::wstring subkey,
        config::BrokerEndpoint endpoint = config::BrokerEndpoint::Desktop);
    ~Runtime() = default;

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    Runtime(Runtime&&) = delete;
    Runtime& operator=(Runtime&&) = delete;

    HRESULT InitializeConfiguration() noexcept;
    HRESULT ValidateCaller(
        CallerAccess access) const noexcept;

    HRESULT Read(
        uint64_t known_revision,
        std::vector<uint8_t>& payload,
        trace::Result& trace_result) noexcept;
    HRESULT Save(
        const config::SaveRequest& request,
        const trace::Context& trace,
        std::vector<uint8_t>& payload,
        trace::Result& trace_result) noexcept;
    HRESULT Reset(
        uint64_t expected_revision,
        const trace::Context& trace,
        std::vector<uint8_t>& payload,
        trace::Result& trace_result) noexcept;
    HRESULT PublishSyncDirectory(
        const config::SyncDirectoryRequest& request,
        const trace::Context& trace,
        std::vector<uint8_t>& payload,
        trace::Result& trace_result) noexcept;
    HRESULT ApplyDataMutations(
        const data::Request& request,
        const trace::Context& trace,
        data::Result& result,
        trace::Result& trace_result,
        DataMutationSource source = DataMutationSource::Desktop) noexcept;
    HRESULT ApplyQuickSettings(const cfgproto::QuickSettingsChange& request, const trace::Context& trace,
        cfgproto::QuickSettingReceipt& receipt) noexcept;
    HRESULT SubmitWrite(std::span<const uint8_t> request, std::span<uint8_t> response, size_t& received) noexcept;

    void AddObject() noexcept;
    void RemoveObject() noexcept;
    void LockServer() noexcept;
    void UnlockServer() noexcept;
    void Touch() noexcept;
    bool ShouldExit() const noexcept;
    bool IsReader() const noexcept { return endpoint_ == config::BrokerEndpoint::Reader; }
    bool UsesInstalledStore() const noexcept { return installed_store_; }
    bool HasWriteRelay() const noexcept { return write_relay_store_.has_value(); }
    bool CanWriteConfiguration() const noexcept;
    DWORD IntegrityRid() const noexcept;

private:
    HRESULT RequireWritable() const noexcept;
    void SyncLauncherSession(bool enabled) const noexcept;

    ConfigStore store_;
    DataStore data_store_;
    std::mutex mutation_mutex_;
    std::atomic<long> objects_{0};
    std::atomic<long> server_locks_{0};
    std::atomic<uint64_t> last_activity_{
        0};
    std::vector<uint8_t> user_sid_;
    DWORD session_id_ = 0;
    DWORD integrity_rid_ = 0;
    const config::BrokerEndpoint endpoint_;
    const bool installed_store_;
    const std::optional<std::wstring> write_relay_store_;
};

} // namespace qiqi::broker
