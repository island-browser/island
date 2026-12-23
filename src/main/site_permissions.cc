#include "site_permissions.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <system_error>

#include "data_paths.h"
#include "json_util.h"
#include "web_data.h"

namespace island {
namespace {

constexpr int kSchemaVersion = 1;
constexpr std::string_view kCameraName = "camera";
constexpr std::string_view kMicrophoneName = "microphone";

std::string_view KindName(PermissionKind kind) {
    return kind == PermissionKind::kCamera ? kCameraName : kMicrophoneName;
}

std::optional<PermissionKind> KindFromName(std::string_view name) {
    if (name == kCameraName) {
        return PermissionKind::kCamera;
    }
    if (name == kMicrophoneName) {
        return PermissionKind::kMicrophone;
    }
    return std::nullopt;
}

bool IsHostCharacter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
}

SitePermissionsLoadResult Invalid() { return {SitePermissionsError::kInvalid, {}}; }

}  // namespace

std::optional<std::string> PermissionOrigin(std::string_view url) {
    std::string lower(url);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    std::string_view rest = lower;
    std::string_view scheme;
    std::string_view default_port;
    if (rest.starts_with("https://")) {
        scheme = "https://";
        default_port = "443";
    } else if (rest.starts_with("http://")) {
        scheme = "http://";
        default_port = "80";
    } else {
        return std::nullopt;
    }
    rest.remove_prefix(scheme.size());
    const std::string_view authority = rest.substr(0, rest.find_first_of("/?#"));
    std::string_view host = authority;
    std::string_view port;
    if (authority.starts_with('[')) {
        const std::size_t close = authority.find(']');
        if (close == std::string_view::npos || close < 2 ||
            authority.substr(1, close - 1).find_first_not_of("0123456789abcdef:.") !=
                std::string_view::npos) {
            return std::nullopt;
        }
        host = authority.substr(0, close + 1);
        const std::string_view tail = authority.substr(close + 1);
        if (!tail.empty()) {
            if (tail.front() != ':') {
                return std::nullopt;
            }
            port = tail.substr(1);
        }
    } else {
        if (const std::size_t colon = authority.find(':'); colon != std::string_view::npos) {
            host = authority.substr(0, colon);
            port = authority.substr(colon + 1);
        }
        if (host.empty() || !std::all_of(host.begin(), host.end(), IsHostCharacter)) {
            return std::nullopt;
        }
    }
    std::string origin = std::string(scheme) + std::string(host);
    if (!port.empty()) {
        unsigned value = 0;
        const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), value);
        if (error != std::errc() || end != port.data() + port.size() || value > 65535) {
            return std::nullopt;
        }
        if (std::to_string(value) != default_port) {
            origin += ':' + std::to_string(value);
        }
    }
    return origin;
}

PermissionDecision SitePermissions::Decide(std::string_view space_key, std::string_view page_url,
                                           std::string_view requesting_url,
                                           const PermissionRequest& request) const {
    const std::optional<std::string> origin = PermissionOrigin(page_url);
    if (request.has_unlisted_kind || request.kinds.empty() || !origin.has_value() ||
        PermissionOrigin(requesting_url) != origin) {
        return PermissionDecision::kRefuse;
    }
    bool all_allowed = true;
    for (const PermissionKind kind : request.kinds) {
        const auto entry =
            std::find_if(entries_.begin(), entries_.end(), [&](const SitePermission& saved) {
                return saved.space_key == space_key && saved.kind == kind &&
                       saved.origin == *origin;
            });
        if (entry == entries_.end()) {
            all_allowed = false;
        } else if (!entry->allow) {
            return PermissionDecision::kBlock;
        }
    }
    return all_allowed ? PermissionDecision::kAllow : PermissionDecision::kAsk;
}

bool SitePermissions::Remember(std::string_view space_key, std::string_view origin,
                               PermissionKind kind, bool allow) {
    if (!IsValidWebDataKey(space_key) || PermissionOrigin(origin) != origin) {
        return false;
    }
    static_cast<void>(Forget(space_key, origin, kind));
    entries_.push_back({std::string(space_key), std::string(origin), kind, allow});
    return true;
}

bool SitePermissions::Forget(std::string_view space_key, std::string_view origin,
                             PermissionKind kind) {
    return std::erase_if(entries_, [&](const SitePermission& saved) {
               return saved.space_key == space_key && saved.kind == kind && saved.origin == origin;
           }) > 0;
}

void SitePermissions::RemoveSpace(std::string_view space_key) {
    std::erase_if(entries_,
                  [&](const SitePermission& saved) { return saved.space_key == space_key; });
}

SitePermissionsLoadResult LoadSitePermissions(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::exists(path, error) && !error) {
        return {};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return {SitePermissionsError::kFileReadError, {}};
    }
    const std::string content{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (in.bad()) {
        return {SitePermissionsError::kFileReadError, {}};
    }
    const std::optional<json::Value> root = json::Parser(content).Parse();
    if (!root.has_value() || !root->IsObject() || !root->HasRequiredInt("version") ||
        root->FindMember("version")->int_val != kSchemaVersion ||
        !root->HasRequiredArray("permissions")) {
        return Invalid();
    }
    SitePermissions permissions;
    for (const json::Value& value : root->FindMember("permissions")->array_val) {
        if (!value.IsObject() || !value.HasRequiredString("space") ||
            !value.HasRequiredString("origin") || !value.HasRequiredString("kind")) {
            return Invalid();
        }
        const std::optional<PermissionKind> kind =
            KindFromName(value.FindMember("kind")->string_val);
        if (!kind.has_value()) {
            continue;  // a kind of a newer Island
        }
        const json::Value* allow = value.FindMember("allow");
        if (allow == nullptr || !allow->IsBool() ||
            !permissions.Remember(value.FindMember("space")->string_val,
                                  value.FindMember("origin")->string_val, *kind, allow->bool_val)) {
            return Invalid();
        }
    }
    return {SitePermissionsError::kNone, std::move(permissions)};
}

SitePermissionsError SaveSitePermissions(const std::filesystem::path& path,
                                         const SitePermissions& permissions) {
    // Remember lets in only hex keys and normalized origins, so nothing needs escaping.
    std::string text = "{\"version\":" + std::to_string(kSchemaVersion) + ",\"permissions\":[";
    bool first = true;
    for (const SitePermission& saved : permissions.entries()) {
        text += std::string(first ? "" : ",") + "{\"space\":\"" + saved.space_key +
                "\",\"origin\":\"" + saved.origin + "\",\"kind\":\"" +
                std::string(KindName(saved.kind)) +
                "\",\"allow\":" + (saved.allow ? "true" : "false") + "}";
        first = false;
    }
    text += "]}\n";

    std::filesystem::path temporary = path;
    temporary += ".tmp";
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        return SitePermissionsError::kFileWriteError;
    }
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
#if !defined(_WIN32)
        // Before anything is written: the file names sites the person visited.
        std::filesystem::permissions(
            temporary, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
            std::filesystem::perm_options::replace, error);
        if (error) {
            return SitePermissionsError::kFileWriteError;
        }
#endif
        out << text;
        out.flush();
        if (!out) {
            return SitePermissionsError::kFileWriteError;
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(temporary, error);
        return SitePermissionsError::kFileWriteError;
    }
    return SitePermissionsError::kNone;
}

std::filesystem::path DefaultSitePermissionsFilePath() {
    return IslandDataDirectory() / "permissions.json";
}

}  // namespace island
