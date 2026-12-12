# Island workspace prototype

Open [index.html](index.html) directly in a desktop browser. The demo runs
offline without a build, server or account.

Pages, replies, research reports and task activity use sample data. Choosing a
model or scheduling a workflow won't contact a provider or run a background job.
**Reloading or closing the page clears your edits.** Choose **Export** to keep
a text copy. Only the bundled code example renders as HTML. The editor displays
your changes as text.

The new tab starts in Graphite with the sidebar closed. Select the magnifier
beside the input to switch to **Ask Agent** or **Research**. Use the top-left
button to open the icon rail. Hover over a tab or focus it with Tab to see its
number and title. The arrow at the top expands the list.

## Try it

1. Enter a query on **New tab** and press Enter. Choose **Move to project**,
   reopen the tab in that project and select **Ask about this tab**.
2. Send a question, expand the panel and select **Create research plan**.
   Edit the steps, check the sources and select **Run plan**. Save the edited
   report and reopen it in **Library**. To restore an earlier version, choose
   it in **History** and save again. Switching versions keeps separate drafts
   until you save. Saving keeps only the selected draft.
3. Choose **More → Tasks** at the bottom of the sidebar. Stop one task,
   check the other task’s progress, then resume the stopped task.

## Tab groups

Use **More → Tab groups → New group** to name a group and select tabs.
You can also right-click a tab or press Shift+F10 to move it into a group.
Select the group name to collapse or expand it. Right-click the name to edit
it or ungroup the tabs. Ungrouping keeps every tab open.

Groups belong to a space. Moving a tab to a project removes it from the group.
The plus button opens a new standalone tab below the list.

## Controls

| To | Use |
| --- | --- |
| Switch spaces | Select the space name or layers icon at the bottom of the sidebar |
| Switch or create projects | Projects at the bottom of the sidebar |
| Open Library, Tasks, Automations, Settings or Welcome | More (•••) next to Projects |
| Show favorites, choose sections, palette, theme or landscape | The sliders at the top right of a new tab |
| Add a source | Type `@` at the start of a word in an agent prompt |
| Open the command bar | More → Command bar, the address field on other pages, or Cmd/Ctrl+K |
| Collapse, hide or restore the sidebar | The sidebar button collapses the list. The toolbar button hides or restores the rail. |
| Close the narrow drawer | Escape |

The host browser may reserve Cmd/Ctrl+B, Cmd/Ctrl+T or Cmd/Ctrl+K. The sidebar
and toolbar provide the same actions.

## Design system

Each space has its own palette. Paper pairs warm surfaces with a clay accent.
Choose Graphite for cool grays or Pine for muted greens. Violet, Ocean and
Forest retain the original neutral backgrounds. All six have a dark theme. The
landscape is optional. Its SVG renders locally.

The sidebar opens at 48 px and expands to 224 px on most desktops. Below
760 px it opens as a drawer. The agent panel takes 345 px and becomes a full
page below 900 px. The toolbar is 56 px tall.

Text uses Geist when available and the system font otherwise. Metadata starts
at 12 px and reading text uses 16 px. The contrast target is 4.5:1. Keyboard
focus has a two-pixel outline. Reduced motion disables transitions.
See the [Lucide license](LICENSE-icons.txt) for the adapted icons.

## Check the prototype

With Node.js, playwright-core on the module path and a compatible Chromium
binary, run this from the repository root.

```sh
CHROMIUM=/path/to/chromium node prototype/check.cjs
```

Set `SHOTS` to an existing directory to save screenshots.
See [review results](REVIEW.md) for coverage and limitations.
