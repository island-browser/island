#include "island_app.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "backup.h"
#include "browser_window.h"
#include "certificate_policy.h"
#include "data_paths.h"
#include "dev_capture.h"
#include "include/base/cef_bind.h"
#include "include/cef_browser.h"
#include "include/cef_command_line.h"
#include "include/cef_task.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_display.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "lifecycle_config.h"
#include "relaunch_args.h"
#include "remote_debugging.h"

namespace island {
namespace {

constexpr char kDevDisplaySwitch[] = "island-dev-display";

DipRect ToDipRect(const CefRect& rect) {
    return {.x = rect.x, .y = rect.y, .width = rect.width, .height = rect.height};
}

// The window bounds --island-dev-display asks for. When it names no display, logs the displays
// there are and returns nothing.
std::optional<CefRect> ResolveDevDisplay(const std::string& point) {
    std::vector<CefRefPtr<CefDisplay>> cef_displays;
    CefDisplay::GetAllDisplays(cef_displays);
    std::vector<DevDisplay> displays;
    displays.reserve(cef_displays.size());
    for (const CefRefPtr<CefDisplay>& display : cef_displays) {
        displays.push_back({.bounds = ToDipRect(display->GetBounds()),
                            .work_area = ToDipRect(display->GetWorkArea())});
    }
    const std::optional<DipRect> bounds =
        DevWindowBounds(point, displays, kChromeWindowWidth, kChromeWindowHeight);
    if (bounds.has_value()) {
        std::fprintf(stderr, "island-dev: window at %d,%d %dx%d\n", bounds->x, bounds->y,
                     bounds->width, bounds->height);
        return CefRect(bounds->x, bounds->y, bounds->width, bounds->height);
    }
    std::fprintf(stderr, "island-dev: --island-dev-display=%s is not a point on a display\n",
                 point.c_str());
    for (const DevDisplay& display : displays) {
        std::fprintf(stderr, "island-dev: display at %d,%d %dx%d\n", display.bounds.x,
                     display.bounds.y, display.bounds.width, display.bounds.height);
    }
    return std::nullopt;
}

}  // namespace

IslandApp::IslandApp(StartupOptions startup_options, std::optional<int> remote_debugging_port,
                     std::optional<std::string> dev_display)
    : startup_options_(startup_options),
      remote_debugging_port_(remote_debugging_port),
      dev_display_(std::move(dev_display)) {}

IslandApp::~IslandApp() = default;

void IslandApp::OnBeforeCommandLineProcessing(const CefString& process_type,
                                              CefRefPtr<CefCommandLine> command_line) {
    // An empty process type is the browser process; helpers inherit what they
    // need from it.
    if (!process_type.empty()) {
        return;
    }
    for (const std::string_view name : kBrowserProcessSwitches) {
        const auto separator = name.find('=');
        if (separator == std::string_view::npos) {
            command_line->AppendSwitch(std::string(name));
        } else {
            command_line->AppendSwitchWithValue(std::string(name.substr(0, separator)),
                                               std::string(name.substr(separator + 1)));
        }
    }
    ApplyRemoteDebuggingPlan(PlanRemoteDebuggingSwitches(remote_debugging_port_), *command_line);
}

CefRefPtr<CefBrowserProcessHandler> IslandApp::GetBrowserProcessHandler() { return this; }

void IslandApp::OnContextInitialized() {
    CEF_REQUIRE_UI_THREAD();

    ApplyCertificatePolicy(CefRequestContext::GetGlobalContext());
    if (browser_window_ == nullptr) {
        std::optional<CefRect> background_bounds;
        if (dev_display_.has_value()) {
            background_bounds = ResolveDevDisplay(*dev_display_);
            if (!background_bounds.has_value()) {
                dev_display_refused_ = true;
                // Posted, because this callback can run before the message loop does.
                CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&CefQuitMessageLoop)));
                return;
            }
        }
        // CEF has acquired the single-instance lock before invoking this callback.
        if (!startup_options_.is_smoke_test()) {
            const auto directory = IslandDataDirectory();
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch());
            if (RestorePending(directory) &&
                !ApplyPendingRestore(directory, std::to_string(seconds.count()))) {
                std::fputs("Island could not finish restoring its profile.\n", stderr);
                CefQuitMessageLoop();
                return;
            }
        }
        // The smoke run starts from its fixed page and never touches the
        // session file, so it stays deterministic on any machine.
        browser_window_ = BrowserWindow::Create(
            std::string(startup_options_.initial_url()),
            /*persist_session=*/!startup_options_.is_smoke_test(), background_bounds);
        browser_window_->SetNavigationObserver(navigation_observer_);
        browser_window_->SetChromeObserver(chrome_observer_);
        // The smoke run stays deterministic: no rare icons there.
        if (!startup_options_.is_smoke_test()) {
            browser_window_->SetRareIconRoll(
                [] { return static_cast<std::uint32_t>(std::random_device{}()); });
        }
    }
}

