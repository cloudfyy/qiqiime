// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "common/storage/zip.h"
#include "tools/dictmgr/sources.h"

namespace qiqi::dict_manager::tests {
namespace {

std::vector<data::Request>*
    g_import_broker_requests =
        nullptr;

HRESULT CaptureImportBrokerRequest(
    const data::Request& request,
    data::Result&) noexcept {
    try {
        if (g_import_broker_requests) {
            g_import_broker_requests
                ->push_back(request);
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

} // namespace

void TestImportSources() {
    ConfigRegistryFixture registry;
    QiQiConfig config;
    config.primary_dict = PrimaryDict::BuiltinOnly;
    QIQI_TEST_CHECK(SaveFixtureConfig(config, registry.Subkey()));
    const auto directory = std::filesystem::temp_directory_path() /
        (L"qiqi_import_sources_" + std::to_wstring(::GetCurrentProcessId()));
    QIQI_TEST_CHECK(std::filesystem::create_directories(directory));
    const auto cleanup = gsl::finally([&]() noexcept {
        DrainQuitMessages();
        std::error_code error;
        std::filesystem::remove_all(directory, error);
        QIQI_TEST_CHECK_CLEANUP(!error);
    });
    const auto user = directory / L"user.txt";
    const auto frequency = directory / L"frequency.qfreq";
    const auto bank = directory / L"bank.txt";
    const auto copy = directory / L"copy.txt";
    const auto write = [](const std::filesystem::path& path, std::string_view text) {
        QIQI_TEST_CHECK(WriteFileAtomically(path, codec::AsByteSpan(text)));
    };
    write(user, "abcd 原有词\n");
    write(bank, "abcd 原有词\nqwer 来源甲\n");
    DictManagerModel model;
    model.InitializePaths(GetModuleFilePath(nullptr).parent_path(), user, frequency);
    dict_import::State state;
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK && !state.present);
    dict_import::ImportSummary summary;
    QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(bank, summary) == S_OK &&
        summary.added == 1 && summary.associated == 2 && !summary.reused_source);
    const auto sources_path = dict_import::MetadataPath(user);
    QIQI_TEST_CHECK(sources_path == directory / L"user.qsrc");
    std::string dictionary_text, metadata_text;
    QIQI_TEST_CHECK(ReadFileToUtf8String(user, dictionary_text) &&
        dictionary_text.find("qiqiime-import-sources") == std::string::npos &&
        dictionary_text.find("# QIQI_IMPORT_SOURCES") == std::string::npos);
    QIQI_TEST_CHECK(ReadFileToUtf8String(sources_path, metadata_text) &&
        metadata_text.find("\"qiqiime-import-sources\"") != std::string::npos);
    std::string snapshot_text;
    const auto channel = GetSyncChannelDirectoryForFile(user);
    QIQI_TEST_CHECK(ReadFileToUtf8String(channel / L"snapshot.txt", snapshot_text) &&
        snapshot_text == dictionary_text &&
        !std::filesystem::exists(channel / L"user.qsrc"));
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK && state.sources.size() == 1);
    const auto id = state.sources.front().id;
    const auto fingerprint = state.sources.front().fingerprint;
    const dict_import::Entry legacy{PackWubiCode(L"abcd"), L"原有词"};
    const dict_import::Entry imported{PackWubiCode(L"qwer"), L"来源甲"};
    QIQI_TEST_CHECK(state.protected_entries.contains(legacy) && !state.protected_entries.contains(imported));

