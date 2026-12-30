# General settings

Settings > General covers search, history, imports, backups and updates.

Settings opens as an ordinary tab in the current space. There is one Settings tab per window:
opening any Settings section again focuses that tab. You can switch to it, reorder it and close it
with ⌘W (Ctrl+W). Settings is intentionally not restored after restarting Island.

## Search engine

Choose **Google** (the default), **DuckDuckGo** or **Yandex**. Island uses it for text in the
address field that is not an address, and for searches from the start page.

## History

* **Remember history** is on by default. History stays on this computer and gives the command
  palette its history results.
* **Clear browsing history** removes the saved history at once, without asking. It does not change
  backups you have made. See [History search](../privacy/history-search.md).

## Import from another browser

Island looks for browsers on this computer and offers what it can read. Nothing is sent anywhere.

| Browser | What is imported |
| --- | --- |
| Google Chrome, Microsoft Edge, Brave, Chromium, Vivaldi, Opera | Bookmarks |
| Firefox | Bookmarks, from the profile or from Firefox's latest bookmark backup |
| Safari (**macOS only**) | Bookmarks |
| Arc | Spaces, their colors and pinned tabs. See [Moving from Arc](../getting-started/moving-from-arc.md). |

A browser that Island cannot read has its button turned off, with the reason next to it.

## Back up and restore your profile

Open **Settings > General > Backup** and choose **Back up now**. An Island backup carries
spaces, tabs, bookmarks, reports, agent commands, preferences and local history. Website sign-ins stay with
the spaces on this device.

To restore, choose the backup file and review the counts and preference changes. You can
choose whether to restore the saved agent command, trusted sites and MCP configuration.
Confirm, then restart Island. Island keeps the previous profile files in a
`pre-restore-…` directory.

## Updates

The update controls are at the bottom of General. See [About and updates](about.md).
