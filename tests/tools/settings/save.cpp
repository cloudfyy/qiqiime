// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/configfixture.h"
#include "common/config/configclient.h"
#include "common/support/i18n.h"
#include "common/ui/uiutil.h"
#include "tools/settings/internal.h"
#include "test.h"

#include <commctrl.h>
#include <array>
#include <format>
#include <string>

namespace qiqi::test {
namespace {

using namespace settings_detail;

DialogContext& GetContext(HWND hwnd) {
    auto* context = reinterpret_cast<DialogContext*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    QIQI_TEST_CHECK(context != nullptr);
    return *context;
}

void TestSaveRetryAndCancel() {
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsSaveTest_" + std::to_wstring(::GetCurrentProcessId());
    const wchar_t* previous_subkey = GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous_subkey);
        const LSTATUS result = ::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str());
        QIQI_TEST_CHECK(result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND);
    });

    for (const UiLanguage language : {UiLanguage::ZhCn, UiLanguage::EnUs}) {
        for (const bool cancel : {false, true}) {
            QiQiConfig cfg;
            cfg.user_dict_path = L"preserved_words.txt";
            cfg.enable_z_temp_english = false;
            cfg.ui_language = language == UiLanguage::ZhCn ? UiLanguage::EnUs : UiLanguage::ZhCn;
            SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
            QIQI_TEST_CHECK(SaveConfig(cfg));
            const uint64_t before = QueryRegistryConfigSequence();
            const ScopedWindow hwnd(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg, true));
            QIQI_TEST_CHECK(hwnd);
            ::SendDlgItemMessageW(hwnd.Get(), kIdRadioHaifeng, BM_CLICK, 0, 0);
            ::SendDlgItemMessageW(hwnd.Get(), kIdComboPageSize, CB_SETCURSEL, 8, 0);
            ::SendDlgItemMessageW(hwnd.Get(), kIdComboEnglishSwitch, CB_SETCURSEL, 1, 0);
            ::SendDlgItemMessageW(hwnd.Get(), kIdComboSpaceEnter, CB_SETCURSEL,
                                 static_cast<WPARAM>(WubiSpaceEnterMode::EnterSelectSpaceClear), 0);
            ::SendDlgItemMessageW(hwnd.Get(), kIdComboCandidateLayout, CB_SETCURSEL, 1, 0);
            ::SendDlgItemMessageW(hwnd.Get(), kIdComboUiLang, CB_SETCURSEL,
                                 language == UiLanguage::ZhCn ? 1 : 2, 0);
            ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(kIdComboUiLang, CBN_SELCHANGE), 0);
            ::CheckDlgButton(hwnd.Get(), kIdChkKeySound, BST_CHECKED);
            SetConfigRegistrySubKeyOverrideForTest(L"");
            const std::wstring expected_failure = FormatSettingsMessageText(
                language, SettingsMessageKind::SaveFailure, E_UNEXPECTED);
            WithDismissedMessage(expected_failure.c_str(), [&]() {
                ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
            });
            QIQI_TEST_CHECK(::IsWindow(hwnd.Get()) && !GetContext(hwnd.Get()).done);
            std::array<wchar_t, 256> title{};
            ::GetWindowTextW(hwnd.Get(), title.data(), gsl::narrow_cast<int>(title.size()));
            QIQI_TEST_CHECK(std::wstring(title.data()) == std::wstring(GetUiStrings(language).dlg_title) + L" *");
            QIQI_TEST_CHECK(!GetContext(hwnd.Get()).accepted);
            QIQI_TEST_CHECK(cfg.primary_dict == PrimaryDict::Jidian && cfg.page_size == 5);
            QIQI_TEST_CHECK(!cfg.enable_key_sound && cfg.ui_language != language);
            QiQiConfig edits = cfg;
            ReadSettingsFromWindowControls(hwnd.Get(), edits);
            QIQI_TEST_CHECK(edits.primary_dict == PrimaryDict::Haifeng && edits.page_size == 9);
            QIQI_TEST_CHECK(edits.enable_key_sound && edits.ui_language == language);
            QIQI_TEST_CHECK(!edits.commit_on_english_switch && cfg.commit_on_english_switch);
            QIQI_TEST_CHECK(edits.space_enter_mode == WubiSpaceEnterMode::EnterSelectSpaceClear &&
                            cfg.space_enter_mode == WubiSpaceEnterMode::SpaceSelectEnterCode);
            QIQI_TEST_CHECK(edits.candidate_layout == CandidateLayout::Vertical &&
                            cfg.candidate_layout == CandidateLayout::Horizontal);
            SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
            QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before);

            ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(cancel ? IDCANCEL : IDOK, BN_CLICKED), 0);
            if (!cancel) {
                WaitForSettingsAsyncOperation(hwnd.Get());
            }
            QIQI_TEST_CHECK(GetContext(hwnd.Get()).done);
            QIQI_TEST_CHECK(GetContext(hwnd.Get()).accepted == !cancel);
            ::GetWindowTextW(hwnd.Get(), title.data(), gsl::narrow_cast<int>(title.size()));
            QIQI_TEST_CHECK(std::wstring(title.data()) ==
                std::wstring(GetUiStrings(language).dlg_title) + (cancel ? L" *" : L""));
            QiQiConfig stored;
            QIQI_TEST_CHECK(LoadConfigFromRegistry(stored));
            QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before + (cancel ? 0 : 1));
            QIQI_TEST_CHECK(cfg.page_size == (cancel ? 5u : 9u));
            QIQI_TEST_CHECK(stored.page_size == cfg.page_size);
            QIQI_TEST_CHECK(stored.primary_dict == cfg.primary_dict);
            QIQI_TEST_CHECK(stored.ui_language == cfg.ui_language);
            QIQI_TEST_CHECK(stored.enable_key_sound == cfg.enable_key_sound);
            QIQI_TEST_CHECK(stored.commit_on_english_switch == cancel);
            QIQI_TEST_CHECK(stored.commit_on_english_switch == cfg.commit_on_english_switch);
            QIQI_TEST_CHECK(stored.space_enter_mode == (cancel
                ? WubiSpaceEnterMode::SpaceSelectEnterCode : WubiSpaceEnterMode::EnterSelectSpaceClear));
            QIQI_TEST_CHECK(stored.space_enter_mode == cfg.space_enter_mode);
            QIQI_TEST_CHECK(stored.candidate_layout ==
                            (cancel ? CandidateLayout::Horizontal : CandidateLayout::Vertical));
            QIQI_TEST_CHECK(stored.candidate_layout == cfg.candidate_layout);
            QIQI_TEST_CHECK(stored.user_dict_path == L"preserved_words.txt");
            QIQI_TEST_CHECK(!stored.enable_z_temp_english);
            if (!cancel) {
                WithDismissedMessage(GetUiStrings(language).dlg_notify_failed, [&]() {
                    ReportSettingsNotificationFailure(hwnd.Get(), language);
                });
                QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before + 1);
                QIQI_TEST_CHECK(LoadConfigFromRegistry(stored) && stored.page_size == 9);
            }
        }
    }

    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    {
        QiQiConfig custom_cfg;
        custom_cfg.primary_dict = PrimaryDict::Jidian;
        custom_cfg.ui_language = UiLanguage::ZhCn;
        QIQI_TEST_CHECK(SaveConfig(custom_cfg));
        const uint64_t seq_before = QueryRegistryConfigSequence();
        const ScopedWindow custom_hwnd(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &custom_cfg, true));
        QIQI_TEST_CHECK(custom_hwnd);
        QiQiConfig invalid_edit = custom_cfg;
        invalid_edit.primary_dict = PrimaryDict::Custom;
        invalid_edit.primary_dict_path = L"C:\\NonExistentDir\\missing_primary.txt";
        WriteSettingsToWindowControls(custom_hwnd.Get(), invalid_edit);
        WithDismissedMessage(GetUiStrings(UiLanguage::ZhCn).dlg_invalid_primary_dict, [&]() {
            ::SendMessageW(custom_hwnd.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
        });
        QIQI_TEST_CHECK(!GetContext(custom_hwnd.Get()).done && !GetContext(custom_hwnd.Get()).accepted);
        QIQI_TEST_CHECK(custom_cfg.primary_dict == PrimaryDict::Jidian);
        QIQI_TEST_CHECK(QueryRegistryConfigSequence() == seq_before);
    }

    SetConfigRegistrySubKeyOverrideForTest(L"");
    QiQiConfig cfg;
    const ScopedWindow edit_only(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg));
    QIQI_TEST_CHECK(edit_only);
    ::SendDlgItemMessageW(edit_only.Get(), kIdComboPageSize, CB_SETCURSEL, 6, 0);
    ::SendMessageW(edit_only.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
    WaitForSettingsAsyncOperation(edit_only.Get());
    QIQI_TEST_CHECK(GetContext(edit_only.Get()).accepted && cfg.page_size == 7);
    QIQI_TEST_CHECK(!CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, nullptr, true));
}

