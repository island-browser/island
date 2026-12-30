#include "site_requests.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace island {
namespace {

constexpr std::size_t kMaxLinkLength = 2048;
constexpr std::array<std::string_view, 5> kMailFields = {"to", "cc", "bcc", "subject", "body"};

std::string Lower(std::string_view text) {
    std::string lower(text);
    std::ranges::transform(lower, lower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

}  // namespace

bool IsAppLinkScheme(std::string_view url) {
    const std::size_t colon = url.find(':');
    if (colon == std::string_view::npos) {
        return false;
    }
    const std::string scheme = Lower(url.substr(0, colon));
    return scheme == "mailto" || scheme == "tel";
}

std::optional<std::string> AppLinkToOpen(std::string_view url) {
    if (!IsAppLinkScheme(url) || url.size() > kMaxLinkLength || url.back() == ':' ||
        !std::ranges::all_of(url, [](unsigned char c) {
            return c > 0x20 && c < 0x7F && c != '"' && c != '\'' && c != '\\' && c != '`' &&
                   c != '<' && c != '>';
        })) {
        return std::nullopt;
    }
    const std::size_t query = url.find('?');
    if (Lower(url.substr(0, url.find(':'))) != "mailto" || query == std::string_view::npos) {
        return std::string(url);
    }
    std::string link(url.substr(0, query));
    char separator = '?';
    std::string_view rest = url.substr(query + 1);
    while (!rest.empty()) {
        const std::string_view field = rest.substr(0, rest.find('&'));
        rest.remove_prefix(std::min(rest.size(), field.size() + 1));
        const std::string name = Lower(field.substr(0, field.find('=')));
        if (std::ranges::find(kMailFields, name) != kMailFields.end()) {
            link += separator;
            link += field;
            separator = '&';
        }
    }
    return link;
}

std::string WebOrigin(std::string_view url) {
    const std::size_t mark = url.find("://");
    if (mark == std::string_view::npos) {
        return {};
    }
    const std::string scheme = Lower(url.substr(0, mark));
    if (scheme != "http" && scheme != "https") {
        return {};
    }
    std::string_view authority = url.substr(mark + 3);
    authority = authority.substr(0, authority.find_first_of("/?#"));
    if (const std::size_t at = authority.rfind('@'); at != std::string_view::npos) {
        authority.remove_prefix(at + 1);
    }
    std::string host = Lower(authority);
    const std::string_view standard = scheme == "http" ? ":80" : ":443";
    if (host.ends_with(standard)) {
        host.resize(host.size() - standard.size());
    }
    return host.empty() ? std::string() : scheme + "://" + host;
}

std::string CardLine(std::string_view text, std::size_t limit) {
    std::string line;
    std::size_t characters = 0;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        const std::size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        const std::string_view piece = text.substr(i, length);
        i += piece.size();
        if (lead < 0x20 || lead == 0x7F) {
            continue;
        }
        // U+200E/F, U+2028-202E and U+2066-2069 reorder or break a line.
        if (piece.size() == 3 && lead == 0xE2) {
            const auto second = static_cast<unsigned char>(piece[1]);
            const auto third = static_cast<unsigned char>(piece[2]);
            if ((second == 0x80 &&
                 (third == 0x8E || third == 0x8F || (third >= 0xA8 && third <= 0xAE))) ||
                (second == 0x81 && third >= 0xA6 && third <= 0xA9)) {
                continue;
            }
        }
        if (characters == limit) {
            return line + "\xE2\x80\xA6";
        }
        line += piece;
        ++characters;
    }
    return line;
}

void SiteReply::Finish(bool ok, const std::string& input) {
    for (const Waiting& waiting : std::exchange(waiting_, {})) {
        waiting.done(ok, input);
    }
}

bool SiteReply::End(const std::string& url) {
    // Two requests to one address cannot be told apart, so one of them is marked and every
    // callback is kept: an answer for an ended request does nothing. Any request to the address
    // that fails counts, so a lone password card can go early; a reload asks again.
    for (Waiting& waiting : waiting_) {
        if (!waiting.ended && waiting.url == url) {
            waiting.ended = true;
            break;
        }
    }
    return std::ranges::all_of(waiting_, &Waiting::ended);
}

}  // namespace island
