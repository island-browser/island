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
    // Tab would move the focus before the address field saw it, so it is taken here while the
    // field offers a site search. Not while an input method is composing.
    constexpr unsigned short kTab = 48;
    if (escape_app_ != nullptr && event.type == NSEventTypeKeyDown && event.keyCode == kTab &&
        (event.modifierFlags & kModifiers) == 0 &&
        event.window == static_cast<NSView*>(escape_app_->WindowViewHandle()).window &&
        event.window.attachedSheet == nil &&
        !([event.window.firstResponder conformsToProtocol:@protocol(NSTextInputClient)] &&
          [(id<NSTextInputClient>)event.window.firstResponder hasMarkedText]) &&
        escape_app_->TakeAddressTab()) {
        return;
    }
    // A page that has stopped answering keeps a reserved shortcut, and a page waiting on a
    // question keeps any key, so the menu is asked first.
    if (escape_app_ != nullptr && event.type == NSEventTypeKeyDown &&
        ((event.characters.length == 1 &&
          island::IsReservedShortcut(
              (event.modifierFlags & kModifiers) == NSEventModifierFlagCommand,
              [event.characters characterAtIndex:0])) ||
         ((event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0 &&
          escape_app_->ShortcutsSkipPage())) &&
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
- (void)toggleTabMute:(id)sender;
- (void)muteOtherTabs:(id)sender;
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
- (void)beginTabRenaming:(id)sender;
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

- (void)beginTabRenaming:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kRenameTab);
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

- (void)toggleTabMute:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kToggleTabMute);
    }
}

