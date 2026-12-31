// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "writeprobe.h"
#include "writefiles.h"
#include "common/config/cfgproto.h"
#include "common/config/configrpc.h"
#include "common/support/guids.h"

#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

#include <bit>
#include <cstdint>
#include <format>
#include <memory>
#include <span>
#include <vector>

namespace qiqi::host::activation {
namespace {

namespace storage = winrt::Windows::Storage;
namespace streams = storage::Streams;
namespace wire = qiqi::broker::cfgproto;

struct WriteCall {
    HRESULT initialize = E_PENDING;
    HRESULT create = E_PENDING;
    HRESULT submit = E_PENDING;
    uint32_t size = 0;
    std::unique_ptr<byte, decltype(&::CoTaskMemFree)> receipt{nullptr, &::CoTaskMemFree};
};

WriteCall SubmitFrame(std::span<const uint8_t> request) noexcept {
    WriteCall result;
    Microsoft::WRL::Wrappers::RoInitializeWrapper apartment(RO_INIT_MULTITHREADED);
    result.initialize = static_cast<HRESULT>(apartment);
    if (FAILED(result.initialize)) return result;

    Microsoft::WRL::ComPtr<IQiQiWriteRelay> relay;
    result.create = ::CoCreateInstance(kClsidQiQiConfigReader, nullptr, CLSCTX_LOCAL_SERVER,
        IID_PPV_ARGS(relay.GetAddressOf()));
    if (FAILED(result.create)) return result;
    if (!relay) {
        result.create = E_UNEXPECTED;
        return result;
    }

    ULONG received = 0;
    byte* raw = nullptr;
    // The AppContainer uses its default COM proxy security, as in Probe Config Access.
    result.submit = relay->Submit(static_cast<ULONG>(request.size()), request.data(), &received, &raw);
    result.receipt.reset(raw);
    result.size = received;
    return result;
}

} // namespace

winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> ProbeWriteRelayAsync() {
    std::wstring_view stage = L"open test LocalState";
    try {
        const winrt::apartment_context ui;
        const auto folder = storage::ApplicationData::Current().LocalFolder();
        stage = L"clear previous receipt";
        if (const auto old = co_await folder.TryGetItemAsync(kWriteReceiptName)) {
            winrt::check_hresult(old.IsOfType(storage::StorageItemTypes::File) ? S_OK : E_INVALIDARG);
            co_await old.DeleteAsync(storage::StorageDeleteOption::PermanentDelete);
        }

        stage = L"read staged request";
        const auto file = co_await folder.GetFileAsync(kWriteRequestName);
        const auto stream = co_await file.OpenReadAsync();
        constexpr uint32_t kReadLimit = static_cast<uint32_t>(wire::kMaxFrameBytes + 1);
        const auto bytes = co_await stream.ReadAsync(streams::Buffer(kReadLimit), kReadLimit, streams::InputStreamOptions::None);
        if (bytes.Length() < wire::kHeaderBytes || bytes.Length() > wire::kMaxFrameBytes) {
            co_return L"Invalid staged request size. No COM call was attempted.";
        }
        std::vector<uint8_t> request(bytes.Length());
        streams::DataReader::FromBuffer(bytes).ReadBytes(request);

        co_await winrt::resume_background();
        stage = L"submit";
        const WriteCall result = SubmitFrame(request);
        const auto status = std::format(L"init=0x{:08X}; create=0x{:08X}; submit=0x{:08X}",
            std::bit_cast<uint32_t>(result.initialize), std::bit_cast<uint32_t>(result.create),
            std::bit_cast<uint32_t>(result.submit));
        if (result.submit != S_OK) {
            co_return winrt::hstring(status + L"\nNo receipt was delivered.");
        }
        if (!result.receipt || result.size < wire::kHeaderBytes || result.size > wire::kMaxReceiptBytes) {
            co_return winrt::hstring(status + L"\nThe returned receipt size is invalid.");
        }

        stage = L"save delivered receipt";
        co_await ui;
        const auto output = co_await folder.CreateFileAsync(kWriteReceiptName, storage::CreationCollisionOption::FailIfExists);
        const std::span<const uint8_t> receipt(result.receipt.get(), result.size);
        co_await storage::FileIO::WriteBytesAsync(output, winrt::array_view<const uint8_t>(receipt));
        co_return winrt::hstring(status + L"\nReceipt saved. Verify the commit and store from the desktop.");
    } catch (const winrt::hresult_error& error) {
        co_return winrt::hstring(std::format(L"Write probe: {} failed; hr=0x{:08X}. No verified commit.",
            stage, static_cast<uint32_t>(error.code())));
    } catch (const std::bad_alloc&) {
        co_return L"Write probe ran out of memory. No verified commit.";
    }
}

} // namespace qiqi::host::activation
