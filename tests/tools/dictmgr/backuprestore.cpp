// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "backupfixture.h"
#include "common/config/dataclient.h"

namespace qiqi::dict_manager::tests::backup {
namespace {

std::vector<data::Request>*
    g_broker_requests =
        nullptr;
std::filesystem::path*
    g_broker_primary_path =
        nullptr;
bool g_change_config_during_restore = false;

HRESULT CaptureBrokerRequest(
    const data::Request& request,
    data::Result& output) noexcept {
    try {
        std::vector<uint8_t> encoded;
        const HRESULT validated = data::EncodeRequest(request, encoded);
        if (FAILED(validated)) return validated;
        if (g_broker_requests) {
            g_broker_requests
                ->push_back(request);
        }
        if (std::exchange(g_change_config_during_restore, false)) {
            auto latest = LoadConfig();
            latest.ui_language = UiLanguage::EnUs;
            const HRESULT saved = SaveConfigResult(latest);
            if (FAILED(saved)) return saved;
        }
        if (g_broker_primary_path &&
            !request.mutations.empty() &&
            request.mutations.front()
                    .kind ==
                data::Kind::
                    PrimaryDictionary) {
            const auto& mutation =
                request.mutations
                    .front();
            const HRESULT written =
                WriteFileAtomicallyResult(
                    *g_broker_primary_path,
                    mutation.bytes);
            if (FAILED(written)) {
                return written;
            }
            output
                .primary_dictionary_path =
                g_broker_primary_path
                    ->wstring();
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

} // namespace

void TestBackupConfig(BackupFixture& fixture) {
    auto& model = fixture.model;
    const auto& directory = fixture.directory;
    fixture.Reset();
    for (const bool maximum : {false, true}) {
        const auto config_backup = directory / (maximum ? L"max-config.zip" : L"min-config.zip");
        QiQiConfig expected = LoadConfig();
        ForEachConfigField([&](const auto& field) {
            QIQI_TEST_CHECK(field.Assign(expected, maximum ? field.maximum : field.minimum));
        });
        expected.primary_dict = PrimaryDict::Jidian;
        expected.user_dict_path = L"not-in-backup.txt";
        QIQI_TEST_CHECK(SaveConfig(expected));
        CheckArchiveFixtureWrite(config_backup, model.CreateBackupBundleResult(config_backup));
        std::vector<ZipArchiveEntry> entries;
        QIQI_TEST_CHECK(SUCCEEDED(ReadZipArchiveFileResult(config_backup, entries)));
        QIQI_TEST_CHECK(entries.size() == 4);
        const auto config_entry = std::ranges::find_if(
            entries, [](const ZipArchiveEntry& entry) {
                return entry.name == kBackupConfigEntry;
            });
        QIQI_TEST_CHECK(config_entry != entries.end());
        const std::string config_bytes(
            config_entry->data.begin(), config_entry->data.end());
        QIQI_TEST_CHECK(!config_bytes.contains("user_dict_path") &&
            !config_bytes.contains("not-in-backup.txt") &&
            !config_bytes.contains("log_level"));
        QIQI_TEST_CHECK(
            config_bytes.contains(
                maximum
                    ? "\"enable_emoji\": true"
                    : "\"enable_emoji\": false") &&
            config_bytes.contains(
                maximum
                    ? "\"emoji_hotkey_enabled\": true"
                    : "\"emoji_hotkey_enabled\": false"));
        ConfigJsonError config_error;
        QiQiConfig archived{};
        QIQI_TEST_CHECK(SUCCEEDED(ParseConfigJson(
            config_bytes, QiQiConfig{}, archived, config_error)));
        ForEachConfigField([&](const auto& field) {
            QIQI_TEST_CHECK(
                field.Value(archived) == field.Value(expected));
        });
        QiQiConfig before_restore;
        before_restore.enable_emoji =
            !expected.enable_emoji;
        before_restore.emoji_hotkey_enabled =
            !expected.emoji_hotkey_enabled;
        QIQI_TEST_CHECK(SaveConfig(before_restore));
        QIQI_TEST_CHECK(model.RestoreBackupBundle(config_backup, BackupConflictMode::Merge).status ==
            BackupRestoreStatus::Success);
        const auto restored = LoadConfig();
        ForEachConfigField([&](const auto& field) {
            QIQI_TEST_CHECK(field.Value(restored) == field.Value(expected));
        });
        QIQI_TEST_CHECK(restored.user_dict_path.empty());
        QIQI_TEST_CHECK(
            restored.enable_emoji ==
                expected.enable_emoji &&
            restored.emoji_hotkey_enabled ==
                expected.emoji_hotkey_enabled);
    }
}

void TestBackupUsesCapturedConfiguration(BackupFixture& fixture) {
    fixture.Reset();
    auto first = LoadConfig();
    first.primary_dict = PrimaryDict::Custom;
    first.primary_dict_path = (fixture.directory / L"first-primary.txt").wstring();
    first.user_dict_path = fixture.user.wstring();
    first.page_size = 3;
    constexpr std::string_view first_primary = "abcd first-primary\n";
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(first.primary_dict_path, codec::AsByteSpan(first_primary)) == S_OK);
    QIQI_TEST_CHECK(SaveConfig(first));
    const auto captured = LoadConfig();

    auto next = first;
    next.primary_dict_path = (fixture.directory / L"next-primary.txt").wstring();
    next.user_dict_path = (fixture.directory / L"next-user.txt").wstring();
    next.page_size = 7;
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(next.primary_dict_path, codec::AsByteSpan("abcd next-primary\n")) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(next.user_dict_path, codec::AsByteSpan("zzzz next-user\n")) == S_OK);
    QIQI_TEST_CHECK(SaveConfig(next));

    CompleteBackup backup(fixture.directory, {}, fixture.frequency);
    CheckArchiveFixtureWrite(fixture.backup, backup.CreateFileResult(fixture.backup, captured));
    BackupArchivePlan plan;
    BackupArchiveReadStage stage{};
    QIQI_TEST_CHECK(ReadBackupArchiveFileResult(fixture.backup, next,
        fixture.directory / L"restored-primary.txt", plan, stage) == S_OK);
    QIQI_TEST_CHECK(plan.config.page_size == captured.page_size &&
        plan.custom_primary_dictionary && plan.custom_primary_dictionary->data == first_primary);
    QIQI_TEST_CHECK(plan.user_entries.at(PackWubiCode(L"zzzz")) == std::vector<std::wstring>{L"原有词条"});
    QIQI_TEST_CHECK(LoadConfig().primary_dict_path == next.primary_dict_path);
}

void TestBrokerRoutedRestore(
    BackupFixture& fixture) {
    fixture.Reset();
    QiQiConfig config =
        LoadConfig();
    config.user_dict_path =
        fixture.user.wstring();
    QIQI_TEST_CHECK(
        SaveConfig(config));
    WriteRestoreBundle(
        fixture.backup,
        fixture.full_config,
        fixture.full_user +
            "abcd ^first-pin\nabcd !blocked-word\n",
        fixture.full_phrase);
    const auto old_user =
        BackupFixture::ReadFile(
            fixture.user);
    const auto old_frequency =
        BackupFixture::ReadFile(
            fixture.frequency);
    std::vector<data::Request>
        requests;
    g_broker_requests =
        &requests;
    auto broker_primary =
        GetManagedRestoredPrimaryPath(
            fixture.user,
            false);
    g_broker_primary_path =
        nullptr;
    g_change_config_during_restore = false;
    data::SetApplyOverrideForTest(
        CaptureBrokerRequest);
    const auto reset_override =
        gsl::finally(
            []() noexcept {
                g_broker_requests =
                    nullptr;
                g_broker_primary_path =
                    nullptr;
                data::
                    SetApplyOverrideForTest(
                        nullptr);
            });
    DictManagerModel broker_model;
    broker_model.InitializePaths(
        GetModuleFilePath(nullptr)
            .parent_path(),
        {},
        fixture.frequency);
    auto initial = LoadConfig();
    initial.ui_language = UiLanguage::ZhCn;
    QIQI_TEST_CHECK(SaveConfig(initial));
    const auto concurrent_zip = fixture.directory / L"concurrent-config.zip";
    WriteRestoreBundle(concurrent_zip, ConfigJson(R"("page_size":7)"), "abcd concurrent\n");
    g_change_config_during_restore = true;
    const auto concurrent = broker_model.RestoreBackupBundle(concurrent_zip, BackupConflictMode::Merge);
    QIQI_TEST_CHECK(concurrent.status == BackupRestoreStatus::Partial &&
        concurrent.stage == BackupRestoreStage::Config && !concurrent.summary.config_restored &&
        concurrent.error == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH));
    QIQI_TEST_CHECK(LoadConfig().ui_language == UiLanguage::EnUs && LoadConfig().page_size == initial.page_size);
    QIQI_TEST_CHECK(SaveConfig(initial));
    for (const auto mode : {BackupConflictMode::Merge, BackupConflictMode::Replace}) {
        requests.clear();
        const auto result = broker_model.RestoreBackupBundle(fixture.backup, mode);
        QIQI_TEST_CHECK(result.status == BackupRestoreStatus::Success);
        QIQI_TEST_CHECK(result.summary.user_entries_applied == 3 &&
            result.summary.phrase_freq_applied == 1);
        QIQI_TEST_CHECK(requests.size() == 2);
        QIQI_TEST_CHECK(requests.front().mutations.size() == 1 &&
            requests.back().mutations.size() == 1);
        const auto& user = requests.front().mutations.front();
        const auto& phrase = requests.back().mutations.front();
        QIQI_TEST_CHECK(user.kind == data::Kind::UserDictionary &&
            user.operation == data::Operation::Restore && user.metadata.empty() &&
            user.entries.at(PackWubiCode(L"abcd")).size() == 3 &&
            user.replace_existing == (mode == BackupConflictMode::Replace));
        QIQI_TEST_CHECK(phrase.kind == data::Kind::PhraseFrequency &&
            phrase.operation == data::Operation::Restore &&
            phrase.replace_existing == (mode == BackupConflictMode::Replace));
        QIQI_TEST_CHECK(BackupFixture::ReadFile(fixture.user) == old_user &&
            BackupFixture::ReadFile(fixture.frequency) == old_frequency);
    }

