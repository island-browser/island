#include "download_list.h"

#include <algorithm>
#include <cmath>
#include <system_error>
#include <utility>

#include "download_path.h"

namespace island {
namespace {

std::string FileName(const std::filesystem::path& path) {
    const std::u8string name = path.filename().u8string();
    return std::string(name.begin(), name.end());
}

struct Unit {
    std::int64_t bytes;
    const char* name;
};

Unit UnitFor(std::int64_t bytes) {
    if (bytes >= 1'000'000'000) return {1'000'000'000, "GB"};
    if (bytes >= 1'000'000) return {1'000'000, "MB"};
    if (bytes >= 1'000) return {1'000, "KB"};
    return {1, "B"};
}

// One decimal below ten, none from ten on or for whole numbers.
std::string Amount(std::int64_t bytes, const Unit& unit) {
    const double value = static_cast<double>(bytes) / static_cast<double>(unit.bytes);
    const auto tenths = static_cast<std::int64_t>(std::llround(value * 10));
    if (tenths >= 100 || tenths % 10 == 0) {
        return std::to_string(std::llround(value));
    }
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10);
}

std::string Size(std::int64_t bytes) {
    const Unit unit = UnitFor(bytes);
    return Amount(bytes, unit) + " " + unit.name;
}

// Bytes of the UTF-8 sequence that starts with `lead`.
std::size_t SequenceLength(unsigned char lead) {
    if (lead >= 0xF0) return 4;
    if (lead >= 0xE0) return 3;
    if (lead >= 0xC0) return 2;
    return 1;
}

std::string HostOf(std::string_view url) {
    const std::size_t scheme = url.find("://");
    if (scheme == std::string_view::npos) return {};
    const std::string_view protocol = url.substr(0, scheme);
    if (protocol != "http" && protocol != "https") return {};
    url.remove_prefix(scheme + 3);
    url = url.substr(0, url.find_first_of("/?#"));
    if (const std::size_t at = url.rfind('@'); at != std::string_view::npos) {
        url.remove_prefix(at + 1);
    }
    return std::string(url);
}

}  // namespace

void DownloadList::Start(DownloadKey key, std::filesystem::path path, std::string site) {
    std::erase_if(rows_, [key](const DownloadRow& row) { return row.key == key; });
    DownloadRow row;
    row.key = key;
    row.name = FileName(path);
    row.path = std::move(path);
    row.site = std::move(site);
    rows_.insert(rows_.begin(), std::move(row));
    used_ = true;
}

void DownloadList::Update(DownloadKey key, const DownloadReport& report) {
    DownloadRow* row = Mutable(key);
    // A failed download is not final: Chromium can resume an interrupted one by itself.
    if (row == nullptr || row->state == DownloadState::kDone ||
        row->state == DownloadState::kCancelled) {
        return;
    }
    if (!report.path.empty() && report.path != row->path) {
        row->path = report.path;
        row->name = FileName(report.path);
    }
    row->received = report.received;
    row->total = report.total;
    row->state = report.state;
    row->reason = report.reason;
    if (row->state == DownloadState::kDone && row->total <= 0) {
        row->total = row->received;
    }
}

void DownloadList::PageGone(int browser) {
    for (DownloadRow& row : rows_) {
        if (row.key.browser == browser) {
            row.reporting = false;
        }
    }
}

void DownloadList::CheckFiles() {
    for (DownloadRow& row : rows_) {
        std::error_code error;
        if (row.state == DownloadState::kDone) {
            row.missing = !std::filesystem::exists(row.path, error) && !error;
            continue;
        }
        if (row.reporting || IsDownloadOver(row.state) || row.path.empty()) {
            continue;
        }
        const std::uintmax_t size = std::filesystem::file_size(row.path, error);
        if (error) {
            if (error == std::errc::no_such_file_or_directory) {
                row.state = DownloadState::kFailed;
                row.reason = "stopped";
            }
            continue;
        }
        row.received = static_cast<std::int64_t>(size);
        row.state = DownloadState::kRunning;
        if (row.total > 0 && row.received >= row.total) {
            row.state = DownloadState::kDone;
        }
    }
}

