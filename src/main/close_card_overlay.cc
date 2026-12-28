#include "close_card_overlay.h"

#include <algorithm>
#include <utility>

#include "browser_chrome.h"
#include "include/views/cef_box_layout.h"
#include "include/views/cef_button_delegate.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_panel_delegate.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_helpers.h"
#include "search_palette_model.h"

namespace island {
namespace {

constexpr int kInsetDip = 12;
constexpr int kLineHeightDip = 18;
constexpr int kButtonHeightDip = 28;
constexpr int kButtonWidthDip = 76;

}  // namespace

CloseCardText MakeCloseCardText(CloseKind kind, std::size_t downloads, std::size_t unsaved_pages,
                                std::string_view close_tab_keys) {
    struct Words {
        const char* doing;
        const char* confirm;
    };
    const Words words = kind == CloseKind::kTab           ? Words{"Closing", "Close"}
                        : kind == CloseKind::kQuit        ? Words{"Quitting", "Quit"}
                        : kind == CloseKind::kRestart     ? Words{"Restarting", "Restart"}
                        : kind == CloseKind::kDeleteSpace ? Words{"Deleting", "Delete"}
                                                          : Words{"Signing out", "Sign out"};
    CloseCardText text;
    text.confirm = words.confirm;
    const std::string doing = words.doing;
    if (unsaved_pages == 0) {
        text.title = downloads == 1 ? "A download is still running"
                                    : std::to_string(downloads) + " downloads are still running";
        text.detail = doing + (downloads == 1 ? " stops it." : " stops them.");
        text.confirm_name = "Stop downloads and continue";
    } else if (downloads == 0) {
        text.title = unsaved_pages == 1
                         ? "A page has unsaved changes"
                         : std::to_string(unsaved_pages) + " pages have unsaved changes";
        text.detail = doing + " loses them.";
        text.confirm_name = "Discard changes and continue";
    } else {
        text.title = "Unsaved changes and downloads";
        text.detail = doing + " loses both.";
        text.confirm_name = "Discard changes, stop downloads and continue";
    }
    if (kind == CloseKind::kQuit) {
#if defined(__APPLE__)
        text.detail += " Press \u2318Q again to quit.";
#else
        text.detail += " Close again to quit.";
#endif
    } else if (kind == CloseKind::kTab && !close_tab_keys.empty()) {
        text.detail += " Press " + std::string(close_tab_keys) + " again to close.";
    }
    return text;
}

class CloseCardOverlay::SurfaceDelegate final : public CefPanelDelegate {
  public:
    SurfaceDelegate(CloseCardOverlay* overlay, CefSize preferred_size)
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
    CloseCardOverlay* overlay_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(SurfaceDelegate);
};

class CloseCardOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(CloseCardOverlay* overlay) : overlay_(overlay) {}

    void Detach() { overlay_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ == nullptr || overlay_->host_ == nullptr ||
            !overlay_->gate_.Press(std::chrono::steady_clock::now())) {
            return;
        }
        overlay_->host_->OnCloseCardAnswered(static_cast<ChromeViewId>(button->GetID()) ==
                                             ChromeViewId::kCloseCardConfirm);
    }

  private:
    CloseCardOverlay* overlay_;

    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

CloseCardOverlay::CloseCardOverlay(CloseCardHost& host, CefRefPtr<CefWindow> window,
                                             ChromeTokens tokens)
    : host_(&host), window_(std::move(window)), tokens_(tokens) {
    CEF_REQUIRE_UI_THREAD();
    BuildViews();
    ApplyColors();
}

CloseCardOverlay::~CloseCardOverlay() { Detach(); }

