#include "site_requests.h"

#include <gtest/gtest.h>

namespace island {
namespace {

SiteRequest Password(int browser, const std::string& realm = "Members") {
    SiteRequest request;
    request.browser_id = browser;
    request.host = "example.com";
    request.port = 443;
    request.encrypted = true;
    request.realm = realm;
    return request;
}

TEST(SiteRequestsTest, OnlyPlainMailAndTelLinksLeaveIsland) {
    EXPECT_TRUE(IsExternalAppLink("mailto:a@example.com?subject=Hi%20there"));
    EXPECT_TRUE(IsExternalAppLink("TEL:+1234567"));
    EXPECT_FALSE(IsExternalAppLink("mailto:"));
    EXPECT_FALSE(IsExternalAppLink("tel:1 2"));
    EXPECT_FALSE(IsExternalAppLink("mailto:a@example.com\"&calc"));
    EXPECT_FALSE(IsExternalAppLink("mailto:a\\b"));
    EXPECT_FALSE(IsExternalAppLink("file:///etc/passwd"));
    EXPECT_FALSE(IsExternalAppLink("slack://open"));
    EXPECT_FALSE(IsExternalAppLink("mailto:" + std::string(3000, 'a')));
}

TEST(SiteRequestsTest, OriginsIgnoreCaseUserInfoAndDefaultPorts) {
    EXPECT_EQ(WebOrigin("HTTPS://User:pw@Example.com:443/a?b"), "https://example.com");
    EXPECT_EQ(WebOrigin("http://example.com:8080"), "http://example.com:8080");
    EXPECT_EQ(WebOrigin("https://example.com#x@evil.test"), "https://example.com");
    EXPECT_EQ(WebOrigin("data:text/html,x"), "");
}

TEST(SiteRequestsTest, SiteTextCannotReorderOrBreakTheCard) {
    EXPECT_EQ(CardLine("a\nb\u202Ec\u2066d", 20), "a bcd");
    EXPECT_EQ(CardLine("\u0436\u0436\u0436", 3), "\u0436\u2026");
}

TEST(SiteRequestsTest, TheCardKeepsTheRegisteredDomainAndWarnsOfPlainHttp) {
    SiteRequest request = Password(1);
    request.host = "login.example.com.a-very-long-tail.attacker.test";
    request.encrypted = false;
    const SiteCardText text = MakeSiteCardText(request);
    EXPECT_NE(text.title.find("attacker.test:443"), std::string::npos);
    EXPECT_EQ(text.title.find("login.example"), std::string::npos);
    EXPECT_EQ(text.warning, "The password is sent without encryption.");
}

TEST(PendingSiteRequestTest, TheSameQuestionSharesOneAnswerAndAnotherIsTurnedAway) {
    PendingSiteRequest pending;
    int yes = 0;
    const auto count = [&yes](const SiteAnswer& answer) { yes += answer.confirmed ? 1 : 0; };
    EXPECT_EQ(pending.Add(Password(1), count), PendingSiteRequest::Offer::kShow);
    EXPECT_EQ(pending.Add(Password(1), count), PendingSiteRequest::Offer::kJoined);
    EXPECT_EQ(pending.Add(Password(1, "Other"), count), PendingSiteRequest::Offer::kBusy);
    EXPECT_EQ(pending.Add(Password(2), count), PendingSiteRequest::Offer::kBusy);
    pending.Answer({.confirmed = true});
    EXPECT_EQ(yes, 2);
    EXPECT_FALSE(pending.request().has_value());
}

TEST(PendingSiteRequestTest, ALinkIsAskedEveryTimeAndOnlyItsPageCanDropIt) {
    PendingSiteRequest pending;
    SiteRequest link;
    link.kind = SiteRequest::Kind::kExternalLink;
    link.browser_id = 7;
    link.url = "tel:1";
    int answers = 0;
    const auto count = [&answers](const SiteAnswer& answer) {
        EXPECT_FALSE(answer.confirmed);
        ++answers;
    };
    EXPECT_EQ(pending.Add(link, count), PendingSiteRequest::Offer::kShow);
    EXPECT_EQ(pending.Add(link, count), PendingSiteRequest::Offer::kBusy);
    pending.Drop(8);
    EXPECT_EQ(answers, 0);
    pending.Drop(7);
    EXPECT_EQ(answers, 1);
}

}  // namespace
}  // namespace island
