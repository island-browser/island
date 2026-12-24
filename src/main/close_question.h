#ifndef ISLAND_MAIN_CLOSE_QUESTION_H_
#define ISLAND_MAIN_CLOSE_QUESTION_H_

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "tab.h"

namespace island {

// What the person asked to do that could lose work.
enum class CloseKind { kTab, kQuit, kRestart, kDeleteSpace, kSignOut };

struct CloseQuestion {
    CloseKind kind = CloseKind::kQuit;
    // The tab or space, so that asking again about the same thing confirms.
    std::uint64_t target = 0;
    // Pages that are asked about unsaved changes.
    std::vector<TabId> tabs;
    // Only this space's downloads stop; no value means all of them do.
    std::optional<std::uint64_t> space;
    // Does what was asked, once agreed.
    std::function<void()> proceed;
};

}  // namespace island

#endif  // ISLAND_MAIN_CLOSE_QUESTION_H_
