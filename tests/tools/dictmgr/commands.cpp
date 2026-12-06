// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"

namespace qiqi::dict_manager::tests {

void TestRowSelectionAndActions() {
    ConfigRegistryFixture registry;
    QIQI_TEST_CHECK(SaveFixtureConfig(QiQiConfig{}, registry.Subkey()));
    const auto directory = std::filesystem::temp_directory_path() /
        (L"qiqi_dict_row_actions_" + std::to_wstring(::GetCurrentProcessId()));
    QIQI_TEST_CHECK(std::filesystem::create_directories(directory));
    const auto cleanup = gsl::finally([&]() noexcept {
        DrainQuitMessages();
        SetDirtyDraftFocusDecisionOverrideForTest(std::nullopt);
        SetDeleteConfirmationOverrideForTest(std::nullopt);
        std::error_code error;
        std::filesystem::remove_all(directory, error);
        QIQI_TEST_CHECK_CLEANUP(!error);
    });
    const auto user_dict = directory / L"user_dict.txt";
    const auto phrase_freq = directory / L"phrase_freq.qfreq";
    QIQI_TEST_CHECK(WriteFileAtomically(
        user_dict, codec::AsByteSpan("qwer 行操作甲\nqwet 行操作乙\nqwey 保留丙\n")));
    DictManagerWindow window;
    QIQI_TEST_CHECK(window.Create(::GetModuleHandleW(nullptr), user_dict, phrase_freq));
    const HWND list = Child(window, List);
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 3);
    SetDeleteConfirmationOverrideForTest(true);
    InvokeCommand(window, LanguageEn);
    QIQI_TEST_CHECK(std::filesystem::create_directory(phrase_freq));
    InvokeCommand(window, Reload);
    QIQI_TEST_CHECK(
        ControlText(Child(window, Status)).find(
            L"Reload partially succeeded") != std::wstring::npos);
    QIQI_TEST_CHECK(
        ControlText(Child(window, Status)).find(
            L"HRESULT=0x80004005") != std::wstring::npos);
    QIQI_TEST_CHECK(
        ControlText(
            Child(window, Status))
            .contains(
                L"Reload dictionaries - partial"));
    QIQI_TEST_CHECK(
        ControlText(
            Child(window, Status))
            .contains(
                L"Succeeded operations:"));
    QIQI_TEST_CHECK(
        ControlText(
            Child(window, Status))
            .contains(
                L"Failed operations: 1"));
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 3);
    QIQI_TEST_CHECK(::RemoveDirectoryW(phrase_freq.c_str()));
    InvokeCommand(window, Reload);
    QIQI_TEST_CHECK(
        ControlText(Child(window, Status)).contains(
            L"Reloaded dictionaries and phrase ordering"));
    QIQI_TEST_CHECK(
        ControlText(
            Child(window, Status))
            .contains(
                L"Reload dictionaries - succeeded"));
    const auto checked = [&](int row) {
        LVITEMW item{};
        item.mask = LVIF_STATE;
        item.iItem = row;
        item.stateMask = LVIS_STATEIMAGEMASK;
        QIQI_TEST_CHECK(ListView_GetItem(list, &item));
        return (item.state & LVIS_STATEIMAGEMASK) == INDEXTOSTATEIMAGEMASK(2);
    };
    QIQI_TEST_CHECK(!checked(0) && !checked(1) && !checked(2));
    ClickRowCheck(window, 0);
    ClickRowCheck(window, 1);
    QIQI_TEST_CHECK(checked(0) && checked(1) && !checked(2));
    QIQI_TEST_CHECK(ListView_GetSelectedCount(list) == 2);
    ClickRowCheck(window, 0);
    QIQI_TEST_CHECK(!checked(0) && checked(1));
    InvokeCommand(window, SelectAll);
    QIQI_TEST_CHECK(checked(0) && checked(1) && checked(2));
    ::SendMessageW(list, WM_KEYDOWN, VK_SPACE, 0);
    QIQI_TEST_CHECK(!checked(0) && checked(1) && checked(2));
    ::SendMessageW(list, WM_KEYDOWN, VK_SPACE, 0);
    QIQI_TEST_CHECK(checked(0) && checked(1) && checked(2));
    QIQI_TEST_CHECK(::SetWindowTextW(Child(window, SearchEdit), L"qwey"));
    ::SendMessageW(
        window.Handle(),
        WM_TIMER,
        kSearchFilterTimerId,
        0);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 1 &&
        checked(0));
    QIQI_TEST_CHECK(::SetWindowTextW(Child(window, SearchEdit), L""));
    ::SendMessageW(
        window.Handle(),
        WM_TIMER,
        kSearchFilterTimerId,
        0);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 3 &&
        ListView_GetSelectedCount(list) == 1 &&
        checked(2));
    {
        RECT cell{};
#pragma warning(suppress : 26477) // ListView_GetItemRect expands to a null-pointer check.
        QIQI_TEST_CHECK(ListView_GetItemRect(list, 0, &cell, LVIR_BOUNDS));
        const int x = gsl::narrow_cast<int>(
            static_cast<int64_t>(cell.left) +
            static_cast<int64_t>(
                ListView_GetColumnWidth(
                    list,
                    std::to_underlying(
                        ColumnId::Select))) / 2);
        const int y = gsl::narrow_cast<int>(
            (static_cast<int64_t>(cell.top) +
                static_cast<int64_t>(cell.bottom)) / 2);
        const LPARAM point = MAKELPARAM(x, y);
        ::SendMessageW(list, WM_LBUTTONDOWN, MK_LBUTTON, point);
        QIQI_TEST_CHECK(::GetCapture() == list);
        InvokeCommand(window, Reload);
        QIQI_TEST_CHECK(::GetCapture() != list);
        ::SendMessageW(list, WM_LBUTTONUP, 0, point);
        QIQI_TEST_CHECK(!checked(0));
    }

    ClickRowEdit(window, 0);
    QIQI_TEST_CHECK(::SetWindowTextW(Child(window, EditWordInput), L"行操作改"));
    SetDirtyDraftFocusDecisionOverrideForTest(
        DirtyDraftFocusDecision::KeepDraft);
    ::SetFocus(Child(window, SearchEdit));
    QIQI_TEST_CHECK(
        ::GetFocus() == Child(window, EditCodeInput));
    QIQI_TEST_CHECK(
        ControlText(Child(window, EditWordInput)) == L"行操作改");
    ClickRowDelete(window, 1);
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 3);
    QIQI_TEST_CHECK(ControlText(Child(window, EditWordInput)) == L"行操作改");
    RECT action{}, save{};
