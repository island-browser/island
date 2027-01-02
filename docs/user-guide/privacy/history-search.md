# History search

Island remembers the pages you visit and searches them from the command palette. The search runs on your computer.

## Search your history

1. Press ⌘K (Ctrl+K).
2. Type the start of a word from a page's title or address. `git` finds `github`, but `hub` does not.
3. Pick a result under **History**.

## The History page

Choose **History > Show All History** in the macOS menu bar, or run **History** from the command palette. The page lists your visits by day, newest first.

* Type in the search box to keep the visits whose title or address contains every word.
* Click a visit to open it. ⌘click (Ctrl+click) opens it in a new tab.
* **Forget** deletes every saved visit to that address.
* **Clear all history** asks first, then deletes everything.

History is one list for all spaces. The agent cannot read the History page or your history. Backups you made earlier, and the copy Island keeps after a restore, still contain what you delete. So does a damaged history file that Island set aside; **Clear all history** removes that file, **Forget** does not.

## What is recorded

* The address and title of each `http` and `https` page that loads in a tab.
* Addresses with a user name or password in them are not recorded. Island's own pages and `data:` pages are not recorded.
* Pages the agent opens in a tab are recorded like your own. Pages in Peek are not recorded.
* A search results page has your search words in its address, so they are recorded too.
* Island keeps the latest 50,000 visits.

Island has no private browsing mode. To keep a visit out of history, turn history off first.

The history is a file in Island's data folder. It is part of an Island backup.

## Stop recording

Open **Settings > General** and turn off **Remember history**. Island records no new visits. Visits that are already saved stay in search until you clear them.

## Clear history

Open **Settings > General** and click **Clear browsing history**. This removes the saved history from Island and empties the site tiles on the start page. Backups you made earlier, and the copy Island keeps after a restore, still contain it. It does not sign you out of sites. For that, see [Privacy and blocking settings](../settings/privacy.md#sign-out-of-sites-in-a-space).

## Archived tabs

If you turn on the [tab archive](../tabs/sleep-and-peek.md#tab-archive), Island keeps the address and title of each archived tab in a file in its data folder for 30 days, even when **Remember history** is off. **Clear browsing history** empties it too.

## Related

* [Command palette](../search/command-palette.md)
