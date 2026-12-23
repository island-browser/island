# Basic browser functions: plan

Spec: `../specs/2026-12-23-island-browser-basics-design.md`. Not to be started before the spec's
item is accepted. One pull request per unit, each with `ctest` tests that open no window, a
`CHANGELOG.md` line, and before and after screenshots where the look changes.

| Unit | Issue | Work | Tests |
| --- | --- | --- | --- |
| U1 | #88 | `OnFullscreenModeChange`, window full screen, hidden chrome, Escape | state rules; window test with a faked transition |
| U2 | #87 | permission handler, per-site store, card, Settings list | store and policy unit tests; handler tests |
| U3 | #89 | download model, handler shared with Peek, toolbar button, list | model tests; Peek download regression test |
| U4 | #90 | dialog cards, leave-page warning, certificate and load error pages | policy tests; page tests |
| U5 | #91 | print command and shortcut | keymap and command tests |
| U6 | #91 | default browser and `open` URL events (macOS first) | URL intake tests |
| U7 | #92 | Windows clipboard, then Linux | unit test per platform; needs native CI |

Manual check (#86), on the owner's go-ahead for windows on the virtual display: one local test
page per row of the spec's table, then correct the table.
