#include "downloads_card_overlay.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

#include "include/cef_image.h"
#include "include/views/cef_box_layout.h"
#include "include/views/cef_button_delegate.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_panel_delegate.h"
#include "include/views/cef_scroll_view.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_helpers.h"
#include "native_handle.h"
#include "page_card.h"
#include "row_raster.h"
#include "search_palette_model.h"

namespace island {
namespace {

constexpr int kClearButtonId = 1;
constexpr int kCloseButtonId = 2;
// A row's two buttons: kFirstRowId + 2 * row, then + 1.
constexpr int kFirstRowId = 100;
constexpr int kSideInsetDip = 16;
constexpr int kEndInsetDip = 8;
constexpr int kActionSizeDip = 28;
constexpr int kActionGapDip = 4;
constexpr int kColumnGapDip = 8;
constexpr int kNameHeightDip = 18;
constexpr int kDetailHeightDip = 16;
constexpr int kBarRowHeightDip = 10;
constexpr int kBarHeightDip = 4;
constexpr int kColumnWidthDip = DownloadsCardOverlay::kContentWidthDip - kSideInsetDip -
                                kEndInsetDip - kColumnGapDip - 2 * kActionSizeDip - kActionGapDip;
constexpr std::size_t kNameCharacters = 32;
constexpr std::size_t kSiteCharacters = 24;

const char* NameOf(std::optional<DownloadAction> action) {
    if (!action.has_value()) {
        return "";
    }
    switch (*action) {
        case DownloadAction::kPause:
            return "Pause";
        case DownloadAction::kResume:
            return "Resume";
        case DownloadAction::kCancel:
            return "Cancel";
        case DownloadAction::kReveal:
            return "Show in folder";
    }
    return "";
}

ChromeIcon IconOf(DownloadAction action) {
    switch (action) {
        case DownloadAction::kPause:
            return ChromeIcon::kPause;
        case DownloadAction::kResume:
            return ChromeIcon::kPlay;
        case DownloadAction::kCancel:
            return ChromeIcon::kClose;
        case DownloadAction::kReveal:
            return ChromeIcon::kFolder;
    }
    return ChromeIcon::kClose;
}

}  // namespace

CefRefPtr<CefImage> DownloadBarImage(int width, int height, double fraction, ArgbColor track,
                                     ArgbColor fill) {
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    const CornerRadii radii{height / 2, height / 2, height / 2, height / 2};
    for (const int scale : {1, 2}) {
        RasterBitmap bitmap = NewRasterBitmap(width, height, scale);
        FillRoundedRect(bitmap, 0, 0, width, height, radii, track);
        const int filled = static_cast<int>(std::lround(std::clamp(fraction, 0.0, 1.0) * width));
        if (filled > 0) {
            // Never narrower than it is tall, or the rounded ends turn into a sliver.
            FillRoundedRect(bitmap, 0, 0, std::max(filled, height), height, radii, fill);
        }
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

CefRefPtr<CefImage> DownloadsButtonImage(const CefRefPtr<CefImage>& arrow, bool running,
                                         std::optional<double> progress, ArgbColor track,
                                         ArgbColor fill) {
    constexpr int kWidth = 16;
    constexpr int kHeight = 22;
    constexpr int kArrowTop = 3;
    constexpr int kBarTop = 19;
    constexpr int kBarHeight = 3;
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        RasterBitmap bitmap = NewRasterBitmap(kWidth, kHeight, scale);
        int width = 0;
        int height = 0;
        const CefRefPtr<CefBinaryValue> pixels =
            arrow->GetAsBitmap(static_cast<float>(scale), CEF_COLOR_TYPE_BGRA_8888,
                               CEF_ALPHA_TYPE_PREMULTIPLIED, width, height);
        if (pixels == nullptr) {
            return nullptr;
        }
        std::vector<std::uint8_t> data(pixels->GetSize());
        pixels->GetData(data.data(), data.size(), 0);
        CompositePremultiplied(bitmap, data.data(), width, height, 0, kArrowTop * scale);
        if (running) {
            constexpr CornerRadii kRound{1, 1, 1, 1};
            FillRoundedRect(bitmap, 0, kBarTop, kWidth, kBarHeight, kRound, track);
            if (progress) {
                const int filled = std::max(
                    kBarHeight, static_cast<int>(std::clamp(*progress, 0.0, 1.0) * kWidth));
                FillRoundedRect(bitmap, 0, kBarTop, filled, kBarHeight, kRound, fill);
            }
        }
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

class DownloadsCardOverlay::SurfaceDelegate final : public CefPanelDelegate {
  public:
    SurfaceDelegate(DownloadsCardOverlay* overlay, CefSize preferred_size)
        : overlay_(overlay), preferred_size_(preferred_size) {}

    void Detach() { overlay_ = nullptr; }
    void SetPreferredSize(CefSize size) { preferred_size_ = size; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return preferred_size_; }

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (overlay_ != nullptr) {
            overlay_->ApplyColors();
        }
    }

  private:
    DownloadsCardOverlay* overlay_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(SurfaceDelegate);
};

class DownloadsCardOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(DownloadsCardOverlay* overlay) : overlay_(overlay) {}

    void Detach() { overlay_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr) {
            overlay_->Press(button->GetID());
        }
    }

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (overlay_ != nullptr) {
            overlay_->ApplyColors();
        }
    }