void TestBrokerRefreshRecoveryAtSameRevision() {
    const ConfigRegistryFixture registry;
    constexpr HRESULT broker_result = REGDB_E_INVALIDVALUE;
    QiQiConfig cfg;
    cfg.ui_language = UiLanguage::EnUs;
    cfg.ime_skin_id = ImeSkinId::PeachBlossom;
    QIQI_TEST_CHECK(SaveConfigToRegistry(cfg));
    config::InvalidateCachedSnapshotForTest();
    const auto reset_cache = gsl::finally([]() noexcept { config::InvalidateCachedSnapshotForTest(); });
    config::Snapshot cached;
    QIQI_TEST_CHECK(config::ReadSnapshotFromRegistry(cached) == S_OK && cached.revision != 0);
    const ScopedWindow window(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg, true));
    QIQI_TEST_CHECK(window);
    auto& context = GetContext(window.Get());
    QIQI_TEST_CHECK(context.baseline_revision == cached.revision);
    const auto complete_refresh = [&](HRESULT result) {
        const auto completed = std::make_shared<SettingsConfigRefreshCompletion>();
        const UINT_PTR timer = ::SetTimer(window.Get(), kSettingsConfigRefreshTimer, USER_TIMER_MAXIMUM, nullptr);
        QIQI_TEST_CHECK(timer == kSettingsConfigRefreshTimer);
        context.config_refresh = completed;
        completed->Publish(result);
        ::SendMessageW(window.Get(), kSettingsConfigLoadedMessage, 0, 0);
    };
    complete_refresh(broker_result);
    QIQI_TEST_CHECK(context.skin_catalog_result == broker_result);
    ::SendDlgItemMessageW(window.Get(), kIdComboPageSize, CB_SETCURSEL, 7, 0);
    context.modal_interaction_in_progress = true;
    complete_refresh(S_OK);
    QIQI_TEST_CHECK(context.config_refresh != nullptr && context.skin_catalog_result == broker_result);
    context.modal_interaction_in_progress = false;
    {
        // Exercise the broker cache path with a snapshot read from the test key.
        SetConfigRegistrySubKeyOverrideForTest(nullptr);
        const auto restore = gsl::finally([&registry]() noexcept {
            SetConfigRegistrySubKeyOverrideForTest(registry.Subkey().c_str());
        });
        ::SendMessageW(window.Get(), WM_TIMER, kSettingsConfigRefreshTimer, 0);
    }
    QIQI_TEST_CHECK(!context.config_refresh && context.skin_catalog_result == S_OK &&
        ::SendDlgItemMessageW(window.Get(), kIdComboPageSize, CB_GETCURSEL, 0, 0) == 7);
}

void TestBrokerRefreshErrorPropagation() {
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsRefreshError_" +
        std::to_wstring(
            ::GetCurrentProcessId());
    const wchar_t* previous_subkey =
        GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(
        subkey.c_str());
    const auto cleanup =
        gsl::finally([&]() noexcept {
            SetConfigRegistrySubKeyOverrideForTest(
                previous_subkey);
            const LSTATUS result =
                ::RegDeleteTreeW(
                    HKEY_CURRENT_USER,
                    subkey.c_str());
            QIQI_TEST_CHECK(
                result ==
                        ERROR_SUCCESS ||
                    result ==
                        ERROR_FILE_NOT_FOUND);
        });
    QiQiConfig cfg;
    cfg.ui_language = UiLanguage::EnUs;
    cfg.ime_skin_id =
        ImeSkinId::PeachBlossom;
    QIQI_TEST_CHECK(
        SaveConfigToRegistry(cfg));
    const ScopedWindow window(
        CreateSettingsWindow(
            ::GetModuleHandleW(nullptr),
            nullptr,
            &cfg,
            true));
    QIQI_TEST_CHECK(window);
    auto& context = GetContext(window.Get());
    constexpr HRESULT broker_result = REGDB_E_INVALIDVALUE;
    struct DeliveryProbe {
        bool drop_notification = true;
        unsigned notifications = 0;
    } delivery;
    const SUBCLASSPROC control_delivery = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                             UINT_PTR, DWORD_PTR data) noexcept -> LRESULT {
        auto& probe = *reinterpret_cast<DeliveryProbe*>(data);
        if (msg == kSettingsConfigLoadedMessage) {
            ++probe.notifications;
            if (probe.drop_notification) return 0;
        }
        if (msg == WM_TIMER && wp == kSettingsConfigRefreshTimer && !probe.drop_notification) return 0;
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    };
    QIQI_TEST_CHECK(::SetWindowSubclass(window.Get(), control_delivery, 1, reinterpret_cast<DWORD_PTR>(&delivery)));
    const auto remove_delivery_probe = gsl::finally([&]() noexcept {
        std::ignore = ::RemoveWindowSubclass(window.Get(), control_delivery, 1);
    });
    {
        qiqi::config::SetConfigReadRouteOverrideForTest(qiqi::config::ConfigReadRoute::Broker);
        SetConfigRegistrySubKeyOverrideForTest(nullptr);
        const auto reset_broker = gsl::finally([&]() noexcept {
            qiqi::config::SetBrokerReadFailureForTest(std::nullopt);
            qiqi::config::SetConfigReadRouteOverrideForTest(std::nullopt);
            SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
        });
        const auto request_refresh = [&](HRESULT failure) {
            qiqi::config::SetBrokerReadFailureForTest(failure);
            RequestSettingsConfigRefresh(window.Get(), context);
            QIQI_TEST_CHECK(context.config_refresh != nullptr);
            QIQI_TEST_CHECK(PumpThreadMessagesUntil([&] {
                return !context.config_refresh && context.skin_catalog_result == failure;
            }, 5000, window.Get()));
            QIQI_TEST_CHECK(qiqi::config::BrokerReadFailureCountForTest() == 1);
        };
        request_refresh(E_ACCESSDENIED);
        delivery.drop_notification = false;
        const auto before = delivery.notifications;
        request_refresh(broker_result);
        QIQI_TEST_CHECK(delivery.notifications > before);
    }
    ::SendDlgItemMessageW(
        window.Get(),
        kIdComboImeSkin,
        CB_SETCURSEL,
        gsl::narrow_cast<WPARAM>(
            context.quick_skin_count),
        0);
    const std::wstring expected =
        std::format(
            L"Skin configuration is "
            L"unavailable; this change was "
            L"not applied.\r\n"
            L"HRESULT: 0x{:08X}",
            gsl::narrow_cast<unsigned long>(
                broker_result));
    WithDismissedNativeMessage(
        expected.c_str(),
        [&] {
            ::SendMessageW(
                window.Get(),
                WM_COMMAND,
                MAKEWPARAM(
                    IDOK,
                    BN_CLICKED),
                0);
        });
    QIQI_TEST_CHECK(
        ::IsWindow(window.Get()) &&
        !GetContext(window.Get()).done);
    WithDismissedNativeMessage(
        expected.c_str(),
        [&] {
            ::SendMessageW(
                window.Get(),
                WM_COMMAND,
                MAKEWPARAM(
                    kIdComboImeSkin,
                    CBN_SELCHANGE),
                0);
        });
}

