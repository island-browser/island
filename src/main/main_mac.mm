#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app_runtime.h"
#include "browser_command.h"
#include "dev_capture.h"
#include "include/base/cef_logging.h"
#include "include/cef_application_mac.h"
#include "include/wrapper/cef_helpers.h"
#include "include/wrapper/cef_library_loader.h"
#include "island_app.h"
#include "keymap.h"
#include "macos/keymap_menu_mac.h"
#include "press_gate.h"
#include "space_icon.h"
#include "startup_options.h"

@interface IslandApplication : NSApplication <CefAppProtocol> {
  @private
    BOOL handling_send_event_;
    BOOL stays_in_background_;
    island::IslandApp* escape_app_;
}

// Set for --island-dev-display runs. CEF activates the app whenever it shows a window or an
// overlay (makeKeyAndOrderFront: followed by activateIgnoringOtherApps:) and has no inactive
// variant, so the activation is dropped here, for every caller at once.
@property(nonatomic, assign) BOOL staysInBackground;
// While macOS animates into full screen, an Escape reaches neither the page nor the menu, so it
// is taken here.
@property(nonatomic, assign) island::IslandApp* escapeApp;
- (BOOL)isHandlingSendEvent;
- (void)setHandlingSendEvent:(BOOL)handling_send_event;
@end

@implementation IslandApplication
@synthesize staysInBackground = stays_in_background_;
@synthesize escapeApp = escape_app_;

- (void)activateIgnoringOtherApps:(BOOL)ignore_other_apps {
    if (!stays_in_background_) {
        [super activateIgnoringOtherApps:ignore_other_apps];
    }
}

- (BOOL)isHandlingSendEvent {
    return handling_send_event_;
}

- (void)setHandlingSendEvent:(BOOL)handling_send_event {
    handling_send_event_ = handling_send_event;
}

- (void)sendEvent:(NSEvent*)event {
    CefScopedSendingEvent sending_event;
    if (event.type == NSEventTypeKeyDown && event.characters.length == 1) {
        const bool command = (event.modifierFlags & NSEventModifierFlagCommand) != 0;
        const unichar character = [event.characters characterAtIndex:0];
        if (island::IsHeldQuit(event.isARepeat, command, character) ||
            (island::IsHeldShortcut(
                 event.isARepeat,
                 (event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl |
                                         NSEventModifierFlagOption)) != 0,
                 character) &&
             escape_app_ != nullptr && escape_app_->CloseCardAsking())) {
            return;
        }
    }
    constexpr unsigned short kEscape = 53;
    constexpr NSEventModifierFlags kModifiers = NSEventModifierFlagCommand |
                                                NSEventModifierFlagControl |
                                                NSEventModifierFlagOption | NSEventModifierFlagShift;
    if (escape_app_ != nullptr && event.type == NSEventTypeKeyDown && event.keyCode == kEscape &&
        (event.modifierFlags & kModifiers) == 0 &&
        (escape_app_->EscapeLeavesPageFullscreen() || escape_app_->EscapeAnswersPageDialog()) &&
        // Only the browser's own window, and not while a sheet is open on it.
        event.window == static_cast<NSView*>(escape_app_->WindowViewHandle()).window &&
        event.window.attachedSheet == nil) {
        escape_app_->RunEscapeShortcut();
        return;
    }
    // A page waiting on a question would keep the key, so the menu is asked first.
    if (escape_app_ != nullptr && event.type == NSEventTypeKeyDown &&
        (event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0 &&
        escape_app_->ShortcutsSkipPage() &&
        event.window == static_cast<NSView*>(escape_app_->WindowViewHandle()).window &&
        event.window.attachedSheet == nil && [[NSApp mainMenu] performKeyEquivalent:event]) {
        return;
    }
    [super sendEvent:event];
}

- (void)terminate:(id)sender {
    NSArray<NSWindow*>* windows = [NSApp windows];
    if ([windows count] == 0) {
        CefQuitMessageLoop();
        return;
    }

    for (NSWindow* window in windows) {
        [window performClose:sender];
    }
}
@end

@interface IslandMenuActions : NSObject <NSMenuItemValidation> {
  @private
    island::IslandApp* app_;
}

- (instancetype)initWithApp:(island::IslandApp*)app;
- (void)invalidate;
- (void)goBack:(id)sender;
- (void)goForward:(id)sender;
- (void)reload:(id)sender;
- (void)focusAddress:(id)sender;
- (void)openSearchPalette:(id)sender;
- (void)openCommandPalette:(id)sender;
- (void)toggleSidebar:(id)sender;
- (void)toggleAgentPanel:(id)sender;
- (void)togglePinTab:(id)sender;
- (void)openSettings:(id)sender;
- (void)openBookmarks:(id)sender;
- (void)openHistory:(id)sender;
- (void)openTabOverview:(id)sender;
- (void)showCheatsheet:(id)sender;
- (void)newTab:(id)sender;
- (void)closeTab:(id)sender;
- (void)selectNextTab:(id)sender;
- (void)selectPreviousTab:(id)sender;
- (void)selectNumberedTab:(id)sender;
- (void)selectLastTab:(id)sender;
- (void)runKeyAction:(id)sender;
- (BOOL)validateMenuItem:(NSMenuItem*)item;
- (void)newSpace:(id)sender;
- (void)closeSpace:(id)sender;
- (void)routeCurrentSite:(id)sender;
- (void)beginSpaceRenaming:(id)sender;
- (void)openSpaceMenu:(id)sender;
- (void)setActiveSpaceIcon:(id)sender;
- (void)moveSpaceLeft:(id)sender;
- (void)moveSpaceRight:(id)sender;
- (void)toggleSplit:(id)sender;
- (void)moveDividerLeft:(id)sender;
- (void)moveDividerRight:(id)sender;
- (void)showWelcome:(id)sender;
- (void)useSystemTheme:(id)sender;
- (void)useLightTheme:(id)sender;
- (void)useDarkTheme:(id)sender;
@end

@implementation IslandMenuActions
- (instancetype)initWithApp:(island::IslandApp*)app {
    self = [super init];
    if (self != nil) {
        app_ = app;
    }
    return self;
}

