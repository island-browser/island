#ifndef ISLAND_LOCAL_PAGE_H_
#define ISLAND_LOCAL_PAGE_H_

// Island's built-in pages (the agent panel, Settings, the all-tabs
// overview, and the start page): each is an embedded HTML document shown in its own
// CefBrowserView. Native -> page goes through ExecuteJavaScript
// (window.islandRender(state)); page -> native goes through console messages
// carrying a fixed prefix, which only these pages' client listens to. The
// pages never navigate away; links are handed to the delegate as "open_url".

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "include/views/cef_browser_view.h"
#include "json_util.h"

namespace island {

enum class LocalPageKind : std::uint8_t {
    kAgent,
    kSettings,
    kTabOverview,
    // The managed local bookmark library; its page document and URL live here.
    kBookmarks,
    // The saved visits, searchable and deletable; shown in the content slot like kBookmarks.
    kHistory,
    // Island's own start/search page. Unlike the others it is not shown in a
    // LocalPage view: it is the document a tab's own browser loads, so a
    // search can navigate that tab. Its messages reach the window through the
    // tab client's console handler, only from the main frame at this page's URL.
    kStart,
    // A finished research report. Like kStart it is the document a tab's own
    // browser loads (the fixed page URL plus "#<report id>"), so reports sit in
    // ordinary tabs; its messages are accepted from the main frame of such a
    // tab only, and the report is the one named by the URL, never by the page.
    kReport,
    // The research plan (Plan tab). Like kReport it is the document of an ordinary tab, the
    // fixed page URL; its messages are accepted from that tab's main frame only.
    kPlan,
};

class LocalPageDelegate {
  public:
    virtual ~LocalPageDelegate() = default;
    // One decoded {"type": ...} message from a page (UI thread).
    virtual void OnLocalPageMessage(LocalPageKind kind, const json::Value& message) = 0;
    virtual void OnLocalPageBrowserCreated(LocalPageKind kind) {}
};

class LocalPage final {
  public:
    LocalPage(LocalPageKind kind, LocalPageDelegate& delegate);
    ~LocalPage();

    LocalPage(const LocalPage&) = delete;
    LocalPage& operator=(const LocalPage&) = delete;

    [[nodiscard]] LocalPageKind kind() const noexcept { return kind_; }
    [[nodiscard]] CefRefPtr<CefBrowserView> view() const { return view_; }
    // Sends a state update to the page. Updates sent before the page loaded
    // are replayed once it is ready.
    void Render(const std::string& state_json);
    // True once the page has loaded; state rendered before that is only queued.
    [[nodiscard]] bool loaded() const;
    [[nodiscard]] bool browser_was_created() const;
    [[nodiscard]] std::optional<std::chrono::steady_clock::duration> BrowserViewAgeAt(
        std::chrono::steady_clock::time_point now) const;
    // Focuses the page and asks it to focus its primary input.
    void Focus();
    // Stops delivering messages and closes the page's browser.
    void Close();

    // The data: URL a page's browser loads.
    [[nodiscard]] static std::string PageUrl(LocalPageKind kind);
    // The short address Island shows instead of the embedded data: document. The start page is
    // intentionally empty so focusing the address field presents its placeholder.
    [[nodiscard]] static std::string_view DisplayUrl(LocalPageKind kind) noexcept;
    // Decodes a console line from a page; std::nullopt for anything that is
    // not a well-formed page message.
    [[nodiscard]] static std::optional<json::Value> DecodeMessage(std::string_view console_text);
    // Wraps a state object as the JavaScript call that applies it.
    [[nodiscard]] static std::string RenderScript(std::string_view state_json);

    static constexpr std::string_view kMessagePrefix = "\x01island:";

    class Client;

  private:
    LocalPageKind kind_;
    CefRefPtr<Client> client_;
    CefRefPtr<CefBrowserView> view_;
};

}  // namespace island

#endif  // ISLAND_LOCAL_PAGE_H_
