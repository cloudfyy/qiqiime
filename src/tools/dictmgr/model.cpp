// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/dictmgr/model.h"
#include "common/config/configclient.h"
#include "common/storage/backup.h"
#include "common/support/dictcodec.h"
#include "common/config/config.h"
#include "common/platform/fileutil.h"
#include "common/log/logger.h"
#include "ime/engine/backup.h"
#include "ime/engine/dictpublish.h"

#include <gsl/gsl>
#include <algorithm>
#include <cwctype>
#include <format>
#include <map>

namespace qiqi::dict_manager {

namespace {

std::wstring NormalizeAsciiLower(std::wstring_view input) {
    std::wstring out;
    out.reserve(input.size());
    for (const wchar_t ch : input) {
        if (ch >= L'A' && ch <= L'Z') {
            out.push_back(gsl::narrow_cast<wchar_t>(ch - L'A' + L'a'));
        } else if (ch != L' ' && ch != L'\t') {
            out.push_back(ch);
        }
    }
    return out;
}

std::wstring TrimWhitespace(std::wstring_view input) {
    size_t first = 0;
    while (first < input.size() && (gsl::at(input, first) == L' ' || gsl::at(input, first) == L'\t' ||
                                    gsl::at(input, first) == L'\r' || gsl::at(input, first) == L'\n')) {
        ++first;
    }
    size_t last = input.size();
    while (last > first && (gsl::at(input, last - 1) == L' ' || gsl::at(input, last - 1) == L'\t' ||
                            gsl::at(input, last - 1) == L'\r' || gsl::at(input, last - 1) == L'\n')) {
        --last;
    }
    return std::wstring(input.substr(first, last - first));
}

} // namespace

void DictFilter::SetQuery(std::wstring_view query) {
    std::wstring normalized = TrimWhitespace(query);
    const bool code = !normalized.empty() && std::ranges::all_of(normalized, [](wchar_t ch) noexcept {
        return (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z');
    });
    if (code) normalized = NormalizeAsciiLower(normalized);
    query_ = std::move(normalized);
    search_code_ = code;
}

bool DictFilter::Matches(const DictRecord& record) const noexcept {
    return (source == DictEntrySource::All || record.source == source) &&
        (query_.empty() || (search_code_ ? record.code : record.word).find(query_) != std::wstring::npos);
}

void DictManagerModel::InitializePaths(
    const std::filesystem::path& module_dir,
    const std::filesystem::path& user_dict_path,
    const std::filesystem::path& phrase_freq_path) {
    module_dir_ = module_dir;
    const QiQiConfig cfg = LoadConfig();
    publish_user_dict_directory_ = user_dict_path.empty();
    if (!user_dict_path.empty()) {
        user_dict_path_ = user_dict_path;
    } else if (!cfg.user_dict_path.empty()) {
        user_dict_path_ = ResolveConfiguredDictionaryPath(module_dir_, cfg.user_dict_path);
    } else {
        user_dict_path_ = GetDefaultUserDictPath();
    }
    phrase_freq_path_ = !phrase_freq_path.empty() ? phrase_freq_path : GetDefaultPhraseFreqPath();
    ReloadAll();
}

void DictManagerModel::ReloadAll() {
    std::ignore = ReloadAllResult();
}

HRESULT DictManagerModel::ReloadAllResult() {
    const GUID activity_id = log::CreateActivityId();
    QIQI_LOG_ACT_START(log::Level::debug, log::Keyword::Dictionary, &activity_id, nullptr, "DictManagerModel::ReloadAll(begin)");
    runtime_ = DictionaryRuntime{};
    runtime_.SetDataBrokerEnabled(
        publish_user_dict_directory_ &&
        ShouldUseDataBrokerForAuthoritativeWrites());
    dictionary_publish::ConfigurePublishers(runtime_);
    HRESULT result = S_OK;
    const auto check = [&result](HRESULT error) {
        if (FAILED(error) && SUCCEEDED(result)) result = error;
    };
    const auto exists = [&check](const std::filesystem::path& path) {
        std::error_code ec;
        const bool present = std::filesystem::exists(path, ec);
        if (ec) check(HRESULT_FROM_WIN32(gsl::narrow_cast<DWORD>(ec.value())));
        return present && !ec;
    };

    QiQiConfig cfg = LoadConfig();
    if (publish_user_dict_directory_) {
        user_dict_path_ = cfg.user_dict_path.empty() ? GetDefaultUserDictPath() :
            ResolveConfiguredDictionaryPath(module_dir_, cfg.user_dict_path);
    }
    runtime_.SetDynamicPhraseFreq(true);

    const PrimaryDictLoadSummary primary_summary =
        runtime_.LoadConfiguredPrimaryDictionaries(cfg, module_dir_, false);
    active_primary_dict_ = primary_summary.used_fallback ? PrimaryDict::Jidian : cfg.primary_dict;
    const auto& primary_dictionary = runtime_.PrimaryDictionary();
    active_primary_dict_path_ = primary_dictionary
        ? primary_dictionary->SourcePath()
        : std::filesystem::path{};
    check(primary_summary.hr);

    runtime_.SetUserDictPath(user_dict_path_);
    if (!user_dict_path_.empty()) {
        std::string raw_utf8;
        const bool user_file_exists = exists(user_dict_path_);
        if (user_file_exists && !ReadFileToUtf8String(user_dict_path_, raw_utf8)) {
            check(E_FAIL);
        } else if (user_file_exists) {
            std::map<uint32_t, std::vector<std::wstring>> user_entries;
            WubiMappedDict::ParseTextDictEntries(Utf8ToWide(StripUtf8Bom(raw_utf8)), user_entries, true);
            for (const auto& [packed, words] : user_entries) {
                const std::wstring code = UnpackWubiCode(packed);
                for (const auto& w : words) {
                    if (w.starts_with(L'^') || w.starts_with(L'!')) {
                        continue;
                    }
                    runtime_.AddEntry(code, w);
                }
                for (auto it = words.rbegin(); it != words.rend(); ++it) {
                    if (it->starts_with(L'^') || it->starts_with(L'!')) {
                        runtime_.AddEntry(code, *it);
                    }
                }
            }
        }
        if (publish_user_dict_directory_) {
            check(dictionary_publish::InitializeUserSharing(runtime_));
        } else {
            check(runtime_.SynchronizeUserDictionary(
                sync::InputBoundary::NewInput));
        }
    }

    runtime_.SetPhraseFreqPath(phrase_freq_path_);
    if (!phrase_freq_path_.empty()) {
        if (exists(phrase_freq_path_) && !runtime_.LoadPhraseFrequencies(phrase_freq_path_)) check(E_FAIL);
        check(runtime_.SynchronizePhraseFrequencies(sync::InputBoundary::NewInput));
    }

    RebuildRecords();
    config_registry_sequence_ =
        HasConfigRegistrySubKeyOverride()
            ? QueryRegistryConfigSequence()
            : config::CachedRevision();
    QIQI_LOG_ACT_STOP(
        log::Level::info,
        log::Keyword::Dictionary,
        &activity_id,
        "DictManagerModel::ReloadAll(user={}, freq={}, system={})",
        user_entry_count_,
        phrase_freq_count_,
        system_entry_count_);
    return result;
}

bool DictManagerModel::PollExternalChanges() {
    const uint64_t reg_seq =
        HasConfigRegistrySubKeyOverride()
            ? QueryRegistryConfigSequence()
            : config::CachedRevision();
    if (reg_seq != 0 && reg_seq != config_registry_sequence_) {
        ReloadAll();
        return true;
    }

    const uint64_t prev_user_inc = runtime_.UserDictIncrementalSyncCount();
    const uint64_t prev_user_snap = runtime_.UserDictSnapshotSyncCount();
    const uint64_t prev_freq_inc = runtime_.PhraseFreqIncrementalSyncCount();
    const uint64_t prev_freq_snap = runtime_.PhraseFreqSnapshotSyncCount();

    std::ignore = runtime_.SynchronizeUserDictionary(sync::InputBoundary::NewInput);
    std::ignore = runtime_.SynchronizePhraseFrequencies(sync::InputBoundary::NewInput);

    if (runtime_.UserDictIncrementalSyncCount() != prev_user_inc ||
        runtime_.UserDictSnapshotSyncCount() != prev_user_snap ||
        runtime_.PhraseFreqIncrementalSyncCount() != prev_freq_inc ||
        runtime_.PhraseFreqSnapshotSyncCount() != prev_freq_snap) {
        RebuildRecords();
        return true;
    }
    return false;
}

bool DictManagerModel::SelectCustomPrimaryDictionary(const std::filesystem::path& custom_path) {
    return SUCCEEDED(SelectCustomPrimaryDictionaryResult(custom_path));
}

HRESULT DictManagerModel::SelectCustomPrimaryDictionaryResult(const std::filesystem::path& custom_path) {
    const std::filesystem::path resolved =
        ResolveConfiguredDictionaryPath(module_dir_, custom_path.wstring());
    const PrimaryDictValidationResult validation =
        WubiMappedDict::ValidateAndLoadPrimaryDictionary(resolved);
    if (validation && validation.diagnostics.invalid_lines != 0) {
        QIQI_LOG_CAT_WARN(log::Keyword::Dictionary,
            "Custom dictionary selection requires partial-load confirmation");
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    return SelectValidatedCustomPrimaryDictionary(custom_path, validation);
}

HRESULT DictManagerModel::SelectValidatedCustomPrimaryDictionary(
    const std::filesystem::path& custom_path, const PrimaryDictValidationResult& validation) {
    if (!validation) {
        const DWORD err = validation.win32_error != ERROR_SUCCESS
            ? validation.win32_error
            : ERROR_INVALID_DATA;
        QIQI_LOG_CAT_WARN(
            log::Keyword::Dictionary,
            "DictManagerModel::SelectCustomPrimaryDictionary rejected '{}' (status={}, error={})",
            WideToUtf8(custom_path.wstring()),
            static_cast<unsigned int>(validation.status),
            err);
        return HRESULT_FROM_WIN32(err);
    }

    QiQiConfig cfg = LoadConfig();
    cfg.primary_dict = PrimaryDict::Custom;
    cfg.primary_dict_path = custom_path.wstring();
    if (!SaveConfig(cfg)) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Dictionary,
            "DictManagerModel::SelectCustomPrimaryDictionary failed to persist configuration");
        return E_FAIL;
    }
    const HRESULT reloaded = ReloadAllResult();
    if (HasConfigRegistrySubKeyOverride()) return reloaded;
    const HRESULT published =
        runtime_.PublishPrimaryDictionarySnapshotResult();
    return FAILED(published) ? published : reloaded;
}

bool DictManagerModel::RestoreDefaultPrimaryDictionary() {
    return SUCCEEDED(RestoreDefaultPrimaryDictionaryResult());
}

HRESULT DictManagerModel::RestoreDefaultPrimaryDictionaryResult() {
    QiQiConfig cfg = LoadConfig();
    cfg.primary_dict = PrimaryDict::Jidian;
    if (!SaveConfig(cfg)) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Dictionary,
            "DictManagerModel::RestoreDefaultPrimaryDictionary failed to persist configuration");
        return E_FAIL;
    }
    const HRESULT reloaded = ReloadAllResult();
    if (HasConfigRegistrySubKeyOverride()) return reloaded;
    const HRESULT published =
        runtime_.PublishPrimaryDictionarySnapshotResult();
    return FAILED(published) ? published : reloaded;
}

