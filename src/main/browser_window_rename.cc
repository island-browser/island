// Renaming a tab: the window's side of the name field in the tab's sidebar row.

#include <string>
#include <utility>

#include "browser_chrome.h"
#include "browser_window.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

std::string BrowserWindow::RowTitle(const Tab& tab) const {
    if (!tab.custom_title().empty()) {
        return tab.custom_title();
    }
    return IsSettingsPageUrl(EffectiveUrl(tab)) ? "Settings" : tab.DisplayTitle();
}

void BrowserWindow::BeginTabRenaming() {
    CEF_REQUIRE_UI_THREAD();
    // A favorite on screen has no row in the tab list, and the start page's sidebar is not shown.
    if (closing_ || renaming_tab_.has_value() || spaces_.empty() ||
        !active_space().has_active_tab() || displayed_tabs_.favorite().has_value() ||
        StartSidebarHidden()) {
        return;
    }
    const Tab& tab = active_space().tabs()[active_space().active_tab_index()];
    renaming_tab_ = tab.id();
    rename_start_ = RowTitle(tab);
    rename_typed_.reset();
    // A collapsed or hidden sidebar opens for the length of the edit.
    BeginTransientSidebarExpand();
    UpdateChromeCollections();
}

void BrowserWindow::OnTabRenameEdited(std::string_view text) { rename_typed_ = std::string(text); }

void BrowserWindow::EndStaleTabRename() {
    if (!renaming_tab_.has_value() || spaces_.empty() ||
        (active_space().has_active_tab() && active_space().active_tab_id() == *renaming_tab_ &&
         !displayed_tabs_.favorite().has_value())) {
        return;
    }
    // Keeps what was typed, as leaving the field does.
    OnTabRenameFinished(rename_typed_, /*refocus_page=*/false);
}

void BrowserWindow::OnTabRenameFinished(std::optional<std::string> name, bool refocus_page) {
    CEF_REQUIRE_UI_THREAD();
    const std::optional<TabId> id = std::exchange(renaming_tab_, std::nullopt);
    if (closing_ || !id.has_value()) {
        return;
    }
    // The text the field opened with is not a new name: the tab keeps following its page.
    if (Tab* tab = FindTabById(*id);
        tab != nullptr && name.has_value() &&
        SanitizeTabName(*name) != SanitizeTabName(rename_start_)) {
        tab->SetCustomTitle(*name);
        MarkSessionDirty();
    }
    rename_typed_.reset();
    // The address field may share the opened sidebar: then the end of its edit closes it.
    // Not EndTransientSidebarExpand: that also moves the keyboard to the page.
    if (address_bar_model_.snapshot().mode == AddressBarMode::kResting &&
        sidebar_state_.EndTransientExpand()) {
        ApplySidebarState();
    }
    UpdateChromeCollections();
    if (refocus_page) {
        FocusBrowserView();
    }
}

}  // namespace island
