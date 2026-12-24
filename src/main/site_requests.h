#ifndef ISLAND_MAIN_SITE_REQUESTS_H_
#define ISLAND_MAIN_SITE_REQUESTS_H_

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "include/cef_jsdialog_handler.h"

namespace island {

// HTTP passwords and links that open another app share the page dialog cards (page_dialog.h).
// These are their rules.

// Island hands only mail and telephone links to the system.
[[nodiscard]] bool IsAppLinkScheme(std::string_view url);

// The link to hand over, or nothing when it is too long or has a character a program's command
// line could read as something else. A mailto link keeps only to, cc, bcc, subject and body.
[[nodiscard]] std::optional<std::string> AppLinkToOpen(std::string_view url);

// scheme://host[:port] of an http or https address, lowercase, without a default port or user
// name. Empty for anything else.
[[nodiscard]] std::string WebOrigin(std::string_view url);

// Site-supplied text on one line of a card: no line breaks or direction overrides, cut to |limit|
// characters.
[[nodiscard]] std::string CardLine(std::string_view text, std::size_t limit);

// Lets a card's queue answer something that is not a JavaScript dialog. Dropping it without an
// answer says no.
class SiteReply final : public CefJSDialogCallback {
  public:
    using Done = std::function<void(bool ok, const std::string& input)>;

    explicit SiteReply(Done done) { Add(std::move(done)); }
    ~SiteReply() override { Finish(false, {}); }

    // Another request that asks the same and gets the same answer.
    void Add(Done done) { waiting_.push_back(std::move(done)); }
    void Continue(bool success, const CefString& input) override {
        Finish(success, input.ToString());
    }

  private:
    void Finish(bool ok, const std::string& input);

    std::vector<Done> waiting_;

    IMPLEMENT_REFCOUNTING(SiteReply);
};

}  // namespace island

#endif  // ISLAND_MAIN_SITE_REQUESTS_H_
