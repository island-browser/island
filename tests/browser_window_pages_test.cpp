// Headless coverage of the Settings / All-tabs / import / shortcut seams of
// BrowserWindow. The CEF view types must be complete before browser_window.h.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "agent/fake_browser_host.h"
#include "agent/http_server.h"
#include "agent/plan_fixture.h"
#include "agent_context.h"
#include "agent_endpoint.h"
#include "browser_window.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_window.h"
#include "island_version.h"
#include "json_util.h"
#include "keymap.h"
#include "local_pages_html.h"
#include "plan_dev_fixture.h"
#include "plan_edits.h"
#include "research_prompt.h"
#include "session_store.h"
#include "sha256.h"
#include "start_tiles.h"
#include "support/scoped_data_home.h"
#include "table_export.h"
#include "updater.h"
#include "window_agent_host.h"

namespace island {
namespace {

using json::Value;

ValidatedAddress FakeValidate(std::string_view text) {
    const bool web = text.rfind("https://", 0) == 0 || text.rfind("http://", 0) == 0;
    if (!web || text.find(' ') != std::string_view::npos) {
        return {.url = {}, .error = AddressError::kNotAbsolute};
    }
    return {.url = std::string(text), .error = std::nullopt};
}

CefRefPtr<BrowserWindow> MakeWindow() {
    CefRefPtr<BrowserWindow> window = BrowserWindow::CreateHeadlessForTest("data:text/html,x");
    window->SetAddressValidatorForTest(&FakeValidate);
    return window;
}

std::filesystem::path ChromeBookmarksPath() {
#if defined(_WIN32)
    return "AppData/Local/Google/Chrome/User Data/Default/Bookmarks";
#elif defined(__APPLE__)
    return "Library/Application Support/Google/Chrome/Default/Bookmarks";
#else
    return ".config/google-chrome/Default/Bookmarks";
#endif
}

void WriteFile(const std::filesystem::path& path, std::string_view content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary | std::ios::trunc) << content;
}

const Space& SpaceAt(const BrowserWindow& window, std::size_t index) {
    return window.spaces()[index];
}

TEST(LocalPageRegistryTest, BookmarksUsesItsOwnLocalUrlAndDocument) {
    EXPECT_EQ(LocalPage::DisplayUrl(LocalPageKind::kBookmarks), "island://bookmarks");
    EXPECT_NE(LocalPageHtml(LocalPageKind::kBookmarks).find("<title>Bookmarks</title>"),
              std::string_view::npos);
}

TEST(BrowserWindowPagesTest, BookmarksStateProjectsFoldersScopesAndCurrentSpace) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const BookmarkResult bookmark =
        window->AddFavoriteByUrl(std::nullopt, "Island", "https://island.test/docs");
    ASSERT_TRUE(bookmark.ok());
    ASSERT_TRUE(window
                    ->AddFavoriteByUrl(FavoriteScope{window->active_space_id().value}, "Island",
                                       "https://island.test/docs")
                    .ok());

    const std::optional<Value> state = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(state.has_value());
    ASSERT_NE(state->FindMember("theme"), nullptr);
    ASSERT_EQ(state->FindMember("folders")->array_val.size(), 1U);
    ASSERT_EQ(state->FindMember("bookmarks")->array_val.size(), 1U);
    const Value& item = state->FindMember("bookmarks")->array_val[0];
    EXPECT_EQ(item.StringOr("host", ""), "island.test");
    EXPECT_TRUE(item.BoolOr("global", false));
    ASSERT_EQ(item.FindMember("spaces")->array_val.size(), 1U);
    EXPECT_EQ(state->FindMember("current_space")->StringOr("name", ""), "Default");
    EXPECT_EQ(state->StringOr("selected_folder", ""), "all");
    EXPECT_TRUE(state->FindMember("status")->IsNull());
}

TEST(BrowserWindowPagesTest, BookmarksDispatcherRejectsBadFieldsAndMutatesKnownRecords) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const BookmarkResult bookmark =
        window->AddFavoriteByUrl(std::nullopt, "Before", "https://before.test/");
    ASSERT_TRUE(bookmark.ok());
    const Bookmark* before = window->bookmarks().FindBookmark(bookmark.id);
    ASSERT_NE(before, nullptr);

    Value wrong_page = Value::MakeObject()
                           .Set("type", Value::String("bookmarks:delete"))
                           .Set("id", Value::Int(static_cast<std::int64_t>(bookmark.id)));
    Value empty_edit = Value::MakeObject()
                           .Set("type", Value::String("bookmarks:edit"))
                           .Set("id", Value::Int(static_cast<std::int64_t>(bookmark.id)))
                           .Set("title", Value::String(""))
                           .Set("url", Value::String(""));
    window->HandleSettingsMessageForTest(wrong_page);
    window->OnLocalPageMessage(LocalPageKind::kBookmarks, empty_edit);
    const Bookmark* unchanged = window->bookmarks().FindBookmark(bookmark.id);
    ASSERT_NE(unchanged, nullptr);
    EXPECT_EQ(unchanged->title, "Before");

    Value edit = Value::MakeObject()
                     .Set("type", Value::String("bookmarks:edit"))
                     .Set("id", Value::Int(static_cast<std::int64_t>(bookmark.id)))
                     .Set("title", Value::String("After"))
                     .Set("url", Value::String("https://after.test/"));
    window->OnLocalPageMessage(LocalPageKind::kBookmarks, edit);
    const Bookmark* after = window->bookmarks().FindBookmark(bookmark.id);
    ASSERT_NE(after, nullptr);
    EXPECT_EQ(after->title, "After");
    EXPECT_EQ(after->url, "https://after.test/");
    window->OnLocalPageMessage(LocalPageKind::kBookmarks,
                               *json::Parse(R"({"type":"folder:delete","id":1,"mode":"bad"})"));
    EXPECT_NE(window->bookmarks().FindFolder(1), nullptr);
}

TEST(BrowserWindowPagesTest, BookmarksDispatcherHandlesLibraryActionsAndTransientErrors) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const auto send = [&window](std::string_view text) {
        const std::optional<Value> message = json::Parse(text);
        ASSERT_TRUE(message.has_value()) << text;
        window->OnLocalPageMessage(LocalPageKind::kBookmarks, *message);
    };
    send(R"({"type":"folder:create","name":"Work"})");
    send(R"({"type":"folder:create","name":"Archive"})");
    const std::optional<Value> initial = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(initial.has_value());
    const Value* folders = initial->FindMember("folders");
    ASSERT_NE(folders, nullptr);
    ASSERT_EQ(folders->array_val.size(), 2U);
    const std::uint64_t work = static_cast<std::uint64_t>(folders->array_val[0].IntOr("id", 0));
    const std::uint64_t archive = static_cast<std::uint64_t>(folders->array_val[1].IntOr("id", 0));
    const BookmarkResult added =
        window->AddFavoriteByUrl(std::nullopt, "Docs", "https://docs.test/");
    ASSERT_TRUE(added.ok());
    const std::uint64_t bookmark = added.id;
    send("{\"type\":\"bookmarks:move\",\"id\":" + std::to_string(bookmark) +
         ",\"folder_id\":" + std::to_string(work) + "}");

    send("{\"type\":\"select-folder\",\"id\":" + std::to_string(work) + "}");
    const std::optional<Value> selected = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(selected.has_value());
    EXPECT_EQ(selected->IntOr("selected_folder", 0), static_cast<std::int64_t>(work));

    send("{\"type\":\"bookmarks:move\",\"id\":" + std::to_string(bookmark) +
         ",\"folder_id\":" + std::to_string(archive) + "}");
    ASSERT_NE(window->bookmarks().FindBookmark(bookmark), nullptr);
    EXPECT_EQ(window->bookmarks().FindFolder(archive)->bookmark_ids,
              (std::vector<std::uint64_t>{bookmark}));
    send("{\"type\":\"favorite:toggle-global\",\"id\":" + std::to_string(bookmark) + "}");
    EXPECT_TRUE(window->bookmarks().state().global_favorite_ids.empty());
    send("{\"type\":\"favorite:toggle-global\",\"id\":" + std::to_string(bookmark) + "}");
    send("{\"type\":\"favorite:toggle-space\",\"id\":" + std::to_string(bookmark) + "}");
    EXPECT_EQ(window->bookmarks().state().global_favorite_ids,
              (std::vector<std::uint64_t>{bookmark}));
    EXPECT_EQ(window->bookmarks().state().space_favorite_ids.at(window->active_space_id().value),
              (std::vector<std::uint64_t>{bookmark}));

    send("{\"type\":\"folder:delete\",\"id\":" + std::to_string(archive) + ",\"mode\":\"move\"}");
    EXPECT_EQ(window->bookmarks().FindFolder(archive), nullptr);
    send("{\"type\":\"bookmarks:delete\",\"id\":" + std::to_string(bookmark) + "}");
    EXPECT_EQ(window->bookmarks().FindBookmark(bookmark), nullptr);

    send(R"({"type":"folder:create","name":"Discard"})");
    const std::optional<Value> with_discard_folder = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(with_discard_folder.has_value());
    const Value* discard_folders = with_discard_folder->FindMember("folders");
    ASSERT_NE(discard_folders, nullptr);
    const std::uint64_t discard =
        static_cast<std::uint64_t>(discard_folders->array_val.back().IntOr("id", 0));
    const BookmarkResult discarded =
        window->AddFavoriteByUrl(std::nullopt, "Discard", "https://discard.test/");
    ASSERT_TRUE(discarded.ok());
    send("{\"type\":\"bookmarks:move\",\"id\":" + std::to_string(discarded.id) +
         ",\"folder_id\":" + std::to_string(discard) + "}");
    send("{\"type\":\"folder:delete\",\"id\":" + std::to_string(discard) + ",\"mode\":\"delete\"}");
    EXPECT_EQ(window->bookmarks().FindFolder(discard), nullptr);
    EXPECT_EQ(window->bookmarks().FindBookmark(discarded.id), nullptr);

    const BookmarkResult invalid_added =
        window->AddFavoriteByUrl(std::nullopt, "Old", "https://old.test/");
    ASSERT_TRUE(invalid_added.ok());
    const std::uint64_t invalid = invalid_added.id;
    const AddressBarSnapshot before_open = window->address_bar_snapshot();
    send("{\"type\":\"bookmarks:edit\",\"id\":" + std::to_string(invalid) +
         ",\"title\":\"Old\",\"url\":\"javascript:alert(1)\"}");
    ASSERT_NE(window->bookmarks().FindBookmark(invalid), nullptr);
    send("{\"type\":\"bookmarks:open\",\"id\":" + std::to_string(invalid) + "}");
    const std::optional<Value> with_error = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(with_error.has_value());
    ASSERT_NE(with_error->FindMember("page_status"), nullptr);
    EXPECT_EQ(with_error->FindMember("page_status")->StringOr("kind", ""), "error");
    EXPECT_EQ(window->address_bar_snapshot().edit_text, before_open.edit_text);
    EXPECT_EQ(window->address_bar_snapshot().mode, before_open.mode);
    send(R"({"type":"import","source_id":"unknown"})");
    ASSERT_NE(window->bookmarks().FindBookmark(invalid), nullptr);
    const Bookmark* unchanged_invalid = window->bookmarks().FindBookmark(invalid);
    ASSERT_NE(unchanged_invalid, nullptr);
    EXPECT_EQ(unchanged_invalid->url, "javascript:alert(1)");
    const std::optional<Value> rejected_import = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(rejected_import.has_value());
    EXPECT_TRUE(rejected_import->FindMember("page_status")->IsNull());
}

TEST(BrowserWindowPagesTest, OpeningABookmarkInANewTabStartsTheTabOnItsAddress) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const BookmarkResult added =
        window->AddFavoriteByUrl(std::nullopt, "Docs", "https://docs.test/");
    ASSERT_TRUE(added.ok());
    const std::size_t tabs_before = window->spaces()[0].tab_count();
    const std::size_t attaches_before = window->AttachCountForTest();

    window->OnLocalPageMessage(LocalPageKind::kBookmarks,
                               *json::Parse("{\"type\":\"bookmarks:open-new-tab\",\"id\":" +
                                            std::to_string(added.id) + "}"));

    EXPECT_EQ(window->AttachCountForTest() - attaches_before, 1U);
    ASSERT_EQ(window->spaces()[0].tab_count(), tabs_before + 1);
    EXPECT_EQ(window->TabStartupUrlForTest(window->active_tab_id()), "https://docs.test/");
}

TEST(BrowserWindowPagesTest, ANewTabFromAllTabsInAnotherSpaceTakesOneAttach) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->active_space_index(), 1U);
    const std::size_t attaches_before = window->AttachCountForTest();

    window->OnLocalPageMessage(LocalPageKind::kTabOverview,
                               *json::Parse(R"({"type":"new_tab","space":0})"));

    EXPECT_EQ(window->AttachCountForTest() - attaches_before, 1U);
    EXPECT_EQ(window->active_space_index(), 0U);
}

TEST(BrowserWindowPagesTest, ANewTabFromAllTabsInTheShownSpaceTakesOneViewSwap) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ToggleInternalPageForSwapTest(LocalPageKind::kTabOverview);
    const std::size_t swaps_before = window->ViewSwapCountForTest();

    window->OnLocalPageMessage(LocalPageKind::kTabOverview,
                               *json::Parse(R"({"type":"new_tab","space":0})"));

    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 1U);
}

TEST(BrowserWindowPagesTest, BookmarkPageClearsTransientFeedbackAndKeepsRetryableSaveFailures) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const auto send = [&window](std::string_view text) {
        const std::optional<Value> message = json::Parse(text);
        ASSERT_TRUE(message.has_value()) << text;
        window->OnLocalPageMessage(LocalPageKind::kBookmarks, *message);
    };
    const BookmarkResult invalid =
        window->AddFavoriteByUrl(std::nullopt, "Old", "https://old.test/");
    ASSERT_TRUE(invalid.ok());
    send("{\"type\":\"bookmarks:edit\",\"id\":" + std::to_string(invalid.id) +
         ",\"title\":\"Old\",\"url\":\"javascript:alert(1)\"}");
    send("{\"type\":\"bookmarks:open\",\"id\":" + std::to_string(invalid.id) + "}");
    ASSERT_FALSE(json::Parse(window->BookmarksStateJson())->FindMember("page_status")->IsNull());
    send(R"({"type":"select-folder","id":"all"})");
    EXPECT_TRUE(json::Parse(window->BookmarksStateJson())->FindMember("page_status")->IsNull());

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "island_bookmarks_page_retry" / "bookmarks.json";
    std::error_code error;
    std::filesystem::remove_all(path.parent_path(), error);
    std::filesystem::create_directories(path.parent_path(), error);
    BookmarkStore library(path);
    static_cast<void>(library.Load());
    std::filesystem::create_directories(std::filesystem::path(path.string() + ".tmp"), error);
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    send(R"({"type":"folder:create","name":"Cannot save"})");
    const std::optional<Value> failed = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(failed.has_value());
    EXPECT_TRUE(failed->FindMember("status")->BoolOr("retry", false));
    EXPECT_TRUE(failed->FindMember("page_status")->IsNull());
    EXPECT_TRUE(window->bookmarks().state().folders.empty());
    std::filesystem::remove_all(std::filesystem::path(path.string() + ".tmp"), error);
    send(R"({"type":"retry"})");
    const std::optional<Value> retried = json::Parse(window->BookmarksStateJson());
    ASSERT_TRUE(retried.has_value());
    EXPECT_TRUE(retried->FindMember("status")->IsNull());
    ASSERT_EQ(window->bookmarks().state().folders.size(), 1U);
    EXPECT_EQ(window->bookmarks().state().folders[0].name, "Cannot save");
    std::filesystem::remove_all(path.parent_path(), error);
}

TEST(BrowserWindowPagesTest, KeymapEditsTakeEffectAndShortcutsRunActions) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_EQ(window->keymap(), Keymap::Defaults());
    ASSERT_TRUE(window->SetKeyBinding(KeyAction::kNewTab, ParseKeyBinding("Mod+Shift+Y")));
    EXPECT_EQ(window->keymap().ActionFor(*ParseKeyBinding("Mod+Shift+Y")), KeyAction::kNewTab);
    ASSERT_TRUE(window->SetKeyBinding(KeyAction::kCloseTab, std::nullopt));
    EXPECT_FALSE(window->keymap().Binding(KeyAction::kCloseTab).has_value());
    ASSERT_TRUE(window->ResetKeyBinding(KeyAction::kNewTab));
    EXPECT_EQ(window->keymap().Binding(KeyAction::kNewTab), ParseKeyBinding("Mod+T"));
    window->ResetKeymap();
    EXPECT_EQ(window->keymap(), Keymap::Defaults());

    window->RunKeyAction(KeyAction::kNewTab);
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 2U);
    window->RunKeyAction(KeyAction::kTogglePinTab);
    EXPECT_EQ(SpaceAt(*window, 0).pinned_count(), 1U);
    window->RunKeyAction(KeyAction::kNewSpace);
    EXPECT_EQ(window->space_count(), 2U);
    // Page toggles are no-ops without chrome, never crashes.
    window->RunKeyAction(KeyAction::kSettings);
    window->RunKeyAction(KeyAction::kTabOverview);
    EXPECT_FALSE(window->internal_page().has_value());
}

TEST(BrowserWindowPagesTest, SettingsStateListsShortcutsSourcesAndConflicts) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->SetKeyBinding(KeyAction::kSettings, ParseKeyBinding("Mod+T")));
    const auto state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* settings = state->FindMember("settings");
    ASSERT_NE(settings, nullptr);
    EXPECT_EQ(settings->StringOr("theme_pref", ""), "system");
    const Value* shortcuts = settings->FindMember("shortcuts");
    ASSERT_EQ(shortcuts->array_val.size(), kKeyActionCount);
    int conflicts = 0;
    for (const Value& row : shortcuts->array_val) {
        if (row.BoolOr("conflict", false)) ++conflicts;
        if (row.StringOr("id", "") == "settings") {
            EXPECT_EQ(row.StringOr("binding", ""), "Mod+T");
            EXPECT_EQ(row.StringOr("default_binding", ""), "Mod+,");
        }
    }
    EXPECT_EQ(conflicts, 2);  // new_tab and settings
    const Value* sources = settings->FindMember("import")->FindMember("sources");
    bool has_arc = false;
    for (const Value& source : sources->array_val) {
        if (source.StringOr("id", "") == "arc") has_arc = true;
    }
    EXPECT_TRUE(has_arc);
    EXPECT_FALSE(settings->FindMember("endpoint")->BoolOr("running", true));
    EXPECT_NE(state->FindMember("theme"), nullptr);
}

TEST(BrowserWindowPagesTest, SettingsStateCarriesTheVersionAndTheBaseLook) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const auto state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* settings = state->FindMember("settings");
    ASSERT_NE(settings, nullptr);
    // The sidebar footer and the About list show the same version string.
    std::string about_version;
    for (const Value& row : settings->FindMember("about")->FindMember("rows")->array_val) {
        if (row.array_val[0].string_val == "Version") about_version = row.array_val[1].string_val;
    }
    EXPECT_FALSE(about_version.empty());
    EXPECT_EQ(settings->StringOr("version", ""), about_version);
    // Native is the default base; Settings uses it to hide the space-color rows.
    EXPECT_EQ(settings->FindMember("appearance")->StringOr("base_look", ""), "native");
}

TEST(BrowserWindowPagesTest, ALookKeepsTheChosenAppIconAndResetBringsAutomaticBack) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const auto chosen = [&window] {
        const auto state = json::Parse(window->SettingsStateJson());
        return std::string(
            state->FindMember("settings")->FindMember("appearance")->StringOr("app_icon", ""));
    };
    EXPECT_EQ(chosen(), "auto");
    window->ApplyAppearanceForDev("app_icon", "ink");
    EXPECT_EQ(chosen(), "ink");
    window->ApplyAppearanceForDev("look", "arc");
    EXPECT_EQ(chosen(), "ink");
    window->ApplyAppearanceForDev("reset", "");
    EXPECT_EQ(chosen(), "auto");
}

TEST(BrowserWindowPagesTest, NativeLightThemeJsonExposesPageTokens) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->HandleSettingsMessageForTest(*json::Parse(R"({"type":"set_look","look":"native"})"));
    window->HandleSettingsMessageForTest(*json::Parse(R"({"type":"set_theme","value":"light"})"));

    const std::optional<Value> state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* theme = state->FindMember("theme");
    ASSERT_NE(theme, nullptr);
    const std::pair<std::string_view, std::string_view> expected[] = {
        {"bg", "#f6f6f8"},
        {"surface", "#ffffff"},
        {"surface_2", "#f6f6f8"},
        {"fill", "#e8e8ed"},
        {"text", "#1d1d1f"},
        {"text_2", "#636366"},
        {"text_3", "#8e8e93"},
        {"border", "#e5e5ea"},
        {"border_2", "#d2d2d7"},
        {"accent", "#0a64d8"},
        {"selection", "#0a64d8"},
        {"accent_soft", "#dfe9f8"},
        {"accent_text", "#0a4fa8"},
        {"warn_bg", "#fff8e6"},
        {"warn_border", "#f5d38a"},
        {"warn_text", "#6a4a00"},
        {"success", "#248a3d"},
        {"danger", "#d70015"},
        {"segment_selected", "#e3e3e8"},
        {"canvas", "#f6f6f8"},
    };
    for (const auto& [key, value] : expected) {
        EXPECT_EQ(theme->StringOr(key, ""), value) << key;
    }
    EXPECT_EQ(theme->StringOr("look", ""), "native");
    EXPECT_EQ(theme->StringOr("font", ""),
              "ui-sans-serif, -apple-system, BlinkMacSystemFont, \"Segoe UI\", sans-serif");
    EXPECT_FALSE(theme->BoolOr("dark", true));
    const Value* branch = theme->FindMember("branch");
    ASSERT_NE(branch, nullptr);
    ASSERT_TRUE(branch->IsArray());
    ASSERT_EQ(branch->array_val.size(), 4U);
    const std::string_view expected_branches[] = {"#0a64d8", "#8e44ad", "#c25400", "#1f8a70"};
    for (std::size_t i = 0; i < branch->array_val.size(); ++i) {
        ASSERT_TRUE(branch->array_val[i].IsString());
        EXPECT_EQ(branch->array_val[i].string_val, expected_branches[i]);
    }
}

TEST(BrowserWindowPagesTest, SelectedSegmentThemeTokenIsNeutralForEveryLook) {
    CefRefPtr<BrowserWindow> window = MakeWindow();

    std::optional<Value> state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->FindMember("theme")->StringOr("segment_selected", ""), "#e3e3e8");

    window->HandleSettingsMessageForTest(*json::Parse(R"({"type":"set_look","look":"arc"})"));
    state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* theme = state->FindMember("theme");
    ASSERT_NE(theme, nullptr);
    EXPECT_EQ(theme->StringOr("segment_selected", ""), "#e3e3e8");

    window->HandleSettingsMessageForTest(*json::Parse(R"({"type":"set_look","look":"graphite"})"));
    state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->FindMember("theme")->StringOr("segment_selected", ""), "#e3e3e8");
}

TEST(BrowserWindowPagesTest, SettingsMessagesUpdateTheWindow) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->HandleSettingsMessageForTest(Value::MakeObject()
                                             .Set("type", Value::String("set_theme"))
                                             .Set("value", Value::String("dark")));
    EXPECT_EQ(window->theme_preference(), ThemePreference::kDark);
    window->HandleSettingsMessageForTest(Value::MakeObject()
                                             .Set("type", Value::String("set_binding"))
                                             .Set("action", Value::String("new_tab"))
                                             .Set("binding", Value::String("Mod+Alt+T")));
    EXPECT_EQ(window->keymap().Binding(KeyAction::kNewTab), ParseKeyBinding("Mod+Alt+T"));
    // An invalid binding leaves the shortcut alone and surfaces a notice.
    window->HandleSettingsMessageForTest(Value::MakeObject()
                                             .Set("type", Value::String("set_binding"))
                                             .Set("action", Value::String("new_tab"))
                                             .Set("binding", Value::String("T")));
    EXPECT_EQ(window->keymap().Binding(KeyAction::kNewTab), ParseKeyBinding("Mod+Alt+T"));
    EXPECT_NE(
        json::Parse(window->SettingsStateJson())->FindMember("settings")->StringOr("message", ""),
        "");
    window->HandleSettingsMessageForTest(
        Value::MakeObject().Set("type", Value::String("reset_shortcuts")));
    EXPECT_EQ(window->keymap(), Keymap::Defaults());
}

TEST(BrowserWindowPagesTest, ContentSlotSettingsMessagesAreDeadAndCannotChangePreferences) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->OnLocalPageMessage(LocalPageKind::kSettings,
                               Value::MakeObject()
                                   .Set("type", Value::String("set_theme"))
                                   .Set("value", Value::String("dark")));
    EXPECT_EQ(window->theme_preference(), ThemePreference::kSystem);
}

TEST(BrowserWindowPagesTest, RecordReplaceAndResetShortcutMessages) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->HandleSettingsMessageForTest(
        *json::Parse(R"({"type":"record_shortcut","action":"new_tab",)"
                     R"("binding":"Mod+B"})"));
    EXPECT_EQ(window->keymap(), Keymap::Defaults());
    auto state = json::Parse(window->SettingsStateJson());
    const Value* pending = state->FindMember("settings")->FindMember("shortcut_conflict");
    ASSERT_NE(pending, nullptr);
    EXPECT_EQ(pending->StringOr("conflict", ""), "Toggle sidebar");
    EXPECT_EQ(pending->StringOr("action", ""), "new_tab");
    EXPECT_EQ(pending->StringOr("binding", ""), "Mod+B");

    // A free chord binds at once and clears any pending conflict.
    window->HandleSettingsMessageForTest(
        *json::Parse(R"({"type":"record_shortcut","action":"new_tab",)"
                     R"("binding":"Mod+Shift+Y"})"));
    EXPECT_EQ(window->keymap().Binding(KeyAction::kNewTab), ParseKeyBinding("Mod+Shift+Y"));
    state = json::Parse(window->SettingsStateJson());
    EXPECT_EQ(state->FindMember("settings")->FindMember("shortcut_conflict"), nullptr);

    window->HandleSettingsMessageForTest(
        *json::Parse(R"({"type":"replace_shortcut","action":"new_tab",)"
                     R"("binding":"Mod+B"})"));
    EXPECT_EQ(window->keymap().Binding(KeyAction::kNewTab), ParseKeyBinding("Mod+B"));
    EXPECT_FALSE(window->keymap().Binding(KeyAction::kToggleSidebar).has_value());
    EXPECT_TRUE(window->keymap().Conflicts().empty());

    window->HandleSettingsMessageForTest(*json::Parse(R"({"type":"reset_shortcuts"})"));
    EXPECT_EQ(window->keymap(), Keymap::Defaults());
}

