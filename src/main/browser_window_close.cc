// BrowserWindow's part of asking before closing loses work: a running download or a page with
// unsaved changes.

#include <algorithm>
#include <utility>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

namespace {

// A page that does not answer in this time does not hold up the close.
constexpr int kUnsavedProbeTimeoutMs = 1000;

bool Same(const CloseQuestion& a, const CloseQuestion& b) {
    return a.kind == b.kind && a.target == b.target;
}

bool EndsIsland(CloseKind kind) { return kind == CloseKind::kQuit || kind == CloseKind::kRestart; }

}  // namespace

void BrowserWindow::OnDownloadUpdated(CefRefPtr<CefBrowser> browser,
                                      CefRefPtr<CefDownloadItem> download_item,
                                      CefRefPtr<CefDownloadItemCallback> callback) {
    CEF_REQUIRE_UI_THREAD();
    if (download_item != nullptr && download_item->IsValid() && browser != nullptr) {
        download_browsers_[browser->GetIdentifier()] = browser;
        const std::pair<int, std::uint32_t> key{browser->GetIdentifier(), download_item->GetId()};
        downloads_.Update(key.first, key.second, download_item->IsInProgress(),
                          download_item->GetTotalBytes());
        RecordDownloadUpdate(key.first, *download_item);
        if (callback != nullptr && download_item->IsInProgress()) {
            download_callbacks_[key] = callback;
            if (downloads_.Stopped(key.first, key.second)) {
                callback->Cancel();  // given up before CEF offered a way to
            }
        } else {
            download_callbacks_.erase(key);
        }
        if (!download_item->IsInProgress()) {
            ScheduleRetiredPageRelease();
        }
        RefreshCloseQuestion();
    }
}

std::size_t BrowserWindow::DownloadsAtStake(const CloseQuestion& question) {
    // Closing one tab leaves its downloads running.
    if (question.kind == CloseKind::kTab) {
        return 0;
    }
    for (const auto& [id, browser] : download_browsers_) {
        if (!browser->IsValid()) {
            downloads_.BrowserClosed(id);
            download_list_.PageGone(id);
        }
    }
    return downloads_.Running(question.space);
}

void BrowserWindow::StopDownloads(std::uint64_t space) {
    for (const auto& key : downloads_.Stop(space)) {
        if (const auto found = download_callbacks_.find(key); found != download_callbacks_.end()) {
            found->second->Cancel();
        }
    }
    ScheduleRetiredPageRelease();  // a page kept only for such a download can go
}

bool BrowserWindow::BeingAskedToClose(TabId tab) const {
    return std::ranges::any_of(probing_, [tab](const auto& entry) {
        return std::ranges::find(entry.second.question.tabs, tab) !=
               entry.second.question.tabs.end();
    });
}

std::vector<TabId> BrowserWindow::TabsOf(std::optional<SpaceId> space) const {
    std::vector<TabId> tabs;
    for (const Space& each : spaces_) {
        if (!space || each.id() == *space) {
            for (const Tab& tab : each.tabs()) {
                tabs.push_back(tab.id());
            }
        }
    }
    for (const auto& [favorite, tab] : virtual_tabs_) {
        if (!space || favorite.scope == FavoriteScope{space->value}) {
            tabs.push_back(tab.id());
        }
    }
    return tabs;
}

bool BrowserWindow::MayStopDownloads(bool restart, std::function<void()> proceed) {
    return MayClose({.kind = restart ? CloseKind::kRestart : CloseKind::kQuit,
                     .tabs = TabsOf(std::nullopt),
                     .proceed = std::move(proceed)});
}

