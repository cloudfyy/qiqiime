// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/runtime.h"
#include "broker/cfgnotify.h"
#include "common/support.h"
#include "common/log/logger.h"
#include "common/platform/fileutil.h"
#include "common/support/clioutput.h"
#include "common/support/dictcodec.h"
#include "common/support/wubicode.h"
#include "hosts/uwp/activation/writefiles.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/dictruntime.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cwchar>
#include <format>
#include <iostream>
#include <limits>
#include <memory>
#include <utility>

namespace qiqi::test {
void CheckWriteRelayAdmission(const std::wstring& subkey, std::span<const byte> isolated, std::span<const byte> installed);
HRESULT SubmitWriteProbe(std::wstring_view subkey, HANDLE token, std::span<const byte> frame,
    ULONG& size, byte*& data);

namespace {

namespace wire = broker::cfgproto;
namespace activation = host::activation;
constexpr auto kDesktop = config::BrokerEndpoint::Desktop;
constexpr size_t kSingleQuickSettingsArgs = 2;
constexpr size_t kBatchQuickSettingsArgs = kSingleQuickSettingsArgs + 1;
constexpr std::wstring_view kUwpProbeCode = L"wqtw";
constexpr std::wstring_view kUwpProbeWord = L"uwpwiretest";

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

data::Request EditDictionary(data::Operation operation, std::wstring word) {
    return {.mutations = {data::Mutation{
        .kind = data::Kind::UserDictionary,
        .operation = operation,
        .packed_code = PackWubiCode(kUwpProbeCode),
        .word = std::move(word)}},
        .user_dictionary_selection = std::wstring{}};
}

data::Request StageDictionaryEdit(std::wstring_view action) {
    if (action == L"pin") return EditDictionary(data::Operation::Add, L"^" + std::wstring(kUwpProbeWord));
    if (action == L"unpin") return EditDictionary(data::Operation::Remove, L"^" + std::wstring(kUwpProbeWord));
    if (action == L"block") return EditDictionary(data::Operation::Add, L"!" + std::wstring(kUwpProbeWord));
    QIQI_TEST_CHECK(action == L"delete");
    return EditDictionary(data::Operation::Remove, std::wstring(kUwpProbeWord));
}

void SetWord(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    std::vector<uint8_t> encoded;
    codec::AppendLe32(encoded, value);
    std::ranges::copy(encoded, std::span(bytes).subspan(offset, encoded.size()).begin());
}

bool TryReadLoggedHResult(
    std::string_view message,
    HRESULT& result) noexcept {
    constexpr std::string_view marker = "hr=0x";
    const size_t start = message.find(marker);
    if (start == std::string_view::npos) {
        return false;
    }
    const auto digits =
        message.substr(start + marker.size());
    const std::span hex(
        digits.data(), digits.size());
    uint32_t code = 0;
    constexpr int kHexadecimal = 16;
    const auto parsed =
        std::from_chars(
            hex.data(),
            std::to_address(hex.end()),
            code,
            kHexadecimal);
    if (parsed.ec != std::errc{}) {
        return false;
    }
    result = std::bit_cast<HRESULT>(code);
    return true;
}

struct QuickSettingFailureTrace {
    GUID trace_id = GUID_NULL;
    HRESULT result = E_PENDING;
    unsigned starts = 0;
    unsigned stops = 0;
    bool error_stop = false;
};

thread_local QuickSettingFailureTrace*
    quick_setting_failure_trace = nullptr;

void ObserveQuickSettingFailure(
    log::Level level,
    std::string_view message,
    const log::LogContext& context) noexcept {
    if (!quick_setting_failure_trace ||
        !context.trace_id ||
        *context.trace_id !=
            quick_setting_failure_trace
                ->trace_id ||
        !message.starts_with(
            "ConfigBroker "
            "operation=apply-quick-settings ")) {
        return;
    }
    if (context.opcode ==
        log::Opcode::Start) {
        ++quick_setting_failure_trace->starts;
    } else if (
        context.opcode ==
        log::Opcode::Stop) {
        quick_setting_failure_trace
            ->error_stop =
            level ==
            log::Level::err;
        if (TryReadLoggedHResult(
                message,
                quick_setting_failure_trace
                    ->result)) {
            ++quick_setting_failure_trace
                ->stops;
        }
    }
}

void CheckRejectionReceipt(std::span<const uint8_t> bytes, const wire::Request& request,
    uint32_t opcode, HRESULT expected) {
    wire::Frame frame;
    QIQI_TEST_CHECK(wire::DecodeFrame(bytes, wire::FrameKind::Receipt, frame) == S_OK);
    QIQI_TEST_CHECK(frame.id == request.id && std::to_underlying(frame.operation) == opcode);
    codec::BinarySpanReader reader(frame.payload);
    QIQI_TEST_CHECK(std::bit_cast<HRESULT>(reader.ReadLe32()) == expected && reader.Valid() && reader.Empty());
}

void CheckReceiptTypeMatrix(const wire::Request& request, const wire::Receipt& expected,
    std::span<const wire::Receipt> unexpected) {
    std::vector<uint8_t> input;
    QIQI_TEST_CHECK(wire::EncodeRequest(request, input) == S_OK);
    wire::Frame header;
    QIQI_TEST_CHECK(wire::DecodeFrame(input, wire::FrameKind::Request, header) == S_OK);
    std::vector<uint8_t> response{0xA5, 0x5A, 0xC3};
    for (const auto& receipt : unexpected) {
        const auto previous = response;
        QIQI_TEST_CHECK(wire::EncodeReceipt(
            header, S_OK, receipt, response) == E_UNEXPECTED);
        QIQI_TEST_CHECK(response == previous);
    }
    QIQI_TEST_CHECK(wire::EncodeReceipt(
        header, S_OK, expected, response) == S_OK);
    HRESULT commit = E_PENDING;
    wire::Receipt actual;
    QIQI_TEST_CHECK(wire::DecodeReceipt(
        response, request, commit, actual) == S_OK);
    QIQI_TEST_CHECK(
        commit == S_OK &&
        actual.index() == expected.index());
}

void CheckFrames(const std::wstring& subkey, const config::Snapshot& before) {
    const auto phrase_path = broker::WritePullTestPhrasePath(subkey);
    QIQI_TEST_CHECK(!phrase_path.empty() && !std::filesystem::exists(phrase_path));
    broker::Runtime writer(subkey, kDesktop);
    constexpr uint32_t kTestPageSize = 7;
    const wire::QuickSettingsChange change{before.revision, {
        {wire::QuickField::PageSize, kTestPageSize},
        {wire::QuickField::ShowStatusBar, !before.value.show_status_bar},
    }};
    const auto request = NewWrite(change);
    std::vector<uint8_t> valid, response;
    QIQI_TEST_CHECK(wire::EncodeRequest(request, valid) == S_OK);

    auto stale_change = change;
    stale_change.expected_revision =
        before.revision + 1;
    const auto stale_request =
        NewWrite(std::move(stale_change));
    std::vector<uint8_t> stale_frame;
    QIQI_TEST_CHECK(
        wire::EncodeRequest(
            stale_request,
            stale_frame) == S_OK);
    QuickSettingFailureTrace failure_trace{
        .trace_id =
            stale_request.trace.trace_id,
    };
    quick_setting_failure_trace =
        &failure_trace;
    log::SetExternalLogWriter(
        &ObserveQuickSettingFailure);
    {
        const auto restore =
            gsl::finally(
                []() noexcept {
                    log::SetExternalLogWriter(
                        nullptr);
                    quick_setting_failure_trace =
                        nullptr;
                });
        QIQI_TEST_CHECK(
            broker::ProcessWritePullFrame(
                stale_frame,
                writer,
                response) == S_OK);
    }
    HRESULT stale_commit = E_PENDING;
    wire::Receipt stale_receipt;
    QIQI_TEST_CHECK(
        wire::DecodeReceipt(
            response,
            stale_request,
            stale_commit,
            stale_receipt) == S_OK);
    constexpr HRESULT revision_mismatch =
        HRESULT_FROM_WIN32(
            ERROR_REVISION_MISMATCH);
    QIQI_TEST_CHECK(
        stale_commit == revision_mismatch &&
        std::holds_alternative<
            std::monostate>(
                stale_receipt) &&
        failure_trace.starts == 1 &&
        failure_trace.stops == 1 &&
        failure_trace.error_stop &&
        failure_trace.result ==
            revision_mismatch);

    constexpr uint32_t kUnassignedOpcode = (std::numeric_limits<uint32_t>::max)();
    auto installed_request = request;
    installed_request.domain = wire::FrameDomain::Installed;
    std::vector<uint8_t> installed;
    QIQI_TEST_CHECK(wire::EncodeRequest(installed_request, installed) == S_OK);
    QIQI_TEST_CHECK(broker::ProcessWritePullFrame(installed, writer, response) ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && response.empty());
    {
        wire::Frame installed_header;
        const auto domain = wire::FrameDomain::Installed;
        QIQI_TEST_CHECK(wire::DecodeFrame(installed, wire::FrameKind::Request, installed_header, domain) == S_OK);
        wire::Receipt receipt;
        HRESULT commit = E_PENDING;
        QIQI_TEST_CHECK(wire::EncodeReceipt(installed_header, S_OK, wire::QuickSettingReceipt{before.revision + 1},
            response) == S_OK);
        QIQI_TEST_CHECK(wire::DecodeReceipt(response, installed_request, commit, receipt) == S_OK && commit == S_OK);
        QIQI_TEST_CHECK(wire::DecodeReceipt(response, request, commit, receipt) == HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    }
    SetWord(installed, wire::kOperationOffset, kUnassignedOpcode);
    auto malformed = valid;
    SetWord(malformed, wire::kOperationOffset, kUnassignedOpcode);
    CheckWriteRelayAdmission(subkey, malformed, installed);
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

    struct InvalidQuickValue {
        wire::QuickField field;
        uint32_t valid;
        uint32_t invalid;
    };
    for (const auto& test : std::array{
        InvalidQuickValue{wire::QuickField::PageSize, 7, 0},
        InvalidQuickValue{wire::QuickField::PageSize, 7, 10},
        InvalidQuickValue{wire::QuickField::ShowStatusBar, 1, 2},
        InvalidQuickValue{
            wire::QuickField::PrimaryDictionary,
            static_cast<uint32_t>(PrimaryDict::Jidian),
            static_cast<uint32_t>(PrimaryDict::Custom)},
        InvalidQuickValue{wire::QuickField::JidianExtra, 1, 2},
        InvalidQuickValue{
            wire::QuickField::UiLanguage,
            static_cast<uint32_t>(UiLanguage::ZhCn),
            static_cast<uint32_t>(UiLanguage::Auto)},
    }) {
        const auto accepted_request = NewWrite(
            wire::QuickSettingsChange{
                before.revision,
                {{test.field, test.valid}}});
        std::vector<uint8_t> encoded;
        QIQI_TEST_CHECK(wire::EncodeRequest(
            accepted_request, encoded) == S_OK);
        SetWord(
            encoded,
            encoded.size() - sizeof(uint32_t),
            test.invalid);
        QIQI_TEST_CHECK(
            broker::ProcessWritePullFrame(
                encoded, writer, response) == S_OK);
        CheckRejectionReceipt(
            response,
            accepted_request,
            std::to_underlying(
                wire::Operation::QuickSettings),
            E_INVALIDARG);

        const auto rejected_request = NewWrite(
            wire::QuickSettingsChange{
                before.revision,
                {{test.field, test.invalid}}});
        std::vector<uint8_t> preserved{0xA5, 0x5A};
        const auto previous = preserved;
        QIQI_TEST_CHECK(
            wire::EncodeRequest(
                rejected_request, preserved) ==
            E_INVALIDARG);
        QIQI_TEST_CHECK(preserved == previous);
    }

    std::vector<uint8_t> preserved{0xA5, 0x5A};
    const auto previous = preserved;
    const auto invalid_operation = NewWrite(data::Request{});
    QIQI_TEST_CHECK(
        wire::EncodeRequest(
            invalid_operation, preserved) ==
        HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    QIQI_TEST_CHECK(preserved == previous);

    const auto learning = NewWrite(LearnPhrase(L"abcd", L"wiretest"));
    std::vector<uint8_t> phrase_frame;
    QIQI_TEST_CHECK(wire::EncodeRequest(learning, phrase_frame) == S_OK);
    const auto& learning_body = std::get<data::Request>(learning.value);
    std::vector<uint8_t> data_bytes;
    QIQI_TEST_CHECK(data::EncodeRequest(learning_body, data_bytes) == S_OK);
    const size_t body_offset = phrase_frame.size() - data_bytes.size();
    const auto expect_data_rejection = [&](wire::Operation operation, const data::Request& body, HRESULT expected) {
        auto rejected = phrase_frame;
        rejected.resize(body_offset);
        QIQI_TEST_CHECK(data::EncodeRequest(body, data_bytes) == S_OK);
        rejected.insert(rejected.end(), data_bytes.begin(), data_bytes.end());
        const auto opcode = std::to_underlying(operation);
        SetWord(rejected, wire::kOperationOffset, opcode);
        SetWord(rejected, wire::kPayloadLengthOffset, gsl::narrow_cast<uint32_t>(rejected.size() - wire::kHeaderBytes));
        QIQI_TEST_CHECK(broker::ProcessWritePullFrame(rejected, writer, response) == S_OK);
        CheckRejectionReceipt(response, learning, opcode, expected);
    };
    constexpr HRESULT unsupported = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    const data::Request restore{{data::Mutation{
        .kind = data::Kind::PhraseFrequency,
        .operation = data::Operation::Restore,
        .entries = {{PackWubiCode(L"abcd"), {L"wiretest"}}}}}};
    expect_data_rejection(wire::Operation::PhraseLearning, restore, unsupported);
    expect_data_rejection(wire::Operation::UserDictionaryEdit, learning_body, unsupported);
    const auto pin = StageDictionaryEdit(L"pin");
    expect_data_rejection(wire::Operation::PhraseLearning, pin, unsupported);
    auto batch = learning_body;
    batch.mutations.push_back(learning_body.mutations.front());
    expect_data_rejection(wire::Operation::PhraseLearning, batch, unsupported);
    expect_data_rejection(wire::Operation::UserDictionaryEdit, EditDictionary(data::Operation::Add, L"newword"), unsupported);
    const auto invalid_word = EditDictionary(data::Operation::Add, L"^two words");
    QIQI_TEST_CHECK(wire::EncodeRequest(NewWrite(invalid_word), malformed) == E_INVALIDARG);
    expect_data_rejection(wire::Operation::UserDictionaryEdit, invalid_word, E_INVALIDARG);
    constexpr wchar_t unpaired_surrogate = 0xd800;
    expect_data_rejection(wire::Operation::UserDictionaryEdit,
        EditDictionary(data::Operation::Add, std::wstring(L"^") + unpaired_surrogate),
        HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION));

    wire::Frame header;
    QIQI_TEST_CHECK(wire::DecodeFrame(valid, wire::FrameKind::Request, header) == S_OK);
    GUID phrase_baseline = GUID_NULL;
    QIQI_TEST_CHECK(::CoCreateGuid(&phrase_baseline) == S_OK);
    const std::array quick_invalid{
        wire::Receipt{},
        wire::Receipt{wire::PhraseLearningReceipt{
            phrase_baseline, 1}},
    };
    CheckReceiptTypeMatrix(
        request,
        wire::QuickSettingReceipt{
            before.revision + 1},
        quick_invalid);
    const std::array phrase_invalid{
        wire::Receipt{},
        wire::Receipt{wire::QuickSettingReceipt{
            before.revision + 1}},
    };
    CheckReceiptTypeMatrix(
        learning,
        wire::PhraseLearningReceipt{
            phrase_baseline, 1},
        phrase_invalid);
    const auto dictionary_request =
        NewWrite(StageDictionaryEdit(L"pin"));
    const std::array dictionary_invalid{
        wire::Receipt{wire::QuickSettingReceipt{
            before.revision + 1}},
        wire::Receipt{wire::PhraseLearningReceipt{
            phrase_baseline, 1}},
    };
    CheckReceiptTypeMatrix(
        dictionary_request,
        wire::Receipt{},
        dictionary_invalid);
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

    constexpr HRESULT notification_failure = HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
    QIQI_TEST_CHECK(wire::EncodeReceipt(header, S_OK,
        wire::QuickSettingReceipt{before.revision + 1, notification_failure}, response) == S_OK);
    QIQI_TEST_CHECK(wire::DecodeReceipt(response, request, commit, receipt) == S_OK && commit == S_OK);
    const auto* saved = std::get_if<wire::QuickSettingReceipt>(&receipt);
    QIQI_TEST_CHECK(saved && saved->committed_revision == before.revision + 1 &&
        saved->notification_result == notification_failure);
    for (const auto revision : {before.revision, before.revision + 2}) {
        QIQI_TEST_CHECK(wire::EncodeReceipt(header, S_OK, wire::QuickSettingReceipt{revision}, response) == S_OK);
        QIQI_TEST_CHECK(wire::DecodeReceipt(response, request, commit, receipt) == HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    }
    QIQI_TEST_CHECK(wire::EncodeReceipt(header, notification_failure, {}, response) == S_OK);
    response.push_back(0);
    SetWord(response, wire::kPayloadLengthOffset, gsl::narrow_cast<uint32_t>(response.size() - wire::kHeaderBytes));
    commit = E_ABORT;
    receipt = wire::QuickSettingReceipt{
        before.revision + 10,
        E_ABORT,
    };
    QIQI_TEST_CHECK(
        wire::DecodeReceipt(
            response, request, commit, receipt) ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    const auto* preserved_receipt =
        std::get_if<
            wire::QuickSettingReceipt>(
                &receipt);
    QIQI_TEST_CHECK(
        commit == E_ABORT &&
        preserved_receipt &&
        preserved_receipt
                ->committed_revision ==
            before.revision + 10 &&
        preserved_receipt
                ->notification_result ==
            E_ABORT);

    broker::ConfigStore store(subkey);
    config::Snapshot after;
    QIQI_TEST_CHECK(store.Read(after) == S_OK && after.revision == before.revision &&
        after.value.page_size == before.value.page_size && after.value.show_status_bar == before.value.show_status_bar &&
        !std::filesystem::exists(phrase_path) &&
        !std::filesystem::exists(broker::WritePullTestUserDictionaryPath(subkey)));
    std::cout << "[PASS] Invalid frames and unsupported operations did not mutate any store.\n";
}

void CheckDisabledWrites(const std::wstring& subkey, const config::Snapshot& before) {
    QIQI_TEST_CHECK(!before.value.restricted_app_persistence);
    broker::Runtime writer(subkey, kDesktop);
    constexpr uint32_t kTestPageSize = 7;
    for (const auto& request : std::array{
        NewWrite(wire::QuickSettingsChange{before.revision, {{wire::QuickField::PageSize, kTestPageSize}}}),
        NewWrite(LearnPhrase(kUwpProbeCode, kUwpProbeWord)),
    }) {
        std::vector<uint8_t> input, response;
        QIQI_TEST_CHECK(wire::EncodeRequest(request, input) == S_OK);
        QIQI_TEST_CHECK(broker::ProcessWritePullFrame(input, writer, response) == S_OK);
        HRESULT commit = E_PENDING;
        wire::Receipt receipt;
        QIQI_TEST_CHECK(wire::DecodeReceipt(response, request, commit, receipt) == S_OK);
        QIQI_TEST_CHECK(commit == kRestrictedAppPersistenceDisabled && std::holds_alternative<std::monostate>(receipt));
    }
    broker::ConfigStore store(subkey);
    config::Snapshot after;
    QIQI_TEST_CHECK(store.Read(after) == S_OK && after.revision == before.revision && after.value == before.value);
    QIQI_TEST_CHECK(!std::filesystem::exists(broker::WritePullTestPhrasePath(subkey)));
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
        if (TryReadLoggedHResult(
                message,
                relay_trace->result)) {
            ++relay_trace->stops;
        }
    }
}

struct WriteOutcome {
    HRESULT submit = E_PENDING;
    HRESULT result = E_PENDING;
};

WriteOutcome RelayTestFrame(std::wstring_view subkey, HANDLE token, const wire::Request& request,
    std::span<const uint8_t> frame, wire::Receipt& receipt, bool emit_receipt = false,
    bool expect_trace = true) {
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
        const std::span response(raw, received);
        QIQI_TEST_CHECK(wire::DecodeReceipt(response, request, outcome, receipt) == S_OK);
        if (emit_receipt) {
            const HRESULT written = WriteConsoleOutput({reinterpret_cast<const char*>(response.data()), response.size()});
            if (FAILED(written)) {
                std::cerr << std::format("Could not export the test receipt (hr=0x{:08X}).\n",
                    gsl::narrow_cast<unsigned long>(written));
            }
            QIQI_TEST_CHECK(written == S_OK);
        }
    } else {
        QIQI_TEST_CHECK(FAILED(submit) && received == 0 && raw == nullptr);
    }
    if (expect_trace) {
        QIQI_TEST_CHECK(trace.activity != GUID_NULL && trace.starts == 1 && trace.stops == 1 &&
            trace.result == outcome);
    } else {
        QIQI_TEST_CHECK(trace.activity == GUID_NULL && trace.starts == 0 && trace.stops == 0);
    }
    return {submit, outcome};
}

WriteOutcome RelayTestRequest(std::wstring_view subkey, HANDLE token,
    const wire::Request& request, wire::Receipt& receipt) {
    std::vector<uint8_t> frame;
    const HRESULT encoded =
        wire::EncodeRequest(
            request,
            frame);
    if (FAILED(encoded)) {
        std::cerr
            << std::format(
                "Write request encoding failed "
                "(hr=0x{:08X}).\n",
                gsl::narrow_cast<
                    unsigned long>(
                    encoded));
    }
    QIQI_TEST_CHECK(encoded == S_OK);
    return RelayTestFrame(subkey, token, request, frame, receipt);
}

wire::Request ReadUwpRequest(const std::filesystem::path& directory, std::string& bytes) {
    QIQI_TEST_CHECK(directory.is_absolute() && std::filesystem::is_directory(directory));
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(directory / activation::kWriteRequestName, bytes, wire::kMaxFrameBytes) == S_OK);
    wire::Frame frame;
    QIQI_TEST_CHECK(wire::DecodeFrame(codec::AsByteSpan(bytes), wire::FrameKind::Request, frame) == S_OK);
    wire::Request request;
    QIQI_TEST_CHECK(wire::DecodeRequest(frame, request) == S_OK);
    return request;
}

void SaveStagedUwpRequest(const std::filesystem::path& directory, const wire::Request& request) {
    std::vector<uint8_t> bytes;
    QIQI_TEST_CHECK(wire::EncodeRequest(request, bytes) == S_OK);
    QIQI_TEST_CHECK(SUCCEEDED(RemoveFileNoReparse(directory / activation::kWriteReceiptName)));
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(directory / activation::kWriteRequestName, bytes) == S_OK);
}

int StageUwpRequest(const std::wstring& subkey, const std::filesystem::path& directory, std::wstring_view action) {
    QIQI_TEST_CHECK(directory.is_absolute() && std::filesystem::is_directory(directory));
    broker::ConfigStore store(subkey);
    config::Snapshot before;
    QIQI_TEST_CHECK(store.Initialize(before) == S_OK);
    if (!action.empty() && action != L"menu") {
        const auto request = NewWrite(action == L"learn"
            ? LearnPhrase(kUwpProbeCode, kUwpProbeWord) : StageDictionaryEdit(action));
        SaveStagedUwpRequest(directory, request);
        std::wcout << std::format(L"[PASS] Staged UWP dictionary operation: {}.\n", action);
        return 0;
    }
    constexpr uint32_t kProbePageSize = 7;
    constexpr uint32_t kAlternatePageSize = 8;
    wire::QuickSettingsChange change{before.revision, {
        {wire::QuickField::PageSize, before.value.page_size == kProbePageSize ? kAlternatePageSize : kProbePageSize},
        {wire::QuickField::ShowStatusBar, !before.value.show_status_bar},
    }};
    if (action == L"menu") {
        const auto& current = before.value;
        change.fields.push_back({wire::QuickField::PrimaryDictionary,
            static_cast<uint32_t>(current.primary_dict == PrimaryDict::Jidian ? PrimaryDict::Haifeng : PrimaryDict::Jidian)});
        change.fields.push_back({wire::QuickField::JidianExtra, !current.enable_jidian_extra});
        change.fields.push_back({wire::QuickField::UiLanguage,
            static_cast<uint32_t>(current.ui_language == UiLanguage::ZhCn ? UiLanguage::EnUs : UiLanguage::ZhCn)});
    }
    const auto num_fields = change.fields.size();
    const auto request = NewWrite(std::move(change));
    SaveStagedUwpRequest(directory, request);
    std::cout << std::format("[PASS] Staged a UWP request with {} fields at revision {}.\n", num_fields, before.revision);
    return 0;
}

int RelayUwpFiles(std::wstring_view subkey, HANDLE caller, const std::filesystem::path& directory) {
    std::string bytes;
    const auto request = ReadUwpRequest(directory, bytes);
    wire::Receipt receipt;
    const auto result = RelayTestFrame(subkey, caller, request, codec::AsByteSpan(bytes), receipt, true);
    return result.submit == S_OK ? 0 : 1;
}

sync::Version ReadPersistedPhrase(std::wstring_view subkey, uint32_t packed_code, std::wstring_view word) {
    DictionaryRuntime reader;
    QIQI_TEST_CHECK(reader.LoadPhraseFrequencies(broker::WritePullTestPhrasePath(subkey)));
    const auto& phrases = reader.PromotedPhrases();
    const auto found = phrases.find(packed_code);
    QIQI_TEST_CHECK(found != phrases.end() && !found->second.empty() && found->second.front() == word);
    return reader.PhraseFreqSyncVersion();
}

void VerifyUserDictionaryEdit(std::wstring_view subkey, const data::Mutation& mutation) {
    dict_import::WordMap entries;
    QIQI_TEST_CHECK(dictdetail::ReadDictEntriesFromFileResult(
        broker::WritePullTestUserDictionaryPath(subkey), entries, nullptr, false) == S_OK);
    const auto found = entries.find(mutation.packed_code);
    const auto contains = [&](std::wstring_view token) {
        return found != entries.end() && std::ranges::contains(found->second, token);
    };
    std::wstring_view word = mutation.word;
    const bool pinned = word.starts_with(L'^');
    const bool blocked = word.starts_with(L'!');
    if (pinned || blocked) word.remove_prefix(1);
    if (mutation.operation == data::Operation::Add) {
        QIQI_TEST_CHECK(contains(mutation.word));
        if (pinned) {
            QIQI_TEST_CHECK(!contains(L"!" + std::wstring(word)));
        } else {
            QIQI_TEST_CHECK(blocked && !contains(word) && !contains(L"^" + std::wstring(word)));
        }
    } else {
        QIQI_TEST_CHECK(mutation.operation == data::Operation::Remove && !contains(mutation.word));
        if (pinned) {
            QIQI_TEST_CHECK(contains(word));
        } else {
            QIQI_TEST_CHECK(!contains(L"^" + std::wstring(word)));
        }
    }
}

int VerifyUwpReceipt(const std::wstring& subkey, const std::filesystem::path& directory, bool stale) {
    std::string request_bytes, receipt_bytes;
    const auto request = ReadUwpRequest(directory, request_bytes);
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(directory / activation::kWriteReceiptName, receipt_bytes,
        wire::kMaxReceiptBytes) == S_OK);
    HRESULT commit = E_PENDING;
    wire::Receipt receipt;
    QIQI_TEST_CHECK(wire::DecodeReceipt(codec::AsByteSpan(receipt_bytes), request, commit, receipt) == S_OK);
    if (const auto* data_request = std::get_if<data::Request>(&request.value)) {
        if (stale || commit != S_OK || data_request->mutations.size() != 1) {
            std::cerr << "[TRACE] UWP dictionary receipt (stale=" << stale
                << ", commit=0x" << std::hex << static_cast<unsigned long>(commit) << std::dec
                << ", mutations=" << data_request->mutations.size()
                << ", expected_config_revision=" << (data_request->expected_config_revision
                    ? std::to_string(*data_request->expected_config_revision) : std::string{"none"})
                << ")\n";
        }
        QIQI_TEST_CHECK(!stale && commit == S_OK && data_request->mutations.size() == 1);
        const auto& mutation = data_request->mutations.front();
        if (mutation.kind == data::Kind::PhraseFrequency) {
            const auto* saved = std::get_if<wire::PhraseLearningReceipt>(&receipt);
            QIQI_TEST_CHECK(saved);
            const auto version = ReadPersistedPhrase(subkey, mutation.packed_code, mutation.word);
            QIQI_TEST_CHECK(version.baseline == saved->baseline && version.sequence == saved->sequence);
            std::cout << "[PASS] Matched receipt and persisted phrase frequency version.\n";
        } else {
            QIQI_TEST_CHECK(std::holds_alternative<std::monostate>(receipt) &&
                receipt_bytes.size() == wire::kHeaderBytes + sizeof(commit));
            VerifyUserDictionaryEdit(subkey, mutation);
            std::cout << "[PASS] Matched receipt and persisted user dictionary edit.\n";
        }
        return 0;
    }

