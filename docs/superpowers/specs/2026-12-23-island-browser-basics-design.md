# Basic browser functions: design

Status: **accepted** by the owner on 2026-12-23, with the decisions in §3. Issues: #86 (audit), #87 to #92.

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
| `alert`, `confirm`, `prompt`, macOS | no `CefJSDialogHandler` | CEF's native dialogs, probably, **unverified** | #90 |
| Same, Windows and Linux | same | no native runner: CEF dismisses the dialog and accepts leaving the page, **unverified** | #90 |
| Leave-page warning | tabs close with `CloseBrowser(true)` | closing a tab never asks | #90 |
| Invalid certificate | no `OnCertificateError` | request cancelled | #90 |
| Failed load | the error code is stored, the chrome does not show it | blank page or CEF default, **unverified** | #90 |
| Print | no command | no menu item or shortcut; `window.print()` **unverified** | #91 |
| Default browser | no URL types in `Info.plist` | cannot be chosen | #91 |
| Copy address | `clipboard_stub.cc` | always fails on Windows and Linux | #92 |

Also missing and not covered by an issue: HTTP password prompts (`GetAuthCredentials`) and links
to other apps such as `mailto:` (`OnProtocolExecution`). File chooser dialogs need a runtime check.

## 2. Proposed behaviour

New behaviour goes in its
own files with CEF-free policy code and tests; `browser_window.cc` and `browser_chrome.cc` only
forward calls.

- **Full screen (#88).** A page that asks for full screen gets the whole window in macOS full
  screen, without sidebar or toolbar. Escape leaves it and is handled before the page sees it
  (`OnPreKeyEvent`). A short native line names the site and says how to exit. A window that was
  already in full screen stays there. A tab that is not shown is refused. The page leaves full
  screen when a permission card, a dialog or an agent confirmation appears, and full screen is refused
  while a card or dialog is still open. Peek is unchanged:
  full screen there stays inside the card.
- **Permissions (#87).**
  - The first version asks for camera and microphone only. Location and notifications come later,
    after checking that they would work at all: location needs a provider that may send network
    data to an outside service, and notifications need something to display them.
  - Every other kind (screen capture, clipboard, MIDI, local network, file system access, multiple
    downloads and the rest) is refused, including a mixed request with one unlisted kind.
  - The card under the address field names the site and what it wants, with **Allow** and
    **Block**. Closing it saves nothing.
  - An answer is saved per full origin (scheme, host, port), per kind and per space, until removed
    in Settings, which lists them. An answer for one kind never covers another.
  - A frame from another site is refused in the first version.
  - Only the tab on screen gets a card. Navigation, tab close or `OnDismissPermissionPrompt` drop
    it. An agent can never answer it.
  - macOS: add `NSCameraUsageDescription` and `NSMicrophoneUsageDescription` to both
    `Info.plist.in` files (without them macOS ends the app), and say so on the card when the person
    allowed the site but macOS refused.
- **Downloads (#89).** A button appears in the toolbar once something is downloaded. It opens a
  list with name, progress, **Cancel** and **Show in folder**, with no "Open". The list lasts until
  quit. Files still go to Downloads without a dialog. Cancel leaves no partial file. Quitting with
  a download running asks first. Downloads that a page starts by itself are limited. Check that
  macOS files get the quarantine attribute.
- **Dialogs (#90).** `alert`, `confirm` and `prompt` are a card over the page that shows the site's
  host, with a way to mute a page that repeats them.
- **Leaving a page (#90).** Closing a tab, or quitting, with unsaved changes asks first, and
  "stay" leaves the window as it was. Today `CanClose` sets `closing_`, stops the agent and
  force-closes the other tabs before it asks the shown one, and nothing resets `closing_`. Tab
  close removes the tab from the model before `CloseBrowser(true)`; space deletion and favorite
  tabs force-close too. All of these have to ask before anything is torn down.
- **Certificate errors (#90).** A local page names the host and the reason and offers **Back**.
  There is no way past the error. The address field keeps the failed address, Reload tries again,
  and the error page cannot send local page messages (`\x01island:`). CEF reports main-frame
  errors only and blocks bad sub-resources itself.
- **Print (#91).** `Cmd/Ctrl+P` and a menu item open the system print dialog, which saves to PDF on
  macOS.
- **Default browser (#91).** A button in Settings asks the system. Links from other apps open in a
  new tab, following the space routing rules.
- **Copy address (#92).** First try CEF's own clipboard through a `CefTextfield` (`SelectAll`, then
  `ExecuteCommand(CEF_TFC_COPY)`), which needs nothing new on any system. Only if that fails:
  the Win32 clipboard on Windows, and a decision about a Linux dependency.

New cards and the downloads list are shown to the owner in pictures before their merge.

## 3. Decisions

Decided by the owner on 2026-12-23:

1. Site permissions are remembered per space until removed in Settings. Camera and microphone come
   first.
2. A site with a bad certificate does not open. There is no "continue anyway".
3. Island asks before closing a tab or quitting when there are unsaved changes or a running
   download.
4. Full screen has no sidebar and shows a hint about Escape.

The owner has not seen how the new cards and the downloads list look: show pictures before those
pull requests merge.

## 4. Out of scope

Private windows, clearing browsing data, a download history across restarts, password prompts and
external-app links (to be filed separately).
