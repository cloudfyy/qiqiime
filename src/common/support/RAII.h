// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <ktmw32.h>
#include <commctrl.h>
#include <oleauto.h>
#include <bit>
#include <system_error>
#include <utility>

namespace qiqi {

[[nodiscard]] constexpr HRESULT Win32ErrorToHResult(
    DWORD error,
    HRESULT fallback = E_FAIL) noexcept {
    return error != ERROR_SUCCESS
        ? HRESULT_FROM_WIN32(error)
        : fallback;
}

[[nodiscard]] inline HRESULT LastErrorToHResult(
    HRESULT fallback = E_FAIL) noexcept {
    return Win32ErrorToHResult(
        ::GetLastError(),
        fallback);
}

[[nodiscard]] inline HRESULT SystemErrorToHResult(
    const std::system_error& error) noexcept {
    const HRESULT value =
        std::bit_cast<HRESULT>(
            error.code().value());
    return FAILED(value)
        ? value
        : Win32ErrorToHResult(
              std::bit_cast<DWORD>(
                  value));
}

// Preserves the calling thread's Win32 GetLastError() across RAII teardown / Close / Release calls
// (modeled after wil::last_error_context).
class ScopedLastErrorRestore final {
public:
    ScopedLastErrorRestore() noexcept : error_(::GetLastError()) {}
    ~ScopedLastErrorRestore() noexcept { ::SetLastError(error_); }

    ScopedLastErrorRestore(const ScopedLastErrorRestore&) = delete;
    ScopedLastErrorRestore& operator=(const ScopedLastErrorRestore&) = delete;
    ScopedLastErrorRestore(ScopedLastErrorRestore&&) = delete;
    ScopedLastErrorRestore& operator=(ScopedLastErrorRestore&&) = delete;

private:
    DWORD error_;
};

class ScopedSrwExclusiveLock final {
public:
    explicit ScopedSrwExclusiveLock(SRWLOCK& lock) noexcept
        : lock_(lock) {
        ::AcquireSRWLockExclusive(&lock_);
    }
    ~ScopedSrwExclusiveLock() noexcept {
        ::ReleaseSRWLockExclusive(&lock_);
    }
    ScopedSrwExclusiveLock(const ScopedSrwExclusiveLock&) = delete;
    ScopedSrwExclusiveLock& operator=(const ScopedSrwExclusiveLock&) = delete;
    ScopedSrwExclusiveLock(ScopedSrwExclusiveLock&&) = delete;
    ScopedSrwExclusiveLock& operator=(ScopedSrwExclusiveLock&&) = delete;

private:
    SRWLOCK& lock_;
};

// Generic zero-overhead move-only RAII wrapper parameterized by a Traits policy.
template <typename Traits>
class ScopedHandle final {
public:
    using HandleType = typename Traits::HandleType;

    ScopedHandle() noexcept = default;
    explicit ScopedHandle(HandleType h) noexcept : handle_(h) {}
    ~ScopedHandle() noexcept { Reset(); }

    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

    ScopedHandle(ScopedHandle&& other) noexcept
        : handle_(std::exchange(other.handle_, Traits::Invalid())) {}

    ScopedHandle& operator=(ScopedHandle&& other) noexcept {
        if (this != &other) {
            Reset();
            handle_ = std::exchange(other.handle_, Traits::Invalid());
        }
        return *this;
    }

    void Reset(HandleType new_handle = Traits::Invalid()) noexcept {
        if (Traits::IsValid(handle_)) {
            const ScopedLastErrorRestore preserve_error;
            Traits::Close(handle_);
        }
        handle_ = new_handle;
    }

    HandleType Get() const noexcept { return handle_; }

    // Release ownership of the underlying handle and return it to caller (e.g. COM [out] parameters).
    HandleType Detach() noexcept {
        return std::exchange(handle_, Traits::Invalid());
    }

    // Reset and return address of underlying handle for Win32 out-parameters (e.g. RegOpenKeyExW).
    HandleType* Put() noexcept {
        Reset();
        return &handle_;
    }

    // Pointer-like access when HandleType is an interface/struct pointer (e.g. ScopedD2DObject<T>).
    HandleType operator->() const noexcept { return handle_; }

