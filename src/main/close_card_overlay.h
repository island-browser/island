#ifndef ISLAND_MAIN_CLOSE_CARD_OVERLAY_H_
#define ISLAND_MAIN_CLOSE_CARD_OVERLAY_H_

#include <cstddef>
#include <string>

#include "close_question.h"
#include "design_tokens.h"
#include "overlay_card.h"
#include "overlay_lifetime.h"
#include "press_gate.h"

class CefLabelButton;
class CefPanel;
class CefWindow;

namespace island {

class CloseCardHost {
  public:
    virtual ~CloseCardHost() = default;

    // True: go on and close. False: keep everything open.
    virtual void OnCloseCardAnswered(bool close) = 0;
};

// The card's text. Pure so tests can pin it.
struct CloseCardText {
    std::string title;
    std::string detail;
    std::string confirm;
    std::string confirm_name;  // what a screen reader calls the button
};

[[nodiscard]] CloseCardText MakeCloseCardText(CloseKind kind, std::size_t downloads,
                                              std::size_t unsaved_pages,
                                              std::string_view close_tab_keys = {});

// What closing would lose, at the top of the window under the toolbar. Like the other Island
// cards it cannot be activated, so keys cannot confirm it, and it exists only while shown.
class CloseCardOverlay final {
  public:
    CloseCardOverlay(CloseCardHost& host, CefRefPtr<CefWindow> window, ChromeTokens tokens);
    ~CloseCardOverlay();

    CloseCardOverlay(const CloseCardOverlay&) = delete;
    CloseCardOverlay& operator=(const CloseCardOverlay&) = delete;

    // False when the card is not on screen.
    [[nodiscard]] bool Show(const CloseCardText& text);
    void Hide();
    void UpdateBounds();
    void ApplyTheme(ChromeTokens tokens);
    void Detach();

    [[nodiscard]] bool visible() const noexcept { return visible_; }

    static constexpr int kContentWidthDip = 320;
    static constexpr int kContentHeightDip = 96;
    static constexpr int kTopDip = 64;

  private:
    class SurfaceDelegate;
    class ButtonDelegate;

    void BuildViews();
    void ApplyColors();

    CloseCardHost* host_;
    CefRefPtr<CefWindow> window_;
    ChromeTokens tokens_;
    OverlayCard card_;
    CefRefPtr<CefPanel> panel_;
    CefRefPtr<CefPanel> actions_;
    CefRefPtr<CefPanel> overlay_root_;
    CefRefPtr<CefLabelButton> title_;
    CefRefPtr<CefLabelButton> detail_;
    CefRefPtr<CefLabelButton> cancel_;
    CefRefPtr<CefLabelButton> confirm_;
    OverlaySlot overlay_;
    OverlayLifetime overlay_lifetime_;
    CefRefPtr<SurfaceDelegate> panel_delegate_;
    CefRefPtr<SurfaceDelegate> actions_delegate_;
    CefRefPtr<ButtonDelegate> button_delegate_;
    PressGate gate_;
    bool visible_ = false;
    bool detached_ = false;
};

}  // namespace island

#endif  // ISLAND_MAIN_CLOSE_CARD_OVERLAY_H_
