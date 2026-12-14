// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictruntime.h"
#include "ime/engine/dictdetail.h"
#include "common/platform/appcontainer.h"
#include "common/platform/datapath.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/log/logger.h"
#include "common/sync/sharedsnapshot.h"

#include <algorithm>
#include <tuple>
#include <utility>
#include <vector>

namespace qiqi {

using dictdetail::ComputeBoundedDictDiff;
using dictdetail::DecodeDictEntryDelta;
using dictdetail::DictDiffOp;
using dictdetail::EncodeDictEntryDelta;
using dictdetail::QueryFileSizeAndMtime;
using dictdetail::ReadDictEntriesFromFile;
using dictdetail::ReadDictEntriesFromFileResult;
using dictdetail::ReadSourceMeta;
using dictdetail::SerializeDictEntriesToUtf8;
using dictdetail::SourceMeta;
using dictdetail::WriteSourceMeta;

void DictionaryStore::SetUserDictPath(std::filesystem::path path) noexcept {
    if (user_dict_path_ != path) {
        user_dict_path_ = std::move(path);
        user_dict_sync_version_ = {};
        if (user_dict_sharing_) {
            ClearUserDictionaryEntries();
        }
    }
}

bool DictionaryStore::CheckAndPublishExternalUserDictChanges(const std::filesystem::path& dict_path) {
    if (dict_path.empty() || IsProcessAppContainer()) {
        return false;
    }
    const std::filesystem::path channel_dir = GetSyncChannelDirectoryForFile(dict_path);
    std::error_code ec;
    const bool present = std::filesystem::exists(dict_path, ec);
    if (ec) {
        std::ignore = log::CheckHResult(HRESULT_FROM_WIN32(ec.value()), "Dictionary sync::CheckSource");
        return false;
    }
    if (!present) {
        const bool has_snapshot_metadata = std::filesystem::exists(channel_dir / L"source.meta", ec);
        if (ec) {
            std::ignore = log::CheckHResult(HRESULT_FROM_WIN32(ec.value()), "Dictionary sync::CheckMetadata");
        } else if (has_snapshot_metadata && sync::Channel::ClearOrphanedFiles(dict_path) == S_OK) {
            user_dict_sync_version_ = {};
        }
        return false;
    }
    uint64_t cur_size = 0;
    uint64_t cur_mtime = 0;
    if (!QueryFileSizeAndMtime(dict_path, cur_size, cur_mtime)) {
        return false;
    }
    const sync::Source source{sync::DataType::Dictionary, kGuidSyncSourceDictionary};
    if (FAILED(sync::Channel::Create(channel_dir, source))) {
        return false;
    }
    const std::filesystem::path meta_path = channel_dir / L"source.meta";
    const std::filesystem::path snapshot_path = channel_dir / L"snapshot.txt";
    SourceMeta meta{};
    const bool had_meta = ReadSourceMeta(meta_path, meta) && std::filesystem::exists(snapshot_path, ec);
    if (had_meta && meta.size == cur_size && meta.mtime == cur_mtime) {
        return false;
    }

    std::map<uint32_t, std::vector<std::wstring>> new_entries;
    std::string raw_utf8;
    if (!ReadDictEntriesFromFile(dict_path, new_entries, &raw_utf8)) {
        return false;
    }
    const std::string normalized_utf8 = SerializeDictEntriesToUtf8(new_entries);
    const std::span<const uint8_t> norm_bytes = codec::AsByteSpan(normalized_utf8);
    const uint64_t cur_hash = codec::ComputeFnv1a64(norm_bytes);
    if (had_meta && meta.hash == cur_hash) {
        meta.size = cur_size;
        meta.mtime = cur_mtime;
        std::ignore = WriteSourceMeta(meta_path, meta);
        return false;
    }

    const sync::Channel channel(channel_dir, source);
    if (!had_meta) {
        std::ignore = WriteFileAtomicallyResult(snapshot_path, norm_bytes);
        std::filesystem::path user_qdict_path = dict_path;
        user_qdict_path.replace_extension(L".qdict");
        if (!std::filesystem::exists(user_qdict_path, ec)) {
            std::ignore = WubiMappedDict::CompileTextFileToQdict(dict_path, user_qdict_path);
        }
        const SourceMeta init_meta{cur_size, cur_mtime, cur_hash};
        std::ignore = WriteSourceMeta(meta_path, init_meta);
        return true;
    }

    const auto persist_external_snapshot = [&]() -> HRESULT {
        if (FAILED(WriteFileAtomicallyResult(snapshot_path, norm_bytes))) {
            return E_FAIL;
        }
        std::filesystem::path qdict_path = dict_path;
        qdict_path.replace_extension(L".qdict");
        if (WubiMappedDict::CompileTextFileToQdict(dict_path, qdict_path)) {
            WubiMappedDict::InvalidateProcessCacheForPath(dict_path);
        }
        const SourceMeta updated_meta{cur_size, cur_mtime, cur_hash};
        return WriteSourceMeta(meta_path, updated_meta);
    };

    std::map<uint32_t, std::vector<std::wstring>> old_entries;
    std::ignore = ReadDictEntriesFromFile(snapshot_path, old_entries);
    std::vector<DictDiffOp> diff_ops;
    if (ComputeBoundedDictDiff(old_entries, new_entries, diff_ops)) {
        sync::Batch batch;
        if (SUCCEEDED(channel.Read({}, batch))) {
            sync::Version ver = batch.version;
            bool all_ok = true;
            for (size_t i = 0; i < diff_ops.size(); ++i) {
                const auto& op = gsl::at(diff_ops, i);
                const bool is_last = (i + 1 == diff_ops.size());
                const std::vector<uint8_t> payload = EncodeDictEntryDelta(op.packed_code, op.word);
                sync::Version next_ver{};
                const HRESULT pub_hr = channel.Publish(
                    ver,
                    op.op,
                    payload,
                    [&]() -> HRESULT {
                        return is_last ? persist_external_snapshot() : S_OK;
                    },
                    next_ver);
                if (pub_hr != S_OK) {
                    all_ok = false;
                    break;
                }
                ver = next_ver;
            }
            if (all_ok) {
                QIQI_LOG_CAT_INFO(
                    log::Keyword::Sync,
                    "External dictionary modification synced incrementally ({} delta ops)",
                    diff_ops.size());
                return true;
            }
        }
    }

    // Large replacement or non-diffable external edit: update snapshot and force a new baseline for full reload.
    sync::Batch batch;
    if (SUCCEEDED(channel.Read({}, batch))) {
        sync::Version dummy{};
        std::ignore = channel.Publish(
            batch.version,
            sync::Operation::Add,
            {},
            [&]() -> HRESULT {
                if (FAILED(persist_external_snapshot())) {
                    return E_FAIL;
                }
                return S_FALSE; // Returning S_FALSE intentionally rotates the channel baseline GUID for full snapshot reload!
            },
            dummy);
        QIQI_LOG_CAT_INFO(
            log::Keyword::Sync,
            "External dictionary replacement detected; rotated baseline for full snapshot reload");
        return true;
    }
    return false;
}

void DictionaryStore::ClearUserDictionaryEntries() noexcept {
    dictionary_state_.ClearUserEntries();
}

HRESULT DictionaryStore::InitializeUserDictionarySharing(
    std::filesystem::path shared_directory,
    HRESULT shared_status,
    sync::InputBoundary boundary) {
    user_dict_sharing_ = true;
    if (IsProcessAppContainer()) {
        shared_user_dict_status_ = shared_status;
        if (shared_directory != shared_user_dict_directory_) {
            shared_user_dict_directory_ = std::move(shared_directory);
            shared_user_dict_rebind_pending_ = true;
        }
        if (FAILED(shared_status)) return shared_status;
        return SynchronizeUserDictionary(boundary);
    }
    return SynchronizeUserDictionary(sync::InputBoundary::NewInput);
}

HRESULT DictionaryStore::SynchronizeUserDictionary(sync::InputBoundary boundary) {
    if (boundary == sync::InputBoundary::Composing) {
        return S_FALSE;
    }
    const bool shared_reader = user_dict_sharing_ && IsProcessAppContainer();
    const std::filesystem::path dict_path =
        shared_reader ? std::filesystem::path{} : user_dict_path_;
    if (shared_reader) {
        if (std::exchange(shared_user_dict_rebind_pending_, false)) {
            user_dict_sync_version_ = {};
            ClearUserDictionaryEntries();
        }
        if (FAILED(shared_user_dict_status_) || shared_user_dict_directory_.empty()) return shared_user_dict_status_;
    }
    if (!shared_reader && dict_path.empty()) {
        return S_OK;
    }
    if (!shared_reader) std::ignore = CheckAndPublishExternalUserDictChanges(dict_path);
    const std::filesystem::path channel_dir = shared_reader ? shared_user_dict_directory_ :
        GetSyncChannelDirectoryForFile(dict_path);
    std::error_code ec;
    if (user_dict_sharing_ && !shared_reader) {
        const bool source_exists = std::filesystem::exists(dict_path, ec);
        if (ec) {
            const HRESULT error = HRESULT_FROM_WIN32(gsl::narrow_cast<DWORD>(ec.value()));
            std::ignore = log::CheckHResult(error, "SynchronizeUserDictionary::source");
            return error;
        }
        if (!source_exists) {
            ClearUserDictionaryEntries();
            std::erase_if(dictionary_state_.ActiveDictionaries(), [&dict_path](const auto& dictionary) {
                return dictionary && dictionary->SourcePath() == dict_path;
            });
        }
        const bool ready = source_exists && std::filesystem::exists(channel_dir / L"snapshot.txt", ec);
        if (ec || (source_exists && !ready)) {
            const HRESULT error = HRESULT_FROM_WIN32(ec ?
                gsl::narrow_cast<DWORD>(ec.value()) : ERROR_FILE_NOT_FOUND);
            std::ignore = log::CheckHResult(error, "SynchronizeUserDictionary::snapshot");
            return error;
        }
        if (!user_directory_publisher_) {
            return HRESULT_FROM_WIN32(ERROR_NOT_READY);
        }
        const HRESULT publish_hr = user_directory_publisher_(
            ready ? channel_dir : std::filesystem::path{});
        if (FAILED(publish_hr)) return publish_hr;
    }
    if (!std::filesystem::exists(channel_dir / L"journal.bin", ec)) {
        const HRESULT hr = ec ? HRESULT_FROM_WIN32(gsl::narrow_cast<DWORD>(ec.value())) :
            (shared_reader ? HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) : S_OK);
        std::ignore = log::CheckHResult(hr, "SynchronizeUserDictionary::journal");
        return hr;
    }
    const sync::Source source{sync::DataType::Dictionary, kGuidSyncSourceDictionary};
    const sync::Channel channel(channel_dir, source);
    const bool is_startup_sync = (user_dict_sync_version_.baseline == GUID_NULL);
    return channel.Synchronize(
        user_dict_sync_version_,
        boundary,
        [&]() -> HRESULT {
            std::map<uint32_t, std::vector<std::wstring>> loaded;
            const std::filesystem::path snapshot_path = channel_dir / L"snapshot.txt";
            const std::filesystem::path read_path =
                shared_reader || std::filesystem::exists(snapshot_path, ec) ? snapshot_path : dict_path;
            const HRESULT read_hr = ReadDictEntriesFromFileResult(read_path, loaded, nullptr, !shared_reader);
            if (FAILED(read_hr)) return read_hr;
            DictionaryState staged = dictionary_state_;
            staged.ClearUserEntries();
            for (const auto& [packed, words] : loaded) {
                const std::wstring code = UnpackWubiCode(packed);
                dict_import::ForEachUserDictionaryTokenInReplayOrder(
                    words,
                    [&](const std::wstring& word) {
                        staged.AddEntry(code, word);
                    });
            }
            if (!is_startup_sync && !shared_reader) {
                // Refresh any existing mapped view of `dict_path` in place when reloading after a remote change.
                WubiMappedDict::InvalidateProcessCacheForPath(dict_path);
                const std::wstring target_canon = std::filesystem::weakly_canonical(dict_path, ec).wstring();
                if (ec) {
                    QIQI_LOG_CAT_ERROR(log::Keyword::Dictionary,
                        "Dictionary sync: canonical path failed (error={})", ec.value());
                    return E_FAIL;
                }
                for (auto& m : staged.ActiveDictionaries()) {
                    if (!m || m->SourcePath().empty()) continue;
                    std::error_code m_ec;
                    const auto canonical = std::filesystem::weakly_canonical(m->SourcePath(), m_ec);
                    if (m_ec) {
                        QIQI_LOG_CAT_ERROR(log::Keyword::Dictionary,
                            "Dictionary sync: mapped canonical path failed (error={})", m_ec.value());
                        return E_FAIL;
                    }
                    if (canonical.wstring() == target_canon) {
                        auto refreshed = WubiMappedDict::LoadFromTextOrCache(dict_path);
                        if (!refreshed) return E_FAIL;
                        if (m == staged.PrimaryDictionary()) {
                            staged.PrimaryDictionary() = refreshed;
                        }
                        if (m == staged.ExtraDictionary()) {
                            staged.ExtraDictionary() = refreshed;
                        }
                        m = std::move(refreshed);
                    }
                }
            }
            SwapDictionaryState(staged);
            ++user_dict_snapshot_syncs_;
            return S_OK;
        },
        [&](std::span<const sync::Change> changes) -> HRESULT {
            // Reuse entry semantics without exposing a partially applied batch.
            DictionaryState staged = dictionary_state_;
            for (const auto& change : changes) {
                uint32_t packed = 0;
                std::wstring word;
                std::wstring new_word;
                if (!DecodeDictEntryDelta(change, packed, word, new_word)) {
                    return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                }
                const std::wstring code = UnpackWubiCode(packed);
                switch (change.operation) {
                    case sync::Operation::Add:
                        staged.AddEntry(code, word);
                        break;
                    case sync::Operation::Remove:
                        staged.RemoveEntry(code, word);
                        break;
                    case sync::Operation::Modify:
                        staged.ModifyEntry(code, word, new_word);
                        break;
                    default:
                        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                }
            }
            SwapDictionaryState(staged);
            user_dict_incremental_syncs_ += changes.size();
            return S_OK;
        });
}