#pragma warning(suppress : 26477) // ListView_GetSubItemRect expands to a null-pointer check.
    QIQI_TEST_CHECK(ListView_GetSubItemRect(list, 0, std::to_underlying(ColumnId::Action), LVIR_BOUNDS, &action));
    ::MapWindowPoints(list, nullptr, reinterpret_cast<POINT*>(&action), 2);
    QIQI_TEST_CHECK(::GetWindowRect(Child(window, InlineSave), &save));
    QIQI_TEST_CHECK(save.left >= action.left && save.right <= (action.left + action.right) / 2);
    SetDirtyDraftFocusDecisionOverrideForTest(
        DirtyDraftFocusDecision::Save);
    ::SetFocus(Child(window, SourceCombo));
    QIQI_TEST_CHECK(
        ::GetFocus() == Child(window, SourceCombo));
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 3);
    std::string persisted;
    QIQI_TEST_CHECK(ReadFileToUtf8String(user_dict, persisted) && persisted.find("行操作改") != std::string::npos);

    InvokeCommand(window, NewWord);
    QIQI_TEST_CHECK(::SetWindowTextW(
        Child(window, EditCodeInput), L"abcd"));
    QIQI_TEST_CHECK(::SetWindowTextW(
        Child(window, EditWordInput), L"放弃的筛选草稿"));
    SetDirtyDraftFocusDecisionOverrideForTest(
        DirtyDraftFocusDecision::Discard);
    ::SetFocus(Child(window, SearchEdit));
    QIQI_TEST_CHECK(
        ::GetFocus() == Child(window, SearchEdit));
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 3);
    QIQI_TEST_CHECK(
        (::GetWindowLongPtrW(
            Child(window, EditWordInput),
            GWL_STYLE) &
         WS_VISIBLE) == 0);
    SetDirtyDraftFocusDecisionOverrideForTest(std::nullopt);

    ListView_SetItemState(
        list,
        -1,
        0,
        LVIS_SELECTED |
            LVIS_FOCUSED);
    ClickRowCheck(window, 0);
    ClickRowCheck(window, 1);
    QIQI_TEST_CHECK(ListView_GetSelectedCount(list) == 2 && !checked(2));
    ClickRowDelete(window, 2);
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 2);
    QIQI_TEST_CHECK(ReadFileToUtf8String(user_dict, persisted));
    QIQI_TEST_CHECK(persisted.find("行操作改") != std::string::npos &&
        persisted.find("行操作乙") != std::string::npos && persisted.find("保留丙") == std::string::npos);
    {
        InvokeCommand(window, LanguageEn);
        QIQI_TEST_CHECK(::SetFileAttributesW(user_dict.c_str(), FILE_ATTRIBUTE_READONLY));
        const auto restore = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(::SetFileAttributesW(user_dict.c_str(), FILE_ATTRIBUTE_NORMAL));
        });
        ListView_SetItemState(
            list,
            -1,
            0,
            LVIS_SELECTED |
                LVIS_FOCUSED);
        ClickRowCheck(window, 0);
        ClickRowCheck(window, 1);
        InvokeCommand(window, Delete);
        QIQI_TEST_CHECK(ListView_GetItemCount(list) == 2);
        const auto status = ControlText(Child(window, Status));
        QIQI_TEST_CHECK(status.find(L"Failed: 2") != std::wstring::npos &&
            status.find(L"0x80070005") != std::wstring::npos);
    }
    ListView_SetItemState(
        list,
        -1,
        0,
        LVIS_SELECTED |
            LVIS_FOCUSED);
    ClickRowCheck(window, 0);
    ClickRowCheck(window, 1);
    InvokeCommand(window, Delete, true);
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 0);
    QIQI_TEST_CHECK(ReadFileToUtf8String(user_dict, persisted) && persisted.empty());
}

