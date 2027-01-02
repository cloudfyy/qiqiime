// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/platform/wubisplit.h"
#include "tools/wubiannotator/download.h"
#include "common/appearance/wubistroke.h"

#include <bitset>
#include <expected>
#include <functional>
#include <list>
#include <set>
#include <map>
#include <utility>

namespace qiqi::wubi_annotation {

struct Problem {
    HRESULT code;
    const wchar_t* zh;
    const wchar_t* en;
    std::wstring character;
};

template <typename T>
using Result = std::expected<T, Problem>;

struct LoadProgress {
    size_t checked_entries = 0;
    size_t total_entries = 0;
    bool downloading_outline = false;
    bool operator==(const LoadProgress&) const = default;
};

using LoadProgressSink = std::function<void(LoadProgress)>;
using Groups = std::vector<std::vector<unsigned>>;

enum class AnnotationStatus { Unmarked, Partial, Complete };

struct AnnotationCounts {
    size_t unmarked = 0;
    size_t partial = 0;
    size_t complete = 0;
};

struct AnnotationCoverage {
    AnnotationStatus status = AnnotationStatus::Unmarked;
    std::bitset<kMaxStrokes> missing_roots;
    std::bitset<kMaxStrokes> missing_strokes;
    bool exceeds_root_limit = false;
};

struct TextRange {
    LONG start;
    LONG end;
};

struct Glyph {
    std::vector<StrokeOutline> paths;
    std::vector<std::vector<D2D1_POINT_2F>> medians;
    std::string fingerprint;
    std::wstring raw_text;
    std::vector<std::vector<TextRange>> raw_ranges;
};

struct Split {
    WubiDecomposition text;
    std::vector<std::wstring> roots;
    std::vector<size_t> take_order;
};

struct Selection {
    std::wstring character;
    Split split;
    std::shared_ptr<const Glyph> glyph;
};

struct RecoveredDraft {
    std::vector<std::wstring> stale_characters;
    Result<void> Save(const std::filesystem::path& file) const;

private:
    friend class Document;
    RecoveredDraft() = default;
    std::string bytes_;
};

enum class DraftImportConflicts { Reject, Overwrite };
inline constexpr HRESULT kDraftImportConflict = HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);

Result<Glyph> ParseGlyph(std::string_view input, std::wstring_view character);

class Document final {
public:
    Result<void> OpenTable(const std::filesystem::path& path = {});
    Result<void> SetGlyphFolder(const std::filesystem::path& path);
    void SetOnlineCache(std::filesystem::path path) noexcept { online_cache_ = std::move(path); }
    const std::vector<std::wstring>& Worklist() const noexcept { return worklist_; }
    size_t CharacterCount() const noexcept { return index_.Scalars().size(); }
    uint64_t TableFingerprint() const noexcept { return index_.Fingerprint(); }
    AnnotationCounts CountByStatus() const noexcept;

    Result<std::vector<std::wstring>> Filter(std::wstring_view text);
    std::vector<std::wstring> AppendUnmarked(size_t limit);
    Result<Selection> Select(std::wstring_view character, std::stop_token stop = {},
        const LoadProgressSink& report_progress = {});
    Result<std::wstring> Import(const std::filesystem::path& file, std::stop_token stop = {},
        const LoadProgressSink& report_progress = {},
        DraftImportConflicts conflicts = DraftImportConflicts::Reject);
    Result<RecoveredDraft> Recover(const std::filesystem::path& file, std::stop_token stop = {},
        const LoadProgressSink& report_progress = {});
    Result<void> Export(const std::filesystem::path& file) const;
    void MarkExported() noexcept { unsaved_marks_.clear(); }

    const Groups& Marks(const Selection& selection) const;
    AnnotationCoverage Coverage(std::wstring_view character) const;
    bool HasMarks(std::wstring_view character) const;
    bool Toggle(const Selection& selection, size_t root, unsigned stroke);
    void Clear(const Selection& selection);

private:
    struct Entry {
        std::string outline_fingerprint;
        Groups groups;
        AnnotationCoverage coverage{};
    };
    using Entries = std::map<std::wstring, Entry, std::less<>>;
    struct ValidatedDraft {
        std::vector<std::wstring> characters;
        Entries entries;
    };

    Result<Split> Describe(std::wstring_view character) const;
    Result<std::shared_ptr<const Glyph>> ReadGlyph(std::wstring_view character, std::stop_token stop,
        const LoadProgressSink& report_progress, LoadProgress progress = {});
    Result<ValidatedDraft> ReadDraft(const std::filesystem::path& file, std::stop_token stop,
        const LoadProgressSink& report_progress, RecoveredDraft* recovery = nullptr);

    WubiDecompositionIndex index_;
    std::filesystem::path glyph_folder_;
    std::filesystem::path online_cache_;
    OutlineDownload download_;
    std::vector<std::wstring> worklist_;
    Entries entries_;
    std::set<std::wstring, std::less<>> unsaved_marks_;
    std::list<std::pair<std::wstring, std::shared_ptr<const Glyph>>> cache_;
};

} // namespace qiqi::wubi_annotation
