#include "permission_card_overlay.h"

#include <algorithm>
#include <utility>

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

// The end of a host names its owner, so a long one loses its start.
constexpr std::size_t kMaxSiteBytes = 40;
constexpr int kInsetDip = 12;
constexpr int kLineHeightDip = 18;
constexpr int kButtonHeightDip = 28;
constexpr int kButtonWidthDip = 76;

}  // namespace

PermissionCardText MakePermissionCardText(std::string_view origin,
                                          const std::vector<PermissionKind>& kinds,
                                          bool camera_blocked_by_system,
                                          bool microphone_blocked_by_system) {
    constexpr std::string_view kHttps = "https://";
    if (origin.starts_with(kHttps)) {
        origin.remove_prefix(kHttps.size());
    }
    PermissionCardText text;
    text.site = origin.size() <= kMaxSiteBytes
                    ? std::string(origin)
                    : "…" + std::string(origin.substr(origin.size() - kMaxSiteBytes));

    const bool camera = std::ranges::find(kinds, PermissionKind::kCamera) != kinds.end();
    const bool microphone = std::ranges::find(kinds, PermissionKind::kMicrophone) != kinds.end();
    text.wants = camera && microphone ? "wants to use your camera and microphone"
                 : camera             ? "wants to use your camera"
                                      : "wants to use your microphone";

    const bool camera_blocked = camera && camera_blocked_by_system;
    const bool microphone_blocked = microphone && microphone_blocked_by_system;
    if (camera_blocked && microphone_blocked) {
        text.note = "macOS blocks the camera and microphone.";
    } else if (camera_blocked) {
        text.note = "macOS blocks the camera for Island.";
    } else if (microphone_blocked) {
        text.note = "macOS blocks the microphone for Island.";
    }
    return text;
}

class PermissionCardOverlay::SurfaceDelegate final : public CefPanelDelegate {
  public:
    SurfaceDelegate(PermissionCardOverlay* overlay, CefSize preferred_size)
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
    PermissionCardOverlay* overlay_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(SurfaceDelegate);
};

class PermissionCardOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(PermissionCardOverlay* overlay) : overlay_(overlay) {}

    void Detach() { overlay_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ == nullptr || overlay_->host_ == nullptr ||
            !overlay_->gate_.Press(std::chrono::steady_clock::now())) {
            return;
        }
        // The host answers after this press returns: answering hides the card that owns it.
        switch (static_cast<ChromeViewId>(button->GetID())) {
            case ChromeViewId::kPermissionCardAllow:
                overlay_->host_->OnPermissionChosen(overlay_->number_, true);
                return;
            case ChromeViewId::kPermissionCardBlock:
                overlay_->host_->OnPermissionChosen(overlay_->number_, false);
                return;
            case ChromeViewId::kPermissionCardNotNow:
                overlay_->host_->OnPermissionCardClosed(overlay_->number_);
                return;
            default:
                return;
        }
    }

  private:
    PermissionCardOverlay* overlay_;

    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

DipRect PermissionCardOverlay::CardBounds(const DipRect& anchor, bool has_note) noexcept {
    return {.x = anchor.x + kAnchorInsetDip,
            .y = anchor.y + kAnchorInsetDip,
            .width = std::max(0, std::min(kContentWidthDip, anchor.width - 2 * kAnchorInsetDip)),
            .height = kContentHeightDip + (has_note ? kNoteHeightDip : 0)};
}

PermissionCardOverlay::PermissionCardOverlay(PermissionCardHost& host, CefRefPtr<CefWindow> window,
                                             ChromeTokens tokens)
    : host_(&host), window_(std::move(window)), tokens_(tokens) {
    CEF_REQUIRE_UI_THREAD();
    BuildViews();
    ApplyColors();
}

PermissionCardOverlay::~PermissionCardOverlay() { Detach(); }

