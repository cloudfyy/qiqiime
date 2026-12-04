// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <gsl/gsl>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/support/dictcodec.h"
#include "common/support/dicttypes.h"
#include "common/platform/fileutil.h"
#include "common/support/wubicode.h"
#include "common/support/RAII.h"

namespace qiqi {

inline void AppendUniqueWord(std::vector<std::wstring>& list, std::wstring_view word) {
    if (!std::ranges::contains(list, word)) {
        list.emplace_back(word);
    }
}

// Check if a packed code matches a wildcard pattern (where 'z' in pattern matches any letter).
constexpr bool MatchesWildcardPattern(uint32_t packed_code, std::wstring_view pattern) noexcept {
    if (pattern.empty() || pattern.size() > 4) {
        return false;
    }
    for (size_t i = 0; i < pattern.size(); ++i) {
        const uint32_t code_byte = (packed_code >> ((3 - i) * 8)) & 0xFFu;
        if (code_byte == 0) {
            return false; // Code is shorter than pattern
        }
        wchar_t pat_ch = gsl::at(pattern, i);
        if (pat_ch >= L'A' && pat_ch <= L'Z') {
            pat_ch = gsl::narrow_cast<wchar_t>(pat_ch - L'A' + L'a');
        }
        if (pat_ch != L'z') {
            const uint32_t pat_byte = gsl::narrow_cast<uint32_t>(pat_ch - L'a' + 1);
            if (code_byte != pat_byte) {
                return false;
            }
        }
    }
    return true;
}

#pragma pack(push, 1)
struct DictBinaryHeader {
    uint32_t magic = codec::kDictBinaryMagic;     // "WBQI"
    uint32_t version = codec::kDictBinaryVersion; // v2 with payload FNV-1a 32-bit checksum
    uint64_t source_size = 0;
    uint64_t source_mtime = 0;
    uint32_t code_count = 0;
    uint32_t word_count = 0;
    uint32_t char_count = 0;
    uint32_t payload_checksum = 0;
};

struct DictCodeIndex {
    uint32_t packed_code = 0;
    uint32_t first_word_idx = 0;
    uint32_t word_count = 0;
};

struct DictWordSlice {
    uint32_t char_offset = 0;
    uint32_t char_length = 0;
};
#pragma pack(pop)

static_assert(sizeof(DictBinaryHeader) == 40);
static_assert(sizeof(DictCodeIndex) == 12);
static_assert(sizeof(DictWordSlice) == 8);

class WubiMappedDict;
class FullCodeIndex;

enum class PrimaryDictValidationStatus : uint8_t {
    Valid = 0,
    EmptyPath,
    FileNotFound,
    AccessDeniedOrReadError,
    InvalidFormatOrEmpty,
    InvalidUtf8
};

struct PrimaryDictValidationResult {
    PrimaryDictValidationStatus status = PrimaryDictValidationStatus::EmptyPath;
    DWORD win32_error = ERROR_INVALID_PARAMETER;
    std::shared_ptr<const WubiMappedDict> dictionary;
    DictionaryTextDiagnostics diagnostics;

    constexpr explicit operator bool() const noexcept {
        return status == PrimaryDictValidationStatus::Valid && dictionary != nullptr;
    }
};

// Read-only memory-mapped (MapViewOfFile) or flat-buffer Wubi dictionary.
// OS pages in 4KB blocks on demand and shares physical memory across all processes.
class WubiMappedDict final {
public:
    WubiMappedDict() noexcept = default;
    ~WubiMappedDict() noexcept = default;

    WubiMappedDict(const WubiMappedDict&) = delete;
    WubiMappedDict& operator=(const WubiMappedDict&) = delete;
    WubiMappedDict(WubiMappedDict&&) = delete;
    WubiMappedDict& operator=(WubiMappedDict&&) = delete;

    // Load from a .txt / .yaml / .qdict dictionary file, using or generating a memory-mapped .qdict cache.
    static std::shared_ptr<const WubiMappedDict> LoadFromTextOrCache(
        const std::filesystem::path& txt_path);

    // Validate a user-selected primary dictionary file (.txt / .yaml / .qdict) without modifying the source file,
    // Inspect the selected source, not a cache. Partial text errors are returned for caller confirmation.
    static PrimaryDictValidationResult ValidateAndLoadPrimaryDictionary(
        const std::filesystem::path& dict_path);

    // Precompile a .txt / .yaml dictionary file directly to a .qdict binary image on disk.
    static bool CompileTextFileToQdict(
        const std::filesystem::path& txt_path,
        const std::filesystem::path& out_qdict_path);

