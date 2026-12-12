// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictruntime.h"
#include "common/platform/appcontainer.h"
#include "common/platform/datapath.h"
#include "common/platform/fileutil.h"
#include "common/log/logger.h"
#include "common/sync/sharedsnapshot.h"
#include "common/support/comobj.h"

#include <gsl/gsl>
#include <algorithm>
#include <atomic>
#include <system_error>
#include <utility>
#include <limits>

namespace qiqi {
namespace dictdetail {

HRESULT ValidatePrimaryDictionaryBytes(
    const std::filesystem::path& target,
    bool binary,
    std::span<const uint8_t> bytes) {
    try {
        if (target.empty() ||
            bytes.empty()) {
            return E_INVALIDARG;
        }
        std::filesystem::path
            final_path = target;
        final_path.replace_extension(
            binary ? L".qdict"
                   : L".txt");
        static std::atomic<uint64_t>
            validation_sequence{};
        auto validation_path =
            final_path;
        validation_path
            .replace_extension();
        validation_path +=
            L"-validate-" +
            std::to_wstring(
                ::GetCurrentProcessId()) +
            L"-" +
            std::to_wstring(
                ::GetTickCount64()) +
            L"-" +
            std::to_wstring(
                validation_sequence
                    .fetch_add(
                        1,
                        std::memory_order_relaxed));
        validation_path +=
            binary ? L".qdict"
                   : L".txt";
        bool cleanup_needed =
            true;
        const auto cleanup =
            gsl::finally(
                [&]() noexcept {
                    if (cleanup_needed) {
                        std::error_code
                            error;
                        std::filesystem::
                            remove(
                                validation_path,
                                error);
                        if (error) {
                            QIQI_LOG_WARN(
                                "Primary dictionary validation cleanup failed (error={})",
                                error.value());
                        }
                    }
                });
        const HRESULT written =
            WriteFileAtomicallyResult(
                validation_path,
                bytes);
        if (FAILED(written)) {
            return written;
        }
        {
            const auto validation =
                WubiMappedDict::
                    ValidateAndLoadPrimaryDictionary(
                        validation_path);
            if (!validation ||
                validation.diagnostics
                        .invalid_lines !=
                    0) {
                return HRESULT_FROM_WIN32(
                    validation
                                    .win32_error !=
                            ERROR_SUCCESS
                        ? validation
                              .win32_error
                        : ERROR_INVALID_DATA);
            }
        }
        std::error_code error;
        std::filesystem::remove(
            validation_path,
            error);
        if (error) {
            return HRESULT_FROM_WIN32(
                gsl::narrow_cast<DWORD>(
                    error.value()));
        }
        cleanup_needed = false;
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
                "ValidatePrimaryDictionaryBytes");
        return E_UNEXPECTED;
    }
}

} // namespace qiqi::dictdetail

namespace {

HRESULT RestorePrimaryDictionaryFile(
    const std::filesystem::path& target,
    bool binary,
    std::span<const uint8_t> bytes,
    std::filesystem::path&
        restored_path) {
    try {
        const HRESULT validated =
            dictdetail::
                ValidatePrimaryDictionaryBytes(
                    target,
                    binary,
                    bytes);
        if (FAILED(validated)) {
            return validated;
        }
        auto final_path = target;
        final_path.replace_extension(
            binary ? L".qdict"
                   : L".txt");
        const HRESULT written =
            WriteFileAtomicallyResult(
                final_path,
                bytes);
        if (FAILED(written)) {
            return written;
        }
        WubiMappedDict::
            InvalidateProcessCacheForPath(
                final_path);
        restored_path =
            std::move(final_path);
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
                "RestorePrimaryDictionaryFile");
        return E_UNEXPECTED;
    }
}

} // namespace

bool DictionaryRuntime::LoadDictionaryFromBinaryBuffer(std::vector<uint8_t> qdict_bytes) {
    auto mapped = WubiMappedDict::LoadFromBinaryBuffer(std::move(qdict_bytes));
    if (!mapped) {
        return false;
    }
    dictionary_state_.ActiveDictionaries().push_back(std::move(mapped));
    return true;
}

