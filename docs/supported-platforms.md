# Supported platforms

What Island is built for, what has been checked, and what is known not to work. A row changes only
with evidence: a green run on a native machine of that target, or a named manual check.

Last updated 2026-12-22 for Island 0.11.1. Earlier evidence is in this file's git history.

## Build, test and package

[Run 49040197487](https://github.com/island-browser/island/actions/runs/49040197487) built commit
`634fd61` on 2026-12-12 and published `v0.11.1`. For each target it configured a Release build, ran
the full CTest suite, packaged the result and checked its checksum and metadata.

| Target | System | Tests passed | Portable archive | Installer |
| --- | --- | --- | --- | --- |
| `macosarm64` | macOS, Apple Silicon | 1491 of 1491 | `.zip` | `.dmg` |
| `macosx64` | macOS, Intel | 1491 of 1491 | `.zip` | `.dmg` |
| `windows64` | Windows x64 | 1471 of 1471 | `.zip` | `-setup.exe` |
| `windowsarm64` | Windows ARM64 | 1471 of 1471 | `.zip` | `-setup.exe` |
| `linux64` | Linux x64 | 1491 of 1491 | `.tar.gz` | `.deb` |
| `linuxarm64` | Linux ARM64 | 1491 of 1491 | `.tar.gz` | `.deb` |

This shows that the code builds, the tests pass and the packages are well formed. It does not show
that the app starts, looks right or works by hand: the run never launches the browser.

All packages are unsigned. See `docs/release-process.md`.

## Use by hand

Only macOS on Apple Silicon is run by hand during development. On Linux x64, the app was run on a
virtual display for 0.10: start page, Settings, cookies, a second launch, backup and Arc import. The
results are in `docs/0.10-acceptance.md` and were not repeated for 0.11.1. No recorded manual check
covers Windows, Linux ARM64 or Intel Macs.

These acceptance checklists have no recorded results on any target yet:

- `docs/phase3-visual-acceptance.md` (#96)
- `docs/bookmarks-favorites-visual-acceptance.md` (#95)
- the outstanding items in `docs/0.10-acceptance.md` (#94)

## Known differences

| Feature | macOS | Windows | Linux |
| --- | --- | --- | --- |
| Agent panel, Research and the MCP endpoint | Yes | No: not implemented (#106) | Yes, no recorded check by hand |
| Copy the page address with the shortcut | Yes | No (#92) | No (#92) |
| Import from Safari | Yes | Not applicable | Not applicable |
| Rounded page card and window without a title bar | Yes | No: square corners, system frame | No: square corners, system frame |

The split view divider cannot be dragged on any system. It moves through the menu and keyboard.

## Updating this file

- Take test counts from the logs of a finished run, and link the run.
- A workflow that exists, or was started, is not evidence.
- Record a manual check with the version, the system and the date.
- Do not carry an old result over to new code without checking again.
