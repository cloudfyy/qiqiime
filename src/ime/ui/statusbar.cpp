// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/statusbar.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "common/ui/dpi.h"
#include "common/ui/skinui.h"

#include <commctrl.h>
#include <gsl/gsl>
#include <algorithm>
#include <array>
#include <cmath>

namespace qiqi {
namespace {
class ClosingStatusBarHost final {
public:
    explicit ClosingStatusBarHost(HWND host) noexcept : host_(host) {
        const ScopedSrwExclusiveLock lock(lock_);
        next_ = std::exchange(first_, this);
    }

    ~ClosingStatusBarHost() noexcept {
        const ScopedSrwExclusiveLock lock(lock_);
        gsl::not_null<ClosingStatusBarHost**> entry{&first_};
        while (*entry.get() != this) {
            entry = gsl::not_null{&(*entry.get())->next_};
        }
        *entry.get() = next_;
    }

    ClosingStatusBarHost(const ClosingStatusBarHost&) = delete;
    ClosingStatusBarHost& operator=(const ClosingStatusBarHost&) = delete;
    ClosingStatusBarHost(ClosingStatusBarHost&&) = delete;
    ClosingStatusBarHost& operator=(ClosingStatusBarHost&&) = delete;

    static bool Contains(const HWND__* host) noexcept {
        const ScopedSrwExclusiveLock lock(lock_);
        for (const auto* entry = first_; entry; entry = entry->next_) {
            if (entry->host_ == host) return true;
        }
        return false;
    }

private:
    static inline SRWLOCK lock_ = SRWLOCK_INIT;
    static inline ClosingStatusBarHost* first_ = nullptr;
    const HWND host_;
    ClosingStatusBarHost* next_ = nullptr;
};

constexpr int kStatusFontHeight = 18;
constexpr int kTooltipFontHeight = 13;
constexpr int kInitialWorkAreaMargin = 24;
constexpr UINT kCheckMmcForegroundMessage = WM_APP + 1;
constexpr int kDraggableMargin = 3;
constexpr int kMinimumDraggableMarginPx = 2;
constexpr int kCornerDiameter = 10;
constexpr int kBorderStrokePx = 1;
constexpr int kGripPillWidth = 4;
constexpr int kMinimumGripPillWidthPx = 3;
constexpr int kGripPillHeight = 16;
constexpr int kMinimumGripPillHeightPx = 12;
constexpr int kCellVerticalInsetPx = 2;
constexpr int kCellTrailingInsetPx = 1;
constexpr int kGripDividerVerticalInsetPx = 2;
constexpr int kDragThreshold = 4;
constexpr int kMinimumDragThresholdPx = 3;

using SelectTextFn = const wchar_t*(*)(const LangBarState& st, const UiStrings& str) noexcept;
using SelectIconFn = StatusBarIconKind(*)(const LangBarState& st) noexcept;

struct StatusBarCellDescriptor {
    LangBarMenuId click_action;
    const wchar_t* UiStrings::* tooltip_field;
    SelectTextFn select_text;
    SelectIconFn select_icon;
};

constexpr const wchar_t* SelectModeCellText(const LangBarState& st, const UiStrings& str) noexcept {
    return st.chinese_mode ? str.status_mode_cn : str.status_mode_en;
}

constexpr StatusBarIconKind SelectWidthCellIcon(const LangBarState& st) noexcept {
    return st.full_width ? StatusBarIconKind::FullWidthSun : StatusBarIconKind::HalfWidthMoon;
}

constexpr StatusBarIconKind SelectPunctCellIcon(const LangBarState& st) noexcept {
    return st.chinese_punct ? StatusBarIconKind::ChinesePunct : StatusBarIconKind::EnglishPunct;
}

constexpr StatusBarIconKind SelectSettingsCellIcon(const LangBarState&) noexcept {
    return StatusBarIconKind::SettingsGear;
}

constexpr StatusBarIconKind SelectEmojiCellIcon(const LangBarState&) noexcept {
    return StatusBarIconKind::EmojiSmile;
}

// Table-driven descriptor table for all interactive toolbar cells.
constexpr int kEmojiCell = 3;
constexpr std::array<StatusBarCellDescriptor, StatusBarUI::kCellCount + 1> kStatusBarCells = {{
    {LangBarMenuId::ToggleChinese,     &UiStrings::tip_mode,     &SelectModeCellText, nullptr},
    {LangBarMenuId::ToggleFullWidth,   &UiStrings::tip_width,    nullptr,             &SelectWidthCellIcon},
    {LangBarMenuId::TogglePunctuation, &UiStrings::tip_punct,    nullptr,             &SelectPunctCellIcon},
    {LangBarMenuId::OpenEmoji,         &UiStrings::tip_emoji,    nullptr,             &SelectEmojiCellIcon},
    {LangBarMenuId::OpenSettings,      &UiStrings::tip_settings, nullptr,             &SelectSettingsCellIcon},
}};

const StatusBarCellDescriptor& StatusBarCell(int visible_index, bool show_emoji) noexcept {
    return gsl::at(kStatusBarCells, !show_emoji && visible_index >= kEmojiCell ?
        visible_index + 1 : visible_index);
}

consteval bool AllStatusBarCellsValid() noexcept {
    for (const auto& cell : kStatusBarCells) {
        if (cell.tooltip_field == nullptr) {
            return false;
        }
        if ((cell.select_text == nullptr) == (cell.select_icon == nullptr)) {
            return false;
        }
    }
    return true;
}
static_assert(AllStatusBarCellsValid(), "Every StatusBarCellDescriptor must bind a tooltip and either text or icon");

void DrawAlphaBitmapCentered(HDC hdc, HBITMAP bmp, int bmp_size, const RECT& cell_rc) noexcept {
    if (!hdc || !bmp || bmp_size <= 0) {
        return;
    }
    const ScopedMemoryDC mem_dc(::CreateCompatibleDC(hdc));
    if (!mem_dc) {
        return;
    }
    const ScopedSelectObject sel_bmp(mem_dc.Get(), bmp);

    const int dst_x = cell_rc.left + ((cell_rc.right - cell_rc.left) - bmp_size) / 2;
    const int dst_y = cell_rc.top + ((cell_rc.bottom - cell_rc.top) - bmp_size) / 2;

    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    ::GdiAlphaBlend(
        hdc, dst_x, dst_y, bmp_size, bmp_size,
        mem_dc.Get(), 0, 0, bmp_size, bmp_size, bf);
}

} // namespace

StatusBarUI::StatusBarUI(HINSTANCE instance, ActionCallback cb) noexcept
    : instance_(instance), action_callback_(std::move(cb)) {
    RefreshAppearance();
    UpdateDpiAndFonts(96);
}

StatusBarUI::~StatusBarUI() noexcept {
    std::ignore = DestroyBarWindow();
}

int StatusBarUI::ScaleByDpi(int px) const noexcept {
    return ScalePxByDpi(px, dpi_);
}

void StatusBarUI::UpdateDpiAndFonts(UINT new_dpi) noexcept {
    const UINT effective_dpi = new_dpi > 0 ? new_dpi : 96u;
    const auto language = ResolveUiLanguage(state_.ui_language);
    if (font_ && tooltip_font_ && dpi_ == effective_dpi && font_language_ == language) {
        return;
    }
    dpi_ = effective_dpi;
    LOGFONTW face{};
    if (TryGetLocalizedUiFont(language, face)) {
        auto font = CreateUiFont(face, ScaleByDpi(kStatusFontHeight), FW_MEDIUM);
        auto tooltip = CreateUiFont(face, ScaleByDpi(kTooltipFontHeight));
        if (font && tooltip) {
            font_ = std::move(font);
            tooltip_font_ = std::move(tooltip);
            font_language_ = language;
            if (!active_tooltip_text_.empty()) OnMouseLeave();
        }
    }
    for (size_t index = 0; index < kIconCount; ++index) {
        std::ignore = EnsureIconBitmap(static_cast<StatusBarIconKind>(index), appearance_.palette.text_primary);
    }
}

void StatusBarUI::RefreshAppearance() noexcept {
    const auto resolved = ResolveImeSkinAppearance(state_.display, state_.skin_snapshot);
    appearance_ = resolved.display;
    hover_text_ = appearance_.system_high_contrast
        ? appearance_.palette.selection_text
        : resolved.colors.Get(SkinColor::MenuHoverText);
    if (hwnd_) {
        ApplyDisplayThemeToWindow(hwnd_.Get(), appearance_);
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
    if (tooltip_hwnd_) ::InvalidateRect(tooltip_hwnd_.Get(), nullptr, FALSE);
}

void StatusBarUI::SetPosition(POINT new_pos) noexcept {
    pos_ = new_pos;
    pos_initialized_ = true;
    ClampToCurrentMonitor();
}

void StatusBarUI::ClampToCurrentMonitor() noexcept {
    const bool owned = host_close_binding_.Owner() != nullptr;
    const ScopedThreadDpiAwareness dpi(owned ? DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 : nullptr);
    if (!log::CheckHResult(dpi.Result(), "StatusBarUI::ClampToCurrentMonitor DPI context")) return;
    const MonitorMetrics mon = QueryMonitorForPoint(pos_, hwnd_.Get());
    if (!owned && mon.dpi != dpi_) {
        UpdateDpiAndFonts(mon.dpi);
    }
    std::ignore = ApplyBarBounds(mon.work_area);
}

void StatusBarUI::SetInitialPosition(const RECT& work_area) noexcept {
    pos_ = {work_area.right - CurrentWidth() - ScaleByDpi(kInitialWorkAreaMargin),
        work_area.bottom - CurrentHeight() - ScaleByDpi(kInitialWorkAreaMargin)};
    pos_initialized_ = true;
}

bool StatusBarUI::ApplyBarBounds(const RECT& work_area) noexcept {
    pos_ = ClampPointToWorkArea(pos_, CurrentWidth(), CurrentHeight(), work_area);
    if (!hwnd_ || !::IsWindow(hwnd_.Get())) return true;
    if (::SetWindowPos(hwnd_.Get(), HWND_TOPMOST, pos_.x, pos_.y, CurrentWidth(), CurrentHeight(),
        SWP_NOACTIVATE | SWP_NOOWNERZORDER)) {
        return true;
    }
    QIQI_LOG_WARN("StatusBarUI::SetWindowPos failed (error={})", ::GetLastError());
    return false;
}

bool StatusBarUI::FollowOwnerMonitor(HWND owner, bool force) noexcept {
    const HMONITOR monitor = ::MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    if (!force && monitor && monitor == owner_monitor_) return true;
    RECT work_area{};
    if (!log::CheckHResult(ReadMonitorWorkArea(monitor, work_area), "StatusBarUI::FollowOwnerMonitor work area")) {
        return false;
    }
    SetInitialPosition(work_area);
    if (!ApplyBarBounds(work_area)) return false;
    if (!hwnd_) return true;
    // The owned popup reports the new monitor's DPI even when the MMC console is system-aware.
    ::SetLastError(ERROR_SUCCESS);
    const UINT dpi = ::GetDpiForWindow(hwnd_.Get());
    if (dpi == 0) {
        std::ignore = log::CheckHResult(LastErrorToHResult(), "StatusBarUI::FollowOwnerMonitor window DPI");
        return false;
    }
    UpdateDpiAndFonts(dpi);
    // WM_DPICHANGED during the move can replace the position with its suggested bounds.
    SetInitialPosition(work_area);
    if (!ApplyBarBounds(work_area)) return false;
    owner_monitor_ = monitor;
    QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "StatusBarHost(stage=position, pos=({}, {}), dpi={})", pos_.x, pos_.y, dpi_);
    return true;
}

void StatusBarUI::Show(bool visible, HWND owner) noexcept {
    const bool can_show = visible && presentation_enabled_ && !destroying_window_ &&
        (!owner || !ClosingStatusBarHost::Contains(owner));
    visible_ = can_show && EnsureBarWindow(owner);
    if (visible_) {
        ::ShowWindow(hwnd_.Get(), SW_SHOWNOACTIVATE);
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    } else {
        HideTooltip();
        if (hwnd_) {
            ::ShowWindow(hwnd_.Get(), SW_HIDE);
        }
    }
}

void StatusBarUI::UpdateState(const LangBarState& state, bool allow_show, HWND owner) noexcept {
    const bool language_changed = state_.ui_language != state.ui_language;
    const bool width_changed = state_.show_emoji != state.show_emoji;
    const bool appearance_changed = state_.display.theme != state.display.theme ||
        state_.skin_snapshot != state.skin_snapshot;
    state_ = state;
    if (appearance_changed) RefreshAppearance();
    if (language_changed) UpdateDpiAndFonts(dpi_);
    if (width_changed && hwnd_) {
        OnMouseLeave();
        ClampToCurrentMonitor();
    }
    Show(state.show_status_bar && allow_show, owner);
    if (visible_ && hwnd_) {
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
}

std::optional<RECT> StatusBarUI::EmojiButtonAnchor() const noexcept {
    if (!state_.show_emoji || !visible_ || !hwnd_) return std::nullopt;
    const int width = ScaleByDpi(kCellWidth);
    POINT top_left{ScaleByDpi(kButtonsOffset) + kEmojiCell * width, 0};
    POINT bottom_right{top_left.x + width, CurrentHeight()};
    if (!::ClientToScreen(hwnd_.Get(), &top_left) || !::ClientToScreen(hwnd_.Get(), &bottom_right)) {
        QIQI_LOG_WARN("StatusBarUI::EmojiButtonAnchor failed (error={})", ::GetLastError());
        return std::nullopt;
    }
    return RECT{top_left.x, top_left.y, bottom_right.x, bottom_right.y};
}

void StatusBarUI::SetEmojiActive(bool active) noexcept {
    if (emoji_active_ == active) return;
    emoji_active_ = active;
    if (hwnd_) ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
}

bool StatusBarUI::EnsureBarWindow(HWND owner) noexcept {
    if (!presentation_enabled_ || destroying_window_) return false;
    if (owner && !IsWindowOnCurrentThread(owner)) {
        QIQI_LOG_WARN("StatusBarUI: popup owner is not a valid window on the current thread");
        return false;
    }
    const ScopedThreadDpiAwareness dpi(owner ? DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 : nullptr);
    if (!log::CheckHResult(dpi.Result(), "StatusBarUI::EnsureBarWindow DPI context")) return false;
    if (hwnd_ && ::IsWindow(hwnd_.Get())) {
        if (host_close_binding_.Owner() == owner) return !owner || FollowOwnerMonitor(owner);
        if (!DestroyBarWindow()) return false;
    }

    if (owner) {
        if (!FollowOwnerMonitor(owner)) return false;
    } else {
        owner_monitor_ = nullptr;
        const MonitorMetrics mon = pos_initialized_ ? QueryMonitorForPoint(pos_) : QueryActiveMonitor();
        UpdateDpiAndFonts(mon.dpi);
        if (!pos_initialized_) SetInitialPosition(mon.work_area);
        pos_ = ClampPointToWorkArea(pos_, CurrentWidth(), CurrentHeight(), mon.work_area);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_IME;
    wc.lpfnWndProc = &StatusBarUI::WndProc;
    wc.hInstance = instance_;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_HAND);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kStatusBarWndClass;
    ::RegisterClassExW(&wc);

    hwnd_.Reset(::CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kStatusBarWndClass,
        L"",
        WS_POPUP,
        pos_.x, pos_.y, CurrentWidth(), CurrentHeight(),
        owner, nullptr, instance_, this));
    if (hwnd_) {
        if (owner && (!host_close_binding_.Bind(owner, hwnd_.Get()) || !FollowOwnerMonitor(owner))) {
            std::ignore = DestroyBarWindow();
            return false;
        }
        ApplyDisplayThemeToWindow(hwnd_.Get(), appearance_);
        QIQI_LOG_DEBUG("StatusBarUI window created (pos=({}, {}), size={}x{}, dpi={})",
                       pos_.x, pos_.y, CurrentWidth(), CurrentHeight(), dpi_);
    } else {
        QIQI_LOG_ERROR("StatusBarUI::EnsureBarWindow CreateWindowExW failed (error={})", ::GetLastError());
    }
    return hwnd_.IsValid();
}

StatusBarUI::HostCloseBinding::~HostCloseBinding() noexcept {
    Reset();
}

bool StatusBarUI::HostCloseBinding::Bind(HWND owner, HWND bar) noexcept {
    Reset();
    const auto id = reinterpret_cast<UINT_PTR>(bar);
    const auto* const actual = ::GetWindow(bar, GW_OWNER);
    if (actual != owner) {
        QIQI_LOG_CAT_ERROR(log::Keyword::UI, "StatusBarHost(stage=owner-mismatch, toolbar={}, expected={}, actual={})",
            id, reinterpret_cast<UINT_PTR>(owner), reinterpret_cast<UINT_PTR>(actual));
        return false;
    }
    if (!::SetWindowSubclass(owner, &HostCloseSubclass, id, 0)) {
        // SetWindowSubclass does not document an extended error on failure.
        QIQI_LOG_CAT_ERROR(log::Keyword::UI, "StatusBarHost(stage=subclass-failed, toolbar={}, owner={})",
            id, reinterpret_cast<UINT_PTR>(owner));
        return false;
    }
    owner_ = owner;
    id_ = id;
    return true;
}

void StatusBarUI::HostCloseBinding::Reset() noexcept {
    const HWND owner = std::exchange(owner_, nullptr);
    const UINT_PTR id = std::exchange(id_, 0);
    if (owner && ::IsWindow(owner) && !::RemoveWindowSubclass(owner, &HostCloseSubclass, id)) {
        QIQI_LOG_WARN("StatusBarUI::RemoveWindowSubclass(console) returned FALSE");
    }
}

LRESULT CALLBACK StatusBarUI::HostCloseSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
    UINT_PTR id, DWORD_PTR /*data*/) noexcept {
    const auto find_bar = [hwnd, id]() noexcept -> StatusBarUI* {
        const HWND bar = reinterpret_cast<HWND>(id);
        if (::GetWindow(bar, GW_OWNER) != hwnd ||
            ::GetClassLongPtrW(bar, GCLP_WNDPROC) != reinterpret_cast<ULONG_PTR>(&WndProc)) return nullptr;
        auto* self = reinterpret_cast<StatusBarUI*>(::GetWindowLongPtrW(bar, GWLP_USERDATA));
        return self && self->hwnd_.Get() == bar && self->host_close_binding_.Owner() == hwnd ? self : nullptr;
    };
    if (msg == WM_NCDESTROY) {
        if (auto* bar = find_bar()) {
            bar->host_close_binding_.Reset();
        } else {
            std::ignore = ::RemoveWindowSubclass(hwnd, &HostCloseSubclass, id);
        }
    } else if (msg == WM_CLOSE || (msg == WM_SYSCOMMAND && (wparam & 0xfff0u) == SC_CLOSE)) {
        // Keep focus notifications during the host's close handler from recreating the toolbar.
        ClosingStatusBarHost closing_host(hwnd);
        if (auto* bar = find_bar()) {
            const bool destroyed = bar->DestroyBarWindow();
            QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "StatusBarHost(stage=close, toolbar_destroyed={})", destroyed);
        }
        return ::DefSubclassProc(hwnd, msg, wparam, lparam);
    } else if (msg == WM_ACTIVATEAPP && !wparam && gsl::narrow_cast<DWORD>(lparam) != ::GetCurrentThreadId()) {
        // The new foreground window can be an owned dialog, and may not be active yet.
        if (const auto* bar = find_bar(); bar && !::PostMessageW(bar->WindowHandle(), kCheckMmcForegroundMessage, 0, 0)) {
            QIQI_LOG_WARN("StatusBarUI::PostMessageW(foreground recheck) failed (error={})", ::GetLastError());
        }
    } else if (msg == WM_WINDOWPOSCHANGED) {
        const auto* const position = reinterpret_cast<const WINDOWPOS*>(lparam);
        constexpr UINT unchanged_bounds = SWP_NOMOVE | SWP_NOSIZE;
        const bool bounds_changed = position && (position->flags & unchanged_bounds) != unchanged_bounds;
        const LRESULT result = ::DefSubclassProc(hwnd, msg, wparam, lparam);
        if (bounds_changed) {
            if (auto* bar = find_bar(); bar && bar->IsVisible() && !::IsIconic(hwnd) &&
                ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) != bar->owner_monitor_) {
                bar->Show(true, hwnd);
            }
        }
        return result;
    }
    return ::DefSubclassProc(hwnd, msg, wparam, lparam);
}

