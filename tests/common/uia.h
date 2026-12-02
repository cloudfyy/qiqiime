// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/support/RAII.h"

#include <UIAutomation.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <string>
#include <string_view>
#include <tuple>

namespace qiqi::test {

inline std::wstring UiaStringProperty(
    HWND window,
    PROPERTYID property) {
    Microsoft::WRL::ComPtr<IUIAutomation>
        automation;
    QIQI_TEST_CHECK(
        ::CoCreateInstance(
            CLSID_CUIAutomation,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&automation)) ==
            S_OK &&
        automation);
    Microsoft::WRL::ComPtr<IUIAutomationElement>
        element;
    QIQI_TEST_CHECK(
        automation->ElementFromHandle(
            window,
            element.GetAddressOf()) ==
            S_OK &&
        element);
    VARIANT value;
    ::VariantInit(&value);
    const auto clear = gsl::finally(
        [&value]() noexcept {
            std::ignore =
                ::VariantClear(&value);
        });
    QIQI_TEST_CHECK(
        element->GetCurrentPropertyValue(
            property,
            &value) == S_OK);
    if (value.vt != VT_BSTR) return {};
    if (!value.bstrVal) return {};
    return {
        value.bstrVal,
        gsl::narrow_cast<size_t>(
            ::SysStringLen(value.bstrVal))};
}

inline bool UiaSubtreeHasName(
    HWND window,
    std::wstring_view name) {
    Microsoft::WRL::ComPtr<IUIAutomation>
        automation;
    QIQI_TEST_CHECK(
        ::CoCreateInstance(
            CLSID_CUIAutomation,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&automation)) ==
            S_OK &&
        automation);
    Microsoft::WRL::ComPtr<IUIAutomationElement>
        root;
    QIQI_TEST_CHECK(
        automation->ElementFromHandle(
            window,
            root.GetAddressOf()) ==
            S_OK &&
        root);
    const ScopedBstr expected(
        ::SysAllocStringLen(
            name.data(),
            gsl::narrow_cast<UINT>(
                name.size())));
    QIQI_TEST_CHECK(expected);
    VARIANT expected_value;
    ::VariantInit(&expected_value);
    expected_value.vt = VT_BSTR;
    expected_value.bstrVal =
        expected.Get();
    Microsoft::WRL::ComPtr<IUIAutomationCondition>
        condition;
    QIQI_TEST_CHECK(
        automation->CreatePropertyCondition(
            UIA_NamePropertyId,
            expected_value,
            condition.GetAddressOf()) ==
            S_OK &&
        condition);
    Microsoft::WRL::ComPtr<IUIAutomationElement>
        match;
    QIQI_TEST_CHECK(
        root->FindFirst(
            TreeScope_Subtree,
            condition.Get(),
            match.GetAddressOf()) ==
            S_OK);
    return match != nullptr;
}

} // namespace qiqi::test
