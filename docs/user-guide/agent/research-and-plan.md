# Research and the Plan tab

Research mode turns a question into a plan you can read, change and approve. The agent is told to propose the plan before it opens any page. This page shows how to run a research, steer its plan and read the report.

{% hint style="warning" %}
**The agent does not work on Windows yet.** Research needs an agent, so it needs macOS or Linux.
{% endhint %}

## Start a research

1. Open a new tab. On the [start page](../search/start-page.md), choose **Research**.
2. Type your question and press Enter.
3. Island opens a new space named after your question. If a space with that name exists, Island reuses it.
4. The space opens with a **Plan** tab, pinned first.

You need an agent configured first. See [The agent panel](agent-panel.md).

## Read the plan

The Plan tab shows the agent's plan as steps, branches, a join and a result. The header says **Waiting for approval**, and Island has not yet sent the plan to be carried out.

* Switch between **Graph view** and **List view** with the view control. The graph can zoom in and out, and **Tidy up the graph** re-lays it out.
* Click a step to open the **Inspector**. It shows the step, what it **Runs after**, and its status.
* Branches have their own colors, so you can tell the lines of work apart.

{% hint style="info" %}
A plan the agent shares without Island's branching details opens in **List view**, with steps named p0, p1 and so on.
{% endhint %}

## Edit the plan before you approve it

Select a step, then use the Inspector:

* **Skip this step** leaves it out. A skipped step shows "Skipped by you". **Restore this step** puts it back.
* **Instruction for this step** lets you write guidance the agent follows for that step.
* **Branch from here** (or **Add a branch after** a step) adds a new branch. A plan can branch up to **3 levels** deep.
* **Ask agent to expand** asks the agent to break that step into more steps.

## Approve and run

At the top of the Plan tab, choose one:

* **Run plan** runs every branch.
* **Run one branch only** runs the selected branch (the button names it, such as **Run A only**).
* **Cancel research** stops the research without sending the plan to be carried out.

As the agent works, the pages it opens appear as indented child tabs under the Plan tab, grouped by branch (for example under a "Branch A" label). Select a step in the plan to see its page. Pages open active, so you can watch.

## Retry a failed step

If a step fails, select it and click **Retry this step** in the Inspector. You can retry while the run goes on or after it ends. You cannot retry while the plan waits for approval, or after you cancelled it before approving.

## Research only reads

While you research, Island refuses its own tools that could change a site. This starts when the research starts and stays on after it ends or you stop it, until you send the agent another message. Trusted sites and **Allow for this task** do not lift it, and no confirmation card is offered.

The agent can read, screenshot and scroll pages, open new tabs, and in the tabs this research opened it can go to another address, go back, reload and follow plain links. A link is followed as an address, so the page's own click handling does not run.

Island refuses:

* typing, key presses and scripts;
* clicks on anything that is not a link to another web page, including buttons;
* links whose whole label is a word such as **Delete**, **Buy** or **Subscribe**, and links marked as downloads;
* addresses that look like signing out, deleting or unsubscribing, such as `/logout` or `?action=delete`;
* changes to bookmarks and favorites, spaces, pinned tabs and the window layout;
* downloads from the tabs the research opened. A link you click yourself there usually downloads, but a link marked as a download or a file saved by a script is cancelled too. To get one, open its address in your own tab, or send the agent another message and download it again;
* acting on your tabs.

A refused action shows as failed in the agent panel, with one line saying what was refused. Content behind a button, such as **Show more**, stays unread, and cookie banners are left open.

What this does not cover:

* **The agent program's own tools.** A terminal or its own web access is outside Island. With a terminal it can also reach Island as an outside client, which these rules do not bind.
* **Sites that change something on a plain visit.** An unusual address or a redirect can get through.
* **What an address carries.** Opening an address can send text the agent has read to another site.

A step that needs a sign-in waits for you: sign in yourself, in the tab.

## Stop or keep a research

* To stop it, click **Stop research**.
* If you close the Plan tab while research runs, Island asks whether to stop or **Keep running**. Esc keeps it running.
* Deleting the space that holds the Plan tab stops the research.

## Read the report

When the agent finishes, the final answer opens as a **Report** tab. It is grouped with the research in the sidebar. A report cites every claim.

Choose **Edit** to change the Markdown and **Save version** to keep it. The editor
lists up to five earlier versions. Choose one to load it into the editor and save
again to restore it. **Cancel** discards your draft.

In the report you can:

* **Copy Markdown**.
* **Save as .md…**.
* **Continue in agent panel** to ask follow-ups.

Island also saves each report in **Settings > Agent & tools > Reports**, and the [command palette](../search/command-palette.md) finds it as a REPORT row.

## Sources

A report lists the web pages behind it under **Sources**, above the report's
buttons. Open the list and click an address to open that page. It holds the pages
the agent opened or navigated to during the research, including before a retry,
up to 128 of them. A page reached by clicking a link or through a redirect is not
listed, and an address that failed to load can be.

{% hint style="warning" %}
Island saves the **full address** of each source with the report, on this
computer, including everything after `?` and `#`. An address can contain private
information such as an access key. It stays with the report after you close the
tab, also when you have history turned off, and it is part of an Island
backup. Addresses with a user name and password in them are not saved.
The Sources list is not part of Copy or Export.
{% endhint %}

Deleting the report removes its sources with it.

## Things to know

* Plan and Report tabs are not restored after a restart. Their pages come back as ordinary tabs, and the report stays in your Reports list.
* The agent cannot approve or change the Plan tab. Its navigation and page tools refuse that tab.
* A turn that proposes a plan and stops shows "Waiting for approval", not an error.
* Research reads pages while its space is shown. If you switch to another space, the agent cannot read the research's pages that are not open yet. It reports those sources as unread instead of activating them. Switch back to the research space, or open its tabs, to let it read them; a later release will read them in the background.
