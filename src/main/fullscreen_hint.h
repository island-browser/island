#ifndef ISLAND_MAIN_FULLSCREEN_HINT_H_
#define ISLAND_MAIN_FULLSCREEN_HINT_H_

// The short "Press Esc to exit" line over a full-screen page. It is drawn by the
// browser, so a page cannot remove it, and it never takes mouse input. macOS only so far.

#include <string_view>
#include <vector>

namespace island {

#if defined(__APPLE__)
inline constexpr bool kFullscreenHintAvailable = true;
// `handles` are the content views of the window; the hint fades out by itself.
void ShowFullscreenHint(const std::vector<void*>& handles, std::string_view text);
void HideFullscreenHint();
#else
inline constexpr bool kFullscreenHintAvailable = false;
inline void ShowFullscreenHint(const std::vector<void*>&, std::string_view) {}
inline void HideFullscreenHint() {}
#endif

}  // namespace island

#endif  // ISLAND_MAIN_FULLSCREEN_HINT_H_
