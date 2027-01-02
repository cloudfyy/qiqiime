// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/test.h"
#include "ime/svc/flowfixture.h"
#include "common/clipboard.h"
#include "common/log/logger.h"
#include "common/config/dataclient.h"
#include "common/config/configclient.h"
#include "common/platform/datapath.h"
#include "common/support/dictfiles.h"
#include "common/ui/settings.h"
#include "common/ui/toast.h"

#include <atomic>

namespace qiqi::test::service_cases {
namespace {

thread_local size_t settings_launch_count = 0;
std::atomic<size_t>
    primary_publish_apply_calls{0};
std::atomic<size_t>
    unexpected_data_apply_calls{0};
std::atomic<HRESULT> notification_data_apply_result{S_OK};
std::atomic<HANDLE> notification_data_apply_gate{nullptr};
std::atomic<HANDLE> notification_data_apply_started{nullptr};
std::atomic<HANDLE> notification_data_apply_finished{nullptr};
thread_local ComPtr<QiQiTextService>* release_during_native_toast = nullptr;
thread_local bool retained_during_native_toast = false;
thread_local HRESULT release_during_native_toast_result = S_OK;

NativeToastResult ReleaseServiceDuringNativeToast(std::wstring_view) noexcept {
    if (release_during_native_toast && *release_during_native_toast) {
        notification_data_apply_result.store(S_OK, std::memory_order_release);
        #pragma warning(suppress : 26447) // The exercised TSF method reports failures through HRESULT.
        release_during_native_toast_result =
            (*release_during_native_toast)->Deactivate();
        retained_during_native_toast = release_during_native_toast->Detach()->Release() != 0;
    }
    return {NativeToastStatus::Suppressed};
}

HRESULT ApplyDataForNotificationTest(
    const data::Request&, data::Result&) noexcept {
    if (const HANDLE gate = notification_data_apply_gate.load(std::memory_order_acquire)) {
        const HANDLE finished = notification_data_apply_finished.load(std::memory_order_acquire);
        const auto signal_finished = gsl::finally([finished]() noexcept {
            if (finished) QIQI_TEST_CHECK_CLEANUP(::SetEvent(finished));
        });
        if (const HANDLE started = notification_data_apply_started.load(std::memory_order_acquire);
            started && !::SetEvent(started)) {
            return LastErrorToHResult();
        }
        const DWORD waited = ::WaitForSingleObject(gate, 5'000);
        if (waited == WAIT_TIMEOUT) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        if (waited == WAIT_FAILED) return LastErrorToHResult();
        if (waited != WAIT_OBJECT_0) {
            QIQI_LOG_ERROR("Unexpected notification test gate wait (result={})", waited);
            return E_UNEXPECTED;
        }
    }
    return notification_data_apply_result.load(std::memory_order_acquire);
}

HRESULT LaunchSettingsForTest(
    HINSTANCE, HWND) noexcept {
    ++settings_launch_count;
    return S_OK;
}

HRESULT FailSettingsLaunchForTest(
    HINSTANCE, HWND) noexcept {
    ++settings_launch_count;
    return E_ACCESSDENIED;
}

HRESULT CapturePrimaryPublishForTest(
    const data::Request& request,
    data::Result&) noexcept {
    if (request.mutations.size() ==
            1 &&
        request.mutations.front().kind ==
            data::Kind::PrimaryDictionary &&
        request.mutations.front().operation ==
            data::Operation::Publish) {
        primary_publish_apply_calls.fetch_add(
            1,
            std::memory_order_release);
        return S_OK;
    }
    unexpected_data_apply_calls.fetch_add(
        1,
        std::memory_order_release);
    return E_UNEXPECTED;
}

void PumpThreadMessages() noexcept {
    MSG message{};
    while (::PeekMessageW(
        &message,
        nullptr,
        0,
        0,
        PM_REMOVE)) {
        ::TranslateMessage(
            &message);
        ::DispatchMessageW(
            &message);
    }
}

} // namespace

void TestActivationRestoresConfiguredInputMode() {
    const qiqi::test::TsfTestCaseTrace
        test_case_trace(__func__);
    const ServiceFlowTestFixture fixture;
    for (const bool default_chinese :
         {false, true}) {
        QiQiConfig config;
        config.primary_dict =
            PrimaryDict::BuiltinOnly;
        config.enable_jidian_extra =
            false;
        config.show_status_bar =
            false;
        config.default_chinese_mode =
            default_chinese;
        QIQI_TEST_CHECK(
            SaveConfig(config));

        auto service =
            MakeComObject<
                QiQiTextService>(
                g_dll_instance);
        auto manager =
            MakeComObject<
                MockTfThreadMgr>();
        auto context =
            MakeComObject<
                MockTfContext>();
        const auto expected_mode =
            default_chinese ? 1 : 0;
        QIQI_TEST_CHECK(
            service->Activate(
                manager.Get(), 1) ==
            S_OK);
        QIQI_TEST_CHECK(
            manager
                    ->openclose_compartment_
                    ->last_val_ ==
            expected_mode);
        QIQI_TEST_CHECK(
            ((manager
                  ->convmode_compartment_
                  ->last_val_ &
              TF_CONVERSIONMODE_NATIVE) !=
             0) ==
            default_chinese);

        ComPtr<ITfKeyEventSink> keys;
        QIQI_TEST_CHECK(
            SUCCEEDED(
                service->QueryInterface(
                    IID_PPV_ARGS(
                        &keys))));
        BOOL eaten = FALSE;
        QIQI_TEST_CHECK(
            keys->OnPreservedKey(
                context.Get(),
                kGuidPreservedKeyToggleMode,
                &eaten) == S_OK &&
            eaten);
        QIQI_TEST_CHECK(
            manager
                    ->openclose_compartment_
                    ->last_val_ ==
            (default_chinese ? 0 : 1));
        QIQI_TEST_CHECK(
            service->Deactivate() ==
            S_OK);
        QIQI_TEST_CHECK(
            service->Activate(
                manager.Get(), 1) ==
            S_OK);
        QIQI_TEST_CHECK(
            manager
                    ->openclose_compartment_
                    ->last_val_ ==
            expected_mode);
        QIQI_TEST_CHECK(
            ((manager
                  ->convmode_compartment_
                  ->last_val_ &
              TF_CONVERSIONMODE_NATIVE) !=
             0) ==
            default_chinese);
        QIQI_TEST_CHECK(
            service->Deactivate() ==
            S_OK);
    }
}

void TestFunctionalLimitationNotifications() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    const ServiceFlowTestFixture fixture;
    const ScopedKernelHandle apply_gate(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    QIQI_TEST_CHECK(apply_gate);
    QiQiConfig config;
    config.toast_notice_cooldown =
        ToastNoticeCooldown::EveryTime;
    config.primary_dict = PrimaryDict::BuiltinOnly;
    config.enable_jidian_extra = false;
    config.show_status_bar = false;
    config.default_chinese_mode = true;
    config.auto_commit_4code = false;
    QIQI_TEST_CHECK(SaveConfig(config));
    const auto reset_route = gsl::finally([]() noexcept {
        config::SetConfigReadRouteOverrideForTest(std::nullopt);
    });
    for (const auto& [route, language, expected] : {
             std::tuple{config::ConfigReadRoute::AppContainerRegistry, UiLanguage::ZhCn,
                        GetUiStrings(UiLanguage::ZhCn).ime_readonly_environment},
             std::tuple{config::ConfigReadRoute::BuiltinDefaults, UiLanguage::EnUs,
                        GetUiStrings(UiLanguage::EnUs).ime_builtin_environment},
             std::tuple{config::ConfigReadRoute::Broker, UiLanguage::ZhCn,
                        static_cast<const wchar_t*>(nullptr)}}) {
        config.ui_language = language;
        QIQI_TEST_CHECK(SaveConfig(config));
        config::SetConfigReadRouteOverrideForTest(route);
        auto service = MakeComObject<QiQiTextService>(g_dll_instance);
        auto manager = MakeComObject<MockTfThreadMgr>();
        const auto* foreground = ::GetForegroundWindow();
        QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
        ScopedWindow toast(FindThreadWindowByClass(kSettingsToastWndClass));
        if (expected) {
            QIQI_TEST_CHECK(toast && ControlText(toast.Get()) == expected);
            QIQI_TEST_CHECK((::GetWindowLongPtrW(toast.Get(), GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0);
            QIQI_TEST_CHECK(::GetForegroundWindow() == foreground);
        } else {
            QIQI_TEST_CHECK(!toast);
        }
        toast.Reset();

        auto* const button = dynamic_cast<LangBarButton*>(manager->langbar_item_.Get());
        QIQI_TEST_CHECK(button);
        const bool read_only = route != config::ConfigReadRoute::Broker;
        const auto& strings = GetUiStrings(language);
        ScopedGdiHandle<HBRUSH> background;
        const auto menu = LangBarButton::BuildSharedPopupMenu(button->State(), nullptr, background);
        QIQI_TEST_CHECK(menu);
        constexpr auto kUiLanguage = std::to_underlying(LangBarMenuId::ToggleUiLanguage);
        constexpr auto kInputMode = std::to_underlying(LangBarMenuId::ToggleChinese);
        std::array<wchar_t, 128> label{};
        QIQI_TEST_CHECK(::GetMenuStringW(menu.Get(), kUiLanguage, label.data(),
            gsl::narrow_cast<int>(label.size()), MF_BYCOMMAND) > 0);
        QIQI_TEST_CHECK(std::wstring_view(label.data()) ==
            (read_only ? strings.ime_readonly_environment : strings.menu_toggle_ui_lang));
        QIQI_TEST_CHECK(((::GetMenuState(menu.Get(), kUiLanguage, MF_BYCOMMAND) & MFS_DISABLED) != 0) == read_only);
        QIQI_TEST_CHECK((::GetMenuState(menu.Get(), kInputMode, MF_BYCOMMAND) & MFS_DISABLED) == 0);

        const auto revision = QueryRegistryConfigSequence();
        QIQI_TEST_CHECK(button->OnMenuSelect(kUiLanguage) == S_OK);
        const ScopedWindow switch_notice(FindThreadWindowByClass(kSettingsToastWndClass));
        if (read_only) {
            QIQI_TEST_CHECK(switch_notice && ControlText(switch_notice.Get()) == strings.ime_readonly_environment);
            QIQI_TEST_CHECK(QueryRegistryConfigSequence() == revision && button->State().ui_language == language);
        } else {
            QIQI_TEST_CHECK(!switch_notice && QueryRegistryConfigSequence() > revision);
            QIQI_TEST_CHECK(button->State().ui_language == UiLanguage::EnUs);
        }
        QIQI_TEST_CHECK(button->State().chinese_mode);
        QIQI_TEST_CHECK(button->OnMenuSelect(kInputMode) == S_OK && !button->State().chinese_mode);
        QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    }
    config::SetConfigReadRouteOverrideForTest(std::nullopt);

    const auto user_dictionary = fixture.AppDataDirectory() / L"notification-user.txt";
    QIQI_TEST_CHECK(WriteFileAtomically(
        user_dictionary, codec::AsByteSpan("abcd notice-one notice-two\n")));
    config.user_dict_path = user_dictionary.wstring();
    config.dynamic_phrase_freq = true;
    config.ui_language = UiLanguage::EnUs;
    QIQI_TEST_CHECK(SaveConfig(config));
    notification_data_apply_result.store(E_ACCESSDENIED, std::memory_order_release);
    data::SetApplyOverrideForTest(&ApplyDataForNotificationTest);
    const auto restore_apply = gsl::finally([]() noexcept {
        notification_data_apply_result.store(S_OK, std::memory_order_release);
        data::SetApplyOverrideForTest(nullptr);
    });
    auto service = MakeComObject<QiQiTextService>(g_dll_instance);
    const auto recover_before_teardown = gsl::finally([]() noexcept {
        notification_data_apply_result.store(S_OK, std::memory_order_release);
    });
    auto manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    auto context = MakeComObject<MockTfContext>();
    BOOL eaten = FALSE;
    auto clean_keyboard_state =
        fixture.CleanKeyboardState();
    QIQI_TEST_CHECK(
        ::SetKeyboardState(
            clean_keyboard_state.data()));
    for (const UINT key : {'A', 'B', 'C', 'D'}) {
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
    }
    const auto* foreground = ::GetForegroundWindow();
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_SPACE, 0, &eaten) == S_OK && eaten);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!FindThreadWindowByClass(kSettingsToastWndClass) &&
           std::chrono::steady_clock::now() < deadline) {
        PumpThreadMessages();
        ::Sleep(1);
    }
    ScopedWindow toast(FindThreadWindowByClass(kSettingsToastWndClass));
    QIQI_TEST_CHECK(toast && ControlText(toast.Get()) ==
        GetUiStrings(UiLanguage::EnUs).ime_dictionary_write_failed);
    QIQI_TEST_CHECK(context->range_->text_ == L"notice-one");
    QIQI_TEST_CHECK(::GetWindowThreadProcessId(toast.Get(), nullptr) == ::GetCurrentThreadId());
    QIQI_TEST_CHECK(::GetForegroundWindow() == foreground);
    toast.Reset();
    notification_data_apply_result.store(S_OK, std::memory_order_release);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    service.Reset();
    service = MakeComObject<QiQiTextService>(g_dll_instance);
    manager = MakeComObject<MockTfThreadMgr>();
    context = MakeComObject<MockTfContext>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    QIQI_TEST_CHECK(
        ::SetKeyboardState(
            clean_keyboard_state.data()));
    notification_data_apply_result.store(E_ACCESSDENIED, std::memory_order_release);
    notification_data_apply_gate.store(apply_gate.Get(), std::memory_order_release);
    const auto release_gate = gsl::finally([&]() noexcept {
        notification_data_apply_gate.store(nullptr, std::memory_order_release);
        QIQI_TEST_CHECK_CLEANUP(::SetEvent(apply_gate.Get()));
    });
    for (const UINT key : {'A', 'B', 'C', 'D'}) {
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
    }
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_SPACE, 0, &eaten) == S_OK && eaten);
    release_during_native_toast = std::addressof(service);
    retained_during_native_toast = false;
    release_during_native_toast_result = S_OK;
    const auto previous_sender = SetNativeToastSenderForTest(&ReleaseServiceDuringNativeToast);
    const auto restore_sender = gsl::finally([previous_sender]() noexcept {
        release_during_native_toast = nullptr;
        SetNativeToastSenderForTest(previous_sender);
    });
    QIQI_TEST_CHECK(::SetEvent(apply_gate.Get()));
    const auto release_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (service && std::chrono::steady_clock::now() < release_deadline) {
        PumpThreadMessages();
        ::Sleep(1);
    }
    if (service || !retained_during_native_toast) {
        std::cerr << "[FAIL] Native notification retention (external_reference="
                  << static_cast<bool>(service) << ", retained_by_handler="
                  << retained_during_native_toast << ")\n";
    }
    QIQI_TEST_CHECK(!service && retained_during_native_toast);
    QIQI_TEST_CHECK(release_during_native_toast_result == S_OK);
}

