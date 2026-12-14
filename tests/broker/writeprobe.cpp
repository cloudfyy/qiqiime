// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/runtime.h"
#include "broker/cfgnotify.h"
#include "common/support.h"
#include "common/log/logger.h"
#include "common/support/dictcodec.h"
#include "common/support/wubicode.h"
#include "ime/engine/dictruntime.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cwchar>
#include <format>
#include <iostream>
#include <limits>
#include <utility>

namespace qiqi::test {
void CheckWriteRelayAdmission(const std::wstring& subkey, std::span<const byte> unsupported);
HRESULT SubmitWriteProbe(std::wstring_view subkey, HANDLE token, std::span<const byte> frame,
    ULONG& size, byte*& data);

namespace {

namespace wire = broker::cfgproto;
constexpr auto kDesktop = config::BrokerEndpoint::Desktop;
constexpr size_t kSingleQuickSettingsArgs = 2;
constexpr size_t kBatchQuickSettingsArgs = kSingleQuickSettingsArgs + 1;

wire::Request NewWrite(auto value) {
    wire::Request request;
    QIQI_TEST_CHECK(::CoCreateGuid(&request.id) == S_OK);
    request.trace = trace::CreateContext();
    request.value = std::move(value);
    return request;
}

data::Request LearnPhrase(std::wstring_view code, std::wstring_view phrase) {
    return {{data::Mutation{
        .kind = data::Kind::PhraseFrequency,
        .operation = data::Operation::Reorder,
        .packed_code = PackWubiCode(code),
        .word = std::wstring(phrase)}}};
}

void SetWord(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    std::vector<uint8_t> encoded;
    codec::AppendLe32(encoded, value);
    std::ranges::copy(encoded, std::span(bytes).subspan(offset, encoded.size()).begin());
}

void CheckRejectionReceipt(std::span<const uint8_t> bytes, const wire::Request& request,
    uint32_t opcode, HRESULT expected) {
    wire::Frame frame;
    QIQI_TEST_CHECK(wire::DecodeFrame(bytes, wire::FrameKind::Receipt, frame) == S_OK);
    QIQI_TEST_CHECK(frame.id == request.id && std::to_underlying(frame.operation) == opcode);
    codec::BinarySpanReader reader(frame.payload);
    QIQI_TEST_CHECK(std::bit_cast<HRESULT>(reader.ReadLe32()) == expected && reader.Valid() && reader.Empty());
}

void CheckFrames(const std::wstring& subkey, const config::Snapshot& before) {
    const auto phrase_path = broker::WritePullTestPhrasePath(subkey);
    QIQI_TEST_CHECK(!phrase_path.empty() && !std::filesystem::exists(phrase_path));
    broker::Runtime writer(subkey, kDesktop, phrase_path);
    constexpr uint32_t kTestPageSize = 7;
    const wire::QuickSettingsChange change{before.revision, {
        {wire::QuickField::PageSize, kTestPageSize},
        {wire::QuickField::ShowStatusBar, !before.value.show_status_bar},
    }};
    const auto request = NewWrite(change);
    std::vector<uint8_t> valid, response;
    QIQI_TEST_CHECK(wire::EncodeRequest(request, valid) == S_OK);

    constexpr uint32_t kUnassignedOpcode = (std::numeric_limits<uint32_t>::max)();
    auto malformed = valid;
    SetWord(malformed, wire::kOperationOffset, kUnassignedOpcode);
    CheckWriteRelayAdmission(subkey, malformed);
    QIQI_TEST_CHECK(broker::ProcessWritePullFrame(malformed, writer, response) == S_OK);
    CheckRejectionReceipt(response, request, kUnassignedOpcode, HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));

    malformed = valid;
    SetWord(malformed, wire::kVersionOffset, wire::kWireVersion - 1);
    QIQI_TEST_CHECK(broker::ProcessWritePullFrame(malformed, writer, response) ==
        HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION) && response.empty());

    malformed = valid;
    malformed.pop_back();
    QIQI_TEST_CHECK(broker::ProcessWritePullFrame(malformed, writer, response) ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && response.empty());
    malformed = valid;
    malformed.push_back(0);
    QIQI_TEST_CHECK(broker::ProcessWritePullFrame(malformed, writer, response) ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && response.empty());
    malformed.resize(wire::kMaxFrameBytes + 1);
    QIQI_TEST_CHECK(broker::ProcessWritePullFrame(malformed, writer, response) ==
        HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && response.empty());

