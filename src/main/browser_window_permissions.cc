#include <set>
#include <utility>

#include "browser_window.h"
#include "data_paths.h"
#include "include/cef_task.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "web_data.h"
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

json::Value BrowserWindow::SitePermissionsJson() const {
    auto entries = json::Value::MakeArray();
    for (const Space& space : spaces_) {
        for (const SitePermission& saved : permissions_->permissions().entries()) {
            if (saved.space_key != space.web_data_key()) {
                continue;
            }
            entries.Push(
                json::Value::MakeObject()
                    .Set("space_id", json::Value::Int(static_cast<std::int64_t>(space.id().value)))
                    .Set("space", json::Value::String(space.name()))
                    .Set("origin", json::Value::String(saved.origin))
                    .Set("kind",
                         json::Value::String(saved.kind == PermissionKind::kCamera ? "camera"
                                                                                   : "microphone"))
                    .Set("allow", json::Value::Bool(saved.allow)));
        }
    }
    return entries;
}

void BrowserWindow::RemoveSitePermission(const json::Value& message) {
    const json::Value* space_id = message.FindMember("space_id");
    const std::string_view kind = message.StringOr("kind", "");
    if (space_id == nullptr || !space_id->IsInt() || (kind != "camera" && kind != "microphone")) {
        return;
    }
    // The page names a space by id: the key the answers are saved under stays in the window.
    for (const Space& space : spaces_) {
        if (static_cast<std::int64_t>(space.id().value) == space_id->int_val) {
            const bool saved = permissions_->Forget(
                space.web_data_key(), message.StringOr("origin", ""),
                kind == "camera" ? PermissionKind::kCamera : PermissionKind::kMicrophone);
            settings_message_ =
                saved ? std::string()
                      : "The answer was removed, but that could not be saved. It may be back after "
                        "a restart.";
        }
    }
    ScheduleLocalPagesRender();
}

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
    if (closing_ || full_agent_ || close_card_asking() || FindTabById(tab) == nullptr) {
        callback->Cancel();
        return;
    }
    const std::optional<std::string> space_key = PermissionSpaceKey(tab);
    if (!space_key) {
        callback->Cancel();
        return;
    }
    const std::uint64_t waiting = permissions_->pending() ? permissions_->pending()->number : 0;
    const Tab* shown = ShownTab();
    // A saved Allow the system refuses would fail without a word: the card says why instead.
    const bool system_refuses = ((requested & CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE) != 0 &&
                                 system_blocks_(PermissionKind::kCamera)) ||
                                ((requested & CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE) != 0 &&
                                 system_blocks_(PermissionKind::kMicrophone));
    permissions_->Submit(
        {.tab = tab,
         .space_key = *space_key,
         .page_url = page_url,
         .requesting_url = requesting_url,
         .request = MediaRequest(requested),
         .tab_is_shown = shown != nullptr && shown->id() == tab && !show_internal_page_,
         .ask_again = FindTabById(tab)->asks_again() || FollowsAgent() || system_refuses,
         .resolve = [callback, requested, system = system_media_](bool allow) {
             if (!allow) {
                 callback->Cancel();
                 return;
             }
             // The system may still refuse, and a page told yes would wait for a device it
             // never gets.
             system((requested & CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE) != 0,
                    (requested & CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE) != 0,
                    [callback, requested](bool granted) {
                        if (granted) {
                            callback->Continue(requested);
                        } else {
                            callback->Cancel();
                        }
                    });
         }});
    // Only a new question shows the card: a refused request must not bring it back.
    if (permissions_->pending() && permissions_->pending()->number != waiting) {
        ShowPermissionCard();
    }
}

std::optional<std::string> BrowserWindow::PermissionSpaceKey(TabId tab) {
    const Tab* found = FindTabById(tab);
    if (found != nullptr && found->browser() != nullptr) {
        // A favorite keeps the profile of the space it was opened in, so ask its page.
        const auto context = found->browser()->GetHost()->GetRequestContext();
        for (const Space& space : spaces_) {
            const auto own = space.existing_request_context();
            if (own != nullptr && own->IsSame(context)) {
                return space.web_data_key();
            }
        }
        return std::nullopt;
    }
    const auto location = TabLocation(tab);
    return location ? std::optional<std::string>(spaces_[location->first].web_data_key())
                    : std::nullopt;
}

void BrowserWindow::NoteAgentAction(std::optional<TabId> tab) {
    last_agent_action_ = ConfirmationNow();
    if (Tab* used = tab ? FindTabById(*tab) : nullptr) {
        agent_task_tabs_.insert(tab->value);
        used->SetTypedUrl({});
        used->SetTypedTarget({});
        SetTabAsksAgain(*used, true);
    }
}

void BrowserWindow::NoteAgentViewChange() {
    NoteAgentAction(shown_tab_id());
    if (!spaces_.empty() && active_space().split()) {
        NoteAgentAction(active_space().split()->first);
        NoteAgentAction(active_space().split()->second);
    }
}

