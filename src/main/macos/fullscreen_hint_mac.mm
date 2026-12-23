#include "fullscreen_hint.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

// A mouse-transparent pill near the top of the window.
@interface IslandFullscreenHintView : NSView
@end

@implementation IslandFullscreenHintView
- (NSView*)hitTest:(NSPoint)point {
    return nil;
}
@end

namespace island {
namespace {

// DESIGN.md "Full-screen hint".
constexpr CGFloat kHintHeight = 32;
constexpr CGFloat kHintPadding = 16;
constexpr CGFloat kHintTopMargin = 24;
constexpr CGFloat kHintFontSize = 13;
constexpr double kHintSeconds = 4.0;
constexpr double kHintFadeSeconds = 0.3;

IslandFullscreenHintView* g_hint = nil;

}  // namespace

void ShowFullscreenHint(const std::vector<void*>& handles, std::string_view text) {
    HideFullscreenHint();
    NSView* content = handles.empty() ? nil : (__bridge NSView*)handles.front();
    if (content == nil) {
        return;
    }
    NSString* line = [[NSString alloc] initWithBytes:text.data()
                                              length:text.size()
                                            encoding:NSUTF8StringEncoding];
    if (line == nil) {
        return;
    }
    NSTextField* label = [NSTextField labelWithString:line];
    label.font = [NSFont systemFontOfSize:kHintFontSize weight:NSFontWeightMedium];
    label.textColor = NSColor.whiteColor;
    [label sizeToFit];
    const NSRect bounds = content.bounds;
    // Never wider than the window: the start of the line gives way, the domain and Esc stay.
    const CGFloat room = bounds.size.width - 2 * (kHintPadding + kHintTopMargin);
    label.lineBreakMode = NSLineBreakByTruncatingHead;
    const CGFloat text_width = MIN(label.frame.size.width, MAX(room, 0));
    const CGFloat width = text_width + 2 * kHintPadding;
    const CGFloat y =
        content.isFlipped ? kHintTopMargin : bounds.size.height - kHintTopMargin - kHintHeight;
    IslandFullscreenHintView* hint = [[IslandFullscreenHintView alloc]
        initWithFrame:NSMakeRect((bounds.size.width - width) / 2, y, width, kHintHeight)];
    hint.autoresizingMask = NSViewMinXMargin | NSViewMaxXMargin |
                            (content.isFlipped ? NSViewMaxYMargin : NSViewMinYMargin);
    hint.wantsLayer = YES;
    hint.layer.backgroundColor = [NSColor colorWithWhite:0.0 alpha:0.75].CGColor;
    hint.layer.cornerRadius = kHintHeight / 2;
    label.frame = NSMakeRect(kHintPadding, (kHintHeight - label.frame.size.height) / 2, text_width,
                             label.frame.size.height);
    [hint addSubview:label];
    [content addSubview:hint positioned:NSWindowAbove relativeTo:nil];
    g_hint = hint;
    __weak IslandFullscreenHintView* shown = hint;
    dispatch_after(
        dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(kHintSeconds * NSEC_PER_SEC)),
        dispatch_get_main_queue(), ^{
          [NSAnimationContext
              runAnimationGroup:^(NSAnimationContext* context) {
                context.duration = kHintFadeSeconds;
                shown.animator.alphaValue = 0.0;
              }
              completionHandler:^{
                [shown removeFromSuperview];
              }];
        });
}

void HideFullscreenHint() {
    [g_hint removeFromSuperview];
    g_hint = nil;
}

}  // namespace island
