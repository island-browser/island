#ifndef ISLAND_CLEAN_LINK_H_
#define ISLAND_CLEAN_LINK_H_

#include <string>
#include <string_view>

namespace island {

// Offsets from MENU_ID_USER_FIRST of the two "clean link" page context items. They sit
// beside the peek (0), agent (1-3) and routing (4) items.
inline constexpr int kCopyCleanLinkMenuOffset = 5;
inline constexpr int kCopyCleanPageMenuOffset = 6;

// Removes the tracking parameters that link-sharing sites add (utm_*, fbclid,
// gclid, dclid, msclkid, yclid, mc_eid, igshid). Every other query parameter
// keeps its text and its order, and the fragment after '#' is kept as it is.
// A query left empty loses its '?'. Input without a tracking parameter comes
// back unchanged.
[[nodiscard]] std::string CleanTrackingParameters(std::string_view url);

}  // namespace island

#endif  // ISLAND_CLEAN_LINK_H_