TEST(BrowserWindowPagesTest, CmdBOnAHiddenSidebarBringsItBackWithoutChangingItsWidth) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->RunKeyAction(KeyAction::kHideSidebar);
    EXPECT_EQ(window->chrome_snapshot().rail_bounds.width, 0);

    window->RunKeyAction(KeyAction::kToggleSidebar);
    EXPECT_GT(window->chrome_snapshot().rail_bounds.width, kCollapsedRailWidthDip);
}

TEST(BrowserWindowPagesTest, CmdBShowsTheSidebarTheNativeStartPageHides) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetStartSurfaceForTest(true);
    window->RunKeyAction(KeyAction::kToggleSidebar);
    EXPECT_GT(window->chrome_snapshot().rail_bounds.width, 0);
}

TEST(BrowserWindowPagesTest, SettingsPrivacyMessagesUpdateNativeBlockerPolicy) {
    CefRefPtr<BrowserWindow> window = BrowserWindow::CreateHeadlessForTest("");
    window->HandleSettingsMessageForTest(
        *json::Parse(R"({"type":"set_content_blocker_pref","key":"ads","value":false})"));
    window->HandleSettingsMessageForTest(
        *json::Parse(R"({"type":"add_content_blocker_site","site":" HTTPS://Example.COM/path "})"));

    std::optional<Value> state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* privacy = state->FindMember("settings")->FindMember("privacy");
    ASSERT_NE(privacy, nullptr);
    ASSERT_TRUE(privacy->FindMember("block_ads")->IsBool());
    ASSERT_TRUE(privacy->FindMember("block_trackers")->IsBool());
    EXPECT_FALSE(privacy->FindMember("block_ads")->bool_val);
    EXPECT_TRUE(privacy->FindMember("block_trackers")->bool_val);
    ASSERT_EQ(privacy->FindMember("allowlist")->array_val.size(), 1U);
    EXPECT_EQ(privacy->FindMember("allowlist")->array_val[0].string_val, "example.com");

    window->HandleSettingsMessageForTest(
        *json::Parse(R"({"type":"remove_content_blocker_site","site":"example.com"})"));
    state = json::Parse(window->SettingsStateJson());
    privacy = state->FindMember("settings")->FindMember("privacy");
    EXPECT_TRUE(privacy->FindMember("allowlist")->array_val.empty());
}

TEST(BrowserWindowPagesTest, ProjectQuestionsShareOnlyCurrentCheckedSources) {
    auto window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    ASSERT_TRUE(window->OpenNewTab("https://b.test/"));
    const auto& space = SpaceAt(*window, 0);
    const auto space_id = std::to_string(space.id().value);
    const auto tab = std::to_string(space.tabs()[1].id().value);
    auto save = Value::MakeObject()
                    .Set("type", Value::String("workspace"))
                    .Set("action", Value::String("save"))
                    .Set("space_id", Value::String(space_id))
                    .Set("name", Value::String("Test"))
                    .Set("project", Value::Bool(true))
                    .Set("notes", Value::String("private"))
                    .Set("members", Value::MakeArray().Push(Value::String(tab)));
    window->OnLocalPageMessage(LocalPageKind::kTabOverview, save);
    const auto ask = [&](std::string id, std::string url) {
        auto source =
            Value::MakeObject().Set("id", Value::String(id)).Set("url", Value::String(url));
        auto message = Value::MakeObject()
                           .Set("type", Value::String("ask_project"))
                           .Set("space_id", Value::String(space_id))
                           .Set("original", Value::String("Test"))
                           .Set("question", Value::String("Summarize"))
                           .Set("sources", Value::MakeArray().Push(source));
        window->OnLocalPageMessage(LocalPageKind::kTabOverview, message);
    };
    ask(tab, "https://stale.test/");
    ask(std::to_string(space.tabs()[2].id().value), "https://b.test/");
    EXPECT_TRUE(window->agent_queue().tasks().empty());
    ask(tab, "https://a.test/");
    ASSERT_EQ(window->agent_queue().tasks().size(), 1U);
    const auto& context = window->agent_queue().tasks().front().context;
    EXPECT_NE(context.find("https://a.test/"), std::string::npos);
    EXPECT_EQ(context.find("b.test"), std::string::npos);
    EXPECT_EQ(context.find("private"), std::string::npos);
    const auto overview = json::Parse(window->TabOverviewStateJson());
    const auto& tasks = overview->FindMember("overview")->FindMember("tasks")->array_val;
    ASSERT_EQ(tasks.size(), 1U);
    EXPECT_EQ(tasks.front().StringOr("project", ""), "Test");
    EXPECT_EQ(tasks.front().StringOr("space_id", ""), space_id);
    window->OnLocalPageMessage(
        LocalPageKind::kTabOverview,
        *json::Parse(R"({"type":"project_task","action":"stop","id":"stale"})"));
    ASSERT_NE(window->agent_queue().current(), nullptr);
}

TEST(BrowserWindowPagesTest, ExpandedConversationStaysWhileTheAgentOpensPages) {
    auto window = MakeWindow();
    window->SetFullAgent(true);
    ASSERT_TRUE(window->OpenAgentTab("https://a.test/"));
    EXPECT_TRUE(window->full_agent());
}

TEST(BrowserWindowPagesTest, ThePersonsNavigationEndsTheExpandedConversation) {
    auto window = MakeWindow();
    window->SetSettingsPageUrlForTest("data:text/html,settings-document");
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    const auto expanded_then = [&window](const std::function<void()>& act) {
        window->SetFullAgent(true);
        act();
        return !window->full_agent();
    };
    EXPECT_TRUE(expanded_then([&] { window->SelectTab(1); })) << "the current tab";
    EXPECT_TRUE(expanded_then([&] { window->SelectTab(0); })) << "another tab";
    EXPECT_TRUE(expanded_then([&] { window->SelectSpace(0); })) << "the current space";
    EXPECT_TRUE(expanded_then([&] { ASSERT_TRUE(window->OpenNewTab("https://b.test/")); }));
    window->OpenSettings();
    EXPECT_TRUE(expanded_then([&] { window->OpenSettings(); })) << "Settings already open";
    window->OpenBookmarksPage();
    EXPECT_TRUE(expanded_then([&] { window->OpenBookmarksPage(); })) << "Bookmarks already open";
}

TEST(BrowserWindowPagesTest, KeyboardAndCommandNavigationEndTheExpandedConversation) {
    auto window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    for (const BrowserCommand command :
         {BrowserCommand::kNewTab, BrowserCommand::kNextTab, BrowserCommand::kPreviousTab,
          BrowserCommand::kReopenClosedTab, BrowserCommand::kNewSpace, BrowserCommand::kReload,
          BrowserCommand::kBack, BrowserCommand::kForward, BrowserCommand::kReloadIgnoringCache,
          BrowserCommand::kFindInPage, BrowserCommand::kFindNext, BrowserCommand::kFindPrevious,
          BrowserCommand::kToggleReaderMode}) {
        window->SetFullAgent(true);
        window->ExecuteCommand(command);
        EXPECT_FALSE(window->full_agent()) << static_cast<int>(command);
        if (command == BrowserCommand::kNextTab) window->ExecuteCommand(BrowserCommand::kCloseTab);
    }
}

TEST(BrowserWindowPagesTest, APaletteBookmarkEndsTheExpandedConversation) {
    auto window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    window->SetFullAgent(true);
    PaletteBookmarkEntry bookmark;
    bookmark.url = "https://b.test/";
    window->OpenPaletteBookmarkForTest(bookmark);
    EXPECT_FALSE(window->full_agent());
}

TEST(BrowserWindowPagesTest, TheAgentsOwnMovesKeepTheConversationExpanded) {
    auto window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    ASSERT_TRUE(window->CreateSpace("Other", /*opened_by_agent=*/false));
    WindowAgentHost host(*window);
    window->SetFullAgent(true);
    EXPECT_TRUE(host.SwitchSpace(0).ok);
    EXPECT_TRUE(host.OpenTab("https://b.test/").ok);
    EXPECT_TRUE(host.ActivateTab(0).ok);
    EXPECT_TRUE(host.NewSpace("Third").ok);
    EXPECT_TRUE(window->full_agent());
    window->SelectSpace(0);
    EXPECT_FALSE(window->full_agent());
}

TEST(BrowserWindowPagesTest, OverviewGroupsFollowTabIdentityAndReleaseMovedTabs) {
    auto window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    const auto& space = SpaceAt(*window, 0);
    const TabId tab = space.tabs()[1].id();
    const auto change =
        Value::MakeObject()
            .Set("type", Value::String("workspace"))
            .Set("action", Value::String("save"))
            .Set("space_id", Value::String(std::to_string(space.id().value)))
            .Set("name", Value::String("Test"))
            .Set("members", Value::MakeArray().Push(Value::String(std::to_string(tab.value))));
    window->OnLocalPageMessage(LocalPageKind::kTabOverview, change);
    ASSERT_NE(space.workspace().ForTab(tab), nullptr);
    ASSERT_TRUE(window->MoveTabWithinSpace(0, 1, 0));
    EXPECT_EQ(space.workspace().ForTab(space.tabs()[0].id())->name, "Test");
    const auto saved = window->BuildSessionState();
    auto next = MakeWindow();
    ASSERT_TRUE(next->RestoreSessionStateForTest(saved));
    ASSERT_NE(SpaceAt(*next, 0).workspace().ForTab(tab), nullptr);
    ASSERT_TRUE(next->CreateSpace("Other"));
    ASSERT_TRUE(next->MoveTabToSpace(0, 0, 1));
    EXPECT_EQ(SpaceAt(*next, 0).workspace().ForTab(tab), nullptr);
    EXPECT_EQ(SpaceAt(*next, 1).workspace().ForTab(tab), nullptr);
}

TEST(BrowserWindowPagesTest, OverviewOperationsWorkAcrossSpaces) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    ASSERT_TRUE(window->OpenNewTab("https://b.test/"));
    ASSERT_TRUE(window->CreateSpace("Research"));
    ASSERT_TRUE(window->OpenNewTab("https://r.test/"));
    ASSERT_TRUE(window->SelectSpaceIndex(0));
    ASSERT_EQ(SpaceAt(*window, 0).tab_count(), 3U);

    // Pin the last tab of space 0: it joins the pinned tray at the front.
    ASSERT_TRUE(window->SetTabPinnedAt(0, 2, true));
    EXPECT_EQ(SpaceAt(*window, 0).tabs()[0].startup_url(), "https://b.test/");
    // A regular tab cannot be dragged into the pinned tray.
    ASSERT_TRUE(window->MoveTabWithinSpace(0, 2, 0));
    EXPECT_EQ(SpaceAt(*window, 0).tabs()[0].startup_url(), "https://b.test/");
    EXPECT_EQ(SpaceAt(*window, 0).tabs()[1].startup_url(), "https://a.test/");

    // Close a tab in the inactive space without switching to it.
    ASSERT_TRUE(window->CloseTabAt(1, 0));
    EXPECT_EQ(window->active_space_index(), 0U);
    EXPECT_EQ(SpaceAt(*window, 1).tab_count(), 1U);

    // Moving reopens the URL in the target space and keeps the pin.
    ASSERT_TRUE(window->MoveTabToSpace(0, 0, 1));
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 2U);
    ASSERT_EQ(SpaceAt(*window, 1).tab_count(), 2U);
    EXPECT_EQ(SpaceAt(*window, 1).tabs()[0].startup_url(), "https://b.test/");
    EXPECT_TRUE(SpaceAt(*window, 1).tabs()[0].pinned());
    EXPECT_FALSE(window->MoveTabToSpace(0, 0, 0));
    EXPECT_FALSE(window->CloseTabAt(9, 0));

    // The overview state mirrors the model.
    const auto overview = json::Parse(window->TabOverviewStateJson());
    ASSERT_TRUE(overview.has_value());
    const Value& spaces = *overview->FindMember("overview")->FindMember("spaces");
    ASSERT_EQ(spaces.array_val.size(), 2U);
    EXPECT_EQ(spaces.array_val[1].StringOr("name", ""), "Research");
    EXPECT_EQ(spaces.array_val[1].FindMember("tabs")->array_val.size(), 2U);
    EXPECT_TRUE(spaces.array_val[0].BoolOr("active", false));

    // Activating from the overview switches space and tab.
    ASSERT_TRUE(window->ActivateTabAt(1, 1));
    EXPECT_EQ(window->active_space_index(), 1U);
    EXPECT_EQ(SpaceAt(*window, 1).active_tab_index(), 1U);
}

TEST(BrowserWindowPagesTest, ArcSpacesImportAsPinnedSpaces) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::size_t tabs = 0;
    const std::size_t added = window->AddImportedSpaces(
        {{.name = "Work",
          .color_argb = 0xFF3366FFU,
          .pinned_tabs = {{"Linear", "https://linear.app/"}, {"Bad", "javascript:alert(1)"}}},
         {.name = "Empty", .color_argb = std::nullopt, .pinned_tabs = {}}},
        &tabs);
    EXPECT_EQ(added, 1U);
    EXPECT_EQ(tabs, 1U);
    ASSERT_EQ(window->space_count(), 2U);
    const Space& work = SpaceAt(*window, 1);
    EXPECT_EQ(work.name(), "Work");
    EXPECT_EQ(work.color().argb, 0xFF3366FFU);
    ASSERT_EQ(work.tab_count(), 1U);
    EXPECT_TRUE(work.tabs()[0].pinned());
    EXPECT_EQ(window->active_space_index(), 0U);  // importing never steals focus
    EXPECT_EQ(window->ImportFromBrowser("netscape"), "Unknown import source.");
}

TEST(BrowserWindowPagesTest, ArcFileImportMergesAndPreservesRenamedSpaces) {
    const island::testing::ScopedDataHome home;
    const auto window = MakeWindow();
    const auto fixture = std::filesystem::path(ISLAND_ARC_FIXTURE_DIR) / "synthetic-folders.json";
    window->SetArcFileChooserForTest([fixture] { return std::optional(fixture); });
    window->HandleSettingsMessageForTest(
        json::Value::MakeObject().Set("type", json::Value::String("import_arc_file")));
    ASSERT_GT(window->space_count(), 1U);
    const auto first = window->BuildSessionState();
    const auto bookmark_count = window->bookmarks().state().bookmarks.size();
    const auto favorite_count = window->bookmarks().state().global_favorite_ids.size();
    ASSERT_GT(bookmark_count, 0U);
    ASSERT_GT(favorite_count, 0U);
    ASSERT_TRUE(window->RenameSpace(1, "My Work"));
    window->HandleSettingsMessageForTest(
        json::Value::MakeObject().Set("type", json::Value::String("import_arc_file")));
    EXPECT_EQ(window->space_count(), first.spaces.size());
    EXPECT_EQ(window->spaces()[1].name(), "My Work");
    EXPECT_EQ(window->spaces()[1].tab_count(), first.spaces[1].tabs.size());
    EXPECT_EQ(window->bookmarks().state().bookmarks.size(), bookmark_count);
    EXPECT_EQ(window->bookmarks().state().global_favorite_ids.size(), favorite_count);
    const auto state = json::Parser(window->SettingsStateJson()).Parse();
    ASSERT_TRUE(state);
    const auto* settings = state->FindMember("settings");
    ASSERT_NE(settings, nullptr);
    const auto* imports = settings->FindMember("import");
    ASSERT_NE(imports, nullptr);
    EXPECT_NE(imports->StringOr("status", "").find("already there were skipped"),
              std::string::npos);
    EXPECT_TRUE(settings->StringOr("message", "").empty());
}

TEST(BrowserWindowPagesTest, ArcImportDisabledWhileRestorePending) {
    const island::testing::ScopedDataHome home;
    std::filesystem::create_directories(SessionStore::DefaultSessionFilePath().parent_path() /
                                        "restore-pending");
    const auto window = MakeWindow();
    window->SetArcFileChooserForTest([] {
        ADD_FAILURE() << "Import must wait for the pending restore";
        return std::optional<std::filesystem::path>{};
    });
    window->HandleSettingsMessageForTest(
        json::Value::MakeObject().Set("type", json::Value::String("import_arc_file")));
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_NE(window->SettingsStateJson().find("Finish restoring"), std::string::npos);
}

TEST(BrowserWindowPagesTest, BackupSetsDateAndRestoreDefaultsToCurrentAgentSettings) {
    const island::testing::ScopedDataHome home;
    const auto session_path = SessionStore::DefaultSessionFilePath();
    const auto data = session_path.parent_path();
    const auto file = home.home() / "roundtrip.islandbackup";
    PrefsState source;
    source.agent_command = "backup agent";
    source.agent_trusted_sites = {"backup.test"};
    ASSERT_EQ(PrefsStore::Save(data / "prefs.json", source), PrefsError::kNone);
    auto window = BrowserWindow::CreatePersistingForTest("data:text/html,Island", session_path);
    ASSERT_TRUE(window->RenameSpace(0, "Work"));
    window->SetBackupPathChooserForTest([file] { return std::optional(file); });
    window->HandleSettingsMessageForTest(
        json::Value::MakeObject().Set("type", json::Value::String("backup_now")));
    ASSERT_TRUE(std::filesystem::exists(file));
    EXPECT_TRUE(PrefsStore::Load(data / "prefs.json").state.last_backup_at.has_value());

    source.agent_command = "current agent";
    source.agent_trusted_sites = {"current.test"};
    ASSERT_EQ(PrefsStore::Save(data / "prefs.json", source), PrefsError::kNone);
    ASSERT_TRUE(window->RenameSpace(0, "Scratch"));
    window->SetRestorePathChooserForTest([file] { return std::optional(file); });
    window->HandleSettingsMessageForTest(
        json::Value::MakeObject().Set("type", json::Value::String("restore_choose")));
    EXPECT_NE(window->SettingsStateJson().find("backup agent"), std::string::npos);
    EXPECT_NE(window->SettingsStateJson().find("backup.test"), std::string::npos);
    window->HandleSettingsMessageForTest(
        json::Value::MakeObject().Set("type", json::Value::String("restore_confirm")));
    ASSERT_TRUE(RestorePending(data));
    EXPECT_EQ(window->spaces()[0].name(), "Scratch");
    window = nullptr;
    ASSERT_TRUE(ApplyPendingRestore(data, "test"));
    const auto restored = PrefsStore::Load(data / "prefs.json").state;
    EXPECT_EQ(restored.agent_command, "current agent");
    EXPECT_EQ(restored.agent_trusted_sites, (std::vector<std::string>{"current.test"}));
    const auto session = SessionStore::Load(session_path);
    ASSERT_EQ(session.error, SessionError::kNone);
    ASSERT_EQ(session.state.spaces.size(), 1U);
    EXPECT_EQ(session.state.spaces[0].name, "Work");
}

TEST(BrowserWindowPagesTest, PrivacyListsSpacesForWebDataReset) {
    const auto window = MakeWindow();
    ASSERT_TRUE(window->RenameSpace(0, "Home"));
    ASSERT_TRUE(window->CreateSpace("Work"));
    const auto parsed = json::Parser(window->SettingsStateJson()).Parse();
    ASSERT_TRUE(parsed);
    auto* settings = parsed->FindMember("settings");
    ASSERT_NE(settings, nullptr);
    auto* spaces = settings->FindMember("web_data");
    ASSERT_NE(spaces, nullptr);
    ASSERT_EQ(spaces->array_val.size(), 2U);
    EXPECT_EQ(spaces->array_val[0].StringOr("name", ""), "Home");
    EXPECT_EQ(spaces->array_val[1].StringOr("name", ""), "Work");
}

TEST(BrowserWindowPagesTest, ChromeImportReportsUnreadableProfileAfterPartialSuccess) {
#if defined(_WIN32)
    GTEST_SKIP() << "This fixture changes HOME, which Windows import does not use.";
#else
    const island::testing::ScopedDataHome scoped_home;
    const std::filesystem::path& home = scoped_home.home();
    const std::filesystem::path user_data =
        (home / ChromeBookmarksPath()).parent_path().parent_path();
    WriteFile(
        user_data / "Default/Bookmarks",
        R"({"roots":{"bookmark_bar":{"children":[{"type":"url","url":"https://good.test/"}]}}})");
    WriteFile(user_data / "Profile 1/Bookmarks", "not a Bookmarks file");

    CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_EQ(window->ImportFromBrowser("chrome"),
              "Imported 1 bookmarks from Google Chrome. Find them in the command palette. "
              "1 Chrome profile could not be read.");
#endif
}

// Answers updater requests from canned bodies keyed by a URL substring.
class CannedFetcher final : public update::UpdateFetcher {
  public:
    explicit CannedFetcher(std::vector<std::pair<std::string, std::string>> bodies)
        : bodies_(std::move(bodies)) {}
    void Start(update::FetchRequest request, Progress, Done done) override {
        update::FetchResult result;
        for (const auto& [needle, body] : bodies_) {
            if (request.url.find(needle) == std::string::npos) continue;
            result.ok = true;
            result.http_status = 200;
            result.size = static_cast<std::int64_t>(body.size());
            result.sha256_hex = Sha256::HexOf(body);
            if (request.destination.empty()) {
                result.body = body;
            } else {
                std::ofstream(request.destination, std::ios::binary) << body;
            }
            break;
        }
        if (!result.ok) result.http_status = 404;
        done(std::move(result));
    }
    void Cancel() override {}

  private:
    std::vector<std::pair<std::string, std::string>> bodies_;
};

Value UpdateState(const BrowserWindow& window) {
    const std::optional<Value> state = json::Parse(window.SettingsStateJson());
    const Value* settings = state.has_value() ? state->FindMember("settings") : nullptr;
    const Value* update = settings != nullptr ? settings->FindMember("update") : nullptr;
    return update != nullptr ? *update : Value::MakeObject();
}

void SendSettings(BrowserWindow& window, std::string_view json_text) {
    const std::optional<Value> message = json::Parse(json_text);
    ASSERT_TRUE(message.has_value()) << json_text;
    window.HandleSettingsMessageForTest(*message);
}

TEST(BrowserWindowPagesTest, SettingsUpdatesStateAndPreferences) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    Value update = UpdateState(*window);
    EXPECT_EQ(update.StringOr("status", ""), "idle");
    EXPECT_EQ(update.StringOr("current_version", ""), ISLAND_VERSION_STRING);
    EXPECT_TRUE(update.BoolOr("auto_check", false));
    EXPECT_FALSE(update.BoolOr("include_prereleases", true));
    // The test binary runs from a build tree, which never installs updates.
    EXPECT_FALSE(update.BoolOr("can_install", true));

    SendSettings(*window, R"({"type":"set_update_pref","key":"auto_check","value":false})");
    SendSettings(*window, R"({"type":"set_update_pref","key":"include_prereleases","value":true})");
    SendSettings(*window, R"({"type":"set_update_pref","key":"bogus","value":true})");
    SendSettings(*window, R"({"type":"set_update_pref","key":"auto_check","value":"yes"})");
    update = UpdateState(*window);
    EXPECT_FALSE(update.BoolOr("auto_check", true));
    EXPECT_TRUE(update.BoolOr("include_prereleases", false));
}

TEST(BrowserWindowPagesTest, SettingsUpdateMessagesCheckDownloadAndOpenNotes) {
    const std::filesystem::path base =
        std::filesystem::temp_directory_path() /
        ("island_window_update_" + std::to_string(update::CurrentProcessId()));
    std::error_code error;
    std::filesystem::remove_all(base, error);
    std::filesystem::create_directories(base / "island", error);

    const std::string archive = "release archive";
    const std::string name = update::ArchiveName("99.0.0", "linux64");
    const std::string url = "https://github.com/island-browser/island/releases/download/v99.0.0/";
    const std::string releases =
        R"j([{"tag_name":"nightly","draft":false,"prerelease":true,"assets":[]},)j"
        R"j({"tag_name":"v99.0.0","name":"Island 99.0.0 (unsigned)","draft":false,)j"
        R"j("prerelease":true,"html_url":"https://github.com/island-browser/island/releases/tag/v99.0.0",)j"
        R"j("assets":[{"name":")j" +
        name + R"j(","size":)j" + std::to_string(archive.size()) +
        R"j(,"browser_download_url":")j" + url + name +
        R"j("},{"name":"SHA256SUMS.txt","size":100,"browser_download_url":")j" + url +
        R"j(SHA256SUMS.txt"}]}])j";

    CefRefPtr<BrowserWindow> window = MakeWindow();
    update::Updater::Config config;
    config.current_version = ISLAND_VERSION_STRING;
    config.target = "linux64";
    config.install.support = update::InstallSupport::kSupported;
    config.install.platform = update::Platform::kLinux;
    config.install.install_root = base / "island";
    config.install.executable_name = "island_browser";
    config.install.staging_dir = base / ".island.island-update";
    window->ConfigureUpdater(
        config, std::make_unique<CannedFetcher>(std::vector<std::pair<std::string, std::string>>{
                    {"api.github.com/repos/island-browser/island/releases", releases},
                    {"SHA256SUMS.txt", Sha256::HexOf(archive) + "  " + name + "\n"},
                    {name, archive}}));

    SendSettings(*window, R"({"type":"check_updates"})");
    Value update = UpdateState(*window);
    EXPECT_EQ(update.StringOr("status", ""), "available");
    EXPECT_EQ(update.StringOr("latest_version", ""), "99.0.0");
    EXPECT_EQ(update.StringOr("release_url", ""),
              "https://github.com/island-browser/island/releases/tag/v99.0.0");
    EXPECT_TRUE(update.BoolOr("can_install", false));

    SendSettings(*window, R"({"type":"install_update"})");
    update = UpdateState(*window);
    EXPECT_EQ(update.StringOr("status", ""), "ready");
    EXPECT_TRUE(std::filesystem::exists(config.install.staging_dir / name));

    // Release notes open the updater's own URL in a new tab; the page cannot
    // supply one.
    SendSettings(*window, R"({"type":"open_release_notes","url":"https://evil.example/"})");
    ASSERT_EQ(SpaceAt(*window, 0).tab_count(), 2U);
    EXPECT_EQ(SpaceAt(*window, 0).tabs()[1].startup_url(),
              "https://github.com/island-browser/island/releases/tag/v99.0.0");
    std::filesystem::remove_all(base, error);
}

