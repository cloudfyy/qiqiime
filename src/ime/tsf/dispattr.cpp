// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/tsf/dispattr.h"
#include "common/support/comobj.h"
#include "common/support/guids.h"
#include "common/log/logger.h"
#include "common/support/RAII.h"

#include <oleauto.h>
#include <wrl/client.h>

namespace qiqi {

using Microsoft::WRL::ComPtr;

QiQiDisplayAttributeInfo::QiQiDisplayAttributeInfo(
    CompositionUnderlineStyle style, bool bold_line) noexcept
    : attr_(BuildAttribute(style, bold_line)) {}

STDMETHODIMP QiQiDisplayAttributeInfo::GetGUID(GUID* pguid) noexcept {
    if (!pguid) {
        return E_INVALIDARG;
    }
    *pguid = kGuidDisplayAttributeInput;
    return S_OK;
}

STDMETHODIMP QiQiDisplayAttributeInfo::GetDescription(BSTR* pbstrDesc) noexcept {
    return CopyToBstr(L"QiQi Wubi Composition Underline", pbstrDesc);
}

STDMETHODIMP QiQiDisplayAttributeInfo::GetAttributeInfo(TF_DISPLAYATTRIBUTE* pda) noexcept {
    if (!pda) {
        return E_INVALIDARG;
    }
    *pda = attr_;
    return S_OK;
}

STDMETHODIMP QiQiDisplayAttributeInfo::SetAttributeInfo(const TF_DISPLAYATTRIBUTE* pda) noexcept {
    if (!pda) {
        return E_INVALIDARG;
    }
    attr_ = *pda;
    QIQI_LOG_DEBUG("QiQiDisplayAttributeInfo::SetAttributeInfo updated (lsStyle={}, fBoldLine={})",
                   static_cast<unsigned int>(attr_.lsStyle), attr_.fBoldLine != FALSE);
    return S_OK;
}

STDMETHODIMP QiQiDisplayAttributeInfo::Reset() noexcept {
    attr_ = BuildAttribute();
    QIQI_LOG_DEBUG("QiQiDisplayAttributeInfo::Reset restored default underline attribute");
    return S_OK;
}

// QiQiEnumDisplayAttributeInfo
QiQiEnumDisplayAttributeInfo::QiQiEnumDisplayAttributeInfo(
    ULONG index, CompositionUnderlineStyle style, bool bold_line) noexcept
    : index_(index), style_(style), bold_line_(bold_line) {}

STDMETHODIMP QiQiEnumDisplayAttributeInfo::Clone(IEnumTfDisplayAttributeInfo** ppEnum) noexcept {
    const HRESULT hr = CreateComObjectToOut<QiQiEnumDisplayAttributeInfo>(
        ppEnum, index_, style_, bold_line_);
    if (FAILED(hr) && ppEnum != nullptr) {
        QIQI_LOG_ERROR("QiQiEnumDisplayAttributeInfo::Clone failed with E_OUTOFMEMORY");
    }
    return hr;
}

STDMETHODIMP QiQiEnumDisplayAttributeInfo::Next(
    ULONG ulCount, ITfDisplayAttributeInfo** rgInfo, ULONG* pcFetched) noexcept {
    if (!rgInfo) {
        return E_INVALIDARG;
    }
    *rgInfo = nullptr;
    if (ulCount == 0) {
        if (pcFetched) *pcFetched = 0;
        return S_OK;
    }
    if (index_ >= 1) {
        if (pcFetched) *pcFetched = 0;
        return S_FALSE;
    }
    if (FAILED(CreateComObjectToOut<QiQiDisplayAttributeInfo>(rgInfo, style_, bold_line_))) {
        QIQI_LOG_ERROR("QiQiEnumDisplayAttributeInfo::Next failed to allocate QiQiDisplayAttributeInfo");
        if (pcFetched) *pcFetched = 0;
        return E_OUTOFMEMORY;
    }
    ++index_;
    QIQI_LOG_TRACE("QiQiEnumDisplayAttributeInfo::Next fetched display attribute (ulCount={})", ulCount);
    if (pcFetched) {
        *pcFetched = 1;
    }
    return (ulCount == 1) ? S_OK : S_FALSE;
}

STDMETHODIMP QiQiEnumDisplayAttributeInfo::Reset() noexcept {
    index_ = 0;
    QIQI_LOG_TRACE("QiQiEnumDisplayAttributeInfo::Reset");
    return S_OK;
}

STDMETHODIMP QiQiEnumDisplayAttributeInfo::Skip(ULONG ulCount) noexcept {
    index_ += ulCount;
    QIQI_LOG_TRACE("QiQiEnumDisplayAttributeInfo::Skip(ulCount={}, new_index={})", ulCount, index_);
    return (index_ <= 1) ? S_OK : S_FALSE;
}

} // namespace qiqi