void DictManagerModel::RebuildRecords() {
    records_.clear();
    user_entry_count_ = 0;
    pinned_entry_count_ = 0;
    blocked_entry_count_ = 0;
    phrase_freq_count_ = 0;
    system_entry_count_ = 0;
    uint64_t next_id = 1;

    for (const auto& [packed, words] : runtime_.PinnedEntries()) {
        const std::wstring code = UnpackWubiCode(packed);
        uint32_t rank = 1;
        for (const auto& w : words) {
            records_.push_back(DictRecord{
                next_id++, packed, code, w, DictEntrySource::Pinned, rank++});
            ++pinned_entry_count_;
        }
    }

    for (const auto& [packed, words] : runtime_.UserDictionaryEntries()) {
        const std::wstring code = UnpackWubiCode(packed);
        uint32_t rank = 1;
        for (const auto& w : words) {
            records_.push_back(DictRecord{
                next_id++, packed, code, w, DictEntrySource::UserDict, rank++});
            ++user_entry_count_;
        }
    }

    for (const auto& [packed, words] : runtime_.BlockedEntries()) {
        const std::wstring code = UnpackWubiCode(packed);
        uint32_t rank = 1;
        for (const auto& w : words) {
            records_.push_back(DictRecord{
                next_id++, packed, code, w, DictEntrySource::Blocked, rank++});
            ++blocked_entry_count_;
        }
    }

    for (const auto& [packed, words] : runtime_.PromotedPhrases()) {
        const std::wstring code = UnpackWubiCode(packed);
        uint32_t rank = 1;
        for (const auto& w : words) {
            records_.push_back(DictRecord{
                next_id++, packed, code, w, DictEntrySource::PhraseFreq, rank++});
            ++phrase_freq_count_;
        }
    }

    const auto& primary_dictionary = runtime_.PrimaryDictionary();
    if (primary_dictionary) {
        uint32_t last_code = 0;
        uint32_t rank = 1;
        std::wstring code_str;
        primary_dictionary->ForEachEntry(
            [&](uint32_t packed, std::wstring_view word) {
                if (packed != last_code) {
                    last_code = packed;
                    code_str = UnpackWubiCode(packed);
                    rank = 1;
                }
                records_.push_back(DictRecord{
                    next_id++, packed, code_str, std::wstring(word), DictEntrySource::PrimaryDict, rank++});
                ++system_entry_count_;
            });
    }

    const auto& extra_dictionary = runtime_.ExtraDictionary();
    if (extra_dictionary) {
        uint32_t last_code = 0;
        uint32_t rank = 1;
        std::wstring code_str;
        extra_dictionary->ForEachEntry(
            [&](uint32_t packed, std::wstring_view word) {
                if (packed != last_code) {
                    last_code = packed;
                    code_str = UnpackWubiCode(packed);
                    rank = 1;
                }
                records_.push_back(DictRecord{
                    next_id++, packed, code_str, std::wstring(word), DictEntrySource::ExtraDict, rank++});
                ++system_entry_count_;
            });
    }
}

