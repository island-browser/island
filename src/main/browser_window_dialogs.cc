// The questions a page puts to the person, and the page shown for a bad certificate.

#include <utility>
#include <vector>

#include "browser_window.h"
#include "cert_error_page.h"
#include "include/base/cef_callback.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_byte_read_handler.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "include/wrapper/cef_stream_resource_handler.h"

namespace island {
namespace {

class OwnedPage final : public CefBaseRefCounted {
  public:
    explicit OwnedPage(std::string text) : text_(std::move(text)) {}
    [[nodiscard]] const std::string& text() const { return text_; }

  private:
    const std::string text_;
    IMPLEMENT_REFCOUNTING(OwnedPage);
};

void Refuse(CefRefPtr<CefJSDialogCallback> callback) { callback->Continue(false, CefString()); }

void RefuseLater(CefRefPtr<CefJSDialogCallback> callback) {
    if (callback) {
        CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&Refuse, callback)));
    }
}

}  // namespace

bool BrowserWindow::OnJSDialog(CefRefPtr<CefBrowser> browser, const CefString& origin_url,
                               JSDialogType dialog_type, const CefString& message_text,
                               const CefString& default_prompt_text,
                               CefRefPtr<CefJSDialogCallback> callback, bool& suppress_message) {
    CEF_REQUIRE_UI_THREAD();
    // Nobody could answer a dialog of a page that is not shown, and a dialog of CEF's own on a
    // page that is going away is not safe to destroy.
    if (closing_ ||
        (browser != nullptr && retired_browser_ids_.contains(browser->GetIdentifier()))) {
        suppress_message = true;
        return false;
    }
    if (FindTabByBrowser(browser) == nullptr) {
        // CEF shows its own, as for Peek: such a page is emptied before it is destroyed.
        if (browser != nullptr) {
            dialog_browser_ids_.insert(browser->GetIdentifier());
        }
        return false;
    }
    PageDialog dialog;
    dialog.kind = dialog_type == JSDIALOGTYPE_CONFIRM  ? PageDialogKind::kConfirm
                  : dialog_type == JSDIALOGTYPE_PROMPT ? PageDialogKind::kPrompt
                                                       : PageDialogKind::kAlert;
    dialog.origin = origin_url.ToString();
    dialog.message = message_text.ToString();
    dialog.default_prompt = default_prompt_text.ToString();
    CefRefPtr<CefJSDialogCallback> displaced;
    if (!page_dialogs_.Ask(browser->GetIdentifier(), std::move(dialog), callback, &displaced)) {
        suppress_message = true;
        return false;
    }
    RefuseLater(displaced);
    RefreshPageDialog();
    return true;
}

bool BrowserWindow::AskToLeavePage(CefRefPtr<CefBrowser> browser, bool is_reload,
                                   CefRefPtr<CefJSDialogCallback> callback) {
    if (FindTabByBrowser(browser) == nullptr) {
        return false;
    }
    PageDialog dialog;
    dialog.kind = is_reload ? PageDialogKind::kReload : PageDialogKind::kLeave;
    CefRefPtr<CefJSDialogCallback> displaced;
    static_cast<void>(
        page_dialogs_.Ask(browser->GetIdentifier(), std::move(dialog), callback, &displaced));
    RefuseLater(displaced);
    RefreshPageDialog();
    return true;
}

void BrowserWindow::OnResetDialogState(CefRefPtr<CefBrowser> browser) {
    CEF_REQUIRE_UI_THREAD();
    page_dialogs_.Reset(browser->GetIdentifier());
    RefreshPageDialog();
}

// A prompt would take the address field's focus and drop what is typed there, so it waits until
// the edit ends. One already on screen stays.
bool BrowserWindow::PageDialogWaits(const PageDialog& dialog) const {
    return (dialog.kind == PageDialogKind::kPrompt || dialog.kind == PageDialogKind::kPassword) &&
           address_bar_model_.snapshot().mode != AddressBarMode::kResting &&
           (page_dialog_card_ == nullptr || page_dialog_card_->serial() != dialog.serial);
}

std::vector<const Tab*> BrowserWindow::TabsOnScreen() const {
    std::vector<const Tab*> visible{ShownTab()};
    // The other half of a split is on screen too.
    if (!displayed_tabs_.favorite().has_value() && !spaces_.empty() &&
        active_space().split().has_value()) {
        const auto& split = *active_space().split();
        visible.push_back(FindTabById(split.first));
        visible.push_back(FindTabById(split.second));
    }
    return visible;
}

