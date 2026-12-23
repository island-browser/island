<!-- Parent: ../AGENTS.md -->

# Bookmarks, favorites and import

## Files

### `bookmark_store.{h,cc}`

CEF-free bookmark library, schema 2 in `bookmarks.json`: bookmarks with IDs, folders holding ordered bookmark IDs, one global favorite list and one favorite list per SpaceId (decimal keys). `BookmarkStore` is the single mutation seam. Each operation (`AddOrFindByUrl`, folder create/rename/move/delete, `MoveBookmark`, `EditBookmark`, `DeleteBookmark`, `AddFavorite`/`AddFavoriteByUrl`/`RemoveFavorite`/`ReorderFavorite`, `RemoveSpaceFavorites`, `Import`) applies to a copy, saves atomically and commits only on success, and returns a `BookmarkResult` (`BookmarkError`, a short message, the affected ID, the import count). A default-constructed store is in-memory. `Load()` migrates schema 1 (original bytes to `bookmarks.json.v1.bak` first; a failed write leaves the v1 file and makes the store read-only for the run). Migration collapses duplicate and case-variant URLs: the first occurrence in folder-then-item order wins, keeping its title and folder; later copies are dropped from the live library (their bytes stay in `.v1.bak`); empty and same-named folders are kept. Read-only runs carry their own reason message; edits that change nothing still succeed. Load also backs up an invalid file to `bookmarks.json.invalid.bak` before the first save; an existing file that cannot be read makes the store read-only, so it is never overwritten. `Flattened()` is the read-only (folder, title, URL) projection the palette uses; `MaxSpaceKey()` lets the window reserve SpaceIds above it. Extension points: a new record field goes into the struct, `SerializeToJson`, `ParseSchemaTwo`, `IsConsistent`; a new operation is a `Commit` lambda over the copy, so it inherits rollback and atomic save

### `favorite_tabs.{h,cc}`

CEF-free registry of favorite virtual-tab records: `FavoriteTabKey` (scope plus bookmark ID, defaulted `<=>`), `FavoriteTabRecord` (reset URL, last URL), `Ensure`/`Find`/`SetLastUrl`/`ResetToFavorite`/`Dispose`/`DisposeBookmark`/`DisposeScope`, and `ToSessionFavoriteTabs`/`FavoriteTabsFromSession` for `session.json`. The window pairs records with live `Tab`s; see "Favorites and virtual tabs" below in this note

### `displayed_tab.{h,cc}`

CEF-free presentation model: the stored ordinary selection/split plus a favorite activation become the tab IDs actually shown in each pane. It also owns attached-surface generations and the 100 ms removal gate. Code that means "the page on screen" asks `DisplayedTabModel::focused_tab()`/`panes()` (through `BrowserWindow::ShownTab()` where a `Tab*` is needed), never `Space::active_tab_id()`

### `pages/bookmarks.html`

Managed local bookmark library. `islandRender` receives `theme`, `folders[{id,name,count}]`, `bookmarks[{id,title,url,host,folder_id,folder_path,global,spaces[{id,name}]}]`, `current_space`, `selected_folder`, bookmark-only `import_sources`, durable `status` (including Retry), separate transient `page_status`, and optional `agent_naming`. `page_status` clears when another page action starts or the page closes/reopens; a durable failure never duplicates it. Its rows open from the title/Enter and keep all secondary actions in one `...` menu; it uses menuitem roles, arrow/Home/End navigation, and Escape or an outside click closes the menu and returns focus to that trigger (also after favorite toggles). Its native dispatcher is `BrowserWindow::HandleBookmarksMessage`: `bookmarks:open`, `bookmarks:open-new-tab`, `bookmarks:edit`, `bookmarks:delete`, `bookmarks:move`, `folder:create`, `folder:rename`, `folder:delete`, `favorite:toggle-global`, `favorite:toggle-space`, `import`, `retry`, and `select-folder`. Add a message by documenting it in the page's top comment/table, emitting only scalar IDs/strings, validating it before a `RunBookmarkMutation`, and adding a page/window test.

### `bookmark_import.{h,cc}`, `browser_import.{h,cc}`

Import from Chrome-family browsers (one source row imports the union of readable `Default`, `Profile N`, and `Local State`-named profiles, and reports profile parse failures after a partial import), Safari, Firefox (`[Install*] Default` wins over `[Profile*] Default=1`, otherwise newest `places.sqlite`; the temporary SQLite copy includes WAL sidecars while Firefox may be running; `.jsonlz4` backups are the fallback when optional SQLite3 is unavailable or fails), and Arc (spaces + pinned tabs). Add a source by giving it a stable `ImportSource`/id, a profile-root detector that distinguishes absent from unreadable, an importer, fixtures for every probe path, and a Welcome description.

