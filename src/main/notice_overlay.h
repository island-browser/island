#ifndef ISLAND_MAIN_NOTICE_OVERLAY_H_
#define ISLAND_MAIN_NOTICE_OVERLAY_H_

#include <functional>
#include <string>

#include "design_tokens.h"
#include "overlay_card.h"
#include "overlay_lifetime.h"

class CefWindow;

namespace island {

// A sentence that something failed, under the toolbar, until the person presses OK.
class NoticeOverlay final {
  public:
    // `dismiss` runs in a later task than the press, so it may destroy the card.
    NoticeOverlay(CefRefPtr<CefWindow> window, ChromeTokens tokens, const std::string& title,
                  const std::string& detail, std::function<void()> dismiss);
    ~NoticeOverlay();

    NoticeOverlay(const NoticeOverlay&) = delete;
    NoticeOverlay& operator=(const NoticeOverlay&) = delete;

    void UpdateBounds();

    static constexpr int kContentWidthDip = 360;
    static constexpr int kContentHeightDip = 96;
    static constexpr int kTopDip = 64;

  private:
    class SurfaceDelegate;
    class ButtonDelegate;

    CefRefPtr<CefWindow> window_;
    OverlayCard card_;
    CefRefPtr<CefPanel> overlay_root_;
    OverlaySlot overlay_;
    CefRefPtr<ButtonDelegate> button_delegate_;
};

}  // namespace island

#endif  // ISLAND_MAIN_NOTICE_OVERLAY_H_
