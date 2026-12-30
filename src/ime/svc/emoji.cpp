// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/service.h"
#include "common/log/logger.h"
#include "common/support/i18n.h"
#include "common/support/threadpool.h"
#include "common/ui/settings.h"
#include "ime/comp/presentation.h"

#include <algorithm>
#include <new>
#include <utility>

namespace qiqi {

bool QiQiTextService::RoutesEmojiInput(const ITfContext* context) const noexcept {
    return emoji_session_.has_value() && context && !profile_deactivated_ &&
        !engine_.IsComposing() && !composition_lifecycle_.Composition() &&
        GetInputBlockReason() == InputBlockReason::None;
}

void QiQiTextService::SyncEmojiSettings() {
    if (!config_.enable_emoji) {
        CloseEmojiSession();
        emoji_catalog_load_.reset();
    } else if (!emoji_catalog_load_ && composition_lifecycle_.IsActive() &&
        (activate_flags_ & TF_TMAE_UIELEMENTENABLEDONLY) == 0) {
        static SRWLOCK cache_lock{};
        static std::weak_ptr<EmojiCatalogLoad> cache;
        try {
            const ScopedSrwExclusiveLock lock(cache_lock);
            emoji_catalog_load_ = cache.lock();
            if (!emoji_catalog_load_) {
                auto load = std::make_shared<EmojiCatalogLoad>();
                const HRESULT submitted = SubmitModuleCallback([load]() noexcept {
                    const HRESULT result = load->catalog.OpenBundled();
                    std::ignore = log::CheckHResult(result, "Emoji::LoadCatalog");
                    load->result.store(result, std::memory_order_release);
                });
                if (!log::CheckHResult(submitted, "Emoji::QueueCatalogLoad")) {
                    load->result.store(submitted, std::memory_order_release);
                }
                cache = load;
                emoji_catalog_load_ = std::move(load);
            }
        } catch (const std::bad_alloc&) {
            QIQI_LOG_ERROR("Emoji catalog allocation failed (hr=0x{:08x})", gsl::narrow_cast<unsigned int>(E_OUTOFMEMORY));
        }
    }
    SyncEmojiHotkey();
}

bool QiQiTextService::OpenEmojiPicker(ITfContext* context, std::optional<RECT> button_anchor) {
    if (!config_.enable_emoji || !thread_mgr_ || profile_deactivated_ || closing_emoji_session_ || engine_.IsComposing() ||
        GetInputBlockReason() != InputBlockReason::None || (activate_flags_ & TF_TMAE_UIELEMENTENABLEDONLY) != 0) {
        return false;
    }
    if (emoji_session_) return true;
    const ComPtr<QiQiTextService> keep_alive(this);
    const auto revision = focus_revision_;
    ComPtr<ITfContext> target(context);
    if (!target) {
        const auto manager = thread_mgr_;
        ComPtr<ITfDocumentMgr> document;
        const HRESULT focus_result = manager->GetFocus(&document);
        std::ignore = log::CheckHResult(focus_result, "Emoji::GetFocus");
        if (document) {
            const HRESULT top_result = document->GetTop(&target);
            std::ignore = log::CheckHResult(top_result, "Emoji::GetTop");
        }
        if (!target) {
            target = composition_lifecycle_.Context();
        }
        if (!target || focus_revision_ != revision) return false;
    }
    if (!EvaluateContextAccess(target.Get(), true).can_input || focus_revision_ != revision) return false;
    SyncEmojiSettings();
    if (focus_revision_ != revision) return false;
    const auto load = emoji_catalog_load_;
    const HRESULT result = load ? load->result.load(std::memory_order_acquire) : E_OUTOFMEMORY;
    if (result != S_OK) {
        ShowSettingsToast(config_.ui_language, result == E_PENDING ?
            SettingsToastKind::EmojiLoading : SettingsToastKind::EmojiUnavailable);
        return false;
    }
    try {
        return BeginEmojiSession(target.Get(), load->catalog, button_anchor);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR("Emoji presentation allocation failed (hr=0x{:08x})", gsl::narrow_cast<unsigned int>(E_OUTOFMEMORY));
        CloseEmojiSession();
        ShowSettingsToast(config_.ui_language, SettingsToastKind::EmojiUnavailable);
        return false;
    }
}

bool QiQiTextService::BeginEmojiSession(
    ITfContext* context, const EmojiCatalog& catalog, std::optional<RECT> button_anchor) {
    if (!context || profile_deactivated_ || (activate_flags_ & TF_TMAE_UIELEMENTENABLEDONLY) != 0 ||
        engine_.IsComposing() ||
        composition_lifecycle_.Composition() || !EvaluateContextAccess(context, true).can_input ||
        !PrepareInputContext(context)) return false;
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context};
    if (!EvaluateContextAccess(context, true).can_input || !IsEditSessionCurrent(ticket) ||
        engine_.IsComposing() || composition_lifecycle_.Composition()) return false;
    if (!emoji_ui_) {
        auto ui = MakeComObject<CandidateUI>(g_dll_instance);
        ui->SetSelectCallback([this](size_t index) {
            const ComPtr<QiQiTextService> keep_alive(this);
            if (emoji_session_ && index < emoji_session_->Results().size()) {
                const auto sequence = std::wstring_view(emoji_session_->AtResult(index).sequence);
                std::ignore = CommitEmojiSelection(sequence);
            }
        });
        ui->SetEmojiGroupCallback([this](std::optional<EmojiGroup> group) {
            const ComPtr<QiQiTextService> keep_alive(this);
            if (!emoji_session_) return;
            try {
                emoji_session_->SetGroup(group);
                RefreshEmojiSession();
            } catch (const std::bad_alloc&) {
                QIQI_LOG_ERROR("Emoji category refresh failed (hr=0x{:08x})", gsl::narrow_cast<unsigned int>(E_OUTOFMEMORY));
                CloseEmojiSession();
            }
        });
        ui->SetActionCallback([this](CandidateUiAction action, size_t index) {
            const ComPtr<QiQiTextService> keep_alive(this);
            return HandleEmojiUiAction(action, index);
        });
        emoji_ui_ = std::move(ui);
    }
    const auto ui = emoji_ui_;
    ApplyEmojiAppearance(*ui.Get());
    if (!IsEditSessionCurrent(ticket)) return false;

