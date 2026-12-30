// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/test.h"
#include "ime/svc/flowfixture.h"
#include "ime/ui/automation.h"

namespace qiqi::test::service_cases {

namespace {

void TestDeferredEmojiEditing(QiQiTextService& service) {
    const TsfTestCaseTrace trace(__func__);
    const auto queue = std::make_shared<MockEditSessionQueue>();
    const auto context = MakeComObject<MockTfContext>(queue);
    context->return_selection_range_ = true;
    const auto toggle = [&](bool expected) {
        BOOL eaten = FALSE;
        QIQI_TEST_CHECK(service.OnPreservedKey(context.Get(), kGuidPreservedKeyOpenEmoji, &eaten) == S_OK &&
            (eaten != FALSE) == expected);
    };
    const auto press = [&](UINT key) {
        BOOL eaten = FALSE;
        QIQI_TEST_CHECK(service.OnKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
    };

    // Closing and reopening keeps the context, but invalidates the old caret request.
    toggle(true);
    QIQI_TEST_CHECK(queue->PendingCount() == 1);
    press(VK_ESCAPE);
    toggle(true);
    QIQI_TEST_CHECK(queue->PendingCount() == 2);
    QIQI_TEST_CHECK(queue->RunNext() == E_ABORT &&
        context->range_->clone_calls_ == 0 && context->view_->get_text_ext_calls_ == 0);
    QIQI_TEST_CHECK(queue->RunNext() == S_OK && queue->PendingCount() == 0 &&
        context->range_->clone_calls_ == 1 && context->view_->get_text_ext_calls_ == 1 &&
        !context->range_->collapsed_anchor_);

    press(VK_RETURN);
    QIQI_TEST_CHECK(queue->PendingCount() == 1 && context->range_->text_.empty());
    QIQI_TEST_CHECK(service.OnSetFocus(FALSE) == S_OK);
    QIQI_TEST_CHECK(queue->RunNext() == S_OK && context->insert_at_selection_calls_ == 0);
    press(VK_RETURN);
    QIQI_TEST_CHECK(queue->PendingCount() == 1 && context->range_->text_.empty());
    press(VK_ESCAPE);
    context->SetDeferredEditSessions(false);
    press('D');
    toggle(false);
    const auto composition = context->last_composition_;
    QIQI_TEST_CHECK(composition && !composition->ended_ && context->range_->text_ == L"d");
    const auto insertions = context->insert_at_selection_calls_;
    QIQI_TEST_CHECK(queue->RunNext() == E_ABORT && queue->PendingCount() == 0);
    QIQI_TEST_CHECK(context->insert_at_selection_calls_ == insertions &&
        !composition->ended_ && context->range_->text_ == L"d");
    press(VK_ESCAPE);
}

} // namespace

void TestEmojiSessionRouting() {
    const TsfTestCaseTrace trace(__func__);
    const ServiceFlowTestFixture fixture;
    const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
    const auto manager = MakeComObject<MockTfThreadMgr>();
    const auto source_document = MakeComObject<MockTfDocumentMgr>();
    const auto context = source_document->CreateTestContext();
    QIQI_TEST_CHECK(source_document->Push(context.Get()) == S_OK);
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    const auto deactivate = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(service->Deactivate() == S_OK);
    });
    BOOL eaten = TRUE;
    QIQI_TEST_CHECK(service->OnPreservedKey(context.Get(), kGuidPreservedKeyOpenEmoji, &eaten) == S_OK && !eaten);
    auto config = LoadConfig();
    config.enable_emoji = true;
    config.emoji_hotkey_enabled = true;
    config.ui_language = UiLanguage::EnUs;
    config.candidate_layout = CandidateLayout::Vertical;
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
    const auto loaded = service->emoji_catalog_load_;
    QIQI_TEST_CHECK(loaded && PumpThreadMessagesUntil([&] {
        return loaded->result.load(std::memory_order_acquire) != E_PENDING;
    }));
    QIQI_TEST_CHECK(loaded->result.load(std::memory_order_acquire) == S_OK);
    QIQI_TEST_CHECK(service->EmojiHotkeyRegistered());
    const auto& shortcut = manager->preserved_keys_.back();
    QIQI_TEST_CHECK(IsEqualGUID(shortcut.guid, kGuidPreservedKeyOpenEmoji) &&
        shortcut.key.uVKey == VK_OEM_PERIOD &&
        shortcut.key.uModifiers == (TF_MOD_CONTROL | TF_MOD_LALT | TF_MOD_SHIFT));
    {
        ScopedKeyboardState keyboard;
        auto altgr = keyboard.CleanState();
        gsl::at(altgr, VK_RMENU) = 0x80;
        QIQI_TEST_CHECK(::SetKeyboardState(altgr.data()));
        QIQI_TEST_CHECK(service->OnPreservedKey(context.Get(), kGuidPreservedKeyOpenEmoji, &eaten) == S_OK &&
            !eaten && !service->emoji_session_);
    }
    QIQI_TEST_CHECK(service->OnPreservedKey(context.Get(), kGuidPreservedKeyOpenEmoji, &eaten) == S_OK && eaten);
    service->CloseEmojiSession();
    constexpr RECT emoji_toolbar_button{100, 120, 136, 156};
    QIQI_TEST_CHECK(
        service->OpenEmojiPicker(context.Get(), emoji_toolbar_button) &&
        service->emoji_session_);
    auto& ui = *service->emoji_ui_.Get();
    ui.MoveWindowTo(emoji_toolbar_button);
    const auto search_text_contains = [](const CandidatePaintItem& item, std::wstring_view expected) {
        auto text = item.text;
        std::erase(text, L'\n');
        return text.contains(expected);
    };
    auto paint_items = ui.PaintItemsForTest();
    QIQI_TEST_CHECK(paint_items.size() >= 3 + ui.kEmojiTabsForTest() + 1);
    const auto search_box = std::ranges::find_if(
        paint_items, [](const CandidatePaintItem& item) { return item.boxed; });
    const auto close_button = std::ranges::find_if(
        paint_items, [](const CandidatePaintItem& item) { return item.text == L"\u00D7"; });
    const auto title_bar = std::ranges::find_if(
        paint_items, [](const CandidatePaintItem& item) {
            return item.text ==
                L"Search emoji and symbols";
        });
    const auto active_tab = std::ranges::find_if(
        paint_items, [](const CandidatePaintItem& item) {
            return item.selected &&
                item.selection_style == CandidatePaintItem::SelectionStyle::Underline;
        });
    QIQI_TEST_CHECK(search_box != paint_items.end() &&
        search_text_contains(*search_box, L"search emoji and symbols"));
    if (!ui.Appearance().high_contrast) {
        const auto color = search_box->text_color_override;
        QIQI_TEST_CHECK(color && GetRValue(*color) == GetGValue(*color) &&
            GetGValue(*color) == GetBValue(*color));
    }
    QIQI_TEST_CHECK(close_button != paint_items.end());
    QIQI_TEST_CHECK(title_bar != paint_items.end());
    QIQI_TEST_CHECK(active_tab != paint_items.end());
    const auto selected_emoji = std::ranges::find_if(
        paint_items, [](const CandidatePaintItem& item) {
            return item.selected &&
                item.selection_style == CandidatePaintItem::SelectionStyle::Outline;
        });
    QIQI_TEST_CHECK(selected_emoji != paint_items.end());
    QIQI_TEST_CHECK(selected_emoji->selection_style ==
        CandidatePaintItem::SelectionStyle::Outline);
    BOOL shown = FALSE;
    QIQI_TEST_CHECK(ui.IsShown(&shown) == S_OK && shown);
    const auto category = [&ui] {
        return candidate_cases::ReadAutomationString(&ui, UIA_ItemStatusPropertyId);
    };
    unsigned category_changes = 0;
    ui.SetAccessibilityPropertyObserverForTest([&](PROPERTYID property) noexcept {
        if (property == UIA_ItemStatusPropertyId) ++category_changes;
    });
    const auto clear_observer = gsl::finally([&ui]() noexcept {
        ui.SetAccessibilityPropertyObserverForTest({});
    });
    QIQI_TEST_CHECK(category() == L"All emoji and symbols");
    const RECT first_tab = active_tab->rect;
    const RECT title_rect = title_bar->rect;
    const RECT close_rect = close_button->rect;
    const auto click = [&ui](RECT rect) {
        ::SendMessageW(ui.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON,
            MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2));
    };
    const RECT first_emoji = ui.CandidateRect(0);
    const RECT second_emoji = ui.CandidateRect(1);
    QIQI_TEST_CHECK(first_emoji.left == second_emoji.left &&
        second_emoji.top > first_emoji.top);
    QIQI_TEST_CHECK(service->emoji_session_->Query().empty() &&
        (::GetWindowLongPtrW(ui.WindowHandle(), GWL_STYLE) & WS_VSCROLL) != 0 &&
        ui.ContentHeight() > ui.CurrentHeight() &&
        ui.CandidateRect(1).bottom <= ui.CurrentHeight());
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_DOWN, 0, &eaten) == S_OK && eaten &&
        service->emoji_session_->SelectedInPage() == 1);
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_UP, 0, &eaten) == S_OK && eaten &&
        service->emoji_session_->SelectedInPage() == 0);
    ::SendMessageW(ui.WindowHandle(), WM_VSCROLL, SB_PAGEDOWN, 0);
    QIQI_TEST_CHECK(ui.ScrollOffset() > 0);
    manager->focused_document_ = source_document;
    click(search_box->rect);
    QIQI_TEST_CHECK(context->range_->text_.empty());
    size_t scrolled_index = EmojiSession::kPageSize;
    for (; scrolled_index < service->emoji_session_->Results().size(); ++scrolled_index) {
        const RECT cell = ui.CandidateRect(scrolled_index);
        if (cell.top >= first_tab.bottom && cell.bottom <= ui.CurrentHeight()) break;
    }
    QIQI_TEST_CHECK(scrolled_index < service->emoji_session_->Results().size());
    const auto insertions_before_failure = context->insert_at_selection_calls_;
    manager->thread_has_focus_ = FALSE;
    QIQI_TEST_CHECK(ui.Finalize() == S_FALSE);
    manager->thread_has_focus_ = TRUE;
    manager->focused_document_.Reset();
    QIQI_TEST_CHECK(ui.Finalize() == E_NOTIMPL);
    manager->focused_document_ = source_document;
    source_document->get_top_result = TS_E_NOLAYOUT;
    QIQI_TEST_CHECK(ui.Finalize() == TS_E_NOLAYOUT);
    source_document->get_top_result = S_OK;
    QIQI_TEST_CHECK(service->emoji_session_ && context->range_->text_.empty() &&
        context->insert_at_selection_calls_ == insertions_before_failure);
    const std::wstring scrolled_selection = service->emoji_session_->AtResult(scrolled_index).sequence;
    click(ui.CandidateRect(scrolled_index));
    QIQI_TEST_CHECK(context->range_->text_ == scrolled_selection &&
        service->emoji_session_ && ui.ScrollOffset() > 0 && ::IsWindowVisible(ui.WindowHandle()));
    const int scrolled_offset = ui.ScrollOffset();
    manager->thread_has_focus_ = FALSE;
    QIQI_TEST_CHECK(service->OnSetFocus(FALSE) == S_OK &&
        service->emoji_session_ && ui.ScrollOffset() == scrolled_offset && ::IsWindowVisible(ui.WindowHandle()));
    manager->thread_has_focus_ = TRUE;
    context->range_->text_.clear();

    ::SendMessageW(
        ui.WindowHandle(),
        WM_MOUSEMOVE,
        0,
        MAKELPARAM(
            (first_tab.left + first_tab.right) / 2,
            (first_tab.top + first_tab.bottom) / 2));
    QIQI_TEST_CHECK(!ui.ActiveEmojiTooltipTextForTest().empty());
    ::SendMessageW(ui.WindowHandle(), WM_MOUSELEAVE, 0, 0);
    QIQI_TEST_CHECK(ui.ActiveEmojiTooltipTextForTest().empty());
    const auto symbol_tab = std::ranges::find_if(
        paint_items,
        [](const CandidatePaintItem& item) {
            return item.text == L"\u03A9";
        });
    QIQI_TEST_CHECK(symbol_tab != paint_items.end());
    ::SendMessageW(
        ui.WindowHandle(),
        WM_LBUTTONDOWN,
        MK_LBUTTON,
        MAKELPARAM(
            (symbol_tab->rect.left +
                symbol_tab->rect.right) /
                2,
            (symbol_tab->rect.top +
                symbol_tab->rect.bottom) /
                2));
    QIQI_TEST_CHECK(
        service->emoji_session_->Group() ==
            EmojiGroup::InputSymbols &&
        service->emoji_session_->Results().size() ==
            191);
    QIQI_TEST_CHECK(category() == L"Input symbols" && category_changes == 1);
    QIQI_TEST_CHECK(
        service->OnKeyDown(
            context.Get(), VK_RETURN, 0, &eaten) ==
            S_OK &&
        eaten &&
        service->emoji_session_ &&
        context->range_->text_ ==
            L"\u2014");
    QIQI_TEST_CHECK(category_changes == 1);
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_TAB, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(category() == L"All emoji and symbols" && category_changes == 2);
    context->range_->text_.clear();
    service->CloseEmojiSession();
    config.candidate_layout = CandidateLayout::Horizontal;
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
    QIQI_TEST_CHECK(
        service->OpenEmojiPicker(
            context.Get(),
            emoji_toolbar_button) &&
        service->emoji_session_);
    ui.MoveWindowTo(emoji_toolbar_button);
    const RECT close_hit_rect =
        ui.EmojiCloseRectForTest();
    paint_items = ui.PaintItemsForTest();
    const auto current_close_button =
        std::ranges::find_if(
            paint_items,
            [&close_hit_rect](const CandidatePaintItem& item) {
                return item.text == L"\u00D7" &&
                    ::EqualRect(
                        &item.rect, &close_hit_rect);
            });
    QIQI_TEST_CHECK(
        current_close_button !=
        paint_items.end());
    POINT title_point{
        (title_rect.left + title_rect.right) / 2,
        (title_rect.top + title_rect.bottom) / 2,
    };
    ::ClientToScreen(ui.WindowHandle(), &title_point);
    QIQI_TEST_CHECK(::SendMessageW(
        ui.WindowHandle(), WM_NCHITTEST, 0, MAKELPARAM(title_point.x, title_point.y)) ==
        HTCAPTION);
    POINT close_point{
        (current_close_button->rect.left +
            current_close_button->rect.right) /
            2,
        (current_close_button->rect.top +
            current_close_button->rect.bottom) /
            2,
    };
    ::ClientToScreen(ui.WindowHandle(), &close_point);
    QIQI_TEST_CHECK(::SendMessageW(
        ui.WindowHandle(), WM_NCHITTEST, 0, MAKELPARAM(close_point.x, close_point.y)) ==
        HTCLIENT);
    close_point = {
        (close_hit_rect.left +
            close_hit_rect.right) /
            2,
        (close_hit_rect.top +
            close_hit_rect.bottom) /
            2,
    };
    QIQI_TEST_CHECK(
        ::PtInRect(&close_hit_rect, close_point));
    manager->thread_has_focus_ = FALSE;
    QIQI_TEST_CHECK(service->OnSetFocus(FALSE) == S_OK && ::IsWindowVisible(ui.WindowHandle()));
    ::SendMessageW(
        ui.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON,
        MAKELPARAM(close_point.x, close_point.y));
    QIQI_TEST_CHECK(!service->emoji_session_);
    manager->thread_has_focus_ = TRUE;
    QIQI_TEST_CHECK(service->OnPreservedKey(
        context.Get(), kGuidPreservedKeyOpenEmoji, &eaten) == S_OK && eaten);
    ui.MoveWindowTo(emoji_toolbar_button);
    ::SendMessageW(ui.WindowHandle(), WM_ENTERSIZEMOVE, 0, 0);
    constexpr POINT dragged_position{200, 200};
    QIQI_TEST_CHECK(::SetWindowPos(
        ui.WindowHandle(),
        nullptr,
        dragged_position.x,
        dragged_position.y,
        0,
        0,
        SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE));
    ::SendMessageW(
        ui.WindowHandle(),
        WM_MOVE,
        0,
        MAKELPARAM(dragged_position.x, dragged_position.y));
    ::SendMessageW(ui.WindowHandle(), WM_EXITSIZEMOVE, 0, 0);
    const POINT pinned_position = ui.PositionForTest();
    QIQI_TEST_CHECK(
        pinned_position.x == dragged_position.x &&
        pinned_position.y == dragged_position.y);
    const RECT first = ui.CandidateRect(0);
    const RECT sixth = ui.CandidateRect(5);
    const RECT seventh = ui.CandidateRect(6);
    QIQI_TEST_CHECK(first.right > first.left && first.top == sixth.top &&
        sixth.left > first.left && seventh.left == first.left && seventh.top > first.top);
    QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), 'W', 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(service->emoji_session_->Query().empty());
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'A', 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(
        service->emoji_session_->Results().size() >
        EmojiSession::kPageSize);
    UINT result_count = 0;
    ComPtr<ITfCandidateListUIElement> full_results;
    QIQI_TEST_CHECK(
        manager->last_ui_element_.As(&full_results) == S_OK &&
        full_results &&
        full_results->GetCount(&result_count) == S_OK &&
        result_count == service->emoji_session_->Results().size());
    QIQI_TEST_CHECK(
        (::GetWindowLongPtrW(ui.WindowHandle(), GWL_STYLE) &
         WS_VSCROLL) != 0 &&
        ui.ContentHeight() > ui.CurrentHeight());
    const POINT moved = ui.PositionForTest();
    QIQI_TEST_CHECK(
        moved.x == pinned_position.x &&
        moved.y == pinned_position.y);
    ::SendMessageW(
        ui.WindowHandle(),
        WM_VSCROLL,
        SB_PAGEDOWN,
        0);
    QIQI_TEST_CHECK(ui.ScrollOffset() > 0);
    paint_items = ui.PaintItemsForTest();
    const auto fixed_title = std::ranges::find_if(
        paint_items, [](const CandidatePaintItem& item) {
            return item.text ==
                L"Search emoji and symbols";
        });
    const RECT fixed_close_rect =
        ui.EmojiCloseRectForTest();
    const auto fixed_close = std::ranges::find_if(
        paint_items, [&fixed_close_rect](
            const CandidatePaintItem& item) {
            return item.text == L"\u00D7" &&
                ::EqualRect(
                    &item.rect,
                    &fixed_close_rect);
        });
    QIQI_TEST_CHECK(
        fixed_title != paint_items.end() &&
        fixed_close != paint_items.end() &&
        fixed_title->rect.top == title_rect.top &&
        fixed_title->rect.bottom == title_rect.bottom &&
        fixed_close_rect.top == close_rect.top &&
        fixed_close_rect.bottom == close_rect.bottom);
    QIQI_TEST_CHECK(
        service->OnKeyDown(context.Get(), VK_BACK, 0, &eaten) ==
            S_OK &&
        eaten &&
        service->emoji_session_->Query().empty());
    for (const auto letter : std::string_view("WOMAN TECHNOLOGIST")) {
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), static_cast<WPARAM>(letter), 0, &eaten) == S_OK && eaten);
    }
    paint_items = ui.PaintItemsForTest();
    const auto updated_search_box = std::ranges::find_if(
        paint_items, [](const CandidatePaintItem& item) { return item.boxed; });
    QIQI_TEST_CHECK(updated_search_box != paint_items.end() &&
        search_text_contains(*updated_search_box, L"woman technologist") &&
        !updated_search_box->text_color_override &&
        updated_search_box->color_role == SkinColor::CodeText);
    QIQI_TEST_CHECK(service->emoji_session_->Query() == L"woman technologist" &&
        !service->engine_.IsComposing() && !service->composition_lifecycle_.Composition() &&
        context->range_->text_.empty());
    {
        ComPtr<ITfIntegratableCandidateListUIElement> integrated;
        QIQI_TEST_CHECK(manager->last_ui_element_.As(&integrated) == S_OK && integrated);
        QIQI_TEST_CHECK(integrated->FinalizeExactCompositionString() == S_FALSE &&
            context->range_->text_.empty());
    }
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_RETURN, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(service->emoji_session_ && context->range_->text_ == L"\U0001F469\u200D\U0001F4BB" &&
        !service->engine_.IsComposing() && !service->composition_lifecycle_.Composition());
    const auto before_focus_loss = context->insert_at_selection_calls_;
    ComPtr<ITfCandidateListUIElementBehavior> candidates;
    QIQI_TEST_CHECK(manager->last_ui_element_.As(&candidates) == S_OK && candidates);
    manager->thread_has_focus_ = FALSE;
    QIQI_TEST_CHECK(service->OnSetFocus(FALSE) == S_OK);
    QIQI_TEST_CHECK(service->emoji_session_->Query() == L"woman technologist" &&
        ::IsWindowVisible(ui.WindowHandle()) && candidates->Finalize() == S_FALSE &&
        context->insert_at_selection_calls_ == before_focus_loss);

    const auto document = MakeComObject<MockTfDocumentMgr>();
    const auto focused = document->CreateTestContext();
    QIQI_TEST_CHECK(document->Push(focused.Get()) == S_OK);
    manager->focused_document_ = document;
    manager->thread_has_focus_ = TRUE;
    QIQI_TEST_CHECK(service->OnSetFocus(document.Get(), source_document.Get()) == S_OK);
    focused->status_read_only_ = true;
    QIQI_TEST_CHECK(candidates->Finalize() == E_ACCESSDENIED && focused->range_->text_.empty());
    focused->status_read_only_ = false;
    constexpr std::wstring_view emoji = L"\U0001F469\u200D\U0001F4BB";
    constexpr std::wstring_view next_emoji = L"\U0001F602";
    {
        // Model a text store that inserts successfully but leaves the selection unchanged.
        std::wstring text = L"left|right";
        size_t caret = 4;
        size_t inserted_end = caret;
        focused->insert_observer_ = [&](TfEditCookie, DWORD, const WCHAR* input, LONG length, ITfRange**) {
            QIQI_TEST_CHECK(input && length > 0);
            const size_t units = gsl::narrow_cast<size_t>(length);
            text.insert(caret, input, units);
            inserted_end = caret + units;
            focused->range_->collapsed_anchor_.reset();
        };
        focused->selection_observer_ = [&](TfEditCookie, ULONG count, const TF_SELECTION* selection) {
            QIQI_TEST_CHECK(count == 1 && selection && selection->range == focused->range_.Get() &&
                focused->range_->collapsed_anchor_ == TF_ANCHOR_END);
            caret = inserted_end;
        };
        const auto clear_caret_observers = gsl::finally([&]() noexcept {
            focused->insert_observer_ = {};
            focused->selection_observer_ = {};
        });
        QIQI_TEST_CHECK(candidates->Finalize() == S_OK &&
            focused->range_->text_ == emoji && caret == 4 + emoji.size() &&
            context->insert_at_selection_calls_ == before_focus_loss &&
            service->emoji_session_ && ::IsWindowVisible(ui.WindowHandle()));
        QIQI_TEST_CHECK(service->CommitEmojiSelection(next_emoji, focused.Get()) == S_OK &&
            focused->insert_at_selection_calls_ == 2 && focused->set_selection_calls_ == 2 &&
            text == L"left\U0001F469\u200D\U0001F4BB\U0001F602|right" &&
            caret == 4 + emoji.size() + next_emoji.size() &&
            service->emoji_session_);
    }
    QIQI_TEST_CHECK(service->OnKeyDown(focused.Get(), VK_ESCAPE, 0, &eaten) == S_OK && eaten &&
        !service->emoji_session_ && !::IsWindowVisible(ui.WindowHandle()));

    TestDeferredEmojiEditing(*service.Get());
    service->config_.emoji_hotkey_enabled = false;
    service->SyncEmojiSettings();
    QIQI_TEST_CHECK(!service->EmojiHotkeyRegistered());

    focused->range_->text_.clear();
    constexpr RECT toolbar_button{128, 144, 164, 180};
    manager->show_own_ui_ = FALSE;
    QIQI_TEST_CHECK(!service->OpenEmojiPicker(nullptr, toolbar_button) && !service->emoji_session_);
    manager->show_own_ui_ = TRUE;
    focused->status_read_only_ = true;
    QIQI_TEST_CHECK(!service->OpenEmojiPicker(nullptr, toolbar_button) && !service->emoji_session_);
    focused->status_read_only_ = false;
    QIQI_TEST_CHECK(service->OpenEmojiPicker(nullptr, toolbar_button));
    QIQI_TEST_CHECK(service->OnKeyDown(focused.Get(), VK_ESCAPE, 0, &eaten) == S_OK &&
        eaten && !service->emoji_session_ && focused->range_->text_.empty());

    QIQI_TEST_CHECK(service->OpenEmojiPicker(nullptr, toolbar_button));
    candidates.Reset();
    QIQI_TEST_CHECK(manager->last_ui_element_.As(&candidates) == S_OK && candidates);
    QIQI_TEST_CHECK(candidates->SetSelection(1) == S_OK && focused->range_->text_.empty());
    QIQI_TEST_CHECK(candidates->Finalize() == S_OK && service->emoji_session_ &&
        focused->range_->text_ == L"\U0001F602" && !focused->last_composition_);
}

