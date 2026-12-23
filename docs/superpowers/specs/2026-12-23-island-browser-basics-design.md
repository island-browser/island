# Basic browser functions: design

Status: **proposed**, waiting for the owner. Issues: #86 (audit), #87 to #92.

## 1. What happens today

Read from the code on `main` (`ad15d6f`) and the CEF 150 headers. Island uses the Alloy runtime
style, where CEF draws almost no browser UI of its own. Nothing here was tried in a running window,
so #86 stays open until it is.

| Function | In the code | Expected effect | Issue |
| --- | --- | --- | --- |
| Camera, microphone | no `CefPermissionHandler` | denied silently | #87 |
| Location, notifications | same | request is ignored | #87 |
| Page full screen | no `OnFullscreenModeChange` | the page fills its card only; sidebar and toolbar stay | #88 |
| Downloads | saved to Downloads; no `OnDownloadUpdated` | no list, progress or cancel | #89 |
| Downloads from Peek | the Peek client has no `CefDownloadHandler` | cancelled silently | #89 |
| `alert`, `confirm`, `prompt` | no `CefJSDialogHandler` | CEF default, **unverified** | #90 |
| Leave-page warning | tabs close with `CloseBrowser(true)` | closing a tab never asks | #90 |
| Invalid certificate | no `OnCertificateError` | request cancelled | #90 |
| Failed load | the error code is stored, the chrome does not show it | blank page or CEF default, **unverified** | #90 |
| Print | no command | no menu item or shortcut; `window.print()` **unverified** | #91 |
| Default browser | no URL types in `Info.plist` | cannot be chosen | #91 |
| Copy address | `clipboard_stub.cc` | always fails on Windows and Linux | #92 |

Also missing and not covered by an issue: HTTP password prompts (`GetAuthCredentials`) and links
to other apps such as `mailto:` (`OnProtocolExecution`). File chooser dialogs need a runtime check.

## 2. Proposed behaviour

Each item is what the owner is asked to accept. New behaviour goes in its own files with CEF-free
policy code and tests; `browser_window.cc` and `browser_chrome.cc` only forward calls.

- **Full screen (#88).** A page that asks for full screen gets the whole window in macOS full
  screen, without sidebar or toolbar. Escape leaves it. A short line "Press Esc to exit full
  screen" shows for a few seconds. A window that was already in full screen stays there.
- **Permissions (#87).** A card under the address field names the site and what it wants, with
  **Allow** and **Block**. The answer is kept per site and per space, because spaces have separate
  web data. Closing the card means "not now" and saves nothing. Settings lists saved answers with
  a button to remove each. An agent can never answer the card.
- **Downloads (#89).** A button appears in the toolbar once something is downloaded. It opens a
  list with name, progress, **Cancel** and **Show in folder**. The list lasts until quit. Files
  still go to Downloads without a dialog.
- **Dialogs (#90).** `alert`, `confirm` and `prompt` are a card over the page that shows the site's
  host, with a way to mute a page that repeats them. Closing a tab with unsaved changes asks first.
- **Certificate errors (#90).** A local page names the host and the reason and offers **Back**.
  There is no "continue anyway" in this version.
- **Print (#91).** `Cmd/Ctrl+P` and a menu item open the system print dialog, which saves to PDF on
  macOS.
- **Default browser (#91).** A button in Settings asks the system. Links from other apps open in a
  new tab, following the space routing rules.
- **Copy address (#92).** Windows uses the Win32 clipboard and needs nothing new. Linux needs a
  decision, see below.

## 3. Questions for the owner

1. Permissions: remember per space, as recommended above, or once for all spaces?
2. Certificate errors: no bypass (recommended), or an "Advanced" way to continue?
3. Linux clipboard: link GTK, which CEF already needs at run time (recommended), or leave Linux
   without copying? Linking it is a new build dependency.

## 4. Out of scope

Private windows, clearing browsing data, a download history across restarts, password prompts and
external-app links (to be filed separately).
