// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/appearance/wubigraph.h"
#include "common/support/dictcodec.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <new>
#include <optional>
#include <utility>

namespace qiqi::wubi_annotation {
namespace {

constexpr uint32_t kMagic = 0x50475751u; // QWGP
constexpr uint32_t kLegacyVersion = 1;
constexpr uint32_t kVersionWithNotice = 2;
constexpr size_t kHeaderBytes = 20;
constexpr size_t kRowBytes = 12;
constexpr size_t kMaxNoticeBytes = 1024;
constexpr size_t kMaxGlyphs = 6763;
constexpr size_t kMaxPackBytes = 128u * 1024u * 1024u;
constexpr size_t kMaxRecordBytes = 256u * 1024u;
constexpr size_t kMaxSegments = 4096;
constexpr size_t kMaxRootName = 128;
constexpr size_t kMaxKeys = 4;
constexpr HRESULT kInvalid = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

constexpr bool ValidScalar(uint32_t scalar) noexcept {
    return scalar > 0 && scalar <= 0x10ffffu && (scalar < 0xd800u || scalar > 0xdfffu);
}

constexpr bool ValidKey(wchar_t key) noexcept { return key >= L'A' && key <= L'Y'; }

bool ValidRoot(const GlyphRoot& root) noexcept {
    return !root.name.empty() && root.name.size() <= kMaxRootName &&
        root.name.find_first_of(std::wstring_view(L"\0\r\n", 3)) == std::wstring::npos && ValidKey(root.key);
}

bool ValidOwner(const GlyphPreview& glyph, uint8_t owner) noexcept {
    return owner == kUnassignedStroke || owner < glyph.roots.size();
}

bool ValidStep(const GlyphPreview& glyph, GlyphKey step) noexcept {
    if (!ValidKey(step.key)) return false;
    switch (step.target) {
    case KeyTarget::Root:
        return step.index < glyph.roots.size() && gsl::at(glyph.roots, step.index).taken &&
            gsl::at(glyph.roots, step.index).key == step.key;
    case KeyTarget::Stroke:
        return step.index < glyph.paths.size();
    case KeyTarget::Identifier:
        return step.index == 0;
    }
    return false;
}

std::optional<size_t> PointCount(PathCommand command) noexcept {
    switch (command) {
    case PathCommand::Move:
    case PathCommand::Line: return 1;
    case PathCommand::Quadratic: return 2;
    case PathCommand::Cubic: return 3;
    case PathCommand::Close: return 0;
    }
    return std::nullopt;
}

bool ValidPoint(D2D1_POINT_2F point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y) &&
        std::abs(point.x) <= 16384.0f && std::abs(point.y) <= 16384.0f;
}

HRESULT WriteRecord(std::vector<uint8_t>& bytes, const GlyphPreview& glyph) {
    if (glyph.roots.empty() || glyph.roots.size() > kMaxStrokes ||
        glyph.paths.empty() || glyph.paths.size() > kMaxStrokes ||
        glyph.owners.size() != glyph.paths.size() || glyph.keys.size() > kMaxKeys) return kInvalid;
    const auto byte = [&](size_t value) { bytes.push_back(gsl::narrow_cast<uint8_t>(value)); };
    byte(glyph.roots.size());
    byte(glyph.paths.size());
    byte(glyph.keys.size());
    for (const auto& root : glyph.roots) {
        if (!ValidRoot(root)) return kInvalid;
        byte(root.key);
        byte(root.taken ? 1u : 0u);
        codec::AppendWString(bytes, root.name);
    }
    for (size_t i = 0; i < glyph.paths.size(); ++i) {
        const auto owner = gsl::at(glyph.owners, i);
        const auto& path = gsl::at(glyph.paths, i);
        if (!ValidOwner(glyph, owner) || path.empty() || path.size() > kMaxSegments) return kInvalid;
        byte(owner);
        codec::AppendLe32(bytes, gsl::narrow_cast<uint32_t>(path.size()));
        for (const auto& segment : path) {
            const auto count = PointCount(segment.command);
            if (!count) return kInvalid;
            byte(gsl::narrow_cast<unsigned>(std::to_underlying(segment.command)));
            for (const auto point : std::span(segment.points).first(*count)) {
                if (!ValidPoint(point)) return kInvalid;
                codec::AppendLe32(bytes, std::bit_cast<uint32_t>(point.x));
                codec::AppendLe32(bytes, std::bit_cast<uint32_t>(point.y));
            }
        }
    }
    for (const auto step : glyph.keys) {
        if (!ValidStep(glyph, step)) return kInvalid;
        byte(std::to_underlying(step.target));
        byte(step.index);
        byte(step.key);
    }
    return S_OK;
}

HRESULT ReadRecord(std::span<const uint8_t> bytes, GlyphPreview& glyph) {
    codec::BinarySpanReader reader(bytes);
    const auto byte = [&reader]() noexcept { return gsl::narrow_cast<uint8_t>(reader.ReadLeNumber(1)); };
    const auto roots = byte();
    const auto strokes = byte();
    const auto keys = byte();
    if (!reader.Valid() || roots == 0 || roots > kMaxStrokes || strokes == 0 ||
        strokes > kMaxStrokes || keys > kMaxKeys) return kInvalid;
    for (size_t i = 0; i < roots; ++i) {
        const wchar_t key = byte();
        const auto taken = byte();
        auto name = reader.ReadWString(kMaxRootName);
        GlyphRoot root{std::move(name), key, taken != 0};
        if (!reader.Valid() || taken > 1 || !ValidRoot(root)) return kInvalid;
        glyph.roots.push_back(std::move(root));
    }
    for (size_t i = 0; i < strokes; ++i) {
        const auto owner = byte();
        const auto length = reader.ReadLe32();
        if (!reader.Valid() || !ValidOwner(glyph, owner) || length == 0 || length > kMaxSegments) return kInvalid;
        auto& path = glyph.paths.emplace_back();
        for (size_t j = 0; j < length; ++j) {
            PathSegment segment{PathCommand{byte()}};
            const auto count = PointCount(segment.command);
            if (!reader.Valid() || !count) return kInvalid;
            for (auto& point : std::span(segment.points).first(*count)) {
                point = {std::bit_cast<float>(reader.ReadLe32()), std::bit_cast<float>(reader.ReadLe32())};
                if (!reader.Valid() || !ValidPoint(point)) return kInvalid;
            }
            path.push_back(segment);
        }
        glyph.owners.push_back(owner);
    }
    for (size_t i = 0; i < keys; ++i) {
        const GlyphKey step{KeyTarget{byte()}, byte(), byte()};
        if (!reader.Valid() || !ValidStep(glyph, step)) return kInvalid;
        glyph.keys.push_back(step);
    }
    return reader.Empty() ? S_OK : kInvalid;
}

} // namespace