void TestExplicitDictionaryFailureNotifications() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    const ServiceFlowTestFixture fixture;
    const auto dictionary_path = fixture.AppDataDirectory() / L"readonly-user.txt";
    constexpr std::string_view dictionary_text = "abcd notice-one notice-two\n";
    QIQI_TEST_CHECK(WriteFileAtomically(dictionary_path, codec::AsByteSpan(dictionary_text)));
    const auto restore_permissions = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(::SetFileAttributesW(dictionary_path.c_str(), FILE_ATTRIBUTE_NORMAL));
    });
    const auto restore_route = gsl::finally([]() noexcept {
        config::SetConfigReadRouteOverrideForTest(std::nullopt);
        ResetSettingsToastCooldownForTest();
    });
    for (const auto& [route, language] : {
             std::pair{config::ConfigReadRoute::AppContainerRegistry, UiLanguage::ZhCn},
             std::pair{config::ConfigReadRoute::BuiltinDefaults, UiLanguage::EnUs}}) {
        QiQiConfig config;
        config.primary_dict = PrimaryDict::BuiltinOnly;
        config.enable_jidian_extra = false;
        config.auto_commit_4code = false;
        config.show_status_bar = false;
        config.user_dict_path = dictionary_path.wstring();
        config.ui_language = language;
        config.toast_notice_cooldown = ToastNoticeCooldown::OneDay;
        QIQI_TEST_CHECK(SaveConfig(config));
        config::SetConfigReadRouteOverrideForTest(route);
        ResetSettingsToastCooldownForTest();
        auto service = MakeComObject<QiQiTextService>(g_dll_instance);
        auto manager = MakeComObject<MockTfThreadMgr>();
        auto context = MakeComObject<MockTfContext>();
        QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
        {
            const ScopedWindow startup_toast(FindThreadWindowByClass(kSettingsToastWndClass));
            QIQI_TEST_CHECK(startup_toast);
        }
        QIQI_TEST_CHECK(::SetFileAttributesW(dictionary_path.c_str(), FILE_ATTRIBUTE_READONLY));
        BOOL eaten = FALSE;
        auto clean_keyboard = fixture.CleanKeyboardState();
        QIQI_TEST_CHECK(::SetKeyboardState(clean_keyboard.data()));
        for (const UINT key : {'A', 'B', 'C', 'D'}) {
            QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
        }
        const auto preedit = context->range_->text_;
        for (const auto& [key, shift] : {
                 std::pair<UINT, bool>{'2', false}, {VK_NUMPAD2, false},
                 {'2', true}, {VK_DELETE, false}}) {
            auto keyboard = fixture.CleanKeyboardState();
            gsl::at(keyboard, VK_CONTROL) = 0x80;
            gsl::at(keyboard, VK_SHIFT) = shift ? 0x80 : 0;
            QIQI_TEST_CHECK(::SetKeyboardState(keyboard.data()));
            QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
            PumpThreadMessages();
            QIQI_TEST_CHECK(!FindThreadWindowByClass(kSettingsToastWndClass));
            const auto* foreground = ::GetForegroundWindow();
            const HRESULT key_result = service->OnKeyDown(context.Get(), key, 0, &eaten);
            if (key_result != S_OK || !eaten) {
                std::cerr << "[TRACE] dictionary-edit key failure (key=" << key
                    << ", shift=" << shift << ", hr=0x" << std::hex
                    << static_cast<unsigned long>(key_result) << std::dec
                    << ", eaten=" << eaten << ", route=" << std::to_underlying(route) << ")\n";
            }
            QIQI_TEST_CHECK(key_result == S_OK && eaten);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!FindThreadWindowByClass(kSettingsToastWndClass) &&
                   std::chrono::steady_clock::now() < deadline) {
                PumpThreadMessages();
                ::Sleep(1);
            }
            const ScopedWindow toast(FindThreadWindowByClass(kSettingsToastWndClass));
            QIQI_TEST_CHECK(toast && ControlText(toast.Get()) ==
                GetUiStrings(language).ime_dictionary_edit_failed);
            QIQI_TEST_CHECK(::GetForegroundWindow() == foreground);
            QIQI_TEST_CHECK(context->range_->text_ == preedit);
            std::string actual;
            QIQI_TEST_CHECK(ReadFileToUtf8String(dictionary_path, actual) && actual == dictionary_text);
        }
        QIQI_TEST_CHECK(service->Deactivate() == S_OK);
        config::SetConfigReadRouteOverrideForTest(std::nullopt);
    }

    config::SetConfigReadRouteOverrideForTest(std::nullopt);
    ResetSettingsToastCooldownForTest();
    const auto retry_dictionary = fixture.AppDataDirectory() / L"retry-user.txt";
    QIQI_TEST_CHECK(WriteFileAtomically(retry_dictionary, codec::AsByteSpan(dictionary_text)));
    QiQiConfig retry_config;
    retry_config.primary_dict = PrimaryDict::BuiltinOnly;
    retry_config.enable_jidian_extra = false;
    retry_config.user_dict_path = retry_dictionary.wstring();
    retry_config.toast_notice_cooldown = ToastNoticeCooldown::EveryTime;
    QIQI_TEST_CHECK(SaveConfig(retry_config));
    auto retry_service = MakeComObject<QiQiTextService>(g_dll_instance);
    auto retry_manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(retry_service->Activate(retry_manager.Get(), 1) == S_OK);
    QIQI_TEST_CHECK(!FindThreadWindowByClass(kSettingsToastWndClass));
    const auto lock_path = GetSyncChannelDirectoryForFile(retry_dictionary) / dictionary_files::kSyncWriterLock;
    QIQI_TEST_CHECK(std::filesystem::exists(lock_path));
    {
        const ScopedFileHandle lock(::CreateFileW(lock_path.c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        QIQI_TEST_CHECK(lock);
        OVERLAPPED position{};
        QIQI_TEST_CHECK(::LockFileEx(lock.Get(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
            0, 1, 0, &position));
        const auto release_lock = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(::UnlockFileEx(lock.Get(), 0, 1, 0, &position));
        });
        std::filesystem::last_write_time(retry_dictionary,
            std::filesystem::file_time_type::clock::now() + std::chrono::seconds(20));
        QIQI_TEST_CHECK(retry_service->OnSetFocus(TRUE) == S_OK);
        PumpThreadMessages();
        QIQI_TEST_CHECK(!FindThreadWindowByClass(kSettingsToastWndClass));
    }
    QIQI_TEST_CHECK(retry_service->Deactivate() == S_OK);
}

