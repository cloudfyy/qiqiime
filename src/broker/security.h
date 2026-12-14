// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace qiqi::broker {

enum class CallerAccess {
    Read,
    Mutation,
    SubmitWrite,
};

struct CallerIdentity {
    bool user_match = false;
    bool session_match = false;
    bool app_container = false;
    bool has_lpac_com = false;
};

constexpr bool IsCallerIdentityAllowed(
    CallerAccess access,
    const CallerIdentity& identity) noexcept {
    if (access == CallerAccess::SubmitWrite) {
        return identity.user_match && identity.session_match && identity.app_container && identity.has_lpac_com;
    }
    const bool supported_access =
        access == CallerAccess::Read ||
        access == CallerAccess::Mutation;
    return supported_access &&
        identity.user_match &&
        (identity.session_match ||
         identity.app_container);
}

} // namespace qiqi::broker
