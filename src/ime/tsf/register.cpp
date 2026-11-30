// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/tsf/register.h"
#include "common/config/config.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "common/support/RAII.h"
#include "common/appearance/skin.h"
#include "common/version.h"
#include "ime/engine/dict.h"

#include <gsl/gsl>
#include <msctf.h>
#include <olectl.h>
#include <wrl/client.h>
#include <array>
#include <string>
#include <utility>

namespace qiqi {

using Microsoft::WRL::ComPtr;

namespace {

std::wstring GuidToString(REFGUID guid) {
    std::array<wchar_t, 64> buf{};
    ::StringFromGUID2(guid, buf.data(), gsl::narrow_cast<int>(buf.size()));
    return buf.data();
}

std::pair<std::wstring, std::wstring> GetClsidRegistryPaths() {
    std::wstring clsid_key = L"CLSID\\" + GuidToString(kClsidQiQiTextService);
    std::wstring inproc_key = clsid_key + L"\\InProcServer32";
    return {std::move(clsid_key), std::move(inproc_key)};
}

bool SetRegSzValue(HKEY key, const wchar_t* value_name, std::wstring_view value) noexcept {
    const LSTATUS error = ::RegSetValueExW(
        key,
        value_name,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(value.data()),
        gsl::narrow_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    if (error != ERROR_SUCCESS) {
        QIQI_LOG_ERROR("SetRegSzValue::RegSetValueExW failed (error={})", error);
    }
    return error == ERROR_SUCCESS;
}

bool RegisterComClsid(HINSTANCE instance) {
    const std::filesystem::path module_path = GetModuleFilePath(instance);
    if (module_path.empty()) {
        QIQI_LOG_ERROR("RegisterComClsid: GetModuleFilePath returned empty path");
        return false;
    }

    const auto [clsid_key, inproc_key] = GetClsidRegistryPaths();

    {
        ScopedRegKey hkey;
        const LSTATUS st = ::RegCreateKeyExW(
            HKEY_CLASSES_ROOT, clsid_key.c_str(), 0, nullptr,
            REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, hkey.Put(), nullptr);
        if (st != ERROR_SUCCESS) {
            QIQI_LOG_ERROR("RegisterComClsid: RegCreateKeyExW('{}') failed (status={})",
                           WideToUtf8(clsid_key), st);
            return false;
        }
        if (!SetRegSzValue(hkey.Get(), nullptr, kTextServiceDesc)) {
            return false;
        }
    }

    {
        ScopedRegKey hkey;
        const LSTATUS st = ::RegCreateKeyExW(
            HKEY_CLASSES_ROOT, inproc_key.c_str(), 0, nullptr,
            REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, hkey.Put(), nullptr);
        if (st != ERROR_SUCCESS) {
            QIQI_LOG_ERROR("RegisterComClsid: RegCreateKeyExW('{}') failed (status={})",
                           WideToUtf8(inproc_key), st);
            return false;
        }
        if (!SetRegSzValue(hkey.Get(), nullptr, module_path.native()) ||
            !SetRegSzValue(hkey.Get(), L"ThreadingModel", L"Apartment")) {
            return false;
        }
    }
    QIQI_LOG_DEBUG("RegisterComClsid succeeded for '{}'", WideToUtf8(module_path.wstring()));
    return true;
}

void UnregisterComClsid() {
    const auto [clsid_key, inproc_key] = GetClsidRegistryPaths();
    for (const std::wstring_view path : {std::wstring_view(inproc_key), std::wstring_view(clsid_key)}) {
        const LSTATUS error = ::RegDeleteKeyW(HKEY_CLASSES_ROOT, path.data());
        if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND) {
            QIQI_LOG_WARN("UnregisterComClsid::RegDeleteKeyW failed (error={})", error);
        }
    }
}

// Categories declared for modern Windows, UWP/AppContainer, and fullscreen UILess games
const std::array<GUID, 6> kSupportedCategories = {
    GUID_TFCAT_TIP_KEYBOARD,
    GUID_TFCAT_TIPCAP_UIELEMENTENABLED,
    GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT,
    GUID_TFCAT_TIPCAP_COMLESS,
    GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
    GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER
};

HRESULT UnregisterLegacySecureModeCategory(gsl::not_null<ITfCategoryMgr*> manager) {
    const GUID* legacy_category = &GUID_TFCAT_TIPCAP_SECUREMODE;
    GUID category = GUID_NULL;
    HRESULT hr = manager->FindClosestCategory(kClsidQiQiTextService, &category, &legacy_category, 1);
    if (!log::CheckHResult(hr, "UnregisterLegacySecureModeCategory::FindClosestCategory")) {
        return hr;
    }
    if (IsEqualGUID(category, GUID_NULL)) return S_OK;
    hr = manager->UnregisterCategory(
        kClsidQiQiTextService, GUID_TFCAT_TIPCAP_SECUREMODE, kClsidQiQiTextService);
    std::ignore = log::CheckHResult(hr, "UnregisterLegacySecureModeCategory::UnregisterCategory");
    return hr;
}

constexpr const wchar_t* kSettingsUriScheme = L"qiqiime-settings";
constexpr const wchar_t* kSettingsUriCommandKey = L"qiqiime-settings\\shell\\open\\command";

void RegisterSettingsUriProtocol(HINSTANCE instance) noexcept {
    try {
        const std::filesystem::path module_path = GetModuleFilePath(instance);
        if (module_path.empty()) {
            return;
        }
        const std::filesystem::path exe_path =
            ResolveBundledDataFile(module_path.parent_path(), L"QiQiIMESettings.exe");

        {
            ScopedRegKey proto_key;
            const LSTATUS error = ::RegCreateKeyExW(
                    HKEY_CLASSES_ROOT,
                    kSettingsUriScheme,
                    0,
                    nullptr,
                    REG_OPTION_NON_VOLATILE,
                    KEY_WRITE,
                    nullptr,
                    proto_key.Put(),
                    nullptr);
            if (error != ERROR_SUCCESS) {
                QIQI_LOG_WARN("RegisterSettingsUriProtocol::RegCreateKeyExW(protocol) failed (error={})", error);
                return;
            }
            if (!SetRegSzValue(proto_key.Get(), nullptr, L"URL:QiQiIME Settings Protocol") ||
                !SetRegSzValue(proto_key.Get(), L"URL Protocol", L"")) {
                return;
            }
        }

        {
            ScopedRegKey cmd_key;
            const LSTATUS error = ::RegCreateKeyExW(
                    HKEY_CLASSES_ROOT,
                    kSettingsUriCommandKey,
                    0,
                    nullptr,
                    REG_OPTION_NON_VOLATILE,
                    KEY_WRITE,
                    nullptr,
                    cmd_key.Put(),
                    nullptr);
            if (error == ERROR_SUCCESS) {
                const std::wstring cmd_str = L"\"" + exe_path.wstring() + L"\"";
                if (!SetRegSzValue(cmd_key.Get(), nullptr, cmd_str)) {
                    return;
                }
            } else {
                QIQI_LOG_WARN("RegisterSettingsUriProtocol::RegCreateKeyExW(command) failed (error={})", error);
                return;
            }
        }
        QIQI_LOG_DEBUG("Registered qiqiime-settings: URI protocol -> '{}'",
                       WideToUtf8(exe_path.wstring()));
    } catch (...) {
        QIQI_LOG_ERROR("RegisterSettingsUriProtocol failed with a C++ exception");
    }
}

void UnregisterSettingsUriProtocol() noexcept {
    const LSTATUS error = ::RegDeleteTreeW(HKEY_CLASSES_ROOT, kSettingsUriScheme);
    if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND) {
        QIQI_LOG_WARN("UnregisterSettingsUriProtocol::RegDeleteTreeW failed (error={})", error);
    }
}

void PrebuildBundledDictionaries(HINSTANCE instance) noexcept {
    try {
        const std::filesystem::path module_path = GetModuleFilePath(instance);
        if (module_path.empty()) {
            return;
        }
        const std::filesystem::path dll_dir = module_path.parent_path();
        for (const auto dict_name : kBundledDictFileNames) {
            const std::filesystem::path txt_path = ResolveBundledDataFile(dll_dir, dict_name);
            std::filesystem::path qdict_path = txt_path;
            qdict_path.replace_extension(L".qdict");
            if (WubiMappedDict::CompileTextFileToQdict(txt_path, qdict_path)) {
                QIQI_LOG_INFO("Prebuilt binary dictionary cache '{}'", WideToUtf8(qdict_path.wstring()));
            } else {
                QIQI_LOG_DEBUG("Skipped prebuilding '{}' (source '{}' not present or read-only)",
                               WideToUtf8(qdict_path.wstring()), WideToUtf8(txt_path.wstring()));
            }
        }
    } catch (...) {
        QIQI_LOG_ERROR("PrebuildBundledDictionaries failed with a C++ exception");
    }
}

void RemovePrebuiltBundledDictionaries(HINSTANCE instance) noexcept {
    try {
        const std::filesystem::path module_path = GetModuleFilePath(instance);
        if (module_path.empty()) {
            return;
        }
        const std::filesystem::path dll_dir = module_path.parent_path();
        std::error_code ec;
        for (const auto dict_name : kBundledDictFileNames) {
            std::filesystem::path qdict_path = ResolveBundledDataFile(dll_dir, dict_name);
            qdict_path.replace_extension(L".qdict");
            if (std::filesystem::remove(qdict_path, ec)) {
                QIQI_LOG_DEBUG("Removed prebuilt dictionary cache '{}'", WideToUtf8(qdict_path.wstring()));
            }
            if (ec) {
                QIQI_LOG_WARN("RemovePrebuiltBundledDictionaries::remove failed (error={})", ec.value());
            }
        }
    } catch (...) {
        QIQI_LOG_ERROR("RemovePrebuiltBundledDictionaries failed with a C++ exception");
    }
}

HRESULT ResolveInputProcessorProfiles(
    ITfInputProcessorProfiles* custom_profiles,
    ComPtr<ITfInputProcessorProfiles>& profiles) noexcept {
    profiles = custom_profiles;
    if (profiles) {
        return S_OK;
    }
    return ::CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&profiles));
}

} // namespace