const DictRecord* DictManagerModel::FindById(uint64_t id) const noexcept {
    if (id == 0) {
        return nullptr;
    }
    const auto it = std::lower_bound(
        records_.begin(),
        records_.end(),
        id,
        [](const DictRecord& rec, uint64_t target) noexcept { return rec.id < target; });
    return (it != records_.end() && it->id == id) ? &(*it) : nullptr;
}

const DictRecord* DictManagerModel::FindByIdentity(
    const DictRecordIdentity& identity) const noexcept {
    const auto found = std::ranges::find_if(
        records_,
        [&identity](const DictRecord& record) noexcept {
            return record.source == identity.source &&
                record.packed_code == identity.packed_code &&
                record.word == identity.word;
        });
    return found == records_.end()
        ? nullptr
        : &*found;
}

std::optional<DictRecordIdentity> DictManagerModel::FindIdentity(
    DictEntrySource source,
    std::wstring_view code,
    std::wstring_view word) const {
    const auto normalized_code = NormalizeAsciiLower(code);
    const uint32_t packed = PackWubiCode(normalized_code);
    const auto normalized_word = TrimWhitespace(word);
    if (packed == 0) return std::nullopt;
    const auto found = std::ranges::find_if(
        records_,
        [source, packed, &normalized_word](
            const DictRecord& record) noexcept {
            return record.source == source &&
                record.packed_code == packed &&
                record.word == normalized_word;
        });
    return found == records_.end()
        ? std::nullopt
        : std::optional{IdentityOf(*found)};
}

