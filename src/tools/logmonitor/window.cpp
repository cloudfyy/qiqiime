// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/logmonitor/internal.h"
#include "tools/logmonitor/permissions.h"
#include "common/ui/theme.h"
#include "common/ui/window.h"
#include "common/version.h"
#include "common/ui/uiutil.h"
#include "common/ui/dlgutil.h"

#include <gsl/gsl>
#include <algorithm>
#include <bit>
#include <format>
#include <system_error>

namespace qiqi::monitor {
using enum ControlId;

void MonitorWindow::Impl::Failure(std::wstring_view operation, ULONG error) {
    diagnostics.Record(2, operation, error);
    const auto message = FormatToolWindowFailureMessage(
        operation, error, ui_language);
    operation_state.Set(
        ToolOperationOutcome{
            .status =
                ToolOperationStatus::Failed,
            .operation =
                "monitor.operation",
            .stage = "refresh",
            .result =
                ToolOperationHResult(error),
            .retryable = true});
    if (ready) {
        UpdateStatus();
    }
    ::MessageBoxW(hwnd, message.c_str(), GetUiStrings(ui_language).log_monitor_name, MB_OK | MB_ICONERROR);
}

LRESULT CALLBACK MonitorWindow::Impl::Procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) noexcept {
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
                0, kMonitorMinimumWindowSize.cx, kMonitorMinimumWindowSize.cy)) {
            return *handled;
        }
        switch (message) {
        case kToolConfigChangedMessage:
            self->config_subscription.RequestRefresh(window);
            return 0;
        case kToolConfigLoadedMessage:
            if (self->config_subscription.CompleteRefresh(window, wparam, lparam) && self->ready) self->RefreshDisplay();
            return 0;
        case WM_SIZE: self->Layout(); return 0;
        case WM_TIMER: if (self->ready) self->Tick(); return 0;
        case WM_COMMAND: if (self->ready) self->Command(LOWORD(wparam), HIWORD(wparam)); return 0;
        case WM_NOTIFY: if (self->ready && lparam) self->Notify(*reinterpret_cast<NMHDR*>(lparam)); return 0;
        case WM_CONTEXTMENU:
            if (self->ready && reinterpret_cast<HWND>(wparam) == self->Child(self->metrics_view ? MetricList : List)) {
                self->ShowListContextMenu(PointFromLParam(lparam));
                return 0;
            }
            break;
        case WM_DPICHANGED: {
            if (lparam) self->UpdateDpi(HIWORD(wparam), *reinterpret_cast<const RECT*>(lparam));
            return 0;
        }
        case WM_DISPLAYCHANGE:
            self->RecoverDisplay();
            return 0;
        case WM_SETTINGCHANGE:
            self->RefreshDisplay();
            if (wparam == SPI_SETWORKAREA) self->RecoverDisplay();
            [[fallthrough]];
        case WM_THEMECHANGED: case WM_SYSCOLORCHANGE: case WM_DWMCOLORIZATIONCOLORCHANGED:
            self->UpdateTheme();
            return 0;
        case WM_CLOSE:
            if (!self->collector.Stop()) { self->Tick(); return 0; }
            ::DestroyWindow(window);
            return 0;
        case WM_DESTROY: ::KillTimer(window, kMonitorRefreshTimerId); ::PostQuitMessage(0); return 0;
        case WM_NCDESTROY:
            if (self->owner->window_.Get() == window) std::ignore = self->owner->window_.Detach();
            self->hwnd = nullptr;
            self->ready = false;
            ::SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            break;
        default: break;
        }
    } catch (const std::bad_alloc&) {
        self->diagnostics.Record(2, L"GUI allocation failed", ERROR_NOT_ENOUGH_MEMORY);
        self->operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "monitor.operation",
                .stage = "refresh",
                .result = E_OUTOFMEMORY,
                .retryable = true});
        self->status_text.clear();
        ::SetWindowTextW(self->Child(Status), self->Text(L"内存不足，请查看工具诊断。", L"Out of memory; see diagnostics."));
    } catch (const std::system_error& error) {
        self->diagnostics.Record(2, L"GUI/export system error", gsl::narrow_cast<ULONG>(error.code().value()));
        self->operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "monitor.operation",
                .stage = "refresh",
                .result =
                    ToolOperationHResult(
                        gsl::narrow_cast<ULONG>(
                            error.code().value())),
                .retryable = true});
        self->status_text.clear();
        ::SetWindowTextW(self->Child(Status), self->Text(L"操作失败，请查看工具诊断；内存日志仍保留。", L"Operation failed; see diagnostics. Buffered records retained."));
    } catch (const std::exception&) {
        self->diagnostics.Record(2, L"GUI operation exception", ERROR_UNHANDLED_EXCEPTION);
        self->operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "monitor.operation",
                .stage = "refresh",
                .result = E_UNEXPECTED,
                .retryable = true});
        self->status_text.clear();
        ::SetWindowTextW(self->Child(Status), self->Text(L"操作失败，请查看工具诊断；内存日志仍保留。", L"Operation failed; see diagnostics. Buffered records retained."));
    }
    return ::DefWindowProcW(window, message, wparam, lparam);
}

