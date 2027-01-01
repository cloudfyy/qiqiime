// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictruntime.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/dictmap.h"
#include "common/platform/appcontainer.h"
#include "common/platform/datapath.h"
#include "common/platform/fileutil.h"
#include "common/support/comobj.h"
#include "common/support/threadpool.h"
#include "common/support/guids.h"
#include "common/log/logger.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <limits>
#include <mutex>
#include <new>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace qiqi {

using dictdetail::DecodeDictEntryDelta;
using dictdetail::DecodePhraseFreqSnapshot;
using dictdetail::EncodeDictEntryDelta;
using dictdetail::EncodePhraseFreqSnapshot;
using dictdetail::EraseWordFromCodeMap;
using dictdetail::FilterMultiCharacterPhrasesOnly;
using dictdetail::kMaxSyncPublishAttempts;
using dictdetail::PromotePhraseInMap;
using dictdetail::SplitUtf16Codepoints;

void DictionaryStore::SetPhraseFreqPath(std::filesystem::path path) noexcept {
    if (phrase_freq_path_ != path) {
        phrase_freq_path_ = std::move(path);
        phrase_freq_sync_version_ = {};
    }
}

namespace {

std::optional<sync::Version>
PhraseFrequencyVersionFromResult(
    const data::Result& result) noexcept {
    if (result
                .phrase_frequency_baseline ==
            GUID_NULL ||
        result
                .phrase_frequency_sequence ==
            0) {
        return std::nullopt;
    }
    return sync::Version{
        result
            .phrase_frequency_baseline,
        result
            .phrase_frequency_sequence};
}

void RestorePhraseFrequenciesInMap(
    dict_import::WordMap& target,
    const dict_import::WordMap& incoming,
    bool replace_existing) {
    if (replace_existing) {
        target = incoming;
        return;
    }
    for (const auto& [packed, words] :
         incoming) {
        for (auto iterator =
                 words.rbegin();
             iterator != words.rend();
             ++iterator) {
            PromotePhraseInMap(
                target,
                packed,
                *iterator);
        }
    }
}

HRESULT WritePhraseFreqSnapshot(const std::filesystem::path& path,
    const std::map<uint32_t, std::vector<std::wstring>>& entries) {
    try {
        const auto bytes = EncodePhraseFreqSnapshot(entries);
        const HRESULT written = WriteFileAtomicallyResult(path, bytes);
        if (FAILED(written)) return written;
        const auto directory = GetSyncChannelDirectoryForFile(path);
        const HRESULT created = sync::Channel::Create(directory,
            {sync::DataType::PhraseFrequency, kGuidSyncSourcePhraseFrequency});
        if (FAILED(created)) return created;
        return WriteFileAtomicallyResult(directory / L"snapshot.qfreq", bytes);
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(E_OUTOFMEMORY, "WritePhraseFreqSnapshot");
        return E_OUTOFMEMORY;
    }
}

struct PendingDataMutation {
    std::filesystem::path path;
    uint32_t packed_code = 0;
    std::wstring word;
    sync::Operation operation =
        sync::Operation::Reorder;
    data::MutationWriter writer = nullptr;
    std::optional<data::Mutation>
        data_mutation;
    trace::Context
        persistence_trace;
    DictionaryStore::DataWritePolicy policy = DictionaryStore::DataWritePolicy::Batch;
    std::optional<std::wstring> user_dictionary_selection;

    DictionaryFailureKind FailureKind() const noexcept {
        return data_mutation && data_mutation->kind == data::Kind::UserDictionary
            ? DictionaryFailureKind::UserDictionaryEdit : DictionaryFailureKind::Persistence;
    }
};

HRESULT LoadPhraseFrequencySnapshot(
    const std::filesystem::path& path,
    const std::filesystem::path& channel_directory,
    std::map<uint32_t,
             std::vector<std::wstring>>& entries) {
    std::string raw;
    HRESULT read =
        ReadFileToUtf8StringResult(
            path, raw);
    if (read ==
        HRESULT_FROM_WIN32(
            ERROR_FILE_NOT_FOUND)) {
        read =
            ReadFileToUtf8StringResult(
                channel_directory /
                    L"snapshot.qfreq",
                raw);
    }
    if (read ==
            HRESULT_FROM_WIN32(
                ERROR_FILE_NOT_FOUND) ||
        read ==
            HRESULT_FROM_WIN32(
                ERROR_PATH_NOT_FOUND)) {
        entries.clear();
        return S_OK;
    }
    if (FAILED(read)) {
        return read;
    }
    entries.clear();
    if (!DecodePhraseFreqSnapshot(
            codec::AsByteSpan(raw),
            entries)) {
        if (raw.starts_with("QPF1")) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA);
        }
        WubiMappedDict::
            ParseTextDictEntries(
                Utf8ToWide(
                    StripUtf8Bom(raw)),
                entries);
        FilterMultiCharacterPhrasesOnly(
            entries);
        if (!raw.empty() &&
            entries.empty()) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA);
        }
    }
    return S_OK;
}