std::wstring DictManagerModel::ComputeAutoCode(std::wstring_view word) const {
    const std::wstring trimmed = TrimWhitespace(word);
    if (trimmed.empty()) {
        return {};
    }
    std::wstring code = runtime_.EncodePhraseWubi86(trimmed);
    if (code.empty()) {
        code = runtime_.LookupCharacterCode(trimmed);
    }
    return code;
}

bool DictManagerModel::AddOrUpdateUserEntry(std::wstring_view code, std::wstring_view word) {
    return SUCCEEDED(AddOrUpdateUserEntryResult(code, word));
}

HRESULT DictManagerModel::AddOrUpdateUserEntryResult(std::wstring_view code, std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    if (PackWubiCode(norm_code) == 0 || norm_word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "DictManager::AddOrUpdateUserEntry");
        return E_INVALIDARG;
    }
    const HRESULT hr = runtime_.AddUserEntryResult(norm_code, norm_word, user_dict_path_);
    if (FAILED(hr)) return hr;
    RebuildRecords();
    return S_OK;
}

bool DictManagerModel::ModifyUserEntry(
    std::wstring_view code, std::wstring_view old_word, std::wstring_view new_word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_old = TrimWhitespace(old_word);
    const std::wstring norm_new = TrimWhitespace(new_word);
    if (PackWubiCode(norm_code) == 0 || norm_old.empty() || norm_new.empty()) {
        return false;
    }
    if (!runtime_.ModifyUserEntry(norm_code, norm_old, norm_new, user_dict_path_)) {
        return false;
    }
    RebuildRecords();
    return true;
}

