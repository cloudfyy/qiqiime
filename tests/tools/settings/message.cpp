// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/support/i18n.h"
#include "common/ui/theme.h"
#include "common/ui/uiutil.h"
#include "common/ui/toast.h"
#include "common/ui/settingsuri.h"
#include "tools/settings/internal.h"

#include <commctrl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shlobj.h>
#include <windows.data.xml.dom.h>
#include <windows.ui.notifications.h>
#include <windows.system.h>
#include <wrl/wrappers/corewrappers.h>
#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <tuple>

namespace qiqi::test {
namespace {

using Microsoft::WRL::ComPtr;

thread_local NativeToastResult native_test_result{NativeToastStatus::Sent};
thread_local std::wstring_view native_test_message;
thread_local size_t native_test_message_count = 0;
thread_local ULONGLONG native_test_clock = 0;

NativeToastResult CaptureNativeToast(std::wstring_view message) noexcept {
    native_test_message = message;
    ++native_test_message_count;
    return native_test_result;
}

ULONGLONG ReadNativeToastTestClock() noexcept {
    return native_test_clock;
}

void TestNativeToastPreferenceAndFallback() {
    const ToastNoticeCooldown previous_cooldown =
        SetSettingsToastCooldown(
            ToastNoticeCooldown::EveryTime);
    const auto previous_clock =
        SetSettingsToastClockForTest(nullptr);
    const auto previous = SetNativeToastSenderForTest(&CaptureNativeToast);
    const auto restore = gsl::finally([previous, previous_clock, previous_cooldown]() noexcept {
        SetNativeToastSenderForTest(previous);
        SetSettingsToastClockForTest(previous_clock);
        SetSettingsToastCooldown(previous_cooldown);
        ResetSettingsToastCooldownForTest();
    });
    ResetSettingsToastCooldownForTest();
    const auto* foreground = ::GetForegroundWindow();
    for (const NativeToastStatus status :
         {NativeToastStatus::Sent, NativeToastStatus::Suppressed,
          NativeToastStatus::Unsupported, NativeToastStatus::Failed}) {
        native_test_result = {
            status, status == NativeToastStatus::Failed ? E_ACCESSDENIED :
                    status == NativeToastStatus::Suppressed ? WPN_E_NOTIFICATION_DISABLED : S_OK};
        ShowSettingsToast(UiLanguage::EnUs, SettingsToastKind::DictionaryWriteFailure);
        QIQI_TEST_CHECK(native_test_message ==
            GetUiStrings(UiLanguage::EnUs).ime_dictionary_write_failed);
        const ScopedWindow fallback(FindThreadWindowByClass(kSettingsToastWndClass));
        const bool expected_fallback =
            status == NativeToastStatus::Unsupported || status == NativeToastStatus::Failed;
        QIQI_TEST_CHECK(static_cast<bool>(fallback) == expected_fallback);
        if (fallback) {
            QIQI_TEST_CHECK(ControlText(fallback.Get()) == native_test_message);
        }
        QIQI_TEST_CHECK(::GetForegroundWindow() == foreground);
    }

    using namespace ABI::Windows::Data::Xml::Dom;
    using Microsoft::WRL::ComPtr;
    using Microsoft::WRL::Wrappers::HString;
    using Microsoft::WRL::Wrappers::HStringReference;
    Microsoft::WRL::Wrappers::RoInitializeWrapper runtime(RO_INIT_SINGLETHREADED);
    QIQI_TEST_CHECK(SUCCEEDED(static_cast<HRESULT>(runtime)));
    const std::wstring_view text = L"<dictionary> & \"quoted\" 'word'";
    std::wstring xml;
    QIQI_TEST_CHECK(BuildNativeToastXml(text, xml) == S_OK);
    ComPtr<IInspectable> instance;
    QIQI_TEST_CHECK(::RoActivateInstance(
        HStringReference(RuntimeClass_Windows_Data_Xml_Dom_XmlDocument).Get(),
        &instance) == S_OK);
    ComPtr<IXmlDocumentIO> loader;
    QIQI_TEST_CHECK(instance.As(&loader) == S_OK);
    HString payload;
    QIQI_TEST_CHECK(payload.Set(xml.data(), gsl::narrow_cast<UINT32>(xml.size())) == S_OK);
    QIQI_TEST_CHECK(loader->LoadXml(payload.Get()) == S_OK);
    ComPtr<IXmlDocument> document;
    QIQI_TEST_CHECK(instance.As(&document) == S_OK);
    ComPtr<IXmlNodeList> nodes;
    QIQI_TEST_CHECK(document->GetElementsByTagName(HStringReference(L"text").Get(), &nodes) == S_OK);
    ComPtr<IXmlNode> body;
    QIQI_TEST_CHECK(nodes->Item(1, &body) == S_OK);
    ComPtr<IXmlNodeSerializer> serializer;
    QIQI_TEST_CHECK(body.As(&serializer) == S_OK);
    HString actual;
    QIQI_TEST_CHECK(serializer->get_InnerText(actual.GetAddressOf()) == S_OK);
    UINT32 length = 0;
    const wchar_t* raw = actual.GetRawBuffer(&length);
    QIQI_TEST_CHECK(std::wstring_view(raw, length) == text);
}

void TestNativeToastCooldown() {
    const ToastNoticeCooldown previous_cooldown =
        SetSettingsToastCooldown(
            ToastNoticeCooldown::OneHour);
    const auto previous_clock =
        SetSettingsToastClockForTest(
            &ReadNativeToastTestClock);
    const auto previous_sender =
        SetNativeToastSenderForTest(
            &CaptureNativeToast);
    const auto restore =
        gsl::finally(
            [previous_sender,
             previous_clock,
             previous_cooldown]() noexcept {
                SetNativeToastSenderForTest(
                    previous_sender);
                SetSettingsToastClockForTest(
                    previous_clock);
                SetSettingsToastCooldown(
                    previous_cooldown);
                ResetSettingsToastCooldownForTest();
            });
    native_test_clock = 1'000;
    native_test_message_count = 0;
    native_test_result = {
        NativeToastStatus::Sent,
        S_OK};
    ResetSettingsToastCooldownForTest();

    ShowSettingsToast(
        UiLanguage::EnUs,
        SettingsToastKind::ReadOnlyEnvironment);
    QIQI_TEST_CHECK(
        native_test_message_count == 1);
    native_test_clock += 10 * 60 * 1'000;
    ShowSettingsToast(
        UiLanguage::EnUs,
        SettingsToastKind::BuiltinEnvironment);
    QIQI_TEST_CHECK(
        native_test_message_count == 1);

    ShowSettingsToast(
        UiLanguage::EnUs,
        SettingsToastKind::SaveFailure);
    QIQI_TEST_CHECK(
        native_test_message_count == 2);

    native_test_clock += 50 * 60 * 1'000;
    ShowSettingsToast(
        UiLanguage::EnUs,
        SettingsToastKind::DictionarySyncFailure);
    QIQI_TEST_CHECK(
        native_test_message_count == 3);

    SetSettingsToastCooldown(
        ToastNoticeCooldown::EveryTime);
    ShowSettingsToast(
        UiLanguage::EnUs,
        SettingsToastKind::DictionarySyncFailure);
    ShowSettingsToast(
        UiLanguage::EnUs,
        SettingsToastKind::DictionarySyncFailure);
    QIQI_TEST_CHECK(
        native_test_message_count == 5);

    SetSettingsToastCooldown(ToastNoticeCooldown::OneHour);
    ShowSettingsToast(UiLanguage::EnUs, SettingsToastKind::DictionaryEditFailure);
    QIQI_TEST_CHECK(native_test_message_count == 6);
    QIQI_TEST_CHECK(native_test_message ==
        GetUiStrings(UiLanguage::EnUs).ime_dictionary_edit_failed);
}

using SettingsLaunchOperation = ABI::Windows::Foundation::IAsyncOperation<bool>;
using SettingsLaunchHandler = ABI::Windows::Foundation::IAsyncOperationCompletedHandler<bool>;
using SettingsLaunchStatus = ABI::Windows::Foundation::AsyncStatus;

class MockSettingsLaunchOperation final
    : public ComObjectBase<MockSettingsLaunchOperation, SettingsLaunchOperation> {
public:
    STDMETHODIMP GetIids(ULONG* count, IID** ids) noexcept override {
        if (!count || !ids) return E_POINTER;
        *count = 0;
        *ids = nullptr;
        return S_OK;
    }
    STDMETHODIMP GetRuntimeClassName(HSTRING* name) noexcept override {
        if (!name) return E_POINTER;
        *name = nullptr;
        return S_OK;
    }
    STDMETHODIMP GetTrustLevel(TrustLevel* level) noexcept override {
        if (!level) return E_POINTER;
        *level = BaseTrust;
        return S_OK;
    }
    bool QueryAdditionalInterfaces(REFIID iid, void** output) noexcept {
        return MatchBaseInterfaces<SettingsLaunchOperation, IInspectable>(iid, output);
    }
    STDMETHODIMP put_Completed(SettingsLaunchHandler* handler) noexcept override {
        if (FAILED(registration_result)) return registration_result;
        handler_ = handler;
        return complete_inline ? Complete() : S_OK;
    }
    STDMETHODIMP get_Completed(SettingsLaunchHandler** handler) noexcept override {
        return handler_.CopyTo(handler);
    }
    STDMETHODIMP GetResults(boolean* result) noexcept override {
        if (!result) return E_POINTER;
        *result = launched;
        return completion_result;
    }
    HRESULT Complete() noexcept {
        const auto handler = std::move(handler_);
        #pragma warning(suppress : 26447) // WinRT delegates report callback failures through HRESULT.
        return handler ? handler->Invoke(this, FAILED(completion_result)
            ? SettingsLaunchStatus::Error : SettingsLaunchStatus::Completed) : E_UNEXPECTED;
    }

    HRESULT registration_result = S_OK;
    HRESULT completion_result = S_OK;
    boolean launched = true;
    bool complete_inline = false;

private:
    ComPtr<SettingsLaunchHandler> handler_;
};

thread_local ComPtr<MockSettingsLaunchOperation> settings_launch_operation;
thread_local HRESULT settings_launch_request_result = S_OK;

HRESULT LaunchSettingsProtocolForTest(SettingsLaunchOperation** operation) noexcept {
    if (!operation) return E_POINTER;
    *operation = nullptr;
    return FAILED(settings_launch_request_result)
        ? settings_launch_request_result : settings_launch_operation.CopyTo(operation);
}

void TestAppContainerSettingsLaunch() {
    const auto previous_launcher =
        SetSettingsProtocolLauncherForTest(&LaunchSettingsProtocolForTest);
    const auto previous_sender = SetNativeToastSenderForTest(&CaptureNativeToast);
    const auto restore = gsl::finally([previous_launcher, previous_sender]() noexcept {
        SetSettingsProtocolLauncherForTest(previous_launcher);
        SetNativeToastSenderForTest(previous_sender);
        ResetComPtrNoThrow(settings_launch_operation);
        settings_launch_request_result = S_OK;
    });
    native_test_result = {NativeToastStatus::Suppressed};
    native_test_message_count = 0;
    settings_launch_request_result = E_ACCESSDENIED;
    QIQI_TEST_CHECK(OpenStandaloneSettings(nullptr, nullptr, UiLanguage::ZhCn) == E_ACCESSDENIED);
    QIQI_TEST_CHECK(native_test_message_count == 1 &&
        native_test_message == GetUiStrings(UiLanguage::ZhCn).quick_settings_open_failed);
    settings_launch_request_result = S_OK;

    settings_launch_operation = MakeComObject<MockSettingsLaunchOperation>();
    settings_launch_operation->registration_result = E_ABORT;
    QIQI_TEST_CHECK(OpenStandaloneSettings(nullptr, nullptr, UiLanguage::EnUs) == E_ABORT);
    QIQI_TEST_CHECK(native_test_message_count == 2);

    for (const auto& [result, launched] :
         {std::pair{S_OK, true}, std::pair{S_OK, false}, std::pair{E_ACCESSDENIED, false}}) {
        settings_launch_operation = MakeComObject<MockSettingsLaunchOperation>();
        settings_launch_operation->completion_result = result;
        settings_launch_operation->launched = launched;
        const long objects_before = g_com_object_count.load();
        native_test_message_count = 0;
        QIQI_TEST_CHECK(OpenStandaloneSettings(nullptr, nullptr, UiLanguage::EnUs) == S_OK);
        QIQI_TEST_CHECK(native_test_message_count == 0 &&
            g_com_object_count.load() == objects_before + 1);
        std::atomic<bool> completed{false};
        std::atomic<size_t> worker_notices{0};
        std::jthread worker([operation = settings_launch_operation, &completed, &worker_notices]() noexcept {
            const ScopedComInitialization com(COINIT_MULTITHREADED);
            QIQI_TEST_CHECK(SUCCEEDED(com.Result()));
            SetNativeToastSenderForTest(&CaptureNativeToast);
            native_test_result = {NativeToastStatus::Suppressed};
            native_test_message_count = 0;
            QIQI_TEST_CHECK(operation->Complete() == S_OK);
            worker_notices.store(native_test_message_count, std::memory_order_relaxed);
            completed.store(true, std::memory_order_release);
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!completed.load(std::memory_order_acquire) &&
               std::chrono::steady_clock::now() < deadline) {
            MSG message{};
            while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                ::TranslateMessage(&message);
                ::DispatchMessageW(&message);
            }
            ::Sleep(1);
        }
        QIQI_TEST_CHECK(completed.load(std::memory_order_acquire));
        worker.join();
        QIQI_TEST_CHECK(native_test_message_count == (launched ? 0u : 1u));
        QIQI_TEST_CHECK(worker_notices.load() == 0);
        QIQI_TEST_CHECK(g_com_object_count.load() == objects_before);
        if (!launched) {
            QIQI_TEST_CHECK(native_test_message ==
                GetUiStrings(UiLanguage::EnUs).quick_settings_open_failed);
        }
    }

    settings_launch_operation = MakeComObject<MockSettingsLaunchOperation>();
    settings_launch_operation->launched = false;
    settings_launch_operation->complete_inline = true;
    native_test_message_count = 0;
    QIQI_TEST_CHECK(OpenStandaloneSettings(nullptr, nullptr, UiLanguage::ZhCn) == S_OK);
    QIQI_TEST_CHECK(native_test_message_count == 1 &&
        native_test_message == GetUiStrings(UiLanguage::ZhCn).quick_settings_open_failed);
}

std::wstring WindowText(HWND hwnd) {
    auto text = ControlText(hwnd);
    QIQI_TEST_CHECK(!text.empty());
    return text;
}

void CheckBackground(HWND hwnd, COLORREF expected) {
    RECT rect{};
    QIQI_TEST_CHECK(::GetClientRect(hwnd, &rect));
    const ScopedWindowDC screen;
    const ScopedMemoryDC dc(::CreateCompatibleDC(screen.Get()));
    const ScopedGdiHandle<HBITMAP> bitmap(::CreateCompatibleBitmap(screen.Get(), rect.right, rect.bottom));
    QIQI_TEST_CHECK(screen && dc && bitmap);
    const ScopedSelectObject select(dc.Get(), bitmap.Get());
    QIQI_TEST_CHECK(::PatBlt(dc.Get(), 0, 0, rect.right, rect.bottom, BLACKNESS));
    ::SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc.Get()), PRF_CLIENT);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 0, 0) == expected);
}

