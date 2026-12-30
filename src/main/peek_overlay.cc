#include "peek_overlay.h"

#include <algorithm>
#include <string>
#include <utility>

#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_request_context.h"
#include "include/views/cef_box_layout.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_browser_view_delegate.h"
#include "include/views/cef_button_delegate.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_panel_delegate.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_helpers.h"
#include "peek_layout.h"
#include "runtime_style.h"
#include "site_requests.h"

namespace island {
namespace {

constexpr int kTitleBarHeightDip = 36;
constexpr int kAddressMaxChars = 96;
// The title bar's buttons: a 28 DIP toolbar-style row (the same height as the toolbar buttons).
constexpr int kTitleButtonHeightDip = 28;
constexpr int kCloseButtonSizeDip = 28;

[[nodiscard]] bool IsHttpUrl(const std::string& url) {
    return url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0;
}

[[nodiscard]] std::string TruncateAddress(const std::string& url) {
    if (url.size() <= static_cast<std::size_t>(kAddressMaxChars)) {
        return url;
    }
    return url.substr(0, kAddressMaxChars - 1) + "\xE2\x80\xA6";
}

}  // namespace

// Re-asserts the panel's token color: CEF resets custom view colors on theme changes.
class PeekOverlay::PanelDelegate final : public CefPanelDelegate {
  public:
    enum class Role { kContent, kTitleBar };

    PanelDelegate(PeekOverlay* overlay, Role role, CefSize preferred_size)
        : overlay_(overlay), role_(role), preferred_size_(preferred_size) {}

    void Detach() { overlay_ = nullptr; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return preferred_size_; }

    void OnThemeChanged(CefRefPtr<CefView> view) override {
        if (overlay_ == nullptr) {
            return;
        }
        view->SetBackgroundColor(role_ == Role::kContent
                                     ? overlay_->tokens_.surface.argb
                                     : overlay_->tokens_.surface_secondary.argb);
        overlay_->ApplyColors();
    }

  private:
    PeekOverlay* overlay_;
    Role role_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(PanelDelegate);
};

class PeekOverlay::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(PeekOverlay* overlay) : overlay_(overlay) {}

    void Detach() { overlay_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr) {
            overlay_->HandleButton(button->GetID());
        }
    }

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (overlay_ != nullptr) {
            overlay_->ApplyColors();
        }
    }

  private:
    PeekOverlay* overlay_;

    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

