#ifndef ISLAND_BROWSER_WINDOW_H_
#define ISLAND_BROWSER_WINDOW_H_

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "active_tab_provider.h"
#include "address_indicators.h"
#include "address_input.h"
#include "address_suggestions.h"
#include "agent_commands.h"
#include "agent_endpoint.h"
#include "agent_navigation.h"
#include "agent_providers.h"
#include "agent_session.h"
#include "agent_task_queue.h"
#include "backup.h"
#include "bookmark_import.h"
#include "bookmark_store.h"
#include "browser_chrome.h"
#include "browser_command.h"
#include "browser_import.h"
#include "browser_tools.h"
#include "cef_content_blocker.h"
#include "cheatsheet_overlay.h"
#include "chrome_snapshot.h"
#include "clipboard.h"
#include "close_card_overlay.h"
#include "close_question.h"
#include "collect_prompt.h"
#include "command_palette.h"
#include "command_palette_view.h"
#include "devtools_bridge.h"
#include "displayed_tab.h"
#include "download_guard.h"
#include "download_list.h"
#include "downloads_card_overlay.h"
#include "favorite_tabs.h"
#include "find_bar_model.h"
#include "find_bar_overlay.h"
#include "history_recorder.h"
#include "include/cef_client.h"
#include "include/cef_focus_handler.h"
#include "include/cef_jsdialog_handler.h"
#include "include/cef_keyboard_handler.h"
#include "include/cef_permission_handler.h"
#include "include/cef_request_handler.h"
#include "include/cef_resource_request_handler.h"
#include "include/internal/cef_types.h"
#include "include/views/cef_browser_view_delegate.h"
#include "include/views/cef_window_delegate.h"
#include "keymap.h"
#include "link_open_policy.h"
#include "local_page.h"
#include "navigation_state.h"
#include "notice_overlay.h"
#include "page_dialog.h"
#include "page_dialog_overlay.h"
#include "page_fullscreen.h"
#include "pdf_save.h"
#include "peek_overlay.h"
#include "permission_card_overlay.h"
#include "permission_prompts.h"
#include "person_download.h"
#include "plan_edits.h"
#include "plan_graph.h"
#include "prefs_store.h"
#include "project_runs.h"
#include "reader_mode.h"
#include "report_store.h"
#include "research_prompt.h"
#include "retired_pages.h"
#include "search_engine.h"
#include "search_palette.h"
#include "session_save_scheduler.h"
#include "session_store.h"
#include "settings_focus.h"
#include "sidebar_state.h"
#include "site_requests.h"
#include "site_search.h"
#include "space.h"
#include "space_menu.h"
#include "space_rename_overlay.h"
#include "start_tiles.h"
#include "suggestion_overlay.h"
#include "tab.h"
#include "tab_archive.h"
#include "tab_sleep_policy.h"
#include "unsaved_probe.h"
#include "updater.h"
#include "welcome_flow.h"

class CefBrowser;
class CefBrowserView;
class CefFrame;
class CefOverlayController;
class CefWindow;

namespace island {

class WindowAgentHost;

[[nodiscard]] inline ChromeTheme ClassifyChromeTheme(cef_color_t primary_background) noexcept {
    constexpr std::uint32_t kLuminanceScale = 10000;
    constexpr std::uint32_t kRedWeight = 2126;
    constexpr std::uint32_t kGreenWeight = 7152;
    constexpr std::uint32_t kBlueWeight = 722;
    constexpr std::uint32_t kDarkThemeLuminance = 128;

    const std::uint32_t luminance = (kRedWeight * CefColorGetR(primary_background) +
                                     kGreenWeight * CefColorGetG(primary_background) +
                                     kBlueWeight * CefColorGetB(primary_background)) /
                                    kLuminanceScale;
    return luminance < kDarkThemeLuminance ? ChromeTheme::kDark : ChromeTheme::kLight;
}

// What the palette's bookmark commands need to know about the page on screen, read when the
// palette opens. Positions index the page's favorite within its list (kNoFavoritePosition when it
// is not there); the counts are the list sizes. The commands are titled and filtered from this.
struct BookmarkCommandState {
    static constexpr std::size_t kNoFavoritePosition = static_cast<std::size_t>(-1);

    std::string space_name;
    bool page_bookmarkable = false;
    std::size_t global_position = kNoFavoritePosition;
    std::size_t global_count = 0;
    std::size_t space_position = kNoFavoritePosition;
    std::size_t space_count = 0;