    bool IsValid() const noexcept { return Traits::IsValid(handle_); }
    explicit operator bool() const noexcept { return IsValid(); }

private:
    HandleType handle_ = Traits::Invalid();
};

// Generic Traits template for Win32/COM pointer handles whose invalid value is nullptr.
template <typename T, auto CloseFn>
struct NullHandleTraits {
    using HandleType = T;
    static constexpr HandleType Invalid() noexcept { return nullptr; }
    static constexpr bool IsValid(const HandleType& h) noexcept { return h != nullptr; }
    static void Close(HandleType h) noexcept { CloseFn(h); }
};

struct KernelHandleTraits {
    using HandleType = HANDLE;
    static constexpr HandleType Invalid() noexcept { return nullptr; }
    static bool IsValid(const HandleType& h) noexcept { return h != INVALID_HANDLE_VALUE && h != nullptr; }
    static void Close(HandleType h) noexcept { ::CloseHandle(h); }
};

struct FileHandleTraits : KernelHandleTraits {
    static HandleType Invalid() noexcept { return INVALID_HANDLE_VALUE; }
};

struct WindowTraits {
    using HandleType = HWND;
    static constexpr HandleType Invalid() noexcept { return nullptr; }
    static constexpr bool IsValid(const HandleType& hwnd) noexcept { return hwnd != nullptr; }
    static void Close(HandleType hwnd) noexcept {
        if (::IsWindow(hwnd)) {
            ::DestroyWindow(hwnd);
        }
    }
};

using ScopedFileHandle   = ScopedHandle<FileHandleTraits>;
using ScopedKernelHandle = ScopedHandle<KernelHandleTraits>;
using ScopedMappedView   = ScopedHandle<NullHandleTraits<const void*, &::UnmapViewOfFile>>;
using ScopedRegKey       = ScopedHandle<NullHandleTraits<HKEY, &::RegCloseKey>>;
using ScopedLocalAlloc   = ScopedHandle<NullHandleTraits<HLOCAL, &::LocalFree>>;
using ScopedGlobalAlloc  = ScopedHandle<NullHandleTraits<HGLOBAL, &::GlobalFree>>;
using ScopedCoTaskMem    = ScopedHandle<NullHandleTraits<void*, &::CoTaskMemFree>>;
using ScopedMemoryDC     = ScopedHandle<NullHandleTraits<HDC, &::DeleteDC>>;
using ScopedIcon         = ScopedHandle<NullHandleTraits<HICON, &::DestroyIcon>>;
using ScopedBstr         = ScopedHandle<NullHandleTraits<BSTR, &::SysFreeString>>;
using ScopedMenu         = ScopedHandle<NullHandleTraits<HMENU, &::DestroyMenu>>;
using ScopedImageList    = ScopedHandle<NullHandleTraits<HIMAGELIST, &::ImageList_Destroy>>;
using ScopedModule       = ScopedHandle<NullHandleTraits<HMODULE, &::FreeLibrary>>;
using ScopedWindow       = ScopedHandle<WindowTraits>;

template <typename GdiHandleT>
using ScopedGdiHandle    = ScopedHandle<NullHandleTraits<GdiHandleT, &::DeleteObject>>;

// Generic non-movable RAII guard for scope-bound resources whose cleanup requires both a context and a resource state.
template <typename Traits>
class ScopedContextGuard final {
public:
    using ContextType  = typename Traits::ContextType;
    using ResourceType = typename Traits::ResourceType;

    template <typename... Args>
    explicit ScopedContextGuard(ContextType ctx = ContextType{}, Args&&... args) noexcept
        : ctx_(ctx) {
        if constexpr (requires { Traits::Acquire(ctx, error_, std::forward<Args>(args)...); }) {
            res_ = Traits::Acquire(ctx, error_, std::forward<Args>(args)...);
        } else {
            res_ = Traits::Acquire(ctx, std::forward<Args>(args)...);
            error_ = Traits::IsValid(res_) ? ERROR_SUCCESS : ::GetLastError();
        }
    }

    ~ScopedContextGuard() noexcept {
        if (Traits::IsValid(res_)) {
            const ScopedLastErrorRestore preserve_error;
            Traits::Release(ctx_, res_);
        }
    }

    ScopedContextGuard(const ScopedContextGuard&) = delete;
    ScopedContextGuard& operator=(const ScopedContextGuard&) = delete;
    ScopedContextGuard(ScopedContextGuard&&) = delete;
    ScopedContextGuard& operator=(ScopedContextGuard&&) = delete;

