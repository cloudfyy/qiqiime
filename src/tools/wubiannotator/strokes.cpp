// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/internal.h"

#include "common/ui/dlgutil.h"
#include "common/ui/uiutil.h"

#include <richedit.h>

#include <algorithm>
#include <exception>
#include <new>

namespace qiqi::wubi_annotation {
namespace {

constexpr ULONGLONG kTakeStepMs = 750;
constexpr ULONGLONG kWriteStepMs = 520;

} // namespace

LRESULT CALLBACK Window::CanvasProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) noexcept {
    auto* self = Context(hwnd, message, lp);
    if (!self) return message == WM_NCCREATE ? FALSE : ::DefWindowProcW(hwnd, message, wp, lp);
    try {
        if (message == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && self->SetCanvasCursor()) return TRUE;
        if (message == WM_ERASEBKGND) return 1;
        if (message == WM_PAINT) {
            const ScopedPaintDC paint(hwnd);
            RECT bounds{};
            if (!paint.Get() || !::GetClientRect(hwnd, &bounds)) {
                self->ReportCallbackError(LastErrorToHResult());
                return 0;
            }
            const HRESULT hr = self->canvas_.Draw(paint.Get(), bounds,
                std::span<const COLORREF>(self->colors_).first(self->StrokeCount()), self->Writing(),
                self->selected_strokes_, self->recent_stroke_);
            if (hr == D2DERR_RECREATE_TARGET) {
                std::ignore = ::InvalidateRect(hwnd, nullptr, FALSE);
            } else if (FAILED(hr)) {
                ::FillRect(paint.Get(), &bounds, ::GetSysColorBrush(COLOR_WINDOW));
                self->ReportCallbackError(hr);
            }
            return 0;
        }
        if (message == WM_RBUTTONUP || message == WM_MBUTTONUP) {
            self->MoveRootGroup(message == WM_RBUTTONUP);
            return 0;
        }
        if (message == WM_LBUTTONUP && self->selected_) {
            if (self->mode_ != Mode::Edit) {
                self->ResumeEditing();
                return 0;
            }
            RECT bounds{};
            if (!::GetClientRect(hwnd, &bounds)) {
                self->ReportCallbackError(LastErrorToHResult());
                return 0;
            }
            unsigned stroke = 0;
            const HRESULT hr = self->canvas_.HitTest(bounds, PointFromLParam(lp), stroke);
            if (hr == S_OK) self->Assign(stroke);
            else if (FAILED(hr)) self->ReportCallbackError(hr);
            return 0;
        }
    } catch (const std::bad_alloc&) {
        self->ReportCallbackError(E_OUTOFMEMORY);
        return 0;
    } catch (const std::exception&) {
        self->ReportCallbackError(E_FAIL);
        return 0;
    }
    return ::DefWindowProcW(hwnd, message, wp, lp);
}

size_t Window::StrokeCount() const noexcept { return selected_ ? selected_->glyph->paths.size() : 0; }

bool Window::CanChooseRoot() const noexcept {
    return !pending_.valid() && selected_ && mode_ == Mode::Edit && root_ < selected_->split.roots.size();
}

void Window::MoveRootGroup(bool next) {
    if (!CanChooseRoot()) return;
    if (next ? root_ + 1 >= selected_->split.roots.size() : root_ == 0) return;
    const size_t index = next ? root_ + 1 : root_ - 1;
    if (SelectRootGroup(gsl::narrow_cast<LRESULT>(index))) UpdateEditingRoot(index);
}

bool Window::SelectRootGroup(LRESULT index) noexcept {
    const LRESULT selection = ::SendMessageW(roots_, LB_SETCURSEL, gsl::narrow_cast<WPARAM>(index), 0);
    if (index == LB_ERR) return true; // Clearing the selection also returns LB_ERR.
    if (selection == LB_ERR) {
        ReportCallbackError(E_FAIL, "Wubi annotator select root group");
        return false;
    }
    if (const HRESULT hr = RevealFollowingRootGroup(selection); FAILED(hr)) {
        ReportCallbackError(hr, "Wubi annotator scroll root groups");
    }
    return true;
}

