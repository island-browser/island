#ifndef ISLAND_ADDRESS_SUGGESTIONS_H_
#define ISLAND_ADDRESS_SUGGESTIONS_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "chrome_snapshot.h"
#include "tab_id.h"

// The CEF-free half of the address field's suggestions: what is listed, in what order, which row
// is highlighted and where the card sits. Everything comes from data already on the device.

namespace island {

// The enumerator order is the preference order between two candidates that match equally well,
// and decides which one is kept when they share an address.
enum class SuggestionKind : std::uint8_t {
    kTab,
    kFavorite,
    kBookmark,
    kHistory,
};

struct AddressSuggestion {
    SuggestionKind kind = SuggestionKind::kHistory;
    std::string title;
    std::string url;
    // Set for kTab only.
    TabId tab;

    bool operator==(const AddressSuggestion&) const = default;
};

inline constexpr std::size_t kAddressSuggestionLimit = 6;

// The address as a row shows it and as typing is matched against it: no http(s) scheme, no
// leading "www.", no lone trailing slash.
[[nodiscard]] std::string SuggestionDisplayUrl(std::string_view url);

// The candidates matching `query`, best first, one per address, at most `limit`. A candidate
// matches when every word of the query starts its address or title, or starts a word inside
// them; scattered letters do not match. Matches at the very start come first, then the kind,
// then the input order. Only http(s) pages without credentials are listed.
[[nodiscard]] std::vector<AddressSuggestion> RankAddressSuggestions(
    std::string_view query, std::span<const AddressSuggestion> candidates,
    std::size_t limit = kAddressSuggestionLimit);

// The rows on screen and the highlighted one. No row is highlighted until an arrow key picks
// one, so Return keeps opening what was typed.
class AddressSuggestionList {
  public:
    // Replaces the rows. The highlight stays on the same address when it is still listed.
    void SetRows(std::vector<AddressSuggestion> rows);
    void Clear() noexcept;
    void ClearHighlight() noexcept { highlighted_.reset(); }
    // Moves by `delta` through the rows and the "nothing highlighted" position between the last
    // and the first.
    void Move(int delta) noexcept;
    void Highlight(std::size_t index) noexcept;

    [[nodiscard]] const std::vector<AddressSuggestion>& rows() const noexcept { return rows_; }
    [[nodiscard]] std::optional<std::size_t> highlighted() const noexcept { return highlighted_; }
    [[nodiscard]] const AddressSuggestion* highlighted_row() const noexcept;

  private:
    std::vector<AddressSuggestion> rows_;
    std::optional<std::size_t> highlighted_;
};

inline constexpr int kSuggestionRowHeightDip = 32;
inline constexpr int kSuggestionPaddingDip = 4;
inline constexpr int kSuggestionMinWidthDip = 440;
inline constexpr int kSuggestionGapDip = 4;

// The card for `row_count` rows under the address field (`anchor`, window DIP): at least
// kSuggestionMinWidthDip wide where the window allows it, and kept inside the window.
[[nodiscard]] DipRect SuggestionCardBounds(const DipRect& anchor, int window_width,
                                           std::size_t row_count) noexcept;

// Whether the window point is on the card, and the row under it (none on the padding).
[[nodiscard]] bool SuggestionCardContains(const DipRect& card, int x, int y) noexcept;
[[nodiscard]] std::optional<std::size_t> SuggestionRowAt(const DipRect& card, std::size_t row_count,
                                                         int x, int y) noexcept;

// `text` cut to at most `max_code_points` UTF-8 code points, with an ellipsis when cut.
[[nodiscard]] std::string ClipSuggestionText(std::string_view text, std::size_t max_code_points);

}  // namespace island

#endif  // ISLAND_ADDRESS_SUGGESTIONS_H_