// The peek browser's client and view delegate. Popups inside the card load in the card;
// Escape is claimed before the page sees it.
class PeekOverlay::Client final : public CefClient,
                                  public CefLifeSpanHandler,
                                  public CefDisplayHandler,
                                  public CefKeyboardHandler,
                                  public CefRequestHandler,
                                  public CefFocusHandler,
                                  public CefBrowserViewDelegate {
  public:
    explicit Client(PeekOverlay* overlay)
        : overlay_(overlay),
          requests_(overlay->host_->PeekRequestHandler()),
          downloads_(overlay->host_->PeekDownloadHandler()),
          dialogs_(overlay->host_->PeekJSDialogHandler()),
          loads_(overlay->host_->PeekLoadHandler()) {}

    void Detach() { overlay_ = nullptr; }

    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
    CefRefPtr<CefKeyboardHandler> GetKeyboardHandler() override { return this; }
    CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }
    CefRefPtr<CefFocusHandler> GetFocusHandler() override { return this; }

    // A page the card let go of has no window, and CEF crashes if its navigation takes focus.
    bool OnSetFocus(CefRefPtr<CefBrowser>, FocusSource) override { return overlay_ == nullptr; }

    void OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus status,
                                   int error_code, const CefString& error_string) override {
        if (requests_ != nullptr) {
            requests_->OnRenderProcessTerminated(browser, status, error_code, error_string);
        }
    }

    // Runs on the IO thread, so it reads only what was fixed at construction. Only resource
    // requests are passed on: the window's other request callbacks are about its tabs.
    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(
        CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request,
        bool is_navigation, bool is_download, const CefString& request_initiator,
        bool& disable_default_handling) override {
        return requests_ == nullptr ? nullptr
                                    : requests_->GetResourceRequestHandler(
                                          browser, frame, request, is_navigation, is_download,
                                          request_initiator, disable_default_handling);
    }

    bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                        CefRefPtr<CefRequest> request, bool user_gesture,
                        bool is_redirect) override {
        return requests_ != nullptr &&
               requests_->OnBeforeBrowse(browser, frame, request, user_gesture, is_redirect);
    }

    bool GetAuthCredentials(CefRefPtr<CefBrowser> browser, const CefString& origin_url,
                            bool is_proxy, const CefString& host, int port, const CefString& realm,
                            const CefString& scheme, CefRefPtr<CefAuthCallback> callback) override {
        return requests_ != nullptr &&
               requests_->GetAuthCredentials(browser, origin_url, is_proxy, host, port, realm,
                                             scheme, callback);
    }

    // Kept after Detach: a download started in the card goes on and reports after it closed.
    CefRefPtr<CefDownloadHandler> GetDownloadHandler() override { return downloads_; }
    CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() override { return dialogs_; }
    CefRefPtr<CefLoadHandler> GetLoadHandler() override { return loads_; }

    bool OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int,
                       const CefString& target_url, const CefString&, cef_window_open_disposition_t,
                       bool user_gesture, const CefPopupFeatures&, CefWindowInfo&,
                       CefRefPtr<CefClient>&, CefBrowserSettings&, CefRefPtr<CefDictionaryValue>&,
                       bool*) override {
        CEF_REQUIRE_UI_THREAD();
        const std::string url = target_url.ToString();
        // A kept page of a closed card opens nothing.
        if (overlay_ != nullptr && browser != nullptr && IsHttpUrl(url)) {
            browser->GetMainFrame()->LoadURL(url);
        } else if (overlay_ != nullptr && browser != nullptr && user_gesture &&
                   IsAppLinkScheme(url)) {
            overlay_->host_->OnPeekAppLink(browser, frame, url);
        }
        return true;
    }

    void OnTitleChange(CefRefPtr<CefBrowser>, const CefString& title) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr) {
            overlay_->OnPageTitle(title.ToString());
        }
    }

    void OnAddressChange(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame,
                         const CefString& url) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr && frame != nullptr && frame->IsMain()) {
            overlay_->OnPageAddress(url.ToString());
        }
    }

    bool OnPreKeyEvent(CefRefPtr<CefBrowser>, const CefKeyEvent& event, CefEventHandle,
                       bool*) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr && event.type == KEYEVENT_RAWKEYDOWN &&
            event.windows_key_code == kPeekEscapeKeyCode) {
            return overlay_->HandleEscape();
        }
        return false;
    }

    void OnBrowserCreated(CefRefPtr<CefBrowserView>, CefRefPtr<CefBrowser> browser) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr) {
            overlay_->OnBrowserReady(std::move(browser));
        }
    }

    void OnBrowserDestroyed(CefRefPtr<CefBrowserView>, CefRefPtr<CefBrowser> browser) override {
        CEF_REQUIRE_UI_THREAD();
        if (overlay_ != nullptr) {
            overlay_->OnBrowserGone(std::move(browser));
        }
    }

    ChromeToolbarType GetChromeToolbarType(CefRefPtr<CefBrowserView>) override {
        return CEF_CTT_NONE;
    }
    cef_runtime_style_t GetBrowserRuntimeStyle() override { return kIslandRuntimeStyle; }

  private:
    PeekOverlay* overlay_;
    const CefRefPtr<CefRequestHandler> requests_;
    const CefRefPtr<CefDownloadHandler> downloads_;
    const CefRefPtr<CefJSDialogHandler> dialogs_;
    const CefRefPtr<CefLoadHandler> loads_;

    IMPLEMENT_REFCOUNTING(Client);
};

PeekOverlay::PeekOverlay(PeekOverlayHost& host, CefRefPtr<CefWindow> window, ChromeTokens tokens,
                         std::filesystem::path icon_resource_root)
    : host_(&host),
      window_(std::move(window)),
      tokens_(tokens),
      icons_(std::move(icon_resource_root)) {}

PeekOverlay::~PeekOverlay() { Detach(); }

DipRect PeekOverlay::CardBounds(const DipRect& content) noexcept { return PeekCardBounds(content); }

bool PeekOverlay::OwnsBrowser(const CefRefPtr<CefBrowser>& browser) const {
    return browser != nullptr && browser_ != nullptr && browser->IsSame(browser_);
}

void PeekOverlay::Open(const std::string& url, CefRefPtr<CefRequestContext> request_context,
                       const DipRect& content_bounds) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || window_ == nullptr || !IsHttpUrl(url)) {
        return;
    }
    if (state_.open()) {
        // A second link replaces the first: drop the old card without reporting a close.
        state_.Close();
        TearDownViews();
    }
    static_cast<void>(state_.Open(url));
    BuildViews(url, std::move(request_context));
    if (overlay_lifetime_.Show() == OverlayStep::kCreate) {
        // can_activate is true so the page can take keyboard focus. The overlay only exists
        // while the peek is open (see overlay_lifetime.h) and covers just the card.
        overlay_.Adopt(window_->AddOverlayView(card_root_, CEF_DOCKING_MODE_CUSTOM,
                                               /*can_activate=*/true));
    }
    if (!overlay_.has_overlay()) {
        state_.Close();
        TearDownViews();
        return;
    }
    UpdateBounds(content_bounds);
    overlay_.get()->SetVisible(true);
    ApplyColors();
    if (browser_view_ != nullptr) {
        browser_view_->RequestFocus();
    }
}

