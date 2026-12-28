// BrowserWindow's part of page full screen. The rules live in page_fullscreen.h.

#include "browser_chrome.h"
#include "browser_window.h"
#include "fullscreen_hint.h"
#include "history_recorder.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "native_handle.h"

namespace island {
namespace {

constexpr int kEscapeKeyCode = 0x1B;
// How long Chromium lets a click authorize full screen.
constexpr std::chrono::seconds kUserActivationLifetime{5};
// An Escape this shortly before the page's full screen begins was meant for it.
constexpr std::chrono::milliseconds kEarlyEscapeLifetime{500};

}  // namespace

CefRefPtr<CefKeyboardHandler> BrowserWindow::GetKeyboardHandler() { return this; }

void BrowserWindow::OnFullscreenModeChange(CefRefPtr<CefBrowser> browser, bool fullscreen) {
    CEF_REQUIRE_UI_THREAD();
    Tab* owner = FindTabByBrowser(browser);
    if (closing_ || owner == nullptr) {
        return;
    }
    if (!fullscreen) {
        if (page_fullscreen_.tab() == owner->id()) {
            EndPageFullscreen();
        }
        return;
    }
    // Without a hint nothing would say whose page covers the screen: it stays inside its card.
    if (!kFullscreenHintAvailable) {
        return;
    }
    if (!MayEnterPageFullscreen(owner->id())) {
        RefusePageFullscreen(browser);
        return;
    }
    EnterPageFullscreen(owner->id());
}

// The refusal waits until CEF has finished entering: an exit from inside the callback never
// reaches the page, which would then ignore every later request.
void BrowserWindow::RefusePageFullscreen(CefRefPtr<CefBrowser> browser) {
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                            [](CefRefPtr<BrowserWindow> window, CefRefPtr<CefBrowser> page) {
                                const Tab* owner = window->FindTabByBrowser(page);
                                if (!window->closing_ && owner != nullptr &&
                                    window->page_fullscreen_.tab() != owner->id()) {
                                    // No resize is coming, so send the state as it is.
                                    page->GetHost()->ExitFullscreen(false);
                                }
                            },
                            CefRefPtr<BrowserWindow>(this), browser)));
}

bool BrowserWindow::OnPreKeyEvent(CefRefPtr<CefBrowser>, const CefKeyEvent& event, CefEventHandle,
                                  bool*) {
    CEF_REQUIRE_UI_THREAD();
    if (event.type != KEYEVENT_RAWKEYDOWN || event.windows_key_code != kEscapeKeyCode) {
        return false;
    }
    if (!page_fullscreen_.tab().has_value()) {
        NoteEarlyEscape();
        return false;
    }
    // The find bar is above the page: it goes first.
    if (find_model_.open()) {
        CloseFindBar(/*refocus_page=*/true);
        return true;
    }
    EndPageFullscreen();
    return true;
}

bool BrowserWindow::MayEnterPageFullscreen(TabId tab) const {
    const Tab* shown = ShownTab();
    if (shown == nullptr || shown->id() != tab || !pending_confirmations_.empty() || full_agent_ ||
        close_card_asking() || (permissions_ != nullptr && permissions_->pending())) {
        return false;
    }
    if (early_escape_ && early_escape_->first == tab &&
        ConfirmationNow() - early_escape_->second < kEarlyEscapeLifetime) {
        return false;
    }
    const auto call = agent_page_calls_.find(tab.value);
    return call == agent_page_calls_.end() ||
           ConfirmationNow() - call->second >= kUserActivationLifetime;
}

void BrowserWindow::NoteAgentPageCall(TabId tab) {
    agent_page_calls_[tab.value] = ConfirmationNow();
}

void BrowserWindow::RunEscapeShortcut() {
    if (page_fullscreen_.tab().has_value()) {
        if (find_model_.open()) {
            CloseFindBar(/*refocus_page=*/true);
        } else {
            EndPageFullscreen();
        }
        return;
    }
    NoteEarlyEscape();
    ExecuteCommand(BrowserCommand::kStopLoading);
}

