// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/emoji.h"

#include "common/platform/fileutil.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/pinyin.h"
#include "ime/fsm/pagination.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <gsl/gsl>
#include <iterator>
#include <new>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace qiqi {
namespace {

constexpr auto kMaxCatalogBytes = 4u * 1024u * 1024u;
constexpr std::array<std::wstring_view, std::to_underlying(EmojiGroup::Count)> kGroupNames = {
    L"Smileys & Emotion", L"People & Body", L"Animals & Nature", L"Food & Drink",
    L"Travel & Places", L"Activities", L"Objects", L"Symbols", L"Flags", L"Input Symbols",
};
constexpr std::array<std::wstring_view, 12> kCommonSequences = {
    L"\U0001F60A", L"\U0001F602", L"\U0001F923", L"\u2764\uFE0F",
    L"\U0001F60D", L"\U0001F612", L"\U0001F44C", L"\U0001F618",
    L"\U0001F495", L"\U0001F601", L"\U0001F44D", L"\U0001F64C",
};

std::wstring_view TakeField(std::wstring_view& rest, wchar_t delimiter) noexcept {
    const size_t end = rest.find(delimiter);
    const auto field = rest.substr(0, end);
    rest.remove_prefix(end == std::wstring_view::npos ? rest.size() : end + 1);
    return field;
}

std::wstring_view TrimAsciiSpaces(std::wstring_view text) noexcept {
    const auto start = text.find_first_not_of(L' ');
    return start == std::wstring_view::npos ? std::wstring_view{} :
        text.substr(start, text.find_last_not_of(L' ') - start + 1);
}

constexpr wchar_t LowerAscii(wchar_t ch) noexcept {
    return ch >= L'A' && ch <= L'Z' ? gsl::narrow_cast<wchar_t>(ch - L'A' + L'a') : ch;
}

std::wstring LowerAscii(std::wstring_view text) {
    std::wstring lower(text);
    for (auto& ch : lower) ch = LowerAscii(ch);
    return lower;
}

std::wstring SearchKeys(std::wstring_view name, std::wstring_view keywords) {
    auto keys = LowerAscii(name);
    keys += L'|';
    keys += LowerAscii(keywords);
    return keys;
}

using PinyinCache = std::unordered_map<uint32_t, std::wstring>;

HRESULT BuildPinyinKeys(
    std::wstring_view text, const PinyinIndex& pinyin, PinyinCache& cache, std::wstring& keys) {
    while (!text.empty()) {
        const size_t units = dictdetail::LeadingUtf16CodepointUnits(text);
        const auto character = text.substr(0, units);
        text.remove_prefix(units);
        const auto ch = character.front();
        if ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9')) {
            keys += ch;
            continue;
        }
        if (ch > 0x7F) {
            auto [it, added] = cache.try_emplace(dictdetail::SingleUtf16Scalar(character));
            if (added) {
                const auto readings = pinyin.Readings(character);
                if (!readings.empty()) {
                    // Use the preferred Unihan reading without expanding polyphonic combinations.
                    const auto& reading = readings.front();
                    std::array<wchar_t, PinyinIndex::kMaxSyllableLength * 3> decomposed{};
                    const int count = ::FoldStringW(MAP_COMPOSITE,
                        reading.data(), gsl::narrow_cast<int>(reading.size()),
                        decomposed.data(), gsl::narrow_cast<int>(decomposed.size()));
                    if (count == 0) return LastErrorToHResult();
                    auto& syllable = it->second;
                    for (const auto part : std::span(decomposed).first(gsl::narrow_cast<size_t>(count))) {
                        if (part >= L'a' && part <= L'z') {
                            syllable += part;
                        } else if (part == L'\u0308' && !syllable.empty() && syllable.back() == L'u') {
                            syllable.back() = L'v';
                        }
                    }
                }
            }
            if (!it->second.empty()) {
                keys += it->second;
                continue;
            }
        }
        if (!keys.empty() && keys.back() != L'|') keys += L'|';
    }
    return S_OK;
}

enum class MatchRank : size_t { Exact, Prefix, Contains, None };

MatchRank RankKeywords(std::wstring_view keys, std::wstring_view query) noexcept {
    if (!keys.contains(query)) return MatchRank::None;
    auto rank = MatchRank::None;
    while (!keys.empty()) {
        const auto word = TrimAsciiSpaces(TakeField(keys, L'|'));
        if (word == query) return MatchRank::Exact;
        if (word.starts_with(query)) {
            rank = MatchRank::Prefix;
        } else if (rank == MatchRank::None && word.contains(query)) {
            rank = MatchRank::Contains;
        }
    }
    return rank;
}

} // namespace

