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
    guard.Start(1, 7, "/nowhere/a.bin");
    guard.Update(1, 7, true);
    EXPECT_EQ(guard.Running(), 1U);
    guard.Update(1, 7, false);
    EXPECT_EQ(guard.Running(), 0U);
}

TEST(DownloadGuardTest, CountsADownloadOfAClosedPageUntilItsFileAppears) {
    const auto file = std::filesystem::temp_directory_path() / "island_guard_done.bin";
    std::filesystem::remove(file);
    DownloadGuard guard;
    guard.Start(1, 7, file);
    guard.BrowserClosed(7);
    EXPECT_EQ(guard.Running(), 1U);

    std::ofstream(file) << "done";
    EXPECT_EQ(guard.Running(), 0U);
    std::filesystem::remove(file);
}

TEST(CloseCardTextTest, NamesTheCountAndTheAction) {
    EXPECT_EQ(MakeCloseCardText(1, false).title, "A download is still running");
    EXPECT_EQ(MakeCloseCardText(1, false).detail, "Quitting stops it.");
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

}  // namespace
}  // namespace island