void TestPreferredTouchKeyboardLayout() {
    const TsfTestCaseTrace trace(__func__);
    const ServiceFlowTestFixture fixture;
    auto config = LoadConfig();
    config.primary_dict = PrimaryDict::BuiltinOnly;
    config.default_chinese_mode = true;
    config.default_full_width = false;
    config.show_status_bar = false;
    config.enable_code_completion = true;
    config.page_size = 3;
    QIQI_TEST_CHECK(SaveConfig(config));

    const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
    const auto manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    const auto deactivate = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(service->Deactivate() == S_OK);
    });
    ComPtr<IUnknown> function;
    const HRESULT queried = service->GetFunction(
        GUID_NULL, __uuidof(ITfFnGetPreferredTouchKeyboardLayout), function.GetAddressOf());
    QIQI_TEST_CHECK(queried == S_OK && function);
    ComPtr<ITfFnGetPreferredTouchKeyboardLayout> layout;
    QIQI_TEST_CHECK(function.As(&layout) == S_OK && layout);
    TKBLayoutType kind = TKBLT_UNDEFINED;
    WORD id = 0;
    QIQI_TEST_CHECK(layout->GetLayout(nullptr, &id) == E_POINTER);
    QIQI_TEST_CHECK(layout->GetLayout(&kind, nullptr) == E_POINTER);
    QIQI_TEST_CHECK(layout->GetLayout(&kind, &id) == S_OK &&
                    kind == TKBLT_OPTIMIZED && id == TKBL_OPT_SIMPLIFIED_CHINESE_PINYIN);

    static thread_local std::optional<wchar_t> packet;
    service->SetUnicodePacketReaderForTest([]() noexcept { return packet; });
    const auto context = MakeComObject<MockTfContext>();
    const auto other = MakeComObject<MockTfContext>();
    BOOL eaten = FALSE;
    packet = L'\xF003';
    QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten &&
                    !manager->last_ui_element_ && context->range_->text_.empty());
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'D', 0, &eaten) == S_OK && eaten);
    ComPtr<ITfCandidateListUIElement> candidates;
    QIQI_TEST_CHECK(manager->last_ui_element_.As(&candidates) == S_OK && candidates);
    UINT count = 0;
    QIQI_TEST_CHECK(candidates->GetCount(&count) == S_OK && count > config.page_size);
    const auto composition = context->range_->text_;
    const auto check_page = [&](UINT expected) {
        UINT page = 0;
        QIQI_TEST_CHECK(candidates->GetCurrentPage(&page) == S_OK && page == expected);
        QIQI_TEST_CHECK(context->range_->text_ == composition);
    };

    QIQI_TEST_CHECK(service->OnKeyDown(other.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten);
    check_page(0);
    eaten = FALSE;
    QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten);
    check_page(0);
    eaten = FALSE;
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten);
    check_page(1);
    eaten = FALSE;
    QIQI_TEST_CHECK(service->OnTestKeyUp(context.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten);
    eaten = FALSE;
    QIQI_TEST_CHECK(service->OnKeyUp(context.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten);
    check_page(1);

    packet = L'\xF004';
    for (int repeat = 0; repeat < 2; ++repeat) {
        eaten = FALSE;
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_PACKET, 0, &eaten) == S_OK && eaten);
        check_page(0);
    }
    packet = L'\xF005';
    QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), VK_PACKET, 0, &eaten) == S_OK && !eaten);
    eaten = TRUE;
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_PACKET, 0, &eaten) == S_OK && !eaten);
    check_page(0);
}

