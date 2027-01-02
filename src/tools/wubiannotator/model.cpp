// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/model.h"

#include "common/platform/fileutil.h"
#include "common/storage/dictimports.h"
#include "common/support/dictcodec.h"
#include "common/support/utf16.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <gsl/gsl>
#include <nlohmann/json.hpp>
#include <optional>
#include <ranges>
#include <set>

namespace qiqi::wubi_annotation {
namespace {

using Json = nlohmann::ordered_json;
constexpr std::string_view kDraftFormat = "qiqi-wubi-stroke-draft";
constexpr size_t kMaxDraftBytes = 16 * 1024 * 1024;
constexpr size_t kGlyphCacheCapacity = 32;
constexpr HRESULT kInvalid = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

auto Fail(HRESULT hr, const wchar_t* zh, const wchar_t* en, std::wstring_view character = {}) {
    return std::unexpected(Problem{hr, zh, en, std::wstring(character)});
}

size_t DraftRootCount(std::wstring_view roots) noexcept {
    size_t count = 0;
    for (const auto field : std::views::split(roots, L'|')) {
        const std::wstring_view root(field);
        const auto colon = root.find(L':');
        if (colon == std::wstring_view::npos || colon == 0 || root.size() - colon != 2 ||
            root.back() < L'A' || root.back() > L'Y' ||
            root.find_first_of(L"\t\r\n") != std::wstring_view::npos || root.contains(L'\0')) return 0;
        ++count;
    }
    return count;
}

std::optional<std::vector<size_t>> ParseTakeOrder(std::wstring_view positions, size_t roots) {
    if (positions == L"-" && roots == 1) return std::vector<size_t>{0};
    std::vector<size_t> order;
    for (const auto field : std::views::split(positions, L',')) {
        const std::wstring_view token(field);
        size_t position = 0;
        if (token == L"末") {
            position = roots;
        } else {
            if (token.empty() || token.front() == L'0') return std::nullopt;
            for (const wchar_t digit : token) {
                if (digit < L'0' || digit > L'9' || position > roots) return std::nullopt;
                position = position * 10 + gsl::narrow_cast<size_t>(digit - L'0');
            }
        }
        if (position == 0 || position > roots || (!order.empty() && order.back() >= position - 1)) return std::nullopt;
        order.push_back(position - 1);
    }
    if (order.empty()) return std::nullopt;
    return order;
}

AnnotationCoverage AssessMarks(const Groups& groups, const Split& split, size_t stroke_count) noexcept {
    Expects(stroke_count <= kMaxStrokes);
    AnnotationCoverage coverage;
    std::bitset<kMaxStrokes> assigned;
    coverage.exceeds_root_limit = groups.size() > kMaxStrokes;
    for (size_t root = 0; root < groups.size(); ++root) {
        const auto& group = gsl::at(groups, root);
        if (group.empty() && root < kMaxStrokes) coverage.missing_roots.set(root);
        for (const auto stroke : group) {
            Expects(stroke > 0 && stroke <= stroke_count);
            assigned.set(stroke - 1);
        }
    }
    if (assigned.none()) return {};
    if (!split.text.selected_roots_only) {
        for (size_t i = 0; i < stroke_count; ++i) {
            if (!assigned.test(i)) coverage.missing_strokes.set(i);
        }
    }
    coverage.status = coverage.exceeds_root_limit || coverage.missing_roots.any() || coverage.missing_strokes.any()
        ? AnnotationStatus::Partial : AnnotationStatus::Complete;
    return coverage;
}

constexpr bool GlyphMissing(HRESULT hr) noexcept {
    return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
}

Json ParseDocument(std::string_view input) {
    bool acceptable_depth = true;
    auto parsed = Json::parse(StripUtf8Bom(input), [&](int depth, Json::parse_event_t, Json&) {
        acceptable_depth = acceptable_depth && depth <= 16;
        return acceptable_depth;
    }, false);
    if (!acceptable_depth) return Json(Json::value_t::discarded);
    return parsed;
}

std::optional<unsigned> NumberIndex(const Json& value, unsigned limit, unsigned minimum) {
    if (!value.is_number()) return std::nullopt;
    const double number = value.get<double>();
    if (number < minimum || number > limit || std::trunc(number) != number) return std::nullopt;
    return gsl::narrow_cast<unsigned>(number);
}

void AppendCharacters(std::vector<std::wstring>& target, const std::vector<std::wstring>& values) {
    std::set<std::wstring, std::less<>> seen(target.begin(), target.end());
    for (const auto& value : values) {
        if (seen.insert(value).second) target.push_back(value);
    }
}

Json DraftRecord(std::wstring_view character, std::string_view fingerprint,
    const WubiDecomposition& split, const Groups& groups) {
    return {{"character", WideToUtf8(character)}, {"outlineSha256", fingerprint},
        {"rootOrder", WideToUtf8(split.roots)}, {"positions", WideToUtf8(split.taken_positions)},
        {"rootStrokes", groups}};
}

std::string SerializeDraft(const std::vector<std::wstring>& characters, const Json& records) {
    auto output = "{\n  \"format\": " + Json(kDraftFormat).dump() + ",\n  \"version\": 1,\n  \"characters\": [";
    std::string_view separator;
    for (const auto& name : characters) {
        output.append(separator).append(Json(WideToUtf8(name)).dump());
        separator = ", ";
    }
    output.append("],\n  \"entries\": ");
    const auto entries = records.dump(2);
    separator = {};
    for (const auto line : std::views::split(std::string_view(entries), '\n')) {
        output.append(separator).append(std::string_view(line));
        separator = "\n  ";
    }
    output.append("\n}\n");
    return output;
}

HRESULT AppendJson(std::wstring& text, const Json& value) {
    std::wstring decoded;
    const HRESULT hr = Utf8ToWideResult(value.dump(), decoded);
    if (SUCCEEDED(hr)) text.append(decoded);
    return hr;
}

HRESULT BuildRawText(const Json& source, Glyph& glyph) {
    glyph.raw_ranges.resize(glyph.paths.size());
    auto& output = glyph.raw_text;
    output = L"{\r";
    for (auto field = source.begin(); field != source.end(); ++field) {
        output.append(L"  ");
        HRESULT hr = AppendJson(output, Json(field.key()));
        if (FAILED(hr)) return hr;
        output.append(L": ");
        const bool numbered = field.key() == "strokes" || field.key() == "medians";
        const bool radical = field.key() == "radStrokes";
        if ((numbered || radical) && field->is_array() && !field->empty()) {
            output.append(L"[\r");
            size_t index = 0;
            for (const auto& item : *field) {
                output.append(L"    ");
                const LONG start = gsl::narrow_cast<LONG>(output.size());
                hr = AppendJson(output, item);
                if (FAILED(hr)) return hr;
                const auto stroke = radical
                    ? NumberIndex(item, gsl::narrow_cast<unsigned>(glyph.paths.size() - 1), 0)
                    : std::optional<unsigned>{gsl::narrow_cast<unsigned>(index)};
                if (stroke && *stroke < glyph.raw_ranges.size()) {
                    gsl::at(glyph.raw_ranges, *stroke).push_back({start, gsl::narrow_cast<LONG>(output.size())});
                }
                output.append(++index == field->size() ? L"\r" : L",\r");
            }
            output.append(L"  ]");
        } else {
            hr = AppendJson(output, *field);
            if (FAILED(hr)) return hr;
        }
        output.append(std::next(field) == source.end() ? L"\r" : L",\r");
    }
    output.push_back(L'}');
    return S_OK;
}

} // namespace

Result<Glyph> ParseGlyph(std::string_view input, std::wstring_view character) {
    const Json source = ParseDocument(input);
    if (!source.is_object()) return Fail(kInvalid, L"字形 JSON 格式无效。", L"Invalid glyph JSON.", character);
    if (const auto declared = source.find("character"); declared != source.end() &&
        *declared != WideToUtf8(character)) {
        return Fail(kInvalid, L"字形与所选汉字不符。", L"The outline is for a different character.", character);
    }
    const auto strokes = source.find("strokes");
    if (strokes == source.end() || !strokes->is_array() || strokes->empty() || strokes->size() > kMaxStrokes) {
        return Fail(kInvalid, L"字形的笔画数组无效。", L"Invalid glyph stroke array.", character);
    }
    Glyph glyph;
    for (const auto& stroke : *strokes) {
        auto& path = glyph.paths.emplace_back();
        if (!stroke.is_string() || FAILED(ParseStrokePath(stroke.get_ref<const std::string&>(), path))) {
            return Fail(kInvalid, L"存在无法解析的笔画轮廓。", L"A stroke outline could not be parsed.", character);
        }
    }
    glyph.medians.resize(glyph.paths.size());
    const auto medians = source.find("medians");
    if (medians != source.end() && medians->is_array()) {
        for (size_t i = 0; i < std::min(medians->size(), glyph.paths.size()); ++i) {
            const auto& line = medians->at(i);
            if (!line.is_array() || line.size() < 2) continue;
            std::vector<D2D1_POINT_2F> points;
            for (const auto& point : line) {
                if (!point.is_array() || point.size() != 2 || !point.at(0).is_number() || !point.at(1).is_number()) {
                    break;
                }
                const double x = point.at(0).get<double>();
                const double y = point.at(1).get<double>();
                if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > 16384 || std::abs(y) > 16384) break;
                points.push_back({gsl::narrow_cast<float>(x), gsl::narrow_cast<float>(y)});
            }
            if (points.size() == line.size()) gsl::at(glyph.medians, i) = std::move(points);
        }
    }
    const HRESULT hashed = dict_import::Fingerprint(strokes->dump(), glyph.fingerprint);
    if (FAILED(hashed)) return Fail(hashed, L"无法校验字形版本。", L"Could not identify the outline revision.", character);
    const HRESULT formatted = BuildRawText(source, glyph);
    if (FAILED(formatted)) return Fail(formatted, L"无法格式化笔画数据。", L"Could not format the stroke data.", character);
    return glyph;
}

