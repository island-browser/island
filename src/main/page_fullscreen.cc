#include "page_fullscreen.h"

namespace island {

std::string FullscreenHintText(std::string_view host) {
    if (host.empty()) {
        return "Press Esc to exit full screen";
    }
    return std::string(host) + " is full screen. Press Esc to exit";
}

bool PageFullscreen::Enter(TabId tab, bool window_fullscreen) noexcept {
    tab_ = tab;
    if (leaving_) {
        // macOS drops a request made in the middle of the exit animation.
        enter_again_ = true;
        return false;
    }
    if (owns_window_ || window_fullscreen) {
        return false;
    }
    owns_window_ = true;
    return true;
}

bool PageFullscreen::Leave(bool window_fullscreen) noexcept {
    tab_.reset();
    enter_again_ = false;
    // Still entering: OnWindowTransition gives the window back once it arrives.
    if (!owns_window_ || !window_fullscreen || leaving_) {
        return false;
    }
    leaving_ = true;
    return true;
}

FullscreenStep PageFullscreen::OnWindowTransition(bool window_fullscreen) noexcept {
    if (window_fullscreen) {
        if (owns_window_ && !tab_.has_value()) {
            leaving_ = true;
            return FullscreenStep::kLeaveWindow;
        }
        return FullscreenStep::kNone;
    }
    leaving_ = false;
    if (enter_again_) {
        enter_again_ = false;
        owns_window_ = true;
        return FullscreenStep::kEnterWindow;
    }
    owns_window_ = false;
    return tab_.has_value() ? FullscreenStep::kEndPage : FullscreenStep::kNone;
}

}  // namespace island
