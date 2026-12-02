// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/settings/internal.h"

#include <atomic>
#include <system_error>

namespace qiqi::settings_detail {
namespace {

std::atomic<uint64_t> next_window_generation{1};
std::atomic<uint64_t> next_operation_id{1};

} // namespace

uint64_t AllocateSettingsWindowGeneration() noexcept {
    return next_window_generation.fetch_add(1, std::memory_order_relaxed);
}

SettingsAsyncIdentity BeginSettingsAsyncOperation(
    DialogContext& context,
    SettingsAsyncOperationKind kind) noexcept {
    if (context.transfer_in_progress || !context.async_mailbox) {
        return {};
    }
    context.transfer_in_progress = true;
    context.active_operation_kind = kind;
    context.active_operation_id =
        next_operation_id.fetch_add(1, std::memory_order_relaxed);
    return {
        context.window_generation,
        context.active_operation_id};
}

bool IsCurrentSettingsAsyncOperation(
    const DialogContext& context,
    SettingsAsyncIdentity identity) noexcept {
    return context.transfer_in_progress &&
        identity.window_generation == context.window_generation &&
        identity.operation_id != 0 &&
        identity.operation_id == context.active_operation_id;
}

bool FinishSettingsAsyncOperation(
    DialogContext& context,
    SettingsAsyncIdentity identity) noexcept {
    if (!IsCurrentSettingsAsyncOperation(context, identity)) {
        return false;
    }
    context.transfer_in_progress = false;
    context.active_operation_id = 0;
    return true;
}

HRESULT PostSettingsAsyncCompletion(
    const std::shared_ptr<SettingsAsyncMailbox>& mailbox,
    SettingsAsyncCompletion completion) noexcept {
    if (!mailbox) {
        return E_POINTER;
    }
    const HWND notification_window =
        mailbox->NotificationWindow();
    if (!notification_window) {
        return E_HANDLE;
    }
    try {
        mailbox->Push(std::move(completion));
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR("Settings async result queue allocation failed");
        return E_OUTOFMEMORY;
    } catch (const std::system_error& error) {
        QIQI_LOG_ERROR(
            "Settings async result queue synchronization failed (error={})",
            error.code().value());
        return E_UNEXPECTED;
    }
    if (!::PostMessageW(
            notification_window,
            kSettingsAsyncOperationMessage,
            0,
            0)) {
        const DWORD error = ::GetLastError();
        QIQI_LOG_WARN(
            "Settings async result wakeup failed (error={})",
            error);
        return HRESULT_FROM_WIN32(error);
    }
    return S_OK;
}

} // namespace qiqi::settings_detail
