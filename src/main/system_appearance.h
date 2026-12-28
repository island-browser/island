#ifndef ISLAND_MAIN_SYSTEM_APPEARANCE_H_
#define ISLAND_MAIN_SYSTEM_APPEARANCE_H_

namespace island {

// True when the operating system is set to dark, whatever theme Island itself is set to. A Linux
// desktop that does not answer counts as light.
[[nodiscard]] bool SystemPrefersDark();

}  // namespace island

#endif  // ISLAND_MAIN_SYSTEM_APPEARANCE_H_
