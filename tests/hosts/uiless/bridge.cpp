// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "QiQiUilessApi.h"

#include <windows.h>
#include <msctf.h>
#include <oleauto.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;

struct BstrDelete {
    void operator()(
        BSTR value) const noexcept {
        ::SysFreeString(value);
    }
};

using ScopedBstr =
    std::unique_ptr<
        std::remove_pointer_t<BSTR>,
        BstrDelete>;

constexpr size_t kMaximumHostText = 64 * 1024;
constexpr size_t kMaximumCandidateCount = 512;
constexpr size_t kMaximumCandidateText = 4096;
constexpr HRESULT kNotActive = HRESULT_FROM_WIN32(ERROR_NOT_READY);
std::atomic_uint32_t g_last_stage{
    QIQI_UILESS_STAGE_NONE};

void SetLastStage(
    uint32_t stage) noexcept {
    g_last_stage.store(
        stage,
        std::memory_order_relaxed);
}

class UilessSession;

class UiElementSink final : public ITfUIElementSink {
public:
    explicit UiElementSink(UilessSession& session) noexcept
        : session_(session) {}

    STDMETHODIMP QueryInterface(
        REFIID interface_id,
        void** object) noexcept override;
    STDMETHODIMP_(ULONG) AddRef() noexcept override;
    STDMETHODIMP_(ULONG) Release() noexcept override;
    STDMETHODIMP BeginUIElement(
        DWORD element_id,
        BOOL* show) noexcept override;
    STDMETHODIMP UpdateUIElement(
        DWORD element_id) noexcept override;
    STDMETHODIMP EndUIElement(
        DWORD element_id) noexcept override;

    DWORD ActiveElementId() const noexcept;

private:
    UilessSession& session_;
    long references_ = 1;
    DWORD active_element_id_ =
        TF_INVALID_UIELEMENTID;
};

using EditCallback =
    HRESULT (*)(TfEditCookie, void*) noexcept;

class CallbackEditSession final : public ITfEditSession {
public:
    CallbackEditSession(
        EditCallback callback,
        void* state) noexcept
        : callback_(callback), state_(state) {}

    STDMETHODIMP QueryInterface(
        REFIID interface_id,
        void** object) noexcept override {
        if (!object) {
            return E_INVALIDARG;
        }
        if (!IsEqualIID(
                interface_id, IID_IUnknown) &&
            !IsEqualIID(
                interface_id, IID_ITfEditSession)) {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        *object =
            static_cast<ITfEditSession*>(
                this);
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG)
    AddRef() noexcept override {
        return static_cast<ULONG>(
            ::InterlockedIncrement(
                &references_));
    }

    STDMETHODIMP_(ULONG)
    Release() noexcept override {
        const ULONG remaining =
            static_cast<ULONG>(
                ::InterlockedDecrement(
                    &references_));
        if (remaining == 0) {
            delete this;
        }
        return remaining;
    }

    STDMETHODIMP DoEditSession(
        TfEditCookie cookie) noexcept override {
        return callback_(cookie, state_);
    }

private:
    EditCallback callback_;
    void* state_;
    long references_ = 1;
};

class HostState final {
public:
    HostState() noexcept {
        state_.struct_size =
            sizeof(state_);
        state_.selected_index =
            QIQI_UILESS_NO_SELECTION;
    }

    void ClearPresentation() noexcept {
        const std::lock_guard lock(
            mutex_);
        state_.candidate_visible = 0;
        state_.candidate_count = 0;
        state_.page_count = 0;
        state_.current_page = 0;
        state_.current_page_start = 0;
        state_.current_page_end = 0;
        state_.selected_index =
            QIQI_UILESS_NO_SELECTION;
        candidates_.clear();
        ++state_.revision;
    }

    void SetActive(
        bool active) noexcept {
        const std::lock_guard lock(
            mutex_);
        if (state_.active !=
            static_cast<uint32_t>(active)) {
            ++state_.revision;
        }
        state_.active =
            static_cast<uint32_t>(active);
    }

    void SetFocused(
        bool focused) noexcept {
        const std::lock_guard lock(
            mutex_);
        if (state_.focused !=
            static_cast<uint32_t>(focused)) {
            ++state_.revision;
        }
        state_.focused =
            static_cast<uint32_t>(focused);
    }

    void SetLastResult(
        HRESULT result) noexcept {
        const std::lock_guard lock(
            mutex_);
        state_.last_hresult =
            result;
    }

    void SetLastUiResult(
        HRESULT result) noexcept {
        const std::lock_guard lock(
            mutex_);
        state_.last_ui_hresult =
            result;
    }

    void OnBegin() noexcept {
        const std::lock_guard lock(
            mutex_);
        ++state_.begin_count;
        state_.candidate_visible = 1;
        ++state_.revision;
    }