// Clears ISLAND_AGENT_COMMAND for one test and restores it afterwards.
class ScopedNoAgentEnv {
  public:
    ScopedNoAgentEnv() {
        const char* saved = std::getenv("ISLAND_AGENT_COMMAND");
        if (saved != nullptr) saved_ = saved;
        Set(nullptr);
    }
    ~ScopedNoAgentEnv() { Set(saved_ ? saved_->c_str() : nullptr); }

  private:
    static void Set(const char* value) {
#if defined(_WIN32)
        _putenv_s("ISLAND_AGENT_COMMAND", value != nullptr ? value : "");
#else
        if (value != nullptr) {
            setenv("ISLAND_AGENT_COMMAND", value, 1);
        } else {
            unsetenv("ISLAND_AGENT_COMMAND");
        }
#endif
    }
    std::optional<std::string> saved_;
};

// A directory holding fake `npx` and `opencode` executables.
std::filesystem::path FakeAgentBin() {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() /
        ("island_window_agents_" + std::to_string(update::CurrentProcessId()));
    std::filesystem::create_directories(dir);
    for (const char* name : {"npx", "opencode"}) {
        std::ofstream(dir / name) << "#!/bin/sh\n";
        std::filesystem::permissions(dir / name, std::filesystem::perms::owner_all);
    }
    return dir;
}

const Value* FindProvider(const Value& providers, std::string_view id) {
    for (const Value& provider : providers.array_val) {
        if (provider.StringOr("id", "") == id) return &provider;
    }
    return nullptr;
}

Value SettingsAgent(const BrowserWindow& window) {
    const std::optional<Value> state = json::Parse(window.SettingsStateJson());
    return *state->FindMember("settings")->FindMember("agent");
}

TEST(BrowserWindowPagesTest, SettingsListsAgentProvidersAndSwitchesThem) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSearchDirsForTest({FakeAgentBin()});

    Value agent = SettingsAgent(*window);
    EXPECT_EQ(agent.StringOr("provider", ""), "claude");
    EXPECT_FALSE(agent.BoolOr("env_override", true));
    EXPECT_EQ(agent.StringOr("effective_command", ""),
              "npx -y @agentclientprotocol/claude-agent-acp");
    EXPECT_EQ(agent.StringOr("default_command", ""),
              "npx -y @agentclientprotocol/claude-agent-acp");
    const Value& providers = *agent.FindMember("providers");
    ASSERT_EQ(providers.array_val.size(), agent::AgentProviders().size());
    EXPECT_TRUE(FindProvider(providers, "claude")->BoolOr("available", false));
    EXPECT_TRUE(FindProvider(providers, "opencode")->BoolOr("available", false));
    const Value* gemini = FindProvider(providers, "gemini");
    ASSERT_NE(gemini, nullptr);
    EXPECT_FALSE(gemini->BoolOr("available", true));
    EXPECT_EQ(gemini->StringOr("name", ""), "Gemini CLI");
    EXPECT_EQ(gemini->StringOr("command", ""), "gemini --acp");
    EXPECT_EQ(gemini->StringOr("install", ""), "npm i -g @google/gemini-cli");

    SendSettings(*window, R"({"type":"set_agent_provider","id":"opencode"})");
    EXPECT_EQ(window->agent_provider(), "opencode");
    EXPECT_EQ(window->ResolvedAgentCommand(), "opencode acp");
    SendSettings(*window, R"({"type":"set_agent_provider","id":"not-a-provider"})");
    EXPECT_EQ(window->agent_provider(), "opencode");

    // The custom command is kept beside the selection and used once picked.
    SendSettings(*window, R"({"type":"set_agent_command","command":"  my-agent --acp "})");
    EXPECT_EQ(window->custom_agent_command(), "my-agent --acp");
    EXPECT_EQ(window->ResolvedAgentCommand(), "opencode acp");
    SendSettings(*window, R"({"type":"set_agent_provider","id":"custom"})");
    EXPECT_EQ(window->ResolvedAgentCommand(), "my-agent --acp");
    agent = SettingsAgent(*window);
    EXPECT_EQ(agent.StringOr("provider", ""), "custom");
    EXPECT_EQ(agent.StringOr("command", ""), "my-agent --acp");
    const Value* custom = FindProvider(*agent.FindMember("providers"), "custom");
    EXPECT_EQ(custom->StringOr("command", ""), "my-agent --acp");
    EXPECT_FALSE(custom->BoolOr("available", true));

    // Docs open the registry's URL only.
    SendSettings(*window,
                 R"({"type":"open_agent_docs","id":"goose","url":"https://evil.example/"})");
    SendSettings(*window, R"({"type":"open_agent_docs","id":"bogus"})");
    ASSERT_EQ(SpaceAt(*window, 0).tab_count(), 2U);
    EXPECT_EQ(SpaceAt(*window, 0).tabs()[1].startup_url(), "https://block.github.io/goose/");
}

void SendStart(BrowserWindow& window, std::string_view json_text) {
    const std::optional<Value> message = json::Parse(json_text);
    ASSERT_TRUE(message.has_value()) << json_text;
    window.OnLocalPageMessage(LocalPageKind::kStart, *message);
}

TEST(BrowserWindowPagesTest, AddressBarSearchesInsteadOfRejectingNonUrls) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_EQ(window->search_engine().key, "google");
    EXPECT_EQ(window->ResolveAddressInput("google").url, "https://www.google.com/search?q=google");
    EXPECT_EQ(window->ResolveAddressInput("  island browser  ").url,
              "https://www.google.com/search?q=island%20browser");
    EXPECT_TRUE(window->ResolveAddressInput("what is 2+2?").is_valid());
    // Hosts get https:// and go through the validator; explicit URLs are unchanged.
    EXPECT_EQ(window->ResolveAddressInput("example.com/a").url, "https://example.com/a");
    EXPECT_EQ(window->ResolveAddressInput("http://example.com/").url, "http://example.com/");
    // Validation still rejects what it always rejected.
    EXPECT_EQ(window->ResolveAddressInput("javascript:alert(1)").error, AddressError::kNotAbsolute);
    EXPECT_FALSE(window->ResolveAddressInput("").is_valid());

    SendSettings(*window, R"({"type":"set_search_engine","id":"yandex"})");
    EXPECT_EQ(window->ResolveAddressInput("cats").url, "https://yandex.com/search/?text=cats");
    SendSettings(*window, R"({"type":"set_search_engine","id":"bing"})");
    EXPECT_EQ(window->search_engine().key, "yandex");
    SendSettings(*window, R"({"type":"set_search_engine","id":"duckduckgo"})");
    EXPECT_EQ(window->ResolveAddressInput("cats").url, "https://duckduckgo.com/?q=cats");

    const std::optional<Value> state = json::Parse(window->SettingsStateJson());
    const Value* search = state->FindMember("settings")->FindMember("search");
    ASSERT_NE(search, nullptr);
    EXPECT_EQ(search->StringOr("engine", ""), "duckduckgo");
    EXPECT_EQ(search->FindMember("engines")->array_val.size(), 3U);
}

TEST(BrowserWindowPagesTest, HistorySettingsToggleAndClearAreExposedToTheLocalPage) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::optional<Value> state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* history = state->FindMember("settings")->FindMember("history");
    ASSERT_NE(history, nullptr);
    EXPECT_TRUE(history->BoolOr("remember", false));

    SendSettings(*window, R"({"type":"set_remember_history","value":false})");
    state = json::Parse(window->SettingsStateJson());
    EXPECT_FALSE(state->FindMember("settings")->FindMember("history")->BoolOr("remember", true));

    SendSettings(*window, R"({"type":"set_remember_history","value":"no"})");
    state = json::Parse(window->SettingsStateJson());
    EXPECT_FALSE(state->FindMember("settings")->FindMember("history")->BoolOr("remember", true));

    SendSettings(*window, R"({"type":"clear_history"})");
    state = json::Parse(window->SettingsStateJson());
    EXPECT_EQ(state->FindMember("settings")->StringOr("message", ""), "Browsing history cleared.");
}

TEST(BrowserWindowPagesTest, SettingsChoosesTheTabSleepTimeoutAmongTheOfferedValues) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_EQ(window->tab_sleep_minutes(), 30);

    SendSettings(*window, R"({"type":"set_tab_sleep","minutes":15})");
    EXPECT_EQ(window->tab_sleep_minutes(), 15);
    SendSettings(*window, R"({"type":"set_tab_sleep","minutes":7})");
    EXPECT_EQ(window->tab_sleep_minutes(), 15);
    SendSettings(*window, R"({"type":"set_tab_sleep","minutes":0})");
    EXPECT_EQ(window->tab_sleep_minutes(), 0);

    const std::optional<Value> state = json::Parse(window->SettingsStateJson());
    const Value* tabs = state->FindMember("settings")->FindMember("tabs");
    ASSERT_NE(tabs, nullptr);
    EXPECT_EQ(tabs->IntOr("sleep_minutes", -1), 0);
}

TEST(BrowserWindowPagesTest, SettingsChoosesPersistedReaderAppearance) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::optional<Value> state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* reader = state->FindMember("settings")->FindMember("reader");
    ASSERT_NE(reader, nullptr);
    EXPECT_EQ(reader->IntOr("size", -1), 18);
    EXPECT_EQ(reader->StringOr("width", ""), "medium");
    EXPECT_EQ(reader->StringOr("theme", ""), "auto");

    SendSettings(*window,
                 R"({"type":"set_reader_settings","size":22,"width":"wide","theme":"sepia"})");
    state = json::Parse(window->SettingsStateJson());
    reader = state->FindMember("settings")->FindMember("reader");
    EXPECT_EQ(reader->IntOr("size", -1), 22);
    EXPECT_EQ(reader->StringOr("width", ""), "wide");
    EXPECT_EQ(reader->StringOr("theme", ""), "sepia");

    SendSettings(*window,
                 R"({"type":"set_reader_settings","size":999,"width":"huge","theme":"neon"})");
    state = json::Parse(window->SettingsStateJson());
    reader = state->FindMember("settings")->FindMember("reader");
    EXPECT_EQ(reader->IntOr("size", -1), ReaderSettings::kMaxSize);
    EXPECT_EQ(reader->StringOr("width", ""), "medium");
    EXPECT_EQ(reader->StringOr("theme", ""), "auto");
}

TEST(BrowserWindowPagesTest, ASleepingTabKeepsItsPageAndTheActiveTabNeverSleeps) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://example.com/a"));
    ASSERT_TRUE(window->OpenNewTab("https://example.com/b"));
    const Space& space = window->spaces().front();
    ASSERT_EQ(space.tab_count(), 3U);
    const TabId first = space.tabs()[0].id();
    const TabId active = space.active_tab_id();
    EXPECT_EQ(window->sleeping_tab_count(), 0U);

    // The tab on screen is refused; a background tab sleeps and keeps its URL.
    EXPECT_FALSE(window->SleepTab(active));
    EXPECT_TRUE(window->SleepTab(space.tabs()[1].id(), 0.0, 320.0));
    EXPECT_EQ(window->sleeping_tab_count(), 1U);
    const Tab& slept = window->spaces().front().tabs()[1];
    EXPECT_TRUE(slept.sleeping());
    EXPECT_EQ(slept.startup_url(), "https://example.com/a");
    EXPECT_DOUBLE_EQ(slept.saved_scroll_y(), 320.0);
    EXPECT_FALSE(window->SleepTab(slept.id()));  // already asleep
    EXPECT_FALSE(window->SleepTab(first));       // never loaded a page: nothing to come back to
    EXPECT_EQ(window->sleeping_tab_count(), 1U);
}

TEST(BrowserWindowPagesTest, TheStartPageRemembersItsModeAndStatesTheEngine) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_EQ(window->start_mode(), "search");
    SendStart(*window, R"({"type":"set_start_mode","mode":"agent"})");
    EXPECT_EQ(window->start_mode(), "agent");
    SendStart(*window, R"({"type":"set_start_mode","mode":"bogus"})");
    EXPECT_EQ(window->start_mode(), "search");

    SendSettings(*window, R"({"type":"set_search_engine","id":"yandex"})");
    SendStart(*window, R"({"type":"set_start_mode","mode":"agent"})");
    const std::optional<Value> state = json::Parse(window->StartPageStateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->FindMember("start")->StringOr("mode", ""), "agent");
    EXPECT_EQ(state->FindMember("start")->StringOr("engine", ""), "Yandex");
    EXPECT_NE(state->FindMember("theme"), nullptr);

    // A search with no live tab browser is a harmless no-op that still records the mode.
    SendStart(*window, R"({"type":"search","query":"cats"})");
    EXPECT_EQ(window->start_mode(), "search");
    SendStart(*window, R"({"type":"search","query":"   "})");
    SendStart(*window, R"({"type":"bogus"})");
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 1U);
}

TEST(BrowserWindowPagesTest, TheStartPageStatesItsSpeedDialTilesAndOpensOnlyWebTiles) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::optional<Value> state = json::Parse(window->StartPageStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* tiles = state->FindMember("start")->FindMember("tiles");
    ASSERT_NE(tiles, nullptr);
    EXPECT_TRUE(tiles->IsArray());
    EXPECT_TRUE(tiles->array_val.empty());

    EXPECT_FALSE(state->FindMember("start")->FindMember("show_tiles")->bool_val);
    SendStart(*window, R"({"type":"set_start_tiles","enabled":"true"})");
    state = json::Parse(window->StartPageStateJson());
    EXPECT_FALSE(state->FindMember("start")->FindMember("show_tiles")->bool_val);
    SendStart(*window, R"({"type":"set_start_tiles","enabled":true})");
    state = json::Parse(window->StartPageStateJson());
    EXPECT_TRUE(state->FindMember("start")->FindMember("show_tiles")->bool_val);

    window->SetStartTilesForTest(BuildStartTiles({
        {.url = "https://docs.test/guide", .title = "Guide", .visit_count = 3},
        {.url = "https://docs.test/other", .title = "Other", .visit_count = 2},
        {.url = "https://news.test/", .title = "", .visit_count = 1},
    }));
    state = json::Parse(window->StartPageStateJson());
    ASSERT_TRUE(state.has_value());
    tiles = state->FindMember("start")->FindMember("tiles");
    ASSERT_EQ(tiles->array_val.size(), 2U);
    EXPECT_EQ(tiles->array_val[0].StringOr("title", ""), "Guide");
    EXPECT_EQ(tiles->array_val[0].StringOr("url", ""), "https://docs.test/guide");
    EXPECT_EQ(tiles->array_val[0].StringOr("host", ""), "docs.test");
    EXPECT_EQ(tiles->array_val[1].StringOr("title", ""), "news.test");

    // Only http and https open from a tile; anything else is ignored. (Headless: no browser
    // to load into, so a web tile is a no-op too, and nothing else changes.)
    SendStart(*window, R"json({"type":"open_tile","url":"javascript:alert(1)"})json");
    SendStart(*window, R"json({"type":"open_tile","url":"file:///etc/hosts"})json");
    SendStart(*window, R"json({"type":"open_tile","url":"https://docs.test/guide"})json");
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 1U);
}

TEST(BrowserWindowPagesTest, AskingTheAgentFromTheStartPageUsesThePanelSendPath) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    // A command that cannot launch, so the headless test never spawns a process.
    SendSettings(*window, R"({"type":"set_agent_command","command":"\"unbalanced"})");
    SendSettings(*window, R"({"type":"set_agent_provider","id":"custom"})");
    EXPECT_EQ(window->agent_session(), nullptr);

    SendStart(*window, R"({"type":"ask_agent","prompt":"   "})");
    EXPECT_EQ(window->agent_session(), nullptr);

    SendStart(*window, R"({"type":"ask_agent","prompt":"summarize my tabs"})");
    EXPECT_EQ(window->start_mode(), "agent");
    ASSERT_NE(window->agent_session(), nullptr);
    // The turn reached AgentSession::Send, which tried to start the agent.
    EXPECT_FALSE(window->agent_session()->error().empty());
    EXPECT_EQ(window->spaces()[0].tab_count(), 1U);
}

void SendAgent(BrowserWindow& window, std::string_view json_text) {
    const std::optional<Value> message = json::Parse(json_text);
    ASSERT_TRUE(message.has_value()) << json_text;
    window.OnLocalPageMessage(LocalPageKind::kAgent, *message);
}

TEST(BrowserWindowPagesTest, AgentPanelSwitchesProvidersWithoutLaunching) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSearchDirsForTest({FakeAgentBin()});

    std::optional<Value> state = json::Parse(window->AgentPanelStateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->StringOr("provider", ""), "claude");
    EXPECT_EQ(state->FindMember("providers")->array_val.size(), agent::AgentProviders().size());
    EXPECT_FALSE(state->BoolOr("env_override", true));

    // Picking a provider in the panel persists it and configures the session;
    // an idle session does not launch anything.
    SendAgent(*window, R"({"type":"set_provider","id":"gemini"})");
    EXPECT_EQ(window->agent_provider(), "gemini");
    ASSERT_NE(window->agent_session(), nullptr);
    EXPECT_FALSE(window->agent_session()->running());
    EXPECT_EQ(window->agent_session()->config().command, "gemini --acp");
    EXPECT_EQ(window->agent_session()->config().provider_id, "gemini");
    state = json::Parse(window->AgentPanelStateJson());
    EXPECT_EQ(state->StringOr("provider", ""), "gemini");
    const Value* session = state->FindMember("session");
    ASSERT_NE(session, nullptr);
    EXPECT_EQ(session->StringOr("provider", ""), "gemini");
    EXPECT_EQ(session->StringOr("agent", ""), "Gemini CLI");
    EXPECT_EQ(session->StringOr("state", ""), "idle");

    // Unknown ids are ignored; "Custom..." asks for Settings (a no-op without
    // chrome, never a crash).
    SendAgent(*window, R"({"type":"set_provider","id":"<script>"})");
    EXPECT_EQ(window->agent_provider(), "gemini");
    SendAgent(*window, R"({"type":"open_settings"})");
    EXPECT_EQ(window->agent_provider(), "gemini");

    // The custom provider without a command reports that instead of launching.
    SendAgent(*window, R"({"type":"set_provider","id":"custom"})");
    EXPECT_EQ(window->agent_session()->config().command, "");
    SendAgent(*window, R"({"type":"send","text":"hello"})");
    EXPECT_FALSE(window->agent_session()->running());
    EXPECT_NE(window->agent_session()->error().find("No agent command is set"), std::string::npos);
}

void SendReport(BrowserWindow& window, std::string_view id, std::string_view json_text) {
    const std::optional<Value> message = json::Parse(json_text);
    ASSERT_TRUE(message.has_value()) << json_text;
    window.HandleReportPageMessage(*message, id);
}

constexpr std::string_view kReportUrl = "data:text/html;charset=utf-8,report";

ResearchOutcome ReportOutcome(std::string markdown) {
    ResearchOutcome outcome;
    outcome.kind = ResearchOutcome::Kind::kReport;
    outcome.markdown = std::move(markdown);
    return outcome;
}

TEST(BrowserWindowPagesTest, ResearchModeIsRememberedAndStatedToTheStartPage) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    SendStart(*window, R"({"type":"set_start_mode","mode":"research"})");
    EXPECT_EQ(window->start_mode(), "research");
    const std::optional<Value> state = json::Parse(window->StartPageStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* start = state->FindMember("start");
    EXPECT_EQ(start->StringOr("mode", ""), "research");
    const Value* research = start->FindMember("research");
    ASSERT_NE(research, nullptr);
    EXPECT_EQ(research->StringOr("state", ""), "idle");
    SendStart(*window, R"({"type":"research","question":"   "})");
    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->research_status().state, "idle");
}

TEST(BrowserWindowPagesTest, ResearchSaysSoWhenTheAgentIsNotInstalled) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const std::filesystem::path empty =
        std::filesystem::temp_directory_path() /
        ("island_no_agents_" + std::to_string(update::CurrentProcessId()));
    std::filesystem::create_directories(empty);
    window->SetAgentSearchDirsForTest({empty});

    SendStart(*window, R"({"type":"research","question":"why is the sky blue"})");
    EXPECT_EQ(window->start_mode(), "research");
    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->research_status().state, "not_installed");
    EXPECT_NE(window->research_status().message.find("Settings"), std::string::npos);
    // Nothing was sent: the agent never started.
    ASSERT_NE(window->agent_session(), nullptr);
    EXPECT_FALSE(window->agent_session()->running());
    EXPECT_TRUE(window->agent_session()->transcript().items().empty());

    const std::optional<Value> state = json::Parse(window->StartPageStateJson());
    const Value* research = state->FindMember("start")->FindMember("research");
    EXPECT_EQ(research->StringOr("state", ""), "not_installed");
    EXPECT_EQ(research->StringOr("question", ""), "why is the sky blue");
    EXPECT_GT(research->IntOr("seq", 0), 0);
}

TEST(BrowserWindowPagesTest, ResearchExplainsAMissingOrBlankCustomAgent) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSearchDirsForTest({FakeAgentBin()});
    SendSettings(*window, R"({"type":"set_agent_provider","id":"custom"})");
    SendStart(*window, R"({"type":"research","question":"q"})");
    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->research_status().state, "not_installed");
    EXPECT_NE(window->research_status().message.find("No agent command is set"), std::string::npos);
    const std::uint64_t first = window->research_status().seq;

    SendSettings(*window, R"({"type":"set_agent_command","command":"no-such-agent --acp"})");
    SendStart(*window, R"({"type":"research","question":"q"})");
    EXPECT_EQ(window->research_status().state, "not_installed");
    EXPECT_NE(window->research_status().message.find("was not found"), std::string::npos);
    EXPECT_GT(window->research_status().seq, first);
    EXPECT_TRUE(window->agent_session()->transcript().items().empty());
}

TEST(BrowserWindowPagesTest, ASecondResearchOrAnAgentTurnInFlightIsRefusedNotQueued) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    // A research task the queue does not know (a continuation outside it) still blocks a new one.
    window->SetResearchTaskForTest("first question");
    const BrowserWindow::ResearchStartResult result = window->StartResearch("second question");
    EXPECT_EQ(result.code, BrowserWindow::ResearchStart::kBusy);
    EXPECT_NE(result.message.find("already running"), std::string::npos);
    // The running state is not overwritten by the refusal.
    EXPECT_TRUE(window->research_running());
    EXPECT_EQ(window->research_status().state, "running");
    EXPECT_EQ(window->research_status().question, "first question");
}

TEST(BrowserWindowPagesTest, AResearchTurnThatNeverEndedBecomesAFailureNotAHang) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    SendSettings(*window, R"({"type":"set_agent_command","command":"\"unbalanced"})");
    SendSettings(*window, R"({"type":"set_agent_provider","id":"custom"})");
    SendStart(*window,
              R"({"type":"ask_agent","prompt":"hello"})");  // creates the session (it fails)
    ASSERT_NE(window->agent_session(), nullptr);
    window->SetResearchTaskForTest("q", /*turns_ended_before=*/0);
    window->FinishResearch();
    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->research_status().state, "failed");
}

TEST(BrowserWindowPagesTest, EditedReportsPersistHistoryAndRejectStaleDrafts) {
    auto window = MakeWindow();
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    const auto file = std::filesystem::temp_directory_path() /
                      ("island_revisions_" + std::to_string(update::CurrentProcessId())) /
                      "reports.json";
    window->SetReportsFileForTest(file);
    window->SetResearchTaskForTest("Topic");
    window->CompleteResearch(ReportOutcome("First"));
    const auto id = window->reports().reports.front().id;
    SendReport(*window, id, R"({"type":"edit_report","base":"First","markdown":"Second"})");
    SendReport(*window, id, R"({"type":"edit_report","base":"First","markdown":"Lost"})");
    SendReport(*window, id, R"({"type":"edit_report","base":"Second","markdown":"  "})");
    const auto saved = ReportStore::Load(file);
    std::filesystem::remove(file);
    std::filesystem::remove(file.parent_path());
    ASSERT_EQ(saved.error, ReportError::kNone);
    const auto* report = ReportStore::Find(saved.state, id);
    ASSERT_NE(report, nullptr);
    EXPECT_EQ(report->markdown, "Second");
    EXPECT_EQ(report->history, std::vector<std::string>{"First"});
}

TEST(BrowserWindowPagesTest, ACompletedResearchStoresTheReportAndOpensItInTheResearchSpace) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() /
        ("island_reports_" + std::to_string(update::CurrentProcessId())) / "reports.json";
    std::filesystem::remove_all(file.parent_path());
    window->SetReportsFileForTest(file);

    // The agent creates the research space (it becomes active), then the user
    // wanders off to another space while it works.
    ASSERT_TRUE(window->CreateSpace("what is rust"));
    ASSERT_TRUE(window->SelectSpaceIndex(0));
    ASSERT_EQ(window->active_space_index(), 0U);
    window->SetResearchTaskForTest("what is rust");
    window->CompleteResearch(
        ReportOutcome("# Rust in short\n\nA language [site](https://rust-lang.org)."));

    EXPECT_FALSE(window->research_running());
    ASSERT_EQ(window->reports().reports.size(), 1U);
    const ResearchReport& report = window->reports().reports[0];
    EXPECT_EQ(report.title, "Rust in short");
    EXPECT_EQ(report.question, "what is rust");
    EXPECT_EQ(window->research_status().state, "done");
    EXPECT_EQ(window->research_status().report_id, report.id);
    EXPECT_EQ(window->research_status().report_title, "Rust in short");

    // It opened in the research space as a new tab on the report URL.
    EXPECT_EQ(window->active_space_index(), 1U);
    const Space& space = SpaceAt(*window, 1);
    ASSERT_EQ(space.tab_count(), 2U);
    EXPECT_EQ(space.tabs()[1].startup_url(), std::string(kReportUrl) + "#" + report.id);
    EXPECT_EQ(window->ReportIdForUrl(space.tabs()[1].startup_url()), report.id);
    EXPECT_EQ(window->ReportIdForUrl(std::string(kReportUrl) + "#rX"), std::nullopt);
    EXPECT_EQ(window->ReportIdForUrl("https://a.test/#" + report.id), std::nullopt);
    EXPECT_EQ(window->ReportIdForUrl(std::string(kReportUrl)), std::nullopt);

    // Persisted: a second window on the same file sees it.
    CefRefPtr<BrowserWindow> other = MakeWindow();
    other->SetReportsFileForTest(file);
    ASSERT_EQ(other->reports().reports.size(), 1U);
    EXPECT_EQ(other->reports().reports[0].markdown, report.markdown);
    std::filesystem::remove_all(file.parent_path());
}

