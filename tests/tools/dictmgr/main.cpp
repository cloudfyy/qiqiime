// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "common/support/comobj.h"

#include <imm.h>

namespace qiqi {
HINSTANCE g_dll_instance = nullptr;
std::atomic<long> g_com_object_count{0};
} // namespace qiqi

using namespace qiqi::dict_manager::tests;

int main(int argc, char** argv) try {
    const auto previous_notification = SetStandaloneCompartmentIncrementOverrideForTest(
        [](REFGUID compartment) noexcept -> HRESULT {
            return compartment == kGuidCompartmentConfigVersion ? S_OK : E_INVALIDARG;
        });
    const auto restore_notification = gsl::finally([previous_notification]() noexcept {
        SetStandaloneCompartmentIncrementOverrideForTest(previous_notification);
    });
    const HRESULT co_result = ::CoInitializeEx(
        nullptr,
        COINIT_APARTMENTTHREADED);
    QIQI_TEST_CHECK(SUCCEEDED(co_result));
    const auto uninitialize = gsl::finally(
        []() noexcept {
            ::CoUninitialize();
        });
    const auto check_no_installed_ime = gsl::finally([]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(::GetModuleHandleW(L"qiqiime.dll") == nullptr);
    });
    QIQI_TEST_CHECK(::ImmDisableIME(static_cast<DWORD>(-1)));
    ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::span args(argv, gsl::narrow_cast<size_t>(argc));
    if (argc == 2 && std::string_view(gsl::at(args, 1)) == "--import-sources-test") {
        TestImportSources();
        TestImportSourceRemoval();
        TestBrokerRoutedImports();
        std::cout << "[PASS] QiQi import source tests\n";
        return 0;
    }
    if (argc == 2 && std::string_view(gsl::at(args, 1)) == "--backup-restore-test") {
        TestBackupRestoreResults();
        std::cout << "[PASS] QiQi backup restore tests\n";
        return 0;
    }
    if (argc == 2 && std::string_view(gsl::at(args, 1)) == "--row-actions-test") {
        TestDeleteRecordsResults();
        TestRowSelectionAndActions();
        TestListContextPreservation();
        TestInlineEditing();
        std::cout << "[PASS] QiQi dictionary row action tests\n";
        return 0;
    }
    if (argc == 2 && std::string_view(gsl::at(args, 1)) ==
            "--primary-dictionary-test") {
        TestDictionarySourceSelection();
        std::cout << "[PASS] QiQi primary dictionary tests\n";
        return 0;
    }
    if (argc == 2 && std::string_view(gsl::at(args, 1)) ==
            "--list-context-test") {
        TestListContextPreservation();
        std::cout << "[PASS] QiQi dictionary list context tests\n";
        return 0;
    }
    if (argc == 2 &&
        std::string_view(
            gsl::at(args, 1)) ==
            "--dialog-tests") {
        TestFileDialogCommands();
        std::cout
            << "[PASS] QiQi dictionary dialog tests\n";
        return 0;
    }
    TestVersionResource();
    TestSmartSearch();
    TestDictionarySourceSelection();
    TestModelAndCrossProcessSync();
    TestDeleteRecordsResults();
    TestImportSources();
    TestImportSourceRemoval();
    TestBackupRestoreResults();
    TestEditorState();
    const auto original_dpi_context = ::GetThreadDpiAwarenessContext();
    TestGuiWindow();
    QIQI_TEST_CHECK(::AreDpiAwarenessContextsEqual(::GetThreadDpiAwarenessContext(), original_dpi_context));
    TestInlineEditing();
    TestRowSelectionAndActions();
    TestListContextPreservation();
    TestFileDialogCommands();
    std::cout << "[PASS] QiQiDictManagerTest\n";
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "[FAIL] %s\n", error.what());
    return 1;
}
