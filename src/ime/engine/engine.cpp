// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/engine.h"
#include "ime/engine/builtindict.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/conversion.h"
#include "ime/engine/fullcode.h"
#include "common/log/logger.h"

#include <windows.h>
#include <algorithm>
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
    full_width_mode_ = cfg.default_full_width;
    chinese_punctuation_ = cfg.default_chinese_punct;
    SetChineseMode(cfg.default_chinese_mode);
    QIQI_LOG_DEBUG(
        "WubiEngine::ApplyConfig: page_size={}, auto4={}, push5={}, beep_empty4={}, "
        "clear_empty4={}, key_sound={}, full_width={}, cn_punct={}, cn_mode={}",
        page_size_,
        auto_commit_4code_,
        push_commit_5th_,
        beep_on_empty_4code_,
        clear_on_empty_4code_,
        enable_key_sound_,
        full_width_mode_,
        chinese_punctuation_,
        IsChineseMode());
    KeyProcessResult update;
    return SetCandidateFilters(cfg.single_character_mode, cfg.full_code_practice, update);
}

void WubiEngine::SetPageSize(size_t page_size) noexcept {
    page_size_ = std::clamp<size_t>(page_size, 1, 9);
    current_page_ = 0;
    selected_in_page_ = 0;
}

void WubiEngine::SetChineseMode(bool enabled) noexcept {
    if (enabled) {
        if (state_ == EngineState::English) {
            state_ = EngineState::Idle;
        }
    } else {
        Reset();
        state_ = EngineState::English;
    }
    QIQI_LOG_DEBUG("WubiEngine mode switched to {}", enabled ? "Chinese" : "English");
}

void WubiEngine::ToggleChineseMode() noexcept {
    SetChineseMode(!IsChineseMode());
}

void WubiEngine::Reset() noexcept {
    ClearCompositionData();
    state_ = StateAfterCompositionReset(state_);
}

void WubiEngine::ClearCompositionData() noexcept {
    raw_code_.clear();
    all_candidates_.clear();
    all_display_candidates_.clear();
    all_original_candidates_.clear();
    current_page_ = 0;
    selected_in_page_ = 0;
}

size_t WubiEngine::TotalPages() const noexcept {
    return ComputeTotalPages(all_candidates_.size(), page_size_);
}

std::vector<std::wstring> WubiEngine::CurrentPageCandidates() const {
    const auto [start, end] = ComputePageRange(all_candidates_.size(), page_size_, current_page_);
    if (start >= end) {
        return {};
    }
    const std::span<const std::wstring> page_span(all_candidates_);
    const auto sub = page_span.subspan(start, end - start);
    return std::vector<std::wstring>(sub.begin(), sub.end());
}

std::optional<size_t> WubiEngine::PageCandidateOffset(size_t index_in_page) const noexcept {
    const auto [start, end] = ComputePageRange(all_candidates_.size(), page_size_, current_page_);
    return index_in_page < end - start ? std::optional{start + index_in_page} : std::nullopt;
}

const std::wstring& WubiEngine::OriginalCandidateAt(size_t offset) const noexcept {
    return gsl::at(all_original_candidates_.empty() ? all_candidates_ : all_original_candidates_, offset);
}

const std::wstring* WubiEngine::CurrentSelectedCandidate() const noexcept {
    const auto [start, end] = ComputePageRange(all_candidates_.size(), page_size_, current_page_);
    if (start >= end) return nullptr;
    return &gsl::at(all_candidates_, start + std::min(selected_in_page_, end - start - 1));
}

std::wstring WubiEngine::CurrentSelectedCandidateOrRaw() const {
    const auto* candidate = CurrentSelectedCandidate();
    return candidate ? *candidate : raw_code_;
}

std::wstring_view WubiEngine::SelectedPhraseCharacter(bool last) const noexcept {
    const auto* candidate = CurrentSelectedCandidate();
    if (!candidate) return {};
    std::wstring_view character(*candidate);
    const size_t first_units = dictdetail::LeadingUtf16CodepointUnits(character);
    if (character.size() <= first_units) return {};

    if (last) {
        const size_t end = character.size() - 1;
        const bool pair = IS_LOW_SURROGATE(character.back()) && IS_HIGH_SURROGATE(gsl::at(character, end - 1));
        character.remove_prefix(end - (pair ? 1u : 0u));
    } else {
        character.remove_suffix(character.size() - first_units);
    }
    return dictdetail::IsSingleUtf16Codepoint(character) ? character : std::wstring_view{};
}

