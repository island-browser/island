#include "macos/dock_icon_mac.h"

#import <Cocoa/Cocoa.h>

namespace island {

void SetDockIcon(const std::filesystem::path& light, const std::filesystem::path& dark) {
    [NSDistributedNotificationCenter.defaultCenter
        postNotificationName:@(kAppIconChangedNotification)
                      object:nil
                    userInfo:nil
          deliverImmediately:YES];
    if (light.empty()) {
        NSApp.applicationIconImage = nil;
        return;
    }
    NSAppearanceName match = [NSApp.effectiveAppearance
        bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
    const bool is_dark = [match isEqualToString:NSAppearanceNameDarkAqua];
    NSString* path = [NSString stringWithUTF8String:(is_dark ? dark : light).c_str()];
    NSImage* image = [[NSImage alloc] initWithContentsOfFile:path];
    if (image != nil) {
        NSApp.applicationIconImage = image;
    }
}

}  // namespace island
