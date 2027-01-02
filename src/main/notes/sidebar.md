<!-- Parent: ../AGENTS.md -->

# Sidebar, rail and chrome

## Files

### `browser_chrome.{h,cc}`

Native chrome layout; declares the `ChromeViewId` enum (`kRoot = 1001` …). Native's sidebar bottom is a footer with a switcher row (segments, `+`, overview, settings; `kRailSwitcherRow`) above the full-width Agent entry (`kRailAgentButton`); the toolbar has no Agent button under Native, and a collapsed rail relayout lays its toolbar content immediately so Back/Forward clear the macOS traffic lights

### `sidebar_state.{h,cc}`, `collapsed_rail.h`

CEF-free expand/collapse state (persistent choice in prefs `sidebar_collapsed`, transient expansion while editing the address from the icon rail) and the icon rail's metrics plus the space-dot raster

### `tab_folders.{h,cc}`, `browser_window_folders.cc`

Folders of pinned tabs: a `TabCollection` with `folder` set (`workspace.*`), so it shares names,
saving and header rows with groups and projects, and All tabs does not list it. The palette rows and
their ids are CEF-free; `BrowserChrome::WorkspaceRows` orders the sidebar.

### `page_card.h`, `macos/page_card_mac.mm`

Native macOS overlay that rounds and shadows the page card and repaints row/pill corners (`PageCardStyle`, `CornerPatch`); no-op elsewhere. `BrowserChrome::PushCornerPatches` runs on layout, pointer, tab-strip, space-switcher and sidebar changes and starts a 150 ms poll burst (8 quiet ticks), then a 1 s tick (`CornerPatchPollDelayMs`), because CEF reports no scroll events

### `row_raster.{h,cc}`

CEF-free rounded-rect raster used for favicon plates (and tested)

### `page_fullscreen.{h,cc}`, `browser_window_fullscreen.cc`, `fullscreen_hint.h`

Page full screen (macOS only, where the hint exists). `PageFullscreen` is the CEF-free rule for who
put the window in full screen. `BrowserWindow::MayEnterPageFullscreen` refuses a hidden tab, a
waiting agent card, the expanded agent conversation, an Escape in the last 500 ms (the request may
still be on the way) and a page the agent used in the last 5 s. A refusal is posted
(`RefusePageFullscreen`): an exit from inside the callback leaves the page waiting forever. Anything that needs the chrome must end
it: commands outside `KeepsPageFullscreen`, `DetachActiveTabObservers`, the agent panel, a
confirmation. Escape has two routes, `OnPreKeyEvent` and `RunEscapeShortcut`.

## Collections, space menu, New tab, fullscreen

