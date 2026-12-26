#include "space.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "design_tokens.h"
#include "space_icon.h"
#include "tab.h"
#include "tab_id.h"

namespace island {
namespace {

constexpr SpaceColor kSpaceAccent{0xFF4488FF};

Space MakeSpace(std::string name = "Work") {
    return Space(NextSpaceId(), std::move(name), kSpaceAccent);
}

Tab MakeTab() { return Tab(NextTabId()); }

Tab MakeTab(std::string title) {
    Tab tab = MakeTab();
    tab.navigation_state().OnTitleChange(std::move(title));
    return tab;
}

Space MakeTitledSpace(std::initializer_list<std::string> titles) {
    Space space = MakeSpace();
    for (const std::string& title : titles) {
        space.AppendTab(MakeTab(title));
    }
    return space;
}

std::vector<std::string> Titles(const Space& space) {
    std::vector<std::string> titles;
    for (const Tab& tab : space.tabs()) {
        titles.push_back(tab.navigation_state().snapshot().page_title);
    }
    return titles;
}

std::vector<TabId> TabIds(const Space& space) {
    std::vector<TabId> ids;
    for (const Tab& tab : space.tabs()) {
        ids.push_back(tab.id());
    }
    return ids;
}

TEST(SpaceIdGenerator, IssuesStrictlyIncreasingUniqueIds) {
    const SpaceId first = NextSpaceId();
    const SpaceId second = NextSpaceId();
    const SpaceId third = NextSpaceId();

    EXPECT_LT(first.value, second.value);
    EXPECT_LT(second.value, third.value);
    EXPECT_NE(first, second);
    EXPECT_NE(first, third);
    EXPECT_NE(second, third);
}

TEST(SpaceIdGenerator, NeverReusesAnIssuedId) {
    const SpaceId reference = NextSpaceId();

    for (int allocation = 0; allocation < 100; ++allocation) {
        EXPECT_GT(NextSpaceId().value, reference.value);
    }

    EXPECT_GT(NextSpaceId().value, reference.value);
}

TEST(Space, HoldsItsIdentityNameAndAccentColor) {
    const SpaceId id = NextSpaceId();
    const Space space(id, "Research", kSpaceAccent);

    EXPECT_EQ(space.id(), id);
    EXPECT_EQ(space.name(), "Research");
    EXPECT_EQ(space.color(), kSpaceAccent);
    EXPECT_EQ(space.tab_count(), 0U);
    EXPECT_FALSE(space.has_active_tab());
    EXPECT_FALSE(space.split().has_value());
}

TEST(Space, RenamesAndRecolors) {
    Space space = MakeSpace();

    space.Rename("Travel");
    space.SetColor(ArgbColor{0xFF00FF00U});

    EXPECT_EQ(space.name(), "Travel");
    EXPECT_EQ(space.color(), ArgbColor{0xFF00FF00U});
}

TEST(Space, KeepsOnlyKnownOptionalIconIds) {
    Space space = MakeSpace();
    EXPECT_TRUE(space.icon_id().empty());

    space.SetIconId("rocket");
    EXPECT_EQ(space.icon_id(), "rocket");

    space.SetIconId("not-a-space-icon");
    EXPECT_TRUE(space.icon_id().empty());

    const Space constructed(NextSpaceId(), "Home", kSpaceAccent, "home");
    EXPECT_EQ(constructed.icon_id(), "home");
}

TEST(Space, AppendedTabBecomesTheActiveTab) {
    Space space = MakeSpace();

    Tab first = MakeTab();
    const TabId first_id = first.id();
    space.AppendTab(std::move(first));

    ASSERT_TRUE(space.has_active_tab());
    EXPECT_EQ(space.active_tab_index(), 0U);
    EXPECT_EQ(space.active_tab_id(), first_id);

    Tab second = MakeTab();
    const TabId second_id = second.id();
    space.AppendTab(std::move(second));

    EXPECT_EQ(space.tab_count(), 2U);
    EXPECT_EQ(space.active_tab_index(), 1U);
    EXPECT_EQ(space.active_tab_id(), second_id);
}

TEST(Space, FindsTabsByIdentityNotJustPosition) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    const TabId first_id = first.id();
    space.AppendTab(std::move(first));