template <typename Mutate>
HRESULT PublishPhraseFrequencyUpdate(
    const std::filesystem::path& path,
    bool load_existing,
    std::span<
        const sync::Publication>
        publications,
    Mutate mutate,
    sync::Version* committed_output)
    noexcept {
    try {
        if (path.empty()) {
            return E_INVALIDARG;
        }
        const auto channel_directory =
            GetSyncChannelDirectoryForFile(
                path);
        const sync::Source source{
            sync::DataType::PhraseFrequency,
            kGuidSyncSourcePhraseFrequency};
        const sync::Channel channel(
            channel_directory, source);
        HRESULT last_error =
            HRESULT_FROM_WIN32(
                ERROR_RETRY);
        for (int attempt = 0;
             attempt <
             kMaxSyncPublishAttempts;
             ++attempt) {
            const HRESULT created =
                sync::Channel::Create(
                    channel_directory,
                    source);
            if (FAILED(created)) {
                last_error = created;
                if (created !=
                        HRESULT_FROM_WIN32(
                            ERROR_LOCK_VIOLATION) &&
                    created !=
                        HRESULT_FROM_WIN32(
                            ERROR_REVISION_MISMATCH)) {
                    break;
                }
                ::SwitchToThread();
                continue;
            }
            sync::Batch current;
            const HRESULT read =
                channel.Read({}, current);
            if (FAILED(read)) {
                last_error = read;
                break;
            }
            dict_import::WordMap staged;
            if (load_existing) {
                const HRESULT loaded =
                    LoadPhraseFrequencySnapshot(
                        path,
                        channel_directory,
                        staged);
                if (FAILED(loaded)) {
                    last_error =
                        loaded;
                    break;
                }
            }
            const HRESULT mutated =
                mutate(staged);
            if (FAILED(mutated)) {
                last_error = mutated;
                break;
            }
            const auto snapshot =
                EncodePhraseFreqSnapshot(
                    staged);
            const auto write_source =
                [&]() -> HRESULT {
                    const HRESULT
                        source_written =
                        WriteFileAtomicallyResult(
                            path,
                            snapshot);
                    if (FAILED(
                            source_written)) {
                        return source_written;
                    }
                    return WriteFileAtomicallyResult(
                        channel_directory /
                            L"snapshot.qfreq",
                        snapshot);
                };
            sync::Version committed;
            const HRESULT published =
                publications.empty()
                    ? channel
                          .PublishSnapshot(
                              current.version,
                              write_source,
                              committed)
                    : channel
                          .PublishBatch(
                              current.version,
                              publications,
                              write_source,
                              committed);
            if (published == S_OK) {
                if (committed_output) {
                    *committed_output =
                        committed;
                }
                return S_OK;
            }
            last_error = published;
            if (published !=
                    HRESULT_FROM_WIN32(
                        ERROR_LOCK_VIOLATION) &&
                published !=
                    HRESULT_FROM_WIN32(
                        ERROR_REVISION_MISMATCH)) {
                break;
            }
            ::SwitchToThread();
        }
        return last_error;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        return E_UNEXPECTED;
    }
}

HRESULT PersistPhraseFrequencyBatch(
    std::span<const
              PendingDataMutation>
        batch,
    sync::Version* committed_output) noexcept {
    if (batch.empty()) {
        return S_OK;
    }
    try {
        const auto& path =
            batch.front().path;
        Expects(
            std::ranges::all_of(
                batch,
                [&path](
                    const auto& promotion) {
                    return promotion.path ==
                        path;
                }));
        std::vector<
            std::vector<uint8_t>>
            payloads;
        payloads.reserve(batch.size());
        for (const auto& promotion :
             batch) {
            payloads.push_back(
                EncodeDictEntryDelta(
                    promotion.packed_code,
                    promotion.word));
        }
        std::vector<sync::Publication>
            publications;
        publications.reserve(
            batch.size());
        for (size_t index = 0;
             index < payloads.size();
             ++index) {
            publications.push_back({
                gsl::at(batch, index)
                    .operation,
                gsl::at(
                    payloads,
                    index),
            });
        }
        return PublishPhraseFrequencyUpdate(
            path,
            true,
            publications,
            [&](dict_import::WordMap&
                    staged) {
                for (const auto&
                         promotion :
                     batch) {
                    if (promotion
                            .operation ==
                        sync::Operation::
                            Remove) {
                        if (!EraseWordFromCodeMap(
                                staged,
                                promotion
                                    .packed_code,
                                promotion
                                    .word)) {
                            return HRESULT_FROM_WIN32(
                                ERROR_NOT_FOUND);
                        }
                    } else {
                        PromotePhraseInMap(
                            staged,
                            promotion
                                .packed_code,
                            promotion.word);
                    }
                }
                return S_OK;
            },
            committed_output);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_UNEXPECTED;
    }
}

HRESULT RestorePhraseFrequencySnapshot(
    const std::filesystem::path& path,
    const dict_import::WordMap& incoming,
    bool replace_existing,
    sync::Version&
        committed_output) noexcept {
    return PublishPhraseFrequencyUpdate(
        path,
        !replace_existing,
        {},
        [&](dict_import::WordMap&
                staged) {
            RestorePhraseFrequenciesInMap(
                staged,
                incoming,
                replace_existing);
            return S_OK;
        },
        &committed_output);
}

} // namespace

