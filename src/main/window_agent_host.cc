#include "window_agent_host.h"

#include <cstdlib>
#include <string_view>
#include <utility>

// The CEF view types must be complete before browser_window.h, whose delegate
// bases hold CefRefPtr<CefWindow>/<CefPanel>/<CefOverlayController> by value.
#include "browser_window.h"
#include "include/base/cef_bind.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

namespace {

// Island's own pages (start page, reports) are base64 data: documents; the
// agent gets a short stand-in instead of the blob.
std::string AgentVisibleUrl(const std::string& url) {
    return url.rfind("data:", 0) == 0 ? std::string("island://local-page") : url;
}

void RunIfAlive(std::shared_ptr<WindowAgentHost::Guard> guard, std::function<void()> task) {
    CEF_REQUIRE_UI_THREAD();
    if (guard->host != nullptr && task) task();
}

int ConfiguredPort() {
    const char* value = std::getenv("ISLAND_AGENT_PORT");
    if (value == nullptr || *value == '\0') return agent::AgentEndpoint::kDefaultPort;
    const int port = std::atoi(value);
    return port >= 0 && port <= 65535 ? port : agent::AgentEndpoint::kDefaultPort;
}

bool EndpointDisabled() {
    const char* value = std::getenv("ISLAND_AGENT_ENDPOINT");
    return value != nullptr && (std::string_view(value) == "off" || std::string_view(value) == "0");
}

// Names the tab the caller meant: the agent's own page, or the one it gave an index for.
std::string PrivilegedTabError(std::optional<std::size_t> tab) {
    return std::string(tab.has_value() ? "That tab" : "The agent's page") +
           " is Island's own Settings or research Plan tab. Open a page with browser_open_tab, "
           "or address a web page tab.";
}

// Why a page has no browser to act on. In a research the page sits in the Plan's space, which the
// person may not be viewing (a background tab gets its browser only when shown), so the remedy is
// to report the source, not to activate it: activating would move the person's view.
std::string NoLivePageText(bool research, std::optional<std::size_t> tab) {
    if (research) {
        const std::string what =
            tab.has_value() ? "Tab " + std::to_string(*tab) : std::string("The agent's page");
        return what +
               " has no live page: it is not shown in the window, and the person may be viewing "
               "another space. Do not activate it, because that moves the person's view. Leave "
               "this source unread and say so in the report.";
    }
    return std::string(tab.has_value() ? "Tab " + std::to_string(*tab)
                                       : std::string("The active tab")) +
           " has no live page yet: it is not shown in the window.";
}

// Why an agent tool could not reach its tab. Indices are in the agent's space.
std::string AgentTabErrorText(BrowserWindow::AgentTabError error, std::optional<std::size_t> tab) {
    switch (error) {
        case BrowserWindow::AgentTabError::kNoAgentPage:
            return "There is no tab to act on yet. Open one with browser_open_tab, or pass a tab "
                   "index.";
        case BrowserWindow::AgentTabError::kAgentPageClosed:
            return "The agent's page was closed (no live page). Open a new one with "
                   "browser_open_tab, or pass a tab index.";
        case BrowserWindow::AgentTabError::kNoSuchTab:
            return "No tab at index " + std::to_string(tab.value_or(0)) +
                   " in the agent's space (list tabs to see its indices).";
        case BrowserWindow::AgentTabError::kNone:
            break;
    }
    return "The agent's tab is unavailable.";
}

agent::HostStatus StatusFor(bool ok, std::string error) {
    return ok ? agent::HostStatus::Ok() : agent::HostStatus::Error(std::move(error));
}

}  // namespace

WindowAgentHost::WindowAgentHost(BrowserWindow& window)
    : window_(&window), toolbox_(*this), guard_(std::make_shared<Guard>()) {
    guard_->host = this;
}

WindowAgentHost::~WindowAgentHost() { Shutdown(); }

bool WindowAgentHost::StartEndpoint(const std::filesystem::path& discovery_file) {
    CEF_REQUIRE_UI_THREAD();
    if (EndpointDisabled() || guard_->host == nullptr) return false;
    if (endpoint_ != nullptr && endpoint_->running()) return true;
    // Tool calls arrive on HTTP threads; each one is posted to the UI thread
    // and runs only while the host is still alive.
    std::shared_ptr<Guard> guard = guard_;
    endpoint_ =
        std::make_unique<agent::AgentEndpoint>(toolbox_, [guard](std::function<void()> task) {
            CefPostTask(TID_UI,
                        CefCreateClosureTask(base::BindOnce(&RunIfAlive, guard, std::move(task))));
        });
    std::string error;
    if (!endpoint_->Start(ConfiguredPort(), &error) && !endpoint_->Start(0, &error)) {
        LOG(WARNING) << "Island agent endpoint unavailable: " << error;
        endpoint_.reset();
        return false;
    }
    if (!discovery_file.empty() && !endpoint_->WriteDiscoveryFile(discovery_file)) {
        LOG(WARNING) << "Could not write " << discovery_file.string();
    }
    return true;
}

