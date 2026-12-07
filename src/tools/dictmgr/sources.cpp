// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/dictmgr/sources.h"

#include "tools/dictmgr/model.h"
#include "common/ui/controls.h"
#include "common/ui/configwnd.h"
#include "common/ui/dlgutil.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "common/ui/window.h"

#include <gsl/gsl>
#include <algorithm>
#include <array>
#include <format>
#include <memory>

namespace qiqi::dict_manager {
namespace {

constexpr std::wstring_view kSourcesClass =
    L"QiQiIMEImportSourcesWindow";

struct SourcesContext {
    explicit SourcesContext(DictManagerModel& value, UiLanguage ui) : model(value), language(ui) {}
    DictManagerModel& model;
    HINSTANCE instance = nullptr;
    UiLanguage language;
    FluentD2DThemeContext theme;
    ScopedGdiHandle<HFONT> font;
    ScopedImageList row_images;
    ScopedIcon small_icon;
    ScopedIcon big_icon;
    FluentToolWindowViewport viewport;
    ToolConfigSubscription config_subscription;
    dict_import::State state;
    HWND window = nullptr;
    bool owned = false;
    bool ready = false;
    bool updating = false;
    bool done = false;

    HWND Child(ImportSourcesControl id) const noexcept {
        return ::GetDlgItem(window, std::to_underlying(id));
    }
    const wchar_t* Text(const wchar_t* zh, const wchar_t* en) const noexcept {
        return LocalizedUiText(language, zh, en);
    }
    const dict_import::Source* Selected() const noexcept {
        const int row = ListView_GetNextItem(Child(ImportSourcesControl::List), -1, LVNI_SELECTED);
        return row >= 0 && gsl::narrow_cast<size_t>(row) < state.sources.size() ? &gsl::at(state.sources, row) : nullptr;
    }
    void Layout() noexcept {
        if (!ready) return;
        RECT client{};
        ::GetClientRect(window, &client);
        const int margin = theme.ScalePx(12), gap = theme.ScalePx(8);
        const int width = gsl::narrow_cast<int>(std::max(1L, client.right - 2 * margin));
        const int description = theme.ScalePx(72);
        const int input_height = FluentControlHeight(theme, 30);
        const int button_height = FluentControlHeight(theme, 34);
        const std::array button_widths{110, 180, 200, 90, 90};
        int x = 0, lines = 1;
        for (const auto preferred : button_widths) {
            const int size = std::min(width, theme.ScalePx(preferred));
            if (x != 0 && x + size > width) { ++lines; x = 0; }
            x += size + gap;
        }
        const int reserve = input_height + lines * (button_height + gap) + theme.ScalePx(64) + 3 * gap;
        const int list_top = margin + description + gap;
        const int content = std::max(gsl::narrow_cast<int>(client.bottom),
            list_top + theme.ScalePx(100) + reserve + margin);
        viewport.Configure(window, content, client.bottom);
        const auto move = [&](HWND control, int left, int top, int w, int h) {
            viewport.Move(control, left, top, std::max(1, w), std::max(1, h));
        };
        move(Child(ImportSourcesControl::Description), margin, margin, width, description);
        const int list_height = content - list_top - reserve - margin;
        move(Child(ImportSourcesControl::List), margin, list_top, width, list_height);
        const int name_top = list_top + list_height + gap;
        move(Child(ImportSourcesControl::Name), margin, name_top, width, input_height);
        int button_top = name_top + input_height + gap;
        x = margin;
        const std::array buttons{
            Child(ImportSourcesControl::Save), Child(ImportSourcesControl::Forget),
            Child(ImportSourcesControl::RemoveEntries),
            Child(ImportSourcesControl::Refresh), ::GetDlgItem(window, IDCANCEL)};
        for (size_t index = 0; index < buttons.size(); ++index) {
            const int size = std::min(width, theme.ScalePx(gsl::at(button_widths, index)));
            if (x != margin && x + size > margin + width) { button_top += button_height + gap; x = margin; }
            move(gsl::at(buttons, index), x, button_top, size, button_height);
            x += size + gap;
        }
        move(Child(ImportSourcesControl::Status), margin, button_top + button_height + gap, width, theme.ScalePx(64));
    }
    void Theme() noexcept {
        const std::array controls{Child(ImportSourcesControl::List), Child(ImportSourcesControl::Name)};
        std::ignore = ApplyToolWindowListAndControlsTheme(window, controls.front(), theme, controls);
    }
    void UpdateDisplay(UINT dpi) {
        const std::array lists{Child(ImportSourcesControl::List)};
        if (!UpdateToolWindowDisplay(window, theme, font, GetDisplayPreferences(LoadConfig()), dpi, language, lists)) {
            Report(E_FAIL);
            return;
        }
        std::ignore = SetFluentListRowHeight(lists.front(), theme, row_images);
        std::ignore = UpdateWindowBrandIcons(window, instance, theme, small_icon, big_icon);
        Layout();
        Theme();
    }
    void Report(HRESULT error) {
        std::ignore = log::CheckHResult(error, "Import source management");
        const auto message = std::format(L"{} (HRESULT=0x{:08X})",
            Text(L"操作未完成，请检查或刷新来源信息", L"Operation incomplete; check or refresh source information"),
            gsl::narrow_cast<unsigned int>(error));
        ::SetWindowTextW(Child(ImportSourcesControl::Status), message.c_str());
    }
    void SelectionChanged() {
        const auto* source = Selected();
        ::EnableWindow(Child(ImportSourcesControl::Name), source != nullptr);
        ::EnableWindow(Child(ImportSourcesControl::Save), source != nullptr);
        ::EnableWindow(Child(ImportSourcesControl::Forget), source != nullptr);
        ::EnableWindow(Child(ImportSourcesControl::RemoveEntries), source != nullptr);
        ::SetWindowTextW(Child(ImportSourcesControl::Name), source ? source->name.c_str() : L"");
        const auto message = source
            ? std::format(L"SHA-256: {}", Utf8ToWide(source->fingerprint))
            : std::wstring(Text(L"尚无来源记录；此前导入的词条来源未知。",
                L"No source records. Previously imported entries have unknown origins."));
        ::SetWindowTextW(Child(ImportSourcesControl::Status), message.c_str());
    }
    HRESULT Refresh() {
        const auto* selected = Selected();
        const auto selected_id = selected ? selected->id : std::wstring{};
        dict_import::State next;
        const HRESULT read = model.ReadImportSourcesResult(next);
        if (FAILED(read)) { Report(read); return read; }
        updating = true;
        const auto restore = gsl::finally([this]() noexcept { updating = false; });
        state = std::move(next);
        const HWND list = Child(ImportSourcesControl::List);
        ListView_DeleteAllItems(list);
        for (size_t row = 0; row < state.sources.size(); ++row) {
            const auto& source = gsl::at(state.sources, row);
            const FILETIME time{gsl::narrow_cast<DWORD>(source.last_import & 0xffffffff),
                gsl::narrow_cast<DWORD>(source.last_import >> 32)};
            SYSTEMTIME utc{};
            if (!::FileTimeToSystemTime(&time, &utc)) {
                const HRESULT error = LastErrorToHResult();
                Report(error);
                return error;
            }
            const auto protected_count = std::ranges::count_if(source.entries, [this](const dict_import::Entry& entry) {
                return state.protected_entries.contains(entry);
            });
            std::array<std::wstring, 6> cells{
                source.name, source.file_name,
                std::format(L"{:04}-{:02}-{:02} {:02}:{:02}", utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute),
                std::to_wstring(source.entries.size()), std::to_wstring(protected_count),
                std::to_wstring(source.import_count)};
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = gsl::narrow_cast<int>(row);
            item.pszText = cells.front().data();
            if (ListView_InsertItem(list, &item) < 0) { Report(E_FAIL); return E_FAIL; }
            for (size_t column = 1; column < cells.size(); ++column) {
                LVITEMW cell{};
                cell.iSubItem = gsl::narrow_cast<int>(column);
                cell.pszText = gsl::at(cells, column).data();
                if (!::SendMessageW(list, LVM_SETITEMTEXTW, item.iItem, reinterpret_cast<LPARAM>(&cell))) {
                    Report(E_FAIL);
                    return E_FAIL;
                }
            }
            if (source.id == selected_id) ListView_SetItemState(list, item.iItem, LVIS_SELECTED, LVIS_SELECTED);
        }
        if (!state.sources.empty() && ListView_GetSelectedCount(list) == 0) {
            ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        }
        SelectionChanged();
        return S_OK;
    }
    void RemoveSourceEntries(std::wstring_view source_id) {
        dict_import::RemovalPlan plan;
        const HRESULT preview = model.PreviewImportSourceRemovalResult(source_id, plan);
        if (FAILED(preview)) { Report(preview); return; }
        const auto removed_count = plan.removable.size();
        const auto message = std::vformat(
            Text(
                L"删除 {} 个此来源独占且未受保护的用户词条。\r\n保留 {} 个共享或受保护的词条。\r\n\r\n同时移除该来源记录，不删除系统词库或导入源文件。\r\n此操作不可撤销，建议先备份。是否继续？",
                L"Delete {} exclusive, unprotected user entries from this source.\r\nKeep {} shared or protected entries.\r\n\r\nAlso remove the source record. System dictionaries and the imported source file are not deleted.\r\nThis cannot be undone; back up first. Continue?"),
            std::make_wformat_args(removed_count, plan.retained));
        const int choice = ::MessageBoxW(
            window, message.c_str(),
            Text(L"按来源删除词条", L"Delete source entries"),
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (choice == 0) { Report(LastErrorToHResult()); return; }
        if (choice != IDYES) return;
        const HRESULT removed = model.RemoveImportSourceEntriesResult(source_id, plan.revision);
        const HRESULT refreshed = Refresh();
        if (FAILED(removed)) {
            std::ignore = log::CheckHResult(removed, "Import source entry removal");
            const auto failure = std::format(
                L"{} (HRESULT=0x{:08X})",
                removed == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH)
                    ? Text(L"词库或来源已变化，未按旧预览删除。请刷新后重新确认。",
                        L"The dictionary or sources changed; the old preview was not applied. Refresh and confirm again.")
                    : Text(L"操作未完成，词库可能已部分更新。请刷新并核对。",
                        L"Operation incomplete; dictionary data may have changed. Refresh and verify."),
                gsl::narrow_cast<unsigned int>(removed));
            ::SetWindowTextW(Child(ImportSourcesControl::Status), failure.c_str());
        } else if (SUCCEEDED(refreshed)) {
            const auto completed = std::vformat(
                Text(L"已删除 {} 个用户词条，保留 {} 个共享或受保护的词条，并移除来源记录。",
                    L"Deleted {} user entries, kept {} shared or protected entries, and removed the source record."),
                std::make_wformat_args(removed_count, plan.retained));
            ::SetWindowTextW(Child(ImportSourcesControl::Status), completed.c_str());
        }
    }
    void Command(int id) {
        if (id == IDCANCEL) { done = true; return; }
        if (id == std::to_underlying(ImportSourcesControl::Refresh)) { std::ignore = Refresh(); return; }
        const auto* source = Selected();
        if (!source) return;
        const auto source_id = source->id;
        if (id == std::to_underlying(ImportSourcesControl::RemoveEntries)) {
            RemoveSourceEntries(source_id);
            return;
        }
        HRESULT result = S_FALSE;
        if (id == std::to_underlying(ImportSourcesControl::Save)) {
            result = model.RenameImportSourceResult(
                source_id, ReadWindowTextString(Child(ImportSourcesControl::Name)));
        } else if (id == std::to_underlying(ImportSourcesControl::Forget)) {
            if (::MessageBoxW(window,
                    Text(L"只移除这条来源记录及其关联，不删除任何词条。继续？",
                        L"Remove this source record and its links without deleting any words. Continue?"),
                    Text(L"移除来源记录", L"Forget source record"),
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
            result = model.ForgetImportSourceResult(source_id);
        } else return;
        if (FAILED(result)) Report(result);
        else std::ignore = Refresh();
    }
};

LRESULT CALLBACK SourcesListProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
    UINT_PTR subclass, DWORD_PTR data) noexcept {
    const auto* context = reinterpret_cast<const SourcesContext*>(data);
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, SourcesListProcedure, subclass);
    } else if (message == WM_NOTIFY && context) {
        if (const auto drawn = TryCustomDrawDarkListViewHeader(window, lparam, context->font.Get(), context->theme)) {
            return *drawn;
        }
    }
    return ::DefSubclassProc(window, message, wparam, lparam);
}

LRESULT CALLBACK SourcesProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) noexcept {
    auto* context = BindOrGetWindowUserData<SourcesContext>(window, message, lparam);
    if (!context || message == WM_NCCREATE) return ::DefWindowProcW(window, message, wparam, lparam);
    try {
        if (context->ready && context->viewport.Handle(window, message, wparam, lparam, context->theme)) {
            context->Layout();
            if (message == WM_VSCROLL || message == WM_MOUSEWHEEL) return 0;
        }
        if (const auto handled = HandleFluentToolWindowMessage(
                window, message, wparam, lparam, context->theme, 0, 560, 440)) return *handled;
        switch (message) {
        case kToolConfigChangedMessage:
            context->config_subscription.RequestRefresh(window);
            return 0;
        case kToolConfigLoadedMessage:
            if (context->ready && context->config_subscription.CompleteRefresh(window, wparam, lparam)) {
                context->UpdateDisplay(context->theme.dpi);
            }
            return 0;
        case WM_SIZE: context->Layout(); return 0;
        case WM_COMMAND: if (context->ready) context->Command(LOWORD(wparam)); return 0;
        case WM_NOTIFY:
            if (context->ready && !context->updating && lparam) {
                const auto& header = *reinterpret_cast<const NMHDR*>(lparam);
                if (header.hwndFrom == context->Child(ImportSourcesControl::List) && header.code == LVN_ITEMCHANGED) {
                    const auto& changed = *reinterpret_cast<const NMLISTVIEW*>(lparam);
                    if ((changed.uOldState ^ changed.uNewState) & LVIS_SELECTED) context->SelectionChanged();
                }
            }
            return 0;
        case WM_KEYDOWN:
            if (wparam == VK_ESCAPE) context->done = true;
            else if (wparam == VK_TAB) {
                const HWND next = ::GetNextDlgTabItem(window, ::GetFocus(), (::GetKeyState(VK_SHIFT) & 0x8000) != 0);
                if (next) ::SetFocus(next);
            } else if (wparam == VK_RETURN) {
                const HWND focus = ::GetFocus();
                if (focus == context->Child(ImportSourcesControl::Name)) {
                    context->Command(std::to_underlying(ImportSourcesControl::Save));
                } else if (focus != context->Child(ImportSourcesControl::List)) ::SendMessageW(focus, BM_CLICK, 0, 0);
            }
            return 0;
        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_SETTINGCHANGE: if (context->ready) context->UpdateDisplay(context->theme.dpi); return 0;
        case WM_DPICHANGED:
            if (context->ready && lparam) {
                context->UpdateDisplay(HIWORD(wparam));
                const auto& bounds = *reinterpret_cast<const RECT*>(lparam);
                ::SetWindowPos(window, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                    bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        case WM_CLOSE: context->done = true; return 0;
        case WM_NCDESTROY:
            ::SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            if (context->owned) delete context;
            break;
        default: break;
        }
    } catch (const std::bad_alloc&) {
        try {
            context->Report(E_OUTOFMEMORY);
        } catch (...) {
            std::ignore = log::CheckHResult(
                E_OUTOFMEMORY,
                "Import source out-of-memory report");
        }
    } catch (const std::exception&) {
        try {
            context->Report(E_UNEXPECTED);
        } catch (...) {
            std::ignore = log::CheckHResult(
                E_UNEXPECTED,
                "Import source exception report");
        }
    }
    return ::DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

HRESULT CreateImportSourcesWindow(
    HINSTANCE instance, HWND owner, DictManagerModel& model, UiLanguage language, ScopedWindow& output) {
    auto context = std::make_unique<SourcesContext>(model, ResolveUiLanguage(language));
    context->instance = instance;
    if (!dialog_detail::RegisterDialogWindowClass(
            instance, kSourcesClass.data(), SourcesProcedure)) {
        return LastErrorToHResult();
    }
    const auto monitor = QueryActiveMonitor(owner);
    const auto bounds = ComputeCenteredToolWindowRect(monitor, 980, 560, monitor.dpi);
    ScopedWindow window(::CreateWindowExW(
        WS_EX_CONTROLPARENT, kSourcesClass.data(),
        context->Text(L"用户词条导入来源", L"User Entry Import Sources"),
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VSCROLL, bounds.left, bounds.top,
        bounds.right - bounds.left, bounds.bottom - bounds.top, owner, nullptr, instance, context.get()));
    if (!window) return LastErrorToHResult();
    context->window = window.Get();
    const auto preferences = GetDisplayPreferences(LoadConfig());
    if (!UpdateToolWindowDisplay(window.Get(), context->theme, context->font, preferences,
            ::GetDpiForWindow(window.Get()), context->language)) return E_FAIL;
    const auto add = [&](const wchar_t* type, const wchar_t* text, DWORD style, int id) {
        return CreateFluentChildControl(window.Get(), instance, context->font.Get(), &context->theme,
            type, text, style, 0, 0, 1, 1, id);
    };
    if (!add(L"STATIC", context->Text(
            L"来源关联保存在用户词库旁的 .qsrc 文件。“移除来源记录”不删词；“按来源删除词条”会先预览数量，仅删除独占且未受保护的用户词条。共享、既有和手工修改的词条保留。",
            L"Import links are stored in a .qsrc sidecar beside the user dictionary. Forgetting a source keeps its words. Deleting source entries previews counts and removes only exclusive, unprotected user entries; shared, existing and manually edited entries remain."),
            SS_LEFT, std::to_underlying(ImportSourcesControl::Description)) ||
        !add(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
            std::to_underlying(ImportSourcesControl::List)) ||
        !add(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, std::to_underlying(ImportSourcesControl::Name)) ||
        !add(L"BUTTON", context->Text(L"保存名称", L"Save name"), BS_OWNERDRAW | WS_TABSTOP,
            std::to_underlying(ImportSourcesControl::Save)) ||
        !add(L"BUTTON", context->Text(L"移除来源记录...", L"Forget source..."), BS_OWNERDRAW | WS_TABSTOP,
            std::to_underlying(ImportSourcesControl::Forget)) ||
        !add(L"BUTTON", context->Text(L"按来源删除词条...", L"Delete source entries..."), BS_OWNERDRAW | WS_TABSTOP,
            std::to_underlying(ImportSourcesControl::RemoveEntries)) ||
        !add(L"BUTTON", context->Text(L"刷新", L"Refresh"), BS_OWNERDRAW | WS_TABSTOP,
            std::to_underlying(ImportSourcesControl::Refresh)) ||
        !add(L"BUTTON", context->Text(L"关闭", L"Close"), BS_OWNERDRAW | WS_TABSTOP, IDCANCEL) ||
        !add(L"STATIC", L"", SS_LEFT, std::to_underlying(ImportSourcesControl::Status))) {
        return LastErrorToHResult();
    }
    const HWND list = context->Child(ImportSourcesControl::List);
    if (!::SetWindowSubclass(list, SourcesListProcedure, 1, reinterpret_cast<DWORD_PTR>(context.get()))) return E_FAIL;
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    std::ignore = SetFluentListRowHeight(list, context->theme, context->row_images);
    ::SendMessageW(context->Child(ImportSourcesControl::Name), EM_LIMITTEXT, 256, 0);
    const std::array columns{
        context->Text(L"名称", L"Name"), context->Text(L"源文件", L"Source file"),
        context->Text(L"最后导入 (UTC)", L"Last import (UTC)"), context->Text(L"关联词条", L"Linked words"),
        context->Text(L"受保护", L"Protected"), context->Text(L"导入次数", L"Imports")};
    constexpr std::array widths{230, 210, 170, 100, 90, 90};
    const HRESULT columns_result = InsertListViewColumns(list, columns, widths, context->theme);
    if (FAILED(columns_result)) return columns_result;
    context->ready = true;
    context->Theme();
    context->Layout();
    std::ignore = UpdateWindowBrandIcons(window.Get(), instance, context->theme, context->small_icon, context->big_icon);
    const HRESULT loaded = context->Refresh();
    if (FAILED(loaded)) return loaded;
    std::ignore = log::CheckHResult(context->config_subscription.Subscribe(window.Get()),
        "Import sources::SubscribeToConfigChanges", log::Level::warn);
    context->owned = true;
    context.release();
    output = std::move(window);
    return S_OK;
}

bool ShowImportSourcesDialog(HINSTANCE instance, HWND owner, DictManagerModel& model, UiLanguage language) {
    ScopedWindow window;
    const HRESULT created = CreateImportSourcesWindow(instance, owner, model, language, window);
    if (!log::CheckHResult(created, "Create import sources window")) return false;
    const auto* context = reinterpret_cast<const SourcesContext*>(::GetWindowLongPtrW(window.Get(), GWLP_USERDATA));
    return dialog_detail::RunModalDialogLoop(window.Get(), context->done, true);
}

} // namespace qiqi::dict_manager
