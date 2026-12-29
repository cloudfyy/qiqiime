// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/configfixture.h"
#include "common/support/dictcodec.h"
#include "common/ui/uiutil.h"
#include "tools/wubiannotator/canvas.h"

#include <commctrl.h>

#include <chrono>
#include <nlohmann/json.hpp>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command, int show);

namespace {

using namespace qiqi;
using namespace qiqi::wubi_annotation;

constexpr std::string_view kOutline = R"({"strokes":["M1 1 H20 V3 H1 Z","M0 10 Q10 14 20 10 L20 12 Q10 16 0 12 Z","M0 20 C6 24 14 24 20 20 L20 22 L0 22 Z"],"medians":[[[1,2],[20,2]],[[0,11],[10,13],[20,11]],[[0,21],[20,21]]],"radStrokes":[0]})";

using Factory = Microsoft::WRL::ComPtr<ID2D1Factory>;

Factory MakeFactory() {
    Factory factory;
    QIQI_TEST_CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())));
    return factory;
}

void TestStrokeGeometry(ID2D1Factory& factory) {
    StrokeOutline path;
    QIQI_TEST_CHECK(ParseStrokePath("M2 3 h8 v7 l-8 0 z", path) == S_OK);
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
    QIQI_TEST_CHECK(CreateStrokeGeometry(factory, path, geometry) == S_OK);
    BOOL inside = FALSE;
    QIQI_TEST_CHECK(geometry->FillContainsPoint(D2D1::Point2F(5, 6), nullptr, &inside) == S_OK && inside);
    QIQI_TEST_CHECK(geometry->FillContainsPoint(D2D1::Point2F(22, 6), nullptr, &inside) == S_OK && !inside);
    QIQI_TEST_CHECK(FAILED(ParseStrokePath("M2 3 Q 5 Z", path)));
    const auto glyph = ParseGlyph(kOutline, L"三");
    QIQI_TEST_CHECK(glyph && glyph->raw_ranges.size() == 3);
}

void TestWritingClip() {
    auto glyph = ParseGlyph(
        R"({"strokes":["M100 500 H900 V600 H100 Z"],"medians":[[[100,550],[900,550]]]})", L"一");
    QIQI_TEST_CHECK(glyph);
    Canvas canvas;
    QIQI_TEST_CHECK(canvas.SetGlyph(std::make_shared<const Glyph>(std::move(*glyph))) == S_OK);
    const ScopedMemoryDC dc(::CreateCompatibleDC(nullptr));
    QIQI_TEST_CHECK(dc);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 256;
    info.bmiHeader.biHeight = -256;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    const ScopedGdiHandle<HBITMAP> bitmap(::CreateDIBSection(dc.Get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    QIQI_TEST_CHECK(bitmap && bits);
    const ScopedSelectObject selected(dc.Get(), bitmap.Get());
    QIQI_TEST_CHECK(selected);
    const RECT bounds{0, 0, 256, 256};
    const COLORREF ink = ::GetSysColor(COLOR_WINDOWTEXT);
    const std::array colors{ink == RGB(215, 54, 72) ? RGB(50, 80, 175) : RGB(215, 54, 72)};
    QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, colors, WritingStroke{0, 0.5f}) == S_OK);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 90) == ink);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 195, 90) == colors.front());
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 66) == ::GetSysColor(COLOR_WINDOW));

    QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, colors, std::nullopt) == S_OK);
    const COLORREF edge = ::GetPixel(dc.Get(), 55, 78);
    QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, colors, std::nullopt, 0) == S_OK);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 78) != edge);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 90) == colors.front());
}

