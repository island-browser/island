#include "history_recorder.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <future>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "search/index/search_index.h"
#include "search/tokenizer.h"
#include "search/types.h"

namespace island {
namespace {

constexpr std::string_view kVisitTag = "island-history-visit";
constexpr std::string_view kTitleTag = "island-history-title";
constexpr std::size_t kExtraDocumentsShare = 50;

bool StartsWithAsciiCaseInsensitive(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t index = 0; index < prefix.size(); ++index) {
        char actual = text[index];
        if (actual >= 'A' && actual <= 'Z') {
            actual = static_cast<char>(actual - 'A' + 'a');
        }
        if (actual != prefix[index]) {
            return false;
        }
    }
    return true;
}

std::string LowerAscii(std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return lower;
}

}  // namespace

std::optional<std::string> WebUrlHost(std::string_view url) {
    const std::size_t scheme_end = url.find("://");
    if (scheme_end == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string scheme = LowerAscii(url.substr(0, scheme_end));
    if (scheme != "http" && scheme != "https") {
        return std::nullopt;
    }
    const std::string_view rest = url.substr(scheme_end + 3);
    const std::string_view authority = rest.substr(0, rest.find_first_of("/?#"));
    if (authority.find('@') != std::string_view::npos) {
        return std::nullopt;
    }
    std::string_view host = authority;
    if (host.starts_with('[')) {
        const std::size_t close = host.find(']');
        if (close == std::string_view::npos) {
            return std::nullopt;
        }
        host = host.substr(0, close + 1);
    } else {
        host = host.substr(0, host.find(':'));
    }
    if (host.empty()) {
        return std::nullopt;
    }
    return LowerAscii(host);
}

struct HistoryRecorder::Visit {
    std::string url;
    std::string title;
    std::uint64_t visited_at_ms = 0;
};

struct HistoryRecorder::WorkerState {
    std::unique_ptr<search::SearchIndex> index;
    std::vector<Visit> visits;
    std::size_t physical_documents = 0;
    std::size_t ingests_since_flush = 0;
    bool dirty = false;
    // The visits of a backup an interrupted rebuild left are in `visits`, so it may go once
    // they are safely written.
    bool backup_merged = false;
    // A rebuild failed, so the index maps a saved file it cannot flush over. The next flush
    // rebuilds instead.
    bool rebuild_owed = false;
    // A clear could not remove the saved file, so it is not read again, only replaced.
    bool discard_saved = false;
};

namespace {

bool IngestVisit(search::SearchIndex& index, const HistoryRecorder::Visit& visit,
                 std::string_view tag) {
    search::DocumentInput input;
    input.url = visit.url;
    input.title = visit.title;
    input.visited_at_ms = visit.visited_at_ms;
    input.partition_tag = std::string(tag);
    return index.Ingest(input).has_value();
}

std::vector<HistoryRecorder::Visit> ReadLogicalVisits(search::SearchIndex& index,
                                                      std::size_t max_entries) {
    std::vector<HistoryRecorder::Visit> visits;
    // A visit may have one later title-update document. Scan at most twice the
    // logical cap from the tail so even a segment from an older build cannot
    // turn startup into an unbounded replay.
    const std::uint64_t next = index.next_doc_id();
    const std::uint64_t scan_limit = static_cast<std::uint64_t>(max_entries) * 2;
    const std::uint64_t first = next > scan_limit ? next - scan_limit : 1;
    for (std::uint64_t raw_id = first; raw_id < next; ++raw_id) {
        const std::optional<search::StoredDocument> document =
            index.LoadDocument(static_cast<search::DocId>(raw_id));
        if (!document.has_value()) {
            continue;
        }
        const bool title_update = document->partition_tag == kTitleTag;
        if (title_update) {
            for (auto it = visits.rbegin(); it != visits.rend(); ++it) {
                if (it->url == document->url && it->visited_at_ms == document->visited_at_ms) {
                    it->title = document->title;
                    break;
                }
            }
            continue;
        }
        visits.push_back({.url = document->url,
                          .title = document->title,
                          .visited_at_ms = document->visited_at_ms});
    }
    if (visits.size() > max_entries) {
        visits.erase(visits.begin(), visits.end() - static_cast<std::ptrdiff_t>(max_entries));
    }
    return visits;
}

std::filesystem::path Sibling(const std::filesystem::path& path, const char* suffix) {
    std::filesystem::path sibling = path;
    sibling += suffix;
    return sibling;
}

// Where the new index is written before it takes the place of the saved one.
constexpr const char* kRebuildSuffix = ".rebuild";

bool OpenEmptyIndex(const HistoryRecorder::Options& options, HistoryRecorder::WorkerState& state) {
    search::SearchIndex::Options index_options;
    index_options.segment_path =
        state.discard_saved ? Sibling(options.segment_path, kRebuildSuffix) : options.segment_path;
    auto opened = search::SearchIndex::Open(std::move(index_options));
    if (!opened.has_value()) {
        return false;
    }
    state.index = std::move(opened.value());
    state.physical_documents = static_cast<std::size_t>(state.index->next_doc_id() - 1);
    return true;
}

// What Island 0.11.2 and older renamed the saved history to while rebuilding it.
constexpr const char* kBackupSuffix = ".rebuild-backup";

// Holds the identity of a backup whose visits are already in the saved file.
constexpr const char* kMergedSuffix = ".rebuild-backup.merged";

std::string FileIdentity(const std::filesystem::path& path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    const auto written = std::filesystem::last_write_time(path, error);
    return std::to_string(size) + ' ' +
           std::to_string(static_cast<long long>(written.time_since_epoch().count()));
}

bool IsMergedBackup(const std::filesystem::path& backup, const std::filesystem::path& marker) {
    std::ifstream file(marker);
    std::string identity;
    return std::getline(file, identity) && identity == FileIdentity(backup);
}

// Deletes a backup whose visits are no longer wanted from it. It is marked first, so that no
// later start merges it again if it cannot be deleted now. False while it is still on disk.
bool RetireBackup(const HistoryRecorder::Options& options) {
    const std::filesystem::path backup = Sibling(options.segment_path, kBackupSuffix);
    const std::filesystem::path marker = Sibling(options.segment_path, kMergedSuffix);
    std::error_code error;
    if (std::filesystem::exists(backup, error)) {
        std::ofstream(marker, std::ios::trunc) << FileIdentity(backup) << '\n';
        if (options.remove_backup) {
            options.remove_backup(backup);
        } else {
            std::filesystem::remove(backup, error);
        }
        if (std::filesystem::exists(backup, error) || error) {
            return false;
        }
    }
    std::filesystem::remove(marker, error);
    return true;
}

// Whether the file `index` flushed holds exactly `visits`.
bool ReadsBack(const search::SearchIndex& index,
               const std::vector<HistoryRecorder::Visit>& visits) {
    if (!index.has_segment() || index.next_doc_id() != visits.size() + 1) {
        return false;
    }
    for (std::size_t position = 0; position < visits.size(); ++position) {
        const std::optional<search::StoredDocument> document =
            index.LoadDocument(static_cast<search::DocId>(position + 1));
        if (!document.has_value() || document->url != visits[position].url ||
            document->title != visits[position].title ||
            document->visited_at_ms != visits[position].visited_at_ms) {
            return false;
        }
    }
    return true;
}

// Writes the history anew. SearchIndex S0 cannot merge a segment that predates its MemTable, so
// every visit is ingested into an empty index, written next to the saved file, read back, and
// only then moved over it. Stopping at any point leaves one complete history file.
bool RebuildIndex(const HistoryRecorder::Options& options, HistoryRecorder::WorkerState& state) {
    const auto reached = [&options](std::string_view step) {
        if (options.on_rebuild_step) {
            options.on_rebuild_step(step);
        }
    };
    state.index.reset();
    std::error_code error;
    std::filesystem::create_directories(options.segment_path.parent_path(), error);
    if (error) {
        return false;
    }
    const std::filesystem::path side = Sibling(options.segment_path, kRebuildSuffix);
    const auto give_up = [&] {
        state.index.reset();
        std::filesystem::remove(side, error);
        static_cast<void>(OpenEmptyIndex(options, state));
        state.rebuild_owed = true;
        state.ingests_since_flush = 0;
        return false;
    };

    if (state.visits.empty()) {
        // Nothing is left to keep, so the saved files go.
        std::filesystem::remove(options.segment_path, error);
        if (error) {
            return give_up();
        }
        if (state.backup_merged) {
            state.backup_merged = !RetireBackup(options);
        }
        state.rebuild_owed = false;
        state.discard_saved = false;
        state.ingests_since_flush = 0;
        state.dirty = false;
        return OpenEmptyIndex(options, state) && !state.backup_merged;
    }

    std::filesystem::remove(side, error);
    std::filesystem::remove(Sibling(side, ".tmp"), error);
    search::SearchIndex::Options index_options;
    index_options.segment_path = side;
    auto opened = search::SearchIndex::Open(std::move(index_options));
    if (!opened.has_value()) {
        return give_up();
    }
    state.index = std::move(opened.value());
    for (const HistoryRecorder::Visit& visit : state.visits) {
        if (!IngestVisit(*state.index, visit, kVisitTag)) {
            return give_up();
        }
    }
    reached("ingested");
    if (!state.index->Flush().has_value()) {
        return give_up();
    }
    reached("written");
    if (!ReadsBack(*state.index, state.visits)) {
        return give_up();
    }
    reached("verified");
    if (!state.index->MoveSegment(options.segment_path).has_value()) {
        return give_up();
    }
    reached("replaced");
    state.physical_documents = state.visits.size();
    state.ingests_since_flush = 0;
    state.dirty = false;
    state.rebuild_owed = false;
    state.discard_saved = false;
    if (state.backup_merged) {
        state.backup_merged = !RetireBackup(options);
        reached("backup-removed");
    }
    return true;
}

bool FlushIfDirty(const HistoryRecorder::Options& options, HistoryRecorder::WorkerState& state) {
    if (state.rebuild_owed) {
        return RebuildIndex(options, state);
    }
    if (!state.dirty || state.index == nullptr) {
        return true;
    }
    if (!state.index->Flush().has_value()) {
        return false;
    }
    state.dirty = false;
    state.ingests_since_flush = 0;
    return true;
}

// Adds to state.visits those of a backup an interrupted rebuild left behind. The saved file may
// be missing, or hold only what was visited since.
void MergeBackup(const HistoryRecorder::Options& options, HistoryRecorder::WorkerState& state) {
    const std::filesystem::path backup = Sibling(options.segment_path, kBackupSuffix);
    std::error_code error;
    if (!std::filesystem::exists(backup, error)) {
        return;
    }
    if (IsMergedBackup(backup, Sibling(options.segment_path, kMergedSuffix))) {
        state.backup_merged = !RetireBackup(options);
        return;
    }
    search::SearchIndex::Options index_options;
    index_options.segment_path = backup;
    auto opened = search::SearchIndex::Open(std::move(index_options));
    // A damaged backup is set aside by Open and stays on disk.
    if (!opened.has_value() || !opened.value()->has_segment()) {
        return;
    }
    std::vector<HistoryRecorder::Visit> visits =
        ReadLogicalVisits(*opened.value(), options.max_entries);
    visits.insert(visits.end(), state.visits.begin(), state.visits.end());
    const auto key = [](const HistoryRecorder::Visit& visit) {
        return std::tie(visit.visited_at_ms, visit.url);
    };
    std::stable_sort(visits.begin(), visits.end(),
                     [&key](const auto& lhs, const auto& rhs) { return key(lhs) < key(rhs); });
    // A visit in both is listed once, with the saved file's title.
    std::vector<HistoryRecorder::Visit> merged;
    for (HistoryRecorder::Visit& visit : visits) {
        if (!merged.empty() && key(merged.back()) == key(visit)) {
            merged.back() = std::move(visit);
        } else {
            merged.push_back(std::move(visit));
        }
    }
    if (merged.size() > options.max_entries) {
        merged.erase(merged.begin(),
                     merged.end() - static_cast<std::ptrdiff_t>(options.max_entries));
    }
    state.visits = std::move(merged);
    state.backup_merged = true;
}

void Initialize(const HistoryRecorder::Options& options, HistoryRecorder::WorkerState& state) {
    std::error_code error;
    std::filesystem::create_directories(options.segment_path.parent_path(), error);
    if (!OpenEmptyIndex(options, state)) {
        return;
    }
    if (state.index->has_segment()) {
        state.visits = ReadLogicalVisits(*state.index, options.max_entries);
    }
    MergeBackup(options, state);
    if (state.visits.empty()) {
        return;
    }
    static_cast<void>(RebuildIndex(options, state));
}

// Lowercased alphanumeric words of `text`. Query-syntax characters never reach SearchIndex:
// history text is not a search expression.
std::vector<std::string> QueryWords(std::string_view text) {
    std::vector<std::string> words;
    std::string word;
    const auto flush = [&] {
        if (!word.empty()) {
            words.push_back(std::move(word));
            word.clear();
        }
    };
    for (const char ch : search::FoldCase(text)) {
        const auto byte = static_cast<unsigned char>(ch);
        if (std::isalnum(byte) != 0) {
            word.push_back(ch);
        } else if (byte >= 0x80) {
            word.push_back(ch);
        } else {
            flush();
        }
    }
    flush();
    return words;
}

bool IsWordByte(char ch) {
    const auto byte = static_cast<unsigned char>(ch);
    return byte >= 0x80 || std::isalnum(byte) != 0;
}

// Whether `text` from `position` on, case folded, begins with the folded `prefix`.
bool StartsWithFolded(std::string_view text, std::size_t position, std::string_view prefix) {
    std::array<char, 3> character{};
    for (std::size_t matched = 0; matched < prefix.size();) {
        if (position >= text.size()) {
            return false;
        }
        const std::size_t length = search::FoldCharacter(text, position, character);
        const std::size_t compared = std::min(length, prefix.size() - matched);
        if (prefix.compare(matched, compared, character.data(), compared) != 0) {
            return false;
        }
        matched += compared;
        position += length;
    }
    return true;
}

// Whether a word of `text`, as QueryWords splits it, starts with `prefix` (a word QueryWords
// returned). Allocates nothing: a query asks this of every page in the history.
bool HasWordStartingWith(std::string_view text, std::string_view prefix) {
    for (std::size_t start = 0; start + prefix.size() <= text.size(); ++start) {
        if ((start == 0 || !IsWordByte(text[start - 1])) && StartsWithFolded(text, start, prefix)) {
            return true;
        }
    }
    return false;
}

// Palette queries are typed character by character, so every query word also matches as a
// prefix of a title or URL word ("quok" finds "Quokka"). SearchIndex only matches whole terms.
bool MatchesAsPrefixes(const std::vector<std::string>& query_words,
                       const HistoryRecorder::Visit& visit) {
    return std::all_of(query_words.begin(), query_words.end(), [&](const std::string& word) {
        return HasWordStartingWith(visit.title, word) || HasWordStartingWith(visit.url, word);
    });
}

std::vector<HistoryResult> QueryHistory(HistoryRecorder::WorkerState& state, std::string query,
                                        std::uint64_t query_now_ms, std::size_t max_results) {
    if (state.index == nullptr || query.empty() || max_results == 0) {
        return {};
    }

    search::Query search_query;
    const std::vector<std::string> query_words = QueryWords(query);
    if (query_words.empty()) {
        return {};
    }
    for (const std::string& word : query_words) {
        search_query.text += search_query.text.empty() ? "" : " ";
        search_query.text += word;
    }
    search_query.max_results = std::max<std::size_t>(state.physical_documents, max_results);
    const search::SearchResult raw = state.index->Query(search_query, query_now_ms);

    // One entry per address. It points into state.visits, so nothing is copied for the pages
    // that do not make the list.
    struct Page {
        const HistoryRecorder::Visit* latest = nullptr;
        std::size_t visit_count = 0;
        double score = 0.0;
        bool matched = false;
    };
    std::unordered_map<std::string_view, Page> pages;
    pages.reserve(state.visits.size());
    for (const HistoryRecorder::Visit& visit : state.visits) {
        Page& page = pages[visit.url];
        page.latest = &visit;
        ++page.visit_count;
    }
    for (const search::SearchHit& hit : raw.hits) {
        const auto page = pages.find(hit.url);
        if (page != pages.end()) {
            page->second.matched = true;
            page->second.score = std::max(page->second.score, hit.score);
        }
    }

    // Prefix-only matches rank below every whole-term hit; recency and visits order them.
    constexpr double kPrefixOnlyScore = 1e-6;
    std::vector<const Page*> matched;
    for (auto& [url, page] : pages) {
        if (!page.matched) {
            if (!MatchesAsPrefixes(query_words, *page.latest)) {
                continue;
            }
            page.score = kPrefixOnlyScore;
        }
        // SearchIndex supplies BM25 + recency. Repeated visits are an explicit
        // local intent signal, so apply a small logarithmic multiplier without
        // allowing raw frequency to swamp relevance.
        page.score *= 1.0 + 0.10 * std::log1p(static_cast<double>(page.visit_count));
        matched.push_back(&page);
    }
    const std::size_t count = std::min(max_results, matched.size());
    std::partial_sort(matched.begin(), matched.begin() + static_cast<std::ptrdiff_t>(count),
                      matched.end(), [](const Page* lhs, const Page* rhs) {
                          if (lhs->score != rhs->score) {
                              return lhs->score > rhs->score;
                          }
                          if (lhs->latest->visited_at_ms != rhs->latest->visited_at_ms) {
                              return lhs->latest->visited_at_ms > rhs->latest->visited_at_ms;
                          }
                          return lhs->latest->url < rhs->latest->url;
                      });

    std::vector<HistoryResult> results;
    results.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const Page& page = *matched[index];
        results.push_back({.url = page.latest->url,
                           .title = page.latest->title,
                           .visited_at_ms = page.latest->visited_at_ms,
                           .visit_count = page.visit_count,
                           .score = page.score});
    }
    return results;
}

// Every logged visit, grouped by normalized host: the visit count is the site's score, and the
// page, title and time of the latest visit represent the site. Grouping happens before the limit,
// so one host with many pages cannot push other sites out of the list. Most visits first, then
// the most recent visit, then the URL.
std::vector<HistoryResult> MostVisited(const HistoryRecorder::WorkerState& state,
                                       std::size_t max_results) {
    std::unordered_map<std::string, HistoryResult> by_host;
    for (const HistoryRecorder::Visit& visit : state.visits) {
        const std::optional<std::string> host = WebUrlHost(visit.url);
        if (!host) {
            continue;
        }
        HistoryResult& result = by_host[*host];
        ++result.visit_count;
        if (result.url.empty() || visit.visited_at_ms >= result.visited_at_ms) {
            result.url = visit.url;
            result.title = visit.title;
            result.visited_at_ms = visit.visited_at_ms;
        }
    }

    std::vector<HistoryResult> results;
    results.reserve(by_host.size());
    for (auto& [host, result] : by_host) {
        result.score = static_cast<double>(result.visit_count);
        results.push_back(std::move(result));
    }
    std::sort(results.begin(), results.end(),
              [](const HistoryResult& lhs, const HistoryResult& rhs) {
                  if (lhs.visit_count != rhs.visit_count) {
                      return lhs.visit_count > rhs.visit_count;
                  }
                  if (lhs.visited_at_ms != rhs.visited_at_ms) {
                      return lhs.visited_at_ms > rhs.visited_at_ms;
                  }
                  return lhs.url < rhs.url;
              });
    if (results.size() > max_results) {
        results.resize(max_results);
    }
    return results;
}

std::pair<std::vector<HistoryResult>, bool> ListVisits(const HistoryRecorder::WorkerState& state,
                                                       std::string_view filter,
                                                       std::size_t max_results) {
    const std::string lowered = LowerAscii(filter);
    std::vector<std::string_view> words;
    for (std::string_view rest = lowered; !rest.empty();) {
        const std::size_t end = std::min(rest.find(' '), rest.size());
        if (end > 0) {
            words.push_back(rest.substr(0, end));
        }
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }

    std::vector<HistoryResult> results;
    const std::string* previous_url = nullptr;
    for (auto visit = state.visits.rbegin(); visit != state.visits.rend(); ++visit) {
        const bool repeat = previous_url != nullptr && *previous_url == visit->url;
        previous_url = &visit->url;
        if (repeat) {
            continue;
        }
        if (!words.empty()) {
            const std::string text = LowerAscii(visit->title + ' ' + visit->url);
            if (!std::all_of(words.begin(), words.end(), [&text](std::string_view word) {
                    return text.find(word) != std::string::npos;
                })) {
                continue;
            }
        }
        if (results.size() == max_results) {
            return {std::move(results), true};
        }
        results.push_back(
            {.url = visit->url, .title = visit->title, .visited_at_ms = visit->visited_at_ms});
    }
    return {std::move(results), false};
}

bool ForgetUrl(const HistoryRecorder::Options& options, HistoryRecorder::WorkerState& state,
               const std::string& url) {
    if (state.index == nullptr) {
        return false;
    }
    // A backup still on disk may hold the address, so forgetting is not done while one is there.
    std::filesystem::path backup = options.segment_path;
    backup += ".rebuild-backup";
    std::error_code error;
    const auto erased = std::erase_if(
        state.visits, [&url](const HistoryRecorder::Visit& visit) { return visit.url == url; });
    // The file may hold more than the visits, such as entries the limit has just pushed out, so
    // an address that is not among them is only gone once the file holds nothing else.
    if (erased == 0 && state.physical_documents == state.visits.size()) {
        return !std::filesystem::exists(backup, error) && !error;
    }
    // The index cannot delete one document, so it is written again without these. A rebuild
    // that fell back to the old segment holds more documents than there are visits.
    return RebuildIndex(options, state) && state.physical_documents == state.visits.size() &&
           !std::filesystem::exists(backup, error) && !error;
}

bool ClearHistory(const HistoryRecorder::Options& options, HistoryRecorder::WorkerState& state) {
    state.index.reset();
    state.visits.clear();
    state.physical_documents = 0;
    state.ingests_since_flush = 0;
    state.dirty = false;

    std::error_code error;
    const auto remove_artifact = [&error](const std::filesystem::path& path) {
        error.clear();
        std::filesystem::remove(path, error);
        return !error;
    };
    bool cleared = remove_artifact(options.segment_path);

    // Everything else kept under the same name goes too: an unfinished write or rebuild, a
    // backup, and the damaged files validation set aside instead of deleting.
    const std::string sibling_prefix = options.segment_path.filename().string() + ".";
    error.clear();
    std::filesystem::directory_iterator entries(options.segment_path.parent_path(), error);
    if (error) {
        cleared = false;
    } else {
        const std::filesystem::directory_iterator end;
        while (entries != end) {
            const std::filesystem::directory_entry& entry = *entries;
            const std::string filename = entry.path().filename().string();
            // The backup and its marker go together, below.
            if (filename.starts_with(sibling_prefix) &&
                entry.path() != Sibling(options.segment_path, kBackupSuffix) &&
                entry.path() != Sibling(options.segment_path, kMergedSuffix)) {
                cleared = remove_artifact(entry.path()) && cleared;
            }
            error.clear();
            entries.increment(error);
            if (error) {
                cleared = false;
                break;
            }
        }
    }
    state.backup_merged = !RetireBackup(options);
    cleared = !state.backup_merged && cleared;
    // Recording goes on whether or not everything could be removed. A saved file that stayed is
    // replaced by what is visited from now on.
    state.discard_saved = std::filesystem::exists(options.segment_path, error);
    state.rebuild_owed = state.discard_saved;
    const bool opened = OpenEmptyIndex(options, state);
    return cleared && opened;
}

}  // namespace

