// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dict/test.h"

#include "ime/engine/dictruntime.h"
#include "ime/engine/dictstate.h"
#include "common/platform/datapath.h"

#include <cstdio>
#include <cstdlib>
#include <new>

namespace qiqi::test::dict_cases {
namespace {

class RuntimeDirectory final {
public:
    RuntimeDirectory()
        : path_(std::filesystem::current_path() /
              (L"qiqi-runtime-store-" + std::to_wstring(::GetCurrentProcessId()) + L"-" +
               std::to_wstring(::GetTickCount64()))) {
        QIQI_TEST_CHECK(std::filesystem::create_directory(path_));
    }
    ~RuntimeDirectory() noexcept {
        std::error_code error;
        try {
            std::ignore = std::filesystem::remove_all(path_, error);
        } catch (const std::bad_alloc&) {
            std::fputs("[FAIL] Runtime store fixture cleanup allocation failed.\n", stderr);
            std::abort();
        }
        QIQI_TEST_CHECK_CLEANUP(!error);
    }
    RuntimeDirectory(const RuntimeDirectory&) = delete;
    RuntimeDirectory& operator=(const RuntimeDirectory&) = delete;
    RuntimeDirectory(RuntimeDirectory&&) = delete;
    RuntimeDirectory& operator=(RuntimeDirectory&&) = delete;

    const std::filesystem::path& Path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

const std::filesystem::path* expected_published_directory = nullptr;
bool directory_published = false;

HRESULT RecordDirectoryPublication(const std::filesystem::path& directory) {
    directory_published =
        expected_published_directory && directory == *expected_published_directory;
    return directory_published ? S_OK : E_UNEXPECTED;
}

} // namespace

void TestDictionaryStateSwap() {
    DictionaryState active;
    active.AddEntry(L"abcd", L"old");
    active.PinEntry(L"abcd", L"pinned");
    active.BlockEntry(L"abcd", L"blocked");
    active.PromotedPhrases()[PackWubiCode(L"abcd")].push_back(L"phrase");
    const auto mapped = std::make_shared<WubiMappedDict>();
    active.ActiveDictionaries().push_back(mapped);
    active.PrimaryDictionary() = mapped;

    DictionaryState staged = active;
    staged.ClearUserEntries();
    staged.AddEntry(L"abcd", L"new");
    active.Swap(staged);

    QIQI_TEST_CHECK(active.UserEntries().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"new"});
    QIQI_TEST_CHECK(active.PinnedEntries().empty());
    QIQI_TEST_CHECK(active.BlockedEntries().empty());
    QIQI_TEST_CHECK(active.PromotedPhrases().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"phrase"});
    QIQI_TEST_CHECK(active.ActiveDictionaries().size() == 1 &&
        active.ActiveDictionaries().front() == mapped &&
        active.PrimaryDictionary() == mapped);

    const std::vector<std::wstring> previous_words{L"old", L"pinned"};
    QIQI_TEST_CHECK(staged.UserEntries().at(PackWubiCode(L"abcd")) ==
        previous_words);
    QIQI_TEST_CHECK(staged.PinnedEntries().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"pinned"});
    QIQI_TEST_CHECK(staged.BlockedEntries().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"blocked"});
}

void TestDictionaryRuntimeStore() {
    const RuntimeDirectory fixture;
    const auto user_path = fixture.Path() / L"user.txt";
    const auto phrase_path = fixture.Path() / L"phrase.qfreq";
    const auto user_channel = GetSyncChannelDirectoryForFile(user_path);

    DictionaryRuntime runtime;
    runtime.SetUserDictPath(user_path);
    runtime.SetPhraseFreqPath(phrase_path);
    QIQI_TEST_CHECK(runtime.UserDictPath() == user_path);
    QIQI_TEST_CHECK(runtime.PhraseFreqPath() == phrase_path);
    QIQI_TEST_CHECK(SUCCEEDED(runtime.AddUserEntryResult(L"abcd", L"runtime")));
    QIQI_TEST_CHECK(std::filesystem::exists(user_path));
    QIQI_TEST_CHECK(runtime.UserDictionaryEntries().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"runtime"});

    expected_published_directory = &user_channel;
    directory_published = false;
    runtime.SetUserDirectoryPublisher(RecordDirectoryPublication);
    QIQI_TEST_CHECK(SUCCEEDED(runtime.InitializeUserDictionarySharing()));
    QIQI_TEST_CHECK(directory_published);
    QIQI_TEST_CHECK(runtime.UserDictSyncVersion().baseline != GUID_NULL);

    QIQI_TEST_CHECK(SUCCEEDED(
        runtime.PromoteUserPhraseFrequencyResult(L"abcd", L"运行时词组")));
    QIQI_TEST_CHECK(std::filesystem::exists(phrase_path));
    QIQI_TEST_CHECK(runtime.PromotedPhrases().at(PackWubiCode(L"abcd")).front() ==
        L"运行时词组");
    QIQI_TEST_CHECK(runtime.PhraseFreqSyncVersion().baseline != GUID_NULL);

    DictionaryRuntime without_publisher;
    QIQI_TEST_CHECK(
        without_publisher.PublishPrimaryDictionarySnapshotResult() ==
        HRESULT_FROM_WIN32(ERROR_NOT_READY));
    without_publisher.SetUserDictPath(user_path);
    QIQI_TEST_CHECK(
        without_publisher.InitializeUserDictionarySharing() ==
        HRESULT_FROM_WIN32(ERROR_NOT_READY));
    expected_published_directory = nullptr;
}

} // namespace qiqi::test::dict_cases
