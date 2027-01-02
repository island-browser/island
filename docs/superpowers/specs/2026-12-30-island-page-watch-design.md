# Watching a page: design

Status: **accepted** by the owner on 2026-12-30. "Telling the person" was rewritten the same day, after
the checks in §6.
Issue: #289. Plan: `../plans/2026-12-30-island-page-watch.md`.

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
- The card says, before the button: *Island opens this page on schedule with this space's sign-ins.
  When it changes, the changed parts and what they said before go to `<agent>`. If you are signed in
  there, that can be private.*
- The first check runs at once and shows its answer. If the page lacks what is needed, the agent
  says so, and the person can change the wording or remove the watch.
- Only agents that pass §3 can be used. With another agent the card says so and offers no button.
  On Windows the menu entry and the command are not shown.

### Checking

1. Island opens the address out of sight, in the watch's space, and closes it after reading.
2. That page is muted and ads are blocked as in a tab. It gets no permissions, whatever was allowed
   to the site before, and no dialogs, windows, downloads, full screen, name and password prompts,
   certificate exceptions or links to other programs. It is not added to the history. Island never
   clicks or types in it.
3. If the page ends up on another site, the check fails and nothing is sent. `www.` and a move from
   `http` to `https` are the same site.
4. The text is clipped to 64 KiB and compared, line by line, with the text the agent last judged.
   If no line changed, nothing is sent.
5. Otherwise the agent gets the condition, the changed lines with one line around each, what those
   lines said before, and the quote from its last answer. Each side is at most 8 KiB. Only the first
   check sends the page's text, up to 32 KiB. All of it is marked as web content. Only the lines
   that were sent count as judged: the rest goes with the next question, and until then the list
   says that the page is too long to check at once.
6. The agent answers in a fixed form: met, not met or cannot tell, one sentence, and a quote.
   **Met** counts only if the quote is in the new text. Anything else is "cannot tell".

One check runs at a time. It ends after 60 seconds of loading, or 3 minutes with the agent. An
agent program that is still being downloaded is waited for, and this is not a failure.

### How often the agent is asked

Many pages change on every load, so the schedule alone is not a limit:

- at most 6 questions per watch and 30 for all watches in 24 hours, **Check now** included;
- after two answers in a row other than "met", at least 5 hours between questions for that watch, so
  the six are spread over the day;
- at most 15 watches.

Between questions Island keeps comparing. Since it compares with the text the agent last judged, a
change that waited is in the next question. The list says when a watch is waiting for this, and
**How often** says that on a page that changes all the time an answer can come up to 5 hours late.
When a watch waits for the limit of all watches, which can take longer, the list says so.

### Telling the person

Island's macOS builds are not signed by a developer (#97), and in the check of §6 the system did not
let one send notifications. So Island itself shows the news, in the same way on every system:

- **In the sidebar** a line appears above the Agent entry: the site's host and the agent's sentence,
  as one line of at most 120 characters, without links. Clicking it opens the page in its space. A
  button closes it. With two or more met watches there is one line, "3 watched pages have what you
  waited for", which opens the list.
- **On the Dock icon** (macOS) there is the number of met watches not seen yet. If Island is not in
  front, the icon bounces once. It never shows the site or the sentence.
- **On the Agent entry** there is a dot, also when the sidebar is narrow. It does not look like the
  mark for a waiting confirmation.
- **In the list** met watches come first, with the quote. The user guide says that a quote proves the
  words are on the page, not that they are true.

All of these stay until the person opens the page or the list, or closes the line. They are still
there after a restart. Nothing takes the focus or plays a sound. While the sidebar is hidden, the
line and the dot wait until it is shown again.

Removing the watch or its space, clearing the history and signing the space out clear the line, the
dot and the number as well.

On Linux Island also sends one system notification with the same host and sentence, over the desktop's
D-Bus service and without a new library; if that needs one, the owner is asked first. Both texts are
escaped, so that they stay plain. Clicking it opens the page. If the desktop has no such service,
nothing else changes.

macOS gets a notification once the builds are signed. Until then Island does not ask macOS for the
permission, and the card says, on macOS only: *Island shows the result in its sidebar and on the Dock
icon. It does not send macOS notifications yet.*

A met watch then stops and its stored text is deleted. **Keep watching** starts it again from the text
of a new check.

### The list

**Watched pages** opens from the palette and the agent panel. A row shows the title, the condition,
the last check and its answer. It offers **Check now**, **Pause**, **Edit** and **Remove**.

### When it cannot check

