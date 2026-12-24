// Printing the page on screen and saving it as a PDF.

#include <filesystem>
#include <string>

#include "browser_window.h"
#include "download_path.h"
#include "include/base/cef_callback.h"
#include "include/cef_browser.h"
#include "include/cef_dialog_handler.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {
namespace {

class PdfFinished final : public CefPdfPrintCallback {
  public:
    explicit PdfFinished(std::function<void(bool)> done) : done_(std::move(done)) {}
    void OnPdfPrintFinished(const CefString&, bool ok) override { done_(ok); }

  private:
    std::function<void(bool)> done_;
    IMPLEMENT_REFCOUNTING(PdfFinished);
};

class PdfPathChosen final : public CefRunFileDialogCallback {
  public:
    explicit PdfPathChosen(std::function<void(const CefString&)> chosen)
        : chosen_(std::move(chosen)) {}

    void OnFileDialogDismissed(const std::vector<CefString>& paths) override {
        CEF_REQUIRE_UI_THREAD();
        chosen_(paths.empty() ? CefString() : paths.front());
    }

  private:
    std::function<void(const CefString&)> chosen_;
    IMPLEMENT_REFCOUNTING(PdfPathChosen);
};

}  // namespace

CefRefPtr<CefBrowser> BrowserWindow::FrontPageBrowser() {
    // Peek floats over the tab, so it is the page in front.
    if (peek_open()) {
        return peek_->browser();
    }
    const Tab* tab = ShownTab();
    return tab != nullptr ? tab->browser() : nullptr;
}

LoadedPage BrowserWindow::LoadedPageOf(CefRefPtr<CefBrowser> browser) {
    return {.url = browser->GetMainFrame()->GetURL().ToString(),
            .load = load_counts_[browser->GetIdentifier()]};
}

void BrowserWindow::PrintShownPage() {
    CEF_REQUIRE_UI_THREAD();
#if defined(__linux__)
    // Island sets no print handler, and whether CEF prints without one on Linux is untried.
    SaveShownPageAsPdf();
#else
    if (const CefRefPtr<CefBrowser> page = FrontPageBrowser()) {
        page->GetHost()->Print();
    }
#endif
}

void BrowserWindow::SaveShownPageAsPdf() {
    CEF_REQUIRE_UI_THREAD();
    const CefRefPtr<CefBrowser> page = FrontPageBrowser();
    if (page == nullptr) {
        return;
    }
    const Tab* tab = peek_open() ? nullptr : ShownTab();
    const std::string name = PdfFileName(
        tab != nullptr ? tab->DisplayTitle()
                       : WebUrlHost(page->GetMainFrame()->GetURL().ToString()).value_or(""));
    // Only a name: CEF keeps no folder of a suggested path, the dialog picks it.
    page->GetHost()->RunFileDialog(
        FILE_DIALOG_SAVE, "Save as PDF", name, {".pdf"},
        new PdfPathChosen([window = CefRefPtr<BrowserWindow>(this), page,
                           asked = LoadedPageOf(page)](const CefString& path) {
            window->FinishPdfPathChoice(page, asked, path);
        }));
}

void BrowserWindow::FinishPdfPathChoice(CefRefPtr<CefBrowser> page, const LoadedPage& asked,
                                        const CefString& path) {
    if (closing_) {
        return;
    }
    const bool alive = page->IsValid();
    switch (DecidePdfSave(!path.empty(), alive, asked, alive ? LoadedPageOf(page) : LoadedPage())) {
        case PdfChoice::kCancelled:
            return;
        case PdfChoice::kPageGone:
            ShowNotice("The PDF was not saved", "The page was closed.");
            return;
        case PdfChoice::kPageChanged:
            ShowNotice("The PDF was not saved", "The page changed while you were choosing.");
            return;
        case PdfChoice::kWrite:
            break;
    }
    CefPdfPrintSettings settings;
    settings.prefer_css_page_size = 1;
    const std::u8string file = PathFromUtf8(path.ToString()).filename().u8string();
    page->GetHost()->PrintToPDF(
        path, settings,
        new PdfFinished([window = CefRefPtr<BrowserWindow>(this),
                         name = std::string(file.begin(), file.end())](bool ok) {
            if (!ok) {
                window->ShowNotice("The PDF was not saved", "Island could not write " + name + ".");
            }
        }));
}

void BrowserWindow::ShowNotice(const std::string& title, const std::string& detail) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_) {
        return;
    }
    notice_.reset();
    notice_text_ = {title, detail};
    RefreshNotice();
}

void BrowserWindow::RefreshNotice() {
    if (closing_ || close_card_asking() || PageQuestionShown() ||
        (permissions_ != nullptr && permissions_->pending()) || !notice_text_) {
        notice_.reset();
    } else if (notice_ == nullptr && window_ != nullptr) {
        notice_ = std::make_unique<NoticeOverlay>(
            window_, ResolvedTokens(ResolvedChromeTheme()), notice_text_->first,
            notice_text_->second,
            [window = CefRefPtr<BrowserWindow>(this)] { window->DismissNotice(); });
    }
}

void BrowserWindow::DismissNotice() {
    notice_text_.reset();
    notice_.reset();
}

}  // namespace island
