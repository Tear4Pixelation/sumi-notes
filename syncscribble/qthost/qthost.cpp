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
#include "mainwindow.h"
#include "scribbleconfig.h"
#include "resources.h"
#include <algorithm>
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

void render(int x, int y, int width, int height, int fbHeight)
{
  Application::hostRender(x, y, width, height, fbHeight);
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

// FNV-1a over everything the host reads back
static void mix(unsigned long long& hash, unsigned long long value)
{
  for(int i = 0; i < 8; ++i) {
    hash ^= (value >> (i*8)) & 0xFF;
    hash *= 1099511628211ULL;
  }
}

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
  mix(hash, currentPage());
  mix(hash, pageCount());
  mix(hash, app->hostSelPopupOpen);
  mix(hash, app->hostSelPopupPasteOnly);
  mix(hash, std::hash<double>()(app->hostSelPopupPos.x) ^ std::hash<double>()(app->hostSelPopupPos.y));
  ScribbleArea* area = activeArea();
  mix(hash, area && area->hasSelection());
  mix(hash, notices.size());
  mix(hash, editorTabBar());
  // what the sidebar lists: outline(false) loads nothing (Sidebar::docState), the layer table serialized
  if(ScribbleDoc* doc = activeDoc()) {
    for(const OutlineEntry& entry : doc->outline(false)) {
      mix(hash, std::hash<std::string>()(entry.title));
      mix(hash, entry.level);
      mix(hash, entry.pagenum);
    }
    mix(hash, std::hash<std::string>()(doc->layers().serialize()));
    mix(hash, doc->currentLayer());
  }
  mix(hash, lightTheme());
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

// --- selection popup

bool selectionPopup(float* x, float* y, bool* pasteOnly)
{
  ScribbleApp* app = ScribbleApp::app;
  SvgGui* gui = Application::gui;
  if(!app || !gui || !app->hostSelPopupOpen)
    return false;
  // a selection cleared by anything but a canvas press (Escape, a tool switch, undo) takes the popup with it
  ScribbleArea* area = activeArea();
  if(!app->hostSelPopupPasteOnly && !(area && area->hasSelection())) {
    app->hostSelPopupOpen = false;
    return false;
  }
  // UI units to the canvas's logical pixels: the inverse of hostPointer's scaling
  *x = float(app->hostSelPopupPos.x/gui->inputScale);
  *y = float(app->hostSelPopupPos.y/gui->inputScale);
  *pasteOnly = app->hostSelPopupPasteOnly;
  return true;
}

void closeSelectionPopup()
{
  if(ScribbleApp::app)
    ScribbleApp::app->hostSelPopupOpen = false;
}

bool lightTheme()
{
  return ScribbleApp::cfg && ScribbleApp::cfg->Int("uiTheme") == 2;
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
  std::string info = std::string("Build ") + PPVALUE_TO_STRING(SCRIBBLE_REV_NUMBER) + ", " + __DATE__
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

static std::vector<OutlineEntry> listedOutline;

int outlineCount()
{
  ScribbleDoc* doc = activeDoc();
  listedOutline = doc ? doc->outline(true) : std::vector<OutlineEntry>();
  return int(listedOutline.size());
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

bool openDocument(const char* path)
{
  return ScribbleApp::app && ScribbleApp::app->openDocument(std::string(path));
}

void shutdown()
{
  Application::hostShutdown();
}

}  // namespace SumiHost
