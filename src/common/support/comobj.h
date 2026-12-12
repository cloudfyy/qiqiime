// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <msctf.h>
#include <oleauto.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <atomic>
#include <bit>
#include <concepts>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "common/support/guids.h"
#include "common/log/logger.h"
#include "common/support/RAII.h"

namespace qiqi {

namespace detail {
inline std::atomic<long> active_com_module_calls{0};
extern "C" IMAGE_DOS_HEADER __ImageBase;
}

// Keep both DllCanUnloadNow state and the physical module mapping active.
// CoInitializeEx can run initialization spies that re-enter CoUninitialize
// before returning to in-proc server code.
class ScopedComModuleCall final {
public:
    ScopedComModuleCall() noexcept {
        detail::active_com_module_calls.fetch_add(1, std::memory_order_acq_rel);
        if (!::GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(
                    &detail::__ImageBase),
                module_.Put())) {
            result_ = LastErrorToHResult();
            return;
        }
    }
    ~ScopedComModuleCall() noexcept {
        detail::active_com_module_calls.fetch_sub(1, std::memory_order_release);
    }
    ScopedComModuleCall(const ScopedComModuleCall&) = delete;
    ScopedComModuleCall& operator=(const ScopedComModuleCall&) = delete;
    ScopedComModuleCall(ScopedComModuleCall&&) = delete;
    ScopedComModuleCall& operator=(ScopedComModuleCall&&) = delete;
    HRESULT Result() const noexcept {
        return result_;
    }

private:
    ScopedModule module_;
    HRESULT result_ = S_OK;
};

inline bool HasActiveComModuleCalls() noexcept {
    return detail::active_com_module_calls.load(std::memory_order_acquire) != 0;
}

enum class ComChangedApartmentMode {
    Reject,
    ReuseExisting,
};

class ScopedComInitialization final {
public:
    explicit ScopedComInitialization(
        COINIT mode,
        ComChangedApartmentMode changed_mode =
            ComChangedApartmentMode::Reject) noexcept
        : result_(::CoInitializeEx(nullptr, mode)),
          owns_initialization_(SUCCEEDED(result_)) {
        if (result_ == RPC_E_CHANGED_MODE &&
            changed_mode ==
                ComChangedApartmentMode::ReuseExisting) {
            result_ = S_OK;
        }
    }
    ~ScopedComInitialization() noexcept {
        if (owns_initialization_) {
            ::CoUninitialize();
        }
    }
    ScopedComInitialization(
        const ScopedComInitialization&) = delete;
    ScopedComInitialization& operator=(
        const ScopedComInitialization&) = delete;
    ScopedComInitialization(
        ScopedComInitialization&&) = delete;
    ScopedComInitialization& operator=(
        ScopedComInitialization&&) = delete;

    HRESULT Result() const noexcept {
        return result_;
    }

private:
    HRESULT result_ = E_UNEXPECTED;
    bool owns_initialization_ = false;
};

// Construct a reference-counted COM object (whose initial ref_count is 1) and attach it to a ComPtr<T>.
template <typename T, typename... Args>
Microsoft::WRL::ComPtr<T> MakeComObject(Args&&... args) {
    Microsoft::WRL::ComPtr<T> ptr;
#pragma warning(suppress : 26409)
    ptr.Attach(new T(std::forward<Args>(args)...));
    return ptr;
}

template <typename T>
void ResetComPtrNoThrow(
    Microsoft::WRL::ComPtr<T>& value) noexcept {
#pragma warning(suppress : 26447)
    value.Reset();
}

// Allocate a reference-counted COM object via std::nothrow + ComPtr RAII and detach it into a COM [out] parameter.
template <typename T, typename OutInterface, typename... Args>
HRESULT CreateComObjectToOut(OutInterface** ppOut, Args&&... args) noexcept {
    if (!ppOut) {
        return E_INVALIDARG;
    }
    *ppOut = nullptr;
    Microsoft::WRL::ComPtr<T> obj;
#pragma warning(suppress : 26409)
    obj.Attach(new (std::nothrow) T(std::forward<Args>(args)...));
    if (!obj) {
        return E_OUTOFMEMORY;
    }
    *ppOut = obj.Detach();
    return S_OK;
}