std::optional<int> BrowserWindow::DialogBrowserToShow() const {
    if (closing_ || question_.has_value() || internal_page_.has_value()) {
        return std::nullopt;
    }
    // Peek floats above the page.
    if (peek_ != nullptr && peek_->browser() != nullptr) {
        const PageDialog* dialog = page_dialogs_.Pending(peek_->browser()->GetIdentifier());
        if (dialog != nullptr && !PageDialogWaits(*dialog)) {
            return peek_->browser()->GetIdentifier();
        }
    }
    const std::vector<const Tab*> visible = TabsOnScreen();
    for (const Tab* tab : visible) {
        if (tab == nullptr || tab->browser() == nullptr) {
            continue;
        }
        const PageDialog* dialog = page_dialogs_.Pending(tab->browser()->GetIdentifier());
        if (dialog != nullptr && !PageDialogWaits(*dialog)) {
            return tab->browser()->GetIdentifier();
        }
    }
    return std::nullopt;
}

void BrowserWindow::RefreshPageDialog() {
    const std::optional<int> browser = DialogBrowserToShow();
    const PageDialog* dialog = browser ? page_dialogs_.Pending(*browser) : nullptr;
    if (page_dialog_card_ != nullptr &&
        (dialog == nullptr || page_dialog_card_->serial() != dialog->serial)) {
        page_dialog_card_.reset();
    }
    if (dialog != nullptr && page_dialog_card_ == nullptr && window_ != nullptr) {
        // The address list would lie over the card.
        static_cast<void>(CloseAddressSuggestions());
        CloseDownloadsCard(/*refocus_page=*/false);
        page_dialog_card_ = std::make_unique<PageDialogOverlay>(
            *this, window_, ResolvedTokens(ResolvedChromeTheme()), *browser, *dialog,
            MayPromptTakeKeyboard(*browser));
    }
    SyncPermissionCard();
}

void BrowserWindow::SyncPermissionCard() {
    // A closing window refuses the request; no card may be built on the way out.
    if (closing_ || permissions_ == nullptr || !permissions_->pending()) {
        return;
    }
    if (DialogBrowserToShow().has_value()) {
        if (permission_card_ != nullptr) {
            permission_card_->Hide();
        }
    } else if (permission_card_ == nullptr || !permission_card_->visible()) {
        ShowPermissionCard();
    }
}

// For a prompt and a password card. Island's own fields and pages keep the keyboard, so does
// the other half of a split.
bool BrowserWindow::MayPromptTakeKeyboard(int browser) {
    const CefRefPtr<CefView> focused = window_->GetFocusedView();
    bool asking_page_focused = false;
    const CefRefPtr<CefBrowser> page = CefBrowserHost::GetBrowserByIdentifier(browser);
    const Tab* tab = page != nullptr ? FindTabByBrowser(page) : nullptr;
    if (focused != nullptr && tab != nullptr && tab->browser_view() != nullptr) {
        asking_page_focused = focused->IsSame(tab->browser_view());
    }
    // The Peek card's page is no tab.
    if (focused != nullptr && peek_ != nullptr && peek_->browser() != nullptr &&
        peek_->browser()->GetIdentifier() == browser) {
        const CefRefPtr<CefBrowserView> view = CefBrowserView::GetForBrowser(peek_->browser());
        asking_page_focused = view != nullptr && focused->IsSame(view);
    }
    return MayTakeKeyboard(focused != nullptr, asking_page_focused);
}

// A card with a field is its own window on macOS, where focusing a view in this one does not
// move the keys to it. So this window is activated before the caller focuses its target:
// activating after a field has the focus would end its edit.
void BrowserWindow::TakeKeyboardFromPageCard() {
    if (window_ == nullptr || page_dialog_card_ == nullptr || !page_dialog_card_->has_keyboard()) {
        return;
    }
    window_->Activate();
}

void BrowserWindow::OnPageDialogPressOutside(CefPoint point) {
    // Posted: what follows can remove the card whose monitor is still running.
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::PressedOutsidePageCard,
                                                            CefRefPtr<BrowserWindow>(this), point)));
}

void BrowserWindow::PressedOutsidePageCard(CefPoint point) {
    if (closing_ || window_ == nullptr || chrome_ == nullptr) {
        return;
    }
    // Posted after the press, so a palette, the find bar or Peek that was clicked has the focus
    // by now and the card does not.
    const bool overlay_open = find_bar_open() ||
                              (command_palette_ != nullptr && command_palette_->visible()) ||
                              (search_palette_ != nullptr && search_palette_->visible());
    const bool card_has_keys = page_dialog_card_ != nullptr && page_dialog_card_->has_keyboard();
    const DipRect address = chrome_->AddressBoundsInWindow();
    if (point.x >= address.x && point.x < address.x + address.width && point.y >= address.y &&
        point.y < address.y + address.height) {
        if (card_has_keys || !overlay_open) {
            chrome_->BeginAddressEditing();
        }
        return;
    }
    if (!card_has_keys) {
        return;
    }
    // Activating brings the card's field back as the focused view, so the focus is moved on. A
    // hidden view cannot take it: with the conversation across the window it goes to the panel.
    TakeKeyboardFromPageCard();
    if (full_agent_ && agent_panel_ != nullptr) {
        agent_panel_->Focus();
    } else {
        FocusBrowserView();
    }
}

