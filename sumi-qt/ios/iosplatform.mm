// UIKit pieces the Qt Quick host needs on iOS that Qt 6.12 does not expose (docs/agent/qt-spike.md, "iOS build",
//  "Safe area and window controls").  Built only on iOS (ios.cmake); declared in iosplatform.h.
#import <UIKit/UIKit.h>
#include <QWindow>
#include <algorithm>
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
