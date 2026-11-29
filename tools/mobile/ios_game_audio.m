// Capture the sound port of one connected iPhone's muxed USB screen source on macOS.
// Compile with: clang -fobjc-arc -Wno-deprecated-declarations -framework Foundation
//   -framework AVFoundation -framework CoreMediaIO ios_game_audio.m -o ios-game-audio
// Keep CASE in the foreground and save to a private directory.
#import <Foundation/Foundation.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreMediaIO/CoreMediaIO.h>
#include <stdlib.h>

@interface CaptureResult : NSObject <AVCaptureFileOutputRecordingDelegate>
@property (atomic) BOOL started;
@property (atomic) BOOL finished;
@property (atomic) BOOL saved;
@end

@implementation CaptureResult
- (void)captureOutput:(AVCaptureFileOutput *)output didStartRecordingToOutputFileAtURL:(NSURL *)url
       fromConnections:(NSArray<AVCaptureConnection *> *)connections {
    self.started = YES;
    fprintf(stderr, "Recording began at Unix time %.3f\n", NSDate.date.timeIntervalSince1970);
}
- (void)captureOutput:(AVCaptureFileOutput *)output didFinishRecordingToOutputFileAtURL:(NSURL *)url
       fromConnections:(NSArray<AVCaptureConnection *> *)connections error:(NSError *)error {
    self.saved = !error || [error.userInfo[AVErrorRecordingSuccessfullyFinishedKey] boolValue];
    if (error)
        fprintf(stderr, "%s\n", error.localizedDescription.UTF8String);
    self.finished = YES;
}
@end

static OSStatus allowDiscovery(CMIOObjectPropertySelector selector, UInt32 allow) {
    CMIOObjectPropertyAddress address = {selector, kCMIOObjectPropertyScopeGlobal,
                                        kCMIOObjectPropertyElementMain};
    return CMIOObjectSetPropertyData(kCMIOObjectSystemObject, &address, 0, NULL, sizeof(allow), &allow);
}

static void poll(void) {
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.05]];
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 3) {
            fprintf(stderr, "Usage: ios-game-audio NEW_PRIVATE.wav SECONDS (2–180)\n");
            return 2;
        }
        NSString *path = [NSString stringWithUTF8String:argv[1]];
        char *end = NULL;
        long seconds = strtol(argv[2], &end, 10);
        if (!path || ![path.pathExtension.lowercaseString isEqualToString:@"wav"] ||
            *end || seconds < 2 || seconds > 180 || [[NSFileManager defaultManager] fileExistsAtPath:path]) {
            fprintf(stderr, "Specify a new WAV path and a duration of 2–180 seconds.\n");
            return 2;
        }

        if (allowDiscovery(kCMIOHardwarePropertyAllowWirelessScreenCaptureDevices, 0) ||
            allowDiscovery(kCMIOHardwarePropertyAllowScreenCaptureDevices, 1)) {
            fprintf(stderr, "Wired screen audio discovery is unavailable.\n");
            return 1;
        }
        NSDate *timeout = [NSDate dateWithTimeIntervalSinceNow:5];
        NSArray<AVCaptureDevice *> *sources;
        do {
            poll();
            sources = [AVCaptureDevice devicesWithMediaType:AVMediaTypeMuxed];
        } while (!sources.count && timeout.timeIntervalSinceNow > 0);
        if (sources.count != 1) {
            fprintf(stderr, "Expected one connected muxed screen source, found %lu.\n", (unsigned long)sources.count);
            return 1;
        }

        NSError *error = nil;
        AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:sources.firstObject error:&error];
        AVCaptureSession *session = [AVCaptureSession new];
        if (!input || ![session canAddInput:input]) {
            fprintf(stderr, "Cannot attach wired input: %s\n", error.localizedDescription.UTF8String ?: "unavailable");
            return 1;
        }
        [session addInput:input];
        AVCaptureAudioFileOutput *audio = [AVCaptureAudioFileOutput new];
        if (![session canAddOutput:audio]) {
            fprintf(stderr, "Cannot attach the audio-only file output.\n");
            return 1;
        }
        [session addOutput:audio];
        if (![audio connectionWithMediaType:AVMediaTypeAudio]) {
            fprintf(stderr, "The connected device supplied no game audio port.\n");
            return 1;
        }
        CaptureResult *result = [CaptureResult new];
        [session startRunning];
        [audio startRecordingToOutputFileURL:[NSURL fileURLWithPath:path] outputFileType:AVFileTypeWAVE
                        recordingDelegate:result];
        timeout = [NSDate dateWithTimeIntervalSinceNow:10];
        while (!result.started && !result.finished && timeout.timeIntervalSinceNow > 0) poll();
        timeout = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (result.started && !result.finished && timeout.timeIntervalSinceNow > 0) poll();
        if (!result.finished) [audio stopRecording];
        timeout = [NSDate dateWithTimeIntervalSinceNow:10];
        while (!result.finished && timeout.timeIntervalSinceNow > 0) poll();
        [session stopRunning];
        return result.started && result.finished && result.saved ? 0 : 1;
    }
}
