#include "cert_error_page.h"

#include "history_recorder.h"

namespace island {
namespace {

std::string Escaped(std::string_view text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
            case '&':
                out += "&amp;";
                break;
            case '<':
                out += "&lt;";
                break;
            case '>':
                out += "&gt;";
                break;
            case '"':
                out += "&quot;";
                break;
            default:
                out += c;
        }
    }
    return out;
}

const char* Reason(int error) {
    switch (error) {
        case -200:
            return "Its certificate is for a different site.";
        case -201:
            return "Its certificate has expired or is not valid yet. "
                   "Check that the clock on this computer is right.";
        case -202:
            return "Its certificate is from an issuer this computer does not trust.";
        case -206:
            return "Its certificate has been revoked.";
        default:
            return "Its certificate is not valid.";
    }
}

}  // namespace

std::string CertificateErrorPage(std::string_view url, int error) {
    const std::string host = Escaped(WebUrlHost(url).value_or("this site"));
    return "<!doctype html><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width\">"
           "<title>" +
           std::string(kCertificatePageTitle) +
           "</title>"
           "<style>:root{color-scheme:light dark}"
           "body{font:15px/1.5 system-ui,sans-serif;max-width:32rem;margin:18vh auto;padding:0 "
           "24px}"
           "h1{font-size:22px;margin:0 0 12px}small{opacity:.6}</style>"
           "<h1>Connection is not private</h1>"
           "<p>Island did not open <b>" +
           host + "</b>. " + Reason(error) +
           " Someone could be trying to read or change what you send.</p>"
           "<p>Go back, or try again later.</p><p><small>Error " +
           std::to_string(error) + "</small></p>";
}

}  // namespace island
