#include "backup.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <set>
#include <system_error>
#include <utility>

#include "agent_commands.h"
#include "bookmark_store.h"
#include "json_util.h"
#include "prefs_store.h"
#include "reader_mode.h"
#include "report_store.h"
#include "search/store/segment.h"
#include "session_store.h"
#include "sha256.h"
#include "web_data.h"

namespace island {
namespace {

namespace fs = std::filesystem;
using json::Value;

constexpr std::size_t kMaxBackupBytes = 256U * 1024U * 1024U;
constexpr std::string_view kPending = "restore-pending";
constexpr std::string_view kOriginalsMarker = ".pre-restore";
constexpr std::string_view kMcpConfig = "mcp_config";

enum class PathKind { kMissing, kFile, kDirectory, kOther };

PathKind KindOf(const fs::path& path) {
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (status.type() == fs::file_type::not_found) return PathKind::kMissing;
    if (error) return PathKind::kOther;
    if (fs::is_regular_file(status)) return PathKind::kFile;
    if (fs::is_directory(status)) return PathKind::kDirectory;
    return PathKind::kOther;
}

// Entries are fixed relative paths. Refuse links in their directories and at the leaf.
PathKind EntryKindAt(const fs::path& root, const fs::path& relative) {
    fs::path current = root;
    for (const auto& component : relative.parent_path()) {
        current /= component;
        const PathKind kind = KindOf(current);
        if (kind == PathKind::kMissing) return kind;
        if (kind != PathKind::kDirectory) return PathKind::kOther;
    }
    return KindOf(root / relative);
}

class ScratchDirectory {
  public:
    explicit ScratchDirectory(const fs::path& parent) {
        const auto candidate = parent / (".island-backup-" + NewWebDataKey());
        std::error_code error;
        if (!fs::create_directory(candidate, error)) return;
        path_ = candidate;
        if (!EnsurePrivateDirectory(path_)) {
            fs::remove(path_, error);
            path_.clear();
        }
    }

    ~ScratchDirectory() {
        if (path_.empty()) return;
        std::error_code error;
        fs::remove_all(path_, error);
    }

    ScratchDirectory(const ScratchDirectory&) = delete;
    ScratchDirectory& operator=(const ScratchDirectory&) = delete;
    const fs::path& path() const { return path_; }

  private:
    fs::path path_;
};

std::optional<std::string> ReadFile(const fs::path& path,
                                    std::size_t limit = kMaxBackupBytes) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    if (error || size > limit) return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    if (!input) return std::nullopt;
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size())) ||
        input.peek() != std::char_traits<char>::eof() || input.bad()) {
        return std::nullopt;
    }
    return bytes;
}

// All callers write in a newly created owner-only scratch directory.
bool WritePrivateFile(const fs::path& path, std::string_view bytes) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (error) return false;
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output) return false;
#if !defined(_WIN32)
    fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write,
                    fs::perm_options::replace, error);
#endif
    return !error;
}

bool Rename(const fs::path& source, const fs::path& destination) {
    std::error_code error;
    fs::rename(source, destination, error);
    return !error;
}

