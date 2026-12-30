// HTTP password prompts and links that open another app. Their cards and queue are the page
// dialogs' (browser_window_dialogs.cc); their rules are in site_requests.h.

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "open_external.h"

namespace island {
bool BrowserWindow::GetAuthCredentials(CefRefPtr<CefBrowser> browser, const CefString& origin_url,
                                       bool is_proxy, const CefString& host, int port,
                                       const CefString& realm, const CefString&,
                                       CefRefPtr<CefAuthCallback> callback) {
    // On the IO thread: the question is asked on the UI thread.
    if (browser == nullptr || callback == nullptr) {
        return false;
    }
    PageDialog dialog;
    dialog.kind = PageDialogKind::kPassword;
    dialog.proxy = is_proxy;
    dialog.message = realm.ToString();
    dialog.origin = is_proxy ? "proxy://" + host.ToString() + ":" + std::to_string(port)
                             : WebOrigin(origin_url.ToString());
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                            &BrowserWindow::AskForPassword, CefRefPtr<BrowserWindow>(this), browser,
                            std::move(dialog), origin_url.ToString(), callback)));
    return true;
}

bool BrowserWindow::OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                   CefRefPtr<CefRequest> request, bool user_gesture,
                                   bool is_redirect) {
    CEF_REQUIRE_UI_THREAD();
    if (browser == nullptr || frame == nullptr || request == nullptr) {
        return false;
    }
    const int id = browser->GetIdentifier();
    // Back, Forward, Reload and the address field say so themselves (ExecuteCommand and the
    // address paths); history and address changes a script makes look the same from here.
    const bool person = IsPersonsGesture(user_gesture, AgentActedRecently(browser));
    if (person) {
        page_dialogs_.Allow(id);
    }
    const std::string url = request->GetURL().ToString();
    if (IsAppLinkScheme(url)) {
        if (person) {  // only a click opens another app; a script alone asks nothing
            AskToOpenLinkLater(browser, frame, url);
        }
        return true;
    }
    if (frame->IsMain()) {
        if (peek_ != nullptr && peek_->browser() != nullptr && peek_->browser()->IsSame(browser)) {
            peek_page_ = id;
        }
        // Where the page is going: it asks for a password before it is there.
        navigating_origin_[id] = WebOrigin(url);
        // For a research's downloads.
        person_downloads_.Navigation(id, url, user_gesture, is_redirect,
                                     std::chrono::steady_clock::now());
        // Not on a redirect: a page may ask while its own navigation is on the way.
        if (!is_redirect) {
            page_dialogs_.DropPageQuestion(id);
        }
        page_dialogs_.DropSiteQuestion(id);
        RefreshPageDialog();
        if (const Tab* tab = FindTabByBrowser(browser); tab != nullptr) {
            NoteBrowseStart(tab->id(), url, is_redirect);
        }
    }
    return false;
}

void BrowserWindow::AskForPassword(CefRefPtr<CefBrowser> browser, PageDialog dialog,
                                   std::string url, CefRefPtr<CefAuthCallback> callback) {
    CEF_REQUIRE_UI_THREAD();
    const auto reply = [callback](bool ok, const std::string& input) {
        const std::size_t end = input.find('\n');
        if (ok && end != std::string::npos) {
            callback->Continue(input.substr(0, end), input.substr(end + 1));
        } else {
            callback->Cancel();
        }
    };
    // Only the page's own server, or the proxy: a picture from elsewhere raises no card.
    bool own = dialog.proxy;
    if (!own && !dialog.origin.empty()) {
        const auto going = navigating_origin_.find(browser->GetIdentifier());
        const CefRefPtr<CefFrame> frame = browser->GetMainFrame();
        own = (going != navigating_origin_.end() && going->second == dialog.origin) ||
              (frame != nullptr && WebOrigin(frame->GetURL().ToString()) == dialog.origin);
    }
    // Nobody is waiting at a tab the agent opened behind the one on screen.
    const Tab* tab = FindTabByBrowser(browser);
    const std::vector<const Tab*> visible = TabsOnScreen();
    const bool unattended = tab != nullptr && tab->opened_by_agent() &&
                            std::ranges::find(visible, tab) == visible.end();
    if (!own || unattended || !MayAskFor(browser)) {
        reply(false, {});
        return;
    }
    const int id = browser->GetIdentifier();
    const PageDialog* open = page_dialogs_.Pending(id);
    if (open != nullptr && open->kind == PageDialogKind::kPassword &&
        open->origin == dialog.origin && open->message == dialog.message) {
        static_cast<SiteReply*>(page_dialogs_.PendingCallback(id))->Add(url, reply);
        return;
    }
    AskSite(browser, std::move(dialog), new SiteReply(std::move(url), reply));
}

