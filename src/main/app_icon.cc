#include "app_icon.h"

#include <algorithm>

namespace island {

std::string NormalizeAppIcon(std::string_view id) {
    const bool known = std::find(kAppIconIds.begin(), kAppIconIds.end(), id) != kAppIconIds.end();
    return std::string(known ? id : kAppIconIds.front());
}

std::filesystem::path AppIconFile(const std::filesystem::path& directory, std::string_view id,
                                  bool dark, bool window_sized) {
    std::string name = NormalizeAppIcon(id);
    if (name == "auto") {
        name = "paper";
    }
    name += dark ? "-dark" : "-light";
    return directory / (name + (window_sized ? "-256.png" : ".png"));
}

}  // namespace island
