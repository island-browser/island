#include "site_requests.h"

#include <gtest/gtest.h>

#include <string>

#include "page_dialog.h"

namespace island {
namespace {

PageDialog Password(const std::string& realm = "Members",
                    const std::string& origin = "https://example.com") {
    PageDialog dialog;
    dialog.kind = PageDialogKind::kPassword;
    dialog.origin = origin;
    dialog.message = realm;
    return dialog;
}

PageDialog Link() {
    PageDialog dialog;
    dialog.kind = PageDialogKind::kOpenLink;
    dialog.origin = "https://example.com";
    dialog.message = "tel:1";
    return dialog;
}

std::string Joined(const PageDialog& dialog) {
    const PageDialogText text = MakePageDialogText(dialog);
    std::string all = text.title;
    for (const std::string& line : text.lines) {
        all += "|" + line;
    }
    return all;
}

TEST(SiteRequestsTest, OnlyPlainMailAndTelLinksAreHandedOver) {
    EXPECT_EQ(AppLinkToOpen("TEL:+1234567"), "TEL:+1234567");
    EXPECT_FALSE(AppLinkToOpen("mailto:"));
    EXPECT_FALSE(AppLinkToOpen("tel:1 2"));
    EXPECT_FALSE(AppLinkToOpen("mailto:a@example.com\"b"));
    EXPECT_FALSE(AppLinkToOpen("mailto:a\\b"));
    EXPECT_FALSE(AppLinkToOpen("file:///etc/hosts"));
    EXPECT_FALSE(AppLinkToOpen("slack://open"));
    EXPECT_FALSE(AppLinkToOpen("mailto:" + std::string(3000, 'a')));
}

TEST(SiteRequestsTest, AMailLinkKeepsOnlyTheFieldsOfAMessage) {
    EXPECT_EQ(AppLinkToOpen("mailto:a@example.com?subject=Hi%20there&body=x&CC=b@example.com"),
              "mailto:a@example.com?subject=Hi%20there&body=x&CC=b@example.com");
    EXPECT_EQ(AppLinkToOpen("mailto:a@example.com?attach=%2Ftmp%2Fx&subject=s&x-other=1"),
              "mailto:a@example.com?subject=s");
    EXPECT_EQ(AppLinkToOpen("mailto:a@example.com?attachment=x"), "mailto:a@example.com");
}

TEST(SiteRequestsTest, OriginsIgnoreCaseUserNamesAndDefaultPorts) {
    EXPECT_EQ(WebOrigin("HTTPS://User:pw@Example.com:443/a?b"), "https://example.com");
    EXPECT_EQ(WebOrigin("http://example.com:8080"), "http://example.com:8080");
    EXPECT_EQ(WebOrigin("data:text/html,x"), "");
}

TEST(SiteRequestsTest, SiteTextCannotReorderOrBreakALine) {
    EXPECT_EQ(CardLine("a\nb\u202Ec\u2066d", 20), "abcd");
    EXPECT_EQ(CardLine("\u0436\u0436\u0436", 2), "\u0436\u0436\u2026");
}

TEST(SiteRequestsTest, TheCardsNameTheSiteOnItsOwnLineAndKeepItsEnd) {
    PageDialog password = Password("Staff", "http://login.a-very-long-subdomain-name.example.org");
    EXPECT_NE(Joined(password).find("example.org asks for a password."), std::string::npos);
    EXPECT_EQ(Joined(password).find("login."), std::string::npos);
    EXPECT_NE(Joined(password).find("sent without encryption"), std::string::npos);
    EXPECT_EQ(Joined(password).find("Wrong"), std::string::npos);
    password.proxy = true;
    password.retry = true;
    password.origin = "proxy://proxy.example:3128";
    EXPECT_NE(Joined(password).find("proxy.example:3128"), std::string::npos);
    EXPECT_NE(Joined(password).find("may receive it without encryption"), std::string::npos);
    EXPECT_NE(Joined(password).find("Wrong name or password."), std::string::npos);
    EXPECT_NE(Joined(Link()).find("|Asked by example.com|tel:1"), std::string::npos);
}

TEST(SiteRequestsTest, ADroppedReplyAnswersNo) {
    std::string log;
    const auto record = [&log](bool ok, const std::string&) { log += ok ? "yes;" : "no;"; };
    {
        CefRefPtr<SiteReply> reply = new SiteReply(record);
        reply->Add(record);
    }
    EXPECT_EQ(log, "no;no;");
    CefRefPtr<SiteReply> answered = new SiteReply(record);
    answered->Continue(true, CefString());
    answered = nullptr;
    EXPECT_EQ(log, "no;no;yes;");
}

class SiteQuestionsTest : public testing::Test {
  protected:
    bool Ask(int browser, PageDialog dialog) {
        return dialogs_.Ask(browser, std::move(dialog), new SiteReply([this](bool ok, const auto&) {
                                log_ += ok ? "yes;" : "no;";
                            }));
    }
    void Answer(bool ok) {
        ASSERT_TRUE(dialogs_.Answer(1, dialogs_.Pending(1)->serial, ok, "", false));
    }
    // A reply still waiting writes here when the queue goes.
    std::string log_;
    PageDialogs dialogs_;
};

TEST_F(SiteQuestionsTest, OneAtATimeAndNoneAfterCancelUntilThePersonMoves) {
    EXPECT_TRUE(Ask(1, Password()));
    EXPECT_FALSE(Ask(1, Link()));
    Answer(false);
    EXPECT_FALSE(Ask(1, Password()));
    EXPECT_FALSE(Ask(1, Link()));
    dialogs_.Allow(1);
    EXPECT_TRUE(Ask(1, Link()));
    EXPECT_TRUE(dialogs_.Pending(1)->can_stop);
}

TEST_F(SiteQuestionsTest, ThePasswordAskedAgainSaysItWasWrong) {
    EXPECT_TRUE(Ask(1, Password()));
    EXPECT_FALSE(dialogs_.Pending(1)->retry);
    Answer(true);
    EXPECT_TRUE(Ask(1, Password()));
    EXPECT_TRUE(dialogs_.Pending(1)->retry);
}

TEST_F(SiteQuestionsTest, LeavingThePageDropsTheQuestionButKeepsAPageDialog) {
    EXPECT_TRUE(Ask(1, Password()));
    dialogs_.DropSiteQuestion(1);
    EXPECT_EQ(dialogs_.Pending(1), nullptr);
    EXPECT_EQ(log_, "no;");
    EXPECT_TRUE(Ask(1, PageDialog{}));
    dialogs_.DropSiteQuestion(1);
    EXPECT_NE(dialogs_.Pending(1), nullptr);
}

}  // namespace
}  // namespace island