void BrowserWindow::AskToOpenLinkLater(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                       const std::string& url) {
    // The card names the site of the frame that holds the link, not the page around it.
    std::string site;
    for (CefRefPtr<CefFrame> at = frame; at != nullptr && site.empty(); at = at->GetParent()) {
        site = WebOrigin(at->GetURL().ToString());
    }
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AskToOpenLink,
                                                            CefRefPtr<BrowserWindow>(this), browser,
                                                            site, url)));
}

void BrowserWindow::AskToOpenLink(CefRefPtr<CefBrowser> browser, std::string site,
                                  std::string url) {
    CEF_REQUIRE_UI_THREAD();
    const std::optional<std::string> link = AppLinkToOpen(url);
    if (!link || !MayAskFor(browser)) {
        return;
    }
    PageDialog dialog;
    dialog.kind = PageDialogKind::kOpenLink;
    dialog.origin = std::move(site);
    dialog.message = *link;
    AskSite(browser, std::move(dialog),
            new SiteReply(std::string(), [target = *link](bool ok, const std::string&) {
                if (ok) {
                    OpenInOtherApp(target);
                }
            }));
}

void BrowserWindow::OnResourceLoadComplete(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame>,
                                           CefRefPtr<CefRequest> request, CefRefPtr<CefResponse>,
                                           URLRequestStatus status, int64_t) {
    // On the IO thread. A request the page gave up on takes its password card with it.
    if (browser == nullptr || request == nullptr || status == UR_SUCCESS) {
        return;
    }
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                            &BrowserWindow::EndPasswordRequest, CefRefPtr<BrowserWindow>(this),
                            browser->GetIdentifier(), request->GetURL().ToString())));
}

void BrowserWindow::EndPasswordRequest(int browser, std::string url) {
    CEF_REQUIRE_UI_THREAD();
    const PageDialog* open = page_dialogs_.Pending(browser);
    if (open != nullptr && open->kind == PageDialogKind::kPassword &&
        static_cast<SiteReply*>(page_dialogs_.PendingCallback(browser))->End(url)) {
        page_dialogs_.DropSiteQuestion(browser);
        RefreshPageDialog();
    }
}

bool BrowserWindow::AgentActedRecently(CefRefPtr<CefBrowser> browser) {
    const Tab* tab = FindTabByBrowser(browser);
    if (tab == nullptr) {
        return false;
    }
    const auto call = agent_page_calls_.find(tab->id().value);
    return call != agent_page_calls_.end() &&
           ConfirmationNow() - call->second < kUserActivationLifetime;
}

bool BrowserWindow::MayAskFor(CefRefPtr<CefBrowser> browser) const {
    if (closing_ || browser == nullptr) {
        return false;
    }
    if (peek_ != nullptr && peek_->browser() != nullptr && peek_->browser()->IsSame(browser)) {
        return true;
    }
    // A page whose tab is closed can still be running.
    return FindTabByBrowser(browser) != nullptr;
}

void BrowserWindow::AskSite(CefRefPtr<CefBrowser> browser, PageDialog dialog,
                            CefRefPtr<SiteReply> reply) {
    const int id = browser->GetIdentifier();
    if (!page_dialogs_.Ask(id, std::move(dialog), reply)) {
        return;  // dropping the reply says no
    }
    if (FindTabByBrowser(browser) == nullptr) {
        peek_page_ = id;
    }
    RefreshPageDialog();
}

}  // namespace island
