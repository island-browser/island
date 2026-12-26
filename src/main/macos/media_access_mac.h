#ifndef ISLAND_MEDIA_ACCESS_MAC_H_
#define ISLAND_MEDIA_ACCESS_MAC_H_

#include <functional>

#include "site_permissions.h"

namespace island {

// True when the person has refused Island this device in the system's own settings, so allowing a
// site cannot give it anything. Never prompts.
[[nodiscard]] bool SystemBlocksMedia(PermissionKind kind);

// Asks the system for the devices it has not been asked about, then reports on the main thread
// whether Island may use all of them.
void WithSystemMedia(bool camera, bool microphone, std::function<void(bool)> done);

}  // namespace island

#endif  // ISLAND_MEDIA_ACCESS_MAC_H_