void TestCodeCompletionConfigReload() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    QIQI_TEST_CHECK(std::wstring_view(GetActiveConfigRegistrySubKey()) != kDefaultConfigRegSubKey);
    const QiQiConfig original = LoadConfig();
    const auto restore_config = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK(SaveConfigToRegistry(original));
    });
    QiQiConfig config = original;
    config.primary_dict = PrimaryDict::BuiltinOnly;
    config.user_dict_path.clear();
    config.default_chinese_mode = true;
    config.default_full_width = false;
    config.show_status_bar = false;
    QIQI_TEST_CHECK(SaveConfig(config));
    const ScopedKeyboardState keyboard_guard;
    auto clean_keyboard =
        keyboard_guard.CleanState();
    QIQI_TEST_CHECK(::SetKeyboardState(clean_keyboard.data()));
    auto service = MakeComObject<QiQiTextService>(g_dll_instance);
    auto manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    const auto deactivate = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    });
    WubiEngine expected;
    for (const bool enabled : {false, true}) {
        config.enable_code_completion = enabled;
        QIQI_TEST_CHECK(SaveConfig(config));
        QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
        expected.ApplyConfig(config);
        auto context = MakeComObject<MockTfContext>();
        BOOL eaten = FALSE;
        for (const UINT key : {'W', 'Q'}) {
            QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
            QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
        }
        ComPtr<ITfCandidateListUIElement> candidates;
        QIQI_TEST_CHECK(manager->last_ui_element_.As(&candidates) == S_OK && candidates);
        UINT count = 0;
        QIQI_TEST_CHECK(candidates->GetCount(&count) == S_OK);
        QIQI_TEST_CHECK(count == expected.LookupCandidates(L"wq").size());
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_ESCAPE, 0, &eaten) == S_OK && eaten);
    }
}

