// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/backup.h"
#include "ime/engine/dictpublish.h"

#include "common/config/config.h"
#include "common/config/configclient.h"
#include "common/support/dictcodec.h"
#include "common/support/comobj.h"
#include "common/support/guids.h"
#include "common/platform/fileutil.h"
#include "common/log/logger.h"
#include "common/support/wubicode.h"
#include "common/storage/zip.h"
#include "ime/engine/dict.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/fullcode.h"
#include "ime/engine/pinyin.h"
#include "ime/engine/conversion.h"
#include "ime/engine/charset.h"
#include "ime/engine/emoji.h"

#include <gsl/gsl>
#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace qiqi {
namespace {

std::string SerializePhraseOrderBackup(const DictionaryRuntime& runtime) {
    std::string output;
    for (const auto& [packed, words] : runtime.PromotedPhrases()) {
        const std::string code = WideToUtf8(UnpackWubiCode(packed));
        for (const auto& word : words) {
            if (!word.empty()) {
                output += code + " " + WideToUtf8(word) + "\n";
            }
        }
    }
    return output;
}

HRESULT ReadRestoreConfig(QiQiConfig& config, uint64_t& revision) {
    if (HasConfigRegistrySubKeyOverride()) {
        const auto* subkey = GetActiveConfigRegistrySubKey();
        if (!LoadConfigFromRegistry(config, &revision, subkey)) {
            const HRESULT read = ReadRegistryConfigSequence(revision, subkey);
            return FAILED(read) ? read : HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
    } else {
        config::Snapshot snapshot;
        const HRESULT read = config::ReadSnapshot(snapshot);
        if (FAILED(read)) return read;
        revision = snapshot.revision;
        config = std::move(snapshot.value);
    }
    return revision != 0 ? S_OK : HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
}

HRESULT SaveRestoredConfig(const QiQiConfig& value, uint64_t expected_revision) {
    if (HasConfigRegistrySubKeyOverride()) {
        const HRESULT saved = SaveConfigToRegistryResult(
            value, GetActiveConfigRegistrySubKey(), nullptr, nullptr, nullptr, expected_revision);
        if (SUCCEEDED(saved)) std::ignore = BroadcastStandaloneGlobalCompartmentIncrement(kGuidCompartmentConfigVersion);
        return saved;
    }
    config::Snapshot saved;
    return config::SaveSnapshot({expected_revision, value}, saved);
}

HRESULT ValidateLegacyBrokerBatch(const dict_import::WordMap& entries, const std::wstring& selection,
    std::optional<uint64_t> expected_revision) {
    data::Request request;
    request.user_dictionary_selection = selection;
    request.expected_config_revision = expected_revision;
    request.mutations.push_back({
        .kind = data::Kind::UserDictionary,
        .operation = data::Operation::Restore,
        .entries = entries,
    });
    std::vector<uint8_t> encoded;
    return data::EncodeRequest(request, encoded);
}

} // namespace

CompleteBackup::CompleteBackup(
    const std::filesystem::path& module_dir,
    const std::filesystem::path& user_dict_path,
    const std::filesystem::path& phrase_freq_path,
    bool use_data_broker)
    : module_dir_(module_dir),
      user_dict_path_(user_dict_path),
      phrase_freq_path_(!phrase_freq_path.empty() ? phrase_freq_path : GetDefaultPhraseFreqPath()),
      publish_user_dict_directory_(use_data_broker || user_dict_path.empty()) {}

void CompleteBackup::ResolveUserDictionary(const QiQiConfig& config) {
    if (publish_user_dict_directory_) {
        user_dict_path_ = config.user_dict_path.empty()
            ? GetDefaultUserDictPath()
            : ResolveConfiguredDictionaryPath(module_dir_, config.user_dict_path);
    }
}

HRESULT CompleteBackup::ReloadStateResult(const QiQiConfig& config) {
    runtime_ = DictionaryRuntime{};
    dictionary_publish::ConfigureDataBroker(runtime_,
        publish_user_dict_directory_ &&
        ShouldUseDataBrokerForAuthoritativeWrites());
    dictionary_publish::ConfigurePublishers(runtime_);
    active_primary_path_.clear();
    HRESULT result = S_OK;
    const auto check = [&result](HRESULT error) {
        if (FAILED(error) && SUCCEEDED(result)) result = error;
    };
    const auto exists = [&check](const std::filesystem::path& path) {
        std::error_code error;
        const bool present = std::filesystem::exists(path, error);
        if (error) {
            check(HRESULT_FROM_WIN32(
                gsl::narrow_cast<DWORD>(error.value())));
        }
        return present && !error;
    };
    ResolveUserDictionary(config);
    runtime_.SetDynamicPhraseFreq(true);
    const PrimaryDictLoadSummary primary =
        runtime_.LoadConfiguredPrimaryDictionaries(
            config, module_dir_, false);
    active_primary_ = primary.used_fallback
        ? PrimaryDict::Jidian
        : config.primary_dict;
    active_primary_path_ = primary.primary_dict
        ? primary.primary_dict->SourcePath()
        : std::filesystem::path{};
    check(primary.hr);

    runtime_.SetConfiguredUserDictPath(user_dict_path_, config.user_dict_path);
    if (!user_dict_path_.empty()) {
        std::string raw;
        const bool present = exists(user_dict_path_);
        const HRESULT read_result = present
            ? ReadFileToUtf8StringResult(user_dict_path_, raw)
            : S_OK;
        check(read_result);
        if (present && SUCCEEDED(read_result)) {
            std::map<uint32_t, std::vector<std::wstring>> entries;
            WubiMappedDict::ParseTextDictEntries(
                Utf8ToWide(StripUtf8Bom(raw)), entries, true);
            for (const auto& [packed, words] : entries) {
                const std::wstring code = UnpackWubiCode(packed);
                for (const auto& word : words) {
                    if (word.starts_with(L'^')) {
                        runtime_.PinEntry(code, word.substr(1));
                    } else if (word.starts_with(L'!')) {
                        runtime_.BlockEntry(code, word.substr(1));
                    } else {
                        runtime_.AddEntry(code, word);
                    }
                }
            }
        }
        if (publish_user_dict_directory_) {
            check(dictionary_publish::InitializeUserSharing(runtime_));
        } else {
            check(runtime_.SynchronizeUserDictionary(
                sync::InputBoundary::NewInput));
        }
    }
    runtime_.SetPhraseFreqPath(phrase_freq_path_);
    if (!phrase_freq_path_.empty()) {
        if (exists(phrase_freq_path_)) {
            check(runtime_.LoadPhraseFrequenciesResult(phrase_freq_path_));
        }
        check(runtime_.SynchronizePhraseFrequencies(
            sync::InputBoundary::NewInput));
    }
    return result;
}

HRESULT CompleteBackup::CreateFileResult(
    const std::filesystem::path& path, const QiQiConfig& saved_config) {
    try {
        if (path.empty()) return E_INVALIDARG;
        BackupArchivePayload payload;
        payload.config = saved_config;
        const HRESULT reload = ReloadStateResult(payload.config);
        if (FAILED(reload)) return reload;
        dict_import::WordMap dictionary_entries;
        dict_import::State import_sources;
        const HRESULT metadata = dictdetail::ReadUserDictionaryDocumentResult(
            user_dict_path_, dictionary_entries, import_sources);
        if (FAILED(metadata)) return metadata;
        payload.user_dictionary = dict_import::SerializeEntries(dictionary_entries);
        if (import_sources.present) {
            const HRESULT encoded = dict_import::EncodeMetadata(
                dictionary_entries, import_sources, payload.import_sources);
            if (FAILED(encoded)) return encoded;
        }
        payload.phrase_order = SerializePhraseOrderBackup(runtime_);
        if (payload.config.primary_dict == PrimaryDict::Custom) {
            if (active_primary_ != PrimaryDict::Custom ||
                active_primary_path_.empty()) {
                QIQI_LOG_WARN(
                    "ZIP backup rejected because the custom primary "
                    "dictionary is unavailable");
                return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            }
            std::string custom_dictionary;
            const HRESULT read = ReadFileToUtf8StringResult(
                active_primary_path_,
                custom_dictionary,
                kMaxZipEntryBytes);
            if (FAILED(read)) return read;
            payload.custom_primary_dictionary =
                BackupCustomPrimaryDictionary{
                    .binary =
                        _wcsicmp(
                            active_primary_path_.extension().c_str(),
                            L".qdict") == 0,
                    .data = std::move(custom_dictionary)};
            const HRESULT validation =
                dictdetail::
                    ValidatePrimaryDictionaryBytes(
                        active_primary_path_,
                        payload
                            .custom_primary_dictionary
                            ->binary,
                        codec::AsByteSpan(
                            payload
                                .custom_primary_dictionary
                                ->data));
            if (FAILED(validation)) return validation;
        }
        return WriteBackupArchiveFileResult(path, payload);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR("Complete ZIP backup creation ran out of memory");
        return E_OUTOFMEMORY;
    } catch (...) {
        QIQI_LOG_ERROR("Complete ZIP backup creation failed unexpectedly");
        return E_UNEXPECTED;
    }
}

BackupRestoreResult CompleteBackup::RestoreFile(
    const std::filesystem::path& path, BackupConflictMode mode) {
    BackupRestoreResult result;
    result.operations_failed = 1;
    const auto diagnose = gsl::finally([&result]() noexcept {
        if (result.status == BackupRestoreStatus::Success) return;
        QIQI_LOG_CTX(
            result.status == BackupRestoreStatus::Partial
                ? log::Level::warn
                : log::Level::err,
            (log::LogContext{log::Keyword::Dictionary}),
            "Backup restore incomplete "
            "(status={}, stage={}, hr=0x{:08X}, refresh_hr=0x{:08X}, "
            "succeeded={}, failed={})",
            gsl::narrow_cast<unsigned int>(std::to_underlying(result.status)),
            gsl::narrow_cast<unsigned int>(std::to_underlying(result.stage)),
            gsl::narrow_cast<uint32_t>(result.error),
            gsl::narrow_cast<uint32_t>(result.refresh_error),
            result.operations_succeeded,
            result.operations_failed);
    });
    if (mode != BackupConflictMode::Merge &&
        mode != BackupConflictMode::Replace) {
        result.error = E_INVALIDARG;
        return result;
    }
    QiQiConfig current;
    uint64_t config_revision = 0;
    if (const HRESULT read = ReadRestoreConfig(current, config_revision); FAILED(read)) {
        result.stage = BackupRestoreStage::Prepare;
        result.error = read;
        return result;
    }
    ResolveUserDictionary(current);
    if (user_dict_path_.empty() || phrase_freq_path_.empty() ||
        user_dict_path_ == phrase_freq_path_) {
        result.stage = BackupRestoreStage::Prepare;
        result.error = E_INVALIDARG;
        return result;
    }
    const auto custom_primary_path =
        GetManagedRestoredPrimaryPath(
            user_dict_path_,
            false);
    BackupArchivePlan plan;
    BackupArchiveReadStage read_stage =
        BackupArchiveReadStage::Read;
    const HRESULT read_result = ReadBackupArchiveFileResult(
        path, current, custom_primary_path, plan, read_stage);
    if (FAILED(read_result)) {
        result.stage = read_stage == BackupArchiveReadStage::Read
            ? BackupRestoreStage::Read
            : BackupRestoreStage::Validate;
        result.error = read_result;
        return result;
    }
    if (plan.config_changed && plan.config.full_code_practice) {
        FullCodeIndex index;
        if (const HRESULT opened = index.OpenBundled(); FAILED(opened)) {
            result.stage = BackupRestoreStage::Validate;
            result.error = opened;
            return result;
        }
    }
    if (plan.config_changed &&
        (plan.config.enable_z_pinyin_lookup ||
         plan.config.show_pinyin_hint)) {
        PinyinIndex index;
        const HRESULT opened =
            index.OpenBundled(
                plan.config
                    .show_pinyin_hint);
        if (FAILED(opened)) {
            std::ignore = log::CheckHResult(opened, "Backup restore::PinyinIndex");
            result.stage = BackupRestoreStage::Validate;
            result.error = opened;
            return result;
        }
    }
    if (plan.config_changed &&
        plan.config.character_set_filter !=
            CharacterSetFilter::AllUnicode) {
        CharacterSetIndex index;
        if (const HRESULT opened =
                index.OpenBundled();
            FAILED(opened)) {
            std::ignore =
                log::CheckHResult(
                    opened,
                    "Backup restore::"
                    "CharacterSetIndex");
            result.stage =
                BackupRestoreStage::Validate;
            result.error = opened;
            return result;
        }
    }
    if (plan.config.enable_emoji &&
        !current.enable_emoji) {
        EmojiCatalog catalog;
        const HRESULT opened =
            catalog.OpenBundled();
        if (FAILED(opened)) {
            std::ignore =
                log::CheckHResult(
                    opened,
                    "Backup restore::"
                    "EmojiCatalog");
            result.stage =
                BackupRestoreStage::Validate;
            result.error = opened;
            return result;
        }
    }
    if (plan.config.output_conversion != current.output_conversion) {
        ConversionIndex index;
        if (const HRESULT opened = index.OpenBundled(); FAILED(opened)) {
            std::ignore = log::CheckHResult(opened, "Backup restore::ConversionIndex");
            result.stage = BackupRestoreStage::Validate;
            result.error = opened;
            return result;
        }
    }
    if (plan.custom_primary_dictionary) {
        const HRESULT validation =
            dictdetail::
                ValidatePrimaryDictionaryBytes(
                    plan
                        .restored_custom_primary_path,
                    plan
                        .custom_primary_dictionary
                        ->binary,
                    codec::AsByteSpan(
                        plan
                            .custom_primary_dictionary
                            ->data));
        if (FAILED(validation)) {
            result.stage = BackupRestoreStage::Validate;
            result.error = validation;
            return result;
        }
    }

    runtime_ = DictionaryRuntime{};
    dictionary_publish::ConfigureDataBroker(runtime_,
        publish_user_dict_directory_ &&
        ShouldUseDataBrokerForAuthoritativeWrites());
    if (runtime_.DataBrokerEnabled() && !HasConfigRegistrySubKeyOverride()) {
        runtime_.ExpectDataConfigRevision(config_revision);
    }
    dictionary_publish::ConfigurePublishers(runtime_);
    runtime_.SetDynamicPhraseFreq(true);
    runtime_.SetConfiguredUserDictPath(user_dict_path_, current.user_dict_path);
    runtime_.SetPhraseFreqPath(phrase_freq_path_);
    result.operations_failed = 0;
    result.error = S_OK;
    const auto fail = [&result](
        BackupRestoreStage stage, HRESULT error) {
        if (result.operations_failed == 0) {
            result.stage = stage;
            result.error = error;
        }
        ++result.operations_failed;
    };
    const auto refresh = [this, &result, &fail] {
        const HRESULT error = ReloadStateResult(LoadConfig());
        if (FAILED(error)) {
            if (SUCCEEDED(result.refresh_error)) {
                result.refresh_error = error;
            }
            fail(BackupRestoreStage::Refresh, error);
        } else if (result.refresh_error == S_FALSE) {
            result.refresh_error = S_OK;
        }
        return SUCCEEDED(error);
    };
    const auto finish = [&result, &refresh](bool reload = true) {
        if (reload) std::ignore = refresh();
        result.status = result.operations_failed == 0
            ? BackupRestoreStatus::Success
            : (result.operations_succeeded == 0 &&
                    !result.effects_possible
                ? BackupRestoreStatus::Failed
                : BackupRestoreStatus::Partial);
        if (result.status == BackupRestoreStatus::Success) {
            result.stage = BackupRestoreStage::Complete;
        }
        return result;
    };

    if (mode == BackupConflictMode::Replace &&
        !runtime_.DataBrokerEnabled()) {
        ScopedFileHandle user_channel, phrase_channel;
        const auto open_channel = [](const std::filesystem::path& source, ScopedFileHandle& folder) {
            return OpenDataItemNoReparse(GetSyncChannelDirectoryForFile(source), true, 0, folder);
        };
        HRESULT channel_status = open_channel(user_dict_path_, user_channel);
        if (SUCCEEDED(channel_status)) channel_status = open_channel(phrase_freq_path_, phrase_channel);
        if (!log::CheckHResult(channel_status, "Backup restore::OpenSyncChannel")) {
            fail(BackupRestoreStage::Prepare, channel_status);
            return finish(false);
        }

        const auto remove_file =
            [&result, &fail](const std::filesystem::path& file) {
                if (::DeleteFileW(file.c_str())) {
                    ++result.operations_succeeded;
                    return true;
                }
                const DWORD error = ::GetLastError();
                if (error == ERROR_FILE_NOT_FOUND ||
                    error == ERROR_PATH_NOT_FOUND) {
                    return true;
                }
                fail(
                    BackupRestoreStage::Prepare,
                    HRESULT_FROM_WIN32(error));
                return false;
            };
        auto qdict_path = user_dict_path_;
        qdict_path.replace_extension(L".qdict");
        if (!remove_file(user_dict_path_)) return finish();
        WubiMappedDict::InvalidateProcessCacheForPath(
            user_dict_path_);
        if (!remove_file(qdict_path)) return finish();
        if (!remove_file(dict_import::MetadataPath(user_dict_path_))) return finish();
        size_t removed = 0;
        const HRESULT cleared = sync::Channel::ClearOrphanedFiles(user_dict_path_, &removed);
        result.operations_succeeded += removed;
        if (cleared != S_OK) {
            const HRESULT error = cleared == S_FALSE ? HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) : cleared;
            std::ignore = log::CheckHResult(error, "Backup restore::ClearOrphanedFiles");
            fail(BackupRestoreStage::Prepare, error);
            return finish();
        }
        result.effects_possible = true;
        const HRESULT phrases = runtime_.ClearPhraseFrequenciesResult(phrase_freq_path_);
        if (FAILED(phrases)) {
            fail(BackupRestoreStage::Prepare, phrases);
            return finish();
        }
        ++result.operations_succeeded;
        if (!refresh()) return finish(false);
    }