    // Construct a WubiMappedDict directly from an in-memory .qdict binary image (e.g. loaded from HKCU registry in UWP).
    static std::shared_ptr<const WubiMappedDict> LoadFromBinaryBuffer(
        std::vector<uint8_t> bin_buffer);

    // Static in-memory cache of loaded dictionaries inside the current process
    static void ClearProcessCache() noexcept;
    static void InvalidateProcessCacheForPath(const std::filesystem::path& txt_path) noexcept;
    static size_t ProcessCacheSize() noexcept;

    // Parse a UTF-16 text/YAML dictionary into deduplicated per-code word lists.
    static void ParseTextDictEntries(
        std::wstring_view wide_content,
            std::map<uint32_t, std::vector<std::wstring>>& out_entries,
            bool preserve_rule_markers = false,
            DictionaryTextDiagnostics* diagnostics = nullptr);

    // Compile an in-memory map (packed_code -> ordered words) into the unified flat binary table format
    // (DictBinaryHeader + DictCodeIndex[] + DictWordSlice[] + wchar_t[] pool with payload_checksum).
    static void CompileEntriesToBinaryBuffer(
        const std::map<uint32_t, std::vector<std::wstring>>& entries,
        std::vector<uint8_t>& out_buffer,
        uint32_t magic = codec::kDictBinaryMagic,
        uint32_t version = codec::kDictBinaryVersion,
        uint64_t src_size = 0,
        uint64_t src_mtime = 0);

    // Decode and validate a flat binary table buffer back into an in-memory map (packed_code -> ordered words).
    static bool DecodeBinaryBufferToEntries(
        std::span<const uint8_t> buffer,
        std::map<uint32_t, std::vector<std::wstring>>& out_entries,
        uint32_t expected_magic = codec::kDictBinaryMagic,
        uint32_t expected_version = codec::kDictBinaryVersion);

    bool IsValid() const noexcept { return !code_index_.empty(); }
    bool IsMemoryMapped() const noexcept { return !mapping_.Bytes().empty(); }
    bool IsSourceModified() const noexcept;
    std::span<const uint8_t> BinaryImage() const noexcept {
        const auto mapped = mapping_.Bytes();
        return !mapped.empty() ? mapped : std::span<const uint8_t>(fallback_buffer_);
    }
    const std::filesystem::path& SourcePath() const noexcept { return source_path_; }
    size_t CodeCount() const noexcept { return code_index_.size(); }
    size_t WordCount() const noexcept { return word_slices_.size(); }

    template <typename Checkpoint, typename Visitor>
    bool VisitExact(
        uint32_t packed_code,
        Checkpoint&& checkpoint,
        Visitor&& visitor) const {
        if (packed_code == 0 || code_index_.empty()) {
            return true;
        }
        return VisitCodeRange(
            packed_code,
            packed_code,
            0,
            {},
            std::forward<Checkpoint>(checkpoint),
            std::forward<Visitor>(visitor));
    }

    template <typename Checkpoint, typename Visitor>
    bool VisitPrefix(
        uint32_t exact_code,
        uint32_t prefix_lo,
        uint32_t prefix_hi,
        Checkpoint&& checkpoint,
        Visitor&& visitor) const {
        if (prefix_lo == 0 ||
            code_index_.empty()) {
            return true;
        }
        return VisitCodeRange(
            prefix_lo,
            prefix_hi,
            exact_code,
            {},
            std::forward<Checkpoint>(checkpoint),
            std::forward<Visitor>(visitor));
    }

    template <typename Checkpoint, typename Visitor>
    bool VisitWildcard(
        std::wstring_view pattern,
        Checkpoint&& checkpoint,
        Visitor&& visitor) const {
        if (pattern.empty() || code_index_.empty()) {
            return true;
        }
        uint32_t lo = 0;
        uint32_t hi = 0xFFFFFFFFu;
        if (pattern.front() != L'z' && pattern.front() != L'Z') {
            const std::wstring_view first_char = pattern.substr(0, 1);
            lo = PackWubiCode(first_char);
            hi = PackWubiPrefixUpperBound(first_char);
        }
        return VisitCodeRange(
            lo,
            hi,
            0,
            pattern,
            std::forward<Checkpoint>(checkpoint),
            std::forward<Visitor>(visitor));
    }

    // Append exact matches for packed_code into out_words (deduplicated).
    void LookupExact(uint32_t packed_code, std::vector<std::wstring>& out_words,
                     bool single_character_only = false,
                     const FullCodeIndex* full_codes = nullptr,
                     uint64_t* scanned_entries = nullptr) const;

