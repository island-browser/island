// BrowserWindow's address-field suggestions. The declarations live in browser_window.h; the
// ranking is address_suggestions.h and the card is suggestion_overlay.h. Candidates are only
// what Island already holds on the device: the typed text is not sent anywhere.

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "address_list.h"
#include "browser_window.h"
#include "cef_address_parser.h"
#include "command_palette.h"
#include "command_palette_view.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {
namespace {

// More than the list shows: deduplication and stricter matching drop some.
constexpr std::size_t kSuggestionHistoryResults = 20;

}  // namespace

void BrowserWindow::OnAddressTextEdited(std::string_view text) {
    CEF_REQUIRE_UI_THREAD();
    // A user action that left the text alone (moving the caret) changes nothing.
    // A chip's query is for one site: nothing is suggested and nothing leaves the device.
    if (closing_ || site_search_.has_value() || text == suggestion_query_) {
        return;
    }
    suggestion_query_ = std::string(text);
    site_search_hint_ = MatchSiteSearch(text);
    PresentSiteSearch();
    // New text starts over: no row stays picked, and answers for the older text are dropped.
    suggestions_.ClearHighlight();
    const std::uint64_t request = ++suggestion_request_;
    if (suggestion_query_.empty()) {
        static_cast<void>(CloseAddressSuggestions());
        return;
    }
    // Tabs and bookmarks are listed at once; history follows from its worker.
    RankSuggestions();
    if (history_ == nullptr || !prefs_.remember_history) {
        return;
    }
    history_->QueryAsync(
        suggestion_query_,
        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::system_clock::now().time_since_epoch())
                                       .count()),
        kSuggestionHistoryResults,
        [window = CefRefPtr<BrowserWindow>(this), request](std::vector<HistoryResult> results) {
            CefPostTask(TID_UI,
                        CefCreateClosureTask(base::BindOnce(&BrowserWindow::ApplySuggestionHistory,
                                                            window, request, std::move(results))));
        });
}

void BrowserWindow::ApplySuggestionHistory(std::uint64_t request,
                                           std::vector<HistoryResult> results) {
    CEF_REQUIRE_UI_THREAD();
    // A late answer for older text is dropped; so is one that arrives after the list closed.
    if (closing_ || request != suggestion_request_) {
        return;
    }
    suggestion_history_ = std::move(results);
    RankSuggestions();
}

void BrowserWindow::RankSuggestions() {
    CEF_REQUIRE_UI_THREAD();
    std::vector<AddressSuggestion> candidates;
    const Tab* shown = ShownTab();
    for (const Tab& tab : active_space().tabs()) {
        // Switching to the tab on screen would do nothing.
        if (shown != nullptr && tab.id() == shown->id()) {
            continue;
        }
        candidates.push_back({.kind = SuggestionKind::kTab,
                              .title = tab.navigation_state().snapshot().page_title,
                              .url = WebUrlOf(tab),
                              .tab = tab.id()});
    }
    for (PaletteBookmarkEntry& bookmark : PaletteBookmarkEntries()) {
        // Favorites are per space: another space's favorite is an ordinary bookmark here.
        const bool favorite =
            bookmark.id != 0 && (IsFavorite(std::nullopt, bookmark.id) ||
                                 IsFavorite(FavoriteScope{active_space().id().value}, bookmark.id));
        candidates.push_back(
            {.kind = favorite ? SuggestionKind::kFavorite : SuggestionKind::kBookmark,
             .title = std::move(bookmark.title),
             .url = std::move(bookmark.url)});
    }
    for (const HistoryResult& visit : suggestion_history_) {
        candidates.push_back(
            {.kind = SuggestionKind::kHistory, .title = visit.title, .url = visit.url});
    }
    suggestions_.SetRows(RankAddressSuggestions(suggestion_query_, candidates));
    PresentSuggestions();
}

void BrowserWindow::PresentSuggestions() {
    CEF_REQUIRE_UI_THREAD();
    if (window_ == nullptr || chrome_ == nullptr) {
        return;
    }
    if (suggestions_.rows().empty()) {
        if (suggestion_overlay_ != nullptr) {
            suggestion_overlay_->Hide();
        }
        return;
    }
    if (suggestion_overlay_ == nullptr) {
        // The overlay calls from inside its own event handling, so both only post work.
        suggestion_overlay_ = std::make_unique<SuggestionOverlay>(
            window_, ResolvedTokens(ResolvedChromeTheme()),
            SuggestionOverlay::Callbacks{
                .activate = [this](std::size_t index) { ActivateAddressSuggestion(index); },
                .dismiss =
                    [this] {
                        CefPostTask(TID_UI,
                                    CefCreateClosureTask(base::BindOnce(
                                        [](CefRefPtr<BrowserWindow> window) {
                                            static_cast<void>(window->CloseAddressSuggestions());
                                        },
                                        CefRefPtr<BrowserWindow>(this))));
                    }});
    }
    suggestion_overlay_->Show(suggestions_, chrome_->AddressBoundsInWindow());
}

bool BrowserWindow::EnterSiteSearch(std::string_view typed) {
    CEF_REQUIRE_UI_THREAD();
    // Only the site the hint offers: a kept search query with no hint leaves Tab alone.
    const SiteSearchSite* site = MatchSiteSearch(typed);
    if (closing_ || site_search_.has_value() || site == nullptr || site != site_search_hint_ ||
        address_bar_model_.snapshot().mode == AddressBarMode::kResting) {
        return false;
    }
    static_cast<void>(CloseAddressSuggestions());
    const Tab* shown = ShownTab();
    site_search_ =
        SiteSearchChip{.site = site,
                       .typed = std::string(typed),
                       .tab = shown != nullptr ? std::optional<TabId>(shown->id()) : std::nullopt};
    site_search_hint_ = nullptr;
    if (chrome_ != nullptr) {
        chrome_->SetAddressText("");
    }
    PresentSiteSearch();
    return true;
}