TEST(BrowserWindowPagesTest, ResearchPagesUnderThePlanAreAgentTabsAndTheReportIsNot) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest("data:text/html,plan");
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() /
        ("island_reports_marks_" + std::to_string(update::CurrentProcessId())) / "reports.json";
    std::filesystem::remove_all(file.parent_path());
    window->SetReportsFileForTest(file);

    // The start tab and the Plan tab are not agent tabs; two background research pages below
    // the Plan are.
    window->OpenPlanFixtureTab(/*include_child_tabs=*/true);
    const Space& space = SpaceAt(*window, 0);
    ASSERT_EQ(space.tab_count(), 4U);
    int research_pages = 0;
    for (const Tab& tab : space.tabs()) {
        if (tab.group_parent().has_value()) {
            EXPECT_TRUE(tab.opened_by_agent());
            ++research_pages;
        } else {
            EXPECT_FALSE(tab.opened_by_agent());
        }
    }
    EXPECT_EQ(research_pages, 2);

    // Finishing the research opens the Report below the Plan. It is the person's result: grouped,
    // but not marked, so the agent must ask before it navigates or closes it.
    window->CompleteResearch(ReportOutcome("# Marks\n\nBody."));
    ASSERT_EQ(space.tab_count(), 5U);
    int reports = 0;
    for (const Tab& tab : space.tabs()) {
        if (window->ReportIdForUrl(tab.startup_url()).has_value()) {
            ++reports;
            EXPECT_TRUE(tab.group_parent().has_value());
            EXPECT_FALSE(tab.opened_by_agent());
        }
    }
    EXPECT_EQ(reports, 1);
    std::filesystem::remove_all(file.parent_path());
}

TEST(BrowserWindowPagesTest, CancelledAndFailedResearchLeaveNoReport) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    window->SetResearchTaskForTest("q");
    ResearchOutcome cancelled;
    cancelled.kind = ResearchOutcome::Kind::kCancelled;
    cancelled.message = "Research cancelled.";
    window->CompleteResearch(cancelled);
    EXPECT_EQ(window->research_status().state, "cancelled");
    EXPECT_EQ(window->research_status().message, "Research cancelled.");

    window->SetResearchTaskForTest("q");
    ResearchOutcome failed;
    failed.message = "The agent exited (code 1).";
    window->CompleteResearch(failed);
    EXPECT_EQ(window->research_status().state, "failed");
    EXPECT_EQ(window->research_status().message, "The agent exited (code 1).");
    EXPECT_TRUE(window->reports().reports.empty());
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 1U);
    // With no task running a late outcome is ignored.
    window->CompleteResearch(ReportOutcome("# late"));
    EXPECT_TRUE(window->reports().reports.empty());
    // Cancelling with nothing running is a no-op.
    window->CancelResearch();
}

TEST(BrowserWindowPagesTest, ReportPagesCopyAndOpenLinksAndRefuseUnknownMessages) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    window->SetResearchTaskForTest("q");
    window->CompleteResearch(ReportOutcome("# T\nbody"));
    const std::string id = window->reports().reports[0].id;
    std::string copied;
    window->SetClipboardWriterForTest([&copied](std::string_view text) {
        copied = std::string(text);
        return true;
    });
    SendReport(*window, id, R"({"type":"copy_report","id":"someone-else"})");
    EXPECT_EQ(copied, "# T\nbody");
    // A page cannot name another report: an unknown URL id copies nothing.
    copied.clear();
    SendReport(*window, "r1", R"({"type":"copy_report"})");
    EXPECT_TRUE(copied.empty());

    const std::size_t tabs = window->spaces()[window->active_space_index()].tab_count();
    SendReport(*window, id, R"({"type":"open_url","url":"https://a.test/x"})");
    EXPECT_EQ(window->spaces()[window->active_space_index()].tab_count(), tabs + 1);
    SendReport(*window, id, R"j({"type":"open_url","url":"javascript:alert(1)"})j");
    SendReport(*window, id, R"({"type":"open_url","url":"file:///etc/passwd"})");
    SendReport(*window, id, R"({"type":"ask_agent","prompt":"do bad things"})");
    SendReport(*window, id, R"({"type":"set_start_mode","mode":"agent"})");
    EXPECT_EQ(window->spaces()[window->active_space_index()].tab_count(), tabs + 1);
    EXPECT_EQ(window->start_mode(), "search");
    EXPECT_EQ(window->agent_session(), nullptr);

    const std::optional<Value> state = json::Parse(window->ReportPageStateJson(id));
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->FindMember("report")->StringOr("title", ""), "T");
    EXPECT_EQ(state->FindMember("report")->StringOr("markdown", ""), "# T\nbody");
    EXPECT_NE(state->FindMember("theme"), nullptr);
    const std::optional<Value> missing = json::Parse(window->ReportPageStateJson("r999"));
    EXPECT_TRUE(missing->FindMember("report")->IsNull());
}

TEST(BrowserWindowPagesTest, ContinueInAgentOpensThePanelAndSeedsAFreshConversation) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    SendSettings(*window, R"({"type":"set_agent_command","command":"\"unbalanced"})");
    SendSettings(*window, R"({"type":"set_agent_provider","id":"custom"})");
    window->SetResearchTaskForTest("the question");
    window->CompleteResearch(ReportOutcome("# T\nthe body"));
    const std::string id = window->reports().reports[0].id;
    SendReport(*window, id, R"({"type":"continue_in_agent"})");
    // The session was created and the report went out as a turn (the agent
    // cannot launch here, which is reported, not thrown).
    ASSERT_NE(window->agent_session(), nullptr);
    EXPECT_FALSE(window->agent_session()->error().empty());
}

TEST(BrowserWindowPagesTest, SettingsListsOpensAndDeletesReports) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    window->SetResearchTaskForTest("q one");
    window->CompleteResearch(ReportOutcome("# One"));
    window->SetResearchTaskForTest("q two");
    window->CompleteResearch(ReportOutcome("# Two"));
    std::optional<Value> state = json::Parse(window->SettingsStateJson());
    const Value* reports = state->FindMember("settings")->FindMember("reports");
    ASSERT_EQ(reports->array_val.size(), 2U);
    EXPECT_EQ(reports->array_val[0].StringOr("title", ""), "Two");  // newest first
    const std::string newest = std::string(reports->array_val[0].StringOr("id", ""));
    const std::string older = std::string(reports->array_val[1].StringOr("id", ""));

    const std::size_t tabs = window->spaces()[window->active_space_index()].tab_count();
    SendSettings(*window, R"({"type":"open_report","id":")" + older + R"("})");
    EXPECT_EQ(window->spaces()[window->active_space_index()].tab_count(), tabs + 1);
    SendSettings(*window, R"({"type":"open_report","id":"r0"})");
    EXPECT_EQ(window->spaces()[window->active_space_index()].tab_count(), tabs + 1);

    SendSettings(*window, R"({"type":"delete_report","id":")" + newest + R"("})");
    ASSERT_EQ(window->reports().reports.size(), 1U);
    EXPECT_EQ(window->reports().reports[0].id, older);
    // The "Open report" button of the start page followed the deleted report.
    EXPECT_NE(window->research_status().state, "done");
}

// --- Plan tab (native-look spec 4.6, Task 10) ----------------------------------

constexpr std::string_view kPlanUrl = "data:text/html;charset=utf-8,plan";

// Sets an environment variable for one test and restores the previous value.
class ScopedAgentCommand {
  public:
    explicit ScopedAgentCommand(const char* value) {
        const char* saved = std::getenv("ISLAND_AGENT_COMMAND");
        if (saved != nullptr) saved_ = saved;
        Set(value);
    }
    ~ScopedAgentCommand() { Set(saved_ ? saved_->c_str() : nullptr); }

  private:
    static void Set(const char* value) {
#if defined(_WIN32)
        _putenv_s("ISLAND_AGENT_COMMAND", value != nullptr ? value : "");
#else
        if (value != nullptr) {
            setenv("ISLAND_AGENT_COMMAND", value, 1);
        } else {
            unsetenv("ISLAND_AGENT_COMMAND");
        }
#endif
    }
    std::optional<std::string> saved_;
};

void SendPlanMessage(BrowserWindow& window, std::string_view json_text) {
    const std::optional<Value> message = json::Parse(json_text);
    ASSERT_TRUE(message.has_value()) << json_text;
    window.HandlePlanPageMessage(*message);
}

TEST(BrowserWindowPagesTest, StartingResearchOpensAPinnedPlanTabAndSendsTheResearchPrompt) {
    const ScopedAgentCommand command("true");  // pins the command; nothing is launched
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });

    const BrowserWindow::ResearchStartResult result = window->StartResearch("why is the sky blue");
    EXPECT_EQ(result.code, BrowserWindow::ResearchStart::kStarted);
    EXPECT_EQ(window->research_status().state, "running");
    ASSERT_EQ(sent.size(), 1U);
    EXPECT_NE(sent[0].find("why is the sky blue"), std::string::npos);

    // The Plan tab is the first tab of the research space and pinned.
    ASSERT_EQ(window->active_space_index(), 1U);
    const Space& space = SpaceAt(*window, 1);
    ASSERT_EQ(space.tab_count(), 1U);
    EXPECT_EQ(space.tabs()[0].startup_url(), std::string(kPlanUrl));
    EXPECT_TRUE(space.tabs()[0].pinned());
}

TEST(BrowserWindowPagesTest, TheAgentsPageStaysAwakeWhileItsTaskRuns) {
    const ScopedAgentCommand command("true");  // pins the command; nothing is launched
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId used = window->SleepInputsForTest()[0].id;
    window->TargetAgentPageForTest(window->active_space_index(), 0);
    const auto busy = [&window, used] {
        for (const TabSleepInput& input : window->SleepInputsForTest()) {
            if (input.id == used) return input.agent_busy;
        }
        return false;
    };
    EXPECT_FALSE(busy());  // no task: the page may sleep

    ASSERT_TRUE(window->SubmitAgentPromptForTest("read that page"));
    EXPECT_TRUE(busy());

    window->FinishAgentTurnForTest(true);
    EXPECT_FALSE(busy());
}

TEST(BrowserWindowPagesTest, ATabTheAgentTouchedStaysAwakeUntilTheNextTaskAndThenIdlesAnew) {
    const ScopedAgentCommand command("true");  // pins the command; nothing is launched
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId used = window->SleepInputsForTest()[0].id;
    const auto busy = [&window, used] {
        for (const TabSleepInput& input : window->SleepInputsForTest()) {
            if (input.id == used) return input.agent_busy;
        }
        return false;
    };

    ASSERT_TRUE(window->SubmitAgentPromptForTest("read that page"));
    EXPECT_FALSE(busy());
    window->NoteAgentPageCall(used);
    EXPECT_TRUE(busy());
    // Headless tabs have no browser, so nothing expires here; the sweep still runs.
    EXPECT_TRUE(window->ExpiredSleepTabs(TabSleepPolicy::Clock::now()).empty());
    window->FinishAgentTurnForTest(true);
    EXPECT_FALSE(busy());

    ASSERT_TRUE(window->SubmitAgentPromptForTest("now something else"));
    EXPECT_FALSE(busy());  // the next task starts with no tabs of its own
    window->FinishAgentTurnForTest(true);
}

TEST(BrowserWindowPagesTest, TheReadOnlyRuleOutlastsAResearchUntilAnotherMessage) {
    const ScopedAgentCommand command("true");  // pins the command; nothing is launched
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    EXPECT_EQ(window->ResearchReadOnlyRun(), 0U);

    ASSERT_EQ(window->StartResearch("why").code, BrowserWindow::ResearchStart::kStarted);
    const std::uint64_t run = window->ResearchReadOnlyRun();
    EXPECT_NE(run, 0U);
    ResearchOutcome cancelled;
    cancelled.kind = ResearchOutcome::Kind::kCancelled;
    window->CompleteResearch(cancelled);
    // A late call of that run is still held to the rule.
    EXPECT_EQ(window->ResearchReadOnlyRun(), run);

    ASSERT_TRUE(window->SubmitAgentPromptForTest("open my mail"));
    EXPECT_EQ(window->ResearchReadOnlyRun(), 0U);
}

Value SendMessage(std::string text) {
    return Value::MakeObject()
        .Set("type", Value::String("send"))
        .Set("text", Value::String(std::move(text)))
        .Set("include_context", Value::Bool(false));
}

Value SaveCommandMessage(std::string name, std::string text) {
    return Value::MakeObject()
        .Set("type", Value::String("save_command"))
        .Set("request", Value::String("r1"))
        .Set("original", Value::String(""))
        .Set("name", Value::String(std::move(name)))
        .Set("text", Value::String(std::move(text)));
}

TEST(BrowserWindowPagesTest, ATypedCommandSendsItsTextAndAnUnknownOneGoesAsTyped) {
    const ScopedAgentCommand command("true");
    for (const auto& [typed, expected] :
         {std::pair{"/Кратко and the price", "Be brief.\n\nand the price"},
          std::pair{"/compact", "/compact"}}) {
        CefRefPtr<BrowserWindow> window = MakeWindow();
        std::vector<std::string> sent;
        window->SetAgentSendForTest([&sent](std::string text) {
            sent.push_back(std::move(text));
            return true;
        });
        window->HandleAgentPageMessageForTest(SaveCommandMessage("кратко", "Be brief."));
        window->HandleAgentPageMessageForTest(SendMessage(typed));
        ASSERT_EQ(sent.size(), 1U) << typed;
        EXPECT_EQ(sent[0], expected);
    }
}

// The page's context would push the slash away from the start of the prompt, where the agent
// looks for its own commands.
TEST(BrowserWindowPagesTest, ASlashCommandOfTheAgentGoesWithoutThePageWhetherTypedOrSaved) {
    const ScopedAgentCommand command("true");
    for (const auto& [typed, with_page] :
         {std::pair{"/compact", false}, std::pair{"/mine", false}, std::pair{"why", true}}) {
        CefRefPtr<BrowserWindow> window = MakeWindow();
        window->SetAgentSendForTest([](std::string) { return true; });
        ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://page.test/"));
        window->HandleAgentPageMessageForTest(SaveCommandMessage("mine", "/review the diff"));
        Value send = SendMessage(typed);
        send.object_val.back().second = Value::Bool(true);
        window->HandleAgentPageMessageForTest(send);
        ASSERT_EQ(window->agent_queue().tasks().size(), 1U) << typed;
        const agent::AgentTask& task = window->agent_queue().tasks()[0];
        EXPECT_EQ(!task.context.empty(), with_page) << typed;
        EXPECT_TRUE(task.typed) << typed;
    }
}

TEST(BrowserWindowPagesTest, CommandsAreSavedAcrossWindowsAndADamagedFileIsKept) {
    const testing::ScopedDataHome home;
    const auto path = DefaultAgentCommandsFilePath();
    WriteFile(path, "not json");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentCommandsPathForTest(path);
    EXPECT_TRUE(window->agent_commands().empty());

    window->HandleAgentPageMessageForTest(SaveCommandMessage("bad name", "text"));
    EXPECT_TRUE(window->agent_commands().empty());
    EXPECT_TRUE(std::filesystem::exists(path));

    window->HandleSettingsMessageForTest(SaveCommandMessage("mine", "text"));
    EXPECT_TRUE(std::filesystem::exists(path.parent_path() / "commands.damaged-1.json"));
    CefRefPtr<BrowserWindow> next = MakeWindow();
    next->SetAgentCommandsPathForTest(path);
    EXPECT_EQ(next->agent_commands(), (std::vector<AgentCommand>{{"mine", "text"}}));

    next->HandleSettingsMessageForTest(Value::MakeObject()
                                           .Set("type", Value::String("delete_command"))
                                           .Set("name", Value::String("mine")));
    EXPECT_TRUE(next->agent_commands().empty());
    EXPECT_TRUE(LoadAgentCommands(path).commands.empty());
}

TEST(BrowserWindowPagesTest, APlanWithoutAReportWaitsForApprovalWithoutCompleting) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetResearchTaskForTest("q");
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    waiting.message = "Waiting for approval";
    window->CompleteResearch(waiting);

    EXPECT_TRUE(window->research_running());
    EXPECT_EQ(window->research_status().state, "awaiting_approval");
    EXPECT_EQ(window->research_status().message, "Waiting for approval");
    EXPECT_TRUE(window->reports().reports.empty());
}

TEST(BrowserWindowPagesTest, RunSendsExactlyOneAgentMessageBuiltByTheRunBuilder) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetResearchTaskForTest("q");
    window->SetPlanEntriesForTest(agent::SpecPlan());
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    waiting.message = "Waiting for approval";
    window->CompleteResearch(waiting);

    SendPlanMessage(*window, R"({"type":"run"})");
    ASSERT_EQ(sent.size(), 1U);
    EXPECT_EQ(sent[0], agent::BuildPlanRunMessage(agent::SpecPlan(), {}, std::nullopt));
    EXPECT_EQ(window->research_status().state, "running");

    // Running already: a second run is refused, not sent again.
    SendPlanMessage(*window, R"({"type":"run"})");
    EXPECT_EQ(sent.size(), 1U);
}

TEST(BrowserWindowPagesTest, RunBranchSendsTheBranchRunMessage) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetResearchTaskForTest("q");
    window->SetPlanEntriesForTest(agent::SpecPlan());
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    waiting.message = "Waiting for approval";
    window->CompleteResearch(waiting);

    SendPlanMessage(*window, R"({"type":"run_branch","branch":"A"})");
    ASSERT_EQ(sent.size(), 1U);
    EXPECT_EQ(sent[0], agent::BuildPlanRunMessage(agent::SpecPlan(), {}, std::string("A")));
}

TEST(BrowserWindowPagesTest, RetryOfAFailedStepContinuesTheRunOutsideTheApprovalGate) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetResearchTaskForTest("q");
    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "failed";
    window->SetPlanEntriesForTest(std::move(plan));
    // The run ended with the step failed: no research task is left and nothing awaits approval.
    ResearchOutcome failed;
    failed.kind = ResearchOutcome::Kind::kFailed;
    failed.message = "A step failed";
    window->CompleteResearch(failed);
    ASSERT_FALSE(window->research_running());
    ASSERT_EQ(window->research_status().state, "failed");

    SendPlanMessage(*window, R"({"type":"retry","id":"a"})");

    ASSERT_EQ(sent.size(), 1U);
    EXPECT_EQ(sent[0], "Retry step a.");
    EXPECT_EQ(window->research_status().state, "running");
    EXPECT_TRUE(window->research_running());
}

#if !defined(_WIN32)
TEST(BrowserWindowPagesTest, SavedProjectAnswerKeepsItsLinksAndThoseOfThePreviousAnswer) {
    const auto agent =
        std::filesystem::path(__FILE__).parent_path() / "agent/fixtures/fake_acp_agent.py";
    ScopedNoAgentEnv no_agent_env;
    setenv("ISLAND_AGENT_COMMAND", ("python3 \"" + agent.string() + "\"").c_str(), 1);
    std::mutex mutex;
    std::condition_variable posted;
    std::deque<std::function<void()>> tasks;

    auto window = MakeWindow();
    window->SetProjectDispatcherForTest([&](std::function<void()> task) {
        const std::lock_guard<std::mutex> lock(mutex);
        tasks.push_back(std::move(task));
        posted.notify_all();
    });
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    ASSERT_TRUE(window->OpenNewTab("https://b.test/"));
    const auto& space = SpaceAt(*window, 0);
    const auto space_id = std::to_string(space.id().value);
    const auto first = std::to_string(space.tabs()[1].id().value);
    const auto second = std::to_string(space.tabs()[2].id().value);
    window->OnLocalPageMessage(
        LocalPageKind::kTabOverview,
        Value::MakeObject()
            .Set("type", Value::String("workspace"))
            .Set("action", Value::String("save"))
            .Set("space_id", Value::String(space_id))
            .Set("name", Value::String("Test"))
            .Set("project", Value::Bool(true))
            .Set("members",
                 Value::MakeArray().Push(Value::String(first)).Push(Value::String(second))));

    const auto run_and_save = [&](const std::string& tab, const std::string& url,
                                  const std::string& run, const std::string& previous,
                                  const std::string& previous_text) {
        window->OnLocalPageMessage(
            LocalPageKind::kTabOverview,
            Value::MakeObject()
                .Set("type", Value::String("ask_project"))
                .Set("space_id", Value::String(space_id))
                .Set("original", Value::String("Test"))
                .Set("question", Value::String("Summarize"))
                .Set("provider", Value::String("configured"))
                .Set("previous", Value::String(previous))
                .Set("previous_text", Value::String(previous_text))
                .Set("sources", Value::MakeArray().Push(Value::MakeObject()
                                                            .Set("id", Value::String(tab))
                                                            .Set("url", Value::String(url)))));
        const auto before = window->reports().reports.size();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (window->reports().reports.size() == before &&
               std::chrono::steady_clock::now() < deadline) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex);
                posted.wait_for(lock, std::chrono::milliseconds(20),
                                [&] { return !tasks.empty(); });
                if (!tasks.empty()) {
                    task = std::move(tasks.front());
                    tasks.pop_front();
                }
            }
            if (task) task();
            // The fake agent asks for one permission before it ends the turn.
            window->OnLocalPageMessage(
                LocalPageKind::kTabOverview,
                *json::Parse(R"({"type":"independent_task","action":"permission","id":")" + run +
                             R"(","request":1,"option":"yes"})"));
            window->OnLocalPageMessage(
                LocalPageKind::kTabOverview,
                *json::Parse(R"({"type":"independent_task","action":"save","id":")" + run +
                             R"("})"));
        }
        ASSERT_EQ(window->reports().reports.size(), before + 1);
    };

    run_and_save(first, "https://a.test/", "project-1", "", "");
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(window->reports().reports.front().sources,
              (std::vector<std::string>{"https://a.test/"}));
    const std::string answer = window->reports().reports.front().markdown;
    run_and_save(second, "https://b.test/", "project-2", "project-1", answer);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(window->reports().reports.front().sources,
              (std::vector<std::string>{"https://b.test/", "https://a.test/"}));
}
#endif

TEST(BrowserWindowPagesTest, RetryAfterTheRunEndedKeepsTheEarlierSources) {
    auto window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    window->SetResearchTaskForTest("q");
    window->OpenPlanFixtureTab();  // links are recorded for pages under the Plan tab
    ResearchOutcome proposed;
    proposed.kind = ResearchOutcome::Kind::kAwaitingApproval;
    window->CompleteResearch(proposed);
    SendPlanMessage(*window, R"({"type":"run"})");
    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "failed";
    window->SetPlanEntriesForTest(std::move(plan));
    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/first"));
    ResearchOutcome failed;
    failed.kind = ResearchOutcome::Kind::kFailed;
    failed.message = "A step failed";
    window->CompleteResearch(failed);
    ASSERT_FALSE(window->research_running());

    SendPlanMessage(*window, R"({"type":"retry","id":"a"})");
    ASSERT_TRUE(window->research_running());
    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/second"));
    window->CompleteResearch(ReportOutcome("Done"));

    ASSERT_EQ(window->reports().reports.size(), 1U);
    EXPECT_EQ(
        window->reports().reports.front().sources,
        (std::vector<std::string>{"https://reviews.test/first", "https://reviews.test/second"}));
}

TEST(BrowserWindowPagesTest, RetryWhileTheRunGoesOnIsNotRefusedAsAPlanEdit) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetResearchTaskForTest("q");  // running: not awaiting approval
    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "failed";
    window->SetPlanEntriesForTest(std::move(plan));

    SendPlanMessage(*window, R"({"type":"retry","id":"a"})");
    SendPlanMessage(*window, R"({"type":"expand","id":"a"})");  // a real plan edit stays gated

    ASSERT_EQ(sent.size(), 1U);
    EXPECT_EQ(sent[0], "Retry step a.");
}

TEST(BrowserWindowPagesTest, RetryIsRefusedWhileThePlanAwaitsApproval) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetResearchTaskForTest("q");
    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "failed";
    window->SetPlanEntriesForTest(std::move(plan));
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    window->CompleteResearch(waiting);
    ASSERT_EQ(window->research_status().state, "awaiting_approval");

    SendPlanMessage(*window, R"({"type":"retry","id":"a"})");

    // The gate holds: nothing is sent, the plan keeps waiting and stays unapproved.
    EXPECT_TRUE(sent.empty());
    EXPECT_EQ(window->research_status().state, "awaiting_approval");
}

TEST(BrowserWindowPagesTest, RetryOfAStepThatDidNotFailSendsNothing) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetResearchTaskForTest("q");
    window->SetPlanEntriesForTest(agent::SpecPlan());  // nothing failed

    SendPlanMessage(*window, R"({"type":"retry","id":"a"})");

    EXPECT_TRUE(sent.empty());
}

TEST(BrowserWindowPagesTest, ReportKeepsResearchLinksAcrossNavigationAndEdits) {
    auto window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    window->SetResearchTaskForTest("sample");
    window->OpenPlanFixtureTab();
    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));
    ASSERT_TRUE(window->NavigateAgentTab(std::nullopt, "https://reviews.test/prices"));
    window->CompleteResearch(ReportOutcome("Initial"));
    ASSERT_EQ(window->reports().reports.size(), 1U);
    const auto id = window->reports().reports.front().id;
    SendReport(*window, id, R"({"type":"edit_report","base":"Initial","markdown":"Edited"})");
    const auto& report = window->reports().reports.front();
    EXPECT_EQ(report.markdown, "Edited");
    EXPECT_EQ(report.sources, (std::vector<std::string>{"https://reviews.test/laptop",
                                                        "https://reviews.test/prices"}));
}

