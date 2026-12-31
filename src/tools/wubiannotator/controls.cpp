// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/internal.h"

#include "common/config/config.h"
#include "common/support/RAII.h"
#include "common/ui/uiutil.h"

#include <commctrl.h>
#include <richedit.h>

#include <algorithm>

namespace qiqi::wubi_annotation {
namespace {

constexpr size_t kVisibleRootRows = 4;

} // namespace

HRESULT Window::RelabelWindowTitle() const {
    if (!dirty_) return ::SetWindowTextW(window_, Title()) ? S_OK : LastErrorToHResult();
    const auto title = std::wstring(Title()) + L" *";
    return ::SetWindowTextW(window_, title.c_str()) ? S_OK : LastErrorToHResult();
}

bool Window::CreateMenuBar() noexcept {
    ScopedMenu menu(::CreateMenu());
    if (!menu) {
        ReportCallbackError(LastErrorToHResult());
        return false;
    }
    ScopedMenu help(::CreatePopupMenu());
    if (!help) {
        ReportCallbackError(LastErrorToHResult());
        return false;
    }
    const auto id = gsl::narrow_cast<UINT>(std::to_underlying(Control::About));
    if (!::AppendMenuW(help.Get(), MF_STRING, id, T(L"关于...", L"&About...")) ||
        !::AppendMenuW(menu.Get(), MF_POPUP, reinterpret_cast<UINT_PTR>(help.Get()),
            T(L"帮助(&H)", L"&Help"))) {
        ReportCallbackError(LastErrorToHResult());
        return false;
    }
    const HMENU menu_handle = menu.Get();
    const HMENU help_handle = help.Get();
    std::ignore = help.Detach();
    if (!::SetMenu(window_, menu_handle)) {
        ReportCallbackError(LastErrorToHResult());
        return false;
    }
    menu_ = menu_handle;
    help_menu_ = help_handle;
    std::ignore = menu.Detach();
    if (!::DrawMenuBar(window_)) {
        ReportCallbackError(LastErrorToHResult());
        return false;
    }
    return true;
}

HRESULT Window::RelabelMenu() const noexcept {
    const auto id = gsl::narrow_cast<UINT>(std::to_underlying(Control::About));
    if (!::ModifyMenuW(menu_, 0, MF_BYPOSITION | MF_POPUP,
            reinterpret_cast<UINT_PTR>(help_menu_), T(L"帮助(&H)", L"&Help")) ||
        !::ModifyMenuW(help_menu_, id, MF_BYCOMMAND | MF_STRING, id, T(L"关于...", L"&About...")) ||
        !::DrawMenuBar(window_)) return LastErrorToHResult();
    return S_OK;
}

void Window::SetDirty(bool dirty) {
    if (dirty_ == dirty) return;
    dirty_ = dirty;
    if (const HRESULT hr = RelabelWindowTitle(); FAILED(hr)) {
        ReportCallbackError(hr, "Wubi annotator title update");
    }
}

void Window::UpdateProgress() {
    const auto counts = document_.CountByStatus();
    auto label = Format(L"未标注 {}  ·  部分标注 {}  ·  标注完整 {}  ·  总计 {}",
        L"Unmarked {}  ·  Partial {}  ·  Complete {}  ·  Total {}",
        counts.unmarked, counts.partial, counts.complete, document_.CharacterCount());
    if (label == progress_text_) return;
    if (!::SetWindowTextW(progress_, label.c_str())) {
        ReportCallbackError(LastErrorToHResult());
        return;
    }
    progress_text_ = std::move(label);
    Layout();
}

HRESULT Window::RelabelDraftName() const {
    const std::wstring label = draft_name_.empty()
        ? T(L"笔画数据按需下载并缓存", L"Stroke data is downloaded on demand and cached")
        : Format(L"草稿：{}", L"Draft: {}", draft_name_);
    return ::SetWindowTextW(source_, label.c_str()) ? S_OK : LastErrorToHResult();
}

void Window::SetDraftName(std::wstring name) {
    draft_name_ = std::move(name);
    if (const HRESULT hr = RelabelDraftName(); FAILED(hr)) ReportCallbackError(hr);
}

HWND Window::Child(const wchar_t* class_name, const wchar_t* text, DWORD style, Control id, DWORD ex) noexcept {
    const HWND result = ::CreateWindowExW(ex, class_name, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
        window_, reinterpret_cast<HMENU>(gsl::narrow_cast<INT_PTR>(std::to_underlying(id))), instance_, this);
    if (!result) std::ignore = Success(LastErrorToHResult(), "Wubi annotator child window");
    return result;
}

bool Window::CreateControls() {
    using enum Control;
    import_ = Child(WC_BUTTONW, L"", WS_TABSTOP, Import);
    export_ = Child(WC_BUTTONW, L"", WS_TABSTOP, Export);
    source_ = Child(WC_STATICW, L"", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX, DraftName);
    query_label_ = Child(WC_STATICW, L"", SS_CENTERIMAGE);
    query_ = Child(WC_EDITW, L"", WS_TABSTOP | ES_AUTOHSCROLL, Query, WS_EX_CLIENTEDGE);
    add_unmarked_ = Child(WC_BUTTONW, L"", WS_TABSTOP, AddUnmarked);
    filter_ = Child(WC_COMBOBOXW, L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, AnnotationFilter);
    list_ = Child(WC_LISTBOXW, L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
        Characters, WS_EX_CLIENTEDGE);
    drawing_ = Child(kCanvasClass.data(), L"", 0);
    root_title_ = Child(WC_STATICW, L"", SS_LEFT | SS_CENTERIMAGE, RootTitle);
    roots_ = Child(WC_LISTBOXW, L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
        LBS_OWNERDRAWFIXED | LBS_HASSTRINGS, Roots);
    codes_ = Child(WC_STATICW, L"", SS_LEFT);
    play_ = Child(WC_BUTTONW, L"", WS_TABSTOP, Play);
    next_ = Child(WC_BUTTONW, L"", WS_TABSTOP, Next);
    write_ = Child(WC_BUTTONW, L"", WS_TABSTOP, Write);
    edit_ = Child(WC_BUTTONW, L"", WS_TABSTOP, Edit);
    clear_ = Child(WC_BUTTONW, L"", WS_TABSTOP, Clear);
    step_ = Child(WC_EDITW, L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, StepText);
    data_label_ = Child(WC_STATICW, L"", SS_CENTERIMAGE);
    raw_ = Child(MSFTEDIT_CLASS, L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
        ES_AUTOVSCROLL | ES_NOHIDESEL, Data, WS_EX_CLIENTEDGE);
    progress_ = Child(WC_STATICW, L"", SS_RIGHT | SS_CENTERIMAGE, Progress);
    status_ = Child(WC_STATICW, L"", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX, StatusText);
    if (!import_ || !export_ || !source_ || !query_label_ || !query_ || !add_unmarked_ || !filter_ || !list_ ||
        !drawing_ || !root_title_ || !roots_ || !codes_ || !play_ || !next_ || !write_ || !edit_ || !clear_ || !step_ ||
        !data_label_ || !raw_ || !progress_ || !status_) return false;
    ::SendMessageW(query_, EM_SETLIMITTEXT, 32768, 0);
    ::SendMessageW(raw_, EM_EXLIMITTEXT, 0, 512 * 1024);
    const HRESULT labels = RelabelControls();
    if (FAILED(labels)) {
        std::ignore = Success(labels, "Wubi annotator initial language");
        return false;
    }
    UpdateFont();
    Status(T(L"输入文字筛选、添加未标注字，或导入草稿。", L"Filter characters, add unmarked characters, or import a draft."));
    UpdateProgress();
    RefreshDisplay();
    return true;
}

HRESULT Window::RelabelControls() const {
    if (const HRESULT hr = RelabelWindowTitle(); FAILED(hr)) return hr;
    if (const HRESULT hr = RelabelMenu(); FAILED(hr)) return hr;
    const std::array<std::pair<HWND, const wchar_t*>, 11> labels{{
        {import_, T(L"导入草稿…", L"Import draft...")},
        {export_, T(L"导出草稿…", L"Export draft...")},
        {query_label_, T(L"筛选单字", L"Find characters")},
        {add_unmarked_, T(L"添加未标注字", L"Add unmarked")},
        {root_title_, T(L"字根分组", L"Wubi root groups")},
        {play_, T(L"播放取码", L"Play take order")},
        {next_, T(L"取码单步", L"Step")},
        {write_, T(L"播放笔顺", L"Play stroke order")},
        {edit_, T(L"返回标注", L"Return to annotation")},
        {clear_, T(L"清除当前字标注", L"Clear current marks")},
        {data_label_, T(L"笔画数据", L"Stroke data")},
    }};
    for (const auto& [control, text] : labels) {
        if (!::SetWindowTextW(control, text)) return LastErrorToHResult();
    }
    const auto current = ::SendMessageW(filter_, CB_GETCURSEL, 0, 0);
    ::SendMessageW(filter_, CB_RESETCONTENT, 0, 0);
    for (const auto* label : {T(L"全部", L"All"), T(L"未标注", L"Unmarked"), T(L"有标注", L"Any marks"),
             T(L"部分标注", L"Partially marked"), T(L"标注完整", L"Complete")}) {
        if (::SendMessageW(filter_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label)) < 0) return E_OUTOFMEMORY;
    }
    if (::SendMessageW(filter_, CB_SETCURSEL, gsl::narrow_cast<WPARAM>(std::max<LRESULT>(current, 0)), 0) == CB_ERR) {
        return E_FAIL;
    }
    return RelabelDraftName();
}

