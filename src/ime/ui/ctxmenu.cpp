// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/fltbarbtn.h"
#include "common/config/config.h"
#include "common/support/guids.h"
#include "common/log/logger.h"
#include "common/ui/dpi.h"
#include "common/ui/theme.h"
#include "common/ui/skinui.h"
#include "common/ui/uiutil.h"
#include <windowsx.h>

#include <array>
#include <algorithm>
#include <cwchar>
#include <cstring>
#include <utility>

namespace qiqi {
namespace {

constexpr int kMenuFontSize = 14;
constexpr int kMenuMinimumWidth = 240;
constexpr int kMenuVerticalPadding = 4;
constexpr int kMenuItemHeight = 28;
constexpr int kComfortMenuItemHeight = 44;
constexpr int kMenuSeparatorHeight = 8;
constexpr int kMenuTextWidthReserve = 60;
constexpr int kMenuReferenceDpi = 96;
constexpr int kWorkAreaBorderAllowancePx = 2;
constexpr int kFitExtraAllowancePx = 2;
constexpr int kTextLeadingPaddingDivisor = 4;
constexpr int kTextTrailingPaddingDivisor = 2;
constexpr int kSeparatorInsetPx = 8;
constexpr int kSeparatorStrokeHeightPx = 1;
constexpr size_t kMenuTextCapacity = 256;

class QuickSettingsMenu final {
public:
    QuickSettingsMenu(const LangBarState& state, POINT point, const LangBarButton::ActionCallback& callback,
                      bool bottom)
        : state_(state), point_(point), callback_(callback), bottom_(bottom),
          app_container_(IsProcessAppContainer()) {}

