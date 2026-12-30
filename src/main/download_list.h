#ifndef ISLAND_MAIN_DOWNLOAD_LIST_H_
#define ISLAND_MAIN_DOWNLOAD_LIST_H_

// CEF-free list of this run's downloads, shown on the downloads card. It lives until Island
// quits and is never written to disk. DownloadGuard is the other record: it only counts what
// quitting would stop.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace island {

enum class DownloadState { kRunning, kPaused, kDone, kCancelled, kFailed };

// What a button on a row asks for.
enum class DownloadAction { kPause, kResume, kCancel, kReveal };

// Download numbers repeat between profiles, so a download is known by its page and number.
struct DownloadKey {
    int browser = 0;
    std::uint32_t id = 0;

    bool operator==(const DownloadKey&) const = default;
};

struct DownloadRow {
    DownloadKey key;
    std::filesystem::path path;
    std::string name;
    // The host the file came from. Empty when there is none to name.
    std::string site;
    std::int64_t received = 0;
    // Zero or less while unknown.
    std::int64_t total = 0;
    DownloadState state = DownloadState::kRunning;
    // Why a kFailed download failed, in words.
    std::string reason;
    // False once the page is gone and nothing more will be reported.
    bool reporting = true;
    // The file of a finished download is no longer where it was saved.
    bool missing = false;

    bool operator==(const DownloadRow&) const = default;
};

// One report about a running download.
struct DownloadReport {
    // Empty while the file has no name yet.
    std::filesystem::path path;
    std::int64_t received = 0;
    std::int64_t total = 0;
    DownloadState state = DownloadState::kRunning;
    std::string reason;
};

class DownloadList {
  public:
    // A download got its file name.
    void Start(DownloadKey key, std::filesystem::path path, std::string site);
    // Ignored for a download the list does not hold, such as a cleared one.
    void Update(DownloadKey key, const DownloadReport& report);
    void PageGone(int browser);
    // Looks at the files: a finished download whose file is gone is missing, and one that
    // reports no more is done once its file has the full size.
    void CheckFiles();
    // Drops every row that is over, or whose page is gone. The files stay.
    void ClearFinished();

    // Newest first.
    [[nodiscard]] const std::vector<DownloadRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] const DownloadRow* Find(DownloadKey key) const;
    // Whether anything was ever downloaded: the toolbar button stays from then on.
    [[nodiscard]] bool used() const noexcept { return used_; }
    // A download that is still reporting. One whose page is gone does not count, so the button
    // cannot stay lit over something that will never be heard from again.
    [[nodiscard]] bool Running() const;
    // How far the running downloads are, from 0 to 1. Empty when nothing runs or when no
    // running download has a known size.
    [[nodiscard]] std::optional<double> Progress() const;

  private:
    [[nodiscard]] DownloadRow* Mutable(DownloadKey key);

    std::vector<DownloadRow> rows_;
    bool used_ = false;
};

[[nodiscard]] constexpr bool IsDownloadOver(DownloadState state) noexcept {
    return state != DownloadState::kRunning && state != DownloadState::kPaused;
}

// Whether Clear removes this row.
[[nodiscard]] constexpr bool IsDownloadClearable(const DownloadRow& row) noexcept {
    return IsDownloadOver(row.state) || !row.reporting;
}

// A row's two buttons: the leading one and the trailing one.
struct DownloadRowActions {
    std::optional<DownloadAction> first;
    std::optional<DownloadAction> second;
};

[[nodiscard]] DownloadRowActions DownloadActionsFor(const DownloadRow& row);

// "12 of 48 MB", or only what has arrived while the size is unknown. Decimal units, as Finder.
[[nodiscard]] std::string DownloadSizeText(std::int64_t received, std::int64_t total);

// The second line of a row: the site, what happened and how much.
[[nodiscard]] std::string DownloadDetailText(const DownloadRow& row);

// The host to show for a download from `url`. A file made by a page (data:, blob:) is that
// page's, so `page_url` names it.
[[nodiscard]] std::string DownloadSite(std::string_view url, std::string_view page_url);

// `name` cut in the middle to at most `max_characters`, keeping its end and so its extension.
[[nodiscard]] std::string ElideDownloadName(std::string_view name, std::size_t max_characters);

// `site` cut at the start, so that the domain it ends with stays whole.
[[nodiscard]] std::string ElideDownloadSite(std::string_view site, std::size_t max_characters);

}  // namespace island

#endif  // ISLAND_MAIN_DOWNLOAD_LIST_H_
