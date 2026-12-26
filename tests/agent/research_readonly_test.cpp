// The read-only rule of a Research (issue #82).

#include <gtest/gtest.h>

#include <optional>
#include <set>
#include <string>

#include "action_gate.h"
#include "browser_tools.h"
#include "fake_browser_host.h"

namespace island::agent {
namespace {

using json::Value;
using testing::FakeBrowserHost;

ToolResult Use(BrowserToolbox& toolbox, std::string_view name, Value args = Value::MakeObject(),
               AgentCaller caller = AgentCaller::kPanel) {
    std::optional<ToolResult> captured;
    toolbox.Call(name, args, [&](ToolResult result) { captured = std::move(result); }, caller);
    return captured.value_or(ToolResult::Error("no result"));
}

Value Tab(int index) { return Value::MakeObject().Set("tab", Value::Int(index)); }

Value Url(const std::string& url) { return Value::MakeObject().Set("url", Value::String(url)); }

// A host during a Research with one tab the run opened, at index 2. The person's tabs are 0 and 1,
// with everything that would normally let an action through: a trusted site.
struct ResearchFixture {
    FakeBrowserHost host;
    BrowserToolbox toolbox{host};

    ResearchFixture() {
        host.tabs[0].id = 1;
        host.tabs[1].id = 2;
        host.trusted = {"shop.test"};
        host.research_run = 1;
        EXPECT_FALSE(Use(toolbox, "browser_open_tab", Url("https://shop.test/a")).is_error);
        host.calls.clear();
    }

    void QueueLink(const std::string& href, const std::string& text = "Read more",
                   const std::string& raw = "/next", bool download = false) {
        host.QueueScriptResult(
            json::Serialize(Value::MakeObject()
                                .Set("ok", Value::Bool(true))
                                .Set("link", Value::Bool(true))
                                .Set("raw", Value::String(raw))
                                .Set("href", Value::String(href))
                                .Set("page", Value::String("https://shop.test/a"))
                                .Set("download", Value::Bool(download))
                                .Set("text", Value::String(text))));
    }

