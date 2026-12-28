#include "media_access_mac.h"

#import <AVFoundation/AVFoundation.h>

namespace island {

bool SystemBlocksMedia(PermissionKind kind) {
    const AVAuthorizationStatus status = [AVCaptureDevice
        authorizationStatusForMediaType:kind == PermissionKind::kCamera ? AVMediaTypeVideo
                                                                        : AVMediaTypeAudio];
    return status == AVAuthorizationStatusDenied || status == AVAuthorizationStatusRestricted;
}

void WithSystemMedia(bool camera, bool microphone, std::function<void(bool)> done) {
    if (!camera && !microphone) {
        done(true);
        return;
    }
    AVMediaType type = camera ? AVMediaTypeVideo : AVMediaTypeAudio;
    const bool microphone_left = camera && microphone;
    void (^next)(BOOL) = ^(BOOL granted) {
      if (!granted) {
          done(false);
          return;
      }
      WithSystemMedia(false, microphone_left, done);
    };
    const AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:type];
    if (status != AVAuthorizationStatusNotDetermined) {
        next(status == AVAuthorizationStatusAuthorized);
        return;
    }
    [AVCaptureDevice requestAccessForMediaType:type
                             completionHandler:^(BOOL granted) {
                               dispatch_async(dispatch_get_main_queue(), ^{
                                 next(granted);
                               });
                             }];
}

}  // namespace island
