#include "camera_permission.hpp"

#import <AVFoundation/AVFoundation.h>

#include <dispatch/dispatch.h>

namespace oi {

std::string wait_for_camera_permission() {
  @autoreleasepool {
    AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    if (status == AVAuthorizationStatusNotDetermined) {
      // Shows the dialog; the handler runs when the person has answered.
      dispatch_semaphore_t answered = dispatch_semaphore_create(0);
      [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                               completionHandler:^(BOOL) {
                                 dispatch_semaphore_signal(answered);
                               }];
      dispatch_semaphore_wait(answered, DISPATCH_TIME_FOREVER);
      status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    }
    if (status == AVAuthorizationStatusAuthorized) return {};
    return status == AVAuthorizationStatusRestricted
               ? "camera access is restricted on this Mac (for example by a screen-time or management setting)"
               : "camera access is denied for the app running OpenIris 2: allow it in System Settings > Privacy & "
                 "Security > Camera, then start again";
  }
}

}  // namespace oi
