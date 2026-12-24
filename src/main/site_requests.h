#ifndef ISLAND_MAIN_SITE_REQUESTS_H_
#define ISLAND_MAIN_SITE_REQUESTS_H_

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What a site may ask the person for: an HTTP password, or opening a link in another app. CEF-free;
// browser_window_site_requests.cc connects it to the page and the card.
namespace island {

// True for the links Island hands to another program, after asking: mailto: and tel:. A link with
// a space, a quote, a backslash or a control character is refused, so it reaches the system as the
// one address it looks like.
[[nodiscard]] bool IsExternalAppLink(std::string_view url);

// "scheme://host:port" of an http(s) address, lower case and with the default port left out; empty
// for anything else.
[[nodiscard]] std::string WebOrigin(std::string_view url);

// |text| on one line, without control or bidirectional override characters, cut to |limit| bytes
// on a UTF-8 boundary. For text a site chose.
[[nodiscard]] std::string CardLine(std::string_view text, std::size_t limit);

struct SiteRequest {
    enum class Kind { kPassword, kExternalLink };
    Kind kind = Kind::kPassword;
    int browser_id = 0;
    // kPassword.
    bool proxy = false;
    bool encrypted = false;
    std::string host;
    int port = 0;
    std::string realm;
    // kExternalLink.
    std::string url;
    std::string site;  // origin of the page that asks

    // The same question, so one answer serves both.
    [[nodiscard]] bool SameQuestion(const SiteRequest& other) const;
};

struct SiteCardText {
    std::string title;
    std::string detail;
    std::string warning;  // empty: no third line
    std::string confirm;
};

[[nodiscard]] SiteCardText MakeSiteCardText(const SiteRequest& request);

struct SiteAnswer {
    bool confirmed = false;
    std::string username;
    std::string password;
};

// The one question on screen and everyone waiting for its answer.
class PendingSiteRequest {
  public:
    using Done = std::function<void(const SiteAnswer&)>;
    enum class Offer { kShow, kJoined, kBusy };

    // kShow: |request| is now the question. kJoined: it is the question already asked and |done|
    // waits with the others. kBusy: another question is up; |done| was not kept.
    [[nodiscard]] Offer Add(const SiteRequest& request, Done done);
    // Answers everyone and clears the question. Nothing happens without one.
    void Answer(const SiteAnswer& answer);
    // Answers "no" if the question came from |browser_id|.
    void Drop(int browser_id);

    [[nodiscard]] const std::optional<SiteRequest>& request() const noexcept { return request_; }

  private:
    std::optional<SiteRequest> request_;
    std::vector<Done> waiting_;
};

}  // namespace island

#endif  // ISLAND_MAIN_SITE_REQUESTS_H_
