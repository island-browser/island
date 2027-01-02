#include "tab_archive.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>


namespace island {
namespace {

constexpr std::int64_t kNow = 1'800'000'000'000;
constexpr std::int64_t kHour = 60LL * 60 * 1000;

std::filesystem::path TempFile(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "island_tab_archive_test";
    std::filesystem::create_directories(dir);
    std::filesystem::remove(dir / name);
    return dir / name;
}

ArchivedTab Entry(std::uint64_t space, std::int64_t at) {
    return {.space_id = space, .url = "https://a.test/", .title = "A", .archived_ms = at};
}

TEST(TabArchiveTest, DueCountsFromTheLastShowing) {
    EXPECT_FALSE(TabArchiveDue(kNow - kDayMs + 1, kNow, 1));
    EXPECT_TRUE(TabArchiveDue(kNow - kDayMs, kNow, 1));
    EXPECT_FALSE(TabArchiveDue(kNow - 30 * kDayMs, kNow, 0));  // never
    EXPECT_FALSE(TabArchiveDue(0, kNow, 1));                   // not known yet
    EXPECT_FALSE(TabArchiveDue(kNow + kDayMs, kNow, 1));       // clock set back
}

TEST(TabArchiveTest, HoldsAfterAStartAGapAndAClockChange) {
    TabArchiveHold hold;
    std::int64_t now = kNow;
    EXPECT_FALSE(hold.Tick(now));
    for (int i = 0; i < 119; ++i) EXPECT_FALSE(hold.Tick(now += 30'000));
    EXPECT_TRUE(hold.Tick(now += 30'000));
    EXPECT_FALSE(hold.Tick(now += 5 * kHour));  // the computer slept
    for (int i = 0; i < 120; ++i) static_cast<void>(hold.Tick(now += 30'000));
    EXPECT_TRUE(hold.Tick(now += 30'000));
    EXPECT_FALSE(hold.Tick(now -= kDayMs));  // the clock was set back
}

TEST(TabArchiveTest, ClearingRemovesTheDamagedCopiesToo) {
    const auto path = TempFile("clear.json");
    auto kept = path;
    kept.replace_filename("clear.damaged-1.json");
    std::filesystem::remove(kept);
    std::ofstream(path, std::ios::trunc) << R"({"tabs": "https://old.test/)";
    TabArchive archive = TabArchive::Load(path);
    ASSERT_TRUE(std::filesystem::exists(kept));
    archive.Add(Entry(1, kNow));
    ASSERT_TRUE(archive.Save(path));
    std::ofstream(std::filesystem::path(path) += ".tmp") << "partial";

    archive.Clear(path);

    EXPECT_TRUE(archive.tabs().empty());
    EXPECT_FALSE(std::filesystem::exists(path));
    EXPECT_FALSE(std::filesystem::exists(kept));
    EXPECT_FALSE(std::filesystem::exists(std::filesystem::path(path) += ".tmp"));
    archive.Add(Entry(1, kNow));
    EXPECT_TRUE(archive.Save(path));
    EXPECT_EQ(TabArchive::Load(path).tabs().size(), 1U);
}

TEST(TabArchiveTest, EveryExceptionKeepsATab) {
    EXPECT_FALSE(ArchiveKeeps({}));
    EXPECT_TRUE(ArchiveKeeps({.web_page = false}));
    EXPECT_TRUE(ArchiveKeeps({.selected = true}));
    EXPECT_TRUE(ArchiveKeeps({.pinned = true}));
    EXPECT_TRUE(ArchiveKeeps({.split = true}));
    EXPECT_TRUE(ArchiveKeeps({.grouped = true}));
    EXPECT_TRUE(ArchiveKeeps({.playing = true}));
    EXPECT_TRUE(ArchiveKeeps({.unsaved_input = true}));
    EXPECT_TRUE(ArchiveKeeps({.downloading = true}));
    EXPECT_TRUE(ArchiveKeeps({.capturing = true}));
    EXPECT_TRUE(ArchiveKeeps({.agent_in_use = true}));
}

TEST(TabArchiveTest, AFullArchiveTakesNoMore) {
    TabArchive archive;
    for (std::size_t i = 0; i < TabArchive::kMaxEntries; ++i) archive.Add(Entry(1, kNow));
    ASSERT_TRUE(archive.full());
    const auto first = archive.tabs().back();
    archive.Add(Entry(2, kNow));
    EXPECT_EQ(archive.tabs().size(), TabArchive::kMaxEntries);
    EXPECT_EQ(archive.tabs().back(), first);
}

TEST(TabArchiveTest, SavesLoadsAndForgets) {
    const auto path = TempFile("round.json");
    TabArchive archive;
    archive.Add(Entry(1, kNow - 31 * kDayMs));
    archive.Add(Entry(2, kNow));
    archive.Add(Entry(1, kNow));
    ASSERT_TRUE(archive.Save(path));
    TabArchive loaded = TabArchive::Load(path);
    EXPECT_EQ(loaded.tabs(), archive.tabs());
    EXPECT_TRUE(loaded.Prune(kNow));
    EXPECT_EQ(loaded.tabs().size(), 2U);
    EXPECT_TRUE(loaded.RemoveSpace(1));
    ASSERT_EQ(loaded.tabs().size(), 1U);
    EXPECT_TRUE(loaded.Remove(loaded.tabs()[0].id));
    EXPECT_TRUE(loaded.tabs().empty());
}

TEST(TabArchiveTest, ADamagedFileLoadsEmptyAndBadEntriesAreSkipped) {
    const auto path = TempFile("bad.json");
    auto kept = path;
    kept.replace_filename("bad.damaged-1.json");
    for (const char* text : {"", "not json", "[]", R"({"tabs":5})"}) {
        std::filesystem::remove(kept);
        std::ofstream(path, std::ios::trunc) << text;
        TabArchive archive = TabArchive::Load(path);
        EXPECT_TRUE(archive.tabs().empty()) << text;
        EXPECT_TRUE(std::filesystem::exists(kept)) << text;
        archive.Add(Entry(1, kNow));
        EXPECT_TRUE(archive.Save(path));
        EXPECT_TRUE(std::filesystem::exists(kept)) << text;
    }
    std::ofstream(path, std::ios::trunc)
        << R"({"tabs":[1,{"id":"x"},{"id":1,"space_id":1,"archived_ms":1,"url":"file:///x"},)"
        << R"({"id":2,"space_id":1,"archived_ms":1,"url":"https://ok.test/"}]})";
    ASSERT_EQ(TabArchive::Load(path).tabs().size(), 1U);
    EXPECT_EQ(TabArchive::Load(path).tabs()[0].url, "https://ok.test/");
}

}  // namespace
}  // namespace island
