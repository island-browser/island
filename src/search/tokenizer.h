#ifndef ISLAND_SEARCH_TOKENIZER_H_
#define ISLAND_SEARCH_TOKENIZER_H_

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace island {
namespace search {

// Maximum number of bytes a single token may hold. Longer tokens are truncated
// to this bound rather than dropped.
inline constexpr std::size_t kMaxTokenLength = 128;

// Lowercases the UTF-8 character at text[position] into `out` and returns how many bytes it takes,
// which lowercasing never changes. Covers Latin, Greek, Cyrillic and Armenian letters, one letter
// to one letter, with no locale. The Russian yo also folds to ye, so the two match each other.
// Other characters and malformed bytes are copied as they are. `position` must be inside `text`.
// Allocates nothing.
std::size_t FoldCharacter(std::string_view text, std::size_t position,
                          std::array<char, 3>& out) noexcept;

// `text` with every character folded as above; the same length in bytes.
std::string FoldCase(std::string_view text);

// Deterministic, Unicode-aware-enough tokenizer for url + title text.
//
//   * Letters are lowercased as FoldCharacter does; other bytes (valid UTF-8 or
//     not) pass through unchanged.
//   * ASCII alphanumerics and any non-ASCII byte are token characters.
//   * Every other ASCII byte (whitespace and punctuation) is a delimiter.
//   * Runs of delimiters collapse to a single break; empty tokens are dropped.
//   * Tokens are truncated to kMaxTokenLength.
//   * Malformed UTF-8 never throws; bytes are handled as opaque values.
//
// Never throws. Allocates once per returned token.
std::vector<std::string> Tokenize(std::string_view input);

// Lowercases a single token as FoldCharacter does and truncates it to
// kMaxTokenLength. Never throws.
std::string NormalizeToken(std::string_view token);

}  // namespace search
}  // namespace island

#endif  // ISLAND_SEARCH_TOKENIZER_H_
