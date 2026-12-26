// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "ime/comp/attribute.h"
#include "ime/comp/range.h"
#include "ime/comp/state.h"
#include <functional>
#include <string_view>
#include <utility>

namespace qiqi {

enum class CompositionFinishKind { Commit, Cancel };

// Retain the acquired range through the caller's original termination scope.
struct CompositionTerminationResult {
    Microsoft::WRL::ComPtr<ITfRange> range;
    bool may_reset = false;
    CompositionExitOutcome outcome;
};

template <typename IsCurrent>
[[nodiscard]] CompositionTerminationResult ClearTerminatedCompositionInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, gsl::not_null<ITfComposition*> composition,
    IsCurrent is_current,
    CompositionExitPolicy policy =
        MakeCompositionExitPolicy(CompositionExitReason::HostTermination)) {
    CompositionTerminationResult result;
    if (policy.authority == CompositionExitAuthority::None) {
        result.may_reset = is_current();
        return result;
    }
    const HRESULT range_hr = composition->GetRange(&result.range);
    result.outcome.range = range_hr;
    if (log::CheckHResult(range_hr, "HostTermination::GetRange")) {
        if (result.range) {
            if (policy.MayDiscardText()) {
                if (!is_current()) return result;
                const auto trace_range_state = [&](std::string_view stage) {
                    BOOL empty = FALSE;
                    const HRESULT empty_hr = result.range->IsEmpty(ec, &empty);
                    QIQI_LOG_CTX(
                        FAILED(empty_hr) ? log::Level::warn : log::Level::debug,
                        (log::LogContext{log::Keyword::Composition}),
                        "HostTermination(stage={}, empty_hr=0x{:08x}, empty={})",
                        stage, gsl::narrow_cast<unsigned int>(empty_hr),
                        SUCCEEDED(empty_hr) ? (empty != FALSE ? 1 : 0) : -1);
                };
                trace_range_state("range-before-discard");
                if (!is_current()) return result;
                result.outcome.text = result.range->SetText(ec, 0, L"", 0);
                QIQI_LOG_CAT_DEBUG(log::Keyword::Composition,
                    "HostTermination(stage=discard-unfinished-text, hr=0x{:08x})",
                    gsl::narrow_cast<unsigned int>(*result.outcome.text));
                std::ignore = log::CheckHResult(
                    *result.outcome.text, "HostTermination::DiscardUnfinishedText");
                if (!is_current()) return result;
                trace_range_state("range-after-discard");
                if (!is_current()) return result;
            }
            result.outcome.display_attribute = ClearCompositionDisplayAttribute(
                ec, context, result.range.Get(), is_current);
        } else {
            QIQI_LOG_CAT_WARN(
                log::Keyword::Composition,
                "HostTermination::GetRange returned no range (hr=0x{:08x})",
                gsl::narrow_cast<unsigned int>(range_hr));
            if (policy.MayDiscardText()) result.outcome.text = E_UNEXPECTED;
        }
    } else if (policy.MayDiscardText()) {
        result.outcome.text = range_hr;
    }
    result.may_reset = is_current();
    return result;
}

// The caller has already routed tracked and unrelated composition notifications.
template <typename IsCurrent, typename Reset>
HRESULT CompleteCurrentCompositionTermination(
    TfEditCookie ec, const ITfComposition* notification, CompositionLifecycleState& state,
    IsCurrent is_current, Reset reset,
    CompositionExitPolicy policy =
        MakeCompositionExitPolicy(CompositionExitReason::HostTermination)) {
    CompositionExitOutcome outcome;
    if (notification && state.Context()) {
        const EditSessionTicket ticket{state.Epoch(), state.Context().Get()};
        {
            const Microsoft::WRL::ComPtr<ITfContext> context_holder = state.Context();
            const Microsoft::WRL::ComPtr<ITfComposition> composition_holder = state.TakeComposition();
            const auto terminated = ClearTerminatedCompositionInSession(
                ec, context_holder.Get(), composition_holder.Get(),
                [&is_current, ticket]() noexcept(noexcept(is_current(ticket))) {
                    return is_current(ticket);
                }, policy);
            outcome = std::move(terminated.outcome);
            if (!terminated.may_reset) {
                return outcome.RequiredError();
            }
        }
        // Releasing branch-local COM owners can reenter before the reset.
        if (!is_current(ticket)) return outcome.RequiredError();
    }
    reset();
    return outcome.RequiredError();
}

template <typename IsCurrent, typename Reset>
HRESULT HandleCompositionTermination(
    TfEditCookie ec, const ITfComposition* notification, CompositionLifecycleState& state,
    uint64_t service_id, const GUID& activity, IsCurrent is_current, Reset reset,
    CompositionExitPolicy policy =
        MakeCompositionExitPolicy(CompositionExitReason::HostTermination)) {
    if (state.Cleanups().HandleTermination(ec, notification, activity)) {
        return S_OK;
    }
    if (notification && notification != state.Composition().Get()) {
        QIQI_LOG_ACT_INFO(
            log::Level::debug,
            log::Keyword::Lifecycle,
            &activity,
            "TsfLifecycle(service={}, stage=host-termination-ignored, activation={}, context={})",
            service_id, state.Epoch().activation, state.Epoch().context);
        return S_OK;
    }
    QIQI_LOG_ACT_INFO(
        log::Level::debug,
        log::Keyword::Lifecycle,
        &activity,
        "TsfLifecycle(service={}, stage=host-terminated-current, activation={}, context={}, has_composition={}, discard_text={})",
        service_id, state.Epoch().activation, state.Epoch().context, state.Composition() != nullptr,
        policy.text_mode == CompositionCleanupMode::DiscardText);
    return CompleteCurrentCompositionTermination(
        ec, notification, state, std::ref(is_current), std::ref(reset), policy);
}