  private:
    DownloadsCardOverlay* overlay_;

    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

struct DownloadsCardOverlay::RowViews {
    DownloadKey key;
    int serial = 0;
    // What the views show now, so a report repaints only the row it is about.
    DownloadRow shown;
    CefRefPtr<CefPanel> panel;
    CefRefPtr<CefPanel> column;
    CefRefPtr<CefLabelButton> name;
    CefRefPtr<CefLabelButton> detail;
    CefRefPtr<CefLabelButton> bar;
    CefRefPtr<CefLabelButton> first;
    CefRefPtr<CefLabelButton> second;
    DownloadRowActions actions;
};

DipRect DownloadsCardOverlay::CardBounds(const DipRect& anchor, const DipRect& area,
                                         int content_height) noexcept {
    const int width = std::max(0, std::min(kContentWidthDip, area.width - 2 * kMarginDip));
    const int lowest = area.y + area.height - kMarginDip;
    const int below = anchor.y + anchor.height + kGapDip;
    int y = below;
    if (below + content_height > lowest) {
        const int above = anchor.y - kGapDip - content_height;
        y = above >= area.y + kMarginDip ? above : std::max(area.y, lowest - content_height);
    }
    const int x =
        std::clamp(anchor.x + anchor.width - width, area.x + kMarginDip,
                   std::max(area.x + kMarginDip, area.x + area.width - kMarginDip - width));
    return {.x = x, .y = y, .width = width, .height = content_height};
}

DownloadsCardOverlay::DownloadsCardOverlay(DownloadsCardHost& host, CefRefPtr<CefWindow> window,
                                           ChromeTokens tokens,
                                           std::filesystem::path icon_resource_root)
    : host_(&host),
      window_(std::move(window)),
      tokens_(std::move(tokens)),
      icons_(std::move(icon_resource_root)) {
    CEF_REQUIRE_UI_THREAD();
    button_delegate_ = new ButtonDelegate(this);
}

DownloadsCardOverlay::~DownloadsCardOverlay() { Detach(); }

// The views are built again every time the card opens: the overlay owns them while it lives.
void DownloadsCardOverlay::BuildViews() {
    views_.clear();
    surface_delegates_.clear();
    panel_delegate_ = Surface(CefSize(kContentWidthDip, ContentHeight(rows_.size())));
    panel_ = CefPanel::CreatePanel(panel_delegate_);
    CefBoxLayoutSettings column;
    column.horizontal = static_cast<int>(false);
    column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    column.inside_border_insets = CefInsets(0, 0, kBottomInsetDip, 0);
    CefRefPtr<CefBoxLayout> panel_layout = panel_->SetToBoxLayout(column);

    header_ = CefPanel::CreatePanel(Surface(CefSize(kContentWidthDip, kHeaderHeightDip)));
    CefBoxLayoutSettings header_row;
    header_row.horizontal = static_cast<int>(true);
    header_row.between_child_spacing = kActionGapDip;
    header_row.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    header_row.inside_border_insets = CefInsets(0, kSideInsetDip, 0, kEndInsetDip);
    CefRefPtr<CefBoxLayout> header_layout = header_->SetToBoxLayout(header_row);
    title_ = CefLabelButton::CreateLabelButton(button_delegate_, "Downloads");
    title_->SetEnabled(false);
    title_->SetFocusable(false);
    title_->SetInsets(CefInsets());
    title_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    header_->AddChildView(title_);
    header_layout->SetFlexForView(title_, 1);
    clear_ = CefLabelButton::CreateLabelButton(button_delegate_, "Clear");
    clear_->SetID(kClearButtonId);
    clear_->SetAccessibleName("Clear finished downloads from the list");
    clear_->SetTooltipText("Remove finished downloads from this list. Files stay.");
    clear_->SetFocusable(true);
    clear_->SetInkDropEnabled(true);
    clear_->SetMinimumSize(CefSize(0, kActionSizeDip));
    header_->AddChildView(clear_);
    close_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    close_->SetID(kCloseButtonId);
    close_->SetAccessibleName("Close downloads");
    close_->SetTooltipText("Close (esc)");
    close_->SetFocusable(true);
    close_->SetInkDropEnabled(true);
    close_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
    close_->SetInsets(CefInsets());
    close_->SetMinimumSize(CefSize(kActionSizeDip, kActionSizeDip));
    close_->SetMaximumSize(CefSize(kActionSizeDip, kActionSizeDip));
    header_->AddChildView(close_);
    panel_->AddChildView(header_);

    scroll_delegate_ = Surface(CefSize(kContentWidthDip, 0));
    scroll_ = CefScrollView::CreateScrollView(scroll_delegate_);
    list_delegate_ = Surface(CefSize(kContentWidthDip, 0));
    list_ = CefPanel::CreatePanel(list_delegate_);
    CefBoxLayoutSettings list_column;
    list_column.horizontal = static_cast<int>(false);
    list_column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    list_->SetToBoxLayout(list_column);

    empty_ = nullptr;
    SyncRows();
    scroll_->SetContentView(list_);
    panel_->AddChildView(scroll_);
    panel_layout->SetFlexForView(scroll_, 1);
    overlay_root_ = card_.Wrap(panel_, tokens_);
}

CefRefPtr<DownloadsCardOverlay::SurfaceDelegate> DownloadsCardOverlay::Surface(CefSize size) {
    CefRefPtr<SurfaceDelegate> delegate = new SurfaceDelegate(this, size);
    surface_delegates_.push_back(delegate);
    return delegate;
}

std::unique_ptr<DownloadsCardOverlay::RowViews> DownloadsCardOverlay::MakeRow(DownloadKey key) {
    auto views = std::make_unique<RowViews>();
    views->key = key;
    views->serial = next_row_++;
    views->panel = CefPanel::CreatePanel(Surface(CefSize(kContentWidthDip, kRowHeightDip)));
    CefBoxLayoutSettings row;
    row.horizontal = static_cast<int>(true);
    row.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    row.inside_border_insets = CefInsets(0, kSideInsetDip, 0, kEndInsetDip);
    CefRefPtr<CefBoxLayout> row_layout = views->panel->SetToBoxLayout(row);

    views->column = CefPanel::CreatePanel(Surface(CefSize(kColumnWidthDip, 0)));
    CefBoxLayoutSettings lines;
    lines.horizontal = static_cast<int>(false);
    lines.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    lines.main_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    lines.inside_border_insets = CefInsets(0, 0, 0, 0);
    views->column->SetToBoxLayout(lines);
    const auto add_line = [this, &views](int height) {
        CefRefPtr<CefLabelButton> line = CefLabelButton::CreateLabelButton(button_delegate_, "");
        line->SetEnabled(false);
        line->SetFocusable(false);
        line->SetInsets(CefInsets());
        line->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        line->SetMinimumSize(CefSize(0, height));
        line->SetMaximumSize(CefSize(0, height));
        views->column->AddChildView(line);
        return line;
    };
    views->name = add_line(kNameHeightDip);
    views->detail = add_line(kDetailHeightDip);
    views->bar = add_line(kBarRowHeightDip);
    views->panel->AddChildView(views->column);
    row_layout->SetFlexForView(views->column, 1);

    const auto add_action = [this, &views](int id) {
        CefRefPtr<CefLabelButton> button = CefLabelButton::CreateLabelButton(button_delegate_, "");
        button->SetID(id);
        button->SetFocusable(true);
        button->SetInkDropEnabled(true);
        button->SetInsets(CefInsets());
        button->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
        button->SetMinimumSize(CefSize(kActionSizeDip, kActionSizeDip));
        button->SetMaximumSize(CefSize(kActionSizeDip, kActionSizeDip));
        views->panel->AddChildView(button);
        return button;
    };
    const int id = kFirstRowId + 2 * views->serial;
    views->first = add_action(id);
    views->second = add_action(id + 1);
    PaintRow(*views);
    return views;
}

void DownloadsCardOverlay::SyncRows() {
    const auto listed = [this](DownloadKey key) {
        return std::ranges::find(rows_, key, &DownloadRow::key) != rows_.end();
    };
    std::erase_if(views_, [this, &listed](const std::unique_ptr<RowViews>& views) {
        if (listed(views->key)) {
            return false;
        }
        list_->RemoveChildView(views->panel);
        return true;
    });
    if (empty_ != nullptr && !rows_.empty()) {
        list_->RemoveChildView(empty_);
        empty_ = nullptr;
    }
    for (std::size_t index = 0; index < rows_.size(); ++index) {
        const DownloadKey key = rows_[index].key;
        auto found = std::ranges::find_if(
            views_, [key](const std::unique_ptr<RowViews>& views) { return views->key == key; });
        if (found == views_.end()) {
            std::unique_ptr<RowViews> views = MakeRow(key);
            list_->AddChildViewAt(views->panel, static_cast<int>(index));
            views_.insert(views_.begin() + static_cast<std::ptrdiff_t>(index), std::move(views));
            continue;
        }
        if (static_cast<std::size_t>(found - views_.begin()) != index) {
            list_->ReorderChildView((*found)->panel, static_cast<int>(index));
            std::rotate(views_.begin() + static_cast<std::ptrdiff_t>(index), found, found + 1);
        }
    }
    if (rows_.empty() && empty_ == nullptr) {
        empty_ = CefLabelButton::CreateLabelButton(button_delegate_, "No downloads");
        empty_->SetEnabled(false);
        empty_->SetFocusable(false);
        empty_->SetInsets(CefInsets(0, kSideInsetDip, 0, kSideInsetDip));
        empty_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        empty_->SetMinimumSize(CefSize(0, kEmptyHeightDip));
        list_->AddChildView(empty_);
        PaintEmpty();
    }
    const int height = ContentHeight(rows_.size());
    panel_delegate_->SetPreferredSize(CefSize(kContentWidthDip, height));
    scroll_delegate_->SetPreferredSize(
        CefSize(kContentWidthDip, height - kHeaderHeightDip - kBottomInsetDip));
    list_delegate_->SetPreferredSize(
        CefSize(kContentWidthDip,
                rows_.empty() ? kEmptyHeightDip : static_cast<int>(rows_.size()) * kRowHeightDip));
}

void DownloadsCardOverlay::Create() {
    BuildViews();
    ApplyColors();
    // It can be activated so its buttons can be reached from the keyboard.
    overlay_.Adopt(window_->AddOverlayView(overlay_root_, CEF_DOCKING_MODE_CUSTOM,
                                           /*can_activate=*/true));
    if (!overlay_.has_overlay()) {
        return;
    }
    overlay_.get()->SetVisible(false);
    if (void* handle = NativeHandlePointer(window_->GetWindowHandle()); handle != nullptr) {
        mouse_monitor_ = std::make_unique<MouseDownMonitor>(
            handle,
            [this](bool in_view, CefPoint point, bool) { HandleMouseDown(in_view, point); });
    }
    Place();
    overlay_.get()->SetVisible(true);
    Round();  // only a shown overlay can be rounded
}

void DownloadsCardOverlay::Destroy() {
    mouse_monitor_.reset();
    overlay_.Release();
    for (const CefRefPtr<SurfaceDelegate>& delegate : surface_delegates_) {
        delegate->Detach();
    }
}

void DownloadsCardOverlay::Show(const std::vector<DownloadRow>& rows, const DipRect& anchor,
                                const DipRect& area, bool by_button) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr || lifetime_.Show() != OverlayStep::kCreate) {
        return;
    }
    rows_ = rows;
    anchor_ = anchor;
    area_ = area;
    Create();
    if (!overlay_.has_overlay()) {
        static_cast<void>(lifetime_.Hide());
        return;
    }
    if (!visible()) {
        return;
    }
    if (by_button) {
        panel_->SetFocusable(true);
        panel_->RequestFocus();
    } else {
        close_->RequestFocus();
    }
}