void TestExternalConfigSyncWhileSettingsOpen() {
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsExtSyncTest_" + std::to_wstring(::GetCurrentProcessId());
    const wchar_t* previous_subkey = GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous_subkey);
        const LSTATUS result = ::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str());
        QIQI_TEST_CHECK(result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND);
    });

    QiQiConfig cfg;
    cfg.primary_dict = PrimaryDict::Jidian;
    cfg.enable_jidian_extra = true;
    cfg.show_status_bar = false;
    cfg.page_size = 5;
    cfg.ui_language = UiLanguage::ZhCn;
    QIQI_TEST_CHECK(SaveConfig(cfg));

    const ScopedWindow hwnd(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg, true));
    QIQI_TEST_CHECK(hwnd);

    // 1) Clean window: external change updates all controls and live UI language immediately
    QiQiConfig ext1 = cfg;
    ext1.primary_dict = PrimaryDict::Haifeng;
    ext1.show_status_bar = true;
    ext1.ui_language = UiLanguage::EnUs;
    ext1.underline_style = CompositionUnderlineStyle::Squiggle;
    ext1.bold_underline = true;
    ext1.commit_on_english_switch = false;
    ext1.candidate_layout = CandidateLayout::Vertical;
    QIQI_TEST_CHECK(SaveConfig(ext1));
    if (GetContext(hwnd.Get()).compartment_listener) {
        QIQI_TEST_CHECK(SUCCEEDED(
            GetContext(hwnd.Get()).compartment_listener->OnChange(kGuidCompartmentConfigVersion)));
    }
    ::SendMessageW(hwnd.Get(), kSettingsExternalConfigChangedMessage, 0, 0);

    QiQiConfig read_back{};
    ReadSettingsFromWindowControls(hwnd.Get(), read_back);
    QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::Haifeng);
    QIQI_TEST_CHECK(read_back.show_status_bar);
    QIQI_TEST_CHECK(read_back.ui_language == UiLanguage::EnUs);
    QIQI_TEST_CHECK(read_back.underline_style == CompositionUnderlineStyle::Squiggle);
    QIQI_TEST_CHECK(read_back.bold_underline);
    QIQI_TEST_CHECK(!read_back.commit_on_english_switch);
    QIQI_TEST_CHECK(read_back.candidate_layout == CandidateLayout::Vertical);
    QIQI_TEST_CHECK(!::IsWindowEnabled(::GetDlgItem(hwnd.Get(), kIdChkExtraDict)));
    QIQI_TEST_CHECK(!read_back.enable_jidian_extra);
    std::array<wchar_t, 128> title_buf{};
    ::GetWindowTextW(hwnd.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
    QIQI_TEST_CHECK(std::wstring(title_buf.data()) == GetUiStrings(UiLanguage::EnUs).dlg_title);

    // 2) Dirty window: user edits page_size (to 8), underline_style (to Solid), and enable_key_sound (checked)
    //    in the dialog, while external quick-settings switches primary_dict back to Jidian and ui_language to ZhCn.
    //    Field-level merge preserves user's unsaved edits while adopting untouched external changes.
    ::SendDlgItemMessageW(hwnd.Get(), kIdComboPageSize, CB_SETCURSEL, 7, 0); // page_size = 8
    ::SendDlgItemMessageW(hwnd.Get(), kIdComboUnderlineStyle, CB_SETCURSEL,
                         static_cast<WPARAM>(CompositionUnderlineStyle::Solid), 0);
    ::CheckDlgButton(hwnd.Get(), kIdChkKeySound, BST_CHECKED);
    ::SendDlgItemMessageW(hwnd.Get(), kIdComboEnglishSwitch, CB_SETCURSEL, 0, 0);
    ::SendDlgItemMessageW(hwnd.Get(), kIdComboCandidateLayout, CB_SETCURSEL, 0, 0);

    QiQiConfig ext2 = ext1;
    ext2.primary_dict = PrimaryDict::Jidian;
    ext2.ui_language = UiLanguage::ZhCn;
    ext2.space_enter_mode = WubiSpaceEnterMode::EnterSelectSpaceClear;
    const uint64_t applied_revision = GetContext(hwnd.Get()).baseline_revision;
    QIQI_TEST_CHECK(SaveConfig(ext2));
    const auto external_revision = QueryRegistryConfigSequence();
    QIQI_TEST_CHECK(external_revision > applied_revision);
    {
        const HWND combo = ::GetDlgItem(hwnd.Get(), kIdComboSpaceEnter);
        const LRESULT previous_selection = ::SendMessageW(combo, CB_GETCURSEL, 0, 0);
        const auto reject_selection = [](HWND child, UINT msg, WPARAM wparam, LPARAM lparam,
                                         UINT_PTR, DWORD_PTR) noexcept -> LRESULT {
            if (msg == CB_SETCURSEL &&
                wparam == std::to_underlying(WubiSpaceEnterMode::EnterSelectSpaceClear)) {
                ::DefSubclassProc(child, msg, gsl::narrow_cast<WPARAM>(-1), lparam);
                return CB_ERR;
            }
            return ::DefSubclassProc(child, msg, wparam, lparam);
        };
        QIQI_TEST_CHECK(::SetWindowSubclass(combo, reject_selection, 1, 0));
        const auto remove_subclass = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(::RemoveWindowSubclass(combo, reject_selection, 1));
        });
        ::SendMessageW(hwnd.Get(), kSettingsExternalConfigChangedMessage, 0, 0);
        QIQI_TEST_CHECK(GetContext(hwnd.Get()).baseline_revision == applied_revision);
        QIQI_TEST_CHECK(cfg.primary_dict == PrimaryDict::Haifeng && cfg.ui_language == UiLanguage::EnUs);
        QIQI_TEST_CHECK(::SendMessageW(combo, CB_GETCURSEL, 0, 0) == previous_selection);
        ReadSettingsFromWindowControls(hwnd.Get(), read_back);
        QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::Haifeng && read_back.ui_language == UiLanguage::EnUs &&
                        read_back.page_size == 8 && read_back.underline_style == CompositionUnderlineStyle::Solid);
    }
    ::SendMessageW(hwnd.Get(), WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 0), 0);

    ReadSettingsFromWindowControls(hwnd.Get(), read_back);
    QIQI_TEST_CHECK(GetContext(hwnd.Get()).baseline_revision == external_revision);
    QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::Jidian);
    QIQI_TEST_CHECK(read_back.ui_language == UiLanguage::ZhCn);
    QIQI_TEST_CHECK(read_back.page_size == 8);
    QIQI_TEST_CHECK(read_back.underline_style == CompositionUnderlineStyle::Solid);
    QIQI_TEST_CHECK(read_back.enable_key_sound);
    QIQI_TEST_CHECK(read_back.commit_on_english_switch);
    QIQI_TEST_CHECK(read_back.candidate_layout == CandidateLayout::Horizontal);
    QIQI_TEST_CHECK(read_back.space_enter_mode == WubiSpaceEnterMode::EnterSelectSpaceClear);
    QIQI_TEST_CHECK(::IsWindowEnabled(::GetDlgItem(hwnd.Get(), kIdChkExtraDict)));
    ::GetWindowTextW(hwnd.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
    QIQI_TEST_CHECK(std::wstring(title_buf.data()) ==
                    std::wstring(GetUiStrings(UiLanguage::ZhCn).dlg_title) + L" *");
    QIQI_TEST_CHECK(cfg.primary_dict == PrimaryDict::Jidian && cfg.page_size == 5 && !cfg.enable_key_sound);

    QIQI_TEST_CHECK(SaveConfig(read_back));
    ::SendMessageW(hwnd.Get(), kSettingsExternalConfigChangedMessage, 0, 0);
    ::GetWindowTextW(hwnd.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
    QIQI_TEST_CHECK(std::wstring(title_buf.data()) == GetUiStrings(UiLanguage::ZhCn).dlg_title);
}

void TestPartialExternalRefreshBlocksSaving() {
    const std::wstring subkey = L"Software\\QiQiIME_SettingsPartialRefresh_" +
        std::to_wstring(::GetCurrentProcessId());
    const auto* previous = HasConfigRegistrySubKeyOverride() ? GetActiveConfigRegistrySubKey() : nullptr;
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous);
        QIQI_TEST_CHECK_CLEANUP(::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str()) == ERROR_SUCCESS);
    });

    for (const auto& [id, message] : {std::pair{kIdChkKeySound, UINT{BM_SETCHECK}},
                                     std::pair{kIdComboImeSkin, UINT{CB_ADDSTRING}}}) {
        QiQiConfig bound;
        bound.ui_language = UiLanguage::EnUs;
        bound.ui_theme = UiTheme::Light;
        QIQI_TEST_CHECK(SaveConfigToRegistry(bound));
        const ScopedWindow window(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &bound, true));
        QIQI_TEST_CHECK(window);
        const auto& ctx = GetContext(window.Get());
        const uint64_t prior_revision = ctx.baseline_revision;
        const HWND page_size = ::GetDlgItem(window.Get(), kIdComboPageSize);
        QIQI_TEST_CHECK(::SendMessageW(page_size, CB_SETCURSEL, 7, 0) == 7);
        QIQI_TEST_CHECK(::SendDlgItemMessageW(window.Get(), kIdComboSpaceEnter, CB_SETCURSEL, 1, 0) == 1);

        QiQiConfig external = bound;
        external.ui_language = UiLanguage::ZhCn;
        external.ui_theme = UiTheme::Dark;
        external.enable_key_sound = true;
        QIQI_TEST_CHECK(SaveConfigToRegistry(external));
        const uint64_t revision = QueryRegistryConfigSequence();
        QIQI_TEST_CHECK(revision > prior_revision);
        {
            struct FailureProbe {
                UINT message;
                bool saw_external_selection = false;
            };
#pragma warning(suppress : 26496) // The window subclass writes through DWORD_PTR.
            FailureProbe probe{message};
            const HWND child = ::GetDlgItem(window.Get(), id);
            const auto reject = [](HWND control, UINT msg, WPARAM wparam, LPARAM lparam,
                                   UINT_PTR, DWORD_PTR data) noexcept -> LRESULT {
                auto& failure = *reinterpret_cast<FailureProbe*>(data);
                if (msg == failure.message &&
                    (msg == BM_SETCHECK || ::SendMessageW(control, CB_GETCOUNT, 0, 0) == 1)) {
                    failure.saw_external_selection = failure.saw_external_selection ||
                        ::SendDlgItemMessageW(::GetParent(control),
                        kIdComboUiTheme, CB_GETCURSEL, 0, 0) == std::to_underlying(UiTheme::Dark);
                    if (msg == CB_ADDSTRING) return CB_ERRSPACE;
                    return ::DefSubclassProc(control, msg, wparam == BST_CHECKED ? BST_UNCHECKED : BST_CHECKED, lparam);
                }
                return ::DefSubclassProc(control, msg, wparam, lparam);
            };
            QIQI_TEST_CHECK(::SetWindowSubclass(child, reject, 1, reinterpret_cast<DWORD_PTR>(&probe)));
            const auto unhook = gsl::finally([&]() noexcept {
                QIQI_TEST_CHECK_CLEANUP(::RemoveWindowSubclass(child, reject, 1));
            });

            ::SendMessageW(window.Get(), kSettingsExternalConfigChangedMessage, 0, 0);
            QIQI_TEST_CHECK(probe.saw_external_selection && ctx.baseline_revision == prior_revision);
            QIQI_TEST_CHECK(ctx.baseline_config.ui_theme == UiTheme::Light && bound.ui_theme == UiTheme::Light);
            QIQI_TEST_CHECK(!::IsWindowEnabled(page_size));
            QiQiConfig unread;
            QIQI_TEST_CHECK(ReadSettingsDraft(window.Get(), unread) == E_PENDING);
            WithDismissedMessage(GetUiStrings(UiLanguage::EnUs).dlg_draft_unavailable, [&] {
                ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
            });
            QIQI_TEST_CHECK(!ctx.done && !ctx.accepted && !::IsWindowEnabled(page_size));
            QIQI_TEST_CHECK(ctx.baseline_revision == prior_revision && QueryRegistryConfigSequence() == revision);
            QiQiConfig stored;
            QIQI_TEST_CHECK(LoadConfigFromRegistry(stored) && stored.page_size == external.page_size &&
                            stored.ui_theme == UiTheme::Dark);
        }

        if (message == CB_ADDSTRING) {
            WithDismissedMessage(GetUiStrings(UiLanguage::EnUs).dlg_draft_unavailable, [&] {
                ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
            });
        } else {
            ::SendMessageW(window.Get(), kSettingsExternalConfigChangedMessage, 0, 0);
        }
        QIQI_TEST_CHECK(!ctx.accepted && !ctx.done);
        QIQI_TEST_CHECK(ctx.baseline_revision == revision && QueryRegistryConfigSequence() == revision);
        QIQI_TEST_CHECK(::IsWindowEnabled(page_size) && bound.page_size == external.page_size);
        QiQiConfig draft;
        QIQI_TEST_CHECK(ReadSettingsDraft(window.Get(), draft) == S_OK);
        QIQI_TEST_CHECK(draft.page_size == 8 && draft.space_enter_mode == WubiSpaceEnterMode::SpaceSelectEnterClear);
        QIQI_TEST_CHECK(draft.ui_language == UiLanguage::ZhCn && draft.ui_theme == UiTheme::Dark &&
                        draft.enable_key_sound);
        ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
        WaitForSettingsAsyncOperation(window.Get());
        QiQiConfig stored;
        QIQI_TEST_CHECK(ctx.accepted && ctx.done && QueryRegistryConfigSequence() > revision);
        QIQI_TEST_CHECK(LoadConfigFromRegistry(stored) && stored.page_size == 8 &&
                        stored.space_enter_mode == WubiSpaceEnterMode::SpaceSelectEnterClear &&
                        stored.ui_language == UiLanguage::ZhCn && stored.ui_theme == UiTheme::Dark &&
                        stored.enable_key_sound);
    }
}