void Window::RefreshLanguage() {
    if (!status_ || close_after_load_) return;
    if (pending_.valid()) {
        language_refresh_pending_ = true;
        return;
    }
    language_refresh_pending_ = false;
    const auto resolved = ResolveUiLanguage(LoadConfig().ui_language);
    if (resolved == language_) return;
    language_ = resolved;
    const HRESULT labels = RelabelControls();
    if (FAILED(labels)) Report({labels, L"无法更新界面文字。", L"Could not update the interface text.", {}},
        "Wubi annotator update UI language");
    else Status(T(L"界面语言已更新。", L"Interface language updated."));
    UpdateFont();
    RefreshRootGroups();
    RefreshDisplay();
    UpdateProgress();
}

void Window::UpdateFont() noexcept {
    LOGFONTW face{};
    if (!TryGetLocalizedUiFont(language_, face)) {
        ReportCallbackError(E_FAIL);
        return;
    }
    auto font = CreateUiFont(face, Scale(15));
    if (!font) {
        ReportCallbackError(LastErrorToHResult());
        return;
    }
    SetChildUiFonts(window_, font.Get());
    font_ = std::move(font);
}

int Window::Scale(int value) const noexcept { return ScalePxByDpi(value, dpi_); }

void Window::Layout() const noexcept {
    if (!status_) return;
    RECT client{};
    if (!::GetClientRect(window_, &client)) return;
    const int margin = Scale(12), gap = Scale(8), row = Scale(30);
    const int width = gsl::narrow_cast<int>(client.right), height = gsl::narrow_cast<int>(client.bottom);
    const auto move = [&](HWND hwnd, int x, int y, int w, int h) noexcept {
        // Moving the right pane can temporarily overlap another child's old bounds.
        if (!::SetWindowPos(hwnd, nullptr, x, y, std::max(w, 1), std::max(h, 1),
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOREDRAW)) {
            std::ignore = Success(LastErrorToHResult(), "Wubi annotator layout");
        }
    };
    const int button = Scale(138);
    move(import_, margin, margin, button, row);
    move(export_, margin + button + gap, margin, button, row);
    move(source_, margin + (button + gap) * 2, margin, width - margin * 2 - (button + gap) * 2, row);
    const int second = margin + row + gap;
    const int label = Scale(110);
    const int filter_left = width - margin - button;
    const int add_left = filter_left - gap - button;
    move(query_label_, margin, second, label, row);
    move(query_, margin + label, second, add_left - gap - margin - label, row);
    move(add_unmarked_, add_left, second, button, row);
    move(filter_, filter_left, second, button, Scale(180));
    const int top = second + row + gap;
    const int bottom = height - margin - gap - row;
    const int list_width = Scale(110);
    const int canvas_left = margin + list_width + gap;
    const int right_width = std::max(Scale(305), width * 39 / 100);
    const int right = width - margin - right_width;
    const int canvas_width = right - gap - canvas_left;
    const int columns = std::max(1, canvas_width / Scale(42));
    const int number_rows = (gsl::narrow_cast<int>(StrokeCount()) + columns - 1) / columns;
    const int numbers_top = bottom - number_rows * row;
    move(list_, margin, top, list_width, bottom - top);
    move(drawing_, canvas_left, top, canvas_width, numbers_top - top);
    for (size_t i = 0; i < StrokeCount() && i < numbers_.size(); ++i) {
        const int index = gsl::narrow_cast<int>(i);
        move(gsl::at(numbers_, i), canvas_left + (index % columns) * Scale(42),
            numbers_top + (index / columns) * row, Scale(37), row - Scale(3));
    }
    const int title_height = Scale(24);
    const int root_y = top + title_height;
    const size_t root_count = selected_ ? selected_->split.roots.size() : 1;
    const int roots_height = Scale(kRootRowHeight) * gsl::narrow_cast<int>(std::min(root_count, kVisibleRootRows));
    move(root_title_, right, top, right_width, title_height);
    move(roots_, right, root_y, right_width, roots_height);
    const int codes_y = root_y + roots_height + gap;
    move(codes_, right, codes_y, right_width, Scale(72));
    const int buttons_y = codes_y + Scale(74);
    const int third = (right_width - gap * 2) / 3;
    move(play_, right, buttons_y, third, row);
    move(next_, right + third + gap, buttons_y, third, row);
    move(write_, right + (third + gap) * 2, buttons_y, third, row);
    const int half = (right_width - gap) / 2;
    move(edit_, right, buttons_y + row + gap, half, row);
    move(clear_, right + half + gap, buttons_y + row + gap, right_width - half - gap, row);
    const int step_y = buttons_y + row * 2 + gap * 2;
    const int step_height = Scale(60);
    const int raw_y = step_y + step_height + Scale(26);
    move(step_, right, step_y, right_width, step_height);
    move(data_label_, right, step_y + step_height, right_width, Scale(24));
    move(raw_, right, raw_y, right_width, bottom - raw_y);
    int progress_width = Scale(400);
    if (!progress_text_.empty()) {
        const ScopedWindowDC dc(progress_);
        const ScopedSelectObject selected(dc.Get(), font_.Get());
        SIZE extent{};
        if (dc && selected && ::GetTextExtentPoint32W(
                dc.Get(), progress_text_.data(), gsl::narrow_cast<int>(progress_text_.size()), &extent)) {
            progress_width = gsl::narrow_cast<int>(extent.cx) + Scale(4);
        } else {
            std::ignore = Success(LastErrorToHResult(), "Wubi annotator status count measurement");
        }
    }
    progress_width = std::min(progress_width, std::max(1, width - margin * 2 - gap - Scale(100)));
    const int progress_left = width - margin - progress_width;
    move(status_, margin, bottom + gap, progress_left - gap - margin, row);
    move(progress_, progress_left, bottom + gap, progress_width, row);
    if (!::RedrawWindow(window_, &client, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN)) {
        std::ignore = Success(E_FAIL, "Wubi annotator layout redraw");
    }
}

