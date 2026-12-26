#ifndef ISLAND_PERMISSION_CARD_OVERLAY_H_
#define ISLAND_PERMISSION_CARD_OVERLAY_H_

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "browser_chrome.h"
#include "design_tokens.h"
#include "overlay_card.h"
#include "overlay_lifetime.h"
#include "site_permissions.h"

class CefLabelButton;
class CefPanel;
class CefWindow;

namespace island {

class PermissionCardHost {
  public:
    virtual ~PermissionCardHost() = default;

    virtual void OnPermissionChosen(std::uint64_t number, bool allow) = 0;
    // The close button: no answer, nothing saved.
    virtual void OnPermissionCardClosed(std::uint64_t number) = 0;
};

// The card's text. Pure so tests can pin it.
struct PermissionCardText {
    std::string site;
    std::string wants;
    // Empty unless the system itself blocks what the site asks for.
    std::string note;
};

[[nodiscard]] PermissionCardText MakePermissionCardText(std::string_view origin,
                                                        const std::vector<PermissionKind>& kinds,
                                                        bool camera_blocked_by_system,
                                                        bool microphone_blocked_by_system);

// Presses sooner than this after a question appears are ignored: a double click meant for the page
// must not answer it.
inline constexpr std::chrono::milliseconds kPermissionPressDelay{500};

[[nodiscard]] constexpr bool PermissionPressCounts(std::chrono::steady_clock::duration shown_for) {
    return shown_for >= kPermissionPressDelay;
}

// Lets a press through only after a pause. An ignored press starts the pause again, so steady
// clicking in one spot never gets through.
class PermissionPressGate {
  public:
    void Start(std::chrono::steady_clock::time_point now) noexcept { since_ = now; }
    [[nodiscard]] bool Press(std::chrono::steady_clock::time_point now) noexcept {
        const bool counts = PermissionPressCounts(now - since_);
        since_ = now;
        return counts;
    }
    // The card moved under the pointer: what was aimed at the page must not land on a button.
    void Place(const DipRect& card, std::chrono::steady_clock::time_point now) noexcept {
        if (card != placed_) {
            placed_ = card;
            since_ = now;
        }
    }

  private:
    std::chrono::steady_clock::time_point since_;
    DipRect placed_{};
};

// One question on screen at a time: the close card goes first, then the page's own message. A
// camera request waits unanswered underneath and its card appears afterwards.
[[nodiscard]] constexpr bool MayShowPermissionCard(bool request_waits, bool page_card,
                                                   bool close_card) noexcept {
    return request_waits && !page_card && !close_card;
}

// The camera and microphone question, at the top left of the page under the address field. It
// cannot be activated, so it never takes the keyboard and keys cannot answer it. Like every Island
// overlay it exists only while shown (see overlay_lifetime.h).
class PermissionCardOverlay final {
  public:
    PermissionCardOverlay(PermissionCardHost& host, CefRefPtr<CefWindow> window,
                          ChromeTokens tokens);
    ~PermissionCardOverlay();

    PermissionCardOverlay(const PermissionCardOverlay&) = delete;
    PermissionCardOverlay& operator=(const PermissionCardOverlay&) = delete;

    // `number` comes back with the answer.
    void Show(std::uint64_t number, const PermissionCardText& text, const CefRect& anchor);
    void Hide();
    void UpdateBounds(const CefRect& anchor);
    void ApplyTheme(ChromeTokens tokens);
    void Detach();

    [[nodiscard]] bool visible() const noexcept { return visible_; }

    static constexpr int kContentWidthDip = 320;
    static constexpr int kContentHeightDip = 114;
    static constexpr int kNoteHeightDip = 40;
    static constexpr int kAnchorInsetDip = 12;

    [[nodiscard]] static DipRect CardBounds(const DipRect& anchor, bool has_note) noexcept;

  private:
    class SurfaceDelegate;
    class ButtonDelegate;

    void BuildViews();
    void ApplyColors();
    // Rounds the shown overlay, which the toolkit draws square.
    void Round(const DipRect& card, const CefRect& overlay);

    PermissionCardHost* host_;
    CefRefPtr<CefWindow> window_;
    ChromeTokens tokens_;
    OverlayCard card_;
    CefRefPtr<CefPanel> panel_;
    CefRefPtr<CefPanel> actions_;
    CefRefPtr<CefPanel> spacer_;
    DipRect card_place_{};
    CefRect overlay_place_;
    CefRefPtr<CefPanel> overlay_root_;
    CefRefPtr<CefLabelButton> site_;
    CefRefPtr<CefLabelButton> wants_;
    CefRefPtr<CefLabelButton> note_;
    CefRefPtr<CefLabelButton> note_action_;
    CefRefPtr<CefLabelButton> close_;
    CefRefPtr<CefLabelButton> block_;
    CefRefPtr<CefLabelButton> allow_;
    OverlaySlot overlay_;
    OverlayLifetime overlay_lifetime_;
    CefRefPtr<SurfaceDelegate> panel_delegate_;
    CefRefPtr<SurfaceDelegate> actions_delegate_;
    CefRefPtr<ButtonDelegate> button_delegate_;
    std::uint64_t number_ = 0;
    PermissionPressGate gate_;
    bool has_note_ = false;
    bool visible_ = false;
    bool detached_ = false;
};

}  // namespace island

#endif  // ISLAND_PERMISSION_CARD_OVERLAY_H_
