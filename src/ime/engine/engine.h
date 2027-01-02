// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "common/storage/dictimports.h"
#include "common/log/metric.h"
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <filesystem>
#include <optional>
#include <cstdint>
#include <utility>

#include "common/sync/changesync.h"
#include "common/config/cfgtypes.h"
#include "ime/engine/dict.h"
#include "ime/engine/dictruntime.h"
#include "ime/engine/inputsession.h"
#include "ime/fsm/fsm.h"

namespace qiqi {

class ConversionIndex;
class CharacterSetIndex;
class CandidateQuery;
class PinyinIndex;

enum class KeyActionType {
    PassThrough,   // Not handled by IME, let target application handle it
    UpdateState,   // Composition / candidate state updated
    Commit,        // Commit text (and optionally start a new composition)
    Cancel         // Cancel current composition and clear state
};

struct KeyProcessResult {
    KeyActionType action = KeyActionType::PassThrough;
    std::wstring committed_text;
    std::wstring composition_text;
    std::wstring promoted_code;
    std::wstring promoted_word;
    std::vector<std::wstring> page_candidates;
    std::vector<std::wstring> all_candidates;
    std::vector<std::wstring> all_display_candidates;
    size_t page_size = 5;
    size_t selected_index = 0; // Index within page_candidates
    size_t current_page = 0;
    size_t total_pages = 0;
    bool empty_4code_warning = false;
    bool dup_4code_warning = false;
    bool trigger_key_sound = false;
    uint64_t metric_parent_operation_id = 0;
    GUID metric_activity_id = GUID_NULL;
    bool direct_insert_only = false;
    bool pinyin_lookup = false;
};

class WubiEngine {
public:
    static constexpr size_t kMaxCodeLength = DictionaryRuntime::kMaxCodeLength;
    static constexpr size_t kDefaultPageSize = InputSession::kDefaultPageSize;

    WubiEngine() noexcept = default;

    // Built-in dictionary is pre-compiled into constexpr kSortedBuiltinWubi86Dict (.rdata); kept as no-op for API compatibility.
    void LoadBuiltinDictionary() noexcept {}

    // Load additional UTF-8 table file (format: code word1 word2 ...)
    bool LoadDictionaryFile(const std::filesystem::path& file_path) {
        return dictionary_.LoadDictionaryFile(file_path);
    }
    // Attach an already-validated memory-mapped dictionary instance.
    bool AttachMappedDictionary(std::shared_ptr<const WubiMappedDict> mapped) {
        return dictionary_.AttachMappedDictionary(std::move(mapped));
    }
    // Load configured primary (bundled or custom) and optional extra dictionaries, with safe fallback on custom load failure.
    PrimaryDictLoadSummary LoadConfiguredPrimaryDictionaries(
        const QiQiConfig& config,
        const std::filesystem::path& module_dir,
        bool retain_existing_on_custom_failure = false,
        const std::filesystem::path& shared_primary_sync_directory = {}) {
        return dictionary_.LoadConfiguredPrimaryDictionaries(
            config, module_dir, retain_existing_on_custom_failure, shared_primary_sync_directory);
    }
    // Load additional dictionary from an in-memory .qdict binary buffer.
    bool LoadDictionaryFromBinaryBuffer(std::vector<uint8_t> qdict_bytes) {
        return dictionary_.LoadDictionaryFromBinaryBuffer(std::move(qdict_bytes));
    }
    void ClearExternalDictionaries() noexcept {
        dictionary_.ClearExternalDictionaries();
    }

    // Add, remove, or modify an entry in the mutable user dictionary overlay.
    void AddEntry(std::wstring_view code, std::wstring_view word) { dictionary_.AddEntry(code, word); }
    bool RemoveEntry(std::wstring_view code, std::wstring_view word) {
        return dictionary_.RemoveEntry(code, word);
    }
    bool ModifyEntry(std::wstring_view code, std::wstring_view old_word, std::wstring_view new_word) {
        return dictionary_.ModifyEntry(code, old_word, new_word);
    }
    void PinEntry(std::wstring_view code, std::wstring_view word) { dictionary_.PinEntry(code, word); }
    bool UnpinEntry(std::wstring_view code, std::wstring_view word) {
        return dictionary_.UnpinEntry(code, word);
    }
    void BlockEntry(std::wstring_view code, std::wstring_view word) { dictionary_.BlockEntry(code, word); }
    bool UnblockEntry(std::wstring_view code, std::wstring_view word) {
        return dictionary_.UnblockEntry(code, word);
    }

