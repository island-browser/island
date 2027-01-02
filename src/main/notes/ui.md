<!-- Parent: ../AGENTS.md -->

# Address field, pages, palette and overlays

## Files

### `address_bar_model.{h,cc}`

Address field text/editing state. `kAddressPlaceholderText` is drawn (textfield placeholder; Native's idle label) only while the field is empty and at rest, never stored as text. `UpdateSearchQuery` shows a search engine's query as the resting text

### `address_suggestions.{h,cc}`, `suggestion_overlay.{h,cc}`, `browser_window_suggest.cc`

The list under the address field. CEF-free: ranking (`RankAddressSuggestions`: tab, favorite, bookmark, history; one row per page), the highlight (none until an arrow key) and the card geometry. The card is an overlay with `can_activate=false`, so the field keeps the keyboard; it is destroyed when hidden. A row opens on the mouse press reported by `mouse_down_monitor.h` (macOS), because the field may lose focus before a release. Candidates are only on-device data: adding a network source is a privacy change that needs the owner's decision

### `address_input.{h,cc}`

CEF-free address-bar heuristic: explicit scheme / host-like text becomes a URL (bare hosts get `https://`), everything else is a web search. Used only by `BrowserWindow::ResolveAddressInput`

### `search_engine.{h,cc}`

CEF-free table of web search engines (Google default, DuckDuckGo, Yandex), `BuildSearchUrl`, `SearchQueryFromResultsUrl`, and the start page's remembered mode. Address display rule: `BrowserWindow::UpdateAddressBarForNavigation` shows the query, not the URL, when `SearchQueryFromResultsUrl` matches the committed URL (https, the row's host or one of its `extra_results_hosts` (Yandex: yandex.ru, ya.ru), the exact path, its query parameter; other parameters ignored). The helper returns nullopt, so the URL shows, when the decoded query classifies as a URL (`ClassifyAddressInput`), holds a control, is not valid UTF-8 (`IsShowableQuery`), or has a non-ASCII code point that is not a letter, mark, number or space separator (`IsDisplayShownNonAscii` over the generated `query_display_ranges.h`; regenerate with `scripts/gen_query_display_ranges.py`). The URL stays in the tab (Copy URL, the agent, bookmarks). To recognise another engine, add its row to the table; the match is derived from `url_prefix`, so no second list exists, and `GivenEveryEngineRow...` checks each row's shape. Bing is not in the table, so its results URLs are shown as they are

### `start_tiles.{h,cc}`

CEF-free speed-dial model for the start page: `BuildStartTiles` turns the most-visited history into at most six `{title, url, host}` tiles (http/https only, no credentials, one per host, host as the label fallback); `IsWebTileUrl` guards `open_tile`. `BrowserWindow` refreshes them on the page's `ready` message from `HistoryRecorder::MostVisitedAsync`, which groups visits by `WebUrlHost` before its limit of six applies

### `site_search.{h,cc}`, `system_locale.cc`

CEF-free table of sites the field can search (`SiteSearchSites`), exact keyword match (`MatchSiteSearch`, ASCII and Cyrillic case ignored; never a prefix, so Tab keeps traversing), `BuildSiteSearchUrl` and the Wikipedia language. The chip and hint state is `BrowserWindow::site_search_` / `site_search_hint_` (in `browser_window_suggest.cc`), presented by `BrowserChrome::SetSiteSearch`; it ends with the edit and when the shown tab changes. While a chip is set the suggestion list stays closed. Focus traversal takes Tab before the textfield delegate sees it, so `main_mac.mm` takes it in `sendEvent:` while the hint is shown; Windows and Linux have no such step yet and show no hint. Check keys with the `press:` and `type:` dev actions, not by calling `EnterSiteSearch`. Separate from `SearchEngines()` and `SearchProviders()`. Check a new site's results address in a browser before adding it

### `address_indicators.h`

CEF-free rules for the Native address-field indicators (`ComputeAddressIndicators`: shield count capped at "9999+", Reader, agent state). `BrowserWindow::RefreshAddressIndicators` recomputes them on tab/space switch, blocked request, Reader change and agent session change and calls `BrowserChrome::SetAddressIndicators`; the shield opens Settings > Privacy (no blocker popover exists), the dot toggles the agent panel. The agent state is window-wide because the agent drives the active tab