void PermissionCardOverlay::BuildViews() {
    panel_delegate_ = new SurfaceDelegate(this, CefSize(kContentWidthDip, kContentHeightDip));
    panel_ = CefPanel::CreatePanel(panel_delegate_);
    panel_->SetID(static_cast<int>(ChromeViewId::kPermissionCard));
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
    site_ = add_line("Geist, Medium 13px");
    wants_ = add_line("Geist, 13px");
    note_ = add_line("Geist, 12px");
    note_action_ = add_line("Geist, 12px");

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
    close_ = add_button(ChromeViewId::kPermissionCardNotNow, "Not now", "Not now");
    block_ = add_button(ChromeViewId::kPermissionCardBlock, "Block", "Block this site");
    allow_ = add_button(ChromeViewId::kPermissionCardAllow, "Allow", "Allow this site");
    panel_->AddChildView(actions_);

    overlay_root_ = card_.Wrap(panel_, tokens_);
    card_.SetContentSize(kContentWidthDip, kContentHeightDip);
}

void PermissionCardOverlay::Show(std::uint64_t number, const PermissionCardText& text,
                                 const CefRect& anchor) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr) {
        return;
    }
    number_ = number;
    gate_.Start(std::chrono::steady_clock::now());
    site_->SetText(text.site);
    wants_->SetText(text.wants);
    has_note_ = !text.note.empty();
    note_->SetText(text.note);
    note_action_->SetText(has_note_ ? "Turn it on in System Settings." : "");
    note_->SetVisible(has_note_);
    note_action_->SetVisible(has_note_);
    panel_delegate_->SetPreferredSize(
        CefSize(kContentWidthDip, kContentHeightDip + (has_note_ ? kNoteHeightDip : 0)));
    site_->SetAccessibleName(text.site);
    wants_->SetAccessibleName(text.wants);
    if (overlay_lifetime_.Show() == OverlayStep::kCreate) {
        // Not activatable: showing an activatable overlay takes the keyboard from whatever the
        // person is typing in, and a page decides when this one appears.
        overlay_.Adopt(window_->AddOverlayView(overlay_root_, CEF_DOCKING_MODE_CUSTOM,
                                               /*can_activate=*/false));
    }
    if (!overlay_.has_overlay()) {
        return;
    }
    UpdateBounds(anchor);
    overlay_.get()->SetVisible(true);
    visible_ = true;
}

void PermissionCardOverlay::Hide() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    if (overlay_lifetime_.Hide() == OverlayStep::kDestroy) {
        overlay_.Release();
    }
    visible_ = false;
}

void PermissionCardOverlay::UpdateBounds(const CefRect& anchor) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || !overlay_.has_overlay()) {
        return;
    }
    const DipRect card = CardBounds(
        {.x = anchor.x, .y = anchor.y, .width = anchor.width, .height = anchor.height}, has_note_);
    gate_.Place(card, std::chrono::steady_clock::now());
    card_.SetContentSize(card.width, card.height);
    overlay_.get()->SetBounds(
        OverlayCard::OverlayBoundsForContent(CefRect(card.x, card.y, card.width, card.height)));
}

void PermissionCardOverlay::ApplyTheme(ChromeTokens tokens) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    tokens_ = tokens;
    card_.Apply(tokens_);
    ApplyColors();
}

void PermissionCardOverlay::Detach() {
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

void PermissionCardOverlay::ApplyColors() {
    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    const ArgbColor well = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kQueryWell, tokens_);
    panel_->SetBackgroundColor(surface.argb);
    actions_->SetBackgroundColor(surface.argb);
    const auto paint_line = [&](const CefRefPtr<CefLabelButton>& line, ArgbColor color) {
        line->SetBackgroundColor(surface.argb);
        line->SetEnabledTextColors(color.argb);
        line->SetTextColor(CEF_BUTTON_STATE_DISABLED, color.argb);
    };
    paint_line(site_, tokens_.text);
    paint_line(wants_, tokens_.text_secondary);
    paint_line(note_, tokens_.text_secondary);
    paint_line(note_action_, tokens_.text_secondary);
    for (const CefRefPtr<CefLabelButton>& button : {close_, block_, allow_}) {
        button->SetBackgroundColor(well.argb);
        button->SetEnabledTextColors(tokens_.text.argb);
    }
}

}  // namespace island