class DataPersistenceWorker final
    : public std::enable_shared_from_this<
          DataPersistenceWorker> {
    using DataWritePolicy = DictionaryStore::DataWritePolicy;

public:
    explicit DataPersistenceWorker(
        std::shared_ptr<DictionaryFailureObserver> observer) noexcept
        : failure_observer_(std::move(observer)) {}

    void SetFailureObserver(
        std::shared_ptr<DictionaryFailureObserver> observer) {
        std::lock_guard lock(mutex_);
        failure_observer_ = std::move(observer);
    }

    HRESULT Enqueue(
        const std::filesystem::path& path,
        uint32_t packed_code,
        std::wstring_view word,
        data::MutationWriter writer,
        const trace::Context& persistence_trace,
        DataWritePolicy policy) noexcept {
        try {
            {
                std::lock_guard lock(mutex_);
                pending_.push_back({
                    path,
                    packed_code,
                    std::wstring(word),
                    sync::Operation::Reorder,
                    writer,
                    std::nullopt,
                    persistence_trace,
                    policy,
                });
            }
            return Start(false, false);
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_UNEXPECTED;
        }
    }

    HRESULT Enqueue(
        data::Mutation mutation,
        data::MutationWriter writer,
        const trace::Context& persistence_trace,
        DataWritePolicy policy,
        std::optional<std::wstring> user_dictionary_selection)
        noexcept {
        try {
            {
                std::lock_guard lock(mutex_);
                pending_.push_back({
                    {},
                    0,
                    {},
                    sync::Operation::
                        Reorder,
                    writer,
                    std::move(mutation),
                    persistence_trace,
                    policy,
                    std::move(user_dictionary_selection),
                });
            }
            return Start(false, false);
        } catch (const std::bad_alloc&) {
            NotifyEditFailure(E_OUTOFMEMORY);
            return E_OUTOFMEMORY;
        } catch (const std::system_error& error) {
            const HRESULT result = SystemErrorToHResult(error);
            NotifyEditFailure(result);
            return result;
        }
    }

    HRESULT SetPaused(bool paused) noexcept {
        try {
            {
                std::lock_guard lock(mutex_);
                paused_ = paused;
            }
            return paused
                ? S_OK
                : Start(true, false);
        } catch (
            const std::system_error&
                error) {
            const HRESULT result =
                SystemErrorToHResult(
                    error);
            std::ignore =
                log::CheckHResult(
                    result,
                    "DataPersistenceWorker::SetPaused");
            return result;
        } catch (
            const std::bad_alloc&) {
            std::ignore =
                log::CheckHResult(
                    E_OUTOFMEMORY,
                    "DataPersistenceWorker::SetPaused");
            return E_OUTOFMEMORY;
        } catch (...) {
            std::ignore =
                log::CheckHResult(
                    E_UNEXPECTED,
                    "DataPersistenceWorker::SetPaused");
            return E_UNEXPECTED;
        }
    }

    size_t Pending() const noexcept {
        try {
            std::lock_guard lock(mutex_);
            return pending_.size();
        } catch (
            const std::system_error&
                error) {
            std::ignore =
                log::CheckHResult(
                    SystemErrorToHResult(
                        error),
                    "DataPersistenceWorker::Pending");
        } catch (...) {
            std::ignore =
                log::CheckHResult(
                    E_UNEXPECTED,
                    "DataPersistenceWorker::Pending");
        }
        return (
            std::numeric_limits<
                size_t>::max)();
    }

    HRESULT ScheduleDrain() noexcept {
        return Start(true, false);
    }

    HRESULT Flush(DWORD timeout_ms) noexcept {
        try {
            const HRESULT started =
                Start(true, true);
            if (FAILED(started)) {
                Run();
            }

            std::unique_lock lock(mutex_);
            const auto complete = [&]() {
                return !running_;
            };
            if (timeout_ms == INFINITE) {
                completed_.wait(
                    lock, complete);
            } else if (!completed_.wait_for(
                           lock,
                           std::chrono::
                               milliseconds(
                                   timeout_ms),
                           complete)) {
                return HRESULT_FROM_WIN32(
                    ERROR_TIMEOUT);
            }
            if (!running_) {
                return last_error_;
            }
            return last_error_ != S_OK
                ? last_error_
                : HRESULT_FROM_WIN32(
                      ERROR_RETRY);
        } catch (
            const std::system_error&
                error) {
            const HRESULT result =
                SystemErrorToHResult(
                    error);
            std::ignore =
                log::CheckHResult(
                    result,
                    "DataPersistenceWorker::Flush");
            return result;
        } catch (
            const std::bad_alloc&) {
            std::ignore =
                log::CheckHResult(
                    E_OUTOFMEMORY,
                    "DataPersistenceWorker::Flush");
            return E_OUTOFMEMORY;
        } catch (...) {
            std::ignore =
                log::CheckHResult(
                    E_UNEXPECTED,
                    "DataPersistenceWorker::Flush");
            return E_UNEXPECTED;
        }
    }

    std::optional<sync::Version>
    TakeCommittedVersion() noexcept {
        try {
            std::lock_guard lock(mutex_);
            return std::exchange(
                committed_version_,
                std::nullopt);
        } catch (
            const std::system_error&
                error) {
            std::ignore =
                log::CheckHResult(
                    SystemErrorToHResult(
                        error),
                    "DataPersistenceWorker::TakeCommittedVersion");
        } catch (...) {
            std::ignore =
                log::CheckHResult(
                    E_UNEXPECTED,
                    "DataPersistenceWorker::TakeCommittedVersion");
        }
        return std::nullopt;
    }

private:
    void NotifyEditFailure(HRESULT result) noexcept {
        std::shared_ptr<DictionaryFailureObserver> observer;
        try {
            const std::lock_guard lock(mutex_);
            observer = failure_observer_;
        } catch (const std::system_error& error) {
            std::ignore = log::CheckHResult(
                SystemErrorToHResult(error), "DataPersistenceWorker::EditFailureObserver");
        }
        std::ignore = log::CheckHResult(result, "DataPersistenceWorker::EnqueueEdit");
        if (observer) {
            observer->OnDictionaryFailure({DictionaryFailureKind::UserDictionaryEdit, result});
        }
    }

    HRESULT Start(
        bool ignore_pause,
        bool keep_running_on_submit_failure)
        noexcept {
        try {
            bool submit = false;
            {
                std::lock_guard lock(mutex_);
                if (running_ ||
                    pending_.empty() ||
                    (paused_ &&
                     !ignore_pause)) {
                    return S_OK;
                }
                running_ = true;
                submit = true;
            }
            Expects(submit);
            const HRESULT submitted =
                SubmitModuleCallback(
                    [self =
                         shared_from_this()]()
                        noexcept {
                        self->Run();
                    });
            if (FAILED(submitted)) {
                if (keep_running_on_submit_failure) {
                    std::lock_guard lock(mutex_);
                    last_error_ = submitted;
                } else {
                    FailWorker(submitted);
                }
            }
            std::ignore =
                log::CheckHResult(
                    submitted,
                    "DataPersistenceWorker::Submit");
            return submitted;
        } catch (
            const std::system_error&
                error) {
            const HRESULT result =
                SystemErrorToHResult(
                    error);
            FailWorker(result);
            return result;
        } catch (
            const std::bad_alloc&) {
            FailWorker(
                E_OUTOFMEMORY);
            return E_OUTOFMEMORY;
        } catch (...) {
            FailWorker(
                E_UNEXPECTED);
            return E_UNEXPECTED;
        }
    }

    void Run() noexcept {
        HRESULT first_failure = S_OK;
        try {
            for (;;) {
                std::vector<
                    PendingDataMutation>
                    batch;
                {
                    std::lock_guard
                        lock(mutex_);
                    if (pending_.empty()) {
                        last_error_ = first_failure;
                        running_ = false;
                        completed_.notify_all();
                        return;
                    }
                    const auto& first = pending_.front();
                    const size_t limit = first.policy == DataWritePolicy::SingleAttempt ? 1 : sync::Channel::kMaxRecords;
                    batch.reserve(
                        std::min(
                            pending_.size(),
                            limit));
                    auto promotion =
                        pending_.begin();
                    const bool batch_phrase = !first.data_mutation || first.data_mutation->kind == data::Kind::PhraseFrequency;
                    while (promotion !=
                               pending_.end() &&
                           batch.size() < limit &&
                           promotion->path ==
                               first.path) {
                        if (promotion->writer != first.writer || promotion->policy != first.policy) {
                            break;
                        }
                        if (!batch_phrase &&
                            !batch.empty()) {
                            break;
                        }
                        const bool current_phrase =
                            !promotion
                                 ->data_mutation ||
                            promotion
                                    ->data_mutation
                                    ->kind ==
                                data::Kind::
                                    PhraseFrequency;
                        if (batch_phrase !=
                            current_phrase) {
                            break;
                        }
                        batch.push_back(
                            *promotion++);
                    }
                }

                HRESULT persisted =
                    S_OK;
                if (batch.front()
                        .writer) {
                    data::Request request;
                    request.user_dictionary_selection = batch.front().user_dictionary_selection;
                    auto& mutations = request.mutations;
                    mutations.reserve(
                        batch.size());
                    for (const auto&
                             promotion :
                         batch) {
                        mutations.push_back(
                            promotion
                                    .data_mutation
                                ? *promotion
                                       .data_mutation
                                : data::Mutation{
                                      .kind =
                                          data::
                                              Kind::
                                                  PhraseFrequency,
                                      .operation =
                                          data::
                                              Operation::
                                                  Reorder,
                                      .packed_code =
                                          promotion
                                              .packed_code,
                                      .word =
                                          promotion
                                              .word,
                                  });
                    }
                    data::Result
                        data_result;
                    persisted =
                        batch.front().writer(
                            request,
                            data_result,
                            trace::
                                NormalizeContext(
                                    batch.front()
                                        .persistence_trace));
                    if (persisted == S_OK) {
                        if (const auto version =
                                PhraseFrequencyVersionFromResult(
                                    data_result)) {
                            std::lock_guard
                                lock(mutex_);
                            committed_version_ =
                                *version;
                        }
                    }
                } else {
                    sync::Version
                        committed;
                    persisted =
                        PersistPhraseFrequencyBatch(
                            batch,
                            &committed);
                    if (persisted ==
                        S_OK) {
                        std::lock_guard
                            lock(mutex_);
                        committed_version_ =
                            committed;
                    }
                }
                if (FAILED(persisted)) {
                    std::ignore = log::CheckHResult(
                        persisted, "DataPersistenceWorker::Persist");
                    const bool wrong_dictionary = persisted == data::kUserDictionarySelectionChanged &&
                        batch.front().FailureKind() == DictionaryFailureKind::UserDictionaryEdit;
                    if (!wrong_dictionary && batch.front().policy != DataWritePolicy::SingleAttempt) {
                        FailWorker(persisted);
                        return;
                    }
                    // Do not replay an edit for a different dictionary or a request with an uncertain receipt.
                    if (first_failure == S_OK) first_failure = persisted;
                }
                std::shared_ptr<DictionaryFailureObserver> observer;
                {
                    const std::lock_guard lock(mutex_);
                    for (size_t index = 0;
                         index <
                         batch.size();
                         ++index) {
                        pending_.pop_front();
                    }
                    if (FAILED(persisted)) observer = failure_observer_;
                }
                if (observer) {
                    observer->OnDictionaryFailure({batch.front().FailureKind(), persisted});
                }
            }
        } catch (const std::bad_alloc&) {
            FailWorker(
                E_OUTOFMEMORY);
        } catch (...) {
            FailWorker(
                E_UNEXPECTED);
        }
    }

    void FailWorker(HRESULT error) noexcept {
        std::shared_ptr<DictionaryFailureObserver> observer;
        DictionaryFailureKind kind = DictionaryFailureKind::Persistence;
        try {
            std::lock_guard lock(mutex_);
            last_error_ = error;
            running_ = false;
            observer = failure_observer_;
            if (!pending_.empty()) kind = pending_.front().FailureKind();
            completed_.notify_all();
        } catch (
            const std::system_error&
                lock_error) {
            std::ignore =
                log::CheckHResult(
                    SystemErrorToHResult(
                        lock_error),
                    "DataPersistenceWorker::FailWorker");
        } catch (...) {
            std::ignore =
                log::CheckHResult(
                    E_UNEXPECTED,
                    "DataPersistenceWorker::FailWorker");
        }
        std::ignore =
            log::CheckHResult(
                error,
                "DataPersistenceWorker::Worker");
        if (observer) {
            observer->OnDictionaryFailure({kind, error});
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable
        completed_;
    std::deque<
        PendingDataMutation>
        pending_;
    HRESULT last_error_ = S_OK;
    bool running_ = false;
    bool paused_ = false;
    std::optional<sync::Version>
        committed_version_;
    std::shared_ptr<DictionaryFailureObserver> failure_observer_;
};

DictionaryStore::~DictionaryStore() noexcept {
    std::ignore =
        log::CheckHResult(
            ScheduleDataPersistenceDrain(),
            "DictionaryStore::ScheduleDataPersistenceDrain");
}

HRESULT DictionaryStore::ScheduleDataPersistenceDrain() const noexcept {
    return data_persistence_ ? data_persistence_->ScheduleDrain() : S_OK;
}

HRESULT DictionaryStore::SetDictionaryFailureObserver(
    std::shared_ptr<DictionaryFailureObserver> observer) noexcept {
    try {
        if (data_persistence_) {
            data_persistence_->SetFailureObserver(observer);
        }
        dictionary_failure_observer_ = std::move(observer);
        return S_OK;
    } catch (const std::system_error& error) {
        const HRESULT result = SystemErrorToHResult(error);
        std::ignore = log::CheckHResult(
            result, "DictionaryStore::SetDictionaryFailureObserver");
        return result;
    }
}

void DictionaryStore::ReportDictionaryFailure(
    DictionaryFailureKind kind, HRESULT result) const noexcept {
    if (SUCCEEDED(result)) return;
    std::ignore = log::CheckHResult(result, "DictionaryStore::Operation");
    if (dictionary_failure_observer_) {
        dictionary_failure_observer_->OnDictionaryFailure({kind, result});
    }
}

HRESULT DictionaryStore::QueuePhraseFrequencyPromotion(
    const std::filesystem::path& target_path,
    uint32_t packed_code,
    std::wstring_view word,
    const trace::Context&
        persistence_trace) noexcept {
    try {
        if (!data_persistence_) {
            data_persistence_ =
                std::make_shared<
                    DataPersistenceWorker>(dictionary_failure_observer_);
        }
        return data_persistence_
            ->Enqueue(
                target_path,
                packed_code,
                word,
                data_writer_,
                persistence_trace,
                data_write_policy_);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_UNEXPECTED;
    }
}

HRESULT DictionaryStore::
    QueueDataMutationForBroker(
        data::Mutation mutation,
        const trace::Context&
            persistence_trace) noexcept {
    if (!DataBrokerEnabled()) {
        return E_ACCESSDENIED;
    }
    try {
        auto selection = mutation.kind == data::Kind::UserDictionary
            ? std::optional{user_dictionary_selection_} : std::nullopt;
        if (!data_persistence_) {
            data_persistence_ =
                std::make_shared<
                    DataPersistenceWorker>(dictionary_failure_observer_);
        }
        return data_persistence_
            ->Enqueue(
                std::move(mutation),
                data_writer_,
                persistence_trace,
                data_write_policy_,
                std::move(selection));
    } catch (const std::bad_alloc&) {
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit, E_OUTOFMEMORY);
        return E_OUTOFMEMORY;
    } catch (const std::system_error& error) {
        const HRESULT result = SystemErrorToHResult(error);
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit, result);
        return result;
    }
}

