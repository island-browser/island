// SystemLocale() for each platform; declared in site_search.h.
#include <string>

#include "site_search.h"

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <cstdlib>
#endif

namespace island {

std::string SystemLocale() {
#if defined(__APPLE__)
    std::string locale;
    if (CFArrayRef languages = CFLocaleCopyPreferredLanguages(); languages != nullptr) {
        if (CFArrayGetCount(languages) > 0) {
            const auto first = static_cast<CFStringRef>(CFArrayGetValueAtIndex(languages, 0));
            char buffer[64] = {};
            if (CFStringGetCString(first, buffer, sizeof(buffer), kCFStringEncodingUTF8)) {
                locale = buffer;
            }
        }
        CFRelease(languages);
    }
    return locale;
#elif defined(_WIN32)
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    const int length = GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
    std::string locale;
    // Locale names are ASCII.
    for (int i = 0; i + 1 < length; ++i) {
        locale.push_back(static_cast<char>(name[i]));
    }
    return locale;
#else
    for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const char* value = std::getenv(variable); value != nullptr && *value != '\0') {
            return value;
        }
    }
    return {};
#endif
}

}  // namespace island
