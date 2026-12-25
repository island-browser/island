#ifndef ISLAND_MEDIA_ACCESS_MAC_H_
#define ISLAND_MEDIA_ACCESS_MAC_H_

#include "site_permissions.h"

namespace island {

// True when the person has refused Island this device in the system's own settings, so allowing a
// site cannot give it anything. Never prompts.
[[nodiscard]] bool SystemBlocksMedia(PermissionKind kind);

}  // namespace island

#endif  // ISLAND_MEDIA_ACCESS_MAC_H_