void TestRestoreDefaults() {
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsDefaultsTest_" + std::to_wstring(::GetCurrentProcessId());
    const wchar_t* previous = GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous);
        QIQI_TEST_CHECK(::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str()) == ERROR_SUCCESS);
    });
    const QiQiConfig defaults{};
    const auto check_restored = [&defaults](const QiQiConfig& actual, const QiQiConfig& original) {
        ForEachConfigField([&](const auto& field) {
            QIQI_TEST_CHECK(field.Value(actual) ==
                field.Value(field.settings_editable ? defaults : original));
        });
        QIQI_TEST_CHECK(actual.primary_dict_path.empty());
        QIQI_TEST_CHECK(actual.user_dict_path == original.user_dict_path);
    };
    for (const UiLanguage language : {UiLanguage::ZhCn, UiLanguage::EnUs}) {
        for (const bool persist : {false, true}) {
            for (const bool accept : {false, true}) {
                QiQiConfig cfg;
                ForEachConfigField([&](const auto& field) {
                    QIQI_TEST_CHECK(field.Assign(cfg,
                        field.Value(defaults) == field.minimum ? field.maximum : field.minimum));
                });
                cfg.ui_language = language;
                cfg.primary_dict_path = L"preserved_custom_dictionary.txt";
                cfg.user_dict_path = L"preserved_user_dictionary.txt";
                const QiQiConfig original = cfg;
                QIQI_TEST_CHECK(SaveConfig(cfg));
                const auto before = QueryRegistryConfigSequence();
                const ScopedWindow window(CreateSettingsWindow(
                    ::GetModuleHandleW(nullptr), nullptr, &cfg, persist));
                QIQI_TEST_CHECK(window);
                std::array<wchar_t, 64> label{};
                ::GetDlgItemTextW(window.Get(), kIdBtnRestoreDefaults, label.data(),
                                 gsl::narrow_cast<int>(label.size()));
                QIQI_TEST_CHECK(std::wstring(label.data()) == GetUiStrings(language).dlg_btn_restore_defaults);
                {
                    const HWND button = ::GetDlgItem(window.Get(), kIdBtnRestoreDefaults);
                    QIQI_TEST_CHECK((::GetWindowLongPtrW(button, GWL_STYLE) & WS_TABSTOP) != 0);
                    const ScopedWindowDC dc(button);
                    const HFONT font = reinterpret_cast<HFONT>(::SendMessageW(button, WM_GETFONT, 0, 0));
                    const ScopedSelectObject select_font(dc.Get(), font);
                    SIZE text{};
                    const std::wstring caption(label.data());
                    QIQI_TEST_CHECK(::GetTextExtentPoint32W(
                        dc.Get(), caption.c_str(), gsl::narrow_cast<int>(caption.size()), &text));
                    RECT bounds{};
                    QIQI_TEST_CHECK(::GetClientRect(button, &bounds));
                    QIQI_TEST_CHECK(text.cx < bounds.right && text.cy < bounds.bottom);
                }
                ::SendDlgItemMessageW(window.Get(), kIdBtnRestoreDefaults, BM_CLICK, 0, 0);
                ::SendDlgItemMessageW(window.Get(), kIdBtnRestoreDefaults, BM_CLICK, 0, 0);
                const RECT suggested{100, 100, 1400, 900};
                ::SendMessageW(window.Get(), WM_DPICHANGED, MAKEWPARAM(144, 144),
                               reinterpret_cast<LPARAM>(&suggested));
                QIQI_TEST_CHECK(!GetContext(window.Get()).done);
                ForEachConfigField([&](const auto& field) {
                    QIQI_TEST_CHECK(field.Value(cfg) == field.Value(original));
                    QIQI_TEST_CHECK(field.Value(GetContext(window.Get()).baseline_config) == field.Value(original));
                });
                QIQI_TEST_CHECK(cfg.primary_dict_path == original.primary_dict_path);
                QIQI_TEST_CHECK(GetContext(window.Get()).baseline_config.primary_dict_path == original.primary_dict_path);
                QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before);
                QiQiConfig edited = cfg;
                QIQI_TEST_CHECK(ReadSettingsDraft(window.Get(), edited) == S_OK);
                check_restored(edited, original);
                QIQI_TEST_CHECK(::IsWindowEnabled(::GetDlgItem(window.Get(), kIdChkExtraDict)));
                QIQI_TEST_CHECK(::IsWindowEnabled(::GetDlgItem(window.Get(), kIdChkBoldUnderline)));
                ::GetDlgItemTextW(window.Get(), kIdBtnRestoreDefaults, label.data(),
                                 gsl::narrow_cast<int>(label.size()));
                QIQI_TEST_CHECK(std::wstring(label.data()) ==
                                GetUiStrings(UiLanguage::Auto).dlg_btn_restore_defaults);

                if (persist && accept) {
                    SetConfigRegistrySubKeyOverrideForTest(L"");
                    const std::wstring expected_failure = FormatSettingsMessageText(
                        UiLanguage::Auto,
                        SettingsMessageKind::SaveFailure,
                        E_UNEXPECTED);
                    WithDismissedMessage(expected_failure.c_str(), [&] {
                        ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
                    });
                    QIQI_TEST_CHECK(!GetContext(window.Get()).done && !GetContext(window.Get()).accepted);
                    ReadSettingsFromWindowControls(window.Get(), edited);
                    check_restored(edited, original);
                    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
                    QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before);
                }
                ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(accept ? IDOK : IDCANCEL, BN_CLICKED), 0);
                if (accept) {
                    WaitForSettingsAsyncOperation(window.Get());
                }
                QIQI_TEST_CHECK(GetContext(window.Get()).done && GetContext(window.Get()).accepted == accept);
                QiQiConfig stored;
                QIQI_TEST_CHECK(LoadConfigFromRegistry(stored));
                QIQI_TEST_CHECK(QueryRegistryConfigSequence() == before + (persist && accept ? 1 : 0));
                if (accept) {
                    check_restored(cfg, original);
                }
                ForEachConfigField([&](const auto& field) {
                    if (!accept) QIQI_TEST_CHECK(field.Value(cfg) == field.Value(original));
                    QIQI_TEST_CHECK(field.Value(stored) == field.Value(persist && accept ? cfg : original));
                });
                QIQI_TEST_CHECK(stored.user_dict_path == original.user_dict_path);
                QIQI_TEST_CHECK(stored.primary_dict_path ==
                                (persist && accept ? std::wstring{} : original.primary_dict_path));
            }
        }
    }

    QiQiConfig cfg;
    cfg.page_size = 9;
    cfg.primary_dict = PrimaryDict::Haifeng;
    QIQI_TEST_CHECK(SaveConfig(cfg));
    const ScopedWindow window(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg, true));
    QIQI_TEST_CHECK(window);
    ::SendDlgItemMessageW(window.Get(), kIdBtnRestoreDefaults, BM_CLICK, 0, 0);
    QiQiConfig external = cfg;
    external.page_size = 8;
    external.primary_dict = PrimaryDict::BuiltinOnly;
    external.user_dict_path = L"externally_updated_user_dictionary.txt";
    QIQI_TEST_CHECK(SaveConfig(external));
    ::SendMessageW(window.Get(), kSettingsExternalConfigChangedMessage, 0, 0);
    QiQiConfig edited = cfg;
    ReadSettingsFromWindowControls(window.Get(), edited);
    QIQI_TEST_CHECK(edited.page_size == defaults.page_size && edited.primary_dict == defaults.primary_dict);
    QIQI_TEST_CHECK(edited.user_dict_path == external.user_dict_path);
    ::SendDlgItemMessageW(window.Get(), kIdComboPageSize, CB_SETCURSEL, 6, 0);
    ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
    WaitForSettingsAsyncOperation(window.Get());
    QIQI_TEST_CHECK(cfg.page_size == 7 && cfg.primary_dict == defaults.primary_dict);
    QiQiConfig stored;
    QIQI_TEST_CHECK(LoadConfigFromRegistry(stored) && stored.page_size == 7);
    QIQI_TEST_CHECK(stored.user_dict_path == external.user_dict_path);
}

