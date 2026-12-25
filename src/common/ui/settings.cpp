// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/ui/settings.h"
#include "common/ui/settingsuri.h"

#include "common/config/config.h"
#include "common/support/comobj.h"
#include "common/ui/controls.h"
#include "common/ui/dlgutil.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "common/ui/theme.h"
#include "common/ui/toast.h"

#include <shellapi.h>
#include <ctxtcall.h>
#include <windows.system.h>
#include <wrl/wrappers/corewrappers.h>
#include <array>
#include <atomic>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <system_error>

namespace qiqi {
namespace {

using Microsoft::WRL::ComPtr;

constexpr int kToastWidth = 440;
constexpr int kToastHeight = 88;
constexpr int kToastWorkAreaInset = 20;
constexpr UINT_PTR kToastTimerId = 1;
constexpr UINT kToastDurationMs = 3000;
constexpr int kToastCardInset = 8;
constexpr RECT kToastTextInsets{34, 18, 24, 18};
constexpr UINT kUpdateToastLanguageMessage = WM_APP + 1;
constexpr std::wstring_view kSettingsExecutable =
    L"QiQiIMESettings.exe";
constexpr std::wstring_view kSettingsProtocol =
    L"qiqiime-settings:";

thread_local SettingsLauncherForTest settings_launcher_for_test =
    nullptr;
thread_local SettingsProtocolLauncherForTest protocol_launcher_for_test = nullptr;
std::atomic<ToastNoticeCooldown> g_toast_notice_cooldown{
    ToastNoticeCooldown::OneDay};
std::atomic<ULONGLONG> g_last_passive_toast_tick{0};
std::atomic<SettingsToastClockForTest>
    g_settings_toast_clock_for_test{nullptr};

constexpr bool IsPassiveToast(
    SettingsToastKind kind) noexcept {
    switch (kind) {
    case SettingsToastKind::SaveFailure:
    case SettingsToastKind::NotificationFailure:
    case SettingsToastKind::LaunchFailure:
    case SettingsToastKind::AddUserWordFailure:
    case SettingsToastKind::DictionaryEditFailure:
    case SettingsToastKind::EmojiLoading:
    case SettingsToastKind::EmojiUnavailable:
        return false;
    default:
        return true;
    }
}

constexpr ULONGLONG ToastCooldownMilliseconds(
    ToastNoticeCooldown cooldown) noexcept {
    switch (cooldown) {
    case ToastNoticeCooldown::EveryTime:
        return 0;
    case ToastNoticeCooldown::FiveMinutes:
        return 5 * 60 * 1'000;
    case ToastNoticeCooldown::OneHour:
        return 60 * 60 * 1'000;
    case ToastNoticeCooldown::OneDay:
    default:
        return 24 * 60 * 60 * 1'000;
    }
}

ULONGLONG SettingsToastTick() noexcept {
    const auto clock =
        g_settings_toast_clock_for_test.load(
            std::memory_order_acquire);
    return clock
        ? clock()
        : ::GetTickCount64();
}

bool TryClaimPassiveToast() noexcept {
    const ULONGLONG cooldown =
        ToastCooldownMilliseconds(
            g_toast_notice_cooldown.load(
                std::memory_order_acquire));
    if (cooldown == 0) {
        return true;
    }
    const ULONGLONG now =
        SettingsToastTick();
    const ULONGLONG stored =
        now == (
            std::numeric_limits<ULONGLONG>::
                max)()
            ? now
            : now + 1;
    ULONGLONG previous =
        g_last_passive_toast_tick.load(
            std::memory_order_acquire);
    for (;;) {
        if (previous != 0 &&
            now >= previous - 1 &&
            now - (previous - 1) <
                cooldown) {
            return false;
        }
        if (g_last_passive_toast_tick
                .compare_exchange_weak(
                    previous,
                    stored,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
            return true;
        }
    }
}

struct ToastContext {
    UiLanguage language = UiLanguage::Auto;
    SettingsToastKind kind = SettingsToastKind::SaveFailure;
    FluentD2DThemeContext d2d;
    bool holds_module_reference = false;
};

const wchar_t* GetToastText(
    UiLanguage language, SettingsToastKind kind) noexcept {
    const auto& str = GetUiStrings(language);
    switch (kind) {
        case SettingsToastKind::SaveFailure:
            return str.quick_settings_save_failed;
        case SettingsToastKind::NotificationFailure:
            return str.quick_settings_notify_failed;
        case SettingsToastKind::LaunchFailure:
            return str.quick_settings_open_failed;
        case SettingsToastKind::FullCodeUnavailable:
            return str.dlg_full_code_unavailable;
        case SettingsToastKind::PinyinUnavailable:
            return str.dlg_pinyin_unavailable;
        case SettingsToastKind::ConversionUnavailable:
            return str.dlg_conversion_unavailable;
        case SettingsToastKind::CharacterSetUnavailable:
            return str.dlg_character_set_unavailable;
        case SettingsToastKind::ReadOnlyEnvironment:
            return str.ime_readonly_environment;
        case SettingsToastKind::BuiltinEnvironment:
            return str.ime_builtin_environment;
        case SettingsToastKind::DictionaryWriteFailure:
            return str.ime_dictionary_write_failed;
        case SettingsToastKind::UserDictionaryUnavailable:
            return str.ime_user_dictionary_unavailable;
        case SettingsToastKind::DictionarySyncFailure:
            return str.ime_dictionary_sync_failed;
        case SettingsToastKind::PrimaryDictionaryRetained:
            return str.ime_primary_dictionary_retained;
        case SettingsToastKind::PrimaryDictionaryFallback:
            return str.ime_primary_dictionary_fallback;
        case SettingsToastKind::PrimaryDictionaryUnavailable:
            return str.ime_primary_dictionary_unavailable;
        case SettingsToastKind::ExtraDictionaryUnavailable:
            return str.ime_extra_dictionary_unavailable;
        case SettingsToastKind::PrimaryDictionaryPublishFailure:
            return str.ime_primary_dictionary_publish_failed;
        case SettingsToastKind::ConfigRefreshFailure:
            return str.ime_config_refresh_failed;
        case SettingsToastKind::AddUserWordFailure:
            return str.ime_add_user_word_failed;
        case SettingsToastKind::DictionaryEditFailure:
            return str.ime_dictionary_edit_failed;
        case SettingsToastKind::EmojiLoading:
            return LocalizedUiText(language, L"正在加载表情，请稍后重试。", L"Emoji is loading. Try again shortly.");
        case SettingsToastKind::EmojiUnavailable:
            return LocalizedUiText(language, L"表情数据不可用，请检查安装。", L"Emoji data is unavailable. Check the installation.");
        case SettingsToastKind::EmojiHotkeyUnavailable:
            return LocalizedUiText(language, L"无法注册表情热键，仍可使用浮动工具条。", L"Emoji shortcut unavailable. Use the floating toolbar.");
        default:
            QIQI_LOG_ERROR("Unknown Settings toast kind");
            return nullptr;
    }
}

void ApplyToastLanguage(
    HWND hwnd, ToastContext& context, UiLanguage language) noexcept {
    context.language = language;
    LOGFONTW face{};
    if (TryGetLocalizedUiFont(language, face)) {
        context.d2d.UpdateAppearance(context.d2d.dpi, context.d2d.display_preferences, face);
    }
    ::SetWindowTextW(
        hwnd, GetToastText(context.language, context.kind));
    ::InvalidateRect(hwnd, nullptr, TRUE);
}

void PaintToast(
    HDC dc, const RECT& bounds, const ToastContext& context) noexcept {
    if (!context.d2d.d2d_target) return;
    const ScopedD2DDcDraw draw(
        context.d2d.d2d_target.Get(), dc, bounds);
    if (!draw) return;
    const bool dark = IsSystemDarkTheme();
    const auto scale = [&context](int px) noexcept {
        return context.d2d.ScaleF(px);
    };
    context.d2d.d2d_target->Clear(
        ColorRefToD2DColor(
            dark ? kDarkWindowBg : kLightCaptionBg));
    const std::array<FluentCardSpec, 1> cards{{
        {D2D1::RectF(
             scale(kToastCardInset),
             scale(kToastCardInset),
             static_cast<float>(bounds.right) -
                 scale(kToastCardInset),
             static_cast<float>(bounds.bottom) -
                 scale(kToastCardInset)),
         nullptr,
         nullptr}
    }};
    DrawFluentCardGroup(
        context.d2d, cards, false, dark);
    const auto text_brush = CreateSolidBrush(
        context.d2d.d2d_target.Get(),
        ColorRefToD2DColor(
            dark ? kDarkTextColor : kLightTextColor));
    const wchar_t* const text =
        GetToastText(context.language, context.kind);
    if (context.d2d.fmt_body && text_brush && text) {
        context.d2d.d2d_target->DrawText(
            text,
            gsl::narrow_cast<UINT32>(std::wcslen(text)),
            context.d2d.fmt_body.Get(),
            D2D1::RectF(
                scale(kToastTextInsets.left),
                scale(kToastTextInsets.top),
                static_cast<float>(bounds.right) -
                    scale(kToastTextInsets.right),
                static_cast<float>(bounds.bottom) -
                    scale(kToastTextInsets.bottom)),
            text_brush.Get(),
            D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

LRESULT CALLBACK ToastWndProc(
    HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* context =
        BindOrGetWindowUserData<ToastContext>(
            hwnd, message, lparam);
    if (!context || message == WM_NCCREATE) {
        return ::DefWindowProcW(
            hwnd, message, wparam, lparam);
    }
    switch (message) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_PAINT:
            return PaintWindowClient(
                hwnd,
                [context](HDC dc, const RECT& bounds) noexcept {
                    PaintToast(dc, bounds, *context);
                });
        case WM_PRINTCLIENT: {
            RECT bounds{};
            ::GetClientRect(hwnd, &bounds);
            PaintToast(
                reinterpret_cast<HDC>(wparam),
                bounds,
                *context);
            return 0;
        }
        case WM_THEMECHANGED:
            context->d2d.RefreshThemeBrushes();
            ::SetWindowTextW(
                hwnd,
                GetToastText(
                    context->language, context->kind));
            ::InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        case WM_SETTINGCHANGE:
            ApplyToastLanguage(hwnd, *context, context->language);
            return 0;
        case kUpdateToastLanguageMessage:
            if (const auto language = dialog_detail::DecodeDialogLanguage(wparam)) {
                ApplyToastLanguage(hwnd, *context, *language);
            }
            return 0;
        case WM_TIMER:
            if (wparam == kToastTimerId) {
                ::KillTimer(hwnd, kToastTimerId);
                ::DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_NCDESTROY: {
            ::SetWindowLongPtrW(
                hwnd, GWLP_USERDATA, 0);
            const std::unique_ptr<ToastContext> owned(context);
            if (owned->holds_module_reference) {
                --g_com_object_count;
            }
            return ::DefWindowProcW(
                hwnd, message, wparam, lparam);
        }
        default:
            break;
    }
    return ::DefWindowProcW(
        hwnd, message, wparam, lparam);
}

using SettingsLaunchOperation = ABI::Windows::Foundation::IAsyncOperation<bool>;
using SettingsLaunchHandler = ABI::Windows::Foundation::IAsyncOperationCompletedHandler<bool>;

class SettingsLaunchCompletion final
    : public ComObjectBase<SettingsLaunchCompletion, SettingsLaunchHandler, IAgileObject> {
public:
    SettingsLaunchCompletion(
        UiLanguage language, ComPtr<IContextCallback> context) noexcept
        : language_(language), context_(std::move(context)) {}

    STDMETHODIMP Invoke(
        SettingsLaunchOperation* operation,
        ABI::Windows::Foundation::AsyncStatus) noexcept override {
        const ScopedComModuleCall module_call;
        if (!log::CheckHResult(module_call.Result(), "SettingsUri::CompletionModule")) {
            return module_call.Result();
        }
        const ComPtr<SettingsLaunchCompletion> self(this);
        boolean launched = false;
        #pragma warning(suppress : 26447) // WinRT reports completion failures through HRESULT.
        const HRESULT result = operation ? operation->GetResults(&launched) : E_POINTER;
        if (SUCCEEDED(result) && launched) {
            QIQI_LOG_INFO("Settings WinRT URI launch completed");
            return S_OK;
        }
        if (FAILED(result)) {
            std::ignore = log::CheckHResult(result, "SettingsUri::GetResults");
        } else {
            QIQI_LOG_WARN("Settings WinRT URI launch did not open a handler (launched=false)");
        }
        ComCallData data{};
        data.pUserDefined = std::addressof(language_);
        #pragma warning(suppress : 26447) // COM dispatch reports a disconnected origin apartment through HRESULT.
        const HRESULT notified = context_->ContextCallback(
            &ShowFailure, &data, IID_ICallbackWithNoReentrancyToApplicationSTA, 5, nullptr);
        std::ignore = log::CheckHResult(notified, "SettingsUri::NotifyOriginApartment");
        return notified;
    }

private:
    #pragma warning(suppress : 26461) // PFNCONTEXTCALL requires a mutable ComCallData pointer.
    static HRESULT __stdcall ShowFailure(ComCallData* data) noexcept {
        const gsl::not_null<const UiLanguage*> language(
            static_cast<const UiLanguage*>(data->pUserDefined));
        ShowSettingsToast(*language, SettingsToastKind::LaunchFailure);
        return S_OK;
    }

    UiLanguage language_;
    ComPtr<IContextCallback> context_;
};

HRESULT CreateSettingsLaunchOperation(SettingsLaunchOperation** operation) noexcept {
    using Microsoft::WRL::Wrappers::HStringReference;
    ComPtr<ABI::Windows::Foundation::IUriRuntimeClassFactory> uri_factory;
    HRESULT result = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_Foundation_Uri).Get(),
        IID_PPV_ARGS(&uri_factory));
    if (FAILED(result)) return result;
    ComPtr<ABI::Windows::Foundation::IUriRuntimeClass> uri;
    #pragma warning(suppress : 26447) // WinRT URI creation reports failures through HRESULT.
    result = uri_factory->CreateUri(HStringReference(std::data(kSettingsProtocol)).Get(), &uri);
    if (FAILED(result)) return result;
    ComPtr<ABI::Windows::System::ILauncherStatics> launcher;
    result = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_System_Launcher).Get(),
        IID_PPV_ARGS(&launcher));
    if (FAILED(result)) return result;
    #pragma warning(suppress : 26447) // WinRT URI launch reports request failures through HRESULT.
    return launcher->LaunchUriAsync(uri.Get(), operation);
}

HRESULT LaunchSettingsProtocol(HWND owner, UiLanguage language, bool app_container) noexcept {
    if (app_container) {
        const ScopedComModuleCall module_call;
        if (FAILED(module_call.Result())) return module_call.Result();
        ComPtr<IContextCallback> context;
        HRESULT result = ::CoGetObjectContext(IID_PPV_ARGS(&context));
        if (FAILED(result)) return result;
        ComPtr<SettingsLaunchHandler> handler;
        result = CreateComObjectToOut<SettingsLaunchCompletion>(
            handler.GetAddressOf(), language, std::move(context));
        if (FAILED(result)) return result;
        ComPtr<SettingsLaunchOperation> operation;
        result = protocol_launcher_for_test
            ? protocol_launcher_for_test(&operation)
            : CreateSettingsLaunchOperation(&operation);
        if (FAILED(result)) return result;
        if (!operation) return E_UNEXPECTED;
        #pragma warning(suppress : 26447) // Completion registration can invoke the handler synchronously.
        result = operation->put_Completed(handler.Get());
        std::ignore = log::CheckHResult(result, "SettingsUri::RegisterCompletion");
        return result;
    }
    const HINSTANCE result = ::ShellExecuteW(
        owner,
        L"open",
        std::data(kSettingsProtocol),
        nullptr,
        nullptr,
        SW_SHOWNORMAL);
    const INT_PTR code =
        reinterpret_cast<INT_PTR>(result);
    if (code > 32) return S_OK;
    QIQI_LOG_ERROR(
        "Settings URI launch failed (shell_code={})",
        code);
    switch (code) {
        case 0: return E_OUTOFMEMORY;
        case SE_ERR_FNF:
        case SE_ERR_PNF:
        case SE_ERR_ACCESSDENIED:
        case SE_ERR_OOM:
            return HRESULT_FROM_WIN32(
                gsl::narrow_cast<DWORD>(code));
        case SE_ERR_NOASSOC:
        case SE_ERR_ASSOCINCOMPLETE:
            return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
        default:
            return E_FAIL;
    }
}

HRESULT LaunchSettingsExecutable(
    HINSTANCE module) noexcept {
    try {
        const std::filesystem::path module_path =
            GetModuleFilePath(module);
        if (module_path.empty()) {
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        }
        const std::filesystem::path executable =
            module_path.parent_path() /
            std::filesystem::path(kSettingsExecutable);
        std::error_code error;
        const bool present =
            std::filesystem::exists(executable, error);
        if (error) {
            return HRESULT_FROM_WIN32(
                gsl::narrow_cast<DWORD>(
                    error.value()));
        }
        if (!present) {
            return HRESULT_FROM_WIN32(
                ERROR_FILE_NOT_FOUND);
        }
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        std::wstring command =
            L"\"" + executable.wstring() + L"\"";
        if (!::CreateProcessW(
                executable.c_str(),
                command.data(),
                nullptr,
                nullptr,
                FALSE,
                0,
                nullptr,
                nullptr,
                &startup,
                &process)) {
            const DWORD failure = ::GetLastError();
            QIQI_LOG_ERROR(
                "Standalone Settings process creation failed "
                "(error={})",
                failure);
            return HRESULT_FROM_WIN32(failure);
        }
        const ScopedKernelHandle process_handle(
            process.hProcess);
        const ScopedKernelHandle thread_handle(
            process.hThread);
        ::AllowSetForegroundWindow(process.dwProcessId);
        QIQI_LOG_INFO(
            "Launched standalone Settings process from '{}'",
            WideToUtf8(executable.wstring()));
        return S_OK;
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "Standalone Settings launch ran out of memory");
        return E_OUTOFMEMORY;
    }
}

} // namespace

