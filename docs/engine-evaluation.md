# Engine decision for the workspace

Keep CEF for the first workspace release. The interface itself runs on WebKit,
but switching the whole browser would break some Chromium-specific workflows.
Keep project and task state free of engine types.

## Local evidence

On Apple Silicon, macOS 26, the Release build of 3a6af43 occupied 323 MiB
according to du -sh. The bundled CEF framework accounted for 307 MiB. That
is disk usage, not RAM. A system view would remove the bundled engine at the
cost of depending on the OS version.

Both probes loaded the offline prototype, opened the sidebar, counted three
tabs and opened the groups dialog via a popover. In this file origin the
system WKWebView exposed navigator.gpu but neither navigator.usb,
navigator.serial nor showOpenFilePicker. Playwright HeadlessChrome 159
exposed all four. API presence does not establish hardware support.
This comparison does not measure Island's pinned CEF, RAM or real site parity.

Run from the root with Xcode and Playwright Core available.

```sh
swiftc -swift-version 6 docs/archive/webview/probe.swift -o /tmp/island-webkit
/tmp/island-webkit
node docs/archive/webview/chromium.cjs
```

## Tradeoffs

- [WKWebView](https://developer.apple.com/documentation/webkit/wkwebview)
  is a credible macOS option if the install footprint takes precedence.
  Island's src/main/devtools_bridge.cc sends Chromium DevTools messages.
  Rebuild and test that bridge, native views, profile isolation, request
  filtering and downloads before switching. Existing Alloy builds also
  lack Chrome Web Store support. Preserve Island session and bookmark formats
  and never point a second engine at a live Chromium profile.
- [WebView2 Evergreen](https://learn.microsoft.com/en-us/microsoft-edge/webview2/concepts/distribution)
  shares a [Chromium-based runtime](https://learn.microsoft.com/en-us/microsoft-edge/webview2/)
  on Windows. It offers the closest fit for a smaller installer on Windows
  but does not reduce the engine to a lightweight library on all targets.

Before deciding on a port, compare the same local fixtures and representative
sites with 1, 10 and 30 tabs, measuring cold startup and total process-tree
footprint before and after sleeping background tabs. Verify sign-in, passkeys,
media playback, site permissions, agent actions and import on separate test
profiles. Ship no automatic engine fallback that changes storage mid-session.
