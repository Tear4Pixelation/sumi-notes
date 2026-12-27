// Core side of the Qt Quick host boundary (qthost_api.h, docs/agent/qt-spike.md).  Compiled only into the
//  QT_HOST=1 core library; everything the Qt side may ask of the core goes through these functions.

#include "qthost_api.h"
#include <cmath>
#include <atomic>
#include "application.h"
#include "scribbleapp.h"
#include "scribblearea.h"
#include "scribbledoc.h"
#include "scribblemode.h"
#include "scribbleinput.h"
#include "pentoolbar.h"
#include "mainwindow.h"
#include "scribbleconfig.h"
#include "resources.h"
#include "tagstore.h"
#include "cover.h"
#include "undopersist.h"
#include "pdfimport.h"
#include "addpagemenu.h"
#include "newdocdialog.h"
#include "tagdoclist.h"
#include "atomicfile.h"
#include "screenshot.h"
#include "rulingdialog.h"
#include "themedialog.h"
#include "linkdialog.h"
#include "scandialog.h"
#include "ulib/imagewarp.h"
#include "scribblesync.h"
#include "qthost_core.h"
#include "usvg/svgparser.h"
#include "usvg/svgpainter.h"
#include <algorithm>
#include <memory>
#include <cstring>
#include <deque>
#include <iterator>
#include <string>
#include "ulib/fileutil.h"
#include "ugui/svggui.h"
#include "ugui/svggui_platform.h"
#include "ulib/platformutil.h"

// res_ui.cpp: the Preferences dialog's <pref> list, which the Qt Settings are built from too
extern const char* prefInfoXML;

namespace SumiHost {

static ScribbleArea* activeArea()
{
  return ScribbleApp::app ? ScribbleApp::app->activeArea() : NULL;
}

static ScribbleDoc* activeDoc()
{
  return ScribbleApp::app ? ScribbleApp::app->activeDoc() : NULL;
}

// The crop dialog's core half while the QML dialog is open (openScreenshotCrop / openImageEditCrop):
//  what ImageCropDialog holds in the ugui app, and what its accept needs afterwards
struct CropSession {
  int kind = CROP_NONE;
  ScribbleArea* area = NULL;
  ScribbleArea::ScreenshotCapture capture;
  ScribbleArea::ImageEditRequest edit;
  Image source = Image(0, 0);
  CropShape initial;
  int layers = SHOT_DEFAULT;
  unsigned int revision = 0;
};
static CropSession cropSession;

// the dialog the core asked for (requestDialog), until the host clears it
static int dialogKind = DIALOG_NONE;
static unsigned int dialogRevision = 0;
// Create Link while the QML dialog is open (openLinkDialog): the ugui LinkDialog's model
static std::unique_ptr<LinkModel> linkSession;
static unsigned int linkRevision = 0;

// Document scanning while the QML dialog is open (receiveScanPhoto): the ugui ScanDialog's model and the step
//  it shows (review a capture, or the pages grid)
struct ScanSession {
  ScanModel model;
  int step = SCAN_CORNERS;
  bool asPage = false;
  unsigned int photoRevision = 0;
  // "Detected badly" (scan feedback setting): the photo in hand is a fresh capture with its own detection (not a
  //  reopened page, whose stored corners are the user's), the corners detection gave, and where its report was
  //  written (the JSON is rewritten with the user's final corners when the review is left)
  bool freshDetection = false;
  Point detectedQuad[4];
  std::string reportJson;
  std::string reportBase;  // the report's path without extension
};
static std::unique_ptr<ScanSession> scanSession;
static unsigned int scanRevision = 0;
// the desktop camera while its QML dialog is open (openCamera): CameraDialog's state
struct CameraSession {
  std::vector<CameraInfo> cameras;
  std::unique_ptr<Camera> camera;
  int current = 0;
  Image frame = Image(0, 0);
  unsigned int frameRevision = 0;
};
static std::unique_ptr<CameraSession> cameraSession;
static unsigned int cameraRevision = 0;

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

void render(const int* rects, int paneCount, int fbHeight)
{
  Application::hostRender(rects, paneCount, fbHeight);
}

void invalidateCanvas()
{
  Application::hostInvalidate();
}

bool canvasNeedsRender()
{
  return Application::hostNeedsRender();
}

int canvasFrameDelay()
{
  return Application::hostFrameDelay();
}

// the watch runs on the pushing thread; the handler only posts to the host's event loop
static std::atomic<void (*)(void*)> wakeHandler{nullptr};
static std::atomic<void*> wakeContext{nullptr};

static int SDLCALL wakeWatch(void*, SDL_Event*)
{
  if(void (*handler)(void*) = wakeHandler.load())
    handler(wakeContext.load());
  return 0;
}

// PLATFORM_WakeEventLoop(): SvgGui::pushUserEvent() (postDeferred, worker threads) adds its event with
//  SDL_PeepEvents, which runs no event watch
void wakeHost()
{
  wakeWatch(NULL, NULL);
}

void setWakeHandler(void (*handler)(void* context), void* context)
{
  static bool watching = false;
  wakeContext = context;
  wakeHandler = handler;
  if(handler && !watching) {
    SDL_AddEventWatch(wakeWatch, NULL);
    watching = true;
  }
}

void pointer(int pane, int eventType, int source, float x, float y, float pressure, unsigned int buttons,
    float tiltX, float tiltY)
{
  int sdlType = eventType == POINTER_PRESS ? SDL_FINGERDOWN : eventType == POINTER_RELEASE ? SDL_FINGERUP
      : eventType == POINTER_CANCEL ? SVGGUI_FINGERCANCEL : SDL_FINGERMOTION;
  long long touchId = source == SOURCE_PEN ? PenPointerPen
      : source == SOURCE_ERASER ? PenPointerEraser : SDL_TOUCH_MOUSEID;
  Application::hostPointer(pane, sdlType, touchId, buttons, x, y, pressure, tiltX, tiltY);
}

bool paneScroll(int pane, float* position, float* extent)
{
  ScribbleArea* area = Application::hostPaneArea(pane);
  if(!area)
    return false;
  Dim extentFrac = 1;
  *position = float(area->getScrollPosition(&extentFrac));
  *extent = float(extentFrac);
  return true;
}

void setPaneScroll(int pane, float position)
{
  ScribbleArea* area = Application::hostPaneArea(pane);
  if(!area)
    return;
  // the scroller going down moves the content up: ScribbleWidget::setScroller's drag does scrollFrac(0, -delta)
  Dim current = area->getScrollPosition();
  if(current < 0)
    return;
  area->scrollFrac(0, current - std::min(std::max(position, 0.0f), 1.0f));
}

int paneCursor(int pane, float* radiusPx)
{
  ScribbleArea* area = Application::hostPaneArea(pane);
  *radiusPx = 0;
  int kind = area ? area->hostCursorKind(radiusPx) : CURSOR_ARROW;
  // the area's screen units are Qt logical px times inputScale (pointer()): the ring is drawn in logical px.
  //  This used to pass ERASESTROKE_RADIUS/unitsPerPx (device px) straight through, so on a 2x screen the
  //  eraser's ring was twice the radius it erases at
  *radiusPx = float(*radiusPx/Application::gui->inputScale);
  return kind;
}

void wheel(int pane, float dx, float dy, bool ctrl, bool shift, float x, float y)
{
  Application::hostWheel(pane, dx, dy, ctrl, shift, x, y);
}

void touch(int pane, int eventType, long long fingerId, float x, float y, float pressure, float diameter)
{
  int sdlType = eventType == POINTER_PRESS ? SDL_FINGERDOWN : eventType == POINTER_RELEASE ? SDL_FINGERUP
      : eventType == POINTER_CANCEL ? SVGGUI_FINGERCANCEL : SDL_FINGERMOTION;
  Application::hostTouch(pane, sdlType, fingerId, x, y, pressure, diameter);
}

int touchCount()
{
  return Application::gui ? int(Application::gui->touchPoints.size()) : 0;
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

int penWidthCount()
{
  return WidthPresets::COUNT;
}

int penWidthSelected()
{
  ScribbleApp* app = ScribbleApp::app;
  return app && app->penToolbar ? app->penToolbar->hostWidthSelected() : -1;
}

void selectPenWidth(int idx)
{
  ScribbleApp* app = ScribbleApp::app;
  if(app && app->penToolbar)
    app->penToolbar->hostSelectWidth(idx);
}

static PenToolbar* penToolbar()
{
  ScribbleApp* app = ScribbleApp::app;
  return app ? app->penToolbar : NULL;
}

bool penState(PenState* out)
{
  memset(out, 0, sizeof(*out));
  PenToolbar* toolbar = penToolbar();
  if(!toolbar)
    return false;
  const ScribblePen& pen = toolbar->pen;
  out->penMode = toolbar->mode == PenToolbar::PEN_MODE;
  out->relative = pen.hasFlag(ScribblePen::WIDTH_RELATIVE);
  out->width = pen.width;
  strncpy(out->widthText, toolbar->hostWidthText(pen.width).c_str(), sizeof(out->widthText) - 1);
  strncpy(out->widthLabel, toolbar->hostWidthLabel(), sizeof(out->widthLabel) - 1);
  for(int i = 0; i < WidthPresets::COUNT && i < 8; ++i) {
    out->presetWidths[i] = toolbar->hostPresetWidth(i);
    strncpy(out->presetTexts[i], toolbar->hostWidthText(toolbar->hostPresetWidth(i)).c_str(), sizeof(out->presetTexts[i]) - 1);
  }
  out->tip = toolbar->hostPenTip();
  out->pressure = int(std::lround(100*pen.pressureSensitivity()));
  out->centerOffered = toolbar->hostCenterOffered();
  out->centerOnLine = pen.hasFlag(ScribblePen::CENTER_ON_LINE);
  out->centerOffset = int(std::lround(100*pen.centerOffset()));
  out->snapToGrid = pen.hasFlag(ScribblePen::SNAP_TO_GRID);
  out->drawLines = pen.hasFlag(ScribblePen::LINE_DRAWING);
  out->dashStyle = toolbar->dashStyle;
  out->drawTool = ScribbleApp::app ? ScribbleApp::app->scribbleMode->drawTool : 0;
  // only where it can do anything: a chisel pen, once a stylus has sent tilt (ScribbleInput, penReportsTilt)
  out->tiltOffered = out->penMode && pen.hasFlag(ScribblePen::TIP_CHISEL)
      && ScribbleApp::cfg->Bool("penReportsTilt");
  out->tiltNib = pen.hasFlag(ScribblePen::TIP_TILT);
  out->nibAngleOffered = out->penMode && pen.hasFlag(ScribblePen::TIP_CHISEL);
  out->nibAngle = pen.nibAngle;
  return true;
}

void pickPenSwatch(int idx) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostPickSwatch(idx); }

int addPenSwatch(unsigned int argb)
{
  PenToolbar* toolbar = penToolbar();
  return toolbar ? toolbar->hostAddSwatch(Color::fromArgb(argb)) : -1;
}

void setPenSwatch(int idx, unsigned int argb) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetSwatch(idx, Color::fromArgb(argb)); }
void deletePenSwatch(int idx) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostDeleteSwatch(idx); }
void insertCurrentPenSwatch(int idx) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostInsertCurrent(idx); }
void setPenColorPicked(unsigned int argb) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetColor(Color::fromArgb(argb)); }

int penThemeColors(unsigned int* rawOut, unsigned int* shownOut, int maxCount)
{
  PenToolbar* toolbar = penToolbar();
  if(!toolbar)
    return 0;
  std::vector<Color> offer = toolbar->hostThemeColors();
  int count = std::min(int(offer.size()), maxCount);
  for(int i = 0; i < count; ++i) {
    rawOut[i] = offer[i].argb();
    shownOut[i] = toolbar->hostToolColor(offer[i]).argb();
  }
  return count;
}

void setPenWidth(float width, int presetIdx) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetWidth(width, presetIdx); }
void setPenWidthText(const char* text, int presetIdx) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetWidthText(text, presetIdx); }
void stepPenWidth(int steps, int presetIdx) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostStepWidth(steps, presetIdx); }
void setPenWidthRelative(bool relative) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetRelative(relative); }
void setPenTip(int tip) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetPenTip(tip); }
void setPenPressure(int percent) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetPressure(std::max(0, std::min(100, percent))); }
void setPenCenterOnLine(bool on) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetCenterOnLine(on); }
void setPenCenterOffset(int percent) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetCenterOffset(std::max(-100, std::min(100, percent))); }
void setPenSnapToGrid(bool on) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetSnapToGrid(on); }
void setPenDrawLines(bool on) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetDrawLines(on); }
void setPenDashStyle(int style) { if(PenToolbar* toolbar = penToolbar()) toolbar->setDashStyle(style); }
void setPenTiltNib(bool on) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetTiltNib(on); }
void setPenNibAngle(double degrees) { if(PenToolbar* toolbar = penToolbar()) toolbar->hostSetNibAngle(degrees); }

// --- commands

// the options rows' toggles: plain buttons in MainWindow, named here as the host calls them
static Button* findToggle(const char* name)
{
  MainWindow* win = ScribbleApp::win;
  if(!win || strncmp(name, "toggle:", 7) != 0)
    return NULL;
  const char* toggle = name + 7;
  struct NamedToggle { const char* name; Button* button; };
  const NamedToggle toggles[] = {
    {"eraseStroke", win->eraseStrokeToggle}, {"eraseRuled", win->eraseRuledToggle},
    {"eraseSwitchBack", win->eraseSwitchBackToggle}, {"selectTouching", win->selectTouchingToggle},
    {"selectSwitchBack", win->selectSwitchBackToggle}, {"insSpaceSkipLines", win->insSpaceSkipLinesToggle},
    {"insSpaceSwitchBack", win->insSpaceSwitchBackToggle}, {"shapeHeadStart", win->shapeHeadStartToggle},
    {"shapeHeadEnd", win->shapeHeadEndToggle}, {"shapeRounded", win->shapeRoundedToggle} };
  for(const NamedToggle& entry : toggles) {
    if(strcmp(entry.name, toggle) == 0)
      return entry.button;
  }
  return NULL;
}

static Action* findAction(const char* name)
{
  return ScribbleApp::win ? ScribbleApp::win->findAction(name) : NULL;
}

bool triggerAction(const char* name)
{
  if(Action* action = findAction(name)) {
    if(!action->enabled() || !action->onTriggered)
      return false;
    action->onTriggered();
    return true;
  }
  if(Button* toggle = findToggle(name)) {
    if(!toggle->isEnabled() || !toggle->onClicked)
      return false;
    toggle->onClicked();
    return true;
  }
  return false;
}

int actionState(const char* name)
{
  if(Action* action = findAction(name)) {
    bool once = false;
    for(Button* button : action->buttons)
      once = once || button->node->hasClass("once");
    return ACTION_EXISTS | (action->enabled() ? ACTION_ENABLED : 0) | (action->checked() ? ACTION_CHECKED : 0)
        | (once ? ACTION_ONCE : 0);
  }
  if(Button* toggle = findToggle(name))
    return ACTION_EXISTS | (toggle->isEnabled() ? ACTION_ENABLED : 0) | (toggle->isChecked() ? ACTION_CHECKED : 0);
  return 0;
}

static int copyOut(const std::string& text, char* out, int maxLen)
{
  if(maxLen <= 0)
    return 0;
  int len = std::min(int(text.size()), maxLen - 1);
  memcpy(out, text.data(), len);
  out[len] = '\0';
  return len;
}

int actionTitle(const char* name, char* out, int maxLen)
{
  Action* action = findAction(name);
  return action ? copyOut(action->title, out, maxLen) : 0;
}

int actionTooltip(const char* name, char* out, int maxLen)
{
  Action* action = findAction(name);
  if(!action)
    return 0;
  return copyOut(action->tooltip.empty() ? action->title : action->tooltip, out, maxLen);
}

int shortcutCount()
{
  return ScribbleApp::win ? int(ScribbleApp::win->shortcuts.size()) : 0;
}

bool shortcutAt(int idx, char* keyOut, int keyMaxLen, char* actionOut, int actionMaxLen)
{
  MainWindow* win = ScribbleApp::win;
  if(!win || idx < 0 || idx >= int(win->shortcuts.size()))
    return false;
  auto entry = win->shortcuts.begin();
  std::advance(entry, idx);
  if(!entry->second)
    return false;
  copyOut(entry->first, keyOut, keyMaxLen);
  copyOut(entry->second->name, actionOut, actionMaxLen);
  return true;
}

int actionShortcut(const char* name, char* out, int maxLen)
{
  MainWindow* win = ScribbleApp::win;
  if(!win)
    return 0;
  // the shortest key, so "Ctrl+Y" rather than a long custom one; ties go to the alphabetically first
  std::string best;
  for(const auto& entry : win->shortcuts) {
    if(entry.second && entry.second->name == name && (best.empty() || entry.first.size() < best.size()
        || (entry.first.size() == best.size() && entry.first < best)))
      best = entry.first;
  }
  return copyOut(best, out, maxLen);
}

static std::deque<std::string> notices;

void postNotice(const char* text)
{
  notices.emplace_back(text ? text : "");
}

int takeNotice(char* out, int maxLen)
{
  if(notices.empty())
    return 0;
  std::string text = notices.front();
  notices.pop_front();
  // an empty notice still has to be told from none: the host gets a single space for it
  return copyOut(text.empty() ? std::string(" ") : text, out, maxLen);
}

