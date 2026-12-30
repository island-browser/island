#include "download_list.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "downloads_card_overlay.h"

namespace island {
namespace {

class DownloadListTest : public testing::Test {
  protected:
    void SetUp() override {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        folder_ = std::filesystem::temp_directory_path() /
                  ("island-download-list-" + std::to_string(stamp));
        std::filesystem::create_directories(folder_);
    }
    void TearDown() override { std::filesystem::remove_all(folder_); }

    std::filesystem::path Write(const char* name, std::size_t bytes) {
        const std::filesystem::path path = folder_ / name;
        std::ofstream(path, std::ios::binary) << std::string(bytes, 'x');
        return path;
    }

    std::filesystem::path folder_;
    DownloadList list_;
};

TEST_F(DownloadListTest, NewestFirstAndTheButtonStaysAfterClear) {
    EXPECT_FALSE(list_.used());
    list_.Start({1, 1}, folder_ / "a.zip", "example.com");
    list_.Start({1, 2}, folder_ / "b.zip", "example.com");
    ASSERT_EQ(list_.rows().size(), 2U);
    EXPECT_EQ(list_.rows()[0].name, "b.zip");

    list_.Update({1, 1}, {.received = 5, .total = 5, .state = DownloadState::kDone});
    list_.ClearFinished();
    ASSERT_EQ(list_.rows().size(), 1U);
    EXPECT_EQ(list_.rows()[0].name, "b.zip");
    EXPECT_TRUE(list_.used());
}

TEST_F(DownloadListTest, SameNumberFromTwoPagesStaysTwoDownloads) {
    list_.Start({1, 7}, folder_ / "one", "");
    list_.Start({2, 7}, folder_ / "two", "");
    list_.Update({2, 7}, {.received = 1, .state = DownloadState::kCancelled});
    EXPECT_EQ(list_.Find({1, 7})->state, DownloadState::kRunning);
    EXPECT_EQ(list_.Find({2, 7})->state, DownloadState::kCancelled);
}

TEST_F(DownloadListTest, ReportsForAnUnknownOrFinishedDownloadDoNothing) {
    list_.Update({1, 1}, {.received = 1});
    EXPECT_TRUE(list_.rows().empty());
    list_.Start({1, 1}, folder_ / "a", "");
    list_.Update({1, 1}, {.state = DownloadState::kCancelled});
    list_.Update({1, 1}, {.received = 9, .state = DownloadState::kRunning});
    EXPECT_EQ(list_.Find({1, 1})->state, DownloadState::kCancelled);
}

TEST_F(DownloadListTest, UnknownSizeShowsWhatArrivedAndNoProgress) {
    list_.Start({1, 1}, folder_ / "a", "example.com");
    list_.Update({1, 1}, {.received = 12'000'000, .total = 0});
    EXPECT_FALSE(list_.Progress().has_value());
    EXPECT_TRUE(list_.Running());
    EXPECT_EQ(DownloadDetailText(list_.rows()[0]), "example.com \xC2\xB7 12 MB");
}

TEST_F(DownloadListTest, ProgressCoversRunningDownloadsOfKnownSize) {
    list_.Start({1, 1}, folder_ / "a", "");
    list_.Start({1, 2}, folder_ / "b", "");
    list_.Update({1, 1}, {.received = 25, .total = 100});
    list_.Update({1, 2}, {.received = 75, .total = 100});
    EXPECT_DOUBLE_EQ(*list_.Progress(), 0.5);
    list_.Update({1, 2}, {.received = 75, .total = 100, .state = DownloadState::kPaused});
    EXPECT_DOUBLE_EQ(*list_.Progress(), 0.25);
}

TEST_F(DownloadListTest, ClosedPageShowsNoInventedPercentAndFinishesByItsFile) {
    const std::filesystem::path path = Write("part.bin", 40);
    list_.Start({1, 1}, path, "");
    list_.Update({1, 1}, {.received = 10, .total = 100});
    list_.PageGone(1);
    list_.CheckFiles();
    EXPECT_FALSE(list_.Progress().has_value());
    EXPECT_EQ(list_.rows()[0].received, 40);
    EXPECT_EQ(DownloadDetailText(list_.rows()[0]), "40 B");

    Write("part.bin", 100);
    list_.CheckFiles();
    EXPECT_EQ(list_.rows()[0].state, DownloadState::kDone);
}

TEST_F(DownloadListTest, ClosedPageThatStoppedShortIsNotRunningAndCanBeCleared) {
    list_.Start({1, 1}, Write("half.bin", 40), "example.com");
    list_.Update({1, 1}, {.received = 10, .total = 100});
    list_.PageGone(1);
    list_.CheckFiles();
    EXPECT_FALSE(list_.Running());
    EXPECT_TRUE(IsDownloadClearable(list_.rows()[0]));
    list_.ClearFinished();
    EXPECT_TRUE(list_.rows().empty());
}

TEST_F(DownloadListTest, AFailedDownloadComesBackWhenItIsReportedAgain) {
    list_.Start({1, 1}, Write("a.bin", 4), "example.com");
    list_.Update({1, 1}, {.state = DownloadState::kFailed, .reason = "network error"});
    list_.Update({1, 1}, {.received = 4, .total = 8});
    EXPECT_EQ(list_.rows()[0].state, DownloadState::kRunning);
    list_.Update({1, 1}, {.received = 8, .total = 8, .state = DownloadState::kDone});
    EXPECT_EQ(list_.rows()[0].state, DownloadState::kDone);
}

TEST(DownloadActionsTest, ARowOffersWhatCanStillBeDone) {
    DownloadRow row;
    EXPECT_EQ(DownloadActionsFor(row).first, DownloadAction::kPause);
    EXPECT_EQ(DownloadActionsFor(row).second, DownloadAction::kCancel);
    row.state = DownloadState::kPaused;
    EXPECT_EQ(DownloadActionsFor(row).first, DownloadAction::kResume);
    row.reporting = false;
    EXPECT_FALSE(DownloadActionsFor(row).first.has_value());
    EXPECT_FALSE(DownloadActionsFor(row).second.has_value());
    row.state = DownloadState::kDone;
    EXPECT_EQ(DownloadActionsFor(row).second, DownloadAction::kReveal);
    row.missing = true;
    EXPECT_FALSE(DownloadActionsFor(row).second.has_value());
    row.state = DownloadState::kFailed;
    EXPECT_FALSE(DownloadActionsFor(row).first.has_value());
}

TEST(DownloadTextTest, LongSitesKeepTheDomainTheyEndWith) {
    EXPECT_EQ(ElideDownloadSite("example.com", 24), "example.com");
    EXPECT_EQ(ElideDownloadSite("paypal.com.account-check.attacker-example.net", 24),
              "\xE2\x80\xA6"
              "ck.attacker-example.net");
}

TEST_F(DownloadListTest, ClosedPageWhoseFileIsGoneHasStopped) {
    list_.Start({1, 1}, folder_ / "never-written", "");
    list_.PageGone(1);
    list_.CheckFiles();
    EXPECT_EQ(list_.rows()[0].state, DownloadState::kFailed);
    EXPECT_EQ(DownloadDetailText(list_.rows()[0]), "Failed: stopped");
}

TEST_F(DownloadListTest, FinishedFileRemovedLaterIsMissingUntilItReturns) {
    const std::filesystem::path path = Write("done.pdf", 3);
    list_.Start({1, 1}, path, "example.com");
    list_.Update({1, 1}, {.received = 3, .total = 3, .state = DownloadState::kDone});
    list_.CheckFiles();
    EXPECT_FALSE(list_.rows()[0].missing);
    std::filesystem::remove(path);
    list_.CheckFiles();
    EXPECT_TRUE(list_.rows()[0].missing);
    EXPECT_EQ(DownloadDetailText(list_.rows()[0]), "example.com \xC2\xB7 Moved or deleted");
    Write("done.pdf", 3);
    list_.CheckFiles();
    EXPECT_FALSE(list_.rows()[0].missing);
}

TEST(DownloadTextTest, SizesUseTheUnitOfTheTotal) {
    EXPECT_EQ(DownloadSizeText(12'000'000, 48'000'000), "12 of 48 MB");
    EXPECT_EQ(DownloadSizeText(900'000, 48'000'000), "0.9 of 48 MB");
    EXPECT_EQ(DownloadSizeText(1'500'000'000, 2'000'000'000), "1.5 of 2 GB");
    EXPECT_EQ(DownloadSizeText(340'000, 0), "340 KB");
    EXPECT_EQ(DownloadSizeText(0, -1), "0 B");
}

TEST(DownloadTextTest, SiteIsTheFilesHostOrThePagesForAMadeFile) {
    EXPECT_EQ(DownloadSite("https://user@files.example.com/a.zip?x=1", ""), "files.example.com");
    EXPECT_EQ(DownloadSite("data:text/plain,hi", "https://example.com/page"), "example.com");
    EXPECT_EQ(DownloadSite("blob:https://app.example.com/1234", ""), "app.example.com");
    EXPECT_EQ(DownloadSite("data:text/plain,hi", "data:text/html,x"), "");
}

TEST(DownloadTextTest, LongNamesKeepTheirEnd) {
    EXPECT_EQ(ElideDownloadName("short.txt", 32), "short.txt");
    EXPECT_EQ(ElideDownloadName("abcdefghijklmnop.tar.gz", 11),
              "abcde\xE2\x80\xA6"
              "ar.gz");
    // Cut between characters, never inside one.
    EXPECT_EQ(ElideDownloadName("\xD1\x84\xD0\xB0\xD0\xB9\xD0\xBB-\xD0\xB4\xD0\xB0.txt", 7),
              "\xD1\x84\xD0\xB0\xD0\xB9\xE2\x80\xA6txt");
}

TEST(DownloadsCardBoundsTest, HangsUnderTheButtonOrAboveItAndStaysInTheWindow) {
    const DipRect area{.x = 0, .y = 0, .width = 1200, .height = 800};
    const int height = DownloadsCardOverlay::ContentHeight(2);
    const DipRect below = DownloadsCardOverlay::CardBounds(
        {.x = 1100, .y = 12, .width = 28, .height = 28}, area, height);
    EXPECT_EQ(below.y, 46);
    EXPECT_EQ(below.x + below.width, 1128);
    // A button in the sidebar footer: no room below, and too far left to share a right edge.
    const DipRect above = DownloadsCardOverlay::CardBounds(
        {.x = 120, .y = 760, .width = 36, .height = 36}, area, height);
    EXPECT_EQ(above.y + above.height, 754);
    EXPECT_EQ(above.x, DownloadsCardOverlay::kMarginDip);
    // The shadow and hairline still fit, or CEF cuts the overlay and squeezes the card.
    EXPECT_GE(
        OverlayCard::OverlayBoundsForContent(CefRect(above.x, above.y, above.width, height)).x, 0);
}

TEST(DownloadsCardBoundsTest, SixRowsShowBeforeItScrolls) {
    EXPECT_EQ(DownloadsCardOverlay::ContentHeight(6), DownloadsCardOverlay::ContentHeight(20));
    EXPECT_LT(DownloadsCardOverlay::ContentHeight(5), DownloadsCardOverlay::ContentHeight(6));
}

}  // namespace
}  // namespace island
