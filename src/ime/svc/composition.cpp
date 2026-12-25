// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/service.h"
#include "ime/comp/edit.h"
#include "ime/comp/finish.h"
#include "ime/comp/layout.h"
#include "ime/comp/presentation.h"
#include "ime/comp/start.h"
#include "ime/comp/target.h"
#include "ime/comp/update.h"
#include "ime/tsf/editsession.h"
#include "common/log/metric.h"
#include "common/log/logger.h"
#include "common/ui/dpi.h"
#include <new>

namespace qiqi {

namespace {

bool QueryGuiThreadOrCursorFallbackRect(RECT& out_rc) noexcept {
    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    if (QueryLayoutGuiThreadInfo(gti)) {
        if (gti.hwndCaret && (gti.rcCaret.right > gti.rcCaret.left || gti.rcCaret.bottom > gti.rcCaret.top)) {
            POINT top_left{gti.rcCaret.left, gti.rcCaret.top};
            POINT bottom_right{gti.rcCaret.right, gti.rcCaret.bottom};
            if (::ClientToScreen(gti.hwndCaret, &top_left) && ::ClientToScreen(gti.hwndCaret, &bottom_right)) {
                out_rc = RECT{top_left.x, top_left.y, bottom_right.x, bottom_right.y};
                return true;
            }
        }
        if (gti.hwndFocus) {
            RECT focus_rc{};
            if (::GetWindowRect(gti.hwndFocus, &focus_rc)) {
                const auto monitor = QueryMonitorForPoint(POINT{focus_rc.left, focus_rc.top}, gti.hwndFocus);
                out_rc = ComputeFocusedWindowFallbackCaretRect(focus_rc, monitor.dpi);
                return true;
            }
        }
    }
    POINT cursor_pt{};
    if (::GetCursorPos(&cursor_pt)) {
        const auto monitor = QueryMonitorForPoint(cursor_pt);
        out_rc = ComputeFallbackCaretRect(cursor_pt, monitor.dpi);
        return true;
    }
    return false;
}

bool NeedsPostEditLayoutRefresh(const CandidateUI& ui) noexcept {
    if (!ui.HasPopupForLayoutRefresh()) return false;
    const HWND popup = ui.WindowHandle();
    GUITHREADINFO gui{};
    gui.cbSize = sizeof(gui);
    if (!QueryLayoutGuiThreadInfo(gui)) {
        QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "CandidatePosition::GetGUIThreadInfo failed (error={})",
                           ::GetLastError());
        return false;
    }
    const auto* const focus_root = gui.hwndFocus ? ::GetAncestor(gui.hwndFocus, GA_ROOT) : nullptr;
    const HWND owner = ::GetWindow(popup, GW_OWNER);
    const bool owner_matches_focus = focus_root && owner &&
        (focus_root == owner || focus_root == ::GetAncestor(owner, GA_ROOT));
    QIQI_LOG_CAT_DEBUG(log::Keyword::UI,
        "CandidatePosition(stage=initial-layout-eligibility, has_native_caret={}, owner_matches_focus={})",
        gui.hwndCaret != nullptr, owner_matches_focus);
    return !gui.hwndCaret && owner_matches_focus;
}

} // namespace

// ITfCompositionSink: called when the host application forcefully terminates composition
// (e.g. user clicked elsewhere, switched Excel cell, or DOM re-rendered)
STDMETHODIMP QiQiTextService::OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) {
    const ComPtr<QiQiTextService> self_holder(this);
    return HandleCompositionTermination(
        ecWrite, pComposition, composition_lifecycle_, service_log_id_, current_lifecycle_activity_,
        [this](EditSessionTicket ticket) noexcept { return IsCompositionEditCurrent(ticket, nullptr); },
        [this] { ResetCompositionAndUI(); },
        MakeCompositionExitPolicy(
            CompositionExitReason::HostTermination, UnfinishedInputCleanupMode()));
}

void QiQiTextService::ScheduleCompositionCleanup(CompositionCleanupMode mode) {
    ScheduleCurrentCompositionCleanup(composition_lifecycle_, client_id_, service_log_id_,
        current_lifecycle_activity_,
        MakeCompositionExitPolicy(CompositionExitReason::OwnedCleanup, mode));
}