Result<void> Document::OpenTable(const std::filesystem::path& path) {
    const HRESULT hr = path.empty() ? index_.OpenBundled() : index_.Open(path);
    if (FAILED(hr)) return Fail(hr, L"无法打开拆字表。", L"Could not open the decomposition table.");
    return {};
}

Result<void> Document::SetGlyphFolder(const std::filesystem::path& path) {
    const DWORD attributes = ::GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return Fail(LastErrorToHResult(), L"无法访问笔画目录。", L"Could not access the outline directory.");
    }
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return Fail(HRESULT_FROM_WIN32(ERROR_DIRECTORY), L"请选择笔画目录。", L"Select an outline directory.");
    }
    glyph_folder_ = path;
    cache_.clear();
    return {};
}

Result<Split> Document::Describe(std::wstring_view character) const {
    Split split;
    const HRESULT hr = index_.Lookup(character, split.text);
    if (hr != S_OK) {
        return Fail(hr == S_FALSE ? HRESULT_FROM_WIN32(ERROR_NOT_FOUND) : hr,
            L"拆字表中没有可用记录。", L"No usable decomposition entry.", character);
    }
    for (const auto field : std::views::split(std::wstring_view(split.text.roots), L'|')) {
        split.roots.emplace_back(std::wstring_view(field));
    }
    auto order = ParseTakeOrder(split.text.taken_positions, split.roots.size());
    if (!order) return Fail(kInvalid, L"拆字表的取根位置无效。", L"Invalid root take position.", character);
    split.take_order = std::move(*order);
    return split;
}