- (void)invalidate {
    app_ = nullptr;
}

- (void)goBack:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kBack);
    }
}

- (void)goForward:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kForward);
    }
}

- (void)reload:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kReload);
    }
}

- (void)focusAddress:(id)sender {
    if (app_ != nullptr) {
        app_->BeginAddressEditing();
    }
}

- (void)openSearchPalette:(id)sender {
    if (app_ != nullptr) {
        app_->ShowSearchPalette();
    }
}

- (void)openCommandPalette:(id)sender {
    if (app_ != nullptr) {
        app_->ShowCommandPalette();
    }
}

- (void)beginSpaceRenaming:(id)sender {
    if (app_ != nullptr) {
        app_->BeginSpaceRenaming();
    }
}

- (void)openSpaceMenu:(id)sender {
    if (app_ != nullptr) {
        app_->OpenSpaceMenu();
    }
}

- (void)setActiveSpaceIcon:(id)sender {
    if (app_ == nullptr || ![sender isKindOfClass:[NSMenuItem class]]) {
        return;
    }
    NSString* icon = [sender representedObject];
    app_->SetActiveSpaceIcon(icon != nil ? std::string([icon UTF8String]) : std::string());
}

- (void)moveSpaceLeft:(id)sender {
    if (app_ != nullptr) {
        app_->MoveSpaceLeft();
    }
}

- (void)moveSpaceRight:(id)sender {
    if (app_ != nullptr) {
        app_->MoveSpaceRight();
    }
}

- (void)toggleSplit:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kToggleSplit);
    }
}

- (void)moveDividerLeft:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kMoveDividerLeft);
    }
}

- (void)moveDividerRight:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kMoveDividerRight);
    }
}

- (void)showWelcome:(id)sender {
    if (app_ != nullptr) {
        app_->ShowWelcomeFlow();
    }
}

- (void)useSystemTheme:(id)sender {
    if (app_ != nullptr) {
        app_->SetThemePreference(island::ThemePreference::kSystem);
    }
}

- (void)useLightTheme:(id)sender {
    if (app_ != nullptr) {
        app_->SetThemePreference(island::ThemePreference::kLight);
    }
}

- (void)useDarkTheme:(id)sender {
    if (app_ != nullptr) {
        app_->SetThemePreference(island::ThemePreference::kDark);
    }
}

- (void)toggleSidebar:(id)sender {
    if (app_ != nullptr) {
        app_->ToggleSidebar();
    }
}

- (void)toggleAgentPanel:(id)sender {
    if (app_ != nullptr) {
        app_->ToggleAgentPanel();
    }
}

- (void)openSettings:(id)sender {
    if (app_ != nullptr) {
        app_->OpenSettings();
    }
}

- (void)openBookmarks:(id)sender {
    if (app_ != nullptr) {
        app_->OpenBookmarksPage();
    }
}

- (void)openHistory:(id)sender {
    if (app_ != nullptr) {
        app_->OpenHistoryPage();
    }
}

// The shortcut cheatsheet; the dev `cheatsheet` action uses it too.
- (void)showCheatsheet:(id)sender {
    if (app_ != nullptr) {
        app_->RunKeyAction(island::KeyAction::kShowCheatsheet);
    }
}

- (void)openTabOverview:(id)sender {
    if (app_ != nullptr) {
        app_->ToggleTabOverview();
    }
}

- (void)togglePinTab:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kTogglePinTab);
    }
}

- (void)newTab:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kNewTab);
    }
}

- (void)closeTab:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kCloseTab);
    }
}

// Cmd/Ctrl+Shift+[ and Cmd/Ctrl+Shift+] are previous/next tab: Cmd+[ and Cmd+]
// already own Back/Forward, so the plain bracket keys stay navigation-only.
- (void)selectNextTab:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kNextTab);
    }
}

- (void)selectPreviousTab:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kPreviousTab);
    }
}

- (void)selectNumberedTab:(id)sender {
    if (app_ != nullptr && [sender isKindOfClass:[NSMenuItem class]]) {
        app_->SelectActiveSpaceTabIndex(static_cast<std::size_t>([sender tag] - 1));
    }
}

- (void)newSpace:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kNewSpace);
    }
}

- (void)closeSpace:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kCloseSpace);
    }
}

// Cmd+9 selects the last tab, whatever the tab count.
- (void)selectLastTab:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kSelectLastTab);
    }
}

// The Phase 4 shortcuts: the menu item's tag is the KeyAction plus one.
- (void)runKeyAction:(id)sender {
    if (app_ != nullptr && [sender isKindOfClass:[NSMenuItem class]]) {
        app_->RunKeyAction(static_cast<island::KeyAction>([sender tag] - 1));
    }
}

// Escape leaves a full-screen page first, and otherwise stops loading.
- (void)runEscape:(id)sender {
    if (app_ != nullptr) {
        app_->RunEscapeShortcut();
    }
}

// Stop Loading is enabled only while the page loads. Its Escape twin also
// needs no overlay, so Escape still reaches palettes, Settings, and fields.
- (void)routeCurrentSite:(id)sender {
    if (app_ != nullptr) {
        app_->RouteCurrentSite();
    }
}

- (BOOL)validateMenuItem:(NSMenuItem*)item {
    if ([item action] == @selector(routeCurrentSite:)) {
        const std::string title = app_ != nullptr ? app_->CurrentRouteMenuTitle() : "";
        [item setTitle:title.empty() ? @"Always Open This Site in Current Space"
                                     : [NSString stringWithUTF8String:title.c_str()]];
        return !title.empty();
    }
    if ([item action] == @selector(setActiveSpaceIcon:)) {
        if (app_ == nullptr) {
            return NO;
        }
        NSString* icon = [item representedObject];
        const std::string selected = app_->ActiveSpaceIconId();
        const std::string candidate = icon != nil ? std::string([icon UTF8String]) : std::string();
        [item setState:selected == candidate ? NSControlStateValueOn : NSControlStateValueOff];
        return YES;
    }
    if ([item action] == @selector(runEscape:)) {
        return app_ != nullptr && app_->CanStopLoadingWithEscape() ? YES : NO;
    }
    if ([item action] != @selector(runKeyAction:)) {
        return YES;
    }
    if (app_ == nullptr) {
        return NO;
    }
    if (static_cast<island::KeyAction>([item tag] - 1) != island::KeyAction::kStopLoading) {
        return YES;
    }
    return app_->CanStopLoading() ? YES : NO;
}
@end