### Favorites and virtual tabs (0.9)

- **Library first.** The constructor loads `bookmarks_` before any space exists, then calls
  `ReserveSpaceIdsUpTo(bookmarks_.MaxSpaceKey())`, so a fresh or discarded session never reuses a
  SpaceId that still owns a favorite list. A load problem is kept as the status (`kFileReadError` on
  a missing file is the normal first run and shows nothing; a read-only or invalid library shows
  why). Lists whose space does not exist are kept but not projected.
- **One mutation seam.** Every bookmark mutation goes through `RunBookmarkMutation(std::function)`,
  including the two `Import` calls. A failure stores `{message, retry}` as `failed_bookmark_mutation_`;
  a success clears it. Either way it reconciles virtual tabs with the library and reprojects.
  `retry` is kept only for I/O failures (`kFileReadError`, `kFileWriteError`): invalid input or a
  missing item fails the same way again, so its status has no Retry. `RetryLastBookmarkMutation()`
  re-runs the stored closure (an empty one returns an error); `DismissBookmarkStatus()` clears it.
  Load problems have no retry closure. A failed import is reported once, on the status row, so
  `ImportFromBrowser` returns an empty settings message for it.
- **Projection.** `BuildSidebarCollection()` (const, test-callable) returns a
  `SidebarCollectionSnapshot`: `global_favorites`, then the active space's `space_favorites`, then
  `tabs` (the existing rows), then `bookmark_status`. Each `FavoriteEntrySnapshot` carries scope,
  bookmark ID, title (the bookmark's), URL, `displayed` and the virtual tab's favicon. Identical
  favorites never collapse across scopes. `UpdateChromeCollections` pushes the result through
  `BrowserChrome::SetSidebarCollection`, which forwards `tabs` to `SetTabStripEntries`; the chrome
  renders the favorite collections and status from that snapshot. Projection is rebuilt by every existing
  `UpdateChromeCollections` call (mutations, selection, title and favicon changes).
- **Virtual tabs.** `virtual_tabs_` (`std::map<FavoriteTabKey, Tab>`) holds live `Tab`s outside
  `spaces_`; their `TabId`s come from `NextTabId()` and are never persisted.
  `DisplayedTabModel::favorite()` names the one shown. `ActivateFavorite` ensures the record,
  creates the tab (its startup URL is
  the record's last URL when that validates, else the favorite URL) and calls
  `AttachActiveTabObservers`; the selected ordinary tab
  and its list are not touched. `AttachActiveTabBrowserView` shows a displayed favorite ahead of the
  split and ordinary paths. `FindTabById`, `FindTabByBrowser` and `FindTabByBrowserView` search the
  virtual tabs too, so CEF callbacks and view swaps resolve them. A favicon finished for a virtual
  tab reprojects only when that tab is global or in the active space (`FaviconAffectsCollections`).
- **The shown tab.** `DisplayedTabModel` owns the ordinary/favorite/split mapping;
  `BrowserWindow::ShownTab()` resolves its focused `TabId` and `shown_tab_id()` is the public form.
  Page commands (back, forward, reload, reload ignoring cache, zoom, stop, copy
  URL, Enter in the address field, the palette's URL), find, the reader state, the address shield and
  reader indicators, the agent's current page and context chip (`ActiveBrowser`), and the
  pending-confirmation check all use it. Cmd+W while a favorite is shown calls `CloseFavoriteTab`
  and returns (it never closes the hidden ordinary tab). Tab selection, sessions, sleep, split and
  the tab strip keep the stored `active_tab()`. Only the shown tab's navigation observer is set
  (`ClearShownTabObservers` runs before any change of the shown tab), so the address field follows
  the favorite and never the hidden tab. A favorite also shows with no ordinary tab selected
  (`ClearOrdinary` keeps it). Shutdown: `DisplayedTabModel::shutdown_plan()` names the stored
  ordinary selection (its `NavigationState` closes last) and, with the shown favorite, both get
  `TryCloseBrowser` (beforeunload) in `CanClose`; every other browser is force-closed.
- **Attach gate.** `EvaluateReplacement` treats a single pane by kind and id only (the former split
  slot is ignored) and a split by id plus slot. A created browser of unknown age waits like an
  uncreated one (one-shot 2 s fallback, not released by `allow_uncreated`). `ShownTab()` asserts in
  debug builds that the model's ordinary selection equals `Space`'s.
- **Lifecycle rules.** Any `DetachActiveTabObservers` (every selection change, space removal) ends a
  displayed favorite; re-selecting the already-selected tab or space does too (`ReturnToOrdinaryTab`).
  `ActivateFavorite` accepts global favorites and the active space's list only; another live
  space's list opens after switching to that space.
  `CloseFavoriteTab` drops the virtual tab and resets its record to the favorite URL. Removing a
  favorite (or deleting its bookmark) drops its records through `ReconcileFavoriteTabs`. Really
  deleting a space (`RemoveSpaceAtIndex`, never the reorder in `MoveSpace`) drops that scope's
  records and virtual tabs and removes its favorite list when one exists.
- **Session.** `SessionState::favorite_tabs` is optional in `session.json` (`space_id` absent means
  global); the schema version is still 1 and an old file loads with none. `BuildSessionState` writes
  each live virtual tab's current URL as its last URL. `RestoreSessionState` restores records before
  anything else (they belong to the library) and drops those whose favorite is gone. The display is
  never restored. Older builds ignore the key, so they drop these records only when they save.
- **Virtual-tab lifecycle (Task 7).**
  - *Split.* `DisplayedTabModel` captures the focused split member (the stored active tab) at
    favorite activation. `panes()` is the one place that decides the slots for view attachment and
    `ShownPanesForTest()` exposes it. Selecting any tab ends the display (as before), so a favorite
    moves to the other pane by selecting that pane's tab and activating the favorite again. It is
    never in both panes. Cmd+W returns only that pane.
  - *Attach gate.* `DisplayedTabModel::DidAttach` owns the generation and attached surface/slot
    identities. `EvaluateReplacement` lets a surface remain immediately, ignores dead surfaces,
    and refuses to remove a live view until its browser exists and is at least 100 ms old; only the
    generation-scoped 2 s fallback may pass an uncreated browser. BrowserWindow supplies CEF
    lifecycle snapshots and performs the physical attach.
  - *Sleep.* `CollectSleepInputs` includes the virtual tabs: the displayed one is `active` (never
    eligible), a hidden one follows `TabSleepPolicy`. `SleepTab` refuses the displayed one. The idle
    clock of the displayed tab is touched on every tick. A slept virtual tab keeps its record;
    `ActivateFavorite` reuses the same `TabId`, and its startup URL is the last URL.
  - *Invalid stored URL.* `ActivateFavorite` validates the record's last URL first. If it does not
    validate, the record is reset (`ResetToFavorite`) and a hidden existing tab's startup URL is
    reset, so the favorite opens at its favorite URL. Only an invalid favorite URL is a no-op: it
    returns false before it creates a record or a tab, and it sets `failed_bookmark_mutation_` with
    no retry. That status is written only into an empty slot, so a pending Retry or a library status
    is never replaced by an activation failure (activation is not a library write).
  - *Peek.* `FavoritePeekUrl` returns the bookmark URL of a listed favorite (global, or the active
    space's list); `PeekFavorite` opens it with `OpenPeek`. It never touches the virtual tab or the
    displayed favorite. The sidebar's Cmd/middle-click wiring is not in this layer yet.
  - *Agent.* `AgentOwnsTab(TabId)` is true only for an ordinary tab the agent opened. Virtual tabs are
    never agent-owned, so a displayed favorite is the person's tab. The agent bridge still lists
    spaces only.
  - *Removal.* `DeleteBookmark` runs through `RunBookmarkMutation`; `ReconcileFavoriteTabs` then
    drops every record of the bookmark, clears the displayed one's observer, and returns the slot to
    the selected ordinary tab. A failed mutation rolls back, so the display and its record survive.
  - *Still limited.* `RecordBlockedRequest(int)` searches the virtual tabs by browser identifier, but
    headless tests cannot create a browser, so only the `TabId` path (`RecordBlockedRequestForTab`) is
    unit-tested. `SetSidebarCollection` needs CEF and is not unit-tested. The tab strip's active entry
    is still the selected ordinary tab while a favorite is shown (the `displayed` flag is the mark).
- **Extension points.** A new favorite list kind goes into `FavoriteScope`'s users and
  `FavoriteListContains`. A new per-tab record field goes into `FavoriteTabRecord`,
  `ToSessionFavoriteTabs`/`FavoriteTabsFromSession`, and `FavoriteTabState` (session store). A new
  bookmark mutation is a lambda passed to `RunBookmarkMutation`. Any new `Tab` lookup must consult
  `virtual_tabs_` as well.