void WindowAgentHost::Shutdown() {
    if (guard_->host == nullptr) return;
    guard_->host = nullptr;
    if (endpoint_ != nullptr) {
        endpoint_->Stop();
        endpoint_.reset();
    }
    devtools_.Shutdown();
}

void WindowAgentHost::OnBrowserClosed(CefRefPtr<CefBrowser> browser) {
    devtools_.ForgetBrowser(browser);
}

std::vector<agent::AgentSpaceInfo> WindowAgentHost::ListSpaces() {
    std::vector<agent::AgentSpaceInfo> spaces;
    const std::vector<Space>& model = window_->spaces();
    for (std::size_t index = 0; index < model.size(); ++index) {
        spaces.push_back({.index = index,
                          .name = model[index].name(),
                          .color_argb = model[index].color().argb,
                          .tab_count = model[index].tab_count(),
                          .active = index == window_->active_space_index()});
    }
    return spaces;
}

std::vector<agent::AgentTabInfo> WindowAgentHost::ListTabs() {
    std::vector<agent::AgentTabInfo> tabs;
    // The agent's space (the Plan's while a research runs), never the space on screen.
    const std::size_t space_index = window_->AgentSpaceIndex();
    const Space& space = window_->spaces()[space_index];
    const BrowserWindow::AgentTabLookup default_tab = window_->ResolveAgentTab(std::nullopt);
    for (std::size_t index = 0; index < space.tab_count(); ++index) {
        const Tab& tab = space.tabs()[index];
        const NavigationSnapshot& nav = tab.navigation_state().snapshot();
        tabs.push_back({.index = index,
                        .title = tab.DisplayTitle(),
                        .url = AgentVisibleUrl(nav.url.empty() ? tab.startup_url() : nav.url),
                        // During research the agent's page may be in a background space. Mark the
                        // logical default target, not the page visible to the person, so no-index
                        // tools and the action gate agree about which tab they address.
                        .active = default_tab.tab.has_value() &&
                                  default_tab.tab->space == space_index &&
                                  default_tab.tab->tab == index,
                        .loading = nav.load_phase == LoadPhase::kLoading,
                        .pinned = tab.pinned(),
                        .opened_by_agent = tab.opened_by_agent(),
                        .refusal = window_->IsAgentPrivilegedTab(index) ? PrivilegedTabError(index)
                                                                        : std::string(),
                        .id = tab.id().value});
    }
    return tabs;
}

std::vector<std::string> WindowAgentHost::TrustedSites() { return window_->trusted_sites(); }

std::string WindowAgentHost::RunningTaskId() { return window_->RunningPanelTaskId(); }

std::uint64_t WindowAgentHost::ResearchRun() { return window_->ResearchReadOnlyRun(); }

bool WindowAgentHost::ViewingAgentSpace() {
    return window_->AgentSpaceIndex() == window_->active_space_index();
}

void WindowAgentHost::ResearchRefused(const std::string& message) {
    window_->NoteResearchRefusal(message);
}

void WindowAgentHost::RequestConfirmation(agent::ConfirmationRequest request,
                                          std::function<void(agent::ConfirmationAnswer)> done) {
    // Tool calls already run on the UI thread (the endpoint hops them there), so the window takes
    // the card directly; it owns the 120 s timeout and answers kWithdrawn when it closes.
    window_->ShowConfirmation(std::move(request), std::move(done));
}

std::optional<std::string> WindowAgentHost::ResolveNavigationTarget(std::string_view text) {
    return window_->ResolveNavigationTarget(text);
}

agent::HostStatus WindowAgentHost::OpenTab(std::string_view url) {
    const BrowserWindow::AgentActing acting(*window_);
    const bool opened = window_->OpenAgentTab(url);
    if (opened) {
        window_->NoteAgentViewChange();
    }
    return StatusFor(opened, "Could not open that address.");
}