namespace {

class MenuActionsReleaseObserver final : public island::IslandAppReleaseObserver {
  public:
    explicit MenuActionsReleaseObserver(IslandMenuActions* menu_actions)
        : menu_actions_(menu_actions) {}

    void OnBeforeIslandAppRelease() override {
        static_cast<IslandApplication*>(NSApp).escapeApp = nullptr;
        [menu_actions_ invalidate];
    }

  private:
    IslandMenuActions* menu_actions_;
};

// --- Developer capture (see dev_capture.h) --------------------------------

// Maps a dev action name to the menu selector that performs it, so a capture
// exercises exactly the path a user's menu or key equivalent takes.
SEL DevActionSelector(const std::string& action) {
    const std::string_view selector = island::DevActionSelectorName(action);
    if (selector.empty()) {
        return nullptr;
    }
    return NSSelectorFromString([NSString stringWithUTF8String:std::string(selector).c_str()]);
}

// Composites every visible window of this process (the browser window plus
// any overlay child windows) inside the main window's frame. Capturing one's
// own windows needs no screen-recording permission.
bool CaptureOwnWindows(const std::string& path) {
    NSWindow* main_window = nil;
    NSMutableArray* window_ids = [NSMutableArray array];
    for (NSWindow* window in [NSApp windows]) {
        if (![window isVisible] || [window windowNumber] <= 0) {
            continue;
        }
        [window_ids addObject:@([window windowNumber])];
        if (main_window == nil ||
            window.frame.size.width * window.frame.size.height >
                main_window.frame.size.width * main_window.frame.size.height) {
            main_window = window;
        }
    }
    if (main_window == nil) {
        return false;
    }
    // CGWindowList uses top-left-origin global coordinates.
    const CGFloat screen_height = NSMaxY([[NSScreen screens][0] frame]);
    const NSRect frame = main_window.frame;
    const CGRect bounds = CGRectMake(frame.origin.x, screen_height - NSMaxY(frame),
                                     frame.size.width, frame.size.height);
    // The array is composited front to back, so the browser window goes last
    // and its overlay child windows stay on top of it.
    [window_ids removeObject:@([main_window windowNumber])];
    [window_ids addObject:@([main_window windowNumber])];
    CFMutableArrayRef ids = CFArrayCreateMutable(kCFAllocatorDefault, 0, nullptr);
    for (NSNumber* number in window_ids) {
        CFArrayAppendValue(
            ids, reinterpret_cast<const void*>(static_cast<uintptr_t>([number unsignedIntValue])));
    }
    CGImageRef image = CGWindowListCreateImageFromArray(bounds, ids, kCGWindowImageBestResolution);
    CFRelease(ids);
    if (image == nullptr) {
        return false;
    }
    NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image];
    CGImageRelease(image);
    NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    const BOOL written = [png writeToFile:[NSString stringWithUTF8String:path.c_str()]
                               atomically:YES];
    [bitmap release];
    return written == YES;
}