bool IslandApp::OnAlreadyRunningAppRelaunch(CefRefPtr<CefCommandLine> command_line,
                                            const CefString& /*current_directory*/) {
    CEF_REQUIRE_UI_THREAD();

    // A test copy that found this profile already open must not raise the window on this screen.
    if (command_line != nullptr && command_line->HasSwitch(kDevDisplaySwitch)) {
        return true;
    }
    if (browser_window_ != nullptr && command_line != nullptr) {
        std::vector<CefString> raw;
        command_line->GetArguments(raw);
        std::vector<std::string> arguments;
        arguments.reserve(raw.size());
        for (const CefString& argument : raw) {
            arguments.push_back(argument.ToString());
        }
        browser_window_->HandleRelaunch(RelaunchUrls(arguments));
    }
    return true;
}

void IslandApp::ExecuteCommand(BrowserCommand command) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ExecuteCommand(command);
    }
}

void IslandApp::RunFolderCommand(std::string_view id) {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->RunPaletteCommand(id);
    }
}

void IslandApp::RouteCurrentSite() {
    if (browser_window_ != nullptr) {
        browser_window_->RouteCurrentSite();
    }
}

std::string IslandApp::CurrentRouteMenuTitle() const {
    return browser_window_ != nullptr ? browser_window_->CurrentRouteMenuTitle() : "";
}

void IslandApp::RunKeyAction(KeyAction action) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->RunKeyAction(action);
    }
}

void IslandApp::RunEscapeShortcut() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->RunEscapeShortcut();
    }
}

bool IslandApp::CloseCardAsking() const {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->close_card_asking();
}

bool IslandApp::EscapeLeavesPageFullscreen() const {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->EscapeLeavesPageFullscreen();
}

bool IslandApp::EscapeAnswersPageDialog() const {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->EscapeAnswersPageDialog();
}

bool IslandApp::TakeAddressTab() {
    CEF_REQUIRE_UI_THREAD();
    return browser_window_ != nullptr && browser_window_->TakeAddressTab();
}

bool IslandApp::ShortcutsSkipPage() const {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->ShortcutsSkipPage();
}

void* IslandApp::WindowViewHandle() const {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr ? browser_window_->WindowViewHandle() : nullptr;
}

bool IslandApp::CanStopLoading() const {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->CanStopLoading();
}

bool IslandApp::CanStopLoadingWithEscape() const {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->CanStopLoadingWithEscape();
}

void IslandApp::ShowWelcomeFlow() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ShowWelcomeFlow();
    }
}

void IslandApp::SetThemePreference(ThemePreference preference) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        static_cast<void>(browser_window_->SetThemePreference(preference));
    }
}

void IslandApp::BeginAddressEditing() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->BeginAddressEditing();
    }
}

void IslandApp::ShowSearchPalette() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ShowSearchPalette();
    }
}

void IslandApp::ShowCommandPalette() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ShowCommandPalette();
    }
}

void IslandApp::ShowCommandPaletteWithQueryForDev(std::string_view query) {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowCommandPaletteWithQueryForDev(query);
    }
}

void IslandApp::BeginSpaceRenaming() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->BeginSpaceRenaming();
    }
}

void IslandApp::OpenSpaceMenu() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->OpenSpaceMenu();
    }
}

void IslandApp::SetActiveSpaceIcon(const std::string& icon_id) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        static_cast<void>(
            browser_window_->SetSpaceIcon(browser_window_->active_space_index(), icon_id));
    }
}

void IslandApp::SetSpaceIconForDev(std::size_t index, const std::string& icon_id) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        static_cast<void>(browser_window_->SetSpaceIcon(index, icon_id));
    }
}

std::string IslandApp::ActiveSpaceIconId() const {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ == nullptr) {
        return {};
    }
    const Space* space = browser_window_->FindSpace(browser_window_->active_space_id());
    return space != nullptr ? space->icon_id() : std::string();
}

void IslandApp::MoveSpaceLeft() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        static_cast<void>(browser_window_->MoveActiveSpace(-1));
    }
}

void IslandApp::MoveSpaceRight() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        static_cast<void>(browser_window_->MoveActiveSpace(1));
    }
}

void IslandApp::ToggleSidebar() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ToggleSidebar();
    }
}

void IslandApp::SetSidebarExpanded(bool expanded) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->SetSidebarExpanded(expanded);
    }
}

void IslandApp::NavigateActiveTab(const std::string& address) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        // Submitting needs an edit in progress, exactly as when the user focuses the field.
        browser_window_->BeginAddressEditing();
        browser_window_->SubmitAddressDraft(address);
    }
}

std::size_t IslandApp::SleepInactiveTabsNow() {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr ? browser_window_->SleepInactiveTabsNow() : 0;
}

bool IslandApp::OpenPeek(const std::string& address) {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->OpenPeek(address);
}

bool IslandApp::ActivateFavoriteForDev(bool global, std::size_t index) {
    CEF_REQUIRE_UI_THREAD();

    return browser_window_ != nullptr && browser_window_->ActivateFavoriteForDev(global, index);
}