bool DictionaryRuntime::SynchronizeCrossProcessChanges(sync::InputBoundary boundary) {
    if (boundary == sync::InputBoundary::Composing) {
        return false;
    }
    HRESULT primary_publish_hr = S_OK;
    if (primary_dict_publication_pending_ && !IsProcessAppContainer()) {
        primary_publish_hr = PublishPrimaryDictionarySnapshotResult();
        std::ignore = log::CheckHResult(
            primary_publish_hr,
            "Retry primary dictionary snapshot publication");
    }
    const HRESULT dict_hr = SynchronizeUserDictionary(boundary);
    const HRESULT freq_hr = dynamic_phrase_freq_ ? SynchronizePhraseFrequencies(boundary) : S_OK;
    const HRESULT primary_hr = SynchronizePrimaryDictionary(boundary);
    ReportDictionaryFailure(DictionaryFailureKind::PrimaryDictionaryPublish, primary_publish_hr);
    ReportDictionaryFailure(DictionaryFailureKind::UserDictionarySync, dict_hr);
    ReportDictionaryFailure(DictionaryFailureKind::PhraseFrequencySync, freq_hr);
    ReportDictionaryFailure(DictionaryFailureKind::PrimaryDictionarySync, primary_hr);
    for (auto& mapped : dictionary_state_.ActiveDictionaries()) {
        if (mapped && mapped->IsSourceModified()) {
            const std::filesystem::path src_path = mapped->SourcePath();
            WubiMappedDict::InvalidateProcessCacheForPath(src_path);
            const bool primary = mapped == dictionary_state_.PrimaryDictionary();
            auto reloaded = primary
                ? WubiMappedDict::ValidateAndLoadPrimaryDictionary(src_path).dictionary
                : WubiMappedDict::LoadFromTextOrCache(src_path);
            if (reloaded) {
                if (mapped == dictionary_state_.PrimaryDictionary()) {
                    dictionary_state_.PrimaryDictionary() = reloaded;
                }
                if (mapped == dictionary_state_.ExtraDictionary()) {
                    dictionary_state_.ExtraDictionary() = reloaded;
                }
                mapped = std::move(reloaded);
                if (primary && primary_dict_is_custom_ && !IsProcessAppContainer()) {
                    const HRESULT published = PublishPrimaryDictionarySnapshotResult();
                    std::ignore = log::CheckHResult(
                        published, "Synchronize primary dictionary snapshot");
                    ReportDictionaryFailure(
                        DictionaryFailureKind::PrimaryDictionaryPublish, published);
                }
            }
        }
    }
    return SUCCEEDED(primary_publish_hr) &&
        SUCCEEDED(dict_hr) &&
        SUCCEEDED(freq_hr) &&
        SUCCEEDED(primary_hr);
}