// Parameterized dev actions that have no menu item: `navigate:<address>` submits the address
// the way the address bar does, `sidebar:expanded|collapsed` sets the persistent sidebar state,
// `peek:<address>` opens the peek card, `sleep_tabs` probes and sleeps idle tabs, and
// `sleep_report` logs how many tabs sleep, `find:<text>` opens the find bar on a query, and
// `key:<id>` runs a keymap action.
// `research:<question>` starts a Research task and `open_report` opens the newest report.
// `favorite:global:<i>` and `favorite:space:<i>` show a sidebar favorite (zero-based), and
// `focus:global_favorite:<i>` moves keyboard focus to a global strip icon.
bool RunParameterizedDevAction(island::IslandApp* app, const std::string& action) {
    constexpr std::string_view kNavigate = "navigate:";
    if (app == nullptr) {
        return false;
    }
    if (action.compare(0, kNavigate.size(), kNavigate) == 0) {
        app->NavigateActiveTab(action.substr(kNavigate.size()));
        return true;
    }
    if (const std::optional<island::DevSpaceIconAction> space_icon =
            island::ParseDevSpaceIconAction(action)) {
        app->SetSpaceIconForDev(space_icon->index, space_icon->icon_id);
        return true;
    }
    constexpr std::string_view kFavorite = "favorite:";
    if (action.compare(0, kFavorite.size(), kFavorite) == 0) {
        const std::string rest = action.substr(kFavorite.size());
        const std::size_t colon = rest.find(':');
        const std::string scope = colon == std::string::npos ? "" : rest.substr(0, colon);
        if ((scope == "global" || scope == "space") && colon != std::string::npos) {
            const std::size_t index = std::strtoul(rest.c_str() + colon + 1, nullptr, 10);
            return app->ActivateFavoriteForDev(scope == "global", index);
        }
        return false;
    }
    constexpr std::string_view kFocusFavorite = "focus:global_favorite:";
    if (action.compare(0, kFocusFavorite.size(), kFocusFavorite) == 0) {
        const std::size_t index = std::strtoul(action.c_str() + kFocusFavorite.size(), nullptr, 10);
        return app->FocusGlobalFavoriteForDev(index);
    }
    if (action == "focus:new_tab") {
        return app->FocusNewTabForDev();
    }
    constexpr std::string_view kPeek = "peek:";
    if (action.compare(0, kPeek.size(), kPeek) == 0) {
        static_cast<void>(app->OpenPeek(action.substr(kPeek.size())));
        return true;
    }
    if (action == "sleep_tabs") {
        const std::size_t probes = app->SleepInactiveTabsNow();
        fprintf(stderr, "island-dev: sleep probes started: %zu\n", probes);
        return true;
    }
    if (action == "sleep_report") {
        fprintf(stderr, "island-dev: sleeping tabs: %zu\n", app->SleepingTabCount());
        return true;
    }
    constexpr std::string_view kFind = "find:";
    constexpr std::string_view kKey = "key:";
    if (action.compare(0, kFind.size(), kFind) == 0) {
        app->FindInPage(action.substr(kFind.size()));
        return true;
    }
    // `key:<action id>` runs a keymap action the way its shortcut does (e.g. key:reader_mode).
    if (action.compare(0, kKey.size(), kKey) == 0) {
        const std::optional<island::KeyAction> key_action =
            island::KeyActionFromId(std::string_view(action).substr(kKey.size()));
        if (key_action.has_value()) {
            app->RunKeyAction(*key_action);
        }
        return key_action.has_value();
    }
    constexpr std::string_view kResearch = "research:";
    if (action.compare(0, kResearch.size(), kResearch) == 0) {
        app->StartResearch(action.substr(kResearch.size()));
        return true;
    }
    if (action == "open_report") {
        app->OpenNewestReport();
        return true;
    }
    // `agent_pages:<count>[:<gap>]` opens that many agent pages (after `plan_fixture`); `<gap>` is
    // `serial` (the next page after the previous task returned) or a delay in milliseconds.
    constexpr std::string_view kAgentPages = "agent_pages:";
    if (action.compare(0, kAgentPages.size(), kAgentPages) == 0) {
        const std::string rest = action.substr(kAgentPages.size());
        const std::size_t colon = rest.find(':');
        int gap_ms = 0;
        if (colon != std::string::npos) {
            const std::string gap = rest.substr(colon + 1);
            // -1 is BrowserWindow::kSerialAgentPages.
            gap_ms = gap == "serial" ? -1 : std::atoi(gap.c_str());
        }
        app->OpenAgentPagesForDev(std::atoi(rest.c_str()), gap_ms);
        return true;
    }
    // `agent_fixture:<name>` shows one sample agent state; the names are listed in dev_capture.h.
    struct AgentFixture {
        std::string_view name;
        void (island::IslandApp::*show)();
    };
    static constexpr AgentFixture kAgentFixtures[] = {
        {"confirm", &island::IslandApp::ShowConfirmationFixture},
        {"queue", &island::IslandApp::ShowQueueFixture},
        {"quote", &island::IslandApp::ShowQuoteFixture},
        {"collect", &island::IslandApp::ShowCollectFixture},
        {"thread", &island::IslandApp::ShowThreadFixture},
        {"article", &island::IslandApp::ShowArticleFixture},
    };
    const std::string_view agent_fixture = island::DevAgentFixtureName(action);
    for (const AgentFixture& fixture : kAgentFixtures) {
        if (agent_fixture == fixture.name) {
            (app->*fixture.show)();
            return true;
        }
    }
    if (action == "report_fixture:collection") {
        app->ShowCollectionReportFixture();
        return true;
    }
    if (action == "plan_fixture") {
        app->OpenPlanFixture();
        return true;
    }
    // `appearance:<key>=<value>` (e.g. appearance:sidebar_side=right, appearance:reset) and
    // `space_color:<index>=#RRGGBB` run the Settings > Appearance path.
    constexpr std::string_view kAppearance = "appearance:";
    constexpr std::string_view kSpaceColor = "space_color:";
    if (action.compare(0, kSpaceColor.size(), kSpaceColor) == 0) {
        app->ApplyAppearanceForDev("space_color", action.substr(kSpaceColor.size()));
        return true;
    }
    if (action.compare(0, kAppearance.size(), kAppearance) == 0) {
        const std::string rest = action.substr(kAppearance.size());
        const std::size_t equals = rest.find('=');
        app->ApplyAppearanceForDev(rest.substr(0, equals),
                                   equals == std::string::npos ? "" : rest.substr(equals + 1));
        return true;
    }
    // `palette_query:<text>` opens ⌘K with the query typed in (the palette's bookmark rows and
    // their folder and favorite labels are captured this way).
    constexpr std::string_view kPaletteQuery = "palette_query:";
    if (action.compare(0, kPaletteQuery.size(), kPaletteQuery) == 0) {
        app->ShowCommandPaletteWithQueryForDev(action.substr(kPaletteQuery.size()));
        return true;
    }
    const std::string_view settings_section = island::DevSettingsSectionName(action);
    if (!settings_section.empty()) {
        app->OpenSettingsSection(std::string(settings_section));
        return true;
    }
    if (action == "sidebar:expanded" || action == "sidebar:collapsed") {
        app->SetSidebarExpanded(action == "sidebar:expanded");
        return true;
    }
    return false;
}

void RunDevStep(island::IslandApp* app, IslandMenuActions* menu_actions,
                island::DevCaptureOptions options, std::size_t next_action) {
    constexpr double kActionPauseSeconds = 0.8;
    if (next_action < options.actions.size()) {
        const std::string& action = options.actions[next_action];
        constexpr std::string_view kWait = "wait:";
        if (action.compare(0, kWait.size(), kWait) == 0) {
            // `wait:<seconds>` pauses the sequence (pages need time to load or sleep).
            const double seconds = std::atof(action.c_str() + kWait.size());
            fprintf(stderr, "island-dev: waiting %.0fs\n", seconds);
            dispatch_after(
                dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(seconds * NSEC_PER_SEC)),
                dispatch_get_main_queue(), ^{
                  RunDevStep(app, menu_actions, options, next_action + 1);
                });
            return;
        }
        const SEL selector = DevActionSelector(action);
        if (RunParameterizedDevAction(app, action)) {
            fprintf(stderr, "island-dev: action %s\n", action.c_str());
        } else if (selector != nullptr && [menu_actions respondsToSelector:selector]) {
            [menu_actions performSelector:selector withObject:nil];
            fprintf(stderr, "island-dev: action %s\n", action.c_str());
        } else {
            fprintf(stderr, "island-dev: unknown action %s\n", action.c_str());
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                     static_cast<int64_t>(kActionPauseSeconds * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
                         RunDevStep(app, menu_actions, options, next_action + 1);
                       });
        return;
    }
    if (options.capture_path.empty()) {
        return;
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                 static_cast<int64_t>(options.delay_seconds * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                     const bool captured = CaptureOwnWindows(options.capture_path);
                     fprintf(stderr, "island-dev: %s %s\n",
                             captured ? "captured" : "capture FAILED",
                             options.capture_path.c_str());
                     if (!options.keep_open) {
                         [NSApp terminate:nil];
                     }
                   });
}