// ITfTextLayoutSink: called when an async host (Chromium/VS Code/WPF/Word) updates its text layout
STDMETHODIMP QiQiTextService::OnLayoutChange(
    ITfContext* pic, TfLayoutCode lcode, ITfContextView* pView) {
    return EnterCompositionLayoutNotification(
        pic, lcode, composition_lifecycle_, service_log_id_, current_lifecycle_activity_,
        [this]() noexcept { return candidate_ui_ != nullptr; },
        [this, pic, pView](const GUID& layout_act_id) {
            RequestCandidateWindowLayout(gsl::not_null<ITfContext*>(pic), ComPtr<ITfContextView>(pView), layout_act_id);
    });
}

void QiQiTextService::RequestCandidateWindowLayout(
    gsl::not_null<ITfContext*> context, ComPtr<ITfContextView> view, const GUID& activity,
    ComPtr<ITfComposition> expected_composition) {
    const ComPtr<ITfContext> target(context.get());
    const ComPtr<QiQiTextService> self(this);
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    const bool defer = expected_composition != nullptr;
    const auto session = MakeComObject<LambdaEditSession>(
        [self, task = CompositionLayoutTask(target, std::move(view), ticket, activity),
         expected_composition = std::move(expected_composition)](TfEditCookie ec) -> HRESULT {
            const auto is_current = [&](EditSessionTicket expected) noexcept {
                return expected_composition ?
                    self->IsCompositionEditCurrent(expected, expected_composition.Get()) :
                    self->IsEditSessionCurrent(expected);
            };
            return ExecuteCompositionLayoutInSession(
                ec, task, self->current_lifecycle_activity_, self->service_log_id_, is_current,
                [&self, &is_current, &task, &expected_composition](
                    TfEditCookie cookie, gsl::not_null<ITfContext*> target_context,
                    const ComPtr<ITfContextView>& target_view) {
                    const AccessPolicy policy = self->EvaluateContextAccessInSession(
                        cookie, target_context, task.Ticket(), true);
                    if (!policy.can_input || !is_current(task.Ticket())) return;
                    if (!self->TraceCandidateInputGeometryInSession(
                            cookie, target_context,
                            expected_composition ? "post-edit-read" : "layout-notification-read",
                            target_view.Get())) return;
                    self->UpdateCandidateWindowPositionInSession(cookie, target_context, target_view);
                });
        });
    RequestCompositionLayoutSession(
        context, gsl::not_null<ITfEditSession*>(session.Get()), client_id_, ticket, service_log_id_, activity, defer);
}

void QiQiTextService::RefreshCandidateLayoutOnKeyRelease(ITfContext* context, uint32_t key) noexcept {
    if (!initial_layout_key_release_key_ || key != initial_layout_key_release_key_ || !context ||
        context != composition_lifecycle_.Context().Get() || GetInputBlockReason() != InputBlockReason::None) return;
    const ComPtr<QiQiTextService> self(this);
    const auto composition = composition_lifecycle_.Composition();
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context};
    initial_layout_key_release_key_ = 0;
    if (!composition || !candidate_ui_ || !has_valid_caret_pos_ ||
        !NeedsPostEditLayoutRefresh(*candidate_ui_.Get()) ||
        !IsCompositionEditCurrent(ticket, composition.Get())) return;
    try {
        const GUID activity = log::CreateActivityId();
        QIQI_LOG_ACT_START(log::Level::debug, log::Keyword::UI, &activity, &current_lifecycle_activity_,
            "CandidatePosition(service={}, stage=initial-key-release-recheck, activation={}, context={})",
            service_log_id_, ticket.epoch.activation, ticket.epoch.context);
        RequestCandidateWindowLayout(gsl::not_null<ITfContext*>(context), {}, activity, composition);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_CAT_ERROR(log::Keyword::UI,
            "CandidatePosition::KeyReleaseRequest allocation failed (hr=0x{:08x})",
            gsl::narrow_cast<unsigned int>(E_OUTOFMEMORY));
    }
}

