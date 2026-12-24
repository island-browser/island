#ifndef ISLAND_MAIN_DOWNLOAD_GUARD_H_
#define ISLAND_MAIN_DOWNLOAD_GUARD_H_

// CEF-free record of the downloads that quitting would stop.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace island {

class DownloadGuard {
  public:
    // Download numbers repeat between profiles, so a download is known by its page and number.
    // A download got its file name.
    // `space` is the space whose site data the download runs in.
    void Start(int browser_id, std::uint32_t id, std::filesystem::path target,
               std::uint64_t space = 0);
    // The latest report. `total_bytes` is zero or less while unknown. A download that is no
    // longer in progress is forgotten.
    void Update(int browser_id, std::uint32_t id, bool in_progress, std::int64_t total_bytes);
    // The page is gone and CEF reports nothing more about its downloads, which still run.
    // Gives up the downloads of `space`: they no longer count. Returns their (browser, id) keys.
    std::vector<std::pair<int, std::uint32_t>> Stop(std::uint64_t space);
    [[nodiscard]] bool Stopped(int browser_id, std::uint32_t id) const;
    void BrowserClosed(int browser_id);
    // Whether this page has a download that is not over.
    [[nodiscard]] bool Downloading(int browser_id) const;
    // Downloads still running. One whose page is gone counts until its file has the full size;
    // the file has its final name from the start, so its presence proves nothing.
    // With `space`, only that space's downloads.
    [[nodiscard]] std::size_t Running(std::optional<std::uint64_t> space = std::nullopt) const;

  private:
    struct Download {
        std::filesystem::path target;
        std::int64_t total_bytes = 0;
        bool reports_stopped = false;
        std::uint64_t space = 0;
        bool stopped = false;
    };

    std::map<std::pair<int, std::uint32_t>, Download> downloads_;
};

}  // namespace island

#endif  // ISLAND_MAIN_DOWNLOAD_GUARD_H_