HRESULT Window::RevealFollowingRootGroup(LRESULT index) const noexcept {
    const LRESULT count = ::SendMessageW(roots_, LB_GETCOUNT, 0, 0);
    if (count == LB_ERR) return E_FAIL;
    if (index + 1 >= count) return S_OK;
    RECT bounds{};
    if (!::GetClientRect(roots_, &bounds)) return LastErrorToHResult();
    const LRESULT row_height = ::SendMessageW(roots_, LB_GETITEMHEIGHT, 0, 0);
    if (row_height <= 0) return E_FAIL;
    const LRESULT visible_rows = (bounds.bottom - bounds.top) / row_height;
    if (visible_rows < 2) return S_OK;
    const LRESULT top = ::SendMessageW(roots_, LB_GETTOPINDEX, 0, 0);
    const LRESULT required_top = index - visible_rows + 2;
    if (top == LB_ERR || (required_top > top &&
        ::SendMessageW(roots_, LB_SETTOPINDEX, gsl::narrow_cast<WPARAM>(required_top), 0) == LB_ERR)) return E_FAIL;
    return S_OK;
}

void Window::UpdateEditingRoot(size_t index) {
    if (index >= selected_->split.roots.size() || index == root_) return;
    root_ = index;
    UpdateColors();
    if (!::InvalidateRect(drawing_, nullptr, FALSE)) ReportCallbackError(E_FAIL);
    RefreshCanvasCursor();
}

void Window::UpdateRecentStrokeCaption(std::optional<size_t> stroke) {
    if (displayed_recent_stroke_ == stroke) return;
    const auto set_caption = [this](size_t index, bool recent) {
        auto label = std::to_wstring(index + 1);
        if (recent) label.push_back(L'*');
        if (::SetWindowTextW(gsl::at(numbers_, index), label.c_str())) return true;
        ReportCallbackError(LastErrorToHResult());
        return false;
    };
    if (displayed_recent_stroke_ && !set_caption(*displayed_recent_stroke_, false)) return;
    displayed_recent_stroke_.reset();
    if (stroke && set_caption(*stroke, true)) displayed_recent_stroke_ = stroke;
}