bool ActivateExistingSettingsWindow() noexcept {
    const HWND existing =
        ::FindWindowW(kSettingsWndClass, nullptr);
    if (!existing || !::IsWindow(existing)) return false;
    if (::IsIconic(existing)) {
        ::ShowWindow(existing, SW_RESTORE);
    }
    const HWND popup =
        ::GetLastActivePopup(existing);
    const HWND target =
        popup && ::IsWindow(popup) ? popup : existing;
    if (::IsIconic(target)) {
        ::ShowWindow(target, SW_RESTORE);
    }
    DWORD target_pid = 0;
    ::GetWindowThreadProcessId(target, &target_pid);
    if (target_pid != 0 &&
        target_pid != ::GetCurrentProcessId()) {
        ::AllowSetForegroundWindow(target_pid);
    }
    ::SetForegroundWindow(target);
    ::BringWindowToTop(target);
    if (target_pid == ::GetCurrentProcessId()) {
        ::SetActiveWindow(target);
    }
    return true;
}

void SetSettingsLauncherForTest(
    SettingsLauncherForTest launcher) noexcept {
    settings_launcher_for_test = launcher;
}

SettingsProtocolLauncherForTest SetSettingsProtocolLauncherForTest(
    SettingsProtocolLauncherForTest launcher) noexcept {
    return std::exchange(protocol_launcher_for_test, launcher);
}