bool QiQiTextService::TraceCandidateInputGeometryInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, std::string_view stage,
    ITfContextView* notification_view) {
    if (!log::ShouldLog(log::Level::debug, log::Keyword::UI)) return true;
    const ComPtr<ITfContext> target(context.get());
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    const CompositionEditGuard guard(composition_lifecycle_.Composition(),
        [this, ticket](const ITfComposition* composition) noexcept {
            return IsCompositionEditCurrent(ticket, composition);
        });
    if (!guard.Current()) return false;
    TF_SELECTION selection{};
    ULONG fetched = 0;
    const HRESULT selection_hr = context->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
    ComPtr<ITfRange> selection_range;
    selection_range.Attach(selection.range);
    QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
        "CandidateGeometry(service={}, stage={}, source=selection, hr=0x{:08x}, fetched={}, has_range={})",
        service_log_id_, stage, gsl::narrow_cast<unsigned int>(selection_hr), fetched, selection_range != nullptr);
    if (!guard.Current()) return false;
    if (FAILED(selection_hr) || fetched != 1 || !selection_range) return true;
    const auto trace_window = [&](std::string_view source, HWND window) {
        RECT rect{};
        const BOOL got_rect = window && ::GetWindowRect(window, &rect);
        const DWORD error = window && !got_rect ? ::GetLastError() : ERROR_SUCCESS;
        const UINT dpi = got_rect ? ::GetDpiForWindow(window) : 0;
        QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
            "CandidateGeometry(service={}, stage={}, source={}, has_window={}, queried={}, error={}, dpi={}, rect=({}, {}, {}, {}))",
            service_log_id_, stage, source, window != nullptr, got_rect != FALSE, error,
            dpi, rect.left, rect.top, rect.right, rect.bottom);
    };
    const auto trace_rect = [&](std::string_view source, HRESULT hr, const RECT& rect, BOOL clipped = FALSE) {
        QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
            "CandidateGeometry(service={}, stage={}, source={}, hr=0x{:08x}, rect=({}, {}, {}, {}), clipped={})",
            service_log_id_, stage, source, gsl::narrow_cast<unsigned int>(hr),
            rect.left, rect.top, rect.right, rect.bottom, clipped != FALSE);
    };
    GUITHREADINFO gui{};
    gui.cbSize = sizeof(gui);
    const BOOL got_gui = QueryLayoutGuiThreadInfo(gui);
    const DWORD gui_error = got_gui ? ERROR_SUCCESS : ::GetLastError();
    QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
        "CandidateGeometry(service={}, stage={}, source=gui-thread, queried={}, error={}, has_native_caret={})",
        service_log_id_, stage, got_gui != FALSE, gui_error, gui.hwndCaret != nullptr);
    if (got_gui) {
        trace_window("focus-window", gui.hwndFocus);
        trace_window("active-window", gui.hwndActive);
    }
    if (!guard.Current()) return false;
    ComPtr<ITfContextView> view;
    const HRESULT view_hr = context->GetActiveView(&view);
    QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
        "CandidateGeometry(service={}, stage={}, source=active-view, hr=0x{:08x}, has_view={}, "
        "has_notification_view={}, same_as_notification={})",
        service_log_id_, stage, gsl::narrow_cast<unsigned int>(view_hr), view != nullptr,
        notification_view != nullptr, notification_view && notification_view == view.Get());
    if (!guard.Current()) return false;
    const auto trace_view = [&](gsl::not_null<ITfContextView*> diagnostic_view, bool notified) {
        RECT screen{};
        const HRESULT screen_hr = diagnostic_view->GetScreenExt(&screen);
        trace_rect(notified ? "notification-view-screen" : "view-screen", screen_hr, screen);
        if (!guard.Current()) return false;
        HWND window = nullptr;
        const HRESULT window_hr = diagnostic_view->GetWnd(&window);
        QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
            "CandidateGeometry(service={}, stage={}, source={}, hr=0x{:08x}, has_window={})",
            service_log_id_, stage, notified ? "notification-view-window" : "view-window",
            gsl::narrow_cast<unsigned int>(window_hr), window != nullptr);
        if (!guard.Current()) return false;
        if (SUCCEEDED(window_hr)) {
            trace_window(notified ? "notification-view-window-bounds" : "view-window-bounds", window);
        }
        RECT rect{};
        BOOL clipped = FALSE;
        const HRESULT extent_hr = diagnostic_view->GetTextExt(ec, selection_range.Get(), &rect, &clipped);
        trace_rect(notified ? "notification-selection-extent" : "selection-extent", extent_hr, rect, clipped);
        return guard.Current();
    };
    if (SUCCEEDED(view_hr) && view && !trace_view(gsl::not_null<ITfContextView*>(view.Get()), false)) return false;
    if (notification_view && notification_view != view.Get() &&
        !trace_view(gsl::not_null<ITfContextView*>(notification_view), true)) return false;
    return guard.Current();
}

CompositionCleanupMode QiQiTextService::UnfinishedInputCleanupMode() const noexcept {
    return config_.commit_on_english_switch
        ? CompositionCleanupMode::PreserveText : CompositionCleanupMode::DiscardText;
}