Result<std::vector<std::wstring>> Document::Filter(std::wstring_view text) {
    if (std::ranges::all_of(text, [](wchar_t ch) { return std::iswspace(ch) != 0; })) return worklist_;
    std::vector<std::wstring> matches;
    std::set<std::wstring_view> seen;
    WubiDecomposition split;
    for (const std::wstring_view character : utf16::SplitUtf16Codepoints(text)) {
        if (!seen.insert(character).second) continue;
        const HRESULT hr = index_.Lookup(character, split);
        if (FAILED(hr)) return Fail(hr, L"无法筛选拆字表。", L"Could not filter the decomposition table.", character);
        if (hr == S_OK) matches.emplace_back(character);
    }
    AppendCharacters(worklist_, matches);
    return matches;
}

std::vector<std::wstring> Document::AppendUnmarked(size_t limit) {
    std::set<uint32_t> queued;
    for (const auto& name : worklist_) queued.insert(utf16::SingleUtf16Scalar(name));
    std::vector<std::wstring> added;
    for (const uint32_t scalar : index_.Scalars()) {
        if (added.size() == limit) break;
        if (queued.contains(scalar)) continue;
        auto name = utf16::ScalarText(scalar);
        if (!HasMarks(name)) added.push_back(std::move(name));
    }
    worklist_.append_range(added);
    return added;
}

