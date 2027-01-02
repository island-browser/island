# Tab sleep and Peek

Peek lets you look at a link without leaving your page. Tab sleep frees memory from tabs you are not using.

## Peek

Peek shows a link in a floating card over your page, so you can read it without leaving the page.

* **Cmd/Ctrl+click** a link to open it in Peek. The middle button also opens Peek: the browser
  reports a middle-click and a Cmd/Ctrl+click the same way, so Island cannot tell them apart.
* **Right-click** a link and choose **Open in peek**.
* A card that is open can be moved into the current space with **Open as tab** (the plus icon).
  The page is reopened as a new tab next to the current one. Its history and scroll position are
  not carried over.
* **Close** (the × icon), or Esc, closes the card.

The card covers most of the window: 80% of its width and 85% of its height, centered. It resizes
with the window while it is open.

Other clicks do not open Peek. A plain click on a link that opens in a new tab (target=_blank, or
a site's window.open after a click) and a Shift+click open an ordinary tab in front, next to the
current tab.

Pop-ups that a page opens without a click are blocked.

## Sound

A tab that plays sound shows a speaker in the sidebar. Click the speaker to mute the tab; click it again to turn the sound back on. The tab is not selected. With the sidebar folded to icons, the speaker sits on the corner of the site icon.

A muted tab keeps a crossed-out speaker, even while it is silent, until you unmute it or close it. Island does not save the choice.

**Mute or Unmute Tab** and **Mute Other Tabs** are in the Tab menu (macOS) and the command palette. **Mute Other Tabs** mutes the other tabs that are making sound at that moment, in every space. It leaves favorites alone.

On some sites the speaker stays after the sound ends, until the page changes. This happens with sound Island cannot follow: a game's sounds, and some music players and notification sounds. Favorite rows show no speaker; mute a favorite from the menu while it is on screen.

## Tab sleep

A tab you have not used for a while goes to sleep. Island closes the page behind it to free memory. The tab stays in the sidebar, dimmed, with its title and icon.

Select a sleeping tab to wake it. The page loads again at the same address and scrolls back to where you were. Its back and forward history is gone.

The default time is 30 minutes. To choose 15, 30 or 60 minutes, or **Never**, open [Tabs settings](../settings/tabs.md). To put tabs to sleep at once, run **Sleep inactive tabs now** from the command palette. It works with **Never** too.

### Tabs that stay awake

* The tab on screen.
* Pinned tabs.
* Both tabs of a split view.
* A tab that is playing sound.
* A tab that is using the camera or the microphone.
* A tab the agent is working with, until its current task ends.
* A tab where you have typed into a form, or in which an editable area with text has focus.
* Island's own pages, such as Settings.
* A page that does not answer when Island checks it.

Island checks for typed text in the main page only. It may not notice text inside an embedded frame, so pin a tab you must not lose.

Some sound does not come from an audio or video player in the page: a script makes it, or an embedded frame. A tab that has made such a sound stays awake until you open another page in it, because Island cannot tell when the sound stops. A single notification sound in a chat tab is enough. If a player in the page is playing when the sound starts, Island watches only the player, so the tab can still sleep once the player stops.

### Sleeping favorites

A favorite you open from the sidebar has its own tab. When you switch to another tab, that favorite's tab follows the same sleep timer as any other tab. While the favorite is on screen it never sleeps, and neither does the tab you had selected before it. When you open the favorite again, it wakes at the page where you left it.

## Tab archive

Island can put tabs you no longer use out of the way. It is off until you choose a time in [Tabs settings](../settings/tabs.md). A tab that has not been on screen for that long leaves the sidebar and goes to **Archive** at the bottom of the All tabs page. There you can search it, **Restore** it to the same space (or the current one, if that space is gone), or **Clear archive**.

These tabs stay: the selected tab of each space, pinned tabs, favorites, split view, groups and projects, tabs that are playing, tabs with unsaved form input or a running download, and tabs the agent uses for its current task.

Island checks only while it runs, and not during the first hour after it starts or wakes. The archive keeps the address, title, space and time on this computer for 30 days, even when **Remember history** is off. It holds up to 1000 tabs; when it is full, tabs stay where they are. Choosing a time starts an hour of waiting, so a wrong click can be taken back. It is not part of a backup. Clearing browsing history empties it, and deleting a space removes that space's entries.

