#include "permission_prompts.h"

#include <cstdio>
#include <system_error>
#include <utility>

namespace island {

PermissionPrompts::PermissionPrompts(std::filesystem::path file) : file_(std::move(file)) {
    if (file_.empty()) {
        return;
    }
    SitePermissionsLoadResult load = LoadSitePermissions(file_);
    if (load.error == SitePermissionsError::kNone) {
        permissions_ = std::move(load.permissions);
        return;
    }
    keep_unreadable_copy_ = true;
    std::fputs("Island could not read the saved site permissions and will ask again.\n", stderr);
}

PermissionPrompts::~PermissionPrompts() { Dismiss(); }

void PermissionPrompts::Submit(PermissionAsk ask) {
    const PermissionDecision decision =
        permissions_.Decide(ask.space_key, ask.page_url, ask.requesting_url, ask.request);
    const bool allowed = decision == PermissionDecision::kAllow;
    if (allowed && ask.tab_is_shown && !ask.ask_again) {
        ask.resolve(true);
        return;
    }
    const std::optional<std::string> origin = PermissionOrigin(ask.requesting_url);
    const bool may_ask = allowed || decision == PermissionDecision::kAsk;
    if (!may_ask || !ask.tab_is_shown || pending_ || !origin) {
        ask.resolve(false);
        return;
    }
    pending_ = PermissionPrompt{.number = ++last_number_,
                                .tab = ask.tab,
                                .space_key = std::move(ask.space_key),
                                .origin = *origin,
                                .kinds = std::move(ask.request.kinds)};
    resolve_ = std::move(ask.resolve);
}

void PermissionPrompts::Choose(bool allow) {
    if (!pending_) {
        return;
    }
    bool changed = false;
    for (const PermissionKind kind : pending_->kinds) {
        changed =
            permissions_.Remember(pending_->space_key, pending_->origin, kind, allow) || changed;
    }
    if (changed) {
        Save();
    }
    // Cleared first: resolving can make the page ask again.
    pending_.reset();
    std::exchange(resolve_, nullptr)(allow);
}

void PermissionPrompts::Dismiss() {
    if (!pending_) {
        return;
    }
    pending_.reset();
    std::exchange(resolve_, nullptr)(false);
}

bool PermissionPrompts::Forget(std::string_view space_key, std::string_view origin,
                               PermissionKind kind) {
    if (!permissions_.Forget(space_key, origin, kind)) {
        return true;
    }
    return Save();
}

void PermissionPrompts::RemoveSpace(const std::string& space_key) {
    if (pending_ && pending_->space_key == space_key) {
        Dismiss();
    }
    const std::size_t before = permissions_.entries().size();
    permissions_.RemoveSpace(space_key);
    if (permissions_.entries().size() != before) {
        Save();
    }
}

void PermissionPrompts::RetainSpaces(const std::set<std::string>& live_keys) {
    std::set<std::string> gone;
    for (const SitePermission& entry : permissions_.entries()) {
        if (!live_keys.contains(entry.space_key)) {
            gone.insert(entry.space_key);
        }
    }
    for (const std::string& key : gone) {
        RemoveSpace(key);
    }
}

bool PermissionPrompts::Save() {
    if (file_.empty()) {
        return true;
    }
    if (keep_unreadable_copy_) {
        std::error_code error;
        std::filesystem::copy_file(file_, std::filesystem::path(file_.string() + ".invalid.bak"),
                                   std::filesystem::copy_options::overwrite_existing, error);
        if (error) {
            std::fputs("Island did not save site permissions: the old file cannot be copied.\n",
                       stderr);
            return false;
        }
        keep_unreadable_copy_ = false;
    }
    if (SaveSitePermissions(file_, permissions_) != SitePermissionsError::kNone) {
        std::fputs("Island could not save site permissions.\n", stderr);
        return false;
    }
    return true;
}

}  // namespace island
