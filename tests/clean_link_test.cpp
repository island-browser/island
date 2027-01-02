#include "clean_link.h"

#include <gtest/gtest.h>

#include <string>
#include <string_view>

namespace island {
namespace {

TEST(CleanLinkTest, GivenNoTrackingParameterWhenCleanedThenTheUrlIsUnchanged) {
    for (const std::string_view url :
         {"https://example.test/", "https://example.test/a?b=1&c=2#frag", "https://example.test/?",
          "https://example.test/?&", "https://example.test/?a", "https://example.test/?utmost=1",
          "https://example.test/?fbclidx=1"}) {
        EXPECT_EQ(CleanTrackingParameters(url), std::string(url)) << url;
    }
}

TEST(CleanLinkTest, GivenKnownLabelsWhenCleanedThenOnlyThoseAreRemoved) {
    EXPECT_EQ(CleanTrackingParameters("https://example.test/p?utm_source=a&id=7&utm_medium=b"),
              "https://example.test/p?id=7");
    EXPECT_EQ(CleanTrackingParameters("https://example.test/?fbclid=abc"), "https://example.test/");
    EXPECT_EQ(CleanTrackingParameters("https://example.test/?gclid=1&dclid=2&msclkid=3"),
              "https://example.test/");
    EXPECT_EQ(CleanTrackingParameters("https://example.test/?yclid=1&mc_eid=2&igshid=3&x=y"),
              "https://example.test/?x=y");
}

TEST(CleanLinkTest, GivenMixedCaseNamesWhenCleanedThenTheyAreMatchedWithoutCase) {
    EXPECT_EQ(CleanTrackingParameters("https://example.test/?UTM_Source=a&Fbclid=b&q=1"),
              "https://example.test/?q=1");
}

TEST(CleanLinkTest, GivenRepeatedOrEncodedValuesWhenCleanedThenOtherParametersKeepTheirText) {
    EXPECT_EQ(CleanTrackingParameters("https://example.test/s?q=a%20b&utm_campaign=x&q=c%2Fd"),
              "https://example.test/s?q=a%20b&q=c%2Fd");
    EXPECT_EQ(CleanTrackingParameters("https://example.test/?a=&utm_id=&b"),
              "https://example.test/?a=&b");
}

TEST(CleanLinkTest, GivenAFragmentWhenCleanedThenItIsKept) {
    EXPECT_EQ(CleanTrackingParameters("https://example.test/p?utm_source=a#sec?utm_x=1"),
              "https://example.test/p#sec?utm_x=1");
    EXPECT_EQ(CleanTrackingParameters("https://example.test/p#top?fbclid=1"),
              "https://example.test/p#top?fbclid=1");
}

TEST(CleanLinkTest, GivenOnlyTrackingParametersWhenCleanedThenTheQuestionMarkGoes) {
    EXPECT_EQ(CleanTrackingParameters("https://example.test/p?utm_a=1&utm_b=2#x"),
              "https://example.test/p#x");
}

}  // namespace
}  // namespace island
