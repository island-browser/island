#include "relaunch_args.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace island {
namespace {

bool StartsWithIgnoreCase(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t index = 0; index < prefix.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(text[index])) != prefix[index]) {
            return false;
        }
    }
    return true;
}

// Last labels that name file types rather than top-level domains. `notes.txt` from a shell is a
// file, so it must not become https://notes.txt. Top-level domains that look like extensions
// (.zip, .mov, .py, .sh, .md) are not listed, so those addresses still open.
constexpr std::array<std::string_view, 14> kFileExtensions = {"csv", "doc",  "docx", "exe", "gif",
                                                              "htm", "html", "jpeg", "jpg", "json",
                                                              "pdf", "png",  "txt",  "xml"};

bool HasFileExtension(std::string_view host) {
    const std::size_t dot = host.rfind('.');
    if (dot == std::string_view::npos) {
        return false;
    }
    std::string extension;
    for (const char c : host.substr(dot + 1)) {
        extension.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return std::find(kFileExtensions.begin(), kFileExtensions.end(), extension) !=
           kFileExtensions.end();
}

// `host[:port][/path...]` with a dotted or `localhost` host.
bool LooksLikeBareHost(std::string_view text) {
    const std::size_t end = text.find_first_of(":/?#");
    const std::string_view host = text.substr(0, end);
    if (host.empty() || (host != "localhost" && host.find('.') == std::string_view::npos)) {
        return false;
    }
    for (const char c : host) {
        if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '.' && c != '-') {
            return false;
        }
    }
    if (HasFileExtension(host)) {
        return false;
    }
    if (end != std::string_view::npos && text[end] == ':') {
        const std::size_t port_end = text.find_first_of("/?#", end);
        const std::string_view port = text.substr(end + 1, port_end - end - 1);
        if (port.empty() || port.find_first_not_of("0123456789") != std::string_view::npos) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::vector<std::string> RelaunchUrls(std::span<const std::string> arguments) {
    std::vector<std::string> urls;
    for (const std::string& argument : arguments) {
        if (urls.size() >= kMaxRelaunchUrls) {
            break;
        }
        if (argument.empty() || argument.front() == '-') {
            continue;
        }
        if (StartsWithIgnoreCase(argument, "http:") || StartsWithIgnoreCase(argument, "https:") ||
            LooksLikeBareHost(argument)) {
            urls.push_back(argument);
        }
    }
    return urls;
}

}  // namespace island
