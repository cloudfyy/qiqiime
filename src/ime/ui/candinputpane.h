// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <shobjidl.h>
#include <wrl/client.h>
#include <memory>
#include <optional>

namespace qiqi {

inline constexpr UINT kCandidateInputPaneChangedMessage = WM_APP + 0x3f;

struct CandidateInputPaneSnapshot final {
    std::optional<RECT> occlusion;
    HRESULT create_result = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    HRESULT advise_result = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    HRESULT location_result = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    HRESULT unadvise_result = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    HRESULT notification_result = S_OK;
    bool bound = false;
};

class CandidateInputPaneObserver final {
public:
    CandidateInputPaneObserver() noexcept = default;
    ~CandidateInputPaneObserver() noexcept;
    CandidateInputPaneObserver(const CandidateInputPaneObserver&) = delete;
    CandidateInputPaneObserver& operator=(const CandidateInputPaneObserver&) = delete;
    CandidateInputPaneObserver(CandidateInputPaneObserver&&) = delete;
    CandidateInputPaneObserver& operator=(CandidateInputPaneObserver&&) = delete;

    HRESULT BindHost(HWND host) noexcept;
    HRESULT Unbind() noexcept;
    HRESULT RefreshLocation() noexcept;
    void SetNotificationWindow(HWND window) noexcept;
    bool ConsumeNotification() noexcept;
    CandidateInputPaneSnapshot Snapshot() const noexcept;
    void SetProviderForTest(
        Microsoft::WRL::ComPtr<IFrameworkInputPane> provider) noexcept;

private:
    struct State;
    class Handler;

    HRESULT EnsureStateAndHandler() noexcept;
    HRESULT EnsureProvider() noexcept;
    static HRESULT StoreStateLocation(
        const std::shared_ptr<State>& state, const std::optional<RECT>& location, bool notify) noexcept;

    std::shared_ptr<State> state_;
    Microsoft::WRL::ComPtr<IFrameworkInputPaneHandler> handler_;
    Microsoft::WRL::ComPtr<IFrameworkInputPane> provider_;
    Microsoft::WRL::ComPtr<IFrameworkInputPane> provider_override_;
    HWND host_ = nullptr;
    HWND notification_window_ = nullptr;
    DWORD cookie_ = 0;
    bool bound_ = false;
    HRESULT create_result_ = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    HRESULT advise_result_ = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    HRESULT location_result_ = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    HRESULT unadvise_result_ = HRESULT_FROM_WIN32(ERROR_NOT_READY);
};

} // namespace qiqi
