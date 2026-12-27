// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/candobj.h"
#include "common/config/config.h"
#include "common/log/logger.h"
#include <gsl/gsl>
#include <dwmapi.h>
#include <string_view>
#include <utility>

namespace qiqi {
namespace {
constexpr UINT kCandidateInputPaneRefreshMessage = WM_APP + 0x3f;
constexpr UINT_PTR kCandidateInputPaneTimer = 1;
constexpr UINT kCandidateInputPanePollMs = 150;

struct NonClientDcTraits : WindowDcGuardTraits {
    static HDC Acquire(HWND window) noexcept { return ::GetWindowDC(window); }
};

DWORD WindowProcessId(HWND window) noexcept {
    DWORD process = 0;
    return window && ::GetWindowThreadProcessId(window, &process) != 0 ? process : 0;
}

std::string_view WindowProcessScope(HWND window, DWORD current_process) noexcept {
    if (!window) return "none";
    const DWORD process = WindowProcessId(window);
    if (process == 0) return "unknown";
    return process == current_process ? "current-process" : "other-process";
}

bool CanRetryWithContextOwner(HWND context, HWND root) noexcept {
    if (!context || context == root) return false;
    const DWORD process = ::GetCurrentProcessId();
    const DWORD root_process = WindowProcessId(root);
    return root_process != 0 && root_process != process &&
        WindowProcessId(context) == process && ::GetAncestor(context, GA_ROOT) == root;
}

void UnbindCandidateWindow(HWND hwnd) noexcept {
    const ScopedLastErrorRestore preserve_error;
    ::SetLastError(ERROR_SUCCESS);
    if (::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0) == 0) {
        const DWORD error = ::GetLastError();
        if (error != ERROR_SUCCESS) {
            QIQI_LOG_WARN("CandidateUI: clearing popup user data failed (error={})", error);
        }
    }
}
} // namespace

STDMETHODIMP_(ULONG) CandidateUI::Release() noexcept {
    return ReleaseWithFinalCleanup([this]() noexcept {
        if (!DestroyPopupWindow() && hwnd_) {
            // Even if native destruction failed, don't leave a window bound to
            // this object or run the ScopedWindow fallback at refcount zero.
            UnbindCandidateWindow(hwnd_.Get());
            hwnd_.Reset();
        }
    });
}

