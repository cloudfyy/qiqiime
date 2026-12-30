// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/appearance/wubigraph.h"
#include "common/support/utf16.h"
#include "tools/wubiannotator/download.h"
#include "tools/wubiannotator/model.h"

#include <algorithm>
#include <chrono>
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
    const auto table_arg = gsl::at(args, 1);
    const auto opened = std::wstring_view(table_arg) == L"--bundled-table"
        ? document.OpenTable() : document.OpenTable(table_arg);
    if (!opened) return Report(opened.error().en, opened.error().code);
    const auto outlines = document.SetGlyphFolder(gsl::at(args, 2));
    if (!outlines) return Report(outlines.error().en, outlines.error().code);
    const auto imported = document.Import(gsl::at(args, 3));
    if (!imported) return Report(imported.error().en, imported.error().code);

    std::vector<GlyphPreview> previews;
    size_t incomplete = 0;
    for (const auto& character : document.Worklist()) {
        const auto status = document.Coverage(character).status;
        if (status == AnnotationStatus::Unmarked) continue;
        if (status == AnnotationStatus::Partial) {
            ++incomplete;
            continue;
        }
        const auto selected = document.Select(character);
        if (!selected) return Report(selected.error().en, selected.error().code);
        const auto& split = selected->split;
        const auto& groups = document.Marks(*selected);
        GlyphPreview preview;
        preview.scalar = utf16::SingleUtf16Scalar(character);
        preview.owners.assign(selected->glyph->paths.size(), kUnassignedStroke);
        for (size_t i = 0; i < groups.size(); ++i) {
            for (const auto stroke : gsl::at(groups, i)) {
                gsl::at(preview.owners, stroke - 1) = gsl::narrow_cast<uint8_t>(i);
            }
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
    const auto notice = std::format(
        "\nArphic Public License. Copyright (C) 1999 Arphic Technology Co., Ltd.\n"
        "Modified by QiQiIME on {:%F} UTC: selected annotated Hanzi Writer Data glyphs, "
        "converted outlines to QWGP paths, and added Wubi root and key annotations.\n"
        "This complete glyph pack is freely available under the Arphic Public License. "
        "See licenses/ARPHICPL.TXT and THIRD_PARTY_NOTICES.md.\n",
        std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()));
    const auto saved = WriteGlyphPack(gsl::at(args, 4), document.TableFingerprint(), previews, notice);
    if (FAILED(saved)) return Report(L"Could not write the offline glyph pack.", saved);
    std::wcout << std::format(L"Wrote {} glyphs; skipped {} partially marked characters.\n", previews.size(), incomplete);
    return EXIT_SUCCESS;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    const std::span<wchar_t* const> args(argv, gsl::narrow_cast<size_t>(argc));
    if (args.size() == 2 && std::wstring_view(gsl::at(args, 1)) == L"--outline-revision") {
        std::wcout << kOutlineRevision << L'\n';
        return EXIT_SUCCESS;
    }
    if (argc != 5) {
        std::wcerr << L"Usage: qiqi_wubi_glyph_pack <wubisplit.tsv|--bundled-table> "
            L"<local-outlines> <draft.json> <output.dat>\n";
        return EXIT_FAILURE;
    }
    try {
        return BuildPack(args);
    } catch (const std::bad_alloc&) {
        return Report(L"Could not allocate glyph pack data.", E_OUTOFMEMORY);
    } catch (const std::filesystem::filesystem_error& error) {
        return Report(L"Could not access a glyph pack input or output.", SystemErrorToHResult(error));
    }
}