void CheckMessageText(HWND message, SettingsMessageKind kind, UiLanguage language) {
    const auto& str = GetUiStrings(language);
    QIQI_TEST_CHECK(WindowText(message) == str.dlg_title);
    const auto* expected = kind == SettingsMessageKind::SaveFailure ? str.dlg_save_failed :
        (kind == SettingsMessageKind::NotificationFailure ? str.dlg_notify_failed :
            (kind == SettingsMessageKind::PrimaryDictionaryPublishFailure
                ? str.dlg_primary_dict_publish_failed
                : str.dlg_dict_manager_launch_failed));
    QIQI_TEST_CHECK(WindowText(::GetDlgItem(message, 0xFFFF)) == expected);
    QIQI_TEST_CHECK(WindowText(::GetDlgItem(message, IDOK)) == str.dlg_btn_ok);
    RECT client{}, body{};
    QIQI_TEST_CHECK(::GetClientRect(message, &client));
    QIQI_TEST_CHECK(::GetWindowRect(::GetDlgItem(message, 0xFFFF), &body));
    ::MapWindowPoints(nullptr, message, reinterpret_cast<POINT*>(&body), 2);
    QIQI_TEST_CHECK(body.right <= client.right && body.bottom < client.bottom);
    const ScopedWindowDC dc(message);
    const auto brush = reinterpret_cast<HBRUSH>(::SendMessageW(message, WM_CTLCOLORSTATIC,
        reinterpret_cast<WPARAM>(dc.Get()), reinterpret_cast<LPARAM>(::GetDlgItem(message, 0xFFFF))));
    LOGBRUSH color{};
    QIQI_TEST_CHECK(::GetObjectW(brush, sizeof(color), &color) == sizeof(color));
    QIQI_TEST_CHECK(color.lbColor == (IsSystemDarkTheme() ? RGB(43, 46, 52) : RGB(255, 255, 255)));
    QIQI_TEST_CHECK(::GetTextColor(dc.Get()) ==
                    (IsSystemDarkTheme() ? kDarkTextColor : RGB(28, 32, 40)));
}