    ASSERT_NE(space.FindTab(first_id), nullptr);
    EXPECT_EQ(space.FindTab(first_id)->id(), first_id);
    EXPECT_EQ(space.IndexOfTab(first_id), 0U);

    EXPECT_EQ(space.FindTab(TabId{}), nullptr);
    EXPECT_FALSE(space.IndexOfTab(TabId{}).has_value());
}

TEST(Space, SelectsTabsByIdAndIndex) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));

    EXPECT_TRUE(space.SelectTab(first_id));
    EXPECT_EQ(space.active_tab_id(), first_id);

    EXPECT_TRUE(space.SelectTabIndex(1U));
    EXPECT_EQ(space.active_tab_id(), second_id);

    EXPECT_FALSE(space.SelectTab(TabId{}));
    EXPECT_FALSE(space.SelectTabIndex(3U));
    EXPECT_EQ(space.active_tab_id(), second_id);
}

TEST(Space, SelectNextAndPreviousWrapAround) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));
    ASSERT_EQ(space.active_tab_id(), third_id);

    space.SelectPreviousTab();
    EXPECT_EQ(space.active_tab_id(), second_id);

    space.SelectNextTab();
    EXPECT_EQ(space.active_tab_id(), third_id);

    space.SelectNextTab();
    EXPECT_EQ(space.active_tab_id(), first_id);

    space.SelectPreviousTab();
    EXPECT_EQ(space.active_tab_id(), third_id);
}

TEST(Space, NextAndPreviousAreNoOpsForASingleTab) {
    Space space = MakeSpace();
    Tab only = MakeTab();
    const TabId only_id = only.id();
    space.AppendTab(std::move(only));

    space.SelectNextTab();
    space.SelectPreviousTab();

    EXPECT_EQ(space.active_tab_id(), only_id);
    EXPECT_EQ(space.active_tab_index(), 0U);
}

TEST(Space, RemovingAnEarlierTabKeepsTheSameActiveTab) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));
    ASSERT_TRUE(space.SelectTabIndex(1U));

    ASSERT_TRUE(space.RemoveTab(first_id).has_value());

    EXPECT_EQ(space.tab_count(), 2U);
    EXPECT_EQ(space.active_tab_index(), 0U);
    EXPECT_EQ(space.active_tab_id(), second_id);
    EXPECT_EQ(TabIds(space), (std::vector<TabId>{second_id, third_id}));
}

TEST(Space, RemovingTheActiveTabSelectsItsRightNeighbor) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));
    ASSERT_TRUE(space.SelectTabIndex(1U));

    ASSERT_TRUE(space.RemoveTab(second_id).has_value());

    EXPECT_EQ(space.active_tab_index(), 1U);
    EXPECT_EQ(space.active_tab_id(), third_id);
    EXPECT_EQ(TabIds(space), (std::vector<TabId>{first_id, third_id}));
}

TEST(Space, RemovingTheActiveLastTabSelectsItsLeftNeighbor) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId second_id = second.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));
    ASSERT_EQ(space.active_tab_id(), third_id);

    ASSERT_TRUE(space.RemoveTab(third_id).has_value());

    EXPECT_EQ(space.active_tab_index(), 1U);
    EXPECT_EQ(space.active_tab_id(), second_id);
}

TEST(Space, RemovingTheOnlyTabLeavesTheSpaceWithoutAnActiveTab) {
    Space space = MakeSpace();
    Tab only = MakeTab();
    const TabId only_id = only.id();
    space.AppendTab(std::move(only));

    ASSERT_TRUE(space.RemoveTab(only_id).has_value());

    EXPECT_EQ(space.tab_count(), 0U);
    EXPECT_FALSE(space.has_active_tab());
}

