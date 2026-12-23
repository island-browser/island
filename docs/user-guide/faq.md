# FAQ

Short answers to common questions.

## Is Island Chromium?

Island is a browser built on CEF, the Chromium Embedded Framework, with its own native interface.
Pages are drawn by Chromium's engine.

## Can I install extensions?

No. Island does not run browser extensions, including the Chrome Web Store's "Add to Chrome" button, because it uses the Alloy runtime.

## Which systems are supported?

Island is built for macOS, Windows and Linux, each on x64 and ARM64 (Apple Silicon and Intel on the
Mac). Only macOS on Apple Silicon is used by hand during development. The agent, Research and the
MCP endpoint do not work on Windows yet.

## Why is it unsigned?

Signing and notarization are not set up yet, so your system warns you the first time. See
[Install Island](getting-started/install.md).

## Does Island sync, or have accounts or profiles?

No. Spaces keep separate tabs and website sign-ins on one computer. To move your data, use
[Back up and restore](settings/general.md#back-up-and-restore-your-profile). Website sign-ins are
not part of a backup.

## Does anything leave my computer?

Island has no analytics, telemetry or crash reporting. History, bookmarks, reports and settings are
stored on your computer. Besides the pages you open, the browser connects out to:

* your search engine, for the searches you make;
* the service you pick in the search palette (for example ChatGPT, Perplexity, Claude or Gemini),
  which gets the text you send there;
* `easylist.to`, for the blocking lists;
* GitHub, to check for updates and to download one when you ask.

The default agent, Claude Code, and Codex start through `npx`, which can download their package from
the npm registry.

The agent you run is a separate program. What you ask it, and the page content it reads, go to that
agent's provider under its own terms. Island's [privacy page](https://island.impelix.space/privacy/)
says what is sent and kept.

## How do I report a security problem?

Privately, with [GitHub's vulnerability report form](https://github.com/island-browser/island/security/advisories/new).
Please do not open a public issue for it. The
[security policy](https://github.com/island-browser/island/blob/main/SECURITY.md) says what to put
in a report.

## How do I get updates?

Island checks for them and you choose when to install. See
[About and updates](settings/about.md#update-island).

## Where are my sign-ins stored?

Each space keeps its cookies and website data under Island's `Web Data` profile directory.
Files use private directory permissions. On macOS, Island uses Chromium's mock keychain.
On Linux it uses the basic password store. Keep the profile inside your OS account, since
these stores do not offer encryption tied to a login keychain.