void PeekOverlay::BuildViews(const std::string& url, CefRefPtr<CefRequestContext> request_context) {
    closing_ = false;
    client_ = new Client(this);
    content_delegate_ = new PanelDelegate(this, PanelDelegate::Role::kContent, CefSize());
    title_delegate_ =
        new PanelDelegate(this, PanelDelegate::Role::kTitleBar, CefSize(0, kTitleBarHeightDip));
    button_delegate_ = new ButtonDelegate(this);

    content_ = CefPanel::CreatePanel(content_delegate_);
    content_->SetID(static_cast<int>(ChromeViewId::kPeekCard));
    CefBoxLayoutSettings column;
    column.horizontal = static_cast<int>(false);
    column.between_child_spacing = 0;
    CefRefPtr<CefBoxLayout> column_layout = content_->SetToBoxLayout(column);

    title_bar_ = CefPanel::CreatePanel(title_delegate_);
    title_bar_->SetID(static_cast<int>(ChromeViewId::kPeekTitleBar));
    CefBoxLayoutSettings row;
    row.horizontal = static_cast<int>(true);
    row.between_child_spacing = tokens_.spacing_2_dip;
    row.inside_border_insets = CefInsets(4, tokens_.spacing_3_dip, 4, tokens_.spacing_2_dip);
    row.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    CefRefPtr<CefBoxLayout> row_layout = title_bar_->SetToBoxLayout(row);

    address_ = CefLabelButton::CreateLabelButton(button_delegate_, TruncateAddress(url));
    address_->SetID(static_cast<int>(ChromeViewId::kPeekAddress));
    address_->SetAccessibleName("Peek address");
    address_->SetFocusable(false);
    address_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    address_->SetMinimumSize(CefSize(tokens_.spacing_6_dip, kTitleBarHeightDip - 8));
    title_bar_->AddChildView(address_);
    row_layout->SetFlexForView(address_, 1);

    // Both buttons are neutral plates (the `fill` token, one step off the title bar, as the
    // address well is) with the native hover and pressed ink and a neutral focus ring (the
    // window's overlay ring, see BrowserWindow::OverlayFocusRingShown). Their icons come from the
    // shared catalog.
    open_as_tab_ = CefLabelButton::CreateLabelButton(button_delegate_, "Open as tab");
    open_as_tab_->SetID(static_cast<int>(ChromeViewId::kPeekOpenAsTab));
    open_as_tab_->SetAccessibleName("Open as tab");
    open_as_tab_->SetTooltipText("Move this page into the current space as a tab");
    open_as_tab_->SetFocusable(true);
    open_as_tab_->SetInkDropEnabled(true);
    open_as_tab_->SetMinimumSize(CefSize(0, kTitleButtonHeightDip));
    title_bar_->AddChildView(open_as_tab_);

    close_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    close_->SetID(static_cast<int>(ChromeViewId::kPeekClose));
    close_->SetAccessibleName("Close Peek");
    close_->SetTooltipText("Close (Esc)");
    close_->SetFocusable(true);
    close_->SetInkDropEnabled(true);
    close_->SetMinimumSize(CefSize(kCloseButtonSizeDip, kCloseButtonSizeDip));
    title_bar_->AddChildView(close_);

    content_->AddChildView(title_bar_);
    browser_view_ = CefBrowserView::CreateBrowserView(client_, CefString(url), CefBrowserSettings(),
                                                      nullptr, std::move(request_context), client_);
    content_->AddChildView(browser_view_);
    column_layout->SetFlexForView(browser_view_, 1);

    card_root_ = card_.Wrap(content_, tokens_);
    content_->SetBackgroundColor(tokens_.surface.argb);
    title_bar_->SetBackgroundColor(tokens_.surface_secondary.argb);
}

void PeekOverlay::TearDownViews() {
    if (client_ != nullptr) {
        client_->Detach();
    }
    const bool destroy = overlay_lifetime_.Hide() == OverlayStep::kDestroy;
    // Order matters: hide the card, take its page out, then release the overlay (which destroys
    // it on the next UI task, because we may be inside the card's own handler).
    if (destroy && overlay_.has_overlay() && overlay_.get()->IsValid()) {
        overlay_.get()->SetVisible(false);
    }
    if (browser_view_ != nullptr) {
        if (content_ != nullptr) {
            content_->RemoveChildView(browser_view_);
        }
        host_->RetirePeekPage(browser_, browser_view_);
    }
    if (destroy) {
        overlay_.Release();
    }
    browser_ = nullptr;
    browser_view_ = nullptr;
    address_ = nullptr;
    open_as_tab_ = nullptr;
    close_ = nullptr;
    title_bar_ = nullptr;
    content_ = nullptr;
    card_root_ = nullptr;
    if (content_delegate_ != nullptr) {
        content_delegate_->Detach();
    }
    if (title_delegate_ != nullptr) {
        title_delegate_->Detach();
    }
    if (button_delegate_ != nullptr) {
        button_delegate_->Detach();
    }
    content_delegate_ = nullptr;
    title_delegate_ = nullptr;
    button_delegate_ = nullptr;
    client_ = nullptr;
}