HRESULT OpenStandaloneSettings(
    HINSTANCE module,
    HWND owner,
    UiLanguage language) noexcept {
    if (settings_launcher_for_test) {
        const HRESULT result =
            settings_launcher_for_test(module, owner);
        if (FAILED(result)) {
            ShowSettingsToast(
                language,
                SettingsToastKind::LaunchFailure);
        }
        return result;
    }
    const bool app_container = IsProcessAppContainer() || protocol_launcher_for_test;
    if (!app_container && ActivateExistingSettingsWindow()) return S_OK;
    const HRESULT executable_result =
        app_container ? S_FALSE : LaunchSettingsExecutable(module);
    if (executable_result == S_OK) return S_OK;
    const HRESULT protocol_result =
        LaunchSettingsProtocol(owner, language, app_container);
    if (SUCCEEDED(protocol_result)) return S_OK;

    QIQI_LOG_ERROR(
        "Standalone Settings launch failed "
        "(executable_attempted={}, executable_hr=0x{:08X}, protocol_hr=0x{:08X})",
        !app_container,
        gsl::narrow_cast<uint32_t>(executable_result),
        gsl::narrow_cast<uint32_t>(protocol_result));
    ShowSettingsToast(
        language,
        SettingsToastKind::LaunchFailure);
    return !app_container && FAILED(executable_result)
        ? executable_result
        : protocol_result;
}

