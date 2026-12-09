// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/ui/toast.h"

#include "common/platform/appcontainer.h"
#include "common/support/comobj.h"
#include "common/support/guids.h"
#include "common/log/logger.h"

#include <windows.data.xml.dom.h>
#include <windows.ui.notifications.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <gsl/gsl>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace qiqi {
namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;
using namespace ABI::Windows::Data::Xml::Dom;
using namespace ABI::Windows::UI::Notifications;

thread_local NativeToastSenderForTest native_sender_for_test = nullptr;

NativeToastResult NativeFailure(HRESULT result, const char* stage) noexcept {
    if (result == WPN_E_NOTIFICATION_DISABLED ||
        result == WPN_E_NOTIFICATION_TYPE_DISABLED ||
        result == WPN_E_TOAST_NOTIFICATION_DROPPED) {
        QIQI_LOG_INFO("Native Toast suppressed by Windows (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(result));
        return {NativeToastStatus::Suppressed, result};
    }
    std::ignore = log::CheckHResult(result, stage);
    return {NativeToastStatus::Failed, result};
}

HRESULT CheckSenderRegistration(const wchar_t* application_id) noexcept {
    try {
        const std::wstring key_name = std::wstring(L"AppUserModelId\\") + application_id;
        ScopedRegKey key;
        const LSTATUS opened = ::RegOpenKeyExW(
            HKEY_CLASSES_ROOT, key_name.c_str(), 0, KEY_QUERY_VALUE, key.Put());
        return opened == ERROR_SUCCESS ? S_OK : HRESULT_FROM_WIN32(opened);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }
}

} // namespace

HRESULT BuildNativeToastXml(
    std::wstring_view message, std::wstring& xml) noexcept {
    try {
        std::wstring result =
            L"<toast activationType=\"protocol\" launch=\"qiqiime-settings:\">"
            L"<visual><binding template=\"ToastGeneric\">"
            L"<text>QiQiIME</text><text>";
        for (const wchar_t character : message) {
            switch (character) {
            case L'&': result += L"&amp;"; break;
            case L'<': result += L"&lt;"; break;
            case L'>': result += L"&gt;"; break;
            case L'"': result += L"&quot;"; break;
            case L'\'': result += L"&apos;"; break;
            default: result += character; break;
            }
        }
        result += L"</text></binding></visual><audio silent=\"true\"/></toast>";
        xml = std::move(result);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }
}

NativeToastSenderForTest SetNativeToastSenderForTest(
    NativeToastSenderForTest sender) noexcept {
    return std::exchange(native_sender_for_test, sender);
}

