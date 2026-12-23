#include "download_guard.h"

#include <system_error>
#include <utility>

namespace island {

void DownloadGuard::Start(std::uint32_t id, int browser_id, std::filesystem::path target) {
    downloads_[id] = {.browser_id = browser_id, .target = std::move(target)};
}

void DownloadGuard::Update(std::uint32_t id, int browser_id, bool in_progress) {
    if (!in_progress) {
        downloads_.erase(id);
        return;
    }
    Download& download = downloads_[id];
    download.browser_id = browser_id;
}

void DownloadGuard::BrowserClosed(int browser_id) {
    for (auto& [id, download] : downloads_) {
        if (download.browser_id == browser_id) {
            download.reports_stopped = true;
        }
    }
}

std::size_t DownloadGuard::Running() const {
    std::size_t running = 0;
    for (const auto& [id, download] : downloads_) {
        // Chromium gives a file its final name when the download completes.
        std::error_code error;
        if (!download.reports_stopped || download.target.empty() ||
            !std::filesystem::exists(download.target, error)) {
            ++running;
        }
    }
    return running;
}

}  // namespace island
