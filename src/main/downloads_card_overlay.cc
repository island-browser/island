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

enum class RowButton { kNone, kPause, kResume, kCancel, kReveal };

// What a row's two buttons do: the leading one and the trailing one.
struct RowActions {
    RowButton first = RowButton::kNone;
    RowButton second = RowButton::kNone;
};

RowActions ActionsFor(const DownloadRow& row) {
    if (row.state == DownloadState::kDone && !row.missing) {
        return {.second = RowButton::kReveal};
    }
    if (IsDownloadOver(row.state) || !row.reporting) {
        return {};
    }
    return {.first = row.state == DownloadState::kPaused ? RowButton::kResume : RowButton::kPause,
            .second = RowButton::kCancel};
}

const char* NameOf(RowButton button) {
    switch (button) {
        case RowButton::kPause:
            return "Pause";
        case RowButton::kResume:
            return "Resume";
        case RowButton::kCancel:
            return "Cancel";
        case RowButton::kReveal:
            return "Show in folder";
        case RowButton::kNone:
            return "";
    }
    return "";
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
    CefRefPtr<CefPanel> panel;
    CefRefPtr<CefPanel> column;
    CefRefPtr<CefLabelButton> name;
    CefRefPtr<CefLabelButton> detail;
    CefRefPtr<CefLabelButton> bar;
    CefRefPtr<CefLabelButton> first;
    CefRefPtr<CefLabelButton> second;
    RowActions actions;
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
    const auto surface = [this](CefSize size) {
        CefRefPtr<SurfaceDelegate> delegate = new SurfaceDelegate(this, size);
        surface_delegates_.push_back(delegate);
        return delegate;
    };

    panel_delegate_ = surface(CefSize(kContentWidthDip, ContentHeight(rows_.size())));
    panel_ = CefPanel::CreatePanel(panel_delegate_);
    CefBoxLayoutSettings column;
    column.horizontal = static_cast<int>(false);
    column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    column.inside_border_insets = CefInsets(0, 0, kBottomInsetDip, 0);
    CefRefPtr<CefBoxLayout> panel_layout = panel_->SetToBoxLayout(column);

    header_ = CefPanel::CreatePanel(surface(CefSize(kContentWidthDip, kHeaderHeightDip)));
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
    close_->SetMinimumSize(CefSize(kActionSizeDip, kActionSizeDip));
    header_->AddChildView(close_);
    panel_->AddChildView(header_);

    scroll_ = CefScrollView::CreateScrollView(surface(CefSize(
        kContentWidthDip, ContentHeight(rows_.size()) - kHeaderHeightDip - kBottomInsetDip)));
    list_ = CefPanel::CreatePanel(surface(
        CefSize(kContentWidthDip,
                rows_.empty() ? kEmptyHeightDip : static_cast<int>(rows_.size()) * kRowHeightDip)));
    CefBoxLayoutSettings list_column;
    list_column.horizontal = static_cast<int>(false);
    list_column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    list_->SetToBoxLayout(list_column);

    empty_ = nullptr;
    if (rows_.empty()) {
        empty_ = CefLabelButton::CreateLabelButton(button_delegate_, "No downloads");
        empty_->SetEnabled(false);
        empty_->SetFocusable(false);
        empty_->SetInsets(CefInsets(0, kSideInsetDip, 0, kSideInsetDip));
        empty_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        empty_->SetMinimumSize(CefSize(0, kEmptyHeightDip));
        list_->AddChildView(empty_);
    }

    for (std::size_t index = 0; index < rows_.size(); ++index) {
        auto views = std::make_unique<RowViews>();
        views->panel = CefPanel::CreatePanel(surface(CefSize(kContentWidthDip, kRowHeightDip)));
        CefBoxLayoutSettings row;
        row.horizontal = static_cast<int>(true);
        row.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
        row.inside_border_insets = CefInsets(0, kSideInsetDip, 0, kEndInsetDip);
        CefRefPtr<CefBoxLayout> row_layout = views->panel->SetToBoxLayout(row);

        views->column = CefPanel::CreatePanel(surface(CefSize(kColumnWidthDip, 0)));
        CefBoxLayoutSettings lines;
        lines.horizontal = static_cast<int>(false);
        lines.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
        lines.main_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
        lines.inside_border_insets = CefInsets(0, 0, 0, 0);
        views->column->SetToBoxLayout(lines);
        const auto add_line = [this, &views](int height) {
            CefRefPtr<CefLabelButton> line =
                CefLabelButton::CreateLabelButton(button_delegate_, "");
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
            CefRefPtr<CefLabelButton> button =
                CefLabelButton::CreateLabelButton(button_delegate_, "");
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
        const int id = kFirstRowId + 2 * static_cast<int>(index);
        views->first = add_action(id);
        views->second = add_action(id + 1);

        list_->AddChildView(views->panel);
        views_.push_back(std::move(views));
    }

    scroll_->SetContentView(list_);
    panel_->AddChildView(scroll_);
    panel_layout->SetFlexForView(scroll_, 1);
    overlay_root_ = card_.Wrap(panel_, tokens_);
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
                                const DipRect& area) {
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
    if (visible()) {
        close_->RequestFocus();
    }
}

void DownloadsCardOverlay::Update(const std::vector<DownloadRow>& rows) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || !visible()) {
        return;
    }
    const bool same = std::ranges::equal(
        rows, rows_, [](const DownloadRow& a, const DownloadRow& b) { return a.key == b.key; });
    rows_ = rows;
    if (same) {
        Refresh();
        return;
    }
    Rebuild();
}