void PeekOverlay::Close() {
    CEF_REQUIRE_UI_THREAD();
    if (!state_.Close()) {
        return;
    }
    TearDownViews();
    if (!detached_) {
        host_->OnPeekClosed();
    }
}

void PeekOverlay::UpdateBounds(const DipRect& content_bounds) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || !overlay_.has_overlay() || !overlay_.get()->IsValid()) {
        return;
    }
    const DipRect card = CardBounds(content_bounds);
    card_.SetContentSize(card.width, card.height);
    overlay_.get()->SetBounds(
        OverlayCard::OverlayBoundsForContent(CefRect(card.x, card.y, card.width, card.height)));
}

void PeekOverlay::ApplyTheme(ChromeTokens tokens) {
    CEF_REQUIRE_UI_THREAD();
    tokens_ = tokens;
    ApplyColors();
}

void PeekOverlay::ApplyColors() {
    if (content_ == nullptr) {
        return;
    }
    card_.Apply(tokens_);
    content_->SetBackgroundColor(tokens_.surface.argb);
    title_bar_->SetBackgroundColor(tokens_.surface_secondary.argb);
    address_->SetBackgroundColor(tokens_.surface_secondary.argb);
    address_->SetEnabledTextColors(tokens_.text_secondary.argb);
    address_->SetFontList("Geist Mono, 12px");
    open_as_tab_->SetBackgroundColor(tokens_.fill.argb);
    open_as_tab_->SetEnabledTextColors(tokens_.text.argb);
    open_as_tab_->SetFontList("Geist, Medium 13px");
    close_->SetBackgroundColor(tokens_.fill.argb);
    // The "+" is recolored from its alpha mask to the theme text token, so it follows the theme
    // like its label; a fixed tone PNG would stay dark in Native dark. The icon-only close keeps
    // the secondary tone of the find bar's close.
    const std::optional<CefRefPtr<CefImage>> plus =
        icons_.LoadTinted(ChromeIcon::kPlus, tokens_.text, ChromeIconSize::k13);
    if (plus.has_value()) {
        open_as_tab_->SetImage(CEF_BUTTON_STATE_NORMAL, *plus);
    }
    const std::optional<CefRefPtr<CefImage>> close =
        icons_.Load(ChromeIcon::kClose, ChromeIconTone::kSecondary, ChromeIconSize::k13);
    if (close.has_value()) {
        close_->SetImage(CEF_BUTTON_STATE_NORMAL, *close);
    }
}

void PeekOverlay::RefreshAddress() {
    if (address_ != nullptr) {
        address_->SetText(TruncateAddress(state_.url()));
        address_->SetTooltipText(state_.title().empty() ? state_.url() : state_.title());
    }
}

void PeekOverlay::HandleButton(int id) {
    if (id == static_cast<int>(ChromeViewId::kPeekClose)) {
        Close();
    } else if (id == static_cast<int>(ChromeViewId::kPeekOpenAsTab)) {
        std::optional<std::string> url = state_.TakeForTab();
        if (url.has_value()) {
            TearDownViews();
            host_->OnPeekOpenAsTab(std::move(*url));
        }
    }
}

void PeekOverlay::OnBrowserReady(CefRefPtr<CefBrowser> browser) {
    if (state_.open()) {
        browser_ = std::move(browser);
    }
}

void PeekOverlay::OnBrowserGone(CefRefPtr<CefBrowser> browser) {
    if (OwnsBrowser(browser)) {
        browser_ = nullptr;
    }
}

void PeekOverlay::OnPageTitle(const std::string& title) {
    state_.SetTitle(title);
    RefreshAddress();
}

void PeekOverlay::OnPageAddress(const std::string& url) {
    state_.SetUrl(url);
    RefreshAddress();
}

bool PeekOverlay::HandleEscape() {
    if (!state_.HandleKey(kPeekEscapeKeyCode)) {
        return false;
    }
    // HandleKey already cleared the state; finish the teardown the way Close() does.
    TearDownViews();
    if (!detached_) {
        host_->OnPeekClosed();
    }
    return true;
}

void PeekOverlay::Detach() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    detached_ = true;
    state_.Close();
    TearDownViews();
    overlay_.DestroyNow();
}

}  // namespace island