static std::deque<std::string> statuses;

void postStatus(const char* text)
{
  if(text && text[0])
    statuses.emplace_back(text);
}

int takeStatus(char* out, int maxLen)
{
  if(statuses.empty())
    return 0;
  std::string text = statuses.front();
  statuses.pop_front();
  return copyOut(text, out, maxLen);
}

static MessageBoxHandler messageBoxHandler = NULL;
static void* messageBoxContext = NULL;

void setMessageBoxHandler(MessageBoxHandler handler, void* context)
{
  messageBoxHandler = handler;
  messageBoxContext = context;
}

int askMessageBox(int type, const char* title, const char* message, const char* const* buttons, int buttonCount)
{
  if(!messageBoxHandler)
    return MESSAGE_NOT_SHOWN;
  return messageBoxHandler(messageBoxContext, type, title, message, buttons, buttonCount);
}

static FilePickerHandler filePickerHandler = NULL;
static void* filePickerContext = NULL;

void setFilePickerHandler(FilePickerHandler handler, void* context)
{
  filePickerHandler = handler;
  filePickerContext = context;
}

int askFilePath(bool save, const char* title, const char* suggestedName, const char* exts, char* pathOut, int maxLen)
{
  if(!filePickerHandler)
    return FILE_NOT_SHOWN;
  return filePickerHandler(filePickerContext, save, title ? title : "", suggestedName ? suggestedName : "",
      exts ? exts : "", pathOut, maxLen);
}

static ProgressHandler progressHandler = NULL;
static void* progressContext = NULL;

void setProgressHandler(ProgressHandler handler, void* context)
{
  progressHandler = handler;
  progressContext = context;
}

void showProgress(const char* title, const char* message)
{
  if(progressHandler)
    progressHandler(progressContext, title ? title : "", message ? message : "");
}

void endProgress()
{
  if(progressHandler)
    progressHandler(progressContext, NULL, NULL);
}

static PageNumberHandler pageNumberHandler = NULL;
static void* pageNumberContext = NULL;

void setPageNumberHandler(PageNumberHandler handler, void* context)
{
  pageNumberHandler = handler;
  pageNumberContext = context;
}

int askPageNumber(const char* title, const char* prompt, int pageCount)
{
  if(!pageNumberHandler)
    return PAGE_NOT_SHOWN;
  int pageNum = pageNumberHandler(pageNumberContext, title ? title : "", prompt ? prompt : "", pageCount);
  return pageNum == PAGE_NOT_SHOWN ? pageNum : std::min(std::max(pageNum, 0), pageCount);
}

static WaitHandler waitHandler = NULL;
static WaitEndHandler waitEndHandler = NULL;
static void* waitContext = NULL;

void setWaitHandler(WaitHandler handler, WaitEndHandler endHandler, void* context)
{
  waitHandler = handler;
  waitEndHandler = endHandler;
  waitContext = context;
}

int waitForCore(const char* title, const char* message, const char* cancelLabel)
{
  if(!waitHandler)
    return WAIT_NOT_SHOWN;
  return waitHandler(waitContext, title ? title : "", message ? message : "", cancelLabel ? cancelLabel : "");
}

void endWait()
{
  if(waitEndHandler)
    waitEndHandler(waitContext);
}

void dropFile(const char* path, float x, float y)
{
#if PLATFORM_IOS
  // iOS has no window drop here: files from outside arrive through UIKit (ioshelper.m), as SDL_DROPFILE events
  (void)path; (void)x; (void)y;
#else
  if(ScribbleApp::app && path && path[0])
    ScribbleApp::app->dropFile(path, Point(x, y));
#endif
}

void appSuspending()
{
  // what the ugui app does on SDL_APP_WILLENTERBACKGROUND: every modified document saved (an untitled one to a
  //  recovery file), the config and open tabs written - iOS may kill a backgrounded app without warning
  if(ScribbleApp* app = ScribbleApp::app)
    app->appSuspending();
}

void setSuspended(bool suspended)
{
  Application::isSuspended = suspended;
}

void runStartupPrompts()
{
  if(ScribbleApp* app = ScribbleApp::app)
    app->hostStartupPrompts();
}

void windowActivated(bool active)
{
  if(ScribbleApp::app && Application::gui && ScribbleApp::win)
    ScribbleApp::app->hostWindowActivated(active);
}

bool requestQuit()
{
  ScribbleApp* app = ScribbleApp::app;
  return !app || app->hostRequestQuit();
}

// FNV-1a over everything the host reads back
static void mix(unsigned long long& hash, unsigned long long value)
{
  for(int i = 0; i < 8; ++i) {
    hash ^= (value >> (i*8)) & 0xFF;
    hash *= 1099511628211ULL;
  }
}

static std::string activeTimeRange();

unsigned long long uiStateHash()
{
  unsigned long long hash = 14695981039346656037ULL;
  ScribbleApp* app = ScribbleApp::app;
  MainWindow* win = ScribbleApp::win;
  if(!app || !win)
    return hash;
  for(Action* action : win->actionList)
    mix(hash, (action->enabled() ? 1 : 0) | (action->checked() ? 2 : 0) | (action->title.size() << 2));
  for(const char* toggle : {"toggle:eraseStroke", "toggle:eraseRuled", "toggle:eraseSwitchBack",
      "toggle:selectTouching", "toggle:selectSwitchBack", "toggle:insSpaceSkipLines", "toggle:insSpaceSwitchBack",
      "toggle:shapeHeadStart", "toggle:shapeHeadEnd", "toggle:shapeRounded"})
    mix(hash, actionState(toggle));
  mix(hash, app->tabs.size());
  mix(hash, app->activeTabIndex());
  for(const EditorTab& tab : app->tabs.tabs)
    mix(hash, std::hash<std::string>()(tab.path));
  mix(hash, penColor());
  mix(hash, penWidthSelected());
  // not the quick settings' pen (penState): with relative widths its previews follow the current page's
  //  line spacing, so a scroller drag changed it page by page - SumiCanvas::refreshPen() compares it on its
  //  own and emits penChanged
  // not the current page: pageStateHash() (scrolling through pages changed it on every step)
  mix(hash, pageCount());
  // not the zoom: it changes on every step of a pinch, and re-reading the whole UI for each cost more than the
  //  pinch itself (SumiCanvas emits zoomChanged for the navigation bar instead; docs/agent/qt-spike.md,
  //  "Pan and zoom performance")
  // the navigation bar's time range setting; its text is the current page's (pageStateHash)
  mix(hash, ScribbleApp::cfg->Int("displayTimeRange"));
  // the first tilted pen sample turns this on mid-stroke: the pen options then offer Tilt the chisel
  mix(hash, ScribbleApp::cfg->Bool("penReportsTilt"));
  // whether the selection bar shows, not where: it follows a pan or pinch, which must not re-read the whole UI
  //  each step - SumiCanvas reads its place every poll while it is up (selectionPopupPosChanged)
  {
    float popupX, popupY;
    bool pasteOnly = false;
    bool popupOpen = selectionPopup(&popupX, &popupY, &pasteOnly);
    mix(hash, popupOpen);
    mix(hash, popupOpen && pasteOnly);
  }
  ScribbleArea* area = activeArea();
  mix(hash, area && area->hasSelection());
  // the Paper Patch panel: the region's place (it follows panning, zooming and resizing) and its params
  RegionState region;
  if(selectedRegion(&region)) {
    for(float value : region.rect)
      mix(hash, std::hash<float>()(value));
    for(float value : region.view)
      mix(hash, std::hash<float>()(value));
    mix(hash, region.kind | (region.opaque << 4) | (region.outline << 5) | (region.angled << 6) | (region.sliding << 7)
        | (region.keptMarks << 8));
    mix(hash, std::hash<float>()(region.spacing));
    // uneven lines: the marks move with every drag step, and the dot strip shows them
    Point top, bottom;
    std::vector<Dim> marks;
    if(ScribbleApp::win->selRegionMarks(top, bottom, &marks, NULL)) {
      mix(hash, marks.size());
      for(Dim mark : marks)
        mix(hash, std::hash<double>()(double(mark)));
    }
  }
  else
    mix(hash, 0x5e1ec7ed);
  mix(hash, notices.size());
  mix(hash, statuses.size());
  mix(hash, whiteboardState());
  mix(hash, editorTabBar());
  mix(hash, cropSession.kind | (cropSession.revision << 2));
  mix(hash, dialogKind | (dialogRevision << 4));
  mix(hash, linkSession ? linkRevision : 0);
  mix(hash, scanSession ? scanRevision : 0);
  mix(hash, cameraSession ? cameraRevision : 0);
  // what the sidebar lists.  Not the outline entries: outline(false) lists the pages loaded so far, so every
  //  page a scroller drag loaded changed the hash and re-read the whole UI (14 times in one drag through
  //  Chemie).  An entry edited changes its page's revision below; one found by loading a page shows at the
  //  next re-read, at the latest once the page settles (SumiCanvas's page settle timer).  The layer table:
  if(ScribbleDoc* doc = activeDoc()) {
    mix(hash, std::hash<std::string>()(doc->layers().serialize()));
    mix(hash, doc->currentLayer());
    // the Pages view: the page order and every page's revision, so a thumbnail follows a stroke
    for(const Page* page : doc->document->pages) {
      mix(hash, page->uid);
      mix(hash, page->revision);
    }
  }
  mix(hash, lightTheme());
  mix(hash, pendingTagCount());
  // the split: layout, which half is active, what each shows, the second pane's placeholder
  mix(hash, splitLayout() | (activePane() << 4) | (splitPlaceholderShown() << 8));
  mix(hash, (unsigned long long)(paneTab(0) + 1) | ((unsigned long long)(paneTab(1) + 1) << 32));
  // the document windows: which are open and what each shows
  for(int slot = 0; slot < ScribbleApp::MAX_WINDOW_AREAS; ++slot)
    mix(hash, (unsigned long long)(windowTab(slot) + 2));
  return hash;
}

// The current page and what the navigation bar shows for it (the page's time range): apart from
//  uiStateHash, since dragging the scroller or a fast pan crosses a page every frame, and re-reading the whole
//  UI for each cost more than the frame (docs/agent/qt-spike.md, "Pan and zoom performance")
unsigned long long pageStateHash()
{
  unsigned long long hash = 14695981039346656037ULL;
  mix(hash, currentPage());
  mix(hash, std::hash<std::string>()(activeTimeRange()));
  return hash;
}

// --- tabs

int tabCount()
{
  return ScribbleApp::app ? ScribbleApp::app->tabs.size() : 0;
}

int activeTab()
{
  return ScribbleApp::app ? ScribbleApp::app->activeTabIndex() : -1;
}

int tabTitle(int idx, char* out, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || idx < 0 || idx >= app->tabs.size())
    return 0;
  return copyOut(FSPath(app->tabs[idx].path).baseName(), out, maxLen);
}

int tabPath(int idx, char* out, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || idx < 0 || idx >= app->tabs.size())
    return 0;
  return copyOut(app->tabs[idx].path, out, maxLen);
}

bool switchToTab(int idx)
{
  ScribbleApp* app = ScribbleApp::app;
  return app && idx >= 0 && idx < app->tabs.size() && app->switchToTab(idx);
}

bool closeTab(int idx)
{
  ScribbleApp* app = ScribbleApp::app;
  return app && idx >= 0 && idx < app->tabs.size() && app->closeTab(idx);
}

void saveShownDocuments()
{
  // without this the home screen left the document modified: a crash or kill there lost it, and renaming or
  //  deleting it from the library left it open (closeDocs() spares modified documents) to be saved back
  //  under its old name later
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return;
  for(ScribbleDoc* doc : app->scribbleDocs) {
    if(doc->fileName()[0] && doc->isModified())
      doc->saveDocument();
  }
}

bool moveTab(int from, int to)
{
  ScribbleApp* app = ScribbleApp::app;
  const int count = app ? app->tabs.size() : 0;
  if(from < 0 || from >= count || to < 0 || to >= count || from == to)
    return false;
  app->moveTab(from, to);
  return true;
}

bool renameTab(int idx, const char* name)
{
  ScribbleApp* app = ScribbleApp::app;
  return app && app->renameTabToName(idx, name);
}

// --- split view

int splitLayout()
{
  MainWindow* win = ScribbleApp::win;
  return win && win->splitState > 0 && Application::hostPaneArea(1) ? win->splitState : 0;
}

int activePane()
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return 0;
  const int slot = app->windowSlotOf(app->activeArea());
  if(slot >= 0)
    return 2 + slot;
  return splitLayout() > 0 && app->activeArea() == app->scribbleAreas[1] ? 1 : 0;
}

// --- document windows

static_assert(MAX_WINDOWS == ScribbleApp::MAX_WINDOW_AREAS, "one host window per core window area");
static_assert(2 + MAX_WINDOWS == Application::HOST_MAX_PANES, "the split's two panes, then the windows'");

int openWindow(int tabIdx)
{
  ScribbleApp* app = ScribbleApp::app;
  return app ? app->openWindowArea(tabIdx) : -1;
}

void closeWindow(int slot)
{
  if(ScribbleApp* app = ScribbleApp::app)
    app->closeWindowArea(slot);
}

int windowTab(int slot)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || slot < 0 || slot >= ScribbleApp::MAX_WINDOW_AREAS || !app->windowOpen[slot])
    return -2;
  return paneTab(2 + slot);
}

void activatePane(int pane)
{
  ScribbleApp* app = ScribbleApp::app;
  ScribbleArea* area = Application::hostPaneArea(pane);
  if(app && area && area != app->activeArea())
    app->setActiveArea(area);
}

int paneTab(int pane)
{
  ScribbleApp* app = ScribbleApp::app;
  ScribbleArea* area = Application::hostPaneArea(pane);
  return app && area ? app->tabs.findDoc(area->scribbleDoc) : -1;
}

bool splitPlaceholderShown()
{
  MainWindow* win = ScribbleApp::win;
  return splitLayout() > 0 && win->splitPlaceholder && win->splitPlaceholder->isVisible();
}

void dismissSplitPlaceholder()
{
  MainWindow* win = ScribbleApp::win;
  if(win && win->splitPlaceholder)
    win->splitPlaceholder->setVisible(false);
}

bool closePane(int pane)
{
  ScribbleApp* app = ScribbleApp::app;
  return app && splitLayout() > 0 && (pane == 0 || pane == 1) && app->closePane(pane);
}

int tabDropEdge(float width, float height, float x, float y)
{
  return int(nearestDropEdge(0, 0, width, height, x, y));
}

bool dropTab(int tabIdx, int pane, int edge)
{
  ScribbleApp* app = ScribbleApp::app;
  ScribbleArea* target = Application::hostPaneArea(pane);
  if(!app || !target || tabIdx < 0 || tabIdx >= app->tabs.size())
    return false;
  // ugui's drop runs deferred because a save prompt may run; the host's message boxes wait in a nested loop
  return app->dropTabOnArea(tabIdx, target, splitLayout() > 0 ? -1 : edge);
}

// --- page position

int currentPage()
{
  ScribbleArea* area = activeArea();
  return area ? area->getCurrPageNum() + 1 : 0;
}

int pageCount()
{
  ScribbleArea* area = activeArea();
  return area && area->scribbleDoc ? area->scribbleDoc->document->numPages() : 0;
}

// --- navigation bar

void goToLastPage()
{
  // as the ugui status bar's button: SLOT(doCommand(ID_LASTPAGE)) -> ScribbleDoc -> ScribbleArea::jumpToPage
  if(ScribbleApp::app && activeDoc())
    ScribbleApp::app->doCommand(ID_LASTPAGE);
}

float zoomLevel()
{
  ScribbleArea* area = activeArea();
  return area ? float(area->getZoom()) : 1;
}

static unsigned long long hapticTickCount = 0;

void hapticTick() { ++hapticTickCount; }

unsigned long long hapticTicks() { return hapticTickCount; }

// --- the shape bar

bool shapeProgress(ShapeProgressState* out)
{
  ScribbleArea* area = activeArea();
  const Element* shape = area ? area->shapeBeingPlaced() : NULL;
  const ShapeDef* def = shape ? shapeDef(shape->shapeParams().id) : NULL;
  if(!def)
    return false;
  const ShapeParams& params = shape->shapeParams();
  out->shapeId = params.id;
  out->pointCount = int(params.points.size());
  out->closed = params.flags & SHAPEFLAG_CLOSED;
  out->headStart = params.flags & SHAPEFLAG_HEADSTART;
  out->headEnd = params.flags & SHAPEFLAG_HEADEND;
  out->rounded = params.flags & SHAPEFLAG_ROUNDED;
  out->allowsHeads = def->allowsHeads;
  out->allowsRounding = def->allowsRounding;
  out->hasTightness = params.id == SHAPE_CURVE;
  out->tightness = float(params.tightness);
  return true;
}

// one shape bar edit: the shape's options, and for heads and rounding the options row's toggles too (they
//  arm the next shape, MainWindow::setShapeOptions), so the two never disagree
static void editShapeProgress(int flags, int mask, float tightness)
{
  ScribbleArea* area = activeArea();
  ScribbleDoc* doc = activeDoc();
  if(!area || !doc || !area->shapeBeingPlaced())
    return;
  const int modeMask = mask & (SHAPEFLAG_HEADSTART | SHAPEFLAG_HEADEND | SHAPEFLAG_ROUNDED);
  if(modeMask && ScribbleApp::app) {
    int& modeFlags = ScribbleApp::app->scribbleMode->shapeFlags;
    modeFlags = (modeFlags & ~modeMask) | (flags & modeMask);
    if(ScribbleApp::win)
      ScribbleApp::win->updateMode();
  }
  area->editShapeInProgress(flags, mask, tightness, ScribbleApp::cfg->Float("shapeCornerRadius"));
  doc->uiChanged(UIState::Command);
  doc->doRefresh();
}

