// The read-only rule of a Research. While it is on, the agent in Island's panel may read, scroll
// and follow plain links, and may change pages only in the tabs the run opened; other clients of
// the endpoint keep their rules but stay out of those tabs. Design: issue #82.

#include <algorithm>
#include <array>

#include "browser_tools.h"

namespace island::agent {
namespace {

using json::Value;

// Everything the panel's agent may use; a tool that is not listed here is refused.
constexpr std::array<std::string_view, 16> kAllowedTools = {
    "browser_list_tabs", "browser_list_spaces",  "browser_list_bookmarks", "browser_list_favorites",
    "browser_open_tab",  "browser_navigate",     "browser_back",           "browser_forward",
    "browser_reload",    "browser_activate_tab", "browser_close_tab",      "page_read",
    "page_snapshot",     "page_scroll",          "page_screenshot",        "page_click",
};

// These take no tab: they act on the default one, whatever a "tab" argument says.
constexpr std::array<std::string_view, 3> kDefaultTabTools = {
    "browser_back",
    "browser_forward",
    "browser_reload",
};

std::string WithoutFragment(const std::string& address) {
    return address.substr(0, address.find('#'));
}

// Tools that act on a page or a tab, so they are limited to the run's own tabs.
constexpr std::array<std::string_view, 6> kRunTabTools = {
    "browser_navigate", "browser_back",      "browser_forward",
    "browser_reload",   "browser_close_tab", "page_click",
};

bool Contains(const auto& list, std::string_view value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

// What the element a click names is, read without the rights of a real click.
std::string LinkScript(const std::string& locator) {
    return "(() => { const el = " + locator +
           "; if (!el) return JSON.stringify({ok: false}); "
           "const a = el.closest('a'); "
           "if (!a) return JSON.stringify({ok: true, link: false, "
           "text: String(el.innerText || el.value || '').slice(0, 200)}); "
           "return JSON.stringify({ok: true, link: true, "
           "raw: String(a.getAttribute('href') || ''), href: String(a.href || ''), "
           "download: a.hasAttribute('download'), page: String(location.href), "
           "text: String(a.innerText || '').slice(0, 200), "
           "label: String(a.getAttribute('aria-label') || a.title || '').slice(0, 200)}); })()";
}

}  // namespace

void BrowserToolbox::SyncResearchRun(std::uint64_t run) {
    if (run == research_run_) return;
    research_run_ = run;
    research_tabs_.clear();
    research_refused_.clear();
    research_notified_ = false;
    research_downloads_told_.clear();
    research_downloads_more_ = false;
    research_download_unsaid_ = false;
}

bool BrowserToolbox::CancelsResearchDownload(std::optional<std::uint64_t> tab_id,
                                             std::string_view file) {
    const std::uint64_t run = host_.ResearchRun();
    if (run == 0) return false;
    SyncResearchRun(run);
    if (tab_id && research_tabs_.count(*tab_id) == 0) return false;
    research_download_unsaid_ = true;
    // A page can invent any number of names, so only the first few get their own line.
    const std::string shown = CardText(file);
    if (research_downloads_told_.count(shown) > 0) return true;
    if (research_downloads_told_.size() < 3) {
        research_downloads_told_.insert(shown);
        host_.ResearchRefused("Research only reads, so Island cancelled the download \"" + shown +
                              "\". To get it, open its address in your own tab, or send the agent "
                              "another message and download it again.");
    } else if (!research_downloads_more_) {
        research_downloads_more_ = true;
        host_.ResearchRefused("Research only reads, so Island cancelled more downloads.");
    }
    return true;
}

std::string BrowserToolbox::ResearchRefusal(std::string_view tool, std::optional<std::size_t> tab,
                                            AgentCaller caller) {
    if (Contains(kDefaultTabTools, tool)) tab.reset();
    const bool acts_on_tab = tool.starts_with("page_") || Contains(kRunTabTools, tool) ||
                             tool == "browser_activate_tab" || tool == "browser_pin_tab";
    const auto in_run = [this, tab] {
        const std::optional<AgentTabInfo> info = FindTab(tab);
        return info && research_tabs_.count(info->id) > 0;
    };
    if (caller != AgentCaller::kPanel) {
        return acts_on_tab && in_run() ? "That tab belongs to a Research." : "";
    }
    if (!Contains(kAllowedTools, tool)) return "A Research does not use this tool.";
    if (tool == "browser_activate_tab") {
        return in_run() && host_.ViewingAgentSpace()
                   ? ""
                   : "A Research shows only its own tabs, while the person views its space.";
    }
    if (Contains(kRunTabTools, tool) && !in_run()) {
        return "A Research acts only in tabs it opened. Open one with browser_open_tab.";
    }
    return "";
}

std::string BrowserToolbox::ResearchAddressRefusal(const std::string& address) const {
    if (research_refused_.count(WithoutFragment(address)) > 0 || IsStateChangingAddress(address)) {
        return "Opening this address could change something (sign out, delete, unsubscribe).";
    }
    return "";
}

ToolResult BrowserToolbox::Refused(const std::string& what, const std::string& why) {
    if (!research_notified_) {
        research_notified_ = true;
        host_.ResearchRefused("Research only reads, so Island refused to " + what + ".");
    }
    return ToolResult::Error("Research only reads, so Island refused to " + what + ". " + why +
                             " Do not try another way; say in the report what stayed unread.");
}

void BrowserToolbox::ResearchOpenTab(const std::string& url, ToolCallback done) {
    if (const std::optional<std::string> target =
            url.empty() ? std::nullopt : host_.ResolveNavigationTarget(url)) {
        const std::string why = ResearchAddressRefusal(*target);
        if (!why.empty()) {
            research_refused_.insert(WithoutFragment(*target));
            done(Refused("open " + *target, why));
            return;
        }
    }
    std::set<std::uint64_t> before;
    for (const AgentTabInfo& info : host_.ListTabs()) before.insert(info.id);
    const HostStatus status = host_.OpenTab(url);
    if (!status.ok) {
        done(ToolResult::Error(status.error));
        return;
    }
    for (const AgentTabInfo& info : host_.ListTabs()) {
        if (before.count(info.id) == 0) research_tabs_.insert(info.id);
    }
    done(ToolResult::Text("Opened a new tab."));
}

void BrowserToolbox::ResearchClick(const json::Value& args, std::optional<std::size_t> tab,
                                   ToolCallback done) {
    const std::string locator = ElementLocatorScript(args);
    if (locator.empty()) {
        done(ToolResult::Error("page_click needs 'ref' or 'selector'."));
        return;
    }
    Evaluate(
        tab, LinkScript(locator),
        [this, tab, done = std::move(done)](bool ok, Value value, std::string error) mutable {
            std::optional<Value> found;
            if (ok && value.IsString()) found = json::Parse(value.string_val);
            if (!found || !found->BoolOr("ok", false)) {
                done(ToolResult::Error("page_click failed: " +
                                       (ok ? std::string("element not found.") : error)));
                return;
            }
            const std::string text(found->StringOr("text", ""));
            const std::string shown = CardText(text);
            if (!found->BoolOr("link", false)) {
                done(Refused("click \"" + shown + "\"", "Only plain links can be followed."));
                return;
            }
            const std::string raw(found->StringOr("raw", ""));
            const std::string href(found->StringOr("href", ""));
            const std::string page(found->StringOr("page", ""));
            const bool web = href.starts_with("http://") || href.starts_with("https://");
            const bool same_page = raw.starts_with("#") || (href.find('#') != std::string::npos &&
                                                            href.substr(0, href.find('#')) ==
                                                                page.substr(0, page.find('#')));
            if (!web || same_page || found->BoolOr("download", false)) {
                done(Refused("click \"" + shown + "\"",
                             "Only links to another web page can be followed."));
                return;
            }
            // Resolved once, then judged and loaded: the same address throughout.
            const std::optional<std::string> target = host_.ResolveNavigationTarget(href);
            if (!target) {
                done(ToolResult::Error("Island does not open that address."));
                return;
            }
            if (IsConsequentialLabel(text) || IsConsequentialLabel(found->StringOr("label", ""))) {
                research_refused_.insert(WithoutFragment(*target));
            }
            Value navigate = Value::MakeObject().Set("url", Value::String(*target));
            if (tab) navigate.Set("tab", Value::Int(static_cast<std::int64_t>(*tab)));
            Call("browser_navigate", navigate, std::move(done), AgentCaller::kPanel);
        },
        /*user_gesture=*/false);
}

}  // namespace island::agent
