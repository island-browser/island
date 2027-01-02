#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "space.h"

namespace island {
namespace {

Space MakeSpace(int tabs) {
    Space space(SpaceId{1}, "Work", SpaceColor{.argb = 0xFF0090FFU});
    for (int i = 1; i <= tabs; ++i) {
        space.AppendTab(Tab(TabId{static_cast<std::uint64_t>(i)}));
    }
    return space;
}

TEST(TabFoldersTest, MovingATabIntoAFolderPinsIt) {
    Space space = MakeSpace(3);
    ASSERT_TRUE(space.MoveTabToFolder(TabId{3}, "Reading"));
    EXPECT_TRUE(space.FindTab(TabId{3})->pinned());
    EXPECT_EQ(space.tabs().front().id(), TabId{3});
    ASSERT_NE(space.workspace().ForTab(TabId{3}), nullptr);
    EXPECT_TRUE(space.workspace().ForTab(TabId{3})->folder);
}

TEST(TabFoldersTest, UnpinningTakesTheTabOutAndTheEmptyFolderGoes) {
    Space space = MakeSpace(2);
    ASSERT_TRUE(space.MoveTabToFolder(TabId{1}, "Reading"));
    ASSERT_TRUE(space.SetTabPinned(TabId{1}, false));
    EXPECT_EQ(space.workspace().ForTab(TabId{1}), nullptr);
    EXPECT_TRUE(space.workspace().FolderNames().empty());
}

TEST(TabFoldersTest, DeletingAFolderClosesNothingAndKeepsTheTabsPinned) {
    Space space = MakeSpace(2);
    ASSERT_TRUE(space.MoveTabToFolder(TabId{1}, "Reading"));
    ASSERT_TRUE(space.MoveTabToFolder(TabId{2}, "Reading"));
    ASSERT_TRUE(space.workspace().DeleteFolder("Reading"));
    EXPECT_EQ(space.tab_count(), 2U);
    EXPECT_EQ(space.pinned_count(), 2U);
    EXPECT_EQ(space.workspace().ForTab(TabId{1}), nullptr);
}

TEST(TabFoldersTest, RenamingKeepsMembersAndRefusesATakenName) {
    Space space = MakeSpace(2);
    ASSERT_TRUE(space.MoveTabToFolder(TabId{1}, "Reading"));
    ASSERT_TRUE(space.MoveTabToFolder(TabId{2}, "Later"));
    EXPECT_FALSE(space.workspace().RenameFolder("Reading", "Later"));
    EXPECT_FALSE(space.workspace().RenameFolder("Reading", ""));
    ASSERT_TRUE(space.workspace().RenameFolder("Reading", "Docs"));
    EXPECT_EQ(space.workspace().ForTab(TabId{1})->name, "Docs");
}

TEST(TabFoldersTest, NewNamesDoNotRepeat) {
    Space space = MakeSpace(2);
    EXPECT_EQ(space.workspace().NewFolderName(), "New folder");
    ASSERT_TRUE(space.MoveTabToFolder(TabId{1}, "New folder"));
    EXPECT_EQ(space.workspace().NewFolderName(), "New folder 2");
}

TEST(TabFoldersTest, AFolderSurvivesEncodingAndOlderSessionsLoadAsBefore) {
    Space space = MakeSpace(2);
    ASSERT_TRUE(space.MoveTabToFolder(TabId{1}, "Reading"));
    const Workspace restored =
        Workspace::Decode(space.workspace().Encode(), {TabId{1}, TabId{2}});
    EXPECT_EQ(restored, space.workspace());

    auto old = space.workspace().Encode();
    std::erase_if(old.array_val.front().object_val,
                  [](const auto& member) { return member.first == "folder"; });
    const Workspace loaded = Workspace::Decode(old, {TabId{1}, TabId{2}});
    ASSERT_NE(loaded.ForTab(TabId{1}), nullptr);
    EXPECT_FALSE(loaded.ForTab(TabId{1})->folder);
}

}  // namespace
}  // namespace island
