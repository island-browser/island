<!-- Parent: ../AGENTS.md -->

# Tabs, spaces, sleep, peek and research

## Files

### `tab.{h,cc}`, `tab_id.h`

Move-only tab model identified by `TabId`, holding the per-tab `CefBrowserView`/`CefBrowser` seam and the Settings-document-ready bit that clears on navigation/view replacement

### `space.{h,cc}`, `space_icon.h`

Named, colored space with an optional validated Lucide icon id, ordered tabs, active selection, `SplitPairing`, and the space's `CefRequestContext`. `space_icon.h` owns `kSpaceIconChoices` (24 ids; `rare_space_icons.h` holds the six rare ones) and `SpaceIconPaletteCommands()`

### `tab_sleep_policy.h`, `peek_state.h`

CEF-free models: tab sleep decisions (injected clock, per-tab last-active time, exclusions as inputs; `Expired` for the timed sweep, `AllEligible` for "Sleep inactive tabs now") and the peek card's state (open/replace/close/open-as-tab/Escape, generation counter for stale callbacks)

### `link_open_policy.{h,cc}`, `peek_layout.h`

CEF-free decisions: `DecideLinkOpen(disposition, user_gesture)` → `kPeek` / `kForegroundTab` / `kReject` for every page new-tab open (table in the header); `PeekCardBounds` sizes the card from the content area (80% by 85%, centered, minimums 360 by 280 DIP)

### `peek_overlay.{h,cc}`

The peek card: an overlay of the one `CefWindow`, created in `Open` and released in `Close` (see `overlay_lifetime.h`), covering only the card, holding a title bar and its own `CefBrowserView` with its own client (popups load in the card, Escape claimed in `OnPreKeyEvent`)

### `browser_window_research.cc`, `research_prompt.{h,cc}`, `report_store.{h,cc}`

Research mode in `BrowserWindow` (start, cancel and finish, the Plan hub, the Report tab with save/copy/continue/export); the CEF-free prompt, research space name and report extraction; and the Reports list persisted as `reports.json` (schema 2: each report has a `kind`, "research" or "collection"; version 1 loads as research)

### `plan_dev_fixture.h`

The developer capture's sample research plan (`--island-dev-actions=plan_fixture`), kept equal to the test fixture by a unit test

### `pages/plan.html`, `pages/report.html`, `pages/markdown.js`

The Plan tab's graph and list page, the Report tab page (its view drops a first H1 that repeats the report title; Copy and Export keep it), and the shared safe Markdown renderer both use (inlined where a page carries `// @@ISLAND_MARKDOWN@@`)

### Tab sleep and peek

