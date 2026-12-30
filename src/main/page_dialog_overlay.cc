#include "page_dialog_overlay.h"

#include <algorithm>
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
#include "native_handle.h"
#include "search_palette_model.h"

namespace island {
namespace {

constexpr int kInsetDip = 12;
constexpr int kLineHeightDip = 18;
constexpr int kRowHeightDip = 28;
constexpr int kRowGapDip = 8;
// A label button pads its own text, which its preferred size leaves out here.
constexpr int kTitlePaddingDip = 16;
constexpr int kButtonWidthDip = 76;
constexpr int kEnterKey = 0x0D;
constexpr int kEscapeKey = 0x1B;
constexpr int kTabKey = 0x09;

// kTitle and kLine are the text lines, which are buttons too.
enum ButtonId { kOk = 1, kCancel, kStop, kTitle = 100, kLine };
enum FieldId { kName = 4, kSecret };

}  // namespace

class PageDialogOverlay::SurfaceDelegate final : public CefPanelDelegate {
  public:
    SurfaceDelegate(CefSize size, ArgbColor surface) : size_(size), surface_(surface) {}
    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return size_; }
    void OnThemeChanged(CefRefPtr<CefView> view) override {
        view->SetBackgroundColor(surface_.argb);
    }

  private:
    CefSize size_;
    ArgbColor surface_;
    IMPLEMENT_REFCOUNTING(SurfaceDelegate);
};

class PageDialogOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(PageDialogOverlay* overlay) : overlay_(overlay) {}
    void Detach() { overlay_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr) {
            overlay_->Answer(button->GetID() == kOk, button->GetID() == kStop);
        }
    }

    // A theme signal drops a view's own colors, and a card can outlive one.
    void OnThemeChanged(CefRefPtr<CefView> view) override {
        if (overlay_ != nullptr && view->AsButton() != nullptr) {
            overlay_->Paint(view->AsButton()->AsLabelButton());
        }
    }

  private:
    PageDialogOverlay* overlay_;
    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

class PageDialogOverlay::FieldDelegate final : public CefTextfieldDelegate {
  public:
    explicit FieldDelegate(PageDialogOverlay* overlay) : overlay_(overlay) {}
    void Detach() { overlay_ = nullptr; }

    // The sign-in fields have their own background, which a theme signal drops.
    void OnThemeChanged(CefRefPtr<CefView> view) override {
        if (overlay_ != nullptr && (view->GetID() == kName || view->GetID() == kSecret)) {
            view->SetBackgroundColor(PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kQueryWell,
                                                                 overlay_->tokens_)
                                         .argb);
        }
    }

    bool OnKeyEvent(CefRefPtr<CefTextfield> field, const CefKeyEvent& event) override {
        CEF_REQUIRE_UI_THREAD();
        const int key = event.windows_key_code;
        // Two fields: Tab goes to the other one and never leaves the card.
        if (overlay_ != nullptr && event.type == KEYEVENT_RAWKEYDOWN && key == kTabKey &&
            overlay_->secret_ != nullptr) {
            (field->GetID() == kName ? overlay_->secret_ : overlay_->field_)->RequestFocus();
            return true;
        }
        if (overlay_ == nullptr || event.type != KEYEVENT_RAWKEYDOWN ||
            (key != kEnterKey && key != kEscapeKey)) {
            return false;
        }
        overlay_->Answer(key == kEnterKey, /*stop=*/false);
        return true;
    }

  private:
    PageDialogOverlay* overlay_;
    IMPLEMENT_REFCOUNTING(FieldDelegate);
};

void PageDialogOverlay::Paint(CefRefPtr<CefLabelButton> button) {
    if (button == nullptr) {
        return;
    }
    const int id = button->GetID();
    const bool line = id == kTitle || id == kLine;
    const ArgbColor background = PaletteSurfaceRoleForTokens(
        line ? PaletteSurfaceSlot::kPanel : PaletteSurfaceSlot::kQueryWell, tokens_);
    button->SetBackgroundColor(background.argb);
    if (line) {
        const ArgbColor color = id == kTitle ? tokens_.text : tokens_.text_secondary;
        button->SetTextColor(CEF_BUTTON_STATE_DISABLED, color.argb);
    } else {
        button->SetEnabledTextColors(tokens_.text.argb);
        // A card that takes keys draws its buttons as disabled until it has them.
        button->SetTextColor(CEF_BUTTON_STATE_DISABLED, tokens_.text.argb);
    }
}