HRESULT DictionaryStore::ApplyDataMutations(
    std::span<const data::Mutation> mutations, data::Result& result,
    const trace::Context& trace) const noexcept {
    if (!data_writer_) {
        std::ignore = log::CheckHResult(E_ACCESSDENIED, "DictionaryStore::MissingDataWriter");
        return E_ACCESSDENIED;
    }
    try {
        data::Request request;
        request.mutations.assign(mutations.begin(), mutations.end());
        if (!mutations.empty() && mutations.front().kind == data::Kind::UserDictionary) {
            request.user_dictionary_selection = user_dictionary_selection_;
        }
        return data_writer_(request, result, trace);
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(E_OUTOFMEMORY, "DictionaryStore::ApplyDataMutations");
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        constexpr HRESULT failure = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        std::ignore = log::CheckHResult(failure, "DictionaryStore::ApplyDataMutations");
        return failure;
    }
}

HRESULT DictionaryStore::
    ApplyPhraseFrequencyBrokerMutation(
        const std::filesystem::path&
            target_path,
        const data::Mutation&
            mutation) noexcept {
    if (target_path.empty()) {
        return E_INVALIDARG;
    }
    data::Result data_result;
    const HRESULT applied =
        ApplyDataMutations(
            std::span(
                &mutation, 1),
            data_result,
            trace::CreateContext());
    if (FAILED(applied)) {
        return applied;
    }
    SetPhraseFreqPath(
        target_path);
    if (const auto version =
            PhraseFrequencyVersionFromResult(
                data_result)) {
        phrase_freq_sync_version_ =
            *version;
    } else {
        phrase_freq_sync_version_ =
            {};
    }
    return S_OK;
}

