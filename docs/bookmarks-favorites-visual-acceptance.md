# Island 0.9 bookmarks and favorites visual acceptance

Record evidence for [Task 9 of the bookmarks and favorites plan](superpowers/plans/2026-10-24-island-bookmarks-favorites.md)
from a running release candidate. Record the commit, OS and architecture, window size in DIP, and
appearance and density settings. Use a disposable Island profile for migration, save failures and
destructive actions.

## Visual and keyboard checklist

Prepare two spaces, a folder with bookmarks, at least seven global favorites, and two favorites
scoped to the current space. Include pinned and ordinary tabs.

- [ ] Expanded sidebar. Check the global strip, overflow, the separate add current page control,
  space favorites and tabs in order. Open the overflow and check that all favorites are reachable.
  Include Native compact density and watch for clipped controls as the strip narrows.
- [ ] Collapsed sidebar. Check the same collection order and reachability with the icon rail.
  Navigate through the controls with the keyboard and check the neutral focus rings for clipping.
- [ ] Favorite activation. Open a global and a space favorite, then close each with ⌘W (Ctrl+W).
  Check the neutral highlight while the favorite is shown and the active-tab accent when the
  previous page returns. In split view the other pane stays in place.
- [ ] Bookmarks page. Navigate the folder list and row menu by keyboard, use Escape to return focus,
  and review editing, scope labels, and the confirmation for deleting a non-empty folder.
- [ ] Command palette. Search by bookmark title, inspect its folder and scope, and check that
  favorite reorder commands appear where a move is possible. Move one by keyboard and record the
  position reported by the sidebar status.
- [ ] Theme changes. Switch between light and dark with a favorite shown and verify that the
  sidebar text, generic icons and neutral highlights repaint.
- [ ] Persistence. Check that a schema-1 profile keeps the backup and retains its bookmarks after
  migration. With a profile made temporarily unwritable, trigger a bookmark change, verify the
  rollback and visible Retry, then restore write access and verify that Retry saves the change.
- [ ] Agent confirmation. With a configured agent, read the library and request a single add or
  remove. Check the card identifies the entry and destination. Cancel and verify the library is
  unchanged. Repeat with a trusted site and verify that confirmation is still required.

## Capture record

Attach paths to screenshots or interaction recordings for each appearance combination. Use the
final column for focus rings, reorder feedback, and any issue with its reproduction steps.
For scripted screenshots on macOS, the developer actions include `toggle_sidebar`, `bookmarks`,
`palette_query:<text>` and `focus:global_favorite:<i>`.

| Appearance | Theme | Expanded | Collapsed | Bookmarks | Palette | Focus and reorder |
| --- | --- | --- | --- | --- | --- | --- |
| Native | Light | | | | | |
| Native | Dark | | | | | |
| Arc | Light | | | | | |
| Arc | Dark | | | | | |
| Graphite | Light | | | | | |
| Graphite | Dark | | | | | |
