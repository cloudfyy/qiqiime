// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/service.h"
#include "common/log/logger.h"
#include "common/support/i18n.h"
#include "common/support/threadpool.h"
#include "common/ui/settings.h"

#include <algorithm>
#include <new>
#include <utility>

namespace qiqi {

bool QiQiTextService::IsEmojiSessionCurrent(const ITfContext* context) const noexcept {
    return emoji_session_.has_value() && context && !profile_deactivated_ &&
        !engine_.IsComposing() &&
        context == composition_lifecycle_.Context().Get() &&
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
    if (!config_.enable_emoji || !thread_mgr_ || profile_deactivated_ || engine_.IsComposing() ||
        GetInputBlockReason() != InputBlockReason::None || (activate_flags_ & TF_TMAE_UIELEMENTENABLEDONLY) != 0) {
        return false;
    }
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
    if (IsEmojiSessionCurrent(target.Get())) {
        CloseEmojiSession();
        return true;
    }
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
    emoji_session_.emplace(catalog);
    const auto session_id = ++emoji_session_id_;
    if (status_bar_) status_bar_->SetEmojiActive(true);
    PositionEmojiSession(context, button_anchor);
    if (emoji_session_id_ != session_id || !IsEmojiSessionCurrent(context)) return false;
    RefreshEmojiSession();
    if (emoji_session_id_ != session_id || !IsEmojiSessionCurrent(context)) return false;
    if (candidate_ui_->UiElementId() == TF_INVALID_UIELEMENTID || !candidate_ui_->OwnPopupRequested()) {
        CloseEmojiSession();
        return false;
    }
    return true;
}

void QiQiTextService::ResetEmojiSession() noexcept {
    if (!emoji_session_) return;
    emoji_session_.reset();
    if (status_bar_) status_bar_->SetEmojiActive(false);
    candidate_ui_->SetEmojiSearch(false);
}

void QiQiTextService::CloseEmojiSession() {
    if (!emoji_session_) return;
    ResetEmojiSession();
    EndCandidateUI();
}

void QiQiTextService::RefreshEmojiSession() {
    if (!emoji_session_) return;
    const auto& session = *emoji_session_;
    candidate_ui_->SetEmojiSearch(true, session.Group());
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
    BeginOrUpdateCandidateUI(snapshot);
}

HRESULT QiQiTextService::CommitEmojiSelection(std::wstring_view sequence) {
    const auto target = composition_lifecycle_.Context();
    if (sequence.empty() || !IsEmojiSessionCurrent(target.Get())) return S_FALSE;
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), target.Get()};
    KeyProcessResult result;
    result.action = KeyActionType::Commit;
    result.committed_text = sequence;
    result.direct_insert_only = true;
    CloseEmojiSession();
    if (!IsEditSessionCurrent(ticket)) return E_ABORT;
    ApplyEngineResult(target.Get(), result);
    return S_OK;
}

void QiQiTextService::ProcessEmojiKey(const KeyEvent& key) {
    try {
        const auto result = emoji_session_->ProcessKey(key.vk, key.shift);
        switch (result.effect) {
        case EmojiKeyEffect::Update:
            RefreshEmojiSession();
            break;
        case EmojiKeyEffect::Dismiss:
            CloseEmojiSession();
            break;
        case EmojiKeyEffect::Commit:
            std::ignore = log::CheckHResult(CommitEmojiSelection(result.sequence), "Emoji::CommitSelection");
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
