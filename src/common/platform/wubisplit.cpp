// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/platform/wubisplit.h"
#include "common/log/logger.h"
#include "common/support/dictcodec.h"
#include "common/support/RAII.h"
#include "common/support/utf16.h"

#include <algorithm>
#include <array>
#include <gsl/gsl>
#include <new>
#include <ranges>
#include <utility>

namespace qiqi {
namespace {

constexpr auto kInvalidTable = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
constexpr size_t kMaxTableBytes = 64u * 1024u * 1024u;
constexpr size_t kMaxRowBytes = 4u * 1024u;
constexpr std::string_view kVersionPrefix = "# QiQi Wubi 86 Decomposition ";
constexpr std::string_view kColumns =
    "字符\t规则\t字根序\t取根位置\t末笔\t字型\t识别键\t笔画键序\t全码\t简码\t提示";
constexpr std::wstring_view kSelectedRootsRule = L"首三末（仅展示取码字根）";
constexpr std::wstring_view kFormedRootRule = L"成字字根";
constexpr size_t kRuleColumn = 1;
constexpr size_t kRootsColumn = 2;
constexpr size_t kPositionsColumn = 3;
constexpr size_t kIdentifierColumn = 6;
constexpr size_t kStrokeKeysColumn = 7;
constexpr size_t kFullCodeColumn = 8;
constexpr size_t kShortCodeColumn = 9;
constexpr size_t kNoteColumn = 10;
using DecompositionColumns = std::array<std::wstring_view, kNoteColumn + 1>;

std::string_view TakeLine(std::string_view& text) noexcept {
    const size_t end = text.find('\n');
    if (end == std::string_view::npos) return {};
    const auto line = text.substr(0, end);
    text.remove_prefix(end + 1);
    return line;
}

bool ReadColumns(std::wstring_view line, DecompositionColumns& columns) noexcept {
    if (line.contains(L'\r') || line.contains(L'\0')) return false;
    size_t column = 0;
    for (const auto field : std::views::split(line, L'\t')) {
        if (column >= columns.size() || field.empty()) return false;
        gsl::at(columns, column++) = std::wstring_view(field);
    }
    return column == columns.size();
}

} // namespace

HRESULT WubiDecompositionIndex::Open(const std::filesystem::path& path) noexcept {
    return OpenSource(&path);
}

HRESULT WubiDecompositionIndex::OpenBundled() noexcept {
    return OpenSource(nullptr);
}

uint64_t WubiDecompositionIndex::Fingerprint() const noexcept {
    return codec::ComputeFnv1a64(mapping_.Bytes());
}

HRESULT WubiDecompositionIndex::OpenSource(const std::filesystem::path* path) noexcept {
    RuntimeDataMapping mapped;
    const HRESULT opened = mapped.Open(path, RuntimeDataSection::WubiSplit, 1, kMaxTableBytes);
    if (FAILED(opened)) return opened;

    const auto bytes = mapped.Text();
    auto rest = bytes;
    const auto version = TakeLine(rest);
    if (!version.starts_with(kVersionPrefix)) return kInvalidTable;
    if (version.substr(kVersionPrefix.size()) != "1") return HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION);
    if (!TakeLine(rest).starts_with("# ") || TakeLine(rest) != kColumns) return kInvalidTable;

    try {
        std::vector<Row> rows;
        std::wstring decoded;
        uint32_t previous = 0;
        while (!rest.empty()) {
            const size_t offset = bytes.size() - rest.size();
            const auto line = TakeLine(rest);
            if (line.empty() || line.size() > kMaxRowBytes) return kInvalidTable;
            const HRESULT read = Utf8ToWideResult(line, decoded);
            if (FAILED(read)) return read;
            DecompositionColumns columns{};
            if (!ReadColumns(decoded, columns)) return kInvalidTable;
            const auto scalar = utf16::SingleUtf16Scalar(columns.front());
            if (scalar <= previous) return kInvalidTable;
            rows.push_back({scalar, gsl::narrow_cast<uint32_t>(offset)});
            previous = scalar;
        }
        if (rows.empty()) return kInvalidTable;
        mapping_ = std::move(mapped);
        rows_ = std::move(rows);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT WubiDecompositionIndex::AcquireBundled(
    std::shared_ptr<const WubiDecompositionIndex>& output) noexcept {
    static SRWLOCK cache_lock{};
    static std::weak_ptr<const WubiDecompositionIndex> cache;
    const ScopedSrwExclusiveLock lock(cache_lock);
    if (auto shared = cache.lock()) {
        output = std::move(shared);
        return S_OK;
    }
    try {
        auto index = std::make_shared<WubiDecompositionIndex>();
        const HRESULT opened = index->OpenBundled();
        if (FAILED(opened)) return opened;
        QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "WubiDecomposition(stage=data-ready, rows={}, bytes={})",
            index->rows_.size(), index->mapping_.Bytes().size());
        cache = index;
        output = std::move(index);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT WubiDecompositionIndex::Lookup(std::wstring_view character, WubiDecomposition& output) const noexcept {
    const auto scalar = utf16::SingleUtf16Scalar(character);
    if (!scalar) return S_FALSE;
    const auto row = std::ranges::lower_bound(rows_, scalar, {}, &Row::scalar);
    if (row == rows_.end() || row->scalar != scalar) return S_FALSE;
    try {
        auto text = mapping_.Text().substr(row->offset);
        std::wstring decoded;
        const HRESULT read = Utf8ToWideResult(TakeLine(text), decoded);
        if (FAILED(read)) return read;
        DecompositionColumns columns{};
        if (!ReadColumns(decoded, columns)) return kInvalidTable;
        const auto identifier = std::get<kIdentifierColumn>(columns);
        if (identifier != L"-" &&
            (identifier.size() != 1 || identifier.front() < L'A' || identifier.front() > L'Y')) {
            return kInvalidTable;
        }
        output = {
            std::wstring(std::get<kRootsColumn>(columns)),
            std::wstring(std::get<kPositionsColumn>(columns)),
            std::wstring(std::get<kFullCodeColumn>(columns)),
            std::wstring(std::get<kShortCodeColumn>(columns)),
            std::wstring(std::get<kNoteColumn>(columns)),
            std::get<kRuleColumn>(columns) == kSelectedRootsRule,
            identifier == L"-" ? L'\0' : identifier.front(),
            std::get<kRuleColumn>(columns) == kFormedRootRule,
            std::wstring(std::get<kStrokeKeysColumn>(columns)),
        };
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

} // namespace qiqi
