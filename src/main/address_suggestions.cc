#include "address_suggestions.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <utility>

#include "command_palette.h"
#include "history_recorder.h"

namespace island {
namespace {

bool StartsWithFolded(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), text.begin(), [](char expected, char actual) {
               return std::tolower(static_cast<unsigned char>(actual)) == expected;
           });
}

std::vector<std::string_view> Words(std::string_view query) {
    std::vector<std::string_view> words;
    std::size_t start = 0;
    while (start < query.size()) {
        const std::size_t end = std::min(query.find_first_of(" \t\r\n", start), query.size());
        if (end > start) {
            words.push_back(query.substr(start, end - start));
        }
        start = end + 1;
    }
    return words;
}

// One address per page: scheme and host compare case-blind, fragments and one trailing slash
// do not make a different page.
std::string AddressKey(std::string_view url) {
    std::string key(url.substr(0, url.find('#')));
    const std::size_t scheme_end = key.find("://");
    const std::size_t host_end =
        scheme_end == std::string::npos ? 0 : std::min(key.find('/', scheme_end + 3), key.size());
    std::transform(key.begin(), key.begin() + static_cast<std::ptrdiff_t>(host_end), key.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (key.ends_with('/')) {
        key.pop_back();
    }
    return key;
}

// 0: the address or title starts with the word. 1: a word inside one of them does. nullopt:
// neither.
std::optional<int> WordQuality(const AddressSuggestion& candidate, const std::string& display_url,
                               std::string_view word) {
    PaletteMatchRank best = std::min(ClassifyPaletteMatch(display_url, word),
                                     ClassifyPaletteMatch(candidate.title, word));
    // A typed scheme or "www." is not in the display address.
    best = std::min(best, ClassifyPaletteMatch(candidate.url, word));
    switch (best) {
        case PaletteMatchRank::kExact:
        case PaletteMatchRank::kPrefix:
            return 0;
        case PaletteMatchRank::kWordBoundary:
            return 1;
        case PaletteMatchRank::kSubsequence:
        case PaletteMatchRank::kNone:
            break;
    }
    return std::nullopt;
}

}  // namespace

std::string SuggestionDisplayUrl(std::string_view url) {
    for (const std::string_view scheme : {"https://", "http://"}) {
        if (StartsWithFolded(url, scheme)) {
            url.remove_prefix(scheme.size());
            break;
        }
    }
    if (StartsWithFolded(url, "www.")) {
        url.remove_prefix(4);
    }
    if (url.ends_with('/') && url.find('/') == url.size() - 1) {
        url.remove_suffix(1);
    }
    return std::string(url);
}

std::vector<AddressSuggestion> RankAddressSuggestions(std::string_view query,
                                                      std::span<const AddressSuggestion> candidates,
                                                      std::size_t limit) {
    const std::vector<std::string_view> words = Words(query);
    if (words.empty() || limit == 0) {
        return {};
    }

    struct Scored {
        const AddressSuggestion* candidate;
        std::size_t order;
        int quality;
    };
    const auto better = [](const Scored& lhs, const Scored& rhs) {
        if (lhs.quality != rhs.quality) {
            return lhs.quality < rhs.quality;
        }
        if (lhs.candidate->kind != rhs.candidate->kind) {
            return lhs.candidate->kind < rhs.candidate->kind;
        }
        return lhs.order < rhs.order;
    };

    // A page is offered once, as its most preferred kind, whichever of its copies matched.
    std::unordered_map<std::string, Scored> by_address;
    for (std::size_t order = 0; order < candidates.size(); ++order) {
        const AddressSuggestion& candidate = candidates[order];
        if (!WebUrlHost(candidate.url)) {
            continue;
        }
        const std::string display_url = SuggestionDisplayUrl(candidate.url);
        std::optional<int> quality = 0;
        for (const std::string_view word : words) {
            const std::optional<int> one = WordQuality(candidate, display_url, word);
            if (!one) {
                quality = std::nullopt;
                break;
            }
            quality = std::max(*quality, *one);
        }
        if (!quality) {
            continue;
        }
        const Scored scored{&candidate, order, *quality};
        const auto [found, inserted] = by_address.try_emplace(AddressKey(candidate.url), scored);
        if (inserted) {
            continue;
        }
        Scored& kept = found->second;
        const int best_quality = std::min(kept.quality, scored.quality);
        if (candidate.kind < kept.candidate->kind) {
            kept = scored;
        }
        kept.quality = best_quality;
    }

    std::vector<Scored> ranked;
    ranked.reserve(by_address.size());
    for (const auto& [address, scored] : by_address) {
        ranked.push_back(scored);
    }
    std::sort(ranked.begin(), ranked.end(), better);

    std::vector<AddressSuggestion> rows;
    for (std::size_t index = 0; index < ranked.size() && index < limit; ++index) {
        rows.push_back(*ranked[index].candidate);
    }
    return rows;
}