TEST(BrowserWindowPagesTest, ResearchPagesAreGroupedAndSelectingTheirNodeActivatesThem) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    // A research that runs (not one waiting for approval): its agent opens pages into the plan.
    window->SetResearchTaskForTest("sample");
    window->OpenPlanFixtureTab();
    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "in_progress";
    window->SetPlanEntriesForTest(std::move(plan));

    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));

    const Space& space = SpaceAt(*window, 0);
    ASSERT_EQ(space.tab_count(), 3U);
    const TabId plan_id = space.tabs()[0].id();
    const TabId research_tab = space.tabs()[1].id();
    EXPECT_EQ(space.tabs()[1].group_parent(), plan_id);
    EXPECT_EQ(space.tabs()[1].group_label(), "Branch A");
    // The agent reads the page it opened, so the page opens active (and gets its browser).
    EXPECT_EQ(window->active_tab_id(), research_tab);

    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    ASSERT_EQ(window->active_tab_id(), plan_id);
    SendPlanMessage(*window, R"({"type":"select","id":"a"})");
    EXPECT_EQ(window->active_tab_id(), research_tab);
}

TEST(BrowserWindowPagesTest, AnAgentOpenedResearchPageIsTheActiveTabItsToolsRead) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    // A research that runs (not one waiting for approval): its agent opens pages into the plan.
    window->SetResearchTaskForTest("sample");
    window->OpenPlanFixtureTab();

    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));

    // page_read with no tab index targets the active tab: it must be the new page, not the Plan.
    const Space& space = SpaceAt(*window, 0);
    ASSERT_TRUE(space.has_active_tab());
    EXPECT_EQ(space.active_tab_index(), 1U);
    EXPECT_EQ(space.tabs()[1].startup_url(), "https://reviews.test/laptop");
}

TEST(BrowserWindowPagesTest, NavigatingWithNoTabNeverTouchesThePlanTab) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->OpenPlanFixtureTab();
    ASSERT_EQ(SpaceAt(*window, 0).active_tab_index(), 0U);  // the Plan tab is active

    EXPECT_FALSE(window->NavigateTab(std::nullopt, "https://reviews.test/laptop"));
    EXPECT_FALSE(window->NavigateTab(0, "https://reviews.test/laptop"));

    EXPECT_EQ(SpaceAt(*window, 0).tabs()[0].startup_url(), std::string(kPlanUrl));
    EXPECT_TRUE(window->IsPlanTabIndex(std::nullopt));
    EXPECT_TRUE(window->IsPlanTabIndex(0));
}

TEST(BrowserWindowPagesTest, StartingResearchOpensTheResearchSpaceAndGroupsTheAgentsPages) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);

    // Island made the space, not the agent: the Plan hub is its first and only tab.
    ASSERT_EQ(window->space_count(), 2U);
    ASSERT_EQ(window->active_space_index(), 1U);
    const Space& research = SpaceAt(*window, 1);
    EXPECT_EQ(research.name(), ResearchSpaceName("Research topic"));
    ASSERT_EQ(research.tab_count(), 1U);
    EXPECT_EQ(research.tabs()[0].startup_url(), std::string(kPlanUrl));
    EXPECT_TRUE(research.tabs()[0].pinned());
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 1U);  // the person's space is untouched

    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "in_progress";
    window->SetPlanEntriesForTest(std::move(plan));
    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));

    ASSERT_EQ(research.tab_count(), 2U);
    EXPECT_EQ(research.tabs()[1].group_parent(), research.tabs()[0].id());
    EXPECT_EQ(research.tabs()[1].group_label(), "Branch A");
    // The node mapping was recorded: selecting the node on the Plan page shows the page.
    const TabId child = research.tabs()[1].id();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    SendPlanMessage(*window, R"({"type":"select","id":"a"})");
    EXPECT_EQ(window->active_tab_id(), child);
}

TEST(BrowserWindowPagesTest, StartingResearchReusesASpaceWithTheResearchName) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_TRUE(window->CreateSpace(ResearchSpaceName("Research topic")));
    ASSERT_EQ(window->space_count(), 2U);

    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);

    EXPECT_EQ(window->space_count(), 2U);
    const Space& research = SpaceAt(*window, 1);
    EXPECT_EQ(window->active_space_index(), 1U);
    ASSERT_EQ(research.tab_count(), 2U);  // the space's own tab and the Plan hub
    EXPECT_EQ(research.tabs()[0].startup_url(), std::string(kPlanUrl));
}

TEST(BrowserWindowPagesTest, StartingResearchFromAnotherSwapsTheViewOnceIntoTheReusedSpace) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_TRUE(window->CreateSpace(ResearchSpaceName("Research topic")));
    ASSERT_TRUE(window->CreateSpace("Elsewhere"));
    ASSERT_EQ(window->active_space_index(), 2U);

    const std::size_t attaches_before = window->AttachCountForTest();
    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);

    EXPECT_EQ(window->AttachCountForTest() - attaches_before, 1U);
    EXPECT_EQ(window->space_count(), 3U);
    ASSERT_EQ(window->active_space_index(), 1U);
    const Space& research = SpaceAt(*window, 1);
    std::size_t plan_tabs = 0;
    for (const Tab& tab : research.tabs()) {
        if (tab.startup_url() == std::string(kPlanUrl)) ++plan_tabs;
    }
    EXPECT_EQ(plan_tabs, 1U);
    ASSERT_TRUE(research.has_active_tab());
    EXPECT_EQ(research.tabs()[research.active_tab_index()].startup_url(), std::string(kPlanUrl));
}

TEST(BrowserWindowPagesTest, OpeningTheReportFromAnotherSpaceSwapsTheViewOnce) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetReportPageUrlForTest("data:text/html,report");
    window->SetAgentSendForTest([](std::string) { return true; });
    const auto path = std::filesystem::temp_directory_path() / "island_report_other_space.json";
    std::filesystem::remove(path);
    window->SetReportsFileForTest(path);
    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);
    ASSERT_TRUE(window->CreateSpace("Elsewhere"));
    ASSERT_EQ(window->active_space_index(), 2U);

    const std::size_t attaches_before = window->AttachCountForTest();
    ResearchOutcome report;
    report.kind = ResearchOutcome::Kind::kReport;
    report.markdown = "# Other space\n\nDone.";
    window->CompleteResearch(report);

    EXPECT_EQ(window->AttachCountForTest() - attaches_before, 1U);
    ASSERT_EQ(window->active_space_index(), 1U);
    const Space& research = SpaceAt(*window, 1);
    ASSERT_TRUE(research.has_active_tab());
    EXPECT_EQ(research.tabs()[research.active_tab_index()].group_label(), "Result");
    std::filesystem::remove(path);
}

TEST(BrowserWindowPagesTest, SelectingANodeInAnotherSpaceSwapsTheViewOnce) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetPlanEntriesForTest(agent::SpecPlan());
    window->OpenPlanFixtureTab(/*include_child_tabs=*/true);
    const TabId branch_a = SpaceAt(*window, 0).tabs()[1].id();
    window->SetPlanEntriesForTest(agent::SpecPlan());
    ASSERT_TRUE(window->CreateSpace("Elsewhere"));

    const std::size_t attaches_before = window->AttachCountForTest();
    SendPlanMessage(*window, R"({"type":"select","id":"a"})");

    EXPECT_EQ(window->AttachCountForTest() - attaches_before, 1U);
    EXPECT_EQ(window->active_space_index(), 0U);
    EXPECT_EQ(window->active_tab_id(), branch_a);
}

TEST(BrowserWindowPagesTest, AViewYoungerThanOneHundredMillisecondsHoldsTheSwap) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    const TabId attached = window->active_tab_id();
    window->SetViewSwapTimeForTest(std::chrono::milliseconds(1000));
    window->SetAttachedViewForSwapTest(attached);
    window->BrowserCreatedForViewSwapTest(attached);

    const std::size_t swaps_before = window->ViewSwapCountForTest();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(1));

    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 0U);
    EXPECT_TRUE(window->ViewSwapPendingForTest());
    const std::uint64_t generation = window->AttachedViewGenerationForTest();
    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(99));
    window->RecheckPendingViewSwapForTest(generation);
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 0U);
    EXPECT_TRUE(window->ViewSwapPendingForTest());
    // Even the 2 s callback cannot release a browser that exists but is still too young.
    window->RunUncreatedViewFallbackForTest(generation);
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 0U);
    EXPECT_TRUE(window->ViewSwapPendingForTest());

    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(1));
    window->RecheckPendingViewSwapForTest(generation);
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 1U);
    EXPECT_FALSE(window->ViewSwapPendingForTest());
}

TEST(BrowserWindowPagesTest, SettingsIsOneOrdinaryClosableTabWithItsOwnChromeIdentity) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetSettingsPageUrlForTest("data:text/html,settings-document");

    window->OpenSettings();
    ASSERT_EQ(window->spaces()[window->active_space_index()].tab_count(), 2U);
    const TabId settings = window->active_tab_id();
    EXPECT_FALSE(window->internal_page().has_value());
    EXPECT_EQ(window->address_bar_snapshot().display_text, "Settings");
    const SidebarCollectionSnapshot sidebar = window->BuildSidebarCollection();
    ASSERT_EQ(sidebar.tabs.size(), 2U);
    EXPECT_EQ(sidebar.tabs.back().title, "Settings");
    EXPECT_EQ(sidebar.tabs.back().fallback_icon, ChromeIcon::kSettings);
    EXPECT_FALSE(sidebar.add_current_page_available);
    window->RunPaletteCommand("add_bookmark");
    window->AddCurrentPageToGlobalFavorites();
    EXPECT_TRUE(window->bookmarks().state().bookmarks.empty());
    EXPECT_TRUE(window->bookmarks().state().global_favorite_ids.empty());

    ASSERT_TRUE(window->CreateSpace("Other"));
    ASSERT_EQ(window->space_count(), 2U);
    window->OpenSettings();
    EXPECT_EQ(window->active_space_index(), 0U);
    EXPECT_EQ(window->spaces()[0].tab_count(), 2U);
    EXPECT_EQ(window->spaces()[1].tab_count(), 1U);
    EXPECT_EQ(window->active_tab_id(), settings);
    ASSERT_TRUE(window->MoveTabWithinSpace(0, 1, 0));
    EXPECT_EQ(window->active_tab_id(), settings);
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_EQ(window->spaces()[window->active_space_index()].tab_count(), 1U);
}

TEST(BrowserWindowPagesTest, SettingsReplacesBookmarksInOneViewSwap) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetSettingsPageUrlForTest("data:text/html,settings-document");
    window->SetViewSwapTimeForTest(std::chrono::milliseconds(1000));
    window->SetAttachedInternalPageForSwapTest(LocalPageKind::kBookmarks);
    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(100));

    const std::size_t swaps_before = window->ViewSwapCountForTest();
    window->OpenSettings();

    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 1U);
    EXPECT_FALSE(window->internal_page().has_value());
    EXPECT_EQ(window->address_bar_snapshot().display_text, "Settings");
}

TEST(BrowserWindowPagesTest, SettingsBridgeRequiresTheExactDocumentAndSessionDoesNotRestoreIt) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    constexpr std::string_view kSettings = "data:text/html,settings-document";
    window->SetSettingsPageUrlForTest(std::string(kSettings));
    EXPECT_TRUE(window->IsSettingsPageUrl(kSettings));
    EXPECT_FALSE(window->IsSettingsPageUrl("https://example.test/"));
    EXPECT_FALSE(window->IsSettingsPageUrl("data:text/html,settings-document#forged"));

    window->OpenSettingsSection("privacy");
    ASSERT_EQ(window->spaces()[window->active_space_index()].tab_count(), 2U);
    const std::optional<Value> settings_state = json::Parse(window->SettingsStateJson());
    ASSERT_TRUE(settings_state.has_value());
    EXPECT_EQ(settings_state->FindMember("settings")->StringOr("focus", ""), "privacy");
    const SessionState session = window->BuildSessionState();
    ASSERT_EQ(session.spaces.size(), 1U);
    ASSERT_EQ(session.spaces[0].tabs.size(), 1U);
    EXPECT_NE(session.spaces[0].tabs[0].url, kSettings);
}

TEST(BrowserWindowPagesTest, SettingsBridgeRejectsForeignAndForgedFramesBeforeChangingPrefs) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    constexpr std::string_view kSettings = "data:text/html,settings-document";
    window->SetSettingsPageUrlForTest(std::string(kSettings));
    const Value set_dark = Value::MakeObject()
                               .Set("type", Value::String("set_theme"))
                               .Set("value", Value::String("dark"));

    EXPECT_FALSE(window->HandleSettingsBridgeMessageForTest("https://example.test/", set_dark));
    EXPECT_EQ(window->theme_preference(), ThemePreference::kSystem);
    EXPECT_FALSE(window->HandleSettingsBridgeMessageForTest(
        "data:text/html,settings-document#forged", set_dark));
    EXPECT_EQ(window->theme_preference(), ThemePreference::kSystem);

    EXPECT_TRUE(window->HandleSettingsBridgeMessageForTest(kSettings, set_dark));
    EXPECT_EQ(window->theme_preference(), ThemePreference::kDark);
}

TEST(BrowserWindowPagesTest, SettingsFocusWaitsForTheReloadedDocumentAndKeepsItsSequence) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetSettingsPageUrlForTest("data:text/html,settings-document");
    window->OpenSettingsSection("privacy");
    const TabId settings = window->active_tab_id();

    EXPECT_FALSE(window->DeliverSettingsRenderStateForTest(settings).has_value());
    EXPECT_EQ(
        json::Parse(window->SettingsStateJson())->FindMember("settings")->StringOr("focus", ""),
        "privacy");
    window->SetSettingsDocumentReadyForTest(settings, true);
    const std::optional<std::string> first_json =
        window->DeliverSettingsRenderStateForTest(settings);
    ASSERT_TRUE(first_json.has_value());
    const std::optional<Value> first = json::Parse(*first_json);
    ASSERT_TRUE(first.has_value());
    const std::int64_t first_sequence = first->FindMember("settings")->IntOr("focus_seq", 0);
    EXPECT_EQ(first->FindMember("settings")->StringOr("focus", ""), "privacy");

    // A reload/wake makes the same tab unready. A second section request stays pending until its
    // replacement document is ready and carries a fresh sequence to islandRender.
    window->SetSettingsDocumentReadyForTest(settings, false);
    window->OpenSettingsSection("appearance");
    EXPECT_FALSE(window->DeliverSettingsRenderStateForTest(settings).has_value());
    window->SetSettingsDocumentReadyForTest(settings, true);
    const std::optional<std::string> second_json =
        window->DeliverSettingsRenderStateForTest(settings);
    ASSERT_TRUE(second_json.has_value());
    const std::optional<Value> second = json::Parse(*second_json);
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->FindMember("settings")->StringOr("focus", ""), "appearance");
    EXPECT_GT(second->FindMember("settings")->IntOr("focus_seq", 0), first_sequence);
}

TEST(BrowserWindowPagesTest, HeadlessRenderSchedulingDoesNotStayLatched) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetSettingsPageUrlForTest("data:text/html,settings-document");
    window->OpenSettingsSection("privacy");
    EXPECT_FALSE(window->LocalPagesRenderScheduledForTest());
    window->HandleSettingsMessageForTest(Value::MakeObject()
                                             .Set("type", Value::String("set_theme"))
                                             .Set("value", Value::String("dark")));
    EXPECT_FALSE(window->LocalPagesRenderScheduledForTest());
}

TEST(BrowserWindowPagesTest, LeavingASplitHoldsTheSwapForTheYoungPaneThatLeaves) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->ExecuteCommand(BrowserCommand::kNewTab);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(2));
    const TabId staying = SpaceAt(*window, 0).tabs()[0].id();
    const TabId leaving = SpaceAt(*window, 0).tabs()[1].id();
    window->SetViewSwapTimeForTest(std::chrono::milliseconds(1000));
    window->SetAttachedViewsForSwapTest({staying, leaving});
    window->BrowserCreatedForViewSwapTest(staying);
    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(100));
    window->BrowserCreatedForViewSwapTest(leaving);

    const std::size_t swaps_before = window->ViewSwapCountForTest();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));

    // The target is still attached, but the young second pane is removed with the divider.
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 0U);
    EXPECT_TRUE(window->ViewSwapPendingForTest());
    const std::uint64_t generation = window->AttachedViewGenerationForTest();
    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(100));
    window->RecheckPendingViewSwapForTest(generation);
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 1U);
}

TEST(BrowserWindowPagesTest, SelectingTheSecondPaneOfAYoungSplitSwapsAtOnce) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId first = SpaceAt(*window, 0).tabs()[0].id();
    const TabId second = SpaceAt(*window, 0).tabs()[1].id();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    ASSERT_TRUE(window->SplitTabs(first, second));
    window->SetViewSwapTimeForTest(std::chrono::milliseconds(1000));
    window->SetAttachedViewsForSwapTest({first, second});
    window->BrowserCreatedForViewSwapTest(first);
    window->BrowserCreatedForViewSwapTest(second);

    const std::size_t swaps_before = window->ViewSwapCountForTest();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(1));

    // The pair is unchanged, so both young panes stay in the tree and nothing waits.
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 1U);
    EXPECT_FALSE(window->ViewSwapPendingForTest());
}

TEST(BrowserWindowPagesTest, UnsplittingWithTheSecondPaneActiveHoldsTheSwapForTheFirstPane) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId first = SpaceAt(*window, 0).tabs()[0].id();
    const TabId second = SpaceAt(*window, 0).tabs()[1].id();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    ASSERT_TRUE(window->SplitTabs(first, second));
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(1));
    window->SetViewSwapTimeForTest(std::chrono::milliseconds(1000));
    window->SetAttachedViewsForSwapTest({first, second});
    window->BrowserCreatedForViewSwapTest(first);
    window->BrowserCreatedForViewSwapTest(second);

    const std::size_t swaps_before = window->ViewSwapCountForTest();
    window->ExecuteCommand(BrowserCommand::kToggleSplit);

    // The second pane becomes the single view and stays; the young first pane leaves.
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 0U);
    EXPECT_TRUE(window->ViewSwapPendingForTest());
    const std::uint64_t generation = window->AttachedViewGenerationForTest();
    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(100));
    window->RecheckPendingViewSwapForTest(generation);
    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 1U);
}

TEST(BrowserWindowPagesTest, AnAlreadyOldViewSwapsAtOnce) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    const TabId attached = window->active_tab_id();
    window->SetViewSwapTimeForTest(std::chrono::milliseconds(1000));
    window->SetAttachedViewForSwapTest(attached);
    window->BrowserCreatedForViewSwapTest(attached);
    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(100));

    const std::size_t swaps_before = window->ViewSwapCountForTest();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(1));

    EXPECT_EQ(window->ViewSwapCountForTest() - swaps_before, 1U);
    EXPECT_FALSE(window->ViewSwapPendingForTest());
}

TEST(BrowserWindowPagesTest, AStaleFallbackTimerDoesNothingToANewerAttachedView) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->ExecuteCommand(BrowserCommand::kNewTab);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    const TabId first = window->active_tab_id();
    window->SetViewSwapTimeForTest(std::chrono::milliseconds(1000));
    window->SetAttachedViewForSwapTest(first);

    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(1));
    const std::uint64_t stale_generation = window->AttachedViewGenerationForTest();
    EXPECT_TRUE(window->ViewSwapPendingForTest());

    window->BrowserCreatedForViewSwapTest(first);
    window->AdvanceViewSwapTimeForTest(std::chrono::milliseconds(100));
    window->RecheckPendingViewSwapForTest(stale_generation);
    EXPECT_FALSE(window->ViewSwapPendingForTest());

    const TabId second = window->active_tab_id();
    window->SetAttachedViewForSwapTest(second);
    window->BrowserCreatedForViewSwapTest(second);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(2));
    const std::uint64_t current_generation = window->AttachedViewGenerationForTest();
    ASSERT_NE(current_generation, stale_generation);
    ASSERT_TRUE(window->ViewSwapPendingForTest());
    const std::size_t swaps_before_stale_timer = window->ViewSwapCountForTest();

    window->RunUncreatedViewFallbackForTest(stale_generation);

    EXPECT_EQ(window->ViewSwapCountForTest(), swaps_before_stale_timer);
    EXPECT_TRUE(window->ViewSwapPendingForTest());
}

TEST(BrowserWindowPagesTest, ChangeSpaceIconSubmitShowsThePickerOnTheNextTaskNotInline) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->DisableUiTaskPostingForTest();
    PaletteSelection selection;
    selection.kind = PaletteEntryKind::kCommand;
    selection.command = {.id = std::string(kChangeSpaceIconCommandId), .title = "Change"};
    // The palette is still inside its own submit: the picker must not re-show it there.
    window->OnCommandPaletteSubmitted(selection, "");
    EXPECT_EQ(window->SpaceIconPickerShowsForTest(), 0U);
    EXPECT_TRUE(window->SpaceIconPickerScheduledForTest());
    // A second submit before the posted task runs does not queue a second picker.
    window->OnCommandPaletteSubmitted(selection, "");
    window->RunScheduledSpaceIconPickerForTest();
    EXPECT_EQ(window->SpaceIconPickerShowsForTest(), 1U);
    EXPECT_FALSE(window->SpaceIconPickerScheduledForTest());
}

TEST(BrowserWindowPagesTest, RetryAfterCancellingWhileAwaitingApprovalSendsNothing) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetResearchTaskForTest("q");
    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "failed";
    window->SetPlanEntriesForTest(std::move(plan));
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    window->CompleteResearch(waiting);
    window->CancelResearch();  // the plan was never approved

    SendPlanMessage(*window, R"({"type":"retry","id":"a"})");

    EXPECT_TRUE(sent.empty());
}

TEST(BrowserWindowPagesTest, AnAgentPageOpenedFromAnotherSpaceStaysGroupedInThePlanSpace) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);
    ASSERT_TRUE(window->CreateSpace("Person's space"));
    const TabId persons_tab = window->active_tab_id();
    const std::size_t plan_space_tabs = SpaceAt(*window, 1).tab_count();

    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));

    const Space& research = SpaceAt(*window, 1);
    ASSERT_EQ(research.tab_count(), plan_space_tabs + 1);
    EXPECT_EQ(research.tabs().back().group_parent(), research.tabs().front().id());
    EXPECT_EQ(research.tabs().back().startup_url(), "https://reviews.test/laptop");
    EXPECT_EQ(window->active_space_index(), 2U);
    EXPECT_EQ(window->active_tab_id(), persons_tab);
    EXPECT_EQ(SpaceAt(*window, 2).tab_count(), 1U);
}

TEST(BrowserWindowPagesTest, AResearchPageIsTheAgentsTargetWhenThePersonIsInAnotherSpace) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);
    ASSERT_TRUE(window->CreateSpace("Person's space"));
    const std::string persons_url = SpaceAt(*window, 2).tabs()[0].startup_url();
    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));

    // The agent's page is the Plan space's newest child, and no index means that page.
    const BrowserWindow::AgentTabLookup lookup = window->ResolveAgentTab(std::nullopt);
    ASSERT_TRUE(lookup.tab.has_value());
    EXPECT_EQ(lookup.tab->space, 1U);
    EXPECT_EQ(lookup.tab->tab, SpaceAt(*window, 1).tab_count() - 1);
    EXPECT_EQ(window->AgentSpaceIndex(), 1U);

    EXPECT_TRUE(window->NavigateAgentTab(std::nullopt, "https://reviews.test/next"));
    EXPECT_EQ(SpaceAt(*window, 1).tabs().back().startup_url(), "https://reviews.test/next");
    EXPECT_EQ(SpaceAt(*window, 2).tabs()[0].startup_url(), persons_url);
    EXPECT_EQ(window->active_space_index(), 2U);
}

TEST(BrowserWindowPagesTest, AResearchPageOpenedInAnotherSpaceAsksAgain) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);
    ASSERT_TRUE(window->CreateSpace("Person's space"));
    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));

    EXPECT_TRUE(SpaceAt(*window, 1).tabs().back().asks_again());
}

TEST(BrowserWindowPagesTest, AddressFocusRepaintsOnlyItsColorsNotTheWholeWindow) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    // Native is the default look: focusing and blurring the address field changes three
    // colors and nothing else (no full ApplyTheme, no page or start-page re-render).
    window->SetAddressFocusRingSuppressed(true);
    EXPECT_EQ(window->LastAddressFocusRepaintForTest(),
              BrowserWindow::AddressFocusRepaint::kColorsOnly);
    window->SetAddressFocusRingSuppressed(false);
    EXPECT_EQ(window->LastAddressFocusRepaintForTest(),
              BrowserWindow::AddressFocusRepaint::kColorsOnly);
}

TEST(BrowserWindowPagesTest, DuringResearchNoIndexActsOnTheAgentsPageNotThePersons) {
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_EQ(window->StartResearch("Research topic").code, BrowserWindow::ResearchStart::kStarted);
    ASSERT_TRUE(window->CreateSpace("Person's space"));
    const std::string persons_url = SpaceAt(*window, 2).tabs()[0].startup_url();
    ASSERT_TRUE(window->OpenAgentTab("https://reviews.test/laptop"));
    WindowAgentHost host(*window);
    const auto call = [&](std::string_view tool, Value args = Value::MakeObject()) {
        std::optional<agent::ToolResult> result;
        host.toolbox().Call(tool, args, [&](agent::ToolResult r) { result = std::move(r); });
        return result.value_or(agent::ToolResult::Error("no result"));
    };

    // Indices and listings refer to the Plan's space, though the person is in another space.
    const Value tabs = *json::Parse(call("browser_list_tabs").content[0].text);
    EXPECT_EQ(tabs.FindMember("tabs")->array_val.size(), SpaceAt(*window, 1).tab_count());

    // Without an index the agent's own page is the target.
    EXPECT_FALSE(call("browser_navigate",
                      Value::MakeObject().Set("url", Value::String("https://reviews.test/next")))
                     .is_error);
    EXPECT_EQ(SpaceAt(*window, 1).tabs().back().startup_url(), "https://reviews.test/next");
    EXPECT_EQ(SpaceAt(*window, 2).tabs()[0].startup_url(), persons_url);

    // When the agent's page is closed, the call fails and the person's tab is left alone.
    ASSERT_TRUE(window->SelectSpaceIndex(1));
    ASSERT_TRUE(window->CloseAgentTab(SpaceAt(*window, 1).tab_count() - 1));
    ASSERT_TRUE(window->SelectSpaceIndex(2));
    const agent::ToolResult gone =
        call("browser_navigate", Value::MakeObject().Set("url", Value::String("https://x.test/")));
    EXPECT_TRUE(gone.is_error);
    EXPECT_NE(gone.content[0].text.find("closed"), std::string::npos);
    EXPECT_EQ(SpaceAt(*window, 2).tabs()[0].startup_url(), persons_url);
}