### `local_page.{h,cc}`, `local_pages_html.h`, `pages/*.html`

Embedded HTML surfaces loaded as `data:` URLs. Settings and Start are ordinary tab documents; their messages are accepted only when the hosting tab's main frame is the exact generated URL. The agent panel, All tabs and Bookmarks remain content-slot surfaces. `pages/agent.html` renders sent page and quote chips from each user transcript item's optional `context` object above its bubble, with neutral token-only chips; sent quotes reuse the composer's one-line ellipsis span. Page→native messages travel as `\x01island:` console messages, native→page state through `islandRender(state)`.

### `pages/settings.html`

Settings shell, loaded in one ordinary tab per window: a section list (`data-pane` items, `aria-current`) over one `<section id=...>` pane at a time, laid out as a header row with search over rows; the version is on the About pane. `settings.appearance.base_look` decides whether Space colors and Sidebar tint show (hidden for Native). `ShowSettingsSection` and dev `settings:<section>` focus the existing tab and carry a `focus_seq` from `SettingsFocus` (`settings_focus.h`), so a repeated section opens again; the request remains pending until that tab's current document is ready. The tab is not session-restored; only a tab whose main frame is exactly `SettingsPageUrl()` may send Settings messages, and agent tools refuse it before navigation or DevTools calls.

### `keymap.{h,cc}`, `macos/keymap_menu_mac.{h,mm}`

Configurable shortcuts: `KeyAction` ids, `Mod+Shift+K` binding text, defaults, conflicts, VK and macOS key-equivalent mapping, keycap glyphs (`FormatKeyGlyphs`) and the ten `CheatsheetRows`. An override reapplies both CEF accelerators and macOS NSMenu key equivalents immediately.

### `cheatsheet_overlay.{h,cc}`

The ⌘/ shortcut cheatsheet: CEF-free `CheatsheetLifetime` (toggle, detach, `OutsideMouseDownCloses` → `OverlayStep`) and the 320 DIP bottom-right card, created on show and destroyed on hide (see `overlay_lifetime.h`). A mouse press outside the card closes it through `mouse_down_monitor.h`; focus and window activation never do. Escape reaches it through the stop-loading route, where the cheatsheet comes before a peek

### `download_list.{h,cc}`, `downloads_card_overlay.{h,cc}`, `browser_window_downloads.cc`

`DownloadList` is the CEF-free record of this run's downloads, keyed by browser and download id; it
is never written to disk. `DownloadGuard` stays the record of what quitting would stop. A row whose
page stopped reporting shows no percentage, and `CheckFiles` settles it from the file. Card presses
are posted to the next task, because they rebuild or destroy the card that is handling them.
`reveal_file.h` shows a file in the file manager and never opens it (`macos/`, `windows/`, `linux/`).

### `mouse_down_monitor.h`, `macos/mouse_down_mac.mm`

Reports every mouse press the app receives (an `NSEvent` local monitor, passed through unchanged), installed only while an overlay that closes on an outside click is shown; no-op elsewhere

### `native_handle.h`

`NativeHandlePointer`: turns `cef_window_handle_t` (a pointer on macOS and Windows, an X11 id on Linux) into the `void*` the native helpers take

### `overlay_lifetime.h`, `overlay_card.h`

CEF-free overlay rule (an overlay exists only while its surface is shown, because a live `CefWindow` overlay blocks mouse input on macOS) and the solid-color `OverlayFillDelegate` that re-asserts its color on theme change

### `find_bar_model.{h,cc}`, `find_bar_overlay.{h,cc}`

CEF-free find-bar state (query, match case, "n of m", the `FindRequest` each gesture needs) and the overlay card shown only while the bar is open; `browser_window_find_reader.cc` wires both to `CefBrowserHost::Find` / `OnFindResult`

### `reader_mode.{h,cc}`, `reader/`

Reader view: `reader/reader_extract.js` (injected through DevTools `Runtime.evaluate`, returns a whitelist tree) and `reader/reader_page.html` (the document, embedded like `pages/`); `reader_mode.cc` builds the data: URL. Per-tab `ReaderSession`s record the origin page and the document's URL hash; its messages (`reader_settings`, `reader_exit`) are accepted only with that document's token

