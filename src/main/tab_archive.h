#ifndef ISLAND_MAIN_TAB_ARCHIVE_H_
#define ISLAND_MAIN_TAB_ARCHIVE_H_

// Tabs the optional cleanup took off the sidebar, and when it may run. CEF-free; the file is
// tab_archive.json in the support directory and never leaves the computer.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace island {

inline constexpr std::int64_t kDayMs = 24LL * 60 * 60 * 1000;

// The Settings choices, in days; 0 means never, the default.
[[nodiscard]] inline bool IsValidTabArchiveDays(int days) noexcept {
    return days == 0 || days == 1 || days == 7 || days == 30;
}

// Whether a tab last shown at |shown_ms| has been unused for |days|.
[[nodiscard]] inline bool TabArchiveDue(std::int64_t shown_ms, std::int64_t now_ms,
                                        int days) noexcept {
    return days > 0 && shown_ms > 0 && now_ms - shown_ms >= days * kDayMs;
}

// No cleanup in the first hour after a start, and none for an hour after the clock jumped (the
// computer slept, or its time was changed).
class TabArchiveHold {
  public:
    static constexpr std::int64_t kHoldMs = 60LL * 60 * 1000;

    // Holds for another hour from the next tick (the setting changed).
    void Restart() { last_ms_.reset(); }

    // Called on every tick; true when cleanup may run.
    bool Tick(std::int64_t now_ms) {
        if (!last_ms_ || now_ms - *last_ms_ > kHoldMs || now_ms < *last_ms_ - 60 * 1000) {
            until_ms_ = now_ms + kHoldMs;
        }
        last_ms_ = now_ms;
        return now_ms >= until_ms_;
    }

  private:
    std::optional<std::int64_t> last_ms_;
    std::int64_t until_ms_ = 0;
};

// What decides whether the cleanup may take a tab, whatever its age.
struct ArchiveFacts {
    bool web_page = true;
    bool selected = false;  // in its own space
    bool pinned = false;
    bool split = false;
    bool grouped = false;  // tab group, project or research group
    bool playing = false;
    bool unsaved_input = false;
    bool downloading = false;
    bool capturing = false;  // camera or microphone
    bool agent_in_use = false;
};

[[nodiscard]] inline bool ArchiveKeeps(const ArchiveFacts& tab) noexcept {
    return !tab.web_page || tab.selected || tab.pinned || tab.split || tab.grouped || tab.playing ||
           tab.unsaved_input || tab.downloading ||
           tab.capturing || tab.agent_in_use;
}

struct ArchivedTab {
    std::uint64_t id = 0;
    std::uint64_t space_id = 0;
    std::string url;
    std::string title;
    std::int64_t archived_ms = 0;
    std::string custom_title;  // the name the person gave the tab, if any

    bool operator==(const ArchivedTab&) const = default;
};

class TabArchive {
  public:
    static constexpr std::size_t kMaxEntries = 1000;
    static constexpr std::int64_t kKeepMs = 30 * kDayMs;

    // A missing file loads as an empty archive. A damaged one is first renamed to
    // <name>.damaged-N.json; if that fails, the archive cannot be saved.
    static TabArchive Load(const std::filesystem::path& path);
    [[nodiscard]] bool Save(const std::filesystem::path& path) const;

    [[nodiscard]] bool full() const noexcept { return tabs_.size() >= kMaxEntries; }
    // Puts |tab| first and gives it an id of its own. Not when full.
    void Add(ArchivedTab tab);
    [[nodiscard]] const ArchivedTab* Find(std::uint64_t id) const;
    bool Remove(std::uint64_t id);
    bool RemoveSpace(std::uint64_t space_id);
    // Drops entries older than kKeepMs. True when something went.
    bool Prune(std::int64_t now_ms);
    // Empties the archive and removes its file, the partial one and every damaged copy. A file
    // that could not be kept aside can be written again once it is gone.
    void Clear(const std::filesystem::path& path);

    [[nodiscard]] const std::vector<ArchivedTab>& tabs() const noexcept { return tabs_; }

  private:
    std::vector<ArchivedTab> tabs_;  // newest first
    bool writable_ = true;
};

}  // namespace island

#endif  // ISLAND_MAIN_TAB_ARCHIVE_H_