// The caller retains the context/composition and detaches current state in before_end.
template <typename IsCurrent, typename BeforeEnd>
HRESULT FinishCompositionInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, gsl::not_null<ITfComposition*> composition,
    CompositionFinishKind kind, std::wstring_view text, IsCurrent is_current, BeforeEnd before_end) {
    const bool commit = kind == CompositionFinishKind::Commit;
    const auto range_operation = commit ? "CommitComposition::GetRange" : "CancelComposition::GetRange";
    Microsoft::WRL::ComPtr<ITfRange> range;
    const HRESULT range_hr = composition->GetRange(&range);
    const bool got_range = log::CheckHResult(range_hr, range_operation);
    HRESULT text_result =
        commit ? range_hr : S_OK;
    if (got_range && !range) {
        QIQI_LOG_WARN("{} returned no range (hr=0x{:08x})", range_operation,
                      gsl::narrow_cast<unsigned int>(range_hr));
        if (commit) text_result = E_UNEXPECTED;
    }
    if (got_range && range) {
        if (!is_current()) return commit ? E_ABORT : S_OK;
        if (commit) {
            std::ignore = ClearCompositionDisplayAttribute(ec, context, range.Get(), is_current);
            if (!is_current()) return E_ABORT;
            text_result = WriteCompositionTextAndCaret(
                ec, context, range.Get(), text, is_current);
        } else {
            const HRESULT clear_result =
                range->SetText(ec, 0, L"", 0);
            std::ignore = log::CheckHResult(
                clear_result,
                "CancelComposition::SetText");
            text_result = clear_result;
        }
    }
    if (!is_current()) return text_result;
    before_end();
    std::ignore = log::CheckHResult(
        composition->EndComposition(ec), commit ? "CommitComposition::EndComposition" : "CancelComposition::EndComposition");
    return text_result;
}

template <typename IsCurrent>
HRESULT InsertCommittedTextInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, std::wstring_view text, IsCurrent is_current) {
    if (text.empty()) return S_FALSE;
    Microsoft::WRL::ComPtr<ITfInsertAtSelection> insertion;
    const HRESULT insertion_hr = context->QueryInterface(IID_PPV_ARGS(&insertion));
    if (!log::CheckHResult(insertion_hr, "DirectCommit::QueryInterface(ITfInsertAtSelection)")) return insertion_hr;
    if (!insertion) {
        QIQI_LOG_WARN("DirectCommit::QueryInterface(ITfInsertAtSelection) returned no interface (hr=0x{:08x})",
                      gsl::narrow_cast<unsigned int>(insertion_hr));
        return E_UNEXPECTED;
    }
    if (!is_current()) return E_ABORT;
    Microsoft::WRL::ComPtr<ITfRange> inserted_range;
    const HRESULT result =
        insertion->InsertTextAtSelection(
            ec, 0, text.data(),
            gsl::narrow_cast<LONG>(
                text.size()),
            &inserted_range);
    if (!log::CheckHResult(result, "DirectCommit::InsertTextAtSelection")) return result;
    if (!is_current()) return E_ABORT;
    if (!inserted_range) {
        QIQI_LOG_CAT_WARN(log::Keyword::Composition,
            "DirectCommit::InsertTextAtSelection returned no inserted range (hr=0x{:08x})",
            gsl::narrow_cast<unsigned int>(result));
        return E_UNEXPECTED;
    }
    // Hosts may insert text without advancing their selection.
    const HRESULT caret = SetCaretAtRangeEndInSession(ec, context, *inserted_range.Get(), std::ref(is_current));
    return caret == S_OK ? result : caret;
}

template <typename IsCurrent>
HRESULT FinishOrInsertCompositionInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, CompositionLifecycleState& state,
    bool& has_valid_caret_pos, CompositionFinishKind kind, std::wstring_view text, IsCurrent is_current) {
    const CompositionEditGuard guard(state.Composition(), std::ref(is_current));
    if (!guard.Composition()) {
        if (kind == CompositionFinishKind::Cancel) {
            has_valid_caret_pos = false;
            return S_OK;
        }
        return InsertCommittedTextInSession(
            ec, context, text, std::ref(guard));
    }
    return FinishCompositionInSession(
        ec, context, guard.Composition().Get(), kind, text, std::ref(guard),
        [&state, &has_valid_caret_pos]() noexcept {
            state.ClearComposition();
            has_valid_caret_pos = false;
        });
}

} // namespace qiqi