bool DictManagerModel::RemoveUserEntry(std::wstring_view code, std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    if (!runtime_.RemoveUserEntry(norm_code, norm_word, user_dict_path_)) {
        return false;
    }
    RebuildRecords();
    return true;
}

bool DictManagerModel::ReplaceUserEntry(
    std::wstring_view old_code, std::wstring_view old_word,
    std::wstring_view new_code, std::wstring_view new_word) {
    return SUCCEEDED(ReplaceUserEntryResult(old_code, old_word, new_code, new_word));
}

HRESULT DictManagerModel::ReplaceUserEntryResult(
    std::wstring_view old_code, std::wstring_view old_word,
    std::wstring_view new_code, std::wstring_view new_word) {
    const auto code = NormalizeAsciiLower(new_code);
    const auto word = TrimWhitespace(new_word);
    if (PackWubiCode(code) == 0 || word.empty()) {
        std::ignore = log::CheckHResult(E_INVALIDARG, "DictManager::ReplaceUserEntry");
        return E_INVALIDARG;
    }
    const HRESULT hr = runtime_.ReplaceUserEntryResult(old_code, old_word, code, word, user_dict_path_);
    if (FAILED(hr)) return hr;
    RebuildRecords();
    return S_OK;
}

bool DictManagerModel::PinUserEntry(std::wstring_view code, std::wstring_view word) {
    return SUCCEEDED(
        PinUserEntryResult(code, word));
}

HRESULT DictManagerModel::PinUserEntryResult(
    std::wstring_view code,
    std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    const HRESULT result =
        runtime_.PinUserEntryResult(
            norm_code,
            norm_word,
            user_dict_path_);
    if (FAILED(result)) return result;
    RebuildRecords();
    return result;
}

bool DictManagerModel::UnpinUserEntry(std::wstring_view code, std::wstring_view word) {
    return SUCCEEDED(
        UnpinUserEntryResult(code, word));
}

HRESULT DictManagerModel::UnpinUserEntryResult(
    std::wstring_view code,
    std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    const HRESULT result =
        runtime_.UnpinUserEntryResult(
            norm_code,
            norm_word,
            user_dict_path_);
    if (FAILED(result)) return result;
    RebuildRecords();
    return result;
}

bool DictManagerModel::BlockSystemEntry(std::wstring_view code, std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    if (!runtime_.BlockSystemEntry(norm_code, norm_word, user_dict_path_)) {
        return false;
    }
    RebuildRecords();
    return true;
}

bool DictManagerModel::UnblockSystemEntry(std::wstring_view code, std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    if (!runtime_.UnblockSystemEntry(norm_code, norm_word, user_dict_path_)) {
        return false;
    }
    RebuildRecords();
    return true;
}

bool DictManagerModel::DeleteOrBlockEntry(std::wstring_view code, std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    if (!runtime_.DeleteOrBlockUserOrSystemEntry(norm_code, norm_word, user_dict_path_)) {
        return false;
    }
    RebuildRecords();
    return true;
}

HRESULT DictManagerModel::DeleteRecordsResult(std::span<const DictRecord> records, size_t& out_processed_count) {
    out_processed_count = 0;
    HRESULT result = S_OK;
    for (const auto& record : records) {
        HRESULT hr = E_INVALIDARG;
        switch (record.source) {
        case DictEntrySource::UserDict:
            hr = runtime_.RemoveUserEntryResult(record.code, record.word, user_dict_path_);
            break;
        case DictEntrySource::Pinned:
            hr = runtime_.UnpinUserEntryResult(record.code, record.word, user_dict_path_);
            break;
        case DictEntrySource::Blocked:
            hr = runtime_.UnblockSystemEntryResult(record.code, record.word, user_dict_path_);
            break;
        case DictEntrySource::PhraseFreq:
            hr = runtime_.RemovePhraseFrequencyResult(record.code, record.word, phrase_freq_path_);
            break;
        case DictEntrySource::PrimaryDict:
        case DictEntrySource::ExtraDict:
            hr = runtime_.BlockSystemEntryResult(record.code, record.word, user_dict_path_);
            break;
        default:
            break;
        }
        if (log::CheckHResult(hr, "DictManager::DeleteRecord")) {
            ++out_processed_count;
        } else if (SUCCEEDED(result)) {
            result = hr;
        }
    }
    RebuildRecords();
    return result;
}