// The set of rows changed: a new overlay, so its size and views match.
void DownloadsCardOverlay::Rebuild() {
    Destroy();
    Create();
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
    const int offset = button_id - kFirstRowId;
    if (offset < 0 || static_cast<std::size_t>(offset / 2) >= views_.size()) {
        return;
    }
    const std::size_t index = static_cast<std::size_t>(offset / 2);
    const RowActions actions = views_[index]->actions;
    const DownloadKey key = rows_[index].key;
    switch (offset % 2 == 0 ? actions.first : actions.second) {
        case RowButton::kPause:
            host_->OnDownloadAction(key, DownloadAction::kPause);
            return;
        case RowButton::kResume:
            host_->OnDownloadAction(key, DownloadAction::kResume);
            return;
        case RowButton::kCancel:
            host_->OnDownloadAction(key, DownloadAction::kCancel);
            return;
        case RowButton::kReveal:
            host_->OnDownloadAction(key, DownloadAction::kReveal);
            return;
        case RowButton::kNone:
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
    const bool finished = std::ranges::any_of(
        rows_, [](const DownloadRow& row) { return IsDownloadOver(row.state); });
    clear_->SetEnabled(finished);
    for (std::size_t index = 0; index < views_.size() && index < rows_.size(); ++index) {
        RowViews& views = *views_[index];
        DownloadRow row = rows_[index];
        const std::string name = ElideDownloadName(row.name, kNameCharacters);
        row.site = ElideDownloadName(row.site, kSiteCharacters);
        const std::string detail = DownloadDetailText(row);
        views.name->SetText(name);
        views.name->SetTooltipText(rows_[index].name);
        views.name->SetAccessibleName(rows_[index].name);
        views.detail->SetText(detail);
        views.detail->SetAccessibleName(detail);

        const bool bar = !IsDownloadOver(row.state) && row.reporting && row.total > 0;
        views.bar->SetVisible(bar);
        if (bar) {
            views.bar->SetImage(
                CEF_BUTTON_STATE_DISABLED,
                DownloadBarImage(
                    kColumnWidthDip, kBarHeightDip,
                    static_cast<double>(row.received) / static_cast<double>(row.total),
                    tokens_.fill,
                    row.state == DownloadState::kPaused ? tokens_.text_secondary : tokens_.accent));
        }

        views.actions = ActionsFor(rows_[index]);
        const auto apply = [this, &rows_name = rows_[index].name](
                               const CefRefPtr<CefLabelButton>& button, RowButton what) {
            // The slot keeps its width when empty, so names line up from row to row.
            button->SetEnabled(what != RowButton::kNone);
            button->SetFocusable(what != RowButton::kNone);
            const std::string label = NameOf(what);
            button->SetTooltipText(label);
            button->SetAccessibleName(label.empty() ? label : label + " " + rows_name);
            std::optional<ChromeIcon> icon;
            switch (what) {
                case RowButton::kPause:
                    icon = ChromeIcon::kPause;
                    break;
                case RowButton::kResume:
                    icon = ChromeIcon::kPlay;
                    break;
                case RowButton::kCancel:
                    icon = ChromeIcon::kClose;
                    break;
                case RowButton::kReveal:
                    icon = ChromeIcon::kFolder;
                    break;
                case RowButton::kNone:
                    break;
            }
            CefRefPtr<CefImage> image;
            if (icon.has_value()) {
                if (const auto loaded =
                        icons_.LoadTinted(*icon, tokens_.text_secondary, ChromeIconSize::k16)) {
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
    clear_->SetTextColor(CEF_BUTTON_STATE_DISABLED,
                         MixColor(surface, tokens_.text_secondary, 0.45).argb);
    close_->SetBackgroundColor(surface.argb);
    if (const auto icon =
            icons_.LoadTinted(ChromeIcon::kClose, tokens_.text_secondary, ChromeIconSize::k13)) {
        close_->SetImage(CEF_BUTTON_STATE_NORMAL, *icon);
    }
    if (empty_ != nullptr) {
        paint(empty_, 13, ChromeFontWeight::kRegular, tokens_.text_secondary);
    }
    for (const std::unique_ptr<RowViews>& views : views_) {
        views->panel->SetBackgroundColor(surface.argb);
        views->column->SetBackgroundColor(surface.argb);
        paint(views->name, 13, ChromeFontWeight::kMedium, tokens_.text);
        paint(views->detail, 12, ChromeFontWeight::kRegular, tokens_.text_secondary);
        views->bar->SetBackgroundColor(surface.argb);
        views->first->SetBackgroundColor(surface.argb);
        views->second->SetBackgroundColor(surface.argb);
    }
    Refresh();
}

}  // namespace island
