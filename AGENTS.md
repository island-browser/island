# AGENTS.md

Island is a C++20 desktop browser built on CEF and native `cef_views`. It is not Electron.
The repository is public. History and past decisions: `docs/history.md`.

## Start a task

- Work is tracked in GitHub issues. The order is in issue #113.
- Before changing code, check that no one else has the issue or its files, add the label `в работе`
  and post your plan as a comment with the branch name.
- One issue, one branch, one small pull request with `Closes #n`.
- Bugs, leftovers and ideas you find become new issues, not extra changes in the same pull request.
  Create and label them yourself.
- Plan format, labels and handing work between agents: `docs/agent-workflow.md`.
- Read the `AGENTS.md` of the directory you change. It holds the details this file leaves out.
- Before changing a function or class, see who uses it: `scripts/code_graph.sh callers <symbol>` and
  `impact <symbol>`. Give it exact names. For anything else, or if it is not installed, use a normal
  search.
- "No callers" from the code map does not prove that code is unused. Before deleting code, also
  search for the name, build and run the tests. Details: `scripts/AGENTS.md`, "Code map".

## Decide or ask

- Do without asking, up to an open pull request: bug fixes, tests, documentation corrections.
- Agree in a few words first: new features and any visible change to the interface.
- Always wait for a yes: removing a feature, adding a dependency, releasing, deleting branches
  or worktrees, and anything that affects privacy or what leaves the user's computer.
- A large feature needs an accepted spec and plan in `docs/superpowers/` before code. For anything
  smaller the issue is enough.
- Only the owner merges.
- Out of scope: browser-store extensions, sync, accounts and multiple top-level windows.

## Which model does what

- Haiku writes small, clearly described code changes. Sonnet writes larger ones and takes over what
  Haiku did not manage. Opus does not write code.
- Opus reviews every pull request before it goes to the owner. The reviewer is never the author.
- Test runs, interface checks and screenshots go to Sonnet or Haiku.

## Interface

- `DESIGN.md` is the source for sizes, spacing and colors. Do not invent values in code. If the
  look changes, `DESIGN.md` changes in the same pull request, and `CHANGELOG.md` must agree with it.
- Show before and after screenshots, light and dark, in the Native look. Add Arc and Graphite
  when the change affects them.
- Look at the screenshots yourself before asking for review: alignment, spacing, icon size,
  clipped text. Passing tests do not show that it looks right.
- Without screenshots the pull request stays a draft and says "not checked visually".

## Build and test

- Build locally. Do not start GitHub Actions by hand unless asked.
- Never open Island windows, run interface tests or capture the screen on the owner's main
  display. Use a separate display, and only after the owner says it is a good moment.

```bash
./scripts/setup_deps.sh                      # once: CEF and fonts
cmake -B build -S . && cmake --build build
ctest --test-dir build --output-on-failure
python3 -m pytest tests/deps tests/package tests/design tests/version tests/scripts

# Agent code alone, without CEF
cmake -B build-agent -S src/agent && cmake --build build-agent
ctest --test-dir build-agent --output-on-failure
```

These open a window: `island_browser.app`, also with `--island-smoke-test` or
`--island-dev-capture`.

## Code

- Use explicit `std::`, target-scoped CMake commands and `.clang-format`.
- GCC and MSVC reject code that macOS clang accepts. Claim support for
  Windows, Linux or macOS x64 only after a native GitHub Actions build of that target.
- GCC: `BrowserWindow` inherits CEF handlers that declare the same typedefs. Use the C enum
  type, such as `cef_window_open_disposition_t`.
- MSVC: a new target with non-ASCII text needs `/utf-8`.
- `third_party/cef/` and `assets/fonts/` are downloaded. Never commit them.
- Do not grow `browser_window.cc` or `browser_chrome.cc`. New behavior goes in its own file with
  tests.

## Finish

- "Done" means checked. The pull request says what you ran, on which system, and what you did
  not check.
- README and the user guide describe only what works, and name the systems where it works.
- Add user-visible changes to `[Unreleased]` in `CHANGELOG.md`.
- Leave nothing on one computer only. Push the branch, and write in the issue what is done
  and what is left. Never run `git worktree prune` or `git gc` while unsaved work may exist.
- Keep local paths, personal data and secrets out of issues, commits and pull requests.

## Release

- Change the version only with `python3 scripts/version.py bump <part>`, in a pull request.
- Only a new `VERSION` on `main` builds the six targets and publishes a release and the nightly.
  Other merges build nothing. To build `main` in between, dispatch `build-release.yml` (when asked).
- A published version is never replaced. A later fix needs a new patch version.
- A stable release is blocked until signing and notarization work.

## Where things are

- `src/main/`: the browser and its interface. `src/agent/`: agent, MCP and ACP. `src/search/`:
  local search. Each has its own `AGENTS.md`.
- `tests/`, `scripts/`, `deps/`, `cmake/`, `.github/`: tests, tooling and releases.
- `docs/`: specs, plans, acceptance checklists and the user guide.
- The website is a separate repository, `island-browser/site`. It reads `VERSION`, `CHANGELOG.md`
  and the user guide at the newest release tag.

## Keep this file short

- Only rules that apply to every task belong here. Details go next to the code, history goes to
  `docs/history.md`. When a rule turns out to be wrong, fix it in the same pull request.
