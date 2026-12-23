// Run from the repository root on macOS. No existing browser profile is used.
import Cocoa
import WebKit

@MainActor
final class Probe: NSObject, WKNavigationDelegate {
    let start = ProcessInfo.processInfo.systemUptime
    let view: WKWebView
    override init() {
        let config = WKWebViewConfiguration()
        config.websiteDataStore = .nonPersistent()
        view = WKWebView(frame: NSRect(x: 0, y: 0, width: 1280, height: 800), configuration: config)
        super.init()
        view.navigationDelegate = self
    }
    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        let elapsed = ProcessInfo.processInfo.systemUptime - start
        webView.evaluateJavaScript("""
        (() => {
          const click = key => document.querySelector('[data-do="' + key + '"]').click();
          if (!document.querySelector('#composer input')) throw Error("No composer");
          click('toggle');
          click('collapse');
          document.querySelector('[popovertarget="more"]').click();
          if (!document.querySelector('#more:popover-open')) throw Error("Menu unavailable");
          click('groups');
          if (!document.querySelector('dialog[open]')) throw Error("No groups");
          return JSON.stringify({userAgent: navigator.userAgent,
            tabs: document.querySelectorAll('aside nav [data-do^="tab:"]').length,
            webUSB: !!navigator.usb, webSerial: !!navigator.serial,
            showOpenFilePicker: !!window.showOpenFilePicker, webGPU: !!navigator.gpu});
        })()
        """) { result, error in
            if let error = error { print(error); exit(1) }
            print("WKWebView init to didFinish (seconds):", elapsed)
            print(result as? String ?? "Missing result")
            exit(result == nil ? 1 : 0)
        }
    }
}

let app = NSApplication.shared
let probe = Probe()
let page = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
    .appendingPathComponent("prototype/index.html")
probe.view.loadFileURL(page, allowingReadAccessTo: page.deletingLastPathComponent())
DispatchQueue.main.asyncAfter(deadline: .now() + 20) { print("Timeout"); exit(1) }
app.run()