    const size_t fields_offset = valid.size() - change.fields.size() * wire::kQuickSettingUpdateBytes;
    const size_t count_offset = fields_offset - sizeof(uint32_t);
    const size_t second_field_offset = fields_offset + wire::kQuickSettingUpdateBytes;
    const auto expect_batch_rejection = [&](size_t offset, uint32_t value, HRESULT expected) {
        auto invalid = valid;
        SetWord(invalid, offset, value);
        QIQI_TEST_CHECK(broker::ProcessWritePullFrame(invalid, writer, response) == S_OK);
        CheckRejectionReceipt(response, request, std::to_underlying(wire::Operation::QuickSettings), expected);
    };
    expect_batch_rejection(count_offset, 0, HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    expect_batch_rejection(count_offset, gsl::narrow_cast<uint32_t>(wire::kMaxQuickFields + 1),
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    expect_batch_rejection(second_field_offset, std::to_underlying(wire::QuickField::PageSize), E_INVALIDARG);
    constexpr uint32_t kUnassignedField = (std::numeric_limits<uint32_t>::max)();
    expect_batch_rejection(second_field_offset, kUnassignedField, HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));

    const auto learning = NewWrite(LearnPhrase(L"abcd", L"wiretest"));
    QIQI_TEST_CHECK(wire::EncodeRequest(learning, malformed) == S_OK);
    const auto& learning_body = std::get<data::Request>(learning.value);
    std::vector<uint8_t> data_bytes;
    QIQI_TEST_CHECK(data::EncodeRequest(learning_body, data_bytes) == S_OK);
    malformed.resize(malformed.size() - data_bytes.size());
    data::Request restore{{data::Mutation{
        .kind = data::Kind::PhraseFrequency,
        .operation = data::Operation::Restore,
        .entries = {{PackWubiCode(L"abcd"), {L"wiretest"}}}}}};
    QIQI_TEST_CHECK(data::EncodeRequest(restore, data_bytes) == S_OK);
    malformed.insert(malformed.end(), data_bytes.begin(), data_bytes.end());
    SetWord(malformed, wire::kPayloadLengthOffset, gsl::narrow_cast<uint32_t>(malformed.size() - wire::kHeaderBytes));
    QIQI_TEST_CHECK(broker::ProcessWritePullFrame(malformed, writer, response) == S_OK);
    CheckRejectionReceipt(response, learning, std::to_underlying(wire::Operation::PhraseLearning),
        HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));

    wire::Frame header;
    QIQI_TEST_CHECK(wire::DecodeFrame(valid, wire::FrameKind::Request, header) == S_OK);
    wire::Receipt receipt;
    HRESULT commit = E_PENDING;
    QIQI_TEST_CHECK(wire::EncodeReceipt(header, S_OK, wire::QuickSettingReceipt{before.revision + 1}, response) == S_OK);
    auto wrong_request = NewWrite(change);
    QIQI_TEST_CHECK(wire::DecodeReceipt(response, wrong_request, commit, receipt) ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    wrong_request = learning;
    wrong_request.id = request.id;
    QIQI_TEST_CHECK(wire::DecodeReceipt(response, wrong_request, commit, receipt) ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA));

    broker::ConfigStore store(subkey);
    config::Snapshot after;
    QIQI_TEST_CHECK(store.Read(after) == S_OK && after.revision == before.revision &&
        after.value.page_size == before.value.page_size && after.value.show_status_bar == before.value.show_status_bar &&
        !std::filesystem::exists(phrase_path));
    std::cout << "[PASS] Invalid frames and unsupported operations did not mutate either store.\n";
}

std::wstring FormatPhraseVersion(REFGUID baseline, uint64_t sequence) {
    constexpr size_t kGuidTextCapacity = 39;
    std::array<wchar_t, kGuidTextCapacity> text{};
    QIQI_TEST_CHECK(::StringFromGUID2(baseline, text.data(), gsl::narrow_cast<int>(text.size())) != 0);
    return std::format(L"baseline={} sequence={}", text.data(), sequence);
}

struct RelayTrace {
    const trace::Context& request;
    GUID activity = GUID_NULL;
    HRESULT result = E_PENDING;
    unsigned starts = 0;
    unsigned stops = 0;
};

