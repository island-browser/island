<!-- Parent: ../AGENTS.md -->
<!-- Generated: 2026-08-28 | Updated: 2026-08-28 -->

# scripts

## Purpose

Every non-CMake entrypoint: vendoring the binary dependencies and packaging unsigned candidates.

## Key Files

| File | Description |
|------|-------------|
| `setup_deps.sh` | POSIX entrypoint that vendors CEF into `third_party/cef/` and Geist into `assets/fonts/`; supports `--dry-run` |
| `setup_deps.ps1` | Windows PowerShell equivalent |
| `code_graph.sh` | Asks CodeGraph who calls a symbol and what a change touches; keeps one index per worktree (see "Code map") |
| `deps.py` | CLI over the `deps/` package: resolve, install, `verify` |
| `package.py` | Builds a per-target unsigned artifact; `uv run`-compatible PEP 723 header, stdlib only |
| `version.py` | Version tooling over the root `VERSION` file: `show`, `bump major\|minor\|patch\|pre\|release [--pre LABEL]` (rotates `CHANGELOG.md`), `sync` (Windows manifest), `check [--tag vX.Y.Z]`, `notes [VERSION\|vVERSION\|Unreleased]` (prints that `CHANGELOG.md` section; the release body); `REPO_URL` is the one place the GitHub repository URL is written; the site repository's build imports `read_version`, `check`, `render_changelog_html` and the changelog markers, so keep them stable; stdlib only |
| `installers.py` | Used by `package.yml` after `package.py`: `macos-sign` ad-hoc signs the `.app` inside-out (before packaging, so the updater's `.zip` carries the same signature); `build` writes the target's installer next to the archive and appends it to `SHA256SUMS.txt` — a drag-to-Applications `.dmg` with a background picture, positioned icons and a volume icon (built read-write with hdiutil, finished headless with `dmg_ds_store.py` and `SetFile`, then converted; `hdiutil verify` and the retry stay), a `.deb` from the `.tar.gz` (dpkg-deb; `/opt/island-browser`, `island-browser` command, desktop entry), or a per-user `-setup.exe` from the `.zip` (Inno Setup, `src/main/windows/island_browser.iss`); stdlib only |
| `package_managers.py` | Writes the Homebrew cask, winget manifests, AUR `PKGBUILD`, `.rpm` (rpmbuild) and the flat apt index from a published release; used by `package-managers.yml` and the tap's `packaging/homebrew/update-cask.yml`; see `docs/packaging.md`; stdlib only |
| `brand_icons.py` | Developer tool (macOS, Pillow pinned in `requirements-brand.txt`): rasterizes `resources/brand/*.svg` through QuickLook with white/black alpha matting and writes the committed `island.icns` (iconutil), `island.ico`, Linux PNGs and the dmg background PNGs; `install-concept` swaps the artwork (and rewrites the Liquid Glass document); `glass [<svg>]` writes `resources/brand/Island.icon` from the Paper Relief art. CI never runs it |
| `stamp_exe_icon.py` | Writes `island.ico` into the sandboxed Windows `island_browser.exe` after the build (Windows only) |
| `dmg_ds_store.py` | Writes the dmg window's `.DS_Store` (bounds, hidden chrome, icon size and positions, background alias) as bytes, so no Finder session is needed; stdlib only |
| `release_assets.py` | Used by `build-release.yml`: verifies the downloaded per-target archives and installers against their own checksum lines, requires exactly one archive and one installer per target, and writes them plus a combined `SHA256SUMS.txt` (`<sha256>  <file name>` per line, sorted, LF) for the GitHub release; imports `SEMVER`/`release_files` from `package.py`; stdlib only |
| `gen_query_display_ranges.py` | Generates `src/main/query_display_ranges.h`, the allowlist of non-ASCII code points the address field may show for a search query (general categories L*, M*, N*, Zs, minus the modifier-letter and fullwidth exclusions), from Python `unicodedata`; rerun after a Unicode upgrade; stdlib only |
| `package_resources.py` | Declares the font/icon files staged into a packaged artifact and their digests. `EXPECTED_ICON_OUTPUTS` must equal the icon gate in the root `CMakeLists.txt`; `tests/package` checks that they agree, so adding icons means updating both |
| `anonymize_arc_sidebar.py` | Anonymizes a real Arc `StorableSidebar.json` for a committed fixture (R-I5): keeps ids, structure and colours, replaces titles with `T<n>` and URLs with `https://example.test/<n>`, and writes the counts (spaces, pinned tabs, folders, favorites) counted by the same rules as `ParseArcSidebarStructure`; stdlib only. Its tests are `tests/scripts` |

## For AI Agents

### Working In This Directory

- `deps.py` deliberately *removes* its own directory from `sys.path` so `deps.*` resolves to the
  package at the repository root rather than to this file.
- The pytest suites reach these scripts by path (`Path(__file__).resolve().parents[2]`) and by
  package-relative import. The root `conftest.py` only puts the repository root on `sys.path`.
- Stdlib only. No third-party runtime dependencies in any script here.
- `setup_deps.sh` outputs stay gitignored. Do not replace the vendoring with CMake `FetchContent`
  and do not commit the binaries.

### Code map

`code_graph.sh` wraps [CodeGraph](https://github.com/colbymchenry/codegraph), a free tool that runs
locally. It is optional: nothing in the build needs it. The script indexes the current worktree on
the first run (a few seconds, about 40 MB in `.codegraph-island/`, ignored by git), refreshes it
before every answer and keeps telemetry off. If the index is not complete, it gives no answer and
points to a normal search.

```bash
npm install -g @colbymchenry/codegraph@1.6.7     # once per computer
scripts/code_graph.sh query PageCard             # find the exact name first
scripts/code_graph.sh callers ApplyPageCardStyle
scripts/code_graph.sh impact ApplyPageCardStyle
```

| Question | Use |
| --- | --- |
| Who calls this function? What does a change touch? | The code map, with an exact symbol name |
| Where is the code that does something, described in words? | Normal search |
| Text, settings, HTML and JavaScript in `pages/`, CMake, documentation | Normal search |
| Is this code unused? | Both, then a build and the tests |

Known gaps, seen with 1.6.7 on Island:

- A function with a macOS version and a stub has its calls listed under only one of them, usually
  the stub. `callers ApplyPageCardStyle` shows no callers for the `.mm` version, which macOS runs.
- A function used without a direct call is missed. `callers CopyTextToClipboard` finds nothing,
  although `browser_window.h` stores it in `clipboard_writer_`.

Do not run `codegraph install`: it changes the agent settings of the whole computer. Do not connect
it as an MCP server either, because it would answer from the folder where the session started, not
from your worktree.

### Testing Requirements

```bash
bash -n scripts/setup_deps.sh
./scripts/setup_deps.sh --dry-run
python3 scripts/deps.py verify
python3 -m pytest tests/package tests/deps tests/version
python3 -m pytest tests/scripts
```

- The archive name `island_browser-<version>-<target>.<zip|tar.gz>` (`package.archive_name`) and
  the combined `SHA256SUMS.txt` format are a published contract: GitHub release assets and the
  in-browser updater depend on them. Change them only together with the updater.

### Common Patterns

- `from __future__ import annotations`, frozen `@dataclass(slots=True)` models, and `Final`
  module-level constants.
- Validation raises a typed error (`DependencyError`) rather than exiting from library code; only
  the CLI layer maps errors to exit codes.

## Dependencies

### Internal

- `deps/` — the lock model and installer that `deps.py` drives
- `resources/island/icons/`, `assets/fonts/` — the payload `package_resources.py` describes

<!-- MANUAL: -->