    emoji_session_.emplace(catalog);
    const auto session_id = ++emoji_session_id_;
    ui->SetEmojiSearch(true);
    ui->SetPresentationEnabled(true);
    if (status_bar_) status_bar_->SetEmojiActive(true);
    PositionEmojiSession(context, button_anchor);
    if (!emoji_session_ || emoji_session_id_ != session_id) return false;
    RefreshEmojiSession();
    if (!emoji_session_ || emoji_session_id_ != session_id) return false;
    if (ui->UiElementId() == TF_INVALID_UIELEMENTID || !ui->OwnPopupRequested()) {
        CloseEmojiSession();
        return false;
    }
    return true;
}

void QiQiTextService::ApplyEmojiAppearance(CandidateUI& ui) {
    ui.SetUiLanguage(config_.ui_language);
    ui.SetSkinSnapshot(ime_skin_snapshot_);
    ui.SetDisplayPreferences(GetDisplayPreferences(config_));
    ui.SetFontPreferences(GetCandidateFontPreferences(config_));
    ui.SetLayout(config_.candidate_layout);
}

void QiQiTextService::CloseEmojiSession() {
    if (!emoji_session_) return;
    const auto ui = emoji_ui_;
    closing_emoji_session_ = true;
    const auto finish = gsl::finally([this]() noexcept { closing_emoji_session_ = false; });
    emoji_session_.reset();
    if (status_bar_) status_bar_->SetEmojiActive(false);
    ui->SetPresentationEnabled(false);
    ui->SetEmojiSearch(false);
    const HRESULT hr = EndCompositionCandidatePresentation(
        *ui.Get(), thread_mgr_, service_log_id_, current_lifecycle_activity_);
    std::ignore = log::CheckHResult(hr, "Emoji::EndUIElement");
}

void QiQiTextService::RefreshEmojiSession() {
    if (!emoji_session_ || !thread_mgr_) return;
    const auto ui = emoji_ui_;
    const auto document = composition_lifecycle_.Document();
    const auto session_id = emoji_session_id_;
    const auto& session = *emoji_session_;
    ui->SetEmojiSearch(true, session.Group());
    KeyProcessResult snapshot;
    snapshot.composition_text = session.Query();
    snapshot.page_size = std::max<size_t>(session.Results().size(), 1);
    snapshot.current_page = 0;
    snapshot.selected_index =
        session.CurrentPage() * EmojiSession::kPageSize +
        session.SelectedInPage();
    const bool chinese = ResolveUiLanguage(config_.ui_language) == UiLanguage::ZhCn;
    const auto count = session.Results().size();
    snapshot.all_candidates.reserve(count);
    snapshot.all_display_candidates.reserve(count);
    for (size_t index = 0; index < count; ++index) {
        const auto& entry = session.AtResult(index);
        snapshot.all_candidates.push_back(entry.sequence);
        snapshot.all_display_candidates.push_back(entry.sequence + L" " +
            (chinese ? entry.chinese_name : entry.english_name));
    }
    PresentCompositionCandidates(*ui.Get(), activate_flags_, snapshot, document.Get(),
        composition_lifecycle_.Epoch(), service_log_id_, current_lifecycle_activity_,
        [this]() noexcept { return thread_mgr_.Get(); },
        [this, session_id]() noexcept {
            return emoji_session_ && emoji_session_id_ == session_id && thread_mgr_ &&
                composition_lifecycle_.IsActive() && !profile_deactivated_;
        });
}