TEST(BrowserWindowPagesTest, ABackgroundChildIsSavedWithItsStartupAddress) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->OpenPlanFixtureTab(/*include_child_tabs=*/true);

    const SessionState state = window->BuildSessionState();

    ASSERT_EQ(state.spaces.size(), 1U);
    ASSERT_EQ(state.spaces[0].tabs.size(), 3U);
    // Never shown, so it has no committed URL yet: the page it would open is what persists.
    EXPECT_EQ(state.spaces[0].tabs[0].url, "https://developer.apple.com/");
    EXPECT_FALSE(state.spaces[0].tabs[0].group_parent.has_value());
    EXPECT_EQ(state.spaces[0].tabs[1].url, "https://support.apple.com/");
    EXPECT_FALSE(state.spaces[0].tabs[1].group_parent.has_value());
}

TEST(BrowserWindowPagesTest, RestoreSessionDropsPlanAndReportTabsAndUngroupsTheirChildren) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetReportPageUrlForTest("data:text/html,report");
    SessionState saved;
    saved.active_space_id = SpaceId{20};
    SpaceState& space = saved.spaces.emplace_back();
    space.id = SpaceId{20};
    space.name = "Research";
    space.color_argb = 0xFF0090FFU;
    space.tabs = {
        {.id = TabId{30}, .url = std::string(kPlanUrl), .pinned = true},
        {.id = TabId{31},
         .url = "https://developer.apple.com/",
         .group_parent = TabId{30},
         .group_label = "Branch A"},
        {.id = TabId{32},
         .url = "data:text/html,report#r1",
         .group_parent = TabId{30},
         .group_label = "Result"},
    };
    space.active_tab_id = TabId{30};

    ASSERT_TRUE(window->RestoreSessionStateForTest(saved));

    ASSERT_EQ(window->space_count(), 1U);
    const Space& restored = SpaceAt(*window, 0);
    ASSERT_EQ(restored.tab_count(), 1U);
    EXPECT_EQ(restored.tabs()[0].id(), TabId{31});
    EXPECT_EQ(restored.tabs()[0].startup_url(), "https://developer.apple.com/");
    EXPECT_FALSE(restored.tabs()[0].pinned());
    EXPECT_FALSE(restored.tabs()[0].group_parent().has_value());
    EXPECT_TRUE(restored.tabs()[0].group_label().empty());
}

TEST(BrowserWindowPagesTest, RestoreSessionDropsAnOldPlanPageThatNoLongerMatchesTheCurrentOne) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    SessionState saved;
    saved.active_space_id = SpaceId{20};
    SpaceState& space = saved.spaces.emplace_back();
    space.id = SpaceId{20};
    space.name = "Research";
    space.color_argb = 0xFF0090FFU;
    space.tabs = {
        {.id = TabId{30}, .url = "data:text/html;base64,T0xEUExBTg==", .pinned = true},
        {.id = TabId{31},
         .url = "https://developer.apple.com/",
         .group_parent = TabId{30},
         .group_label = "Branch A"},
    };
    space.active_tab_id = TabId{30};

    ASSERT_TRUE(window->RestoreSessionStateForTest(saved));

    const Space& restored = SpaceAt(*window, 0);
    ASSERT_EQ(restored.tab_count(), 1U);
    EXPECT_EQ(restored.tabs()[0].id(), TabId{31});
    EXPECT_FALSE(restored.tabs()[0].pinned());
    EXPECT_FALSE(restored.tabs()[0].group_parent().has_value());
}

TEST(BrowserWindowPagesTest, DeletingThePlansSpaceStopsTheResearch) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->OpenPlanFixtureTab();
    ASSERT_TRUE(window->research_running());
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_TRUE(window->SelectSpaceIndex(0));

    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
    window->ExecuteCommand(BrowserCommand::kCloseSpace);

    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->research_status().state, "cancelled");
    EXPECT_EQ(window->space_count(), 1U);
}

TEST(BrowserWindowPagesTest, ClosingAPlanTabWithNoLivePageStopsTheResearchAndCloses) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->OpenPlanFixtureTab();
    ASSERT_EQ(SpaceAt(*window, 0).tab_count(), 2U);
    ASSERT_TRUE(window->research_running());

    // No confirmation hook and no browser: there is no page to ask, so Cmd+W must not stall.
    EXPECT_TRUE(window->CloseActiveSpaceTabIndex(0));

    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 1U);
    EXPECT_FALSE(window->research_running());
}

TEST(BrowserWindowPagesTest, ResearchResultOpensAsAGroupedReportTab) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetReportPageUrlForTest("data:text/html,report");
    const auto path = std::filesystem::temp_directory_path() / "island_grouped_report.json";
    std::filesystem::remove(path);
    window->SetReportsFileForTest(path);
    window->OpenPlanFixtureTab();

    ResearchOutcome report;
    report.kind = ResearchOutcome::Kind::kReport;
    report.markdown = "# Grouped result\n\nDone.";
    window->CompleteResearch(report);

    const Space& space = SpaceAt(*window, 0);
    ASSERT_EQ(space.tab_count(), 3U);
    EXPECT_EQ(space.tabs()[1].group_parent(), space.tabs()[0].id());
    EXPECT_EQ(space.tabs()[1].group_label(), "Result");
    const TabId report_tab = space.tabs()[1].id();
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    SendPlanMessage(*window, R"({"type":"select","id":"r"})");
    EXPECT_EQ(window->active_tab_id(), report_tab);
    std::filesystem::remove(path);
}

TEST(BrowserWindowPagesTest, SkipReRendersThePlanWithTheNodeInTheEdits) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanEntriesForTest(agent::SpecPlan());
    SendPlanMessage(*window, R"({"type":"skip","id":"c"})");
    SendPlanMessage(*window, R"({"type":"skip","id":"not-in-the-plan"})");

    const std::optional<Value> state = json::Parse(window->PlanStateJson());
    ASSERT_TRUE(state.has_value());
    const Value* skipped = state->FindMember("edits")->FindMember("skipped");
    ASSERT_NE(skipped, nullptr);
    ASSERT_EQ(skipped->array_val.size(), 1U);
    EXPECT_EQ(skipped->array_val[0].string_val, "c");

    // Restoring takes it back out.
    SendPlanMessage(*window, R"({"type":"restore","id":"c"})");
    const std::optional<Value> restored = json::Parse(window->PlanStateJson());
    ASSERT_TRUE(restored.has_value());
    EXPECT_TRUE(restored->FindMember("edits")->FindMember("skipped")->array_val.empty());
}

TEST(BrowserWindowPagesTest, PlanStateCarriesTheThemeGraphAndStatus) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanEntriesForTest(agent::SpecPlan());
    const std::optional<Value> state = json::Parse(window->PlanStateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_NE(state->FindMember("theme"), nullptr);
    const Value* graph = state->FindMember("graph");
    ASSERT_NE(graph, nullptr);
    EXPECT_TRUE(graph->BoolOr("branching", false));
    EXPECT_EQ(graph->FindMember("nodes")->array_val.size(), agent::SpecPlan().size());
    EXPECT_EQ(state->FindMember("status")->StringOr("state", ""), "idle");
    EXPECT_EQ(state->StringOr("view", ""), "graph");
}

std::string CurrentTabUrl(const Tab& tab) {
    const std::string& current = tab.navigation_state().snapshot().url;
    return current.empty() ? tab.startup_url() : current;
}

// The Plan tabs of the first space, by the URL they currently show.
std::size_t PlanTabCount(const BrowserWindow& window) {
    std::size_t count = 0;
    for (const Tab& tab : SpaceAt(window, 0).tabs()) {
        count += CurrentTabUrl(tab) == std::string(kPlanUrl) ? 1 : 0;
    }
    return count;
}

TEST(BrowserWindowPagesTest, APlainPlanOpensInListViewAndTakesEdits) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SetPlanEntriesForTest(agent::PlainPlan());
    window->SetResearchTaskForTest("q");
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    waiting.message = "Waiting for approval";
    window->CompleteResearch(waiting);

    // Without _meta.island the plan opens in List view, and Graph stays available.
    const std::optional<Value> listed = json::Parse(window->PlanStateJson());
    ASSERT_TRUE(listed.has_value());
    EXPECT_EQ(listed->StringOr("view", ""), "list");
    SendPlanMessage(*window, R"({"type":"view","mode":"graph"})");
    EXPECT_EQ(json::Parse(window->PlanStateJson())->StringOr("view", ""), "graph");
    SendPlanMessage(*window, R"({"type":"view","mode":"list"})");

    // The generated ids are real: select, skip and instruction reach the plan.
    SendPlanMessage(*window, R"({"type":"select","id":"p2"})");
    SendPlanMessage(*window, R"({"type":"skip","id":"p1"})");
    SendPlanMessage(*window, R"({"type":"instruction","id":"p0","text":"Use the forum"})");
    const std::optional<Value> state = json::Parse(window->PlanStateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->StringOr("selected", ""), "p2");
    const Value* skipped = state->FindMember("edits")->FindMember("skipped");
    ASSERT_EQ(skipped->array_val.size(), 1U);
    EXPECT_EQ(skipped->array_val[0].string_val, "p1");
    EXPECT_EQ(state->FindMember("edits")->FindMember("instructions")->StringOr("p0", ""),
              "Use the forum");

    SendPlanMessage(*window, R"({"type":"run"})");
    ASSERT_EQ(sent.size(), 1U);
    EXPECT_NE(sent[0].find("Skip: p1"), std::string::npos) << sent[0];
    EXPECT_NE(sent[0].find("Instruction for p0: Use the forum"), std::string::npos) << sent[0];
}

TEST(BrowserWindowPagesTest, OneResearchKeepsOneSpacePinnedPlanTab) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->OpenPlanFixtureTab();
    window->OpenPlanFixtureTab();
    EXPECT_EQ(PlanTabCount(*window), 1U);
    EXPECT_EQ(SpaceAt(*window, 0).tabs()[0].startup_url(), std::string(kPlanUrl));
    EXPECT_TRUE(SpaceAt(*window, 0).tabs()[0].pinned());
}

TEST(BrowserWindowPagesTest, ConsecutiveResearchReusesThePlanTab) {
    const ScopedAgentCommand command("true");  // pins the command; nothing is launched
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return true; });

    ASSERT_EQ(window->StartResearch("first question").code, BrowserWindow::ResearchStart::kStarted);
    ResearchOutcome cancelled;
    cancelled.kind = ResearchOutcome::Kind::kCancelled;
    window->CompleteResearch(cancelled);
    ASSERT_FALSE(window->research_running());
    ASSERT_EQ(window->StartResearch("second question").code,
              BrowserWindow::ResearchStart::kStarted);

    // One hub: it moved to the second question's own space and the first one's was dropped.
    std::size_t hubs = 0;
    for (std::size_t index = 0; index < window->space_count(); ++index) {
        for (const Tab& tab : SpaceAt(*window, index).tabs()) {
            hubs += CurrentTabUrl(tab) == std::string(kPlanUrl) ? 1 : 0;
        }
    }
    EXPECT_EQ(hubs, 1U);
    ASSERT_EQ(window->space_count(), 3U);
    ASSERT_EQ(window->active_space_index(), 2U);
    EXPECT_EQ(SpaceAt(*window, 2).tabs()[0].startup_url(), std::string(kPlanUrl));
    EXPECT_TRUE(SpaceAt(*window, 2).tabs()[0].pinned());
    EXPECT_EQ(SpaceAt(*window, 1).tab_count(), 1U);  // the first space keeps a fresh tab
}

TEST(BrowserWindowPagesTest, StalePlanCleanupKeepsItsSpaceAndClosedTabHistory) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->OpenPlanFixtureTab();
    ASSERT_TRUE(window->CreateSpace("Stale plan"));
    ASSERT_TRUE(window->NavigateTab(std::nullopt, kPlanUrl));
    ASSERT_TRUE(window->SelectSpaceIndex(0));
    const std::size_t closed_tabs = window->closed_tab_count();

    window->OpenPlanFixtureTab();

    ASSERT_EQ(window->space_count(), 2U);
    ASSERT_EQ(SpaceAt(*window, 1).tab_count(), 1U);
    EXPECT_NE(CurrentTabUrl(SpaceAt(*window, 1).tabs()[0]), std::string(kPlanUrl));
    EXPECT_EQ(window->closed_tab_count(), closed_tabs);
}

TEST(BrowserWindowPagesTest, PlanTabNavigatedAwayIsLeftAlone) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->OpenPlanFixtureTab();
    const std::size_t tabs_before = SpaceAt(*window, 0).tab_count();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://away.test/"));

    window->OpenPlanFixtureTab();

    ASSERT_EQ(SpaceAt(*window, 0).tab_count(), tabs_before + 1);
    EXPECT_EQ(PlanTabCount(*window), 1U);
    bool kept_navigated_tab = false;
    for (const Tab& tab : SpaceAt(*window, 0).tabs()) {
        kept_navigated_tab |= CurrentTabUrl(tab) == "https://away.test/";
    }
    EXPECT_TRUE(kept_navigated_tab);
}

TEST(BrowserWindowPagesTest, PlanDevFixtureIsTheSpecPlan) {
    EXPECT_EQ(DevPlanFixture(), agent::SpecPlan());
}

agent::ConfirmationRequest MakeConfirmation(std::string id, bool trusted_allowed = true) {
    return {.id = std::move(id),
            .tool = "browser_click",
            .summary = "Submit the checkout form",
            .host = "shop.test",
            .tab = std::nullopt,
            .trusted_allowed = trusted_allowed};
}

std::vector<std::string> ListedConfirmationIds(const BrowserWindow& window) {
    std::vector<std::string> ids;
    const std::optional<Value> state = json::Parse(window.AgentPanelStateJson());
    const Value* list = state ? state->FindMember("confirmations") : nullptr;
    if (list != nullptr) {
        for (const Value& item : list->array_val) {
            ids.emplace_back(item.StringOr("id", ""));
        }
    }
    return ids;
}

TEST(BrowserWindowPagesTest, ConfirmationShowsInPanelStateAndMarksTheTabWaiting) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<agent::ConfirmationAnswer> answers;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });

    EXPECT_TRUE(window->HasPendingConfirmation());
    EXPECT_TRUE(answers.empty());
    const std::optional<Value> state = json::Parse(window->AgentPanelStateJson());
    const Value* list = state->FindMember("confirmations");
    ASSERT_NE(list, nullptr);
    ASSERT_EQ(list->array_val.size(), 1U);
    EXPECT_EQ(list->array_val[0].StringOr("id", ""), "c1");
    EXPECT_EQ(list->array_val[0].StringOr("summary", ""), "Submit the checkout form");
    EXPECT_EQ(list->array_val[0].StringOr("host", ""), "shop.test");
    EXPECT_TRUE(list->array_val[0].BoolOr("trusted_allowed", false));
    EXPECT_EQ(window->address_indicators().agent, AgentTabState::kWaitingForYou);

    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kAllowOnce}));
    EXPECT_FALSE(window->HasPendingConfirmation());
    EXPECT_TRUE(ListedConfirmationIds(*window).empty());
    EXPECT_EQ(window->address_indicators().agent, AgentTabState::kIdle);

    // An answer for an unknown id changes nothing and calls nothing.
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers.size(), 1U);
}

TEST(BrowserWindowPagesTest, ChoosingAnotherAgentWithdrawsOpenCards) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    SendAgent(*window, R"({"type":"clear_context"})");  // makes the session, starts nothing
    std::vector<agent::ConfirmationAnswer> answers;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    ASSERT_TRUE(window->SetAgentProvider("codex"));
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn}));
    EXPECT_TRUE(ListedConfirmationIds(*window).empty());
}

TEST(BrowserWindowPagesTest, StartingTheAgentAgainWithdrawsOpenCards) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("\"unbalanced");  // Start fails without a process
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<agent::ConfirmationAnswer> answers;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    SendAgent(*window, R"({"type":"start"})");
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn}));
}

TEST(BrowserWindowPagesTest, AnsweringTrustAddsTheSiteAndAllows) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::optional<agent::ConfirmationAnswer> answer;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answer = a; });
    SendAgent(*window, R"({"type":"confirm","id":"c1","answer":"trust"})");
    EXPECT_EQ(answer, agent::ConfirmationAnswer::kTrustSite);
    EXPECT_EQ(window->trusted_sites(), (std::vector<std::string>{"shop.test"}));
}

TEST(BrowserWindowPagesTest, TrustAndTaskAnswersAreCancelWhenTheCardDidNotOfferThem) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<agent::ConfirmationAnswer> answers;
    for (const char* id : {"c1", "c2"}) {
        window->ShowConfirmation(MakeConfirmation(id, false),
                                 [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    }
    SendAgent(*window, R"({"type":"confirm","id":"c1","answer":"trust"})");
    SendAgent(*window, R"({"type":"confirm","id":"c2","answer":"task"})");
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kCancel,
                                                      agent::ConfirmationAnswer::kCancel}));
    EXPECT_TRUE(window->trusted_sites().empty());
    SendAgent(*window, R"({"type":"confirm","id":"nope","answer":"once"})");
    SendAgent(*window, R"({"type":"confirm","answer":"once"})");
    EXPECT_EQ(answers.size(), 2U);
}

TEST(BrowserWindowPagesTest, ConfirmationTimesOutAndWithdrawsTheCard) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<agent::ConfirmationAnswer> answers;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(119));
    EXPECT_TRUE(answers.empty());
    EXPECT_EQ(window->address_indicators().agent, AgentTabState::kWaitingForYou);

    window->AdvanceConfirmationClockForTest(std::chrono::seconds(1));
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kTimeout}));
    EXPECT_TRUE(ListedConfirmationIds(*window).empty());
    EXPECT_FALSE(window->HasPendingConfirmation());
    EXPECT_EQ(window->address_indicators().agent, AgentTabState::kIdle);

    // A late answer is ignored: the callback already ran.
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers.size(), 1U);
}

TEST(BrowserWindowPagesTest, CardSurvivesClosingAndReopeningThePanel) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_FALSE(window->agent_panel_open());
    window->ShowConfirmation(MakeConfirmation("c1"), [](agent::ConfirmationAnswer) {});
    // A card never opens the panel: the agent dot and the Agent button dot tell the person.
    EXPECT_FALSE(window->agent_panel_open());
    EXPECT_EQ(ListedConfirmationIds(*window), (std::vector<std::string>{"c1"}));
    window->SetAgentPanelOpen(true);
    EXPECT_EQ(ListedConfirmationIds(*window), (std::vector<std::string>{"c1"}));
    window->SetAgentPanelOpen(false);
    EXPECT_EQ(ListedConfirmationIds(*window), (std::vector<std::string>{"c1"}));
    EXPECT_TRUE(window->HasPendingConfirmation());
}

TEST(BrowserWindowPagesTest, CardTimeoutIsShorterThanTheHttpHandlerBudget) {
    // The external caller must see "No one confirmed this action in time.", not a 504.
    EXPECT_LE(BrowserWindow::kConfirmationTimeout.count() + 15,
              agent::LoopbackHttpServer::kHandlerTimeoutSeconds);
    // The stdio bridge gives up after the server's handler budget, never before it.
    EXPECT_GE(agent::LoopbackHttpServer::kClientTimeoutSeconds,
              agent::LoopbackHttpServer::kHandlerTimeoutSeconds + 10);
}

TEST(BrowserWindowPagesTest, ClosingTheCardsTabWithdrawsTheCard) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    ASSERT_TRUE(window->OpenNewTab("https://b.test/"));
    std::vector<agent::ConfirmationAnswer> answers;
    agent::ConfirmationRequest request = MakeConfirmation("c1");
    request.tab = 2;
    window->ShowConfirmation(std::move(request),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    // Closing an earlier tab shifts the index: the card must not act on the tab now at 2.
    window->CloseTab(0);
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn}));
    EXPECT_FALSE(window->HasPendingConfirmation());
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers.size(), 1U);
}

TEST(BrowserWindowPagesTest, SwitchingTabsOrSpacesWithdrawsTheCard) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    std::vector<agent::ConfirmationAnswer> answers;
    // No tab named: the card targets the active tab, so leaving it withdraws the card.
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    window->SelectTab(0);
    EXPECT_EQ(answers.size(), 1U);

    window->ShowConfirmation(MakeConfirmation("c2"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    ASSERT_TRUE(window->CreateSpace("Other"));
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn,
                                                      agent::ConfirmationAnswer::kWithdrawn}));
    EXPECT_FALSE(window->HasPendingConfirmation());

    // c3 names no tab, so it targets the active tab. Opening a new tab activates it, which
    // withdraws c3.
    window->ShowConfirmation(MakeConfirmation("c3"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    ASSERT_TRUE(window->OpenNewTab("https://c.test/"));
    ASSERT_EQ(answers.size(), 3U);
    EXPECT_EQ(answers.back(), agent::ConfirmationAnswer::kWithdrawn);
    EXPECT_FALSE(window->HasPendingConfirmation());
}

TEST(BrowserWindowPagesTest, NamedBackgroundTabCardSurvivesTabSwitches) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    // Tab 1 is active; the card names tab 0, which stays in the background.
    ASSERT_TRUE(window->OpenNewTab("https://a.test/"));
    std::vector<agent::ConfirmationAnswer> answers;
    agent::ConfirmationRequest request = MakeConfirmation("c1");
    request.tab = 0;
    window->ShowConfirmation(std::move(request),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    window->SelectTab(0);
    window->SelectTab(1);
    EXPECT_TRUE(answers.empty());
    EXPECT_TRUE(window->HasPendingConfirmation());
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kAllowOnce}));
    EXPECT_FALSE(window->HasPendingConfirmation());
}

// A research owns the agent: its page sits in the Plan's space while the person works in another.
// Returns the research page's location.
BrowserWindow::AgentTabRef StartResearchWithPersonElsewhere(BrowserWindow& window) {
    window.SetPlanPageUrlForTest("data:text/html,plan");
    window.SetResearchTaskForTest("q");
    window.OpenPlanFixtureTab(/*include_child_tabs=*/true);
    const BrowserWindow::AgentTabLookup research = window.ResolveAgentTab(std::nullopt);
    EXPECT_TRUE(research.tab.has_value());
    const BrowserWindow::AgentTabRef page = research.tab.value_or(BrowserWindow::AgentTabRef{});
    EXPECT_TRUE(window.CreateSpace("Mine"));
    EXPECT_TRUE(window.OpenNewTab("https://mine.test/"));
    EXPECT_NE(window.active_space_index(), page.space);
    return page;
}

TEST(BrowserWindowPagesTest, ResearchCardStaysOnTheResearchPageWhenThePersonLooksElsewhere) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const BrowserWindow::AgentTabRef page = StartResearchWithPersonElsewhere(*window);
    std::vector<agent::ConfirmationAnswer> answers;
    // No tab named: the card targets the research page, not the tab the person is viewing.
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    EXPECT_EQ(window->address_indicators().agent, AgentTabState::kIdle);

    // Activating another tab, and switching back to the research space, does not withdraw it.
    window->SelectTab(0);
    EXPECT_TRUE(window->SelectSpaceIndex(page.space));
    EXPECT_TRUE(answers.empty());
    EXPECT_TRUE(window->HasPendingConfirmation());

    // On the research page the mark shows; the card then answers normally.
    window->SelectTab(page.tab);
    EXPECT_EQ(window->address_indicators().agent, AgentTabState::kWaitingForYou);
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kAllowOnce}));
}

TEST(BrowserWindowPagesTest, ResearchCardWithAnIndexIsWithdrawnWhenThatIndexMoves) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const BrowserWindow::AgentTabRef page = StartResearchWithPersonElsewhere(*window);
    std::vector<agent::ConfirmationAnswer> answers;
    agent::ConfirmationRequest request = MakeConfirmation("c1");
    request.tab = page.tab;
    window->ShowConfirmation(std::move(request),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    EXPECT_TRUE(answers.empty());

    // Pinning the research page moves it to the front of the Plan's space: the index the card
    // names now holds another tab, so the card must not act on it.
    const TabId research_id = window->spaces()[page.space].tabs()[page.tab].id();
    ASSERT_TRUE(window->SetAgentTabPinned(page.tab, true));
    ASSERT_NE(window->spaces()[page.space].tabs()[page.tab].id(), research_id);
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn}));
    EXPECT_FALSE(window->HasPendingConfirmation());
}

TEST(BrowserWindowPagesTest, ResearchCardIsWithdrawnWhenItsPageLeavesTheOrigin) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    StartResearchWithPersonElsewhere(*window);
    std::vector<agent::ConfirmationAnswer> answers;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    // The agent's page moves to another origin (headless: its start URL changes).
    ASSERT_TRUE(window->NavigateAgentTab(std::nullopt, "https://other.test/"));
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kAllowOnce);
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn}));
}

