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

Island is an open-source desktop browser for people who want an AI agent to work **in their
browser**, where you can follow the pages it opens. You keep your tabs, spaces and sign-ins; the
agent you already use works beside them. What the agent program does with its own tools is outside
Island. You can also use it as an everyday browser without an agent, with a sidebar of spaces and
built-in ad blocking.

It is for you if:

- you already use **Claude Code, Codex, Gemini CLI** or another agent, and want it to read and act on
  real web pages;
- you research things across many tabs, such as a purchase, a trip or a technical question, and
  want an answer whose sources you can open;
- you like a calm browser with vertical tabs and spaces, and no account or telemetry.

## What makes it different

- **You approve research before it is carried out.** The agent is told to propose a plan first. You
  edit it, and only then does Island send it to be carried out.
- **You bring the agent.** Island ships no model and sells no subscription. It runs the agent
  program on your computer, with your account.
- **You can follow the work.** Pages the agent opens in Island are ordinary tabs, and Island asks you
  before many actions that matter. The agent program's own tools are outside Island.
- **The browser itself is native.** The window, sidebar and palettes are C++ on the Chromium
  Embedded Framework, not Electron.
- **It is open.** The code is MIT licensed, and other MCP clients can use the same browser tools.

> **Early software.** Island is before 1.0 and its builds are **not signed**. Only macOS on Apple
> Silicon is run by hand. **The agent does not work on Windows yet.** This page follows the current
> code: the latest release, 0.11.2, does not have all of it yet, including read-only research,
> camera and microphone access, printing, the History page and `⌘S`. It also has faults fixed
> since, such as sleeping tabs that keep running, and bookmarks, history entries and typed
> addresses that do not open from the command palette. Ads are not blocked in Peek cards there. See
> the [changelog](CHANGELOG.md).

## Working with your agent

Press `⌘J` (`Ctrl+J`) to open the panel beside any page.

![The agent panel beside an article, with a sample question about it and the answer](docs/images/agent.png)

- Ask about the current page, a selection or a link.
- Let the agent open and switch tabs, navigate, click and type.
- **Collect from tabs** reads several tabs into one table that you can export as CSV, JSON or
  Markdown.
- A confirmation card appears before actions such as submitting a form. A card is a question, not a
  ban, and [not everything is asked about](docs/user-guide/agent/agent-panel.md#what-confirmations-do-not-stop).

Island works with **Claude Code, Codex, OpenCode, Gemini CLI, Qwen Code, Goose** or any command that
speaks the [Agent Client Protocol](https://agentclientprotocol.com/). The agent program and its
account are your own. Claude Code and Codex start through `npx`, so they need Node.js.
[Choose an agent](docs/user-guide/agent/agent-panel.md#choose-an-agent) lists what each one needs.

## Research with a plan you approve

![Research plan: steps in three branches, waiting for approval](docs/images/plan.png)

Pick **Research** on a new tab and ask a question.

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
- The agent cannot approve its own plan.
- The answer opens as a report. The agent is told to cite every claim, and the report lists the
  pages it opened, so you can check them.
- Edit the report, keep earlier versions, or save it as Markdown.

A research only reads: Island refuses its own tools that type, press buttons, run scripts or
otherwise change a site. The agent program's own tools are outside Island, and a plain link visit can
still change something on a badly built site. See
[what this covers](docs/user-guide/agent/research-and-plan.md#research-only-reads).

## Everyday browsing

- **Spaces** keep separate tabs and website sign-ins for work, travel or study. Pin tabs, fold them
  into named groups, or make a **project** with notes and reports.
- **Command palette** (`⌘K`) finds tabs, spaces, bookmarks, history, reports and commands.
  `⇧⌘K` sends a query to Google, ChatGPT, Perplexity, Claude or Gemini.
- **Address suggestions** come from your tabs, favorites, bookmarks and history.
- **Split view** (`⇧⌘S`), **All tabs** (`⇧⌘A`) as searchable cards, and **Peek**, which opens a
  `⌘`-clicked link in a floating card.
- **Ads and trackers** are blocked before they load, with Brave's `adblock` engine, EasyList and
  EasyPrivacy. You can allow a site.
- **Reader view** (`⌥⌘R`), **find in page** (`⌘F`), **print** or save as PDF (`⌘P`).
- **Tab sleep** frees the memory of tabs you have not used for a while.
- **Bookmarks** and **history** pages, and imports from Chrome-family browsers, Safari (macOS),
  Firefox and Arc.
- **Looks:** Native (the default), Arc or Graphite, in light or dark. Shortcuts can be rebound.

## Your data

Island has no analytics, telemetry or crash reporting, and no account or sync. History, bookmarks,
reports and settings are stored on your computer. Questions, and the page text the agent reads, go to
the agent you configured and are handled under that provider's terms. The browser itself connects out
for filter lists, update checks and the searches you make, besides the pages you open and the agent
you run. Sites get the camera or microphone only if you allow it, per site and space. The
[privacy page](https://island.impelix.space/privacy/) lists what is sent and kept.

## Install

The latest release can be older than this page. The [changelog](CHANGELOG.md) marks what is not
released yet.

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
| Hide or show the sidebar | `⌘S` | `Ctrl+S` |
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

## Take part

Bug reports and ideas are welcome in [issues](https://github.com/island-browser/island/issues). To
change the code:

- Read [AGENTS.md](AGENTS.md) first. A large feature needs an accepted spec
  and plan; for anything smaller an issue is enough.
- Follow [docs/agent-workflow.md](docs/agent-workflow.md): claim the issue, work on a branch and
  open a pull request. Build and test locally: pull requests run only the checks that need no
  CEF build.
- Add your change to `## [Unreleased]` in `CHANGELOG.md`. Do not edit `VERSION` by hand: the
  project owner bumps it with `python3 scripts/version.py bump <part>` and merges the PR. Run
  `python3 scripts/version.py check` before committing version changes.
- Style: Google-based, 4-space indent, 100 columns, explicit `std::`, target-scoped CMake.

Licensed under the terms in [LICENSE](LICENSE).