std::string UtcTimestamp() {
    const auto time = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm utc{};
#if defined(_WIN32)
    if (gmtime_s(&utc, &time) != 0) return {};
#else
    if (gmtime_r(&time, &utc) == nullptr) return {};
#endif
    char result[21]{};
    const auto length = std::strftime(result, sizeof(result), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return std::string(result, length);
}

std::optional<std::string> DecodeBase64(std::string_view text) {
    constexpr std::string_view alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (text.size() % 4 != 0) return std::nullopt;
    std::string bytes;
    bytes.reserve(text.size() / 4 * 3);
    for (std::size_t index = 0; index < text.size(); index += 4) {
        const auto a = alphabet.find(text[index]);
        const auto b = alphabet.find(text[index + 1]);
        const auto c = alphabet.find(text[index + 2]);
        const auto d = alphabet.find(text[index + 3]);
        if (a == std::string_view::npos || b == std::string_view::npos) return std::nullopt;
        bytes.push_back(static_cast<char>((a << 2) | (b >> 4)));
        const bool last = index + 4 == text.size();
        if (c == std::string_view::npos) {
            if (last && text.substr(index + 2) == "==" && (b & 15U) == 0) return bytes;
            return std::nullopt;
        }
        bytes.push_back(static_cast<char>((b << 4) | (c >> 2)));
        if (d == std::string_view::npos) {
            if (last && text[index + 3] == '=' && (c & 3U) == 0) return bytes;
            return std::nullopt;
        }
        bytes.push_back(static_cast<char>((c << 6) | d));
    }
    return bytes;
}

bool UniqueKeys(const Value& object) {
    std::set<std::string_view> keys;
    return std::all_of(object.object_val.begin(), object.object_val.end(),
                       [&keys](const auto& member) { return keys.insert(member.first).second; });
}

// Decode and validate in private scratch: legacy bookmarks and a corrupt search index can
// change files during Load/Open, so they must see disposable copies.
std::optional<std::string> Unpack(const fs::path& file, const fs::path& target,
                                  std::string* inspected_sha256 = nullptr,
                                  std::string_view expected_sha256 = {}) {
    const auto bytes = ReadFile(file);
    if (!bytes) return "Cannot read the backup or it exceeds 256 MiB.";
    if (inspected_sha256 != nullptr) {
        *inspected_sha256 = Sha256::HexOf(*bytes);
    } else if (!expected_sha256.empty() && Sha256::HexOf(*bytes) != expected_sha256) {
        return "The selected backup changed. Choose the file again before restoring.";
    }
    const auto root = json::Parser(*bytes).Parse();
    if (!root || !root->IsObject() || !UniqueKeys(*root) ||
        root->StringOr("format", "") != "island-backup" || !root->HasRequiredInt("version") ||
        root->IntOr("version", 0) != 1) {
        return "Unsupported Island backup format or version.";
    }
    const auto* files = root->FindMember("files");
    const auto* binary = root->FindMember("binary");
    if (files == nullptr || binary == nullptr || !files->IsObject() || !binary->IsObject() ||
        !UniqueKeys(*files) || !UniqueKeys(*binary)) {
        return "The backup does not have the expected entries.";
    }
    const auto* optional = root->FindMember("optional");
    if (optional != nullptr && (!optional->IsObject() || !UniqueKeys(*optional))) {
        return "The backup does not have the expected entries.";
    }
    const auto expected = std::count_if(kBackupEntries.begin(), kBackupEntries.end(),
                                        [](const auto& entry) { return !entry.optional; });
    if (files->object_val.size() + binary->object_val.size() !=
        static_cast<std::size_t>(expected)) {
        return "The backup does not have the expected entries.";
    }
    for (const auto& entry : kBackupEntries) {
        const bool is_json = entry.kind == BackupEntryKind::kJson;
        const Value* section = entry.optional ? optional : is_json ? files : binary;
        const auto* value = section != nullptr ? section->FindMember(entry.path) : nullptr;
        if (value == nullptr && entry.optional) continue;
        std::optional<std::string> content;
        if (value && is_json && value->IsObject() && UniqueKeys(*value)) {
            content = json::Serialize(*value);
        } else if (value && !is_json && value->IsString()) {
            content = DecodeBase64(value->string_val);
        }
        const auto output = target / entry.path;
        if (!content || !WritePrivateFile(output, *content) || !entry.validate(output)) {
            return "Invalid backup entry: " + std::string(entry.path);
        }
    }
    return std::nullopt;
}

Value ReadPrefsObject(const fs::path& path) {
    const auto bytes = ReadFile(path);
    auto value = bytes ? json::Parser(*bytes).Parse() : std::nullopt;
    return value && value->IsObject() ? std::move(*value) : Value::MakeObject();
}

void KeepCurrentField(Value& restored, const Value& current, std::string_view key) {
    std::erase_if(restored.object_val, [key](const auto& member) { return member.first == key; });
    if (const auto* value = current.FindMember(key)) restored.Set(std::string(key), *value);
}

bool ApplyRestoreChoices(const fs::path& staged, const fs::path& data_dir,
                         const RestoreChoices& choices) {
    const auto restore_path = staged / "prefs.json";
    Value prefs = ReadPrefsObject(restore_path);
    // If existing prefs are unreadable, use the built-in defaults for opted-out fields.
    const auto current_path = data_dir / "prefs.json";
    const Value current = backup_detail::ValidatePrefs(current_path)
                              ? ReadPrefsObject(current_path)
                              : Value::MakeObject();
    if (!choices.restore_agent_command) {
        KeepCurrentField(prefs, current, "agent_command");
        KeepCurrentField(prefs, current, "agent_provider");
    }
    if (!choices.restore_trusted_sites) KeepCurrentField(prefs, current, "agent_trusted_sites");
    if (!choices.restore_mcp_config) KeepCurrentField(prefs, current, kMcpConfig);
    if (!WritePrivateFile(restore_path, json::Serialize(prefs))) return false;

    const auto session_path = staged / "session.json";
    auto session = SessionStore::Load(session_path).state;
    for (auto& space : session.spaces) space.web_data_key = NewWebDataKey();
    // Saving replaces the file. Reapply the explicit mode after the store's atomic rename.
    if (SessionStore::Save(session_path, session) != SessionError::kNone) return false;
    auto saved = ReadFile(session_path);
    return saved && WritePrivateFile(session_path, *saved);
}

// Pin the original snapshot before the first live file moves. A restart can then
// skip already moved files without copying restored data over the originals.
bool SnapshotOriginals(const fs::path& data_dir, const fs::path& pending,
                       std::string_view timestamp, const fs::path& scratch) {
    if (timestamp.empty() || timestamp.size() > 64 ||
        timestamp.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_.") !=
            std::string_view::npos) {
        return false;
    }
    const auto originals = scratch / "originals";
    if (!EnsurePrivateDirectory(originals)) return false;
    for (const auto& entry : kBackupEntries) {
        const PathKind kind = EntryKindAt(data_dir, entry.path);
        if (kind == PathKind::kMissing) continue;
        if (kind != PathKind::kFile) return false;
        const auto target = originals / entry.path;
        std::error_code error;
        fs::create_directories(target.parent_path(), error);
        if (error || !fs::copy_file(data_dir / entry.path, target, error)) return false;
    }
    const std::string name = "pre-restore-" + std::string(timestamp);
    auto destination = data_dir / name;
    if (KindOf(destination) != PathKind::kMissing) {
        destination = data_dir / (name + "-" + NewWebDataKey());
    }
    const auto marker = scratch / "marker";
    return Rename(originals, destination) && WritePrivateFile(marker, "") &&
           Rename(marker, pending / kOriginalsMarker);
}

}  // namespace

