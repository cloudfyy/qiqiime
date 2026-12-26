// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/configfixture.h"
#include "common/support/guids.h"
#include "common/ui/toast.h"
#include "tools/settings/internal.h"

#include <imm.h>
#include <objbase.h>
#include <atomic>
#include <span>
#include <string_view>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev_instance, LPWSTR cmd_line, int show_cmd);

namespace qiqi::test {
void RunSettingsCleanupTests();
void RunSettingsToggleLabelTests();
void RunSettingsTransferTests();
void RunSettingsDisplayTests();
void RunSettingsDialogEdgeTests();
void RunSettingsIsolationTests();
void RunSettingsMessageTests();
int RunNativeToastSmokeTest(bool preview = false);
}

namespace {

thread_local bool startup_window_seen = false;
thread_local bool accept_default_settings = false;
std::atomic<size_t> config_notifications{0};

HRESULT RecordConfigNotification(REFGUID compartment) noexcept {
    QIQI_TEST_CHECK_CLEANUP(::IsEqualGUID(compartment, qiqi::kGuidCompartmentConfigVersion));
    config_notifications.fetch_add(1, std::memory_order_relaxed);
    return S_OK;
}

void TestStandaloneBrokerStartupFallback() {
    using namespace qiqi;
    QiQiConfig previous;
    QIQI_TEST_CHECK(
        LoadConfigFromRegistry(
            previous));
    const auto cleanup =
        gsl::finally(
            [&]() noexcept {
                config::SetBrokerReadFailureForTest(
                    std::nullopt);
                QIQI_TEST_CHECK_CLEANUP(
                    SaveConfigToRegistry(
                        previous));
                config::InvalidateCachedSnapshotForTest();
            });

    QiQiConfig persisted;
    persisted.page_size = 8;
    persisted.primary_dict =
        PrimaryDict::Haifeng;
    persisted.enable_emoji = false;
    persisted.ui_language =
        UiLanguage::EnUs;
    QIQI_TEST_CHECK(
        SaveConfigToRegistry(
            persisted));
    config::InvalidateCachedSnapshotForTest();
    config::SetBrokerReadFailureForTest(
        REGDB_E_CLASSNOTREG);

    config::Snapshot loaded;
    const HRESULT fallback_result =
        config::
            ReadSnapshotForStartup(
                loaded);
    if (FAILED(fallback_result)) {
        std::cerr
            << "Startup registry fallback failed: 0x"
            << std::hex
            << gsl::narrow_cast<
                unsigned long>(
                fallback_result)
            << std::dec
            << '\n';
    }
    QIQI_TEST_CHECK(
        fallback_result == S_OK);
    QIQI_TEST_CHECK(
        loaded.value.page_size ==
        persisted.page_size);
    QIQI_TEST_CHECK(
        loaded.value.primary_dict ==
        persisted.primary_dict);
    QIQI_TEST_CHECK(
        loaded.value.enable_emoji ==
        persisted.enable_emoji);
    QIQI_TEST_CHECK(
        loaded.value.ui_language ==
        persisted.ui_language);
    QIQI_TEST_CHECK(
        loaded.loaded_from_registry);
    QIQI_TEST_CHECK(
        config::
                BrokerReadFailureCountForTest() ==
            0);
    config::Snapshot cached;
    QIQI_TEST_CHECK(
        config::CopyCachedSnapshot(
            cached) ==
        S_OK);
    QIQI_TEST_CHECK(
        cached.revision != 0);
    QIQI_TEST_CHECK(
        cached.value.page_size ==
        persisted.page_size);
}

void TestStandaloneSettingsStartup() {
    using namespace qiqi;
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsStartupTest_" + std::to_wstring(::GetCurrentProcessId());
    const wchar_t* previous_subkey = GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous_subkey);
        const LSTATUS result = ::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str());
        QIQI_TEST_CHECK(result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND);
    });
    QIQI_TEST_CHECK(SaveConfigToRegistry(QiQiConfig{}));
    const auto sequence = QueryRegistryConfigSequence();
    for (int attempt = 0; attempt < 2; ++attempt) {
        startup_window_seen = false;
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            const HWND window = test::FindThreadWindowByClass(kSettingsWndClass);
            if (!window) return;
            ::KillTimer(nullptr, id);
            startup_window_seen = true;
            QIQI_TEST_CHECK(::IsWindowVisible(window));
            ::ShowWindow(window, SW_MINIMIZE);
            QIQI_TEST_CHECK(::IsIconic(window));
            std::array<wchar_t, 1> command{};
            QIQI_TEST_CHECK(::wWinMain(::GetModuleHandleW(nullptr), nullptr, command.data(), SW_SHOWNORMAL) == 0);
            QIQI_TEST_CHECK(test::FindThreadWindowByClass(kSettingsWndClass) == window);
            QIQI_TEST_CHECK(!::IsIconic(window));
            ::SendMessageW(window, WM_CLOSE, 0, 0);
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto stop_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
        std::array<wchar_t, 1> command{};
        QIQI_TEST_CHECK(::wWinMain(::GetModuleHandleW(nullptr), nullptr, command.data(), SW_SHOWNORMAL) == 0);
        QIQI_TEST_CHECK(startup_window_seen);
        QIQI_TEST_CHECK(!test::FindThreadWindowByClass(kSettingsWndClass));
    }
    QIQI_TEST_CHECK(QueryRegistryConfigSequence() == sequence);
}