HRESULT DictionaryRuntime::SynchronizePrimaryDictionary(sync::InputBoundary boundary) {
    if (boundary == sync::InputBoundary::Composing) return S_FALSE;
    if (primary_dict_sync_directory_.empty()) {
        return S_OK;
    }
    constexpr SharedDictionaryKind kind =
        SharedDictionaryKind::SystemPrimaryDictionary;
    const sync::Source source = shared_snapshot::Source(kind);
    const sync::Channel channel(primary_dict_sync_directory_, source);
    const auto reload = [&]() -> HRESULT {
        std::vector<uint8_t> bytes;
        const HRESULT read = shared_snapshot::ReadSnapshot(
            kind, primary_dict_sync_directory_, bytes);
        if (FAILED(read)) return read;
        auto reloaded =
            WubiMappedDict::LoadFromBinaryBuffer(std::move(bytes));
        if (!reloaded || !reloaded->IsValid()) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        const auto previous = dictionary_state_.PrimaryDictionary();
        const auto previous_extra = dictionary_state_.ExtraDictionary();
        if (!AttachMappedDictionary(reloaded)) return E_FAIL;
        std::erase(dictionary_state_.ActiveDictionaries(), previous);
        std::erase(dictionary_state_.ActiveDictionaries(), previous_extra);
        dictionary_state_.PrimaryDictionary() = std::move(reloaded);
        dictionary_state_.ExtraDictionary().reset();
        primary_dict_is_custom_ = true;
        return S_OK;
    };
    return channel.Synchronize(
        primary_dict_sync_version_,
        boundary,
        reload,
        [reload](std::span<const sync::Change>) -> HRESULT { return reload(); });
}

} // namespace qiqi