namespace backup_detail {

bool ValidatePrefs(const fs::path& path) {
    return PrefsStore::Load(path).error == PrefsError::kNone;
}

bool ValidateSession(const fs::path& path) {
    return SessionStore::Load(path).error == SessionError::kNone;
}

bool ValidateBookmarks(const fs::path& path) {
    BookmarkStore store(path);
    return store.Load() == BookmarkError::kNone;
}

bool ValidateReports(const fs::path& path) {
    return ReportStore::Load(path).error == ReportError::kNone;
}

bool ValidateAgentCommands(const fs::path& path) { return LoadAgentCommands(path).ok; }

bool ValidateHistory(const fs::path& path) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    return !error && (size == 0 || search::Segment::Open(path).has_value());
}

}  // namespace backup_detail

std::optional<std::string> WriteBackup(const fs::path& data_dir, const fs::path& out_file,
                                       std::string_view app_version, bool* left_out) {
    auto parent = out_file.parent_path();
    if (parent.empty()) parent = ".";
    const ScratchDirectory scratch(parent);
    if (scratch.path().empty()) return "Cannot create a private directory for the backup.";
    Value files = Value::MakeObject();
    Value binary = Value::MakeObject();
    Value optional = Value::MakeObject();
    std::size_t input_bytes = 0;
    for (const auto& entry : kBackupEntries) {
        const PathKind kind = EntryKindAt(data_dir, entry.path);
        std::optional<std::string> content;
        if (kind == PathKind::kFile) {
            content = ReadFile(data_dir / entry.path, kMaxBackupBytes - input_bytes);
        } else if (kind == PathKind::kMissing) {
            content = std::string(entry.empty_contents);
        }
        const auto copy = scratch.path() / entry.path;
        // A file that cannot be read or copied stops the backup: trying again may succeed.
        if (!content || !WritePrivateFile(copy, *content)) {
            return "Cannot back up: " + std::string(entry.path);
        }
        if (!entry.validate(copy)) {
            if (entry.optional) {
                if (left_out != nullptr) *left_out = true;
                continue;
            }
            return "Cannot back up: " + std::string(entry.path);
        }
        input_bytes += content->size();
        if (entry.kind == BackupEntryKind::kJson) {
            auto parsed = json::Parser(*content).Parse();
            if (!parsed || !parsed->IsObject() || !UniqueKeys(*parsed)) {
                if (entry.optional) {
                    if (left_out != nullptr) *left_out = true;
                    continue;
                }
                return "Invalid profile entry: " + std::string(entry.path);
            }
            (entry.optional ? optional : files).Set(std::string(entry.path), std::move(*parsed));
        } else {
            binary.Set(std::string(entry.path), Value::String(Base64Encode(*content)));
        }
    }
    const std::string contents =
        json::Serialize(Value::MakeObject()
                            .Set("format", Value::String("island-backup"))
                            .Set("version", Value::Int(1))
                            .Set("app_version", Value::String(std::string(app_version)))
                            .Set("created", Value::String(UtcTimestamp()))
                            .Set("files", std::move(files))
                            .Set("binary", std::move(binary))
                            .Set("optional", std::move(optional)));
    if (contents.size() > kMaxBackupBytes) return "The backup exceeds 256 MiB.";

    const auto temporary = scratch.path() / "backup";
    if (!WritePrivateFile(temporary, contents) || !Rename(temporary, out_file)) {
        return "Cannot write the backup file.";
    }
    return std::nullopt;
}