agent::HostStatus WindowAgentHost::Navigate(std::optional<std::size_t> tab, std::string_view url) {
    const BrowserWindow::AgentActing acting(*window_);
    const BrowserWindow::AgentTabLookup lookup = window_->ResolveAgentTab(tab);
    if (!lookup.tab.has_value()) {
        return agent::HostStatus::Error(AgentTabErrorText(lookup.error, tab));
    }
    if (window_->IsAgentPrivilegedTab(tab)) {
        return agent::HostStatus::Error(PrivilegedTabError(tab));
    }
    window_->NoteAgentAction(window_->spaces()[lookup.tab->space].tabs()[lookup.tab->tab].id());
    return StatusFor(window_->NavigateAgentTab(tab, url),
                     "Could not navigate: unknown tab or an address Island does not allow.");
}

agent::HostStatus WindowAgentHost::ActivateTab(std::size_t tab) {
    const BrowserWindow::AgentActing acting(*window_);
    const BrowserWindow::AgentTabLookup lookup = window_->ResolveAgentTab(tab);
    if (!lookup.tab.has_value()) {
        return agent::HostStatus::Error(AgentTabErrorText(lookup.error, tab));
    }
    const bool done = window_->ActivateAgentTab(tab);
    if (done) {
        window_->NoteAgentViewChange();
    }
    return StatusFor(done, "Could not activate that tab.");
}

agent::HostStatus WindowAgentHost::CloseTab(std::size_t tab) {
    const BrowserWindow::AgentActing acting(*window_);
    const BrowserWindow::AgentTabLookup lookup = window_->ResolveAgentTab(tab);
    if (!lookup.tab.has_value()) {
        return agent::HostStatus::Error(AgentTabErrorText(lookup.error, tab));
    }
    if (lookup.tab->space != window_->active_space_index()) {
        return agent::HostStatus::Error(
            "The agent's tab " + std::to_string(tab) +
            " is in a space the person is not viewing. Closing it is not allowed from here.");
    }
    const TabId id = window_->spaces()[lookup.tab->space].tabs()[lookup.tab->tab].id();
    if (window_->close_card_asking() || window_->BeingAskedToClose(id)) {
        return agent::HostStatus::Error(
            "Island is asking the person about closing. Try again after they answer.");
    }
    const bool done = window_->CloseAgentTab(tab);
    if (done) {
        window_->NoteAgentViewChange();
    }
    return StatusFor(done, "Could not close that tab.");
}

agent::HostStatus WindowAgentHost::PinTab(std::size_t tab, bool pinned) {
    const BrowserWindow::AgentActing acting(*window_);
    const BrowserWindow::AgentTabLookup lookup = window_->ResolveAgentTab(tab);
    if (!lookup.tab.has_value()) {
        return agent::HostStatus::Error(AgentTabErrorText(lookup.error, tab));
    }
    return StatusFor(window_->SetAgentTabPinned(tab, pinned), "Could not pin that tab.");
}

agent::HostStatus WindowAgentHost::SwitchSpace(std::size_t space) {
    const BrowserWindow::AgentActing acting(*window_);
    const bool done = window_->SelectSpaceIndex(space);
    if (done) {
        window_->NoteAgentViewChange();
    }
    return StatusFor(done, "No space at index " + std::to_string(space) + ".");
}

agent::HostStatus WindowAgentHost::NewSpace(std::string_view name) {
    const BrowserWindow::AgentActing acting(*window_);
    const bool done = window_->CreateSpace(name, /*opened_by_agent=*/true);
    if (done) {
        window_->NoteAgentViewChange();
    }
    return StatusFor(done, "Could not create a space.");
}

agent::HostStatus WindowAgentHost::RunAction(agent::AgentBrowserAction action) {
    const BrowserWindow::AgentActing acting(*window_);
    const bool history = action == agent::AgentBrowserAction::kBack ||
                         action == agent::AgentBrowserAction::kForward ||
                         action == agent::AgentBrowserAction::kReload;
    if (history) {
        // History moves the agent's own page, never the page the person is viewing.
        const BrowserWindow::AgentTabLookup lookup = window_->ResolveAgentTab(std::nullopt);
        if (!lookup.tab.has_value()) {
            return agent::HostStatus::Error(AgentTabErrorText(lookup.error, std::nullopt));
        }
        if (window_->IsAgentPrivilegedTab(std::nullopt)) {
            return agent::HostStatus::Error(PrivilegedTabError(std::nullopt));
        }
        CefRefPtr<CefBrowser> browser = window_->AgentBrowser(*lookup.tab);
        if (browser == nullptr) {
            return agent::HostStatus::Error(NoLivePageText(lookup.research, std::nullopt));
        }
        window_->NoteAgentAction(window_->spaces()[lookup.tab->space].tabs()[lookup.tab->tab].id());
        switch (action) {
            case agent::AgentBrowserAction::kBack:
                browser->GoBack();
                break;
            case agent::AgentBrowserAction::kForward:
                browser->GoForward();
                break;
            case agent::AgentBrowserAction::kReload:
                browser->Reload();
                break;
            default:
                break;
        }
        return agent::HostStatus::Ok();
    }
    switch (action) {
        case agent::AgentBrowserAction::kBack:
        case agent::AgentBrowserAction::kForward:
        case agent::AgentBrowserAction::kReload:
            break;  // handled above, on the agent's own page
        case agent::AgentBrowserAction::kToggleSplit:
            window_->NoteAgentViewChange();
            window_->ExecuteCommand(BrowserCommand::kToggleSplit);
            window_->NoteAgentViewChange();
            break;
        case agent::AgentBrowserAction::kToggleSidebar:
            window_->ToggleSidebar();
            break;
    }
    return agent::HostStatus::Ok();
}

