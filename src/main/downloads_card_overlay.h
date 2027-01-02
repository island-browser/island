#ifndef ISLAND_DOWNLOADS_CARD_OVERLAY_H_
#define ISLAND_DOWNLOADS_CARD_OVERLAY_H_

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "browser_chrome.h"
#include "design_tokens.h"
#include "download_list.h"
#include "icon_catalog.h"
#include "mouse_down_monitor.h"
#include "overlay_card.h"
#include "overlay_lifetime.h"

class CefLabelButton;
class CefPanel;
class CefScrollView;
class CefWindow;

namespace island {

class DownloadsCardHost {
  public:
    virtual ~DownloadsCardHost() = default;

    virtual void OnDownloadAction(DownloadKey key, DownloadAction action) = 0;
    virtual void OnDownloadsClear() = 0;
    // The close button (`refocus_page`), or a press outside the card.
    virtual void OnDownloadsCardCloseRequested(bool refocus_page) = 0;
};

// The list of downloads, newest first, hanging from the toolbar button. It exists only while
// shown, like every Island overlay. There is deliberately no way to open a file from it.
class DownloadsCardOverlay final {
  public:
    DownloadsCardOverlay(DownloadsCardHost& host, CefRefPtr<CefWindow> window, ChromeTokens tokens,
                         std::filesystem::path icon_resource_root);
    ~DownloadsCardOverlay();

    DownloadsCardOverlay(const DownloadsCardOverlay&) = delete;
    DownloadsCardOverlay& operator=(const DownloadsCardOverlay&) = delete;

    // `anchor` is the button the card hangs from and `area` the window, both in window DIP.
    // `by_button` is a press on the toolbar's button: the keyboard still moves to the card, for
    // Escape and Tab, but to the card itself, so no button in it wears a focus ring.
    void Show(const std::vector<DownloadRow>& rows, const DipRect& anchor, const DipRect& area,
              bool by_button);
    // New state for a shown card. The overlay stays, so focus and the scroll position do too.
    void Update(const std::vector<DownloadRow>& rows);
    void Hide();
    void UpdateBounds(const DipRect& anchor, const DipRect& area);
    void ApplyTheme(ChromeTokens tokens);
    void Detach();

    [[nodiscard]] bool visible() const noexcept { return lifetime_.overlay_expected(); }

    static constexpr int kContentWidthDip = 344;
    static constexpr int kHeaderHeightDip = 44;
    static constexpr int kRowHeightDip = 52;
    static constexpr int kEmptyHeightDip = 44;
    static constexpr int kBottomInsetDip = 8;
    static constexpr int kMaxVisibleRows = 6;
    static constexpr int kGapDip = 6;
    // Room for the hairline and the shadow. An overlay that reaches past the window is cut to it,
    // which squeezes the card and leaves its list wider than the space for it.
    static constexpr int kMarginDip = OverlayShadow::kSideDip + OverlayCard::kHairlineDip;

    [[nodiscard]] static constexpr int ContentHeight(std::size_t rows) noexcept {
        const int list =
            rows == 0
                ? kEmptyHeightDip
                : static_cast<int>(rows < kMaxVisibleRows ? rows : kMaxVisibleRows) * kRowHeightDip;
        return kHeaderHeightDip + list + kBottomInsetDip;
    }

    // Under the anchor, or above it where there is no room below; its right edge on the
    // anchor's, moved as far as it takes to stay inside `area`.
    [[nodiscard]] static DipRect CardBounds(const DipRect& anchor, const DipRect& area,
                                            int content_height) noexcept;

  private:
    class SurfaceDelegate;
    class ButtonDelegate;
    struct RowViews;

    void BuildViews();
    [[nodiscard]] std::unique_ptr<RowViews> MakeRow(DownloadKey key);
    [[nodiscard]] CefRefPtr<SurfaceDelegate> Surface(CefSize size);
    // Adds, removes and orders the row views to match `rows_`.
    void SyncRows();
    void RefreshRow(RowViews& views, const DownloadRow& row);
    void PaintRow(RowViews& views);
    void PaintEmpty();
    [[nodiscard]] CefRefPtr<CefLabelButton> FocusedButton() const;
    // Puts the keyboard back in the card when the button that had it is gone or has nothing to do.
    void KeepFocus(const CefRefPtr<CefLabelButton>& focused);
    void Create();
    void Destroy();
    void Refresh();
    void Place();
    void ApplyColors();
    void Round();
    void Press(int button_id);
    void HandleMouseDown(bool in_view, CefPoint point);

    DownloadsCardHost* host_;
    CefRefPtr<CefWindow> window_;
    ChromeTokens tokens_;
    IconCatalog icons_;
    OverlayCard card_;
    CefRefPtr<CefPanel> panel_;
    CefRefPtr<CefPanel> header_;
    CefRefPtr<CefScrollView> scroll_;
    CefRefPtr<CefPanel> list_;
    CefRefPtr<CefPanel> overlay_root_;
    CefRefPtr<CefLabelButton> title_;
    CefRefPtr<CefLabelButton> clear_;
    CefRefPtr<CefLabelButton> close_;
    CefRefPtr<CefLabelButton> empty_;
    std::vector<std::unique_ptr<RowViews>> views_;
    std::vector<DownloadRow> rows_;
    DipRect anchor_{};
    DipRect area_{};
    // The card's bounds (window DIP); a press inside them is not a click outside.
    DipRect bounds_{};
    OverlaySlot overlay_;
    std::unique_ptr<MouseDownMonitor> mouse_monitor_;
    OverlayLifetime lifetime_;
    CefRefPtr<ButtonDelegate> button_delegate_;
    CefRefPtr<SurfaceDelegate> panel_delegate_;
    CefRefPtr<SurfaceDelegate> scroll_delegate_;
    CefRefPtr<SurfaceDelegate> list_delegate_;
    // Gives each row's buttons ids that stay theirs while other rows come and go.
    int next_row_ = 0;
    std::vector<CefRefPtr<SurfaceDelegate>> surface_delegates_;
    bool detached_ = false;
};

// A rounded progress bar, `width` x `height` DIP, filled to `fraction` (0 to 1).
[[nodiscard]] CefRefPtr<CefImage> DownloadBarImage(int width, int height, double fraction,
                                                   ArgbColor track, ArgbColor fill);

// The toolbar button: `arrow`, and under it a progress bar while something runs. Both are one
// image, so the arrow stays in place when the bar comes and goes. Null if `arrow` has no pixels.
[[nodiscard]] CefRefPtr<CefImage> DownloadsButtonImage(const CefRefPtr<CefImage>& arrow,
                                                       bool running, std::optional<double> progress,
                                                       ArgbColor track, ArgbColor fill);

}  // namespace island

#endif  // ISLAND_DOWNLOADS_CARD_OVERLAY_H_
