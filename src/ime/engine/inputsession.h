// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgtypes.h"
#include "ime/engine/candidatequery.h"
#include "ime/fsm/types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

class InputSession final {
public:
    static constexpr size_t kDefaultPageSize = 5;

    InputSession() noexcept = default;

    EngineState State() const noexcept { return state_; }
    void SetState(EngineState state) noexcept { state_ = state; }
    bool IsChineseMode() const noexcept { return state_ != EngineState::English; }
    void SetChineseMode(bool enabled) noexcept;
    void ToggleChineseMode() noexcept { SetChineseMode(!IsChineseMode()); }
    bool IsComposing() const noexcept { return IsComposingState(state_); }
    bool IsTempEnglishMode() const noexcept { return state_ == EngineState::TempEnglish; }
    bool IsPinyinLookupMode() const noexcept { return state_ == EngineState::PinyinLookup; }

    bool IsFullWidthMode() const noexcept { return full_width_mode_; }
    void SetFullWidthMode(bool enabled) noexcept { full_width_mode_ = enabled; }
    void ToggleFullWidthMode() noexcept { full_width_mode_ = !full_width_mode_; }
    bool IsChinesePunctuation() const noexcept { return chinese_punctuation_; }
    void SetChinesePunctuation(bool enabled) noexcept { chinese_punctuation_ = enabled; }
    void ToggleChinesePunctuation() noexcept {
        chinese_punctuation_ = !chinese_punctuation_;
    }

    bool SingleCharacterMode() const noexcept { return single_character_mode_; }
    bool FullCodePractice() const noexcept { return full_code_practice_; }
    OutputConversion OutputMode() const noexcept { return output_conversion_; }
    CharacterSetFilter CharacterSet() const noexcept {
        return character_set_filter_;
    }
    void SetCandidateSettings(
        bool single_character,
        bool full_code_practice,
        OutputConversion output_conversion,
        CharacterSetFilter character_set_filter) noexcept;

    const std::wstring& RawCode() const noexcept { return raw_code_; }
    void SetRawCode(std::wstring code) noexcept;
    void AppendRawCode(wchar_t character) { raw_code_.push_back(character); }
    bool PopRawCode() noexcept;

    const std::vector<std::wstring>& AllCandidates() const noexcept {
        return candidates_.submitted_candidates;
    }
    const std::vector<std::wstring>& AllDisplayCandidates() const noexcept {
        return candidates_.display_candidates;
    }
    const std::vector<CandidateIdentity>&
    AllCandidateIdentities() const noexcept {
        return candidates_.candidate_identities;
    }
    const CandidateQueryStats&
    CandidateStats() const noexcept {
        return candidates_.stats;
    }
    void SetCandidates(CandidateSnapshot candidates) noexcept;
    CandidateSnapshot TakeCandidates() noexcept;
    void RestoreCandidates(
        CandidateSnapshot candidates,
        size_t current_page,
        size_t selected_in_page) noexcept;

    size_t PageSize() const noexcept { return page_size_; }
    void SetPageSize(size_t page_size) noexcept;
    size_t CurrentPage() const noexcept { return current_page_; }
    size_t SelectedInPage() const noexcept { return selected_in_page_; }
    size_t TotalPages() const noexcept;
    std::vector<std::wstring> CurrentPageCandidates() const;
    std::optional<size_t> PageCandidateOffset(size_t index_in_page) const noexcept;
    const std::wstring& CandidateAt(size_t offset) const;
    const std::wstring& OriginalCandidateAt(size_t offset) const noexcept;
    const CandidateIdentity& CandidateIdentityAt(
        size_t offset) const noexcept;
    const std::wstring* CurrentSelectedCandidate() const noexcept;
    std::wstring CurrentSelectedCandidateOrRaw() const;
    std::wstring_view SelectedPhraseCharacter(bool last) const noexcept;

    bool SelectCandidate(size_t global_index) noexcept;
    void SelectPreviousCandidate() noexcept;
    void SelectNextCandidate() noexcept;
    void SelectPreviousPage() noexcept;
    void SelectNextPage() noexcept;

    std::wstring_view ResolveChinesePunctuation(
        uint32_t vk, bool shift_down) noexcept;
    void ClearComposition() noexcept;
    void Reset() noexcept;

private:
    CandidateSnapshot candidates_;
    std::wstring raw_code_;
    size_t page_size_ = kDefaultPageSize;
    size_t current_page_ = 0;
    size_t selected_in_page_ = 0;
    bool single_character_mode_ = false;
    bool full_code_practice_ = false;
    OutputConversion output_conversion_ = OutputConversion::Off;
    CharacterSetFilter character_set_filter_ =
        CharacterSetFilter::AllUnicode;
    bool full_width_mode_ = false;
    bool chinese_punctuation_ = true;
    bool double_quote_open_ = false;
    bool single_quote_open_ = false;
    EngineState state_ = EngineState::Idle;
};

} // namespace qiqi