void TestRecentStroke(HWND window, HWND query) {
    constexpr int kPlay = 107;
    constexpr int kNext = 108;
    constexpr int kWrite = 109;
    constexpr int kStop = 110;
    constexpr int kFirstStroke = 1000;
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"三"));
    QIQI_TEST_CHECK(test::PumpThreadMessagesUntil([window]() noexcept {
        return ::IsWindowEnabled(::GetDlgItem(window, kFirstStroke + 2)) != FALSE;
    }, 10000, window));

    const std::array numbers{::GetDlgItem(window, kFirstStroke),
        ::GetDlgItem(window, kFirstStroke + 1), ::GetDlgItem(window, kFirstStroke + 2)};
    std::array<unsigned, numbers.size()> writes{};
    constexpr UINT_PTR kCaptionSubclassId = 1;
    const auto count_text = [](HWND control, UINT message, WPARAM wp, LPARAM lp,
                               UINT_PTR, DWORD_PTR context) noexcept -> LRESULT {
        if (message == WM_SETTEXT) ++*reinterpret_cast<unsigned*>(context);
        return ::DefSubclassProc(control, message, wp, lp);
    };
    for (size_t i = 0; i < numbers.size(); ++i) {
        QIQI_TEST_CHECK(::SetWindowSubclass(gsl::at(numbers, i), count_text, kCaptionSubclassId,
            reinterpret_cast<DWORD_PTR>(&gsl::at(writes, i))));
    }
    const auto remove_subclasses = gsl::finally([&]() noexcept {
        for (HWND number : numbers) {
            QIQI_TEST_CHECK_CLEANUP(::RemoveWindowSubclass(number, count_text, kCaptionSubclassId));
        }
    });
    const auto click = [window](int id) noexcept {
        const HWND button = ::GetDlgItem(window, id);
        QIQI_TEST_CHECK(button && ::IsWindowEnabled(button));
        std::ignore = ::SendMessageW(window, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(button));
    };
    const auto check = [&](std::wstring_view first, std::wstring_view second, std::array<unsigned, 3> expected) {
        QIQI_TEST_CHECK(test::ControlText(numbers.front()) == first);
        QIQI_TEST_CHECK(test::ControlText(gsl::at(numbers, 1)) == second);
        QIQI_TEST_CHECK(writes == expected);
        writes.fill(0);
    };
    click(kFirstStroke);
    check(L"1*", L"2", {1, 0, 0});
    click(kFirstStroke + 1);
    check(L"1", L"2*", {1, 1, 0});
    for (const int play : {kPlay, kWrite}) {
        click(play);
        check(L"1", L"2", {0, 1, 0});
        if (play == kPlay) {
            click(kNext);
            check(L"1", L"2", {0, 0, 0});
        }
        click(kStop);
        check(L"1", L"2*", {0, 1, 0});
    }
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"x"));
    check(L"1", L"2", {0, 1, 0});
}

void TestWindow() {
    const test::ConfigTestEnvironment environment;
    QIQI_TEST_CHECK(HasConfigRegistrySubKeyOverride() &&
        std::wstring_view(GetActiveConfigRegistrySubKey()) != kDefaultConfigRegSubKey);
    const auto outline = environment.AppDataDirectory() / L"QiQiIME" / L"stroke-data" / kOutlineRevision / L"三.json";
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(outline, codec::AsByteSpan(kOutline)) == S_OK);
    QiQiConfig config;
    config.ui_language = UiLanguage::ZhCn;
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        QIQI_TEST_CHECK(::KillTimer(nullptr, id));
        const HWND window = test::FindThreadWindowByClass(L"QiQiIMEWubiAnnotator");
        QIQI_TEST_CHECK(window && ::GetMenu(window) == nullptr);
        QIQI_TEST_CHECK(test::ControlText(window) == L"五笔拆字与笔顺");
        const HWND query = ::GetDlgItem(window, 103);
        QIQI_TEST_CHECK(::SetWindowTextW(query, L"local filter"));
        QiQiConfig english;
        english.ui_language = UiLanguage::EnUs;
        QIQI_TEST_CHECK(SaveConfigToRegistry(english));
        const auto revision = QueryRegistryConfigSequence();
        std::ignore = ::SendMessageW(window, WM_SETTINGCHANGE, 0, 0);
        QIQI_TEST_CHECK(test::ControlText(window) == L"Wubi breakdown and stroke order");
        QIQI_TEST_CHECK(test::ControlText(::GetDlgItem(window, 101)) == L"Import draft...");
        QIQI_TEST_CHECK(::GetMenu(window) == nullptr && test::ControlText(query) == L"local filter");
        QIQI_TEST_CHECK(QueryRegistryConfigSequence() == revision);
        TestRecentStroke(window, query);
        // Destroy directly to avoid the unsaved draft prompt.
        QIQI_TEST_CHECK(::DestroyWindow(window));
    });
    QIQI_TEST_CHECK(timer != 0);
    const auto cleanup = gsl::finally([timer]() noexcept { std::ignore = ::KillTimer(nullptr, timer); });
    QIQI_TEST_CHECK(::wWinMain(::GetModuleHandleW(nullptr), nullptr, nullptr, SW_HIDE) == 0);
}

