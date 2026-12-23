#ifndef ISLAND_MAIN_PAGE_FULLSCREEN_H_
#define ISLAND_MAIN_PAGE_FULLSCREEN_H_

// CEF-free rules for a page that asks for full screen. The window goes full screen with it, and
// leaves full screen again only if the page was the one that put it there.

#include <optional>
#include <string>
#include <string_view>

#include "tab_id.h"

namespace island {

enum class FullscreenStep { kNone, kEndPage, kEnterWindow, kLeaveWindow };

// The line shown over a full-screen page. It names the site, so a page that now covers the whole
// screen cannot pass itself off as something else. `host` is empty for a page without one.
[[nodiscard]] std::string FullscreenHintText(std::string_view host);

class PageFullscreen {
  public:
    [[nodiscard]] std::optional<TabId> tab() const noexcept { return tab_; }

    // A page asks for full screen. True when the window has to be put into full screen now.
    [[nodiscard]] bool Enter(TabId tab, bool window_fullscreen) noexcept;

    // The page stops being full screen. True when the window has to leave full screen now.
    [[nodiscard]] bool Leave(bool window_fullscreen) noexcept;

    // A window transition finished. It may answer a request made above, or come from the user.
    [[nodiscard]] FullscreenStep OnWindowTransition(bool window_fullscreen) noexcept;

  private:
    std::optional<TabId> tab_;
    // The window's full screen is ours: requested for a page and not given back yet.
    bool owns_window_ = false;
    // We asked the window to leave and the transition has not finished.
    bool leaving_ = false;
    // A page asked again while the window was still leaving.
    bool enter_again_ = false;
};

}  // namespace island

#endif  // ISLAND_MAIN_PAGE_FULLSCREEN_H_
