#include "command_palette.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <utility>

#include "space_icon.h"

namespace island {
namespace {

constexpr std::array<PaletteKindStyle, 7> kPaletteKindStyles = {{
    {PaletteEntryKind::kTab, "Tabs", "Tab", "TAB", PaletteRowIcon::kGlobe},
    {PaletteEntryKind::kSpace, "Spaces", "Space", "SPACE", PaletteRowIcon::kSpaces},
    {PaletteEntryKind::kUrl, "Go to", "Go to", "GO TO", PaletteRowIcon::kGlobe},
    {PaletteEntryKind::kBookmark, "Bookmarks", "Bookmark", "BOOKMARK", PaletteRowIcon::kBookmark},
    {PaletteEntryKind::kHistory, "History", "History", "HISTORY", PaletteRowIcon::kHistory},
    {PaletteEntryKind::kCommand, "Commands", "Command", "COMMAND", PaletteRowIcon::kCommand},
    {PaletteEntryKind::kReport, "Reports", "Report", "REPORT", PaletteRowIcon::kReport},
}};

// ASCII-only case folding so ranking is deterministic regardless of locale.
std::string FoldAscii(std::string_view text) {
    std::string folded;
    folded.reserve(text.size());
    for (const char character : text) {
        folded.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
    }
    return folded;
}

std::string_view TrimAsciiWhitespace(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

// A word boundary is any position whose preceding character is not ASCII
// alphanumeric, so spaces and URL punctuation ('/', '.', ':', '-', '_', '?',
// '#', '&', '=') all start words in titles and URLs.
bool PrecededByWordBoundary(const std::string& folded_candidate, std::size_t position) {
    if (position == 0) {
        // Position 0 is a prefix match, which outranks word-boundary matches.
        return false;
    }
    return std::isalnum(static_cast<unsigned char>(folded_candidate[position - 1])) == 0;
}

bool IsSubsequence(const std::string& folded_candidate, const std::string& folded_query) {
    std::size_t cursor = 0;
    for (const char character : folded_query) {
        const std::size_t found = folded_candidate.find(character, cursor);
        if (found == std::string::npos) {
            return false;
        }
        cursor = found + 1;
    }
    return true;
}

PaletteMatchRank RankTabEntry(const PaletteTabEntry& tab, std::string_view query) {
    // The better of the title and URL classifications; the enum's underlying
    // order is exactly the quality order.
    PaletteMatchRank rank =
        std::min(ClassifyPaletteMatch(tab.title, query), ClassifyPaletteMatch(tab.url, query));
    if (!tab.page_title.empty()) {
        rank = std::min(rank, ClassifyPaletteMatch(tab.page_title, query));
    }
    return rank;
}

PaletteMatchRank RankBookmarkEntry(const PaletteBookmarkEntry& bookmark, std::string_view query) {
    // Same better-of-title-and-URL rule as tabs; an untitled bookmark ranks by
    // its URL alone.
    return std::min(ClassifyPaletteMatch(bookmark.title, query),
                    ClassifyPaletteMatch(bookmark.url, query));
}

PaletteMatchRank RankReportEntry(const PaletteReportEntry& report, std::string_view query) {
    return std::min(ClassifyPaletteMatch(report.title, query),
                    ClassifyPaletteMatch(report.question, query));
}

}  // namespace

std::span<const PaletteKindStyle> PaletteKindStyles() noexcept { return kPaletteKindStyles; }

const PaletteKindStyle& PaletteKindStyleFor(PaletteEntryKind kind) noexcept {
    for (const PaletteKindStyle& style : kPaletteKindStyles) {
        if (style.kind == kind) {
            return style;
        }
    }
    return kPaletteKindStyles.front();
}

std::string PaletteKindLabel(const PaletteEntry& entry, bool sentence_case) {
    if (entry.kind == PaletteEntryKind::kReport && entry.report.kind == "collection") {
        return sentence_case ? "Table" : "TABLE";
    }
    // A bookmark command reads as a bookmark row, so it is labelled like one.
    const PaletteEntryKind kind =
        entry.kind == PaletteEntryKind::kCommand && entry.command.bookmark_group
            ? PaletteEntryKind::kBookmark
            : entry.kind;
    const PaletteKindStyle& style = PaletteKindStyleFor(kind);
    return std::string(sentence_case ? style.sentence_label : style.legacy_label);
}

std::string_view PaletteGroupHeader(const PaletteEntry& entry) noexcept {
    if (entry.kind == PaletteEntryKind::kCommand && !entry.command.group_title.empty()) {
        return entry.command.group_title;
    }
    if (entry.kind == PaletteEntryKind::kCommand && entry.command.bookmark_group) {
        return PaletteKindStyleFor(PaletteEntryKind::kBookmark).group_header;
    }
    return PaletteKindStyleFor(entry.kind).group_header;
}

PaletteMatchRank ClassifyPaletteMatch(std::string_view candidate, std::string_view query) {
    const std::string_view trimmed_query = TrimAsciiWhitespace(query);
    if (trimmed_query.empty()) {
        // Callers list everything in canonical order for an empty query rather
        // than routing it through the ranker.
        return PaletteMatchRank::kNone;
    }

    const std::string folded_candidate = FoldAscii(candidate);
    const std::string folded_query = FoldAscii(trimmed_query);

    if (folded_candidate == folded_query) {
        return PaletteMatchRank::kExact;
    }
    if (folded_candidate.starts_with(folded_query)) {
        return PaletteMatchRank::kPrefix;
    }
    for (std::size_t at = folded_candidate.find(folded_query); at != std::string::npos;
         at = folded_candidate.find(folded_query, at + 1)) {
        if (PrecededByWordBoundary(folded_candidate, at)) {
            return PaletteMatchRank::kWordBoundary;
        }
    }
    if (IsSubsequence(folded_candidate, folded_query)) {
        return PaletteMatchRank::kSubsequence;
    }
    return PaletteMatchRank::kNone;
}

std::vector<PaletteCommandEntry> SpaceIconPaletteCommands() {
    std::vector<PaletteCommandEntry> commands;
    commands.reserve(kSpaceIconChoices.size() + 1U);
    commands.push_back({.id = std::string(kSpaceIconCommandPrefix) + "none", .title = "None"});
    for (const SpaceIconChoice& choice : kSpaceIconChoices) {
        commands.push_back({.id = std::string(kSpaceIconCommandPrefix) + std::string(choice.id),
                            .title = std::string(choice.label)});
    }
    return commands;
}

std::optional<std::string> ParseSpaceIconCommandId(std::string_view command_id) {
    if (command_id.substr(0, kSpaceIconCommandPrefix.size()) != kSpaceIconCommandPrefix) {
        return std::nullopt;
    }
    const std::string_view icon = command_id.substr(kSpaceIconCommandPrefix.size());
    if (icon == "none") {
        return std::string();
    }
    if (!IsKnownSpaceIconId(icon)) {
        return std::nullopt;
    }
    return std::string(icon);
}

std::vector<PaletteEntry> ComposePaletteResults(std::string_view query,
                                                const std::vector<PaletteTabEntry>& tabs,
                                                const std::vector<PaletteSpaceEntry>& spaces) {
    return ComposePaletteResults(query, tabs, spaces, {});
}

std::vector<PaletteEntry> ComposePaletteResults(
    std::string_view query, const std::vector<PaletteTabEntry>& tabs,
    const std::vector<PaletteSpaceEntry>& spaces,
    const std::vector<PaletteBookmarkEntry>& bookmarks) {
    return ComposePaletteResults(query, tabs, spaces, bookmarks, {});
}

std::vector<PaletteEntry> ComposePaletteResults(std::string_view query,
                                                const std::vector<PaletteTabEntry>& tabs,
                                                const std::vector<PaletteSpaceEntry>& spaces,
                                                const std::vector<PaletteBookmarkEntry>& bookmarks,
                                                const std::vector<PaletteHistoryEntry>& history) {
    return ComposePaletteResults(query, tabs, spaces, bookmarks, history, {}, {});
}

std::vector<PaletteEntry> ComposePaletteResults(std::string_view query,
                                                const std::vector<PaletteTabEntry>& tabs,
                                                const std::vector<PaletteSpaceEntry>& spaces,
                                                const std::vector<PaletteBookmarkEntry>& bookmarks,
                                                const std::vector<PaletteHistoryEntry>& history,
                                                const std::vector<PaletteCommandEntry>& commands) {
    return ComposePaletteResults(query, tabs, spaces, bookmarks, history, commands, {});
}

std::vector<PaletteEntry> ComposePaletteResults(std::string_view query,
                                                const std::vector<PaletteTabEntry>& tabs,
                                                const std::vector<PaletteSpaceEntry>& spaces,
                                                const std::vector<PaletteBookmarkEntry>& bookmarks,
                                                const std::vector<PaletteHistoryEntry>& history,
                                                const std::vector<PaletteCommandEntry>& commands,
                                                const std::vector<PaletteReportEntry>& reports) {
    std::vector<PaletteEntry> canonical;
    canonical.reserve(tabs.size() + spaces.size() + commands.size() + bookmarks.size() +
                      reports.size() + history.size() + 1U);
    for (const PaletteTabEntry& tab : tabs) {
        canonical.push_back({.kind = PaletteEntryKind::kTab, .tab = tab});
    }
    for (const PaletteSpaceEntry& space : spaces) {
        canonical.push_back({.kind = PaletteEntryKind::kSpace, .space = space});
    }
    // General commands first, then the Bookmarks group: its commands, then the bookmark rows.
    for (const PaletteCommandEntry& command : commands) {
        if (!command.bookmark_group) {
            canonical.push_back({.kind = PaletteEntryKind::kCommand, .command = command});
        }
    }
    for (const PaletteCommandEntry& command : commands) {
        if (command.bookmark_group) {
            canonical.push_back({.kind = PaletteEntryKind::kCommand, .command = command});
        }
    }
    for (const PaletteBookmarkEntry& bookmark : bookmarks) {
        canonical.push_back({.kind = PaletteEntryKind::kBookmark, .bookmark = bookmark});
    }
    for (const PaletteReportEntry& report : reports) {
        canonical.push_back({.kind = PaletteEntryKind::kReport, .report = report});
    }

    if (TrimAsciiWhitespace(query).empty()) {
        // Canonical order: every tab, then every space, and no URL row — there
        // is nothing typed to go to.
        return canonical;
    }

    struct ScoredEntry {
        PaletteEntry entry;
        std::size_t input_index;
        PaletteMatchRank rank;
    };
    std::vector<PaletteEntry> results;
    results.reserve(canonical.size() + history.size() + 1U);
    const auto append_section = [&](PaletteEntryKind kind, bool bookmark_commands = false) {
        std::vector<ScoredEntry> scored;
        for (std::size_t index = 0; index < canonical.size(); ++index) {
            const PaletteEntry& entry = canonical[index];
            if (entry.kind != kind) {
                continue;
            }
            if (kind == PaletteEntryKind::kCommand &&
                entry.command.bookmark_group != bookmark_commands) {
                continue;
            }
            PaletteMatchRank rank = PaletteMatchRank::kNone;
            if (kind == PaletteEntryKind::kTab) {
                rank = RankTabEntry(entry.tab, query);
            } else if (kind == PaletteEntryKind::kBookmark) {
                rank = RankBookmarkEntry(entry.bookmark, query);
            } else if (kind == PaletteEntryKind::kSpace) {
                rank = ClassifyPaletteMatch(entry.space.name, query);
            } else if (kind == PaletteEntryKind::kCommand) {
                rank = ClassifyPaletteMatch(entry.command.title, query);
            } else if (kind == PaletteEntryKind::kReport) {
                rank = RankReportEntry(entry.report, query);
            }
            if (rank != PaletteMatchRank::kNone) {
                scored.push_back({.entry = entry, .input_index = index, .rank = rank});
            }
        }
        std::stable_sort(scored.begin(), scored.end(),
                         [](const ScoredEntry& lhs, const ScoredEntry& rhs) {
                             if (lhs.rank != rhs.rank) {
                                 return lhs.rank < rhs.rank;
                             }
                             return lhs.input_index < rhs.input_index;
                         });
        for (ScoredEntry& scored_entry : scored) {
            results.push_back(std::move(scored_entry.entry));
        }
    };
    append_section(PaletteEntryKind::kTab);
    append_section(PaletteEntryKind::kSpace);
    append_section(PaletteEntryKind::kCommand);
    // The Bookmarks group: its commands, then the bookmark rows under the same header.
    append_section(PaletteEntryKind::kCommand, /*bookmark_commands=*/true);
    append_section(PaletteEntryKind::kBookmark);
    append_section(PaletteEntryKind::kReport);
    for (const PaletteHistoryEntry& item : history) {
        results.push_back({.kind = PaletteEntryKind::kHistory, .history = item});
    }
    // The URL affordance is offered for every non-empty query and always last;
    // validity is enforced by the validator at Submit, not by hiding the row.
    results.push_back({.kind = PaletteEntryKind::kUrl, .url_query = std::string(query)});
    return results;
}

CommandPaletteModel::CommandPaletteModel(PaletteUrlValidator validator)
    : validator_(std::move(validator)) {}

void CommandPaletteModel::Open() {
    visible_ = true;
    query_.clear();
    highlighted_index_ = 0;
    last_rejection_.reset();
}

bool CommandPaletteModel::Close() {
    const bool was_visible = visible_;
    visible_ = false;
    // Cancel purity: a surfaced rejection is dropped with the draft, and no
    // selection is ever produced by closing.
    last_rejection_.reset();
    return was_visible;
}

void CommandPaletteModel::SetTabs(std::vector<PaletteTabEntry> tabs) {
    tabs_ = std::move(tabs);
    highlighted_index_ = 0;
}

void CommandPaletteModel::SetSpaces(std::vector<PaletteSpaceEntry> spaces) {
    spaces_ = std::move(spaces);
    highlighted_index_ = 0;
}

void CommandPaletteModel::SetQuery(std::string query) {
    if (query == query_) {
        // The same draft (the query field echoes it on Return) keeps the highlight the user
        // moved with the arrow keys and any rejection the last submit surfaced.
        return;
    }
    query_ = std::move(query);
    highlighted_index_ = 0;
    last_rejection_.reset();
}

void CommandPaletteModel::MoveHighlight(int delta) {
    const auto count = static_cast<int>(Results().size());
    if (count == 0) {
        return;
    }
    const int current = static_cast<int>(highlighted_index_);
    int next = (current + delta) % count;
    if (next < 0) {
        next += count;
    }
    highlighted_index_ = static_cast<std::size_t>(next);
}

void CommandPaletteModel::SetHighlightedIndex(std::size_t index) {
    if (index < Results().size()) {
        highlighted_index_ = index;
    }
}

void CommandPaletteModel::SetBookmarks(std::vector<PaletteBookmarkEntry> bookmarks) {
    bookmarks_ = std::move(bookmarks);
    highlighted_index_ = 0;
}

void CommandPaletteModel::SetHistory(std::vector<PaletteHistoryEntry> history) {
    history_ = std::move(history);
    highlighted_index_ = 0;
}

void CommandPaletteModel::SetCommands(std::vector<PaletteCommandEntry> commands) {
    commands_ = std::move(commands);
    highlighted_index_ = 0;
}

void CommandPaletteModel::SetReports(std::vector<PaletteReportEntry> reports) {
    reports_ = std::move(reports);
    highlighted_index_ = 0;
}

std::vector<PaletteEntry> CommandPaletteModel::Results() const {
    return ComposePaletteResults(query_, tabs_, spaces_, bookmarks_, history_, commands_, reports_);
}

std::optional<PaletteSelection> CommandPaletteModel::Submit() {
    if (!visible_) {
        // A hidden or cancelled palette produces no action, ever.
        return std::nullopt;
    }
    const std::vector<PaletteEntry> results = Results();
    if (results.empty() || highlighted_index_ >= results.size()) {
        return std::nullopt;
    }

    const PaletteEntry entry = results[highlighted_index_];
    PaletteSelection selection;
    selection.kind = entry.kind;
    if (entry.kind == PaletteEntryKind::kUrl) {
        if (!validator_) {
            // No validator bound: the model never validates URLs itself, so a
            // kUrl row cannot be submitted.
            return std::nullopt;
        }
        selection.address = validator_(entry.url_query);
        if (!selection.address.is_valid()) {
            // Surface the rejection, keep the palette open, and consume
            // nothing — the draft stays editable, like the address bar's
            // kInvalid mode.
            last_rejection_ = selection.address.error;
            return std::nullopt;
        }
    } else if (entry.kind == PaletteEntryKind::kTab) {
        selection.tab = entry.tab;
    } else if (entry.kind == PaletteEntryKind::kBookmark) {
        selection.bookmark = entry.bookmark;
    } else if (entry.kind == PaletteEntryKind::kHistory) {
        selection.history = entry.history;
    } else if (entry.kind == PaletteEntryKind::kCommand) {
        selection.command = entry.command;
    } else if (entry.kind == PaletteEntryKind::kReport) {
        selection.report = entry.report;
    } else {
        selection.space = entry.space;
    }

    // Exactly-once: closing on acceptance means a repeat Submit() finds the
    // palette hidden and returns no action, mirroring AddressBarModel::Submit.
    visible_ = false;
    last_rejection_.reset();
    return selection;
}

}  // namespace island
