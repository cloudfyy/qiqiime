// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi::dict_import {

using WordMap = std::map<uint32_t, std::vector<std::wstring>>;

struct Entry {
    uint32_t code = 0;
    std::wstring word;
    auto operator<=>(const Entry&) const = default;
};

using EntrySet = std::set<Entry>;

struct Source {
    std::wstring id;
    std::wstring name;
    std::wstring file_name;
    std::string fingerprint;
    uint64_t first_import = 0;
    uint64_t last_import = 0;
    uint64_t import_count = 0;
    uint64_t valid_entries = 0;
    EntrySet entries;
};

struct State {
    bool present = false;
    std::string dictionary_fingerprint;
    std::vector<Source> sources;
    EntrySet protected_entries;
};

struct ImportSummary {
    size_t added = 0;
    size_t associated = 0;
    size_t blocked = 0;
    size_t invalid_lines = 0;
    bool reused_source = false;
    bool effects_possible = false;
};

struct RemovalPlan {
    EntrySet removable;
    size_t retained = 0;
    std::string revision;
};

inline constexpr size_t kMaximumMetadataBytes = 64 * 1024 * 1024;

template <typename Action>
void ForEachUserDictionaryTokenInReplayOrder(
    const std::vector<std::wstring>& tokens,
    Action&& action) {
    for (const auto& token : tokens) {
        if (!token.starts_with(L'^') &&
            !token.starts_with(L'!')) {
            action(token);
        }
    }
    // Pin/block mutations insert at the front, so replay marker tokens in reverse.
    for (auto iterator = tokens.rbegin();
         iterator != tokens.rend(); ++iterator) {
        if (iterator->starts_with(L'^') ||
            iterator->starts_with(L'!')) {
            action(*iterator);
        }
    }
}

std::filesystem::path MetadataPath(const std::filesystem::path& dictionary_path);
std::string SerializeEntries(const WordMap& entries);
EntrySet LiveEntries(const WordMap& entries);
HRESULT Fingerprint(std::string_view text, std::string& output);
bool IsFingerprint(std::string_view value) noexcept;
HRESULT ReadMetadata(std::string_view metadata, State& output);
HRESULT EncodeMetadata(const WordMap& entries, const State& state, std::string& output);
HRESULT ValidateDictionary(const WordMap& entries, const State& state);
HRESULT Reconcile(const WordMap& entries, State& state);
bool SameSource(const Source& source, std::wstring_view file_name, std::string_view fingerprint) noexcept;
bool ValidName(std::wstring_view name) noexcept;
void Protect(State& state, const Entry& entry);
void RemoveEntry(State& state, const Entry& entry) noexcept;
void ForgetSource(State& state, std::wstring_view id);
HRESULT PlanSourceRemoval(
    const WordMap& entries, const State& state, std::wstring_view id,
    const std::filesystem::path& dictionary_path, RemovalPlan& output);
HRESULT MergeMetadata(State& target, const State& incoming);

} // namespace qiqi::dict_import