- (void)muteOtherTabs:(id)sender {
    if (app_ != nullptr) {
        app_->ExecuteCommand(island::BrowserCommand::kMuteOtherTabs);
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

bool SendDevKey(island::IslandApp* app, unsigned short code, NSString* characters,
                NSEventModifierFlags modifiers) {
    NSWindow* window = static_cast<NSView*>(app->WindowViewHandle()).window;
    if (window == nil) {
        return false;
    }
    for (const NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
        NSEvent* event = [NSEvent keyEventWithType:type
                                          location:NSZeroPoint
                                     modifierFlags:modifiers
                                         timestamp:NSProcessInfo.processInfo.systemUptime
                                      windowNumber:window.windowNumber
                                           context:nil
                                        characters:characters
                       charactersIgnoringModifiers:characters
                                         isARepeat:NO
                                           keyCode:code];
        [NSApp sendEvent:event];
    }
    return true;
}

bool PressDevKey(island::IslandApp* app, const std::string& name) {
    struct Key {
        std::string_view name;
        unsigned short code;
        NSString* characters;
        NSEventModifierFlags modifiers;
    };
    const Key keys[] = {
        {"tab", 48, @"\t", 0},
        {"shift_tab", 48, @"\x19", NSEventModifierFlagShift},
        {"caps_tab", 48, @"\t", NSEventModifierFlagCapsLock},
        {"backspace", 51, @"\x7f", 0},
        {"escape", 53, @"\x1b", 0},
        {"return", 36, @"\r", 0},
        {"down", 125, @"\uF701", NSEventModifierFlagFunction},
    };
    for (const Key& key : keys) {
        if (key.name == name) {
            return SendDevKey(app, key.code, key.characters, key.modifiers);
        }
    }
    return false;
}

bool TypeDevText(island::IslandApp* app, const std::string& text) {
    NSString* all = [NSString stringWithUTF8String:text.c_str()];
    for (NSUInteger i = 0; i < all.length; ++i) {
        // Key code 0 is the A key; the text comes from the characters.
        if (!SendDevKey(app, 0, [all substringWithRange:NSMakeRange(i, 1)], 0)) {
            return false;
        }
    }
    return all.length > 0;
}

// Parameterized dev actions that have no menu item: `navigate:<address>` submits the address
// the way the address bar does, `sidebar:expanded|collapsed` sets the persistent sidebar state,
// `peek:<address>` opens the peek card, `sleep_tabs` probes and sleeps idle tabs, and
// `sleep_report` logs how many tabs sleep, `find:<text>` opens the find bar on a query, and
// `key:<id>` runs a keymap action.
// `research:<question>` starts a Research task and `open_report` opens the newest report.
// `favorite:global:<i>` and `favorite:space:<i>` show a sidebar favorite (zero-based), and
// `focus:global_favorite:<i>` moves keyboard focus to a global strip icon.
// `address_type:<text>` puts text in the address field; `press:<key>` and `type:<text>` send key
// events (dev_capture.h).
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
    constexpr std::string_view kAddressType = "address_type:";
    if (action.compare(0, kAddressType.size(), kAddressType) == 0) {
        app->TypeAddressForDev(action.substr(kAddressType.size()));
        return true;
    }
    // `press:<key>` and `type:<text>` build key events and hand them to the application, the path a
    // real key takes, without touching the system's keyboard or needing the focus.
    constexpr std::string_view kPress = "press:";
    constexpr std::string_view kType = "type:";
    if (action.starts_with(kPress) || action.starts_with(kType)) {
        const bool sent = action.starts_with(kPress)
                              ? PressDevKey(app, action.substr(kPress.size()))
                              : TypeDevText(app, action.substr(kType.size()));
        fprintf(stderr, "island-dev: %s -> %s\n", action.c_str(),
                app->AddressStateForDev().c_str());
        return sent;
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
        {"commands", &island::IslandApp::ShowCommandsFixture},
        {"command_form", &island::IslandApp::ShowCommandFormFixture},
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

// A top-level menu. The menu bar owns it.
NSMenu* AddSubmenu(NSMenu* parent, NSString* title) {
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
    NSMenu* menu = [[NSMenu alloc] initWithTitle:title];
    [item setSubmenu:menu];
    [parent addItem:item];
    [menu release];
    [item release];
    return menu;
}

void AddSeparator(NSMenu* menu) { [menu addItem:[NSMenuItem separatorItem]]; }

// Keeps the key working without listing the item.
void HideMenuItem(NSMenuItem* item) {
    [item setHidden:YES];
    [item setAllowsKeyEquivalentWhenHidden:YES];
}

void InstallMainMenu(IslandMenuActions* menu_actions) {
    const island::Keymap keymap = island::Keymap::WithOverrides({});
    NSMenu* main_menu = [[NSMenu alloc] init];

    // An item with a fixed key of its own.
    const auto item = [menu_actions](NSMenu* menu, NSString* title, SEL action, NSString* key = @"",
                                     NSEventModifierFlags modifiers = NSEventModifierFlagCommand,
                                     NSInteger tag = 0) {
        NSMenuItem* added =
            AddBrowserMenuItem(menu, menu_actions, title, action, key, modifiers, tag);
        [added release];  // the menu keeps it
        return added;
    };
    // An item whose key follows the keymap, run by its own selector.
    const auto bound = [&item, &keymap](NSMenu* menu, NSString* title, SEL action,
                                        island::KeyAction key_action) {
        NSMenuItem* added = item(menu, title, action);
        ApplyKeyBinding(added, key_action, keymap);
        return added;
    };
    // An item that runs its key action.
    const auto run = [menu_actions, &keymap](NSMenu* menu, NSString* title,
                                             island::KeyAction key_action) {
        NSMenuItem* added = AddKeyActionMenuItem(menu, menu_actions, title, key_action, keymap);
        [added release];
        return added;
    };
    // The standard editing commands go to whatever has the keyboard.
    const auto edit = [](NSMenu* menu, NSString* title, SEL action, NSString* key,
                         NSEventModifierFlags modifiers = NSEventModifierFlagCommand) {
        NSMenuItem* added = [menu addItemWithTitle:title action:action keyEquivalent:key];
        [added setKeyEquivalentModifierMask:modifiers];
    };

    NSMenu* application_menu = AddSubmenu(main_menu, @"Island");
    bound(application_menu, @"Settings…", @selector(openSettings:), island::KeyAction::kSettings);
    AddSeparator(application_menu);
    NSMenuItem* quit_menu_item = [application_menu addItemWithTitle:@"Quit Island"
                                                             action:@selector(terminate:)
                                                      keyEquivalent:@"q"];
    [quit_menu_item setTarget:NSApp];

    NSMenu* file_menu = AddSubmenu(main_menu, @"File");
    bound(file_menu, @"New Tab", @selector(newTab:), island::KeyAction::kNewTab);
    run(file_menu, @"Reopen Closed Tab", island::KeyAction::kReopenClosedTab);
    bound(file_menu, @"Focus Address", @selector(focusAddress:), island::KeyAction::kFocusAddress);
    AddSeparator(file_menu);
    bound(file_menu, @"Close Tab", @selector(closeTab:), island::KeyAction::kCloseTab);
    AddSeparator(file_menu);
    run(file_menu, @"Print…", island::KeyAction::kPrintPage);
    run(file_menu, @"Save as PDF…", island::KeyAction::kSaveAsPdf);

    NSMenu* edit_menu = AddSubmenu(main_menu, @"Edit");
    edit(edit_menu, @"Undo", @selector(undo:), @"z");
    edit(edit_menu, @"Redo", @selector(redo:), @"z",
         NSEventModifierFlagCommand | NSEventModifierFlagShift);
    AddSeparator(edit_menu);
    edit(edit_menu, @"Cut", @selector(cut:), @"x");
    edit(edit_menu, @"Copy", @selector(copy:), @"c");
    edit(edit_menu, @"Paste", @selector(paste:), @"v");
    edit(edit_menu, @"Select All", @selector(selectAll:), @"a");
    AddSeparator(edit_menu);
    run(edit_menu, @"Copy Tab URL", island::KeyAction::kCopyTabUrl);
    AddSeparator(edit_menu);
    run(edit_menu, @"Find in Page…", island::KeyAction::kFindInPage);
    run(edit_menu, @"Find Next", island::KeyAction::kFindNext);
    run(edit_menu, @"Find Previous", island::KeyAction::kFindPrevious);

    // CefWindow::SetAccelerator never dispatches on macOS, where NSMenu key equivalents own the
    // command keys, so the palettes are menu items too.
    NSMenu* view_menu = AddSubmenu(main_menu, @"View");
    bound(view_menu, @"Command Palette", @selector(openCommandPalette:),
          island::KeyAction::kCommandPalette);
    bound(view_menu, @"Search", @selector(openSearchPalette:), island::KeyAction::kSearchPalette);
    AddSeparator(view_menu);
    bound(view_menu, @"Toggle Sidebar", @selector(toggleSidebar:),
          island::KeyAction::kToggleSidebar);
    run(view_menu, @"Show or Hide Sidebar", island::KeyAction::kHideSidebar);
    bound(view_menu, @"Toggle Agent", @selector(toggleAgentPanel:),
          island::KeyAction::kToggleAgentPanel);
    run(view_menu, @"Downloads", island::KeyAction::kShowDownloads);
    AddSeparator(view_menu);
    bound(view_menu, @"Reload", @selector(reload:), island::KeyAction::kReload);
    run(view_menu, @"Reload Ignoring Cache", island::KeyAction::kReloadIgnoringCache);
    run(view_menu, @"Stop Loading", island::KeyAction::kStopLoading);
    // Escape is fixed rather than configurable (it is not a valid keymap binding), and
    // validateMenuItem: keeps it off while overlays own it.
    NSMenuItem* stop_escape_menu_item =
        run(view_menu, @"Stop Loading (Escape)", island::KeyAction::kStopLoading);
    [stop_escape_menu_item setAction:@selector(runEscape:)];
    island::SetFixedMacMenuKey(stop_escape_menu_item, @"\x1B");
    HideMenuItem(stop_escape_menu_item);
    AddSeparator(view_menu);
    run(view_menu, @"Zoom In", island::KeyAction::kZoomIn);
    HideMenuItem(run(view_menu, @"Zoom In (Alternate)", island::KeyAction::kZoomInAlternate));
    run(view_menu, @"Zoom Out", island::KeyAction::kZoomOut);
    run(view_menu, @"Actual Size", island::KeyAction::kZoomReset);
    AddSeparator(view_menu);
    run(view_menu, @"Reader View", island::KeyAction::kReaderMode);
    // The appearance entries write the preference and re-theme the window at once.
    NSMenu* appearance_menu = AddSubmenu(view_menu, @"Appearance");
    item(appearance_menu, @"System", @selector(useSystemTheme:));
    item(appearance_menu, @"Light", @selector(useLightTheme:));
    item(appearance_menu, @"Dark", @selector(useDarkTheme:));

    NSMenu* history_menu = AddSubmenu(main_menu, @"History");
    bound(history_menu, @"Back", @selector(goBack:), island::KeyAction::kBack);
    bound(history_menu, @"Forward", @selector(goForward:), island::KeyAction::kForward);
    AddSeparator(history_menu);
    item(history_menu, @"Show All History", @selector(openHistory:), @"", 0);

    NSMenu* tab_menu = AddSubmenu(main_menu, @"Tab");
    bound(tab_menu, @"Select Next Tab", @selector(selectNextTab:), island::KeyAction::kNextTab);
    bound(tab_menu, @"Select Previous Tab", @selector(selectPreviousTab:),
          island::KeyAction::kPreviousTab);
    HideMenuItem(
        run(tab_menu, @"Select Next Tab (Alternate)", island::KeyAction::kNextTabAlternate));
    HideMenuItem(run(tab_menu, @"Select Previous Tab (Alternate)",
                     island::KeyAction::kPreviousTabAlternate));
    // Cmd+1..9 switch to the tab at that position of the active space; Cmd+9 is the last tab.
    for (NSInteger position = 1; position <= 8; ++position) {
        NSString* title =
            [NSString stringWithFormat:@"Select Tab %ld", static_cast<long>(position)];
        NSString* key = [NSString stringWithFormat:@"%ld", static_cast<long>(position)];
        HideMenuItem(item(tab_menu, title, @selector(selectNumberedTab:), key,
                          NSEventModifierFlagCommand, position));
    }
    item(tab_menu, @"Select Last Tab", @selector(selectLastTab:), @"9", NSEventModifierFlagCommand,
         9);
    bound(tab_menu, @"All Tabs", @selector(openTabOverview:), island::KeyAction::kTabOverview);
    AddSeparator(tab_menu);
    bound(tab_menu, @"Pin or Unpin Tab", @selector(togglePinTab:),
          island::KeyAction::kTogglePinTab);
    item(tab_menu, @"Mute or Unmute Tab", @selector(toggleTabMute:), @"", 0);
    item(tab_menu, @"Mute Other Tabs", @selector(muteOtherTabs:), @"", 0);
    item(tab_menu, @"Rename Tab…", @selector(beginTabRenaming:), @"", 0);
    item(tab_menu, @"Always Open This Site in Current Space", @selector(routeCurrentSite:), @"", 0);
    AddSeparator(tab_menu);
    bound(tab_menu, @"Split with Adjacent Tab", @selector(toggleSplit:),
          island::KeyAction::kToggleSplit);
    bound(tab_menu, @"Move Split Divider Left", @selector(moveDividerLeft:),
          island::KeyAction::kMoveDividerLeft);
    bound(tab_menu, @"Move Split Divider Right", @selector(moveDividerRight:),
          island::KeyAction::kMoveDividerRight);

    // Rename and reorder stay reachable without memorizing a shortcut.
    NSMenu* spaces_menu = AddSubmenu(main_menu, @"Spaces");
    bound(spaces_menu, @"New Space", @selector(newSpace:), island::KeyAction::kNewSpace);
    item(spaces_menu, @"Close Space", @selector(closeSpace:));
    bound(spaces_menu, @"Rename Space…", @selector(beginSpaceRenaming:),
          island::KeyAction::kRenameSpace);
    NSMenu* space_icon_menu = AddSubmenu(spaces_menu, @"Icon");
    [item(space_icon_menu, @"None", @selector(setActiveSpaceIcon:)) setRepresentedObject:@""];
    AddSeparator(space_icon_menu);
    for (const island::SpaceIconChoice& choice : island::kSpaceIconChoices) {
        NSString* label = [NSString stringWithUTF8String:std::string(choice.label).c_str()];
        NSString* icon_id = [NSString stringWithUTF8String:std::string(choice.id).c_str()];
        [item(space_icon_menu, label, @selector(setActiveSpaceIcon:)) setRepresentedObject:icon_id];
    }
    AddSeparator(spaces_menu);
    run(spaces_menu, @"Next Space", island::KeyAction::kNextSpace);
    run(spaces_menu, @"Previous Space", island::KeyAction::kPreviousSpace);
    item(spaces_menu, @"Move Space Left", @selector(moveSpaceLeft:));
    item(spaces_menu, @"Move Space Right", @selector(moveSpaceRight:));

    NSMenu* help_menu = AddSubmenu(main_menu, @"Help");
    run(help_menu, @"Keyboard Shortcuts", island::KeyAction::kShowCheatsheet);
    // The welcome flow reopens without resetting anything.
    item(help_menu, @"Show Welcome…", @selector(showWelcome:));
    [NSApp setHelpMenu:help_menu];

    [NSApp setMainMenu:main_menu];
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
