#include <cstdio>
#include <string_view>

#include "system_appearance.h"

namespace island {

bool SystemPrefersDark() {
    // The GNOME setting other desktops mirror. The command is fixed text.
    FILE* pipe = popen("gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null", "r");
    if (pipe == nullptr) {
        return false;
    }
    char line[64] = {};
    const bool read = std::fgets(line, sizeof(line), pipe) != nullptr;
    pclose(pipe);
    return read && std::string_view(line).find("prefer-dark") != std::string_view::npos;
}

}  // namespace island