### `icon_catalog.{h,cc}`

Resolves icon names/sizes/scales against `resources/island/icons/manifest.json`

### `space_icon_cache.h`

Template cache of rasterized space icons keyed by id, size and color (`SpaceIconCache<Image>`); a failed load is retried and `Clear()` drops entries. Used by `IconCatalog::LoadSpaceIcon` so switchers do not reread PNGs on each update

### Command palette kinds (Native presentation)

- `kPaletteKindStyles` in `command_palette.cc` is the one table for the palette's result kinds:
  group header, sentence-case label, legacy uppercase label and row icon (`PaletteRowIcon`, mapped
  to a Lucide `ChromeIcon` in `command_palette_view.cc`). To add a kind, add its enum value, one row
  in that table, and the icon mapping; `CommandPaletteNativeStyleTest` checks each kind is listed once.
- Shortcut keycaps come from `PaletteCommandEntry::shortcut_action_id`: `BrowserWindow` resolves the
  current binding when the palette opens. Never hard-code a key in the view.
- `BrowserChrome::NativeKeycapColors` supplies the keycap plate (border_strong in Native light).

### Welcome and overlay focus

- `WelcomeFlow` and `CommandPaletteView` both report show/hide through
  `OnOverlayFocusRingChanged`; `BrowserWindow::ApplyAddressFocusColors` owns the single window
  focus color, calls `ThemeChanged()` after each transition, and restores the address treatment
  when the last overlay closes. Do not set `CEF_ColorFocusableBorderFocused` inside either view.
- The Native welcome card's 12 DIP raster caps sit in exact-size `CefPanel` delegates. Their image
  buttons must keep zero insets or CEF clips the cap into a detached strip. While welcome is shown,
  `BrowserWindow` hides the attached `CefBrowserView`s because the macOS browser compositor can
  otherwise paint start-page controls above the CEF overlay; hiding the welcome restores them.
  This applies to Native only (`WelcomeHidesPageViews` in `overlay_lifetime.h`). The decision is
  re-applied on every attach (`BrowserWindow::ApplyPageViewVisibility`, called from
  `AttachActiveTabBrowserView`), so a view attached or re-attached during the welcome follows it.
- Palette shortcut keycaps: Native keeps a fixed 104 DIP right column on every row (so kind labels
  line up) and shows the keycap plate inside it at its natural width; other looks hide the column.

## Space icons, palette commands, color mode

- Space icons (add one): (1) add the locked Lucide SVG source (see `tools/icon_pipeline/AGENTS.md`) and its
  entry in `tools/icon_pipeline/icon-sources.lock.json`; the pipeline pins that file with `kLockHash` in
  `tools/icon_pipeline/icon_pipeline.cc`, so update the constant with the lock; (2) add its entry to
  `kSpaceIconChoices` in `space_icon.h` (the array size changes with it); (3) run
  `tools/icon_pipeline/run.sh generate` to regenerate the PNGs and `run.sh verify` to check them; (4) update the PNG count in the root
  `CMakeLists.txt` (`1152` now), `scripts/package_resources.py`, `resources/island/AGENTS.md` and `tools/icon_pipeline/AGENTS.md`.
  Icons Island draws itself and gives by chance are listed in `rare_space_icons.h` instead.
  The command palette's picker (`kSpaceIconCommandPrefix`, `space_icon_picker_open_`) and the
  switchers read that list, so they need no edit. Sessions store only the id; unknown ids load as
  none.
