// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/cfgproto.h"
#include "common/support/dictcodec.h"

#include <bit>
#include <utility>

namespace qiqi::broker::cfgproto {
namespace {

constexpr uint32_t kRequestMagic = 0x57514951u; // "QIQW"
constexpr uint32_t kReceiptMagic = 0x52514951u; // "QIQR"
constexpr size_t kTraceBytes = sizeof(trace::Context::trace_id) + sizeof(trace::Context::caller_activity_id) +
    sizeof(trace::Context::parent_activity_id) + sizeof(trace::Context::flags);
constexpr size_t kQuickSettingsPrefixBytes = sizeof(QuickSettingsChange::expected_revision) + sizeof(uint32_t);

uint32_t Magic(FrameKind kind) noexcept {
    return kind == FrameKind::Request ? kRequestMagic : kReceiptMagic;
}

Operation OperationOf(const Request& request) noexcept {
    return std::holds_alternative<QuickSettingsChange>(request.value)
        ? Operation::QuickSettings : Operation::PhraseLearning;
}

void AppendHeader(FrameKind kind, Operation operation, const GUID& id, size_t payload_size,
    std::vector<uint8_t>& bytes) {
    bytes.clear();
    bytes.reserve(kHeaderBytes + payload_size);
    codec::AppendLe32(bytes, Magic(kind));
    codec::AppendLe32(bytes, kWireVersion);
    codec::AppendLe32(bytes, std::to_underlying(operation));
    codec::AppendLe32(bytes, gsl::narrow_cast<uint32_t>(payload_size));
    codec::AppendGuid(bytes, id);
}

void AppendTrace(const trace::Context& context, std::vector<uint8_t>& bytes) {
    codec::AppendGuid(bytes, context.trace_id);
    codec::AppendGuid(bytes, context.caller_activity_id);
    codec::AppendGuid(bytes, context.parent_activity_id);
    codec::AppendLe32(bytes, context.flags);
}

bool Complete(const codec::BinarySpanReader& reader) noexcept {
    return reader.Valid() && reader.Empty();
}

bool AllowsPhraseLearning(const data::Request& request) noexcept {
    return request.mutations.size() == 1 &&
        request.mutations.front().kind == data::Kind::PhraseFrequency &&
        request.mutations.front().operation == data::Operation::Reorder;
}

} // namespace

HRESULT DecodeFrame(std::span<const uint8_t> bytes, FrameKind kind, Frame& frame) noexcept {
    if (bytes.size() > kMaxFrameBytes) return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
    if (bytes.size() < kHeaderBytes) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    codec::BinarySpanReader reader(bytes);
    if (reader.ReadLe32() != Magic(kind)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    const auto version = reader.ReadLe32();
    if (!reader.Valid()) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (version != kWireVersion) return HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION);
    const Operation operation{reader.ReadLe32()};
    const auto payload_size = reader.ReadLe32();
    const GUID id = reader.ReadGuid();
    if (!reader.Valid() || id == GUID_NULL || payload_size != bytes.size() - kHeaderBytes) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    frame = {operation, id, bytes.subspan(kHeaderBytes)};
    return S_OK;
}

HRESULT ValidateQuickBatch(const QuickSettingsChange& change) noexcept {
    if (change.expected_revision == 0 || change.fields.empty() || change.fields.size() > kMaxQuickFields) {
        return E_INVALIDARG;
    }
    for (const auto& update : change.fields) {
        if (!std::ranges::contains(kSupportedQuickFields, update.field)) {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (std::ranges::count(change.fields, update.field, &QuickSettingUpdate::field) != 1) return E_INVALIDARG;
    }
    return S_OK;
}

HRESULT EncodeRequest(const Request& request, std::vector<uint8_t>& bytes) {
    if (request.id == GUID_NULL || !trace::IsValid(request.trace)) return E_INVALIDARG;
    const auto operation = OperationOf(request);
    if (const auto* quick = std::get_if<QuickSettingsChange>(&request.value)) {
        const HRESULT validated = ValidateQuickBatch(*quick);
        if (FAILED(validated)) return validated;
        const size_t payload_size = kTraceBytes + kQuickSettingsPrefixBytes + quick->fields.size() * kQuickSettingUpdateBytes;
        AppendHeader(FrameKind::Request, operation, request.id, payload_size, bytes);
        AppendTrace(request.trace, bytes);
        codec::AppendLe64(bytes, quick->expected_revision);
        codec::AppendLe32(bytes, gsl::narrow_cast<uint32_t>(quick->fields.size()));
        for (const auto& update : quick->fields) {
            codec::AppendLe32(bytes, std::to_underlying(update.field));
            codec::AppendLe32(bytes, update.value);
        }
        return S_OK;
    }
    const auto* learning = std::get_if<data::Request>(&request.value);
    if (!learning || !AllowsPhraseLearning(*learning)) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    std::vector<uint8_t> encoded;
    const HRESULT result = data::EncodeRequest(*learning, encoded);
    if (FAILED(result)) return result;
    if (encoded.size() > kMaxFrameBytes - kHeaderBytes - kTraceBytes) {
        return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
    }
    AppendHeader(FrameKind::Request, operation, request.id, kTraceBytes + encoded.size(), bytes);
    AppendTrace(request.trace, bytes);
    bytes.insert(bytes.end(), encoded.begin(), encoded.end());
    return S_OK;
}

HRESULT DecodeRequest(const Frame& frame, Request& request) {
    if (frame.payload.size() < kTraceBytes) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    codec::BinarySpanReader trace_reader(frame.payload.first(kTraceBytes));
    Request decoded;
    decoded.id = frame.id;
    decoded.trace.trace_id = trace_reader.ReadGuid();
    decoded.trace.caller_activity_id = trace_reader.ReadGuid();
    decoded.trace.parent_activity_id = trace_reader.ReadGuid();
    decoded.trace.flags = trace_reader.ReadLe32();
    if (!Complete(trace_reader) || !trace::IsValid(decoded.trace)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    const auto payload = frame.payload.subspan(kTraceBytes);
    switch (frame.operation) {
    case Operation::QuickSettings: {
        codec::BinarySpanReader reader(payload);
        QuickSettingsChange change;
        change.expected_revision = reader.ReadLe64();
        const auto count = reader.ReadLe32();
        if (!reader.Valid() || count == 0 || count > kMaxQuickFields ||
            payload.size() != kQuickSettingsPrefixBytes + count * kQuickSettingUpdateBytes) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        change.fields.reserve(count);
        for (uint32_t index = 0; index < count; ++index) {
            change.fields.push_back({QuickField{reader.ReadLe32()}, reader.ReadLe32()});
        }
        if (!Complete(reader)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        const HRESULT validated = ValidateQuickBatch(change);
        if (FAILED(validated)) return validated;
        decoded.value = std::move(change);
        break;
    }
    case Operation::PhraseLearning: {
        data::Request learning;
        const HRESULT result = data::DecodeRequest(payload, learning);
        if (FAILED(result)) return result;
        if (!AllowsPhraseLearning(learning)) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        decoded.value = std::move(learning);
        break;
    }
    default:
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }
    request = std::move(decoded);
    return S_OK;
}

HRESULT EncodeReceipt(const Frame& request, HRESULT commit, const Receipt& receipt, std::vector<uint8_t>& bytes) {
    if (FAILED(commit)) {
        AppendHeader(FrameKind::Receipt, request.operation, request.id, sizeof(commit), bytes);
        codec::AppendLe32(bytes, std::bit_cast<uint32_t>(commit));
        return S_OK;
    }
    if (commit != S_OK) return E_UNEXPECTED;
    switch (request.operation) {
    case Operation::QuickSettings: {
        const auto* saved = std::get_if<QuickSettingReceipt>(&receipt);
        if (!saved || saved->committed_revision == 0) return E_UNEXPECTED;
        AppendHeader(FrameKind::Receipt, request.operation, request.id, sizeof(commit) + kQuickReceiptBytes, bytes);
        codec::AppendLe32(bytes, std::bit_cast<uint32_t>(commit));
        codec::AppendLe64(bytes, saved->committed_revision);
        codec::AppendLe32(bytes, std::bit_cast<uint32_t>(saved->notification_result));
        return S_OK;
    }
    case Operation::PhraseLearning: {
        const auto* saved = std::get_if<PhraseLearningReceipt>(&receipt);
        if (!saved || saved->baseline == GUID_NULL || saved->sequence == 0) return E_UNEXPECTED;
        AppendHeader(FrameKind::Receipt, request.operation, request.id, sizeof(commit) + kPhraseReceiptBytes, bytes);
        codec::AppendLe32(bytes, std::bit_cast<uint32_t>(commit));
        codec::AppendGuid(bytes, saved->baseline);
        codec::AppendLe64(bytes, saved->sequence);
        return S_OK;
    }
    }
    return E_UNEXPECTED;
}

HRESULT DecodeReceipt(std::span<const uint8_t> bytes, const Request& request, HRESULT& commit, Receipt& receipt) noexcept {
    Frame frame;
    const HRESULT parsed = DecodeFrame(bytes, FrameKind::Receipt, frame);
    if (FAILED(parsed)) return parsed;
    if (frame.id != request.id || frame.operation != OperationOf(request)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    codec::BinarySpanReader reader(frame.payload);
    const HRESULT status = std::bit_cast<HRESULT>(reader.ReadLe32());
    if (FAILED(status)) {
        if (!Complete(reader)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        receipt = {};
        commit = status;
        return S_OK;
    }
    if (status != S_OK) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (const auto* quick = std::get_if<QuickSettingsChange>(&request.value)) {
        const QuickSettingReceipt saved{reader.ReadLe64(), std::bit_cast<HRESULT>(reader.ReadLe32())};
        if (!Complete(reader) || saved.committed_revision <= quick->expected_revision) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        receipt = saved;
    } else {
        const PhraseLearningReceipt saved{reader.ReadGuid(), reader.ReadLe64()};
        if (!Complete(reader) || saved.baseline == GUID_NULL || saved.sequence == 0) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        receipt = saved;
    }
    commit = status;
    return S_OK;
}

} // namespace qiqi::broker::cfgproto
