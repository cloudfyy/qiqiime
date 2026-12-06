// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/i18n.h"
#include "common/support/RAII.h"
#include "common/log/logger.h"

#include <gsl/gsl>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace qiqi {

enum class ToolOperationStatus : uint8_t {
    Idle,
    Running,
    Succeeded,
    Failed,
    Partial,
};

struct ToolOperationIdentity {
    uint64_t window_generation = 0;
    uint64_t operation_id = 0;

    constexpr bool operator==(
        const ToolOperationIdentity&) const noexcept =
        default;
};

struct ToolOperationImpact {
    size_t succeeded = 0;
    size_t failed = 0;
    bool effects_possible = false;
};

struct ToolOperationOutcome {
    ToolOperationStatus status =
        ToolOperationStatus::Idle;
    // Stable identifiers (string literals), never operation data or UI/user text.
    std::string_view operation;
    std::string_view stage;
    HRESULT result = S_OK;
    ToolOperationImpact impact;
    std::array<std::string_view, 3>
        completed_stages{};
    std::array<std::string_view, 3>
        failed_stages{};
    bool retryable = false;
};

class ToolOperationState final {
public:
    [[nodiscard]] ToolOperationIdentity Begin(
        uint64_t window_generation,
        std::string_view operation,
        std::string_view stage = {}) noexcept;

    [[nodiscard]] bool UpdateRunning(
        ToolOperationIdentity identity,
        std::string_view stage) noexcept;
    [[nodiscard]] bool IsCurrent(
        ToolOperationIdentity identity)
        const noexcept;
    [[nodiscard]] bool Finish(
        ToolOperationIdentity identity,
        ToolOperationOutcome outcome) noexcept;

    void Set(
        ToolOperationOutcome outcome) noexcept;
    void Reset() noexcept;

    [[nodiscard]] bool Running()
        const noexcept;
    [[nodiscard]]
    const ToolOperationOutcome& Outcome()
        const noexcept;
    [[nodiscard]]
    ToolOperationIdentity ActiveIdentity()
        const noexcept;

private:
    ToolOperationIdentity active_;
    ToolOperationOutcome outcome_;
};

template <typename Completion>
class ToolAsyncMailbox final {
public:
    void BindNotificationWindow(
        HWND hwnd,
        UINT message) noexcept {
        notification_message_.store(
            message,
            std::memory_order_release);
        notification_window_.store(
            hwnd,
            std::memory_order_release);
    }

    void UnbindNotificationWindow(
        HWND hwnd) noexcept {
        HWND expected = hwnd;
        notification_window_
            .compare_exchange_strong(
                expected,
                nullptr,
                std::memory_order_acq_rel);
    }

    [[nodiscard]] HRESULT Post(
        Completion completion) noexcept {
        try {
            const std::scoped_lock lock(
                mutex_);
            pending_.push_back(
                std::move(completion));
        } catch (const std::bad_alloc&) {
            QIQI_LOG_ERROR(
                "Tool async result queue "
                "allocation failed");
            return E_OUTOFMEMORY;
        } catch (
            const std::system_error& error) {
            QIQI_LOG_ERROR(
                "Tool async result queue failed "
                "(error={})",
                error.code().value());
            return E_UNEXPECTED;
        }

        const HWND hwnd =
            notification_window_.load(
                std::memory_order_acquire);
        const UINT message =
            notification_message_.load(
                std::memory_order_acquire);
        if (!hwnd ||
            !::IsWindow(hwnd) ||
            message == 0) {
            return E_HANDLE;
        }
        if (!::PostMessageW(
                hwnd,
                message,
                0,
                0)) {
            const DWORD error =
                ::GetLastError();
            QIQI_LOG_WARN(
                "Tool async result wakeup "
                "failed (error={})",
                error);
            return Win32ErrorToHResult(error);
        }
        return S_OK;
    }

    std::vector<Completion> Take() {
        const std::scoped_lock lock(mutex_);
        std::vector<Completion> ready;
        ready.swap(pending_);
        return ready;
    }

    [[nodiscard]] size_t PendingCount()
        const {
        const std::scoped_lock lock(mutex_);
        return pending_.size();
    }

private:
    mutable std::mutex mutex_;
    std::atomic<HWND> notification_window_{
        nullptr};
    std::atomic<UINT> notification_message_{0};
    std::vector<Completion> pending_;
};

[[nodiscard]] uint64_t
AllocateToolWindowGeneration() noexcept;

[[nodiscard]] constexpr HRESULT
ToolOperationHResult(ULONG error) noexcept {
    if (error == ERROR_SUCCESS) {
        return S_OK;
    }
    const HRESULT as_hresult =
        std::bit_cast<HRESULT>(
            gsl::narrow_cast<uint32_t>(
                error));
    return FAILED(as_hresult)
        ? as_hresult
        : HRESULT_FROM_WIN32(error);
}

[[nodiscard]] std::wstring
FormatToolOperationStatus(
    std::wstring_view operation,
    const ToolOperationOutcome& outcome,
    UiLanguage language);

} // namespace qiqi