void TestSkinConfigReloadPreservesInput() {
    const TsfTestCaseTrace trace(__func__);
    QIQI_TEST_CHECK(std::wstring_view(GetActiveConfigRegistrySubKey()) != kDefaultConfigRegSubKey);
    const QiQiConfig original = LoadConfig();
    const auto restore = gsl::finally([&]() noexcept { QIQI_TEST_CHECK(SaveConfigToRegistry(original)); });
    QIQI_TEST_CHECK(EnsureBuiltinImeSkinCatalog() == S_OK);
    QiQiConfig config = original;
    config.primary_dict = PrimaryDict::BuiltinOnly;
    config.page_size = 3;
    config.enable_code_completion = true;
    config.default_chinese_mode = true;
    config.show_status_bar = false;
    config.up_down_page_turn = false;
    config.ui_theme = UiTheme::Light;
    config.ime_skin_id = ImeSkinId::Firefly;
    QIQI_TEST_CHECK(SaveConfig(config));
    auto service = MakeComObject<QiQiTextService>(g_dll_instance);
    auto manager = MakeComObject<MockTfThreadMgr>();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
    const auto deactivate = gsl::finally([&]() noexcept { QIQI_TEST_CHECK(service->Deactivate() == S_OK); });
    auto context = MakeComObject<MockTfContext>();
    BOOL eaten = FALSE;
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'D', 0, &eaten) == S_OK && eaten);
    ComPtr<ITfCandidateListUIElement> candidates;
    QIQI_TEST_CHECK(manager->last_ui_element_.As(&candidates) == S_OK && candidates);
    auto* candidate_ui =
        dynamic_cast<CandidateUI*>(manager->last_ui_element_.Get());
    QIQI_TEST_CHECK(candidate_ui);
    UINT count = 0;
    QIQI_TEST_CHECK(candidates->GetCount(&count) == S_OK && count >= 6);
    std::optional<ImeSkinSnapshot> expected_skin;
    QIQI_TEST_CHECK(UpdateImeSkinSnapshot(
        ImeSkinId::Firefly, expected_skin) == S_OK && expected_skin);
    QIQI_TEST_CHECK(candidate_ui->Appearance().palette.window_bg ==
        expected_skin->palettes.light.Get(SkinColor::Background));
    candidate_ui->SetSkinSnapshot(std::nullopt);
    QIQI_TEST_CHECK(candidate_ui->Appearance().palette.window_bg !=
        expected_skin->palettes.light.Get(SkinColor::Background));
    QIQI_TEST_CHECK(service->OnSetFocus(TRUE) == S_OK);
    QIQI_TEST_CHECK(candidate_ui->Appearance().palette.window_bg ==
        expected_skin->palettes.light.Get(SkinColor::Background));
    const uint64_t applied_revision =
        QueryRegistryConfigSequence();
    for (const UINT key : {VK_NEXT, VK_DOWN})
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), key, 0, &eaten) == S_OK && eaten);
    UINT page = 0;
    UINT selection = 0;
    QIQI_TEST_CHECK(candidates->GetCurrentPage(&page) == S_OK && page == 1);
    QIQI_TEST_CHECK(candidates->GetSelection(&selection) == S_OK);
    const auto text = context->range_->text_;
    config.ime_skin_id = ImeSkinId::PeachBlossom;
    QIQI_TEST_CHECK(SaveConfig(config));
    ScopedRegKey key;
    QIQI_TEST_CHECK(OpenConfigRegistryKeyResult(
        key.Put(), KEY_SET_VALUE) == S_OK);
    QIQI_TEST_CHECK(::RegSetValueExW(
        key.Get(),
        L"ConfigSequence",
        0,
        REG_QWORD,
        reinterpret_cast<const BYTE*>(
            &applied_revision),
        gsl::narrow_cast<DWORD>(
            sizeof(applied_revision))) ==
        ERROR_SUCCESS);
    QIQI_TEST_CHECK(
        QueryRegistryConfigSequence() ==
        applied_revision);
    QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
    expected_skin.reset();
    QIQI_TEST_CHECK(UpdateImeSkinSnapshot(
        ImeSkinId::PeachBlossom, expected_skin) == S_OK && expected_skin);
    QIQI_TEST_CHECK(manager->last_ui_element_.Get() == candidate_ui);
    QIQI_TEST_CHECK(candidate_ui->Appearance().palette.window_bg ==
        expected_skin->palettes.light.Get(SkinColor::Background));
    UINT after = 0;
    QIQI_TEST_CHECK(candidates->GetCurrentPage(&after) == S_OK && after == page);
    QIQI_TEST_CHECK(candidates->GetSelection(&after) == S_OK && after == selection);
    QIQI_TEST_CHECK(context->range_->text_ == text);
    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_DOWN, 0, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(candidates->GetCurrentPage(&after) == S_OK && after == page);
    QIQI_TEST_CHECK(candidates->GetSelection(&after) == S_OK && after == selection + 1);
}

void TestQiQiTextServiceSkinReloadFlow() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    const ServiceFlowTestFixture fixture;
    RunTsfTestStage("service.skin-reload", TestSkinConfigReloadPreservesInput);
}

