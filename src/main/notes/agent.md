<!-- Parent: ../AGENTS.md -->

# The window side of the agent

## Files

### `window_agent_host.{h,cc}`, `devtools_bridge.{h,cc}`, `agent_navigation.{h,cc}`

`AgentBrowserHost` implementation behind the MCP tools in `src/agent/` (tabs, spaces, page text/screenshot via DevTools)

### `browser_window.cc` (confirmations)

`ShowConfirmation`/`AnswerConfirmation` keep pending agent confirmation cards in the window (120 s timeout via a 1 s UI timer, cancelled on shutdown, Stop/new chat and when the card's tab closes, moves or its space is left; the card never opens the panel or takes focus; the HTTP handler budget `kHandlerTimeoutSeconds`=150 exceeds the card timeout); panel state key `confirmations`, panel message `confirm`, settings message `remove_trusted_site`; legacy Agent icons carry a 6 DIP `warning_text` amber badge while Native has its one readable footer status dot (`BrowserChrome::SetAgentNeedsYou`); dev action `agent_fixture:confirm`

### `browser_window.cc` (task queue)

`agent_queue_` (`src/agent/agent_task_queue.h`) runs agent work one task at a time: `SubmitAgentPrompt` and `StartResearch` enqueue, `StartQueuedTask` (the StartFn) sends and records `in_flight_id_`, `CheckInFlightTurn`/`FinishPostedTurn` report chat turn ends (posted, since the session is inside its handler), research reports from `CompleteResearch`, `SyncQueueWaiting` is the edge-triggered OnWaiting (cards or research awaiting approval; a research waiting for approval reports no turn end, Run is the same task), `StopAgentTask` cancels then `StopCurrent` (turn open) or `StopCurrentAndAdvanceNow`, `AbandonInFlightTurn` for new chat/agent switch/teardown; panel state key `tasks`, messages `task_move`/`task_remove`/`task_stop`/`tasks_clear_finished`; `AgentButtonLabel` (browser_chrome.cc); palette command `agent_tasks`; dev action `agent_fixture:queue`

### `agent_context.{h,cc}`

CEF-free "ask the agent about this": `BuildAgentContext` (page title, URL and selection in tags labelled as web content, selection clipped to 4096 bytes), `BuildLinkAgentContext` (a link the agent reads in its own background tab), `AgentContextMenuItems` (the page context menu's agent items and their `kAgentMenu*` offsets), `ClipUtf8` / `EscapeUntrusted` / `UntrustedTitle`

### `collect_prompt.{h,cc}`, `table_export.{h,cc}`

"Collect from tabs": the CEF-free prompt that lists the chosen tabs as untrusted web content and asks for one table between the Research report markers; `FirstMarkdownTable` reads a report's table (link cells become URLs, with a title column when the texts differ) and `TableToCsv` / `TableToJson` export it. CSV cells that start with `= + - @` TAB or CR get a leading quote (formula neutralization); JSON keys de-duplicate with ` 2`, ` 3`. The sheet sends `{index, url}` per checked tab and `CollectFromTabs` takes a choice only while the active space still has its URL (`CollectChoice` in `collect_prompt.h`). Sent by `CollectFromTabs` as a `kCollect` task whose context is the prompt; `FinishCollectTurn` stores the table before the queue moves on. Panel state key `collect`, message `collect`; dev actions `agent_fixture:collect` and `report_fixture:collection`

### `dev_capture.{h,cc}` (agent fixtures)

Developer capture fixtures for the agent panel, each a dev action: `agent_fixture:confirm` (a confirmation card), `agent_fixture:queue` (one running and two queued tasks), `agent_fixture:quote` (a page chip and a quote chip), `agent_fixture:collect` (the Collect sheet), `agent_fixture:thread` (a sample conversation: a user message with a page chip and long quote, three tool rows (two done, one failed, one long MCP-prefixed name), a Markdown reply, and one queued message; `ShowThreadFixtureForDev` feeds the session through `AgentSession::AddDevUserPrompt` / `ApplyDevEvent`, so no agent starts), `agent_fixture:article` (one finished question about a tides article with the panel reading Idle, through `AgentSession::SetDevReady`; the README picture). `main_mac.mm` maps the names to `IslandApp::Show*Fixture` through the `kAgentFixtures` table; add a fixture there and to this list. Captures with a fresh HOME open on the Welcome sheet, which covers the page: write a valid `prefs.json` with `"onboarding_completed":true` and a `theme` string in the capture HOME (under `Library/Application Support/Island/`) before the run, or the sheet stays on top. The status pill can read "Not running" while a fixture task shows Running; the fixtures never start an agent. The palette capture `palette_query:<text>` (`main_mac.mm` → `IslandApp::ShowCommandPaletteWithQueryForDev` → `CommandPaletteView::SetQueryForDev`) opens ⌘K with the text typed in; it is how the bookmark rows are captured with a matching query.

## Providers

- The agent panel and Settings share one provider contract built by `BrowserWindow`
  (`AgentProvidersStateJson`): `provider`, `providers[{id,name,description,command,executable,
  available,install,install_command,docs}]`, `command` (custom), `env_override`, `env_command`.
  Page messages: panel `set_provider {id}` / `open_settings` / `start {command?}`; Settings
  `set_agent_provider {id}` / `set_agent_command {command}` / `open_agent_docs {id}`. Availability
  is re-detected at most every 5 s and whenever the panel or Settings opens.

### Agent extension points (window side)

The agent kernel's own extension points (gate rules, gated tools, task kinds) are in
`src/agent/AGENTS.md`, "Extension points". The three below live in the window.

**A new context-menu ask** (`agent_context.h`, `agent_context.cc`, `browser_window.cc`):
1. Add `inline constexpr int kAgentMenu<Name> = N;` to `agent_context.h`. Start at 4: offset 0 is
   "Open in peek" (`MENU_ID_USER_FIRST`), and every offset is added to `MENU_ID_USER_FIRST`.
2. Add the item to `AgentContextMenuItems`, with its condition (`has_agent`, `has_selection`,
   `has_link`). Selection items need a web page; `RunAgentMenuCommand` refuses the rest too.
3. Handle the offset in the `switch` of `BrowserWindow::RunAgentMenuCommand`. Build the prompt, and
   the context with `BuildAgentContext` or `BuildLinkAgentContext`, then call `AskAgent(prompt,
   context)`, which opens the panel and enqueues a `kAsk` task. Page text reaches the prompt only
   through `ClipUtf8`, `EscapeUntrusted` and `UntrustedTitle`.
4. To offer it in the command palette too, add an entry to `PaletteCommands()` and a branch to
   `BrowserWindow::RunPaletteCommand`.
5. Tests: `tests/agent_context_test.cpp` for the items and the escaping; `BrowserWindowPages` tests
   for the path. The CEF menu model (`OnBeforeContextMenu`, `OnContextMenuCommand`) has no unit
   test, so click the item in a real window before release.

**A new export format** (`table_export.h`, `table_export.cc`, `browser_window_research.cc`, `pages/report.html`):
1. Add a pure converter `std::string TableTo<Format>(const Table&)` to `table_export.{h,cc}`. Follow
   `TableToCsv`: RFC 4180 quoting, and formula neutralization for spreadsheet formats (`TableToJson`
   does not neutralize).
2. In `BrowserWindow::ExportReport`, accept the format name, call the converter, and use the
   extension `"." + format`. `md` goes to `SaveReportToFile`; an unknown name is an error.
3. In `pages/report.html`, add a `role="menuitem"` button with `data-format` to `export-menu`. If the
   format needs a table, add its id to the list that disables the items when `has_table` is false.
4. Tests: `tests/table_export_test.cpp` for the converter; `BrowserWindowPagesTest.ExportMessageWritesTheChosenFormat`
   for the message path (it writes through `export_path_for_test_`).

**A new task kind**: see `src/agent/AGENTS.md`. In this directory the window touches it in
`BrowserWindow::StartQueuedTask` (send the prompt, set `in_flight_is_chat_`), in
`FinishInFlightTurn` if the kind needs a turn-end hook (as `FinishCollectTurn` does), and in the
kind switch of `BrowserWindow::TasksStateJson`.

## Tool targets

- Agent tool targets (`BrowserWindow::ResolveAgentTab`, `window_agent_host.cc`). In ordinary chat the
  agent works with the window the person sees: tab indices and calls without an index refer to the
  active space and its active tab (`browser_list_tabs` lists that space). While a research runs and
  no plan waits for approval (`ResearchOwnsAgent`), the agent works in the Plan's space: indices and
  the listing refer to it, `browser_open_tab` files pages into the Plan's group, and a call without
  an index acts on `agent_tab_id_`, the agent's most recent research page. That id is recorded for
  each research child and cleared when a research starts or ends. If the page is missing or closed,
  the tool errors and never falls back to the person's tab. Page tools need a live browser and never
  activate a page. A research page without a browser gets a `NoLivePageText` error that tells the
  agent to report the source unread, because activating it would move the person's view.
  `browser_navigate` and pinning change a page in another space in place; `browser_activate_tab`
  switches the person's space on purpose; `browser_close_tab` works only in the space on screen.

## The Agent row

- Native's Agent row (`kRailAgentButton`) has three views: the name (`agent_button_`, fitted by
  `FitAgentEntryName` to the room between the label and the status dot), the status dot and the
  keycap (`agent_keycap_`). `AgentEntryStatus` drives the dot: `AgentActivity` is `kIdle`,
  `kWorking` or `kNeedsYou`, and the status is refreshed from `RefreshAgentEntry`. The row's views
  are currently three focus stops; the meta and keycap labels should not be (review item M4, open).

A research only reads (`browser_tools_research.cc`). The window turns the rule on when a research turn is sent (`ResearchReadOnlyRun`) and off when another kind of message goes to the agent, not when the run ends. The toolbox keeps the run's own tabs (those its `browser_open_tab` created) and refused addresses, keyed by the run number. `Gate` asks the rule again just before acting. `CanDownload` asks `CancelsResearchDownload` for the tab, unless `PersonDownload` finds it is the person's own. A new tool must be placed in one of the rule's lists or be safe to allow.

## Commands

`agent_commands.{h,cc}` (CEF-free) holds the rules and `commands.json`; `browser_window_commands.cc` the window side. A file without `commands` means the list was never changed, so the defaults apply; an empty list means the person deleted them. A damaged file is renamed `commands.damaged-N.json` on the next save. Only what the person typed in the composer is expanded (`SubmitTypedAgentPrompt`), never a prompt from a menu, a page or an outside client. Panel and Settings state key `commands`, messages `save_command`/`delete_command`; dev actions `agent_fixture:commands` and `agent_fixture:command_form`.