thread_local RelayTrace* relay_trace = nullptr;

void ObserveRelayTrace(log::Level, std::string_view message, const log::LogContext& context) noexcept {
    if (!relay_trace || !context.trace_id || *context.trace_id != relay_trace->request.trace_id ||
        !context.activity_id || !message.starts_with("ConfigBroker operation=relay-write ")) return;

    if (context.opcode == log::Opcode::Start && context.related_activity_id &&
        *context.related_activity_id == relay_trace->request.caller_activity_id) {
        relay_trace->activity = *context.activity_id;
        ++relay_trace->starts;
    } else if (context.opcode == log::Opcode::Stop && *context.activity_id == relay_trace->activity) {
        constexpr std::string_view marker = "hr=0x";
        const size_t start = message.find(marker);
        if (start == std::string_view::npos) return;
        const auto digits = message.substr(start + marker.size());
        uint32_t code = 0;
        constexpr int kHexadecimal = 16;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), code, kHexadecimal);
        if (parsed.ec != std::errc{}) return;
        relay_trace->result = std::bit_cast<HRESULT>(code);
        ++relay_trace->stops;
    }
}

struct WriteOutcome {
    HRESULT submit = E_PENDING;
    HRESULT result = E_PENDING;
};

WriteOutcome RelayTestRequest(std::wstring_view subkey, HANDLE token,
    const wire::Request& request, wire::Receipt& receipt) {
    std::vector<uint8_t> frame;
    QIQI_TEST_CHECK(wire::EncodeRequest(request, frame) == S_OK);
    RelayTrace trace{request.trace};
    relay_trace = &trace;
    log::SetExternalLogWriter(&ObserveRelayTrace);
    const auto restore = gsl::finally([]() noexcept {
        log::SetExternalLogWriter(nullptr);
        relay_trace = nullptr;
    });
    ULONG received = 0;
    byte* raw = nullptr;
    const HRESULT submit = SubmitWriteProbe(subkey, token, frame, received, raw);
    const ScopedCoTaskMem free_receipt(raw);
    HRESULT outcome = submit;
    if (submit == S_OK) {
        QIQI_TEST_CHECK(raw && received >= wire::kHeaderBytes && received <= wire::kMaxReceiptBytes);
        QIQI_TEST_CHECK(wire::DecodeReceipt(std::span(raw, received), request, outcome, receipt) == S_OK);
    } else {
        QIQI_TEST_CHECK(FAILED(submit) && received == 0 && raw == nullptr);
    }
    QIQI_TEST_CHECK(trace.activity != GUID_NULL && trace.starts == 1 && trace.stops == 1 &&
        trace.result == outcome);
    return {submit, outcome};
}

uint64_t ReadUnsignedArgument(const wchar_t* value) {
    constexpr int kDecimalRadix = 10;
    wchar_t* end = nullptr;
    const uint64_t parsed = std::wcstoull(value, &end, kDecimalRadix);
    QIQI_TEST_CHECK(end != value && *end == L'\0');
    return parsed;
}

uint32_t ReadSettingArgument(const wchar_t* value) {
    const auto parsed = ReadUnsignedArgument(value);
    QIQI_TEST_CHECK(parsed <= (std::numeric_limits<uint32_t>::max)());
    return gsl::narrow_cast<uint32_t>(parsed);
}

int RelayQuickSettings(std::wstring_view subkey, HANDLE token, std::span<wchar_t* const> values) {
    QIQI_TEST_CHECK(values.size() == kSingleQuickSettingsArgs || values.size() == kBatchQuickSettingsArgs);
    const auto required = values.first<kSingleQuickSettingsArgs>();
    wire::QuickSettingsChange change{ReadUnsignedArgument(required.front()), {
        {wire::QuickField::PageSize, ReadSettingArgument(required.back())},
    }};
    if (values.size() == kBatchQuickSettingsArgs) {
        change.fields.push_back({wire::QuickField::ShowStatusBar, ReadSettingArgument(values.back())});
    }
    const auto request = NewWrite(std::move(change));
    wire::Receipt receipt;
    const auto result = RelayTestRequest(subkey, token, request, receipt);
    wire::QuickSettingReceipt saved;
    if (result.result == S_OK) saved = std::get<wire::QuickSettingReceipt>(receipt);
    std::cout << std::format("submit=0x{:08X} hr=0x{:08X} revision={} notification=0x{:08X}\n",
        gsl::narrow_cast<unsigned long>(result.submit), gsl::narrow_cast<unsigned long>(result.result), saved.committed_revision,
        gsl::narrow_cast<unsigned long>(saved.notification_result));
    return result.result == S_OK ? 0 : 1;
}

