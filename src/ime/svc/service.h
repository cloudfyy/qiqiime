// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <commctrl.h>
#include <ctffunc.h>
#include <gsl/gsl>
#include <msctf.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>

#include "common/support/comobj.h"
#include "common/config/cfgtypes.h"
#include "common/support/guids.h"
#include "ime/engine/emoji.h"
#include "ime/engine/engine.h"
#include "ime/comp/policy.h"
#include "ime/comp/cleanup.h"
#include "ime/comp/edit.h"
#include "ime/comp/state.h"
#include "ime/tsf/editsession.h"
#include "ime/tsf/shifttap.h"
#include "ime/ui/candobj.h"
#include "ime/ui/fltbarbtn.h"
#include "ime/ui/statusbar.h"
#include <memory>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

namespace qiqi {

using Microsoft::WRL::ComPtr;

struct CompositionUpdateResult;
template <typename Completion>
class ToolAsyncMailbox;

namespace test {
void RunMmcUiTests();
}

namespace test::service_cases {
void TestEmojiSessionRouting();
void TestInputMethodSwitchCompositionPolicy();
}

class QiQiTextService final
    : public ComObjectBase<
          QiQiTextService,
          ITfTextInputProcessorEx,
          ITfThreadMgrEventSink,
          ITfInputProcessorProfileActivationSink,
          ITfKeyEventSink,
          ITfCompositionSink,
          ITfTextLayoutSink,
          ITfTextEditSink,
          ITfStatusSink,
          ITfCompartmentEventSink,
          ITfFunctionProvider,
          ITfFnConfigure,
          ITfFnSearchCandidateProvider,
          ITfFnGetPreferredTouchKeyboardLayout,
          ITfDisplayAttributeProvider> {
public:
    explicit QiQiTextService(HINSTANCE instance);
    ~QiQiTextService() noexcept;

#pragma warning(push)
#pragma warning(disable : 26456)
    QiQiTextService(const QiQiTextService&) = delete;
    QiQiTextService& operator=(const QiQiTextService&) = delete;
    QiQiTextService(QiQiTextService&&) = delete;
    QiQiTextService& operator=(QiQiTextService&&) = delete;
#pragma warning(pop)

    bool QueryAdditionalInterfaces(REFIID riid, void** ppvObj) noexcept {
        return MatchBaseInterfaces<ITfTextInputProcessorEx, ITfTextInputProcessor>(riid, ppvObj) ||
               MatchBaseInterfaces<ITfFnConfigure, ITfFunction>(riid, ppvObj);
    }

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr* ptim, TfClientId tid) override;
    STDMETHODIMP Deactivate() override;

    // ITfTextInputProcessorEx
    STDMETHODIMP ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD dwFlags) override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr* pdim) noexcept override;
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr* pdim) override;
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr* pdimPrevFocus) override;
    STDMETHODIMP OnPushContext(ITfContext* pic) override;
    STDMETHODIMP OnPopContext(ITfContext* pic) override;

    // ITfInputProcessorProfileActivationSink
    STDMETHODIMP OnActivated(DWORD type, LANGID language, REFCLSID clsid, REFGUID category,
                            REFGUID profile, HKL layout, DWORD flags) override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) noexcept override;
    STDMETHODIMP OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) noexcept override;
    STDMETHODIMP OnTestKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) override;

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) override;

    // ITfTextLayoutSink
    STDMETHODIMP OnLayoutChange(ITfContext* pic, TfLayoutCode lcode, ITfContextView* pView) override;

    STDMETHODIMP OnEndEdit(ITfContext* context, TfEditCookie cookie, ITfEditRecord* record) override;

    // ITfStatusSink
    STDMETHODIMP OnStatusChange(ITfContext* pic, DWORD dwFlags) override;

    // ITfCompartmentEventSink
    STDMETHODIMP OnChange(REFGUID rguid) override;

    // ITfFunctionProvider
    STDMETHODIMP GetType(GUID* pguid) noexcept override;
    STDMETHODIMP GetDescription(BSTR* pbstrDesc) noexcept override;
    STDMETHODIMP GetFunction(REFGUID rguid, REFIID riid, IUnknown** ppunk) noexcept override;

    // ITfFnGetPreferredTouchKeyboardLayout
    STDMETHODIMP GetLayout(TKBLayoutType* type, WORD* layout_id) noexcept override;
    using UnicodePacketReader = std::optional<wchar_t> (*)() noexcept;
    void SetUnicodePacketReaderForTest(UnicodePacketReader reader) noexcept {
        unicode_packet_reader_for_test_ = reader;
    }

    // ITfFnSearchCandidateProvider
    STDMETHODIMP GetSearchCandidates(
        BSTR query, BSTR application_id, ITfCandidateList** candidates) noexcept override;
    STDMETHODIMP SetResult(
        BSTR query, BSTR application_id, BSTR result) noexcept override;

    // ITfFnConfigure (also inherits ITfFunction::GetDisplayName)
    STDMETHODIMP GetDisplayName(BSTR* pbstrName) noexcept override;
    STDMETHODIMP Show(HWND hwndParent, LANGID langid, REFGUID rguidProfile) override;

    // ITfDisplayAttributeProvider
    STDMETHODIMP EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) noexcept override;
    STDMETHODIMP GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** ppInfo) noexcept override;

