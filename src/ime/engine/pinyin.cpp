// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/pinyin.h"
#include "common/support/dictcodec.h"
#include "common/log/logger.h"
#include "ime/engine/candidatequery.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/engine.h"
#include "common/log/metric.h"

#include <new>
#include <string_view>
#include <utility>

namespace qiqi {
namespace {

constexpr uint32_t kMagic = 0x49595051u; // QPYI
constexpr uint32_t kVersion1 = 1;
constexpr uint32_t kVersion2 = 2;
constexpr size_t kVersion1HeaderBytes = 16;
constexpr size_t kVersion2HeaderBytes = 24;
constexpr size_t kForwardRecordBytes = 8;
constexpr size_t kReadingRecordBytes = 8;
constexpr size_t kMaxBytes = 1u * 1024u * 1024u;
constexpr uint64_t kVersion1PayloadHash = 0x8AB99B4A47398B83ull;
constexpr uint64_t kVersion2PayloadHash = 0xE4A11142DF239520ull;
// v2 payload: forward rows, scalar/UTF-8-offset rows, then NUL-terminated UTF-8 readings.

constexpr uint32_t PackSyllable(std::wstring_view syllable) noexcept {
    if (syllable.size() > PinyinIndex::kMaxSyllableLength) return 0;
    uint32_t key = 0;
    for (wchar_t ch : syllable) {
        if (ch >= L'A' && ch <= L'Z') ch = gsl::narrow_cast<wchar_t>(ch - L'A' + L'a');
        if (ch < L'a' || ch > L'z') return 0;
        key = (key << 5) | gsl::narrow_cast<uint32_t>(ch - L'a' + 1);
    }
    return key;
}

std::wstring ScalarText(uint32_t value) {
    if (value <= 0xFFFFu) return std::wstring(1, gsl::narrow_cast<wchar_t>(value));
    value -= 0x10000u;
    return {gsl::narrow_cast<wchar_t>(0xD800u + (value >> 10)),
        gsl::narrow_cast<wchar_t>(0xDC00u + (value & 0x3FFu))};
}

} // namespace

HRESULT PinyinIndex::Open(
    const std::filesystem::path& path) noexcept {
    return Open(path, false);
}

HRESULT PinyinIndex::Open(
    const std::filesystem::path& path,
    bool require_tone_marked_readings) noexcept {
    ReadOnlyFileMapping mapped;
    const HRESULT opened = mapped.Open(path, kVersion1HeaderBytes, kMaxBytes);
    if (FAILED(opened)) return opened;
    const auto bytes = mapped.Bytes();
    codec::BinarySpanReader prefix(bytes.first(8));
    if (prefix.ReadLe32() != kMagic) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    const uint32_t version = prefix.ReadLe32();
    size_t header_bytes = 0;
    uint32_t forward_count = 0;
    uint32_t reading_count = 0;
    uint32_t reading_bytes = 0;
    uint64_t payload_hash = 0;
    if (version == kVersion1) {
        codec::BinarySpanReader header(bytes.first(kVersion1HeaderBytes));
        header.ReadLe32();
        header.ReadLe32();
        forward_count = header.ReadLe32();
        if (header.ReadLe32() != 0 ||
            !header.Valid()) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        header_bytes = kVersion1HeaderBytes;
        payload_hash = kVersion1PayloadHash;
        if (gsl::narrow_cast<uint64_t>(forward_count) *
                kForwardRecordBytes !=
            bytes.size() - header_bytes) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
    } else if (version == kVersion2) {
        if (bytes.size() < kVersion2HeaderBytes) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        codec::BinarySpanReader header(bytes.first(kVersion2HeaderBytes));
        header.ReadLe32();
        header.ReadLe32();
        forward_count = header.ReadLe32();
        reading_count = header.ReadLe32();
        reading_bytes = header.ReadLe32();
        if (header.ReadLe32() != 0 ||
            !header.Valid()) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        header_bytes = kVersion2HeaderBytes;
        payload_hash = kVersion2PayloadHash;
        const uint64_t expected_payload_bytes =
            gsl::narrow_cast<uint64_t>(forward_count) *
                kForwardRecordBytes +
            gsl::narrow_cast<uint64_t>(reading_count) *
                kReadingRecordBytes +
            reading_bytes;
        if (expected_payload_bytes !=
            bytes.size() - header_bytes) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
        const auto records =
            bytes.subspan(
                header_bytes +
                    gsl::narrow_cast<size_t>(forward_count) *
                        kForwardRecordBytes,
                gsl::narrow_cast<size_t>(reading_count) *
                    kReadingRecordBytes);
        uint32_t previous_scalar = 0;
        uint32_t previous_offset = 0;
        for (size_t index = 0;
             index < reading_count;
             ++index) {
            auto row = codec::BinarySpanReader(
                records.subspan(
                    index * kReadingRecordBytes,
                    kReadingRecordBytes));
            const uint32_t scalar = row.ReadLe32();
            const uint32_t offset = row.ReadLe32();
            if ((index != 0 &&
                    scalar <= previous_scalar) ||
                (index == 0 &&
                    offset != 0) ||
                (index != 0 &&
                    offset <= previous_offset) ||
                offset >= reading_bytes) {
                return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            }
            previous_scalar = scalar;
            previous_offset = offset;
        }
        if ((reading_count == 0 &&
             reading_bytes != 0)) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
    } else {
        return HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION);
    }
    if (codec::ComputeFnv1a64(
            bytes.subspan(header_bytes)) !=
        payload_hash) {
        return HRESULT_FROM_WIN32(ERROR_CRC);
    }
    if (require_tone_marked_readings &&
        version != kVersion2) {
        return HRESULT_FROM_WIN32(
            ERROR_NOT_SUPPORTED);
    }
    mapping_.Reset();
    mapping_ = std::move(mapped);
    version_ = version;
    forward_count_ = forward_count;
    reading_count_ = reading_count;
    reading_bytes_ = reading_bytes;
    return S_OK;
}

