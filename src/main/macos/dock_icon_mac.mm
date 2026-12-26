#include "macos/dock_icon_mac.h"

#import <Cocoa/Cocoa.h>

#include <utility>

#include "system_appearance.h"

namespace island {
namespace {

std::function<void()>& Watcher() {
    static std::function<void()> watcher;
    return watcher;
}

}  // namespace

bool SystemPrefersDark() {
    // The system's own setting; NSApp.effectiveAppearance can carry the app's forced theme.
    return [[NSUserDefaults.standardUserDefaults stringForKey:@"AppleInterfaceStyle"]
        isEqualToString:@"Dark"];
}

void SetDockIcon(const std::filesystem::path& image) {
    [NSDistributedNotificationCenter.defaultCenter
        postNotificationName:@(kAppIconChangedNotification)
                      object:nil
                    userInfo:nil
          deliverImmediately:YES];
    if (image.empty()) {
        NSApp.applicationIconImage = nil;
        return;
    }
    NSImage* picture =
        [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:image.c_str()]];
    if (picture != nil) {
        NSApp.applicationIconImage = picture;
    }
}

void WatchSystemAppearance(std::function<void()> changed) {
    static id observer;
    Watcher() = std::move(changed);
    if (observer != nil) {
        return;
    }
    observer = [NSDistributedNotificationCenter.defaultCenter
        addObserverForName:@"AppleInterfaceThemeChangedNotification"
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification*) {
                  if (Watcher()) {
                      Watcher()();
                  }
                }];
}

}  // namespace island
