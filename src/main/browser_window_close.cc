// BrowserWindow's part of asking before closing stops a download.

#include <utility>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

void BrowserWindow::OnDownloadUpdated(CefRefPtr<CefBrowser> browser,
                                      CefRefPtr<CefDownloadItem> download_item,
                                      CefRefPtr<CefDownloadItemCallback>) {
    CEF_REQUIRE_UI_THREAD();
    if (download_item != nullptr && download_item->IsValid() && browser != nullptr) {
        download_browsers_[browser->GetIdentifier()] = browser;
        downloads_.Update(browser->GetIdentifier(), download_item->GetId(),
                          download_item->IsInProgress(), download_item->GetTotalBytes());
        if (!download_item->IsInProgress()) {
            ScheduleRetiredPageRelease();
        }
        RefreshCloseQuestion();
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
        if (close_card_asking()) {
            EndCloseQuestion();
        }
        return true;
    }
    const bool first = !close_card_asking();
    if (!first && !restart && close_gate_.Press(ConfirmationNow())) {
        // Closing again is the keyboard's way to press Quit.
        EndCloseQuestion();
        return true;
    }
    proceed_after_card_ = std::move(proceed);
    close_card_restart_ = restart;
    BringForwardForCloseCard();
    if (!ShowCloseCard(running)) {
        // A question nobody can see must not keep Island open.
        EndCloseQuestion();
        return true;
    }
    // The pause counts from the card being on screen: restoring a minimized window takes time,
    // and one Cmd+Q can arrive here twice.
    if (first) {
        close_gate_.Start(ConfirmationNow());
    }
    return false;
}

void BrowserWindow::BringForwardForCloseCard() {
    ++close_card_fronted_;
    if (window_ == nullptr) {
        return;
    }
    // The question must be seen, also when a shutdown of the system asks for the close.
    if (window_->IsMinimized()) {
        window_->Restore();
    }
    window_->Show();
    window_->Activate();
}

bool BrowserWindow::ShowCloseCard(std::size_t downloads) {
    // The question takes the notice's place until it is answered.
    notice_.reset();
    // The question is about the browser, not the page: it needs the window back.
    if (page_fullscreen_.tab().has_value()) {
        EndPageFullscreen();
    }
    if (close_card_shown_for_test_.has_value()) {
        return *close_card_shown_for_test_;
    }
    if (window_ == nullptr) {
        return false;
    }
    if (close_card_ == nullptr) {
        close_card_ = std::make_unique<CloseCardOverlay>(*this, window_,
                                                         ResolvedTokens(ResolvedChromeTheme()));
    }
    return close_card_->Show(MakeCloseCardText(downloads, close_card_restart_));
}

void BrowserWindow::RefreshCloseQuestion() {
    if (!close_card_asking() || close_answer_pending_) {
        return;
    }
    const std::size_t running = downloads_.Running();
    // With nothing left to stop the card goes, and Island stays open: nobody said to quit.
    if (running == 0 || !ShowCloseCard(running)) {
        EndCloseQuestion();
    }
}

void BrowserWindow::EndCloseQuestion() {
    proceed_after_card_ = nullptr;
    close_answer_pending_ = false;
    if (close_card_ != nullptr) {
        close_card_->Hide();
    }
    RefreshNotice();
}

void BrowserWindow::OnCloseCardAnswered(bool close) {
    close_answer_pending_ = true;
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AnswerCloseCard,
                                                            CefRefPtr<BrowserWindow>(this), close)));
}

void BrowserWindow::AnswerCloseCard(bool close) {
    CEF_REQUIRE_UI_THREAD();
    std::function<void()> proceed = std::exchange(proceed_after_card_, nullptr);
    EndCloseQuestion();
    if (close && proceed) {
        // The close starts inside proceed(), so the agreement covers it and nothing later.
        stop_downloads_agreed_ = true;
        proceed();
        stop_downloads_agreed_ = false;
    }
}

}  // namespace island