HistoryRecorder::HistoryRecorder(Options options) : options_(std::move(options)) {
    if (options_.max_entries == 0) {
        options_.max_entries = 1;
    }
    if (options_.flush_every_ingests == 0) {
        options_.flush_every_ingests = 1;
    }
    worker_ = std::thread([this] { Run(); });
}

HistoryRecorder::~HistoryRecorder() {
    BeginShutdown();
    if (worker_.joinable()) {
        worker_.join();
    }
}

std::string HistoryRecorder::NormalizeHistoryUrl(std::string_view url) {
    if ((!StartsWithAsciiCaseInsensitive(url, "http://") &&
         !StartsWithAsciiCaseInsensitive(url, "https://")) ||
        search::IsPrivacyRefusedUrl(url)) {
        return {};
    }
    const std::size_t fragment = url.find('#');
    return std::string(url.substr(0, fragment));
}

bool HistoryRecorder::RecordNavigation(std::string url, std::string title,
                                       std::uint64_t visited_at_ms, bool private_mode) {
    if (private_mode) {
        return false;
    }
    url = NormalizeHistoryUrl(url);
    if (url.empty()) {
        return false;
    }
    Visit visit{.url = std::move(url), .title = std::move(title), .visited_at_ms = visited_at_ms};
    return Enqueue([this, visit = std::move(visit)](WorkerState& state) mutable {
        if (state.index == nullptr || !IngestVisit(*state.index, visit, kVisitTag)) {
            return;
        }
        state.visits.push_back(visit);
        ++state.physical_documents;
        ++state.ingests_since_flush;
        state.dirty = true;
        bool rebuild = false;
        if (state.visits.size() > options_.max_entries) {
            state.visits.erase(
                state.visits.begin(),
                state.visits.end() - static_cast<std::ptrdiff_t>(options_.max_entries));
            // Queries answer from `visits`, so the dropped ones are gone at once. The file is
            // written anew only when a fiftieth of the limit has piled up in it.
            rebuild = state.physical_documents >
                      options_.max_entries + options_.max_entries / kExtraDocumentsShare;
        }
        if (rebuild) {
            static_cast<void>(RebuildIndex(options_, state));
        } else if (state.ingests_since_flush >= options_.flush_every_ingests) {
            static_cast<void>(FlushIfDirty(options_, state));
        }
    });
}