void ExerciseGuiCommands(const DictManagerWindow& window) {
    SetDeleteConfirmationOverrideForTest(true);
    const auto restore_confirmation =
        gsl::finally([]() noexcept {
            SetDeleteConfirmationOverrideForTest(
                std::nullopt);
        });
    // Type a phrase into EditWordInput -> verify AutoCode fills EditCodeInput with "kwwl"
    InvokeCommand(window, NewWord, true);
    QIQI_TEST_CHECK(::SetWindowTextW(Child(window, EditWordInput), L"中华人民共和国"));
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(EditWordInput), EN_CHANGE), 0);
    QIQI_TEST_CHECK(ControlText(Child(window, EditCodeInput)) == L"kwwl");

    InvokeCommand(window, SaveWord, true);
    QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) >= 1);

    // Select first row, promote phrase frequency, and filter by PhraseFreq source (combo index 4)
    ListView_SetItemState(Child(window, List), 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    InvokeCommand(window, Promote, true);
    ::SendMessageW(Child(window, SourceCombo), CB_SETCURSEL, 4, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(SourceCombo), CBN_SELCHANGE), 0);
    QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 1);

    // Pin entry and verify Pinned source filter (combo index 2).
    ListView_SetItemState(Child(window, List), 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    InvokeCommand(window, Pin, true);
    ::SendMessageW(Child(window, SourceCombo), CB_SETCURSEL, 2, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(SourceCombo), CBN_SELCHANGE), 0);
    QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 1);

    // Query LVN_GETDISPINFOW for all 4 columns
    const HWND list = Child(window, List);
    for (int col = std::to_underlying(ColumnId::Code); col <= std::to_underlying(ColumnId::Rank); ++col) {
        std::array<wchar_t, 256> cell_buf{};
        NMLVDISPINFOW disp{};
        disp.hdr.hwndFrom = list;
        disp.hdr.idFrom = gsl::narrow_cast<UINT_PTR>(std::to_underlying(List));
        disp.hdr.code = LVN_GETDISPINFOW;
        disp.item.mask = LVIF_TEXT;
        disp.item.iItem = 0;
        disp.item.iSubItem = col;
        disp.item.pszText = cell_buf.data();
        disp.item.cchTextMax = gsl::narrow_cast<int>(cell_buf.size());
        ::SendMessageW(window.Handle(), WM_NOTIFY, disp.hdr.idFrom, reinterpret_cast<LPARAM>(&disp));
        QIQI_TEST_CHECK(gsl::at(cell_buf, 0) != L'\0');
    }

    // Exercise filters, menu/toolbar commands, keyboard shortcuts, and display changes.
    const auto search = [&](const wchar_t* query, int count) {
        QIQI_TEST_CHECK(::SetWindowTextW(Child(window, SearchEdit), query));
        ::SendMessageW(
            window.Handle(),
            WM_TIMER,
            kSearchFilterTimerId,
            0);
        QIQI_TEST_CHECK(ListView_GetItemCount(list) == count);
        QIQI_TEST_CHECK(ControlText(Child(window, EditWordInput)) == L"中华人民共和国");
        QIQI_TEST_CHECK(ControlText(Child(window, EditCodeInput)) == L"kwwl");
    };
    search(L" KW ", 1);
    search(L"人民", 1);
    for (const auto language : {LanguageEn, LanguageZh}) {
        InvokeCommand(window, language);
        const wchar_t* title_prefix = language == LanguageEn ? L"Dictionary Manager v" : L"词典管理器 v";
        QIQI_TEST_CHECK(ControlText(window.Handle()).starts_with(title_prefix));
        QIQI_TEST_CHECK(ControlText(Child(window, SearchEdit)) == L"人民");
        QIQI_TEST_CHECK(ListView_GetItemCount(list) == 1);
        QIQI_TEST_CHECK(ControlText(Child(window, SearchLabel)) == (language == LanguageEn ? L"Search" : L"搜索"));
        std::array<wchar_t, 128> cue{};
        QIQI_TEST_CHECK(::SendMessageW(Child(window, SearchEdit), EM_GETCUEBANNER,
            reinterpret_cast<WPARAM>(cue.data()), gsl::narrow_cast<LPARAM>(cue.size())));
        QIQI_TEST_CHECK(std::wstring_view(cue.data()) == (language == LanguageEn
            ? L"Wubi code or word (letters search codes)" : L"五笔编码或词条（纯字母按编码搜索）"));
    }
    search(L"不存在", 0);
    search(L"KW人民", 0);
    search(L"k w", 0);
    search(L"KWWL", 1);
    search(L" \t ", 1);
    search(L"", 1);

    InvokeCommand(window, AutoCode);
    ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    InvokeCommand(window, SelectAll);
    QIQI_TEST_CHECK(ListView_GetSelectedCount(list) == gsl::narrow_cast<UINT>(ListView_GetItemCount(list)));
    DWORD clipboard_error =
        ERROR_SUCCESS;
    bool clipboard_available =
        false;
    {
        const qiqi::test::ScopedTestClipboard
            clipboard(window.Handle());
        clipboard_available =
            clipboard.IsOpen();
        clipboard_error =
            clipboard.Error();
    }
    if (clipboard_available) {
        InvokeCommand(window, Copy, true);
    } else {
        qiqi::test::
            ReportClipboardSetupFailure(
                clipboard_error);
    }
    InvokeCommand(window, Reload, true);
    ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);

    // Keyboard shortcuts on ListView (Ctrl+A, Ctrl+C, VK_DELETE)
    {
        const qiqi::test::ScopedKeyboardState keyboard_guard;
        std::array<BYTE, 256> ctrl_down =
            keyboard_guard.OriginalState();
        gsl::at(ctrl_down, VK_CONTROL) = 0x80;
        QIQI_TEST_CHECK(::SetKeyboardState(ctrl_down.data()));
        ::SendMessageW(list, WM_KEYDOWN, 'A', 0);
        if (clipboard_available) {
            ::SendMessageW(
                list,
                WM_KEYDOWN,
                'C',
                0);
        }
    }

    // Context menu open & cancel
    {
        const UINT_PTR cancel_timer = ::SetTimer(window.Handle(), 9, 15, [](HWND owner, UINT, UINT_PTR id, DWORD) noexcept {
            ::KillTimer(owner, id);
            ::SendMessageW(owner, WM_CANCELMODE, 0, 0);
        });
        QIQI_TEST_CHECK(cancel_timer != 0);
        const auto kill_timer = gsl::finally([&window, cancel_timer]() noexcept {
            ::KillTimer(window.Handle(), cancel_timer);
        });
        ::SendMessageW(window.Handle(), WM_CONTEXTMENU, reinterpret_cast<WPARAM>(list), MAKELPARAM(-1, -1));
    }

    // DPI, theme, and display recovery messages
    RECT wnd_rect{};
    ::GetWindowRect(window.Handle(), &wnd_rect);
    ::SendMessageW(window.Handle(), WM_DPICHANGED, MAKEWPARAM(144, 144), reinterpret_cast<LPARAM>(&wnd_rect));
    ::SendMessageW(window.Handle(), WM_DISPLAYCHANGE, 0, 0);
    ::SendMessageW(window.Handle(), WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
    ::SendMessageW(window.Handle(), WM_THEMECHANGED, 0, 0);

    ::SendMessageW(Child(window, SourceCombo), CB_SETCURSEL, 2, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(SourceCombo), CBN_SELCHANGE), 0);
    ListView_SetItemState(Child(window, List), 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    InvokeCommand(window, Pin); // Unpin when already pinned.
    QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 0);

    // Switch language between EnUs and ZhCn
    InvokeCommand(window, LanguageEn);
    QIQI_TEST_CHECK(MenuText(::GetMenu(window.Handle()), Reload) == L"Reload");
    InvokeCommand(window, LanguageZh);
    QIQI_TEST_CHECK(MenuText(::GetMenu(window.Handle()), Reload) == L"刷新");

    // Clear frequencies, switch back to UserDict (combo index 1), delete entry
    ::SendMessageW(Child(window, SourceCombo), CB_SETCURSEL, 4, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(SourceCombo), CBN_SELCHANGE), 0);
    InvokeCommand(window, ClearFreq);
    QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 0);
    ::SendMessageW(Child(window, SourceCombo), CB_SETCURSEL, 1, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(SourceCombo), CBN_SELCHANGE), 0);
    QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 1);
    ListView_SetItemState(Child(window, List), 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    InvokeCommand(window, Delete, true);
    QIQI_TEST_CHECK(ListView_GetItemCount(Child(window, List)) == 0);

    InvokeCommand(window, Exit);
    DrainQuitMessages();
}

