# Sidebar/palette manual acceptance checklist

This is a template for the manual verification pass required by
[Unit U7 of the sidebar/palette implementation plan](../../docs/superpowers/plans/2026-08-12-island-sidebar-palette.md).
It cannot be completed from an automated/headless environment: every row below requires a human at
a real display, in an interactive session, on the target OS. Run it on macOS arm64 first (the only
target with local build/run evidence per `docs/supported-platforms.md`); repeat on other targets as
their native CI evidence lands.

Record the actual OS build/version, screen scale, and date at the top of each run. Attach
screenshots to `docs/sidebar-palette-visual-acceptance.md` (or the PR) as you go rather than only
at the end, so a partial run still leaves usable evidence.

## Accelerator deviation

The Phase 3 design fixes `Cmd/Ctrl+K` on the **command palette**; the sidebar/palette design
originally assigned `Cmd/Ctrl+K` to the **search palette**. As implemented (commit `c63641e`), the
command palette owns `Cmd/Ctrl+K` and the search palette uses **`Cmd/Ctrl+Shift+K`**. On macOS the
`NSMenu` owns these key equivalents because `CefWindow::SetAccelerator` never dispatches there, so
the menu wiring is part of what makes the shortcuts work. Every palette row below uses
`Cmd/Ctrl+Shift+K` for the search palette.

## Setup

```bash
./scripts/setup_deps.sh
cmake -B build -S .
cmake --build build
open build/src/main/island_browser.app
```

`Cmd/Ctrl+B` collapses the sidebar to a 52 DIP icon rail and expands it again. If it does nothing,
the feature is not wired in this build; stop and fix before recording any results.

## Cmd/Ctrl+B toggle (all platforms)

- [ ] **Collapse (macOS: Cmd+B):** press Cmd+B with the sidebar expanded. It becomes the 52 DIP
      icon rail, and moving the pointer over the rail does not expand it.
- [ ] **Expand:** press Cmd+B again. The full sidebar returns.
- [ ] **Repeated presses:** toggling quickly several times leaves the sidebar matching the last press.

## Search palette — open, navigate, submit (all platforms)

- [ ] **Open the palette:** press Cmd/Ctrl+Shift+K. On the first press the palette is created
      lazily; afterwards it is shown again, never recreated or destroyed. The query field is
      focused and five provider rows are listed in this exact order: ChatGPT, Perplexity, Claude,
      Gemini, Google.
- [ ] **Focus trap:** while the palette is open, Tab cycles only within the palette (query field,
      provider rows) and never escapes into the sidebar or the web content.
- [ ] **Arrow-key selection:** ArrowUp/ArrowDown move the highlighted provider row. Document
      whether selection wraps at the ends and which row is highlighted on open.
- [ ] **Enter submits the highlighted provider:** pressing Enter navigates the active tab to that
      provider's query URL (see the table below) and hides the palette.
- [ ] **Escape:** the palette hides, nothing navigates, and focus returns to the invocation point
      (the web content, by default).
- [ ] **Re-opening state:** after Escape or a submission, press Cmd/Ctrl+Shift+K again. Document
      whether the previous query text is preserved or cleared.
- [ ] **Command palette separation:** pressing Cmd/Ctrl+K must open the command palette, NOT the
      search palette. If the search palette appears on Cmd/Ctrl+K, the accelerator deviation
      resolution has regressed — record it as a failure.

## Per-provider submission (macOS arm64 first; live network required)

The palette performs exactly one validation — empty/whitespace-only queries are rejected — and
composes exactly `base + "?q=" + PercentEncodeQuery(query)` (RFC 3986 unreserved passthrough, every
other UTF-8 byte as uppercase `%XX`, spaces as `%20`). Expected bases, in palette order:

| Provider | Expected base URL |
| --- | --- |
| ChatGPT | `https://chatgpt.com/?q=` |
| Perplexity | `https://www.perplexity.ai/search?q=` |
| Claude | `https://claude.ai/new?q=` |
| Gemini | `https://gemini.google.com/app?q=` |
| Google | `https://www.google.com/search?q=` |

For each row: focus the query field, type `island browser test`, select the provider, press Enter.

- [ ] **ChatGPT:** active tab navigates to `https://chatgpt.com/?q=island%20browser%20test`; palette
      hides.
- [ ] **Perplexity:** active tab navigates to
      `https://www.perplexity.ai/search?q=island%20browser%20test`; palette hides.
- [ ] **Claude:** active tab navigates to `https://claude.ai/new?q=island%20browser%20test`;
      palette hides.
- [ ] **Gemini:** active tab navigates to
      `https://gemini.google.com/app?q=island%20browser%20test`; palette hides.
- [ ] **Google:** active tab navigates to
      `https://www.google.com/search?q=island%20browser%20test`; palette hides.
- [ ] **Multibyte and reserved characters:** submit `héllo / world?` on one provider and verify the
      address bar shows the percent-encoded form with uppercase hex (`%C3%A9`, `%2F`, `%3F`) and
      `%20` for spaces — never `+`, never lowercase hex.
- [ ] **Empty query:** press Enter with an empty or whitespace-only query: no navigation occurs and
      the palette stays open.
- [ ] **Provider rows announce:** via the OS accessibility inspector, each provider row exposes an
      accessible name of the form "Search with <provider> for <query>".

## Theme switch with the palette open

- [ ] **Light→dark with palette open:** switch the OS to dark mode while the palette is visible.
      The palette's surfaces re-assert their token backgrounds — no stale light-theme rectangles,
      no unreadable text, no flicker. Screenshot.
- [ ] **Dark→light with palette open:** same in reverse. Screenshot.
- [ ] **Sidebar under theme switch:** with the OS in the new theme, toggle the sidebar;
      the sidebar and rail colors match the active theme's tokens in both states.

## Regression carryover

- [ ] **Startup remains data-only:** opening/closing the palette and collapsing/expanding the sidebar
      triggers no network request; the only external request is an explicit provider submission
      (check a network monitor, not visual absence of a spinner).
- [ ] **One `CefWindow` throughout:** the palette is a window overlay — no second
      top-level window, Dock icon, or taskbar entry ever appears.
- [ ] **Popup rejection:** attempting to open a popup/new window is still rejected.
- [ ] **Smoke test and process cleanup:** `open build/src/main/island_browser.app --args
      --island-smoke-test` still shows the `ISLAND_PHASE1_SMOKE_OK` marker; after quitting
      normally, `pgrep -fl island_browser || true` shows no remaining helper processes.

## Sign-off

Fill in once every box above is checked on a given target:

| Target | OS build | Date | Verified by | Notes / known deviations |
| --- | --- | --- | --- | --- |
| macosarm64 | | | | |
| macosx64 | | | | |
| windows64 | | | | |
| windowsarm64 | | | | |
| linux64 | | | | |
| linuxarm64 | | | | |

**Instructions:**
1. Run this checklist on macOS arm64 first.
2. For each checkbox, test the behavior and mark complete. If a feature cannot be verified (e.g.,
   no network access for the live provider submissions), write "N/A — <reason>" instead of leaving
   it blank.
3. At the end, fill in the sign-off table with the target, OS build/version, date, and your name or
   identifier, including any platform-specific deviations.
4. Attach all screenshots and terminal output to `docs/sidebar-palette-visual-acceptance.md`.
5. Do not record any row as passing without an actual run; leave the table empty until then.
