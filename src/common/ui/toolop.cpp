// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/ui/toolop.h"

#include <gsl/gsl>
#include <algorithm>
#include <atomic>
#include <format>
#include <span>

namespace qiqi {
namespace {

std::atomic<uint64_t> next_window_generation{1};
std::atomic<uint64_t> next_operation_id{1};

std::wstring_view StageText(
    std::string_view stage,
    UiLanguage language) noexcept {
    const bool english =
        ResolveUiLanguage(language) ==
        UiLanguage::EnUs;
    if (stage == "validation") {
        return english ? L"validation" : L"校验";
    }
    if (stage == "capture") {
        return english ? L"capture" : L"捕获";
    }
    if (stage == "persistence") {
        return english ? L"persistence" : L"保存";
    }
    if (stage == "notification") {
        return english ? L"notification" : L"通知";
    }
    if (stage == "primary-publish") {
        return english
            ? L"primary dictionary publish"
            : L"主词库发布";
    }
    if (stage == "read") {
        return english ? L"read" : L"读取";
    }
    if (stage == "prepare") {
        return english ? L"prepare" : L"准备";
    }
    if (stage == "transfer") {
        return english ? L"transfer" : L"传输";
    }
    if (stage == "dictionary") {
        return english ? L"dictionary" : L"词库";
    }
    if (stage == "phrases") {
        return english
            ? L"phrase ordering"
            : L"词组排序";
    }
    if (stage == "configuration") {
        return english ? L"configuration" : L"配置";
    }
    if (stage == "refresh") {
        return english ? L"refresh" : L"刷新";
    }
    if (stage == "export") {
        return english ? L"export" : L"导出";
    }
    if (stage == "clipboard") {
        return english ? L"clipboard" : L"剪贴板";
    }
    if (stage == "capture-start") {
        return english
            ? L"capture startup"
            : L"采集启动";
    }
    if (stage == "capture-stop") {
        return english
            ? L"capture stop"
            : L"采集停止";
    }
    return {};
}

void AppendStageList(
    std::wstring& text,
    std::wstring_view label,
    std::span<const std::string_view> stages,
    UiLanguage language) {
    std::vector<std::wstring_view> localized;
    localized.reserve(stages.size());
    for (const auto stage : stages) {
        const auto name =
            StageText(stage, language);
        if (!name.empty()) {
            localized.push_back(name);
        }
    }
    if (localized.empty()) {
        return;
    }
    text += label;
    for (size_t index = 0;
         index < localized.size();
         ++index) {
        if (index != 0) {
            text += LocalizedUiText(
                language,
                L"、",
                L", ");
        }
        text += gsl::at(
            localized,
            index);
    }
}

} // namespace

uint64_t
AllocateToolWindowGeneration() noexcept {
    return next_window_generation.fetch_add(
        1,
        std::memory_order_relaxed);
}

ToolOperationIdentity ToolOperationState::Begin(
    uint64_t window_generation,
    std::string_view operation,
    std::string_view stage) noexcept {
    if (Running() ||
        window_generation == 0) {
        return {};
    }
    active_ = {
        .window_generation = window_generation,
        .operation_id =
            next_operation_id.fetch_add(
                1,
                std::memory_order_relaxed)};
    outcome_ = {
        .status =
            ToolOperationStatus::Running,
        .operation = operation,
        .stage = stage};
    return active_;
}

bool ToolOperationState::UpdateRunning(
    ToolOperationIdentity identity,
    std::string_view stage) noexcept {
    if (!IsCurrent(identity)) {
        return false;
    }
    outcome_.stage = stage;
    return true;
}

bool ToolOperationState::IsCurrent(
    ToolOperationIdentity identity)
    const noexcept {
    return Running() &&
        active_.window_generation != 0 &&
        active_.operation_id != 0 &&
        active_ == identity;
}

bool ToolOperationState::Finish(
    ToolOperationIdentity identity,
    ToolOperationOutcome outcome) noexcept {
    if (!IsCurrent(identity) ||
        outcome.status ==
            ToolOperationStatus::Running) {
        return false;
    }
    if (outcome.operation.empty()) {
        outcome.operation =
            outcome_.operation;
    }
    if (outcome.stage.empty()) {
        outcome.stage = outcome_.stage;
    }
    outcome_ = outcome;
    active_ = {};
    return true;
}

void ToolOperationState::Set(
    ToolOperationOutcome outcome) noexcept {
    active_ = {};
    outcome_ = outcome;
}

void ToolOperationState::Reset() noexcept {
    *this = {};
}

bool ToolOperationState::Running()
    const noexcept {
    return outcome_.status ==
        ToolOperationStatus::Running;
}

const ToolOperationOutcome&
ToolOperationState::Outcome()
    const noexcept {
    return outcome_;
}

ToolOperationIdentity
ToolOperationState::ActiveIdentity()
    const noexcept {
    return active_;
}

std::wstring FormatToolOperationStatus(
    std::wstring_view operation,
    const ToolOperationOutcome& outcome,
    UiLanguage language) {
    if (outcome.status ==
        ToolOperationStatus::Idle) {
        return {};
    }
    const bool english =
        ResolveUiLanguage(language) ==
        UiLanguage::EnUs;
    const std::wstring_view state =
        outcome.status ==
                ToolOperationStatus::Running
            ? LocalizedUiText(
                  language,
                  L"进行中",
                  L"running")
            : outcome.status ==
                    ToolOperationStatus::
                        Succeeded
                ? LocalizedUiText(
                      language,
                      L"成功",
                      L"succeeded")
                : outcome.status ==
                        ToolOperationStatus::
                            Partial
                    ? LocalizedUiText(
                          language,
                          L"部分完成",
                          L"partial")
                    : LocalizedUiText(
                          language,
                          L"失败",
                          L"failed");
    std::wstring text =
        std::format(
            L"{} - {}",
            operation,
            state);
    const auto stage =
        StageText(outcome.stage, language);
    if (!stage.empty()) {
        text += std::format(
            L" ({}: {})",
            LocalizedUiText(
                language,
                L"阶段",
                L"stage"),
            stage);
    }
    AppendStageList(
        text,
        LocalizedUiText(
            language,
            L"；已完成阶段：",
            L"; completed stages: "),
        outcome.completed_stages,
        language);
    AppendStageList(
        text,
        LocalizedUiText(
            language,
            L"；失败阶段：",
            L"; failed stages: "),
        outcome.failed_stages,
        language);
    if (outcome.impact.succeeded != 0 ||
        outcome.impact.failed != 0) {
        text += std::format(
            L"；{}: {}，{}: {}",
            LocalizedUiText(
                language,
                L"成功操作",
                L"Succeeded operations"),
            outcome.impact.succeeded,
            LocalizedUiText(
                language,
                L"失败操作",
                L"Failed operations"),
            outcome.impact.failed);
    }
    if (FAILED(outcome.result)) {
        text += std::format(
            L"；HRESULT: 0x{:08X}",
            gsl::narrow_cast<unsigned int>(
                outcome.result));
    }
    if (outcome.impact.effects_possible &&
        FAILED(outcome.result)) {
        text += LocalizedUiText(
            language,
            L"；已有写入不会自动回滚",
            L"; prior writes are not rolled "
              L"back automatically");
    }
    if (outcome.retryable) {
        text += LocalizedUiText(
            language,
            L"；可检查后重试",
            L"; review and retry");
    }
    if (english) {
        std::replace(
            text.begin(),
            text.end(),
            L'；',
            L';');
        std::replace(
            text.begin(),
            text.end(),
            L'，',
            L',');
    }
    return text;
}

} // namespace qiqi