void TestLiveThemeAndLanguage() {
    const auto original_theme = qiqi::detail::ThemeDarkOverrideStorage();
    const auto restore_theme = gsl::finally([original_theme]() noexcept {
        SetThemeDarkOverrideForTest(original_theme);
    });
    QiQiConfig cfg;
    cfg.ui_language = UiLanguage::ZhCn;
    const auto explicit_language = ResolveUiLanguage(UiLanguage::Auto) == UiLanguage::ZhCn
        ? UiLanguage::EnUs : UiLanguage::ZhCn;
    const ScopedWindow settings(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg, true));
    const ScopedWindow about(CreateAboutWindow(::GetModuleHandleW(nullptr), settings.Get(), UiLanguage::ZhCn));
    QIQI_TEST_CHECK(settings && about);
    for (const auto kind : {
             SettingsMessageKind::SaveFailure,
             SettingsMessageKind::NotificationFailure,
             SettingsMessageKind::PrimaryDictionaryPublishFailure,
             SettingsMessageKind::DictManagerLaunchFailure
         }) {
        const ScopedWindow message(CreateSettingsMessageWindow(
            ::GetModuleHandleW(nullptr), settings.Get(), UiLanguage::ZhCn, kind));
        QIQI_TEST_CHECK(message);
        QIQI_TEST_CHECK(::SendMessageW(message.Get(), WM_GETICON, ICON_SMALL, 0) != 0);
        QIQI_TEST_CHECK(::SendMessageW(message.Get(), WM_GETICON, ICON_BIG, 0) != 0);
        QIQI_TEST_CHECK((::GetWindowLongPtrW(message.Get(), GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) == 0);
        for (const bool dark : {false, true, false}) {
            SetThemeDarkOverrideForTest(dark);
            for (const UINT event : {WM_THEMECHANGED, WM_SETTINGCHANGE}) {
                ::SendMessageW(settings.Get(), event, 0, 0);
                ::SendMessageW(about.Get(), event, 0, 0);
                ::SendMessageW(message.Get(), event, 0, 0);
                CheckBackground(settings.Get(), GetThemePalette(dark).window_bg);
                CheckBackground(about.Get(), dark ? kDarkWindowBg : kLightSurfaceBg);
                CheckBackground(message.Get(), dark ? kDarkWindowBg : RGB(243, 245, 249));
            }
            for (const WPARAM selection : {2u, 1u, 0u}) {
                ::SendDlgItemMessageW(settings.Get(), settings_detail::kIdComboUiLang, CB_SETCURSEL, selection, 0);
                ::SendMessageW(settings.Get(), WM_COMMAND,
                               MAKEWPARAM(settings_detail::kIdComboUiLang, CBN_SELCHANGE), 0);
                const auto language = selection == 2 ? UiLanguage::EnUs
                    : (selection == 1 ? UiLanguage::ZhCn : UiLanguage::Auto);
                CheckMessageText(message.Get(), kind, language);
                const auto& str = GetUiStrings(language);
                QIQI_TEST_CHECK(WindowText(settings.Get()) ==
                    std::wstring(str.dlg_title) + (language == UiLanguage::ZhCn ? L"" : L" *"));
                QIQI_TEST_CHECK(WindowText(about.Get()) == str.about_title);
                QIQI_TEST_CHECK(WindowText(::GetDlgItem(about.Get(), 201)) == str.about_btn_github);
                QIQI_TEST_CHECK(WindowText(::GetDlgItem(about.Get(), IDOK)) == str.dlg_btn_ok);
                {
                    const ScopedWindowDC dc(about.Get());
                    const auto font = reinterpret_cast<HFONT>(::SendDlgItemMessageW(about.Get(), 201, WM_GETFONT, 0, 0));
                    const ScopedSelectObject select(dc.Get(), font);
                    const auto monitor = QueryActiveMonitor(about.Get());
                    const auto scale = [dpi = monitor.dpi](int px) noexcept { return ScalePxByDpi(px, dpi); };
                    RECT bounds{0, 0, scale(392), 0};
                    QIQI_TEST_CHECK(::DrawTextW(dc.Get(), str.about_license_info, -1, &bounds,
                                               DT_CALCRECT | DT_WORDBREAK) > 0);
                    RECT button{};
                    QIQI_TEST_CHECK(::GetWindowRect(::GetDlgItem(about.Get(), 201), &button));
                    ::MapWindowPoints(nullptr, about.Get(), reinterpret_cast<POINT*>(&button), 2);
                    QIQI_TEST_CHECK(bounds.bottom <= button.top - scale(114));
                }
                QIQI_TEST_CHECK(cfg.ui_language == UiLanguage::ZhCn);
            }
        }
        for (const HWND window : {about.Get(), message.Get()}) {
            ::SendMessageW(window, kSettingsLanguageChangedMessage,
                gsl::narrow_cast<WPARAM>(std::to_underlying(explicit_language)), 0);
            ::SendMessageW(window, kSettingsLanguageChangedMessage, (std::numeric_limits<WPARAM>::max)(), 0);
        }
        CheckMessageText(message.Get(), kind, explicit_language);
        QIQI_TEST_CHECK(WindowText(about.Get()) == GetUiStrings(explicit_language).about_title);
    }
    QIQI_TEST_CHECK(!CreateSettingsMessageWindow(
        ::GetModuleHandleW(nullptr), nullptr, UiLanguage::Auto, static_cast<SettingsMessageKind>(99)));
}