void
TestAsyncPrimaryDictionaryPublishAfterConfigChange() {
    const qiqi::test::TsfTestCaseTrace
        test_case_trace(__func__);
    const ServiceFlowTestFixture fixture;
    primary_publish_apply_calls.store(
        0,
        std::memory_order_release);
    unexpected_data_apply_calls.store(
        0,
        std::memory_order_release);
    data::SetApplyOverrideForTest(
        &CapturePrimaryPublishForTest);
    const auto reset_data_apply =
        gsl::finally(
            []() noexcept {
                data::
                    SetApplyOverrideForTest(
                        nullptr);
            });

    auto service =
        MakeComObject<QiQiTextService>(
            g_dll_instance);
    QIQI_TEST_CHECK(
        primary_publish_apply_calls.load(
            std::memory_order_acquire) ==
        0);
    const auto manager =
        MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(
        service->ActivateEx(
            manager.Get(),
            1,
            0) == S_OK);
    QIQI_TEST_CHECK(
        primary_publish_apply_calls.load(
            std::memory_order_acquire) ==
        0);
    QIQI_TEST_CHECK(
        unexpected_data_apply_calls.load(
            std::memory_order_acquire) ==
        0);

    const auto settle =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(100);
    while (
        std::chrono::steady_clock::now() <
        settle) {
        PumpThreadMessages();
        ::Sleep(1);
    }
    QIQI_TEST_CHECK(
        primary_publish_apply_calls.load(
            std::memory_order_acquire) ==
        0);
    QIQI_TEST_CHECK(
        unexpected_data_apply_calls.load(
            std::memory_order_acquire) ==
        0);

    QiQiConfig updated =
        LoadConfig();
    updated.page_size =
        updated.page_size == 5
            ? 6
            : 5;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            SaveConfigResult(
                updated)));
    ComPtr<ITfCompartmentEventSink>
        compartment_sink;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            service->QueryInterface(
                IID_PPV_ARGS(
                    &compartment_sink))));
    QIQI_TEST_CHECK(
        SUCCEEDED(
            compartment_sink->OnChange(
                kGuidCompartmentConfigVersion)));
    for (int iteration = 0;
         iteration < 100 &&
         primary_publish_apply_calls.load(
             std::memory_order_acquire) ==
             0;
         ++iteration) {
        PumpThreadMessages();
        ::Sleep(1);
    }
    QIQI_TEST_CHECK(
        primary_publish_apply_calls.load(
            std::memory_order_acquire) ==
        0);

    updated.primary_dict =
        updated.primary_dict ==
                PrimaryDict::Jidian
            ? PrimaryDict::Haifeng
            : PrimaryDict::Jidian;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            SaveConfigResult(
                updated)));
    QIQI_TEST_CHECK(
        SUCCEEDED(
            compartment_sink->OnChange(
                kGuidCompartmentConfigVersion)));
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::seconds(5);
    while (
        primary_publish_apply_calls.load(
            std::memory_order_acquire) ==
            0 &&
        std::chrono::steady_clock::now() <
            deadline) {
        PumpThreadMessages();
        std::this_thread::yield();
    }
    QIQI_TEST_CHECK(
        primary_publish_apply_calls.load(
            std::memory_order_acquire) ==
        1);
    QIQI_TEST_CHECK(
        unexpected_data_apply_calls.load(
            std::memory_order_acquire) ==
        0);

    const auto completion_deadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(100);
    while (
        std::chrono::steady_clock::now() <
        completion_deadline) {
        PumpThreadMessages();
        ::Sleep(1);
    }
    QIQI_TEST_CHECK(
        primary_publish_apply_calls.load(
            std::memory_order_acquire) ==
        1);
    compartment_sink.Reset();
    QIQI_TEST_CHECK(
        service->Deactivate() == S_OK);
}

