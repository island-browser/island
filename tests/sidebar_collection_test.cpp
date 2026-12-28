#include "sidebar_collection.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <string>

#include "design_tokens.h"

namespace island {
namespace {

// The width the chrome fits the strip into: the rail width less the side gutters (16 DIP
// comfortable, 8 compact), the 15-DIP scroll gutter and the 4-DIP focus inset on each side. Native
// comfortable 248, Native compact 200, Arc and Graphite 286.
constexpr int kNativeComfortableStrip = 248 - 2 * 16 - 15 - 2 * 4;
constexpr int kNativeCompactStrip = 200 - 2 * 8 - 15 - 2 * 4;
constexpr int kArcStrip = 286 - 2 * 16 - 15 - 2 * 4;

TEST(GlobalStrip, GivenSixOrFewerFavoritesThenAllIconsShowAndNoMoreControl) {
    const GlobalStripLayout layout = ComputeGlobalStripLayout(6, kNativeComfortableStrip);

    EXPECT_EQ(layout.icons, 6u);
    EXPECT_EQ(layout.hidden, 0u);
}

TEST(GlobalStrip, GivenEightFavoritesAndRoomThenSixIconsShowAndPlusTwoFollows) {
    const GlobalStripLayout layout = ComputeGlobalStripLayout(8, kArcStrip);

    EXPECT_EQ(layout.icons, 6u);
    EXPECT_EQ(layout.hidden, 2u);
    EXPECT_EQ(layout.plate_dip, 28);
    EXPECT_EQ(layout.gap_dip, 4);
}

TEST(GlobalStrip, GivenATightWidthThenTheGapShrinksBeforeTheIconCountDrops) {
    // 7 controls need 7 * 28 + 6 * 3 = 214 DIP.
    const GlobalStripLayout layout = ComputeGlobalStripLayout(8, 214);

    EXPECT_EQ(layout.icons, 6u);
    EXPECT_EQ(layout.gap_dip, 3);
}

TEST(GlobalStrip, GivenANativeSidebarThenFewerIconsShowRatherThanCuttingPlusN) {
    const GlobalStripLayout comfortable = ComputeGlobalStripLayout(8, kNativeComfortableStrip);
    EXPECT_EQ(comfortable.icons, 5u);
    EXPECT_EQ(comfortable.hidden, 3u);

    const GlobalStripLayout compact = ComputeGlobalStripLayout(8, kNativeCompactStrip);
    EXPECT_EQ(compact.icons, 4u);
    EXPECT_EQ(compact.hidden, 4u);
}

TEST(GlobalStrip, GivenAnyFitThenEveryControlFitsAtTheWidthAButtonTakes) {
    for (std::size_t count = 1; count <= 12; ++count) {
        for (const int width : {kNativeCompactStrip, kNativeComfortableStrip, kArcStrip}) {
            const GlobalStripLayout layout = ComputeGlobalStripLayout(count, width);
            const int controls = static_cast<int>(layout.icons) + (layout.hidden > 0 ? 1 : 0);
            EXPECT_EQ(layout.plate_dip, 28) << count << " favorites, width " << width;
            EXPECT_LE(controls * layout.plate_dip + (controls - 1) * layout.gap_dip, width)
                << count << " favorites, width " << width;
        }
    }
}

TEST(GlobalStrip, GivenNoFavoritesThenTheStripHasNoIconsAndNoOverflow) {
    const GlobalStripLayout layout = ComputeGlobalStripLayout(0, kArcStrip);

    EXPECT_EQ(layout.icons, 0u);
    EXPECT_EQ(layout.hidden, 0u);
}

TEST(GlobalStrip, GivenNoRoomAtAllThenNoIconsAndTheOverflowStaysReachable) {
    const GlobalStripLayout layout = ComputeGlobalStripLayout(3, 10);

    EXPECT_EQ(layout.icons, 0u);
    EXPECT_EQ(layout.hidden, 3u);
}

TEST(SidebarAccessibleNames, UseTheSpecWording) {
    // Spec §6: the name carries the title plus its position and total.
    EXPECT_EQ(GlobalFavoriteAccessibleName("Island", 2, 8), "Global favorite: Island (2 of 8)");
    EXPECT_EQ(MoreGlobalFavoritesAccessibleName(2), "Show 2 more global favorites");
    EXPECT_EQ(MoreGlobalFavoritesLabel(2), "+2");
    EXPECT_EQ(std::string(AddGlobalFavoriteAccessibleName()),
              "Add current page as a global favorite");
    EXPECT_EQ(SpaceFavoriteAccessibleName("Project home"), "Favorite: Project home");
}

TEST(SidebarHeaders, GlobalHeaderFollowsEachLook) {
    EXPECT_EQ(GlobalFavoritesHeaderTitle(LookPreset::kNative), "Global favorites");
    EXPECT_EQ(GlobalFavoritesHeaderTitle(LookPreset::kArc), "Favorites");
    EXPECT_EQ(GlobalFavoritesHeaderTitle(LookPreset::kGraphite), "Global");
}

TEST(SidebarHeaders, SpaceFavoritesHeaderIsTheSpaceNameDotFavoritesExceptGraphite) {
    EXPECT_EQ(SpaceFavoritesHeaderTitle(LookPreset::kNative, "Work"), "Work \xC2\xB7 Favorites");
    EXPECT_EQ(SpaceFavoritesHeaderTitle(LookPreset::kArc, "Work"), "Work \xC2\xB7 Favorites");
    EXPECT_EQ(SpaceFavoritesHeaderTitle(LookPreset::kGraphite, "Work"), "Favorites");
    EXPECT_EQ(SpaceFavoritesHeaderTitle(LookPreset::kNative, ""), "Favorites");
}

TEST(SidebarHeaders, SpaceNameIsReservedForTheSwitcher) {
    EXPECT_EQ(TabsHeaderTitle(LookPreset::kNative, "Work"), "Tabs");
    EXPECT_EQ(TabsHeaderTitle(LookPreset::kNative, ""), "Tabs");
    // Arc and Graphite name the space over its tabs, and say "Tabs" only without a name.
    EXPECT_EQ(TabsHeaderTitle(LookPreset::kArc, "Work"), "Work");
    EXPECT_EQ(TabsHeaderTitle(LookPreset::kGraphite, "Work"), "Work");
    EXPECT_EQ(TabsHeaderTitle(LookPreset::kArc, ""), "Tabs");
}

TEST(SidebarHeaders, EveryLookHeadsTheTabsBeforeTheirFirstRow) {
    for (const LookPreset look : {LookPreset::kNative, LookPreset::kArc, LookPreset::kGraphite}) {
        for (const bool favorites : {false, true}) {
            EXPECT_TRUE(TabsHeaderBeforeFirstRow(look, favorites, /*has_tabs=*/true));
        }
    }
}

TEST(SidebarHeaders, NoLookEverShowsATrailingTabsHeaderOverNoRows) {
    for (const LookPreset look : {LookPreset::kNative, LookPreset::kArc, LookPreset::kGraphite}) {
        for (const bool favorites : {false, true}) {
            EXPECT_FALSE(TabsHeaderBeforeFirstRow(look, favorites, /*has_tabs=*/false));
        }
    }
}

TEST(SidebarRows, SpaceFavoriteRowsFollowSpecSection31Heights) {
    // Native: 28 compact, 34 comfortable. Arc and Graphite: 32 in both densities.
    EXPECT_EQ(SpaceFavoriteRowHeightDip(LookPreset::kNative, Density::kCompact), 28);
    EXPECT_EQ(SpaceFavoriteRowHeightDip(LookPreset::kNative, Density::kComfortable), 34);
    for (const LookPreset look : {LookPreset::kArc, LookPreset::kGraphite}) {
        EXPECT_EQ(SpaceFavoriteRowHeightDip(look, Density::kCompact), 32);
        EXPECT_EQ(SpaceFavoriteRowHeightDip(look, Density::kComfortable), 32);
    }
}

TEST(FavoriteFill, GivenTheDisplayedFavoriteThenItIsNeutralRaisedNeverTheAccent) {
    for (const LookPreset look : {LookPreset::kNative, LookPreset::kArc, LookPreset::kGraphite}) {
        for (const ChromeTheme theme : {ChromeTheme::kLight, ChromeTheme::kDark}) {
            const ChromeTokens tokens = ChromeTokens::ForLook(look, theme);

            const ArgbColor displayed = FavoriteFillColor(tokens, /*displayed=*/true,
                                                          /*hovered=*/false);
            EXPECT_EQ(displayed.argb, tokens.segment_selected.argb);
            EXPECT_NE(displayed.argb, tokens.accent.argb);
            EXPECT_EQ(FavoriteFillColor(tokens, /*displayed=*/true, /*hovered=*/true).argb,
                      tokens.segment_selected.argb);
        }
    }
}

TEST(FavoriteFill, GivenAnOrdinaryFavoriteThenHoverUsesTheHoverFillAndRestIsTheSurface) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kArc, ChromeTheme::kLight);