// Starts once the window has had time to appear and lay out.
void ScheduleDevCapture(island::IslandApp* app, IslandMenuActions* menu_actions,
                        island::DevCaptureOptions options) {
    constexpr double kStartupSeconds = 2.0;
    dispatch_after(
        dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(kStartupSeconds * NSEC_PER_SEC)),
        dispatch_get_main_queue(), ^{
          // Overlays such as the palettes dismiss when the window loses focus,
          // and a process launched from a shell does not start frontmost.
          // --island-dev-display runs stay in the background (IslandApplication).
          [NSApp activateIgnoringOtherApps:YES];
          RunDevStep(app, menu_actions, options, 0);
        });
    if (options.keep_open) {
        // Interactive dev runs: SIGUSR1 saves another capture (path with a counter), SIGUSR2
        // logs the tab/sleep/peek state, so real input can be checked without a screen recorder.
        static int capture_count = 0;
        signal(SIGUSR1, SIG_IGN);
        signal(SIGUSR2, SIG_IGN);
        dispatch_source_t capture_signal = dispatch_source_create(
            DISPATCH_SOURCE_TYPE_SIGNAL, SIGUSR1, 0, dispatch_get_main_queue());
        dispatch_source_set_event_handler(capture_signal, ^{
          std::string path =
              options.capture_path.empty() ? "/tmp/island-dev.png" : options.capture_path;
          const std::size_t dot = path.rfind('.');
          path.insert(dot == std::string::npos ? path.size() : dot,
                      "-" + std::to_string(++capture_count));
          fprintf(stderr, "island-dev: %s %s\n",
                  CaptureOwnWindows(path) ? "captured" : "capture FAILED", path.c_str());
        });
        dispatch_resume(capture_signal);
        dispatch_source_t report_signal = dispatch_source_create(
            DISPATCH_SOURCE_TYPE_SIGNAL, SIGUSR2, 0, dispatch_get_main_queue());
        dispatch_source_set_event_handler(report_signal, ^{
          fprintf(stderr, "island-dev: state %s\n", app->DevStateReport().c_str());
        });
        dispatch_resume(report_signal);
    }
}

island::StartupOptions ParseStartupOptions(int argc, char* argv[]) {
    std::vector<std::string_view> arguments;
    arguments.reserve(static_cast<std::size_t>(argc));
    for (int argument_index = 0; argument_index < argc; ++argument_index) {
        arguments.emplace_back(argv[argument_index]);
    }

    return island::StartupOptions::Parse(std::span<const std::string_view>(arguments));
}

// Creates a Browser-menu item targeting |menu_actions| and appends it to
// |menu|. The caller releases the returned item once the menu owns it; a zero
// |tag| leaves the item untagged. Pass an empty |key_equivalent| for items the
// design fixes no key for — they stay reachable from the menu without a
// shortcut.
NSMenuItem* AddBrowserMenuItem(NSMenu* menu, IslandMenuActions* menu_actions, NSString* title,
                               SEL action, NSString* key_equivalent, NSEventModifierFlags modifiers,
                               NSInteger tag) {
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title
                                                  action:action
                                           keyEquivalent:key_equivalent];
    [item setKeyEquivalentModifierMask:modifiers];
    [item setTarget:menu_actions];
    if (tag != 0) {
        [item setTag:tag];
    }
    [menu addItem:item];
    return item;
}

// Applies the user's keymap to a menu item and registers it for live refreshes.
void ApplyKeyBinding(NSMenuItem* item, island::KeyAction action, const island::Keymap& keymap) {
    island::ApplyMacMenuKeyBinding(item, action, keymap);
}

// Creates a Browser-menu item that runs |action| and takes its key equivalent
// from the keymap. The caller releases the returned item once the menu owns it.
NSMenuItem* AddKeyActionMenuItem(NSMenu* menu, IslandMenuActions* menu_actions, NSString* title,
                                 island::KeyAction action, const island::Keymap& keymap) {
    NSMenuItem* item = AddBrowserMenuItem(menu, menu_actions, title, @selector(runKeyAction:), @"",
                                          0, static_cast<NSInteger>(action) + 1);
    ApplyKeyBinding(item, action, keymap);
    return item;
}

