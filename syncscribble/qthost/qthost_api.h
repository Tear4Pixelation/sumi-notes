#pragma once

// Boundary between the Qt Quick host (sumi-qt/) and the C++ core (docs/agent/qt-spike.md).
// Only plain types cross it: the Qt side includes no core, ugui or SDL header, so the two halves can be
//  built with different flags (the core: -fno-rtti -fno-exceptions, its own defines that change class
//  layouts) without an ODR mismatch.  Everything here runs on the one thread the core runs on - the host
//  uses Qt Quick's basic (single threaded) render loop for that reason.

namespace SumiHost {

enum PointerSource { SOURCE_MOUSE = 0, SOURCE_PEN = 1, SOURCE_ERASER = 2 };
// POINTER_CANCEL: the platform took the pointer away mid-gesture (QEvent::TouchCancel); the core reverts
//  what the gesture did, as for SDL's cancel (SVGGUI_FINGERCANCEL)
enum PointerEvent { POINTER_PRESS = 0, POINTER_MOVE = 1, POINTER_RELEASE = 2, POINTER_CANCEL = 3 };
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
// A pane is one ScribbleArea: 0, and 1 while the view is split (see "split view" below).
// draws every pane into the currently bound framebuffer (fbHeight device pixels high): pane i into
//  rects[4*i..4*i+3] = x, y, width, height device pixels, y down from the top - its item's place in the
//  window.  A pane the split does not show, or an empty rect, is skipped.
void render(const int* rects, int paneCount, int fbHeight);
// Each pane's framebuffer is kept between frames and a frame redraws only what the core marked dirty (as the
//  ugui app does), or nothing; this makes the next render() draw every pane in full - for a change the core
//  cannot mark.  A full redraw happens anyway on a new pane size, a tab switch or a night-mode change; nothing
//  calls this now (it used to follow every uiStateHash change, which redrew the page on every scroller step)
void invalidateCanvas();
// whether the next render() would draw anything (core dirt pending): the host asks for a frame after pumping
//  only then, so a core timer that changes nothing (the 5 s external modification check) does not render
bool canvasNeedsRender();
// after a frame: when the canvas wants another one although nothing asks - 0 next frame (a page image
//  uploading across frames), > 0 in that many ms (a pinch preview settling into a sharp frame), -1 never
int canvasFrameDelay();
// Called from any thread whenever an event is pushed to the core's queue (an SDL event watch): SvgGui's
//  timers and the background threads all post through it.  The host then pumps (pumpEvents) from its event
//  loop instead of polling the queue on a timer, so an idle app does not wake up
void setWakeHandler(void (*handler)(void* context), void* context);
// core side only: calls the wake handler (PLATFORM_WakeEventLoop, for events added without the watch)
void wakeHost();
// x, y in the pane item's logical (device independent) pixels; pressure 0..1 (1 for a mouse).  A press
//  makes the pane the active one (the one the toolbar, menus and every other call here act on).  tiltX,
//  tiltY: a pen's tilt in degrees as QTabletEvent's xTilt/yTilt (+ leaning right / toward the user), 0, 0
//  from a device without tilt - a tilted chisel's nib follows it (ScribblePen::TIP_TILT)
void pointer(int pane, int event, int source, float x, float y, float pressure, unsigned int buttons,
    float tiltX = 0, float tiltY = 0);
// The canvas scroller (ScribbleWidget::setScrollPosition): the pane's vertical scroll position, 0 at the top of
//  the content to 1 at the bottom, -1 when the content fits (no scroller), and the viewport's share of the
//  scrollable height (the handle's length).  False for a pane that is not shown.  Cheap: polled every frame.
bool paneScroll(int pane, float* position, float* extent);
// moves the pane's content so the scroller is at `position` (0..1; the drag of the scroller handle)
void setPaneScroll(int pane, float position);
// The OS cursor over a pane (ScribbleArea::hostCursorKind): CURSOR_ARROW, CURSOR_NONE (drawCursor Hide while
//  drawing, or Custom, which the core draws itself), CURSOR_PEN / CURSOR_ERASER (a dot or ring radiusPx big,
//  the ugui System cursors), CURSOR_PAN.  The core decides it on press, release and pointer motion.
enum { CURSOR_ARROW = 0, CURSOR_NONE = 1, CURSOR_PEN = 2, CURSOR_ERASER = 3, CURSOR_PAN = 4 };
int paneCursor(int pane, float* radiusPx);
// dx, dy in wheel notches (120 angle units = 1); the pane under the pointer, active or not
void wheel(int pane, float dx, float dy, bool ctrl, bool shift, float x, float y);
// One finger of a touch screen (not a pen: that is pointer() with SOURCE_PEN), x, y as for pointer().  Every
//  finger down goes through here, each with its own fingerId, until it lifts or is cancelled; the core keeps the
//  set and sends it on as SvgGui::sdlTouchEvent does for the ugui app - one finger as a plain finger event, two
//  or more (or any finger while the pen is down, or a cancel) as one MULTITOUCH event carrying all of them - so
//  pan / draw (singleTouchMode), pinch (multiTouchMode), the two and three finger taps, palm rejection
//  (diameter vs palmThreshold) and the touch-accept gate are ScribbleInput's.  The whole gesture must go to one
//  pane: the one its first finger landed on (or the pen's, while the pen is down).  pressure 0..1, 1 when the
//  screen has none; diameter is the contact's larger axis in logical px, 0 when unknown.
void touch(int pane, int event, long long fingerId, float x, float y, float pressure, float diameter);
// fingers currently down (the core's set; 0 once a gesture has ended)
int touchCount();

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
// the draw tool's thickness presets (always WidthPresets::COUNT, thin to thick); the one the pen is on, -1
//  for none.  Selecting one sets the pen's width, as a tap on the ugui row does.
int penWidthCount();
int penWidthSelected();
void selectPenWidth(int idx);

// --- the pen's quick settings (the ugui pen toolbar, pentoolbar.cpp): every setter goes through the
//  PenToolbar control it stands for, so storage is the ugui app's (docs/agent/pen-storage.md).  While the
//  pen toolbar is on a selection (penMode false) the width and colour setters edit the selection.
struct PenState {
  bool penMode;            // the toolbar is on a pen (PEN_MODE), not on a selection
  bool relative;           // the width is in line heights (Relative size)
  float width;             // in the pen's unit
  char widthText[32];      // the width as the ugui spin box shows it ("1.5", "4%")
  char widthLabel[32];     // "Width" or "% of line"
  float presetWidths[8];   // the presets in the pen's unit, penWidthCount() of them
  char presetTexts[8][32]; // ... as the spin box would show each
  int tip;                 // 0 flat, 1 round, 2 chisel
  int pressure;            // percent: how much thinner a light touch draws
  bool centerOffered;      // the marker or the tape: Center on Line applies
  bool centerOnLine;
  int centerOffset;        // percent, -100..100
  bool snapToGrid;
  bool drawLines;
  int dashStyle;           // ScribblePen::DASH_*
  int drawTool;            // ScribbleMode::DRAWTOOL_*: 0 pen, 1 highlighter, 2 laser (ephemeral), 3 tape
  bool tiltOffered;        // a chisel pen, and a stylus that reports tilt has been seen (config penReportsTilt)
  bool tiltNib;            // Tilt the chisel: the nib follows the stylus' tilt (ScribblePen::TIP_TILT)
  bool nibAngleOffered;    // a chisel pen: Custom angle applies (needs no tilt hardware)
  double nibAngle;         // the chisel's fixed nib angle, degrees in [0, 180), 90 upright (ScribblePen::nibAngle)
};
bool penState(PenState* out);
void pickPenSwatch(int idx);                  // a tap on a swatch
int addPenSwatch(unsigned int argb);          // appended (or the existing one picked); the pen takes it
void setPenSwatch(int idx, unsigned int argb);// replaced in place; the pen takes it
void deletePenSwatch(int idx);                // never the last one
void insertCurrentPenSwatch(int idx);         // the pen's colour after idx
void setPenColorPicked(unsigned int argb);    // the pen's colour as a picker sets it (snapped to the theme)
// the theme's colours on offer (the neutral, then each family's base): raw for a pick, and as the tool in
//  hand would draw each (the marker's highlighter variant) for showing; 0 without a theme
int penThemeColors(unsigned int* rawOut, unsigned int* shownOut, int maxCount);
// width setters: presetIdx >= 0 also redefines that preset (the pen is on it), as ugui's preset editor
void setPenWidth(float width, int presetIdx);
void setPenWidthText(const char* text, int presetIdx);
void stepPenWidth(int steps, int presetIdx);
void setPenWidthRelative(bool relative);
void setPenTip(int tip);
void setPenPressure(int percent);
void setPenCenterOnLine(bool on);
void setPenCenterOffset(int percent);
void setPenSnapToGrid(bool on);
void setPenDrawLines(bool on);
void setPenDashStyle(int style);
void setPenTiltNib(bool on);
void setPenNibAngle(double degrees);

// --- commands: every MainWindow Action by its name (createAction in mainwindow.cpp, e.g. "actionUndo",
//  "actionShape_box"), and the options rows' toggles, which are plain buttons there, as "toggle:<name>"
//  (eraseStroke, eraseRuled, eraseSwitchBack, selectTouching, selectSwitchBack, insSpaceSkipLines,
//  insSpaceSwitchBack, shapeHeadStart, shapeHeadEnd, shapeRounded).  Triggering runs what a click on its
//  ugui button runs.
enum ActionState { ACTION_EXISTS = 1, ACTION_ENABLED = 2, ACTION_CHECKED = 4, ACTION_ONCE = 8 };
bool triggerAction(const char* name);
int actionState(const char* name);
// translated title with '&' removed (actions only; a toggle has none); returns the length, 0 if unknown
int actionTitle(const char* name, char* out, int maxLen);
// what the ugui button shows on hover: the action's tooltip, else its title ('&' removed); 0 if unknown
int actionTooltip(const char* name, char* out, int maxLen);
// the keyboard shortcuts (MainWindow::shortcuts: the built-in ones and the user's shortcutKeys), by index:
//  the key in QKeySequence's syntax ("Ctrl+Shift+Left"; the strings date from Write's Qt days) and the
//  action it runs.  The host registers them itself - the core sees no keys.
int shortcutCount();
bool shortcutAt(int idx, char* keyOut, int keyMaxLen, char* actionOut, int actionMaxLen);
// the shortest shortcut of an action, for a menu's trailing text; 0 if it has none
int actionShortcut(const char* name, char* out, int maxLen);

// changes whenever anything the host shows from the core may have changed - action states, tabs, pen,
//  page, selection popup, pending notices - so the host re-reads only then
unsigned long long uiStateHash();
// the current page and its time range (the navigation bar), left out of uiStateHash: it changes on every step
//  while the scroller is dragged
unsigned long long pageStateHash();

// --- editor tabs (docs/agent/editor-tabs.md)
int tabCount();
int activeTab();  // -1 for an untitled document
int tabTitle(int idx, char* out, int maxLen);
int tabPath(int idx, char* out, int maxLen);  // the tab's file, full path
bool switchToTab(int idx);
bool closeTab(int idx);
// going to the library (the home screen) is a save point, as the ugui app's openDocument() -> maybeSave():
//  every shown document with a file that is modified is saved; an untitled one waits for Save As or quit
void saveShownDocuments();
bool moveTab(int from, int to);   // reorders the tabs; the order is saved (openTabs)
bool renameTab(int idx, const char* name);  // the tab's file is saved under the new name (ScribbleApp::renameTabToName)

// --- split view (docs/agent/qt-spike.md "Split view"): scribbleAreas[0] and [1], MainWindow::toggleSplitView.
//  Opened and toggled by the core's actions (actionSplitView, actionSplitH12/H21/V12/V21) through
//  triggerAction; these give the host the rest.
// 0 unsplit, else where the second pane is: 1 below (H12), 2 above (H21), 3 right (V12), 4 left (V21)
int splitLayout();
// 0 or 1 in the main window's split, 2 + slot for a document window's pane
int activePane();
// --- document windows (docs/agent/qt-spike.md "Multiple windows"): a window of its own showing one tab, its
//  pane 2 + slot in render(), pointer() and the rest.  The core's side is ScribbleApp::openWindowArea.
static constexpr int MAX_WINDOWS = 6;
static constexpr int MAX_PANES = 2 + MAX_WINDOWS;  // render()'s rects: the split's two, then the windows'
// opens tab `tabIdx` in a new window's area, making it the active pane: the slot, or -1
int openWindow(int tabIdx);
// the window was closed: its document goes back to its tab (saved, unless another pane shows it)
void closeWindow(int slot);
// the tab a window shows, -1 an untitled document (about to close: its tab was closed), -2 not open
int windowTab(int slot);
void activatePane(int pane);  // as a press in it does, without the press
// the tab a pane shows, -1 for an untitled document or a pane not shown
int paneTab(int pane);
// a fresh second pane offers "This Document" / "Open Document" before it shows anything (MainWindow's
//  split placeholder); dismissing it keeps the document it already shows
bool splitPlaceholderShown();
void dismissSplitPlaceholder();
// closes one half: 1 as the toggle does, 0 moves the second pane's document and view into the first
bool closePane(int pane);
// which edge of a width x height pane a tab dropped at x, y opens the second pane on (DropEdge: 0 left,
//  1 right, 2 top, 3 bottom), as the ugui drop decides it
int tabDropEdge(float width, float height, float x, float y);
// a tab dropped on a pane: split, it replaces what the pane shows; unsplit, the second pane opens at
//  `edge` showing it (ScribbleApp::dropTabOnArea)
bool dropTab(int tabIdx, int pane, int edge);

// --- page position of the active pane, 1-based page
int currentPage();
int pageCount();

// --- the navigation bar (the ugui status bar, MainWindow::createScribbleAreaWidget): what its buttons do
//  that no Action does.  Back/forward, previous/next page and Reset Zoom are Actions (actionPrevious_View,
//  actionNext_View, action_Previous_Page, action_Next_Page, actionReset_Zoom).
// the status bar's Last Page button: ID_LASTPAGE (a jump, so Back returns from it)
void goToLastPage();
// the active pane's zoom, 1 = 100%; mixed into uiStateHash
float zoomLevel();
// the "Fit" hint: a pinch, Ctrl+wheel or zoom button drag is in progress and ending it now would snap to fit width (ScribbleView::fitHintShown)
bool fitHint();
// how many haptic-worthy core events (a shape snapping, an angle snap) have happened; the host ticks once for
//  each increase.  Counts whether or not haptics are enabled - that is the host's setting
unsigned long long hapticTicks();
// --- the shape bar (docs/agent/shapes.md "Shape bar"; qt-spike.md "Shape bar"): a multi-point shape
//  (polyline, curve: ShapeDef gesture SHAPEGESTURE_MULTIPOINT) being placed in the active pane, which
//  outlives one press (ScribbleArea::shapeInProgress).  Not in uiStateHash: the host compares this alone
//  (SumiCanvas::shapeProgressChanged).  Nothing here changes while the pointer moves - the points' positions
//  are left out - so a drag of the last point re-reads nothing.
struct ShapeProgressState {
  int shapeId;           // ShapeId (shape.h): 3 polyline, 4 curve
  int pointCount;        // points placed so far (a closed shape needs 3)
  bool closed;           // SHAPEFLAG_CLOSED: closed shapes draw no arrowheads
  bool headStart;
  bool headEnd;
  bool rounded;
  bool allowsHeads;      // ShapeDef::allowsHeads / allowsRounding, as the options row's toggles
  bool allowsRounding;
  bool hasTightness;     // the curve's fit (ShapeParams::tightness)
  float tightness;       // 0 loosest (B-spline) .. 1 through every point
};
bool shapeProgress(ShapeProgressState* out);  // false when no shape is being placed
// heads and rounding also arm the next shape, as the options row's toggles do (ScribbleMode::shapeFlags);
//  closing and the fit are this shape's only (the fit's default for new curves is the shapeCurveTightness
//  setting)
void setShapeProgressHead(bool start, bool on);
void setShapeProgressRounded(bool on);
void setShapeProgressClosed(bool on);
void setShapeProgressTightness(float tightness);
// Done: commits the shape as tapping its last point does (finishShape(true): one undo step, left selected
//  for editing with shapeEditAfterDraw).  Cancel: the shape goes, no undo step
void finishShapeProgress();
void cancelShapeProgress();

// the zoom button's tap: ScribbleArea::zoomFitWidth, the same fit width the snap gives
void zoomFitWidth();
// cfg MIN_ZOOM / MAX_ZOOM, which the zoom field clamps to
float minZoom();
float maxZoom();
// ScribbleArea::zoomCenter about the view's centre, clamped to the range: the end of the zoom button's drag
//  (snap true, as ugui snaps on release) and a typed percent (never snapped, so a deliberate 105% is not
//  pulled to fit width).  Takes the fit hint down
void setZoom(float zoom, bool snap);
// the zoom button's drag, each step: setZoom(zoom, false) that keeps the fit hint up to date
void dragZoom(float zoom);
// the status bar's time range (ugui's clock button and label, MainWindow::timeRangeText): the active pane's
//  selection's first and last stroke times, else its page's, plus page size and stroke counts when
//  displayTimeRange is 2; 0 (empty) while displayTimeRange is 0 or there are no timestamps.  Mixed into
//  uiStateHash.
int timeRangeText(char* out, int maxLen);
// the clock button: displayTimeRange on/off, or 2 (detailed; ugui's Shift+click) - MainWindow::toggleTimeRange
void toggleTimeRange(bool detailed);

// --- the selection popup: x, y is the corner it is anchored at, in canvas logical pixels.  For a selection
//  (strokes or pages) it is up whenever the selection exists, is not being manipulated (drawn, dragged,
//  scaled, rotated) and popupToolbar is on; x, y follow the selection through pans, zooms and moves, placed
//  where ScribbleApp::showSelToolbar last put it.  pasteOnly: a tap on empty space offering only Paste,
//  which closes on the next press on the canvas, or when the host closes it (closeSelectionPopup touches
//  nothing else).
bool selectionPopup(float* x, float* y, bool* pasteOnly);
void closeSelectionPopup();
// what the popup offers for the selection it is open on (ugui's MainWindow::refreshSelPopup).  The pen
//  toolbar is put on the selection when the popup opens, so while it is open penWidthSelected/
//  selectPenWidth are the selection's width, and the setters below edit the selection (each its own undo
//  step, as the ugui popup's controls)
struct SelectionState {
  bool hasInk;          // anything selected (an empty selection gesture offers Screenshot and Paste)
  bool pasteIntoArea;   // an area marked with nothing in it, and something to paste there (actionTapPaste)
  bool inkStyle;        // the selection takes a color, width and line style (the toolbar is on it)
  bool image;           // one image selected: Edit Image
  bool smartScaleOn;    // Resize Handwriting on: Skip Lines shows
  int layerId;          // the one layer holding all of it, -1 for several
  int layerCount;       // Move to Layer needs another layer
  unsigned int color;   // ARGB of the selection
  int dashStyle;        // ScribblePen::DASH_*: 0 solid, 1 dashed, 2 dotted, -1 mixed
};
bool selectionState(SelectionState* out);
void setSelectionColor(unsigned int argb);   // snapped to the theme like a swatch pick
void setSelectionDashStyle(int style);
// the selection popup's typed width (ugui's createSingleWidth spin, selectionOnly): the pen toolbar's width
//  parsing and steps, applied only while the toolbar is on the selection - a commit arriving after the
//  selection went must never become the pen's width
void setSelectionWidthText(const char* text);
void stepSelectionWidth(int steps);
bool moveSelectionToLayer(int layerId);

// --- the Paper Patch (ruling region) panel (docs/agent/ruling-regions.md, MainWindow::buildRegionPanel):
//  the selected region and what its panel shows.  The frame and handles stay core-drawn in the canvas;
//  only the panel is the host's.  rectOut (4: left, top, right, bottom) is the region's outline's bounds
//  and viewOut (4) the canvas view, in canvas logical pixels.  false when no region is selected.
enum RegionKind { REGION_KIND_LINED = 0, REGION_KIND_SQUARED, REGION_KIND_DOTTED, REGION_KIND_STAFF,
    REGION_KIND_AXES, REGION_KIND_COUNT };
struct RegionState {
  float rect[4];
  float view[4];
  int kind;          // RegionKind
  float spacing;     // yRuling: a line pitch, or a whole staff band for music
  float sliderPos;   // where the spacing slider stands, 0..1 (logarithmic, its range depends on staff)
  bool opaque;       // "Background": covers what is behind the patch with plain paper
  bool outline;
  bool angled;       // angle != 0, so Level has something to do
  bool sliding;      // a spacing drag is under way (previewed, not yet recorded)
  bool keptMarks;    // Uneven is off but the patch keeps its line marks (setRegionUneven(true) restores them)
};
bool selectedRegion(RegionState* stateOut);
// translated title of a kind (the kind menu's items, the panel's kind button)
int regionKindTitle(int kind, char* out, int maxLen);
// each does what the ugui panel's control does, through the same MainWindow functions, so undo and live
//  update behave the same: a kind pick, Background and Outline toggles, Level and Delete are one undo step
//  each; a spacing drag previews every step and is recorded as one step by endRegionSlide()
void setRegionKind(int kind);
float slideRegionSpacing(float sliderPos);  // returns the spacing now shown
void endRegionSlide();
void toggleRegionOpaque();
void toggleRegionOutline();
void levelRegion();
void deleteRegion();
// Uneven lines (ruling-regions.md, "Uneven Paper Patch"; MainWindow::selRegionMarks): the selected patch's
//  left edge in canvas logical pixels (edgeOut 4: top x, y, bottom x, y - tilted with the patch) and its line
//  marks and lines (marks plus filled gaps) as fractions 0..1 down that edge.  Returns the number of marks,
//  or -1 when no patch is selected; at most maxMarks / maxLines are written, *lineCountOut gets the total.
int regionLineMarks(float* edgeOut, float* marksOut, int maxMarks, float* linesOut, int maxLines, int* lineCountOut);
// a mark drag: each step previews from the drag's start, the end records it as one undo step
void previewRegionLineMarks(const float* fractions, int count);
void endRegionLineMarks();
// a mark added or removed (the whole new list): one undo step
void setRegionLineMarks(const float* fractions, int count);
// the panel's Uneven toggle (MainWindow::setSelRegionUneven): off keeps the marks with the patch and rules it
//  evenly, on restores the kept marks; one undo step each, none when there is nothing to move
void setRegionUneven(bool on);
// Detect lines: marks from the scan behind the patch, one undo step; returns how many lines were found
//  (0: none, the patch unchanged) and posts a status saying so
int detectRegionLines();

// --- the History panel (docs/agent/history-panel.md, ugui's ButtonDragTimeline): the active document's undo
//  steps either side of now, and a step in either lane through the same MainWindow functions as ugui's
//  panel.  Each returns the part of delta that could not be applied (negative = into the past: undo, or
//  one more recent stroke selected).  recentSelectStep(0) ends a select gesture: the selection's popup
void historyRange(int* back, int* fwd);
int historyStep(int delta);
int recentSelectStep(int delta);

// --- notices: things the core would have shown in a ugui window the host has no version of yet (a modal
//  ugui dialog, or a message box asked while the host could not show one).  postNotice is the core's side.
void postNotice(const char* text);
int takeNotice(char* out, int maxLen);  // 0 when there is none
// status messages the ugui app shows in its notify bar (ScribbleApp::showNotify: "Connected as ... to
//  whiteboard ...", import errors), shown as they are
void postStatus(const char* text);
int takeStatus(char* out, int maxLen);  // 0 when there is none

// --- message boxes (ScribbleApp::messageBox: confirmations and errors), shown by the host.  Every caller
//  needs its answer before it goes on (maybeSave returns whether to proceed), so the handler returns it:
//  the index of the button pressed, MESSAGE_DISMISSED (Escape; the caller gets "", which every caller takes
//  as its safe answer: Cancel, Keep Both, Skip) or MESSAGE_NOT_SHOWN when it cannot ask now (the core then
//  posts a notice).  type is ScribbleApp::MessageType: 0 Info, 1 Question, 2 Warning, 3 Error.  buttons are
//  in the core's order: the first is the default (Enter), the last the ugui dialog's cancel button.
//  A handler that waits runs an event loop inside a core call: while it does, the host must not call into
//  the core except to render (no input, no pumpEvents, no commands) - see SumiCanvas::askMessageBox.
enum { MESSAGE_DISMISSED = -1, MESSAGE_NOT_SHOWN = -2 };
enum MessageType { MESSAGE_INFO = 0, MESSAGE_QUESTION, MESSAGE_WARNING, MESSAGE_ERROR };
typedef int (*MessageBoxHandler)(void* context, int type, const char* title, const char* message,
    const char* const* buttons, int buttonCount);
void setMessageBoxHandler(MessageBoxHandler handler, void* context);
// the core's side: MESSAGE_NOT_SHOWN with no handler set
int askMessageBox(int type, const char* title, const char* message, const char* const* buttons, int buttonCount);
// the questions the core asks once at start-up (library migration, default page size).  The host calls it
//  once it can show a dialog: init() runs inside the first frame's render, where nothing can wait
void runStartupPrompts();
// the window gained or lost focus: as the ugui app on SDL_WINDOWEVENT_FOCUS_GAINED/LOST, an active window
//  checks for documents changed on disk (ScribbleApp::checkExtModified) at once and every 5 seconds
void windowActivated(bool active);
// the app is leaving the foreground (iOS/Android: inactive or suspended): saves every modified document, as the
//  ugui app on SDL_APP_WILLENTERBACKGROUND.  Must run before the platform callback returns (iOS may kill the app)
void appSuspending();
// in the background no GL may be touched (iOS kills an app that draws there): Application::isSuspended
void setSuspended(bool suspended);
// the window's close button and Exit (Ctrl+Q): what the ugui app's maybeQuit() does - named documents are
//  saved without asking (unless savePrompt), an untitled modified one asks Save/Discard/Cancel.  True: quit.
//  A signal (SIGTERM) does not ask; shutdown() then saves everything as appSuspending() does
bool requestQuit();

// the app's UI theme (Preferences): true for light.  uiTheme 0 follows the system, which the host reports
//  through setSystemLightTheme (QStyleHints::colorScheme); a change re-applies the canvas fill
bool lightTheme();
void setSystemLightTheme(bool light);
// what the canvas shows around the pages in each UI theme (0xRRGGBB): the host's scheme, in place of the ugui
//  build's fixed greys.  Both at once, because Invert Colors takes the dark one whatever the theme is.  May be
//  called before init(); later a change redraws every pane.  View only: exports and thumbnails never draw it
void setCanvasBackground(unsigned int darkRgb, unsigned int lightRgb);
// the expand button the canvas draws on a page with a hidden end (collapsePageCue 4), 0xRRGGBB, in the theme
//  shown now.  As setCanvasBackground()
void setCollapseButtonColors(unsigned int containerRgb, unsigned int iconRgb);
// a device that comes with a pen (iPad): one finger scrolls from the first launch rather than drawing until
//  the pen is first seen - what the core's own pen detection does (ScribbleInput, penType), done up front.
//  Nothing once a pen was detected or the user's choice is stored
void assumePenDevice();
// the eraser's size presets (the ugui eraser row's three, MainWindow::ERASER_RADII; config eraserWidth)
int eraserWidthCount();
float eraserWidthRadius(int idx);  // screen units
int eraserWidth();
void setEraserWidth(int idx);
// the top tab bar setting (docs/agent/top-tab-bar.md): true when documents show as tabs in the editor's bar
bool editorTabBar();

// an int config value, for UI state the Qt side keeps where the ugui UI keeps it (sidebarVisible, ...)
int configInt(const char* name, int fallback);
void setConfigInt(const char* name, int value);

// --- Settings (docs/agent/qt-spike.md, "Settings"): the Preferences dialog's data ---
// prefInfoXml is res_ui.cpp's prefInfoXML, the <pref> list the ugui dialog is built from; a pref whose
//  exclude names platformName() or platformType() is not offered.
const char* prefInfoXml();
const char* platformName();
const char* platformType();
// typed reads of the global config; a name the config does not have reads as the fallback
float configFloat(const char* name, float fallback);
int configString(const char* name, char* out, int maxLen);
// the value a fresh config has (ScribbleConfig::init), for a setting's Reset; NAN if it is not a number
float configDefault(const char* name);
// writes a pref and applies it at once, as the ugui tool popups do (ScribbleApp::applyConfigChanges):
//  there is no Save.  False when the config has no such key of that type.
bool setPrefInt(const char* name, int value);
bool setPrefFloat(const char* name, float value);
bool setPrefString(const char* name, const char* value);
// highlighter opacity (percent) while its slider is dragged: drawn at once, nothing stored or reloaded; the
//  release writes it with setPrefInt("highlighterOpacity")
void previewHighlighterOpacity(int percent);
// the Default page size choices (ScribbleApp::pageSizePresets); a pick sets pageWidth and pageHeight
int pageSizePresetCount();
int pageSizePresetTitle(int idx, char* out, int maxLen);
int pageSizePresetWidth(int idx);
int pageSizePresetHeight(int idx);
// the Advanced page's buttons: Reset Preferences (every pref back to its default) and Clear Doc. Config.
void resetPrefs();
void clearDocPrefs();
// "Sumi 3 · Build <rev>, <date>" for the About section (the ugui About box's version and build ID)
int buildInfo(char* out, int maxLen);
// opening Settings: the ugui openPreferences() warning when the config cannot be saved (disableConfigSave,
//  e.g. some prefs set on the command line), as a message box
void preferencesOpened();
// the title button's Recent Documents (ScribbleApp::recentDocs), one path per line, newest first, without
//  the active document and files that are gone; openRecentDocument is ScribbleApp::openRecentFile
int recentDocuments(char* out, int maxLen);
bool openRecentDocument(const char* path);
// the app's translation of an English UI text (resources.cpp _(), keyed by the English text)
int translate(const char* text, char* out, int maxLen);
// opens the help document (ScribbleApp::openHelp), the About page's Help
bool openHelp();
// any config key as text, for the Advanced page's config editor (the ugui dialog's Config Edit): -1 when
//  the config has no such key.  setConfigValue parses the text by the key's type and applies it.
int configValueText(const char* name, char* out, int maxLen);
bool setConfigValue(const char* name, const char* value);

// --- the home screen (docs/agent/qt-spike.md, "Home screen"): the library's documents and tag tree ---
// The ugui browser (TagDocList) is widgets; this is the same data for the Qt UI: every document under the
//  library root (ignoring folders, as TagDocList does), its tags from the .write-tags cache by mtime, and
//  the tag tree.  libraryScan() rereads both; the others read entry `idx` of the last scan.  -1: no library.
int libraryScan();
int libraryDocPath(int idx, char* out, int maxLen);
int libraryDocTags(int idx, char* out, int maxLen);   // the document's own tag ids, comma-separated
long long libraryDocModified(int idx);                 // seconds since the epoch
unsigned int libraryDocCover(int idx);                 // ARGB seed, 0 for no cover (docs/agent/document-library.md)
unsigned int libraryDocCoverBand(int idx);             // the band derived from it (Cover::bandColor)
// the tag tree, depth first in sibling order
int libraryTagCount();
int libraryTagId(int idx, char* out, int maxLen);
int libraryTagName(int idx, char* out, int maxLen);
int libraryTagDepth(int idx);
int libraryTagChildCount(int idx);
// a document's saved thumbnail as RGBA (straight alpha, rows packed), handed to `sink`; false if it has none
typedef void (*ThumbnailSink)(int width, int height, const unsigned char* rgba, void* context);
bool documentThumbnail(const char* path, ThumbnailSink sink, void* context);
// a new document in the library root named `name`, with these tags, opened; false if the name is taken
bool createLibraryDocument(const char* name, const char* tagIds);
// the library's FAB menu (TagDocList's Import and Open Whiteboard): each import writes into the library and
//  returns the document to open, or 0 when there is none (several imported, or an error, already reported)
bool pdfImportAvailable();
int importPdf(const char* pdfPath, char* out, int maxLen);
int importNoteful(const char* path, char* out, int maxLen);
bool setLibraryDocumentTags(const char* path, const char* tagIds);  // comma-separated ids
bool renameLibraryDocument(const char* path, const char* newName);  // keeps the extension
bool deleteLibraryDocument(const char* path);                       // permanently, as TagDocList's Delete
// tags: a new one (its id into out), a new name
int addLibraryTag(const char* name, const char* parentId, char* out, int maxLen);
bool renameLibraryTag(const char* id, const char* name);
// a card's Change Cover (TagDocList::changeCover's write): ARGB seed, 0 for no cover
bool setLibraryDocumentCover(const char* path, unsigned int argb);
// the tag menu's Delete (TagDocList::deleteTagWithUndo; the questions are the UI's, as in the ugui menu):
//  how many documents would drop out of the parent's listing (docsWithTag: carrying the tag, or with subtree
//  a tag below it, and not the parent) - the "Tag <parent> / Remove Tag" question is asked only for those;
//  the delete itself, keeping the subtags (moved up to the parent) unless deleteChildren, and with retagDocs
//  those documents tagged with the parent instead.  Page tags of the deleted tags come off their pages.
int libraryDocsWithTagCount(const char* id, bool subtree);
bool deleteLibraryTag(const char* id, bool deleteChildren, bool retagDocs);
// the last tag delete undone (TagDocList::undoTagDelete), and the name of the tag it would bring back, ""
//  when there is nothing to undo.  One step, kept for the session as the ugui undo button keeps it.
bool undoLibraryTagDelete();
int libraryTagUndoLabel(char* out, int maxLen);

// --- paper layouts (docs/agent/qt-spike.md "Paper previews"; docs/agent/paper.md "Page layouts") ---
// A layout crosses as its config string, "xruling,yruling,margin,dotradius,width,height[,staff]"
//  (AddPageMenu::layoutToString).  The chooser's entries, one per line as
//  "category\tlabel\tlayout\tdescription\tcustomIdx": view LAYOUTS_RECENT is the Add Page popup's first row
//  (Same as previous, Default, the recent layouts; empty without a document), LAYOUTS_GRID its full grid
//  (built-ins by category with the Margin line option applied, then the custom layouts).
enum LayoutView { LAYOUTS_RECENT = 0, LAYOUTS_GRID = 1 };
int pageLayoutList(int view, char* out, int maxLen);
// A preview drawn by the core's own preview renderer (the ugui tiles' rulingSVG), boxWidth x boxHeight UI
//  units at pxPerUnit device pixels per unit, RGBA (straight alpha) to `sink`.  PREVIEW_TILE is a chooser
//  tile's two halves (the whole page, then a window at 1:1 at the canvas' zoom), PREVIEW_PAGE the whole
//  page fitted (Create Notebook's Pages tile).  Colors: the active document's paper and rules, drawn through
//  the canvas' night mode map, with forActiveDoc; the app config's otherwise (a new notebook).
//  PREVIEW_LENS is the whole page with the ruling dialog's magnifier (the ruling at its size on screen).
//  pageArgb/ruleArgb, when not 0, replace the paper and rule colors (Page Setup's current page, its Advanced
//  colors, the margin dialog's page).
enum PreviewKind { PREVIEW_PAGE = 0, PREVIEW_TILE = 1, PREVIEW_LENS = 2 };
bool renderPaperPreview(const char* layout, int kind, bool forActiveDoc, float boxWidth, float boxHeight,
    float pxPerUnit, ThumbnailSink sink, void* context, unsigned int pageArgb = 0, unsigned int ruleArgb = 0);
// changes when a preview drawn now would differ: paper/rule colors, page size, zoom (the 1:1 half), night
//  mode, the document - the host puts it in the image URL
unsigned long long paperPreviewRevision();
// what a tap on an Add Page tile does: a page with this layout after the current one, one undo step,
//  remembered for the recent row
bool addPageWithLayout(const char* layout);
// Convert to Subpage (ruling-regions.md) once its chooser (DIALOG_CONVERT_SUBPAGE) picked the new page's
//  layout: what the ugui chooseLayout's pick does - remembered for the recent row, then
//  ScribbleDoc::convertToSubpage on the current page, one undo step
bool convertToSubpageWithLayout(const char* layout);
// the Margin line option of the grid (layoutMarginLine)
bool layoutMarginLine();
void setLayoutMarginLine(bool on);

// --- Create Notebook (CreateNotebookDialog, docs/agent/document-library.md) ---
// what the dialog starts from: TagDocList's suggested name (newDocTitleFmt's date), the remembered cover
//  (newDocCover, newDocCoverColor or the default seed) and layout (newDocLayout or the default layout)
int newNotebookName(char* out, int maxLen);
bool newNotebookCoverOn();
unsigned int newNotebookCoverSeed();
int newNotebookLayout(char* out, int maxLen);
// the cover swatches (Cover::presetSeeds) and the band a seed gets (Cover::bandColor), ARGB
int coverPresetCount();
unsigned int coverPreset(int idx);
unsigned int coverBand(unsigned int seed);
// creates `name` in the library root as TagDocList::newDoc + ScribbleApp::applyNewDocChoices do: the layout
//  as document default and first page, the cover (none unless coverOn), the tags; opened and saved.  The
//  choices are remembered for the next notebook.  False if the name is empty or taken.
bool createNotebook(const char* name, const char* tagIds, bool coverOn, unsigned int coverSeed,
    const char* layout);

// --- the sidebar's lists (docs/agent/sidebar.md), of the active document ---
// The outline: outlineCount() rebuilds the list and the others read entry `idx` of it.  Levels are the displayed
//  (normalized) ones.  It never loads a page (that blocked for seconds in a long notebook): entries of pages not
//  read yet are missing until loadOutlineStep() has gone through them.
int outlineCount();
bool outlineComplete();             // every page's entry is known
// reads pages not read yet for about budgetMs (at least one page), or nothing while the canvas is in use;
//  true when all are known
bool loadOutlineStep(int budgetMs);
// the canvas is not being drawn on, scrolled or zoomed: a moment for work that would hold up a frame
bool restingForIdleWork();
int outlineTitle(int idx, char* out, int maxLen);
int outlineLevel(int idx);
int outlinePage(int idx);
void jumpToPage(int pagenum);
// add or rename the entry on a page (renaming keeps the page's stored level); an empty title does nothing
bool setOutlineTitle(int pagenum, const char* title);
bool removeOutlineEntry(int pagenum);
bool outlineToTopLevel(int pagenum);
// ScribbleDoc::nestOutlineEntry: the entry on `pagenum`, with its children, becomes the last child of the
//  entry on `parentPage` (its pages move with it); OUTLINE_OUTDENT (-2) takes it one level out instead
bool nestOutline(int pagenum, int parentPage);
// Layers, in z-order bottom first (the sidebar shows them top first).  `idx` is the z-index.
int layerCount();
int layerId(int idx);
int layerName(int idx, char* out, int maxLen);
bool layerLocked(int idx);
bool layerHidden(int idx);
int currentLayerId();
bool setCurrentLayer(int id);
int addLayer();
bool removeLayer(int id);
bool renameLayer(int id, const char* name);
bool setLayerLocked(int id, bool locked);
bool setLayerHidden(int id, bool hidden);
bool moveLayer(int fromIdx, int toIdx);
// Pages (docs/agent/page-management.md, the ugui sidebar's Pages view), 0-based pages of the active document.
//  A page is known by its uid (Page::uid: unique for the process, a moved page is a clone with a new one)
//  and its revision (Page::revision: bumped by every change, never reset), so a thumbnail is cached by both.
struct PageInfo {
  unsigned int uid;
  unsigned int revision;
  float width;              // page size in page units: the thumbnail's proportions
  float height;
  unsigned int paperColor;  // ARGB, for the placeholder shown until the thumbnail is drawn
};
bool pageInfo(int pagenum, PageInfo* out);
// the page drawn `widthPx` wide at its proportions (ScribbleDoc::renderPageThumbnail: no selection styling,
//  no drop shadow; loads the page), RGBA to `sink`; false if no page of the active document has this uid
bool renderPageThumbnail(unsigned int uid, int widthPx, ThumbnailSink sink, void* context);
// ScribbleDoc::movePages: the pages follow page `after` (-1: to the front) in document order, one undo step;
//  false when refused (after is one of them, out of range, or nothing moves).  destOut: the block's first page
bool movePages(const int* pages, int count, int after, int* destOut);
// ScribbleDoc::duplicatePages: a full copy of each page right after it, one undo step; destOut: the first copy
bool duplicatePages(const int* pages, int count, int* destOut);
// ScribbleDoc::deletePageList: one undo step; a document losing every page keeps one blank page
bool deletePages(const int* pages, int count);
// the exports of the Pages view's bar, written to a path the host picked (ScribbleApp::writePDF,
//  savePagesDocument, writePagesPNG - what its save dialogs call): PDF; a Sumi document (svgz); one PNG per
//  page (several as name-N.png beside the path)
enum PagesExportKind { EXPORT_PDF = 0, EXPORT_DOCUMENT = 1, EXPORT_PNG = 2 };
bool exportPages(int kind, const int* pages, int count, const char* path);
// the suggested file name for such an export, no extension (ScribbleApp::pagesExportName)
int pagesExportName(const int* pages, int count, char* out, int maxLen);

// --- tags of the open notebook and its pages: the editor's tag button (docs/agent/page-tags.md, the ugui
//  TagMenu in tagmenu.cpp, whose calls these are)
// the library's tag tree, depth first in sibling order, one tag per line as "id\tdepth\tname", read fresh
//  from .write-tags (the browser may have changed it since the last look), as TagMenu reads it at each open
int tagTree(char* out, int maxLen);
// the active document's own tags (comma-separated ids) and setting them: Whole Notebook, applied at each
//  tick (ScribbleDoc::setDocTags; not undoable, like the layer choice)
int notebookTags(char* out, int maxLen);
bool setNotebookTags(const char* tagIds);
// the tag ids a page carries (0-based page of the active document), comma-separated
int pageTags(int pagenum, char* out, int maxLen);
// This Page's Done (TagMenu::State::done): removeIds come off the page as one undo step
//  (ScribbleDoc::removePageTags), placeIds ride on the pointer until a press places them
//  (ScribbleArea::startTagPlacement), with a to-do box when todo
bool tagPage(int pagenum, const char* removeIds, const char* placeIds, bool todo);
// tags riding on the pointer, 0 for none (the "Place your tag" hint shows while there are some)
int pendingTagCount();
void cancelTagPlacement();

// --- the crop dialog (docs/agent/screenshot.md; qt-spike.md "Crop dialog"): the selection popup's Screenshot
//  and Edit Image open it where ugui opens ImageCropDialog.  The core holds the pixels and the result; the
//  host shows the image (cropImage), lets the user shape the crop, and hands the shape back to finishCrop,
//  which runs what ImageCropDialog's accept runs (one undo step, the original kept in __croporig).
//  Shapes are in pixels of the image: a rectangle (left, top, right, bottom) or polygon points (x, y pairs).
enum CropKind { CROP_NONE = 0, CROP_SCREENSHOT = 1, CROP_EDIT = 2 };
enum CropShapeKind { CROP_RECT = 0, CROP_POLYGON = 1 };
// ImageCropDialog::Choice's values
enum CropChoice { CROP_COPY = 1, CROP_ADD = 2, CROP_SHARE = 3, CROP_APPLY = 4 };
// ScreenshotLayers' values: what a screenshot includes
enum CropLayer { CROP_LAYER_RULING = 1, CROP_LAYER_BACKGROUND = 2, CROP_LAYER_INK = 4, CROP_LAYER_KEEP_WHITE = 8 };
struct CropState {
  int kind;               // CropKind; CROP_NONE while no dialog is wanted
  int imageWidth;
  int imageHeight;
  unsigned int revision;  // a new number for every new image (an open, a layer change re-rendering it)
  bool hasBackground;     // the page has a PDF or scan image: Keep white is offered
  int layers;             // CropLayer bits the image was rendered with (screenshot)
  int shapeKind;          // CropShapeKind the dialog starts with
  float rect[4];          // the rectangle it starts with (a polygon's bounds when it starts as a polygon)
  float radius;           // corner radius, pixels
  int pointCount;         // the polygon it starts with: cropPoints
  int minCropPx;          // a rectangle corner stays this far from the opposite edges (CROP_MIN_PX)
};
bool cropState(CropState* out);
int cropPoints(float* xyOut, int maxPoints);
// the image, RGBA straight alpha, to `sink`
bool cropImage(ThumbnailSink sink, void* context);
// a screenshot rendered again with other layers, at the same size, so a crop in pixels carries over
void setCropLayers(int layers);
// the outline the shape is cut along (roundedOutline: every corner an arc of `radius`, shrunk to fit), as x,
//  y pairs at most maxSegLen apart; returns the point count, which may be more than maxPoints (call again)
int cropOutline(int shapeKind, const float* rect, const float* pointsXY, int pointCount, float radius,
    float maxSegLen, float* xyOut, int maxPoints);
// accept with `choice` (Copy, Add to page, Share; Apply for an edit) and the final shape; false when the
//  shape encloses nothing or what it was opened on is gone (then nothing changed).  Closes the session.
bool finishCrop(int choice, int shapeKind, const float* rect, const float* pointsXY, int pointCount, float radius);
void cancelCrop();

// --- document scanning (docs/agent/document-scanning.md; qt-spike.md "Document scanning"): Scan Document opens
//  a session in the core (ScanModel, the ugui ScanDialog's state) when the first photo arrives; QML shows its
//  step and images and sends the user's edits back.  All imaging (detection, warp, enhance) stays in the core.
//  Steps (not the ugui dialog's): review a capture (its corners, Retake or Done), then the pages grid of the
//  set so far with a "+" page that captures the next one; the grid's Done inserts the set as one undo step.
//  The filter is the set's, picked on the grid; Rotate turns the picked pages.
enum ScanStep { SCAN_NONE = 0, SCAN_CORNERS = 1, SCAN_GRID = 2 };
struct ScanState {
  int step;                     // ScanStep; SCAN_NONE while no dialog is wanted
  unsigned int revision;        // changes whenever the core changes anything below (a photo arrives, a step)
  unsigned int photoRevision;   // a new number for every photo shown on the corner step
  int photoWidth, photoHeight;  // the photo being edited, 0 on the grid
  float quad[8];                // its corners in photo pixels, x, y clockwise from the top left
  float edgeBend[4];            // how far each side bows out (+) or in, top, right, bottom, left; 0 straight
  float edgeShift[4];           // where along each side its handle sits, 0 the middle (imagewarp.h)
  int filter;                   // ScanFilter: 0 Original, 1 Color document, 2 Greyscale, 3 Black and white
  bool paperPicked;             // the set's paper color was picked with the pipette (else automatic)...
  float paperRgb[3];            // ... and is this, 0-255 (white when automatic)
  int pendingCount;             // pages waiting in the set
  int editIndex;                // the pending page this review redoes (reopened, or its Retake), -1 for a new one
  int quarterTurns;             // the photo being edited: clockwise quarter turns its page will get (0..3)
  bool canReport;               // a fresh detection is on screen: "Detected badly" may save it (scan feedback)
  bool reported;                // ... and it has been saved
  bool fromCamera;              // the photo being edited was taken by the camera (else imported: file, library)
  bool asPage;                  // Scan Document as Page: the set becomes pages, else images on the page
};
bool scanState(ScanState* out);
// the photo being edited at full size, a pending page's thumbnail; RGBA to `sink`
bool scanPhoto(ThumbnailSink sink, void* context);
bool scanThumbnail(int index, ThumbnailSink sink, void* context);
// a pending page's finished result (flattened, filtered, turned) at output size: the brief preview after Done
bool scanResult(int index, ThumbnailSink sink, void* context);
// a quad (photo pixels, 4 x, y pairs) that would not fold over itself: a drag to anything else is refused
bool scanQuadValid(const float* quadXY);
// the corners and the sides' bends and shifts (4 each, as ScanState; NULL keeps them straight / centred)
void scanSetQuad(const float* quadXY, const float* edgeBend, const float* edgeShift);
// curved sides (ulib imagewarp.h): the outline to draw, samplesPerEdge segments for each bent side, as x, y
//  pairs from the top left and closed; returns the number of points written (at most maxPoints)
int scanOutline(const float* quadXY, const float* edgeBend, const float* edgeShift, int samplesPerEdge,
    float* outlineXY, int maxPoints);
// each side's handle in photo pixels (4 x, y pairs)
void scanEdgeHandles(const float* quadXY, const float* edgeBend, const float* edgeShift, float* handlesXY);
// the bend and shift that put side `edge`'s handle at (x, y), clamped; false (both left alone) past the horizon
bool scanEdgeHandleFor(const float* quadXY, int edge, float x, float y, float* bend, float* shift);
// the set's filter: every pending page is redone from its photo, and the next photos take it.  On the review
//  step only the photo in hand follows at once (nothing is rendered); the other pages follow when it is
//  committed, or when the review is left
void scanSetFilter(int filter);
// the pipette (review step only): the paper's color around (x, y), photo pixels, becomes the set's paper color
//  (ulib imageenhance.h PaperColor: its tint decides what is paper, so a large picture or colored paper keeps
//  its color).  False off the photo.  Clear goes back to automatic, at once on the grid
bool scanPickPaper(float x, float y);
// what scanPickPaper would pick at (x, y), without picking it: the color (0-255) and the half width of the
//  square it is the median of, photo pixels.  False off the photo or off the review.  The pipette's loupe
bool scanSamplePaper(float x, float y, float* rgb, int* radius);
void scanClearPaper();
void scanRotate(const int* indices, int count);  // a quarter turn clockwise for these pending pages; on the
                                                //  review step the one photo in hand (indices ignored), not rendered yet
// Detected badly (scan feedback): the original photo and a JSON sidecar into the report folder (iOS Documents/Scan
//  Reports/, else scan-reports/ beside the config), the JSON rewritten with the user's corners when the review
//  is left.  False when it could not be written.
bool scanReport();
void scanBack();                  // review -> grid, dropping that photo (a reopened page keeps what it had); with an
                                  //  empty set (an import's Back) it is the QML dialog's cancel, not this
// Done: on the review step the page joins the set and the grid shows; on the grid the whole set is inserted
//  as one undo step.  True when the set was inserted (the session ends).
bool scanDone();
// Retake (review step): the photo is dropped, the grid shows, and the next photo is fetched; it replaces a
//  reopened page.  The capture is ScribbleApp::captureScan: camera dialog or file picker (which waits inside
//  this call) on desktop, the Take Photo / Photo Library sheet on iOS, the picker on Android.
void scanRetake();
// the grid's "+": the next photo is fetched the same way; it arrives as a new review step
void scanAddMore();
void scanEditPending(int index);  // reopen a pending page's corners
void scanDiscard(const int* indices, int count);
void scanCancel();                // drops every pending page

// --- the desktop camera (camera.h backends; the ugui CameraDialog): open while `open`; QML polls cameraPoll
//  from a timer as CameraDialog's timer does, and shows the newest frame (cameraFrame)
struct CameraState {
  bool open;
  int cameraCount;              // more than one: a camera menu
  int current;
  unsigned int frameRevision;   // a new number for every frame taken from the backend
  int frameWidth, frameHeight;  // 0 until the first frame
};
bool cameraState(CameraState* out);
int cameraName(int index, char* out, int maxLen);
// "Starting camera..." or the backend's error while there is no frame; "" once frames arrive
int cameraMessage(char* out, int maxLen);
// takes the newest frame if one arrived; true when there is a new one (frameRevision changed)
bool cameraPoll();
bool cameraFrame(ThumbnailSink sink, void* context);
void cameraSelect(int index);
void cameraCapture();     // the frame shown goes to the scan; the camera is closed first
void cameraChooseFile();  // closed, then the file picker
void cameraCancel();

// --- Page Setup, Change Margin and Theme (docs/agent/qt-spike.md "Page Setup, margin and theme dialogs"):
//  ScribbleApp::showPageSetup / changeMargin / showThemePicker ask for the dialog here instead of opening the
//  ugui one; the host polls dialogRequest (it is in uiStateHash), clears it, and shows its own.  Each accept
//  runs the ugui dialog's own apply (RulingDialog::finishProps + setPageProperties, MarginDialog::applyMargin,
//  ThemeDialog::applyTheme), so undo and storage are the same.
enum HostDialog { DIALOG_NONE = 0, DIALOG_PAGE_SETUP = 1, DIALOG_MARGIN = 2, DIALOG_THEME = 3,
    DIALOG_WHITEBOARD_CREATE = 4, DIALOG_WHITEBOARD_JOIN = 5, DIALOG_WHITEBOARD_INFO = 6,
    DIALOG_CONVERT_SUBPAGE = 7,
    // the library: whatever reaches the ugui library (Open / Ctrl+O, Discard Changes, closing the last tab,
    //  openOrCreateDoc()) shows the home screen instead (ScribbleApp::execTagDocList)
    DIALOG_LIBRARY = 8 };
void requestDialog(int kind);        // called by the core
int dialogRequest(unsigned int* revision);
void clearDialogRequest();

// a page's setup as the ruling dialog edits it; colors ARGB.  staff is the music staves preset flag (it gives
//  way to an X ruling or dots, RulingDialog::staffApplies)
struct PageSetupState {
  float width, height;
  float xRuling, yRuling, marginLeft, dotRadius;
  bool staff;
  unsigned int pageColor, ruleColor;
  // read only: the page has a custom ruling (no presets then), pages are selected ("Apply to selected
  //  pages"), what a preset's rule color is (the document's theme), the screen in page units
  bool customRuling;
  bool selectedPages;
  unsigned int themeRuleColor;
  float screenWidth, screenHeight;
};
// the current page's setup, or a layout's (the layout editor: layoutToProps in the active document; "" is
//  the document's default layout, where the ugui "New layout" tile starts)
bool pageSetupState(PageSetupState* out);
bool layoutSetupState(const char* layout, PageSetupState* out);
// the dialog's presets, one per line: PRESETS_SIZES "label\twidth\theight" (Letter, A4 and landscapes; the
//  current page and the screen are the host's), PRESETS_RULINGS "label\txRuling\tyRuling\tmargin\tdotRadius\tstaff"
enum PageSetupPresets { PRESETS_SIZES = 0, PRESETS_RULINGS = 1 };
int pageSetupPresets(int which, char* out, int maxLen);
// the layout string a setup previews as (renderPaperPreview), with OK's adjustments applied
int pageSetupLayout(const PageSetupState* setup, char* out, int maxLen);
// "This page size will clip content!" (ScribbleDoc::doesClipStrokes)
bool pageSetupClips(const PageSetupState* setup, bool applyAll);
// Page Setup's OK: one undo step on the current (or selected / every) page, and the defaults if asked
bool applyPageSetup(const PageSetupState* setup, bool applyAll, bool docDefault, bool globalDefault);
// the layout editor's OK / Delete (AddPageMenu::saveEditedLayout): customIdx -1 saves a new custom layout
bool saveEditedLayout(const PageSetupState* setup, int customIdx, bool remove);

// Change Margin: the current page's margin in line heights, the most it may be; OK sets it (whole lines if
//  snap), one undo step.  False without a ruled page with a margin.
bool marginState(float* lines, float* maxLines);
bool applyMargin(float lines, bool snap);

// Theme: the shipped themes (names), the document's (-1 when its recipe is none of them), dark paper and
//  the off-palette flag; a theme's tile drawn by the ugui gallery's own SVG
struct ThemeState {
  int count;
  int current;
  bool dark;
  bool offPalette;
};
bool themeState(ThemeState* out);
int themeName(int index, char* out, int maxLen);
bool renderThemePreview(int index, bool dark, float boxWidth, float boxHeight, float pxPerUnit,
    ThumbnailSink sink, void* context);
// OK: theme `index` on the dark or light side (index -1 keeps the document's recipe, as the ugui dialog
//  does when nothing was picked), one undo step
bool applyTheme(int index, bool dark, bool applyPages, bool restyle, bool offPalette);
// --- Create Link (docs/agent/links.md; qt-spike.md "Create Link"): the selection popup's Create Link opens
//  the QML dialog where ugui opens LinkDialog.  The core's LinkModel holds what the dialog starts from and
//  makes the link on accept, as the ugui dialog's OK does (one undo step; an unchanged OK keeps the href).
enum LinkType { LINK_OUTLINE = 0, LINK_PAGE = 1, LINK_URL = 2 };
struct LinkState {
  bool open;              // false while no dialog is wanted
  unsigned int revision;  // a new number for every opening
  unsigned int colorArgb;
  int type;               // LinkType the dialog starts with
  int outlineIndex;       // the entry it starts with (outline type)
  int outlineCount;
  int docIndex;           // the document it starts with: linkDocument; 0 is this document
  int docCount;
  int page;               // 0-based, in that document
  int pageCount;
};
bool linkState(LinkState* out);
// an outline entry: its title (returns its length, -1 past the end), nesting level and page
int linkOutlineEntry(int idx, char* titleOut, int maxLen, int* levelOut, int* pageOut);
// a document a page link can point into: 0 is this document (name ""), then the other open tabs and any picked
//  one; returns the name's length, -1 past the end
int linkDocument(int idx, char* nameOut, int maxLen);
// the URL the link starts with (a link that is no page of a readable document)
int linkUrl(char* out, int maxLen);
// makes document idx the page link's target; its page count, or -1 if it cannot be read (a message box says so)
int linkSelectDocument(int idx);
// lists a picked file as a target document (selected); its index, or -1 if it cannot be read
int linkAddDocument(const char* path);
// OK: false if there is nothing to link to (the dialog stays open).  Closes the session when it links.
bool acceptLink(unsigned int argb, int type, int outlineIdx, int docIdx, int page, const char* url);
void cancelLink();

// --- file pickers (docs/agent/document-library.md "file picker"): every FilePicker dialog of the core (Save As,
//  exports, Insert Document / Image, imports) is the host's.  Synchronous like the message boxes - Save As needs
//  the path before it goes on - so a handler that waits runs an event loop inside a core call, with the same
//  rules (SumiCanvas::askFilePath).  exts: space separated, no dots ("pdf", "svgz svg html htm"), "" for any.
enum { FILE_CANCELLED = 0, FILE_PICKED = 1, FILE_NOT_SHOWN = -1 };
typedef int (*FilePickerHandler)(void* context, bool save, const char* title, const char* suggestedName,
    const char* exts, char* pathOut, int maxLen);
void setFilePickerHandler(FilePickerHandler handler, void* context);
// the core's side (filepicker.cpp): FILE_NOT_SHOWN with no handler set
int askFilePath(bool save, const char* title, const char* suggestedName, const char* exts, char* pathOut, int maxLen);

// --- the busy box of work done on the UI thread (ScribbleApp's ProgressBox: Import PDF, Insert PDF, Noteful
//  import).  The core calls showProgress() with the box's title and the current message, again for every
//  page, and endProgress() when done.  The handler (title NULL = done) shows it and lets the host draw a
//  frame between pages - the call is inside the core, so while a box is up the host must not call into
//  the core except to render, as for a message box (SumiCanvas::reportProgress).  No handler: nothing shown.
typedef void (*ProgressHandler)(void* context, const char* title, const char* message);
void setProgressHandler(ProgressHandler handler, void* context);
void showProgress(const char* title, const char* message);
void endProgress();

// --- which page of a document of several to insert (the ugui TagNameDialog "Insert page (1-N)" of Insert PDF
//  as an image and Insert Document).  Synchronous like a message box.  Returns the page, 1-based, 0 when
//  cancelled, PAGE_NOT_SHOWN when it cannot ask now (no handler, a frame being drawn, another dialog waits).
enum { PAGE_NOT_SHOWN = -1 };
typedef int (*PageNumberHandler)(void* context, const char* title, const char* prompt, int pageCount);
void setPageNumberHandler(PageNumberHandler handler, void* context);
int askPageNumber(const char* title, const char* prompt, int pageCount);

// --- a wait the core ends itself (ScribbleSync's "Connecting to whiteboard" and "Reconnecting" boxes, which in
//  ugui are one-button message boxes closed by the network thread's data through currDialog).  The handler
//  shows a box with a cancel button and runs a nested loop that, unlike a message box's, keeps pumping the
//  core's events (pumpEvents: the sync socket's SDL events, timers) - input and commands stay out.  It returns
//  WAIT_ENDED once the core calls endWait() (the end handler), WAIT_CANCELLED for the button or Escape,
//  WAIT_NOT_SHOWN where it cannot wait (no handler, a frame being drawn, another dialog waits).
enum { WAIT_ENDED = 0, WAIT_CANCELLED = 1, WAIT_NOT_SHOWN = -1 };
typedef int (*WaitHandler)(void* context, const char* title, const char* message, const char* cancelLabel);
typedef void (*WaitEndHandler)(void* context);
void setWaitHandler(WaitHandler handler, WaitEndHandler endHandler, void* context);
int waitForCore(const char* title, const char* message, const char* cancelLabel);
void endWait();  // a no-op without a wait

// --- shared whiteboard (docs/agent/qt-spike.md "Whiteboard dialogs").  requestWhiteboard runs the core's
//  Create Whiteboard / Open Whiteboard (a disconnect question, saving the document), which ask for
//  DIALOG_WHITEBOARD_CREATE / _JOIN; the dialog then calls whiteboardSubmit with the address (the ugui ID
//  field's syntax: [user[:pass]@][server/]id[?query]).  WHITEBOARD_FORM: stay on the form, `message` says
//  why; WHITEBOARD_LOGIN: the server wants a login (whiteboardLoginForm, then whiteboardLogin, which answers
//  the same way); WHITEBOARD_DONE: created or joined and connecting.  Joining replaces the active document.
enum { WHITEBOARD_DONE = 0, WHITEBOARD_FORM = 1, WHITEBOARD_LOGIN = 2 };
bool requestWhiteboard(bool create);
// a new whiteboard's suggested ID (random) and title (the document's name), and the configured server
bool whiteboardDefaults(char* id, int idLen, char* title, int titleLen, char* server, int serverLen);
int whiteboardSubmit(bool create, const char* address, const char* title, bool lectureMode, char* message, int maxLen);
bool whiteboardLoginForm(char* user, int maxLen, bool* canSavePassword, bool* savePasswordDefault);
int whiteboardLogin(const char* user, const char* password, bool savePassword, char* message, int maxLen);
void whiteboardCancel();
// the active document's session: its server/ID and the users (newline separated); false without one
bool whiteboardInfo(char* id, int idLen, char* users, int usersLen);
// WHITEBOARD_SESSION while the active document has a session, WHITEBOARD_ACTIVE once another user is there
//  (ScribbleSync::isSyncActive, when ugui shows its Whiteboard menu), WHITEBOARD_RX_ONLY in a lecture mode
//  whiteboard we do not lead; bits 8-15 the user count
enum { WHITEBOARD_SESSION = 1, WHITEBOARD_ACTIVE = 2, WHITEBOARD_RX_ONLY = 4 };
unsigned int whiteboardState();
// asks "Disconnect from current whiteboard?" and ends the session
bool disconnectWhiteboard();

// --- a file dropped on the editor (ScribbleApp::dropFile, what the ugui app does with SDL_DROPFILE): a document
//  opens (in a tab), an image is inserted, an external SVG pasted at (x, y) in canvas px
void dropFile(const char* path, float x, float y);

void shutdown();

}  // namespace SumiHost