bool StatusBarUI::DestroyBarWindow() noexcept {
    if (destroying_window_) return true;
    if (!CheckWindowOwnerThread(hwnd_.Get(), "StatusBarUI::DestroyBarWindow") ||
        !CheckWindowOwnerThread(tooltip_hwnd_.Get(), "StatusBarUI::DestroyTooltipWindow")) return false;
    destroying_window_ = true;
    const auto finish = gsl::finally([this]() noexcept { destroying_window_ = false; });
    visible_ = false;
    HideTooltip();
    EndDragTracking(false);
    const bool tooltip_destroyed = DestroyWindowOnOwnerThread(tooltip_hwnd_, "StatusBarUI::DestroyTooltipWindow");
    const bool bar_destroyed = DestroyWindowOnOwnerThread(hwnd_, "StatusBarUI::DestroyBarWindow");
    if (bar_destroyed) owner_monitor_ = nullptr;
    hovered_zone_ = -1;
    tracking_mouse_ = false;
    return tooltip_destroyed && bar_destroyed;
}

bool StatusBarUI::IsDraggableBlankPoint(POINT client_pt) const noexcept {
    const int bar_w = CurrentWidth();
    const int bar_h = CurrentHeight();
    if (client_pt.x < 0 || client_pt.x >= bar_w || client_pt.y < 0 || client_pt.y >= bar_h) {
        return false;
    }
    const int buttons_offset = ScaleByDpi(kButtonsOffset);
    const int v_margin = std::max(kMinimumDraggableMarginPx, ScaleByDpi(kDraggableMargin));
    if (client_pt.x < buttons_offset || client_pt.y < v_margin || client_pt.y >= bar_h - v_margin) {
        return true;
    }
    const int cell_w = std::max(1, ScaleByDpi(kCellWidth));
    const int rel_x = client_pt.x - buttons_offset;
    const int cell_idx = rel_x / cell_w;
    if (cell_idx < 0 || cell_idx >= CellCount()) {
        return true;
    }
    const int in_cell_x = rel_x % cell_w;
    const int pad_x = std::max(kMinimumDraggableMarginPx, ScaleByDpi(kDraggableMargin));
    return in_cell_x < pad_x || in_cell_x >= (cell_w - pad_x);
}