TEST(Space, RemovingAnUnknownTabChangesNothing) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    const TabId first_id = first.id();
    space.AppendTab(std::move(first));

    EXPECT_FALSE(space.RemoveTab(TabId{}).has_value());

    EXPECT_EQ(space.tab_count(), 1U);
    EXPECT_EQ(space.active_tab_id(), first_id);
}

TEST(Space, RemovedTabKeepsItsOwnStateWhenReturned) {
    Space space = MakeSpace();
    Tab tab = MakeTab();
    const TabId id = tab.id();
    tab.navigation_state().OnLoadStart("https://example.test/kept");
    space.AppendTab(std::move(tab));

    std::optional<Tab> removed = space.RemoveTab(id);

    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(removed->id(), id);
    EXPECT_EQ(removed->navigation_state().snapshot().url, "https://example.test/kept");
}

TEST(Space, ReorderingKeepsTabIdentiesAndTheActiveTab) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));
    ASSERT_TRUE(space.SelectTabIndex(1U));

    ASSERT_TRUE(space.MoveTab(0U, 2U));

    EXPECT_EQ(TabIds(space), (std::vector<TabId>{second_id, third_id, first_id}));
    EXPECT_EQ(space.active_tab_id(), second_id);
    EXPECT_EQ(space.active_tab_index(), 0U);
}

TEST(Space, MovingTheActiveTabKeepsItActive) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));
    ASSERT_EQ(space.active_tab_id(), third_id);

    ASSERT_TRUE(space.MoveTab(2U, 0U));

    EXPECT_EQ(TabIds(space), (std::vector<TabId>{third_id, first_id, second_id}));
    EXPECT_EQ(space.active_tab_id(), third_id);
    EXPECT_EQ(space.active_tab_index(), 0U);
}

TEST(Space, RejectsOutOfBoundsMovesLeavingOrderUnchanged) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));

    EXPECT_FALSE(space.MoveTab(0U, 2U));
    EXPECT_FALSE(space.MoveTab(2U, 0U));

    EXPECT_EQ(TabIds(space), (std::vector<TabId>{first_id, second_id}));
    EXPECT_FALSE(space.MoveTab(0U, 0U));
    EXPECT_EQ(TabIds(space), (std::vector<TabId>{first_id, second_id}));
}

TEST(Space, SplitStoresThePairByTabIdentity) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));

    ASSERT_TRUE(space.SetSplit(SplitPairing{first_id, third_id}));

    ASSERT_TRUE(space.split().has_value());
    EXPECT_EQ(space.split()->first, first_id);
    EXPECT_EQ(space.split()->second, third_id);
}

TEST(Space, SplitSurvivesReorderingBecauseItIsStoredById) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    ASSERT_TRUE(space.SetSplit(SplitPairing{first_id, second_id}));

    ASSERT_TRUE(space.MoveTab(0U, 1U));

    ASSERT_TRUE(space.split().has_value());
    EXPECT_EQ(space.split()->first, first_id);
    EXPECT_EQ(space.split()->second, second_id);
}

TEST(Space, SplitRejectsUnknownOrDuplicateTabs) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    const TabId first_id = first.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));

    EXPECT_FALSE(space.SetSplit(SplitPairing{first_id, first_id}));
    EXPECT_FALSE(space.SetSplit(SplitPairing{first_id, TabId{}}));

    EXPECT_FALSE(space.split().has_value());
}

TEST(Space, SettingANewSplitReplacesThePreviousPairing) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    Tab third = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    const TabId third_id = third.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    space.AppendTab(std::move(third));
    ASSERT_TRUE(space.SetSplit(SplitPairing{first_id, second_id}));

    ASSERT_TRUE(space.SetSplit(SplitPairing{second_id, third_id}));

    EXPECT_EQ(space.split()->first, second_id);
    EXPECT_EQ(space.split()->second, third_id);
}

TEST(Space, ClosingASplitHalfClearsTheSplit) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    ASSERT_TRUE(space.SetSplit(SplitPairing{first_id, second_id}));

    ASSERT_TRUE(space.RemoveTab(second_id).has_value());

    EXPECT_FALSE(space.split().has_value());
}

