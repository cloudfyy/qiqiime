// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/i18n.h"
#include "common/ui/configwnd.h"
#include "tools/wubiannotator/canvas.h"
#include "tools/wubiannotator/window.h"

#include <array>
#include <atomic>
#include <bitset>
#include <format>
#include <future>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace qiqi::wubi_annotation {

inline constexpr std::wstring_view kCanvasClass = L"QiQiIMEWubiAnnotatorCanvas";
inline constexpr UINT_PTR kPlaybackTimer = 1;
inline constexpr UINT_PTR kLoadTimer = 2;
inline constexpr int kRootRowHeight = 26;
inline constexpr UINT kAboutSystemCommand = 0x1000u;

enum class Control : int {
    Cancel = IDCANCEL,
    Import = 101, Export, Query, AnnotationFilter, Characters, Roots,
    Play, Next, Write, Edit, Clear, Data, AddUnmarked, Progress, DraftName, StatusText, RootTitle, StepText,
    Recover,
    FirstStroke = 1000
};
enum class Mode { Edit, Take, Writing };
enum class WorklistFilter : int { All, Unmarked, Marked, Partial, Complete };
enum class DraftAction { Import, Export, Recover };
enum class DraftImportMode { Manual, Startup, OverwriteConflicts };

struct DraftResume {
    std::wstring character;
    WorklistFilter filter = WorklistFilter::All;
};

using LoadResult = std::variant<Result<Selection>, Result<DraftResume>, Result<RecoveredDraft>>;
using ScopedCursor = ScopedHandle<NullHandleTraits<HCURSOR, &::DestroyCursor>>;

class Window final {
public:
    explicit Window(HINSTANCE instance) noexcept;
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    int Run(int show, std::filesystem::path table);
    int Fatal(const wchar_t* text, HRESULT hr) const;

private:
    const wchar_t* T(const wchar_t* zh, const wchar_t* en) const noexcept {
        return LocalizedUiText(language_, zh, en);
    }

    template <typename... Args>
    std::wstring Format(std::wformat_string<Args...> zh, std::wformat_string<Args...> en, Args&&... args) const {
        return std::format(language_ == UiLanguage::ZhCn ? zh : en, std::forward<Args>(args)...);
    }

    const wchar_t* Title() const noexcept;
    bool Register(const wchar_t* name, WNDPROC proc, HICON icon, HICON small_icon) const noexcept;
    static Window* Context(HWND hwnd, UINT message, LPARAM lp) noexcept;
    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) noexcept;
    static LRESULT CALLBACK CanvasProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) noexcept;
    LRESULT OnMessage(HWND hwnd, UINT message, WPARAM wp, LPARAM lp);

    static bool Success(HRESULT hr, std::string_view operation) noexcept;
    void ReportCallbackError(HRESULT hr, std::string_view operation = "Wubi annotator window operation") noexcept;
    void Report(const Problem& error, std::string_view operation, std::wstring_view filename = {});
    void Status(const std::wstring& text) const noexcept;

    HRESULT RelabelWindowTitle() const;
    HRESULT UpdateAboutMenu() const noexcept;
    void SetDirty(bool dirty);
    void UpdateProgress();
    HRESULT RelabelDraftName() const;
    void SetDraftName(std::wstring name);
    HWND Child(const wchar_t* class_name, const wchar_t* text, DWORD style, Control id = {}, DWORD ex = 0) noexcept;
    bool CreateControls();
    HRESULT RelabelControls() const;
    void RefreshLanguage();
    void UpdateFont() noexcept;
    int Scale(int value) const noexcept;
    void Layout() const noexcept;
    void UpdateNumbers();
    void UpdateControls();

    std::optional<std::filesystem::path> PromptDraftPath(const wchar_t* title, std::wstring_view suggested_name = {});
    void DraftDialog(DraftAction action);
    void OfferRecoveredDraft(const RecoveredDraft& draft);
    void StartDraftImport(const std::filesystem::path& path, DraftImportMode mode = DraftImportMode::Manual);
    bool TryStartDefaultDraft(const std::filesystem::path& path);
    void LoadDefaultDraft(const std::filesystem::path& data);
    bool ResetWorklistFilters(WorklistFilter filter) noexcept;
    void AddUnmarkedBatch();
    void RefreshList(std::wstring_view preferred = {}, bool keep_editing = false);
    void SelectRow();
    template <typename Work>
    void StartLoad(std::wstring text, Work work, std::wstring draft_name = {});
    void PollLoad();
    void RefreshLoadStatus();

    size_t StrokeCount() const noexcept;
    bool CanChooseRoot() const noexcept;
    bool SetCanvasCursor() noexcept;
    void RefreshCanvasCursor() noexcept;
    void MoveRootGroup(bool next);
    bool SelectRootGroup(LRESULT index) noexcept;
    HRESULT RevealFollowingRootGroup(LRESULT index) const noexcept;
    void UpdateEditingRoot(size_t index);
    void UpdateRecentStrokeCaption(std::optional<size_t> stroke);
    void RefreshRootGroups(bool reset_to_first = false);
    void PaintRootGroup(const DRAWITEMSTRUCT& item);
    std::wstring EditingDetails(const Selection& selection) const;
    void RefreshDisplay();
    void UpdateColors();
    void Highlight(unsigned stroke) noexcept;
    void Assign(unsigned stroke);
    void StopTimer() noexcept;
    void StopPlayback() noexcept;
    void ResumeEditing();
    size_t TakeSteps() const noexcept;
    void PlayMode(Mode mode);
    std::optional<WritingStroke> Writing() const noexcept;
    void Tick();

    HINSTANCE instance_;
    UiLanguage language_ = ResolveUiLanguage(UiLanguage::Auto);
    ToolConfigSubscription config_subscription_;
    UINT dpi_ = 96;
    Document document_;
    Canvas canvas_;
    std::optional<Selection> selected_;
    std::wstring draft_name_;
    std::wstring loading_draft_name_;
    std::filesystem::path loading_import_path_;
    std::wstring progress_text_;
    std::vector<std::wstring> visible_;
    std::vector<HWND> numbers_;
    std::array<COLORREF, kMaxStrokes> colors_{};
    std::bitset<kMaxStrokes> selected_strokes_;
    ScopedCursor root_cursor_;
    UINT root_cursor_dpi_ = 0;
    size_t root_cursor_index_ = 0;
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
    HWND window_ = nullptr, import_ = nullptr, export_ = nullptr, recover_ = nullptr, source_ = nullptr;
    HWND query_label_ = nullptr, query_ = nullptr, add_unmarked_ = nullptr, filter_ = nullptr, list_ = nullptr,
        drawing_ = nullptr;
    HWND root_title_ = nullptr, roots_ = nullptr, codes_ = nullptr, play_ = nullptr, next_ = nullptr,
        write_ = nullptr, edit_ = nullptr, clear_ = nullptr, step_ = nullptr, data_label_ = nullptr,
        raw_ = nullptr, progress_ = nullptr, status_ = nullptr;
    std::stop_source load_stop_;
    std::atomic<LoadProgress> load_progress_{};
    LoadProgress displayed_load_progress_{};
    // The future joins before the document and progress storage are destroyed.
    std::future<LoadResult> pending_;
};

} // namespace qiqi::wubi_annotation
