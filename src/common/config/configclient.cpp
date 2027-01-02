// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config/configclient.h"

#include "common/config/cfgproto.h"
#include "common/platform/appcontainer.h"
#include "common/config/dataclient.h"
#include "common/config/cfgreg.h"
#include "common/support/comobj.h"
#include "common/config/configrpc.h"
#include "common/support/guids.h"
#include "common/log/logger.h"
#include "common/support/RAII.h"
#include "common/platform/brokerctrl.h"
#include "common/appearance/skin.h"
#include "common/support/threadpool.h"

#include <wrl/client.h>
#include <gsl/gsl>
#include <atomic>
#include <memory>
#include <new>
#include <optional>
#include <shared_mutex>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <utility>

namespace qiqi::config {
namespace {

using Microsoft::WRL::ComPtr;
namespace wire = broker::cfgproto;

std::atomic<int> g_config_read_route_override{-1};
std::atomic<LONG> g_broker_read_failure_override{
    S_OK};
std::atomic<size_t>
    g_broker_read_failure_count{0};

static_assert(
    std::is_nothrow_move_assignable_v<
        Snapshot>);

struct CacheState {
    std::shared_mutex mutex;
    Snapshot value;
    bool valid = false;
};

CacheState g_cache;

HRESULT SetProxySecurity(
    IUnknown* proxy) noexcept {
    const HRESULT result =
        ::CoSetProxyBlanket(
            proxy,
            RPC_C_AUTHN_WINNT,
            RPC_C_AUTHZ_DEFAULT,
            nullptr,
            RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
            RPC_C_IMP_LEVEL_IMPERSONATE,
            nullptr,
            EOAC_NONE);
    std::ignore = log::CheckHResult(
        result,
        "ConfigClient::CoSetProxyBlanket");
    return result;
}

HRESULT HandoffBroker() noexcept {
    QIQI_LOG_CAT_INFO(
        log::Keyword::Config,
        "ConfigClient requesting Broker "
        "handoff for a desktop client");
    const HRESULT result =
        RequestBrokerHandoff();
    if (FAILED(result)) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "ConfigClient Broker handoff "
            "failed (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                result));
    } else {
        QIQI_LOG_CAT_INFO(
            log::Keyword::Config,
            "ConfigClient Broker handoff "
            "completed");
    }
    return result;
}

enum class SnapshotCommitMode {
    PreserveNewer,
    Replace,
};

HRESULT CommitSnapshot(
    Snapshot decoded,
    Snapshot& output,
    SnapshotCommitMode commit_mode =
        SnapshotCommitMode::PreserveNewer)
    noexcept {
    try {
        output = decoded;
        {
            std::unique_lock lock(
                g_cache.mutex);
            if (commit_mode ==
                    SnapshotCommitMode::
                        PreserveNewer &&
                g_cache.valid &&
                g_cache.value.revision >
                    decoded.revision) {
                Snapshot latest =
                    g_cache.value;
                output = std::move(latest);
                return S_OK;
            }
            g_cache.value =
                std::move(decoded);
            g_cache.valid = true;
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (const std::system_error& error) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "Config cache synchronization failed "
            "(error={})",
            error.code().value());
        return SystemErrorToHResult(
            error);
    }
}

void LogSnapshotCorrelation(
    const trace::Context& context,
    const Snapshot& snapshot) noexcept {
    if (snapshot.commit_trace_id ==
            GUID_NULL ||
        snapshot.commit_activity_id ==
            GUID_NULL) {
        return;
    }
    QIQI_LOG_CTX(
        log::Level::info,
        (log::LogContext{
            log::Keyword::Config,
            log::Opcode::Info,
            &context.caller_activity_id,
            &snapshot.commit_activity_id,
            &snapshot.commit_trace_id}),
    "ConfigClient applied broker snapshot "
        "revision={} commit_revision={}",
        snapshot.revision,
        snapshot.commit_revision);
}

void ApplyTraceResult(
    const trace::Result& trace_result,
    Snapshot& snapshot) noexcept {
    snapshot.commit_trace_id =
        trace_result.commit_trace_id;
    snapshot.commit_activity_id =
        trace_result.commit_activity_id;
    snapshot.commit_revision =
        trace_result.commit_revision;
}

HRESULT DecodeAndCommit(
    HRESULT call_result,
    std::optional<uint64_t> read_revision,
    ULONG size,
    byte* raw,
    const trace::Context& context,
    const trace::Result& trace_result,
    Snapshot& output) noexcept {
    const ScopedCoTaskMem memory(raw);
    if (call_result == S_FALSE) {
        if (!read_revision) return E_UNEXPECTED;
        const HRESULT cached =
            CopyCachedSnapshot(output);
        if (cached != S_OK) {
            return FAILED(cached)
                ? cached
                : E_UNEXPECTED;
        }
        const HRESULT reconciled = detail::ReconcileUnchangedRead(*read_revision, trace_result, output);
        if (reconciled != S_FALSE) return reconciled;
        Snapshot confirmed =
            std::move(output);
        const HRESULT commit_result =
            CommitSnapshot(
                std::move(confirmed),
                output);
        if (FAILED(
                commit_result)) {
            return commit_result;
        }
        LogSnapshotCorrelation(
            context,
            output);
        return output.revision == *read_revision ? S_FALSE : S_OK;
    }
    if (FAILED(call_result)) {
        return call_result;
    }
    if (size == 0 || !raw) {
        return E_UNEXPECTED;
    }
    std::vector<uint8_t> bytes;
    HRESULT result =
        ReadRpcBuffer(size, raw, bytes);
    if (FAILED(result)) {
        return result;
    }
    Snapshot decoded;
    result = DecodeSnapshot(
        bytes,
        decoded);
    if (FAILED(result)) {
        return result;
    }
    if (trace_result.revision !=
        decoded.revision) {
        return E_UNEXPECTED;
    }
    ApplyTraceResult(
        trace_result,
        decoded);
    result = CommitSnapshot(
        std::move(decoded),
        output);
    if (SUCCEEDED(result)) {
        LogSnapshotCorrelation(
            context,
            output);
    }
    return result;
}

HRESULT ReadBuiltinSnapshot(
    Snapshot& output) noexcept {
    Snapshot snapshot;
    const HRESULT result =
        MakeBuiltinImeSkinCatalog(
            snapshot.skin_catalog);
    if (FAILED(result)) {
        return result;
    }
    return CommitSnapshot(
        std::move(snapshot),
        output,
        SnapshotCommitMode::Replace);
}

enum class Operation {
    Read,
    Save,
    Reset,
    SyncDirectory,
};

HRESULT RequireBrokerRoute() noexcept {
    ConfigReadRoute route =
        ConfigReadRoute::BuiltinDefaults;
    const HRESULT result =
        QueryProcessConfigReadRoute(
            route);
    if (FAILED(result)) {
        return result;
    }
    return route ==
            ConfigReadRoute::Broker
        ? S_OK
        : E_ACCESSDENIED;
}

HRESULT SubmitWriteRelay(const auto& change, const trace::Context& trace, wire::Receipt& receipt) noexcept {
    try {
        wire::Request request;
        HRESULT result = ::CoCreateGuid(&request.id);
        if (FAILED(result)) return result;
        request.trace = trace;
        request.value = change;
        request.domain = wire::FrameDomain::Installed;
        std::vector<uint8_t> input;
        result = wire::EncodeRequest(request, input);
        if (FAILED(result)) return result;

        const ScopedComInitialization com(COINIT_MULTITHREADED, ComChangedApartmentMode::ReuseExisting);
        if (FAILED(com.Result())) return com.Result();
        ComPtr<IQiQiWriteRelay> relay;
        result = ::CoCreateInstance(kClsidQiQiConfigReader, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&relay));
        if (FAILED(result)) return result;
        if (!relay) return E_UNEXPECTED;
        ULONG size = 0;
        byte* raw = nullptr;
        // AppContainer uses its default COM proxy security, just like the packaged probe.
        result = relay->Submit(gsl::narrow_cast<ULONG>(input.size()), input.data(), &size, &raw);
        const ScopedCoTaskMem free_receipt(raw);
        if (result != S_OK) return FAILED(result) ? result : E_UNEXPECTED;

        std::vector<uint8_t> bytes;
        result = ReadRpcBuffer(size, raw, bytes, wire::kMaxReceiptBytes);
        if (FAILED(result)) return result;
        HRESULT commit = E_PENDING;
        result = wire::DecodeReceipt(bytes, request, commit, receipt);
        return FAILED(result) ? result : commit;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }
}

