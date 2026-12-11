// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/storage/datawire.h"

namespace qiqi::data {

HRESULT CanApply(bool& available) noexcept;
using ApplyOverrideForTest = HRESULT (*)(const Request&, Result&) noexcept;
void SetApplyOverrideForTest(ApplyOverrideForTest override) noexcept;
bool HasApplyOverrideForTest() noexcept;
HRESULT Apply(
    const Request& request, Result& result, const trace::Context& trace) noexcept;
HRESULT Apply(
    std::span<const Mutation> mutations, Result& result, const trace::Context& trace) noexcept;
HRESULT Apply(const Request& request, const trace::Context& trace) noexcept;
HRESULT Apply(std::span<const Mutation> mutations, const trace::Context& trace) noexcept;

} // namespace qiqi::data
