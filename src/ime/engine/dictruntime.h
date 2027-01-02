// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ime/engine/dictstore.h"
#include "ime/engine/dict.h"
#include "common/config/cfgtypes.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

struct PrimaryDictLoadSummary {
    HRESULT hr = S_OK;
    size_t loaded_count = 0;
    bool used_fallback = false;
    bool retained_previous = false;
    bool primary_unavailable = false;
    bool extra_unavailable = false;
    std::shared_ptr<const WubiMappedDict> primary_dict;
    std::shared_ptr<const WubiMappedDict> extra_dict;
};

class DictionaryRuntime : public DictionaryStore {
public:
    static constexpr size_t kMaxCodeLength = 4;

    DictionaryRuntime() noexcept = default;

    bool LoadDictionaryFile(const std::filesystem::path& file_path);
    bool AttachMappedDictionary(std::shared_ptr<const WubiMappedDict> mapped);
    PrimaryDictLoadSummary LoadConfiguredPrimaryDictionaries(
        const QiQiConfig& config,
        const std::filesystem::path& module_dir,
        bool retain_existing_on_custom_failure = false,
        const std::filesystem::path& shared_primary_sync_directory = {});
    bool LoadDictionaryFromBinaryBuffer(std::vector<uint8_t> qdict_bytes);
    void ClearExternalDictionaries() noexcept { dictionary_state_.ClearMappedDictionaries(); }

    std::wstring LookupCharacterCode(std::wstring_view ch) const;
    std::wstring EncodePhraseWubi86(std::wstring_view phrase) const;
    bool AddUserPhrase(
        std::wstring_view phrase,
        const std::filesystem::path& user_dict_path = {});
    HRESULT QueueUserPhrase(std::wstring_view phrase, const trace::Context& persistence_trace);

    HRESULT PublishPrimaryDictionarySnapshotResult();
    HRESULT SynchronizePrimaryDictionary(sync::InputBoundary boundary);
    bool SynchronizeCrossProcessChanges(sync::InputBoundary boundary);

    const auto& MappedDictionaries() const noexcept {
        return dictionary_state_.ActiveDictionaries();
    }
    size_t MappedDictionaryCount() const noexcept {
        return dictionary_state_.ActiveDictionaries().size();
    }
    void SetSharedPrimaryDictionaryDirectory(std::filesystem::path directory) noexcept;
    bool HasModifiedPrimaryDictionary()
        const noexcept;
    bool HasModifiedMappedDictionary() const noexcept;

    void SetDynamicPhraseFreq(bool enabled) noexcept { dynamic_phrase_freq_ = enabled; }
    bool DynamicPhraseFreq() const noexcept { return dynamic_phrase_freq_; }
    void SetPrimaryDirectoryPublisher(DirectoryPublisher publisher) noexcept {
        primary_directory_publisher_ = publisher;
    }
    void PromotePhraseForCode(
        std::wstring_view code,
        std::wstring_view word,
        const trace::Context&
            persistence_trace =
                trace::Context{});

private:
    bool dynamic_phrase_freq_ = false;
};

} // namespace qiqi