bool BrowserWindow::ShortcutsSkipPage() {
    if (window_ == nullptr) {
        return false;
    }
    const CefRefPtr<CefView> focused = window_->GetFocusedView();
    return island::ShortcutsSkipPage(page_dialogs_.any(),
                                     focused == nullptr || focused->AsBrowserView() != nullptr);
}

bool BrowserWindow::EscapeAnswersPageDialog() {
    // The close card hides the page's card, and Escape would go to the waiting page.
    if (close_card_asking()) {
        return ShortcutsSkipPage();
    }
    const std::optional<int> browser = DialogBrowserToShow();
    // A page waiting on its own question never hands the key on to the menu.
    return browser.has_value() && window_ != nullptr && MayPromptTakeKeyboard(*browser);
}

void BrowserWindow::OnPageDialogAnswered(int browser, std::uint64_t serial, bool ok,
                                         std::string input, bool stop) {
    // Posted: answering removes the card whose button or field is still running.
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AnswerPageDialog,
                                                            CefRefPtr<BrowserWindow>(this), browser,
                                                            serial, ok, std::move(input), stop)));
}

void BrowserWindow::AnswerPageDialog(int browser, std::uint64_t serial, bool ok, std::string input,
                                     bool stop) {
    CEF_REQUIRE_UI_THREAD();
    // A password card held the keyboard, so it goes back to the page. The others never had it,
    // and the person may be typing in the address field.
    const PageDialog* asked = page_dialogs_.Pending(browser);
    const bool had_keyboard = asked != nullptr && asked->kind == PageDialogKind::kPassword &&
                              page_dialog_card_ != nullptr && page_dialog_card_->has_keyboard();
    static_cast<void>(page_dialogs_.Answer(browser, serial, ok, input, stop));
    RefreshPageDialog();
    if (had_keyboard && !closing_) {
        FocusAttachedContent();
    }
}

bool BrowserWindow::DismissShownPageDialog() {
    const std::optional<int> browser = DialogBrowserToShow();
    if (!browser) {
        return false;
    }
    AnswerPageDialog(*browser, page_dialogs_.Pending(*browser)->serial, false, {}, false);
    return true;
}

void BrowserWindow::ShowCertificateError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                         const std::string& url, int error) {
    {
        const std::lock_guard<std::mutex> lock(cert_pages_mutex_);
        // A page for this address still unused means the last load did not take it: loading
        // again could loop.
        const auto unused = cert_pages_.find(browser->GetIdentifier());
        if (unused != cert_pages_.end() && unused->second.first == url) {
            cert_pages_.erase(unused);
            return;
        }
        cert_pages_[browser->GetIdentifier()] = {url, CertificateErrorPage(url, error)};
    }
    // The same address again, answered by GetResourceHandler without going to the network. So
    // the address stays, Back works, and Reload tries the site anew.
    frame->LoadURL(url);
}

bool BrowserWindow::HasCertificatePage(int browser, const std::string& url) {
    const std::lock_guard<std::mutex> lock(cert_pages_mutex_);
    const auto found = cert_pages_.find(browser);
    return found != cert_pages_.end() && found->second.first == url;
}

CefRefPtr<CefResourceHandler> BrowserWindow::GetResourceHandler(CefRefPtr<CefBrowser> browser,
                                                                CefRefPtr<CefFrame>,
                                                                CefRefPtr<CefRequest> request) {
    if (browser == nullptr || request->GetResourceType() != RT_MAIN_FRAME) {
        return nullptr;
    }
    std::string page;
    {
        const std::lock_guard<std::mutex> lock(cert_pages_mutex_);
        const auto found = cert_pages_.find(browser->GetIdentifier());
        if (found == cert_pages_.end() || found->second.first != request->GetURL().ToString()) {
            return nullptr;
        }
        page = std::move(found->second.second);
        cert_pages_.erase(found);
    }
    // The reader copies nothing, so it needs a source that owns the bytes.
    const CefRefPtr<OwnedPage> owned = new OwnedPage(std::move(page));
    CefRefPtr<CefStreamReader> stream = CefStreamReader::CreateForHandler(new CefByteReadHandler(
        reinterpret_cast<const unsigned char*>(owned->text().data()), owned->text().size(), owned));
    return new CefStreamResourceHandler(kCertificatePageStatus, "Certificate error", "text/html",
                                        CefResponse::HeaderMap(), stream);
}

}  // namespace island