thread_local DWORD launch_error = ERROR_SUCCESS;
thread_local HANDLE launched_process = nullptr;

BOOL WINAPI ExecuteDictionaryManagerForTest(SHELLEXECUTEINFOW* info) {
    QIQI_TEST_CHECK(info && info->cbSize == sizeof(*info));
    QIQI_TEST_CHECK(std::wstring_view(info->lpVerb) == L"open");
    QIQI_TEST_CHECK(std::wstring_view(info->lpFile) == L"missing-dictionary-manager.exe");
    QIQI_TEST_CHECK((info->fMask & SEE_MASK_FLAG_NO_UI) != 0);
    if (launch_error != ERROR_SUCCESS) {
        ::SetLastError(launch_error);
        return FALSE;
    }
    launched_process = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    QIQI_TEST_CHECK(launched_process);
    info->hProcess = launched_process;
    return TRUE;
}

void TestDictionaryManagerLaunch() {
    const ScopedWindow owner(::CreateWindowExW(0, L"STATIC", L"Launch owner", WS_POPUP,
        0, 0, 200, 200, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
    QIQI_TEST_CHECK(owner);
    for (const auto language : {UiLanguage::ZhCn, UiLanguage::EnUs}) {
        for (const DWORD error : {ERROR_FILE_NOT_FOUND, ERROR_ACCESS_DENIED, ERROR_CANCELLED}) {
            launch_error = error;
            WithDismissedMessage(GetUiStrings(language).dlg_dict_manager_launch_failed, [&] {
                QIQI_TEST_CHECK(settings_detail::OpenDictionaryManager(owner.Get(),
                    L"missing-dictionary-manager.exe", language, &ExecuteDictionaryManagerForTest) == error);
            });
            QIQI_TEST_CHECK(::IsWindowEnabled(owner.Get()));
        }
    }
    launch_error = ERROR_SUCCESS;
    QIQI_TEST_CHECK(settings_detail::OpenDictionaryManager(owner.Get(),
        L"missing-dictionary-manager.exe", UiLanguage::EnUs, &ExecuteDictionaryManagerForTest) == ERROR_SUCCESS);
    DWORD flags = 0;
    QIQI_TEST_CHECK(!::GetHandleInformation(launched_process, &flags));
    QIQI_TEST_CHECK(::GetLastError() == ERROR_INVALID_HANDLE);
}

void TestPromptModalBehavior() {
    const ScopedWindow owner(::CreateWindowExW(0, L"STATIC", L"Prompt owner", WS_POPUP,
        0, 0, 200, 200, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
    QIQI_TEST_CHECK(owner);
    for (const bool initially_enabled : {false, true}) {
        ::EnableWindow(owner.Get(), initially_enabled);
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            const HWND message = FindThreadWindowByClass(kSettingsMessageWndClass);
            if (!message) return;
            ::KillTimer(nullptr, id);
            QIQI_TEST_CHECK(!::IsWindowEnabled(::GetWindow(message, GW_OWNER)));
            QIQI_TEST_CHECK(::GetDlgCtrlID(::GetFocus()) == IDOK);
            ::PostMessageW(::GetDlgItem(message, IDOK), WM_KEYDOWN, VK_RETURN, 0);
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto cancel_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
        QIQI_TEST_CHECK(ShowSettingsMessage(owner.Get(), UiLanguage::EnUs,
                                            SettingsMessageKind::SaveFailure) == IDOK);
        QIQI_TEST_CHECK((::IsWindowEnabled(owner.Get()) != FALSE) == initially_enabled);
    }
    ::EnableWindow(owner.Get(), TRUE);
    for (const UINT key : {VK_TAB, VK_ESCAPE}) {
        const UINT_PTR timer = ::SetTimer(owner.Get(), key, 10, [](HWND timer_owner, UINT, UINT_PTR id, DWORD) noexcept {
            const HWND message = FindThreadWindowByClass(kSettingsMessageWndClass);
            if (!message) return;
            ::KillTimer(timer_owner, id);
            if (id == VK_TAB) {
                ::SendMessageW(message, WM_KEYDOWN, VK_TAB, 0);
                QIQI_TEST_CHECK(::GetDlgCtrlID(::GetFocus()) == IDOK);
                ::PostMessageW(::GetDlgItem(message, IDOK), WM_KEYDOWN, VK_RETURN, 0);
            } else {
                ::PostMessageW(message, WM_KEYDOWN, VK_ESCAPE, 0);
            }
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto cancel_timer = gsl::finally([timer, timer_owner = owner.Get()]() noexcept {
            ::KillTimer(timer_owner, timer);
        });
        QIQI_TEST_CHECK(ShowSettingsMessage(owner.Get(), UiLanguage::ZhCn,
            SettingsMessageKind::NotificationFailure) == IDOK);
    }
    QiQiConfig cfg;
    ::PostQuitMessage(81);
    QIQI_TEST_CHECK(ShowSettingsMessage(owner.Get(), UiLanguage::Auto, SettingsMessageKind::SaveFailure) == 0);
    CheckQuitMessage(81);
    QIQI_TEST_CHECK(::IsWindowEnabled(owner.Get()));
}

void TestNonModalD2DToast() {
    const auto original_theme = qiqi::detail::ThemeDarkOverrideStorage();
    const auto restore_theme = gsl::finally([original_theme]() noexcept {
        SetThemeDarkOverrideForTest(original_theme);
    });
    for (const bool dark : {false, true}) {
        SetThemeDarkOverrideForTest(dark);
        for (const auto& [language, kind, expected] : {
                 std::tuple{UiLanguage::ZhCn, SettingsToastKind::SaveFailure,
                            GetUiStrings(UiLanguage::ZhCn).quick_settings_save_failed},
                 std::tuple{UiLanguage::EnUs, SettingsToastKind::NotificationFailure,
                            GetUiStrings(UiLanguage::EnUs).quick_settings_notify_failed},
                 std::tuple{UiLanguage::ZhCn, SettingsToastKind::LaunchFailure,
                            GetUiStrings(UiLanguage::ZhCn).quick_settings_open_failed},
                 std::tuple{UiLanguage::EnUs, SettingsToastKind::DictionaryWriteFailure,
                            GetUiStrings(UiLanguage::EnUs).ime_dictionary_write_failed}}) {
            const auto* foreground_before = ::GetForegroundWindow();
            const long count_before = g_com_object_count.load();
            ResetSettingsToastCooldownForTest();
            ShowSettingsToast(language, kind);
            const HWND toast = FindThreadWindowByClass(kSettingsToastWndClass);
            QIQI_TEST_CHECK(toast && ::IsWindowVisible(toast));
            QIQI_TEST_CHECK(WindowText(toast) == expected);
            QIQI_TEST_CHECK((::GetWindowLongPtrW(toast, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0);
            QIQI_TEST_CHECK(::GetForegroundWindow() == foreground_before);
            QIQI_TEST_CHECK(g_com_object_count.load() == count_before + 1);
            CheckBackground(toast, dark ? kDarkWindowBg : RGB(243, 245, 249));
            const UiLanguage changed_language =
                language == UiLanguage::EnUs ? UiLanguage::ZhCn : UiLanguage::EnUs;
            UpdateSettingsToastLanguage(changed_language);
            const auto& changed_strings = GetUiStrings(changed_language);
            const wchar_t* changed_text = nullptr;
            switch (kind) {
                case SettingsToastKind::SaveFailure:
                    changed_text = changed_strings.quick_settings_save_failed;
                    break;
                case SettingsToastKind::NotificationFailure:
                    changed_text = changed_strings.quick_settings_notify_failed;
                    break;
                case SettingsToastKind::LaunchFailure:
                    changed_text = changed_strings.quick_settings_open_failed;
                    break;
                case SettingsToastKind::DictionaryWriteFailure:
                    changed_text = changed_strings.ime_dictionary_write_failed;
                    break;
                default:
                    QIQI_TEST_CHECK(false && "Unexpected Toast test case");
                    break;
            }
            QIQI_TEST_CHECK(changed_text);
            QIQI_TEST_CHECK(WindowText(toast) == changed_text);
            SetThemeDarkOverrideForTest(!dark);
            ::SendMessageW(toast, WM_THEMECHANGED, 0, 0);
            CheckBackground(toast, dark ? RGB(243, 245, 249) : kDarkWindowBg);
            SetThemeDarkOverrideForTest(dark);
            ::SendMessageW(toast, WM_THEMECHANGED, 0, 0);
            ::SendMessageW(toast, WM_TIMER, 1, 0);
            QIQI_TEST_CHECK(!::IsWindow(toast));
            QIQI_TEST_CHECK(g_com_object_count.load() == count_before);
        }
    }
}

} // namespace

int RunNativeToastSmokeTest(bool preview) {
    using namespace ABI::Windows::UI::Notifications;
    using Microsoft::WRL::ComPtr;
    using Microsoft::WRL::Wrappers::HStringReference;
    Microsoft::WRL::Wrappers::RoInitializeWrapper runtime(RO_INIT_MULTITHREADED);
    QIQI_TEST_CHECK(SUCCEEDED(static_cast<HRESULT>(runtime)));

    PWSTR programs = nullptr;
    QIQI_TEST_CHECK(::SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &programs) == S_OK);
    const ScopedCoTaskMem programs_memory(programs);
    const std::wstring suffix =
        std::to_wstring(::GetCurrentProcessId()) + L"." + std::to_wstring(::GetTickCount64());
    const std::wstring app_id = L"QiQiIME.Tests.Toast." + suffix;
    const std::wstring registration =
        L"Software\\Classes\\AppUserModelId\\" + app_id;
    const auto shortcut = std::filesystem::path(programs) /
        (L"QiQiIME-ToastTest-" + suffix + L".lnk");
    std::cout << "[OBSERVE] Private test identity: " << WideToUtf8(app_id) << '\n';
    ScopedRegKey identity_key;
    const auto cleanup_identity = gsl::finally([&]() noexcept {
        std::error_code error;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        do {
            std::filesystem::remove(shortcut, error);
            if (!error || error.value() != ERROR_SHARING_VIOLATION) break;
            ::Sleep(25);
        } while (std::chrono::steady_clock::now() < deadline);
        identity_key.Reset();
        const LSTATUS removed = ::RegDeleteTreeW(HKEY_CURRENT_USER, registration.c_str());
        ::SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW | SHCNF_FLUSH, shortcut.c_str(), nullptr);
        QIQI_TEST_CHECK_CLEANUP(!error);
        QIQI_TEST_CHECK_CLEANUP(removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND);
    });
    QIQI_TEST_CHECK(::RegCreateKeyExW(
        HKEY_CURRENT_USER, registration.c_str(), 0, nullptr, 0,
        KEY_SET_VALUE, nullptr, identity_key.Put(), nullptr) == ERROR_SUCCESS);
    const std::wstring_view display_name =
        preview ? L"QiQiIME (Preview)" : L"QiQiIME native Toast test";
    QIQI_TEST_CHECK(::RegSetValueExW(
        identity_key.Get(), L"DisplayName", 0, REG_SZ,
        reinterpret_cast<const BYTE*>(display_name.data()),
        gsl::narrow_cast<DWORD>((display_name.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
    std::array<wchar_t, 40> activator_name{};
    QIQI_TEST_CHECK(::StringFromGUID2(
        kNativeToastProtocolActivator, activator_name.data(),
        gsl::narrow_cast<int>(activator_name.size())) > 0);
    QIQI_TEST_CHECK(::RegSetValueExW(
        identity_key.Get(), L"CustomActivator", 0, REG_SZ,
        reinterpret_cast<const BYTE*>(activator_name.data()),
        gsl::narrow_cast<DWORD>((std::wcslen(activator_name.data()) + 1) * sizeof(wchar_t))) ==
        ERROR_SUCCESS);
    {
        ComPtr<IShellLinkW> link;
        QIQI_TEST_CHECK(::CoCreateInstance(
            CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)) == S_OK);
        const auto executable = GetModuleFilePath(nullptr);
        QIQI_TEST_CHECK(link->SetPath(executable.c_str()) == S_OK);
        const auto icon = executable.parent_path() / L"QiQiIMESettings.exe";
        QIQI_TEST_CHECK(link->SetIconLocation(icon.c_str(), 0) == S_OK);
        ComPtr<IPropertyStore> properties;
        QIQI_TEST_CHECK(link.As(&properties) == S_OK);
        #pragma warning(suppress : 26476) // PROPVARIANT is an ABI-required union.
        PROPVARIANT identity{};
        const auto clear_identity = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(SUCCEEDED(::PropVariantClear(&identity)));
        });
        QIQI_TEST_CHECK(::InitPropVariantFromString(app_id.c_str(), &identity) == S_OK);
        QIQI_TEST_CHECK(properties->SetValue(PKEY_AppUserModel_ID, identity) == S_OK);
        #pragma warning(suppress : 26476) // PROPVARIANT is an ABI-required union.
        PROPVARIANT activator{};
        const auto clear_activator = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(SUCCEEDED(::PropVariantClear(&activator)));
        });
        QIQI_TEST_CHECK(::InitPropVariantFromCLSID(kNativeToastProtocolActivator, &activator) == S_OK);
        QIQI_TEST_CHECK(properties->SetValue(PKEY_AppUserModel_ToastActivatorCLSID, activator) == S_OK);
        QIQI_TEST_CHECK(properties->Commit() == S_OK);
        ComPtr<IPersistFile> persisted;
        QIQI_TEST_CHECK(link.As(&persisted) == S_OK);
        QIQI_TEST_CHECK(persisted->Save(shortcut.c_str(), TRUE) == S_OK);
    }
    ::SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, shortcut.c_str(), nullptr);

    ComPtr<IToastNotificationManagerStatics2> manager;
    HRESULT result = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_UI_Notifications_ToastNotificationManager).Get(),
        IID_PPV_ARGS(&manager));
    if (FAILED(result)) return EXIT_FAILURE;
    ComPtr<IToastNotificationHistory> history;
    result = manager->get_History(&history);
    if (FAILED(result)) return EXIT_FAILURE;
    ComPtr<IToastNotificationHistory2> readable_history;
    result = history.As(&readable_history);
    if (FAILED(result)) return EXIT_FAILURE;
    const auto clear_history = gsl::finally([&]() noexcept {
        std::ignore = log::CheckHResult(
            history->ClearWithId(HStringReference(app_id.c_str()).Get()),
            "NativeToastTest::ClearPrivateHistory");
    });
    const std::wstring missing_id = app_id + L".Missing";
    const NativeToastResult missing = TryShowNativeToast(L"Unused test message", missing_id.c_str());
    if (missing.status == NativeToastStatus::Sent) {
        std::cerr << "[FAIL] An unregistered notification identity was submitted.\n";
        return EXIT_FAILURE;
    }

    const wchar_t* message = preview
        ? GetUiStrings(UiLanguage::ZhCn).ime_readonly_environment
        : L"QiQiIME native Windows notification verification.";
    const NativeToastResult sent = TryShowNativeToast(message, app_id.c_str());
    if (sent.status == NativeToastStatus::Suppressed ||
        sent.status == NativeToastStatus::Unsupported) {
        std::cout << "[SKIP] Native Toast is disabled or unavailable in this session.\n";
        return 77;
    }
    if (sent.status != NativeToastStatus::Sent) {
        std::cerr << "[FAIL] Native Toast API failed, hr=" << sent.result << '\n';
        return EXIT_FAILURE;
    }
    UINT32 count = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
        ComPtr<ABI::Windows::Foundation::Collections::IVectorView<ToastNotification*>> notifications;
        result = readable_history->GetHistoryWithId(
            HStringReference(app_id.c_str()).Get(), &notifications);
        if (FAILED(result)) return EXIT_FAILURE;
        result = notifications->get_Size(&count);
        if (FAILED(result)) return EXIT_FAILURE;
        if (count != 0) break;
        ::Sleep(25);
    } while (std::chrono::steady_clock::now() < deadline);
    if (count != 1) {
        std::cerr << "[FAIL] Native Toast was not retained in its private notification history.\n";
        return EXIT_FAILURE;
    }
    std::cout << "[PASS] Native Windows Toast accepted and present in notification history.\n";
    if (preview) ::Sleep(8'000);
    return EXIT_SUCCESS;
}

void RunSettingsMessageTests() {
    TestNativeToastPreferenceAndFallback();
    TestNativeToastCooldown();
    TestAppContainerSettingsLaunch();
    TestLiveThemeAndLanguage();
    TestDictionaryManagerLaunch();
    TestPromptModalBehavior();
    TestNonModalD2DToast();
}

} // namespace qiqi::test