    EXPECT_EQ(FavoriteFillColor(tokens, false, true).argb, tokens.hover.argb);
    EXPECT_EQ(FavoriteFillColor(tokens, false, false).argb, tokens.canvas.argb);
}

TEST(SectionDecisions, GivenTheAddControlAloneThenTheHeaderRowShowsButNoStrip) {
    const GlobalStripLayout empty = ComputeGlobalStripLayout(0, kArcStrip);

    EXPECT_TRUE(GlobalHeaderRowVisible(empty, /*add_visible=*/true, LookPreset::kNative));
    EXPECT_FALSE(GlobalStripVisible(empty));
    EXPECT_FALSE(GlobalHeaderRowVisible(empty, /*add_visible=*/false, LookPreset::kNative));
}

TEST(SectionDecisions, GivenIconsOrOverflowThenTheStripAndHeaderRowShow) {
    const GlobalStripLayout icons = ComputeGlobalStripLayout(2, kArcStrip);
    const GlobalStripLayout overflow = ComputeGlobalStripLayout(8, kArcStrip);

    EXPECT_TRUE(GlobalStripVisible(icons));
    EXPECT_TRUE(GlobalStripVisible(overflow));
    EXPECT_TRUE(GlobalHeaderRowVisible(icons, /*add_visible=*/false, LookPreset::kNative));
}

