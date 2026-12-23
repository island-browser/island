<!-- Parent: ../AGENTS.md -->
<!-- Generated: 2026-08-28 | Updated: 2026-08-28 -->

# integration

## Purpose

Scripts that start a built Island and check what it does. None of them is in a CMake target, so
`ctest` does not run them.

## Key Files

| File | Description |
|------|-------------|
| `workspace.cjs` | Drives a local macOS build with `playwright-core` on a synthetic session. Opens windows |
| `restore_groups.py` | Starts a built Island on saved sessions with research branches and checks that it stays up. Opens windows: run it on a spare display (`xvfb-run -a python3 tests/integration/restore_groups.py build/src/main/island_browser`) |

## For AI Agents

- Do not report `ctest` output as evidence for this directory.

## Dependencies

- A built `island_browser`.

<!-- MANUAL: -->
