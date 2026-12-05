// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/inputsession.h"

#include "ime/engine/dictdetail.h"
#include "ime/fsm/keymap.h"
#include "ime/fsm/pagination.h"

#include <windows.h>
#include <gsl/gsl>
#include <algorithm>
#include <span>
#include <type_traits>
#include <utility>

namespace qiqi {
namespace {

static_assert(std::is_nothrow_move_assignable_v<CandidateSnapshot>);

void ValidateCandidateSnapshot(const CandidateSnapshot& candidates) noexcept {
    Expects(
        candidates.original_candidates.size() ==
        candidates.submitted_candidates.size());
    Expects(
        candidates.display_candidates.size() ==
        candidates.submitted_candidates.size());
    Expects(
        candidates.candidate_identities.size() ==
        candidates.submitted_candidates.size());
}

void ValidateCandidatePosition(
    const CandidateSnapshot& candidates,
    size_t page_size,
    size_t current_page,
    size_t selected_in_page) noexcept {
    const auto [start, end] = ComputePageRange(
        candidates.submitted_candidates.size(),
        page_size,
        current_page);
    if (candidates.submitted_candidates.empty()) {
        Expects(current_page == 0);
        Expects(selected_in_page == 0);
        return;
    }
    Expects(start < end);
    Expects(selected_in_page < end - start);
}

} // namespace

void InputSession::SetChineseMode(bool enabled) noexcept {
    if (enabled) {
        if (state_ == EngineState::English) {
            state_ = EngineState::Idle;
        }
        return;
    }
    Reset();
    state_ = EngineState::English;
}

void InputSession::SetCandidateSettings(
    bool single_character,
    bool full_code_practice,
    OutputConversion output_conversion,
    CharacterSetFilter character_set_filter) noexcept {
    single_character_mode_ = single_character;
    full_code_practice_ = full_code_practice;
    output_conversion_ = output_conversion;
    character_set_filter_ =
        character_set_filter;
}

void InputSession::SetRawCode(std::wstring code) noexcept {
    raw_code_ = std::move(code);
}

bool InputSession::PopRawCode() noexcept {
    if (raw_code_.empty()) {
        return false;
    }
    raw_code_.pop_back();
    return true;
}

void InputSession::SetCandidates(CandidateSnapshot candidates) noexcept {
    ValidateCandidateSnapshot(candidates);
    candidates_ = std::move(candidates);
    current_page_ = 0;
    selected_in_page_ = 0;
}

CandidateSnapshot InputSession::TakeCandidates() noexcept {
    CandidateSnapshot candidates = std::move(candidates_);
    candidates_ = {};
    current_page_ = 0;
    selected_in_page_ = 0;
    return candidates;
}

void InputSession::RestoreCandidates(
    CandidateSnapshot candidates,
    size_t current_page,
    size_t selected_in_page) noexcept {
    ValidateCandidateSnapshot(candidates);
    ValidateCandidatePosition(
        candidates, page_size_, current_page, selected_in_page);
    candidates_ = std::move(candidates);
    current_page_ = current_page;
    selected_in_page_ = selected_in_page;
}

void InputSession::SetPageSize(size_t page_size) noexcept {
    page_size_ = std::clamp<size_t>(page_size, 1, 9);
    current_page_ = 0;
    selected_in_page_ = 0;
}

size_t InputSession::TotalPages() const noexcept {
    return ComputeTotalPages(candidates_.submitted_candidates.size(), page_size_);
}

std::vector<std::wstring> InputSession::CurrentPageCandidates() const {
    const auto [start, end] = ComputePageRange(
        candidates_.submitted_candidates.size(), page_size_, current_page_);
    if (start >= end) {
        return {};
    }
    const std::span<const std::wstring> candidates(
        candidates_.submitted_candidates);
    const auto page = candidates.subspan(start, end - start);
    return std::vector<std::wstring>(page.begin(), page.end());
}

std::optional<size_t> InputSession::PageCandidateOffset(
    size_t index_in_page) const noexcept {
    const auto [start, end] = ComputePageRange(
        candidates_.submitted_candidates.size(), page_size_, current_page_);
    return index_in_page < end - start
        ? std::optional{start + index_in_page}
        : std::nullopt;
}

const std::wstring& InputSession::CandidateAt(size_t offset) const {
    return gsl::at(candidates_.submitted_candidates, offset);
}

const std::wstring& InputSession::OriginalCandidateAt(size_t offset) const noexcept {
    return gsl::at(
        candidates_.original_candidates.empty()
            ? candidates_.submitted_candidates
            : candidates_.original_candidates,
        offset);
}

const CandidateIdentity& InputSession::CandidateIdentityAt(
    size_t offset) const noexcept {
    return gsl::at(
        candidates_.candidate_identities,
        offset);
}

const std::wstring* InputSession::CurrentSelectedCandidate() const noexcept {
    const auto [start, end] = ComputePageRange(
        candidates_.submitted_candidates.size(), page_size_, current_page_);
    if (start >= end) {
        return nullptr;
    }
    return &gsl::at(
        candidates_.submitted_candidates,
        start + std::min(selected_in_page_, end - start - 1));
}

std::wstring InputSession::CurrentSelectedCandidateOrRaw() const {
    const auto* candidate = CurrentSelectedCandidate();
    return candidate ? *candidate : raw_code_;
}

std::wstring_view InputSession::SelectedPhraseCharacter(
    bool last) const noexcept {
    const auto* candidate = CurrentSelectedCandidate();
    if (!candidate) {
        return {};
    }
    std::wstring_view character(*candidate);
    const size_t first_units =
        dictdetail::LeadingUtf16CodepointUnits(character);
    if (character.size() <= first_units) {
        return {};
    }

    if (last) {
        const size_t end = character.size() - 1;
        const bool pair =
            IS_LOW_SURROGATE(character.back()) &&
            IS_HIGH_SURROGATE(gsl::at(character, end - 1));
        character.remove_prefix(end - (pair ? 1u : 0u));
    } else {
        character.remove_suffix(character.size() - first_units);
    }
    return dictdetail::IsSingleUtf16Codepoint(character)
        ? character
        : std::wstring_view{};
}

bool InputSession::SelectCandidate(size_t global_index) noexcept {
    if (page_size_ == 0 ||
        global_index >= candidates_.submitted_candidates.size()) {
        return false;
    }
    current_page_ = global_index / page_size_;
    selected_in_page_ = global_index % page_size_;
    return true;
}

void InputSession::SelectPreviousCandidate() noexcept {
    if (selected_in_page_ > 0) {
        --selected_in_page_;
        return;
    }
    if (current_page_ > 0) {
        --current_page_;
        const auto [start, end] = ComputePageRange(
            candidates_.submitted_candidates.size(),
            page_size_,
            current_page_);
        selected_in_page_ =
            start < end ? end - start - 1 : 0;
    }
}

void InputSession::SelectNextCandidate() noexcept {
    const auto [start, end] = ComputePageRange(
        candidates_.submitted_candidates.size(),
        page_size_,
        current_page_);
    if (start < end && selected_in_page_ + 1 < end - start) {
        ++selected_in_page_;
        return;
    }
    if (current_page_ + 1 < TotalPages()) {
        ++current_page_;
        selected_in_page_ = 0;
    }
}

void InputSession::SelectPreviousPage() noexcept {
    if (current_page_ > 0) {
        --current_page_;
        selected_in_page_ = 0;
    }
}

void InputSession::SelectNextPage() noexcept {
    if (current_page_ + 1 < TotalPages()) {
        ++current_page_;
        selected_in_page_ = 0;
    }
}

std::wstring_view InputSession::ResolveChinesePunctuation(
    uint32_t vk,
    bool shift_down) noexcept {
    if (vk == VK_OEM_7) {
        if (shift_down) {
            const std::wstring_view quote =
                double_quote_open_ ? L"”" : L"“";
            double_quote_open_ = !double_quote_open_;
            return quote;
        }
        const std::wstring_view quote =
            single_quote_open_ ? L"’" : L"‘";
        single_quote_open_ = !single_quote_open_;
        return quote;
    }
    return MapChinesePunctuation(vk, shift_down).value_or(L"");
}

void InputSession::ClearComposition() noexcept {
    raw_code_.clear();
    candidates_ = {};
    current_page_ = 0;
    selected_in_page_ = 0;
}

void InputSession::Reset() noexcept {
    ClearComposition();
    state_ = StateAfterCompositionReset(state_);
}

} // namespace qiqi
