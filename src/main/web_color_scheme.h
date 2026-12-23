#ifndef ISLAND_MAIN_WEB_COLOR_SCHEME_H_
#define ISLAND_MAIN_WEB_COLOR_SCHEME_H_

#include "include/cef_request_context.h"

namespace island {

// Gives the pages of the global request context, which the agent panel and Island's other local
// pages use, the same color scheme as the tabs. A global context left on the system scheme takes
// the tab pages and the window's text colors back to it as soon as one of those pages opens.
void ApplyGlobalWebColorScheme(cef_color_variant_t scheme);

}  // namespace island

#endif  // ISLAND_MAIN_WEB_COLOR_SCHEME_H_