    void OnEnd() noexcept {
        const std::lock_guard lock(
            mutex_);
        ++state_.end_count;
        state_.candidate_visible = 0;
        state_.candidate_count = 0;
        state_.page_count = 0;
        state_.current_page = 0;
        state_.current_page_start = 0;
        state_.current_page_end = 0;
        state_.selected_index =
            QIQI_UILESS_NO_SELECTION;
        candidates_.clear();
        ++state_.revision;
    }

    void PublishCandidates(
        std::vector<std::wstring> candidates,
        const std::vector<UINT>& page_starts,
        UINT current_page,
        UINT selection) {
        const std::lock_guard lock(
            mutex_);
        const uint32_t page_count =
            static_cast<uint32_t>(
                page_starts.size());
        const uint32_t candidate_count =
            static_cast<uint32_t>(
                candidates.size());
        uint32_t page_start = 0;
        uint32_t page_end =
            candidate_count;
        if (current_page <
            page_starts.size()) {
            page_start =
                static_cast<uint32_t>(
                    page_starts[current_page]);
            page_end =
                current_page + 1 <
                        page_starts.size()
                    ? static_cast<uint32_t>(
                          page_starts[
                              current_page +
                              1])
                    : candidate_count;
        }
        candidates_.swap(candidates);
        state_.candidate_visible = 1;
        state_.candidate_count =
            candidate_count;
        state_.page_count =
            page_count;
        state_.current_page =
            current_page;
        state_.current_page_start =
            page_start;
        state_.current_page_end =
            page_end;
        state_.selected_index =
            selection;
        ++state_.update_count;
        ++state_.revision;
    }

    void PublishText(
        std::wstring text,
        std::wstring composition) {
        const std::lock_guard lock(
            mutex_);
        if (text == text_ &&
            composition == composition_) {
            return;
        }
        text_.swap(text);
        composition_.swap(composition);
        state_.text_length =
            static_cast<uint32_t>(
                text_.size());
        state_.composition_length =
            static_cast<uint32_t>(
                composition_.size());
        ++state_.revision;
    }

    QiQiUilessState Snapshot()
        const noexcept {
        const std::lock_guard lock(
            mutex_);
        return state_;
    }

    HRESULT CopyCandidate(
        uint32_t index,
        wchar_t* buffer,
        uint32_t capacity,
        uint32_t* required)
        const noexcept {
        if (!required) {
            return E_INVALIDARG;
        }
        const std::lock_guard lock(
            mutex_);
        if (index >=
            candidates_.size()) {
            *required = 0;
            return E_BOUNDS;
        }
        const auto& value =
            candidates_[index];
        return CopyString(
            value,
            buffer,
            capacity,
            required);
    }

    HRESULT CopyText(
        wchar_t* buffer,
        uint32_t capacity,
        uint32_t* required)
        const noexcept {
        if (!required) {
            return E_INVALIDARG;
        }
        const std::lock_guard lock(
            mutex_);
        return CopyString(
            text_,
            buffer,
            capacity,
            required);
    }

    HRESULT CopyComposition(
        wchar_t* buffer,
        uint32_t capacity,
        uint32_t* required)
        const noexcept {
        if (!required) {
            return E_INVALIDARG;
        }
        const std::lock_guard lock(
            mutex_);
        return CopyString(
            composition_,
            buffer,
            capacity,
            required);
    }

private:
    static HRESULT CopyString(
        const std::wstring& value,
        wchar_t* buffer,
        uint32_t capacity,
        uint32_t* required) noexcept {
        const size_t needed =
            value.size() + 1;
        if (needed >
            std::numeric_limits<
                uint32_t>::max()) {
            *required =
                std::numeric_limits<
                    uint32_t>::max();
            return E_BOUNDS;
        }
        *required =
            static_cast<uint32_t>(
                needed);
        if (!buffer ||
            capacity == 0) {
            return S_OK;
        }
        if (capacity <
            static_cast<uint32_t>(
                needed)) {
            if (capacity > 0) {
                buffer[0] = L'\0';
            }
            return HRESULT_FROM_WIN32(
                ERROR_INSUFFICIENT_BUFFER);
        }
        std::copy(
            value.begin(),
            value.end(),
            buffer);
        buffer[value.size()] =
            L'\0';
        return S_OK;
    }

    mutable std::mutex mutex_;
    QiQiUilessState state_{};
    std::wstring text_;
    std::wstring composition_;
    std::vector<std::wstring>
        candidates_;
};

class UilessSession final {
public:
    ~UilessSession() noexcept {
        std::ignore = Shutdown();
    }