bool IslandApp::FocusNewTabForDev() {
    CEF_REQUIRE_UI_THREAD();
    return browser_window_ != nullptr && browser_window_->FocusNewTabForDev();
}

void IslandApp::TypeAddressForDev(const std::string& text) {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->TypeAddressForDev(text);
    }
}

std::string IslandApp::AddressStateForDev() const {
    CEF_REQUIRE_UI_THREAD();
    return browser_window_ != nullptr ? browser_window_->AddressStateForDev() : std::string();
}

bool IslandApp::FocusGlobalFavoriteForDev(std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    return browser_window_ != nullptr && browser_window_->FocusGlobalFavoriteForDev(index);
}

std::size_t IslandApp::SleepingTabCount() const {
    return browser_window_ != nullptr ? browser_window_->sleeping_tab_count() : 0;
}

std::string IslandApp::DevStateReport() const {
    if (browser_window_ == nullptr) {
        return "no window";
    }
    std::size_t tabs = 0;
    for (const Space& space : browser_window_->spaces()) {
        tabs += space.tab_count();
    }
    return "spaces=" + std::to_string(browser_window_->space_count()) +
           " tabs=" + std::to_string(tabs) +
           " sleeping=" + std::to_string(browser_window_->sleeping_tab_count()) +
           " peek=" + (browser_window_->peek_open() ? "open" : "closed") +
           " attaches=" + std::to_string(browser_window_->AttachCountForTest()) +
           " browser_size_changes=" +
           std::to_string(browser_window_->BrowserViewSizeChangeCountForDev()) +
           " chrome_relayouts=" + std::to_string(browser_window_->ChromeRelayoutCountForDev());
}

void IslandApp::FindInPage(const std::string& query) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->FindInPage(query);
    }
}

void IslandApp::StartResearch(const std::string& question) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        static_cast<void>(browser_window_->StartResearch(question));
    }
}

void IslandApp::OpenPlanFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->OpenPlanFixtureTab(/*include_child_tabs=*/true);
    }
}

void IslandApp::ShowConfirmationFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowConfirmationFixtureForDev();
    }
}

void IslandApp::ShowQueueFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowQueueFixtureForDev();
    }
}

void IslandApp::ShowQuoteFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowQuoteFixtureForDev();
    }
}

void IslandApp::ShowCollectFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowCollectFixtureForDev();
    }
}

void IslandApp::ShowCommandsFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowCommandsFixtureForDev(false);
    }
}

void IslandApp::ShowCommandFormFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowCommandsFixtureForDev(true);
    }
}

void IslandApp::ShowThreadFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowThreadFixtureForDev();
    }
}

void IslandApp::ShowArticleFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowArticleFixtureForDev();
    }
}

void IslandApp::ShowCollectionReportFixture() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->ShowCollectionReportFixtureForDev();
    }
}

void IslandApp::OpenAgentPagesForDev(int count, int gap_ms) {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->OpenAgentPagesInQuickSuccessionForDev(count, gap_ms);
    }
}

void IslandApp::OpenNewestReport() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr && !browser_window_->reports().reports.empty()) {
        static_cast<void>(browser_window_->OpenReportTab(browser_window_->reports().reports[0].id));
    }
}

void IslandApp::ApplyAppearanceForDev(const std::string& key, const std::string& value) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ApplyAppearanceForDev(key, value);
    }
}

void IslandApp::ToggleAgentPanel() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ToggleAgentPanel();
    }
}

void IslandApp::OpenSettings() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->OpenSettings();
    }
}

void IslandApp::OpenBookmarksPage() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->OpenBookmarksPage();
    }
}

void IslandApp::OpenHistoryPage() {
    CEF_REQUIRE_UI_THREAD();
    if (browser_window_ != nullptr) {
        browser_window_->OpenHistoryPage();
    }
}

void IslandApp::OpenSettingsSection(const std::string& section) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->OpenSettingsSection(section);
    }
}

void IslandApp::ToggleTabOverview() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->ToggleTabOverview();
    }
}

void IslandApp::RequestClose() {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        browser_window_->RequestClose();
    }
}

void IslandApp::SelectActiveSpaceTabIndex(std::size_t index) {
    CEF_REQUIRE_UI_THREAD();

    if (browser_window_ != nullptr) {
        static_cast<void>(browser_window_->SelectActiveSpaceTabIndex(index));
    }
}

void IslandApp::SetNavigationObserver(NavigationObserver* observer) {
    CEF_REQUIRE_UI_THREAD();

    navigation_observer_ = observer;
    if (browser_window_ != nullptr) {
        browser_window_->SetNavigationObserver(observer);
    }
}

void IslandApp::SetChromeObserver(ChromeObserver* observer) {
    CEF_REQUIRE_UI_THREAD();

    chrome_observer_ = observer;
    if (browser_window_ != nullptr) {
        browser_window_->SetChromeObserver(observer);
    }
}

}  // namespace island