void TestSettingsFieldMergeMatrix() {
    const std::wstring subkey = L"Software\\QiQiIME_SettingsMatrix_" + std::to_wstring(::GetCurrentProcessId());
    const wchar_t* previous = GetActiveConfigRegistrySubKey();
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous);
        QIQI_TEST_CHECK(::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str()) == ERROR_SUCCESS);
    });
    size_t cases = 0;
    size_t editable_fields = 0;
    const auto normalize_dependencies = [](QiQiConfig& config) {
        if (config.primary_dict != PrimaryDict::Jidian) config.enable_jidian_extra = false;
        if (config.easy_reading && config.ui_text_scale < UiTextScale::Percent150) {
            config.ui_text_scale = UiTextScale::Percent150;
        }
    };
    ForEachConfigField([&](const auto& field) {
        if (!field.settings_editable) return;
        ++editable_fields;
        for (const bool dirty : {false, true}) {
            QiQiConfig baseline;
            QIQI_TEST_CHECK(field.Assign(baseline, field.minimum));
            normalize_dependencies(baseline);
            QiQiConfig config = baseline;
            QIQI_TEST_CHECK(SaveConfig(config));
            const ScopedWindow window(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &config, true));
            QIQI_TEST_CHECK(window);
            QiQiConfig local = baseline;
            if (dirty) QIQI_TEST_CHECK(field.Assign(local, field.maximum));
            normalize_dependencies(local);
            WriteSettingsToWindowControls(window.Get(), local);
            GetContext(window.Get()).baseline_config = baseline;
            QiQiConfig external = baseline;
            ForEachConfigField([&](const auto& other) {
                QIQI_TEST_CHECK(other.Assign(external,
                    other.Value(baseline) == other.maximum ? other.minimum : other.maximum));
            });
            external.user_dict_path = L"external-matrix.txt";
            QiQiConfig expected = external;
            ForEachConfigField([&](const auto& other) {
                if (other.settings_editable && other.Value(local) != other.Value(baseline)) {
                    QIQI_TEST_CHECK(other.Assign(expected, other.Value(local)));
                }
            });
            normalize_dependencies(expected);
            QIQI_TEST_CHECK(SaveConfig(external));
            ::SendMessageW(window.Get(), kSettingsExternalConfigChangedMessage, 0, 0);
            QiQiConfig actual = config;
            ReadSettingsFromWindowControls(window.Get(), actual);
            ForEachConfigField([&](const auto& other) {
                QIQI_TEST_CHECK(other.Value(actual) == other.Value(expected));
            });
            QIQI_TEST_CHECK(config.user_dict_path == external.user_dict_path);
            ++cases;
        }
    });
    QIQI_TEST_CHECK(cases == 2 * editable_fields);
    for (const bool dirty : {false, true}) {
        QiQiConfig baseline;
        baseline.candidate_font_family = L"Segoe UI";
        baseline.candidate_font_size = 12;
        QIQI_TEST_CHECK(SaveConfig(baseline));
        QiQiConfig config = baseline;
        const ScopedWindow window(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &config, true));
        QIQI_TEST_CHECK(window);
        QiQiConfig local = baseline;
        if (dirty) local.candidate_font_family = L"Arial";
        WriteSettingsToWindowControls(window.Get(), local);
        GetContext(window.Get()).baseline_config = baseline;
        QiQiConfig external = baseline;
        external.candidate_font_family = L"Consolas";
        external.candidate_font_size = 18;
        QIQI_TEST_CHECK(SaveConfig(external));
        ::SendMessageW(window.Get(), kSettingsExternalConfigChangedMessage, 0, 0);
        QiQiConfig actual;
        ReadSettingsFromWindowControls(window.Get(), actual);
        QIQI_TEST_CHECK(actual.candidate_font_family ==
            (dirty ? local.candidate_font_family : external.candidate_font_family));
        QIQI_TEST_CHECK(actual.candidate_font_size == external.candidate_font_size);
    }
}