HRESULT DictionaryStore::
    FlushDataPersistence(
        DWORD timeout_ms) const noexcept {
    if (!data_persistence_) {
        return S_OK;
    }
    const HRESULT flushed =
        data_persistence_
            ->Flush(timeout_ms);
    if (const auto committed =
            data_persistence_
                ->TakeCommittedVersion()) {
        phrase_freq_sync_version_ =
            *committed;
    }
    return flushed;
}

size_t DictionaryStore::
    PendingDataMutations()
        const noexcept {
    return data_persistence_
        ? data_persistence_
              ->Pending()
        : 0;
}

HRESULT DictionaryStore::
    SetDataPersistencePausedForTest(
        bool paused) noexcept {
    try {
        if (!data_persistence_) {
            data_persistence_ =
                std::make_shared<
                    DataPersistenceWorker>(dictionary_failure_observer_);
        }
        return data_persistence_
            ->SetPaused(paused);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_UNEXPECTED;
    }
}

HRESULT DictionaryStore::
    ApplyPhraseFrequencyMutationsLocal(
        const std::filesystem::path&
            file_path,
        std::span<const data::Mutation>
            mutations) noexcept {
    if (file_path.empty() ||
        mutations.empty()) {
        return E_INVALIDARG;
    }
    if (mutations.size() == 1 &&
        gsl::at(mutations, 0).kind ==
            data::Kind::
                PhraseFrequency &&
        gsl::at(mutations, 0).operation ==
            data::Operation::Clear) {
        try {
            return ClearPhraseFrequenciesResult(
                file_path);
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (const std::length_error&) {
            return HRESULT_FROM_WIN32(
                ERROR_ARITHMETIC_OVERFLOW);
        } catch (...) {
            return E_UNEXPECTED;
        }
    }
    try {
        std::vector<
            PendingDataMutation>
            batch;
        batch.reserve(
            mutations.size());
        for (const auto& mutation :
             mutations) {
            if (mutation.kind !=
                    data::Kind::
                        PhraseFrequency ||
                (mutation.operation !=
                     data::Operation::
                         Reorder &&
                 mutation.operation !=
                     data::Operation::
                         Remove) ||
                mutation.packed_code ==
                    0 ||
                mutation.word.empty()) {
                return E_INVALIDARG;
            }
            batch.push_back({
                file_path,
                mutation.packed_code,
                mutation.word,
                mutation.operation ==
                        data::Operation::
                            Remove
                    ? sync::Operation::
                          Remove
                    : sync::Operation::
                          Reorder,
            });
        }
        sync::Version committed;
        const HRESULT persisted =
            PersistPhraseFrequencyBatch(
                batch,
                &committed);
        if (FAILED(persisted)) {
            return persisted;
        }
        SetPhraseFreqPath(file_path);
        phrase_freq_sync_version_ =
            committed;
        for (const auto& mutation :
             mutations) {
            if (mutation.operation ==
                data::Operation::Remove) {
                std::ignore =
                    EraseWordFromCodeMap(
                        dictionary_state_
                            .PromotedPhrases(),
                        mutation.packed_code,
                        mutation.word);
            } else {
                PromotePhraseInMap(
                    dictionary_state_
                        .PromotedPhrases(),
                    mutation.packed_code,
                    mutation.word);
            }
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    }
}

void DictionaryRuntime::PromotePhraseForCode(
    std::wstring_view code,
    std::wstring_view word,
    const trace::Context&
        persistence_trace) {
    if (!dynamic_phrase_freq_) {
        return;
    }
    if (SplitUtf16Codepoints(word).size() <
        2) {
        std::ignore =
            log::CheckHResult(
                E_INVALIDARG,
                "PromotePhraseForCode phrase length");
        return;
    }
    const uint32_t packed =
        PackWubiCode(code);
    if (packed == 0) {
        std::ignore =
            log::CheckHResult(
                E_INVALIDARG,
                "PromotePhraseForCode code");
        return;
    }
    PromotePhraseInMap(
        dictionary_state_
            .PromotedPhrases(),
        packed,
        word);
    if (data_write_policy_ == DataWritePolicy::DisabledByPreference) return;
    if (phrase_freq_path_.empty()) {
        return;
    }
    if (IsProcessAppContainer() &&
        !DataBrokerEnabled()) {
        std::ignore =
            log::CheckHResult(
                E_ACCESSDENIED,
                "PromotePhraseForCode persistence");
        return;
    }
    const HRESULT queued =
        QueuePhraseFrequencyPromotion(
            phrase_freq_path_,
            packed,
            word,
            persistence_trace);
    std::ignore =
        log::CheckHResult(
            queued,
            "PromotePhraseForCode persistence");
}

bool DictionaryStore::PromoteUserPhraseFrequency(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& file_path) {
    return SUCCEEDED(PromoteUserPhraseFrequencyResult(code, word, file_path));
}

HRESULT DictionaryStore::PromoteUserPhraseFrequencyResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& file_path) {
    const HRESULT flushed =
        FlushDataPersistence();
    if (FAILED(flushed)) {
        return flushed;
    }
    if (SplitUtf16Codepoints(word).size() < 2) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "PromoteUserPhraseFrequency phrase length");
        return E_INVALIDARG;
    }
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "PromoteUserPhraseFrequency code");
        return E_INVALIDARG;
    }
    const std::filesystem::path target_path = !file_path.empty() ? file_path : phrase_freq_path_;
    const data::Mutation mutation{
        .kind =
            data::Kind::
                PhraseFrequency,
        .operation =
            data::Operation::
                Reorder,
        .packed_code = packed,
        .word =
            std::wstring(word),
    };
    if (DataBrokerEnabled()) {
        const HRESULT applied =
            ApplyPhraseFrequencyBrokerMutation(
                target_path,
                mutation);
        if (SUCCEEDED(applied)) {
            PromotePhraseInMap(
                dictionary_state_
                    .PromotedPhrases(),
                packed,
                word);
        }
        return applied;
    }
    if (target_path.empty()) {
        PromotePhraseInMap(dictionary_state_.PromotedPhrases(), packed, word);
        return S_OK;
    }
    if (IsProcessAppContainer()) {
        PromotePhraseInMap(dictionary_state_.PromotedPhrases(), packed, word);
        return E_ACCESSDENIED;
    }
    return ApplyPhraseFrequencyMutationsLocal(
        target_path,
        std::span(
            &mutation, 1));
}