namespace detail {
inline void DestroySafeArray(SAFEARRAY* array) noexcept {
    std::ignore = log::CheckHResult(::SafeArrayDestroy(array), "SafeArrayDestroy");
}

template <typename T>
concept HasQueryAdditionalInterfaces = requires(T& obj, REFIID riid, void** ppvObj) {
    { obj.QueryAdditionalInterfaces(riid, ppvObj) } -> std::same_as<bool>;
};
} // namespace detail

template <typename Fill>
    requires std::is_nothrow_invocable_r_v<HRESULT, Fill&, SAFEARRAY&>
HRESULT CreateSafeArrayToOut(VARTYPE type, ULONG count, SAFEARRAY** out, Fill fill) noexcept {
    if (!out) return E_POINTER;
    *out = nullptr;
    SAFEARRAYBOUND bound{count, 0};
    ScopedHandle<NullHandleTraits<SAFEARRAY*, &detail::DestroySafeArray>> array(
        ::SafeArrayCreate(type, 1, &bound));
    if (!array) return E_OUTOFMEMORY;
    const HRESULT hr = fill(*array.Get());
    if (FAILED(hr)) return hr;
    *out = array.Detach();
    return hr;
}

// CRTP base template for in-proc COM objects:
// Provides thread-safe reference counting (AddRef/Release), automatic g_com_object_count tracking
// for DllCanUnloadNow, and variadic fold-expression QueryInterface across all supported COM interfaces.
// Note: If an ExtraInterface is a base class of PrimaryInterface (e.g. ITfUIElement is a base of
// ITfCandidateListUIElement), it is not inherited a second time to avoid diamond base ambiguity.
#pragma warning(push)
#pragma warning(disable : 26456 26466)
template <typename Derived, typename PrimaryInterface, typename... ExtraInterfaces>
class ComObjectBase : public PrimaryInterface, public ExtraInterfaces... {
public:
    ComObjectBase() noexcept {
        ++g_com_object_count;
    }

    ComObjectBase(const ComObjectBase&) = delete;
    ComObjectBase& operator=(const ComObjectBase&) = delete;
    ComObjectBase(ComObjectBase&&) = delete;
    ComObjectBase& operator=(ComObjectBase&&) = delete;

    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) noexcept override {
        if (!ppvObj) {
            return E_INVALIDARG;
        }
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(PrimaryInterface))) {
            *ppvObj = static_cast<PrimaryInterface*>(static_cast<Derived*>(this));
            AddRef();
            return S_OK;
        }
        if (TryMatchInterfaces<ExtraInterfaces...>(riid, ppvObj) ||
            TryDerivedAdditionalInterfaces(riid, ppvObj)) {
            AddRef();
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() noexcept override {
        return ++ref_count_;
    }

    STDMETHODIMP_(ULONG) Release() noexcept override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete static_cast<Derived*>(this);
        }
        return count;
    }

protected:
    ~ComObjectBase() noexcept {
        --g_com_object_count;
    }

    template <typename Cleanup>
        requires std::is_nothrow_invocable_v<Cleanup>
    ULONG ReleaseWithFinalCleanup(Cleanup&& cleanup) noexcept {
        ULONG count = ref_count_.load();
        while (count > 1) {
            if (ref_count_.compare_exchange_weak(count, count - 1)) {
                return count - 1;
            }
        }
        // Keep the caller's last reference through cleanup. Reentrant AddRef/Release
        // pairs can then use the object normally without triggering deletion.
        std::forward<Cleanup>(cleanup)();
        return ComObjectBase::Release();
    }

    template <typename CastInterface, typename... BaseAliases>
    bool MatchBaseInterfaces(REFIID riid, void** ppvObj) noexcept {
        if (!ppvObj) {
            return false;
        }
        if ((IsEqualIID(riid, __uuidof(BaseAliases)) || ...)) {
            *ppvObj = static_cast<CastInterface*>(static_cast<Derived*>(this));
            return true;
        }
        return false;
    }

