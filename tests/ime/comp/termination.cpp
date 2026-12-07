// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/tsf/trace.h"
#include "common/support.h"
#include "ime/comp/finish.h"
#include "ime/comp/tests.h"
#include "ime/tsf/mocks.h"
#include <array>
#include <memory>
#include <stdexcept>
#include <vector>

namespace qiqi::test {
namespace {

enum class Event { Range, Check, Property, Clear, Reset };

void TestTerminationCompletion() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    enum class Outcome {
        Normal, Inactive, RangeFailure, NullRange, PropertyFailure, ClearFailure,
        ReplaceRange, ReplaceProperty, ReplaceClear, StaleRange, NullNotification, MissingContext,
    };
    constexpr std::array outcomes{
        Outcome::Normal, Outcome::Inactive, Outcome::RangeFailure, Outcome::NullRange,
        Outcome::PropertyFailure, Outcome::ClearFailure, Outcome::ReplaceRange,
        Outcome::ReplaceProperty, Outcome::ReplaceClear, Outcome::StaleRange,
        Outcome::NullNotification, Outcome::MissingContext,
    };
    const auto objects_before = g_com_object_count.load();
    size_t cases = 0;
    for (const bool empty_text : {false, true}) {
        for (const auto outcome : outcomes) {
            const auto context = MakeComObject<MockTfContext>();
            context->range_->text_ = empty_text ? L"" : L"preedit";
            const auto composition = MakeComObject<MockTfComposition>(context->range_);
            const auto replacement = MakeComObject<MockTfComposition>(MakeComObject<MockTfRange>());
            CompositionLifecycleState state(541);
            state.SetActive(outcome != Outcome::Inactive);
            if (outcome != Outcome::MissingContext) state.SetContext(context);
            state.SetComposition(composition);
            const EditSessionTicket original{state.Epoch(), state.Context().Get()};
            composition->fail_get_range_ = outcome == Outcome::RangeFailure;
            composition->return_null_range_ = outcome == Outcome::NullRange;
            context->get_property_result_ = outcome == Outcome::PropertyFailure ? E_ACCESSDENIED : S_OK;
            context->prop_->clear_result_ = outcome == Outcome::ClearFailure ? E_ACCESSDENIED : S_OK;
            const bool queried = outcome != Outcome::NullNotification && outcome != Outcome::MissingContext;
            const bool got_range = queried && outcome != Outcome::RangeFailure && outcome != Outcome::NullRange;
            std::vector<Event> events;
            composition->get_range_observer_ = [&](ITfRange** output) {
                events.push_back(Event::Range);
                QIQI_TEST_CHECK(output && !*output && !state.Composition() &&
                                state.Context().Get() == context.Get() &&
                                composition->AddRef() == 3 && composition->Release() == 2 &&
                                context->AddRef() == 4 && context->Release() == 3);
                if (outcome == Outcome::ReplaceRange) state.SetComposition(replacement);
                if (outcome == Outcome::StaleRange) state.InvalidateContext();
            };
            context->get_property_observer_ = [&](REFGUID guid, ITfProperty** output) {
                events.push_back(Event::Property);
                QIQI_TEST_CHECK(IsEqualGUID(guid, GUID_PROP_ATTRIBUTE) && output && !*output);
                if (outcome == Outcome::ReplaceProperty) state.SetComposition(replacement);
            };
            context->prop_->clear_callback_ = [&](TfEditCookie ec) {
                events.push_back(Event::Clear);
                QIQI_TEST_CHECK(ec == 547);
                if (outcome == Outcome::ReplaceClear) state.SetComposition(replacement);
            };
            unsigned int checks_seen = 0;
            unsigned int resets_seen = 0;
            QIQI_TEST_CHECK(CompleteCurrentCompositionTermination(
                547, outcome == Outcome::NullNotification ? nullptr : composition.Get(), state,
                [&, checks = std::make_unique<unsigned int>(0)](EditSessionTicket ticket) {
                    checks_seen = ++*checks;
                    events.push_back(Event::Check);
                    const ULONG composition_refs = composition->AddRef();
                    composition->Release();
                    const ULONG references = got_range && composition_refs == 3 ? 3UL : 2UL;
                    QIQI_TEST_CHECK(ticket.target == original.target && ticket.epoch.context == original.epoch.context &&
                                    ticket.epoch.activation == original.epoch.activation &&
                                    context->range_->AddRef() == references + 1 &&
                                    context->range_->Release() == references);
                    return state.IsCurrent(ticket) && !state.Composition();
                },
                [&, resets = std::make_unique<unsigned int>(0)] {
                    resets_seen = ++*resets;
                    events.push_back(Event::Reset);
                    // Branch-local cleanup owners must be gone before the actual reset.
                    QIQI_TEST_CHECK(context->AddRef() == (outcome == Outcome::MissingContext ? 2UL : 3UL) &&
                                    context->Release() == (outcome == Outcome::MissingContext ? 1UL : 2UL) &&
                                    composition->AddRef() == (queried ? 2UL : 3UL) &&
                                    composition->Release() == (queried ? 1UL : 2UL) &&
                                    context->range_->AddRef() == 3 && context->range_->Release() == 2);
                    state.InvalidateContext();
                    state.ClearContext();
                    state.ClearComposition();
                }) == S_OK);
            std::vector<Event> expected;
            if (!queried) {
                expected = {Event::Reset};
            } else if (!got_range) {
                expected = {Event::Range, Event::Check, Event::Reset};
            } else if (outcome == Outcome::Inactive || outcome == Outcome::ReplaceRange || outcome == Outcome::StaleRange) {
                expected = {Event::Range, Event::Check, Event::Check};
            } else if (outcome == Outcome::PropertyFailure) {
                expected = {Event::Range, Event::Check, Event::Property, Event::Check, Event::Reset};
            } else if (outcome == Outcome::ReplaceProperty) {
                expected = {Event::Range, Event::Check, Event::Property, Event::Check, Event::Check};
            } else {
                expected = {Event::Range, Event::Check, Event::Property, Event::Check, Event::Clear, Event::Check};
                if (outcome != Outcome::ReplaceClear) expected.push_back(Event::Reset);
            }
            unsigned int expected_checks = 0;
            unsigned int expected_resets = 0;
            unsigned int expected_clears = 0;
            if (queried && expected.back() == Event::Reset) {
                expected.insert(expected.end() - 1, Event::Check);
            }
            for (const auto event : expected) {
                if (event == Event::Check) ++expected_checks;
                if (event == Event::Reset) ++expected_resets;
                if (event == Event::Clear) ++expected_clears;
            }
            const bool replaced = outcome == Outcome::ReplaceRange || outcome == Outcome::ReplaceProperty || outcome == Outcome::ReplaceClear;
            QIQI_TEST_CHECK(events == expected && checks_seen == expected_checks && resets_seen == expected_resets &&
                            state.Composition().Get() == (replaced ? replacement.Get() : nullptr) &&
                            context->prop_->clear_calls_ == expected_clears &&
                            context->range_->text_ == (empty_text ? L"" : L"preedit") &&
                            context->range_->set_text_calls_ == 0 && composition->end_composition_calls_ == 0 &&
                            context->request_edit_session_calls_ == 0 && !replacement->ended_ &&
                            !state.Cleanups().HasPending(context.Get(), GUID_NULL));
            ++cases;
        }
    }
    QIQI_TEST_CHECK(cases == 24 && g_com_object_count.load() == objects_before);

