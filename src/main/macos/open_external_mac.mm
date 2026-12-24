#include "open_external.h"

#import <Cocoa/Cocoa.h>

namespace island {

void OpenInOtherApp(const std::string& url) {
    NSURL* target = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
    if (target != nil) {
        [NSWorkspace.sharedWorkspace openURL:target];
    }
}

}  // namespace island