std::wstring_view WubiEngine::ResolveChinesePunctuation(uint32_t vk, bool shift_down) noexcept {
    if (vk == VK_OEM_7) {
        if (shift_down) {
            const std::wstring_view quote = double_quote_open_ ? L"”" : L"“";
            double_quote_open_ = !double_quote_open_;
            return quote;
        }
        const std::wstring_view quote = single_quote_open_ ? L"’" : L"‘";
        single_quote_open_ = !single_quote_open_;
        return quote;
    }
    return MapChinesePunctuation(vk, shift_down).value_or(L"");
}

void WubiEngine::AppendCodeAndRefresh(uint32_t vk) {
    const wchar_t ch = gsl::narrow_cast<wchar_t>(vk - 'A' + L'a');
    raw_code_.push_back(ch);
    RefreshCandidates();
}

WubiEngine::TransitionOutcome WubiEngine::CommitAndClear(
    std::wstring committed_text, std::wstring promoted_code, std::wstring promoted_word) {
    ClearCompositionData();
    KeyProcessResult res = MakeCurrentStateResult(KeyActionType::Commit, std::move(committed_text));
    res.promoted_code = std::move(promoted_code);
    res.promoted_word = std::move(promoted_word);
    return {StateAfterCompositionReset(state_), std::move(res)};
}

void WubiEngine::ApplyDeferredPhrasePromotion(const KeyProcessResult& result, bool allow_learn) {
    if (!allow_learn || result.promoted_code.empty() || result.promoted_word.empty()) {
        return;
    }
    PromotePhraseForCode(result.promoted_code, result.promoted_word);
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
    state_ = outcome.next_state;
    completed = true;
    return std::move(outcome.result);
}

void WubiEngine::RefreshCandidates() {
    current_page_ = 0;
    selected_in_page_ = 0;
    all_display_candidates_.clear();
    all_original_candidates_.clear();

    const bool has_wildcard = (raw_code_.find(L'z') != std::wstring::npos) ||
                              (raw_code_.find(L'Z') != std::wstring::npos);
    const bool want_display_hints = has_wildcard || (show_code_hint_ && raw_code_.size() < kMaxCodeLength);
    all_candidates_ = LookupCandidates(raw_code_, want_display_hints ? &all_display_candidates_ : nullptr);
    ConvertCandidates(all_candidates_, want_display_hints ? &all_display_candidates_ : nullptr,
        &all_original_candidates_);
    if (!want_display_hints) {
        all_display_candidates_ = all_candidates_;
    }
}

std::wstring WubiEngine::ConvertOutput(std::wstring_view text) const {
    return output_conversion_ == OutputConversion::Off ? std::wstring(text)
        : conversion_index_->Convert(text, output_conversion_);
}

void WubiEngine::ConvertCandidates(
    std::vector<std::wstring>& candidates, std::vector<std::wstring>* labels,
    std::vector<std::wstring>* originals) const {
    if (output_conversion_ == OutputConversion::Off) return;
    if (originals) originals->reserve(candidates.size());
    size_t kept = 0;
    for (size_t read = 0; read < candidates.size(); ++read) {
        auto& original = gsl::at(candidates, read);
        auto converted = ConvertOutput(original);
        if (std::ranges::contains(std::span<const std::wstring>(candidates).first(kept), converted)) continue;
        if (labels) {
            auto label = std::move(gsl::at(*labels, read));
            label.replace(0, original.size(), converted);
            gsl::at(*labels, kept) = std::move(label);
        }
        if (originals) originals->push_back(std::move(original));
        gsl::at(candidates, kept) = std::move(converted);
        ++kept;
    }
    candidates.resize(kept);
    if (labels) labels->resize(kept);
}

