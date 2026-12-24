#ifndef ISLAND_MAIN_SITE_CARD_OVERLAY_H_
#define ISLAND_MAIN_SITE_CARD_OVERLAY_H_

#include "design_tokens.h"
#include "overlay_card.h"
#include "overlay_lifetime.h"
#include "press_gate.h"
#include "site_requests.h"

class CefLabelButton;
class CefPanel;
class CefTextfield;
class CefWindow;

namespace island {

class SiteCardHost {
  public:
    virtual ~SiteCardHost() = default;

    virtual void OnSiteCardAnswered(const SiteAnswer& answer) = 0;
};

// The card for a SiteRequest, under the toolbar. The password card takes the keyboard for its two
// fields; the card that opens another app cannot be activated, so no key confirms it. Like the
// other cards it exists only while shown.
class SiteCardOverlay final {
  public:
    SiteCardOverlay(SiteCardHost& host, CefRefPtr<CefWindow> window, ChromeTokens tokens);
    ~SiteCardOverlay();

    SiteCardOverlay(const SiteCardOverlay&) = delete;
    SiteCardOverlay& operator=(const SiteCardOverlay&) = delete;

    // False when the card is not on screen.
    [[nodiscard]] bool Show(const SiteRequest& request);
    void Hide();
    void UpdateBounds();
    void ApplyTheme(ChromeTokens tokens);
    void Detach();

    [[nodiscard]] bool visible() const noexcept { return visible_; }

    static constexpr int kContentWidthDip = 340;
    static constexpr int kLinkHeightDip = 126;
    static constexpr int kPasswordHeightDip = 190;
    static constexpr int kTopDip = 64;

  private:
    class SurfaceDelegate;
    class ButtonDelegate;
    class FieldDelegate;

    void BuildViews(const SiteRequest& request);
    void ApplyColors();
    void Confirm();
    void Cancel();
    bool HandleFieldKey(int field_id, const CefKeyEvent& event);
    [[nodiscard]] int height() const noexcept {
        return password_card_ ? kPasswordHeightDip : kLinkHeightDip;
    }

    SiteCardHost* host_;
    CefRefPtr<CefWindow> window_;
    ChromeTokens tokens_;
    OverlayCard card_;
    CefRefPtr<CefPanel> panel_;
    CefRefPtr<CefPanel> actions_;
    CefRefPtr<CefPanel> overlay_root_;
    CefRefPtr<CefLabelButton> title_;
    CefRefPtr<CefLabelButton> detail_;
    CefRefPtr<CefLabelButton> warning_;
    CefRefPtr<CefTextfield> username_;
    CefRefPtr<CefTextfield> password_;
    CefRefPtr<CefLabelButton> cancel_;
    CefRefPtr<CefLabelButton> confirm_;
    OverlaySlot overlay_;
    OverlayLifetime overlay_lifetime_;
    CefRefPtr<SurfaceDelegate> panel_delegate_;
    CefRefPtr<SurfaceDelegate> actions_delegate_;
    CefRefPtr<ButtonDelegate> button_delegate_;
    CefRefPtr<FieldDelegate> field_delegate_;
    PressGate gate_;
    bool password_card_ = false;
    bool visible_ = false;
    bool detached_ = false;
};

}  // namespace island

#endif  // ISLAND_MAIN_SITE_CARD_OVERLAY_H_