Result<std::shared_ptr<const Glyph>> Document::ReadGlyph(std::wstring_view character, std::stop_token stop,
    const LoadProgressSink& report_progress, LoadProgress progress) {
    Expects(utf16::IsSingleUtf16Codepoint(character));
    if (stop.stop_requested()) {
        return Fail(HRESULT_FROM_WIN32(ERROR_CANCELLED), L"已取消笔画读取。", L"Stroke data loading was cancelled.");
    }
    const auto cached = std::ranges::find_if(cache_, [&](const auto& entry) { return entry.first == character; });
    if (cached != cache_.end()) {
        cache_.splice(cache_.begin(), cache_, cached);
        return cache_.front().second;
    }
    std::string bytes;
    const auto name = std::wstring(character) + L".json";
    const auto cache_file = online_cache_ / name;
    HRESULT hr = glyph_folder_.empty() ? HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) :
        ReadFileToUtf8StringResult(glyph_folder_ / name, bytes, kMaxGlyphBytes);
    if (GlyphMissing(hr) && !online_cache_.empty()) {
        hr = ReadFileToUtf8StringResult(cache_file, bytes, kMaxGlyphBytes);
    }
    const bool downloaded = GlyphMissing(hr) && !online_cache_.empty();
    if (downloaded) {
        if (report_progress) {
            progress.downloading_outline = true;
            report_progress(progress);
        }
        hr = download_.Read(character, stop, bytes);
        if (FAILED(hr)) return Fail(hr, L"无法下载笔画数据。", L"Could not download stroke data.", character);
    } else if (FAILED(hr)) {
        return Fail(hr, L"无法读取本地笔画。", L"Could not read the local outline.", character);
    }
    auto parsed = ParseGlyph(bytes, character);
    if (!parsed) return std::unexpected(std::move(parsed.error()));
    if (downloaded) {
        const HRESULT saved = WriteFileAtomicallyResult(cache_file, codec::AsByteSpan(bytes));
        if (FAILED(saved)) return Fail(saved, L"无法保存笔画数据缓存。", L"Could not save the stroke data cache.", character);
    }
    auto glyph = std::make_shared<const Glyph>(std::move(*parsed));
    cache_.emplace_front(std::wstring(character), glyph);
    if (cache_.size() > kGlyphCacheCapacity) cache_.pop_back();
    return glyph;
}

Result<Selection> Document::Select(std::wstring_view character, std::stop_token stop,
    const LoadProgressSink& report_progress) {
    auto split = Describe(character);
    if (!split) return std::unexpected(std::move(split.error()));
    auto glyph = ReadGlyph(character, stop, report_progress);
    if (!glyph) return std::unexpected(std::move(glyph.error()));
    const auto found = entries_.find(character);
    if (found != entries_.end() && found->second.outline_fingerprint != (*glyph)->fingerprint) {
        return Fail(kInvalid, L"本地字形与草稿标注版本不同。", L"The local outline does not match the draft revision.", character);
    }
    std::wstring name(character);
    if (found == entries_.end()) entries_.emplace(name, Entry{(*glyph)->fingerprint, Groups(split->roots.size())});
    if (std::ranges::find(worklist_, character) == worklist_.end()) worklist_.push_back(name);
    return Selection{std::move(name), std::move(*split), std::move(*glyph)};
}

