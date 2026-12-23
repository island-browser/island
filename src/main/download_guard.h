#ifndef ISLAND_MAIN_DOWNLOAD_GUARD_H_
#define ISLAND_MAIN_DOWNLOAD_GUARD_H_

// CEF-free record of the downloads that quitting would stop.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>

namespace island {

class DownloadGuard {
  public:
    // A download got its file name.
    void Start(std::uint32_t id, int browser_id, std::filesystem::path target);
    // The latest report for a download. A finished, cancelled or failed one is forgotten.
    void Update(std::uint32_t id, int browser_id, bool in_progress);
    // The page is gone and CEF reports nothing more about its downloads, which still run.
    void BrowserClosed(int browser_id);
    // Downloads still running. One whose page is gone counts until its file appears.
    [[nodiscard]] std::size_t Running() const;

  private:
    struct Download {
        int browser_id = 0;
        std::filesystem::path target;
        bool reports_stopped = false;
    };

    std::map<std::uint32_t, Download> downloads_;
};

}  // namespace island

#endif  // ISLAND_MAIN_DOWNLOAD_GUARD_H_
