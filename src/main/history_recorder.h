#ifndef ISLAND_HISTORY_RECORDER_H_
#define ISLAND_HISTORY_RECORDER_H_

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace island {

// The lowercase host of an absolute http or https URL. Nothing else qualifies: other schemes,
// URLs that carry credentials, and URLs without a host. Ports are dropped and IPv6 literals keep
// their brackets. History is grouped by this host, so `Docs.Test:8443` and `docs.test` are one
// site.
[[nodiscard]] std::optional<std::string> WebUrlHost(std::string_view url);

struct HistoryResult {
    std::string url;
    std::string title;
    std::uint64_t visited_at_ms = 0;
    std::size_t visit_count = 0;
    double score = 0.0;

    bool operator==(const HistoryResult&) const = default;
};

// Owns Island's on-device history SearchIndex on one background sequence.
// Every Ingest, Query and Flush runs on that sequence because SearchIndex S0
// permits concurrent readers but no reader/writer overlap. The UI only queues
// work and receives query/clear callbacks.
class HistoryRecorder final {
  public:
    struct Options {
        std::filesystem::path segment_path;
        std::size_t max_entries = 50'000;
        std::size_t flush_every_ingests = 50;
        std::chrono::milliseconds flush_interval = std::chrono::seconds(60);
        // Test seam, called on the worker thread as a rebuild of the saved history gets to each
        // step: what is on disk then is what a kill at that moment would leave.
        std::function<void(std::string_view)> on_rebuild_step;
        // Test seam that stands in for deleting a merged backup, to make that fail.
        std::function<void(const std::filesystem::path&)> remove_backup;
    };

    using QueryCallback = std::function<void(std::vector<HistoryResult>)>;
    using ClearCallback = std::function<void(bool)>;
    // The visits, and whether older ones were left out by the limit.
    using ListCallback = std::function<void(std::vector<HistoryResult>, bool)>;

    explicit HistoryRecorder(Options options);
    ~HistoryRecorder();

    HistoryRecorder(const HistoryRecorder&) = delete;
    HistoryRecorder& operator=(const HistoryRecorder&) = delete;

    // Returns false without queueing anything when the URL is not an http(s)
    // page, carries credentials, or belongs to a private browsing context.
    bool RecordNavigation(std::string url, std::string title, std::uint64_t visited_at_ms,
                          bool private_mode = false);

    // Re-indexes a title that arrived after the commit without counting a new
    // visit. Unknown/non-web URLs are ignored.
    bool UpdateTitle(std::string url, std::string title);

    void QueryAsync(std::string query, std::uint64_t query_now_ms, std::size_t max_results,
                    QueryCallback callback);
    void ClearAsync(ClearCallback callback = {});
    // Visits newest first, at most `max_results`, for the History page. A run of visits to one
    // address is listed once, at its latest. `filter` keeps the visits whose title or address
    // holds every one of its words (ASCII case ignored); empty keeps all.
    void ListAsync(std::string filter, std::size_t max_results, ListCallback callback);
    // Deletes every visit to `url` from memory and from disk. The callback gets false when the
    // saved history could not be rewritten.
    void ForgetAsync(std::string url, ClearCallback callback = {});
    // The most visited sites, most visits first (then the latest visit). Visits are grouped by
    // normalized host before the limit applies; each site is represented by its latest page, and
    // `score` is the site's visit count. Feeds the start page's speed-dial tiles.
    void MostVisitedAsync(std::size_t max_results, QueryCallback callback);

    // Stops accepting work and asks the worker to flush after all queued work.
    // The flush itself stays off the caller's thread. Destruction joins it.
    void BeginShutdown();

    // Deterministic seams for the CEF-free GoogleTests.
    void WaitForIdleForTest();
    [[nodiscard]] std::vector<HistoryResult> QueryForTest(std::string query,
                                                          std::uint64_t query_now_ms,
                                                          std::size_t max_results = 8);
    [[nodiscard]] std::vector<HistoryResult> MostVisitedForTest(std::size_t max_results);
    [[nodiscard]] std::size_t EntryCountForTest();

    [[nodiscard]] static std::string NormalizeHistoryUrl(std::string_view url);

    // Public only so the out-of-line worker helpers can keep the header free
    // of SearchIndex; callers should treat these as implementation details.
    struct Visit;
    struct WorkerState;

  private:
    using Task = std::function<void(WorkerState&)>;

    bool Enqueue(Task task);
    void Run();

    Options options_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Task> tasks_;
    bool stopping_ = false;
    std::thread worker_;
};

}  // namespace island

#endif  // ISLAND_HISTORY_RECORDER_H_
