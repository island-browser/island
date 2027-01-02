#ifndef ISLAND_MAIN_TAB_NAME_H_
#define ISLAND_MAIN_TAB_NAME_H_

#include <cstddef>
#include <string>
#include <string_view>

namespace island {

// The longest name a person can give a tab, in code points.
inline constexpr std::size_t kMaxTabNameCodePoints = 80;

// The name as it is kept: control characters and line breaks become spaces, the ends are
// trimmed, and it is cut at kMaxTabNameCodePoints. Empty means the tab has no name of its own.
[[nodiscard]] inline std::string SanitizeTabName(std::string_view text) {
    std::string name;
    std::size_t code_points = 0;
    for (std::size_t index = 0; index < text.size(); ++index) {
        const auto byte = static_cast<unsigned char>(text[index]);
        if ((byte & 0xC0U) != 0x80U) {  // the first byte of a code point
            if (code_points == kMaxTabNameCodePoints) {
                break;
            }
            // U+2028 and U+2029 are line breaks too.
            const bool separator = text.substr(index, 3) == "\xE2\x80\xA8" ||
                                   text.substr(index, 3) == "\xE2\x80\xA9";
            if (byte <= 0x20U || byte == 0x7FU || separator) {
                index += separator ? 2U : 0U;
                if (!name.empty()) {
                    name.push_back(' ');
                    ++code_points;
                }
                continue;
            }
            ++code_points;
        }
        name.push_back(text[index]);
    }
    while (!name.empty() && name.back() == ' ') {
        name.pop_back();
    }
    return name;
}

}  // namespace island

#endif  // ISLAND_MAIN_TAB_NAME_H_