HRESULT EmojiCatalog::OpenBundled() noexcept {
    try {
        std::filesystem::path emoji_path;
        HRESULT result = ResolveSharedRuntimeDataPath(L"emoji.tsv", emoji_path);
        if (FAILED(result)) return result;
        std::string emoji_bytes;
        result = ReadFileToUtf8StringResult(emoji_path, emoji_bytes, kMaxCatalogBytes);
        if (FAILED(result)) return result;
        PinyinIndex pinyin;
        result = pinyin.OpenBundled(true);
        if (FAILED(result)) return result;
        EmojiCatalog catalog;
        result = catalog.Load(emoji_bytes, pinyin);
        if (FAILED(result)) return result;
        std::filesystem::path symbol_path;
        result = ResolveSharedRuntimeDataPath(L"symbols.tsv", symbol_path);
        if (FAILED(result)) return result;
        std::string symbol_bytes;
        result = ReadFileToUtf8StringResult(symbol_path, symbol_bytes, kMaxCatalogBytes);
        if (FAILED(result)) return result;
        result = catalog.LoadSymbols(symbol_bytes, pinyin);
        if (FAILED(result)) return result;
        records_ = std::move(catalog.records_);
        common_ = std::move(catalog.common_);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT EmojiCatalog::Load(std::string_view bytes, const PinyinIndex& pinyin) noexcept {
    try {
        if (!pinyin.SupportsToneMarkedReadings()) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        constexpr HRESULT invalid = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        if (bytes.size() > kMaxCatalogBytes || !bytes.ends_with('\n') || bytes.contains('\0')) return invalid;
        std::wstring decoded;
        const HRESULT converted = Utf8ToWideResult(bytes, decoded);
        if (FAILED(converted)) return converted;
        std::wstring_view lines(decoded);
        if (TakeField(lines, L'\n') != L"# QiQi Emoji Catalog 1") {
            return HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION);
        }
        if (!TakeField(lines, L'\n').starts_with(L"# Unicode Emoji ") ||
            !TakeField(lines, L'\n').starts_with(L"# Unicode data copyright ") ||
            TakeField(lines, L'\n') != L"# emoji\tgroup\ten_name\ten_keywords\tzh_name\tzh_keywords") {
            return invalid;
        }

        std::vector<Record> records;
        std::unordered_set<std::wstring_view> sequences;
        PinyinCache cache;
        while (!lines.empty()) {
            auto line = TakeField(lines, L'\n');
            if (lines.empty()) {
                if (line != L"# records: " + std::to_wstring(records.size())) return invalid;
                break;
            }
            if (line.empty() || line.ends_with(L'\t') || line.contains(L'\r')) return invalid;
            const auto sequence = TakeField(line, L'\t');
            const auto group_name = TakeField(line, L'\t');
            const auto en_name = TakeField(line, L'\t');
            const auto en_keywords = TakeField(line, L'\t');
            const auto zh_name = TakeField(line, L'\t');
            const auto zh_keywords = TakeField(line, L'\t');
            const auto group = std::ranges::find(kGroupNames, group_name);
            if (!line.empty() || sequence.empty() || group == kGroupNames.end() ||
                en_name.empty() || en_keywords.empty() || zh_name.empty() || zh_keywords.empty() ||
                !sequences.insert(sequence).second) return invalid;

            Record& row = records.emplace_back(Record{
                .entry = {std::wstring(sequence), static_cast<EmojiGroup>(group - kGroupNames.begin()),
                    std::wstring(en_name), std::wstring(zh_name)},
                .english_keys = SearchKeys(en_name, en_keywords),
                .chinese_keys = SearchKeys(zh_name, zh_keywords),
                .pinyin_keys = {},
            });
            const HRESULT built = BuildPinyinKeys(row.chinese_keys, pinyin, cache, row.pinyin_keys);
            if (FAILED(built)) return built;
        }
        if (records.empty()) return invalid;

        std::vector<size_t> common;
        for (const auto sequence : kCommonSequences) {
            const auto row = std::ranges::find_if(records, [sequence](const Record& candidate) noexcept {
                return candidate.entry.sequence == sequence;
            });
            if (row != records.end()) common.push_back(gsl::narrow_cast<size_t>(row - records.begin()));
        }
        records_ = std::move(records);
        common_ = std::move(common);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT EmojiCatalog::LoadSymbols(
    std::string_view bytes,
    const PinyinIndex& pinyin) noexcept {
    try {
        if (!pinyin.SupportsToneMarkedReadings()) {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        constexpr HRESULT invalid =
            HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        if (bytes.size() > kMaxCatalogBytes ||
            !bytes.ends_with('\n') ||
            bytes.contains('\0')) {
            return invalid;
        }
        std::wstring decoded;
        const HRESULT converted =
            Utf8ToWideResult(bytes, decoded);
        if (FAILED(converted)) return converted;
        std::wstring_view lines(decoded);
        if (TakeField(lines, L'\n') !=
            L"# QiQi Symbol Catalog 1") {
            return HRESULT_FROM_WIN32(
                ERROR_UNKNOWN_REVISION);
        }
        if (TakeField(lines, L'\n') !=
            L"# symbol\ten_name\ten_keywords"
            L"\tzh_name\tzh_keywords") {
            return invalid;
        }

        std::vector<Record> additions;
        std::unordered_set<
            std::wstring_view>
            symbols;
        PinyinCache cache;
        for (const auto& existing : records_) {
            symbols.insert(existing.entry.sequence);
        }
        while (!lines.empty()) {
            auto line = TakeField(lines, L'\n');
            if (lines.empty()) {
                if (line !=
                    L"# records: " +
                        std::to_wstring(additions.size())) {
                    return invalid;
                }
                break;
            }
            if (line.empty() ||
                line.ends_with(L'\t') ||
                line.contains(L'\r')) {
                return invalid;
            }
            const auto sequence =
                TakeField(line, L'\t');
            const auto en_name =
                TakeField(line, L'\t');
            const auto en_keywords =
                TakeField(line, L'\t');
            const auto zh_name =
                TakeField(line, L'\t');
            const auto zh_keywords =
                TakeField(line, L'\t');
            if (!line.empty() ||
                sequence.empty() ||
                en_name.empty() ||
                en_keywords.empty() ||
                zh_name.empty() ||
                zh_keywords.empty() ||
                !symbols.insert(
                    sequence).second) {
                return invalid;
            }
            Record& record =
                additions.emplace_back(Record{
                    .entry = {
                        std::wstring(sequence),
                        EmojiGroup::InputSymbols,
                        std::wstring(en_name),
                        std::wstring(zh_name),
                    },
                    .english_keys =
                        SearchKeys(
                            en_name,
                            en_keywords),
                    .chinese_keys =
                        SearchKeys(
                            zh_name,
                            zh_keywords),
                    .pinyin_keys = {},
                });
            const HRESULT built =
                BuildPinyinKeys(
                    record.chinese_keys,
                    pinyin,
                    cache,
                    record.pinyin_keys);
            if (FAILED(built)) return built;
        }
        if (additions.empty()) return invalid;
        records_.reserve(
            records_.size() + additions.size());
#pragma warning(suppress : 26447) // The enclosing try/catch translates allocation failure to HRESULT.
        records_.insert(
            records_.end(),
            std::make_move_iterator(
                additions.begin()),
            std::make_move_iterator(
                additions.end()));
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

const EmojiEntry& EmojiCatalog::At(size_t index) const noexcept {
    return gsl::at(records_, index).entry;
}

std::vector<size_t> EmojiCatalog::Search(
    std::wstring_view query, std::optional<EmojiGroup> group) const {
    query = TrimAsciiSpaces(query);
    if (query.empty() && !group) {
        auto results = common_;
        results.reserve(records_.size());
        for (size_t index = 0; index < records_.size(); ++index) {
            if (!std::ranges::contains(common_, index)) results.push_back(index);
        }
        return results;
    }
    const auto normalized = LowerAscii(query);
    std::array<std::vector<size_t>, static_cast<size_t>(MatchRank::None)> ranked;
    size_t index = 0;
    for (const auto& row : records_) {
        if (!group || row.entry.group == *group) {
            const auto rank = normalized.empty() ? MatchRank::Exact : std::min({
                RankKeywords(row.english_keys, normalized),
                RankKeywords(row.chinese_keys, normalized),
                RankKeywords(row.pinyin_keys, normalized),
            });
            if (rank != MatchRank::None) gsl::at(ranked, static_cast<size_t>(rank)).push_back(index);
        }
        ++index;
    }
    auto& first = ranked.front();
    for (const auto& bucket : std::span(ranked).subspan(1)) {
        first.insert(first.end(), bucket.begin(), bucket.end());
    }
    return std::move(first);
}

EmojiSession::EmojiSession(const EmojiCatalog& catalog)
    : catalog_(catalog), matches_(catalog.Search(L"")) {}

const EmojiEntry& EmojiSession::AtResult(size_t index) const noexcept {
    return catalog_.At(gsl::at(matches_, index));
}

const EmojiEntry* EmojiSession::AtCell(size_t index) const noexcept {
    const auto [start, end] = ComputePageRange(matches_.size(), kPageSize, CurrentPage());
    return index < end - start ? &AtResult(start + index) : nullptr;
}

bool EmojiSession::Select(size_t index) noexcept {
    if (index >= matches_.size() || index == selected_) return false;
    selected_ = index;
    return true;
}

bool EmojiSession::TurnPage(bool next) noexcept {
    const size_t page = CurrentPage();
    if (next) {
        if (page + 1 >= ComputeTotalPages(matches_.size(), kPageSize)) return false;
        const auto [start, end] = ComputePageRange(matches_.size(), kPageSize, page + 1);
        return Select(start + std::min(SelectedInPage(), end - start - 1));
    }
    return page != 0 && Select(selected_ - kPageSize);
}

void EmojiSession::SetGroup(std::optional<EmojiGroup> group) {
    if (group_ == group) return;
    matches_ = catalog_.Search(query_, group);
    group_ = group;
    selected_ = 0;
}

void EmojiSession::ReplaceQuery(std::wstring query) {
    matches_ = catalog_.Search(query, group_);
    query_ = std::move(query);
    selected_ = 0;
}

bool EmojiSession::HandlesKey(uint32_t vk, bool shift) noexcept {
    if (vk >= 'A' && vk <= 'Z') return true;
    if (shift) return false;
    return (vk >= '1' && vk <= '9') || vk == VK_TAB ||
        vk == VK_SPACE || vk == VK_BACK || vk == VK_ESCAPE || vk == VK_RETURN ||
        vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN ||
        vk == VK_PRIOR || vk == VK_NEXT || vk == VK_OEM_MINUS || vk == VK_OEM_PLUS;
}

EmojiKeyResult EmojiSession::ProcessKey(uint32_t vk, bool shift) {
    if (!HandlesKey(vk, shift)) return {};
    if (vk == VK_ESCAPE) return {.effect = EmojiKeyEffect::Dismiss};
    if (vk == VK_TAB) {
        const auto next = group_ ? std::to_underlying(*group_) + 1 : 0;
        SetGroup(next < std::to_underlying(EmojiGroup::Count) ?
            std::optional{static_cast<EmojiGroup>(next)} : std::nullopt);
        return {.effect = EmojiKeyEffect::Update};
    }
    if (vk == VK_RETURN || (vk >= '1' && vk <= '9')) {
        const auto* entry = vk == VK_RETURN ? Selected() : AtCell(vk - '1');
        if (entry) return {EmojiKeyEffect::Commit, entry->sequence};
        return {.effect = EmojiKeyEffect::Unchanged};
    }
    if (vk == VK_PRIOR || vk == VK_NEXT || vk == VK_OEM_MINUS || vk == VK_OEM_PLUS) {
        return {.effect = TurnPage(vk == VK_NEXT || vk == VK_OEM_PLUS) ?
            EmojiKeyEffect::Update : EmojiKeyEffect::Unchanged};
    }
    if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) {
        const bool forward = vk == VK_RIGHT || vk == VK_DOWN;
        const size_t distance = vk == VK_UP || vk == VK_DOWN ? kColumns : 1;
        const bool moved = forward ? Select(selected_ + distance) :
            selected_ >= distance && Select(selected_ - distance);
        return {.effect = moved ? EmojiKeyEffect::Update : EmojiKeyEffect::Unchanged};
    }
    auto next = query_;
    if (vk == VK_BACK) {
        if (next.empty()) return {.effect = EmojiKeyEffect::Unchanged};
        next.pop_back();
    } else {
        if (next.size() >= kMaxQueryLength ||
            (vk == VK_SPACE && (next.empty() || next.back() == L' '))) {
            return {.effect = EmojiKeyEffect::Unchanged};
        }
        next += vk == VK_SPACE ? L' ' : gsl::narrow_cast<wchar_t>(vk - 'A' + L'a');
    }
    ReplaceQuery(std::move(next));
    return {.effect = EmojiKeyEffect::Update};
}

} // namespace qiqi
