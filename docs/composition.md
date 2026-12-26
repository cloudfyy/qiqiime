# TSF Composition Lifecycle

This guide describes the current composition, edit-session, cleanup, and UI
contracts. The diagrams show control flow and ownership, not additional threads
or a proposed coordinator. Use the [logging guide](log.md) for capture and the
[development guide](dev.md#tsf-hang-diagnostics) for tests and hang diagnostics.

## Contents

- [Current Module Map](#current-module-map)
- [1. Application Work vs. Old-Composition Cleanup](#1-application-work-vs-old-composition-cleanup)
  - [Example: switching from input field A to B](#example-switching-from-input-field-a-to-b)
- [2. Application Edit-Session Barrier](#2-application-edit-session-barrier)
  - [Edit admission and execution](#edit-admission-and-execution)
  - [Reset and preparation](#reset-and-preparation)
  - [2.1 In-Flight Host Calls](#21-in-flight-host-calls)
  - [2.2 Keyboard Event State](#22-keyboard-event-state)
- [3. Cleanup State and Strong/Weak Ownership](#3-cleanup-state-and-strongweak-ownership)
  - [Unpublished composition starts](#unpublished-composition-starts)
- [4. Deactivation Algorithm and Request Results](#4-deactivation-algorithm-and-request-results)
  - [4.1 Destroying UI Windows While Retaining UI Objects](#41-destroying-ui-windows-while-retaining-ui-objects)
- [5. Key Execution Sequences](#5-key-execution-sequences)
  - [5.1 Synchronous Success](#51-synchronous-success)
  - [5.2 Synchronous Rejection and Asynchronous Recovery](#52-synchronous-rejection-and-asynchronous-recovery)
  - [5.3 Immediate Reactivation on the Same Context](#53-immediate-reactivation-on-the-same-context)
  - [5.4 Early Host Termination of the Old Composition](#54-early-host-termination-of-the-old-composition)
- [6. Reentrancy Rules](#6-reentrancy-rules)
  - [Activation cancellation](#activation-cancellation)
  - [6.1 Candidate UI Registration and Withdrawal](#61-candidate-ui-registration-and-withdrawal)
  - [6.2 Layout and Positioning](#62-layout-and-positioning)
- [7. Log Protocol and Troubleshooting](#7-log-protocol-and-troubleshooting)
- [8. Document and Context Notifications](#8-document-and-context-notifications)
  - [8.1 The Context Identifies the Input Target](#81-the-context-identifies-the-input-target)
  - [8.2 Reconciling Focus and Stack Changes](#82-reconciling-focus-and-stack-changes)
  - [8.3 Reset Before Processing a New Target's Key](#83-reset-before-processing-a-new-targets-key)
  - [8.4 Removal Is Not a New Write Opportunity](#84-removal-is-not-a-new-write-opportunity)
  - [8.5 Additional Diagnostic Fields](#85-additional-diagnostic-fields)
- [9. Validation and Remaining Boundaries](#9-validation-and-remaining-boundaries)
  - [9.1 Regression Inventory](#91-regression-inventory)
- [10. Official References](#10-official-references)

## Current Module Map

| Surface | Implementation | Responsibility |
| --- | --- | --- |
| COM service | [service](../src/ime/svc/service.cpp), [keys](../src/ime/svc/keys.cpp), [input coordinator](../src/ime/svc/keyhandler.cpp), [context access](../src/ime/svc/ctxaccess.cpp), [configuration](../src/ime/svc/config.cpp), [composition facade](../src/ime/svc/composition.cpp) | COM identity, activation/focus, registration, entry gates, actual engine/UI effects |
| State and reset | [state.h](../src/ime/comp/state.h) | Epochs, active/reset flags, current composition/context/document, cleanup coordinator |
| Input target | [target.h](../src/ime/comp/target.h), [policy.h](../src/ime/comp/policy.h) | Target preparation, document identity/reconciliation, restricted-input facts and policy |
| Application edits | [edit.h](../src/ime/comp/edit.h), [editsession.h](../src/ime/tsf/editsession.h) | Immutable result snapshots, tickets, request/execution gates, activity scopes |
| Start/update/finish | [start.h](../src/ime/comp/start.h), [update.h](../src/ime/comp/update.h), [finish.h](../src/ime/comp/finish.h) | Host-call order, publication, commit/cancel, termination routing |
| Text and attributes | [range.h](../src/ime/comp/range.h), [attribute.h](../src/ime/comp/attribute.h) | Guarded range/text/selection and display-attribute operations |
| Old-composition cleanup | [cleanup.h](../src/ime/comp/cleanup.h), [cleanup.cpp](../src/ime/comp/cleanup.cpp) | Independent captured ownership, weak registry, recovery and removal barriers |
| Presentation/layout | [presentation.h](../src/ime/comp/presentation.h), [layout.h](../src/ime/comp/layout.h), [native UI](../src/ime/ui) | UI registration/withdrawal, guarded positioning, actual window resources |

The service deliberately retains activation/deactivation, focus/configuration,
and real engine/window effects. Synchronous helpers borrow callbacks and state;
they do not retain edit cookies or introduce a universal event queue.

## 1. Application Work vs. Old-Composition Cleanup

| Work | Required behavior after invalidation |
| --- | --- |
| Application update, commit, cancel, or layout callback | Reject stale work; do not modify a replacement target or UI |
| Independent cleanup of an old composition | May still execute after deactivation, using only captured old objects |

A strong COM reference prevents destruction, not stale execution. Releasing
`ITfComposition` locally does not call `EndComposition` or remove the host's
`GUID_PROP_COMPOSING`. Cleanup needs a valid write cookie to clear
`GUID_PROP_ATTRIBUTE` and end that composition, or a host termination notification.

Focus-loss/deactivation cleanup follows the unfinished-input preference:
**preserve preedit text by default**, or discard its still-owned range when
requested. It never commits a selected candidate, recreates a composition, or
restores UI. `Deactivate` returns synchronously while host cleanup can remain queued.

### Example: switching from input field A to B

Suppose A contains underlined preedit text and a candidate-update callback is
queued. Before it runs, the user moves focus to B. The callback is now stale:
its work belongs to A, not B. A captured COM reference keeps A's old object alive,
but does not authorize the callback to update either field or reopen candidate UI.

There are also two different kinds of "release": releasing a local
`ITfComposition` reference only drops ownership; it does not tell the host to end
the composition. The host can still retain composing state and display attributes
on A's text. A TSF write cookie is permission to edit the document, not an ordinary
object reference. Independent cleanup uses that permission and the captured old
objects to clear `GUID_PROP_ATTRIBUTE` and call `EndComposition`, which ends the
old composing state (`GUID_PROP_COMPOSING`). If the host terminates the old
composition first, its termination notification provides the completion evidence.
Neither path commits a selected candidate into B. Deleting A's preedit requires
the discard preference and the write permission granted for that composition.

```mermaid
flowchart TD
    Switch["Focus moves from A to B"] --> OldWork["Queued input update belongs to A"]
    OldWork --> Reject["Reject stale update: do not touch B or its UI"]
    Switch --> Cleanup["Independent cleanup retains A's old objects"]
    Cleanup --> Grant["Request edit session; TSF grants a valid write cookie"]
    Grant --> Finish["Clear old display attributes and call EndComposition"]
    Finish --> Check["Check actual results; a request alone is not completion"]
    Cleanup --> Host["Alternatively, host ends the old composition"]
    Host --> Notify["Observe termination notification for the old composition"]
    Release["Release local COM reference"] -.-> Ownership["Drop a reference only: not a host cleanup operation"]
```

## 2. Application Edit-Session Barrier

`CompositionLifecycleState` is noncopyable/nonmovable and stays at the same
address for the service lifetime. Preserve member order
`composition, cleanups, context, document`: reverse destruction releases document,
context, cleanup bookkeeping, then composition.

Deleted copy/move operations enforce address stability.
[`TestLifecycleStateReleaseOrder`](../tests/ime/comp/state.cpp#L201) checks the
observable COM release order; keep the declaration-order contract documented in
[`CompositionLifecycleState`](../src/ime/comp/state.h#L18) when changing members.

| What must still be true before editing | Why it matters |
| --- | --- |
| The service is active and no context reset is in progress | An allocated service object may already be inactive or resetting |
| The request belongs to the current activation | Deactivating and reactivating the service must not revive requests from the previous activation |
| The input context has not been invalidated since the request | Switching A-to-B-to-A must not revive an old request, even when the context pointer matches again |
| The request's original input context is still the current target | Use the context captured for this request, not a replacement input field |
| The original composition has not been replaced, if the operation uses one | A new composition in the same input field must not be updated or ended by an old composition's callback |

An edit ticket stores activation and context version counters (called epochs)
and the original target. Operations on an existing composition also check its
captured object identity. Epochs are not per-key
sequence numbers: valid writes in one epoch retain normal FIFO behavior.
Check the ticket before inspecting pending cleanup. Expected stale rejection
returns `S_OK` with a skip diagnostic, not a fabricated host-edit success.

### Edit admission and execution

```mermaid
flowchart TD
    Key["Ordinary key-down: check access, prepare target, then recheck access"] --> Ready{"Input target allowed and prepared?"}
    Ready -->|No| Decline["Do not consume this action"]
    Ready -->|Yes| Handle{"Engine intends to handle this key?"}
    Handle -->|No| Decline
    Handle -->|Yes| Engine["Mark key consumed; process once and capture result"]
    Engine --> Result{"Result requires an edit?"}
    Result -->|No| NoEdit["No edit session requested"]
    Result -->|Yes| Admit{"Service active, not resetting/preparing, and original context current?"}
    Admit -->|No| SkipRequest["Skip edit request; do not change the earlier key-consumption decision"]
    Admit -->|Yes| Capture["Capture context, result snapshot, and current version ticket"]
    Capture --> Request["Request read/write session: explicit ASYNC if cleanup pending"]
    Request --> Grant["TSF delivers callback with write cookie"]
    Grant --> Current{"Activation/context versions and original target still current?"}
    Current -->|No| Discard["Discard stale callback"]
    Current -->|Yes| Pending{"Old cleanup pending on this context?"}
    Pending -->|Yes| Requeue["Resubmit the same result; do not process key again"]
    Requeue --> Admit
    Pending -->|No| Access["Recheck access policy and ticket in session"]
    Access --> Allowed{"Input still allowed?"}
    Allowed -->|No| SkipEdit["Skip deferred edit"]
    Allowed -->|Yes| Promotion["Apply deferred phrase promotion; recheck ticket"]
    Promotion --> Valid{"Ticket still current?"}
    Valid -->|No| SkipEdit
    Valid -->|Yes| Edit["Dispatch guarded cancel, commit, or composition update"]
    Edit --> UI["End candidate UI, or update composition and candidates, as the result requires"]
```

This diagram covers ordinary key-down input. Shift taps and the optional bare
CapsLock press share the same mode switch and unfinished-input policy. With the
option off, CapsLock still uses the original commit-with-pass-through path.
With it on, key prediction does not change mode. The admitted initial press
switches once; repeats and a matching release are consumed while input remains
allowed. Holding Shift before pressing CapsLock prevents a switch. Pressing
Shift while still holding CapsLock does not switch a second time. Wubi ignores
the Windows lock bit, while English and temporary English retain it. TSF
handling does not synthesize key events or reset the system lock state. A skipped
or failed edit does not undo the key-consumption decision made before requesting
host edits.

The request-to-callback edge assumes TSF delivers the request; delivery may be
synchronous or deferred when no explicit ASYNC is required. Rejection or
abandonment must not be presented as successful editing; request acceptance alone
does not prove callback delivery or successful host edits.
Requeueing re-enters request admission and captures a new task for the
same result; it does not run the engine again.

For example, the user types `a` in input field A. The engine processes this key
once and produces result R: the new preedit text and candidates. The service then
requests permission to apply R to A's document:

- **Immediate callback:** TSF calls the edit callback before the request function
  returns, supplying a write cookie. The callback checks validity before editing.
- **Deferred callback:** TSF queues the callback and returns first. Accepting this
  request does not mean R is already visible. When the callback eventually runs,
  it receives a write cookie and performs the same checks. If the user has switched
  to B in the meantime, the stale callback skips the edit.
- **Rejected or undelivered request:** the callback never runs, so this request
  makes no document edit. Do not report successful editing merely because a
  request was made or accepted.

If A still has an old composition waiting for cleanup when the callback runs,
the callback resubmits R and returns without applying it. The retry goes through
request admission again and requests an explicitly asynchronous session while
cleanup remains pending. After cleanup finishes, a delivered, still-valid retry
can apply R. It must not feed `a` into the engine again: doing so could append a
second `a` and produce a different result.

In short: **request accepted, callback executed, and document edit succeeded are
three different facts**. A write cookie permits editing during that callback; it
does not guarantee the request is still current or that the host operation succeeds.

The last two nodes summarize action-specific paths, not unconditional success.
Composition updates check the captured composition identity before positioning
and again before publishing candidates. Commit/cancel paths guard their host
operations and only end UI or start a following composition if still current.
`CompositionEditTask` owns its context, immutable `KeyProcessResult`, ticket,
and activity. Deferred service callbacks retain the service separately; the task
itself owns neither a service nor an edit cookie.

For example, consider an update of composition C1 in input field A:

1. The callback updates C1's preedit text, then checks that C1 is still current.
2. While querying its position, a host call reenters the service and replaces C1
   with C2 in the same field.
3. Identity checks stop the old positioning work and candidate publication.
   C1's callback must not move or overwrite C2's candidate UI, even if the input
   context and version counters still match.

Similarly, a commit of C1 may reenter the host while ending the composition.
If a new composition C2 becomes current during that call, the old commit path
must not close C2's candidate UI or start C1's follow-on composition. The guarded
continuation stops; any host edits already completed are not rolled back.

For deferred ownership, suppose the engine produces result R and TSF queues the
edit callback. The task keeps A's context alive, stores a fixed copy of R, and
records the ticket and diagnostic activity ID. Later engine changes cannot rewrite
that copy. The enclosing callback separately holds a strong service reference,
so the service also remains allocated while that callback is retained. Neither
reference guarantees that the request is still valid.

When TSF invokes the callback, it supplies the edit cookie for that session.
If the result must be requeued behind cleanup, the retry uses the same result but
waits for TSF to supply a cookie for the retry's own session. It never saves the
first cookie for later use; the task does not own or retain that permission.

In the [service adapter](../src/ime/svc/composition.cpp#L167),
`ApplyCompositionEditInSession` coordinates stale rejection, cleanup requeueing,
and execution. `ApplyAdmittedCompositionEditInSession` handles the execution path:
session access checks, deferred phrase promotion, and action dispatch. Admission
does not replace the access and ticket checks inside that execution path.

### Reset and preparation

Invalidate the context epoch before teardown can reenter. Every
`CompositionContextResetScope` entry advances it, including nested attempts.
Only the outer entered scope performs cleanup/local teardown and clears the reset
flag on exit. A nested reset invalidates work without repeating teardown.

For example, resetting A advances its context version from 5 to 6 before calling
the host to clean up the old composition. A queued request holding version 5 is
already invalid if the host invokes it during cleanup. If that host call reenters
the service and requests another reset, the nested scope advances the version to
7, sees that resetting is already in progress, and skips duplicate teardown.
Exiting the nested scope leaves the resetting flag set. Only the outer scope
finishes local teardown and clears that flag; requests holding either version 5
or 6 remain invalid afterward.

For a new input target, retain its pending context, reset the old target, query
its parent, publish the new context/document, and connect subscriptions.
Check the predicted ticket after reset and after reentrant host calls. Withdraw
a subscription published after invalidation. A Pop of the pending context must
cancel preparation even before the context is published.

For example, when moving from A to B, the service first retains B as the pending
target, then resets A. The predicted ticket describes the context version expected
after that reset; it is checked along with preparation state before proceeding.
The service queries B's parent document manager, stores B and its document as the
current target, and registers the relevant event listeners. Here, "publish" means
updating local service state, not sending data to another process or the network.

If a host call removes B with `Pop` while B is still pending, preparation is
cancelled even though B has not yet become the current target. A strong reference
can keep B allocated, but cannot make the removed context valid again. Likewise,
if registration returns after preparation has been invalidated, the service
withdraws that newly registered listener rather than leaving a stale binding.
These checks prevent an interrupted preparation from later installing B or its
listeners as if nothing had changed.

Missing parent/layout information has its diagnosed existing nonfatal policy;
it does not fabricate a relationship or grant write access. The actual session
request still determines access.

### 2.1 In-Flight Host Calls

The [reentrancy-safe host-operation implementation plan](reentrancy-plan.md)
tracks the incremental migration. The update/layout/presentation pilot now uses
[`ContextEditGuard`](../src/ime/comp/state.h#L127) to fix the original ticket and
[`CompositionEditGuard`](../src/ime/comp/state.h#L154) to retain and check one
composition. Both reuse the existing checks; checkpoints still belong at the
individual host-operation boundaries.

Range lookup, text/selection changes, property calls, and termination can reenter
the service. Retain the original composition and recheck epoch/target/composition
at the existing operation boundaries. A successful entry check is insufficient.
These checks cannot undo a host call that has already started.

Current-composition termination releases its branch-local range/composition/context
owners before resetting local state. That release is also a reentrancy boundary:
recheck the original ticket and expected empty composition after the owners are
released, so a replacement created during `Release` is not cleared by the old reset.
Start publication likewise captures the newly published composition before
releasing preparation resources, then checks that exact object with the original
ticket before querying/updating it. A replacement created during preparation
teardown must not become the target of the old input.

For example, an update callback checks that composition C1 in input field A is
current, then calls the host to write its preedit text. Before that call returns,
the host calls back into the service and terminates C1 or switches the input
target to B. The original update callback then resumes, but its successful entry
check is no longer enough: it must recheck the ticket and captured composition
before changing the selection, positioning candidates, or publishing UI.

Keeping a strong reference to C1 makes it safe to retain that object through the
call; it does not make C1 current again. If the check now fails, the callback stops
the remaining work. Any text change the host already performed during the first
call is not automatically undone. This is why checks belong at the individual
host-operation boundaries, rather than only at the callback's entry.

Update returns the captured composition so subsequent positioning and publication
use the same identity. A null expected composition can match an empty slot;
do not add a blanket non-null requirement.

Commit clears attributes, writes committed text, collapses the caret, and ends
the composition. Cancel clears preedit text and ends it without the commit
attribute/selection sequence. Ordinary range/attribute/text failures remain
diagnosed best-effort paths when identity is current; invalidation stops later work.

Before calling captured `EndComposition`, detach the old shared composition and
retire its caret state. Do not write shared state after the call: a reentrant
replacement must survive even if ending the old composition fails.
Direct insertion with no composition uses the existing insertion interface;
empty text is a no-op and must not create a composition.

### 2.2 Keyboard Event State

Test/actual key-down snapshots modifiers, CapsLock, and relevant mouse-button
state before compartment queries or target preparation. Host calls can pump newer
messages; newer state belongs to the next event, not the current one.

Test-key prediction remains read-only. A new target uses the shared reset preview,
not a live engine reset. Actual key-down must still prepare and validate its target.

## 3. Cleanup State and Strong/Weak Ownership

Handoff detaches the current composition into an independent record containing
the old context/composition/range and diagnostics. Register that record before
range lookup or session requests: both can reenter.

```mermaid
flowchart LR
    Service["QiQiTextService"] -->|owns| State["Lifecycle state and coordinator"]
    State -.->|weak registry entry| Cleanup["CompositionCleanup"]
    Host["Pending TSF request"] -->|strong| Session["LambdaEditSession"]
    Session -->|strong capture| Cleanup
    Cleanup -->|strong| Context["Old context"]
    Cleanup -->|strong| Composition["Old composition"]
    Cleanup -->|strong if available| Range["Old range"]
    Composition -.->|may retain its sink| Service
```

The cleanup callback captures the record, not the service, manager, or new target.
The registry is weak to avoid a service-owned cleanup cycle. The composition can
still retain its service sink; deactivation need not destroy the service.
RAII releases captured resources when execution finishes or TSF abandons the request.

Each record also stores one immutable `CompositionExitPolicy` and a
`CompositionExitOutcome`. The policy names the exit source (owned cleanup, host
termination or removed context), the preserve/discard choice, and the granted
write authority. The outcome separately retains range, text, display-attribute
and `EndComposition` HRESULTs. Runtime flags may select the host/removed policy
after reentry, but do not broaden that policy: host termination never calls
`EndComposition`, and a removed context performs no edit.

| Record flag | Meaning, not a success claim |
| --- | --- |
| `started` | Cleanup callback entered |
| `attribute_clear_started` | Actual property `Clear` began; prevents duplicate clearing |
| `finished` | Callback exited, termination handled unstarted work, removal invalidated it, or request failed |
| `terminated` | Host reported old-composition termination; do not end it again |
| `async_requested` | Recovery was attempted, not necessarily accepted/executed |
| `context_removed` | No further edits are permitted on the captured removed target |

Expired/finished records are pruned when queried. `cleanup_registry_slots` is a weak
container slot count, not the number of pending or successful requests.
`record-destroying` marks entry into the record destructor, before member COM
references are released.

### Unpublished composition starts

`StartComposition` uses a temporary record with `id == 0`, registered before the
host call. It is not a scheduled cleanup and consumes no cleanup diagnostic ID.
Removal/termination can invalidate the result before the host call returns.

Publish only a successful, non-null, current, connected, unterminated result.
Hand a stale but still-live connected result to independent cleanup, including
a stale non-null result returned with a failure HRESULT. Do not publish it over
a replacement. Current failed starts retain their existing discard policy;
discard does not certify termination.

Keep preparation interfaces/range and the starting record alive through result
resolution. Resolution can itself reenter while scheduling old cleanup.

## 4. Deactivation Algorithm and Request Results

Normal deactivation marks the IME service inactive, disables presentation, and
advances the activation epoch before handing off the old composition. Cleanup
first requests a synchronous read/write edit session: if granted, TSF runs the
cleanup callback before `RequestEditSession` returns. The IME does not wait or
pump messages to force a queued cleanup to complete.

**Old Composition Cleanup During Deactivation**

```mermaid
flowchart TD
    Capture["Capture old composition"] --> Available{"Context and client ID available?"}
    Available -->|No| Unavailable["Diagnose unavailable cleanup"]
    Available -->|Yes| Track["Track cleanup before host calls"]
    Track --> Range["Get old range"]
    Range --> Connected{"Still connected and not host-terminated?"}
    Connected -->|No| Skip["Skip new request"]
    Connected -->|Yes| Sync["Request SYNC plus READWRITE"]
    Sync --> Recover{"Synchronous access refused and target still valid?<br/>See all retry conditions below"}
    Recover -->|Yes| Async["Request ASYNC plus READWRITE once"]
    Recover -->|No| Result["Inspect request and session results"]
    Async --> Result
    Skip --> Local["Continue local teardown without waiting"]
    Unavailable --> Local
    Result --> Local
```

`RequestEditSession` reports two separate HRESULTs:

- `request_hr` is the return value of the request itself.
- `session_hr` is an output parameter reporting the edit callback's result or
  why the requested session could not run, or indicating asynchronous queuing.

`TF_E_SYNCHRONOUS` in `session_hr` means TSF could not grant the requested
**synchronous** session at that time. It does not mean the cleanup callback ran
and failed, and it does not automatically queue an asynchronous session.

After the synchronous request returns, the IME submits **one asynchronous
read/write request** (`TF_ES_ASYNC | TF_ES_READWRITE`) only when all five checks
below pass:

1. `request_hr` succeeded: the request itself did not fail.
2. `session_hr == TF_E_SYNCHRONOUS`: TSF could not run the session synchronously.
3. The cleanup callback has not started: do not submit duplicate cleanup work.
4. The host has not terminated the captured composition: it still needs cleanup.
5. The captured context has not been removed: it remains a valid cleanup target.

The new request lets TSF defer cleanup until write access is available. It can
still fail; acceptance means queued, not completed. The IME does not wait for it
or retry it again.

If any check fails, the IME does not submit this asynchronous request. Other
failures are logged rather than retried. In particular, `TS_E_READONLY` means
write access was denied; changing the request from synchronous to asynchronous
is not a way to bypass that restriction.

| `request_hr` | `session_hr` | Interpretation |
| --- | --- | --- |
| Success | Callback result | The callback ran; inspect its result and individual cleanup operations |
| Success | `TF_E_SYNCHRONOUS` | Synchronous access was refused; submit one asynchronous request only if all conditions above hold |
| Success | `TF_S_ASYNC` | The asynchronous request was queued, not completed |
| Failure | Any value | The request failed; do not treat the inner output as evidence of callback execution |
| Success | `TS_E_READONLY` or another failure to obtain the session | Log the failure; do not retry asynchronously |

When the input field or window loses focus, the input target changes, the
input method/profile switches, or the service deactivates, cleanup respects
`commit_on_english_switch`: preserve the existing preedit text (default) or
delete only the captured, still-owned composition range under a granted write
cookie. A focus notification that retains the same target does not end the
composition. Preserving it must not insert the raw code a second time. The
persisted field/registry names stay unchanged.

For an explicit discard in the host-termination callback, diagnostics record
`HostTermination(stage=range-before-discard, empty_hr=..., empty=...)` and
`range-after-discard` around the existing `SetText` call. `empty` is 0 or 1
only when `IsEmpty` succeeds; -1 is unknown and the actual HRESULT is retained.
These probes read no text, expand no range and use only the callback's edit
cookie. Each COM call is followed by the current-target guard before another
operation. A failed diagnostic probe does not replace the actual text-write
result. An empty TSF range does not prove that a Chromium/VS Code field has
applied the edit; real-host retesting is still required.

The 2026-12-07 VS Code comparison reproduced this distinction: five
terminations cleared a nonempty TSF range successfully, yet switching between
the chat input and editor retained ordinary text while switching applications
discarded it. A user-authorized, one-shot native stack capture confirmed the
host-owned `CInputContext::TerminateComposition` / `CACPWrap::OnLockGranted`
route and then detached. Matching Electron symbols were unavailable, so
nearest-export labels for Code frames do not identify their actual functions.
The matching public [Chromium text-store source](https://github.com/chromium/chromium/blob/150.0.7871.250/ui/base/ime/win/tsf_text_store.cc#L703)
skips client-text publication during `CancelComposition`; this is a related
host-handoff path, not proof of the captured Code branch or a confirmed
IME-side fix. On 2026-12-07 the user accepted this host compatibility
limitation and ended the investigation without an IME-side workaround.
Repeating deletion after termination would cross the owned-range boundary
and must not be used to hide this compatibility issue.

A preedit update carries its actual range/text-write HRESULT through candidate
presentation and the edit callback. If `SetText` fails, the IME does not clone
or move the caret, set display attributes, query candidate placement, or publish
the failed preedit as visible candidates. It hides only that still-current
candidate presentation and retains the owned composition/input state so a
later normal update can succeed when the host accepts writes again. A failure
that reenters and replaces the composition must not hide the replacement UI.
This does not extend deletion to text already finalized by a host.

The service subscribes to `ITfInputProcessorProfileActivationSink` on the thread
manager. Own-profile deactivation or activation of another keyboard TIP/layout
invalidates old work and hides UI even when the COM service is not immediately
deactivated. Speech/handwriting and unrelated deactivation notifications are
ignored. A profile-sink registration failure is diagnosed and activation is
unwound; registration participates in the existing reentrant activation-cancel
ownership protocol. The implementation does not intercept Win+Space.
The floating toolbar also requires TSF thread focus. Activating or refreshing
the service in a background host cannot show its toolbar even if that host has
not received the keyboard-profile switch notification.

The Emoji and input-symbol panel is separate from the ordinary composition
popup. Its empty search shows the full catalog with common emoji first and
supports scrolling before any search. A gray cue distinguishes the hint from
typed text. Losing input focus preserves the panel, query, and scroll position.
Selections leave the panel open, and mouse or accessibility insertion resolves
the currently focused, writable TSF context in the hosting application instead
of using the opening context. Close the panel with Esc or the close button.
Deactivating QiQi or disabling Emoji still ends the panel. `QiQiEmojiPickerTest`
exercises these window and input-routing behaviors in an isolated TSF fixture.

The callback applies the captured discard policy if requested, clears the old
display attribute, then ends the old composition. Text deletion is attempted at
most once, including reentrant host termination; a failed deletion retains its
actual HRESULT even if best-effort termination succeeds. Removed contexts and
later callbacks for already-terminated compositions are not edited. Host-first
termination has a separate authorized boundary: when `OnCompositionTerminated`
matches the current composition, apply the same policy with its supplied write
cookie before resetting local state. TSF explicitly permits erasing the
composition during this callback, even when focus notifications have not arrived.
Do not call `EndComposition` again or queue a later text deletion. After the
notification is handled, there is no longer an owned range to cancel: never
delete surrounding ordinary text or promise to reverse an earlier host commit.

Range/attribute failure does not prevent best-effort termination unless removal
or host termination invalidates it. Thus termination can succeed while an
attribute remains. With no range, there is no attribute-clear call.

Local teardown resets state/UI, unadvises subscriptions, releases the original
thread manager/client state, and clears external dictionaries without waiting
for queued cleanup. A host can abandon a request or deny a write lock.
`Deactivate == S_OK`, callback exit, and `finished` do not certify host cleanup.

### 4.1 Destroying UI Windows While Retaining UI Objects

A native window (identified by an `HWND`) is distinct from the C++/COM UI object
that manages it. Deactivation destroys the candidate popup, status tooltip, and
status bar windows, but retains UI objects for reuse when the service is
activated again. Retaining an object does not keep its window open.

Teardown follows this order:

1. Disable presentation so reentrant callbacks cannot reopen the UI.
2. Retire the candidate UI element ID and destroy each native window on the
   thread that created it.
3. Release TSF registrations and continue the remaining service teardown.

Window destruction must not silently lose ownership:

- Destruction from the wrong thread is rejected and the actual failure is logged;
  final destruction is not redirected to an arbitrary thread.
- If destruction fails, retain the window handle so the owning thread can retry.
  The remaining TSF teardown still proceeds, but `Deactivate` returns `E_FAIL`
  for the native window-destruction failure. This result is separate from
  whether host composition cleanup or TSF UI-element operations succeeded.
- When `WM_NCDESTROY` arrives, clear the stored handle only if it matches the
  window being destroyed; do not clear a replacement window's handle.

While presentation is disabled, retained UI objects cannot reopen windows.
The candidate UI's `Show(TRUE)` returns `S_FALSE`, and `IsShown` reports false.
Independent cleanup of an old composition cannot recreate UI.

When the service itself is finally destroyed, disconnect UI callbacks that
capture the service so retained UI objects cannot call back into a destroyed
service.

## 5. Key Execution Sequences

### 5.1 Synchronous Success

A synchronous cleanup callback enters before `RequestEditSession` returns.
Attribute clearing, `EndComposition`, and host termination notifications can
interleave. Do not require `sync-result` to precede `callback-enter`.

### 5.2 Synchronous Rejection and Asynchronous Recovery

An accepted recovery request can execute after local deactivation returns.
`record-destroying(started=false, finished=false)` means neither execution nor
termination handling was observed before record destruction began, not successful cleanup.
Capture/request evidence is needed to distinguish rejection from abandonment.

### 5.3 Immediate Reactivation on the Same Context

Local deactivation can finish while cleanup of the old composition is still
queued in TSF. The same service instance may then be reactivated on the same
`ITfContext` and receive new input before that cleanup runs. Old cleanup and new
input would both modify the same document, so their execution order matters:
the old cleanup must not run after the new composition has already been created
or updated and interfere with its display attributes or composition state.

`TF_ES_ASYNCDONTCARE` is zero; it lets TSF choose synchronous or asynchronous
execution rather than requiring queuing. A new write requested with this flag
could therefore execute immediately, ahead of the old queued cleanup.

To prevent that ordering, the IME checks for unfinished cleanup associated with
the target context. If one exists, it requests the new write with `TF_ES_ASYNC`
so it can run after the old cleanup. Cleanup on a different context does not
force this new write to be asynchronous.

The following sequence shows the ordinary case: TSF accepts both asynchronous
requests and executes them in queue order, with the old cleanup first.

```mermaid
sequenceDiagram
    participant Service as Same service instance
    participant TSF as TSF scheduler
    participant Cleanup as Captured old cleanup
    participant Document as Host document
    Service->>TSF: Request synchronous old cleanup
    TSF-->>Service: request success, session TF_E_SYNCHRONOUS
    Service->>TSF: Queue old cleanup with TF_ES_ASYNC
    Service->>Service: Finish local deactivation, then reactivate
    Service->>TSF: Queue new write explicitly behind cleanup
    TSF->>Cleanup: Execute with granted write cookie
    Cleanup->>Document: Clear old attribute and end old composition
    TSF->>Service: Execute new write with a new valid ticket
    Service->>Document: Start or update new composition
```

The diagram also assumes the new edit ticket remains current and no context
removal or host termination intervenes. Queuing alone is not sufficient for
every reentrant sequence. For example:

1. An old `StartComposition` call is still in progress.
2. The host reenters the IME, which deactivates, reactivates, and queues a new
   write on the same context.
3. The old `StartComposition` returns a stale but still-live composition. Only
   now can the IME schedule cleanup for that result, behind the new write.

For this reason, each new edit callback checks again for matching unfinished
cleanup before modifying the document. If cleanup is still pending, the callback
requeues the **same captured edit snapshot** behind it instead of applying the
edit. It does not process the key again or advance the input state machine.
If the edit ticket is no longer current, the callback discards the task instead.

### 5.4 Early Host Termination of the Old Composition

The host can terminate a composition before the IME's queued cleanup runs, or
reenter the IME with `OnCompositionTerminated` while cleanup is executing a host
call. The notification means the host has already terminated that composition;
the IME must not call `EndComposition` on it again.

The notified composition is not necessarily the service's current composition.
For example, cleanup for old composition A may still be queued after the service
has reactivated and started composition B. A termination notification for A must
update A's cleanup record, not reset B.

Therefore, first look for the notified composition in the tracked cleanup
records, including unpublished starts. Only if no record matches should the IME
compare the notification with the current composition and handle current-state
termination. Match the composition object, not just its context: old and new
compositions can belong to the same context.

| Identity/state | Action |
| --- | --- |
| Old cleanup is still queued | Mark the record terminated. If its context has not been removed and a range is available, clear the old display attribute unless clearing has already started. Mark the unstarted cleanup finished; a later callback skips host edits. |
| Cleanup is inside property lookup, before the actual attribute `Clear` | Mark terminated and, if the context remains valid, clear the available old range's attribute using the notification cookie. When the outer cleanup resumes, its validity check prevents a duplicate clear and subsequent `EndComposition`. |
| Cleanup has already entered the actual attribute `Clear` | Mark terminated, but do not start another clear. When the in-flight clear returns, skip `EndComposition`. |
| The notified object is the current composition | Detach it from current state, apply the unfinished-input preference using the callback's write cookie, and clear its attribute. Reset local state only if the original edit ticket is still current and the composition slot remains empty; reentrant work may have installed a replacement. Preserve the actual discard/range failure HRESULT. |
| The object belongs to an unpublished `StartComposition` attempt | Mark the starting record terminated and finished. When the host call returns, discard the result without publishing it or calling `EndComposition`. |
| The object matches neither a tracked record nor the current composition | Ignore the unrelated old notification; leave the current composition unchanged. |

Attribute clearing in the notification handler uses the edit cookie supplied by
`OnCompositionTerminated`; it does not request another edit session. Duplicate
notifications do not restart attribute clearing, and a removed context must not
be edited.

If clearing the current composition's attribute fails, log the actual failure.
That failure alone does not prevent resetting local state, provided the ticket
and empty-slot checks still pass. Neither an attribute failure nor a duplicate
notification justifies ending an already-terminated composition again.

## 6. Reentrancy Rules

### Activation cancellation

During activation, a host registration call can reenter `Deactivate` before
returning its result. At that point, the service may not yet have recorded the
registration cookie or interface needed to undo a successful registration.
Tearing down immediately could miss that registration: the call might then
return successfully after cleanup has already finished.

Instead, reentrant `Deactivate` marks activation cancelled, invalidates the
activation epoch, and disables presentation, but defers resource teardown.
After the outstanding registration call returns, activation first records any
resource successfully acquired by that call. It then stops further setup and
runs normal teardown, which can now release that resource along with the others.
The outer `ActivateEx` returns `E_ABORT`.

```mermaid
sequenceDiagram
    participant Caller
    participant Service as QiQiTextService
    participant Host as TSF host
    Caller->>Service: ActivateEx
    Service->>Host: Register sink or other resource
    Host->>Service: Reentrant Deactivate
    Service->>Service: Mark cancelled, invalidate epoch, disable presentation
    Service-->>Host: S_OK, cancellation requested
    Host-->>Service: Registration returns
    Service->>Service: Record registration cookie/interface if registration succeeded
    Service->>Host: Normal teardown of recorded resources
    Service-->>Caller: E_ABORT
```

Accepted activation retains the service until activity/transition guards unwind.
Repeated cancellation is idempotent. Cancellation stops later setup and
compartment writes; failures retain their own HRESULTs alongside `E_ABORT`.

- Nested activation during activation/deactivation/reset/preparation returns
  `E_UNEXPECTED`. Missing manager returns `E_INVALIDARG`; required-sink failure
  follows the diagnosed rollback path and returns `E_FAIL`.
- Reentrant deactivation during deactivation returns `S_OK` without repeating
  resource transfer or teardown.
- Reset and preparation reject reentrant input. The outer reset flag spans COM
  release, subscriptions, cleanup, and UI work.
- RAII restores activity/transition flags on early and exceptional exits.
  Internal helper exceptions are not converted to successful work.
- Focus revision prevents older reentrant focus processing from overriding newer
  focus state. Context removal alone must not suppress focus-loss hiding.
- Never wait for queued cleanup, add a worker thread to perform TSF edits, or
  retain a granted cookie beyond its session.

### 6.1 Candidate UI Registration and Withdrawal

Candidate UI registration means registering a candidate UI element with the TSF
UI element manager, not registering the IME DLL. A successful registration
returns an element ID belonging to that manager. The host also decides whether
the IME should show its own candidate window or leave presentation to the host.

Both registration (`Begin`) and withdrawal (`End`) call the host and can reenter
the IME. By the time either call returns, a newer candidate UI registration may
already exist. The returning old operation must not overwrite, unregister, or
hide that newer UI.

**When registering candidate UI:**

1. Retain the manager used for this registration and negotiate whether the host
   permits the IME to display its own UI.
2. After `Begin` returns, check that the original edit ticket is still current
   before storing the returned element ID as the current registration.
3. If registration succeeded with a valid ID but the ticket is now stale,
   withdraw that provisional registration through the retained old manager.
   Do not use a replacement manager to withdraw it.

**When withdrawing candidate UI:**

1. Retain the old manager and element ID.
2. Invalidate the shared current element ID and hide the UI before calling the
   host to withdraw the old registration.
3. After the host call returns, do not clear shared registration state or hide
   UI again. Reentrant work may have installed a new registration and shown its
   UI during that call.

An element ID is not globally unique: different managers can return the same
number. The manager and its element ID identify the registration together;
matching the number alone does not establish ownership.

If obtaining the manager or beginning registration fails, log the actual failure
and preserve the existing candidate-popup fallback, subject to presentation
permission. Failure is not evidence that a host UI element was registered.
Respect the host's `show_own_ui`/UILess decision rather than showing the IME's own
window when the host has chosen to handle presentation.

### 6.2 Layout and Positioning

Layout work queries the host for the composition's screen position so the IME
can place its candidate window. A layout notification may be handled later, and
host calls made during positioning can reenter the IME. By the time a query
returns, focus or the current composition may have changed. A successful query
therefore does not by itself make the returned rectangle safe to use.

**Keep the task tied to valid state:**

1. A deferred layout task retains its context, any view supplied by the
   notification, its edit ticket, and its logging activity. It does not capture
   the composition that happened to be current when the task was created.
2. When the task executes, recheck access and ticket validity, then obtain the
   current composition for that still-valid activation/context epoch. Retain
   that composition through positioning.
3. Prefer the notification's view when one was supplied. Between host calls that
   obtain the view/range, clone/collapse the query range, and obtain its text
   extent, check that the task is still current and the composition has not
   been replaced.
4. If those checks fail, discard the result even if the host query succeeded.
   Never position a replacement composition's UI using an old rectangle.

**Request read access, not a document write:**

Position queries use `TF_ES_ASYNCDONTCARE | TF_ES_READ`, allowing TSF to execute
the read session synchronously or asynchronously. They do not use the
cleanup-write barrier described above, and no separate layout queue is added.
`OnLayoutChange` returning `S_OK` does not prove that the later query or window
movement succeeded.

For the first update of a native, visible composition in the currently focused
root window without a Win32 caret, a successful initial extent is confirmed once
with `TF_ES_ASYNC | TF_ES_READ`. A windowless text store can return `S_OK` with
its previous layout while the initial write session is still running, without
issuing a later layout notification. The strict asynchronous confirmation lets
that write session end before querying again, without waiting for a second key.
It is not a timer or polling loop. The task retains the original composition as
well as the service/context; activation, context and composition identity are
checked before querying and again after access-policy checks. A rejected or
failed confirmation is diagnosed and preserves the existing popup position.
Native-caret, fallback-only and host-rendered UILess paths do not request this
extra session. Normal layout notifications still resolve the current composition.

The first composition key's release triggers one additional asynchronous
read for the same windowless/native-popup case. The captured SearchHost failure
keeps its selection, display surface and composition extent stale even through
the post-edit confirmation. Weasel also refreshes on release through its
[key-event pipeline](https://github.com/rime/weasel/blob/f96ed24a8a535961b6ffc7160d98851a69cee4f8/WeaselTSF/KeyEventSink.cpp).
Both `OnTestKeyUp` and direct `OnKeyUp` use one consuming helper, so receiving
both does not duplicate the release request. The stored matching key is UI
refresh state, not FSM state; it is cleared before scheduling and on context
reset/UI end, and is never logged. Unrelated or later keys cannot consume it.
Key-eaten flags, engine transitions, text and selection are unchanged. The
deferred request retains and validates the original composition just like the
post-edit confirmation. Neither confirmation polls or adds a timer.

**Query an insertion point, not the whole composition's bounding box:**

Clone the composition range and collapse the clone to `TF_ANCHOR_START` before
`GetTextExt`. Retain both ranges through positioning; never collapse the original
range or change the selection to obtain coordinates. This anchors the candidate
window to the composition's first insertion point instead of the bounding box
of all composed text. Clone/collapse failures retain their HRESULT diagnostics
and follow the existing position/fallback policy.

The same insertion-point query is used in
[Weasel 0.16.3](https://github.com/rime/weasel/blob/0.16.3/WeaselTSF/Composition.cpp)
and [the reviewed upstream revision](https://github.com/rime/weasel/blob/f96ed24a8a535961b6ffc7160d98851a69cee4f8/WeaselTSF/Composition.cpp).
The 2026-11-18 SearchHost capture confirms that querying the entire composition
again in the asynchronous callback can return exactly the same stale rectangle.
A later post-login capture, with `range=composition-start` present, also
confirmed stale insertion-point coordinates. Neither the extra session nor
range collapse is sufficient evidence of a corrected SearchHost layout.
UI/Verbose-only `CandidateGeometry` probes compare selection/display/window
geometry before and after the first edit and during confirmation, including the
release-triggered read. No taskbar
direction offsets, guessed foreground-window corrections, polling or additional
delays are introduced. The user reports the initial taskbar Search positioning
now works, but left/right taskbars still show an intermittent cross-display
failure within one continuing composition. In the 2026-11-18 capture, the popup
first moves to the right-display extent at x=2057; 34 ms later another layout
query returns x=839 and moves it back to the left display. A subsequent key
queries the active view and repeats x=839. The capture does not include view or
host geometry at those later queries, so neither a stale notification view nor
an active-view coordinate transform has been established as the cause.
Diagnostic geometry now also covers ongoing layout notifications and composition
updates, comparing the active and supplied views and window DPI. Positioning a
composition that remains active must not clear its text. Existing focus-loss,
window-dismissal and composition-cleanup behavior remains unchanged; Weasel is
a positioning reference, not a replacement lifecycle policy.

**Preserve coordinate and fallback behavior:**

- Keep the insertion-point query's raw coordinates, clipping information, and
  zero-sized or inverted rectangles. Lifecycle checks must not introduce rectangle
  normalization.
- Real screen coordinates are not DPI-scaled again. Synthetic geometry used by
  the GUI/cursor fallback follows its DPI-scaling rules instead.
- On the successful TSF-positioning path, mark the caret position valid before
  moving the window.
- Try fallback positioning only when there is no valid prior caret position.
  A successful fallback does not automatically set the caret-validity flag;
  fallback placement is not equivalent to obtaining a valid TSF caret position.

The service/UI code remains responsible for moving the actual window.
See [position diagnostics](log.md#candidate-positioning) for real-host analysis.

**TSF UILess candidate presentation:**

The candidate element is associated with the composition's active
`ITfDocumentMgr` before `BeginUIElement`. Its first update publishes
`TF_CLUIE_DOCUMENTMGR`, count, selection, strings, page indices, and current
page; later updates publish only properties that changed. Empty lists report
`S_FALSE` from `GetSelection`, not a fabricated index.

The host's `pbShow` decision is authoritative. A false result hides the native
popup and causes the initial `UpdateUIElement`; later visible state remains
under host control, including after candidate changes. A missing or failed
`ITfUIElementMgr`, failed `BeginUIElement`, or invalid element ID hides the UI
and does not attempt an unnegotiated popup. Existing IDs are retained across
subsequent updates, while `EndUIElement` hides the native UI, publishes the
end lifecycle, and releases the document association unless a reentrant
presentation has already begun. If retirement fails, the exact manager/element
pair and old candidate/document snapshot remain owned as pending teardown;
future presentation or End operations retry that pair and do not begin a
replacement registration until it succeeds.

The candidate presentation controller is an explicit STA finite-state machine:
`Idle`, `Beginning`, `Active`, `Updating`, `Retiring`, and `Ending`.
`CandidateUiElementLifecycle` owns the transition table, active manager/ID,
 one-at-a-time pending retirement, document association, generation tokens,
 and update revision. Beginning, Updating, and Ending reject nested operations;
 the service remains responsible only for latest-request-wins queueing around
 synchronous TSF callbacks. A failed End returns to Retiring until the same
 manager/ID succeeds, while the document and candidate snapshot remain intact.
This controller is separate from the Wubi key FSM because its COM lifecycle
 events and reentry rules are not input-engine key transitions. Both FSMs share
 only the typed `ime/fsm/table.h` table shape and bounds-checked lookup; their
 domain states, events, actions, and runtime ownership policies remain separate.

**Windows Search integration:**

`QiQiTextService` exposes `ITfFnSearchCandidateProvider` through
`ITfFunctionProvider::GetFunction(GUID_NULL, IID_ITfFnSearchCandidateProvider, ...)`.
`GetSearchCandidates` converts the supplied one-to-four-letter Wubi query with
the engine's read-only dictionary view and returns an immutable
`ITfCandidateList`; it does not call `ProcessKey`, schedule edit sessions,
advance composition, notify TSF, synchronize learning data, or retain the app
ID/query. `SetResult` returns `E_NOTIMPL` deliberately: ordinary committed IME
input still follows the configured learning policy, but search history is never
persisted merely because a host reports a candidate selection.

Function-provider registration and search API calls emit privacy-safe
`SearchIntegration` diagnostics with HRESULTs and counts, not query, application
ID, or candidate contents. The diagnostic regression uses isolated service
activation with the mock thread manager, verifies the registered provider's
identity, and captures real private in-process ETW events with synthetic
query/application/result canaries to verify that their contents never appear.
Neither it nor the native UILess UI regression proves TSF-owned TIP discovery
or that an arbitrary search host requests or uses the alternatives. Real
Windows taskbar-search acceptance remains open and separate from API
conformance; see
[search-integration diagnostics](log.md#search-integration).

The same `CandidateUI` implements `ITfCandidateListUIElementBehavior` and
`ITfIntegratableCandidateListUIElement` for `GUID_INTEGRATIONSTYLE_SEARCHBOX`.
Setting the integration style hides the native TIP popup, while candidate
strings use the raw values only in that integration mode. Ordinary UILess
hosts retain display-only code annotations. Both modes expose the complete
candidate list and the same real page indices/current page, and preserve global
indices matching the provider. Selection changes, Finalize, Abort,
exact-string Finalize, and integrated keydown calls are routed back through the
service's normal access policy and TSF edit-session flow. Arrow and other
supported keys continue to use the Wubi FSM instead of duplicating keyboard
logic in the UI object. Integration state is scoped to one `BeginUIElement`
lifecycle and is reset on End so a later normal popup does not inherit
search-box behavior.

Native TSF regressions activate an actual `ITfThreadMgr2` with UILess-only
activation, advise an `ITfUIElementSink`, and verify the initial update,
subsequent flags, document identity, hidden state, and Begin/Update/End IDs.
Mock tests additionally cover manager failure, invalid IDs, stale callbacks,
host visibility control, failed retirement during manager replacement, stale
Begin, revision mismatch, and reentrant end handoff. This is conformance
evidence for the Windows TSF contract, not a claim that every external
full-screen host implements the same rendering policy.

**Native candidate popup light-dismiss notifications:**

The popup reports actual visibility and geometry transitions through
`NotifyWinEvent`, using its own HWND, `OBJID_CLIENT`, and `CHILDID_SELF`.
`EVENT_OBJECT_IME_SHOW` follows becoming visible; `EVENT_OBJECT_IME_HIDE` follows
hiding or native destruction; `EVENT_OBJECT_IME_CHANGE` follows a visible
window's changed screen rectangle, including layout/DPI resizing. Repeated
show/hide calls, unchanged geometry, and hidden-window staging do not duplicate
events. A blocked or uncreated popup cannot announce visible UI in UILess mode.
The published state is updated before notification because in-context listeners
can reenter. Window operations share one COM-retention helper: explicit HWND
teardown remains retained through native callbacks and cleanup-flag restoration,
even if a callback releases the last external owner. Only entry into the C++
destructor suppresses retention, preventing object resurrection during
destructor-owned window teardown. The cleanup-flag scope ends before the final
strong reference is released.

These are IME-to-Shell notifications, not a replacement for TSF layout queries.
Automated native-event coverage does not certify taskbar-search positioning
after a taskbar move; that real-host scenario remains a separate validation.

## 7. Log Protocol and Troubleshooting

Lifecycle records use the ordinary TraceLogging `message` string; they are not
typed Metrics fields. ETW headers supply PID/TID/time/level and activity metadata.
Capture Verbose for detailed stages; the ETW session controls log levels and categories.

- `TsfLifecycle(service=..., stage=...)` tracks activation, reset, ordinary
  termination, and stale application work.
- `TsfCleanup(service=..., cleanup=..., stage=...)` tracks one independent cleanup.
- Correlate **PID + module-load lifetime + service + cleanup** and activities.
  Numeric IDs can restart after module reload.
- Epochs before/after reset are not pointers. In stale diagnostics, values before
  the slash are captured and after it are current.
- A cleanup's creation epoch can be the invalidated deactivation epoch, not the
  original input request's epoch. IDs do not grant execution permission.

| Cleanup stages | What to inspect |
| --- | --- |
| `created`, `unavailable`, `get-range` | Captured objects and real acquisition results |
| `sync-request`, `sync-result` | Flags, both HRESULTs, callback/termination state |
| `async-request`, `async-result` | Recovery attempt and queue acceptance, not completion |
| `sync-failed-no-fallback`, `async-rejected` | Decisive failure and why no recovery completed |
| `callback-enter`, `callback-exit` | Actual callback lifetime, not host-operation success |
| `attribute-clear`, `end-composition` | Independent API results; either can fail |
| `host-terminated`, `host-attribute-clear` | Host-cookie handling and duplicate suppression |
| `skip-host-terminated`, `skip-end-after-host-termination` | Prevention of duplicate termination |
| `write-forced-async` | Pending old cleanup forced an application write to queue |
| `context-removed`, `skip-removed-context`, `skip-end-after-context-removal` | Removal forbids remaining edits |
| `skip-request-invalidated` | Range lookup invalidated cleanup before a request |
| `record-destroying` | Record destructor entered; member COM references have not yet been released |

Important lifecycle stages include `stale-edit-skipped`,
`replaced-composition-edit-skipped`, `composition-start-write-deferred`,
`composition-start-terminated`, `composition-start-removed`,
`stale-composition-start`, `write-requeued-behind-cleanup`, `ui-begin-stale`,
`ui-end`, and `ui-windows-destroyed`.

When troubleshooting:

1. **Queued but no entry:** inspect capture loss/filtering, request results,
   message pumping, and release state. Missing events prove neither success nor leak.
2. **Attributes remain:** inspect range, attribute clear, and end independently;
   callback exit is insufficient.
3. **Replacement text/UI is damaged:** compare epochs/composition identity,
   forced-async/requeue stages, old cleanup, and captured UI-manager ownership.
4. **Fresh input is skipped:** locate the invalidating reset/removal/deactivation
   and compare captured/current tickets.

Preserve real HRESULT/Win32 domains and both request/session results.
`S_FALSE`/`TF_S_ASYNC` are not failures or completion guarantees.
Do not record input, key values, candidates, range text, or raw COM addresses.

## 8. Document and Context Notifications

### 8.1 The Context Identifies the Input Target

The IME binds input to a specific `ITfContext`, not just to its parent
`ITfDocumentMgr`. A document manager can contain multiple contexts, so sharing
the same parent does not make two contexts interchangeable input targets.

The service also retains the current context's parent document manager for
matching document notifications. For example, `OnUninitDocumentMgr` supplies a
document manager rather than a context. The service must determine whether that
document manager is the parent of its current input target. By then, the context
may already be disconnected and querying its parent may fail; the cached parent
allows the service to recognize the relationship without querying it again.

This cached reference describes the current target's parent only. It is not a
registry of all documents, a history of focused documents, or a substitute for
the context when deciding where input belongs.

To compare document managers, first check whether their interface pointers are
equal. If not, compare their canonical `IUnknown` identities: different interface
addresses can still refer to the same COM object.

`OnInitDocumentMgr` remains a no-op because the service owns no document-wide
resources to initialize. A document initialization or other notification does
not itself bind a new input target. The IME prepares and validates the target
context when it actually handles input for that context.

### 8.2 Reconciling Focus and Stack Changes

A document manager maintains a stack of contexts. A temporary or modal context
can become the top context while the main editing context remains at the base.
A focus or stack notification therefore does not automatically mean that the
IME's current input target has disappeared or that its composition must end.

When checking whether the current target still belongs to the incoming document,
retain the original context and its edit ticket, then query both `GetTop` and
`GetBase`. Diagnose each query's result. These host calls can reenter the IME,
so check the original ticket again before acting on their results:

- If the ticket is stale, stop. A newer operation has changed the state, and this
  notification must not reset or restore it.
- If both queries succeeded and the original context matches either the top or
  base context, retain the input target and its composition.
- Otherwise, invalidate the old target and attempt old-composition cleanup where
  host access is permitted.

Resetting the target can itself reenter. After reset, check the expected
post-reset ticket before continuing, rather than assuming no newer state was
installed during teardown.

The diagram summarizes this check; it does not bind a new input target.

```mermaid
flowchart TD
    Query["Query top and base of the incoming document"] --> Current{"Original ticket still current?"}
    Current -->|No| Stop["Stop stale reconciliation"]
    Current -->|Yes| Match{"Both queries succeeded and current context is top or base?"}
    Match -->|Yes| Retain["Retain target and composition"]
    Match -->|No| Reset["Invalidate target and attempt authorized old cleanup"]
    Reset --> Check["Recheck predicted post-reset ticket"]
```

For example, pushing a modal context above the main/base context need not discard
the main context's composition. Retaining that target does **not** authorize the
IME to process the modal context's keys as main-context input. An actual key for
a different context still requires explicit preparation of that target.

Different notifications supply different evidence:

- **Push:** for a document related to the current target, use the top/base check
  above. Ignore pushes on unrelated documents.
- **Pop:** compare the context actually removed with the current target.
  Removing an unrelated context or a modal context above the main target must
  not reset the main target.
- **Document uninitialization:** compare the notified document manager with the
  cached parent of the current target.

Once the target relationship has been cleared, repeated notifications for that
old relationship must not reset a replacement target.

### 8.3 Reset Before Processing a New Target's Key

A key can arrive for a different `ITfContext` while the engine still holds
preedit state from the previous target. The IME must prepare the new target
**before interpreting that key**. Otherwise, a Backspace in input field B could
modify the engine's unfinished composition from field A, or A's raw input could
be submitted to B.

When the input target changes, use this order:

1. Reset the old engine state and invalidate callbacks belonging to the old
   target.
2. Arrange cleanup of the old composition if its context is still connected
   and host access permits cleanup.
3. Bind and validate the new context and its subscriptions.
4. Only after preparation succeeds, interpret the key for the new target.

Local engine reset does not wait for deferred host cleanup. Chinese composing
states become Idle immediately; English mode remains English, and full-width
and punctuation settings are retained. The reset preview uses the same state
classification as the actual reset, so key handling predicts the same mode
that preparation will establish. Pending cleanup for A must not leave B's input
state machine composing A's text.

**Changing targets is not the same as a user-requested Chinese-to-English switch.**
Both follow the `CommitOnEnglishSwitch` preference, but an ordinary
user-requested mode switch has these additional rules:

- The default, `true`, submits the raw preedit literally, including the
  temporary-English `z` guide, rather than selecting a Chinese candidate.
- `false` cancels only the current preedit instead.
- In either case, switch the engine to English before submitting the captured
  host work, so a reentrant callback cannot submit the same preedit again.
- Escape and temporary-English Space/Enter keep their separate handling rules.

Preparing a new target must also apply the implemented
[access policy](restricted.md). This includes temporary English mode for
password/PIN targets and suppression of persistence in private scopes.
An epoch check establishes that work is still current; it does not establish
permission to input or learn. Access checks remain necessary, and neither
mechanism guarantees recognition of every custom control.

### 8.4 Removal Is Not a New Write Opportunity

Current Pop/uninitialization resets with `try_host_cleanup=false`: invalidate
callbacks, release local relationships, detach subscriptions, and end candidate
UI **without requesting a new edit session**. Local release is not successful
host termination.

Mark matching cleanup records removed/finished. Previously accepted callbacks
can still arrive but must skip edits. Removal during attribute clearing prevents
the subsequent end call; old termination cannot reset a newly bound composition.

### 8.5 Additional Diagnostic Fields

`document-target` reports focus/push source, retention, and modal coverage.
`document-uninit`/`context-push` identify related parents; `context-pop` separates
current and pending preparation targets. `context-reset` records cleanup policy,
and `cleanup-skipped-removed-context` distinguishes local release from host work.
`input-document-unavailable` retains the real parent-query HRESULT.

## 9. Validation and Remaining Boundaries

Run both architectures' `QiQiCompositionLifecycleTest` and `QiQiTsfUiTest`
sequentially using the [development commands](dev.md#focused-tests).
The focused lifecycle suite excludes standalone UI suites; it supplements,
not replaces, the full TSF/UI test.

Assert actual text, property state, composition identity, subscriptions,
UI-manager/element ownership, API ordering, and COM reference recovery.
Return codes or formatted logs alone are insufficient.

### 9.1 Regression Inventory

| Contract | Representative existing tests |
| --- | --- |
| Epoch/reset ownership and nesting | [state](../tests/ime/comp/state.cpp), [context reset](../tests/ime/comp/reset.cpp) |
| Immutable snapshots, request flags, requeue and activity scopes | [edit execution](../tests/ime/comp/execution.cpp), [requests](../tests/ime/comp/edit.cpp), [service deferred work](../tests/ime/svc/deferred.cpp) |
| New-target preparation, parent identity, modal/removal reentrancy | [target](../tests/ime/comp/target.cpp), [service target](../tests/ime/svc/target.cpp), [native documents](../tests/ime/svc/native.cpp) |
| Late starts, same-epoch replacement, commit/cancel and termination | [start/update](../tests/ime/comp/startupdate.cpp), [finish state](../tests/ime/comp/finishstate.cpp), [termination routing](../tests/ime/comp/route.cpp), [service reentrancy](../tests/ime/svc/reentrancy.cpp) |
| Captured cleanup, failure/removal, abandonment and owner release | [handoff](../tests/ime/comp/handoff.cpp), [service lifecycle](../tests/ime/svc/lifecycle.cpp) |
| Retained windows and old/new manager isolation | [presentation](../tests/ime/comp/presentation.cpp), [service presentation](../tests/ime/svc/presentation.cpp), [service windows](../tests/ime/svc/windows.cpp) |
| Layout lifetime, stale rectangles and DPI routing | [layout](../tests/ime/comp/layout.cpp), [position](../tests/ime/comp/position.cpp), [service layout](../tests/ime/svc/layout.cpp) |
| Access policy and restricted-target transitions | [restricted input](../tests/ime/tsf/restricted.cpp) |

Mocks provide deterministic failures and reentrant boundaries, not evidence that
every real host behaves that way. Private native TSF documents validate actual
API lock/notification behavior without activating the system TIP.
Debugger/ETW tests validate diagnostics separately from functional results.

[Real-host feedback](hosts.md#12-2026-11-07-用户确认任务-47-与-r05-完成)
reports normal operation and closes the prior R05/host task. It does not supply
every host/version/scenario result or establish the root cause of historical
caret, positioning, or intermittent-hang reports. Retain those evidence boundaries
without treating old task checkboxes as current implementation status.
Read-only, disconnected, abandoned, or rejected edits can still prevent full host
cleanup. No universal browser/UWP or arbitrary-thread destruction guarantee is made.

## 10. Official References

- [ITfContext::RequestEditSession](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfcontext-requesteditsession): flags, locks, and two-layer results.
- [ITfComposition::EndComposition](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfcomposition-endcomposition): granted write cookies and termination.
- [ITfTextInputProcessor::Deactivate](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itftextinputprocessor-deactivate): thread-manager reference release.
- [ITfCompositionSink::OnCompositionTerminated](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfcompositionsink-oncompositionterminated): host termination notifications.
- [ITfDocumentMgr::Push](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfdocumentmgr-push) and [Pop](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfdocumentmgr-pop): primary/modal contexts and removal constraints.
- [ITfThreadMgrEventSink::OnSetFocus](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfthreadmgreventsink-onsetfocus): document focus notifications.
