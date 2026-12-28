<h1 align="center">Island</h1>

<p align="center"><strong>Your agent’s browser, too.</strong></p>

<p align="center">
  <a href="https://island.impelix.space/">Website</a> ·
  <a href="https://github.com/island-browser/island/releases">Download</a> ·
  <a href="docs/user-guide/README.md">User guide</a> ·
  <a href="CHANGELOG.md">Changelog</a>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/hero-dark.png">
    <img src="docs/images/hero.png" alt="The Island window: a sidebar with three tabs beside an article">
  </picture>
</p>

Island is an open-source web browser for macOS, Windows and Linux, with a sidebar of spaces and
built-in ad blocking. It is written in C++20 on the Chromium Embedded Framework. You can use it as
an everyday browser without any AI. If you already use a coding
agent such as Claude Code or Codex, Island can run it in a side panel and let it work with your
tabs, or have it research a question while you watch.

> **Early software.** Island is before 1.0 and its builds are **not signed**. Only macOS on Apple
> Silicon is run by hand. **The agent does not work on Windows yet:** Ask Agent, Research, Collect
> from tabs and the MCP endpoint need macOS or Linux.

This page describes **0.11.2**, the latest release. What has been added since is listed under
[In main, not released yet](#in-main-not-released-yet). The pictures come from development builds
and can differ a little from the release. The [website](https://island.impelix.space/) walks through
the interface.

## Research with a plan you approve

![Research plan: steps in three branches, waiting for approval](docs/images/plan.png)

Pick **Research** on a new tab and ask a question. The agent is told to propose a plan before it
opens any page.

```mermaid
flowchart LR
    Q[Your question] --> P[Agent proposes a plan]
    P --> E[You edit it]
    E --> R[You press Run plan]
    R --> T[Pages open as child tabs]
    T --> A[Report you can check]
```

- The plan is a graph or a list in a pinned **Plan** tab. Skip a step, add a branch (up to three
  levels), give a step its own instruction or ask the agent to expand it.
- Island sends the plan to be carried out only when you press **Run plan**. The agent cannot
  approve its own plan.
- The answer opens as a report. The agent is told to cite every claim, and the report lists the
  pages it opened, so you can check them.
- Edit the report, keep earlier versions, or save it as Markdown.

The agent is told not to purchase, post or delete, and to get your approval before a step that
needs a sign-in. In 0.11.2 these are instructions, not a block. Island asks you before many such
actions made through its browser tools, but
[not before all of them](docs/user-guide/agent/agent-panel.md#what-confirmations-do-not-stop).

## An agent beside the page

![The agent panel beside an article, with a sample question about it and the answer](docs/images/agent.png)

Press `⌘J` (`Ctrl+J`) to open the panel. Island does not include a model. It starts an agent program on your
computer: **Claude Code, Codex, OpenCode, Gemini CLI, Qwen Code, Goose** or any command that speaks
the [Agent Client Protocol](https://agentclientprotocol.com/).

The agent program and its account are your own. Claude Code and Codex start through `npx`, so they
need Node.js. [Choose an agent](docs/user-guide/agent/agent-panel.md#choose-an-agent) lists what
each one needs.

- Ask about the current page, a selection or a link.
- Let the agent open and switch tabs, navigate, click and type.
- **Collect from tabs** reads several tabs into one table that you can export as CSV, JSON or
  Markdown.
- A confirmation card appears before actions such as submitting a form. See
  [what it asks about](docs/user-guide/agent/agent-panel.md#confirmations).

Questions, and the page text the agent reads, go to the agent you configured and are handled under
that provider's terms.

## Everyday browsing

- **Spaces** keep separate tabs and website sign-ins for work, travel or study. Pin tabs, fold them
  into named groups, or make a **project** with notes and reports.
- **Command palette** (`⌘K`) finds tabs, spaces, bookmarks, history, reports and commands.
  `⇧⌘K` sends a query to Google, ChatGPT, Perplexity, Claude or Gemini.
- **Split view** (`⇧⌘S`) shows two tabs side by side. The divider is meant to move from the
  keyboard and menu, not by dragging. In 0.11.2 moving it does not resize the halves; `main` fixes it.
- **All tabs** (`⇧⌘A`) shows every space as searchable cards.
- **Ads and trackers** are blocked before they load, with Brave's `adblock` engine, EasyList and
  EasyPrivacy. You can allow a site. In 0.11.2, Peek cards are not covered.
- **Reader view** (`⌥⌘R`), **find in page** (`⌘F`) and **Peek**, which opens a `⌘`-clicked link in
  a floating card.
- **Tab sleep** puts tabs you have not used for a while to sleep. In 0.11.2 the page of a sleeping
  or closed tab keeps running, with its memory and sound, until you quit. `main` fixes this.
- **Bookmarks** with folders, and imports from Chrome-family browsers, Safari (macOS), Firefox and
  Arc.
- **Looks:** Native (the default), Arc or Graphite, in light or dark. Shortcuts can be rebound.

## Your data

Island has no analytics, telemetry or crash reporting, and no account or sync. History, bookmarks,
reports and settings are stored on your computer. The browser itself connects out for filter lists,
update checks and the searches you make, besides the pages you open and the agent you run. The
[privacy page](https://island.impelix.space/privacy/) lists what is sent and kept.

## In main, not released yet

None of this is in 0.11.2. To get all of it, [build from source](#build-from-source); the `nightly`
prerelease may have only part of it. The user guide follows `main`, so it describes these too.

- **A research only reads.** Island refuses its own tools that type, press buttons, run scripts or
  otherwise change a site. The agent program's own tools are outside Island, and a plain link visit
  can still change something on a badly built site.
  [What this covers](docs/user-guide/agent/research-and-plan.md#research-only-reads).
- **Sites can ask for the camera and microphone.** You choose Allow or Block per site and space.
  0.11.2 refuses every such request.
- **Safer pages:** Island's own cards for a page's messages, a page that explains an invalid
  certificate, and a question before you lose unsaved changes or a running download.
- **Address suggestions** from your tabs, favorites, bookmarks and history, and a **History** page
  where you can search visits and delete them.
- **Print** (`⌘P` / `Ctrl+P`) or save as PDF. On Linux, Print saves a PDF.
- **Full screen** for pages on macOS, and `⌘S` / `Ctrl+S` to hide the sidebar altogether.
- **Looks:** standard macOS menus, a new layout for Settings and for spaces in Arc and Graphite, and
  a choice of app icon.
- The agent conversation can fill the window.

The [changelog](CHANGELOG.md) has the full list, with the fixes.

## Install

1. **Download** from [GitHub Releases](https://github.com/island-browser/island/releases):

   | System | File |
   | --- | --- |
   | macOS, Apple Silicon | `island_browser-<version>-macosarm64.dmg` |
   | macOS, Intel | `island_browser-<version>-macosx64.dmg` |
   | Windows, x64 or ARM64 | `island_browser-<version>-windows64-setup.exe` or `-windowsarm64-setup.exe` |
   | Linux, x64 or ARM64 | `island_browser-<version>-linux64.deb` or `-linuxarm64.deb` |

   Each release also has portable archives and a `SHA256SUMS.txt`. A `vX.Y.Z` release is made once
   per version; `nightly` is a rolling prerelease of the last build of `main`.
2. **Open it.** The system warns you because the build is not signed. On macOS, drag Island to
   Applications, then allow it in System Settings > Privacy & Security, or run
   `xattr -dr com.apple.quarantine /Applications/Island.app`. On Windows, choose **More info**, then
   **Run anyway**.
3. **Start.** A Welcome card asks for a theme and offers to import from your other browsers.

On Debian and Ubuntu, install the package with `sudo apt install ./<file>.deb`.

Island checks for updates on GitHub and verifies the download's SHA-256 checksum. If it can write
to its own folder, it installs the update when you restart to update. A `.deb` install cannot, so
download the new package from the release page. More in the
[install guide](docs/user-guide/getting-started/install.md).

## First things to try

| Try this | macOS | Windows / Linux |
| --- | --- | --- |
| Jump to anything, or type a URL | `⌘K` | `Ctrl+K` |
| New tab, then Search, Ask Agent or Research | `⌘T` | `Ctrl+T` |
| Show or hide the agent | `⌘J` | `Ctrl+J` |
| Split view with the next tab | `⇧⌘S` | `Ctrl+Shift+S` |
| Fold the sidebar to a rail of icons | `⌘B` | `Ctrl+B` |
| Reader view | `⌥⌘R` | `Ctrl+Alt+R` |
| Shortcut cheatsheet | `⌘/` | `Ctrl+/` |

All of them are in [Keyboard shortcuts](docs/user-guide/reference/keyboard-shortcuts.md).

## Use Island from another MCP client

On macOS and Linux, Island serves its browser tools to Claude Code or another MCP client at
`http://127.0.0.1:<port>/mcp` on your machine, protected by a bearer token that changes on every
launch. **Settings > Agent & tools > MCP endpoint** shows the live config with a Copy button.
It looks like this:

```json
{
  "mcpServers": {
    "island": {
      "type": "http",
      "url": "http://127.0.0.1:<port>/mcp",
      "headers": {
        "Authorization": "Bearer <token>"
      }
    }
  }
}
```

Island also writes a discovery file, `agent-endpoint.json`, with the `url`, `token`, `transport`
(`streamable-http`) and `pid`. It lives next to your preferences:

| OS | Path |
|----|------|
| macOS | `~/Library/Application Support/Island/agent-endpoint.json` |
| Linux | `$XDG_DATA_HOME/Island/` or `~/.local/share/Island/agent-endpoint.json` |

For clients that only launch stdio MCP servers, use the bridge that ships next to the browser
binary (`island_mcp_bridge`, in `Island.app/Contents/MacOS/` on macOS). It finds the endpoint from
`ISLAND_MCP_URL` and `ISLAND_MCP_TOKEN`, then from `--endpoint-file <path>`, then from the
discovery file. Island must be running. Island's own agent panel and an external agent use the same
tools, and neither can approve or edit the Plan tab.

## Status and platforms

- **Unsigned builds only.** Versioned releases (`vX.Y.Z`, marked latest) and the `nightly`
  prerelease are not signed. Stable public release is blocked until signing and notarization
  verification exist.
- **Platforms.** The intended targets are `macosarm64`, `macosx64`, `windows64`, `windowsarm64`,
  `linux64` and `linuxarm64`. All six build and pass their tests in GitHub Actions. Only macOS
  arm64 is used by hand during development; see
  [docs/supported-platforms.md](docs/supported-platforms.md).
- **Not in scope:** browser extensions (they need CEF's Chrome runtime; Island uses Alloy), sync,
  profiles and accounts, and more than one top-level window.
- **Manual testing** is still incomplete. The
  [supported platforms page](docs/supported-platforms.md) lists what has and has not been checked.

## Build from source

Requirements: CMake, a C++20 compiler, Python 3, network access for the first configure
(GoogleTest), and a stable Rust toolchain for the ad blocker (without `cargo`, a no-op blocker is
built).

```bash
bash -n scripts/setup_deps.sh
./scripts/setup_deps.sh --dry-run
./scripts/setup_deps.sh
python3 scripts/deps.py verify
cmake -B build -S .
cmake --build build
ctest --test-dir build --output-on-failure
open build/src/main/island_browser.app
```

`scripts/setup_deps.sh` vendors the pinned CEF distribution into `third_party/cef/` and the Geist
fonts into `assets/fonts/`; both stay out of git. Smoke run on macOS:

```bash
open build/src/main/island_browser.app --args --island-smoke-test
pgrep -fl island_browser || true   # after quitting: no helper processes should remain
```

The AI-agent kernel and the search kernel also build standalone, without CEF:

```bash
cmake -B build-agent -S src/agent && cmake --build build-agent
ctest --test-dir build-agent --output-on-failure
python3 -m pytest tests/deps tests/package tests/design tests/version tests/scripts
```

Build-time detail: [AGENTS.md](AGENTS.md), [docs/release-process.md](docs/release-process.md).

## Project layout

| Path | Contents |
|------|----------|
| `src/main/` | The browser: CEF app and window, native chrome, tabs, spaces, local pages (`pages/`) |
| `src/agent/` | CEF-free agent kernel: MCP tools endpoint and ACP client |
| `src/search/` | CEF-free search kernel behind on-device history search |
| `src/content_blocker_ffi/` | Rust crate wrapping Brave's `adblock` engine |
| `tests/`, `bench/` | GoogleTest and pytest suites; benchmark support |
| `scripts/`, `deps/`, `cmake/` | Dependency vendoring, packaging, versioning, platform CMake |
| `docs/` | Process docs, specs and plans, and the [user guide](docs/user-guide/README.md) |
| `DESIGN.md` | The product and visual design narrative |

## Documentation

- [User guide](docs/user-guide/README.md): task-first help, written to be published on GitBook.
- [CHANGELOG.md](CHANGELOG.md): every release and the unreleased notes.
- [DESIGN.md](DESIGN.md): why Island looks and behaves the way it does.
- [docs/supported-platforms.md](docs/supported-platforms.md) and
  [docs/release-process.md](docs/release-process.md).

## Security

Found a security problem? Do not open a public issue. [SECURITY.md](SECURITY.md) says how to report
it privately.

## Contributing

- Read [AGENTS.md](AGENTS.md) first. Only units of an accepted spec and plan are implemented.
- Follow [docs/agent-workflow.md](docs/agent-workflow.md): claim the issue, work on a branch and
  open a pull request. Build and test locally: pull requests run only the checks that need no
  CEF build.
- Add your change to `## [Unreleased]` in `CHANGELOG.md`. Do not edit `VERSION` by hand: the
  project owner bumps it with `python3 scripts/version.py bump <part>` and merges the PR. Run
  `python3 scripts/version.py check` before committing version changes.
- Style: Google-based, 4-space indent, 100 columns, explicit `std::`, target-scoped CMake.

Licensed under the terms in [LICENSE](LICENSE).