void DownloadsCardOverlay::Update(const std::vector<DownloadRow>& rows) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || !visible() || !overlay_.has_overlay()) {
        return;
    }
    const bool same = std::ranges::equal(
        rows, rows_, [](const DownloadRow& a, const DownloadRow& b) { return a.key == b.key; });
    rows_ = rows;
    const CefRefPtr<CefLabelButton> focused = FocusedButton();
    if (!same) {
        SyncRows();
    }
    Refresh();
    if (!same) {
        // The scroll view only takes the new height when the content is sized again; left alone
        // it draws an "there is more below" line under a list that has shrunk.
        list_->SizeToPreferredSize();
        list_->InvalidateLayout();
        Place();
        Round();
    }
    KeepFocus(focused);
}

CefRefPtr<CefLabelButton> DownloadsCardOverlay::FocusedButton() const {
    for (const CefRefPtr<CefLabelButton>& button : {clear_, close_}) {
        if (button != nullptr && button->HasFocus()) {
            return button;
        }
    }
    for (const std::unique_ptr<RowViews>& views : views_) {
        for (const CefRefPtr<CefLabelButton>& button : {views->first, views->second}) {
            if (button->HasFocus()) {
                return button;
            }
        }
    }
    return nullptr;
}

void DownloadsCardOverlay::KeepFocus(const CefRefPtr<CefLabelButton>& focused) {
    if (focused == nullptr) {
        return;
    }
    CefRefPtr<CefLabelButton> target = close_;
    if (focused->IsSame(clear_) && clear_->IsEnabled()) {
        target = clear_;
    }
    for (const std::unique_ptr<RowViews>& views : views_) {
        if (focused->IsSame(views->first) || focused->IsSame(views->second)) {
            if (focused->IsFocusable()) {
                target = focused;
            } else if (views->second->IsFocusable()) {
                target = views->second;
            }
        }
    }
    if (!target->HasFocus()) {
        target->RequestFocus();
    }
}

