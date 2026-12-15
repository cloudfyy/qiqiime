// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/server.h"
#include "broker/cfgnotify.h"

#include "common/support/comobj.h"
#include "common/config/configrpc.h"
#include "common/config/configwire.h"
#include "common/storage/datawire.h"
#include "common/log/logger.h"

#include <wrl/client.h>
#include <gsl/gsl>
#include <new>
#include <span>
#include <string>
#include <utility>

namespace qiqi::broker {
namespace {

using Microsoft::WRL::ComPtr;

HRESULT ReportBrokerFailure(
    std::string_view operation,
    HRESULT result) noexcept {
    std::ignore = log::CheckHResult(
        result,
        operation,
        log::Level::warn,
        log::LogContext{
            log::Keyword::Config});
    return result;
}

class BrokerObject final
    : public ComObjectBase<
          BrokerObject,
          IQiQiConfigBroker,
          IQiQiDataBroker,
          IQiQiWriteRelay> {
public:
    using Base =
        ComObjectBase<
            BrokerObject,
            IQiQiConfigBroker,
            IQiQiDataBroker,
            IQiQiWriteRelay>;

    explicit BrokerObject(
        Runtime& runtime) noexcept
        : runtime_(runtime) {
        runtime_.AddObject();
    }

    ~BrokerObject() noexcept {
        runtime_.RemoveObject();
    }

    BrokerObject(
        const BrokerObject&) =
        delete;
#pragma warning(suppress : 26456)
    BrokerObject& operator=(
        const BrokerObject&) =
        delete;
    BrokerObject(
        BrokerObject&&) =
        delete;
#pragma warning(suppress : 26456)
    BrokerObject& operator=(
        BrokerObject&&) =
        delete;

    STDMETHODIMP QueryInterface(
        REFIID iid,
        void** object) noexcept override {
        if ((runtime_.IsReader() && IsEqualIID(iid, __uuidof(IQiQiDataBroker))) ||
            (!runtime_.HasWriteRelay() && IsEqualIID(iid, __uuidof(IQiQiWriteRelay)))) {
            if (!object) {
                return ReportBrokerFailure(
                    "BrokerObject::QueryInterface arguments",
                    E_POINTER);
            }
            *object = nullptr;
            return E_NOINTERFACE;
        }
        const HRESULT result =
            Base::QueryInterface(
                iid,
                object);
        QIQI_LOG_CAT_DEBUG(
            log::Keyword::Config,
            "BrokerObject::QueryInterface "
            "(sync={}, "
            "hr=0x{:08X})",
            IsEqualIID(
                iid,
                __uuidof(
                    IQiQiConfigBroker)),
            gsl::narrow_cast<unsigned long>(
                result));
        return result;
    }

    STDMETHODIMP Read(
        ULONGLONG known_revision,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept override {
        if (!snapshot_size ||
            !snapshot ||
            !trace_context ||
            !trace_result) {
            return ReportBrokerFailure(
                "ConfigBroker::Read arguments",
                E_POINTER);
        }
        *snapshot_size = 0;
        *snapshot = nullptr;
        trace::OperationSpan operation(
            "ConfigBroker",
            "read",
            trace::Endpoint::Broker,
            known_revision,
            *trace_context,
            *trace_result);
        if (!operation.Valid()) {
            return operation.Finish(
                E_INVALIDARG);
        }
        HRESULT result =
            ValidateCaller(
                operation,
                CallerAccess::Read);
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        operation.GetResult().revision =
            known_revision;
        std::vector<uint8_t> payload;
        result = runtime_.Read(
            known_revision,
            payload,
            operation.GetResult());
        if (result == S_FALSE) {
            return operation.Finish(
                result);
        }
        if (SUCCEEDED(result)) {
            result =
                config::AllocateRpcBuffer(
                    payload,
                    *snapshot_size,
                    *snapshot);
        }
        return operation.Finish(
            result);
    }

    STDMETHODIMP Save(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept override {
        if (!snapshot_size ||
            !snapshot ||
            !trace_context ||
            !trace_result) {
            return ReportBrokerFailure(
                "ConfigBroker::Save arguments",
                E_POINTER);
        }
        *snapshot_size = 0;
        *snapshot = nullptr;
        config::SaveRequest decoded;
        trace::OperationSpan operation(
            "ConfigBroker",
            "save",
            trace::Endpoint::Broker,
            decoded.expected_revision,
            *trace_context,
            *trace_result);
        if (!operation.Valid()) {
            return operation.Finish(
                E_INVALIDARG);
        }
        HRESULT result =
            ValidateCaller(
                operation,
                CallerAccess::Mutation);
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        std::vector<uint8_t> bytes;
        result = config::ReadRpcBuffer(
            request_size,
            request,
            bytes);
        if (SUCCEEDED(result)) {
            result = config::DecodeSaveRequest(
                bytes,
                decoded);
        }
        if (SUCCEEDED(result)) {
            operation.GetResult().revision =
                decoded.expected_revision;
        }
        std::vector<uint8_t> payload;
        if (SUCCEEDED(result)) {
            result = runtime_.Save(
                decoded,
                operation.GetContext(),
                payload,
                operation.GetResult());
        }
        if (SUCCEEDED(result)) {
            result =
                config::AllocateRpcBuffer(
                    payload,
                    *snapshot_size,
                    *snapshot);
        }
        return operation.Finish(
            result);
    }

    STDMETHODIMP Reset(
        ULONGLONG expected_revision,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept override {
        if (!snapshot_size ||
            !snapshot ||
            !trace_context ||
            !trace_result) {
            return ReportBrokerFailure(
                "ConfigBroker::Reset arguments",
                E_POINTER);
        }
        *snapshot_size = 0;
        *snapshot = nullptr;
        trace::OperationSpan operation(
            "ConfigBroker",
            "reset",
            trace::Endpoint::Broker,
            expected_revision,
            *trace_context,
            *trace_result);
        if (!operation.Valid()) {
            return operation.Finish(
                E_INVALIDARG);
        }
        HRESULT result =
            ValidateCaller(
                operation,
                CallerAccess::Mutation);
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        operation.GetResult().revision =
            expected_revision;
        std::vector<uint8_t> payload;
        result = runtime_.Reset(
            expected_revision,
            operation.GetContext(),
            payload,
            operation.GetResult());
        if (SUCCEEDED(result)) {
            result =
                config::AllocateRpcBuffer(
                    payload,
                    *snapshot_size,
                    *snapshot);
        }
        return operation.Finish(
            result);
    }

    STDMETHODIMP PublishSyncDirectory(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept override {
        if (!snapshot_size ||
            !snapshot ||
            !trace_context ||
            !trace_result) {
            return ReportBrokerFailure(
                "ConfigBroker::PublishSyncDirectory "
                "arguments",
                E_POINTER);
        }
        *snapshot_size = 0;
        *snapshot = nullptr;
        config::SyncDirectoryRequest
            decoded;
        trace::OperationSpan operation(
            "ConfigBroker",
            "publish-sync-directory",
            trace::Endpoint::Broker,
            decoded.expected_revision,
            *trace_context,
            *trace_result);
        if (!operation.Valid()) {
            return operation.Finish(
                E_INVALIDARG);
        }
        HRESULT result =
            ValidateCaller(
                operation,
                CallerAccess::Mutation);
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        std::vector<uint8_t> bytes;
        result = config::ReadRpcBuffer(
            request_size,
            request,
            bytes);
        if (SUCCEEDED(result)) {
            result =
                config::DecodeSyncDirectoryRequest(
                    bytes,
                    decoded);
        }
        if (SUCCEEDED(result)) {
            operation.GetResult().revision =
                decoded.expected_revision;
        }
        std::vector<uint8_t> payload;
        if (SUCCEEDED(result)) {
            result =
                runtime_.PublishSyncDirectory(
                    decoded,
                    operation.GetContext(),
                    payload,
                    operation.GetResult());
        }
        if (SUCCEEDED(result)) {
            result =
                config::AllocateRpcBuffer(
                    payload,
                    *snapshot_size,
                    *snapshot);
        }
        return operation.Finish(
            result);
    }

    STDMETHODIMP Apply(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* result_size,
        byte** result_buffer,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept override {
        if (!trace_context ||
            !result_size ||
            !result_buffer ||
            !trace_result) {
            return ReportBrokerFailure(
                "DataBroker::Apply arguments",
                E_POINTER);
        }
        *result_size = 0;
        *result_buffer = nullptr;
        trace::OperationSpan operation(
            "DataBroker",
            "apply",
            trace::Endpoint::Broker,
            0,
            *trace_context,
            *trace_result);
        if (!operation.Valid()) {
            return operation.Finish(
                E_INVALIDARG);
        }
        HRESULT result =
            ValidateCaller(
                operation,
                CallerAccess::Mutation);
        if (FAILED(result)) {
            return operation.Finish(
                result);
        }
        std::vector<uint8_t> bytes;
        result =
            config::ReadRpcBuffer(
                request_size,
                request,
                bytes,
                data::
                    kMaxBrokerDataRequestBytes);
        data::Request decoded;
        data::Result output;
        if (SUCCEEDED(result)) {
            result =
                data::DecodeRequest(
                    bytes,
                    decoded);
        }
        if (SUCCEEDED(result)) {
            result =
                runtime_.ApplyDataMutations(
                    decoded,
                    operation.GetContext(),
                    output,
                    operation.GetResult());
        }
        std::vector<uint8_t> encoded;
        if (SUCCEEDED(result)) {
            result =
                data::EncodeResult(
                    output,
                    encoded);
        }
        if (SUCCEEDED(result)) {
            result =
                config::AllocateRpcBuffer(
                    encoded,
                    *result_size,
                    *result_buffer);
        }
        return operation.Finish(
            result);
    }

    STDMETHODIMP Submit(ULONG request_size, const byte* request, ULONG* receipt_size,
       byte** receipt) noexcept override {
       if (!receipt_size || !receipt) {
           return ReportBrokerFailure(
               "WriteRelay::Submit result arguments",
               E_POINTER);
       }
       *receipt_size = 0;
       *receipt = nullptr;
       const HRESULT caller = runtime_.ValidateCaller(CallerAccess::SubmitWrite);
       if (!log::CheckHResult(caller, "Write relay: caller admission", log::Level::warn,
               log::LogContext{log::Keyword::Config})) return caller;
       if (!request) {
           std::ignore = log::CheckHResult(E_POINTER, "Write relay: missing request");
           return E_POINTER;
       }
       if (request_size > cfgproto::kMaxFrameBytes) {
           constexpr HRESULT result = HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
           std::ignore = log::CheckHResult(result, "Write relay: request size");
           return result;
       }

       ScopedCoTaskMem buffer(::CoTaskMemAlloc(cfgproto::kMaxReceiptBytes));
       if (!buffer) {
           std::ignore = log::CheckHResult(E_OUTOFMEMORY, "Write relay: receipt allocation");
           return E_OUTOFMEMORY;
       }
       const std::span response(static_cast<byte*>(buffer.Get()), cfgproto::kMaxReceiptBytes);
       size_t received = 0;
       const HRESULT result = runtime_.SubmitWrite(std::span(request, request_size),
           response, received);
       if (FAILED(result)) {
           std::ignore = log::CheckHResult(
               result,
               "WriteRelay::Submit",
               log::Level::warn,
               log::LogContext{
                   log::Keyword::Config});
           return result;
       }
       *receipt_size = gsl::narrow_cast<ULONG>(received);
       *receipt = static_cast<byte*>(buffer.Detach());
       return S_OK;
   }

private:
    HRESULT ValidateCaller(
        const trace::OperationSpan&
            operation,
        CallerAccess access)
        const noexcept {
        const HRESULT result =
            runtime_.ValidateCaller(
                access);
        if (FAILED(result)) {
            QIQI_LOG_CTX(
                log::Level::warn,
                (log::LogContext{
                    log::Keyword::Config,
                    log::Opcode::Info,
                    &operation
                         .GetResult()
                         .broker_activity_id,
                    &operation
                         .GetContext()
                         .caller_activity_id,
                    &operation
                         .GetContext()
                         .trace_id}),
                "ConfigBroker rejected caller "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    result));
        }
        return result;
    }

    Runtime& runtime_;
};

class BrokerFactory final
    : public ComObjectBase<
          BrokerFactory,
          IClassFactory> {
public:
    explicit BrokerFactory(
        Runtime& runtime) noexcept
        : runtime_(runtime) {
    }

    STDMETHODIMP CreateInstance(
        IUnknown* outer,
        REFIID iid,
        void** object) noexcept override {
        if (!object) {
            return ReportBrokerFailure(
                "BrokerFactory::CreateInstance arguments",
                E_POINTER);
        }
        *object = nullptr;
        if (outer) {
            return ReportBrokerFailure(
                "BrokerFactory::CreateInstance aggregation",
                CLASS_E_NOAGGREGATION);
        }
        QIQI_LOG_CAT_DEBUG(
            log::Keyword::Config,
            "ClassFactory::CreateInstance "
            "called");
        ComPtr<BrokerObject> instance;
        instance.Attach(new (
            std::nothrow) BrokerObject(
                runtime_));
        if (!instance) {
            return ReportBrokerFailure(
                "BrokerFactory::CreateInstance allocation",
                E_OUTOFMEMORY);
        }
        const HRESULT result =
            instance->QueryInterface(
            iid,
            object);
        QIQI_LOG_CAT_DEBUG(
            log::Keyword::Config,
            "ClassFactory::CreateInstance "
            "completed (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                result));
        return result;
    }

    STDMETHODIMP LockServer(
        BOOL lock) noexcept override {
        if (lock) {
            runtime_.LockServer();
        } else {
            runtime_.UnlockServer();
        }
        return S_OK;
    }

private:
    Runtime& runtime_;
};

} // namespace

ComPtr<IClassFactory> CreateConfigBrokerFactory(
    Runtime& runtime) noexcept {
    ComPtr<IClassFactory> output;
    std::ignore =
        CreateConfigBrokerFactory(
            runtime, output);
    return output;
}

HRESULT CreateConfigBrokerFactory(
    Runtime& runtime,
    ComPtr<IClassFactory>& output) noexcept {
    ResetComPtrNoThrow(output);
    ComPtr<BrokerFactory> factory;
    factory.Attach(new (
        std::nothrow) BrokerFactory(
            runtime));
    if (!factory) {
        return ReportBrokerFailure(
            "CreateConfigBrokerFactory allocation",
            E_OUTOFMEMORY);
    }
    const HRESULT result =
        factory.As(&output);
    if (FAILED(result)) {
        std::ignore = log::CheckHResult(
            result,
            "CreateConfigBrokerFactory::QueryInterface",
            log::Level::err,
            log::LogContext{
                log::Keyword::Config});
    }
    return result;
}

} // namespace qiqi::broker