bool DictionaryRuntime::AttachMappedDictionary(std::shared_ptr<const WubiMappedDict> mapped) {
    if (!mapped || !mapped->IsValid()) {
        return false;
    }
    auto& dictionaries = dictionary_state_.ActiveDictionaries();
    if (std::find(dictionaries.begin(), dictionaries.end(), mapped) == dictionaries.end()) {
        QIQI_LOG_INFO("Attached external dictionary '{}' ({} codes, {} words, mapped={})",
                      WideToUtf8(mapped->SourcePath().wstring()),
                      mapped->CodeCount(),
                      mapped->WordCount(),
                      mapped->IsMemoryMapped());
        dictionaries.push_back(std::move(mapped));
    }
    return true;
}

bool DictionaryRuntime::LoadDictionaryFile(const std::filesystem::path& file_path) {
    auto mapped = WubiMappedDict::LoadFromTextOrCache(file_path);
    if (!mapped) {
        QIQI_LOG_WARN("Failed to load or map external dictionary file: {}",
                      WideToUtf8(file_path.wstring()));
        return false;
    }
    return AttachMappedDictionary(std::move(mapped));
}

HRESULT DictionaryRuntime::PublishPrimaryDictionarySnapshotResult() {
    if (DataBrokerEnabled()) {
        const data::Mutation mutation{
            .kind =
                data::Kind::
                    PrimaryDictionary,
            .operation =
                data::Operation::
                    Publish,
        };
        const HRESULT applied =
            ApplyDataMutations(
                std::span(
                    &mutation, 1),
                trace::CreateContext());
        if (SUCCEEDED(applied)) {
            primary_dict_publication_pending_ =
                false;
        }
        return applied;
    }
    constexpr SharedDictionaryKind kind =
        SharedDictionaryKind::SystemPrimaryDictionary;
    if (IsProcessAppContainer()) return E_ACCESSDENIED;
    primary_dict_publication_pending_ = true;
    if (!primary_dict_is_custom_ || !dictionary_state_.PrimaryDictionary()) {
        if (!primary_directory_publisher_) {
            return HRESULT_FROM_WIN32(ERROR_NOT_READY);
        }
        const HRESULT cleared = primary_directory_publisher_({});
        if (SUCCEEDED(cleared)) {
            primary_dict_published_hash_ = 0;
            primary_dict_publication_pending_ = false;
        }
        return cleared;
    }
    const auto image = dictionary_state_.PrimaryDictionary()->BinaryImage();
    if (image.empty()) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    const uint64_t hash = codec::ComputeFnv1a64(image);
    const auto directory = shared_snapshot::DefaultDirectory(kind);
    if (directory.empty()) return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
    if (hash != primary_dict_published_hash_) {
        HRESULT published = HRESULT_FROM_WIN32(ERROR_RETRY);
        for (int attempt = 0;
             attempt <
             sync::kMaxPublishAttempts;
             ++attempt) {
            published = shared_snapshot::PublishBytes(
                kind, directory, image, primary_dict_sync_version_);
            if (published != HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH)) break;
            ::SwitchToThread();
        }
        if (!log::CheckHResult(
                published, "PublishPrimaryDictionarySnapshot::bytes")) return published;
    }
    if (!primary_directory_publisher_) {
        return HRESULT_FROM_WIN32(ERROR_NOT_READY);
    }
    const HRESULT announced = primary_directory_publisher_(directory);
    if (!log::CheckHResult(
            announced, "PublishPrimaryDictionarySnapshot::directory")) return announced;
    primary_dict_published_hash_ = hash;
    primary_dict_publication_pending_ = false;
    return S_OK;
}

HRESULT DictionaryStore::
    RestorePrimaryDictionaryResult(
        bool binary,
        std::span<const uint8_t> bytes,
        const std::filesystem::path&
            fallback_path,
        std::filesystem::path&
            restored_path) {
    restored_path.clear();
    if (bytes.empty()) {
        return E_INVALIDARG;
    }
    try {
        if (DataBrokerEnabled()) {
            const data::Mutation
                mutation{
                    .kind =
                        data::Kind::
                            PrimaryDictionary,
                    .operation =
                        data::Operation::
                            Restore,
                    .bytes =
                        {bytes.begin(),
                         bytes.end()},
                    .binary = binary,
                };
            data::Result result;
            const HRESULT applied =
                ApplyDataMutations(
                    std::span(
                        &mutation, 1),
                    result,
                    trace::
                        CreateContext());
            if (FAILED(applied)) {
                return applied;
            }
            if (result
                    .primary_dictionary_path
                    .empty()) {
                return E_UNEXPECTED;
            }
            restored_path =
                result
                    .primary_dictionary_path;
            return S_OK;
        }
        if (IsProcessAppContainer()) {
            return E_ACCESSDENIED;
        }
        return RestorePrimaryDictionaryFile(
            fallback_path,
            binary,
            bytes,
            restored_path);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    }
}

