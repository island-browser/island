#include <set>
#include <utility>

#include "browser_window.h"
#include "data_paths.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#if defined(__APPLE__)
#include "macos/media_access_mac.h"
#endif

namespace island {
namespace {

[[nodiscard]] PermissionRequest MediaRequest(std::uint32_t requested) {
    PermissionRequest request;
    if ((requested & CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE) != 0) {
        request.kinds.push_back(PermissionKind::kCamera);
    }
    if ((requested & CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE) != 0) {
        request.kinds.push_back(PermissionKind::kMicrophone);
    }
    constexpr std::uint32_t kDevices =
        CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE | CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE;
    request.has_unlisted_kind = (requested & ~kDevices) != 0;
    return request;
}

}  // namespace

CefRefPtr<CefPermissionHandler> BrowserWindow::GetPermissionHandler() { return this; }

bool BrowserWindow::OnRequestMediaAccessPermission(CefRefPtr<CefBrowser> browser,
                                                   CefRefPtr<CefFrame>,
                                                   const CefString& requesting_origin,
                                                   std::uint32_t requested_permissions,
                                                   CefRefPtr<CefMediaAccessCallback> callback) {
    CEF_REQUIRE_UI_THREAD();
    const Tab* owner = FindTabByBrowser(browser);
    if (owner == nullptr || browser->GetMainFrame() == nullptr) {
        callback->Cancel();
        return true;
    }
    RequestMediaAccess(owner->id(), browser->GetMainFrame()->GetURL().ToString(),
                       requesting_origin.ToString(), requested_permissions, callback);
    return true;
}

void BrowserWindow::InitializeSitePermissions() {
    // Without stored site data nothing about a site is written either.
    const bool stored = persist_session_ && !web_data_root_.empty();
    permissions_ = std::make_unique<PermissionPrompts>(stored ? DefaultSitePermissionsFilePath()
                                                              : std::filesystem::path());
    // A session that failed to load says nothing about which spaces exist.
    if (stored && session_loaded_for_web_data_) {
        std::set<std::string> live;
        for (const Space& space : spaces_) {
            live.insert(space.web_data_key());
        }
        permissions_->RetainSpaces(live);
    }
}

void BrowserWindow::RequestMediaAccess(TabId tab, const std::string& page_url,
                                       const std::string& requesting_url, std::uint32_t requested,
                                       CefRefPtr<CefMediaAccessCallback> callback) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || FindTabById(tab) == nullptr) {
        callback->Cancel();
        return;
    }
    const auto location = TabLocation(tab);
    const Space& space = location ? spaces_[location->first] : active_space();
    const Tab* shown = ShownTab();
    permissions_->Submit(
        {.tab = tab,
         .space_key = space.web_data_key(),
         .page_url = page_url,
         .requesting_url = requesting_url,
         .request = MediaRequest(requested),
         .tab_is_shown = shown != nullptr && shown->id() == tab && !show_internal_page_,
         .resolve = [callback, requested](bool allow) {
             if (allow) {
                 callback->Continue(requested);
             } else {
                 callback->Cancel();
             }
         }});
    ShowPermissionCard();
}

void BrowserWindow::ShowPermissionCard() {
    const auto& pending = permissions_->pending();
    if (!pending || window_ == nullptr || chrome_ == nullptr) {
        return;
    }
    if (permission_card_ == nullptr) {
        permission_card_ = std::make_unique<PermissionCardOverlay>(
            *this, window_, ResolvedTokens(ResolvedChromeTheme()));
    }
    bool camera_blocked = false;
    bool microphone_blocked = false;
#if defined(__APPLE__)
    camera_blocked = SystemBlocksMedia(PermissionKind::kCamera);
    microphone_blocked = SystemBlocksMedia(PermissionKind::kMicrophone);
#endif
    permission_card_->Show(
        MakePermissionCardText(pending->origin, pending->kinds, camera_blocked, microphone_blocked),
        FindAnchorBounds());
}

void BrowserWindow::OnPermissionChosen(bool allow) {
    // Posted: hiding the card destroys the button that is still handling the press.
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AnswerPermission,
                                                            CefRefPtr<BrowserWindow>(this),
                                                            std::optional<bool>(allow))));
}

void BrowserWindow::OnPermissionCardClosed() {
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AnswerPermission,
                                                            CefRefPtr<BrowserWindow>(this),
                                                            std::optional<bool>())));
}

void BrowserWindow::AnswerPermission(std::optional<bool> allow) {
    CEF_REQUIRE_UI_THREAD();
    if (permissions_ == nullptr) {
        return;
    }
    if (permission_card_ != nullptr) {
        permission_card_->Hide();
    }
    if (allow) {
        permissions_->Choose(*allow);
    } else {
        permissions_->Dismiss();
    }
}

void BrowserWindow::DropPermissionPrompt() {
    if (permissions_ == nullptr || !permissions_->pending()) {
        return;
    }
    AnswerPermission(std::nullopt);
}

void BrowserWindow::DropPermissionPromptForTab(TabId tab) {
    if (permissions_ != nullptr && permissions_->pending() && permissions_->pending()->tab == tab) {
        DropPermissionPrompt();
    }
}

void BrowserWindow::ForgetSpacePermissions(const std::string& space_key) {
    if (permissions_ == nullptr) {
        return;
    }
    if (permissions_->pending() && permissions_->pending()->space_key == space_key) {
        DropPermissionPrompt();
    }
    permissions_->RemoveSpace(space_key);
}

}  // namespace island