constexpr bool IsMutation(
    Operation operation) noexcept {
    return operation !=
        Operation::Read;
}

bool ShouldHandoffBroker(
    Operation operation,
    HRESULT result,
    bool handoff_attempted) noexcept {
    return SelectBrokerHandoff(
        IsMutation(operation),
        result,
        handoff_attempted,
        IsProcessAppContainer()) !=
        BrokerHandoffReason::None;
}

constexpr std::string_view OperationName(
    Operation operation) noexcept {
    switch (operation) {
        case Operation::Read:
            return "read";
        case Operation::Save:
            return "save";
        case Operation::Reset:
            return "reset";
        case Operation::SyncDirectory:
            return "publish-sync-directory";
    }
    return "unknown";
}

struct Request {
    Operation operation = Operation::Read;
    uint64_t known_revision = 0;
    uint64_t expected_revision = 0;
    trace::Context trace;
    std::optional<SaveRequest> save;
    std::optional<SyncDirectoryRequest>
        sync_directory;
    AsyncCompletion completion;
};

const CLSID& ConfigBrokerClass(Operation operation) noexcept {
    return operation == Operation::Read && IsProcessAppContainer()
        ? kClsidQiQiConfigReader
        : kClsidQiQiConfigBroker;
}

HRESULT ExecuteLocalConfigRequest(
    Operation operation,
    Snapshot& output,
    bool& handled) noexcept {
    handled = false;
    ConfigReadRoute route =
        ConfigReadRoute::BuiltinDefaults;
    const HRESULT route_result =
        QueryProcessConfigReadRoute(
            route);
    if (FAILED(route_result)) {
        handled = true;
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "ConfigClient capability route query "
            "failed (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                route_result));
        return route_result;
    }
    if (route ==
        ConfigReadRoute::Broker) {
        return S_OK;
    }
    handled = true;
    if (operation !=
        Operation::Read) {
        return E_ACCESSDENIED;
    }
    QIQI_LOG_CAT_DEBUG(
        log::Keyword::Config,
        "ConfigClient selected local read "
        "route (route={})",
        ConfigReadRouteName(route));
    return route ==
                ConfigReadRoute::AppContainerRegistry
        ? ReadSnapshotFromRegistry(
              output)
        : ReadBuiltinSnapshot(output);
}

