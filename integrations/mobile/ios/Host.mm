#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <dlfcn.h>
#import <mach-o/ldsyms.h>
#import <os/log.h>
#include <cstdio>
#include <cstring>
#include "case_game.h"

@protocol CaseUnityFramework <NSObject>
+ (id<CaseUnityFramework>)getInstance;
- (void)setExecuteHeader:(const struct mach_header_64 *)header;
- (void)runUIApplicationMainWithArgc:(int)argc argv:(char **)argv;
@end

extern void CaseOpenLobby(void);
extern void CasePollLobby(void);
static void *frameworkHandle;
static NSString *assetDirectory;

static void *GameExport(const char *name) {
    if (!frameworkHandle || !name || strncmp(name, "il2cpp_", 7) != 0) return nullptr;
    return dlsym(frameworkHandle, name);
}

static void GameLog(const char *message) {
    static os_log_t log=os_log_create("io.github.anayssa.casecoop", "station");
    os_log_with_type(log,OS_LOG_TYPE_DEFAULT,"[CASE LAN] %{public}s",message ? message : "");
    // Unified logging truncates long strings on the device. Xcode and
    // devicectl --console can collect a complete, parseable five-second sample.
    if (message && std::strncmp(message, "CASE metrics ", 13) == 0) {
        std::fprintf(stderr, "%s\n", message);
    }
}

// Build 13's UnityAppController creates the render window during application startup.
// UIKit delivers subsequent foreground/background transitions to this single window scene.
@interface CaseStationScene : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow *window;
@end

@implementation CaseStationScene
- (void)attachWindow:(UIScene *)scene {
    id<UIApplicationDelegate> controller = UIApplication.sharedApplication.delegate;
    if (![scene isKindOfClass:UIWindowScene.class] || ![controller respondsToSelector:@selector(window)]) return;
    UIWindow *gameWindow = controller.window;
    if (!gameWindow) return;
    self.window = gameWindow;
    if (gameWindow.windowScene != scene) {
        gameWindow.windowScene = (UIWindowScene *)scene;
        gameWindow.frame = ((UIWindowScene *)scene).coordinateSpace.bounds;
    }
    [gameWindow makeKeyAndVisible];
}
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options {
    [self attachWindow:scene];
}
- (void)sceneDidBecomeActive:(UIScene *)scene {
    UIApplication *app = UIApplication.sharedApplication;
    if ([app.delegate respondsToSelector:@selector(applicationDidBecomeActive:)]) [app.delegate applicationDidBecomeActive:app];
    [self attachWindow:scene];
}
- (void)sceneWillResignActive:(UIScene *)scene {
    UIApplication *app = UIApplication.sharedApplication;
    if ([app.delegate respondsToSelector:@selector(applicationWillResignActive:)]) [app.delegate applicationWillResignActive:app];
}
- (void)sceneWillEnterForeground:(UIScene *)scene {
    UIApplication *app = UIApplication.sharedApplication;
    if ([app.delegate respondsToSelector:@selector(applicationWillEnterForeground:)]) [app.delegate applicationWillEnterForeground:app];
}
- (void)sceneDidEnterBackground:(UIScene *)scene {
    UIApplication *app = UIApplication.sharedApplication;
    if ([app.delegate respondsToSelector:@selector(applicationDidEnterBackground:)]) [app.delegate applicationDidEnterBackground:app];
}
@end

@interface CaseGameLoop : NSObject
@end
@implementation CaseGameLoop
- (void)frame:(CADisplayLink *)link {
    if (UIApplication.sharedApplication.applicationState != UIApplicationStateActive) return;
    case_game_tick(GameExport, assetDirectory.fileSystemRepresentation, CaseOpenLobby, GameLog);
    CasePollLobby();
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        NSBundle *app = NSBundle.mainBundle;
        NSURL *url = [app.privateFrameworksURL URLByAppendingPathComponent:@"UnityFramework.framework"];
        NSBundle *framework = [NSBundle bundleWithURL:url];
        NSError *error = nil;
        if (!framework || ![framework loadAndReturnError:&error]) {
            NSLog(@"[CASE LAN] UnityFramework could not load: %@", error);
            return 1;
        }
        Class<CaseUnityFramework> unityClass = (Class<CaseUnityFramework>)framework.principalClass;
        if (![unityClass respondsToSelector:@selector(getInstance)]) return 2;
        id<CaseUnityFramework> unity = [unityClass getInstance];
        if (![unity respondsToSelector:@selector(runUIApplicationMainWithArgc:argv:)] ||
            ![unity respondsToSelector:@selector(setExecuteHeader:)]) return 3;
        frameworkHandle = dlopen(framework.executablePath.fileSystemRepresentation, RTLD_LAZY | RTLD_NOLOAD);
        if (!frameworkHandle) return 4;
        assetDirectory = [app.resourcePath stringByAppendingPathComponent:@"CaseCoop"];
        [unity setExecuteHeader:&_mh_execute_header];
        [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidBecomeActiveNotification
                                                       object:nil queue:NSOperationQueue.mainQueue
                                                   usingBlock:^(NSNotification *note) {
            static dispatch_once_t once;
            dispatch_once(&once, ^{
                CaseGameLoop *target = [CaseGameLoop new];
                CADisplayLink *link = [CADisplayLink displayLinkWithTarget:target selector:@selector(frame:)];
                link.preferredFramesPerSecond = 0; // Follow the active display cadence.
                [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
            });
        }];
        [unity runUIApplicationMainWithArgc:argc argv:argv];
    }
    return 0;
}
