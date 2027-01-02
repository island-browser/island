// The optional cleanup of old tabs (see tab_archive.h).
#include <algorithm>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

namespace {

// "Last shown" is saved with the session, so it is not rewritten on every tick.
constexpr std::int64_t kShownStepMs = 10 * 60 * 1000;
constexpr int kArchiveNoticeDelayMs = 5000;

}  // namespace

void BrowserWindow::NoteShown(Tab& tab, std::int64_t now_ms) {
    const std::int64_t shown = tab.shown_ms();
    if (shown == 0 || shown > now_ms || now_ms - shown >= kShownStepMs) {
        tab.SetShownMs(now_ms);
        MarkSessionDirty();
    }
}

bool BrowserWindow::ArchiveAllows(const Space& space, const Tab& tab) {
    const TabId id = tab.id();
    const bool split =
        space.split().has_value() && (space.split()->first == id || space.split()->second == id);
    bool grouped = tab.group_parent().has_value() || !tab.group_label().empty() ||
                   space.workspace().ForTab(id) != nullptr;
    for (const Tab& other : space.tabs()) {
        grouped = grouped || other.group_parent() == id;
    }
    const CefRefPtr<CefBrowser> browser = tab.browser();
    const bool agent_works = agent_queue_.current() != nullptr || AgentTurnOpen();
    // Unsaved input is the page's own answer, asked in SweepArchive. Every space keeps its
    // selected tab, so switching to it never lands somewhere else.
    return !ArchiveKeeps(
        {.web_page = !WebUrlOf(tab).empty(),
         .selected = space.has_active_tab() && space.active_tab_id() == id,
         .pinned = tab.pinned(),
         .split = split,
         .grouped = grouped,
         .playing = tab.unexplained_sound(),
         .downloading = browser != nullptr && downloads_.Downloading(browser->GetIdentifier()),
         .capturing = tab.capturing(),
         .agent_in_use =
             AgentTaskUses(id) ||
             (agent_works && (tab.opened_by_agent() || agent_page_calls_.contains(id.value)))});
}

void BrowserWindow::SweepArchive(std::int64_t now_ms) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || spaces_.empty()) {
        return;
    }
    // Shown tabs are noted first, so the tab on screen is never counted as old. A call or an
    // agent task counts as use too: the days start when it ends.
    for (std::size_t n = 0; n < spaces_.size(); ++n) {
        Space& space = spaces_[n];
        for (Tab& tab : space.tabs()) {
            const bool selected = space.has_active_tab() && space.active_tab_id() == tab.id();
            const bool split = space.split().has_value() && (space.split()->first == tab.id() ||
                                                             space.split()->second == tab.id());
            if (tab.shown_ms() == 0 || tab.shown_ms() > now_ms || tab.capturing() ||
                AgentTaskUses(tab.id()) || (n == active_space_index_ && (selected || split))) {
                NoteShown(tab, now_ms);
            }
        }
    }
    const bool may_sweep = archive_hold_.Tick(now_ms);
    if (!may_sweep || archive_path_.empty()) {
        return;
    }
    if (tab_archive_.Prune(now_ms)) {
        static_cast<void>(tab_archive_.Save(archive_path_));
    }
    std::vector<TabId> due;
    for (const Space& space : spaces_) {
        for (const Tab& tab : space.tabs()) {
            if (TabArchiveDue(tab.shown_ms(), now_ms, prefs_.tab_archive_days) &&
                ArchiveAllows(space, tab)) {
                due.push_back(tab.id());
            }
        }
    }
    for (const TabId id : due) {
        Tab* tab = FindTabById(id);
        if (tab == nullptr) {
            continue;
        }
        // A live page is asked first: it may hold unsaved input or be playing.
        if (tab->browser() != nullptr && !tab->sleeping()) {
            static_cast<void>(BeginSleepProbe(*tab, /*sound_check=*/false, /*archive=*/true));
        } else {
            static_cast<void>(ArchiveTab(id, now_ms));
        }
    }
}

bool BrowserWindow::ArchiveTab(TabId id, std::int64_t now_ms) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || archive_path_.empty()) {
        return false;
    }
    for (Space& space : spaces_) {
        const Tab* tab = space.FindTab(id);
        if (tab == nullptr) {
            continue;
        }
        if (!TabArchiveDue(tab->shown_ms(), now_ms, prefs_.tab_archive_days) ||
            !ArchiveAllows(space, *tab) || tab_archive_.full()) {
            return false;
        }
        TabArchive next = tab_archive_;
        next.Add({.space_id = space.id().value,
                  .url = WebUrlOf(*tab),
                  .title = tab->DisplayTitle(),
                  .archived_ms = now_ms,
                  .custom_title = tab->custom_title()});
        // The tab goes only once its address is safely on disk.
        if (!next.Save(archive_path_)) {
            return false;
        }
        tab_archive_ = std::move(next);
        // Never a selected tab, so what is on screen is left as it is: no detach and attach.
        std::optional<Tab> removed = space.RemoveTab(id);
        sleep_policy_.Forget(id);
        if (removed.has_value()) {
            RetirePage(removed->browser(), removed->browser_view(), /*keep_downloads=*/true);
        }
        MarkSessionDirty();
        UpdateChromeCollections();
        ScheduleLocalPagesRender();
        NoteArchived();
        return true;
    }
    return false;
}

