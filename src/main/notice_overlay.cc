#include "notice_overlay.h"

#include <algorithm>
#include <utility>

#include "browser_chrome.h"
#include "include/base/cef_callback.h"
#include "include/views/cef_box_layout.h"
#include "include/views/cef_button_delegate.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_panel_delegate.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "search_palette_model.h"

namespace island {
namespace {

constexpr int kInsetDip = 12;
constexpr int kLineHeightDip = 18;
constexpr int kButtonHeightDip = 28;

void Run(std::function<void()> action) { action(); }

}  // namespace

class NoticeOverlay::SurfaceDelegate final : public CefPanelDelegate {
  public:
    CefSize GetPreferredSize(CefRefPtr<CefView>) override {
        return CefSize(kContentWidthDip, kContentHeightDip);
    }

  private:
    IMPLEMENT_REFCOUNTING(SurfaceDelegate);
};

class NoticeOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(std::function<void()> dismiss) : dismiss_(std::move(dismiss)) {}
    void Detach() { dismiss_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton>) override {
        CEF_REQUIRE_UI_THREAD();
        if (dismiss_) {
            CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&Run, dismiss_)));
        }
    }

  private:
    std::function<void()> dismiss_;
    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

NoticeOverlay::NoticeOverlay(CefRefPtr<CefWindow> window, ChromeTokens tokens,
                             const std::string& title, const std::string& detail,
                             std::function<void()> dismiss)
    : window_(std::move(window)) {
    CEF_REQUIRE_UI_THREAD();
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens);
    const ArgbColor well = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kQueryWell, tokens);
    CefRefPtr<CefPanel> panel = CefPanel::CreatePanel(new SurfaceDelegate());
    CefBoxLayoutSettings column;
    column.inside_border_insets = CefInsets(kInsetDip, kInsetDip, kInsetDip, kInsetDip);
    column.between_child_spacing = tokens.spacing_1_dip;
    column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    panel->SetToBoxLayout(column);
    panel->SetBackgroundColor(surface.argb);

    button_delegate_ = new ButtonDelegate(std::move(dismiss));
    const auto add_line = [&](const std::string& words, const char* font, ArgbColor color) {
        CefRefPtr<CefLabelButton> line = CefLabelButton::CreateLabelButton(button_delegate_, words);
        line->SetAccessibleName(words);
        line->SetFocusable(false);
        line->SetEnabled(false);
        line->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        line->SetMaximumSize(CefSize(0, kLineHeightDip));
        line->SetFontList(font);
        line->SetBackgroundColor(surface.argb);
        line->SetTextColor(CEF_BUTTON_STATE_DISABLED, color.argb);
        panel->AddChildView(line);
    };
    add_line(title, "Geist, Medium 13px", tokens.text);
    add_line(detail, "Geist, 13px", tokens.text_secondary);
    CefRefPtr<CefLabelButton> ok = CefLabelButton::CreateLabelButton(button_delegate_, "OK");
    ok->SetAccessibleName("OK");
    ok->SetFocusable(false);
    ok->SetMinimumSize(CefSize(0, kButtonHeightDip));
    ok->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
    ok->SetFontList("Geist, Medium 12px");
    ok->SetBackgroundColor(well.argb);
    ok->SetEnabledTextColors(tokens.text.argb);
    panel->AddChildView(ok);

    overlay_root_ = card_.Wrap(panel, tokens);
    card_.SetContentSize(kContentWidthDip, kContentHeightDip);
    if (window_ == nullptr) {
        return;
    }
    overlay_.Adopt(window_->AddOverlayView(overlay_root_, CEF_DOCKING_MODE_CUSTOM,
                                           /*can_activate=*/false));
    if (overlay_.has_overlay()) {
        UpdateBounds();
        overlay_.get()->SetVisible(true);
    }
}

NoticeOverlay::~NoticeOverlay() {
    button_delegate_->Detach();
    overlay_.DestroyNow();
}

void NoticeOverlay::UpdateBounds() {
    CEF_REQUIRE_UI_THREAD();
    if (window_ == nullptr || !overlay_.has_overlay()) {
        return;
    }
    const int window_width = window_->GetBounds().width;
    const int width = std::max(0, std::min(kContentWidthDip, window_width - 2 * kInsetDip));
    card_.SetContentSize(width, kContentHeightDip);
    overlay_.get()->SetBounds(OverlayCard::OverlayBoundsForContent(
        CefRect((window_width - width) / 2, kTopDip, width, kContentHeightDip)));
}

}  // namespace island
