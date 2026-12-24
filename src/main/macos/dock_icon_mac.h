#ifndef ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_
#define ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_

#include <filesystem>

namespace island {

// Shows |light| or |dark|, by the system appearance, as the running app's Dock icon. Empty paths
// bring the bundle icon back.
void SetDockIcon(const std::filesystem::path& light, const std::filesystem::path& dark);

}  // namespace island

#endif  // ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_