HRESULT PinyinIndex::OpenBundled() noexcept {
    return OpenBundled(false);
}

HRESULT PinyinIndex::OpenBundled(
    bool require_tone_marked_readings) noexcept {
    std::filesystem::path path;
    const HRESULT resolved = ResolveSharedRuntimeDataPath(L"pinyin.idx", path);
    return SUCCEEDED(resolved)
        ? Open(path, require_tone_marked_readings)
        : resolved;
}

std::vector<std::wstring>
PinyinIndex::Lookup(
    std::wstring_view syllable,
    uint64_t* scanned_entries) const {
    CandidateQueryStats stats;
    stats.kind =
        CandidateQueryKind::
            ReverseLookup;
    CandidateQueryBudget budget(
        {
            .max_scanned_entries = 0,
            .max_duration_ns = 0,
            .time_check_interval = 1,
            .clock = nullptr,
        },
        stats);
    auto candidates =
        LookupWithBudget(
            syllable, budget, 0);
    if (scanned_entries) {
        *scanned_entries =
            stats.scanned_entries;
    }
    return candidates;
}

std::vector<std::wstring>
PinyinIndex::LookupWithBudget(
    std::wstring_view syllable,
    CandidateQueryBudget& budget,
    size_t candidate_limit) const {
    const auto bytes = mapping_.Bytes();
    const uint32_t key = PackSyllable(syllable);
    if (bytes.empty() || key == 0) {
        return {};
    }
    const size_t header_bytes =
        version_ == kVersion2
            ? kVersion2HeaderBytes
            : kVersion1HeaderBytes;
    const auto records =
        bytes.subspan(
            header_bytes,
            gsl::narrow_cast<size_t>(
                forward_count_) *
                kForwardRecordBytes);
    const size_t size = forward_count_;
    const auto read_row =
        [records](size_t index) noexcept {
            return codec::BinarySpanReader(
                records.subspan(
                    index * kForwardRecordBytes,
                    kForwardRecordBytes));
        };
    size_t first = 0;
    size_t last = size;
    while (first < last &&
           budget.AllowScan()) {
        const size_t middle =
            first + (last - first) / 2;
        if (read_row(middle).ReadLe32() < key) {
            first = middle + 1;
        } else {
            last = middle;
        }
    }
    std::vector<std::wstring> candidates;
    for (; first < size &&
           budget.AllowScan();
         ++first) {
        auto row = read_row(first);
        if (row.ReadLe32() != key) {
            break;
        }
        candidates.push_back(
            ScalarText(row.ReadLe32()));
        if (candidate_limit != 0 &&
            candidates.size() >
                candidate_limit) {
            budget.MarkCandidateLimit();
            break;
        }
    }
    return candidates;
}