TEST(BrowserWindowPagesTest, StopAndNewChatWithdrawOpenCards) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    SendSettings(*window, R"({"type":"set_agent_command","command":"\"unbalanced"})");
    SendSettings(*window, R"({"type":"set_agent_provider","id":"custom"})");
    std::vector<agent::ConfirmationAnswer> answers;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    SendAgent(*window, R"({"type":"cancel"})");
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn}));
    EXPECT_FALSE(window->HasPendingConfirmation());

    window->ShowConfirmation(MakeConfirmation("c2"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    SendAgent(*window, R"({"type":"new_chat"})");
    EXPECT_EQ(answers.size(), 2U);
    EXPECT_FALSE(window->HasPendingConfirmation());
}

TEST(BrowserWindowPagesTest, RemoveTrustedSiteMessagePersists) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->AddTrustedSite("shop.test");
    window->AddTrustedSite("docs.test");
    window->HandleSettingsMessageForTest(
        *json::Parse(R"({"type":"remove_trusted_site","host":"WWW.Shop.test"})"));
    EXPECT_EQ(window->trusted_sites(), (std::vector<std::string>{"docs.test"}));
    const std::optional<Value> state = json::Parse(window->SettingsStateJson());
    const Value* settings = state->FindMember("settings");
    ASSERT_NE(settings, nullptr);
    const Value* sites = settings->FindMember("trusted_sites");
    ASSERT_NE(sites, nullptr);
    ASSERT_EQ(sites->array_val.size(), 1U);
    EXPECT_EQ(sites->array_val[0].string_val, "docs.test");
}

TEST(BrowserWindowPagesTest, ConfirmationsCoexistAndAnswerIndependently) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> log;
    for (const char* id : {"c1", "c2"}) {
        window->ShowConfirmation(MakeConfirmation(id), [&log, id](agent::ConfirmationAnswer a) {
            log.push_back(std::string(id) + ":" + std::to_string(static_cast<int>(a)));
        });
    }
    EXPECT_EQ(ListedConfirmationIds(*window), (std::vector<std::string>{"c1", "c2"}));
    window->AnswerConfirmation("c2", agent::ConfirmationAnswer::kCancel);
    EXPECT_EQ(ListedConfirmationIds(*window), (std::vector<std::string>{"c1"}));
    EXPECT_EQ(window->address_indicators().agent, AgentTabState::kWaitingForYou);
    EXPECT_EQ(log, (std::vector<std::string>{"c2:3"}));
}

// --- Agent task queue ---------------------------------------------------------------------

std::vector<std::string> TaskStates(const BrowserWindow& window) {
    std::vector<std::string> states;
    const std::optional<Value> state = json::Parse(window.AgentPanelStateJson());
    const Value* tasks = state ? state->FindMember("tasks") : nullptr;
    if (tasks != nullptr) {
        for (const Value& task : tasks->array_val) {
            states.push_back(std::string(task.StringOr("title", "")) + ":" +
                             std::string(task.StringOr("state", "")));
        }
    }
    return states;
}

TEST(BrowserWindowPagesTest, ChatWhileATaskRunsIsQueued) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    SendAgent(*window, R"({"type":"send","text":"first","include_context":false})");
    SendAgent(*window, R"({"type":"send","text":"second","include_context":false})");
    EXPECT_EQ(sent, (std::vector<std::string>{"first"}));
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"first:running", "second:queued"}));
    const std::optional<Value> state = json::Parse(window->AgentPanelStateJson());
    const Value& queued = state->FindMember("tasks")->array_val[1];
    EXPECT_EQ(queued.IntOr("position", 0), 1);
    EXPECT_EQ(queued.StringOr("prompt", ""), "second");

    // The turn end starts the next task; a failed turn does not stop the queue.
    window->FinishAgentTurnForTest(false);
    EXPECT_EQ(sent, (std::vector<std::string>{"first", "second"}));
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"second:running", "first:failed"}));

    SendAgent(*window, R"({"type":"tasks_clear_finished"})");
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"second:running"}));
}

TEST(BrowserWindowPagesTest, QueuedTasksMoveAndAreRemovedFromThePanel) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    for (const char* text : {"a", "b", "c", "d"}) {
        window->SubmitAgentPromptForTest(text);
    }
    SendAgent(*window, R"({"type":"task_move","id":"t4","dir":"up"})");
    SendAgent(*window, R"({"type":"task_remove","id":"t2"})");
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"a:running", "d:queued", "c:queued"}));
    // The live task cannot be removed.
    SendAgent(*window, R"({"type":"task_remove","id":"t1"})");
    EXPECT_EQ(TaskStates(*window).size(), 3U);
}

TEST(BrowserWindowPagesTest, ResearchEntersTheQueue) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SubmitAgentPromptForTest("chat first");
    const BrowserWindow::ResearchStartResult queued = window->StartResearch("why is the sky blue");
    EXPECT_EQ(queued.code, BrowserWindow::ResearchStart::kQueued);
    EXPECT_EQ(sent, (std::vector<std::string>{"chat first"}));
    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->agent_queue().tasks()[1].kind, agent::TaskKind::kResearch);

    window->FinishAgentTurnForTest(true);
    ASSERT_EQ(sent.size(), 2U);
    EXPECT_NE(sent[1].find("why is the sky blue"), std::string::npos);
    EXPECT_TRUE(window->research_running());
    EXPECT_EQ(window->research_status().state, "running");

    ResearchOutcome failed;
    failed.kind = ResearchOutcome::Kind::kFailed;
    failed.message = "no";
    window->CompleteResearch(failed);
    EXPECT_EQ(window->agent_queue().tasks().front().state, agent::TaskState::kFailed);
    EXPECT_EQ(window->agent_queue().current(), nullptr);
}

TEST(BrowserWindowPagesTest, AResearchWaitingForApprovalHoldsTheQueueUntilRun) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    ASSERT_EQ(window->StartResearch("q").code, BrowserWindow::ResearchStart::kStarted);
    window->SubmitAgentPromptForTest("later");
    window->SetPlanEntriesForTest(agent::SpecPlan());
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    waiting.message = "Waiting for approval";
    window->CompleteResearch(waiting);
    EXPECT_EQ(window->agent_queue().current()->state, agent::TaskState::kWaitingForYou);
    EXPECT_EQ(sent.size(), 1U);  // "later" has not started

    SendPlanMessage(*window, R"({"type":"run"})");
    ASSERT_EQ(sent.size(), 2U);  // the Run turn; the queued chat still waits
    EXPECT_EQ(window->agent_queue().current()->state, agent::TaskState::kRunning);
    EXPECT_EQ(window->agent_queue().queued_count(), 1U);

    ResearchOutcome failed;  // (a report needs real tabs to open)
    failed.kind = ResearchOutcome::Kind::kFailed;
    failed.message = "stopped";
    window->CompleteResearch(failed);
    EXPECT_EQ(sent.size(), 3U);
    EXPECT_EQ(sent[2], "later");
}

TEST(BrowserWindowPagesTest, StoppingAWaitingTaskDeclinesItsCardAndAdvances) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&sent](std::string text) {
        sent.push_back(std::move(text));
        return true;
    });
    window->SubmitAgentPromptForTest("buy it");
    window->SubmitAgentPromptForTest("next");
    std::vector<agent::ConfirmationAnswer> answers;
    window->ShowConfirmation(MakeConfirmation("c1"),
                             [&](agent::ConfirmationAnswer a) { answers.push_back(a); });
    EXPECT_EQ(window->agent_queue().current()->state, agent::TaskState::kWaitingForYou);

    SendAgent(*window, R"({"type":"task_stop"})");
    EXPECT_EQ(answers,
              (std::vector<agent::ConfirmationAnswer>{agent::ConfirmationAnswer::kWithdrawn}));
    EXPECT_FALSE(window->HasPendingConfirmation());
    EXPECT_EQ(sent, (std::vector<std::string>{"buy it", "next"}));
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"next:running", "buy it:cancelled"}));
}

TEST(BrowserWindowPagesTest, TheQueueWaitsUntilTheLastCardOfATaskCloses) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    window->SubmitAgentPromptForTest("one");
    window->SubmitAgentPromptForTest("two");
    for (const char* id : {"c1", "c2"}) {
        window->ShowConfirmation(MakeConfirmation(id), [](agent::ConfirmationAnswer) {});
    }
    // The turn ends while cards are open: recorded, applied when the last card closes.
    window->FinishAgentTurnForTest(true);
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"one:waiting", "two:queued"}));
    window->AnswerConfirmation("c1", agent::ConfirmationAnswer::kCancel);
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"one:waiting", "two:queued"}));
    window->AnswerConfirmation("c2", agent::ConfirmationAnswer::kCancel);
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"two:running", "one:done"}));
}

TEST(BrowserWindowPagesTest, ClosingThePanelKeepsTheTaskRunning) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    window->SubmitAgentPromptForTest("long job");
    window->SubmitAgentPromptForTest("after");
    SendAgent(*window, R"({"type":"close_panel"})");
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"long job:running", "after:queued"}));
}

// Review round 1 (Task 6): research and queue handover.

struct QueueWindow {
    CefRefPtr<BrowserWindow> window;
    std::vector<std::string> sent;
};

QueueWindow MakeQueueWindow() {
    QueueWindow qw;
    qw.window = MakeWindow();
    qw.window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    qw.window->SetAgentSendForTest([sent = &qw.sent](std::string text) {
        sent->push_back(std::move(text));
        return true;
    });
    return qw;
}

ResearchOutcome AwaitingOutcome() {
    ResearchOutcome waiting;
    waiting.kind = ResearchOutcome::Kind::kAwaitingApproval;
    waiting.message = "Waiting for approval";
    return waiting;
}

TEST(BrowserWindowPagesTest, StoppingAResearchThatAwaitsApprovalEndsItAndTheNextTaskRuns) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    ASSERT_EQ(window.StartResearch("q").code, BrowserWindow::ResearchStart::kStarted);
    window.SubmitAgentPromptForTest("b");
    window.SubmitAgentPromptForTest("c");
    window.SetPlanEntriesForTest(agent::SpecPlan());
    window.CompleteResearch(AwaitingOutcome());
    ASSERT_EQ(window.agent_queue().current()->state, agent::TaskState::kWaitingForYou);

    SendAgent(window, R"({"type":"task_stop"})");

    EXPECT_FALSE(window.research_running());
    EXPECT_EQ(window.research_status().state, "cancelled");
    ASSERT_EQ(qw.sent.size(), 2U);
    EXPECT_EQ(qw.sent[1], "b");
    EXPECT_EQ(window.agent_queue().current()->state, agent::TaskState::kRunning);
    window.FinishAgentTurnForTest(true);
    ASSERT_EQ(qw.sent.size(), 3U);
    EXPECT_EQ(qw.sent[2], "c");
}

TEST(BrowserWindowPagesTest, NewChatWhileAResearchAwaitsApprovalEndsTheResearch) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("\"unbalanced");  // Start fails without a process
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    ASSERT_EQ(window.StartResearch("q").code, BrowserWindow::ResearchStart::kStarted);
    window.SubmitAgentPromptForTest("b");
    window.SetPlanEntriesForTest(agent::SpecPlan());
    window.CompleteResearch(AwaitingOutcome());

    SendAgent(window, R"({"type":"new_chat"})");

    EXPECT_FALSE(window.research_running());
    ASSERT_EQ(qw.sent.size(), 2U);
    EXPECT_EQ(qw.sent[1], "b");
    EXPECT_EQ(window.agent_queue().current()->state, agent::TaskState::kRunning);
}

TEST(BrowserWindowPagesTest, NewChatWhileAResearchRunsDoesNotLetTheNextChatBecomeItsReport) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("\"unbalanced");  // Start fails without a process
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    ASSERT_EQ(window.StartResearch("q").code, BrowserWindow::ResearchStart::kStarted);
    window.SubmitAgentPromptForTest("b");

    SendAgent(window, R"({"type":"new_chat"})");

    EXPECT_FALSE(window.research_running());
    EXPECT_EQ(window.research_status().state, "cancelled");
    ASSERT_EQ(qw.sent.size(), 2U);
}

TEST(BrowserWindowPagesTest, AStoppedResearchWhoseTurnStillEndsWithAPlanIsNotLeftWaiting) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    ASSERT_EQ(window.StartResearch("q").code, BrowserWindow::ResearchStart::kStarted);
    window.SubmitAgentPromptForTest("b");
    window.SetAgentBusyForTest(true);  // the turn is open when Stop arrives
    SendAgent(window, R"({"type":"task_stop"})");
    EXPECT_EQ(qw.sent.size(), 1U);  // the next task waits for the stopped turn's end

    window.SetAgentBusyForTest(false);
    window.SetPlanEntriesForTest(agent::SpecPlan());
    window.CompleteResearch(AwaitingOutcome());  // the cancel lost the race

    EXPECT_FALSE(window.research_running());
    EXPECT_EQ(window.research_status().state, "cancelled");
    ASSERT_EQ(qw.sent.size(), 2U);
    EXPECT_EQ(qw.sent[1], "b");
}

TEST(BrowserWindowPagesTest, ClearingFinishedWhileAStoppedChatTurnIsOpenStillReportsItsEnd) {
    const ScopedNoAgentEnv no_env;
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    window.SubmitAgentPromptForTest("a");
    window.SubmitAgentPromptForTest("b");
    window.SetAgentBusyForTest(true);
    SendAgent(window, R"({"type":"task_stop"})");
    SendAgent(window, R"({"type":"tasks_clear_finished"})");

    window.SetAgentBusyForTest(false);
    window.CheckInFlightTurnForTest();  // the cancelled turn ends

    ASSERT_EQ(qw.sent.size(), 2U);
    EXPECT_EQ(qw.sent[1], "b");
}

TEST(BrowserWindowPagesTest, ARetryOutsideTheQueueIsRefusedWhileTheQueueHasWork) {
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    window.SetResearchTaskForTest("q");
    std::vector<agent::AcpPlanEntry> plan = agent::SpecPlan();
    plan[2].status = "failed";
    window.SetPlanEntriesForTest(std::move(plan));
    ResearchOutcome failed;
    failed.kind = ResearchOutcome::Kind::kFailed;
    failed.message = "A step failed";
    window.CompleteResearch(failed);
    window.SubmitAgentPromptForTest("chat");
    ASSERT_EQ(qw.sent.size(), 1U);

    SendPlanMessage(window, R"({"type":"retry","id":"a"})");

    EXPECT_EQ(qw.sent.size(), 1U);
    EXPECT_FALSE(window.research_running());
}

TEST(BrowserWindowPagesTest, APanelTaskIsNamedOnlyWhileItRuns) {
    const ScopedNoAgentEnv no_env;
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    EXPECT_EQ(window.RunningPanelTaskId(), "");
    window.SetAgentBusyForTest(true);  // a plan continuation holds the session
    window.SubmitAgentPromptForTest("a");
    EXPECT_EQ(window.RunningPanelTaskId(), "");

    window.SetAgentBusyForTest(false);
    window.CheckInFlightTurnForTest();
    EXPECT_EQ(window.RunningPanelTaskId(), "t1");
    window.FinishAgentTurnForTest(true);
    EXPECT_EQ(window.RunningPanelTaskId(), "");
}

TEST(BrowserWindowPagesTest, OnlyThePanelsAgentIsGivenThePanelToken) {
    agent::testing::FakeBrowserHost host;
    agent::BrowserToolbox toolbox(host);
    const agent::AgentEndpoint endpoint(toolbox, [](std::function<void()> task) { task(); });

    EXPECT_EQ(BrowserWindow::PanelMcpServer(endpoint, "bridge").bearer_token,
              endpoint.panel_token());
    const std::string copied = BrowserWindow::McpClientConfigJson(endpoint);
    EXPECT_NE(copied.find(endpoint.token()), std::string::npos);
    EXPECT_EQ(copied.find(endpoint.panel_token()), std::string::npos);
}

TEST(BrowserWindowPagesTest, ATaskStartedWhileATurnRunsOutsideTheQueueWaitsForThatTurn) {
    const ScopedNoAgentEnv no_env;
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    window.SetAgentBusyForTest(true);  // a plan continuation holds the session
    window.SubmitAgentPromptForTest("a");
    window.SubmitAgentPromptForTest("b");
    EXPECT_TRUE(qw.sent.empty());
    EXPECT_EQ(window.agent_queue().current()->state, agent::TaskState::kRunning);

    window.SetAgentBusyForTest(false);
    window.CheckInFlightTurnForTest();

    EXPECT_EQ(qw.sent, (std::vector<std::string>{"a"}));
    window.FinishAgentTurnForTest(true);
    EXPECT_EQ(qw.sent, (std::vector<std::string>{"a", "b"}));
}

TEST(BrowserWindowPagesTest, ATaskDeferredBehindAnOutsideContinuationStartsAfterItIsClassified) {
    const ScopedNoAgentEnv no_env;
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    window.SetResearchTaskForTest("q");  // a plan continuation outside the queue
    window.SetAgentBusyForTest(true);
    window.SubmitAgentPromptForTest("chat");
    ASSERT_TRUE(qw.sent.empty());

    window.SetAgentBusyForTest(false);
    window.CheckInFlightTurnForTest();  // the continuation's turn ended
    EXPECT_TRUE(qw.sent.empty());       // the chat must not take it over
    EXPECT_TRUE(window.research_running());

    ResearchOutcome failed;
    failed.kind = ResearchOutcome::Kind::kFailed;
    failed.message = "A step failed";
    window.CompleteResearch(failed);  // the continuation is classified on its own turn

    EXPECT_FALSE(window.research_running());
    EXPECT_EQ(window.research_status().state, "failed");
    EXPECT_EQ(qw.sent, (std::vector<std::string>{"chat"}));
}

TEST(BrowserWindowPagesTest, AResearchDeferredBehindAnOutsideContinuationDoesNotReplaceIt) {
    const ScopedNoAgentEnv no_env;
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    window.SetAgentBusyForTest(true);
    ASSERT_EQ(window.StartResearch("new").code, BrowserWindow::ResearchStart::kStarted);
    window.SetResearchTaskForTest("old");  // the outside continuation, as the session reports it

    window.SetAgentBusyForTest(false);
    window.CheckInFlightTurnForTest();
    EXPECT_TRUE(qw.sent.empty());
    EXPECT_EQ(window.research_status().question, "old");

    ResearchOutcome failed;
    failed.kind = ResearchOutcome::Kind::kFailed;
    failed.message = "A step failed";
    window.CompleteResearch(failed);

    ASSERT_EQ(qw.sent.size(), 1U);  // the old run ended first, then the new research started
    EXPECT_TRUE(window.research_running());
    EXPECT_EQ(window.research_status().question, "new");
}

TEST(BrowserWindowPagesTest, StoppingADeferredTaskLeavesTheOutsideTurnRunning) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    window.SetResearchTaskForTest("q");
    window.SetAgentBusyForTest(true);
    window.SubmitAgentPromptForTest("chat");

    SendAgent(window, R"({"type":"task_stop"})");

    EXPECT_EQ(window.agent_queue().current(), nullptr);
    EXPECT_TRUE(window.research_running());  // the continuation was not cancelled
    EXPECT_TRUE(qw.sent.empty());
}

TEST(BrowserWindowPagesTest, AResearchRefusedBecauseTheSessionIsBusySaysSo) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([&window](std::string) {
        window->SetAgentBusyForTest(true);  // the session took a turn in the meantime
        return false;
    });
    const BrowserWindow::ResearchStartResult result = window->StartResearch("q");
    EXPECT_EQ(result.code, BrowserWindow::ResearchStart::kFailed);
    EXPECT_NE(result.message.find("busy"), std::string::npos) << result.message;
}

TEST(BrowserWindowPagesTest, ResearchWithoutAQuestionIsRefusedAndQueuesNothing) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const BrowserWindow::ResearchStartResult result = window->StartResearch("  \n ");
    EXPECT_EQ(result.code, BrowserWindow::ResearchStart::kFailed);
    EXPECT_FALSE(result.message.empty());
    EXPECT_TRUE(window->agent_queue().tasks().empty());
    EXPECT_EQ(window->research_status().state, "idle");
}

TEST(BrowserWindowPagesTest, ResearchThatCannotStartOpensNoSpaceAndFailsItsTask) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    window->SetAgentSendForTest([](std::string) { return false; });
    const std::size_t spaces = window->space_count();

    const BrowserWindow::ResearchStartResult result = window->StartResearch("q");

    EXPECT_EQ(result.code, BrowserWindow::ResearchStart::kFailed);
    EXPECT_FALSE(result.message.empty());
    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->research_status().state, "failed");
    EXPECT_EQ(window->research_status().question, "q");
    EXPECT_EQ(window->space_count(), spaces);
    ASSERT_EQ(window->agent_queue().tasks().size(), 1U);
    EXPECT_EQ(window->agent_queue().tasks().front().state, agent::TaskState::kFailed);
    EXPECT_EQ(window->agent_queue().current(), nullptr);
}

TEST(BrowserWindowPagesTest, AQueuedResearchThatCannotStartLetsTheNextTaskRun) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest(std::string(kPlanUrl));
    std::vector<std::string> sent;
    bool accept = true;
    window->SetAgentSendForTest([&](std::string text) {
        sent.push_back(std::move(text));
        // Only the research prompt is refused.
        return accept || sent.back() == "after";
    });
    window->SubmitAgentPromptForTest("before");
    ASSERT_EQ(window->StartResearch("q").code, BrowserWindow::ResearchStart::kQueued);
    window->SubmitAgentPromptForTest("after");
    const std::size_t spaces = window->space_count();

    accept = false;
    window->FinishAgentTurnForTest(true);

    ASSERT_EQ(sent.size(), 3U);
    EXPECT_EQ(sent.back(), "after");
    EXPECT_FALSE(window->research_running());
    EXPECT_EQ(window->research_status().state, "failed");
    EXPECT_EQ(window->space_count(), spaces);
}

TEST(BrowserWindowPagesTest, AChatThatCannotBeSentEndsFailedAndTheQueueMovesOn) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    bool accept = false;
    std::vector<std::string> sent;
    window->SetAgentSendForTest([&](std::string text) {
        sent.push_back(std::move(text));
        return accept;
    });
    window->SubmitAgentPromptForTest("refused");
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"refused:failed"}));
    accept = true;
    window->SubmitAgentPromptForTest("taken");
    EXPECT_EQ(TaskStates(*window), (std::vector<std::string>{"taken:running", "refused:failed"}));
}

TEST(BrowserWindowPagesTest, AgentButtonLabel) {
    agent::AgentTaskQueue queue([](const agent::AgentTask&) {});
    EXPECT_EQ(AgentButtonLabel(queue), "Agent");
    queue.Enqueue(agent::TaskKind::kChat, "a", {}, 0);
    EXPECT_EQ(AgentButtonLabel(queue), "Agent");  // running, no plan
    queue.OnProgress("t1", 3, 7);
    EXPECT_EQ(AgentButtonLabel(queue), "Agent \xC2\xB7 3/7");
    queue.OnProgress("t1", 0, 0);
    queue.Enqueue(agent::TaskKind::kChat, "b", {}, 0);
    queue.Enqueue(agent::TaskKind::kChat, "c", {}, 0);
    EXPECT_EQ(AgentButtonLabel(queue), "Agent \xC2\xB7 2 queued");
}

TEST(BrowserWindowPagesTest, PaletteListsAgentTasks) {
    const std::vector<PaletteCommandEntry> commands = BrowserWindow::PaletteCommands();
    const auto found = std::find_if(commands.begin(), commands.end(), [](const auto& command) {
        return command.id == "agent_tasks";
    });
    ASSERT_NE(found, commands.end());
    EXPECT_EQ(found->title, "Agent tasks");
}

TEST(BrowserWindowPagesTest, PaletteCommandsCarryDistinctMeaningfulIcons) {
    const std::vector<PaletteCommandEntry> commands = BrowserWindow::PaletteCommands();
    const std::pair<std::string_view, PaletteRowIcon> expected[] = {
        {"sleep_inactive_tabs", PaletteRowIcon::kMoon},
        {kChangeSpaceIconCommandId, PaletteRowIcon::kPalette},
        {"agent_tasks", PaletteRowIcon::kSparkles},
        {"summarize_page", PaletteRowIcon::kSparkles},
        {"ask_about_page", PaletteRowIcon::kSparkles},
        {"collect_from_tabs", PaletteRowIcon::kTable},
    };
    for (const auto& [id, icon] : expected) {
        const auto found = std::find_if(commands.begin(), commands.end(),
                                        [&](const auto& command) { return command.id == id; });
        ASSERT_NE(found, commands.end()) << id;
        EXPECT_EQ(found->icon, icon) << id;
        EXPECT_NE(found->icon, PaletteRowIcon::kKind) << id;
    }
}

TEST(BrowserWindowPagesTest, TheQueueFixtureShowsOneRunningAndTwoQueuedTasks) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ShowQueueFixtureForDev();
    EXPECT_EQ(window->agent_queue().current()->done, 3U);
    EXPECT_EQ(window->agent_queue().queued_count(), 2U);
}

TEST(BrowserWindowPagesTest, ExplainEnqueuesAnAskWithTheSelection) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    EXPECT_TRUE(window->RunAgentMenuCommand(
        kAgentMenuExplain, {.title = "T", .url = "https://a.test/", .selection = "quoted"}, ""));
    const agent::AgentTask& task = window->agent_queue().tasks()[0];
    EXPECT_EQ(task.kind, agent::TaskKind::kAsk);
    EXPECT_EQ(task.prompt, "Explain this in plain words.");
    EXPECT_NE(task.context.find("<page_url>https://a.test/</page_url>"), std::string::npos);
    EXPECT_NE(task.context.find("<selection>quoted</selection>"), std::string::npos);
}

TEST(BrowserWindowPagesTest, SelectionItemsRefuseNonWebPages) {
    // A Report tab is a data: document: its text is not quoted, and no chip is made from it.
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    const BrowserWindow::AgentContextChip report = {
        .title = "Report", .url = "data:text/html,<p>long</p>", .selection = "q"};
    EXPECT_FALSE(window->RunAgentMenuCommand(kAgentMenuExplain, report, ""));
    EXPECT_FALSE(window->RunAgentMenuCommand(kAgentMenuAsk, report, ""));
    EXPECT_FALSE(window->agent_context_chip().has_value());
    EXPECT_TRUE(window->agent_queue().tasks().empty());
    EXPECT_FALSE(window->RunAgentMenuCommand(kAgentMenuSummarizeLink, {}, "javascript:alert(1)"));
}