NativeToastResult TryShowNativeToast(
    std::wstring_view message, const wchar_t* application_id) noexcept {
    if (native_sender_for_test) return native_sender_for_test(message);
    if (!application_id || *application_id == L'\0') {
        return NativeFailure(E_INVALIDARG, "NativeToast::ApplicationId");
    }
    if (IsProcessAppContainer()) {
        // A packaged caller cannot send under QiQi's separate desktop identity.
        QIQI_LOG_DEBUG("Native Toast uses in-process fallback for AppContainer identity");
        return {NativeToastStatus::Unsupported};
    }

    const ScopedComModuleCall module_call;
    if (FAILED(module_call.Result())) {
        return NativeFailure(module_call.Result(), "NativeToast::Module");
    }
    APTTYPE apartment{};
    APTTYPEQUALIFIER qualifier{};
    const HRESULT queried = ::CoGetApartmentType(&apartment, &qualifier);
    if (FAILED(queried) && queried != CO_E_NOTINITIALIZED) {
        return NativeFailure(queried, "NativeToast::CoGetApartmentType");
    }
    const RO_INIT_TYPE mode =
        SUCCEEDED(queried) && (apartment == APTTYPE_STA || apartment == APTTYPE_MAINSTA)
            ? RO_INIT_SINGLETHREADED
            : RO_INIT_MULTITHREADED;
    #pragma warning(suppress : 26447) // WRL reports WinRT initialization failures through HRESULT.
    Microsoft::WRL::Wrappers::RoInitializeWrapper runtime(mode);
    #pragma warning(suppress : 26447) // WRL exposes the initialization HRESULT through operator long.
    HRESULT result = runtime;
    if (FAILED(result)) return NativeFailure(result, "NativeToast::RoInitialize");

    std::wstring payload;
    result = BuildNativeToastXml(message, payload);
    if (FAILED(result)) return NativeFailure(result, "NativeToast::BuildXml");
    if (payload.size() > (std::numeric_limits<UINT32>::max)()) {
        return NativeFailure(
            HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW), "NativeToast::XmlLength");
    }
    HString xml;
    result = xml.Set(payload.data(), gsl::narrow_cast<UINT32>(payload.size()));
    if (FAILED(result)) return NativeFailure(result, "NativeToast::XmlString");

    ComPtr<IInspectable> instance;
    result = ::RoActivateInstance(
        HStringReference(RuntimeClass_Windows_Data_Xml_Dom_XmlDocument).Get(),
        &instance);
    if (FAILED(result)) return NativeFailure(result, "NativeToast::XmlDocument");
    ComPtr<IXmlDocumentIO> loader;
    result = instance.As(&loader);
    if (FAILED(result)) return NativeFailure(result, "NativeToast::XmlDocumentIO");
    #pragma warning(suppress : 26447) // WinRT XML reports parsing failures through HRESULT.
    result = loader->LoadXml(xml.Get());
    if (FAILED(result)) return NativeFailure(result, "NativeToast::LoadXml");
    ComPtr<IXmlDocument> document;
    result = instance.As(&document);
    if (FAILED(result)) return NativeFailure(result, "NativeToast::Document");

    ComPtr<IToastNotificationFactory> factory;
    result = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_UI_Notifications_ToastNotification).Get(),
        IID_PPV_ARGS(&factory));
    if (FAILED(result)) return NativeFailure(result, "NativeToast::NotificationFactory");
    ComPtr<IToastNotification> notification;
    #pragma warning(suppress : 26447) // WinRT notification factory reports failures through HRESULT.
    result = factory->CreateToastNotification(document.Get(), &notification);
    if (FAILED(result)) return NativeFailure(result, "NativeToast::CreateNotification");

    ComPtr<IToastNotificationManagerStatics> manager;
    result = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_UI_Notifications_ToastNotificationManager).Get(),
        IID_PPV_ARGS(&manager));
    if (FAILED(result)) return NativeFailure(result, "NativeToast::Manager");
    ComPtr<IToastNotifier> notifier;
    #pragma warning(suppress : 26447) // WinRT notifier creation reports failures through HRESULT.
    result = manager->CreateToastNotifierWithId(
        HStringReference(application_id).Get(), &notifier);
    if (FAILED(result)) return NativeFailure(result, "NativeToast::CreateNotifier");
    NotificationSetting setting{};
    #pragma warning(suppress : 26447) // WinRT setting queries report failures through HRESULT.
    result = notifier->get_Setting(&setting);
    if (result == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
        QIQI_LOG_DEBUG("Native Toast settings unavailable (hr=0x{:08X}); checking sender registration",
            gsl::narrow_cast<unsigned long>(result));
    } else if (FAILED(result)) {
        return NativeFailure(result, "NativeToast::Setting");
    } else {
        switch (setting) {
        case NotificationSetting_Enabled:
            break;
        case NotificationSetting_DisabledForApplication:
        case NotificationSetting_DisabledForUser:
        case NotificationSetting_DisabledByGroupPolicy:
            QIQI_LOG_INFO("Native Toast suppressed by notification settings (setting={})",
                gsl::narrow_cast<int>(setting));
            return {NativeToastStatus::Suppressed};
        case NotificationSetting_DisabledByManifest:
            QIQI_LOG_WARN("Native Toast identity is not available (setting={})",
                gsl::narrow_cast<int>(setting));
            return {NativeToastStatus::Unsupported};
        default:
            return NativeFailure(E_UNEXPECTED, "NativeToast::UnknownSetting");
        }
    }
    const HRESULT registered = CheckSenderRegistration(application_id);
    if (registered == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
        registered == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) {
        QIQI_LOG_DEBUG("Native Toast sender is not registered (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(registered));
        return {NativeToastStatus::Unsupported, registered};
    }
    if (FAILED(registered)) return NativeFailure(registered, "NativeToast::Registration");
    #pragma warning(suppress : 26447) // WinRT notification submission reports failures through HRESULT.
    result = notifier->Show(notification.Get());
    if (FAILED(result)) return NativeFailure(result, "NativeToast::Show");
    return {NativeToastStatus::Sent};
}

} // namespace qiqi
