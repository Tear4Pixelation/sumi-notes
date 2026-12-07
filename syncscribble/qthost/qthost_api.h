#pragma once

// Boundary between the Qt Quick host (sumi-qt/) and the C++ core (docs/agent/qt-spike.md).
// Only plain types cross it: the Qt side includes no core, ugui or SDL header, so the two halves can be
//  built with different flags (the core: -fno-rtti -fno-exceptions, its own defines that change class
//  layouts) without an ODR mismatch.  Everything here runs on the one thread the core runs on - the host
//  uses Qt Quick's basic (single threaded) render loop for that reason.

namespace SumiHost {

enum PointerSource { SOURCE_MOUSE = 0, SOURCE_PEN = 1, SOURCE_ERASER = 2 };
enum PointerEvent { POINTER_PRESS = 0, POINTER_MOVE = 1, POINTER_RELEASE = 2 };
// mouse buttons, as SDL's masks (ScribbleInput reads the right button as the pen button)
enum PointerButton { BUTTON_LEFT = 1, BUTTON_MIDDLE = 2, BUTTON_RIGHT = 4 };
enum Tool { TOOL_PEN = 0, TOOL_HIGHLIGHTER, TOOL_ERASER, TOOL_SELECT, TOOL_PAN, TOOL_OTHER };

// glGetProcAddress resolves GL functions on the context current during this call and every render();
//  devicePixelRatio is the window's, screenWidth x screenHeight its screen's size in device pixels (the
//  first-run page size is made from it).  Starts SDL for events and timers only - no SDL window is created.
bool init(int argc, char** argv, void* (*glGetProcAddress)(const char*), float devicePixelRatio,
    int screenWidth, int screenHeight);
// drains SDL's queue (SvgGui timers, background thread wakeups) into the core; true if anything ran
bool pumpEvents();
// milliseconds until the core's next timer is due, or -1 for none
int msUntilNextTimer();
// draws the active canvas into the currently bound framebuffer, fbWidth x fbHeight device pixels
void render(int fbWidth, int fbHeight);
// x, y in the window's logical (device independent) pixels; pressure 0..1 (1 for a mouse)
void pointer(int event, int source, float x, float y, float pressure, unsigned int buttons);
// dx, dy in wheel notches (120 angle units = 1)
void wheel(float dx, float dy, bool ctrl, bool shift, float x, float y);

void undo();
void redo();
void setTool(int tool);
int currentTool();
void setPenColor(unsigned int argb);
unsigned int penColor();
bool openDocument(const char* path);
// the pen toolbar's swatch row, as ARGB, in the colors the current tool would draw with; returns how many
//  were written (at most maxCount)
int penSwatches(unsigned int* argbOut, int maxCount);

void shutdown();

}  // namespace SumiHost