    requests.clear();
    WriteRestoreBundle(fixture.backup, ConfigJson(""),
        "aaaa valid\nbbbb " + std::string(data::kMaxBrokerDataWordChars + 1, 'x') +
        "\ncccc ^pinned\ndddd !blocked\n");
    const auto oversized = broker_model.RestoreBackupBundle(fixture.backup, BackupConflictMode::Merge);
    QIQI_TEST_CHECK(oversized.status == BackupRestoreStatus::Partial &&
        oversized.stage == BackupRestoreStage::UserDictionary && oversized.error == E_INVALIDARG);
    QIQI_TEST_CHECK(oversized.summary.user_entries_applied == 3 &&
        oversized.summary.user_entries_failed == 1 && !oversized.summary.config_restored);
    QIQI_TEST_CHECK(std::ranges::count_if(requests, [](const data::Request& request) {
        return request.mutations.front().kind == data::Kind::UserDictionary &&
            request.mutations.front().operation == data::Operation::Add;
    }) == 3);
    QIQI_TEST_CHECK(BackupFixture::ReadFile(fixture.user) == old_user &&
        BackupFixture::ReadFile(fixture.frequency) == old_frequency);

    std::string large_dictionary;
    constexpr size_t large_entries =
        data::kMaxBrokerDataRequestBytes / (sizeof(wchar_t) * data::kMaxBrokerDataWordChars) + 1;
    for (size_t index = 0; index < large_entries; ++index) {
        std::string word = std::format("{:04}", index);
        word.resize(data::kMaxBrokerDataWordChars, 'x');
        large_dictionary += "aaaa " + word + "\n";
    }
    WriteRestoreBundle(fixture.backup, ConfigJson(""), large_dictionary);
    g_broker_requests = nullptr;
    const auto large = broker_model.RestoreBackupBundle(fixture.backup, BackupConflictMode::Merge);
    QIQI_TEST_CHECK(large.status == BackupRestoreStatus::Success &&
        large.summary.user_entries_applied == large_entries && large.summary.user_entries_failed == 0);
    QIQI_TEST_CHECK(BackupFixture::ReadFile(fixture.user) == old_user &&
        BackupFixture::ReadFile(fixture.frequency) == old_frequency);
    g_broker_requests = &requests;

