// Dock tile plug-in (IslandDockTile.docktileplugin): keeps the chosen app icon on Island's Dock
// tile while the app is not running. The Dock loads it, not Island, so it reads prefs.json itself.
#import <Cocoa/Cocoa.h>

#include <string>

#include "app_icon.h"
#include "macos/dock_icon_mac.h"

@interface IslandDockTilePlugIn : NSObject <NSDockTilePlugIn>
@end

@implementation IslandDockTilePlugIn {
    NSDockTile* _tile;
}

- (void)setDockTile:(NSDockTile*)tile {
    [NSDistributedNotificationCenter.defaultCenter removeObserver:self];
    _tile = tile;
    if (tile == nil) {
        return;
    }
    // A new choice in Settings, or a switch between light and dark.
    for (NSString* name in
         @[ @(island::kAppIconChangedNotification), @"AppleInterfaceThemeChangedNotification" ]) {
        [NSDistributedNotificationCenter.defaultCenter addObserver:self
                                                          selector:@selector(update)
                                                              name:name
                                                            object:nil];
    }
    [self update];
}

- (NSString*)chosenIcon {
    NSString* path = [NSHomeDirectory()
        stringByAppendingPathComponent:@"Library/Application Support/Island/prefs.json"];
    NSData* data = [NSData dataWithContentsOfFile:path];
    id root = data == nil ? nil : [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    id appearance = [root isKindOfClass:NSDictionary.class] ? root[@"appearance"] : nil;
    id icon = [appearance isKindOfClass:NSDictionary.class] ? appearance[@"app_icon"] : nil;
    return [icon isKindOfClass:NSString.class] ? icon : @"auto";
}

- (void)update {
    const std::string id = island::NormalizeAppIcon([self chosenIcon].UTF8String);
    NSImageView* view = nil;
    if (id != "auto") {
        const bool dark = [[NSUserDefaults.standardUserDefaults stringForKey:@"AppleInterfaceStyle"]
            isEqualToString:@"Dark"];
        // Island.app/Contents/PlugIns/<this plug-in> -> Island.app/Contents/Resources.
        NSURL* plugin = [NSBundle bundleForClass:self.class].bundleURL;
        NSURL* icons = [plugin.URLByDeletingLastPathComponent.URLByDeletingLastPathComponent
            URLByAppendingPathComponent:@"Resources/island/icons/app"];
        const std::string file =
            island::AppIconFile(icons.fileSystemRepresentation, id, dark).string();
        NSImage* image = [[NSImage alloc] initWithContentsOfFile:@(file.c_str())];
        if (image != nil) {
            view = [NSImageView imageViewWithImage:image];
        }
    }
    _tile.contentView = view;  // nil brings the bundle icon back
    [_tile display];
}

@end
