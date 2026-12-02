// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/dictmgr/internal.h"

#include <gsl/gsl>
#include <utility>

namespace qiqi::dict_manager {
using enum ControlId;
namespace layout = dict_manager_layout;

LRESULT CALLBACK DictManagerWindow::Impl::ListProcedure(
    HWND window, UINT message, WPARAM wparam, LPARAM lparam,
    UINT_PTR subclass, DWORD_PTR context) noexcept {
    auto* self = reinterpret_cast<Impl*>(context);
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, ListProcedure, subclass);
    } else if (
        message == WM_GETDLGCODE &&
        self &&
        self->ready &&
        self->editor.Active() &&
        wparam == VK_TAB) {
        return ::DefSubclassProc(
                   window,
                   message,
                   wparam,
                   lparam) |
            DLGC_WANTTAB;
    } else if (message == WM_KEYDOWN && self && self->ready) {
        try {
            if ((::GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                if (wparam == 'C' || wparam == VK_INSERT) {
                    self->CopySelection();
                    return 0;
                }
                if (wparam == 'A') {
                    self->SelectAllRows();
                    return 0;
                }
            } else if (wparam == VK_DELETE) {
                self->Command(std::to_underlying(Delete), 0);
                return 0;
            } else if (wparam == VK_SPACE) {
                self->ToggleRowSelection(ListView_GetNextItem(window, -1, LVNI_FOCUSED));
                return 0;
            } else if (wparam == VK_F2) {
                self->BeginEdit(ListView_GetNextItem(window, -1, LVNI_FOCUSED), std::to_underlying(ColumnId::Word));
                return 0;
            } else if (wparam == VK_RETURN) {
                self->BeginEdit(
                    ListView_GetNextItem(
                        window,
                        -1,
                        LVNI_FOCUSED),
                    std::to_underlying(
                        ColumnId::Word));
                return 0;
            } else if (wparam == VK_TAB && self->editor.Active()) {
                ::SetFocus(
                    self->Child(
                        (::GetKeyState(VK_SHIFT) &
                            0x8000) != 0
                        ? InlineSave
                        : EditCodeInput));
                return 0;
            } else if (wparam == VK_ESCAPE && self->editor.Active()) {
                self->CancelEditing();
                return 0;
            }
        } catch (const std::exception&) {
            QIQI_LOG_CAT_ERROR(log::Keyword::Dictionary, "DictManager ListProcedure shortcut failed with an exception");
            return 0;
        }
    } else if (message == WM_NOTIFY && self) {
        if (const auto drawn = TryCustomDrawDarkListViewHeader(window, lparam, self->font.Get(), self->theme)) {
            return *drawn;
        }
    }
    RowHit activate;
    bool button_mouse_handled = false;
    if (self && self->ready) {
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_LBUTTONDBLCLK) {
            const RowHit hit = self->HitRowButton(PointFromLParam(lparam));
            if (message != WM_LBUTTONUP) {
                self->pressed_button = hit;
                if (hit.action != RowAction::None) {
                    ::SetFocus(window);
                    ::SetCapture(window);
                    if (::GetCapture() != window) {
                        self->pressed_button = {};
                        ReportCommandError(self, "SetCapture(row button)", ERROR_SUCCESS);
                    }
                    button_mouse_handled = true;
                }
            } else {
                const RowHit pressed = self->pressed_button;
                if (pressed.action != RowAction::None) {
                    self->CancelRowPress();
                    if (hit == pressed) activate = hit;
                    button_mouse_handled = true;
                }
            }
        } else if (message == WM_CAPTURECHANGED || message == WM_CANCELMODE) {
            self->CancelRowPress();
        }
    }
    const LRESULT result = button_mouse_handled ? 0 : ::DefSubclassProc(window, message, wparam, lparam);
    if (self && self->ready && activate.action != RowAction::None) {
        try {
            self->ExecuteRowAction(activate);
        } catch (const std::exception&) {
            QIQI_LOG_ERROR("DictManager row button operation failed with an exception");
            ::SetWindowTextW(self->Child(Status),
                self->Text(L"词条操作失败，请检查词库状态后重试。",
                    L"Entry operation failed; check dictionary state before retrying."));
        }
    }
    if (self && self->ready && (message == WM_HSCROLL || message == WM_VSCROLL ||
            message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL || message == WM_SIZE ||
            message == WM_NOTIFY || message == LVM_SCROLL || message == LVM_ENSUREVISIBLE)) {
        self->PositionEditor();
    }
    return result;
}