- Palette commands: `BrowserWindow::PaletteCommands(const BookmarkCommandState&)` is the registry for
  ordinary palette action rows. `CurrentBookmarkCommandState()` supplies the space name, whether the
  page on screen can be bookmarked, and the page's position in the global and space lists, so favorite
  labels say Add or Remove and the reorder rows (`move_global_favorite_left/right`,
  `move_space_favorite_up/down`) appear only for a favorite that can move that way. Add a
  `PaletteCommandEntry` there, route its stable id in `RunPaletteCommand`, and add a window test.
  Bookmark and favorite commands set `PaletteCommandEntry::bookmark_group`: they list under the
  "Bookmarks" header (`PaletteGroupHeader`) after the general "Commands", then the bookmark rows under
  the same header. `ComposePaletteResults` keeps that order for an empty query too.
  Bookmark results remain `kBookmark`; `PaletteBookmarkEntries()` gives one row per library bookmark
  in folder order, with its folder and every presented favorite scope joined into one label
  ("Global, Work"; a removed space's list is skipped). The view prints folder and scope as muted
  text after the title (`result_details_`).
- Bookmark commands that change the page resolve it through `CurrentBookmarkablePage()` when the
  command runs: the displayed favorite's virtual tab when one is shown, else the selected tab, and
  nothing while a local page fills the slot or the URL is not http(s). The page and the add-or-remove
  or position decision are captured before `RunBookmarkMutation`, and the lambda only applies them. So
  a Retry repeats the same change to the same page, even after the displayed page has changed. A refusal
  ("Only web pages can be favorites.") reaches the status. A successful move sets `bookmark_notice_`,
  and the sidebar status row shows it as "Moved <title> to position N of M" (`BookmarkStatusSnapshot::ok`,
  neutral colors). Any later mutation or Dismiss clears it.
- Palette sub-picker: `ShowSpaceIconPicker` reopens the palette with only the icon rows
  (`SpaceIconPaletteCommands`) and a `space_icon_picker_open_` flag that makes the next submit set
  the icon. Each command submit must reach the host after the palette released its overlay, so the
  picker is scheduled with `ScheduleSpaceIconPicker` (a posted task). To add another palette command,
  append a `PaletteCommandEntry` to the list `BrowserWindow::PaletteCommands` returns and handle its
  id in `BrowserWindow::RunPaletteCommand` (a command selection reaches it through
  `OnCommandPaletteSubmitted`). Return re-applies the field's text through
  `CommandPaletteModel::SetQuery`, which is a no-op for an unchanged query: resetting the highlight
  there once made Return submit row 0 whatever the arrow keys chose (so the icon picker never
  opened).
- Web color mode: the Light and Dark themes also set the pages' `prefers-color-scheme` (and
  scrollbars) through `CefRequestContext::SetChromeColorScheme`. `BrowserWindow::ApplyWebColorScheme`
  runs from `ApplyTheme` and `Space::SetWebColorScheme` stores the mode, so a context created later
  gets it too; System passes `CEF_COLOR_VARIANT_SYSTEM`. The setter compares the current mode first,
  because the color-mode change notifies the theme path again. The local pages (agent panel,
  Settings and the rest) use the global context, so `ApplyGlobalWebColorScheme`
  (`web_color_scheme.cc`) sets it as well: left on the system scheme, opening one of them turned the
  tab pages and the window's text colors back to it.

## Native address field

- Native address controls (location glyph, shield, field holder, reload, reader, agent dot) sit in
  `address_inner_`, which takes the ring inset. While the field is focused `ComputeCornerPatches`
  rounds that panel's corners to the inner radius (8 - 2 = 6) with the accent as the outside color,
  so the 2 DIP ring keeps one width at the ends; square child corners would cut a notch into it.
- In every look the textfield sits 2 DIP inside `address_inner_` on all four sides: Chromium's
  plate-colored textfield ring is drawn there and would otherwise thin the outline. The inner
  corner patch (`AddressRingCornerPatch`) is painted before the outer one, which trims it;
  `ApplyCornerPatches` stacks patches in order.
- Native address focus ring: Chromium's inner textfield ring is `CEF_ColorFocusableBorderFocused`,
  clamped to a minimum contrast against `CEF_ColorWindowBackground`; a dark ring is lifted to a
  grey (94,94,94). While the Native address field is focused `BrowserWindow::ApplyAddressFocusColors`
  sets the ring to the plate fill and the window background to the opposite extreme
  (`BrowserChrome::TextfieldFocusRingColor/Backdrop`), so only the row's accent ring shows. Focus
  and blur call `SetAddressFocusRingSuppressed`, which repaints just those colors and calls
  `ThemeChanged` (the chrome reapplies its colors); it never runs a full `ApplyTheme`, and other
  looks skip the repaint because their helpers do not change.