void WindowAgentHost::DevToolsCall(std::optional<std::size_t> tab, std::string_view method,
                                   json::Value params, agent::DevToolsCallback done) {
    ForwardDevTools(tab, method, std::move(params), std::move(done), /*by_agent=*/true);
}

void WindowAgentHost::ReadPageForPerson(std::string_view method, json::Value params,
                                        agent::DevToolsCallback done) {
    ForwardDevTools(std::nullopt, method, std::move(params), std::move(done), /*by_agent=*/false);
}

void WindowAgentHost::ForwardDevTools(std::optional<std::size_t> tab, std::string_view method,
                                      json::Value params, agent::DevToolsCallback done,
                                      bool by_agent) {
    // Every page tool (read, snapshot, click, type, evaluate, screenshot) comes through here.
    // Island-owned privileged pages stay outside DevTools: an agent could approve its own Plan or
    // change browser preferences by operating Settings.
    const BrowserWindow::AgentTabLookup lookup = window_->ResolveAgentTab(tab);
    if (!lookup.tab.has_value() || window_->IsAgentPrivilegedTab(tab)) {
        agent::DevToolsReply reply;
        reply.ok = false;
        reply.error =
            lookup.tab.has_value() ? PrivilegedTabError(tab) : AgentTabErrorText(lookup.error, tab);
        done(std::move(reply));
        return;
    }
    // Escape could reach the card of the other split pane and answer for the person.
    if (method == "Input.dispatchKeyEvent" && params.StringOr("key", "") == "Escape" &&
        window_->PageQuestionShown()) {
        agent::DevToolsReply reply;
        reply.ok = false;
        reply.error = "A page is asking the person something. Try again later.";
        done(std::move(reply));
        return;
    }
    if (by_agent) {
        window_->NoteAgentAction(window_->spaces()[lookup.tab->space].tabs()[lookup.tab->tab].id());
    }
    // While Island asks about closing, only the person answers.
    if (method.starts_with("Input.") && window_->close_card_asking()) {
        agent::DevToolsReply reply;
        reply.ok = false;
        reply.error = "Island is asking the person about closing. Try again later.";
        done(std::move(reply));
        return;
    }
    CefRefPtr<CefBrowser> browser = window_->AgentBrowser(*lookup.tab);
    if (browser == nullptr) {
        // Never activates the page: that would move the person's view to the agent's space.
        agent::DevToolsReply reply;
        reply.ok = false;
        reply.error = NoLivePageText(lookup.research, tab);
        done(std::move(reply));
        return;
    }
    if (method.starts_with("Input.") || params.BoolOr("userGesture", false)) {
        window_->NoteAgentInput(browser->GetIdentifier());
    }
    // A page behind the expanded conversation draws no frames, so a screenshot would never answer.
    if (method == "Page.captureScreenshot" && window_->PageBehindConversation(browser)) {
        agent::DevToolsReply reply;
        reply.ok = false;
        reply.error =
            "The page is behind the expanded conversation, so it cannot be captured. Read it with "
            "page_snapshot or page_read, or ask the person to return to the side panel.";
        done(std::move(reply));
        return;
    }
    if (!by_agent) {
        devtools_.Call(browser, method, std::move(params), std::move(done));
        return;
    }
    // A click or script of the agent counts as the person's, and the page may answer it after the
    // call started: note both ends.
    BrowserWindow* const window = window_;
    const TabId id = window->spaces()[lookup.tab->space].tabs()[lookup.tab->tab].id();
    window->NoteAgentPageCall(id);
    devtools_.Call(browser, method, std::move(params),
                   [window, id, done = std::move(done)](agent::DevToolsReply reply) {
                       window->NoteAgentAction(id);
                       window->NoteAgentPageCall(id);
                       done(std::move(reply));
                   });
}

}  // namespace island