LRESULT CALLBACK DictManagerWindow::Impl::EditorProcedure(
    HWND window, UINT message, WPARAM wparam, LPARAM lparam,
    UINT_PTR subclass, DWORD_PTR context) noexcept {
    auto* self = reinterpret_cast<Impl*>(context);
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, EditorProcedure, subclass);
    } else if (self) {
        if (message == WM_IME_STARTCOMPOSITION) self->ime_composing = true;
        if (message == WM_IME_ENDCOMPOSITION) self->ime_composing = false;
        if (message == WM_SETFOCUS) {
            self->last_editor_focus =
                window == self->Child(EditCodeInput)
                ? EditCodeInput
                : EditWordInput;
        }
        if (message == WM_GETDLGCODE &&
            (wparam == VK_RETURN ||
             wparam == VK_ESCAPE ||
             wparam == VK_TAB)) {
            return ::DefSubclassProc(window, message, wparam, lparam) | DLGC_WANTMESSAGE;
        }
        if (message == WM_CHAR && !self->ime_composing && (wparam == VK_RETURN || wparam == VK_ESCAPE)) return 0;
        if (message == WM_KEYDOWN &&
            !self->ime_composing &&
            wparam == VK_TAB) {
            const bool previous =
                (::GetKeyState(VK_SHIFT) &
                 0x8000) != 0;
            ControlId target = EditWordInput;
            if (window == self->Child(EditCodeInput)) {
                target = previous
                    ? List
                    : EditWordInput;
            } else if (
                window ==
                self->Child(EditWordInput)) {
                target = previous
                    ? EditCodeInput
                    : InlineSave;
            } else if (
                window ==
                self->Child(InlineSave)) {
                target = previous
                    ? EditWordInput
                    : List;
            }
            ::SetFocus(self->Child(target));
            return 0;
        }
        if (message == WM_KEYDOWN && !self->ime_composing && (wparam == VK_RETURN || wparam == VK_ESCAPE)) {
            try {
                if (wparam == VK_RETURN) self->ExecuteAddOrUpdate();
                else self->CancelEditing();
            } catch (const std::exception&) {
                QIQI_LOG_ERROR("DictManager inline editor keyboard operation failed");
                ::SetWindowTextW(self->Child(Status), self->Text(L"编辑操作失败，请重试。", L"Edit operation failed; please retry."));
            }
            return 0;
        }
    }
    return ::DefSubclassProc(window, message, wparam, lparam);
}

LRESULT CALLBACK DictManagerWindow::Impl::Procedure(
    HWND window, UINT message, WPARAM wparam, LPARAM lparam) noexcept {
    auto* self = BindOrGetWindowUserData<Impl>(window, message, lparam);
    if (!self || message == WM_NCCREATE) return ::DefWindowProcW(window, message, wparam, lparam);
    try {
        if (self->viewport.Handle(window, message, wparam, lparam, self->theme)) {
            self->Layout();
            if (message == WM_VSCROLL || message == WM_MOUSEWHEEL) return 0;
        }
        if (const auto handled = self->command_ui.HandleMessage(window, message, wparam, lparam, self->theme)) {
            return *handled;
        }
        if (const auto handled = HandleFluentToolWindowMessage(
                window, message, wparam, lparam, self->theme,
                0, layout::kMinimumWindowWidth, layout::kMinimumWindowHeight)) {
            return *handled;
        }
        switch (message) {
        case kToolConfigChangedMessage:
            self->config_subscription.RequestRefresh(window);
            return 0;
        case kToolConfigLoadedMessage:
            if (self->config_subscription.CompleteRefresh(window, wparam, lparam) && self->ready) self->Tick();
            return 0;
        case WM_SIZE:
            self->Layout();
            return 0;
        case WM_TIMER:
            if (self->ready &&
                wparam == kSearchFilterTimerId) {
                ::KillTimer(
                    window,
                    kSearchFilterTimerId);
                self->Refilter();
                self->UpdateStatus();
            } else if (self->ready &&
                       wparam == kRefreshTimerId) {
                self->Tick();
            }
            return 0;
        case WM_COMMAND:
            if (self->ready) self->Command(LOWORD(wparam), HIWORD(wparam));
            return 0;
        case WM_NOTIFY:
            if (self->ready && lparam) return self->Notify(*reinterpret_cast<NMHDR*>(lparam));
            return 0;
        case WM_CONTEXTMENU:
            if (self->ready && reinterpret_cast<HWND>(wparam) == self->Child(List)) {
                self->ShowListContextMenu(PointFromLParam(lparam));
                return 0;
            }
            break;
        case WM_DPICHANGED:
            if (lparam) self->UpdateDpi(HIWORD(wparam), *reinterpret_cast<const RECT*>(lparam));
            return 0;
        case WM_DISPLAYCHANGE:
            self->RecoverDisplay();
            return 0;
        case WM_SETTINGCHANGE:
            if (wparam == SPI_SETWORKAREA) self->RecoverDisplay();
            if (self->ready) self->RefreshDisplay(LoadConfig());
            [[fallthrough]];
        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            self->UpdateTheme();
            return 0;
        case WM_CLOSE:
            ::DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            ::KillTimer(window, kRefreshTimerId);
            ::KillTimer(
                window,
                kSearchFilterTimerId);
            ::PostQuitMessage(0);
            return 0;
        case WM_NCDESTROY:
            if (self->owner->window_.Get() == window) std::ignore = self->owner->window_.Detach();
            self->hwnd = nullptr;
            self->ready = false;
            ::SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            break;
        default:
            break;
        }
    } catch (const std::exception&) {
        QIQI_LOG_ERROR("DictManager window operation failed with an exception");
        self->operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "dictionary.ui",
                .stage = "refresh",
                .result = E_UNEXPECTED,
                .retryable = true});
        ::SetWindowTextW(
            self->Child(Status),
            self->Text(L"操作发生异常，请重试。", L"Operation failed with an exception."));
    }
    return ::DefWindowProcW(window, message, wparam, lparam);
}

} // namespace qiqi::dict_manager
