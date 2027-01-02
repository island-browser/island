#include "address_list.h"

#include <algorithm>
#include <cctype>

namespace island {
namespace {

bool IsEdgeWhitespace(char character) {
    return character == ' ' || (character >= '\t' && character <= '\r');
}

std::string_view Trim(std::string_view input) {
    while (!input.empty() && IsEdgeWhitespace(input.front())) {
        input.remove_prefix(1);
    }
    while (!input.empty() && IsEdgeWhitespace(input.back())) {
        input.remove_suffix(1);
    }
    return input;
}

bool HasWhitespaceOrControl(std::string_view input) {
    return std::any_of(input.begin(), input.end(), [](char character) {
        const auto byte = static_cast<unsigned char>(character);
        return byte <= 0x20U || byte == 0x7fU;
    });
}

bool StartsWithIgnoreCase(std::string_view input, std::string_view prefix) {
    return input.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), input.begin(), [](char expected, char actual) {
               return std::tolower(static_cast<unsigned char>(actual)) == expected;
           });
}

// An http or https address with something after "://", so a bare scheme is not one.
bool IsHttpAddressLine(std::string_view line) {
    if (HasWhitespaceOrControl(line)) {
        return false;
    }
    const std::size_t scheme_length = line.find("://");
    if (scheme_length == std::string_view::npos || scheme_length + 3 >= line.size()) {
        return false;
    }
    const char host_start = line[scheme_length + 3];
    if (host_start == '/' || host_start == '?' || host_start == '#') {
        return false;  // no host after the scheme
    }
    const std::string_view scheme = line.substr(0, scheme_length);
    return StartsWithIgnoreCase(scheme, "http") &&
           (scheme.size() == 4 || (scheme.size() == 5 && StartsWithIgnoreCase(scheme, "https")));
}

}  // namespace

AddressList ParseAddressList(std::string_view text) {
    std::vector<std::string> urls;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        const std::string_view line = Trim(text.substr(start, end - start));
        if (!line.empty()) {
            if (!IsHttpAddressLine(line)) {
                return {};
            }
            urls.emplace_back(line);
        }
        start = end + 1;
    }
    if (urls.size() < 2) {
        return {};
    }
    if (urls.size() > kMaxAddressListLength) {
        return {.kind = AddressListKind::kTooLong, .urls = {}};
    }
    return {.kind = AddressListKind::kList, .urls = std::move(urls)};
}

}  // namespace island