void TestModeSwitchCompositionPolicy(
    gsl::not_null<QiQiTextService*> service, gsl::not_null<MockTfThreadMgr*> manager, bool commit) {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    const QiQiConfig original_config = LoadConfig();
    const auto restore_config = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK(SaveConfigToRegistry(original_config));
        QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
    });
    QiQiConfig config = original_config;
    config.commit_on_english_switch = commit;
    config.candidate_layout = CandidateLayout::Horizontal;
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
    const ScopedKeyboardState keyboard_guard;
    auto clean_keyboard =
        keyboard_guard.CleanState();
    QIQI_TEST_CHECK(::SetKeyboardState(clean_keyboard.data()));
    const ScopedWindow popup_owner(::CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP, 100, 100, 600, 400,
        nullptr, nullptr, g_dll_instance, nullptr));
    QIQI_TEST_CHECK(popup_owner);

    enum class Switch { Shift, PreservedKey, LangBarClick, LangBarMenu, OpenClose, Conversion };
    unsigned int cases = 0;
    for (const bool deferred : {false, true}) {
        for (const auto method : {Switch::Shift, Switch::PreservedKey, Switch::LangBarClick,
                                  Switch::LangBarMenu, Switch::OpenClose, Switch::Conversion}) {
            for (const std::wstring code : {L"a", L"ab", L"abc", L"zhello", L"z"}) {
                const auto case_name = std::format(
                    "mode-switch.commit-{}.deferred-{}.method-{}.case-{}",
                    commit, deferred, std::to_underlying(method), ++cases);
                const qiqi::test::TsfTestCaseTrace case_trace(case_name);
                const std::wstring expected = commit ? code : L"";
                const auto queue = deferred ? std::make_shared<MockEditSessionQueue>() : nullptr;
                auto context = MakeComObject<MockTfContext>(queue);
                context->view_->hwnd_ = popup_owner.Get();
                BOOL eaten = FALSE;
                for (const wchar_t ch : code) {
                    QIQI_TEST_CHECK(service->OnKeyDown(
                        context.Get(), gsl::narrow_cast<WPARAM>(ch - L'a' + L'A'), 0, &eaten) == S_OK && eaten);
                }
                if (queue) QIQI_TEST_CHECK(queue->RunNext() == S_OK);
                const auto composition = context->last_composition_;
                QIQI_TEST_CHECK(composition && !composition->ended_);
                if (cases == 1) {
                    const auto element = manager->last_ui_element_;
                    const auto* const ui = dynamic_cast<const CandidateUI*>(element.Get());
                    QIQI_TEST_CHECK(ui && ui->WindowHandle());
                    const int horizontal_height = ui->CurrentHeight();
                    config.candidate_layout = CandidateLayout::Vertical;
                    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
                    QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
                    QIQI_TEST_CHECK(ui->CurrentHeight() > horizontal_height && !composition->ended_);
                    config.candidate_layout = CandidateLayout::Horizontal;
                    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
                    QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
                    QIQI_TEST_CHECK(ui->CurrentHeight() == horizontal_height && !composition->ended_);
                }
                composition->end_callback_ = [&](TfEditCookie) {
                    BOOL nested_eaten = TRUE;
                    QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), 'D', 0, &nested_eaten) == S_OK &&
                                    !nested_eaten);
                    const auto requests = context->request_edit_session_calls_;
                    const VARIANT value = MakeInt4Variant(0);
                    QIQI_TEST_CHECK(manager->openclose_compartment_->SetValue(1, &value) == S_OK);
                    QIQI_TEST_CHECK(context->request_edit_session_calls_ == requests);
                };
                switch (method) {
                    case Switch::Shift:
                        QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
                        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_SHIFT, 0, &eaten) == S_OK && !eaten);
                        QIQI_TEST_CHECK(service->OnTestKeyUp(context.Get(), VK_SHIFT, 0, &eaten) == S_OK && eaten);
                        QIQI_TEST_CHECK(service->OnKeyUp(context.Get(), VK_SHIFT, 0, &eaten) == S_OK && eaten);
                        break;
                    case Switch::PreservedKey:
                        QIQI_TEST_CHECK(service->OnPreservedKey(
                            context.Get(), kGuidPreservedKeyToggleMode, &eaten) == S_OK && eaten);
                        break;
                    case Switch::LangBarClick:
                    case Switch::LangBarMenu: {
                        ComPtr<ITfLangBarItemButton> button;
                        QIQI_TEST_CHECK(manager->langbar_item_.As(&button) == S_OK && button);
                        if (method == Switch::LangBarClick) {
                            QIQI_TEST_CHECK(button->OnClick(TF_LBI_CLK_LEFT, POINT{}, nullptr) == S_OK);
                        } else {
                            QIQI_TEST_CHECK(button->OnMenuSelect(
                                static_cast<UINT>(LangBarMenuId::ToggleChinese)) == S_OK);
                        }
                        break;
                    }
                    case Switch::OpenClose: {
                        const VARIANT value = MakeInt4Variant(0);
                        QIQI_TEST_CHECK(manager->openclose_compartment_->SetValue(1, &value) == S_OK);
                        break;
                    }
                    case Switch::Conversion: {
                        const VARIANT value = MakeInt4Variant(
                            manager->convmode_compartment_->last_val_ & ~TF_CONVERSIONMODE_NATIVE);
                        QIQI_TEST_CHECK(manager->convmode_compartment_->SetValue(1, &value) == S_OK);
                        break;
                    }
                }
                QIQI_TEST_CHECK(manager->openclose_compartment_->last_val_ == 0);
                if (queue) {
                    while (queue->PendingCount() != 0) QIQI_TEST_CHECK(queue->RunNext() == S_OK);
                }
                composition->end_callback_ = {};
                QIQI_TEST_CHECK(context->range_->text_ == expected);
                QIQI_TEST_CHECK(composition->ended_ && composition->end_composition_calls_ == 1);
                if (commit) QIQI_TEST_CHECK(context->prop_->clear_calls_ != 0);
                BOOL shown = TRUE;
                QIQI_TEST_CHECK(manager->last_ui_element_ &&
                                manager->last_ui_element_->IsShown(&shown) == S_OK && !shown);
                QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), 'D', 0, &eaten) == S_OK && !eaten);
                QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'D', 0, &eaten) == S_OK && !eaten);
                QIQI_TEST_CHECK(context->range_->text_ == expected);
                QIQI_TEST_CHECK(service->OnPreservedKey(
                    context.Get(), kGuidPreservedKeyToggleMode, &eaten) == S_OK && eaten);
                QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'A', 0, &eaten) == S_OK && eaten);
                QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), VK_ESCAPE, 0, &eaten) == S_OK && eaten);
                if (queue) {
                    while (queue->PendingCount() != 0) QIQI_TEST_CHECK(queue->RunNext() == S_OK);
                }
                QIQI_TEST_CHECK(context->range_->text_.empty());
            }
        }
    }
    QIQI_TEST_CHECK(service->OnSetFocus(FALSE) == S_OK);
}

