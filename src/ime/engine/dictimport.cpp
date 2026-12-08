// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictruntime.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/dictmap.h"
#include "common/log/logger.h"

#include <algorithm>
#include <array>
#include <limits>

namespace qiqi {
namespace {

HRESULT NewSourceId(std::wstring& output) {
    GUID id{};
    const HRESULT created = ::CoCreateGuid(&id);
    if (FAILED(created)) return created;
    std::array<wchar_t, 39> text{};
    if (::StringFromGUID2(id, text.data(), gsl::narrow_cast<int>(text.size())) == 0) return E_UNEXPECTED;
    output = text.data();
    return S_OK;
}

uint64_t ImportTime() noexcept {
    FILETIME time{};
    ::GetSystemTimeAsFileTime(&time);
    return (static_cast<uint64_t>(time.dwHighDateTime) << 32) |
        time.dwLowDateTime;
}

} // namespace

HRESULT DictionaryStore::ReadImportSourcesResult(dict_import::State& state) const {
    dict_import::WordMap entries;
    return dictdetail::ReadUserDictionaryDocumentResult(user_dict_path_, entries, state);
}

HRESULT DictionaryStore::ImportUserEntriesResult(
    const dict_import::WordMap& incoming, std::wstring_view file_name, dict_import::ImportSummary& summary,
    const std::filesystem::path& user_dict_path) {
    summary = {};
    if (incoming.empty() || !dict_import::ValidName(file_name) ||
        file_name.find_first_of(L"\\/") != std::wstring_view::npos) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "ImportUserEntries input");
        return E_INVALIDARG;
    }
    if (data_broker_enabled_) {
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    UserDictionary,
            .operation =
                data::Operation::Import,
            .word =
                std::wstring(file_name),
            .entries = incoming,
        };
        data::Result result;
        const HRESULT applied =
            data::Apply(
                std::span(
                    &mutation, 1),
                result,
                trace::CreateContext());
        if (SUCCEEDED(applied)) {
            summary =
                result.import_summary;
            std::ignore =
                SynchronizeUserDictionary(
                    sync::InputBoundary::
                        NewInput);
        }
        return applied;
    }
    std::string fingerprint;
    const HRESULT hashed = dict_import::Fingerprint(dict_import::SerializeEntries(incoming), fingerprint);
    if (FAILED(hashed)) return hashed;
    const auto path = user_dict_path.empty() ? user_dict_path_ : user_dict_path;
    const HRESULT result = MutateUserDictionaryDocument(path, sync::Operation::Add, {}, true,
        [&](dict_import::WordMap& entries, dict_import::State& imports) -> HRESULT {
            const bool effects = summary.effects_possible;
            summary = {};
            summary.effects_possible = effects;
            const auto previous = dict_import::LiveEntries(entries);
            if (!imports.present) {
                imports.present = true;
                imports.protected_entries = previous;
            }
            auto found = std::ranges::find_if(imports.sources, [&](const dict_import::Source& source) {
                return dict_import::SameSource(source, file_name, fingerprint);
            });
            if (found == imports.sources.end()) {
                dict_import::Source source;
                const HRESULT created = NewSourceId(source.id);
                if (FAILED(created)) return created;
                source.file_name = file_name;
                source.name = std::filesystem::path(file_name).stem().wstring();
                source.fingerprint = fingerprint;
                source.first_import = ImportTime();
                for (const auto& [code, words] : incoming) source.valid_entries += words.size();
                imports.sources.push_back(std::move(source));
                found = imports.sources.end() - 1;
            } else {
                summary.reused_source = true;
            }
            if (found->import_count == (std::numeric_limits<uint64_t>::max)()) {
                return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
            }
            ++found->import_count;
            found->last_import = ImportTime();
            for (const auto& [code, words] : incoming) {
                for (const auto& word : words) {
                    const auto existing = entries.find(code);
                    if (existing != entries.end() &&
                        std::ranges::contains(existing->second, L"!" + word)) {
                        ++summary.blocked;
                        continue;
                    }
                    const dict_import::Entry key{code, word};
                    dictdetail::UpsertUserDictionaryToken(entries, code, word);
                    found->entries.insert(key);
                    ++summary.associated;
                    if (!previous.contains(key)) ++summary.added;
                }
            }
            return S_OK;
        }, &summary.effects_possible);
    if (FAILED(result)) return result;
    return SynchronizeUserDictionary(sync::InputBoundary::NewInput);
}

