// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/platform/runtimedata.h"
#include "common/support/dictcodec.h"
#include "ime/engine/conversion.h"
#include "ime/engine/emoji.h"
#include "ime/engine/engine.h"
#include "ime/engine/pinyin.h"
#include "common/platform/wubisplit.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace qiqi::test {

void TestRuntimeDataPack() {
    std::filesystem::path path;
    QIQI_TEST_CHECK(ResolveSharedRuntimeDataPath(kRuntimeDataPackName, path) == S_OK);
    RuntimeDataPack pack;
    QIQI_TEST_CHECK(pack.Open(path) == S_OK);
    for (const auto& [section, filename] : {
            std::pair{RuntimeDataSection::FullCode, L"full.idx"},
            std::pair{RuntimeDataSection::Pinyin, L"pinyin.idx"},
            std::pair{RuntimeDataSection::Conversion, L"conv.idx"},
            std::pair{RuntimeDataSection::Charset, L"charset.idx"},
            std::pair{RuntimeDataSection::Emoji, L"emoji.tsv"},
            std::pair{RuntimeDataSection::Symbols, L"symbols.tsv"},
            std::pair{RuntimeDataSection::WubiSplit, L"wubisplit.tsv"}}) {
        std::string loose;
        QIQI_TEST_CHECK(ReadFileToUtf8StringResult(path.parent_path() / filename, loose) == S_OK);
        QIQI_TEST_CHECK(std::ranges::equal(pack.Section(section), codec::AsByteSpan(loose)));
    }

    std::string damaged;
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(path, damaged) == S_OK);
    const auto fixture = std::filesystem::temp_directory_path() /
        (L"qiqi-runtime-data-" + std::to_wstring(::GetCurrentProcessId()) + L"-" +
            std::to_wstring(::GetTickCount64()) + L".dat");
    const auto cleanup = gsl::finally([&fixture]() noexcept {
        std::error_code error;
        std::ignore = std::filesystem::remove(fixture, error);
        QIQI_TEST_CHECK_CLEANUP(!error);
    });
    const auto wubi = pack.Section(RuntimeDataSection::WubiSplit);
    const auto reject = [&](HRESULT expected) {
        QIQI_TEST_CHECK(WriteFileAtomicallyResult(fixture, codec::AsByteSpan(damaged)) == S_OK);
        QIQI_TEST_CHECK(pack.Open(fixture) == expected);
        QIQI_TEST_CHECK(pack.Section(RuntimeDataSection::WubiSplit).data() == wubi.data());
    };
    const auto original_version = std::exchange(gsl::at(damaged, 4), '\x02');
    reject(HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION));
    gsl::at(damaged, 4) = original_version;
    damaged.pop_back();
    reject(HRESULT_FROM_WIN32(ERROR_INVALID_DATA));

    WubiDecompositionIndex splits;
    WubiDecomposition split;
    QIQI_TEST_CHECK(splits.OpenBundled() == S_OK && splits.Lookup(L"鼎", split) == S_OK);
    QIQI_TEST_CHECK(split.full_code == L"HNDN" && split.selected_roots_only);
}

