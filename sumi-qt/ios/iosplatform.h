#pragma once

// iOS only (iosplatform.mm): UIKit state Qt 6.12 does not expose.  See docs/agent/qt-spike.md, "iOS build".
class QWindow;

// iPadOS 26 window controls (traffic lights) in points, beyond the window's plain safe area: how far the top
//  bar's leading edge must stay right of them, and how far content must stay below them.  False (both 0) where
//  the system has no such controls.
bool iosWindowControlsInsets(QWindow* window, double* leading, double* top);
// the UIWindow's light or dark interface style, which the status bar's text colour follows
void iosSetDarkAppearance(QWindow* window, bool dark);
// one light impact from the Taptic Engine; a no-op on an iPad (no motor)
void iosHapticTick();
// an iPad (UIUserInterfaceIdiomPad): a pen device, so one finger scrolls from the start (SumiHost::assumePenDevice)
bool iosIsPad();
// Keep screen on: the idle timer (auto-lock) is off while true
void iosSetIdleTimerDisabled(bool disabled);

// --- multiple windows (docs/agent/qt-spike.md "Multiple windows"): one UIWindowScene per Sumi window.  Qt 6.12
//  makes a QUIWindow and a root view controller for every scene (QIOSWindowSceneDelegate), but puts every
//  top-level QWindow into the first scene on the screen (rootViewForScreen), and every new scene's view
//  controller pulls them all into that one again (viewDidLoad).  These keep each window in its own scene.
struct IosSceneHandlers
{
  void* context;
  // a scene the system connected that shows no window of ours (iPadOS New Window, a dragged out window, a
  //  restored one): the host makes a document window for it; `documentPath` is what it showed last, or what
  //  iosRequestDocumentScene asked for, or empty
  void (*connected)(void* context, const char* sceneId, const char* documentPath);
  // a document window's scene is gone (closed in the app switcher or by its close control, or let go by the
  //  system; its session keeps the document for a reconnection).  The main window's scene going calls nothing:
  //  the main window waits, out of any scene, for that scene to come back or the next new one
  void (*disconnected)(void* context, const char* sceneId);
};
// after the main window is up: which scene it is in, and from now on every scene connecting or going
void iosWatchScenes(QWindow* mainWindow, const IosSceneHandlers& handlers);
// UIApplicationSupportsMultipleScenes (Info.plist) and an iPad: whether New Window can work at all
bool iosSupportsMultipleScenes();
// Open in New Window: asks the system for a new scene; `connected` follows with this path
bool iosRequestDocumentScene(const char* documentPath);
// the window belongs in that scene (its view moves there, now and whenever Qt moves it back)
void iosPlaceWindowInScene(QWindow* window, const char* sceneId);
// what the scene shows, kept by the system with the scene (UISceneSession.userInfo) for its next connection
void iosSetSceneDocument(const char* sceneId, const char* documentPath);
// the window closed itself (its tab closed): the scene goes too, or it would stay empty
void iosDismissScene(const char* sceneId);
// the window is closing: it no longer belongs anywhere
void iosForgetWindow(QWindow* window);
