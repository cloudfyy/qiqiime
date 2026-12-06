// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "common/ui/dlgutil.h"

namespace qiqi::dict_manager::tests {
namespace {

thread_local std::wstring
    selected_dialog_path;
thread_local DWORD
    dialog_extended_error =
        ERROR_SUCCESS;

BOOL WINAPI SelectFileDialogPath(
    OPENFILENAMEW* dialog) noexcept {
    if (!dialog ||
        !dialog->lpstrFile ||
        selected_dialog_path
            .empty()) {
        return FALSE;
    }
    const size_t length =
        selected_dialog_path
            .size();
    if (length + 1 >
        dialog->nMaxFile) {
        dialog_extended_error =
            FNERR_BUFFERTOOSMALL;
        return FALSE;
    }
    std::wmemcpy(
        dialog->lpstrFile,
        selected_dialog_path
            .c_str(),
        length + 1);
    return TRUE;
}

DWORD WINAPI
GetFileDialogExtendedError()
    noexcept {
    return dialog_extended_error;
}

void SelectFile(
    const std::filesystem::path&
        path) {
    selected_dialog_path =
        path.wstring();
    dialog_extended_error =
        ERROR_SUCCESS;
}

void CancelFileDialog() noexcept {
    selected_dialog_path
        .clear();
    dialog_extended_error =
        ERROR_SUCCESS;
}

} // namespace

void TestFileDialogCommands() {
    ConfigRegistryFixture
        registry;
    QIQI_TEST_CHECK(
        SaveFixtureConfig(
            QiQiConfig{},
            registry.Subkey()));
    const auto directory =
        std::filesystem::
            temp_directory_path() /
        (L"qiqi_dict_dialog_" +
         std::to_wstring(
             ::GetCurrentProcessId()));
    std::error_code error;
    std::filesystem::remove_all(
        directory,
        error);
    QIQI_TEST_CHECK(
        std::filesystem::
            create_directories(
                directory,
                error));
    const auto cleanup =
        gsl::finally(
            [&]() noexcept {
                CancelFileDialog();
                std::error_code
                    remove_error;
                std::filesystem::
                    remove_all(
                        directory,
                        remove_error);
            });
    const auto user_dict =
        directory /
        L"user_dict.txt";
    const auto phrase_freq =
        directory /
        L"phrase_freq.qfreq";
    QIQI_TEST_CHECK(
        WriteFileAtomically(
            user_dict,
            std::span<
                const uint8_t>{}));
    const qiqi::dialog_detail::
        FileDialogApi file_api{
            &SelectFileDialogPath,
            &SelectFileDialogPath,
            &GetFileDialogExtendedError};
    const qiqi::dialog_detail::
        ScopedFileDialogApiOverrideForTest
        file_dialog_override(
            file_api);

    DictManagerWindow window;
    QIQI_TEST_CHECK(
        window.Create(
            ::GetModuleHandleW(
                nullptr),
            user_dict,
            phrase_freq));
    InvokeCommand(
        window,
        LanguageEn);

    const auto import_path =
        directory /
        L"import.txt";
    QIQI_TEST_CHECK(
        WriteFileAtomically(
            import_path,
            codec::AsByteSpan(
                "abcd 对话框词\n")));
    SelectFile(import_path);
    InvokeCommand(
        window,
        Import);
    QIQI_TEST_CHECK(
        ListView_GetItemCount(
            Child(
                window,
                List)) == 1);

    const auto export_path =
        directory /
        L"export.txt";
    SelectFile(export_path);
    InvokeCommand(
        window,
        Export);
    std::string exported;
    QIQI_TEST_CHECK(
        ReadFileToUtf8String(
            export_path,
            exported) &&
        exported.contains(
            "abcd") &&
        exported.contains(
            "\xe5\xaf\xb9\xe8\xaf\x9d\xe6\xa1\x86\xe8\xaf\x8d"));

    const auto backup_path =
        directory /
        L"backup.zip";
    SelectFile(backup_path);
    InvokeCommand(
        window,
        Backup);
    QIQI_TEST_CHECK(
        std::filesystem::
            exists(
                backup_path));

    CancelFileDialog();
    InvokeCommand(
        window,
        Restore);
    InvokeCommand(
        window,
        RestoreDefaultPrimaryDict);

    CancelFileDialog();
    InvokeCommand(
        window,
        SelectPrimaryDict);
}

} // namespace qiqi::dict_manager::tests