    Value Click() const { return Tab(2).Set("ref", Value::Int(1)); }
};

TEST(ResearchReadOnly, RefusesEveryToolThatChangesSomething) {
    ResearchFixture f;
    for (const char* name : {"page_type", "page_press_key", "page_evaluate", "browser_add_bookmark",
                             "browser_remove_bookmark", "browser_add_favorite",
                             "browser_remove_favorite", "browser_switch_space", "browser_new_space",
                             "browser_pin_tab", "browser_toggle_split", "browser_toggle_sidebar"}) {
        const ToolResult result = Use(f.toolbox, name, Tab(2));
        EXPECT_TRUE(result.is_error) << name;
        EXPECT_NE(result.content[0].text.find("Research only reads"), std::string::npos) << name;
    }
    EXPECT_TRUE(f.host.calls.empty());
    EXPECT_TRUE(f.host.devtools.empty());
    EXPECT_TRUE(f.host.confirmations.empty());
    EXPECT_EQ(f.host.refusals.size(), 1U);  // the person is told once per run
}

TEST(ResearchReadOnly, ReadsAndScrollsAnyTab) {
    ResearchFixture f;
    f.host.QueueScriptResult(R"({"text":""})");
    f.host.QueueScriptResult(R"({"y":0})");
    EXPECT_FALSE(Use(f.toolbox, "page_read", Tab(0)).is_error);
    EXPECT_FALSE(
        Use(f.toolbox, "page_scroll", Tab(0).Set("direction", Value::String("down"))).is_error);
    EXPECT_FALSE(Use(f.toolbox, "browser_list_tabs").is_error);
}

TEST(ResearchReadOnly, ChangesPagesOnlyInItsOwnTabs) {
    ResearchFixture f;
    for (const char* name : {"browser_navigate", "browser_close_tab", "page_click"}) {
        EXPECT_TRUE(
            Use(f.toolbox, name,
                Tab(0).Set("url", Value::String("https://b.test/")).Set("ref", Value::Int(1)))
                .is_error)
            << name;
    }
    // Back, forward and reload act on the default tab, which is the person's here.
    EXPECT_TRUE(Use(f.toolbox, "browser_reload").is_error);
    EXPECT_TRUE(f.host.calls.empty());
    EXPECT_FALSE(
        Use(f.toolbox, "browser_navigate", Tab(2).Set("url", Value::String("https://b.test/")))
            .is_error);
    EXPECT_EQ(f.host.calls, (std::vector<std::string>{"navigate:2:https://b.test/"}));
}

TEST(ResearchReadOnly, ActivatesItsTabsOnlyWhileTheirSpaceIsOnScreen) {
    ResearchFixture f;
    EXPECT_TRUE(Use(f.toolbox, "browser_activate_tab", Tab(0)).is_error);
    EXPECT_FALSE(Use(f.toolbox, "browser_activate_tab", Tab(2)).is_error);
    f.host.viewing_agent_space = false;
    EXPECT_TRUE(Use(f.toolbox, "browser_activate_tab", Tab(2)).is_error);
}

TEST(ResearchReadOnly, FollowsAPlainLinkAsANavigation) {
    ResearchFixture f;
    f.QueueLink("https://shop.test/reviews");
    EXPECT_FALSE(Use(f.toolbox, "page_click", f.Click()).is_error);
    EXPECT_EQ(f.host.calls, (std::vector<std::string>{"navigate:2:https://shop.test/reviews"}));
    // No mouse event reaches the page, and the one script had no user gesture.
    ASSERT_EQ(f.host.devtools.size(), 1U);
    EXPECT_FALSE(f.host.devtools[0].params.BoolOr("userGesture", true));
}

TEST(ResearchReadOnly, RefusesOtherClicks) {
    ResearchFixture f;
    f.host.QueueScriptResult(R"({"ok":true,"link":false,"text":"Buy now"})");
    EXPECT_TRUE(Use(f.toolbox, "page_click", f.Click()).is_error);
    EXPECT_EQ(f.host.refusals,
              (std::vector<std::string>{"Research only reads, so Island refused to click "
                                        "\"Buy now\"."}));
    f.QueueLink("https://shop.test/file.zip", "Get", "/file.zip", /*download=*/true);
    EXPECT_TRUE(Use(f.toolbox, "page_click", f.Click()).is_error);
    f.QueueLink("https://shop.test/a#more", "More", "#more");
    EXPECT_TRUE(Use(f.toolbox, "page_click", f.Click()).is_error);
    f.QueueLink("javascript:buy()", "More", "javascript:buy()");
    EXPECT_TRUE(Use(f.toolbox, "page_click", f.Click()).is_error);
    f.QueueLink("https://shop.test/item/7", "Delete \xE2\x86\x92");
    EXPECT_TRUE(Use(f.toolbox, "page_click", f.Click()).is_error);
    // The refused address stays refused however it is asked for.
    EXPECT_TRUE(Use(f.toolbox, "browser_open_tab", Url("https://shop.test/item/7")).is_error);
    EXPECT_TRUE(f.host.calls.empty());
    // A longer label with such a word in it is an ordinary link.
    f.QueueLink("https://books.test/2026", "Best book of 2026");
    EXPECT_FALSE(Use(f.toolbox, "page_click", f.Click()).is_error);
}

TEST(ResearchReadOnly, RefusesAddressesThatChangeSomething) {
    ResearchFixture f;
    for (const char* url : {"https://a.test/logout", "https://a.test/account/delete",
                            "https://a.test/x?action=delete", "https://a.test/n?unsubscribe=1",
                            "https://a.test/%6Cogout"}) {
        EXPECT_TRUE(Use(f.toolbox, "browser_open_tab", Url(url)).is_error) << url;
        EXPECT_TRUE(
            Use(f.toolbox, "browser_navigate", Tab(2).Set("url", Value::String(url))).is_error)
            << url;
    }
    EXPECT_TRUE(f.host.calls.empty());
    for (const char* url : {"https://a.test/search?q=delete", "https://a.test/how-to-delete-files",
                            "https://a.test/removed-scenes", "https://a.test/#/logout"}) {
        EXPECT_FALSE(Use(f.toolbox, "browser_open_tab", Url(url)).is_error) << url;
    }
}

TEST(ResearchReadOnly, ANewRunForgetsTheTabsOfTheLast) {
    ResearchFixture f;
    f.host.research_run = 2;
    EXPECT_TRUE(Use(f.toolbox, "browser_close_tab", Tab(2)).is_error);
    // The same run again, as for "Retry this step" or a late call after Stop, keeps the rule.
    EXPECT_TRUE(Use(f.toolbox, "page_type", Tab(0)).is_error);
}

TEST(ResearchReadOnly, AppliesToACardAnsweredAfterItStarts) {
    FakeBrowserHost host;
    host.tabs[0].id = 1;
    host.defer_confirmations = true;
    BrowserToolbox toolbox(host);
    std::optional<ToolResult> result;
    toolbox.Call(
        "browser_add_bookmark", Value::MakeObject().Set("url", Value::String("https://a.test/")),
        [&](ToolResult value) { result = std::move(value); }, AgentCaller::kPanel);
    ASSERT_EQ(host.confirmations.size(), 1U);
    host.research_run = 1;
    host.AnswerNext(ConfirmationAnswer::kAllowOnce);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result->is_error);
    for (const std::string& call : host.calls) EXPECT_FALSE(call.starts_with("add_")) << call;
}

TEST(ResearchReadOnly, OutsideClientsKeepTheirRulesButNotTheRunsTabs) {
    ResearchFixture f;
    EXPECT_TRUE(Use(f.toolbox, "browser_close_tab", Tab(2), AgentCaller::kOutside).is_error);
    EXPECT_FALSE(Use(f.toolbox, "browser_pin_tab", Tab(0), AgentCaller::kOutside).is_error);
    EXPECT_FALSE(Use(f.toolbox, "browser_switch_space",
                     Value::MakeObject().Set("space", Value::Int(1)), AgentCaller::kOutside)
                     .is_error);
}

TEST(ResearchReadOnly, AllowsOnlyTheListedTools) {
    const std::set<std::string> allowed = {"browser_list_tabs",      "browser_list_spaces",
                                           "browser_list_bookmarks", "browser_list_favorites",
                                           "browser_open_tab",       "browser_navigate",
                                           "browser_back",           "browser_forward",
                                           "browser_reload",         "browser_activate_tab",
                                           "browser_close_tab",      "page_read",
                                           "page_snapshot",          "page_scroll",
                                           "page_screenshot",        "page_click"};
    ResearchFixture f;
    for (const ToolDefinition& tool : f.toolbox.definitions()) {
        const ToolResult result = Use(f.toolbox, tool.name, Tab(2));
        const bool not_used = result.is_error && result.content[0].text.find(
                                                     "does not use this tool") != std::string::npos;
        EXPECT_EQ(not_used, !allowed.contains(tool.name)) << tool.name;
    }
}

TEST(ResearchReadOnly, JudgesHistoryToolsByTheDefaultTab) {
    ResearchFixture f;  // the default tab is the person's
    for (const char* name : {"browser_back", "browser_forward", "browser_reload"}) {
        EXPECT_TRUE(Use(f.toolbox, name, Tab(2)).is_error) << name;
    }
    EXPECT_TRUE(f.host.calls.empty());
    for (auto& tab : f.host.tabs) tab.active = tab.id == 102;
    for (const char* name : {"browser_back", "browser_forward", "browser_reload"}) {
        EXPECT_TRUE(Use(f.toolbox, name, Tab(0), AgentCaller::kOutside).is_error) << name;
        EXPECT_FALSE(Use(f.toolbox, name, Tab(0)).is_error) << name;
    }
}

TEST(ResearchReadOnly, TreatsAFragmentAsTheSameAddress) {
    ResearchFixture f;
    f.QueueLink("https://shop.test/item/7", "Delete");
    EXPECT_TRUE(Use(f.toolbox, "page_click", f.Click()).is_error);
    EXPECT_TRUE(Use(f.toolbox, "browser_open_tab", Url("https://shop.test/item/7#x")).is_error);
}

TEST(ResearchReadOnly, ReadsANullTabAsTheDefaultTab) {
    ResearchFixture f;
    for (auto& tab : f.host.tabs) tab.active = tab.id == 102;
    f.QueueLink("https://shop.test/reviews");
    EXPECT_FALSE(Use(f.toolbox, "page_click",
                     Value::MakeObject().Set("tab", Value()).Set("ref", Value::Int(1)))
                     .is_error);
}

TEST(ResearchReadOnly, ClipsPageTextInItsOwnLine) {
    ResearchFixture f;
    f.host.QueueScriptResult(R"({"ok":true,"link":false,"text":")" + std::string(200, 'a') +
                             R"("})");
    EXPECT_TRUE(Use(f.toolbox, "page_click", f.Click()).is_error);
    ASSERT_EQ(f.host.refusals.size(), 1U);
    EXPECT_LT(f.host.refusals[0].size(), 120U);
}