void TestDraft(const std::filesystem::path& table) {
    const auto folder = std::filesystem::temp_directory_path() /
        std::format(L"qiqi-wubi-annotator-{}-{}", ::GetCurrentProcessId(), ::GetTickCount64());
    QIQI_TEST_CHECK(std::filesystem::create_directory(folder));
    const auto you_file = folder / L"优.json";
    const auto san_file = folder / L"三.json";
    const auto draft_file = folder / L"roundtrip.json";
    const auto bad_file = folder / L"bad.json";
    const auto cleanup = gsl::finally([&]() noexcept {
        std::error_code error;
        for (const auto& file : {you_file, san_file, draft_file, bad_file, folder}) {
            std::ignore = std::filesystem::remove(file, error);
            QIQI_TEST_CHECK_CLEANUP(!error);
        }
    });
    for (const auto& path : {you_file, san_file}) {
        QIQI_TEST_CHECK(WriteFileAtomicallyResult(path, codec::AsByteSpan(kOutline)) == S_OK);
    }

    Document document;
    QIQI_TEST_CHECK(document.OpenTable(table) && document.SetGlyphFolder(folder));
    const auto matches = document.Filter(L"优，三 优 x 在");
    QIQI_TEST_CHECK(matches && *matches == (std::vector<std::wstring>{L"优", L"三", L"在"}));
    const auto you = document.Select(L"优");
    const auto san = document.Select(L"三");
    QIQI_TEST_CHECK(you && san && you->split.text.identifier_key == L'N');
    QIQI_TEST_CHECK(document.Toggle(*you, 0, 1));
    QIQI_TEST_CHECK(document.Toggle(*you, 1, 1));
    QIQI_TEST_CHECK(!document.Toggle(*you, 1, 1));
    QIQI_TEST_CHECK(document.Toggle(*you, 1, 1));
    QIQI_TEST_CHECK(document.Toggle(*you, 1, 3));
    QIQI_TEST_CHECK(document.Toggle(*san, 0, 1));
    QIQI_TEST_CHECK(document.Marks(*you) == (Groups{{}, {1, 3}, {}}));
    QIQI_TEST_CHECK(document.Export(draft_file));

    Document restored;
    QIQI_TEST_CHECK(restored.OpenTable(table));
    restored.SetOnlineCache(folder);
    const auto selected = restored.Import(draft_file);
    QIQI_TEST_CHECK(selected && *selected == L"在" && restored.Worklist() == document.Worklist());
    const auto restored_you = restored.Select(L"优");
    QIQI_TEST_CHECK(restored_you && restored.Marks(*restored_you) == document.Marks(*you));
    std::stop_source stopped;
    std::ignore = stopped.request_stop();
    const auto cancelled = restored.Select(L"在", stopped.get_token());
    QIQI_TEST_CHECK(!cancelled && cancelled.error().code == HRESULT_FROM_WIN32(ERROR_CANCELLED));
    std::string bytes;
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(draft_file, bytes) == S_OK);
    auto invalid = nlohmann::json::parse(bytes);
    invalid["entries"].at(0)["rootStrokes"] = nlohmann::json::array();
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(bad_file, codec::AsByteSpan(invalid.dump())) == S_OK);
    QIQI_TEST_CHECK(!restored.Import(bad_file) && restored.Marks(*restored_you) == document.Marks(*you));
    restored.Clear(*restored_you);
    QIQI_TEST_CHECK(!restored.HasMarks(L"优") && restored.HasMarks(L"三"));
    QIQI_TEST_CHECK(restored.Export(draft_file));
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(draft_file, bytes) == S_OK);
    const auto cleared = nlohmann::json::parse(bytes);
    QIQI_TEST_CHECK(cleared.at("entries").at(0).at("rootStrokes").get<Groups>() == Groups(3));
}

void CheckLocalData(ID2D1Factory& factory, const std::filesystem::path& table,
    const std::filesystem::path& folder, std::span<wchar_t* const> drafts) {
    size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != L".json") continue;
        const auto character = entry.path().stem().wstring();
        std::string bytes;
        QIQI_TEST_CHECK(ReadFileToUtf8StringResult(entry.path(), bytes) == S_OK);
        const auto glyph = ParseGlyph(bytes, character);
        if (!glyph) std::wcerr << L"Invalid local outline: " << character << L'\n';
        QIQI_TEST_CHECK(glyph);
        for (const auto& stroke : glyph->paths) {
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
            QIQI_TEST_CHECK(CreateStrokeGeometry(factory, stroke, geometry) == S_OK);
            float length = 0;
            QIQI_TEST_CHECK(geometry->ComputeLength(nullptr, &length) == S_OK && length > 0);
        }
        ++count;
    }
    QIQI_TEST_CHECK(count == 6763);
    std::cout << "Validated " << count << " local outlines.\n";
    Document document;
    QIQI_TEST_CHECK(document.OpenTable(table) && document.SetGlyphFolder(folder));
    for (const wchar_t* file : drafts) {
        const auto start = std::chrono::steady_clock::now();
        const auto imported = document.Import(file);
        if (!imported) std::wcerr << imported.error().en << L" " << imported.error().character << L'\n';
        QIQI_TEST_CHECK(imported);
        std::cout << "Imported draft: " <<
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms.\n";
    }
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    QIQI_TEST_CHECK(argc >= 2 && argv);
    const std::span<wchar_t*> args(argv, gsl::narrow_cast<size_t>(argc));
    const std::filesystem::path table(gsl::at(args, 1));
    const auto factory = MakeFactory();
    TestStrokeGeometry(*factory.Get());
    TestWritingClip();
    TestDraft(table);
    TestWindow();
    if (args.size() > 2) CheckLocalData(*factory.Get(), table, gsl::at(args, 2), args.subspan(3));
    std::cout << "[PASS] Native Wubi outline and draft tests.\n";
    return 0;
}