STDMETHODIMP CandidateUI::Show(BOOL bShow) noexcept {
    const ComPtr<CandidateUI> keep_alive(this);
    const bool blocked =
        bShow && (!presentation_enabled_ || destroying_window_ ||
                  searchbox_integration_);
    show_requested_ = bShow && !blocked;
    is_shown_ = FALSE;
    if (!show_requested_) {
        StopInputPaneTracking();
        HideEmojiTabTooltip();
        if (hwnd_) {
            CloseAccessibilityMenu();
            ::ShowWindow(hwnd_.Get(), SW_HIDE);
        }
        return blocked ? S_FALSE : S_OK;
    }
    if (!EnsurePopupWindow() || !show_requested_ || !presentation_enabled_ || destroying_window_) return S_FALSE;
    StartInputPaneTracking();
    if (!has_unobstructed_layout_ || input_pane_tracking_ == InputPaneTracking::Initial) {
        if (::IsWindowVisible(hwnd_.Get())) ::ShowWindow(hwnd_.Get(), SW_HIDE);
        return S_FALSE;
    }
    is_shown_ = TRUE;
    if (!::IsWindowVisible(hwnd_.Get())) {
        ::ShowWindow(hwnd_.Get(), SW_SHOWNOACTIVATE);
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
    LogPopupVisibility();
    if (!accessibility_open_announced_) {
        accessibility_open_announced_ = true;
        std::ignore = RaiseAccessibilityEvent(UIA_MenuOpenedEventId);
        if (AccessibleCandidateCount() > 0) {
            std::ignore = RaiseAccessibilityEvent(
                UIA_SelectionItem_ElementSelectedEventId, SelectedPageIndex());
        }
    }
    return S_OK;
}

STDMETHODIMP CandidateUI::IsShown(BOOL* pbShow) noexcept {
    if (!pbShow) {
        return E_INVALIDARG;
    }
    *pbShow = is_shown_;
    return S_OK;
}

bool CandidateUI::HasPopupForLayoutRefresh() const noexcept {
    return hwnd_ && show_requested_ && presentation_enabled_ && !destroying_window_ &&
        (input_pane_tracking_ == InputPaneTracking::Initial || ::IsWindowVisible(hwnd_.Get()));
}

void CandidateUI::SetPresentationEnabled(bool enabled) noexcept {
    presentation_enabled_ = enabled;
    if (!enabled) {
        StopInputPaneTracking();
        HideEmojiTabTooltip();
    }
}

void CandidateUI::StartInputPaneTracking() noexcept {
    if (!popup_owner_ || input_pane_tracking_ != InputPaneTracking::Idle) return;
    input_pane_.AllowProviderCreationRetry();
    const HWND window = hwnd_.Get();
    input_pane_timer_active_ = ::SetTimer(window, kCandidateInputPaneTimer, kCandidateInputPanePollMs, nullptr) != 0;
    if (!input_pane_timer_active_) {
        QIQI_LOG_CAT_WARN(log::Keyword::UI, "CandidateInputPane::SetTimer failed (error={})", ::GetLastError());
    }
    // Sample before showing the owned popup, outside synchronous TSF callbacks.
    const bool posted = ::PostMessageW(window, kCandidateInputPaneRefreshMessage, 0, 0) != FALSE;
    if (!posted) {
        QIQI_LOG_CAT_WARN(log::Keyword::UI, "CandidateInputPane::PostMessage failed (error={})", ::GetLastError());
    }
    input_pane_tracking_ = posted || input_pane_timer_active_ ? InputPaneTracking::Initial : InputPaneTracking::Active;
}

void CandidateUI::StopInputPaneTracking() noexcept {
    if (input_pane_tracking_ == InputPaneTracking::Idle) return;
    input_pane_tracking_ = InputPaneTracking::Idle;
    ++input_pane_epoch_;
    input_pane_occlusion_.reset();
    if (std::exchange(input_pane_timer_active_, false) && !::KillTimer(hwnd_.Get(), kCandidateInputPaneTimer)) {
        QIQI_LOG_CAT_WARN(log::Keyword::UI, "CandidateInputPane::KillTimer failed (error={})", ::GetLastError());
    }
}

void CandidateUI::RefreshInputPaneLayout(const std::remove_pointer_t<HWND>* window) {
    if (input_pane_tracking_ == InputPaneTracking::Idle || hwnd_.Get() != window ||
        !::IsWindow(popup_owner_) || std::exchange(input_pane_read_in_progress_, true)) return;
    const auto finish = gsl::finally([this]() noexcept { input_pane_read_in_progress_ = false; });
    const uint64_t epoch = input_pane_epoch_;
    std::optional<RECT> occlusion;
    const HRESULT result = input_pane_.ReadOcclusion(occlusion);
    // Reading the COM provider can reenter presentation or replace its HWND.
    if (epoch != input_pane_epoch_ || hwnd_.Get() != window || !::IsWindow(popup_owner_)) return;
    const bool initial = std::exchange(input_pane_tracking_, InputPaneTracking::Active) == InputPaneTracking::Initial;
    const bool changed = result == S_OK && (occlusion.has_value() != input_pane_occlusion_.has_value() ||
        (occlusion && input_pane_occlusion_ && !::EqualRect(&*occlusion, &*input_pane_occlusion_)));
    if (changed) input_pane_occlusion_ = occlusion;
    if (initial || changed) {
        QIQI_LOG_CAT_DEBUG(log::Keyword::UI,
            "CandidateInputPane(stage=sample, initial={}, hr=0x{:08x}, has_occlusion={})",
            initial, gsl::narrow_cast<unsigned int>(result), input_pane_occlusion_.has_value());
        RefreshPopupLayout();
    }
}

void CandidateUI::MoveWindowTo(
    const RECT& text_rect, HWND host_window, bool require_owned_window) {
    const ComPtr<CandidateUI> keep_alive(this);
    const HWND owner = (host_window && ::IsWindow(host_window))
        ? ::GetAncestor(host_window, GA_ROOT)
        : nullptr;
    const bool root_changed = owner != popup_owner_;
    const bool context_changed = require_owned_window && host_window != popup_context_window_;
    if ((root_changed || context_changed) && log::ShouldLog(log::Level::debug, log::Keyword::UI)) {
        const DWORD process = ::GetCurrentProcessId();
        QIQI_LOG_CAT_DEBUG(log::Keyword::UI,
            "CandidateOwner(stage=resolve, host_scope={}, root_scope={}, same_window={})",
            WindowProcessScope(host_window, process), WindowProcessScope(owner, process), host_window == owner);
    }
    if (require_owned_window && (!host_window || !::IsWindow(host_window) || !owner || !::IsWindow(owner))) {
        QIQI_LOG_WARN(
            "CandidateUI::MoveWindowTo owner unavailable (require_owned={}, host_valid={}, root_valid={}); presentation deferred",
            require_owned_window, host_window && ::IsWindow(host_window), owner && ::IsWindow(owner));
    }
    require_owned_window_ = require_owned_window;
    if (require_owned_window && (!owner || !::IsWindow(owner))) {
        const bool retry = show_requested_;
        if (hwnd_) {
            std::ignore = ::ShowWindow(hwnd_.Get(), SW_HIDE);
        }
        is_shown_ = FALSE;
        if (DestroyPopupWindow()) {
            show_requested_ = retry;
        }
        popup_owner_ = nullptr;
        popup_context_window_ = nullptr;
        text_rect_ = text_rect;
        RefreshPopupLayout();
        return;
    }
    if (hwnd_ && (root_changed || (context_changed && ::GetWindow(hwnd_.Get(), GW_OWNER) != popup_owner_))) {
        // Establish the host relationship at creation, including for immersive hosts.
        const bool retry = show_requested_;
        if (!DestroyPopupWindow()) return;
        show_requested_ = retry;
    }
    popup_owner_ = owner;
    popup_context_window_ = require_owned_window ? host_window : nullptr;
    text_rect_ = text_rect;
    RefreshPopupLayout();
    if (show_requested_ && !is_shown_) {
        std::ignore = Show(TRUE);
    }
}


bool CandidateUI::EnsurePopupWindow() noexcept {
    if (!presentation_enabled_ || destroying_window_) return false;
    if (hwnd_ && ::IsWindow(hwnd_.Get())) {
        if (require_owned_window_ && (!popup_owner_ || !::IsWindow(popup_owner_))) {
            QIQI_LOG_WARN(
                "CandidateUI::EnsurePopupWindow existing popup owner is invalid; presentation deferred");
            return false;
        }
        return true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_IME;
    wc.lpfnWndProc = &CandidateUI::WndProc;
    wc.hInstance = instance_;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kCandidateWndClass;
    ::RegisterClassExW(&wc);

    if (!popup_owner_ && require_owned_window_) {
        QIQI_LOG_WARN("CandidateUI::EnsurePopupWindow owner missing; presentation deferred");
        return false;
    }
    if (popup_owner_ && !::IsWindow(popup_owner_)) {
        QIQI_LOG_WARN(
            "CandidateUI::EnsurePopupWindow owner became invalid before creation; presentation deferred");
        return false;
    }
    const auto create_popup = [this](HWND owner) noexcept {
        ::SetLastError(ERROR_SUCCESS);
        const HWND window = ::CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kCandidateWndClass,
            L"",
            WS_POPUP | (content_height_ > popup_height_ ? WS_VSCROLL : 0),
            popup_pos_.x, popup_pos_.y, popup_width_, popup_height_,
            owner, nullptr, instance_, this);
        const DWORD error = window ? ERROR_SUCCESS : ::GetLastError();
        hwnd_.Reset(window);
        return error;
    };

    const HWND root = popup_owner_;
    const auto context = popup_context_window_;
    const DWORD create_error = create_popup(root);
    const bool retry_denied_owner =
        !hwnd_ &&
        detail::ShouldRetryCandidatePopupWithoutOwner(
            IsProcessAppContainer(), require_owned_window_,
            root != nullptr, create_error);
    HWND requested_owner = root;
    if (retry_denied_owner && CanRetryWithContextOwner(context, root)) {
        const DWORD context_error = create_popup(context);
        if (hwnd_) requested_owner = context;
        QIQI_LOG_CTX(hwnd_ ? log::Level::debug : log::Level::warn, (log::LogContext{log::Keyword::UI}),
            "CandidateOwner(stage=context-retry, created={}, root_error={}, error={})",
            hwnd_.IsValid(), create_error, context_error);
    }
    const bool ownerless_retry = retry_denied_owner && !hwnd_;
    if (ownerless_retry) {
        const DWORD ownerless_error = create_popup(nullptr);
        if (hwnd_) {
            QIQI_LOG_WARN(
                "CandidateUI::EnsurePopupWindow owned CreateWindowExW failed (error={}); ownerless AppContainer fallback succeeded",
                create_error);
        } else {
            QIQI_LOG_ERROR(
                "CandidateUI::EnsurePopupWindow owned and ownerless CreateWindowExW failed (owned_error={}, ownerless_error={})",
                create_error, ownerless_error);
        }
    }

    if (!hwnd_) {
        if (!ownerless_retry) {
            QIQI_LOG_ERROR(
                "CandidateUI::EnsurePopupWindow CreateWindowExW failed (error={})",
                create_error);
        }
    } else {
        if (log::ShouldLog(log::Level::debug, log::Keyword::UI)) {
            const auto* const actual = ::GetWindow(hwnd_.Get(), GW_OWNER);
            QIQI_LOG_CAT_DEBUG(log::Keyword::UI,
                "CandidateOwner(stage=created, requested={}, actual={}, matches_request={}, ownerless_retry={}, first_error={})",
                requested_owner != nullptr, actual != nullptr, actual == requested_owner, ownerless_retry, create_error);
        }
        ApplyDisplayThemeToWindow(hwnd_.Get(), appearance_);
        UpdateScrollBar();
        QIQI_LOG_DEBUG("CandidateUI popup window created (pos=({}, {}), size={}x{}, dpi={})",
                       popup_pos_.x, popup_pos_.y, popup_width_, popup_height_, dpi_);
    }
    return hwnd_.IsValid();
}

void CandidateUI::NotifyPopupWindowState(HWND window, bool destroyed) noexcept {
    DWORD event = EVENT_OBJECT_IME_HIDE;
    if (destroyed || !::IsWindowVisible(window)) {
        if (!announced_popup_rect_) return;
        announced_popup_rect_.reset();
    } else {
        RECT rect{};
        if (!::GetWindowRect(window, &rect)) {
            QIQI_LOG_ERROR("CandidateUI::NotifyPopupWindowState GetWindowRect failed (error={})",
                           ::GetLastError());
            return;
        }
        if (!announced_popup_rect_) {
            event = EVENT_OBJECT_IME_SHOW;
        } else if (!::EqualRect(&rect, &*announced_popup_rect_)) {
            event = EVENT_OBJECT_IME_CHANGE;
        } else {
            return;
        }
        announced_popup_rect_ = rect;
    }
    // In-context WinEvent clients may reenter before NotifyWinEvent returns.
    QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "CandidateImeEvent(event=0x{:04x}, object={}, child={})",
                       event, OBJID_CLIENT, CHILDID_SELF);
    ::NotifyWinEvent(event, window, OBJID_CLIENT, CHILDID_SELF);
}