PageDialogOverlay::PageDialogOverlay(PageDialogHost& host, CefRefPtr<CefWindow> window,
                                     ChromeTokens tokens, int browser, const PageDialog& dialog,
                                     bool take_keyboard)
    : host_(&host),
      window_(std::move(window)),
      tokens_(tokens),
      browser_(browser),
      serial_(dialog.serial) {
    CEF_REQUIRE_UI_THREAD();
    const PageDialogText text = MakePageDialogText(dialog);
    const bool prompt = dialog.kind == PageDialogKind::kPrompt;
    const bool password = dialog.kind == PageDialogKind::kPassword;
    const bool typed = prompt || password;
    // What had the keyboard, to give it back when the card may not take it.
    const CefRefPtr<CefView> focused = window_ != nullptr ? window_->GetFocusedView() : nullptr;
    const int lines = 1 + static_cast<int>(text.lines.size());
    // A text field is taller than a row, so each takes a row and a gap, with one more gap above it.
    const int fields = password ? 2 : prompt ? 1 : 0;
    height_ = 2 * kInsetDip + lines * kLineHeightDip + kRowGapDip + kRowHeightDip +
              fields * (2 * kRowGapDip + kRowHeightDip);

    const ArgbColor surface = PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kPanel, tokens_);
    surface_delegate_ = new SurfaceDelegate(CefSize(kContentWidthDip, height_), surface);
    CefRefPtr<CefPanel> panel = CefPanel::CreatePanel(surface_delegate_);
    CefBoxLayoutSettings column;
    column.horizontal = static_cast<int>(false);
    column.inside_border_insets = CefInsets(kInsetDip, kInsetDip, kInsetDip, kInsetDip);
    column.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    panel->SetToBoxLayout(column);
    panel->SetBackgroundColor(surface.argb);

    button_delegate_ = new ButtonDelegate(this);
    const auto add_line = [&](ButtonId id, const std::string& words, const char* font) {
        CefRefPtr<CefLabelButton> line = CefLabelButton::CreateLabelButton(button_delegate_, words);
        line->SetID(id);
        line->SetAccessibleName(words);
        line->SetFocusable(false);
        line->SetEnabled(false);
        line->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        line->SetMinimumSize(CefSize(0, kLineHeightDip));
        line->SetMaximumSize(CefSize(0, kLineHeightDip));
        line->SetFontList(font);
        Paint(line);
        panel->AddChildView(line);
        return line;
    };
    // The title is measured in its own font.
    const CefRefPtr<CefLabelButton> title =
        add_line(kTitle, text.title, "Geist, Medium 13px");
    const int window_width = window_ != nullptr ? window_->GetBounds().width : 0;
    const int room = std::min(kContentWidthDip, std::max(0, window_width - 2 * kInsetDip)) -
                     2 * kInsetDip - kTitlePaddingDip;
    if (window_ != nullptr) {
        title->SetMaximumSize(CefSize(0, 0));
        const std::string fitted = FitTitle(text.title, [&](const std::string& words) {
            title->SetText(words);
            return title->GetPreferredSize().width <= room;
        });
        title->SetText(fitted);
        title->SetAccessibleName(text.title);
        title->SetMaximumSize(CefSize(0, kLineHeightDip));
    }
    for (const std::string& line : text.lines) {
        add_line(kLine, line, "Geist, 13px");
    }
    const auto add_gap = [&] {
        CefRefPtr<CefPanel> gap = CefPanel::CreatePanel(
            new SurfaceDelegate(CefSize(kContentWidthDip - 2 * kInsetDip, kRowGapDip), surface));
        gap->SetBackgroundColor(surface.argb);
        panel->AddChildView(gap);
    };
    if (prompt) {
        add_gap();
        field_delegate_ = new FieldDelegate(this);
        field_ = CefTextfield::CreateTextfield(field_delegate_);
        field_->SetAccessibleName("Answer");
        field_->SetFontList("Geist, 13px");
        field_->SetText(dialog.default_prompt);
        panel->AddChildView(field_);
    }
    if (password) {
        const ArgbColor well =
            PaletteSurfaceRoleForTokens(PaletteSurfaceSlot::kQueryWell, tokens_);
        field_delegate_ = new FieldDelegate(this);
        const auto add_field = [&](FieldId id, const char* name, bool hidden) {
            CefRefPtr<CefTextfield> field = CefTextfield::CreateTextfield(field_delegate_);
            field->SetID(id);
            field->SetAccessibleName(name);
            field->SetPlaceholderText(name);
            field->SetPasswordInput(hidden);
            field->SetFontList("Geist, 13px");
            field->SetBackgroundColor(well.argb);
            panel->AddChildView(field);
            return field;
        };
        add_gap();
        field_ = add_field(kName, "Name", false);
        add_gap();
        secret_ = add_field(kSecret, "Password", true);
    }

    CefRefPtr<CefPanel> actions = CefPanel::CreatePanel(
        new SurfaceDelegate(CefSize(kContentWidthDip - 2 * kInsetDip, kRowGapDip + kRowHeightDip),
                            surface));
    CefBoxLayoutSettings row;
    row.horizontal = static_cast<int>(true);
    row.between_child_spacing = tokens_.spacing_2_dip;
    row.inside_border_insets = CefInsets(kRowGapDip, 0, 0, 0);
    row.main_axis_alignment = CEF_AXIS_ALIGNMENT_END;
    actions->SetToBoxLayout(row);
    actions->SetBackgroundColor(surface.argb);
    const auto add_button = [&](ButtonId id, const std::string& words) {
        CefRefPtr<CefLabelButton> button =
            CefLabelButton::CreateLabelButton(button_delegate_, words);
        button->SetID(id);
        button->SetAccessibleName(words);
        button->SetFocusable(false);
        button->SetMinimumSize(CefSize(kButtonWidthDip, kRowHeightDip));
        button->SetInkDropEnabled(true);
        button->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
        button->SetFontList("Geist, Medium 12px");
        Paint(button);
        actions->AddChildView(button);
    };
    if (dialog.can_stop) {
        add_button(kStop, "Stop this page\xE2\x80\x99s dialogs");
    }
    if (!text.cancel.empty()) {
        add_button(kCancel, text.cancel);
    }
    add_button(kOk, text.confirm);
    panel->AddChildView(actions);

    overlay_root_ = card_.Wrap(panel, tokens_);
    card_.SetContentSize(kContentWidthDip, height_);
    if (window_ == nullptr) {
        return;
    }
    overlay_.Adopt(window_->AddOverlayView(overlay_root_, CEF_DOCKING_MODE_CUSTOM,
                                           /*can_activate=*/typed));
    if (!overlay_.has_overlay()) {
        return;
    }
    gate_.Start(std::chrono::steady_clock::now());
    UpdateBounds();
    overlay_.get()->SetVisible(true);
    // The window drops presses while a card is open, so they are read before it does.
    if (void* handle = NativeHandlePointer(window_->GetWindowHandle());
        field_ != nullptr && handle != nullptr) {
        mouse_monitor_ = std::make_unique<MouseDownMonitor>(
            handle, [this](bool in_view, CefPoint point, bool primary) {
                const CefRect& card = content_bounds_;
                const bool on_card = point.x >= card.x && point.x < card.x + card.width &&
                                     point.y >= card.y && point.y < card.y + card.height;
                if (host_ != nullptr && in_view && primary && !on_card) {
                    host_->OnPageDialogPressOutside(point);
                }
            });
    }
    if (field_ != nullptr && take_keyboard) {
        field_->RequestFocus();
        field_->SelectAll(/*reversed=*/false);
    } else if (typed && !take_keyboard && focused != nullptr) {
        focused->RequestFocus();  // showing the card may have moved it
    }
}