std::variant<RestoreSummary, std::string> InspectBackup(const fs::path& file,
                                                       const fs::path& current_data_dir) {
    std::error_code error;
    const auto temporary = fs::temp_directory_path(error);
    if (error) return "Cannot find a temporary directory.";
    const ScratchDirectory scratch(temporary);
    const auto& staged = scratch.path();
    if (staged.empty()) return "Cannot create a private directory to inspect the backup.";
    RestoreSummary summary;
    if (const auto failure = Unpack(file, staged, &summary.source_sha256)) return *failure;
    const auto session = SessionStore::Load(staged / "session.json").state;
    summary.spaces = session.spaces.size();
    for (const auto& space : session.spaces) summary.tabs += space.tabs.size();
    BookmarkStore bookmarks(staged / "bookmarks.json");
    if (bookmarks.Load() != BookmarkError::kNone) return "Cannot read the staged bookmarks.";
    summary.bookmarks = bookmarks.state().bookmarks.size();
    summary.reports = ReportStore::Load(staged / "reports.json").state.reports.size();

    const auto prefs = PrefsStore::Load(staged / "prefs.json").state;
    summary.agent_command = prefs.agent_command;
    summary.trusted_sites = prefs.agent_trusted_sites;
    const Value restored = ReadPrefsObject(staged / "prefs.json");
    const auto* mcp = restored.FindMember(kMcpConfig);
    summary.has_mcp_config = mcp != nullptr && !mcp->IsNull();

    auto current_prefs = PrefsStore::Load(current_data_dir / "prefs.json").state;
    auto restored_prefs = prefs;
    current_prefs.last_backup_at.reset();
    restored_prefs.last_backup_at.reset();
    current_prefs.last_update_check = 0;
    restored_prefs.last_update_check = 0;
    const auto current = json::Parser(PrefsStore::Serialize(current_prefs)).Parse();
    const auto candidate = json::Parser(PrefsStore::Serialize(restored_prefs)).Parse();
    if (!current || !candidate) return "Cannot compare profile preferences.";
    for (const auto& [key, value] : candidate->object_val) {
        const auto* previous = current->FindMember(key);
        if (key != "version" && (previous == nullptr ||
                                 json::Serialize(*previous) != json::Serialize(value))) {
            summary.changed_prefs.push_back(key);
        }
    }
    for (const auto& [key, value] : current->object_val) {
        if (key != "version" && candidate->FindMember(key) == nullptr) {
            summary.changed_prefs.push_back(key);
        }
    }
    std::sort(summary.changed_prefs.begin(), summary.changed_prefs.end());
    return summary;
}

