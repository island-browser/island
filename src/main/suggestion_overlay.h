#ifndef ISLAND_SUGGESTION_OVERLAY_H_
#define ISLAND_SUGGESTION_OVERLAY_H_

#include <functional>
#include <memory>
#include <vector>

#include "address_suggestions.h"
#include "design_tokens.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_window.h"
#include "mouse_down_monitor.h"
#include "overlay_card.h"
#include "overlay_lifetime.h"

namespace island {

// The list under the address field. It never takes the keyboard: the field keeps focus and
// drives the highlight. Like every Island overlay it exists only while shown (see
// overlay_lifetime.h).
class SuggestionOverlay final {
  public:
    struct Callbacks {
        // A row was clicked.
        std::function<void(std::size_t)> activate;
        // A press landed outside the card.
        std::function<void()> dismiss;
    };

    SuggestionOverlay(CefRefPtr<CefWindow> window, ChromeTokens tokens, Callbacks callbacks);
    ~SuggestionOverlay();

    SuggestionOverlay(const SuggestionOverlay&) = delete;
    SuggestionOverlay& operator=(const SuggestionOverlay&) = delete;

    // Shows `list` under `anchor` (the address field, window DIP), or updates it in place.
    // An empty list hides the card.
    void Show(const AddressSuggestionList& list, const DipRect& anchor);
    void Hide();
    void ApplyTheme(ChromeTokens tokens);
    void Detach();

    [[nodiscard]] bool visible() const noexcept { return visible_; }

  private:
    class SurfaceDelegate;
    class ButtonDelegate;

    struct Row {
        CefRefPtr<CefPanel> panel;
        CefRefPtr<CefLabelButton> title;
        CefRefPtr<CefLabelButton> detail;
    };

    void BuildViews();
    void ApplyColors();
    void HandleButtonPressed(CefRefPtr<CefLabelButton> button);
    void HandleMouseDown(bool in_view, CefPoint point, bool primary);

    CefRefPtr<CefWindow> window_;
    ChromeTokens tokens_;
    Callbacks callbacks_;
    OverlayCard card_;
    CefRefPtr<CefPanel> panel_;
    CefRefPtr<CefPanel> overlay_root_;
    std::vector<Row> rows_;
    OverlaySlot overlay_;
    OverlayLifetime overlay_lifetime_;
    std::unique_ptr<MouseDownMonitor> mouse_monitor_;
    std::vector<CefRefPtr<SurfaceDelegate>> surface_delegates_;
    CefRefPtr<ButtonDelegate> button_delegate_;
    DipRect bounds_;
    std::size_t row_count_ = 0;
    std::optional<std::size_t> highlighted_;
    bool visible_ = false;
    bool detached_ = false;
};

}  // namespace island

#endif  // ISLAND_SUGGESTION_OVERLAY_H_
