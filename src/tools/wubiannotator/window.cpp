// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/internal.h"

#include "common/config/config.h"
#include "common/log/logger.h"
#include "common/platform/fileutil.h"
#include "common/platform/runtimedata.h"
#include "common/support/comobj.h"
#include "common/ui/dialog.h"
#include "common/ui/window.h"
#include "common/version.h"

#include <exception>
#include <new>

namespace qiqi::wubi_annotation {
namespace {

constexpr std::wstring_view kWindowClass = L"QiQiIMEWubiAnnotator";

} // namespace

Window::Window(HINSTANCE instance) noexcept : instance_(instance) {}

Window::~Window() {
    std::ignore = load_stop_.request_stop();
    if (root_cursor_ && ::GetCursor() == root_cursor_.Get()) ::SetCursor(::LoadCursorW(nullptr, IDC_ARROW));
}

int Window::Run(int show, std::filesystem::path table) {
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
    bool local_outlines = false;
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        if (auto set = document_.SetGlyphFolder(folder); !set) return Fatal(T(set.error().zh, set.error().en), set.error().code);
        local_outlines = true;
    }
    QIQI_LOG_CAT_INFO(log::Keyword::UI, "Wubi annotator data ready (bundled_table={}, rows={}, local_outlines={})",
        table.empty(), document_.CharacterCount(), local_outlines);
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

bool Window::Success(HRESULT hr, std::string_view operation) noexcept {
    return log::CheckHResult(hr, operation, log::Level::warn, {.keyword = log::Keyword::UI});
}

int Window::Fatal(const wchar_t* text, HRESULT hr) const {
    QIQI_LOG_CAT_ERROR(log::Keyword::Lifecycle, "Wubi annotator startup failed (hr=0x{:08x})",
        gsl::narrow_cast<unsigned int>(hr));
    ::MessageBoxW(nullptr, FormatToolWindowFailureMessage(text, gsl::narrow_cast<ULONG>(hr), language_).c_str(),
        Title(), MB_OK | MB_ICONERROR);
    return 1;
}

const wchar_t* Window::Title() const noexcept {
    return T(L"字根标注工具", L"glyph annotator");
}

bool Window::Register(const wchar_t* name, WNDPROC proc, HICON icon, HICON small_icon) const noexcept {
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

Window* Window::Context(HWND hwnd, UINT message, LPARAM lp) noexcept {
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

LRESULT CALLBACK Window::Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) noexcept {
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

void Window::ReportCallbackError(HRESULT hr, std::string_view operation) noexcept {
    std::ignore = Success(hr, operation);
    if (status_) ::SetWindowTextW(status_, T(L"窗口操作失败，详情见日志。", L"Window operation failed; see the log."));
}

void Window::Report(const Problem& error, std::string_view operation, std::wstring_view filename) {
    std::ignore = Success(error.code, operation);
    std::wstring message = T(error.zh, error.en);
    if (!filename.empty()) message.append(std::format(L" [{}]", filename));
    if (!error.character.empty()) message.append(std::format(L" [{}]", error.character));
    Status(std::format(L"{} (0x{:08X})", message, gsl::narrow_cast<ULONG>(error.code)));
}

void Window::Status(const std::wstring& text) const noexcept {
    if (!::SetWindowTextW(status_, text.c_str())) std::ignore = Success(LastErrorToHResult(), "Wubi annotator status");
}

LRESULT Window::OnMessage(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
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
        RefreshCanvasCursor();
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
        RefreshCanvasCursor();
        return 0;
    }
    case WM_TIMER:
        if (wp == kLoadTimer) {
            PollLoad();
            if (language_refresh_pending_ && !pending_.valid()) RefreshLanguage();
        } else if (wp == kPlaybackTimer) Tick();
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0u) == kAboutSystemCommand) {
            if (!ShowAboutDialog(instance_, hwnd, language_, true)) {
                ReportCallbackError(E_FAIL, "Wubi annotator about dialog");
            }
            return 0;
        }
        break;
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
            if (root >= 0) UpdateEditingRoot(gsl::narrow_cast<size_t>(root));
        } else if (event == BN_CLICKED) {
            switch (id) {
            case Import: DraftDialog(DraftAction::Import); break;
            case Export: DraftDialog(DraftAction::Export); break;
            case Recover: DraftDialog(DraftAction::Recover); break;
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
                    QIQI_LOG_CAT_INFO(log::Keyword::UI, "Wubi annotator cleared current marks");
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

int RunAnnotator(HINSTANCE instance, int show, std::filesystem::path table) {
    std::ignore = ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::ignore = log::EnsureInitialized();
    const auto cleanup_log = gsl::finally([]() noexcept { log::Shutdown(); });
    QIQI_LOG_CAT_INFO(log::Keyword::Lifecycle, "Wubi annotator started (version={}, arch={})",
        version::kFullVersion, version::kArch);
    const ScopedComInitialization com(COINIT_APARTMENTTHREADED);
    Window window(instance);
    if (FAILED(com.Result())) return window.Fatal(L"COM initialization failed.", com.Result());
    try {
        const int result = window.Run(show, std::move(table));
        QIQI_LOG_CAT_INFO(log::Keyword::Lifecycle, "Wubi annotator exited (result={})", result);
        return result;
    } catch (const std::bad_alloc&) {
        return window.Fatal(L"Wubi annotator failed to allocate memory.", E_OUTOFMEMORY);
    } catch (const std::exception&) {
        return window.Fatal(L"Wubi annotator could not start.", E_FAIL);
    }
}

} // namespace qiqi::wubi_annotation