void DownloadList::ClearFinished() {
    std::erase_if(rows_, [](const DownloadRow& row) { return IsDownloadClearable(row); });
}

const DownloadRow* DownloadList::Find(DownloadKey key) const {
    const auto found = std::ranges::find(rows_, key, &DownloadRow::key);
    return found == rows_.end() ? nullptr : &*found;
}

DownloadRow* DownloadList::Mutable(DownloadKey key) {
    const auto found = std::ranges::find(rows_, key, &DownloadRow::key);
    return found == rows_.end() ? nullptr : &*found;
}

bool DownloadList::Running() const {
    return std::ranges::any_of(rows_, [](const DownloadRow& row) {
        return row.state == DownloadState::kRunning && row.reporting;
    });
}

std::optional<double> DownloadList::Progress() const {
    double received = 0;
    double total = 0;
    for (const DownloadRow& row : rows_) {
        if (row.state == DownloadState::kRunning && row.reporting && row.total > 0) {
            received += static_cast<double>(std::min(row.received, row.total));
            total += static_cast<double>(row.total);
        }
    }
    if (total <= 0) {
        return std::nullopt;
    }
    return received / total;
}

DownloadRowActions DownloadActionsFor(const DownloadRow& row) {
    if (row.state == DownloadState::kDone && !row.missing) {
        return {.first = std::nullopt, .second = DownloadAction::kReveal};
    }
    if (IsDownloadClearable(row)) {
        return {};
    }
    return {.first = row.state == DownloadState::kPaused ? DownloadAction::kResume
                                                         : DownloadAction::kPause,
            .second = DownloadAction::kCancel};
}

std::string DownloadSizeText(std::int64_t received, std::int64_t total) {
    received = std::max<std::int64_t>(received, 0);
    if (total <= 0) {
        return Size(received);
    }
    const Unit unit = UnitFor(total);
    return Amount(std::min(received, total), unit) + " of " + Size(total);
}

std::string DownloadDetailText(const DownloadRow& row) {
    std::string what;
    switch (row.state) {
        case DownloadState::kRunning:
            what = DownloadSizeText(row.received, row.reporting ? row.total : 0);
            break;
        case DownloadState::kPaused:
            what = "Paused \xC2\xB7 " + DownloadSizeText(row.received, row.total);
            break;
        case DownloadState::kDone:
            what = row.missing ? "Moved or deleted" : Size(row.total);
            break;
        case DownloadState::kCancelled:
            what = "Cancelled";
            break;
        case DownloadState::kFailed:
            what = "Failed: " + (row.reason.empty() ? std::string("stopped") : row.reason);
            break;
    }
    return row.site.empty() ? what : row.site + " \xC2\xB7 " + what;
}

std::string DownloadSite(std::string_view url, std::string_view page_url) {
    if (url.starts_with("blob:")) {
        url.remove_prefix(5);
    }
    std::string host = HostOf(url);
    return host.empty() ? HostOf(page_url) : host;
}

std::string ElideDownloadName(std::string_view name, std::size_t max_characters) {
    std::vector<std::size_t> starts;
    for (std::size_t at = 0; at < name.size();
         at += SequenceLength(static_cast<unsigned char>(name[at]))) {
        starts.push_back(at);
    }
    if (starts.size() <= max_characters || max_characters < 3) {
        return std::string(name);
    }
    const std::size_t tail = (max_characters - 1) / 2;
    const std::size_t head = max_characters - 1 - tail;
    return std::string(name.substr(0, starts[head])) + "\xE2\x80\xA6" +
           std::string(name.substr(starts[starts.size() - tail]));
}

std::string ElideDownloadSite(std::string_view site, std::size_t max_characters) {
    std::vector<std::size_t> starts;
    for (std::size_t at = 0; at < site.size();
         at += SequenceLength(static_cast<unsigned char>(site[at]))) {
        starts.push_back(at);
    }
    if (starts.size() <= max_characters || max_characters < 2) {
        return std::string(site);
    }
    return "\xE2\x80\xA6" + std::string(site.substr(starts[starts.size() - (max_characters - 1)]));
}

}  // namespace island
