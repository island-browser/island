# Troubleshooting

Fixes for common problems.

## macOS says it cannot verify the app

Island's builds are not signed or notarized. Open **System Settings > Privacy & Security**, scroll
down and click **Open Anyway** next to Island. See
[Install Island](getting-started/install.md#install-on-macos).

## Windows SmartScreen warns about the installer

Click **More info**, then **Run anyway**.

## The agent does not start

* On Windows the agent is not implemented yet.
* Open **Settings > Agent & tools**. The chosen agent should show **Installed**. If it shows
  **Not found**, install it with the command shown there.
* **Claude Code** (the default) and **Codex** run through `npx`, so install Node.js first. They also
  need their own sign-in or API key. See
  [Choose an agent](agent/agent-panel.md#choose-an-agent).
* **Not found** can also mean the program is not on Island's `PATH`. It may still start if your
  login shell finds it.
* If Island was started with `ISLAND_AGENT_COMMAND`, that command runs instead of your choice.

## A page looks broken

The blocker may be stopping something the page needs. Add the site under
**Settings > Privacy & blocking > Allowed sites** and reload. See
[Allow a site](privacy/blocking.md#allow-a-site). If the page works then, keep the site on the list.
If it does not, remove it.

## A shortcut does nothing

Open **Settings > Shortcuts** and find the action. It may have no keys, because you gave them to
another action. Set them again, or click **Reset all**. See [Shortcuts](settings/shortcuts.md).

## Island does not update itself

See [When Island cannot update itself](settings/about.md#when-island-cannot-update-itself).

## Report a bug

Open an issue in [Island's repository](https://github.com/island-browser/island/issues). Include the
version from **Settings > About**, your system, what you did and what happened. The repository is
public, so leave out tokens, addresses of private pages and anything else you would not publish.

Do not describe a security problem in an issue. There is no private reporting form yet, so open an
issue that only asks for a private contact, with no details.

[About and updates](settings/about.md#where-island-keeps-your-data) lists where Island keeps your
files.