void QiQiTextService::ResetCompositionForInputMethodSwitch() {
    QIQI_LOG_CAT_DEBUG(log::Keyword::Composition,
        "Unfinished input on input-method switch: preserve_text={}", config_.commit_on_english_switch);
    ResetCompositionAndUI(true, UnfinishedInputCleanupMode());
}

void QiQiTextService::ResetCompositionAndUI(bool try_host_cleanup, CompositionCleanupMode mode) {
    if (!preparing_input_context_) {
        if (shift_tap_.IsCandidate()) {
            LogShiftTap("ResetCompositionAndUI", 0, composition_lifecycle_.Context().Get(), false, "context-reset-cancelled");
        }
        shift_tap_.Reset();
    }
    engine_.Reset();
    ResetContextAndUI(try_host_cleanup, mode);
}

void QiQiTextService::ResetContextAndUI(bool try_host_cleanup, CompositionCleanupMode mode) {
    if (emoji_session_) {
        emoji_session_.reset();
        candidate_ui_->SetEmojiSearch(false);
        if (status_bar_) status_bar_->SetEmojiActive(false);
    }
    initial_layout_key_release_key_ = 0;
    DisconnectActiveContextAccessSinks();
    context_access_.Reset();
    ResetCompositionContextAndUI(
        composition_lifecycle_, try_host_cleanup, has_valid_caret_pos_, text_layout_sink_,
        service_log_id_, current_lifecycle_activity_,
        [this, mode] { ScheduleCompositionCleanup(mode); },
        [this] { EndCandidateUI(); });
}

bool QiQiTextService::IsEditSessionCurrent(EditSessionTicket ticket) const noexcept {
    return CheckCompositionEditSessionCurrent(composition_lifecycle_, ticket, service_log_id_, current_lifecycle_activity_);
}

bool QiQiTextService::PrepareInputContext(ITfContext* context) {
    const bool was_same = (context && composition_lifecycle_.Context().Get() == context);
    if (!PrepareCompositionInputTarget(
            context, composition_lifecycle_, preparing_input_context_, text_layout_sink_,
            gsl::not_null<ITfTextLayoutSink*>(this), service_log_id_, current_lifecycle_activity_,
            [this] { ResetCompositionAndUI(true, UnfinishedInputCleanupMode()); },
            [this](EditSessionTicket ticket) noexcept { return IsEditSessionCurrent(ticket); })) {
        return false;
    }
    if (!was_same && composition_lifecycle_.Context().Get() == context) {
        ConnectActiveContextAccessSinks(context);
        const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context};
        if (!IsEditSessionCurrent(ticket)) {
            return false;
        }
    }
    return true;
}

bool QiQiTextService::IsCompositionEditCurrent(
    EditSessionTicket ticket, const ITfComposition* composition) const noexcept {
    return CheckCompositionEditCurrent(
        composition_lifecycle_, ticket, composition, service_log_id_, current_lifecycle_activity_);
}

void QiQiTextService::ApplyEngineResult(ITfContext* context, const KeyProcessResult& result) {
    EnterCompositionEditRequest(
        context, composition_lifecycle_, preparing_input_context_.Get(), service_log_id_, current_lifecycle_activity_,
        [this, context, &result](const ComPtr<ITfContext>& ctx_holder, EditSessionTicket ticket) {
            ComPtr<QiQiTextService> self_holder(this);
            const GUID edit_act_id = log::CreateActivityId();
            metrics::AsyncOperation
                edit_operation(
                    metrics::Metric::
                        EditSession,
                    service_log_id_,
                    (activate_flags_ &
                         TF_TMAE_UIELEMENTENABLEDONLY) !=
                            0
                        ? metrics::Mode::
                              Uiless
                        : metrics::Mode::
                              Popup,
                    metrics::Source::
                        HostEditSession,
                    result
                        .metric_parent_operation_id,
                    edit_act_id);
            const CompositionEditTask task(
                ctx_holder,
                result,
                ticket,
                edit_act_id,
                std::move(
                    edit_operation));
            const ComPtr<LambdaEditSession> session = MakeComObject<LambdaEditSession>(
                [self_holder, task](TfEditCookie ec) -> HRESULT {
                    return self_holder->ApplyCompositionEditInSession(ec, task);
            });

            const HRESULT request_result =
                RequestCompositionEditSession(
                gsl::not_null<ITfContext*>(context), gsl::not_null<ITfEditSession*>(session.Get()),
                client_id_, composition_lifecycle_.Cleanups(), current_lifecycle_activity_, edit_act_id);
            if (request_result != S_OK) {
                task.MetricOperation().End(
                    metrics::Outcome::Failure,
                    metrics::ErrorDomain::HResult,
                    gsl::narrow_cast<uint32_t>(
                        request_result),
                    {
                        .work_items = 1,
                        .candidate_count =
                            result
                                .all_candidates
                                .size(),
                    });
            }
        });
}