void TestDeactivateDoesNotWaitForDictionaryWrite() {
    const qiqi::test::TsfTestCaseTrace trace(__func__);
    const ServiceFlowTestFixture fixture;
    auto config = LoadConfig();
    const auto user = fixture.AppDataDirectory() / L"deactivate-user.txt";
    QIQI_TEST_CHECK(WriteFileAtomically(user, codec::AsByteSpan("abcd first-word second-word\n")));
    config.user_dict_path = user.wstring();
    config.dynamic_phrase_freq = true;
    QIQI_TEST_CHECK(SaveConfig(config));
    const ScopedKernelHandle blocked(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    const ScopedKernelHandle started(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    const ScopedKernelHandle finished(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    QIQI_TEST_CHECK(blocked && started && finished);
    notification_data_apply_result = S_OK;
    notification_data_apply_gate = blocked.Get();
    notification_data_apply_started = started.Get();
    notification_data_apply_finished = finished.Get();
    data::SetApplyOverrideForTest(&ApplyDataForNotificationTest);
    const auto restore = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(::SetEvent(blocked.Get()));
        notification_data_apply_gate = nullptr;
        notification_data_apply_started = nullptr;
        notification_data_apply_finished = nullptr;
        data::SetApplyOverrideForTest(nullptr);
    });
    auto keyboard = fixture.CleanKeyboardState();
    QIQI_TEST_CHECK(::SetKeyboardState(keyboard.data()));
    auto service = MakeComObject<QiQiTextService>(g_dll_instance);
    const auto manager = MakeComObject<MockTfThreadMgr>();
    const auto context = MakeComObject<MockTfContext>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    BOOL eaten = FALSE;
    for (const UINT key : {'A', 'B', 'C', 'D'}) {
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
    }
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_SPACE, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(::WaitForSingleObject(started.Get(), 5'000) == WAIT_OBJECT_0);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    service.Reset();
    QIQI_TEST_CHECK(::WaitForSingleObject(finished.Get(), 0) == WAIT_TIMEOUT);
    QIQI_TEST_CHECK(::SetEvent(blocked.Get()));
    QIQI_TEST_CHECK(::WaitForSingleObject(finished.Get(), 5'000) == WAIT_OBJECT_0);
}

void TestQiQiTextServiceLifecycleAndKeyFlow() {
    TestDeactivateDoesNotWaitForDictionaryWrite();
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    const ServiceFlowTestFixture fixture;
    const auto& temp_appdata = fixture.AppDataDirectory();
    auto clean_kb_state = fixture.CleanKeyboardState();

    RunTsfTestStage("service.input-method-switch", TestInputMethodSwitchCompositionPolicy);
    RunTsfTestStage("service.focus-change-policy", TestFocusChangeCompositionPolicy);
    RunTsfTestStage("service.code-completion", TestCodeCompletionConfigReload);

    auto service = MakeComObject<QiQiTextService>(g_dll_instance);

    // QueryInterface coverage for all supported interfaces
    QIQI_TEST_CHECK(service->QueryInterface(IID_IUnknown, nullptr) == E_INVALIDARG);
    void* out = nullptr;
    QIQI_TEST_CHECK(service->QueryInterface(IID_IClassFactory, &out) == E_NOINTERFACE && out == nullptr);

    ComPtr<ITfTextInputProcessor> tip_base;
    ComPtr<ITfTextInputProcessorEx> tip_ex;
    ComPtr<ITfThreadMgrEventSink> tm_sink;
    ComPtr<ITfKeyEventSink> key_sink;
    ComPtr<ITfCompositionSink> comp_sink;
    ComPtr<ITfTextLayoutSink> layout_sink;
    ComPtr<ITfFunctionProvider> func_prov;
    ComPtr<ITfFunction> fn_base;
    ComPtr<ITfFnConfigure> fn_cfg;
    ComPtr<ITfDisplayAttributeProvider> disp_attr_prov;
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&tip_base))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&tip_ex))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&tm_sink))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&key_sink))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&comp_sink))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&layout_sink))));
    layout_sink.Reset();
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&func_prov))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&fn_base))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&fn_cfg))));
    QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&disp_attr_prov))));
    fn_base.Reset();

    // Test ITfFunctionProvider & ITfFnConfigure
    QIQI_TEST_CHECK(func_prov->GetType(nullptr) == E_INVALIDARG);
    GUID fp_guid{};
    QIQI_TEST_CHECK(SUCCEEDED(func_prov->GetType(&fp_guid)) && IsEqualGUID(fp_guid, kClsidQiQiTextService));
    QIQI_TEST_CHECK(func_prov->GetDescription(nullptr) == E_INVALIDARG);
    ScopedBstr fp_desc;
    QIQI_TEST_CHECK(SUCCEEDED(func_prov->GetDescription(fp_desc.Put())) && fp_desc.IsValid());
    QIQI_TEST_CHECK(func_prov->GetFunction(GUID_NULL, IID_ITfFnConfigure, nullptr) == E_INVALIDARG);
    ComPtr<IUnknown> fn_unk;
    QIQI_TEST_CHECK(func_prov->GetFunction(kGuidProfileWubi86, IID_ITfFnConfigure, &fn_unk) == E_NOINTERFACE);
    QIQI_TEST_CHECK(SUCCEEDED(func_prov->GetFunction(GUID_NULL, IID_ITfFnConfigure, &fn_unk)) && fn_unk);
    fn_unk.Reset();

    QIQI_TEST_CHECK(fn_cfg->GetDisplayName(nullptr) == E_INVALIDARG);
    ScopedBstr fn_name;
    QIQI_TEST_CHECK(SUCCEEDED(fn_cfg->GetDisplayName(fn_name.Put())) && fn_name.IsValid());
    func_prov.Reset();
    fn_cfg.Reset();

    // Test ITfDisplayAttributeProvider & IEnumTfDisplayAttributeInfo & ITfDisplayAttributeInfo
    QIQI_TEST_CHECK(disp_attr_prov->EnumDisplayAttributeInfo(nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(disp_attr_prov->GetDisplayAttributeInfo(kGuidDisplayAttributeInput, nullptr) == E_INVALIDARG);
    ComPtr<ITfDisplayAttributeInfo> attr_info;
    QIQI_TEST_CHECK(disp_attr_prov->GetDisplayAttributeInfo(kGuidProfileWubi86, &attr_info) == E_INVALIDARG);
    QIQI_TEST_CHECK(SUCCEEDED(disp_attr_prov->GetDisplayAttributeInfo(kGuidDisplayAttributeInput, &attr_info)) && attr_info);
    QIQI_TEST_CHECK(attr_info->QueryInterface(IID_IUnknown, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(attr_info->QueryInterface(IID_IClassFactory, &out) == E_NOINTERFACE);
    ComPtr<ITfDisplayAttributeInfo> attr_qi;
    QIQI_TEST_CHECK(SUCCEEDED(attr_info->QueryInterface(IID_PPV_ARGS(&attr_qi))) && attr_qi);
    attr_qi.Reset();
    QIQI_TEST_CHECK(attr_info->GetGUID(nullptr) == E_INVALIDARG);
    GUID attr_guid{};
    QIQI_TEST_CHECK(SUCCEEDED(attr_info->GetGUID(&attr_guid)) && IsEqualGUID(attr_guid, kGuidDisplayAttributeInput));
    QIQI_TEST_CHECK(attr_info->GetDescription(nullptr) == E_INVALIDARG);
    ScopedBstr attr_desc;
    QIQI_TEST_CHECK(SUCCEEDED(attr_info->GetDescription(attr_desc.Put())) && attr_desc.IsValid());
    QIQI_TEST_CHECK(attr_info->GetAttributeInfo(nullptr) == E_INVALIDARG);
    TF_DISPLAYATTRIBUTE da{};
    QIQI_TEST_CHECK(SUCCEEDED(attr_info->GetAttributeInfo(&da)) &&
                    da.lsStyle == TF_LS_DOT && da.crLine.type == TF_CT_NONE);
    QIQI_TEST_CHECK(QiQiDisplayAttributeInfo::BuildAttribute(CompositionUnderlineStyle::Solid, true).lsStyle ==
                    TF_LS_SOLID);
    QIQI_TEST_CHECK(QiQiDisplayAttributeInfo::BuildAttribute(CompositionUnderlineStyle::Dash, false).lsStyle ==
                    TF_LS_DASH);
    QIQI_TEST_CHECK(QiQiDisplayAttributeInfo::BuildAttribute(CompositionUnderlineStyle::Squiggle, true).lsStyle ==
                    TF_LS_SQUIGGLE);
    QIQI_TEST_CHECK(QiQiDisplayAttributeInfo::BuildAttribute(CompositionUnderlineStyle::None, false).lsStyle ==
                    TF_LS_NONE);
    QIQI_TEST_CHECK(attr_info->SetAttributeInfo(nullptr) == E_INVALIDARG);
    da.fBoldLine = TRUE;
    QIQI_TEST_CHECK(SUCCEEDED(attr_info->SetAttributeInfo(&da)));
    QIQI_TEST_CHECK(SUCCEEDED(attr_info->Reset()));

    ComPtr<IEnumTfDisplayAttributeInfo> enum_attr;
    QIQI_TEST_CHECK(SUCCEEDED(disp_attr_prov->EnumDisplayAttributeInfo(&enum_attr)) && enum_attr);
    QIQI_TEST_CHECK(enum_attr->QueryInterface(IID_IUnknown, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(enum_attr->QueryInterface(IID_IClassFactory, &out) == E_NOINTERFACE);
    ComPtr<IEnumTfDisplayAttributeInfo> enum_qi;
    QIQI_TEST_CHECK(SUCCEEDED(enum_attr->QueryInterface(IID_PPV_ARGS(&enum_qi))) && enum_qi);
    enum_qi.Reset();
    QIQI_TEST_CHECK(enum_attr->Clone(nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(enum_attr->Next(1, nullptr, nullptr) == E_INVALIDARG);
    ComPtr<ITfDisplayAttributeInfo> fetched_info;
    ULONG fetched = 99;
    QIQI_TEST_CHECK(enum_attr->Next(0, &fetched_info, &fetched) == S_OK && fetched == 0);
    QIQI_TEST_CHECK(enum_attr->Next(1, &fetched_info, &fetched) == S_OK && fetched == 1 && fetched_info);
    fetched_info.Reset();
    QIQI_TEST_CHECK(enum_attr->Next(1, &fetched_info, &fetched) == S_FALSE && fetched == 0);
    QIQI_TEST_CHECK(SUCCEEDED(enum_attr->Reset()));
    QIQI_TEST_CHECK(enum_attr->Next(2, &fetched_info, &fetched) == S_FALSE && fetched == 1 && fetched_info);
    fetched_info.Reset();
    QIQI_TEST_CHECK(SUCCEEDED(enum_attr->Reset()));
    QIQI_TEST_CHECK(SUCCEEDED(enum_attr->Skip(1)));
    QIQI_TEST_CHECK(enum_attr->Skip(1) == S_FALSE);
    ComPtr<IEnumTfDisplayAttributeInfo> cloned_enum;
    QIQI_TEST_CHECK(SUCCEEDED(enum_attr->Clone(&cloned_enum)) && cloned_enum);
    cloned_enum.Reset();
    enum_attr.Reset();
    attr_info.Reset();
    disp_attr_prov.Reset();

    // Deactivate before Activate (exercises UninitKeyEventSink / UninitThreadMgrEventSink early-return)
    QIQI_TEST_CHECK(SUCCEEDED(service->Deactivate()));

    // Activate failure paths
    QIQI_TEST_CHECK(service->ActivateEx(nullptr, 1, 0) == E_INVALIDARG);
    {
        const qiqi::test::TsfTestCaseTrace case_trace("activation.null-client-rollback-retry");
        const auto manager = MakeComObject<MockTfThreadMgr>();
        const auto deactivate = gsl::finally([&]() noexcept { QIQI_TEST_CHECK(service->Deactivate() == S_OK); });
        QIQI_TEST_CHECK(service->ActivateEx(manager.Get(), TF_CLIENTID_NULL, 0) == E_FAIL);
        QIQI_TEST_CHECK(manager->advise_thread_sink_calls_ == 1 && manager->unadvise_thread_sink_calls_ == 1);
        QIQI_TEST_CHECK(manager->advise_key_sink_calls_ == 0 && manager->unadvise_key_sink_calls_ == 0);
        QIQI_TEST_CHECK(manager->preserve_key_calls_ == 0 && manager->preserved_keys_.empty());
        QIQI_TEST_CHECK(!manager->single_sink_ && !manager->langbar_item_ && !manager->key_event_sink_);
        QIQI_TEST_CHECK(service->Deactivate() == S_OK && manager->unadvise_thread_sink_calls_ == 1);
        QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
        QIQI_TEST_CHECK(manager->advise_thread_sink_calls_ == 2 && manager->advise_key_sink_calls_ == 1);
        QIQI_TEST_CHECK(manager->preserve_key_calls_ == 4 && manager->preserved_keys_.size() == 4);
        QIQI_TEST_CHECK(service->Deactivate() == S_OK && manager->unadvise_thread_sink_calls_ == 2);
        QIQI_TEST_CHECK(manager->unadvise_key_sink_calls_ == 1 && manager->preserved_keys_.empty());
        QIQI_TEST_CHECK(!manager->single_sink_ && !manager->langbar_item_ && !manager->key_event_sink_);
    }
    auto mock_tm = MakeComObject<MockTfThreadMgr>();
    mock_tm->fail_query_source_ = true;
    QIQI_TEST_CHECK(service->ActivateEx(mock_tm.Get(), 1, 0) == E_FAIL);
    mock_tm->fail_query_source_ = false;
    mock_tm->fail_advise_ = true;
    QIQI_TEST_CHECK(service->ActivateEx(mock_tm.Get(), 1, 0) == E_FAIL);
    mock_tm->fail_advise_ = false;
    mock_tm->fail_query_key_mgr_ = true;
    QIQI_TEST_CHECK(service->ActivateEx(mock_tm.Get(), 1, 0) == E_FAIL);
    mock_tm->fail_query_key_mgr_ = false;
    mock_tm->fail_key_sink_ = true;
    QIQI_TEST_CHECK(service->ActivateEx(mock_tm.Get(), 1, 0) == E_FAIL);
    mock_tm->fail_key_sink_ = false;

    mock_tm->single_sink_result_ = E_ACCESSDENIED;
    mock_tm->add_item_result_ = E_OUTOFMEMORY;
    QIQI_TEST_CHECK(service->Activate(mock_tm.Get(), 1) == S_OK);
    QIQI_TEST_CHECK(!mock_tm->single_sink_ && !mock_tm->langbar_item_);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(mock_tm->unadvise_single_calls_ == 0 && mock_tm->remove_item_calls_ == 0);

    mock_tm->single_sink_result_ = S_OK;
    QIQI_TEST_CHECK(service->Activate(mock_tm.Get(), 1) == S_OK);
    QIQI_TEST_CHECK(mock_tm->single_sink_ && !mock_tm->langbar_item_);
    mock_tm->unadvise_single_result_ = E_FAIL;
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(mock_tm->unadvise_single_calls_ == 1 && mock_tm->remove_item_calls_ == 0);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(mock_tm->unadvise_single_calls_ == 1);

    mock_tm->single_sink_result_ = E_ACCESSDENIED;
    mock_tm->add_item_result_ = S_OK;
    mock_tm->remove_item_result_ = E_FAIL;
    QIQI_TEST_CHECK(service->Activate(mock_tm.Get(), 1) == S_OK);
    QIQI_TEST_CHECK(!mock_tm->single_sink_ && mock_tm->langbar_item_);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(mock_tm->unadvise_single_calls_ == 1 && mock_tm->remove_item_calls_ == 1);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(mock_tm->remove_item_calls_ == 1);
    mock_tm->single_sink_result_ = S_OK;
    mock_tm->unadvise_single_result_ = S_OK;
    mock_tm->remove_item_result_ = S_OK;

    TestPreservedKeyRegistrationLifetime(gsl::not_null<QiQiTextService*>(service.Get()));
    TestProcessDictCacheLifetime();
    TestDictionarySharingAndLegacyRegistryIgnored();

    // Activate success
    QIQI_TEST_CHECK(SUCCEEDED(service->Activate(mock_tm.Get(), 1)));
    QIQI_TEST_CHECK(log::IsEtwProviderRegistered());
    {
        auto peer = MakeComObject<QiQiTextService>(g_dll_instance);
        auto peer_manager = MakeComObject<MockTfThreadMgr>();
        QIQI_TEST_CHECK(peer->Activate(peer_manager.Get(), 2) == S_OK);
        QIQI_TEST_CHECK(peer->Deactivate() == S_OK);
        QIQI_TEST_CHECK(log::IsEtwProviderRegistered());
        QIQI_TEST_CHECK(peer->Activate(peer_manager.Get(), 2) == S_OK);
        QIQI_TEST_CHECK(log::IsEtwProviderRegistered());
        QIQI_TEST_CHECK(peer->Deactivate() == S_OK);
        QIQI_TEST_CHECK(log::IsEtwProviderRegistered());
    }

    RunTsfServiceLifecycleTests(
        gsl::not_null<QiQiTextService*>(service.Get()), gsl::not_null<MockTfThreadMgr*>(mock_tm.Get()));

    for (const bool commit : {true, false}) {
        TestModeSwitchCompositionPolicy(
            gsl::not_null<QiQiTextService*>(service.Get()), gsl::not_null<MockTfThreadMgr*>(mock_tm.Get()), commit);
    }

    // ThreadMgrEventSink notifications (including non-null OnSetFocus to test config hot-reload check)
    QIQI_TEST_CHECK(SUCCEEDED(tm_sink->OnInitDocumentMgr(nullptr)));
    QIQI_TEST_CHECK(SUCCEEDED(tm_sink->OnUninitDocumentMgr(nullptr)));
    QIQI_TEST_CHECK(SUCCEEDED(tm_sink->OnPushContext(nullptr)));
    QIQI_TEST_CHECK(SUCCEEDED(tm_sink->OnPopContext(nullptr)));
    auto empty_document = MakeComObject<MockTfDocumentMgr>();
    QIQI_TEST_CHECK(SUCCEEDED(tm_sink->OnSetFocus(empty_document.Get(), nullptr)));
    QIQI_TEST_CHECK(SUCCEEDED(tm_sink->OnSetFocus(nullptr, nullptr)));

    // KeyEventSink error checks
    QIQI_TEST_CHECK(key_sink->OnTestKeyDown(nullptr, 'A', 0, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(key_sink->OnKeyDown(nullptr, 'A', 0, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(key_sink->OnTestKeyUp(nullptr, VK_SHIFT, 0, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(key_sink->OnKeyUp(nullptr, VK_SHIFT, 0, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(key_sink->OnPreservedKey(nullptr, kGuidPreservedKeyToggleMode, nullptr) == E_INVALIDARG);

    const ScopedWindow popup_owner(::CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP, 100, 100, 600, 400,
        nullptr, nullptr, g_dll_instance, nullptr));
    QIQI_TEST_CHECK(popup_owner);
    auto mock_ctx = MakeComObject<MockTfContext>();
    mock_ctx->view_->hwnd_ = popup_owner.Get();
    BOOL eaten = FALSE;
    QIQI_TEST_CHECK(::SetKeyboardState(clean_kb_state.data()));

    // Reproduce hosts that omit the test callbacks, including a not-yet-bound context.
    for (const UINT key : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT}) {
        QIQI_TEST_CHECK(::SetKeyboardState(clean_kb_state.data()));
        QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), key, 0, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), key, 1LL << 30, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), key, 0, &eaten) == S_OK && eaten);
        QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 0);
        QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), key, 0, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(key_sink->OnKeyDown(nullptr, key, 0, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(key_sink->OnTestKeyUp(nullptr, key, 0, &eaten) == S_OK && eaten);
        QIQI_TEST_CHECK(key_sink->OnKeyUp(nullptr, key, 0, &eaten) == S_OK && eaten);
        QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);
    }
    // PuTTY omits the actual OnKeyUp. The accepted test release must apply once,
    // and a later physical Shift press must arm and toggle independently.
    QIQI_TEST_CHECK(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 0);
    QIQI_TEST_CHECK(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 0);
    QIQI_TEST_CHECK(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);
    for (const int modifier : {VK_CONTROL, VK_MENU, VK_LBUTTON}) {
        auto keyboard = clean_kb_state;
        gsl::at(keyboard, modifier) = 0x80;
        QIQI_TEST_CHECK(::SetKeyboardState(keyboard.data()));
        QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(::SetKeyboardState(clean_kb_state.data()));
        QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);
    }
    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_CONTROL, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);

    for (const bool test_only : {false, true}) {
        const qiqi::test::TsfTestCaseTrace case_trace(
            test_only ? "shift-letter.test-cancels" : "shift-letter.direct-cancels");
        QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
        auto keyboard = clean_kb_state;
        gsl::at(keyboard, VK_SHIFT) = 0x80;
        QIQI_TEST_CHECK(::SetKeyboardState(keyboard.data()));
        if (test_only) {
            QIQI_TEST_CHECK(key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten) == S_OK);
        } else {
            QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten) == S_OK);
        }
        QIQI_TEST_CHECK(::SetKeyboardState(clean_kb_state.data()));
        QIQI_TEST_CHECK(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
        QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);
        QIQI_TEST_CHECK(key_sink->OnSetFocus(FALSE) == S_OK);
    }

    QIQI_TEST_CHECK(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    ::Sleep(220);
    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    ::Sleep(160);
    QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);

    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    ::Sleep(360);
    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 1LL << 30, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 1LL << 30, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);

    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnSetFocus(FALSE) == S_OK);
    QIQI_TEST_CHECK(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);

    QIQI_TEST_CHECK(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    auto modified_keyboard = clean_kb_state;
    gsl::at(modified_keyboard, VK_CONTROL) = 0x80;
    QIQI_TEST_CHECK(::SetKeyboardState(modified_keyboard.data()));
    QIQI_TEST_CHECK(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(::SetKeyboardState(clean_kb_state.data()));
    QIQI_TEST_CHECK(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
    QIQI_TEST_CHECK(mock_tm->openclose_compartment_->last_val_ == 1);

    // Type 'A' then 'B' -> starts composition (BeginUIElement) then updates composition (UpdateUIElement)
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"a");
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'B', 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"ab");

    // Backspace back to 'a', then Space commits "工"
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_BACK, 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_SPACE, 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"工");

    // Direct Chinese punctuation commit when not composing
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_PERIOD, 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"。");

    // Start composing 'W', then cancel via Escape
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->range_->text_.empty());

    // 5th key push auto-commit flow (triggers Commit with non-empty composition_text and EmptyCodeBeep on 4th code "yyyx")
    ResetLastPlayedSoundForTest();
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'Y', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'Y', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'Y', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'X', 0, &eaten)));
    QIQI_TEST_CHECK(GetLastPlayedSoundForTest() == SoundEffectKind::EmptyCodeBeep);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"a");

    // Test Shift tap mode toggle while composing (commits raw code and switches to English)
    QIQI_TEST_CHECK(::SetKeyboardState(clean_kb_state.data()));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten)) && eaten == FALSE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten)) && eaten == FALSE);
    // Auto-repeat VK_SHIFT within 350ms preserves the tap candidate.
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_SHIFT, 1LL << 30, &eaten)) && eaten == FALSE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"a" && mock_ctx->last_composition_->ended_);

    // Test Shift+Click anti-mistrigger: when VK_LBUTTON is pressed during Shift release, mode is NOT toggled
    {
        std::array<BYTE, 256> mouse_kb_state{};
        gsl::at(mouse_kb_state, VK_LBUTTON) = 0x80;
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_SHIFT, 0, &eaten)) && eaten == FALSE);
        ::SetKeyboardState(mouse_kb_state.data());
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyUp(mock_ctx.Get(), VK_SHIFT, 0, &eaten)) && eaten == FALSE);
        ::SetKeyboardState(clean_kb_state.data());
    }

    // In English mode, 'A' is not eaten
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);

    // Test VK_LSHIFT / VK_RSHIFT tap toggle and Shift tap with nullptr / empty context
    {
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(nullptr, VK_LSHIFT, 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyUp(nullptr, VK_LSHIFT, 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyUp(nullptr, VK_LSHIFT, 0, &eaten)) && eaten == TRUE);
        // Now back in Chinese mode: 'A' should be eaten
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);

        // Toggle back to English using VK_RSHIFT on an unprepared context
        auto fresh_ctx = MakeComObject<MockTfContext>();
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(fresh_ctx.Get(), VK_RSHIFT, 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyUp(fresh_ctx.Get(), VK_RSHIFT, 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyUp(fresh_ctx.Get(), VK_RSHIFT, 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
    }

    // Toggle back to Chinese mode via PreservedKey (Ctrl+Space)
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyToggleMode, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidProfileWubi86, &eaten)) && eaten == FALSE);

    // Test Caps Lock (VK_CAPITAL low-order bit = 1):
    // 1) In Idle Chinese mode, letter and punctuation keys pass through as English (not eaten by Wubi composition)
    // 2) Pressing VK_CAPITAL mid-composition commits the raw English code ("ab") while letting VK_CAPITAL pass through (*pfEaten = FALSE)
    // 3) While composing, pressing a letter with Caps Lock ON commits the current candidate + uppercase letter
    {
        std::array<BYTE, 256> caps_kb_state{};
        gsl::at(caps_kb_state, VK_CAPITAL) = 0x01;
        ::SetKeyboardState(caps_kb_state.data());
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_OEM_PERIOD, 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_PERIOD, 0, &eaten)) && eaten == FALSE);

        ::SetKeyboardState(clean_kb_state.data());
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'B', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"ab");
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), VK_CAPITAL, 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_CAPITAL, 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"ab");

        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"a");

        ::SetKeyboardState(caps_kb_state.data());
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), 'B', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'B', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"工B");
        ::SetKeyboardState(clean_kb_state.data());
    }

    // Test FullWidth toggle (Shift+Space) and Chinese Punctuation toggle (Ctrl+.) PreservedKeys
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyToggleFullWidth, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), '1', 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"１");
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyToggleFullWidth, &eaten)) && eaten == TRUE);

    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyTogglePunctuation, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_PERIOD, 0, &eaten)) && eaten == FALSE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyTogglePunctuation, &eaten)) && eaten == TRUE);

    // Populate clipboard with a 2-character phrase ("中国") and test Ctrl+= (kGuidPreservedKeyAddUserWord)
    const ULONG phrase_copy_error =
        CopyTextToClipboard(
            nullptr,
            L"中国");
    ResetLastPlayedSoundForTest();
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyAddUserWord, &eaten)) && eaten == TRUE);

    // Edge cases for kGuidPreservedKeyAddUserWord: 1-char text skipped, empty clipboard (no CF_UNICODETEXT), and locked clipboard
    if (phrase_copy_error ==
        ERROR_SUCCESS) {
        QIQI_TEST_CHECK(CopyTextToClipboard(nullptr, L"中") == ERROR_SUCCESS);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyAddUserWord, &eaten)) && eaten == TRUE);
        {
            const ScopedTestClipboard
                empty_clipboard(nullptr);
            QIQI_TEST_CHECK(
                empty_clipboard);
            QIQI_TEST_CHECK(
                ::EmptyClipboard());
        }
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyAddUserWord, &eaten)) && eaten == TRUE);
        for (const bool deny_open : {false, true}) {
            const TsfTestCaseTrace clipboard_trace(deny_open ? "clipboard.lock-open-denied" : "clipboard.lock-open-success");
            const ScopedWindow lock_owner(::CreateWindowExW(
                0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
            QIQI_TEST_CHECK(lock_owner);
            std::optional<ScopedTestClipboard> blocking_clipboard;
            if (deny_open) {
                blocking_clipboard.emplace(nullptr);
                if (!blocking_clipboard->IsOpen()) ReportClipboardSetupFailure(blocking_clipboard->Error());
                QIQI_TEST_CHECK(blocking_clipboard->IsOpen());
            }
            std::atomic<bool> ready{false};
            std::atomic<bool> release{false};
            DWORD open_error = ERROR_SUCCESS;
            std::jthread locker([&]() {
                const auto hold = [&](const auto& clipboard) {
                    open_error = clipboard.Error();
                    if (!deny_open && !clipboard) ReportClipboardSetupFailure(open_error);
                    ready.store(true);
                    ready.notify_all();
                    if (clipboard) release.wait(false);
                };
                if (deny_open) {
                    const ScopedClipboard clipboard(lock_owner.Get());
                    hold(clipboard);
                } else {
                    const ScopedTestClipboard clipboard(lock_owner.Get());
                    hold(clipboard);
                }
            });
            const auto release_locker = gsl::finally([&]() noexcept {
                release.store(true);
                release.notify_all();
            });
            ready.wait(false);
            if (deny_open) {
                QIQI_TEST_CHECK(open_error == ERROR_ACCESS_DENIED);
            } else {
                if (open_error != ERROR_SUCCESS) {
                    std::cerr << "Opening the clipboard in the test locker failed (error=" << open_error << ").\n";
                }
                QIQI_TEST_CHECK(open_error == ERROR_SUCCESS);
                QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyAddUserWord, &eaten)) && eaten == TRUE);
            }
        }
    } else {
        ReportClipboardSetupFailure(
            phrase_copy_error);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyAddUserWord, &eaten)) && eaten == TRUE);
    }

    // Start composing again, then test mouse page-turn chevron click and candidate selection on CandidateUI
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);
    if (mock_tm->last_ui_element_) {
        auto* cand_ui = dynamic_cast<CandidateUI*>(mock_tm->last_ui_element_.Get());
        if (cand_ui && cand_ui->WindowHandle()) {
            UINT cur_page = 99;
            QIQI_TEST_CHECK(SUCCEEDED(cand_ui->GetCurrentPage(&cur_page)) && cur_page == 0);
            const RECT next_rc = cand_ui->NextPageButtonRect();
            if (next_rc.right > next_rc.left) {
                ::SendMessageW(
                    cand_ui->WindowHandle(),
                    WM_LBUTTONDOWN,
                    MK_LBUTTON,
                    MAKELPARAM((next_rc.left + next_rc.right) / 2, (next_rc.top + next_rc.bottom) / 2));
                QIQI_TEST_CHECK(SUCCEEDED(cand_ui->GetCurrentPage(&cur_page)) && cur_page == 1);
                const RECT page1_prev_rc = cand_ui->PrevPageButtonRect();
                ::SendMessageW(
                    cand_ui->WindowHandle(),
                    WM_LBUTTONDOWN,
                    MK_LBUTTON,
                    MAKELPARAM((page1_prev_rc.left + page1_prev_rc.right) / 2,
                               (page1_prev_rc.top + page1_prev_rc.bottom) / 2));
                QIQI_TEST_CHECK(SUCCEEDED(cand_ui->GetCurrentPage(&cur_page)) && cur_page == 0);
            }
            ::SendMessageW(cand_ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 42));
            QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"工");
        }
    }

    for (const auto* code : {L"zhello1", L"z"}) {
        QIQI_TEST_CHECK(::SetKeyboardState(clean_kb_state.data()));
        auto click_context = MakeComObject<MockTfContext>();
        click_context->view_->hwnd_ = popup_owner.Get();
        for (const wchar_t ch : std::wstring(code)) {
            const auto vk = gsl::narrow_cast<uint32_t>(ch >= L'a' && ch <= L'z' ? ch - L'a' + L'A' : ch);
            QIQI_TEST_CHECK(key_sink->OnKeyDown(click_context.Get(), vk, 0, &eaten) == S_OK && eaten);
        }
        QIQI_TEST_CHECK(click_context->range_->text_ == code);
        const auto composition = click_context->last_composition_;
        QIQI_TEST_CHECK(composition && !composition->ended_);
        const auto element = mock_tm->last_ui_element_;
        auto* const cand_ui = dynamic_cast<CandidateUI*>(element.Get());
        QIQI_TEST_CHECK(cand_ui && cand_ui->WindowHandle());
        ::SendMessageW(cand_ui->WindowHandle(), WM_DPICHANGED, MAKEWPARAM(96, 96), 0);
        const std::wstring expected = std::wstring(code) == L"z" ? L"z" : L"hello1";
        ::SendMessageW(cand_ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 42));
        QIQI_TEST_CHECK(click_context->range_->text_ == expected && composition->ended_);
        BOOL shown = TRUE;
        QIQI_TEST_CHECK(cand_ui->IsShown(&shown) == S_OK && !shown);
        const auto requests_after_commit = click_context->request_edit_session_calls_;
        ::SendMessageW(cand_ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 42));
        QIQI_TEST_CHECK(click_context->range_->text_ == expected);
        QIQI_TEST_CHECK(click_context->request_edit_session_calls_ == requests_after_commit);
    }

    if (mock_tm->langbar_item_) {
        ComPtr<ITfLangBarItemButton> lb_btn;
        if (SUCCEEDED(mock_tm->langbar_item_.As(&lb_btn)) && lb_btn) {
            const POINT pt{0, 0};
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnClick(TF_LBI_CLK_LEFT, pt, nullptr)));
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleChinese))));
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleFullWidth))));
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleFullWidth))));
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::TogglePunctuation))));
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::TogglePunctuation))));
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleStatusBar))));
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleStatusBar))));
            ComPtr<ITfFnConfigure> cfg_check;
            QIQI_TEST_CHECK(SUCCEEDED(service->QueryInterface(IID_PPV_ARGS(&cfg_check))) && cfg_check);
            ScopedBstr disp_name1;
            ScopedBstr disp_name2;
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleUiLanguage))));
            QIQI_TEST_CHECK(SUCCEEDED(cfg_check->GetDisplayName(disp_name1.Put())) && disp_name1.IsValid());
            QIQI_TEST_CHECK(SUCCEEDED(lb_btn->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleUiLanguage))));
            QIQI_TEST_CHECK(SUCCEEDED(cfg_check->GetDisplayName(disp_name2.Put())) && disp_name2.IsValid());
            QIQI_TEST_CHECK(std::wstring(disp_name1.Get()) != std::wstring(disp_name2.Get()));
        }
    }

    // Start composing again, then test PreservedKey while composing
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyToggleMode, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnPreservedKey(mock_ctx.Get(), kGuidPreservedKeyToggleMode, &eaten)) && eaten == TRUE);

    // Non-shift TestKeyUp and KeyUp
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyUp(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyUp(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);

    // Test ITfTextLayoutSink::OnLayoutChange while composing when initial GetTextExt returned TS_E_NOLAYOUT
    mock_ctx->view_->fail_get_text_ext_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);
    QIQI_TEST_CHECK(mock_ctx->layout_sink_ != nullptr);
    mock_ctx->view_->fail_get_text_ext_ = false;
    QIQI_TEST_CHECK(SUCCEEDED(mock_ctx->layout_sink_->OnLayoutChange(mock_ctx.Get(), TF_LC_CREATE, mock_ctx->view_.Get())));
    QIQI_TEST_CHECK(SUCCEEDED(mock_ctx->layout_sink_->OnLayoutChange(mock_ctx.Get(), TF_LC_CHANGE, mock_ctx->view_.Get())));

    // Host composition termination & focus loss
    QIQI_TEST_CHECK(SUCCEEDED(comp_sink->OnCompositionTerminated(1, nullptr)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnSetFocus(FALSE)));

    // Test GUID_COMPARTMENT_KEYBOARD_DISABLED and GUID_COMPARTMENT_EMPTYCONTEXT awareness (password / read-only fields)
    {
        ComPtr<ITfCompartment> disabled_comp;
        QIQI_TEST_CHECK(SUCCEEDED(mock_ctx->GetCompartment(GUID_COMPARTMENT_KEYBOARD_DISABLED, &disabled_comp)));
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(disabled_comp.Get(), 1, 1)));
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(disabled_comp.Get(), 1, 0)));

        ComPtr<ITfCompartment> empty_comp;
        QIQI_TEST_CHECK(SUCCEEDED(mock_ctx->GetCompartment(GUID_COMPARTMENT_EMPTYCONTEXT, &empty_comp)));
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(empty_comp.Get(), 1, 1)));
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(empty_comp.Get(), 1, 0)));
    }

    // Test defensive failure branches in StartOrUpdateCompositionInSession, UpdateCandidateWindowPositionInSession, and BeginOrUpdateCandidateUI
    mock_ctx->fail_qi_insert_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));
    mock_ctx->fail_qi_insert_ = false;

    mock_ctx->fail_insert_at_sel_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));
    mock_ctx->fail_insert_at_sel_ = false;

    mock_ctx->fail_qi_comp_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));
    mock_ctx->fail_qi_comp_ = false;

    mock_ctx->fail_start_comp_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));
    mock_ctx->fail_start_comp_ = false;

    mock_ctx->fail_comp_get_range_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));
    mock_ctx->fail_comp_get_range_ = false;

    mock_ctx->fail_get_view_ = true;
    mock_tm->fail_query_ui_mgr_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));
    mock_ctx->fail_get_view_ = false;
    mock_tm->fail_query_ui_mgr_ = false;

    mock_tm->fail_begin_ui_ = true;
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));
    mock_tm->fail_begin_ui_ = false;

    QIQI_TEST_CHECK(SUCCEEDED(service->Deactivate()));

    // Test UILess game mode activation (TF_TMAE_UIELEMENTENABLEDONLY with show_own_ui_ = FALSE)
    mock_tm->show_own_ui_ = FALSE;
    QIQI_TEST_CHECK(SUCCEEDED(service->ActivateEx(mock_tm.Get(), 1, TF_TMAE_UIELEMENTENABLEDONLY)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(key_sink->OnKeyDown(mock_ctx.Get(), VK_SPACE, 0, &eaten)));
    QIQI_TEST_CHECK(SUCCEEDED(service->Deactivate()));

    comp_sink.Reset();
    key_sink.Reset();
    tm_sink.Reset();
    tip_ex.Reset();
    tip_base.Reset();
    QIQI_TEST_CHECK(service.Detach()->Release() == 0);

    // Also test QiQiTextService with custom Haifeng + user_dict config and hot-reload on OnSetFocus
    std::error_code ec;
    std::filesystem::remove_all(temp_appdata, ec);

    QiQiConfig haifeng_cfg{};
    haifeng_cfg.primary_dict = PrimaryDict::Haifeng;
    haifeng_cfg.enable_jidian_extra = true;
    haifeng_cfg.up_down_page_turn = true;
    haifeng_cfg.user_dict_path = L"wubi86_jidian_extra.txt";
    const HRESULT initial_haifeng_save =
        SaveConfigResult(haifeng_cfg);
    std::ignore =
        log::CheckHResult(
            initial_haifeng_save,
            "TestQiQiTextServiceLifecycleAndKeyFlow::"
            "SaveInitialHaifengConfig");
    QIQI_TEST_CHECK(
        SUCCEEDED(
            initial_haifeng_save));

    auto service_haifeng = MakeComObject<QiQiTextService>(g_dll_instance);
    ComPtr<ITfThreadMgrEventSink> hf_tm_sink;
    QIQI_TEST_CHECK(SUCCEEDED(service_haifeng->QueryInterface(IID_PPV_ARGS(&hf_tm_sink))));
    QIQI_TEST_CHECK(SUCCEEDED(service_haifeng->Activate(mock_tm.Get(), 1)));
    if (mock_tm->langbar_item_) {
        ComPtr<ITfLangBarItemButton> hf_lb;
        if (SUCCEEDED(mock_tm->langbar_item_.As(&hf_lb)) && hf_lb) {
            ComPtr<ITfFnConfigure> cfg_check;
            QIQI_TEST_CHECK(SUCCEEDED(service_haifeng->QueryInterface(IID_PPV_ARGS(&cfg_check))) && cfg_check);
            ScopedBstr display_name_before;
            QIQI_TEST_CHECK(SUCCEEDED(cfg_check->GetDisplayName(display_name_before.Put())) &&
                            display_name_before.IsValid());
            const uint64_t before_quick_save = QueryRegistryConfigSequence();
            const LONG before_quick_notify = ReadCompartmentInt4(mock_tm->global_config_compartment_.Get());
            {
                const wchar_t* previous_subkey = GetActiveConfigRegistrySubKey();
                SetConfigRegistrySubKeyOverrideForTest(L"");
                const auto restore_registry = gsl::finally([previous_subkey]() noexcept {
                    SetConfigRegistrySubKeyOverrideForTest(previous_subkey);
                });
                const auto* foreground_before = ::GetForegroundWindow();
                const long object_count_before = g_com_object_count.load();
                QIQI_TEST_CHECK(SUCCEEDED(
                    hf_lb->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleUiLanguage))));
                const HWND toast = FindThreadWindowByClass(kSettingsToastWndClass);
                QIQI_TEST_CHECK(toast && ::IsWindowVisible(toast));
                std::array<wchar_t, 256> toast_text{};
                QIQI_TEST_CHECK(::GetWindowTextW(
                    toast, toast_text.data(), gsl::narrow_cast<int>(toast_text.size())) > 0);
                QIQI_TEST_CHECK(std::wstring_view(toast_text.data()) ==
                                GetUiStrings(haifeng_cfg.ui_language).quick_settings_save_failed);
                QIQI_TEST_CHECK((::GetWindowLongPtrW(toast, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0);
                QIQI_TEST_CHECK(::GetForegroundWindow() == foreground_before);
                QIQI_TEST_CHECK(g_com_object_count.load() == object_count_before + 1);
                ::SendMessageW(toast, WM_TIMER, 1, 0);
                QIQI_TEST_CHECK(!::IsWindow(toast));
                QIQI_TEST_CHECK(g_com_object_count.load() == object_count_before);
            }
            QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before_quick_save);
            QIQI_TEST_CHECK(ReadCompartmentInt4(mock_tm->global_config_compartment_.Get()) ==
                            before_quick_notify);
            QiQiConfig quick_saved;
            QIQI_TEST_CHECK(LoadConfigFromRegistry(quick_saved));
            QIQI_TEST_CHECK(quick_saved.ui_language == haifeng_cfg.ui_language);
            ScopedBstr display_name_after;
            QIQI_TEST_CHECK(SUCCEEDED(cfg_check->GetDisplayName(display_name_after.Put())) &&
                            display_name_after.IsValid());
            QIQI_TEST_CHECK(std::wstring(display_name_before.Get()) == std::wstring(display_name_after.Get()));

            QIQI_TEST_CHECK(SUCCEEDED(hf_lb->OnMenuSelect(static_cast<UINT>(LangBarMenuId::DictJidian))));
            QIQI_TEST_CHECK(SUCCEEDED(hf_lb->OnMenuSelect(static_cast<UINT>(LangBarMenuId::DictHaifeng))));
            QIQI_TEST_CHECK(SUCCEEDED(hf_lb->OnMenuSelect(static_cast<UINT>(LangBarMenuId::ToggleExtraDict))));
            const uint64_t before_settings_save = QueryRegistryConfigSequence();
            const LONG before_settings_notify = ReadCompartmentInt4(mock_tm->global_config_compartment_.Get());
            settings_launch_count = 0;
            SetSettingsLauncherForTest(LaunchSettingsForTest);
            const auto restore_launcher = gsl::finally(
                []() noexcept {
                    SetSettingsLauncherForTest(nullptr);
                });
            QIQI_TEST_CHECK(SUCCEEDED(
                cfg_check->Show(
                    nullptr,
                    kChineseSimplifiedLangId,
                    kGuidProfileWubi86)));
            QIQI_TEST_CHECK(settings_launch_count == 1);
            QIQI_TEST_CHECK(SUCCEEDED(hf_lb->OnMenuSelect(static_cast<UINT>(LangBarMenuId::OpenSettings))));
            QIQI_TEST_CHECK(settings_launch_count == 2);
            QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before_settings_save);
            QIQI_TEST_CHECK(ReadCompartmentInt4(mock_tm->global_config_compartment_.Get()) ==
                            before_settings_notify);
            QIQI_TEST_CHECK(!FindThreadWindowByClass(kSettingsWndClass));

            {
                SetSettingsLauncherForTest(
                    FailSettingsLaunchForTest);
                const long object_count_before =
                    g_com_object_count.load();
                QIQI_TEST_CHECK(
                    cfg_check->Show(
                        nullptr,
                        kChineseSimplifiedLangId,
                        kGuidProfileWubi86) ==
                    E_ACCESSDENIED);
                QIQI_TEST_CHECK(
                    settings_launch_count == 3);
                const HWND toast =
                    FindThreadWindowByClass(
                        kSettingsToastWndClass);
                QIQI_TEST_CHECK(
                    toast && ::IsWindowVisible(toast));
                std::array<wchar_t, 256> toast_text{};
                QIQI_TEST_CHECK(::GetWindowTextW(
                    toast,
                    toast_text.data(),
                    gsl::narrow_cast<int>(
                        toast_text.size())) > 0);
                QIQI_TEST_CHECK(
                    std::wstring_view(toast_text.data()) ==
                    GetUiStrings(
                        haifeng_cfg.ui_language)
                        .quick_settings_open_failed);
                QIQI_TEST_CHECK(
                    g_com_object_count.load() ==
                    object_count_before + 1);
                ::SendMessageW(
                    toast, WM_TIMER, 1, 0);
                QIQI_TEST_CHECK(!::IsWindow(toast));
                QIQI_TEST_CHECK(
                    g_com_object_count.load() ==
                    object_count_before);
            }

            ::SetTimer(nullptr, 5, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
                ::KillTimer(nullptr, id);
                const HWND dlg = ::FindWindowW(kInfoWndClass, nullptr);
                if (dlg) {
                    ::SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
                }
            });
            QIQI_TEST_CHECK(SUCCEEDED(hf_lb->OnMenuSelect(static_cast<UINT>(LangBarMenuId::OpenHelp))));

            ::SetTimer(nullptr, 5, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
                ::KillTimer(nullptr, id);
                const HWND dlg = ::FindWindowW(kInfoWndClass, nullptr);
                if (dlg) {
                    ::SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
                }
            });
            QIQI_TEST_CHECK(SUCCEEDED(hf_lb->OnMenuSelect(static_cast<UINT>(LangBarMenuId::OpenAbout))));
        }
    }

    // Modify config in HKCU registry and trigger zero-latency hot-reload via ITfCompartmentEventSink::OnChange
    haifeng_cfg.page_size = 6;
    haifeng_cfg.show_status_bar = true;
    haifeng_cfg.enable_key_sound = true;
    haifeng_cfg.beep_on_dup_4code = true;
    haifeng_cfg.clear_on_empty_4code = true;
    const HRESULT updated_haifeng_save =
        SaveConfigResult(haifeng_cfg);
    std::ignore =
        log::CheckHResult(
            updated_haifeng_save,
            "TestQiQiTextServiceLifecycleAndKeyFlow::"
            "SaveUpdatedHaifengConfig");
    QIQI_TEST_CHECK(
        SUCCEEDED(
            updated_haifeng_save));
    ComPtr<ITfCompartmentEventSink> comp_event_sink;
    QIQI_TEST_CHECK(SUCCEEDED(service_haifeng->QueryInterface(IID_PPV_ARGS(&comp_event_sink))) && comp_event_sink);
    QIQI_TEST_CHECK(SUCCEEDED(comp_event_sink->OnChange(GUID_NULL)));
    QIQI_TEST_CHECK(SUCCEEDED(comp_event_sink->OnChange(kGuidCompartmentConfigVersion)));
    comp_event_sink.Reset();

    // Also test ScopedTfSinkConnection and ReadCompartmentInt4 / WriteCompartmentInt4 helpers directly
    {
        QIQI_TEST_CHECK(ReadCompartmentInt4(nullptr, 77) == 77);
        QIQI_TEST_CHECK(WriteCompartmentInt4(nullptr, 1, 10) == E_INVALIDARG);
        QIQI_TEST_CHECK(mock_tm->global_config_compartment_ != nullptr);
        LONG ver_before =
            ReadCompartmentInt4(
                mock_tm
                    ->global_config_compartment_
                    .Get(),
                0);
        if (ver_before == 0) {
            QIQI_TEST_CHECK(
                SUCCEEDED(
                    WriteCompartmentInt4(
                        mock_tm
                            ->global_config_compartment_
                            .Get(),
                        1,
                        1)));
            ver_before = 1;
        }
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(mock_tm->global_config_compartment_.Get(), 1, ver_before + 1)));
        QIQI_TEST_CHECK(ReadCompartmentInt4(mock_tm->global_config_compartment_.Get(), 0) == ver_before + 1);

        ScopedTfSinkConnection sink_conn;
        QIQI_TEST_CHECK(!sink_conn.IsConnected());
        QIQI_TEST_CHECK(!sink_conn.Advise(nullptr, IID_ITfCompartmentEventSink, nullptr));

        // Test cross-process StatusBarUI position sync via kGuidCompartmentStatusBarPos
        QIQI_TEST_CHECK(mock_tm->global_pos_compartment_ != nullptr);
        const LONG packed_pos = PackScreenPointToLong(POINT{280, 360});
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(mock_tm->global_pos_compartment_.Get(), 1, packed_pos)));
        if (const HWND sb_hwnd = FindThreadWindowByClass(kStatusBarWndClass)) {
            ::SendMessageW(sb_hwnd, WM_MOVE, 0, MAKELPARAM(240, 320));
            ::SendMessageW(sb_hwnd, WM_EXITSIZEMOVE, 0, 0);
            const POINT saved_pt = UnpackLongToScreenPoint(
                ReadCompartmentInt4(mock_tm->global_pos_compartment_.Get(), 0));
            QIQI_TEST_CHECK(saved_pt.x == 240 && saved_pt.y == 320);
        }

        // Test bidirectional system compartment sync (GUID_COMPARTMENT_KEYBOARD_OPENCLOSE & INPUTMODE_CONVERSION):
        // 1) Start composing 'W', then externally set OPENCLOSE = 0 -> cancels active composition and switches to English
        QIQI_TEST_CHECK(mock_tm->openclose_compartment_ != nullptr);
        QIQI_TEST_CHECK(mock_tm->convmode_compartment_ != nullptr);
        ComPtr<ITfKeyEventSink> check_key_sink;
        QIQI_TEST_CHECK(SUCCEEDED(service_haifeng->QueryInterface(IID_PPV_ARGS(&check_key_sink))) && check_key_sink);
        QIQI_TEST_CHECK(SUCCEEDED(check_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(mock_tm->openclose_compartment_.Get(), 1, 0)));
        QIQI_TEST_CHECK(SUCCEEDED(check_key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        // Restore Chinese mode via OPENCLOSE = 1
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(mock_tm->openclose_compartment_.Get(), 1, 1)));
        QIQI_TEST_CHECK(SUCCEEDED(check_key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == TRUE);

        // 2) Start composing 'W', then externally set INPUTMODE_CONVERSION = 0 (English, HalfWidth)
        QIQI_TEST_CHECK(SUCCEEDED(check_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(mock_tm->convmode_compartment_.Get(), 1, 0)));
        QIQI_TEST_CHECK(SUCCEEDED(check_key_sink->OnTestKeyDown(mock_ctx.Get(), 'A', 0, &eaten)) && eaten == FALSE);
        // Restore Chinese + FullWidth. A host may omit SYMBOL while changing only other mode bits;
        // QiQi must preserve Chinese punctuation and restore the compartment bit.
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(
            mock_tm->convmode_compartment_.Get(),
            1,
            TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_FULLSHAPE)));
        QIQI_TEST_CHECK(
            mock_tm->convmode_compartment_->last_val_ ==
            (TF_CONVERSIONMODE_NATIVE |
             TF_CONVERSIONMODE_FULLSHAPE |
             TF_CONVERSIONMODE_SYMBOL));
        QIQI_TEST_CHECK(SUCCEEDED(check_key_sink->OnKeyDown(mock_ctx.Get(), '1', 0, &eaten)) && eaten == TRUE);
        QIQI_TEST_CHECK(mock_ctx->range_->text_ == L"１");
        QIQI_TEST_CHECK(
            SUCCEEDED(
                check_key_sink->OnKeyDown(
                    mock_ctx.Get(),
                    VK_OEM_PERIOD,
                    0,
                    &eaten)) &&
            eaten == TRUE);
        QIQI_TEST_CHECK(
            mock_ctx->range_->text_ == L"。");
        // Return to Chinese + HalfWidth without disturbing punctuation.
        QIQI_TEST_CHECK(SUCCEEDED(WriteCompartmentInt4(
            mock_tm->convmode_compartment_.Get(),
            1,
            TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_SYMBOL)));
        QIQI_TEST_CHECK(
            SUCCEEDED(
                check_key_sink->OnPreservedKey(
                    mock_ctx.Get(),
                    kGuidPreservedKeyTogglePunctuation,
                    &eaten)) &&
            eaten == TRUE);
        QIQI_TEST_CHECK(
            mock_tm->convmode_compartment_->last_val_ ==
            TF_CONVERSIONMODE_NATIVE);
        QIQI_TEST_CHECK(
            SUCCEEDED(
                WriteCompartmentInt4(
                    mock_tm->
                        convmode_compartment_.Get(),
                    1,
                    TF_CONVERSIONMODE_NATIVE |
                        TF_CONVERSIONMODE_SYMBOL)));
        QIQI_TEST_CHECK(
            mock_tm->convmode_compartment_->last_val_ ==
            TF_CONVERSIONMODE_NATIVE);
        QIQI_TEST_CHECK(
            SUCCEEDED(
                check_key_sink->OnTestKeyDown(
                    mock_ctx.Get(),
                    VK_OEM_PERIOD,
                    0,
                    &eaten)) &&
            eaten == FALSE);
        QIQI_TEST_CHECK(
            SUCCEEDED(
                check_key_sink->OnPreservedKey(
                    mock_ctx.Get(),
                    kGuidPreservedKeyTogglePunctuation,
                    &eaten)) &&
            eaten == TRUE);
    }

    QIQI_TEST_CHECK(SUCCEEDED(hf_tm_sink->OnSetFocus(empty_document.Get(), nullptr)));
    ComPtr<ITfKeyEventSink> hf_key_sink;
    if (SUCCEEDED(service_haifeng->QueryInterface(IID_PPV_ARGS(&hf_key_sink))) && hf_key_sink) {
        ResetLastPlayedSoundForTest();
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
        QIQI_TEST_CHECK(GetLastPlayedSoundForTest() == SoundEffectKind::KeyClick);
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));

        // Type 4 duplicate-match keys ("aaaa" -> "工", "恭恭敬敬"): verifies beep_on_dup_4code plays DupCodeBeep
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
        ResetLastPlayedSoundForTest();
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'A', 0, &eaten)));
        QIQI_TEST_CHECK(GetLastPlayedSoundForTest() == SoundEffectKind::DupCodeBeep);
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_ESCAPE, 0, &eaten)));

        // Type 4 unmatched keys ("xvwq"): verifies clear_on_empty_4code cancels TSF composition & plays EmptyCodeBeep
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'X', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'V', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)));
        ResetLastPlayedSoundForTest();
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'Q', 0, &eaten)));
        QIQI_TEST_CHECK(GetLastPlayedSoundForTest() == SoundEffectKind::EmptyCodeBeep);
        QIQI_TEST_CHECK(mock_ctx->range_->text_.empty());

        // Exercise FormatVirtualKey branches and VK_CAPITAL trace logging when log_keystrokes is enabled
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_MINUS, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_PLUS, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_DOWN, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_BACK, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_1, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_7, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_RETURN, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_COMMA, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_OEM_PERIOD, 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), 'W', 0, &eaten)));
        QIQI_TEST_CHECK(SUCCEEDED(hf_key_sink->OnKeyDown(mock_ctx.Get(), VK_CAPITAL, 0, &eaten)) && eaten == FALSE);
        hf_key_sink.Reset();
    }
    QIQI_TEST_CHECK(SUCCEEDED(service_haifeng->Deactivate()));
    hf_tm_sink.Reset();
    QIQI_TEST_CHECK(service_haifeng.Detach()->Release() == 0);
    // Also test QiQiTextService construction when:
    // 1) g_dll_instance points to kernel32.dll (where dictionaries do not exist next to DLL)
    // 2) g_dll_instance is invalid (GetModuleFileNameW failure branch)
    HINSTANCE saved_instance = g_dll_instance;
    g_dll_instance = ::GetModuleHandleW(L"kernel32.dll");
    auto service_no_dict = MakeComObject<QiQiTextService>(g_dll_instance);
    QIQI_TEST_CHECK(service_no_dict.Detach()->Release() == 0);

    g_dll_instance = reinterpret_cast<HINSTANCE>(0x12345678);
    auto service_bad_inst = MakeComObject<QiQiTextService>(g_dll_instance);
    QIQI_TEST_CHECK(service_bad_inst.Detach()->Release() == 0);
    g_dll_instance = saved_instance;
}

} // namespace qiqi::test::service_cases