void TestInputMethodSwitchCompositionPolicy() {
    const TsfTestCaseTrace trace(__func__);
    QIQI_TEST_CHECK(std::wstring_view(GetActiveConfigRegistrySubKey()) != kDefaultConfigRegSubKey);
    const QiQiConfig original = LoadConfig();
    const auto restore_config = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK(SaveConfigToRegistry(original));
    });
    const ScopedKeyboardState keyboard_guard;
    auto clean_keyboard =
        keyboard_guard.CleanState();
    QIQI_TEST_CHECK(::SetKeyboardState(clean_keyboard.data()));
    {
        auto config = original;
        config.primary_dict = PrimaryDict::BuiltinOnly;
        config.default_chinese_mode = true;
        config.show_status_bar = true;
        QIQI_TEST_CHECK(SaveConfigToRegistry(config));
        const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
        const auto manager = MakeComObject<MockTfThreadMgr>();
        manager->thread_has_focus_ = FALSE;
        QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK && manager->profile_sink_);
        const auto deactivate = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(service->Deactivate() == S_OK);
        });
        QIQI_TEST_CHECK(!service->status_bar_->WindowHandle());
        QIQI_TEST_CHECK(service->OnSetFocus(TRUE) == S_OK);
        QIQI_TEST_CHECK(!service->status_bar_->WindowHandle());

        manager->thread_has_focus_ = TRUE;
        QIQI_TEST_CHECK(service->OnSetFocus(TRUE) == S_OK);
        const HWND toolbar = service->status_bar_->WindowHandle();
        QIQI_TEST_CHECK(toolbar && ::IsWindowVisible(toolbar));
        manager->thread_has_focus_ = FALSE;
        service->UpdateUiIndicators();
        QIQI_TEST_CHECK(!::IsWindowVisible(toolbar));
        manager->thread_has_focus_ = TRUE;
        QIQI_TEST_CHECK(service->OnSetFocus(TRUE) == S_OK && ::IsWindowVisible(toolbar));

        const auto context = MakeComObject<MockTfContext>();
        BOOL eaten = FALSE;
        QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'D', 0, &eaten) == S_OK && eaten);
        const auto composition = context->last_composition_;
        QIQI_TEST_CHECK(composition && !composition->ended_);
        bool status_bar_hidden_before_cleanup = false;
        composition->end_callback_ = [&](TfEditCookie) {
            status_bar_hidden_before_cleanup = !service->status_bar_->IsVisible();
        };
        QIQI_TEST_CHECK(manager->profile_sink_->OnActivated(
            TF_PROFILETYPE_INPUTPROCESSOR, 0, CLSID_NULL, GUID_TFCAT_TIP_KEYBOARD,
            GUID_NULL, nullptr, TF_IPSINK_FLAG_ACTIVE) == S_OK);
        QIQI_TEST_CHECK(status_bar_hidden_before_cleanup && !::IsWindowVisible(toolbar));
    }
    enum class SwitchExit { Deactivation, OwnProfile, OtherProfile, KeyboardLayout };
    for (const bool commit : {false, true}) {
        auto config = original;
        config.commit_on_english_switch = commit;
        config.default_chinese_mode = true;
        config.default_full_width = false;
        config.primary_dict = PrimaryDict::BuiltinOnly;
        config.show_status_bar = false;
        QIQI_TEST_CHECK(SaveConfigToRegistry(config));
        for (const bool deferred : {false, true}) {
            for (const auto method : {SwitchExit::Deactivation, SwitchExit::OwnProfile,
                                      SwitchExit::OtherProfile, SwitchExit::KeyboardLayout}) {
                for (const auto* code : {L"ab", L"zhello"}) {
                    const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
                    const auto manager = MakeComObject<MockTfThreadMgr>();
                    manager->show_own_ui_ = FALSE;
                    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK && manager->profile_sink_);
                    const auto deactivate = gsl::finally([&]() noexcept {
                        QIQI_TEST_CHECK(service->Deactivate() == S_OK);
                    });
                    const auto queue = deferred ? std::make_shared<MockEditSessionQueue>() : nullptr;
                    const auto context = MakeComObject<MockTfContext>(queue);
                    BOOL eaten = FALSE;
                    for (const wchar_t key : std::wstring_view(code)) {
                        QIQI_TEST_CHECK(service->OnKeyDown(
                            context.Get(), gsl::narrow_cast<WPARAM>(key - L'a' + L'A'), 0, &eaten) == S_OK && eaten);
                    }
                    if (queue) {
                        while (queue->PendingCount()) QIQI_TEST_CHECK(queue->RunNext() == S_OK);
                    }
                    const auto composition = context->last_composition_;
                    QIQI_TEST_CHECK(composition && !composition->ended_ && context->range_->text_ == code);
                    const auto sink = manager->profile_sink_;
                    const auto notify = [&](REFCLSID clsid, REFGUID profile, DWORD flags) {
                        return sink->OnActivated(TF_PROFILETYPE_INPUTPROCESSOR, 0, clsid,
                                                 GUID_TFCAT_TIP_KEYBOARD, profile, nullptr, flags);
                    };
                    QIQI_TEST_CHECK(notify(CLSID_NULL, GUID_NULL, 0) == S_OK);
                    QIQI_TEST_CHECK(notify(kClsidQiQiTextService, kGuidCandidateUIElement, 0) == S_OK);
                    QIQI_TEST_CHECK(sink->OnActivated(TF_PROFILETYPE_INPUTPROCESSOR, 0, CLSID_NULL,
                        GUID_TFCAT_TIP_SPEECH, GUID_NULL, nullptr, TF_IPSINK_FLAG_ACTIVE) == S_OK);
                    QIQI_TEST_CHECK(!composition->ended_ && context->range_->text_ == code);
                    const auto writes_before = context->range_->set_text_calls_;
                    context->allow_sync_edit_sessions_ = !deferred;
                    if (method != SwitchExit::Deactivation) {
                        if (method == SwitchExit::OwnProfile) {
                            QIQI_TEST_CHECK(notify(kClsidQiQiTextService, kGuidProfileWubi86, 0) == S_OK);
                        } else if (method == SwitchExit::OtherProfile) {
                            QIQI_TEST_CHECK(notify(CLSID_NULL, kGuidCandidateUIElement, TF_IPSINK_FLAG_ACTIVE) == S_OK);
                        } else {
                            QIQI_TEST_CHECK(sink->OnActivated(TF_PROFILETYPE_KEYBOARDLAYOUT, 0,
                                CLSID_NULL, GUID_NULL, GUID_NULL, nullptr, TF_IPSINK_FLAG_ACTIVE) == S_OK);
                        }
                        QIQI_TEST_CHECK(notify(kClsidQiQiTextService, kGuidProfileWubi86, 0) == S_OK);
                    } else {
                        QIQI_TEST_CHECK(service->Deactivate() == S_OK);
                        QIQI_TEST_CHECK(!manager->profile_sink_ && manager->unadvise_profile_sink_calls_ == 1);
                    }
                    QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'C', 0, &eaten) == S_OK && !eaten);
                    if (queue) {
                        QIQI_TEST_CHECK(queue->PendingCount() == 1 && !composition->ended_ &&
                                        context->range_->text_ == code);
                        while (queue->PendingCount()) QIQI_TEST_CHECK(queue->RunNext() == S_OK);
                    }
                    QIQI_TEST_CHECK(context->range_->text_ == (commit ? std::wstring(code) : L""));
                    QIQI_TEST_CHECK(context->range_->set_text_calls_ == writes_before + (commit ? 0u : 1u));
                    QIQI_TEST_CHECK(composition->ended_ && composition->end_composition_calls_ == 1);
                    if (method != SwitchExit::Deactivation) {
                        QIQI_TEST_CHECK(notify(kClsidQiQiTextService, kGuidProfileWubi86, TF_IPSINK_FLAG_ACTIVE) == S_OK);
                        const auto next = MakeComObject<MockTfContext>();
                        QIQI_TEST_CHECK(service->OnKeyDown(next.Get(), 'D', 0, &eaten) == S_OK && eaten);
                        QIQI_TEST_CHECK(next->range_->text_ == L"d");
                    }
                    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
                    QIQI_TEST_CHECK(context->range_->set_text_calls_ == writes_before + (commit ? 0u : 1u));
                    QIQI_TEST_CHECK(service->Activate(manager.Get(), 2) == S_OK);
                    const auto next = MakeComObject<MockTfContext>();
                    QIQI_TEST_CHECK(service->OnKeyDown(next.Get(), 'D', 0, &eaten) == S_OK && eaten);
                    QIQI_TEST_CHECK(next->range_->text_ == L"d");
                    QIQI_TEST_CHECK(context->range_->text_ == (commit ? std::wstring(code) : L""));
                }
            }
        }
        if (!commit) {
           const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
           const auto manager = MakeComObject<MockTfThreadMgr>();
           manager->show_own_ui_ = FALSE;
           QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
           const auto deactivate = gsl::finally([&]() noexcept {
               QIQI_TEST_CHECK(service->Deactivate() == S_OK);
           });
           const auto queue = std::make_shared<MockEditSessionQueue>();
           const auto context = MakeComObject<MockTfContext>(queue);
           BOOL eaten = FALSE;
           QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'A', 0, &eaten) == S_OK && eaten);
           QIQI_TEST_CHECK(queue->RunNext() == S_OK && context->range_->text_ == L"a");
           const auto old_composition = context->last_composition_;
           const auto sink = manager->profile_sink_;
           context->allow_sync_edit_sessions_ = false;
           QIQI_TEST_CHECK(sink->OnActivated(TF_PROFILETYPE_INPUTPROCESSOR, 0, kClsidQiQiTextService,
               GUID_TFCAT_TIP_KEYBOARD, kGuidProfileWubi86, nullptr, 0) == S_OK);
           QIQI_TEST_CHECK(queue->PendingCount() == 1 && !old_composition->ended_);
           QIQI_TEST_CHECK(sink->OnActivated(TF_PROFILETYPE_INPUTPROCESSOR, 0, kClsidQiQiTextService,
               GUID_TFCAT_TIP_KEYBOARD, kGuidProfileWubi86, nullptr, TF_IPSINK_FLAG_ACTIVE) == S_OK);
           QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), 'B', 0, &eaten) == S_OK && eaten);
           QIQI_TEST_CHECK(queue->PendingCount() == 2 && context->range_->text_ == L"a");
           QIQI_TEST_CHECK(queue->RunNext(89) == S_OK && queue->PendingCount() == 1);
           QIQI_TEST_CHECK(old_composition->ended_ && old_composition->end_composition_calls_ == 1 &&
                           context->range_->text_.empty());
           QIQI_TEST_CHECK(queue->RunNext(97) == S_OK && queue->PendingCount() == 0);
           const auto new_composition = context->last_composition_;
           QIQI_TEST_CHECK(new_composition.Get() != old_composition.Get() &&
                           !new_composition->ended_ && context->range_->text_ == L"b");
           QIQI_TEST_CHECK(service->Deactivate() == S_OK && queue->PendingCount() == 1);
           QIQI_TEST_CHECK(queue->RunNext() == S_OK && queue->PendingCount() == 0);
           QIQI_TEST_CHECK(new_composition->ended_ && context->range_->text_.empty());
        }
    }
    const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
    const auto manager = MakeComObject<MockTfThreadMgr>();
    manager->fail_profile_sink_ = true;
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == E_FAIL);
    QIQI_TEST_CHECK(!manager->key_event_sink_ && !manager->profile_sink_ &&
                    manager->preserved_keys_.empty() && manager->unadvise_thread_sink_calls_ == 1);
}

void TestFocusChangeCompositionPolicy() {
    const TsfTestCaseTrace trace(__func__);
    QIQI_TEST_CHECK(std::wstring_view(GetActiveConfigRegistrySubKey()) != kDefaultConfigRegSubKey);
    const QiQiConfig original = LoadConfig();
    const auto restore_config = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK(SaveConfigToRegistry(original));
    });
    enum class FocusChange { Window, NoDocument, OtherDocument, OtherInputTarget, HostFirstWindow, HostFirstDocument };
    for (const bool commit : {false, true}) {
        auto config = original;
        config.commit_on_english_switch = commit;
        config.default_chinese_mode = true;
        config.primary_dict = PrimaryDict::BuiltinOnly;
        config.show_status_bar = false;
        QIQI_TEST_CHECK(SaveConfigToRegistry(config));
        for (const auto change : {FocusChange::Window, FocusChange::NoDocument,
                                  FocusChange::OtherDocument, FocusChange::OtherInputTarget,
                                  FocusChange::HostFirstWindow, FocusChange::HostFirstDocument}) {
            const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
            const auto manager = MakeComObject<MockTfThreadMgr>();
            manager->show_own_ui_ = FALSE;
            QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
            const auto deactivate = gsl::finally([&]() noexcept {
                QIQI_TEST_CHECK(service->Deactivate() == S_OK);
            });
            const auto queue = std::make_shared<MockEditSessionQueue>();
            const auto old_document = MakeComObject<MockTfDocumentMgr>();
            const auto new_document = MakeComObject<MockTfDocumentMgr>();
            const auto old_context = old_document->CreateTestContext(queue);
            const auto new_context = new_document->CreateTestContext(queue);
            QIQI_TEST_CHECK(old_document->Push(old_context.Get()) == S_OK);
            QIQI_TEST_CHECK(new_document->Push(new_context.Get()) == S_OK);
            BOOL eaten = FALSE;
            QIQI_TEST_CHECK(service->OnKeyDown(old_context.Get(), 'A', 0, &eaten) == S_OK && eaten);
            QIQI_TEST_CHECK(queue->RunNext() == S_OK && old_context->range_->text_ == L"a");
            const auto composition = old_context->last_composition_;
            const auto writes = old_context->range_->set_text_calls_;
            const auto old_ui = manager->last_ui_element_;
            QIQI_TEST_CHECK(composition && old_ui && !composition->ended_);
            QIQI_TEST_CHECK(service->OnSetFocus(old_document.Get(), old_document.Get()) == S_OK);
            QIQI_TEST_CHECK(!composition->ended_ && old_context->range_->set_text_calls_ == writes);
            const bool host_first = change == FocusChange::HostFirstWindow || change == FocusChange::HostFirstDocument;
            if (host_first) {
                QIQI_TEST_CHECK(composition->NotifyHostTermination(613) == S_OK);
                QIQI_TEST_CHECK(old_context->range_->text_ == (commit ? L"a" : L""));
                QIQI_TEST_CHECK(old_context->range_->set_text_calls_ == writes + (commit ? 0u : 1u));
                QIQI_TEST_CHECK(queue->PendingCount() == 0 && composition->end_composition_calls_ == 0);
            }
            old_context->allow_sync_edit_sessions_ = change != FocusChange::Window;
            switch (change) {
                case FocusChange::Window:
                case FocusChange::HostFirstWindow:
                    QIQI_TEST_CHECK(service->OnSetFocus(FALSE) == S_OK);
                    break;
                case FocusChange::NoDocument:
                    QIQI_TEST_CHECK(service->OnSetFocus(nullptr, old_document.Get()) == S_OK);
                    break;
                case FocusChange::OtherDocument:
                case FocusChange::HostFirstDocument:
                    QIQI_TEST_CHECK(service->OnSetFocus(new_document.Get(), old_document.Get()) == S_OK);
                    break;
                case FocusChange::OtherInputTarget:
                    QIQI_TEST_CHECK(service->OnKeyDown(new_context.Get(), 'B', 0, &eaten) == S_OK && eaten);
                    break;
            }
            BOOL shown = TRUE;
            QIQI_TEST_CHECK(old_ui->IsShown(&shown) == S_OK && !shown);
            if (change == FocusChange::Window) {
                QIQI_TEST_CHECK(queue->PendingCount() == 1 && !composition->ended_);
                QIQI_TEST_CHECK(queue->RunNext() == S_OK);
            }
            QIQI_TEST_CHECK(old_context->range_->text_ == (commit ? L"a" : L""));
            QIQI_TEST_CHECK(old_context->range_->set_text_calls_ == writes + (commit ? 0u : 1u));
            QIQI_TEST_CHECK(composition->ended_ && composition->end_composition_calls_ == (host_first ? 0u : 1u));
            if (host_first) {
                old_context->range_->text_ = L"host-finalized";
                QIQI_TEST_CHECK(service->OnCompositionTerminated(617, composition.Get()) == S_OK);
                QIQI_TEST_CHECK(old_context->range_->text_ == L"host-finalized" &&
                                old_context->range_->set_text_calls_ == writes + (commit ? 0u : 1u));
            }
            if (change == FocusChange::OtherInputTarget) {
                QIQI_TEST_CHECK(queue->RunNext() == S_OK && new_context->range_->text_ == L"b");
            }
            QIQI_TEST_CHECK(queue->PendingCount() == 0);
        }
    }
}