int RelayPhrase(std::wstring_view subkey, HANDLE token, std::wstring_view code, std::wstring_view word) {
    const auto request = NewWrite(LearnPhrase(code, word));
    wire::Receipt receipt;
    const auto result = RelayTestRequest(subkey, token, request, receipt);
    if (result.result != S_OK) {
        std::cerr << std::format("Phrase relay failed (submit=0x{:08X}, hr=0x{:08X})\n",
            gsl::narrow_cast<unsigned long>(result.submit), gsl::narrow_cast<unsigned long>(result.result));
        return 1;
    }
    const auto& saved = std::get<wire::PhraseLearningReceipt>(receipt);
    std::wcout << FormatPhraseVersion(saved.baseline, saved.sequence) << L'\n';
    return 0;
}

int ReadPhrase(std::wstring_view subkey, std::wstring_view code, std::wstring_view word) {
    DictionaryRuntime reader;
    QIQI_TEST_CHECK(reader.LoadPhraseFrequencies(broker::WritePullTestPhrasePath(subkey)));
    const auto& words = reader.PromotedPhrases().at(PackWubiCode(code));
    QIQI_TEST_CHECK(!words.empty() && words.front() == word);
    const auto version = reader.PhraseFreqSyncVersion();
    std::wcout << FormatPhraseVersion(version.baseline, version.sequence) << L'\n';
    return 0;
}

} // namespace

int RunWriteProbe(std::span<wchar_t* const> args) {
    constexpr size_t kCommandAndStoreArgs = 2;
    constexpr size_t kPhraseArgs = 2;
    QIQI_TEST_CHECK(args.size() >= kCommandAndStoreArgs);
    const auto header = args.first<kCommandAndStoreArgs>();
    const std::wstring_view verb(header.front());
    const std::wstring subkey(header.back());
    QIQI_TEST_CHECK(config::IsBrokerWritePullTestStore(subkey));
    const auto values = args.subspan(kCommandAndStoreArgs);
    if (values.empty()) {
        const bool seed = verb == L"--seed-quick-settings";
        QIQI_TEST_CHECK(seed || verb == L"--read-quick-settings" || verb == L"--check-write-frames");
        broker::ConfigStore store(subkey);
        config::Snapshot snapshot;
        const HRESULT result = seed ? store.Initialize(snapshot) : store.Read(snapshot);
        QIQI_TEST_CHECK(result == S_OK);
        if (verb == L"--check-write-frames") {
            CheckFrames(subkey, snapshot);
        } else {
            if (seed) {
                auto seeded = snapshot.value;
                seeded.phrase_char_selection = true;
                QIQI_TEST_CHECK(store.Save(snapshot.revision, seeded, snapshot) == S_OK);
            }
            std::cout << std::format("revision={} page_size={} status_bar={} phrase_selection={}\n",
                snapshot.revision, snapshot.value.page_size, gsl::narrow_cast<uint32_t>(snapshot.value.show_status_bar),
                gsl::narrow_cast<uint32_t>(snapshot.value.phrase_char_selection));
        }
        return 0;
    }
    if (verb == L"--relay-quick-settings" || verb == L"--relay-phrase") {
        const auto inherited = ReadUnsignedArgument(values.back());
        QIQI_TEST_CHECK(inherited != 0 && inherited <= (std::numeric_limits<uintptr_t>::max)());
        const ScopedKernelHandle token(reinterpret_cast<HANDLE>(gsl::narrow_cast<uintptr_t>(inherited)));
        const auto payload = values.first(values.size() - 1);
        if (verb == L"--relay-quick-settings") return RelayQuickSettings(subkey, token.Get(), payload);
        QIQI_TEST_CHECK(payload.size() == kPhraseArgs);
        return RelayPhrase(subkey, token.Get(), payload.front(), payload.back());
    }
    QIQI_TEST_CHECK(values.size() == kPhraseArgs);
    QIQI_TEST_CHECK(verb == L"--read-learned-phrase");
    return ReadPhrase(subkey, values.front(), values.back());
}

} // namespace qiqi::test
