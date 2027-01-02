// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ime/engine/dictstate.h"
#include "common/sync/changesync.h"
#include "common/storage/dictimports.h"
#include "common/storage/datawire.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace qiqi {

class DataPersistenceWorker;

enum class DictionaryFailureKind {
    Persistence,
    UserDictionarySync,
    PhraseFrequencySync,
    PrimaryDictionarySync,
    PrimaryDictionaryPublish,
    UserDictionaryEdit,
};

struct DictionaryFailure {
    DictionaryFailureKind kind;
    HRESULT result;
};

struct UserPhraseWriteCompletion {
    HRESULT result = E_UNEXPECTED;
    uint32_t packed_code = 0;
    std::wstring word;
    bool notify_config = false;
};

class DictionaryFailureObserver {
public:
    virtual ~DictionaryFailureObserver() noexcept = default;
    virtual void OnDictionaryFailure(DictionaryFailure failure) noexcept = 0;
    virtual void OnUserPhraseWriteCompleted(UserPhraseWriteCompletion) noexcept {}
};

class DictionaryStore {
public:
    using DirectoryPublisher = HRESULT (*)(const std::filesystem::path&);

    void SetUserDictPath(std::filesystem::path path) noexcept;
    void SetConfiguredUserDictPath(std::filesystem::path path, std::wstring selection) noexcept {
        SetUserDictPath(std::move(path));
        user_dictionary_selection_ = std::move(selection);
    }
    const std::filesystem::path& UserDictPath() const noexcept { return user_dict_path_; }
    HRESULT InitializeUserDictionarySharing(
        std::filesystem::path shared_directory = {},
        HRESULT shared_status = S_OK,
        sync::InputBoundary boundary = sync::InputBoundary::NewInput);
    const std::filesystem::path& SharedUserDictionaryDirectory() const noexcept { return shared_user_dict_directory_; }
    HRESULT SynchronizeUserDictionary(sync::InputBoundary boundary);
    uint64_t UserDictIncrementalSyncCount() const noexcept { return user_dict_incremental_syncs_; }
    uint64_t UserDictSnapshotSyncCount() const noexcept { return user_dict_snapshot_syncs_; }
    sync::Version UserDictSyncVersion() const noexcept { return user_dict_sync_version_; }

    void AddEntry(std::wstring_view code, std::wstring_view word);
    bool RemoveEntry(std::wstring_view code, std::wstring_view word);
    bool ModifyEntry(std::wstring_view code, std::wstring_view old_word, std::wstring_view new_word);
    void PinEntry(std::wstring_view code, std::wstring_view word);
    bool UnpinEntry(std::wstring_view code, std::wstring_view word);
    void BlockEntry(std::wstring_view code, std::wstring_view word);
    bool UnblockEntry(std::wstring_view code, std::wstring_view word);