void setShapeProgressHead(bool start, bool on)
{
  const int flag = start ? SHAPEFLAG_HEADSTART : SHAPEFLAG_HEADEND;
  editShapeProgress(on ? flag : 0, flag, -1);
}

void setShapeProgressRounded(bool on) { editShapeProgress(on ? SHAPEFLAG_ROUNDED : 0, SHAPEFLAG_ROUNDED, -1); }

void setShapeProgressClosed(bool on) { editShapeProgress(on ? SHAPEFLAG_CLOSED : 0, SHAPEFLAG_CLOSED, -1); }

void setShapeProgressTightness(float tightness) { editShapeProgress(0, 0, std::max(0.0f, tightness)); }

void finishShapeProgress()
{
  ScribbleArea* area = activeArea();
  ScribbleDoc* doc = activeDoc();
  if(!area || !doc || !area->shapeBeingPlaced())
    return;
  area->finishShapeInProgress();  // what tapping the last point does
  doc->uiChanged(UIState::Command);
  doc->doRefresh();
}

void cancelShapeProgress()
{
  ScribbleArea* area = activeArea();
  ScribbleDoc* doc = activeDoc();
  if(!area || !doc || !area->shapeBeingPlaced())
    return;
  area->discardShapeInProgress();
  doc->uiChanged(UIState::Command);
  doc->doRefresh();
}

bool fitHint()
{
  ScribbleArea* area = activeArea();
  return area && area->fitHintShown;
}

void zoomFitWidth()
{
  if(ScribbleArea* area = activeArea())
    area->zoomFitWidth();
}

float minZoom() { return ScribbleApp::cfg ? ScribbleApp::cfg->Float("MIN_ZOOM") : 0.1f; }
float maxZoom() { return ScribbleApp::cfg ? ScribbleApp::cfg->Float("MAX_ZOOM") : 10.0f; }

void setZoom(float zoom, bool snap)
{
  ScribbleArea* area = activeArea();
  if(!area || !(zoom > 0))
    return;
  area->updateFitHint(false);
  area->zoomCenter(std::min(std::max(zoom, minZoom()), maxZoom()), snap);
}

void dragZoom(float zoom)
{
  ScribbleArea* area = activeArea();
  if(!area || !(zoom > 0))
    return;
  area->zoomCenter(std::min(std::max(zoom, minZoom()), maxZoom()), false);
  area->updateFitHint(true);
}

static std::string activeTimeRange()
{
  ScribbleArea* area = activeArea();
  if(!area || !area->scribbleDoc || !ScribbleApp::cfg || ScribbleApp::cfg->Int("displayTimeRange") <= 0)
    return std::string();
  UIState state;
  area->updateUIState(&state);
  return MainWindow::timeRangeText(&state);
}

int timeRangeText(char* out, int maxLen)
{
  return copyOut(activeTimeRange(), out, maxLen);
}

void toggleTimeRange(bool detailed)
{
  if(ScribbleApp::win)
    ScribbleApp::win->toggleTimeRange(detailed);
}

// --- selection popup

bool selectionPopup(float* x, float* y, bool* pasteOnly)
{
  ScribbleApp* app = ScribbleApp::app;
  SvgGui* gui = Application::gui;
  ScribbleArea* area = activeArea();
  if(!app || !gui || !area)
    return false;
  // A selection's bar is derived, never opened or closed: up whenever the selection exists and nothing is
  //  manipulating it (docs/agent/qt-spike.md, "Selection popup").  Clearing the selection, by any path, is
  //  what hides it
  Point pos;
  bool selected = false;
  bool shown = area->hostSelBarPlace(&pos, &selected);
  if(selected) {
    app->hostSelPopupOpen = false;  // a tap-paste popup does not come back after the selection
    if(!shown || !ScribbleApp::cfg->Bool("popupToolbar"))
      return false;
    *pasteOnly = false;
  }
  else {
    // the popups with no selection (tap-paste): opened by showSelToolbar, closed by a press on the canvas
    if(!app->hostSelPopupOpen || !app->hostSelPopupPasteOnly) {
      app->hostSelPopupOpen = false;
      return false;
    }
    pos = app->hostSelPopupPos;
    *pasteOnly = true;
  }
  // UI units to the canvas's logical pixels: the inverse of hostPointer's scaling
  *x = float(pos.x/gui->inputScale);
  *y = float(pos.y/gui->inputScale);
  return true;
}

void closeSelectionPopup()
{
  if(ScribbleApp::app)
    ScribbleApp::app->hostSelPopupOpen = false;
}

bool selectionState(SelectionState* out)
{
  ScribbleApp* app = ScribbleApp::app;
  ScribbleArea* area = activeArea();
  if(!app || !area || !app->penToolbar)
    return false;
  const Selection* sel = area->selection();
  out->hasInk = sel && !sel->strokes.empty();
  out->pasteIntoArea = area->emptyAreaMarked() && app->clipboard && app->clipboard->count() > 0;
  out->inkStyle = out->hasInk && app->penToolbar->mode == PenToolbar::SELECTION_MODE;
  out->image = area->selectedImage() != NULL;
  out->smartScaleOn = area->smartScaleOn();
  out->layerCount = area->scribbleDoc ? int(area->scribbleDoc->layers().size()) : 0;
  out->layerId = -1;
  if(sel) {
    bool first = true;
    for(Element* element : sel->strokes) {
      if(first)
        out->layerId = element->layer();
      else if(element->layer() != out->layerId) {
        out->layerId = -1;
        break;
      }
      first = false;
    }
  }
  out->color = app->penToolbar->pen.color.argb();
  out->dashStyle = app->penToolbar->dashStyle;
  return true;
}

void setSelectionColor(unsigned int argb)
{
  ScribbleApp* app = ScribbleApp::app;
  if(app && app->penToolbar && app->penToolbar->mode == PenToolbar::SELECTION_MODE)
    app->penToolbar->hostSetColor(Color::fromArgb(argb));
}

void setSelectionDashStyle(int style)
{
  ScribbleApp* app = ScribbleApp::app;
  if(app && app->penToolbar && app->penToolbar->mode == PenToolbar::SELECTION_MODE)
    app->penToolbar->setDashStyle(style);
}

void setSelectionWidthText(const char* text)
{
  ScribbleApp* app = ScribbleApp::app;
  if(app && app->penToolbar && app->penToolbar->mode == PenToolbar::SELECTION_MODE)
    app->penToolbar->hostSetWidthText(text, -1);
}

void stepSelectionWidth(int steps)
{
  ScribbleApp* app = ScribbleApp::app;
  if(app && app->penToolbar && app->penToolbar->mode == PenToolbar::SELECTION_MODE)
    app->penToolbar->hostStepWidth(steps, -1);
}

bool moveSelectionToLayer(int layerId)
{
  ScribbleDoc* doc = activeDoc();
  return doc && doc->moveSelToLayer(layerId) > 0;
}

// --- Paper Patch panel: the ugui panel's controls, through the same MainWindow functions

bool selectedRegion(RegionState* stateOut)
{
  ScribbleArea* area = activeArea();
  SvgGui* gui = Application::gui;
  Element* region = area ? area->selectedRegion() : NULL;
  if(!region || !gui || !ScribbleApp::win)
    return false;
  // window (UI unit) coordinates to the canvas's logical pixels, as selectionPopup
  auto toCanvas = [gui](const Rect& rect, float* out) {
    out[0] = float(rect.left/gui->inputScale);
    out[1] = float(rect.top/gui->inputScale);
    out[2] = float(rect.right/gui->inputScale);
    out[3] = float(rect.bottom/gui->inputScale);
  };
  toCanvas(area->selRegionGlobalRect(), stateOut->rect);
  toCanvas(area->globalViewRect(), stateOut->view);
  const RulingRegionParams& params = region->regionParams();
  stateOut->kind = MainWindow::regionKindOf(params);
  stateOut->spacing = float(params.yRuling);
  stateOut->sliderPos = float(MainWindow::regionSliderPos(params.yRuling, params.staff));
  stateOut->opaque = params.opaque;
  stateOut->outline = params.outline;
  stateOut->angled = params.angle != 0;
  stateOut->sliding = ScribbleApp::win->selRegionSliding();
  stateOut->keptMarks = !params.inactiveMarks.empty();
  return true;
}

int regionKindTitle(int kind, char* out, int maxLen)
{
  if(kind < 0 || kind >= REGION_KIND_COUNT)
    return 0;
  return copyOut(MainWindow::regionKindName(kind), out, maxLen);
}

void setRegionKind(int kind)
{
  if(ScribbleApp::win && kind >= 0 && kind < REGION_KIND_COUNT)
    ScribbleApp::win->setSelRegionKind(kind);
}

void historyRange(int* back, int* fwd)
{
  int stepsBack = 0, stepsForward = 0;
  if(ScribbleApp::win && ScribbleApp::app && activeDoc())
    ScribbleApp::win->historyRange(stepsBack, stepsForward);
  *back = stepsBack;
  *fwd = stepsForward;
}

int historyStep(int delta)
{
  return ScribbleApp::win && activeDoc() ? ScribbleApp::win->historyStep(delta) : delta;
}

int recentSelectStep(int delta)
{
  return ScribbleApp::win && activeArea() ? ScribbleApp::win->recentSelectStep(delta) : delta;
}

float slideRegionSpacing(float sliderPos)
{
  return ScribbleApp::win ? float(ScribbleApp::win->slideSelRegionSpacing(sliderPos)) : NAN;
}

void endRegionSlide()
{
  if(ScribbleApp::win)
    ScribbleApp::win->endSelRegionSlide();
}

void toggleRegionOpaque()
{
  if(ScribbleApp::win)
    ScribbleApp::win->editSelRegion([](RulingRegionParams& params){ params.opaque = !params.opaque; });
}

void toggleRegionOutline()
{
  if(ScribbleApp::win)
    ScribbleApp::win->editSelRegion([](RulingRegionParams& params){ params.outline = !params.outline; });
}

void levelRegion()
{
  if(ScribbleApp::win)
    ScribbleApp::win->editSelRegion([](RulingRegionParams& params){ params.angle = 0; });
}

int regionLineMarks(float* edgeOut, float* marksOut, int maxMarks, float* linesOut, int maxLines, int* lineCountOut)
{
  ScribbleArea* area = activeArea();
  SvgGui* gui = Application::gui;
  Point top, bottom;
  std::vector<Dim> marks, lines;
  if(!area || !gui || !ScribbleApp::win || !ScribbleApp::win->selRegionMarks(top, bottom, &marks, &lines))
    return -1;
  Point topGlobal = area->pageToGlobal(top), bottomGlobal = area->pageToGlobal(bottom);
  edgeOut[0] = float(topGlobal.x/gui->inputScale);
  edgeOut[1] = float(topGlobal.y/gui->inputScale);
  edgeOut[2] = float(bottomGlobal.x/gui->inputScale);
  edgeOut[3] = float(bottomGlobal.y/gui->inputScale);
  for(int ii = 0; ii < std::min(maxMarks, int(marks.size())); ++ii)
    marksOut[ii] = float(marks[ii]);
  for(int ii = 0; ii < std::min(maxLines, int(lines.size())); ++ii)
    linesOut[ii] = float(lines[ii]);
  *lineCountOut = int(lines.size());
  return int(marks.size());
}

void previewRegionLineMarks(const float* fractions, int count)
{
  if(ScribbleApp::win)
    ScribbleApp::win->previewSelRegionMarks(std::vector<Dim>(fractions, fractions + std::max(0, count)));
}

void endRegionLineMarks()
{
  if(ScribbleApp::win)
    ScribbleApp::win->endSelRegionMarks();
}

void setRegionLineMarks(const float* fractions, int count)
{
  if(ScribbleApp::win)
    ScribbleApp::win->setSelRegionMarks(std::vector<Dim>(fractions, fractions + std::max(0, count)));
}

void setRegionUneven(bool on)
{
  if(ScribbleApp::win)
    ScribbleApp::win->setSelRegionUneven(on);
}

int detectRegionLines()
{
  if(!ScribbleApp::win || !ScribbleApp::app)
    return 0;
  std::string report;
  int found = ScribbleApp::win->detectSelRegionLines(&report);
  PLATFORM_LOG("Detect lines: %s\n", report.c_str());
  postStatus(found > 0 ? fstring(_("Found %d lines"), found).c_str() : _("No lines found behind the patch"));
  return found;
}

void deleteRegion()
{
  ScribbleArea* area = activeArea();
  if(area && area->selectedRegion() && activeDoc())
    activeDoc()->doCommand(ID_DELSEL);
}

bool lightTheme()
{
  return ScribbleApp::cfg && ScribbleApp::isLightTheme();
}

void assumePenDevice()
{
  ScribbleConfig* cfg = ScribbleApp::cfg;
  if(!cfg || !ScribbleApp::app || cfg->Int("penType") > 0)
    return;
  // as ScribbleInput does when it first sees a pen (scribbleinput.cpp): one finger and the mouse scroll
  cfg->set("penType", int(ScribbleInput::DETECTED_PEN));
  cfg->set("singleTouchMode", int(INPUTMODE_PAN));
  cfg->set("mouseMode", int(INPUTMODE_PAN));
  ScribbleApp::app->reloadConfig();
}

int eraserWidthCount() { return MainWindow::eraserWidthCount(); }
float eraserWidthRadius(int idx) { return float(MainWindow::eraserRadius(idx)); }
int eraserWidth() { return ScribbleApp::cfg ? ScribbleApp::cfg->Int("eraserWidth") : 1; }

void setEraserWidth(int idx)
{
  if(ScribbleApp::win)
    ScribbleApp::win->setEraserWidth(idx);  // the radius and config eraserWidth, as the ugui row's buttons
}

void setSystemLightTheme(bool light)
{
  if(ScribbleApp::systemLightTheme == light)
    return;
  ScribbleApp::systemLightTheme = light;
  // the canvas fill (ScribbleArea::BACKGROUND_COLOR) is set in reloadConfig; only when it follows the system
  if(ScribbleApp::app && ScribbleApp::cfg && ScribbleApp::cfg->Int("uiTheme") == 0)
    ScribbleApp::app->reloadConfig();
}

void setCanvasBackground(unsigned int darkRgb, unsigned int lightRgb)
{
  const Color dark = Color::fromRgb(darkRgb), light = Color::fromRgb(lightRgb);
  if(ScribbleArea::BACKGROUND_COLOR_DARK == dark && ScribbleArea::BACKGROUND_COLOR_LIGHT == light)
    return;
  ScribbleArea::BACKGROUND_COLOR_DARK = dark;
  ScribbleArea::BACKGROUND_COLOR_LIGHT = light;
  // loadConfig() picks the theme's one, as at start, and every view (canvas layers included) redraws
  if(ScribbleApp::app && ScribbleApp::cfg)
    ScribbleApp::app->reloadConfig();
}

void setCollapseButtonColors(unsigned int containerRgb, unsigned int iconRgb)
{
  const Color container = Color::fromRgb(containerRgb), icon = Color::fromRgb(iconRgb);
  if(ScribbleArea::COLLAPSE_BUTTON_COLOR == container && ScribbleArea::COLLAPSE_BUTTON_ICON_COLOR == icon)
    return;
  ScribbleArea::COLLAPSE_BUTTON_COLOR = container;
  ScribbleArea::COLLAPSE_BUTTON_ICON_COLOR = icon;
  if(ScribbleApp::app && ScribbleApp::cfg && ScribbleApp::cfg->Int("collapsePageCue") == ScribbleArea::CUE_BUTTON)
    ScribbleApp::app->reloadConfig();
}

bool editorTabBar()
{
  return ScribbleApp::app && ScribbleApp::app->topBarMode() == 2;
}

int configInt(const char* name, int fallback)
{
  return ScribbleApp::cfg ? ScribbleApp::cfg->Int(name, fallback) : fallback;
}

void setConfigInt(const char* name, int value)
{
  if(ScribbleApp::cfg)
    ScribbleApp::cfg->set(name, value);
}

// --- Settings ---

const char* prefInfoXml() { return prefInfoXML; }
const char* platformName() { return PLATFORM_NAME; }
const char* platformType() { return PLATFORM_TYPE; }

float configFloat(const char* name, float fallback)
{
  return ScribbleApp::cfg ? ScribbleApp::cfg->Float(name, fallback) : fallback;
}

int configString(const char* name, char* out, int maxLen)
{
  const char* value = ScribbleApp::cfg ? ScribbleApp::cfg->String(name, "") : "";
  return copyOut(value ? value : "", out, maxLen);
}

float configDefault(const char* name)
{
  static ScribbleConfig* defaults = NULL;
  if(!defaults)
    defaults = new ScribbleConfig();  // the constructor runs init()
  if(defaults->isInt(name))
    return float(defaults->Int(name));
  if(defaults->isFloat(name))
    return defaults->Float(name);
  return NAN;
}