TEST(BrowserWindowPagesTest, SummarizeLinkOpensPeekAndEnqueues) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    EXPECT_TRUE(window->RunAgentMenuCommand(
        kAgentMenuSummarizeLink, {.title = "T", .url = "https://a.test/"}, "https://b.test/page"));
    const agent::AgentTask& task = window->agent_queue().tasks()[0];
    EXPECT_EQ(task.kind, agent::TaskKind::kAsk);
    EXPECT_EQ(task.prompt, "Summarize this page.");
    EXPECT_NE(task.context.find("<page_url>https://b.test/page</page_url>"), std::string::npos);
    EXPECT_NE(task.context.find("browser_open_tab"), std::string::npos);
    EXPECT_FALSE(window->RunAgentMenuCommand(99, {}, ""));
}

TEST(BrowserWindowPagesTest, AskAboutSelectionSetsTheChipAndSendConsumesIt) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    window->RunAgentMenuCommand(kAgentMenuAsk,
                                {.title = "T", .url = "https://a.test/", .selection = "q"}, "");
    ASSERT_TRUE(window->agent_context_chip().has_value());
    const std::optional<Value> state = json::Parse(window->AgentPanelStateJson());
    EXPECT_EQ(state->FindMember("context_chip")->StringOr("selection", ""), "q");
    SendAgent(*window, R"({"type":"clear_context"})");
    EXPECT_FALSE(window->agent_context_chip().has_value());
    window->RunAgentMenuCommand(kAgentMenuAsk,
                                {.title = "T", .url = "https://a.test/", .selection = "q"}, "");
    SendAgent(*window, R"({"type":"send","text":"why","include_context":true})");
    EXPECT_FALSE(window->agent_context_chip().has_value());
    EXPECT_EQ(window->agent_queue().tasks()[0].kind, agent::TaskKind::kAsk);
    EXPECT_NE(window->agent_queue().tasks()[0].context.find("<selection>q</selection>"),
              std::string::npos);
}

TEST(BrowserWindowPagesTest, AChipIsClearedByATabChangeNewChatOrClosingThePanel) {
    const ScopedAgentCommand command("\"unbalanced");  // Start fails without a process
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    const BrowserWindow::AgentContextChip quote = {
        .title = "T", .url = "https://a.test/", .selection = "q"};
    ASSERT_TRUE(window->OpenNewTab("https://b.test/"));
    ASSERT_TRUE(window->ActivateTabAt(0, 0));
    window->RunAgentMenuCommand(kAgentMenuAsk, quote, "");
    ASSERT_TRUE(window->agent_context_chip().has_value());
    // The same tab keeps its chip; another tab does not inherit it.
    ASSERT_TRUE(window->ActivateTabAt(0, 0));
    EXPECT_TRUE(window->agent_context_chip().has_value());
    ASSERT_TRUE(window->ActivateTabAt(0, 1));
    EXPECT_FALSE(window->agent_context_chip().has_value());
    window->RunAgentMenuCommand(kAgentMenuAsk, quote, "");
    SendAgent(*window, R"({"type":"new_chat"})");
    EXPECT_FALSE(window->agent_context_chip().has_value());
    window->RunAgentMenuCommand(kAgentMenuAsk, quote, "");
    window->SetAgentPanelOpen(false);
    EXPECT_FALSE(window->agent_context_chip().has_value());
}

TEST(BrowserWindowPagesTest, AChipStoresAClippedTitleAndSelection) {
    const ScopedNoAgentEnv no_env;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->RunAgentMenuCommand(kAgentMenuAsk,
                                {.title = std::string(400, 't'),
                                 .url = "https://a.test/",
                                 .selection = std::string(20000, 's')},
                                "");
    ASSERT_TRUE(window->agent_context_chip().has_value());
    EXPECT_EQ(window->agent_context_chip()->title.size(), kAgentTitleLimit);
    EXPECT_EQ(window->agent_context_chip()->selection.size(), kAgentSelectionLimit);
}

TEST(BrowserWindowPagesTest, PaletteSummarizePageEnqueuesWithPageContext) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAgentSendForTest([](std::string) { return true; });
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://a.test/"));
    window->RunPaletteCommand("summarize_page");
    ASSERT_EQ(window->agent_queue().tasks().size(), 1U);
    const agent::AgentTask& task = window->agent_queue().tasks()[0];
    EXPECT_EQ(task.kind, agent::TaskKind::kAsk);
    EXPECT_EQ(task.prompt, "Summarize this page.");
    EXPECT_NE(task.context.find("<page_url>https://a.test/</page_url>"), std::string::npos);
    const auto commands = BrowserWindow::PaletteCommands();
    EXPECT_TRUE(std::any_of(commands.begin(), commands.end(),
                            [](const auto& c) { return c.id == "ask_about_page"; }));
}

constexpr std::string_view kCollectTable =
    "# Grinders\n\n| Source | Price |\n|---|---|\n| [Shop](https://a.test/one) | 189 |\n";

TEST(BrowserWindowPagesTest, CollectTaskOpensACollectionReport) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    window.SetReportPageUrlForTest(std::string(kReportUrl));
    ASSERT_TRUE(window.SetTabAddressForTest(0, 0, "https://a.test/one"));
    EXPECT_FALSE(window.CollectFromTabs("price", {}));                        // nothing to collect
    EXPECT_FALSE(window.CollectFromTabs("  ", {{0, "https://a.test/one"}}));  // no question

    ASSERT_TRUE(window.CollectFromTabs("price", {{0, "https://a.test/one"}}));
    ASSERT_EQ(qw.sent.size(), 1U);
    EXPECT_FALSE(window.agent_queue().tasks()[0].typed);  // Island wrote this request
    EXPECT_NE(qw.sent[0].find("What to collect: price"), std::string::npos);
    EXPECT_NE(qw.sent[0].find("<page_url>https://a.test/one</page_url>"), std::string::npos);
    ASSERT_EQ(window.agent_queue().tasks().size(), 1U);
    EXPECT_EQ(window.agent_queue().tasks()[0].kind, agent::TaskKind::kCollect);

    EXPECT_FALSE(window.CompleteCollect("price", "  \n"));
    ASSERT_TRUE(window.CompleteCollect("price", kCollectTable));
    ASSERT_EQ(window.reports().reports.size(), 1U);
    const ResearchReport& report = window.reports().reports[0];
    EXPECT_EQ(report.kind, "collection");
    EXPECT_EQ(report.question, "price");
    EXPECT_EQ(report.title, "Grinders");
    const Space& space = SpaceAt(window, window.active_space_index());
    EXPECT_EQ(space.tabs().back().startup_url(), std::string(kReportUrl) + "#" + report.id);
}

TEST(BrowserWindowPagesTest, TabsChosenForCollectStayBusyUntilTheTaskEndsAndThenIdleAnew) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    ASSERT_TRUE(window.OpenNewTab("https://x.test/"));
    ASSERT_TRUE(window.SetTabAddressForTest(0, 0, "https://a.test/one"));
    const TabId chosen = window.SleepInputsForTest()[0].id;
    const auto busy = [&window, chosen] {
        for (const TabSleepInput& input : window.SleepInputsForTest()) {
            if (input.id == chosen) return input.agent_busy;
        }
        return false;
    };
    ASSERT_TRUE(window.CollectFromTabs("price", {{0, "https://a.test/one"}}));
    EXPECT_TRUE(busy());  // before the agent has read it

    // A sweep an hour into the task starts the idle time again.
    const auto later = TabSleepPolicy::Clock::now() + std::chrono::hours(1);
    static_cast<void>(window.ExpiredSleepTabs(later));
    window.FinishAgentTurnForTest(true);
    EXPECT_FALSE(busy());

    // Headless tabs have no browser: ask the window's policy about one that has.
    TabSleepInput idle;
    idle.id = chosen;
    idle.has_browser = true;
    const TabSleepPolicy& policy = window.sleep_policy_for_test();
    EXPECT_TRUE(policy.Expired({idle}, later + policy.timeout() - std::chrono::minutes(1)).empty());
    EXPECT_EQ(policy.Expired({idle}, later + policy.timeout()).size(), 1U);
}

TEST(BrowserWindowPagesTest, CollectTakesOnlyChoicesWhoseUrlIsStillThere) {
    const ScopedNoAgentEnv no_env;
    const ScopedAgentCommand command("true");
    QueueWindow qw = MakeQueueWindow();
    BrowserWindow& window = *qw.window;
    ASSERT_TRUE(window.OpenNewTab("https://x.test/"));
    ASSERT_TRUE(window.OpenNewTab("https://y.test/"));
    ASSERT_TRUE(window.OpenNewTab("https://z.test/"));
    // The sheet showed a, b and c at indices 0, 1 and 2 (the first tab is a). Then a closes, so
    // b and c move up.
    ASSERT_TRUE(window.SetTabAddressForTest(0, 0, "https://a.test/"));
    ASSERT_TRUE(window.SetTabAddressForTest(0, 1, "https://b.test/"));
    ASSERT_TRUE(window.SetTabAddressForTest(0, 2, "https://c.test/"));
    ASSERT_TRUE(window.CloseTabAt(0, 0));
    ASSERT_TRUE(window.CollectFromTabs(
        "price", {{0, "https://a.test/"}, {1, "https://b.test/"}, {2, "https://c.test/"}}));
    ASSERT_EQ(window.agent_queue().tasks().size(), 1U);
    const std::string& context = window.agent_queue().tasks()[0].context;
    EXPECT_NE(context.find("https://b.test/"), std::string::npos);
    EXPECT_NE(context.find("https://c.test/"), std::string::npos);
    EXPECT_EQ(context.find("https://a.test/"), std::string::npos);

    // A choice whose tab is gone, with nothing else queued, is refused outright.
    EXPECT_FALSE(window.CollectFromTabs("price", {{0, "https://a.test/"}}));
}

// Reads a whole file and closes it before returning. Windows cannot remove or reliably rewrite a
// file that a test still holds open, so the export test never keeps a stream alive across a
// rewrite or a remove.
std::string ReadWholeFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Deletes the file if present. Non-throwing, so a failed delete shows up as a failed assertion
// instead of an exception that aborts the test.
void RemoveIfPresent(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

TEST(BrowserWindowPagesTest, ExportMessageWritesTheChosenFormat) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetReportPageUrlForTest(std::string(kReportUrl));
    ASSERT_TRUE(window->CompleteCollect("price", kCollectTable));
    const std::string id = window->reports().reports[0].id;
    const std::filesystem::path target =
        std::filesystem::temp_directory_path() / "island_export_test_table.csv";
    RemoveIfPresent(target);
    window->SetExportPathForTest(target);

    SendReport(*window, id, R"({"type":"export","format":"csv"})");
    EXPECT_EQ(ReadWholeFile(target),
              "\xEF\xBB\xBFSource,Source title,Price\r\n"
              "https://a.test/one,Shop,189\r\n");

    SendReport(*window, id, R"({"type":"export","format":"json"})");
    EXPECT_EQ(ReadWholeFile(target),
              R"([{"Source":"https://a.test/one","Source title":"Shop","Price":"189"}])");

    // A report without a table has nothing to export: nothing is written.
    RemoveIfPresent(target);
    window->SetResearchTaskForTest("q");
    window->CompleteResearch(ReportOutcome("# No table\n\nJust prose."));
    const std::string prose_id = window->reports().reports[0].id;
    SendReport(*window, prose_id, R"({"type":"export","format":"csv"})");
    EXPECT_FALSE(std::filesystem::exists(target));
    RemoveIfPresent(target);
}

TEST(BrowserWindowPagesTest, HistoryForgetsOnlyAnAddressThePageWasGiven) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAddressValidatorForTest(
        [](std::string_view text) { return ValidatedAddress{.url = std::string(text)}; });
    EXPECT_EQ(LocalPage::DisplayUrl(LocalPageKind::kHistory), "island://history");
    window->ApplyHistoryList(0, {{.url = "https://a.test/x", .title = "A", .visited_at_ms = 7}},
                             true);
    const std::optional<Value> state = json::Parse(window->HistoryStateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->FindMember("entries")->array_val.size(), 1U);
    EXPECT_TRUE(state->FindMember("has_more")->bool_val);
    // An address the page never received is ignored, and so is opening it.
    const std::string before = window->address_bar_snapshot().display_text;
    window->OnLocalPageMessage(LocalPageKind::kHistory,
                               Value::MakeObject()
                                   .Set("type", Value::String("open"))
                                   .Set("url", Value::String("https://other.test/")));
    EXPECT_EQ(window->address_bar_snapshot().display_text, before);
    window->OnLocalPageMessage(LocalPageKind::kHistory,
                               Value::MakeObject()
                                   .Set("type", Value::String("open"))
                                   .Set("url", Value::String("https://a.test/x")));
    EXPECT_NE(window->address_bar_snapshot().display_text, before);
}

TEST(BrowserWindowPagesTest, OpeningHistoryAgainAsksForTheListAgain) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->OpenHistoryPage();
    window->ToggleInternalPageForSwapTest(LocalPageKind::kHistory);  // shown
    window->ToggleInternalPageForSwapTest(LocalPageKind::kHistory);  // hidden again
    const std::uint64_t before = window->HistoryRequestForTest();
    const std::optional<Value> first = json::Parse(window->HistoryStateJson());

    window->OpenHistoryPage();

    EXPECT_GT(window->HistoryRequestForTest(), before);
    const std::optional<Value> second = json::Parse(window->HistoryStateJson());
    ASSERT_TRUE(first.has_value() && second.has_value());
    EXPECT_GT(second->FindMember("opened")->int_val, first->FindMember("opened")->int_val);
}

constexpr std::int64_t kArchiveStart = 1'700'000'000'000;  // in the past
constexpr std::int64_t kHourMs = 60LL * 60 * 1000;

// Hourly ticks, so the sweep is past its hold and sees no gap. Returns the last time.
std::int64_t SweepFor(BrowserWindow& window, std::int64_t from, int hours) {
    for (int hour = 0; hour <= hours; ++hour) {
        window.SweepArchive(from + hour * kHourMs);
    }
    return from + hours * kHourMs;
}

// A space with one tab of every kind the cleanup must leave alone, and one plain old tab (40).
SessionState ArchiveSession() {
    SessionState saved;
    saved.active_space_id = SpaceId{20};
    SpaceState& space = saved.spaces.emplace_back();
    space.id = SpaceId{20};
    space.name = "Work";
    space.color_argb = 0xFF0090FFU;
    const auto tab = [](std::uint64_t id) {
        return TabState{.id = TabId{id},
                        .url = "https://" + std::to_string(id) + ".test/",
                        .shown_ms = kArchiveStart};
    };
    space.tabs = {tab(30), tab(31), tab(32), tab(33), tab(34), tab(40)};
    space.tabs[0].pinned = true;
    space.tabs[2].group_parent = TabId{31};  // 31 and 32: a research group
    space.tabs[2].group_label = "Branch A";
    space.tabs[3].url.clear();  // the start page
    space.active_tab_id = TabId{34};
    return saved;
}

TEST(TabArchiveWindowTest, ArchivesOnlyThePlainOldTabAndBringsItBack) {
    const island::testing::ScopedDataHome home;
    const auto file = home.home() / "tab_archive.json";
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetTabArchiveFileForTest(file);
    ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
    EXPECT_FALSE(window->SetTabArchiveDays(2));

    std::int64_t now = SweepFor(*window, kArchiveStart, 48);
    EXPECT_TRUE(window->tab_archive().tabs().empty()) << "off by default";

    ASSERT_TRUE(window->SetTabArchiveDays(1));
    window->SweepArchive(now + kHourMs);
    EXPECT_TRUE(window->tab_archive().tabs().empty()) << "an hour to change one's mind";
    window->SweepArchive(now + 2 * kHourMs);
    ASSERT_EQ(window->tab_archive().tabs().size(), 1U);
    EXPECT_EQ(window->tab_archive().tabs()[0].url, "https://40.test/");
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 5U);
    EXPECT_EQ(TabArchive::Load(file).tabs().size(), 1U);
    EXPECT_NE(window->TabOverviewStateForTest().find("https://40.test/"), std::string::npos);

    const std::string entry = std::to_string(window->tab_archive().tabs()[0].id);
    EXPECT_FALSE(window->RestoreArchivedTab("999"));
    ASSERT_TRUE(window->RestoreArchivedTab(entry));
    EXPECT_TRUE(window->tab_archive().tabs().empty());
    EXPECT_TRUE(TabArchive::Load(file).tabs().empty());
    EXPECT_EQ(SpaceAt(*window, 0).tab_count(), 6U);
    EXPECT_EQ(SpaceAt(*window, 0).tabs().back().startup_url(), "https://40.test/");
}

TEST(TabArchiveWindowTest, NothingGoesInTheFirstHourOrRightAfterTheComputerSlept) {
    const island::testing::ScopedDataHome home;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetTabArchiveFileForTest(home.home() / "tab_archive.json");
    ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
    ASSERT_TRUE(window->SetTabArchiveDays(1));
    // A start long after the tab was shown.
    window->SweepArchive(kArchiveStart + 100 * kHourMs);
    window->SweepArchive(kArchiveStart + 100 * kHourMs + 30'000);
    EXPECT_TRUE(window->tab_archive().tabs().empty());
    window->SweepArchive(kArchiveStart + 200 * kHourMs);
    EXPECT_TRUE(window->tab_archive().tabs().empty());
    window->SweepArchive(kArchiveStart + 201 * kHourMs);
    EXPECT_EQ(window->tab_archive().tabs().size(), 1U);
}

TEST(TabArchiveWindowTest, AClockSetBackStartsTheCountAgain) {
    const island::testing::ScopedDataHome home;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetTabArchiveFileForTest(home.home() / "tab_archive.json");
    ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
    ASSERT_TRUE(window->SetTabArchiveDays(1));
    static_cast<void>(SweepFor(*window, kArchiveStart - 100 * kHourMs, 3));
    EXPECT_TRUE(window->tab_archive().tabs().empty());
    EXPECT_EQ(SpaceAt(*window, 0).tabs().back().shown_ms(), kArchiveStart - 100 * kHourMs);
}

TEST(TabArchiveWindowTest, ClearingHistoryAndDeletingTheSpaceEmptyTheArchive) {
    const island::testing::ScopedDataHome home;
    const auto file = home.home() / "tab_archive.json";
    for (const bool delete_space : {false, true}) {
        CefRefPtr<BrowserWindow> window = MakeWindow();
        window->SetTabArchiveFileForTest(file);
        window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
        ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
        ASSERT_TRUE(window->SetTabArchiveDays(1));
        static_cast<void>(SweepFor(*window, kArchiveStart, 25));
        ASSERT_EQ(window->tab_archive().tabs().size(), 1U);
        if (delete_space) {
            window->ExecuteCommand(BrowserCommand::kCloseSpace);
        } else {
            window->HandleSettingsMessageForTest(
                Value::MakeObject().Set("type", Value::String("clear_history")));
        }
        EXPECT_TRUE(window->tab_archive().tabs().empty()) << delete_space;
        EXPECT_TRUE(TabArchive::Load(file).tabs().empty()) << delete_space;
    }
}

TEST(TabArchiveWindowTest, ATabLookedAtBrieflyCountsAsShown) {
    const island::testing::ScopedDataHome home;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
    // Tab 40 is selected and left again at once, with no tick in between.
    ASSERT_TRUE(window->ActivateTabAt(0, 5));
    ASSERT_TRUE(window->ActivateTabAt(0, 4));
    EXPECT_GT(SpaceAt(*window, 0).tabs()[5].shown_ms(), kArchiveStart + 24 * kHourMs);
}

TEST(TabArchiveWindowTest, AFavoriteOnScreenStaysWhileATabIsArchived) {
    const island::testing::ScopedDataHome home;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetTabArchiveFileForTest(home.home() / "tab_archive.json");
    ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
    ASSERT_TRUE(window->SetTabArchiveDays(1));
    const BookmarkResult docs =
        window->AddFavoriteByUrl(std::nullopt, "Docs", "https://docs.test/");
    ASSERT_TRUE(docs.ok());
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, docs.id));
    const std::size_t attaches = window->AttachCountForTest();
    static_cast<void>(SweepFor(*window, kArchiveStart, 25));
    ASSERT_EQ(window->tab_archive().tabs().size(), 1U);
    EXPECT_TRUE(window->displayed_favorite().has_value());
    EXPECT_EQ(window->AttachCountForTest(), attaches);
}

TEST(TabArchiveWindowTest, SplitSoundProjectAndAgentTabsStay) {
    const island::testing::ScopedDataHome home;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetTabArchiveFileForTest(home.home() / "tab_archive.json");
    SessionState saved = ArchiveSession();
    SpaceState& space = saved.spaces[0];
    for (const std::uint64_t id : {41U, 42U, 43U, 44U, 45U}) {
        space.tabs.push_back({.id = TabId{id},
                              .url = "https://" + std::to_string(id) + ".test/",
                              .shown_ms = kArchiveStart});
    }
    space.tabs.back().opened_by_agent = true;  // 45
    // A split is on screen only while one of its two is selected.
    space.split = SplitState{TabId{41}, TabId{42}};
    space.active_tab_id = TabId{41};
    space.tabs[4].pinned = true;  // 34, selected in the other tests
    ASSERT_TRUE(window->RestoreSessionStateForTest(saved));
    window->HandleOverviewMessageForTest(*json::Parse(
        R"({"type":"workspace","action":"save","space_id":"20","original":"","name":"P",)"
        R"("project":true,"notes":"","members":["43"],"reports":[]})"));
    ASSERT_NE(SpaceAt(*window, 0).workspace().ForTab(TabId{43}), nullptr);
    for (Tab& tab : const_cast<Space&>(SpaceAt(*window, 0)).tabs()) {
        if (tab.id() == TabId{44}) tab.SetUnexplainedSound(true);
    }
    window->ShowQueueFixtureForDev();  // an agent task is running
    ASSERT_TRUE(window->SetTabArchiveDays(1));
    static_cast<void>(SweepFor(*window, kArchiveStart, 25));
    ASSERT_EQ(window->tab_archive().tabs().size(), 1U);
    EXPECT_EQ(window->tab_archive().tabs()[0].url, "https://40.test/");
}

TEST(TabArchiveWindowTest, ATabOnACallStaysAndCountsFromTheEndOfTheCall) {
    const island::testing::ScopedDataHome home;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetTabArchiveFileForTest(home.home() / "tab_archive.json");
    ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
    ASSERT_TRUE(window->SetTabArchiveDays(1));
    const auto set_call = [&window](bool on) {
        for (Tab& tab : const_cast<Space&>(SpaceAt(*window, 0)).tabs()) {
            if (tab.id() == TabId{40}) tab.SetCapturing(on);
        }
    };
    const auto archived = [&window] {
        return std::ranges::any_of(window->tab_archive().tabs(), [](const auto& entry) {
            return entry.url == "https://40.test/";
        });
    };
    set_call(true);
    const std::int64_t ended = SweepFor(*window, kArchiveStart, 30);
    EXPECT_FALSE(archived());
    set_call(false);
    static_cast<void>(SweepFor(*window, ended, 23));
    EXPECT_FALSE(archived());
    static_cast<void>(SweepFor(*window, ended + 23 * kHourMs, 2));
    EXPECT_TRUE(archived());
}

TEST(TabArchiveWindowTest, ARenamedTabKeepsItsNameAndLastShowingThroughARestart) {
    const island::testing::ScopedDataHome home;
    SessionState saved = ArchiveSession();
    saved.spaces[0].tabs.back().custom_title = "Read later";
    const auto path = home.home() / "session.json";
    ASSERT_EQ(SessionStore::Save(path, saved), SessionError::kNone);
    const LoadResult loaded = SessionStore::Load(path);
    ASSERT_EQ(loaded.error, SessionError::kNone);

    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->RestoreSessionStateForTest(loaded.state));
    const SessionState built = window->BuildSessionState();
    const TabState& tab = built.spaces[0].tabs.back();
    EXPECT_EQ(tab.custom_title, "Read later");
    EXPECT_EQ(tab.shown_ms, kArchiveStart);
}

TEST(TabArchiveWindowTest, ARenamedTabComesBackWithItsName) {
    const island::testing::ScopedDataHome home;
    CefRefPtr<BrowserWindow> window = MakeWindow();
    const auto path = home.home() / "tab_archive.json";
    window->SetTabArchiveFileForTest(path);
    SessionState saved = ArchiveSession();
    saved.spaces[0].tabs.back().custom_title = "Read later";
    ASSERT_TRUE(window->RestoreSessionStateForTest(saved));
    ASSERT_TRUE(window->SetTabArchiveDays(1));
    static_cast<void>(SweepFor(*window, kArchiveStart, 25));
    ASSERT_EQ(TabArchive::Load(path).tabs().size(), 1U);
    EXPECT_EQ(TabArchive::Load(path).tabs()[0].custom_title, "Read later");
    EXPECT_NE(window->TabOverviewStateForTest().find("\"title\":\"Read later\""),
              std::string::npos);
    EXPECT_NE(window->TabOverviewStateForTest().find("\"page_title\":\"40.test\""),
              std::string::npos);
    const std::string id = std::to_string(window->tab_archive().tabs()[0].id);
    ASSERT_TRUE(window->RestoreArchivedTab(id));
    EXPECT_EQ(SpaceAt(*window, 0).tabs().back().custom_title(), "Read later");
}

TEST(TabArchiveWindowTest, RestoreUsesTheCurrentSpaceWhenItsOwnIsGone) {
    const island::testing::ScopedDataHome home;
    const auto file = home.home() / "tab_archive.json";
    TabArchive before;
    before.Add({.space_id = 999, .url = "https://gone.test/", .title = "Gone", .archived_ms = 1});
    ASSERT_TRUE(before.Save(file));
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetTabArchiveFileForTest(file);
    ASSERT_TRUE(window->RestoreArchivedTab("1"));
    EXPECT_EQ(window->spaces()[window->active_space_index()].tabs().back().startup_url(),
              "https://gone.test/");
    EXPECT_TRUE(window->tab_archive().tabs().empty());
}

TEST(TabArchiveWindowTest, TheLastShowingSurvivesARestart) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->RestoreSessionStateForTest(ArchiveSession()));
    const SessionState saved = window->BuildSessionState();
    ASSERT_FALSE(saved.spaces.empty());
    EXPECT_EQ(saved.spaces[0].tabs.back().shown_ms, kArchiveStart);
}

}  // namespace
}  // namespace island