TEST(SectionDecisions, GivenArcTilesThenTheHeaderRowOnlyOffersTheFirstFavorite) {
    const GlobalStripLayout empty = ComputeGlobalStripLayout(0, kArcStrip);
    const GlobalStripLayout icons = ComputeGlobalStripLayout(2, kArcStrip);

    for (const LookPreset look : {LookPreset::kArc, LookPreset::kGraphite}) {
        EXPECT_TRUE(GlobalHeaderRowVisible(empty, /*add_visible=*/true, look));
        EXPECT_FALSE(GlobalHeaderRowVisible(empty, /*add_visible=*/false, look));
        EXPECT_FALSE(GlobalHeaderRowVisible(icons, /*add_visible=*/true, look));
    }
}

TEST(SectionDecisions, GivenOnlyTheAddControlThenItIsNotAFavorite) {
    // Ruling c: "+" does not make the tabs header a scope boundary; a favorite does.
    EXPECT_FALSE(FavoritesPrecedeTabs(0, 0));
    EXPECT_TRUE(FavoritesPrecedeTabs(1, 0));
    EXPECT_TRUE(FavoritesPrecedeTabs(0, 1));
}

TEST(SectionDecisions, GivenGlobalsThenTheRailHairlineNeedsSomethingBelowThem) {
    EXPECT_FALSE(CollapsedRailSeparatorVisible(0, /*below=*/true));
    EXPECT_FALSE(CollapsedRailSeparatorVisible(2, /*below=*/false));
    EXPECT_TRUE(CollapsedRailSeparatorVisible(2, /*below=*/true));
}

TEST(TabRowFill, GivenAShownFavoriteThenTheSelectedTabLosesTheAccentWhileItStaysSelected) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);

    const std::optional<ArgbColor> behind =
        TabRowFill(tokens, /*active=*/true, /*pinned=*/false, /*hovered=*/false,
                   /*behind_favorite=*/true);
    ASSERT_TRUE(behind.has_value());
    EXPECT_EQ(behind->argb, tokens.segment_selected.argb);
    EXPECT_NE(behind->argb, tokens.selection.argb);

    const std::optional<ArgbColor> selected =
        TabRowFill(tokens, /*active=*/true, /*pinned=*/false, /*hovered=*/false,
                   /*behind_favorite=*/false);
    ASSERT_TRUE(selected.has_value());
    EXPECT_EQ(*selected, MixColor(tokens.canvas, tokens.text, 0.10));
}

TEST(BookmarkStatus, GivenTheFailureRowThenItsSurfaceIsTheWarningSurface) {
    const ChromeTokens tokens = ChromeTokens::ForTheme(ChromeTheme::kDark);
    const BookmarkStatusColors colors = BookmarkStatusRowColors(tokens);

    EXPECT_EQ(colors.row.argb, tokens.warning_bg.argb);
    EXPECT_EQ(colors.retry.argb, tokens.text.argb);
}

}  // namespace
}  // namespace island
