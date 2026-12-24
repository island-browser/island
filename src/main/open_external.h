#ifndef ISLAND_MAIN_OPEN_EXTERNAL_H_
#define ISLAND_MAIN_OPEN_EXTERNAL_H_

#include <string>

namespace island {

// Hands |url| to the program the system uses for it. Call only for a link that passed
// IsExternalAppLink and that the person just agreed to open.
void OpenInOtherApp(const std::string& url);

}  // namespace island

#endif  // ISLAND_MAIN_OPEN_EXTERNAL_H_