void ShowSettingsToast(
    UiLanguage language,
    SettingsToastKind kind) noexcept {
    const wchar_t* const text =
        GetToastText(language, kind);
    if (!text) return;
    if (IsPassiveToast(kind) &&
        !TryClaimPassiveToast()) {
        QIQI_LOG_DEBUG(
            "Passive settings toast suppressed "
            "by process cooldown (kind={})",
            std::to_underlying(kind));
        return;
    }
    const NativeToastResult native = TryShowNativeToast(text);
    if (native.status == NativeToastStatus::Sent ||
        native.status == NativeToastStatus::Suppressed) {
        return;
    }
    const HINSTANCE instance =
        g_dll_instance
            ? g_dll_instance
            : ::GetModuleHandleW(nullptr);
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = &ToastWndProc;
    window_class.hInstance = instance;
    window_class.lpszClassName =
        kSettingsToastWndClass;
    if (!::RegisterClassExW(&window_class) &&
        ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        QIQI_LOG_ERROR(
            "Settings toast window registration failed "
            "(error={})",
            ::GetLastError());
        return;
    }

    std::unique_ptr<ToastContext> context;
    try {
        context = std::make_unique<ToastContext>();
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "Settings toast context allocation failed");
        return;
    }
    const MonitorMetrics monitor =
        QueryActiveMonitor();
    context->language = language;
    context->kind = kind;
    LOGFONTW face{};
    if (!TryGetLocalizedUiFont(language, face)) return;
    context->d2d.Init(monitor.dpi, &face);
    if (!context->d2d.d2d_target ||
        !context->d2d.fmt_body) {
        QIQI_LOG_ERROR(
            "Settings toast requires Direct2D and "
            "DirectWrite");
        return;
    }
    std::ignore = log::CheckHResult(
        context->d2d.fmt_body->SetWordWrapping(
            DWRITE_WORD_WRAPPING_WRAP),
        "SettingsToast::SetWordWrapping");
    std::ignore = log::CheckHResult(
        context->d2d.fmt_body->SetTextAlignment(
            DWRITE_TEXT_ALIGNMENT_LEADING),
        "SettingsToast::SetTextAlignment");
    std::ignore = log::CheckHResult(
        context->d2d.fmt_body->SetParagraphAlignment(
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER),
        "SettingsToast::SetParagraphAlignment");

    const int width =
        ScalePxByDpi(kToastWidth, monitor.dpi);
    const int height =
        ScalePxByDpi(kToastHeight, monitor.dpi);
    const POINT position = ClampPointToWorkArea(
        POINT{
            monitor.work_area.right - width -
                ScalePxByDpi(
                    kToastWorkAreaInset, monitor.dpi),
            monitor.work_area.bottom - height -
                ScalePxByDpi(
                    kToastWorkAreaInset, monitor.dpi)},
        width,
        height,
        monitor.work_area);
    ToastContext* const owned = context.get();
    ScopedWindow window(::CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
            WS_EX_NOACTIVATE,
        kSettingsToastWndClass,
        text,
        WS_POPUP,
        position.x,
        position.y,
        width,
        height,
        nullptr,
        nullptr,
        instance,
        owned));
    if (!window) {
        QIQI_LOG_ERROR(
            "Settings toast window creation failed "
            "(error={})",
            ::GetLastError());
        return;
    }
    std::ignore = context.release();
    if (!::SetTimer(
            window.Get(),
            kToastTimerId,
            kToastDurationMs,
            nullptr)) {
        QIQI_LOG_ERROR(
            "Settings toast timer creation failed "
            "(error={})",
            ::GetLastError());
        return;
    }
    owned->holds_module_reference = true;
    ++g_com_object_count;
    const HWND raw_window = window.Detach();
    ::ShowWindow(raw_window, SW_SHOWNOACTIVATE);
    ::UpdateWindow(raw_window);
}