void DownloadsCardOverlay::Hide() {
    CEF_REQUIRE_UI_THREAD();
    if (!detached_ && lifetime_.Hide() == OverlayStep::kDestroy) {
        Destroy();
    }
}

void DownloadsCardOverlay::UpdateBounds(const DipRect& anchor, const DipRect& area) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || !visible()) {
        return;
    }
    anchor_ = anchor;
    area_ = area;
    Place();
    Round();
}

void DownloadsCardOverlay::Place() {
    if (!overlay_.has_overlay()) {
        return;
    }
    bounds_ = CardBounds(anchor_, area_, ContentHeight(rows_.size()));
    card_.SetContentSize(bounds_.width, bounds_.height);
    overlay_.get()->SetBounds(OverlayCard::OverlayBoundsForContent(
        CefRect(bounds_.x, bounds_.y, bounds_.width, bounds_.height)));
}

void DownloadsCardOverlay::Round() {
    if (!overlay_.has_overlay()) {
        return;
    }
    overlay_root_->Layout();
    const CefRect overlay = OverlayCard::OverlayBoundsForContent(
        CefRect(bounds_.x, bounds_.y, bounds_.width, bounds_.height));
    ApplyCardWindowStyle(
        reinterpret_cast<void*>(window_->GetWindowHandle()),
        {.overlay_width = overlay.width,
         .overlay_height = overlay.height,
         .overlay_x = overlay.x,
         .overlay_y = overlay.y,
         .x = bounds_.x - overlay.x - OverlayCard::kHairlineDip,
         .y = bounds_.y - overlay.y - OverlayCard::kHairlineDip,
         .width = bounds_.width + 2 * OverlayCard::kHairlineDip,
         .height = bounds_.height + 2 * OverlayCard::kHairlineDip,
         .surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_),
         .border = tokens_.border});
}

