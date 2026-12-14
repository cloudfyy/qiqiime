// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictruntime.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/dictmap.h"
#include "ime/engine/builtindict.h"
#include "common/platform/appcontainer.h"
#include "common/platform/datapath.h"
#include "common/support/guids.h"
#include "common/log/logger.h"

#include <algorithm>
#include <ranges>
#include <stdexcept>
#include <system_error>
#include <tuple>
#include <vector>

namespace qiqi {

using dictdetail::EncodeDictEntryDelta;
using dictdetail::EraseWordFromCodeMap;
using dictdetail::kMaxSyncPublishAttempts;
using dictdetail::ReadDictEntriesFromFileResult;
using dictdetail::ReadUserDictionaryDocumentResult;
using dictdetail::ReplaceWordInCodeMap;
using dictdetail::WriteUpdatedUserDictFiles;
using dictdetail::UpsertUserDictionaryToken;

namespace {

bool IsSystemDictionaryEntry(
    const DictionaryState& state,
    const std::filesystem::path&
        user_dict_path,
    uint32_t packed_code,
    std::wstring_view word) {
    for (const auto& entry :
         kSortedBuiltinWubi86Dict) {
        if (entry.packed_code ==
                packed_code &&
            entry.word == word) {
            return true;
        }
    }
    std::error_code error;
    const std::wstring user_canonical =
        user_dict_path.empty()
            ? std::wstring{}
            : std::filesystem::
                  weakly_canonical(
                      user_dict_path,
                      error)
                  .wstring();
    for (const auto& mapped :
         state.ActiveDictionaries()) {
        if (!mapped) {
            continue;
        }
        if (!user_canonical.empty() &&
            !mapped->SourcePath()
                 .empty() &&
            std::filesystem::
                    weakly_canonical(
                        mapped->SourcePath(),
                        error)
                    .wstring() ==
                user_canonical) {
            continue;
        }
        std::vector<std::wstring> words;
        mapped->LookupExact(
            packed_code, words);
        if (std::ranges::contains(
                words, word)) {
            return true;
        }
    }
    return false;
}

} // namespace

HRESULT DictionaryStore::MutateUserDictionaryDocument(
    const std::filesystem::path& target_path, sync::Operation operation, std::span<const uint8_t> payload,
    bool reset_baseline,
    const std::function<HRESULT(dict_import::WordMap&, dict_import::State&)>& mutate,
    bool* effects_possible) {
    if (target_path.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "MutateUserDictionaryDocument path");
        return E_INVALIDARG;
    }
    if (IsProcessAppContainer()) {
        std::ignore = log::CheckHResult(E_ACCESSDENIED, "MutateUserDictionaryDocument permissions");
        return E_ACCESSDENIED;
    }
    SetUserDictPath(target_path);
    std::ignore = CheckAndPublishExternalUserDictChanges(target_path);
    const auto directory = GetSyncChannelDirectoryForFile(target_path);
    const sync::Source source{sync::DataType::Dictionary, kGuidSyncSourceDictionary};
    const HRESULT created = sync::Channel::Create(directory, source);
    if (FAILED(created)) return created;
    const sync::Channel channel(directory, source);
    for (int attempt = 0; attempt < kMaxSyncPublishAttempts; ++attempt) {
        std::ignore = SynchronizeUserDictionary(sync::InputBoundary::NewInput);
        sync::Batch batch;
        const HRESULT read = channel.Read(user_dict_sync_version_, batch);
        if (FAILED(read)) return read;
        sync::Version committed{};
        HRESULT mutation_result = S_OK;
        const HRESULT hr = channel.Publish(batch.version, operation, payload, [&]() -> HRESULT {
            dict_import::WordMap entries;
            dict_import::State imports;
            HRESULT result = ReadUserDictionaryDocumentResult(target_path, entries, imports);
            if (FAILED(result)) return result;
            result = mutation_result = mutate(entries, imports);
            if (FAILED(result)) return result;
            result = dict_import::Reconcile(entries, imports);
            if (FAILED(result)) return result;
            if (effects_possible) *effects_possible = true;
            result = WriteUpdatedUserDictFiles(target_path, directory, entries, &imports);
            if (FAILED(result)) return result;
            return reset_baseline ? S_FALSE : S_OK;
        }, committed);
        if (FAILED(mutation_result)) return mutation_result;
        if (hr == S_OK || (reset_baseline && hr == S_FALSE)) {
            user_dict_sync_version_ = reset_baseline ? sync::Version{} : committed;
            if (user_dict_sharing_) {
                if (!user_directory_publisher_) {
                    return HRESULT_FROM_WIN32(ERROR_NOT_READY);
                }
                const HRESULT published = user_directory_publisher_(directory);
                if (FAILED(published)) return published;
            }
            return S_OK;
        }
        if (hr != HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION) &&
            hr != HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH)) return FAILED(hr) ? hr : E_UNEXPECTED;
        ::SwitchToThread();
    }
    return HRESULT_FROM_WIN32(ERROR_RETRY);
}