- Sidebar collections (Bookmarks 0.9): `SidebarCollectionSnapshot` (`browser_chrome.h`) carries the
  global favorites, the current space's favorites, the tab rows and the failure status. To add a
  collection: add its field to the snapshot, build it in `BrowserWindow::BuildSidebarCollection`,
  render it in `BrowserChrome::AddFavoriteSections` (expanded) or `AddCollapsedFavorites` (rail), and
  route clicks through a `CollectionButtonAction` plus a `BrowserChromeHost` virtual. Pure rules
  (strip fit, names, headers, the Tabs-header placement, row heights, fills, favorite ink) live in
  `sidebar_collection.{h,cc}`. Favorite text and glyph colors repaint only on a theme change:
  `BrowserChrome::ApplyFavoriteInk` (from `ApplyCollectionTheme`, never hover) paints
  `FavoriteInkPlan`; add a themed favorite surface as a plan target plus an `ApplyFavoriteInk` case. The contract tests project the tab strip with
  `BrowserChrome::SidebarCollectionContract` (its tabs part is `TabStripContract`, shared with
  `CollectionCountContract`), the rail with `CollapsedRailOrder` and the failure row with
  `BookmarkStatusContract`. The header-row, strip, "tabs follow favorites" and rail-separator
  conditions are the functions `GlobalHeaderRowVisible`, `GlobalStripVisible`,
  `FavoritesPrecedeTabs` and `CollapsedRailSeparatorVisible`, called by both the builders and the
  projections; button names come from the same `*AccessibleName` helpers. Tab row fills (R15) go
  through `TabRowFill`, and the failure row's colors through `BookmarkStatusRowColors`. The
  new `ChromeViewId`s are `1081`–`1093` (`1093` is the global header row holding the label and the
  trailing "+"); `1052` (collapsed New Tab) is retired and never reused. The New tab row returned
  on 2026-10-26 with two new ids: `1094` (`kTabsNewTabRow`, the expanded row after the
  last tab, built by `AddNewTabRow` and projected by `TabStripContract`) and `1095`
  (`kCollapsedRailNewTab`, the rail's "+" after the tab icons, built by `AddCollapsedNewTab` and
  listed last by `CollapsedRailOrder`). Both run `CollectionButtonAction::kNewTab`, which calls
  `ExecuteBrowserCommand(BrowserCommand::kNewTab)`; `ApplyNewTabVisual` paints them with the
  neutral `FooterAgentPlate` plate and is hover-tracked in `RefreshRowHover`.
  Named groups (`1096`, `kWorkspaceHeader`): `AddWorkspaceHeader` builds the header row and
  `ApplyWorkspaceHeaderVisual` repaints it on theme and hover; `TabRowIndentDip` is the only source
  of a tab row's indent (named group plus research branch). `kFaviconCanvasDip` is the image width
  that lines labels up with the tab titles; reuse it for any new row with a leading glyph.
  Space menu (`space_menu.h/.cc`): a click on the ACTIVE space's segment or rail icon runs
  `kActivateSpace`, which calls `BrowserChromeHost::ShowSpaceMenu` (any other space is selected
  as before). `BrowserWindow::OpenSpaceMenu` shows `SpaceMenuPaletteCommands(can_delete)` on the
  command palette in a `space_menu_open_` mode (the palette is created lazily, like Cmd+K).
  Submitting a row goes through `ParseSpaceMenuCommandId` and `ScheduleSpaceMenuCommand`, which runs
  `RunSpaceMenuCommand` on the next UI task after the palette releases its overlay. Rename calls
  `BeginSpaceRenaming`, Change icon `ShowSpaceIconPicker`, a colour `SetSpaceColorFromHex` then
  `MarkSessionDirty` and `ApplyAppearance`, New space `kNewSpace`, Delete space `kCloseSpace` (no
  confirmation, the same as the existing command). The colour presets live in
  `kSpaceMenuColorChoices`, shared with New Space. To add a row, extend `SpaceMenuAction`, the
  builder, the parser and `RunSpaceMenuCommand`. Dev capture: `space_menu` opens it (the macOS
  selector is `openSpaceMenu:`, `IslandApp::OpenSpaceMenu`).
  `BrowserChrome::SpaceSegmentClickFor` decides the routing (active → menu, other → select).
  Hover fills of the New tab row use `NewTabRowFill` (the tab row's `TabRowFill`) and
  `NewTabCornerPatch` (the tab rows' 8 DIP radius), both listed in `ComputeCornerPatches`.
  Fullscreen: `OnWindowFullscreenTransition` tracks `fullscreen_`; `ResolvedTokens` drops the
  frameless `titlebar_band_dip` (the traffic-light inset) while fullscreen, so the rail and the
  navigation row stop reserving room for hidden buttons, and restores it on exit. Tests read it
  through `TitlebarBandDipForTest`.
  The expanded New tab row sits in a wrapper panel that keeps `kNewTabFocusInsetDip` (4 DIP, the
  ring's outset) on every side, so its keyboard focus ring is not clipped by the tab list;
  `ComputeTabStrip` height counts the wrapper. The collapsed rail's "+" sits in a wrapper that
  keeps `kCollapsedRailNewTabRingInsetDip` (4 DIP) above and below it (`collapsed_rail.h`);
  `UpdateCollapsedTabListSize` adds `kCollapsedRailNewTabPadDip` to the list height.
  Dev capture: `favorite:global:<i>` and
  `favorite:space:<i>` show the i-th favorite (`IslandApp::ActivateFavoriteForDev`), and
  `focus:global_favorite:<i>` moves keyboard focus to the i-th global strip icon
  (`IslandApp::FocusGlobalFavoriteForDev`); `focus:new_tab` moves it to the New tab control that
  is drawn (`IslandApp::FocusNewTabForDev`, the expanded row or the collapsed rail's "+").

On macOS two things only show in a window. An Escape during the full screen animation arrives at
`-[NSApplication sendEvent:]` and nowhere else, so `main_mac.mm` takes it there, only until the window has finished
entering and only for the browser window without a sheet. Page views ask for
a 1 DIP preferred size: otherwise the pane that was full screen keeps its width after the exit and
pushes the other one out.