TEST(Space, ClearSplitRemovesThePairing) {
    Space space = MakeSpace();
    Tab first = MakeTab();
    Tab second = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    ASSERT_TRUE(space.SetSplit(SplitPairing{first_id, second_id}));

    space.ClearSplit();

    EXPECT_FALSE(space.split().has_value());
}

TEST(Space, IsMoveOnlyAndMovesItsWholeTabCollection) {
    static_assert(!std::is_copy_constructible_v<Space>);
    static_assert(!std::is_copy_assignable_v<Space>);
    static_assert(std::is_move_constructible_v<Space>);
    static_assert(std::is_move_assignable_v<Space>);
    static_assert(std::is_nothrow_move_constructible_v<Space>);

    Space space = MakeSpace("Moving");
    Tab first = MakeTab();
    Tab second = MakeTab();
    const TabId first_id = first.id();
    const TabId second_id = second.id();
    space.AppendTab(std::move(first));
    space.AppendTab(std::move(second));
    ASSERT_TRUE(space.SelectTabIndex(0U));
    ASSERT_TRUE(space.SetSplit(SplitPairing{first_id, second_id}));

    Space moved(std::move(space));

    EXPECT_EQ(moved.name(), "Moving");
    EXPECT_EQ(moved.color(), kSpaceAccent);
    EXPECT_EQ(TabIds(moved), (std::vector<TabId>{first_id, second_id}));
    EXPECT_EQ(moved.active_tab_id(), first_id);
    ASSERT_TRUE(moved.split().has_value());
    EXPECT_EQ(moved.split()->first, first_id);
}

TEST(Space, PinningKeepsThePinnedGroupContiguousAtTheFront) {
    Space space = MakeSpace();
    space.AppendTab(MakeTab());
    space.AppendTab(MakeTab());
    space.AppendTab(MakeTab());
    const TabId a = space.tabs()[0].id();
    const TabId b = space.tabs()[1].id();
    const TabId c = space.tabs()[2].id();
    ASSERT_TRUE(space.SetTabPinned(c, true));
    ASSERT_TRUE(space.SetTabPinned(b, true));
    EXPECT_EQ(space.tabs()[0].id(), c);
    EXPECT_EQ(space.tabs()[1].id(), b);
    EXPECT_EQ(space.tabs()[2].id(), a);
    EXPECT_EQ(space.pinned_count(), 2U);
    // The active tab (c, the last appended) keeps its identity across moves.
    EXPECT_EQ(space.active_tab_id(), c);

    ASSERT_TRUE(space.SetTabPinned(c, false));
    EXPECT_EQ(space.tabs()[0].id(), b);
    EXPECT_EQ(space.tabs()[1].id(), c);
    EXPECT_FALSE(space.tabs()[1].pinned());
    EXPECT_EQ(space.pinned_count(), 1U);
    EXPECT_TRUE(space.SetTabPinned(b, true));  // already pinned: no-op success
    EXPECT_FALSE(space.SetTabPinned(TabId{987654}, true));
}

TEST(Space, ChildTabsFollowTheirParent) {
    Space space = MakeTitledSpace({"plan", "other"});
    const TabId plan = space.tabs()[0].id();

    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c2")));

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "c2", "other"}));
}

TEST(Space, InsertedTabLandsAfterTheActiveTabWithoutSelectingIt) {
    Space space = MakeTitledSpace({"a", "b", "c"});
    const TabId b = space.tabs()[1].id();
    space.SelectTab(b);

    const TabId opened = space.InsertTabAfterActive(MakeTab("opened"), /*activate=*/false);

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"a", "b", "opened", "c"}));
    EXPECT_EQ(space.active_tab_id(), b);
    EXPECT_EQ(space.tabs()[2].id(), opened);
}

