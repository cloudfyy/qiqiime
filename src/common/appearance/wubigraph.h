// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/appearance/wubistroke.h"
#include "common/platform/wubisplit.h"

namespace qiqi::wubi_annotation {

inline constexpr std::wstring_view kGlyphPackName = L"wubiglyphs.dat";
inline constexpr uint8_t kUnassignedStroke = 0xff;

enum class KeyTarget : uint8_t { Root, Stroke, Identifier };

struct GlyphKey {
    KeyTarget target{};
    uint8_t index = 0;
    wchar_t key = L'\0';
};

struct GlyphRoot {
    std::wstring name;
    wchar_t key = L'\0';
    bool taken = false;
};

struct GlyphPreview {
    uint32_t scalar = 0;
    std::vector<GlyphRoot> roots;
    std::vector<StrokeOutline> paths;
    std::vector<uint8_t> owners;
    std::vector<GlyphKey> keys;
};

class GlyphPack final {
public:
    HRESULT Open(const std::filesystem::path& path, uint64_t table_fingerprint) noexcept;
    // S_FALSE means the pack has no preview for this character.
    HRESULT Lookup(uint32_t scalar, GlyphPreview& preview) const noexcept;

private:
    struct Row {
        uint32_t scalar;
        size_t offset;
        size_t length;
    };

    ReadOnlyFileMapping mapping_;
    std::vector<Row> rows_;
};

HRESULT WriteGlyphPack(const std::filesystem::path& path, uint64_t table_fingerprint,
    std::span<const GlyphPreview> glyphs, std::string_view notice = {}) noexcept;

// An empty result means the canonical code cannot be mapped to verified steps.
std::vector<GlyphKey> BuildGlyphKeys(const WubiDecomposition& split, std::span<const GlyphRoot> roots,
    std::span<const size_t> take_order, size_t stroke_count);
size_t MatchedGlyphKeys(std::span<const GlyphKey> keys, std::wstring_view input, bool pinyin_lookup) noexcept;

} // namespace qiqi::wubi_annotation