    void Show() {
        const HINSTANCE instance = g_dll_instance ? g_dll_instance : ::GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = WndProc;
        wc.hInstance = instance;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kMenuWndClass;
        if (!::RegisterClassW(&wc) && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            QIQI_LOG_ERROR("Registering quick settings menu failed: {}", ::GetLastError());
            return;
        }
        const DWORD ex_style =
            WS_EX_TOPMOST |
            WS_EX_TOOLWINDOW |
            (app_container_
                ? WS_EX_NOACTIVATE
                : 0);
        hwnd_.Reset(::CreateWindowExW(ex_style, kMenuWndClass, L"QiQi Wubi",
                                      WS_POPUP | WS_BORDER | WS_CLIPCHILDREN, point_.x, point_.y, 1, 1, nullptr,
                                      nullptr, instance, this));
        if (!hwnd_) {
            QIQI_LOG_ERROR("Creating quick settings menu failed: {}", ::GetLastError());
            return;
        }
        if (!Refresh()) {
            QIQI_LOG_ERROR("Preparing quick settings menu failed");
            return;
        }
        {
            const HWND previous_focus = ::GetForegroundWindow();
            const auto close_menu = gsl::finally([&]() {
                const bool restore_focus = ::GetForegroundWindow() == hwnd_.Get();
                hwnd_.Reset();
                if (restore_focus && ::IsWindow(previous_focus)) {
                    ::SetForegroundWindow(previous_focus);
                }
            });
            ApplyDisplayThemeToWindow(hwnd_.Get(),
                ResolveImeSkinAppearance(state_.display, state_.skin_snapshot, SystemThemeSource::Windows).display);
            ::ShowWindow(
                hwnd_.Get(),
                app_container_
                    ? SW_SHOWNOACTIVATE
                    : SW_SHOW);
            if (!app_container_) {
                ::SetForegroundWindow(
                    hwnd_.Get());
                ::SetFocus(hwnd_.Get());
                MoveFocus(1);
            }
            MSG msg{};
            while (::IsWindowVisible(hwnd_.Get())) {
                const BOOL result = ::GetMessageW(&msg, nullptr, 0, 0);
                if (result <= 0) {
                    if (result == 0) {
                        ::PostQuitMessage(gsl::narrow_cast<int>(msg.wParam));
                    } else {
                        QIQI_LOG_ERROR("Quick settings message loop failed: {}", ::GetLastError());
                    }
                    break;
                }
                if ((msg.message == WM_LBUTTONDOWN || msg.message == WM_RBUTTONDOWN || msg.message == WM_MBUTTONDOWN ||
                     msg.message == WM_NCLBUTTONDOWN || msg.message == WM_NCRBUTTONDOWN) &&
                    msg.hwnd != hwnd_.Get() && !::IsChild(hwnd_.Get(), msg.hwnd)) {
                    ::ShowWindow(hwnd_.Get(), SW_HIDE);
                }
                if ((msg.hwnd == hwnd_.Get() || ::IsChild(hwnd_.Get(), msg.hwnd)) && msg.message == WM_KEYDOWN) {
                    if (msg.wParam == VK_ESCAPE) {
                        break;
                    }
                    if (msg.wParam == VK_DOWN || msg.wParam == VK_UP) {
                        MoveFocus(msg.wParam == VK_DOWN ? 1 : -1);
                        continue;
                    }
                    if (msg.wParam == VK_TAB) {
                        MoveFocus((::GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
                        continue;
                    }
                    if (msg.wParam == VK_RETURN || msg.wParam == VK_SPACE) {
                        Select(gsl::narrow_cast<UINT>(::GetDlgCtrlID(::GetFocus())));
                        continue;
                    }
                }
                if (msg.message == WM_MOUSEMOVE) {
                    const HWND hovered = ::IsChild(hwnd_.Get(), msg.hwnd) ? msg.hwnd : nullptr;
                    if (hovered != hovered_) {
                        if (hovered_) {
                            ::InvalidateRect(hovered_, nullptr, FALSE);
                        }
                        hovered_ = hovered;
                        if (hovered_) {
                            ::InvalidateRect(hovered_, nullptr, FALSE);
                        }
                    }
                }
                if (msg.message == WM_MOUSEWHEEL &&
                    (msg.hwnd == hwnd_.Get() || ::IsChild(hwnd_.Get(), msg.hwnd))) {
                    ScrollTo(scroll_offset_ - ::MulDiv(
                        GET_WHEEL_DELTA_WPARAM(msg.wParam), row_height_, WHEEL_DELTA));
                    continue;
                }
                if (!::IsDialogMessageW(hwnd_.Get(), &msg)) {
                    ::TranslateMessage(&msg);
                    ::DispatchMessageW(&msg);
                }
            }
        }
        // Close before invoking an action that can open another modal window.
        if (selected_ != LangBarMenuId::SyncMenuState) {
            callback_(selected_);
        }
    }

private:
    bool Refresh() {
        model_ = LangBarButton::BuildSharedMenuItems(state_);
        const auto monitor = QueryMonitorForPoint(point_, hwnd_.Get());
        const int count = gsl::narrow_cast<int>(model_.size());
        const int item_height = state_.display.easy_reading ? kComfortMenuItemHeight : kMenuItemHeight;
        int base_height = 2 * kMenuVerticalPadding;
        for (const auto& item : model_) {
            base_height += item.IsSeparator() ? kMenuSeparatorHeight : item_height;
        }
        const int available_height =
            std::max(1, gsl::narrow_cast<int>(monitor.work_area.bottom - monitor.work_area.top) - kWorkAreaBorderAllowancePx);
        // Only the default layout may shrink to fit; explicit large-text settings must be preserved.
        const UINT layout_dpi = state_.display.easy_reading ||
            state_.display.text_scale != UiTextScale::Percent100 ? monitor.dpi : std::min(
            monitor.dpi,
            gsl::narrow_cast<UINT>(std::max(1, ::MulDiv(
                std::max(1, available_height - count - kFitExtraAllowancePx), kMenuReferenceDpi, base_height))));
        const auto scale = [layout_dpi, this](int px) {
            return ScaleDisplayPx(px, layout_dpi, state_.display.text_scale);
        };
        row_height_ = scale(item_height);
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        if (!::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
            QIQI_LOG_ERROR("Quick settings menu font query failed (error={})", ::GetLastError());
            return false;
        }
        PreferLocalizedUiFontFace(metrics.lfMenuFont, state_.ui_language);
        metrics.lfMenuFont.lfHeight = -scale(kMenuFontSize);
        ScopedGdiHandle<HFONT> font;
        if (!font_ || std::memcmp(&font_description_, &metrics.lfMenuFont, sizeof(LOGFONTW)) != 0) {
            font = CreateGdiFont(metrics.lfMenuFont);
            if (!font) {
                return false;
            }
        }
        int width = scale(kMenuMinimumWidth);
        int y = scale(kMenuVerticalPadding);
        std::array<RECT, std::tuple_size_v<LangBarButton::MenuItems>> rows{};
        {
            const ScopedWindowDC dc(hwnd_.Get());
            if (!dc) {
                return false;
            }
            const ScopedSelectObject select_font(dc.Get(), font ? font.Get() : font_.Get());
            for (int i = 0; i < count; ++i) {
                const auto& item = model_.at(gsl::narrow_cast<size_t>(i));
                const int height = scale(item.IsSeparator() ? kMenuSeparatorHeight : item_height);
                rows.at(gsl::narrow_cast<size_t>(i)) = RECT{0, y, 0, y + height};
                y += height;
                if (item.IsSeparator()) {
                    continue;
                }
                SIZE text_size{};
                if (!::GetTextExtentPoint32W(dc.Get(), item.text, gsl::narrow_cast<int>(wcslen(item.text)), &text_size)) {
                    return false;
                }
                const int text_reserve = std::max(scale(kMenuTextWidthReserve), row_height_ +
                    row_height_ / kTextLeadingPaddingDivisor + row_height_ / kTextTrailingPaddingDivisor);
                width = std::max(width, gsl::narrow_cast<int>(text_size.cx) + text_reserve);
            }
        }
        for (const auto& item : model_) {
            if (item.IsSeparator()) {
                continue;
            }
            const UINT id = std::to_underlying(item.id);
            HWND button = ::GetDlgItem(hwnd_.Get(), gsl::narrow_cast<int>(id));
            if (!button) {
                button = ::CreateWindowExW(
                    0, L"BUTTON", item.text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 1, 1, hwnd_.Get(),
                    reinterpret_cast<HMENU>(gsl::narrow_cast<UINT_PTR>(id)),
                    reinterpret_cast<HINSTANCE>(::GetWindowLongPtrW(hwnd_.Get(), GWLP_HINSTANCE)), nullptr);
                if (!button) {
                    return false;
                }
            }
        }
        rows_ = rows;
        content_height_ = y + scale(kMenuVerticalPadding);
        viewport_height_ = std::min(content_height_, available_height);
        scroll_offset_ = std::clamp(scroll_offset_, 0, content_height_ - viewport_height_);
        const bool scrollable = content_height_ > viewport_height_;
        const int scrollbar_width = scrollable ? ::GetSystemMetricsForDpi(SM_CXVSCROLL, monitor.dpi) : 0;
        width += scrollbar_width;
        const int height = viewport_height_;
        width = std::min(width, gsl::narrow_cast<int>(
            monitor.work_area.right - monitor.work_area.left) - kWorkAreaBorderAllowancePx);
        RECT outer{0, 0, width, height};
        ::AdjustWindowRectEx(&outer, WS_POPUP | WS_BORDER, FALSE, WS_EX_TOPMOST | WS_EX_TOOLWINDOW);
        POINT position = point_;
        if (bottom_) {
            position.y -= outer.bottom - outer.top;
        }
        position =
            ClampPointToWorkArea(position, outer.right - outer.left, outer.bottom - outer.top, monitor.work_area);
        ::SetWindowPos(hwnd_.Get(), nullptr, position.x, position.y, outer.right - outer.left, outer.bottom - outer.top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
        if (scrollable && !scrollbar_) {
            scrollbar_ = ::CreateWindowExW(0, L"SCROLLBAR", L"", WS_CHILD | SBS_VERT, 0, 0, 0, 0,
                hwnd_.Get(), nullptr, reinterpret_cast<HINSTANCE>(
                    ::GetWindowLongPtrW(hwnd_.Get(), GWLP_HINSTANCE)), nullptr);
            if (!scrollbar_) return false;
        }
        if (scrollbar_) {
            ::MoveWindow(scrollbar_, width - scrollbar_width, 0, scrollbar_width, height, FALSE);
            ::ShowWindow(scrollbar_, scrollable ? SW_SHOWNA : SW_HIDE);
            UpdateScrollBar();
        }
        for (int i = 0; i < count; ++i) {
            const RECT row = rows.at(gsl::narrow_cast<size_t>(i));
            const auto& item = model_.at(gsl::narrow_cast<size_t>(i));
            if (!item.IsSeparator()) {
                const HWND button = ::GetDlgItem(hwnd_.Get(), gsl::narrow_cast<int>(std::to_underlying(item.id)));
                ::SetWindowTextW(button, item.text);
                ::EnableWindow(button, item.enabled);
                if (!PositionRow(button, row, width - scrollbar_width)) return false;
            }
        }
        // Publish the replacement only after fallible layout; keep the old font through the handoff.
        if (font) {
            std::swap(font_, font);
            font_description_ = metrics.lfMenuFont;
        }
        for (const auto& item : model_) {
            if (!item.IsSeparator()) {
                ::SendDlgItemMessageW(hwnd_.Get(), gsl::narrow_cast<int>(std::to_underlying(item.id)),
                    WM_SETFONT, reinterpret_cast<WPARAM>(font_.Get()), FALSE);
            }
        }
        ::RedrawWindow(hwnd_.Get(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        return true;
    }

    const LangBarMenuItem* FindItem(UINT id) const noexcept {
        const auto found = std::ranges::find(model_, id, [](const LangBarMenuItem& item) noexcept {
            return std::to_underlying(item.id);
        });
        return found == model_.end() ? nullptr : &*found;
    }

    void Select(UINT id) {
        const auto* item = FindItem(id);
        if (!item || item->IsSeparator() || !item->enabled) {
            return;
        }
        const auto action = item->id;
        if (LangBarButton::KeepsMenuOpen(action)) {
            callback_(action);
            if (!Refresh()) {
                QIQI_LOG_ERROR("Refreshing quick settings menu failed");
                ::ShowWindow(hwnd_.Get(), SW_HIDE);
            }
        } else {
            selected_ = action;
            ::ShowWindow(hwnd_.Get(), SW_HIDE);
        }
    }

    void MoveFocus(int step) {
        const int count = gsl::narrow_cast<int>(model_.size());
        const UINT current = gsl::narrow_cast<UINT>(::GetDlgCtrlID(::GetFocus()));
        int index = step > 0 ? -1 : 0;
        if (::IsChild(hwnd_.Get(), ::GetFocus())) {
            for (int i = 0; i < count; ++i) {
                if (std::to_underlying(model_.at(gsl::narrow_cast<size_t>(i)).id) == current) {
                    index = i;
                }
            }
        }
        for (int i = 0; i < count; ++i) {
            index = (index + step + count) % count;
            const auto& item = model_.at(gsl::narrow_cast<size_t>(index));
            if (!item.IsSeparator() && item.enabled) {
                const RECT row = rows_.at(gsl::narrow_cast<size_t>(index));
                if (row.top < scroll_offset_) ScrollTo(row.top);
                else if (row.bottom > scroll_offset_ + viewport_height_) {
                    ScrollTo(row.bottom - viewport_height_);
                }
                ::SetFocus(::GetDlgItem(hwnd_.Get(), gsl::narrow_cast<int>(std::to_underlying(item.id))));
                return;
            }
        }
    }

    ThemePalette Palette() const noexcept {
        const auto appearance = ResolveImeSkinAppearance(state_.display, state_.skin_snapshot, SystemThemeSource::Windows);
        ThemePalette palette = appearance.display.palette;
        palette.text_accent = state_.skin_snapshot && !appearance.display.high_contrast ?
            appearance.colors.Get(SkinColor::MenuHoverText) : palette.text_primary;
        if (state_.skin_snapshot && !appearance.display.high_contrast)
            palette.text_secondary = appearance.colors.Get(SkinColor::PageDisabledText);
        if (IsHighContrastEnabled()) {
            palette.window_bg = ::GetSysColor(COLOR_MENU);
            palette.text_primary = ::GetSysColor(COLOR_MENUTEXT);
            palette.text_accent = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
            palette.hover_bg = ::GetSysColor(COLOR_HIGHLIGHT);
            palette.border_color = ::GetSysColor(COLOR_MENUTEXT);
        }
        return palette;
    }

    bool PositionRow(HWND button, const RECT& row, int width) const {
        const int top = row.top - scroll_offset_;
        const int height = row.bottom - row.top;
        if (!::SetWindowPos(button, nullptr, 0, top, width, height,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOREDRAW)) {
            QIQI_LOG_WARN("Quick settings row positioning failed (error={})", ::GetLastError());
            return false;
        }
        ScopedGdiHandle<HRGN> region(::CreateRectRgn(
            0, std::clamp(-top, 0, height), width, std::clamp(viewport_height_ - top, 0, height)));
        if (!region || !::SetWindowRgn(button, region.Get(), FALSE)) {
            QIQI_LOG_WARN("Quick settings row clipping failed (error={})", ::GetLastError());
            return false;
        }
        std::ignore = region.Detach();
        return true;
    }

    void UpdateScrollBar() const noexcept {
        if (!scrollbar_) return;
        SCROLLINFO info{};
        info.cbSize = sizeof(info);
        info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        info.nMax = content_height_ - 1;
        info.nPage = gsl::narrow_cast<UINT>(viewport_height_);
        info.nPos = scroll_offset_;
        ::SetScrollInfo(scrollbar_, SB_CTL, &info, TRUE);
    }

    void ScrollTo(int offset) {
        const int next = std::clamp(offset, 0, content_height_ - viewport_height_);
        if (next == scroll_offset_) return;
        RECT client{};
        if (!::GetClientRect(hwnd_.Get(), &client)) {
            QIQI_LOG_WARN("Quick settings scroll bounds query failed (error={})", ::GetLastError());
            return;
        }
        if (scrollbar_) {
            RECT scrollbar{};
            if (!::GetWindowRect(scrollbar_, &scrollbar)) {
                QIQI_LOG_WARN("Quick settings scrollbar bounds query failed (error={})", ::GetLastError());
                return;
            }
            client.right -= scrollbar.right - scrollbar.left;
        }
        scroll_offset_ = next;
        for (size_t index = 0; index < model_.size(); ++index) {
            const auto& item = model_.at(index);
            if (!item.IsSeparator() && !PositionRow(
                ::GetDlgItem(hwnd_.Get(), gsl::narrow_cast<int>(std::to_underlying(item.id))),
                rows_.at(index), client.right)) return;
        }
        UpdateScrollBar();
        ::RedrawWindow(hwnd_.Get(), nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    void DrawItem(const DRAWITEMSTRUCT& item) const noexcept {
        const ScopedSaveDC save_dc(item.hDC);
        if (!save_dc) {
            QIQI_LOG_ERROR("Saving quick settings drawing context failed: {}", ::GetLastError());
            return;
        }
        const ScopedGdiHandle<HRGN> clip(::CreateRectRgn(0, 0, 0, 0));
        if (!clip || ::GetWindowRgn(item.hwndItem, clip.Get()) == ERROR ||
            ::ExtSelectClipRgn(item.hDC, clip.Get(), RGN_AND) == ERROR) {
            QIQI_LOG_ERROR("Quick settings drawing clip failed: {}", ::GetLastError());
            return;
        }
        const auto palette = Palette();
        const bool selected = (item.itemState & (ODS_SELECTED | ODS_FOCUS)) || item.hwndItem == hovered_;
        const bool disabled = (item.itemState & ODS_DISABLED) != 0;
        const ScopedGdiHandle<HBRUSH> background(::CreateSolidBrush(selected ? palette.hover_bg : palette.window_bg));
        ::FillRect(item.hDC, &item.rcItem, background.Get());
        ::SetBkMode(item.hDC, TRANSPARENT);
        const bool skin_active = state_.skin_snapshot && !IsHighContrastEnabled() &&
            state_.display.theme != UiTheme::HighContrast;
        ::SetTextColor(item.hDC, disabled ? (skin_active ? palette.text_secondary : ::GetSysColor(COLOR_GRAYTEXT))
                                          : (selected ? palette.text_accent : palette.text_primary));
        const ScopedSelectObject select_font(item.hDC, font_.Get());
        RECT text_rect = item.rcItem;
        const int gutter = item.rcItem.bottom - item.rcItem.top;
        text_rect.left += gutter + gutter / kTextLeadingPaddingDivisor;
        text_rect.right -= gutter / kTextTrailingPaddingDivisor;
        std::array<wchar_t, kMenuTextCapacity> text{};
        ::GetWindowTextW(item.hwndItem, text.data(), gsl::narrow_cast<int>(text.size()));
        ::DrawTextW(item.hDC, text.data(), -1, &text_rect,
                    DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        const auto* menu_item = FindItem(item.CtlID);
        if (menu_item && menu_item->checked) {
            RECT check = item.rcItem;
            check.right = check.left + gutter;
            ::DrawTextW(item.hDC, L"\x2713", 1, &check, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        if (item.itemState & ODS_FOCUS) {
            if (skin_active) {
                const ScopedGdiHandle<HBRUSH> focus(::CreateSolidBrush(palette.focus_color));
                RECT bounds = item.rcItem;
                ::InflateRect(&bounds, -1, -1);
                if (focus) ::FrameRect(item.hDC, &bounds, focus.Get());
                else QIQI_LOG_WARN("Quick settings focus brush failed (error={})", ::GetLastError());
            } else {
                ::DrawFocusRect(item.hDC, &item.rcItem);
            }
        }
    }

    void PaintMenu(HDC hdc, const RECT& rect) const {
        const auto palette = Palette();
        const ScopedGdiHandle<HBRUSH> background(::CreateSolidBrush(palette.window_bg));
        const ScopedGdiHandle<HBRUSH> line(::CreateSolidBrush(palette.border_color));
        ::FillRect(hdc, &rect, background.Get());
        for (size_t i = 0; i < model_.size(); ++i) {
            if (!model_.at(i).IsSeparator()) {
                continue;
            }
            RECT row = rows_.at(i);
            ::OffsetRect(&row, 0, -scroll_offset_);
            const int y = (row.top + row.bottom) / 2;
            const RECT separator{
                rect.left + kSeparatorInsetPx, y, rect.right - kSeparatorInsetPx, y + kSeparatorStrokeHeightPx};
            ::FillRect(hdc, &separator, line.Get());
        }
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
        auto* self = BindOrGetWindowUserData<QuickSettingsMenu>(hwnd, msg, lparam);
        if (!self) {
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        }
        switch (msg) {
            case WM_COMMAND:
                if (HIWORD(wparam) == BN_CLICKED) {
                    self->Select(LOWORD(wparam));
                }
                return 0;
            case WM_DRAWITEM:
                if (lparam) {
                    self->DrawItem(*reinterpret_cast<const DRAWITEMSTRUCT*>(lparam));
                }
                return TRUE;
            case WM_VSCROLL:
                if (reinterpret_cast<HWND>(lparam) == self->scrollbar_) {
                    switch (LOWORD(wparam)) {
                        case SB_LINEUP: self->ScrollTo(self->scroll_offset_ - self->row_height_); break;
                        case SB_LINEDOWN: self->ScrollTo(self->scroll_offset_ + self->row_height_); break;
                        case SB_PAGEUP: self->ScrollTo(self->scroll_offset_ - self->viewport_height_); break;
                        case SB_PAGEDOWN: self->ScrollTo(self->scroll_offset_ + self->viewport_height_); break;
                        case SB_TOP: self->ScrollTo(0); break;
                        case SB_BOTTOM: self->ScrollTo(self->content_height_); break;
                        case SB_THUMBPOSITION:
                        case SB_THUMBTRACK: {
                            SCROLLINFO info{};
                            info.cbSize = sizeof(info);
                            info.fMask = SIF_TRACKPOS;
                            if (::GetScrollInfo(self->scrollbar_, SB_CTL, &info)) {
                                self->ScrollTo(info.nTrackPos);
                            } else {
                                QIQI_LOG_WARN("Quick settings scroll position query failed (error={})",
                                    ::GetLastError());
                            }
                            break;
                        }
                        default: break;
                    }
                }
                return 0;
            case WM_ACTIVATE:
                if (LOWORD(wparam) == WA_INACTIVE) {
                    ::ShowWindow(hwnd, SW_HIDE);
                }
                return 0;
            case WM_CLOSE:
                ::ShowWindow(hwnd, SW_HIDE);
                return 0;
            case WM_SETTINGCHANGE:
            case WM_THEMECHANGED:
            case WM_DPICHANGED:
                if (!self->Refresh()) {
                    QIQI_LOG_ERROR("Refreshing quick settings menu failed");
                    ::ShowWindow(hwnd, SW_HIDE);
                    return 0;
                }
                ApplyDisplayThemeToWindow(hwnd,
                    ResolveImeSkinAppearance(self->state_.display, self->state_.skin_snapshot,
                        SystemThemeSource::Windows).display);
                ::RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
                return 0;
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT:
                return PaintWindowClient(hwnd, [self](HDC hdc, const RECT& rc) { self->PaintMenu(hdc, rc); });
            default:
                return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        }
    }

    const LangBarState& state_;
    POINT point_;
    const LangBarButton::ActionCallback callback_;
    bool bottom_;
    bool app_container_ = false;
    LangBarButton::MenuItems model_{};
    ScopedGdiHandle<HFONT> font_;
    LOGFONTW font_description_{};
    std::array<RECT, std::tuple_size_v<LangBarButton::MenuItems>> rows_{};
    HWND hovered_ = nullptr;
    LangBarMenuId selected_ = LangBarMenuId::SyncMenuState;
    int content_height_ = 0;
    int viewport_height_ = 0;
    int scroll_offset_ = 0;
    int row_height_ = 0;
    HWND scrollbar_ = nullptr;
    // Destroy the window and its controls before their font and drawing state.
    ScopedWindow hwnd_;
};

} // namespace

void LangBarButton::ShowSharedPopupMenu(const LangBarState& state, POINT screen_pt, const ActionCallback& callback,
                                        bool align_bottom) {
    if (callback) {
        QuickSettingsMenu(state, screen_pt, callback, align_bottom).Show();
    }
}

} // namespace qiqi