TEST(Space, InsertedTabBecomesActiveWhenRequested) {
    Space space = MakeTitledSpace({"a", "b"});
    space.SelectTab(space.tabs()[0].id());

    const TabId opened = space.InsertTabAfterActive(MakeTab("opened"), /*activate=*/true);

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"a", "opened", "b"}));
    EXPECT_EQ(space.active_tab_id(), opened);
}

TEST(Space, InsertAfterAGroupedParentSkipsItsChildren) {
    Space space = MakeTitledSpace({"plan", "other"});
    const TabId plan = space.tabs()[0].id();
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));
    space.SelectTab(plan);

    static_cast<void>(space.InsertTabAfterActive(MakeTab("opened"), /*activate=*/false));

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "opened", "other"}));
    EXPECT_EQ(space.active_tab_id(), plan);
}

TEST(Space, InsertAfterAGroupedChildStaysOutsideTheGroup) {
    Space space = MakeTitledSpace({"plan"});
    const TabId plan = space.tabs()[0].id();
    const TabId c1 = space.AppendChildTab(plan, MakeTab("c1"));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c2")));
    space.SelectTab(c1);

    static_cast<void>(space.InsertTabAfterActive(MakeTab("opened"), /*activate=*/false));

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "c2", "opened"}));
    EXPECT_FALSE(space.tabs()[3].group_parent().has_value());
    EXPECT_EQ(space.tabs()[2].group_parent(), plan);
}

TEST(Space, ClosingAChildKeepsTheGroup) {
    Space space = MakeTitledSpace({"plan"});
    const TabId plan = space.tabs()[0].id();
    const TabId c1 = space.AppendChildTab(plan, MakeTab("c1"));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c2")));

    space.RemoveTab(c1);

    ASSERT_EQ(space.tab_count(), 2U);
    EXPECT_EQ(space.tabs()[1].group_parent(), plan);
}

TEST(Space, RemovingTheParentUngroupsChildren) {
    Space space = MakeTitledSpace({"plan"});
    const TabId plan = space.tabs()[0].id();
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));

    space.RemoveTab(plan);

    ASSERT_EQ(space.tab_count(), 1U);
    EXPECT_FALSE(space.tabs()[0].group_parent().has_value());
}

TEST(Space, ChildrenOfAPinnedParentDoNotSplitThePinnedGroup) {
    Space space = MakeTitledSpace({"plan", "fav", "other"});
    const TabId plan = space.tabs()[0].id();
    const TabId fav = space.tabs()[1].id();
    ASSERT_TRUE(space.SetTabPinned(plan, true));
    ASSERT_TRUE(space.SetTabPinned(fav, true));

    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c2")));

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "fav", "c1", "c2", "other"}));
    EXPECT_EQ(space.pinned_count(), 2U);
    EXPECT_FALSE(space.tabs()[2].pinned());
}

TEST(Space, ABackgroundChildKeepsTheActiveTab) {
    Space space = MakeTitledSpace({"plan", "other"});
    const TabId plan = space.tabs()[0].id();
    ASSERT_TRUE(space.SelectTab(space.tabs()[1].id()));
    const TabId other = space.active_tab_id();

    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1"), false));

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "other"}));
    EXPECT_EQ(space.active_tab_id(), other);
}

TEST(Space, MovingAChildAwayUngroupsIt) {
    Space space = MakeTitledSpace({"plan", "other", "third"});
    const TabId plan = space.tabs()[0].id();
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));
    ASSERT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "other", "third"}));

    ASSERT_TRUE(space.MoveTab(1, 3));

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "other", "third", "c1"}));
    EXPECT_FALSE(space.tabs()[3].group_parent().has_value());
}

