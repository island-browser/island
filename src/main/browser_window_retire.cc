// BrowserWindow's part of getting rid of a page whose tab is gone or asleep.

#include <utility>
#include <vector>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "peek_overlay.h"
#include "window_agent_host.h"

namespace island {

bool BrowserWindow::OnSetFocus(CefRefPtr<CefBrowser> browser, FocusSource) {
    CEF_REQUIRE_UI_THREAD();
    if (browser == nullptr) {
        return false;
    }
    if (retired_browser_ids_.contains(browser->GetIdentifier())) {
        return true;
    }
    // A background tab that navigates: its view is out of the window too.
    const CefRefPtr<CefBrowserView> view = CefBrowserView::GetForBrowser(browser);
    return view != nullptr && view->GetWindow() == nullptr;
}

// A retired page that asks to stay is not asked: its tab is already gone. Nor is any page once
// Island is closing: the person has answered on the close card. Otherwise the person is navigating
// away or reloading, and is asked on Island's card; CEF asks for a page without a tab.
bool BrowserWindow::OnBeforeUnloadDialog(CefRefPtr<CefBrowser> browser, const CefString&,
                                         bool is_reload,
                                         CefRefPtr<CefJSDialogCallback> callback) {
    CEF_REQUIRE_UI_THREAD();
    if (!closing_ &&
        (browser == nullptr || !retired_browser_ids_.contains(browser->GetIdentifier()))) {
        if (browser == nullptr) {
            return false;
        }
        if (AskToLeavePage(browser, is_reload, callback)) {
            return true;
        }
        // CEF asks, as for Peek: recorded like its other dialogs, for the page's retirement.
        dialog_browser_ids_.insert(browser->GetIdentifier());
        return false;
    }
    callback->Continue(true, CefString());
    return true;
}

bool BrowserWindow::AwaitsBlank(const CefRefPtr<CefBrowserView>& view) const {
    const CefRefPtr<CefBrowser> browser = view->GetBrowser();
    return browser != nullptr && awaiting_blank_ids_.contains(browser->GetIdentifier());
}

// CEF destroys the browser of a views page when the last reference to its view goes, provided
// nobody asked the browser to close first: that call waits for a window to be torn down, which
// never happens for a view already taken out of it, and the page keeps running.
void BrowserWindow::RetirePage(CefRefPtr<CefBrowser> browser, CefRefPtr<CefBrowserView> view,
                               bool keep_downloads) {
    CEF_REQUIRE_UI_THREAD();
    if (view == nullptr) {
        if (browser != nullptr) {
            browser->GetHost()->CloseBrowser(true);
        }
        return;
    }
    const int id = browser != nullptr ? browser->GetIdentifier() : 0;
    if (browser != nullptr) {
        // Its OnBeforeClose must not be taken for the window's last one during shutdown.
        retired_browser_ids_.insert(id);
        if (agent_host_ != nullptr) {
            agent_host_->OnBrowserClosed(browser);
        }
        unsaved_bridge_.ForgetBrowser(browser);
        // A card's question goes with its page: dropping the callback refuses it.
        page_dialogs_.Forget(id);
        RefreshPageDialog();
    }
    const RetirePlan plan = PlanRetirement(dialog_browser_ids_.contains(id),
                                           keep_downloads && downloads_.Downloading(id), closing_);
    if (closing_) {
        return;  // the caller's reference is the last one; closing was agreed to stop downloads
    }
    if (browser != nullptr && plan.empty) {
        // What stays has no document: no script, sound, camera or microphone.
        browser->GetHost()->SetAudioMuted(true);
        pages_to_empty_.push_back(browser);
    }
    if (plan.await_new_document) {
        awaiting_blank_ids_.insert(id);
    }
    retired_pages_.Add(id, view, keep_downloads);
    ScheduleRetiredPageRelease();
}

// Never destroys on the spot: the caller may be running inside one of the page's own callbacks.
void BrowserWindow::ScheduleRetiredPageRelease() {
    if (!retired_pages_.empty()) {
        CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::ReleaseRetiredPages,
                                                                CefRefPtr<BrowserWindow>(this))));
    }
}

bool BrowserWindow::IsInWindow(const CefRefPtr<CefBrowserView>& view) const {
    for (const AttachedView& attached : attached_views_) {
        if (attached.view != nullptr && attached.view->IsSame(view)) {
            return true;  // still on screen until the replacement is ready
        }
    }
    return view->GetParentView() != nullptr;
}

void BrowserWindow::RetirePeekPage(CefRefPtr<CefBrowser> browser, CefRefPtr<CefBrowserView> view) {
    RetirePage(browser, view, /*keep_downloads=*/true);
}

void BrowserWindow::ReleaseRetiredPages() {
    CEF_REQUIRE_UI_THREAD();
    // Navigated here, on its own task, not from inside the close. The page cannot refuse a
    // navigation started by the browser.
    for (const CefRefPtr<CefBrowser>& browser : std::exchange(pages_to_empty_, {})) {
        const CefRefPtr<CefFrame> frame = browser->GetMainFrame();
        if (frame != nullptr) {  // null once the browser is closing
            frame->LoadURL("about:blank");
        }
    }
    // The pages die with this vector, after the list is consistent again.
    const std::vector<CefRefPtr<CefBrowserView>> gone = retired_pages_.Take(
        [this](const auto& view) { return IsInWindow(view) || AwaitsBlank(view); },
        [this](int id) { return downloads_.Downloading(id); });
    if (close_waits_for_dialogs_ && !closing_ && awaiting_blank_ids_.empty()) {
        RequestClose();
    }
}

void BrowserWindow::ForgetDialog(int browser_id) {
    dialog_browser_ids_.erase(browser_id);
    if (awaiting_blank_ids_.erase(browser_id) != 0) {
        ScheduleRetiredPageRelease();
    }
}

// A renderer that is gone never runs the script that would empty its page.
void BrowserWindow::OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus, int,
                                              const CefString&) {
    CEF_REQUIRE_UI_THREAD();
    if (browser != nullptr) {
        ForgetDialog(browser->GetIdentifier());
        page_dialogs_.Drop(browser->GetIdentifier());
        RefreshPageDialog();
    }
    if (const Tab* owner = FindTabByBrowser(browser)) {
        DropPermissionPromptForTab(owner->id());
    }
}

bool BrowserWindow::HoldCloseForDialogs() {
    if (peek_ != nullptr && peek_->open() && peek_->browser() != nullptr &&
        dialog_browser_ids_.contains(peek_->browser()->GetIdentifier())) {
        ClosePeek();
    }
    if (awaiting_blank_ids_.empty() || close_dialog_deadline_passed_) {
        return false;
    }
    if (!close_waits_for_dialogs_) {
        close_waits_for_dialogs_ = true;
        // A page that never moves on must not keep Island open.
        CefPostDelayedTask(TID_UI,
                           CefCreateClosureTask(base::BindOnce(
                               [](CefRefPtr<BrowserWindow> window) {
                                   window->close_dialog_deadline_passed_ = true;
                                   window->RequestClose();
                               },
                               CefRefPtr<BrowserWindow>(this))),
                           kDialogCloseWaitMs);
    }
    return true;
}

}  // namespace island
