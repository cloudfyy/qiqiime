// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <msctf.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <string_view>
#include <utility>

#include "common/log/logger.h"

namespace qiqi {

// The caller validates entry and retains the target/guard owners for this synchronous operation.
template <typename IsCurrent>
HRESULT SetCaretAtRangeEndInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, ITfRange& range, IsCurrent is_current) {
    const HRESULT collapsed = range.Collapse(ec, TF_ANCHOR_END);
    const bool succeeded = log::CheckHResult(collapsed, "SetCaretAtRangeEnd::Collapse");
    const bool current = is_current();
    if (!succeeded) return collapsed;
    if (!current) return E_ABORT;

    const TF_SELECTION caret{.range = &range, .style = {TF_AE_NONE, FALSE}};
    const HRESULT selected = context->SetSelection(ec, 1, &caret);
    std::ignore = log::CheckHResult(selected, "SetCaretAtRangeEnd::SetSelection");
    return selected;
}

template <typename IsCurrent>
HRESULT WriteCompositionTextAndCaret(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, gsl::not_null<ITfRange*> range,
    std::wstring_view text, IsCurrent is_current) {
    const HRESULT text_result =
        range->SetText(
            ec, 0, text.data(),
            gsl::narrow_cast<LONG>(
                text.size()));
    std::ignore = log::CheckHResult(
        text_result,
        "SetRangeTextAndCollapseCaret::SetText");
    if (!is_current() || FAILED(text_result)) return text_result;
    Microsoft::WRL::ComPtr<ITfRange> caret_range;
    const HRESULT clone_hr = range->Clone(&caret_range);
    if (!log::CheckHResult(clone_hr, "SetRangeTextAndCollapseCaret::Clone")) return text_result;
    if (!caret_range) {
        QIQI_LOG_WARN("SetRangeTextAndCollapseCaret::Clone returned no range (hr=0x{:08x})",
                       gsl::narrow_cast<unsigned int>(clone_hr));
        return text_result;
    }
    if (!is_current()) return text_result;
    std::ignore = SetCaretAtRangeEndInSession(ec, context, *caret_range.Get(), std::ref(is_current));
    return text_result;
}

} // namespace qiqi