bool HistoryRecorder::UpdateTitle(std::string url, std::string title) {
    url = NormalizeHistoryUrl(url);
    if (url.empty()) {
        return false;
    }
    return Enqueue(
        [this, url = std::move(url), title = std::move(title)](WorkerState& state) mutable {
            for (auto it = state.visits.rbegin(); it != state.visits.rend(); ++it) {
                if (it->url != url) {
                    continue;
                }
                it->title = std::move(title);
                if (state.index != nullptr && IngestVisit(*state.index, *it, kTitleTag)) {
                    ++state.physical_documents;
                    ++state.ingests_since_flush;
                    state.dirty = true;
                    if (state.physical_documents > options_.max_entries * 2) {
                        static_cast<void>(RebuildIndex(options_, state));
                    } else if (state.ingests_since_flush >= options_.flush_every_ingests) {
                        static_cast<void>(FlushIfDirty(options_, state));
                    }
                }
                return;
            }
        });
}

void HistoryRecorder::QueryAsync(std::string query, std::uint64_t query_now_ms,
                                 std::size_t max_results, QueryCallback callback) {
    static_cast<void>(Enqueue([query = std::move(query), query_now_ms, max_results,
                               callback = std::move(callback)](WorkerState& state) mutable {
        std::vector<HistoryResult> results =
            QueryHistory(state, std::move(query), query_now_ms, max_results);
        if (callback) {
            callback(std::move(results));
        }
    }));
}

