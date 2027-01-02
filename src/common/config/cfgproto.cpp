// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config/cfgproto.h"
#include "common/config/cfgschema.h"
#include "common/support/comobj.h"
#include "common/support/dictcodec.h"

#include <bit>
#include <optional>
#include <string_view>
#include <utility>

namespace qiqi::broker::cfgproto {
namespace {

constexpr uint32_t kRequestMagic = 0x57514951u; // "QIQW"
constexpr uint32_t kReceiptMagic = 0x52514951u; // "QIQR"
constexpr uint32_t kInstalledRequestMagic = 0x77514951u; // "QIQw"
constexpr uint32_t kInstalledReceiptMagic = 0x72514951u; // "QIQr"
constexpr size_t kTraceBytes = sizeof(trace::Context::trace_id) + sizeof(trace::Context::caller_activity_id) +
    sizeof(trace::Context::parent_activity_id) + sizeof(trace::Context::flags);
constexpr size_t kQuickSettingsPrefixBytes = sizeof(QuickSettingsChange::expected_revision) + sizeof(uint32_t);

uint32_t Magic(FrameKind kind, FrameDomain domain) noexcept {
    if (domain == FrameDomain::Installed) {
        return kind == FrameKind::Request ? kInstalledRequestMagic : kInstalledReceiptMagic;
    }
    return kind == FrameKind::Request ? kRequestMagic : kReceiptMagic;
}

std::optional<Operation> OperationOf(const Request& request) noexcept {
    if (std::holds_alternative<QuickSettingsChange>(request.value)) {
        return Operation::QuickSettings;
    }
    const auto* mutation = std::get_if<data::Request>(&request.value);
    if (!mutation || mutation->mutations.size() != 1) return std::nullopt;
    switch (mutation->mutations.front().kind) {
    case data::Kind::PhraseFrequency:
        return Operation::PhraseLearning;
    case data::Kind::UserDictionary:
        return Operation::UserDictionaryEdit;
    default:
        return std::nullopt;
    }
}

bool ReceiptMatchesOperation(Operation operation, const Receipt& receipt) noexcept {
    switch (operation) {
    case Operation::QuickSettings:
        return std::holds_alternative<QuickSettingReceipt>(receipt);
    case Operation::PhraseLearning:
        return std::holds_alternative<PhraseLearningReceipt>(receipt);
    case Operation::UserDictionaryEdit:
        return std::holds_alternative<std::monostate>(receipt);
    default:
        return false;
    }
}

void AppendHeader(FrameKind kind, FrameDomain domain, Operation operation, const GUID& id, size_t payload_size,
    std::vector<uint8_t>& bytes) {
    bytes.clear();
    bytes.reserve(kHeaderBytes + payload_size);
    codec::AppendLe32(bytes, Magic(kind, domain));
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

HRESULT ValidateMutation(Operation operation, const data::Request& request) noexcept {
    constexpr HRESULT unsupported = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    if (request.mutations.size() != 1 || request.expected_config_revision) return unsupported;
    const auto& mutation = request.mutations.front();
    if (operation == Operation::PhraseLearning) {
        return mutation.kind == data::Kind::PhraseFrequency && mutation.operation == data::Operation::Reorder
            ? S_OK : unsupported;
    }
    if (operation != Operation::UserDictionaryEdit || mutation.kind != data::Kind::UserDictionary) return unsupported;

    std::wstring_view word = mutation.word;
    const bool pinned = word.starts_with(L'^');
    const bool blocked = word.starts_with(L'!');
    if (mutation.operation == data::Operation::Add) {
        if (!pinned && !blocked) return unsupported;
    } else if (mutation.operation != data::Operation::Remove || blocked) {
        return unsupported;
    }
    if (pinned || blocked) word.remove_prefix(1);
    // The user dictionary text format splits a row into whitespace-delimited tokens.
    if (word.empty() || word.size() > data::kMaxBrokerDataWordChars ||
        word.starts_with(L'^') || word.starts_with(L'!') ||
        std::ranges::any_of(word, [](wchar_t ch) { return ch <= L' ' || ch == L'\x7f'; })) {
        return E_INVALIDARG;
    }
    const int converted = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, word.data(),
        gsl::narrow_cast<int>(word.size()), nullptr, 0, nullptr, nullptr);
    return converted > 0 ? S_OK : LastErrorToHResult();
}

} // namespace

HRESULT DecodeFrame(std::span<const uint8_t> bytes, FrameKind kind, Frame& frame, FrameDomain domain) noexcept {
    if (bytes.size() > kMaxFrameBytes) return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
    if (bytes.size() < kHeaderBytes) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    codec::BinarySpanReader reader(bytes);
    if (reader.ReadLe32() != Magic(kind, domain)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    const auto version = reader.ReadLe32();
    if (!reader.Valid()) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (version != kWireVersion) return HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION);
    const Operation operation{reader.ReadLe32()};
    const auto payload_size = reader.ReadLe32();
    const GUID id = reader.ReadGuid();
    if (!reader.Valid() || id == GUID_NULL || payload_size != bytes.size() - kHeaderBytes) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    frame = {operation, id, bytes.subspan(kHeaderBytes), domain};
    return S_OK;
}

HRESULT ValidateQuickBatch(const QuickSettingsChange& change) noexcept {
    if (change.expected_revision == 0 || change.fields.empty() || change.fields.size() > kMaxQuickFields) {
        return E_INVALIDARG;
    }
    QiQiConfig scratch;
    for (const auto& update : change.fields) {
        if (!std::ranges::contains(kSupportedQuickFields, update.field)) {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (std::ranges::count(change.fields, update.field, &QuickSettingUpdate::field) != 1) return E_INVALIDARG;
        if (!TryAssignQuickSetting(scratch, update)) return E_INVALIDARG;
    }
    return S_OK;
}

bool TryAssignQuickSetting(
    QiQiConfig& config,
    const QuickSettingUpdate& update) noexcept {
    switch (update.field) {
    case QuickField::PageSize:
        return kPageSizeConfigField.Assign(
            config, update.value);
    case QuickField::ShowStatusBar:
        if (update.value > 1) return false;
        config.show_status_bar = update.value != 0;
        return true;
    case QuickField::PrimaryDictionary:
        if (update.value != static_cast<uint32_t>(
                PrimaryDict::Jidian) &&
            update.value != static_cast<uint32_t>(
                PrimaryDict::Haifeng)) {
            return false;
        }
        config.primary_dict =
            static_cast<PrimaryDict>(update.value);
        return true;
    case QuickField::JidianExtra:
        if (update.value > 1) return false;
        config.enable_jidian_extra = update.value != 0;
        return true;
    case QuickField::UiLanguage:
        if (update.value != static_cast<uint32_t>(
                UiLanguage::ZhCn) &&
            update.value != static_cast<uint32_t>(
                UiLanguage::EnUs)) {
            return false;
        }
        config.ui_language =
            static_cast<UiLanguage>(update.value);
        return true;
    default:
        return false;
    }
}

HRESULT EncodeRequest(const Request& request, std::vector<uint8_t>& bytes) {
    if (request.id == GUID_NULL || !trace::IsValid(request.trace)) return E_INVALIDARG;
    const auto operation = OperationOf(request);
    if (!operation) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    std::vector<uint8_t> encoded;
    if (const auto* quick = std::get_if<QuickSettingsChange>(&request.value)) {
        const HRESULT validated = ValidateQuickBatch(*quick);
        if (FAILED(validated)) return validated;
        const size_t payload_size = kTraceBytes + kQuickSettingsPrefixBytes + quick->fields.size() * kQuickSettingUpdateBytes;
        AppendHeader(FrameKind::Request, request.domain, *operation, request.id, payload_size, encoded);
        AppendTrace(request.trace, encoded);
        codec::AppendLe64(encoded, quick->expected_revision);
        codec::AppendLe32(encoded, gsl::narrow_cast<uint32_t>(quick->fields.size()));
        for (const auto& update : quick->fields) {
            codec::AppendLe32(encoded, std::to_underlying(update.field));
            codec::AppendLe32(encoded, update.value);
        }
        bytes = std::move(encoded);
        return S_OK;
    }
    const auto* mutation = std::get_if<data::Request>(&request.value);
    if (!mutation) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    const HRESULT validated = ValidateMutation(*operation, *mutation);
    if (FAILED(validated)) return validated;
    std::vector<uint8_t> data_bytes;
    const HRESULT result = data::EncodeRequest(*mutation, data_bytes);
    if (FAILED(result)) return result;
    if (data_bytes.size() > kMaxFrameBytes - kHeaderBytes - kTraceBytes) {
        return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
    }
    AppendHeader(FrameKind::Request, request.domain, *operation, request.id, kTraceBytes + data_bytes.size(), encoded);
    AppendTrace(request.trace, encoded);
    encoded.insert(encoded.end(), data_bytes.begin(), data_bytes.end());
    bytes = std::move(encoded);
    return S_OK;
}

HRESULT DecodeRequest(const Frame& frame, Request& request) {
    if (frame.payload.size() < kTraceBytes) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    codec::BinarySpanReader trace_reader(frame.payload.first(kTraceBytes));
    Request decoded;
    decoded.id = frame.id;
    decoded.domain = frame.domain;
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
    case Operation::PhraseLearning:
    case Operation::UserDictionaryEdit: {
        data::Request mutation;
        const HRESULT result = data::DecodeRequest(payload, mutation);
        if (FAILED(result)) {
            std::ignore = log::CheckHResult(result, "Config protocol: data request decode");
            return result;
        }
        const HRESULT validated = ValidateMutation(frame.operation, mutation);
        if (FAILED(validated)) {
            std::ignore = log::CheckHResult(validated, "Config protocol: mutation validation");
            return validated;
        }
        decoded.value = std::move(mutation);
        break;
    }
    default:
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }
    request = std::move(decoded);
    return S_OK;
}

HRESULT EncodeReceipt(const Frame& request, HRESULT commit, const Receipt& receipt, std::vector<uint8_t>& bytes) {
    std::vector<uint8_t> encoded;
    const auto append_status = [&](size_t result_size) {
        AppendHeader(FrameKind::Receipt, request.domain, request.operation, request.id, sizeof(commit) + result_size,
            encoded);
        codec::AppendLe32(encoded, std::bit_cast<uint32_t>(commit));
    };
    const auto publish = [&]() -> HRESULT {
        bytes = std::move(encoded);
        return S_OK;
    };
    if (FAILED(commit)) {
        append_status(0);
        return publish();
    }
    if (commit != S_OK) return E_UNEXPECTED;
    if (!ReceiptMatchesOperation(request.operation, receipt)) return E_UNEXPECTED;
    switch (request.operation) {
    case Operation::QuickSettings: {
        const auto* saved = std::get_if<QuickSettingReceipt>(&receipt);
        if (!saved || saved->committed_revision == 0) return E_UNEXPECTED;
        append_status(kQuickReceiptBytes);
        codec::AppendLe64(encoded, saved->committed_revision);
        codec::AppendLe32(encoded, std::bit_cast<uint32_t>(saved->notification_result));
        return publish();
    }
    case Operation::PhraseLearning: {
        const auto* saved = std::get_if<PhraseLearningReceipt>(&receipt);
        if (!saved ||
            saved->baseline == GUID_NULL ||
            saved->sequence == 0) {
            return E_UNEXPECTED;
        }
        append_status(kPhraseReceiptBytes);
        codec::AppendGuid(encoded, saved->baseline);
        codec::AppendLe64(encoded, saved->sequence);
        return publish();
    }
    case Operation::UserDictionaryEdit:
        append_status(0);
        return publish();
    }
    return E_UNEXPECTED;
}

HRESULT DecodeReceipt(std::span<const uint8_t> bytes, const Request& request, HRESULT& commit, Receipt& receipt) noexcept {
    Frame frame;
    const HRESULT parsed = DecodeFrame(bytes, FrameKind::Receipt, frame, request.domain);
    if (FAILED(parsed)) return parsed;
    const auto operation = OperationOf(request);
    if (!operation || frame.id != request.id || frame.operation != *operation) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }

