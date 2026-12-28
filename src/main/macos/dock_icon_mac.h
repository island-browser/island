#ifndef ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_
#define ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_

#include <filesystem>
#include <functional>

namespace island {

// Posted to the other processes (the Dock tile plug-in) each time the icon is set.
inline constexpr const char* kAppIconChangedNotification = "dev.island.browser.appIconChanged";

// Shows |image| as the running app's Dock icon. An empty path brings the bundle icon back.
void SetDockIcon(const std::filesystem::path& image);

// Calls |changed| on the main thread when the system switches between light and dark, which a
// forced Island theme would otherwise hide. One watcher; an empty function stops it.
void WatchSystemAppearance(std::function<void()> changed);

}  // namespace island

#endif  // ISLAND_MAIN_MACOS_DOCK_ICON_MAC_H_
