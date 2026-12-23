#import <Cocoa/Cocoa.h>

#include <gtest/gtest.h>

#include "keymap.h"
#include "macos/keymap_menu_mac.h"

namespace island {
namespace {

// Menus only: no window is created.
TEST(KeymapMenuMacTest, GivenAFixedKeyWhenTheMenuIsRefreshedThenTheKeyStays) {
    [NSApplication sharedApplication];
    NSMenu* menu = [[NSMenu alloc] init];
    NSMenuItem* escape = [menu addItemWithTitle:@"Stop Loading (Escape)"
                                         action:nil
                                  keyEquivalent:@""];
    const Keymap keymap = Keymap::WithOverrides({});
    ApplyMacMenuKeyBinding(escape, KeyAction::kStopLoading, keymap);
    SetFixedMacMenuKey(escape, @"\x1B");
    [NSApp setMainMenu:menu];

    RefreshMacMenuKeymap(keymap);

    EXPECT_TRUE([escape.keyEquivalent isEqualToString:@"\x1B"]);
    EXPECT_EQ(escape.keyEquivalentModifierMask, 0U);
    [NSApp setMainMenu:nil];
}

}  // namespace
}  // namespace island