void DownloadsCardOverlay::ApplyTheme(ChromeTokens tokens) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    tokens_ = std::move(tokens);
    if (visible()) {
        card_.Apply(tokens_);
        ApplyColors();
        Round();
    }
}

void DownloadsCardOverlay::Detach() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    detached_ = true;
    host_ = nullptr;
    button_delegate_->Detach();
    for (const CefRefPtr<SurfaceDelegate>& delegate : surface_delegates_) {
        delegate->Detach();
    }
    static_cast<void>(lifetime_.Detach());
    mouse_monitor_.reset();
    overlay_.DestroyNow();
    window_ = nullptr;
}

void DownloadsCardOverlay::Press(int button_id) {
    if (detached_ || host_ == nullptr || !visible()) {
        return;
    }
    if (button_id == kCloseButtonId) {
        host_->OnDownloadsCardCloseRequested(/*refocus_page=*/true);
        return;
    }
    if (button_id == kClearButtonId) {
        host_->OnDownloadsClear();
        return;
    }
    for (const std::unique_ptr<RowViews>& views : views_) {
        const int first = kFirstRowId + 2 * views->serial;
        if (button_id != first && button_id != first + 1) {
            continue;
        }
        const std::optional<DownloadAction> action =
            button_id == first ? views->actions.first : views->actions.second;
        if (action.has_value()) {
            host_->OnDownloadAction(views->key, *action);
        }
        return;
    }
}

