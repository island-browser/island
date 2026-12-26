#include "download_guard.h"

#include <system_error>
#include <utility>

namespace island {

void DownloadGuard::Start(int browser_id, std::uint32_t id, std::filesystem::path target,
                          std::uint64_t space) {
    Download& download = downloads_[{browser_id, id}];
    download.target = std::move(target);
    download.space = space;
}

void DownloadGuard::Update(int browser_id, std::uint32_t id, bool in_progress,
                           std::int64_t total_bytes) {
    if (!in_progress) {
        downloads_.erase({browser_id, id});
        return;
    }
    downloads_[{browser_id, id}].total_bytes = total_bytes;
}

std::vector<std::pair<int, std::uint32_t>> DownloadGuard::Stop(std::uint64_t space) {
    std::vector<std::pair<int, std::uint32_t>> stopped;
    for (auto& [key, download] : downloads_) {
        if (download.space == space) {
            download.stopped = true;
            stopped.push_back(key);
        }
    }
    return stopped;
}

bool DownloadGuard::Stopped(int browser_id, std::uint32_t id) const {
    const auto found = downloads_.find({browser_id, id});
    return found != downloads_.end() && found->second.stopped;
}

void DownloadGuard::BrowserClosed(int browser_id) {
    for (auto& [key, download] : downloads_) {
        if (key.first == browser_id) {
            download.reports_stopped = true;
        }
    }
}

bool DownloadGuard::Downloading(int browser_id) const {
    for (auto it = downloads_.lower_bound({browser_id, 0});
         it != downloads_.end() && it->first.first == browser_id; ++it) {
        if (!it->second.stopped) {
            return true;
        }
    }
    return false;
}

std::size_t DownloadGuard::Running(std::optional<std::uint64_t> space) const {
    std::size_t running = 0;
    for (const auto& [key, download] : downloads_) {
        if (download.stopped || (space && download.space != *space)) {
            continue;
        }
        bool complete = false;
        if (download.reports_stopped && !download.target.empty()) {
            std::error_code error;
            const std::uintmax_t size = std::filesystem::file_size(download.target, error);
            // The file has its final name from the start, so for a closed page a missing file
            // means the download is over.
            complete = error ? error == std::errc::no_such_file_or_directory
                             : download.total_bytes > 0 &&
                                   size >= static_cast<std::uintmax_t>(download.total_bytes);
        }
        if (!complete) {
            ++running;
        }
    }
    return running;
}

}  // namespace island
