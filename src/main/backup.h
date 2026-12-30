#ifndef ISLAND_BACKUP_H_
#define ISLAND_BACKUP_H_

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace island {

enum class BackupEntryKind { kJson, kBinary };

struct BackupEntry {
    std::string_view path;
    BackupEntryKind kind;
    bool (*validate)(const std::filesystem::path&);
    std::string_view empty_contents;
    // Added after version 1 shipped, JSON only. It is written under "optional" instead of
    // "files", because older versions refuse an extra entry there and ignore unknown keys of
    // the backup. A backup without it is valid, and restoring it leaves the current file alone.
    bool optional = false;
};

namespace backup_detail {

bool ValidatePrefs(const std::filesystem::path& path);
bool ValidateSession(const std::filesystem::path& path);
bool ValidateBookmarks(const std::filesystem::path& path);
bool ValidateReports(const std::filesystem::path& path);
bool ValidateAgentCommands(const std::filesystem::path& path);
bool ValidateHistory(const std::filesystem::path& path);

}  // namespace backup_detail

inline constexpr std::array kBackupEntries{
    BackupEntry{"prefs.json", BackupEntryKind::kJson, backup_detail::ValidatePrefs,
                R"({"version":1,"onboarding_completed":false,"theme":"system"})"},
    BackupEntry{"session.json", BackupEntryKind::kJson, backup_detail::ValidateSession,
                R"({"version":1,"spaces":[]})"},
    BackupEntry{"bookmarks.json", BackupEntryKind::kJson, backup_detail::ValidateBookmarks,
                R"({"version":2,"next_id":1,"folders":[],"bookmarks":[],"global_favorite_ids":[],"space_favorite_ids":{}})"},
    BackupEntry{"reports.json", BackupEntryKind::kJson, backup_detail::ValidateReports,
                R"({"version":1,"reports":[]})"},
    BackupEntry{"commands.json", BackupEntryKind::kJson, backup_detail::ValidateAgentCommands,
                R"({"version":1})", true},
    BackupEntry{"history/index.seg", BackupEntryKind::kBinary, backup_detail::ValidateHistory, ""},
};

struct RestoreSummary {
    std::size_t spaces = 0;
    std::size_t tabs = 0;
    std::size_t bookmarks = 0;
    std::size_t reports = 0;
    std::vector<std::string> changed_prefs;
    std::string agent_command;
    std::vector<std::string> trusted_sites;
    bool has_mcp_config = false;
    std::string source_sha256;
};

struct RestoreChoices {
    bool restore_agent_command = false;
    bool restore_trusted_sites = false;
    bool restore_mcp_config = false;
};

// An optional entry whose file is damaged (read, but not valid) is left out rather than failing
// the backup; `left_out`, when given, says that this happened. A file that cannot be read fails it.
std::optional<std::string> WriteBackup(const std::filesystem::path& data_dir,
                                       const std::filesystem::path& out_file,
                                       std::string_view app_version, bool* left_out = nullptr);
std::variant<RestoreSummary, std::string> InspectBackup(
    const std::filesystem::path& file, const std::filesystem::path& current_data_dir);
std::optional<std::string> StageRestore(const std::filesystem::path& file,
                                        const std::filesystem::path& data_dir,
                                        const RestoreChoices& choices,
                                        std::string_view expected_sha256 = {});
// A missing restore is success. An interrupted or failed apply retains staging for next launch.
bool ApplyPendingRestore(const std::filesystem::path& data_dir, std::string_view timestamp);
bool RestorePending(const std::filesystem::path& data_dir);

}  // namespace island

#endif  // ISLAND_BACKUP_H_
