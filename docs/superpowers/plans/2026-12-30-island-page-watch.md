# Watching a page: plan

Spec: `../specs/2026-12-30-island-page-watch-design.md`. Code starts after the owner accepts the current spec.
One small pull request per unit, `Part of #289`, with `ctest` tests that open no window.

| Unit | Work | Done when |
| --- | --- | --- |
| U0 | Throwaway check of the two questions in the spec's §5, on macOS | the answers are in #289; no code is merged |
| U1 | `page_watch`: model, schedule, limits, storage | tests cover due times, a clock moved back, overdue watches after a start, 15 watches, a damaged file, a removed space |
| U2 | `watch_prompt`: prompt, answer, quote check | tests cover every answer, a missing or false quote, page text that imitates the answer or gives orders, clipping |
| U3 | `watch_page`: hidden page and its restricted client | tests cover each refusal, the timeout, closing after a read and quitting during a check |
| U4 | Checks end to end: page, comparison, separate agent session | unchanged text sends nothing; a changed agent pauses; three failures pause |
| U5 | The card and **Watched pages** | screenshots in the Native look, light and dark: card, empty list, waiting, met, paused |
| U6 | Notification and the dot | a click opens the page; a refusal by the system leaves the dot |
| U7 | User guide, `CHANGELOG.md`, privacy text for the site | the text matches the spec's §3 |

U0 comes first and can change the spec. U1 and U2 can be written at the same time. U3 to U6 touch
the same window code, so they run one after another. U4 is not reachable from the interface until U5.

Window check, on the owner's go-ahead for the virtual display: a local test page whose price changes
between two checks. The watch must report once, stop, and stay silent when only a clock on the page
changes.