    HRESULT Initialize(
        HWND host_window) noexcept {
        if (state_.Snapshot().active) {
            return S_FALSE;
        }
        owner_thread_ =
            ::GetCurrentThreadId();
        SetLastStage(
            QIQI_UILESS_STAGE_COM_INITIALIZE);
        const HRESULT com_result =
            ::CoInitializeEx(
                nullptr,
                COINIT_APARTMENTTHREADED);
        if (FAILED(com_result)) {
            return com_result;
        }
        com_initialized_ = true;
        HRESULT result =
            InitializeCore(
                host_window);
        if (FAILED(result)) {
            std::ignore = Shutdown();
        }
        return result;
    }

    HRESULT Shutdown() noexcept {
        if (owner_thread_ != 0 &&
            ::GetCurrentThreadId() !=
                owner_thread_) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_THREAD_ID);
        }
        HRESULT first =
            S_OK;
        const auto remember =
            [&first](
                HRESULT value) noexcept {
                if (SUCCEEDED(first) &&
                    FAILED(value)) {
                    first = value;
                }
            };
        if (host_window_ &&
            focus_associated_ &&
            thread_manager_) {
            ComPtr<ITfDocumentMgr>
                restored;
            remember(
                thread_manager_
                    ->AssociateFocus(
                        host_window_,
                        previous_document_
                            .Get(),
                        restored
                            .ReleaseAndGetAddressOf()));
        }
        focus_associated_ = false;
        host_window_ = nullptr;
        previous_document_.Reset();
        if (thread_manager_ &&
            state_.Snapshot().focused) {
            remember(
                thread_manager_->SetFocus(
                    nullptr));
        }
        state_.SetFocused(false);
        if (document_) {
            remember(
                document_->Pop(
                    TF_POPF_ALL));
            document_.Reset();
        }
        if (ui_source_ &&
            ui_cookie_ !=
                TF_INVALID_COOKIE) {
            remember(
                ui_source_->UnadviseSink(
                    ui_cookie_));
        }
        ui_cookie_ =
            TF_INVALID_COOKIE;
        ui_source_.Reset();
        sink_.Reset();
        context_.Reset();
        key_manager_.Reset();
        ui_manager_.Reset();
        if (manager_active_ &&
            thread_manager_) {
            remember(
                thread_manager_
                    ->Deactivate());
        }
        manager_active_ = false;
        thread_manager_.Reset();
        state_.SetActive(false);
        state_.ClearPresentation();
        if (com_initialized_) {
            ::CoUninitialize();
            com_initialized_ = false;
        }
        owner_thread_ = 0;
        state_.SetLastResult(first);
        return first;
    }

    HRESULT SetFocus(
        bool focused) noexcept {
        const HRESULT affinity =
            CheckThread();
        if (FAILED(affinity)) {
            return RecordResult(
                affinity);
        }
        if (!thread_manager_ ||
            !document_) {
            return RecordResult(
                kNotActive);
        }
        const HRESULT result =
            focused
                ? thread_manager_->SetFocus(
                      document_.Get())
                : thread_manager_->SetFocus(
                      nullptr);
        if (SUCCEEDED(result)) {
            state_.SetFocused(
                focused);
        }
        return RecordResult(result);
    }

    HRESULT ProcessKeyDown(
        uint32_t virtual_key,
        uint32_t key_data,
        int32_t* eaten) noexcept {
        if (!eaten) {
            return RecordResult(
                E_INVALIDARG);
        }
        *eaten = 0;
        const HRESULT affinity =
            CheckThread();
        if (FAILED(affinity)) {
            return RecordResult(
                affinity);
        }
        if (!key_manager_ ||
            !context_) {
            return RecordResult(
                kNotActive);
        }
        BOOL must_process = FALSE;
        HRESULT result =
            key_manager_
                ->TestKeyDown(
                    virtual_key,
                    static_cast<LPARAM>(
                        key_data),
                    &must_process);
        BOOL consumed = FALSE;
        if (SUCCEEDED(result) &&
            must_process) {
            result =
                key_manager_
                    ->KeyDown(
                        virtual_key,
                        static_cast<LPARAM>(
                            key_data),
                        &consumed);
        }
        if (SUCCEEDED(result) &&
            must_process) {
            *eaten =
                consumed ? 1 : 0;
            const HRESULT text_result =
                RefreshText();
            if (FAILED(text_result)) {
                return RecordResult(
                    text_result);
            }
        }
        return RecordResult(result);
    }

    HRESULT ProcessKeyUp(
        uint32_t virtual_key,
        uint32_t key_data,
        int32_t* eaten) noexcept {
        if (!eaten) {
            return RecordResult(
                E_INVALIDARG);
        }
        *eaten = 0;
        const HRESULT affinity =
            CheckThread();
        if (FAILED(affinity)) {
            return RecordResult(
                affinity);
        }
        if (!key_manager_ ||
            !context_) {
            return RecordResult(
                kNotActive);
        }
        BOOL must_process = FALSE;
        HRESULT result =
            key_manager_
                ->TestKeyUp(
                    virtual_key,
                    static_cast<LPARAM>(
                        key_data),
                    &must_process);
        BOOL consumed = FALSE;
        if (SUCCEEDED(result) &&
            must_process) {
            result =
                key_manager_
                    ->KeyUp(
                        virtual_key,
                        static_cast<LPARAM>(
                            key_data),
                        &consumed);
        }
        if (SUCCEEDED(result) &&
            must_process) {
            *eaten =
                consumed ? 1 : 0;
        }
        return RecordResult(result);
    }

    HRESULT SelectCandidate(
        uint32_t index) noexcept {
        const HRESULT affinity =
            CheckThread();
        if (FAILED(affinity)) {
            return RecordResult(
                affinity);
        }
        ComPtr<
            ITfCandidateListUIElementBehavior>
            behavior;
        HRESULT result =
            GetActiveBehavior(
                behavior);
        if (FAILED(result)) {
            return RecordResult(
                result);
        }
        result =
            behavior->SetSelection(
                index);
        if (SUCCEEDED(result)) {
            result =
                behavior->Finalize();
        }
        return RecordResult(result);
    }

    HRESULT AbortCandidate() noexcept {
        const HRESULT affinity =
            CheckThread();
        if (FAILED(affinity)) {
            return RecordResult(
                affinity);
        }
        ComPtr<
            ITfCandidateListUIElementBehavior>
            behavior;
        HRESULT result =
            GetActiveBehavior(
                behavior);
        if (FAILED(result)) {
            return RecordResult(
                result);
        }
        return RecordResult(
            behavior->Abort());
    }

    HRESULT ClearText() noexcept {
        const HRESULT affinity =
            CheckThread();
        if (FAILED(affinity)) {
            return RecordResult(
                affinity);
        }
        if (!context_) {
            return RecordResult(
                kNotActive);
        }
        auto clear =
            [this](
                TfEditCookie cookie)
            noexcept -> HRESULT {
                ComPtr<ITfRange> start;
                ComPtr<ITfRange> end;
                HRESULT result =
                    context_->GetStart(
                        cookie,
                        &start);
                if (FAILED(result)) {
                    return result;
                }
                result =
                    context_->GetEnd(
                        cookie,
                        &end);
                if (FAILED(result)) {
                    return result;
                }
                result =
                    start
                        ->ShiftEndToRange(
                            cookie,
                            end.Get(),
                            TF_ANCHOR_END);
                if (FAILED(result)) {
                    return result;
                }
                return start->SetText(
                    cookie,
                    0,
                    L"",
                    0);
            };
        HRESULT result =
            RequestEditSession(
                TF_ES_SYNC |
                    TF_ES_READWRITE,
                clear);
        if (SUCCEEDED(result)) {
            result = RefreshText();
        }
        return RecordResult(result);
    }

    HRESULT GetState(
        QiQiUilessState* output)
        noexcept {
        if (!output) {
            return RecordResult(
                E_POINTER);
        }
        if (output->struct_size <
            sizeof(
                QiQiUilessState)) {
            return RecordResult(
                HRESULT_FROM_WIN32(
                    ERROR_INSUFFICIENT_BUFFER));
        }
        const HRESULT affinity =
            CheckThread();
        if (FAILED(affinity)) {
            return RecordResult(
                affinity);
        }
        HRESULT result = S_OK;
        if (context_) {
            result =
                RefreshText();
        }
        const QiQiUilessState
            snapshot =
                state_.Snapshot();
        *output = snapshot;
        return RecordResult(result);
    }

    HRESULT GetCandidate(
        uint32_t index,
        wchar_t* buffer,
        uint32_t capacity,
        uint32_t* required)
        noexcept {
        return state_.CopyCandidate(
            index,
            buffer,
            capacity,
            required);
    }

    HRESULT GetText(
        wchar_t* buffer,
        uint32_t capacity,
        uint32_t* required)
        noexcept {
        return state_.CopyText(
            buffer,
            capacity,
            required);
    }

    HRESULT GetComposition(
        wchar_t* buffer,
        uint32_t capacity,
        uint32_t* required)
        noexcept {
        return state_.CopyComposition(
            buffer,
            capacity,
            required);
    }

    void OnBeginElement(
        DWORD) noexcept {
        state_.OnBegin();
    }

    HRESULT OnUpdateElement(
        DWORD element_id) noexcept {
        const HRESULT result =
            RefreshCandidates(
                element_id);
        if (result != E_NOINTERFACE) {
            state_.SetLastUiResult(
                result);
        }
        return result;
    }

    void OnEndElement(
        DWORD) noexcept {
        state_.OnEnd();
    }

