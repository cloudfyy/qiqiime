// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "common/support.h"
#include "common/support/dictcodec.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/ui/dpi.h"
#include "common/ui/theme.h"
#include "common/ui/uiutil.h"
#include "ime/engine/dict.h"
#include "tools/settings/internal.h"
#include "tools/settings/window.h"
#include "common/ui/dictui.h"

#include <windows.h>
#include <array>
#include <string>
#include <tuple>
#include <utility>

namespace qiqi::test {

namespace {

void TestSettingsDialogControls() {
    const auto original_theme = detail::ThemeDarkOverrideStorage();
    const auto restore_theme = gsl::finally([original_theme]() noexcept {
        SetThemeDarkOverrideForTest(original_theme);
    });
    QiQiConfig cfg{};
    cfg.primary_dict = PrimaryDict::Haifeng;
    cfg.enable_jidian_extra = false;
    cfg.auto_commit_4code = false;
    cfg.push_commit_5th = false;
    cfg.semicolon_quote_quick_select = false;
    cfg.show_code_hint = false;
    cfg.show_pinyin_hint = true;
    cfg.dynamic_phrase_freq = true;
    cfg.shift_toggle_mode = false;
    cfg.commit_on_english_switch = false;
    cfg.show_status_bar = true;
    cfg.beep_on_empty_4code = false;
    cfg.beep_on_dup_4code = true;
    cfg.clear_on_empty_4code = true;
    cfg.enable_key_sound = true;
    cfg.up_down_page_turn = true;
    cfg.page_size = 7;

    ScopedWindow hwnd(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg));
    QIQI_TEST_CHECK(hwnd.IsValid());

    QiQiConfig read_back{};
    ReadSettingsFromWindowControls(hwnd.Get(), read_back);
    QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::Haifeng);
    QIQI_TEST_CHECK(!::IsWindowEnabled(::GetDlgItem(hwnd.Get(), 104)));
    QIQI_TEST_CHECK(!::IsWindowEnabled(::GetDlgItem(hwnd.Get(), settings_detail::kIdBtnBrowsePrimaryDict)));

    QIQI_TEST_CHECK(!read_back.enable_jidian_extra);
    QIQI_TEST_CHECK(!read_back.auto_commit_4code);
    QIQI_TEST_CHECK(!read_back.push_commit_5th);
    QIQI_TEST_CHECK(!read_back.semicolon_quote_quick_select);
    QIQI_TEST_CHECK(!read_back.show_code_hint);
    QIQI_TEST_CHECK(read_back.show_pinyin_hint);
    QIQI_TEST_CHECK(read_back.dynamic_phrase_freq);
    QIQI_TEST_CHECK(!read_back.shift_toggle_mode);
    QIQI_TEST_CHECK(!read_back.commit_on_english_switch);
    QIQI_TEST_CHECK(read_back.show_status_bar);
    QIQI_TEST_CHECK(!read_back.beep_on_empty_4code);
    QIQI_TEST_CHECK(read_back.beep_on_dup_4code);
    QIQI_TEST_CHECK(read_back.clear_on_empty_4code);
    QIQI_TEST_CHECK(read_back.enable_key_sound);
    QIQI_TEST_CHECK(read_back.up_down_page_turn);
    QIQI_TEST_CHECK(read_back.page_size == 7);

