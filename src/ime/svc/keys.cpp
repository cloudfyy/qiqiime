// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/service.h"
#include "ime/tsf/editsession.h"
#include "common/log/logger.h"
#include "common/log/metric.h"

#include <array>

namespace qiqi {

namespace {

std::optional<wchar_t> ReadUnicodePacket() noexcept {
    std::array<BYTE, 256> state{};
    if (!::GetKeyboardState(state.data())) {
        QIQI_LOG_CAT_DEBUG(log::Keyword::Input,
            "TouchKeyboardPaging::GetKeyboardState failed (error={})", ::GetLastError());
        return std::nullopt;
    }
    constexpr UINT keep_keyboard_state = 1u << 2;
    std::array<wchar_t, 2> text{};
    const int count = ::ToUnicode(VK_PACKET, 0, state.data(), text.data(),
        gsl::narrow_cast<int>(text.size()), keep_keyboard_state);
    return count == 1 ? std::optional{text.front()} : std::nullopt;
}

} // namespace

std::optional<uint32_t> QiQiTextService::ReadTouchKeyboardPageKey(WPARAM key) const noexcept {
    if (key != VK_PACKET) return std::nullopt;
    const auto packet = unicode_packet_reader_for_test_ ? unicode_packet_reader_for_test_() : ReadUnicodePacket();
    if (packet == L'\xF003') return VK_NEXT;
    if (packet == L'\xF004') return VK_PRIOR;
    return std::nullopt;
}

STDMETHODIMP QiQiTextService::OnSetFocus(BOOL fForeground) {
    return InvokeTsfCallback("QiQiTextService::OnSetFocus", [&] {
        HandleFocusChanged(fForeground != FALSE, FocusNotificationSource::KeyEvent);
        if (fForeground && !password_context_) ObserveFocusedPasswordContext();
        return S_OK;
    });
}

STDMETHODIMP QiQiTextService::OnTestKeyDown(
    ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) noexcept {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return InvokeTsfCallback("QiQiTextService::OnTestKeyDown", [&] {
        if (ReadTouchKeyboardPageKey(wParam)) {
            shift_tap_.Reset();
            *pfEaten = TRUE;
            return S_OK;
        }
        const KeyEvent key = ReadKeyEvent(wParam, lParam);
        HandleTestKeyDown(pic, key, gsl::not_null<BOOL*>(pfEaten));
        return S_OK;
    });
}

STDMETHODIMP QiQiTextService::OnKeyDown(
    ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) noexcept {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    metrics::Scope metric(
        metrics::Metric::KeyCallback,
        service_log_id_,
        (activate_flags_ &
             TF_TMAE_UIELEMENTENABLEDONLY) != 0
            ? metrics::Mode::Uiless
            : metrics::Mode::Popup,
        metrics::Source::KeyEvent);
    metric.SetActivity(
        current_lifecycle_activity_);
    const auto previous_operation = engine_.MetricOperationId();
    const auto previous_activity = engine_.MetricActivityId();
    engine_.SetMetricOperation(
        metric.OperationId(),
        current_lifecycle_activity_);
    const auto restore_metric_operation =
        gsl::finally([this, previous_operation, previous_activity]() noexcept {
            engine_.SetMetricOperation(previous_operation, previous_activity);
        });
    const HRESULT result = InvokeTsfCallback("QiQiTextService::OnKeyDown", [&] {
        if (const auto page_key = ReadTouchKeyboardPageKey(wParam)) {
            shift_tap_.Reset();
            *pfEaten = TRUE;
            const bool next = *page_key == VK_NEXT;
            const bool handled = TurnCandidatePage(pic, next);
            QIQI_LOG_CAT_DEBUG(log::Keyword::Input,
                "TouchKeyboardPaging(service={}, direction={}, handled={})",
                service_log_id_, next ? "next" : "previous", handled);
        } else {
            // Capture before host calls can dispatch a newer keyboard message.
            const KeyEvent key = ReadKeyEvent(wParam, lParam);
            HandleKeyDown(pic, key, gsl::not_null<BOOL*>(pfEaten));
        }
        return S_OK;
    });
    if (FAILED(result)) {
        metric.SetOutcome(metrics::Outcome::Failure, metrics::ErrorDomain::HResult,
            gsl::narrow_cast<uint32_t>(result));
        return result;
    }
    metric.SetOutcome(
        *pfEaten != FALSE
            ? metrics::Outcome::Success
            : metrics::Outcome::Unhandled);
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnTestKeyUp(
    ITfContext* pic, WPARAM wParam, LPARAM /*lParam*/, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    if (ReadTouchKeyboardPageKey(wParam)) {
        *pfEaten = TRUE;
        return S_OK;
    }
    *pfEaten = FALSE;
    return InvokeTsfCallback("QiQiTextService::OnTestKeyUp", [&] {
        HandleTestKeyUp(pic, gsl::narrow_cast<uint32_t>(wParam), gsl::not_null<BOOL*>(pfEaten));
        return S_OK;
    });
}

STDMETHODIMP QiQiTextService::OnKeyUp(
    ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    if (ReadTouchKeyboardPageKey(wParam)) {
        *pfEaten = TRUE;
        return S_OK;
    }
    *pfEaten = FALSE;
    return InvokeTsfCallback("QiQiTextService::OnKeyUp", [&] {
        HandleKeyUp(pic, gsl::narrow_cast<uint32_t>(wParam), lParam, gsl::not_null<BOOL*>(pfEaten));
        return S_OK;
    });
}

STDMETHODIMP QiQiTextService::OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return InvokeTsfCallback("QiQiTextService::OnPreservedKey", [&] {
        HandlePreservedKey(pic, rguid, gsl::not_null<BOOL*>(pfEaten));
        return S_OK;
    });
}

} // namespace qiqi
