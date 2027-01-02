#include "tab_folders.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "browser_chrome.h"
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

TEST(TabFoldersTest, ThePaletteOffersOnlyWhatCanBeDone) {
    Space space = MakeSpace(2);
    ASSERT_TRUE(space.MoveTabToFolder(TabId{1}, "Reading"));
    const auto titles = [&](std::optional<TabId> tab) {
        std::vector<std::string> result;
        for (const auto& row : FolderPaletteCommands(space.workspace(), tab)) {
            result.push_back(row.title);
        }
        return result;
    };
    EXPECT_EQ(titles(TabId{1}),
              (std::vector<std::string>{"Move tab to new folder", "Remove tab from folder",
                                        "Rename folder Reading", "Delete folder Reading"}));
    EXPECT_EQ(titles(TabId{2}),
              (std::vector<std::string>{"Move tab to new folder", "Move tab to folder Reading",
                                        "Rename folder Reading", "Delete folder Reading"}));
    const auto command = ParseFolderCommandId("folder:move:Reading");
    ASSERT_TRUE(command.has_value());
    EXPECT_EQ(command->name, "Reading");
    EXPECT_FALSE(ParseFolderCommandId("folder:move:").has_value());
}

TEST(TabFoldersTest, FoldersAndLoosePinnedTabsComeBeforeGroups) {
    std::vector<TabStripEntrySnapshot> tabs(4);
    tabs[0].pinned = true;  // loose pinned
    tabs[1].pinned = true;
    tabs[1].collection = "Reading";
    tabs[1].folder = true;
    tabs[2].collection = "Group";
    std::vector<std::size_t> order;
    for (const auto& row : BrowserChrome::WorkspaceRows(tabs)) {
        order.push_back(row.index);
    }
    EXPECT_EQ(order, (std::vector<std::size_t>{1, 0, 2, 3}));
}

}  // namespace
}  // namespace island
