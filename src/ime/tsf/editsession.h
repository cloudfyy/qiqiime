// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <msctf.h>
#include <cstdint>
#include <functional>
#include <new>
#include <stdexcept>
#include <system_error>

#include "common/log/logger.h"
#include "common/support/comobj.h"

namespace qiqi {

template <typename Callback>
HRESULT InvokeTsfCallback(std::string_view operation, Callback&& callback) noexcept {
    HRESULT failure = E_UNEXPECTED;
    try {
        return callback();
    } catch (const std::bad_alloc&) {
        failure = E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        failure = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    } catch (const std::system_error& error) {
        failure = SystemErrorToHResult(error);
    } catch (...) {
        failure = E_UNEXPECTED;
    }
    std::ignore = log::CheckHResult(failure, operation);
    return failure;
}

struct EditSessionEpoch {
    uint64_t activation = 0;
    uint64_t context = 0;
};

// Non-owning identity: callbacks must retain their existing strong COM references.
// Detached composition cleanup deliberately does not use this cancellation ticket.
struct EditSessionTicket {
    EditSessionEpoch epoch;
    const ITfContext* target = nullptr;

    [[nodiscard]] bool Matches(EditSessionEpoch current, const ITfContext* context) const noexcept {
        return epoch.activation == current.activation && epoch.context == current.context && target == context;
    }
};

// Generic modern C++ wrapper for ITfEditSession
// TSF requires all document reads/writes and GetTextExt calls to happen inside DoEditSession.
class LambdaEditSession final : public ComObjectBase<LambdaEditSession, ITfEditSession> {
public:
    using Callback = std::function<HRESULT(TfEditCookie)>;

    explicit LambdaEditSession(Callback cb) noexcept : callback_(std::move(cb)) {}
    ~LambdaEditSession() noexcept = default;

    // ITfEditSession
    STDMETHODIMP DoEditSession(TfEditCookie ec) noexcept override {
        return InvokeTsfCallback("LambdaEditSession::DoEditSession", [&] {
            return callback_ ? callback_(ec) : E_FAIL;
        });
    }

private:
    Callback callback_;
};

} // namespace qiqi