bool IsNative64BitClsidRegistered() noexcept {
    try {
        const auto [clsid_key, inproc_key] = GetClsidRegistryPaths();
        ScopedRegKey hkey;
        const LSTATUS error = ::RegOpenKeyExW(HKEY_CLASSES_ROOT, inproc_key.c_str(), 0,
                                             KEY_READ | KEY_WOW64_64KEY, hkey.Put());
        if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND) {
            QIQI_LOG_WARN("IsNative64BitClsidRegistered::RegOpenKeyExW failed (error={})", error);
        }
        return error == ERROR_SUCCESS;
    } catch (...) {
        QIQI_LOG_ERROR("IsNative64BitClsidRegistered failed with a C++ exception");
        return false;
    }
}

bool IsRunningUnderWow64() noexcept {
    BOOL is_wow64 = FALSE;
    if (::IsWow64Process(::GetCurrentProcess(), &is_wow64)) {
        return is_wow64 != FALSE;
    }
    return false;
}

HRESULT EnableCurrentUserProfile(ITfInputProcessorProfiles* custom_profiles) {
    ComPtr<ITfInputProcessorProfiles> profiles;
    HRESULT hr = ResolveInputProcessorProfiles(custom_profiles, profiles);
    if (SUCCEEDED(hr)) {
        hr = profiles->EnableLanguageProfile(
            kClsidQiQiTextService, kChineseSimplifiedLangId, kGuidProfileWubi86, TRUE);
    }
    if (FAILED(hr)) {
        QIQI_LOG_ERROR("EnableCurrentUserProfile failed with HRESULT 0x{:08x}",
                       gsl::narrow_cast<unsigned int>(hr));
    } else {
        const HRESULT access_result =
            EnsureConfigAppContainerReadAccess();
        if (FAILED(access_result) &&
            access_result !=
                HRESULT_FROM_WIN32(
                    ERROR_FILE_NOT_FOUND)) {
            QIQI_LOG_WARN(
                "EnableCurrentUserProfile could "
                "not refresh AppContainer "
                "configuration read access "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    access_result));
        }
        QIQI_LOG_INFO("QiQi Wubi profile enabled for the current user");
    }
    return hr;
}

