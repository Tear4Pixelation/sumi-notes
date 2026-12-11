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
