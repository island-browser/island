# Basic browser functions: plan

Spec: `../specs/2026-12-23-island-browser-basics-design.md`. Not to be started before the spec's
item is accepted. One pull request per unit, each with `ctest` tests that open no window, a
`CHANGELOG.md` line, and before and after screenshots where the look changes.

| Unit | Issue | Work | Tests |
| --- | --- | --- | --- |
| U1 | #88 | full screen: window, hidden chrome, Escape, hint | state rules; window tests |
| U2 | #89 | download handler for Peek, alone | Peek download regression test |
| U3 | #92 | copy through `CefTextfield`; native fallback only if it fails | copy tests; needs native CI |
| U4 | #87 | permission policy and per-space store | store and policy tests |
| U5 | #87 | handler, card, macOS usage texts | handler tests |
| U6 | #87 | Settings list | page tests |
| U7 | #89 | download model, toolbar button, list, quit question | model tests |
| U8 | #90 | `alert`, `confirm`, `prompt` cards | policy tests |
| U9 | #90 | leave-page warning, including the quit path | close and quit tests |
| U10 | #90 | certificate and load error pages | page tests |
| U11 | #91 | print command and shortcut | keymap and command tests |
| U12 | #91 | default browser and `open` URL events (macOS first) | URL intake tests |

U1, U2, U5, U8 and U9 touch the same window code, so they run one after another. A unit is one
issue and one small pull request; an issue with several units is closed by the last one.

Window check (#86), on the owner's go-ahead for windows on the virtual display: one local test
page per row of the spec's table, then correct the table. It comes before U8 to U11, because it
may change them.
