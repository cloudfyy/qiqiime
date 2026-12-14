// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/runtime.h"
#include "broker/cfgnotify.h"
#include "broker/cfgproto.h"
#include "common/config/cfgreg.h"
#include "common/config/cfgschema.h"

#include "common/support/comobj.h"
#include "common/config/configwire.h"
#include "common/log/logger.h"
#include "common/platform/appcontainer.h"
#include "common/support/RAII.h"

#include <sddl.h>
#include <gsl/gsl>
#include <new>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

namespace qiqi::broker {
namespace {

constexpr uint64_t kIdleTimeoutMs =
    5ull * 60ull * 1000ull;

template <typename Action>
HRESULT RunMutation(
    std::mutex& mutex,
    std::string_view operation,
    Action&& action) noexcept {
    try {
        std::scoped_lock lock(
            mutex);
        return std::forward<Action>(
            action)();
    } catch (const std::bad_alloc&) {
        std::ignore =
            log::CheckHResult(
                E_OUTOFMEMORY,
                operation);
        return E_OUTOFMEMORY;
    } catch (
        const std::system_error&
            error) {
        const HRESULT result =
            SystemErrorToHResult(
                error);
        std::ignore =
            log::CheckHResult(
                result,
                operation);
        return result;
    } catch (...) {
        std::ignore =
            log::CheckHResult(
                E_UNEXPECTED,
                operation);
        return E_UNEXPECTED;
    }
}

class ImpersonationScope final {
public:
    ImpersonationScope() noexcept
        : result_(::CoImpersonateClient()) {
    }

    ~ImpersonationScope() noexcept { std::ignore = Revert(); }

    ImpersonationScope(
        const ImpersonationScope&) =
        delete;
    ImpersonationScope& operator=(
        const ImpersonationScope&) =
        delete;
    ImpersonationScope(
        ImpersonationScope&&) =
        delete;
    ImpersonationScope& operator=(
        ImpersonationScope&&) =
        delete;

    HRESULT Result() const noexcept {
        return result_;
    }

