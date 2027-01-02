# Watching a page: plan

Spec: `../specs/2026-12-30-island-page-watch-design.md`. The spec was accepted on
2026-12-30. One small pull request per unit, `Part of #289`, with `ctest` tests that open no window.

| Unit | Work | Done when |
| --- | --- | --- |
| U0, done | Throwaway check of the questions in the spec's §6, on macOS, including a few requests to Claude, which the owner agreed to | the answers are in #289; no code is merged |
| U1 | `page_watch`: model, schedule, limits, storage | tests cover due times, a clock moved back, overdue watches after a start, both daily limits, the 5 hour gap, 15 watches, a damaged file, file permissions, a met, removed or signed-out watch leaving no text, cleared history |
| U2 | `watch_prompt`: changed lines, prompt, answer, quote check | tests cover every answer, a missing or false quote, page text that imitates the answer or gives orders, clipping, a cut line that is sent later, a page that changes on every load |
| U3 | `watch_page`: hidden page and its restricted client | tests cover each refusal, saved Allow answers, a redirect to another site, the timeout, closing after a read and quitting during a check, both with the view removed and Island exiting; a try with a space's sign-ins and a few real sites |
| U4 | `watch_agent`: the locked session and the list of agents | tests with a scripted agent cover the session options that were tried in #289, the `default` permission mode, a refused permission, a tool call ending the check, the empty folder and its removal, a custom command. Then a check that can be repeated, with the real adapter at its fixed version, the finished session code and a local stand-in for the model: offered tools and servers, the mode, the empty folder, and which Claude Code was started, also with `CLAUDE_CODE_EXECUTABLE` set. Claude Code joins the list of allowed agents only after it |
| U5 | Checks end to end: page, comparison, agent | unchanged text sends nothing; a changed agent pauses; three failures pause; an agent still downloading is not a failure; a page that changes on every load stays within the limits |
| U6 | The card and **Watched pages** | screenshots in the Native look, light and dark: card, empty list, waiting, met, paused, waiting for the limit, agent not allowed |
| U7a | `watch_news`, the sidebar line, the dot | the owner has agreed to a picture of the line before the code; tests cover one and several met watches, a click, closing, opening the list, a restart, and the news going away with a removed watch or space, cleared history and a sign-out; screenshots of the line and the narrow sidebar, light and dark |
| U7b | The number and the bounce on the Dock icon | tried first with a throwaway build; no macOS permission is requested; screenshots, light and dark |
| U7c | The Linux notification | tests cover escaped text, a click and a desktop without the service; no new library without the owner's yes |
| U8 | User guide, `CHANGELOG.md`, privacy text for the site | the text matches the spec's §3 and §4 |

U0 changed how the person is told (spec, "Telling the person"). U1, U2 and U4 can be written at the same time. U3 and
U5 to U7 touch the same window code, so they run one after another. Nothing is reachable from the
interface until U6.

Window check, on the owner's go-ahead for the virtual display: a local test page whose price changes
between two checks. The watch must report once, stop, and stay silent when only a clock on the page
changes.