private:
    bool TryDerivedAdditionalInterfaces(REFIID riid, void** ppvObj) noexcept {
        if constexpr (detail::HasQueryAdditionalInterfaces<Derived>) {
            return static_cast<Derived*>(this)->QueryAdditionalInterfaces(riid, ppvObj);
        } else {
            std::ignore = riid;
            std::ignore = ppvObj;
            return false;
        }
    }

    template <typename... Ifaces>
    bool TryMatchInterfaces(REFIID riid, void** ppvObj) noexcept {
        if constexpr (sizeof...(Ifaces) == 0) {
            std::ignore = riid;
            return false;
        } else {
            if (!ppvObj) {
                return false;
            }
            bool matched = false;
            ((!matched && IsEqualIID(riid, __uuidof(Ifaces))
                  ? (*ppvObj = static_cast<Ifaces*>(static_cast<Derived*>(this)), matched = true)
                  : false),
             ...);
            return matched;
        }
    }

    std::atomic<ULONG> ref_count_{1};
};
#pragma warning(pop)

// Allocate a BSTR of known length via ::SysAllocStringLen using ScopedBstr RAII and detach to [out] BSTR*.
// Always initializes *pbstr = nullptr per COM [out] parameter rules.
inline HRESULT CopyToBstr(std::wstring_view sv, BSTR* pbstr) noexcept {
    if (!pbstr) {
        return E_INVALIDARG;
    }
    *pbstr = nullptr;
    ScopedBstr bstr(::SysAllocStringLen(sv.data(), gsl::narrow_cast<UINT>(sv.size())));
    if (!bstr) {
        return E_OUTOFMEMORY;
    }
    *pbstr = bstr.Detach();
    return S_OK;
}

inline HRESULT MakeBstrVariant(std::wstring_view text, VARIANT* value) noexcept {
    if (!value) return E_POINTER;
    ::VariantInit(value);
    BSTR bstr = nullptr;
    const HRESULT hr = CopyToBstr(text, &bstr);
    if (FAILED(hr)) return hr;
    value->vt = VT_BSTR;
    value->bstrVal = bstr;
    return S_OK;
}

// Construct a VT_I4 Win32 VARIANT for TSF compartment / property calls.
constexpr VARIANT MakeInt4Variant(LONG val) noexcept {
#pragma warning(suppress : 26476)
    VARIANT var{};
    var.vt = VT_I4;
#pragma warning(suppress : 26476)
    var.lVal = val;
    return var;
}

#pragma warning(push)
#pragma warning(disable : 26447 26476)
// S_FALSE means unset; unsuccessful reads leave value unchanged.
inline HRESULT TryReadCompartmentInt4(ITfCompartment* comp, LONG& value) noexcept {
    if (!comp) {
        std::ignore = log::CheckHResult(E_POINTER, "TryReadCompartmentInt4::compartment");
        return E_POINTER;
    }
    const Microsoft::WRL::ComPtr<ITfCompartment> owner(comp);
    VARIANT var{};
    const auto clear = gsl::finally([&]() noexcept {
        std::ignore = log::CheckHResult(::VariantClear(&var), "TryReadCompartmentInt4::VariantClear");
    });
    const HRESULT hr = owner->GetValue(&var);
    if (!log::CheckHResult(hr, "ITfCompartment::GetValue", log::Level::debug)) return hr;
    if (var.vt == VT_EMPTY) return S_FALSE;
    if (var.vt != VT_I4) {
        constexpr HRESULT invalid_type = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        std::ignore = log::CheckHResult(invalid_type, "TryReadCompartmentInt4::type");
        return invalid_type;
    }
    value = var.lVal;
    return S_OK;
}

inline LONG ReadCompartmentInt4(ITfCompartment* comp, LONG default_val = 0) noexcept {
    if (comp) std::ignore = TryReadCompartmentInt4(comp, default_val);
    return default_val;
}

