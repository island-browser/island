# Changelog

All notable changes to Island are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and Island uses
[Semantic Versioning](https://semver.org/spec/v2.0.0.html): while the version is
`0.x`, a minor bump marks a new feature set and may change behavior.

The version lives in the `VERSION` file. Bump it with
`python3 scripts/version.py bump minor` (or `major` / `patch`), which moves the
Unreleased notes under the new version. Merging a
version bump to `main` tags the commit `vX.Y.Z` automatically. Versions before
0.4.0 were never tagged; their entries are reconstructed from the git history.

## [Unreleased]

## [0.13.0] - 2027-01-02

### Added

- A downloads list. A button appears with the first download and opens the list, from Cmd/Ctrl+Shift+J
  too: progress, pause, resume, cancel and show in folder. It lasts until Island quits. Files are
  never opened from it.
- A tab that plays sound shows a speaker in the sidebar; click it to mute the tab without selecting
  it. Mute or Unmute Tab and Mute Other Tabs are in the command palette, and on macOS in the Tab
  menu. A muted tab stays muted until it is closed.
- Rename a tab: "Rename tab" in the command palette, or on macOS Tab > Rename Tab, then type in the
  sidebar row. An empty name brings the page's title back.
- Old tabs can move to an archive after a day, a week or a month without being shown (Settings > Tabs, off by default). The All tabs page lists them for 30 days, to search, restore or clear.
- Copy a clean link: "Copy clean link" and "Copy clean page link" in the page menu, and the
  "Copy clean tab URL" command (no shortcut by default). Known tracking parameters (`utm_*`,
  `fbclid`, `gclid`, `dclid`, `msclkid`, `yclid`, `mc_eid`, `igshid`) are left out; every other
  part of the address stays the same. The ordinary copy does not change. Copying works on macOS
  only for now; Windows and Linux copy is tracked in #92.
- Paste a list of addresses, one per line, each starting with `http://` or `https://`, into the
  address field and press Enter: each opens in its own tab. More than five asks first, and more
  than 30 opens nothing and says why.

### Fixed

- macOS and Linux: the window no longer freezes for a moment when an agent is stopped ("Stop waiting", "New chat"), and an agent that refuses to start is no longer left running. Each agent start gets its own key to the browser tools, and open permission cards close when the agent changes.
- All tabs, History and Bookmarks no longer open empty or out of date while a Settings tab is open.
- A tab that is using the camera or the microphone, or that the agent is working with, no longer
  goes to sleep.

## [0.12.0] - 2027-01-02

### Added

- macOS and Linux: your own agent commands. Type `/` in the agent panel to run one, save any sent message as a
  command, and edit them in Settings > Agent & tools. Three come ready: `/summarize`,
  `/compare-tabs` and `/fact-check`. They stay on your device and are part of backups. A damaged
  commands file is left out of a backup, with a notice, instead of failing it.
- Sites can ask for the camera and microphone. A card names the site, and Allow or Block is
  remembered for that site in that space; Not now saves nothing. Before this, every request was
  refused without a word. Settings lists the saved answers and removes them.
- A site protected by an HTTP password now asks for the name and password in a card. `mailto:` and `tel:` links open in the other program, after Island asks each time.
- macOS: search a site from the address field: type its name (`youtube`, `yt`, `github`, `wiki` and seven
  more), press Tab, then type the query and press Return.
- Suggestions under the address field while you type: open tabs, favorites, bookmarks and history
  from this device. Arrows select a row and Return opens it; the typed text is not sent anywhere.
- A History page: visits by day with search, forget one address, or clear everything (#111).
- Island's own cards for the messages a page shows (alert, confirm, prompt and leaving the page),
  headed with the site that asks, with a way to stop a page that keeps asking.
- A site with an invalid certificate shows a page that says why. There is no way past it.
- Print the page on screen (⌘P or Ctrl+P), or save it as a PDF from the command palette. On Linux,
  Print saves a PDF.
- On macOS, a page can go full screen: the sidebar and toolbar step aside, a short line names the
  site, and Escape brings them back.
- Expand the agent conversation across the window from the panel header, and return to the side
  panel with the same button.
- Cmd/Ctrl+S hides the sidebar altogether and brings it back; Cmd/Ctrl+B still folds it to the
  icon rail. The choice is remembered.
- Settings > Appearance > App icon: choose one of eight variations of the Island icon, or Automatic. It shows in the Dock, also after Island quits (macOS), or on the window and taskbar (Windows, Linux); shortcuts and Finder keep the default icon.
- An app icon on every platform (macOS `.icns` through `CFBundleIconFile`, Windows `.ico` in the
  installer, shortcuts and uninstall entry, Linux hicolor PNGs) and a designed macOS disk-image
  window: background picture, positioned icons, a volume icon and a "Drag Island to Applications" hint, built without a Finder
  session. The artwork is "Paper Relief"; `scripts/brand_icons.py install-concept` swaps it. A build
  made with Xcode 26 also carries a layered Liquid Glass icon.
  On Windows `island_browser.exe` carries it too.
- One in ten spaces you create gets a rare icon drawn for Island: an island, a lighthouse, a whale, a
  volcano, a message in a bottle or an octopus.

### Changed

- macOS: the menu bar has File, Edit, View, History, Tab and Spaces menus in place of one long
  Browser menu. The numbered-tab and alternate shortcuts still work without being listed.
- Arc and Graphite looks: favorites are a row of tiles at the top of the sidebar, the space's icon
  and name head its tabs, and the spaces are icons at the bottom with New Space to their right.
- Arc and Graphite looks: with more spaces than the row holds, it shows the ones around the active
  space, and an arrow at either end leads to the rest.
- Settings lists its sections in a row at the top instead of a second sidebar next to Island's own.
- In the Native look the sidebar and the toolbar are one colour, with no seam between them.
- Certificate checks are strict in every space.
- macOS and Linux: a research only reads. Island refuses its own tools that type, press buttons, run scripts or
  otherwise change a site, follows plain links only, and changes pages only in the tabs the research
  opened. Downloads from those tabs are cancelled, except most files you click
  yourself. The agent program's own tools are not covered, and a plain visit can still change
  something on some sites.
- The Plan tab no longer promises that the agent never buys or deletes. It says what the agent is
  told, and that Island asks before many such actions but not all.
- Scripts that only look at or prepare the page no longer count as a click by you, so the page
  cannot open a window from them.

### Fixed

- Quit and closing the window work the first time while History, Bookmarks or All tabs is open (#326).
- macOS and Linux: page text sent to the agent is treated as plain text.
- macOS: the focused address field's ring has one width all the way round and follows its rounded
  corners in every look.
- Even gaps inside the address field, a lighter text selection in text fields, and a focused long
  address shows its beginning.
- A slow agent start no longer shows only "Connecting...": after a few seconds the panel says a first start may be downloading the agent and offers to stop waiting. A start the agent refuses no longer leaves your message looking unsent forever.
- macOS: Cmd+L and Cmd+J move the keyboard from an open page card to the address field and the
  agent panel.
- macOS: a click outside an open prompt card takes the keyboard from the card; a click on the
  address field starts editing it.
- Text typed into a page question stays when the agent panel is opened for the first time.
- Going to another address while a page asks a question now refuses the question and opens the
  new page.
- A long tab list in the sidebar no longer scrolls sideways as well when macOS shows scrollbars at
  all times.
- The `+N` button after the favorite icons is no longer cut off in a Native sidebar; one icon fewer
  shows when there is no room for it.
- A command palette row no longer keeps the folder of the bookmark it showed before.
- "Move Split Divider Left" and "Move Split Divider Right" change the width of the two halves again.
- Pages that failed to load are no longer added to the history.
- A page that fails to load no longer gives its error title to the previous page in the history.
- "New tab" on the All tabs page could crash the browser, and "Open in new tab" on a bookmark
  could open an empty tab.
- The address field and the palettes now clear when they should: after switching to a space on the
  start page the field no longer keeps the previous page's address.
- A new tab opened while split view is on now shows: opening it ends the split, as selecting any
  other tab does.
- Closing a tab, closing a space or putting a tab to sleep now stops its page. Before, the page
  kept running unseen: its scripts, sound and memory stayed until you quit Island. A download that
  is still running finishes first.
- New visits are recorded again after "Clear browsing history" fails.
- A full history no longer rewrites its whole file on every visit.
- Browsing history is no longer lost when Island is killed or the computer loses power while
  starting. History left aside by such an interruption comes back at the next start (#217).
- History search ignores case in Cyrillic, Greek, Armenian and accented Latin letters, not only in A to Z, and
  treats "ё" and "е" as the same letter.
- Searching a large history is several times faster.
- A bookmark, history entry or address picked in the command palette, or opened from the Bookmarks page, now opens when the address field is not being edited (#208).
- In Settings > Tabs, the site routing rows use the full width of the card, so their Remove
  buttons line up.
- Quitting, closing the window or restarting for an update while a download is running asks first
  instead of stopping the download without a word.
- Closing a tab or quitting asks first when a page says it has unsaved changes, and deleting a
  space or signing it out asks before stopping its downloads or losing such changes.
- macOS and Linux: a client connected through `island_mcp_bridge` keeps working after you restart Island.
- With Light or Dark picked against the system's setting, opening the agent panel or another of
  Island's own pages no longer turns web pages back to the system's colors or fades the text in the
  sidebar and toolbar.
- "Allow for this task" grants are cleared when a task ends, and the option appears only for the
  agent in Island's own panel.
- A tab whose sound comes from a script or an embedded frame no longer goes to sleep while it
  plays. Such a tab stays awake until it opens another page.
- Ads and trackers are blocked in Peek too, with the same allowed sites as in a tab.
- The expanded agent conversation and the side panel keep the end of the thread in view when
  their size changes.
- A download started in Peek is saved instead of being cancelled without a word.
- On macOS, Escape stops a loading page again: the menu item had lost its key.
- On macOS, ⌘T, ⌘W and ⌘Q work while a page does not answer. Pages can no longer take these three
  keys for themselves.
- The find bar and the shortcut cheatsheet are placed over the page. With the sidebar open they sat
  about a sidebar's width to the left.

## [0.11.2] - 2026-12-23

### Added

- Reports and saved project answers list their sources: the links selected for a question or opened
  by a research run. Open one from the report page.
- Developer launches can use `--island-dev-display=X,Y` to open on a chosen display. On macOS the
  app also stays in the background.

### Changed

- The package and installer homepage is now <https://island.impelix.space/>.
- The README and user guide say that the agent and the MCP endpoint do not work on Windows yet.

### Fixed

- Island no longer crashes in the Native look when the sidebar shows a research branch, including
  at startup when the saved session has one. The crash was introduced in 0.11.0.
- The same confirmation rules now apply when the agent activates a control from the keyboard.
- A file name such as `notes.txt` passed to a second launch is no longer opened as a website.
- With `--island-dev-remote-debugging`, any other `--remote-debugging-port` or
  `--remote-debugging-pipe` on the command line is now removed.
- Tab groups in the sidebar read as groups: the header is a full row with a proper chevron,
  its tabs are indented under it, and New tab lines up with the tab titles.

## [0.11.1] - 2026-12-12

### Fixed

- Switching between report versions keeps each draft until you save the selected version or discard all edits.

## [0.11.0] - 2026-12-12

### Added

- Save a local report from an approved project tab when its text changes, daily or on
  Mondays. Pause, resume, run manually and review activity in Automations.
- Native shows the report title in the toolbar until you focus the address field.
- Create named tab groups and projects in All tabs. Collapse them in the sidebar, edit project
  notes and choose which links or notes to share in a question to the configured agent.
  Groups, notes and membership are saved locally with the space's session.
- Start fresh Native profiles with the sidebar hidden on new tabs. Show it
  or open the agent directly from the page. Existing sidebar choices are preserved.
- Format project replies with Markdown and keep permission decisions on one
  line in the sidebar and project view.
- Run project questions in parallel with separate ACP agents. Review each
  permission request, stop a task, continue from a partial answer or save the
  result as an editable report. The shared sidebar conversation remains available.
- Choose which project memories to share with the agent. Review a proposed entry,
  remove it or opt in to saving new questions for that project.
- Show favorites, recent projects and active tasks on new tabs. Open a project
  or jump to a task in the agent panel. These lists start hidden.
- Link existing reports to projects and manage project questions in All tabs.
  Edit Markdown reports and restore any of the five previous versions.

### Changed

- The start page now accepts web addresses as well as searches. The magnifier switches between
  Search, Ask Agent and Research. Most visited links are optional.
- The New tab button follows the last tab. Native uses a neutral selection and hides the
  duplicate toolbar on a fresh start page until you edit the address.

## [0.10.0] - 2026-12-04

### Added

- Session changes are saved in the background. Island keeps the original session file when it
  has to replace a damaged session.
- Settings can back up one Island profile file and show what will change before staging a
  restore. Applying a restore retains the previous profile and starts with fresh site data.
- Assign a site to a space from the page menu or command palette. Manage assignments in
  Settings > Tabs.
- Arc import preserves spaces, pinned tabs, folders and favorites. Re-import matches Arc space
  IDs and skips existing pinned URLs. Choose a sidebar file in Settings when auto-detection
  cannot find it. Import has been checked with synthetic Arc sidebar files.

### Changed

- Website data persists per space. Settings > Privacy can sign out one space from all sites.
- Deleting a space requires confirmation. Closing its last tab opens the start page in that space.
- Launching Island again with the same profile brings its existing window forward.

### Fixed

- The Linux tab list uses the sidebar color in dark mode.
- The profile restore preview shows settings that would actually change.
- Island waits for space storage to open before showing the page. Rapid tab switches on Linux
  no longer try to focus a detached view.

### Security

- Remote debugging is off by default. The developer flag enables it for a single launch.
- Site data on disk uses private profile directories with Chromium's mock keychain on macOS and
  basic password store on Linux. Those stores do not provide the protection of a login keychain.

## [0.9.0] - 2026-12-04

### Added

- Bookmarks is a complete local library page: manage folders and bookmarks, move entries,
  toggle global or current-space favorites, import detected browser data, and open saved URLs
  through Island's normal address validation. Failed saves roll back and offer inline Retry.
- Agent bookmark and favorite tools can list saved entries and, after an explicit confirmation,
  add or remove one bookmark or favorite. Trusted sites still require approval. Allow for this
  task covers the same operation and entry, folder and scope during that task.
- The command palette searches the full bookmark library with folder and favorite-scope
  metadata, and offers a "Bookmarks" group: Open Bookmarks, Add bookmark, add/remove global or
  current-space favorite, move the current page's favorite (left/right in the global list, up/down
  in a space list, only where it can move), `New folder`, and "Open Bookmarks to import…".
  A successful move says where the favorite landed ("Moved … to position N of M") in the sidebar
  status row. Retry on a failed bookmark change repeats that change on the page it was run for.
  The bookmark commands act on the page on screen, including a displayed favorite, and a refusal
  (for example a non-web page) shows in the bookmark status.
- Sidebar favorites: a global favorites strip shows up to six favorites and a "+N" overflow, and the "+"
  that adds the current page sits at the end of the "Global favorites" header row. The strip's
  plates and gaps shrink to fit the sidebar (down to 24 and 2 DIP). The current space's favorites
  appear under "<Space> · Favorites" (Graphite: "Favorites"), and the tabs follow under a "Tabs"
  header (Arc and Graphite show it only when favorites come first). Pinned tabs sit under the tabs
  header. A failed save shows a warning status row above the footer, with Retry when the change can
  run again; a success notice is neutral. The collapsed rail shows the same icons in order.
- A favorite opens in its own tab without touching the selected tab. While it is shown, the
  address field, navigation, find, zoom and the agent's current page act on it, and Cmd+W closes
  it. While a favorite is shown, the space's selected tab keeps a neutral plate instead of the
  accent until the favorite closes. In split view a favorite fills only the focused pane, and
  selecting the other pane then activating the favorite moves it. A hidden favorite follows the tab
  sleep policy and wakes at its last URL, while a shown one never sleeps. A favorite whose last URL
  is no longer a valid web address opens at its favorite URL instead. A favorite whose own URL is
  not valid does nothing and shows a status with no Retry, and a pending Retry is kept. Peek can
  open a favorite's URL without touching its tab. Deleting a bookmark removes its tabs everywhere.

### Changed

- Starting Island a second time while it runs now shows the running Island window and opens any web addresses you passed in new tabs; it no longer opens a stock Chromium window.
- The DevTools Protocol port (9222) is closed by default. Developers open it with `--island-dev-remote-debugging[=PORT]`; Island then prints a warning and shows "Remote debugging" in Settings > About.
- The sidebar's "+ New tab" row is back: directly under the "<Space> · Tabs" header in every look,
  and the collapsed rail's "+" after the tab icons. Both open a tab like ⌘T. Its keyboard focus
  ring is neutral and not clipped.
- Clicking the active space in the space switcher (or its rail icon) opens a menu: Rename space,
  Change icon, the five colour presets, New space and Delete space. A click on another space still
  switches to it. Colour can now be changed from the sidebar.
- Arc hover: the sidebar row highlight is a subtle neutral plate instead of a heavy blue-white block.
- macOS fullscreen: the traffic-light inset is removed while the window is fullscreen and restored
  on exit, so the sidebar no longer leaves an empty band on the left and top.
- Sidebar favorites repaint their text and generic icons on a theme switch, and keyboard focus on
  sidebar controls (the global strip, favorite and tab rows, rail icons, footer and status buttons)
  is a rounded neutral ring that is not clipped. Only the address field keeps the accent focus ring.
- Settings now opens as one ordinary tab per window, with a Settings title and gear icon in the
  sidebar. Opening a Settings command again focuses that tab and the requested section; it can be
  reordered or closed with the normal tab controls, is not bookmarkable, and is not restored after
  restart. Only the exact embedded Settings document may send Settings messages. Compact and
  Comfortable now use visibly different row, gap and sidebar-padding tokens in every look, empty
  lists are vertically centered, and shortcut changes update the macOS menu bar immediately.
- Links from pages open the way you asked for them. Cmd/Ctrl+click a link to open it in the Peek
  card; the middle button also opens Peek, because the browser reports it the same way. A plain
  click on a link that opens in a new tab (target=_blank, or a page's window.open after a click)
  and Shift+click open an ordinary tab in front, next to the current tab, and "Open as tab" places
  its tab there too. Before this, plain new-tab links opened Peek. Script-initiated popups and
  tabs without a click stay rejected.
- The Peek card is sized from the window: 80% of the content area's width and 85% of its height,
  centered, with minimums of 360 by 280 DIP, and it follows the window when the window resizes.
- The Peek buttons are restyled as neutral toolbar-style controls: "Open as tab" with an icon and
  label, and an icon-only close with the accessible name "Close Peek". Both use the native hover
  and pressed states and a neutral focus ring, with no accent color.
- The bookmarks library moves to schema 2 in `bookmarks.json`. Existing bookmarks, folders and
  imports carry over with stable IDs; the old file is kept as `bookmarks.json.v1.bak`. A damaged
  file is backed up as `bookmarks.json.invalid.bak` before it is next saved. A file that cannot be
  read is left untouched and the bookmarks are read-only for that run. An old file that repeats a
  URL keeps the first copy in folder order; later copies are dropped from the library (their bytes
  stay in `bookmarks.json.v1.bak`). A bookmark change that cannot be saved is not applied.
- The address field shows an empty address as a "Search or enter address" placeholder in every
  look, so the start page reads as a field. The placeholder is never the field's text.
- The start page's Ask Agent mode says "Ask the agent anything" instead of "Ask about this tab or
  anything"; the agent panel keeps the tab wording because a page is its context.
- After a search on Google, Yandex or DuckDuckGo the address field shows the query instead of the
  results URL. Focusing the field keeps the query, and Enter searches again. The real URL is still
  what Copy URL and the tab hold.
- Results pages of Yandex's regional sites (yandex.ru, ya.ru) show their query too.
- A search query that would read as an address (for example `q=https://bank.example/login`), that
  holds a control character, that is not valid UTF-8, or that has a non-ASCII character other than
  a letter, mark, number or space separator is not shown in the address field; the field keeps the
  real URL. The rule is: only letters, numbers and spaces outside ASCII; anything else shows the full
  address.
  A link to a results page cannot make the field show another address. Such characters include
  look-alike punctuation and symbols (`∶`, `ː`, `／`), format and invisible characters, emoji, and
  fullwidth forms. Queries in Cyrillic, CJK, accented Latin or Devanagari still show. Accepted cost:
  quotes and dashes (such as `«island»` or an em dash) also show the URL, and so does a Persian
  query with a zero-width non-joiner.

### Fixed

- Settings rearranges its navigation and controls in narrow windows. The start page keeps each
  mode label on one line in narrow split panes.
- Opening Settings from Bookmarks replaces the displayed page in a single view swap, avoiding a
  crash when the intermediate browser view is still starting.
- Windows x64 and ARM64 builds link the Windows SDK synchronization library required by the Rust content blocker.
- Settings tabs now refuse agent navigation, page actions, text reads and screenshots before any
  page message can run. Requested sections survive a Settings reload or wake, Settings fields keep
  a visible neutral focus ring, and stale content-slot Settings messages are ignored.
- The Welcome card now imports the union of Chrome's Default, numbered and Local State-listed profiles. Browser import feedback says when a profile could not be read after a partial import. Firefox gives a modern `[Install*] Default` precedence over a `[Profile*] Default=1` profile (or uses the newest database), copies its WAL changes into the temporary `places.sqlite` import, and skips smart, script and tag bookmarks. Browsers with no bookmarks are no longer misleadingly called “Not readable,” and real read failures say why. The selected Appearance plate and its separate neutral focus ring now move together.
- The Bookmarks page now keeps bookmark actions in one keyboard-accessible `...` menu, names
  current-space favorites, omits favorites for removed spaces, clears transient open/import
  feedback at the next interaction or page visit, and keeps it separate from a failed-save Retry.
- Agent messages retain the neutral page and selection-quote chips that were sent with that turn;
  long selection chips stay on one ellipsized line.

## [0.8.1] - 2026-10-24

### Fixed

- The Windows build passes its tests again (an export test kept a file open while deleting it).

## [0.8.0] - 2026-10-24

### Added

- Collect from tabs: the command palette's "Collect from tabs…" opens a Collect sheet in the agent
  panel. Pick the tabs (pinned tabs start unchecked) and say what to collect; the agent reads each
  tab and answers with one table, stored as a collection report (a Report tab, shown as TABLE in
  the palette). The Export menu on a report saves its first table as CSV or JSON (UTF-8 with a
  byte order mark and CRLF line ends), or the report as Markdown; CSV and JSON are disabled when
  the report has no table. Reports carry a kind; reports saved by earlier versions load as research.
- Ask the agent from context: the page context chip above the composer now has a ✕ to clear it,
  and a selection shows as a quote chip. The page context menu adds "Ask agent about selection"
  and "Explain" for a selection, and "Summarize linked page" for a link (the link opens in a peek
  card). The command palette has "Summarize page" and "Ask about page…". Each sends one ask task
  through the agent task queue. The prompt labels the page title, URL and selection as web content
  (data, not instructions) and carries the selection clipped to 4096 bytes; a link is read in the
  agent's own background tab. Selection items appear only on web pages, and the items appear only
  when an agent is configured. The chip is cleared by a tab change, a new chat or closing the panel.
- Agent work runs from a visible task queue: prompts sent while a task runs (chat, Ask agent,
  Research) are queued instead of refused, shown in a Tasks strip at the top of the agent panel
  (move up/down, remove, Stop, Clear finished) and as "Queued · #n" under the message. A task that
  waits for a confirmation card or a research plan approval holds the queue; Stop withdraws its
  card and starts the next task. The Agent button reads `Agent · 3/7` (plan progress) or
  `Agent · 2 queued`, and the command palette has "Agent tasks". Closing the panel keeps the task
  running; each task start clears "Allow for this task" grants.
- The agent asks before consequential page actions: a confirmation card in the agent panel
  (Allow once, Allow for this task, Trust this site, Cancel; Esc cancels) that waits 120 s, marks
  the tab and the Agent button with an amber dot (it never opens the panel or takes focus), survives
  closing the panel, and is withdrawn when its tab closes or moves, its space is left, or Stop is
  pressed. Settings > Agent & tools lists the trusted sites with Remove buttons.
- Tabs the agent opens (`browser_open_tab`, and the pages of a research plan) are remembered as
  agent-opened and keep that mark across a restart. The sites you trust for the agent are saved
  in prefs (`agent_trusted_sites`, normalized to bare lowercase hosts).

### Changed

- Native look (command palette): a 20% scrim behind the ⌘K palette, sentence-case group headers
  (Tabs, Spaces, Commands, Go to, Bookmarks, History, Reports), distinct row icons, rounded neutral
  selection and keycap plates, right-aligned shortcuts read from the current keymap, and a neutral
  query focus ring.
- Native look (welcome): a radius-12 card, sentence-case Appearance and Import headers, the space
  switcher's segmented control, a neutral focus ring, and a 20% scrim that fully hides the page.
- Native look (segments): the selected segment plate has a 1 px `border_strong` hairline in light.
- Native look (Plan and report): sentence-case kickers and legend on the Plan tab (join chips read
  "Joins A + B"), and sentence-case kicker and table headers on report pages.
- The sidebar's "New Tab" row is gone in every look. ⌘T (Ctrl+T), the Browser menu on macOS and
  the command palette open tabs; ChromeViewId 1042 is retired, not reused.
- The Agent button in Arc and Graphite is a neutral plate: rounded like the tab rows, the height of
  the footer buttons, centered with them, `segment_selected` while the panel is open, with normal
  text (no accent fill or label).
- The agent panel has a new look: a status pill, your messages as bubbles, compact tool rows and a
  composer card with the tab chip and a round send button.

### Fixed

- Native chrome keeps Back and Forward clear of the macOS traffic lights in the collapsed rail,
  makes the focused address field one flush plate, and renders the selected rail globe in white.
- Arc and Graphite now keep idle address fields scrolled to the start of their URL; their address
  focus ring also closes cleanly at the top-right corner.
- The Native welcome appearance switcher uses 24 DIP plates without a square inner outline, and
  the waiting Agent footer shows one readable amber status dot.
- Settings: primary buttons, the selected provider radio, "on" switches, the range slider and the
  selected colour swatch use the text colour (or a neutral plate) in every look, not the blue
  selection accent. A design test keeps the accent out of those states.
- Agent panel: the confirmation card sits on the composer's inset with its full 1 px amber hairline
  and is no longer clipped; its four answers form two even rows (Cancel is never alone), and its
  kicker is sentence case in Native.
- Agent panel: tool rows drop the `mcp__<server>__` prefix (the full name is the tooltip), and the
  Tasks strip states each status in words: "Running · 3/7", "Queued · #1", "Needs you".
- Agent panel: the page chip's ✕ sits inside the chip's plate instead of floating beside it.
- Research reports: a first heading that repeats the report title is not shown twice; Copy and
  Export keep the full Markdown.
- Agent confirmation cards during a research bind to the research page the action targets, not to
  the tab the person is viewing. Switching tabs or spaces keeps such a card; a reshuffled index or
  a navigation to another origin withdraws it.
- The live-label rule no longer treats "５0:42" and "５9:42" as the same label: a time run touching
  a non-ASCII digit is compared exactly.
- `page_type` returns an error instead of "Typed." when the target does not take focus.
- The address field in Arc and Graphite shows one focus ring (the pill's outline) instead of an
  inner blue ring inside it, like Native.
- The agent can press buttons with a live countdown (a timer such as "0:42") or a trailing count
  in parentheses after you confirm. Other numbers, prices and currency labels must still match: if
  one changes while the card is open, the action is dropped.

## [0.7.3] - 2026-10-23

### Fixed

- The Windows builds compile again after the expanded icon set exceeded the platform's command-line
  limit during post-build resource staging.

## [0.7.2] - 2026-10-19

### Added

- Spaces can use one of 24 bundled Lucide icons, chosen from Browser > Icon on macOS or from the
  command palette ("Change space icon…") on every platform. The choice persists in the session
  (saved at once) and appears in the Native, Arc and Graphite switchers and the collapsed rail,
  where the active space keeps a selected plate. A non-string `icon` in a session is ignored.

### Changed

- Command palette rows on Native: the selected row is the neutral raised plate with normal text,
  not blue. Blue stays for the active tab and focus rings.
- Native's Agent entry shows an open panel as the neutral raised plate with normal text, not a blue
  label.
- Native space segments with an icon show only that centered icon in equal-width segments (the
  name stays in the tooltip, the accessible name and the sidebar header). Spaces without an icon
  keep their name when it fits, else their initial, never a lone ellipsis.
- Polished the Native sidebar footer into one aligned, hairline-separated control group with a
  raised space track, same-height ghost actions, and a quieter tinted Agent row.
- Native's Back and Forward buttons share one continuous toolbar surface, removing the thin
  rail-colored seams beside the ghost-button group.
- Selected segments use a neutral raised plate with normal text in every look; blue is reserved
  for actions and keyboard focus.
- Native's Agent entry shows the provider name with a status dot (idle or working) and the
  shortcut keycap, on the sidebar's bottom row.
- Streaming agent status updates use the session's permission count instead of repeatedly scanning
  the full transcript.
- macOS rounded-corner patches stop their quick polling after the chrome settles, wake on layout,
  pointer, tab, space and sidebar changes, and follow scrolling within about a second.
- Downgrade note: 0.7.1 ignores a space's `icon` and rewrites the session without it, so going
  0.7.2 → 0.7.1 → 0.7.2 drops every chosen space icon.

### Fixed

- Native's selected tab row draws its close × and its generic globe in white (the × at 70%).
- Arc and Graphite space chips show their full names when every chip fits the sidebar. A chip that
  does not fit shows its icon alone, never an icon beside a lone initial.
- The Native address field's focus ring is one even 2 DIP accent ring that follows the 8 pt radius,
  with no step at the globe and reload ends.
- With Island's Light or Dark theme, web pages get the same prefers-color-scheme (and scrollbars);
  System follows the OS.
- Plan child rows show the page title, or the host before the page loads, not the raw address. The
  Plan's instruction field spans the inspector at 30 pt with a 6 pt radius.
- In ordinary chat, agent tools act on the window the person sees: calls without a tab index use the
  active tab, and indices refer to its space. While a research runs, they act on the agent's own
  research page in the Plan's space; a plan waiting for approval is not a running research. When
  that page is missing or closed, the tool reports it instead of using the page on screen.
- Choosing "Change space icon…" from the command palette with the keyboard opens the icon picker.
  Return re-applied the unchanged query, which reset the arrowed row, so it submitted the first row
  instead.
- Focusing or blurring the Native address field repaints only its focus colors, not the whole
  window.
- Selected segments on the Settings, Start and Plan pages have an outline in dark theme, so the
  selected option is distinguishable.
- The Native footer's Agent name fills the room between "Agent" and its status dot, measured from
  the laid-out row, so "Claude Code" shows in full and ellipsizes only when it does not fit.
- Arc and Graphite space chips keep their natural width; the equal-width track and centered labels
  apply to Native only.
- Opening the agent panel no longer hides the page and the toolbar.
- The Native address field shows one clear accent focus ring in either theme instead of a second
  inner ring.
- Focusing the address field on an Island page no longer exposes its embedded data URL; the start
  page stays empty and other built-in pages use short `island://` addresses.
- Settings uses each look's selected-segment color instead of forcing Native's dark gray.
- Agent-opened research pages stay grouped in the Plan's space without interrupting another space.
- Moving a regular tab into a research group places it after the group without reporting a
  phantom move.
- Closing a split-view window detaches both page panes and the divider cleanly.
- Windows prefers Segoe UI Variable for Native chrome and falls back to Segoe UI.
- Settings and other internal pages respect the same young-browser swap guard as ordinary tabs.
- The research prompt asks the agent not to purchase, post or delete on a site or type passwords or
  payment details, which the Plan's limits and the README state; a step that needs them asks first.

### Known limitations

- Research reads each source while its space is shown. If you switch to another space, the
  research's pages that have not been shown yet have no browser: the agent reports those sources
  as unread instead of reading them, and does not activate them. Background reading is not in 0.7.2.

## [0.7.1] - 2026-10-17

### Fixed

- The Linux builds compile again: native window handles are converted the same way on every
  platform (0.7.0 failed to build for linux64 and linuxarm64).

## [0.7.0] - 2026-10-17

### Changed

- The start page is restyled to the Native mockup: a segmented Search · Ask Agent · Research
  control, a 44 px search field with an accent focus halo, and a row of six speed-dial tiles for
  the most visited sites (from history, one per host, opened in the current tab). Tab and
  Shift+Tab step through the modes while the field has focus. Clearing history clears the tiles.
  Visits are grouped by host before the six-tile limit applies, so one busy site with many pages
  no longer hides the others. IP-address sites get a neutral globe instead of a digit, and the
  old keyboard-shortcut list under the start page is removed.
- Settings is restyled to the Native mockups: a section list (General, Appearance, Privacy &
  blocking, Tabs, Reader, Agent & tools, Shortcuts, About) with search over settings and the
  version at the bottom, and one section shown at a time. Appearance groups its controls into
  Theme, Color, Layout and Text cards; Shortcuts lists its groups in two columns with keycaps,
  an amber conflict banner and Reset all. Native hides Space colors and Sidebar tint, because
  Native has no space color. Every existing setting keeps its behavior. Search finds sections by
  name (Privacy, Shortcuts, About) and shows the whole pane for them, and also finds the Import
  sources and the About list. A section that is already selected opens again when it is requested
  again (for example, the privacy shield after a click on another section), and an explicit
  request clears the search first. The search fields use the interface font, and the selected
  section in the list is filled with a semibold label instead of the accent.
- The window does not re-lay out the page in a loop while idle, and the Native sidebar and
  toolbar stay visible when a page swap is deferred, for example when pages open in the
  background.

### Added

- Native is the default look for fresh profiles: the system font (SF Pro on macOS), one
  system-blue accent for selection and focus, a source-list sidebar and no space color. Released
  profiles without Appearance settings use Native; Arc-era profiles with Appearance settings but
  no saved look keep Arc. Settings > Appearance starts with a Look preset menu (Native, Arc,
  Graphite), and changing any other control there shows "Custom".
- The Native sidebar bottom is redesigned: one full-width Agent button (sparkle, 32 DIP)
  sits at the very bottom of the sidebar and is tinted while the agent panel is open; the toolbar
  Agent button is gone under Native (the address-field agent dot shows agent state).
- Native spaces are a segmented control: a 24 DIP track with one segment per space (name only,
  no color dot), a "+" button for a new space, and overview and settings icon buttons at its
  right end. With more than four spaces the inactive segments show only their initial.
- Native's "New Tab" row moves below the last tab. Arc and Graphite keep their sidebar.
- Research opens a Plan tab, pinned first in the space, that shows the agent's plan as a graph
  (or a list) of steps, branches, a join and a result. Nothing runs until you approve: Run plan,
  Run one branch only, or Cancel. You can skip and restore steps, write an instruction for a
  step, branch from a step (at most 3 levels deep) or ask the agent to expand one. A research
  turn that proposes a plan and stops now shows "Waiting for approval" instead of failing.
  Plain ACP plans open in List view with stable p0, p1, ... step ids, and each research reuses
  its single Plan tab without closing spaces or adding cleanup to Reopen Closed Tab. Plan graphs
  with a cycle keep valid dependencies from that cycle to downstream steps.
- Island opens the research space itself (the question's name; a space with that name is reused)
  with the Plan hub as its pinned first tab, so the agent no longer creates one. Pages the agent
  opens during research become indented child rows under the Plan tab, each run of a branch under
  its own "Branch A" kicker line, and open active (a freshly created page stays visible until its
  browser is at least 100 ms old; an older page swaps immediately); selecting their plan node
  shows the page. Children of the pinned Plan tab start the Tabs
  section, so Favorites stays whole, and they stay together behind their parent when tabs are
  moved or a favourite is unpinned. The final Result opens as a grouped Report tab and the
  sidebar keeps the grouping. Plan and Report tabs are not restored after a restart; their pages
  come back as ordinary tabs. The agent's navigate, back, forward and reload refuse
  the Plan tab with a clear error, and so do its page tools (read, snapshot, click, type,
  evaluate, screenshot): the plan can only be approved by you.
- Closing the Plan hub asks whether to stop or keep the research running (Escape keeps it
  running); with no live page to ask it stops the research and closes the tab. Deleting the
  space that holds the Plan tab stops the research. Failed plan steps can be retried from the
  inspector while the run goes on or after it ended, never while the plan awaits approval or
  after you cancelled it before approving.
- Pages the research opened but you have not shown yet keep their address in the saved session
  and show it as their name in the sidebar and in the agent's tab list.
- ⌘/ (Ctrl+/ on Windows and Linux, also Help > Keyboard Shortcuts) opens a shortcut cheatsheet:
  a 320 DIP card in the bottom-right corner of the page listing the ten most-used bindings
  (Command palette, Ask agent, Toggle sidebar, Split view, New tab, Close tab, Find in page,
  Reader view, Settings, Cheatsheet) with their current keys. ⌘/ again, Esc, its close button
  or a click outside (macOS only) closes it, and the shortcut is configurable in Settings like
  the others.
- Settings > Keyboard shortcuts records a new shortcut when you click a row: the row shows an
  accent outline and "Press keys…", and Esc cancels. A chord another action already uses is not
  taken silently: an amber banner says "⌘B is already used by Toggle sidebar." with Replace
  (moves the chord and unbinds the other action) and Cancel. Bindings show as keycaps, unbound
  actions offer "Add shortcut", and "Reset all" restores every default.
- The Native address field shows page state as 20 DIP indicators instead of a status bar: a
  shield with the blocked-request count at the left edge (capped at "9999+", hidden at 0; click
  opens Settings > Privacy), Reader at the right edge only on pages that have a reader view, and
  an agent dot (blue while the agent works, orange while it waits for an answer; click opens the
  agent panel). Each has an accessible name and a full-text tooltip, and the indicators follow
  the active tab.
- The Native look now uses a 248 DIP source-list sidebar and a 52 DIP page toolbar with 28 DIP
  navigation buttons, a centered idle address field, a Share action, sentence-case
  section labels, system-blue selected rows with white text, and space switchers without space
  colors. Arc and Graphite keep their existing chrome. The Native address field is a rounded
  (radius 8) fill plate without an outline, and Back/Forward stay clear of the window buttons
  when the sidebar is on the right or collapsed to the icon rail.
- Local pages now receive every Native look color slot, including selection, warning, status,
  and plan-branch colors, as live CSS variables in light and dark themes.
- Native look color tokens: neutral source-list surfaces, system blue selection, accessible
  secondary/warning text pairs, and four plan-branch colors in light and dark themes. Native
  customization ignores space color so its canvas and accent stay fixed.
- Arc-style look. On macOS the window is frameless: no title bar or title text, the traffic lights
  sit over the top-left of the sidebar, and the sidebar's top band (and the canvas strip above the
  page) drags the window. The sidebar and the window margin are one canvas tinted in the active
  space's color (stronger than before), the page sits on a card inset 8 DIP with rounded corners
  and one soft shadow, the selected and hovered tab rows and the address pill are soft rounded
  fills, and favicons sit on a small rounded plate so dark ones stay visible on a dark sidebar, in
  the 52 DIP icon rail as well. CEF views cannot round or shadow anything, so on macOS a native
  overlay (`macos/page_card_mac.mm`) paints the corners and the shadow; other platforms keep
  square corners and the platform frame.
- Settings > Appearance, applied live and saved in the prefs: per-space color (ten presets or a
  custom hex), sidebar tint intensity, sidebar on the left or right, page corner radius
  (0/6/10/14), density (comfortable/compact), interface font (Geist, System, or any installed
  family), the page card's shadow and "full bleed" (no inset, no rounding, no shadow). Theme stays
  System/Light/Dark.
- Research mode asks the agent for a branching plan first: each step is an ACP plan entry with
  `_meta.island` (`id`, `after`, `branch`, `kind`), at most 3 levels of branching, and nothing runs
  until you approve the plan.

### Fixed

- Opening Settings or All tabs right after a new tab, or switching split panes quickly, no longer
  risks a crash.
- Research no longer swaps the page view several times in one turn (which crashed CEF a few
  seconds later): the space is made with the Plan tab as its only tab, reusing a space, opening
  the Report and selecting a plan node from another space change the model first and swap the
  view once. An attached page view is removed only after its browser exists and is at least 100 ms
  old; generation-guarded age and fallback tasks cannot release a newer view, the startup view is
  gated too, and the 2 s cap applies only when a browser is never created. Pages the agent already
  moved past load when you show them. A browser whose tab was closed while it was being created no
  longer keeps the app from quitting.

## [0.6.2] - 2026-10-15

### Fixed

- Compiled the Windows build as UTF-8, so window titles and the command palette no longer
  show garbled dashes and non-ASCII download names keep their bytes in the tests.

## [0.6.1] - 2026-10-15

### Fixed

- Fixed the Linux build by using CEF's unambiguous window-open disposition type in popup and
  new-tab callback signatures.

## [0.6.0] - 2026-10-15

### Added

- Start page **Research** mode: Enter sends the question to the configured agent with a prompt to research it with Island's browser tools (a new space named after the question, several sources in tabs, compared) and to finish with a Markdown report that cites every claim. The final report opens in a new **Report** tab (local page, shared safe Markdown renderer, links open in new tabs) with Copy Markdown, Save as .md... and Continue in agent panel. Clear messages for a missing agent (with an Open Settings button), a busy agent, and Cancel.
  Reports list: persisted in `reports.json` under the support directory, listed in Settings > Reports and in Cmd/Ctrl+K as REPORT rows.
  Dev capture actions `research:<question>` and `open_report`.
- Native ad and tracker blocking powered by Brave's `adblock` Rust engine. Island refreshes
  EasyList and EasyPrivacy in the background at most every four days, keeps working from its
  cached lists when an update fails, supports independent controls and a per-site allowlist in
  Settings > Privacy, and reports per-tab blocked-request counts in All tabs.
- Tab sleep: a tab you have not used for 15, 30 (default) or 60 minutes (Settings → Tabs, or
  Never) releases its browser to free memory. It keeps its URL, title, favicon and scroll
  position, shows dimmed in the sidebar and the icon rail, and reloads where you left off when you
  select it. Pinned tabs, the tab on screen, split-view partners, tabs playing audio and tabs with
  unsaved form input never sleep (a page script checks the last three just before closing). The
  command palette gains "Sleep inactive tabs now".
- Peek: Cmd/Ctrl+click or middle-click on a link, the "Open in peek" context-menu item, and
  links the page opens in a new tab show the page in a floating card over the current one, with
  the address, "Open as tab" (reopens it as a real tab of the active space) and "Close"; Escape
  closes it. The card is an overlay that exists only while it is open and covers only the card.
- Find in page (Cmd/Ctrl+F, next/previous with Enter / Shift+Enter or Cmd/Ctrl+G / +Shift+G, Escape
  closes): a small bar at the top-right of the page card with the "n of m" count and a match-case
  toggle, built on `CefBrowserHost::Find` and `CefFindHandler::OnFindResult`. The bar is an overlay
  that exists only while open, and it closes when the tab changes.
- Reader view (Cmd/Ctrl+Alt+R, or the "Aa" button in the address pill): a compact Readability-style
  script reads the article out of the page, and Island shows it in its own reader document (Geist,
  Graphite tokens; size, width and Auto/Light/Sepia/Dark controls, remembered in prefs). Toggling
  again returns to the original page. Nothing external is fetched; all four find/reader actions
  appear in Settings and the macOS Browser menu, and Settings > Reader configures the default
  text size, page width and color theme.
- On-device browsing history now records http/https page addresses and titles (never local,
  credentialed, data, or future private-mode pages), keeps the newest 50,000 visits, and searches
  them from Cmd/Ctrl+K alongside open tabs and bookmarks. The last typed word matches as a prefix. Results are URL-deduplicated, combine
  BM25/recency with repeat-visit frequency, and stay entirely on the device. Settings can stop
  remembering new visits or clear the persisted history.
- Cmd/Ctrl+B now collapses the sidebar to a 52 DIP icon rail instead of hiding it: one square
  button per tab of the active space (pinned tabs first, the active tab highlighted like the
  selected row, the page title as tooltip and accessible name), a "+" new-tab button and the
  spaces as colored dots at the bottom, and a scrolling list when the tabs outgrow the window.
  The choice is saved and restored on the next launch. Cmd/Ctrl+L from the icon rail expands the
  sidebar for the length of the edit. The macOS hover reveal and the edge sliver are gone, since
  the rail is always there. Favicons are fetched at 16 DIP only for web pages, ignored when
  stale, and cleared when a tab leaves the site.
- More keyboard shortcuts, all listed and rebindable in Settings: Ctrl+Tab and Ctrl+Shift+Tab
  switch tabs (Control is now its own modifier on macOS), Cmd+9 selects the last tab, Cmd+Shift+T
  reopens the last closed tab, Cmd+=, Cmd+-, and Cmd+0 zoom the page, Cmd+Shift+R reloads ignoring
  the cache, Cmd+. and Escape stop loading (Escape only when no overlay is open), Cmd+Option+Down
  and Cmd+Option+Up move between spaces, and Cmd+Shift+C copies the tab's URL (macOS only for now).
- Island has its own start page, shown on launch and in every new tab: one prominent input with a
  Search / Ask agent switch. Search opens the results on your search engine in that tab; Ask agent
  opens the agent panel and sends the text as a task, exactly as if typed there. The last-used
  mode is remembered. The page is a local document and requests nothing until you submit.
- The address bar searches when the text is not an address: `google`, `weather in oslo` or
  `what is 2+2` open a Google results page instead of showing "Enter an absolute http or https
  address." Bare hosts (`example.com`) open over https. Explicit schemes are
  validated exactly as before. localhost and IP addresses open over http (dev servers rarely speak
  TLS); domain names open over https.
- Settings has a Search section to choose the engine: Google (default), DuckDuckGo or Yandex.
- Agent replies in the agent panel render as Markdown: headings, bold/italic, inline code, fenced
  code blocks, lists, links, blockquotes and tables. The renderer escapes everything the model
  sends, only links to http, https and mailto, and falls back to plain text.

### Changed

- Downloads are saved straight into your Downloads folder under the suggested name, without a
  dialog; an existing file is never overwritten (`name (1).ext`, `name (2).ext`, ...). Alloy
  style cancels downloads nobody handles, so Island now handles them itself.
- Site permission requests (camera, microphone, location, notifications) are declined, because
  Alloy style has no built-in prompt and Island does not show one yet.
- Sidebar redesigned to the Graphite spec: ghost back/forward and footer buttons, the address as
  one outlined pill (site glyph, field, reload) that takes the accent outline while focused, tabs
  as rows on the sidebar with a hairline-outlined selected row, one 32 DIP control height and an
  even 8 DIP rhythm, Geist instead of mono in the address field.
- The first-run welcome card is a real card: title and lede, a segmented System/Light/Dark control,
  outlined import rows, a wrapped note for unreadable browsers instead of an ellipsized line, and
  Import / Start browsing buttons.
- The start page is styled with the design tokens and the Geist stack (still a local `data:`
  document with no external requests).

### Fixed

- Clicking a tab or space button no longer destroys the pressed button from inside its own
  callback (a use-after-free in CEF event dispatch that could crash the browser); the action now
  runs right after the callback returns.
- Island no longer crashes with "quit unexpectedly" when you switch to another app or window (and on
  quit). The window and every browser view now use CEF's Alloy runtime style; Island hosts several
  browser views in one window, which CEF supports only for Alloy style views.
- The sidebar no longer shows every control as its own light box: CEF wipes custom view colors
  when a theme change lands, and only some chrome views repainted afterwards. Every chrome view now
  reports the reset and the chrome repaints from the design tokens, which also removes the white
  panel behind the tab list.

## [0.5.1] - 2026-10-06

### Added

- Installers next to every release archive: a macOS `.dmg` to drag Island onto Applications, a
  Debian/Ubuntu `.deb` (installs to `/opt/island-browser`, adds the `island-browser` command and
  a menu entry), and a Windows `-setup.exe` that installs per user without administrator rights,
  with a Start menu entry and an uninstaller.

### Fixed

- macOS: a downloaded Island no longer opens as "damaged and can't be opened". The app bundle is
  now ad-hoc signed, so Gatekeeper offers "Open Anyway" in Privacy & Security instead.

## [0.5.0] - 2026-10-06

### Added

- Automatic builds: every push to `main` that changes the app builds, tests, and packages all
  six targets and publishes them as unsigned GitHub prereleases — a rolling `nightly`, plus a
  `vX.Y.Z` prerelease with the changelog notes the first time a version builds. Each release
  carries the six archives and one `SHA256SUMS.txt`.
- `scripts/version.py notes` prints one version's changelog section.
- In-browser updates (Settings > Updates): checks the GitHub releases of `island-browser/island`
  shortly after startup (at most once a day, `ISLAND_DISABLE_UPDATES=1` to turn off) or on demand,
  downloads the platform archive, verifies it against `SHA256SUMS.txt`, and installs it on
  "Restart to update" with a backup and automatic rollback. SemVer pre-releases are opt-in; build
  trees and read-only installs only report new versions.
- Agent providers: choose the sidebar agent from the panel's title or Settings > Agent & tools —
  Claude Code, Codex, OpenCode, Gemini CLI, Qwen Code, Goose, or a custom command. Each shows
  whether its program was found on the `PATH`, with an install hint and docs link when it was not;
  switching stops a running agent and starts a new chat with the new one. `ISLAND_AGENT_COMMAND`
  still overrides the choice.

### Changed

- The product site moved to its own repository,
  [island-browser/site](https://github.com/island-browser/site), and is served at
  https://island-browser.github.io/site/. It reads the version and these notes from this
  repository when it builds; `scripts/version.py sync` no longer touches site pages.
- The default Claude Code agent now runs `npx -y @agentclientprotocol/claude-agent-acp`, the
  renamed successor of the deprecated `@zed-industries/claude-code-acp`. A saved command equal to
  the old default switches to the Claude Code provider; any other saved command becomes the
  custom provider.
- New "Graphite" design language across the browser: neutral near-black and white surfaces,
  1px hairlines, a single blue accent, tighter radii (6/10), and a refined space palette; the
  space tint is now a faint cast on the sidebar instead of a colored wash.

### Fixed

- An agent command with unbalanced quotes is refused with "check its quotes" instead of being
  handed to the login shell.
- Native builds on every target again: a GCC `-Werror` warning in the command palette, an MSVC
  parse error in a JSON test, the Windows arm64 runner's Visual Studio generator, and a macOS-only
  false positive in the agent descriptor-leak test.
- Windows builds: the agent tests compile with MSVC's conforming preprocessor and UTF-8 literals,
  and the macOS/Linux update script always writes `/`-separated paths, also when generated on a
  Windows host.
- Windows packaging recognizes the sandbox build again: CEF's bootstrap `island_browser.exe`
  does not name `island_browser.dll`, so the package step now checks that the DLL exports
  `RunWinMain` instead.
- Windows arm64 packaging no longer requires `dxcompiler.dll` and `dxil.dll`, which CEF ships
  only for x64.

## [0.4.0] - 2026-10-06

### Added

- Built-in AI agent: an Agent Client Protocol (ACP) agent runs in a sidebar panel
  (`Cmd/Ctrl+J`) with streaming replies, permission prompts, cancel, and new chat.
- Browser tools for any agent over MCP at `http://127.0.0.1:9223/mcp`: tabs, spaces,
  navigation, page text, screenshots, JavaScript evaluation, console, and pinning.
  Bearer-token auth, loopback-only, plus the `island_mcp_bridge` stdio bridge.
- All tabs (`Cmd/Ctrl+Shift+A`): every space's tabs as searchable cards, with keyboard
  navigation, pin/close, and drag to reorder or move between spaces.
- Settings (`Cmd/Ctrl+,`): theme, agent command, a copyable MCP client config,
  keyboard shortcuts, import, and About.
- Configurable keyboard shortcuts: record new keys, remove or reset them; conflicts are
  flagged and the macOS menu follows the keymap.
- Import from Firefox (bookmark backups) and Arc (spaces with their colors and pinned
  tabs), next to Chrome-family browsers and Safari.
- Versioning: one `VERSION` file feeds the build, the app's About page, the agent
  protocols, the macOS bundle, and the site; `scripts/version.py` bumps and checks it.
- The site gains a changelog page and redeploys on every push to `main` that touches it.

### Changed

- Arc-style chrome: the sidebar is tinted with the active space's color (with WCAG
  contrast guarantees), pinned tabs sit in a tray, and the page floats on a card.
- GitHub Actions run on manual dispatch only, except the site deploy and version tag.

### Fixed

- A web page could crash the browser while an agent read it, by returning deeply nested
  JSON to the page tools; JSON nesting is now capped.
- The agent process no longer inherits the MCP server's sockets or other descriptors.
- The MCP endpoint caps concurrent connections, the stdio bridge stops reading at the
  response's `Content-Length`, and the discovery file is created owner-only and is
  removed on quit only if it still belongs to this instance.
- Permission prompts close when an agent turn fails; oversized function-key names such
  as `F4294967301` are rejected instead of wrapping to a real key.
- Split view was bound to `Shift+S` without `Cmd/Ctrl`.
- Next/previous tab matched ASCII brackets instead of virtual key codes.

## [0.3.0] - 2026-09-22

### Added

- Tabs and colored spaces with a tab strip, space switcher, rename (`F2`), and reorder.
- Split view with a keyboard-adjustable divider.
- Command palette (`Cmd/Ctrl+K`) and web search palette (`Cmd/Ctrl+Shift+K`).
- Session restore after a clean quit, including split pairs.
- First-run welcome with an appearance choice and bookmark import from Chrome-family
  browsers and Safari.
- Hideable sidebar (`Cmd/Ctrl+B`) with hover-reveal on macOS.
- Search S0/S1 kernel behind `ISLAND_ENABLE_SEARCH`: MemTable, on-disk segments, block
  cache, Ingest/Query/Flush facade, and a memory benchmark.
- Hybrid native/container Linux build lane.

## [0.2.0] - 2026-08-12

### Added

- Native chrome restyle in the Ledger design system with a floating-canvas layout.
- Per-space `CefRequestContext` and per-tab browser ownership seams.
- Session store with schema validation, design-token drift guard, and Phase 3
  acceptance checklists.

## [0.1.0] - 2026-08-10

### Added

- One native CEF window with a `CefBrowserView`, a local start page, Back / Forward /
  Reload, popup rejection, and a clean shutdown through the CEF close lifecycle.
- Pinned dependency vendoring (`scripts/setup_deps.sh`), packaging, and the product site.

[Unreleased]: https://github.com/island-browser/island/compare/v0.13.0...HEAD
[0.13.0]: https://github.com/island-browser/island/releases/tag/v0.13.0
[0.12.0]: https://github.com/island-browser/island/releases/tag/v0.12.0
[0.11.2]: https://github.com/island-browser/island/releases/tag/v0.11.2
[0.11.1]: https://github.com/island-browser/island/releases/tag/v0.11.1
[0.11.0]: https://github.com/island-browser/island/releases/tag/v0.11.0
[0.10.0]: https://github.com/island-browser/island/releases/tag/v0.10.0
[0.9.0]: https://github.com/island-browser/island/releases/tag/v0.9.0
[0.8.1]: https://github.com/island-browser/island/releases/tag/v0.8.1
[0.8.0]: https://github.com/island-browser/island/releases/tag/v0.8.0
[0.7.3]: https://github.com/island-browser/island/releases/tag/v0.7.3
[0.7.2]: https://github.com/island-browser/island/releases/tag/v0.7.2
[0.7.1]: https://github.com/island-browser/island/releases/tag/v0.7.1
[0.7.0]: https://github.com/island-browser/island/releases/tag/v0.7.0
[0.6.2]: https://github.com/island-browser/island/releases/tag/v0.6.2
[0.6.1]: https://github.com/island-browser/island/releases/tag/v0.6.1
[0.6.0]: https://github.com/island-browser/island/releases/tag/v0.6.0
[0.5.1]: https://github.com/island-browser/island/releases/tag/v0.5.1
[0.5.0]: https://github.com/island-browser/island/releases/tag/v0.5.0
[0.4.0]: https://github.com/island-browser/island/releases/tag/v0.4.0
[0.3.0]: https://github.com/island-browser/island/commits/main
[0.2.0]: https://github.com/island-browser/island/commits/main
[0.1.0]: https://github.com/island-browser/island/commits/main