template <typename FileMutator, typename MemoryMutator>
HRESULT DictionaryStore::MutateUserDictionaryEntry(
    std::wstring_view code,
    std::wstring_view word,
    std::wstring_view new_word,
    sync::Operation op,
    const std::filesystem::path& user_dict_path,
    FileMutator mutate_file,
    MemoryMutator mutate_memory,
    bool reset_baseline,
    bool require_original,
    uint32_t replacement_code) {
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0 || word.empty() || (op == sync::Operation::Modify && new_word.empty())) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "MutateUserDictionaryEntry");
        return E_INVALIDARG;
    }
    const std::filesystem::path target_path = !user_dict_path.empty() ? user_dict_path : user_dict_path_;
    if (DataBrokerEnabled()) {
        data::Operation operation =
            data::Operation::Add;
        switch (op) {
        case sync::Operation::Add:
            operation =
                data::Operation::Add;
            break;
        case sync::Operation::Modify:
            operation =
                data::Operation::Modify;
            break;
        case sync::Operation::Remove:
            operation =
                data::Operation::Remove;
            break;
        case sync::Operation::Reorder:
            return E_INVALIDARG;
        }
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    UserDictionary,
            .operation = operation,
            .packed_code = packed,
            .replacement_packed_code =
                operation ==
                        data::Operation::
                            Modify
                    ? (replacement_code ==
                                   0
                           ? packed
                           : replacement_code)
                    : 0,
            .word =
                std::wstring(word),
            .replacement_word =
                std::wstring(
                    operation ==
                            data::Operation::
                                Modify
                        ? new_word
                        : std::wstring_view{}),
        };
        const HRESULT applied =
            ApplyDataMutations(
                std::span(
                    &mutation, 1),
                trace::CreateContext());
        if (SUCCEEDED(applied)) {
            mutate_memory();
        }
        return applied;
    }
    const auto contains_original = [packed, word](const auto& entries) {
        const auto found = entries.find(packed);
        return found != entries.end() && std::ranges::contains(found->second, word);
    };
    if (target_path.empty()) {
        if (require_original && !contains_original(dictionary_state_.UserEntries())) {
            std::ignore = log::CheckHResult(HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "ReplaceUserEntry original missing");
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        }
        mutate_memory();
        return S_OK;
    }
    const std::vector<uint8_t> payload = EncodeDictEntryDelta(packed, word, new_word);
    const HRESULT hr = MutateUserDictionaryDocument(target_path, op, payload, reset_baseline,
        [&](dict_import::WordMap& entries, dict_import::State& imports) -> HRESULT {
            if (require_original && !contains_original(entries)) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            mutate_file(entries, packed);
            std::wstring_view original = word;
            const bool pinned = original.starts_with(L'^');
            const bool blocked = original.starts_with(L'!');
            if (pinned || blocked) original.remove_prefix(1);
            const dict_import::Entry key{packed, std::wstring(original)};
            if (op == sync::Operation::Modify) {
                dict_import::RemoveEntry(imports, key);
                dict_import::Protect(imports, {
                    replacement_code == 0 ? packed : replacement_code, std::wstring(new_word)});
            } else if ((op == sync::Operation::Remove && !pinned) || (op == sync::Operation::Add && blocked)) {
                dict_import::RemoveEntry(imports, key);
            } else {
                dict_import::Protect(imports, key);
            }
            return S_OK;
        });
    if (FAILED(hr)) return hr;
    mutate_memory();
    return S_OK;
}

