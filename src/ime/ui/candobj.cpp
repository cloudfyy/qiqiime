// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/candobj.h"
#include "common/log/logger.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/ui/skinui.h"
#include "ime/engine/candidatequery.h"
#include "common/platform/wubisplit.h"
#include "ime/fsm/fsm.h"
#include <algorithm>
#include <format>
#include <utility>

namespace qiqi {
std::wstring_view PinyinAnnotation(
    std::wstring_view text,
    std::wstring_view raw_candidate) noexcept {
    if (text.size() < 3 ||
        text.back() !=
            kPinyinAnnotationClose) {
        return {};
    }
    const size_t open =
        text.rfind(kPinyinAnnotationOpen);
    const size_t minimum_open =
        raw_candidate.empty()
            ? 1
            : raw_candidate.size();
    if (!raw_candidate.empty() &&
        (!text.starts_with(raw_candidate) ||
         text.size() <= raw_candidate.size())) {
        return {};
    }
    if (open == std::wstring_view::npos ||
        open < minimum_open ||
        open == text.size() - 2) {
        return {};
    }
    return text.substr(
        open + 1,
        text.size() - open - 2);
}

std::wstring_view StripCodeAnnotation(
    std::wstring_view text) noexcept {
    if (text.size() < 3 || text.back() != L')') return text;
    const size_t open = text.rfind(L'(');
    if (open == std::wstring_view::npos || open == 0) return text;
    std::wstring_view code = text.substr(open + 1, text.size() - open - 2);
    if (code.starts_with(L'~')) code.remove_prefix(1);
    if (code.empty() || code.size() > 4) return text;
    if (!std::ranges::all_of(code, [](wchar_t ch) noexcept {
            return ch >= L'a' && ch <= L'y';
        })) {
        return text;
    }
    return text.substr(0, open);
}

namespace {

std::wstring FormatWubiCodeLine(const WubiDecomposition& split, UiLanguage language) {
    auto label = std::format(L"{} {}", LocalizedUiText(language, L"全码", L"Full code"), split.full_code);
    if (split.short_code != L"-") {
        label += std::format(L"  {} {}", LocalizedUiText(language, L"简码", L"Short code"), split.short_code);
    }
    return label;
}

std::wstring FormatWubiDecompositionHint(
    std::wstring_view character, const WubiDecomposition& split, UiLanguage language) {
    const auto text = [language](const wchar_t* zh, const wchar_t* en) noexcept {
        return LocalizedUiText(language, zh, en);
    };
    auto hint = std::format(L"{}: {}  ", text(L"五笔 86 拆字", L"Wubi 86 split"), character);
    for (const wchar_t ch : split.roots) {
        if (ch == L'|') hint += L" + ";
        else hint += (ch == L':' ? L' ' : ch);
    }
    hint += L'\n';
    hint += FormatWubiCodeLine(split, language);
    if (split.selected_roots_only) {
        hint += L"  ";
        hint += text(L"仅展示取码字根", L"Selected roots only");
    } else if (split.taken_positions != L"-") {
        hint += std::format(L"  {} {}", text(L"取根", L"Used roots"), split.taken_positions);
    }
    hint += L'\n';
    hint.append(split.note);
    return hint;
}

std::wstring AccessibleCandidateText(
    std::wstring_view raw_candidate,
    std::wstring_view display) {
    std::wstring text(raw_candidate);
    const std::wstring_view pinyin =
        PinyinAnnotation(
            display,
            raw_candidate);
    if (pinyin.empty()) {
        return text;
    }
    text += L", ";
    size_t reading_start = 0;
    while (reading_start < pinyin.size()) {
        const size_t separator =
            pinyin.find(
                kPinyinAnnotationSeparator,
                reading_start);
        const size_t reading_end =
            separator ==
                    std::wstring_view::npos
                ? pinyin.size()
                : separator;
        text.append(
            pinyin.substr(
                reading_start,
                reading_end -
                    reading_start));
        if (separator ==
            std::wstring_view::npos) {
            break;
        }
        text += L", ";
        reading_start =
            separator +
            kPinyinAnnotationSeparator
                .size();
    }
    return text;
}

} // namespace

CandidateUI::CandidateUI(HINSTANCE instance) noexcept : instance_(instance) {
    RefreshAppearance();
    InitDirect2DAndDirectWrite();
    UpdateDpiAndFont(96);
}

CandidateUI::~CandidateUI() noexcept = default;


STDMETHODIMP CandidateUI::GetDescription(BSTR* pbstrDescription) noexcept {
    if (emoji_search_) return CopyToBstr(EmojiSearchTitle(), pbstrDescription);
    return CopyToBstr(L"QiQi Wubi Candidate List", pbstrDescription);
}

STDMETHODIMP CandidateUI::GetGUID(GUID* pguid) noexcept {
    if (!pguid) {
        return E_INVALIDARG;
    }
    *pguid = kGuidCandidateUIElement;
    return S_OK;
}

STDMETHODIMP CandidateUI::GetUpdatedFlags(DWORD* pdwFlags) noexcept {
    if (!pdwFlags) {
        return E_INVALIDARG;
    }
    *pdwFlags = ui_element_lifecycle_.UpdatedFlags();
    return S_OK;
}

STDMETHODIMP CandidateUI::GetDocumentMgr(ITfDocumentMgr** ppdim) noexcept {
    if (!ppdim) {
        return E_INVALIDARG;
    }
    *ppdim = nullptr;
    if (!ui_element_lifecycle_.DocumentManager()) {
        return E_FAIL;
    }
    *ppdim = ui_element_lifecycle_.DocumentManager();
#pragma warning(suppress : 26447)
    (*ppdim)->AddRef();
    return S_OK;
}

STDMETHODIMP CandidateUI::GetCount(UINT* puCount) noexcept {
    if (!puCount) {
        return E_INVALIDARG;
    }
    *puCount = gsl::narrow_cast<UINT>(all_candidates_.size());
    return S_OK;
}

STDMETHODIMP CandidateUI::GetSelection(UINT* puIndex) noexcept {
    if (!puIndex) {
        return E_INVALIDARG;
    }
    if (all_candidates_.empty()) {
        return S_FALSE;
    }
    const size_t selected_index = std::min(
        current_page_ * page_size_ + selected_in_page_,
        all_candidates_.size() - 1);
    *puIndex = gsl::narrow_cast<UINT>(selected_index);
    return S_OK;
}

STDMETHODIMP CandidateUI::GetString(UINT uIndex, BSTR* pstr) noexcept {
    if (!pstr) {
        return E_INVALIDARG;
    }
    *pstr = nullptr;
    const auto& candidates =
        integrated_candidates_.size() ==
            all_candidates_.size()
        ? integrated_candidates_
        : all_candidates_;
    if (uIndex >= candidates.size()) {
        return E_INVALIDARG;
    }
    return CopyToBstr(gsl::at(candidates, uIndex), pstr);
}

STDMETHODIMP CandidateUI::GetPageIndex(UINT* pIndex, UINT uSize, UINT* puPageCnt) noexcept {
    if (!puPageCnt) {
        return E_INVALIDARG;
    }
    const size_t total_pages =
        ComputeTotalPages(all_candidates_.size(), page_size_);
    *puPageCnt = gsl::narrow_cast<UINT>(total_pages);
    if (!pIndex) {
        return S_OK;
    }
    const std::span<UINT> out_indices(pIndex, uSize);
    const size_t count_to_copy = std::min<size_t>(out_indices.size(), total_pages);
    for (size_t i = 0; i < count_to_copy; ++i) {
        gsl::at(out_indices, i) = gsl::narrow_cast<UINT>(i * page_size_);
    }
    return S_OK;
}

STDMETHODIMP CandidateUI::SetPageIndex(UINT* /*pIndex*/, UINT /*uPageCnt*/) noexcept {
    return S_OK;
}

STDMETHODIMP CandidateUI::GetCurrentPage(UINT* puPage) noexcept {
    if (!puPage) {
        return E_INVALIDARG;
    }
    *puPage = gsl::narrow_cast<UINT>(current_page_);
    return S_OK;
}

void CandidateUI::SetCandidates(std::wstring code,
                                std::vector<std::wstring> all_candidates,
                                size_t page_size,
                                size_t current_page,
                                size_t selected_in_page,
                                ITfDocumentMgr* document_manager,
                                const std::vector<std::wstring>* raw_candidates,
                                bool pinyin_lookup) {
    const size_t effective_page_size = page_size > 0 ? page_size : 5;
    const size_t old_page_count = ComputeTotalPages(all_candidates_.size(), page_size_);
    const size_t old_current_page = current_page_;
    const bool old_previous_page_enabled = IsPageTurnAvailable(false);
    const bool old_next_page_enabled = IsPageTurnAvailable(true);
    const size_t new_page_count = ComputeTotalPages(all_candidates.size(), effective_page_size);
    const size_t previous_global_selection =
        current_page_ * page_size_ + selected_in_page_;
    const size_t new_global_selection =
        current_page * effective_page_size + selected_in_page;
    const bool previous_had_selection = !all_candidates_.empty();
    const bool new_had_selection = !all_candidates.empty();
    std::vector<std::wstring> integrated_candidates;
    integrated_candidates.reserve(all_candidates.size());
    if (raw_candidates &&
        raw_candidates->size() == all_candidates.size()) {
        integrated_candidates = *raw_candidates;
    } else {
        for (const auto& candidate : all_candidates) {
            integrated_candidates.emplace_back(
                StripCodeAnnotation(candidate));
        }
    }
    std::vector<std::wstring> accessible_candidates;
    accessible_candidates.reserve(
        all_candidates.size());
    for (size_t index = 0;
         index < all_candidates.size();
         ++index) {
        const auto& display = gsl::at(all_candidates, index);
        accessible_candidates.push_back(emoji_search_ ? display :
            AccessibleCandidateText(gsl::at(integrated_candidates, index), display));
    }
    const bool integrated_strings_changed =
        integrated_candidates_ != integrated_candidates;
    const bool candidate_tree_changed =
        all_candidates_ != all_candidates ||
        page_size_ != effective_page_size ||
        current_page_ != current_page;
    const bool document_changed =
        ui_element_lifecycle_.DocumentManager() != document_manager;
    const bool count_changed = all_candidates_.size() != all_candidates.size();
    const bool strings_changed =
        integrated_strings_changed;
    const bool page_index_changed =
        page_size_ != effective_page_size || old_page_count != new_page_count;
    const bool page_changed = current_page_ != current_page;
    const bool selection_changed =
        previous_had_selection != new_had_selection ||
        (new_had_selection &&
         std::min(previous_global_selection, all_candidates_.empty()
             ? 0 : all_candidates_.size() - 1) !=
         std::min(new_global_selection, all_candidates.empty()
             ? 0 : all_candidates.size() - 1));
    raw_code_ = std::move(code);
    all_candidates_ = std::move(all_candidates);
    integrated_candidates_ = std::move(integrated_candidates);
    accessible_candidates_ =
        std::move(accessible_candidates);
    page_size_ = effective_page_size;
    current_page_ = current_page;
    selected_in_page_ = selected_in_page;
    pinyin_lookup_ = pinyin_lookup;
    UpdateWubiDecompositionHint();
    ui_element_lifecycle_.SetDocumentManager(document_manager);
    if (candidate_tree_changed) {
        ++accessibility_tree_revision_;
    }
    DWORD changed_flags = 0;
    if (document_changed) changed_flags |= TF_CLUIE_DOCUMENTMGR;
    if (count_changed) changed_flags |= TF_CLUIE_COUNT;
    if (selection_changed) changed_flags |= TF_CLUIE_SELECTION;
    if (strings_changed) changed_flags |= TF_CLUIE_STRING;
    if (page_index_changed) changed_flags |= TF_CLUIE_PAGEINDEX;
    if (page_changed) changed_flags |= TF_CLUIE_CURRENTPAGE;
    ui_element_lifecycle_.MarkCandidateUpdate(changed_flags);

    const auto previous_emoji_tab = std::exchange(previous_emoji_tab_, std::nullopt);
    RefreshPopupLayout();
    if (is_shown_ && hwnd_ && candidate_tree_changed) {
        std::ignore = RaiseAccessibilityStructureChanged();
    }
    if (is_shown_ && hwnd_) {
        if (emoji_search_) {
            const auto current_tab = ActiveEmojiTab();
            if (previous_emoji_tab && *previous_emoji_tab != current_tab) {
                std::ignore = RaiseAccessibilityItemStatusChanged(
                    EmojiTabName(*previous_emoji_tab), EmojiTabName(current_tab));
            }
        } else {
            std::ignore = RaiseAccessibilityPageChanged(
                old_current_page,
                old_page_count,
                old_previous_page_enabled,
                old_next_page_enabled);
        }
    }
    if (is_shown_ && hwnd_ && AccessibleCandidateCount() > 0) {
        if (candidate_tree_changed || selection_changed) {
            std::ignore = RaiseAccessibilityEvent(
                UIA_SelectionItem_ElementSelectedEventId, SelectedPageIndex());
        }
    }
}


void CandidateUI::SetLayout(CandidateLayout layout) {
    if (layout_ == layout) return;
    layout_ = layout;
    RefreshPopupLayout();
}

void CandidateUI::SetShowWubiDecomposition(bool enabled, bool graphic) {
    graphic = enabled && graphic;
    if (show_wubi_decomposition_ == enabled && show_wubi_graphic_ == graphic) return;
    show_wubi_decomposition_ = enabled;
    show_wubi_graphic_ = graphic;
    if (enabled && !wubi_decomposition_index_) {
        const HRESULT loaded = WubiDecompositionIndex::AcquireBundled(wubi_decomposition_index_);
        std::ignore = log::CheckHResult(loaded, "WubiDecomposition::LoadBundled",
            log::Level::warn, {.keyword = log::Keyword::UI});
    } else if (!enabled) {
        wubi_decomposition_index_.reset();
    }
    LoadWubiGlyphPack();
    const bool had_hint = !wubi_decomposition_hint_.empty();
    UpdateWubiDecompositionHint();
    if (had_hint || !wubi_decomposition_hint_.empty()) RefreshPopupLayout();
}

void CandidateUI::UpdateWubiDecompositionHint() {
    if (wubi_decomposition_index_ && !emoji_search_) {
        const auto [start, end] = ComputePageRange(integrated_candidates_.size(), page_size_, current_page_);
        if (selected_in_page_ < end - start) {
            const std::wstring_view character = gsl::at(integrated_candidates_, start + selected_in_page_);
            WubiDecomposition split;
            const HRESULT found = wubi_decomposition_index_->Lookup(character, split);
            if (found == S_OK) {
                wubi_decomposition_hint_ = FormatWubiDecompositionHint(character, split, ui_language_);
                UpdateWubiGlyph(character);
                if (!wubi_shapes_.empty()) {
                    wubi_graphic_code_ = FormatWubiCodeLine(split, ui_language_);
                    if (split.selected_roots_only) {
                        wubi_graphic_code_ += LocalizedUiText(ui_language_,
                            L" · 仅展示取码字根", L" · Selected roots only");
                    }
                }
                return;
            }
            std::ignore = log::CheckHResult(found, "WubiDecomposition::Lookup",
                log::Level::warn, {.keyword = log::Keyword::UI});
        }
    }
    wubi_decomposition_hint_.clear();
    UpdateWubiGlyph({});
}

void CandidateUI::SetEmojiSearch(bool enabled, std::optional<EmojiGroup> group) noexcept {
    if (enabled && emoji_search_ && emoji_group_ != group && !previous_emoji_tab_) {
        previous_emoji_tab_ = ActiveEmojiTab();
    }
    emoji_search_ = enabled;
    emoji_group_ = group;
    if (!enabled) {
        previous_emoji_tab_.reset();
        HideEmojiTabTooltip();
        emoji_user_positioned_ = false;
    }
}

void CandidateUI::SetDisplayPreferences(DisplayPreferences preferences) {
    const ComPtr<CandidateUI> keep_alive(this);
    if (preferences_ == preferences) return;
    preferences_ = preferences;
    HideEmojiTabTooltip();
    RefreshAppearance();
    RefreshPopupLayout();
    if (hwnd_) ApplyDisplayThemeToWindow(hwnd_.Get(), appearance_);
}

void CandidateUI::SetFontPreferences(const CandidateFontPreferences& preferences) {
    const ComPtr<CandidateUI> keep_alive(this);
    if (font_preferences_ == preferences) return;
    font_preferences_ = preferences;
    font_.Reset();
    dwrite_text_format_.Reset();
    RefreshPopupLayout();
}

void CandidateUI::RefreshAppearance() noexcept {
    const auto appearance = ResolveImeSkinAppearance(preferences_, skin_snapshot_);
    appearance_ = appearance.display;
    skin_colors_ = appearance.colors;
}

void CandidateUI::SetSkinSnapshot(const std::optional<ImeSkinSnapshot>& snapshot) noexcept {
    const ComPtr<CandidateUI> keep_alive(this);
    if (skin_snapshot_ == snapshot) return;
    skin_snapshot_ = snapshot;
    HideEmojiTabTooltip();
    RefreshAppearance();
    if (hwnd_) {
        ApplyDisplayThemeToWindow(hwnd_.Get(), appearance_);
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
        if (emoji_search_) RedrawScrollBar();
    }
}

void CandidateUI::SetUiLanguage(UiLanguage lang) {
    if (ui_language_ == lang) return;
    HideEmojiTabTooltip();
    ui_language_ = lang;
    UpdateWubiDecompositionHint();
    RefreshPopupLayout();
    if (is_shown_ && hwnd_) {
        std::ignore = RaiseAccessibilityStructureChanged();
    }
}

} // namespace qiqi