    bool AddUserEntry(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT AddUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool RemoveUserEntry(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT RemoveUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool ModifyUserEntry(
        std::wstring_view code, std::wstring_view old_word, std::wstring_view new_word,
        const std::filesystem::path& user_dict_path = {});
    bool ReplaceUserEntry(
        std::wstring_view old_code, std::wstring_view old_word,
        std::wstring_view new_code, std::wstring_view new_word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT ReplaceUserEntryResult(
        std::wstring_view old_code, std::wstring_view old_word,
        std::wstring_view new_code, std::wstring_view new_word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT ImportUserEntriesResult(
        const dict_import::WordMap& entries, std::wstring_view file_name,
        dict_import::ImportSummary& summary,
        const std::filesystem::path& user_dict_path = {});
    HRESULT ReadImportSourcesResult(dict_import::State& state) const;
    HRESULT RenameImportSourceResult(std::wstring_view id, std::wstring_view name);
    HRESULT ForgetImportSourceResult(std::wstring_view id);
    HRESULT PreviewImportSourceRemovalResult(std::wstring_view id, dict_import::RemovalPlan& plan) const;
    HRESULT RemoveImportSourceEntriesResult(std::wstring_view id, std::string_view expected_revision);
    HRESULT RestoreUserDictionaryResult(
        const dict_import::WordMap& entries,
        const dict_import::State& imports,
        bool replace_existing = false);
    bool PinUserEntry(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT PinUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool UnpinUserEntry(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT UnpinUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool BlockSystemEntry(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT BlockSystemEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool UnblockSystemEntry(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT UnblockSystemEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool DeleteOrBlockUserOrSystemEntry(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT DeleteOrBlockUserOrSystemEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});

    void SetPhraseFreqPath(std::filesystem::path path) noexcept;
    const std::filesystem::path& PhraseFreqPath() const noexcept { return phrase_freq_path_; }
    bool LoadPhraseFrequencies(const std::filesystem::path& file_path);
    HRESULT LoadPhraseFrequenciesResult(const std::filesystem::path& file_path);
    bool SavePhraseFrequencies(const std::filesystem::path& file_path) const;
    HRESULT SetDictionaryFailureObserver(
        std::shared_ptr<DictionaryFailureObserver> observer) noexcept;
    HRESULT ScheduleDataPersistenceDrain() const noexcept;
    HRESULT FlushDataPersistence(
        DWORD timeout_ms = INFINITE) const noexcept;
    size_t PendingDataMutations() const noexcept;
    HRESULT SetDataPersistencePausedForTest(
        bool paused) noexcept;
    HRESULT QueueDataMutationForBroker(
        data::Mutation mutation,
        const trace::Context&
            persistence_trace) noexcept;
    bool PinUserEntryForInput(
        std::wstring_view code,
        std::wstring_view word,
        const trace::Context&
            persistence_trace);
    bool DeleteOrBlockUserOrSystemEntryForInput(
        std::wstring_view code,
        std::wstring_view word,
        const trace::Context&
            persistence_trace);
    enum class DataWritePolicy { Batch, SingleAttempt, DisabledByPreference };
    void SetDataBrokerWriter(data::MutationWriter writer, DataWritePolicy policy = DataWritePolicy::Batch) noexcept {
        data_writer_ = writer;
        data_write_policy_ = policy;
    }
    bool DataBrokerEnabled() const noexcept {
        return data_writer_ != nullptr;
    }
    void ExpectDataConfigRevision(uint64_t revision) noexcept { data_config_revision_ = revision; }
    std::optional<uint64_t> ExpectedDataConfigRevision() const noexcept { return data_config_revision_; }
    bool PromoteUserPhraseFrequency(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& file_path = {});
    HRESULT PromoteUserPhraseFrequencyResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& file_path = {});
    bool RemovePhraseFrequency(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& file_path = {});
    HRESULT RemovePhraseFrequencyResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& file_path = {});
    HRESULT ClearPhraseFrequenciesResult(const std::filesystem::path& file_path = {});
    HRESULT SynchronizePhraseFrequencies(sync::InputBoundary boundary);
    HRESULT ApplyPhraseFrequencyMutationsLocal(
        const std::filesystem::path& file_path,
        std::span<const data::Mutation> mutations) noexcept;
    HRESULT RestorePhraseFrequenciesResult(
        const dict_import::WordMap& entries,
        bool replace_existing,
        const std::filesystem::path&
            file_path = {});
    HRESULT RestorePrimaryDictionaryResult(
        bool binary,
        std::span<const uint8_t> bytes,
        const std::filesystem::path&
            fallback_path,
        std::filesystem::path&
            restored_path);
    uint64_t PhraseFreqIncrementalSyncCount() const noexcept {
        return phrase_freq_incremental_syncs_;
    }
    uint64_t PhraseFreqSnapshotSyncCount() const noexcept {
        return phrase_freq_snapshot_syncs_;
    }
    sync::Version PhraseFreqSyncVersion() const noexcept { return phrase_freq_sync_version_; }

    const DictionaryState::Entries& UserDictionaryEntries() const noexcept {
        return dictionary_state_.UserEntries();
    }
    const DictionaryState::Entries& PinnedEntries() const noexcept {
        return dictionary_state_.PinnedEntries();
    }
    const DictionaryState::Entries& BlockedEntries() const noexcept {
        return dictionary_state_.BlockedEntries();
    }
    const DictionaryState::Entries& PromotedPhrases() const noexcept {
        return dictionary_state_.PromotedPhrases();
    }
    const std::shared_ptr<const WubiMappedDict>& PrimaryDictionary() const noexcept {
        return dictionary_state_.PrimaryDictionary();
    }
    const std::shared_ptr<const WubiMappedDict>& ExtraDictionary() const noexcept {
        return dictionary_state_.ExtraDictionary();
    }
    const DictionaryState& State() const noexcept { return dictionary_state_; }
    void SetUserDirectoryPublisher(DirectoryPublisher publisher) noexcept {
        user_directory_publisher_ = publisher;
    }

protected:
    DictionaryStore() noexcept = default;
    ~DictionaryStore() noexcept;
    DictionaryStore(
        const DictionaryStore&) =
        delete;
    DictionaryStore& operator=(
        const DictionaryStore&) =
        delete;
    DictionaryStore(
        DictionaryStore&&) =
        default;
    DictionaryStore& operator=(
        DictionaryStore&&) =
        default;

    HRESULT QueuePhraseFrequencyPromotion(
        const std::filesystem::path& target_path,
        uint32_t packed_code,
        std::wstring_view word,
        const trace::Context&
            persistence_trace) noexcept;
    HRESULT QueueUserDictionaryMutation(data::Mutation mutation, const trace::Context& persistence_trace,
        bool report_phrase_completion) noexcept;
    HRESULT ApplyPhraseFrequencyBrokerMutation(
        const std::filesystem::path&
            target_path,
        const data::Mutation&
            mutation) noexcept;
    HRESULT ApplyDataMutations(
        std::span<const data::Mutation> mutations, data::Result& result,
        const trace::Context& trace) noexcept;
    HRESULT ApplyDataMutations(
        std::span<const data::Mutation> mutations, const trace::Context& trace) noexcept {
        data::Result result;
        return ApplyDataMutations(mutations, result, trace);
    }

    bool IsEntryRemoved(uint32_t packed_code, std::wstring_view word) const;
    void ClearUserDictionaryEntries() noexcept;
    void SwapDictionaryState(DictionaryState& other) noexcept;
    bool CheckAndPublishExternalUserDictChanges(const std::filesystem::path& dict_path);
    void ReportDictionaryFailure(DictionaryFailureKind kind, HRESULT result) const noexcept;
    template <typename FileMutator, typename MemoryMutator>
    HRESULT MutateUserDictionaryEntry(
        std::wstring_view code,
        std::wstring_view word,
        std::wstring_view new_word,
        sync::Operation op,
        const std::filesystem::path& user_dict_path,
        FileMutator mutate_file,
        MemoryMutator mutate_memory,
        bool reset_baseline = false,
        bool require_original = false,
        uint32_t replacement_code = 0);
    HRESULT MutateUserDictionaryDocument(
        const std::filesystem::path& path,
        sync::Operation operation,
        std::span<const uint8_t> payload,
        bool reset_baseline,
        const std::function<HRESULT(dict_import::WordMap&, dict_import::State&)>& mutate,
        bool* effects_possible = nullptr);

    DictionaryState dictionary_state_;
    std::filesystem::path user_dict_path_;
    std::wstring user_dictionary_selection_;
    std::filesystem::path shared_user_dict_directory_;
    bool user_dict_sharing_ = false;
    bool shared_user_dict_rebind_pending_ = false;
    HRESULT shared_user_dict_status_ = S_OK;
    std::filesystem::path phrase_freq_path_;
    sync::Version user_dict_sync_version_{};
    sync::Version phrase_freq_sync_version_{};
    sync::Version primary_dict_sync_version_{};
    uint64_t user_dict_incremental_syncs_ = 0;
    uint64_t user_dict_snapshot_syncs_ = 0;
    uint64_t phrase_freq_incremental_syncs_ = 0;
    uint64_t phrase_freq_snapshot_syncs_ = 0;
    std::filesystem::path primary_dict_sync_directory_;
    bool primary_dict_is_custom_ = false;
    bool primary_dict_publication_pending_ = false;
    uint64_t primary_dict_published_hash_ = 0;
    DirectoryPublisher user_directory_publisher_ = nullptr;
    DirectoryPublisher primary_directory_publisher_ = nullptr;
    mutable std::shared_ptr<DataPersistenceWorker>
        data_persistence_;
    std::shared_ptr<DictionaryFailureObserver> dictionary_failure_observer_;
    data::MutationWriter data_writer_ = nullptr;
    DataWritePolicy data_write_policy_ = DataWritePolicy::Batch;
    std::optional<uint64_t> data_config_revision_;
};

} // namespace qiqi
