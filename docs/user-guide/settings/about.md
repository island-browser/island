# About and updates

**Settings > About** shows the version and where Island keeps its files. The update controls are
in **Settings > General > Updates**.

## Where Island keeps your data

About lists the paths of the preferences, session, reports and agent endpoint files. Island's data
folder is:

| System | Folder |
| --- | --- |
| macOS | `~/Library/Application Support/Island` |
| Linux | `~/.local/share/Island`, or `$XDG_DATA_HOME/Island` if that variable is set |
| Windows | `%APPDATA%\Island`. Website data is in `%LOCALAPPDATA%\Island\Web Data`. |

When Island was started with `--island-dev-remote-debugging`, About also shows a
"Remote debugging" row with the port. It is off in normal use.

## Update Island

* **Check for updates** looks for a new version in Island's GitHub releases.
* **Check automatically** is on by default. Island checks when it starts, at most once a day.
* **Include pre-releases** also offers test versions. It is off by default. If the version you run
  is itself a pre-release, Island offers newer ones even with the switch off.
* **Release notes** opens the notes for the release.

An update is never installed without you. Choose **Download and install**, then
**Restart to update**.

Island checks each download against the release's published SHA-256 checksum before installing it.
While it swaps the files, it keeps the previous version aside and puts it back if the new one
cannot be moved into place. Island removes that copy the next time it starts.

## When Island cannot update itself

When Island finds a newer version that it cannot install, it says why under the update controls:

* It runs from a CMake build directory. Update your source and build again.
* It was not installed from a release package.
* It cannot write to its install folder, which is usual for the Debian package in `/opt`. Download
  the new version from the releases page and install it as before.

To turn update checks off entirely, start Island with `ISLAND_DISABLE_UPDATES=1`.
