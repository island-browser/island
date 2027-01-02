#ifndef ISLAND_TAB_H_
#define ISLAND_TAB_H_

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "include/cef_browser.h"
#include "include/cef_image.h"
#include "include/views/cef_browser_view.h"
#include "navigation_state.h"
#include "tab_id.h"
#include "tab_sound.h"
#include "tab_name.h"

class CefBrowserView;
class CefBrowser;
class CefClient;

namespace island {

// Owns one tab's browsing-surface state independently of any CEF object: a stable
// identity and the tab's NavigationState. U2 adds the CefBrowserView/CefBrowser
// seam to this type; this core stays CEF-free so it unit-tests without a runtime.
class Tab {
  public:
    explicit Tab(TabId id);

    Tab(const Tab&) = delete;
    Tab& operator=(const Tab&) = delete;
    Tab(Tab&&) noexcept = default;
    Tab& operator=(Tab&&) noexcept = default;
    ~Tab() = default;

    [[nodiscard]] TabId id() const noexcept;

    [[nodiscard]] NavigationState& navigation_state() noexcept;
    [[nodiscard]] const NavigationState& navigation_state() const noexcept;

    // The URL this tab's CefBrowserView loads when it is created. Empty means
    // the window's fixed startup page; session restore sets a persisted URL
    // here after it passes the address validation path.
    void SetStartupUrl(std::string url);
    [[nodiscard]] const std::string& startup_url() const noexcept;

    // The row title everyone shows (sidebar, agent tab list): the page title, else a never-shown
    // web page (a background research page) names its host, else "Island".
    [[nodiscard]] std::string DisplayTitle() const;

    // The name the person gave the tab; empty when they did not. It is theirs until the tab
    // closes: navigation, sleep and restart keep it. History and bookmarks use the page's title.
    void SetCustomTitle(std::string_view title) { custom_title_ = SanitizeTabName(title); }
    [[nodiscard]] const std::string& custom_title() const noexcept { return custom_title_; }
    // What the person's own views call the tab: their name, else DisplayTitle().
    [[nodiscard]] std::string ShownName() const {
        return custom_title_.empty() ? DisplayTitle() : custom_title_;
    }

    // Arc-style pinned tabs sit in their own group at the top of the sidebar
    // and persist with the session. Ordering is the Space's job (SetTabPinned).
    void SetPinned(bool pinned) noexcept { pinned_ = pinned; }
    [[nodiscard]] bool pinned() const noexcept { return pinned_; }

    // Whether the agent opened this tab (browser_open_tab, a research branch page, or a space the
    // agent created). The agent may navigate and close such a tab without asking. The Plan and
    // the Report are not agent tabs, and a tab the person moved to another space is theirs.
    void SetOpenedByAgent(bool opened) noexcept { opened_by_agent_ = opened; }
    // While set, a saved camera or microphone Allow shows the card again in this tab.
    void SetAsksAgain(bool asks) noexcept { asks_again_ = asks; }
    [[nodiscard]] bool asks_again() const noexcept { return asks_again_; }
    // The address the person typed, until a page commits for it.
    void SetTypedUrl(std::string url) { typed_url_ = std::move(url); }
    [[nodiscard]] const std::string& typed_url() const noexcept { return typed_url_; }
    // The last address the browser reported for the typed navigation, redirects included.
    void SetTypedTarget(std::string url) { typed_target_ = std::move(url); }
    [[nodiscard]] const std::string& typed_target() const noexcept { return typed_target_; }
    [[nodiscard]] bool opened_by_agent() const noexcept { return opened_by_agent_; }

    // Research pages are ordinary tabs grouped one level below their Plan tab. The optional
    // parent is a stable TabId so reordering never breaks the relationship; the label is the
    // small branch kicker shown above the child title in the sidebar.
    void SetGroupParent(std::optional<TabId> parent);
    [[nodiscard]] std::optional<TabId> group_parent() const noexcept;
    void SetGroupLabel(std::string label);
    [[nodiscard]] const std::string& group_label() const noexcept;

    // The page's downloaded favicon (null until one arrives).
    void SetFavicon(CefRefPtr<CefImage> favicon) { favicon_ = std::move(favicon); }
    [[nodiscard]] CefRefPtr<CefImage> favicon() const noexcept { return favicon_; }

    // Favicon download bookkeeping (rules in favicon_policy.h). BeginFaviconRequest records
    // the icon URL being fetched for the tab's current page; CompleteFaviconRequest accepts a
    // finished download only while that URL is still the pending one, so a slow response for
    // a page the tab has since left never replaces the newer icon. A successful completion
    // stores `image`; a null or empty one is ignored (the previous icon stays). ClearFavicon
    // drops both the icon and any pending request, restoring the globe.
    void BeginFaviconRequest(std::string icon_url) { pending_favicon_url_ = std::move(icon_url); }
    bool CompleteFaviconRequest(const std::string& icon_url, CefRefPtr<CefImage> image);
    void ClearFavicon() {
        favicon_ = nullptr;
        pending_favicon_url_.clear();
    }
    [[nodiscard]] const std::string& pending_favicon_url() const noexcept {
        return pending_favicon_url_;
    }