bool DictionaryStore::AddUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(AddUserEntryResult(code, word, user_dict_path));
}

HRESULT DictionaryStore::AddUserEntryResult(
    std::wstring_view code, std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return MutateUserDictionaryEntry(
        code,
        word,
        {},
        sync::Operation::Add,
        user_dict_path,
        [word](std::map<uint32_t, std::vector<std::wstring>>& file_entries, uint32_t packed) {
            UpsertUserDictionaryToken(file_entries, packed, word);
        },
        [this, code, word]() { AddEntry(code, word); });
}

bool DictionaryStore::RemoveUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(RemoveUserEntryResult(code, word, user_dict_path));
}

HRESULT DictionaryStore::RemoveUserEntryResult(
    std::wstring_view code, std::wstring_view word, const std::filesystem::path& user_dict_path) {
    return MutateUserDictionaryEntry(
        code,
        word,
        {},
        sync::Operation::Remove,
        user_dict_path,
        [word](std::map<uint32_t, std::vector<std::wstring>>& file_entries, uint32_t packed) {
            EraseWordFromCodeMap(file_entries, packed, word);
            EraseWordFromCodeMap(file_entries, packed, L"^" + std::wstring(word));
        },
        [this, code, word]() { std::ignore = RemoveEntry(code, word); });
}

bool DictionaryStore::ModifyUserEntry(
    std::wstring_view code,
    std::wstring_view old_word,
    std::wstring_view new_word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(MutateUserDictionaryEntry(
        code,
        old_word,
        new_word,
        sync::Operation::Modify,
        user_dict_path,
        [old_word, new_word](std::map<uint32_t, std::vector<std::wstring>>& file_entries, uint32_t packed) {
            if (!ReplaceWordInCodeMap(file_entries, packed, old_word, new_word)) {
                AppendUniqueWord(file_entries[packed], new_word);
            }
        },
        [this, code, old_word, new_word]() { std::ignore = ModifyEntry(code, old_word, new_word); }));
}

bool DictionaryStore::ReplaceUserEntry(
    std::wstring_view old_code, std::wstring_view old_word,
    std::wstring_view new_code, std::wstring_view new_word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(ReplaceUserEntryResult(old_code, old_word, new_code, new_word, user_dict_path));
}

HRESULT DictionaryStore::ReplaceUserEntryResult(
    std::wstring_view old_code, std::wstring_view old_word,
    std::wstring_view new_code, std::wstring_view new_word,
    const std::filesystem::path& user_dict_path) {
    const uint32_t new_packed = PackWubiCode(new_code);
    if (new_packed == 0 || new_word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "ReplaceUserEntry");
        return E_INVALIDARG;
    }
    return MutateUserDictionaryEntry(
        old_code, old_word, new_word, sync::Operation::Modify, user_dict_path,
        [old_word, new_packed, new_word](std::map<uint32_t, std::vector<std::wstring>>& entries, uint32_t old_packed) {
            if (old_packed == new_packed) {
                if (old_word != new_word) {
                    std::ignore = ReplaceWordInCodeMap(entries, old_packed, old_word, new_word);
                }
            } else {
                EraseWordFromCodeMap(entries, old_packed, old_word);
                AppendUniqueWord(entries[new_packed], new_word);
            }
        },
        [this, old_code, old_word, new_code, new_word]() {
            if (old_code == new_code) {
                std::ignore = ModifyEntry(old_code, old_word, new_word);
            } else {
                std::ignore = RemoveEntry(old_code, old_word);
                AddEntry(new_code, new_word);
            }
        },
        old_code != new_code, true, new_packed);
}