void TestSaveWithCacheAheadOfDraft() {
    const std::wstring subkey = L"Software\\QiQiIME_SettingsCacheAhead_" + std::to_wstring(::GetCurrentProcessId());
    const auto* previous = HasConfigRegistrySubKeyOverride() ? GetActiveConfigRegistrySubKey() : nullptr;
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous);
        QIQI_TEST_CHECK_CLEANUP(::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str()) == ERROR_SUCCESS);
    });
    QiQiConfig bound;
    bound.ui_language = UiLanguage::EnUs;
    bound.ui_theme = UiTheme::Light;
    QIQI_TEST_CHECK(SaveConfigToRegistry(bound));
    const ScopedWindow window(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &bound, true));
    QIQI_TEST_CHECK(window);
    const auto& context = GetContext(window.Get());
    const uint64_t baseline_revision = context.baseline_revision;
    QIQI_TEST_CHECK(::SendDlgItemMessageW(window.Get(), kIdComboPageSize, CB_SETCURSEL, 7, 0) == 7);

    QiQiConfig external = bound;
    external.ui_theme = UiTheme::Dark;
    QIQI_TEST_CHECK(SaveConfigToRegistry(external));
    config::Snapshot cached;
    QIQI_TEST_CHECK(config::ReadSnapshotFromRegistry(cached) == S_OK);
    QIQI_TEST_CHECK(cached.value.ui_theme == UiTheme::Dark && config::CachedRevision() == cached.revision &&
        cached.revision > baseline_revision);
    QIQI_TEST_CHECK(context.baseline_revision == baseline_revision && bound.ui_theme == UiTheme::Light);

    const std::wstring expected_conflict = FormatSettingsMessageText(
        UiLanguage::EnUs,
        SettingsMessageKind::SaveConflict,
        HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH));
    WithDismissedMessage(expected_conflict.c_str(), [&]() {
        ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
    });
    QIQI_TEST_CHECK(!context.accepted && !context.done);
    QiQiConfig stored;
    QIQI_TEST_CHECK(LoadConfigFromRegistry(stored) && stored.ui_theme == UiTheme::Dark &&
                    stored.page_size == external.page_size);
    QIQI_TEST_CHECK(QueryRegistryConfigSequence() == cached.revision &&
                    context.baseline_revision == cached.revision);
    QiQiConfig draft = bound;
    ReadSettingsFromWindowControls(window.Get(), draft);
    QIQI_TEST_CHECK(draft.page_size == 8 && draft.ui_theme == UiTheme::Dark);

    ::SendMessageW(window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
    WaitForSettingsAsyncOperation(window.Get());
    QIQI_TEST_CHECK(context.accepted && context.done && bound.page_size == 8 && bound.ui_theme == UiTheme::Dark);
    QIQI_TEST_CHECK(LoadConfigFromRegistry(stored) && stored.page_size == 8 && stored.ui_theme == UiTheme::Dark);
    QIQI_TEST_CHECK(QueryRegistryConfigSequence() > cached.revision);
}