Result<Document::ValidatedDraft> Document::ReadDraft(const std::filesystem::path& file, std::stop_token stop,
    const LoadProgressSink& report_progress, RecoveredDraft* recovery) {
    std::string bytes;
    const HRESULT read = ReadFileToUtf8StringResult(file, bytes, kMaxDraftBytes);
    if (FAILED(read)) return Fail(read, L"无法打开标注草稿。", L"Could not open the annotation draft.");
    const Json draft = ParseDocument(bytes);
    if (!draft.is_object() || !draft.contains("format") || draft.at("format") != Json(kDraftFormat) ||
        !draft.contains("version") || draft.at("version") != 1 || !draft.contains("entries") ||
        !draft.at("entries").is_array()) {
        return Fail(kInvalid, L"不支持的标注草稿格式。", L"Unsupported annotation draft format.");
    }
    const auto& records = draft.at("entries");
    const bool has_characters = draft.contains("characters");
    const auto& names = has_characters ? draft.at("characters") : records;
    if (!names.is_array() || names.empty() || names.size() > 6763 || records.size() > names.size()) {
        return Fail(kInvalid, L"草稿字清单无效。", L"Invalid draft character list.");
    }
    ValidatedDraft validated;
    std::set<std::wstring, std::less<>> listed;
    for (const auto& item : names) {
        const Json* name = has_characters ? &item : (item.is_object() && item.contains("character") ? &item.at("character") : nullptr);
        if (!name || !name->is_string()) return Fail(kInvalid, L"草稿字清单含无效记录。", L"Invalid character in draft list.");
        std::wstring value = Utf8ToWide(name->get_ref<const std::string&>());
        auto split = Describe(value);
        if (!split) return std::unexpected(std::move(split.error()));
        if (!listed.insert(value).second) return Fail(kInvalid, L"草稿字清单有重复字。", L"Duplicate character in draft list.", value);
        validated.characters.push_back(std::move(value));
    }
    struct PendingEntry {
        std::wstring character;
        Split split;
        std::string_view fingerprint;
        Groups groups;
        unsigned last_stroke;
        bool roots_changed;
    };
    std::vector<PendingEntry> pending;
    std::set<std::wstring, std::less<>> seen;
    pending.reserve(records.size());
    for (const auto& record : records) {
        if (!record.is_object() || !record.contains("character") || !record.at("character").is_string() ||
            !record.contains("rootOrder") || !record.at("rootOrder").is_string() ||
            !record.contains("positions") || !record.at("positions").is_string() ||
            !record.contains("outlineSha256") || !record.at("outlineSha256").is_string() ||
            !record.contains("rootStrokes") || !record.at("rootStrokes").is_array()) {
            return Fail(kInvalid, L"草稿记录缺少必要字段。", L"A draft entry is missing required fields.");
        }
        auto value = Utf8ToWide(record.at("character").get_ref<const std::string&>());
        if (!listed.contains(value) || !seen.insert(value).second) {
            return Fail(kInvalid, L"草稿字不在清单中或记录重复。", L"Unlisted or duplicate draft entry.", value);
        }
        auto split = Describe(value);
        if (!split) return std::unexpected(std::move(split.error()));
        const auto root_order = Utf8ToWide(record.at("rootOrder").get_ref<const std::string&>());
        const auto positions = Utf8ToWide(record.at("positions").get_ref<const std::string&>());
        const auto& fingerprint = record.at("outlineSha256").get_ref<const std::string&>();
        const auto root_count = DraftRootCount(root_order);
        if (root_count == 0 || !ParseTakeOrder(positions, root_count) || !dict_import::IsFingerprint(fingerprint)) {
            return Fail(kInvalid, L"草稿的字根、取码位置或笔画哈希无效。",
                L"Invalid draft roots, take positions, or outline hash.", value);
        }
        if (record.at("rootStrokes").size() != root_count) {
            return Fail(kInvalid, L"草稿的笔画分组数与字根数不符。", L"Draft group count does not match root count.", value);
        }
        Groups groups;
        std::bitset<kMaxStrokes> assigned;
        unsigned last_stroke = 0;
        for (const auto& group : record.at("rootStrokes")) {
            if (!group.is_array()) return Fail(kInvalid, L"草稿的笔画分组不是数组。", L"The draft stroke group is not an array.", value);
            auto& target = groups.emplace_back();
            for (const auto& item : group) {
                const auto stroke = NumberIndex(item, gsl::narrow_cast<unsigned>(kMaxStrokes), 1);
                if (!stroke || assigned.test(*stroke - 1)) {
                    return Fail(kInvalid, L"草稿的笔画编号重复或越界。", L"Duplicate or out-of-range stroke index.", value);
                }
                assigned.set(*stroke - 1);
                last_stroke = std::max(last_stroke, *stroke);
                target.push_back(*stroke);
            }
        }
        const bool roots_changed = root_order != split->text.roots || positions != split->text.taken_positions;
        pending.push_back({std::move(value), std::move(*split), fingerprint, std::move(groups), last_stroke, roots_changed});
    }
    if (!recovery) {
        const auto changed = std::ranges::find(pending, true, &PendingEntry::roots_changed);
        if (changed != pending.end()) {
            return Fail(kInvalid, L"草稿的字根或取码顺序已变化。", L"Draft roots or take order changed.", changed->character);
        }
    }

    std::set<std::wstring, std::less<>> stale;
    auto compatible = Json::array();
    LoadProgress progress{.total_entries = records.size()};
    if (report_progress && !records.empty()) report_progress(progress);
    for (auto& entry : pending) {
        const auto& value = entry.character;
        auto glyph = ReadGlyph(value, stop, report_progress, progress);
        if (!glyph) return std::unexpected(std::move(glyph.error()));
        const bool outline_changed = entry.fingerprint != (*glyph)->fingerprint;
        if (outline_changed && !recovery) {
            return Fail(kInvalid, L"草稿的笔画版本与本地字形不符。", L"Draft outlines differ from the local revision.", value);
        }
        // Only a matching outline can establish the original range of stroke indices.
        if (!outline_changed && entry.last_stroke > (*glyph)->paths.size()) {
            return Fail(kInvalid, L"草稿的笔画编号重复或越界。", L"Duplicate or out-of-range stroke index.", value);
        }
        if (recovery) {
            if (entry.roots_changed || outline_changed) stale.insert(value);
            else compatible.push_back(DraftRecord(value, entry.fingerprint, entry.split.text, entry.groups));
        } else {
            for (auto& group : entry.groups) std::ranges::sort(group);
            const auto coverage = AssessMarks(entry.groups, entry.split, (*glyph)->paths.size());
            validated.entries.emplace(std::move(entry.character), Entry{(*glyph)->fingerprint, std::move(entry.groups), coverage});
        }
        ++progress.checked_entries;
        if (report_progress) report_progress(progress);
    }
    if (stop.stop_requested()) {
        return Fail(HRESULT_FROM_WIN32(ERROR_CANCELLED), L"已取消导入草稿。", L"Draft import was cancelled.");
    }
    if (recovery) {
        recovery->bytes_ = SerializeDraft(validated.characters, compatible);
        for (const auto& value : validated.characters) {
            if (stale.contains(value)) recovery->stale_characters.push_back(value);
        }
    }
    return validated;
}