    const auto removed_context = MakeComObject<MockTfContext>();
    const auto removed_composition = MakeComObject<MockTfComposition>(removed_context->range_);
    const auto removed = ClearTerminatedCompositionInSession(
        547, gsl::not_null<ITfContext*>(removed_context.Get()),
        gsl::not_null<ITfComposition*>(removed_composition.Get()), []() noexcept { return true; },
        MakeCompositionExitPolicy(CompositionExitReason::ContextRemoved));
    QIQI_TEST_CHECK(removed.may_reset && !removed.range &&
                    !removed.outcome.range && !removed.outcome.text &&
                    !removed.outcome.display_attribute && !removed.outcome.end_composition &&
                    removed_composition->get_range_calls_ == 0);
}

void TestTerminationDiscardPolicy() {
    const TsfTestCaseTrace trace(__func__);
    enum class Outcome { Normal, Empty, Denied, RangeFailure, NullRange, Inactive, StaleRange, ReplaceRange, ReplaceWrite, Duplicate };
    for (const bool discard : {false, true}) {
        for (const auto outcome : {Outcome::Normal, Outcome::Empty, Outcome::Denied, Outcome::RangeFailure,
                                  Outcome::NullRange, Outcome::Inactive, Outcome::StaleRange,
                                  Outcome::ReplaceRange, Outcome::ReplaceWrite, Outcome::Duplicate}) {
            const auto context = MakeComObject<MockTfContext>();
            context->range_->text_ = outcome == Outcome::Empty ? L"" : L"preedit";
            context->range_->set_text_result_ = outcome == Outcome::Denied ? E_ACCESSDENIED : S_OK;
            const auto composition = MakeComObject<MockTfComposition>(context->range_);
            const auto replacement_range = MakeComObject<MockTfRange>();
            replacement_range->text_ = L"replacement";
            const auto replacement = MakeComObject<MockTfComposition>(replacement_range);
            composition->get_range_result_ = outcome == Outcome::RangeFailure ? E_ACCESSDENIED : S_OK;
            composition->return_null_range_ = outcome == Outcome::NullRange;
            CompositionLifecycleState state(571);
            state.SetActive(outcome != Outcome::Inactive);
            state.SetContext(context);
            state.SetComposition(composition);
            composition->get_range_callback_ = [&] {
                if (outcome == Outcome::StaleRange) state.InvalidateContext();
                if (outcome == Outcome::ReplaceRange) state.SetComposition(replacement);
            };
            const auto is_current = [&](EditSessionTicket ticket) noexcept {
                return state.IsCurrent(ticket) && !state.Composition();
            };
            unsigned int resets = 0;
            const auto reset = [&] {
                ++resets;
                state.InvalidateContext();
                state.ClearContext();
                state.ClearComposition();
            };
            context->range_->set_text_callback_ = [&] {
                if (outcome == Outcome::ReplaceWrite) state.SetComposition(replacement);
                if (outcome == Outcome::Duplicate) {
                    QIQI_TEST_CHECK(HandleCompositionTermination(
                        577, composition.Get(), state, 571, GUID_NULL, is_current, reset,
                        MakeCompositionExitPolicy(
                            CompositionExitReason::HostTermination,
                            CompositionCleanupMode::DiscardText)) == S_OK);
                }
            };
            const HRESULT expected_hr = !discard ? S_OK :
                outcome == Outcome::Denied || outcome == Outcome::RangeFailure ? E_ACCESSDENIED :
                outcome == Outcome::NullRange ? E_UNEXPECTED : S_OK;
            QIQI_TEST_CHECK(HandleCompositionTermination(
                577, composition.Get(), state, 571, GUID_NULL, is_current, reset,
                MakeCompositionExitPolicy(
                    CompositionExitReason::HostTermination,
                    discard ? CompositionCleanupMode::DiscardText :
                              CompositionCleanupMode::PreserveText)) == expected_hr);
            const bool writes = discard && outcome != Outcome::RangeFailure && outcome != Outcome::NullRange &&
                outcome != Outcome::Inactive && outcome != Outcome::StaleRange && outcome != Outcome::ReplaceRange;
            const bool replaced = outcome == Outcome::ReplaceRange || (writes && outcome == Outcome::ReplaceWrite);
            const bool reset_expected = !replaced && outcome != Outcome::Inactive && outcome != Outcome::StaleRange;
            QIQI_TEST_CHECK(context->range_->set_text_calls_ == (writes ? 1u : 0u));
            QIQI_TEST_CHECK(context->range_->text_ ==
                (outcome == Outcome::Empty || (writes && outcome != Outcome::Denied) ? L"" : L"preedit"));
            if (writes) QIQI_TEST_CHECK(context->range_->last_set_text_cookie_ == 577);
            QIQI_TEST_CHECK(resets == (reset_expected ? 1u : 0u) &&
                            state.Composition().Get() == (replaced ? replacement.Get() : nullptr));
            QIQI_TEST_CHECK(replacement_range->text_ == L"replacement" && replacement_range->set_text_calls_ == 0 &&
                            composition->end_composition_calls_ == 0 && context->request_edit_session_calls_ == 0);
            context->range_->set_text_callback_ = {};
        }
    }
}

void TestTerminationRangeStateGuards() {
    const TsfTestCaseTrace trace(__func__);
    enum class Effect { QueryFailure, ReplaceBefore, RemoveBefore, ReplaceAfter, RemoveAfter };
    for (const auto effect : {Effect::QueryFailure, Effect::ReplaceBefore, Effect::RemoveBefore,
                             Effect::ReplaceAfter, Effect::RemoveAfter}) {
        const auto context = MakeComObject<MockTfContext>();
        context->range_->text_ = L"preedit";
        const auto composition = MakeComObject<MockTfComposition>(context->range_);
        const auto replacement_range = MakeComObject<MockTfRange>();
        replacement_range->text_ = L"replacement";
        const auto replacement = MakeComObject<MockTfComposition>(replacement_range);
        CompositionLifecycleState state(579);
        state.SetActive(true);
        state.SetContext(context);
        state.SetComposition(composition);
        context->range_->is_empty_result_ = effect == Effect::QueryFailure ? E_ACCESSDENIED : S_OK;
        context->range_->is_empty_callback_ = [&]() noexcept {
            const auto call = context->range_->is_empty_calls_;
            const bool before = call == 1;
            if ((before && effect == Effect::ReplaceBefore) || (!before && effect == Effect::ReplaceAfter)) {
                state.SetComposition(replacement);
            } else if ((before && effect == Effect::RemoveBefore) || (!before && effect == Effect::RemoveAfter)) {
                state.InvalidateContext();
            }
        };
        size_t resets = 0;
        QIQI_TEST_CHECK(HandleCompositionTermination(
            587, composition.Get(), state, 579, GUID_NULL,
            [&](EditSessionTicket ticket) noexcept { return state.IsCurrent(ticket) && !state.Composition(); },
            [&] {
                ++resets;
                state.InvalidateContext();
                state.ClearContext();
                state.ClearComposition();
            },
            MakeCompositionExitPolicy(CompositionExitReason::HostTermination,
                CompositionCleanupMode::DiscardText)) == S_OK);
        const bool changed_before = effect == Effect::ReplaceBefore || effect == Effect::RemoveBefore;
        const bool replaced = effect == Effect::ReplaceBefore || effect == Effect::ReplaceAfter;
        QIQI_TEST_CHECK(context->range_->is_empty_calls_ == (changed_before ? 1u : 2u) &&
            context->range_->last_is_empty_cookie_ == 587);
        QIQI_TEST_CHECK(context->range_->set_text_calls_ == (changed_before ? 0u : 1u) &&
            context->range_->text_ == (changed_before ? L"preedit" : L""));
        QIQI_TEST_CHECK(resets == (effect == Effect::QueryFailure ? 1u : 0u) &&
            state.Composition().Get() == (replaced ? replacement.Get() : nullptr));
        QIQI_TEST_CHECK(context->prop_->clear_calls_ == (effect == Effect::QueryFailure ? 1u : 0u) &&
            composition->end_composition_calls_ == 0 && context->request_edit_session_calls_ == 0);
        QIQI_TEST_CHECK(replacement_range->text_ == L"replacement" &&
            replacement_range->set_text_calls_ == 0 && replacement_range->is_empty_calls_ == 0);
        context->range_->is_empty_callback_ = {};
    }
}

void TestTerminationReleaseReentrancy() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    enum class Effect { None, Replace, Switch, Reactivate, SwitchBack, FailedRangeReplace };
    const auto objects_before = g_com_object_count.load();
    for (const auto effect : {Effect::None, Effect::Replace, Effect::Switch, Effect::Reactivate,
                             Effect::SwitchBack, Effect::FailedRangeReplace}) {
        const auto context = MakeComObject<MockTfContext>();
        const auto next_context = MakeComObject<MockTfContext>();
        const auto replacement = MakeComObject<MockTfComposition>(next_context->range_);
        CompositionLifecycleState state(551);
        state.SetActive(true);
        state.SetContext(context);
        context->range_->text_ = L"preedit";
        bool released = false;
        auto composition = MakeComObject<MockTfComposition>(context->range_);
        composition->fail_get_range_ = effect == Effect::FailedRangeReplace;
        composition->release_observer_ = [&]() noexcept {
            released = true;
            if (effect == Effect::None) return;
            if (effect == Effect::Switch || effect == Effect::SwitchBack) {
                state.InvalidateContext();
                state.SetContext(next_context);
                if (effect == Effect::SwitchBack) {
                    state.InvalidateContext();
                    state.SetContext(context);
                }
            } else if (effect == Effect::Reactivate) {
                state.SetActive(false);
                state.InvalidateActivation();
                state.SetActive(true);
            }
            state.SetComposition(replacement);
        };
        const ITfComposition* const notification = composition.Get();
        state.SetComposition(std::move(composition));
        unsigned int resets = 0;
        QIQI_TEST_CHECK(CompleteCurrentCompositionTermination(
            553, notification, state,
            [&](EditSessionTicket ticket) noexcept {
                return state.IsCurrent(ticket) && !state.Composition();
            },
            [&] {
                QIQI_TEST_CHECK(released);
                ++resets;
                state.InvalidateContext();
                state.ClearContext();
                state.ClearComposition();
            }) == S_OK);
        QIQI_TEST_CHECK(released && resets == (effect == Effect::None ? 1u : 0u) &&
                        state.Composition().Get() == (effect == Effect::None ? nullptr : replacement.Get()) &&
                        state.Context().Get() == (effect == Effect::None ? nullptr :
                            effect == Effect::Switch ? next_context.Get() : context.Get()) &&
                        context->range_->text_ == L"preedit" && context->range_->set_text_calls_ == 0);
    }
    QIQI_TEST_CHECK(g_com_object_count.load() == objects_before);
}

