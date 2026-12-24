#include "site_card_overlay.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "browser_chrome.h"
#include "include/views/cef_box_layout.h"
#include "include/views/cef_button_delegate.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_panel_delegate.h"
#include "include/views/cef_textfield.h"
#include "include/views/cef_textfield_delegate.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_helpers.h"
#include "search_palette_model.h"

namespace island {
namespace {

constexpr int kInsetDip = 12;
constexpr int kLineHeightDip = 18;
constexpr int kFieldHeightDip = 28;
constexpr int kButtonHeightDip = 28;
constexpr int kButtonWidthDip = 76;
constexpr int kReturnKeyCode = 0x0D;
constexpr int kEscapeKeyCode = 0x1B;
constexpr int kTabKeyCode = 0x09;

}  // namespace

class SiteCardOverlay::SurfaceDelegate final : public CefPanelDelegate {
  public:
    SurfaceDelegate(SiteCardOverlay* overlay, CefSize preferred_size)
        : overlay_(overlay), preferred_size_(preferred_size) {}

    void Detach() { overlay_ = nullptr; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return preferred_size_; }

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (overlay_ != nullptr) {
            overlay_->ApplyColors();
        }
    }

  private:
    SiteCardOverlay* overlay_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(SurfaceDelegate);
};

class SiteCardOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(SiteCardOverlay* overlay) : overlay_(overlay) {}

    void Detach() { overlay_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ == nullptr) {
            return;
        }
        if (static_cast<ChromeViewId>(button->GetID()) == ChromeViewId::kSiteCardConfirm) {
            overlay_->Confirm();
        } else {
            overlay_->Cancel();
        }
    }

  private:
    SiteCardOverlay* overlay_;

    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

class SiteCardOverlay::FieldDelegate final : public CefTextfieldDelegate {
  public:
    explicit FieldDelegate(SiteCardOverlay* overlay) : overlay_(overlay) {}

    void Detach() { overlay_ = nullptr; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override {
        return CefSize(kContentWidthDip - 2 * kInsetDip, kFieldHeightDip);
    }

    bool OnKeyEvent(CefRefPtr<CefTextfield> field, const CefKeyEvent& event) override {
        CEF_REQUIRE_UI_THREAD();
        return overlay_ != nullptr && overlay_->HandleFieldKey(field->GetID(), event);
    }

  private:
    SiteCardOverlay* overlay_;

    IMPLEMENT_REFCOUNTING(FieldDelegate);
};

SiteCardOverlay::SiteCardOverlay(SiteCardHost& host, CefRefPtr<CefWindow> window,
                                 ChromeTokens tokens)
    : host_(&host), window_(std::move(window)), tokens_(tokens) {
    CEF_REQUIRE_UI_THREAD();
}

SiteCardOverlay::~SiteCardOverlay() { Detach(); }

void SiteCardOverlay::BuildViews(const SiteRequest& request) {
    password_card_ = request.kind == SiteRequest::Kind::kPassword;
    const SiteCardText text = MakeSiteCardText(request);

    panel_delegate_ = new SurfaceDelegate(this, CefSize(kContentWidthDip, height()));
    panel_ = CefPanel::CreatePanel(panel_delegate_);
    panel_->SetID(static_cast<int>(ChromeViewId::kSiteCard));
    CefBoxLayoutSettings column;
    column.horizontal = static_cast<int>(false);
    column.between_child_spacing = 4;
    column.inside_border_insets = CefInsets(kInsetDip, kInsetDip, kInsetDip, kInsetDip);
    column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    panel_->SetToBoxLayout(column);

    button_delegate_ = new ButtonDelegate(this);
    const auto add_line = [this](const char* font, const std::string& words) {
        CefRefPtr<CefLabelButton> line = CefLabelButton::CreateLabelButton(button_delegate_, words);
        line->SetAccessibleName(words);
        line->SetFocusable(false);
        line->SetEnabled(false);
        line->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        line->SetMinimumSize(CefSize(0, kLineHeightDip));
        line->SetMaximumSize(CefSize(0, kLineHeightDip));
        line->SetFontList(font);
        panel_->AddChildView(line);
        return line;
    };
    title_ = add_line("Geist, Medium 13px", text.title);
    detail_ = add_line("Geist, 13px", text.detail);
    warning_ = add_line("Geist, 12px", text.warning);

    if (password_card_) {
        field_delegate_ = new FieldDelegate(this);
        const auto add_field = [this](ChromeViewId id, const char* name, bool secret) {
            CefRefPtr<CefTextfield> field = CefTextfield::CreateTextfield(field_delegate_);
            field->SetID(static_cast<int>(id));
            field->SetAccessibleName(name);
            field->SetPlaceholderText(name);
            field->SetPasswordInput(secret);
            field->SetFocusable(true);
            field->SetFontList("Geist, 13px");
            panel_->AddChildView(field);
            return field;
        };
        username_ = add_field(ChromeViewId::kSiteCardUsername, "Name", false);
        password_ = add_field(ChromeViewId::kSiteCardPassword, "Password", true);
    }

    actions_delegate_ = new SurfaceDelegate(
        this, CefSize(kContentWidthDip - 2 * kInsetDip, kButtonHeightDip + tokens_.spacing_2_dip));
    actions_ = CefPanel::CreatePanel(actions_delegate_);
    CefBoxLayoutSettings row;
    row.horizontal = static_cast<int>(true);
    row.between_child_spacing = tokens_.spacing_2_dip;
    row.inside_border_insets = CefInsets(tokens_.spacing_2_dip, 0, 0, 0);
    row.main_axis_alignment = CEF_AXIS_ALIGNMENT_END;
    actions_->SetToBoxLayout(row);
    const auto add_button = [this](ChromeViewId id, const std::string& words) {
        CefRefPtr<CefLabelButton> button =
            CefLabelButton::CreateLabelButton(button_delegate_, words);
        button->SetID(static_cast<int>(id));
        button->SetAccessibleName(words);
        button->SetFocusable(false);
        button->SetMinimumSize(CefSize(kButtonWidthDip, kButtonHeightDip));
        button->SetInkDropEnabled(true);
        button->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
        button->SetFontList("Geist, Medium 12px");
        actions_->AddChildView(button);
        return button;
    };
    cancel_ = add_button(ChromeViewId::kSiteCardCancel, "Cancel");
    confirm_ = add_button(ChromeViewId::kSiteCardConfirm, text.confirm);
    panel_->AddChildView(actions_);

    overlay_root_ = card_.Wrap(panel_, tokens_);
    card_.SetContentSize(kContentWidthDip, height());
    ApplyColors();
}

bool SiteCardOverlay::Show(const SiteRequest& request) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr) {
        return false;
    }
    Hide();
    // Each question gets fresh views: nothing typed for one site can reach another.
    BuildViews(request);
    gate_.Start(std::chrono::steady_clock::now());
    if (overlay_lifetime_.Show() == OverlayStep::kCreate) {
        overlay_.Adopt(window_->AddOverlayView(overlay_root_, CEF_DOCKING_MODE_CUSTOM,
                                               /*can_activate=*/password_card_));
    }
    if (!overlay_.has_overlay()) {
        Hide();
        return false;
    }
    visible_ = true;
    UpdateBounds();
    overlay_.get()->SetVisible(true);
    if (password_card_) {
        username_->RequestFocus();
    }
    return true;
}