void TestCapsLockModeSwitch() {
    const TsfTestCaseTrace trace(__func__);
    const ServiceFlowTestFixture fixture;
    const auto set_keys = [](BYTE caps, bool shift) {
        std::array<BYTE, 256> keyboard{};
        gsl::at(keyboard, VK_CAPITAL) = caps;
        if (shift) gsl::at(keyboard, VK_SHIFT) = 0x80;
        QIQI_TEST_CHECK(::SetKeyboardState(keyboard.data()));
    };

    for (const bool preserve : {false, true}) {
        const TsfTestCaseTrace policy_trace(preserve ? "caps-lock.keep-code" : "caps-lock.discard-code");
        QiQiConfig config;
        config.primary_dict = PrimaryDict::BuiltinOnly;
        config.commit_on_english_switch = preserve;
        QIQI_TEST_CHECK(SaveConfigToRegistry(config));
        const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
        const auto manager = MakeComObject<MockTfThreadMgr>();
        manager->show_own_ui_ = FALSE;
        QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK && manager->openclose_compartment_);
        const auto deactivate = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(service->Deactivate() == S_OK);
        });
        const auto context = MakeComObject<MockTfContext>();
        const auto mode = [&]() noexcept { return manager->openclose_compartment_->last_val_; };
        const auto down = [&](UINT key, bool eaten, LPARAM flags = 0) {
            const LONG before = mode();
            BOOL result = FALSE;
            QIQI_TEST_CHECK(service->OnTestKeyDown(context.Get(), key, flags, &result) == S_OK &&
                            (result != FALSE) == eaten);
            QIQI_TEST_CHECK(mode() == before);
            QIQI_TEST_CHECK(service->OnKeyDown(context.Get(), key, flags, &result) == S_OK &&
                            (result != FALSE) == eaten);
        };
        const auto up = [&](UINT key, bool eaten) {
            const LONG before = mode();
            BOOL result = FALSE;
            QIQI_TEST_CHECK(service->OnTestKeyUp(context.Get(), key, 0, &result) == S_OK &&
                            (result != FALSE) == eaten);
            const bool shift_toggled =
                eaten && (key == VK_SHIFT || key == VK_LSHIFT || key == VK_RSHIFT);
            const LONG expected_after_test = shift_toggled ? 1 - before : before;
            QIQI_TEST_CHECK(mode() == expected_after_test);
            QIQI_TEST_CHECK(service->OnKeyUp(context.Get(), key, 0, &result) == S_OK &&
                            (result != FALSE) == eaten);
            QIQI_TEST_CHECK(mode() == expected_after_test);
        };

        constexpr LPARAM repeat = 1L << 30;
        set_keys(0x01, false);
        down(VK_CAPITAL, false);
        up(VK_CAPITAL, false);
        down('A', false);
        QIQI_TEST_CHECK(mode() == 1 && !context->last_composition_);

        set_keys(0, false);
        down('A', true);
        const auto default_composition = context->last_composition_;
        QIQI_TEST_CHECK(default_composition && !default_composition->ended_);
        set_keys(0x01, false);
        down(VK_CAPITAL, false);
        up(VK_CAPITAL, false);
        QIQI_TEST_CHECK(mode() == 1 && default_composition->ended_ && context->range_->text_ == L"a");

        config.caps_lock_toggle_mode = true;
        QIQI_TEST_CHECK(SaveConfigToRegistry(config));
        QIQI_TEST_CHECK(service->OnChange(kGuidCompartmentConfigVersion) == S_OK);
        if (preserve) {
            down('Z', true);
            down('A', true);
            down(VK_RETURN, true);
            QIQI_TEST_CHECK(mode() == 1 && context->range_->text_ == L"A");
        }
        down('A', true);
        const auto composition = context->last_composition_;
        QIQI_TEST_CHECK(composition && !composition->ended_ && context->range_->text_ == L"a");
        down(VK_CAPITAL, true);
        down(VK_CAPITAL, true, repeat);
        up(VK_CAPITAL, true);
        QIQI_TEST_CHECK(mode() == 0 && composition->ended_ && composition->end_composition_calls_ == 1);
        QIQI_TEST_CHECK(context->range_->text_ == (preserve ? L"a" : L""));
        QIQI_TEST_CHECK((::GetKeyState(VK_CAPITAL) & 1) != 0);
        down('B', false);
        down(VK_CAPITAL, false, repeat);

        if (!preserve) continue;

        set_keys(0x01, true);
        down(VK_SHIFT, false);
        down(VK_CAPITAL, false);
        up(VK_CAPITAL, false);
        set_keys(0x01, false);
        up(VK_SHIFT, false);
        QIQI_TEST_CHECK(mode() == 0);

        set_keys(0x81, false);
        down(VK_CAPITAL, true);
        QIQI_TEST_CHECK(mode() == 1);
        set_keys(0x81, true);
        down(VK_SHIFT, false);
        set_keys(0x81, false);
        up(VK_SHIFT, false);
        set_keys(0x01, false);
        up(VK_CAPITAL, true);
        QIQI_TEST_CHECK(mode() == 1);

        down(VK_SHIFT, false);
        up(VK_SHIFT, true);
        QIQI_TEST_CHECK(mode() == 0);
        context->status_read_only_ = true;
        down(VK_CAPITAL, false);
        up(VK_CAPITAL, false);
        QIQI_TEST_CHECK(mode() == 0);
    }
}