TEST(Space, UnpinningAFavouriteKeepsAPinnedParentsRunTogether) {
    Space space = MakeTitledSpace({"plan", "fav", "other"});
    const TabId plan = space.tabs()[0].id();
    const TabId fav = space.tabs()[1].id();
    ASSERT_TRUE(space.SetTabPinned(plan, true));
    ASSERT_TRUE(space.SetTabPinned(fav, true));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c2")));
    ASSERT_EQ(Titles(space), (std::vector<std::string>{"plan", "fav", "c1", "c2", "other"}));

    ASSERT_TRUE(space.SetTabPinned(fav, false));

    // The run follows the pinned group instead of being ungrouped behind the old favourite.
    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "c2", "fav", "other"}));
    EXPECT_EQ(space.tabs()[1].group_parent(), plan);
    EXPECT_EQ(space.tabs()[2].group_parent(), plan);
    EXPECT_FALSE(space.tabs()[3].group_parent().has_value());
}

TEST(Space, DraggingATabIntoARunReplacesTheRunBehindItsParent) {
    Space space = MakeTitledSpace({"plan", "other", "third"});
    const TabId plan = space.tabs()[0].id();
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c2")));
    ASSERT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "c2", "other", "third"}));
    const TabId active = space.active_tab_id();

    ASSERT_TRUE(space.MoveTab(4, 1));  // "third" lands between the parent and its children

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "c2", "third", "other"}));
    EXPECT_EQ(space.tabs()[1].group_parent(), plan);
    EXPECT_EQ(space.tabs()[2].group_parent(), plan);
    EXPECT_EQ(space.active_tab_id(), active);
}

TEST(Space, MovingTheTabAfterARunIntoTheRunReportsTheNormalizedNoOp) {
    Space space = MakeTitledSpace({"plan", "other", "third"});
    const TabId plan = space.tabs()[0].id();
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c2")));
    ASSERT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "c2", "other", "third"}));

    EXPECT_FALSE(space.MoveTab(3, 2));  // "other" normalizes after the complete child run.

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"plan", "c1", "c2", "other", "third"}));
}

TEST(Space, MovingAParentCarriesItsChildren) {
    Space space = MakeTitledSpace({"plan", "other"});
    const TabId plan = space.tabs()[0].id();
    static_cast<void>(space.AppendChildTab(plan, MakeTab("c1")));

    ASSERT_TRUE(space.MoveTab(0, 2));

    EXPECT_EQ(Titles(space), (std::vector<std::string>{"other", "plan", "c1"}));
    EXPECT_EQ(space.tabs()[2].group_parent(), plan);
}

TEST(Space, PinningAChildUngroupsIt) {
    Space space = MakeTitledSpace({"plan"});
    const TabId plan = space.tabs()[0].id();
    const TabId child = space.AppendChildTab(plan, MakeTab("c1"));

    ASSERT_TRUE(space.SetTabPinned(child, true));

    EXPECT_FALSE(space.FindTab(child)->group_parent().has_value());
}

TEST(Space, NormalizeGroupsDropsAnUnknownParent) {
    Space space = MakeTitledSpace({"a", "b"});
    space.tabs()[1].SetGroupParent(TabId{987654});

    space.NormalizeGroups();

    EXPECT_FALSE(space.tabs()[1].group_parent().has_value());
}

TEST(RareSpaceIcons, OneRollInTheStatedNumberGivesOneAndEveryDrawingCanDrop) {
    std::set<std::string_view> dropped;
    constexpr std::uint32_t kRolls = kRareSpaceIconOneIn * kRareSpaceIconIds.size();
    std::size_t hits = 0;
    for (std::uint32_t roll = 0; roll < kRolls; ++roll) {
        const std::string_view icon = RareSpaceIconForRoll(roll);
        if (!icon.empty()) {
            ++hits;
            dropped.insert(icon);
            EXPECT_EQ(NormalizeSpaceIconId(icon), icon);
        }
    }
    EXPECT_EQ(hits, kRareSpaceIconIds.size());
    EXPECT_EQ(dropped.size(), kRareSpaceIconIds.size());
}

TEST(RareSpaceIcons, ThePickerDoesNotOfferThem) {
    for (const SpaceIconChoice& choice : kSpaceIconChoices) {
        for (const std::string_view rare : kRareSpaceIconIds) {
            EXPECT_NE(choice.id, rare);
        }
    }
}

}  // namespace
}  // namespace island