void TestPostSaveOperationFeedback() {
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsPostSave_" +
        std::to_wstring(::GetCurrentProcessId());
    const wchar_t* previous = GetActiveConfigRegistrySubKey();
    const bool had_override = HasConfigRegistrySubKeyOverride();
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetSettingsSaveNotificationResultOverrideForTest(
            std::nullopt);
        SetSettingsPrimaryDictionaryPublishResultOverrideForTest(
            std::nullopt);
        SetConfigRegistrySubKeyOverrideForTest(
            had_override ? previous : nullptr);
        QIQI_TEST_CHECK_CLEANUP(
            ::RegDeleteTreeW(
                HKEY_CURRENT_USER,
                subkey.c_str()) ==
            ERROR_SUCCESS);
    });

    struct Case {
        SettingsMessageKind kind;
        HRESULT result;
    };
    constexpr std::array cases{
        Case{SettingsMessageKind::NotificationFailure, E_FAIL},
        Case{
            SettingsMessageKind::PrimaryDictionaryPublishFailure,
            E_ACCESSDENIED
        }
    };
    for (const auto test : cases) {
        QiQiConfig config;
        QIQI_TEST_CHECK(
            SaveConfigToRegistry(
                config,
                subkey.c_str()));
        const uint64_t before =
            QueryRegistryConfigSequence();
        const ScopedWindow window(
            CreateSettingsWindow(
                ::GetModuleHandleW(nullptr),
                nullptr,
                &config,
                true));
        QIQI_TEST_CHECK(window);
        QIQI_TEST_CHECK(
            ::SendDlgItemMessageW(
                window.Get(),
                kIdComboPageSize,
                CB_SETCURSEL,
                8,
                0) == 8);
        SetSettingsSaveNotificationResultOverrideForTest(
            test.kind ==
                    SettingsMessageKind::NotificationFailure
                ? std::optional{test.result}
                : std::optional{S_OK});
        SetSettingsPrimaryDictionaryPublishResultOverrideForTest(
            test.kind ==
                    SettingsMessageKind::
                        PrimaryDictionaryPublishFailure
                ? std::optional{test.result}
                : std::optional{S_OK});
        const std::wstring expected =
            FormatSettingsMessageText(
                UiLanguage::Auto,
                test.kind,
                test.result);
        WithDismissedMessage(expected.c_str(), [&]() {
            ::SendMessageW(
                window.Get(),
                WM_COMMAND,
                MAKEWPARAM(IDOK, BN_CLICKED),
                0);
        });

        const auto& context = GetContext(window.Get());
        QIQI_TEST_CHECK(
            !context.done &&
            !context.accepted);
        QIQI_TEST_CHECK(
            config.page_size == 9);
        QIQI_TEST_CHECK(
            context.baseline_config.page_size == 9);
        QIQI_TEST_CHECK(
            context.baseline_revision ==
            QueryRegistryConfigSequence());
        QIQI_TEST_CHECK(
            context.baseline_revision > before);
        QIQI_TEST_CHECK(
            context.operation_state
                    .Outcome()
                    .status ==
            ToolOperationStatus::Partial);
        QIQI_TEST_CHECK(
            gsl::at(
                context.operation_state
                    .Outcome()
                    .completed_stages,
                0) ==
            "persistence");
        QIQI_TEST_CHECK(
            gsl::at(
                context.operation_state
                    .Outcome()
                    .failed_stages,
                0) ==
            (test.kind ==
                    SettingsMessageKind::
                        NotificationFailure
                ? "notification"
                : "primary-publish"));
        QIQI_TEST_CHECK(
            !ControlText(
                 ::GetDlgItem(
                     window.Get(),
                     kIdLblOperationStatus))
                 .empty());
        QiQiConfig retained = config;
        ReadSettingsFromWindowControls(
            window.Get(),
            retained);
        QIQI_TEST_CHECK(
            retained.page_size == 9);
        QiQiConfig stored;
        QIQI_TEST_CHECK(
            LoadConfigFromRegistry(stored));
        QIQI_TEST_CHECK(
            stored.page_size == 9);

        SetSettingsSaveNotificationResultOverrideForTest(
            S_OK);
        SetSettingsPrimaryDictionaryPublishResultOverrideForTest(
            S_OK);
        ::SendMessageW(
            window.Get(),
            WM_COMMAND,
            MAKEWPARAM(IDOK, BN_CLICKED),
            0);
        WaitForSettingsAsyncOperation(window.Get());
        QIQI_TEST_CHECK(
            context.done &&
            context.accepted);
        QIQI_TEST_CHECK(
            LoadConfigFromRegistry(stored) &&
            stored.page_size == 9);
    }
}

