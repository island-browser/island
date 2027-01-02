# Tabs and spaces

Tabs hold pages. Spaces hold tabs. Use a space for each area of your life or work, such as Work, Trips or Research. Each space has its own tabs, and switching spaces swaps the whole list.

## Open, close and switch tabs

* To open a new tab, press ⌘T (Ctrl+T), or choose **New Tab** from the File menu (macOS) or the command palette.
* To close the current tab, press ⌘W (Ctrl+W).
* To bring back a closed tab, press ⇧⌘T (Ctrl+Shift+T).
* To go to the next or previous tab, press ⇧⌘] or ⇧⌘[ (Ctrl+Shift+] or Ctrl+Shift+[). Ctrl+Tab and Ctrl+Shift+Tab work too.
* To jump to a tab by position, press ⌘1 to ⌘8. ⌘9 always selects the last tab.
* To copy the page address of the current tab, press ⇧⌘C (Ctrl+Shift+C).
* To copy the page address without tracking parameters such as `utm_*` or `fbclid`, choose **Copy clean page link** from the page menu, or **Copy clean link** on a link. macOS only for now.
* To open several pages at once, paste a list of addresses into the address field, one per line, and press Enter. Each opens in its own tab. Island asks first when there are more than five, and a list of more than 30 addresses opens nothing. Pasted addresses open in the current space and do not follow site rules, the same as an address typed in the field.

## Rename a tab

1. Select the tab.
2. On macOS, choose **Rename Tab…** from the Tab menu. On any system, run **Rename tab** from the command palette.
3. Type the name in the sidebar row. Press Return to keep it or Esc to cancel. Clicking elsewhere, closing the tab or switching to another one ends the edit; what you typed is kept. A collapsed or hidden sidebar opens while you type.

Your name shows in the sidebar, the command palette and All tabs. Point at the tab to see the page's own title; search finds both. The name stays until you close the tab, also after sleep, a restart or opening another page in it. History and bookmarks use the page's title. To go back to the page's title, clear the field and press Return. A name can be up to 80 characters.

## Groups and projects

1. Open **All tabs** with ⇧⌘A (Ctrl+Shift+A).
2. Choose **New group** or **New project** beside a space. Enter a name, check
   the tabs to include and save. A tab belongs to one group or project at a time.
3. Click the group name to collapse it. Search also finds folded tabs.
4. Choose **Edit** to rename, move tabs, link reports or ungroup. Ungrouping
   keeps the tabs open. Removing a project deletes its notes and memory. Linked reports stay in Reports.

Projects can be empty. A group disappears when its last tab leaves. Moving a tab
to another space removes its membership. Notes are stored locally with the session.
Closing a space removes its projects.

For a project in the current space, choose **Ask Agent**. Only the links, notes and
memory entries you check are attached to this question. Each question starts
a separate conversation by default. Choose a detected ACP agent or use the
one configured in Settings. An agent command set by the environment takes
precedence over the provider list.

### Work on several questions

You can start another question while the first one runs. Island gives each
independent task a separate agent process and permission prompts. It does
not connect Island's browser tools to that process. Your chosen agent may
have other tools and access to files through its own configuration.

* Close the task dialog to keep working. Reopen the task in its project or
  from **Active tasks** on a new tab.
* Choose **Stop** to end just that task. **Continue** opens a new request with
  the question filled in. Select **Previous answer** if you want to send the
  partial answer along with the sources you choose. **Retry** is available
  when there is no answer yet.
* Choose **Save as report** to keep an answer in the project for editing.
  Otherwise independent conversations disappear when you quit Island or
  remove the project. Removing a task leaves its saved report in place.
  The report's **Sources** list keeps the full addresses of the tabs you selected
  for the question, and of the previous answer if you included it. They are saved
  on this computer and can contain private information such as an access key. The
  list is not part of Copy or Export. See
  [Sources](../agent/research-and-plan.md#sources).

Choose **Current sidebar conversation** for an agent that needs Island's
browser tools or your existing conversation. These questions share the
sidebar queue. Expand the project to stop a task or remove a queued question.

### Project memory

In **All tabs**, open **Memory** beside a project. Enter a fact or preference,
then choose **Approve and save**. You can also choose **Remember** on a project
task to review and edit its suggested title before saving. To forget an entry,
choose **Remove** and confirm. **Recent changes** shows the last 50 actions.
The log keeps the time and action without a copy of the text.

**Automatically save project questions** is off by default. When enabled for
a project it saves new questions locally as they enter the queue. Each project
holds up to 32 distinct entries of up to 1 KiB each. Larger questions and
questions sent when the list is full still go to the agent but stay out of memory.
You still choose which saved entries to include in a future question. Removing
an entry does not erase it from a conversation you already sent.

## Pin a tab

Pinned tabs sit at the top of the sidebar and stay put.

* To pin or unpin the current tab, press ⌘D (Ctrl+D).
* You can also click the pin control on a tab row. For a pinned tab, that control unpins it.

Pinned tabs never go to sleep. See [Tab sleep and Peek](../tabs/sleep-and-peek.md).

## See every tab at once

Press ⇧⌘A (Ctrl+Shift+A) to open **All tabs**. It shows the tabs of every space as cards.

1. Type to filter the cards.
2. Use the arrow keys to move between cards and Enter to open one.
3. Press Delete to close a card's tab, or P to pin it.
4. To move a tab to another space, drag its card onto that space.

Each card also shows how many requests were blocked on that tab.

## Create and switch spaces

* To create a space, press ⌥⌘N (Ctrl+Alt+N), or click **+** in the space switcher. On macOS, you can also use **Spaces > New Space**.
* To go to the next or previous space, press ⌥⌘↓ or ⌥⌘↑ (Ctrl+Alt+Down or Ctrl+Alt+Up).
* To switch directly, click a space in the switcher at the bottom of the sidebar.

In the Native look, the switcher is a segmented control with one segment per space. With more than four spaces, the inactive segments show only the first letter.

## Rename, reorder and close a space

* To rename the active space, press F2. On macOS, you can also use **Spaces > Rename Space…**. Type the new name and press Enter. Esc cancels.
* To move the active space, use **Spaces > Move Space Left** or **Move Space Right** (macOS only).
* To delete a space, use **Delete space** in its menu or **Spaces > Close Space** on macOS. Confirm to remove its tabs and sign-ins. Closing its last tab leaves the space open on a fresh start page.
* To give the active space an icon, open the command palette (⌘K / Ctrl+K) and choose **Change
  space icon…**, or use **Spaces > Icon** on macOS. Choose **None** to remove it.
* Once in a while a space you create arrives with a rare icon: an island, a lighthouse, a whale, a volcano,
  a message in a bottle or an octopus. The chance is one in ten. These icons are not in the list, so
  changing the icon gives the rare one up.

{% hint style="info" %}
Spaces have a color in the Arc and Graphite looks, and none in Native. See [Appearance](../settings/appearance.md).
{% endhint %}

## Your tabs come back

After a normal quit, Island restores your spaces, tabs and split pairs on the next launch. Plan and Report tabs from [Research](../agent/research-and-plan.md) are the exception: their pages come back as ordinary tabs.

### Project automations

In **All tabs**, choose **Automations** beside a project in the current space.
Name the report, select an open web tab and choose a schedule. Check the URL
before granting access. Island stores the URL and up to 64 KiB of page text in
each local report. This can include private information on signed-in pages.

* **On change** saves a first report immediately, then checks every 30 seconds.
* **Daily** and **Mondays** run once on the selected day at or after 9 am local
  time. **Run now** also counts toward that day's scheduled run.
* Island must be running with the same tab awake at the approved URL. Island
  does not reload the page, wake sleeping tabs or call an AI provider.
* **Pause** stops checks. **Activity** shows the last 30 events. Removing a
  tab from a project pauses its automations. Removing an automation keeps
  saved reports. Each project can have 16 automations. If the Reports list
  reaches 100 items, make room before resuming the automation.

## Closing without losing work

If you quit Island, close its window or restart it for an update while a file is still downloading,
or while a page has unsaved changes, Island asks first. It also asks before closing a tab with
unsaved changes, and before deleting a space or signing it out would stop a download or lose such
changes. **Cancel** (or Escape) keeps everything open. The other button goes on, and so does
pressing Cmd+Q again when quitting, or the Close tab keys again when closing a tab.

Island does not ask for the page in Peek, when the agent closes a tab, when you move a tab to
another space or remove an open favorite, or when a page does not answer within a second. A page
in a frame from another site is not asked either.

## Messages from a page

A page can show a message, ask a yes or no question, or ask you to type an answer. Island shows it in a card under the toolbar, headed with the site that is asking. The card belongs to its tab: you can switch tabs or close the tab while it is there. Press Esc to say no. The buttons of an alert or a yes-or-no question are clicked with the mouse. If the same page keeps asking, choose **Stop this page’s dialogs**; that holds until you close the tab.

Island also asks before you leave or reload a page with unsaved changes.

If a site's certificate is not valid, Island does not open the site and shows **Connection is not private** with the reason. There is no way to continue past it.

## Passwords and links to other apps

* A site protected by an HTTP password shows a card for the name and password. Island does not save them. A card for an `http://` site says that the password is sent without encryption.
* A `mailto:` or `tel:` link asks first, every time, and then opens in the program your system uses for it. Other links to apps do not open.
* A name and password you enter stay in memory until you quit Island, so other tabs of the same space are not asked again.
* After **Cancel**, the page cannot ask again until you reload it or go somewhere in it.