void AddressSuggestionList::SetRows(std::vector<AddressSuggestion> rows) {
    std::optional<std::size_t> highlighted;
    if (const AddressSuggestion* previous = highlighted_row()) {
        for (std::size_t index = 0; index < rows.size(); ++index) {
            if (rows[index].url == previous->url) {
                highlighted = index;
                break;
            }
        }
    }
    rows_ = std::move(rows);
    highlighted_ = highlighted;
}

void AddressSuggestionList::Clear() noexcept {
    rows_.clear();
    highlighted_.reset();
}

void AddressSuggestionList::Move(int delta) noexcept {
    if (rows_.empty()) {
        return;
    }
    // Position 0 is "nothing highlighted", position n is row n - 1.
    const int positions = static_cast<int>(rows_.size()) + 1;
    const int current = highlighted_ ? static_cast<int>(*highlighted_) + 1 : 0;
    const int next = ((current + delta) % positions + positions) % positions;
    if (next == 0) {
        highlighted_.reset();
    } else {
        highlighted_ = static_cast<std::size_t>(next - 1);
    }
}

void AddressSuggestionList::Highlight(std::size_t index) noexcept {
    if (index < rows_.size()) {
        highlighted_ = index;
    }
}

const AddressSuggestion* AddressSuggestionList::highlighted_row() const noexcept {
    return highlighted_ && *highlighted_ < rows_.size() ? &rows_[*highlighted_] : nullptr;
}

DipRect SuggestionCardBounds(const DipRect& anchor, int window_width,
                             std::size_t row_count) noexcept {
    const int width = std::max(0, std::min(std::max(anchor.width, kSuggestionMinWidthDip),
                                           window_width - 2 * kSuggestionGapDip));
    // Centred on the field, then pushed back inside the window.
    const int centred = anchor.x + (anchor.width - width) / 2;
    const int x =
        std::max(kSuggestionGapDip, std::min(centred, window_width - width - kSuggestionGapDip));
    return {.x = x,
            .y = anchor.y + anchor.height + kSuggestionGapDip,
            .width = width,
            .height =
                static_cast<int>(row_count) * kSuggestionRowHeightDip + 2 * kSuggestionPaddingDip};
}

bool SuggestionCardContains(const DipRect& card, int x, int y) noexcept {
    return x >= card.x && x < card.x + card.width && y >= card.y && y < card.y + card.height;
}

std::optional<std::size_t> SuggestionRowAt(const DipRect& card, std::size_t row_count, int x,
                                           int y) noexcept {
    const int offset = y - card.y - kSuggestionPaddingDip;
    if (!SuggestionCardContains(card, x, y) || offset < 0) {
        return std::nullopt;
    }
    const auto row = static_cast<std::size_t>(offset / kSuggestionRowHeightDip);
    if (row >= row_count) {
        return std::nullopt;
    }
    return row;
}

std::string ClipSuggestionText(std::string_view text, std::size_t max_code_points) {
    std::size_t count = 0;
    std::size_t cut = text.size();
    for (std::size_t index = 0; index < text.size(); ++index) {
        // Continuation bytes belong to the code point before them.
        if ((static_cast<unsigned char>(text[index]) & 0xC0U) == 0x80U) {
            continue;
        }
        if (count + 1 == max_code_points) {
            cut = index;
        }
        if (++count > max_code_points) {
            return std::string(text.substr(0, cut)) + "…";
        }
    }
    return std::string(text);
}

}  // namespace island