bool BrowserWindow::TakeAddressTab() {
    CEF_REQUIRE_UI_THREAD();
    if (chrome_ == nullptr || !chrome_->address_selection_snapshot().has_focus) {
        return false;
    }
    return EnterSiteSearch(chrome_->address_text());
}

bool BrowserWindow::LeaveSiteSearch() {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || !site_search_.has_value()) {
        return false;
    }
    const std::string typed = site_search_->typed;
    site_search_.reset();
    suggestion_query_.clear();
    if (chrome_ != nullptr) {
        chrome_->SetAddressText(typed);
    }
    // The typed text is back, with its hint and list.
    OnAddressTextEdited(typed);
    return true;
}

std::string_view BrowserWindow::site_search_name() const noexcept {
    return site_search_.has_value() ? site_search_->site->name : std::string_view();
}

std::string_view BrowserWindow::site_search_hint() const noexcept {
    return site_search_hint_ != nullptr ? site_search_hint_->name : std::string_view();
}

void BrowserWindow::PresentSiteSearch() {
    // Tab is taken before focus traversal on macOS only (main_mac.mm). Elsewhere it moves focus,
    // so no hint may offer it.
#if defined(OS_MAC)
    const std::string_view hint = site_search_hint();
#else
    const std::string_view hint;
#endif
    if (chrome_ != nullptr) {
        chrome_->SetSiteSearch(site_search_name(), hint);
    }
}

void BrowserWindow::DropSiteSearch() {
    site_search_.reset();
    site_search_hint_ = nullptr;
    PresentSiteSearch();
}

bool BrowserWindow::MoveAddressSuggestion(int delta) {
    CEF_REQUIRE_UI_THREAD();
    if (suggestions_.rows().empty()) {
        return false;
    }
    suggestions_.Move(delta);
    PresentSuggestions();
    return true;
}

bool BrowserWindow::AcceptAddressSuggestion() {
    CEF_REQUIRE_UI_THREAD();
    const std::optional<std::size_t> highlighted = suggestions_.highlighted();
    if (!highlighted) {
        return false;
    }
    ActivateAddressSuggestion(*highlighted);
    return true;
}

bool BrowserWindow::CloseAddressSuggestions() {
    CEF_REQUIRE_UI_THREAD();
    const bool was_listed = !suggestions_.rows().empty();
    // The query is kept, so the same text does not bring the list back.
    DropSuggestionRows();
    if (suggestion_overlay_ != nullptr) {
        suggestion_overlay_->Hide();
    }
    return was_listed;
}

void BrowserWindow::DropSuggestionRows() {
    CEF_REQUIRE_UI_THREAD();
    ++suggestion_request_;  // an answer still in flight must not reopen the list
    suggestions_.Clear();
    suggestion_history_.clear();
}

void BrowserWindow::ActivateAddressSuggestion(std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || index >= suggestions_.rows().size()) {
        return;
    }
    // The row is copied and the list emptied now: the press that picked it may also blur the
    // field, and a second report of the same click must find nothing.
    AddressSuggestion picked = suggestions_.rows()[index];
    DropSuggestionRows();
    if (!ui_tasks_enabled_for_test_) {
        // Headless tests have no CEF task queue.
        OpenAddressSuggestion(picked);
        return;
    }
    // This may run inside the overlay's mouse monitor, so the card is taken down, and the
    // monitor with it, only from the next task.
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                            [](CefRefPtr<BrowserWindow> window, AddressSuggestion suggestion) {
                                window->OpenAddressSuggestion(suggestion);
                            },
                            CefRefPtr<BrowserWindow>(this), std::move(picked))));
}

void BrowserWindow::OpenAddressSuggestion(const AddressSuggestion& suggestion) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_) {
        return;
    }
    static_cast<void>(CloseAddressSuggestions());
    if (suggestion.kind == SuggestionKind::kTab) {
        CancelAddressEditing();
        ActivatePaletteTab(suggestion.tab);
    } else {
        // This runs after the press, which may already have blurred the field, and a resting
        // address model submits nothing.
        address_bar_model_.Focus();
        PaletteBookmarkEntry entry;
        entry.title = suggestion.title;
        entry.url = suggestion.url;
        OpenBookmark(entry);
    }
    FocusBrowserView();
}

void BrowserWindow::RequestOpenAddressList(const std::vector<std::string>& urls) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || urls.empty()) {
        return;
    }
    if (!AddressListNeedsConfirmation(urls.size())) {
        OpenAddressList(urls);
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
    pending_space_delete_.reset();
    space_icon_picker_open_ = false;
    space_menu_open_ = false;
    pending_address_list_ = urls;
    const std::string count = std::to_string(urls.size());
    const std::string title = "Open " + count + " tabs?";
    command_palette_->Show(
        {}, {}, {},
        {
            {.id = std::string(kAddressListCancelCommand), .title = "Cancel", .group_title = title},
            {.id = std::string(kAddressListOpenCommand),
             .title = "Open " + count + " tabs",
             .group_title = title},
        },
        {});
}

void BrowserWindow::OpenAddressList(const std::vector<std::string>& urls) {
    CEF_REQUIRE_UI_THREAD();
    // Each address goes through the same validation as a typed one; an invalid one is skipped.
    for (const std::string& url : urls) {
        // Not routed by site rules: the whole list opens in the space the person is in.
        static_cast<void>(OpenNewTab(url, /*route=*/false));
    }
}

}  // namespace island