HRESULT QiQiTextService::HandleEmojiUiAction(CandidateUiAction action, size_t index) {
    if (!emoji_session_) return S_FALSE;
    switch (action) {
    case CandidateUiAction::SetSelection:
        if (!emoji_session_->Select(index)) return S_FALSE;
        RefreshEmojiSession();
        return S_OK;
    case CandidateUiAction::Finalize:
        if (const auto* entry = emoji_session_->Selected()) return CommitEmojiSelection(entry->sequence);
        return S_FALSE;
    case CandidateUiAction::Abort:
        CloseEmojiSession();
        return S_OK;
    case CandidateUiAction::FinalizeExact:
        return S_FALSE;
    }
    return E_INVALIDARG;
}

HRESULT QiQiTextService::CommitEmojiSelection(std::wstring_view sequence, ITfContext* key_context) {
    const auto skip = [](std::string_view reason, HRESULT result = S_FALSE) noexcept {
        QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "Emoji insertion skipped (reason={}, hr=0x{:08x})",
            reason, gsl::narrow_cast<unsigned int>(result));
        return result;
    };
    const auto manager = thread_mgr_;
    if (sequence.empty()) return skip("no-selection");
    if (!emoji_session_ || !manager) return skip("inactive");
    const auto session_id = emoji_session_id_;
    const auto revision = focus_revision_;
    const auto current = [this, session_id, revision]() noexcept {
        return emoji_session_ && emoji_session_id_ == session_id && focus_revision_ == revision;
    };
    KeyProcessResult result;
    result.action = KeyActionType::Commit;
    result.committed_text = sequence;
    result.direct_insert_only = true;

    BOOL focused = FALSE;
    HRESULT hr = manager->IsThreadFocus(&focused);
    if (!log::CheckHResult(hr, "Emoji insertion: IsThreadFocus")) return hr;
    if (!current()) return skip("focus-or-session-changed", E_ABORT);
    if (!focused) return skip("thread-not-focused");
    ComPtr<ITfContext> target(key_context);
    if (!target) {
        ComPtr<ITfDocumentMgr> document;
        hr = manager->GetFocus(&document);
        if (!log::CheckHResult(hr, "Emoji insertion: GetFocus")) return hr;
        if (!current()) return skip("focus-or-session-changed", E_ABORT);
        if (!document) return skip("no-focused-document");
        hr = document->GetTop(&target);
        if (!log::CheckHResult(hr, "Emoji insertion: GetTop")) return hr;
        if (!current()) return skip("focus-or-session-changed", E_ABORT);
    }
    if (!RoutesEmojiInput(target.Get())) return skip("no-routable-context");
    if (!EvaluateContextAccess(target.Get(), true).can_input) return skip("context-access-denied", E_ACCESSDENIED);
    if (!current()) return skip("focus-or-session-changed", E_ABORT);
    if (!PrepareInputContext(target.Get())) return skip("context-preparation-failed", E_ABORT);
    if (!current()) return skip("focus-or-session-changed", E_ABORT);
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), target.Get()};
    if (!EvaluateContextAccess(target.Get(), true).can_input) return skip("context-access-denied", E_ACCESSDENIED);
    if (!current() || !IsEditSessionCurrent(ticket) || !RoutesEmojiInput(target.Get())) {
        return skip("context-no-longer-current", E_ABORT);
    }

    ApplyEngineResult(target.Get(), result);
    return S_OK;
}

void QiQiTextService::ProcessEmojiKey(ITfContext* context, const KeyEvent& key) {
    try {
        const auto result = emoji_session_->ProcessKey(
            key.vk, key.shift, config_.candidate_layout == CandidateLayout::Vertical);
        switch (result.effect) {
        case EmojiKeyEffect::Update:
            RefreshEmojiSession();
            break;
        case EmojiKeyEffect::Dismiss:
            CloseEmojiSession();
            break;
        case EmojiKeyEffect::Commit:
            std::ignore = CommitEmojiSelection(result.sequence, context);
            break;
        case EmojiKeyEffect::PassThrough:
        case EmojiKeyEffect::Unchanged:
            break;
        }
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR("Emoji key processing failed (hr=0x{:08x})", gsl::narrow_cast<unsigned int>(E_OUTOFMEMORY));
        CloseEmojiSession();
    }
}

} // namespace qiqi