HRESULT CreateAsyncBroker(
    REFCLSID clsid,
    ComPtr<AsyncIQiQiConfigBroker>& output,
    ComPtr<ISynchronize>& completion)
    noexcept {
    ComPtr<IQiQiConfigBroker> synchronous;
    const HRESULT result =
        ::CoCreateInstance(
            clsid,
            nullptr,
            CLSCTX_LOCAL_SERVER,
            IID_PPV_ARGS(&synchronous));
    if (FAILED(result) ||
        !synchronous) {
        QIQI_LOG_CAT_WARN(
            log::Keyword::Config,
            "ConfigClient::CoCreateInstance "
            "(hr=0x{:08X})",
        gsl::narrow_cast<unsigned long>(
                result));
        return FAILED(result)
            ? result
            : E_UNEXPECTED;
    }
    HRESULT security = IsEqualGUID(clsid, kClsidQiQiConfigReader) ? S_OK : SetProxySecurity(synchronous.Get());
    if (FAILED(security)) {
        return security;
    }
    ComPtr<ICallFactory> call_factory;
    security = synchronous.As(
        &call_factory);
    std::ignore = log::CheckHResult(
        security,
        "ConfigClient::QueryInterface("
        "ICallFactory)");
    if (FAILED(security)) {
        return security;
    }
    ComPtr<IUnknown> call_object;
    IUnknown* raw_call = nullptr;
#pragma warning(suppress : 26447) // COM call objects report failures through HRESULT.
    security =
        call_factory->CreateCall(
            __uuidof(
                AsyncIQiQiConfigBroker),
            nullptr,
            IID_IUnknown,
            &raw_call);
    std::ignore = log::CheckHResult(
        security,
        "ConfigClient::ICallFactory::"
        "CreateCall");
    if (FAILED(security)) {
        return security;
    }
    call_object.Attach(raw_call);
    security = call_object.As(
        &completion);
    if (FAILED(security)) {
        return security;
    }
    security = call_object.As(&output);
    std::ignore = log::CheckHResult(
        security,
        "ConfigClient::QueryInterface("
        "AsyncIQiQiConfigBroker call)");
    return security;
}

HRESULT EncodeInput(
    const Request& request,
    std::vector<uint8_t>& bytes) noexcept {
    HRESULT result = S_OK;
    switch (request.operation) {
        case Operation::Save:
            result = request.save
                ? EncodeSaveRequest(
                      *request.save,
                      bytes)
                : E_INVALIDARG;
            break;
        case Operation::SyncDirectory:
            result =
                request.sync_directory
                    ? EncodeSyncDirectoryRequest(
                          *request.sync_directory,
                          bytes)
                    : E_INVALIDARG;
            break;
        case Operation::Read:
        case Operation::Reset:
            return S_OK;
    }
    return result;
}

uint64_t RequestRevision(
    const Request& request) noexcept {
    switch (request.operation) {
        case Operation::Read:
            return request.known_revision;
        case Operation::Reset:
            return request
                .expected_revision;
        case Operation::Save:
            return request.save
                ? request.save
                      ->expected_revision
                : 0;
        case Operation::SyncDirectory:
            return request
                    .sync_directory
                ? request.sync_directory
                      ->expected_revision
                : 0;
    }
    return 0;
}

