<!-- Parent: ../AGENTS.md -->

# Startup, relaunch, updater, content blocker and history

## Files

### `remote_debugging.{h,cc}`

CDP is closed by default (R-C1..R-C3): `kRemoteDebuggingPort = 0`; `IslandApp` strips `--remote-debugging-port/-pipe` from the browser-process command line through `PlanRemoteDebuggingSwitches` + `ApplyRemoteDebuggingPlan`. A developer opens it with `--island-dev-remote-debugging[=PORT]` (default 9222, 1024-65535; parsed by `DevCaptureOptions`, passed to `IslandApp` and `RunIslandMainProcess` by each `main_*`), which also adds `remote-allow-origins=http://127.0.0.1:<port>`, prints a stderr warning, and adds an About row. `ActiveRemoteDebuggingPort()` is the process-wide value.

### `relaunch_args.{h,cc}`, `browser_window_relaunch.cc`

R-D10: a second launch while Island runs. `IslandApp::OnAlreadyRunningAppRelaunch` always returns true (CEF never opens its default Chrome window) and passes `RelaunchUrls(args)` (http/https/bare hosts, max 20; switches and `file:` dropped) to `BrowserWindow::HandleRelaunch`, which shows/activates the window and calls `OpenNewTab` per address. macOS `open` URL events and default-browser registration are not implemented (#91).

### `updater.{h,cc}`

CEF-free updater core: SemVer precedence, GitHub releases parsing/selection (`kReleasesRepo`), per-target assets and `SHA256SUMS.txt`, URL/redirect allow-list, install detection, generated sh/cmd apply scripts, the `Updater` state machine behind the `UpdateFetcher` seam

### `sha256.{h,cc}`

Standard-library SHA-256 used to verify update downloads

### `cef_update_fetcher.{h,cc}`

`UpdateFetcher` over `CefURLRequest` (manual, allow-listed redirects; capped, hashed streaming)

### `content_blocker.{h,cc}`, `content_blocker_policy.{h,cc}`

RAII wrapper for the Rust engine plus CEF-free request-type, bypass, allowlist, and four-day refresh policy

### `cef_content_blocker.{h,cc}`

Background EasyList/EasyPrivacy cache loading, `CefURLRequest` refreshes, atomic engine publication, and request checks

### `history_recorder.{h,cc}`

Single-sequence background owner of the on-device history `SearchIndex`; records web navigations, rebuilds/flushes the bounded segment, queries, and clears history

### `dev_capture.{h,cc}` (`--island-dev-display=X,Y`)

Opens a test copy centered on the display containing the point (DIP, top-left origin of the main display) without taking the keyboard. `IslandApp` resolves it with `DevWindowBounds` before any window exists; a bad point logs the displays, opens nothing and exits with status 1. `BrowserWindow::background_bounds_` replaces `CenterWindow` through `GetInitialBounds` and skips `Activate` and the page focus. CEF's `Show` (window and overlays) activates the app on macOS, so `IslandApplication` drops `activateIgnoringOtherApps:` in these runs; launch the bundle with `open -g`. A launch with this flag against a profile that is already open leaves the running window alone.

## Updater and content blocker rules

- The updater policy (`updater.cc`, `sha256.cc`) is CEF-free like the stores above; only
  `cef_update_fetcher.cc` and the `BrowserWindow` glue touch CEF. The startup check is deferred and
  skipped for the smoke run (`persist_session` false) and under `ISLAND_DISABLE_UPDATES=1`, so
  startup stays offline. Release-contract details live in the comment at the top of `updater.h`.
- The content blocker is native (not an extension). It never intercepts main-frame or local-page
  requests. Cached lists live under the Island support directory in `content-blocker/`, refresh
  no more often than every four days, compile on `TID_FILE_USER_BLOCKING`, and are atomically
  published for IO-thread checks. `ISLAND_ENABLE_CONTENT_BLOCKER=OFF` exercises the no-op stub.
- Content blocker startup: cached lists load and compile on a file thread after the window exists, so requests of tabs restored at launch can pass until the engine is published (a few hundred ms); list downloads use `CefURLRequest` on the UI thread but compile off it, and `CefURLRequest` callbacks hand back a different wrapper object, so never compare it by pointer.

## History

- `HistoryRecorder` owns every `SearchIndex` call on one worker sequence. Browser navigation and
  title callbacks only enqueue work; palette queries return asynchronously to the CEF UI thread;
  periodic and clean-quit flushes never execute on it. On open, a persisted S0 segment is read back,
  capped to the newest 50,000 logical visits, and re-ingested into a fresh MemTable before rewrite,
  because S0 cannot flush a segment that predates its MemTable.