    // Also test BuiltinOnly and Jidian radio states + UiLanguage combobox + Cancel / WM_CLOSE
    cfg.primary_dict = PrimaryDict::BuiltinOnly;
    cfg.ui_language = UiLanguage::EnUs;
    WriteSettingsToWindowControls(hwnd.Get(), cfg);
    QIQI_TEST_CHECK(!::IsWindowEnabled(::GetDlgItem(hwnd.Get(), 104)));
    ReadSettingsFromWindowControls(hwnd.Get(), read_back);
    QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::BuiltinOnly);
    QIQI_TEST_CHECK(read_back.ui_language == UiLanguage::EnUs);

    cfg.primary_dict = PrimaryDict::Jidian;
    cfg.ui_language = UiLanguage::ZhCn;
    WriteSettingsToWindowControls(hwnd.Get(), cfg);
    QIQI_TEST_CHECK(::IsWindowEnabled(::GetDlgItem(hwnd.Get(), 104)));
    // Simulate clicking Haifeng radio (102) -> disables Extra checkbox; clicking Jidian radio (101) -> enables it
    ::CheckRadioButton(hwnd.Get(), 101, 103, 102);
    ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(102, BN_CLICKED), 0);
    QIQI_TEST_CHECK(!::IsWindowEnabled(::GetDlgItem(hwnd.Get(), 104)));
    ::CheckRadioButton(hwnd.Get(), 101, 103, 101);
    ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(101, BN_CLICKED), 0);
    QIQI_TEST_CHECK(::IsWindowEnabled(::GetDlgItem(hwnd.Get(), 104)));
    ReadSettingsFromWindowControls(hwnd.Get(), read_back);
    QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::Jidian);
    QIQI_TEST_CHECK(read_back.ui_language == UiLanguage::ZhCn);

    cfg.ui_language = UiLanguage::Auto;
    WriteSettingsToWindowControls(hwnd.Get(), cfg);
    ReadSettingsFromWindowControls(hwnd.Get(), read_back);
    QIQI_TEST_CHECK(read_back.ui_language == UiLanguage::Auto);

    // Test Custom primary dictionary selection and validation in Settings window
    {
        const auto temp_dir = std::filesystem::temp_directory_path() /
            (L"qiqi_settings_custom_dict_" + std::to_wstring(::GetCurrentProcessId()));
        std::error_code ec;
        std::filesystem::remove_all(temp_dir, ec);
        std::filesystem::create_directories(temp_dir, ec);
        const auto cleanup_dir = gsl::finally([&temp_dir]() noexcept {
            WubiMappedDict::ClearProcessCache();
            std::error_code rm_ec;
            std::filesystem::remove_all(temp_dir, rm_ec);
        });
        const auto valid_dict = temp_dir / L"custom_valid.txt";
        const auto invalid_dict = temp_dir / L"custom_invalid.txt";
        QIQI_TEST_CHECK(WriteFileAtomically(valid_dict, codec::AsByteSpan(std::string_view("aaaa 自定义设置词\n"))));
        QIQI_TEST_CHECK(WriteFileAtomically(invalid_dict, codec::AsByteSpan(std::string_view("# empty\n"))));

        cfg.primary_dict = PrimaryDict::Haifeng;
        cfg.ui_language = UiLanguage::ZhCn;
        WriteSettingsToWindowControls(hwnd.Get(), cfg);

        // Selecting an invalid file shows InvalidPrimaryDict message and retains Haifeng
        WithDismissedMessage(GetUiStrings(UiLanguage::ZhCn).dlg_invalid_primary_dict, [&]() {
            QIQI_TEST_CHECK(SelectCustomPrimaryDictionaryInSettings(hwnd.Get(), invalid_dict));
        });
        ReadSettingsFromWindowControls(hwnd.Get(), read_back);
        QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::Haifeng);
        QIQI_TEST_CHECK(read_back.primary_dict_path.empty());

        // Selecting a valid file switches to PrimaryDict::Custom, updates path, and disables ExtraDict checkbox
        QIQI_TEST_CHECK(SelectCustomPrimaryDictionaryInSettings(hwnd.Get(), valid_dict));
        WaitForSettingsAsyncOperation(hwnd.Get());
        QIQI_TEST_CHECK(::IsWindowEnabled(::GetDlgItem(hwnd.Get(), settings_detail::kIdBtnBrowsePrimaryDict)));
        std::array<wchar_t, 256> custom_title{};
        ::GetWindowTextW(hwnd.Get(), custom_title.data(), gsl::narrow_cast<int>(custom_title.size()));
        QIQI_TEST_CHECK(std::wstring(custom_title.data()) ==
                        std::wstring(GetUiStrings(UiLanguage::ZhCn).dlg_title) + L" *");
        ReadSettingsFromWindowControls(hwnd.Get(), read_back);
        QIQI_TEST_CHECK(read_back.primary_dict == PrimaryDict::Custom);
        QIQI_TEST_CHECK(read_back.primary_dict_path == valid_dict.wstring());
        QIQI_TEST_CHECK(!::IsWindowEnabled(::GetDlgItem(hwnd.Get(), 104)));
        const auto partial_dict = temp_dir / L"custom_partial.txt";
        QIQI_TEST_CHECK(WriteFileAtomically(partial_dict,
            codec::AsByteSpan(std::string_view("bbbb 有效部分\n12345 67890\n"))));
        WithDictionaryConfirmation(IDCANCEL, [&] {
            QIQI_TEST_CHECK(SelectCustomPrimaryDictionaryInSettings(hwnd.Get(), partial_dict));
        });
        WaitForSettingsAsyncOperation(hwnd.Get());
        ReadSettingsFromWindowControls(hwnd.Get(), read_back);
        QIQI_TEST_CHECK(read_back.primary_dict_path == valid_dict.wstring());
        WithDictionaryConfirmation(IDOK, [&] {
            QIQI_TEST_CHECK(SelectCustomPrimaryDictionaryInSettings(hwnd.Get(), partial_dict));
        });
        WaitForSettingsAsyncOperation(hwnd.Get());
        ReadSettingsFromWindowControls(hwnd.Get(), read_back);
        QIQI_TEST_CHECK(read_back.primary_dict_path == partial_dict.wstring());
        WithDictionaryConfirmation(IDCANCEL, [&] {
            ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
        });
        const auto* context = reinterpret_cast<const settings_detail::DialogContext*>(
            ::GetWindowLongPtrW(hwnd.Get(), GWLP_USERDATA));
        QIQI_TEST_CHECK(context && !context->accepted && !context->done);
        {
            const std::wstring subkey = L"Software\\QiQiIME_PartialDictSaveTest_" +
                std::to_wstring(::GetCurrentProcessId());
            const wchar_t* previous_subkey = GetActiveConfigRegistrySubKey();
            SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
            const auto restore_registry = gsl::finally([&]() noexcept {
                SetConfigRegistrySubKeyOverrideForTest(previous_subkey);
                const LSTATUS result = ::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str());
                QIQI_TEST_CHECK(result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND);
            });
            QiQiConfig stored;
            stored.ui_language = UiLanguage::ZhCn;
            QIQI_TEST_CHECK(SaveConfig(stored));
            const auto sequence = QueryRegistryConfigSequence();
            const ScopedWindow save_window(CreateSettingsWindow(
                ::GetModuleHandleW(nullptr), nullptr, &stored, true));
            QiQiConfig edit = stored;
            edit.primary_dict = PrimaryDict::Custom;
            edit.primary_dict_path = partial_dict.wstring();
            WriteSettingsToWindowControls(save_window.Get(), edit);
            WithDictionaryConfirmation(IDCANCEL, [&] {
                ::SendMessageW(save_window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
            });
            QIQI_TEST_CHECK(stored.primary_dict == PrimaryDict::Jidian &&
                QueryRegistryConfigSequence() == sequence);
            WithDictionaryConfirmation(IDOK, [&] {
                ::SendMessageW(save_window.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
            });
            WaitForSettingsAsyncOperation(save_window.Get());
            QIQI_TEST_CHECK(stored.primary_dict == PrimaryDict::Custom &&
                stored.primary_dict_path == partial_dict.wstring());
            QIQI_TEST_CHECK(LoadConfig().primary_dict_path == partial_dict.wstring());
        }
        cfg.primary_dict = PrimaryDict::Jidian;
        cfg.primary_dict_path.clear();
        WriteSettingsToWindowControls(hwnd.Get(), cfg);
        QIQI_TEST_CHECK(!::IsWindowEnabled(::GetDlgItem(hwnd.Get(), settings_detail::kIdBtnBrowsePrimaryDict)));
        QIQI_TEST_CHECK(::IsWindowEnabled(::GetDlgItem(hwnd.Get(), settings_detail::kIdBtnDictManager)));
    }

    // Test WM_CTLCOLORSTATIC brush/text styling on a static control (kIdLblPageSize = 122)
    {
        const HWND lbl = ::GetDlgItem(hwnd.Get(), 122);
        QIQI_TEST_CHECK(lbl != nullptr);
        const ScopedWindowDC lbl_dc(lbl);
        QIQI_TEST_CHECK(::SendMessageW(
                            hwnd.Get(),
                            WM_CTLCOLORSTATIC,
                            reinterpret_cast<WPARAM>(lbl_dc.Get()),
                            reinterpret_cast<LPARAM>(lbl)) != 0);
        const COLORREF tc = ::GetTextColor(lbl_dc.Get());
        QIQI_TEST_CHECK(tc == ResolveDisplayAppearance(GetDisplayPreferences(cfg)).palette.text_primary);
    }

    ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
    ::SendMessageW(hwnd.Get(), WM_CLOSE, 0, 0);
    ::SendMessageW(hwnd.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);

    std::array<wchar_t, 128> title_buf{};
    {
        // Verify English settings dialog title when created with UiLanguage::EnUs
        cfg.ui_language = UiLanguage::EnUs;
        const ScopedWindow hwnd_en(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg));
        QIQI_TEST_CHECK(hwnd_en.IsValid());
        ::GetWindowTextW(hwnd_en.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == L"QiQi Settings");

        // Verify Chinese settings dialog title when created with UiLanguage::ZhCn
        cfg.ui_language = UiLanguage::ZhCn;
        const ScopedWindow hwnd_zh(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg));
        QIQI_TEST_CHECK(hwnd_zh.IsValid());
        ::GetWindowTextW(hwnd_zh.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == L"奇奇五笔设置");

        // Exercise Direct2D Fluent UI card and toggle-switch painting in both Light and Dark themes
        for (const bool dark : {false, true}) {
            SetThemeDarkOverrideForTest(dark);
            ::SendMessageW(hwnd_zh.Get(), WM_THEMECHANGED, 0, 0);
            ::ShowWindow(hwnd_zh.Get(), SW_SHOWNOACTIVATE);
            ::InvalidateRect(hwnd_zh.Get(), nullptr, TRUE);
            ::UpdateWindow(hwnd_zh.Get());
        }
        SetThemeDarkOverrideForTest(original_theme);

        // Verify live UI language switching via kIdComboUiLang (111) CBN_SELCHANGE
        ::SendDlgItemMessageW(hwnd_zh.Get(), 111, CB_SETCURSEL, 2, 0); // EnUs
        ::SendMessageW(hwnd_zh.Get(), WM_COMMAND, MAKEWPARAM(111, CBN_SELCHANGE), 0);
        ::GetWindowTextW(hwnd_zh.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == L"QiQi Settings *");

        ::SendDlgItemMessageW(hwnd_zh.Get(), 111, CB_SETCURSEL, 1, 0); // ZhCn
        ::SendMessageW(hwnd_zh.Get(), WM_COMMAND, MAKEWPARAM(111, CBN_SELCHANGE), 0);
        ::GetWindowTextW(hwnd_zh.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == L"奇奇五笔设置");

        // Test clicking the "About..." button (id=115) and "Shortcuts..." button (id=130) inside SettingsDialog
        ::SetTimer(nullptr, 2, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            ::KillTimer(nullptr, id);
            const HWND about_dlg = FindThreadWindowByClass(kInfoWndClass);
            if (about_dlg) {
                ::SendMessageW(about_dlg, WM_CLOSE, 0, 0);
            }
        });
        ::SendMessageW(hwnd_zh.Get(), WM_COMMAND, MAKEWPARAM(115, BN_CLICKED), 0);

        ::SetTimer(nullptr, 2, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            ::KillTimer(nullptr, id);
            const HWND help_dlg = FindThreadWindowByClass(kInfoWndClass);
            if (help_dlg) {
                ::SendMessageW(help_dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
            }
        });
        ::SendMessageW(hwnd_zh.Get(), WM_COMMAND, MAKEWPARAM(130, BN_CLICKED), 0);

        const ScopedWindow hwnd_null_cfg(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, nullptr));
        QIQI_TEST_CHECK(hwnd_null_cfg.IsValid());
        QIQI_TEST_CHECK(::SendMessageW(hwnd_null_cfg.Get(), WM_GETICON, ICON_SMALL, 0) != 0);
        ::SetTimer(nullptr, 2, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            ::KillTimer(nullptr, id);
            const HWND about_dlg = FindThreadWindowByClass(kInfoWndClass);
            if (about_dlg) {
                ::SendMessageW(about_dlg, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
            }
        });
        ::SendMessageW(hwnd_null_cfg.Get(), WM_COMMAND, MAKEWPARAM(115, BN_CLICKED), 0);
    }

    hwnd.Reset();

    // Test modal ShowSettingsDialog with auto-closing timer (IDOK -> returns true, IDCANCEL -> returns false)
    ::SetTimer(nullptr, 1, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        ::KillTimer(nullptr, id);
        const HWND dlg = FindThreadWindowByClass(kSettingsWndClass);
        if (dlg) {
            ::SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
        }
    });
    QIQI_TEST_CHECK(ShowSettingsDialog(::GetModuleHandleW(nullptr), nullptr, cfg));

    ::SetTimer(nullptr, 1, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        ::KillTimer(nullptr, id);
        const HWND dlg = FindThreadWindowByClass(kSettingsWndClass);
        if (dlg) {
            ::SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
        }
    });
    QIQI_TEST_CHECK(!ShowSettingsDialog(::GetModuleHandleW(nullptr), nullptr, cfg));

    // Verify single-instance Settings behavior:
    // 1) When no Settings window exists, ActivateExistingSettingsWindow returns false.
    // 2) When a Settings window is open (including minimized or with an owned popup),
    //    ActivateExistingSettingsWindow restores/activates it and ShowSettingsDialog returns false
    //    immediately without creating a second Settings window.
    // 3) When the single-instance mutex is already held, ShowSettingsDialog returns false without
    //    opening a duplicate dialog.
    QIQI_TEST_CHECK(!ActivateExistingSettingsWindow());
    {
        const ScopedWindow existing(CreateSettingsWindow(::GetModuleHandleW(nullptr), nullptr, &cfg));
        QIQI_TEST_CHECK(existing.IsValid());
        ::ShowWindow(existing.Get(), SW_MINIMIZE);
        QIQI_TEST_CHECK(::IsIconic(existing.Get()) != FALSE);
        QIQI_TEST_CHECK(ActivateExistingSettingsWindow());
        QIQI_TEST_CHECK(::IsIconic(existing.Get()) == FALSE);

        const ScopedWindow owned_about(
            CreateAboutWindow(::GetModuleHandleW(nullptr), existing.Get(), UiLanguage::ZhCn));
        QIQI_TEST_CHECK(owned_about.IsValid());
        ::ShowWindow(owned_about.Get(), SW_SHOWNOACTIVATE);
        QIQI_TEST_CHECK(ActivateExistingSettingsWindow());
        QIQI_TEST_CHECK(!ShowSettingsDialog(::GetModuleHandleW(nullptr), nullptr, cfg));
    }
    {
        const ScopedKernelHandle held_mutex(
            ::CreateMutexW(nullptr, TRUE, kSettingsSingleInstanceMutexName));
        QIQI_TEST_CHECK(held_mutex.IsValid());
        QIQI_TEST_CHECK(!ShowSettingsDialog(::GetModuleHandleW(nullptr), nullptr, cfg));
    }

    {
        const ScopedKernelHandle conflicting_event(
            ::CreateEventW(nullptr, TRUE, FALSE, kSettingsSingleInstanceMutexName));
        QIQI_TEST_CHECK(conflicting_event.IsValid());
        QIQI_TEST_CHECK(!ShowSettingsDialog(::GetModuleHandleW(nullptr), nullptr, cfg));
        QIQI_TEST_CHECK(!FindThreadWindowByClass(kSettingsWndClass));
    }

    // Verify About dialog creation, painting, title localization, child controls, icon, and modal ShowAboutDialog
    for (const auto language : {UiLanguage::ZhCn, UiLanguage::EnUs}) {
        const auto& strings = GetUiStrings(language);
        QIQI_TEST_CHECK(std::wstring_view(strings.about_app_name) == L"QiQi");
        QIQI_TEST_CHECK(!std::wstring_view(strings.about_license_info).contains(L"IME"));
    }
    QIQI_TEST_CHECK(std::wstring(kGitHubRepoUrl) == L"https://github.com/cloudfyy/qiqiime");
    QIQI_TEST_CHECK(std::wstring(kZhCnStrings.about_license_info).find(L"cloudfyy") != std::wstring::npos);
    QIQI_TEST_CHECK(std::wstring(kEnUsStrings.about_license_info).find(L"cloudfyy") != std::wstring::npos);
    QIQI_TEST_CHECK(std::wstring(kZhCnStrings.about_license_info).find(L"GPL-3.0-or-later") != std::wstring::npos);
    QIQI_TEST_CHECK(std::wstring(kEnUsStrings.about_license_info).find(L"GPL-3.0-or-later") != std::wstring::npos);
    QIQI_TEST_CHECK(std::wstring(kZhCnStrings.about_license_info).find(L"Apache License 2.0") != std::wstring::npos);
    QIQI_TEST_CHECK(std::wstring(kZhCnStrings.about_license_info).find(L"BSD 3-Clause License") != std::wstring::npos);
    for (const std::wstring_view component :
         {
             L"rime-wubi86-jidian",
             L"Hanzi Writer Data",
             L"Arphic Public License",
             L"Microsoft GSL",
             L"nlohmann/json",
             L"miniz",
             L"FTXUI",
         }) {
        QIQI_TEST_CHECK(
            std::wstring_view(
                kZhCnStrings
                    .about_license_info)
                .contains(component));
        QIQI_TEST_CHECK(
            std::wstring_view(
                kEnUsStrings
                    .about_license_info)
                .contains(component));
    }
    QIQI_TEST_CHECK(
        !std::wstring_view(
             kZhCnStrings
                 .about_license_info)
             .contains(L"licenses/"));
    QIQI_TEST_CHECK(
        !std::wstring_view(
             kEnUsStrings
                 .about_license_info)
             .contains(L"licenses/"));

    {
        const ScopedWindow about_zh(CreateAboutWindow(::GetModuleHandleW(nullptr), nullptr, UiLanguage::ZhCn));
        QIQI_TEST_CHECK(about_zh.IsValid());
        const LRESULT small_icon = ::SendMessageW(about_zh.Get(), WM_GETICON, ICON_SMALL, 0);
        const LRESULT big_icon = ::SendMessageW(about_zh.Get(), WM_GETICON, ICON_BIG, 0);
        QIQI_TEST_CHECK(small_icon != 0 && big_icon != 0 && small_icon != big_icon);
        ::GetWindowTextW(about_zh.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == L"关于 QiQi");
        std::array<wchar_t, 64> btn_buf{};
        ::GetDlgItemTextW(about_zh.Get(), 201, btn_buf.data(), gsl::narrow_cast<int>(btn_buf.size()));
        QIQI_TEST_CHECK(std::wstring(btn_buf.data()) == L"访问 GitHub");
        ::GetDlgItemTextW(about_zh.Get(), IDOK, btn_buf.data(), gsl::narrow_cast<int>(btn_buf.size()));
        QIQI_TEST_CHECK(std::wstring(btn_buf.data()) == L"确定");
        ::ShowWindow(about_zh.Get(), SW_SHOWNOACTIVATE);
        ::InvalidateRect(about_zh.Get(), nullptr, TRUE);
        ::UpdateWindow(about_zh.Get());
        ::SendMessageW(about_zh.Get(), WM_CLOSE, 0, 0);

        const ScopedWindow about_en(CreateAboutWindow(::GetModuleHandleW(nullptr), about_zh.Get(), UiLanguage::EnUs));
        QIQI_TEST_CHECK(about_en.IsValid());
        ::GetWindowTextW(about_en.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == L"About QiQi");
        ::GetDlgItemTextW(about_en.Get(), 201, btn_buf.data(), gsl::narrow_cast<int>(btn_buf.size()));
        QIQI_TEST_CHECK(std::wstring(btn_buf.data()) == L"Visit GitHub");
        ::GetDlgItemTextW(about_en.Get(), IDOK, btn_buf.data(), gsl::narrow_cast<int>(btn_buf.size()));
        QIQI_TEST_CHECK(std::wstring(btn_buf.data()) == L"OK");
        ::ShowWindow(about_en.Get(), SW_SHOWNOACTIVATE);
        ::InvalidateRect(about_en.Get(), nullptr, TRUE);
        ::UpdateWindow(about_en.Get());
        ::SendMessageW(about_en.Get(), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
    }

    ::SetTimer(nullptr, 2, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        ::KillTimer(nullptr, id);
        const HWND dlg = FindThreadWindowByClass(kInfoWndClass);
        if (dlg) {
            ::SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
        }
    });
    QIQI_TEST_CHECK(ShowAboutDialog(::GetModuleHandleW(nullptr), nullptr, UiLanguage::ZhCn));

    // Verify Help / Shortcuts dialog creation, painting, live language switch, and modal ShowHelpDialog
    {
        const ScopedWindow help_zh(CreateHelpWindow(::GetModuleHandleW(nullptr), nullptr, UiLanguage::ZhCn));
        QIQI_TEST_CHECK(help_zh.IsValid());
        ::GetWindowTextW(help_zh.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == kZhCnStrings.help_title);
        QIQI_TEST_CHECK(::GetDlgItem(help_zh.Get(), 201) == nullptr);
        std::array<wchar_t, 64> btn_buf{};
        ::GetDlgItemTextW(help_zh.Get(), IDOK, btn_buf.data(), gsl::narrow_cast<int>(btn_buf.size()));
        QIQI_TEST_CHECK(std::wstring(btn_buf.data()) == L"确定");
        ::ShowWindow(help_zh.Get(), SW_SHOWNOACTIVATE);
        ::InvalidateRect(help_zh.Get(), nullptr, TRUE);
        ::UpdateWindow(help_zh.Get());

        ::SendMessageW(help_zh.Get(), kSettingsLanguageChangedMessage, static_cast<WPARAM>(UiLanguage::EnUs), 0);
        ::GetWindowTextW(help_zh.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == kEnUsStrings.help_title);

        const ScopedWindow help_en(CreateHelpWindow(::GetModuleHandleW(nullptr), help_zh.Get(), UiLanguage::EnUs));
        QIQI_TEST_CHECK(help_en.IsValid());
        ::GetWindowTextW(help_en.Get(), title_buf.data(), gsl::narrow_cast<int>(title_buf.size()));
        QIQI_TEST_CHECK(std::wstring(title_buf.data()) == kEnUsStrings.help_title);
    }
    ::SetTimer(nullptr, 2, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        ::KillTimer(nullptr, id);
        const HWND dlg = FindThreadWindowByClass(kInfoWndClass);
        if (dlg) {
            ::SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
        }
    });
    QIQI_TEST_CHECK(ShowHelpDialog(::GetModuleHandleW(nullptr), nullptr, UiLanguage::ZhCn));
}

} // namespace

void RunSettingsInteractionTests() {
    TestSettingsDialogControls();
}

} // namespace qiqi::test
