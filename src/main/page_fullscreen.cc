#include "page_fullscreen.h"

#include <cstddef>

namespace island {
namespace {

// Long enough for real names, short enough that the pill stays inside the smallest window.
constexpr std::size_t kMaxHintHost = 48;

// Cuts from the start: the end of a host is the domain that says who it is.
std::string ShortHost(std::string_view host) {
    if (host.size() <= kMaxHintHost) {
        return std::string(host);
    }
    std::size_t start = host.size() - kMaxHintHost;
    while (start < host.size() && (static_cast<unsigned char>(host[start]) & 0xC0) == 0x80) {
        ++start;  // never split a UTF-8 character
    }
    return "\xE2\x80\xA6" + std::string(host.substr(start));
}

}  // namespace

std::string FullscreenHintText(std::string_view host) {
    if (host.empty()) {
        return "Press Esc to exit full screen";
    }
    return ShortHost(host) + " is full screen. Press Esc to exit";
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