// qiqi-reentrancy: context
HRESULT QiQiTextService::ApplyCompositionEditInSession(TfEditCookie ec, const CompositionEditTask& task) {
    const bool current =
        IsEditSessionCurrent(
            task.Ticket());
    const bool requeued =
        current &&
        composition_lifecycle_
            .Cleanups()
            .HasPending(
                task.Context().Get(),
                task.Activity());
    if (!current || requeued) {
        task.MetricOperation().End(
            current
                ? metrics::Outcome::
                      Incomplete
                : metrics::Outcome::
                      Stale,
            metrics::ErrorDomain::
                None,
            0,
            {
                .work_items = 1,
                .candidate_count =
                    task.Snapshot()
                        .all_candidates
                        .size(),
            });
    }
    metrics::Outcome metric_outcome =
        metrics::Outcome::Incomplete;
    const HRESULT edit_result =
        ExecuteCompositionEditInSession(
        ec, task, current_lifecycle_activity_, composition_lifecycle_.Cleanups(), service_log_id_,
        [this](EditSessionTicket expected) noexcept { return IsEditSessionCurrent(expected); },
        [this](ITfContext* context, const KeyProcessResult& result) { ApplyEngineResult(context, result); },
        [this, &metric_outcome](TfEditCookie cookie, gsl::not_null<ITfContext*> context,
               const KeyProcessResult& result, EditSessionTicket ticket) {
            return ApplyAdmittedCompositionEditInSession(
                cookie,
                context,
                result,
                ticket,
                metric_outcome);
        });
    if (current && !requeued) {
        task.MetricOperation().End(
            metric_outcome,
            edit_result != S_OK
                ? metrics::ErrorDomain::
                      HResult
                : metrics::ErrorDomain::
                      None,
            edit_result != S_OK
                ? gsl::narrow_cast<uint32_t>(
                      edit_result)
                : 0,
            {
                .work_items = 1,
                .candidate_count =
                    task.Snapshot()
                        .all_candidates
                        .size(),
            });
    }
    return edit_result;
}

// qiqi-reentrancy: context
HRESULT QiQiTextService::ApplyAdmittedCompositionEditInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context,
    const KeyProcessResult& result, EditSessionTicket ticket,
    metrics::Outcome& metric_outcome) {
    const ContextEditGuard guard(composition_lifecycle_, ticket, service_log_id_, current_lifecycle_activity_);
    const AccessPolicy policy = EvaluateContextAccessInSession(ec, context, ticket, true);
    if (!policy.can_input || !guard.Current()) {
        metric_outcome =
            policy.can_input
                ? metrics::Outcome::Stale
                : metrics::Outcome::Rejected;
        return S_OK;
    }
    if (result.direct_insert_only) {
        const auto idle = [this, &guard]() noexcept {
            return guard.CurrentComposition(nullptr) && !engine_.IsComposing();
        };
        const HRESULT inserted = idle() ?
            InsertCommittedTextInSession(ec, context, result.committed_text, idle) : E_ABORT;
        metric_outcome = inserted == S_OK ? metrics::Outcome::Success : metrics::Outcome::Failure;
        std::ignore = log::CheckHResult(inserted, "Emoji::DirectInsert", log::Level::debug);
        return inserted;
    }
    const HRESULT result_hr =
        ApplyCompositionEditActionInSession(
        ec, context, result,
        [&guard]() noexcept { return guard.CurrentComposition(nullptr); },
        [this](TfEditCookie cancel_cookie, gsl::not_null<ITfContext*> target) {
            CancelCompositionInSession(cancel_cookie, target);
        },
        [this, &result](TfEditCookie commit_cookie, gsl::not_null<ITfContext*> target,
               const std::wstring& text) -> HRESULT {
            return CommitAndEndCompositionInSession(
                commit_cookie,
                target,
                text,
                result
                    .metric_parent_operation_id,
                result
                    .metric_activity_id);
        },
        [this, &result, can_learn = policy.can_learn] {
            engine_.ApplyDeferredPhrasePromotion(
                result,
                can_learn);
        },
        [this](TfEditCookie sync_cookie, gsl::not_null<ITfContext*> target, const KeyProcessResult& snapshot) {
            return SyncCompositionUIInSession(sync_cookie, target, snapshot);
        },
        [this] { EndCandidateUI(); });
    if (result_hr == S_OK) {
        metric_outcome =
            metrics::Outcome::Success;
    } else {
        metric_outcome =
            metrics::Outcome::Failure;
    }
    return result_hr;
}