bool DictionaryStore::RemovePhraseFrequency(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& file_path) {
    return SUCCEEDED(RemovePhraseFrequencyResult(code, word, file_path));
}

HRESULT DictionaryStore::RemovePhraseFrequencyResult(
    std::wstring_view code, std::wstring_view word, const std::filesystem::path& file_path) {
    const HRESULT flushed =
        FlushDataPersistence();
    if (FAILED(flushed)) {
        return flushed;
    }
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0 || word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "RemovePhraseFrequency");
        return E_INVALIDARG;
    }
    const std::filesystem::path target_path = !file_path.empty() ? file_path : phrase_freq_path_;
    const data::Mutation mutation{
        .kind =
            data::Kind::
                PhraseFrequency,
        .operation =
            data::Operation::Remove,
        .packed_code = packed,
        .word =
            std::wstring(word),
    };
    if (DataBrokerEnabled()) {
        const HRESULT applied =
            ApplyPhraseFrequencyBrokerMutation(
                target_path,
                mutation);
        if (SUCCEEDED(applied)) {
            std::ignore =
                EraseWordFromCodeMap(
                    dictionary_state_
                        .PromotedPhrases(),
                    packed,
                    word);
        }
        return applied;
    }
    if (target_path.empty()) {
        return EraseWordFromCodeMap(dictionary_state_.PromotedPhrases(), packed, word)
            ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    if (IsProcessAppContainer()) {
        std::ignore = log::CheckHResult(E_ACCESSDENIED, "RemovePhraseFrequency");
        return E_ACCESSDENIED;
    }
    return ApplyPhraseFrequencyMutationsLocal(
        target_path,
        std::span(
            &mutation, 1));
}