PageDialogOverlay::~PageDialogOverlay() { Detach(); }

void PageDialogOverlay::Answer(bool ok, bool stop) {
    // A click or key already on its way when the card appeared does not count.
    if (host_ == nullptr || !gate_.Press(std::chrono::steady_clock::now())) {
        return;
    }
    std::string input;
    if (field_ != nullptr && ok) {
        input = field_->GetText().ToString();
        if (secret_ != nullptr) {
            input += '\n' + secret_->GetText().ToString();
        }
    }
    host_->OnPageDialogAnswered(browser_, serial_, ok, std::move(input), stop);
}

bool PageDialogOverlay::has_keyboard() const {
    return (field_ != nullptr && field_->HasFocus()) || (secret_ != nullptr && secret_->HasFocus());
}

void PageDialogOverlay::UpdateBounds() {
    CEF_REQUIRE_UI_THREAD();
    if (window_ == nullptr || !overlay_.has_overlay()) {
        return;
    }
    const int window_width = window_->GetBounds().width;
    const int width = std::max(0, std::min(kContentWidthDip, window_width - 2 * kInsetDip));
    card_.SetContentSize(width, height_);
    content_bounds_ = CefRect((window_width - width) / 2, kTopDip, width, height_);
    overlay_.get()->SetBounds(OverlayCard::OverlayBoundsForContent(content_bounds_));
}

void PageDialogOverlay::Detach() {
    CEF_REQUIRE_UI_THREAD();
    if (host_ == nullptr) {
        return;
    }
    host_ = nullptr;
    mouse_monitor_.reset();
    button_delegate_->Detach();
    if (field_delegate_ != nullptr) {
        field_delegate_->Detach();
    }
    overlay_.DestroyNow();
    window_ = nullptr;
}

}  // namespace island