bool DictManagerModel::PromotePhraseFrequency(std::wstring_view code, std::wstring_view word) {
    return SUCCEEDED(PromotePhraseFrequencyResult(code, word));
}

HRESULT DictManagerModel::PromotePhraseFrequencyResult(std::wstring_view code, std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    const HRESULT hr = runtime_.PromoteUserPhraseFrequencyResult(norm_code, norm_word, phrase_freq_path_);
    if (FAILED(hr)) return hr;
    RebuildRecords();
    return hr;
}

bool DictManagerModel::RemovePhraseFrequency(std::wstring_view code, std::wstring_view word) {
    const std::wstring norm_code = NormalizeAsciiLower(code);
    const std::wstring norm_word = TrimWhitespace(word);
    if (!runtime_.RemovePhraseFrequency(norm_code, norm_word, phrase_freq_path_)) {
        return false;
    }
    RebuildRecords();
    return true;
}

bool DictManagerModel::ClearAllPhraseFrequencies() {
    return SUCCEEDED(
        ClearAllPhraseFrequenciesResult());
}

HRESULT DictManagerModel::ClearAllPhraseFrequenciesResult() {
    const HRESULT result =
        runtime_.ClearPhraseFrequenciesResult(
            phrase_freq_path_);
    if (FAILED(result)) return result;
    RebuildRecords();
    return result;
}

bool DictManagerModel::ImportUserEntriesFromFile(
    const std::filesystem::path& import_path, size_t& out_imported_count) {
    dict_import::ImportSummary summary;
    const HRESULT hr = ImportUserEntriesFromFileResult(import_path, summary);
    out_imported_count = summary.added;
    return SUCCEEDED(hr);
}

