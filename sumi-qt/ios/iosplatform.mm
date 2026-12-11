// UIKit pieces the Qt Quick host needs on iOS that Qt 6.12 does not expose (docs/agent/qt-spike.md, "iOS build",
//  "Safe area and window controls").  Built only on iOS (ios.cmake); declared in iosplatform.h.
#import <UIKit/UIKit.h>
#include <QPointer>
#include <QWindow>
#include <algorithm>
#include <string>
#include <vector>
#include "iosplatform.h"

// a QWindow's native handle on iOS is its QUIView
static UIView* viewOfWindow(QWindow* window)
{
  if(!window || !window->handle())
    return nil;
  return reinterpret_cast<UIView*>(window->winId());
}

// iPadOS 26 windowing: the close / minimize / tile controls sit in the window's top left corner and, for an
//  app built with the iOS 26 SDK, they are NOT part of the safe area (only apps in compatibility mode get a top
//  inset for them).  UIKit gives the room they take as the safe area adapted to the corner: horizontally, the
//  leading inset grows past the controls; vertically, the top inset grows below them.  0 elsewhere: full screen,
//  older systems, iPhone.
bool iosWindowControlsInsets(QWindow* window, double* leading, double* top)
{
  *leading = 0;
  *top = 0;
  UIView* view = viewOfWindow(window);
  if(!view)
    return false;
#if defined(__IPHONE_26_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_26_0
  if(@available(iOS 26.0, *)) {
    UIEdgeInsets plain = view.safeAreaInsets;
    UIViewLayoutRegion* horizontalRegion =
        [UIViewLayoutRegion safeAreaLayoutRegionWithCornerAdaptation:UIViewLayoutRegionAdaptivityAxisHorizontal];
    UIViewLayoutRegion* verticalRegion =
        [UIViewLayoutRegion safeAreaLayoutRegionWithCornerAdaptation:UIViewLayoutRegionAdaptivityAxisVertical];
    UIEdgeInsets horizontal = [view edgeInsetsForLayoutRegion:horizontalRegion];
    UIEdgeInsets vertical = [view edgeInsetsForLayoutRegion:verticalRegion];
    // only what the controls add: the plain safe area is applied separately (QML SafeArea)
    *leading = std::max(0.0, double(horizontal.left - plain.left));
    *top = std::max(0.0, double(vertical.top - plain.top));
    return true;
  }
#endif
  return false;
}

// The status bar's text follows the window's light/dark appearance: Qt picks UIStatusBarStyleDefault for a
//  window with Qt::ExpandedClientAreaHint (qiosviewcontroller.mm, updateStatusBarProperties), which UIKit draws
//  dark on a light interface style and light on a dark one.  The app's theme is its own setting, so the UIWindow
//  is told which one it is.
void iosSetDarkAppearance(QWindow* window, bool dark)
{
  UIView* view = viewOfWindow(window);
  UIWindow* uiWindow = view.window;
  if(!uiWindow)
    return;
  UIUserInterfaceStyle style = dark ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
  if(uiWindow.overrideUserInterfaceStyle == style)
    return;
  uiWindow.overrideUserInterfaceStyle = style;
  [uiWindow.rootViewController setNeedsStatusBarAppearanceUpdate];
}

void iosHapticTick()
{
  // UIKit feedback generators do nothing on hardware without a Taptic Engine (iPad)
  static UIImpactFeedbackGenerator* generator = [[UIImpactFeedbackGenerator alloc]
      initWithStyle:UIImpactFeedbackStyleLight];
  [generator impactOccurred];
}