    // Append prefix matches in [prefix_lo, prefix_hi] (excluding exact_code) up to max_results,
    // optionally recording "word(~suffix)" progressive code hints in out_display_labels.
    void LookupPrefix(uint32_t exact_code,
                      uint32_t prefix_lo,
                      uint32_t prefix_hi,
                      std::vector<std::wstring>& out_words,
                      size_t max_results,
                      std::wstring_view typed_prefix = {},
                      std::vector<std::wstring>* out_display_labels = nullptr,
                      bool single_character_only = false,
                      uint64_t* scanned_entries = nullptr) const;

    // Append wildcard ('z') matches up to max_results, optionally recording "word(code)" display labels.
    void LookupWildcard(std::wstring_view pattern,
                        std::vector<std::wstring>& out_words,
                        size_t max_results,
                        std::vector<std::wstring>* out_display_labels = nullptr,
                        bool single_character_only = false,
                        uint64_t* scanned_entries = nullptr) const;

    // Find the longest Wubi code (up to 4 letters) associated with a single character or word.
    std::wstring FindLongestCodeForWord(std::wstring_view word) const;

    // Enumerate all (packed_code, word) pairs in lexicographical code order.
    template <typename Callback>
    void ForEachEntry(Callback&& callback) const {
        for (const auto& entry : code_index_) {
            const size_t end_idx = std::min<size_t>(
                gsl::narrow_cast<size_t>(entry.first_word_idx) + entry.word_count, word_slices_.size());
            for (size_t i = entry.first_word_idx; i < end_idx; ++i) {
                const std::wstring_view word = GetWordView(gsl::at(word_slices_, i));
                if (!word.empty()) {
                    callback(entry.packed_code, word);
                }
            }
        }
    }

private:
    template <typename Checkpoint, typename Visitor>
    bool VisitCodeRange(
        uint32_t lo,
        uint32_t hi,
        uint32_t excluded_code,
        std::wstring_view wildcard_pattern,
        Checkpoint&& checkpoint,
        Visitor&& visitor) const {
        auto it = std::lower_bound(
            code_index_.begin(),
            code_index_.end(),
            lo,
            [](const DictCodeIndex& entry, uint32_t code) noexcept {
                return entry.packed_code < code;
            });
        for (; it != code_index_.end() && it->packed_code <= hi; ++it) {
            if (!checkpoint()) {
                return false;
            }
            if (it->packed_code == excluded_code ||
                (!wildcard_pattern.empty() &&
                 !MatchesWildcardPattern(
                     it->packed_code,
                     wildcard_pattern))) {
                continue;
            }
            const size_t end = std::min<size_t>(
                gsl::narrow_cast<size_t>(it->first_word_idx) +
                    it->word_count,
                word_slices_.size());
            for (size_t index = it->first_word_idx;
                 index < end;
                 ++index) {
                if (!checkpoint()) {
                    return false;
                }
                const std::wstring_view word =
                    GetWordView(
                        gsl::at(word_slices_, index));
                if (!word.empty() &&
                    !visitor(it->packed_code, word)) {
                    return false;
                }
            }
        }
        return true;
    }

    struct CharacterCode {
        uint32_t scalar;
        uint32_t code;
    };

    std::wstring FindLongestCodeForCharacter(uint32_t scalar) const;
    bool OpenMappedFile(const std::filesystem::path& bin_path,
                        uint64_t expected_src_size,
                        uint64_t expected_src_mtime) noexcept;
    bool BindBufferView(std::span<const uint8_t> buffer,
                        uint64_t expected_src_size,
                        uint64_t expected_src_mtime) noexcept;
    void ResetViews() noexcept;
    std::wstring_view GetWordView(const DictWordSlice& slice) const noexcept;
    bool AppendWordsForCodeEntry(const DictCodeIndex& entry,
                                 std::vector<std::wstring>& out_words,
                                 size_t max_results,
                                 bool single_character_only,
                                 const FullCodeIndex* full_codes = nullptr,
                                 uint64_t* scanned_entries = nullptr) const;

    ReadOnlyFileMapping mapping_;
    std::vector<uint8_t> fallback_buffer_;
    std::filesystem::path source_path_;
    uint64_t loaded_src_size_ = 0;
    uint64_t loaded_src_mtime_ = 0;
    std::span<const DictCodeIndex> code_index_;
    std::span<const DictWordSlice> word_slices_;
    std::span<const wchar_t> char_pool_;
    mutable std::once_flag character_index_ready_;
    mutable std::vector<CharacterCode> character_codes_;
};

} // namespace qiqi