HRESULT ExecuteAsync(
    const Request& request,
    Snapshot& output) noexcept {
    trace::Result trace_result;
    trace::OperationSpan operation(
        "ConfigClient",
        OperationName(request.operation),
        trace::Endpoint::Client,
        RequestRevision(request),
        request.trace,
        trace_result);
    if (!operation.Valid()) {
        return operation.Finish(
            E_INVALIDARG);
    }
    bool local_route_handled = false;
    HRESULT result =
        ExecuteLocalConfigRequest(
            request.operation,
            output,
            local_route_handled);
    if (local_route_handled) {
        return operation.Finish(
            result);
    }
    const HRESULT broker_read_override =
        g_broker_read_failure_override.load(
            std::memory_order_acquire);
    if (request.operation ==
            Operation::Read &&
        FAILED(
            broker_read_override)) {
        g_broker_read_failure_count
            .fetch_add(
                1,
                std::memory_order_relaxed);
        return operation.Finish(
            broker_read_override);
    }
    std::vector<uint8_t> input;
    result = EncodeInput(
        request,
        input);
    if (FAILED(result)) {
        return operation.Finish(
            result);
    }

    bool handoff_attempted =
        false;
    const CLSID& clsid = ConfigBrokerClass(request.operation);
    for (;;) {
        ComPtr<AsyncIQiQiConfigBroker>
            broker;
        ComPtr<ISynchronize> completion;
        result = CreateAsyncBroker(
            clsid,
            broker,
            completion);
        if (FAILED(result)) {
            if (ShouldHandoffBroker(
                    request.operation,
                    result,
                    handoff_attempted)) {
                result = HandoffBroker();
                if (FAILED(result)) {
                    return operation.Finish(
                        result);
                }
                handoff_attempted =
                    true;
                continue;
            }
            return operation.Finish(
                result);
        }
        ULONG raw_size = 0;
        switch (request.operation) {
            case Operation::Read:
                result =
                    broker->Begin_Read(
                        request.known_revision,
                        &operation.GetContext(),
                        &raw_size);
                break;
            case Operation::Save:
                result =
                    broker->Begin_Save(
                        gsl::narrow_cast<ULONG>(
                            input.size()),
                        input.data(),
                        &operation.GetContext(),
                        &raw_size);
                break;
            case Operation::Reset:
                result =
                    broker->Begin_Reset(
                        request.expected_revision,
                        &operation.GetContext(),
                        &raw_size);
                break;
            case Operation::SyncDirectory:
                result =
                    broker
                        ->Begin_PublishSyncDirectory(
                            gsl::narrow_cast<ULONG>(
                                input.size()),
                            input.data(),
                            &operation.GetContext(),
                            &raw_size);
                break;
        }
        if (FAILED(result)) {
            if (!ShouldHandoffBroker(
                    request.operation,
                    result,
                    handoff_attempted)) {
                return operation.Finish(
                    result);
            }
            ResetComPtrNoThrow(
                broker);
            ResetComPtrNoThrow(
                completion);
            result =
                HandoffBroker();
            if (FAILED(result)) {
                return operation.Finish(
                    result);
            }
            handoff_attempted = true;
            continue;
        }

#pragma warning(suppress : 26447) // ISynchronize reports wait failures through HRESULT.
        result = completion->Wait(
            0,
            INFINITE);
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }

        byte* raw = nullptr;
        switch (request.operation) {
            case Operation::Read:
                result =
                    broker->Finish_Read(
                        &raw_size,
                        &raw,
                        &operation.GetResult());
                break;
            case Operation::Save:
                result =
                    broker->Finish_Save(
                        &raw_size,
                        &raw,
                        &operation.GetResult());
                break;
            case Operation::Reset:
                result =
                    broker->Finish_Reset(
                        &raw_size,
                        &raw,
                        &operation.GetResult());
                break;
            case Operation::SyncDirectory:
                result =
                    broker
                        ->Finish_PublishSyncDirectory(
                            &raw_size,
                            &raw,
                            &operation.GetResult());
                break;
        }
        result = DecodeAndCommit(
            result,
            request.operation == Operation::Read ? std::optional{request.known_revision} : std::nullopt,
            raw_size,
            raw,
            operation.GetContext(),
            operation.GetResult(),
            output);
        if (!ShouldHandoffBroker(
                request.operation,
                result,
                handoff_attempted)) {
            return operation.Finish(
                result);
        }
        ResetComPtrNoThrow(
            broker);
        ResetComPtrNoThrow(
            completion);
        result =
            HandoffBroker();
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        handoff_attempted = true;
    }
}

void CompleteRequest(
    const Request& request,
    HRESULT result,
    const Snapshot& snapshot) noexcept {
    if (result == S_FALSE) {
        result = S_OK;
    }
    try {
        request.completion(
            result,
            snapshot);
    } catch (...) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "ConfigClient async "
            "completion failed");
    }
}

void RunRequest(Request& queued) noexcept {
    const ScopedComModuleCall module_call;
    // Drop callback captures before COM is uninitialized on this worker.
    const Request request(std::move(queued));
    HRESULT result =
        module_call.Result();
    Snapshot snapshot;
    if (FAILED(result)) {
        CompleteRequest(
            request,
            result,
            snapshot);
        return;
    }
    const ScopedComInitialization com(
        COINIT_MULTITHREADED,
        ComChangedApartmentMode::ReuseExisting);
    result = com.Result();
    if (SUCCEEDED(result)) {
        result =
            ExecuteAsync(
                request,
                snapshot);
    }
    CompleteRequest(
        request,
        result,
        snapshot);
}

HRESULT SubmitAsync(
    Request request) noexcept {
    const HRESULT result = SubmitModuleCallback(
        [request = std::move(request)]() mutable noexcept { RunRequest(request); });
    std::ignore = log::CheckHResult(result, "ConfigClient::SubmitModuleCallback");
    return result;
}

