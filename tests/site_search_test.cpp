#include "site_search.h"

#include <gtest/gtest.h>

#include <string>
#include <string_view>

namespace island {
namespace {

std::string_view MatchedName(std::string_view typed) {
    const SiteSearchSite* site = MatchSiteSearch(typed);
    return site != nullptr ? site->name : std::string_view();
}

TEST(SiteSearchTest, MatchesNamesShortNamesAndAddresses) {
    EXPECT_EQ(MatchedName("youtube"), "YouTube");
    EXPECT_EQ(MatchedName("yt"), "YouTube");
    EXPECT_EQ(MatchedName("youtube.com"), "YouTube");
    EXPECT_EQ(MatchedName("  GitHub "), "GitHub");
    EXPECT_EQ(MatchedName("Stack Overflow"), "Stack Overflow");
    EXPECT_EQ(MatchedName("habr"), "Habr");
}

TEST(SiteSearchTest, IgnoresCyrillicCase) {
    EXPECT_EQ(MatchedName("Кинопоиск"), "Кинопоиск");
    EXPECT_EQ(MatchedName("КИНОПОИСК"), "Кинопоиск");
    EXPECT_EQ(MatchedName("Ютуб"), "YouTube");
}

TEST(SiteSearchTest, LeavesOtherTextAlone) {
    for (const std::string_view typed :
         {"", "   ", "y", "youtub", "youtube cats", "https://youtube.com/watch", "кино"}) {
        EXPECT_EQ(MatchSiteSearch(typed), nullptr) << typed;
    }
}

TEST(SiteSearchTest, EverySiteIsHttpsAndItsKeywordsFindIt) {
    ASSERT_EQ(SiteSearchSites().size(), 10U);
    for (const SiteSearchSite& site : SiteSearchSites()) {
        EXPECT_TRUE(site.url_prefix.starts_with("https://")) << site.name;
        EXPECT_TRUE(site.url_prefix.ends_with("=")) << site.name;
        ASSERT_FALSE(site.keywords.empty()) << site.name;
        for (const std::string_view keyword : site.keywords) {
            EXPECT_EQ(MatchSiteSearch(keyword), &site) << keyword;
        }
    }
}

TEST(SiteSearchTest, EncodesTheQuery) {
    const SiteSearchSite& youtube = *MatchSiteSearch("yt");
    EXPECT_EQ(BuildSiteSearchUrl(youtube, " cats & dogs ", "en-US"),
              "https://www.youtube.com/results?search_query=cats%20%26%20dogs");
    EXPECT_EQ(BuildSiteSearchUrl(youtube, "кот", "en-US"),
              "https://www.youtube.com/results?search_query=%D0%BA%D0%BE%D1%82");
    EXPECT_EQ(BuildSiteSearchUrl(youtube, "  ", "en-US"), "");
}

TEST(SiteSearchTest, OpensWikipediaInTheSystemLanguageOrEnglish) {
    const SiteSearchSite& wikipedia = *MatchSiteSearch("wiki");
    EXPECT_EQ(BuildSiteSearchUrl(wikipedia, "x", "ru-RU"),
              "https://ru.wikipedia.org/w/index.php?search=x");
    EXPECT_EQ(WikipediaLanguage("zh-Hans-CN"), "zh");
    EXPECT_EQ(WikipediaLanguage("nb_NO.UTF-8"), "no");
    EXPECT_EQ(WikipediaLanguage("de_DE@euro"), "de");
    EXPECT_EQ(WikipediaLanguage("C.UTF-8"), "en");
    EXPECT_EQ(WikipediaLanguage("tlh"), "en");
    EXPECT_EQ(WikipediaLanguage(""), "en");
}

}  // namespace
}  // namespace island
