#ifndef ISLAND_MAIN_APP_ICON_H_
#define ISLAND_MAIN_APP_ICON_H_

#include <array>
#include <filesystem>
#include <string>
#include <string_view>

// The app icon the person chose in Settings > Appearance (pref `appearance.app_icon`).
namespace island {

// "auto" leaves the bundle's own icon; the rest name the PNG pairs made by
// scripts/brand_icons.py from resources/brand/variants.
inline constexpr std::array<std::string_view, 9> kAppIconIds{
    "auto", "bold", "shore", "archi", "summit", "graphite", "paper", "glass", "ink"};

// |id| when it is one of kAppIconIds, "auto" otherwise.
[[nodiscard]] std::string NormalizeAppIcon(std::string_view id);

// The PNG of |id| under |directory|, 1024 px for the Dock or 256 px for a window and taskbar.
// "auto" is drawn with the default art, Paper Relief.
[[nodiscard]] std::filesystem::path AppIconFile(const std::filesystem::path& directory,
                                                std::string_view id, bool dark,
                                                bool window_sized = false);

}  // namespace island

#endif  // ISLAND_MAIN_APP_ICON_H_