// Write a VT_I4 LONG value into a TSF ITfCompartment.
inline HRESULT WriteCompartmentInt4(ITfCompartment* comp, TfClientId tid, LONG val) noexcept {
    if (!comp) {
        return E_INVALIDARG;
    }
    const VARIANT var = MakeInt4Variant(val);
    const HRESULT hr = comp->SetValue(tid, &var);
    std::ignore = log::CheckHResult(hr, "ITfCompartment::SetValue");
    return hr;
}

// RAII wrapper for ITfSource::AdviseSink / UnadviseSink cookie lifetime management.
class ScopedTfSinkConnection final {
public:
    ScopedTfSinkConnection() noexcept = default;
    ~ScopedTfSinkConnection() noexcept { Reset(); }

    ScopedTfSinkConnection(const ScopedTfSinkConnection&) = delete;
    ScopedTfSinkConnection& operator=(const ScopedTfSinkConnection&) = delete;
    ScopedTfSinkConnection(ScopedTfSinkConnection&&) = delete;
    ScopedTfSinkConnection& operator=(ScopedTfSinkConnection&&) = delete;

    bool Advise(IUnknown* source_owner, REFIID riid, IUnknown* sink) noexcept {
        Reset();
        if (!source_owner || !sink) {
            return false;
        }
        Microsoft::WRL::ComPtr<ITfSource> src;
        if (!log::CheckHResult(source_owner->QueryInterface(IID_PPV_ARGS(&src)),
                              "ScopedTfSinkConnection::QueryInterface(ITfSource)") || !src) {
            return false;
        }
        DWORD cookie = TF_INVALID_COOKIE;
        if (!log::CheckHResult(src->AdviseSink(riid, sink, &cookie),
                              "ITfSource::AdviseSink") || cookie == TF_INVALID_COOKIE) {
            return false;
        }
        source_ = std::move(src);
        cookie_ = cookie;
        return true;
    }

    void Reset() noexcept {
        const auto source = std::move(source_);
        const DWORD cookie = std::exchange(cookie_, TF_INVALID_COOKIE);
        if (source && cookie != TF_INVALID_COOKIE) {
            std::ignore = log::CheckHResult(source->UnadviseSink(cookie), "ITfSource::UnadviseSink");
        }
    }

    bool IsConnected() const noexcept { return source_ != nullptr && cookie_ != TF_INVALID_COOKIE; }

private:
    Microsoft::WRL::ComPtr<ITfSource> source_;
    DWORD cookie_ = TF_INVALID_COOKIE;
};

// RAII wrapper for ITfCompartment + optional ITfCompartmentEventSink subscription.
class ScopedTfCompartment final {
public:
    ScopedTfCompartment() noexcept = default;
    ~ScopedTfCompartment() noexcept = default;

    ScopedTfCompartment(const ScopedTfCompartment&) = delete;
    ScopedTfCompartment& operator=(const ScopedTfCompartment&) = delete;
    ScopedTfCompartment(ScopedTfCompartment&&) = default;
    ScopedTfCompartment& operator=(ScopedTfCompartment&&) = default;

    bool Bind(ITfCompartmentMgr* mgr, REFGUID guid, ITfCompartmentEventSink* sink = nullptr) noexcept {
        Reset();
        if (!mgr) {
            return false;
        }
        if (!log::CheckHResult(mgr->GetCompartment(guid, &comp_),
                              "ITfCompartmentMgr::GetCompartment") || !comp_) {
            return false;
        }
        if (sink) {
            return sink_conn_.Advise(comp_.Get(), IID_ITfCompartmentEventSink, sink);
        }
        return true;
    }

    void Reset() noexcept {
        const auto compartment = std::move(comp_);
        sink_conn_.Reset();
    }

    LONG ReadInt4(LONG default_val = 0) const noexcept {
        return ReadCompartmentInt4(comp_.Get(), default_val);
    }

    HRESULT TryReadInt4(LONG& value) const noexcept {
        return TryReadCompartmentInt4(comp_.Get(), value);
    }

