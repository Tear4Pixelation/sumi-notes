// Core side of the Qt Quick host boundary (qthost_api.h, docs/agent/qt-spike.md).  Compiled only into the
//  QT_HOST=1 core library; everything the Qt side may ask of the core goes through these functions.

#include "qthost_api.h"
#include <cmath>
#include "application.h"
#include "scribbleapp.h"
#include "scribblearea.h"
#include "scribbledoc.h"
#include "scribblemode.h"
#include "scribbleinput.h"
#include "pentoolbar.h"
#include <algorithm>
#include "ugui/svggui.h"
#include "ugui/svggui_platform.h"
#include "ulib/platformutil.h"

namespace SumiHost {

static ScribbleArea* activeArea()
{
  return ScribbleApp::app ? ScribbleApp::app->activeArea() : NULL;
}

bool init(int argc, char** argv, void* (*glGetProcAddress)(const char*), float devicePixelRatio,
    int screenWidth, int screenHeight)
{
  return Application::hostInit(argc, argv, glGetProcAddress, devicePixelRatio, screenWidth, screenHeight);
}

bool pumpEvents()
{
  SvgGui* gui = Application::gui;
  if(!gui)
    return false;
  bool processed = false;
  SDL_Event event;
  while(SDL_PollEvent(&event)) {
    gui->sdlEvent(&event);
    processed = true;
  }
  return processed;
}

int msUntilNextTimer()
{
  SvgGui* gui = Application::gui;
  if(!gui || gui->nextTimeout <= 0)
    return -1;
  Timestamp now = mSecSinceEpoch();
  return gui->nextTimeout > now ? int(gui->nextTimeout - now) : 0;
}

void render(int fbWidth, int fbHeight)
{
  Application::hostRender(fbWidth, fbHeight);
}

void pointer(int eventType, int source, float x, float y, float pressure, unsigned int buttons)
{
  int sdlType = eventType == POINTER_PRESS ? SDL_FINGERDOWN
      : eventType == POINTER_RELEASE ? SDL_FINGERUP : SDL_FINGERMOTION;
  long long touchId = source == SOURCE_PEN ? PenPointerPen
      : source == SOURCE_ERASER ? PenPointerEraser : SDL_TOUCH_MOUSEID;
  Application::hostPointer(sdlType, touchId, buttons, x, y, pressure);
}

void wheel(float dx, float dy, bool ctrl, bool shift, float x, float y)
{
  Application::hostWheel(dx, dy, ctrl, shift, x, y);
}

void undo()
{
  if(ScribbleApp::app && ScribbleApp::app->activeDoc())
    ScribbleApp::app->activeDoc()->doCommand(ID_UNDO);
}

void redo()
{
  if(ScribbleApp::app && ScribbleApp::app->activeDoc())
    ScribbleApp::app->activeDoc()->doCommand(ID_REDO);
}

void setTool(int tool)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return;
  switch(tool) {
  case TOOL_PEN: app->setDrawTool(ScribbleMode::DRAWTOOL_PEN); break;
  case TOOL_HIGHLIGHTER: app->setDrawTool(ScribbleMode::DRAWTOOL_HIGHLIGHT); break;
  case TOOL_ERASER: app->setMode(MODE_ERASE); break;
  case TOOL_SELECT: app->setMode(MODE_SELECT); break;
  case TOOL_PAN: app->setMode(MODE_PAN); break;
  default: break;
  }
}

int currentTool()
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return TOOL_OTHER;
  int mode = app->scribbleMode->getMode();
  switch(ScribbleMode::getModeType(mode)) {
  case MODE_STROKE:
    return app->scribbleMode->drawTool == ScribbleMode::DRAWTOOL_HIGHLIGHT ? TOOL_HIGHLIGHTER : TOOL_PEN;
  case MODE_ERASE: return TOOL_ERASER;
  case MODE_SELECT: return TOOL_SELECT;
  case MODE_PAN: return TOOL_PAN;
  default: return TOOL_OTHER;
  }
}

void setPenColor(unsigned int argb)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return;
  ScribblePen pen = *app->getPen();
  pen.color = Color::fromArgb(argb);
  app->setPen(pen);
}

unsigned int penColor()
{
  ScribbleApp* app = ScribbleApp::app;
  return app ? app->getPen()->color.argb() : 0xFF000000;
}

int penSwatches(unsigned int* argbOut, int maxCount)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || !app->penToolbar)
    return 0;
  int count = std::min(int(app->penToolbar->hostSwatchCount()), maxCount);
  for(int i = 0; i < count; ++i)
    argbOut[i] = app->penToolbar->hostSwatch(i).argb();
  return count;
}

bool openDocument(const char* path)
{
  return ScribbleApp::app && ScribbleApp::app->openDocument(std::string(path));
}

void shutdown()
{
  Application::hostShutdown();
}

}  // namespace SumiHost