bool BrowserWindow::MayClose(CloseQuestion question) {
    CEF_REQUIRE_UI_THREAD();
    if (close_agreed_) {
        return true;
    }
    // While the card asks about leaving Island, other closing waits for the answer.
    if (question_ && EndsIsland(question_->kind) && !EndsIsland(question.kind)) {
        return false;
    }
    if (question_ && Same(*question_, question)) {
        if (DownloadsAtStake(question) == 0 && unsaved_pages_ == 0) {
            EndCloseQuestion();
            return true;
        }
        // Closing again is the keyboard's way to press the confirming button.
        if (question.kind != CloseKind::kRestart && close_gate_.Press(ConfirmationNow())) {
            EndCloseQuestion();
            return true;
        }
        BringForwardForCloseCard();
        question_->proceed = std::move(question.proceed);
        if (ShowCloseCard(DownloadsAtStake(*question_))) {
            return false;
        }
        EndCloseQuestion();
        return true;
    }
    if (std::ranges::any_of(
            probing_, [&](const auto& entry) { return Same(entry.second.question, question); })) {
        return false;  // the pages have not answered yet
    }
    if (EndsIsland(question.kind)) {
        probing_.clear();  // quitting overrides the tabs still being asked
    }
    const int probe = ++last_probe_;
    probing_.emplace(probe, Probing{.question = std::move(question)});
    // One extra while the pages are being asked, so that an immediate answer cannot finish it.
    probing_.at(probe).waiting = 1;
    // A copy: answers may arrive while this loop runs.
    const std::vector<TabId> tabs = probing_.at(probe).question.tabs;
    for (const TabId tab : tabs) {
        SendUnsavedProbe(probe, tab);
    }
    const auto found = probing_.find(probe);
    if (--found->second.waiting == 0) {
        Probing done = std::move(found->second);
        probing_.erase(found);
        return !AskIfNeeded(std::move(done.question), done.unsaved);
    }
    if (!unsaved_probe_for_test_) {
        CefPostDelayedTask(
            TID_UI,
            CefCreateClosureTask(base::BindOnce(&BrowserWindow::FinishUnsavedProbe,
                                                CefRefPtr<BrowserWindow>(this), probe)),
            kUnsavedProbeTimeoutMs);
    }
    return false;
}

void BrowserWindow::SendUnsavedProbe(int probe, TabId id) {
    const auto answer = [this, probe](bool unsaved) { OnUnsavedAnswer(probe, unsaved); };
    if (unsaved_probe_for_test_) {
        ++probing_.at(probe).waiting;
        if (!unsaved_probe_for_test_(id, answer)) {
            --probing_.at(probe).waiting;
        }
        return;
    }
    const Tab* tab = FindTabById(id);
    const CefRefPtr<CefBrowser> browser = tab != nullptr ? tab->browser() : nullptr;
    if (browser == nullptr) {
        return;  // a sleeping tab, or one that never loaded, has nothing unsaved
    }
    ++probing_.at(probe).waiting;
    unsaved_bridge_.Call(
        browser, "Runtime.evaluate", UnsavedProbeParams(),
        [keep = CefRefPtr<BrowserWindow>(this), answer](agent::DevToolsReply reply) {
            answer(reply.ok && SaysUnsaved(reply.result));
        });
}

void BrowserWindow::OnUnsavedAnswer(int probe, bool unsaved) {
    const auto found = probing_.find(probe);
    if (found == probing_.end()) {
        return;  // too late: the wait is over
    }
    found->second.unsaved += unsaved ? 1 : 0;
    if (--found->second.waiting != 0 || closing_) {
        return;
    }
    // Going on closes browsers, which must not happen while CEF is still delivering this page's
    // answer. Tests have no task runner and no CEF to re-enter.
    if (unsaved_probe_for_test_) {
        FinishUnsavedProbe(probe);
    } else {
        CefPostTask(TID_UI,
                    CefCreateClosureTask(base::BindOnce(&BrowserWindow::FinishUnsavedProbe,
                                                        CefRefPtr<BrowserWindow>(this), probe)));
    }
}