[[gsl::suppress("type.1")]]
std::vector<std::wstring>
PinyinIndex::Readings(
    std::wstring_view character) const {
    const uint32_t scalar =
        dictdetail::SingleUtf16Scalar(character);
    const auto bytes = mapping_.Bytes();
    if (scalar == 0 ||
        version_ != kVersion2 ||
        reading_count_ == 0) {
        return {};
    }
    const auto forward_records =
        gsl::narrow_cast<size_t>(forward_count_) *
            kForwardRecordBytes;
    const auto reverse_records =
        gsl::narrow_cast<size_t>(reading_count_) *
            kReadingRecordBytes;
    const size_t reverse_offset =
        kVersion2HeaderBytes + forward_records;
    const auto records =
        bytes.subspan(
            reverse_offset,
            reverse_records);
    const auto read_row =
        [records](size_t index) noexcept {
            return codec::BinarySpanReader(
                records.subspan(
                    index * kReadingRecordBytes,
                    kReadingRecordBytes));
        };
    size_t first = 0;
    size_t last = reading_count_;
    while (first < last) {
        const size_t middle =
            first + (last - first) / 2;
        if (read_row(middle).ReadLe32() <
            scalar) {
            first = middle + 1;
        } else {
            last = middle;
        }
    }
    if (first >= reading_count_) {
        return {};
    }
    auto row = read_row(first);
    if (row.ReadLe32() != scalar) {
        return {};
    }
    const uint32_t start = row.ReadLe32();
    uint32_t end = reading_bytes_;
    if (first + 1 < reading_count_) {
        auto next = read_row(first + 1);
        next.ReadLe32();
        end = next.ReadLe32();
    }
    if (start >= end ||
        end > reading_bytes_) {
        return {};
    }
    const auto pool =
        bytes.subspan(
            reverse_offset +
                reverse_records,
            reading_bytes_);
    const auto encoded_bytes =
        pool.subspan(
            start,
            gsl::narrow_cast<size_t>(
                end - start));
    std::string_view encoded(
        reinterpret_cast<const char*>(
            encoded_bytes.data()),
        encoded_bytes.size());
    std::vector<std::wstring> readings;
    while (!encoded.empty()) {
        const size_t separator =
            encoded.find('\0');
        if (separator == std::string_view::npos ||
            separator == 0) {
            QIQI_LOG_ERROR(
                "PinyinIndex::Readings found an invalid reading pool entry");
            return {};
        }
        std::wstring reading;
        const HRESULT decoded =
            Utf8ToWideResult(
                encoded.substr(0, separator),
                reading,
                Utf8ErrorPolicy::Reject);
        if (FAILED(decoded)) {
            std::ignore =
                log::CheckHResult(
                    decoded,
                    "PinyinIndex::Readings");
            return {};
        }
        readings.push_back(
            std::move(reading));
        encoded.remove_prefix(
            separator + 1);
    }
    return readings;
}

HRESULT WubiEngine::SetPinyinFeatures(
    bool enable_z_lookup,
    bool show_pinyin_hint,
    const std::filesystem::path& index_path) noexcept {
    const bool index_required =
        enable_z_lookup || show_pinyin_hint;
    if (index_required &&
        (!pinyin_index_ ||
         !index_path.empty())) {
        try {
            auto index = std::make_shared<PinyinIndex>();
            const HRESULT result =
                index_path.empty()
                    ? index->OpenBundled(
                          show_pinyin_hint)
                    : index->Open(
                          index_path,
                          show_pinyin_hint);
            if (FAILED(result)) return result;
            pinyin_index_ = std::move(index);
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        }
    } else if (show_pinyin_hint &&
               pinyin_index_ &&
               !pinyin_index_
                   ->SupportsToneMarkedReadings()) {
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }
    enable_z_pinyin_lookup_ = enable_z_lookup;
    show_pinyin_hint_ = show_pinyin_hint;
    return S_OK;
}

HRESULT WubiEngine::SetZPinyinLookup(
    bool enabled,
    const std::filesystem::path& index_path) noexcept {
    return SetPinyinFeatures(
        enabled,
        show_pinyin_hint_,
        index_path);
}

HRESULT WubiEngine::SetShowPinyinHint(
    bool enabled,
    const std::filesystem::path& index_path) noexcept {
    return SetPinyinFeatures(
        enable_z_pinyin_lookup_,
        enabled,
        index_path);
}

void WubiEngine::UpdatePinyinCandidates() {
    std::wstring_view syllable(session_.RawCode());
    syllable.remove_prefix(1);
    CandidateQueryStats stats;
    metrics::Scope metric(
        metrics::Metric::CandidateQuery,
        metric_service_id_,
        CandidateMetricMode(
            CandidateQueryKind::
                ReverseLookup),
        metric_parent_operation_id_ != 0
            ? metrics::Source::KeyEvent
            : metrics::Source::
                  Unspecified,
        metric_parent_operation_id_);
    metric.SetActivity(
        metric_activity_id_);
    auto snapshot =
        MakeCandidateQuery().QueryPinyin(
            syllable,
            *pinyin_index_,
            &stats);
    last_query_stats_ = stats;
    metric.SetWork(
        CandidateMetricWork(stats));
    metric.SetOutcome(
        stats.Complete()
            ? metrics::Outcome::Success
            : metrics::Outcome::Incomplete);
    session_.SetCandidates(
        std::move(snapshot));
}

WubiEngine::TransitionOutcome WubiEngine::HandleStartPinyinLookup(const KeyInputContext& /*ctx*/) {
    session_.SetRawCode(L"z");
    UpdatePinyinCandidates();
    return {EngineState::PinyinLookup, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleAppendPinyinLetter(const KeyInputContext& ctx) {
    // Retain one excess letter so an overlong input cannot select a truncated syllable.
    if (session_.RawCode().size() < PinyinIndex::kMaxSyllableLength + 2) {
        session_.AppendRawCode(
            gsl::narrow_cast<wchar_t>(ctx.vk - 'A' + L'a'));
        UpdatePinyinCandidates();
    }
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePopPinyinLetter(const KeyInputContext& ctx) {
    if (session_.RawCode().size() <= 1) return HandleCancelComposition(ctx);
    session_.PopRawCode();
    UpdatePinyinCandidates();
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

} // namespace qiqi