void TestAsyncSettingsOperationLifecycle() {
    const std::wstring subkey =
        L"Software\\QiQiIME_SettingsAsyncLifecycle_" +
        std::to_wstring(::GetCurrentProcessId());
    const bool had_override =
        HasConfigRegistrySubKeyOverride();
    const wchar_t* previous =
        had_override
            ? GetActiveConfigRegistrySubKey()
            : nullptr;
    SetConfigRegistrySubKeyOverrideForTest(
        subkey.c_str());
    const auto cleanup = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(
            had_override ? previous : nullptr);
        const LSTATUS removed =
            ::RegDeleteTreeW(
                HKEY_CURRENT_USER,
                subkey.c_str());
        QIQI_TEST_CHECK_CLEANUP(
            removed == ERROR_SUCCESS ||
            removed == ERROR_FILE_NOT_FOUND);
    });

    uint64_t stale_generation = 0;
    uint64_t stale_operation = 0;
    {
        QiQiConfig config;
        QIQI_TEST_CHECK(SaveConfig(config));
        const uint64_t before =
            QueryRegistryConfigSequence();
        const ScopedWindow window(
            CreateSettingsWindow(
                ::GetModuleHandleW(nullptr),
                nullptr,
                &config,
                true));
        QIQI_TEST_CHECK(window);
        const auto& context =
            GetContext(window.Get());
        QIQI_TEST_CHECK(
            ::SendDlgItemMessageW(
                window.Get(),
                kIdComboPageSize,
                CB_SETCURSEL,
                8,
                0) == 8);
        ::SendMessageW(
            window.Get(),
            WM_COMMAND,
            MAKEWPARAM(IDOK, BN_CLICKED),
            0);
        QIQI_TEST_CHECK(
            context.operation_state
                .Running());
        stale_generation =
            context.window_generation;
        stale_operation =
            context.operation_state
                .ActiveIdentity()
                .operation_id;
        ::SendMessageW(
            window.Get(),
            WM_COMMAND,
            MAKEWPARAM(IDOK, BN_CLICKED),
            0);
        QIQI_TEST_CHECK(
            context.operation_state
                .Running() &&
            context.operation_state
                    .ActiveIdentity()
                    .operation_id ==
                stale_operation);
        WaitForSettingsAsyncOperation(
            window.Get());
        QIQI_TEST_CHECK(
            context.accepted &&
            context.done);
        QIQI_TEST_CHECK(
            QueryRegistryConfigSequence() ==
            before + UINT64_C(1));
    }

    QiQiConfig current;
    current.page_size = 6;
    QIQI_TEST_CHECK(SaveConfig(current));
    {
        const ScopedWindow replacement(
            CreateSettingsWindow(
                ::GetModuleHandleW(nullptr),
                nullptr,
                &current,
                true));
        QIQI_TEST_CHECK(replacement);
        const auto& context =
            GetContext(replacement.Get());
        QIQI_TEST_CHECK(
            context.window_generation !=
            stale_generation);
        SettingsSaveCompletion stale;
        stale.identity = {
            stale_generation,
            stale_operation};
        stale.edited = current;
        stale.edited.page_size = 9;
        stale.baseline = stale.edited;
        stale.save_result = S_OK;
        stale.published_revision =
            QueryRegistryConfigSequence() +
            UINT64_C(1);
        QIQI_TEST_CHECK(
            context.async_mailbox->Post(
                std::move(stale)) ==
            S_OK);
        QIQI_TEST_CHECK(
            PumpThreadMessagesUntil(
                [&] {
                    return
                        context
                            .async_mailbox
                            ->PendingCount() ==
                        0;
                }));
        QIQI_TEST_CHECK(
            !context.accepted &&
            !context.done &&
            !context.operation_state
                .Running());
        QIQI_TEST_CHECK(
            context.baseline_revision ==
            QueryRegistryConfigSequence());
        QIQI_TEST_CHECK(
            current.page_size == 6);
        QiQiConfig visible;
        ReadSettingsFromWindowControls(
            replacement.Get(),
            visible);
        QIQI_TEST_CHECK(
            visible.page_size == 6);
    }

    QiQiConfig closing;
    closing.page_size = 5;
    QIQI_TEST_CHECK(SaveConfig(closing));
    const uint64_t before_close =
        QueryRegistryConfigSequence();
    const ScopedWindow closing_window(
        CreateSettingsWindow(
            ::GetModuleHandleW(nullptr),
            nullptr,
            &closing,
            true));
    QIQI_TEST_CHECK(closing_window);
    const auto& closing_context =
        GetContext(closing_window.Get());
    QIQI_TEST_CHECK(
        ::SendDlgItemMessageW(
            closing_window.Get(),
            kIdComboPageSize,
            CB_SETCURSEL,
            7,
            0) == 7);
    ::SendMessageW(
        closing_window.Get(),
        WM_COMMAND,
        MAKEWPARAM(IDOK, BN_CLICKED),
        0);
    QIQI_TEST_CHECK(
        closing_context
            .operation_state
            .Running());
    QIQI_TEST_CHECK(
        PumpThreadMessagesUntil(
            [&] {
                return
                    closing_context
                            .operation_state
                            .Outcome()
                            .stage ==
                    "persistence";
            }));
    QIQI_TEST_CHECK(::DestroyWindow(
        closing_window.Get()));
    QIQI_TEST_CHECK(
        PumpThreadMessagesUntil(
            [&] {
                return QueryRegistryConfigSequence() >
                    before_close;
            }));
    QiQiConfig persisted;
    QIQI_TEST_CHECK(
        LoadConfigFromRegistry(
            persisted));
    QIQI_TEST_CHECK(
        persisted.page_size == 8);
    QIQI_TEST_CHECK(
        closing.page_size == 5);
}

} // namespace

void RunSettingsSaveTests() {
    TestSaveRetryAndCancel();
    TestBrokerRefreshRecoveryAtSameRevision();
    TestBrokerRefreshErrorPropagation();
    TestExternalConfigSyncWhileSettingsOpen();
    TestPartialExternalRefreshBlocksSaving();
    TestRestoreDefaults();
    TestSettingsFieldMergeMatrix();
    TestSaveWithCacheAheadOfDraft();
    TestPostSaveOperationFeedback();
    TestAsyncSettingsOperationLifecycle();
}

} // namespace qiqi::test