    // Find the longest Wubi 86 code registered for a single character/word across active dictionaries.
    std::wstring LookupCharacterCode(std::wstring_view ch) const {
        return dictionary_.LookupCharacterCode(ch);
    }

    // Compute the 4-letter Wubi 86 phrase code (2+2 for 2 chars, 1+1+2 for 3 chars, 1+1+1+last for >=4 chars).
    std::wstring EncodePhraseWubi86(std::wstring_view phrase) const {
        return dictionary_.EncodePhraseWubi86(phrase);
    }

    // Configure or query the active user dictionary path used for cross-process synchronization.
    void SetUserDictPath(std::filesystem::path path) noexcept {
        dictionary_.SetUserDictPath(std::move(path));
    }
    void SetConfiguredUserDictPath(std::filesystem::path path, std::wstring selection) noexcept {
        dictionary_.SetConfiguredUserDictPath(std::move(path), std::move(selection));
    }
    const std::filesystem::path& UserDictPath() const noexcept { return dictionary_.UserDictPath(); }
    HRESULT InitializeUserDictionarySharing(std::filesystem::path directory, HRESULT status = S_OK);
    const std::filesystem::path& SharedUserDictionaryDirectory() const noexcept {
        return dictionary_.SharedUserDictionaryDirectory();
    }
    void SetUserDirectoryPublisher(DictionaryStore::DirectoryPublisher publisher) noexcept {
        dictionary_.SetUserDirectoryPublisher(publisher);
    }
    void SetPrimaryDirectoryPublisher(DictionaryStore::DirectoryPublisher publisher) noexcept {
        dictionary_.SetPrimaryDirectoryPublisher(publisher);
    }