    // U2: Caller-built CEF browser seam. The tab's CefBrowserView is created and owned
    // externally (by BrowserWindow); the tab holds raw CefRefPtr references to the view and
    // its underlying CefBrowser. Callers SetBrowserView after BrowserWindow creates the view;
    // SetBrowser after OnBrowserCreated; both are null while the tab is not attached.
    void SetBrowserView(CefRefPtr<CefBrowserView> browser_view);
    void SetBrowser(CefRefPtr<CefBrowser> browser);
    [[nodiscard]] CefRefPtr<CefBrowserView> browser_view() const noexcept;
    [[nodiscard]] CefRefPtr<CefBrowser> browser() const noexcept;
    [[nodiscard]] bool has_browser() const noexcept;
    // A Settings focus request may be consumed only after that tab's current document installed
    // islandRender. Navigation and browser-view replacement clear the readiness bit.
    void SetSettingsDocumentReady(bool ready) noexcept { settings_document_ready_ = ready; }
    [[nodiscard]] bool settings_document_ready() const noexcept { return settings_document_ready_; }
    // A fresh view may be removed only after OnBrowserCreated / OnAfterCreated has supplied its
    // browser and that browser has been alive for BrowserWindow's minimum view age. A page load
    // or navigation commit is deliberately not part of this lifecycle gate.
    using BrowserCreationTime = std::chrono::steady_clock::time_point;
    void MarkBrowserCreated(BrowserCreationTime created_at) noexcept;
    [[nodiscard]] std::optional<std::chrono::steady_clock::duration> BrowserViewAgeAt(
        BrowserCreationTime now) const noexcept;
    [[nodiscard]] bool BrowserViewIsOldEnough(
        BrowserCreationTime now, std::chrono::steady_clock::duration minimum_age) const noexcept;
    [[nodiscard]] bool browser_was_created() const noexcept {
        return browser_created_at_.has_value();
    }

    void IncrementBlockedRequests() noexcept { ++blocked_requests_; }
    void ResetBlockedRequests() noexcept { blocked_requests_ = 0; }
    [[nodiscard]] std::uint64_t blocked_requests() const noexcept { return blocked_requests_; }
    // Tab sleep: a sleeping tab has released its CefBrowser (and view) but keeps its model state
    // (URL via startup_url/navigation snapshot, title, favicon). The scroll offset read from the
    // page just before it closed is replayed once the woken page finishes loading.
    // The page made a sound that no audio or video element accounts for (a script, or an embedded
    // frame). Nothing says when it stops, so the tab stays awake until the main page navigates.
    void SetUnexplainedSound(bool heard) noexcept { unexplained_sound_ = heard; }
    [[nodiscard]] bool unexplained_sound() const noexcept { return unexplained_sound_; }
    [[nodiscard]] TabSound& sound() noexcept { return sound_; }
    [[nodiscard]] const TabSound& sound() const noexcept { return sound_; }
    // The page is using the camera or the microphone. Belongs to the browser, so SetBrowser
    // clears it.
    void SetCapturing(bool capturing) noexcept { capturing_ = capturing; }
    [[nodiscard]] bool capturing() const noexcept { return capturing_; }
    void SetSleeping(bool sleeping) noexcept { sleeping_ = sleeping; }
    [[nodiscard]] bool sleeping() const noexcept { return sleeping_; }

    // When the tab was last on screen, Unix milliseconds; 0 until known. Saved with the session.
    void SetShownMs(std::int64_t ms) noexcept { shown_ms_ = ms; }
    [[nodiscard]] std::int64_t shown_ms() const noexcept { return shown_ms_; }
    void SetSavedScroll(double x, double y) noexcept {
        saved_scroll_x_ = x;
        saved_scroll_y_ = y;
        has_saved_scroll_ = x != 0.0 || y != 0.0;
    }
    void ClearSavedScroll() noexcept { SetSavedScroll(0.0, 0.0); }
    [[nodiscard]] bool has_saved_scroll() const noexcept { return has_saved_scroll_; }
    [[nodiscard]] double saved_scroll_x() const noexcept { return saved_scroll_x_; }
    [[nodiscard]] double saved_scroll_y() const noexcept { return saved_scroll_y_; }

  private:
    TabId id_;
    bool sleeping_ = false;
    std::int64_t shown_ms_ = 0;
    bool unexplained_sound_ = false;
    TabSound sound_;
    bool capturing_ = false;
    bool has_saved_scroll_ = false;
    double saved_scroll_x_ = 0.0;
    double saved_scroll_y_ = 0.0;
    std::string startup_url_;
    std::string custom_title_;
    bool pinned_ = false;
    bool opened_by_agent_ = false;
    bool asks_again_ = false;
    std::string typed_url_;
    std::string typed_target_;
    bool settings_document_ready_ = false;
    std::optional<TabId> group_parent_;
    std::string group_label_;
    NavigationState navigation_state_;

    CefRefPtr<CefBrowserView> browser_view_;
    std::optional<BrowserCreationTime> browser_created_at_;
    CefRefPtr<CefBrowser> browser_;
    CefRefPtr<CefImage> favicon_;
    std::string pending_favicon_url_;
    std::uint64_t blocked_requests_ = 0;
};

}  // namespace island

#endif  // ISLAND_TAB_H_
