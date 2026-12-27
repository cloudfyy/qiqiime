// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include <oleauto.h>
#include <uiautomationcore.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <string>

namespace qiqi::test::candidate_cases {

using Microsoft::WRL::ComPtr;

inline std::wstring
ReadAutomationString(
    gsl::not_null<
        IRawElementProviderSimple*>
        provider,
    PROPERTYID property_id,
    bool allow_empty = false) {
    VARIANT value;
    ::VariantInit(&value);
    const auto clear =
        gsl::finally(
            [&]() noexcept {
                std::ignore =
                    ::VariantClear(
                        &value);
            });
    QIQI_TEST_CHECK(
        provider->GetPropertyValue(
            property_id,
            &value) == S_OK);
    if (allow_empty && value.vt == VT_EMPTY) return {};
    QIQI_TEST_CHECK(
        value.vt == VT_BSTR &&
        value.bstrVal);
    return std::wstring(
        value.bstrVal);
}

inline bool
ReadAutomationBool(
    gsl::not_null<
        IRawElementProviderSimple*>
        provider,
    PROPERTYID property_id) {
    VARIANT value;
    ::VariantInit(&value);
    const auto clear =
        gsl::finally(
            [&]() noexcept {
                std::ignore =
                    ::VariantClear(
                        &value);
            });
    QIQI_TEST_CHECK(
        provider->GetPropertyValue(
            property_id,
            &value) == S_OK);
    QIQI_TEST_CHECK(
        value.vt == VT_BOOL);
    return value.boolVal ==
        VARIANT_TRUE;
}

inline ComPtr<
    IRawElementProviderSimple>
AsAutomationSimple(
    gsl::not_null<
        IRawElementProviderFragment*>
        fragment) {
    ComPtr<
        IRawElementProviderSimple>
        simple;
    QIQI_TEST_CHECK(
        fragment->QueryInterface(
            IID_PPV_ARGS(
                &simple)) == S_OK &&
        simple);
    return simple;
}

inline std::wstring
ReadAutomationId(
    gsl::not_null<
        IRawElementProviderFragment*>
        fragment) {
    return ReadAutomationString(
        AsAutomationSimple(
            fragment)
            .Get(),
        UIA_AutomationIdPropertyId);
}

inline std::wstring
ReadAutomationName(
    gsl::not_null<
        IRawElementProviderFragment*>
        fragment) {
    return ReadAutomationString(
        AsAutomationSimple(
            fragment)
            .Get(),
        UIA_NamePropertyId);
}

inline std::wstring ReadAutomationHelpText(
    gsl::not_null<IRawElementProviderFragment*> fragment) {
    return ReadAutomationString(AsAutomationSimple(fragment).Get(), UIA_HelpTextPropertyId, true);
}

inline long
ReadAutomationRuntimeChild(
    gsl::not_null<
        IRawElementProviderFragment*>
        fragment) {
    SAFEARRAY* runtime_id =
        nullptr;
    QIQI_TEST_CHECK(
        fragment->GetRuntimeId(
            &runtime_id) == S_OK &&
        runtime_id);
    const auto destroy_runtime_id =
        gsl::finally(
            [&]() noexcept {
                if (!runtime_id) {
                    return;
                }
                QIQI_TEST_CHECK_CLEANUP(
                    ::SafeArrayDestroy(
                        runtime_id) ==
                    S_OK);
                runtime_id =
                    nullptr;
            });
    LONG index = 2;
    long child_id = 0;
    QIQI_TEST_CHECK(
        ::SafeArrayGetElement(
            runtime_id,
            &index,
            &child_id) ==
        S_OK);
    return child_id;
}

} // namespace qiqi::test::candidate_cases
