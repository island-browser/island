#include "include/views/cef_window.h"

#include "browser_window.h"

#include <cstdio>
#include <memory>
#include <utility>

#include "cef_address_parser.h"
#include "command_palette_view.h"
#include "include/cef_browser.h"
#include "include/wrapper/cef_helpers.h"
#include "space_menu.h"
#include <set>
#include <string>

#include "data_paths.h"
#include "web_data.h"

namespace island {

void BrowserWindow::RequestDeleteSpace(std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || index >= spaces_.size()) {
        return;
    }
    const SpaceId id = spaces_[index].id();
    const std::string title = "Delete " + spaces_[index].name() + "?";
    if (delete_space_confirmation_for_test_) {
        if (delete_space_confirmation_for_test_(title)) {
            CompleteDeleteSpace(id);
        }
        return;
    }
    if (window_ == nullptr) {
        return;
    }
    if (command_palette_ == nullptr) {
        command_palette_ = std::make_unique<CommandPaletteView>(
            *this, window_, ResolvedTokens(ResolvedChromeTheme()), &ParseAndValidate,
            icon_resource_root_);
    }
    space_icon_picker_open_ = false;
    space_menu_open_ = false;
    pending_space_delete_ = id;
    command_palette_->Show({}, {}, {}, DeleteSpacePaletteCommands(title), {});
}

std::vector<TabId> BrowserWindow::TabsLostBySigningOut(SpaceId id) {
    std::vector<TabId> tabs = TabsOf(id);
    // Signing out also closes global favorites that run in the space's context.
    for (const Space& space : spaces_) {
        const auto context = space.id() == id ? space.existing_request_context() : nullptr;
        if (context == nullptr) {
            continue;
        }
        for (const auto& [favorite, tab] : virtual_tabs_) {
            if (!favorite.scope && tab.browser() != nullptr &&
                context->IsSame(tab.browser()->GetHost()->GetRequestContext())) {
                tabs.push_back(tab.id());
            }
        }
    }
    return tabs;
}

bool BrowserWindow::SignOutSpace(SpaceId id) {
    // False only when signing out was tried and failed.
    const auto reset = [this, id] {
        for (std::size_t index = 0; index < spaces_.size(); ++index) {
            if (spaces_[index].id() == id) {
                if (!ResetSpaceWebData(index)) {
                    return false;
                }
                StopDownloads(id.value);
                return true;
            }
        }
        return true;
    };
    if (!MayClose({.kind = CloseKind::kSignOut,
                   .target = id.value,
                   .tabs = TabsLostBySigningOut(id),
                   .space = id.value,
                   .proceed = [reset] { static_cast<void>(reset()); }})) {
        return true;
    }
    return reset();
}

std::uint64_t BrowserWindow::DownloadSpace(CefRefPtr<CefBrowser> browser) {
    // The space whose site data the page uses: a global favorite or Peek keeps the context it
    // was opened in, whatever space is on screen now.
    if (browser != nullptr) {
        const auto context = browser->GetHost()->GetRequestContext();
        for (const Space& space : spaces_) {
            const auto own = space.existing_request_context();
            if (own != nullptr && own->IsSame(context)) {
                return space.id().value;
            }
        }
    }
    if (const Tab* tab = FindTabByBrowser(browser)) {
        if (const auto location = TabLocation(tab->id())) {
            return spaces_[location->first].id().value;
        }
        for (const auto& [favorite, virtual_tab] : virtual_tabs_) {
            if (virtual_tab.id() == tab->id() && favorite.scope) {
                return *favorite.scope;
            }
        }
    }
    return active_space().id().value;
}

void BrowserWindow::CompleteDeleteSpace(SpaceId id) {
    if (!MayClose({.kind = CloseKind::kDeleteSpace,
                   .target = id.value,
                   .tabs = TabsOf(id),
                   .space = id.value,
                   .proceed = [this, id] { CompleteDeleteSpace(id); }})) {
        return;
    }
    for (std::size_t index = 0; index < spaces_.size(); ++index) {
        if (spaces_[index].id() == id) {
            StopDownloads(id.value);
            Space removed = RemoveSpaceAtIndex(index);
            if (tab_archive_.RemoveSpace(id.value) && !archive_path_.empty()) {
                static_cast<void>(tab_archive_.Save(archive_path_));
            }
            AttachActiveTabObservers();
            CloseSpaceBrowsers(removed);
            return;
        }
    }
}

void BrowserWindow::ReplaceLastTabWithStartTab(std::size_t index) {
    Space& space = spaces_[index];
    const TabId id = space.tabs().front().id();
    RememberClosedTab(space.tabs().front());
    const bool active = index == active_space_index_;
    if (active) {
        DetachActiveTabObservers();
    }
    const auto removed = space.RemoveTab(id);
    ForgetPlanTabMapping(id);
    space.AppendTab(Tab{NextTabId()});
    if (active) {
        AttachActiveTabObservers();
    } else {
        UpdateChromeCollections();
    }
    if (removed) {
        RetirePage(removed->browser(), removed->browser_view(), /*keep_downloads=*/true);
    }
}