void BrowserWindow::SetTabAsksAgain(Tab& tab, bool asks) {
    if (tab.asks_again() != asks) {
        MarkSessionDirty();
    }
    tab.SetAsksAgain(asks);
    for (const auto& [key, favorite] : virtual_tabs_) {
        if (favorite.id() == tab.id()) {
            favorite_tabs_.SetConfirmSavedAccess(key, asks);
        }
    }
}

void BrowserWindow::NoteTypedAddress(const std::string& url) {
    if (Tab* shown = ShownTab()) {
        shown->SetTypedUrl(url);
        shown->SetTypedTarget({});
    }
}

namespace {

// An address without its fragment and final slash, which Chromium may add to a bare host.
std::string_view Comparable(std::string_view url) {
    url = url.substr(0, url.find('#'));
    if (url.ends_with('/')) {
        url.remove_suffix(1);
    }
    return url;
}

}  // namespace

void BrowserWindow::NoteBrowseStart(TabId tab, std::string_view url, bool is_redirect) {
    Tab* found = FindTabById(tab);
    if (found == nullptr || found->typed_url().empty()) {
        return;
    }
    if (!is_redirect && Comparable(url) != Comparable(found->typed_url())) {
        // A navigation to somewhere else: the typed address is not loading any more.
        found->SetTypedUrl({});
        found->SetTypedTarget({});
    } else if (!is_redirect || !found->typed_target().empty()) {
        found->SetTypedTarget(std::string(url));
    }
}

void BrowserWindow::NoteCommittedPage(TabId tab, std::string_view url) {
    Tab* found = FindTabById(tab);
    if (found != nullptr && !found->typed_target().empty() &&
        Comparable(url) == Comparable(found->typed_target())) {
        found->SetTypedUrl({});
        found->SetTypedTarget({});
        SetTabAsksAgain(*found, false);
    }
}

void BrowserWindow::GiveSpacesWebDataKeysForTest() {
    for (Space& space : spaces_) {
        if (!IsValidWebDataKey(space.web_data_key())) {
            space.SetWebDataKey(NewWebDataKey());
        }
    }
}

bool BrowserWindow::FollowsAgent() const {
    // The same five seconds a click stays a user gesture in Chromium.
    constexpr std::chrono::seconds kAfterAction{5};
    return AgentTurnOpen() ||
           (last_agent_action_ && ConfirmationNow() - *last_agent_action_ < kAfterAction);
}

void BrowserWindow::ShowPermissionCard() {
    const auto& pending = permissions_->pending();
    if (!MayShowPermissionCard(pending.has_value(), DialogBrowserToShow().has_value(),
                               close_card_asking())) {
        return;
    }
    // The card needs the chrome back: a page in full screen would hide it.
    if (page_fullscreen_.tab().has_value()) {
        EndPageFullscreen();
    }
    if (window_ == nullptr || chrome_ == nullptr) {
        return;
    }
    if (permission_card_ == nullptr) {
        permission_card_ = std::make_unique<PermissionCardOverlay>(
            *this, window_, ResolvedTokens(ResolvedChromeTheme()));
    }
    const bool camera_blocked = system_blocks_(PermissionKind::kCamera);
    const bool microphone_blocked = system_blocks_(PermissionKind::kMicrophone);
    permission_card_->Show(
        pending->number,
        MakePermissionCardText(pending->origin, pending->kinds, camera_blocked, microphone_blocked),
        PermissionAnchorBounds());
}

CefRect BrowserWindow::PermissionAnchorBounds() const {
    const Tab* shown = ShownTab();
    const CefRefPtr<CefBrowserView> view = shown != nullptr ? shown->browser_view() : nullptr;
    CefPoint origin(0, 0);
    if (view == nullptr || !view->ConvertPointToWindow(origin)) {
        return CefRect();
    }
    const CefRect bounds = view->GetBounds();
    return CefRect(origin.x, origin.y, bounds.width, bounds.height);
}

void BrowserWindow::OnPermissionChosen(std::uint64_t number, bool allow) {
    // Posted: hiding the card destroys the button that is still handling the press.
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AnswerPermission,
                                                            CefRefPtr<BrowserWindow>(this), number,
                                                            std::optional<bool>(allow))));
}

void BrowserWindow::OnPermissionCardClosed(std::uint64_t number) {
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::AnswerPermission,
                                                            CefRefPtr<BrowserWindow>(this), number,
                                                            std::optional<bool>())));
}

void BrowserWindow::AnswerPermission(std::uint64_t number, std::optional<bool> allow) {
    CEF_REQUIRE_UI_THREAD();
    if (permissions_ == nullptr || !permissions_->pending() ||
        permissions_->pending()->number != number) {
        return;
    }
    if (permission_card_ != nullptr) {
        permission_card_->Hide();
    }
    if (allow) {
        if (Tab* asking = FindTabById(permissions_->pending()->tab)) {
            SetTabAsksAgain(*asking, false);
        }
        permissions_->Choose(*allow);
        ScheduleLocalPagesRender();
    } else {
        permissions_->Dismiss();
    }
}

void BrowserWindow::DropPermissionPrompt() {
    if (permissions_ == nullptr || !permissions_->pending()) {
        return;
    }
    AnswerPermission(permissions_->pending()->number, std::nullopt);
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
