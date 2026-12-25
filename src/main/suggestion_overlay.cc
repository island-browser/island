#include "suggestion_overlay.h"

#include <string>
#include <utility>

#include "browser_chrome.h"
#include "include/views/cef_box_layout.h"
#include "include/views/cef_button_delegate.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_helpers.h"
#include "native_handle.h"
#include "search_palette_model.h"

namespace island {
namespace {

constexpr int kRowInsetDip = 8;
constexpr int kDetailWidthDip = 220;
constexpr std::size_t kTitleCodePoints = 60;
constexpr std::size_t kDetailCodePoints = 40;

std::string KindPrefix(SuggestionKind kind) {
    switch (kind) {
        case SuggestionKind::kTab:
            return "Tab · ";
        case SuggestionKind::kFavorite:
            return "Favorite · ";
        case SuggestionKind::kBookmark:
            return "Bookmark · ";
        case SuggestionKind::kHistory:
            break;
    }
    return "";
}

}  // namespace

class SuggestionOverlay::SurfaceDelegate final : public CefPanelDelegate {
  public:
    SurfaceDelegate(SuggestionOverlay* overlay, CefSize preferred_size)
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
    SuggestionOverlay* overlay_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(SurfaceDelegate);
};

class SuggestionOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(SuggestionOverlay* overlay) : overlay_(overlay) {}

    void Detach() { overlay_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr && button->AsLabelButton() != nullptr) {
            overlay_->HandleButtonPressed(button->AsLabelButton());
        }
    }

  private:
    SuggestionOverlay* overlay_;

    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

SuggestionOverlay::SuggestionOverlay(CefRefPtr<CefWindow> window, ChromeTokens tokens,
                                     Callbacks callbacks)
    : window_(std::move(window)), tokens_(tokens), callbacks_(std::move(callbacks)) {
    CEF_REQUIRE_UI_THREAD();
    BuildViews();
    ApplyColors();
}

SuggestionOverlay::~SuggestionOverlay() { Detach(); }

void SuggestionOverlay::BuildViews() {
    CefRefPtr<SurfaceDelegate> panel_delegate = new SurfaceDelegate(this, CefSize());
    surface_delegates_.push_back(panel_delegate);
    panel_ = CefPanel::CreatePanel(panel_delegate);
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(false);
    settings.inside_border_insets = CefInsets(kSuggestionPaddingDip, kSuggestionPaddingDip,
                                              kSuggestionPaddingDip, kSuggestionPaddingDip);
    panel_->SetToBoxLayout(settings);

    button_delegate_ = new ButtonDelegate(this);
    const auto add_button = [this](const CefRefPtr<CefPanel>& row,
                                   cef_horizontal_alignment_t alignment) {
        CefRefPtr<CefLabelButton> button = CefLabelButton::CreateLabelButton(button_delegate_, "");
        button->SetFocusable(false);
        button->SetHorizontalAlignment(alignment);
        button->SetMinimumSize(CefSize(0, kSuggestionRowHeightDip));
        row->AddChildView(button);
        return button;
    };
    for (std::size_t index = 0; index < kAddressSuggestionLimit; ++index) {
        CefRefPtr<SurfaceDelegate> delegate =
            new SurfaceDelegate(this, CefSize(0, kSuggestionRowHeightDip));
        surface_delegates_.push_back(delegate);
        Row row;
        row.panel = CefPanel::CreatePanel(delegate);
        CefBoxLayoutSettings row_settings;
        row_settings.horizontal = static_cast<int>(true);
        row_settings.between_child_spacing = tokens_.spacing_2_dip;
        row_settings.inside_border_insets = CefInsets(0, kRowInsetDip, 0, kRowInsetDip);
        CefRefPtr<CefBoxLayout> layout = row.panel->SetToBoxLayout(row_settings);
        row.title = add_button(row.panel, CEF_HORIZONTAL_ALIGNMENT_LEFT);
        layout->SetFlexForView(row.title, 1);
        row.detail = add_button(row.panel, CEF_HORIZONTAL_ALIGNMENT_RIGHT);
        row.detail->SetMaximumSize(CefSize(kDetailWidthDip, kSuggestionRowHeightDip));
        panel_->AddChildView(row.panel);
        rows_.push_back(row);
    }
    overlay_root_ = card_.Wrap(panel_, tokens_);
}

