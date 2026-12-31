// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/canvas.h"

#include "common/config/config.h"
#include "common/support/comobj.h"
#include "common/ui/configwnd.h"
#include "common/ui/dlgutil.h"
#include "common/ui/window.h"

#include <richedit.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <future>
#include <new>
#include <variant>

namespace qiqi::wubi_annotation {
namespace {

constexpr std::wstring_view kWindowClass = L"QiQiIMEWubiAnnotator";
constexpr std::wstring_view kCanvasClass = L"QiQiIMEWubiAnnotatorCanvas";
constexpr std::wstring_view kDefaultDraftName = L"wubi-stroke-draft.json";
constexpr UINT_PTR kPlaybackTimer = 1;
constexpr UINT_PTR kLoadTimer = 2;
constexpr ULONGLONG kTakeStepMs = 750;
constexpr ULONGLONG kWriteStepMs = 520;
constexpr size_t kUnmarkedBatchSize = 20;
constexpr int kRootRowHeight = 26;
constexpr size_t kVisibleRootRows = 4;

enum class Control : int {
    Cancel = IDCANCEL,
    Import = 101, Export, Query, AnnotationFilter, Characters, Roots,
    Play, Next, Write, Edit, Clear, Data, AddUnmarked, Progress, DraftName, StatusText, RootTitle, StepText,
    FirstStroke = 1000
};
enum class Mode { Edit, Take, Writing };
enum class WorklistFilter : int { All, Unmarked, Marked, Partial, Complete };
enum class DraftImportMode { Manual, Startup };

struct DraftResume {
    std::wstring character;
    WorklistFilter filter = WorklistFilter::All;
};

using LoadResult = std::variant<Result<Selection>, Result<DraftResume>>;

bool Success(HRESULT hr, std::string_view operation) noexcept {
    return log::CheckHResult(hr, operation, log::Level::warn, {.keyword = log::Keyword::UI});
}

class Window final {
public:
    explicit Window(HINSTANCE instance) noexcept : instance_(instance) {}
    ~Window() {
        std::ignore = load_stop_.request_stop();
    }
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    int Run(int show, std::filesystem::path table) {
        language_ = ResolveUiLanguage(LoadConfig().ui_language);
        std::filesystem::path data_file;
        if (table.empty()) {
            const HRESULT resolved = ResolveSharedRuntimeDataPath(kRuntimeDataPackName, data_file);
            if (FAILED(resolved)) return Fatal(T(L"无法定位拆字表。", L"Could not locate the decomposition table."), resolved);
        }
        if (auto opened = document_.OpenTable(table); !opened) {
            return Fatal(T(opened.error().zh, opened.error().en), opened.error().code);
        }
        std::filesystem::path cache;
        const HRESULT app_data = GetAppDataDirectoryResult(cache);
        if (FAILED(app_data)) return Fatal(T(L"无法定位笔画数据缓存。", L"Could not locate the stroke data cache."), app_data);
        document_.SetOnlineCache(cache / L"stroke-data" / kOutlineRevision);
        const auto data = (table.empty() ? data_file : table).parent_path();
        const auto folder = data / L"hanzi-writer";
        const DWORD attributes = ::GetFileAttributesW(folder.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            if (auto set = document_.SetGlyphFolder(folder); !set) return Fatal(T(set.error().zh, set.error().en), set.error().code);
        }
        const ScopedModule rich_edit(::LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32));
        if (!rich_edit) return Fatal(T(L"无法加载笔画数据显示控件。", L"Could not load the stroke data control."), LastErrorToHResult());
        const HICON icon = ::LoadIconW(instance_, MAKEINTRESOURCEW(1));
        if (!icon) return Fatal(T(L"无法加载工具图标。", L"Could not load the tool icon."), LastErrorToHResult());
        const auto small_icon = static_cast<HICON>(::LoadImageW(instance_, MAKEINTRESOURCEW(1), IMAGE_ICON,
            ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        if (!small_icon) return Fatal(T(L"无法加载标题栏图标。", L"Could not load the title bar icon."), LastErrorToHResult());
        if (!Register(kWindowClass.data(), Proc, icon, small_icon) ||
            !Register(kCanvasClass.data(), CanvasProc, nullptr, nullptr)) {
            return Fatal(T(L"无法注册窗口。", L"Could not register the tool windows."), LastErrorToHResult());
        }
        const auto monitor = QueryActiveMonitor();
        const RECT bounds = ComputeCenteredToolWindowRect(monitor, 1120, 770, monitor.dpi);
        const ScopedWindow window(::CreateWindowExW(WS_EX_CONTROLPARENT, kWindowClass.data(), Title(),
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, bounds.left, bounds.top, bounds.right - bounds.left,
            bounds.bottom - bounds.top, nullptr, nullptr, instance_, this));
        if (!window) return Fatal(T(L"无法创建工具窗口。", L"Could not create the tool window."), LastErrorToHResult());
        std::ignore = Success(config_subscription_.Subscribe(window.Get()), "Wubi annotator config subscription");
        LoadDefaultDraft(data);
        ::ShowWindow(window.Get(), show);
        MSG message{};
        BOOL result = FALSE;
        while ((result = ::GetMessageW(&message, nullptr, 0, 0)) > 0) {
            if (!::IsDialogMessageW(window.Get(), &message)) {
                ::TranslateMessage(&message);
                ::DispatchMessageW(&message);
            }
        }
        if (result == -1) return Fatal(T(L"读取窗口消息失败。", L"Could not read the window message."), LastErrorToHResult());
        return gsl::narrow_cast<int>(message.wParam);
    }

    int Fatal(const wchar_t* text, HRESULT hr) const {
        std::ignore = Success(hr, "Wubi annotator startup");
        ::MessageBoxW(nullptr, FormatToolWindowFailureMessage(text, gsl::narrow_cast<ULONG>(hr), language_).c_str(),
            Title(), MB_OK | MB_ICONERROR);
        return 1;
    }

private:
    const wchar_t* T(const wchar_t* zh, const wchar_t* en) const noexcept {
        return LocalizedUiText(language_, zh, en);
    }

    template <typename... Args>
    std::wstring Format(std::wformat_string<Args...> zh, std::wformat_string<Args...> en, Args&&... args) const {
        return std::format(language_ == UiLanguage::ZhCn ? zh : en, std::forward<Args>(args)...);
    }

    const wchar_t* Title() const noexcept {
        return T(L"五笔拆字与笔顺", L"Wubi breakdown and stroke order");
    }

    HRESULT RelabelWindowTitle() const {
        if (!dirty_) return ::SetWindowTextW(window_, Title()) ? S_OK : LastErrorToHResult();
        const auto title = std::wstring(Title()) + L" *";
        return ::SetWindowTextW(window_, title.c_str()) ? S_OK : LastErrorToHResult();
    }

    void SetDirty(bool dirty) {
        if (dirty_ == dirty) return;
        dirty_ = dirty;
        if (const HRESULT hr = RelabelWindowTitle(); FAILED(hr)) {
            ReportCallbackError(hr, "Wubi annotator title update");
        }
    }

    bool Register(const wchar_t* name, WNDPROC proc, HICON icon, HICON small_icon) const noexcept {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = proc;
        wc.hInstance = instance_;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = icon;
        wc.hIconSm = small_icon;
        wc.hbrBackground = ::GetSysColorBrush(COLOR_WINDOW);
        wc.lpszClassName = name;
        return ::RegisterClassExW(&wc) != 0;
    }

    static Window* Context(HWND hwnd, UINT message, LPARAM lp) noexcept {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            auto* self = static_cast<Window*>(create->lpCreateParams);
            ::SetLastError(ERROR_SUCCESS);
            if (::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)) == 0 &&
                ::GetLastError() != ERROR_SUCCESS) return nullptr;
            return self;
        }
        return reinterpret_cast<Window*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) noexcept {
        auto* self = Context(hwnd, message, lp);
        if (!self) return message == WM_NCCREATE ? FALSE : ::DefWindowProcW(hwnd, message, wp, lp);
        if (message == WM_NCCREATE) self->window_ = hwnd;
        try {
            return self->OnMessage(hwnd, message, wp, lp);
        } catch (const std::bad_alloc&) {
            self->ReportCallbackError(E_OUTOFMEMORY);
        } catch (const std::exception&) {
            self->ReportCallbackError(E_FAIL);
        }
        return message == WM_CREATE ? -1 : 0;
    }