Result<std::wstring> Document::Import(const std::filesystem::path& file, std::stop_token stop,
    const LoadProgressSink& report_progress, DraftImportConflicts conflicts) {
    auto imported = ReadDraft(file, stop, report_progress);
    if (!imported) return std::unexpected(std::move(imported.error()));
    if (conflicts == DraftImportConflicts::Reject) {
        for (const auto& [character, entry] : imported->entries) {
            if (unsaved_marks_.contains(character) && entries_.at(character).groups != entry.groups) {
                return Fail(kDraftImportConflict, L"导入会覆盖尚未导出的标注。",
                    L"Importing would overwrite unexported annotations.", character);
            }
        }
    }
    auto combined_worklist = worklist_;
    AppendCharacters(combined_worklist, imported->characters);
    while (!imported->entries.empty()) {
        auto node = imported->entries.extract(imported->entries.begin());
        unsaved_marks_.erase(node.key());
        entries_.erase(node.key());
        entries_.insert(std::move(node));
    }
    worklist_.swap(combined_worklist);
    const auto first_pending = std::ranges::find_if(imported->characters, [&](const auto& value) { return !HasMarks(value); });
    return std::move(first_pending == imported->characters.end() ? imported->characters.front() : *first_pending);
}

Result<RecoveredDraft> Document::Recover(const std::filesystem::path& file, std::stop_token stop,
    const LoadProgressSink& report_progress) {
    RecoveredDraft recovery;
    if (auto validated = ReadDraft(file, stop, report_progress, &recovery); !validated) {
        return std::unexpected(std::move(validated.error()));
    }
    return recovery;
}

