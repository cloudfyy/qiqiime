// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/datastore.h"

#include "common/platform/datapath.h"
#include "common/log/logger.h"
#include "common/support/comobj.h"
#include "common/support/dictcodec.h"
#include "common/sync/sharedsnapshot.h"
#include "ime/engine/dictruntime.h"

#include <gsl/gsl>
#include <algorithm>
#include <limits>
#include <new>
#include <string_view>
#include <system_error>
#include <utility>

namespace qiqi::broker {
namespace {

HRESULT UserDictionaryPath(
    const config::Snapshot&
        snapshot,
    const std::filesystem::path&
        module_directory, std::filesystem::path& output) {
    if (snapshot.value.user_dict_path.empty()) return GetDefaultUserDictPathResult(output);
    output = ResolveConfiguredDictionaryPath(module_directory, snapshot.value.user_dict_path);
    return output.empty() ? HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) : S_OK;
}

HRESULT ApplyUserMutation(
    DictionaryRuntime& runtime,
    const std::filesystem::path&
        path,
    const data::Mutation&
        mutation,
    data::Result& result_output) {
    if (mutation.kind !=
        data::Kind::UserDictionary) {
        return E_INVALIDARG;
    }
    const std::wstring code =
        UnpackWubiCode(
            mutation.packed_code);
    switch (mutation.operation) {
    case data::Operation::Add:
        return runtime.AddUserEntryResult(
            code,
            mutation.word,
            path);
    case data::Operation::Remove: {
        const std::wstring_view word = mutation.word;
        const HRESULT removed = word.starts_with(L'^')
            ? runtime.UnpinUserEntryResult(code, word.substr(1), path)
            : runtime.RemoveUserEntryResult(code, word, path);
        return removed ==
                       HRESULT_FROM_WIN32(
                           ERROR_NOT_FOUND)
            ? S_OK
            : removed;
    }
    case data::Operation::Modify: {
        const std::wstring replacement =
            UnpackWubiCode(
                mutation
                    .replacement_packed_code);
        return runtime.ReplaceUserEntryResult(
            code,
            mutation.word,
            replacement,
            mutation.replacement_word,
            path);
    }
    case data::Operation::Import:
        return runtime
            .ImportUserEntriesResult(
                mutation.entries,
                mutation.word,
                result_output
                    .import_summary,
                path);
    case data::Operation::
        RenameImportSource:
        return runtime
            .RenameImportSourceResult(
                mutation.word,
                mutation
                    .replacement_word);
    case data::Operation::
        ForgetImportSource:
        return runtime
            .ForgetImportSourceResult(
                mutation.word);
    case data::Operation::Restore: {
        dict_import::State imports;
        const HRESULT decoded =
            dict_import::ReadMetadata(
                mutation.metadata,
                imports);
        if (FAILED(decoded)) {
            return decoded;
        }
        return runtime
            .RestoreUserDictionaryResult(
                mutation.entries,
                imports,
                mutation
                    .replace_existing);
    }
    case data::Operation::RemoveImportSourceEntries:
        return runtime.RemoveImportSourceEntriesResult(mutation.word, mutation.metadata);
    case data::Operation::Reorder:
    case data::Operation::Clear:
    case data::Operation::Publish:
        return E_INVALIDARG;
    }
    return E_INVALIDARG;
}

HRESULT PublishPrimaryDictionary(
    const config::Snapshot&
        snapshot,
    const std::filesystem::path&
        module_directory,
    std::optional<
        std::filesystem::path>&
        published_directory) {
    if (snapshot.value.primary_dict !=
        PrimaryDict::Custom) {
        published_directory =
            std::filesystem::path{};
        return S_OK;
    }
    DictionaryRuntime runtime;
    const PrimaryDictLoadSummary
        loaded =
        runtime.LoadConfiguredPrimaryDictionaries(
            snapshot.value,
            module_directory,
            false);
    if (FAILED(loaded.hr)) {
        return loaded.hr;
    }
    const auto dictionary =
        runtime.PrimaryDictionary();
    if (!dictionary) {
        return HRESULT_FROM_WIN32(
            ERROR_FILE_NOT_FOUND);
    }
    const auto image =
        dictionary->BinaryImage();
    const auto directory =
        shared_snapshot::DefaultDirectory(
            SharedDictionaryKind::
                SystemPrimaryDictionary);
    if (image.empty() ||
        directory.empty()) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    sync::Version version;
    HRESULT result =
        HRESULT_FROM_WIN32(
            ERROR_RETRY);
    for (int attempt = 0;
         attempt <
             sync::kMaxPublishAttempts;
         ++attempt) {
        result =
            shared_snapshot::PublishBytes(
                SharedDictionaryKind::
                    SystemPrimaryDictionary,
                directory,
                image,
                version);
        if (result !=
            HRESULT_FROM_WIN32(
                ERROR_REVISION_MISMATCH)) {
            break;
        }
        ::SwitchToThread();
    }
    if (SUCCEEDED(result)) {
        published_directory =
            directory;
    }
    return result;
}

HRESULT RestorePrimaryDictionary(
    const std::filesystem::path&
        user_path,
    const data::Mutation& mutation,
    data::Result& result_output) {
    const auto target_path =
        GetManagedRestoredPrimaryPath(
            user_path,
            mutation.binary);
    DictionaryRuntime runtime;
    std::filesystem::path restored;
    const HRESULT result =
        runtime
            .RestorePrimaryDictionaryResult(
                mutation.binary,
                mutation.bytes,
                target_path,
                restored);
    if (SUCCEEDED(result)) {
        result_output
            .primary_dictionary_path =
            restored.wstring();
    }
    return result;
}

} // namespace