void BrowserWindow::FinishUnsavedProbe(int probe) {
    CEF_REQUIRE_UI_THREAD();
    const auto found = probing_.find(probe);
    if (found == probing_.end() || closing_) {
        return;
    }
    Probing done = std::move(found->second);
    probing_.erase(found);
    // A tab's question never replaces the one about quitting.
    if (question_ && EndsIsland(question_->kind) && !EndsIsland(done.question.kind)) {
        return;
    }
    const std::function<void()> proceed = done.question.proceed;
    if (!AskIfNeeded(std::move(done.question), done.unsaved)) {
        close_agreed_ = true;
        proceed();
        close_agreed_ = false;
    }
}

bool BrowserWindow::AskIfNeeded(CloseQuestion question, std::size_t unsaved) {
    EndCloseQuestion();
    const std::size_t downloads = DownloadsAtStake(question);
    if (downloads == 0 && unsaved == 0) {
        return false;
    }
    question_ = std::move(question);
    unsaved_pages_ = unsaved;
    BringForwardForCloseCard();
    if (!ShowCloseCard(downloads)) {
        // A question nobody can see must not keep Island open.
        EndCloseQuestion();
        return false;
    }
    // The pause counts from the card being on screen: restoring a minimized window takes time,
    // and one Cmd+Q can arrive here twice.
    close_gate_.Start(ConfirmationNow());
    return true;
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
    CloseDownloadsCard(/*refocus_page=*/false);
    // The address list would lie over the card.
    static_cast<void>(CloseAddressSuggestions());
    // The question is about the browser, not the page: it needs the window back.
    if (page_fullscreen_.tab().has_value()) {
        EndPageFullscreen();
    }
    // Only one question at a time: the camera card goes unanswered.
    DropPermissionPrompt();
    // A page's own card waits while this one asks, and returns once it is answered.
    RefreshPageDialog();
    const std::optional<KeyBinding> close_tab = keymap_.Binding(KeyAction::kCloseTab);
#if defined(__APPLE__)
    constexpr bool kMac = true;
#else
    constexpr bool kMac = false;
#endif
    close_card_text_ =
        MakeCloseCardText(question_->kind, downloads, unsaved_pages_,
                          close_tab ? FormatKeyGlyphs(*close_tab, kMac) : std::string());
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
    return close_card_->Show(close_card_text_);
}

void BrowserWindow::RefreshCloseQuestion() {
    if (!question_ || close_answer_pending_) {
        return;
    }
    const std::size_t running = DownloadsAtStake(*question_);
    // With nothing left to lose the card goes, and nothing closes: nobody said to.
    if ((running == 0 && unsaved_pages_ == 0) || !ShowCloseCard(running)) {
        EndCloseQuestion();
    }
}

void BrowserWindow::EndCloseQuestion() {
    question_.reset();
    unsaved_pages_ = 0;
    close_answer_pending_ = false;
    if (close_card_ != nullptr) {
        close_card_->Hide();
    }
    RefreshPageDialog();
    RefreshNotice();
}

void BrowserWindow::OnCloseCardAnswered(bool close) {
    close_answer_pending_ = true;
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AnswerCloseCard,
                                                            CefRefPtr<BrowserWindow>(this), close)));
}

void BrowserWindow::AnswerCloseCard(bool close) {
    CEF_REQUIRE_UI_THREAD();
    const std::function<void()> proceed = question_ ? question_->proceed : nullptr;
    EndCloseQuestion();
    if (close && proceed) {
        // The close starts inside proceed(), so the agreement covers it and nothing later.
        close_agreed_ = true;
        proceed();
        close_agreed_ = false;
    }
}

void BrowserWindow::AskThenCloseTab(TabId id) {
    CloseQuestion question{.kind = CloseKind::kTab, .target = id.value, .tabs = {id}};
    question.proceed = [this, id] {
        if (const Tab* shown = ShownTab();
            shown != nullptr && shown->id() == id && displayed_tabs_.favorite().has_value()) {
            CloseFavoriteTab();
        } else if (const auto location = TabLocation(id)) {
            static_cast<void>(CloseTabAt(location->first, location->second));
        }
    };
    const std::function<void()> close = question.proceed;
    if (MayClose(std::move(question))) {
        close();
    }
}

}  // namespace island
