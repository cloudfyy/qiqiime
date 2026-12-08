// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/candinputpane.h"
#include "common/log/logger.h"
#include "common/support/comobj.h"

#include <algorithm>
#include <gsl/gsl>
#include <new>
#include <utility>

namespace qiqi {

struct CandidateInputPaneObserver::State final {
    std::optional<RECT> location;
    HWND notification_window = nullptr;
    bool connected = false;
    bool notification_pending = false;
    HRESULT notification_result = S_OK;

    auto Lock() const noexcept {
        ::AcquireSRWLockExclusive(&lock_);
        return gsl::finally([this]() noexcept { ::ReleaseSRWLockExclusive(&lock_); });
    }

private:
    mutable SRWLOCK lock_ = SRWLOCK_INIT;
};

class CandidateInputPaneObserver::Handler final
    : public ComObjectBase<Handler, IFrameworkInputPaneHandler> {
public:
    explicit Handler(std::shared_ptr<State> state) noexcept
        : state_(std::move(state)) {}

    STDMETHODIMP Showing(RECT* location, BOOL) noexcept override {
        if (!location) {
            std::ignore = log::CheckHResult(E_POINTER, "CandidateInputPane::Showing location");
            return E_POINTER;
        }
        return CandidateInputPaneObserver::StoreStateLocation(
            state_.get(), std::optional<RECT>{*location}, true);
    }

    STDMETHODIMP Hiding(BOOL) noexcept override {
        return CandidateInputPaneObserver::StoreStateLocation(state_.get(), std::nullopt, true);
    }

private:
    ~Handler() noexcept = default;
    friend ComObjectBase;

    std::shared_ptr<State> state_;
};

HRESULT CandidateInputPaneObserver::EnsureStateAndHandler() noexcept {
    if (!state_) {
        try {
            state_ = std::make_shared<State>();
        } catch (const std::bad_alloc&) {
            std::ignore = log::CheckHResult(
                E_OUTOFMEMORY, "CandidateInputPane::EnsureStateAndHandler state");
            return E_OUTOFMEMORY;
        }
    }
    if (!handler_) {
        IFrameworkInputPaneHandler* raw = nullptr;
        const HRESULT created = CreateComObjectToOut<Handler>(&raw, state_);
        if (FAILED(created)) {
            std::ignore = log::CheckHResult(
                created, "CandidateInputPane::EnsureStateAndHandler handler");
            return created;
        }
        handler_.Attach(raw);
    }
    const auto lock = state_->Lock();
    state_->notification_window = notification_window_;
    return S_OK;
}

HRESULT CandidateInputPaneObserver::EnsureProvider() noexcept {
    if (provider_override_) {
        provider_ = provider_override_;
        create_result_ = S_OK;
        return S_OK;
    }
    if (provider_) {
        create_result_ = S_OK;
        return S_OK;
    }
    [[gsl::suppress("f.6")]]
    create_result_ = ::CoCreateInstance(
        CLSID_FrameworkInputPane, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(provider_.ReleaseAndGetAddressOf()));
    std::ignore = log::CheckHResult(create_result_, "CandidateInputPane::CoCreateInstance", log::Level::debug);
    return create_result_;
}

CandidateInputPaneObserver::~CandidateInputPaneObserver() noexcept {
    std::ignore = Unbind();
}

HRESULT CandidateInputPaneObserver::BindHost(HWND host) noexcept {
    if (!host) {
        return S_FALSE;
    }
    if (!::IsWindow(host)) {
        QIQI_LOG_DEBUG(
            "CandidateInputPane::BindHost skipped an invalid host window");
        return S_FALSE;
    }
    bool connected = false;
    if (state_) {
        const auto lock = state_->Lock();
        connected = state_->connected;
    }
    if (host_ == host && bound_ && connected) {
        return S_OK;
    }
    const HRESULT unbound = Unbind();
    if (FAILED(unbound)) return unbound;
    HRESULT result = EnsureProvider();
    if (FAILED(result)) return result;
    result = EnsureStateAndHandler();
    if (FAILED(result)) return result;
    DWORD cookie = 0;
    [[gsl::suppress("f.6")]]
    advise_result_ = provider_->AdviseWithHWND(host, handler_.Get(), &cookie);
    if (FAILED(advise_result_)) {
        std::ignore = log::CheckHResult(advise_result_, "CandidateInputPane::AdviseWithHWND", log::Level::debug);
        [[gsl::suppress("f.6")]]
        handler_.Reset();
        return advise_result_;
    }
    host_ = host;
    cookie_ = cookie;
    bound_ = true;
    {
        const auto lock = state_->Lock();
        state_->connected = true;
        state_->notification_window = notification_window_;
    }
    return RefreshLocation();
}

HRESULT CandidateInputPaneObserver::Unbind() noexcept {
    if (state_) {
        const auto lock = state_->Lock();
        state_->connected = false;
        state_->location.reset();
        state_->notification_pending = false;
    }
    if (!provider_ || !bound_) {
        host_ = nullptr;
        cookie_ = 0;
        bound_ = false;
        unadvise_result_ = S_OK;
        [[gsl::suppress("f.6")]]
        handler_.Reset();
        return S_OK;
    }
    [[gsl::suppress("f.6")]]
    unadvise_result_ = provider_->Unadvise(cookie_);
    if (FAILED(unadvise_result_)) {
        std::ignore = log::CheckHResult(unadvise_result_, "CandidateInputPane::Unadvise");
        return unadvise_result_;
    }
    host_ = nullptr;
    cookie_ = 0;
    bound_ = false;
    [[gsl::suppress("f.6")]]
    handler_.Reset();
    return S_OK;
}

HRESULT CandidateInputPaneObserver::StoreStateLocation(
    State* state,
    const std::optional<RECT>& location,
    bool notify) noexcept {
    if (!state) {
        constexpr HRESULT result = HRESULT_FROM_WIN32(ERROR_NOT_READY);
        std::ignore = log::CheckHResult(result, "CandidateInputPane::StoreStateLocation state");
        return result;
    }
    if (location && (location->right < location->left || location->bottom < location->top)) {
        constexpr HRESULT result = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        if (state) {
            const auto lock = state->Lock();
            state->notification_result = result;
        }
        std::ignore = log::CheckHResult(result, "CandidateInputPane::InvalidLocation");
        return result;
    }
    HWND notification = nullptr;
    {
        const auto lock = state->Lock();
        if (!state->connected) return S_OK;
        if (!location || location->right == location->left || location->bottom == location->top) {
            state->location.reset();
        } else {
            state->location = *location;
        }
        state->notification_result = S_OK;
        if (notify && state->notification_window && !state->notification_pending) {
            state->notification_pending = true;
            notification = state->notification_window;
        }
    }
    if (!notification) return S_OK;
    if (::PostMessageW(notification, kCandidateInputPaneChangedMessage, 0, 0)) return S_OK;
    {
        const auto lock = state->Lock();
        state->notification_pending = false;
    }
    const HRESULT result = LastErrorToHResult();
    {
        const auto lock = state->Lock();
        state->notification_result = result;
    }
    std::ignore = log::CheckHResult(result, "CandidateInputPane::PostNotification");
    return S_OK;
}

HRESULT CandidateInputPaneObserver::RefreshLocation() noexcept {
    if (!provider_ || !bound_) return S_FALSE;
    RECT location{};
    [[gsl::suppress("f.6")]]
    location_result_ = provider_->Location(&location);
    if (FAILED(location_result_)) {
        std::ignore = log::CheckHResult(location_result_, "CandidateInputPane::Location", log::Level::debug);
        return location_result_;
    }
    const HRESULT stored = StoreStateLocation(
        state_.get(), std::optional<RECT>{location}, false);
    if (FAILED(stored)) {
        location_result_ = stored;
        std::ignore = log::CheckHResult(stored, "CandidateInputPane::LocationResult");
    }
    return location_result_;
}

void CandidateInputPaneObserver::SetNotificationWindow(HWND window) noexcept {
    notification_window_ = window;
    if (!state_) return;
    const auto lock = state_->Lock();
    state_->notification_window = window;
    if (!window) state_->notification_pending = false;
}

bool CandidateInputPaneObserver::ConsumeNotification() noexcept {
    if (!state_) return false;
    const auto lock = state_->Lock();
    return std::exchange(state_->notification_pending, false);
}

CandidateInputPaneSnapshot CandidateInputPaneObserver::Snapshot() const noexcept {
    CandidateInputPaneSnapshot snapshot{
        .create_result = create_result_,
        .advise_result = advise_result_,
        .location_result = location_result_,
        .unadvise_result = unadvise_result_,
        .bound = host_ != nullptr && bound_};
    if (state_) {
            const auto lock = state_->Lock();
        snapshot.occlusion = state_->location;
        snapshot.bound = state_->connected;
        snapshot.notification_result = state_->notification_result;
    }
    return snapshot;
}

void CandidateInputPaneObserver::SetProviderForTest(
    Microsoft::WRL::ComPtr<IFrameworkInputPane> provider) noexcept {
    std::ignore = Unbind();
    [[gsl::suppress("f.6")]]
    provider_.Reset();
    provider_override_ = std::move(provider);
    create_result_ = provider_override_ ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_READY);
    advise_result_ = HRESULT_FROM_WIN32(ERROR_NOT_READY);
    location_result_ = HRESULT_FROM_WIN32(ERROR_NOT_READY);
}

} // namespace qiqi