private:
    HRESULT InitializeCore(
        HWND requested_window);

    HRESULT CheckThread()
        const noexcept {
        if (owner_thread_ == 0 ||
            ::GetCurrentThreadId() !=
                owner_thread_) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_THREAD_ID);
        }
        return state_.Snapshot().active
            ? S_OK
            : kNotActive;
    }

    HRESULT RecordResult(
        HRESULT result) noexcept {
        state_.SetLastResult(result);
        return result;
    }

    template <typename Callback>
    HRESULT RequestEditSession(
        DWORD flags,
        Callback& callback)
        noexcept {
        if (!context_) {
            return kNotActive;
        }
        const auto thunk =
            [](TfEditCookie cookie,
               void* state) noexcept
            -> HRESULT {
                auto& typed =
                    *static_cast<
                        Callback*>(
                        state);
                try {
                    return typed(cookie);
                } catch (
                    const std::bad_alloc&) {
                    return E_OUTOFMEMORY;
                }
            };
        auto* const raw =
            new (std::nothrow)
                CallbackEditSession(
                    thunk,
                    &callback);
        if (!raw) {
            return E_OUTOFMEMORY;
        }
        ComPtr<ITfEditSession>
            edit_session;
        edit_session.Attach(raw);
        HRESULT session_result =
            E_UNEXPECTED;
        const HRESULT request_result =
            context_->RequestEditSession(
                client_id_,
                edit_session.Get(),
                flags,
                &session_result);
        return SUCCEEDED(
                   request_result)
            ? session_result
            : request_result;
    }

    static HRESULT ReadRange(
        ITfRange* range,
        TfEditCookie cookie,
        std::wstring& output);

    HRESULT RefreshText() noexcept;
    HRESULT RefreshCandidates(
        DWORD element_id) noexcept;

    HRESULT GetActiveBehavior(
        ComPtr<
            ITfCandidateListUIElementBehavior>&
            behavior);

    HostState state_;
    DWORD owner_thread_ = 0;
    HWND host_window_ = nullptr;
    bool com_initialized_ = false;
    bool manager_active_ = false;
    bool focus_associated_ = false;
    TfClientId client_id_ =
        TF_CLIENTID_NULL;
    DWORD ui_cookie_ =
        TF_INVALID_COOKIE;
    ComPtr<ITfThreadMgr>
        thread_manager_;
    ComPtr<ITfUIElementMgr>
        ui_manager_;
    ComPtr<ITfSource> ui_source_;
    ComPtr<UiElementSink> sink_;
    ComPtr<ITfKeystrokeMgr>
        key_manager_;
    ComPtr<ITfDocumentMgr> document_;
    ComPtr<ITfDocumentMgr>
        previous_document_;
    ComPtr<ITfContext> context_;
};