- Three failures in a row pause a watch, with the reason: no connection, an error page, a sign-in
  page, another site, an empty page, or no agent.
- Checks happen only while Island is open. After a start, an overdue watch is checked once, and
  overdue watches run one after another.
- If the person picks another agent, watches pause until they agree to send pages to the new one.
- Signing a space out pauses its watches and deletes their stored text.
- Removing a space removes its watches. The question that precedes it says so.

## 3. The agent during a check

A check runs without a person watching, so its session can only read and answer:

- the agent's own tools are switched off, and so are the servers, hooks and settings the person added
  to it;
- it gets no Island tools, directly or through its own settings;
- its process starts with file mentions turned off, like every agent process;
- a program path set in the person's environment (`CLAUDE_CODE_EXECUTABLE`) is not passed on;
- it starts in a new empty folder, readable only by the owner and deleted after the check;
- its permission mode is `default`, never `auto`, and every permission request is refused, without a
  card;
- if the agent reports any tool call, Island ends the session, drops the answer and pauses the watch.

An agent is allowed only after a test shows that all of this holds for the version in use. The list
is kept in the code, next to the presets, with the tested version, and a check starts that version.
A custom or overridden command is never on it.

| Agent | State, read on 2026-12-30 |
| --- | --- |
| Claude Code | First version. Its ACP adapter (0.120.1) passes on `tools`, `disallowedTools` and `settingSources`, and an empty `tools` list means no built-in tools. A run on 2026-12-30 (Claude Code 2.1.355) had no tools and no servers; the rest of §3 is tested in U4 |
| OpenCode, Codex, Gemini CLI, Qwen Code, Goose | Later, each after its own test |

## 4. Privacy

- Watching starts only when a person creates a watch. An agent, a page and an MCP client cannot.
- Page text goes only to the agent named on the card, under its provider's terms. Island asks
  that program not to keep these sessions, and Claude Code kept none in the check of §6. The provider
  may still keep what it receives. The user guide says so.
- A check is a real visit with the person's sign-in. It can keep a session alive or mark something as
  read, and the site may take it for an automated visit. The user guide says this too.
- The condition, the address, the last answer and the last text are stored in the profile, in a file
  readable only by the owner. They are not in the backup in the first version.
- **Remove** deletes all of it, with the news in the sidebar. Clearing the history deletes the stored texts and answers, and the
  next check starts from a new text.
- The privacy page and the user guide describe this in the release that ships it.

## 5. Seams

- `page_watch.{h,cc}`: the model, schedule, limits and storage. CEF-free, with an injected clock.
- `watch_prompt.{h,cc}`: the changed lines, the prompt, the answer and the quote check. CEF-free.
- `watch_agent.{h,cc}`: the locked session of §3 and the list of allowed agents. CEF-free.
- `watch_page.{h,cc}`: the hidden page and its restricted client.
- `browser_window_watch.cc`: only forwards calls. `browser_window.cc` does not grow.
- `watch_news.{h,cc}`: which met watches are unseen, the line and the number. CEF-free.
- `dock_mark_mac.mm`: the number and the bounce. `notification_linux.cc`: the notification.

Project automations stay as they are. Merging them into watches would remove a feature and needs
the owner's yes.

## 6. Checked before the rest is built

Tried on macOS on 2026-12-30 (U0). Details: #289.

1. **Can a page load out of sight?** Yes. In a view that belongs to no window, a local page was laid
   out and its timers, requests and animation ran for 12.5 seconds. This way needs no new CEF
   setting, so the first version uses it. What a page loads only on scrolling stays unread, and the
   user guide says so. Closing the page needs care: the trial app did not exit after it, so removing
   the view is part of the tests. Real sites and a space's sign-ins were not tried.
2. **Can an unsigned Island show macOS notifications?** Not as far as tried. With the ad-hoc signature
   the request failed with `UNErrorDomain` 1, and from `~/Applications` it got no answer in 25
   seconds. Whether the system showed a question is unknown. "Telling the person" follows from this.
3. **Does §3 hold for Claude Code?** For tools, servers, hooks and settings, yes: none were there, and
   forced calls were refused. The session started in `auto` mode until `default` was set. The folder,
   the refused permission requests and ending the check on a tool call are Island's own code and are
   tested in U4.

Not tried yet: the number and the bounce on the Dock icon. If macOS hides the number, Island draws a
dot into the icon it already sets. The Linux notification was not tried either.

## 7. Out of scope

Checking while Island is closed, several pages in one watch, actions after a match, watches made by
an agent, price charts, and Windows, where the agent does not work yet (#106).