void SiteCardOverlay::Hide() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || !visible_) {
        return;
    }
    if (password_ != nullptr) {
        password_->SetText("");
    }
    if (overlay_lifetime_.Hide() == OverlayStep::kDestroy) {
        overlay_.Release();
    }
    panel_delegate_->Detach();
    actions_delegate_->Detach();
    button_delegate_->Detach();
    if (field_delegate_ != nullptr) {
        field_delegate_->Detach();
    }
    username_ = nullptr;
    password_ = nullptr;
    visible_ = false;
}

void SiteCardOverlay::UpdateBounds() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr || !overlay_.has_overlay() || !visible_) {
        return;
    }
    const int window_width = window_->GetBounds().width;
    const int width = std::max(0, std::min(kContentWidthDip, window_width - 2 * kInsetDip));
    card_.SetContentSize(width, height());
    overlay_.get()->SetBounds(OverlayCard::OverlayBoundsForContent(
        CefRect((window_width - width) / 2, kTopDip, width, height())));
}

void SiteCardOverlay::ApplyTheme(ChromeTokens tokens) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    tokens_ = tokens;
    if (visible_) {
        card_.Apply(tokens_);
        ApplyColors();
    }
}

void SiteCardOverlay::Detach() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    Hide();
    detached_ = true;
    host_ = nullptr;
    static_cast<void>(overlay_lifetime_.Detach());
    overlay_.DestroyNow();
    window_ = nullptr;
}

void SiteCardOverlay::Confirm() {
    if (host_ == nullptr || !gate_.Press(std::chrono::steady_clock::now())) {
        return;
    }
    SiteAnswer answer{.confirmed = true};
    if (password_card_) {
        answer.username = username_->GetText().ToString();
        answer.password = password_->GetText().ToString();
    }
    host_->OnSiteCardAnswered(answer);
}

void SiteCardOverlay::Cancel() {
    if (host_ != nullptr) {
        host_->OnSiteCardAnswered({});
    }
}

bool SiteCardOverlay::HandleFieldKey(int field_id, const CefKeyEvent& event) {
    if (detached_ || !visible_ || event.type != KEYEVENT_RAWKEYDOWN) {
        return false;
    }
    switch (event.windows_key_code) {
        case kReturnKeyCode:
            Confirm();
            return true;
        case kEscapeKeyCode:
            Cancel();
            return true;
        case kTabKeyCode:
            // Two fields: Tab goes to the other one and never leaves the card.
            (field_id == static_cast<int>(ChromeViewId::kSiteCardUsername) ? password_ : username_)
                ->RequestFocus();
            return true;
        default:
            return false;
    }
}

void SiteCardOverlay::ApplyColors() {
    if (panel_ == nullptr || actions_ == nullptr || confirm_ == nullptr) {
        return;
    }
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
    paint_line(warning_, tokens_.text);
    for (const CefRefPtr<CefTextfield>& field : {username_, password_}) {
        if (field != nullptr) {
            field->SetBackgroundColor(well.argb);
        }
    }
    for (const CefRefPtr<CefLabelButton>& button : {cancel_, confirm_}) {
        button->SetBackgroundColor(well.argb);
        button->SetEnabledTextColors(tokens_.text.argb);
    }
}

}  // namespace island
