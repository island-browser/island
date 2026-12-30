<!-- Parent: ../AGENTS.md -->

# Stores, session and web data

## Files

### `session_store.{h,cc}`

Session JSON round-trip with a `SessionError` taxonomy; loaded and saved by `browser_window_session.cc` and `backup.cc`. Schema stays version 1; 0.10 adds optional space members `web_data_key`, `import_key` and `routes` (written only when non-empty; a wrong-typed value loads as absent; unknown members are ignored)

### `session_save_scheduler.{h,cc}`

CEF-free debounce and max-latency decision for session saves (R-S2): a save is due 2 s after the last change and at most 10 s after the first unsaved one. The clock is a parameter; `MarkDirty` returns the deadline to arm, `Due` / `SaveFinished` / `Cancel` drive the owner. A failed save stays dirty but is not due until the next change.

### `space_routing.{h,cc}`

CEF-free host routing rules (R-R1). `NormalizeRoutePattern` takes a bare host or http(s) URL and gives a lowercase host without port, trailing dot or `www.` (IP literals, localhost and dotless names are rejected; the last-label rule is the address bar's). `RouteForUrl` matches the host and its subdomains, never a lookalike, longest pattern wins, and reads only http(s) (`WebUrlHost`). `AssignRoute` gives a host to one space and removes it from the others; `RemoveRoute` drops it. The rules live in `Space::routes()`. Applied by `browser_window_routing.cc` to explicit new tabs and Peek promotion. Extension points: a new rule kind is a new normalizer and a new branch in `RouteForUrl`; the window only calls these functions

### `web_data.{h,cc}`

CEF-free per-space web data on disk (R-D3, R-D5). A space's cookies live in `<root>/Spaces/<web_data_key>`, where the key is 32 lowercase hex digits from `std::random_device`. `IsValidWebDataKey` is the only gate: `SpaceWebDataPath` returns an empty path for any other key, so a hand-edited session cannot leave `Spaces/`. `WriteWebDataTombstone` writes `.island-delete`. `SweepWebData` (startup) removes tombstoned directories whose key is not live, keeps the directories still named by the session and clears their stale `.island-delete` markers (reported in `tombstones_cleared`), reports orphans (no tombstone, not live) without deleting them, and does nothing at all after a session load error. Directory names that are not keys are skipped. `EnsurePrivateDirectory` sets 0700 explicitly and returns `false` (`[[nodiscard]]`) when the directory cannot be created, is not a directory, or cannot be secured; a caller must not write cookies after a `false`. The window passes the root in (the caller owns `IslandWebDataRoot()`).

### `data_paths.{h,cc}`

CEF-free home of the platform data rule. `IslandDataDirectory()` is the directory the session, prefs, bookmarks and reports stores write to (their `DefaultXFilePath()` are `IslandDataDirectory() / name`); `IslandWebDataRoot()` is `ISLAND_DEV_CACHE_DIR` when set, else `Web Data` under the data directory (Windows: `%LOCALAPPDATA%\Island\Web Data`). Extension points: a new store delegates to `IslandDataDirectory()`; `src/agent` keeps its own copy and a test pins the two equal

### `prefs_store.{h,cc}`

Preferences JSON (theme, history capture, agent provider + custom command with migration from the old single command, agent panel state, agent trusted sites, shortcut overrides, update checks)

### Profile migration (0.10)

- `backup.{h,cc}`: backup entries are explicitly registered in `kBackupEntries`. Each new entry
  needs a validator and its empty value. Restore snapshots the existing files, resumes after an
  interrupted apply, and rotates space storage keys. Start processing after CEF acquires the profile
  lock, before constructing the window or loading preferences. An entry added after version 1
  shipped is `optional`: it is written under the backup's top-level `optional` object, not `files`
  (0.11.2 refuses an extra entry there), and a backup without it restores and leaves the current
  file (`commands.json`). An optional file that is damaged is left out of the backup, which says so.
- `browser_window_arc_import.cc` owns the Arc import merge. Space identities use the source's Arc ID.
  `browser_window_routing.cc` connects the CEF-free routing rules to foreground tab creation.
- Developer action `confirm_delete_space` opens the deletion confirmation for captures.

### Session persistence (0.10)

- `browser_window_session.cc` drives `SessionSaveScheduler` on the CEF UI thread. Session mutations use
  `MarkSessionDirty()`, usually through `UpdateChromeCollections()`. Mutations that bypass that
  projection need their own dirty mark. Smoke and ordinary headless windows never save.
- The scheduler debounces for two seconds and bounds a burst to ten seconds. Clean quit cancels
  scheduling and saves immediately. A malformed session is copied to `session.json.invalid.bak`
  before any replacement is written.

### CEF ownership seams

- **Per-space request context.** A space creates its context lazily. Persisting windows give
  each space a private directory under `IslandWebDataRoot()/Spaces` and enable session cookies
  on that context. Smoke and headless windows keep their site data in memory.
- CEF's cache root is the `Spaces` directory because persistent profiles must be its immediate
  children. Create the context with `CreateContext(settings, handler)` and wait for
  `OnRequestContextInitialized` before creating a view. Sharing the global context would share
  site data between spaces.
- **Per-tab browser seam.** `Tab` holds `CefRefPtr<CefBrowserView>` and `CefRefPtr<CefBrowser>`, but
  does not create them. `BrowserWindow` creates the view and calls `Tab::SetBrowserView`; the
  `CefBrowser` arrives later via `OnBrowserCreated` → `Tab::SetBrowser`. Both are null while a tab
  is not attached, so always null-check before use.
- The global CEF context leaves cookie persistence off. macOS uses the mock keychain switch
  and Linux uses the basic password store.

### `site_permissions.{h,cc}`, `permission_prompts.{h,cc}`, `permission_card_overlay.{h,cc}`

CEF-free rules and store for camera and microphone answers, keyed by the space's web data key, the
one request waiting for the person, and the card. `browser_window_permissions.cc` is the window
part. `Tab::asks_again` makes a saved Allow show the card again. It is set through
`SetTabAsksAgain`, which also updates a favorite's record, and is saved in the session as
`confirm_saved_access`. A typed address clears it only when its page commits.

## Closing without losing work

`download_guard.*` records running downloads and the space each runs in; `browser_window_close.cc`
asks on the close card before `CanClose`, `RestartToUpdate`, a tab close, deleting a space or
signing one out goes on. A page that closed reports nothing more about its downloads, so those
count until the file reaches the last known size or is gone; a partial file of unknown size counts
until Island quits. A card that cannot be shown does not hold up the close.

Unsaved changes: CEF can only say by closing a browser, which cannot be taken back for the tabs
that agreed when another refuses, so `unsaved_probe.*` dispatches `beforeunload` in each page
through DevTools and reads whether a handler objected (none counts on a page never touched). A
page that does not answer within 1 s does not hold up the close. Frames of another origin and
handlers that require a trusted event are not asked. Peek's page, a tab the agent closes, a tab
moved to another space and a removed favorite close without asking.
