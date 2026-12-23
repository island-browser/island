// The read-only rule of a Research. While it is on, the agent in Island's panel may read, scroll
// and follow plain links, and may change pages only in the tabs the run opened; other clients of
// the endpoint keep their rules but stay out of those tabs. Design: issue #82.

#include <algorithm>
#include <array>

#include "browser_tools.h"

namespace island::agent {
namespace {

using json::Value;

constexpr std::array<std::string_view, 12> kRefusedTools = {
    "page_type",
    "page_press_key",
    "page_evaluate",
    "browser_add_bookmark",
    "browser_remove_bookmark",
    "browser_add_favorite",
    "browser_remove_favorite",
    "browser_switch_space",
    "browser_new_space",
    "browser_pin_tab",
    "browser_toggle_split",
    "browser_toggle_sidebar",
};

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
}

std::string BrowserToolbox::ResearchRefusal(std::string_view tool, std::optional<std::size_t> tab,
                                            AgentCaller caller) {
    const bool acts_on_tab = tool.starts_with("page_") || Contains(kRunTabTools, tool) ||
                             tool == "browser_activate_tab" || tool == "browser_pin_tab";
    const auto in_run = [this, tab] {
        const std::optional<AgentTabInfo> info = FindTab(tab);
        return info && research_tabs_.count(info->id) > 0;
    };
    if (caller != AgentCaller::kPanel) {
        return acts_on_tab && in_run() ? "That tab belongs to a Research." : "";
    }
    if (Contains(kRefusedTools, tool)) return "A Research does not use this tool.";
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
    if (research_refused_.count(address) > 0 || IsStateChangingAddress(address)) {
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
            research_refused_.insert(*target);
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

void BrowserToolbox::ResearchClick(const json::Value& args, ToolCallback done) {
    const std::string locator = ElementLocatorScript(args);
    if (locator.empty()) {
        done(ToolResult::Error("page_click needs 'ref' or 'selector'."));
        return;
    }
    std::optional<std::size_t> tab;
    if (const Value* index = args.FindMember("tab")) {
        tab = static_cast<std::size_t>(index->AsDouble());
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
            if (!found->BoolOr("link", false)) {
                done(Refused("click \"" + text + "\"", "Only plain links can be followed."));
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
                done(Refused("click \"" + text + "\"",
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
                research_refused_.insert(*target);
            }
            Value navigate = Value::MakeObject().Set("url", Value::String(*target));
            if (tab) navigate.Set("tab", Value::Int(static_cast<std::int64_t>(*tab)));
            Call("browser_navigate", navigate, std::move(done), AgentCaller::kPanel);
        },
        /*user_gesture=*/false);
}

}  // namespace island::agent