HRESULT DeactivateCurrentUserProfile(ITfInputProcessorProfiles* custom_profiles) {
    ComPtr<ITfInputProcessorProfiles> profiles;
    HRESULT hr = ResolveInputProcessorProfiles(custom_profiles, profiles);
    ComPtr<ITfInputProcessorProfileMgr> profile_mgr;
    if (SUCCEEDED(hr)) {
        hr = profiles.As(&profile_mgr);
    }
    if (SUCCEEDED(hr)) {
        // Deactivate for the current session without persisting an HKCU disable override across reinstalls.
        hr = profile_mgr->DeactivateProfile(
            TF_PROFILETYPE_INPUTPROCESSOR,
            kChineseSimplifiedLangId,
            kClsidQiQiTextService,
            kGuidProfileWubi86,
            nullptr,
            TF_IPPMF_FORSESSION);
    }
    if (FAILED(hr)) {
        QIQI_LOG_WARN("DeactivateCurrentUserProfile failed with HRESULT 0x{:08x}",
                      gsl::narrow_cast<unsigned int>(hr));
    } else {
        QIQI_LOG_INFO("QiQi Wubi profile deactivated for the current user session");
    }
    return hr;
}

HRESULT RegisterServerWithManagers(
    HINSTANCE instance,
    ITfInputProcessorProfiles* custom_profiles,
    ITfCategoryMgr* custom_cat_mgr,
    std::optional<bool> override_wow64) {
    const bool is_wow64 = override_wow64.value_or(IsRunningUnderWow64());
    QIQI_LOG_INFO("RegisterServer starting (version={}, arch={}, wow64={})",
                  version::kFullVersion, version::kArch, is_wow64);
    if (!RegisterComClsid(instance)) {
        QIQI_LOG_ERROR("RegisterComClsid failed (administrator privileges required)");
        return SELFREG_E_CLASS;
    }

    ComPtr<ITfCategoryMgr> cat_mgr = custom_cat_mgr;
    HRESULT hr = cat_mgr ? S_OK : ::CoCreateInstance(
        CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&cat_mgr));
    if (SUCCEEDED(hr) && !cat_mgr) hr = E_UNEXPECTED;
    if (!log::CheckHResult(hr, "RegisterServer::CoCreateInstance(ITfCategoryMgr)")) return hr;
    hr = UnregisterLegacySecureModeCategory(cat_mgr.Get());
    if (FAILED(hr)) return hr;

    // On 64-bit Windows, when registering the 32-bit (WOW64) DLL after the 64-bit DLL is already
    // registered, only the 32-bit HKCR\WOW6432Node\CLSID\InProcServer32 entry is needed; skip
    // overwriting the shared 64-bit TSF Language Profile icon/module path.
    if (is_wow64 && IsNative64BitClsidRegistered()) {
        QIQI_LOG_INFO("RegisterServer (WOW64): 32-bit COM CLSID registered; native 64-bit TSF profile already active");
        return S_OK;
    }

    hr = E_FAIL;
    do {
        ComPtr<ITfInputProcessorProfiles> profiles = custom_profiles;
        if (!profiles) {
            hr = ::CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&profiles));
            if (FAILED(hr) || !profiles) {
                QIQI_LOG_ERROR("RegisterServer: CoCreateInstance(CLSID_TF_InputProcessorProfiles) failed (hr=0x{:08x})",
                               gsl::narrow_cast<unsigned int>(hr));
                break;
            }
        }

        hr = profiles->Register(kClsidQiQiTextService);
        if (FAILED(hr)) {
            QIQI_LOG_ERROR("RegisterServer: ITfInputProcessorProfiles::Register failed (hr=0x{:08x})",
                           gsl::narrow_cast<unsigned int>(hr));
            break;
        }

        const std::wstring module_path = GetModuleFilePath(instance).wstring();
        const wchar_t* const profile_desc =
            (ResolveUiLanguage(UiLanguage::Auto) == UiLanguage::EnUs) ? kProfileDescEn : kProfileDescZh;

        hr = profiles->AddLanguageProfile(
            kClsidQiQiTextService,
            kChineseSimplifiedLangId,
            kGuidProfileWubi86,
            profile_desc,
            gsl::narrow_cast<ULONG>(wcslen(profile_desc)),
            module_path.c_str(),
            gsl::narrow_cast<ULONG>(module_path.size()),
            0);
        if (FAILED(hr)) {
            QIQI_LOG_ERROR("RegisterServer: AddLanguageProfile failed (hr=0x{:08x})",
                           gsl::narrow_cast<unsigned int>(hr));
            break;
        }

        // Also register MUI display name resource (ID 100) and icon index 0 via ITfInputProcessorProfileMgr
        ComPtr<ITfInputProcessorProfileMgr> profile_mgr;
        if (log::CheckHResult(profiles.As(&profile_mgr), "RegisterServer::QueryInterface(ITfInputProcessorProfileMgr)",
                             log::Level::debug) && profile_mgr) {
            hr = profile_mgr->RegisterProfile(
                kClsidQiQiTextService,
                kChineseSimplifiedLangId,
                kGuidProfileWubi86,
                profile_desc,
                gsl::narrow_cast<ULONG>(wcslen(profile_desc)),
                module_path.c_str(),
                gsl::narrow_cast<ULONG>(module_path.size()),
                0,
                nullptr,
                0,
                TRUE,
                0);
            if (FAILED(hr)) {
                QIQI_LOG_ERROR("RegisterServer: ITfInputProcessorProfileMgr::RegisterProfile failed (hr=0x{:08x})",
                               gsl::narrow_cast<unsigned int>(hr));
                break;
            }
        }

        // Set localized MUI resource string ID 100 on the language profile so Windows displays
        // "QiQi Wubi" on English UI and "奇奇五笔" on Chinese UI.
        ComPtr<ITfInputProcessorProfilesEx> profiles_ex;
        if (log::CheckHResult(profiles.As(&profiles_ex), "RegisterServer::QueryInterface(ITfInputProcessorProfilesEx)",
                             log::Level::debug) && profiles_ex) {
            const HRESULT disp_hr = profiles_ex->SetLanguageProfileDisplayName(
                kClsidQiQiTextService,
                kChineseSimplifiedLangId,
                kGuidProfileWubi86,
                module_path.c_str(),
                gsl::narrow_cast<ULONG>(module_path.size()),
                100);
            if (FAILED(disp_hr)) {
                QIQI_LOG_WARN("RegisterServer: SetLanguageProfileDisplayName failed (hr=0x{:08x})",
                              gsl::narrow_cast<unsigned int>(disp_hr));
            }
        }

        hr = profiles->EnableLanguageProfileByDefault(
            kClsidQiQiTextService, kChineseSimplifiedLangId, kGuidProfileWubi86, TRUE);
        if (FAILED(hr)) {
            QIQI_LOG_ERROR("RegisterServer: EnableLanguageProfileByDefault failed (hr=0x{:08x})",
                           gsl::narrow_cast<unsigned int>(hr));
            break;
        }
        hr = EnableCurrentUserProfile(profiles.Get());
        if (FAILED(hr)) {
            break;
        }

        for (const auto& cat : kSupportedCategories) {
            const HRESULT cat_hr = cat_mgr->RegisterCategory(kClsidQiQiTextService, cat, kClsidQiQiTextService);
            if (FAILED(cat_hr)) {
                QIQI_LOG_WARN("RegisterServer: RegisterCategory failed (hr=0x{:08x})",
                              gsl::narrow_cast<unsigned int>(cat_hr));
            }
        }
        RegisterSettingsUriProtocol(instance);
        PrebuildBundledDictionaries(instance);
    } while (false);

    if (SUCCEEDED(hr)) {
        QIQI_LOG_INFO("RegisterServer succeeded");
    } else {
        QIQI_LOG_ERROR("RegisterServer failed with HRESULT 0x{:08x}", gsl::narrow_cast<unsigned int>(hr));
    }
    return hr;
}