HRESULT DictionaryStore::RenameImportSourceResult(std::wstring_view id, std::wstring_view name) {
    if (!dict_import::ValidName(name)) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "RenameImportSource name");
        return E_INVALIDARG;
    }
    if (data_broker_enabled_) {
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    UserDictionary,
            .operation =
                data::Operation::
                    RenameImportSource,
            .word =
                std::wstring(id),
            .replacement_word =
                std::wstring(name),
        };
        const HRESULT applied =
            data::Apply(
                std::span(
                    &mutation, 1),
                trace::CreateContext());
        if (SUCCEEDED(applied)) {
            std::ignore =
                SynchronizeUserDictionary(
                    sync::InputBoundary::
                        NewInput);
        }
        return applied;
    }
    const HRESULT result = MutateUserDictionaryDocument(user_dict_path_, sync::Operation::Add, {}, true,
        [&](dict_import::WordMap&, dict_import::State& imports) -> HRESULT {
            const auto source = std::ranges::find(imports.sources, id, &dict_import::Source::id);
            if (source == imports.sources.end()) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            source->name = name;
            return S_OK;
        });
    if (FAILED(result)) return result;
    return SynchronizeUserDictionary(sync::InputBoundary::NewInput);
}

HRESULT DictionaryStore::ForgetImportSourceResult(std::wstring_view id) {
    if (data_broker_enabled_) {
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    UserDictionary,
            .operation =
                data::Operation::
                    ForgetImportSource,
            .word =
                std::wstring(id),
        };
        const HRESULT applied =
            data::Apply(
                std::span(
                    &mutation, 1),
                trace::CreateContext());
        if (SUCCEEDED(applied)) {
            std::ignore =
                SynchronizeUserDictionary(
                    sync::InputBoundary::
                        NewInput);
        }
        return applied;
    }
    const HRESULT result = MutateUserDictionaryDocument(user_dict_path_, sync::Operation::Remove, {}, true,
        [id](dict_import::WordMap&, dict_import::State& imports) -> HRESULT {
            if (std::ranges::find(imports.sources, id, &dict_import::Source::id) == imports.sources.end()) {
                return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            }
            dict_import::ForgetSource(imports, id);
            return S_OK;
        });
    if (FAILED(result)) return result;
    return SynchronizeUserDictionary(sync::InputBoundary::NewInput);
}

HRESULT DictionaryStore::PreviewImportSourceRemovalResult(
    std::wstring_view id, dict_import::RemovalPlan& plan) const {
    dict_import::WordMap entries;
    dict_import::State imports;
    const HRESULT read = dictdetail::ReadUserDictionaryDocumentResult(user_dict_path_, entries, imports);
    if (FAILED(read)) return read;
    return dict_import::PlanSourceRemoval(entries, imports, id, user_dict_path_, plan);
}