template <typename Invoke>
HRESULT ExecuteSync(
    Operation operation_kind,
    uint64_t revision,
    const trace::Context& trace,
    Invoke&& invoke,
    Snapshot& output) noexcept {
    const ScopedComModuleCall module_call;
    trace::Result trace_result;
    trace::OperationSpan operation(
        "ConfigClient",
        OperationName(operation_kind),
        trace::Endpoint::Client,
        revision,
        trace,
        trace_result);
    if (!operation.Valid()) {
        return operation.Finish(
            E_INVALIDARG);
    }
    if (FAILED(module_call.Result())) {
        return operation.Finish(
            module_call.Result());
    }
    bool local_route_handled = false;
    HRESULT result =
        ExecuteLocalConfigRequest(
            operation_kind,
            output,
            local_route_handled);
    if (local_route_handled) {
        return operation.Finish(
            result);
    }
    const HRESULT broker_read_override =
        g_broker_read_failure_override.load(
            std::memory_order_acquire);
    if (operation_kind ==
            Operation::Read &&
        FAILED(
            broker_read_override)) {
        g_broker_read_failure_count
            .fetch_add(
                1,
                std::memory_order_relaxed);
        return operation.Finish(
            broker_read_override);
    }
    const ScopedComInitialization com(
        COINIT_MULTITHREADED,
        ComChangedApartmentMode::ReuseExisting);
    if (FAILED(com.Result())) {
        return operation.Finish(
            com.Result());
    }
    bool handoff_attempted =
        false;
    const CLSID& clsid = ConfigBrokerClass(operation_kind);
    for (;;) {
        ComPtr<IQiQiConfigBroker>
            broker;
        const HRESULT create_result =
            ::CoCreateInstance(
                clsid,
                nullptr,
                CLSCTX_LOCAL_SERVER,
                IID_PPV_ARGS(&broker));
        if (FAILED(create_result) ||
            !broker) {
            const HRESULT activation_result =
                FAILED(create_result)
                    ? create_result
                    : E_UNEXPECTED;
            if (ShouldHandoffBroker(
                    operation_kind,
                    activation_result,
                    handoff_attempted)) {
                const HRESULT
                    handoff_result =
                    HandoffBroker();
                if (FAILED(
                        handoff_result)) {
                    return operation.Finish(
                        handoff_result);
                }
                handoff_attempted =
                    true;
                continue;
            }
            return operation.Finish(
                activation_result);
        }
        result = IsEqualGUID(clsid, kClsidQiQiConfigReader) ? S_OK : SetProxySecurity(broker.Get());
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        ULONG raw_size = 0;
        byte* raw = nullptr;
        result = invoke(
            broker.Get(),
            raw_size,
            raw,
            operation.GetContext(),
            operation.GetResult());
        result = DecodeAndCommit(
            result,
            operation_kind == Operation::Read ? std::optional{revision} : std::nullopt,
            raw_size,
            raw,
            operation.GetContext(),
            operation.GetResult(),
            output);
        if (!ShouldHandoffBroker(
                operation_kind,
                result,
                handoff_attempted)) {
            return operation.Finish(
                result);
        }
        ResetComPtrNoThrow(
            broker);
        result =
            HandoffBroker();
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        handoff_attempted = true;
    }
}

} // namespace

HRESULT QueryProcessConfigReadRoute(
    ConfigReadRoute& route) noexcept {
    route =
        ConfigReadRoute::Broker;
    const int route_override =
        g_config_read_route_override.load(
            std::memory_order_acquire);
    if (route_override >= 0) {
        switch (route_override) {
        case std::to_underlying(
            ConfigReadRoute::Broker):
            route =
                ConfigReadRoute::Broker;
            return S_OK;
        case std::to_underlying(
            ConfigReadRoute::
                AppContainerRegistry):
            route =
                ConfigReadRoute::
                    AppContainerRegistry;
            return S_OK;
        case std::to_underlying(
            ConfigReadRoute::
                BuiltinDefaults):
            route =
                ConfigReadRoute::
                    BuiltinDefaults;
            return S_OK;
        default:
            return E_INVALIDARG;
        }

    }
    AppContainerCapabilityState
        capabilities{};
    const HRESULT query_result =
        QueryCurrentProcessAppContainerCapabilities(
            capabilities);
    if (FAILED(query_result)) {
        return query_result;
    }
    if (!capabilities.is_app_container) {
        return S_OK;
    }
    route =
        ConfigReadRoute::
            BuiltinDefaults;
    route =
        SelectConfigReadRoute(
            true,
            capabilities.has_lpac_com,
            capabilities.has_registry_read);
    return S_OK;
}

HRESULT QueryProcessCanUseBroker(
    bool& available) noexcept {
    available = false;
    ConfigReadRoute route =
        ConfigReadRoute::
            BuiltinDefaults;
    const HRESULT result =
        QueryProcessConfigReadRoute(
            route);
    if (FAILED(result)) {
        return result;
    }
    available =
        route ==
        ConfigReadRoute::Broker;
    return S_OK;
}

void SetConfigReadRouteOverrideForTest(
    std::optional<
        ConfigReadRoute> route) noexcept {
    g_config_read_route_override.store(
        route
            ? std::to_underlying(
                *route)
            : -1,
        std::memory_order_release);
}

void InvalidateCachedSnapshotForTest() noexcept {
    try {
        const std::unique_lock lock(
            g_cache.mutex);
        g_cache.value = {};
        g_cache.valid = false;
    } catch (
        const std::system_error& error) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "Config cache invalidation failed "
            "(error={})",
            error.code().value());
    } catch (...) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "Config cache invalidation failed");
    }
}

void SetBrokerReadFailureForTest(
    std::optional<HRESULT> result) noexcept {
    g_broker_read_failure_count.store(
        0,
        std::memory_order_release);
    g_broker_read_failure_override.store(
        result.value_or(S_OK),
        std::memory_order_release);
}

size_t BrokerReadFailureCountForTest()
    noexcept {
    return g_broker_read_failure_count
        .load(
            std::memory_order_acquire);
}

uint64_t CachedRevision() noexcept {
    try {
        const std::shared_lock lock(
            g_cache.mutex);
        return g_cache.valid
            ? g_cache.value.revision
            : 0;
    } catch (const std::system_error& error) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "Config cache revision lock failed "
            "(error={})",
            error.code().value());
        return 0;
    }
}

HRESULT CopyCachedSnapshot(
    Snapshot& output) noexcept {
    try {
        Snapshot copy;
        {
            const std::shared_lock lock(
                g_cache.mutex);
            if (!g_cache.valid) {
                return S_FALSE;
            }
            copy = g_cache.value;
        }
        output = std::move(copy);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (const std::system_error& error) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Config,
            "Config cache copy lock failed "
            "(error={})",
            error.code().value());
        return SystemErrorToHResult(
            error);
    }
}

