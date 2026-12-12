#include "include/views/cef_window.h"

#include "browser_window.h"

#include <string>
#include <utility>

#include "agent_context.h"
#include "include/wrapper/cef_helpers.h"
#include "space_routing.h"

namespace island {

bool BrowserWindow::OpenInRoutedSpace(std::string_view url) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_) {
        return false;
    }
    const auto target = RouteForUrl(url, RouteRulesFromSpaces(spaces_));
    if (!target || *target == active_space_id()) {
        return false;
    }
    for (std::size_t i = 0; i < spaces_.size(); ++i) {
        if (spaces_[i].id() == *target) {
            AddTabInSpace(i, std::string(url), TabPlacement::kEnd);
            return true;
        }
    }
    return false;
}

bool BrowserWindow::AlwaysOpenHostInActiveSpace(std::string_view url) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || !(url.starts_with("https://") || url.starts_with("http://"))) {
        return false;
    }
    const auto pattern = NormalizeRoutePattern(url);
    if (!pattern) {
        return false;
    }
    const auto move = AssignRoute(spaces_, active_space_id(), *pattern);
    std::string message = *pattern + " now opens in " + active_space().name();
    if (move.moved_from) {
        if (const Space* previous = FindSpace(*move.moved_from)) {
            message += " (moved from " + previous->name() + ")";
        }
    }
    bookmark_notice_ = std::move(message) + ".";
    UpdateChromeCollections();
    ScheduleLocalPagesRender();
    return true;
}

bool BrowserWindow::StopRoutingHost(std::string_view host) {
    CEF_REQUIRE_UI_THREAD();
    const auto pattern = NormalizeRoutePattern(host);
    if (closing_ || !pattern || !RemoveRoute(spaces_, *pattern)) {
        return false;
    }
    bookmark_notice_ = "Stopped routing " + *pattern + ".";
    UpdateChromeCollections();
    ScheduleLocalPagesRender();
    return true;
}

bool BrowserWindow::RunRoutingMenuCommand(int offset, std::string_view url) {
    return offset == kRouteMenuOffset && AlwaysOpenHostInActiveSpace(url);
}

std::string BrowserWindow::CurrentRoutingUrl() const {
    const Tab* tab = ShownTab();
    return tab != nullptr && !show_internal_page_ ? EffectiveUrl(*tab) : "";
}

void BrowserWindow::RouteCurrentSite() {
    static_cast<void>(AlwaysOpenHostInActiveSpace(CurrentRoutingUrl()));
}

std::string BrowserWindow::RouteContextMenuTitle(std::string_view url) const {
    if (url.starts_with("https://") || url.starts_with("http://")) {
        if (const auto host = NormalizeRoutePattern(url)) {
            return "Always open " + *host + " in " + active_space().name();
        }
    }
    return "";
}

std::string BrowserWindow::CurrentRouteMenuTitle() const {
    if (!RouteContextMenuTitle(CurrentRoutingUrl()).empty()) {
        return "Always Open This Site in " + active_space().name();
    }
    return "";
}

std::optional<std::string> BrowserWindow::CurrentMatchedRoutePattern() const {
    if (const auto rule = MatchingRouteForUrl(CurrentRoutingUrl(), RouteRulesFromSpaces(spaces_))) {
        return rule->pattern;
    }
    return std::nullopt;
}

RoutingCommandState BrowserWindow::CurrentRoutingCommandState() const {
    if (CurrentRouteMenuTitle().empty()) {
        return {};
    }
    return {.space_name = active_space().name(),
            .matched_pattern = CurrentMatchedRoutePattern().value_or("")};
}

json::Value BrowserWindow::SiteRoutingJson() const {
    auto entries = json::Value::MakeArray();
    for (const Space& space : spaces_) {
        for (const auto& pattern : space.routes()) {
            entries.Push(json::Value::MakeObject()
                             .Set("host", json::Value::String(pattern))
                             .Set("space", json::Value::String(space.name())));
        }
    }
    return entries;
}

}  // namespace island