HRESULT DataStore::Apply(
    const config::Snapshot&
        snapshot,
    const data::Request& request,
    data::Result& result_output,
    std::optional<
        std::filesystem::path>&
        user_directory,
    std::optional<
        std::filesystem::path>&
        primary_directory) noexcept {
    primary_directory.reset();
    user_directory.reset();
    result_output = {};
    try {
        const HRESULT valid =
            data::ValidateRequest(
                request);
        if (FAILED(valid)) {
            return valid;
        }
        const std::scoped_lock
            lock(mutex_);
        const auto kind = request.mutations.front().kind;
        if (kind == data::Kind::UserDictionary &&
            (!request.user_dictionary_selection ||
             *request.user_dictionary_selection != snapshot.value.user_dict_path)) {
            std::ignore = log::CheckHResult(data::kUserDictionarySelectionChanged,
                "DataStore::CheckUserDictionarySelection");
            return data::kUserDictionarySelectionChanged;
        }
        const auto module_directory =
            GetModuleFilePath(nullptr)
                .parent_path();
        std::filesystem::path user_path = user_dictionary_path_;
        if (user_path.empty()) {
            const HRESULT resolved = UserDictionaryPath(snapshot, module_directory, user_path);
            if (FAILED(resolved)) return resolved;
        }
        std::filesystem::path phrase_path = phrase_frequency_path_;
        if (phrase_path.empty()) {
            const HRESULT resolved = GetDefaultPhraseFreqPathResult(phrase_path);
            if (FAILED(resolved)) return resolved;
        }
        if (kind == data::Kind::UserDictionary) {
            user_directory =
                GetSyncChannelDirectoryForFile(
                    user_path);
        }
        DictionaryRuntime runtime;
        runtime.SetUserDictPath(
            user_path);
        runtime.SetPhraseFreqPath(phrase_path);

        std::vector<data::Mutation>
            phrase_mutations;
        phrase_mutations.reserve(
            request.mutations.size());
        for (const auto& mutation :
             request.mutations) {
            HRESULT result = S_OK;
            switch (mutation.kind) {
            case data::Kind::UserDictionary:
                result =
                    ApplyUserMutation(
                        runtime,
                        user_path,
                        mutation,
                        result_output);
                break;
            case data::Kind::PhraseFrequency:
                phrase_mutations.push_back(
                    mutation);
                continue;
            case data::Kind::
                PrimaryDictionary:
                result =
                    mutation.operation ==
                            data::Operation::
                                Publish
                        ? PublishPrimaryDictionary(
                              snapshot,
                              module_directory,
                              primary_directory)
                        : RestorePrimaryDictionary(
                              user_path,
                              mutation,
                              result_output);
                break;
            }
            if (FAILED(result)) {
                std::ignore = log::CheckHResult(
                    result, "DataStore::ApplyUserMutation",
                    log::Level::warn, (log::LogContext{log::Keyword::Dictionary}));
                return result;
            }
        }
        if (!phrase_mutations.empty()) {
            const auto& target_path = phrase_path;
            const HRESULT result =
                phrase_mutations.size() ==
                            1 &&
                        gsl::at(
                            phrase_mutations,
                            0)
                                .operation ==
                            data::Operation::
                                Restore
                    ? runtime
                          .RestorePhraseFrequenciesResult(
                              gsl::at(
                                  phrase_mutations,
                                  0)
                                  .entries,
                              gsl::at(
                                  phrase_mutations,
                                  0)
                                  .replace_existing,
                              target_path)
                    : runtime
                          .ApplyPhraseFrequencyMutationsLocal(
                              target_path,
                              phrase_mutations);
            if (FAILED(result)) {
                return result;
            }
            const auto version =
                runtime
                    .PhraseFreqSyncVersion();
            result_output
                .phrase_frequency_baseline =
                version.baseline;
            result_output
                .phrase_frequency_sequence =
                version.sequence;
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (const std::system_error&
                 error) {
        return SystemErrorToHResult(
            error);
    } catch (...) {
        std::ignore =
            log::CheckHResult(
                E_UNEXPECTED,
                "DataStore::Apply");
        return E_UNEXPECTED;
    }
}

} // namespace qiqi::broker