bool BrowserWindow::EscapeLeavesPageFullscreen() const {
    // Only during the animation: afterwards an input method or a dialog gets its own Escape.
    return window_entering_fullscreen_ && page_fullscreen_.tab().has_value() && !OverlayShown() &&
           !close_card_asking() && !(permissions_ != nullptr && permissions_->pending()) &&
           !peek_open() && !cheatsheet_open() && !find_model_.open();
}

void BrowserWindow::NoteEarlyEscape() {
    if (const Tab* shown = ShownTab()) {
        early_escape_ = {shown->id(), ConfirmationNow()};
    }
}

void BrowserWindow::EnterPageFullscreen(TabId tab) {
    if (page_fullscreen_.Enter(tab, fullscreen_)) {
        window_entering_fullscreen_ = true;
        if (window_ != nullptr) {
            window_->SetFullscreen(true);
        }
    }
    ClosePeek();
    ApplyPageFullscreen();
    ShowPageFullscreenHint();
}

void BrowserWindow::ShowPageFullscreenHint() {
    const std::optional<TabId> id = page_fullscreen_.tab();
    const Tab* tab = id.has_value() ? FindTabById(*id) : nullptr;
    if (tab == nullptr || tab->browser() == nullptr) {
        return;
    }
    const std::string url = tab->browser()->GetMainFrame()->GetURL().ToString();
    ShowFullscreenHint({NativeHandlePointer(tab->browser()->GetHost()->GetWindowHandle())},
                       FullscreenHintText(WebUrlHost(url).value_or(std::string())));
}

void BrowserWindow::EndPageFullscreen() {
    const std::optional<TabId> id = page_fullscreen_.tab();
    if (closing_ || !id.has_value()) {
        return;
    }
    window_entering_fullscreen_ = false;
    const bool leave_window = page_fullscreen_.Leave(fullscreen_);
    HideFullscreenHint();
    if (Tab* tab = FindTabById(*id); tab != nullptr && tab->browser() != nullptr) {
        // Tells the page; the handler it calls back finds nothing left to do.
        tab->browser()->GetHost()->ExitFullscreen(true);
    }
    ApplyPageFullscreen();
    if (leave_window && window_ != nullptr) {
        window_->SetFullscreen(false);
    }
}

void* BrowserWindow::WindowViewHandle() const {
    return window_ == nullptr ? nullptr : NativeHandlePointer(window_->GetWindowHandle());
}

void BrowserWindow::OnPageWindowTransition(bool window_fullscreen) {
    if (window_fullscreen) {
        window_entering_fullscreen_ = false;
    }
    switch (page_fullscreen_.OnWindowTransition(window_fullscreen)) {
        case FullscreenStep::kEndPage:
            EndPageFullscreen();
            break;
        case FullscreenStep::kEnterWindow:
            window_entering_fullscreen_ = true;
            window_->SetFullscreen(true);
            break;
        case FullscreenStep::kLeaveWindow:
            window_->SetFullscreen(false);
            break;
        case FullscreenStep::kNone:
            // The animation resized the window under the hint: show it again for the new size.
            if (window_fullscreen && page_fullscreen_.tab().has_value()) {
                ShowPageFullscreenHint();
            }
            break;
    }
}

void BrowserWindow::ApplyPageFullscreen() {
    if (chrome_ == nullptr || window_ == nullptr) {
        return;
    }
    CefRefPtr<CefBrowserView> page;
    if (const std::optional<TabId> id = page_fullscreen_.tab()) {
        if (Tab* tab = FindTabById(*id)) {
            page = tab->browser_view();
        }
    }
    chrome_->SetPageFullscreen(page);
    ApplyTheme(window_, ResolvedChromeTheme(), false);
    ApplySidebarState();
    PublishChromeSnapshot();
}

}  // namespace island