void DownloadsCardOverlay::HandleMouseDown(bool in_view, CefPoint point) {
    const bool inside = in_view && point.x >= bounds_.x && point.x < bounds_.x + bounds_.width &&
                        point.y >= bounds_.y && point.y < bounds_.y + bounds_.height;
    // A press on the button the card hangs from closes it through that button.
    const bool on_anchor = in_view && point.x >= anchor_.x && point.x < anchor_.x + anchor_.width &&
                           point.y >= anchor_.y && point.y < anchor_.y + anchor_.height;
    if (!detached_ && host_ != nullptr && visible() && !inside && !on_anchor) {
        host_->OnDownloadsCardCloseRequested(/*refocus_page=*/false);
    }
}

// Everything that can change while the card is up: text, bars and buttons.
void DownloadsCardOverlay::Refresh() {
    const bool clearable =
        std::ranges::any_of(rows_, [](const DownloadRow& row) { return IsDownloadClearable(row); });
    clear_->SetEnabled(clearable);
    clear_->SetInkDropEnabled(clearable);  // or the pressed plate stays on the disabled button
    // One color for every state: the label keeps the disabled color after it is enabled again.
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    const ArgbColor clear =
        clearable ? tokens_.text_secondary : MixColor(surface, tokens_.text_secondary, 0.45);
    clear_->SetEnabledTextColors(clear.argb);
    clear_->SetTextColor(CEF_BUTTON_STATE_DISABLED, clear.argb);
    for (std::size_t index = 0; index < views_.size() && index < rows_.size(); ++index) {
        if (views_[index]->shown != rows_[index]) {
            RefreshRow(*views_[index], rows_[index]);
        }
    }
}