void CandidateUI::LogPopupVisibility() const noexcept {
    if (!log::ShouldLog(log::Level::debug) || !hwnd_) return;
    WINDOWINFO info{};
    info.cbSize = sizeof(info);
    if (!::GetWindowInfo(hwnd_.Get(), &info)) {
        QIQI_LOG_ERROR("CandidateUI::LogPopupVisibility GetWindowInfo failed (error={})", ::GetLastError());
        return;
    }
    DWORD cloaked = 0;
    const HRESULT cloak_hr = ::DwmGetWindowAttribute(hwnd_.Get(), DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    std::ignore = log::CheckHResult(cloak_hr, "CandidateUI::DwmGetWindowAttribute(DWMWA_CLOAKED)", log::Level::debug);
    QIQI_LOG_DEBUG("CandidateVisibility(visible={}, topmost={}, has_owner={}, cloaked={}, cloak_hr=0x{:08x}, rect=({}, {}, {}, {}))",
                   ::IsWindowVisible(hwnd_.Get()) != FALSE, (info.dwExStyle & WS_EX_TOPMOST) != 0,
                   ::GetWindow(hwnd_.Get(), GW_OWNER) != nullptr,
                   SUCCEEDED(cloak_hr) ? gsl::narrow_cast<int>(cloaked) : -1,
                   gsl::narrow_cast<unsigned int>(cloak_hr),
                   info.rcWindow.left, info.rcWindow.top, info.rcWindow.right, info.rcWindow.bottom);
}

void CandidateUI::CloseAccessibilityMenu() noexcept {
    if (std::exchange(accessibility_open_announced_, false)) {
        std::ignore = RaiseAccessibilityEvent(UIA_MenuClosedEventId);
    }
}

void CandidateUI::DisconnectAccessibilityProvider() noexcept {
    if (accessibility_provider_needs_disconnect_ &&
        log::CheckHResult(::UiaDisconnectProvider(this),
                          "CandidateUI::UiaDisconnectProvider")) {
        accessibility_provider_needs_disconnect_ = false;
    }
}

bool CandidateUI::DestroyPopupWindow() noexcept {
    if (destroying_window_) return true;
    if (!CheckWindowOwnerThread(hwnd_.Get(), "CandidateUI::DestroyPopupWindow") ||
        !CheckWindowOwnerThread(
            emoji_tooltip_.Get(), "CandidateUI::DestroyEmojiTooltipWindow")) return false;
    const ComPtr<CandidateUI> keep_alive(this);
    destroying_window_ = true;
    const auto finish = gsl::finally([this]() noexcept { destroying_window_ = false; });
    StopInputPaneTracking();
    CloseAccessibilityMenu();
    is_shown_ = FALSE;
    show_requested_ = false;
    DisconnectAccessibilityProvider();
    HideEmojiTabTooltip();
    const bool tooltip_destroyed =
        DestroyWindowOnOwnerThread(emoji_tooltip_, "CandidateUI::DestroyEmojiTooltipWindow");
    const bool popup_destroyed =
        DestroyWindowOnOwnerThread(hwnd_, "CandidateUI::DestroyPopupWindow");
    emoji_mouse_tracking_ = false;
    return tooltip_destroyed && popup_destroyed;
}

bool CandidateUI::EnsureEmojiTabTooltip() noexcept {
    if (emoji_tooltip_ && ::IsWindow(emoji_tooltip_.Get())) {
        return true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &CandidateUI::EmojiTooltipWndProc;
    wc.hInstance = instance_;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kEmojiTooltipWndClass;
    ::RegisterClassExW(&wc);

    emoji_tooltip_.Reset(::CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kEmojiTooltipWndClass,
        nullptr,
        WS_POPUP,
        0,
        0,
        0,
        0,
        hwnd_.Get(),
        nullptr,
        instance_,
        this));
    if (!emoji_tooltip_) {
        QIQI_LOG_ERROR("CandidateUI::CreateWindowExW(emoji-tooltip) failed (error={})",
            ::GetLastError());
        return false;
    }
    return true;
}

void CandidateUI::HideEmojiTabTooltip() noexcept {
    if (emoji_tooltip_ && ::IsWindow(emoji_tooltip_.Get())) {
        ::ShowWindow(emoji_tooltip_.Get(), SW_HIDE);
    }
    hovered_emoji_tab_ = SIZE_MAX;
    emoji_tooltip_text_.clear();
}

void CandidateUI::UpdateEmojiTabTooltip(POINT pt) {
    if (!emoji_search_ || !is_shown_ || !hwnd_) {
        HideEmojiTabTooltip();
        return;
    }
    if (!emoji_mouse_tracking_) {
        TRACKMOUSEEVENT tracking{
            .cbSize = sizeof(tracking),
            .dwFlags = TME_LEAVE,
            .hwndTrack = hwnd_.Get(),
        };
        emoji_mouse_tracking_ = ::TrackMouseEvent(&tracking) != FALSE;
        if (!emoji_mouse_tracking_) {
            QIQI_LOG_WARN("CandidateUI::TrackMouseEvent(emoji-tooltip) failed (error={})",
                ::GetLastError());
        }
    }
    std::optional<size_t> hovered;
    for (size_t index = 0; index < emoji_tab_rects_.size(); ++index) {
        if (::PtInRect(&gsl::at(emoji_tab_rects_, index), pt)) {
            hovered = index;
            break;
        }
    }
    if (!hovered) {
        HideEmojiTabTooltip();
        return;
    }
    if (hovered_emoji_tab_ == *hovered) return;
    hovered_emoji_tab_ = *hovered;
    emoji_tooltip_text_.assign(EmojiTabName(*hovered));
    const RECT tab = gsl::at(emoji_tab_rects_, *hovered);
    if (!EnsureEmojiTabTooltip()) {
        hovered_emoji_tab_ = SIZE_MAX;
        emoji_tooltip_text_.clear();
        return;
    }
    POINT position{
        tab.left,
        tab.bottom + ScaleByDpi(4),
    };
    if (!::ClientToScreen(hwnd_.Get(), &position)) {
        QIQI_LOG_WARN("CandidateUI::ClientToScreen(emoji-tooltip) failed (error={})",
            ::GetLastError());
        HideEmojiTabTooltip();
        return;
    }
    const ScopedWindowDC dc(emoji_tooltip_.Get());
    const ScopedSelectObject selected_font(dc.Get(), font_.Get());
    const int horizontal_padding = ScaleByDpi(8);
    const int vertical_padding = ScaleByDpi(4);
    const int width = std::min(
        ScaleByDpi(320),
        MeasureTextWidth(dc.Get(), emoji_tooltip_text_) + horizontal_padding * 2);
    const int height = line_height_ + vertical_padding * 2;
    const MonitorMetrics monitor =
        QueryMonitorForPoint(position, hwnd_.Get());
    if (position.y + height > monitor.work_area.bottom) {
        POINT above{tab.left, tab.top - ScaleByDpi(4) - height};
        if (::ClientToScreen(hwnd_.Get(), &above)) position = above;
    }
    position = ClampPointToWorkArea(position, width, height, monitor.work_area);
    ::SendMessageW(
        emoji_tooltip_.Get(), WM_SETREDRAW, FALSE, 0);
    if (!::SetWindowPos(
        emoji_tooltip_.Get(),
        HWND_TOPMOST,
        position.x,
        position.y,
        width,
        height,
        SWP_NOACTIVATE | SWP_SHOWWINDOW)) {
        QIQI_LOG_WARN(
            "CandidateUI::SetWindowPos(emoji-tooltip) failed (error={})",
            ::GetLastError());
        HideEmojiTabTooltip();
        return;
    }
    ::SendMessageW(
        emoji_tooltip_.Get(), WM_SETREDRAW, TRUE, 0);
    ::InvalidateRect(emoji_tooltip_.Get(), nullptr, FALSE);
    ::UpdateWindow(emoji_tooltip_.Get());
}

LRESULT CALLBACK CandidateUI::EmojiTooltipWndProc(
    HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) noexcept {
    auto* self = BindOrGetWindowUserData<CandidateUI>(hwnd, msg, lparam);
    if (!self || msg == WM_NCCREATE) {
        return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    switch (msg) {
        case WM_NCDESTROY:
            if (self->emoji_tooltip_.Get() == hwnd) {
                std::ignore = self->emoji_tooltip_.Detach();
            }
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            return PaintWindowClient(hwnd, [self](HDC dc, const RECT& rect) noexcept {
                self->PaintEmojiTooltip(dc, rect);
            });
        case WM_PRINTCLIENT: {
            RECT bounds{};
            if (wparam && ::GetClientRect(hwnd, &bounds)) self->PaintEmojiTooltip(reinterpret_cast<HDC>(wparam), bounds);
            return 0;
        }
        default:
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

void CandidateUI::PaintEmojiTooltip(HDC dc, const RECT& bounds) const noexcept {
    const ScopedSaveDC saved(dc);
    const auto& palette = appearance_.palette;
    const ScopedGdiHandle<HBRUSH> background(::CreateSolidBrush(palette.tooltip_bg));
    const ScopedGdiHandle<HBRUSH> border(::CreateSolidBrush(palette.border_color));
    const ScopedSelectObject font(dc, font_.Get());
    if (!saved || !background || !border || !font) {
        QIQI_LOG_WARN("CandidateUI::PaintEmojiTooltip could not prepare GDI objects");
        return;
    }
    ::FillRect(dc, &bounds, background.Get());
    ::FrameRect(dc, &bounds, border.Get());
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, palette.tooltip_text);
    const int horizontal_padding = ScaleByDpi(8);
    RECT text_rect{bounds.left + horizontal_padding, bounds.top, bounds.right - horizontal_padding, bounds.bottom};
    ::DrawTextW(dc, emoji_tooltip_text_.data(), gsl::narrow_cast<int>(emoji_tooltip_text_.size()), &text_rect,
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

LRESULT CALLBACK CandidateUI::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* self = BindOrGetWindowUserData<CandidateUI>(hwnd, msg, lparam);
    if (!self || msg == WM_NCCREATE) {
        return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    const ComPtr<CandidateUI> keep_alive(self);

    switch (msg) {
        case WM_NCPAINT:
        case WM_NCACTIVATE: {
            const LRESULT result = ::DefWindowProcW(hwnd, msg, wparam, lparam);
            if (self->hwnd_.Get() != hwnd || !self->UsesEmojiSkin() ||
                (::GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VSCROLL) == 0) return result;
            const ScopedContextGuard<NonClientDcTraits> dc(hwnd);
            if (dc) {
                std::ignore = self->PaintSkinnedScrollBar(hwnd, dc.Get());
            } else {
                QIQI_LOG_WARN("CandidateUI::GetWindowDC(scrollbar) failed (error={})", dc.Error());
            }
            return result;
        }
        case WM_GETOBJECT:
            if (lparam == UiaRootObjectId && self->hwnd_.Get() == hwnd &&
                !self->destroying_window_) {
                self->accessibility_provider_needs_disconnect_ = true;
                return ::UiaReturnRawElementProvider(hwnd, wparam, lparam, self);
            }
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        case WM_NCDESTROY: {
            const bool already_destroying = std::exchange(self->destroying_window_, true);
            const auto finish = gsl::finally([self, already_destroying]() noexcept {
                self->destroying_window_ = already_destroying;
            });
            UnbindCandidateWindow(hwnd);
            if (self->hwnd_.Get() == hwnd) {
                self->StopInputPaneTracking();
                self->CloseAccessibilityMenu();
                if (!already_destroying) self->DisconnectAccessibilityProvider();
                std::ignore = self->hwnd_.Detach();
                self->is_shown_ = FALSE;
                self->HideEmojiTabTooltip();
                self->popup_owner_ = nullptr;
                self->popup_context_window_ = nullptr;
                // Clear the map for this HWND even if UIA only saw raised events.
                std::ignore = ::UiaReturnRawElementProvider(hwnd, 0, 0, nullptr);
                self->NotifyPopupWindowState(hwnd, true);
            }
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        }
        case kCandidateInputPaneRefreshMessage:
            if (self->input_pane_tracking_ == InputPaneTracking::Initial) self->RefreshInputPaneLayout(hwnd);
            return 0;
        case WM_TIMER:
            if (wparam == kCandidateInputPaneTimer) {
                if (self->input_pane_timer_active_) self->RefreshInputPaneLayout(hwnd);
                return 0;
            }
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        case WM_WINDOWPOSCHANGED: {
            const LRESULT result = ::DefWindowProcW(hwnd, msg, wparam, lparam);
            if (self->hwnd_.Get() == hwnd) self->NotifyPopupWindowState(hwnd);
            return result;
        }
        case WM_MOVE:
            self->popup_pos_ = PointFromLParam(lparam);
            self->HideEmojiTabTooltip();
            return 0;
        case WM_ENTERSIZEMOVE:
            if (self->emoji_search_) self->emoji_user_positioned_ = true;
            self->HideEmojiTabTooltip();
            return 0;
        case WM_EXITSIZEMOVE:
            if (self->emoji_search_ && self->hwnd_) {
                const POINT clamped = ClampPointToWorkArea(
                    self->popup_pos_,
                    self->popup_width_,
                    self->popup_height_,
                    QueryMonitorForPoint(
                        self->popup_pos_, self->hwnd_.Get()).work_area);
                if (clamped.x != self->popup_pos_.x ||
                    clamped.y != self->popup_pos_.y) {
                    ::SetWindowPos(
                        self->hwnd_.Get(),
                        nullptr,
                        clamped.x,
                        clamped.y,
                        0,
                        0,
                        SWP_NOACTIVATE |
                            SWP_NOZORDER |
                            SWP_NOSIZE);
                }
            }
            return 0;
        case WM_NCHITTEST: {
            const LRESULT hit = ::DefWindowProcW(hwnd, msg, wparam, lparam);
            if (hit != HTCLIENT) return hit;
            POINT pt = PointFromLParam(lparam);
            if (::ScreenToClient(hwnd, &pt)) {
                if (self->emoji_search_ &&
                    ::PtInRect(&self->emoji_title_rect_, pt) &&
                    !::PtInRect(&self->emoji_close_rect_, pt)) {
                    return HTCAPTION;
                }
            }
            return HTCLIENT;
        }
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_LBUTTONDOWN:
            self->HideEmojiTabTooltip();
            self->OnLeftButtonDown(PointFromLParam(lparam));
            return 0;
        case WM_MOUSEMOVE:
            self->UpdateEmojiTabTooltip(PointFromLParam(lparam));
            return 0;
        case WM_MOUSELEAVE:
            self->emoji_mouse_tracking_ = false;
            self->HideEmojiTabTooltip();
            return 0;
        case WM_MOUSEWHEEL: {
            self->wheel_delta_ += GET_WHEEL_DELTA_WPARAM(wparam);
            const int steps = self->wheel_delta_ / WHEEL_DELTA;
            self->wheel_delta_ %= WHEEL_DELTA;
            self->ScrollContent(self->scroll_offset_ - steps * self->line_height_ * 3);
            return 0;
        }
        case WM_VSCROLL: {
            int position = self->scroll_offset_;
            switch (LOWORD(wparam)) {
                case SB_TOP: position = 0; break;
                case SB_BOTTOM: position = self->content_height_; break;
                case SB_LINEUP: position -= self->line_height_; break;
                case SB_LINEDOWN: position += self->line_height_; break;
                case SB_PAGEUP: position -= self->popup_height_; break;
                case SB_PAGEDOWN: position += self->popup_height_; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: {
                    SCROLLINFO info{};
                    info.cbSize = sizeof(info);
                    info.fMask = SIF_TRACKPOS;
                    if (::GetScrollInfo(hwnd, SB_VERT, &info)) position = info.nTrackPos;
                    else QIQI_LOG_WARN("CandidateUI::GetScrollInfo(track position) failed (error={})", ::GetLastError());
                    break;
                }
                case SB_ENDSCROLL:
                    if (self->UsesEmojiSkin()) self->RedrawScrollBar();
                    return 0;
                default: break;
            }
            self->ScrollContent(position);
            return 0;
        }
        case WM_DPICHANGED:
            if (!self->text_rect_ && lparam != 0) {
                const auto* suggested = reinterpret_cast<const RECT*>(lparam);
                self->popup_pos_.x = suggested->left;
                self->popup_pos_.y = suggested->top;
            }
            self->RefreshPopupLayout(HIWORD(wparam));
            return 0;
        case WM_SETTINGCHANGE:
        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
            self->HideEmojiTabTooltip();
            self->RefreshAppearance();
            self->RefreshPopupLayout();
            if (self->hwnd_.Get() == hwnd) {
                ApplyDisplayThemeToWindow(hwnd, self->appearance_);
                if (self->emoji_search_) self->RedrawScrollBar();
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            return PaintWindowClient(hwnd, [self](HDC hdc, const RECT& rc) { self->PaintPopup(hdc, rc); });
        case WM_PRINTCLIENT: {
            RECT rect{};
            if (wparam && ::GetClientRect(hwnd, &rect)) self->PaintPopup(reinterpret_cast<HDC>(wparam), rect);
            return 0;
        }
        case WM_PRINT: {
            const LRESULT result = ::DefWindowProcW(hwnd, msg, wparam, lparam);
            if (self->hwnd_.Get() == hwnd && (lparam & PRF_NONCLIENT) &&
                (!(lparam & PRF_CHECKVISIBLE) || ::IsWindowVisible(hwnd))) {
                std::ignore = self->PaintSkinnedScrollBar(hwnd, reinterpret_cast<HDC>(wparam));
            }
            return result;
        }
        default:
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}


} // namespace qiqi
