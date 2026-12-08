// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/storage/dictimports.h"

#include "common/platform/fileutil.h"
#include "common/log/logger.h"
#include "common/support/wubicode.h"

#include <bcrypt.h>
#include <gsl/gsl>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <tuple>
#include <filesystem>

namespace qiqi::dict_import {
namespace {

using Json = nlohmann::ordered_json;
struct InvalidMetadata {};

void Require(bool condition) {
    if (!condition) throw InvalidMetadata{};
}

HRESULT Invalid() noexcept {
    constexpr HRESULT error = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    std::ignore = log::CheckHResult(error, "Dictionary import metadata");
    return error;
}

std::wstring Wide(const Json& value) {
    Require(value.is_string());
    std::wstring text;
    Require(SUCCEEDED(Utf8ToWideResult(value.get_ref<const std::string&>(), text)));
    Require(text.find(L'\0') == std::wstring::npos);
    return text;
}

std::string Utf8(std::wstring_view text) {
    auto encoded = WideToUtf8(text);
    Require(text.empty() || !encoded.empty());
    return encoded;
}

uint64_t Number(const Json& value) {
    Require(value.is_number_unsigned() ||
        (value.is_number_integer() && value.get<int64_t>() >= 0));
    return value.get<uint64_t>();
}

std::wstring SourceId(const Json& value) {
    const auto text = Wide(value);
    GUID id{};
    Require(text.size() == 38 && SUCCEEDED(::CLSIDFromString(text.c_str(), &id)) && id != GUID_NULL);
    std::array<wchar_t, 39> canonical{};
    Require(::StringFromGUID2(id, canonical.data(), gsl::narrow_cast<int>(canonical.size())) != 0);
    return canonical.data();
}

EntrySet ReadEntries(const Json& value) {
    Require(value.is_array());
    EntrySet entries;
    for (const auto& item : value) {
        Require(item.is_object() && item.size() == 2);
        const auto code = Wide(item.at("code"));
        auto word = Wide(item.at("word"));
        Require(!word.empty() && !word.starts_with(L'^') && !word.starts_with(L'!') &&
            std::ranges::none_of(word, [](wchar_t ch) {
                return ch <= L' ' || ch == L'\x7f';
            }));
        const uint32_t packed = PackWubiCode(code);
        Require(packed != 0 && entries.insert({packed, std::move(word)}).second);
    }
    return entries;
}

Json WriteEntries(const EntrySet& entries) {
    Json items = Json::array();
    for (const auto& entry : entries) {
        items.push_back({
            {"code", Utf8(UnpackWubiCode(entry.code))},
            {"word", Utf8(entry.word)}});
    }
    return items;
}

Json EncodeState(const State& state, std::string fingerprint) {
    Json sources = Json::array();
    for (const auto& source : state.sources) {
        sources.push_back({
            {"id", Utf8(source.id)}, {"name", Utf8(source.name)},
            {"file_name", Utf8(source.file_name)}, {"fingerprint", source.fingerprint},
            {"first_import", source.first_import}, {"last_import", source.last_import},
            {"import_count", source.import_count}, {"valid_entries", source.valid_entries},
            {"entries", WriteEntries(source.entries)}});
    }
    return {
        {"format", "qiqiime-import-sources"}, {"version", 1},
        {"dictionary_fingerprint", std::move(fingerprint)},
        {"sources", std::move(sources)},
        {"protected_entries", WriteEntries(state.protected_entries)}};
}

} // namespace

bool IsFingerprint(std::string_view value) noexcept {
    return value.size() == 64 && std::ranges::all_of(value, [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

std::filesystem::path MetadataPath(const std::filesystem::path& dictionary_path) {
    if (dictionary_path.empty()) return {};
    auto path = dictionary_path;
    if (_wcsicmp(path.extension().c_str(), L".qsrc") == 0) path += L".qsrc";
    else path.replace_extension(L".qsrc");
    return path;
}

bool ValidName(std::wstring_view name) noexcept {
    return !name.empty() && name.size() <= 256 &&
        std::ranges::none_of(name, [](wchar_t ch) {
            return ch < L' ' || ch == L'\x7f';
        });
}

bool SameSource(const Source& source, std::wstring_view file_name, std::string_view fingerprint) noexcept {
    return source.fingerprint == fingerprint && file_name.size() <= 256 &&
        ::CompareStringOrdinal(source.file_name.data(), gsl::narrow_cast<int>(source.file_name.size()),
            file_name.data(), gsl::narrow_cast<int>(file_name.size()), TRUE) == CSTR_EQUAL;
}

std::string SerializeEntries(const WordMap& entries) {
    std::string text;
    for (const auto& [code, words] : entries) {
        const auto packed = WideToUtf8(UnpackWubiCode(code));
        for (const auto& word : words) {
            if (code != 0 && !word.empty()) {
                text += packed;
                text += ' ';
                text += WideToUtf8(word);
                text += '\n';
            }
        }
    }
    return text;
}

EntrySet LiveEntries(const WordMap& entries) {
    EntrySet live, blocked;
    for (const auto& [code, words] : entries) {
        for (const auto& word : words) {
            if (word.starts_with(L'!')) {
                blocked.insert({code, word.substr(1)});
            } else if (word.starts_with(L'^')) {
                live.insert({code, word.substr(1)});
            } else {
                live.insert({code, word});
            }
        }
    }
    for (const auto& entry : blocked) live.erase(entry);
    return live;
}

HRESULT Fingerprint(std::string_view text, std::string& output) {
    if (text.size() > (std::numeric_limits<ULONG>::max)()) return E_INVALIDARG;
    std::array<UCHAR, 32> digest{};
#pragma warning(suppress : 26492) // BCryptHash's input is read-only despite its PUCHAR signature.
    const NTSTATUS status = ::BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())),
        gsl::narrow_cast<ULONG>(text.size()), digest.data(), gsl::narrow_cast<ULONG>(digest.size()));
    if (!BCRYPT_SUCCESS(status)) {
        const HRESULT error = HRESULT_FROM_NT(status);
        std::ignore = log::CheckHResult(error, "BCryptHash(dictionary fingerprint)");
        return error;
    }
    constexpr char digits[] = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(64);
    for (const auto byte : digest) {
        encoded += gsl::at(digits, byte >> 4);
        encoded += gsl::at(digits, byte & 15);
    }
    output = std::move(encoded);
    return S_OK;
}

HRESULT ReadMetadata(std::string_view metadata, State& output) {
    try {
        metadata = StripUtf8Bom(metadata);
        State parsed;
        if (metadata.empty() || metadata.size() > kMaximumMetadataBytes) {
            output = std::move(parsed);
            return metadata.empty() ? S_OK : HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        }
        std::vector<std::set<std::string>> keys;
        const auto callback = [&keys](int depth, Json::parse_event_t event, Json& value) {
            Require(depth <= 8);
            if (event == Json::parse_event_t::object_start) keys.emplace_back();
            if (event == Json::parse_event_t::key) Require(keys.back().insert(value.get<std::string>()).second);
            if (event == Json::parse_event_t::object_end) keys.pop_back();
            return true;
        };
        const Json root = Json::parse(metadata, callback);
        Require(root.is_object() && root.size() == 5 &&
            root.at("format") == "qiqiime-import-sources" && Number(root.at("version")) == 1);
        parsed.dictionary_fingerprint = root.at("dictionary_fingerprint").get<std::string>();
        Require(IsFingerprint(parsed.dictionary_fingerprint));
        parsed.protected_entries = ReadEntries(root.at("protected_entries"));
        const auto& sources = root.at("sources");
        Require(sources.is_array() && sources.size() <= 4096);
        std::set<std::wstring> ids;
        for (const auto& item : sources) {
            Require(item.is_object() && item.size() == 9);
            Source source;
            source.id = SourceId(item.at("id"));
            source.name = Wide(item.at("name"));
            source.file_name = Wide(item.at("file_name"));
            source.fingerprint = item.at("fingerprint").get<std::string>();
            Require(ValidName(source.name) && ValidName(source.file_name) &&
                source.file_name.find_first_of(L"\\/") == std::wstring::npos &&
                IsFingerprint(source.fingerprint) && ids.insert(source.id).second);
            source.first_import = Number(item.at("first_import"));
            source.last_import = Number(item.at("last_import"));
            source.import_count = Number(item.at("import_count"));
            source.valid_entries = Number(item.at("valid_entries"));
            source.entries = ReadEntries(item.at("entries"));
            Require(source.first_import != 0 && source.last_import != 0 &&
                source.first_import <= INT64_MAX && source.last_import <= INT64_MAX &&
                source.import_count != 0 && source.valid_entries != 0 &&
                source.entries.size() <= source.valid_entries);
            Require(std::ranges::none_of(parsed.sources, [&](const Source& previous) {
                return SameSource(previous, source.file_name, source.fingerprint);
            }));
            parsed.sources.push_back(std::move(source));
        }
        parsed.present = true;
        output = std::move(parsed);
        return S_OK;
    } catch (const InvalidMetadata&) {
        return Invalid();
    } catch (const Json::exception&) {
        return Invalid();
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(E_OUTOFMEMORY, "Dictionary import metadata");
        return E_OUTOFMEMORY;
    }
}

HRESULT Reconcile(const WordMap& entries, State& state) {
    if (!state.present) return S_OK;
    std::string fingerprint;
    const HRESULT hashed = Fingerprint(SerializeEntries(entries), fingerprint);
    if (FAILED(hashed)) return hashed;
    const auto live = LiveEntries(entries);
    EntrySet attributed;
    for (auto& source : state.sources) {
        std::erase_if(source.entries, [&live](const Entry& entry) { return !live.contains(entry); });
        attributed.insert(source.entries.begin(), source.entries.end());
    }
    std::erase_if(state.protected_entries, [&live](const Entry& entry) { return !live.contains(entry); });
    for (const auto& entry : live) {
        if (!attributed.contains(entry)) state.protected_entries.insert(entry);
    }
    state.dictionary_fingerprint = std::move(fingerprint);
    return S_OK;
}

HRESULT ValidateDictionary(const WordMap& entries, const State& state) {
    if (!state.present) return S_OK;
    std::string fingerprint;
    const HRESULT hashed = Fingerprint(SerializeEntries(entries), fingerprint);
    if (FAILED(hashed)) return hashed;
    if (state.dictionary_fingerprint != fingerprint) return Invalid();
    const auto live = LiveEntries(entries);
    EntrySet accounted = state.protected_entries;
    for (const auto& source : state.sources) accounted.insert(source.entries.begin(), source.entries.end());
    if (accounted != live) return Invalid();
    return S_OK;
}

HRESULT EncodeMetadata(const WordMap& entries, const State& state, std::string& output) {
    try {
        if (!state.present) {
            output.clear();
            return S_OK;
        }
        std::string fingerprint;
        const HRESULT hashed = Fingerprint(SerializeEntries(entries), fingerprint);
        if (FAILED(hashed)) return hashed;
        auto text = EncodeState(state, std::move(fingerprint)).dump(2) + "\n";
        if (text.size() > kMaximumMetadataBytes) return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        State verified;
        const HRESULT parsed = ReadMetadata(text, verified);
        if (FAILED(parsed)) return parsed;
        const HRESULT valid = ValidateDictionary(entries, verified);
        if (FAILED(valid)) return valid;
        output = std::move(text);
        return S_OK;
    } catch (const InvalidMetadata&) {
        return Invalid();
    } catch (const Json::exception&) {
        return Invalid();
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(E_OUTOFMEMORY, "Encode dictionary import metadata");
        return E_OUTOFMEMORY;
    }
}

void Protect(State& state, const Entry& entry) {
    if (state.present) state.protected_entries.insert(entry);
}

void RemoveEntry(State& state, const Entry& entry) noexcept {
    state.protected_entries.erase(entry);
    for (auto& source : state.sources) source.entries.erase(entry);
}

void ForgetSource(State& state, std::wstring_view id) {
    for (const auto& source : state.sources) {
        if (source.id == id) state.protected_entries.insert(source.entries.begin(), source.entries.end());
    }
    std::erase_if(state.sources, [id](const Source& source) { return source.id == id; });
}

HRESULT PlanSourceRemoval(
    const WordMap& entries, const State& state, std::wstring_view id,
    const std::filesystem::path& dictionary_path, RemovalPlan& output) {
    const auto source = std::ranges::find(state.sources, id, &Source::id);
    if (!state.present || source == state.sources.end()) {
        constexpr HRESULT result = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        std::ignore = log::CheckHResult(result, "Import source removal preview");
        return result;
    }
    if (dictionary_path.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "Import source removal path");
        return E_INVALIDARG;
    }
    std::string metadata;
    HRESULT result = EncodeMetadata(entries, state, metadata);
    if (FAILED(result)) {
        std::ignore = log::CheckHResult(
            result, "Import source removal metadata");
        return result;
    }
    std::error_code error;
    const auto canonical = std::filesystem::weakly_canonical(dictionary_path, error);
    if (error) {
        result = HRESULT_FROM_WIN32(error.value());
        std::ignore = log::CheckHResult(result, "Import source removal path");
        return result;
    }
    const auto path_text = WideToUtf8(canonical.native());
    if (path_text.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "Import source removal path encoding");
        return E_INVALIDARG;
    }
    metadata += '\0';
    metadata += path_text;
    metadata += '\0';
    metadata += WideToUtf8(source->id);
    RemovalPlan plan;
    result = Fingerprint(metadata, plan.revision);
    if (FAILED(result)) {
        std::ignore = log::CheckHResult(
            result, "Import source removal revision");
        return result;
    }
    EntrySet shared;
    for (const auto& other : state.sources) {
        if (other.id != id) shared.insert(other.entries.begin(), other.entries.end());
    }
    for (const auto& entry : source->entries) {
        const auto words = entries.find(entry.code);
        const bool removable = !state.protected_entries.contains(entry) &&
            !shared.contains(entry) && words != entries.end() &&
            std::ranges::contains(words->second, entry.word) &&
            !std::ranges::contains(words->second, L"^" + entry.word);
        if (removable) plan.removable.insert(entry);
        else ++plan.retained;
    }
    output = std::move(plan);
    return S_OK;
}

HRESULT MergeMetadata(State& target, const State& incoming) {
    target.present = target.present || incoming.present;
    target.protected_entries.insert(incoming.protected_entries.begin(), incoming.protected_entries.end());
    for (const auto& source : incoming.sources) {
        auto existing = std::ranges::find(target.sources, source.id, &Source::id);
        if (existing != target.sources.end() && !SameSource(*existing, source.file_name, source.fingerprint)) {
            return Invalid();
        }
        if (existing == target.sources.end()) {
            existing = std::ranges::find_if(target.sources, [&](const Source& previous) {
                return SameSource(previous, source.file_name, source.fingerprint);
            });
        }
        if (existing == target.sources.end()) {
            target.sources.push_back(source);
        } else {
            existing->entries.insert(source.entries.begin(), source.entries.end());
            existing->first_import = std::min(existing->first_import, source.first_import);
            existing->last_import = std::max(existing->last_import, source.last_import);
            existing->import_count = std::max(existing->import_count, source.import_count);
        }
    }
    return S_OK;
}

} // namespace qiqi::dict_import
