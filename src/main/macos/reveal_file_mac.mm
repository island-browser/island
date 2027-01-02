#include "reveal_file.h"

#import <Cocoa/Cocoa.h>

namespace island {

void RevealInFileManager(const std::filesystem::path& file) {
    NSString* path = [NSString stringWithUTF8String:file.c_str()];
    if (path != nil) {
        [NSWorkspace.sharedWorkspace
            activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:path] ]];
    }
}

}  // namespace island