void TestEmojiCatalog() {
    EmojiCatalog catalog;
    QIQI_TEST_CHECK(catalog.OpenBundled() == S_OK);

    const auto includes = [&catalog](std::wstring_view query, std::wstring_view emoji) {
        return std::ranges::any_of(catalog.Search(query), [&](size_t index) {
            return catalog.At(index).sequence == emoji;
        });
    };
    const auto includes_in_group =
        [&catalog](
            std::wstring_view query,
            EmojiGroup group,
            std::wstring_view symbol) {
            return std::ranges::any_of(
                catalog.Search(query, group),
                [&](size_t index) {
                    return catalog.At(index).sequence ==
                        symbol;
                });
        };
    QIQI_TEST_CHECK(includes(L" sMiLe ", L"\U0001F600") &&
        includes(L"\u7B11\u8138", L"\U0001F600") &&
        includes(L"xiao", L"\U0001F600") &&
        includes(L"xiaolian", L"\U0001F600"));

    const auto developers = catalog.Search(L"woman technologist");
    QIQI_TEST_CHECK(!developers.empty());
    const auto& developer = catalog.At(developers.front());
    QIQI_TEST_CHECK(developer.sequence == L"\U0001F469\u200D\U0001F4BB" &&
        developer.chinese_name == L"\u5973\u7A0B\u5E8F\u5458");
    QIQI_TEST_CHECK(includes(L"nvchengxuyuan", developer.sequence) &&
        includes(L"thumbs up: medium skin tone", L"\U0001F44D\U0001F3FD") &&
        includes(L"smiling face", L"\u263A\uFE0F"));

    const auto initial_results = catalog.Search(L"");
    size_t grouped_count = 0;
    for (int group = 0; group < std::to_underlying(EmojiGroup::Count); ++group) {
        grouped_count += catalog.Search(L"", static_cast<EmojiGroup>(group)).size();
    }
    QIQI_TEST_CHECK(initial_results.size() == grouped_count &&
        initial_results.size() > EmojiSession::kPageSize &&
        catalog.Search(L"   ") == initial_results &&
        catalog.At(initial_results.front()).sequence == L"\U0001F60A");
    auto ordered = initial_results;
    std::ranges::sort(ordered);
    QIQI_TEST_CHECK(std::ranges::adjacent_find(ordered) == ordered.end());
    const auto flags = catalog.Search(L"china", EmojiGroup::Flags);
    QIQI_TEST_CHECK(!flags.empty() && catalog.At(flags.front()).sequence == L"\U0001F1E8\U0001F1F3");
    QIQI_TEST_CHECK(catalog.Search(L"china", EmojiGroup::Smileys).empty() &&
        catalog.Search(L"qznotanemoji").empty());
    const auto symbols =
        catalog.Search(L"", EmojiGroup::InputSymbols);
    QIQI_TEST_CHECK(
        symbols.size() == 191 &&
        catalog.At(symbols.front()).sequence ==
            L"\u2014");
    QIQI_TEST_CHECK(
        includes_in_group(
            L"euro", EmojiGroup::InputSymbols, L"\u20AC"));
    QIQI_TEST_CHECK(
        includes_in_group(
            L"huobi", EmojiGroup::InputSymbols, L"$"));
    QIQI_TEST_CHECK(
        includes_in_group(
            L"pingfanggen",
            EmojiGroup::InputSymbols,
            L"\u221A"));
    QIQI_TEST_CHECK(
        catalog.Search(
            L"euro", EmojiGroup::People).empty());

    PinyinIndex pinyin;
    QIQI_TEST_CHECK(pinyin.OpenBundled(true) == S_OK);
    constexpr std::string_view header =
        "# QiQi Emoji Catalog 1\n# Unicode Emoji 18.0; CLDR 49.1\n# Unicode data copyright test\n"
        "# emoji\tgroup\ten_name\ten_keywords\tzh_name\tzh_keywords\n";
    constexpr std::string_view row =
        "\xE2\x98\xBA\tSmileys & Emotion\tsmiling face\tsmile\t\xE7\xAC\x91\t\xE7\xAC\x91\n";
    const auto prefix = std::string(header).append(row);
    constexpr HRESULT invalid = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    QIQI_TEST_CHECK(catalog.Load(prefix, pinyin) == invalid);
    QIQI_TEST_CHECK(catalog.Load(prefix + "# records: 2\n", pinyin) == invalid);
    QIQI_TEST_CHECK(catalog.Load(std::string(prefix).append(row).append("# records: 2\n"), pinyin) == invalid);
    QIQI_TEST_CHECK(catalog.Search(L"") == initial_results);
    constexpr std::string_view symbol_header =
        "# QiQi Symbol Catalog 1\n"
        "# symbol\ten_name\ten_keywords"
        "\tzh_name\tzh_keywords\n";
    const std::string symbol_prefix =
        std::string(symbol_header) +
        "\xC2\xA4\ttest currency\tcurrency\t"
        "test currency\ttest currency\n";
    QIQI_TEST_CHECK(
        catalog.LoadSymbols(
            symbol_prefix, pinyin) ==
        invalid);
    const auto symbol_count =
        catalog.Search(
            L"", EmojiGroup::InputSymbols).size();
    QIQI_TEST_CHECK(
        catalog.LoadSymbols(
            symbol_prefix + "# records: 2\n",
            pinyin) == invalid &&
        catalog.Search(
            L"", EmojiGroup::InputSymbols).size() ==
            symbol_count);
    QIQI_TEST_CHECK(
        catalog.LoadSymbols(
            symbol_prefix + "# records: 1\n",
            pinyin) == S_OK);
    const auto custom_symbols =
        catalog.Search(
            L"test currency",
            EmojiGroup::InputSymbols);
    QIQI_TEST_CHECK(
        custom_symbols.size() == 1 &&
        catalog.At(custom_symbols.front()).sequence ==
            L"\u00A4" &&
        catalog.Search(
            L"qznotasymbol",
            EmojiGroup::InputSymbols).empty());

    EmojiSession picker(catalog);
    QIQI_TEST_CHECK(picker.ProcessKey(VK_DOWN, false).effect == EmojiKeyEffect::Update &&
        picker.SelectedInPage() == EmojiSession::kColumns);
    QIQI_TEST_CHECK(picker.Select(0));
    QIQI_TEST_CHECK(picker.ProcessKey(VK_DOWN, false, true).effect == EmojiKeyEffect::Update &&
        picker.SelectedInPage() == 1);
    QIQI_TEST_CHECK(picker.ProcessKey(VK_LEFT, false, true).effect == EmojiKeyEffect::Unchanged &&
        picker.SelectedInPage() == 1);
    QIQI_TEST_CHECK(picker.ProcessKey(VK_UP, false, true).effect == EmojiKeyEffect::Update &&
        picker.SelectedInPage() == 0);
    QIQI_TEST_CHECK(picker.ProcessKey('1', true).effect == EmojiKeyEffect::PassThrough);
    for (const auto key : std::array<uint32_t, 5>{'S', 'M', 'I', 'L', 'E'}) {
        QIQI_TEST_CHECK(picker.ProcessKey(key, false).effect == EmojiKeyEffect::Update);
    }
    QIQI_TEST_CHECK(picker.Query() == L"smile" && picker.CurrentPage() == 0 &&
        picker.SelectedInPage() == 0);
    QIQI_TEST_CHECK(picker.ProcessKey('1', false).sequence == L"\U0001F600");
    QIQI_TEST_CHECK(picker.ProcessKey(VK_NEXT, false).effect == EmojiKeyEffect::Update &&
        picker.CurrentPage() == 1);
    QIQI_TEST_CHECK(picker.ProcessKey(VK_OEM_MINUS, false).effect == EmojiKeyEffect::Update &&
        picker.CurrentPage() == 0 && picker.Query() == L"smile");
    picker.SetGroup(EmojiGroup::Flags);
    QIQI_TEST_CHECK(picker.Results().empty() && picker.Query() == L"smile" &&
        picker.ProcessKey(VK_RETURN, false).effect == EmojiKeyEffect::Unchanged);
    QIQI_TEST_CHECK(picker.ProcessKey(VK_BACK, false).effect == EmojiKeyEffect::Update &&
        picker.Query() == L"smil");
    QIQI_TEST_CHECK(
        picker.ProcessKey(VK_TAB, false).effect ==
            EmojiKeyEffect::Update &&
        picker.Group() ==
            EmojiGroup::InputSymbols &&
        picker.Query() == L"smil" &&
        picker.Results().empty());
    QIQI_TEST_CHECK(
        picker.ProcessKey(VK_TAB, false).effect ==
            EmojiKeyEffect::Update &&
        !picker.Group() &&
        picker.Query() == L"smil" &&
        !picker.Results().empty());
    QIQI_TEST_CHECK(picker.ProcessKey(VK_ESCAPE, false).effect == EmojiKeyEffect::Dismiss);
    while (!picker.Query().empty()) {
        QIQI_TEST_CHECK(
            picker.ProcessKey(
                VK_BACK, false).effect ==
            EmojiKeyEffect::Update);
    }
    picker.SetGroup(EmojiGroup::InputSymbols);
    QIQI_TEST_CHECK(
        !picker.Results().empty() &&
        picker.AtCell(0)->group ==
            EmojiGroup::InputSymbols &&
        picker.ProcessKey(VK_RETURN, false).sequence ==
            picker.AtCell(0)->sequence);
}