    [[nodiscard]] bool global_favorite() const noexcept {
        return global_position != kNoFavoritePosition;
    }
    [[nodiscard]] bool space_favorite() const noexcept {
        return space_position != kNoFavoritePosition;
    }
};

// The palette offers assignment for a routable page and removal for its matching rule.
struct RoutingCommandState {
    std::string space_name;
    std::string matched_pattern;
};

// Where a new selected tab goes in its space: at the end, or right after the current tab's group.
enum class TabPlacement {
    kEnd,
    kAfterActive,
};

// The size a new window opens at.
inline constexpr int kChromeWindowWidth = 1440;
inline constexpr int kChromeWindowHeight = 900;

class BrowserWindow : public CefClient,
                      public CefDisplayHandler,
                      public CefDownloadHandler,
                      public CloseCardHost,
                      public PageDialogHost,
                      public CefAudioHandler,
                      public CefFindHandler,
                      public CefFocusHandler,
                      public CefJSDialogHandler,
                      public CefKeyboardHandler,
                      public CefLifeSpanHandler,
                      public CefLoadHandler,
                      public CefRequestHandler,
                      public CefResourceRequestHandler,
                      public CefContextMenuHandler,
                      public CefWindowDelegate,
                      public CefBrowserViewDelegate,
                      public BrowserChromeHost,
                      public ActiveTabProvider,
                      public SearchPaletteHost,
                      public CommandPaletteHost,
                      public SpaceRenameOverlayHost,
                      public PeekOverlayHost,
                      public FindBarOverlayHost,
                      public PermissionCardHost,
                      public CefPermissionHandler,
                      public CheatsheetOverlayHost,
                      public DownloadsCardHost,
                      public WelcomeFlowHost,
                      public LocalPageDelegate,
                      public NavigationObserver {
  public:
    // |persist_session| stays false for the smoke run (a deterministic fixed
    // page, never reading or overwriting the real session file) and the
    // headless test seam (tests pin the fresh-install shape).
    // |background_bounds| (--island-dev-display) opens the window there without activating it.
    static CefRefPtr<BrowserWindow> Create(std::string initial_url, bool persist_session = true,
                                           std::optional<CefRect> background_bounds = std::nullopt);
    // Test seam: constructs the window headless — no CefWindow, no chrome, no
    // CefBrowserView — so command dispatch, space/tab bookkeeping, and the
    // fallbacks below are exercisable without a CEF runtime. Production entry
    // points remain Create/OnWindowCreated; every command must behave the same
    // in both shapes.
    static CefRefPtr<BrowserWindow> CreateHeadlessForTest(std::string initial_url);

    void ExecuteCommand(BrowserCommand command);
    // Direct-index switching and space bookkeeping take explicit methods
    // instead of enum commands so the argument-carrying paths stay
    // unit-testable. All return false and change nothing when the index is out
    // of range.
    [[nodiscard]] bool SelectActiveSpaceTabIndex(std::size_t index);
    [[nodiscard]] bool SelectSpaceIndex(std::size_t index);
    // Closes the tab at |index| in the active space. Closing the last tab of a
    // space closes that space; closing the last remaining space recreates a
    // single fresh default space.
    [[nodiscard]] bool CloseActiveSpaceTabIndex(std::size_t index);
    // Renames the space at |space_index|; an empty name is rejected.
    [[nodiscard]] bool RenameSpace(std::size_t space_index, std::string name);
    bool ResetSpaceWebData(std::size_t space_index);
    // Signs a space out after asking about work that would be lost. False when it failed.
    bool SignOutSpace(SpaceId id);
    [[nodiscard]] std::vector<TabId> TabsLostBySigningOut(SpaceId id);
    [[nodiscard]] std::uint64_t DownloadSpace(CefRefPtr<CefBrowser> browser);
    [[nodiscard]] bool SetSpaceIcon(std::size_t space_index, std::string icon_id);
    // Moves the space at |from_index| to |to_index|; the active space follows.
    [[nodiscard]] bool MoveSpace(std::size_t from_index, std::size_t to_index);

    // U6 split view. Both tabs must live in the active space (tabs from other
    // spaces are rejected, never silently pulled in) and must be distinct;
    // a successful call replaces any previous pairing. UnsplitActiveSpace
    // clears the pairing; both reattach the chrome.
    [[nodiscard]] bool SplitTabs(TabId first, TabId second);
    [[nodiscard]] bool UnsplitActiveSpace();
    // Nudges the split divider; the ratio clamps to
    // [BrowserChrome::SplitRatioMin, SplitRatioMax]. False while closing.
    [[nodiscard]] bool SetSplitRatio(double ratio);
    [[nodiscard]] double split_ratio() const noexcept { return split_ratio_; }

    // Agent seams (src/agent tools). OpenNewTab appends a regular tab to the active
    // space and loads `text` resolved through ResolveAgentNavigation (blank
    // text opens the startup page). NavigateTab targets a tab of the active
    // space (std::nullopt = the active tab); a tab without a live browser
    // keeps the URL as its startup URL. Both return false when closing, for
    // an unknown tab, or for text that resolves to no allowed URL.
    [[nodiscard]] bool OpenNewTab(std::string_view text, bool route = true);
    // 0.10 relaunch (browser_window_relaunch.cc): a second launch hands its addresses here. Brings
    // the window to the front and opens each address in a new tab; a no-op while closing.
    void HandleRelaunch(const std::vector<std::string>& urls);
    // The MCP browser_open_tab path. During research it inserts the page below the Plan tab,
    // labels it with the running branch and remembers which plan node opened it.
    [[nodiscard]] bool OpenAgentTab(std::string_view text);
    // Sites the agent may act on without asking. Normalized (see NormalizeTrustedSites) and saved
    // with the prefs; adding a site twice or removing an unknown one changes nothing.
    void AddTrustedSite(std::string host);
    void RemoveTrustedSite(std::string_view host);
    [[nodiscard]] const std::vector<std::string>& trusted_sites() const {
        return prefs_.agent_trusted_sites;
    }
    // Agent confirmations: the card the person answers before a consequential page action. The
    // window keeps each request until it is answered, times out after 120 s or the window closes,
    // and calls `done` exactly once. The card lives in the window, not the panel, so it survives
    // closing and reopening the panel; showing one opens the panel.
    void ShowConfirmation(agent::ConfirmationRequest request,
                          std::function<void(agent::ConfirmationAnswer)> done);
    // Answers a pending confirmation (unknown ids are ignored). "Trust this site" saves the host
    // when the card offered it; a trust or task answer to a card that did not offer them is
    // treated as a cancel.
    void AnswerConfirmation(std::string_view id, agent::ConfirmationAnswer answer);
    // Shorter than the HTTP handler budget, so an external caller always gets the card's own
    // timeout message rather than a 504.
    static constexpr std::chrono::seconds kConfirmationTimeout{120};
    // How long Chromium lets a click, the agent's too, authorize what follows it.
    static constexpr std::chrono::seconds kUserActivationLifetime{5};
    [[nodiscard]] bool HasPendingConfirmation() const { return !pending_confirmations_.empty(); }
    // Moves the confirmation clock forward and fires the timeouts that came due.
    void AdvanceConfirmationClockForTest(std::chrono::seconds elapsed);

    // Agent tools (window_agent_host.cc). In ordinary chat the agent works with the window the
    // person sees: indices and calls without an index refer to the active space and tab. While a
    // research runs, the agent works in the Plan's space: indices refer to that space, and a call
    // without an index acts on the agent's own most recent page (never the person's tab).
    enum class AgentTabError { kNone, kNoAgentPage, kAgentPageClosed, kNoSuchTab };
    struct AgentTabRef {
        std::size_t space = 0;
        std::size_t tab = 0;
    };
    struct AgentTabLookup {
        std::optional<AgentTabRef> tab;
        AgentTabError error = AgentTabError::kNone;
        // True when the lookup resolved inside a running research's Plan space (the agent's pages).
        bool research = false;
    };
    [[nodiscard]] std::size_t AgentSpaceIndex() const;
    // The number of the Research whose read-only rule is on, or 0 (AgentBrowserHost::ResearchRun).
    [[nodiscard]] std::uint64_t ResearchReadOnlyRun() const {
        return research_read_only_ ? research_runs_ : 0;
    }
    // Says in the agent panel what that rule refused.
    void NoteResearchRefusal(const std::string& message);
    // The agent is about to send input or a user gesture to this browser.
    void NoteAgentInput(int browser) {
        person_downloads_.AgentInput(browser, std::chrono::steady_clock::now());
    }
    [[nodiscard]] AgentTabLookup ResolveAgentTab(std::optional<std::size_t> index) const;
    // Island-owned tab documents are never agent targets. Refusal happens before navigation or a
    // DevTools call, so Settings cannot receive an agent-generated bridge message.
    [[nodiscard]] bool IsAgentPrivilegedTab(std::optional<std::size_t> index) const;
    [[nodiscard]] CefRefPtr<CefBrowser> AgentBrowser(AgentTabRef ref) const;
    [[nodiscard]] bool NavigateAgentTab(std::optional<std::size_t> index, std::string_view text);
    // Activating brings the agent's page to the front, switching the person to its space.
    [[nodiscard]] bool ActivateAgentTab(std::size_t index);
    // Closing is allowed only in the space on screen: the person's view is never changed to close.
    [[nodiscard]] bool CloseAgentTab(std::size_t index);
    [[nodiscard]] bool SetAgentTabPinned(std::size_t index, bool pinned);
    // Refuses (false) to navigate the Plan tab: it is Island's own page, not a web page.
    [[nodiscard]] bool NavigateTab(std::optional<std::size_t> index, std::string_view text);
    // The URL NavigateTab would load for `text`, or nullopt when it resolves to no allowed one.
    [[nodiscard]] std::optional<std::string> ResolveNavigationTarget(std::string_view text) const;
    // True when the tab of the active space (nullopt = the active tab) is the research Plan tab.
    [[nodiscard]] bool IsPlanTabIndex(std::optional<std::size_t> index) const;
    // The session as SaveSession would write it.
    [[nodiscard]] SessionState BuildSessionState() const;
    // Restores an already-loaded session through the production filtering path.
    // Tests use this to cover legacy internal-page entries without touching HOME.
    [[nodiscard]] bool RestoreSessionStateForTest(const SessionState& state);
    // The live CefBrowser of a tab of the active space, or nullptr.
    [[nodiscard]] CefRefPtr<CefBrowser> BrowserForTab(std::optional<std::size_t> index) const;
    // kNewSpace plus an optional name. `opened_by_agent` marks the space's start tab, which the
    // agent creates through NewSpace (see Tab::opened_by_agent).
    [[nodiscard]] bool CreateSpace(std::string_view name, bool opened_by_agent = false);
    // Pins/unpins a tab of the active space (Arc-style pinned group).
    [[nodiscard]] bool SetActiveSpaceTabPinned(std::size_t index, bool pinned);
    [[nodiscard]] const std::vector<Space>& spaces() const noexcept { return spaces_; }
    // Test seam: headless tests have no CefParseURL, so they inject the
    // address validation the agent seams use.
    void SetAddressValidatorForTest(AddressValidator validator) {
        address_validator_ = std::move(validator);
    }
    // Replaces the bookmark library the way the constructor loads it: its space IDs are reserved
    // before any space can be created.
    void ReplaceBookmarkLibraryForTest(BookmarkStore library);
    // Starts a favicon download for |tab| as OnFaviconURLChange does, then delivers |image|.
    void CompleteFaviconDownloadForTest(TabId tab, const std::string& icon_url,
                                        CefRefPtr<CefImage> image);

    // What the address bar does with typed text: a search on the configured
    // engine when it is not a URL (address_input.h), else the validator's
    // verdict on the URL (an https:// prefix is added to bare hosts).
    [[nodiscard]] ValidatedAddress ResolveAddressInput(std::string_view text) const;
    [[nodiscard]] const SearchEngine& search_engine() const noexcept {
        return SearchEngineForKey(prefs_.search_engine);
    }
    [[nodiscard]] std::string_view start_mode() const noexcept {
        return NormalizeStartMode(prefs_.start_mode);
    }
    // The data: URL of Island's own start page, which a tab with no startup
    // URL loads. Computed on first use (it needs CEF's base64 encoder).
    [[nodiscard]] const std::string& StartPageUrl() const;
    // As if the person agreed to quit and the close now waits for a page's dialog.
    void SetCloseWaitingForDialogForTest() {
        close_waits_for_dialogs_ = true;
        awaiting_blank_ids_.insert(1);
    }
    void SetStartPageUrlForTest(std::string url) { start_page_url_ = std::move(url); }
    // Settings is an ordinary tab whose bridge accepts only this exact generated document.
    // It is deliberately excluded from session restore.
    [[nodiscard]] const std::string& SettingsPageUrl() const;
    [[nodiscard]] bool IsSettingsPageUrl(std::string_view url) const;
    void SetSettingsPageUrlForTest(std::string url) { settings_page_url_ = std::move(url); }
    // The state the start page renders, exposed for tests.
    [[nodiscard]] std::string StartPageStateJson() const;
    // Applies one start page message ({search}, {ask_agent}, {research}, {set_start_mode},
    // {open_tile}, {ready}) coming from the tab `source` (nullptr in tests: the active tab).
    void HandleStartPageMessage(const json::Value& message, CefRefPtr<CefBrowser> source = nullptr);
    // Reloads the speed-dial tiles from the most visited history (the page's {ready}
    // message asks for it). The query runs on the history worker; the answer lands on the UI
    // thread in ApplyStartTiles, which re-renders the start pages.
    void RefreshStartTiles();
    void ApplyStartTiles(std::vector<HistoryResult> most_visited);
    // Test seam: installs the tiles a refresh would have produced.
    void SetStartTilesForTest(std::vector<StartTile> tiles) { start_tiles_ = std::move(tiles); }

    // --- Research mode (the start page's third mode) -------------------------
    // The start page shows this and drives it: it is also what a second start
    // page tab sees. `seq` changes with every transition so a page can tell a
    // fresh result from one the user already dismissed.
    struct ResearchStatus {
        std::uint64_t seq = 0;
        // idle | running | done | cancelled | failed | not_installed
        std::string state = "idle";
        std::string message;
        std::string question;
        std::string report_id;
        std::string report_title;
    };
    enum class ResearchStart : std::uint8_t {
        kStarted,
        kBusy,          // research cannot be queued now (the window is closing)
        kQueued,        // another agent task is live; the research starts when it finishes
        kNotInstalled,  // the selected agent is not on PATH (status carries the message)
        kFailed,        // the agent refused or could not be launched
    };
    struct ResearchStartResult {
        ResearchStart code = ResearchStart::kFailed;
        std::string message;
    };
    // Sends the research prompt (research_prompt.h) to the configured agent
    // through the panel's session and opens the panel. The agent creates the
    // research space and its tabs with the island-browser tools; the final
    // report is opened in a Report tab by FinishResearch.
    ResearchStartResult StartResearch(std::string_view question);
    // Stops the running task (the agent is asked to cancel; the outcome arrives
    // as a normal turn end).
    void CancelResearch();
    // Reads how the research turn ended and publishes it: a report becomes a
    // Reports entry plus a Report tab; a cancel or failure becomes the status.
    // Runs from a posted task after the session goes quiet; tests call it directly.
    void FinishResearch();
    void CompleteResearch(const ResearchOutcome& outcome);
    [[nodiscard]] bool research_running() const noexcept { return research_.has_value(); }
    [[nodiscard]] const ResearchStatus& research_status() const noexcept {
        return research_status_;
    }

    // --- Reports ----------------------------------------------------------------
    [[nodiscard]] const ReportState& reports() const noexcept { return reports_; }
    // Opens report `id` in a new tab, in the space named `space_name` when one
    // exists (the research space), else the active space. False for an unknown id.
    bool OpenReportTab(std::string_view id, std::string_view space_name = {});
    bool DeleteReport(std::string_view id);
    // The report page's fixed data: URL, and the URL of one report (the fixed
    // URL plus "#<id>"). Computed on first use (it needs CEF's base64 encoder).
    [[nodiscard]] const std::string& ReportPageUrl() const;
    [[nodiscard]] std::string ReportPageUrlFor(std::string_view id) const;
    // The report id a tab URL names, or std::nullopt for any other URL.
    [[nodiscard]] std::optional<std::string> ReportIdForUrl(std::string_view url) const;
    [[nodiscard]] std::string ReportPageStateJson(std::string_view id) const;
    // Applies one report page message for report `id` (taken from the tab's
    // URL, never from the message); `source` is the hosting tab (nullptr in tests).
    void HandleReportPageMessage(const json::Value& message, std::string_view id,
                                 CefRefPtr<CefBrowser> source = nullptr);
    // Test seams: where reports persist, and the report page URL (headless tests
    // cannot base64-encode).
    void SetReportsFileForTest(std::filesystem::path path);
    void SetReportPageUrlForTest(std::string url) { report_page_url_ = std::move(url); }
    // --- Plan tab (Plan mode, native-look spec 4.6) ----------------------------
    // The Plan tab is a tab whose document is plan.html at the fixed plan URL. The window
    // holds the plan (the newest plan the research agent sent), the person's edits and the
    // view; plan.html shows them and sends its edits back as messages.
    // Applies one plan page message from the tab `source` (nullptr in tests).
    void HandlePlanPageMessage(const json::Value& message, CefRefPtr<CefBrowser> source = nullptr);
    // The state plan.html renders, exposed for tests.
    [[nodiscard]] std::string PlanStateJson() const;
    // Developer capture: opens a Plan tab that shows the sample plan waiting for approval.
    void OpenPlanFixtureTab(bool include_child_tabs = false);
    // Developer capture only (`agent_fixture:confirm`): a sample confirmation card in the panel.
    void ShowConfirmationFixtureForDev();
    // Pushes the provider name, activity and shortcut keycap to the sidebar's Agent entry.
    void RefreshAgentEntry();
    // Opens `count` agent pages, one UI task each, as an agent calling browser_open_tab in a row
    // does (developer capture `agent_pages:<count>[:<gap>]`). `gap_ms` 0 posts every task at once;
    // a positive gap delays each next page by that many milliseconds; kSerialAgentPages posts the
    // next page only after the previous task returned, as the serial stdio MCP bridge does.
    static constexpr int kSerialAgentPages = -1;
    void OpenAgentPagesInQuickSuccessionForDev(int count, int gap_ms = 0);
    void OpenAgentPageStepForDev(int index, int count, int gap_ms);
    // How many times the active tab's view was attached; tests assert one swap per action.
    [[nodiscard]] std::size_t AttachCountForTest() const noexcept { return attach_count_; }
    // View swaps actually made (attaches the gate let through) and whether one is waiting for an
    // attached view to reach the minimum browser age.
    [[nodiscard]] std::size_t ViewSwapCountForTest() const noexcept { return view_swap_count_; }
    [[nodiscard]] bool ViewSwapPendingForTest() const noexcept { return view_swap_pending_; }
    // Space-icon picker: shows counted before the palette guard, so headless tests see them.
    [[nodiscard]] std::size_t SpaceIconPickerShowsForTest() const noexcept {
        return space_icon_picker_shows_;
    }
    [[nodiscard]] bool SpaceIconPickerScheduledForTest() const noexcept {
        return space_icon_picker_scheduled_;
    }
    void RunScheduledSpaceIconPickerForTest() { RunScheduledSpaceIconPicker(); }
    // Space menu: opens are counted before the palette guard, so headless tests see them. Headless
    // windows have no palette, so a test sets the palette's mode flag to model a showing menu.
    [[nodiscard]] std::size_t SpaceMenuShowsForTest() const noexcept { return space_menu_shows_; }
    void SetDeleteSpaceConfirmationForTest(std::function<bool(std::string_view)> confirm) {
        delete_space_confirmation_for_test_ = std::move(confirm);
    }
    void SetSpaceMenuOpenForTest(bool open) { space_menu_open_ = open; }
    static CefRefPtr<BrowserWindow> CreatePersistingForTest(std::string initial_url,
                                                            std::filesystem::path session_path);
    void AdvanceSessionSaveClockForTest(std::chrono::milliseconds elapsed);
    [[nodiscard]] std::size_t SessionDirtyMarksForTest() const { return session_dirty_marks_; }
    // SaveSession calls made so far (counted before SessionStore::Save runs).
    [[nodiscard]] std::size_t SessionSaveRequestsForTest() const noexcept {
        return session_save_requests_;
    }
    // Fullscreen: the traffic-light inset the resolved tokens reserve, and the fullscreen flag
    // OnWindowFullscreenTransition sets (a test cannot enter real fullscreen headless).
    void SetFullscreenForTest(bool fullscreen) { fullscreen_ = fullscreen; }
    // A page of `tab` takes the screen, and gives it back. Public so headless tests can drive it.
    void EnterPageFullscreen(TabId tab);
    void EndPageFullscreen();
    [[nodiscard]] std::optional<TabId> page_fullscreen_tab() const noexcept {
        return page_fullscreen_.tab();
    }
    // Whether a page of `tab` may take the screen now: only the shown tab, with no agent card
    // waiting, and not just after the agent used the page (its clicks count as the person's).
    [[nodiscard]] bool MayEnterPageFullscreen(TabId tab) const;
    void NoteAgentPageCall(TabId tab);
    void RefusePageFullscreen(CefRefPtr<CefBrowser> browser);
    // Escape was pressed while no page was full screen: its request may still be on the way.
    void NoteEarlyEscape();
    // Escape as a shortcut: leaves page full screen first, else it is Stop loading.
    void RunEscapeShortcut();
    // An Escape pressed now belongs to page full screen and nothing above it.
    [[nodiscard]] bool EscapeLeavesPageFullscreen() const;
    // The page on screen waits for an answer and nothing of Island's has the keyboard.
    [[nodiscard]] bool EscapeAnswersPageDialog();
    // A key with Cmd or Ctrl goes to the menu before the page.
    [[nodiscard]] bool ShortcutsSkipPage();
    void OnPageWindowTransition(bool window_fullscreen);
    [[nodiscard]] bool find_bar_open() const noexcept { return find_model_.open(); }
    // Null without a window. macOS: the window's content view.
    [[nodiscard]] void* WindowViewHandle() const;
    [[nodiscard]] int TitlebarBandDipForTest() const {
        return ResolvedTokens(ResolvedChromeTheme()).titlebar_band_dip;
    }
    // Headless windows have no CEF task queue: scheduling records the task without posting it.
    void DisableUiTaskPostingForTest() { ui_tasks_enabled_for_test_ = false; }
    void SetStartSurfaceForTest(bool start) { SetStartSurface(start); }
    // The delayed close of a sidebar opened for an edit; headless windows post no timer.
    void FinishTransientSidebarCollapseForTest() { FinishTransientSidebarCollapse(); }
    // Real-gate seams: headless tests identify the tab represented by the content slot and drive
    // the same creation-age, generation and fallback callbacks production uses.
    void SetViewSwapTimeForTest(std::chrono::milliseconds since_epoch);
    void AdvanceViewSwapTimeForTest(std::chrono::milliseconds elapsed);
    void SetAttachedViewForSwapTest(TabId tab);
    void SetAttachedViewsForSwapTest(std::vector<TabId> tabs);
    void SetAttachedInternalPageForSwapTest(LocalPageKind kind);
    void ToggleInternalPageForSwapTest(LocalPageKind kind);
    void BrowserCreatedForViewSwapTest(TabId tab);
    [[nodiscard]] std::uint64_t AttachedViewGenerationForTest() const noexcept {
        return displayed_tabs_.attachment_generation();
    }
    void RecheckPendingViewSwapForTest(std::uint64_t generation);
    void RunUncreatedViewFallbackForTest(std::uint64_t generation);
    // Leaves the active Space in the valid no-selection shape used by favorite-only lifecycle
    // tests. Production closes the containing space instead of exposing this intermediate state.
    void ClearActiveSpaceTabsForTest();
    [[nodiscard]] std::size_t BrowserViewSizeChangeCountForDev() const noexcept;
    [[nodiscard]] std::size_t ChromeRelayoutCountForDev() const noexcept;
    // Test seams: the plan page URL, the agent send path (research and plan turns go through
    // it instead of the agent session), and the plan shown without an agent turn.
    [[nodiscard]] std::uint64_t HistoryRequestForTest() const noexcept { return history_request_; }
    void SetPlanPageUrlForTest(std::string url) { plan_page_url_ = std::move(url); }
    // Makes a tab the agent's most recent page, as if the agent had opened it.
    void TargetAgentPageForTest(std::size_t space, std::size_t tab) {
        agent_tab_id_ = spaces_[space].tabs()[tab].id();
    }
    // Replaces the UI-thread post that independent project runs use.
    void SetProjectDispatcherForTest(agent::AgentSession::Dispatcher dispatch) {
        project_dispatch_for_test_ = std::move(dispatch);
    }
    void SetAgentCommandsPathForTest(std::filesystem::path path) {
        LoadAgentCommandsFrom(std::move(path));
    }
    [[nodiscard]] const std::vector<AgentCommand>& agent_commands() const noexcept {
        return agent_commands_;
    }
    void HandleAgentPageMessageForTest(const json::Value& message) {
        HandleAgentPageMessage(message);
    }
    void SetAgentSendForTest(std::function<bool(std::string)> send) {
        agent_send_for_test_ = std::move(send);
    }
    // Ends the turn of the task the window started last, as the session would (chat tasks).
    void FinishAgentTurnForTest(bool ok) { FinishInFlightTurn(ok); }
    // Makes the session count as busy (or idle) for the queue; unset follows the real session.
    void SetAgentBusyForTest(bool busy) { agent_busy_for_test_ = busy; }
    void CheckInFlightTurnForTest() { CheckInFlightTurn(); }
    bool SubmitAgentPromptForTest(std::string text) {
        return SubmitAgentPrompt(std::move(text), /*include_context=*/false);
    }
    [[nodiscard]] const agent::AgentTaskQueue& agent_queue() const noexcept { return agent_queue_; }
    // The queue task whose turn is running or waiting for the person; empty when there is none,
    // and while a task still waits for an outside turn to end.
    [[nodiscard]] std::string RunningPanelTaskId() const;
    // How the panel's own agent reaches the endpoint, and what Settings offers to copy for other
    // clients. Only the first carries the panel token.
    [[nodiscard]] static agent::AcpMcpServer PanelMcpServer(const agent::AgentEndpoint& endpoint,
                                                            std::string bridge_command);
    [[nodiscard]] static std::string McpClientConfigJson(const agent::AgentEndpoint& endpoint);
    // "Ask the agent from context": the page chip above the composer, optionally carrying the
    // text that was selected. Cleared by the chip's ✕, a send, a new chat, a tab change or closing
    // the panel.
    struct AgentContextChip {
        std::string title;
        std::string url;
        std::string selection;

        bool operator==(const AgentContextChip&) const = default;
    };
    [[nodiscard]] const std::optional<AgentContextChip>& agent_context_chip() const noexcept {
        return context_chip_;
    }
    // Queues an ask task with `context` (agent_context.h; empty for none). False when the agent
    // could not take it.
    bool AskAgent(std::string prompt, std::string context);
    // A palette command by id (the palette view routes its selection here).
    void RunPaletteCommand(std::string_view id);
    // One of the context menu's agent items (offsets from agent_context.h) for the tab at
    // `browser`'s page, `selection` and `link`. False when the item is not an agent item.
    bool RunAgentMenuCommand(int offset, const AgentContextChip& page, std::string_view link);
    // Dev capture (`agent_fixture:queue`): one running and two queued tasks, nothing sent.
    void ShowQueueFixtureForDev();
    // Dev capture (`agent_fixture:quote`): the panel with a page chip and a selection quote.
    void ShowQuoteFixtureForDev();
    // Dev capture (`agent_fixture:collect`): the Collect sheet open over the panel.
    void ShowCollectFixtureForDev();
    // Dev capture (`agent_fixture:commands`, `agent_fixture:command_form`): the "/" list, or the
    // save form, open in the panel.
    void ShowCommandsFixtureForDev(bool form);
    // Dev capture (`agent_fixture:thread`): a sample transcript (a user message, three tool rows,
    // a Markdown reply) and one queued message, nothing sent.
    void ShowThreadFixtureForDev();
    // Dev capture (`agent_fixture:article`): one finished question about the open tab, with a
    // sample answer about tides. It is the agent panel picture in the README.
    void ShowArticleFixtureForDev();
    // Dev capture (`report_fixture:collection`): a collection Report tab with its Export menu open.
    void ShowCollectionReportFixtureForDev();
    // Queues a collection of the web tabs the sheet showed, for `what` (blank or no web tab:
    // refused). A choice is taken only when the active space still holds its URL, at its index or,
    // if the tabs moved, at another index; a closed or changed tab is left out. False when the
    // agent could not take it.
    bool CollectFromTabs(std::string_view what, const std::vector<CollectChoice>& choices);
    // Stores `markdown` as a collection report and opens its Report tab. False when it is blank.
    bool CompleteCollect(std::string_view question, std::string_view markdown);
    // Test seam: CSV and JSON exports are written to `path` instead of through the save dialog.
    void SetExportPathForTest(std::filesystem::path path) {
        export_path_for_test_ = std::move(path);
    }
    // The command palette's command list (the window's own commands). The bookmark rows come
    // from `bookmarks` in the "Bookmarks" group; the page-changing ones are left out unless the
    // page on screen can be bookmarked, and the reorder rows only for a page that is a favorite.
    [[nodiscard]] static std::vector<PaletteCommandEntry> PaletteCommands(
        const BookmarkCommandState& bookmarks = {}, const RoutingCommandState& routing = {});
    void SetPlanCloseConfirmationForTest(
        std::function<bool(std::string_view, std::string_view, std::string_view)> confirm) {
        plan_close_confirmation_for_test_ = std::move(confirm);
    }
    void SetPlanEntriesForTest(std::vector<agent::AcpPlanEntry> entries) {
        plan_entries_ = std::move(entries);
    }
    // Test seam: a palette bookmark selection through the same path as Enter in the palette.
    void OpenPaletteBookmarkForTest(const PaletteBookmarkEntry& bookmark) {
        OpenBookmark(bookmark);
    }
    bool SetTabAddressForTest(std::size_t space, std::size_t tab, std::string url) {
        if (space >= spaces_.size() || tab >= spaces_[space].tab_count()) {
            return false;
        }
        spaces_[space].tabs()[tab].navigation_state().SetAddress(std::move(url));
        return true;
    }
    // The navigation state of the shown tab: the displayed favorite's, else the selected tab's.
    [[nodiscard]] NavigationState* DisplayedNavigationForTest() {
        Tab* tab = ShownTab();
        return tab != nullptr ? &tab->navigation_state() : nullptr;
    }
    // The tab FocusBrowserView() hands keyboard focus to: the displayed favorite's, else the
    // selected tab's (never the hidden selected tab behind a favorite).
    [[nodiscard]] std::optional<TabId> FocusTargetTabIdForTest() const noexcept {
        const Tab* tab = ShownTab();
        return tab != nullptr ? std::optional<TabId>(tab->id()) : std::nullopt;
    }
    // Marks a research task as running without sending anything, as if the
    // prompt had gone out after `turns_ended_before` turns.
    void SetResearchTaskForTest(std::string question, std::uint64_t turns_ended_before = 0) {
        research_ = ResearchTask{.question = question,
                                 .space_name = ResearchSpaceName(question),
                                 .turns_ended_before = turns_ended_before};
        research_status_.question = std::move(question);
        research_status_.state = "running";
    }

    // The ACP agent panel (Cmd/Ctrl+J): opens/closes the right-hand column,
    // creating the panel and its session on first use. No-op without chrome.
    void ToggleAgentPanel() override;
    void SetAgentPanelOpen(bool open);
    // The agent conversation covers the page. Only the person's own navigation ends it.
    void SetFullAgent(bool full);
    [[nodiscard]] bool full_agent() const noexcept { return full_agent_; }
    // True for a shown page that the expanded conversation hides.
    [[nodiscard]] bool PageBehindConversation(CefRefPtr<CefBrowser> browser) const;
    // While one of these lives, what gets shown is the agent's doing and the view stays expanded.
    class AgentActing {
      public:
        explicit AgentActing(BrowserWindow& window) : window_(window) { ++window_.agent_acting_; }
        ~AgentActing() { --window_.agent_acting_; }
        AgentActing(const AgentActing&) = delete;
        AgentActing& operator=(const AgentActing&) = delete;

      private:
        BrowserWindow& window_;
    };
    [[nodiscard]] bool agent_panel_open() const noexcept;
    // The agent the panel launches: ISLAND_AGENT_COMMAND when set, else the
    // selected provider's preset (or the custom command).
    [[nodiscard]] agent::ResolvedAgentCommand ResolvedAgent() const;
    [[nodiscard]] std::string ResolvedAgentCommand() const { return ResolvedAgent().command; }
    // The selected provider id (prefs `agent_provider`) and the custom
    // provider's command (prefs `agent_command`).
    [[nodiscard]] const std::string& agent_provider() const noexcept {
        return prefs_.agent_provider;
    }
    [[nodiscard]] const std::string& custom_agent_command() const noexcept {
        return prefs_.agent_command;
    }
    // Selects another provider and persists it. A running agent stops and
    // the panel starts a new chat with the new one; an idle session only
    // adopts it. False for an unknown id or while closing.
    bool SetAgentProvider(std::string_view id);
    // The agent session, once the panel or a message created it.
    [[nodiscard]] const agent::AgentSession* agent_session() const noexcept {
        return agent_session_.get();
    }
    // What the Native address field shows for the active tab (shield, Reader, agent dot).
    [[nodiscard]] const AddressIndicators& address_indicators() const noexcept {
        return address_indicators_;
    }
    // Counts one blocked request against `tab` (the resource handler resolves its browser id to
    // the tab first) and refreshes the indicators when it is the active tab.
    void RecordBlockedRequestForTab(TabId tab);
    // The state the agent panel renders, exposed for tests.
    [[nodiscard]] std::string AgentPanelStateJson() const;
    // Test seam: provider availability is searched in `dirs` instead of the
    // process PATH.
    void SetAgentSearchDirsForTest(std::vector<std::filesystem::path> dirs) {
        agent_search_dirs_for_test_ = std::move(dirs);
        provider_statuses_.reset();
    }
    void OnLocalPageMessage(LocalPageKind kind, const json::Value& message) override;
    void OnLocalPageBrowserCreated(LocalPageKind kind) override;

    // The All-tabs content-slot page. Toggling it hides it; selecting any tab hides it too.
    // No-op without chrome. Settings is an ordinary tab and uses OpenSettings instead.
    void ToggleTabOverview() override;
    void OpenSettings() override;
    // Shows the managed bookmark library. Repeated requests keep its one local page focused.
    void OpenBookmarksPage();
    // The History page (browser_window_history.cc).
    void OpenHistoryPage();
    [[nodiscard]] std::string HistoryStateJson() const;
    void HandleHistoryMessage(const json::Value& message);
    void ApplyHistoryList(std::uint64_t request, std::vector<HistoryResult> visits, bool more);
    [[nodiscard]] HistoryRecorder* HistoryForTest() const noexcept { return history_.get(); }
    // Opens Settings on one section (the Settings page names: appearance, shortcuts, ...).
    void OpenSettingsSection(std::string section);
    void OpenBlockerSettings() override;
    void ToggleInternalPage(LocalPageKind kind);
    [[nodiscard]] std::optional<LocalPageKind> internal_page() const noexcept {
        return internal_page_;
    }
    // The state the pages render, exposed for tests.
    [[nodiscard]] std::string SettingsStateJson() const;
    // Explicit headless seam for Settings behavior tests. Production messages must pass the
    // exact-document bridge in OnConsoleMessage; OnLocalPageMessage(kSettings) is intentionally
    // dead because Settings no longer owns a content-slot LocalPage.
    void HandleSettingsMessageForTest(const json::Value& message) {
        HandleSettingsMessage(message);
    }
    [[nodiscard]] bool HandleSettingsBridgeMessageForTest(std::string_view frame_url,
                                                          const json::Value& message) {
        return HandleSettingsBridgeMessage(frame_url, message);
    }
    void SetSettingsDocumentReadyForTest(TabId tab, bool ready);
    [[nodiscard]] std::optional<std::string> DeliverSettingsRenderStateForTest(TabId tab);
    [[nodiscard]] bool LocalPagesRenderScheduledForTest() const noexcept {
        return agent_panel_render_scheduled_;
    }
    [[nodiscard]] std::string TabOverviewStateJson() const;
    [[nodiscard]] std::string BookmarksStateJson() const;

    // All-tabs overview operations, addressed by space and tab position.
    // Each returns false for out-of-range positions or while closing.
    [[nodiscard]] bool ActivateTabAt(std::size_t space, std::size_t tab);
    [[nodiscard]] bool CloseTabAt(std::size_t space, std::size_t tab);
    [[nodiscard]] bool SetTabPinnedAt(std::size_t space, std::size_t tab, bool pinned);
    // Reorders within a space; the target is clamped into the tab's group
    // (pinned or regular) so the pinned tray stays contiguous.
    [[nodiscard]] bool MoveTabWithinSpace(std::size_t space, std::size_t from, std::size_t to);
    // Spaces keep separate browsing contexts, so moving a tab reopens its URL
    // in the target space and closes the original.
    [[nodiscard]] bool MoveTabToSpace(std::size_t from_space, std::size_t tab,
                                      std::size_t to_space);
    bool ResetKeyBinding(KeyAction action);
    // Reopens the most recently closed tab (URL) in the active space. False
    // when nothing was closed or the window is closing.
    [[nodiscard]] bool ReopenClosedTab();
    // Stop-loading availability for the macOS menu validation. The Escape
    // variant also needs no overlay (palettes, Settings, address editing).
    [[nodiscard]] bool CanStopLoading() const;
    [[nodiscard]] bool CanStopLoadingWithEscape() const;
    // False, with the card shown or the pages still being asked, while closing would lose work
    // the person has not agreed to lose. `question.proceed` then runs when nothing is at stake or
    // they agree.
    [[nodiscard]] bool MayClose(CloseQuestion question);
    // MayClose for quitting or restarting.
    [[nodiscard]] bool MayStopDownloads(bool restart, std::function<void()> proceed);
    // The person closes a tab: ask first when its page has unsaved changes.
    void AskThenCloseTab(TabId id);
    void OnUnsavedAnswer(int probe, bool unsaved);
    // Ends the wait for a probe's silent pages.
    void FinishUnsavedProbe(int probe);
    // Tests have no pages: keeps `answer` and returns true to stand for a live page.
    void SetUnsavedProbeForTest(
        std::function<bool(TabId, std::function<void(bool)> answer)> probe) {
        unsaved_probe_for_test_ = std::move(probe);
    }
    // True while `tab`'s page is being asked about unsaved changes.
    [[nodiscard]] bool BeingAskedToClose(TabId tab) const;
    [[nodiscard]] const CloseCardText& close_card_text() const noexcept { return close_card_text_; }
    // A press on the card. Answers in a posted task: answering hides the card that owns it.
    void OnCloseCardAnswered(bool close) override;
    void AnswerCloseCard(bool close);
    // Tests have no window: whether the card counts as shown.
    void SetCloseCardShownForTest(bool shown) { close_card_shown_for_test_ = shown; }
    void RefreshCloseQuestionForTest() { RefreshCloseQuestion(); }
    [[nodiscard]] int CloseCardFrontedForTest() const noexcept { return close_card_fronted_; }
    [[nodiscard]] bool close_card_asking() const noexcept { return question_.has_value(); }
    [[nodiscard]] DownloadGuard& download_guard() noexcept { return downloads_; }
    // Closed-tab stack depth, for tests.
    [[nodiscard]] std::size_t closed_tab_count() const noexcept { return closed_tab_urls_.size(); }
    // Test seam: copy-URL writes go to `writer` instead of the system
    // clipboard.
    using ClipboardWriter = std::function<bool(std::string_view)>;
    void SetClipboardWriterForTest(ClipboardWriter writer) {
        clipboard_writer_ = std::move(writer);
    }

    // The random source that decides whether a new space gets a rare icon (rare_space_icons.h).
    // None, the default, never gives one; the app sets a real one.
    using RareIconRoll = std::function<std::uint32_t()>;
    void SetRareIconRoll(RareIconRoll roll) { rare_icon_roll_ = std::move(roll); }

    // In-browser updates (Settings > Updates). CheckForUpdates starts a
    // GitHub Releases check unless ISLAND_DISABLE_UPDATES is set; the
    // automatic one runs ~10 s after a persisted (non-smoke) window opens, at
    // most once per 24 h. RestartToUpdate launches the verified update's
    // apply script and closes the window so it can run.
    bool CheckForUpdates();
    void RestartToUpdate();
    [[nodiscard]] const update::Updater& updater() const noexcept { return *updater_; }
    // Replaces the updater (the constructor installs the CefURLRequest one;
    // tests inject an install location and a fake fetcher).
    void ConfigureUpdater(update::Updater::Config config,
                          std::unique_ptr<update::UpdateFetcher> fetcher);

    // Runs one Settings import ("chrome", "firefox", "arc", ...) and returns
    // the notice the page shows.
    struct ArcImportCounts {
        std::size_t spaces_added = 0;
        std::size_t spaces_merged = 0;
        std::size_t tabs_added = 0;
        std::size_t tabs_skipped = 0;
        std::size_t bookmarks_added = 0;
        std::size_t favorites_added = 0;
        std::string error;
    };

    ArcImportCounts ImportArc(const ArcImport& imported);
    static std::string ArcImportStatusText(const ArcImportCounts& counts);
    void ChooseArcSidebarFile();
    using BackupPathChooser = std::function<std::optional<std::filesystem::path>()>;
    void SetBackupPathChooserForTest(BackupPathChooser chooser) {
        backup_path_chooser_for_test_ = std::move(chooser);
    }
    void SetRestorePathChooserForTest(BackupPathChooser chooser) {
        restore_path_chooser_for_test_ = std::move(chooser);
    }
    void SetArcFileChooserForTest(std::function<std::optional<std::filesystem::path>()> chooser) {
        arc_file_chooser_for_test_ = std::move(chooser);
    }

    [[nodiscard]] std::string ImportFromBrowser(std::string_view source_id);
    // Appends Arc-style spaces of pinned tabs (URLs validated); spaces with
    // no allowed URL are skipped. Returns the number of spaces added.
    std::size_t AddImportedSpaces(const std::vector<ImportedSpace>& imported,
                                  std::size_t* tab_count = nullptr);

    // Keyboard shortcuts: the keymap (defaults + prefs overrides) becomes the
    // window's accelerators. SetKeyBinding persists and re-applies at once;
    // std::nullopt unbinds.
    void RunKeyAction(KeyAction action);
    [[nodiscard]] const Keymap& keymap() const noexcept { return keymap_; }
    bool SetKeyBinding(KeyAction action, std::optional<KeyBinding> binding);
    void ResetKeymap();

    // Welcome flow (first-run import + appearance). ShowWelcomeFlow is a
    // no-op without a window, like the palette seams.
    // The optional cleanup of old tabs (see tab_archive.h). SweepArchive runs with the sleep
    // tick; |now_ms| is Unix time.
    void SweepArchive(std::int64_t now_ms);
    [[nodiscard]] bool SetTabArchiveDays(int days);
    [[nodiscard]] bool RestoreArchivedTab(std::string_view entry);
    void ClearTabArchive();
    [[nodiscard]] const TabArchive& tab_archive() const noexcept { return tab_archive_; }
    void SetTabArchiveFileForTest(std::filesystem::path path);
    void HandleOverviewMessageForTest(const json::Value& message) {
        HandleOverviewMessage(message);
    }
    [[nodiscard]] std::string TabOverviewStateForTest() const { return TabOverviewStateJson(); }

    // Tab sleep (see tab_sleep_policy.h). SleepInactiveTabsNow probes every tab the policy
    // allows to sleep right now and closes the ones whose page says they are idle (no unsaved
    // input, no playing media); it returns how many probes started. The timed sweep runs the
    // same path for tabs idle past the Settings timeout.
    std::size_t SleepInactiveTabsNow();
    // Puts |id| to sleep unconditionally (exclusions are the caller's job): the model keeps
    // its URL, title and favicon, the browser and view are released. False when it cannot.
    bool SleepTab(TabId id, double scroll_x = 0.0, double scroll_y = 0.0);
    // A tab became audible: its row shows it until the rounds stop finding a playing element.
    void OnTabAudible(TabId id);
    // Mutes a tab until it is closed or unmuted. The choice is never saved.
    void SetTabMuted(TabId id, bool muted);
    // Every other tab that is making a sound now, in all spaces.
    void MuteOtherTabs();
    // One round of asking the audible tabs whether anything still plays (posted; tests call it).
    void RunSoundRound();
    // What a frame of the tab's current page answered.
    void OnSoundAnswer(TabId id, bool playing);
    // What the check after a tab became audible found: whether an audio or video element is
    // playing, or nothing when the page did not answer.
    void FinishSoundCheck(TabId id, std::optional<bool> element_playing);
    [[nodiscard]] std::size_t sleeping_tab_count() const;
    [[nodiscard]] int tab_sleep_minutes() const noexcept { return prefs_.tab_sleep_minutes; }
    bool SetTabSleepMinutes(int minutes);

    // Peek (Little Arc): a floating card with its own browser over the current page.
    // OpenPeek validates |url| like any address and replaces an open peek's page.
    bool OpenPeek(std::string_view url);
    void ClosePeek();
    // A page's foreground link open (see link_open_policy.h) as a tab of the active space, placed
    // after the current tab's group and selected. `url` is validated like any address; false
    // when closing or when it is not an allowed web URL.
    bool OpenLinkTab(std::string_view url);
    bool OpenInRoutedSpace(std::string_view url);
    bool AlwaysOpenHostInActiveSpace(std::string_view url);
    bool StopRoutingHost(std::string_view host);
    bool RunRoutingMenuCommand(int offset, std::string_view url);
    void RouteCurrentSite();
    [[nodiscard]] std::string CurrentRouteMenuTitle() const;
    [[nodiscard]] bool peek_open() const noexcept { return peek_ != nullptr && peek_->open(); }
    // The ⌘/ shortcut cheatsheet. While it is open it owns Escape, ahead of a peek and of
    // stop-loading.
    [[nodiscard]] bool cheatsheet_open() const noexcept {
        return cheatsheet_ != nullptr && cheatsheet_->visible();
    }
    [[nodiscard]] const PeekOverlay* peek() const noexcept { return peek_.get(); }

    void ShowWelcomeFlow();
    // False while closing; a real change persists prefs and re-applies theme.
    bool SetThemePreference(ThemePreference preference);
    [[nodiscard]] ThemePreference theme_preference() const noexcept { return prefs_.theme; }

    // Observation seams for tests and palette snapshots. FindSpace returns
    // nullptr for unknown ids; ids are never derived from vector position.
    [[nodiscard]] std::size_t space_count() const noexcept { return spaces_.size(); }
    [[nodiscard]] std::size_t active_space_index() const noexcept { return active_space_index_; }
    [[nodiscard]] SpaceId active_space_id() const noexcept { return active_space().id(); }
    [[nodiscard]] TabId active_tab_id() const noexcept { return active_space().active_tab_id(); }
    [[nodiscard]] const Space* FindSpace(SpaceId id) const noexcept;
    void SetNavigationObserver(NavigationObserver* observer);
    void SetChromeObserver(ChromeObserver* observer);
    [[nodiscard]] const NavigationSnapshot& navigation_snapshot() const noexcept;
    [[nodiscard]] const AddressBarSnapshot& address_bar_snapshot() const noexcept {
        return address_bar_model_.snapshot();
    }
    [[nodiscard]] const ChromeSnapshot& chrome_snapshot() const noexcept;
    [[nodiscard]] ChromeViewTreeNode chrome_view_tree_snapshot() const;
    // Favorites (0.9). A scope is std::nullopt for the global strip or a space's SpaceId value.
    // Every bookmark mutation runs through one helper: a failure is kept as the sidebar status
    // with its retry, and a success clears it.
    BookmarkResult AddFavoriteByUrl(FavoriteScope scope, std::string_view title,
                                    std::string_view url);
    BookmarkResult RemoveFavorite(FavoriteScope scope, std::uint64_t bookmark_id);
    // Toggle the active web page in the global or active-space favorite list.
    // These small public seams are also the keyboard-shortcut targets.
    BookmarkResult ToggleGlobalFavoriteForCurrentPage();
    BookmarkResult ToggleSpaceFavoriteForCurrentPage();
    // The palette's bookmark state, read when the palette opens: the page on screen and its
    // favorite positions. One row per library bookmark, in folder order, with its favorite scopes
    // joined as one label.
    [[nodiscard]] BookmarkCommandState CurrentBookmarkCommandState() const;
    [[nodiscard]] std::vector<PaletteBookmarkEntry> PaletteBookmarkEntries() const;
    // Runs the last failed bookmark mutation again. With no retryable failure it returns an error.
    BookmarkResult RetryLastBookmarkMutation();
    void DismissBookmarkStatus();
    // Shows the favorite's virtual tab in the focused content slot. The selected ordinary tab is
    // unchanged and returns when the virtual tab closes. False when the favorite is not in that
    // list, or it is a scoped list of a space that is not the active one (global favorites are
    // reachable from any space).
    bool ActivateFavorite(FavoriteScope scope, std::uint64_t bookmark_id);
    // Developer capture (`favorite:global:<i>` / `favorite:space:<i>`): activates the i-th favorite
    // of the sidebar's global strip or the active space's list, as a click on its row would.
    bool ActivateFavoriteForDev(bool global, std::size_t index);
    // Developer capture (`focus:global_favorite:<i>`): keyboard focus to a global strip icon.
    bool FocusGlobalFavoriteForDev(std::size_t index);
    // Developer capture (`focus:new_tab`): keyboard focus to the drawn New tab control.
    bool FocusNewTabForDev();
    // Dev captures: put `text` in the address field as if typed; describe the field.
    void TypeAddressForDev(const std::string& text);
    [[nodiscard]] std::string AddressStateForDev() const;
    // Closes the displayed virtual tab: its record returns to the favorite URL and the content slot
    // shows the selected ordinary tab again. Does nothing when no favorite is displayed.
    void CloseFavoriteTab();
    [[nodiscard]] std::optional<FavoriteTabKey> displayed_favorite() const noexcept {
        return displayed_tabs_.favorite();
    }
    // The tab the person sees and that page commands, the address field and the agent target: the
    // displayed favorite's virtual tab, else the selected ordinary tab. Empty without a tab.
    [[nodiscard]] std::optional<TabId> shown_tab_id() const noexcept;
    // The tabs the content slot shows: the single shown tab, or the split pair. While a favorite
    // covers one split pane, the favorite takes that pane and the other pane keeps its tab.
    using ShownPanes = DisplayedPanes;
    [[nodiscard]] std::optional<ShownPanes> ShownPanesForTest() const {
        return displayed_tabs_.panes();
    }
    [[nodiscard]] std::vector<TabSleepInput> SleepInputsForTest() const {
        return CollectSleepInputs();
    }
    [[nodiscard]] const TabSleepPolicy& sleep_policy_for_test() const noexcept {
        return sleep_policy_;
    }
    // The sleep sweep's choice at |now|, without closing anything.
    [[nodiscard]] std::vector<TabId> ExpiredSleepTabs(TabSleepPolicy::Clock::time_point now);
    // The URL a tab recreates from (ordinary or virtual). Empty when the tab is unknown.
    [[nodiscard]] std::optional<std::string> TabStartupUrlForTest(TabId id) const;
    // Agent ownership: only an ordinary tab the agent opened belongs to the agent. A favorite's
    // virtual tab is the person's, whether it is shown or hidden.
    [[nodiscard]] bool AgentOwnsTab(TabId id) const;
    // Deletes a bookmark everywhere it is referenced (folder and every favorite list). Its
    // favorites' virtual tabs go with it, and a displayed one returns the slot to its ordinary tab.
    BookmarkResult DeleteBookmark(std::uint64_t bookmark_id);
    // Peek of a favorite: the bookmark's URL, when the favorite is listed here (the global strip or
    // the active space's list). Peek never touches the favorite's virtual tab.
    [[nodiscard]] std::optional<std::string> FavoritePeekUrl(FavoriteScope scope,
                                                             std::uint64_t bookmark_id) const;
    bool PeekFavorite(FavoriteScope scope, std::uint64_t bookmark_id);
    [[nodiscard]] const FavoriteTabRecord* FavoriteTabRecordFor(const FavoriteTabKey& key) const {
        return favorite_tabs_.Find(key);
    }
    // The sidebar collection for the current state: global favorites, the active space's
    // favorites, its tab rows and the bookmark status. Built on demand; UpdateChromeCollections
    // pushes it to the chrome.
    [[nodiscard]] SidebarCollectionSnapshot BuildSidebarCollection() const;
    [[nodiscard]] const BookmarkStore& bookmarks() const noexcept { return bookmarks_; }

    void RequestClose();
    // Opens the Cmd/Ctrl+K search palette, creating it on first use. Public so the
    // macOS main menu can reach it: CefWindow::SetAccelerator never dispatches on
    // macOS, where NSMenu key equivalents own the command keys.
    void ShowSearchPalette();
    // Opens the Cmd/Ctrl+Shift+K command palette (tabs, spaces, go-to-URL),
    // creating it on first use. The Phase 3 design fixes Cmd/Ctrl+K on the
    // command palette; the later search palette keeps Cmd/Ctrl+Shift+K.
    void ShowCommandPalette();
    // Opens a pasted list of addresses, in one tab each; more than five asks first.
    void RequestOpenAddressList(const std::vector<std::string>& urls);
    void OpenAddressList(const std::vector<std::string>& urls);
    // Developer capture only (`palette_query:<text>`): opens the palette and types `query` into it.
    void ShowCommandPaletteWithQueryForDev(std::string_view query);
    // Reopens the palette listing only the space icons (and None) for the active space.
    void ShowSpaceIconPicker();
    // Queues ShowSpaceIconPicker on the next UI task. The palette's own submit runs inside its
    // key/button dispatch and has just released its overlay, so the picker must not re-show
    // the palette there.
    void ScheduleSpaceIconPicker();
    void RunScheduledSpaceIconPicker();
    // Opens the rename overlay for the active space. Menu-driven on macOS (no
    // key equivalent); F2 is the cross-platform accelerator.
    void BeginSpaceRenaming();
    // Turns the active tab's sidebar row into a name field.
    void BeginTabRenaming();
    // Ends a rename whose tab was closed or is no longer the selected one, keeping what was typed.
    void EndStaleTabRename();
    // std::nullopt keeps the old name.
    void OnTabRenameFinished(std::optional<std::string> name, bool refocus_page) override;
    void OnTabRenameEdited(std::string_view text) override;
    [[nodiscard]] std::optional<TabId> renaming_tab_for_test() const noexcept {
        return renaming_tab_;
    }
    // Opens the active space's menu (space_menu.h) as a palette listing: rename, change icon,
    // colour presets, new space, delete space. Shown only while open, like the icon picker. A
    // click on the active space's segment reaches it through ShowSpaceMenu; the dev action
    // `space_menu` and the macOS dev selector reach it directly.
    void OpenSpaceMenu();
    // Runs a chosen menu row. Rename and icon hand the focus to their own overlay.
    void RunSpaceMenuCommand(const SpaceMenuCommand& command);
    // Queues RunSpaceMenuCommand on the next UI task: the palette's submit has just released its
    // overlay, and rename/icon must show theirs after it (same FIFO as ScheduleSpaceIconPicker).
    void ScheduleSpaceMenuCommand(SpaceMenuCommand command);
    // Find in page: opens the find bar on the active tab (or reselects its field when it is open),
    // optionally running `query` at once. Headless windows keep only the model, so tests and
    // dev actions can drive it.
    void FindInPage(std::string_view query = {});
    [[nodiscard]] const FindBarModel& find_bar_model() const noexcept { return find_model_; }
    // Reader view: toggles the active tab between the page and Island's reader document built
    // from it. Extraction needs the DevTools bridge (persisted windows); otherwise a no-op.
    void ToggleReaderMode();
    // Builds the reader document for `tab` from the extractor's JSON (or an error page when it
    // found no article) and loads it. Returns the data: URL, empty when the tab is gone or
    // closing. Public so tests can drive the page contract without DevTools.
    std::string ShowReaderDocument(TabId tab, std::string_view origin_url,
                                   std::optional<std::string> extraction_json,
                                   std::string_view error);
    [[nodiscard]] bool ReaderActive(TabId tab) const;
    // Moves the active space by |delta| positions (-1 left, +1 right); false
    // when the move would leave the space list.
    [[nodiscard]] bool MoveActiveSpace(int delta);
    // Cmd/Ctrl+B: flips the sidebar between the full 286 DIP rail and the 52 DIP icon rail,
    // and saves the choice in the preferences.
    void ToggleSidebar();
    // Cmd/Ctrl+S: removes the sidebar from the window altogether, or brings it back.
    void ToggleSidebarHidden();
    // Sets the persistent sidebar state (dev actions and the agent tool use this).
    void SetSidebarExpanded(bool expanded);
    // Developer-capture entry point (--island-dev-actions=appearance:<key>=<value> and
    // space_color:<index>=#RRGGBB): runs the same validated path as the Settings page.
    void ApplyAppearanceForDev(std::string_view key, std::string_view value);
    [[nodiscard]] bool sidebar_expanded() const noexcept { return sidebar_state_.expanded(); }
    // Navigates the active tab to the provider URL for `query`. A blank query is
    // rejected and a null ActiveBrowser() is a defined no-op; neither navigates.
    void SubmitSearchQuery(std::string_view query, SearchProviderId provider);

    void ExecuteBrowserCommand(BrowserCommand command) override;
    void SelectTab(std::size_t index) override;
    void ToggleCollection(std::size_t index) override;
    void CloseTab(std::size_t index) override;
    void SelectSpace(std::size_t index) override;
    void ShowSpaceMenu(std::size_t index) override;
    void BeginAddressEditing() override;
    void SetAddressFocusRingSuppressed(bool suppressed) override;
    // What the last address focus change repainted: nothing, the three focus colors only, or a
    // full window re-theme (never, since focus changes no longer re-theme the window).
    enum class AddressFocusRepaint { kNone, kColorsOnly, kFullTheme };
    [[nodiscard]] AddressFocusRepaint LastAddressFocusRepaintForTest() const noexcept {
        return address_focus_repaint_;
    }
    void ApplyAddressFocusColors(CefRefPtr<CefWindow> window, const ChromeTokens& tokens) const;
    // True while the welcome or the command palette is shown (both paint the neutral ring).
    [[nodiscard]] bool OverlayFocusRingShown() const;
    // Hides or shows the attached page views for the welcome (Native only); called on every
    // attach and on every overlay focus-ring transition.
    void ApplyPageViewVisibility();
    void CancelAddressEditing() override;
    void SubmitAddressDraft(std::string_view draft) override;
    // Address-field suggestions (browser_window_suggest.cc).
    void OnAddressTextEdited(std::string_view text) override;
    // Tab while the site hint is shown: the chip replaces the typed text. False otherwise, and
    // Tab keeps its usual meaning.
    bool EnterSiteSearch(std::string_view typed);
    // EnterSiteSearch for a Tab press the platform took before focus traversal (macOS).
    bool TakeAddressTab();
    bool LeaveSiteSearch() override;
    // The site chip's name ("" = no chip) and the site Tab would choose ("" = no hint).
    [[nodiscard]] std::string_view site_search_name() const noexcept;
    [[nodiscard]] std::string_view site_search_hint() const noexcept;
    bool MoveAddressSuggestion(int delta) override;
    bool AcceptAddressSuggestion() override;
    bool CloseAddressSuggestions() override;
    void ActivateAddressSuggestion(std::size_t index);
    [[nodiscard]] const AddressSuggestionList& address_suggestions() const noexcept {
        return suggestions_;
    }
    // Test seams for what headless tests cannot time: a history answer arriving late, and a row
    // opening after the field has already lost focus.
    [[nodiscard]] std::uint64_t SuggestionRequestForTest() const noexcept {
        return suggestion_request_;
    }
    void ApplySuggestionHistoryForTest(std::uint64_t request, std::vector<HistoryResult> results) {
        ApplySuggestionHistory(request, std::move(results));
    }
    void OpenAddressSuggestionForTest(const AddressSuggestion& suggestion) {
        OpenAddressSuggestion(suggestion);
    }
    void FocusBrowserView() override;
    void SetTabPinned(std::size_t index, bool pinned) override;
    void ToggleTabSoundMuted(std::size_t index) override;
    // Bookmarks 0.9 sidebar collection (BrowserChromeHost). OpenMoreGlobalFavorites is a stub until
    // the Bookmarks page exists; it logs and does nothing.
    void ActivateFavoriteFromSidebar(FavoriteScope scope, std::uint64_t bookmark_id) override;
    void OpenMoreGlobalFavorites() override;
    void AddCurrentPageToGlobalFavorites() override;
    void RetryFailedBookmarkMutation() override;
    void DismissFailedBookmarkStatus() override;
    void OnNavigationChanged(const NavigationSnapshot& snapshot) override;

    [[nodiscard]] CefRefPtr<CefBrowser> ActiveBrowser() override;

    void OnSearchPaletteSubmitted(const SearchSubmission& submission) override;
    void OnSearchPaletteDismissed() override;

    void OnCommandPaletteSubmitted(const PaletteSelection& selection,
                                   std::string_view url_query) override;
    void OnCommandPaletteDismissed() override;
    void OnCommandPaletteQueryChanged(std::string_view query) override;

    void OnSpaceRenameCommitted(std::string name) override;
    void OnSpaceRenameCancelled() override;

    void OnPeekOpenAsTab(std::string url) override;
    void OnPeekClosed() override;
    void OnPeekAppLink(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                       const std::string& url) override {
        AskToOpenLinkLater(browser, frame, url);
    }
    void OnFindQueryChanged(std::string text) override;
    void OnFindStep(bool forward) override;
    void OnFindMatchCaseChanged(bool match_case) override;
    void OnFindCloseRequested() override;
    void OnCheatsheetCloseRequested(bool refocus_page) override;
    void OnDownloadAction(DownloadKey key, DownloadAction action) override;
    void OnDownloadsClear() override;
    void OnDownloadsCardCloseRequested(bool refocus_page) override;

    void OnWelcomeThemeChanged(ThemePreference preference) override;
    void OnWelcomeCompleted(const std::vector<ImportSource>& sources) override;
    void OnOverlayFocusRingChanged() override;

    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override;
    CefRefPtr<CefDownloadHandler> GetDownloadHandler() override;
    CefRefPtr<CefAudioHandler> GetAudioHandler() override { return this; }
    // A page started or stopped using the camera or the microphone; such a tab does not sleep.
    void OnMediaAccessChange(CefRefPtr<CefBrowser> browser, bool has_video_access,
                             bool has_audio_access) override;
    // Used only as the sign that a tab became audible; it never captures.
    bool GetAudioParameters(CefRefPtr<CefBrowser> browser, CefAudioParameters& params) override;
    void OnAudioStreamStarted(CefRefPtr<CefBrowser>, const CefAudioParameters&, int) override {}
    void OnAudioStreamPacket(CefRefPtr<CefBrowser>, const float**, int, int64_t) override {}
    void OnAudioStreamStopped(CefRefPtr<CefBrowser>) override {}
    void OnAudioStreamError(CefRefPtr<CefBrowser>, const CefString&) override {}
    CefRefPtr<CefDownloadHandler> PeekDownloadHandler() override { return this; }
    CefRefPtr<CefKeyboardHandler> GetKeyboardHandler() override;
    bool OnPreKeyEvent(CefRefPtr<CefBrowser> browser, const CefKeyEvent& event,
                       CefEventHandle os_event, bool* is_keyboard_shortcut) override;
    // Page full screen (browser_window_fullscreen.cc).
    void OnFullscreenModeChange(CefRefPtr<CefBrowser> browser, bool fullscreen) override;
    CefRefPtr<CefRequestHandler> PeekRequestHandler() override { return this; }
    CefRefPtr<CefJSDialogHandler> PeekJSDialogHandler() override { return this; }
    CefRefPtr<CefLoadHandler> PeekLoadHandler() override { return this; }
    void OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus status,
                                   int error_code, const CefString& error_string) override;
    CefRefPtr<CefFindHandler> GetFindHandler() override;
    CefRefPtr<CefPermissionHandler> GetPermissionHandler() override;
    bool OnRequestMediaAccessPermission(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                        const CefString& requesting_origin,
                                        std::uint32_t requested_permissions,
                                        CefRefPtr<CefMediaAccessCallback> callback) override;
    void OnPermissionChosen(std::uint64_t number, bool allow) override;
    void OnPermissionCardClosed(std::uint64_t number) override;
    // The agent used `tab`, or changed which tabs are on screen.
    void NoteAgentAction(std::optional<TabId> tab);
    void NoteAgentViewChange();
    // Headless windows have no web data keys, so answers could not be saved in tests.
    void GiveSpacesWebDataKeysForTest();
    // A main-frame navigation of `tab` starts, and commits. Public for tests.
    void NoteBrowseStart(TabId tab, std::string_view url, bool is_redirect);
    void NoteCommittedPage(TabId tab, std::string_view url);
    // The saved answers for the Settings list, and its Remove button.
    [[nodiscard]] json::Value SitePermissionsJson() const;
    void RemoveSitePermission(const json::Value& message);
    void NoteTypedAddressForTest(const std::string& url) { NoteTypedAddress(url); }
    // A camera or microphone request from `tab`; `requested` is a CEF_MEDIA_PERMISSION_* mask.
    void RequestMediaAccess(TabId tab, const std::string& page_url,
                            const std::string& requesting_url, std::uint32_t requested,
                            CefRefPtr<CefMediaAccessCallback> callback);
    using SystemMedia = std::function<void(bool camera, bool microphone,
                                           std::function<void(bool)> done)>;
    void SetSystemMediaForTest(SystemMedia system) { system_media_ = std::move(system); }
    void SetSystemBlocksForTest(std::function<bool(PermissionKind)> blocks) {
        system_blocks_ = std::move(blocks);
    }
    // Answers question `number` if it still waits; no value closes it without saving.
    void AnswerPermission(std::uint64_t number, std::optional<bool> allow);
    [[nodiscard]] const PermissionPrompts& permissions() const noexcept { return *permissions_; }
    CefRefPtr<CefFocusHandler> GetFocusHandler() override { return this; }
    // Cancels CEF's focus request for a page that is retired or not in the window: CEF asks for
    // focus after a navigation and crashes on a view that has no window.
    bool OnSetFocus(CefRefPtr<CefBrowser> browser, FocusSource source) override;
    // Page dialogs are Island's cards; retired pages get none.
    CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() override { return this; }
    // browser_window_dialogs.cc
    bool OnJSDialog(CefRefPtr<CefBrowser> browser, const CefString& origin_url,
                    JSDialogType dialog_type, const CefString& message_text,
                    const CefString& default_prompt_text, CefRefPtr<CefJSDialogCallback> callback,
                    bool& suppress_message) override;
    void OnResetDialogState(CefRefPtr<CefBrowser> browser) override;
    void OnPageDialogAnswered(int browser, std::uint64_t serial, bool ok, std::string input,
                              bool stop) override;
    [[nodiscard]] bool PageQuestionShown() const { return DialogBrowserToShow().has_value(); }
    bool OnBeforeUnloadDialog(CefRefPtr<CefBrowser> browser, const CefString& message_text,
                              bool is_reload, CefRefPtr<CefJSDialogCallback> callback) override;
    // Counts for the find bar's "n of m" (only the find tab's results are used).
    void OnFindResult(CefRefPtr<CefBrowser> browser, int identifier, int count,
                      const CefRect& selection_rect, int active_match_ordinal,
                      bool final_update) override;
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override;
    CefRefPtr<CefLoadHandler> GetLoadHandler() override;
    CefRefPtr<CefRequestHandler> GetRequestHandler() override;
    bool GetAuthCredentials(CefRefPtr<CefBrowser> browser, const CefString& origin_url,
                            bool is_proxy, const CefString& host, int port, const CefString& realm,
                            const CefString& scheme, CefRefPtr<CefAuthCallback> callback) override;
    bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                        CefRefPtr<CefRequest> request, bool user_gesture,
                        bool is_redirect) override;

    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(
        CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request,
        bool is_navigation, bool is_download, const CefString& request_initiator,
        bool& disable_default_handling) override;
    ReturnValue OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                     CefRefPtr<CefRequest> request,
                                     CefRefPtr<CefCallback> callback) override;
    CefRefPtr<CefResourceHandler> GetResourceHandler(CefRefPtr<CefBrowser> browser,
                                                     CefRefPtr<CefFrame> frame,
                                                     CefRefPtr<CefRequest> request) override;
    CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override;
    void OnResourceLoadComplete(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                CefRefPtr<CefRequest> request, CefRefPtr<CefResponse> response,
                                URLRequestStatus status, int64_t received_bytes) override;

    bool OnOpenURLFromTab(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                          const CefString& target_url,
                          cef_window_open_disposition_t target_disposition,
                          bool user_gesture) override;
    void OnBeforeContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                             CefRefPtr<CefContextMenuParams> params,
                             CefRefPtr<CefMenuModel> model) override;
    bool OnContextMenuCommand(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                              CefRefPtr<CefContextMenuParams> params, int command_id,
                              EventFlags event_flags) override;

    void OnAddressChange(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                         const CefString& url) override;
    void OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString& title) override;
    // The start page's only channel back to native (see HandleStartPageMessage).
    bool OnConsoleMessage(CefRefPtr<CefBrowser> browser, cef_log_severity_t level,
                          const CefString& message, const CefString& source, int line) override;
    void OnFaviconURLChange(CefRefPtr<CefBrowser> browser,
                            const std::vector<CefString>& icon_urls) override;
    // Delivered by the favicon download started in OnFaviconURLChange.
    void OnFaviconDownloaded(TabId tab, const std::string& icon_url, CefRefPtr<CefImage> image);

    bool OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int popup_id,
                       const CefString& target_url, const CefString& target_frame_name,
                       cef_window_open_disposition_t target_disposition, bool user_gesture,
                       const CefPopupFeatures& popup_features, CefWindowInfo& window_info,
                       CefRefPtr<CefClient>& client, CefBrowserSettings& settings,
                       CefRefPtr<CefDictionaryValue>& extra_info,
                       bool* no_javascript_access) override;
    void OnAfterCreated(CefRefPtr<CefBrowser> browser) override;
    bool CanDownload(CefRefPtr<CefBrowser> browser, const CefString& url,
                     const CefString& request_method) override;
    void OnDownloadUpdated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefDownloadItem> download_item,
                           CefRefPtr<CefDownloadItemCallback> callback) override;
    bool OnBeforeDownload(CefRefPtr<CefBrowser> browser, CefRefPtr<CefDownloadItem> download_item,
                          const CefString& suggested_name,
                          CefRefPtr<CefBeforeDownloadCallback> callback) override;
    bool DoClose(CefRefPtr<CefBrowser> browser) override;
    void OnBeforeClose(CefRefPtr<CefBrowser> browser) override;

    void OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool is_loading, bool can_go_back,
                              bool can_go_forward) override;
    void OnLoadStart(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                     TransitionType transition_type) override;
    void OnLoadEnd(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                   int http_status_code) override;
    void OnLoadError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode error_code,
                     const CefString& error_text, const CefString& failed_url) override;

    void OnWindowCreated(CefRefPtr<CefWindow> window) override;
    void OnWindowDestroyed(CefRefPtr<CefWindow> window) override;
    void OnWindowBoundsChanged(CefRefPtr<CefWindow> window, const CefRect& new_bounds) override;
    // macOS fullscreen hides the traffic lights, so the frameless titlebar inset is dropped while
    // fullscreen and restored on exit (ResolvedTokens reads fullscreen_).
    void OnWindowFullscreenTransition(CefRefPtr<CefWindow> window, bool is_completed) override;
    void OnThemeColorsChanged(CefRefPtr<CefWindow> window, bool chrome_theme) override;
    CefSize GetMinimumSize(CefRefPtr<CefView> view) override;
    // Page views ask for no width of their own, so the box layout shares it by flex alone.
    CefSize GetPreferredSize(CefRefPtr<CefView> view) override;
    CefRect GetInitialBounds(CefRefPtr<CefWindow> window) override;
    bool CanClose(CefRefPtr<CefWindow> window) override;
    // Arc-style: on macOS the window is frameless with the traffic lights over the sidebar.
    bool IsFrameless(CefRefPtr<CefWindow> window) override;
    bool WithStandardWindowButtons(CefRefPtr<CefWindow> window) override;
    bool GetTitlebarHeight(CefRefPtr<CefWindow> window, float* titlebar_height) override;
    cef_runtime_style_t GetWindowRuntimeStyle() override;
    bool OnAccelerator(CefRefPtr<CefWindow> window, int command_id) override;

    void OnBrowserCreated(CefRefPtr<CefBrowserView> browser_view,
                          CefRefPtr<CefBrowser> browser) override;
    void OnBrowserDestroyed(CefRefPtr<CefBrowserView> browser_view,
                            CefRefPtr<CefBrowser> browser) override;
    ChromeToolbarType GetChromeToolbarType(CefRefPtr<CefBrowserView> browser_view) override;
    cef_runtime_style_t GetBrowserRuntimeStyle() override;
    void OnFocus(CefRefPtr<CefView> view) override;

  private:
    // Fixed accelerators; every configurable shortcut is registered from the
    // keymap at kKeymapAcceleratorBase + its KeyAction value.
    enum AcceleratorId {
        kReloadAccelerator = 1,  // F5
        kSelectTab1Accelerator,
        kSelectTab2Accelerator,
        kSelectTab3Accelerator,
        kSelectTab4Accelerator,
        kSelectTab5Accelerator,
        kSelectTab6Accelerator,
        kSelectTab7Accelerator,
        kSelectTab8Accelerator,
        kSelectTab9Accelerator,
        // Escape: dismisses the welcome flow while it is visible, otherwise
        // stops loading when no overlay is open. It passes through otherwise.
        kEscapeAccelerator,
        kKeymapAcceleratorBase = 100,
    };

    explicit BrowserWindow(
        std::string initial_url, bool persist_session = true,
        std::filesystem::path session_path = SessionStore::DefaultSessionFilePath(),
        bool enable_ui_tasks = true);
    // Out of line so the agent host's definition is only needed in the .cc.
    ~BrowserWindow() override;

    [[nodiscard]] Space& active_space() noexcept { return spaces_[active_space_index_]; }
    [[nodiscard]] const Space& active_space() const noexcept {
        return spaces_[active_space_index_];
    }
    [[nodiscard]] Tab* FindTabByBrowser(CefRefPtr<CefBrowser> browser) noexcept;
    [[nodiscard]] const Tab* FindTabByBrowser(CefRefPtr<CefBrowser> browser) const noexcept;
    [[nodiscard]] Tab* FindTabByBrowserView(CefRefPtr<CefBrowserView> browser_view) noexcept;
    [[nodiscard]] Tab* active_tab() noexcept;
    [[nodiscard]] const Tab* active_tab() const noexcept;
    // Resolves the tab identity owned by DisplayedTabModel. Page commands, find, the address field
    // and the agent read this; tab selection, sessions and sleep keep active_tab().
    [[nodiscard]] Tab* ShownTab() noexcept;
    [[nodiscard]] const Tab* ShownTab() const noexcept;
    void UpdateDisplayedOrdinaryLayout();
    // Clears the navigation observer of both candidate tabs, so only the tab on screen reports.
    void ClearShownTabObservers();
    // True when a favicon finished for |id| changes what the sidebar shows: an ordinary tab of the
    // active space, or a virtual tab in global scope or the active space's scope.
    [[nodiscard]] bool FaviconAffectsCollections(TabId id) const noexcept;
    // Creates the tab's CefBrowserView on first use (same creation path as
    // kNewTab: the active space's request context and the tab's startup URL).
    // False when headless; true when the tab already had a view. Only valid
    // for tabs of the active space.
    CefRefPtr<CefRequestContext> ReadyActiveSpaceContext();
    void OnSpaceContextReady(CefRefPtr<CefRequestContext> context);
    bool EnsureTabBrowserView(Tab& tab);
    // The theme the window should run in right now: the stored preference when
    // it forces a theme, else the OS theme classified from the window.
    [[nodiscard]] ChromeTheme ResolvedChromeTheme() const;
    // The contract tokens for `theme`, washed with the active space's color
    // (Arc-style space theming).
    [[nodiscard]] ChromeTokens ResolvedTokens(ChromeTheme theme) const;
    // Persists prefs best-effort (logs via error code, never throws).
    void SavePrefs() const;
    void ApplyContentBlockerPolicy();
    [[nodiscard]] json::Value ContentBlockerStateJson() const;
    void RecordBlockedRequest(int browser_identifier);
    // Recomputes the active tab's address indicators from its blocked count, Reader availability
    // and the agent session, and pushes them to the chrome when they changed.
    void RefreshAddressIndicators();
    // Hands the current address indicators to the chrome, if it exists yet. The chrome is created
    // after early refreshes, so window setup calls this once it exists.
    void DeliverAddressIndicators();
    [[nodiscard]] bool ReaderAvailableForActiveTab() const;
    [[nodiscard]] AgentTabState AgentStateForActiveTab() const;

    struct PendingConfirmation {
        agent::ConfirmationRequest request;
        std::function<void(agent::ConfirmationAnswer)> done;
        std::chrono::steady_clock::time_point deadline;
        // The tab the card was raised for (identity, not position), its space, and its origin.
        TabId tab_id;
        SpaceId space_id;
        std::string origin;
    };
    [[nodiscard]] std::chrono::steady_clock::time_point ConfirmationNow() const;
    // Removes the entry at `index` and reports `answer` to its callback.
    void FinishConfirmation(std::size_t index, agent::ConfirmationAnswer answer);
    void CancelPendingConfirmations();
    // Answers kWithdrawn to every card whose target is no longer the tab it was raised for: closed,
    // moved to another index or space, or navigated to another origin.
    void CancelStaleConfirmations();
    [[nodiscard]] bool ConfirmationTargetIsCurrent(const PendingConfirmation& pending) const;
    void ExpireConfirmations();
    void ArmConfirmationTimer();
    void OnConfirmationTick();
    // After the pending list changed: indicators, the Agent button dot, the panel's state.
    void RefreshConfirmationUi();
    [[nodiscard]] json::Value ConfirmationsStateJson() const;
    [[nodiscard]] json::Value TrustedSitesJson() const;
    void HandleConfirmMessage(const json::Value& message);
    // Navigates the active tab to a stored bookmark URL through the single
    // address-validation path; a URL the allow-list rejects is a no-op.
    void OpenBookmark(const PaletteBookmarkEntry& bookmark);
    void OpenHistory(const PaletteHistoryEntry& history);
    void ApplyHistoryResults(std::string query, std::vector<HistoryResult> results);
    // Detaches the projection from the current active tab before a mutation
    // changes which tab/space is active; Attach re-subscribes to the (possibly
    // new) active tab, pushes its snapshot through the address model and
    // chrome, re-attaches its browser view into the content slot, and refreshes
    // the collection rows. Both are no-ops while closing.
    void DetachActiveTabObservers();
    void AttachActiveTabObservers();
    // A tab view that was attached is never removed until its browser exists and is at least
    // 100 ms old. Removing one about 10 ms after creation crashed CEF; the age margin is
    // independent of navigation or commit. A generation-guarded delayed task rechecks at the
    // age boundary. The 2 s cap applies only if that generation's browser is never created.
    // The model and address projection still follow every selection immediately.
    struct AttachedView {
        CefRefPtr<CefBrowserView> view;
        std::optional<TabId> tab;
        LocalPage* local_page = nullptr;
        // A logical local-page attachment for the headless view-swap tests. Production
        // attachments always use local_page instead.
        std::optional<LocalPageKind> local_page_for_test;
        std::optional<std::chrono::steady_clock::time_point> browser_created_at_for_test;
        // The view sits in the split's second slot (BrowserChrome::split_view_).
        bool second_slot = false;
    };
    using ViewSwapClock = std::chrono::steady_clock;
    static constexpr std::chrono::milliseconds kUncreatedViewFallbackDelay{2000};
    [[nodiscard]] ViewSwapClock::time_point ViewSwapNow() const;
    [[nodiscard]] Tab* TabForAttachedView(const AttachedView& attached) noexcept;
    [[nodiscard]] bool AttachedViewIsLive(const AttachedView& attached);
    [[nodiscard]] std::optional<ViewSwapClock::duration> AttachedViewAgeAt(
        const AttachedView& attached, ViewSwapClock::time_point now);
    [[nodiscard]] DisplayedSurface SurfaceForAttachedView(const AttachedView& attached) const;
    [[nodiscard]] std::vector<AttachedSurfaceState> AttachedSurfaceStates(
        ViewSwapClock::time_point now);
    [[nodiscard]] std::vector<DisplayedSurface> DesiredAttachedSurfaces() const;
    [[nodiscard]] bool AttachedBrowserStillCreating();
    void SetAttachedViews(std::vector<AttachedView> attached);
    void SchedulePendingViewSwap();
    void RunUncreatedViewFallback(std::uint64_t generation);
    void RunPendingViewSwap(std::uint64_t generation);
    void RequestViewSwap();
    void FocusAttachedContent();
    // Selects `tab` of `space` by changing the model first and attaching its view once, so a
    // cross-space activation never creates a view that the next swap removes within the task.
    void SelectTabWithOneAttach(std::size_t space, std::size_t tab);
    void AttachActiveTabBrowserView();
    void UpdateChromeCollections();
    [[nodiscard]] Space CreateDefaultSpace();
    // Appends a tab to the active space with `startup_url` (empty = the
    // startup page) and makes it active; kNewTab and OpenNewTab share it.
    // `opened_by_agent` marks the tab as one the agent opened (see Tab::opened_by_agent).
    void AppendTabToActiveSpace(std::string startup_url, bool opened_by_agent = false);
    // The one creation path for a new selected tab: places it, creates its browser view and
    // moves the tab observers to it. AppendTabToActiveSpace and the link and Peek opens use it.
    void AddTabToActiveSpace(std::string startup_url, TabPlacement placement,
                             bool opened_by_agent = false);
    void AddTabInSpace(std::size_t space_index, std::string startup_url, TabPlacement placement,
                       bool opened_by_agent = false);
    [[nodiscard]] std::string CurrentRoutingUrl() const;
    [[nodiscard]] std::string RouteContextMenuTitle(std::string_view url) const;
    [[nodiscard]] std::optional<std::string> CurrentMatchedRoutePattern() const;
    [[nodiscard]] RoutingCommandState CurrentRoutingCommandState() const;
    [[nodiscard]] json::Value SiteRoutingJson() const;
    // Adds an empty space (next palette color) at the end and returns it; the caller gives it
    // a tab and makes it active.
    Space& AppendSpace(std::string name);
    void ShutdownAgentHost();
    // --- Find in page and Reader view (browser_window_find_reader.cc) ---
    void ApplyFindRequest(const FindRequest& request, CefRefPtr<CefBrowser> browser);
    void ShowFindOverlay();
    void CloseFindBar(bool refocus_page);
    void RefreshFindCount(bool final_update);
    [[nodiscard]] CefRect FindAnchorBounds() const;
    // Re-anchors the overlays pinned to the page card (the find bar and the cheatsheet).
    void UpdateAnchoredOverlayBounds();
    void ScheduleAnchoredOverlayBounds();
    void ToggleCheatsheet();
    // --- The downloads list (browser_window_downloads.cc) ---
    void RecordDownloadStart(CefRefPtr<CefBrowser> browser, CefDownloadItem& item,
                             const std::filesystem::path& target);
    void RecordDownloadUpdate(int browser_id, CefDownloadItem& item);
    // Nothing more will be heard of this page's downloads.
    void ForgetDownloadPage(int browser_id);
    void RefreshDownloads();
    void ToggleDownloadsCard();
    void CloseDownloadsCard(bool refocus_page);
    void RunDownloadAction(DownloadKey key, DownloadAction action);
    void ClearDownloads();
    [[nodiscard]] DipRect DownloadsAnchorBounds() const;
    [[nodiscard]] DipRect DownloadsAreaBounds() const;
    [[nodiscard]] bool downloads_card_open() const noexcept {
        return downloads_card_ != nullptr && downloads_card_->visible();
    }
    // Escape, the close button and ⌘/ hand the keyboard back to the page; a click elsewhere
    // (a palette opening, a click in the page) keeps the focus it moved.
    void CloseCheatsheet(bool refocus_page);
    void StepFind(bool forward);
    [[nodiscard]] bool ReaderActiveFor(const Tab& tab) const;
    // The page address a tab should show and persist: the original page while its reader view
    // is up, else the committed URL.
    [[nodiscard]] std::string EffectiveUrl(const Tab& tab) const;
    void UpdateReaderButton();
    void ExitReaderMode(Tab& tab);
    void HandleReaderMessage(Tab& tab, const json::Value& message);
    void ApplyKeymap();
    void EnsureAgentSession();
    [[nodiscard]] agent::AgentSessionConfig AgentConfig() const;
    // Every provider with its availability, cached for a few seconds because
    // the pages re-render on every streamed chunk.
    [[nodiscard]] const std::vector<agent::AgentProviderStatus>& ProviderStatuses() const;
    // {provider, providers, command, env_override, env_command,
    //  effective_command}: what both the panel and Settings show.
    [[nodiscard]] json::Value AgentProvidersStateJson() const;
    // Shows Settings scrolled to `section` (e.g. "agent").
    void ShowSettingsSection(std::string section);
    [[nodiscard]] std::string ActiveTabAgentContext() const;
    // The active tab as a chip (empty url when it is not a web page).
    [[nodiscard]] AgentContextChip ActiveTabChip() const;
    // Opens the panel with the chip set and the composer focused.
    void ShowAgentContextChip(AgentContextChip chip);
    // Coalesces panel re-renders (streaming chunks arrive in bursts).
    void ScheduleLocalPagesRender();
    void FlushLocalPagesRender();
    void HandleAgentPageMessage(const json::Value& message);
    // The panel's "send" path, shared by the start page's Ask agent mode.
    // Returns false when the session refused the turn (it is busy with another one).
    // Queues the prompt as a chat task (it starts at once when nothing else is live). Returns
    // false when the prompt is blank or the agent could not take it.
    // `typed` marks words of the person's own, which the panel offers to save as a command.
    bool SubmitAgentPrompt(std::string text, bool include_context, bool typed = false);
    // Queue plumbing. StartQueuedTask is the queue's StartFn: it sends one task's prompt.
    void StartQueuedTask(const agent::AgentTask& task);
    // Stops the live task: cancels the turn, withdraws its confirmation cards and lets the
    // queue move on (after the stopped turn's end when one is still in flight).
    void StopAgentTask();
    void StopConnectingAgent();
    // Reports the end of the turn started for the live chat task (ok: it was not an error).
    void FinishInFlightTurn(bool ok);
    // Compares the session with the in-flight chat turn after a session change.
    void CheckInFlightTurn();
    void FinishPostedTurn();
    // The body of a research task start (the queue's StartFn for kResearch).
    bool StartResearchTask(const agent::AgentTask& queued);
    void EndResearchTask(const std::string& task_id, bool ok);
    // For paths that drop the live turn without an end event (new chat, agent switch, teardown):
    // the live task is cancelled and the queue moves on at once.
    // Drops the live task without a turn end; `reset_session` replaces the conversation first
    // (while no turn is in flight, so its events report nothing), then the queue advances.
    void AbandonInFlightTurn(const std::function<void()>& reset_session = {});
    [[nodiscard]] bool AgentTurnOpen() const;
    // Ends the research that runs as the live task. With `turn_open` the turn's end completes
    // it; otherwise it is dropped now.
    void EndLiveResearch(bool turn_open);
    void StartDeferredTask();
    void PostStartDeferredTask();
    [[nodiscard]] bool OutsideResearchOwnsTurn() const;
    [[nodiscard]] std::optional<agent::TaskKind> TaskKindOf(std::string_view id) const;
    void ReportQueueProgress();
    // Edge-triggered OnWaiting: a card is open or the research waits for approval.
    void SyncQueueWaiting();
    void HandleTaskMessage(std::string_view type, const json::Value& message);
    [[nodiscard]] json::Value TasksStateJson(bool live_only = false) const;
    void RefreshAgentButtonLabel();
    // Pushes StartPageStateJson to every tab currently showing the start page
    // (and each open report page its report and theme).
    void RenderStartPages();
    void RenderStartShortcuts();
    void RenderSettingsPages();
    [[nodiscard]] bool RenderSettingsFrame(Tab& tab, CefRefPtr<CefFrame> frame);
    [[nodiscard]] std::optional<std::string> SettingsRenderState(const Tab& tab) const;
    void RenderReportFrame(CefRefPtr<CefFrame> frame, std::string_view id) const;
    // The plan page's fixed data: URL, and the Plan tab's rendering.
    [[nodiscard]] const std::string& PlanPageUrl() const;
    [[nodiscard]] bool IsPlanPageUrl(std::string_view url) const;
    void RenderPlanFrame(CefRefPtr<CefFrame> frame) const;
    // Pushes the plan state to every open Plan tab.
    void RenderPlanPages();
    // Shows the research's Plan tab: reuses it (and closes other Plan tabs) or opens it in the
    // active space, pinned and first.
    void OpenPlanTab();
    // Switches to the space named `name` (the newest one), or creates it with the Plan tab as
    // its only tab. Island makes the research space itself so the Plan hub and every page the
    // agent opens share one space.
    void OpenResearchSpace(const std::string& name);
    // Adds one browser page or result below the Plan tab and records the node -> tab mapping.
    // A background child (`activate` false) changes neither the selection nor the content view.
    // If another space is active, the child stays grouped in the Plan's space in the background.
    // Without a tracked Plan tab it opens as an ordinary tab in the active space.
    [[nodiscard]] TabId AppendPlanChildTab(std::string startup_url, std::string node_id,
                                           std::string label, bool activate);
    // The part of AppendPlanChildTab that needs the Plan's space: an activated child makes that
    // space active and is selected with one attach, wherever the person was. `opened_by_agent`
    // marks the child: true for a research page, false for the Report (the person's result).
    TabId AppendChildOfPlan(std::size_t space_index, std::string startup_url, std::string node_id,
                            std::string label, bool activate, bool opened_by_agent);
    // True while a research runs with its Plan tab in a space: the agent's space is then the
    // Plan's.
    [[nodiscard]] bool ResearchOwnsAgent() const;
    [[nodiscard]] std::optional<agent::PlanNode> RunningPlanNode() const;
    // The address a new tab opens (empty text: the start page), or nullopt when the text is not
    // an address Island allows.
    [[nodiscard]] std::optional<std::string> ResolveNewTabTarget(std::string_view text) const;
    // Plan close is asynchronous in the real page and synchronous through the test hook.
    [[nodiscard]] bool ConfirmPlanTabClose(TabId id);
    void ShowPlanCloseConfirmation();
    void CompletePlanCloseConfirmation(bool stop);
    void ForgetPlanTabMapping(TabId id);
    // Drops a duplicate Plan document without adding it to Reopen Closed Tab. A one-tab space
    // receives a fresh start tab instead of disappearing.
    void RemoveStalePlanTabAt(std::size_t space, std::size_t tab);
    // The space and tab index of `id`, when a tab still has it.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> TabLocation(TabId id) const;
    // The view Plan mode shows: the person's choice, else Graph when some entry carries
    // `_meta.island` and List for a plain ACP plan.
    [[nodiscard]] std::string PlanView() const;
    // Takes the newest plan from the agent transcript (when it has one) and keeps the edits.
    void RefreshPlanFromTranscript();
    // Sends one user turn to the research agent (through the test seam when set).
    bool SendToAgent(std::string text, std::string context = {}, bool typed = false);
    // Sends the plan turn of a Run, a branch, or an expand: only while the plan waits for
    // approval, and it becomes the turn the research classifies next. `approves_plan` is true
    // for a Run, whose turn may end with a plain report. `continues_run` (a failed-step retry)
    // is not a plan edit: it skips the approval gate, keeps the approval the run had, and starts
    // a task when none is in flight.
    void SendPlanTurn(std::string text, bool approves_plan = false, bool continues_run = false);
    // Turns the agent session has ended so far (0 without a session).
    [[nodiscard]] std::uint64_t TurnsEnded() const;
    void SetResearchStatus(std::string state, std::string message);
    void OnAgentSessionChanged();
    void SaveReports() const;
    bool OpenReportTabImpl(std::string_view id, std::string_view space_name, bool group_with_plan);
    // The "Continue in agent panel" button: opens the panel and, when its
    // conversation does not hold the report yet, hands the report to the agent.
    void ContinueReportInAgent(const ResearchReport& report, CefRefPtr<CefBrowser> source);
    void SaveReportToFile(const ResearchReport& report, CefRefPtr<CefBrowser> source);
    // The Export menu: "md" saves the Markdown, "csv" and "json" save the report's first table.
    void ExportReport(const ResearchReport& report, std::string_view format,
                      CefRefPtr<CefBrowser> source);
    // The task the in-flight collect turn ended with: stores its table as a report when the turn
    // produced one. Called before the queue moves on.
    void FinishCollectTurn(std::string_view task_id);
    [[nodiscard]] json::Value CollectSheetStateJson() const;
    void ReportPageResult(CefRefPtr<CefBrowser> source, std::string_view kind,
                          std::string_view text) const;
    [[nodiscard]] json::Value ReportsListJson() const;
    [[nodiscard]] bool HandleSettingsBridgeMessage(std::string_view frame_url,
                                                   const json::Value& message);
    void HandleSettingsMessage(const json::Value& message);
    [[nodiscard]] bool BrowserImportBlocked() const;
    void FinishArcSidebarFileImport(const std::filesystem::path& path);
    bool SaveProjectAnswer(std::string_view id);
    bool AskProject(const json::Value& message);
    void HandleOverviewMessage(const json::Value& message);
    void HandleBookmarksMessage(const json::Value& message);
    // Settings > Updates: the page's update messages, the state it renders,
    // the deferred startup check, and the updater's change notifications.
    void LoadAgentCommandsFrom(std::filesystem::path path);
    [[nodiscard]] json::Value AgentCommandsStateJson() const;
    // True when the message was about a command.
    [[nodiscard]] bool HandleAgentCommandMessage(std::string_view type, const json::Value& message);
    // What the person typed in the composer: "/name" becomes the command's text.
    void SubmitTypedAgentPrompt(std::string text, bool include_context);
    [[nodiscard]] bool HandleUpdateMessage(std::string_view type, const json::Value& message);
    [[nodiscard]] json::Value UpdateStateJson() const;
    void RunStartupUpdateCheck();
    void OnUpdaterChanged();
    void ClearInternalPage();
    void HideInternalPage();
    [[nodiscard]] LocalPage* InternalPageFor(LocalPageKind kind) const;
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> SettingsTabLocation() const;
    void OpenSettingsTab();
    [[nodiscard]] bool CloseSettingsTab();
    void UpdateAddressBarForNavigation(const NavigationSnapshot& snapshot);
    void UpdateAddressBarForCurrentPage();
    [[nodiscard]] json::Value ThemeJson() const;

    void CloseAgentPanelAndSession();
    // Session restore: rebuilds spaces, tabs, active selections, and split
    // pairings from the session file. Returns false and leaves the model in
    // its fresh-install shape for every non-recoverable outcome (missing,
    // unreadable, or schema-invalid file), which the caller treats as the
    // fixed-startup-page fallback.
    bool RestoreSession();
    bool RestoreSessionState(const SessionState& state);
    [[nodiscard]] bool IsSessionInternalTabUrl(std::string_view url) const;
    // Writes BuildSessionState() after a change burst and once on clean quit.
    bool SaveSession();
    void MarkSessionDirty();
    void RequestDeleteSpace(std::size_t index);
    void CompleteDeleteSpace(SpaceId id);
    void ReplaceLastTabWithStartTab(std::size_t index);
    [[nodiscard]] json::Value WebDataSettingsJson() const;
    [[nodiscard]] json::Value BackupSettingsJson() const;
    void ChooseBackupPath(bool restore);
    void FinishBackupPathChoice(bool restore, const std::filesystem::path& path);
    void ConfirmBackupRestore(const RestoreChoices& choices);
    void CancelBackupRestore();
    void InitializeSpaceWebData();
    void InitializeSitePermissions();
    void ShowPermissionCard();
    // Takes the camera card off while a page's own card is up, and brings it back afterwards.
    void SyncPermissionCard();
    [[nodiscard]] CefRect PermissionAnchorBounds() const;
    // The space whose profile the tab's page runs in; none when that cannot be told.
    [[nodiscard]] std::optional<std::string> PermissionSpaceKey(TabId tab);
    [[nodiscard]] bool FollowsAgent() const;
    // The person opened an address in the shown tab.
    void NoteTypedAddress(const std::string& url);
    void SetTabAsksAgain(Tab& tab, bool asks);
    // Refuses the waiting request and saves nothing.
    void DropPermissionPrompt();
    void DropPermissionPromptForTab(TabId tab);
    void ForgetSpacePermissions(const std::string& space_key);
    void AssignWebData(Space& space);
    void TombstoneWebData(const Space& space);
    void ScheduleSessionSave();
    void RunSessionSave();
    // The URL a restored tab's browser view loads: the tab's validated startup
    // URL, else the window's fixed startup page.
    [[nodiscard]] std::string StartupUrlForTab(const Tab& tab) const;
    // Removes the space at |index| from the model and applies the encoded
    // fallbacks: the previous neighbor becomes active (the next one at index 0),
    // and an empty window recreates a single fresh default space. Returns the
    // removed space so its browsers can be closed after the model mutation.
    Space RemoveSpaceAtIndex(std::size_t index);
    // The one path for bookmark mutations (see the favorites methods above). Reconciles virtual
    // tabs with the library afterwards and reprojects the sidebar.
    BookmarkResult RunBookmarkMutation(std::function<BookmarkResult()> mutation);
    BookmarkResult ToggleFavorite(FavoriteScope scope, std::uint64_t bookmark_id);
    // Each command resolves the page (and any add-or-remove or position decision) when it is run,
    // then hands RunBookmarkMutation a lambda that only applies that decision. A Retry therefore
    // repeats the same change to the same page, however the displayed page has changed since.
    BookmarkResult ToggleFavoriteForCurrentPage(FavoriteScope scope);
    BookmarkResult AddCurrentPageBookmark();
    // Moves the current page's favorite by `step` (-1 or +1) within its list.
    BookmarkResult MoveCurrentPageFavorite(FavoriteScope scope, int step);
    // The page the bookmark commands act on: the displayed favorite's virtual tab when one is
    // shown, else the selected ordinary tab. Empty while a local page fills the slot or the page is
    // not http(s).
    struct BookmarkablePage {
        std::string url;
        std::string title;
    };
    [[nodiscard]] std::optional<BookmarkablePage> CurrentBookmarkablePage() const;
    [[nodiscard]] const std::vector<std::uint64_t>* FavoriteIdsFor(FavoriteScope scope) const;
    [[nodiscard]] bool IsFavorite(FavoriteScope scope, std::uint64_t bookmark_id) const;
    struct BookmarkImportResult {
        bool ok = false;
        // A failed durable mutation has already populated the Retry-capable
        // bookmark status, so local pages must not repeat it as transient feedback.
        bool durable_failure = false;
        std::string text;
    };
    [[nodiscard]] BookmarkImportResult ImportBookmarksFromBrowser(std::string_view source_id);
    // Disposes the records and virtual tabs of favorites the library no longer lists. Returns true
    // when the displayed virtual tab was one of them, so the caller re-attaches the content slot.
    bool ReconcileFavoriteTabs();
    [[nodiscard]] bool FavoriteListContains(const FavoriteTabKey& key) const;
    // Destroys a virtual tab and closes its browser. Its record is left to the caller.
    void DropVirtualTab(const FavoriteTabKey& key);
    [[nodiscard]] Tab* FindVirtualTab(const FavoriteTabKey& key) noexcept;
    // Ends the expanded conversation for something the person did.
    void EndFullAgent();
    // Returns the content slot to the selected ordinary tab when a virtual tab is displayed.
    void ReturnToOrdinaryTab();
    // Closes every CefBrowser owned by |space|'s tabs. Must run after the
    // model mutation, never while iterating spaces_.
    void CloseSpaceBrowsers(Space& space);
    // Palette routing: the selection is resolved against the current model by
    // identity (TabId/SpaceId), never by the position it was listed at.
    void ActivatePaletteTab(TabId id);
    void ActivatePaletteSpace(SpaceId id);
    void ApplySuggestionHistory(std::uint64_t request, std::vector<HistoryResult> results);
    void DropSuggestionRows();
    void RankSuggestions();
    void PresentSuggestions();
    void OpenAddressSuggestion(const AddressSuggestion& suggestion);
    void SubmitPaletteUrl(std::string_view query, const ValidatedAddress& address);
    void ApplyTheme(CefRefPtr<CefWindow> window, ChromeTheme theme, bool notify_views);
    // Sets every space's web color mode (prefers-color-scheme) from the theme preference.
    void ApplyWebColorScheme();
    // Puts the chosen app icon on the Dock (macOS) or the window and taskbar.
    void ApplyAppIcon();
    bool app_icon_replaced_ = false;
    bool system_dark_ = false;
    void PublishChromeSnapshot();
    void DetachChromeAndObservers();
    void ApplySidebarState();
    void SetStartSurface(bool start);
    bool StartSidebarHidden() const;
    // No sidebar on screen, by the person's choice or on the Native start page.
    bool SidebarHidden() const;
    // The Native start page without a sidebar drags by its own wide band.
    bool StartBandShown() const;
    void SetSidebarHidden(bool hidden);
    void SetStartSidebarVisible(bool visible);
    // Frameless window: the sidebar's top band and the canvas margin above the cards drag it.
    void ApplyDragRegions();
    // Settings > Appearance: `key`/`value` come from the page and are validated here. Persists
    // the prefs and re-applies the tokens live.
    void HandleAppearanceMessage(const json::Value& message);
    void ApplyAppearance();
    bool SetSpaceColorFromHex(std::size_t space_index, std::string_view hex);
    // Rounds/shadows the page card's native views (see page_card.h); coalesced and retried because
    // a freshly attached browser view gets its native view a moment later.
    void RefreshPageCards();
    void SchedulePageCardRefresh();
    bool page_card_refresh_pending_ = false;
    std::vector<CornerPatch> corner_patches_;
    [[nodiscard]] std::vector<void*> NativeContentHandles() const;
    // Cmd/Ctrl+L while the icon rail is showing expands the sidebar for the length of the
    // edit; the end of the edit (submit, Escape, blur) collapses it again and returns the
    // keyboard to the page so focus never sits in a hidden field.
    void BeginTransientSidebarExpand();
    void EndTransientSidebarExpand();
    // Escape and blur end the edit after a short grace period, so a click on a row of the
    // temporarily expanded sidebar still lands before the layout moves under the pointer.
    void ScheduleTransientSidebarCollapse();
    void FinishTransientSidebarCollapse();
    void UpdateWindowTitle();
    void CloseNavigationAndQuitMessageLoop();
    // The URL a tab would reopen at: its committed page, else its startup URL.
    // Web URLs only; anything else reopens at the startup page.
    [[nodiscard]] std::string WebUrlOf(const Tab& tab) const;
    // browser_window_print.cc
    void PrintShownPage();
    void SaveShownPageAsPdf();
    [[nodiscard]] CefRefPtr<CefBrowser> FrontPageBrowser();
    [[nodiscard]] LoadedPage LoadedPageOf(CefRefPtr<CefBrowser> browser);
    void FinishPdfPathChoice(CefRefPtr<CefBrowser> page, const LoadedPage& asked,
                             const CefString& path);
    void ShowNotice(const std::string& title, const std::string& detail);
    // Documents started per browser, to tell a reload from the page that was there.
    std::map<int, std::uint64_t> load_counts_;
    // The failure to tell the person about, and its card. The card waits while the close card
    // asks: both sit in the same place.
    std::optional<std::pair<std::string, std::string>> notice_text_;
    std::unique_ptr<NoticeOverlay> notice_;
    void RefreshNotice();
    void DismissNotice();
    void RememberClosedTab(const Tab& tab);
    // True while a welcome flow, palette, rename overlay, Settings or All-tabs
    // page, or address editing owns the keyboard.
    [[nodiscard]] bool OverlayShown() const noexcept;

    // Tab sleep internals.
    struct SleepProbe {
        TabId tab;
        int browser_id = 0;
        // Asked because the tab became audible, not to put it to sleep.
        bool sound_check = false;
        // Asked before the cleanup of old tabs takes it.
        bool archive = false;
    };
    void NoteShown(Tab& tab, std::int64_t now_ms);
    [[nodiscard]] bool ArchiveAllows(const Space& space, const Tab& tab);
    bool ArchiveTab(TabId id, std::int64_t now_ms);
    void NoteArchived();
    void ShowArchiveNotice();
    [[nodiscard]] json::Value TabArchiveJson() const;
    [[nodiscard]] std::vector<TabSleepInput> CollectSleepInputs() const;
    [[nodiscard]] Tab* FindTabById(TabId id) noexcept;
    [[nodiscard]] const Tab* FindTabById(TabId id) const noexcept;
    bool BeginSleepProbe(Tab& tab, bool sound_check = false, bool archive = false);
    void ExpireSleepProbe(const std::string& token);
    bool HandleSleepProbeMessage(CefRefPtr<CefBrowser> browser, const std::string& text);
    bool HandleWorkflow(const json::Value& message, std::string id);
    void CheckWorkflows();
    void CaptureWorkflow(Space& space, const TabCollection& project,
                         const ProjectWorkflow& workflow, bool manual);
    void FinishWorkflow(SpaceId space_id, std::string project, ProjectWorkflow workflow,
                        std::uint64_t token, bool manual, std::string text);
    std::map<std::string, std::uint64_t> workflow_requests_;
    std::uint64_t next_workflow_request_ = 0;
    void ScheduleSleepTick();
    void RunSleepTick();
    void TouchActiveTabs();
    void RestoreSavedScroll(Tab& tab, CefRefPtr<CefFrame> frame);
    void DeferPeek(const std::string& url);
    // Runs the decision made by DecideLinkOpen for a new-tab open a page requested.
    void HandleLinkOpen(CefRefPtr<CefBrowser> browser, const std::string& url,
                        LinkOpenAction action);
    [[nodiscard]] PeekOverlay& EnsurePeek();
    [[nodiscard]] bool IsPeekLinkSource(CefRefPtr<CefBrowser> browser) const;

    std::string initial_url_;
    mutable std::string start_page_url_;
    // The start page's speed-dial tiles, refreshed from history when the page loads.
    std::vector<StartTile> start_tiles_;
    mutable std::string report_page_url_;
    mutable std::string plan_page_url_;
    // The newest plan of the research agent, the person's edits to it, and the view
    // (graph | list) and selected node the Plan tab shows.
    std::vector<agent::AcpPlanEntry> plan_entries_;
    // Links opened for the plan. They outlive the research task, so a retry after the run has
    // ended keeps them; StartResearchTask clears them with the plan.
    std::vector<std::string> plan_sources_;
    agent::PlanEdits plan_edits_;
    // The view the person picked (graph | list); unset means PlanView() decides.
    std::optional<std::string> plan_view_;
    std::string plan_selected_;
    // The Plan tab of the current research (one per research).
    std::optional<TabId> plan_tab_;
    // Plan node ids come from BuildPlanGraph, matching the ids plan.html posts.
    std::map<std::string, TabId> plan_node_tabs_;
    // True while the command palette is the space-icon picker (no tabs, no history rows).
    bool space_icon_picker_open_ = false;
    // True while the command palette is the active space's menu (space_menu.h).
    bool space_menu_open_ = false;
    std::optional<SpaceId> pending_space_delete_;
    // Addresses waiting for the "Open N tabs?" card (address_list.h).
    std::optional<std::vector<std::string>> pending_address_list_;
    std::function<bool(std::string_view)> delete_space_confirmation_for_test_;
    // True from a completed fullscreen transition until the window leaves fullscreen.
    bool fullscreen_ = false;
    PageFullscreen page_fullscreen_;
    // When the agent last used each tab's page (by TabId value).
    std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> agent_page_calls_;
    std::optional<std::pair<TabId, std::chrono::steady_clock::time_point>> early_escape_;
    // The window is animating into full screen for a page.
    bool window_entering_fullscreen_ = false;
    void ApplyPageFullscreen();
    void ShowPageFullscreenHint();
    // The agent's most recent page during a research (runtime only; never persisted).
    std::optional<TabId> agent_tab_id_;
    std::optional<TabId> renaming_tab_;
    // What the tab's row says.
    [[nodiscard]] std::string RowTitle(const Tab& tab) const;
    // The shown title when the field opened, and what has been typed since (nullopt: nothing).
    std::string rename_start_;
    std::optional<std::string> rename_typed_;
    // Tabs (by TabId value) the agent's current task has worked with; they do not sleep.
    std::unordered_set<std::uint64_t> agent_task_tabs_;
    [[nodiscard]] bool AgentTaskUses(TabId tab) const;
    void NoteAgentTaskTab(TabId tab);
    // The tabs each "Collect from tabs" prompt names.
    std::map<std::string, std::vector<TabId>> collect_tabs_;
    // On from the moment a Research turn is sent until another kind of message goes to the agent,
    // so a call that arrives after the run ended or was stopped is still held to the rule.
    bool research_read_only_ = false;
    std::uint64_t research_runs_ = 0;
    // Which downloads from a research tab are the person's own.
    PersonDownload person_downloads_;
    bool space_icon_picker_scheduled_ = false;
    bool ui_tasks_enabled_for_test_ = true;
    std::size_t space_icon_picker_shows_ = 0;
    std::size_t space_menu_shows_ = 0;
    // Session persistence counters are test bookkeeping only.
    std::size_t session_save_requests_ = 0;
    bool closing_plan_after_confirmation_ = false;
    // Why the last plan action was refused (depth limit, agent busy); empty when none.
    std::string plan_notice_;
    std::function<bool(std::string)> agent_send_for_test_;
    std::function<bool(std::string_view, std::string_view, std::string_view)>
        plan_close_confirmation_for_test_;
    // The research task in flight: what was asked, the space the agent was told
    // to create, and how many turns had ended before the prompt went out.
    struct ResearchTask {
        std::string question;
        std::string space_name;
        std::uint64_t turns_ended_before = 0;
        // The plan was proposed and nothing runs until the person approves it. The next turn
        // is the one a Run starts, so turns_ended_before is reset to the current count.
        bool awaiting_approval = false;
        // The turn in flight is a Run of the approved plan (see SendPlanTurn).
        bool plan_approved = false;
        // The queue task this research runs as ("" when none, as in tests that set it directly).
        std::string task_id;
        // Stop arrived while the turn was open: whatever that turn ends with is the end of
        // the research (a cancel the agent did not honor in time must not wait for approval).
        bool stopped = false;
    };
    std::optional<ResearchTask> research_;
    bool research_finish_posted_ = false;
    bool full_agent_ = false;
    int agent_acting_ = 0;
    agent::AgentSession::Dispatcher project_dispatch_for_test_;
    std::size_t attach_count_ = 0;
    // The plan on show was proposed and the person has not approved it (set when it starts to
    // wait, cleared by an approving Run); a cancelled wait keeps it so Retry cannot start a run.
    bool plan_unapproved_ = false;
    std::size_t view_swap_count_ = 0;
    bool view_swap_pending_ = false;
    std::optional<std::uint64_t> view_swap_pending_generation_;
    std::optional<std::uint64_t> fallback_timer_generation_;
    std::optional<std::uint64_t> uncreated_fallback_generation_;
    // The tab views in the content slot (one, or two in split view), as last attached. Every
    // replacement advances the generation so delayed work cannot act on a newer attachment.
    std::vector<AttachedView> attached_views_;
    std::optional<ViewSwapClock::time_point> view_swap_time_for_test_;
    bool attached_view_for_test_ = false;
    ResearchStatus research_status_;
    // The report whose text the agent session's conversation already holds.
    std::string report_in_session_;
    ReportState reports_;
    std::filesystem::path reports_path_;
    // Empty when nothing is persisted: then no tab is ever archived.
    std::filesystem::path archive_path_;
    TabArchive tab_archive_;
    TabArchiveHold archive_hold_;
    std::size_t archived_for_notice_ = 0;
    std::vector<AgentCommand> agent_commands_ = DefaultAgentCommands();
    std::filesystem::path agent_commands_path_;
    bool agent_commands_damaged_ = false;
    // The last save or delete a page asked for, so that page can close its form or show why not.
    std::string agent_command_request_;
    std::string agent_command_error_;
    std::string command_fixture_;  // dev capture only: "list" or "form"
    AddressBarModel address_bar_model_;
    std::unique_ptr<BrowserChrome> chrome_;
    std::unique_ptr<SearchPalette> search_palette_;
    std::unique_ptr<SuggestionOverlay> suggestion_overlay_;
    AddressSuggestionList suggestions_;
    // The field text the rows and the history answer belong to.
    std::string suggestion_query_;
    // Site search (site_search.h): the chip with the text Tab replaced and the tab it was made
    // on, and the site the typed text names while there is no chip.
    struct SiteSearchChip {
        const SiteSearchSite* site = nullptr;
        std::string typed;
        std::optional<TabId> tab;
    };
    std::optional<SiteSearchChip> site_search_;
    const SiteSearchSite* site_search_hint_ = nullptr;
    void PresentSiteSearch();
    void DropSiteSearch();
    // Bumped whenever older history answers stop counting.
    std::uint64_t suggestion_request_ = 0;
    std::vector<HistoryResult> suggestion_history_;
    std::unique_ptr<CommandPaletteView> command_palette_;
    std::unique_ptr<SpaceRenameOverlay> space_rename_overlay_;
    std::unique_ptr<PeekOverlay> peek_;
    TabSleepPolicy sleep_policy_;
    std::unordered_map<std::string, SleepProbe> sleep_probes_;
    // "Is anything still playing", per audible tab (browser_window_sound.cc). The token is the
    // document's, so a busy page may answer late.
    struct SoundQuestion {
        std::string token;
        int browser_id = 0;
        bool answered = false;  // by the main frame, this round
        bool playing = false;   // by any frame, this round
    };
    std::unordered_map<std::uint64_t, SoundQuestion> sound_questions_;
    bool sound_round_scheduled_ = false;
    void ScheduleSoundRound();
    void AskSound(const Tab& tab);
    void StartSoundDocument(Tab& tab);
    // False when the console message is not a sound answer.
    bool HandleSoundMessage(CefRefPtr<CefBrowser> browser, const std::string& text);
    // Identifiers of browsers given up on purpose: their OnBeforeClose is neither a tab teardown
    // nor, during shutdown, the window's final close.
    std::unordered_set<int> retired_browser_ids_;
    RetiredPages<CefRefPtr<CefBrowserView>> retired_pages_;
    // Retired pages that still show their document and must not.
    std::vector<CefRefPtr<CefBrowser>> pages_to_empty_;
    // Destroying a browser with a JavaScript dialog crashes CEF, and CEF does not say when its own
    // dialog closes. A page that has shown one is emptied first (a navigation closes the dialog)
    // and kept until it has a new document.
    std::unordered_set<int> dialog_browser_ids_;
    std::unordered_set<int> awaiting_blank_ids_;
    // Quitting waits this long for those pages before it destroys them anyway.
    static constexpr int kDialogCloseWaitMs = 2000;
    bool close_waits_for_dialogs_ = false;
    bool close_dialog_deadline_passed_ = false;
    bool sleep_tick_scheduled_ = false;
    // Find in page (browser_window_find_reader.cc). The bar belongs to one tab: switching tabs
    // closes it.
    FindBarModel find_model_;
    std::unique_ptr<FindBarOverlay> find_overlay_;
    std::unique_ptr<PermissionPrompts> permissions_;
    std::unique_ptr<PermissionCardOverlay> permission_card_;
    // The system's own permission, asked before a page is told yes. A window sets the real one.
    SystemMedia system_media_ = [](bool, bool, const std::function<void(bool)>& done) {
        done(true);
    };
    // Whether the system refuses Island the device. A window sets the real one.
    std::function<bool(PermissionKind)> system_blocks_ = [](PermissionKind) { return false; };
    std::optional<std::chrono::steady_clock::time_point> last_agent_action_;
    std::optional<TabId> find_tab_;
    // The ⌘/ cheatsheet card; its overlay exists only while it is shown.
    std::unique_ptr<CheatsheetOverlay> cheatsheet_;
    std::filesystem::path icon_resource_root_;
    // Reader view, per tab. The session records where the reader document came from and which
    // data: URL it is, so the window can tell when the tab is showing it (also after Back and
    // Forward) without storing the document twice.
    struct ReaderSession {
        std::string origin_url;
        std::string token;
        std::size_t url_hash = 0;
        std::size_t url_size = 0;
    };
    std::map<TabId, ReaderSession> reader_sessions_;
    SidebarState sidebar_state_;
    bool start_surface_ = false;
    NavigationObserver* navigation_observer_ = nullptr;
    ChromeObserver* chrome_observer_ = nullptr;
    ChromeSnapshot chrome_snapshot_;
    AddressIndicators address_indicators_;
    CefRefPtr<CefWindow> window_;
    std::vector<Space> spaces_;
    std::size_t active_space_index_ = 0;
    // Monotonic source of "Space N" display names so removals never produce a
    // duplicate name later.
    std::uint32_t created_space_count_ = 1;
    // The active tab's page title last projected into the collection rows, so
    // title-only navigation changes avoid rebuilding both collections.
    std::string projected_page_title_;
    bool browser_was_created_ = false;
    bool closing_ = false;
    bool address_focus_ring_suppressed_ = false;
    AddressFocusRepaint address_focus_repaint_ = AddressFocusRepaint::kNone;
    bool message_loop_quit_ = false;
    // False for the smoke run and the headless test seam: the session file is
    // neither read at startup nor written on clean quit.
    bool persist_session_ = true;
    // Set only by --island-dev-display.
    std::optional<CefRect> background_bounds_;
    std::filesystem::path session_path_;
    std::filesystem::path chosen_backup_;
    std::optional<RestoreSummary> restore_summary_;
    std::string backup_status_;
    bool backup_dialog_open_ = false;
    BackupPathChooser backup_path_chooser_for_test_;
    BackupPathChooser restore_path_chooser_for_test_;
    std::filesystem::path web_data_root_;
    bool session_loaded_for_web_data_ = true;
    SessionSaveScheduler session_save_scheduler_;
    std::optional<SessionError> session_load_error_;
    std::optional<SessionSaveScheduler::Clock::time_point> session_save_time_for_test_;
    std::size_t session_dirty_marks_ = 0;
    bool session_save_task_pending_ = false;
    // U6 split view: first pane's share of the content width. A window-level
    // transient (the design calls a split a view arrangement, not persisted
    // state; the pairing itself persists through the session file).
    double split_ratio_ = BrowserChrome::SplitRatioDefault();
    // Welcome flow state. prefs_ keeps the fresh-install defaults in the
    // headless/no-persistence shapes, which never touch the prefs file.
    PrefsState prefs_;
    Keymap keymap_ = Keymap::Defaults();
    // In-memory until the persisted path is set in the constructor (headless and smoke shapes
    // never touch bookmarks.json).
    BookmarkStore bookmarks_;
    // Virtual ("phantom") favorite tabs: live Tabs kept outside spaces_, one per favorite that has
    // been activated, keyed like their session records. Their TabIds are fresh each run.
    std::map<FavoriteTabKey, Tab> virtual_tabs_;
    FavoriteTabRegistry favorite_tabs_;
    DisplayedTabModel displayed_tabs_;
    // The last failed bookmark mutation (or the load problem) and how to run it again. A null retry
    // means the status cannot be retried, only dismissed.
    struct FailedBookmarkMutation {
        std::string message;
        std::function<BookmarkResult()> retry;
    };
    std::optional<FailedBookmarkMutation> failed_bookmark_mutation_;
    // The success notice of the last bookmark change that has one (a reorder announces its new
    // place). Any later mutation or a dismiss clears it, and it never coexists with a failure.
    std::optional<std::string> bookmark_notice_;
    // Transient page feedback (such as an unsupported saved URL or import outcome). It never
    // replaces the durable mutation status above, because that status may carry Retry.
    void RequestHistoryList();
    void FinishHistoryDeletion(bool ok, std::string done);
    struct BookmarksPageStatus {
        std::string kind;
        std::string message;
    };
    std::optional<BookmarksPageStatus> bookmarks_page_status_;
    // The local library's transient filter is deliberately not persisted in the session.
    std::optional<std::uint64_t> selected_bookmark_folder_;
    std::unique_ptr<HistoryRecorder> history_;
    std::unique_ptr<WelcomeFlow> welcome_;
    // Agent integration: the MCP tools endpoint and its DevTools bridge.
    // Created in OnWindowCreated for persisted (non-smoke) windows only.
    std::unique_ptr<WindowAgentHost> agent_host_;
    AddressValidator address_validator_;
    // The sidebar agent: its panel view and the ACP session behind it.
    std::unique_ptr<LocalPage> agent_panel_;
    std::unique_ptr<LocalPage> overview_page_;
    ProjectRuns project_runs_;
    std::string overview_project_;
    std::string focus_task_;
    std::unique_ptr<LocalPage> history_page_;
    // What the History page shows. `history_request_` drops answers for an older search.
    std::string history_query_;
    std::size_t history_limit_ = 0;
    std::uint64_t history_request_ = 0;
    // Tells the kept page that it was opened anew.
    std::uint64_t history_openings_ = 0;
    std::vector<HistoryResult> history_entries_;
    bool history_has_more_ = false;
    bool history_loading_ = false;
    std::string history_message_;
    bool history_message_is_error_ = false;
    std::unique_ptr<LocalPage> bookmarks_page_;
    std::optional<LocalPageKind> internal_page_;
    // Set while an overview action mutates tabs, so the re-attach that
    // follows keeps the overview on screen instead of the active tab.
    bool keep_internal_page_ = false;
    bool show_internal_page_ = false;
    // A one-shot notice for the Settings page (import results, errors).
    std::string settings_message_;
    std::string import_status_;
    std::function<std::optional<std::filesystem::path>()> arc_file_chooser_for_test_;
    // A recorded chord that is already taken, waiting for Replace or Cancel
    // in Settings → Shortcuts.
    struct ShortcutConflict {
        KeyAction action;
        KeyBinding binding;
        KeyAction holder;
    };
    std::optional<ShortcutConflict> shortcut_conflict_;
    std::unique_ptr<agent::AgentSession> agent_session_;
    std::optional<AgentContextChip> context_chip_;
    // Agent work runs one task at a time from this queue (see src/agent/agent_task_queue.h).
    // Queue IDs are local to the current process. Do not write them to session.json.
    std::map<std::string, std::pair<SpaceId, std::string>> project_tasks_;
    agent::AgentTaskQueue agent_queue_{
        [this](const agent::AgentTask& task) { StartQueuedTask(task); }};
    // The task whose prompt the session accepted; its turn end is reported with this id.
    std::string in_flight_id_;
    // The in-flight task is a chat turn (reported by the window); research reports itself. Kept
    // beside the id because "Clear finished" can drop the task from the list.
    bool in_flight_is_chat_ = false;
    // A task the queue started while a turn ran outside it (plan continuation): it is sent when
    // that turn ends.
    std::optional<agent::AgentTask> deferred_task_;
    std::optional<bool> agent_busy_for_test_;
    bool turn_finish_posted_ = false;
    bool queue_waiting_ = false;
    std::string waiting_id_;   // the task OnWaiting(…, true) was last sent for
    std::string start_error_;  // why the last StartQueuedTask failed
    // Transcript items before the live task's prompt, so older plans are not its progress.
    std::size_t task_items_base_ = 0;
    std::size_t reported_done_ = 0, reported_total_ = 0;
    bool queue_fixture_ = false;
    std::vector<PendingConfirmation> pending_confirmations_;
    std::chrono::seconds confirmation_clock_offset_{0};
    bool confirmation_timer_armed_ = false;
    // Provider availability (see ProviderStatuses) and its test override.
    mutable std::optional<std::vector<agent::AgentProviderStatus>> provider_statuses_;
    mutable std::chrono::steady_clock::time_point provider_statuses_at_;
    std::optional<std::vector<std::filesystem::path>> agent_search_dirs_for_test_;
    // The Settings section requested by ShowSettingsSection; its sequence tells the page a
    // request is new even when the section name repeats.
    SettingsFocus settings_focus_;
    std::string settings_page_url_;
    std::unique_ptr<update::Updater> updater_;
    CefRefPtr<CefContentBlocker> content_blocker_;
    // Most recent closed tabs, newest last (reopenable URLs), capped at
    // kClosedTabLimit.
    // The address, and whether the tab asked again before using a saved Allow.
    std::vector<std::pair<std::string, bool>> closed_tab_urls_;
    ClipboardWriter clipboard_writer_ = CopyTextToClipboard;
    RareIconRoll rare_icon_roll_;
    std::optional<std::filesystem::path> export_path_for_test_;
    // Bumped to open the Collect sheet (the page opens it when the number changes).
    std::uint64_t collect_sheet_seq_ = 0;
    // Turns the session had ended when the in-flight collect turn was sent.
    std::uint64_t collect_turns_before_ = 0;
    // Dev capture only: the report whose Export menu the collection fixture opens on load.
    std::string report_fixture_menu_id_;
    bool agent_panel_render_scheduled_ = false;
    // The window's current width in DIP; the snapshot's rail/content split is
    // derived from it (the agent panel column is not part of either).
    int window_width_dip_ = 1440;
    int window_height_dip_ = 900;
    // The space color the chrome is currently tinted with; a space switch
    // re-tints when it changes.
    std::optional<std::uint32_t> tinted_space_color_;

    DownloadGuard downloads_;
    // What the downloads card lists, until Island quits.
    DownloadList download_list_;
    std::unique_ptr<DownloadsCardOverlay> downloads_card_;
    // Set while the toolbar's Downloads button is being handled.
    bool downloads_button_pressed_ = false;
    // The pages that started downloads, to notice the ones that have since closed (Peek too).
    std::map<int, CefRefPtr<CefBrowser>> download_browsers_;
    // Destroys a page its tab no longer holds. With `keep_downloads`, a page with a running
    // download is emptied and muted, and goes when the download is over.
    void RetirePage(CefRefPtr<CefBrowser> browser, CefRefPtr<CefBrowserView> view,
                    bool keep_downloads);
    void ScheduleRetiredPageRelease();
    void ReleaseRetiredPages();
    // The browser has a new document or no renderer, so no dialog of the old one is left.
    void ForgetDialog(int browser_id);
    [[nodiscard]] bool HoldCloseForDialogs();
    [[nodiscard]] bool IsInWindow(const CefRefPtr<CefBrowserView>& view) const;
    [[nodiscard]] bool AwaitsBlank(const CefRefPtr<CefBrowserView>& view) const;
    void RetirePeekPage(CefRefPtr<CefBrowser> browser, CefRefPtr<CefBrowserView> view) override;
    std::unique_ptr<CloseCardOverlay> close_card_;
    // browser_window_dialogs.cc
    [[nodiscard]] bool AskToLeavePage(CefRefPtr<CefBrowser> browser, bool is_reload,
                                      CefRefPtr<CefJSDialogCallback> callback);
    [[nodiscard]] bool PageDialogWaits(const PageDialog& dialog) const;
    [[nodiscard]] std::optional<int> DialogBrowserToShow() const;
    [[nodiscard]] bool MayPromptTakeKeyboard(int browser);
    void TakeKeyboardFromPageCard();
    void OnPageDialogPressOutside(CefPoint point) override;
    void PressedOutsidePageCard(CefPoint point);
    void RefreshPageDialog();
    void AnswerPageDialog(int browser, std::uint64_t serial, bool ok, std::string input, bool stop);
    [[nodiscard]] bool DismissShownPageDialog();
    void ShowCertificateError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                              const std::string& url, int error);
    [[nodiscard]] bool HasCertificatePage(int browser, const std::string& url);
    PageDialogs page_dialogs_;
    // browser_window_site_requests.cc
    void AskForPassword(CefRefPtr<CefBrowser> browser, PageDialog dialog, std::string url,
                        CefRefPtr<CefAuthCallback> callback);
    void EndPasswordRequest(int browser, std::string url);
    [[nodiscard]] bool AgentActedRecently(CefRefPtr<CefBrowser> browser);
    [[nodiscard]] std::vector<const Tab*> TabsOnScreen() const;
    void AskToOpenLinkLater(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                            const std::string& url);
    void AskToOpenLink(CefRefPtr<CefBrowser> browser, std::string site, std::string url);
    [[nodiscard]] bool MayAskFor(CefRefPtr<CefBrowser> browser) const;
    void AskSite(CefRefPtr<CefBrowser> browser, PageDialog dialog, CefRefPtr<SiteReply> reply);
    std::map<int, std::string> navigating_origin_;
    // The Peek card's page, to forget it when the card closes.
    std::optional<int> peek_page_;
    std::unique_ptr<PageDialogOverlay> page_dialog_card_;
    // By browser: the address and page to serve once. Read on the IO thread.
    std::mutex cert_pages_mutex_;
    std::map<int, std::pair<std::string, std::string>> cert_pages_;
    // Set while the card waits for its answer.
    std::optional<CloseQuestion> question_;
    std::size_t unsaved_pages_ = 0;
    bool close_agreed_ = false;
    // Close requests whose pages have not all answered.
    struct Probing {
        CloseQuestion question;
        std::size_t waiting = 0;
        std::size_t unsaved = 0;
    };
    std::map<int, Probing> probing_;
    int last_probe_ = 0;
    DevToolsBridge unsaved_bridge_;
    std::function<bool(TabId, std::function<void(bool)>)> unsaved_probe_for_test_;
    CloseCardText close_card_text_;
    [[nodiscard]] std::size_t DownloadsAtStake(const CloseQuestion& question);
    // Gives up the downloads started in `space`.
    void StopDownloads(std::uint64_t space);
    // To cancel a download, by browser and download id.
    std::map<std::pair<int, std::uint32_t>, CefRefPtr<CefDownloadItemCallback>> download_callbacks_;
    // The tabs of `space`, or of the whole window.
    [[nodiscard]] std::vector<TabId> TabsOf(std::optional<SpaceId> space) const;
    void SendUnsavedProbe(int probe, TabId id);
    // True with the card shown.
    [[nodiscard]] bool AskIfNeeded(CloseQuestion question, std::size_t unsaved);
    // Delays the second close request that confirms, as the card's own buttons are delayed.
    PressGate close_gate_;
    bool close_answer_pending_ = false;
    std::optional<bool> close_card_shown_for_test_;
    int close_card_fronted_ = 0;
    // Only the question itself brings the window forward, not a later change of its text.
    void BringForwardForCloseCard();
    [[nodiscard]] bool ShowCloseCard(std::size_t downloads);
    void EndCloseQuestion();
    void RefreshCloseQuestion();

    IMPLEMENT_REFCOUNTING(BrowserWindow);
    DISALLOW_COPY_AND_ASSIGN(BrowserWindow);
};

}  // namespace island

#endif  // ISLAND_BROWSER_WINDOW_H_
