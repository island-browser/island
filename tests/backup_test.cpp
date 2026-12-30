#include "backup.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "agent_commands.h"
#include "json_util.h"
#include "prefs_store.h"
#include "session_store.h"
#include "support/scoped_data_home.h"
#include "web_data.h"

namespace island {
namespace {

namespace fs = std::filesystem;
constexpr std::string_view kTimestamp = "2026-12-05";
constexpr std::string_view kOldKey = "0123456789abcdef0123456789abcdef";

void Write(const fs::path& path, std::string_view bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}

std::string Read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), {});
}

class BackupTest : public ::testing::Test {
  protected:
    const testing::ScopedDataHome home_;
    const fs::path data_ = SessionStore::DefaultSessionFilePath().parent_path();
    const fs::path file_ = data_ / "profile.islandbackup";
};

TEST_F(BackupTest, ExportsOnlyTheDeclaredEntriesInAPrivateFile) {
    Write(data_ / "agent-endpoint.json", "endpoint secret");
    Write(data_ / "Web Data" / "cookie", "site secret");
    ASSERT_FALSE(WriteBackup(data_, file_, "0.10.0").has_value());
    const auto bytes = Read(file_);
    EXPECT_EQ(bytes.find("endpoint secret"), std::string::npos);
    EXPECT_EQ(bytes.find("site secret"), std::string::npos);
    const auto envelope = json::Parser(bytes).Parse();
    ASSERT_TRUE(envelope);
    const auto* files = envelope->FindMember("files");
    const auto* binary = envelope->FindMember("binary");
    ASSERT_NE(files, nullptr);
    ASSERT_NE(binary, nullptr);
    const auto* optional = envelope->FindMember("optional");
    ASSERT_NE(optional, nullptr);
    EXPECT_EQ(files->object_val.size() + binary->object_val.size() + optional->object_val.size(),
              kBackupEntries.size());
    for (const auto& entry : kBackupEntries) {
        const auto* bucket = entry.optional                           ? optional
                             : entry.kind == BackupEntryKind::kJson ? files
                                                                     : binary;
        EXPECT_NE(bucket->FindMember(entry.path), nullptr);
    }
#ifndef _WIN32
    EXPECT_EQ(fs::status(file_).permissions(), fs::perms::owner_read | fs::perms::owner_write);
#endif
}

TEST_F(BackupTest, PreviewComparesEffectiveSettingsAndIgnoresBackupMetadata) {
    Write(data_ / "prefs.json", R"({"version":1,"onboarding_completed":true,"theme":"dark"})");
    ASSERT_FALSE(WriteBackup(data_, file_, "0.10.0").has_value());

    auto current = PrefsStore::Load(data_ / "prefs.json").state;
    current.last_backup_at = 123;
    ASSERT_EQ(PrefsStore::Save(data_ / "prefs.json", current), PrefsError::kNone);
    const auto unchanged = InspectBackup(file_, data_);
    ASSERT_TRUE(std::holds_alternative<RestoreSummary>(unchanged));
    EXPECT_TRUE(std::get<RestoreSummary>(unchanged).changed_prefs.empty());

    current.theme = ThemePreference::kLight;
    ASSERT_EQ(PrefsStore::Save(data_ / "prefs.json", current), PrefsError::kNone);
    const auto changed = InspectBackup(file_, data_);
    ASSERT_TRUE(std::holds_alternative<RestoreSummary>(changed));
    EXPECT_EQ(std::get<RestoreSummary>(changed).changed_prefs, (std::vector<std::string>{"theme"}));
}

TEST_F(BackupTest, RejectsNewerAndInvalidEntriesWithoutChangingTheProfile) {
    constexpr std::string_view prefs = R"({"version":1,"onboarding_completed":true,"theme":"dark"})";
    Write(data_ / "prefs.json", prefs);
    Write(file_, R"({"format":"island-backup","version":2,"files":{},"binary":{}})");
    EXPECT_TRUE(std::holds_alternative<std::string>(InspectBackup(file_, data_)));
    EXPECT_TRUE(StageRestore(file_, data_, {}).has_value());
    ASSERT_FALSE(WriteBackup(data_, file_, "0.10.0").has_value());
    const auto backup_bytes = Read(file_);
    auto backup = json::Parser(backup_bytes).Parse();
    ASSERT_TRUE(backup);
    auto files = *backup->FindMember("files");
    files.Set("session.json", json::Value::MakeObject());
    backup->Set("files", std::move(files));
    Write(file_, json::Serialize(*backup));
    EXPECT_TRUE(StageRestore(file_, data_, {}).has_value());
    EXPECT_FALSE(RestorePending(data_));
    EXPECT_EQ(Read(data_ / "prefs.json"), prefs);
}