void CloseCardOverlay::BuildViews() {
    panel_delegate_ = new SurfaceDelegate(this, CefSize(kContentWidthDip, kContentHeightDip));
    panel_ = CefPanel::CreatePanel(panel_delegate_);
    panel_->SetID(static_cast<int>(ChromeViewId::kCloseCard));
    CefBoxLayoutSettings column;
    column.horizontal = static_cast<int>(false);
    column.between_child_spacing = 0;
    column.inside_border_insets = CefInsets(kInsetDip, kInsetDip, kInsetDip, kInsetDip);
    column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    panel_->SetToBoxLayout(column);

    // Every button is a CefLabelButton, and CEF refuses to create one without a delegate.
    button_delegate_ = new ButtonDelegate(this);

    const auto add_line = [this](const char* font) {
        CefRefPtr<CefLabelButton> line = CefLabelButton::CreateLabelButton(button_delegate_, "");
        line->SetFocusable(false);
        line->SetEnabled(false);
        line->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        line->SetMinimumSize(CefSize(0, kLineHeightDip));
        line->SetMaximumSize(CefSize(0, kLineHeightDip));
        line->SetFontList(font);
        panel_->AddChildView(line);
        return line;
    };
    title_ = add_line("Geist, Medium 13px");
    detail_ = add_line("Geist, 13px");

    actions_delegate_ = new SurfaceDelegate(
        this, CefSize(kContentWidthDip - 2 * kInsetDip, kButtonHeightDip + tokens_.spacing_2_dip));
    actions_ = CefPanel::CreatePanel(actions_delegate_);
    CefBoxLayoutSettings row;
    row.horizontal = static_cast<int>(true);
    row.between_child_spacing = tokens_.spacing_2_dip;
    row.inside_border_insets = CefInsets(tokens_.spacing_2_dip, 0, 0, 0);
    row.main_axis_alignment = CEF_AXIS_ALIGNMENT_END;
    actions_->SetToBoxLayout(row);
    const auto add_button = [this](ChromeViewId id, const char* text, const char* name) {
        CefRefPtr<CefLabelButton> button =
            CefLabelButton::CreateLabelButton(button_delegate_, text);
        button->SetID(static_cast<int>(id));
        button->SetAccessibleName(name);
        button->SetFocusable(false);
        button->SetMinimumSize(CefSize(kButtonWidthDip, kButtonHeightDip));
        button->SetInkDropEnabled(true);
        button->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
        button->SetFontList("Geist, Medium 12px");
        actions_->AddChildView(button);
        return button;
    };
    cancel_ = add_button(ChromeViewId::kCloseCardCancel, "Cancel", "Keep it open");
    confirm_ = add_button(ChromeViewId::kCloseCardConfirm, "Quit", "Stop downloads and close");
    panel_->AddChildView(actions_);

    overlay_root_ = card_.Wrap(panel_, tokens_);
    card_.SetContentSize(kContentWidthDip, kContentHeightDip);
}

bool CloseCardOverlay::Show(const CloseCardText& text) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr) {
        return false;
    }
    title_->SetText(text.title);
    title_->SetAccessibleName(text.title);
    detail_->SetText(text.detail);
    detail_->SetAccessibleName(text.detail);
    confirm_->SetText(text.confirm);
    confirm_->SetAccessibleName(text.confirm_name);
    // Asking again while the card is up does not restart its delay.
    if (visible_ && overlay_.has_overlay()) {
        return true;
    }
    Hide();
    gate_.Start(std::chrono::steady_clock::now());
    if (overlay_lifetime_.Show() == OverlayStep::kCreate) {
        overlay_.Adopt(window_->AddOverlayView(overlay_root_, CEF_DOCKING_MODE_CUSTOM,
                                               /*can_activate=*/false));
    }
    if (!overlay_.has_overlay()) {
        Hide();
        return false;
    }
    UpdateBounds();
    overlay_.get()->SetVisible(true);
    visible_ = true;
    return true;
}

void CloseCardOverlay::Hide() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    if (overlay_lifetime_.Hide() == OverlayStep::kDestroy) {
        overlay_.Release();
    }
    visible_ = false;
}

void CloseCardOverlay::UpdateBounds() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr || !overlay_.has_overlay()) {
        return;
    }
    const int window_width = window_->GetBounds().width;
    const int width = std::max(0, std::min(kContentWidthDip, window_width - 2 * kInsetDip));
    card_.SetContentSize(width, kContentHeightDip);
    overlay_.get()->SetBounds(OverlayCard::OverlayBoundsForContent(
        CefRect((window_width - width) / 2, kTopDip, width, kContentHeightDip)));
}

void CloseCardOverlay::ApplyTheme(ChromeTokens tokens) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    tokens_ = tokens;
    card_.Apply(tokens_);
    ApplyColors();
}

void CloseCardOverlay::Detach() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    detached_ = true;
    host_ = nullptr;
    button_delegate_->Detach();
    panel_delegate_->Detach();
    actions_delegate_->Detach();
    static_cast<void>(overlay_lifetime_.Detach());
    overlay_.DestroyNow();
    window_ = nullptr;
}

void CloseCardOverlay::ApplyColors() {
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    const ArgbColor well = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kQueryWell, tokens_);
    panel_->SetBackgroundColor(surface.argb);
    actions_->SetBackgroundColor(surface.argb);
    const auto paint_line = [&](const CefRefPtr<CefLabelButton>& line, ArgbColor color) {
        line->SetBackgroundColor(surface.argb);
        line->SetEnabledTextColors(color.argb);
        line->SetTextColor(CEF_BUTTON_STATE_DISABLED, color.argb);
    };
    paint_line(title_, tokens_.text);
    paint_line(detail_, tokens_.text_secondary);
    for (const CefRefPtr<CefLabelButton>& button : {cancel_, confirm_}) {
        button->SetBackgroundColor(well.argb);
        button->SetEnabledTextColors(tokens_.text.argb);
    }
}

}  // namespace island
