#include "page_fullscreen.h"

#include <gtest/gtest.h>

#include <string>

namespace island {
namespace {

constexpr TabId kTab{1};

TEST(PageFullscreenTest, GivenAWindowedWindowWhenThePageEntersAndLeavesThenTheWindowFollows) {
    PageFullscreen state;
    EXPECT_TRUE(state.Enter(kTab, false));
    EXPECT_EQ(state.OnWindowTransition(true), FullscreenStep::kNone);
    EXPECT_TRUE(state.Leave(true));
    EXPECT_FALSE(state.tab().has_value());
    EXPECT_EQ(state.OnWindowTransition(false), FullscreenStep::kNone);
}

TEST(PageFullscreenTest, GivenAFullscreenWindowWhenThePageLeavesThenTheWindowStays) {
    PageFullscreen state;
    EXPECT_FALSE(state.Enter(kTab, true));
    EXPECT_FALSE(state.Leave(true));
}

TEST(PageFullscreenTest, GivenPageFullscreenWhenTheUserLeavesWindowFullscreenThenThePageEnds) {
    PageFullscreen state;
    EXPECT_TRUE(state.Enter(kTab, false));
    EXPECT_EQ(state.OnWindowTransition(true), FullscreenStep::kNone);
    EXPECT_EQ(state.OnWindowTransition(false), FullscreenStep::kEndPage);
}

TEST(PageFullscreenTest, GivenAnUnfinishedEntryWhenThePageLeavesThenTheWindowIsGivenBackLater) {
    PageFullscreen state;
    EXPECT_TRUE(state.Enter(kTab, false));
    EXPECT_FALSE(state.Leave(false));
    EXPECT_EQ(state.OnWindowTransition(true), FullscreenStep::kLeaveWindow);
    EXPECT_EQ(state.OnWindowTransition(false), FullscreenStep::kNone);
}

TEST(PageFullscreenTest, GivenAnUnfinishedExitWhenThePageEntersAgainThenTheWindowReenters) {
    PageFullscreen state;
    EXPECT_TRUE(state.Enter(kTab, false));
    EXPECT_EQ(state.OnWindowTransition(true), FullscreenStep::kNone);
    EXPECT_TRUE(state.Leave(true));
    EXPECT_FALSE(state.Enter(kTab, true));
    EXPECT_EQ(state.OnWindowTransition(false), FullscreenStep::kEnterWindow);
    EXPECT_EQ(state.tab(), kTab);
}

TEST(PageFullscreenTest, GivenASiteWhenTheHintIsWrittenThenItNamesTheSite) {
    EXPECT_EQ(FullscreenHintText("example.com"), "example.com is full screen. Press Esc to exit");
    EXPECT_EQ(FullscreenHintText(""), "Press Esc to exit full screen");
}

TEST(PageFullscreenTest, GivenAVeryLongHostWhenTheHintIsWrittenThenItsDomainAndEscStay) {
    const std::string text = FullscreenHintText(std::string(200, 'a') + ".evil.example");

    EXPECT_LT(text.size(), 100U);
    EXPECT_NE(text.find(".evil.example is full screen. Press Esc to exit"), std::string::npos);
    EXPECT_EQ(text.rfind("\xE2\x80\xA6", 0), 0U);
}

}  // namespace
}  // namespace island