// ScribbleConfig keys on the name pointer it was first given, so a write goes through the stored key
//  (isInt() and the others return it) and never makes a new entry pointing at the host's temporary string
static std::string prefsLibraryPath;  // libraryPath before the write, for hostPrefsChanged
static void applyPrefs()
{
  if(ScribbleApp::app)
    ScribbleApp::app->hostPrefsChanged(prefsLibraryPath);
}

bool setPrefInt(const char* name, int value)
{
  const char* key = ScribbleApp::cfg ? ScribbleApp::cfg->isInt(name) : NULL;
  if(!key)
    return false;
  prefsLibraryPath = ScribbleApp::cfg->String("libraryPath", "");
  ScribbleApp::cfg->set(key, value);
  applyPrefs();
  return true;
}

bool setPrefFloat(const char* name, float value)
{
  const char* key = ScribbleApp::cfg ? ScribbleApp::cfg->isFloat(name) : NULL;
  if(!key)
    return false;
  prefsLibraryPath = ScribbleApp::cfg->String("libraryPath", "");
  ScribbleApp::cfg->set(key, value);
  applyPrefs();
  return true;
}

bool setPrefString(const char* name, const char* value)
{
  const char* key = ScribbleApp::cfg ? ScribbleApp::cfg->isString(name) : NULL;
  if(!key)
    return false;
  prefsLibraryPath = ScribbleApp::cfg->String("libraryPath", "");
  ScribbleApp::cfg->set(key, value);
  applyPrefs();
  return true;
}

// the highlighter opacity while its slider is dragged: only the drawing value and a repaint of the shown
//  documents - no config write, no reloadConfig (which reloads every shown document's config, lays its pages
//  out again, rebuilds the layer table and writes the config file: far too much for every step of a drag on
//  an iPad).  The release commits through setPrefInt as before.
void previewHighlighterOpacity(int percent)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return;
  const float opacity = std::min(std::max(percent, 10), 100)/100.0f;
  if(opacity == Element::HIGHLIGHTER_OPACITY)
    return;
  Element::HIGHLIGHTER_OPACITY = opacity;
  for(ScribbleDoc* doc : app->scribbleDocs)
    doc->repaintAll();
}

int pageSizePresetCount() { return int(ScribbleApp::pageSizePresets().size()); }

int pageSizePresetTitle(int idx, char* out, int maxLen)
{
  auto presets = ScribbleApp::pageSizePresets();
  return idx >= 0 && idx < int(presets.size()) ? copyOut(presets[idx].title, out, maxLen) : 0;
}

int pageSizePresetWidth(int idx)
{
  auto presets = ScribbleApp::pageSizePresets();
  return idx >= 0 && idx < int(presets.size()) ? presets[idx].width : 0;
}

int pageSizePresetHeight(int idx)
{
  auto presets = ScribbleApp::pageSizePresets();
  return idx >= 0 && idx < int(presets.size()) ? presets[idx].height : 0;
}

void resetPrefs()
{
  if(!ScribbleApp::cfg)
    return;
  prefsLibraryPath = ScribbleApp::cfg->String("libraryPath", "");
  ScribbleApp::cfg->init();
  // the library stays where it is: init() empties libraryPath, which is not a request to move it
  ScribbleApp::cfg->set("libraryPath", prefsLibraryPath.c_str());
  applyPrefs();
}

void clearDocPrefs()
{
  if(ScribbleApp::app && activeDoc())
    ScribbleApp::app->resetDocPrefs();
}

int buildInfo(char* out, int maxLen)
{
  // the version first, as the ugui About box has it ("Sumi 3\nBuild ID: ...")
  std::string info = ScribbleApp::versionText() + " · Build " + PPVALUE_TO_STRING(SCRIBBLE_REV_NUMBER) + ", " + __DATE__
      + (IS_DEBUG ? " (debug)" : "");
  return copyOut(info, out, maxLen);
}

int translate(const char* text, char* out, int maxLen)
{
  return copyOut(_(text), out, maxLen);
}

bool openHelp()
{
  return ScribbleApp::app && ScribbleApp::app->openHelp();
}


void preferencesOpened()
{
  if(ScribbleApp::app && ScribbleApp::app->hostConfigSaveDisabled())
    ScribbleApp::messageBox(ScribbleApp::Warning, _("Sumi"),
        _("Preferences will not be saved because some were set from command line."));
}

int recentDocuments(char* out, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return copyOut("", out, maxLen);
  std::string current = activeDoc() ? activeDoc()->fileName() : "";
  std::vector<std::string> shown;
  for(const std::string& path : app->hostRecentDocs()) {
    if(path != current && FSPath(path).exists())
      shown.push_back(path);
  }
  return copyOut(joinStr(shown, "\n"), out, maxLen);
}

bool openRecentDocument(const char* path)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || !path || !path[0])
    return false;
  app->openRecentFile(path);
  return activeDoc() && activeDoc()->fileName() == std::string(path);
}

int configValueText(const char* name, char* out, int maxLen)
{
  ScribbleConfig* cfg = ScribbleApp::cfg;
  if(!cfg)
    return -1;
  if(cfg->isInt(name))
    return copyOut(std::to_string(cfg->Int(name)), out, maxLen);
  if(cfg->isFloat(name))
    return copyOut(fstring("%g", cfg->Float(name)), out, maxLen);
  if(cfg->isString(name))
    return copyOut(cfg->String(name, ""), out, maxLen);
  return -1;
}

bool setConfigValue(const char* name, const char* value)
{
  ScribbleConfig* cfg = ScribbleApp::cfg;
  if(!cfg)
    return false;
  prefsLibraryPath = cfg->String("libraryPath", "");
  if(!cfg->setConfigValue(name, value))
    return false;
  applyPrefs();
  return true;
}

// --- home screen: the library ---

struct LibraryDoc {
  std::string path;
  std::vector<std::string> tagIds;
  long long modified;
  unsigned int cover;
};
struct LibraryTag {
  std::string id;
  std::string name;
  int depth;
  int childCount;
};
static std::vector<LibraryDoc> libraryDocs;
static std::vector<LibraryTag> libraryTags;

static FSPath libraryRootPath()
{
  // the managed library (docs/agent/document-library.md); the Qt host has no folder-browsing fallback
  return ScribbleApp::app && !ScribbleApp::app->libraryRoot.empty() ? FSPath(ScribbleApp::app->libraryRoot) : FSPath();
}

// the tag store over the library, loaded fresh for each use: TagDocList keeps its own over the same file
static TagStore loadLibraryTags()
{
  TagStore store(libraryRootPath().child(".write-tags").c_str());
  store.load();
  return store;
}

static void listTagTree(const TagStore& store, const std::vector<std::string>& ids, int depth)
{
  for(const std::string& id : ids) {
    const TagNode* node = store.tag(id);
    if(!node)
      continue;
    libraryTags.push_back({node->id, node->name, depth, int(node->childIds.size())});
    listTagTree(store, node->childIds, depth + 1);
  }
}

// one document under the library root with its tags from the cache (reread when its mtime changed):
//  TagDocList::collectDocuments' walk
struct LibraryEntry {
  FSPath path;
  time_t mtime;
  std::vector<std::string> tagIds;
  std::string pageTags;
};
static std::vector<LibraryEntry> collectLibraryEntries(TagStore& store, bool* cacheChanged)
{
  std::vector<LibraryEntry> entries;
  FSPath root = libraryRootPath();
  if(root.isEmpty() || !root.isDir())
    return entries;
  // what TagDocList lists (its fileExts): the document format plus svg and svgz
  std::string fileExts = std::string(ScribbleApp::cfg->String("docFileExt", "svgz")) + " svgz svg";
  std::vector<FSPath> stack = {root};
  while(!stack.empty()) {
    FSPath dir = stack.back();
    stack.pop_back();
    for(const std::string& file : lsDirectory(dir)) {
      if(file.empty() || file.front() == '.')
        continue;
      FSPath info = dir.child(file);
      if(info.isDir()) {
        stack.push_back(info);
        continue;
      }
      // a multi-file document's page files are not documents
      if(info.extension() == "svg" && StringRef(info.baseName()).endsWith("_page"))
        continue;
      if(!containsWord(fileExts.c_str(), info.extension().c_str()))
        continue;
      LibraryEntry entry;
      entry.path = info;
      entry.mtime = (time_t)getFileMTime(info);
      if(!store.cachedDocTags(info.c_str(), entry.mtime, &entry.tagIds, &entry.pageTags)) {
        entry.tagIds = ScribbleDoc::extractDocTags(info.c_str());
        entry.pageTags = ScribbleDoc::extractDocConfigValue(info.c_str(), "pagetags");
        store.setDocTags(info.c_str(), entry.mtime, entry.tagIds, entry.pageTags);
        if(cacheChanged)
          *cacheChanged = true;
      }
      entries.push_back(std::move(entry));
    }
  }
  return entries;
}

int libraryScan()
{
  libraryDocs.clear();
  libraryTags.clear();
  FSPath root = libraryRootPath();
  if(root.isEmpty() || !root.isDir())
    return -1;
  TagStore store = loadLibraryTags();
  bool cacheChanged = false;
  for(const LibraryEntry& entry : collectLibraryEntries(store, &cacheChanged)) {
    std::string cover = ScribbleDoc::extractDocConfigValue(entry.path.c_str(), "coverColor");
    libraryDocs.push_back({entry.path.path, entry.tagIds, (long long)entry.mtime,
        (unsigned int)strtoll(cover.c_str(), NULL, 0)});  // saved as a signed int
  }
  if(cacheChanged)
    store.save();
  listTagTree(store, store.rootTagIds(), 0);
  return int(libraryDocs.size());
}

static const LibraryDoc* libraryDoc(int idx)
{
  return idx >= 0 && idx < int(libraryDocs.size()) ? &libraryDocs[idx] : NULL;
}
static const LibraryTag* libraryTag(int idx)
{
  return idx >= 0 && idx < int(libraryTags.size()) ? &libraryTags[idx] : NULL;
}

int libraryDocPath(int idx, char* out, int maxLen)
{
  const LibraryDoc* doc = libraryDoc(idx);
  return doc ? copyOut(doc->path, out, maxLen) : 0;
}

int libraryDocTags(int idx, char* out, int maxLen)
{
  const LibraryDoc* doc = libraryDoc(idx);
  return doc ? copyOut(TagStore::formatTagList(doc->tagIds), out, maxLen) : 0;
}

long long libraryDocModified(int idx)
{
  const LibraryDoc* doc = libraryDoc(idx);
  return doc ? doc->modified : 0;
}

unsigned int libraryDocCover(int idx)
{
  const LibraryDoc* doc = libraryDoc(idx);
  return doc ? doc->cover : 0;
}

unsigned int libraryDocCoverBand(int idx)
{
  const LibraryDoc* doc = libraryDoc(idx);
  return doc && doc->cover ? Cover::bandColor(Color::fromArgb(doc->cover)).argb() : 0;
}

int libraryTagCount() { return int(libraryTags.size()); }

int libraryTagId(int idx, char* out, int maxLen)
{
  const LibraryTag* tag = libraryTag(idx);
  return tag ? copyOut(tag->id, out, maxLen) : 0;
}

int libraryTagName(int idx, char* out, int maxLen)
{
  const LibraryTag* tag = libraryTag(idx);
  return tag ? copyOut(tag->name, out, maxLen) : 0;
}

int libraryTagDepth(int idx)
{
  const LibraryTag* tag = libraryTag(idx);
  return tag ? tag->depth : 0;
}

int libraryTagChildCount(int idx)
{
  const LibraryTag* tag = libraryTag(idx);
  return tag ? tag->childCount : 0;
}

bool documentThumbnail(const char* path, ThumbnailSink sink, void* context)
{
  Image thumbnail = ScribbleDoc::extractThumbnail(path);
  // decoded lazily: data stays null until bytes() asks for the pixels
  const unsigned char* pixels = thumbnail.isNull() ? NULL : thumbnail.bytes();
  if(!pixels)
    return false;
  sink(thumbnail.width, thumbnail.height, pixels, context);
  return true;
}

// a new, empty file `name` in the library root, opened; false if the name is empty or taken
static bool createAndOpenLibraryFile(const char* name, FSPath* pathOut)
{
  ScribbleApp* app = ScribbleApp::app;
  FSPath root = libraryRootPath();
  std::string trimmed = StringRef(name ? name : "").trimmed().toString();
  if(!app || root.isEmpty() || trimmed.empty())
    return false;
  FSPath path = root.child(trimmed + "." + ScribbleApp::cfg->String("docFileExt", "svgz"));
  // exists("wb") creates the file, as TagDocList::newDoc does, so a bad name fails here
  if(path.exists() || !path.exists("wb"))
    return false;
  if(!app->openDocument(path.path))
    return false;
  if(pathOut)
    *pathOut = path;
  return true;
}

bool createLibraryDocument(const char* name, const char* tagIds)
{
  if(!createAndOpenLibraryFile(name, NULL))
    return false;
  ScribbleDoc* doc = activeDoc();
  if(doc && tagIds && tagIds[0])
    doc->cfg->set("tags", tagIds);
  if(doc)
    doc->saveDocument((IOStream*)NULL, Document::SAVE_NORMAL);
  return true;
}

// --- paper layouts

int pageLayoutList(int view, char* out, int maxLen)
{
  std::vector<AddPageMenu::ChooserEntry> entries = view == LAYOUTS_GRID ?
      AddPageMenu::gridChooserEntries() : AddPageMenu::recentChooserEntries();
  std::string text;
  for(const AddPageMenu::ChooserEntry& entry : entries)
    text += entry.category + "\t" + entry.label + "\t" + AddPageMenu::layoutToString(entry.layout) + "\t"
        + entry.description + "\t" + std::to_string(entry.customIdx) + "\n";
  return copyOut(text, out, maxLen);
}

// an SVG document drawn in software into RGBA for `sink` (paper and theme previews)
static bool renderSvgPreview(const std::string& svg, float boxWidth, float boxHeight, float pxPerUnit,
    const ColorMap* colorMap, ThumbnailSink sink, void* context)
{
  std::unique_ptr<SvgDocument> svgDoc(SvgParser().parseString(svg.c_str()));
  if(!svgDoc)
    return false;
  int width = std::max(1, int(std::ceil(boxWidth*pxPerUnit)));
  int height = std::max(1, int(std::ceil(boxHeight*pxPerUnit)));
  Image image(width, height);
  {
    Painter painter(Painter::PAINT_SW, &image);
    painter.setBackgroundColor(Color(0x00FFFFFF));  // transparent around the paper
    painter.beginFrame();
    if(colorMap)
      painter.setColorMap(colorMap);
    painter.scale(pxPerUnit, pxPerUnit);
    SvgPainter(&painter).drawNode(svgDoc.get());
    painter.endFrame();
  }
  const unsigned char* pixels = image.bytes();
  if(!pixels)
    return false;
  sink(width, height, pixels, context);
  return true;
}

bool renderPaperPreview(const char* layoutStr, int kind, bool forActiveDoc, float boxWidth, float boxHeight,
    float pxPerUnit, ThumbnailSink sink, void* context, unsigned int pageArgb, unsigned int ruleArgb)
{
  AddPageMenu::PageLayout layout;
  if(!ScribbleApp::cfg || !layoutStr || !AddPageMenu::layoutFromString(layoutStr, &layout)
      || boxWidth <= 0 || boxHeight <= 0 || pxPerUnit <= 0)
    return false;
  ScribbleDoc* doc = forActiveDoc ? activeDoc() : NULL;
  if(forActiveDoc && !doc)
    return false;
  // the colors a page with this layout gets: the document's (its theme), or for a notebook not made yet
  //  the app's - as the ugui chooser and Create Notebook's Pages tile take them
  PageProperties props = AddPageMenu::layoutToProps(layout, doc ? doc->cfg : ScribbleApp::cfg);
  if(pageArgb)
    props.color = Color::fromArgb(pageArgb);
  if(ruleArgb)
    props.ruleColor = Color::fromArgb(ruleArgb);
  std::string fragment = kind == PREVIEW_TILE ? AddPageMenu::tilePreviewSVG(props, boxWidth, boxHeight)
      : AddPageMenu::pagePreviewFragment(props, boxWidth, boxHeight,
          kind == PREVIEW_LENS ? AddPageMenu::screenScale() : Dim(0));
  std::string svg = fstring("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%g\" height=\"%g\">%s</svg>",
      boxWidth, boxHeight, fragment.c_str());
  // a document's page as the canvas shows it: through night mode's map, as PenPreview draws the pen
  //  (the ugui chooser's tiles do not, which in night mode offered white pages for a dark canvas)
  ScribbleArea* area = activeArea();
  return renderSvgPreview(svg, boxWidth, boxHeight, pxPerUnit, doc && area ? area->nightColorMap() : NULL,
      sink, context);
}

unsigned long long paperPreviewRevision()
{
  unsigned long long hash = 14695981039346656037ULL;
  if(!ScribbleApp::cfg)
    return hash;
  for(const ScribbleConfig* cfg : {(const ScribbleConfig*)ScribbleApp::cfg,
      activeDoc() ? (const ScribbleConfig*)activeDoc()->cfg : NULL}) {
    if(!cfg)
      continue;
    mix(hash, cfg->Int("pageColor"));
    mix(hash, cfg->Int("ruleColor"));
    mix(hash, std::hash<double>()(cfg->Float("pageWidth")));
    mix(hash, std::hash<double>()(cfg->Float("pageHeight")));
  }
  mix(hash, std::hash<double>()(AddPageMenu::screenScale()));
  mix(hash, ScribbleApp::cfg->Bool("invertColors"));
  mix(hash, std::hash<const void*>()(activeDoc()));
  return hash;
}