ToastNoticeCooldown SetSettingsToastCooldown(
    ToastNoticeCooldown cooldown) noexcept {
    return g_toast_notice_cooldown.exchange(
        cooldown, std::memory_order_acq_rel);
}

SettingsToastClockForTest
SetSettingsToastClockForTest(
    SettingsToastClockForTest clock) noexcept {
    return g_settings_toast_clock_for_test.exchange(
        clock, std::memory_order_acq_rel);
}

void ResetSettingsToastCooldownForTest() noexcept {
    g_last_passive_toast_tick.store(
        0, std::memory_order_release);
}

void UpdateSettingsToastLanguage(
    UiLanguage language) noexcept {
    const auto callback =
        [](HWND hwnd, LPARAM language_param) noexcept -> BOOL {
            std::array<wchar_t, 128> class_name{};
            if (::GetClassNameW(
                    hwnd,
                    class_name.data(),
                    gsl::narrow_cast<int>(
                        class_name.size())) > 0 &&
                std::wcscmp(
                    class_name.data(),
                    kSettingsToastWndClass) == 0) {
                ::SendMessageW(
                    hwnd,
                    kUpdateToastLanguageMessage,
                    language_param,
                    0);
            }
            return TRUE;
        };
    if (!::EnumThreadWindows(
            ::GetCurrentThreadId(),
            callback,
            std::to_underlying(language))) {
        QIQI_LOG_WARN(
            "Enumerating Settings toast windows for "
            "language update failed (error={})",
            ::GetLastError());
    }
}

} // namespace qiqi
