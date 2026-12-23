#ifndef ISLAND_MAIN_SITE_PERMISSIONS_H_
#define ISLAND_MAIN_SITE_PERMISSIONS_H_

// CEF-free rules for what a site may use, and the answers the person gave. An answer belongs to one
// space, one origin and one kind, and stays until it is removed. Only the kinds listed here can
// ever be asked about; a request with anything else in it is refused.
//
// A space is named by its web_data_key, not its SpaceId: a restored backup reuses ids but gives
// every space a new key, so an old answer can never apply to another space. `permissions.json`
// names sites the person visited and is deliberately not part of backups.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace island {

enum class PermissionKind : std::uint8_t { kCamera, kMicrophone };

enum class PermissionDecision : std::uint8_t {
    kAllow,   // saved for every requested kind
    kBlock,   // the person blocked one of them
    kAsk,     // show the card
    kRefuse,  // never asked: an unlisted kind, another site's frame, or no web origin
};

struct PermissionRequest {
    std::vector<PermissionKind> kinds;
    // The page also asked for something that is not a PermissionKind.
    bool has_unlisted_kind = false;
};

struct SitePermission {
    std::string space_key;
    std::string origin;
    PermissionKind kind = PermissionKind::kCamera;
    bool allow = false;

    bool operator==(const SitePermission&) const = default;
};

// "scheme://host[:port]" of an http(s) URL or origin, lowercase and without the default port.
// Nullopt for anything else, and for addresses with credentials.
[[nodiscard]] std::optional<std::string> PermissionOrigin(std::string_view url);

class SitePermissions {
  public:
    // `page_url` is the tab's address, `requesting_url` the frame that asks.
    [[nodiscard]] PermissionDecision Decide(std::string_view space_key, std::string_view page_url,
                                            std::string_view requesting_url,
                                            const PermissionRequest& request) const;

    // Replaces an earlier answer for the same three. False, and nothing is kept, unless the key is
    // a web data key and `origin` is what PermissionOrigin returns for it.
    bool Remember(std::string_view space_key, std::string_view origin, PermissionKind kind,
                  bool allow);
    bool Forget(std::string_view space_key, std::string_view origin, PermissionKind kind);
    void RemoveSpace(std::string_view space_key);

    [[nodiscard]] const std::vector<SitePermission>& entries() const noexcept { return entries_; }

    bool operator==(const SitePermissions&) const = default;

  private:
    std::vector<SitePermission> entries_;
};

enum class SitePermissionsError : std::uint8_t { kNone, kFileReadError, kInvalid, kFileWriteError };

struct SitePermissionsLoadResult {
    SitePermissionsError error = SitePermissionsError::kNone;
    // Empty unless error == kNone, so a damaged file allows nothing.
    SitePermissions permissions;
};

// `permissions.json`, readable by its owner only. A missing file is an empty list and no error.
// Entries of an unknown kind (from a newer Island) are skipped. After an error the caller must not
// save over the file without keeping a copy, as the bookmark store does with `.invalid.bak`.
[[nodiscard]] SitePermissionsLoadResult LoadSitePermissions(const std::filesystem::path& path);
[[nodiscard]] SitePermissionsError SaveSitePermissions(const std::filesystem::path& path,
                                                       const SitePermissions& permissions);
[[nodiscard]] std::filesystem::path DefaultSitePermissionsFilePath();

}  // namespace island

#endif  // ISLAND_MAIN_SITE_PERMISSIONS_H_
