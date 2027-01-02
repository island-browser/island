// BrowserWindow's part of the downloads list: what goes into it, the toolbar button and the card.

#include <algorithm>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "browser_window.h"
#include "download_path.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "reveal_file.h"

namespace island {

namespace {

std::string FailureText(cef_download_interrupt_reason_t reason) {
    const int code = static_cast<int>(reason);
    if (reason == CEF_DOWNLOAD_INTERRUPT_REASON_FILE_NO_SPACE) return "disk is full";
    if (reason == CEF_DOWNLOAD_INTERRUPT_REASON_FILE_ACCESS_DENIED)
        return "no access to the folder";
    // Chromium groups its reasons by the tens: network, then server.
    if (code >= 20 && code < 30) return "network error";
    if (code >= 30 && code < 40) return "server error";
    return "stopped";
}

DownloadReport ReportOf(CefDownloadItem& item) {
    DownloadReport report;
    report.path = PathFromUtf8(item.GetFullPath().ToString());
    report.received = item.GetReceivedBytes();
    report.total = item.GetTotalBytes();
    if (item.IsComplete()) {
        report.state = DownloadState::kDone;
    } else if (item.IsCanceled()) {
        report.state = DownloadState::kCancelled;
    } else if (item.IsInterrupted()) {
        report.state = DownloadState::kFailed;
        report.reason = FailureText(item.GetInterruptReason());
    } else if (item.IsPaused()) {
        report.state = DownloadState::kPaused;
    }
    return report;
}

}  // namespace

void BrowserWindow::RecordDownloadStart(CefRefPtr<CefBrowser> browser, CefDownloadItem& item,
                                        const std::filesystem::path& target) {
    std::string page;
    if (browser != nullptr && browser->GetMainFrame() != nullptr) {
        page = browser->GetMainFrame()->GetURL().ToString();
    }
    download_list_.Start({browser != nullptr ? browser->GetIdentifier() : 0, item.GetId()}, target,
                         DownloadSite(item.GetURL().ToString(), page));
    RefreshDownloads();
}

void BrowserWindow::RecordDownloadUpdate(int browser_id, CefDownloadItem& item) {
    const DownloadKey key{browser_id, item.GetId()};
    if (download_list_.Find(key) == nullptr) {
        return;
    }
    download_list_.Update(key, ReportOf(item));
    RefreshDownloads();
}

void BrowserWindow::ForgetDownloadPage(int browser_id) {
    download_list_.PageGone(browser_id);
    download_list_.CheckFiles();
    RefreshDownloads();
}

// The button and, if it is up, the card.
void BrowserWindow::RefreshDownloads() {
    if (closing_ || chrome_ == nullptr) {
        return;
    }
    chrome_->SetDownloadsState({.shown = download_list_.used(),
                                .running = download_list_.Running(),
                                .progress = download_list_.Progress()});
    if (downloads_card_open()) {
        downloads_card_->Update(download_list_.rows());
    }
}

DipRect BrowserWindow::DownloadsAnchorBounds() const {
    if (const std::optional<DipRect> button = chrome_->DownloadsButtonBoundsInWindow()) {
        return *button;
    }
    // No button on screen: the card hangs in the top right corner of the page.
    const CefRect page = FindAnchorBounds();
    return {.x = page.x + page.width, .y = page.y, .width = 0, .height = 0};
}

DipRect BrowserWindow::DownloadsAreaBounds() const {
    const CefRect root = chrome_->root()->GetBounds();
    return {.x = 0, .y = 0, .width = root.width, .height = root.height};
}

void BrowserWindow::ToggleDownloadsCard() {
    CEF_REQUIRE_UI_THREAD();
    if (downloads_card_open()) {
        CloseDownloadsCard(/*refocus_page=*/true);
        return;
    }
    // A question on screen comes first.
    if (closing_ || window_ == nullptr || chrome_ == nullptr || close_card_asking() ||
        DialogBrowserToShow().has_value() || (welcome_ != nullptr && welcome_->visible())) {
        return;
    }
    if (page_fullscreen_.tab().has_value()) {
        EndPageFullscreen();
    }
    static_cast<void>(CloseAddressSuggestions());
    CloseCheatsheet(/*refocus_page=*/false);
    ClosePeek();
    if (downloads_card_ == nullptr) {
        downloads_card_ = std::make_unique<DownloadsCardOverlay>(
            *this, window_, ResolvedTokens(ResolvedChromeTheme()), icon_resource_root_);
    }
    download_list_.CheckFiles();
    downloads_card_->Show(download_list_.rows(), DownloadsAnchorBounds(), DownloadsAreaBounds(),
                          downloads_button_pressed_);
    RefreshDownloads();
}

void BrowserWindow::CloseDownloadsCard(bool refocus_page) {
    CEF_REQUIRE_UI_THREAD();
    if (!downloads_card_open()) {
        return;
    }
    downloads_card_->Hide();
    if (refocus_page) {
        FocusBrowserView();
    }
}

// The card's buttons answer on their own task: what they do can rebuild or destroy the card that
// is still handling the press.
void BrowserWindow::OnDownloadsCardCloseRequested(bool refocus_page) {
    CEF_REQUIRE_UI_THREAD();
    CefPostTask(TID_UI,
                CefCreateClosureTask(base::BindOnce(&BrowserWindow::CloseDownloadsCard,
                                                    CefRefPtr<BrowserWindow>(this), refocus_page)));
}

void BrowserWindow::OnDownloadAction(DownloadKey key, DownloadAction action) {
    CEF_REQUIRE_UI_THREAD();
    CefPostTask(TID_UI,
                CefCreateClosureTask(base::BindOnce(&BrowserWindow::RunDownloadAction,
                                                    CefRefPtr<BrowserWindow>(this), key, action)));
}

void BrowserWindow::OnDownloadsClear() {
    CEF_REQUIRE_UI_THREAD();
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::ClearDownloads,
                                                            CefRefPtr<BrowserWindow>(this))));
}

void BrowserWindow::ClearDownloads() {
    download_list_.ClearFinished();
    RefreshDownloads();
}

void BrowserWindow::RunDownloadAction(DownloadKey key, DownloadAction action) {
    CEF_REQUIRE_UI_THREAD();
    const DownloadRow* row = download_list_.Find(key);
    if (closing_ || row == nullptr) {
        return;
    }
    if (action == DownloadAction::kReveal) {
        std::error_code error;
        if (std::filesystem::exists(row->path, error)) {
            RevealInFileManager(row->path);
        }
        download_list_.CheckFiles();
        RefreshDownloads();
        return;
    }
    const auto found = download_callbacks_.find({key.browser, key.id});
    if (found == download_callbacks_.end()) {
        return;
    }
    // CEF reports the new state back through OnDownloadUpdated.
    const CefRefPtr<CefDownloadItemCallback> callback = found->second;
    if (action == DownloadAction::kPause) {
        callback->Pause();
    } else if (action == DownloadAction::kResume) {
        callback->Resume();
    } else {
        callback->Cancel();
    }
}

}  // namespace island