HRESULT DictionaryStore::RemoveImportSourceEntriesResult(
    std::wstring_view id, std::string_view expected_revision) {
    if (!dict_import::IsFingerprint(expected_revision)) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "RemoveImportSourceEntries preview");
        return E_INVALIDARG;
    }
    if (data_broker_enabled_) {
        const data::Mutation mutation{
            .kind = data::Kind::UserDictionary,
            .operation = data::Operation::RemoveImportSourceEntries,
            .word = std::wstring(id),
            .metadata = std::string(expected_revision),
        };
        const HRESULT applied = data::Apply(std::span(&mutation, 1), trace::CreateContext());
        if (FAILED(applied)) return applied;
        return SynchronizeUserDictionary(sync::InputBoundary::NewInput);
    }
    const HRESULT result = MutateUserDictionaryDocument(user_dict_path_, sync::Operation::Remove, {}, true,
        [&](dict_import::WordMap& entries, dict_import::State& imports) -> HRESULT {
            dict_import::RemovalPlan current;
            const HRESULT planned = dict_import::PlanSourceRemoval(entries, imports, id, user_dict_path_, current);
            if (FAILED(planned)) return planned;
            if (current.revision != expected_revision) {
                constexpr HRESULT conflict = HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
                std::ignore = log::CheckHResult(conflict, "RemoveImportSourceEntries changed preview");
                return conflict;
            }
            for (const auto& entry : current.removable) {
                dictdetail::EraseWordFromCodeMap(entries, entry.code, entry.word);
            }
            std::erase_if(imports.sources, [id](const dict_import::Source& source) { return source.id == id; });
            return S_OK;
        });
    if (FAILED(result)) return result;
    return SynchronizeUserDictionary(sync::InputBoundary::NewInput);
}

HRESULT DictionaryStore::RestoreUserDictionaryResult(
    const dict_import::WordMap& incoming,
    const dict_import::State& incoming_imports,
    bool replace_existing) {
    const HRESULT valid = dict_import::ValidateDictionary(incoming, incoming_imports);
    if (FAILED(valid)) return valid;
    if (data_broker_enabled_) {
        std::string metadata;
        const HRESULT encoded =
            dict_import::EncodeMetadata(
                incoming,
                incoming_imports,
                metadata);
        if (FAILED(encoded)) {
            return encoded;
        }
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    UserDictionary,
            .operation =
                data::Operation::Restore,
            .entries = incoming,
            .metadata =
                std::move(metadata),
            .replace_existing =
                replace_existing,
        };
        const HRESULT applied =
            data::Apply(
                std::span(
                    &mutation, 1),
                trace::CreateContext());
        if (SUCCEEDED(applied)) {
            std::ignore =
                SynchronizeUserDictionary(
                    sync::InputBoundary::
                        NewInput);
        }
        return applied;
    }
    const HRESULT result = MutateUserDictionaryDocument(user_dict_path_, sync::Operation::Add, {}, true,
        [&](dict_import::WordMap& entries, dict_import::State& imports) -> HRESULT {
            if (replace_existing) {
                entries = incoming;
                imports = incoming_imports;
                return S_OK;
            }
            if (!imports.present && incoming_imports.present) {
                imports.present = true;
                imports.protected_entries = dict_import::LiveEntries(entries);
            }
            const auto restore_token = [&](uint32_t code, std::wstring_view token) {
                dictdetail::UpsertUserDictionaryToken(entries, code, token);
                if (!incoming_imports.present && imports.present) {
                    const bool blocked = token.starts_with(L'!');
                    if (blocked || token.starts_with(L'^')) token.remove_prefix(1);
                    const dict_import::Entry entry{code, std::wstring(token)};
                    if (blocked) dict_import::RemoveEntry(imports, entry);
                    else dict_import::Protect(imports, entry);
                }
            };
            for (const auto& [code, words] : incoming) {
                for (const auto& word : words) {
                    if (!word.starts_with(L'^') && !word.starts_with(L'!')) {
                        restore_token(code, word);
                    }
                }
                for (auto it = words.rbegin(); it != words.rend(); ++it) {
                    if (it->starts_with(L'^') || it->starts_with(L'!')) {
                        restore_token(code, *it);
                    }
                }
            }
            return dict_import::MergeMetadata(imports, incoming_imports);
        });
    if (FAILED(result)) return result;
    return SynchronizeUserDictionary(sync::InputBoundary::NewInput);
}

} // namespace qiqi
