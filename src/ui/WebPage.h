// A web page inside the plugin window (Microsoft Edge WebView2), used for the
// TONE3000 sign-in and tone browser. Everything here runs on the message thread.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>

#include <windows.h>
#include <objbase.h>
#include <wrl.h>
#include <WebView2.h>

namespace ui
{
class WebPage final : public juce::Component, private juce::Timer
{
public:
    // False when the Edge WebView2 runtime is missing.
    static bool available()
    {
        LPWSTR version = nullptr;
        const bool found = SUCCEEDED (GetAvailableCoreWebView2BrowserVersionString (nullptr, &version)) && version != nullptr;
        if (version != nullptr) CoTaskMemFree (version);
        return found;
    }

    // only secure pages, plus this machine for the reply that ends the sign-in
    static bool allowed (const juce::String& address)
    {
        return address.startsWith ("https://") || address.startsWith ("http://127.0.0.1:") || address == "about:blank";
    }

    std::function<void()> onFailed;     // the page could not be shown
    std::function<void()> onClose;      // the page asked to be closed

    // 'dataFolder' keeps cookies, so a sign-in is remembered
    WebPage (const juce::File& dataFolder, const juce::String& address)
    {
        session->owner = this;
        session->address = address;

        // a plain child window for the browser to draw into; 'holder' owns it
        window = CreateWindowExW (0, L"STATIC", L"", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 16, 16,
                                  nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        if (window == nullptr) { later (onFailedMember); return; }
        holder.setHWND (window);
        addAndMakeVisible (holder);

        using namespace Microsoft::WRL;
        dataFolder.createDirectory();
        const auto started = CreateCoreWebView2EnvironmentWithOptions (
            nullptr, dataFolder.getFullPathName().toWideCharPointer(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> (
                [s = session] (HRESULT result, ICoreWebView2Environment* environment) -> HRESULT
                {
                    if (s->owner != nullptr) s->owner->createController (result, environment);
                    return S_OK;
                }).Get());
        if (FAILED (started)) later (onFailedMember);
        startTimerHz (10);
    }

    ~WebPage() override
    {
        session->owner = nullptr;       // callbacks still on their way do nothing
        if (controller != nullptr) controller->Close();
        controller = nullptr;
        view = nullptr;
        holder.setHWND (nullptr);
    }

    void resized() override     { holder.setBounds (getLocalBounds()); fit(); }

private:
    struct Session
    {
        WebPage* owner = nullptr;
        juce::String address;
    };

    static constexpr std::function<void()> WebPage::* onFailedMember = &WebPage::onFailed;

    // runs one of the callbacks once the current call has unwound
    void later (std::function<void()> WebPage::* which)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<WebPage> (this), which]
        {
            if (safe == nullptr) return;
            const auto callback = safe.getComponent()->*which;     // may delete the page
            if (callback) callback();
        });
    }

    static juce::String take (LPWSTR text)
    {
        if (text == nullptr) return {};
        const juce::String result (text);
        CoTaskMemFree (text);
        return result;
    }

    void createController (HRESULT result, ICoreWebView2Environment* environment)
    {
        using namespace Microsoft::WRL;
        if (FAILED (result) || environment == nullptr) { later (onFailedMember); return; }
        const auto started = environment->CreateCoreWebView2Controller (
            window,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> (
                [s = session] (HRESULT created, ICoreWebView2Controller* made) -> HRESULT
                {
                    if (s->owner == nullptr) { if (made != nullptr) made->Close(); return S_OK; }
                    s->owner->setUp (created, made);
                    return S_OK;
                }).Get());
        if (FAILED (started)) later (onFailedMember);
    }

    void setUp (HRESULT result, ICoreWebView2Controller* made)
    {
        using namespace Microsoft::WRL;
        if (FAILED (result) || made == nullptr) { later (onFailedMember); return; }
        controller = made;
        if (FAILED (controller->get_CoreWebView2 (&view)) || view == nullptr) { later (onFailedMember); return; }

        ComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED (view->get_Settings (&settings)))
        {
            settings->put_AreDevToolsEnabled (FALSE);
            settings->put_IsStatusBarEnabled (FALSE);
            settings->put_AreDefaultContextMenusEnabled (TRUE);
        }

        EventRegistrationToken token {};
        view->add_NavigationStarting (Callback<ICoreWebView2NavigationStartingEventHandler> (
            [] (ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT
            {
                LPWSTR uri = nullptr;
                args->get_Uri (&uri);
                if (! allowed (take (uri))) args->put_Cancel (TRUE);
                return S_OK;
            }).Get(), &token);

        // pop-up links stay in this view
        view->add_NewWindowRequested (Callback<ICoreWebView2NewWindowRequestedEventHandler> (
            [] (ICoreWebView2* sender, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT
            {
                LPWSTR uri = nullptr;
                args->get_Uri (&uri);
                const auto address = take (uri);
                args->put_Handled (TRUE);
                if (allowed (address)) sender->Navigate (address.toWideCharPointer());
                return S_OK;
            }).Get(), &token);

        view->add_WindowCloseRequested (Callback<ICoreWebView2WindowCloseRequestedEventHandler> (
            [s = session] (ICoreWebView2*, IUnknown*) -> HRESULT
            {
                if (s->owner != nullptr) s->owner->later (&WebPage::onClose);
                return S_OK;
            }).Get(), &token);

        fit();
        view->Navigate (session->address.toWideCharPointer());
        controller->MoveFocus (COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }

    // the browser is sized in the child window's own pixels
    void fit()
    {
        if (controller == nullptr || window == nullptr) return;
        RECT now {};
        GetClientRect (window, &now);
        if (! EqualRect (&now, &bounds)) { bounds = now; controller->put_Bounds (now); }
    }

    void timerCallback() override   { fit(); }

    juce::HWNDComponent holder;
    HWND window = nullptr;
    RECT bounds {};
    std::shared_ptr<Session> session = std::make_shared<Session>();
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller;
    Microsoft::WRL::ComPtr<ICoreWebView2> view;
};
} // namespace ui
