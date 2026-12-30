// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/platform/runtimedata.h"
#include "common/log/logger.h"
#include "common/support/dictcodec.h"

#include <new>
#include <utility>

namespace qiqi {
namespace {

constexpr uint32_t kMagic = 0x50445151u; // QQDP
constexpr uint32_t kVersion = 1;
constexpr size_t kAlignment = 8;
constexpr size_t kSectionCount = std::to_underlying(RuntimeDataSection::Count);
constexpr size_t kDirectoryEnd = (3 + kSectionCount * 3) * sizeof(uint32_t);
constexpr size_t kMaximumPackBytes = 128u * 1024u * 1024u;
constexpr HRESULT kInvalid = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

HRESULT ReportPackError(HRESULT hr, std::string_view operation) noexcept {
    std::ignore = log::CheckHResult(hr, operation, log::Level::warn, {.keyword = log::Keyword::Dictionary});
    return hr;
}

HRESULT AcquirePack(std::shared_ptr<const RuntimeDataPack>& output) noexcept {
    static SRWLOCK mutex{};
    static std::weak_ptr<const RuntimeDataPack> cache;
    const ScopedSrwExclusiveLock lock(mutex);
    if (auto shared = cache.lock()) {
        output = std::move(shared);
        return S_OK;
    }
    std::filesystem::path path;
    const HRESULT resolved = ResolveSharedRuntimeDataPath(kRuntimeDataPackName, path);
    if (FAILED(resolved)) return ReportPackError(resolved, "RuntimeDataPack::ResolvePath");
    try {
        auto pack = std::make_shared<RuntimeDataPack>();
        const HRESULT opened = pack->Open(path);
        if (FAILED(opened)) return opened;
        cache = pack;
        output = std::move(pack);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return ReportPackError(E_OUTOFMEMORY, "RuntimeDataPack::Allocate");
    }
}

} // namespace

HRESULT RuntimeDataPack::Open(const std::filesystem::path& path) noexcept {
    ReadOnlyFileMapping file;
    const HRESULT opened = file.Open(path, kDirectoryEnd, kMaximumPackBytes);
    if (FAILED(opened)) return ReportPackError(opened, "RuntimeDataPack::MapFile");
    const auto bytes = file.Bytes();
    codec::BinarySpanReader directory(bytes.first(kDirectoryEnd));
    if (directory.ReadLe32() != kMagic) return ReportPackError(kInvalid, "RuntimeDataPack::Header");
    if (directory.ReadLe32() != kVersion) {
        return ReportPackError(HRESULT_FROM_WIN32(ERROR_UNKNOWN_REVISION), "RuntimeDataPack::Version");
    }
    if (directory.ReadLe32() != kSectionCount) return ReportPackError(kInvalid, "RuntimeDataPack::SectionCount");

    decltype(directory_) slices{};
    size_t end = kDirectoryEnd;
    for (size_t i = 0; i < slices.size(); ++i) {
        const size_t id = directory.ReadLe32();
        const size_t offset = directory.ReadLe32();
        const size_t length = directory.ReadLe32();
        const size_t aligned = (end + (kAlignment - 1)) & ~(kAlignment - 1);
        if (id != i || offset != aligned || offset > bytes.size() ||
            length == 0 || length > bytes.size() - offset) {
            QIQI_LOG_CAT_WARN(log::Keyword::Dictionary,
                "RuntimeDataPack invalid directory entry (entry={}, id={}, offset={}, length={}, hr=0x{:08X})",
                i, id, offset, length, gsl::narrow_cast<ULONG>(kInvalid));
            return kInvalid;
        }
        gsl::at(slices, i) = {offset, length};
        end = offset + length;
    }
    if (end != bytes.size()) return ReportPackError(kInvalid, "RuntimeDataPack::PayloadSize");
    file_ = std::move(file);
    directory_ = slices;
    return S_OK;
}

std::span<const uint8_t> RuntimeDataPack::Section(RuntimeDataSection section) const noexcept {
    const auto bytes = file_.Bytes();
    if (bytes.empty()) return {};
    const auto& slice = gsl::at(directory_, std::to_underlying(section));
    return bytes.subspan(slice.offset, slice.length);
}

HRESULT RuntimeDataMapping::Open(const std::filesystem::path* path, RuntimeDataSection section,
    size_t minimum_size, size_t maximum_size) noexcept {
    if (path) {
        const HRESULT opened = file_.Open(*path, minimum_size, maximum_size);
        if (FAILED(opened)) return opened;
        slice_ = {};
        pack_.reset();
        return S_OK;
    }
    std::shared_ptr<const RuntimeDataPack> pack;
    const HRESULT opened = AcquirePack(pack);
    if (FAILED(opened)) return opened;
    const auto bytes = pack->Section(section);
    if (bytes.size() < minimum_size || bytes.size() > maximum_size) {
        QIQI_LOG_CAT_WARN(log::Keyword::Dictionary,
            "RuntimeDataPack invalid section size (section={}, bytes={}, hr=0x{:08X})",
            std::to_underlying(section), bytes.size(), gsl::narrow_cast<ULONG>(kInvalid));
        return kInvalid;
    }
    file_.Reset();
    slice_ = bytes;
    pack_ = std::move(pack);
    return S_OK;
}

[[gsl::suppress("type.1")]]
std::string_view RuntimeDataMapping::Text() const noexcept {
    const auto bytes = Bytes();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

} // namespace qiqi