void TestTerminationCompletionExceptions() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    enum class Boundary { Range, Check, Reset };
    const auto objects_before = g_com_object_count.load();
    for (const auto boundary : {Boundary::Range, Boundary::Check, Boundary::Reset}) {
        const auto context = MakeComObject<MockTfContext>();
        const auto composition = MakeComObject<MockTfComposition>(context->range_);
        CompositionLifecycleState state(557);
        state.SetActive(true);
        state.SetContext(context);
        state.SetComposition(composition);
        composition->get_range_observer_ = [&](ITfRange**) {
            if (boundary == Boundary::Range) throw std::runtime_error("injected termination failure");
        };
        bool caught = false;
        try {
            static_cast<void>(CompleteCurrentCompositionTermination(
                563, composition.Get(), state,
                [&](EditSessionTicket ticket) {
                    if (boundary == Boundary::Check) throw std::runtime_error("injected termination failure");
                    return state.IsCurrent(ticket) && !state.Composition();
                },
                [&] {
                    QIQI_TEST_CHECK(boundary == Boundary::Reset && composition->AddRef() == 2 &&
                                    composition->Release() == 1 && context->AddRef() == 3 && context->Release() == 2);
                    if (boundary == Boundary::Reset) throw std::runtime_error("injected termination failure");
                }));
        } catch (const std::runtime_error&) {
            caught = true;
        }
        QIQI_TEST_CHECK(caught && !state.Composition() && state.Context().Get() == context.Get() &&
                        state.Epoch().context == 0 && composition->AddRef() == 2 && composition->Release() == 1 &&
                        context->AddRef() == 3 && context->Release() == 2 &&
                        context->range_->AddRef() == 3 && context->range_->Release() == 2 &&
                        composition->end_composition_calls_ == 0 && context->request_edit_session_calls_ == 0);
    }
    QIQI_TEST_CHECK(g_com_object_count.load() == objects_before);
}

} // namespace

void RunTsfCompositionTerminationTests() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    TestTerminationCompletion();
    TestTerminationDiscardPolicy();
    TestTerminationRangeStateGuards();
    TestTerminationReleaseReentrancy();
    TestTerminationCompletionExceptions();
    RunTsfCompositionTerminationRouteTests();
}

} // namespace qiqi::test
