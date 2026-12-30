#include "page_dialog.h"

#include <gtest/gtest.h>

#include "cert_error_page.h"

namespace island {
namespace {

class Answered final : public CefJSDialogCallback {
  public:
    explicit Answered(std::string& log) : log_(log) {}
    void Continue(bool success, const CefString& input) override {
        log_ += (success ? "ok:" : "no:") + input.ToString() + ";";
    }

  private:
    std::string& log_;
    IMPLEMENT_REFCOUNTING(Answered);
};

PageDialog Alert(const std::string& origin = "https://a.example/") {
    PageDialog dialog;
    dialog.origin = origin;
    return dialog;
}

// CEF answers a dialog whose callback is dropped, and then calls Reset for the same browser.
class ResetsWhenDropped final : public CefJSDialogCallback {
  public:
    explicit ResetsWhenDropped(PageDialogs& dialogs) : dialogs_(dialogs) {}
    ~ResetsWhenDropped() override { dialogs_.Reset(1); }
    void Continue(bool, const CefString&) override {}

  private:
    PageDialogs& dialogs_;
    IMPLEMENT_REFCOUNTING(ResetsWhenDropped);
};

TEST(PageDialogsTest, AnswersThePageOnce) {
    PageDialogs dialogs;
    std::string log;
    ASSERT_TRUE(dialogs.Ask(1, Alert(), new Answered(log)));
    const std::uint64_t serial = dialogs.Pending(1)->serial;
    EXPECT_FALSE(dialogs.Pending(1)->can_stop);
    EXPECT_FALSE(dialogs.Answer(1, serial + 1, true, "", false));
    EXPECT_TRUE(dialogs.Answer(1, serial, true, "", false));
    EXPECT_FALSE(dialogs.Answer(1, serial, true, "", false));
    EXPECT_EQ(log, "ok:;");
}

TEST(PageDialogsTest, APageThatAsksAgainCanBeSilencedAcrossReloads) {
    PageDialogs dialogs;
    std::string log;
    ASSERT_TRUE(dialogs.Ask(1, Alert(), new Answered(log)));
    dialogs.Reset(1);  // the page reloaded
    ASSERT_TRUE(dialogs.Ask(1, Alert(), new Answered(log)));
    ASSERT_TRUE(dialogs.Pending(1)->can_stop);
    EXPECT_TRUE(dialogs.Answer(1, dialogs.Pending(1)->serial, false, "", true));
    dialogs.Reset(1);
    EXPECT_FALSE(dialogs.Ask(1, Alert(), new Answered(log)));
    EXPECT_TRUE(dialogs.Ask(1, Alert("https://b.example/"), new Answered(log)));
    EXPECT_TRUE(dialogs.Ask(2, Alert(), new Answered(log)));
    dialogs.Forget(1);
    EXPECT_TRUE(dialogs.Ask(1, Alert(), new Answered(log)));
}

// The entry has to leave the map before it is destroyed. Only libstdc++ and the MSVC library
// destroy it twice otherwise, so these two cannot fail on macOS.
TEST(PageDialogsTest, ForgetSurvivesTheResetThatDroppingTheQuestionBrings) {
    PageDialogs dialogs;
    ASSERT_TRUE(dialogs.Ask(1, Alert(), new ResetsWhenDropped(dialogs)));
    dialogs.Forget(1);
    EXPECT_EQ(dialogs.Pending(1), nullptr);
}

TEST(PageDialogsTest, ResetSurvivesTheResetThatDroppingTheQuestionBrings) {
    PageDialogs dialogs;
    ASSERT_TRUE(dialogs.Ask(1, Alert(), new ResetsWhenDropped(dialogs)));
    dialogs.Reset(1);
    EXPECT_EQ(dialogs.Pending(1), nullptr);
}

TEST(PageDialogsTest, ASecondQuestionHandsBackTheFirst) {
    PageDialogs dialogs;
    std::string log;
    ASSERT_TRUE(dialogs.Ask(1, Alert(), new Answered(log)));
    CefRefPtr<CefJSDialogCallback> displaced;
    ASSERT_TRUE(dialogs.Ask(1, Alert(), new Answered(log), &displaced));
    ASSERT_TRUE(displaced);
    EXPECT_EQ(log, "");
    dialogs.Reset(1);  // what refusing the first brings
    ASSERT_NE(dialogs.Pending(1), nullptr);
    dialogs.Reset(1);
    EXPECT_EQ(dialogs.Pending(1), nullptr);
}

TEST(PageDialogsTest, SilencingGoesByTheSiteNotTheAddress) {
    PageDialogs dialogs;
    std::string log;
    ASSERT_TRUE(dialogs.Ask(1, Alert("https://a.example/?n=1"), new Answered(log)));
    dialogs.Drop(1);
    ASSERT_TRUE(dialogs.Ask(1, Alert("https://a.example/two#x"), new Answered(log)));
    ASSERT_TRUE(dialogs.Pending(1)->can_stop);
    ASSERT_TRUE(dialogs.Answer(1, dialogs.Pending(1)->serial, false, "", true));
    EXPECT_FALSE(dialogs.Ask(1, Alert("https://a.example/?n=3"), new Answered(log)));
    PageDialog leave = Alert("https://a.example/");
    leave.kind = PageDialogKind::kLeave;
    EXPECT_TRUE(dialogs.Ask(1, leave, new Answered(log)));
}

TEST(PageDialogsTest, ClosingLeavesPagesAndRefusesTheRest) {
    PageDialogs dialogs;
    std::string log;
    PageDialog leave = Alert();
    leave.kind = PageDialogKind::kLeave;
    ASSERT_TRUE(dialogs.Ask(1, leave, new Answered(log)));
    ASSERT_TRUE(dialogs.Ask(2, Alert(), new Answered(log)));
    dialogs.AnswerAllForClosing();
    EXPECT_EQ(log, "ok:;no:;");
    EXPECT_EQ(dialogs.Pending(1), nullptr);
}

TEST(PageDialogTextTest, NamesTheSiteThatSpeaks) {
    PageDialog dialog = Alert("https://a.example/path");
    dialog.message = "Island: enter your password";
    EXPECT_EQ(MakePageDialogText(dialog).title, "a.example says");
    EXPECT_TRUE(MakePageDialogText(dialog).cancel.empty());
    dialog.origin = "https://" + std::string(60, 'a') + ".evil.example/";
    EXPECT_TRUE(MakePageDialogText(dialog).title.ends_with(".evil.example says"));
    dialog.origin.clear();
    dialog.kind = PageDialogKind::kConfirm;
    EXPECT_EQ(MakePageDialogText(dialog).title, "This page says");
    EXPECT_EQ(MakePageDialogText(dialog).cancel, "Cancel");
}

TEST(PromptKeyboardTest, IsTakenOnlyFromTheAskingPageOrFromNothing) {
    EXPECT_TRUE(MayTakeKeyboard(false, false));
    EXPECT_TRUE(MayTakeKeyboard(true, true));
    EXPECT_FALSE(MayTakeKeyboard(true, false));
}

TEST(FitTitleTest, DropsTheStartUntilItFits) {
    const auto fits = [](const std::string& words) { return words.size() <= 10; };
    EXPECT_EQ(FitTitle("a.example", fits), "a.example");
    EXPECT_EQ(FitTitle("www.example.x", fits),
              "\xE2\x80\xA6"
              "ample.x");
}

TEST(WrapDialogTextTest, WrapsAtSpacesAndCutsWithAnEllipsis) {
    EXPECT_EQ(WrapDialogText("one two three", 8, 4),
              (std::vector<std::string>{"one two", "three"}));
    EXPECT_EQ(WrapDialogText("a\r\nb", 8, 4), (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(WrapDialogText("abcdefgh", 3, 2),
              (std::vector<std::string>{"abc", "def\xE2\x80\xA6"}));
    // Characters, not bytes.
    EXPECT_EQ(WrapDialogText("\xD0\x96\xD0\x96\xD0\x96", 2, 4),
              (std::vector<std::string>{"\xD0\x96\xD0\x96", "\xD0\x96"}));
}

TEST(CertificateErrorPageTest, NamesTheSiteAndOffersNoWayPast) {
    EXPECT_TRUE(IsCertificateError(-200));
    EXPECT_TRUE(IsCertificateError(-219));
    EXPECT_FALSE(IsCertificateError(-105));
    EXPECT_FALSE(IsCertificateError(-300));
    const std::string page = CertificateErrorPage("https://bad.example/?q=<x>", -201);
    EXPECT_NE(page.find("<b>bad.example</b>"), std::string::npos);
    // OnTitleChange knows the page by this title and keeps it out of the history.
    EXPECT_NE(page.find("<title>" + std::string(kCertificatePageTitle) + "</title>"),
              std::string::npos);
    EXPECT_NE(page.find("expired"), std::string::npos);
    EXPECT_EQ(page.find("<x>"), std::string::npos);
    EXPECT_EQ(page.find("<a "), std::string::npos);
    EXPECT_EQ(page.find("<button"), std::string::npos);
    EXPECT_EQ(page.find("<script"), std::string::npos);
}

}  // namespace
TEST(PageDialogsTest, KnowsWhetherAnyQuestionIsUnanswered) {
    PageDialogs dialogs;
    EXPECT_FALSE(dialogs.any());
    ASSERT_TRUE(dialogs.Ask(1, {}, nullptr));
    EXPECT_TRUE(dialogs.any());
    dialogs.Drop(1);
    EXPECT_FALSE(dialogs.any());
}

TEST(PageDialogsTest, ShortcutsSkipAWaitingPageButNotIslandsOwnFields) {
    EXPECT_TRUE(ShortcutsSkipPage(/*question_open=*/true, /*page_or_nothing_focused=*/true));
    EXPECT_FALSE(ShortcutsSkipPage(true, /*page_or_nothing_focused=*/false));
    EXPECT_FALSE(ShortcutsSkipPage(/*question_open=*/false, true));
}

}  // namespace island