void Window::RefreshRootGroups(bool reset_to_first) {
    const LRESULT top = reset_to_first ? 0 : ::SendMessageW(roots_, LB_GETTOPINDEX, 0, 0);
    const LRESULT selection = reset_to_first ? 0 : ::SendMessageW(roots_, LB_GETCURSEL, 0, 0);
    ::SendMessageW(roots_, WM_SETREDRAW, FALSE, 0);
    const auto redraw = gsl::finally([this]() noexcept {
        ::SendMessageW(roots_, WM_SETREDRAW, TRUE, 0);
        std::ignore = ::InvalidateRect(roots_, nullptr, TRUE);
    });
    ::SendMessageW(roots_, LB_RESETCONTENT, 0, 0);
    if (!selected_) return;
    const auto& split = selected_->split;
    const auto& marks = document_.Marks(*selected_);
    for (size_t i = 0; i < split.roots.size(); ++i) {
        const bool taken = std::ranges::find(split.take_order, i) != split.take_order.end();
        const auto label = Format(L"{} · {} 笔{}", L"{} · {} strokes{}",
            gsl::at(split.roots, i), gsl::at(marks, i).size(), taken ? L"" : T(L" · 不取", L" · skipped"));
        const LRESULT entry = ::SendMessageW(roots_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (entry < 0) {
            ReportCallbackError(entry == LB_ERRSPACE ? E_OUTOFMEMORY : E_FAIL);
            break;
        }
    }
    const auto count = ::SendMessageW(roots_, LB_GETCOUNT, 0, 0);
    if (selection >= 0 && selection < count &&
        ::SendMessageW(roots_, LB_SETCURSEL, gsl::narrow_cast<WPARAM>(selection), 0) == LB_ERR) {
        ReportCallbackError(E_FAIL);
    }
    if (top >= 0 && top < count &&
        ::SendMessageW(roots_, LB_SETTOPINDEX, gsl::narrow_cast<WPARAM>(top), 0) == LB_ERR) {
        ReportCallbackError(E_FAIL);
    }
}

void Window::PaintRootGroup(const DRAWITEMSTRUCT& item) {
    const HDC dc = item.hDC;
    if (!::FillRect(dc, &item.rcItem, ::GetSysColorBrush(COLOR_WINDOW))) {
        ReportCallbackError(E_FAIL);
        return;
    }
    if (item.itemID == UINT_MAX) return;
    const LRESULT length = ::SendMessageW(roots_, LB_GETTEXTLEN, item.itemID, 0);
    if (length == LB_ERR) {
        ReportCallbackError(E_FAIL);
        return;
    }
    std::wstring label(gsl::narrow_cast<size_t>(length) + 1, L'\0');
    const LRESULT copied = ::SendMessageW(roots_, LB_GETTEXT, item.itemID, reinterpret_cast<LPARAM>(label.data()));
    if (copied == LB_ERR) {
        ReportCallbackError(E_FAIL);
        return;
    }
    label.resize(gsl::narrow_cast<size_t>(copied));

    const bool active = (item.itemState & ODS_SELECTED) != 0;
    RECT bounds = item.rcItem;
    ::InflateRect(&bounds, -Scale(1), -Scale(2));
    if (!::FrameRect(dc, &bounds, ::GetSysColorBrush(active ? COLOR_HIGHLIGHT : COLOR_3DSHADOW))) {
        ReportCallbackError(E_FAIL);
        return;
    }
    const ScopedSaveDC saved(dc);
    const ScopedSelectObject brush(dc, ::GetStockObject(DC_BRUSH));
    const ScopedSelectObject pen(dc, ::GetStockObject(NULL_PEN));
    const int diameter = Scale(10);
    const LONG left = bounds.left + Scale(8);
    const LONG top = bounds.top + (bounds.bottom - bounds.top - diameter) / 2;
    if (!saved || !brush || !pen || ::SetDCBrushColor(dc, RootColor(item.itemID)) == CLR_INVALID ||
        !::Ellipse(dc, left, top, left + diameter, top + diameter)) {
        ReportCallbackError(E_FAIL);
        return;
    }
    RECT text = bounds;
    text.left = left + diameter + Scale(6);
    text.right -= Scale(6);
    const COLORREF text_color = ::GetSysColor((item.itemState & ODS_DISABLED) ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT);
    dialog_detail::DrawDialogText(dc, font_.Get(), text_color,
        text, label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if ((item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
        ::InflateRect(&bounds, -Scale(2), -Scale(2));
        if (!::DrawFocusRect(dc, &bounds)) ReportCallbackError(E_FAIL);
    }
}

std::wstring Window::EditingDetails(const Selection& selection) const {
    const auto& split = selection.split;
    const auto& marks = document_.Marks(selection);
    const auto coverage = document_.Coverage(selection.character);
    const auto* state = coverage.status == AnnotationStatus::Complete ? T(L"标注完整", L"Complete") :
        coverage.status == AnnotationStatus::Partial ? T(L"部分标注", L"Partially marked") : T(L"未标注", L"Unmarked");
    const auto coded = std::ranges::count_if(split.take_order,
        [&](size_t index) { return !gsl::at(marks, index).empty(); });
    auto details = Format(L"{}：{}/{} 个取码字根已分组（未复核草稿）",
        L"{}: {}/{} coded roots marked (unreviewed draft)", state, coded, split.take_order.size());
    const auto list_missing = [this](const std::bitset<kMaxStrokes>& missing, const auto& label) {
        std::wstring list;
        for (size_t i = 0; i < missing.size(); ++i) {
            if (!missing.test(i)) continue;
            if (!list.empty()) list.append(T(L"、", L", "));
            list.append(label(i));
        }
        return list;
    };
    if (coverage.missing_roots.any()) {
        const auto groups = list_missing(coverage.missing_roots, [&](size_t i) {
            return Format(L"第 {} 组 {}", L"#{} {}", i + 1, gsl::at(split.roots, i));
        });
        details.append(Format(L"\r\n缺少字根分组：{}", L"\r\nEmpty root groups: {}", groups));
    }
    if (coverage.missing_strokes.any()) {
        const auto strokes = list_missing(coverage.missing_strokes, [](size_t i) { return std::to_wstring(i + 1); });
        details.append(Format(L"\r\n未分组笔画：{}", L"\r\nUnassigned strokes: {}", strokes));
    }
    if (coverage.exceeds_root_limit) {
        details.append(T(L"\r\n字根数超出图形包上限。", L"\r\nToo many root groups for the glyph pack."));
    }
    if (recent_stroke_) {
        details.append(Format(L"\r\n刚标注：第 {} 笔", L"\r\nJust marked: stroke {}", *recent_stroke_ + 1));
    }
    return details;
}

void Window::RefreshDisplay() {
    UpdateControls();
    const bool editing = mode_ == Mode::Edit;
    UpdateRecentStrokeCaption(editing && recent_stroke_ && *recent_stroke_ < numbers_.size()
        ? recent_stroke_ : std::nullopt);
    if (selected_) {
        const auto& split = selected_->split;
        const auto subtitle = Format(L"全码 {}  简码 {}\r\n{}", L"Full {}  Short {}\r\n{}",
            split.text.full_code, split.text.short_code, split.text.note);
        ::SetWindowTextW(codes_, subtitle.c_str());
        const size_t focus = editing ? root_ :
            (mode_ == Mode::Take && step_index_ < split.take_order.size() ?
                gsl::at(split.take_order, step_index_) : split.roots.size());
        const LRESULT root_selection = focus < split.roots.size() ? gsl::narrow_cast<LRESULT>(focus) : LB_ERR;
        if (::SendMessageW(roots_, LB_GETCURSEL, 0, 0) != root_selection) {
            std::ignore = SelectRootGroup(root_selection);
        }
        std::wstring details;
        if (editing) details = EditingDetails(*selected_);
        else if (mode_ == Mode::Writing) details = step_index_ == StrokeCount()
            ? T(L"笔顺播放完成。", L"Stroke order complete.")
            : Format(L"书写第 {}/{} 笔", L"Writing stroke {}/{}", step_index_ + 1, StrokeCount());
        else if (focus < split.roots.size()) details = std::format(L"{} · {}", step_index_ + 1, gsl::at(split.roots, focus));
        else details = Format(L"末笔识别键 {}（无额外笔画）", L"Last-stroke identifier {} (no extra stroke)",
            split.text.identifier_key);
        if (!editing) details.append(T(L"\r\n按 Esc 或选择「返回标注」。", L"\r\nPress Esc or choose Return to annotation."));
        if (!::SetWindowTextW(step_, details.c_str())) ReportCallbackError(LastErrorToHResult());
    } else {
        ::SetWindowTextW(codes_, L"");
        if (!::SetWindowTextW(step_, L"")) ReportCallbackError(LastErrorToHResult());
    }
    UpdateColors();
    ::InvalidateRect(drawing_, nullptr, FALSE);
}

void Window::UpdateColors() {
    colors_.fill(::GetSysColor(COLOR_GRAYTEXT));
    selected_strokes_.reset();
    if (!selected_) return;
    if (mode_ == Mode::Writing) {
        std::fill_n(colors_.begin(), step_index_, ::GetSysColor(COLOR_WINDOWTEXT));
        return;
    }
    const auto& marks = document_.Marks(*selected_);
    const auto& order = selected_->split.take_order;
    for (size_t i = 0; i < marks.size(); ++i) {
        if (mode_ == Mode::Take && (step_index_ >= order.size() || gsl::at(order, step_index_) != i)) continue;
        for (const auto stroke : gsl::at(marks, i)) {
            gsl::at(colors_, stroke - 1) = RootColor(i);
            if (mode_ == Mode::Edit && i == root_) selected_strokes_.set(stroke - 1);
        }
    }
}

void Window::Highlight(unsigned stroke) noexcept {
    CHARFORMAT2W format{};
    format.cbSize = sizeof(format);
    format.dwMask = CFM_COLOR | CFM_BACKCOLOR;
    format.dwEffects = CFE_AUTOCOLOR | CFE_AUTOBACKCOLOR;
    ::SendMessageW(raw_, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&format));
    const auto& ranges = gsl::at(selected_->glyph->raw_ranges, stroke - 1);
    format.dwEffects = 0;
    format.crTextColor = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
    format.crBackColor = ::GetSysColor(COLOR_HIGHLIGHT);
    for (const auto range : ranges) {
        CHARRANGE selection{range.start, range.end};
        ::SendMessageW(raw_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        ::SendMessageW(raw_, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&format));
    }
    if (!ranges.empty()) {
        CHARRANGE anchor{ranges.front().start, ranges.front().start};
        ::SendMessageW(raw_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&anchor));
        ::SendMessageW(raw_, EM_SCROLLCARET, 0, 0);
    }
}

void Window::Assign(unsigned stroke) {
    if (pending_.valid() || !selected_ || mode_ != Mode::Edit || stroke < 1 || stroke > StrokeCount()) return;
    const auto old_status = document_.Coverage(selected_->character).status;
    const size_t index = stroke - 1;
    if (document_.Toggle(*selected_, root_, stroke)) recent_stroke_ = index;
    else if (recent_stroke_ == index) recent_stroke_.reset();
    SetDirty(true);
    const auto status = document_.Coverage(selected_->character).status;
    if (old_status != status) {
        UpdateProgress();
        RefreshList(selected_->character, true);
    }
    RefreshRootGroups();
    RefreshDisplay();
    Highlight(stroke);
}

void Window::StopTimer() noexcept {
    if (timer_running_) {
        if (!::KillTimer(window_, kPlaybackTimer)) std::ignore = Success(LastErrorToHResult(), "Wubi playback timer");
        timer_running_ = false;
    }
}

void Window::StopPlayback() noexcept {
    StopTimer();
    mode_ = Mode::Edit;
    step_index_ = 0;
}

void Window::ResumeEditing() {
    if (mode_ == Mode::Edit) return;
    const bool return_button_focused = ::GetFocus() == edit_;
    StopPlayback();
    RefreshDisplay();
    if (return_button_focused) {
        ::SetLastError(ERROR_SUCCESS);
        std::ignore = ::SetFocus(roots_);
        const DWORD error = ::GetLastError();
        if (::GetFocus() != roots_) {
            ReportCallbackError(Win32ErrorToHResult(error), "Wubi annotator resume focus");
        }
    }
}

size_t Window::TakeSteps() const noexcept {
    return selected_->split.take_order.size() + (selected_->split.text.identifier_key == L'\0' ? 0u : 1u);
}

void Window::PlayMode(Mode mode) {
    StopPlayback();
    if (!selected_) return;
    mode_ = mode;
    started_ = ::GetTickCount64();
    timer_running_ = ::SetTimer(window_, kPlaybackTimer, mode == Mode::Take ? kTakeStepMs : 16, nullptr) != 0;
    if (!timer_running_) {
        mode_ = Mode::Edit;
        ReportCallbackError(LastErrorToHResult());
    }
    RefreshDisplay();
}

std::optional<WritingStroke> Window::Writing() const noexcept {
    if (mode_ != Mode::Writing || step_index_ >= StrokeCount()) return std::nullopt;
    const auto elapsed = ::GetTickCount64() - started_;
    const auto in_step = elapsed > step_index_ * kWriteStepMs ? elapsed - step_index_ * kWriteStepMs : 0;
    return WritingStroke{step_index_, gsl::narrow_cast<float>(std::min<ULONGLONG>(in_step, kWriteStepMs)) /
        gsl::narrow_cast<float>(kWriteStepMs)};
}

void Window::Tick() {
    if (!selected_ || !timer_running_) return;
    if (mode_ == Mode::Take) {
        if (step_index_ + 1 >= TakeSteps()) StopTimer();
        else ++step_index_;
        RefreshDisplay();
    } else if (mode_ == Mode::Writing) {
        const auto next = std::min<ULONGLONG>(StrokeCount(), (::GetTickCount64() - started_) / kWriteStepMs);
        if (next != step_index_) {
            step_index_ = gsl::narrow_cast<size_t>(next);
            if (step_index_ == StrokeCount()) StopTimer();
            RefreshDisplay();
        } else {
            ::InvalidateRect(drawing_, nullptr, FALSE);
        }
    }
}

} // namespace qiqi::wubi_annotation