void DownloadsCardOverlay::RefreshRow(RowViews& views, const DownloadRow& row) {
    views.shown = row;
    DownloadRow elided = row;
    elided.site = ElideDownloadSite(row.site, kSiteCharacters);
    const std::string detail = DownloadDetailText(elided);
    views.name->SetText(ElideDownloadName(row.name, kNameCharacters));
    views.name->SetTooltipText(row.name);
    views.name->SetAccessibleName(row.name);
    views.detail->SetText(detail);
    views.detail->SetTooltipText(row.site);
    views.detail->SetAccessibleName(detail);

    const bool bar = !IsDownloadClearable(row) && row.total > 0;
    views.bar->SetVisible(bar);
    if (bar) {
        views.bar->SetImage(
            CEF_BUTTON_STATE_DISABLED,
            DownloadBarImage(
                kColumnWidthDip, kBarHeightDip,
                static_cast<double>(row.received) / static_cast<double>(row.total), tokens_.fill,
                row.state == DownloadState::kPaused ? tokens_.text_secondary : tokens_.accent));
    }

    views.actions = DownloadActionsFor(row);
    const auto apply = [this, &row](const CefRefPtr<CefLabelButton>& button,
                                    std::optional<DownloadAction> action) {
        // The slot keeps its width when empty, so names line up from row to row.
        button->SetEnabled(action.has_value());
        button->SetFocusable(action.has_value());
        button->SetInkDropEnabled(action.has_value());
        const std::string label = NameOf(action);
        button->SetTooltipText(label);
        button->SetAccessibleName(label.empty() ? label : label + " " + row.name);
        CefRefPtr<CefImage> image;
        if (action.has_value()) {
            if (const auto loaded = icons_.LoadTinted(IconOf(*action), tokens_.text_secondary,
                                                      ChromeIconSize::k16)) {
                image = *loaded;
            }
        }
        button->SetImage(CEF_BUTTON_STATE_NORMAL, image);
        button->SetImage(CEF_BUTTON_STATE_DISABLED, image);
    };
    apply(views.first, views.actions.first);
    apply(views.second, views.actions.second);
    views.column->Layout();
    views.panel->Layout();
}

void DownloadsCardOverlay::PaintEmpty() {
    if (empty_ == nullptr) {
        return;
    }
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    empty_->SetBackgroundColor(surface.argb);
    empty_->SetFontList(BrowserChrome::FontListForTokens(tokens_, 13, ChromeFontWeight::kRegular));
    empty_->SetEnabledTextColors(tokens_.text_secondary.argb);
    empty_->SetTextColor(CEF_BUTTON_STATE_DISABLED, tokens_.text_secondary.argb);
}

void DownloadsCardOverlay::PaintRow(RowViews& views) {
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    const auto paint = [&](const CefRefPtr<CefLabelButton>& button, int size,
                           ChromeFontWeight weight, ArgbColor color) {
        button->SetBackgroundColor(surface.argb);
        button->SetFontList(BrowserChrome::FontListForTokens(tokens_, size, weight));
        button->SetEnabledTextColors(color.argb);
        button->SetTextColor(CEF_BUTTON_STATE_DISABLED, color.argb);
    };
    views.panel->SetBackgroundColor(surface.argb);
    views.column->SetBackgroundColor(surface.argb);
    paint(views.name, 13, ChromeFontWeight::kMedium, tokens_.text);
    paint(views.detail, 12, ChromeFontWeight::kRegular, tokens_.text_secondary);
    views.bar->SetBackgroundColor(surface.argb);
    views.first->SetBackgroundColor(surface.argb);
    views.second->SetBackgroundColor(surface.argb);
}

void DownloadsCardOverlay::ApplyColors() {
    if (panel_ == nullptr) {
        return;
    }
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    panel_->SetBackgroundColor(surface.argb);
    header_->SetBackgroundColor(surface.argb);
    scroll_->SetBackgroundColor(surface.argb);
    list_->SetBackgroundColor(surface.argb);
    const auto paint = [&](const CefRefPtr<CefLabelButton>& button, int size,
                           ChromeFontWeight weight, ArgbColor color) {
        button->SetBackgroundColor(surface.argb);
        button->SetFontList(BrowserChrome::FontListForTokens(tokens_, size, weight));
        button->SetEnabledTextColors(color.argb);
        button->SetTextColor(CEF_BUTTON_STATE_DISABLED, color.argb);
    };
    paint(title_, 13, ChromeFontWeight::kSemiBold, tokens_.text);
    paint(clear_, 12, ChromeFontWeight::kMedium, tokens_.text_secondary);
    close_->SetBackgroundColor(surface.argb);
    if (const auto icon =
            icons_.LoadTinted(ChromeIcon::kClose, tokens_.text_secondary, ChromeIconSize::k13)) {
        close_->SetImage(CEF_BUTTON_STATE_NORMAL, *icon);
    }
    PaintEmpty();
    for (const std::unique_ptr<RowViews>& views : views_) {
        PaintRow(*views);
        views->shown = {};  // colors are in the images too, so every row is drawn again
    }
    Refresh();
}

}  // namespace island