    ResourceType Get() const noexcept { return res_; }
    DWORD Error() const noexcept { return error_; }
    bool IsValid() const noexcept { return Traits::IsValid(res_); }
    bool IsOpen() const noexcept { return IsValid(); }
    explicit operator bool() const noexcept { return IsValid(); }

private:
    ContextType ctx_{};
    ResourceType res_ = Traits::Invalid();
    DWORD error_ = ERROR_SUCCESS;
};

struct ClipboardGuardTraits {
    using ContextType  = HWND;
    using ResourceType = bool;
    static constexpr bool Invalid() noexcept { return false; }
    static constexpr bool IsValid(bool opened) noexcept { return opened; }
    static bool Acquire(HWND owner, DWORD& out_error) noexcept {
        if (::OpenClipboard(owner) != FALSE) {
            out_error = ERROR_SUCCESS;
            return true;
        }
        const DWORD err = ::GetLastError();
        out_error = (err != ERROR_SUCCESS) ? err : ERROR_ACCESS_DENIED;
        return false;
    }
    static void Release(HWND /*owner*/, bool /*opened*/) noexcept { ::CloseClipboard(); }
};

inline constexpr int
    kClipboardOpenAttempts = 100;
inline constexpr DWORD
    kClipboardRetryDelayMs = 5;

template <typename T>
struct GlobalLockGuardTraits {
    using ContextType  = HGLOBAL;
    using ResourceType = T*;
    static constexpr ResourceType Invalid() noexcept { return nullptr; }
    static constexpr bool IsValid(ResourceType ptr) noexcept { return ptr != nullptr; }
    static ResourceType Acquire(HGLOBAL hmem, DWORD& out_error) noexcept {
        if (!hmem) {
            out_error = ERROR_INVALID_HANDLE;
            return nullptr;
        }
        const auto ptr = static_cast<ResourceType>(::GlobalLock(hmem));
        if (ptr) {
            out_error = ERROR_SUCCESS;
            return ptr;
        }
        const DWORD err = ::GetLastError();
        out_error = (err != ERROR_SUCCESS) ? err : ERROR_LOCK_FAILED;
        return nullptr;
    }
    static void Release(HGLOBAL hmem, ResourceType /*ptr*/) noexcept { ::GlobalUnlock(hmem); }
};

using ScopedClipboard = ScopedContextGuard<ClipboardGuardTraits>;

template <typename T>
using ScopedGlobalLock = ScopedContextGuard<GlobalLockGuardTraits<T>>;

// RAII wrapper for a Kernel Transaction Manager (KTM) transaction handle used with RegCreateKeyTransactedW.
// Automatically rolls back and closes the transaction on destruction unless Commit() succeeds.
class ScopedKernelTransaction final {
public:
    ScopedKernelTransaction() noexcept
        : handle_(::CreateTransaction(nullptr, nullptr, 0, 0, 0, 0, nullptr)) {
        if (!IsValid()) {
            const DWORD err = ::GetLastError();
            error_ = (err != ERROR_SUCCESS) ? err : ERROR_GEN_FAILURE;
        }
    }

    explicit ScopedKernelTransaction(HANDLE h) noexcept
        : handle_(h), error_(IsValid() ? ERROR_SUCCESS : ERROR_INVALID_HANDLE) {}

    ~ScopedKernelTransaction() noexcept {
        Reset();
    }

    ScopedKernelTransaction(const ScopedKernelTransaction&) = delete;
    ScopedKernelTransaction& operator=(const ScopedKernelTransaction&) = delete;

    ScopedKernelTransaction(ScopedKernelTransaction&& other) noexcept
        : handle_(std::exchange(other.handle_, INVALID_HANDLE_VALUE)),
          committed_(std::exchange(other.committed_, false)),
          error_(std::exchange(other.error_, ERROR_INVALID_HANDLE)) {}

    ScopedKernelTransaction& operator=(ScopedKernelTransaction&& other) noexcept {
        if (this != &other) {
            Reset();
            handle_ = std::exchange(other.handle_, INVALID_HANDLE_VALUE);
            committed_ = std::exchange(other.committed_, false);
            error_ = std::exchange(other.error_, ERROR_INVALID_HANDLE);
        }
        return *this;
    }

    bool Commit() noexcept {
        if (!IsValid() || committed_) {
            error_ = ERROR_INVALID_STATE;
            return false;
        }
        if (::CommitTransaction(handle_) == FALSE) {
            const DWORD err = ::GetLastError();
            error_ = (err != ERROR_SUCCESS) ? err : ERROR_GEN_FAILURE;
            return false;
        }
        error_ = ERROR_SUCCESS;
        committed_ = true;
        return true;
    }

    void Reset() noexcept {
        if (IsValid()) {
            const ScopedLastErrorRestore preserve_error;
            if (!committed_) {
                ::RollbackTransaction(handle_);
            }
            ::CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
        committed_ = false;
    }

    HANDLE Get() const noexcept { return handle_; }
    DWORD Error() const noexcept { return error_; }
    bool IsValid() const noexcept { return handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr; }
    bool IsCommitted() const noexcept { return committed_; }
    explicit operator bool() const noexcept { return IsValid(); }

private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    bool committed_ = false;
    DWORD error_ = ERROR_SUCCESS;
};

} // namespace qiqi
