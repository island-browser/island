# Watching a page: design

Status: **accepted** by the owner on 2026-12-30. The checks in §6 can still change it.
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

- A met watch sends one system notification: the site's host as the title, and the agent's sentence
  as one line of at most 120 characters, without links. Clicking it opens the page in its space.
- The list shows the quote as well. The user guide says that a quote proves the words are on the
  page, not that they are true.
- If the system refuses notifications, a dot on the sidebar's Agent entry and the list still show it.
- A met watch then stops and its stored text is deleted. **Keep watching** starts it again from the
  text of a new check.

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
- it starts in a new empty folder, readable only by the owner and deleted after the check;
- every permission request is refused, without a card;
- if the agent reports any tool call, Island ends the session, drops the answer and pauses the watch.

An agent is allowed only after a test shows that all of this holds for the version in use. The list
is kept in the code, next to the presets, with the tested version, and a check starts that version. A custom or overridden command is never on it.

| Agent | State, read on 2026-12-30 |
| --- | --- |
| Claude Code | First version. Its ACP adapter (0.120.1) passes on `tools`, `disallowedTools` and `settingSources`, and an empty `tools` list means no built-in tools. To be confirmed by a run |
| OpenCode, Codex, Gemini CLI, Qwen Code, Goose | Later, each after its own test |

## 4. Privacy

- Watching starts only when a person creates a watch. An agent, a page and an MCP client cannot.
- Page text goes only to the agent named on the card, under its provider's terms. That program may
  keep its own history of these sessions, which Island cannot delete. The user guide says so.
- A check is a real visit with the person's sign-in. It can keep a session alive or mark something as
  read, and the site may take it for an automated visit. The user guide says this too.
- The condition, the address, the last answer and the last text are stored in the profile, in a file
  readable only by the owner. They are not in the backup in the first version.
- **Remove** deletes all of it. Clearing the history deletes the stored texts and answers, and the
  next check starts from a new text.
- The privacy page and the user guide describe this in the release that ships it.

## 5. Seams

- `page_watch.{h,cc}`: the model, schedule, limits and storage. CEF-free, with an injected clock.
- `watch_prompt.{h,cc}`: the changed lines, the prompt, the answer and the quote check. CEF-free.
- `watch_agent.{h,cc}`: the locked session of §3 and the list of allowed agents. CEF-free.
- `watch_page.{h,cc}`: the hidden page and its restricted client.
- `browser_window_watch.cc`: only forwards calls. `browser_window.cc` does not grow.
- `notification.h` with one implementation per system.

Project automations stay as they are. Merging them into watches would remove a feature and needs
the owner's yes.

## 6. Checked before the rest is built

1. **Can a page load out of sight?** Alloy style may need a view in the window. If a hidden page is
   throttled or not laid out, the spec is revised before more code.
2. **Can an unsigned Island show macOS notifications?** The builds are not signed (#97), and the
   system may refuse. If it does, the dot and the list are the first version, and the release notes
   say so.
3. **Does §3 hold for Claude Code?** The offered tools and servers must be empty, and attempts to use
   some must fail. The owner agreed to a few requests on their subscription for this.

## 7. Out of scope

Checking while Island is closed, several pages in one watch, actions after a match, watches made by
an agent, price charts, and Windows, where the agent does not work yet (#106).
