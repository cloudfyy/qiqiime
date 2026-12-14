// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "probe.h"
#include "tokeninfo.h"
#include "writeprobe.h"

#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.h>
#include <wrl/wrappers/corewrappers.h>

namespace {

namespace xaml = winrt::Windows::UI::Xaml;
namespace activation = qiqi::host::activation;

winrt::fire_and_forget ShowWriteResult(xaml::Controls::Button button, xaml::Controls::TextBlock result) {
    button.IsEnabled(false);
    result.Text(L"Submitting the staged test request...");
    result.Text(co_await activation::ProbeWriteRelayAsync());
    button.IsEnabled(true);
}

struct ActivationApp : xaml::ApplicationT<ActivationApp> {
    void OnLaunched(
        winrt::Windows::ApplicationModel::Activation::LaunchActivatedEventArgs const&) {
        auto window = xaml::Window::Current();
        if (!window.Content()) {
            const auto token = qiqi::host::token::ReadCurrentProcessState();
            const bool valid = token.open_error == ERROR_SUCCESS &&
                token.app_container_error == ERROR_SUCCESS && token.is_app_container &&
                token.capabilities_error == ERROR_SUCCESS && token.has_lpac_com &&
                !token.has_registry_read && token.groups_error == ERROR_SUCCESS &&
                !token.has_all_application_packages;
            xaml::Controls::StackPanel panel;
            panel.Margin(xaml::Thickness{20, 20, 20, 20});
            panel.Spacing(12);
            xaml::Controls::TextBlock title;
            title.Text(L"QiQi UWP Activation Test");
            title.FontSize(24);
            panel.Children().Append(title);
            xaml::Controls::TextBlock token_text;
            token_text.TextWrapping(xaml::TextWrapping::Wrap);
            token_text.Text(std::format(
                L"AppContainer={}; lpacCom={}; registryRead={}; all packages={}; token match={}\n"
                L"Token errors: open={}, AppContainer={}, capabilities={}, groups={}",
                token.is_app_container, token.has_lpac_com, token.has_registry_read,
                token.has_all_application_packages, valid, token.open_error, token.app_container_error,
                token.capabilities_error, token.groups_error));
            panel.Children().Append(token_text);
            xaml::Controls::Button probe;
            probe.Content(winrt::box_value(L"Probe Test Server"));
            probe.IsEnabled(valid);
            panel.Children().Append(probe);
            xaml::Controls::TextBlock result;
            result.TextWrapping(xaml::TextWrapping::Wrap);
            result.IsTextSelectionEnabled(true);
            result.Text(valid ? L"Ready. The installed IME Broker is not used."
                              : L"Unexpected test token; no activation was attempted.");
            panel.Children().Append(result);
            probe.Click([result](auto&&, auto&&) {
                result.Text(activation::FormatResult(activation::Probe()));
            });

            xaml::Controls::Button write_probe;
            write_probe.Content(winrt::box_value(L"Probe Write Relay (clean VM)"));
            write_probe.IsEnabled(valid);
            panel.Children().Append(write_probe);
            xaml::Controls::TextBlock write_result;
            write_result.TextWrapping(xaml::TextWrapping::Wrap);
            write_result.IsTextSelectionEnabled(true);
            write_result.Text(L"Requires the isolated write-relay registration and a staged test request.");
            panel.Children().Append(write_result);
            write_probe.Click([write_result](auto const& sender, auto const&) {
                ShowWriteResult(sender.template as<xaml::Controls::Button>(), write_result);
            });
            window.Content(panel);
        }
        window.Activate();
    }
};

} // namespace

int __stdcall WinMain(HINSTANCE, HINSTANCE, LPSTR, int) try {
    Microsoft::WRL::Wrappers::RoInitializeWrapper apartment(RO_INIT_MULTITHREADED);
    winrt::check_hresult(static_cast<HRESULT>(apartment));
    xaml::Application::Start([](auto&&) { winrt::make<ActivationApp>(); });
    return 0;
} catch (const winrt::hresult_error& error) {
    ::OutputDebugStringW(std::format(L"QiQi UWP activation test failed: 0x{:08X}\n",
        static_cast<uint32_t>(error.code())).c_str());
    return static_cast<int>(error.code());
} catch (const std::bad_alloc&) {
    ::OutputDebugStringW(L"QiQi UWP activation test ran out of memory.\n");
    return 1;
}