TEST_F(BackupTest, RestoresSessionAndBookmarksWithMismatchedSpaceKeys) {
    constexpr std::string_view library =
        R"({"version":2,"next_id":3,"folders":[{"id":2,"name":"Unfiled","bookmark_ids":[1]}],)"
        R"("bookmarks":[{"id":1,"title":"Example","url":"https://example.test/"}],)"
        R"("global_favorite_ids":[],"space_favorite_ids":{"5":[1]}})";
    Write(data_ / "bookmarks.json", library);
    SessionState source;
    SpaceState space;
    space.id = SpaceId{8};
    space.name = "Work";
    space.tabs.push_back({.id = TabId{1}, .url = "https://example.test/"});
    source.spaces.push_back(space);
    source.active_space_id = space.id;
    ASSERT_EQ(SessionStore::Save(data_ / "session.json", source), SessionError::kNone);
    ASSERT_FALSE(WriteBackup(data_, file_, "0.10.0").has_value());
    ASSERT_FALSE(StageRestore(file_, data_, {}).has_value());
    ASSERT_TRUE(ApplyPendingRestore(data_, kTimestamp));
    const auto restored = SessionStore::Load(data_ / "session.json");
    ASSERT_EQ(restored.error, SessionError::kNone);
    ASSERT_EQ(restored.state.spaces.size(), 1U);
    EXPECT_EQ(restored.state.spaces[0].id, SpaceId{8});
    const auto bytes = Read(data_ / "bookmarks.json");
    const auto bookmarks = json::Parser(bytes).Parse();
    ASSERT_TRUE(bookmarks);
    const auto* favorites = bookmarks->FindMember("space_favorite_ids");
    ASSERT_NE(favorites, nullptr);
    EXPECT_NE(favorites->FindMember("5"), nullptr);
}

TEST_F(BackupTest, RejectsReplacementAfterInspectingBackup) {
    fs::create_directories(data_);
    ASSERT_FALSE(WriteBackup(data_, file_, "0.10.0").has_value());
    const auto inspected = InspectBackup(file_, data_);
    ASSERT_TRUE(std::holds_alternative<RestoreSummary>(inspected));
    const auto digest = std::get<RestoreSummary>(inspected).source_sha256;
    Write(file_, Read(file_) + "\n");
    EXPECT_TRUE(StageRestore(file_, data_, {}, digest).has_value());
    EXPECT_FALSE(RestorePending(data_));
}

TEST_F(BackupTest, CarriesTheAgentCommands) {
    const auto commands = data_ / "commands.json";
    Write(commands, R"({"version":1,"commands":[{"name":"mine","text":"Do it."}]})");
    ASSERT_FALSE(WriteBackup(data_, file_, "0.12.0").has_value());
    Write(commands, R"({"version":1,"commands":[]})");
    ASSERT_FALSE(StageRestore(file_, data_, {}).has_value());
    ASSERT_TRUE(ApplyPendingRestore(data_, kTimestamp));
    const auto restored = LoadAgentCommands(commands);
    ASSERT_TRUE(restored.ok);
    EXPECT_EQ(restored.commands, (std::vector<AgentCommand>{{"mine", "Do it."}}));
}

// 0.11.2 counts the entries of "files" and "binary" and refuses any other, so these must stay
// exactly its own for a newer backup to restore there.
TEST_F(BackupTest, AnOlderVersionSeesOnlyTheEntriesItKnows) {
    Write(data_ / "commands.json", R"({"version":1,"commands":[]})");
    ASSERT_FALSE(WriteBackup(data_, file_, "0.12.0").has_value());
    const auto backup = json::Parser(Read(file_)).Parse();
    ASSERT_TRUE(backup);
    std::set<std::string> entries;
    for (const char* section : {"files", "binary"}) {
        for (const auto& member : backup->FindMember(section)->object_val) {
            entries.insert(member.first);
        }
    }
    EXPECT_EQ(entries, (std::set<std::string>{"prefs.json", "session.json", "bookmarks.json",
                                              "reports.json", "history/index.seg"}));
    EXPECT_EQ(backup->IntOr("version", 0), 1);
    EXPECT_NE(backup->FindMember("optional")->FindMember("commands.json"), nullptr);
}

TEST_F(BackupTest, ADamagedCommandsFileIsLeftOutInsteadOfFailingTheBackup) {
    Write(data_ / "prefs.json", R"({"version":1,"onboarding_completed":true,"theme":"dark"})");
    Write(data_ / "commands.json", "{ not json");
    bool left_out = false;
    ASSERT_FALSE(WriteBackup(data_, file_, "0.12.0", &left_out).has_value());
    EXPECT_TRUE(left_out);
    constexpr std::string_view mine =
        R"({"version":1,"commands":[{"name":"mine","text":"Do it."}]})";
    Write(data_ / "commands.json", mine);
    ASSERT_FALSE(StageRestore(file_, data_, {}).has_value());
    ASSERT_TRUE(ApplyPendingRestore(data_, kTimestamp));
    EXPECT_EQ(Read(data_ / "commands.json"), mine);
}

