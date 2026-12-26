#include "download_guard.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>

#include "close_card_overlay.h"
#include "press_gate.h"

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

TEST(CloseCardTextTest, NamesTheCountAndTheAction) {
    EXPECT_EQ(MakeCloseCardText(1, false).title, "A download is still running");
    EXPECT_TRUE(MakeCloseCardText(1, false).detail.starts_with("Quitting stops it. "));
    EXPECT_EQ(MakeCloseCardText(3, true).title, "3 downloads are still running");
    EXPECT_EQ(MakeCloseCardText(3, true).detail, "Restarting stops them.");
    EXPECT_EQ(MakeCloseCardText(3, true).confirm, "Restart");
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
}  // namespace island