bool iosIsPad()
{
  return [UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPad;
}

void iosSetIdleTimerDisabled(bool disabled)
{
  [UIApplication sharedApplication].idleTimerDisabled = disabled ? YES : NO;
}

// --- Multiple windows (docs/agent/qt-spike.md "Multiple windows")
//
// Qt 6.12 (qtbase src/plugins/platforms/ios): every scene gets a QUIWindow whose root view controller is a
//  QIOSViewController (QIOSWindowSceneDelegate, qiosapplicationdelegate.mm), but a top-level QWindow's view goes
//  into rootViewForScreen() - the first connected scene on its UIScreen (qiosglobal.mm, qioswindow.mm setParent)
//  - and a new scene's view controller pulls every top-level window on the screen into that scene again
//  (qiosviewcontroller.mm viewDidLoad).  On an iPad every scene is on the one screen, so all windows would pile
//  up in one scene.  Each window's view is therefore moved into the root view of its own scene here, and put
//  back after every scene connection.  The root view (QIOSDesktopManagerView) lays out a maximized window to its
//  scene's bounds and unhides that scene's UIWindow when the view arrives (didAddSubview), as for its own.
//  Manual retain/release: this file is built without ARC, as the rest of the target.

namespace {
struct ScenePlacement
{
  QPointer<QWindow> window;
  std::string sceneId;  // UISceneSession.persistentIdentifier, the same across reconnections
  bool main = false;
};
std::vector<ScenePlacement> placements;
IosSceneHandlers sceneHandlers = {};
bool watchingScenes = false;
// Open in New Window paths waiting for their scene, oldest first (a scene connecting takes the first)
NSMutableArray* pendingDocumentPaths = nil;
NSString* const sceneDocumentKey = @"sumiDocument";
NSString* const documentActivityType = @"de.gipflig.sumi.document";
}

static std::string sceneIdOf(UIScene* scene)
{
  const char* identifier = scene.session.persistentIdentifier.UTF8String;
  return identifier ? identifier : "";
}

static UIWindowScene* windowSceneWithId(const std::string& sceneId)
{
  for(UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if([scene isKindOfClass:UIWindowScene.class] && sceneIdOf(scene) == sceneId)
      return static_cast<UIWindowScene*>(scene);
  }
  return nil;
}

// the scene's Qt root view (QIOSViewController's QIOSDesktopManagerView), where Qt keeps its windows' views
static UIView* rootViewOfScene(UIWindowScene* scene)
{
  Class qtWindowClass = NSClassFromString(@"QUIWindow");
  for(UIWindow* uiWindow in scene.windows) {
    if(!qtWindowClass || [uiWindow isKindOfClass:qtWindowClass])
      return uiWindow.rootViewController.view;
  }
  return nil;
}

static void placeView(QWindow* window, const std::string& sceneId)
{
  UIView* view = viewOfWindow(window);
  UIView* root = rootViewOfScene(windowSceneWithId(sceneId));
  if(!view || !root || view.superview == root)
    return;
  [root addSubview:view];
  [root setNeedsLayout];
}

static void restorePlacements()
{
  for(const ScenePlacement& placement : placements) {
    if(placement.window)
      placeView(placement.window, placement.sceneId);
  }
}

static ScenePlacement* mainPlacement()
{
  for(ScenePlacement& placement : placements) {
    if(placement.main)
      return &placement;
  }
  return nullptr;
}

static bool sceneShowsWindow(const std::string& sceneId)
{
  for(const ScenePlacement& placement : placements) {
    if(placement.window && placement.sceneId == sceneId)
      return true;
  }
  return false;
}

static void sceneConnected(UIScene* scene)
{
  if(![scene isKindOfClass:UIWindowScene.class]
      || ![scene.session.role isEqualToString:UIWindowSceneSessionRoleApplication])
    return;
  // Qt's view controller for this scene has just pulled every window into one scene
  restorePlacements();
  const std::string sceneId = sceneIdOf(scene);
  if(sceneShowsWindow(sceneId))
    return;
  // the main window lost its scene (closed in the app switcher while a document window stayed): it comes back
  //  in its own scene reconnecting, or in the next new one, before any document window
  ScenePlacement* mainWindowPlacement = mainPlacement();
  if(mainWindowPlacement && mainWindowPlacement->window && !windowSceneWithId(mainWindowPlacement->sceneId)) {
    mainWindowPlacement->sceneId = sceneId;
    placeView(mainWindowPlacement->window, sceneId);
    return;
  }
  NSString* path = nil;
  if(pendingDocumentPaths.count > 0) {
    path = [[pendingDocumentPaths[0] retain] autorelease];
    [pendingDocumentPaths removeObjectAtIndex:0];
  }
  else
    path = scene.session.userInfo[sceneDocumentKey];
  if(sceneHandlers.connected)
    sceneHandlers.connected(sceneHandlers.context, sceneId.c_str(), path.UTF8String ? path.UTF8String : "");
}

static void sceneDisconnected(UIScene* scene)
{
  const std::string sceneId = sceneIdOf(scene);
  ScenePlacement* mainWindowPlacement = mainPlacement();
  if(mainWindowPlacement && mainWindowPlacement->sceneId == sceneId)
    return;  // the main window waits for a scene (sceneConnected)
  if(sceneShowsWindow(sceneId) && sceneHandlers.disconnected)
    sceneHandlers.disconnected(sceneHandlers.context, sceneId.c_str());
}

void iosWatchScenes(QWindow* mainWindow, const IosSceneHandlers& handlers)
{
  sceneHandlers = handlers;
  UIView* view = viewOfWindow(mainWindow);
  if(!mainPlacement() && view.window.windowScene) {
    ScenePlacement placement;
    placement.window = mainWindow;
    placement.sceneId = sceneIdOf(view.window.windowScene);
    placement.main = true;
    placements.push_back(placement);
  }
  if(watchingScenes)
    return;
  watchingScenes = true;
  pendingDocumentPaths = [[NSMutableArray alloc] init];
  NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
  // after Qt's scene delegate (scene:willConnectToSession:) has made the scene's window and view controller
  [center addObserverForName:UISceneWillConnectNotification object:nil queue:NSOperationQueue.mainQueue
      usingBlock:^(NSNotification* note) {
    UIScene* scene = [note.object retain];
    dispatch_async(dispatch_get_main_queue(), ^{
      sceneConnected(scene);
      [scene release];
    });
  }];
  [center addObserverForName:UISceneDidDisconnectNotification object:nil queue:NSOperationQueue.mainQueue
      usingBlock:^(NSNotification* note) {
    sceneDisconnected(note.object);
  }];
  // scenes restored with the app before this ran: each one without a window gets one now
  for(UIScene* scene in UIApplication.sharedApplication.connectedScenes)
    sceneConnected(scene);
}

bool iosSupportsMultipleScenes()
{
  return UIApplication.sharedApplication.supportsMultipleScenes;
}

bool iosRequestDocumentScene(const char* documentPath)
{
  if(!iosSupportsMultipleScenes() || !pendingDocumentPaths)
    return false;
  NSString* path = [NSString stringWithUTF8String:documentPath];
  [pendingDocumentPaths addObject:path];
  NSUserActivity* activity = [[[NSUserActivity alloc] initWithActivityType:documentActivityType] autorelease];
  activity.userInfo = @{sceneDocumentKey: path};
  void (^failed)(NSError*) = ^(NSError* error) {
    NSLog(@"Sumi: no new window: %@", error);
    [pendingDocumentPaths removeObject:path];
  };
  if(@available(iOS 17.0, *)) {
    UISceneSessionActivationRequest* request =
        [UISceneSessionActivationRequest requestWithRole:UIWindowSceneSessionRoleApplication];
    request.userActivity = activity;
    [UIApplication.sharedApplication activateSceneSessionForRequest:request errorHandler:failed];
  }
  else {
    [UIApplication.sharedApplication requestSceneSessionActivation:nil userActivity:activity options:nil
        errorHandler:failed];
  }
  return true;
}

void iosPlaceWindowInScene(QWindow* window, const char* sceneId)
{
  if(!window)
    return;
  window->create();  // the view exists from here: Qt put it into the first scene, it moves now
  for(ScenePlacement& placement : placements) {
    if(placement.window == window) {
      placement.sceneId = sceneId;
      placeView(window, placement.sceneId);
      return;
    }
  }
  ScenePlacement placement;
  placement.window = window;
  placement.sceneId = sceneId;
  placements.push_back(placement);
  placeView(window, placement.sceneId);
}

void iosSetSceneDocument(const char* sceneId, const char* documentPath)
{
  UIWindowScene* scene = windowSceneWithId(sceneId);
  if(!scene)
    return;
  NSMutableDictionary* info = [[scene.session.userInfo mutableCopy] autorelease];
  if(!info)
    info = [NSMutableDictionary dictionary];
  info[sceneDocumentKey] = [NSString stringWithUTF8String:documentPath];
  scene.session.userInfo = info;
}

void iosDismissScene(const char* sceneId)
{
  UIWindowScene* scene = windowSceneWithId(sceneId);
  ScenePlacement* mainWindowPlacement = mainPlacement();
  if(!scene || (mainWindowPlacement && mainWindowPlacement->sceneId == sceneId))
    return;
  [UIApplication.sharedApplication requestSceneSessionDestruction:scene.session options:nil errorHandler:nil];
}

void iosForgetWindow(QWindow* window)
{
  placements.erase(std::remove_if(placements.begin(), placements.end(), [window](const ScenePlacement& placement){
    return !placement.window || placement.window == window;
  }), placements.end());
}