HRESULT DictionaryStore::ClearPhraseFrequenciesResult(const std::filesystem::path& file_path) {
    const HRESULT flushed =
        FlushDataPersistence();
    if (FAILED(flushed)) {
        return flushed;
    }
    const std::filesystem::path target_path = !file_path.empty() ? file_path : phrase_freq_path_;
    if (DataBrokerEnabled()) {
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    PhraseFrequency,
            .operation =
                data::Operation::Clear,
        };
        const HRESULT applied =
            ApplyPhraseFrequencyBrokerMutation(
                target_path,
                mutation);
        if (SUCCEEDED(applied)) {
            dictionary_state_
                .PromotedPhrases()
                .clear();
        }
        return applied;
    }
    if (target_path.empty()) {
        dictionary_state_.PromotedPhrases().clear();
        return S_OK;
    }
    if (IsProcessAppContainer()) {
        std::ignore = log::CheckHResult(E_ACCESSDENIED, "ClearPhraseFrequencies");
        return E_ACCESSDENIED;
    }

    const std::filesystem::path channel_dir = GetSyncChannelDirectoryForFile(target_path);
    ScopedFileHandle folder;
    const HRESULT opened = OpenDataItemNoReparse(channel_dir, true, 0, folder);
    if (!log::CheckHResult(opened, "ClearPhraseFrequencies::OpenChannel")) return opened;
    if (opened == S_OK) {
        const HRESULT removed = RemoveFileNoReparse(channel_dir / L"journal.bin");
        if (!log::CheckHResult(removed, "ClearPhraseFrequencies::RemoveJournal")) return removed;
    }

    const HRESULT saved = WritePhraseFreqSnapshot(target_path, {});
    if (FAILED(saved)) return saved;
    SetPhraseFreqPath(target_path);
    dictionary_state_.PromotedPhrases().clear();
    phrase_freq_sync_version_ = {};
    const sync::Channel channel(channel_dir, {sync::DataType::PhraseFrequency, kGuidSyncSourcePhraseFrequency});
    sync::Batch batch;
    if (SUCCEEDED(channel.Read({}, batch))) {
        phrase_freq_sync_version_ = batch.version;
    }
    return S_OK;
}

HRESULT DictionaryStore::
    RestorePhraseFrequenciesResult(
        const dict_import::WordMap&
            entries,
        bool replace_existing,
        const std::filesystem::path&
            file_path) {
    for (const auto& [packed, words] :
         entries) {
        if (packed == 0 ||
            PackWubiCode(
                UnpackWubiCode(
                    packed)) !=
                packed ||
            words.empty()) {
            return E_INVALIDARG;
        }
        for (const auto& word : words) {
            if (SplitUtf16Codepoints(
                    word)
                    .size() <
                2) {
                return E_INVALIDARG;
            }
        }
    }
    const HRESULT flushed =
        FlushDataPersistence();
    if (FAILED(flushed)) {
        return flushed;
    }
    const auto target_path =
        !file_path.empty()
            ? file_path
            : phrase_freq_path_;
    if (target_path.empty()) {
        return E_INVALIDARG;
    }
    if (DataBrokerEnabled()) {
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    PhraseFrequency,
            .operation =
                data::Operation::
                    Restore,
            .entries = entries,
            .replace_existing =
                replace_existing,
        };
        const HRESULT applied =
            ApplyPhraseFrequencyBrokerMutation(
                target_path,
                mutation);
        if (FAILED(applied)) {
            return applied;
        }
        RestorePhraseFrequenciesInMap(
            dictionary_state_
                .PromotedPhrases(),
            entries,
            replace_existing);
        return S_OK;
    }
    if (IsProcessAppContainer()) {
        return E_ACCESSDENIED;
    }
    sync::Version committed;
    const HRESULT restored =
        RestorePhraseFrequencySnapshot(
            target_path,
            entries,
            replace_existing,
            committed);
    if (FAILED(restored)) {
        return restored;
    }
    SetPhraseFreqPath(target_path);
    RestorePhraseFrequenciesInMap(
        dictionary_state_
            .PromotedPhrases(),
        entries,
        replace_existing);
    phrase_freq_sync_version_ =
        committed;
    return S_OK;
}

bool DictionaryStore::LoadPhraseFrequencies(const std::filesystem::path& file_path) {
    return LoadPhraseFrequenciesResult(file_path) == S_OK;
}