Result<void> RecoveredDraft::Save(const std::filesystem::path& file) const {
    const auto save_error = [](HRESULT hr) {
        return Fail(hr, L"无法保存恢复的草稿副本。", L"Could not save the recovered draft copy.");
    };
    if (bytes_.size() > kMaxDraftBytes) return save_error(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
    const ScopedFileHandle output(::CreateFileW(file.c_str(), GENERIC_WRITE | DELETE, 0, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL | SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr));
    if (!output) {
        const DWORD error = ::GetLastError();
        if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS) {
            return Fail(Win32ErrorToHResult(error), L"请选择一个新的草稿文件名。", L"Choose a new filename for the recovered draft.");
        }
        return save_error(Win32ErrorToHResult(error));
    }
    const auto size = gsl::narrow_cast<DWORD>(bytes_.size());
    DWORD written = 0;
    const BOOL saved = ::WriteFile(output.Get(), bytes_.data(), size, &written, nullptr);
    if (!saved || size != written) {
        const auto error = saved ? E_FAIL : LastErrorToHResult();
        FILE_DISPOSITION_INFO remove{TRUE};
        std::ignore = ::SetFileInformationByHandle(output.Get(), FileDispositionInfo, &remove, sizeof(remove));
        return save_error(error);
    }
    return {};
}

Result<void> Document::Export(const std::filesystem::path& file) const {
    auto records = Json::array();
    for (const auto& value : worklist_) {
        if (const auto found = entries_.find(value); found != entries_.end()) {
            auto split = Describe(value);
            if (!split) return std::unexpected(std::move(split.error()));
            records.push_back(DraftRecord(value, found->second.outline_fingerprint, split->text, found->second.groups));
        }
    }
    const auto output = SerializeDraft(worklist_, records);
    const HRESULT hr = WriteFileAtomicallyResult(file, codec::AsByteSpan(output));
    if (FAILED(hr)) return Fail(hr, L"无法保存标注草稿。", L"Could not save the annotation draft.");
    return {};
}

const Groups& Document::Marks(const Selection& selection) const {
    return entries_.at(selection.character).groups;
}

AnnotationCoverage Document::Coverage(std::wstring_view character) const {
    const auto found = entries_.find(character);
    return found == entries_.end() ? AnnotationCoverage{} : found->second.coverage;
}

bool Document::HasMarks(std::wstring_view character) const {
    return Coverage(character).status != AnnotationStatus::Unmarked;
}

AnnotationCounts Document::CountByStatus() const noexcept {
    AnnotationCounts counts;
    for (const auto& entry : entries_ | std::views::values) {
        if (entry.coverage.status == AnnotationStatus::Partial) ++counts.partial;
        else if (entry.coverage.status == AnnotationStatus::Complete) ++counts.complete;
    }
    const auto marked = counts.partial + counts.complete;
    const auto total = CharacterCount();
    Expects(marked <= total);
    counts.unmarked = total - marked;
    return counts;
}

bool Document::Toggle(const Selection& selection, size_t root, unsigned stroke) {
    auto& entry = entries_.at(selection.character);
    auto& groups = entry.groups;
    auto& target = gsl::at(groups, root);
    Expects(stroke > 0 && stroke <= selection.glyph->paths.size());
    unsaved_marks_.insert(selection.character);
    const bool remove = std::ranges::find(target, stroke) != target.end();
    if (!remove) {
        target.insert(std::ranges::lower_bound(target, stroke), stroke);
    }
    for (size_t i = 0; i < groups.size(); ++i) {
        if (i != root || remove) std::erase(gsl::at(groups, i), stroke);
    }
    entry.coverage = AssessMarks(groups, selection.split, selection.glyph->paths.size());
    return !remove;
}

void Document::Clear(const Selection& selection) {
    auto& entry = entries_.at(selection.character);
    if (entry.coverage.status == AnnotationStatus::Unmarked) return;
    unsaved_marks_.insert(selection.character);
    for (auto& group : entry.groups) group.clear();
    entry.coverage = {};
}

} // namespace qiqi::wubi_annotation
