#include "history_recorder.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <string>
#include <vector>

#include "start_tiles.h"

namespace island {
namespace {

std::filesystem::path HistoryPath(std::string_view name) {
    static std::atomic<std::uint64_t> sequence{0};
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() /
        ("island_history_" + std::string(name) + "_" + std::to_string(sequence.fetch_add(1)));
    std::filesystem::remove_all(directory);
    return directory / "history" / "index.seg";
}

HistoryRecorder::Options TestOptions(const std::filesystem::path& path,
                                     std::size_t max_entries = 50'000) {
    return {.segment_path = path,
            .max_entries = max_entries,
            .flush_every_ingests = 1,
            .flush_interval = std::chrono::hours(1)};
}

TEST(HistoryRecorderTest, GivenNavigationUrlsWhenRecordedThenOnlyPrivateSafeWebPagesEnterHistory) {
    HistoryRecorder recorder(TestOptions(HistoryPath("privacy")));

    EXPECT_TRUE(recorder.RecordNavigation("https://example.test/path#fragment", "Example", 100));
    EXPECT_TRUE(recorder.RecordNavigation("HTTP://example.test/other", "Other", 101));
    EXPECT_FALSE(recorder.RecordNavigation("data:text/html,secret", "Secret", 102));
    EXPECT_FALSE(recorder.RecordNavigation("file:///tmp/a", "File", 103));
    EXPECT_FALSE(recorder.RecordNavigation("about:blank", "Blank", 104));
    EXPECT_FALSE(recorder.RecordNavigation("https://user:pass@example.test/", "Private", 105));
    EXPECT_FALSE(recorder.RecordNavigation("https://private.test/", "Private mode", 106, true));

    recorder.WaitForIdleForTest();
    EXPECT_EQ(recorder.EntryCountForTest(), 2U);
    const std::vector<HistoryResult> results = recorder.QueryForTest("example", 200);
    ASSERT_EQ(results.size(), 2U);
    EXPECT_EQ(results[0].url.find('#'), std::string::npos);
    EXPECT_EQ(results[1].url.find('#'), std::string::npos);
}

TEST(HistoryRecorderTest, GivenAPartialLastWordThenItMatchesAsAPrefixAndSyntaxIsInert) {
    HistoryRecorder recorder(TestOptions(HistoryPath("prefix")));
    ASSERT_TRUE(recorder.RecordNavigation("https://quokka.test/", "Quokka Habitat Guide", 100));

    EXPECT_EQ(recorder.QueryForTest("quok", 200).size(), 1U);
    EXPECT_EQ(recorder.QueryForTest("habitat qu", 200).size(), 1U);
    EXPECT_EQ(recorder.QueryForTest("\"quok", 200).size(), 1U);
    EXPECT_TRUE(recorder.QueryForTest("\"*-", 200).empty());
    EXPECT_TRUE(recorder.QueryForTest("zeppelin", 200).empty());
}

TEST(HistoryRecorderTest, GivenRepeatedVisitsAndALateTitleThenResultsDeduplicateAndCountVisits) {
    HistoryRecorder recorder(TestOptions(HistoryPath("dedupe")));
    ASSERT_TRUE(recorder.RecordNavigation("https://repeat.test/docs#one", "Old title", 100));
    ASSERT_TRUE(recorder.UpdateTitle("https://repeat.test/docs#two", "New Docs title"));
    ASSERT_TRUE(recorder.RecordNavigation("https://other.test/docs", "Other Docs", 150));
    ASSERT_TRUE(recorder.RecordNavigation("https://repeat.test/docs", "New Docs title", 200));

    const std::vector<HistoryResult> results = recorder.QueryForTest("docs", 300);

    ASSERT_EQ(results.size(), 2U);
    EXPECT_EQ(results[0].url, "https://repeat.test/docs");
    EXPECT_EQ(results[0].title, "New Docs title");
    EXPECT_EQ(results[0].visited_at_ms, 200U);
    EXPECT_EQ(results[0].visit_count, 2U);
    EXPECT_EQ(results[1].visit_count, 1U);
}

TEST(HistoryRecorderTest, GivenMoreThanTheCapWhenRecordedThenTheOldestVisitsAreDropped) {
    HistoryRecorder recorder(TestOptions(HistoryPath("cap"), 3));
    const std::vector<std::string> names{"alpha", "bravo", "charlie", "delta", "echo"};
    for (std::size_t index = 0; index < names.size(); ++index) {
        ASSERT_TRUE(recorder.RecordNavigation("https://" + names[index] + ".test/", names[index],
                                              (index + 1) * 100));
    }

    recorder.WaitForIdleForTest();
    EXPECT_EQ(recorder.EntryCountForTest(), 3U);
    EXPECT_TRUE(recorder.QueryForTest("alpha", 1'000).empty());
    EXPECT_TRUE(recorder.QueryForTest("bravo", 1'000).empty());
    EXPECT_EQ(recorder.QueryForTest("echo", 1'000).size(), 1U);
}

TEST(HistoryRecorderTest, GivenAFlushedSegmentWhenReopenedThenItRebuildsAndCanFlushAgain) {
    const std::filesystem::path path = HistoryPath("reopen");
    {
        HistoryRecorder recorder(TestOptions(path));
        ASSERT_TRUE(recorder.RecordNavigation("https://first.test/docs", "First Docs", 100));
        ASSERT_TRUE(
            recorder.UpdateTitle("https://first.test/docs#section", "First Docs (renamed)"));
        recorder.WaitForIdleForTest();
    }

    {
        HistoryRecorder recorder(TestOptions(path));
        EXPECT_EQ(recorder.EntryCountForTest(), 1U);
        const std::vector<HistoryResult> rebuilt = recorder.QueryForTest("renamed", 150);
        ASSERT_EQ(rebuilt.size(), 1U);
        EXPECT_EQ(rebuilt[0].title, "First Docs (renamed)");
        ASSERT_TRUE(recorder.RecordNavigation("https://second.test/docs", "Second Docs", 200));
        recorder.WaitForIdleForTest();
        EXPECT_EQ(recorder.QueryForTest("docs", 300).size(), 2U);
    }

    HistoryRecorder reopened(TestOptions(path));
    EXPECT_EQ(reopened.EntryCountForTest(), 2U);
    EXPECT_EQ(reopened.QueryForTest("docs", 300).size(), 2U);
}

TEST(HistoryRecorderTest, GivenStoredHistoryWhenClearedThenMemoryAndSegmentAreReset) {
    const std::filesystem::path path = HistoryPath("clear");
    HistoryRecorder recorder(TestOptions(path));
    ASSERT_TRUE(recorder.RecordNavigation("https://example.test/docs", "Docs", 100));
    recorder.WaitForIdleForTest();
    ASSERT_TRUE(std::filesystem::exists(path));
    std::filesystem::path quarantined = path;
    quarantined += ".corrupt-123";
    std::filesystem::copy_file(path, quarantined);

    bool callback_result = false;
    recorder.ClearAsync([&callback_result](bool cleared) { callback_result = cleared; });
    recorder.WaitForIdleForTest();

    EXPECT_TRUE(callback_result);
    EXPECT_EQ(recorder.EntryCountForTest(), 0U);
    EXPECT_TRUE(recorder.QueryForTest("docs", 200).empty());
    EXPECT_FALSE(std::filesystem::exists(path));
    EXPECT_FALSE(std::filesystem::exists(quarantined));
}

TEST(HistoryRecorderTest, GivenRepeatedVisitsWhenMostVisitedThenTheFrequentHostsComeFirst) {
    HistoryRecorder recorder(TestOptions(HistoryPath("most_visited")));
    ASSERT_TRUE(recorder.RecordNavigation("https://quiet.test/", "Quiet", 500));
    ASSERT_TRUE(recorder.RecordNavigation("https://busy.test/a", "Busy A", 100));
    ASSERT_TRUE(recorder.RecordNavigation("https://busy.test/b", "Busy B", 200));
    ASSERT_TRUE(recorder.RecordNavigation("https://busy.test/a", "Busy A again", 300));
    ASSERT_TRUE(recorder.RecordNavigation("https://mid.test/", "Mid", 400));
    ASSERT_TRUE(recorder.RecordNavigation("https://mid.test/", "Mid", 450));

    const std::vector<HistoryResult> all = recorder.MostVisitedForTest(10);
    // Visits are counted per host: busy.test has three visits and is represented by its most
    // recent page. Visit count first, then the latest visit; one visit each for quiet.test.
    ASSERT_EQ(all.size(), 3U);
    EXPECT_EQ(all[0].url, "https://busy.test/a");
    EXPECT_EQ(all[0].title, "Busy A again");
    EXPECT_EQ(all[0].visit_count, 3U);
    EXPECT_EQ(all[1].url, "https://mid.test/");
    EXPECT_EQ(all[1].visit_count, 2U);
    EXPECT_EQ(all[2].url, "https://quiet.test/");

    const std::vector<HistoryResult> top_two = recorder.MostVisitedForTest(2);
    ASSERT_EQ(top_two.size(), 2U);
    EXPECT_EQ(top_two[1].url, "https://mid.test/");
}

TEST(HistoryRecorderTest, GivenManyPagesOfOneHostThenTheTileLimitStillReachesOtherSites) {
    HistoryRecorder recorder(TestOptions(HistoryPath("host_limit")));
    std::uint64_t when = 1;
    // Sixty pages of one host, each visited twice: at page level they would fill any top list.
    for (int page = 0; page < 60; ++page) {
        const std::string url = "https://docs.test/page" + std::to_string(page);
        ASSERT_TRUE(recorder.RecordNavigation(url, "Docs", when++));
        ASSERT_TRUE(recorder.RecordNavigation(url, "Docs", when++));
    }
    for (int site = 0; site < 6; ++site) {
        ASSERT_TRUE(recorder.RecordNavigation("https://site" + std::to_string(site) + ".test/",
                                              "Site", when++));
    }

    const std::vector<StartTile> tiles = BuildStartTiles(recorder.MostVisitedForTest(6));

    ASSERT_EQ(tiles.size(), 6U);
    EXPECT_EQ(tiles[0].host, "docs.test");
    EXPECT_EQ(tiles[1].host, "site5.test");
    EXPECT_EQ(tiles[5].host, "site1.test");
}

std::pair<std::vector<HistoryResult>, bool> List(HistoryRecorder& recorder, std::string filter,
                                                 std::size_t limit = 50) {
    std::pair<std::vector<HistoryResult>, bool> listed;
    recorder.ListAsync(std::move(filter), limit,
                       [&listed](std::vector<HistoryResult> visits, bool more) {
                           listed = {std::move(visits), more};
                       });
    recorder.WaitForIdleForTest();
    return listed;
}

TEST(HistoryRecorderTest, ListsVisitsNewestFirstWithARunOfOneAddressOnce) {
    HistoryRecorder recorder(TestOptions(HistoryPath("list")));
    ASSERT_TRUE(recorder.RecordNavigation("https://a.test/", "Alpha", 100));
    ASSERT_TRUE(recorder.RecordNavigation("https://b.test/", "Beta page", 200));
    ASSERT_TRUE(recorder.RecordNavigation("https://b.test/", "Beta page", 201));
    ASSERT_TRUE(recorder.RecordNavigation("https://a.test/", "Alpha", 300));

    const auto [all, more] = List(recorder, "");
    ASSERT_EQ(all.size(), 3U);
    EXPECT_EQ(all[0].visited_at_ms, 300U);
    EXPECT_EQ(all[1].visited_at_ms, 201U);
    EXPECT_EQ(all[2].visited_at_ms, 100U);
    EXPECT_FALSE(more);
    EXPECT_EQ(List(recorder, "PAGE b.te").first.size(), 1U);
    EXPECT_TRUE(List(recorder, "beta alpha").first.empty());
    const auto [first, rest] = List(recorder, "", 2);
    EXPECT_EQ(first.size(), 2U);
    EXPECT_TRUE(rest);
}

TEST(HistoryRecorderTest, AForgottenPageIsGoneAfterARestart) {
    const std::filesystem::path path = HistoryPath("forget");
    bool forgotten = false;
    {
        HistoryRecorder recorder(TestOptions(path));
        ASSERT_TRUE(recorder.RecordNavigation("https://secret.test/", "Secret", 100));
        ASSERT_TRUE(recorder.RecordNavigation("https://kept.test/", "Kept", 200));
        ASSERT_TRUE(recorder.RecordNavigation("https://secret.test/", "Secret", 300));
        recorder.ForgetAsync("https://secret.test/", [&forgotten](bool ok) { forgotten = ok; });
        recorder.WaitForIdleForTest();
        EXPECT_TRUE(forgotten);
        EXPECT_TRUE(recorder.QueryForTest("secret", 400).empty());
    }
    HistoryRecorder reopened(TestOptions(path));
    const auto [visits, more] = List(reopened, "");
    ASSERT_EQ(visits.size(), 1U);
    EXPECT_EQ(visits[0].url, "https://kept.test/");
    EXPECT_TRUE(reopened.QueryForTest("secret", 400).empty());
}

TEST(HistoryRecorderTest, AQueryWordMatchesOnlyFromTheStartOfAWord) {
    HistoryRecorder recorder(TestOptions(HistoryPath("word-start")));
    ASSERT_TRUE(recorder.RecordNavigation("https://docs.test/a/Quokka-facts", "Привет мир", 100));

    for (const char* query : {"quok", "QUOK", "fact", "При", "doc quok"}) {
        EXPECT_EQ(recorder.QueryForTest(query, 200).size(), 1U) << query;
    }
    for (const char* query : {"uokka", "ocs", "вет", "quok zebra"}) {
        EXPECT_TRUE(recorder.QueryForTest(query, 200).empty()) << query;
    }
}

// History saved by Island 0.8.1, which lowercased only ASCII: "Привет МИР" at https://a.test/
// and "Ёлка ΑΘΗΝΑ" at https://b.test/.
constexpr unsigned char kAsciiOnlySegment[] = {
    0x49, 0x53, 0x53, 0x30, 0x01, 0x00, 0x58, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x58, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x7b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xd3, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x47, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1a, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x1e, 0xbc, 0x58, 0xe4, 0x0f, 0x68, 0x74, 0x74, 0x70, 0x73, 0x3a, 0x2f,
    0x2f, 0x61, 0x2e, 0x74, 0x65, 0x73, 0x74, 0x2f, 0x13, 0xd0, 0x9f, 0xd1, 0x80, 0xd0, 0xb8, 0xd0,
    0xb2, 0xd0, 0xb5, 0xd1, 0x82, 0x20, 0xd0, 0x9c, 0xd0, 0x98, 0xd0, 0xa0, 0x64, 0x02, 0x03, 0x01,
    0x14, 0x69, 0x73, 0x6c, 0x61, 0x6e, 0x64, 0x2d, 0x68, 0x69, 0x73, 0x74, 0x6f, 0x72, 0x79, 0x2d,
    0x76, 0x69, 0x73, 0x69, 0x74, 0x0f, 0x68, 0x74, 0x74, 0x70, 0x73, 0x3a, 0x2f, 0x2f, 0x62, 0x2e,
    0x74, 0x65, 0x73, 0x74, 0x2f, 0x13, 0xd0, 0x81, 0xd0, 0xbb, 0xd0, 0xba, 0xd0, 0xb0, 0x20, 0xce,
    0x91, 0xce, 0x98, 0xce, 0x97, 0xce, 0x9d, 0xce, 0x91, 0xc8, 0x01, 0x02, 0x03, 0x01, 0x14, 0x69,
    0x73, 0x6c, 0x61, 0x6e, 0x64, 0x2d, 0x68, 0x69, 0x73, 0x74, 0x6f, 0x72, 0x79, 0x2d, 0x76, 0x69,
    0x73, 0x69, 0x74, 0x01, 0x61, 0x00, 0x02, 0x01, 0x62, 0x02, 0x02, 0x05, 0x68, 0x74, 0x74, 0x70,
    0x73, 0x04, 0x03, 0x04, 0x74, 0x65, 0x73, 0x74, 0x07, 0x03, 0x0a, 0xce, 0x91, 0xce, 0x98, 0xce,
    0x97, 0xce, 0x9d, 0xce, 0x91, 0x0a, 0x02, 0x08, 0xd0, 0x81, 0xd0, 0xbb, 0xd0, 0xba, 0xd0, 0xb0,
    0x0c, 0x02, 0x06, 0xd0, 0x9c, 0xd0, 0x98, 0xd0, 0xa0, 0x0e, 0x02, 0x0c, 0xd0, 0x9f, 0xd1, 0x80,
    0xd0, 0xb8, 0xd0, 0xb2, 0xd0, 0xb5, 0xd1, 0x82, 0x10, 0x02, 0x01, 0x01, 0x01, 0x02, 0x02, 0x01,
    0x01, 0x02, 0x01, 0x01, 0x01, 0x02, 0x01, 0x02, 0x01, 0x01, 0x01, 0x01, 0x3d, 0xd3, 0x7d, 0xcf,
    0x49, 0x53, 0x53, 0x30,
};

TEST(HistoryRecorderTest, HistorySavedBeforeFullCaseFoldingIsKeptAndReindexed) {
    const std::filesystem::path path = HistoryPath("old-folding");
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(kAsciiOnlySegment), sizeof(kAsciiOnlySegment));

    HistoryRecorder recorder(TestOptions(path));
    EXPECT_EQ(recorder.EntryCountForTest(), 2U);
    for (const char* query : {"привет", "мир", "ёлка", "ЁЛКА", "елка", "αθηνα"}) {
        const std::vector<HistoryResult> results = recorder.QueryForTest(query, 300);
        ASSERT_EQ(results.size(), 1U) << query;
        // Above the score of a prefix-only match: the index itself found the word.
        EXPECT_GT(results[0].score, 1e-3) << query;
    }
}

TEST(HistoryRecorderTest, SearchIgnoresCaseInCyrillicAndGreekAsAWordIsTyped) {
    HistoryRecorder recorder(TestOptions(HistoryPath("folding")));
    ASSERT_TRUE(recorder.RecordNavigation("https://a.test/", "Ёжик Ὀδός ΣΟΦΟΣ", 100));

    for (const char* query : {"ёж", "ЁЖИК", "ежик", "σοφοσ", "σοφος", "ΣΟΦ"}) {
        EXPECT_EQ(recorder.QueryForTest(query, 200).size(), 1U) << query;
    }
    // And the other way round: a title written without the dots is found with them.
    ASSERT_TRUE(recorder.RecordNavigation("https://b.test/", "Зеленый Мед", 101));
    for (const char* query : {"зелёный", "МЁД"}) {
        EXPECT_EQ(recorder.QueryForTest(query, 200).size(), 1U) << query;
    }
}

std::vector<std::string> SavedUrls(const std::filesystem::path& path) {
    HistoryRecorder recorder(TestOptions(path));
    std::vector<std::string> urls;
    for (const HistoryResult& result : recorder.QueryForTest("test", 1000, 50)) {
        urls.push_back(result.url);
    }
    std::sort(urls.begin(), urls.end());
    return urls;
}

void SaveTwoVisits(const std::filesystem::path& path) {
    HistoryRecorder recorder(TestOptions(path));
    ASSERT_TRUE(recorder.RecordNavigation("https://a.test/", "Alpha", 100));
    ASSERT_TRUE(recorder.RecordNavigation("https://b.test/", "Beta", 200));
    recorder.WaitForIdleForTest();
}

const std::vector<std::string> kBothUrls = {"https://a.test/", "https://b.test/"};

std::filesystem::path With(std::filesystem::path path, const char* suffix) {
    path += suffix;
    return path;
}

// What is on disk at each step of a rebuild is what a kill or a power cut there would leave.
TEST(HistoryRecorderTest, HistorySurvivesBeingStoppedAtEveryStepOfTheRebuild) {
    const std::filesystem::path path = HistoryPath("interrupted");
    SaveTwoVisits(path);
    std::vector<std::filesystem::path> snapshots;
    std::vector<std::string> steps;
    {
        auto options = TestOptions(path);
        options.on_rebuild_step = [&](std::string_view step) {
            const std::filesystem::path copy = HistoryPath("interrupted-at-" + std::string(step));
            std::filesystem::remove_all(copy.parent_path());
            std::filesystem::create_directories(copy.parent_path().parent_path());
            std::filesystem::copy(path.parent_path(), copy.parent_path(),
                                  std::filesystem::copy_options::recursive);
            snapshots.push_back(copy);
            steps.emplace_back(step);
        };
        HistoryRecorder recorder(options);
        recorder.WaitForIdleForTest();
    }
    ASSERT_EQ(steps, (std::vector<std::string>{"ingested", "written", "verified", "replaced"}));
    for (std::size_t index = 0; index < snapshots.size(); ++index) {
        EXPECT_EQ(SavedUrls(snapshots[index]), kBothUrls) << steps[index];
        // And the start after that one.
        EXPECT_EQ(SavedUrls(snapshots[index]), kBothUrls) << steps[index];
    }
}

TEST(HistoryRecorderTest, HalfWrittenRebuildFilesDoNotHarmTheSavedHistory) {
    const std::filesystem::path path = HistoryPath("half-written");
    SaveTwoVisits(path);
    std::ofstream(With(path, ".rebuild"), std::ios::binary) << "cut off";
    std::ofstream(With(path, ".rebuild.tmp"), std::ios::binary) << "cut off";

    EXPECT_EQ(SavedUrls(path), kBothUrls);
    EXPECT_FALSE(std::filesystem::exists(With(path, ".rebuild")));
    EXPECT_FALSE(std::filesystem::exists(With(path, ".rebuild.tmp")));
}

TEST(HistoryRecorderTest, AFailedRebuildWriteKeepsTheSavedHistory) {
    const std::filesystem::path path = HistoryPath("failed-write");
    SaveTwoVisits(path);
    // A folder where the file should be written makes the write fail, as a full disk would.
    std::filesystem::create_directories(With(path, ".rebuild.tmp") / "occupied");

    EXPECT_EQ(SavedUrls(path), kBothUrls);
    std::filesystem::remove_all(With(path, ".rebuild.tmp"));
    EXPECT_EQ(SavedUrls(path), kBothUrls);
}

TEST(HistoryRecorderTest, ARebuildThatFailedAtStartIsDoneAtTheNextFlush) {
    const std::filesystem::path path = HistoryPath("owed");
    SaveTwoVisits(path);
    std::filesystem::create_directories(With(path, ".rebuild.tmp") / "occupied");
    {
        HistoryRecorder recorder(TestOptions(path));
        recorder.WaitForIdleForTest();
        std::filesystem::remove_all(With(path, ".rebuild.tmp"));
        ASSERT_TRUE(recorder.RecordNavigation("https://c.test/", "Gamma", 300));
        recorder.WaitForIdleForTest();
    }
    EXPECT_EQ(SavedUrls(path),
              (std::vector<std::string>{"https://a.test/", "https://b.test/", "https://c.test/"}));
}

TEST(HistoryRecorderTest, AMergedBackupThatCannotBeDeletedNeverBringsAnEntryBack) {
    const std::filesystem::path path = HistoryPath("stuck-backup");
    SaveTwoVisits(path);
    std::filesystem::rename(path, With(path, ".rebuild-backup"));
    auto stuck = TestOptions(path);
    stuck.remove_backup = [](const std::filesystem::path&) {};
    {
        HistoryRecorder recorder(stuck);
        recorder.WaitForIdleForTest();
        ASSERT_TRUE(std::filesystem::exists(With(path, ".rebuild-backup")));
    }
    // Stands for anything that drops entries after the merge, such as the entry limit.
    std::filesystem::remove(path);
    {
        HistoryRecorder recorder(stuck);
        EXPECT_EQ(recorder.EntryCountForTest(), 0U);
    }
    // Once it can be deleted, it is, with its marker.
    EXPECT_TRUE(SavedUrls(path).empty());
    EXPECT_FALSE(std::filesystem::exists(With(path, ".rebuild-backup")));
    EXPECT_FALSE(std::filesystem::exists(With(path, ".rebuild-backup.merged")));
}

TEST(HistoryRecorderTest, ClearingFailsWhileABackupStaysAndItIsNotMergedLater) {
    const std::filesystem::path path = HistoryPath("stuck-clear");
    SaveTwoVisits(path);
    std::filesystem::rename(path, With(path, ".rebuild-backup"));
    auto stuck = TestOptions(path);
    stuck.remove_backup = [](const std::filesystem::path&) {};
    {
        HistoryRecorder recorder(stuck);
        std::promise<bool> cleared;
        recorder.ClearAsync([&cleared](bool ok) { cleared.set_value(ok); });
        EXPECT_FALSE(cleared.get_future().get());
    }
    EXPECT_TRUE(SavedUrls(path).empty());
}

// A marker left beside a later backup, say after a downgrade, must not hide that one.
TEST(HistoryRecorderTest, AnOldMarkerDoesNotHideAnotherBackup) {
    const std::filesystem::path path = HistoryPath("old-marker");
    SaveTwoVisits(path);
    std::filesystem::rename(path, With(path, ".rebuild-backup"));
    std::ofstream(With(path, ".rebuild-backup.merged")) << "1 1\n";

    EXPECT_EQ(SavedUrls(path), kBothUrls);
}

TEST(HistoryRecorderTest, ABackupLeftByAnInterruptedRebuildIsRestored) {
    const std::filesystem::path path = HistoryPath("restore");
    SaveTwoVisits(path);
    std::filesystem::rename(path, With(path, ".rebuild-backup"));

    EXPECT_EQ(SavedUrls(path), kBothUrls);
    EXPECT_FALSE(std::filesystem::exists(With(path, ".rebuild-backup")));
    EXPECT_EQ(SavedUrls(path), kBothUrls);
}

TEST(HistoryRecorderTest, ABackupIsMergedWithWhatWasVisitedSince) {
    const std::filesystem::path path = HistoryPath("merge");
    SaveTwoVisits(path);
    std::filesystem::rename(path, With(path, ".rebuild-backup"));
    const std::filesystem::path since = HistoryPath("merge-since");
    {
        HistoryRecorder recorder(TestOptions(since));
        ASSERT_TRUE(recorder.RecordNavigation("https://b.test/", "Beta", 200));
        ASSERT_TRUE(recorder.RecordNavigation("https://c.test/", "Gamma", 300));
        recorder.WaitForIdleForTest();
    }
    std::filesystem::copy_file(since, path);

    EXPECT_EQ(SavedUrls(path),
              (std::vector<std::string>{"https://a.test/", "https://b.test/", "https://c.test/"}));
    HistoryRecorder reopened(TestOptions(path));
    EXPECT_EQ(reopened.EntryCountForTest(), 3U);
}

TEST(HistoryRecorderTest, ClearingRemovesEveryFileKeptBesideTheHistory) {
    const std::filesystem::path path = HistoryPath("clear-siblings");
    SaveTwoVisits(path);
    HistoryRecorder recorder(TestOptions(path));
    recorder.WaitForIdleForTest();
    std::ofstream(With(path, ".rebuild.tmp")) << "x";
    std::ofstream(With(path, ".rebuild-backup.corrupt-1")) << "x";

    recorder.ClearAsync();
    recorder.WaitForIdleForTest();

    EXPECT_TRUE(std::filesystem::is_empty(path.parent_path()));
}

bool ClearAndWait(HistoryRecorder& recorder) {
    std::promise<bool> cleared;
    recorder.ClearAsync([&cleared](bool ok) { cleared.set_value(ok); });
    return cleared.get_future().get();
}

TEST(HistoryRecorderTest, VisitsAreStillRecordedAfterAClearThatFailed) {
    const std::filesystem::path path = HistoryPath("failed-clear");
    SaveTwoVisits(path);
    // A folder with something in it cannot be removed.
    std::filesystem::create_directories(With(path, ".corrupt-1") / "occupied");
    {
        HistoryRecorder recorder(TestOptions(path));
        EXPECT_FALSE(ClearAndWait(recorder));
        ASSERT_TRUE(recorder.RecordNavigation("https://c.test/", "Gamma", 300));
        recorder.WaitForIdleForTest();
        EXPECT_EQ(recorder.EntryCountForTest(), 1U);
    }
    EXPECT_EQ(SavedUrls(path), (std::vector<std::string>{"https://c.test/"}));
}

TEST(HistoryRecorderTest, ASavedFileThatAClearCouldNotRemoveIsReplacedNotRead) {
    const std::filesystem::path path = HistoryPath("stuck-file");
    {
        HistoryRecorder recorder(TestOptions(path));
        recorder.WaitForIdleForTest();
        std::filesystem::create_directories(path / "occupied");
        EXPECT_FALSE(ClearAndWait(recorder));
        ASSERT_TRUE(recorder.RecordNavigation("https://c.test/", "Gamma", 300));
        EXPECT_EQ(recorder.QueryForTest("test", 1000, 50).size(), 1U);
        std::filesystem::remove_all(path);
    }
    EXPECT_EQ(SavedUrls(path), (std::vector<std::string>{"https://c.test/"}));
}

TEST(HistoryRecorderTest, AFullHistoryIsRewrittenOnlyNowAndThen) {
    const std::filesystem::path path = HistoryPath("full");
    int rewrites = 0;
    {
        auto options = TestOptions(path);
        options.max_entries = 100;
        options.on_rebuild_step = [&rewrites](std::string_view step) {
            rewrites += step == "replaced" ? 1 : 0;
        };
        HistoryRecorder recorder(options);
        for (int visit = 0; visit < 112; ++visit) {
            ASSERT_TRUE(recorder.RecordNavigation("https://test.test/" + std::to_string(visit),
                                                  "Page", 100 + visit));
        }
        recorder.WaitForIdleForTest();
        EXPECT_EQ(rewrites, 4);
        EXPECT_EQ(recorder.EntryCountForTest(), 100U);
        EXPECT_EQ(recorder.QueryForTest("test", 1000, 500).size(), 100U);
    }
    auto options = TestOptions(path);
    options.max_entries = 100;
    HistoryRecorder reopened(options);
    EXPECT_EQ(reopened.EntryCountForTest(), 100U);
    EXPECT_EQ(reopened.QueryForTest("test", 1000, 500).size(), 100U);
}

TEST(HistoryRecorderTest, ForgettingFailsWhileABackupIsStillOnDisk) {
    const std::filesystem::path path = HistoryPath("forget-backup");
    HistoryRecorder recorder(TestOptions(path));
    ASSERT_TRUE(recorder.RecordNavigation("https://a.test/", "Alpha", 100));
    recorder.WaitForIdleForTest();
    std::filesystem::path backup = path;
    backup += ".rebuild-backup";
    std::ofstream(backup) << "may hold anything";

    std::promise<bool> forgotten;
    recorder.ForgetAsync("https://other.test/", [&forgotten](bool ok) { forgotten.set_value(ok); });
    EXPECT_FALSE(forgotten.get_future().get());
}

bool ForgetAndWait(HistoryRecorder& recorder, const std::string& url) {
    std::promise<bool> forgotten;
    recorder.ForgetAsync(url, [&forgotten](bool ok) { forgotten.set_value(ok); });
    return forgotten.get_future().get();
}

std::string FileText(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The address is no longer among the visits, but the file may still hold it.
TEST(HistoryRecorderTest, ForgettingAnAddressTheLimitPushedOutRemovesItFromTheFile) {
    const std::filesystem::path path = HistoryPath("forget-pushed-out");
    auto options = TestOptions(path);
    options.max_entries = 100;
    HistoryRecorder recorder(options);
    ASSERT_TRUE(recorder.RecordNavigation("https://pushed-out.test/", "Old", 1));
    for (int visit = 0; visit < 100; ++visit) {
        ASSERT_TRUE(recorder.RecordNavigation("https://a.test/" + std::to_string(visit), "Page",
                                              100 + visit));
    }
    EXPECT_TRUE(ForgetAndWait(recorder, "https://pushed-out.test/"));
    EXPECT_EQ(FileText(path).find("pushed-out"), std::string::npos);
}

TEST(HistoryRecorderTest, ForgettingAnUnknownAddressRewritesAFileThatHoldsMoreThanTheVisits) {
    const std::filesystem::path path = HistoryPath("forget-extra");
    HistoryRecorder recorder(TestOptions(path));
    ASSERT_TRUE(recorder.RecordNavigation("https://a.test/", "Superseded", 100));
    ASSERT_TRUE(recorder.UpdateTitle("https://a.test/", "Current"));
    recorder.WaitForIdleForTest();

    EXPECT_TRUE(ForgetAndWait(recorder, "https://other.test/"));
    EXPECT_EQ(FileText(path).find("Superseded"), std::string::npos);
    EXPECT_NE(FileText(path).find("Current"), std::string::npos);
}

}  // namespace
}  // namespace island