int StatusBarUI::HitTestZone(int client_x) const noexcept {
    const int bar_w = CurrentWidth();
    const int buttons_offset = ScaleByDpi(kButtonsOffset);
    const int cell_w = ScaleByDpi(kCellWidth);
    if (client_x < 0 || client_x >= bar_w) {
        return -1;
    }
    if (client_x < buttons_offset) {
        return 0; // Gripper drag zone
    }
    const int cell_idx = (client_x - buttons_offset) / std::max(1, cell_w);
    if (cell_idx >= 0 && cell_idx < CellCount()) {
        return cell_idx + 1;
    }
    return -1;
}

const wchar_t* StatusBarUI::GetTooltipTextForX(int client_x) const noexcept {
    const auto& str = GetUiStrings(state_.ui_language);
    const int zone = HitTestZone(client_x);
    if (zone == 0) {
        return str.tip_grip;
    }
    if (zone >= 1 && zone <= CellCount()) {
        const auto& cell = StatusBarCell(zone - 1, state_.show_emoji);
        if (cell.click_action == LangBarMenuId::OpenEmoji && state_.emoji_hotkey_registered) {
            return str.tip_emoji_hotkey;
        }
        return str.*(cell.tooltip_field);
    }
    return L"";
}

void StatusBarUI::PaintBar(HDC hdc, const RECT& client_rect) noexcept {
    const ScopedSaveDC save_dc(hdc);
    const auto& palette = appearance_.palette;
    const int grip_w = ScaleByDpi(kGripWidth);
    const int buttons_offset = ScaleByDpi(kButtonsOffset);
    const int cell_w = ScaleByDpi(kCellWidth);
    const int corner_r = ScaleByDpi(kCornerDiameter);

    const ScopedGdiHandle<HBRUSH> bg_brush(::CreateSolidBrush(palette.window_bg));
    const ScopedGdiHandle<HPEN> border_pen(::CreatePen(PS_SOLID, kBorderStrokePx, palette.border_color));
    ::FillRect(hdc, &client_rect, bg_brush.Get());
    {
        const ScopedSelectObject sel_pen(hdc, border_pen.Get());
        const ScopedSelectObject sel_brush(hdc, bg_brush.Get());
        ::RoundRect(hdc, client_rect.left, client_rect.top, client_rect.right, client_rect.bottom, corner_r, corner_r);
    }

    // 1. Leftmost drag gripper area [0, grip_w):
    //    Draw centered vertical rounded pill bar (|) + 1px vertical divider line on its right edge
    {
        const ScopedGdiHandle<HBRUSH> pill_brush(::CreateSolidBrush(palette.grip_dot));
        const ScopedGdiHandle<HPEN> pill_pen(::CreatePen(PS_SOLID, kBorderStrokePx, palette.grip_dot));
        const ScopedSelectObject sel_pill_pen(hdc, pill_pen.Get());
        const ScopedSelectObject sel_pill_brush(hdc, pill_brush.Get());
        const int pill_w = std::max(kMinimumGripPillWidthPx, ScaleByDpi(kGripPillWidth));
        const int pill_h = std::max(kMinimumGripPillHeightPx, ScaleByDpi(kGripPillHeight));
        const int pill_left = (grip_w - pill_w) / 2;
        const int pill_top = (client_rect.bottom - pill_h) / 2;
        ::RoundRect(hdc, pill_left, pill_top, pill_left + pill_w, pill_top + pill_h, pill_w, pill_w);
    }
    {
        const ScopedSelectObject sel_div_pen(hdc, border_pen.Get());
        ::MoveToEx(hdc, grip_w - kBorderStrokePx, kGripDividerVerticalInsetPx, nullptr);
        ::LineTo(hdc, grip_w - kBorderStrokePx, client_rect.bottom - kGripDividerVerticalInsetPx);
    }

    const ScopedSelectObject sel_font(hdc, font_.Get());
    ::SetBkMode(hdc, TRANSPARENT);

    // 2. Interactive cells driven by kStatusBarCells descriptor table:
    //    Cell 0: ClearType "中" / "英" (or "CN" / "EN")
    //    Cell 1: Antialiased bitmap for Half-width Crescent Moon / Full-width Circle
    //    Cell 2: Antialiased bitmap for Chinese Punctuation (。，) / English Punctuation (.,)
    //    Optional Emoji Smile, followed by Settings Gear
    const auto& str = GetUiStrings(state_.ui_language);
    const ScopedGdiHandle<HBRUSH> hover_brush(::CreateSolidBrush(palette.hover_bg));
    const ScopedGdiHandle<HBRUSH> active_brush(
        emoji_active_ ? ::CreateSolidBrush(palette.selection_bg) : nullptr);
    for (int i = 0; i < CellCount(); ++i) {
        const int left = buttons_offset + i * cell_w;
        RECT cell_rc{
            left, kCellVerticalInsetPx,
            left + cell_w - kCellTrailingInsetPx, client_rect.bottom - kCellVerticalInsetPx};
        const auto& cell = StatusBarCell(i, state_.show_emoji);
        COLORREF text_color = palette.text_primary;
        if (active_brush && cell.click_action == LangBarMenuId::OpenEmoji) {
            ::FillRect(hdc, &cell_rc, active_brush.Get());
            text_color = palette.selection_text;
        } else if (hover_brush && hovered_zone_ == i + 1) {
            ::FillRect(hdc, &cell_rc, hover_brush.Get());
            text_color = hover_text_;
        }
        if (cell.select_text != nullptr) {
            const wchar_t* label = cell.select_text(state_, str);
            ::SetTextColor(hdc, text_color);
            ::DrawTextW(hdc, label, -1, &cell_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            const HBITMAP bmp = EnsureIconBitmap(cell.select_icon(state_), text_color);
            DrawAlphaBitmapCentered(hdc, bmp, IconSize(), cell_rc);
        }
    }
}

void StatusBarUI::OnMouseMove(POINT pt, bool non_client) {
    if (left_button_down_ && drag_allowed_from_press_ && hwnd_) {
        POINT screen_pt = pt;
        ::ClientToScreen(hwnd_.Get(), &screen_pt);
        const int dx = screen_pt.x - drag_start_screen_.x;
        const int dy = screen_pt.y - drag_start_screen_.y;
        const int drag_threshold = std::max(kMinimumDragThresholdPx, ScaleByDpi(kDragThreshold));
        if (!is_dragging_ && (std::abs(dx) >= drag_threshold || std::abs(dy) >= drag_threshold)) {
            is_dragging_ = true;
            hovered_zone_ = -1;
            HideTooltip();
            ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
        }
        if (is_dragging_) {
            pos_.x = drag_start_pos_.x + dx;
            pos_.y = drag_start_pos_.y + dy;
            ::SetWindowPos(
                hwnd_.Get(),
                HWND_TOPMOST,
                pos_.x,
                pos_.y,
                CurrentWidth(),
                CurrentHeight(),
                SWP_NOACTIVATE | SWP_NOSIZE);
            return;
        }
    }

    if (!tracking_mouse_ && hwnd_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE | (non_client ? TME_NONCLIENT : 0);
        tme.hwndTrack = hwnd_.Get();
        tracking_mouse_ = (::TrackMouseEvent(&tme) != FALSE);
        if (!tracking_mouse_) {
            QIQI_LOG_WARN(
                "StatusBarUI::OnMouseMove TrackMouseEvent failed (error={})",
                ::GetLastError());
        }
    }
    const int zone = HitTestZone(pt.x);
    if (zone != hovered_zone_) {
        hovered_zone_ = zone;
        if (hwnd_) {
            ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
        }
        UpdateTooltipForZone(zone, pt.x);
    }
}

void StatusBarUI::OnMouseLeave() noexcept {
    tracking_mouse_ = false;
    if (hovered_zone_ != -1) {
        hovered_zone_ = -1;
        if (hwnd_) {
            ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
        }
    }
    HideTooltip();
}

void StatusBarUI::EndDragTracking(bool clamp_position) noexcept {
    const bool was_dragging = is_dragging_;
    left_button_down_ = false;
    is_dragging_ = false;
    if (hwnd_ && ::GetCapture() == hwnd_.Get()) {
        ::ReleaseCapture();
    }
    if (was_dragging && clamp_position) {
        ClampToCurrentMonitor();
        if (pos_changed_callback_) {
            try {
                pos_changed_callback_(pos_);
            } catch (...) {
                QIQI_LOG_ERROR("StatusBarUI::EndDragTracking position notification failed with a C++ exception");
            }
        }
    }
}

void StatusBarUI::OnLeftButtonDown(POINT pt) noexcept {
    left_button_down_ = true;
    pressed_zone_ = HitTestZone(pt.x);
    drag_allowed_from_press_ = IsDraggableBlankPoint(pt);
    is_dragging_ = false;
    drag_start_pos_ = pos_;
    drag_start_screen_ = pt;
    if (hwnd_) {
        ::ClientToScreen(hwnd_.Get(), &drag_start_screen_);
        ::SetCapture(hwnd_.Get());
    }
}

void StatusBarUI::OnLeftButtonUp(POINT pt) {
    const bool was_down = left_button_down_;
    const bool was_dragging = is_dragging_;
    const int pressed_zone = pressed_zone_;
    EndDragTracking(true);
    if (!was_down ||
        was_dragging ||
        !action_callback_ ||
        pressed_zone != HitTestZone(pt.x) ||
        IsDraggableBlankPoint(pt)) {
        pressed_zone_ = -1;
        drag_allowed_from_press_ = false;
        return;
    }
    pressed_zone_ = -1;
    drag_allowed_from_press_ = false;
    if (pressed_zone >= 1 && pressed_zone <= CellCount()) {
        const auto& cell = StatusBarCell(pressed_zone - 1, state_.show_emoji);
        action_callback_(cell.click_action);
    }
}

ScopedMenu StatusBarUI::BuildContextMenu(ScopedGdiHandle<HBRUSH>& out_bg_brush) const noexcept {
    return LangBarButton::BuildSharedPopupMenu(state_, hwnd_.Get(), out_bg_brush);
}

void StatusBarUI::OnRightButtonUp(POINT client_pt) const {
    if (!hwnd_) return;
    if (!::ClientToScreen(hwnd_.Get(), &client_pt)) {
        QIQI_LOG_WARN("StatusBarUI::ClientToScreen for context menu failed (error={})", ::GetLastError());
        return;
    }
    if (const auto callback = context_menu_callback_) {
        callback(state_, client_pt);
        return;
    }
    if (const auto dispatch = action_callback_) {
        const HWND window = hwnd_.Get();
        std::ignore = ShowImeContextMenu(state_, client_pt, false, [this, &dispatch, window](LangBarMenuId id) {
            dispatch(id);
            return id != LangBarMenuId::SyncMenuState || hwnd_.Get() == window;
        });
    }
}

void StatusBarUI::OnDpiChanged(UINT new_dpi, const RECT* suggested_rect) noexcept {
    UpdateDpiAndFonts(new_dpi);
    if (suggested_rect) {
        pos_.x = suggested_rect->left;
        pos_.y = suggested_rect->top;
    }
    ClampToCurrentMonitor();
    if (hwnd_) {
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
}

LRESULT StatusBarUI::HandleMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_NCDESTROY:
            if (hwnd_.Get() == hwnd) {
                host_close_binding_.Reset();
                std::ignore = hwnd_.Detach();
                owner_monitor_ = nullptr;
                visible_ = false;
                left_button_down_ = false;
                pressed_zone_ = -1;
                drag_allowed_from_press_ = false;
                is_dragging_ = false;
                hovered_zone_ = -1;
                tracking_mouse_ = false;
                HideTooltip();
            }
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case kCheckMmcForegroundMessage:
            if (const auto* const owner = host_close_binding_.Owner();
                owner && ResolveMmcConsoleRoot(::GetForegroundWindow()) != owner) Show(false);
            return 0;
        case WM_NCHITTEST:
            return HTCLIENT;
        case WM_SETCURSOR: {
            bool drag_cursor = is_dragging_;
            POINT screen_pt{};
            if (::GetCursorPos(&screen_pt) && ::ScreenToClient(hwnd, &screen_pt)) {
                drag_cursor = drag_cursor || IsDraggableBlankPoint(screen_pt);
            } else {
                QIQI_LOG_WARN(
                    "StatusBarUI::WM_SETCURSOR cursor query failed (error={})",
                    ::GetLastError());
            }
            ::SetCursor(::LoadCursorW(nullptr, drag_cursor ? IDC_SIZEALL : IDC_HAND));
            return TRUE;
        }
        case WM_MOVE:
            pos_ = PointFromLParam(lparam);
            HideTooltip();
            return 0;
        case WM_EXITSIZEMOVE:
            ClampToCurrentMonitor();
            if (pos_changed_callback_) {
                pos_changed_callback_(pos_);
            }
            return 0;
        case WM_DISPLAYCHANGE:
            if (const HWND owner = host_close_binding_.Owner()) {
                if (!FollowOwnerMonitor(owner, true)) Show(false);
            } else {
                ClampToCurrentMonitor();
            }
            return 0;
        case WM_DPICHANGED:
            OnDpiChanged(HIWORD(wparam), reinterpret_cast<const RECT*>(lparam));
            return 0;
        case WM_MOUSEMOVE:
        case WM_NCMOUSEMOVE:
            OnMouseMove(
                ClientPointFromLParam(hwnd, lparam, msg == WM_NCMOUSEMOVE),
                msg == WM_NCMOUSEMOVE);
            return 0;
        case WM_MOUSELEAVE:
        case WM_NCMOUSELEAVE:
            OnMouseLeave();
            return 0;
        case WM_LBUTTONDOWN:
            HideTooltip();
            OnLeftButtonDown(PointFromLParam(lparam));
            return 0;
        case WM_LBUTTONUP:
            OnLeftButtonUp(PointFromLParam(lparam));
            return 0;
        case WM_CAPTURECHANGED:
            left_button_down_ = false;
            pressed_zone_ = -1;
            drag_allowed_from_press_ = false;
            is_dragging_ = false;
            return 0;
        case WM_RBUTTONUP:
        case WM_NCRBUTTONUP:
            HideTooltip();
            OnRightButtonUp(ClientPointFromLParam(hwnd, lparam, msg == WM_NCRBUTTONUP));
            return 0;
        case WM_COMMAND:
            if (action_callback_) {
                action_callback_(static_cast<LangBarMenuId>(LOWORD(wparam)));
            }
            return 0;
        case WM_SETTINGCHANGE:
            UpdateDpiAndFonts(dpi_);
            [[fallthrough]];
        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
            RefreshAppearance();
            if (action_callback_) {
                action_callback_(LangBarMenuId::SyncMenuState);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            return PaintWindowClient(hwnd, [this](HDC hdc, const RECT& rc) noexcept { PaintBar(hdc, rc); });
        case WM_PRINTCLIENT: {
            RECT bounds{};
            if (wparam && ::GetClientRect(hwnd, &bounds)) PaintBar(reinterpret_cast<HDC>(wparam), bounds);
            return 0;
        }
        default:
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

LRESULT CALLBACK StatusBarUI::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* self = BindOrGetWindowUserData<StatusBarUI>(hwnd, msg, lparam);
    if (!self || msg == WM_NCCREATE) {
        return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    return self->HandleMessage(hwnd, msg, wparam, lparam);
}

} // namespace qiqi
