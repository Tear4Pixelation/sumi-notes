#pragma once

#include <string>
#include <vector>
#include <functional>
#include "resources.h"

class Painter;
class SvgGui;
class Window;
class Dialog;
class ScribbleArea;
struct SDL_Window;
struct NVGpath;

class Application
{
public:
  static SvgGui* gui;

  static void setupUIScale(float horzdpi = 0);
  static bool processEvents();
  static void layoutAndDrawSW();
  static void layoutAndDrawGL();
  static void layoutAndDraw();
  static void execWindow(Window* w);
  static int execDialog(Dialog* dialog);
  static void asyncDialog(Dialog* dialog, const std::function<void(int)>& callback = NULL);
  static void finish() { runApplication = false; }
  // tests: the last frame painted, RGBA (SW: the screen's byte order), top row first
  static bool readFramebuffer(std::vector<unsigned char>& out, int& w, int& h);
  // nanovg_gl fills: bounds whose fill quad covers every winding quad of the paths (application.cpp)
  static void windingFillBounds(const NVGpath* paths, int npaths, const float* clipped, float* out);

#if SUMI_QT_HOST
  // Qt Quick host (sumi-qt/, qthost/qthost.cpp): Qt owns the window, the GL context and the input
  static bool hostInit(int argc, char* argv[], void* (*glGetProcAddress)(const char*), float pxRatio,
      int screenWidth, int screenHeight);
  // each pane (scribbleAreas[i]) into rects[4*i..] = x, y, width, height device pixels (y down) of the bound
  //  framebuffer, fbHeight high; a pane the split does not show (or with an empty rect) is skipped
  static void hostRender(const int* rects, int paneCount, int fbHeight);
  static void hostInvalidate();  // the next hostRender() draws every pane in full
  static bool hostNeedsRender();
  // textures are being uploaded in parts (Painter::continueUploads): the host keeps rendering frames
  static bool hostUploadsPending();
  // when the host must render again by itself: 0 next frame, > 0 in that many ms, -1 not needed
  static int hostFrameDelay();
  static void hostPinchPreview(struct HostPaneState& state, ScribbleArea* area, struct NVGLUframebuffer* paneFB, int width, int height);  // a frame would draw something in a pane
  static void hostVerifyPane(int pane, ScribbleArea* area, struct NVGLUframebuffer* paneFB);  // SUMI_HOST_VERIFY
  // pane: index into scribbleAreas; x, y relative to that pane's item.  A press makes the pane the active one
  static void hostPointer(int pane, int sdlType, long long touchId, unsigned int buttons, float x, float y, float pressure,
      float tiltX = 0, float tiltY = 0);
  static void hostWheel(int pane, float dx, float dy, bool ctrl, bool shift, float x, float y);
  static void hostTouch(int pane, int sdlType, long long fingerId, float x, float y, float pressure, float diameter);
  static ScribbleArea* hostPaneArea(int pane);  // NULL if the split does not show it
  // panes 0 and 1 are the main window's split, 2.. the document windows' (ScribbleApp::MAX_WINDOW_AREAS)
  static constexpr int HOST_MAX_PANES = 8;
  static void hostShutdown();
  static float hostPxRatio;
  static int hostScreenWidth, hostScreenHeight;  // device pixels
#endif

  // px per unit images are kept at on save (savePicScaled): the ugui app's paintScale, which the Qt host
  //  computes separately since its own paintScale is Qt's pixel ratio (setupUIScale)
  static float imageSaveScale;

//private:
  static bool runApplication;
  static bool glRender;
  static bool isSuspended;
  static SDL_Window* sdlWindow;
  static Painter* painter;
  static std::string appDir;
};