json::Value BrowserWindow::WebDataSettingsJson() const {
    json::Value spaces = json::Value::MakeArray();
    for (const Space& space : spaces_) {
        spaces.Push(json::Value::MakeObject()
                        .Set("id", json::Value::String(std::to_string(space.id().value)))
                        .Set("name", json::Value::String(space.name()))
                        .Set("available", json::Value::Bool(!space.web_data_path().empty())));
    }
    return spaces;
}

bool BrowserWindow::ResetSpaceWebData(std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || index >= spaces_.size() || spaces_[index].web_data_path().empty()) {
        return false;
    }
    auto& space = spaces_[index];
    const auto key = NewWebDataKey();
    const auto path = SpaceWebDataPath(web_data_root_, key);
    if (!EnsurePrivateDirectory(path)) {
        return false;
    }
    if (!WriteWebDataTombstone(web_data_root_, space.web_data_key())) {
        std::error_code error;
        std::filesystem::remove(path, error);
        return false;
    }

    ForgetSpacePermissions(space.web_data_key());

    const bool active = index == active_space_index_;
    const auto old_context = space.existing_request_context();
    const auto in_space_context = [&old_context](CefRefPtr<CefBrowser> browser) {
        return old_context != nullptr && browser != nullptr &&
               old_context->IsSame(browser->GetHost()->GetRequestContext());
    };
    if (peek_ != nullptr && (active || in_space_context(peek_->browser()))) {
        ClosePeek();
    }
    if (active) {
        DetachActiveTabObservers();
    }
    std::vector<std::pair<CefRefPtr<CefBrowser>, CefRefPtr<CefBrowserView>>> closing;
    const auto detach_browser = [this, &closing](Tab& tab) {
        tab.SetStartupUrl(EffectiveUrl(tab));
        closing.emplace_back(tab.browser(), tab.browser_view());
        tab.SetBrowser(nullptr);
        tab.SetBrowserView(nullptr);
    };
    for (Tab& tab : space.tabs()) {
        detach_browser(tab);
    }
    for (auto& [favorite, tab] : virtual_tabs_) {
        if (favorite.scope == FavoriteScope{space.id().value} ||
            in_space_context(tab.browser()) || (active && !favorite.scope && !tab.browser())) {
            detach_browser(tab);
        }
    }

    space.ResetRequestContext();
    space.SetWebDataKey(key);
    space.SetWebDataPath(path);
    if (active) {
        AttachActiveTabObservers();
    } else {
        UpdateChromeCollections();
    }
    // A download must not keep the profile that is being cleared in use.
    for (const auto& [browser, view] : closing) {
        RetirePage(browser, view, /*keep_downloads=*/false);
    }
    ScheduleLocalPagesRender();
    return true;
}

void BrowserWindow::InitializeSpaceWebData() {
    if (!persist_session_) {
        return;
    }
    web_data_root_ = IslandWebDataRoot();
    if (!EnsurePrivateDirectory(web_data_root_) ||
        !EnsurePrivateDirectory(SpaceWebDataRoot(web_data_root_))) {
        web_data_root_.clear();
        std::fputs("Island will use in-memory site data because storage is unavailable.\n", stderr);
        return;
    }
    std::set<std::string> live;
    for (Space& space : spaces_) {
        if (!IsValidWebDataKey(space.web_data_key()) || live.contains(space.web_data_key())) {
            space.SetWebDataKey(NewWebDataKey());
            MarkSessionDirty();
        }
        live.insert(space.web_data_key());
    }
    const auto sweep = SweepWebData(web_data_root_, live, session_loaded_for_web_data_);
    for (const auto& key : sweep.removed) {
        std::fprintf(stderr, "Island removed deleted space storage %s.\n", key.c_str());
    }
    for (const auto& key : sweep.orphans) {
        std::fprintf(stderr, "Island retained unreferenced space storage %s.\n", key.c_str());
    }
    for (Space& space : spaces_) {
        AssignWebData(space);
    }
}

void BrowserWindow::AssignWebData(Space& space) {
    if (web_data_root_.empty()) {
        return;
    }
    if (!IsValidWebDataKey(space.web_data_key())) {
        space.SetWebDataKey(NewWebDataKey());
        MarkSessionDirty();
    }
    const auto path = SpaceWebDataPath(web_data_root_, space.web_data_key());
    if (EnsurePrivateDirectory(path)) {
        space.SetWebDataPath(path);
    } else {
        std::fprintf(stderr, "Island could not open storage for space %s.\n",
                     space.web_data_key().c_str());
    }
}

void BrowserWindow::TombstoneWebData(const Space& space) {
    ForgetSpacePermissions(space.web_data_key());
    if (!space.web_data_path().empty() &&
        !WriteWebDataTombstone(web_data_root_, space.web_data_key())) {
        std::fprintf(stderr, "Island could not mark space storage %s for deletion.\n",
                     space.web_data_key().c_str());
    }
}

}  // namespace island