HRESULT ReadSnapshotFromRegistry(
    Snapshot& output) noexcept {
    try {
        ScopedRegKey key;
        HRESULT result =
            OpenConfigRegistryKeyResult(
                key.Put(),
                KEY_READ);
        if (FAILED(result)) {
            return result;
        }
        Snapshot snapshot;
        if (!LoadConfigFromRegistry(
                snapshot.value,
                &snapshot.revision)) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA);
        }
        result =
            LoadImeSkinCatalog(
                snapshot.skin_catalog);
        if (result ==
            HRESULT_FROM_WIN32(
                ERROR_FILE_NOT_FOUND)) {
            QIQI_LOG_CAT_WARN(
                log::Keyword::Config,
                "Registry snapshot has no skin "
                "catalog; using built-in skins "
                "for startup");
            result =
                MakeBuiltinImeSkinCatalog(
                    snapshot.skin_catalog);
        }
        if (FAILED(result)) {
            return result;
        }
        result =
            LoadUserDictSyncDirectoryFromRegistry(
                snapshot
                    .user_dict_sync_directory);
        if (FAILED(result) &&
            result !=
                HRESULT_FROM_WIN32(
                    ERROR_FILE_NOT_FOUND)) {
            return result;
        }
        result =
            LoadSharedDictionarySyncDirectoryFromRegistry(
                SharedDictionaryKind::SystemPrimaryDictionary,
                snapshot.primary_dict_sync_directory);
        if (FAILED(result) &&
            result != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) {
            return result;
        }
        result =
            LoadConfigCommitTraceFromRegistry(
                snapshot.commit_trace_id,
                snapshot.commit_activity_id,
                snapshot.commit_revision);
        if (FAILED(result) &&
            result !=
                HRESULT_FROM_WIN32(
                    ERROR_FILE_NOT_FOUND)) {
            return result;
        }
        if (snapshot.commit_revision >
            snapshot.revision) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA);
        }
        snapshot.loaded_from_registry = true;
        return CommitSnapshot(
            std::move(snapshot),
            output);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (
        const std::system_error& error) {
        return SystemErrorToHResult(
            error);
    }
}

HRESULT detail::ReconcileUnchangedRead(uint64_t requested_revision,
    const trace::Result& response, Snapshot& cached) noexcept {
    if (response.revision != requested_revision || cached.revision < requested_revision) {
        return E_UNEXPECTED;
    }
    if (cached.revision > requested_revision) return S_OK;
    ApplyTraceResult(response, cached);
    cached.loaded_from_registry = false;
    return S_FALSE;
}

HRESULT ReadSnapshot(
    Snapshot& output) noexcept {
    return ReadSnapshot(
        trace::CreateContext(),
        output);
}

HRESULT ReadSnapshot(
    const trace::Context& trace,
    Snapshot& output) noexcept {
    const uint64_t revision =
        CachedRevision();
    return ExecuteSync(
        Operation::Read,
        revision,
        trace,
        [revision](
            IQiQiConfigBroker* broker,
            ULONG& raw_size,
            byte*& raw,
            trace::Context& call_trace,
            trace::Result& trace_result) {
            if (!broker) {
                return E_POINTER;
            }
            return broker->Read(
                revision,
                &call_trace,
                &raw_size,
                &raw,
                &trace_result);
        },
        output);
}

HRESULT ReadSnapshotForStartup(
    Snapshot& output) noexcept {
    Snapshot snapshot;
    const HRESULT cached_result =
        CopyCachedSnapshot(snapshot);
    if (cached_result == S_OK) {
        output =
            std::move(snapshot);
        return cached_result;
    }
    if (IsProcessAppContainer()) {
        return ReadSnapshot(output);
    }

    Snapshot registry_snapshot;
    const HRESULT registry_result =
        ReadSnapshotFromRegistry(
            registry_snapshot);
    if (SUCCEEDED(registry_result)) {
        QIQI_LOG_CAT_INFO(
            log::Keyword::Config,
            "Config cold startup using "
            "durable registry snapshot");
        output =
            std::move(
                registry_snapshot);
        return registry_result;
    }

    Snapshot broker_snapshot;
    const HRESULT broker_result =
        ReadSnapshot(broker_snapshot);
    if (SUCCEEDED(broker_result)) {
        output =
            std::move(
                broker_snapshot);
        return broker_result;
    }
    QIQI_LOG_CAT_ERROR(
        log::Keyword::Config,
        "Config startup snapshot failed "
        "(broker_hr=0x{:08X}, "
        "registry_hr=0x{:08X})",
        gsl::narrow_cast<
            unsigned long>(
            broker_result),
        gsl::narrow_cast<
            unsigned long>(
            registry_result));
    return registry_result;
}

HRESULT SaveSnapshot(
    const SaveRequest& request,
    Snapshot& output) noexcept {
    return SaveSnapshot(
        request,
        trace::CreateContext(),
        output);
}