    // Local legacy Replace already cleared the target and still needs ordered token replay.
    const bool replace_user_dictionary = mode == BackupConflictMode::Replace &&
        (plan.import_sources.present || runtime_.DataBrokerEnabled());
    HRESULT batch_validation = S_OK;
    if (runtime_.DataBrokerEnabled() && mode == BackupConflictMode::Merge &&
        !plan.import_sources.present && !plan.user_entries.empty()) {
        batch_validation = ValidateLegacyBrokerBatch(
            plan.user_entries, current.user_dict_path, runtime_.ExpectedDataConfigRevision());
    }
    const bool compatibility_writes = batch_validation == E_INVALIDARG ||
        batch_validation == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
    if (compatibility_writes) {
        QIQI_LOG_WARN(
            "Legacy ZIP dictionary uses per-entry Broker compatibility writes "
            "(batch validation HRESULT=0x{:08X})",
            gsl::narrow_cast<uint32_t>(batch_validation));
        const auto user_operation = [&result, &fail](HRESULT error) {
            if (SUCCEEDED(error)) {
                ++result.summary.user_entries_applied;
                ++result.operations_succeeded;
            } else {
                ++result.summary.user_entries_failed;
                fail(BackupRestoreStage::UserDictionary, error);
            }
        };
        for (const auto& [packed, words] : plan.user_entries) {
            const std::wstring code = UnpackWubiCode(packed);
            dict_import::ForEachUserDictionaryTokenInReplayOrder(
                words,
                [&](const std::wstring& word) {
                    if (result.error == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH)) return;
                    result.effects_possible = true;
                    if (word.starts_with(L'^')) {
                        user_operation(runtime_.PinUserEntryResult(
                            code,
                            std::wstring_view(word).substr(1),
                            user_dict_path_));
                    } else if (word.starts_with(L'!')) {
                        user_operation(runtime_.BlockSystemEntryResult(
                            code,
                            std::wstring_view(word).substr(1),
                            user_dict_path_));
                    } else {
                        user_operation(runtime_.AddUserEntryResult(
                            code, word, user_dict_path_));
                    }
                });
        }
    } else if (!plan.user_entries.empty() || plan.import_sources.present || replace_user_dictionary) {
        size_t count = 0;
        for (const auto& [packed, words] : plan.user_entries) count += words.size();
        HRESULT restored = batch_validation;
        if (SUCCEEDED(restored)) {
            result.effects_possible = true;
            restored = runtime_.RestoreUserDictionaryResult(
                plan.user_entries, plan.import_sources, replace_user_dictionary);
        } else {
            std::ignore = log::CheckHResult(restored, "Backup restore::UserBatchValidation");
        }
        if (SUCCEEDED(restored)) {
            result.summary.user_entries_applied += count;
            ++result.operations_succeeded;
        } else {
            result.summary.user_entries_failed += count;
            fail(BackupRestoreStage::UserDictionary, restored);
        }
    }

    if (result.error == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH)) return finish();
    if (runtime_.DataBrokerEnabled()) {
        size_t count = 0;
        for (const auto& [packed, words] :
             plan.phrase_entries) {
            count += words.size();
        }
        result.effects_possible =
            true;
        const HRESULT restored =
            runtime_
                .RestorePhraseFrequenciesResult(
                    plan.phrase_entries,
                    mode ==
                        BackupConflictMode::
                            Replace,
                    phrase_freq_path_);
        if (SUCCEEDED(restored)) {
            result.summary
                .phrase_freq_applied +=
                count;
            ++result
                .operations_succeeded;
        } else {
            result.summary
                .phrase_freq_failed +=
                count;
            fail(
                BackupRestoreStage::
                    PhraseFrequency,
                restored);
        }
    } else {
        for (const auto& [packed, words] : plan.phrase_entries) {
            const std::wstring code = UnpackWubiCode(packed);
            for (auto iterator = words.rbegin();
                 iterator != words.rend(); ++iterator) {
                result.effects_possible = true;
                const HRESULT error =
                    runtime_.PromoteUserPhraseFrequencyResult(
                        code, *iterator, phrase_freq_path_);
                if (SUCCEEDED(error)) {
                    ++result.summary.phrase_freq_applied;
                    ++result.operations_succeeded;
                } else {
                    ++result.summary.phrase_freq_failed;
                    fail(BackupRestoreStage::PhraseFrequency, error);
                }
            }
        }
    }

    if (result.operations_failed == 0) {
        if (plan.has_custom_primary_dictionary) {
            std::filesystem::path
                restored_path;
            const HRESULT write_custom =
                runtime_
                    .RestorePrimaryDictionaryResult(
                        plan
                            .custom_primary_dictionary
                            ->binary,
                        codec::AsByteSpan(
                            plan
                                .custom_primary_dictionary
                                ->data),
                        plan
                            .restored_custom_primary_path,
                        restored_path);
            if (FAILED(write_custom)) {
                fail(
                    BackupRestoreStage::CustomDictionary,
                    write_custom);
            } else {
                plan
                    .restored_custom_primary_path =
                    restored_path;
                plan.config
                    .primary_dict_path =
                    restored_path
                        .wstring();
                result.summary.custom_primary_dict_restored = true;
                result.effects_possible = true;
                ++result.operations_succeeded;
            }
        }
        if (result.operations_failed == 0 &&
            plan.config_changed) {
            const HRESULT config_result =
                SaveRestoredConfig(plan.config, runtime_.ExpectedDataConfigRevision().value_or(config_revision));
            if (SUCCEEDED(config_result)) {
                result.summary.config_restored = true;
                ++result.operations_succeeded;
            } else {
                fail(
                    BackupRestoreStage::Config,
                    config_result);
            }
        }
    }
    return finish();
}

} // namespace qiqi
