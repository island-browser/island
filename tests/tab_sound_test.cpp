#include "tab_sound.h"

#include <gtest/gtest.h>

namespace island {
namespace {

TEST(TabSoundTest, GivenASilentTabThenItShowsNothing) {
    EXPECT_EQ(TabSound().indicator(), TabSoundIndicator::kNone);
}

TEST(TabSoundTest, GivenAPlayingElementWhenItStopsThenAShortGapDoesNotBlinkTheIcon) {
    TabSound sound;
    sound.OnAudible();
    sound.OnPlaying();
    sound.OnQuietRound();
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kPlaying);
    sound.OnPlaying();
    sound.OnQuietRound();
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kPlaying);
    sound.OnQuietRound();
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kNone);
    sound.OnPlaying();  // a late answer from a busy page
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kPlaying);
}

TEST(TabSoundTest, GivenSoundNoElementAccountsForThenTheIconStaysAndTheAskingStops) {
    TabSound sound;
    sound.OnAudible();
    for (int round = 0; round < kRoundsLookingForElement; ++round) {
        EXPECT_TRUE(sound.ShouldAsk());
        sound.OnQuietRound();
    }
    EXPECT_FALSE(sound.ShouldAsk());
    EXPECT_TRUE(sound.audible());
    sound.OnNewDocument();
    EXPECT_TRUE(sound.ShouldAsk());
    sound.OnQuietRound();
    sound.OnQuietRound();
    EXPECT_FALSE(sound.audible());
}

TEST(TabSoundTest, GivenAVideoPageWhenScriptSoundFollowsANavigationThenTheIconStays) {
    TabSound sound;
    sound.OnAudible();
    sound.OnPlaying();
    sound.OnNewDocument();
    sound.OnAudible();
    sound.OnQuietRound();
    sound.OnQuietRound();
    EXPECT_TRUE(sound.audible());
}

TEST(TabSoundTest, GivenSoundThatCarriesOnAcrossANavigationThenTheIconStays) {
    TabSound sound;
    sound.OnAudible();
    sound.OnNewDocument();
    sound.OnPlaying();
    sound.OnQuietRound();
    sound.OnPlaying();
    EXPECT_TRUE(sound.audible());
}

TEST(TabSoundTest, GivenAMutedTabThenItShowsMutedWhetherItPlaysOrNot) {
    TabSound sound;
    sound.SetMuted(true);
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kMuted);
    sound.OnAudible();
    sound.OnNewDocument();
    sound.Silence();
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kMuted);
    sound.SetMuted(false);
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kNone);
}

}  // namespace
}  // namespace island