HRESULT SaveSnapshot(
    const SaveRequest& request,
    const trace::Context& trace,
    Snapshot& output) noexcept {
    std::vector<uint8_t> bytes;
    const HRESULT result =
        EncodeSaveRequest(
            request,
            bytes);
    if (FAILED(result)) {
        return result;
    }
    return ExecuteSync(
        Operation::Save,
        request.expected_revision,
        trace,
        [bytes = std::move(bytes)](
            IQiQiConfigBroker* broker,
            ULONG& raw_size,
            byte*& raw,
            trace::Context& call_trace,
            trace::Result& trace_result) mutable {
            if (!broker) {
                return E_POINTER;
            }
            return broker->Save(
                gsl::narrow_cast<ULONG>(
                    bytes.size()),
                bytes.data(),
                &call_trace,
                &raw_size,
                &raw,
                &trace_result);
        },
        output);
}

HRESULT ResetSnapshot(
    uint64_t expected_revision,
    Snapshot& output) noexcept {
    return ResetSnapshot(
        expected_revision,
        trace::CreateContext(),
        output);
}

HRESULT SaveQuickSettings(const wire::QuickSettingsChange& request, const trace::Context& trace,
    wire::QuickSettingReceipt& receipt) noexcept {
    receipt = {};
    const ScopedComModuleCall module_call;
    trace::Result trace_result;
    trace::OperationSpan operation("ConfigClient", "save-quick-settings", trace::Endpoint::Client,
        request.expected_revision, trace, trace_result);
    if (!operation.Valid()) return operation.Finish(E_INVALIDARG);
    if (FAILED(module_call.Result())) return operation.Finish(module_call.Result());
    if (!IsProcessAppContainer()) return operation.Finish(E_ACCESSDENIED);
    const HRESULT route = RequireBrokerRoute();
    if (FAILED(route)) return operation.Finish(route);

    wire::Receipt reply;
    const HRESULT result = SubmitWriteRelay(request, operation.GetContext(), reply);
    if (FAILED(result)) return operation.Finish(result);
    const auto* saved = std::get_if<wire::QuickSettingReceipt>(&reply);
    if (!saved) return operation.Finish(HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    receipt = *saved;
    trace_result.revision = saved->committed_revision;
    trace_result.commit_revision = saved->committed_revision;
    return operation.Finish(S_OK);
}

HRESULT ResetSnapshot(
    uint64_t expected_revision,
    const trace::Context& trace,
    Snapshot& output) noexcept {
    return ExecuteSync(
        Operation::Reset,
        expected_revision,
        trace,
        [expected_revision](
            IQiQiConfigBroker* broker,
            ULONG& raw_size,
            byte*& raw,
            trace::Context& call_trace,
            trace::Result& trace_result) {
            if (!broker) {
                return E_POINTER;
            }
            return broker->Reset(
                expected_revision,
                &call_trace,
                &raw_size,
                &raw,
                &trace_result);
        },
        output);
}

HRESULT PublishSyncDirectory(
    const SyncDirectoryRequest& request,
    Snapshot& output) noexcept {
    return PublishSyncDirectory(
        request,
        trace::CreateContext(),
        output);
}

HRESULT PublishSyncDirectory(
    const SyncDirectoryRequest& request,
    const trace::Context& trace,
    Snapshot& output) noexcept {
    std::vector<uint8_t> bytes;
    const HRESULT result =
        EncodeSyncDirectoryRequest(
            request,
            bytes);
    if (FAILED(result)) {
        return result;
    }
    return ExecuteSync(
        Operation::SyncDirectory,
        request.expected_revision,
        trace,
        [bytes = std::move(bytes)](
            IQiQiConfigBroker* broker,
            ULONG& raw_size,
            byte*& raw,
            trace::Context& call_trace,
            trace::Result& trace_result) mutable {
            if (!broker) {
                return E_POINTER;
            }
            return broker
                ->PublishSyncDirectory(
                    gsl::narrow_cast<ULONG>(
                        bytes.size()),
                    bytes.data(),
                    &call_trace,
                    &raw_size,
                    &raw,
                    &trace_result);
        },
        output);
}

HRESULT ReadSnapshotAsync(
    AsyncCompletion completion) noexcept {
    return ReadSnapshotAsync(
        trace::CreateContext(),
        std::move(completion));
}

HRESULT ReadSnapshotAsync(
    const trace::Context& trace,
    AsyncCompletion completion) noexcept {
    return SubmitAsync(Request{
        .operation = Operation::Read,
        .known_revision =
            CachedRevision(),
        .trace = trace,
        .completion =
            std::move(completion),
    });
}

HRESULT SaveSnapshotAsync(
    SaveRequest request,
    AsyncCompletion completion) noexcept {
    return SaveSnapshotAsync(
        std::move(request),
        trace::CreateContext(),
        std::move(completion));
}

HRESULT SaveSnapshotAsync(
    SaveRequest request,
    const trace::Context& trace,
    AsyncCompletion completion) noexcept {
    return SubmitAsync(Request{
        .operation = Operation::Save,
        .trace = trace,
        .save = std::move(request),
        .completion =
            std::move(completion),
    });
}

HRESULT ResetSnapshotAsync(
    uint64_t expected_revision,
    AsyncCompletion completion) noexcept {
    return ResetSnapshotAsync(
        expected_revision,
        trace::CreateContext(),
        std::move(completion));
}

HRESULT ResetSnapshotAsync(
    uint64_t expected_revision,
    const trace::Context& trace,
    AsyncCompletion completion) noexcept {
    return SubmitAsync(Request{
        .operation = Operation::Reset,
        .expected_revision =
            expected_revision,
        .trace = trace,
        .completion =
            std::move(completion),
    });
}

HRESULT PublishSyncDirectoryAsync(
    SyncDirectoryRequest request,
    AsyncCompletion completion) noexcept {
    return PublishSyncDirectoryAsync(
        std::move(request),
        trace::CreateContext(),
        std::move(completion));
}

HRESULT PublishSyncDirectoryAsync(
    SyncDirectoryRequest request,
    const trace::Context& trace,
    AsyncCompletion completion) noexcept {
    return SubmitAsync(Request{
        .operation =
            Operation::SyncDirectory,
        .trace = trace,
        .sync_directory =
            std::move(request),
        .completion =
            std::move(completion),
    });
}

HRESULT ApplyDataMutations(
    const data::Request& request,
    data::Result& output,
    const trace::Context& trace)
    noexcept {
    const ScopedComModuleCall
        module_call;
    trace::Result trace_result;
    trace::OperationSpan operation(
        "DataClient",
        "apply",
        trace::Endpoint::Client,
        0,
        trace,
        trace_result);
    if (!operation.Valid()) {
        return operation.Finish(
            E_INVALIDARG);
    }
    if (FAILED(module_call.Result())) {
        return operation.Finish(
            module_call.Result());
    }
    HRESULT result =
        RequireBrokerRoute();
    if (FAILED(result)) {
        return operation.Finish(
            result);
    }
    if (IsProcessAppContainer()) {
        wire::Receipt receipt;
        result = SubmitWriteRelay(request, operation.GetContext(), receipt);
        if (result == S_OK) {
            output = {};
            if (const auto* saved = std::get_if<wire::PhraseLearningReceipt>(&receipt)) {
                output.phrase_frequency_baseline = saved->baseline;
                output.phrase_frequency_sequence = saved->sequence;
            }
        }
        return operation.Finish(result);
    }
    std::vector<uint8_t> input;
    result =
        data::EncodeRequest(
            request, input);
    if (FAILED(result)) {
        return operation.Finish(
            result);
    }
    const ScopedComInitialization com(
        COINIT_MULTITHREADED,
        ComChangedApartmentMode::ReuseExisting);
    result = com.Result();
    if (FAILED(result)) {
        return operation.Finish(
            result);
    }
    bool handoff_attempted =
        false;
    for (;;) {
        ComPtr<IQiQiDataBroker>
            broker;
        result = ::CoCreateInstance(
            kClsidQiQiConfigBroker,
            nullptr,
            CLSCTX_LOCAL_SERVER,
            IID_PPV_ARGS(&broker));
        if (SUCCEEDED(result) &&
            broker) {
            result =
                SetProxySecurity(
                    broker.Get());
        }
        if (SUCCEEDED(result)) {
            ULONG result_size = 0;
            byte* raw_result = nullptr;
            result =
                broker->Apply(
                    gsl::narrow_cast<ULONG>(
                        input.size()),
                    input.data(),
                    &operation.GetContext(),
                    &result_size,
                    &raw_result,
                    &operation.GetResult());
            const ScopedCoTaskMem
                result_memory(
                    raw_result);
            if (SUCCEEDED(result)) {
                std::vector<uint8_t>
                    result_bytes;
                result =
                    ReadRpcBuffer(
                        result_size,
                        raw_result,
                        result_bytes,
                        data::
                            kMaxBrokerDataResultBytes);
                if (SUCCEEDED(
                        result)) {
                    result =
                        data::DecodeResult(
                            result_bytes,
                            output);
                    if (SUCCEEDED(result) && request.expected_config_revision) {
                        output.config_revision = operation.GetResult().revision;
                    }
                }
            }
        }
        if (SelectBrokerHandoff(
                true,
                result,
                handoff_attempted,
                IsProcessAppContainer()) ==
            BrokerHandoffReason::None) {
            return operation.Finish(
                result);
        }
        ResetComPtrNoThrow(
            broker);
        result =
            HandoffBroker();
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        handoff_attempted = true;
    }
}

} // namespace qiqi::config