void BrowserWindow::NoteArchived() {
    if (prefs_.tab_archive_notice_shown) {
        return;
    }
    // Pages answer one by one; the line is said once they have.
    if (++archived_for_notice_ == 1 && ui_tasks_enabled_for_test_ && persist_session_) {
        CefPostDelayedTask(TID_UI,
                           CefCreateClosureTask(base::BindOnce(&BrowserWindow::ShowArchiveNotice,
                                                               CefRefPtr<BrowserWindow>(this))),
                           kArchiveNoticeDelayMs);
    }
}

void BrowserWindow::ShowArchiveNotice() {
    if (closing_ || prefs_.tab_archive_notice_shown || archived_for_notice_ == 0) {
        return;
    }
    const std::string count = std::to_string(archived_for_notice_);
    ShowNotice(
        count + (archived_for_notice_ == 1 ? " old tab was archived" : " old tabs were archived"),
        "Find them under Archive on the All tabs page.");
    prefs_.tab_archive_notice_shown = true;
    SavePrefs();
}

json::Value BrowserWindow::TabArchiveJson() const {
    using json::Value;
    Value list = Value::MakeArray();
    for (const ArchivedTab& tab : tab_archive_.tabs()) {
        std::string space_name;
        for (const Space& space : spaces_) {
            if (space.id().value == tab.space_id) {
                space_name = space.name();
            }
        }
        list.Push(Value::MakeObject()
                      .Set("id", Value::String(std::to_string(tab.id)))
                      .Set("title",
                           Value::String(tab.custom_title.empty() ? tab.title : tab.custom_title))
                      .Set("page_title",
                           Value::String(tab.custom_title.empty() ? std::string() : tab.title))
                      .Set("url", Value::String(tab.url))
                      .Set("space", Value::String(space_name))
                      .Set("archived_ms", Value::Int(tab.archived_ms)));
    }
    return list;
}

bool BrowserWindow::RestoreArchivedTab(std::string_view entry) {
    CEF_REQUIRE_UI_THREAD();
    const auto& tabs = tab_archive_.tabs();
    const auto found = std::ranges::find_if(
        tabs, [entry](const ArchivedTab& tab) { return std::to_string(tab.id) == entry; });
    if (closing_ || found == tabs.end() ||
        (address_validator_ && !address_validator_(found->url).is_valid())) {
        return false;
    }
    const ArchivedTab tab = *found;
    // Space ids can differ after a restored backup: then the current space takes the tab.
    std::size_t target = active_space_index_;
    for (std::size_t n = 0; n < spaces_.size(); ++n) {
        if (spaces_[n].id().value == tab.space_id) {
            target = n;
        }
    }
    // One swap, straight to the restored tab.
    ClearInternalPage();
    AddTabInSpace(target, tab.url, TabPlacement::kEnd, false);
    if (!tab.custom_title.empty() && !spaces_[target].tabs().empty()) {
        spaces_[target].tabs().back().SetCustomTitle(tab.custom_title);
        UpdateChromeCollections();
    }
    // The entry goes only once the session holds the tab.
    if (!persist_session_ || SaveSession()) {
        tab_archive_.Remove(tab.id);
        static_cast<void>(tab_archive_.Save(archive_path_));
    }
    ScheduleLocalPagesRender();
    return true;
}

void BrowserWindow::ClearTabArchive() {
    archived_for_notice_ = 0;
    if (!archive_path_.empty()) {
        tab_archive_.Clear(archive_path_);
    }
    ScheduleLocalPagesRender();
}

bool BrowserWindow::SetTabArchiveDays(int days) {
    if (!IsValidTabArchiveDays(days)) {
        return false;
    }
    if (days != prefs_.tab_archive_days) {
        // An hour to take back a wrong click.
        archive_hold_.Restart();
    }
    prefs_.tab_archive_days = days;
    SavePrefs();
    return true;
}

void BrowserWindow::SetTabArchiveFileForTest(std::filesystem::path path) {
    archive_path_ = std::move(path);
    tab_archive_ = TabArchive::Load(archive_path_);
}

}  // namespace island