bool addPageWithLayout(const char* layoutStr)
{
  AddPageMenu::PageLayout layout;
  if(!activeDoc() || !layoutStr || !AddPageMenu::layoutFromString(layoutStr, &layout))
    return false;
  AddPageMenu::addPageWithLayout(layout);
  // what ScribbleDoc::doCommand does after New Page After: in ugui the event loop refreshes after the tap,
  //  and without it the undo step and the modified state did not reach the UI (Undo stayed disabled)
  activeDoc()->uiChanged(UIState::Command);
  activeDoc()->doRefresh();
  return true;
}

bool convertToSubpageWithLayout(const char* layoutStr)
{
  AddPageMenu::PageLayout layout;
  ScribbleDoc* doc = activeDoc();
  ScribbleArea* area = activeArea();
  if(!doc || !area || !layoutStr || !AddPageMenu::layoutFromString(layoutStr, &layout))
    return false;
  // as ScribbleApp::convertToSubpage's chooseLayout callback, which ugui reaches after rememberLayout
  AddPageMenu::rememberLayout(layout);
  PageProperties props = AddPageMenu::layoutToProps(layout, doc->cfg);
  bool converted = doc->convertToSubpage(area->getCurrPageNum(), props);
  // the refresh the ugui event loop does after a dialog (see addPageWithLayout)
  doc->uiChanged(UIState::Command);
  doc->doRefresh();
  return converted;
}

bool layoutMarginLine() { return ScribbleApp::cfg && ScribbleApp::cfg->Bool("layoutMarginLine", true); }

void setLayoutMarginLine(bool on)
{
  if(ScribbleApp::cfg)
    ScribbleApp::cfg->set("layoutMarginLine", on);
}

// --- Create Notebook

int newNotebookName(char* out, int maxLen)
{
  FSPath root = libraryRootPath();
  if(root.isEmpty())
    return copyOut("", out, maxLen);
  return copyOut(suggestedNewDocPath(root, ScribbleApp::cfg->String("docFileExt", "svgz")).baseName(), out, maxLen);
}

bool newNotebookCoverOn() { return ScribbleApp::cfg && ScribbleApp::cfg->Bool("newDocCover", true); }

unsigned int newNotebookCoverSeed()
{
  int saved = ScribbleApp::cfg ? ScribbleApp::cfg->Int("newDocCoverColor", 0) : 0;
  return saved ? (unsigned int)saved : defaultNewDocCover().argb();
}

int newNotebookLayout(char* out, int maxLen)
{
  AddPageMenu::PageLayout layout;
  if(!ScribbleApp::cfg)
    return copyOut("", out, maxLen);
  if(!AddPageMenu::layoutFromString(ScribbleApp::cfg->String("newDocLayout", ""), &layout))
    layout = AddPageMenu::defaultLayout(ScribbleApp::cfg);
  return copyOut(AddPageMenu::layoutToString(layout), out, maxLen);
}

int coverPresetCount() { return int(Cover::presetSeeds().size()); }

unsigned int coverPreset(int idx)
{
  const std::vector<Color>& seeds = Cover::presetSeeds();
  return idx >= 0 && idx < int(seeds.size()) ? seeds[idx].argb() : 0;
}

unsigned int coverBand(unsigned int seed) { return Cover::bandColor(Color::fromArgb(seed)).argb(); }

bool createNotebook(const char* name, const char* tagIds, bool coverOn, unsigned int coverSeed,
    const char* layoutStr)
{
  ScribbleApp* app = ScribbleApp::app;
  AddPageMenu::PageLayout layout;
  if(!app || !layoutStr || !AddPageMenu::layoutFromString(layoutStr, &layout))
    layout = AddPageMenu::defaultLayout(ScribbleApp::cfg);
  FSPath path;
  if(!createAndOpenLibraryFile(name, &path) || !activeDoc())
    return false;
  // the ugui route: TagDocList::newDoc's choices, applied by ScribbleApp::applyNewDocChoices, then saved
  //  at once (an untouched new document is never written otherwise, and the cover and tags live in it)
  NewDocChoices choices;
  choices.coverColor = coverOn ? Color::fromArgb(coverSeed) : Color(0);
  choices.layout = layout;
  choices.tagIds = TagStore::parseTagList(tagIds ? tagIds : "");
  app->applyNewDocChoices(choices);
  activeDoc()->saveDocument((IOStream*)NULL,
      path.extension() == "html" ? Document::SAVE_MULTIFILE : Document::SAVE_NORMAL);
  saveNewDocChoices(coverOn, Color::fromArgb(coverSeed), layout);
  activeDoc()->uiChanged(UIState::Command);
  activeDoc()->doRefresh();
  return true;
}

bool pdfImportAvailable()
{
  return PdfImport::isAvailable();
}

int importPdf(const char* pdfPath, char* out, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || !PdfImport::isAvailable())
    return 0;
  std::string err, docPath = app->importPdfToDocFile(pdfPath, &err);
  // the ugui library's Import PDF says so in a message box (importFromBrowser); a notify was easy to miss
  if(docPath.empty())
    ScribbleApp::messageBox(ScribbleApp::Warning, _("Import PDF"),
        fstring(_("Error importing %s: %s"), FSPath(pdfPath).fileName().c_str(), err.c_str()));
  return copyOut(docPath, out, maxLen);
}

int importNoteful(const char* path, char* out, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  return app ? copyOut(app->importNoteful(path), out, maxLen) : 0;
}

// --- whiteboard (docs/agent/qt-spike.md "Whiteboard dialogs"): the core's own entry points, which save or
//  ask first and then request the QML dialog; its buttons come back through the ScribbleApp::hostWhiteboard*
//  steps, which run the ugui loops' network calls
bool requestWhiteboard(bool create)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || !activeDoc())
    return false;
  if(create)
    app->shareDocument();
  else
    app->openSharedDoc();
  return true;
}

bool whiteboardDefaults(char* id, int idLen, char* title, int titleLen, char* server, int serverLen)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return false;
  std::string idText, titleText, serverText;
  app->hostWhiteboardDefaults(&idText, &titleText, &serverText);
  copyOut(idText, id, idLen);
  copyOut(titleText, title, titleLen);
  copyOut(serverText, server, serverLen);
  return true;
}

int whiteboardSubmit(bool create, const char* address, const char* title, bool lectureMode,
    char* message, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return WHITEBOARD_FORM;
  std::string text;
  int result = app->hostWhiteboardSubmit(create, address ? address : "", title ? title : "", lectureMode, &text);
  copyOut(text, message, maxLen);
  return result;
}

bool whiteboardLoginForm(char* user, int maxLen, bool* canSavePassword, bool* savePasswordDefault)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return false;
  std::string userText;
  app->hostWhiteboardLoginForm(&userText, canSavePassword, savePasswordDefault);
  copyOut(userText, user, maxLen);
  return true;
}

int whiteboardLogin(const char* user, const char* password, bool savePassword, char* message, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return WHITEBOARD_FORM;
  std::string text;
  int result = app->hostWhiteboardLogin(user ? user : "", password ? password : "", savePassword, &text);
  copyOut(text, message, maxLen);
  return result;
}

void whiteboardCancel()
{
  if(ScribbleApp::app)
    ScribbleApp::app->hostWhiteboardCancel();
}

bool whiteboardInfo(char* id, int idLen, char* users, int usersLen)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc || !doc->scribbleSync)
    return false;
  copyOut(doc->scribbleSync->getDocPath(), id, idLen);
  copyOut(joinStr(doc->scribbleSync->clients(), "\n"), users, usersLen);
  return true;
}

unsigned int whiteboardState()
{
  ScribbleDoc* doc = activeDoc();
  ScribbleSync* sync = doc ? doc->scribbleSync : NULL;
  if(!sync || !sync->isSessionOpen())
    return 0;
  unsigned int state = WHITEBOARD_SESSION;
  if(sync->isSyncActive())
    state |= WHITEBOARD_ACTIVE;
  if(!sync->enableTX)
    state |= WHITEBOARD_RX_ONLY;
  // the client count, so the info dialog and the bar follow joins and leaves
  state |= (unsigned int)std::min<size_t>(sync->clients().size(), 255) << 8;
  return state;
}

bool disconnectWhiteboard()
{
  ScribbleApp* app = ScribbleApp::app;
  return app && app->hostDisconnectWhiteboard();
}

// TagDocList::rewriteDocument: a document's own config (tags, cover) and its page tags are in the file, so
//  it is loaded and saved again, every page loaded first (a lazy .svgz page would read the truncated file)
//  and the thumbnail carried over (save() writes none of its own).  A document loaded in a tab - shown or
//  in the background - is changed there and saved, so the tab and the file agree (ScribbleApp::editLoadedDoc).
//  fileOnly: the file even then (an edit of pages behind the open document's undo history is not safe; a
//  shown tab sees the file change as an external one, an unmodified background tab is dropped and reread).
static bool rewriteLibraryDocument(const char* path, const std::function<void(Document&, ScribbleConfig&)>& edit,
    bool fileOnly = false)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return false;
  // shown or in a background tab: a loaded copy would save its old config back over the file later
  bool savedLoaded = false;
  if(!fileOnly && app->editLoadedDoc(path, edit, &savedLoaded))
    return savedLoaded;
  // an unmodified background copy is dropped and read again when shown
  app->unloadBackgroundDoc(path);
  Image thumbnail = ScribbleDoc::extractThumbnail(path);
  Document doc;
  if(doc.load(new FileStream(path), false) != Document::LOAD_OK)
    return false;
  doc.ensurePagesLoaded();
  ScribbleConfig cfg(ScribbleApp::cfg);
  cfg.loadConfig(doc.getConfigNode());
  edit(doc, cfg);
  ScribbleDoc::updatePageTagSummary(&doc, &cfg);
  cfg.saveConfig(doc.resetConfigNode());
  std::string thumbBuff;
  if(!thumbnail.isNull())
    thumbBuff = base64_encode(thumbnail.encode(Image::PNG));
  AtomicFileStream* outStrm = new AtomicFileStream(path);
  if(!doc.save(outStrm, thumbBuff.empty() ? NULL : thumbBuff.c_str(), Document::SAVE_FORCE)) {
    delete outStrm;  // save() owns it only on success; the file is untouched
    return false;
  }
  TagStore store = loadLibraryTags();
  store.setDocTags(path, (time_t)getFileMTime(FSPath(path)), TagStore::parseTagList(cfg.String("tags", "")),
      cfg.String("pagetags", ""));
  store.save();
  return true;
}

// TagDocList::setDocumentTags
bool setLibraryDocumentTags(const char* path, const char* tagIds)
{
  const char* tags = tagIds ? tagIds : "";
  return rewriteLibraryDocument(path, [&](Document&, ScribbleConfig& cfg){ cfg.set("tags", tags); });
}

// TagDocList::changeCover's write: the cover is the document's own config, 0 for none
bool setLibraryDocumentCover(const char* path, unsigned int argb)
{
  int coverArgb = int(argb);  // saved as a signed int, as ChangeCoverDialog's choice is
  if(atoi(ScribbleDoc::extractDocConfigValue(path, "coverColor").c_str()) == coverArgb)
    return true;
  return rewriteLibraryDocument(path, [&](Document&, ScribbleConfig& cfg){ cfg.set("coverColor", coverArgb); });
}

bool renameLibraryDocument(const char* path, const char* newName)
{
  ScribbleApp* app = ScribbleApp::app;
  FSPath from(path);
  std::string trimmed = StringRef(newName).trimmed().toString();
  if(!app || trimmed.empty())
    return false;
  FSPath to = from.parent().child(trimmed + "." + from.extension());
  if(to.path == from.path)
    return true;
  // as TagDocList::askRenamePath / renameDoc, with their messages (they used to fail silently here)
  if(to.exists()) {
    ScribbleApp::messageBox(ScribbleApp::Error, _("Rename Document"),
        fstring(_("\"%s\" already exists."), to.fileName().c_str()));
    return false;
  }
  // an open copy's unsaved edits are saved first and go with the rename; if that fails, nothing is moved
  if(!app->closeDocs(from))
    return false;
  if(!moveFile(from, to)) {
    ScribbleApp::messageBox(ScribbleApp::Error, _("Rename Document"),
        fstring(_("Unable to rename \"%s\"."), from.baseName().c_str()));
    return false;
  }
  UndoPersist::documentMoved(from.path, to.path);
  TagStore store = loadLibraryTags();
  store.removeDoc(from.c_str());
  store.save();
  return true;
}

bool deleteLibraryDocument(const char* path)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app)
    return false;
  FSPath file(path);
  app->closeDocs(file, true);  // confirmed as permanent: an open copy's edits go with it
  bool removed = removeFile(file.c_str());
  if(removed)
    UndoPersist::documentDeleted(file.path);  // its erased content must not outlive it
  TagStore store = loadLibraryTags();
  store.removeDoc(file.c_str());
  store.save();
  return removed;
}

int addLibraryTag(const char* name, const char* parentId, char* out, int maxLen)
{
  std::string trimmed = StringRef(name).trimmed().toString();
  if(trimmed.empty() || libraryRootPath().isEmpty())
    return 0;
  TagStore store = loadLibraryTags();
  std::string id = store.addTag(trimmed, parentId ? parentId : "");
  store.save();
  return copyOut(id, out, maxLen);
}

bool renameLibraryTag(const char* id, const char* name)
{
  std::string trimmed = StringRef(name).trimmed().toString();
  if(trimmed.empty())
    return false;
  TagStore store = loadLibraryTags();
  bool renamed = store.renameTag(id, trimmed);
  store.save();
  return renamed;
}

// --- deleting a tag: the ugui tag menu's Delete, TagDocList::deleteTagWithUndo() and undoTagDelete().  The
//  documents' own tag lists keep the deleted id, inert (so undo is only the tree), except the ones that take
//  the parent instead; page tags are taken off their pages, each file kept for undo.
struct TagDeleteSnapshot {
  bool valid = false;
  std::string label;
  std::string parentId;
  std::vector<std::string> parentAddedTo;
  std::vector<TagNode> removedInOrder;
  std::vector<std::string> reparentedBack;
  struct FileBackup { std::string path; std::string contents; time_t mtime = 0; };
  std::vector<FileBackup> pageTagFiles;
};
static TagDeleteSnapshot lastTagDelete;

// TagDocList::docsWithTag: carrying the tag (with subtree, or one below it) and not its parent already, i.e.
//  the documents that would drop out of the parent's listing
static std::vector<std::string> docsWithTag(TagStore& store, const std::string& tagId, bool subtree)
{
  std::vector<std::string> tagged;
  const TagNode* tagNode = store.tag(tagId);
  if(!tagNode)
    return tagged;
  std::string parentId = tagNode->parentId;
  for(const LibraryEntry& doc : collectLibraryEntries(store, NULL)) {
    const auto& ids = doc.tagIds;
    if(std::find(ids.begin(), ids.end(), parentId) != ids.end())
      continue;
    if(std::any_of(ids.begin(), ids.end(), [&](const std::string& id){
        return id == tagId || (subtree && store.isDescendant(id, tagId)); }))
      tagged.push_back(doc.path.path);
  }
  return tagged;
}

int libraryDocsWithTagCount(const char* id, bool subtree)
{
  TagStore store = loadLibraryTags();
  return int(docsWithTag(store, id, subtree).size());
}

bool deleteLibraryTag(const char* id, bool deleteChildren, bool retagDocs)
{
  if(libraryRootPath().isEmpty())
    return false;
  TagStore store = loadLibraryTags();
  const TagNode* nodePtr = store.tag(id);
  if(!nodePtr)
    return false;
  TagNode tagNode = *nodePtr;  // copy before the store changes
  // the one case where deleting writes documents' own tags: they take the parent, which undo takes off
  std::vector<std::string> retagged = retagDocs && store.tag(tagNode.parentId)
      ? docsWithTag(store, tagNode.id, deleteChildren) : std::vector<std::string>();
  for(const std::string& path : retagged) {
    std::vector<std::string> tags = ScribbleDoc::extractDocTags(path.c_str());
    tags.push_back(tagNode.parentId);
    setLibraryDocumentTags(path.c_str(), TagStore::formatTagList(tags).c_str());
  }

  TagDeleteSnapshot snapshot;
  snapshot.label = tagNode.name;
  snapshot.parentId = tagNode.parentId;
  snapshot.parentAddedTo = retagged;
  if(deleteChildren) {
    std::deque<std::string> queue = {tagNode.id};
    while(!queue.empty()) {
      std::string nextId = queue.front();
      queue.pop_front();
      const TagNode* node = store.tag(nextId);
      if(!node)
        continue;
      snapshot.removedInOrder.push_back(*node);
      for(const std::string& childId : node->childIds)
        queue.push_back(childId);
    }
  }
  else {
    snapshot.removedInOrder.push_back(tagNode);
    snapshot.reparentedBack = tagNode.childIds;
  }

  // page tags come off their pages (visible content naming a tag that is gone), each file kept for undo
  std::vector<std::string> removedIds;
  for(const TagNode& removed : snapshot.removedInOrder)
    removedIds.push_back(removed.id);
  for(const LibraryEntry& doc : collectLibraryEntries(store, NULL)) {
    bool found = false;
    for(const TagStore::PageTags& page : TagStore::parsePageTags(doc.pageTags.c_str())) {
      for(const std::string& pageTagId : page.tagIds)
        found = found || std::find(removedIds.begin(), removedIds.end(), pageTagId) != removedIds.end();
    }
    if(!found)
      continue;
    TagDeleteSnapshot::FileBackup backup;
    backup.path = doc.path.path;
    if(!readFile(&backup.contents, doc.path.c_str()))
      continue;
    if(rewriteLibraryDocument(doc.path.c_str(), [&](Document& document, ScribbleConfig&){
        ScribbleDoc::removePageTagElements(&document, removedIds); }, true)) {
      backup.mtime = (time_t)getFileMTime(doc.path);
      snapshot.pageTagFiles.push_back(std::move(backup));
    }
  }

  // each rewrite above saved the index itself: start from the file again
  store = loadLibraryTags();
  store.deleteTag(tagNode.id, deleteChildren);
  store.save();
  lastTagDelete = std::move(snapshot);
  lastTagDelete.valid = true;
  return true;
}