bool DictionaryStore::PinUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(PinUserEntryResult(code, word, user_dict_path));
}

HRESULT DictionaryStore::PinUserEntryResult(
    std::wstring_view code, std::wstring_view word, const std::filesystem::path& user_dict_path) {
    if (word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "PinUserEntry word");
        return E_INVALIDARG;
    }
    const std::wstring pinned_token = L"^" + std::wstring(word);
    return MutateUserDictionaryEntry(
        code,
        pinned_token,
        {},
        sync::Operation::Add,
        user_dict_path,
        [word, pinned_token](std::map<uint32_t, std::vector<std::wstring>>& file_entries, uint32_t packed) {
            UpsertUserDictionaryToken(file_entries, packed, pinned_token);
        },
        [this, code, word]() { PinEntry(code, word); });
}

bool DictionaryStore::UnpinUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(UnpinUserEntryResult(code, word, user_dict_path));
}

HRESULT DictionaryStore::UnpinUserEntryResult(
    std::wstring_view code, std::wstring_view word, const std::filesystem::path& user_dict_path) {
    if (word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "UnpinUserEntry word");
        return E_INVALIDARG;
    }
    const std::wstring pinned_token = L"^" + std::wstring(word);
    return MutateUserDictionaryEntry(
        code,
        pinned_token,
        {},
        sync::Operation::Remove,
        user_dict_path,
        [word, pinned_token](std::map<uint32_t, std::vector<std::wstring>>& file_entries, uint32_t packed) {
            if (EraseWordFromCodeMap(file_entries, packed, pinned_token) &&
                std::find(file_entries[packed].begin(), file_entries[packed].end(), word) == file_entries[packed].end()) {
                file_entries[packed].push_back(std::wstring(word));
            }
        },
        [this, code, word]() { std::ignore = UnpinEntry(code, word); });
}

bool DictionaryStore::BlockSystemEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(BlockSystemEntryResult(code, word, user_dict_path));
}

HRESULT DictionaryStore::BlockSystemEntryResult(
    std::wstring_view code, std::wstring_view word, const std::filesystem::path& user_dict_path) {
    if (word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "BlockSystemEntry word");
        return E_INVALIDARG;
    }
    const std::wstring block_token = L"!" + std::wstring(word);
    return MutateUserDictionaryEntry(
        code,
        block_token,
        {},
        sync::Operation::Add,
        user_dict_path,
        [word, block_token](std::map<uint32_t, std::vector<std::wstring>>& file_entries, uint32_t packed) {
            UpsertUserDictionaryToken(file_entries, packed, block_token);
        },
        [this, code, word]() { BlockEntry(code, word); });
}

bool DictionaryStore::UnblockSystemEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(UnblockSystemEntryResult(code, word, user_dict_path));
}

HRESULT DictionaryStore::UnblockSystemEntryResult(
    std::wstring_view code, std::wstring_view word, const std::filesystem::path& user_dict_path) {
    if (word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "UnblockSystemEntry word");
        return E_INVALIDARG;
    }
    const std::wstring block_token = L"!" + std::wstring(word);
    return MutateUserDictionaryEntry(
        code,
        block_token,
        {},
        sync::Operation::Remove,
        user_dict_path,
        [block_token](std::map<uint32_t, std::vector<std::wstring>>& file_entries, uint32_t packed) {
            EraseWordFromCodeMap(file_entries, packed, block_token);
        },
        [this, code, word]() { std::ignore = UnblockEntry(code, word); });
}

bool DictionaryStore::DeleteOrBlockUserOrSystemEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return SUCCEEDED(DeleteOrBlockUserOrSystemEntryResult(code, word, user_dict_path));
}