    // Controlled user dictionary mutations (publish entry-level deltas and coordinate cross-process writes).
    bool AddUserPhrase(std::wstring_view phrase, const std::filesystem::path& user_dict_path = {});
    HRESULT QueueUserPhrase(std::wstring_view phrase) {
        return dictionary_.QueueUserPhrase(phrase, DataPersistenceTrace());
    }
    bool AddUserEntry(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT AddUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool RemoveUserEntry(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT RemoveUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool ModifyUserEntry(
        std::wstring_view code,
        std::wstring_view old_word,
        std::wstring_view new_word,
        const std::filesystem::path& user_dict_path = {});
    bool ReplaceUserEntry(
        std::wstring_view old_code,
        std::wstring_view old_word,
        std::wstring_view new_code,
        std::wstring_view new_word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT ReplaceUserEntryResult(
        std::wstring_view old_code, std::wstring_view old_word,
        std::wstring_view new_code, std::wstring_view new_word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT ImportUserEntriesResult(
        const dict_import::WordMap& entries, std::wstring_view file_name,
        dict_import::ImportSummary& summary, const std::filesystem::path& user_dict_path = {});
    HRESULT ReadImportSourcesResult(dict_import::State& state) const;
    HRESULT RenameImportSourceResult(std::wstring_view id, std::wstring_view name);
    HRESULT ForgetImportSourceResult(std::wstring_view id);
    HRESULT RestoreUserDictionaryResult(
        const dict_import::WordMap& entries,
        const dict_import::State& imports,
        bool replace_existing = false);
    bool PinUserEntry(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT PinUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool UnpinUserEntry(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT UnpinUserEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool BlockSystemEntry(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT BlockSystemEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool UnblockSystemEntry(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    HRESULT UnblockSystemEntryResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});
    bool DeleteOrBlockUserOrSystemEntry(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& user_dict_path = {});

    // Persist and restore dynamic phrase frequency promotions (binary QPF1 or legacy UTF-8 text).
    void SetPhraseFreqPath(std::filesystem::path path) noexcept {
        dictionary_.SetPhraseFreqPath(std::move(path));
    }
    const std::filesystem::path& PhraseFreqPath() const noexcept { return dictionary_.PhraseFreqPath(); }
    bool LoadPhraseFrequencies(const std::filesystem::path& file_path);
    HRESULT LoadPhraseFrequenciesResult(const std::filesystem::path& file_path) {
        return dictionary_.LoadPhraseFrequenciesResult(file_path);
    }
    bool SavePhraseFrequencies(const std::filesystem::path& file_path) const;
    HRESULT SetDictionaryFailureObserver(
        std::shared_ptr<DictionaryFailureObserver> observer) noexcept {
        return dictionary_.SetDictionaryFailureObserver(std::move(observer));
    }
    HRESULT ScheduleDataPersistenceDrain() const noexcept {
        return dictionary_.ScheduleDataPersistenceDrain();
    }
    HRESULT FlushDataPersistence(
        DWORD timeout_ms = INFINITE) const noexcept {
        return dictionary_
            .FlushDataPersistence(
                timeout_ms);
    }
    size_t PendingDataMutations()
        const noexcept {
        return dictionary_
            .PendingDataMutations();
    }
    HRESULT SetDataPersistencePausedForTest(
        bool paused) noexcept {
        return dictionary_
            .SetDataPersistencePausedForTest(
                paused);
    }
    void SetDataBrokerWriter(data::MutationWriter writer,
        DictionaryStore::DataWritePolicy policy = DictionaryStore::DataWritePolicy::Batch) noexcept {
        dictionary_.SetDataBrokerWriter(writer, policy);
    }
    bool PromoteUserPhraseFrequency(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& file_path = {});
    HRESULT PromoteUserPhraseFrequencyResult(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& file_path = {});
    bool RemovePhraseFrequency(
        std::wstring_view code,
        std::wstring_view word,
        const std::filesystem::path& file_path = {});
    HRESULT RemovePhraseFrequencyResult(
        std::wstring_view code, std::wstring_view word,
        const std::filesystem::path& file_path = {});
    HRESULT ClearPhraseFrequenciesResult(const std::filesystem::path& file_path = {});
    const DictionaryState::Entries& UserDictionaryEntries() const noexcept {
        return dictionary_.UserDictionaryEntries();
    }
    const DictionaryState::Entries& PinnedEntries() const noexcept {
        return dictionary_.PinnedEntries();
    }
    const DictionaryState::Entries& BlockedEntries() const noexcept {
        return dictionary_.BlockedEntries();
    }
    const DictionaryState::Entries& PromotedPhrases() const noexcept {
        return dictionary_.PromotedPhrases();
    }

    // Synchronize cross-process dictionary and phrase-frequency changes at a safe input boundary.
    HRESULT SynchronizeUserDictionary(sync::InputBoundary boundary);
    HRESULT SynchronizeUserDictionary() {
        return SynchronizeUserDictionary(IsComposing() ? sync::InputBoundary::Composing : sync::InputBoundary::NewInput);
    }
    HRESULT SynchronizePhraseFrequencies(sync::InputBoundary boundary);
    HRESULT PublishPrimaryDictionarySnapshotResult();
    HRESULT SynchronizePrimaryDictionary(sync::InputBoundary boundary);
    HRESULT SynchronizePhraseFrequencies() {
        return SynchronizePhraseFrequencies(
            IsComposing() ? sync::InputBoundary::Composing : sync::InputBoundary::NewInput);
    }
    bool SynchronizeCrossProcessChanges(sync::InputBoundary boundary);
    bool SynchronizeCrossProcessChanges() {
        return SynchronizeCrossProcessChanges(
            IsComposing() ? sync::InputBoundary::Composing : sync::InputBoundary::NewInput);
    }
    uint64_t UserDictIncrementalSyncCount() const noexcept {
        return dictionary_.UserDictIncrementalSyncCount();
    }
    uint64_t UserDictSnapshotSyncCount() const noexcept {
        return dictionary_.UserDictSnapshotSyncCount();
    }
    uint64_t PhraseFreqIncrementalSyncCount() const noexcept {
        return dictionary_.PhraseFreqIncrementalSyncCount();
    }
    uint64_t PhraseFreqSnapshotSyncCount() const noexcept {
        return dictionary_.PhraseFreqSnapshotSyncCount();
    }
    sync::Version UserDictSyncVersion() const noexcept { return dictionary_.UserDictSyncVersion(); }
    sync::Version PhraseFreqSyncVersion() const noexcept { return dictionary_.PhraseFreqSyncVersion(); }

    // Mode & configuration management
    HRESULT ApplyConfig(const QiQiConfig& cfg);
    bool FullCodeIndexAvailable() const noexcept {
        return full_code_index_ != nullptr;
    }
    void SetMetricContext(
        uint64_t service_id) noexcept {
        metric_service_id_ = service_id;
    }
    void SetMetricOperation(
        uint64_t parent_operation_id,
        GUID activity_id) noexcept {
        metric_parent_operation_id_ =
            parent_operation_id;
        metric_activity_id_ = activity_id;
    }
    uint64_t MetricOperationId() const noexcept {
        return metric_parent_operation_id_;
    }
    GUID MetricActivityId() const noexcept {
        return metric_activity_id_;
    }
    bool IsChineseMode() const noexcept { return session_.IsChineseMode(); }
    void SetChineseMode(bool enabled) noexcept;
    void ToggleChineseMode() noexcept;
    bool IsFullWidthMode() const noexcept { return session_.IsFullWidthMode(); }
    void SetFullWidthMode(bool enabled) noexcept { session_.SetFullWidthMode(enabled); }
    void ToggleFullWidthMode() noexcept { session_.ToggleFullWidthMode(); }
    bool IsChinesePunctuation() const noexcept { return session_.IsChinesePunctuation(); }
    void SetChinesePunctuation(bool enabled) noexcept {
        session_.SetChinesePunctuation(enabled);
    }
    void ToggleChinesePunctuation() noexcept { session_.ToggleChinesePunctuation(); }
    void SetPageSize(size_t page_size) noexcept;
    bool AutoCommit4Code() const noexcept { return auto_commit_4code_; }
    void SetAutoCommit4Code(bool enabled) noexcept { auto_commit_4code_ = enabled; }
    bool PushCommit5th() const noexcept { return push_commit_5th_; }
    void SetPushCommit5th(bool enabled) noexcept { push_commit_5th_ = enabled; }
    bool SemicolonQuoteQuickSelect() const noexcept { return semicolon_quote_quick_select_; }
    void SetSemicolonQuoteQuickSelect(bool enabled) noexcept { semicolon_quote_quick_select_ = enabled; }
    void SetPhraseCharSelection(bool enabled) noexcept { phrase_char_selection_ = enabled; }
    bool ShowCodeHint() const noexcept { return show_code_hint_; }
    void SetShowCodeHint(bool enabled) noexcept { show_code_hint_ = enabled; }
    bool ShowPinyinHint() const noexcept { return show_pinyin_hint_; }
    HRESULT RefreshCandidateDisplay(
        KeyProcessResult& update) noexcept;
    bool EnableCodeCompletion() const noexcept { return enable_code_completion_; }
    void SetEnableCodeCompletion(bool enabled) noexcept { enable_code_completion_ = enabled; }
    // Returns a new candidate snapshot when the filters change during Wubi composition.
    HRESULT SetCandidateFilters(bool single_character, bool full_code_practice,
                                KeyProcessResult& update, const std::filesystem::path& index_path = {});
    HRESULT SetCharacterSetFilter(
        CharacterSetFilter filter,
        KeyProcessResult& update,
        const std::filesystem::path& index_path = {});
    bool CharacterSetIndexAvailable() const noexcept {
        return character_set_index_ != nullptr;
    }
    void SetCandidateQueryBudgetForTest(
        CandidateQueryBudgetSettings settings) noexcept {
        candidate_query_budget_ = settings;
    }
    KeyProcessResult SetSingleCharacterMode(bool enabled) {
        return RefreshCandidateSettings(
            enabled,
            session_.FullCodePractice(),
            session_.OutputMode(),
            session_.CharacterSet());
    }
    HRESULT SetOutputConversion(OutputConversion mode, KeyProcessResult& update,
                                const std::filesystem::path& index_path = {});
    bool EnableZTempEnglish() const noexcept { return enable_z_temp_english_; }
    void SetEnableZTempEnglish(bool enabled) noexcept { enable_z_temp_english_ = enabled; }
    // Applied by the text service; non-input tools do not need to load the index.
    HRESULT SetPinyinFeatures(
        bool enable_z_lookup,
        bool show_pinyin_hint,
        const std::filesystem::path& index_path = {}) noexcept;
    HRESULT SetZPinyinLookup(
        bool enabled,
        const std::filesystem::path& index_path = {}) noexcept;
    HRESULT SetShowPinyinHint(
        bool enabled,
        const std::filesystem::path& index_path = {}) noexcept;
    bool DynamicPhraseFreq() const noexcept { return dictionary_.DynamicPhraseFreq(); }
    void SetDynamicPhraseFreq(bool enabled) noexcept { dictionary_.SetDynamicPhraseFreq(enabled); }
    bool IsTempEnglishMode() const noexcept { return session_.IsTempEnglishMode(); }
    bool IsPinyinLookupMode() const noexcept { return session_.IsPinyinLookupMode(); }
    bool BeepOnEmpty4Code() const noexcept { return beep_on_empty_4code_; }
    void SetBeepOnEmpty4Code(bool enabled) noexcept { beep_on_empty_4code_ = enabled; }
    bool BeepOnDup4Code() const noexcept { return beep_on_dup_4code_; }
    void SetBeepOnDup4Code(bool enabled) noexcept { beep_on_dup_4code_ = enabled; }
    bool ClearOnEmpty4Code() const noexcept { return clear_on_empty_4code_; }
    void SetClearOnEmpty4Code(bool enabled) noexcept { clear_on_empty_4code_ = enabled; }
    bool EnableKeySound() const noexcept { return enable_key_sound_; }
    void SetEnableKeySound(bool enabled) noexcept { enable_key_sound_ = enabled; }
    bool UpDownPageTurn() const noexcept { return up_down_page_turn_; }
    void SetUpDownPageTurn(bool enabled) noexcept { up_down_page_turn_ = enabled; }
    void SetSpaceEnterMode(WubiSpaceEnterMode mode) noexcept { space_enter_mode_ = mode; }

    // State queries
    EngineState State() const noexcept { return session_.State(); }
    bool IsComposing() const noexcept { return session_.IsComposing(); }
    const std::wstring& RawCode() const noexcept { return session_.RawCode(); }
    const std::vector<std::wstring>& AllCandidates() const noexcept {
        return session_.AllCandidates();
    }
    const std::vector<std::wstring>& AllDisplayCandidates() const noexcept {
        return session_.AllDisplayCandidates();
    }
    const std::vector<CandidateIdentity>&
    AllCandidateIdentities() const noexcept {
        return session_.AllCandidateIdentities();
    }
    const CandidateQueryStats&
    LastCandidateStats() const noexcept {
        return session_.CandidateStats();
    }
    const CandidateQueryStats&
    LastQueryStats() const noexcept {
        return last_query_stats_;
    }
    std::vector<std::wstring> CurrentPageCandidates() const;
    size_t SelectedInPage() const noexcept { return session_.SelectedInPage(); }
    size_t CurrentPage() const noexcept { return session_.CurrentPage(); }
    size_t TotalPages() const noexcept;
    size_t PageSize() const noexcept { return session_.PageSize(); }

    // Reset composition state
    void Reset() noexcept;

    // Test whether a virtual key would be eaten by the engine in its current state
    bool ShouldEatKey(
        uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on = false) const noexcept;

    // Predict a target switch without mutating the current composition.
    bool ShouldEatKeyAfterReset(
        uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on = false) const noexcept;

    // Process a key press and return the state transition
    KeyProcessResult ProcessKey(
        uint32_t vk, bool shift_down = false, bool ctrl_down = false, bool alt_down = false,
        bool caps_lock_on = false, bool allow_learn = true, bool defer_phrase_promotion = false);

    // Commit a candidate on the current page without interpreting a keyboard event.
    KeyProcessResult CommitCandidate(
        size_t index_in_page, bool allow_learn = true, bool defer_phrase_promotion = false);

    KeyProcessResult CommitExactComposition();

    // Select a global candidate index without committing the composition.
    KeyProcessResult SelectCandidate(size_t global_index);

    // Apply a deferred phrase promotion after host edit session access is confirmed.
    void ApplyDeferredPhrasePromotion(const KeyProcessResult& result, bool allow_learn = true);

    // Input lookup with optional completion and wildcards (exact full codes only in practice).
    std::vector<std::wstring> LookupCandidates(
        std::wstring_view code, std::vector<std::wstring>* out_display_labels = nullptr) const;
    std::vector<std::wstring> LookupOutputCandidates(std::wstring_view code) const;
    std::vector<std::wstring> LookupExact(std::wstring_view code) const;
    const auto& MappedDictionaries() const noexcept {
        return dictionary_.MappedDictionaries();
    }
    void SetSharedPrimaryDictionaryDirectory(std::filesystem::path directory) noexcept {
        dictionary_.SetSharedPrimaryDictionaryDirectory(std::move(directory));
    }
    bool HasModifiedPrimaryDictionary()
        const noexcept {
        return dictionary_
            .HasModifiedPrimaryDictionary();
    }
    size_t MappedDictionaryCount() const noexcept {
        return dictionary_.MappedDictionaryCount();
    }
    bool HasModifiedMappedDictionary() const noexcept { return dictionary_.HasModifiedMappedDictionary(); }

private:
    struct KeyInputContext {
        uint32_t vk = 0;
        bool shift_down = false;
        bool caps_lock_on = false;
        bool allow_learn = true;
        bool defer_phrase_promotion = false;
        std::wstring_view phrase_character;
    };
    struct KeyDispatch {
        TransitionRule rule;
        std::wstring_view phrase_character;
    };
    struct TransitionOutcome {
        EngineState next_state;
        KeyProcessResult result;
    };
    using ActionHandler = TransitionOutcome (WubiEngine::*)(const KeyInputContext&);

    template <typename Operation>
    KeyProcessResult ExecuteTransition(Operation operation);
    KeyDispatch EvaluateKeyTransition(
        EngineState state, uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on) const noexcept;
    void PromotePhraseForCode(std::wstring_view code, std::wstring_view word);
    trace::Context
        DataPersistenceTrace() const
        noexcept;
    std::optional<size_t> PageCandidateOffset(size_t index_in_page) const noexcept;
    const std::wstring& OriginalCandidateAt(size_t offset) const noexcept;
    const CandidateIdentity& CandidateIdentityAt(
        size_t offset) const noexcept;
    std::wstring OriginalCandidateCodeAt(
        size_t offset) const;
    const std::wstring* CurrentSelectedCandidate() const noexcept;
    std::wstring CurrentSelectedCandidateOrRaw() const;
    std::wstring_view SelectedPhraseCharacter(bool last) const noexcept;
    std::wstring_view ResolveChinesePunctuation(uint32_t vk, bool shift_down) noexcept;
    void ClearCompositionData() noexcept;
    void AppendCodeAndRefresh(uint32_t vk);
    void UpdateTempEnglishCandidates();
    void UpdatePinyinCandidates();
    TransitionOutcome CommitAndClear(
        std::wstring committed_text, std::wstring promoted_code = {}, std::wstring promoted_word = {});
    TransitionOutcome ResolveCandidateCommit(
        size_t index_in_page, bool allow_learn = true, bool defer_phrase_promotion = false);
    TransitionOutcome CommitCandidateOrRaw(
        std::optional<size_t> offset, bool allow_learn, bool defer_phrase_promotion);
    void RefreshCandidates();
    CandidateQuery MakeCandidateQuery() const noexcept;
    static metrics::Mode
    CandidateMetricMode(
        CandidateQueryKind kind) noexcept;
    static metrics::Work CandidateMetricWork(
        const CandidateQueryStats& stats) noexcept;
    void RecordCandidateQueryMetrics(
        metrics::Scope& metric,
        const CandidateQueryStats& stats) const noexcept;
    KeyProcessResult RefreshCandidateSettings(
        bool single_character,
        bool full_code_practice,
        OutputConversion mode,
        CharacterSetFilter character_set);
    std::wstring ConvertOutput(std::wstring_view text) const;
    std::vector<std::wstring> LookupInputExact(
        uint32_t packed_code,
        CandidateQueryStats* stats = nullptr) const;
    KeyProcessResult MakeCurrentStateResult(KeyActionType action, std::wstring committed = L"") const;

    // Table-driven Command handlers corresponding 1:1 to TransitionOp
    TransitionOutcome HandlePassThrough(const KeyInputContext& ctx) noexcept;
    TransitionOutcome HandleAppendCode(const KeyInputContext& ctx);
    TransitionOutcome HandleAppend4thCode(const KeyInputContext& ctx);
    TransitionOutcome HandlePushCommitAndRestart(const KeyInputContext& ctx);
    TransitionOutcome HandlePopCode(const KeyInputContext& ctx);
    TransitionOutcome HandleCancelComposition(const KeyInputContext& ctx) noexcept;
    TransitionOutcome HandleCommitSelected(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitRawCode(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitDigitIndex(const KeyInputContext& ctx);
    TransitionOutcome HandleSelectPrevCandidate(const KeyInputContext& ctx);
    TransitionOutcome HandleSelectNextCandidate(const KeyInputContext& ctx);
    TransitionOutcome HandleTurnPagePrev(const KeyInputContext& ctx);
    TransitionOutcome HandleTurnPageNext(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitPunctOnly(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitSelectedAndPunct(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitSelectedAndUpper(const KeyInputContext& ctx);
    TransitionOutcome HandleStartTempEnglish(const KeyInputContext& ctx);
    TransitionOutcome HandleAppendTempEnglish(const KeyInputContext& ctx);
    TransitionOutcome HandlePopTempEnglish(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitTempEnglish(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitFullWidth(const KeyInputContext& ctx);
    TransitionOutcome HandlePinDigitCandidate(const KeyInputContext& ctx);
    TransitionOutcome HandleDeleteOrBlockCandidate(const KeyInputContext& ctx);
    TransitionOutcome HandleCommitPhraseCharacter(const KeyInputContext& ctx);
    TransitionOutcome HandleStartPinyinLookup(const KeyInputContext& ctx);
    TransitionOutcome HandleAppendPinyinLetter(const KeyInputContext& ctx);
    TransitionOutcome HandlePopPinyinLetter(const KeyInputContext& ctx);

    DictionaryRuntime dictionary_;
    InputSession session_;
    bool auto_commit_4code_ = true;
    bool push_commit_5th_ = true;
    bool semicolon_quote_quick_select_ = true;
    bool phrase_char_selection_ = false;
    bool show_code_hint_ = true;
    bool show_pinyin_hint_ = false;
    bool enable_code_completion_ = true;
    std::shared_ptr<const FullCodeIndex> full_code_index_;
    std::shared_ptr<const ConversionIndex> conversion_index_;
    std::shared_ptr<const CharacterSetIndex> character_set_index_;
    CandidateQueryBudgetSettings candidate_query_budget_{};
    bool enable_z_temp_english_ = true;
    bool enable_z_pinyin_lookup_ = false;
    std::shared_ptr<const PinyinIndex> pinyin_index_;
    bool beep_on_empty_4code_ = true;
    bool beep_on_dup_4code_ = false;
    bool clear_on_empty_4code_ = false;
    bool enable_key_sound_ = false;
    bool up_down_page_turn_ = false;
    WubiSpaceEnterMode space_enter_mode_ = WubiSpaceEnterMode::SpaceSelectEnterCode;
    uint64_t metric_service_id_ = 0;
    uint64_t metric_parent_operation_id_ = 0;
    GUID metric_activity_id_ = GUID_NULL;
    mutable CandidateQueryStats
        last_query_stats_;
};

} // namespace qiqi