HRESULT GlyphPack::Open(const std::filesystem::path& path, uint64_t table_fingerprint) noexcept {
    ReadOnlyFileMapping mapped;
    const HRESULT opened = mapped.Open(path, kHeaderBytes + kRowBytes, kMaxPackBytes);
    if (FAILED(opened)) return opened;
    const auto bytes = mapped.Bytes();
    codec::BinarySpanReader reader(bytes);
    if (reader.ReadLe32() != kMagic) return kInvalid;
    const uint32_t version = reader.ReadLe32();
    if (version != kLegacyVersion && version != kVersionWithNotice) {
        return HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION);
    }
    if (reader.ReadLe64() != table_fingerprint) return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
    const size_t count = reader.ReadLe32();
    size_t directory_start = kHeaderBytes;
    if (version == kVersionWithNotice) {
        const size_t notice_bytes = reader.ReadLe32();
        directory_start += sizeof(uint32_t);
        if (notice_bytes == 0 || notice_bytes > kMaxNoticeBytes || notice_bytes > bytes.size() - directory_start) {
            return kInvalid;
        }
        directory_start += notice_bytes;
    }
    if (count == 0 || count > kMaxGlyphs || count > (bytes.size() - directory_start) / kRowBytes) return kInvalid;
    try {
        std::vector<Row> rows;
        rows.reserve(count);
        codec::BinarySpanReader directory(bytes.subspan(directory_start, count * kRowBytes));
        size_t end = directory_start + count * kRowBytes;
        uint32_t previous = 0;
        for (size_t i = 0; i < count; ++i) {
            const auto scalar = directory.ReadLe32();
            const size_t offset = directory.ReadLe32();
            const size_t length = directory.ReadLe32();
            if (!ValidScalar(scalar) || scalar <= previous || offset != end ||
                length == 0 || length > kMaxRecordBytes || length > bytes.size() - offset) return kInvalid;
            rows.push_back({scalar, offset, length});
            previous = scalar;
            end = offset + length;
        }
        if (end != bytes.size()) return kInvalid;
        mapping_ = std::move(mapped);
        rows_ = std::move(rows);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT GlyphPack::Lookup(uint32_t scalar, GlyphPreview& preview) const noexcept {
    const auto row = std::ranges::lower_bound(rows_, scalar, {}, &Row::scalar);
    if (row == rows_.end() || row->scalar != scalar) return S_FALSE;
    try {
        GlyphPreview result;
        result.scalar = scalar;
        const HRESULT read = ReadRecord(mapping_.Bytes().subspan(row->offset, row->length), result);
        if (FAILED(read)) return read;
        preview = std::move(result);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT WriteGlyphPack(const std::filesystem::path& path, uint64_t table_fingerprint,
    std::span<const GlyphPreview> glyphs, std::string_view notice) noexcept {
    if (glyphs.empty() || glyphs.size() > kMaxGlyphs || notice.size() > kMaxNoticeBytes) return kInvalid;
    try {
        std::vector<uint8_t> bytes;
        std::vector<uint8_t> records;
        codec::AppendLe32(bytes, kMagic);
        codec::AppendLe32(bytes, notice.empty() ? kLegacyVersion : kVersionWithNotice);
        codec::AppendLe64(bytes, table_fingerprint);
        codec::AppendLe32(bytes, gsl::narrow_cast<uint32_t>(glyphs.size()));
        if (!notice.empty()) {
            codec::AppendLe32(bytes, gsl::narrow_cast<uint32_t>(notice.size()));
            bytes.append_range(codec::AsByteSpan(notice));
        }
        const size_t start = bytes.size() + glyphs.size() * kRowBytes;
        uint32_t previous = 0;
        for (const auto& glyph : glyphs) {
            if (!ValidScalar(glyph.scalar) || glyph.scalar <= previous) return kInvalid;
            const size_t offset = records.size();
            const HRESULT written = WriteRecord(records, glyph);
            if (FAILED(written)) return written;
            const size_t length = records.size() - offset;
            if (length > kMaxRecordBytes || records.size() > kMaxPackBytes - start) return kInvalid;
            codec::AppendLe32(bytes, glyph.scalar);
            codec::AppendLe32(bytes, gsl::narrow_cast<uint32_t>(start + offset));
            codec::AppendLe32(bytes, gsl::narrow_cast<uint32_t>(length));
            previous = glyph.scalar;
        }
        bytes.append_range(records);
        return WriteFileAtomicallyResult(path, bytes);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

std::vector<GlyphKey> BuildGlyphKeys(const WubiDecomposition& split, std::span<const GlyphRoot> roots,
    std::span<const size_t> take_order, size_t stroke_count) {
    std::vector<GlyphKey> keys;
    if (split.formed_root && roots.size() == 1) {
        if (split.stroke_keys.size() != std::min<size_t>(3, stroke_count)) return {};
        keys.push_back({KeyTarget::Root, 0, roots.front().key});
        for (size_t i = 0; i < split.stroke_keys.size(); ++i) {
            const auto stroke = i == 2 ? stroke_count - 1 : i;
            keys.push_back({KeyTarget::Stroke, gsl::narrow_cast<uint8_t>(stroke), gsl::at(split.stroke_keys, i)});
        }
    } else {
        for (const auto root : take_order) {
            keys.push_back({KeyTarget::Root, gsl::narrow_cast<uint8_t>(root), gsl::at(roots, root).key});
        }
        if (split.identifier_key) keys.push_back({KeyTarget::Identifier, 0, split.identifier_key});
    }
    if (keys.size() > kMaxKeys || !std::ranges::equal(keys, split.full_code, {}, &GlyphKey::key)) return {};
    return keys;
}

size_t MatchedGlyphKeys(std::span<const GlyphKey> keys, std::wstring_view input, bool pinyin_lookup) noexcept {
    if (pinyin_lookup || input.size() > keys.size()) return 0;
    for (size_t i = 0; i < input.size(); ++i) {
        const wchar_t ch = gsl::at(input, i);
        const auto key = ch >= L'a' && ch <= L'z' ? ch - L'a' + L'A' : ch;
        if (key != gsl::at(keys, i).key) return 0;
    }
    return input.size();
}

} // namespace qiqi::wubi_annotation
