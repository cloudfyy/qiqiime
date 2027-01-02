// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/internal.h"

#include "common/log/logger.h"
#include "common/platform/fileutil.h"
#include "common/ui/dlgutil.h"
#include "common/ui/window.h"

#include <commctrl.h>

#include <algorithm>
#include <chrono>
#include <new>
#include <system_error>

namespace qiqi::wubi_annotation {
namespace {

constexpr std::wstring_view kDefaultDraftName = L"wubi-stroke-draft.json";
constexpr std::wstring_view kRecoveredDraftName = L"wubi-stroke-draft-recovered.json";
constexpr size_t kUnmarkedBatchSize = 20;

} // namespace

template <typename Work>
void Window::StartLoad(std::wstring text, Work work, std::wstring draft_name) {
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
    load_progress_.store({}, std::memory_order_relaxed);
    displayed_load_progress_ = {};
    pending_ = std::async(std::launch::async, [this, work = std::move(work), stop = load_stop_.get_token()]() mutable {
        const LoadProgressSink report = [this](LoadProgress progress) noexcept {
            load_progress_.store(progress, std::memory_order_relaxed);
        };
        return work(stop, report);
    });
    loading_draft_name_ = std::move(draft_name);
    UpdateControls();
    Status(text);
}

std::optional<std::filesystem::path> Window::PromptDraftPath(const wchar_t* title, std::wstring_view suggested_name) {
    Expects(suggested_name.size() < kWin32PathBufferChars);
    std::array<wchar_t, kWin32PathBufferChars> name{};
    std::ranges::copy(suggested_name, name.begin());
    const auto result = dialog_detail::PromptForFile(window_, title,
        T(L"标注草稿 (*.json)\0*.json\0", L"Annotation draft (*.json)\0*.json\0"), name,
        suggested_name.empty() ? dialog_detail::FileDialogMode::Open : dialog_detail::FileDialogMode::Save, L"json");
    if (result.status == dialog_detail::FileDialogStatus::Cancelled) return std::nullopt;
    if (!result) {
        Status(FormatToolWindowFailureMessage(T(L"文件选择失败。", L"File selection failed."), result.error, language_));
        return std::nullopt;
    }
    return std::filesystem::path(name.data());
}

void Window::DraftDialog(DraftAction action) {
    if (action == DraftAction::Export) {
        const auto path = PromptDraftPath(T(L"导出标注草稿", L"Export annotation draft"), kDefaultDraftName);
        if (!path) return;
        if (auto exported = document_.Export(*path); !exported) Report(exported.error(), "Wubi annotator export draft");
        else {
            QIQI_LOG_CAT_INFO(log::Keyword::UI, "Wubi annotator exported draft (worklist={})", document_.Worklist().size());
            document_.MarkExported();
            SetDirty(false);
            Status(T(L"已导出标注草稿。", L"Annotation draft exported."));
            SetDraftName(path->filename().wstring());
        }
        return;
    }
    const auto path = PromptDraftPath(action == DraftAction::Import
        ? T(L"导入标注草稿", L"Import annotation draft") : T(L"选择要恢复的草稿", L"Select a draft to recover"));
    if (!path) return;
    if (action == DraftAction::Import) {
        StartDraftImport(*path);
        return;
    }
    StartLoad(T(L"正在检查可恢复的标注…", L"Checking which marks can be recovered..."),
        [this, path = *path](std::stop_token stop, const LoadProgressSink& report) -> LoadResult {
            return document_.Recover(path, stop, report);
        }, path->filename().wstring());
}

void Window::OfferRecoveredDraft(const RecoveredDraft& draft) {
    const auto count = draft.stale_characters.size();
    const auto summary = count == 0 ? T(L"没有过时标注。", L"No stale entries.")
        : Format(L"{} 个过时字将保留在字清单中，但不保留标注。",
            L"{} stale characters will stay in the worklist without marks.", count);
    const auto content = summary + T(L"\n原草稿与当前标注不会更改。", L"\nThe original draft and current marks will not change.");
    std::wstring stale;
    for (const auto& value : draft.stale_characters) {
        if (!stale.empty()) stale.append(T(L"、", L", "));
        stale.append(value);
    }
    const TASKDIALOG_BUTTON save{IDYES, T(L"另存恢复副本…", L"Save recovered copy...")};
#pragma warning(suppress : 26476) // Win32 requires this union-backed descriptor.
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize = sizeof(dialog);
    dialog.hwndParent = window_;
    dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    dialog.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    dialog.pszWindowTitle = Title();
    dialog.pszMainInstruction = T(L"恢复草稿副本", L"Recover draft copy");
    dialog.pszContent = content.c_str();
    if (!stale.empty()) {
        dialog.pszExpandedInformation = stale.c_str();
        dialog.pszExpandedControlText = T(L"隐藏过时字", L"Hide stale characters");
        dialog.pszCollapsedControlText = T(L"显示过时字", L"Show stale characters");
    }
    dialog.cButtons = 1;
    dialog.pButtons = &save;
    dialog.nDefaultButton = IDCANCEL;
    int choice = IDCANCEL;
    const HRESULT prompted = ::TaskDialogIndirect(&dialog, &choice, nullptr, nullptr);
    if (FAILED(prompted)) {
        ReportCallbackError(prompted, "Wubi annotator recovery dialog");
        return;
    }
    Status(T(L"未保存恢复副本。", L"Recovered draft copy was not saved."));
    if (choice != IDYES) return;
    const auto path = PromptDraftPath(T(L"保存恢复副本", L"Save recovered draft copy"), kRecoveredDraftName);
    if (!path) return;
    if (const auto saved = draft.Save(*path); !saved) {
        Report(saved.error(), "Wubi annotator save recovered draft", path->filename().wstring());
    } else {
        Status(T(L"已保存恢复副本。请导入副本继续标注。", L"Recovered copy saved. Import the copy to continue annotating."));
    }
}

void Window::StartDraftImport(const std::filesystem::path& path, DraftImportMode mode) {
    auto name = path.filename().wstring();
    auto text = Format(L"正在读取标注草稿「{}」…", L"Loading annotation draft: {}", name);
    StartLoad(std::move(text),
        [this, path, mode](std::stop_token stop, const LoadProgressSink& report) -> LoadResult {
            const auto conflicts = mode == DraftImportMode::OverwriteConflicts
                ? DraftImportConflicts::Overwrite : DraftImportConflicts::Reject;
            return document_.Import(path, stop, report, conflicts).transform([this, mode](std::wstring&& character) {
                if (mode != DraftImportMode::Startup) return DraftResume{std::move(character)};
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
    if (pending_.valid()) loading_import_path_ = path;
}

bool Window::TryStartDefaultDraft(const std::filesystem::path& path) {
    if (::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        StartDraftImport(path, DraftImportMode::Startup);
        return true;
    }
    const DWORD error = ::GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return false;
    Report({Win32ErrorToHResult(error), L"无法访问标注草稿。", L"Could not access the annotation draft.", {}},
        "Wubi annotator access default draft", kDefaultDraftName);
    return true;
}

void Window::LoadDefaultDraft(const std::filesystem::path& data) {
    // The standard build/<arch>/data layout shares one editable draft in the repository.
    const auto build = data.parent_path().parent_path();
    if (build.filename() == L"build" &&
        TryStartDefaultDraft(build.parent_path() / L"data" / kDefaultDraftName)) return;
    std::ignore = TryStartDefaultDraft(data / kDefaultDraftName);
}

bool Window::ResetWorklistFilters(WorklistFilter filter) noexcept {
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

void Window::AddUnmarkedBatch() {
    const auto added = document_.AppendUnmarked(kUnmarkedBatchSize);
    if (added.empty()) {
        Status(T(L"已没有可添加的未标注字。", L"No more unmarked characters to add."));
        return;
    }
    SetDirty(true);
    QIQI_LOG_CAT_INFO(log::Keyword::UI, "Wubi annotator added unmarked batch (added={})", added.size());
    if (ResetWorklistFilters(WorklistFilter::Unmarked)) RefreshList(added.front());
}

void Window::RefreshList(std::wstring_view preferred, bool keep_editing) {
    const auto query = ReadWindowTextString(query_);
    auto matches = document_.Filter(query);
    if (!matches) {
        Report(matches.error(), "Wubi annotator filter characters");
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

void Window::SelectRow() {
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
        [this, character](std::stop_token stop, const LoadProgressSink& report) -> LoadResult {
            return document_.Select(character, stop, report);
        });
}

void Window::RefreshLoadStatus() {
    const auto progress = load_progress_.load(std::memory_order_relaxed);
    if (progress == displayed_load_progress_) return;
    if (progress.total_entries == 0) {
        if (progress.downloading_outline) {
            Status(T(L"正在下载并缓存笔画数据…", L"Downloading and caching stroke data..."));
        }
    } else if (progress.downloading_outline) {
        Status(Format(L"已校验 {}/{} 条，正在下载缺失笔画…", L"Checked {}/{} entries; downloading missing strokes...",
            progress.checked_entries, progress.total_entries));
    } else {
        Status(Format(L"正在校验标注草稿：{}/{} 条…", L"Checking annotation draft: {}/{} entries...",
            progress.checked_entries, progress.total_entries));
    }
    displayed_load_progress_ = progress;
}

void Window::PollLoad() {
    if (!pending_.valid()) return;
    if (pending_.wait_for(std::chrono::milliseconds{0}) != std::future_status::ready) {
        if (!close_after_load_) RefreshLoadStatus();
        return;
    }
    if (!::KillTimer(window_, kLoadTimer)) std::ignore = Success(LastErrorToHResult(), "Wubi stroke data timer");
    if (close_after_load_) {
        std::ignore = ::DestroyWindow(window_);
        return;
    }
    auto draft_name = std::exchange(loading_draft_name_, std::wstring{});
    auto import_path = std::exchange(loading_import_path_, std::filesystem::path{});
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
    if (auto* recovered = std::get_if<Result<RecoveredDraft>>(&result)) {
        if (!*recovered) Report(recovered->error(), "Wubi annotator recover draft", draft_name);
        else OfferRecoveredDraft(**recovered);
        return;
    }
    if (auto* imported = std::get_if<Result<DraftResume>>(&result)) {
        if (!*imported) {
            if (imported->error().code == kDraftImportConflict && !import_path.empty()) {
                const auto explanation = Format(
                    L"导入会覆盖「{}」等尚未导出的标注。选择「否」可先导出当前草稿。仍要覆盖吗？",
                    L"Importing will overwrite unexported marks for {}. Choose No to export the current draft first. Overwrite?",
                    imported->error().character);
                const int choice = ::MessageBoxW(window_, explanation.c_str(), Title(),
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING);
                if (choice == IDYES) StartDraftImport(import_path, DraftImportMode::OverwriteConflicts);
                else if (choice == IDNO) Status(T(L"已取消导入，当前标注未更改。", L"Import cancelled. Current marks were kept."));
                else ReportCallbackError(LastErrorToHResult());
                return;
            }
            Report(imported->error(), "Wubi annotator import draft", draft_name);
            return;
        }
        recent_stroke_.reset();
        SetDraftName(std::move(draft_name));
        QIQI_LOG_CAT_INFO(log::Keyword::UI, "Wubi annotator imported draft (worklist={})", document_.Worklist().size());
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
        Report(selected.error(), "Wubi annotator load outline");
        if (refilter) RefreshList();
        return;
    }
    selected_.emplace(std::move(*selected));
    ::SetWindowTextW(raw_, selected_->glyph->raw_text.c_str());
    Status(Format(L"已加载「{}」的笔画。", L"Loaded strokes for {}.", selected_->character));
    const HRESULT hr = canvas_.SetGlyph(selected_ ? selected_->glyph : nullptr);
    if (FAILED(hr)) ReportCallbackError(hr);
    else QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "Wubi annotator loaded outline (strokes={}, roots={})",
        StrokeCount(), selected_->split.roots.size());
    UpdateNumbers();
    RefreshRootGroups();
    RefreshDisplay();
    Layout();
    if (refilter) RefreshList();
}

} // namespace qiqi::wubi_annotation