// qiqi-reentrancy: composition
HRESULT QiQiTextService::SyncCompositionUIInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, const KeyProcessResult& snapshot) {
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    const ContextEditGuard guard(composition_lifecycle_, ticket, service_log_id_, current_lifecycle_activity_);
    const bool first_update = !composition_lifecycle_.Composition();
    return SyncCompositionPresentationInSession(
        ec, context, snapshot,
        [this, &guard, first_update](
            TfEditCookie cookie, gsl::not_null<ITfContext*> target, const std::wstring& text) {
            if (first_update && !TraceCandidateInputGeometryInSession(cookie, target, "before-first-edit")) {
                return CompositionUpdateResult{};
            }
            auto update = StartOrUpdateCompositionInSession(cookie, target, text);
            if (first_update && SUCCEEDED(update.result) && update.composition &&
                guard.CurrentComposition(update.composition.Get())) {
                std::ignore = TraceCandidateInputGeometryInSession(cookie, target, "after-first-edit");
            }
            return update;
        },
        [&guard](const ITfComposition* composition) noexcept {
            return guard.CurrentComposition(composition);
        },
        [this, first_update](TfEditCookie cookie, gsl::not_null<ITfContext*> target) {
            if (!first_update && !TraceCandidateInputGeometryInSession(cookie, target, "composition-update-read")) return;
            UpdateCandidateWindowPositionInSession(cookie, target);
        },
        [this, &guard, context, first_update](const KeyProcessResult& result) {
            const auto composition = composition_lifecycle_.Composition();
            BeginOrUpdateCandidateUI(result);
            if (!first_update || !composition || !guard.CurrentComposition(composition.Get()) ||
                !has_valid_caret_pos_ || !candidate_ui_ || !NeedsPostEditLayoutRefresh(*candidate_ui_.Get())) return;
            const wchar_t first_key = result.composition_text.empty() ? L'\0' : result.composition_text.front();
            initial_layout_key_release_key_ = first_key >= L'a' && first_key <= L'z'
                ? gsl::narrow_cast<uint32_t>(first_key - L'a' + L'A') : 0;
            // Some windowless text stores report the previous layout until this write session ends.
            const GUID activity = log::CreateActivityId();
            QIQI_LOG_ACT_START(log::Level::debug, log::Keyword::UI, &activity, &current_lifecycle_activity_,
                "CandidatePosition(service={}, stage=initial-layout-recheck, activation={}, context={})",
                service_log_id_, composition_lifecycle_.Epoch().activation, composition_lifecycle_.Epoch().context);
            RequestCandidateWindowLayout(context, {}, activity, composition);
        },
        [this] { EndCandidateUI(); });
}

CompositionUpdateResult QiQiTextService::StartOrUpdateCompositionInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, const std::wstring& text) {
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    const ContextEditGuard guard(composition_lifecycle_, ticket, service_log_id_, current_lifecycle_activity_);
    const TfClientId client_id = client_id_;
    return EnsureAndUpdateCompositionInSession(
        ec, context, this, composition_lifecycle_, client_id, ticket.epoch, current_lifecycle_activity_,
        text, display_attribute_atom_,
        [&guard](const ITfComposition* composition) noexcept {
            return guard.CurrentComposition(composition);
        },
        [this] { ResetCompositionAndUI(); });
}

