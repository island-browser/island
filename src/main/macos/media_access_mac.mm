#include "media_access_mac.h"

#import <AVFoundation/AVFoundation.h>

namespace island {

bool SystemBlocksMedia(PermissionKind kind) {
    const AVAuthorizationStatus status = [AVCaptureDevice
        authorizationStatusForMediaType:kind == PermissionKind::kCamera ? AVMediaTypeVideo
                                                                        : AVMediaTypeAudio];
    return status == AVAuthorizationStatusDenied || status == AVAuthorizationStatusRestricted;
}

}  // namespace island
