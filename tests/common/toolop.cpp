// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/core/test.h"
#include "common/ui/backupui.h"
#include "common/ui/toolop.h"

namespace qiqi::test::common_cases {

void TestToolOperationState() {
    ToolOperationState state;
    const uint64_t generation =
        AllocateToolWindowGeneration();
    const auto identity =
        state.Begin(
            generation,
            "settings.save",
            "validation");
    QIQI_TEST_CHECK(
        identity.window_generation ==
            generation &&
        identity.operation_id != 0);
    QIQI_TEST_CHECK(
        state.Running() &&
        state.IsCurrent(identity));
    QIQI_TEST_CHECK(
        state.UpdateRunning(
            identity,
            "persistence"));
    QIQI_TEST_CHECK(
        state.Outcome().stage ==
        "persistence");

    const ToolOperationIdentity stale{
        generation,
        identity.operation_id +
            UINT64_C(1)};
    QIQI_TEST_CHECK(
        !state.Finish(
            stale,
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::
                        Failed}));
    QIQI_TEST_CHECK(
        state.Running());
    QIQI_TEST_CHECK(
        !state.Finish(
            identity,
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::
                        Running}));
    QIQI_TEST_CHECK(
        state.IsCurrent(identity));

    QIQI_TEST_CHECK(
        state.Finish(
            identity,
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::
                        Partial,
                .result = E_FAIL,
                .impact = {
                    .succeeded = 1,
                    .failed = 1,
                    .effects_possible =
                        true},
                .completed_stages =
                    {"persistence"},
                .failed_stages =
                    {"notification"},
                .retryable = true}));
    QIQI_TEST_CHECK(
        !state.Running() &&
        state.Outcome().status ==
            ToolOperationStatus::Partial);
    QIQI_TEST_CHECK(
        state.ActiveIdentity() ==
        ToolOperationIdentity{});

    const auto english =
        FormatToolOperationStatus(
            L"Save settings",
            state.Outcome(),
            UiLanguage::EnUs);
    QIQI_TEST_CHECK(
        english.contains(L"partial"));
    QIQI_TEST_CHECK(
        english.contains(
            L"completed stages: persistence"));
    QIQI_TEST_CHECK(
        english.contains(
            L"failed stages: notification"));
    QIQI_TEST_CHECK(
        english.contains(
            L"Succeeded operations: 1"));
    QIQI_TEST_CHECK(
        english.contains(
            L"Failed operations: 1"));
    QIQI_TEST_CHECK(
        english.contains(L"0x80004005"));
    QIQI_TEST_CHECK(
        english.contains(
            L"prior writes are not rolled "
            L"back"));
    QIQI_TEST_CHECK(
        english.contains(L"review and retry"));

    const auto chinese =
        FormatToolOperationStatus(
            L"保存设置",
            state.Outcome(),
            UiLanguage::ZhCn);
    QIQI_TEST_CHECK(
        chinese.contains(L"部分完成"));
    QIQI_TEST_CHECK(
        chinese.contains(
            L"已完成阶段：保存"));
    QIQI_TEST_CHECK(
        chinese.contains(
            L"失败阶段：通知"));

    BackupRestoreResult restore;
    restore.status =
        BackupRestoreStatus::Partial;
    restore.stage =
        BackupRestoreStage::Refresh;
    restore.error = E_ACCESSDENIED;
    restore.refresh_error =
        E_ACCESSDENIED;
    restore.summary.config_restored = true;
    restore.operations_succeeded = 2;
    restore.operations_failed = 1;
    restore.effects_possible = true;
    const auto backup =
        BackupRestoreOperationOutcome(
            "settings.backup-restore",
            restore);
    QIQI_TEST_CHECK(
        backup.status ==
        ToolOperationStatus::Partial);
    QIQI_TEST_CHECK(
        gsl::at(
            backup.completed_stages,
            0) ==
        "configuration");
    QIQI_TEST_CHECK(
        gsl::at(
            backup.failed_stages,
            0) ==
        "refresh");
    QIQI_TEST_CHECK(
        backup.impact.succeeded == 2 &&
        backup.impact.failed == 1 &&
        backup.impact.effects_possible);

    QIQI_TEST_CHECK(
        ToolOperationHResult(
            ERROR_ACCESS_DENIED) ==
        E_ACCESSDENIED);
    QIQI_TEST_CHECK(
        ToolOperationHResult(
            gsl::narrow_cast<ULONG>(
                E_ACCESSDENIED)) ==
        E_ACCESSDENIED);
}

} // namespace qiqi::test::common_cases