void InstallMainMenu(IslandMenuActions* menu_actions) {
    const island::Keymap keymap = island::Keymap::WithOverrides({});
    NSMenu* main_menu = [[NSMenu alloc] init];
    NSMenuItem* application_menu_item = [[NSMenuItem alloc] init];
    NSMenu* application_menu = [[NSMenu alloc] init];
    NSMenuItem* quit_menu_item = [[NSMenuItem alloc] initWithTitle:@"Quit Island"
                                                            action:@selector(terminate:)
                                                     keyEquivalent:@"q"];
    [quit_menu_item setTarget:NSApp];
    NSMenuItem* settings_menu_item =
        AddBrowserMenuItem(application_menu, menu_actions, @"Settings…", @selector(openSettings:),
                           @",", NSEventModifierFlagCommand, 0);
    [application_menu addItem:[NSMenuItem separatorItem]];
    [application_menu addItem:quit_menu_item];
    [application_menu_item setSubmenu:application_menu];
    [main_menu addItem:application_menu_item];

    NSMenuItem* browser_menu_item = [[NSMenuItem alloc] initWithTitle:@"Browser"
                                                               action:nil
                                                        keyEquivalent:@""];
    NSMenu* browser_menu = [[NSMenu alloc] initWithTitle:@"Browser"];
    NSMenuItem* back_menu_item = [[NSMenuItem alloc] initWithTitle:@"Back"
                                                            action:@selector(goBack:)
                                                     keyEquivalent:@"["];
    NSMenuItem* forward_menu_item = [[NSMenuItem alloc] initWithTitle:@"Forward"
                                                               action:@selector(goForward:)
                                                        keyEquivalent:@"]"];
    NSMenuItem* reload_menu_item = [[NSMenuItem alloc] initWithTitle:@"Reload"
                                                              action:@selector(reload:)
                                                       keyEquivalent:@"r"];
    NSMenuItem* focus_address_menu_item = [[NSMenuItem alloc] initWithTitle:@"Focus Address"
                                                                     action:@selector(focusAddress:)
                                                              keyEquivalent:@"l"];
    NSMenuItem* toggle_sidebar_menu_item =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Sidebar"
                                   action:@selector(toggleSidebar:)
                            keyEquivalent:@"b"];
    [toggle_sidebar_menu_item setKeyEquivalentModifierMask:NSEventModifierFlagCommand];
    [toggle_sidebar_menu_item setTarget:menu_actions];
    [focus_address_menu_item setKeyEquivalentModifierMask:NSEventModifierFlagCommand];
    [back_menu_item setTarget:menu_actions];
    [forward_menu_item setTarget:menu_actions];
    [reload_menu_item setTarget:menu_actions];
    [focus_address_menu_item setTarget:menu_actions];
    [browser_menu addItem:back_menu_item];
    [browser_menu addItem:forward_menu_item];
    [browser_menu addItem:reload_menu_item];
    [browser_menu addItem:focus_address_menu_item];
    // CefWindow::SetAccelerator never dispatches on macOS, where NSMenu key
    // equivalents own the command keys, so the palettes get the same menu route
    // Focus Address already uses. The Phase 3 design fixes Cmd+K on the command
    // palette; the search palette keeps Cmd+Shift+K. AddBrowserMenuItem inserts
    // each item as it builds it, so the palettes land between Focus Address and
    // Toggle Sidebar.
    NSMenuItem* command_palette_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Command Palette",
                           @selector(openCommandPalette:), @"k", NSEventModifierFlagCommand, 0);
    NSMenuItem* search_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Search", @selector(openSearchPalette:),
                           @"k", NSEventModifierFlagCommand | NSEventModifierFlagShift, 0);
    [browser_menu addItem:toggle_sidebar_menu_item];
    NSMutableArray<NSMenuItem*>* keymap_items = [NSMutableArray array];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions,
                                                 @"Show or Hide Sidebar",
                                                 island::KeyAction::kHideSidebar, keymap)];
    NSMenuItem* toggle_agent_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Toggle Agent",
                           @selector(toggleAgentPanel:), @"j", NSEventModifierFlagCommand, 0);
    NSMenuItem* pin_tab_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Pin or Unpin Tab",
                           @selector(togglePinTab:), @"d", NSEventModifierFlagCommand, 0);
    NSMenuItem* tab_overview_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"All Tabs", @selector(openTabOverview:),
                           @"a", NSEventModifierFlagCommand | NSEventModifierFlagShift, 0);
    NSMenuItem* history_menu_item = AddBrowserMenuItem(browser_menu, menu_actions, @"History",
                                                       @selector(openHistory:), @"", 0, 0);
    [history_menu_item release];
    [browser_menu addItem:[NSMenuItem separatorItem]];
    // Phase 4 shortcuts: closed-tab reopen, reload and stop, zoom, spaces, and
    // the alternate tab keys. Each follows the keymap via ApplyKeyBinding.
    // Find in page and Reader view: the bindings follow the keymap like every item below.
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Find in Page…",
                                                 island::KeyAction::kFindInPage, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Find Next",
                                                 island::KeyAction::kFindNext, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Find Previous",
                                                 island::KeyAction::kFindPrevious, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Reader View",
                                                 island::KeyAction::kReaderMode, keymap)];
    [browser_menu addItem:[NSMenuItem separatorItem]];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Reopen Closed Tab",
                                                 island::KeyAction::kReopenClosedTab, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Copy Tab URL",
                                                 island::KeyAction::kCopyTabUrl, keymap)];
    [keymap_items
        addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Reload Ignoring Cache",
                                       island::KeyAction::kReloadIgnoringCache, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Stop Loading",
                                                 island::KeyAction::kStopLoading, keymap)];
    // Escape is fixed rather than configurable (it is not a valid keymap
    // binding), and validateMenuItem: keeps it off while overlays own it.
    NSMenuItem* stop_escape_menu_item =
        AddKeyActionMenuItem(browser_menu, menu_actions, @"Stop Loading (Escape)",
                             island::KeyAction::kStopLoading, keymap);
    [stop_escape_menu_item setAction:@selector(runEscape:)];
    island::SetFixedMacMenuKey(stop_escape_menu_item, @"\x1B");
    [keymap_items addObject:stop_escape_menu_item];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Zoom In",
                                                 island::KeyAction::kZoomIn, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Zoom In (Alternate)",
                                                 island::KeyAction::kZoomInAlternate, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Zoom Out",
                                                 island::KeyAction::kZoomOut, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Actual Size",
                                                 island::KeyAction::kZoomReset, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Next Space",
                                                 island::KeyAction::kNextSpace, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Previous Space",
                                                 island::KeyAction::kPreviousSpace, keymap)];
    [keymap_items
        addObject:AddKeyActionMenuItem(browser_menu, menu_actions, @"Select Next Tab (Alternate)",
                                       island::KeyAction::kNextTabAlternate, keymap)];
    [keymap_items addObject:AddKeyActionMenuItem(browser_menu, menu_actions,
                                                 @"Select Previous Tab (Alternate)",
                                                 island::KeyAction::kPreviousTabAlternate, keymap)];
    [browser_menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem* new_tab_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"New Tab", @selector(newTab:), @"t",
                           NSEventModifierFlagCommand, 0);
    NSMenuItem* close_tab_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Close Tab", @selector(closeTab:), @"w",
                           NSEventModifierFlagCommand, 0);
    // Cmd+[ and Cmd+] already own Back/Forward, so previous/next tab take the
    // shifted brackets.
    NSMenuItem* previous_tab_menu_item = AddBrowserMenuItem(
        browser_menu, menu_actions, @"Select Previous Tab", @selector(selectPreviousTab:), @"[",
        NSEventModifierFlagCommand | NSEventModifierFlagShift, 0);
    NSMenuItem* next_tab_menu_item = AddBrowserMenuItem(
        browser_menu, menu_actions, @"Select Next Tab", @selector(selectNextTab:), @"]",
        NSEventModifierFlagCommand | NSEventModifierFlagShift, 0);
    [browser_menu addItem:[NSMenuItem separatorItem]];
    // Cmd+1..9 switch directly to the tab at that position of the active
    // space; out-of-range positions are a no-op.
    NSMutableArray<NSMenuItem*>* numbered_tab_items = [NSMutableArray arrayWithCapacity:9];
    for (NSInteger position = 1; position <= 9; ++position) {
        // Cmd+9 is the last tab, not a fixed index.
        const bool last = position == 9;
        NSString* title =
            last ? @"Select Last Tab"
                 : [NSString stringWithFormat:@"Select Tab %ld", static_cast<long>(position)];
        NSString* key = [NSString stringWithFormat:@"%ld", static_cast<long>(position)];
        SEL select_action = last ? @selector(selectLastTab:) : @selector(selectNumberedTab:);
        [numbered_tab_items
            addObject:AddBrowserMenuItem(browser_menu, menu_actions, title, select_action, key,
                                         NSEventModifierFlagCommand, position)];
    }
    [browser_menu addItem:[NSMenuItem separatorItem]];
    NSMenuItem* new_space_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"New Space", @selector(newSpace:), @"",
                           NSEventModifierFlagCommand, 0);
    NSMenuItem* close_space_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Close Space", @selector(closeSpace:), @"",
                           NSEventModifierFlagCommand, 0);
    NSMenuItem* route_site_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Always Open This Site in Current Space",
                           @selector(routeCurrentSite:), @"", 0, 0);
    [route_site_menu_item release];
    // Rename and reorder stay reachable without memorizing a shortcut: menu
    // entries are their entry point, and F2 is the cross-platform rename
    // accelerator registered in BrowserWindow.
    NSMenuItem* rename_space_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Rename Space…",
                           @selector(beginSpaceRenaming:), @"", NSEventModifierFlagCommand, 0);
    NSMenuItem* space_icon_menu_item = [[NSMenuItem alloc] initWithTitle:@"Icon"
                                                                  action:nil
                                                           keyEquivalent:@""];
    NSMenu* space_icon_menu = [[NSMenu alloc] initWithTitle:@"Icon"];
    NSMutableArray<NSMenuItem*>* space_icon_items =
        [NSMutableArray arrayWithCapacity:island::kSpaceIconChoices.size() + 1];
    NSMenuItem* no_space_icon =
        AddBrowserMenuItem(space_icon_menu, menu_actions, @"None", @selector(setActiveSpaceIcon:),
                           @"", NSEventModifierFlagCommand, 0);
    [no_space_icon setRepresentedObject:@""];
    [space_icon_items addObject:no_space_icon];
    [space_icon_menu addItem:[NSMenuItem separatorItem]];
    for (const island::SpaceIconChoice& choice : island::kSpaceIconChoices) {
        NSString* label = [NSString stringWithUTF8String:std::string(choice.label).c_str()];
        NSString* icon_id = [NSString stringWithUTF8String:std::string(choice.id).c_str()];
        NSMenuItem* item =
            AddBrowserMenuItem(space_icon_menu, menu_actions, label, @selector(setActiveSpaceIcon:),
                               @"", NSEventModifierFlagCommand, 0);
        [item setRepresentedObject:icon_id];
        [space_icon_items addObject:item];
    }
    [space_icon_menu_item setSubmenu:space_icon_menu];
    [browser_menu addItem:space_icon_menu_item];
    NSMenuItem* move_space_left_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Move Space Left",
                           @selector(moveSpaceLeft:), @"", NSEventModifierFlagCommand, 0);
    NSMenuItem* move_space_right_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Move Space Right",
                           @selector(moveSpaceRight:), @"", NSEventModifierFlagCommand, 0);
    [browser_menu addItem:[NSMenuItem separatorItem]];
    // U6 split view. The toggle carries Cmd+Shift+S, matching the accelerator
    // registered in BrowserWindow; the divider nudges stay menu-only here
    // because Shift+Cmd+Arrow collides with text selection in the address
    // field (Windows/Linux dispatch them through CefWindow::SetAccelerator).
    NSMenuItem* toggle_split_menu_item = AddBrowserMenuItem(
        browser_menu, menu_actions, @"Split with Adjacent Tab", @selector(toggleSplit:), @"s",
        NSEventModifierFlagCommand | NSEventModifierFlagShift, 0);
    NSMenuItem* move_divider_left_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Move Split Divider Left",
                           @selector(moveDividerLeft:), @"", NSEventModifierFlagCommand, 0);
    NSMenuItem* move_divider_right_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Move Split Divider Right",
                           @selector(moveDividerRight:), @"", NSEventModifierFlagCommand, 0);
    [browser_menu addItem:[NSMenuItem separatorItem]];
    // The welcome flow reopens without resetting anything; the appearance
    // entries write the preference and re-theme the window immediately.
    NSMenuItem* welcome_menu_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Show Welcome…", @selector(showWelcome:),
                           @"", NSEventModifierFlagCommand, 0);
    NSMenuItem* theme_system_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Appearance: System",
                           @selector(useSystemTheme:), @"", NSEventModifierFlagCommand, 0);
    NSMenuItem* theme_light_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Appearance: Light",
                           @selector(useLightTheme:), @"", NSEventModifierFlagCommand, 0);
    NSMenuItem* theme_dark_item =
        AddBrowserMenuItem(browser_menu, menu_actions, @"Appearance: Dark",
                           @selector(useDarkTheme:), @"", NSEventModifierFlagCommand, 0);
    [browser_menu_item setSubmenu:browser_menu];
    [main_menu addItem:browser_menu_item];

    // Help: the shortcut cheatsheet (Cmd+/ by default), following the keymap like the
    // Browser-menu items above.
    NSMenuItem* help_menu_item = [[NSMenuItem alloc] initWithTitle:@"Help"
                                                            action:nil
                                                     keyEquivalent:@""];
    NSMenu* help_menu = [[NSMenu alloc] initWithTitle:@"Help"];
    NSMenuItem* cheatsheet_menu_item = AddKeyActionMenuItem(
        help_menu, menu_actions, @"Keyboard Shortcuts", island::KeyAction::kShowCheatsheet, keymap);
    [help_menu_item setSubmenu:help_menu];
    [main_menu addItem:help_menu_item];
    [NSApp setHelpMenu:help_menu];

    // Every configurable shortcut follows the keymap.
    ApplyKeyBinding(back_menu_item, island::KeyAction::kBack, keymap);
    ApplyKeyBinding(forward_menu_item, island::KeyAction::kForward, keymap);
    ApplyKeyBinding(reload_menu_item, island::KeyAction::kReload, keymap);
    ApplyKeyBinding(focus_address_menu_item, island::KeyAction::kFocusAddress, keymap);
    ApplyKeyBinding(command_palette_menu_item, island::KeyAction::kCommandPalette, keymap);
    ApplyKeyBinding(search_menu_item, island::KeyAction::kSearchPalette, keymap);
    ApplyKeyBinding(toggle_sidebar_menu_item, island::KeyAction::kToggleSidebar, keymap);
    ApplyKeyBinding(toggle_agent_menu_item, island::KeyAction::kToggleAgentPanel, keymap);
    ApplyKeyBinding(pin_tab_menu_item, island::KeyAction::kTogglePinTab, keymap);
    ApplyKeyBinding(tab_overview_menu_item, island::KeyAction::kTabOverview, keymap);
    ApplyKeyBinding(settings_menu_item, island::KeyAction::kSettings, keymap);
    ApplyKeyBinding(new_tab_menu_item, island::KeyAction::kNewTab, keymap);
    ApplyKeyBinding(close_tab_menu_item, island::KeyAction::kCloseTab, keymap);
    ApplyKeyBinding(previous_tab_menu_item, island::KeyAction::kPreviousTab, keymap);
    ApplyKeyBinding(next_tab_menu_item, island::KeyAction::kNextTab, keymap);
    ApplyKeyBinding(new_space_menu_item, island::KeyAction::kNewSpace, keymap);
    ApplyKeyBinding(rename_space_menu_item, island::KeyAction::kRenameSpace, keymap);
    ApplyKeyBinding(toggle_split_menu_item, island::KeyAction::kToggleSplit, keymap);
    ApplyKeyBinding(move_divider_left_menu_item, island::KeyAction::kMoveDividerLeft, keymap);
    ApplyKeyBinding(move_divider_right_menu_item, island::KeyAction::kMoveDividerRight, keymap);

    [NSApp setMainMenu:main_menu];

    [cheatsheet_menu_item release];
    [help_menu release];
    [help_menu_item release];
    [settings_menu_item release];
    [toggle_agent_menu_item release];
    [pin_tab_menu_item release];
    [tab_overview_menu_item release];

    [theme_dark_item release];
    [theme_light_item release];
    [theme_system_item release];
    [welcome_menu_item release];
    [move_divider_right_menu_item release];
    [move_divider_left_menu_item release];
    [toggle_split_menu_item release];
    [move_space_right_menu_item release];
    [move_space_left_menu_item release];
    for (NSMenuItem* item in space_icon_items) {
        [item release];
    }
    [space_icon_menu release];
    [space_icon_menu_item release];
    [rename_space_menu_item release];
    [close_space_menu_item release];
    [new_space_menu_item release];
    for (NSMenuItem* item in numbered_tab_items) {
        [item release];
    }
    for (NSMenuItem* item in keymap_items) {
        [item release];
    }
    [next_tab_menu_item release];
    [previous_tab_menu_item release];
    [close_tab_menu_item release];
    [new_tab_menu_item release];
    [toggle_sidebar_menu_item release];
    [search_menu_item release];
    [command_palette_menu_item release];
    [focus_address_menu_item release];
    [reload_menu_item release];
    [forward_menu_item release];
    [back_menu_item release];
    [browser_menu release];
    [browser_menu_item release];
    [quit_menu_item release];
    [application_menu release];
    [application_menu_item release];
    [main_menu release];
}

}  // namespace