void TestListContextPreservation() {
    ConfigRegistryFixture registry;
    QIQI_TEST_CHECK(
        SaveFixtureConfig(
            QiQiConfig{},
            registry.Subkey()));
    const auto directory =
        std::filesystem::temp_directory_path() /
        (L"qiqi_dict_context_" +
         std::to_wstring(
             ::GetCurrentProcessId()));
    QIQI_TEST_CHECK(
        std::filesystem::create_directories(
            directory));
    const auto cleanup = gsl::finally([&]() noexcept {
        DrainQuitMessages();
        SetDeleteConfirmationOverrideForTest(
            std::nullopt);
        std::error_code error;
        std::filesystem::remove_all(
            directory,
            error);
        QIQI_TEST_CHECK_CLEANUP(!error);
    });
    const auto user = directory / L"user.txt";
    const auto frequency =
        directory / L"frequency.qfreq";
    std::string source;
    for (int index = 0; index < 80; ++index) {
        source +=
            "abcd 上下文词" +
            std::format("{:03}", index) +
            "\n";
    }
    QIQI_TEST_CHECK(
        WriteFileAtomically(
            user,
            codec::AsByteSpan(source)));
    DictManagerWindow window;
    QIQI_TEST_CHECK(
        window.Create(
            ::GetModuleHandleW(nullptr),
            user,
            frequency));
    const HWND list = Child(window, List);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 80);
    const auto text_at = [list](
                             int row,
                             ColumnId column) {
        std::array<wchar_t, 256> text{};
        ListView_GetItemText(
            list,
            row,
            std::to_underlying(column),
            text.data(),
            gsl::narrow_cast<int>(
                text.size()));
        return std::wstring(text.data());
    };
    const auto selected_text = [&]() {
        const int row =
            ListView_GetNextItem(
                list,
                -1,
                LVNI_FOCUSED |
                    LVNI_SELECTED);
        QIQI_TEST_CHECK(row >= 0);
        return text_at(row, ColumnId::Word);
    };

    ListView_EnsureVisible(
        list,
        60,
        FALSE);
    const int top_row =
        std::max(
            0,
            ListView_GetTopIndex(list));
    const int active_row =
        std::min(
            79,
            gsl::narrow_cast<int>(
                gsl::narrow_cast<int64_t>(
                    top_row) +
                int64_t{3}));
    const int neighbor_row =
        gsl::narrow_cast<int>(
            gsl::narrow_cast<int64_t>(
                active_row) +
            int64_t{1});
    ListView_SetItemState(
        list,
        active_row,
        LVIS_SELECTED |
            LVIS_FOCUSED,
        LVIS_SELECTED |
            LVIS_FOCUSED);
    ListView_SetItemState(
        list,
        neighbor_row,
        LVIS_SELECTED,
        LVIS_SELECTED);
    ::SetFocus(list);
    const auto active_word =
        text_at(active_row, ColumnId::Word);
    const auto neighbor_word =
        text_at(neighbor_row, ColumnId::Word);
    const auto top_word =
        text_at(top_row, ColumnId::Word);

    InvokeCommand(window, Reload);
    QIQI_TEST_CHECK(
        ListView_GetSelectedCount(list) == 2);
    QIQI_TEST_CHECK(
        selected_text() == active_word);
    bool neighbor_selected = false;
    for (int row = 0;
         row < ListView_GetItemCount(list);
         ++row) {
        if ((ListView_GetItemState(
                 list,
                 row,
                 LVIS_SELECTED) &
             LVIS_SELECTED) != 0 &&
            text_at(row, ColumnId::Word) ==
                neighbor_word) {
            neighbor_selected = true;
            break;
        }
    }
    QIQI_TEST_CHECK(neighbor_selected);
    QIQI_TEST_CHECK(
        text_at(
            ListView_GetTopIndex(list),
            ColumnId::Word) ==
        top_word);
    QIQI_TEST_CHECK(
        ::GetFocus() == list);

    QIQI_TEST_CHECK(
        ::SetWindowTextW(
            Child(window, SearchEdit),
            active_word.c_str()));
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 80);
    ::SendMessageW(
        window.Handle(),
        WM_TIMER,
        kSearchFilterTimerId,
        0);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 1);
    QIQI_TEST_CHECK(
        selected_text() == active_word);
    QIQI_TEST_CHECK(
        ::SetWindowTextW(
            Child(window, SearchEdit),
            L""));
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 1);
    ::SendMessageW(
        window.Handle(),
        WM_TIMER,
        kSearchFilterTimerId,
        0);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 80);
    QIQI_TEST_CHECK(
        selected_text() == active_word);

    QIQI_TEST_CHECK(
        ::SendMessageW(
            Child(window, SourceCombo),
            CB_SETCURSEL,
            0,
            0) == 0);
    ::SendMessageW(
        window.Handle(),
        WM_COMMAND,
        MAKEWPARAM(
            std::to_underlying(SourceCombo),
            CBN_SELCHANGE),
        0);
    const int all_source_count =
        ListView_GetItemCount(list);
    QIQI_TEST_CHECK(
        all_source_count >= 80);
    InvokeCommand(window, Pin);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) ==
        all_source_count + 1);
    QIQI_TEST_CHECK(
        selected_text() == active_word);
    const auto pinned_source =
        text_at(
            ListView_GetNextItem(
                list,
                -1,
                LVNI_FOCUSED),
            ColumnId::Source);
    QIQI_TEST_CHECK(
        pinned_source == L"手动置顶" ||
        pinned_source == L"Pinned");
    InvokeCommand(window, Pin);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) ==
        all_source_count);
    QIQI_TEST_CHECK(
        selected_text() == active_word);
    const auto unpinned_source =
        text_at(
            ListView_GetNextItem(
                list,
                -1,
                LVNI_FOCUSED),
            ColumnId::Source);
    QIQI_TEST_CHECK(
        unpinned_source == L"用户词库" ||
        unpinned_source == L"User Dict");

    QIQI_TEST_CHECK(
        ::SetWindowTextW(
            Child(window, SearchEdit),
            active_word.c_str()));
    ::SendMessageW(
        window.Handle(),
        WM_TIMER,
        kSearchFilterTimerId,
        0);
    ::SendMessageW(
        list,
        WM_KEYDOWN,
        VK_F2,
        0);
    QIQI_TEST_CHECK(
        ::SetWindowTextW(
            Child(window, EditWordInput),
            L"已修改的上下文词"));
    InvokeCommand(window, SaveWord, true);
    QIQI_TEST_CHECK(
        ControlText(
            Child(window, SearchEdit))
            .empty());
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) == 80);
    QIQI_TEST_CHECK(
        selected_text() ==
        L"已修改的上下文词");
    QIQI_TEST_CHECK(
        ::GetFocus() == list);

    SetDeleteConfirmationOverrideForTest(
        false);
    const int before_delete =
        ListView_GetItemCount(list);
    InvokeCommand(window, Delete);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) ==
        before_delete);
    const auto cancelled =
        ControlText(
            Child(window, Status));
    QIQI_TEST_CHECK(
        cancelled.find(L"取消") !=
            std::wstring::npos ||
        cancelled.find(L"cancelled") !=
            std::wstring::npos);
    SetDeleteConfirmationOverrideForTest(
        true);
    InvokeCommand(window, Delete);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) ==
        before_delete - 1);
    QIQI_TEST_CHECK(
        ListView_GetSelectedCount(list) ==
        1);
    QIQI_TEST_CHECK(
        selected_text() !=
        L"已修改的上下文词");

    const auto selected_before_external =
        selected_text();
    const auto external_top =
        text_at(
            ListView_GetTopIndex(list),
            ColumnId::Word);
    WubiEngine peer;
    peer.SetUserDictPath(user);
    QIQI_TEST_CHECK(
        peer.SynchronizeUserDictionary(
            sync::InputBoundary::NewInput) ==
        S_OK);
    QIQI_TEST_CHECK(
        peer.AddUserEntry(
            L"extx",
            L"外部新增上下文词",
            user));
    ::SendMessageW(
        window.Handle(),
        WM_TIMER,
        kRefreshTimerId,
        0);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(list) ==
        before_delete);
    QIQI_TEST_CHECK(
        selected_text() ==
        selected_before_external);
    QIQI_TEST_CHECK(
        text_at(
            ListView_GetTopIndex(list),
            ColumnId::Word) ==
        external_top);

    std::array<DictRecord, 5> semantic_records{{
        {.source = DictEntrySource::UserDict},
        {.source = DictEntrySource::Pinned},
        {.source = DictEntrySource::Blocked},
        {.source = DictEntrySource::PhraseFreq},
        {.source = DictEntrySource::PrimaryDict},
    }};
    const auto zh =
        FormatDeleteConfirmationText(
            semantic_records,
            UiLanguage::ZhCn);
    const auto en =
        FormatDeleteConfirmationText(
            semantic_records,
            UiLanguage::EnUs);
    QIQI_TEST_CHECK(
        zh.find(L"永久删除") !=
            std::wstring::npos &&
        zh.find(L"取消固定") !=
            std::wstring::npos &&
        zh.find(L"取消屏蔽") !=
            std::wstring::npos &&
        zh.find(L"动态词组排序") !=
            std::wstring::npos &&
        zh.find(L"屏蔽系统词") !=
            std::wstring::npos);
    QIQI_TEST_CHECK(
        en.find(L"user dictionary") !=
            std::wstring::npos &&
        en.find(L"underlying word") !=
            std::wstring::npos &&
        en.find(L"system candidate") !=
            std::wstring::npos &&
        en.find(L"phrase ordering") !=
            std::wstring::npos &&
        en.find(L"dictionary files") !=
            std::wstring::npos);
}

} // namespace qiqi::dict_manager::tests
