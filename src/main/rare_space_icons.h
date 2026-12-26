#ifndef ISLAND_RARE_SPACE_ICONS_H_
#define ISLAND_RARE_SPACE_ICONS_H_

#include <array>
#include <cstdint>
#include <string_view>

namespace island {

// Rare space icons: a new space gets one by chance. They are Island's own drawings
// (resources/island/icons/source/rare-*.svg) and are not offered by the icon picker, so a space
// keeps one until its icon is changed. The set and the chance live only here.
inline constexpr std::array<std::string_view, 6> kRareSpaceIconIds = {
    "rare-island",  "rare-lighthouse", "rare-whale",
    "rare-volcano", "rare-bottle",     "rare-octopus",
};

// One new space in this many gets a rare icon.
inline constexpr std::uint32_t kRareSpaceIconOneIn = 10;

// The icon a new space gets for one uniform random number: empty, or a rare id.
[[nodiscard]] constexpr std::string_view RareSpaceIconForRoll(std::uint32_t roll) noexcept {
    if (roll % kRareSpaceIconOneIn != 0) {
        return {};
    }
    return kRareSpaceIconIds[(roll / kRareSpaceIconOneIn) % kRareSpaceIconIds.size()];
}

}  // namespace island

#endif  // ISLAND_RARE_SPACE_ICONS_H_
