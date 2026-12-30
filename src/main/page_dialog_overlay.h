#ifndef ISLAND_MAIN_PAGE_DIALOG_OVERLAY_H_
#define ISLAND_MAIN_PAGE_DIALOG_OVERLAY_H_

#include <cstdint>
#include <memory>
#include <string>

#include "design_tokens.h"
#include "include/internal/cef_types_wrappers.h"
#include "include/views/cef_label_button.h"
#include "mouse_down_monitor.h"
#include "overlay_card.h"
#include "overlay_lifetime.h"
#include "page_dialog.h"
#include "press_gate.h"

class CefLabelButton;
class CefPanel;
class CefTextfield;
class CefWindow;

namespace island {

class PageDialogHost {
  public:
    virtual ~PageDialogHost() = default;

    virtual void OnPageDialogAnswered(int browser, std::uint64_t serial, bool ok, std::string input,
                                      bool stop) = 0;
    // A press outside a card that has a field, in window coordinates.
    virtual void OnPageDialogPressOutside(CefPoint point) = 0;
};

// One page question, under the toolbar. Only a prompt can take the keyboard: an alert or confirm
// is not answered by typing, so a page cannot time one to catch a key.
class PageDialogOverlay final {
  public:
    PageDialogOverlay(PageDialogHost& host, CefRefPtr<CefWindow> window, ChromeTokens tokens,
                      int browser, const PageDialog& dialog, bool take_keyboard);
    ~PageDialogOverlay();

    PageDialogOverlay(const PageDialogOverlay&) = delete;
    PageDialogOverlay& operator=(const PageDialogOverlay&) = delete;

    void UpdateBounds();
    // Not from the card's own events: it destroys the card at once.
    void Detach();

    [[nodiscard]] std::uint64_t serial() const noexcept { return serial_; }
    // The card's field has the keyboard.
    [[nodiscard]] bool has_keyboard() const;

    // The colors the card was built with.
    [[nodiscard]] const ChromeTokens& tokens() const noexcept { return tokens_; }

    static constexpr int kContentWidthDip = 420;
    static constexpr int kTopDip = 64;

  private:
    class SurfaceDelegate;
    class ButtonDelegate;
    class FieldDelegate;

    void Paint(CefRefPtr<CefLabelButton> button);
    void Answer(bool ok, bool stop);

    PageDialogHost* host_;
    CefRefPtr<CefWindow> window_;
    ChromeTokens tokens_;
    int browser_;
    std::uint64_t serial_;
    int height_ = 0;
    OverlayCard card_;
    CefRefPtr<CefPanel> overlay_root_;
    CefRefPtr<CefTextfield> field_;
    OverlaySlot overlay_;
    CefRefPtr<SurfaceDelegate> surface_delegate_;
    CefRefPtr<ButtonDelegate> button_delegate_;
    CefRefPtr<FieldDelegate> field_delegate_;
    PressGate gate_;
    CefRect content_bounds_;
    std::unique_ptr<MouseDownMonitor> mouse_monitor_;
};

}  // namespace island

#endif  // ISLAND_MAIN_PAGE_DIALOG_OVERLAY_H_