    const auto& change = std::get<wire::QuickSettingsChange>(request.value);
    const uint64_t committed = change.expected_revision + 1;
    if (stale) {
        QIQI_TEST_CHECK(commit == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH) &&
            std::holds_alternative<std::monostate>(receipt));
    } else {
        const auto* saved = std::get_if<wire::QuickSettingReceipt>(&receipt);
        QIQI_TEST_CHECK(commit == S_OK && saved && saved->committed_revision == committed && saved->notification_result == S_OK);
    }
    broker::ConfigStore store(subkey);
    config::Snapshot after;
    QIQI_TEST_CHECK(store.Read(after) == S_OK && after.revision == committed);
    for (const auto& update : change.fields) {
        switch (update.field) {
        case wire::QuickField::PageSize:
            QIQI_TEST_CHECK(after.value.page_size == update.value);
            break;
        case wire::QuickField::ShowStatusBar:
            QIQI_TEST_CHECK(after.value.show_status_bar == (update.value != 0));
            break;
        case wire::QuickField::PrimaryDictionary:
            QIQI_TEST_CHECK(static_cast<uint32_t>(after.value.primary_dict) == update.value);
            break;
        case wire::QuickField::JidianExtra:
            QIQI_TEST_CHECK(after.value.enable_jidian_extra == (update.value != 0));
            break;
        case wire::QuickField::UiLanguage:
            QIQI_TEST_CHECK(static_cast<uint32_t>(after.value.ui_language) == update.value);
            break;
        }
    }
    std::cout << std::format("[PASS] Matched receipt hr=0x{:08X} and persisted revision {}.\n",
        gsl::narrow_cast<unsigned long>(commit), committed);
    return 0;
}