#pragma warning(suppress : 26455) // Allocation failures reach the executable's startup error dialog.
MonitorWindow::MonitorWindow(CaptureStartApi api) : impl_(std::make_unique<Impl>(api)) { impl_->owner = this; }
MonitorWindow::~MonitorWindow() noexcept = default;

bool MonitorWindow::Create(HINSTANCE instance, std::optional<POINT> startup_point,
    std::optional<UiLanguage> language_override) {
    if (window_) return true;
    impl_->instance = instance;
    const auto config = LoadConfig();
    impl_->language_override = language_override;
    impl_->ui_language = ResolveUiLanguage(language_override.value_or(config.ui_language));
    const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    if (!::InitCommonControlsEx(&controls)) {
        impl_->Failure(L"InitCommonControlsEx", ERROR_DLL_INIT_FAILED);
        return false;
    }
    if (!dialog_detail::RegisterDialogWindowClass(instance, kWindowClass.data(), &Impl::Procedure,
            0, ::LoadIconW(instance, MAKEINTRESOURCEW(1)))) {
        impl_->Failure(L"RegisterClassEx", ::GetLastError());
        return false;
    }
    const auto title = FormatMonitorWindowTitle(impl_->ui_language);
    const auto monitor = startup_point ? QueryMonitorForPoint(*startup_point) : QueryActiveMonitor(nullptr);
    const auto rect = ComputeCenteredToolWindowRect(monitor, kMonitorInitialWindowSize.cx, kMonitorInitialWindowSize.cy, monitor.dpi);
    window_.Reset(::CreateWindowExW(0, kWindowClass.data(), title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VSCROLL,
        rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, instance, impl_.get()));
    if (!window_) {
        impl_->Failure(L"CreateWindowEx", ::GetLastError());
        return false;
    }
    impl_->hwnd = window_.Get();
    const auto subscription_result = impl_->config_subscription.Subscribe(impl_->hwnd);
    if (FAILED(subscription_result)) {
        impl_->diagnostics.Record(3, L"Subscribe to configuration changes", std::bit_cast<ULONG>(subscription_result));
    }
    if (!impl_->CreateControls(GetDisplayPreferences(config))) return false;
    impl_->UpdateDpi(impl_->theme.dpi, ComputeCenteredToolWindowRect(monitor,
        kMonitorInitialWindowSize.cx, kMonitorInitialWindowSize.cy, impl_->theme.dpi));
    impl_->Layout();
    impl_->Tick();
    return true;
}

int RunMonitor(HINSTANCE instance, int show, std::wstring_view command_line) {
    MonitorStartupOptions startup;
    const ULONG error = ParseMonitorStartupArguments(command_line, startup);
    if (error != ERROR_SUCCESS) {
        const auto language = ResolveUiLanguage(LoadConfig().ui_language);
        const auto message = FormatToolWindowFailureMessage(
            LocalizedUiText(
                language,
                L"日志监控启动参数无效。",
                L"Invalid log monitor startup arguments."),
            error,
            language);
        ::MessageBoxW(nullptr, message.c_str(), GetUiStrings(language).log_monitor_name, MB_OK | MB_ICONERROR);
        return 1;
    }
    const HRESULT apartment = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto uninitialize = gsl::finally([apartment]() noexcept {
        if (SUCCEEDED(apartment)) ::CoUninitialize();
    });
    MonitorWindow window;
    if (!window.Create(instance, startup.point, startup.language)) return 1;
    return RunToolWindowMessageLoop(window.Handle(), show);
}

} // namespace qiqi::monitor