HRESULT UnregisterServerWithManagers(
    ITfInputProcessorProfiles* custom_profiles,
    ITfCategoryMgr* custom_cat_mgr,
    std::optional<bool> override_wow64) {
    const bool is_wow64 = override_wow64.value_or(IsRunningUnderWow64());
    QIQI_LOG_INFO("UnregisterServer starting (arch={}, wow64={})",
                  version::kArch, is_wow64);
    const bool keep_native_profile = is_wow64 && IsNative64BitClsidRegistered();
    UnregisterComClsid();

    ComPtr<ITfCategoryMgr> cat_mgr = custom_cat_mgr;
    HRESULT category_hr = cat_mgr ? S_OK : ::CoCreateInstance(
        CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&cat_mgr));
    if (SUCCEEDED(category_hr) && !cat_mgr) category_hr = E_UNEXPECTED;
    if (log::CheckHResult(category_hr, "UnregisterServer::CoCreateInstance(ITfCategoryMgr)")) {
        category_hr = UnregisterLegacySecureModeCategory(cat_mgr.Get());
    }

    // If unregistering the 32-bit WOW64 DLL while the 64-bit DLL is still registered,
    // keep the shared TSF Language Profile intact until the 64-bit DLL is also unregistered.
    if (keep_native_profile) {
        QIQI_LOG_INFO("UnregisterServer (WOW64): removed 32-bit COM CLSID; keeping active 64-bit TSF profile");
        return category_hr;
    }

    if (cat_mgr) {
        for (const auto& cat : kSupportedCategories) {
            std::ignore = log::CheckHResult(
                cat_mgr->UnregisterCategory(kClsidQiQiTextService, cat, kClsidQiQiTextService),
                "UnregisterServer::UnregisterCategory");
        }
    }

    ComPtr<ITfInputProcessorProfiles> profiles = custom_profiles;
    if (!profiles) {
        std::ignore = log::CheckHResult(::CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&profiles)), "UnregisterServer::CoCreateInstance(ITfInputProcessorProfiles)");
    }
    if (profiles) {
        std::ignore = DeactivateCurrentUserProfile(profiles.Get());
        ComPtr<ITfInputProcessorProfileMgr> profile_mgr;
        if (log::CheckHResult(profiles.As(&profile_mgr), "UnregisterServer::QueryInterface(ITfInputProcessorProfileMgr)",
                             log::Level::debug) && profile_mgr) {
            std::ignore = log::CheckHResult(profile_mgr->UnregisterProfile(
                kClsidQiQiTextService,
                kChineseSimplifiedLangId,
                kGuidProfileWubi86,
                0), "UnregisterServer::UnregisterProfile");
            std::ignore = log::CheckHResult(profile_mgr->ReleaseInputProcessor(kClsidQiQiTextService, 0),
                                           "UnregisterServer::ReleaseInputProcessor");
        }
        std::ignore = log::CheckHResult(profiles->RemoveLanguageProfile(
            kClsidQiQiTextService, kChineseSimplifiedLangId, kGuidProfileWubi86),
            "UnregisterServer::RemoveLanguageProfile");
        std::ignore = log::CheckHResult(profiles->Unregister(kClsidQiQiTextService), "UnregisterServer::Unregister");
    }
    ::CoFreeUnusedLibraries();
    UnregisterSettingsUriProtocol();
    RemovePrebuiltBundledDictionaries(g_dll_instance);

    if (FAILED(category_hr)) {
        QIQI_LOG_WARN("UnregisterServer completed with category cleanup failure (hr=0x{:08x})",
                      gsl::narrow_cast<unsigned int>(category_hr));
    } else {
        QIQI_LOG_INFO("UnregisterServer completed");
    }
    return category_hr;
}

HRESULT RegisterServer(HINSTANCE instance) {
    return RegisterServerWithManagers(instance);
}

HRESULT UnregisterServer() {
    return UnregisterServerWithManagers();
}

} // namespace qiqi