uint64_t ReadUnsignedArgument(const wchar_t* value) {
    constexpr int kDecimalRadix = 10;
    wchar_t* end = nullptr;
    const uint64_t parsed = std::wcstoull(value, &end, kDecimalRadix);
    QIQI_TEST_CHECK(end && end != value && *end == L'\0');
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
    std::vector<uint8_t> frame;
    bool malformed_request = false;
    HRESULT encoded =
        wire::EncodeRequest(
            request,
            frame);
    if (encoded ==
        E_INVALIDARG) {
        malformed_request = true;
        const auto& invalid =
            std::get<
                wire::QuickSettingsChange>(
                request.value);
        auto valid = invalid;
        for (auto& update :
             valid.fields) {
            if (update.field ==
                wire::QuickField::PageSize) {
                update.value = 5;
            } else if (
                update.field ==
                wire::QuickField::ShowStatusBar) {
                update.value = 0;
            }
        }
        auto valid_request = request;
        valid_request.value =
            std::move(valid);
        encoded =
            wire::EncodeRequest(
                valid_request,
                frame);
        QIQI_TEST_CHECK(
            encoded == S_OK);
        const size_t fields_offset =
            frame.size() -
            invalid.fields.size() *
                wire::
                    kQuickSettingUpdateBytes;
        for (size_t index = 0;
             index <
             invalid.fields.size();
             ++index) {
            SetWord(
                frame,
                fields_offset +
                    index *
                        wire::
                            kQuickSettingUpdateBytes +
                    sizeof(uint32_t),
                invalid.fields.at(
                    index).value);
        }
    } else {
        QIQI_TEST_CHECK(
            encoded == S_OK);
    }
    const auto result =
        RelayTestFrame(
            subkey,
            token,
            request,
            frame,
            receipt,
            false,
            !malformed_request);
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
    const auto version = ReadPersistedPhrase(subkey, PackWubiCode(code), word);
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
        const bool disable = verb == L"--disable-test-persistence";
        QIQI_TEST_CHECK(seed || disable || verb == L"--read-quick-settings" || verb == L"--check-write-frames" ||
            verb == L"--check-disabled-writes");
        broker::ConfigStore store(subkey);
        config::Snapshot snapshot;
        const HRESULT result = (seed || disable) ? store.Initialize(snapshot) : store.Read(snapshot);
        QIQI_TEST_CHECK(result == S_OK);
        if (verb == L"--check-write-frames") {
            CheckFrames(subkey, snapshot);
        } else if (verb == L"--check-disabled-writes") {
            CheckDisabledWrites(subkey, snapshot);
        } else {
            if (seed || (disable && snapshot.value.restricted_app_persistence)) {
                auto seeded = snapshot.value;
                if (seed) seeded.phrase_char_selection = true;
                seeded.restricted_app_persistence = seed;
                QIQI_TEST_CHECK(store.Save(snapshot.revision, seeded, snapshot) == S_OK);
            }
            std::cout << std::format("revision={} page_size={} status_bar={} phrase_selection={} persistence={}\n",
                snapshot.revision, snapshot.value.page_size, gsl::narrow_cast<uint32_t>(snapshot.value.show_status_bar),
                gsl::narrow_cast<uint32_t>(snapshot.value.phrase_char_selection),
                gsl::narrow_cast<uint32_t>(snapshot.value.restricted_app_persistence));
        }
        return 0;
    }
    if (verb == L"--stage-uwp-write" || verb == L"--verify-uwp-write" || verb == L"--verify-uwp-stale") {
        constexpr size_t kStageWithActionArgs = 2;
        const bool stage = verb == L"--stage-uwp-write";
        QIQI_TEST_CHECK(values.size() == 1 || (stage && values.size() == kStageWithActionArgs));
        const std::filesystem::path directory(values.front());
        if (stage) {
            const std::wstring_view action = values.size() == kStageWithActionArgs ? values.back() : L"";
            return StageUwpRequest(subkey, directory, action);
        }
        return VerifyUwpReceipt(subkey, directory, verb == L"--verify-uwp-stale");
    }
    if (verb == L"--relay-quick-settings" || verb == L"--relay-phrase" || verb == L"--relay-uwp-files") {
        const auto inherited = ReadUnsignedArgument(values.back());
        QIQI_TEST_CHECK(inherited != 0 && inherited <= (std::numeric_limits<uintptr_t>::max)());
        const ScopedKernelHandle token(reinterpret_cast<HANDLE>(gsl::narrow_cast<uintptr_t>(inherited)));
        const auto payload = values.first(values.size() - 1);
        if (verb == L"--relay-quick-settings") return RelayQuickSettings(subkey, token.Get(), payload);
        if (verb == L"--relay-uwp-files") {
            QIQI_TEST_CHECK(payload.size() == 1);
            return RelayUwpFiles(subkey, token.Get(), payload.front());
        }
        QIQI_TEST_CHECK(payload.size() == kPhraseArgs);
        return RelayPhrase(subkey, token.Get(), payload.front(), payload.back());
    }
    QIQI_TEST_CHECK(values.size() == kPhraseArgs);
    QIQI_TEST_CHECK(verb == L"--read-learned-phrase");
    return ReadPhrase(subkey, values.front(), values.back());
}

} // namespace qiqi::test
