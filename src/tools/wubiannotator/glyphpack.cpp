// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/appearance/wubigraph.h"
#include "common/support/utf16.h"
#include "tools/wubiannotator/model.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <iostream>
#include <new>

namespace {

using namespace qiqi;
using namespace qiqi::wubi_annotation;

int Report(std::wstring_view operation, HRESULT result) {
    std::wcerr << std::format(L"{} (0x{:08X})\n", operation, gsl::narrow_cast<ULONG>(result));
    return EXIT_FAILURE;
}

int BuildPack(std::span<wchar_t* const> args) {
    Document document;
    const auto opened = document.OpenTable(gsl::at(args, 1));
    if (!opened) return Report(opened.error().en, opened.error().code);
    const auto outlines = document.SetGlyphFolder(gsl::at(args, 2));
    if (!outlines) return Report(outlines.error().en, outlines.error().code);
    const auto imported = document.Import(gsl::at(args, 3));
    if (!imported) return Report(imported.error().en, imported.error().code);

    std::vector<GlyphPreview> previews;
    size_t incomplete = 0;
    for (const auto& character : document.Worklist()) {
        if (!document.HasMarks(character)) continue;
        const auto selected = document.Select(character);
        if (!selected) return Report(selected.error().en, selected.error().code);
        const auto& split = selected->split;
        const auto& groups = document.Marks(*selected);
        if (groups.size() > kMaxStrokes ||
            std::ranges::any_of(groups, [](const auto& group) { return group.empty(); })) {
            ++incomplete;
            continue;
        }
        GlyphPreview preview;
        preview.scalar = utf16::SingleUtf16Scalar(character);
        preview.owners.assign(selected->glyph->paths.size(), kUnassignedStroke);
        for (size_t i = 0; i < groups.size(); ++i) {
            for (const auto stroke : gsl::at(groups, i)) {
                gsl::at(preview.owners, stroke - 1) = gsl::narrow_cast<uint8_t>(i);
            }
        }
        if (!split.text.selected_roots_only && std::ranges::contains(preview.owners, kUnassignedStroke)) {
            ++incomplete;
            continue;
        }
        for (size_t i = 0; i < split.roots.size(); ++i) {
            const std::wstring_view root = gsl::at(split.roots, i);
            const size_t colon = root.rfind(L':');
            if (colon == std::wstring_view::npos || colon == 0 || root.size() - colon != 2) {
                return Report(L"Invalid root label in the decomposition table.", HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
            }
            preview.roots.push_back({std::wstring(root.substr(0, colon)), gsl::at(root, colon + 1),
                std::ranges::contains(split.take_order, i)});
        }
        preview.paths = selected->glyph->paths;
        preview.keys = BuildGlyphKeys(split.text, preview.roots, split.take_order, preview.paths.size());
        previews.push_back(std::move(preview));
    }
    if (previews.empty()) return Report(L"No complete glyph groups to export.", HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
    std::ranges::sort(previews, {}, &GlyphPreview::scalar);
    const auto saved = WriteGlyphPack(gsl::at(args, 4), document.TableFingerprint(), previews);
    if (FAILED(saved)) return Report(L"Could not write the offline glyph pack.", saved);
    std::wcout << std::format(L"Wrote {} glyphs; skipped {} partially marked characters.\n", previews.size(), incomplete);
    return EXIT_SUCCESS;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 5) {
        std::wcerr << L"Usage: qiqi_wubi_glyph_pack <wubisplit.tsv> <local-outlines> <draft.json> <output.dat>\n";
        return EXIT_FAILURE;
    }
    try {
        return BuildPack({argv, gsl::narrow_cast<size_t>(argc)});
    } catch (const std::bad_alloc&) {
        return Report(L"Could not allocate glyph pack data.", E_OUTOFMEMORY);
    } catch (const std::filesystem::filesystem_error& error) {
        return Report(L"Could not access a glyph pack input or output.", SystemErrorToHResult(error));
    }
}
