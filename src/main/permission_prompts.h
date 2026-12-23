#ifndef ISLAND_PERMISSION_PROMPTS_H_
#define ISLAND_PERMISSION_PROMPTS_H_

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "site_permissions.h"
#include "tab.h"

namespace island {

// One camera or microphone request as the window received it.
struct PermissionAsk {
    TabId tab;
    std::string space_key;
    std::string page_url;
    std::string requesting_url;
    PermissionRequest request;
    bool tab_is_shown = false;
    // Show the card even though an Allow is saved.
    bool ask_again = false;
    // Called exactly once.
    std::function<void(bool allow)> resolve;
};

// What the card asks the person.
struct PermissionPrompt {
    // Never reused, so a late answer cannot land on a later request.
    std::uint64_t number = 0;
    TabId tab;
    std::string space_key;
    std::string origin;
    std::vector<PermissionKind> kinds;
};

// Decides requests from the saved answers and holds the one that waits for the person. CEF-free.
class PermissionPrompts final {
  public:
    // An empty `file` keeps answers in memory only.
    explicit PermissionPrompts(std::filesystem::path file);
    ~PermissionPrompts();

    PermissionPrompts(const PermissionPrompts&) = delete;
    PermissionPrompts& operator=(const PermissionPrompts&) = delete;

    // Refuses at once what the saved answers or the rules refuse. A saved Allow is applied only
    // to the tab on screen, and not when `ask_again` is set. Otherwise the
    // request waits, unless its tab is not on screen or another one is already waiting: then it is
    // refused and nothing is saved.
    void Submit(PermissionAsk ask);
    // The person's answer to the waiting request, saved for its site.
    void Choose(bool allow);
    // Refuses the waiting request and saves nothing.
    void Dismiss();

    [[nodiscard]] const std::optional<PermissionPrompt>& pending() const noexcept {
        return pending_;
    }
    [[nodiscard]] const SitePermissions& permissions() const noexcept { return permissions_; }

    // Removes one saved answer; the site is asked about again. False if the removal could not be
    // written, so it would be back after a restart.
    bool Forget(std::string_view space_key, std::string_view origin, PermissionKind kind);
    // Forgets a deleted space.
    void RemoveSpace(const std::string& space_key);
    // Forgets every space that is not in `live_keys`.
    void RetainSpaces(const std::set<std::string>& live_keys);

  private:
    bool Save();

    std::filesystem::path file_;
    SitePermissions permissions_;
    bool keep_unreadable_copy_ = false;
    std::optional<PermissionPrompt> pending_;
    std::function<void(bool)> resolve_;
    std::uint64_t last_number_ = 0;
};

}  // namespace island

#endif  // ISLAND_PERMISSION_PROMPTS_H_