HRESULT DictionaryStore::DeleteOrBlockUserOrSystemEntryResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0 || word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "DeleteOrBlockUserOrSystemEntry");
        return E_INVALIDARG;
    }
    const bool in_system =
        IsSystemDictionaryEntry(
            dictionary_state_,
            !user_dict_path.empty()
                ? user_dict_path
                : user_dict_path_,
            packed,
            word);
    if (in_system) {
        return BlockSystemEntryResult(code, word, user_dict_path);
    }
    return RemoveUserEntryResult(code, word, user_dict_path);
}

bool DictionaryStore::
    PinUserEntryForInput(
        std::wstring_view code,
        std::wstring_view word,
        const trace::Context&
            persistence_trace) {
    if (data_write_policy_ == DataWritePolicy::DisabledByPreference) {
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit, kRestrictedAppPersistenceDisabled);
        return false;
    }
    if (!DataBrokerEnabled()) {
        HRESULT result = E_UNEXPECTED;
        try {
            result = PinUserEntryResult(
                code, word);
        } catch (const std::bad_alloc&) {
            result = E_OUTOFMEMORY;
        } catch (const std::length_error&) {
            result = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        } catch (const std::system_error& error) {
            result = SystemErrorToHResult(error);
        }
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit, result);
        return SUCCEEDED(result);
    }
    const uint32_t packed =
        PackWubiCode(code);
    if (packed == 0 ||
        word.empty()) {
        return false;
    }
    PinEntry(code, word);
    try {
        data::Mutation mutation{
            .kind =
                data::Kind::
                    UserDictionary,
            .operation =
                data::Operation::Add,
            .packed_code = packed,
            .word =
                L"^" +
                std::wstring(word),
        };
        const HRESULT queued =
            QueueDataMutationForBroker(
                std::move(mutation),
                persistence_trace);
        std::ignore =
            log::CheckHResult(
                queued,
                "DictionaryStore::QueuePinUserEntry");
    } catch (const std::bad_alloc&) {
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit, E_OUTOFMEMORY);
    } catch (const std::length_error&) {
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit,
            HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW));
    }
    return true;
}

bool DictionaryStore::
    DeleteOrBlockUserOrSystemEntryForInput(
        std::wstring_view code,
        std::wstring_view word,
        const trace::Context&
            persistence_trace) {
    if (data_write_policy_ == DataWritePolicy::DisabledByPreference) {
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit, kRestrictedAppPersistenceDisabled);
        return false;
    }
    if (!DataBrokerEnabled()) {
        HRESULT result = E_UNEXPECTED;
        try {
            result = DeleteOrBlockUserOrSystemEntryResult(
                code, word);
        } catch (const std::bad_alloc&) {
            result = E_OUTOFMEMORY;
        } catch (const std::length_error&) {
            result = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        } catch (const std::system_error& error) {
            result = SystemErrorToHResult(error);
        }
        ReportDictionaryFailure(DictionaryFailureKind::UserDictionaryEdit, result);
        return SUCCEEDED(result);
    }
    const uint32_t packed =
        PackWubiCode(code);
    if (packed == 0 ||
        word.empty()) {
        return false;
    }
    const bool in_system =
        IsSystemDictionaryEntry(
            dictionary_state_,
            user_dict_path_,
            packed,
            word);
    data::Mutation mutation{
        .kind =
            data::Kind::
                UserDictionary,
        .packed_code = packed,
    };
    if (in_system) {
        BlockEntry(code, word);
        mutation.operation =
            data::Operation::Add;
        mutation.word =
            L"!" +
            std::wstring(word);
    } else {
        std::ignore =
            RemoveEntry(code, word);
        mutation.operation =
            data::Operation::Remove;
        mutation.word =
            std::wstring(word);
    }
    const HRESULT queued =
        QueueDataMutationForBroker(
            std::move(mutation),
            persistence_trace);
    std::ignore =
        log::CheckHResult(
            queued,
            "DictionaryStore::QueueDeleteOrBlock");
    return true;
}

} // namespace qiqi