void TestCodeCompletionInput() {
    WubiEngine engine;
    engine.AddEntry(L"xxy", L"简码");
    engine.AddEntry(L"xxya", L"全码");
    const auto type = [&](std::wstring_view code) {
        engine.Reset();
        for (const wchar_t ch : code) {
            const auto key = gsl::narrow_cast<uint32_t>(ch - L'a' + L'A');
            QIQI_TEST_CHECK(engine.ShouldEatKey(key, false, false, false));
            QIQI_TEST_CHECK(engine.ProcessKey(key).action != KeyActionType::PassThrough);
        }
    };
    for (const bool enabled : {true, false}) {
        for (const bool hints : {true, false}) {
            QiQiConfig config;
            config.enable_code_completion = enabled;
            config.show_code_hint = hints;
            engine.ApplyConfig(config);
            type(L"xxy");
            QIQI_TEST_CHECK(engine.State() == EngineState::Composing3);
            QIQI_TEST_CHECK(engine.AllCandidates().size() == (enabled ? 2u : 1u));
            if (!enabled || !hints) {
                QIQI_TEST_CHECK(engine.AllDisplayCandidates() == engine.AllCandidates());
            }
            QIQI_TEST_CHECK(engine.ShouldEatKey(VK_SPACE, false, false, false));
            QIQI_TEST_CHECK(engine.ProcessKey(VK_SPACE).committed_text == L"简码");
            type(L"xxy");
            QIQI_TEST_CHECK(engine.ProcessKey('1').committed_text == L"简码");
            type(L"xxy");
            QIQI_TEST_CHECK(engine.CommitCandidate(0).committed_text == L"简码");
            type(L"xxy");
            QIQI_TEST_CHECK(engine.ProcessKey('A').committed_text == L"全码");
            QIQI_TEST_CHECK(engine.State() == EngineState::Idle);

            type(L"xxy");
            QIQI_TEST_CHECK(engine.ProcessKey(VK_BACK).composition_text == L"xx");
            QIQI_TEST_CHECK(engine.AllCandidates().empty() == !enabled);
            QIQI_TEST_CHECK(engine.ProcessKey(VK_ESCAPE).action == KeyActionType::Cancel);

            type(L"zhello");
            QIQI_TEST_CHECK(engine.IsTempEnglishMode());
            QIQI_TEST_CHECK(engine.ProcessKey(VK_SPACE).committed_text == L"hello");
        }
    }
    engine.SetEnableCodeCompletion(false);
    for (const bool clear : {false, true}) {
        engine.SetClearOnEmpty4Code(clear);
        type(L"xx");
        QIQI_TEST_CHECK(engine.AllCandidates().empty());
        QIQI_TEST_CHECK(engine.ShouldEatKey('1', false, false, false));
        QIQI_TEST_CHECK(engine.ProcessKey('1').action == KeyActionType::UpdateState);
        QIQI_TEST_CHECK(engine.CommitCandidate(0).action == KeyActionType::UpdateState);
        QIQI_TEST_CHECK(engine.ShouldEatKey(VK_SPACE, false, false, false));
        const auto space = engine.ProcessKey(VK_SPACE);
        QIQI_TEST_CHECK(space.action == (clear ? KeyActionType::Cancel : KeyActionType::Commit));
        QIQI_TEST_CHECK(space.committed_text == (clear ? L"" : L"xx"));
        QIQI_TEST_CHECK(engine.State() == EngineState::Idle);
        type(L"xx");
        QIQI_TEST_CHECK(engine.ShouldEatKey(VK_RETURN, false, false, false));
        QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"xx");
    }
}

void TestSingleCharacterInput() {
    WubiEngine engine;
    engine.AddEntry(L"xxy", L"甲");
    engine.AddEntry(L"xxy", L"词组");
    engine.AddEntry(L"xxya", L"\U00020000");
    engine.PinEntry(L"xxya", L"置顶词");
    const auto type = [&](std::string_view keys) {
        engine.Reset();
        for (const unsigned char key : keys) {
            QIQI_TEST_CHECK(engine.ProcessKey(key).action == KeyActionType::UpdateState);
        }
    };
    type("XXYA");
    QIQI_TEST_CHECK(engine.AllCandidates().size() == 2 && engine.AllCandidates().front() == L"置顶词");
    const auto filtered = engine.SetSingleCharacterMode(true);
    QIQI_TEST_CHECK(filtered.action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(filtered.composition_text == L"xxya" && engine.State() == EngineState::Composing4);
    QIQI_TEST_CHECK(filtered.all_candidates == std::vector<std::wstring>{L"\U00020000"});
    QIQI_TEST_CHECK(engine.CommitCandidate(1).action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.CommitCandidate(0).committed_text == L"\U00020000");

    type("XXY");
    QIQI_TEST_CHECK(engine.ProcessKey('A').committed_text == L"\U00020000");
    const auto restored = engine.SetSingleCharacterMode(false);
    QIQI_TEST_CHECK(restored.action == KeyActionType::PassThrough);
    type("XXYA");
    QIQI_TEST_CHECK(engine.AllCandidates().size() == 2 && engine.AllCandidates().front() == L"置顶词");

    QiQiConfig config;
    config.single_character_mode = true;
    config.page_size = 1;
    config.space_enter_mode = WubiSpaceEnterMode::EnterSelectSpaceClear;
    engine.Reset();
    engine.ApplyConfig(config);
    type("XXY");
    QIQI_TEST_CHECK(engine.TotalPages() == 2);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_NEXT).current_page == 1);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"\U00020000");
    type("ZX");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"x");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_PERIOD).committed_text == L"。");
}