void Window::UpdateNumbers() {
    while (numbers_.size() < StrokeCount()) {
        const auto number = std::to_wstring(numbers_.size() + 1);
        const HWND control = Child(WC_BUTTONW, number.c_str(), WS_TABSTOP,
            Control{std::to_underlying(Control::FirstStroke) + gsl::narrow_cast<int>(numbers_.size())});
        if (!control) break;
        ::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_.Get()), FALSE);
        numbers_.push_back(control);
    }
    for (size_t i = 0; i < numbers_.size(); ++i) {
        ::ShowWindow(gsl::at(numbers_, i), i < StrokeCount() ? SW_SHOWNA : SW_HIDE);
    }
}

void Window::UpdateControls() {
    const bool available = !pending_.valid();
    const bool ready = available && selected_.has_value();
    const bool editing = ready && mode_ == Mode::Edit;
    ::EnableWindow(query_, available || loading_draft_name_.empty());
    for (HWND control : {list_, import_, add_unmarked_}) ::EnableWindow(control, available);
    for (HWND control : {filter_, export_}) ::EnableWindow(control, available && !document_.Worklist().empty());
    for (HWND button : {play_, next_, write_}) ::EnableWindow(button, ready);
    ::EnableWindow(edit_, ready && !editing);
    ::EnableWindow(clear_, editing && document_.HasMarks(selected_->character));
    ::EnableWindow(roots_, editing);
    for (HWND number : numbers_) ::EnableWindow(number, editing);
    RefreshCanvasCursor();
}

} // namespace qiqi::wubi_annotation