void TestShiftTapTracking() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    ShiftTapTracker tracker;
    QIQI_TEST_CHECK(!tracker.IsCandidate() && tracker.Sequence() == 0 && tracker.ElapsedMs(1000) == 0);
    QIQI_TEST_CHECK(std::string_view(tracker.ReleaseReason(1000, {})) == "no-candidate");

    for (const uint64_t elapsed : {uint64_t{0}, uint64_t{349}, uint64_t{350}, uint64_t{351}}) {
        tracker.Reset();
        const auto sequence = tracker.Sequence();
        QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(1000, false, true, {})) == "armed");
        QIQI_TEST_CHECK(tracker.Sequence() == sequence + 1);
        const char* reason = tracker.ReleaseReason(1000 + elapsed, {});
        QIQI_TEST_CHECK((reason == nullptr) == (elapsed <= 350));
        if (reason) QIQI_TEST_CHECK(std::string_view(reason) == "timeout");
        QIQI_TEST_CHECK(tracker.IsCandidate() && tracker.ElapsedMs(1000 + elapsed) == elapsed);
    }

    tracker.Reset();
    QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(1000, false, true, {})) == "armed");
    const auto sequence = tracker.Sequence();
    QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(1220, false, true, {})) == "press-preserved");
    QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(1349, true, true, {})) == "repeat-preserved");
    QIQI_TEST_CHECK(tracker.ReleaseReason(1350, {}) == nullptr && tracker.Sequence() == sequence);
    QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(1351, true, true, {})) == "repeat-timeout");
    QIQI_TEST_CHECK(!tracker.IsCandidate() && tracker.ElapsedMs(1351) == 351);
    tracker.OnKeyDown(1352, true, true, {});
    QIQI_TEST_CHECK(!tracker.IsCandidate() && tracker.Sequence() == sequence);
    tracker.Reset();
    QIQI_TEST_CHECK(tracker.ElapsedMs(1352) == 0 && tracker.Sequence() == sequence);

    for (uint32_t mask = 0; mask < 16; ++mask) {
        const ShiftTapModifiers modifiers{(mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0, (mask & 8) != 0};
        for (const bool enabled : {false, true}) {
            tracker.Reset();
            const char* expected = !enabled ? "disabled" : modifiers.ctrl ? "ctrl" :
                                   modifiers.alt ? "alt" : modifiers.mouse ? "mouse-button" :
                                   modifiers.caps_lock ? "caps-lock" : "armed";
            QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(2000, false, enabled, modifiers)) == expected);
            QIQI_TEST_CHECK(tracker.IsCandidate() == (enabled && mask == 0));
        }

        tracker.Reset();
        tracker.OnKeyDown(2000, false, true, {});
        const char* reason = tracker.ReleaseReason(2100, modifiers);
        if (mask == 0) {
            QIQI_TEST_CHECK(reason == nullptr);
        } else {
            const char* expected = modifiers.mouse ? "mouse-button" : modifiers.ctrl ? "ctrl" :
                                   modifiers.alt ? "alt" : "caps-lock";
            QIQI_TEST_CHECK(reason && std::string_view(reason) == expected);
        }
        QIQI_TEST_CHECK(std::string_view(tracker.ReleaseReason(2351, modifiers)) == "timeout");
    }

    tracker.Reset();
    tracker.OnKeyDown(3000, false, true, {});
    QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(3100, true, true, {false, false, true})) ==
                    "repeat-mouse-button");
    QIQI_TEST_CHECK(!tracker.IsCandidate() && tracker.ElapsedMs(3100) == 100);
    tracker.OnKeyDown(3200, false, true, {});
    tracker.Disarm();
    QIQI_TEST_CHECK(!tracker.IsCandidate() && tracker.ElapsedMs(3250) == 50);
    QIQI_TEST_CHECK(std::string_view(tracker.ReleaseReason(3250, {})) == "no-candidate");
    tracker.Reset();
    tracker.OnKeyDown(3300, false, true, {});
    QIQI_TEST_CHECK(tracker.ReleaseReason(3400, {}) == nullptr);
    tracker.MarkTestKeyUpHandled();
    QIQI_TEST_CHECK(!tracker.IsCandidate() && tracker.IsAwaitingActualKeyUp());
    QIQI_TEST_CHECK(tracker.ConsumeActualKeyUp() && !tracker.IsAwaitingActualKeyUp());
    QIQI_TEST_CHECK(!tracker.ConsumeActualKeyUp());
    tracker.OnKeyDown(3500, false, true, {});
    tracker.MarkTestKeyUpHandled();
    QIQI_TEST_CHECK(tracker.IsAwaitingActualKeyUp());
    QIQI_TEST_CHECK(std::string_view(tracker.OnKeyDown(3600, false, true, {})) == "armed");
    QIQI_TEST_CHECK(!tracker.IsAwaitingActualKeyUp() && tracker.IsCandidate());
    tracker.Reset();
    tracker.OnKeyDown(3300, true, true, {});
    QIQI_TEST_CHECK(!tracker.IsCandidate());
    tracker.OnKeyDown(0, false, true, {});
    QIQI_TEST_CHECK(tracker.ReleaseReason(350, {}) == nullptr);
    QIQI_TEST_CHECK(std::string_view(tracker.ReleaseReason(351, {})) == "timeout");
}

void TestPreservedKeyRegistrationLifetime(gsl::not_null<QiQiTextService*> service) {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    auto manager = MakeComObject<MockTfThreadMgr>();
    const auto reset_counters = [&]() {
        manager->advise_key_sink_calls_ = 0;
        manager->unadvise_key_sink_calls_ = 0;
        manager->preserve_key_calls_ = 0;
        manager->unpreserve_key_calls_ = 0;
        manager->preserved_keys_.clear();
        manager->unpreserved_keys_.clear();
        manager->preserve_key_callback_ = {};
        manager->unpreserve_key_callback_ = {};
        manager->unadvise_key_sink_result_ = S_OK;
        manager->unpreserve_key_result_ = S_OK;
    };

    // 1. All succeed: exact 4 keys registered with client ID, unregistered on Deactivate, no duplicate on second Deactivate.
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 11) == S_OK);
    QIQI_TEST_CHECK(manager->advise_key_sink_calls_ == 1 && manager->key_sink_client_id_ == 11 && manager->key_event_sink_);
    QIQI_TEST_CHECK(manager->preserve_key_calls_ == 4 && manager->preserved_keys_.size() == 4);
    for (const auto& entry : manager->preserved_keys_) {
        QIQI_TEST_CHECK(entry.client_id == 11);
    }
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 4 && manager->preserved_keys_.empty());
    QIQI_TEST_CHECK(manager->unadvise_key_sink_calls_ == 1 && manager->last_unadvised_key_sink_client_id_ == 11 &&
                    !manager->key_event_sink_);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 4 && manager->unadvise_key_sink_calls_ == 1);

    // 2. Rollback when AdviseKeyEventSink or QueryInterface(ITfKeystrokeMgr) fails: no PreserveKey, UnpreserveKey, or UnadviseKeyEventSink.
    reset_counters();
    manager->fail_query_key_mgr_ = true;
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 12) == E_FAIL);
    manager->fail_query_key_mgr_ = false;
    QIQI_TEST_CHECK(manager->advise_key_sink_calls_ == 0 && manager->unadvise_key_sink_calls_ == 0);
    QIQI_TEST_CHECK(manager->preserve_key_calls_ == 0 && manager->unpreserve_key_calls_ == 0);

    manager->fail_key_sink_ = true;
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 12) == E_FAIL);
    manager->fail_key_sink_ = false;
    QIQI_TEST_CHECK(manager->advise_key_sink_calls_ == 1 && manager->unadvise_key_sink_calls_ == 0);
    QIQI_TEST_CHECK(manager->preserve_key_calls_ == 0 && manager->unpreserve_key_calls_ == 0);

    // 3. Partial success: TF_E_ALREADY_EXISTS and E_OUTOFMEMORY are NOT claimed as owned and NOT unpreserved on Deactivate.
    reset_counters();
    manager->preserve_key_callback_ = [&](TfClientId tid, REFGUID rguid, const TF_PRESERVEDKEY& pk) -> HRESULT {
        if (IsEqualGUID(rguid, kGuidPreservedKeyToggleMode)) {
            return TF_E_ALREADY_EXISTS;
        }
        if (IsEqualGUID(rguid, kGuidPreservedKeyTogglePunctuation)) {
            return E_OUTOFMEMORY;
        }
        manager->preserved_keys_.push_back({tid, rguid, pk});
        return S_OK;
    };
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 13) == S_OK);
    QIQI_TEST_CHECK(manager->preserve_key_calls_ == 4 && manager->preserved_keys_.size() == 2);
    // Preserved key dispatch remains functional.
    auto context = MakeComObject<MockTfContext>();
    BOOL eaten = FALSE;
    QIQI_TEST_CHECK(service->OnPreservedKey(context.Get(), kGuidPreservedKeyToggleFullWidth, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(service->OnPreservedKey(context.Get(), kGuidPreservedKeyToggleFullWidth, &eaten) == S_OK && eaten);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 2 && manager->preserved_keys_.empty());
    QIQI_TEST_CHECK(manager->unpreserved_keys_.size() == 2);
    QIQI_TEST_CHECK(IsEqualGUID(gsl::at(manager->unpreserved_keys_, 0).guid, kGuidPreservedKeyToggleFullWidth));
    QIQI_TEST_CHECK(IsEqualGUID(gsl::at(manager->unpreserved_keys_, 1).guid, kGuidPreservedKeyAddUserWord));
    QIQI_TEST_CHECK(manager->unadvise_key_sink_calls_ == 1 && manager->last_unadvised_key_sink_client_id_ == 13);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 2 && manager->unadvise_key_sink_calls_ == 1);

    // 4. All PreserveKey fail (e.g. TF_E_ALREADY_EXISTS / E_FAIL): key sink is still unadvised on Deactivate, 0 UnpreserveKey calls.
    reset_counters();
    manager->preserve_key_callback_ = [](TfClientId, REFGUID rguid, const TF_PRESERVEDKEY&) -> HRESULT {
        return IsEqualGUID(rguid, kGuidPreservedKeyToggleMode) ? TF_E_ALREADY_EXISTS : E_FAIL;
    };
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 14) == S_OK);
    QIQI_TEST_CHECK(manager->preserve_key_calls_ == 4 && manager->preserved_keys_.empty());
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 0 && manager->unadvise_key_sink_calls_ == 1);

    // 5. UnpreserveKey and UnadviseKeyEventSink failures on Deactivate still retire local ownership and allow clean reactivation.
    reset_counters();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 15) == S_OK);
    QIQI_TEST_CHECK(manager->preserved_keys_.size() == 4);
    manager->unpreserve_key_callback_ = [&](REFGUID rguid, const TF_PRESERVEDKEY&) -> HRESULT {
        return IsEqualGUID(rguid, kGuidPreservedKeyToggleFullWidth) ? CONNECT_E_NOCONNECTION : E_FAIL;
    };
    manager->unadvise_key_sink_result_ = E_FAIL;
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 4 && manager->unadvise_key_sink_calls_ == 1);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 4 && manager->unadvise_key_sink_calls_ == 1);

    // 6. QueryInterface(ITfKeystrokeMgr) failure during UninitKeyEventSink retires local ownership without retrying on second Deactivate,
    //    and subsequent reactivation succeeds cleanly.
    reset_counters();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 16) == S_OK);
    manager->fail_query_key_mgr_ = true;
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    manager->fail_query_key_mgr_ = false;
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 0 && manager->unadvise_key_sink_calls_ == 0);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 0 && manager->unadvise_key_sink_calls_ == 0);

    reset_counters();
    QIQI_TEST_CHECK(service->Activate(manager.Get(), 17) == S_OK);
    QIQI_TEST_CHECK(manager->preserve_key_calls_ == 4 && manager->preserved_keys_.size() == 4);
    QIQI_TEST_CHECK(service->Deactivate() == S_OK);
    QIQI_TEST_CHECK(manager->unpreserve_key_calls_ == 4 && manager->unadvise_key_sink_calls_ == 1);
}

} // namespace qiqi::test::service_cases
