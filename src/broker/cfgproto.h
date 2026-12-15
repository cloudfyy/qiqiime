// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/log/trace.h"
#include "common/storage/datawire.h"

#include <algorithm>
#include <array>
#include <span>
#include <variant>
#include <vector>

namespace qiqi {
struct QiQiConfig;
}

namespace qiqi::broker::cfgproto {

enum class Operation : uint32_t { QuickSettings = 1, PhraseLearning = 2, UserDictionaryEdit = 3 };
enum class QuickField : uint32_t {
    PageSize = 1, ShowStatusBar = 2, PrimaryDictionary = 3, JidianExtra = 4, UiLanguage = 5,
};
enum class FrameKind { Request, Receipt };
enum class FrameDomain { Isolated, Installed };

struct QuickSettingUpdate {
    QuickField field = QuickField::PageSize;
    uint32_t value = 0;
};

struct QuickSettingsChange {
    uint64_t expected_revision = 0;
    std::vector<QuickSettingUpdate> fields;
};

struct QuickSettingReceipt {
    uint64_t committed_revision = 0;
    HRESULT notification_result = S_OK;
};

struct PhraseLearningReceipt {
    GUID baseline = GUID_NULL;
    uint64_t sequence = 0;
};

struct Request {
    GUID id = GUID_NULL;
    trace::Context trace;
    std::variant<QuickSettingsChange, data::Request> value;
    FrameDomain domain = FrameDomain::Isolated;
};

using Receipt = std::variant<std::monostate, QuickSettingReceipt, PhraseLearningReceipt>;

struct Frame {
    Operation operation{};
    GUID id = GUID_NULL;
    std::span<const uint8_t> payload;
    FrameDomain domain = FrameDomain::Isolated;
};

inline constexpr uint32_t kWireVersion = 3;
inline constexpr size_t kVersionOffset = sizeof(uint32_t);
inline constexpr size_t kOperationOffset = kVersionOffset + sizeof(kWireVersion);
inline constexpr size_t kPayloadLengthOffset = kOperationOffset + sizeof(Operation);
inline constexpr size_t kRequestIdOffset = kPayloadLengthOffset + sizeof(uint32_t);
inline constexpr size_t kHeaderBytes = kRequestIdOffset + sizeof(GUID);
inline constexpr size_t kMaxFrameBytes = 64 * 1024;
inline constexpr std::array kSupportedQuickFields{
    QuickField::PageSize, QuickField::ShowStatusBar, QuickField::PrimaryDictionary, QuickField::JidianExtra, QuickField::UiLanguage,
};
inline constexpr size_t kMaxQuickFields = kSupportedQuickFields.size();
inline constexpr size_t kQuickSettingUpdateBytes =
    sizeof(QuickSettingUpdate::field) + sizeof(QuickSettingUpdate::value);
inline constexpr size_t kQuickReceiptBytes =
    sizeof(QuickSettingReceipt::committed_revision) + sizeof(QuickSettingReceipt::notification_result);
inline constexpr size_t kPhraseReceiptBytes = sizeof(PhraseLearningReceipt::baseline) + sizeof(PhraseLearningReceipt::sequence);
inline constexpr size_t kMaxReceiptBytes = kHeaderBytes + sizeof(HRESULT) + std::max(kQuickReceiptBytes, kPhraseReceiptBytes);

HRESULT DecodeFrame(std::span<const uint8_t> bytes, FrameKind kind, Frame& frame,
    FrameDomain domain = FrameDomain::Isolated) noexcept;
HRESULT ValidateQuickBatch(const QuickSettingsChange& change) noexcept;
[[nodiscard]] bool TryAssignQuickSetting(
    QiQiConfig& config,
    const QuickSettingUpdate& update) noexcept;
HRESULT EncodeRequest(const Request& request, std::vector<uint8_t>& bytes);
HRESULT DecodeRequest(const Frame& frame, Request& request);
HRESULT EncodeReceipt(const Frame& request, HRESULT commit, const Receipt& receipt, std::vector<uint8_t>& bytes);
HRESULT DecodeReceipt(std::span<const uint8_t> bytes, const Request& request, HRESULT& commit, Receipt& receipt) noexcept;

} // namespace qiqi::broker::cfgproto
