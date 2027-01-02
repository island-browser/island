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
    sound.OnRound(true);
    sound.OnRound(false);
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kPlaying);
    sound.OnRound(true);
    sound.OnRound(false);
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kPlaying);
    sound.OnRound(false);
    EXPECT_EQ(sound.indicator(), TabSoundIndicator::kNone);
}

TEST(TabSoundTest, GivenSoundNoElementAccountsForThenItCountsUntilTheNextDocument) {
    TabSound sound;
    sound.OnAudible();
    for (int round = 0; round < 10; ++round) {
        sound.OnRound(false);
    }
    EXPECT_TRUE(sound.audible());
    sound.OnNewDocument();
    sound.OnRound(false);
    sound.OnRound(false);
    EXPECT_FALSE(sound.audible());
}

TEST(TabSoundTest, GivenSoundThatCarriesOnAcrossANavigationThenTheIconStays) {
    TabSound sound;
    sound.OnAudible();
    sound.OnNewDocument();
    sound.OnRound(true);
    sound.OnRound(true);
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