    static LRESULT CALLBACK CanvasProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) noexcept {
        auto* self = Context(hwnd, message, lp);
        if (!self) return message == WM_NCCREATE ? FALSE : ::DefWindowProcW(hwnd, message, wp, lp);
        try {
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

    void ReportCallbackError(HRESULT hr, std::string_view operation = "Wubi annotator window operation") noexcept {
        std::ignore = Success(hr, operation);
        if (status_) ::SetWindowTextW(status_, T(L"窗口操作失败，详情见日志。", L"Window operation failed; see the log."));
    }

    void Report(const Problem& error, std::wstring_view filename = {}) {
        std::ignore = Success(error.code, "Wubi annotator document operation");
        std::wstring operation = T(error.zh, error.en);
        if (!filename.empty()) operation.append(std::format(L" [{}]", filename));
        if (!error.character.empty()) operation.append(std::format(L" [{}]", error.character));
        Status(std::format(L"{} (0x{:08X})", operation, gsl::narrow_cast<ULONG>(error.code)));
    }

    void Status(const std::wstring& text) const noexcept {
        if (!::SetWindowTextW(status_, text.c_str())) std::ignore = Success(LastErrorToHResult(), "Wubi annotator status");
    }

    void UpdateProgress() {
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

    HRESULT RelabelDraftName() const {
        const std::wstring label = draft_name_.empty()
            ? T(L"笔画数据按需下载并缓存", L"Stroke data is downloaded on demand and cached")
            : Format(L"草稿：{}", L"Draft: {}", draft_name_);
        return ::SetWindowTextW(source_, label.c_str()) ? S_OK : LastErrorToHResult();
    }

    void SetDraftName(std::wstring name) {
        draft_name_ = std::move(name);
        if (const HRESULT hr = RelabelDraftName(); FAILED(hr)) ReportCallbackError(hr);
    }

    HWND Child(const wchar_t* class_name, const wchar_t* text, DWORD style, Control id = {}, DWORD ex = 0) noexcept {
        const HWND result = ::CreateWindowExW(ex, class_name, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
            window_, reinterpret_cast<HMENU>(gsl::narrow_cast<INT_PTR>(std::to_underlying(id))), instance_, this);
        if (!result) std::ignore = Success(LastErrorToHResult(), "Wubi annotator child window");
        return result;
    }

    bool CreateControls() {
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

    HRESULT RelabelControls() const {
        if (const HRESULT hr = RelabelWindowTitle(); FAILED(hr)) return hr;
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

    void RefreshLanguage() {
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
        if (FAILED(labels)) Report({labels, L"无法更新界面文字。", L"Could not update the interface text.", {}});
        else Status(T(L"界面语言已更新。", L"Interface language updated."));
        UpdateFont();
        RefreshRootGroups();
        RefreshDisplay();
        UpdateProgress();
    }

    void UpdateFont() noexcept {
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

    int Scale(int value) const noexcept { return ScalePxByDpi(value, dpi_); }

    void Layout() const noexcept {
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

    void DraftDialog(bool save) {
        static_assert(kDefaultDraftName.size() < kWin32PathBufferChars);
        std::array<wchar_t, kWin32PathBufferChars> name{};
        if (save) std::ranges::copy(kDefaultDraftName, name.begin());
        const auto result = dialog_detail::PromptForFile(window_,
            save ? T(L"导出标注草稿", L"Export annotation draft") : T(L"导入标注草稿", L"Import annotation draft"),
            T(L"标注草稿 (*.json)\0*.json\0", L"Annotation draft (*.json)\0*.json\0"), name,
            save ? dialog_detail::FileDialogMode::Save : dialog_detail::FileDialogMode::Open, L"json");
        if (result.status == dialog_detail::FileDialogStatus::Cancelled) return;
        if (!result) {
            Status(FormatToolWindowFailureMessage(T(L"文件选择失败。", L"File selection failed."), result.error, language_));
            return;
        }
        const auto path = std::filesystem::path(name.data());
        if (save) {
            if (auto exported = document_.Export(path); !exported) Report(exported.error());
            else {
                SetDirty(false);
                Status(T(L"已导出标注草稿。", L"Annotation draft exported."));
                SetDraftName(path.filename().wstring());
            }
            return;
        }
        StartDraftImport(path);
    }

    void StartDraftImport(const std::filesystem::path& path, DraftImportMode mode = DraftImportMode::Manual) {
        auto name = path.filename().wstring();
        auto text = Format(L"正在读取标注草稿「{}」…", L"Loading annotation draft: {}", name);
        StartLoad(std::move(text),
            [this, path, mode](std::stop_token stop) -> LoadResult {
                return document_.Import(path, stop).transform([this, mode](std::wstring&& character) {
                    if (mode == DraftImportMode::Manual) return DraftResume{std::move(character)};
                    const auto& worklist = document_.Worklist();
                    const auto partial = std::ranges::find_if(worklist, [this](std::wstring_view value) {
                        return document_.Coverage(value).status == AnnotationStatus::Partial;
                    });
                    if (partial != worklist.end()) return DraftResume{*partial, WorklistFilter::Partial};
                    // Import already returns the first unmarked character, or the first character if all have marks.
                    const auto filter = document_.HasMarks(character) ? WorklistFilter::Complete : WorklistFilter::Unmarked;
                    return DraftResume{std::move(character), filter};
                });
            }, std::move(name));
    }

    bool TryStartDefaultDraft(const std::filesystem::path& path) {
        if (::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            StartDraftImport(path, DraftImportMode::Startup);
            return true;
        }
        const DWORD error = ::GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return false;
        Report({Win32ErrorToHResult(error), L"无法访问标注草稿。", L"Could not access the annotation draft.", {}},
            kDefaultDraftName);
        return true;
    }

    void LoadDefaultDraft(const std::filesystem::path& data) {
        // The standard build/<arch>/data layout shares one editable draft in the repository.
        const auto build = data.parent_path().parent_path();
        if (build.filename() == L"build" &&
            TryStartDefaultDraft(build.parent_path() / L"data" / kDefaultDraftName)) return;
        std::ignore = TryStartDefaultDraft(data / kDefaultDraftName);
    }

    bool ResetWorklistFilters(WorklistFilter filter) noexcept {
        ignore_query_ = true;
        const BOOL cleared = ::SetWindowTextW(query_, L"");
        ignore_query_ = false;
        if (!cleared) {
            ReportCallbackError(LastErrorToHResult());
            return false;
        }
        if (::SendMessageW(filter_, CB_SETCURSEL, gsl::narrow_cast<WPARAM>(std::to_underlying(filter)), 0) == CB_ERR) {
            ReportCallbackError(E_FAIL);
            return false;
        }
        return true;
    }

    void AddUnmarkedBatch() {
        const auto added = document_.AppendUnmarked(kUnmarkedBatchSize);
        if (added.empty()) {
            Status(T(L"已没有可添加的未标注字。", L"No more unmarked characters to add."));
            return;
        }
        SetDirty(true);
        if (ResetWorklistFilters(WorklistFilter::Unmarked)) RefreshList(added.front());
    }

    void RefreshList(std::wstring_view preferred = {}, bool keep_editing = false) {
        const auto query = ReadWindowTextString(query_);
        auto matches = document_.Filter(query);
        if (!matches) {
            Report(matches.error());
            return;
        }
        const auto filter_index = ::SendMessageW(filter_, CB_GETCURSEL, 0, 0);
        if (filter_index < 0 || filter_index > std::to_underlying(WorklistFilter::Complete)) {
            ReportCallbackError(E_FAIL);
            return;
        }
        const auto filter = WorklistFilter{gsl::narrow_cast<int>(filter_index)};
        const std::wstring keep(preferred.empty() && selected_ ? std::wstring_view(selected_->character) : preferred);
        const auto matches_filter = [&](std::wstring_view value) {
            if (filter == WorklistFilter::All) return true;
            const auto state = document_.Coverage(value).status;
            return (filter == WorklistFilter::Unmarked && state == AnnotationStatus::Unmarked) ||
                (filter == WorklistFilter::Marked && state != AnnotationStatus::Unmarked) ||
                (filter == WorklistFilter::Partial && state == AnnotationStatus::Partial) ||
                (filter == WorklistFilter::Complete && state == AnnotationStatus::Complete);
        };
        visible_.clear();
        for (const auto& value : *matches) {
            if ((keep_editing && value == keep) || matches_filter(value)) {
                visible_.push_back(value);
            }
        }
        ::SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
        ::SendMessageW(list_, LB_RESETCONTENT, 0, 0);
        int selection = 0;
        for (size_t i = 0; i < visible_.size(); ++i) {
            const auto& value = gsl::at(visible_, i);
            if (::SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value.c_str())) < 0) {
                ::SendMessageW(list_, LB_RESETCONTENT, 0, 0);
                visible_.clear();
                ReportCallbackError(E_OUTOFMEMORY);
                break;
            }
            if (value == keep) selection = gsl::narrow_cast<int>(i);
        }
        if (!visible_.empty()) ::SendMessageW(list_, LB_SETCURSEL, gsl::narrow_cast<WPARAM>(selection), 0);
        ::SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
        ::InvalidateRect(list_, nullptr, TRUE);
        ::EnableWindow(filter_, !document_.Worklist().empty());
        ::EnableWindow(export_, !document_.Worklist().empty());
        if (visible_.empty() || !selected_ || gsl::at(visible_, gsl::narrow_cast<size_t>(selection)) != selected_->character) {
            SelectRow();
        }
    }

    void SelectRow() {
        StopPlayback();
        selected_.reset();
        root_ = 0;
        recent_stroke_.reset();
        ::SendMessageW(roots_, LB_RESETCONTENT, 0, 0);
        ::SetWindowTextW(raw_, L"");
        std::ignore = canvas_.SetGlyph(nullptr);
        UpdateNumbers();
        RefreshDisplay();
        Layout();
        const auto position = ::SendMessageW(list_, LB_GETCURSEL, 0, 0);
        if (position < 0 || gsl::narrow_cast<size_t>(position) >= visible_.size()) {
            Status(T(L"没有符合当前条件的字。", L"No characters match the current filters."));
            return;
        }
        const auto character = gsl::at(visible_, gsl::narrow_cast<size_t>(position));
        StartLoad(Format(L"正在加载「{}」的笔画…", L"Loading strokes for {}...", character),
            [this, character](std::stop_token stop) -> LoadResult { return document_.Select(character, stop); });
    }

    template <typename Work>
    void StartLoad(std::wstring text, Work work, std::wstring draft_name = {}) {
        Expects(!pending_.valid());
        StopPlayback();
        RefreshDisplay();
        if (!::SetTimer(window_, kLoadTimer, 20, nullptr)) {
            ReportCallbackError(LastErrorToHResult());
            return;
        }
        const auto reset_on_failure = gsl::finally([this]() noexcept {
            if (!pending_.valid()) std::ignore = ::KillTimer(window_, kLoadTimer);
        });
        load_stop_ = std::stop_source{};
        pending_ = std::async(std::launch::async, [work = std::move(work), stop = load_stop_.get_token()]() mutable {
            return work(stop);
        });
        loading_draft_name_ = std::move(draft_name);
        UpdateControls();
        Status(text);
    }

    void FinishLoad() {
        if (!pending_.valid() || pending_.wait_for(std::chrono::milliseconds{0}) != std::future_status::ready) return;
        if (!::KillTimer(window_, kLoadTimer)) std::ignore = Success(LastErrorToHResult(), "Wubi stroke data timer");
        if (close_after_load_) {
            std::ignore = ::DestroyWindow(window_);
            return;
        }
        auto draft_name = std::exchange(loading_draft_name_, std::wstring{});
        std::optional<LoadResult> loaded;
        try {
            loaded.emplace(pending_.get());
        } catch (const std::bad_alloc&) {
            UpdateControls();
            ReportCallbackError(E_OUTOFMEMORY);
            return;
        } catch (const std::system_error& error) {
            UpdateControls();
            ReportCallbackError(SystemErrorToHResult(error));
            return;
        }
        UpdateControls();
        auto& result = *loaded;
        const bool refilter = std::exchange(filter_pending_, false);
        if (auto* imported = std::get_if<Result<DraftResume>>(&result)) {
            if (!*imported) {
                Report(imported->error(), draft_name);
                return;
            }
            recent_stroke_.reset();
            SetDraftName(std::move(draft_name));
            UpdateProgress();
            const auto& resume = **imported;
            if (!ResetWorklistFilters(resume.filter)) return;
            RefreshList(resume.character);
            if (!pending_.valid()) {
                Status(T(L"已导入标注草稿。", L"Annotation draft imported."));
                RefreshRootGroups();
                RefreshDisplay();
            }
            return;
        }
        auto& selected = std::get<Result<Selection>>(result);
        if (!selected) {
            Report(selected.error());
            if (refilter) RefreshList();
            return;
        }
        selected_.emplace(std::move(*selected));
        ::SetWindowTextW(raw_, selected_->glyph->raw_text.c_str());
        Status(Format(L"已加载「{}」的笔画。", L"Loaded strokes for {}.", selected_->character));
        const HRESULT hr = canvas_.SetGlyph(selected_ ? selected_->glyph : nullptr);
        if (FAILED(hr)) ReportCallbackError(hr);
        UpdateNumbers();
        RefreshRootGroups();
        RefreshDisplay();
        Layout();
        if (refilter) RefreshList();
    }

    size_t StrokeCount() const noexcept { return selected_ ? selected_->glyph->paths.size() : 0; }

    void UpdateNumbers() {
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

    void UpdateControls() const {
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
    }

    void UpdateRecentStrokeCaption(std::optional<size_t> stroke) {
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

    void RefreshRootGroups(bool reset_to_first = false) {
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

    void PaintRootGroup(const DRAWITEMSTRUCT& item) {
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

    std::wstring EditingDetails(const Selection& selection) const {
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

    void RefreshDisplay() {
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
                const auto changed = ::SendMessageW(roots_, LB_SETCURSEL, gsl::narrow_cast<WPARAM>(root_selection), 0);
                if (root_selection != LB_ERR && changed == LB_ERR) ReportCallbackError(E_FAIL);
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

    void UpdateColors() {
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

    void Highlight(unsigned stroke) noexcept {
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

    void Assign(unsigned stroke) {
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

    void StopTimer() noexcept {
        if (timer_running_) {
            if (!::KillTimer(window_, kPlaybackTimer)) std::ignore = Success(LastErrorToHResult(), "Wubi playback timer");
            timer_running_ = false;
        }
    }

    void StopPlayback() noexcept {
        StopTimer();
        mode_ = Mode::Edit;
        step_index_ = 0;
    }

    void ResumeEditing() {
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

    size_t TakeSteps() const noexcept {
        return selected_->split.take_order.size() + (selected_->split.text.identifier_key == L'\0' ? 0u : 1u);
    }

    void PlayMode(Mode mode) {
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

    std::optional<WritingStroke> Writing() const noexcept {
        if (mode_ != Mode::Writing || step_index_ >= StrokeCount()) return std::nullopt;
        const auto elapsed = ::GetTickCount64() - started_;
        const auto in_step = elapsed > step_index_ * kWriteStepMs ? elapsed - step_index_ * kWriteStepMs : 0;
        return WritingStroke{step_index_, gsl::narrow_cast<float>(std::min(in_step, kWriteStepMs)) /
            gsl::narrow_cast<float>(kWriteStepMs)};
    }

    void Tick() {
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

    LRESULT OnMessage(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        switch (message) {
        case WM_CREATE:
            dpi_ = ::GetDpiForWindow(hwnd);
            return CreateControls() ? 0 : -1;
        case WM_SIZE: Layout(); return 0;
        case WM_MEASUREITEM:
            if (wp == gsl::narrow_cast<WPARAM>(std::to_underlying(Control::Roots))) {
                auto& item = *reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
                item.itemHeight = gsl::narrow_cast<UINT>(Scale(kRootRowHeight));
                return TRUE;
            }
            break;
        case WM_DRAWITEM:
            if (wp == gsl::narrow_cast<WPARAM>(std::to_underlying(Control::Roots))) {
                PaintRootGroup(*reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
                return TRUE;
            }
            break;
        case kToolConfigChangedMessage:
            config_subscription_.RequestRefresh(hwnd);
            return 0;
        case kToolConfigLoadedMessage:
            if (config_subscription_.CompleteRefresh(hwnd, wp, lp)) RefreshLanguage();
            return 0;
        case WM_SETTINGCHANGE:
            RefreshLanguage();
            return 0;
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wp);
            const auto* rect = reinterpret_cast<const RECT*>(lp);
            UpdateFont();
            if (::SendMessageW(roots_, LB_SETITEMHEIGHT, 0, Scale(kRootRowHeight)) == LB_ERR) {
                ReportCallbackError(E_FAIL);
            }
            if (!::SetWindowPos(hwnd, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                    SWP_NOZORDER | SWP_NOACTIVATE)) ReportCallbackError(LastErrorToHResult());
            Layout();
            return 0;
        }
        case WM_TIMER:
            if (wp == kLoadTimer) {
                FinishLoad();
                if (language_refresh_pending_ && !pending_.valid()) RefreshLanguage();
            } else if (wp == kPlaybackTimer) Tick();
            return 0;
        case WM_COMMAND: {
            using enum Control;
            const auto id = Control{LOWORD(wp)};
            const int event = HIWORD(wp);
            if (pending_.valid()) {
                if (id == Query && event == EN_CHANGE && loading_draft_name_.empty()) filter_pending_ = true;
                return 0;
            }
            if ((id == Query && event == EN_CHANGE && !ignore_query_) ||
                (id == AnnotationFilter && event == CBN_SELCHANGE)) RefreshList();
            else if (id == Characters && event == LBN_SELCHANGE) SelectRow();
            else if (id == Roots && event == LBN_SELCHANGE && selected_ && mode_ == Mode::Edit) {
                const auto root = ::SendMessageW(roots_, LB_GETCURSEL, 0, 0);
                if (root >= 0) {
                    const auto index = gsl::narrow_cast<size_t>(root);
                    if (index < selected_->split.roots.size() && index != root_) {
                        root_ = index;
                        UpdateColors();
                        if (!::InvalidateRect(drawing_, nullptr, FALSE)) ReportCallbackError(E_FAIL);
                    }
                }
            } else if (event == BN_CLICKED) {
                switch (id) {
                case Import: DraftDialog(false); break;
                case Export: DraftDialog(true); break;
                case AddUnmarked: AddUnmarkedBatch(); break;
                case Play: PlayMode(Mode::Take); break;
                case Write: PlayMode(Mode::Writing); break;
                case Edit:
                case Cancel: ResumeEditing(); break;
                case Next:
                    if (selected_) {
                        StopTimer();
                        step_index_ = mode_ == Mode::Take ? (step_index_ + 1) % TakeSteps() : 0;
                        mode_ = Mode::Take;
                        RefreshDisplay();
                    }
                    break;
                case Clear:
                    if (selected_ && mode_ == Mode::Edit) {
                        document_.Clear(*selected_);
                        root_ = 0;
                        recent_stroke_.reset();
                        SetDirty(true);
                        UpdateProgress();
                        RefreshList(selected_->character, true);
                        RefreshRootGroups(true);
                        RefreshDisplay();
                        Status(T(L"已清除当前字标注。", L"Cleared the marks for the current character."));
                    }
                    break;
                default:
                    if (id >= FirstStroke) {
                        Assign(gsl::narrow_cast<unsigned>(std::to_underlying(id) - std::to_underlying(FirstStroke) + 1));
                    }
                    break;
                }
            }
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lp);
            limits->ptMinTrackSize.x = Scale(810);
            limits->ptMinTrackSize.y = Scale(580);
            return 0;
        }
        case WM_CLOSE:
            if (dirty_ && ::MessageBoxW(hwnd,
                    T(L"尚有未导出的草稿更改。确定关闭窗口？", L"Some draft changes have not been exported. Close anyway?"),
                    Title(), MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES) return 0;
            if (pending_.valid()) {
                close_after_load_ = true;
                std::ignore = load_stop_.request_stop();
                Status(T(L"正在取消笔画数据读取…", L"Cancelling stroke data loading..."));
                return 0;
            }
            return ::DefWindowProcW(hwnd, message, wp, lp);
        case WM_DESTROY:
            StopTimer();
            ::PostQuitMessage(0);
            return 0;
        default: break;
        }
        return ::DefWindowProcW(hwnd, message, wp, lp);
    }

    HINSTANCE instance_;
    UiLanguage language_ = ResolveUiLanguage(UiLanguage::Auto);
    ToolConfigSubscription config_subscription_;
    UINT dpi_ = 96;
    Document document_;
    Canvas canvas_;
    std::optional<Selection> selected_;
    std::wstring draft_name_;
    std::wstring loading_draft_name_;
    std::wstring progress_text_;
    std::vector<std::wstring> visible_;
    std::vector<HWND> numbers_;
    std::array<COLORREF, kMaxStrokes> colors_{};
    std::bitset<kMaxStrokes> selected_strokes_;
    ScopedGdiHandle<HFONT> font_;
    Mode mode_ = Mode::Edit;
    size_t step_index_ = 0;
    size_t root_ = 0;
    std::optional<size_t> recent_stroke_;
    std::optional<size_t> displayed_recent_stroke_;
    ULONGLONG started_ = 0;
    bool timer_running_ = false;
    bool ignore_query_ = false;
    bool dirty_ = false;
    bool close_after_load_ = false;
    bool filter_pending_ = false;
    bool language_refresh_pending_ = false;
    HWND window_ = nullptr, import_ = nullptr, export_ = nullptr, source_ = nullptr;
    HWND query_label_ = nullptr, query_ = nullptr, add_unmarked_ = nullptr, filter_ = nullptr, list_ = nullptr,
        drawing_ = nullptr;
    HWND root_title_ = nullptr, roots_ = nullptr, codes_ = nullptr, play_ = nullptr, next_ = nullptr,
        write_ = nullptr, edit_ = nullptr, clear_ = nullptr, step_ = nullptr, data_label_ = nullptr,
        raw_ = nullptr, progress_ = nullptr, status_ = nullptr;
    std::stop_source load_stop_;
    // The async future joins before the document and other window members are destroyed.
    std::future<LoadResult> pending_;
};

} // namespace

int RunAnnotator(HINSTANCE instance, int show, std::filesystem::path table) {
    std::ignore = ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::ignore = log::EnsureInitialized();
    const auto cleanup_log = gsl::finally([]() noexcept { log::Shutdown(); });
    const ScopedComInitialization com(COINIT_APARTMENTTHREADED);
    Window window(instance);
    if (FAILED(com.Result())) return window.Fatal(L"COM initialization failed.", com.Result());
    try {
        return window.Run(show, std::move(table));
    } catch (const std::bad_alloc&) {
        return window.Fatal(L"Wubi annotator failed to allocate memory.", E_OUTOFMEMORY);
    } catch (const std::exception&) {
        return window.Fatal(L"Wubi annotator could not start.", E_FAIL);
    }
}

} // namespace qiqi::wubi_annotation

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show) {
    return qiqi::wubi_annotation::RunAnnotator(instance, show, {});
}