int main(int argc, char* argv[]) {
    CefScopedLibraryLoader library_loader;
    if (!library_loader.LoadInMain()) {
        return 1;
    }

    CefMainArgs main_args(argc, argv);
    const island::StartupOptions startup_options = ParseStartupOptions(argc, argv);

    @autoreleasepool {
        [IslandApplication sharedApplication];
        CHECK([NSApp isKindOfClass:[IslandApplication class]]);

        std::vector<std::string_view> arguments(argv, argv + argc);
        const island::DevCaptureOptions dev_capture =
            island::DevCaptureOptions::Parse(std::span<const std::string_view>(arguments));
        CefRefPtr<island::IslandApp> app(new island::IslandApp(
            startup_options, dev_capture.remote_debugging_port, dev_capture.display));
        static_cast<IslandApplication*>(NSApp).staysInBackground = dev_capture.display.has_value();
        IslandMenuActions* menu_actions = [[IslandMenuActions alloc] initWithApp:app.get()];
        MenuActionsReleaseObserver release_observer(menu_actions);
        static_cast<IslandApplication*>(NSApp).escapeApp = app.get();
        InstallMainMenu(menu_actions);

        if (dev_capture.enabled()) {
            ScheduleDevCapture(app.get(), menu_actions, dev_capture);
        }

        const int exit_code =
            island::RunIslandMainProcess(main_args, std::move(app), &release_observer, nullptr,
                                         dev_capture.remote_debugging_port);

        [NSApp setMainMenu:nil];
        [menu_actions invalidate];
        [menu_actions release];
        return exit_code;
    }
}
