#ifndef ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_
#define ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_

#include <filesystem>
#include <functional>

namespace island {

// Shows |image| as the running app's Dock icon. An empty path brings the bundle icon back.
void SetDockIcon(const std::filesystem::path& image);

// Calls |changed| on the main thread when the system switches between light and dark, which a
// forced Island theme would otherwise hide. One watcher; an empty function stops it.
void WatchSystemAppearance(std::function<void()> changed);

}  // namespace island

#endif  // ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_
