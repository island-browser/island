#include "clean_link.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string_view>
#include <vector>

namespace island {
namespace {

constexpr std::array<std::string_view, 8> kTrackingNames = {
    "fbclid", "gclid", "dclid", "msclkid", "yclid", "mc_eid", "igshid", "utm_",
};

// "utm_" is a prefix; every other entry is a whole parameter name.
bool IsTrackingParameter(std::string_view name) {
    std::string lowered(name);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return std::any_of(kTrackingNames.begin(), kTrackingNames.end(),
                       [&lowered](std::string_view known) {
                           if (known.ends_with('_')) {
                               return lowered.starts_with(known);
                           }
                           return lowered == known;
                       });
}

}  // namespace

std::string CleanTrackingParameters(std::string_view url) {
    const std::size_t hash = url.find('#');
    const std::string_view fragment =
        hash == std::string_view::npos ? std::string_view() : url.substr(hash);
    const std::string_view without_fragment = url.substr(0, hash);
    const std::size_t question = without_fragment.find('?');
    if (question == std::string_view::npos) {
        return std::string(url);
    }
    const std::string_view base = without_fragment.substr(0, question);
    const std::string_view query = without_fragment.substr(question + 1);

    std::vector<std::string_view> kept;
    bool removed = false;
    std::size_t start = 0;
    while (start <= query.size()) {
        const std::size_t end = std::min(query.find('&', start), query.size());
        const std::string_view parameter = query.substr(start, end - start);
        if (IsTrackingParameter(parameter.substr(0, parameter.find('=')))) {
            removed = true;
        } else {
            kept.push_back(parameter);
        }
        start = end + 1;
    }
    if (!removed) {
        return std::string(url);
    }
    std::string cleaned(base);
    for (std::size_t index = 0; index < kept.size(); ++index) {
        cleaned += index == 0 ? '?' : '&';
        cleaned.append(kept[index]);
    }
    cleaned.append(fragment);
    return cleaned;
}

}  // namespace island
