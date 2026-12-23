// BrowserWindow's part of getting rid of a page whose tab is gone or asleep.

#include <utility>
#include <vector>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "window_agent_host.h"

namespace island {

// A retired page that asks to stay is not asked: its tab is already gone.
bool BrowserWindow::OnBeforeUnloadDialog(CefRefPtr<CefBrowser> browser, const CefString&, bool,
                                         CefRefPtr<CefJSDialogCallback> callback) {
    CEF_REQUIRE_UI_THREAD();
    if (browser == nullptr || !retired_browser_ids_.contains(browser->GetIdentifier())) {
        return false;
    }
    callback->Continue(true, CefString());
    return true;
}

bool BrowserWindow::OnJSDialog(CefRefPtr<CefBrowser> browser, const CefString&, JSDialogType,
                               const CefString&, const CefString&, CefRefPtr<CefJSDialogCallback>,
                               bool& suppress_message) {
    CEF_REQUIRE_UI_THREAD();
    // Nobody could answer a dialog of a page that is not shown.
    suppress_message =
        browser != nullptr && retired_browser_ids_.contains(browser->GetIdentifier());
    if (browser != nullptr && !suppress_message) {
        dialog_browser_ids_.insert(browser->GetIdentifier());
    }
    return false;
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
    }
    if (closing_) {
        return;  // the caller's reference is the last one; closing was agreed to stop downloads
    }
    if (browser != nullptr) {
        const bool showed_dialog = dialog_browser_ids_.contains(id);
        if (showed_dialog || (keep_downloads && downloads_.Downloading(id))) {
            // What stays has no document: no script, sound, camera or microphone.
            browser->GetHost()->SetAudioMuted(true);
            pages_to_empty_.push_back(browser);
        }
        if (showed_dialog) {
            awaiting_blank_ids_.insert(id);
        }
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
    // Navigating from inside the close crashes CEF, so it happens here, on its own task.
    for (const CefRefPtr<CefBrowser>& browser : std::exchange(pages_to_empty_, {})) {
        const CefRefPtr<CefFrame> frame = browser->GetMainFrame();
        frame->ExecuteJavaScript("window.location.replace('about:blank')", frame->GetURL(), 0);
    }
    // The pages die with this vector, after the list is consistent again.
    const std::vector<CefRefPtr<CefBrowserView>> gone = retired_pages_.Take(
        [this](const auto& view) { return IsInWindow(view) || AwaitsBlank(view); },
        [this](int id) { return downloads_.Downloading(id); });
}

}  // namespace island