void TestStandaloneRestoreDefaults() {
    using namespace qiqi;
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsResetStartupTest_" + std::to_wstring(::GetCurrentProcessId());
    const wchar_t* previous_subkey = GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous_subkey);
        QIQI_TEST_CHECK(::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str()) == ERROR_SUCCESS);
    });

    const QiQiConfig defaults;
    for (const bool accept : {false, true}) {
        QiQiConfig initial;
        initial.primary_dict = PrimaryDict::Haifeng;
        initial.page_size = 9;
        initial.enable_key_sound = true;
        initial.enable_code_completion = false;
        initial.single_character_mode = true;
        initial.full_code_practice = true;
        initial.character_set_filter =
            CharacterSetFilter::Gbk;
        initial.phrase_char_selection = true;
        initial.enable_z_pinyin_lookup = true;
        initial.caps_lock_toggle_mode = true;
        initial.output_conversion = OutputConversion::SimplifiedToTraditional;
        initial.space_enter_mode = WubiSpaceEnterMode::EnterSelectSpaceClear;
        initial.ui_language = UiLanguage::EnUs;
        initial.user_dict_path = L"preserved_startup_words.txt";
        QIQI_TEST_CHECK(SaveConfig(initial));
        const auto sequence = QueryRegistryConfigSequence();
        const auto notification_before = config_notifications.load(std::memory_order_relaxed);
        startup_window_seen = false;
        accept_default_settings = accept;
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            const HWND window = test::FindThreadWindowByClass(kSettingsWndClass);
            if (!window) return;
            ::KillTimer(nullptr, id);
            startup_window_seen = true;
            const auto before = QueryRegistryConfigSequence();
            ::SendDlgItemMessageW(window, settings_detail::kIdBtnRestoreDefaults, BM_CLICK, 0, 0);
            QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before);
            std::array<wchar_t, 256> title{};
            QIQI_TEST_CHECK(::GetWindowTextW(
                window, title.data(), gsl::narrow_cast<int>(title.size())) > 0);
            QIQI_TEST_CHECK(std::wstring_view(title.data()).ends_with(L" *"));
            ::SendMessageW(window, WM_COMMAND,
                           MAKEWPARAM(accept_default_settings ? IDOK : IDCANCEL, BN_CLICKED), 0);
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto stop_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
        std::array<wchar_t, 1> command{};
        QIQI_TEST_CHECK(::wWinMain(::GetModuleHandleW(nullptr), nullptr, command.data(), SW_SHOWNORMAL) == 0);
        QIQI_TEST_CHECK(startup_window_seen && !test::FindThreadWindowByClass(kSettingsWndClass));
        QIQI_TEST_CHECK(QueryRegistryConfigSequence() == sequence + (accept ? 1 : 0));
        const auto notification_after = config_notifications.load(std::memory_order_relaxed);
        const auto expected_notifications = notification_before + (accept ? 1u : 0u);
        if (notification_after != expected_notifications) {
            std::cerr << "[FAIL] Restore-defaults notification mismatch (accept=" << accept
                      << ", before=" << notification_before << ", after=" << notification_after << ")\n";
        }
        QIQI_TEST_CHECK(notification_after == expected_notifications);
        QiQiConfig stored;
        QIQI_TEST_CHECK(LoadConfigFromRegistry(stored));
        ForEachConfigField([&](const auto& field) {
            QIQI_TEST_CHECK(field.Value(stored) == field.Value(accept ? defaults : initial));
        });
        QIQI_TEST_CHECK(stored.user_dict_path == initial.user_dict_path);
    }
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 2) {
        const std::string_view argument(argv[1]);
        if (argument == "--native-toast-smoke" || argument == "--native-toast-preview") {
            return qiqi::test::RunNativeToastSmokeTest(argument == "--native-toast-preview");
        }
    }
    const auto previous_toast_sender = qiqi::SetNativeToastSenderForTest(
        [](std::wstring_view) noexcept {
            return qiqi::NativeToastResult{qiqi::NativeToastStatus::Unsupported};
        });
    const auto restore_toast_sender = gsl::finally([previous_toast_sender]() noexcept {
        qiqi::SetNativeToastSenderForTest(previous_toast_sender);
    });
    const qiqi::test::ConfigTestEnvironment environment;
    QIQI_TEST_CHECK(qiqi::HasConfigRegistrySubKeyOverride() &&
        std::wstring_view(qiqi::GetActiveConfigRegistrySubKey()) != qiqi::kDefaultConfigRegSubKey);
    QIQI_TEST_CHECK(::ImmDisableIME(static_cast<DWORD>(-1)));
    const auto previous_notification =
        qiqi::SetStandaloneCompartmentIncrementOverrideForTest(&RecordConfigNotification);
    const auto restore_notification = gsl::finally([previous_notification]() noexcept {
        qiqi::SetStandaloneCompartmentIncrementOverrideForTest(previous_notification);
    });
    QIQI_TEST_CHECK(SUCCEEDED(qiqi::SaveConfigToRegistryResult(qiqi::QiQiConfig{})));
    const HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QIQI_TEST_CHECK(SUCCEEDED(co_hr));
    const auto co_cleanup = gsl::finally([]() noexcept {
        ::CoUninitialize();
    });
    qiqi::g_dll_instance = ::GetModuleHandleW(nullptr);
    QIQI_TEST_CHECK(qiqi::g_dll_instance != nullptr);
    const auto check_input_isolation = gsl::finally([]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(::GetModuleHandleW(L"qiqiime.dll") == nullptr);
    });

    if (argc != 1) {
        const std::span args(argv, gsl::narrow_cast<size_t>(argc));
        if (args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--message-tests") {
            qiqi::test::RunSettingsMessageTests();
            return 0;
        }
        if (args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--toggle-label-tests") {
            qiqi::test::RunSettingsToggleLabelTests();
            return 0;
        }
        if (args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--display-tests") {
            qiqi::test::RunSettingsDisplayTests();
            return 0;
        }
        if (args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--edge-tests") {
            qiqi::test::RunSettingsDialogEdgeTests();
            return 0;
        }
        if (args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--isolation-tests") {
            qiqi::test::RunSettingsIsolationTests();
            return 0;
        }
        if (args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--transfer-tests") {
            qiqi::test::RunSettingsTransferTests();
            return 0;
        }
        if (args.size() == 2 &&
            std::string_view(
                gsl::at(args, 1)) ==
                "--save-tests") {
            qiqi::test::
                RunSettingsSaveTests();
            return 0;
        }
        std::cerr << "Usage: qiqi_settings_test [--toggle-label-tests|--display-tests|--edge-tests|--isolation-tests|--transfer-tests|--save-tests|--message-tests|--native-toast-smoke|--native-toast-preview]\n";
        return EXIT_FAILURE;
    }

    qiqi::test::RunSettingsIsolationTests();
    TestStandaloneBrokerStartupFallback();
    TestStandaloneSettingsStartup();
    TestStandaloneRestoreDefaults();
    qiqi::test::RunSettingsCleanupTests();
    qiqi::test::RunSettingsVersionTests();
    qiqi::test::RunSettingsSaveTests();
    qiqi::test::RunSettingsTransferTests();
    qiqi::test::RunSettingsMessageTests();
    qiqi::test::RunSettingsDialogTests();
    qiqi::test::RunSettingsDialogEdgeTests();
    std::cout << "[PASS] All QiQi Settings tool tests succeeded.\n";
    return 0;
}