void HistoryRecorder::MostVisitedAsync(std::size_t max_results, QueryCallback callback) {
    static_cast<void>(
        Enqueue([max_results, callback = std::move(callback)](WorkerState& state) mutable {
            std::vector<HistoryResult> results = MostVisited(state, max_results);
            if (callback) {
                callback(std::move(results));
            }
        }));
}

void HistoryRecorder::ClearAsync(ClearCallback callback) {
    static_cast<void>(Enqueue([this, callback = std::move(callback)](WorkerState& state) mutable {
        const bool cleared = ClearHistory(options_, state);
        if (callback) {
            callback(cleared);
        }
    }));
}

void HistoryRecorder::ListAsync(std::string filter, std::size_t max_results,
                                ListCallback callback) {
    static_cast<void>(Enqueue([filter = std::move(filter), max_results,
                               callback = std::move(callback)](WorkerState& state) mutable {
        auto [results, more] = ListVisits(state, filter, max_results);
        if (callback) {
            callback(std::move(results), more);
        }
    }));
}

void HistoryRecorder::ForgetAsync(std::string url, ClearCallback callback) {
    static_cast<void>(Enqueue(
        [this, url = std::move(url), callback = std::move(callback)](WorkerState& state) mutable {
            const bool forgotten = ForgetUrl(options_, state, url);
            if (callback) {
                callback(forgotten);
            }
        }));
}

