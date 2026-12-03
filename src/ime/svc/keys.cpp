// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/service.h"
#include "common/log/metric.h"

namespace qiqi {

STDMETHODIMP QiQiTextService::OnSetFocus(BOOL fForeground) {
    HandleFocusChanged(fForeground != FALSE, FocusNotificationSource::KeyEvent);
    if (fForeground && !password_context_)  ObserveFocusedPasswordContext();
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnTestKeyDown(
    ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) noexcept {
    if (!pfEaten) return E_INVALIDARG;
    const KeyEvent key = ReadKeyEvent(wParam, lParam);
    HandleTestKeyDown(pic, key, gsl::not_null<BOOL*>(pfEaten));
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnKeyDown(
    ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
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
    engine_.SetMetricOperation(
        metric.OperationId(),
        current_lifecycle_activity_);
    const auto restore_metric_operation =
        gsl::finally([this]() noexcept {
            engine_.SetMetricOperation(
                0, GUID_NULL);
        });
    // Capture before host calls can dispatch a newer keyboard message.
    const KeyEvent key = ReadKeyEvent(wParam, lParam);
    HandleKeyDown(pic, key, gsl::not_null<BOOL*>(pfEaten));
    metric.SetOutcome(
        *pfEaten != FALSE
            ? metrics::Outcome::Success
            : metrics::Outcome::Unhandled);
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnTestKeyUp(
    ITfContext* pic, WPARAM wParam, LPARAM /*lParam*/, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    HandleTestKeyUp(pic, gsl::narrow_cast<uint32_t>(wParam), gsl::not_null<BOOL*>(pfEaten));
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnKeyUp(
    ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    HandleKeyUp(pic, gsl::narrow_cast<uint32_t>(wParam), lParam, gsl::not_null<BOOL*>(pfEaten));
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    HandlePreservedKey(pic, rguid, gsl::not_null<BOOL*>(pfEaten));
    return S_OK;
}

} // namespace qiqi