STDMETHODIMP
UiElementSink::QueryInterface(
    REFIID interface_id,
    void** object) noexcept {
    if (!object) {
        return E_INVALIDARG;
    }
    if (!IsEqualIID(
            interface_id, IID_IUnknown) &&
        !IsEqualIID(
            interface_id,
            IID_ITfUIElementSink)) {
        *object = nullptr;
        return E_NOINTERFACE;
    }
    *object =
        static_cast<ITfUIElementSink*>(
            this);
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
UiElementSink::AddRef() noexcept {
    return static_cast<ULONG>(
        ::InterlockedIncrement(
            &references_));
}

STDMETHODIMP_(ULONG)
UiElementSink::Release() noexcept {
    const ULONG remaining =
        static_cast<ULONG>(
            ::InterlockedDecrement(
                &references_));
    if (remaining == 0) {
        delete this;
    }
    return remaining;
}

STDMETHODIMP
UiElementSink::BeginUIElement(
    DWORD,
    BOOL* show) noexcept {
    if (!show) {
        return E_INVALIDARG;
    }
    *show = FALSE;
    return S_OK;
}

STDMETHODIMP
UiElementSink::UpdateUIElement(
    DWORD element_id) noexcept {
    const HRESULT result =
        session_.OnUpdateElement(
            element_id);
    if (result == E_NOINTERFACE) {
        return S_OK;
    }
    if (FAILED(result)) {
        if (active_element_id_ !=
            TF_INVALID_UIELEMENTID) {
            session_.OnEndElement(
                active_element_id_);
        }
        active_element_id_ =
            element_id;
        session_.OnBeginElement(
            element_id);
        return result;
    }
    if (active_element_id_ !=
        element_id) {
        if (active_element_id_ !=
            TF_INVALID_UIELEMENTID) {
            session_.OnEndElement(
                active_element_id_);
        }
        active_element_id_ =
            element_id;
        session_.OnBeginElement(
            element_id);
    }
    return S_OK;
}

STDMETHODIMP
UiElementSink::EndUIElement(
    DWORD element_id) noexcept {
    if (element_id !=
        active_element_id_) {
        return S_OK;
    }
    active_element_id_ =
        TF_INVALID_UIELEMENTID;
    session_.OnEndElement(
        element_id);
    return S_OK;
}

DWORD
UiElementSink::ActiveElementId()
    const noexcept {
    return active_element_id_;
}

HRESULT
UilessSession::InitializeCore(
    HWND requested_window) {
    SetLastStage(
        QIQI_UILESS_STAGE_CREATE_THREAD_MANAGER);
    ComPtr<ITfThreadMgr2>
        thread_manager_2;
    HRESULT result =
        ::CoCreateInstance(
            CLSID_TF_ThreadMgr,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(
                &thread_manager_2));
    if (FAILED(result)) {
        return result;
    }
    constexpr DWORD flags =
        TF_TMAE_UIELEMENTENABLEDONLY;
    SetLastStage(
        QIQI_UILESS_STAGE_ACTIVATE_THREAD_MANAGER);
    result =
        thread_manager_2
            ->ActivateEx(
                &client_id_,
                flags);
    if (FAILED(result) ||
        client_id_ ==
            TF_CLIENTID_NULL) {
        return SUCCEEDED(result)
            ? E_UNEXPECTED
            : result;
    }
    manager_active_ = true;
    SetLastStage(
        QIQI_UILESS_STAGE_QUERY_THREAD_INTERFACES);
    result =
        thread_manager_2.As(
            &thread_manager_);
    if (FAILED(result)) {
        return result;
    }
    result =
        thread_manager_2.As(
            &ui_manager_);
    if (FAILED(result)) {
        return result;
    }
    result =
        thread_manager_2.As(
            &ui_source_);
    if (FAILED(result)) {
        return result;
    }
    UiElementSink* const sink =
        new (std::nothrow)
            UiElementSink(*this);
    if (!sink) {
        return E_OUTOFMEMORY;
    }
    sink_.Attach(sink);
    SetLastStage(
        QIQI_UILESS_STAGE_ADVISE_UI_SINK);
    result =
        ui_source_->AdviseSink(
            IID_ITfUIElementSink,
            sink_.Get(),
            &ui_cookie_);
    if (FAILED(result)) {
        return result;
    }
    SetLastStage(
        QIQI_UILESS_STAGE_QUERY_KEY_MANAGER);
    result =
        thread_manager_.As(
            &key_manager_);
    if (FAILED(result)) {
        return result;
    }
    SetLastStage(
        QIQI_UILESS_STAGE_CREATE_DOCUMENT);
    result =
        thread_manager_
            ->CreateDocumentMgr(
                &document_);
    if (FAILED(result)) {
        return result;
    }
    TfEditCookie owner_cookie =
        TF_INVALID_EDIT_COOKIE;
    SetLastStage(
        QIQI_UILESS_STAGE_CREATE_CONTEXT);
    result =
        document_->CreateContext(
            client_id_,
            0,
            nullptr,
            &context_,
            &owner_cookie);
    if (FAILED(result)) {
        return result;
    }
    SetLastStage(
        QIQI_UILESS_STAGE_PUSH_CONTEXT);
    result =
        document_->Push(
            context_.Get());
    if (FAILED(result)) {
        return result;
    }
    host_window_ =
        requested_window
            ? requested_window
            : ::GetForegroundWindow();
    if (host_window_) {
        SetLastStage(
            QIQI_UILESS_STAGE_ASSOCIATE_FOCUS);
        ComPtr<ITfDocumentMgr>
            replaced;
        result =
            thread_manager_
                ->AssociateFocus(
                    host_window_,
                    document_.Get(),
                    replaced
                        .ReleaseAndGetAddressOf());
        if (FAILED(result)) {
            return result;
        }
        previous_document_ =
            std::move(replaced);
        focus_associated_ = true;
    }
    SetLastStage(
        QIQI_UILESS_STAGE_SET_FOCUS);
    result =
        thread_manager_->SetFocus(
            document_.Get());
    if (FAILED(result)) {
        return result;
    }
    state_.SetFocused(true);
    SetLastStage(
        QIQI_UILESS_STAGE_READ_TEXT);
    result = RefreshText();
    if (FAILED(result)) {
        return result;
    }
    state_.SetActive(true);
    SetLastStage(
        QIQI_UILESS_STAGE_READY);
    return S_OK;
}

HRESULT
UilessSession::ReadRange(
    ITfRange* range,
    TfEditCookie cookie,
    std::wstring& output) {
    if (!range) {
        return E_POINTER;
    }
    ComPtr<ITfRange> reader;
    HRESULT result =
        range->Clone(&reader);
    if (FAILED(result)) {
        return result;
    }
    std::array<wchar_t, 512>
        characters{};
    for (;;) {
        ULONG copied = 0;
        result =
            reader->GetText(
                cookie,
                TF_TF_MOVESTART,
                characters.data(),
                static_cast<ULONG>(
                    characters.size()),
                &copied);
        if (FAILED(result)) {
            return result;
        }
        if (copied == 0) {
            return S_OK;
        }
        if (output.size() +
                copied >
            kMaximumHostText) {
            return HRESULT_FROM_WIN32(
                ERROR_INSUFFICIENT_BUFFER);
        }
        output.append(
            characters.data(),
            copied);
    }
}

HRESULT
UilessSession::RefreshText()
    noexcept {
    if (!context_) {
        return kNotActive;
    }
    std::wstring text;
    std::wstring composition;
    auto read =
        [this, &text, &composition](
            TfEditCookie cookie)
        -> HRESULT {
            ComPtr<ITfRange> start;
            ComPtr<ITfRange> end;
            HRESULT result =
                context_->GetStart(
                    cookie,
                    &start);
            if (FAILED(result)) {
                return result;
            }
            result =
                context_->GetEnd(
                    cookie,
                    &end);
            if (FAILED(result)) {
                return result;
            }
            result =
                start
                    ->ShiftEndToRange(
                        cookie,
                        end.Get(),
                        TF_ANCHOR_END);
            if (FAILED(result)) {
                return result;
            }
            result =
                ReadRange(
                    start.Get(),
                    cookie,
                    text);
            if (FAILED(result)) {
                return result;
            }
            ComPtr<
                ITfContextComposition>
                compositions;
            result =
                context_.As(
                    &compositions);
            if (FAILED(result)) {
                return result;
            }
            ComPtr<
                IEnumITfCompositionView>
                views;
            result =
                compositions
                    ->EnumCompositions(
                        &views);
            if (FAILED(result)) {
                return result;
            }
            for (;;) {
                ComPtr<
                    ITfCompositionView>
                    view;
                ULONG fetched = 0;
                result =
                    views->Next(
                        1,
                        &view,
                        &fetched);
                if (result ==
                    S_FALSE) {
                    break;
                }
                if (FAILED(result) ||
                    fetched != 1 ||
                    !view) {
                    return SUCCEEDED(
                               result)
                        ? E_UNEXPECTED
                        : result;
                }
                ComPtr<ITfRange>
                    range;
                result =
                    view->GetRange(
                        &range);
                if (FAILED(result)) {
                    return result;
                }
                result =
                    ReadRange(
                        range.Get(),
                        cookie,
                        composition);
                if (FAILED(result)) {
                    return result;
                }
            }
            return S_OK;
        };
    HRESULT result =
        RequestEditSession(
            TF_ES_SYNC |
                TF_ES_READ,
            read);
    if (SUCCEEDED(result)) {
        try {
            state_.PublishText(
                std::move(text),
                std::move(
                    composition));
        } catch (
            const std::bad_alloc&) {
            result =
                E_OUTOFMEMORY;
        }
    }
    return result;
}

HRESULT
UilessSession::RefreshCandidates(
    DWORD element_id) noexcept {
    if (!ui_manager_) {
        return E_UNEXPECTED;
    }
    ComPtr<ITfUIElement> element;
    HRESULT result =
        ui_manager_->GetUIElement(
            element_id,
            &element);
    if (FAILED(result) ||
        !element) {
        return FAILED(result)
            ? result
            : E_UNEXPECTED;
    }
    ComPtr<
        ITfCandidateListUIElement>
        candidates;
    result =
        element.As(&candidates);
    if (FAILED(result)) {
        return result;
    }
    UINT count = 0;
    result =
        candidates->GetCount(
            &count);
    if (FAILED(result) ||
        count >
            kMaximumCandidateCount) {
        return FAILED(result)
            ? result
            : E_BOUNDS;
    }
    UINT selection =
        QIQI_UILESS_NO_SELECTION;
    result =
        candidates->GetSelection(
            &selection);
    if (result == S_FALSE) {
        selection =
            QIQI_UILESS_NO_SELECTION;
        result = S_OK;
    }
    if (FAILED(result)) {
        return result;
    }
    UINT page_count = 0;
    result =
        candidates->GetPageIndex(
            nullptr,
            0,
            &page_count);
    if (FAILED(result) ||
        page_count >
            kMaximumCandidateCount) {
        return FAILED(result)
            ? result
            : E_BOUNDS;
    }
    try {
        std::vector<UINT>
            page_starts(
                page_count,
                0);
        if (page_count != 0) {
            result =
                candidates->GetPageIndex(
                    page_starts.data(),
                    page_count,
                    &page_count);
            if (FAILED(result)) {
                return result;
            }
        }
        UINT current_page = 0;
        result =
            candidates->GetCurrentPage(
                &current_page);
        if (FAILED(result)) {
            return result;
        }
        std::vector<std::wstring>
            strings;
        strings.reserve(count);
        for (UINT index = 0;
             index < count;
             ++index) {
            BSTR raw_value = nullptr;
            result =
                candidates->GetString(
                    index,
                    &raw_value);
            const ScopedBstr value(
                raw_value);
            if (FAILED(result)) {
                return result;
            }
            const UINT length =
                ::SysStringLen(
                    value.get());
            if (!value ||
                length >
                    kMaximumCandidateText) {
                return E_BOUNDS;
            }
            strings.emplace_back(
                value.get(),
                length);
        }
        state_.PublishCandidates(
            std::move(strings),
            page_starts,
            current_page,
            selection);
        return S_OK;
    } catch (
        const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

HRESULT
UilessSession::GetActiveBehavior(
    ComPtr<
        ITfCandidateListUIElementBehavior>&
        behavior) {
    if (!ui_manager_ || !sink_) {
        return kNotActive;
    }
    const DWORD element_id =
        sink_->ActiveElementId();
    if (element_id ==
        TF_INVALID_UIELEMENTID) {
        return E_NOINTERFACE;
    }
    ComPtr<ITfUIElement> element;
    HRESULT result =
        ui_manager_->GetUIElement(
            element_id,
            &element);
    if (FAILED(result) ||
        !element) {
        return FAILED(result)
            ? result
            : E_UNEXPECTED;
    }
    return element.As(
        &behavior);
}

std::mutex g_session_mutex;
std::unique_ptr<UilessSession>
    g_session;

UilessSession* CurrentSession()
    noexcept {
    return g_session.get();
}

template <typename Callback>
int32_t WithSession(
    Callback&& callback) {
    const std::lock_guard lock(
        g_session_mutex);
    auto* const session =
        CurrentSession();
    if (!session) {
        return kNotActive;
    }
    try {
        return callback(*session);
    } catch (
        const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

} // namespace

extern "C" {

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessInitialize(
    void* host_window) {
    const std::lock_guard lock(
        g_session_mutex);
    if (g_session) {
        return S_FALSE;
    }
    try {
        auto session =
            std::make_unique<
                UilessSession>();
        const HRESULT result =
            session->Initialize(
                static_cast<HWND>(
                    host_window));
        if (SUCCEEDED(result)) {
            g_session =
                std::move(session);
        }
        return result;
    } catch (
        const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessShutdown(void) {
    const std::lock_guard lock(
        g_session_mutex);
    if (!g_session) {
        return S_OK;
    }
    const HRESULT result =
        g_session->Shutdown();
    if (result ==
        HRESULT_FROM_WIN32(
            ERROR_INVALID_THREAD_ID)) {
        return result;
    }
    g_session.reset();
    if (SUCCEEDED(result)) {
        SetLastStage(
            QIQI_UILESS_STAGE_NONE);
    }
    return result;
}

QIQI_UILESS_API uint32_t QIQI_UILESS_CALL
QiQiUilessGetLastStage(void) {
    return g_last_stage.load(
        std::memory_order_relaxed);
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessSetFocus(
    uint32_t focused) {
    return WithSession(
        [focused](
            UilessSession& session) {
            return session.SetFocus(
                focused != 0);
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessProcessKeyDown(
    uint32_t virtual_key,
    uint32_t key_data,
    int32_t* eaten) {
    return WithSession(
        [virtual_key,
         key_data,
         eaten](
            UilessSession& session) {
            return session.ProcessKeyDown(
                virtual_key,
                key_data,
                eaten);
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessProcessKeyUp(
    uint32_t virtual_key,
    uint32_t key_data,
    int32_t* eaten) {
    return WithSession(
        [virtual_key,
         key_data,
         eaten](
            UilessSession& session) {
            return session.ProcessKeyUp(
                virtual_key,
                key_data,
                eaten);
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessSelectCandidate(
    uint32_t index) {
    return WithSession(
        [index](
            UilessSession& session) {
            return session
                .SelectCandidate(
                    index);
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessAbortCandidate(void) {
    return WithSession(
        [](UilessSession& session) {
            return session
                .AbortCandidate();
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessClearText(void) {
    return WithSession(
        [](UilessSession& session) {
            return session.ClearText();
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetState(
    QiQiUilessState* state) {
    return WithSession(
        [state](
            UilessSession& session) {
            return session.GetState(
                state);
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetCandidate(
    uint32_t index,
    wchar_t* buffer,
    uint32_t capacity,
    uint32_t* required) {
    return WithSession(
        [index,
         buffer,
         capacity,
         required](
            UilessSession& session) {
            return session.GetCandidate(
                index,
                buffer,
                capacity,
                required);
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetText(
    wchar_t* buffer,
    uint32_t capacity,
    uint32_t* required) {
    return WithSession(
        [buffer,
         capacity,
         required](
            UilessSession& session) {
            return session.GetText(
                buffer,
                capacity,
                required);
        });
}

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetComposition(
    wchar_t* buffer,
    uint32_t capacity,
    uint32_t* required) {
    return WithSession(
        [buffer,
         capacity,
         required](
            UilessSession& session) {
            return session.GetComposition(
                buffer,
                capacity,
                required);
        });
}

} // extern "C"