TEST_F(BackupTest, AnUnreadableCommandsFileFailsTheBackupInsteadOfBeingLeftOut) {
    fs::create_directories(data_ / "commands.json");
    bool left_out = false;
    EXPECT_EQ(WriteBackup(data_, file_, "0.12.0", &left_out), "Cannot back up: commands.json");
    EXPECT_FALSE(left_out);
}

TEST_F(BackupTest, ACommandsFileWithARepeatedKeyIsLeftOut) {
    Write(data_ / "commands.json", R"({"version":1,"commands":[],"commands":[]})");
    bool left_out = false;
    ASSERT_FALSE(WriteBackup(data_, file_, "0.12.0", &left_out).has_value());
    EXPECT_TRUE(left_out);
}

TEST_F(BackupTest, ABackupMadeBeforeAgentCommandsStillRestoresAndKeepsThem) {
    Write(data_ / "prefs.json", R"({"version":1,"onboarding_completed":true,"theme":"dark"})");
    ASSERT_FALSE(WriteBackup(data_, file_, "0.11.2").has_value());
    auto backup = json::Parser(Read(file_)).Parse();
    ASSERT_TRUE(backup);
    std::erase_if(backup->object_val,
                  [](const auto& member) { return member.first == "optional"; });
    Write(file_, json::Serialize(*backup));

    constexpr std::string_view mine =
        R"({"version":1,"commands":[{"name":"mine","text":"Do it."}]})";
    Write(data_ / "commands.json", mine);
    ASSERT_TRUE(std::holds_alternative<RestoreSummary>(InspectBackup(file_, data_)));
    ASSERT_FALSE(StageRestore(file_, data_, {}).has_value());
    ASSERT_TRUE(ApplyPendingRestore(data_, kTimestamp));
    EXPECT_FALSE(RestorePending(data_));
    EXPECT_EQ(Read(data_ / "commands.json"), mine);
}

TEST_F(BackupTest, StagesRestoresAndResumesWithoutLosingTheOriginal) {
    SessionState source;
    SpaceState space;
    space.id = SpaceId{5};
    space.name = "Work";
    space.tabs.push_back({.id = TabId{7}, .url = "https://example.test/"});
    space.active_tab_id = TabId{7};
    space.web_data_key = kOldKey;
    source.spaces.push_back(space);
    source.active_space_id = space.id;
    ASSERT_EQ(SessionStore::Save(data_ / "session.json", source), SessionError::kNone);
    const auto original = Read(data_ / "session.json");
    Write(data_ / "prefs.json",
          R"({"version":1,"onboarding_completed":true,"theme":"dark","agent_command":"older","agent_trusted_sites":["old.test"]})");
    ASSERT_FALSE(WriteBackup(data_, file_, "0.10.0").has_value());
    constexpr std::string_view current =
        R"({"version":1,"onboarding_completed":true,"theme":"light","agent_command":"current","agent_trusted_sites":["current.test"]})";
    Write(data_ / "prefs.json", current);
    const auto summary = InspectBackup(file_, data_);
    ASSERT_TRUE(std::holds_alternative<RestoreSummary>(summary));
    EXPECT_EQ(std::get<RestoreSummary>(summary).tabs, 1U);

    ASSERT_FALSE(StageRestore(file_, data_, {}).has_value());
    EXPECT_EQ(Read(data_ / "session.json"), original);
    ASSERT_TRUE(ApplyPendingRestore(data_, kTimestamp));
    EXPECT_FALSE(RestorePending(data_));
    EXPECT_EQ(Read(data_ / "pre-restore-2026-12-05" / "prefs.json"), current);
    const auto restored = SessionStore::Load(data_ / "session.json");
    ASSERT_EQ(restored.error, SessionError::kNone);
    ASSERT_EQ(restored.state.spaces.size(), 1U);
    EXPECT_EQ(restored.state.spaces.front().id, space.id);
    EXPECT_NE(restored.state.spaces.front().web_data_key, kOldKey);
    EXPECT_TRUE(IsValidWebDataKey(restored.state.spaces.front().web_data_key));
    const auto prefs = PrefsStore::Load(data_ / "prefs.json").state;
    EXPECT_EQ(prefs.agent_command, "current");
    EXPECT_EQ(prefs.agent_trusted_sites, (std::vector<std::string>{"current.test"}));

    ASSERT_FALSE(StageRestore(file_, data_, {.restore_agent_command = true,
                                            .restore_trusted_sites = true}).has_value());
    const auto pending = data_ / "restore-pending";
    Write(pending / ".pre-restore", "");
    fs::rename(pending / "prefs.json", data_ / "prefs.json");
    ASSERT_TRUE(ApplyPendingRestore(data_, kTimestamp));
    EXPECT_EQ(PrefsStore::Load(data_ / "prefs.json").state.agent_command, "older");
    EXPECT_EQ(Read(data_ / "pre-restore-2026-12-05" / "prefs.json"), current);
}

}  // namespace
}  // namespace island