    HRESULT Revert() noexcept {
        if (!std::exchange(impersonating_, false)) return S_OK;
        const HRESULT result = ::CoRevertToSelf();
        std::ignore = log::CheckHResult(result, "ConfigBroker::CoRevertToSelf");
        return result;
    }

private:
    HRESULT result_;
    bool impersonating_ = SUCCEEDED(result_);
};

std::vector<uint8_t> TokenUserSid(
    HANDLE token,
    HRESULT& result) noexcept {
    result = S_OK;
    DWORD length = 0;
    if (::GetTokenInformation(
            token,
            TokenUser,
            nullptr,
            0,
            &length)) {
        result = E_UNEXPECTED;
        return {};
    }
    const DWORD size_error =
        ::GetLastError();
    if (size_error != ERROR_INSUFFICIENT_BUFFER ||
        length == 0) {
        result =
            Win32ErrorToHResult(size_error);
        return {};
    }
    try {
        std::vector<uint8_t> bytes(length);
        if (!::GetTokenInformation(
                token,
                TokenUser,
                bytes.data(),
                length,
                &length)) {
            result = LastErrorToHResult();
            return {};
        }
        const auto* user =
            reinterpret_cast<
                const TOKEN_USER*>(
                    bytes.data());
        if (!::IsValidSid(user->User.Sid)) {
            result =
                HRESULT_FROM_WIN32(
                    ERROR_INVALID_SID);
            return {};
        }
        const DWORD sid_length =
            ::GetLengthSid(user->User.Sid);
        const std::span<
            const uint8_t> sid_bytes(
                static_cast<
                    const uint8_t*>(
                        user->User.Sid),
                sid_length);
        return {
            sid_bytes.begin(),
            sid_bytes.end(),
        };
    } catch (const std::bad_alloc&) {
        result = E_OUTOFMEMORY;
        return {};
    }
}

HRESULT ReadTokenIdentity(
    HANDLE token,
    std::vector<uint8_t>& sid,
    DWORD& session_id,
    bool reject_app_container,
    bool* app_container = nullptr) noexcept {
    HRESULT result = S_OK;
    sid = TokenUserSid(token, result);
    if (FAILED(result)) {
        return result;
    }
    DWORD length = 0;
    if (!::GetTokenInformation(
            token,
            TokenSessionId,
            &session_id,
            sizeof(session_id),
            &length)) {
        return LastErrorToHResult();
    }
    DWORD is_app_container = 0;
    if (!::GetTokenInformation(
            token,
            TokenIsAppContainer,
            &is_app_container,
            sizeof(is_app_container),
            &length)) {
        return LastErrorToHResult();
    }
    if (app_container) {
        *app_container =
            is_app_container != 0;
    }
    return reject_app_container &&
            is_app_container
        ? E_ACCESSDENIED
        : S_OK;
}

void PrepareSnapshotResponse(
    config::Snapshot& snapshot,
    bool notify,
    const trace::Context& trace,
    trace::Result& trace_result) noexcept {
    snapshot.notification_result = S_OK;
    if (notify) {
        snapshot.notification_result =
            BroadcastStandaloneGlobalCompartmentIncrementResult(
                kGuidCompartmentConfigVersion);
        if (FAILED(
                snapshot.notification_result)) {
            QIQI_LOG_CTX(
                log::Level::warn,
                (log::LogContext{
                    log::Keyword::Config,
                    log::Opcode::Info,
                    &trace_result
                         .broker_activity_id,
                    &trace
                         .caller_activity_id,
                    &trace.trace_id}),
                "TSF notification failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    snapshot.notification_result));
        } else {
            QIQI_LOG_CTX(
                log::Level::debug,
                (log::LogContext{
                    log::Keyword::Config,
                    log::Opcode::Info,
                    &trace_result
                         .broker_activity_id,
                    &trace
                         .caller_activity_id,
                    &trace.trace_id}),
                "TSF notification published");
        }
    }
    trace_result.commit_trace_id =
        snapshot.commit_trace_id;
    trace_result.commit_activity_id =
        snapshot.commit_activity_id;
    trace_result.commit_revision =
        snapshot.commit_revision;
    trace_result.revision =
        snapshot.revision;
}

HRESULT PublishSnapshot(
    config::Snapshot& snapshot,
    bool notify,
    const trace::Context& trace,
    std::vector<uint8_t>& payload,
    trace::Result& trace_result) noexcept {
    PrepareSnapshotResponse(snapshot, notify, trace, trace_result);
    return config::EncodeSnapshot(
        snapshot,
        payload);
}

} // namespace

Runtime::Runtime(std::wstring subkey, config::BrokerEndpoint endpoint)
    : store_(subkey), data_store_(WritePullTestPhrasePath(subkey), WritePullTestUserDictionaryPath(subkey)),
      endpoint_(endpoint), installed_store_(subkey.empty()),
      write_relay_store_(endpoint == config::BrokerEndpoint::Reader && config::SupportsBrokerWriteRelay(subkey)
          ? std::optional{std::move(subkey)} : std::nullopt) {
    ScopedKernelHandle process_token;
    if (!::OpenProcessToken(
            ::GetCurrentProcess(),
            TOKEN_QUERY,
            process_token.Put())) {
        throw std::system_error(
            gsl::narrow_cast<int>(::GetLastError()),
            std::system_category(),
            "OpenProcessToken");
    }
    DWORD current_session = 0;
    const HRESULT identity =
        ReadTokenIdentity(
            process_token.Get(),
            user_sid_,
            current_session,
            true);
    if (FAILED(identity) ||
        current_session == 0xffffffffu) {
        throw std::system_error(
            identity,
            std::generic_category(),
            "ReadTokenIdentity");
    }
    const HRESULT integrity =
        config::TokenIntegrityRid(
            process_token.Get(),
            integrity_rid_);
    if (FAILED(integrity)) {
        throw std::system_error(
            integrity,
            std::generic_category(),
            "TokenIntegrityRid");
    }
    session_id_ = current_session;
    Touch();
}

HRESULT Runtime::InitializeConfiguration() noexcept {
    if (!CanWriteConfiguration()) return S_OK;
    config::Snapshot snapshot;
    return store_.Initialize(snapshot);
}

HRESULT Runtime::ValidateCaller(
    CallerAccess access) const noexcept {
    if (IsReader() && access == CallerAccess::Mutation) return E_ACCESSDENIED;
    if (access == CallerAccess::SubmitWrite && !HasWriteRelay()) return E_ACCESSDENIED;
    ImpersonationScope impersonation;
    if (FAILED(impersonation.Result())) {
        QIQI_LOG_CAT_WARN(
            log::Keyword::Config,
            "ConfigBroker caller impersonation failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                impersonation.Result()));
        return impersonation.Result();
    }
    HANDLE raw = nullptr;
    if (!::OpenThreadToken(
            ::GetCurrentThread(),
            TOKEN_QUERY,
            TRUE,
            &raw)) {
        const DWORD error = ::GetLastError();
        QIQI_LOG_CAT_WARN(
            log::Keyword::Config,
            "ConfigBroker caller token open failed "
            "(error={})",
            error);
        return Win32ErrorToHResult(error);
    }
    const ScopedKernelHandle token(raw);
    std::vector<uint8_t> caller_sid;
    DWORD caller_session = 0;
    bool caller_app_container = false;
    HRESULT result = ReadTokenIdentity(
        token.Get(),
        caller_sid,
        caller_session,
        false,
        &caller_app_container);
    AppContainerCapabilityState capabilities;
    if (result == S_OK && access == CallerAccess::SubmitWrite && caller_app_container && caller_sid == user_sid_ &&
        caller_session == session_id_) {
        result = QueryAppContainerCapabilities(token.Get(), capabilities);
    }
    const HRESULT reverted = impersonation.Revert();
    if (FAILED(reverted)) return reverted;
    if (FAILED(result)) {
        QIQI_LOG_CAT_WARN(
            log::Keyword::Config,
            "ConfigBroker caller identity read failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                result));
        return result;
    }
    const bool user_match =
        caller_sid == user_sid_;
    const bool session_match =
        caller_session == session_id_;
    const bool accepted =
        result == S_OK &&
        IsCallerIdentityAllowed(
            access,
            {
                user_match,
                session_match,
                caller_app_container,
                capabilities.has_lpac_com,
            });
    const std::string_view access_name =
        access == CallerAccess::Read
            ? "read"
            : access == CallerAccess::SubmitWrite ? "submit-write" : "mutation";
    if (accepted) {
        QIQI_LOG_CAT_DEBUG(
            log::Keyword::Config,
            "ConfigBroker caller identity checked "
            "(access={}, user_match=true, "
            "session_match={}, app_container={})",
            access_name,
            session_match,
            caller_app_container);
    } else {
        QIQI_LOG_CAT_WARN(
            log::Keyword::Config,
            "ConfigBroker caller identity rejected "
            "(access={}, user_match={}, "
            "session_match={}, app_container={})",
            access_name,
            user_match,
            session_match,
            caller_app_container);
    }
    if (!accepted) {
        return E_ACCESSDENIED;
    }
    return S_OK;
}

HRESULT Runtime::Read(
    uint64_t known_revision,
    std::vector<uint8_t>& payload,
    trace::Result& trace_result) noexcept {
    config::Snapshot snapshot;
    const HRESULT result = store_.Read(snapshot);
    if (FAILED(result)) {
        return result;
    }
    trace_result.commit_trace_id =
        snapshot.commit_trace_id;
    trace_result.commit_activity_id =
        snapshot.commit_activity_id;
    trace_result.commit_revision =
        snapshot.commit_revision;
    trace_result.revision =
        snapshot.revision;
    Touch();
    if (known_revision ==
        snapshot.revision) {
        payload.clear();
        return S_FALSE;
    }
    return PublishSnapshot(
        snapshot,
        false,
        trace::Context{},
        payload,
        trace_result);
}

HRESULT Runtime::Save(
    const config::SaveRequest& request,
    const trace::Context& trace,
    std::vector<uint8_t>& payload,
    trace::Result& trace_result) noexcept {
    if (const HRESULT writable = RequireWritable(); FAILED(writable)) return writable;
    return RunMutation(
        mutation_mutex_,
        "Runtime::Save",
        [&]() {
            config::Snapshot snapshot;
            const HRESULT result =
                store_.Save(
                    request
                        .expected_revision,
                    request.value,
                    trace,
                    trace_result
                        .broker_activity_id,
                    snapshot,
                    true);
            if (FAILED(result)) {
                return result;
            }
            SyncLauncherSession(snapshot.value.restricted_app_persistence);
            Touch();
            return PublishSnapshot(
                snapshot,
                true,
                trace,
                payload,
                trace_result);
        });
}

HRESULT Runtime::SubmitWrite(std::span<const uint8_t> request, std::span<uint8_t> response, size_t& received) noexcept {
    received = 0;
    if (!write_relay_store_) return E_ACCESSDENIED;
    // The Low process shares one pull pipe across all callers in the session.
    return RunMutation(mutation_mutex_, "Runtime::SubmitWrite", [&]() {
        return RelayWriteFrame(*write_relay_store_, request, response, received);
    });
}

HRESULT Runtime::ApplyQuickSettings(const cfgproto::QuickSettingsChange& request, const trace::Context& trace,
    cfgproto::QuickSettingReceipt& receipt) noexcept {
    receipt = {};
    trace::Result result_trace;
    trace::OperationSpan operation("ConfigBroker", "apply-quick-settings", trace::Endpoint::Broker,
        request.expected_revision, trace, result_trace);
    if (!operation.Valid()) return operation.Finish(E_INVALIDARG);
    if (const HRESULT writable = RequireWritable(); FAILED(writable)) return operation.Finish(writable);
    if (const HRESULT validated = cfgproto::ValidateQuickBatch(request); FAILED(validated)) return operation.Finish(validated);
    return operation.Finish(RunMutation(mutation_mutex_, "Runtime::ApplyQuickSettings", [&]() -> HRESULT {
        const HRESULT allowed = store_.RequireRestrictedAppPersistence();
        if (FAILED(allowed)) return allowed;
        config::Snapshot current;
        const HRESULT read = store_.Read(current);
        if (FAILED(read)) return read;
        if (current.revision != request.expected_revision) return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
        for (const auto& update : request.fields) {
            switch (update.field) {
            case cfgproto::QuickField::PageSize:
                if (!kPageSizeConfigField.Assign(current.value, update.value)) return E_INVALIDARG;
                break;
            case cfgproto::QuickField::ShowStatusBar:
            case cfgproto::QuickField::JidianExtra: {
                constexpr uint32_t kWireTrue = 1;
                if (update.value > kWireTrue) return E_INVALIDARG;
                if (update.field == cfgproto::QuickField::ShowStatusBar) {
                    current.value.show_status_bar = update.value == kWireTrue;
                } else {
                    current.value.enable_jidian_extra = update.value == kWireTrue;
                }
                break;
            }
            case cfgproto::QuickField::PrimaryDictionary:
                switch (update.value) {
                case static_cast<uint32_t>(PrimaryDict::Jidian): current.value.primary_dict = PrimaryDict::Jidian; break;
                case static_cast<uint32_t>(PrimaryDict::Haifeng): current.value.primary_dict = PrimaryDict::Haifeng; break;
                default: return E_INVALIDARG;
                }
                break;
            case cfgproto::QuickField::UiLanguage:
                switch (update.value) {
                case static_cast<uint32_t>(UiLanguage::ZhCn): current.value.ui_language = UiLanguage::ZhCn; break;
                case static_cast<uint32_t>(UiLanguage::EnUs): current.value.ui_language = UiLanguage::EnUs; break;
                default: return E_INVALIDARG;
                }
                break;
            default:
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        config::Snapshot saved;
        const HRESULT result = store_.Save(current.revision, current.value, operation.GetContext(),
            result_trace.broker_activity_id, saved);
        if (FAILED(result)) return result;
        PrepareSnapshotResponse(saved, true, operation.GetContext(), result_trace);
        receipt = {saved.revision, saved.notification_result};
        Touch();
        return S_OK;
    }));
}

HRESULT Runtime::Reset(
    uint64_t expected_revision,
    const trace::Context& trace,
    std::vector<uint8_t>& payload,
    trace::Result& trace_result) noexcept {
    if (const HRESULT writable = RequireWritable(); FAILED(writable)) return writable;
    return RunMutation(
        mutation_mutex_,
        "Runtime::Reset",
        [&]() {
            config::Snapshot snapshot;
            const HRESULT result =
                store_.Reset(
                    expected_revision,
                    trace,
                    trace_result
                        .broker_activity_id,
                    snapshot,
                    true);
            if (FAILED(result)) {
                return result;
            }
            SyncLauncherSession(snapshot.value.restricted_app_persistence);
            Touch();
            return PublishSnapshot(
                snapshot,
                true,
                trace,
                payload,
                trace_result);
        });
}

HRESULT Runtime::PublishSyncDirectory(
    const config::SyncDirectoryRequest& request,
    const trace::Context& trace,
    std::vector<uint8_t>& payload,
    trace::Result& trace_result) noexcept {
    if (const HRESULT writable = RequireWritable(); FAILED(writable)) return writable;
    return RunMutation(
        mutation_mutex_,
        "Runtime::PublishSyncDirectory",
        [&]() {
            config::Snapshot snapshot;
            const HRESULT result =
                store_
                    .PublishSyncDirectory(
                        request
                            .expected_revision,
                        request.kind,
                        request.directory,
                        trace,
                        trace_result
                            .broker_activity_id,
                        snapshot);
            if (FAILED(result)) {
                return result;
            }
            Touch();
            return PublishSnapshot(
                snapshot,
                snapshot.revision !=
                    request
                        .expected_revision,
                trace,
                payload,
                trace_result);
        });
}

HRESULT Runtime::ApplyDataMutations(
    const data::Request& request,
    const trace::Context& trace,
    data::Result& data_result,
    trace::Result& trace_result,
    DataMutationSource source) noexcept {
    if (const HRESULT writable = RequireWritable(); FAILED(writable)) return writable;
    return RunMutation(
        mutation_mutex_,
        "Runtime::ApplyDataMutations",
        [&]() {
            if (source == DataMutationSource::RestrictedApp) {
                const HRESULT allowed = store_.RequireRestrictedAppPersistence();
                if (FAILED(allowed)) return allowed;
            }
            config::Snapshot snapshot;
            HRESULT result =
                store_.Read(snapshot);
            if (FAILED(result)) {
                return result;
            }
            std::optional<
                std::filesystem::path>
                primary_directory;
            std::optional<
                std::filesystem::path>
                user_directory;
            result =
                data_store_.Apply(
                    snapshot,
                    request,
                    data_result,
                    user_directory,
                    primary_directory);
            if (FAILED(result)) {
                return result;
            }
            if (primary_directory ||
                user_directory) {
                config::Snapshot updated;
                const auto& directory =
                    primary_directory
                        ? *primary_directory
                        : *user_directory;
                const auto kind =
                    primary_directory
                        ? SharedDictionaryKind::
                              SystemPrimaryDictionary
                        : SharedDictionaryKind::
                              UserDictionary;
                result =
                    store_
                        .PublishSyncDirectory(
                            snapshot.revision,
                            kind,
                            directory,
                            trace,
                            trace_result
                                .broker_activity_id,
                            updated);
                if (FAILED(result)) {
                    return result;
                }
                std::vector<uint8_t>
                    ignored;
                result =
                    PublishSnapshot(
                        updated,
                        updated.revision !=
                            snapshot.revision,
                        trace,
                        ignored,
                        trace_result);
                if (FAILED(result)) {
                    return result;
                }
            }
            Touch();
            return S_OK;
        });
}

void Runtime::AddObject() noexcept {
    ++objects_;
    Touch();
}

void Runtime::RemoveObject() noexcept {
    --objects_;
    Touch();
}

void Runtime::LockServer() noexcept {
    ++server_locks_;
    Touch();
}

void Runtime::UnlockServer() noexcept {
    if (server_locks_ > 0) {
        --server_locks_;
    }
    Touch();
}

void Runtime::Touch() noexcept {
    last_activity_.store(
        ::GetTickCount64(),
        std::memory_order_relaxed);
}

bool Runtime::ShouldExit() const noexcept {
    return objects_.load(
               std::memory_order_relaxed) ==
               0 &&
        server_locks_.load(
            std::memory_order_relaxed) ==
            0 &&
        ::GetTickCount64() -
                last_activity_.load(
                    std::memory_order_relaxed) >=
            kIdleTimeoutMs;
}

bool Runtime::CanWriteConfiguration()
    const noexcept {
    return !IsReader() && integrity_rid_ >=
        SECURITY_MANDATORY_MEDIUM_RID;
}

HRESULT Runtime::RequireWritable() const noexcept {
    if (IsReader()) return E_ACCESSDENIED;
    return CanWriteConfiguration() ? S_OK : config::kBrokerMutationHandoffRequired;
}

void Runtime::SyncLauncherSession(bool enabled) const noexcept {
    if (!UsesInstalledStore() || HasConfigRegistrySubKeyOverride()) return;
    const HRESULT result = enabled ? config::StartBrokerLauncher() : config::StopBrokerLauncher();
    std::ignore = log::CheckHResult(result, enabled ? "Start opt-in Launcher" : "Stop opt-out Launcher");
}

DWORD Runtime::IntegrityRid()
    const noexcept {
    return integrity_rid_;
}

} // namespace qiqi::broker