void HistoryRecorder::BeginShutdown() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_one();
}

bool HistoryRecorder::Enqueue(Task task) {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            return false;
        }
        tasks_.push_back(std::move(task));
    }
    wake_.notify_one();
    return true;
}

void HistoryRecorder::Run() {
    WorkerState state;
    Initialize(options_, state);
    auto next_flush = std::chrono::steady_clock::now() + options_.flush_interval;

    for (;;) {
        Task task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait_until(lock, next_flush, [this] { return stopping_ || !tasks_.empty(); });
            if (!tasks_.empty()) {
                task = std::move(tasks_.front());
                tasks_.pop_front();
            } else if (stopping_) {
                break;
            }
        }
        if (task) {
            task(state);
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= next_flush) {
            static_cast<void>(FlushIfDirty(options_, state));
            next_flush = now + options_.flush_interval;
        }
    }
    static_cast<void>(FlushIfDirty(options_, state));
}

void HistoryRecorder::WaitForIdleForTest() {
    auto completed = std::make_shared<std::promise<void>>();
    std::future<void> future = completed->get_future();
    if (Enqueue([completed](WorkerState&) { completed->set_value(); })) {
        future.wait();
    }
}

std::vector<HistoryResult> HistoryRecorder::QueryForTest(std::string query,
                                                         std::uint64_t query_now_ms,
                                                         std::size_t max_results) {
    auto completed = std::make_shared<std::promise<std::vector<HistoryResult>>>();
    std::future<std::vector<HistoryResult>> future = completed->get_future();
    QueryAsync(std::move(query), query_now_ms, max_results,
               [completed](std::vector<HistoryResult> results) mutable {
                   completed->set_value(std::move(results));
               });
    return future.get();
}

std::vector<HistoryResult> HistoryRecorder::MostVisitedForTest(std::size_t max_results) {
    auto completed = std::make_shared<std::promise<std::vector<HistoryResult>>>();
    std::future<std::vector<HistoryResult>> future = completed->get_future();
    MostVisitedAsync(max_results, [completed](std::vector<HistoryResult> results) mutable {
        completed->set_value(std::move(results));
    });
    return future.get();
}

std::size_t HistoryRecorder::EntryCountForTest() {
    auto completed = std::make_shared<std::promise<std::size_t>>();
    std::future<std::size_t> future = completed->get_future();
    if (!Enqueue([completed](WorkerState& state) { completed->set_value(state.visits.size()); })) {
        return 0;
    }
    return future.get();
}

}  // namespace island
