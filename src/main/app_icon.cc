#include "app_icon.h"

#include <algorithm>

namespace island {

std::string NormalizeAppIcon(std::string_view id) {
    const bool known = std::find(kAppIconIds.begin(), kAppIconIds.end(), id) != kAppIconIds.end();
    return std::string(known ? id : kAppIconIds.front());
}

std::filesystem::path AppIconFile(const std::filesystem::path& directory, std::string_view id,
                                  bool dark) {
    std::string name = NormalizeAppIcon(id);
    if (name == "auto") {
        name = "paper";
    }
    return directory / (name + (dark ? "-dark.png" : "-light.png"));
}

}  // namespace island