    const auto custom_source =
        fixture.directory /
        L"custom-source.txt";
    QIQI_TEST_CHECK(
        WriteFileAtomically(
            custom_source,
            codec::AsByteSpan(
                std::string_view(
                    "abcd Broker主词库\n"))));
    QIQI_TEST_CHECK(
        fixture.model
            .SelectCustomPrimaryDictionary(
                custom_source));
    QIQI_TEST_CHECK(
        fixture.model
            .CreateBackupBundle(
                fixture.backup));
    QiQiConfig builtin =
        LoadConfig();
    builtin.primary_dict =
        PrimaryDict::BuiltinOnly;
    builtin.user_dict_path =
        fixture.user.wstring();
    QIQI_TEST_CHECK(
        SaveConfig(builtin));
    requests.clear();
    g_broker_primary_path =
        &broker_primary;
    const auto custom_result =
        broker_model.RestoreBackupBundle(
            fixture.backup,
            BackupConflictMode::Merge);
    QIQI_TEST_CHECK(
        custom_result.status ==
        BackupRestoreStatus::Success);
    const auto primary =
        std::ranges::find_if(
            requests,
            [](const data::Request&
                   request) {
                return !request.mutations
                            .empty() &&
                    request.mutations
                            .front()
                            .kind ==
                        data::Kind::
                            PrimaryDictionary;
            });
    QIQI_TEST_CHECK(
        primary != requests.end() &&
        primary->mutations.front()
                .operation ==
            data::Operation::
                Restore &&
        !primary->mutations.front()
                .bytes.empty());
    QIQI_TEST_CHECK(
        LoadConfig()
                .primary_dict_path ==
            broker_primary.wstring() &&
        std::filesystem::exists(
            broker_primary));
}

void TestCustomDictionary(BackupFixture& fixture) {
    auto& model = fixture.model;
    const auto& directory = fixture.directory;
    const auto& backup = fixture.backup;
    fixture.Reset();
    QIQI_TEST_CHECK(model.RemoveUserEntry(L"zzzz", L"原有词条"));
    QIQI_TEST_CHECK(model.ClearAllPhraseFrequencies());
    const auto custom_source = directory / L"custom-source.txt";
    QIQI_TEST_CHECK(WriteFileAtomically(
        custom_source,
        codec::AsByteSpan(std::string_view("abcd 自定义主词库\n"))));
    QIQI_TEST_CHECK(model.SelectCustomPrimaryDictionary(custom_source));
    QIQI_TEST_CHECK(model.CreateBackupBundle(backup));
    std::vector<ZipArchiveEntry> custom_archive;
    QIQI_TEST_CHECK(SUCCEEDED(
        ReadZipArchiveFileResult(backup, custom_archive)));
    QIQI_TEST_CHECK(custom_archive.size() == 5);
    const auto archived_custom = std::ranges::find_if(
        custom_archive, [](const ZipArchiveEntry& entry) {
                return entry.name == kBackupCustomPrimaryTextEntry;
        });
    QIQI_TEST_CHECK(archived_custom != custom_archive.end());
    for (const auto& entry : custom_archive) {
        const std::string_view bytes(
                reinterpret_cast<const char*>(entry.data.data()),
                entry.data.size());
        QIQI_TEST_CHECK(!bytes.contains(WideToUtf8(custom_source.wstring())));
    }

    QiQiConfig builtin_config = LoadConfig();
    builtin_config.primary_dict = PrimaryDict::BuiltinOnly;
    QIQI_TEST_CHECK(SaveConfig(builtin_config));
    QIQI_TEST_CHECK(model.ReloadAllResult() == S_OK);
    std::error_code remove_custom_error;
    const bool custom_removed = std::filesystem::remove(
        custom_source, remove_custom_error);
    if (!custom_removed || remove_custom_error) {
        std::cerr << std::format(
            "[CUSTOM-DICT-REMOVE-FAIL] removed={}, error={}\n",
            custom_removed, remove_custom_error.value());
    }
    QIQI_TEST_CHECK(custom_removed && !remove_custom_error);
    const auto custom_result =
        model.RestoreBackupBundle(backup, BackupConflictMode::Merge);
    QIQI_TEST_CHECK(custom_result.status == BackupRestoreStatus::Success &&
        custom_result.stage == BackupRestoreStage::Complete);
    QIQI_TEST_CHECK(custom_result.summary.custom_primary_dict_restored);
    QIQI_TEST_CHECK(model.ActivePrimaryDict() == PrimaryDict::Custom);
    const auto restored_custom_path =
        directory / L"qiqiime-restored-primary.txt";
    QIQI_TEST_CHECK(model.ActivePrimaryDictPath() ==
                        restored_custom_path);
    QIQI_TEST_CHECK(std::filesystem::exists(restored_custom_path));
    QIQI_TEST_CHECK(std::ranges::any_of(
        model.Records(), [](const DictRecord& record) {
                return record.source == DictEntrySource::PrimaryDict &&
                    record.word == L"自定义主词库";
        }));
    QIQI_TEST_CHECK(LoadConfig().primary_dict_path ==
                        restored_custom_path.wstring());

    QIQI_TEST_CHECK(SaveConfig(builtin_config));
    QIQI_TEST_CHECK(model.ReloadAllResult() == S_OK);
    {
        QIQI_TEST_CHECK(WriteFileAtomically(
                restored_custom_path,
                codec::AsByteSpan(std::string_view("abcd 旧自定义词库\n"))));
        const auto locked = fixture.LockFile(restored_custom_path);
        QIQI_TEST_CHECK(locked);
        const auto denied =
                model.RestoreBackupBundle(backup, BackupConflictMode::Merge);
        QIQI_TEST_CHECK(
                denied.status == BackupRestoreStatus::Failed &&
                denied.stage == BackupRestoreStage::CustomDictionary &&
                fixture.SharingFailure(denied.error));
        QIQI_TEST_CHECK(!denied.summary.custom_primary_dict_restored &&
                !denied.effects_possible);
        QIQI_TEST_CHECK(
                LoadConfig().primary_dict == PrimaryDict::BuiltinOnly);
    }

    QIQI_TEST_CHECK(WriteFileAtomically(
        custom_source,
        codec::AsByteSpan(std::string_view("abcd 二进制主词库\n"))));
    const auto custom_binary = directory / L"custom-source.qdict";
    QIQI_TEST_CHECK(WubiMappedDict::CompileTextFileToQdict(
        custom_source, custom_binary));
    QIQI_TEST_CHECK(model.SelectCustomPrimaryDictionary(custom_binary));
    QIQI_TEST_CHECK(model.CreateBackupBundle(backup));
    custom_archive.clear();
    QIQI_TEST_CHECK(SUCCEEDED(
        ReadZipArchiveFileResult(backup, custom_archive)));
    QIQI_TEST_CHECK(std::ranges::any_of(
        custom_archive, [](const ZipArchiveEntry& entry) {
                return entry.name ==
                    kBackupCustomPrimaryBinaryEntry;
        }));
    QIQI_TEST_CHECK(SaveConfig(builtin_config));
    QIQI_TEST_CHECK(model.ReloadAllResult() == S_OK);
    QIQI_TEST_CHECK(std::filesystem::remove(custom_binary));
    const auto binary_result =
        model.RestoreBackupBundle(backup, BackupConflictMode::Merge);
    QIQI_TEST_CHECK(binary_result.status == BackupRestoreStatus::Success &&
        binary_result.summary.custom_primary_dict_restored);
    QIQI_TEST_CHECK(model.ActivePrimaryDict() == PrimaryDict::Custom);
    const auto restored_custom_binary =
        directory / L"qiqiime-restored-primary.qdict";
    QIQI_TEST_CHECK(model.ActivePrimaryDictPath() ==
                        restored_custom_binary);
    QIQI_TEST_CHECK(std::ranges::any_of(
        model.Records(), [](const DictRecord& record) {
                return record.source == DictEntrySource::PrimaryDict &&
                    record.word == L"二进制主词库";
        }));

    fixture.Reset();
    QIQI_TEST_CHECK(model.CreateBackupBundle(backup));
    {
        const auto locked_backup = fixture.LockFile(backup);
        QIQI_TEST_CHECK(locked_backup);
        const HRESULT create_result =
                model.CreateBackupBundleResult(backup);
        QIQI_TEST_CHECK(fixture.SharingFailure(create_result));
    }
}

void TestRestoreWithBom(BackupFixture& fixture) {
    auto& model = fixture.model;
    const auto& backup = fixture.backup;
    const auto& full_config = fixture.full_config;
    const auto& full_user = fixture.full_user;
    const auto& full_phrase = fixture.full_phrase;

    // Malformed later input must not apply earlier configuration or dictionary entries.
    fixture.Reset();
    WriteRestoreBundle(
        backup, full_config,
        std::string("\xEF\xBB\xBF") + full_user,
        full_phrase);
    QIQI_TEST_CHECK(
        model.RestoreBackupBundle(
            backup, BackupConflictMode::Replace).status ==
        BackupRestoreStatus::Success);
}

void TestMergeReplace(BackupFixture& fixture) {
    auto& model = fixture.model;
    const auto& full_config = fixture.full_config;
    const auto& full_user = fixture.full_user;
    const auto& full_phrase = fixture.full_phrase;

    for (const auto mode : {BackupConflictMode::Merge, BackupConflictMode::Replace}) {
        fixture.Reset();
        const auto backup = mode == BackupConflictMode::Replace
            ? GetSyncChannelDirectoryForFile(fixture.user) / L"saved" / L"restore.zip"
            : fixture.backup;
        WriteRestoreBundle(
            backup, full_config,
            full_user + "abcd ^置顶词条\nabcd !屏蔽词条\n",
            full_phrase);
        const auto archive = fixture.ReadFile(backup);
        const auto result = model.RestoreBackupBundle(backup, mode);
        if (result.status != BackupRestoreStatus::Success || result.stage != BackupRestoreStage::Complete) {
            std::wcerr << L"Backup restore fixture mode="
                       << (mode == BackupConflictMode::Merge ? L"merge" : L"replace")
                       << L": " << FormatBackupRestoreMessage(result, UiLanguage::EnUs) << std::endl;
        }
        QIQI_TEST_CHECK(result.status == BackupRestoreStatus::Success && result.stage == BackupRestoreStage::Complete);
        QIQI_TEST_CHECK(result.refresh_error == S_OK);
        QIQI_TEST_CHECK(result.error == S_OK && result.operations_failed == 0);
        QIQI_TEST_CHECK(result.summary.config_restored && LoadConfig().page_size == 7);
        QIQI_TEST_CHECK(result.summary.user_entries_applied == 3 && result.summary.phrase_freq_applied == 1);
        QIQI_TEST_CHECK(fixture.ReadFile(backup) == archive);
        QIQI_TEST_CHECK(fixture.HasWord(DictEntrySource::UserDict, L"原有词条") == (mode == BackupConflictMode::Merge));
        QIQI_TEST_CHECK(fixture.HasWord(DictEntrySource::PhraseFreq, L"原有词组") == (mode == BackupConflictMode::Merge));
        QIQI_TEST_CHECK(fixture.HasWord(DictEntrySource::Pinned, L"置顶词条"));
        QIQI_TEST_CHECK(fixture.HasWord(DictEntrySource::Blocked, L"屏蔽词条"));
    }

    for (const auto mode : {BackupConflictMode::Merge, BackupConflictMode::Replace}) {
        fixture.Reset();
        const auto source = fixture.directory / L"tracked-source.txt";
        const std::string source_text = "aaaa overlap\nbbbb source-only\ncccc blocked\neeee reowned\n";
        QIQI_TEST_CHECK(WriteFileAtomically(source, codec::AsByteSpan(source_text)));
        dict_import::ImportSummary imported;
        QIQI_TEST_CHECK(model.ImportUserEntriesFromFileResult(source, imported) == S_OK);
        dict_import::State sources;
        QIQI_TEST_CHECK(model.ReadImportSourcesResult(sources) == S_OK && sources.sources.size() == 1);
        const auto source_id = sources.sources.front().id;
        DictionaryRuntime peer;
        peer.SetUserDictPath(fixture.user);
        QIQI_TEST_CHECK(peer.SynchronizeUserDictionary(sync::InputBoundary::NewInput) == S_OK);
        WriteRestoreBundle(fixture.backup, ConfigJson(""),
            "aaaa overlap\naaaa new-word\ncccc !blocked\n"
            "dddd ^pin-first\ndddd ^pin-second\ndddd plain-first\ndddd plain-second\n"
            "dddd ^conflict\ndddd !conflict\neeee ^reowned\neeee !reowned\n");
        const auto result = model.RestoreBackupBundle(fixture.backup, mode);
        QIQI_TEST_CHECK(result.status == BackupRestoreStatus::Success &&
            result.summary.user_entries_applied == 11 && result.summary.user_entries_failed == 0);
        if (mode == BackupConflictMode::Merge) {
            QIQI_TEST_CHECK(result.operations_succeeded == 1);
        }
        dict_import::WordMap restored;
        WubiMappedDict::ParseTextDictEntries(
            Utf8ToWide(BackupFixture::ReadFile(fixture.user)), restored, true);
        const std::vector<std::wstring> expected{
            L"^pin-first", L"^pin-second", L"^conflict", L"plain-first", L"plain-second"};
        QIQI_TEST_CHECK(restored.at(PackWubiCode(L"dddd")) == expected);
        QIQI_TEST_CHECK(fixture.HasWord(DictEntrySource::Blocked, L"blocked") &&
            fixture.HasWord(DictEntrySource::Pinned, L"reowned"));
        QIQI_TEST_CHECK(peer.SynchronizeUserDictionary(sync::InputBoundary::NewInput) == S_OK);
        const std::vector<std::wstring> expected_pins{L"pin-first", L"pin-second", L"conflict"};
        QIQI_TEST_CHECK(peer.PinnedEntries().at(PackWubiCode(L"dddd")) == expected_pins);
        QIQI_TEST_CHECK(model.ReadImportSourcesResult(sources) == S_OK);
        if (mode == BackupConflictMode::Merge) {
            QIQI_TEST_CHECK(sources.sources.size() == 1 && sources.sources.front().id == source_id);
            dict_import::RemovalPlan removal;
            QIQI_TEST_CHECK(model.PreviewImportSourceRemovalResult(source_id, removal) == S_OK);
            const dict_import::EntrySet removable{{PackWubiCode(L"bbbb"), L"source-only"}};
            QIQI_TEST_CHECK(removal.removable == removable && removal.retained == 1);
            QIQI_TEST_CHECK(model.RemoveImportSourceEntriesResult(source_id, removal.revision) == S_OK);
            QIQI_TEST_CHECK(fixture.HasWord(DictEntrySource::UserDict, L"overlap") &&
                !fixture.HasWord(DictEntrySource::UserDict, L"source-only"));
        } else {
            QIQI_TEST_CHECK(!sources.present &&
                !std::filesystem::exists(dict_import::MetadataPath(fixture.user)) &&
                !fixture.HasWord(DictEntrySource::UserDict, L"source-only"));
        }
        QIQI_TEST_CHECK(BackupFixture::ReadFile(source) == source_text);
    }
}

} // namespace qiqi::dict_manager::tests::backup