TEST(ResearchReadOnly, KnowsMoreLabelsAndAddresses) {
    for (const char* label : {"Log out", "Sign out", "Buy now", "Add to cart", "Delete account",
                              "\xD0\x92\xD1\x8B\xD0\xB9\xD1\x82\xD0\xB8"}) {
        EXPECT_TRUE(IsConsequentialLabel(label)) << label;
    }
    for (const char* label :
         {"How to delete account data", "Why we log out users", "Buy now, pay later: a study"}) {
        EXPECT_FALSE(IsConsequentialLabel(label)) << label;
    }
    for (const char* url : {"https://a.test/logout.php", "https://a.test/signoff",
                            "https://a.test/delete-account", "https://a.test/?add-to-cart=7"}) {
        EXPECT_TRUE(IsStateChangingAddress(url)) << url;
    }
    for (const char* url :
         {"https://a.test/blog/how-to-delete-account",
          "https://a.test/articles/add-to-cart-design.html", "https://a.test/signoff-meetings"}) {
        EXPECT_FALSE(IsStateChangingAddress(url)) << url;
    }
}

TEST(ResearchReadOnly, CancelsDownloadsFromItsTabsAndSaysSo) {
    ResearchFixture f;
    EXPECT_FALSE(f.toolbox.CancelsResearchDownload(1, "a.bin"));  // the person's tab
    EXPECT_TRUE(f.toolbox.CancelsResearchDownload(102, "a.bin"));
    EXPECT_TRUE(f.toolbox.CancelsResearchDownload(102, "a.bin"));
    EXPECT_EQ(f.host.refusals.size(), 1U);
    const ToolResult next = Use(f.toolbox, "browser_list_tabs");
    ASSERT_EQ(next.content.size(), 2U);
    EXPECT_NE(next.content[1].text.find("cancelled a download"), std::string::npos);
    EXPECT_EQ(Use(f.toolbox, "browser_list_tabs").content.size(), 1U);
    f.host.research_run = 0;
    EXPECT_FALSE(f.toolbox.CancelsResearchDownload(102, "a.bin"));
}

TEST(ResearchReadOnly, CancelsADownloadWithNoTabAndNamesOnlyAFew) {
    ResearchFixture f;
    for (int i = 0; i < 6; ++i) {
        EXPECT_TRUE(f.toolbox.CancelsResearchDownload(std::nullopt, std::to_string(i) + ".bin"));
    }
    ASSERT_EQ(f.host.refusals.size(), 4U);
    EXPECT_EQ(f.host.refusals[3], "Research only reads, so Island cancelled more downloads.");
}

TEST(ResearchReadOnly, IsOffOutsideAResearch) {
    FakeBrowserHost host;
    BrowserToolbox toolbox(host);
    EXPECT_FALSE(Use(toolbox, "browser_open_tab", Url("https://a.test/logout")).is_error);
    EXPECT_FALSE(Use(toolbox, "browser_pin_tab", Tab(0)).is_error);
    EXPECT_TRUE(host.refusals.empty());
}

}  // namespace
}  // namespace island::agent