HRESULT QiQiTextService::CommitAndEndCompositionInSession(
    TfEditCookie ec,
    gsl::not_null<ITfContext*> context,
    const std::wstring& committed_text,
    uint64_t metric_parent_operation_id,
    GUID metric_activity_id) {
    metrics::Scope commit_metric(
        metrics::Metric::Commit,
        service_log_id_,
        (activate_flags_ &
             TF_TMAE_UIELEMENTENABLEDONLY) != 0
            ? metrics::Mode::Uiless
            : metrics::Mode::Popup,
        metrics::Source::HostEditSession,
        metric_parent_operation_id);
    commit_metric.SetActivity(
        metric_activity_id != GUID_NULL
            ? metric_activity_id
            : current_lifecycle_activity_);
    commit_metric.SetWork({
        .work_items = 1,
    });
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    const ContextEditGuard guard(composition_lifecycle_, ticket, service_log_id_, current_lifecycle_activity_);
    const HRESULT result =
        FinishOrInsertCompositionInSession(
        ec, context, composition_lifecycle_, has_valid_caret_pos_, CompositionFinishKind::Commit, committed_text,
        [&guard](const ITfComposition* composition) noexcept {
            return guard.CurrentComposition(composition);
        });
    if (result == S_OK) {
        commit_metric.SetOutcome(
            metrics::Outcome::Success);
    } else {
        commit_metric.SetOutcome(
            metrics::Outcome::Failure,
            metrics::ErrorDomain::HResult,
            gsl::narrow_cast<uint32_t>(
                result));
    }
    return result;
}

void QiQiTextService::CancelCompositionInSession(TfEditCookie ec, gsl::not_null<ITfContext*> context) {
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    const ContextEditGuard guard(composition_lifecycle_, ticket, service_log_id_, current_lifecycle_activity_);
    FinishOrInsertCompositionInSession(
        ec, context, composition_lifecycle_, has_valid_caret_pos_, CompositionFinishKind::Cancel, {},
        [&guard](const ITfComposition* composition) noexcept {
            return guard.CurrentComposition(composition);
        });
}

// qiqi-reentrancy: composition
void QiQiTextService::UpdateCandidateWindowPositionInSession(
    TfEditCookie ec, gsl::not_null<ITfContext*> context, ComPtr<ITfContextView> view) {
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    const ContextEditGuard context_guard(composition_lifecycle_, ticket, service_log_id_, current_lifecycle_activity_);
    const CompositionEditGuard guard(
        composition_lifecycle_.Composition(),
        [&context_guard](const ITfComposition* composition) noexcept {
            return context_guard.CurrentComposition(composition);
        });
    const auto ui = candidate_ui_;
    UpdateCompositionLayoutPositionInSession(
        ec, context, composition_lifecycle_, ui.Get(), view, has_valid_caret_pos_,
        service_log_id_, current_lifecycle_activity_,
        [&context_guard](EditSessionTicket, const ITfComposition* composition) noexcept {
            return context_guard.CurrentComposition(composition);
        },
        [](RECT& rect) noexcept { return QueryGuiThreadOrCursorFallbackRect(rect); },
        [&view, &guard, ui](const RECT& rect) {
            HWND host_window = nullptr;
            if (view) {
                const HRESULT window_hr = view->GetWnd(&host_window);
                if (!guard.Current()) return;
                if (!log::CheckHResult(window_hr, "CandidatePosition::GetWnd", log::Level::debug)) {
                    host_window = nullptr;
                }
            }
            if (!host_window) host_window = ::GetFocus();
            if (!guard.Current()) return;
            ui->MoveWindowTo(rect, host_window, true);
        });
}