    codec::BinarySpanReader reader(frame.payload);
    const HRESULT status = std::bit_cast<HRESULT>(reader.ReadLe32());
    if (!reader.Valid()) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    Receipt decoded_receipt;
    if (FAILED(status)) {
        if (!Complete(reader)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        receipt = std::move(decoded_receipt);
        commit = status;
        return S_OK;
    }
    if (status != S_OK) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (const auto* quick = std::get_if<QuickSettingsChange>(&request.value)) {
        const QuickSettingReceipt saved{reader.ReadLe64(), std::bit_cast<HRESULT>(reader.ReadLe32())};
        if (!Complete(reader) || saved.committed_revision == 0 ||
            saved.committed_revision - 1 != quick->expected_revision) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        decoded_receipt = saved;
    } else if (frame.operation == Operation::PhraseLearning) {
        const PhraseLearningReceipt saved{reader.ReadGuid(), reader.ReadLe64()};
        if (!Complete(reader) || saved.baseline == GUID_NULL || saved.sequence == 0) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        decoded_receipt = saved;
    } else if (frame.operation == Operation::UserDictionaryEdit) {
        if (!Complete(reader)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    } else {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    if (!ReceiptMatchesOperation(frame.operation, decoded_receipt)) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    receipt = std::move(decoded_receipt);
    commit = status;
    return S_OK;
}

} // namespace qiqi::broker::cfgproto