bool undoLibraryTagDelete()
{
  if(!lastTagDelete.valid || libraryRootPath().isEmpty())
    return false;
  for(const std::string& path : lastTagDelete.parentAddedTo) {
    std::vector<std::string> tags = ScribbleDoc::extractDocTags(path.c_str());
    tags.erase(std::remove(tags.begin(), tags.end(), lastTagDelete.parentId), tags.end());
    setLibraryDocumentTags(path.c_str(), TagStore::formatTagList(tags).c_str());
  }
  TagStore store = loadLibraryTags();
  // a file edited since the delete keeps its edits, and so stays without the page tags
  for(const TagDeleteSnapshot::FileBackup& backup : lastTagDelete.pageTagFiles) {
    if((time_t)getFileMTime(FSPath(backup.path)) != backup.mtime)
      continue;
    AtomicFileStream::writeFile(backup.path.c_str(), backup.contents.data(), backup.contents.size());
    store.removeDoc(backup.path.c_str());  // reread on the next scan
  }
  for(const TagNode& tagNode : lastTagDelete.removedInOrder)
    store.restoreTag(tagNode);
  if(!lastTagDelete.removedInOrder.empty()) {
    const std::string& restoredId = lastTagDelete.removedInOrder[0].id;
    for(const std::string& childId : lastTagDelete.reparentedBack)
      store.reparentTag(childId, restoredId);
  }
  store.save();
  lastTagDelete = TagDeleteSnapshot();
  return true;
}

int libraryTagUndoLabel(char* out, int maxLen)
{
  return copyOut(lastTagDelete.valid ? lastTagDelete.label : std::string(), out, maxLen);
}

// the outline as last listed by outlineCount(); entries are read by index from it
static std::vector<OutlineEntry> listedOutline;

int outlineCount()
{
  ScribbleDoc* doc = activeDoc();
  listedOutline = doc ? doc->outline(false) : std::vector<OutlineEntry>();
  return int(listedOutline.size());
}

bool outlineComplete()
{
  ScribbleDoc* doc = activeDoc();
  if(!doc)
    return true;
  for(const Page* page : doc->document->pages) {
    if(page->loadStatus == Page::NOT_LOADED && !page->outlineRead)
      return false;
  }
  return true;
}

bool restingForIdleWork()
{
  ScribbleArea* area = activeArea();
  return !area || area->restingForIdleWork();
}

bool loadOutlineStep(int budgetMs)
{
  ScribbleDoc* doc = activeDoc();
  ScribbleArea* area = activeArea();
  if(!doc || !area)
    return true;
  if(!area->restingForIdleWork())
    return false;
  const Timestamp start = mSecSinceEpoch();
  for(Page* page : doc->document->pages) {
    if(page->loadStatus != Page::NOT_LOADED || page->outlineRead)
      continue;
    if(mSecSinceEpoch() - start >= budgetMs)
      return false;
    // unloaded again, as ScribbleArea::measurePages() does (nothing can refer to content loaded only just now),
    //  so listing a long notebook does not keep all of it in memory.  A shared session keeps its pages
    if(page->ensureLoaded(false) && !doc->scribbleSync && page->dirtyCount == 0) {
      page->contentExtent();  // what measurePages() would load it for
      page->unload();
    }
    page->outlineRead = true;  // a page that fails to load is not tried again
  }
  return true;
}

static const OutlineEntry* listedEntry(int idx)
{
  return idx >= 0 && idx < int(listedOutline.size()) ? &listedOutline[idx] : NULL;
}

int outlineTitle(int idx, char* out, int maxLen)
{
  const OutlineEntry* entry = listedEntry(idx);
  return entry ? copyOut(entry->title, out, maxLen) : 0;
}

int outlineLevel(int idx) { const OutlineEntry* entry = listedEntry(idx);  return entry ? entry->level : 0; }
int outlinePage(int idx) { const OutlineEntry* entry = listedEntry(idx);  return entry ? entry->pagenum : -1; }

static bool validPage(ScribbleDoc* doc, int pagenum)
{
  return doc && pagenum >= 0 && pagenum < doc->document->numPages();
}

void jumpToPage(int pagenum)
{
  ScribbleDoc* doc = activeDoc();
  if(validPage(doc, pagenum))
    doc->jumpToPage(pagenum);
}

bool setOutlineTitle(int pagenum, const char* title)
{
  ScribbleDoc* doc = activeDoc();
  if(!validPage(doc, pagenum) || !title || !title[0])
    return false;
  // the stored level, not the displayed one, which Document::outline normalizes (Sidebar::renameOutline)
  return doc->setPageOutline(pagenum, title, doc->document->pages[pagenum]->outlineLevel);
}

bool removeOutlineEntry(int pagenum)
{
  ScribbleDoc* doc = activeDoc();
  return validPage(doc, pagenum) && doc->setPageOutline(pagenum, NULL);
}

bool outlineToTopLevel(int pagenum)
{
  ScribbleDoc* doc = activeDoc();
  return validPage(doc, pagenum) && doc->nestOutlineEntry(pagenum, -1);
}

bool nestOutline(int pagenum, int parentPage)
{
  ScribbleDoc* doc = activeDoc();
  return validPage(doc, pagenum) && (parentPage == ScribbleDoc::OUTLINE_OUTDENT || validPage(doc, parentPage))
      && doc->nestOutlineEntry(pagenum, parentPage);
}

static const LayerInfo* layerAt(int idx)
{
  ScribbleDoc* doc = activeDoc();
  return doc ? doc->layers().byIndex(idx) : NULL;
}

int layerCount() { ScribbleDoc* doc = activeDoc();  return doc ? doc->layers().size() : 0; }
int layerId(int idx) { const LayerInfo* info = layerAt(idx);  return info ? info->id : -1; }
int layerName(int idx, char* out, int maxLen)
{
  const LayerInfo* info = layerAt(idx);
  return info ? copyOut(info->name, out, maxLen) : 0;
}
bool layerLocked(int idx) { const LayerInfo* info = layerAt(idx);  return info && info->locked; }
bool layerHidden(int idx) { const LayerInfo* info = layerAt(idx);  return info && info->hidden; }
int currentLayerId() { ScribbleDoc* doc = activeDoc();  return doc ? doc->currentLayer() : -1; }
bool setCurrentLayer(int id) { ScribbleDoc* doc = activeDoc();  return doc && doc->setCurrentLayer(id); }
int addLayer() { ScribbleDoc* doc = activeDoc();  return doc ? doc->addLayer() : -1; }
bool removeLayer(int id)
{
  ScribbleDoc* doc = activeDoc();
  // the last layer stays (the ugui menu disables Delete on it); its ink moves to the current layer
  return doc && doc->layers().size() > 1 && doc->removeLayer(id);
}
bool renameLayer(int id, const char* name)
{
  ScribbleDoc* doc = activeDoc();
  return doc && name && name[0] && doc->setLayerName(id, name);
}
bool setLayerLocked(int id, bool locked) { ScribbleDoc* doc = activeDoc();  return doc && doc->setLayerLocked(id, locked); }
bool setLayerHidden(int id, bool hidden) { ScribbleDoc* doc = activeDoc();  return doc && doc->setLayerHidden(id, hidden); }
bool moveLayer(int fromIdx, int toIdx) { ScribbleDoc* doc = activeDoc();  return doc && doc->moveLayer(fromIdx, toIdx); }

// --- Pages view (docs/agent/page-management.md; the ugui side is Sidebar's "Pages view" section)

bool pageInfo(int pagenum, PageInfo* out)
{
  ScribbleDoc* doc = activeDoc();
  if(!validPage(doc, pagenum) || !out)
    return false;
  const Page* page = doc->document->pages[pagenum];
  out->uid = page->uid;
  out->revision = page->revision;
  out->width = page->width();
  out->height = page->height();
  out->paperColor = page->props.color.argb();
  return true;
}

static Page* pageByUid(unsigned int uid)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc)
    return NULL;
  for(Page* page : doc->document->pages) {
    if(page->uid == uid)
      return page;
  }
  return NULL;
}

bool renderPageThumbnail(unsigned int uid, int widthPx, ThumbnailSink sink, void* context)
{
  Page* page = pageByUid(uid);
  if(!page || widthPx < 1)
    return false;
  Image image = ScribbleDoc::renderPageThumbnail(page, widthPx);
  const unsigned char* pixels = image.isNull() ? NULL : image.bytes();
  if(!pixels)
    return false;
  sink(image.width, image.height, pixels, context);
  return true;
}

static std::vector<int> pageList(const int* pages, int count)
{
  return pages && count > 0 ? std::vector<int>(pages, pages + count) : std::vector<int>();
}

// what the ugui event loop does after a sidebar action (the host has none, see addPageWithLayout)
static void refreshAfterEdit(ScribbleDoc* doc)
{
  doc->uiChanged(UIState::Command);
  doc->doRefresh();
}

bool movePages(const int* pages, int count, int after, int* destOut)
{
  ScribbleDoc* doc = activeDoc();
  std::vector<int> moving = pageList(pages, count);
  int dest = 0;
  if(!doc || moving.empty() || !doc->movePages(moving, after, &dest))
    return false;
  // as Sidebar::dropPages: movePages shows the moved pages, gotoPage also refreshes the page number
  doc->gotoPage(dest);
  refreshAfterEdit(doc);
  if(destOut)
    *destOut = dest;
  return true;
}

bool duplicatePages(const int* pages, int count, int* destOut)
{
  ScribbleDoc* doc = activeDoc();
  std::vector<int> source = pageList(pages, count);
  int dest = 0;
  if(!doc || source.empty() || !doc->duplicatePages(source, &dest))
    return false;
  refreshAfterEdit(doc);
  if(destOut)
    *destOut = dest;
  return true;
}

bool deletePages(const int* pages, int count)
{
  ScribbleDoc* doc = activeDoc();
  std::vector<int> doomed = pageList(pages, count);
  if(!doc || doomed.empty())
    return false;
  doc->deletePageList(doomed);
  refreshAfterEdit(doc);
  return true;
}

bool exportPages(int kind, const int* pages, int count, const char* path)
{
  ScribbleApp* app = ScribbleApp::app;
  std::vector<int> exported = pageList(pages, count);
  if(!app || !activeDoc() || exported.empty() || !path || !path[0])
    return false;
  if(kind == EXPORT_PDF)
    return app->writePDF(std::string(path), exported);
  if(kind == EXPORT_DOCUMENT)
    return app->savePagesDocument(exported, path);
  if(kind == EXPORT_PNG)
    return app->writePagesPNG(exported, path);
  return false;
}

int pagesExportName(const int* pages, int count, char* out, int maxLen)
{
  ScribbleApp* app = ScribbleApp::app;
  std::vector<int> exported = pageList(pages, count);
  return app && activeDoc() && !exported.empty() ? copyOut(app->pagesExportName(exported), out, maxLen) : 0;
}

bool openDocument(const char* path)
{
  return ScribbleApp::app && ScribbleApp::app->openDocument(std::string(path));
}

// --- tags of the open notebook and its pages (TagMenu's calls, tagmenu.cpp)

// TagMenu reads the index at tagBrowserRoot(); the host's library is the managed one (libraryRootPath)
static TagStore loadMenuTags()
{
  std::string root = ScribbleApp::app ? ScribbleApp::app->tagBrowserRoot() : std::string();
  TagStore store(FSPath(root).child(".write-tags").c_str());
  store.load();
  return store;
}

static void writeTagTree(const TagStore& store, const std::vector<std::string>& ids, int depth, std::string& out)
{
  for(const std::string& id : ids) {
    const TagNode* node = store.tag(id);
    if(!node)
      continue;
    out += node->id + "\t" + std::to_string(depth) + "\t" + node->name + "\n";
    writeTagTree(store, node->childIds, depth + 1, out);
  }
}

int tagTree(char* out, int maxLen)
{
  if(!ScribbleApp::app)
    return 0;
  TagStore store = loadMenuTags();
  std::string lines;
  writeTagTree(store, store.rootTagIds(), 0, lines);
  return copyOut(lines, out, maxLen);
}

int notebookTags(char* out, int maxLen)
{
  ScribbleDoc* doc = activeDoc();
  return doc ? copyOut(doc->cfg->String("tags", ""), out, maxLen) : 0;
}

bool setNotebookTags(const char* tagIds)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc)
    return false;
  doc->setDocTags(TagStore::parseTagList(tagIds ? tagIds : ""));
  return true;
}

int pageTags(int pagenum, char* out, int maxLen)
{
  ScribbleDoc* doc = activeDoc();
  if(!validPage(doc, pagenum))
    return 0;
  return copyOut(TagStore::formatTagList(doc->document->pages[pagenum]->pageTagIds), out, maxLen);
}

bool tagPage(int pagenum, const char* removeIds, const char* placeIds, bool todo)
{
  ScribbleDoc* doc = activeDoc();
  ScribbleArea* area = activeArea();
  if(!area || !validPage(doc, pagenum))
    return false;
  std::vector<std::string> removed = TagStore::parseTagList(removeIds ? removeIds : "");
  std::vector<std::pair<std::string, std::string>> toPlace;
  TagStore store = loadMenuTags();
  for(const std::string& id : TagStore::parseTagList(placeIds ? placeIds : "")) {
    const TagNode* node = store.tag(id);
    toPlace.emplace_back(id, node ? node->name : id);
  }
  bool changed = doc->removePageTags(pagenum, removed);
  area->startTagPlacement(toPlace, todo);
  // startTagPlacement refreshes only when it has tags to place; a removal alone is outside any canvas event,
  //  where the ugui popup's own event loop would have refreshed (Undo stayed disabled otherwise)
  if(changed && toPlace.empty()) {
    doc->uiChanged(UIState::Command);
    doc->doRefresh();
  }
  return true;
}

int pendingTagCount()
{
  ScribbleArea* area = activeArea();
  return area ? int(area->numPendingTags()) : 0;
}

void cancelTagPlacement()
{
  if(ScribbleArea* area = activeArea())
    area->cancelTagPlacement();
}

// --- the crop dialog

static unsigned int nextCropRevision()
{
  static unsigned int counter = 0;
  return ++counter;
}

// the page a screenshot was opened on, if the session's area still shows it
static Page* cropSourcePage()
{
  ScribbleArea* area = cropSession.area;
  return area && area == activeArea() ? area->screenshotSourcePage(cropSession.capture) : NULL;
}

void openScreenshotCrop(ScribbleArea* area, const ScribbleArea::ScreenshotCapture& capture)
{
  cropSession = CropSession();
  cropSession.kind = CROP_SCREENSHOT;
  cropSession.area = area;
  cropSession.capture = capture;
  cropSession.layers = SHOT_DEFAULT;
  cropSession.source = renderPageRegion(capture.page, capture.region, capture.scale, cropSession.layers);
  cropSession.initial = screenshotStartShape(capture.initialCrop, cropSession.source.width, cropSession.source.height);
  cropSession.revision = nextCropRevision();
}

void openImageEditCrop(ScribbleArea* area, ScribbleArea::ImageEditRequest&& request)
{
  cropSession = CropSession();
  cropSession.kind = CROP_EDIT;
  cropSession.area = area;
  cropSession.source = std::move(request.original);
  cropSession.initial = editStartShape(request.shape, cropSession.source.width, cropSession.source.height);
  cropSession.edit = std::move(request);
  cropSession.revision = nextCropRevision();
}

bool cropState(CropState* out)
{
  if(cropSession.kind == CROP_NONE)
    return false;
  const Image& source = cropSession.source;
  const CropShape& initial = cropSession.initial;
  out->kind = cropSession.kind;
  out->imageWidth = source.width;
  out->imageHeight = source.height;
  out->revision = cropSession.revision;
  out->hasBackground = cropSession.kind == CROP_SCREENSHOT && cropSession.capture.hasBackground;
  out->layers = cropSession.layers;
  out->shapeKind = initial.kind == CropShape::POLYGON ? CROP_POLYGON : CROP_RECT;
  Rect startRect = cropStartRect(initial, source.width, source.height);
  out->rect[0] = float(startRect.left);
  out->rect[1] = float(startRect.top);
  out->rect[2] = float(startRect.right);
  out->rect[3] = float(startRect.bottom);
  out->radius = float(initial.radius);
  out->pointCount = int(initial.points.size());
  out->minCropPx = CROP_MIN_PX;
  return true;
}