void TestFullCodePracticeInput() {
    WubiEngine engine;
    engine.PinEntry(L"vb", L"好");
    engine.AddEntry(L"xyqa", L"好");
    engine.AddEntry(L"wqiy", L"好");
    const auto type = [&](std::string_view keys) {
        engine.Reset();
        for (const unsigned char key : keys) {
            QIQI_TEST_CHECK(engine.ProcessKey(key).action == KeyActionType::UpdateState);
        }
    };

    type("VB");
    QIQI_TEST_CHECK(std::ranges::contains(engine.AllCandidates(), L"好"));
    KeyProcessResult refreshed;
    QIQI_TEST_CHECK(engine.SetCandidateFilters(false, true, refreshed) == S_OK);
    QIQI_TEST_CHECK(refreshed.action == KeyActionType::UpdateState && refreshed.composition_text == L"vb" &&
                    refreshed.all_candidates.empty() && engine.State() == EngineState::Composing2);
    QIQI_TEST_CHECK(engine.EnableCodeCompletion() && std::ranges::contains(engine.LookupExact(L"vb"), L"好"));
    for (const UINT key : {UINT{'1'}, UINT{VK_OEM_1}, UINT{VK_OEM_7}}) {
        QIQI_TEST_CHECK(engine.ProcessKey(key).action == KeyActionType::UpdateState);
    }
    QIQI_TEST_CHECK(engine.CommitCandidate(0).action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_SPACE).committed_text == L"vb");

    type("VB");
    const auto full = engine.ProcessKey('G');
    QIQI_TEST_CHECK(full.action == KeyActionType::UpdateState &&
                    full.all_candidates == std::vector<std::wstring>{L"好"});
    engine.SetSpaceEnterMode(WubiSpaceEnterMode::EnterSelectSpaceClear);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"好");
    engine.SetSpaceEnterMode(WubiSpaceEnterMode::SpaceSelectEnterCode);

    type("WQI");
    QIQI_TEST_CHECK(engine.AllCandidates().empty());
    QIQI_TEST_CHECK(engine.ProcessKey('Y').committed_text == L"你");
    type("XYQA");
    QIQI_TEST_CHECK(engine.AllCandidates().empty());
    QIQI_TEST_CHECK(engine.ProcessKey('B').committed_text == L"xyqa");
    type("WQZ");
    QIQI_TEST_CHECK(engine.AllCandidates().empty() && engine.AllDisplayCandidates().empty());
    QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"wqz");
    type("ZHELLO");
    QIQI_TEST_CHECK(engine.IsTempEnglishMode() && engine.ProcessKey(VK_SPACE).committed_text == L"hello");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_PERIOD).committed_text == L"。");

    type("WQ");
    KeyProcessResult ordinary;
    QIQI_TEST_CHECK(engine.SetCandidateFilters(false, false, ordinary) == S_OK);
    QIQI_TEST_CHECK(ordinary.action == KeyActionType::UpdateState &&
                    std::ranges::contains(ordinary.all_candidates, L"你") &&
                    std::ranges::contains(ordinary.all_candidates, L"你好"));
}

void TestPhraseCharacterSelection() {
    WubiEngine engine;
    engine.AddEntry(L"xxy", L"输入法");
    engine.AddEntry(L"xxya", L"\U00020000中\U00020001");
    engine.AddEntry(L"xxw", L"\U00020000");
    const auto type = [&](std::string_view keys) {
        QIQI_TEST_CHECK(engine.State() == EngineState::Idle);
        for (const unsigned char key : keys) {
            QIQI_TEST_CHECK(engine.ProcessKey(key).action == KeyActionType::UpdateState);
        }
    };

    type("XXY");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_4).committed_text == L"输入法【");

    QiQiConfig config;
    config.phrase_char_selection = true;
    config.page_size = 1;
    config.dynamic_phrase_freq = true;
    QIQI_TEST_CHECK(engine.ApplyConfig(config) == S_OK);
    type("XXY");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_4).committed_text == L"输");

    constexpr std::array<std::pair<UINT, std::wstring_view>, 2> picks{{
        {VK_OEM_4, L"\U00020000"}, {VK_OEM_6, L"\U00020001"},
    }};
    for (const auto [key, expected] : picks) {
        type("XXY");
        const auto page = engine.ProcessKey(VK_NEXT);
        QIQI_TEST_CHECK(page.current_page == 1 && page.all_display_candidates.back().ends_with(L"(~a)"));
        QIQI_TEST_CHECK(engine.ShouldEatKey(key, false, false, false));
        const auto result = engine.ProcessKey(key, false, false, false, false, true, true);
        QIQI_TEST_CHECK(result.action == KeyActionType::Commit && result.committed_text == expected);
        QIQI_TEST_CHECK(result.composition_text.empty() && result.page_candidates.empty());
        QIQI_TEST_CHECK(result.promoted_code.empty() && result.promoted_word.empty());
        QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).committed_text == L"】");
    }

    type("XXW");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).committed_text == L"\U00020000】");
    type("XXY");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_4, true).committed_text == L"输入法｛");
    type("XXY");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_ESCAPE).action == KeyActionType::Cancel);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_4).committed_text == L"【");
    type("XXY");
    QIQI_TEST_CHECK(engine.ProcessKey('A').committed_text == L"\U00020000中\U00020001");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_4).committed_text == L"【");

    engine.SetEnableCodeCompletion(false);
    type("XX");
    QIQI_TEST_CHECK(engine.AllCandidates().empty());
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).committed_text == L"xx】");
    type("Z");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_4).composition_text == L"z[");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).composition_text == L"z[]");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"[]");

    engine.SetChinesePunctuation(false);
    engine.SetAutoCommit4Code(false);
    type("XXYA");
    QIQI_TEST_CHECK(!engine.ShouldEatKeyAfterReset(VK_OEM_6, false, false, false));
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6, false, true).action == KeyActionType::PassThrough);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6, false, false, true).action == KeyActionType::PassThrough);
    QIQI_TEST_CHECK(engine.ShouldEatKey(VK_OEM_6, false, false, false));
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).committed_text == L"\U00020001");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).action == KeyActionType::PassThrough);
    QIQI_TEST_CHECK(engine.PromotedPhrases().empty());
}

