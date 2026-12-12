# Dia and Zen import spike

## Dia on macOS

Read the profile location from `chrome://version`. Published examples use
`~/Library/Application Support/Dia/User Data/Default`, with sibling profiles such as `Profile 1`.
The `Bookmarks` file is reported as Chromium JSON and includes the folder tree. Verify the file
with a disposable current Dia profile before adding it as a source. [Profile and bookmark format](https://linkinize.com/blog/export-bookmarks-from-dia/)

Dia documents Spaces, persistent pinned tab groups, and a Markdown export for tabs, profiles
and groups. A verified on-disk contract for their IDs, ordering and favorites is still missing.
A bookmark-file import would preserve bookmark folders. A full migration needs samples of the
documented Markdown export or a versioned sidebar format. [Dia product updates](https://www.diabrowser.com/changelog) · [Pinned tab groups](https://www.diabrowser.com/release-notes/1-16-0-organization-that-grows)

Estimate **S** for bookmarks alone, conditional on a fixture. Estimate **L** for spaces and pins
until the format is verified. Target bookmarks in 0.10.x if a fixture is available and defer the
sidebar to 0.11.

## Zen on macOS

Profiles are reported under `~/Library/Application Support/zen/Profiles/<profile>`. Current
Zen saves workspace IDs, pins, Essentials and folders in `zen-sessions.jsonlz4`. Pins are tab
records with workspace and group references. Essentials can be mapped to global favorites
after deciding how to handle Essentials scoped to Firefox containers. [macOS profile example](https://github.com/zen-browser/desktop/issues/12422) · [Zen workspace source](https://github.com/zen-browser/desktop/blob/dev/src/zen/spaces/ZenSpaceManager.mjs) · [Session fields and format](https://github.com/wyattjoh/zen-bookmarks)

Island's bounded `DecodeMozLz4` can decode valid Mozilla LZ4 files. The Firefox reader for
ordinary bookmarks remains a starting point for `places.sqlite` once the Zen profile root is
added. Workspace and folder references need a Zen-specific parser and fixture. Estimate **M**
and target 0.11.