void SuggestionOverlay::Show(const AddressSuggestionList& list, const DipRect& anchor) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr) {
        return;
    }
    if (list.rows().empty()) {
        Hide();
        return;
    }
    if (overlay_lifetime_.Show() == OverlayStep::kCreate) {
        // can_activate is false: the address field keeps the keyboard.
        overlay_.Adopt(window_->AddOverlayView(overlay_root_, CEF_DOCKING_MODE_CUSTOM,
                                               /*can_activate=*/false));
        if (void* handle = NativeHandlePointer(window_->GetWindowHandle());
            overlay_.has_overlay() && handle != nullptr) {
            mouse_monitor_ = std::make_unique<MouseDownMonitor>(
                handle, [this](bool in_view, CefPoint point, bool primary) {
                    HandleMouseDown(in_view, point, primary);
                });
        }
    }
    if (!overlay_.has_overlay()) {
        // Nothing was created, so the next Show must try again.
        static_cast<void>(overlay_lifetime_.Hide());
        return;
    }
    row_count_ = std::min(list.rows().size(), rows_.size());
    highlighted_ = list.highlighted();
    for (std::size_t index = 0; index < rows_.size(); ++index) {
        const bool present = index < row_count_;
        rows_[index].panel->SetVisible(present);
        if (!present) {
            continue;
        }
        const AddressSuggestion& suggestion = list.rows()[index];
        const std::string address = SuggestionDisplayUrl(suggestion.url);
        const std::string title = suggestion.title.empty() ? address : suggestion.title;
        rows_[index].title->SetText(ClipSuggestionText(title, kTitleCodePoints));
        rows_[index].title->SetAccessibleName(title);
        rows_[index].detail->SetText(
            ClipSuggestionText(KindPrefix(suggestion.kind) + address, kDetailCodePoints));
        rows_[index].detail->SetAccessibleName(KindPrefix(suggestion.kind) + address);
    }
    bounds_ = SuggestionCardBounds(anchor, window_->GetSize().width, row_count_);
    card_.SetContentSize(bounds_.width, bounds_.height);
    overlay_.get()->SetBounds(OverlayCard::OverlayBoundsForContent(
        CefRect(bounds_.x, bounds_.y, bounds_.width, bounds_.height)));
    // Set first: a close that re-enters from SetVisible must not be overwritten.
    visible_ = true;
    overlay_.get()->SetVisible(true);
    if (!visible_) {
        return;
    }
    ApplyColors();
}

void SuggestionOverlay::Hide() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    if (overlay_lifetime_.Hide() == OverlayStep::kDestroy) {
        mouse_monitor_.reset();
        overlay_.Release();
    }
    visible_ = false;
}

void SuggestionOverlay::ApplyTheme(ChromeTokens tokens) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    tokens_ = tokens;
    card_.Apply(tokens_);
    ApplyColors();
}

void SuggestionOverlay::Detach() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    detached_ = true;
    callbacks_ = {};
    mouse_monitor_.reset();
    if (button_delegate_ != nullptr) {
        button_delegate_->Detach();
    }
    for (const CefRefPtr<SurfaceDelegate>& delegate : surface_delegates_) {
        delegate->Detach();
    }
    static_cast<void>(overlay_lifetime_.Detach());
    overlay_.DestroyNow();
    window_ = nullptr;
    visible_ = false;
}

void SuggestionOverlay::ApplyColors() {
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    panel_->SetBackgroundColor(surface.argb);
    const std::string font =
        BrowserChrome::FontListForTokens(tokens_, 13, ChromeFontWeight::kRegular);
    for (std::size_t index = 0; index < rows_.size(); ++index) {
        const Row& row = rows_[index];
        row.panel->SetBackgroundColor(
            highlighted_ == index
                ? PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kHighlightedRow, tokens_).argb
                : surface.argb);
        row.title->SetEnabledTextColors(tokens_.text.argb);
        row.title->SetFontList(font);
        row.detail->SetEnabledTextColors(tokens_.text_secondary.argb);
        row.detail->SetFontList(font);
    }
}

void SuggestionOverlay::HandleButtonPressed(CefRefPtr<CefLabelButton> button) {
    for (std::size_t index = 0; index < row_count_; ++index) {
        if (rows_[index].title->IsSame(button) || rows_[index].detail->IsSame(button)) {
            if (visible_ && callbacks_.activate) {
                callbacks_.activate(index);
            }
            return;
        }
    }
}

void SuggestionOverlay::HandleMouseDown(bool in_view, CefPoint point, bool primary) {
    // Runs inside the event monitor, so the callbacks only post work. A row is opened on the
    // press: the field may lose focus, and close the list, before a release would arrive.
    if (detached_ || !visible_) {
        return;
    }
    if (in_view && SuggestionCardContains(bounds_, point.x, point.y)) {
        if (const std::optional<std::size_t> row =
                SuggestionRowAt(bounds_, row_count_, point.x, point.y);
            primary && row && callbacks_.activate) {
            callbacks_.activate(*row);
        }
        return;
    }
    if (callbacks_.dismiss) {
        callbacks_.dismiss();
    }
}

}  // namespace island
