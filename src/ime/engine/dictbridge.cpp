// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/engine.h"

#include <utility>

namespace qiqi {

HRESULT WubiEngine::InitializeUserDictionarySharing(std::filesystem::path directory, HRESULT status) {
    const auto boundary = IsComposing() ? sync::InputBoundary::Composing : sync::InputBoundary::NewInput;
    return dictionary_.InitializeUserDictionarySharing(std::move(directory), status, boundary);
}

bool WubiEngine::AddUserPhrase(
    std::wstring_view phrase,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.AddUserPhrase(phrase, user_dict_path);
}

bool WubiEngine::AddUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.AddUserEntry(code, word, user_dict_path);
}

HRESULT WubiEngine::AddUserEntryResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.AddUserEntryResult(code, word, user_dict_path);
}

bool WubiEngine::RemoveUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.RemoveUserEntry(code, word, user_dict_path);
}

HRESULT WubiEngine::RemoveUserEntryResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.RemoveUserEntryResult(code, word, user_dict_path);
}

bool WubiEngine::ModifyUserEntry(
    std::wstring_view code,
    std::wstring_view old_word,
    std::wstring_view new_word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.ModifyUserEntry(code, old_word, new_word, user_dict_path);
}

bool WubiEngine::ReplaceUserEntry(
    std::wstring_view old_code,
    std::wstring_view old_word,
    std::wstring_view new_code,
    std::wstring_view new_word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.ReplaceUserEntry(
        old_code, old_word, new_code, new_word, user_dict_path);
}

HRESULT WubiEngine::ReplaceUserEntryResult(
    std::wstring_view old_code,
    std::wstring_view old_word,
    std::wstring_view new_code,
    std::wstring_view new_word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.ReplaceUserEntryResult(
        old_code, old_word, new_code, new_word, user_dict_path);
}

HRESULT WubiEngine::ImportUserEntriesResult(
    const dict_import::WordMap& entries,
    std::wstring_view file_name,
    dict_import::ImportSummary& summary,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.ImportUserEntriesResult(entries, file_name, summary, user_dict_path);
}

HRESULT WubiEngine::ReadImportSourcesResult(dict_import::State& state) const {
    return dictionary_.ReadImportSourcesResult(state);
}

HRESULT WubiEngine::RenameImportSourceResult(std::wstring_view id, std::wstring_view name) {
    return dictionary_.RenameImportSourceResult(id, name);
}

HRESULT WubiEngine::ForgetImportSourceResult(std::wstring_view id) {
    return dictionary_.ForgetImportSourceResult(id);
}

HRESULT WubiEngine::RestoreUserDictionaryResult(
    const dict_import::WordMap& entries,
    const dict_import::State& imports,
    bool replace_existing) {
    return dictionary_
        .RestoreUserDictionaryResult(
            entries,
            imports,
            replace_existing);
}

bool WubiEngine::PinUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.PinUserEntry(code, word, user_dict_path);
}

HRESULT WubiEngine::PinUserEntryResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.PinUserEntryResult(code, word, user_dict_path);
}

bool WubiEngine::UnpinUserEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.UnpinUserEntry(code, word, user_dict_path);
}

HRESULT WubiEngine::UnpinUserEntryResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.UnpinUserEntryResult(code, word, user_dict_path);
}

bool WubiEngine::BlockSystemEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.BlockSystemEntry(code, word, user_dict_path);
}

HRESULT WubiEngine::BlockSystemEntryResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.BlockSystemEntryResult(code, word, user_dict_path);
}

bool WubiEngine::UnblockSystemEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.UnblockSystemEntry(code, word, user_dict_path);
}

HRESULT WubiEngine::UnblockSystemEntryResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.UnblockSystemEntryResult(code, word, user_dict_path);
}

bool WubiEngine::DeleteOrBlockUserOrSystemEntry(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& user_dict_path) {
    return dictionary_.DeleteOrBlockUserOrSystemEntry(code, word, user_dict_path);
}

bool WubiEngine::LoadPhraseFrequencies(const std::filesystem::path& file_path) {
    return dictionary_.LoadPhraseFrequencies(file_path);
}

bool WubiEngine::SavePhraseFrequencies(const std::filesystem::path& file_path) const {
    return dictionary_.SavePhraseFrequencies(file_path);
}

bool WubiEngine::PromoteUserPhraseFrequency(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& file_path) {
    return dictionary_.PromoteUserPhraseFrequency(code, word, file_path);
}

HRESULT WubiEngine::PromoteUserPhraseFrequencyResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& file_path) {
    return dictionary_.PromoteUserPhraseFrequencyResult(code, word, file_path);
}

bool WubiEngine::RemovePhraseFrequency(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& file_path) {
    return dictionary_.RemovePhraseFrequency(code, word, file_path);
}

HRESULT WubiEngine::RemovePhraseFrequencyResult(
    std::wstring_view code,
    std::wstring_view word,
    const std::filesystem::path& file_path) {
    return dictionary_.RemovePhraseFrequencyResult(code, word, file_path);
}

HRESULT WubiEngine::ClearPhraseFrequenciesResult(const std::filesystem::path& file_path) {
    return dictionary_.ClearPhraseFrequenciesResult(file_path);
}

HRESULT WubiEngine::SynchronizeUserDictionary(sync::InputBoundary boundary) {
    return dictionary_.SynchronizeUserDictionary(boundary);
}

HRESULT WubiEngine::SynchronizePhraseFrequencies(sync::InputBoundary boundary) {
    return dictionary_.SynchronizePhraseFrequencies(boundary);
}

HRESULT WubiEngine::PublishPrimaryDictionarySnapshotResult() {
    return dictionary_.PublishPrimaryDictionarySnapshotResult();
}

HRESULT WubiEngine::SynchronizePrimaryDictionary(sync::InputBoundary boundary) {
    return dictionary_.SynchronizePrimaryDictionary(boundary);
}

bool WubiEngine::SynchronizeCrossProcessChanges(sync::InputBoundary boundary) {
    return dictionary_.SynchronizeCrossProcessChanges(boundary);
}

void WubiEngine::PromotePhraseForCode(std::wstring_view code, std::wstring_view word) {
    dictionary_.PromotePhraseForCode(
        code,
        word,
        DataPersistenceTrace());
}

} // namespace qiqi
