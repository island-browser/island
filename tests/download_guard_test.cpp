#include "download_guard.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>

#include "close_card_overlay.h"
#include "press_gate.h"
#include "unsaved_probe.h"

namespace island {
namespace {

TEST(DownloadGuardTest, CountsADownloadUntilItStops) {
    DownloadGuard guard;
    EXPECT_EQ(guard.Running(), 0U);
    guard.Start(7, 1, "/nowhere/a.bin");
    guard.Update(7, 1, true, 4);
    EXPECT_EQ(guard.Running(), 1U);
    guard.Update(7, 1, false, 4);
    EXPECT_EQ(guard.Running(), 0U);
}

TEST(DownloadGuardTest, KeepsDownloadsWithTheSameNumberFromTwoProfilesApart) {
    DownloadGuard guard;
    guard.Start(7, 1, "/nowhere/a.bin");
    guard.Start(8, 1, "/nowhere/b.bin");
    EXPECT_EQ(guard.Running(), 2U);
    guard.Update(7, 1, false, 0);
    EXPECT_EQ(guard.Running(), 1U);
}

TEST(DownloadGuardTest, CountsADownloadOfAClosedPageUntilItsFileHasTheFullSize) {
    const auto file = std::filesystem::temp_directory_path() / "island_guard_part.bin";
    std::ofstream(file) << "ha";
    DownloadGuard guard;
    guard.Start(7, 1, file);
    guard.Update(7, 1, true, 4);
    guard.BrowserClosed(7);
    EXPECT_EQ(guard.Running(), 1U);

    std::ofstream(file) << "half";
    EXPECT_EQ(guard.Running(), 0U);

    guard.Update(7, 1, true, 0);
    EXPECT_EQ(guard.Running(), 1U);
    std::filesystem::remove(file);
}

TEST(DownloadGuardTest, DropsADownloadOfAClosedPageWhoseFileIsGone) {
    const auto file = std::filesystem::temp_directory_path() / "island_guard_gone.bin";
    std::filesystem::remove(file);
    DownloadGuard guard;
    guard.Start(7, 1, file);
    guard.Update(7, 1, true, 4);
    EXPECT_EQ(guard.Running(), 1U);  // the page is open and reports for itself
    guard.BrowserClosed(7);
    EXPECT_EQ(guard.Running(), 0U);
}

TEST(CloseCardTextTest, NamesWhatIsLostAndTheAction) {
    const CloseCardText quit = MakeCloseCardText(CloseKind::kQuit, 1, 0);
    EXPECT_EQ(quit.title, "A download is still running");
    EXPECT_TRUE(quit.detail.starts_with("Quitting stops it. "));
    EXPECT_EQ(quit.confirm, "Quit");

    const CloseCardText restart = MakeCloseCardText(CloseKind::kRestart, 3, 0);
    EXPECT_EQ(restart.title, "3 downloads are still running");
    EXPECT_EQ(restart.detail, "Restarting stops them.");

    EXPECT_TRUE(MakeCloseCardText(CloseKind::kTab, 0, 1, "F4")
                    .detail.ends_with("Press F4 again to close."));
    const CloseCardText tab = MakeCloseCardText(CloseKind::kTab, 0, 1);
    EXPECT_EQ(tab.title, "A page has unsaved changes");
    EXPECT_EQ(tab.detail, "Closing loses them.");
    EXPECT_EQ(tab.confirm, "Close");

    EXPECT_EQ(MakeCloseCardText(CloseKind::kDeleteSpace, 2, 1).title,
              "Unsaved changes and downloads");
    EXPECT_EQ(MakeCloseCardText(CloseKind::kDeleteSpace, 2, 1).detail, "Deleting loses both.");
    EXPECT_EQ(MakeCloseCardText(CloseKind::kSignOut, 0, 2).title, "2 pages have unsaved changes");
    EXPECT_EQ(MakeCloseCardText(CloseKind::kSignOut, 0, 2).confirm, "Sign out");
}

TEST(DownloadGuardTest, CountsOneSpaceAlone) {
    DownloadGuard guard;
    guard.Start(7, 1, "/nowhere/a.bin", 1);
    guard.Start(8, 2, "/nowhere/b.bin", 2);
    guard.Update(7, 1, true, 4);
    guard.Update(8, 2, true, 4);
    EXPECT_EQ(guard.Running(), 2U);
    EXPECT_EQ(guard.Running(2), 1U);
    EXPECT_EQ(guard.Running(3), 0U);
}

TEST(UnsavedProbeTest, ReadsOnlyAPlainYes) {
    const auto reply = [](json::Value value) {
        return json::Value::MakeObject().Set(
            "result", json::Value::MakeObject().Set("value", std::move(value)));
    };
    EXPECT_TRUE(SaysUnsaved(reply(json::Value::Bool(true))));
    EXPECT_FALSE(SaysUnsaved(reply(json::Value::Bool(false))));
    EXPECT_FALSE(SaysUnsaved(reply(json::Value::String("true"))));
    EXPECT_FALSE(SaysUnsaved(json::Value::MakeObject()));
}

TEST(HeldShortcutTest, IsARepeatWithAModifierOrOfAFunctionKey) {
    EXPECT_TRUE(IsHeldShortcut(true, true, U'w'));
    EXPECT_TRUE(IsHeldShortcut(true, false, 0xF707));  // F4
    EXPECT_FALSE(IsHeldShortcut(false, true, U'w'));
    EXPECT_FALSE(IsHeldShortcut(true, false, U'w'));
}

TEST(DownloadGuardTest, ForgetsTheDownloadsGivenUpInASpace) {
    DownloadGuard guard;
    guard.Start(7, 1, "/nowhere/a.bin", 1);
    guard.Start(8, 2, "/nowhere/b.bin", 2);
    EXPECT_EQ(guard.Stop(1).size(), 1U);
    guard.Update(7, 1, true, 4);  // a late report does not bring it back
    EXPECT_TRUE(guard.Stopped(7, 1));
    EXPECT_FALSE(guard.Stopped(8, 2));
    EXPECT_EQ(guard.Running(), 1U);
}

TEST(PressGateTest, AnIgnoredPressStartsTheDelayAgain) {
    using std::chrono::milliseconds;
    const std::chrono::steady_clock::time_point shown{};
    PressGate gate;
    gate.Start(shown);
    EXPECT_FALSE(gate.Press(shown + milliseconds(400)));
    EXPECT_FALSE(gate.Press(shown + milliseconds(600)));
    EXPECT_TRUE(gate.Press(shown + milliseconds(1100)));
}

TEST(HeldQuitTest, IsOnlyARepeatOfCommandQ) {
    EXPECT_TRUE(IsHeldQuit(true, true, U'q'));
    EXPECT_FALSE(IsHeldQuit(false, true, U'q'));
    EXPECT_FALSE(IsHeldQuit(true, false, U'q'));
    EXPECT_FALSE(IsHeldQuit(true, true, U'w'));
}

}  // namespace
}  // namespace island

namespace island {
namespace {

TEST(DownloadGuardTest, APageIsDownloadingUntilEachOfItsDownloadsEnds) {
    DownloadGuard guard;
    EXPECT_FALSE(guard.Downloading(2));
    guard.Start(2, 7, "a");
    guard.Start(3, 1, "b");
    EXPECT_TRUE(guard.Downloading(2));
    EXPECT_FALSE(guard.Downloading(1));

    guard.Update(2, 7, /*in_progress=*/false, 0);
    EXPECT_FALSE(guard.Downloading(2));
    EXPECT_TRUE(guard.Downloading(3));
}

}  // namespace
TEST(DownloadGuardTest, NewTabCloseTabAndQuitAreNotLeftToThePage) {
    EXPECT_TRUE(IsReservedShortcut(true, U't'));
    EXPECT_TRUE(IsReservedShortcut(true, U'w'));
    EXPECT_TRUE(IsReservedShortcut(true, U'Q'));
    EXPECT_FALSE(IsReservedShortcut(false, U'w'));
    EXPECT_FALSE(IsReservedShortcut(true, U's'));
}

}  // namespace island
