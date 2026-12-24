#include "address_suggestions.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace island {
namespace {

AddressSuggestion Row(SuggestionKind kind, std::string url, std::string title = "") {
    return {.kind = kind, .title = std::move(title), .url = std::move(url)};
}

std::vector<std::string> Urls(const std::vector<AddressSuggestion>& rows) {
    std::vector<std::string> urls;
    for (const AddressSuggestion& row : rows) {
        urls.push_back(row.url);
    }
    return urls;
}

TEST(SuggestionDisplayUrlTest, DropsSchemeWwwAndLoneSlash) {
    EXPECT_EQ(SuggestionDisplayUrl("https://www.example.test/"), "example.test");
    EXPECT_EQ(SuggestionDisplayUrl("HTTP://example.test/a/"), "example.test/a/");
    EXPECT_EQ(SuggestionDisplayUrl("https://docs.test/a?q=1"), "docs.test/a?q=1");
}

TEST(RankAddressSuggestionsTest, AnEmptyOrBlankQueryListsNothing) {
    const std::vector<AddressSuggestion> candidates = {
        Row(SuggestionKind::kHistory, "https://example.test/")};
    EXPECT_TRUE(RankAddressSuggestions("", candidates).empty());
    EXPECT_TRUE(RankAddressSuggestions("  ", candidates).empty());
}

TEST(RankAddressSuggestionsTest, MatchesStartsOfWordsButNotScatteredLetters) {
    const std::vector<AddressSuggestion> candidates = {
        Row(SuggestionKind::kHistory, "https://github.test/island", "Island browser")};
    EXPECT_EQ(RankAddressSuggestions("git", candidates).size(), 1U);
    EXPECT_EQ(RankAddressSuggestions("brow", candidates).size(), 1U);
    EXPECT_EQ(RankAddressSuggestions("isl brow", candidates).size(), 1U);
    EXPECT_EQ(RankAddressSuggestions("https://git", candidates).size(), 1U);
    EXPECT_TRUE(RankAddressSuggestions("hub", candidates).empty());
    EXPECT_TRUE(RankAddressSuggestions("gtb", candidates).empty());
    EXPECT_TRUE(RankAddressSuggestions("isl nothing", candidates).empty());
}

TEST(RankAddressSuggestionsTest, AStartMatchBeatsAPreferredKindThatMatchesInside) {
    const std::vector<AddressSuggestion> candidates = {
        Row(SuggestionKind::kTab, "https://one.test/news"),
        Row(SuggestionKind::kHistory, "https://news.test/")};
    EXPECT_EQ(Urls(RankAddressSuggestions("news", candidates)),
              (std::vector<std::string>{"https://news.test/", "https://one.test/news"}));
}

TEST(RankAddressSuggestionsTest, KindThenInputOrderBreakTies) {
    const std::vector<AddressSuggestion> candidates = {
        Row(SuggestionKind::kHistory, "https://docs.test/history"),
        Row(SuggestionKind::kBookmark, "https://docs.test/bookmark"),
        Row(SuggestionKind::kHistory, "https://docs.test/older"),
        Row(SuggestionKind::kFavorite, "https://docs.test/favorite"),
        Row(SuggestionKind::kTab, "https://docs.test/tab")};
    EXPECT_EQ(Urls(RankAddressSuggestions("docs", candidates)),
              (std::vector<std::string>{"https://docs.test/tab", "https://docs.test/favorite",
                                        "https://docs.test/bookmark", "https://docs.test/history",
                                        "https://docs.test/older"}));
}

TEST(RankAddressSuggestionsTest, OneRowPerPageAsItsPreferredKind) {
    const std::vector<AddressSuggestion> candidates = {
        Row(SuggestionKind::kHistory, "https://Docs.test/a", "Guide"),
        Row(SuggestionKind::kBookmark, "https://docs.test/a/", "Saved"),
        Row(SuggestionKind::kTab, "https://docs.test/a#part", "Open")};
    const std::vector<AddressSuggestion> rows = RankAddressSuggestions("docs", candidates);
    ASSERT_EQ(rows.size(), 1U);
    EXPECT_EQ(rows[0].kind, SuggestionKind::kTab);
    // Only the history copy has this title; the open tab is still what is offered.
    const std::vector<AddressSuggestion> by_title = RankAddressSuggestions("guide", candidates);
    ASSERT_EQ(by_title.size(), 1U);
    EXPECT_EQ(by_title[0].kind, SuggestionKind::kHistory);
}

TEST(RankAddressSuggestionsTest, ListsOnlyWebPagesWithoutCredentialsUpToTheLimit) {
    std::vector<AddressSuggestion> candidates = {
        Row(SuggestionKind::kTab, "data:text/html,site"),
        Row(SuggestionKind::kBookmark, "file:///site"),
        Row(SuggestionKind::kHistory, "https://user:secret@site.test/")};
    EXPECT_TRUE(RankAddressSuggestions("site", candidates).empty());
    for (int index = 0; index < 10; ++index) {
        candidates.push_back(
            Row(SuggestionKind::kHistory, "https://site.test/" + std::to_string(index)));
    }
    EXPECT_EQ(RankAddressSuggestions("site", candidates).size(), kAddressSuggestionLimit);
}

TEST(AddressSuggestionListTest, ArrowsPassThroughNothingHighlighted) {
    AddressSuggestionList list;
    list.Move(1);
    EXPECT_FALSE(list.highlighted().has_value());
    list.SetRows({Row(SuggestionKind::kHistory, "https://a.test/"),
                  Row(SuggestionKind::kHistory, "https://b.test/")});
    EXPECT_FALSE(list.highlighted().has_value());
    list.Move(1);
    EXPECT_EQ(list.highlighted(), 0U);
    list.Move(1);
    EXPECT_EQ(list.highlighted(), 1U);
    list.Move(1);
    EXPECT_FALSE(list.highlighted().has_value());
    list.Move(-1);
    EXPECT_EQ(list.highlighted(), 1U);
}

TEST(AddressSuggestionListTest, NewRowsKeepTheHighlightOnTheSameAddress) {
    AddressSuggestionList list;
    list.SetRows({Row(SuggestionKind::kHistory, "https://a.test/"),
                  Row(SuggestionKind::kHistory, "https://b.test/")});
    list.Highlight(1);
    list.SetRows({Row(SuggestionKind::kTab, "https://b.test/")});
    EXPECT_EQ(list.highlighted(), 0U);
    list.SetRows({Row(SuggestionKind::kTab, "https://c.test/")});
    EXPECT_FALSE(list.highlighted().has_value());
}

TEST(SuggestionCardTest, HangsUnderTheFieldAndStaysInTheWindow) {
    const DipRect wide =
        SuggestionCardBounds({.x = 300, .y = 10, .width = 600, .height = 30}, 1200, 3);
    EXPECT_EQ(wide.x, 300);
    EXPECT_EQ(wide.y, 40 + kSuggestionGapDip);
    EXPECT_EQ(wide.width, 600);
    EXPECT_EQ(wide.height, 3 * kSuggestionRowHeightDip + 2 * kSuggestionPaddingDip);
    // The sidebar looks have a narrow field near the left edge.
    const DipRect narrow =
        SuggestionCardBounds({.x = 12, .y = 40, .width = 260, .height = 32}, 1200, 1);
    EXPECT_EQ(narrow.width, kSuggestionMinWidthDip);
    EXPECT_EQ(narrow.x, kSuggestionGapDip);
    const DipRect right =
        SuggestionCardBounds({.x = 928, .y = 40, .width = 260, .height = 32}, 1200, 1);
    EXPECT_EQ(right.x + right.width, 1200 - kSuggestionGapDip);
}

TEST(SuggestionCardTest, FindsTheRowUnderAPoint) {
    const DipRect card = {.x = 100,
                          .y = 50,
                          .width = 440,
                          .height = 2 * kSuggestionRowHeightDip + 2 * kSuggestionPaddingDip};
    const int first = card.y + kSuggestionPaddingDip;
    EXPECT_EQ(SuggestionRowAt(card, 2, 110, first), 0U);
    EXPECT_EQ(SuggestionRowAt(card, 2, 110, first + kSuggestionRowHeightDip), 1U);
    EXPECT_FALSE(SuggestionRowAt(card, 2, 110, card.y).has_value());
    EXPECT_FALSE(SuggestionRowAt(card, 2, 110, card.y + card.height - 1).has_value());
    EXPECT_FALSE(SuggestionRowAt(card, 2, 99, first).has_value());
    EXPECT_TRUE(SuggestionCardContains(card, 110, card.y));
}

TEST(ClipSuggestionTextTest, CutsOnCodePointBoundaries) {
    EXPECT_EQ(ClipSuggestionText("abc", 3), "abc");
    EXPECT_EQ(ClipSuggestionText("abcd", 3), "ab…");
    EXPECT_EQ(ClipSuggestionText("привет", 4), "при…");
}

}  // namespace
}  // namespace island