- **Sleeping a tab** (`BrowserWindow::SleepTab`): set the model first (startup URL = committed web URL, saved scroll, `sleeping`), then `Tab::SetBrowser(nullptr)`/`SetBrowserView(nullptr)`, then `RetirePage` (which navigates such a page only because `OnSetFocus` cancels CEF's focus request for a view with no window; a page that showed a dialog waits for a new document; quitting waits up to 2 s for it). The order is load-bearing: `OnBrowserDestroyed` runs `DetachChromeAndObservers()` for any browser it can still map to a tab. The retired browser's id goes into `retired_browser_ids_` so its `OnBeforeClose` is never read as the window's final close during shutdown. Waking is `EnsureTabBrowserView`; scroll is replayed from `OnLoadEnd`.
- **The probe** (`SleepProbeScript`) answers scroll offset, unsaved input and playing media in one console message `\x01island-sleep:<token>:x,y,dirty,playing`, accepted only with a live token from the probed browser (500 ms timeout) and routed before the start-page bridge. Iframes are not inspected.
- **The sound check** covers sound the probe cannot see (Web Audio, a detached `Audio`, a frame). `CefAudioHandler::GetAudioParameters` is used only as the sign that a tab became audible; it returns false, so nothing is captured. It runs the same script with a 10 s limit. A playing element in the main page leaves the tab to the probe; no playing element, or no answer, sets `Tab::unexplained_sound`, which keeps the tab awake until its main frame starts loading another page. A sleep probe that answers while a sound check is pending does nothing that round.
- **Link opens** go through `DecideLinkOpen` (link_open_policy.h) in `OnBeforePopup` and `OnOpenURLFromTab`; `HandleLinkOpen` runs the result. Only an explicit gesture opens anything: Cmd/Ctrl+click or middle-click (`NEW_BACKGROUND_TAB`) → Peek (CEF reports both alike, so middle-click peeks too); Shift+click (`NEW_WINDOW`) and a plain target=_blank or a gestured window.open (`NEW_FOREGROUND_TAB`) → `OpenLinkTab(url)`, which calls `AddTabToActiveSpace(url, TabPlacement::kAfterActive)`: the tab goes after the current tab's group and is selected. Popups with window features and gesture-less opens are rejected. CEF's popup callbacks carry no modifier flags, so the disposition is the modifier.
- **Capture and agent tabs** stay awake. `OnMediaAccessChange` sets `Tab::capturing`; `Tab::SetBrowser` clears it. `AgentTaskUses` covers the tabs the live task touched (`NoteAgentPageCall`, `NoteAgentAction`), the agent's current page and a research's branch pages; `StartQueuedTask` resets the set. A "Collect from tabs" task also holds its chosen tabs from the moment it is queued. The idle time starts when the tab stops being busy (`ExpiredSleepTabs`, `browser_window_sleep.cc`). An outside MCP client without a queued task is not covered.
- **Peek** entry points: the Cmd/Ctrl+click (and middle-click) decision above, the context-menu item `Open in peek` (`MENU_ID_USER_FIRST`), and the agent's "Summarize linked page" (`DeferPeek`). Opening is deferred one UI task. An open card takes the neutral overlay focus ring (`OverlayFocusRingShown`). The card's size comes from `PeekCardBounds` on every content-bounds update. Escape reaches the card through the `Stop Loading (Escape)` menu item (`CanStopLoadingWithEscape`) and the card's own key handler. Selection changes close the peek. Dev actions: `peek:<url>`, `sleep_tabs`, `sleep_report`, `wait:<s>`; with `--island-dev-keep-open`, SIGUSR1 saves another capture and SIGUSR2 logs tab/sleep/peek state.

## Research tabs and the Plan hub

- Research source tabs use `Tab::group_parent`. `StartResearch` makes the research space itself
  (`OpenResearchSpace`: the newest space with the question's name, else a new one whose only tab
  is the Plan hub, so the view swaps once) and the research prompt no longer asks the agent to
  create one. `OpenAgentTab` appends the page as a child and activates it
  (`AppendPlanChildTab(..., activate=true)`) so the agent's page tools find a live browser: one
  swap per MCP call. If the person has switched to another space, the page instead opens as a
  background child in the Plan's space and does not move their selection. Never swap the content
  view twice in one turn: that crashed CEF a few
  seconds later. The dev fixture appends background children (`activate=false`, no browser until
  first shown; their `Tab::DisplayTitle` is the host (the full address stays in the agent's `url`) and `EffectiveUrl` saves the startup
  URL). Children sit right after the Plan tab's last child; a pinned Plan's children start the
  unpinned tabs, so the pinned group stays whole (`Space::AppendChildTab`). `NormalizeGroups`
  re-places a parent's children behind it after moves, pinning and restore; only the child the
  person dragged away is ungrouped. An ordinary tab dropped inside a child run lands after the
  complete run, and `MoveTab` reports whether its final position changed. `BrowserWindow` maps
  the running `BuildPlanGraph` node id to the opened `TabId`. `NavigateTab` and the agent's
  back/forward/reload refuse the Plan tab
  (`IsPlanTabIndex`; `IsAgentPrivilegedTab` also refuses Settings for the agent's targets). The sidebar draws a branch kicker line (`kTabGroupKicker`) above each run;
  every row keeps the fixed row height. Closing the Plan tab while `research_` is active is
  deferred to the in-content Stop / Keep running confirmation, or stops the research at once when
  the page has no live frame; removing the Plan's space stops the research (no dialog).