void TestWubiDecompositionIndex() {
    const auto prefix = std::filesystem::temp_directory_path() /
        (L"qiqi-wubisplit-" + std::to_wstring(::GetCurrentProcessId()) + L"-" + std::to_wstring(::GetTickCount64()));
    const std::filesystem::path table_path = prefix.wstring() + L".tsv";
    const std::filesystem::path invalid_path = prefix.wstring() + L"-invalid.tsv";
    const auto cleanup = gsl::finally([&]() noexcept {
        std::error_code error;
        std::ignore = std::filesystem::remove(invalid_path, error);
        QIQI_TEST_CHECK_CLEANUP(!error);
        std::ignore = std::filesystem::remove(table_path, error);
        QIQI_TEST_CHECK_CLEANUP(!error);
    });
    constexpr std::string_view header =
        "# QiQi Wubi 86 Decomposition 1\n"
        "# Test fixture\n"
        "字符\t规则\t字根序\t取根位置\t末笔\t字型\t识别键\t笔画键序\t全码\t简码\t提示\n";
    constexpr std::string_view first = "一\t单笔画\t一:G\t-\t-\t-\t-\t-\tGGLL\tG\t横键连按\n";
    constexpr std::string_view selected =
        "鼎\t首三末（仅展示取码字根）\t目:H|左下竖折:N|丆:D|末横折:N\t1,2,3,末\t-\t-\t-\t-\tHNDN\tHND\t中间略\n";
    constexpr std::string_view supplementary =
        "\U00020000\t末笔识别\t\U00020001:A|口:K\t1,2\t横\t左右\tG\t-\tAKG\tAK\t扩展字\n";
    std::string table(header);
    table.append(first).append(selected).append(supplementary);

    WubiDecompositionIndex index;
    QIQI_TEST_CHECK(index.Open(table_path) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(table_path, codec::AsByteSpan(table)) == S_OK);
    QIQI_TEST_CHECK(index.Open(table_path) == S_OK);
    WubiDecomposition split;
    QIQI_TEST_CHECK(index.Lookup(L"鼎", split) == S_OK && split.selected_roots_only && split.full_code == L"HNDN" &&
        split.identifier_key == L'\0');
    QIQI_TEST_CHECK(index.Lookup(L"\U00020000", split) == S_OK &&
        split.roots == L"\U00020001:A|口:K" && split.taken_positions == L"1,2" &&
        split.full_code == L"AKG" && split.short_code == L"AK" && split.note == L"扩展字" &&
        !split.selected_roots_only && split.identifier_key == L'G');
    QIQI_TEST_CHECK(index.Lookup(L"\U00020001", split) == S_FALSE &&
        index.Lookup(L"一一", split) == S_FALSE && split.note == L"扩展字");

    const auto reject = [&](std::string_view bytes, HRESULT expected) {
        QIQI_TEST_CHECK(WriteFileAtomicallyResult(invalid_path, codec::AsByteSpan(bytes)) == S_OK);
        QIQI_TEST_CHECK(index.Open(invalid_path) == expected);
    };
    reject(std::string(header).append(supplementary).append(first), HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    reject(std::string_view(table).substr(0, table.size() - 1), HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    auto bad_utf8 = table;
    gsl::at(bad_utf8, bad_utf8.size() - 2) = '\xFF';
    reject(bad_utf8, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION));
    QIQI_TEST_CHECK(index.Lookup(L"一", split) == S_OK && split.full_code == L"GGLL");
}

void TestZPinyinLookup() {
    PinyinIndex index;
    QIQI_TEST_CHECK(index.OpenBundled() == S_OK &&
        index.SupportsToneMarkedReadings() &&
        std::ranges::contains(index.Lookup(L"A"), L"\U00020F1E"));
    QIQI_TEST_CHECK(index.Lookup(L"").empty() && index.Lookup(L"nǐ").empty());
    QIQI_TEST_CHECK(
        (index.Readings(L"中") ==
         std::vector<std::wstring>{
             L"zhōng", L"zhòng"}));
    QIQI_TEST_CHECK(
        (index.Readings(L"行") ==
         std::vector<std::wstring>{
             L"xíng", L"háng"}));
    QIQI_TEST_CHECK(
        (index.Readings(L"\U00020F1E") ==
         std::vector<std::wstring>{L"ā"}));
    QIQI_TEST_CHECK(
        index.Readings(L"中心").empty());
    QIQI_TEST_CHECK(
        index.Readings(L"A").empty() &&
        index.Readings(
            L"\U0010FFFF")
            .empty());

    std::filesystem::path bundled_path;
    QIQI_TEST_CHECK(
        ResolveSharedRuntimeDataPath(
            L"pinyin.idx",
            bundled_path) == S_OK);
    std::string bundled_bytes;
    QIQI_TEST_CHECK(
        ReadFileToUtf8StringResult(
            bundled_path,
            bundled_bytes,
            2u * 1024u * 1024u) ==
        S_OK);
    auto v2_bytes =
        codec::AsByteSpan(bundled_bytes);
    codec::BinarySpanReader v2_header(
        v2_bytes.first(24));
    v2_header.ReadLe32();
    v2_header.ReadLe32();
    const uint32_t forward_count =
        v2_header.ReadLe32();
    std::vector<uint8_t> v1_bytes;
    codec::AppendLe32(v1_bytes, 0x49595051u);
    codec::AppendLe32(v1_bytes, 1);
    codec::AppendLe32(
        v1_bytes, forward_count);
    codec::AppendLe32(v1_bytes, 0);
    v1_bytes.insert(
        v1_bytes.end(),
        v2_bytes.begin() + 24,
        v2_bytes.begin() + 24 +
            gsl::narrow_cast<size_t>(
                forward_count) * 8);
    const auto v1_path =
        std::filesystem::temp_directory_path() /
        (L"qiqiime-pinyin-v1-" +
         std::to_wstring(
             ::GetCurrentProcessId()) +
         L".idx");
    const auto invalid_path =
        std::filesystem::temp_directory_path() /
        (L"qiqiime-pinyin-invalid-" +
         std::to_wstring(
             ::GetCurrentProcessId()) +
         L".idx");
    const auto cleanup =
        gsl::finally([&v1_path, &invalid_path]() noexcept {
            std::error_code error;
            std::filesystem::remove(
                v1_path, error);
            std::filesystem::remove(
                invalid_path, error);
        });
    QIQI_TEST_CHECK(
        WriteFileAtomically(
            v1_path, v1_bytes));
    PinyinIndex legacy;
    QIQI_TEST_CHECK(
        legacy.Open(v1_path) == S_OK &&
        !legacy.SupportsToneMarkedReadings() &&
        std::ranges::contains(
            legacy.Lookup(L"zhong"),
            L"中") &&
        legacy.Readings(L"中").empty());
    WubiEngine legacy_engine;
    QIQI_TEST_CHECK(
        legacy_engine.SetZPinyinLookup(
            true, v1_path) == S_OK);
    QIQI_TEST_CHECK(
        legacy_engine.SetShowPinyinHint(
            true) ==
        HRESULT_FROM_WIN32(
            ERROR_NOT_SUPPORTED));
    const auto reject_index =
        [&](std::vector<uint8_t> bytes,
            HRESULT expected) {
            QIQI_TEST_CHECK(
                WriteFileAtomically(
                    invalid_path, bytes));
            PinyinIndex invalid;
            QIQI_TEST_CHECK(
                invalid.Open(
                    invalid_path) ==
                expected);
        };
    auto invalid = std::vector<uint8_t>(
        v2_bytes.begin(),
        v2_bytes.end());
    invalid.at(0) ^= 1;
    reject_index(
        std::move(invalid),
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));
    invalid.assign(
        v2_bytes.begin(),
        v2_bytes.end());
    invalid.at(4) = 3;
    reject_index(
        std::move(invalid),
        HRESULT_FROM_WIN32(
            ERROR_UNKNOWN_REVISION));
    invalid.assign(
        v2_bytes.begin(),
        v2_bytes.end());
    invalid.at(20) = 1;
    reject_index(
        std::move(invalid),
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));
    invalid.assign(
        v2_bytes.begin(),
        v2_bytes.end());
    invalid.at(
        24 +
        gsl::narrow_cast<size_t>(
            forward_count) *
            8 +
        4) = 1;
    reject_index(
        std::move(invalid),
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));
    invalid.assign(
        v2_bytes.begin(),
        v2_bytes.end());
    invalid.back() ^= 1;
    reject_index(
        std::move(invalid),
        HRESULT_FROM_WIN32(
            ERROR_CRC));
    invalid.assign(
        v2_bytes.begin(),
        v2_bytes.begin() + 23);
    reject_index(
        std::move(invalid),
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));
    invalid.clear();
    codec::AppendLe32(
        invalid, 0x49595051u);
    codec::AppendLe32(invalid, 2);
    codec::AppendLe32(invalid, 0);
    codec::AppendLe32(invalid, 0);
    codec::AppendLe32(invalid, 1);
    codec::AppendLe32(invalid, 0);
    invalid.push_back(0);
    reject_index(
        std::move(invalid),
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));

    WubiEngine engine;
    QIQI_TEST_CHECK(engine.ProcessKey('Z').action == KeyActionType::UpdateState && engine.IsTempEnglishMode());
    QIQI_TEST_CHECK(engine.ProcessKey(VK_ESCAPE).action == KeyActionType::Cancel);

    std::vector<uint8_t> binary;
    WubiMappedDict::CompileEntriesToBinaryBuffer({
        {PackWubiCode(L"a"), {L"你"}},
        {PackWubiCode(L"ab"), {L"行"}},
        {PackWubiCode(L"abcd"), {L"你"}},
        {PackWubiCode(L"abce"), {L"你"}}
    }, binary);
    QIQI_TEST_CHECK(engine.LoadDictionaryFromBinaryBuffer(std::move(binary)));
    QIQI_TEST_CHECK(
        engine.SetShowPinyinHint(
            true, v1_path) ==
        HRESULT_FROM_WIN32(
            ERROR_NOT_SUPPORTED));
    QIQI_TEST_CHECK(
        engine.SetShowPinyinHint(true) ==
        S_OK);
    QIQI_TEST_CHECK(
        engine.ShowPinyinHint());
    QIQI_TEST_CHECK(engine.SetZPinyinLookup(true) == S_OK);
    KeyProcessResult update;
    QIQI_TEST_CHECK(engine.SetOutputConversion(OutputConversion::SimplifiedToTraditional, update) == S_OK);
    engine.SetPageSize(2);
    const auto type = [&](std::string_view keys) {
        for (const unsigned char key : keys) {
            QIQI_TEST_CHECK(engine.ShouldEatKey(key, false, false, false));
            QIQI_TEST_CHECK(engine.ProcessKey(key).action == KeyActionType::UpdateState);
        }
    };

    type("ZNI");
    QIQI_TEST_CHECK(engine.IsPinyinLookupMode() && engine.RawCode() == L"zni");
    QIQI_TEST_CHECK(!engine.AllCandidates().empty() && engine.AllCandidates().front() == L"你");
    QIQI_TEST_CHECK(!engine.AllDisplayCandidates().empty() &&
        engine.AllDisplayCandidates().front() ==
            L"你(abcd)〔nǐ〕");
    QIQI_TEST_CHECK(!engine.ShouldEatKey(VK_OEM_MINUS, true, false, false) &&
                    !engine.ShouldEatKey(VK_OEM_PLUS, true, false, false));
    QIQI_TEST_CHECK(engine.ShouldEatKey(VK_OEM_MINUS, false, false, false) &&
                    engine.ShouldEatKey(VK_OEM_PLUS, false, false, false));
    const auto next_page = engine.ProcessKey(VK_OEM_PLUS);
    QIQI_TEST_CHECK(next_page.action == KeyActionType::UpdateState &&
                    next_page.current_page == 1 && next_page.composition_text == L"zni");
    const auto previous_page = engine.ProcessKey(VK_OEM_MINUS);
    QIQI_TEST_CHECK(previous_page.action == KeyActionType::UpdateState &&
                    previous_page.current_page == 0 && previous_page.composition_text == L"zni");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_SPACE).committed_text == L"你");
    QIQI_TEST_CHECK(engine.State() == EngineState::Idle && engine.PromotedPhrases().empty());

    engine.SetPageSize(1);
    type("A");
    QIQI_TEST_CHECK(
        std::ranges::contains(
            engine.AllCandidates(), L"行"));
    QIQI_TEST_CHECK(
        std::ranges::contains(
            engine.AllDisplayCandidates(),
            L"行(~b)〔xíng / háng〕"));
    QIQI_TEST_CHECK(
        std::ranges::all_of(
            engine.AllCandidates(),
            [](const std::wstring& candidate) {
                return candidate.find(L"〔") ==
                    std::wstring::npos;
            }));
    QIQI_TEST_CHECK(
        engine.ProcessKey(VK_NEXT)
            .current_page == 1);
    KeyProcessResult refreshed;
    QIQI_TEST_CHECK(
        engine.RefreshCandidateDisplay(
            refreshed) == S_OK &&
        refreshed.current_page == 1 &&
        refreshed.selected_index == 0 &&
        std::ranges::contains(
            refreshed.all_display_candidates,
            L"行(~b)〔xíng / háng〕"));
    QIQI_TEST_CHECK(
        engine.SetShowPinyinHint(
            false) == S_OK);
    KeyProcessResult plain;
    QIQI_TEST_CHECK(
        engine.RefreshCandidateDisplay(
            plain) == S_OK &&
        plain.current_page == 1 &&
        plain.selected_index == 0 &&
        std::ranges::none_of(
            plain.all_display_candidates,
            [](const std::wstring&
                   candidate) {
                return candidate.find(
                           L"〔") !=
                    std::wstring::npos;
            }));
    QIQI_TEST_CHECK(
        engine.SetShowPinyinHint(
            true) == S_OK);
    KeyProcessResult annotated;
    QIQI_TEST_CHECK(
        engine.RefreshCandidateDisplay(
            annotated) == S_OK &&
        annotated.current_page == 1 &&
        std::ranges::contains(
            annotated
                .all_display_candidates,
            L"行(~b)〔xíng / háng〕"));
    engine.SetEnableCodeCompletion(
        false);
    engine.BlockEntry(L"a", L"工");
    KeyProcessResult clamped;
    QIQI_TEST_CHECK(
        engine.RefreshCandidateDisplay(
            clamped) == S_OK &&
        clamped.current_page == 0 &&
        clamped.selected_index == 0);
    engine.SetEnableCodeCompletion(
        true);
    engine.UnblockEntry(L"a", L"工");
    QIQI_TEST_CHECK(
        engine.ProcessKey(VK_ESCAPE).action ==
        KeyActionType::Cancel);
    engine.SetPageSize(2);

    type("ZHAO");
    QIQI_TEST_CHECK(engine.AllCandidates().size() > 2);
    QIQI_TEST_CHECK(engine.ProcessKey('2').committed_text == L"号");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).committed_text == L"】");

    for (const auto* keys : {"ZXING", "ZHANG"}) {
        type(keys);
        QIQI_TEST_CHECK(std::ranges::contains(engine.AllCandidates(), L"行"));
        QIQI_TEST_CHECK(engine.ProcessKey(VK_ESCAPE).action == KeyActionType::Cancel);
    }
    type("ZNV");
    QIQI_TEST_CHECK(std::ranges::contains(engine.AllCandidates(), L"女"));
    QIQI_TEST_CHECK(engine.ProcessKey(VK_BACK).composition_text == L"zn");
    QIQI_TEST_CHECK(engine.ProcessKey(VK_ESCAPE).action == KeyActionType::Cancel);
    type("ZQQQQQQQ");
    QIQI_TEST_CHECK(engine.AllCandidates().empty() &&
        engine.ProcessKey(VK_SPACE).action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_ESCAPE).action == KeyActionType::Cancel);

    type("WQZ");
    QIQI_TEST_CHECK(engine.State() == EngineState::Composing3 && engine.RawCode() == L"wqz");
    QIQI_TEST_CHECK(std::ranges::contains(engine.AllCandidates(), L"你"));
    engine.Reset();
    QIQI_TEST_CHECK(engine.SetZPinyinLookup(false) == S_OK);
    type("Z");
    QIQI_TEST_CHECK(engine.IsTempEnglishMode());
    engine.ProcessKey(VK_OEM_MINUS);
    engine.ProcessKey(VK_OEM_PLUS);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"-=");
}