namespace qiqi::data {

namespace {
std::atomic<ApplyOverrideForTest>
    g_apply_override{
        nullptr};
} // namespace

void SetApplyOverrideForTest(
    ApplyOverrideForTest override)
    noexcept {
    g_apply_override.store(
        override,
        std::memory_order_release);
}

HRESULT CanApply(
    bool& available) noexcept {
    return config::
        QueryProcessCanUseBroker(
            available);
}

bool HasApplyOverrideForTest()
    noexcept {
    return g_apply_override.load(
               std::memory_order_acquire) !=
        nullptr;
}

HRESULT Apply(
    const Request& request,
    Result& result,
    const trace::Context& trace) noexcept {
    if (const auto override =
            g_apply_override.load(
                std::memory_order_acquire)) {
        return override(
            request, result);
    }
    return config::ApplyDataMutations(
        request, result, trace);
}

HRESULT Apply(
    std::span<const Mutation>
        mutations,
    Result& result,
    const trace::Context& trace) noexcept {
    try {
        Request request;
        request.mutations.assign(
            mutations.begin(),
            mutations.end());
        return Apply(
            request, result, trace);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    }
}

HRESULT Apply(
    const Request& request,
    const trace::Context& trace) noexcept {
    Result result;
    return Apply(
        request, result, trace);
}

HRESULT Apply(
    std::span<const Mutation>
        mutations,
    const trace::Context& trace) noexcept {
    Result result;
    return Apply(
        mutations, result, trace);
}

} // namespace qiqi::data
