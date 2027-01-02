#ifndef ISLAND_BROWSER_COMMAND_H_
#define ISLAND_BROWSER_COMMAND_H_

#include <cstdint>

namespace island {

// Window-level browser commands. The Phase 1/2 navigation values (kBack,
// kForward, kReload) are never renumbered; Phase 3 tab/space commands append
// after them. Commands that need an argument (direct-index tab switch, space
// switch/rename/reorder) are explicit BrowserWindow methods instead so
// dispatch stays unit-testable without a CEF runtime.
enum class BrowserCommand : std::uint8_t {
    kBack,
    kForward,
    kReload,
    kNewTab,
    kCloseTab,
    kNextTab,
    kPreviousTab,
    kNewSpace,
    kCloseSpace,
    // U6 split view. kToggleSplit pairs the active tab with its adjacent tab
    // or tears the pair down; the divider commands nudge the flex ratio. Split
    // view is scoped to one space, so the commands never name tabs from
    // different spaces.
    kToggleSplit,
    kMoveDividerLeft,
    kMoveDividerRight,
    // Arc-style pinned tabs: pins or unpins the active tab.
    kTogglePinTab,
    // Keyboard shortcut commands appended in Phase 4: the last tab, reopening
    // the most recently closed tab, page zoom, stop and hard reload, space
    // cycling, and copying the active tab's URL.
    kRenameTab,
    kSelectLastTab,
    kReopenClosedTab,
    kZoomIn,
    kZoomOut,
    kZoomReset,
    kReloadIgnoringCache,
    kStopLoading,
    kNextSpace,
    kPreviousSpace,
    kCopyTabUrl,
    // Copies the active tab's URL without tracking parameters (clean_link.h).
    kCopyCleanTabUrl,
    // Find in page: opens (or refocuses) the find bar; next/previous step through matches.
    kFindInPage,
    kFindNext,
    kFindPrevious,
    // Toggles Reader view of the active tab.
    kToggleReaderMode,
    // Opens or closes the shortcut cheatsheet (⌘/ on macOS, Ctrl+/ elsewhere).
    kShowCheatsheet,
    // Printing the page on screen, or saving it as a PDF.
    kPrintPage,
    kShowDownloads,
    kSaveAsPdf,
    // The sound of the tab on screen, and of every other tab that is making one.
    kToggleTabMute,
    kMuteOtherTabs,
};

// Whether a command leaves a full-screen page as it is: the ones that act on the page itself.
// Every other command needs the chrome, so it ends page full screen first.
[[nodiscard]] constexpr bool KeepsPageFullscreen(BrowserCommand command) noexcept {
    switch (command) {
        case BrowserCommand::kBack:
        case BrowserCommand::kForward:
        case BrowserCommand::kReload:
        case BrowserCommand::kReloadIgnoringCache:
        case BrowserCommand::kStopLoading:
        case BrowserCommand::kZoomIn:
        case BrowserCommand::kZoomOut:
        case BrowserCommand::kZoomReset:
        case BrowserCommand::kFindInPage:
        case BrowserCommand::kFindNext:
        case BrowserCommand::kFindPrevious:
        case BrowserCommand::kCopyTabUrl:
        case BrowserCommand::kToggleTabMute:
        case BrowserCommand::kMuteOtherTabs:
        case BrowserCommand::kCopyCleanTabUrl:
            return true;
        default:
            return false;
    }
}

}  // namespace island

#endif
