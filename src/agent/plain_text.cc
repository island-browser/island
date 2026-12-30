#include "plain_text.h"

namespace island::agent {
namespace {

bool IsSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

bool IsAddressByte(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
           c == '_' || c == '-' || c == '+' || c == '%';
}

}  // namespace

std::string PlainAtSigns(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    std::size_t token = 0;  // start of the run of non-space bytes being read
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (IsSpace(c)) token = i + 1;
        if (c != '@' || i + 1 >= text.size() || IsSpace(text[i + 1])) {
            out += c;
            continue;
        }
        const char next = text[i + 1];
        const char previous = i == 0 ? ' ' : text[i - 1];
        // A byte outside ASCII may be a space of another kind, so it does not continue a URL.
        const bool in_url = previous > ' ' && previous < 0x7f &&
                            text.substr(token, i - token).find("://") != std::string_view::npos;
        if (in_url) {
            out += next == '/' ? "%40" : "@";
        } else if (next == '/' || next == '~' || !IsAddressByte(previous)) {
            out += "@ ";
        } else {
            out += c;
        }
    }
    return out;
}

}  // namespace island::agent