void TestOutputConversion() {
    constexpr auto s2t = OutputConversion::SimplifiedToTraditional;
    constexpr auto t2s = OutputConversion::TraditionalToSimplified;
    ConversionIndex index;
    QIQI_TEST_CHECK(index.OpenBundled() == S_OK);
    QIQI_TEST_CHECK(index.Convert(L"头发发展 A\U0001F600", s2t) == L"頭髮發展 A\U0001F600");
    QIQI_TEST_CHECK(index.Convert(L"頭髮發展 A\U0001F600", t2s) == L"头发发展 A\U0001F600");

    WubiEngine engine;
    engine.AddEntry(L"xxyq", L"头发");
    engine.AddEntry(L"xxyq", L"頭髮");
    engine.AddEntry(L"xxyu", L"发展");
    engine.SetPhraseCharSelection(true);
    engine.SetDynamicPhraseFreq(true);
    const auto type = [&](std::string_view keys) {
        KeyProcessResult result;
        for (const unsigned char key : keys) result = engine.ProcessKey(key);
        return result;
    };
    const auto original = type("XXYQ");
    QIQI_TEST_CHECK(original.action == KeyActionType::UpdateState &&
                    original.all_candidates == (std::vector<std::wstring>{L"头发", L"頭髮"}));
    KeyProcessResult update;
    QIQI_TEST_CHECK(engine.SetOutputConversion(s2t, update) == S_OK);
    QIQI_TEST_CHECK(update.action == KeyActionType::UpdateState && update.composition_text == L"xxyq" &&
                    update.all_candidates == std::vector<std::wstring>{L"頭髮"});
    QIQI_TEST_CHECK(engine.LookupExact(L"xxyq") == original.all_candidates);
    const auto selected = engine.CommitCandidate(0, true, true);
    QIQI_TEST_CHECK(selected.committed_text == L"頭髮" &&
                    selected.promoted_code == L"xxyq" && selected.promoted_word == L"头发");
    engine.ApplyDeferredPhrasePromotion(selected);
    QIQI_TEST_CHECK(engine.PromotedPhrases().at(PackWubiCode(L"xxyq")) == std::vector<std::wstring>{L"头发"});

    QIQI_TEST_CHECK(type("XXYQ").action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_OEM_6).committed_text == L"髮");
    const auto unique = type("XXYU");
    QIQI_TEST_CHECK(unique.action == KeyActionType::Commit && unique.committed_text == L"發展");
    QIQI_TEST_CHECK(std::ranges::contains(type("XXY").all_display_candidates, L"頭髮(~q)"));
    QIQI_TEST_CHECK(std::ranges::contains(type("Z").all_display_candidates, L"頭髮(xxyq)"));
    QIQI_TEST_CHECK(engine.ProcessKey(VK_RETURN).committed_text == L"xxyz");

    QIQI_TEST_CHECK(type("XXYQ").action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.ProcessKey('1', false, true).action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.PinnedEntries().at(PackWubiCode(L"xxyq")) == std::vector<std::wstring>{L"头发"});
    QIQI_TEST_CHECK(engine.ProcessKey('1', false, true).action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.ProcessKey(VK_DELETE, false, true).action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(engine.LookupExact(L"xxyq") == std::vector<std::wstring>{L"頭髮"});
    QIQI_TEST_CHECK(engine.SetOutputConversion(t2s, update) == S_OK &&
                    update.all_candidates == std::vector<std::wstring>{L"头发"});
    QIQI_TEST_CHECK(engine.ProcessKey('1').committed_text == L"头发");
    QIQI_TEST_CHECK(engine.SetOutputConversion(OutputConversion::Off, update) == S_OK);
    QIQI_TEST_CHECK(engine.LookupOutputCandidates(L"xxyq") == std::vector<std::wstring>{L"頭髮"});

    WubiEngine converted_pinyin;
    converted_pinyin.AddEntry(L"b", L"干");
    QIQI_TEST_CHECK(
        converted_pinyin
            .SetShowPinyinHint(true) ==
        S_OK);
    QIQI_TEST_CHECK(
        converted_pinyin.SetOutputConversion(
            s2t, update) == S_OK);
    QIQI_TEST_CHECK(
        converted_pinyin
            .ProcessKey('B')
            .action ==
        KeyActionType::UpdateState);
    QIQI_TEST_CHECK(
        std::ranges::contains(
            converted_pinyin
                .AllCandidates(),
            L"幹"));
    QIQI_TEST_CHECK(
        std::ranges::contains(
            converted_pinyin
                .AllDisplayCandidates(),
            L"幹〔gàn〕"));

    WubiEngine completion_engine;
    completion_engine.AddEntry(
        L"xxyq", L"前缀身份词");
    const auto type_completion =
        [&completion_engine](std::string_view keys) {
            KeyProcessResult result;
            for (const unsigned char key : keys) {
                result =
                    completion_engine.ProcessKey(
                        key);
            }
            return result;
        };
    const auto select_completion = [&completion_engine](std::wstring_view word) {
        const auto found = std::ranges::find(
            completion_engine.AllCandidates(), word);
        QIQI_TEST_CHECK(
            found != completion_engine.AllCandidates().end());
        const size_t index = gsl::narrow_cast<size_t>(
            found - completion_engine.AllCandidates().begin());
        QIQI_TEST_CHECK(
            completion_engine.SelectCandidate(index).action ==
            KeyActionType::UpdateState);
        return index;
    };
    type_completion("XXY");
    const size_t global_index =
        select_completion(
            L"前缀身份词");
    QIQI_TEST_CHECK(
        completion_engine.AllCandidateIdentities()
            .at(global_index)
            .packed_code ==
        PackWubiCode(L"xxyq"));
    const auto committed =
        completion_engine.CommitCandidate(
            completion_engine.SelectedInPage(),
            true,
            true);
    QIQI_TEST_CHECK(
        committed.promoted_code ==
            L"xxyq" &&
        committed.promoted_word ==
            L"前缀身份词");

    completion_engine.Reset();
    type_completion("XXY");
    std::ignore = select_completion(
        L"前缀身份词");
    const uint32_t pin_key =
        UINT{'1'} +
        gsl::narrow_cast<uint32_t>(
            completion_engine.SelectedInPage());
    QIQI_TEST_CHECK(
        completion_engine.ProcessKey(
            pin_key, false, true)
            .action ==
        KeyActionType::UpdateState);
    QIQI_TEST_CHECK(
        completion_engine
            .PinnedEntries()
            .contains(
                PackWubiCode(L"xxyq")) &&
        !completion_engine
            .PinnedEntries()
            .contains(
                PackWubiCode(L"xxy")));

    completion_engine.Reset();
    type_completion("XXY");
    std::ignore = select_completion(
        L"前缀身份词");
    QIQI_TEST_CHECK(
        completion_engine.ProcessKey(
            VK_DELETE, false, true)
            .action ==
        KeyActionType::UpdateState);
    QIQI_TEST_CHECK(
        !std::ranges::contains(
            completion_engine.LookupExact(
                L"xxyq"),
            L"前缀身份词"));
}