PrimaryDictLoadSummary DictionaryRuntime::LoadConfiguredPrimaryDictionaries(
    const QiQiConfig& config,
    const std::filesystem::path& module_dir,
    bool retain_existing_on_custom_failure,
    const std::filesystem::path& shared_primary_sync_directory) {
    PrimaryDictLoadSummary summary{};
    const auto prev_primary = dictionary_state_.PrimaryDictionary();
    const auto prev_extra = dictionary_state_.ExtraDictionary();
    const bool previous_custom = primary_dict_is_custom_;
    bool retry_shared_primary_snapshot = false;

    PrimaryDict effective_primary = config.primary_dict;
    if (config.primary_dict == PrimaryDict::Custom) {
        if (config.primary_dict_path.empty()) {
            summary.used_fallback = true;
            effective_primary = PrimaryDict::Jidian;
            QIQI_LOG_CAT_WARN(
                log::Keyword::Dictionary,
                "PrimaryDict::Custom configured with empty PrimaryDictPath; falling back to bundled Jidian primary dictionary");
        } else {
            const auto shared_snapshot_path =
                shared_snapshot::SnapshotPath(
                    SharedDictionaryKind::SystemPrimaryDictionary,
                    shared_primary_sync_directory);
            const std::filesystem::path custom_path = !shared_primary_sync_directory.empty()
                ? shared_snapshot_path
                : (IsProcessAppContainer()
                    ? std::filesystem::path{}
                    : ResolveConfiguredDictionaryPath(module_dir, config.primary_dict_path));
            if (custom_path.empty()) {
                summary.used_fallback = true;
                summary.hr = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
                QIQI_LOG_CAT_WARN(log::Keyword::Dictionary,
                    "Replacement system primary dictionary unavailable to AppContainer: no shared snapshot directory");
                effective_primary = PrimaryDict::Jidian;
            } else {
            if (!shared_primary_sync_directory.empty()) {
                retry_shared_primary_snapshot = true;
            }
            std::shared_ptr<const WubiMappedDict> selected_dictionary;
            HRESULT selected_error = S_OK;
            if (!shared_primary_sync_directory.empty()) {
                std::vector<uint8_t> snapshot;
                selected_error = shared_snapshot::ReadSnapshot(
                    SharedDictionaryKind::SystemPrimaryDictionary,
                    shared_primary_sync_directory,
                    snapshot);
                if (SUCCEEDED(selected_error)) {
                    selected_dictionary =
                        WubiMappedDict::LoadFromBinaryBuffer(
                            std::move(snapshot));
                    if (!selected_dictionary) {
                        selected_error =
                            HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                    }
                }
            } else {
                const PrimaryDictValidationResult validation =
                    WubiMappedDict::ValidateAndLoadPrimaryDictionary(
                        custom_path);
                selected_dictionary = validation.dictionary;
                if (!validation) {
                    const DWORD err =
                        validation.win32_error != ERROR_SUCCESS
                            ? validation.win32_error
                            : ERROR_INVALID_DATA;
                    selected_error = HRESULT_FROM_WIN32(err);
                }
            }
            if (selected_dictionary) {
                ClearExternalDictionaries();
                if (AttachMappedDictionary(selected_dictionary)) {
                    dictionary_state_.PrimaryDictionary() = selected_dictionary;
                    primary_dict_is_custom_ = true;
                    SetSharedPrimaryDictionaryDirectory(shared_primary_sync_directory);
                    summary.primary_dict = selected_dictionary;
                    summary.loaded_count = 1;
                    return summary;
                }
                summary.hr = E_FAIL;
            } else {
                summary.hr = selected_error;
            }

            summary.used_fallback = true;
            if (retain_existing_on_custom_failure && prev_primary) {
                if (!shared_primary_sync_directory.empty()) {
                    primary_dict_sync_directory_ =
                        shared_primary_sync_directory;
                    primary_dict_sync_version_ = {};
                }
                ClearExternalDictionaries();
                if (AttachMappedDictionary(prev_primary)) {
                    dictionary_state_.PrimaryDictionary() = prev_primary;
                    summary.primary_dict = prev_primary;
                    summary.loaded_count = 1;
                }
                if (prev_extra && AttachMappedDictionary(prev_extra)) {
                    dictionary_state_.ExtraDictionary() = prev_extra;
                    summary.extra_dict = prev_extra;
                    ++summary.loaded_count;
                }
                summary.retained_previous = true;
                primary_dict_is_custom_ = previous_custom;
                QIQI_LOG_CAT_WARN(
                    log::Keyword::Dictionary,
                    "Custom primary dictionary '{}' unavailable (hr=0x{:08X}); retained previously active primary dictionary",
                    WideToUtf8(custom_path.wstring()),
                    gsl::narrow_cast<unsigned int>(summary.hr));
                return summary;
            }

            QIQI_LOG_CAT_WARN(
                log::Keyword::Dictionary,
                "Custom primary dictionary '{}' unavailable (hr=0x{:08X}); falling back to bundled Jidian primary dictionary",
                WideToUtf8(custom_path.wstring()),
                gsl::narrow_cast<unsigned int>(summary.hr));
            effective_primary = PrimaryDict::Jidian;
            }
        }
    }

    ClearExternalDictionaries();
    primary_dict_is_custom_ = false;
    if (retry_shared_primary_snapshot) {
        primary_dict_sync_directory_ = shared_primary_sync_directory;
        primary_dict_sync_version_ = {};
    } else {
        primary_dict_sync_directory_.clear();
        if (IsProcessAppContainer()) primary_dict_sync_version_ = {};
    }
    if (module_dir.empty()) {
        return summary;
    }

    for (const auto& source : GetBundledDictionaryLoadPlan(effective_primary, config.enable_jidian_extra)) {
        const auto failed = [&](HRESULT error) {
            if (SUCCEEDED(summary.hr)) summary.hr = error;
            if (source.role == DictionarySourceRole::Primary) {
                summary.primary_unavailable = true;
            } else {
                summary.extra_unavailable = true;
            }
            std::ignore = log::CheckHResult(error, "LoadConfiguredPrimaryDictionaries::bundled");
        };
        const std::filesystem::path path = ResolveBundledDataFile(module_dir, source.file_name);
        std::error_code ec;
        const bool present = std::filesystem::exists(path, ec);
        if (ec) {
            const HRESULT stat_hr = HRESULT_FROM_WIN32(gsl::narrow_cast<DWORD>(ec.value()));
            failed(stat_hr);
            continue;
        }
        if (!present) {
            if (source.role == DictionarySourceRole::Primary) {
                summary.primary_unavailable = true;
            } else {
                summary.extra_unavailable = true;
            }
            continue;
        }
        auto dict = WubiMappedDict::LoadFromTextOrCache(path);
        if (!dict || !AttachMappedDictionary(dict)) {
            failed(E_FAIL);
            continue;
        }
        if (source.role == DictionarySourceRole::Primary) {
            dictionary_state_.PrimaryDictionary() = dict;
            summary.primary_dict = std::move(dict);
        } else {
            dictionary_state_.ExtraDictionary() = dict;
            summary.extra_dict = std::move(dict);
        }
        ++summary.loaded_count;
    }
    return summary;
}

void DictionaryRuntime::SetSharedPrimaryDictionaryDirectory(std::filesystem::path directory) noexcept {
    if (primary_dict_sync_directory_ == directory) return;
    primary_dict_sync_directory_ = std::move(directory);
    primary_dict_sync_version_ = {};
}

bool DictionaryRuntime::
    HasModifiedPrimaryDictionary()
        const noexcept {
    const auto& primary =
        dictionary_state_
            .PrimaryDictionary();
    return primary &&
        primary
            ->IsSourceModified();
}

bool DictionaryRuntime::HasModifiedMappedDictionary() const noexcept {
    for (const auto& dict : dictionary_state_.ActiveDictionaries()) {
        if (dict && dict->IsSourceModified()) {
            return true;
        }
    }
    return false;
}

} // namespace qiqi
