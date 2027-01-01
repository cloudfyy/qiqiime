// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config/configclient.h"
#include "common/platform/brokerctrl.h"
#include "common/config/configrpc.h"
#include "common/config/configwire.h"
#include "common/config/dataclient.h"
#include "common/support/wubicode.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/support/RAII.h"
#include "common/log/logger.h"
#include "common/support.h"

#include <wrl/client.h>
#include <gsl/gsl>
#include <cstdio>
#include <condition_variable>
#include <chrono>
#include <mutex>
#include <span>
#include <string_view>

namespace trace = qiqi::trace;

void WriteProbeLog(
    qiqi::log::Level,
    std::string_view message,
    const qiqi::log::LogContext&) noexcept {
    std::fwrite(
        message.data(),
        1,
        message.size(),
        stderr);
    std::fputc('\n', stderr);
}

int main(
    int argc,
    char* argv[]) {
    QIQI_TEST_CHECK(
        argv != nullptr);
    const std::span args(
        argv,
        gsl::narrow_cast<size_t>(
            argc));
    const bool read_only =
        args.size() == 2 &&
        std::string_view(
            gsl::at(args, 1)) ==
            "--read-only";
    const bool mutation_handoff =
        args.size() == 2 &&
        std::string_view(
            gsl::at(args, 1)) ==
            "--mutation-handoff";
    const bool handoff_control =
        args.size() == 2 &&
        std::string_view(
            gsl::at(args, 1)) ==
            "--handoff-control";
    const bool data_mutation =
        args.size() == 3 &&
        std::string_view(
            gsl::at(args, 1)) ==
            "--data-mutation";
    const bool reader_revision =
        args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--reader-revision";
    const bool save_revision =
        args.size() == 2 && std::string_view(gsl::at(args, 1)) == "--save-revision";
    const bool wake_writer =
        args.size() == 3 && std::string_view(gsl::at(args, 1)) == "--wake-writer";
    QIQI_TEST_CHECK(
        args.size() == 1 ||
        read_only ||
        mutation_handoff ||
        handoff_control ||
        data_mutation ||
        reader_revision ||
        save_revision ||
        wake_writer);
    qiqi::log::SetExternalLogWriter(
        &WriteProbeLog);
    const auto reset_log_writer = gsl::finally([]() noexcept {
        qiqi::log::SetExternalLogWriter(nullptr);
    });
    if (wake_writer) {
        const HRESULT result = qiqi::config::SignalBrokerWriteWake(qiqi::Utf8ToWide(gsl::at(args, 2)));
        std::cerr << "Wake writer hr=0x" << std::hex << gsl::narrow_cast<unsigned long>(result) << std::dec << '\n';
        return result == S_OK ? 0 : 1;
    }
    if (handoff_control) {
        const HRESULT result =
            qiqi::config::
                RequestBrokerHandoff();
        std::cerr
            << "Broker handoff hr=0x"
            << std::hex
            << gsl::narrow_cast<unsigned long>(
                   result)
            << std::dec
            << '\n';
        QIQI_TEST_CHECK(
            SUCCEEDED(result));
        return 0;
    }
    const HRESULT com =
        ::CoInitializeEx(
            nullptr,
            COINIT_APARTMENTTHREADED);
    QIQI_TEST_CHECK(
        SUCCEEDED(com));
    const auto uninitialize =
        gsl::finally(
            [com]() noexcept {
                if (SUCCEEDED(com)) {
                    ::CoUninitialize();
                }
            });
    Microsoft::WRL::ComPtr<
        IQiQiConfigBroker> direct;
    const HRESULT activation =
        ::CoCreateInstance(
            reader_revision ? qiqi::kClsidQiQiConfigReader : qiqi::kClsidQiQiConfigBroker,
            nullptr,
            CLSCTX_LOCAL_SERVER,
            IID_PPV_ARGS(&direct));
    std::cerr
        << "CoCreateInstance hr=0x"
        << std::hex
        << gsl::narrow_cast<unsigned long>(
               activation)
        << std::dec
        << '\n';
    if (mutation_handoff &&
        activation ==
            REGDB_E_CLASSNOTREG) {
        direct.Reset();
    } else {
        QIQI_TEST_CHECK(
            SUCCEEDED(activation) &&
            direct);
        const HRESULT blanket =
            ::CoSetProxyBlanket(
                direct.Get(),
                RPC_C_AUTHN_WINNT,
                RPC_C_AUTHZ_DEFAULT,
                nullptr,
                RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                RPC_C_IMP_LEVEL_IMPERSONATE,
                nullptr,
                EOAC_NONE);
        std::cerr
            << "CoSetProxyBlanket hr=0x"
            << std::hex
            << gsl::narrow_cast<
                unsigned long>(
                    blanket)
            << std::dec
            << '\n';
        QIQI_TEST_CHECK(
            SUCCEEDED(blanket));
    }

    if (reader_revision) {
        QIQI_CONFIG_TRACE_CONTEXT context{};
        QIQI_CONFIG_TRACE_RESULT trace_result{};
        ULONG size = 0;
        byte* raw = nullptr;
        const HRESULT result = direct->Read(0, &context, &size, &raw, &trace_result);
        const qiqi::ScopedCoTaskMem payload(raw);
        std::cerr << "Reader Read hr=0x" << std::hex << gsl::narrow_cast<unsigned long>(result)
                  << std::dec << '\n';
        QIQI_TEST_CHECK(result == S_OK);
        std::vector<uint8_t> bytes;
        qiqi::config::Snapshot snapshot;
        QIQI_TEST_CHECK(qiqi::config::ReadRpcBuffer(size, raw, bytes) == S_OK);
        QIQI_TEST_CHECK(qiqi::config::DecodeSnapshot(bytes, snapshot) == S_OK);
        QIQI_TEST_CHECK(snapshot.revision != 0 && snapshot.revision == trace_result.revision);
        std::cout << snapshot.revision << '\n';
        return 0;
    }

    qiqi::config::Snapshot initial;
    const trace::Context read_trace =
        trace::CreateContext();
    const HRESULT read_result =
        qiqi::config::ReadSnapshot(
            read_trace,
            initial);
    if (read_result != S_OK) {
        std::cerr
            << "ReadSnapshot failed "
               "hr=0x"
            << std::hex
            << gsl::narrow_cast<unsigned long>(
                   read_result)
            << std::dec
            << '\n';
    }
    QIQI_TEST_CHECK(
        read_result == S_OK);
    if (read_only) {
        QIQI_TEST_CHECK(
            initial.revision != 0);
        QIQI_TEST_CHECK(
            initial.commit_trace_id !=
            GUID_NULL);
        QIQI_TEST_CHECK(
            initial.commit_activity_id !=
            GUID_NULL);
        QIQI_TEST_CHECK(
            initial.commit_revision <=
            initial.revision);
        std::cout
            << "[PASS] Subscriber read "
               "retained broker commit "
               "lineage.\n";
        direct.Reset();
        return 0;
    }
    if (data_mutation) {
        qiqi::config::Snapshot saved;
        qiqi::QiQiConfig changed =
            initial.value;
        changed.user_dict_path =
            qiqi::Utf8ToWide(
                gsl::at(args, 2));
        const trace::Context save_trace =
            trace::CreateContext();
        QIQI_TEST_CHECK(
            qiqi::config::SaveSnapshot(
                {
                    initial.revision,
                    changed,
                },
                save_trace,
                saved) ==
            S_OK);
        const qiqi::data::Mutation
            mutation{
                .kind =
                    qiqi::data::Kind::
                        UserDictionary,
                .operation =
                    qiqi::data::
                        Operation::Add,
                .packed_code =
                    qiqi::PackWubiCode(
                        L"abcd"),
                .word = L"Broker写入",
            };
        qiqi::data::Result
            data_result;
        QIQI_TEST_CHECK(
            qiqi::data::Apply(
                qiqi::data::Request{.mutations = {mutation}, .user_dictionary_selection = changed.user_dict_path},
                data_result,
                trace::CreateContext()) ==
            S_OK);
        std::string raw;
        QIQI_TEST_CHECK(
            qiqi::
                ReadFileToUtf8String(
                    changed
                        .user_dict_path,
                    raw) &&
            raw.contains(
                "Broker"));
        std::string primary_text =
            "aaaa Broker主词\n";
        while (primary_text.size() <=
               qiqi::config::
                   kMaxConfigTransportBytes) {
            primary_text +=
                "# transport padding\n";
        }
        const qiqi::data::Mutation
            primary_mutation{
                .kind =
                    qiqi::data::Kind::
                        PrimaryDictionary,
                .operation =
                    qiqi::data::Operation::
                        Restore,
                .bytes =
                    std::vector<uint8_t>(
                        primary_text.begin(),
                        primary_text.end()),
            };
        qiqi::data::Result
            primary_result;
        QIQI_TEST_CHECK(
            qiqi::data::Apply(
                std::span(
                    &primary_mutation,
                    1),
                primary_result,
                trace::
                    CreateContext()) ==
            S_OK);
        QIQI_TEST_CHECK(
            !primary_result
                 .primary_dictionary_path
                 .empty());
        std::cout
            << "[PASS] Generic data "
               "Broker mutation succeeded.\n";
        direct.Reset();
        return 0;
    }
    if (mutation_handoff) {
        qiqi::config::Snapshot saved;
        const trace::Context save_trace =
            trace::CreateContext();
        const HRESULT save_result =
            qiqi::config::SaveSnapshot(
                {
                    initial.revision,
                    initial.value,
                },
                save_trace,
                saved);
        QIQI_TEST_CHECK(
            save_result == S_OK);
        QIQI_TEST_CHECK(
            saved.revision >
            initial.revision);
        QIQI_TEST_CHECK(
            saved.commit_trace_id ==
            save_trace.trace_id);
        QIQI_TEST_CHECK(
            saved.commit_activity_id !=
            GUID_NULL);
        QIQI_TEST_CHECK(
            saved.commit_revision ==
            saved.revision);
        std::cout
            << "[PASS] Desktop mutation "
               "handoff started a writable "
               "Broker.\n";
        direct.Reset();
        return 0;
    }

    qiqi::QiQiConfig changed =
        initial.value;
    changed.page_size =
        initial.value.page_size == 8
            ? 7
            : 8;
    qiqi::config::Snapshot saved;
    const trace::Context save_trace =
        trace::CreateContext();
    QIQI_TEST_CHECK(
        qiqi::config::SaveSnapshot(
            {
                initial.revision,
                std::move(changed),
            },
            save_trace,
            saved) == S_OK);
    QIQI_TEST_CHECK(
        saved.revision >
        initial.revision);
    QIQI_TEST_CHECK(
        saved.commit_trace_id ==
        save_trace.trace_id);
    QIQI_TEST_CHECK(
        saved.commit_activity_id !=
        GUID_NULL);
    QIQI_TEST_CHECK(
        saved.commit_revision ==
        saved.revision);

    if (save_revision) {
        std::cout << saved.revision << '\n';
        return 0;
    }

    std::mutex mutex;
    std::condition_variable condition;
    bool completed = false;
    HRESULT async_result =
        E_PENDING;
    qiqi::config::Snapshot async_read;
    const trace::Context async_read_trace =
        trace::CreateContext();
    const HRESULT submitted =
        qiqi::config::ReadSnapshotAsync(
            async_read_trace,
            [&](HRESULT result,
                const qiqi::config::
                    Snapshot& snapshot) {
                {
                    const std::scoped_lock lock(
                        mutex);
                    async_result = result;
                    async_read = snapshot;
                    completed = true;
                }
                condition.notify_one();
            });
    QIQI_TEST_CHECK(
        SUCCEEDED(submitted));
    {
        std::unique_lock lock(mutex);
        QIQI_TEST_CHECK(
            condition.wait_for(
                lock,
                std::chrono::seconds(10),
                [&]() {
                    return completed;
                }));
    }
    if (async_result != S_OK) {
        std::cerr
            << "Async Read failed "
               "hr=0x"
            << std::hex
            << gsl::narrow_cast<unsigned long>(
                   async_result)
            << std::dec
            << '\n';
    }
    QIQI_TEST_CHECK(
        async_result == S_OK);
    QIQI_TEST_CHECK(
        async_read.revision ==
        saved.revision);
    QIQI_TEST_CHECK(
        async_read.commit_trace_id ==
        saved.commit_trace_id);
    QIQI_TEST_CHECK(
        async_read.commit_activity_id ==
        saved.commit_activity_id);

    changed = saved.value;
    changed.page_size =
        saved.value.page_size == 6
            ? 5
            : 6;
    completed = false;
    async_result = E_PENDING;
    const trace::Context
        async_save_trace =
            trace::CreateContext();
    const HRESULT async_save =
        qiqi::config::SaveSnapshotAsync(
            {
                saved.revision,
                std::move(changed),
            },
            async_save_trace,
            [&](HRESULT result,
                const qiqi::config::
                    Snapshot& snapshot) {
                {
                    const std::scoped_lock lock(
                        mutex);
                    async_result = result;
                    async_read = snapshot;
                    completed = true;
                }
                condition.notify_one();
            });
    QIQI_TEST_CHECK(
        SUCCEEDED(async_save));
    {
        std::unique_lock lock(mutex);
        QIQI_TEST_CHECK(
            condition.wait_for(
                lock,
                std::chrono::seconds(10),
                [&]() {
                    return completed;
                }));
    }
    QIQI_TEST_CHECK(
        async_result == S_OK);
    QIQI_TEST_CHECK(
        async_read.revision >
        saved.revision);
    QIQI_TEST_CHECK(
        async_read.commit_trace_id ==
        async_save_trace.trace_id);
    QIQI_TEST_CHECK(
        async_read.commit_activity_id !=
        GUID_NULL);
    QIQI_TEST_CHECK(
        async_read.commit_revision ==
        async_read.revision);

    qiqi::config::Snapshot rejected;
    QIQI_TEST_CHECK(
        qiqi::config::SaveSnapshot(
            {
                initial.revision,
                initial.value,
            },
            trace::CreateContext(),
            rejected) ==
        HRESULT_FROM_WIN32(
            ERROR_REVISION_MISMATCH));
    std::cout
        << "[PASS] Synchronous and "
           "native-async DCOM broker "
           "calls succeeded.\n";
    direct.Reset();
    return 0;
}