int cropPoints(float* xyOut, int maxPoints)
{
  const std::vector<Point>& points = cropSession.initial.points;
  for(int i = 0; i < int(points.size()) && i < maxPoints; ++i) {
    xyOut[2*i] = float(points[i].x);
    xyOut[2*i + 1] = float(points[i].y);
  }
  return int(points.size());
}

bool cropImage(ThumbnailSink sink, void* context)
{
  if(cropSession.kind == CROP_NONE)
    return false;
  const unsigned char* pixels = cropSession.source.constBytes();  // an edited image may still be encoded
  if(!pixels || cropSession.source.width <= 0 || cropSession.source.height <= 0)
    return false;
  sink(cropSession.source.width, cropSession.source.height, pixels, context);
  return true;
}

void setCropLayers(int layers)
{
  Page* srcPage = cropSession.kind == CROP_SCREENSHOT ? cropSourcePage() : NULL;
  if(!srcPage || layers == cropSession.layers)
    return;
  const ScribbleArea::ScreenshotCapture& capture = cropSession.capture;
  // same region and scale, so the same size: the crop, which is in pixels, stays where it was
  cropSession.layers = layers;
  cropSession.source = renderPageRegion(srcPage, capture.region, capture.scale, layers);
  cropSession.revision = nextCropRevision();
}

static CropShape cropShapeFrom(int shapeKind, const float* rect, const float* pointsXY, int pointCount, float radius)
{
  CropShape shape;
  shape.kind = shapeKind == CROP_POLYGON ? CropShape::POLYGON : CropShape::RECT;
  if(rect)
    shape.rect = Rect::ltrb(rect[0], rect[1], rect[2], rect[3]);
  for(int i = 0; i < pointCount && pointsXY; ++i)
    shape.points.push_back(Point(pointsXY[2*i], pointsXY[2*i + 1]));
  shape.radius = radius;
  return shape;
}

int cropOutline(int shapeKind, const float* rect, const float* pointsXY, int pointCount, float radius,
    float maxSegLen, float* xyOut, int maxPoints)
{
  CropShape shape = cropShapeFrom(shapeKind, rect, pointsXY, pointCount, radius);
  std::vector<Point> corners = shape.corners();
  if(corners.size() < 3)
    return 0;
  std::vector<Point> outline = roundedOutline(corners, std::max(real(0), shape.radius), std::max(0.25f, maxSegLen));
  for(int i = 0; i < int(outline.size()) && i < maxPoints; ++i) {
    xyOut[2*i] = float(outline[i].x);
    xyOut[2*i + 1] = float(outline[i].y);
  }
  return int(outline.size());
}

// an area marked with nothing selected existed only to be captured (ScribbleArea::screenshotSelection)
static void endCropSession()
{
  ScribbleArea* area = cropSession.area;
  bool screenshot = cropSession.kind == CROP_SCREENSHOT;
  cropSession = CropSession();
  if(screenshot && area && area == activeArea() && !area->hasSelection() && area->hasShotRegion())
    area->clearShotRegion();
}

bool finishCrop(int choice, int shapeKind, const float* rect, const float* pointsXY, int pointCount, float radius)
{
  ScribbleArea* area = cropSession.area;
  CropShape shape = acceptedCropShape(cropShapeFrom(shapeKind, rect, pointsXY, pointCount, radius));
  bool done = false;
  if(shape.isValid() && area && area == activeArea()) {
    if(cropSession.kind == CROP_SCREENSHOT && cropSourcePage()
        && (choice == CROP_COPY || choice == CROP_ADD || choice == CROP_SHARE)) {
      area->finishScreenshot(cropSession.capture, cropSession.source, shape, choice);
      done = true;
    }
    // as editSelectedImage after its dialog: the image must still be the selection
    else if(cropSession.kind == CROP_EDIT && choice == CROP_APPLY && area->selectedImage() == cropSession.edit.target) {
      done = area->applyImageEdit(cropSession.source, shape, cropSession.edit.shownPx, cropSession.edit.keptOrig) != NULL;
    }
  }
  endCropSession();
  return done;
}

void cancelCrop()
{
  endCropSession();
}

// --- document scanning

static void scanChanged()
{
  ++scanRevision;
}

static void showScanStep(int step)
{
  scanSession->step = step;
  scanChanged();
}

static unsigned int nextScanPhotoRevision()
{
  static unsigned int counter = 0;
  return ++counter;
}

void receiveScanPhoto(Image photo, bool asPage, bool fromCamera)
{
  // test hook: a scripted run has no camera, so SUMI_SCAN_SOURCE=camera makes the file picker's photos count as taken
  const char* sourceOverride = getenv("SUMI_SCAN_SOURCE");
  if(sourceOverride)
    fromCamera = strcmp(sourceOverride, "camera") == 0;
  bool opened = false;
  if(!scanSession) {
    scanSession.reset(new ScanSession);
    scanSession->asPage = asPage;
    opened = true;
  }
  if(!scanSession->model.setPhoto(std::move(photo), fromCamera)) {
    if(opened)
      scanSession.reset();  // a first photo that cannot be used opens nothing
    return;
  }
  scanSession->photoRevision = nextScanPhotoRevision();
  scanSession->freshDetection = true;
  std::copy(scanSession->model.quad, scanSession->model.quad + 4, scanSession->detectedQuad);
  scanSession->reportJson.clear();
  showScanStep(SCAN_CORNERS);
}

bool scanState(ScanState* out)
{
  if(!scanSession)
    return false;
  const ScanModel& model = scanSession->model;
  out->step = scanSession->step;
  out->revision = scanRevision;
  out->photoRevision = scanSession->photoRevision;
  out->photoWidth = model.hasPhoto() ? model.source.width : 0;
  out->photoHeight = model.hasPhoto() ? model.source.height : 0;
  for(int i = 0; i < 4; ++i) {
    out->quad[2*i] = float(model.quad[i].x);
    out->quad[2*i + 1] = float(model.quad[i].y);
    out->edgeBend[i] = float(model.edgeBend[i]);
    out->edgeShift[i] = float(model.edgeShift[i]);
  }
  out->filter = model.filter;
  out->paperPicked = model.paperColor.picked;
  for(int channel = 0; channel < 3; ++channel)
    out->paperRgb[channel] = model.paperColor.picked ? model.paperColor.rgb[channel] : 255;
  out->pendingCount = int(model.pending.size());
  // the pending page this review redoes: reopened, or replaced by a Retake of a reopened page
  out->editIndex = model.editIndex >= 0 ? model.editIndex : model.replaceIndex;
  out->canReport = scanSession->freshDetection && model.hasPhoto();
  out->reported = !scanSession->reportJson.empty();
  out->quarterTurns = model.quarterTurns;
  out->fromCamera = model.fromCamera;
  out->asPage = scanSession->asPage;
  return true;
}

static bool sinkImage(const Image& image, ThumbnailSink sink, void* context)
{
  if(image.isNull() || image.width <= 0 || image.height <= 0)
    return false;
  const unsigned char* pixels = image.constBytes();  // decodes an image still held encoded
  if(!pixels)
    return false;
  sink(image.width, image.height, pixels, context);
  return true;
}

bool scanPhoto(ThumbnailSink sink, void* context)
{
  return scanSession && sinkImage(scanSession->model.source, sink, context);
}

bool scanThumbnail(int index, ThumbnailSink sink, void* context)
{
  if(!scanSession || index < 0 || index >= int(scanSession->model.pending.size()))
    return false;
  return sinkImage(scanSession->model.pending[index].thumbnail, sink, context);
}

bool scanResult(int index, ThumbnailSink sink, void* context)
{
  if(!scanSession || index < 0 || index >= int(scanSession->model.pending.size()))
    return false;
  return sinkImage(scanSession->model.pending[index].result, sink, context);
}

static void quadFromXY(const float* quadXY, Point* quad)
{
  for(int i = 0; i < 4; ++i)
    quad[i] = Point(quadXY[2*i], quadXY[2*i + 1]);
}

bool scanQuadValid(const float* quadXY)
{
  Point quad[4];
  quadFromXY(quadXY, quad);
  return isConvexQuad(quad);
}

static void bendsFromArray(const float* edgeBend, real* bends)
{
  for(int i = 0; i < 4; ++i)
    bends[i] = edgeBend ? std::min(MAX_EDGE_BEND, std::max(-MAX_EDGE_BEND, real(edgeBend[i]))) : 0;
}

static void shiftsFromArray(const float* edgeShift, real* shifts)
{
  for(int i = 0; i < 4; ++i)
    shifts[i] = edgeShift ? std::min(MAX_EDGE_SHIFT, std::max(-MAX_EDGE_SHIFT, real(edgeShift[i]))) : 0;
}

void scanSetQuad(const float* quadXY, const float* edgeBend, const float* edgeShift)
{
  if(!scanSession || !scanSession->model.hasPhoto())
    return;
  ScanModel& model = scanSession->model;
  Point quad[4];
  quadFromXY(quadXY, quad);
  // clamped to the photo and never folded over, as ScanCornerWidget's drag
  for(Point& corner : quad) {
    corner.x = std::min(real(model.source.width), std::max(real(0), corner.x));
    corner.y = std::min(real(model.source.height), std::max(real(0), corner.y));
  }
  if(isConvexQuad(quad)) {
    std::copy(quad, quad + 4, model.quad);
    bendsFromArray(edgeBend, model.edgeBend);
    shiftsFromArray(edgeShift, model.edgeShift);
  }
  scanChanged();
}

// --- scan feedback ("Detected badly", config scanFeedback): the original photo and a JSON sidecar saved where a PC
//  can fetch them over USB - iOS Documents/Scan Reports/ (Files app, house_arrest), elsewhere scan-reports/ in the
//  config folder; never in the library.  Only when the user taps; the JSON is rewritten with their final corners
//  when the review is left, so it holds the correction

static std::string scanReportDir()
{
#if PLATFORM_IOS
  return FSPath(getenv("HOME"), "Documents/Scan Reports/").c_str();
#else
  ScribbleApp* app = ScribbleApp::app;
  if(!app || app->configFilePath().empty())
    return "";
  return FSPath(FSPath(app->configFilePath()).parentPath().c_str(), "scan-reports/").c_str();
#endif
}

static std::string quadJson(const Point* quad)
{
  char text[256];
  snprintf(text, sizeof(text), "[[%.1f, %.1f], [%.1f, %.1f], [%.1f, %.1f], [%.1f, %.1f]]",
      quad[0].x, quad[0].y, quad[1].x, quad[1].y, quad[2].x, quad[2].y, quad[3].x, quad[3].y);
  return text;
}

// the four sides' bends or shifts (top, right, bottom, left; 0 straight / centred)
static std::string bendJson(const real* bends)
{
  char text[128];
  snprintf(text, sizeof(text), "[%.4f, %.4f, %.4f, %.4f]", double(bends[0]), double(bends[1]), double(bends[2]), double(bends[3]));
  return text;
}

static void writeScanReportJson()
{
  const ScanSession& session = *scanSession;
  if(session.reportJson.empty())
    return;
  const ScanModel& model = session.model;
  time_t now = time(NULL);
  char stamp[40];
  strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S%z", localtime(&now));
  std::string base = session.reportBase.substr(session.reportBase.find_last_of('/') + 1);
  std::string json = "{\n";
  json += "  \"photo\": \"" + base + ".jpg\",\n";
  json += "  \"detectedQuad\": " + quadJson(session.detectedQuad) + ",\n";
  json += "  \"userQuad\": " + quadJson(model.quad) + ",\n";
  json += "  \"edgeBend\": " + bendJson(model.edgeBend) + ",\n";
  json += "  \"edgeShift\": " + bendJson(model.edgeShift) + ",\n";
  json += "  \"imageWidth\": " + std::to_string(model.source.width) + ",\n";
  json += "  \"imageHeight\": " + std::to_string(model.source.height) + ",\n";
  json += "  \"filter\": " + std::to_string(model.filter) + ",\n";
  json += "  \"quarterTurns\": " + std::to_string(model.quarterTurns) + ",\n";
  json += std::string("  \"source\": \"") + (model.fromCamera ? "camera" : "import") + "\",\n";
  json += "  \"appVersion\": \"" PPVALUE_TO_STRING(SCRIBBLE_REV_NUMBER) "\",\n";
  json += "  \"platform\": \"" PLATFORM_NAME "\",\n";
  json += std::string("  \"timestamp\": \"") + stamp + "\"\n}\n";
  AtomicFileStream::writeFile(session.reportJson.c_str(), json);
}

bool scanReport()
{
  if(!scanSession || !scanSession->freshDetection || !scanSession->model.hasPhoto())
    return false;
  ScanSession& session = *scanSession;
  if(!session.reportJson.empty())
    return true;  // already saved for this photo
  std::string dir = scanReportDir();
  if(dir.empty() || !createPath(FSPath(dir)))
    return false;
  time_t now = time(NULL);
  char stamp[40];
  strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", localtime(&now));
  session.reportBase = dir + "scan-" + stamp + "-" + std::to_string(session.photoRevision);
  // the original: a photo decoded from a JPEG file hands back its own bytes, a camera frame is encoded (q95)
  Image::EncodeBuff photo = session.model.source.encodeJPEG(95);
  if(photo.empty() || !AtomicFileStream::writeFile((session.reportBase + ".jpg").c_str(), photo.data(), photo.size()))
    return false;
  session.reportJson = session.reportBase + ".json";
  writeScanReportJson();
  scanChanged();
  return true;
}

// the set's filter and paper color on every pending page that has another (a set is nearly always one kind of
//  paper); each is redone from its photo.  Not while a photo is in hand (restyle borrows its slot): the review
//  defers this until its page is committed or dropped
static void applySetFilter()
{
  ScanModel& model = scanSession->model;
  if(model.hasPhoto())
    return;
  for(int i = 0; i < int(model.pending.size()); ++i) {
    const PendingScan& scan = model.pending[i];
    if(scan.filter != model.filter || !ScanModel::samePaperColor(scan.paperColor, model.paperColor))
      model.restyle(i, model.filter, scan.quarterTurns, model.paperColor);
  }
}

int scanOutline(const float* quadXY, const float* edgeBend, const float* edgeShift, int samplesPerEdge,
    float* outlineXY, int maxPoints)
{
  Point quad[4];
  real bends[4], shifts[4];
  quadFromXY(quadXY, quad);
  bendsFromArray(edgeBend, bends);
  shiftsFromArray(edgeShift, shifts);
  std::vector<Point> outline;
  bentQuadOutline(quad, bends, shifts, samplesPerEdge, &outline);
  int count = std::min(maxPoints, int(outline.size()));
  for(int i = 0; i < count; ++i) {
    outlineXY[2*i] = float(outline[i].x);
    outlineXY[2*i + 1] = float(outline[i].y);
  }
  return count;
}

void scanEdgeHandles(const float* quadXY, const float* edgeBend, const float* edgeShift, float* handlesXY)
{
  Point quad[4];
  real bends[4], shifts[4];
  quadFromXY(quadXY, quad);
  bendsFromArray(edgeBend, bends);
  shiftsFromArray(edgeShift, shifts);
  for(int edge = 0; edge < 4; ++edge) {
    Point handle = edgeHandlePoint(quad, bends, shifts, edge);
    handlesXY[2*edge] = float(handle.x);
    handlesXY[2*edge + 1] = float(handle.y);
  }
}

bool scanEdgeHandleFor(const float* quadXY, int edge, float x, float y, float* bend, float* shift)
{
  Point quad[4];
  quadFromXY(quadXY, quad);
  real edgeBend = 0, edgeShift = 0;
  if(!edgeHandleForPoint(quad, edge, Point(x, y), &edgeBend, &edgeShift))
    return false;
  *bend = float(edgeBend);
  *shift = float(edgeShift);
  return true;
}

// On the grid the set's filter is applied at once.  On the review it is only noted (the photo in hand takes it
//  when committed, and later photos too): the other pages are not on screen, so they follow afterwards
//  (applySetFilter) instead of costing a render each per click
void scanSetFilter(int filter)
{
  if(!scanSession || filter < SCAN_ORIGINAL || filter > SCAN_MONO)
    return;
  scanSession->model.filter = filter;
  if(scanSession->step == SCAN_GRID)
    applySetFilter();
  scanChanged();
}

// The pipette picks on the photo, so only on the review; the pages already in the set follow when the review
//  is left, as for a filter picked there.  Clearing works on the grid too, and applies at once.
bool scanSamplePaper(float x, float y, float* rgb, int* radius)
{
  if(!scanSession || scanSession->step != SCAN_CORNERS)
    return false;
  PaperColor sample = scanSession->model.samplePaper(x, y);
  if(!sample.picked)
    return false;
  std::copy(sample.rgb, sample.rgb + 3, rgb);
  *radius = scanSession->model.paperSampleRadius();
  return true;
}

bool scanPickPaper(float x, float y)
{
  if(!scanSession || scanSession->step != SCAN_CORNERS || !scanSession->model.pickPaper(x, y))
    return false;
  scanChanged();
  return true;
}

void scanClearPaper()
{
  if(!scanSession || !scanSession->model.paperColor.picked)
    return;
  scanSession->model.paperColor = PaperColor();
  if(scanSession->step == SCAN_GRID)
    applySetFilter();
  scanChanged();
}