std::optional<std::string> StageRestore(const fs::path& file, const fs::path& data_dir,
                                        const RestoreChoices& choices,
                                        std::string_view expected_sha256) {
    if (RestorePending(data_dir)) return "A restore is already pending.";
    std::error_code error;
    fs::create_directories(data_dir, error);
    if (error) return "Cannot create the Island data directory.";
    const ScratchDirectory scratch(data_dir);
    const auto& staged = scratch.path();
    if (staged.empty()) return "Cannot create a private directory for the restore.";
    if (const auto failure = Unpack(file, staged, nullptr, expected_sha256)) return failure;
    if (!ApplyRestoreChoices(staged, data_dir, choices)) {
        return "Cannot prepare the restored preferences and session.";
    }
    if (!Rename(staged, data_dir / kPending)) return "Cannot stage the restore.";
    return std::nullopt;
}

bool ApplyPendingRestore(const fs::path& data_dir, std::string_view timestamp) {
    const auto pending = data_dir / kPending;
    const PathKind pending_kind = KindOf(pending);
    if (pending_kind == PathKind::kMissing) return true;
    if (pending_kind != PathKind::kDirectory) return false;

    const PathKind marker = KindOf(pending / kOriginalsMarker);
    if (marker != PathKind::kMissing && marker != PathKind::kFile) return false;
    const bool resuming = marker == PathKind::kFile;
    const ScratchDirectory scratch(data_dir);
    if (scratch.path().empty()) return false;
    for (const auto& entry : kBackupEntries) {
        const PathKind staged = EntryKindAt(pending, entry.path);
        const PathKind live = EntryKindAt(data_dir, entry.path);
        if ((live != PathKind::kFile && live != PathKind::kMissing) ||
            (staged != PathKind::kFile &&
             !((resuming || entry.optional) && staged == PathKind::kMissing))) {
            return false;
        }
    }
    if (!resuming && !SnapshotOriginals(data_dir, pending, timestamp, scratch.path())) {
        return false;
    }
    for (const auto& entry : kBackupEntries) {
        const auto staged = pending / entry.path;
        const auto live = data_dir / entry.path;
        if (KindOf(staged) == PathKind::kMissing) continue;
        std::error_code error;
        if (entry.kind == BackupEntryKind::kBinary && fs::file_size(staged, error) == 0 && !error) {
            // The empty history sentinel means the source profile had no segment yet.
            fs::remove(live, error);
            if (error || !fs::remove(staged, error)) return false;
        } else {
            if (error) return false;
            fs::create_directories(live.parent_path(), error);
            if (error || !Rename(staged, live)) return false;
        }
    }
    // Remove the pending name atomically, before recursive cleanup can remove its marker.
    return Rename(pending, scratch.path() / "finished");
}

bool RestorePending(const fs::path& data_dir) {
    return KindOf(data_dir / kPending) != PathKind::kMissing;
}

}  // namespace island
