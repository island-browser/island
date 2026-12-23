// BrowserWindow's part of asking before closing stops a download.

#include <utility>

#include "browser_window.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

void BrowserWindow::OnDownloadUpdated(CefRefPtr<CefBrowser> browser,
                                      CefRefPtr<CefDownloadItem> download_item,
                                      CefRefPtr<CefDownloadItemCallback>) {
    CEF_REQUIRE_UI_THREAD();
    if (download_item != nullptr && download_item->IsValid() && browser != nullptr) {
        download_browsers_[browser->GetIdentifier()] = browser;
        downloads_.Update(download_item->GetId(), browser->GetIdentifier(),
                          download_item->IsInProgress());
    }
}

bool BrowserWindow::MayStopDownloads(bool restart, std::function<void()> proceed) {
    for (const auto& [id, browser] : download_browsers_) {
        if (!browser->IsValid()) {
            downloads_.BrowserClosed(id);
        }
    }
    const std::size_t running = downloads_.Running();
    if (stop_downloads_agreed_ || running == 0) {
        return true;
    }
    proceed_after_card_ = std::move(proceed);
    if (window_ != nullptr) {
        // The question must be seen, also when a shutdown of the system asks for the close.
        if (window_->IsMinimized()) {
            window_->Restore();
        }
        window_->Show();
        window_->Activate();
        if (close_card_ == nullptr) {
            close_card_ = std::make_unique<CloseCardOverlay>(
                *this, window_, ResolvedTokens(ResolvedChromeTheme()));
        }
        close_card_->Show(MakeCloseCardText(running, restart));
    }
    return false;
}

void BrowserWindow::OnCloseCardAnswered(bool close) {
    std::function<void()> proceed = std::exchange(proceed_after_card_, nullptr);
    if (close_card_ != nullptr) {
        close_card_->Hide();
    }
    if (close && proceed) {
        // The close starts inside proceed(), so the agreement covers it and nothing later.
        stop_downloads_agreed_ = true;
        proceed();
        stop_downloads_agreed_ = false;
    }
}

}  // namespace island