void TestWildcardAndBackspaceAndCancel() {
    WubiEngine engine;
    // "wqz" wildcard query should match "你" (wqi / wqiy) and show code hints in AllDisplayCandidates()
    engine.ProcessKey('W');
    engine.ProcessKey('Q');
    // Verify progressive suffix code hints (~code) during 1..3-code input (before 'z')
    QIQI_TEST_CHECK(engine.ShowCodeHint());
    const auto& disp_wq = engine.AllDisplayCandidates();
    QIQI_TEST_CHECK(!disp_wq.empty());
    bool found_suffix_hint = false;
    for (const auto& label : disp_wq) {
        if (label.find(L"(~vb)") != std::wstring::npos || label.find(L"(~") != std::wstring::npos) {
            found_suffix_hint = true;
            break;
        }
    }
    QIQI_TEST_CHECK(found_suffix_hint);

    // When show_code_hint is disabled, AllDisplayCandidates() matches AllCandidates() without (~suffix)
    engine.SetShowCodeHint(false);
    QIQI_TEST_CHECK(!engine.ShowCodeHint());
    engine.Reset();
    engine.ProcessKey('W');
    engine.ProcessKey('Q');
    QIQI_TEST_CHECK(engine.AllDisplayCandidates() == engine.AllCandidates());
    engine.SetShowCodeHint(true);

    auto rz = engine.ProcessKey('Z');
    QIQI_TEST_CHECK(rz.action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(!rz.page_candidates.empty());
    QIQI_TEST_CHECK(!engine.AllDisplayCandidates().empty());
    QIQI_TEST_CHECK(engine.AllDisplayCandidates().front().find(L'(') != std::wstring::npos);

    // Backspace removes 'z' -> "wq"
    auto rb = engine.ProcessKey(VK_BACK);
    QIQI_TEST_CHECK(rb.action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(rb.composition_text == L"wq");

    // Backspace removes 'q' -> "w"
    auto rb2 = engine.ProcessKey(VK_BACK);
    QIQI_TEST_CHECK(rb2.action == KeyActionType::UpdateState);
    QIQI_TEST_CHECK(rb2.composition_text == L"w");

    // Backspace on last character cancels composition completely
    auto rb3 = engine.ProcessKey(VK_BACK);
    QIQI_TEST_CHECK(rb3.action == KeyActionType::Cancel);
    QIQI_TEST_CHECK(!engine.IsComposing());

    // Start again and Escape cancels composition
    engine.ProcessKey('W');
    auto resc = engine.ProcessKey(VK_ESCAPE);
    QIQI_TEST_CHECK(resc.action == KeyActionType::Cancel);
    QIQI_TEST_CHECK(!engine.IsComposing());
}
} // namespace qiqi::test