std::vector<std::wstring> WubiEngine::LookupOutputCandidates(std::wstring_view code) const {
    auto candidates = LookupCandidates(code);
    ConvertCandidates(candidates, nullptr, nullptr);
    return candidates;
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
        update = RefreshCandidateSettings(single_character, full_code_practice, output_conversion_);
        return S_OK;
    } catch (const std::bad_alloc&) {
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
        update = RefreshCandidateSettings(single_character_mode_, full_code_practice_, mode);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

KeyProcessResult WubiEngine::RefreshCandidateSettings(
    bool single_character, bool full_code_practice, OutputConversion mode) {
    if (single_character == single_character_mode_ && full_code_practice == full_code_practice_ &&
        mode == output_conversion_) return {};
    if (!IsWubiComposingState(state_)) {
        single_character_mode_ = single_character;
        full_code_practice_ = full_code_practice;
        output_conversion_ = mode;
        return {};
    }

    auto old_candidates = std::move(all_candidates_);
    auto old_display = std::move(all_display_candidates_);
    auto old_originals = std::move(all_original_candidates_);
    const size_t old_page = current_page_;
    const size_t old_selection = selected_in_page_;
    const bool old_single_character = std::exchange(single_character_mode_, single_character);
    const bool old_full_code = std::exchange(full_code_practice_, full_code_practice);
    const auto old_conversion = std::exchange(output_conversion_, mode);
    bool refreshed = false;
    const auto rollback = gsl::finally([&]() noexcept {
        if (refreshed) return;
        all_candidates_ = std::move(old_candidates);
        all_display_candidates_ = std::move(old_display);
        all_original_candidates_ = std::move(old_originals);
        current_page_ = old_page;
        selected_in_page_ = old_selection;
        single_character_mode_ = old_single_character;
        full_code_practice_ = old_full_code;
        output_conversion_ = old_conversion;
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
    res.composition_text = raw_code_;
    res.page_candidates = CurrentPageCandidates();
    res.all_candidates = all_candidates_;
    res.all_display_candidates = all_display_candidates_;
    res.page_size = page_size_;
    res.selected_index = selected_in_page_;
    res.current_page = current_page_;
    res.total_pages = TotalPages();
    res.trigger_key_sound = enable_key_sound_ && (action != KeyActionType::PassThrough);
    return res;
}

WubiEngine::KeyDispatch WubiEngine::EvaluateKeyTransition(
    EngineState state, uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on) const noexcept {
    const auto classify = [&](bool phrase_char_selection) noexcept {
        return ClassifyKeyEvent(vk, shift_down, ctrl_down, alt_down,
            chinese_punctuation_, semicolon_quote_quick_select_, enable_z_temp_english_,
            full_width_mode_, state, caps_lock_on, up_down_page_turn_, phrase_char_selection, enable_z_pinyin_lookup_);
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
    return EvaluateKeyTransition(state_, vk, shift_down, ctrl_down, alt_down, caps_lock_on).rule.eat_key;
}

bool WubiEngine::ShouldEatKeyAfterReset(
    uint32_t vk, bool shift_down, bool ctrl_down, bool alt_down, bool caps_lock_on) const noexcept {
    return EvaluateKeyTransition(
        StateAfterCompositionReset(state_), vk, shift_down, ctrl_down, alt_down, caps_lock_on).rule.eat_key;
}

void WubiEngine::UpdateTempEnglishCandidates() {
    const bool has_payload = raw_code_.size() > 1;
    const std::wstring payload = has_payload ? raw_code_.substr(1) : L"z";
    all_candidates_ = {payload};
    all_display_candidates_ = {has_payload ? payload : L"(英文模式)"};
    current_page_ = 0;
    selected_in_page_ = 0;
}

WubiEngine::TransitionOutcome WubiEngine::HandlePassThrough(const KeyInputContext& /*ctx*/) noexcept {
    return {state_, {}};
}

WubiEngine::TransitionOutcome WubiEngine::HandleAppendCode(const KeyInputContext& ctx) {
    AppendCodeAndRefresh(ctx.vk);
    return {WubiStateForCodeLength(raw_code_.size()), MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleAppend4thCode(const KeyInputContext& ctx) {
    AppendCodeAndRefresh(ctx.vk);
    // Standard Wubi 86 4-code auto-commit:
    // When reaching 4 codes without wildcard 'z' and there is a unique exact match, commit immediately!
    if (raw_code_.find(L'z') == std::wstring::npos) {
        const auto exact = LookupInputExact(PackWubiCode(raw_code_));
        if (auto_commit_4code_ && exact.size() == 1) {
            return CommitAndClear(ConvertOutput(exact.front()));
        }
        if (beep_on_dup_4code_ && exact.size() > 1) {
            QIQI_LOG_DEBUG("4-code lookup has {} exact matches: triggering dup-code chime", exact.size());
            KeyProcessResult res = MakeCurrentStateResult(KeyActionType::UpdateState);
            res.dup_4code_warning = true;
            return {EngineState::Composing4, std::move(res)};
        }
    }
    const bool is_empty_4code = all_candidates_.empty();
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
        return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    std::wstring auto_committed = CurrentSelectedCandidateOrRaw();
    ClearCompositionData();
    AppendCodeAndRefresh(ctx.vk);
    return {EngineState::Composing1, MakeCurrentStateResult(KeyActionType::Commit, std::move(auto_committed))};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePopCode(const KeyInputContext& /*ctx*/) {
    raw_code_.pop_back();
    RefreshCandidates();
    return {WubiStateForCodeLength(raw_code_.size()), MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCancelComposition(const KeyInputContext& /*ctx*/) noexcept {
    ClearCompositionData();
    KeyProcessResult res{};
    res.action = KeyActionType::Cancel;
    return {EngineState::Idle, std::move(res)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitSelected(const KeyInputContext& ctx) {
    if (IsPinyinLookupMode()) return ResolveCandidateCommit(selected_in_page_, false);
    if (clear_on_empty_4code_ && all_candidates_.empty()) {
        ClearCompositionData();
        return {EngineState::Idle, MakeCurrentStateResult(KeyActionType::Cancel)};
    }
    return CommitCandidateOrRaw(PageCandidateOffset(selected_in_page_), ctx.allow_learn, ctx.defer_phrase_promotion);
}

WubiEngine::TransitionOutcome WubiEngine::CommitCandidateOrRaw(
    std::optional<size_t> offset, bool allow_learn, bool defer_phrase_promotion) {
    std::wstring selected = offset ? gsl::at(all_candidates_, *offset) : raw_code_;
    std::wstring promoted_code;
    std::wstring promoted_word;
    if (allow_learn && IsWubiComposingState(state_)) {
        const auto& original = offset ? OriginalCandidateAt(*offset) : raw_code_;
        if (defer_phrase_promotion) {
            promoted_code = raw_code_;
            promoted_word = original;
        } else {
            PromotePhraseForCode(raw_code_, original);
        }
    }
    return CommitAndClear(std::move(selected), std::move(promoted_code), std::move(promoted_word));
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitRawCode(const KeyInputContext& /*ctx*/) {
    return CommitAndClear(raw_code_);
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitPhraseCharacter(const KeyInputContext& ctx) {
    return CommitAndClear(std::wstring(ctx.phrase_character));
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitDigitIndex(const KeyInputContext& ctx) {
    const auto idx_opt = ResolveCandidateSelectIndex(ctx.vk, ctx.shift_down, semicolon_quote_quick_select_);
    return idx_opt.has_value()
        ? ResolveCandidateCommit(*idx_opt, ctx.allow_learn, ctx.defer_phrase_promotion)
        : TransitionOutcome{state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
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
    if (!IsComposing() || global_index >= all_candidates_.size() ||
        page_size_ == 0) {
        return {};
    }
    return ExecuteTransition([this, global_index] {
        current_page_ = global_index / page_size_;
        selected_in_page_ = global_index % page_size_;
        return TransitionOutcome{
            state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
    });
}

WubiEngine::TransitionOutcome WubiEngine::ResolveCandidateCommit(
    size_t index_in_page, bool allow_learn, bool defer_phrase_promotion) {
    if (!IsComposing()) {
        return {state_, {}};
    }
    if (const auto offset = PageCandidateOffset(index_in_page)) {
        return CommitCandidateOrRaw(offset, allow_learn, defer_phrase_promotion);
    }
    return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleSelectPrevCandidate(const KeyInputContext& /*ctx*/) {
    if (selected_in_page_ > 0) {
        --selected_in_page_;
    } else if (current_page_ > 0) {
        --current_page_;
        const auto prev_page = CurrentPageCandidates();
        selected_in_page_ = prev_page.empty() ? 0 : (prev_page.size() - 1);
    }
    return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleSelectNextCandidate(const KeyInputContext& /*ctx*/) {
    const auto page = CurrentPageCandidates();
    if (!page.empty() && selected_in_page_ + 1 < page.size()) {
        ++selected_in_page_;
    } else if (current_page_ + 1 < TotalPages()) {
        ++current_page_;
        selected_in_page_ = 0;
    }
    return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleTurnPagePrev(const KeyInputContext& /*ctx*/) {
    if (current_page_ > 0) {
        --current_page_;
        selected_in_page_ = 0;
    }
    return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleTurnPageNext(const KeyInputContext& /*ctx*/) {
    if (current_page_ + 1 < TotalPages()) {
        ++current_page_;
        selected_in_page_ = 0;
    }
    return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitPunctOnly(const KeyInputContext& ctx) {
    return {state_, MakeCurrentStateResult(
        KeyActionType::Commit,
        std::wstring(ResolveChinesePunctuation(ctx.vk, ctx.shift_down)))};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitSelectedAndPunct(const KeyInputContext& ctx) {
    std::wstring committed = CurrentSelectedCandidateOrRaw();
    committed += ResolveChinesePunctuation(ctx.vk, ctx.shift_down);
    return CommitAndClear(std::move(committed));
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitSelectedAndUpper(const KeyInputContext& ctx) {
    std::wstring committed = CurrentSelectedCandidateOrRaw();
    const wchar_t upper_ch = full_width_mode_
        ? MapFullWidthChar(ctx.vk, true).value_or(gsl::narrow_cast<wchar_t>(ctx.vk))
        : gsl::narrow_cast<wchar_t>(ctx.vk);
    committed.push_back(upper_ch);
    return CommitAndClear(std::move(committed));
}

WubiEngine::TransitionOutcome WubiEngine::HandleStartTempEnglish(const KeyInputContext& /*ctx*/) {
    raw_code_ = L"z";
    UpdateTempEnglishCandidates();
    return {EngineState::TempEnglish, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleAppendTempEnglish(const KeyInputContext& ctx) {
    if (const auto ascii = MapPrintableAsciiChar(ctx.vk, ctx.shift_down, ctx.caps_lock_on); ascii.has_value()) {
        raw_code_.push_back(gsl::narrow_cast<wchar_t>(*ascii));
        UpdateTempEnglishCandidates();
        return {EngineState::TempEnglish, MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    return {state_, {}};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePopTempEnglish(const KeyInputContext& /*ctx*/) {
    if (raw_code_.size() <= 1) {
        ClearCompositionData();
        return {EngineState::Idle, MakeCurrentStateResult(KeyActionType::Cancel)};
    }
    raw_code_.pop_back();
    UpdateTempEnglishCandidates();
    return {EngineState::TempEnglish, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleCommitTempEnglish(const KeyInputContext& /*ctx*/) {
    std::wstring committed = (raw_code_.size() > 1) ? raw_code_.substr(1) : L"z";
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
    return {state_, {}};
}

WubiEngine::TransitionOutcome WubiEngine::HandlePinDigitCandidate(const KeyInputContext& ctx) {
    if (!ctx.allow_learn || !IsWubiComposingState(state_) || raw_code_.find(L'z') != std::wstring::npos) {
        return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    const auto idx_opt = ResolveDigitKeyIndex(ctx.vk);
    if (const auto offset = idx_opt ? PageCandidateOffset(*idx_opt) : std::nullopt) {
        if (PinUserEntry(raw_code_, OriginalCandidateAt(*offset))) {
            RefreshCandidates();
        }
    }
    return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
}

WubiEngine::TransitionOutcome WubiEngine::HandleDeleteOrBlockCandidate(const KeyInputContext& ctx) {
    if (!ctx.allow_learn || !IsWubiComposingState(state_) || raw_code_.find(L'z') != std::wstring::npos) {
        return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
    }
    const auto target_idx = ctx.vk == VK_DELETE ? std::optional{selected_in_page_} : ResolveDigitKeyIndex(ctx.vk);
    if (const auto offset = target_idx ? PageCandidateOffset(*target_idx) : std::nullopt) {
        if (DeleteOrBlockUserOrSystemEntry(raw_code_, OriginalCandidateAt(*offset))) {
            RefreshCandidates();
        }
    }
    return {state_, MakeCurrentStateResult(KeyActionType::UpdateState)};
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

    const EngineState state_before = state_;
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
            std::to_underlying(state_));
    }
    return result;
}

} // namespace qiqi