void scanRotate(const int* indices, int count)
{
  if(!scanSession)
    return;
  ScanModel& model = scanSession->model;
  if(scanSession->step == SCAN_CORNERS) {
    // the one page being reviewed: only its turn count changes, the result is rendered when it is committed
    model.quarterTurns = (model.quarterTurns + 1) % 4;
    scanChanged();
    return;
  }
  for(int i = 0; i < count; ++i) {
    int index = indices[i];
    if(index >= 0 && index < int(model.pending.size()))
      model.restyle(index, model.pending[index].filter, model.pending[index].quarterTurns + 1,
          model.pending[index].paperColor);
  }
  scanChanged();
}

void scanBack()
{
  if(scanSession && scanSession->step == SCAN_CORNERS && !scanSession->model.pending.empty()) {
    writeScanReportJson();
    scanSession->model.dropPhoto();
    applySetFilter();  // a filter picked on the review is the set's
    showScanStep(SCAN_GRID);
  }
}

// the set into the document, as ScribbleApp::finishScan does after its dialog: pages after the current page
//  (insertScanPages) or images on it (insertImages), one undo step either way
static bool insertScanSet()
{
  ScribbleApp* app = ScribbleApp::app;
  ScribbleArea* area = activeArea();
  bool asPage = scanSession->asPage;
  std::vector<Image> scans = scanSession->model.takeResults();
  scanSession.reset();  // frees the photos before the pages go into the document
  scanChanged();
  if(app)
    app->pendingScan = false;  // a capture still out must not reopen a dialog when its photo turns up
  if(!app || !area || scans.empty())
    return false;
  if(asPage)
    app->insertScanPages(std::move(scans));
  else
    area->insertImages(std::move(scans));
  return true;
}

bool scanDone()
{
  if(!scanSession)
    return false;
  ScanModel& model = scanSession->model;
  if(scanSession->step == SCAN_CORNERS) {
    writeScanReportJson();
    if(model.commitCurrent()) {
      applySetFilter();  // a filter picked on the review is the set's
      showScanStep(SCAN_GRID);
    }
    return false;
  }
  if(scanSession->step == SCAN_GRID && !model.pending.empty())
    return insertScanSet();
  return false;
}

// the next photo comes back through ScribbleApp::finishScan -> receiveScanPhoto: from the file picker before
//  captureScan returns, later from the camera dialog's Capture or the mobile pickers.  The grid shows
//  meanwhile, so a cancelled capture leaves the set (and its "+") on screen.
static void captureNextScan()
{
  if(scanSession->step != SCAN_GRID)
    showScanStep(SCAN_GRID);
  ScribbleApp::app->captureScan();
}

void scanRetake()
{
  if(!scanSession || !ScribbleApp::app || scanSession->step != SCAN_CORNERS)
    return;
  writeScanReportJson();
  scanSession->model.retake();
  applySetFilter();
  captureNextScan();
}

void scanAddMore()
{
  if(!scanSession || !ScribbleApp::app)
    return;
  if(scanSession->step == SCAN_CORNERS)
    return;  // the photo in hand is reviewed first
  scanSession->model.replaceIndex = -1;  // a new page, not a cancelled Retake's
  captureNextScan();
}

void scanEditPending(int index)
{
  if(!scanSession || !scanSession->model.editPending(index))
    return;
  scanSession->freshDetection = false;  // its corners are the user's, not a detection
  scanSession->reportJson.clear();
  scanSession->photoRevision = nextScanPhotoRevision();
  showScanStep(SCAN_CORNERS);
}

void scanDiscard(const int* indices, int count)
{
  if(!scanSession)
    return;
  std::vector<char> selected(scanSession->model.pending.size(), 0);
  for(int i = 0; i < count; ++i) {
    if(indices[i] >= 0 && indices[i] < int(selected.size()))
      selected[indices[i]] = 1;
  }
  scanSession->model.discard(selected);
  showScanStep(SCAN_GRID);
}

void scanCancel()
{
  if(scanSession)
    writeScanReportJson();  // a report keeps the corners the user ended with
  scanSession.reset();
  cameraSession.reset();  // closes the device
  scanChanged();
  ++cameraRevision;
  if(ScribbleApp::app)
    ScribbleApp::app->pendingScan = false;
}

// --- the desktop camera

static void openCameraAt(int index)
{
  CameraSession& session = *cameraSession;
  session.camera.reset();  // release the old device first - some drivers allow only one open stream
  session.frame = Image(0, 0);
  session.current = index;
  if(index >= 0 && index < int(session.cameras.size()))
    session.camera = Camera::open(session.cameras[index]);
  ++cameraRevision;
}

void openCamera(std::vector<CameraInfo> cameras)
{
  cameraSession.reset(new CameraSession);
  cameraSession->cameras = std::move(cameras);
  openCameraAt(0);
}

bool cameraState(CameraState* out)
{
  if(!cameraSession)
    return false;
  out->open = true;
  out->cameraCount = int(cameraSession->cameras.size());
  out->current = cameraSession->current;
  out->frameRevision = cameraSession->frameRevision;
  out->frameWidth = cameraSession->frame.isNull() ? 0 : cameraSession->frame.width;
  out->frameHeight = cameraSession->frame.isNull() ? 0 : cameraSession->frame.height;
  return true;
}

int cameraName(int index, char* out, int maxLen)
{
  if(!cameraSession || index < 0 || index >= int(cameraSession->cameras.size()))
    return -1;
  return copyOut(cameraSession->cameras[index].name, out, maxLen);
}

int cameraMessage(char* out, int maxLen)
{
  if(!cameraSession)
    return -1;
  std::string message;
  if(cameraSession->frame.isNull()) {
    std::string error = cameraSession->camera ? cameraSession->camera->error() : std::string();
    message = error.empty() ? _("Starting camera...") : _(error.c_str());
  }
  return copyOut(message, out, maxLen);
}

bool cameraPoll()
{
  if(!cameraSession || !cameraSession->camera)
    return false;
  if(!cameraSession->camera->takeFrame(&cameraSession->frame))
    return false;
  ++cameraSession->frameRevision;
  return true;
}

bool cameraFrame(ThumbnailSink sink, void* context)
{
  return cameraSession && sinkImage(cameraSession->frame, sink, context);
}

void cameraSelect(int index)
{
  if(cameraSession && index != cameraSession->current)
    openCameraAt(index);
}

void cameraCapture()
{
  if(!cameraSession || cameraSession->frame.isNull())
    return;
  Image photo = std::move(cameraSession->frame);
  // the camera is closed before the scan dialog shows the photo, so its light goes off while cropping
  cameraSession.reset();
  ++cameraRevision;
  if(ScribbleApp::app)
    ScribbleApp::app->finishScan(std::move(photo), true);
}

void cameraChooseFile()
{
  cameraSession.reset();
  ++cameraRevision;
  if(ScribbleApp::app)
    ScribbleApp::app->pickImage();
}

void cameraCancel()
{
  cameraSession.reset();
  ++cameraRevision;
  if(ScribbleApp::app)
    ScribbleApp::app->pendingScan = false;
}

// --- Page Setup, Change Margin, Theme

void requestDialog(int kind)
{
  dialogKind = kind;
  ++dialogRevision;
}

int dialogRequest(unsigned int* revision)
{
  if(revision)
    *revision = dialogRevision;
  return dialogKind;
}

void clearDialogRequest()
{
  dialogKind = DIALOG_NONE;
}

static void setupFromProps(const PageProperties& props, ScribbleDoc* doc, PageSetupState* out)
{
  *out = PageSetupState();
  out->width = props.width;
  out->height = props.height;
  out->xRuling = props.xRuling;
  out->yRuling = props.yRuling;
  out->marginLeft = props.marginLeft;
  out->dotRadius = props.dotRadius;
  out->staff = props.staff;
  out->pageColor = props.color.argb();
  // no rule color means no ruling: a valid one, so a ruling entered here shows (as RulingDialog)
  out->ruleColor = (props.ruleColor == Color::INVALID_COLOR ? Color(Page::DEFAULT_RULE_COLOR) : props.ruleColor).argb();
  out->selectedPages = doc->numSelPages > 0;
  out->themeRuleColor = Color::fromArgb(doc->cfg->Int("ruleColor")).argb();
  int screenw = 0, screenh = 0;
  ScribbleApp::getScreenPageDims(&screenw, &screenh);
  out->screenWidth = screenw;
  out->screenHeight = screenh;
}

static PageProperties propsFromSetup(const PageSetupState* setup)
{
  PageProperties props;
  props.width = setup->width;
  props.height = setup->height;
  props.xRuling = setup->xRuling;
  props.yRuling = setup->yRuling;
  props.marginLeft = setup->marginLeft;
  props.dotRadius = setup->dotRadius;
  props.staff = setup->staff;
  props.color = Color::fromArgb(setup->pageColor);
  props.ruleColor = Color::fromArgb(setup->ruleColor);
  RulingDialog::finishProps(&props);
  return props;
}

bool pageSetupState(PageSetupState* out)
{
  ScribbleDoc* doc = activeDoc();
  ScribbleArea* area = activeArea();
  Page* page = area ? area->getCurrPage() : NULL;
  if(!doc || !page || !out)
    return false;
  setupFromProps(page->getProperties(), doc, out);
  out->customRuling = page->isCustomRuling;
  return true;
}

bool layoutSetupState(const char* layoutStr, PageSetupState* out)
{
  ScribbleDoc* doc = activeDoc();
  AddPageMenu::PageLayout layout;
  if(!doc || !out || !layoutStr)
    return false;
  // "" is the ugui "New layout" tile's start: the document's default layout
  if(!layoutStr[0])
    layout = AddPageMenu::defaultLayout(doc->cfg);
  else if(!AddPageMenu::layoutFromString(layoutStr, &layout))
    return false;
  setupFromProps(AddPageMenu::layoutToProps(layout, doc->cfg), doc, out);
  out->selectedPages = false;
  return true;
}

int pageSetupPresets(int which, char* out, int maxLen)
{
  std::string text;
  if(which == PRESETS_SIZES) {
    // RulingDialog's combo after Current and the two Screen entries, which the host makes from the state
    const char* names[] = {_("Letter"), _("Letter (landscape)"), _("A4"), _("A4 (landscape)")};
    for(int i = 0; i < 4; ++i)
      text += fstring("%s\t%d\t%d\n", names[i], RulingDialog::predefSizes[i + 3][0], RulingDialog::predefSizes[i + 3][1]);
  }
  else {
    for(int i = 1; i <= RulingDialog::STAFF_PRESET; ++i)
      text += fstring("%s\t%u\t%u\t%u\t%g\t%d\n", RulingDialog::presetName(i), RulingDialog::predefRulings[i][0],
          RulingDialog::predefRulings[i][1], RulingDialog::predefRulings[i][2], double(RulingDialog::predefDotRadii[i]),
          i == RulingDialog::STAFF_PRESET ? 1 : 0);
  }
  return copyOut(text, out, maxLen);
}

int pageSetupLayout(const PageSetupState* setup, char* out, int maxLen)
{
  if(!setup)
    return copyOut("", out, maxLen);
  return copyOut(AddPageMenu::layoutToString(AddPageMenu::layoutFromProps(propsFromSetup(setup))), out, maxLen);
}

bool pageSetupClips(const PageSetupState* setup, bool applyAll)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc || !setup)
    return false;
  PageProperties props = propsFromSetup(setup);
  return doc->doesClipStrokes(&props, applyAll);
}

bool applyPageSetup(const PageSetupState* setup, bool applyAll, bool docDefault, bool globalDefault)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc || !setup)
    return false;
  PageProperties props = propsFromSetup(setup);
  bool changed = doc->setPageProperties(&props, applyAll, docDefault, globalDefault);
  refreshAfterEdit(doc);
  return changed;
}

bool saveEditedLayout(const PageSetupState* setup, int customIdx, bool remove)
{
  if(!activeDoc() || !setup)
    return false;
  AddPageMenu::saveEditedLayout(propsFromSetup(setup), customIdx, remove);
  return true;
}

bool marginState(float* lines, float* maxLines)
{
  ScribbleArea* area = activeArea();
  Page* page = area ? area->getCurrPage() : NULL;
  if(!page)
    return false;
  PageProperties props = page->getProperties();
  if(props.yRuling <= 0 || props.marginLeft <= 0)
    return false;
  if(lines)
    *lines = props.marginLeft/props.yRuling;
  if(maxLines)
    *maxLines = MarginDialog::maxLines(props);
  return true;
}

bool applyMargin(float lines, bool snap)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc || !marginState(NULL, NULL))
    return false;
  MarginDialog::applyMargin(doc, lines, snap);
  refreshAfterEdit(doc);
  return true;
}

bool themeState(ThemeState* out)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc || !out)
    return false;
  PaletteRecipe recipe = doc->cfg->themeRecipe();
  out->count = paletteThemeCount();
  out->current = paletteThemeIndexOf(recipe);
  out->dark = recipe.paperL <= real(0.5);
  out->offPalette = doc->cfg->Bool("themeOffPalette");
  return true;
}

int themeName(int index, char* out, int maxLen)
{
  const PaletteTheme* theme = paletteThemeByIndex(index);
  return copyOut(theme ? theme->name : "", out, maxLen);
}

bool renderThemePreview(int index, bool dark, float boxWidth, float boxHeight, float pxPerUnit,
    ThumbnailSink sink, void* context)
{
  if(boxWidth <= 0 || boxHeight <= 0 || pxPerUnit <= 0)
    return false;
  std::string svg = ThemeDialog::previewSVG(index, dark, boxWidth, boxHeight);
  return !svg.empty() && renderSvgPreview(svg, boxWidth, boxHeight, pxPerUnit, NULL, sink, context);
}

bool applyTheme(int index, bool dark, bool applyPages, bool restyle, bool offPalette)
{
  ScribbleDoc* doc = activeDoc();
  if(!doc)
    return false;
  const PaletteTheme* theme = paletteThemeByIndex(index);
  PaletteRecipe recipe = theme ? paletteThemeRecipe(*theme, dark) : doc->cfg->themeRecipe();
  ThemeDialog::applyTheme(doc, recipe, applyPages, restyle, offPalette);
  refreshAfterEdit(doc);
  return true;
}

// --- Create Link

void openLinkDialog(ScribbleDoc* doc)
{
  linkSession.reset(new LinkModel(doc));
  ++linkRevision;
}

// the dialog's document is still the one being edited: a tab switch or close ends what it was opened on
static LinkModel* liveLinkSession()
{
  if(linkSession && linkSession->scribbleDoc != activeDoc())
    linkSession.reset();
  return linkSession.get();
}

bool linkState(LinkState* out)
{
  LinkModel* model = liveLinkSession();
  if(!model)
    return false;
  out->open = true;
  out->revision = linkRevision;
  out->colorArgb = model->color.isValid() ? model->color.argb() : Color::BLUE;
  out->type = model->type;
  out->outlineIndex = model->outlineIndex;
  out->outlineCount = int(model->outline.size());
  const std::vector<std::string>& docs = model->docChoices;
  out->docIndex = int(std::find(docs.begin(), docs.end(), model->targetDoc) - docs.begin());
  out->docCount = int(docs.size());
  out->page = model->targetPage;
  out->pageCount = model->targetPageCount;
  return true;
}

int linkOutlineEntry(int idx, char* titleOut, int maxLen, int* levelOut, int* pageOut)
{
  LinkModel* model = liveLinkSession();
  if(!model || idx < 0 || idx >= int(model->outline.size()))
    return -1;
  const OutlineEntry& entry = model->outline[idx];
  if(levelOut)
    *levelOut = entry.level;
  if(pageOut)
    *pageOut = entry.pagenum;
  return copyOut(entry.title, titleOut, maxLen);
}

int linkDocument(int idx, char* nameOut, int maxLen)
{
  LinkModel* model = liveLinkSession();
  if(!model || idx < 0 || idx >= int(model->docChoices.size()))
    return -1;
  const std::string& path = model->docChoices[idx];
  return copyOut(path.empty() ? std::string() : FSPath(path).baseName(), nameOut, maxLen);
}

int linkUrl(char* out, int maxLen)
{
  LinkModel* model = liveLinkSession();
  return model ? copyOut(model->url, out, maxLen) : 0;
}

int linkSelectDocument(int idx)
{
  LinkModel* model = liveLinkSession();
  if(!model || idx < 0 || idx >= int(model->docChoices.size()))
    return -1;
  return model->setTargetDoc(model->docChoices[idx]) ? model->targetPageCount : -1;
}

int linkAddDocument(const char* path)
{
  LinkModel* model = liveLinkSession();
  if(!model || !path || !path[0] || !FSPath(path).exists())
    return -1;
  if(!model->setTargetDoc(canonicalPath(FSPath(path))))
    return -1;
  const std::vector<std::string>& docs = model->docChoices;
  return int(std::find(docs.begin(), docs.end(), model->targetDoc) - docs.begin());
}

bool acceptLink(unsigned int argb, int type, int outlineIdx, int docIdx, int page, const char* url)
{
  LinkModel* model = liveLinkSession();
  if(!model)
    return true;  // nothing left to link: the dialog closes
  if(!activeArea() || !activeArea()->hasSelection()) {
    linkSession.reset();
    return true;
  }
  std::string doc = docIdx >= 0 && docIdx < int(model->docChoices.size()) ? model->docChoices[docIdx] : std::string();
  if(!model->apply(Color::fromArgb(argb), type, outlineIdx, doc, page, url ? url : ""))
    return false;
  linkSession.reset();
  return true;
}

void cancelLink()
{
  linkSession.reset();
}

void shutdown()
{
  linkSession.reset();
  Application::hostShutdown();
}

}  // namespace SumiHost