    const auto moved_directory = directory / L"moved";
    QIQI_TEST_CHECK(std::filesystem::create_directory(moved_directory));
    const auto moved = moved_directory / L"bank.txt";
    write(moved, "\xef\xbb\xbf# comment\r\nqwer\t来源甲\r\nabcd 原有词\r\n");
    QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(moved, summary) == S_OK &&
        summary.added == 0 && summary.reused_source && summary.associated == 2);
    QIQI_TEST_CHECK(model.RenameImportSourceResult(id, L"自定义名称") == S_OK);
    QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(bank, summary) == S_OK && summary.reused_source);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK && state.sources.size() == 1 &&
        state.sources.front().id == id && state.sources.front().fingerprint == fingerprint &&
        state.sources.front().name == L"自定义名称" && state.sources.front().import_count == 3);

    write(copy, "abcd 原有词\nqwer 来源甲\n");
    QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(copy, summary) == S_OK &&
        summary.added == 0 && !summary.reused_source);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK && state.sources.size() == 2);
    QIQI_TEST_CHECK(state.sources.front().entries.contains(imported) && state.sources.back().entries.contains(imported));
    QIQI_TEST_CHECK(model.ReplaceUserEntryResult(L"qwer", L"来源甲", L"qwer", L"手工改词") == S_OK);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK);
    QIQI_TEST_CHECK(state.protected_entries.contains({PackWubiCode(L"qwer"), L"手工改词"}));
    QIQI_TEST_CHECK(std::ranges::none_of(state.sources, [&](const dict_import::Source& source) {
        return source.entries.contains(imported);
    }));

    write(bank, "asdf 新来源词\n");
    QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(bank, summary) == S_OK &&
        summary.added == 1 && !summary.reused_source);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK && state.sources.size() == 3);
    const auto new_id = state.sources.back().id;
    QIQI_TEST_CHECK(new_id != id && state.sources.back().fingerprint != fingerprint);
    QIQI_TEST_CHECK(model.PinUserEntry(L"asdf", L"新来源词"));
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK &&
        state.protected_entries.contains({PackWubiCode(L"asdf"), L"新来源词"}));
    QIQI_TEST_CHECK(model.BlockSystemEntry(L"zxcv", L"屏蔽词"));
    write(bank, "zxcv 屏蔽词\n");
    QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(bank, summary) == S_OK &&
        summary.added == 0 && summary.associated == 0 && summary.blocked == 1);

    WubiEngine peer;
    peer.SetUserDictPath(user);
    QIQI_TEST_CHECK(peer.SynchronizeUserDictionary(sync::InputBoundary::NewInput) == S_OK);
    QIQI_TEST_CHECK(std::ranges::contains(peer.LookupExact(L"qwer"), L"手工改词"));
    const size_t count = model.UserEntryCount();
    QIQI_TEST_CHECK(model.ForgetImportSourceResult(new_id) == S_OK);
    QIQI_TEST_CHECK(model.ReloadAllResult() == S_OK && model.UserEntryCount() == count);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK &&
        std::ranges::none_of(state.sources, [&](const dict_import::Source& source) { return source.id == new_id; }));

    std::string before;
    QIQI_TEST_CHECK(ReadFileToUtf8String(user, before));
    {
        QIQI_TEST_CHECK(::SetFileAttributesW(user.c_str(), FILE_ATTRIBUTE_READONLY));
        const auto restore = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(::SetFileAttributesW(user.c_str(), FILE_ATTRIBUTE_NORMAL));
        });
        const auto failed = directory / L"failed.txt";
        write(failed, "bnmk 失败新词\n");
        QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(failed, summary) == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
        std::string after;
        QIQI_TEST_CHECK(ReadFileToUtf8String(user, after) && before == after);
    }
    QIQI_TEST_CHECK(model.ReloadAllResult() == S_OK);
    write(copy, "lkjh 备份独占词\n");
    QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(copy, summary) == S_OK && summary.added == 1);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK);
    const dict_import::Entry exclusive{PackWubiCode(L"lkjh"), L"备份独占词"};
    QIQI_TEST_CHECK(!state.protected_entries.contains(exclusive));

    const auto backup = directory / L"backup.zip";
    QIQI_TEST_CHECK(model.CreateBackupBundleResult(backup) == S_OK);
    std::vector<ZipArchiveEntry> archive_entries;
    QIQI_TEST_CHECK(SUCCEEDED(ReadZipArchiveFileResult(backup, archive_entries)));
    QIQI_TEST_CHECK(std::ranges::any_of(archive_entries, [](const ZipArchiveEntry& entry) {
        return entry.name == kBackupUserImportSourcesEntry;
    }));
    const auto dictionary_archive = std::ranges::find_if(archive_entries, [](const ZipArchiveEntry& entry) {
        return entry.name == kBackupUserDictionaryEntry;
    });
    QIQI_TEST_CHECK(dictionary_archive != archive_entries.end() &&
        std::string(dictionary_archive->data.begin(), dictionary_archive->data.end())
            .find("qiqiime-import-sources") == std::string::npos);
    DictManagerModel restored;
    restored.InitializePaths(GetModuleFilePath(nullptr).parent_path(),
        directory / L"restored.txt", directory / L"restored.qfreq");
    QIQI_TEST_CHECK(restored.AddOrUpdateUserEntry(L"abcd", L"原有词"));
    QIQI_TEST_CHECK(restored.AddOrUpdateUserEntry(L"lkjh", L"备份独占词"));
    auto result = restored.RestoreBackupBundle(backup, BackupConflictMode::Merge);
    QIQI_TEST_CHECK(result.status == BackupRestoreStatus::Success);
    dict_import::State restored_state;
    QIQI_TEST_CHECK(restored.ReadImportSourcesResult(restored_state) == S_OK &&
        restored_state.sources.size() == state.sources.size() && restored_state.sources.front().id == id &&
        restored_state.protected_entries.contains(legacy) && restored_state.protected_entries.contains(exclusive));
    result = restored.RestoreBackupBundle(backup, BackupConflictMode::Replace);
    QIQI_TEST_CHECK(result.status == BackupRestoreStatus::Success);
    QIQI_TEST_CHECK(restored.ReadImportSourcesResult(restored_state) == S_OK &&
        restored_state.sources.front().id == id && !restored_state.protected_entries.contains(exclusive));

    std::string corrupt;
    QIQI_TEST_CHECK(ReadFileToUtf8String(sources_path, corrupt));
    const auto version = corrupt.find("\"version\": 1");
    QIQI_TEST_CHECK(version != std::string::npos);
    corrupt.replace(version, 12, "\"version\": 9");
    dict_import::State unchanged = restored_state;
    QIQI_TEST_CHECK(FAILED(dict_import::ReadMetadata(corrupt, unchanged)) &&
        unchanged.sources.front().id == restored_state.sources.front().id);

    {
        ScopedWindow window;
        QIQI_TEST_CHECK(CreateImportSourcesWindow(::GetModuleHandleW(nullptr), nullptr,
            model, UiLanguage::EnUs, window) == S_OK);
        const auto child = [&](ImportSourcesControl control) {
            return ::GetDlgItem(window.Get(), std::to_underlying(control));
        };
        QIQI_TEST_CHECK(ListView_GetItemCount(child(ImportSourcesControl::List)) ==
            gsl::narrow_cast<int>(state.sources.size()));
        QIQI_TEST_CHECK(::SetWindowTextW(child(ImportSourcesControl::Name), L"界面保存名称"));
        ::SendMessageW(window.Get(), WM_COMMAND, std::to_underlying(ImportSourcesControl::Save), 0);
        QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK &&
            state.sources.front().name == L"界面保存名称");
        {
            SetThemeDarkOverrideForTest(true);
            SetHighContrastOverrideForTest(false);
            const auto restore_theme = gsl::finally([]() noexcept {
                SetThemeDarkOverrideForTest(std::nullopt);
                SetHighContrastOverrideForTest(std::nullopt);
            });
            QIQI_TEST_CHECK(::SetWindowTextW(child(ImportSourcesControl::Name), L"未保存的主题草稿"));
            const int selected = ListView_GetNextItem(child(ImportSourcesControl::List), -1, LVNI_SELECTED);
            for (const auto theme : {UiTheme::Light, UiTheme::Dark, UiTheme::HighContrast, UiTheme::System}) {
                config.ui_theme = theme;
                config.ui_text_scale = UiTextScale::Percent150;
                config.easy_reading = true;
                QIQI_TEST_CHECK(SaveFixtureConfig(config, registry.Subkey()));
                ::SendMessageW(window.Get(), WM_SETTINGCHANGE, 0, 0);
                QIQI_TEST_CHECK(ListView_GetBkColor(child(ImportSourcesControl::List)) ==
                    ResolveDisplayAppearance(GetDisplayPreferences(config)).palette.input_bg);
                QIQI_TEST_CHECK(ControlText(child(ImportSourcesControl::Name)) == L"未保存的主题草稿" &&
                    ListView_GetNextItem(child(ImportSourcesControl::List), -1, LVNI_SELECTED) == selected);
            }
            SetHighContrastOverrideForTest(true);
            config.ui_theme = UiTheme::Light;
            QIQI_TEST_CHECK(SaveFixtureConfig(config, registry.Subkey()));
            ::SendMessageW(window.Get(), WM_SETTINGCHANGE, 0, 0);
            QIQI_TEST_CHECK(ListView_GetBkColor(child(ImportSourcesControl::List)) == ::GetSysColor(COLOR_WINDOW));
            QIQI_TEST_CHECK(ControlText(child(ImportSourcesControl::Name)) == L"未保存的主题草稿");
        }
        QIQI_TEST_CHECK(::SetFileAttributesW(user.c_str(), FILE_ATTRIBUTE_READONLY));
        const auto restore = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(::SetFileAttributesW(user.c_str(), FILE_ATTRIBUTE_NORMAL));
        });
        QIQI_TEST_CHECK(::SetWindowTextW(child(ImportSourcesControl::Name), L"保存失败的名称"));
        ::SendMessageW(window.Get(), WM_COMMAND, std::to_underlying(ImportSourcesControl::Save), 0);
        QIQI_TEST_CHECK(ControlText(child(ImportSourcesControl::Name)) == L"保存失败的名称" &&
            ControlText(child(ImportSourcesControl::Status)).find(L"0x80070005") != std::wstring::npos);
    }
    std::string external;
    QIQI_TEST_CHECK(ReadFileToUtf8String(user, external));
    external += "mnbv 外部词\n";
    write(user, external);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK && state.protected_entries.contains(exclusive));
    QIQI_TEST_CHECK(model.ReloadAllResult() == S_OK);
    const auto final_count = model.UserEntryCount();
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK);
    for (const auto& source : state.sources) QIQI_TEST_CHECK(model.ForgetImportSourceResult(source.id) == S_OK);
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK && state.present && state.sources.empty());
    QIQI_TEST_CHECK(model.ReloadAllResult() == S_OK && model.UserEntryCount() == final_count);
    QIQI_TEST_CHECK(ReadFileToUtf8String(sources_path, metadata_text) &&
        metadata_text.find("\"sources\"") != std::string::npos &&
        state.sources.empty());
    QIQI_TEST_CHECK(::DeleteFileW(sources_path.c_str()));
    QIQI_TEST_CHECK(model.ReadImportSourcesResult(state) == S_OK &&
        !state.present && state.sources.empty() && model.UserEntryCount() == final_count);
}

