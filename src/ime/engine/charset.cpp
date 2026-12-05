// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/charset.h"

#include "common/support/dictcodec.h"

#include <utility>

namespace qiqi {
namespace {

constexpr std::wstring_view kIndexName = L"charset.idx";
constexpr uint32_t kMagic = 0x49534351u; // QCSI
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderSize = 16;
constexpr size_t kPayloadSize = 0x10000u / 4;
constexpr size_t kMaxIndexSize =
    kHeaderSize + kPayloadSize;
constexpr uint32_t kGb2312Count = 6'763;
constexpr uint32_t kGbkCount = 21'004;
constexpr uint64_t kPayloadHash =
    0xA657B375D8CFB348ull;

constexpr bool IsCjkIdeograph(
    uint32_t scalar) noexcept {
    return
        scalar == 0x3007u ||
        (scalar >= 0x3400u &&
         scalar <= 0x4DBFu) ||
        (scalar >= 0x4E00u &&
         scalar <= 0x9FFFu) ||
        (scalar >= 0xF900u &&
         scalar <= 0xFAFFu) ||
        (scalar >= 0x20000u &&
         scalar <= 0x2A6DFu) ||
        (scalar >= 0x2A700u &&
         scalar <= 0x2B73Fu) ||
        (scalar >= 0x2B740u &&
         scalar <= 0x2B81Fu) ||
        (scalar >= 0x2B820u &&
         scalar <= 0x2CEAFu) ||
        (scalar >= 0x2CEB0u &&
         scalar <= 0x2EBEFu) ||
        (scalar >= 0x2EBF0u &&
         scalar <= 0x2EE5Du) ||
        (scalar >= 0x2F800u &&
         scalar <= 0x2FA1Fu) ||
        (scalar >= 0x30000u &&
         scalar <= 0x3134Fu) ||
        (scalar >= 0x31350u &&
         scalar <= 0x323AFu);
}

constexpr uint8_t MembershipMask(
    CharacterSetFilter filter) noexcept {
    switch (filter) {
    case CharacterSetFilter::Gb2312:
        return 0x01u;
    case CharacterSetFilter::Gbk:
        return 0x02u;
    case CharacterSetFilter::AllUnicode:
        return 0;
    }
    return 0;
}

} // namespace

HRESULT CharacterSetIndex::Open(
    const std::filesystem::path& path) noexcept {
    ReadOnlyFileMapping mapped;
    const HRESULT opened =
        mapped.Open(
            path,
            kMaxIndexSize,
            kMaxIndexSize);
    if (FAILED(opened)) {
        return opened;
    }

    const auto bytes = mapped.Bytes();
    if (bytes.size() != kMaxIndexSize) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    codec::BinarySpanReader header(
        bytes.first(kHeaderSize));
    if (header.ReadLe32() != kMagic) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    if (header.ReadLe32() != kVersion) {
        return HRESULT_FROM_WIN32(
            ERROR_UNKNOWN_REVISION);
    }
    if (header.ReadLe32() != kGb2312Count ||
        header.ReadLe32() != kGbkCount) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    const auto payload =
        bytes.subspan(kHeaderSize);
    if (codec::ComputeFnv1a64(payload) !=
        kPayloadHash) {
        return HRESULT_FROM_WIN32(ERROR_CRC);
    }

    mapping_.Reset();
    mapping_ = std::move(mapped);
    return S_OK;
}

HRESULT CharacterSetIndex::OpenBundled() noexcept {
    std::filesystem::path path;
    const HRESULT resolved =
        ResolveSharedRuntimeDataPath(
            kIndexName, path);
    return SUCCEEDED(resolved)
        ? Open(path)
        : resolved;
}

bool CharacterSetIndex::Allows(
    std::wstring_view text,
    CharacterSetFilter filter) const noexcept {
    if (filter ==
        CharacterSetFilter::AllUnicode) {
        return true;
    }
    const uint8_t membership =
        MembershipMask(filter);
    const auto payload =
        mapping_.Bytes();
    if (membership == 0 ||
        payload.size() != kMaxIndexSize) {
        return false;
    }
    const auto bitmap =
        payload.subspan(kHeaderSize);
    for (size_t index = 0;
         index < text.size();
         ++index) {
        const wchar_t first =
            gsl::at(text, index);
        uint32_t scalar =
            gsl::narrow_cast<uint16_t>(
                first);
        if (IS_HIGH_SURROGATE(first)) {
            if (index + 1 >= text.size() ||
                !IS_LOW_SURROGATE(
                    gsl::at(
                        text, index + 1))) {
                return false;
            }
            scalar =
                0x10000u +
                ((first - 0xD800u) << 10) +
                (gsl::at(
                    text, ++index) -
                 0xDC00u);
        } else if (
            IS_LOW_SURROGATE(first)) {
            return false;
        }
        if (!IsCjkIdeograph(scalar)) {
            continue;
        }
        if (scalar > 0xFFFFu) {
            return false;
        }
        const uint8_t packed =
            gsl::at(
                bitmap,
                gsl::narrow_cast<size_t>(
                    scalar / 4));
        const uint8_t flags =
            gsl::narrow_cast<uint8_t>(
                (packed >>
                 ((scalar % 4) * 2)) &
                0x03u);
        if ((flags & membership) == 0) {
            return false;
        }
    }
    return true;
}

} // namespace qiqi