HRESULT DictionaryStore::LoadPhraseFrequenciesResult(
    const std::filesystem::path& file_path) {
    const HRESULT flushed = FlushDataPersistence();
    if (FAILED(flushed)) return flushed;
    if (file_path.empty()) return E_INVALIDARG;
    SetPhraseFreqPath(file_path);
    const std::filesystem::path channel_dir = GetSyncChannelDirectoryForFile(file_path);
    const std::filesystem::path snapshot_path = channel_dir / L"snapshot.qfreq";

    std::string raw_bytes;
    HRESULT read = ReadFileToUtf8StringResult(file_path, raw_bytes);
    if (FAILED(read) && IsProcessAppContainer()) {
        read = ReadFileToUtf8StringResult(snapshot_path, raw_bytes);
    }
    if (FAILED(read)) return read;

    const std::span<const uint8_t> byte_span = codec::AsByteSpan(raw_bytes);
    std::map<uint32_t, std::vector<std::wstring>> parsed;
    if (!DecodePhraseFreqSnapshot(byte_span, parsed)) {
        // Backward-compatible fallback for legacy UTF-8 text format (code word1 word2 ...)
        WubiMappedDict::ParseTextDictEntries(Utf8ToWide(StripUtf8Bom(raw_bytes)), parsed);
        FilterMultiCharacterPhrasesOnly(parsed);
    }
    dictionary_state_.PromotedPhrases() = std::move(parsed);

    std::error_code ec;
    if (std::filesystem::exists(channel_dir / L"journal.bin", ec)) {
        const sync::Channel channel(channel_dir, {sync::DataType::PhraseFrequency, kGuidSyncSourcePhraseFrequency});
        sync::Batch batch;
        if (SUCCEEDED(channel.Read({}, batch))) {
            phrase_freq_sync_version_ = batch.version;
        }
    }
    return S_OK;
}

bool DictionaryStore::SavePhraseFrequencies(const std::filesystem::path& file_path) const {
    if (FAILED(
            FlushDataPersistence())) {
        return false;
    }
    if (DataBrokerEnabled()) {
        if (file_path.empty()) {
            std::ignore =
                log::CheckHResult(
                    E_INVALIDARG,
                    "SavePhraseFrequencies");
            return false;
        }
        std::ignore =
            log::CheckHResult(
                E_NOTIMPL,
                "SavePhraseFrequencies broker mode");
        return false;
    }
    if (file_path.empty() || IsProcessAppContainer()) {
        std::ignore = log::CheckHResult(file_path.empty() ? E_INVALIDARG : E_ACCESSDENIED, "SavePhraseFrequencies");
        return false;
    }
    return SUCCEEDED(WritePhraseFreqSnapshot(file_path, dictionary_state_.PromotedPhrases()));
}

HRESULT DictionaryStore::SynchronizePhraseFrequencies(sync::InputBoundary boundary) {
    if (boundary == sync::InputBoundary::Composing) {
        return S_FALSE;
    }
    if (PendingDataMutations() >
        0) {
        return S_FALSE;
    }
    const std::filesystem::path freq_path = phrase_freq_path_;
    if (freq_path.empty()) {
        return S_OK;
    }
    if (data_persistence_) {
        if (const auto committed =
                data_persistence_
                    ->TakeCommittedVersion()) {
            phrase_freq_sync_version_ =
                *committed;
        }
    }
    const std::filesystem::path channel_dir = GetSyncChannelDirectoryForFile(freq_path);
    std::error_code ec;
    if (!IsProcessAppContainer()) {
        const bool present = std::filesystem::exists(freq_path, ec);
        if (ec) {
            const HRESULT error = HRESULT_FROM_WIN32(ec.value());
            std::ignore = log::CheckHResult(error, "Phrase sync::CheckSource");
            return error;
        }
        if (!present) {
            const bool has_snapshot = std::filesystem::exists(channel_dir / L"snapshot.qfreq", ec);
            if (ec) {
                const HRESULT error = HRESULT_FROM_WIN32(ec.value());
                std::ignore = log::CheckHResult(error, "Phrase sync::CheckSnapshot");
                return error;
            }
            if (!has_snapshot) return S_OK;
            const HRESULT cleared = sync::Channel::ClearOrphanedFiles(freq_path);
            if (cleared == S_OK) {
                phrase_freq_sync_version_ = {};
            }
            if (cleared != S_FALSE) return cleared;
        }
    }
    if (!std::filesystem::exists(channel_dir / L"journal.bin", ec)) {
        if (ec) {
            const HRESULT error = HRESULT_FROM_WIN32(ec.value());
            std::ignore = log::CheckHResult(error, "Phrase sync::CheckJournal");
            return error;
        }
        return S_OK;
    }
    const sync::Source source{sync::DataType::PhraseFrequency, kGuidSyncSourcePhraseFrequency};
    const sync::Channel channel(channel_dir, source);
    return channel.Synchronize(
        phrase_freq_sync_version_,
        boundary,
        [&]() -> HRESULT {
            const std::filesystem::path snapshot_path = channel_dir / L"snapshot.qfreq";
            std::string raw;
            if (!ReadFileToUtf8String(snapshot_path, raw) && !ReadFileToUtf8String(freq_path, raw)) {
                return E_FAIL;
            }
            const std::span<const uint8_t> bytes = codec::AsByteSpan(raw);
            std::map<uint32_t, std::vector<std::wstring>> loaded;
            if (!DecodePhraseFreqSnapshot(bytes, loaded)) {
                return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            }
            dictionary_state_.PromotedPhrases().swap(loaded);
            ++phrase_freq_snapshot_syncs_;
            return S_OK;
        },
        [&](std::span<const sync::Change> changes) -> HRESULT {
            auto staged = dictionary_state_.PromotedPhrases();
            for (const auto& change : changes) {
                uint32_t packed = 0;
                std::wstring word;
                std::wstring unused_new;
                if (!DecodeDictEntryDelta(change, packed, word, unused_new)) {
                    return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                }
                if (change.operation == sync::Operation::Reorder) {
                    if (SplitUtf16Codepoints(word).size() < 2) {
                        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                    }
                    PromotePhraseInMap(staged, packed, word);
                } else if (change.operation == sync::Operation::Remove) {
                    std::ignore = EraseWordFromCodeMap(staged, packed, word);
                } else {
                    return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                }
            }
            dictionary_state_.PromotedPhrases().swap(staged);
            phrase_freq_incremental_syncs_ += changes.size();
            return S_OK;
        });
}

} // namespace qiqi