// qiqi-reentrancy: context
void QiQiTextService::PositionEmojiSession(ITfContext* context, std::optional<RECT> button_anchor) {
    const auto ui = candidate_ui_;
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context};
    const uint64_t session_id = emoji_session_id_;
    const auto current = [this, ticket, session_id]() noexcept {
        return emoji_session_id_ == session_id && IsEmojiSessionCurrent(ticket.target) &&
            IsEditSessionCurrent(ticket);
    };
    HWND host = ::GetFocus();
    RECT fallback{};
    if (button_anchor || QueryGuiThreadOrCursorFallbackRect(fallback)) {
        ui->MoveWindowTo(button_anchor.value_or(fallback), host, true);
    }
    if (button_anchor || !current()) return;

    const ComPtr<ITfContext> target(context);
    const ComPtr<QiQiTextService> self(this);
    const auto edit = MakeComObject<LambdaEditSession>(
        [self, target, ui, current](TfEditCookie ec) -> HRESULT {
            if (!current()) return E_ABORT;
            TF_SELECTION selection{};
            ULONG fetched = 0;
            const HRESULT read = target->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
            ComPtr<ITfRange> range;
            range.Attach(selection.range);
            if (read != S_OK) return read;
            if (fetched != 1 || !range) return E_UNEXPECTED;
            if (!current()) return E_ABORT;
            ComPtr<ITfRange> caret;
            HRESULT result = range->Clone(&caret);
            if (result != S_OK) return result;
            if (!caret || !current()) return caret ? E_ABORT : E_UNEXPECTED;
            result = caret->Collapse(ec, TF_ANCHOR_START);
            if (result != S_OK || !current()) return result != S_OK ? result : E_ABORT;
            ComPtr<ITfContextView> view;
            result = target->GetActiveView(&view);
            if (result != S_OK) return result;
            if (!view || !current()) return view ? E_ABORT : E_UNEXPECTED;
            RECT bounds{};
            BOOL clipped = FALSE;
            result = view->GetTextExt(ec, caret.Get(), &bounds, &clipped);
            if (result != S_OK || !current()) return result != S_OK ? result : E_ABORT;
            HWND host_window = nullptr;
            result = view->GetWnd(&host_window);
            if (!log::CheckHResult(result, "Emoji::GetWnd", log::Level::debug)) host_window = nullptr;
            if (!current()) return E_ABORT;
            ui->MoveWindowTo(bounds, host_window ? host_window : ::GetFocus(), true);
            return S_OK;
        });
    RequestCompositionLayoutSession(gsl::not_null<ITfContext*>(context),
        gsl::not_null<ITfEditSession*>(edit.Get()), client_id_, ticket, service_log_id_,
        current_lifecycle_activity_);
}

// qiqi-reentrancy: context
void QiQiTextService::BeginOrUpdateCandidateUI(const KeyProcessResult& snapshot) {
    if (candidate_ui_) {
        const auto& appearance =
            candidate_ui_->Appearance();
        QIQI_LOG_CAT_DEBUG(
            log::Keyword::UI,
            "CandidateSkin(service={}, "
            "selected={}, snapshot={}, "
            "high_contrast={}, dark={}, "
            "background=0x{:06X}, "
            "selection=0x{:06X})",
            service_log_id_,
            ImeSkinIdToString(
                config_.ime_skin_id),
            ime_skin_snapshot_.has_value(),
            appearance.high_contrast,
            appearance.palette.is_dark,
            ColorRefToRgb24(
                appearance
                    .palette
                    .window_bg),
            ColorRefToRgb24(
                appearance
                    .palette
                    .selection_bg));
    }
    EnterCompositionCandidatePresentation(
        candidate_ui_.Get(), thread_mgr_.Get(), composition_lifecycle_,
        [this, &snapshot](EditSessionTicket ticket) {
            ProcessCandidateUiRequest(CandidateUiRequest{
                .end = false,
                .snapshot = snapshot,
                .ticket = ticket,
            });
        });
}

void QiQiTextService::EndCandidateUI() {
    ProcessCandidateUiRequest(CandidateUiRequest{.end = true});
}

void QiQiTextService::ProcessCandidateUiRequest(CandidateUiRequest request) {
    if (candidate_ui_operation_in_progress_) {
        pending_candidate_ui_request_ = std::move(request);
        return;
    }
    for (;;) {
        {
            candidate_ui_operation_in_progress_ = true;
            const auto finish_operation = gsl::finally([this]() noexcept {
                candidate_ui_operation_in_progress_ = false;
            });
            if (request.end) {
                initial_layout_key_release_key_ = 0;
                if (candidate_ui_) {
                    const HRESULT end_hr = EndCompositionCandidatePresentation(
                        *candidate_ui_.Get(), thread_mgr_, service_log_id_,
                        current_lifecycle_activity_);
                    std::ignore = log::CheckHResult(
                        end_hr, "QiQiTextService::EndCandidateUI");
                }
            } else if (candidate_ui_ && thread_mgr_ &&
                       IsEditSessionCurrent(request.ticket)) {
                PresentCompositionCandidates(
                    *candidate_ui_.Get(), activate_flags_, request.snapshot,
                    composition_lifecycle_.Document().Get(), request.ticket.epoch,
                    service_log_id_, current_lifecycle_activity_,
                    [this]() noexcept { return thread_mgr_.Get(); },
                    [this, ticket = request.ticket]() noexcept {
                        return IsEditSessionCurrent(ticket);
                    });
            }
        }
        if (!pending_candidate_ui_request_) return;
        request = std::move(*pending_candidate_ui_request_);
        pending_candidate_ui_request_.reset();
    }
}

} // namespace qiqi
