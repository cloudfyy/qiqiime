// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/engine.h"
#include "ime/engine/candidatequery.h"
#include "ime/engine/charset.h"
#include "ime/engine/conversion.h"
#include "ime/engine/fullcode.h"
#include "common/log/metric.h"
#include "common/log/logger.h"

#include <windows.h>
#include <array>
#include <span>
#include <utility>

namespace qiqi {

namespace {

constexpr EngineState WubiStateForCodeLength(size_t length) noexcept {
    constexpr std::array states = {
        EngineState::Idle,
        EngineState::Composing1,
        EngineState::Composing2,
        EngineState::Composing3,
        EngineState::Composing4
    };
    return gsl::at(states, length);
}

} // namespace

metrics::Work
WubiEngine::CandidateMetricWork(
    const CandidateQueryStats& stats) noexcept {
    metrics::TruncationReason truncation =
        metrics::TruncationReason::None;
    switch (stats.truncation) {
    case CandidateTruncationReason::CandidateLimit:
        truncation =
            metrics::TruncationReason::CandidateLimit;
        break;
    case CandidateTruncationReason::ScanBudget:
        truncation =
            metrics::TruncationReason::ScanBudget;
        break;
    case CandidateTruncationReason::TimeBudget:
        truncation =
            metrics::TruncationReason::TimeBudget;
        break;
    case CandidateTruncationReason::None:
        break;
    }
    return {
        .work_items =
            stats.scanned_entries,
        .candidate_count =
            stats.candidate_count,
        .cache_hits =
            stats.mapped_dictionary_hits,
        .cache_misses = 0,
        .truncation = truncation,
    };
}

void WubiEngine::RecordCandidateQueryMetrics(
    metrics::Scope& metric,
    const CandidateQueryStats& stats) const noexcept {
    last_query_stats_ = stats;
    metric.SetWork(
        CandidateMetricWork(stats));
    metric.SetOutcome(
        stats.Complete()
            ? metrics::Outcome::Success
            : metrics::Outcome::Incomplete);
}

HRESULT WubiEngine::ApplyConfig(const QiQiConfig& cfg) {
    SetPageSize(cfg.page_size);
    auto_commit_4code_ = cfg.auto_commit_4code;
    push_commit_5th_ = cfg.push_commit_5th;
    semicolon_quote_quick_select_ = cfg.semicolon_quote_quick_select;
    SetPhraseCharSelection(cfg.phrase_char_selection);
    show_code_hint_ = cfg.show_code_hint;
    enable_code_completion_ = cfg.enable_code_completion;
    enable_z_temp_english_ = cfg.enable_z_temp_english;
    dictionary_.SetDynamicPhraseFreq(cfg.dynamic_phrase_freq);
    beep_on_empty_4code_ = cfg.beep_on_empty_4code;
    beep_on_dup_4code_ = cfg.beep_on_dup_4code;
    clear_on_empty_4code_ = cfg.clear_on_empty_4code;
    enable_key_sound_ = cfg.enable_key_sound;
    up_down_page_turn_ = cfg.up_down_page_turn;
    SetSpaceEnterMode(cfg.space_enter_mode);
    session_.SetFullWidthMode(cfg.default_full_width);
    session_.SetChinesePunctuation(cfg.default_chinese_punct);
    SetChineseMode(cfg.default_chinese_mode);
    QIQI_LOG_DEBUG(
        "WubiEngine::ApplyConfig: page_size={}, auto4={}, push5={}, beep_empty4={}, "
        "clear_empty4={}, key_sound={}, full_width={}, cn_punct={}, cn_mode={}",
        session_.PageSize(),
        auto_commit_4code_,
        push_commit_5th_,
        beep_on_empty_4code_,
        clear_on_empty_4code_,
        enable_key_sound_,
        session_.IsFullWidthMode(),
        session_.IsChinesePunctuation(),
        IsChineseMode());
    KeyProcessResult update;
    const HRESULT filters =
        SetCandidateFilters(
            cfg.single_character_mode,
            cfg.full_code_practice,
            update);
    if (FAILED(filters)) {
        return filters;
    }
    return SetCharacterSetFilter(
        cfg.character_set_filter,
        update);
}

void WubiEngine::SetPageSize(size_t page_size) noexcept {
    session_.SetPageSize(page_size);
}

void WubiEngine::SetChineseMode(bool enabled) noexcept {
    session_.SetChineseMode(enabled);
    QIQI_LOG_DEBUG("WubiEngine mode switched to {}", enabled ? "Chinese" : "English");
}

void WubiEngine::ToggleChineseMode() noexcept {
    SetChineseMode(!session_.IsChineseMode());
}

void WubiEngine::Reset() noexcept {
    session_.Reset();
}

void WubiEngine::ClearCompositionData() noexcept {
    session_.ClearComposition();
}

size_t WubiEngine::TotalPages() const noexcept {
    return session_.TotalPages();
}

std::vector<std::wstring> WubiEngine::CurrentPageCandidates() const {
    return session_.CurrentPageCandidates();
}

std::optional<size_t> WubiEngine::PageCandidateOffset(size_t index_in_page) const noexcept {
    return session_.PageCandidateOffset(index_in_page);
}

const std::wstring& WubiEngine::OriginalCandidateAt(size_t offset) const noexcept {
    return session_.OriginalCandidateAt(offset);
}

const CandidateIdentity& WubiEngine::CandidateIdentityAt(
    size_t offset) const noexcept {
    return session_.CandidateIdentityAt(offset);
}

std::wstring WubiEngine::OriginalCandidateCodeAt(
    size_t offset) const {
    const uint32_t packed_code =
        CandidateIdentityAt(offset).packed_code;
    return packed_code != 0
        ? UnpackWubiCode(packed_code)
        : session_.RawCode();
}

const std::wstring* WubiEngine::CurrentSelectedCandidate() const noexcept {
    return session_.CurrentSelectedCandidate();
}

std::wstring WubiEngine::CurrentSelectedCandidateOrRaw() const {
    return session_.CurrentSelectedCandidateOrRaw();
}

std::wstring_view WubiEngine::SelectedPhraseCharacter(bool last) const noexcept {
    return session_.SelectedPhraseCharacter(last);
}

std::wstring_view WubiEngine::ResolveChinesePunctuation(uint32_t vk, bool shift_down) noexcept {
    return session_.ResolveChinesePunctuation(vk, shift_down);
}

void WubiEngine::AppendCodeAndRefresh(uint32_t vk) {
    const wchar_t ch = gsl::narrow_cast<wchar_t>(vk - 'A' + L'a');
    session_.AppendRawCode(ch);
    RefreshCandidates();
}

WubiEngine::TransitionOutcome WubiEngine::CommitAndClear(
    std::wstring committed_text, std::wstring promoted_code, std::wstring promoted_word) {
    ClearCompositionData();
    KeyProcessResult res = MakeCurrentStateResult(KeyActionType::Commit, std::move(committed_text));
    res.promoted_code = std::move(promoted_code);
    res.promoted_word = std::move(promoted_word);
    return {StateAfterCompositionReset(session_.State()), std::move(res)};
}

void WubiEngine::ApplyDeferredPhrasePromotion(const KeyProcessResult& result, bool allow_learn) {
    if (!allow_learn || result.promoted_code.empty() || result.promoted_word.empty()) {
        return;
    }
    PromotePhraseForCode(result.promoted_code, result.promoted_word);
}

trace::Context
WubiEngine::DataPersistenceTrace()
    const noexcept {
    return trace::CreateContext(
        metric_activity_id_ !=
                GUID_NULL
            ? &metric_activity_id_
            : nullptr);
}

template <typename Operation>
KeyProcessResult WubiEngine::ExecuteTransition(Operation operation) {
    bool completed = false;
    const auto reset_on_failure = gsl::finally([this, &completed]() noexcept {
        if (!completed) {
            Reset();
            QIQI_LOG_ERROR("FSM transition failed before completion; composition reset");
        }
    });
    TransitionOutcome outcome = operation();
    session_.SetState(outcome.next_state);
    completed = true;
    return std::move(outcome.result);
}

void WubiEngine::RefreshCandidates() {
    const bool has_wildcard =
        (session_.RawCode().find(L'z') != std::wstring::npos) ||
        (session_.RawCode().find(L'Z') != std::wstring::npos);
    const bool want_display_hints =
        has_wildcard ||
        (show_code_hint_ && session_.RawCode().size() < kMaxCodeLength);
    const auto query =
        MakeCandidateQuery();
    CandidateQueryStats stats;
    metrics::Scope metric(
        metrics::Metric::CandidateQuery,
        metric_service_id_,
        CandidateMetricMode(
            query.Kind(
                session_.RawCode())),
        metric_parent_operation_id_ != 0
            ? metrics::Source::KeyEvent
            : metrics::Source::
                  Unspecified,
        metric_parent_operation_id_);
    metric.SetActivity(
        metric_activity_id_);
    auto snapshot =
        query.Query(
            session_.RawCode(),
            want_display_hints,
            &stats);
    RecordCandidateQueryMetrics(
        metric, stats);
    session_.SetCandidates(
        std::move(snapshot));
}

HRESULT WubiEngine::RefreshCandidateDisplay(
    KeyProcessResult& update) noexcept {
    update = {};
    if (!IsWubiComposingState(
            session_.State())) {
        return S_OK;
    }
    const size_t current_page =
        session_.CurrentPage();
    const size_t selected_in_page =
        session_.SelectedInPage();
    auto previous =
        session_.TakeCandidates();
    try {
        RefreshCandidates();
        auto refreshed =
            session_.TakeCandidates();
        size_t restored_page = 0;
        size_t restored_selection = 0;
        if (!refreshed
                 .submitted_candidates
                 .empty()) {
            const size_t page_count =
                ComputeTotalPages(
                    refreshed
                        .submitted_candidates
                        .size(),
                    session_.PageSize());
            restored_page =
                std::min(
                    current_page,
                    page_count - 1);
            const auto [start, end] =
                ComputePageRange(
                    refreshed
                        .submitted_candidates
                        .size(),
                    session_.PageSize(),
                    restored_page);
            restored_selection =
                std::min(
                    selected_in_page,
                    end - start - 1);
        }
        session_.RestoreCandidates(
            std::move(refreshed),
            restored_page,
            restored_selection);
        update = MakeCurrentStateResult(
            KeyActionType::UpdateState);
        return S_OK;
    } catch (const std::bad_alloc&) {
        update = {};
        std::ignore =
            session_.TakeCandidates();
        session_.RestoreCandidates(
            std::move(previous),
            current_page,
            selected_in_page);
        return E_OUTOFMEMORY;
    }
}

CandidateQuery WubiEngine::MakeCandidateQuery() const noexcept {
    return CandidateQuery(
        dictionary_,
        {
            .single_character_mode = session_.SingleCharacterMode(),
            .full_code_practice = session_.FullCodePractice(),
            .enable_code_completion = enable_code_completion_,
            .output_conversion = session_.OutputMode(),
            .character_set_filter =
                session_.CharacterSet(),
            .full_code_index = full_code_index_.get(),
            .conversion_index = conversion_index_.get(),
            .character_set_index =
                character_set_index_.get(),
            .pinyin_index = pinyin_index_.get(),
            .show_pinyin_hint = show_pinyin_hint_,
            .budget = candidate_query_budget_,
        });
}

std::wstring WubiEngine::ConvertOutput(std::wstring_view text) const {
    return MakeCandidateQuery().ConvertOutput(text);
}

metrics::Mode
WubiEngine::CandidateMetricMode(
    CandidateQueryKind kind) noexcept {
    switch (kind) {
    case CandidateQueryKind::Exact:
        return metrics::Mode::Exact;
    case CandidateQueryKind::Completion:
        return metrics::Mode::Completion;
    case CandidateQueryKind::Wildcard:
        return metrics::Mode::Wildcard;
    case CandidateQueryKind::ReverseLookup:
        return metrics::Mode::
            ReverseLookup;
    case CandidateQueryKind::MultiFilter:
        return metrics::Mode::
            MultiFilter;
    default:
        metrics::RecordFailure(
            metrics::FailureKind::
                Protocol,
            E_INVALIDARG);
        return metrics::Mode::
            Unspecified;
    }
}

std::vector<std::wstring> WubiEngine::LookupOutputCandidates(std::wstring_view code) const {
    const auto query =
        MakeCandidateQuery();
    CandidateQueryStats stats;
    metrics::Scope metric(
        metrics::Metric::CandidateQuery,
        metric_service_id_,
        CandidateMetricMode(
            query.Kind(code)),
        metric_parent_operation_id_ != 0
            ? metrics::Source::KeyEvent
            : metrics::Source::
                  Unspecified,
        metric_parent_operation_id_);
    metric.SetActivity(
        metric_activity_id_);
    auto snapshot =
        query.Query(
            code,
            false,
            &stats);
    RecordCandidateQueryMetrics(
        metric, stats);
    return std::move(
        snapshot
            .submitted_candidates);
}

HRESULT WubiEngine::SetCandidateFilters(bool single_character, bool full_code_practice,
                                       KeyProcessResult& update, const std::filesystem::path& index_path) {
    try {
        if (full_code_practice && !full_code_index_) {
            auto index = std::make_shared<FullCodeIndex>();
            const HRESULT opened = index_path.empty() ? index->OpenBundled() : index->Open(index_path);
            if (FAILED(opened)) return opened;
            full_code_index_ = std::move(index);
        }
        update = RefreshCandidateSettings(
            single_character,
            full_code_practice,
            session_.OutputMode(),
            session_.CharacterSet());
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT WubiEngine::SetCharacterSetFilter(
    CharacterSetFilter filter,
    KeyProcessResult& update,
    const std::filesystem::path& index_path) {
    if (filter >
        CharacterSetFilter::Gbk) {
        return E_INVALIDARG;
    }
    const auto previous_index =
        character_set_index_;
    try {
        if (filter !=
                CharacterSetFilter::
                    AllUnicode &&
            (!character_set_index_ ||
             !index_path.empty())) {
            auto index =
                std::make_shared<
                    CharacterSetIndex>();
            const HRESULT opened =
                index_path.empty()
                    ? index->OpenBundled()
                    : index->Open(index_path);
            if (FAILED(opened)) {
                return opened;
            }
            character_set_index_ =
                std::move(index);
        }
        update = RefreshCandidateSettings(
            session_.SingleCharacterMode(),
            session_.FullCodePractice(),
            session_.OutputMode(),
            filter);
        return S_OK;
    } catch (
        const std::bad_alloc&) {
        character_set_index_ =
            previous_index;
        update = {};
        return E_OUTOFMEMORY;
    }
}

HRESULT WubiEngine::SetOutputConversion(
    OutputConversion mode, KeyProcessResult& update, const std::filesystem::path& index_path) {
    if (mode > OutputConversion::TraditionalToSimplified) return E_INVALIDARG;
    try {
        if (mode != OutputConversion::Off && (!conversion_index_ || !index_path.empty())) {
            auto index = std::make_shared<ConversionIndex>();
            const HRESULT opened = index_path.empty() ? index->OpenBundled() : index->Open(index_path);
            if (FAILED(opened)) return opened;
            conversion_index_ = std::move(index);
        }
        update = RefreshCandidateSettings(
            session_.SingleCharacterMode(),
            session_.FullCodePractice(),
            mode,
            session_.CharacterSet());
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

KeyProcessResult WubiEngine::RefreshCandidateSettings(
    bool single_character,
    bool full_code_practice,
    OutputConversion mode,
    CharacterSetFilter character_set) {
    if (single_character == session_.SingleCharacterMode() &&
        full_code_practice == session_.FullCodePractice() &&
        mode == session_.OutputMode() &&
        character_set ==
            session_.CharacterSet()) {
        return {};
    }
    if (!IsWubiComposingState(session_.State())) {
        session_.SetCandidateSettings(
            single_character,
            full_code_practice,
            mode,
            character_set);
        return {};
    }

    const size_t old_page = session_.CurrentPage();
    const size_t old_selection = session_.SelectedInPage();
    auto old_candidates = session_.TakeCandidates();
    const bool old_single_character = session_.SingleCharacterMode();
    const bool old_full_code = session_.FullCodePractice();
    const auto old_conversion = session_.OutputMode();
    const auto old_character_set =
        session_.CharacterSet();
    session_.SetCandidateSettings(
        single_character,
        full_code_practice,
        mode,
        character_set);
    bool refreshed = false;
    const auto rollback = gsl::finally([&]() noexcept {
        if (refreshed) return;
        session_.RestoreCandidates(
            std::move(old_candidates), old_page, old_selection);
        session_.SetCandidateSettings(
            old_single_character,
            old_full_code,
            old_conversion,
            old_character_set);
    });
    RefreshCandidates();
    auto result = MakeCurrentStateResult(KeyActionType::UpdateState);
    refreshed = true;
    return result;
}

KeyProcessResult WubiEngine::MakeCurrentStateResult(KeyActionType action, std::wstring committed) const {
    KeyProcessResult res;
    res.action = action;
    res.committed_text = std::move(committed);
    res.composition_text = session_.RawCode();
    res.page_candidates = CurrentPageCandidates();
    res.all_candidates = session_.AllCandidates();
    res.all_display_candidates = session_.AllDisplayCandidates();
    res.page_size = session_.PageSize();
    res.selected_index = session_.SelectedInPage();
    res.current_page = session_.CurrentPage();
    res.total_pages = TotalPages();
    res.trigger_key_sound = enable_key_sound_ && (action != KeyActionType::PassThrough);
    res.pinyin_lookup = session_.IsPinyinLookupMode();
    return res;
}

WubiEngine::KeyDispatch WubiEngine::EvaluateKeyTransition(
    EngineState state, uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on) const noexcept {
    const auto classify = [&](bool phrase_char_selection) noexcept {
        return ClassifyKeyEvent(vk, shift_down, ctrl_down, alt_down,
            session_.IsChinesePunctuation(),
            semicolon_quote_quick_select_,
            enable_z_temp_english_,
            session_.IsFullWidthMode(),
            state,
            caps_lock_on,
            up_down_page_turn_,
            phrase_char_selection,
            enable_z_pinyin_lookup_);
    };
    KeyEventKind event = classify(phrase_char_selection_);
    std::wstring_view character;
    if (event == KeyEventKind::PhraseFirstChar || event == KeyEventKind::PhraseLastChar) {
        character = SelectedPhraseCharacter(event == KeyEventKind::PhraseLastChar);
        if (character.empty()) event = classify(false);
    }
    // Remap Space and Enter to the existing commit and cancel actions.
    if (!shift_down && (event == KeyEventKind::Space || event == KeyEventKind::Enter) &&
        IsWubiComposingState(state)) {
        if (space_enter_mode_ == WubiSpaceEnterMode::EnterSelectSpaceClear) {
            event = event == KeyEventKind::Enter ? KeyEventKind::Space : KeyEventKind::Escape;
        } else if (event == KeyEventKind::Enter &&
                   space_enter_mode_ == WubiSpaceEnterMode::SpaceSelectEnterClear) {
            event = KeyEventKind::Escape;
        }
    }
    return {LookupTransition(state, event), character};
}

bool WubiEngine::ShouldEatKey(
    uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on) const noexcept {
    return EvaluateKeyTransition(
        session_.State(), vk, shift_down, ctrl_down, alt_down, caps_lock_on).rule.eat_key;
}

bool WubiEngine::ShouldEatKeyAfterReset(
    uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on) const noexcept {
    return EvaluateKeyTransition(
        StateAfterCompositionReset(session_.State()),
        vk, shift_down, ctrl_down, alt_down, caps_lock_on).rule.eat_key;
}

void WubiEngine::UpdateTempEnglishCandidates() {
    const bool has_payload = session_.RawCode().size() > 1;
    const std::wstring payload =
        has_payload ? session_.RawCode().substr(1) : L"z";
    CandidateSnapshot snapshot;
    snapshot.submitted_candidates = {payload};
    snapshot.original_candidates = snapshot.submitted_candidates;
    snapshot.display_candidates =
        {has_payload ? payload : L"(英文模式)"};
    CandidateIdentity identity;
    identity.order_basis =
        CandidateOrderBasis::Transient;
    identity.AddSource(
        CandidateSource::TemporaryEnglish);
    snapshot.candidate_identities.push_back(
        identity);
    session_.SetCandidates(std::move(snapshot));
}

WubiEngine::TransitionOutcome WubiEngine::HandlePassThrough(const KeyInputContext& /*ctx*/) noexcept {
    return {session_.State(), {}};
}

WubiEngine::TransitionOutcome WubiEngine::HandleAppendCode(const KeyInputContext& ctx) {
    AppendCodeAndRefresh(ctx.vk);
    return {
        WubiStateForCodeLength(session_.RawCode().size()),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleAppend4thCode(const KeyInputContext& ctx) {
    AppendCodeAndRefresh(ctx.vk);
    // Standard Wubi 86 4-code auto-commit:
    // When reaching 4 codes without wildcard 'z' and there is a unique exact match, commit immediately!
    if (session_.RawCode().find(L'z') == std::wstring::npos) {
        CandidateQueryStats exact_stats;
        const auto exact =
            LookupInputExact(
                PackWubiCode(
                    session_.RawCode()),
                &exact_stats);
        if (auto_commit_4code_ &&
            exact_stats.Complete() &&
            exact.size() == 1) {
            return CommitAndClear(ConvertOutput(exact.front()));
        }
        if (beep_on_dup_4code_ &&
            exact_stats.Complete() &&
            exact.size() > 1) {
            QIQI_LOG_DEBUG("4-code lookup has {} exact matches: triggering dup-code chime", exact.size());
            KeyProcessResult res = MakeCurrentStateResult(KeyActionType::UpdateState);
            res.dup_4code_warning = true;
            return {EngineState::Composing4, std::move(res)};
        }
    }
    const bool is_empty_4code =
        session_.AllCandidates().empty() &&
        session_.CandidateStats().Complete();
    if (is_empty_4code && clear_on_empty_4code_) {
        QIQI_LOG_DEBUG("4-code lookup empty: auto-clearing composition (beep={})", beep_on_empty_4code_);
        ClearCompositionData();
        KeyProcessResult res = MakeCurrentStateResult(KeyActionType::Cancel);
        if (beep_on_empty_4code_) {
            res.empty_4code_warning = true;
        }
        return {EngineState::Idle, std::move(res)};
    }
    KeyProcessResult res = MakeCurrentStateResult(KeyActionType::UpdateState);
    if (beep_on_empty_4code_ && is_empty_4code) {
        QIQI_LOG_DEBUG("4-code lookup empty: triggering empty-code warning beep");
        res.empty_4code_warning = true;
    }
    return {EngineState::Composing4, std::move(res)};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePushCommitAndRestart(const KeyInputContext& ctx) {
    if (!push_commit_5th_) {
        return {
            session_.State(),
            MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    std::wstring auto_committed = CurrentSelectedCandidateOrRaw();
    ClearCompositionData();
    AppendCodeAndRefresh(ctx.vk);
    return {EngineState::Composing1, MakeCurrentStateResult(KeyActionType::Commit, std::move(auto_committed))};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePopCode(const KeyInputContext& /*ctx*/) {
    session_.PopRawCode();
    RefreshCandidates();
    return {
        WubiStateForCodeLength(session_.RawCode().size()),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCancelComposition(const KeyInputContext& /*ctx*/) noexcept {
    ClearCompositionData();
    KeyProcessResult res{};
    res.action = KeyActionType::Cancel;
    return {EngineState::Idle, std::move(res)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitSelected(const KeyInputContext& ctx) {
    if (IsPinyinLookupMode()) {
        return ResolveCandidateCommit(session_.SelectedInPage(), false);
    }
    if (clear_on_empty_4code_ &&
        session_.AllCandidates().empty() &&
        session_.CandidateStats().Complete()) {
        ClearCompositionData();
        return {EngineState::Idle, MakeCurrentStateResult(KeyActionType::Cancel)};
    }
    return CommitCandidateOrRaw(
        PageCandidateOffset(session_.SelectedInPage()),
        ctx.allow_learn,
        ctx.defer_phrase_promotion);
}

WubiEngine::TransitionOutcome WubiEngine::CommitCandidateOrRaw(
    std::optional<size_t> offset, bool allow_learn, bool defer_phrase_promotion) {
    std::wstring selected = offset
        ? session_.CandidateAt(*offset)
        : session_.RawCode();
    std::wstring promoted_code;
    std::wstring promoted_word;
    if (allow_learn && IsWubiComposingState(session_.State())) {
        const auto& original =
            offset ? OriginalCandidateAt(*offset) : session_.RawCode();
        const std::wstring candidate_code =
            offset
                ? OriginalCandidateCodeAt(
                      *offset)
                : session_.RawCode();
        if (defer_phrase_promotion) {
            promoted_code = candidate_code;
            promoted_word = original;
        } else {
            PromotePhraseForCode(
                candidate_code, original);
        }
    }
    return CommitAndClear(std::move(selected), std::move(promoted_code), std::move(promoted_word));
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitRawCode(const KeyInputContext& /*ctx*/) {
    return CommitAndClear(session_.RawCode());
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitPhraseCharacter(const KeyInputContext& ctx) {
    return CommitAndClear(std::wstring(ctx.phrase_character));
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitDigitIndex(const KeyInputContext& ctx) {
    const auto idx_opt = ResolveCandidateSelectIndex(ctx.vk, ctx.shift_down, semicolon_quote_quick_select_);
    return idx_opt.has_value()
        ? ResolveCandidateCommit(*idx_opt, ctx.allow_learn, ctx.defer_phrase_promotion)
        : TransitionOutcome{
            session_.State(),
            MakeCurrentStateResult(KeyActionType::UpdateState)};
}

KeyProcessResult WubiEngine::CommitCandidate(
    size_t index_in_page, bool allow_learn, bool defer_phrase_promotion) {
    return ExecuteTransition([this, index_in_page, allow_learn, defer_phrase_promotion] {
        return ResolveCandidateCommit(index_in_page, allow_learn, defer_phrase_promotion);
    });
}

KeyProcessResult WubiEngine::CommitExactComposition() {
    if (!IsComposing()) return {};
    return ExecuteTransition([this] {
        return IsTempEnglishMode() ? HandleCommitTempEnglish({}) : HandleCommitRawCode({});
    });
}

KeyProcessResult WubiEngine::SelectCandidate(size_t global_index) {
    if (!IsComposing() ||
        global_index >= session_.AllCandidates().size()) {
        return {};
    }
    return ExecuteTransition([this, global_index] {
        if (!session_.SelectCandidate(global_index)) {
            return TransitionOutcome{session_.State(), {}};
        }
        return TransitionOutcome{
            session_.State(),
            MakeCurrentStateResult(KeyActionType::UpdateState)};
    });
}

WubiEngine::TransitionOutcome WubiEngine::ResolveCandidateCommit(
    size_t index_in_page, bool allow_learn, bool defer_phrase_promotion) {
    if (!IsComposing()) {
        return {session_.State(), {}};
    }
    if (const auto offset = PageCandidateOffset(index_in_page)) {
        return CommitCandidateOrRaw(offset, allow_learn, defer_phrase_promotion);
    }
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleSelectPrevCandidate(const KeyInputContext& /*ctx*/) {
    session_.SelectPreviousCandidate();
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleSelectNextCandidate(const KeyInputContext& /*ctx*/) {
    session_.SelectNextCandidate();
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleTurnPagePrev(const KeyInputContext& /*ctx*/) {
    session_.SelectPreviousPage();
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleTurnPageNext(const KeyInputContext& /*ctx*/) {
    session_.SelectNextPage();
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitPunctOnly(const KeyInputContext& ctx) {
    return {
        session_.State(),
        MakeCurrentStateResult(
            KeyActionType::Commit,
            std::wstring(ResolveChinesePunctuation(
                ctx.vk, ctx.shift_down)))};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitSelectedAndPunct(const KeyInputContext& ctx) {
    std::wstring committed = CurrentSelectedCandidateOrRaw();
    committed += ResolveChinesePunctuation(ctx.vk, ctx.shift_down);
    return CommitAndClear(std::move(committed));
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitSelectedAndUpper(const KeyInputContext& ctx) {
    std::wstring committed = CurrentSelectedCandidateOrRaw();
    const wchar_t upper_ch = session_.IsFullWidthMode()
        ? MapFullWidthChar(ctx.vk, true).value_or(gsl::narrow_cast<wchar_t>(ctx.vk))
        : gsl::narrow_cast<wchar_t>(ctx.vk);
    committed.push_back(upper_ch);
    return CommitAndClear(std::move(committed));
}

WubiEngine::TransitionOutcome WubiEngine::HandleStartTempEnglish(const KeyInputContext& /*ctx*/) {
    session_.SetRawCode(L"z");
    UpdateTempEnglishCandidates();
    return {EngineState::TempEnglish, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleAppendTempEnglish(const KeyInputContext& ctx) {
    if (const auto ascii = MapPrintableAsciiChar(ctx.vk, ctx.shift_down, ctx.caps_lock_on); ascii.has_value()) {
        session_.AppendRawCode(gsl::narrow_cast<wchar_t>(*ascii));
        UpdateTempEnglishCandidates();
        return {EngineState::TempEnglish, MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    return {session_.State(), {}};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePopTempEnglish(const KeyInputContext& /*ctx*/) {
    if (session_.RawCode().size() <= 1) {
        ClearCompositionData();
        return {EngineState::Idle, MakeCurrentStateResult(KeyActionType::Cancel)};
    }
    session_.PopRawCode();
    UpdateTempEnglishCandidates();
    return {EngineState::TempEnglish, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitTempEnglish(const KeyInputContext& /*ctx*/) {
    std::wstring committed =
        session_.RawCode().size() > 1
            ? session_.RawCode().substr(1)
            : L"z";
    return CommitAndClear(std::move(committed));
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitFullWidth(const KeyInputContext& ctx) {
    if (const auto fw = MapFullWidthChar(ctx.vk, ctx.shift_down, ctx.caps_lock_on); fw.has_value()) {
        std::wstring committed;
        if (IsComposing()) {
            committed = CurrentSelectedCandidateOrRaw();
        }
        committed.push_back(*fw);
        return CommitAndClear(std::move(committed));
    }
    return {session_.State(), {}};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePinDigitCandidate(const KeyInputContext& ctx) {
    if (!ctx.allow_learn ||
        !IsWubiComposingState(session_.State()) ||
        session_.RawCode().find(L'z') != std::wstring::npos) {
        return {
            session_.State(),
            MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    const auto idx_opt = ResolveDigitKeyIndex(ctx.vk);
    if (const auto offset = idx_opt ? PageCandidateOffset(*idx_opt) : std::nullopt) {
        const std::wstring candidate_code =
            OriginalCandidateCodeAt(
                *offset);
        if (dictionary_.PinUserEntryForInput(
                candidate_code,
                OriginalCandidateAt(*offset),
                DataPersistenceTrace())) {
            RefreshCandidates();
        }
    }
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleDeleteOrBlockCandidate(const KeyInputContext& ctx) {
    if (!ctx.allow_learn ||
        !IsWubiComposingState(session_.State()) ||
        session_.RawCode().find(L'z') != std::wstring::npos) {
        return {
            session_.State(),
            MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    const auto target_idx = ctx.vk == VK_DELETE
        ? std::optional{session_.SelectedInPage()}
        : ResolveDigitKeyIndex(ctx.vk);
    if (const auto offset = target_idx ? PageCandidateOffset(*target_idx) : std::nullopt) {
        const std::wstring candidate_code =
            OriginalCandidateCodeAt(
                *offset);
        if (dictionary_.DeleteOrBlockUserOrSystemEntryForInput(
                candidate_code,
                OriginalCandidateAt(*offset),
                DataPersistenceTrace())) {
            RefreshCandidates();
        }
    }
    return {
        session_.State(),
        MakeCurrentStateResult(KeyActionType::UpdateState)};
}

template <typename Fn>
consteval bool AllActionHandlersBound(std::span<const Fn> handlers) noexcept {
    for (const auto fn : handlers) {
#pragma warning(suppress : 26477)
        if (!fn) {
            return false;
        }
    }
    return true;
}

KeyProcessResult WubiEngine::ProcessKey(
    uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down,
    bool caps_lock_on, bool allow_learn, bool defer_phrase_promotion) {
    // Compile-time Command dispatch table indexed directly by TransitionOp
    static constexpr std::array<ActionHandler,
        gsl::narrow_cast<size_t>(std::to_underlying(TransitionOp::Count))> kActionHandlers = {
        &WubiEngine::HandlePassThrough,           // 0: PassThrough
        &WubiEngine::HandleAppendCode,            // 1: AppendCode
        &WubiEngine::HandleAppend4thCode,         // 2: Append4thCode
        &WubiEngine::HandlePushCommitAndRestart,  // 3: PushCommitAndRestart
        &WubiEngine::HandlePopCode,               // 4: PopCode
        &WubiEngine::HandleCancelComposition,     // 5: CancelComposition
        &WubiEngine::HandleCommitSelected,        // 6: CommitSelected
        &WubiEngine::HandleCommitRawCode,         // 7: CommitRawCode
        &WubiEngine::HandleCommitDigitIndex,      // 8: CommitDigitIndex
        &WubiEngine::HandleSelectPrevCandidate,   // 9: SelectPrevCandidate
        &WubiEngine::HandleSelectNextCandidate,   // 10: SelectNextCandidate
        &WubiEngine::HandleTurnPagePrev,          // 11: TurnPagePrev
        &WubiEngine::HandleTurnPageNext,          // 12: TurnPageNext
        &WubiEngine::HandleCommitPunctOnly,       // 13: CommitPunctOnly
        &WubiEngine::HandleCommitSelectedAndPunct,// 14: CommitSelectedAndPunct
        &WubiEngine::HandleCommitSelectedAndUpper,// 15: CommitSelectedAndUpper
        &WubiEngine::HandleStartTempEnglish,      // 16: StartTempEnglish
        &WubiEngine::HandleAppendTempEnglish,     // 17: AppendTempEnglish
        &WubiEngine::HandlePopTempEnglish,        // 18: PopTempEnglish
        &WubiEngine::HandleCommitTempEnglish,     // 19: CommitTempEnglish
        &WubiEngine::HandleCommitFullWidth,       // 20: CommitFullWidth
        &WubiEngine::HandlePinDigitCandidate,     // 21: PinDigitCandidate
        &WubiEngine::HandleDeleteOrBlockCandidate,// 22: DeleteOrBlockCandidate
        &WubiEngine::HandleCommitPhraseCharacter,// 23: CommitPhraseCharacter
        &WubiEngine::HandleStartPinyinLookup,     // 24: StartPinyinLookup
        &WubiEngine::HandleAppendPinyinLetter,    // 25: AppendPinyinLetter
        &WubiEngine::HandlePopPinyinLetter        // 26: PopPinyinLetter
    };
    static_assert(AllActionHandlersBound(std::span<const ActionHandler>(kActionHandlers)));

    const EngineState state_before = session_.State();
    const auto [rule, character] = EvaluateKeyTransition(state_before, vk, shift_down, ctrl_down, alt_down, caps_lock_on);
    const KeyInputContext ctx{vk, shift_down, caps_lock_on, allow_learn, defer_phrase_promotion, character};
    KeyProcessResult result = ExecuteTransition([this, &ctx, &rule] {
        return (this->*gsl::at(kActionHandlers,
            gsl::narrow_cast<size_t>(std::to_underlying(rule.op))))(ctx);
    });
    if (rule.op != TransitionOp::PassThrough) {
        QIQI_LOG_CAT_TRACE(
            log::Keyword::Input,
            "FSM transition: state_before={} -> op={} state_after={}",
            std::to_underlying(state_before),
            std::to_underlying(rule.op),
            std::to_underlying(session_.State()));
    }
    return result;
}

} // namespace qiqi
