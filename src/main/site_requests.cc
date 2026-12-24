#include "site_requests.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace island {
namespace {

constexpr std::size_t kMaxLinkBytes = 2048;
constexpr std::size_t kLineBytes = 60;

std::string Lower(std::string_view text) {
    std::string lower(text);
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return lower;
}

}  // namespace

bool IsExternalAppLink(std::string_view url) {
    if (url.size() > kMaxLinkBytes) {
        return false;
    }
    const std::string lower = Lower(url.substr(0, 7));
    const bool mail = lower.starts_with("mailto:") && url.size() > 7;
    const bool call = lower.starts_with("tel:") && url.size() > 4;
    return (mail || call) && std::all_of(url.begin(), url.end(), [](unsigned char c) {
               return c > 0x20 && c < 0x7F && c != '"' && c != '\'' && c != '\\' && c != '`' &&
                      c != '<' && c != '>';
           });
}

std::string WebOrigin(std::string_view url) {
    const std::size_t colon = url.find("://");
    if (colon == std::string_view::npos) {
        return {};
    }
    const std::string scheme = Lower(url.substr(0, colon));
    if (scheme != "http" && scheme != "https") {
        return {};
    }
    std::string_view authority = url.substr(colon + 3);
    authority = authority.substr(0, authority.find_first_of("/?#"));
    if (const std::size_t at = authority.rfind('@'); at != std::string_view::npos) {
        authority.remove_prefix(at + 1);
    }
    std::string host = Lower(authority);
    const std::string_view default_port = scheme == "http" ? ":80" : ":443";
    if (host.ends_with(default_port)) {
        host.resize(host.size() - default_port.size());
    }
    return host.empty() ? std::string() : scheme + "://" + host;
}

std::string CardLine(std::string_view text, std::size_t limit) {
    std::string line;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        // U+200E, U+200F, U+202A..U+202E and U+2066..U+2069 reorder what is read.
        if (c == 0xE2 && i + 2 < text.size()) {
            const auto second = static_cast<unsigned char>(text[i + 1]);
            const auto third = static_cast<unsigned char>(text[i + 2]);
            if ((second == 0x80 &&
                 (third == 0x8E || third == 0x8F || (third >= 0xAA && third <= 0xAE))) ||
                (second == 0x81 && third >= 0xA6 && third <= 0xA9)) {
                i += 2;
                continue;
            }
        }
        line.push_back(c < 0x20 || c == 0x7F ? ' ' : static_cast<char>(c));
    }
    if (line.size() > limit) {
        std::size_t end = limit;
        while (end > 0 && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80) {
            --end;
        }
        line.resize(end);
        line += "\u2026";
    }
    return line;
}

bool SiteRequest::SameQuestion(const SiteRequest& other) const {
    return kind == Kind::kPassword && other.kind == kind && browser_id == other.browser_id &&
           proxy == other.proxy && encrypted == other.encrypted && host == other.host &&
           port == other.port && realm == other.realm;
}

SiteCardText MakeSiteCardText(const SiteRequest& request) {
    SiteCardText text;
    if (request.kind == SiteRequest::Kind::kExternalLink) {
        text.title = "Open another app?";
        text.detail = CardLine(request.site.empty() ? "This page" : request.site, kLineBytes) +
                      " wants to open:";
        text.warning = CardLine(request.url, kLineBytes);
        text.confirm = "Open";
        return text;
    }
    // The host is cut from the left, so the registered domain stays visible.
    std::string host = CardLine(request.host, 255);
    if (host.size() > 32) {
        host = "\u2026" + host.substr(host.size() - 32);
    }
    host += ":" + std::to_string(request.port);
    text.title = request.proxy ? "Proxy " + host : "Sign in to " + host;
    if (!request.realm.empty()) {
        text.detail = "It says: \u201C" + CardLine(request.realm, 40) + "\u201D";
    } else {
        text.detail = "It asks for a name and password.";
    }
    if (!request.encrypted) {
        text.warning = "The password is sent without encryption.";
    }
    text.confirm = "Sign in";
    return text;
}

PendingSiteRequest::Offer PendingSiteRequest::Add(const SiteRequest& request, Done done) {
    if (request_.has_value()) {
        if (!request_->SameQuestion(request)) {
            return Offer::kBusy;
        }
        waiting_.push_back(std::move(done));
        return Offer::kJoined;
    }
    request_ = request;
    waiting_.push_back(std::move(done));
    return Offer::kShow;
}

void PendingSiteRequest::Answer(const SiteAnswer& answer) {
    request_.reset();
    // Taken first: an answer may raise the next question.
    for (const Done& done : std::exchange(waiting_, {})) {
        done(answer);
    }
}

void PendingSiteRequest::Drop(int browser_id) {
    if (request_.has_value() && request_->browser_id == browser_id) {
        Answer({});
    }
}

}  // namespace island