void TestBrokerRoutedImports() {
    ConfigRegistryFixture registry;
    const auto directory =
        std::filesystem::
            temp_directory_path() /
        (L"qiqi_import_broker_" +
         std::to_wstring(
             ::GetCurrentProcessId()));
    std::error_code error;
    std::filesystem::
        remove_all(directory, error);
    QIQI_TEST_CHECK(!error);
    QIQI_TEST_CHECK(
        std::filesystem::
            create_directories(
                directory));
    const auto cleanup =
        gsl::finally(
            [&]() noexcept {
                std::error_code
                    cleanup_error;
                std::filesystem::
                    remove_all(
                        directory,
                        cleanup_error);
                QIQI_TEST_CHECK_CLEANUP(
                    !cleanup_error);
            });
    const auto user =
        directory / L"user.txt";
    const auto frequency =
        directory /
        L"phrase.qfreq";
    const auto source =
        directory /
        L"import.txt";
    QIQI_TEST_CHECK(
        WriteFileAtomically(
            user,
            codec::AsByteSpan(
                std::string_view(
                    "abcd 原有词\n"))));
    QIQI_TEST_CHECK(
        WriteFileAtomically(
            source,
            codec::AsByteSpan(
                std::string_view(
                    "qwer 导入词\n"))));
    QiQiConfig config;
    config.primary_dict =
        PrimaryDict::BuiltinOnly;
    config.user_dict_path =
        user.wstring();
    QIQI_TEST_CHECK(
        SaveFixtureConfig(
            config,
            registry.Subkey()));
    std::vector<data::Request>
        requests;
    g_import_broker_requests =
        &requests;
    data::SetApplyOverrideForTest(
        CaptureImportBrokerRequest);
    const auto reset_override =
        gsl::finally(
            []() noexcept {
                g_import_broker_requests =
                    nullptr;
                data::
                    SetApplyOverrideForTest(
                        nullptr);
            });
    DictManagerModel model;
    model.InitializePaths(
        GetModuleFilePath(nullptr)
            .parent_path(),
        {},
        frequency);
    QIQI_TEST_CHECK(
        model.ReloadAllResult() ==
        S_OK);
    dict_import::ImportSummary
        summary;
    QIQI_TEST_CHECK(
        model
            .ImportUserEntriesFromFileResult(
                source, summary) ==
        S_OK);
    QIQI_TEST_CHECK(
        model
            .RenameImportSourceResult(
                L"source-id",
                L"来源") ==
        S_OK);
    QIQI_TEST_CHECK(
        model
            .ForgetImportSourceResult(
                L"source-id") ==
        S_OK);
    QIQI_TEST_CHECK(
        requests.size() == 3);
    QIQI_TEST_CHECK(
        gsl::at(requests, 0)
                .mutations.front()
                .operation ==
            data::Operation::
                Import &&
        gsl::at(requests, 1)
                .mutations.front()
                .operation ==
            data::Operation::
                RenameImportSource &&
        gsl::at(requests, 2)
                .mutations.front()
                .operation ==
            data::Operation::
                ForgetImportSource);
    std::string unchanged;
    QIQI_TEST_CHECK(
        ReadFileToUtf8String(
            user, unchanged) &&
        unchanged ==
            "abcd 原有词\n");
}

} // namespace qiqi::dict_manager::tests
