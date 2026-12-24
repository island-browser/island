// Printing the page on screen and saving it as a PDF.

#include <cstdio>
#include <filesystem>
#include <string>

#include "browser_window.h"
#include "download_path.h"
#include "include/cef_browser.h"
#include "include/cef_dialog_handler.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_helpers.h"

namespace island {
namespace {

class PdfFinished final : public CefPdfPrintCallback {
  public:
    PdfFinished() = default;
    void OnPdfPrintFinished(const CefString& path, bool ok) override {
        if (!ok) {
            std::fprintf(stderr, "island: could not write the PDF %s\n", path.ToString().c_str());
        }
    }

  private:
    IMPLEMENT_REFCOUNTING(PdfFinished);
};

class PdfPathChosen final : public CefRunFileDialogCallback {
  public:
    explicit PdfPathChosen(CefRefPtr<CefBrowser> page) : page_(page) {}

    void OnFileDialogDismissed(const std::vector<CefString>& paths) override {
        CEF_REQUIRE_UI_THREAD();
        // Empty when the person cancelled; the page may have gone while the dialog was open.
        if (!paths.empty() && page_->IsValid()) {
            page_->GetHost()->PrintToPDF(paths.front(), CefPdfPrintSettings(), new PdfFinished());
        }
    }

  private:
    CefRefPtr<CefBrowser> page_;
    IMPLEMENT_REFCOUNTING(PdfPathChosen);
};

}  // namespace

void BrowserWindow::PrintShownPage() {
    CEF_REQUIRE_UI_THREAD();
#if defined(__linux__)
    // Chromium prints on Linux only through a print handler Island does not have yet.
    SaveShownPageAsPdf();
#else
    const Tab* tab = ShownTab();
    if (tab != nullptr && tab->browser() != nullptr) {
        tab->browser()->GetHost()->Print();
    }
#endif
}

void BrowserWindow::SaveShownPageAsPdf() {
    CEF_REQUIRE_UI_THREAD();
    const Tab* tab = ShownTab();
    if (tab == nullptr || tab->browser() == nullptr) {
        return;
    }
    const std::filesystem::path suggested =
        DefaultDownloadsDirectory() / PathFromUtf8(PdfFileName(tab->DisplayTitle()));
    // u8string() keeps the name UTF-8 where the narrow string would not.
    const std::u8string utf8 = suggested.u8string();
    tab->browser()->GetHost()->RunFileDialog(FILE_DIALOG_SAVE, "Save as PDF",
                                             std::string(utf8.begin(), utf8.end()), {".pdf"},
                                             new PdfPathChosen(tab->browser()));
}

}  // namespace island