HRESULT DictManagerModel::ImportUserEntriesFromFileResult(
    const std::filesystem::path& import_path, dict_import::ImportSummary& summary) {
    summary = {};
    std::string raw_utf8;
    const HRESULT read = ReadFileToUtf8StringResult(import_path, raw_utf8);
    if (FAILED(read)) return read;
    std::wstring text;
    const HRESULT decoded = Utf8ToWideResult(StripUtf8Bom(raw_utf8), text);
    if (FAILED(decoded)) return decoded;
    std::map<uint32_t, std::vector<std::wstring>> parsed;
    DictionaryTextDiagnostics diagnostics;
    WubiMappedDict::ParseTextDictEntries(text, parsed, false, &diagnostics);
    if (parsed.empty()) {
        std::ignore = log::CheckHResult(HRESULT_FROM_WIN32(ERROR_INVALID_DATA), "Dictionary import entries");
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    const HRESULT imported = runtime_.ImportUserEntriesResult(
        parsed, import_path.filename().wstring(), summary, user_dict_path_);
    summary.invalid_lines = diagnostics.invalid_lines;
    std::ignore = log::CheckHResult(imported, "Dictionary import");
    RebuildRecords();
    return imported;
}

HRESULT DictManagerModel::ReadImportSourcesResult(dict_import::State& state) const {
    return runtime_.ReadImportSourcesResult(state);
}

HRESULT DictManagerModel::RenameImportSourceResult(std::wstring_view id, std::wstring_view name) {
    const HRESULT hr = runtime_.RenameImportSourceResult(id, TrimWhitespace(name));
    std::ignore = log::CheckHResult(hr, "Rename dictionary import source");
    if (SUCCEEDED(hr)) RebuildRecords();
    return hr;
}

HRESULT DictManagerModel::ForgetImportSourceResult(std::wstring_view id) {
    const HRESULT hr = runtime_.ForgetImportSourceResult(id);
    std::ignore = log::CheckHResult(hr, "Forget dictionary import source");
    if (SUCCEEDED(hr)) RebuildRecords();
    return hr;
}

HRESULT DictManagerModel::PreviewImportSourceRemovalResult(
    std::wstring_view id, dict_import::RemovalPlan& plan) const {
    const HRESULT result = runtime_.PreviewImportSourceRemovalResult(id, plan);
    std::ignore = log::CheckHResult(result, "Preview dictionary import source removal");
    return result;
}

HRESULT DictManagerModel::RemoveImportSourceEntriesResult(
    std::wstring_view id, std::string_view expected_revision) {
    const HRESULT removed = runtime_.RemoveImportSourceEntriesResult(id, expected_revision);
    std::ignore = log::CheckHResult(removed, "Remove dictionary import source entries");
    const HRESULT refreshed = ReloadAllResult();
    std::ignore = log::CheckHResult(refreshed, "Refresh dictionary after source removal");
    return FAILED(removed) ? removed : refreshed;
}

bool DictManagerModel::ExportRecordsToFile(
    const std::filesystem::path& export_path,
    std::span<const DictRecord> records) const {
    return SUCCEEDED(
        ExportRecordsToFileResult(
            export_path,
            records));
}

HRESULT DictManagerModel::ExportRecordsToFileResult(
    const std::filesystem::path& export_path,
    std::span<const DictRecord> records) const {
    if (export_path.empty()) return E_INVALIDARG;
    std::map<uint32_t, std::vector<std::wstring>> grouped;
    for (const auto& rec : records) {
        if (rec.packed_code != 0 && !rec.word.empty()) {
            AppendUniqueWord(grouped[rec.packed_code], rec.word);
        }
    }
    std::string out;
    for (const auto& [packed, words] : grouped) {
        const std::string code_utf8 = WideToUtf8(UnpackWubiCode(packed));
        for (const auto& w : words) {
            out += code_utf8;
            out.push_back(' ');
            out += WideToUtf8(w);
            out.push_back('\n');
        }
    }
    return WriteFileAtomicallyResult(
        export_path,
        codec::AsByteSpan(out));
}

HRESULT DictManagerModel::CreateBackupBundleResult(
    const std::filesystem::path& backup_path) const {
    try {
        CompleteBackup backup(
            module_dir_,
            user_dict_path_,
            phrase_freq_path_,
            publish_user_dict_directory_);
        return backup.CreateFileResult(backup_path);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR("CreateBackupBundleResult ran out of memory");
        return E_OUTOFMEMORY;
    } catch (...) {
        QIQI_LOG_ERROR("CreateBackupBundleResult failed unexpectedly");
        return E_UNEXPECTED;
    }
}

bool DictManagerModel::CreateBackupBundle(const std::filesystem::path& backup_path) const {
    return SUCCEEDED(CreateBackupBundleResult(backup_path));
}

BackupRestoreResult DictManagerModel::RestoreBackupBundle(
    const std::filesystem::path& backup_path,
    BackupConflictMode mode) {
    try {
        CompleteBackup backup(
            module_dir_,
            user_dict_path_,
            phrase_freq_path_,
            publish_user_dict_directory_);
        auto result = backup.RestoreFile(backup_path, mode);
        if (result.stage != BackupRestoreStage::Read &&
            result.stage != BackupRestoreStage::Validate) {
            const bool refresh_already_failed =
                FAILED(result.refresh_error);
            const HRESULT refresh = ReloadAllResult();
            if (FAILED(refresh)) {
                if (result.operations_failed == 0) {
                    result.stage = BackupRestoreStage::Refresh;
                    result.error = refresh;
                }
                if (!refresh_already_failed) {
                    result.refresh_error = refresh;
                    ++result.operations_failed;
                }
                result.status = result.operations_succeeded == 0 &&
                        !result.effects_possible
                    ? BackupRestoreStatus::Failed
                    : BackupRestoreStatus::Partial;
            } else if (result.operations_failed == 0) {
                result.refresh_error = S_OK;
                result.stage = BackupRestoreStage::Complete;
                result.status = BackupRestoreStatus::Success;
            }
        }
        return result;
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR("RestoreBackupBundle ran out of memory");
        BackupRestoreResult result;
        result.error = E_OUTOFMEMORY;
        return result;
    } catch (...) {
        QIQI_LOG_ERROR("RestoreBackupBundle failed unexpectedly");
        BackupRestoreResult result;
        result.error = E_UNEXPECTED;
        return result;
    }
}

bool DictManagerModel::RestoreBackupBundle(
    const std::filesystem::path& backup_path,
    BackupConflictMode mode,
    BackupRestoreSummary& out_summary) {
    const auto result = RestoreBackupBundle(backup_path, mode);
    out_summary = result.summary;
    return result.status == BackupRestoreStatus::Success;
}

std::wstring FormatRecordsForClipboard(std::span<const DictRecord> records) {
    std::wstring out;
    for (const auto& rec : records) {
        out += std::format(L"{}\t{}\r\n", rec.code, rec.word);
    }
    return out;
}

} // namespace qiqi::dict_manager
