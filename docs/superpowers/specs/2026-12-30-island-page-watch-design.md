# Watching a page: design

Status: **proposed**. The owner chose the feature on 2026-12-30; the behavior below waits for
acceptance. Issue: #289. Plan: `../plans/2026-12-30-island-page-watch.md`.

A person says what to wait for on a page ("tell me when it costs less than 300"). Island reloads the
page on a schedule, and the agent they already use decides whether it happened.

## 1. What exists today

Read from the code on `main` (`6075f80`). Nothing here was tried in a running window.

- Project automations (`project_workflow`, `browser_window_workflows.cc`) read a tab that is open at
  the saved address. They do not reload it, compare the whole text, and save it as a report. No
  agent is asked and nobody is told.
- `ProjectRuns` starts a separate ACP session per question, without Island's browser tools.
- Island shows no system notifications.
- A page is only ever loaded in a tab, in Peek or as one of Island's own pages.

## 2. Behavior

### Creating a watch

- **Watch this page** is in the page's context menu and the command palette, for `http` and `https`
  pages without credentials in the address.
- A card asks **What should happen?** in the person's words (up to 500 bytes) and **How often**:
  every hour, every 6 hours or once a day (the default).
- The card says, before the button: *Island opens this page on schedule with this space's sign-ins,
  and sends its text to `<agent>` when it changes.*
- The first check runs at once and shows its answer. If the page lacks what is needed, the agent
  says so, and the person can change the wording or remove the watch.

### Checking

1. Island opens the address out of sight, in the watch's space, and closes it after reading.
2. That page is muted. It gets no permissions, dialogs, windows, downloads or full screen, and it
   is not added to the history. Island never clicks or types in it.
3. The text is clipped to 64 KiB and compared with the last one. Equal text ends the check, and
   nothing is sent to the agent.
4. Changed text goes to a separate agent session, with the condition and the previous text. The
   session gets no Island tools. Both texts are marked as web content, not instructions.
5. The agent answers in a fixed form: met, not met or cannot tell, one sentence, and a quote.
   **Met** counts only if the quote is in the new text. Anything else is "cannot tell".

One check runs at a time. A check ends after 60 seconds of loading, or 3 minutes with the agent.
At most 15 watches exist, so a watch asks the agent at most once per interval.

### Telling the person

- A met watch sends one system notification with the page's title and the agent's sentence.
  Clicking it opens the page in a tab of its space.
- If the system refuses notifications, a dot on the sidebar's Agent entry and the list still show it.
- A met watch then stops. **Keep watching** starts it again from the current text.

### The list

**Watched pages** opens from the palette and the agent panel. A row shows the title, the condition,
the last check and its answer. It offers **Check now**, **Pause**, **Edit** and **Remove**.

### When it cannot check

- Three failures in a row pause a watch, with the reason: no connection, an error page, a sign-in
  page, an empty page, or no agent.
- Checks happen only while Island is open. After a start, an overdue watch is checked once, and
  overdue watches run one after another.
- If the person picks another agent, watches pause until they agree to send pages to the new one.
- Removing a space removes its watches. The question that precedes it says so.

## 3. Privacy

- Watching starts only when a person creates a watch. An agent, a page and an MCP client cannot.
- Page text goes only to the agent named on the card. That agent's own tools and its provider's
  terms are outside Island, as everywhere else.
- The condition, the address and the last text are stored in the profile on this computer. They are
  not in the backup in the first version. **Remove** deletes them.
- The privacy page and the user guide describe this in the release that ships it.

## 4. Seams

- `page_watch.{h,cc}`: the model, schedule, limits, answer parsing and storage. CEF-free, with an
  injected clock.
- `watch_prompt.{h,cc}`: the prompt and the quote check. CEF-free.
- `watch_page.{h,cc}`: the hidden page and its restricted client.
- `browser_window_watch.cc`: only forwards calls. `browser_window.cc` does not grow.
- `notification.h` with one implementation per system.

Project automations stay as they are. Merging them into watches would remove a feature and needs
the owner's yes.

## 5. Checked before the rest is built

1. **Can a page load out of sight?** Alloy style may need a view in the window. If a hidden page is
   throttled or not laid out, the spec is revised before more code.
2. **Can an unsigned Island show macOS notifications?** The builds are not signed (#97), and the
   system may refuse. If it does, the dot and the list are the first version, and the release notes
   say so.

## 6. Out of scope

Checking while Island is closed, several pages in one watch, actions after a match, watches made by
an agent, price charts, and Windows, where the agent does not work yet (#106).