    HRESULT WriteInt4(TfClientId tid, LONG val) const noexcept {
        return WriteCompartmentInt4(comp_.Get(), tid, val);
    }

    ITfCompartment* Get() const noexcept { return comp_.Get(); }
    bool IsValid() const noexcept { return comp_ != nullptr; }
    explicit operator bool() const noexcept { return IsValid(); }

    HRESULT IncrementInt4(TfClientId tid) const noexcept {
        LONG current = 0;
        const HRESULT result =
            TryReadInt4(current);
        if (result == S_FALSE) {
            current = 0;
        } else if (FAILED(result)) {
            return result;
        }
        const auto next =
            std::bit_cast<uint32_t>(current) + 1u;
        return WriteInt4(
            tid,
            gsl::narrow_cast<LONG>(
                std::bit_cast<int32_t>(next)));
    }

private:
    Microsoft::WRL::ComPtr<ITfCompartment> comp_;
    ScopedTfSinkConnection sink_conn_;
};

using StandaloneCompartmentIncrementOverride = HRESULT (*)(REFGUID) noexcept;

namespace detail {
inline std::atomic<StandaloneCompartmentIncrementOverride>
    standalone_compartment_increment_override{nullptr};
}

inline StandaloneCompartmentIncrementOverride SetStandaloneCompartmentIncrementOverrideForTest(
    StandaloneCompartmentIncrementOverride callback) noexcept {
    return detail::standalone_compartment_increment_override.exchange(callback, std::memory_order_acq_rel);
}

// Initialize TSF for the broadcast without activating text services on this worker.
inline HRESULT BroadcastStandaloneGlobalCompartmentIncrementResult(
    REFGUID compartment_guid) noexcept {
    if (const auto callback =
            detail::standalone_compartment_increment_override.load(std::memory_order_acquire)) {
        return callback(compartment_guid);
    }
    Microsoft::WRL::ComPtr<ITfThreadMgrEx> thread_mgr;
    const HRESULT create_result =
        ::CoCreateInstance(
            CLSID_TF_ThreadMgr,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&thread_mgr));
    if (!log::CheckHResult(
            create_result,
            "Broadcast::CoCreateInstance(ITfThreadMgrEx)") ||
        !thread_mgr) {
        return FAILED(create_result)
            ? create_result
            : E_UNEXPECTED;
    }

    TfClientId client_id = TF_CLIENTID_NULL;
    const HRESULT activate_result =
        thread_mgr->ActivateEx(
            &client_id,
            TF_TMAE_NOACTIVATETIP | TF_TMAE_NOACTIVATEKEYBOARDLAYOUT);
    if (!log::CheckHResult(
            activate_result,
            "Broadcast::ITfThreadMgrEx::ActivateEx") ||
        client_id == TF_CLIENTID_NULL) {
        return FAILED(activate_result)
            ? activate_result
            : E_UNEXPECTED;
    }
    const auto deactivate_guard = gsl::finally([&]() noexcept {
        std::ignore = log::CheckHResult(thread_mgr->Deactivate(), "Broadcast::ITfThreadMgr::Deactivate");
    });

    Microsoft::WRL::ComPtr<ITfCompartmentMgr> global_mgr;
    const HRESULT global_result =
        thread_mgr->GetGlobalCompartment(
            &global_mgr);
    if (!log::CheckHResult(
            global_result,
            "Broadcast::ITfThreadMgr::GetGlobalCompartment") ||
        !global_mgr) {
        return FAILED(global_result)
            ? global_result
            : E_UNEXPECTED;
    }

    ScopedTfCompartment comp;
    if (!comp.Bind(global_mgr.Get(), compartment_guid)) {
        return E_FAIL;
    }
    return comp.IncrementInt4(client_id);
}

inline bool BroadcastStandaloneGlobalCompartmentIncrement(
    REFGUID compartment_guid) noexcept {
    return SUCCEEDED(
        BroadcastStandaloneGlobalCompartmentIncrementResult(
            compartment_guid));
}
#pragma warning(pop)

} // namespace qiqi
