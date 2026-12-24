// BrowserWindow's part of HTTP password prompts and links that open another app (site_requests.h).

#include <memory>
#include <string>
#include <utility>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_browser_view.h"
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
    SiteRequest request;
    request.browser_id = browser->GetIdentifier();
    request.proxy = is_proxy;
    request.host = host.ToString();
    request.port = port;
    request.realm = realm.ToString();
    const std::string origin = WebOrigin(origin_url.ToString());
    request.encrypted = origin.starts_with("https://");
    CefPostTask(TID_UI,
                CefCreateClosureTask(base::BindOnce(
                    [](CefRefPtr<BrowserWindow> window, CefRefPtr<CefBrowser> page,
                       SiteRequest asked, std::string from, CefRefPtr<CefAuthCallback> reply) {
                        window->AskForPassword(page, asked, from, [reply](const SiteAnswer& a) {
                            if (a.confirmed) {
                                reply->Continue(a.username, a.password);
                            } else {
                                reply->Cancel();
                            }
                        });
                    },
                    CefRefPtr<BrowserWindow>(this), browser, request, origin, callback)));
    return true;
}

bool BrowserWindow::OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                   CefRefPtr<CefRequest> request, bool, bool) {
    CEF_REQUIRE_UI_THREAD();
    if (browser != nullptr && frame != nullptr && frame->IsMain() && request != nullptr) {
        // Where the page is going: it asks for a password before it is there.
        navigating_origin_[browser->GetIdentifier()] = WebOrigin(request->GetURL().ToString());
    }
    return false;
}

void BrowserWindow::AskForPassword(CefRefPtr<CefBrowser> browser, const SiteRequest& request,
                                   const std::string& origin, PendingSiteRequest::Done done) {
    CEF_REQUIRE_UI_THREAD();
    // Only the page's own server, or the proxy: a picture from elsewhere raises no card.
    bool own = request.proxy;
    if (!own && browser != nullptr && !origin.empty()) {
        const auto going = navigating_origin_.find(browser->GetIdentifier());
        const CefRefPtr<CefFrame> frame = browser->GetMainFrame();
        own = (going != navigating_origin_.end() && going->second == origin) ||
              (frame != nullptr && WebOrigin(frame->GetURL().ToString()) == origin);
    }
    if (!own || !IsBrowserOnScreen(browser)) {
        done({});
        return;
    }
    AskSiteFor(browser, request, std::move(done));
}

void BrowserWindow::OnProtocolExecution(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame>,
                                        CefRefPtr<CefRequest> request, bool& allow_os_execution) {
    // On the IO thread. The system never gets a link from here; the card does.
    allow_os_execution = false;
    if (browser == nullptr || request == nullptr) {
        return;
    }
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AskToOpenLink,
                                                            CefRefPtr<BrowserWindow>(this), browser,
                                                            request->GetURL().ToString())));
}

void BrowserWindow::AskToOpenLink(CefRefPtr<CefBrowser> browser, std::string url) {
    CEF_REQUIRE_UI_THREAD();
    if (!IsExternalAppLink(url) || !IsBrowserOnScreen(browser)) {
        return;
    }
    SiteRequest request;
    request.kind = SiteRequest::Kind::kExternalLink;
    request.browser_id = browser->GetIdentifier();
    request.url = url;
    const CefRefPtr<CefFrame> frame = browser->GetMainFrame();
    request.site = frame != nullptr ? WebOrigin(frame->GetURL().ToString()) : std::string();
    AskSiteFor(browser, request, [url](const SiteAnswer& answer) {
        if (answer.confirmed) {
            OpenInOtherApp(url);
        }
    });
}

bool BrowserWindow::IsBrowserOnScreen(CefRefPtr<CefBrowser> browser) {
    if (closing_ || browser == nullptr) {
        return false;
    }
    if (peek_ != nullptr && peek_->browser() != nullptr && peek_->browser()->IsSame(browser)) {
        return true;
    }
    if (show_internal_page_) {
        return false;
    }
    const CefRefPtr<CefBrowser> active = ActiveBrowser();
    if (active != nullptr && active->IsSame(browser)) {
        return true;
    }
    // The other half of a split.
    const CefRefPtr<CefBrowserView> page = CefBrowserView::GetForBrowser(browser);
    if (chrome_ == nullptr || page == nullptr) {
        return false;
    }
    for (const CefRefPtr<CefBrowserView>& view : chrome_->visible_browser_views()) {
        if (view != nullptr && view->IsSame(page)) {
            return true;
        }
    }
    return false;
}

void BrowserWindow::AskSiteFor(CefRefPtr<CefBrowser> browser, const SiteRequest& request,
                               PendingSiteRequest::Done done) {
    if (!pending_site_.request().has_value()) {
        site_browser_ = browser;
    }
    AskSite(request, std::move(done));
}

void BrowserWindow::AskSite(const SiteRequest& request, PendingSiteRequest::Done done) {
    CEF_REQUIRE_UI_THREAD();
    switch (pending_site_.Add(request, done)) {
        case PendingSiteRequest::Offer::kBusy:
            done({});
            break;
        case PendingSiteRequest::Offer::kJoined:
            break;
        case PendingSiteRequest::Offer::kShow:
            if (!ShowSiteCard(request)) {
                // A question nobody can see is answered "no".
                pending_site_.Answer({});
            }
            break;
    }
}

bool BrowserWindow::ShowSiteCard(const SiteRequest& request) {
    // The card is about the browser, not the page: it needs the window back.
    if (page_fullscreen_.tab().has_value()) {
        EndPageFullscreen();
    }
    if (site_card_shown_for_test_.has_value()) {
        return *site_card_shown_for_test_;
    }
    if (window_ == nullptr) {
        return false;
    }
    if (site_card_ == nullptr) {
        site_card_ = std::make_unique<SiteCardOverlay>(*this, window_,
                                                       ResolvedTokens(ResolvedChromeTheme()));
    }
    return site_card_->Show(request);
}

void BrowserWindow::OnSiteCardAnswered(const SiteAnswer& answer) {
    CEF_REQUIRE_UI_THREAD();
    // Taken off the screen first: the answer may raise the next question.
    if (site_card_ != nullptr) {
        site_card_->Hide();
    }
    pending_site_.Answer(answer);
    if (!closing_) {
        FocusAttachedContent();
    }
}

void BrowserWindow::DropSiteRequest(int browser_id) {
    if (!pending_site_.request().has_value() || pending_site_.request()->browser_id != browser_id) {
        return;
    }
    if (site_card_ != nullptr) {
        site_card_->Hide();
    }
    pending_site_.Drop(browser_id);
}

void BrowserWindow::DropSiteRequestIfHidden() {
    if (pending_site_.request().has_value() && site_browser_ != nullptr &&
        !IsBrowserOnScreen(site_browser_)) {
        DropSiteRequest(pending_site_.request()->browser_id);
    }
}

}  // namespace island
