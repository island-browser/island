#ifndef ISLAND_MAIN_UNSAVED_PROBE_H_
#define ISLAND_MAIN_UNSAVED_PROBE_H_

// CEF-free part of asking a page whether closing it would lose something. The page is asked
// without being closed: CEF can only find out by closing it, which cannot be undone for the
// tabs that already agreed when another one says no.

#include <string_view>

#include "json_util.h"

namespace island {

// The DevTools Runtime.evaluate parameters: dispatches a beforeunload event in the page and
// returns whether a handler objected. Like Chromium, a page the person has not touched cannot.
[[nodiscard]] json::Value UnsavedProbeParams();

// Whether the Runtime.evaluate result says the page objected. Anything unexpected says no: a
// broken page must not keep itself open.
[[nodiscard]] bool SaysUnsaved(const json::Value& result);

}  // namespace island

#endif  // ISLAND_MAIN_UNSAVED_PROBE_H_