private:
    friend struct QiQiTextServiceBenchmarkAccess;
    friend void test::RunMmcUiTests();
    friend void test::service_cases::TestEmojiSessionRouting();
    friend void test::service_cases::TestInputMethodSwitchCompositionPolicy();

    enum class FocusNotificationSource { ThreadManager, KeyEvent };
    enum class InputBlockReason { None, Inactive, Resetting, Preparing, NoContext, KeyboardDisabled };
    InputBlockReason GetInputBlockReason() const noexcept;
    static std::string_view InputBlockReasonToString(InputBlockReason reason) noexcept;
    struct KeyEvent {
        uint32_t vk = 0;
        bool shift = false;
        bool ctrl = false;
        bool alt = false;
        bool win = false;
        bool caps = false;
        LPARAM flags = 0;
    };
    struct ReloadResult {
        bool succeeded = true;
        HRESULT error = S_OK;
        void Fail(HRESULT hr = S_OK) noexcept {
            succeeded = false;
            if (FAILED(hr) && SUCCEEDED(error)) error = hr;
        }
        void Observe(HRESULT hr) noexcept {
            if (FAILED(hr)) Fail(hr);
        }
    };
    struct RegisteredPreservedKey {
        GUID guid{};
        TF_PRESERVEDKEY key{};
    };
    struct CandidateUiRequest {
        bool end = false;
        KeyProcessResult snapshot;
        EditSessionTicket ticket{};
    };

    bool InitThreadMgrEventSink() noexcept;
    bool InitKeyEventSink();
    HRESULT RegisterPreservedKey(ITfKeystrokeMgr& manager, REFGUID guid,
        const TF_PRESERVEDKEY& key, const wchar_t* description);
    bool EmojiHotkeyRegistered() const noexcept;
    void SyncEmojiHotkey();
    void UninitKeyEventSink();
    void RegisterCompositionDisplayAttributeAtom();
    void InitFunctionProvider();
    void UninitFunctionProvider();
    void InitLangBarItem();
    void UninitLangBarItem();
    HWND GetLangBarMenuOwner() const noexcept;
    struct FocusedContextWindow {
        HWND window = nullptr;
        std::string_view stage;
        HRESULT result = S_OK;
    };
    FocusedContextWindow GetFocusedContextWindow() const noexcept;
    HWND GetMmcMenuOwner() const noexcept;
    void InitCompartmentSinks();
    void UninitCompartmentSinks() noexcept;
    void InitConfigAsyncWindow() noexcept;
    void UninitConfigAsyncWindow() noexcept;
    void RequestAsyncConfigRefresh() noexcept;
    void HandleAsyncConfigResult(HRESULT result);
    void ScheduleAsyncPrimaryDictionaryPublish()
        noexcept;
    void RequestAsyncPrimaryDictionaryPublish()
        noexcept;
    void HandleAsyncPrimaryDictionaryPublishResult(
        HRESULT result) noexcept;
    static LRESULT CALLBACK ConfigAsyncWndProc(
        HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) noexcept;
    bool NotifyGlobalConfigChanged() noexcept;
    void SaveGlobalStatusBarPosition(POINT pos) noexcept;
    HRESULT SyncStatusBarPositionFromGlobalCompartment(bool* changed = nullptr) noexcept;
    void SyncEngineFromSystemCompartments(REFGUID changed_guid);
    bool CanShowStatusBar(HWND& popup_owner, HWND foreground) const;
    void RefreshStatusBarAfterFocusChange(bool has_document_or_key_focus, HWND foreground);
    void UpdateUiIndicators();
    void HandleLangBarMenuAction(LangBarMenuId action_id);
    void HandleFocusChanged(bool has_focus, FocusNotificationSource source);
    bool RoutesEmojiInput(const ITfContext* context) const noexcept;
    void SyncEmojiSettings();
    bool OpenEmojiPicker(ITfContext* context, std::optional<RECT> button_anchor = std::nullopt);
    bool BeginEmojiSession(ITfContext* context, const EmojiCatalog& catalog,
        std::optional<RECT> button_anchor = std::nullopt);
    void PositionEmojiSession(ITfContext* context, std::optional<RECT> button_anchor);
    void ApplyEmojiAppearance(CandidateUI& ui);
    void CloseEmojiSession();
    void RefreshEmojiSession();
    HRESULT HandleEmojiUiAction(CandidateUiAction action, size_t index);
    HRESULT CommitEmojiSelection(std::wstring_view sequence, ITfContext* key_context = nullptr);
    void ProcessEmojiKey(ITfContext* context, const KeyEvent& key);
    static bool ShouldEatEmojiKey(const KeyEvent& key) noexcept;
    KeyEvent ReadKeyEvent(WPARAM key, LPARAM flags) const noexcept;
    bool ShouldEatCapsLockDown(const KeyEvent& key) const noexcept;
    bool ShouldEatCapsLockUp(ITfContext* context) const noexcept;
    bool EffectiveCapsLock(bool system_locked, bool use_current_composition) const noexcept;
    void HandleTestKeyDown(ITfContext* context, const KeyEvent& key, gsl::not_null<BOOL*> eaten) noexcept;
    void HandleKeyDown(ITfContext* context, const KeyEvent& key, gsl::not_null<BOOL*> eaten);
    void HandleTestKeyUp(ITfContext* context, uint32_t vk, gsl::not_null<BOOL*> eaten);
    void HandleKeyUp(ITfContext* context, uint32_t vk, LPARAM flags, gsl::not_null<BOOL*> eaten);
    std::optional<uint32_t> ReadTouchKeyboardPageKey(WPARAM key) const noexcept;
    bool TurnCandidatePage(const ITfContext* context, bool next);
    void HandlePreservedKey(ITfContext* context, REFGUID guid, gsl::not_null<BOOL*> eaten);
    void LogShiftTap(std::string_view stage, uint32_t vk, const ITfContext* context,
                     bool eaten, std::string_view reason) const noexcept;
    bool CheckShiftContextAccess(ITfContext* context, std::string_view stage, uint32_t vk);
    void TrackShiftTapKeyDown(std::string_view stage, uint32_t vk, ITfContext* context,
                             LPARAM flags) noexcept;
    bool HandleShiftTapKeyUp(std::string_view stage, uint32_t vk, const ITfContext* context,
                             bool test_only) noexcept;
    bool PersistAndSyncQuickConfigChange(QiQiConfig updated_config, bool reload_dicts);
    HRESULT QueueQuickSettingsRelay(const QiQiConfig& updated_config, const trace::Context& trace) noexcept;
    void HandleQuickSettingsSaveResult(HRESULT result, bool notification_failed) noexcept;
    void SyncSavedConfigChange(bool reload_dicts);
    ReloadResult LoadExternalDictionaryNextToDll();

    void ResetCompositionAndUI(bool try_host_cleanup = true,
        CompositionCleanupMode mode = CompositionCleanupMode::PreserveText);
    [[nodiscard]] CompositionCleanupMode UnfinishedInputCleanupMode() const noexcept;
    void ResetCompositionForInputMethodSwitch();
    void SetUiPresentationEnabled(bool enabled) noexcept;
    bool DestroyUIWindows() noexcept;
    void ScheduleCompositionCleanup(CompositionCleanupMode mode = CompositionCleanupMode::PreserveText);
    void ResetContextAndUI(bool try_host_cleanup = true,
        CompositionCleanupMode mode = CompositionCleanupMode::PreserveText);
    bool PrepareInputContext(ITfContext* context);
    bool ReconcileDocumentTarget(ITfDocumentMgr* document, std::string_view source);
    bool IsEditSessionCurrent(EditSessionTicket ticket) const noexcept;
    bool IsCompositionEditCurrent(
        EditSessionTicket ticket, const ITfComposition* composition) const noexcept;
    AccessPolicy EvaluateContextAccess(ITfContext* context, bool enforce_reset = true);
    AccessPolicy EvaluateContextAccessInSession(
        TfEditCookie ec, gsl::not_null<ITfContext*> context, EditSessionTicket ticket, bool enforce_reset = true);
    bool CanQueryContextAccess(const ITfContext* context) const noexcept;
    ContextFacts ReadContextAccessFacts(gsl::not_null<ITfContext*> context, bool is_active_target) const noexcept;
    void EnforceContextAccessPolicy(const AccessPolicy& policy, bool is_active_target);
    void ConnectActiveContextAccessSinks(ITfContext* context);
    void DisconnectActiveContextAccessSinks() noexcept;
    void PrefetchActiveContextInputScope(gsl::not_null<ITfContext*> context);
    void HandleActiveContextAccessChanged();
    bool IsPasswordObservationCurrent(uint64_t revision) const noexcept;
    void ObserveFocusedPasswordContext();
    void ObservePasswordDocument(ITfDocumentMgr* document);
    void ObservePasswordContext(ITfContext* context, ITfDocumentMgr* document);
    void DisconnectPasswordContext() noexcept;
    void RefreshPasswordContext();
    void UpdatePasswordModeInSession(TfEditCookie cookie, ITfContext* context, uint64_t revision);
    void UpdatePasswordMode(bool password);
    static LRESULT CALLBACK PasswordWindowSubclassProc(
        HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data);
    bool IsContextKeyboardDisabled(ITfContext* context) const noexcept;
    void SetChineseModeAndFinishComposition(ITfContext* context, bool enabled);
    void ToggleModeAndFinishComposition(ITfContext* context);
    void SyncTsfCompartments();
    HRESULT ApplyDynamicEngineSettings() noexcept;
    HRESULT ApplyOutputConversion(KeyProcessResult& update);
    HRESULT InitializeDictionaryFailureNotifications() noexcept;
    void HandleDictionaryFailures() noexcept;
    HRESULT LoadPhraseFrequenciesWithNotice();
    ReloadResult ReloadConfigIfModified(uint64_t focus_log_id = 0);
    void ApplyEngineResult(ITfContext* context, const KeyProcessResult& result);
    HRESULT ApplyCompositionEditInSession(TfEditCookie ec, const CompositionEditTask& task);
    HRESULT ApplyAdmittedCompositionEditInSession(
        TfEditCookie ec, gsl::not_null<ITfContext*> context,
        const KeyProcessResult& result, EditSessionTicket ticket,
        metrics::Outcome& metric_outcome);
    HRESULT SyncCompositionUIInSession(
        TfEditCookie ec, gsl::not_null<ITfContext*> context, const KeyProcessResult& snapshot);
    CompositionUpdateResult StartOrUpdateCompositionInSession(
        TfEditCookie ec, gsl::not_null<ITfContext*> context, const std::wstring& text);
    HRESULT CommitAndEndCompositionInSession(
        TfEditCookie ec,
        gsl::not_null<ITfContext*> context,
        const std::wstring& committed_text,
        uint64_t metric_parent_operation_id = 0,
        GUID metric_activity_id = GUID_NULL);
    void CancelCompositionInSession(TfEditCookie ec, gsl::not_null<ITfContext*> context);
    void RequestCandidateWindowLayout(
        gsl::not_null<ITfContext*> context, ComPtr<ITfContextView> view, const GUID& activity,
        ComPtr<ITfComposition> expected_composition = {});
    void RefreshCandidateLayoutOnKeyRelease(ITfContext* context, uint32_t key) noexcept;
    bool TraceCandidateInputGeometryInSession(
        TfEditCookie ec, gsl::not_null<ITfContext*> context, std::string_view stage,
        ITfContextView* notification_view = nullptr);
    void UpdateCandidateWindowPositionInSession(
        TfEditCookie ec, gsl::not_null<ITfContext*> context, ComPtr<ITfContextView> view = {});

    void BeginOrUpdateCandidateUI(const KeyProcessResult& snapshot);
    void EndCandidateUI();
    void ProcessCandidateUiRequest(CandidateUiRequest request);
    HRESULT HandleCandidateUiAction(
        CandidateUiAction action, size_t index);
    HRESULT HandleIntegratedCandidateKeyDown(
        WPARAM wparam, LPARAM lparam, BOOL* eaten) noexcept;

    const uint64_t service_log_id_;
    ComPtr<ITfThreadMgr> thread_mgr_;
    TfClientId client_id_ = TF_CLIENTID_NULL;
    DWORD activate_flags_ = 0;
    bool activating_ = false;
    bool activation_cancelled_ = false;
    bool deactivating_ = false;
    bool profile_deactivated_ = false;
    ComPtr<ITfContext> preparing_input_context_;
    ScopedTfSinkConnection thread_mgr_sink_;
    ScopedTfSinkConnection profile_sink_;
    ScopedTfSinkConnection text_layout_sink_;
    ScopedTfSinkConnection context_status_sink_;
    ComPtr<ITfContext> password_context_;
    ITfDocumentMgr* password_document_ = nullptr; // Identity only; valid while TSF owns the focused document.
    std::unique_ptr<ScopedTfSinkConnection> password_edit_sink_;
    HWND password_window_ = nullptr;
    uint64_t password_context_revision_ = 0;
    std::optional<bool> password_previous_chinese_;
    bool key_event_sink_registered_ = false;
    bool emoji_hotkey_requested_ = false;
    std::vector<RegisteredPreservedKey> registered_preserved_keys_;
    bool function_provider_registered_ = false;
    bool langbar_item_added_ = false;
    ScopedTfCompartment global_config_comp_;
    ScopedTfCompartment global_pos_comp_;
    ScopedTfCompartment openclose_comp_;
    ScopedTfCompartment convmode_comp_;
    ScopedTfCompartment context_disabled_comp_;
    ScopedTfCompartment context_empty_comp_;
    ContextAccessTracker context_access_;
    TfGuidAtom display_attribute_atom_ = TF_INVALID_GUIDATOM;
    bool syncing_compartments_ = false;
    bool has_valid_caret_pos_ = false;
    uint32_t initial_layout_key_release_key_ = 0;
    bool has_logged_focus_state_ = false;
    bool last_logged_focus_state_ = false;
    uint64_t focus_revision_ = 0;
    GUID current_lifecycle_activity_ = GUID_NULL;

    CompositionLifecycleState composition_lifecycle_;
    ComPtr<CandidateUI> candidate_ui_;
    bool candidate_ui_operation_in_progress_ = false;
    std::optional<CandidateUiRequest> pending_candidate_ui_request_;
    ComPtr<LangBarButton> langbar_btn_;
    std::unique_ptr<StatusBarUI> status_bar_;
    bool is_mmc_host_ = false;
    bool ui_language_read_only_ = true;
    QiQiConfig config_{};
    uint64_t config_registry_sequence_ = 0;
    std::atomic_bool quick_settings_save_inflight_{false};
    std::atomic<HWND> config_async_window_{};
    std::atomic<bool> config_refresh_requested_{false};
    std::atomic<bool> config_refresh_inflight_{false};
    std::atomic<bool>
        primary_dictionary_publish_requested_{
            false};
    std::atomic<bool>
        primary_dictionary_publish_inflight_{
            false};
    unsigned int config_refresh_attempts_ = 0;
    std::shared_ptr<ToolAsyncMailbox<std::variant<DictionaryFailure, UserPhraseWriteCompletion>>> dictionary_failure_mailbox_;
    std::optional<ImeSkinSnapshot> ime_skin_snapshot_;
    WubiEngine engine_;
    struct EmojiCatalogLoad {
        std::atomic<HRESULT> result{E_PENDING};
        EmojiCatalog catalog;
    };
    std::shared_ptr<EmojiCatalogLoad> emoji_catalog_load_;
    ComPtr<CandidateUI> emoji_ui_;
    std::optional<EmojiSession> emoji_session_;
    uint64_t emoji_session_id_ = 0;
    bool closing_emoji_session_ = false;
    ShiftTapTracker shift_tap_;
    bool caps_lock_press_handled_ = false;
    UnicodePacketReader unicode_packet_reader_for_test_ = nullptr;
};

// Global DLL instance and active COM object counter
extern HINSTANCE g_dll_instance;
extern std::atomic<long> g_com_object_count;

} // namespace qiqi
