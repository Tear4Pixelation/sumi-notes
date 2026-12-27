#pragma once
#include <chrono>

#include "scribbleview.h"
#include "document.h"
#include "jumphistory.h"
#include "selection.h"
#include "nightmode.h"
#include "smartscale.h"
#include "strokebuilder.h"  // StrokePoint, for the Draw Lines samples
#include "cropshape.h"
#include "ulib/image.h"
#include <unordered_map>
#include <unordered_set>

struct Timer;
class Menu;

struct UIState {
  enum UIChangeFlags { SetDoc = 0, SaveDoc, InsertDoc, InsertPage, DeletePage, MovePage, SetPageProps,
      Command, ReleaseEvent, PenRelease, CancelEvent, SyncEvent, Zoom, Pan, PageSizeChange, PageNumChange,
      SelChange, SetSelProps, Paste, ClipboardChange };

  bool activeSel;
  bool pageSel;
  bool selHasGroup;
  // a ruling region is selected: the ink-only selection actions (cut, copy, duplicate, link) do not apply
  bool regionSel = false;
  bool pagemodified;
  bool nextView;
  bool prevView;
  bool syncActive;
  bool rxOnly;  // true if SWB active and enableTX false
  int pageNum;
  int totalPages;
  int currPageStrokes;
  // the current page's ruling has a margin line (Change Margin is offered only then)
  bool pageHasMargin = false;
  int currSelStrokes;
  Dim pageWidth;
  Dim pageHeight;
  Dim zoom;
  Timestamp minTimestamp;
  Timestamp maxTimestamp;
};

class ScribbleDoc;
class ScribbleApp;
struct SDL_Cursor;
struct SDL_Cursor_Deleter;

class ScribbleArea : public ScribbleView
{
#ifdef SCRIBBLE_TEST
  friend class ScribbleTest;
#endif
  friend struct LinkModel;  // the Create Link dialogs (ugui LinkDialog, the Qt host)
  // the outline sidebar navigates to a page, exactly as a link does (sidebar.cpp)
  friend class Sidebar;
  friend class ScribbleDoc;
  friend class MainWindow;  // the tap-paste action (actionTapPaste)
#if SUMI_QT_HOST
  friend class Application;  // Application::hostRender(): which page is shown, its colour map
#endif
public:
  ScribbleArea();
  ~ScribbleArea() override;

  void loadConfig(ScribbleConfig* _cfg) override;
  Page* getCurrPage() const { return currPage; }
  int getCurrPageNum() const { return currPageNum; }
  void createHyperRef(Element* b, const StrokeProperties* props = NULL) { setSelProperties(props, NULL, b); }
  void createHyperRef(const char* target, const StrokeProperties* props = NULL) { setSelProperties(props, target); }
  // link to a page of this document by its anchor, which is assigned in the same undo step if the page
  //  has none yet (docs/agent/links.md)
  void createPageLink(Page* targetpage, const StrokeProperties* props = NULL)
      { setSelProperties(props, NULL, NULL, NULL, false, targetpage); }
  const char* getHyperRef() const;
  const char* getIdStr() const;
  void setSelProperties(const StrokeProperties* props, const char* target = NULL,
      Element* bkmktarget = NULL, const char* idstr = NULL, bool forcenormal = false, Page* anchorpage = NULL);
  // returns where the image went, in document coordinates; passing that back as `below` places the next
  //  image underneath it rather than on top of it (scanning several pages with Add more)
  void insertImage(Image image, Dim fitWidth = 0, Dim fitHeight = 0);
  void insertPageContent(Page* source);
  void insertImages(std::vector<Image> images, Dim fitWidth = 0, Dim fitHeight = 0);
  // Screenshot (docs/agent/screenshot.md): the area the last selection gesture covered stays marked,
  //  dashed, until the selection is cleared - even when the gesture caught no ink
  bool hasShotRegion() const { return !shotRegion.empty(); }
  void clearShotRegion();
  // a selection gesture that caught nothing: only its area is left, marked
  bool emptyAreaMarked() const;
  void screenshotSelection();
  void captureScreenshot();
  void dirtyShotRegion();
  // Edit image (screenshot.md): the one image selected, if that is all the selection is (and its pixels
  //  are in the document, not a link), opened in the crop dialog; Apply replaces it as one undo step
  Element* selectedImage() const;
  void editSelectedImage();
  void saveSelectedImage();
  Element* applyImageEdit(const Image& original, const CropShape& result, const Rect& shownPx,
      const std::string& keptOrig = "");
  // Both flows in two halves around the crop dialog, so the Qt host's QML dialog (docs/agent/qt-spike.md
  //  "Crop dialog") ends in exactly the code ImageCropDialog's accept runs.  prepare* returns false when
  //  there is nothing to open the dialog on.
  struct ScreenshotCapture {
    int pagenum = -1;
    Page* page = NULL;
    Rect region;        // page units: the selection widened by the margin, clamped to the page
    Dim scale = 1;      // capture pixels per page unit
    bool hasBackground = false;  // the page has a PDF or scan image: Keep white is offered
    Rect initialCrop;   // the selection, in capture pixels
  };
  bool prepareScreenshot(ScreenshotCapture* out) const;
  // the capture's page while this view still has it at the same number, else NULL (a dialog that does not
  //  block, the Qt host's, checks before it renders again or accepts)
  Page* screenshotSourcePage(const ScreenshotCapture& capture) const
  {
    return capture.pagenum >= 0 && capture.pagenum < numPages() && page(capture.pagenum) == capture.page
        ? capture.page : NULL;
  }
  // after the dialog: `source` as rendered with the chosen layers, `shape` in its pixels, `choice` an
  //  ImageCropDialog::Choice (Copy, Share, Add to page)
  void finishScreenshot(const ScreenshotCapture& capture, const Image& source, const CropShape& shape, int choice);
  struct ImageEditRequest {
    Element* target = NULL;
    Image original = Image(0, 0);  // the kept original, or the image itself
    CropShape shape;    // the shape it is cut to now, in the original's pixels
    Rect shownPx;       // the original's pixels the image's bounds show now
    std::string keptOrig;  // the original's attribute, reused as is rather than re-encoded
  };
  bool prepareImageEdit(ImageEditRequest* out) const;

  // some of these need to be made private
  DocPosition getPos() const;
  // put the view back where an editor tab left it (editortabs.cpp): zoom, then page and corner position
  void restoreView(int pagenum, Point pos, Dim zoom);
  void doGotoPos(int pagenum, Point pos, bool exact = true);
  void doCommand(int itemid);
  bool doTimerEvent(Timestamp t) override;
  void reset();

  bool recentStrokeSelect();
  bool recentStrokeDeselect();
  void recentStrokeSelDone();
  void zoomCenter(Dim newZoom, bool snap = false);
  void zoomFitWidth();
  // the "Fit" hint for a zoom drag outside the view (the Qt zoom button): on while ending it now would snap
  void updateFitHint(bool zooming) { showFitHint(zooming && nearFitWidth()); }
  // nothing going on that work on the GUI thread would hold up: no press, pinch or fling, nor one just now
  bool restingForIdleWork() const;

  void setViewBox(const DocViewBox &vb);
  DocViewBox getViewBox() const;

  enum viewmode_t {VIEWMODE_SINGLE=0, VIEWMODE_VERT=1, VIEWMODE_HORZ=2};
  enum PasteFlags {PasteOrigPos=0, PasteCenter=2, PasteCorner=4, PasteOrigin=8, PasteOffsetExisting=0x10,
      PasteRulingShift=0x20, PasteUndoable=0x40, PasteMoveClipboard=0x80, PasteNoHandles=0x100};

  static Image* watermark;  // only for iOS IAP
  // made public to support multi-doc split
  ScribbleDoc* scribbleDoc = NULL;
  ScribbleApp* app = NULL;
  int strokeCounter = 0;
  void updateUIState(UIState* state);
  bool hasSelection() const { return currSelection != NULL; }
  const Selection* selection() const { return currSelection; }
  // Undo/redo keeps the selection (pen-and-tools.md, "Selection across undo"): hold the selected elements
  //  before the step, restore whichever are still in their page afterwards.  Only pointers are compared
  //  until an element is found among the page's children, so one the step freed is never touched.
  struct HeldSelection { Page* page = NULL; std::vector<Element*> strokes; };
  HeldSelection holdSelection() const;
  bool restoreSelection(const HeldSelection& held);
  // The Qt host's selection bar (docs/agent/qt-spike.md, "Selection popup") is derived, not opened and closed:
  //  shown whenever this area has a selection (strokes, or pages) and no gesture is manipulating it.
  //  hostSelBarPlace says whether one exists (*exists) and returns whether the bar shows, at *globalPos (kept
  //  inside the view; showSelToolbar's coordinates); hostSelBarAnchor keeps where showSelToolbar put it, relative to the
  //  selection, so it follows a pan, a zoom or a move
  bool hostSelBarPlace(Point* globalPos, bool* exists);
  void hostSelBarAnchor(Point globalPos);
  // smart scale ("Resize Handwriting", smart-scale.md): the selection's handle resizes its handwriting on
  //  the ruled lines, reflowing it; a toggle on the selection, offered by the selection popup
  bool canSmartScale() const;
  bool smartScaleOn() const;
  void toggleSmartScale();
  void setStrokeProperties(const StrokeProperties& props, bool undoable = true);
  // dashStyle, if given, receives the selection's ScribblePen::DASH_* (DASH_MIXED if it has several)
  ScribblePen getPenForSelection(int* dashStyle = NULL) const;
  // accept external selection
  virtual bool selectionDropped(Selection* clip, Point globalPos, Point offset, bool replaceids = false);
  // for file dropped from OS
  bool clipboardDropped(Clipboard* selection, Point globalPos, Point offset);

protected:
  void doPressEvent(const InputEvent& event) override;
  void doMoveEvent(const InputEvent& event) override;
  void doReleaseEvent(const InputEvent& event) override;
  bool doClickAction(Point pos) override;
  void doDblClickAction(Point pos) override;
  void doTwoFingerTap() override;
  bool doTouchTap(Point pos) override;
  void doMotionEvent(const InputEvent& event, inputevent_t eventtype) override;
  void doCancelAction(bool refresh = true) override;

  Page* page(int n) const;
  int numPages() const;
  const ScribblePen* currPen() const;
  // `at` picks the ruling whose line height a relative width is measured against (a ruling region's,
  //  if it lies in one); without it, the page's
  ScribblePen resolvedPen(Point at = Point(NaN, NaN)) const;

  void setPageNum(int pagenum);
  void nextPage(bool appendnew = false);
  void prevPage();
  void selectAll(Selection::StrokeDrawType drawtype = Selection::STROKEDRAW_SEL);
  void selectSimilar();
  void invertSelection();
  void deleteSelection();
  void ungroupSelection();
  void doPaste(Clipboard* clipboard, const Page* srcpage, int flags = 0);
  void doPasteAt(Clipboard* clipboard, Point pos, PasteFlags flags);
  void expandDown();
  void expandRight();
  void prevView();
  void nextView();
  void jumpToPage(int pagenum);  // gotoPage() that is recorded in the jump history (see jumphistory.h)
  void viewPos(int pagenum, Point pos);
  void gotoPos(int pagenum, Point pos, bool savepos = true);
  void gotoPage(int pagenum);
  void viewRect(int pagenum, const Rect& r);
  bool viewHref(const char* href);
  // Commit any in-progress multi-point shape; safe to call in any mode (SHAPES_SPEC.md 4).
  // select=true only for the gestures where the *user* finished the shape (tapping the last or first
  //  point).  Every other caller is finishing it as a side effect of something else starting - another
  //  gesture, a tool switch, a page change - and must not leave a selection behind, because the caller
  //  may be about to install its own (doPressEvent's mode switch assigns currSelection directly, having
  //  already done its clearSelection() pass by the time we get here).
  void finishShape(bool select = false);
  // apply the shape options row's toggles to the multi-point shape being placed, else to a selected
  //  shape; false if there is neither
  bool setSelShapeOptions(int flags, Dim radius);

  bool uiDirty;
  void uiChanged(int reason);
  void roundZoom(Dim px, Dim py) override;
  // fit width: the page exactly as wide as the view, no margin (see docs/agent/navigation.md)
  Dim fitWidthZoom(int pagenum) const;
  bool snapsToFitWidth(Dim zoom, Dim wzoom) const;
  bool nearFitWidth() const override;
  void wheelZoomFinish(Dim px, Dim py) override;
  void alignFitPage(int pagenum, bool fitWidth);
  void keepPageAtMiddle(int pagenum);
  void doPan(Dim dx, Dim dy) override;
  void viewChanged() override;
  void doRefresh() override;
  void pageSizeChanged() override;
  void pageCountChanged(int pagenum, int prevpages = -1);

  void invalidateStroke(Element* s);
  void invalidatePage(Page* p);
  void setPageDims(Dim width, Dim height, bool pending = false);
  void growPage(Rect bbox, Dim maxdx = -1, Dim maxdy = -1, bool pending = false, bool insSpace = false);
  void reqRepaint();
  void drawStrokeOnImage(Element* stroke);
  bool clearSelection();
  bool clearTempSelection();
  void groupStrokes(Element* b = NULL);
  // Insert space moves whatever lies past the press, and the ink inside a region is part of that; the
  //  region is not ink, so doSelect() never takes it, and without this the ink would slide out from
  //  under its lines.  Adds every region whose bbox satisfies `past` to `sel`.
  void addRegionsToInsertSpace(Selection* sel, const std::function<bool(const Rect&)>& past);
  // ruled insert space's start, run at the press for a fixed axis and again once the drag of
  //  MODE_INSSPACEAUTO has picked Down: the line and x it moves from (Insert Lines' press zones, Skip Lines'
  //  frame), from insSpacePressFrame; then the selection of what it moves
  void ruledInsSpaceStart(Point pos);
  void ruledInsSpaceSelect();
  // MODE_INSSPACEAUTO: engages the axes the drag from the press to pos has clearly taken; false while
  //  neither has (the dead zone), true once one has
  bool ruledInsSpaceEngage(Point pos);
  int selectionHit(Point pos, bool touch);

  void viewSelection();
  void freeErase(Point prevpos, Point pos);
  void freeEraseRuled(Point prevpos, Point pos, int line0, int line1);

  Point getPageOrigin(int pagenum) const;
  int dimToPageNum(const Point& pos) const;
  Point dimToPageDim(const Point& p) const;
  Rect dimToPageDim(Rect r) const;
  Point pageDimToDim(const Point& p) const;
  Rect pageDimToDim(Rect r) const;
  bool isPageVisible(int pagenum);
  void dirtyScreen(const Rect &dirty);
  void dirtyPage(int pagenum, Rect dirty);

  void updateContentDim();
  bool updateHorzPanLock();

  // Collapsed page ends (docs/agent/paper.md): with collapsePageEnds in the vertical layout, a page that
  //  is not in focus is laid out and drawn only down to growExtraLines empty lines below its lowest
  //  content - display only, the page keeps its size.  pageLayoutHeight() is the height every layout
  //  function uses in place of Page::height()
  Dim pageLayoutHeight(const Page* pg) const;
  // the height a page grown for content ending at `bottom` (page units, unscaled) has: the line holding
  //  `bottom` plus growExtraLines empty lines.  growPage() and the collapsed height share it
  static Dim heightForLines(Dim ystep, Dim bottom, Dim extraLines);
  Dim heightForContent(const Page* pg, Dim bottom) const;
  // rebuild which pages are collapsed, keeping `anchorPage` (default: the page at the middle of the view)
  //  where it is on screen; a change to the layout pans to compensate and redraws the whole view
  void updateCollapsedPages(int anchorPage = -1);
  // show `pagenum` at full height (until it leaves the view), anchored on itself
  void expandPage(int pagenum, bool animate = true);
  // a page the user just added starts whole, as if tapped, and collapses only after it was seen and left
  void keepNewPageWhole(int pagenum);
  void startExpandAnim(int pagenum, Dim growth);
  bool setExpandProgress(int pagenum, Dim progress);
  void stopExpandAnim();
  Dim pageDrawnHeight(const Page* pg) const;
  // a finger tap (never a press, which may be a scroll) on a page with a collapsed end expands that page
  bool expandTapped(const Point& pos);
  bool doTouchButton(Point pos) override;
  void scheduleFocusExpand();
  // Measures the pages nothing is known about (Page::contentExtent()) while the app is idle, one at a time -
  //  a notebook opened for the first time, or without a valid cache.  Any pan or press puts it off
  void scheduleMeasure();
  int measurePages();
  // Marks a collapsed page end, in page units; drawn by drawImage() only, so no thumbnail, export or
  //  saved file can have it
  void drawCollapseCue(Painter* painter, const Page* pg, Dim shownHeight, Color background) const;
  Rect collapseButtonRect(const Page* pg, Dim shownHeight) const;
  int collapseButtonHit(const Point& pos, bool touch) const;
  bool collapseActive() const { return collapsePageEnds && viewMode == VIEWMODE_VERT; }
  // the page at the middle of the view, which becomes the current page on a scroll or zoom (doPan())
  int dominantPageNum() const;
  void drawThumbnail(Image* dest);
  void drawWatermark(Painter* painter, Page* page, const Rect& dirty);  // for iOS IAP
  void drawImage(Painter* imgpaint, const Rect& dirty) override;
  void drawScreen(Painter* painter, const Rect& dirty) override;
  void prefetchImages() override;
  // the visible pages prefetchImages() last looked around
  Page* prefetchFirst = NULL;
  Page* prefetchLast = NULL;
  int prefetchFirstNum = 0, prefetchLastNum = 0;
  const ColorMap* viewColorMap() override;
  bool usesCanvasLayer() const override { return true; }
  NightColorMap nightMap;

  // Selection drag layer (docs/agent/canvas-layer.md): a big selection dragged by its handle-free move is
  //  drawn once into the float layer and moved, the canvas layer drawn without it; released, everything is
  //  drawn normally again.  selFloat while that is on; the rest is what it needs to put things right after.
  bool floatWanted() override;
  Rect floatBoundsDim() override;
  Point floatOffsetDim() override;
  void drawFloat(Painter* painter) override;
  bool wantSelFloat();
  void startSelFloat();
  void endSelFloat();
  bool selFloat = false;
  const Selection* selFloatSel = NULL;
  int selFloatPageNum = -1;
  int selFloatRevision = 0;  // the page's revision at the start: a change from elsewhere during the drag
  Rect selFloatOrig;  // page coords: the selection's bbox where the drag started
  Rect selFloatDrawn;  // ... where the float layer was last drawn
  Rect selFloatDiscarded;  // page dirt left out because only the floating selection moved
  Rect selFloatScreen;  // the float layer's area last reported to overlayDirtyScreen
public:
  // selections of at least this many elements (counting a group's members) are dragged through the float
  //  layer; < 0 never (tests compare against that)
  static int selLayerMinStrokes;
  bool selFloatActive() const { return selFloat; }
protected:

  int currMode;
  Point prevPos;
  Point initialPos;
  Point rawPos;
  Point prevRawPos;
  Point releasePos = { NAN, NAN };
  int prevLine;
  int initialLine;
  Rect initialPageSize;
  Dim prevXScale;
  Dim prevYScale;
  bool scaleLockRatio;
  // which axes the current scale drag affects: both, or one only (side handles of an image)
  enum { SCALE_BOTH, SCALE_X_ONLY, SCALE_Y_ONLY } scaleAxis = SCALE_BOTH;
  bool rectSelectorSingleImage() const { return rectSelector && currSelection && currSelection->selector == rectSelector && rectSelector->singleImage; }
  Timestamp prevHoverDrawTime;
  Rect hoverRect;
  int cursorMode = 0;  // CURSORMODE_SYSTEM
#if SUMI_QT_HOST
public:
  // the OS cursor the ugui app would set over this area (the SDL_SetCursor / SDL_ShowCursor block of
  //  doMotionEvent): 0 arrow, 1 none, 2 pen dot, 3 eraser circle, 4 pan hand; radiusPx is the pen's or eraser's
  //  radius in the area's screen units (what pointer positions are in, so ERASER_RADIUS is the hit radius);
  //  the host converts it to its own (qthost paneCursor())
  int hostCursorKind(float* radiusPx) const;
private:
#endif
  int drawCursor = 0;
  Dim centerLineLocalY = 0;  // local y (in gestureFrame) of a CENTER_ON_LINE stroke, fixed at the press
  // MODE_TAPE: the strip being laid is currStroke; its start and width are fixed at the press
  Point tapeStart;
  Dim tapeWidth = 0;
  Color tapeColor;
  bool tapeCentered = false;
  void updateTapeInProgress(Point pos);
  // The ruling a gesture works in, fixed at the press: a ruling region's if the press lands in one, else
  //  the page's.  Every ruled mode reads lines and along-the-line positions from this, never from the
  //  page directly, so a gesture that wanders out of a region keeps the region's lines.
  RulingFrame gestureFrame;
  // gestureFrame without the blank-page phase, for snapping to the grid (the page's grid is anchored at
  //  its origin, not at the press)
  RulingFrame gridFrame;
  bool showHelpTips = false;

  // for erase ruled
  int eraseCurrLine;
  Dim eraseXmax;
  Dim eraseXmin;
  // for insert space
  bool insertSpaceX;
  // which ruled insert space start the gesture uses: MODE_INSSPACEDOWN (Insert Lines' press zones, lines
  //  only), MODE_INSSPACERIGHT (the press's line and x, along the line only) or MODE_INSSPACERULED (the
  //  press's, both); the gesture itself runs as MODE_INSSPACERULED.  MODE_INSSPACEAUTO while the drag of
  //  that tool has not left the dead zone; it then becomes the axis it engaged first (Down or Right)
  int insSpaceAxis = MODE_INSSPACERULED;
  // MODE_INSSPACEAUTO only: the axes engaged so far (each stays engaged for the rest of the gesture)
  bool insSpaceAutoAxes = false;
  bool insSpaceDownEngaged = false;
  bool insSpaceRightEngaged = false;
  // the gesture frame at the press before Insert Lines or Skip Lines changed it (for a restart as Down)
  RulingFrame insSpacePressFrame;
  // local x the drag was last applied at, after the axis filter (for the incremental insertSpace())
  Dim insSpaceAppliedX = 0;
  // what ruled insert space moves, in gestureFrame: everything after local x insSpaceSelX on line
  //  insSpaceSelLine (MIN_DIM: the whole line).  The press's own line and x, except where Insert Lines picks
  //  another start (insertLinesStart()); insSpaceEraseX is where Insert Lines dragged up starts erasing on
  //  the line its text lands on
  int insSpaceSelLine = 0;
  Dim insSpaceSelX = 0;
  Dim insSpaceEraseX = 0;
  // the pen's local x at the press: the side of a vertical line (column stop) Insert Lines keeps to when it
  //  moves whole lines (insSpaceSelX == MIN_DIM)
  Dim insSpaceColX = 0;
  // smart scale gesture (smartscalegesture.cpp): the selection's ink as it was at the press, and what the
  //  layout needs; the later content that follows the text up or down is tempSelection
  struct SmartScaleGesture {
    std::vector<Element*> strokes;
    std::vector<SmartScaleItem> items;  // ruled: per stroke, its local box and line before the gesture
    SmartScaleParams params;
    RulingFrame frame;
    bool ruled = false;
    int blockedLine = INT_MIN;  // lowest line of the selection's range holding other ink (it stays)
    // ruled: the column's separators (RuledSelector::findStops() from the text), per line of `frame`,
    //  and per item its ink in the frame, which params.bounds holds against them
    std::vector<StopEdge> ledges, redges;
    std::vector<std::vector<Point>> ink;
    std::map<int, Point> slack;  // per word (its first item): how far its ink already crossed (left, right)
    Point anchor;  // unruled: the scale origin (left edge, baseline estimate)
    Point corner;  // the selection's top left: the drag is measured from it
    Dim scale = 1;
  };
  std::unique_ptr<SmartScaleGesture> smartScale;
  void smartScaleStart();
  void smartScaleMove(Point pos);
  void smartScaleFinish();
  void smartScaleCancel();

  // for resize selection
  Point scaleOrigin;
  Dim bookmarkSnapX;

  viewmode_t viewMode;
  bool centerPages;
  Dim reflowWordSep;
  RuledSelector::ColMode selColMode = RuledSelector::COL_NORMAL;
  Dim pageSpacing;
  Dim currPageXOrigin = 0;
  Dim currPageYOrigin = 0;
  Dim contentHeight = 0;
  Dim contentWidth = 0;
  // horizontal scroll limits before updateHorzPanLock() pins them at or below fit width
  Dim freeMinOriginX = 0;
  Dim freeMaxOriginX = 0;

  // empty lines kept below the lowest content when a page grows (config growExtraLines)
  Dim growExtraLines = 2.5;
  // collapsed page ends (updateCollapsedPages()); all keyed by Page::uid
  bool collapsePageEnds = false;
  std::unordered_map<unsigned int, Dim> collapsedHeights;  // laid out height of each collapsed page
  std::unordered_set<unsigned int> expandedPages;  // shown at full height until they leave the view
  std::unordered_set<unsigned int> unseenNewPages;  // of those, just added and not in the view yet (keepNewPageWhole())
  // pages in the view after the last updateCollapsedPages(): what the user sees, which must not shrink
  std::vector<unsigned int> shownPages;
  std::vector<Dim> layoutHeights;  // updateCollapsedPages()'s scratch, kept for its memory
  bool collapseLaidOut = false;  // the first layout has been done
  bool collapseHeldByPinch = false;  // an update was put off until the fingers lift
  int collapseCue = CUE_BUTTON;
  Timer* measureTimer = NULL;
  int measureNext = 0;  // pages before this one are known, or could not be loaded
  unsigned int measureLayersKey = 0;
  Timestamp lastActivity = 0;  // last pan or press, for measurePages()
  static constexpr int MEASURE_IDLE_MS = 600;
  static constexpr int MEASURE_STEP_MS = 10;
  Timer* focusExpandTimer = NULL;
  Rect touchScrollView;  // the view a finger last scrolled to: no page expands by itself there
  // the page that is unfolding (expandPage()): how much of its layout height is not drawn yet
  Timer* expandAnimTimer = NULL;
  unsigned int expandAnimPage = 0;
  Dim expandAnimGrowth = 0, expandAnimHidden = 0, expandAnimProgress = 1;
  std::chrono::steady_clock::time_point expandAnimStart;
  static constexpr int EXPAND_ANIM_MS = 220;
  static constexpr int EXPAND_ANIM_FRAME_MS = 8;
  bool updatingCollapse = false;
  bool fullPageLayout = false;  // thumbnails: lay out every page at full height
  static constexpr int FOCUS_EXPAND_DWELL_MS = 700;

  // we'll only display one page at a time for now (like OneNote)
  int currPageNum = INT_MAX;
  Page* currPage = NULL;
  // set while an explicit navigation (go to page, bookmark, ...) pans, so the page it chose stays current
  bool holdPageNum = false;
  // the view (in Dim) when doPan() last chose the current page - it only chooses again once the view moves
  Rect pageChoiceView;
  Selection* tempSelection = NULL;
  Selection* currSelection = NULL;
  // selection for stroke fragments produced by free eraser
  Selection* freeErasePieces = NULL;
  int currSelPageNum = 0;
  // hostSelBarAnchor: the bar's offset from the selection's bottom right corner (screen px), for the
  //  selection it was set for; a page selection's point in the document (Dim), NaN when none was given
  const Selection* hostSelBarSel = NULL;
  Point hostSelBarOffset;
  Point hostPageSelAnchor = Point(NAN, NAN);
  // lasso or rectangle of the last selection gesture, in page coordinates of shotRegionPage
  Path2D shotRegion;
  int shotRegionPage = -1;
  float shotRegionDashes[3];
  Rect selBGRect;

  PathSelector* pathSelector = NULL;
  RuledSelector* ruledSelector = NULL;
  RectSelector* rectSelector = NULL;
  ShapeSelector* shapeSelector = NULL;
  LassoSelector* lassoSelector = NULL;
  RuledSelector* insSpaceEraseSelector = NULL;
  Selection* insSpaceEraseSelection = NULL;
  Element* currStroke = NULL;
  // shape tool: multi-point shapes are the only gesture that outlives one press->move->release cycle
  Element* shapeInProgress = NULL;
  int shapeHandleIdx = -1;
  ShapeParams shapeHandleStart;
  // ruling regions (rulingregion.h): selected only through the "..." button in their bottom-right corner
public:
  // the multi-point shape being placed (polyline, curve), NULL when none: the Qt host's shape bar
  //  (docs/agent/shapes.md "Shape bar") reads it and edits it live.  The edits make no undo step - the
  //  shape is not in the document until it is finished, and then it goes in as it is
  const Element* shapeBeingPlaced() const { return shapeInProgress; }
  // sets the flags in `mask` (only those the shape allows; closing it drops nothing, its heads simply
  //  stop being drawn) and the curve's tightness (< 0: unchanged); `radius` is the corner radius a shape
  //  switched to rounded for the first time gets.  False if no shape is being placed
  bool editShapeInProgress(int flags, int mask, Dim tightness, Dim radius);
  // the shape bar's Done: what tapping the last point does (finishShape(true))
  void finishShapeInProgress() { finishShape(true); }
  // the shape bar's Cancel: the shape goes, nothing is added to the undo history
  void discardShapeInProgress() { cancelShape(); }
  RegionSelector* regionSelector = NULL;
  Element* selectedRegion() const;
  void selectRegion(Element* region);
  // edit the selected region's ruling (region panel); one undo step
  void setSelRegionParams(const RulingRegionParams& params);
  // Uneven off (marks kept with the patch) or on (kept marks restored): one undo step, none and false
  //  when there is nothing to move (RulingRegionParams::setUneven)
  bool setSelRegionUneven(bool on);
  // show `params` on the selected region without recording anything - for a slider drag, which is
  //  committed with setSelRegionParams once it ends
  void previewSelRegionParams(const RulingRegionParams& params);
  // the selected region's red handle, pinned in place: what a spacing change scales about (NaN if none)
  Point pinSelRegionHandle();
  // the selected region's outline and this view, in window coordinates, to place the region panel
  Rect selRegionGlobalRect() const;
  Rect globalViewRect() const;
  // a page point (of the current page's coordinates, as region parameters are) in window coordinates
  Point pageToGlobal(Point pagePoint) const { return screenToGlobal(dimToScreen(pageDimToDim(pagePoint))); }
  // create a region over `r` on the current page, with the page's ruling, and select it
  Element* addRulingRegion(const Rect& r);

  // Page tags (docs/agent/page-tags.md).  Tags picked in the toolbar's tag popup ride on the pointer until
  //  a press puts them on the page under it (one undo step); Esc drops them.  `tags` is {id, name}; `todo`
  //  gives each a checkbox.
  void startTagPlacement(const std::vector<std::pair<std::string, std::string>>& tags, bool todo = false);
  void cancelTagPlacement();
  bool placingTags() const { return !pendingTags.empty(); }
  size_t numPendingTags() const { return pendingTags.size(); }
  bool capturesPointer(const InputEvent& event) const override;
  // tick or untick a to-do tag on the current page, as one undo step: a ticked to-do stays on the page but
  //  no longer tags it.  Returns the element now on the page.
  Element* toggleTodoTag(Element* tag);
  // Tape (docs/agent/tape.md): the topmost strip on the current page at pos, on an editable layer; and
  //  flipping one between solid and see-through as one undo step.  Returns the element now on the page.
  Element* tapeHit(Point pos, bool touch) const;
  Element* toggleTape(Element* tape);
  // scroll to the tags with these ids on the current page and pulse them, to show where they are (a page
  //  card was opened)
  void flashPageTags(const std::vector<std::string>& tagIds);
protected:
  // the tags being placed: not in any page, painted by drawScreen with their anchor at pendingTagsPos
  std::vector<Element*> pendingTags;
  Point pendingTagsAnchor;  // the point of the stack that sits under the pointer, in the stack's own coords
  Point pendingTagsPos;  // the pointer, in the current page's coordinates
  bool placingPressed = false;
  Rect pendingTagsRect() const;  // current page coordinates
  void movePendingTags(Point pos);
  void placePendingTags(bool select);
  // a press on a to-do tag's checkbox; the release ticks it if it is still on the box
  Element* todoPressed = NULL;
  Element* todoBoxHit(Point pos, bool touch) const;  // current page coordinates
  std::vector<Rect> flashRects;  // page coordinates on flashPageNum
  int flashPageNum = -1;
  int flashTicks = 0;  // frames left of the pulse animation, counting down
  Timer* flashTimer = NULL;
  // Ephemeral pen: finished strokes fade out after the pen lifts (docs/agent/pen-and-tools.md).  Owned here,
  //  never on the page or in undo; drawn by drawScreen() with a render opacity.
  std::vector<Element*> fadeStrokes;
  int fadePageNum = -1;
  Timer* fadeTimer = NULL;
  std::chrono::steady_clock::time_point fadeStart;
  bool fadeRunning = false;
  void fadeEphemeral(Element* stroke);  // pen up: add the stroke and fade everything
  void reviveEphemeral();               // pen down: back to full opacity until the next lift
  void clearEphemeral();
  float ephemeralAlpha() const;
  void dirtyEphemeral();
  RulingRegionParams regionHandleStart;
  Point regionHandleStartPos;
  Point regionHandleStartHandle;
  // the region under construction by the region tool (a drag, like the box shape)
  Element* regionInProgress = NULL;
  bool regionButtonsShown() const;
  Point regionButtonPos(const Element* region) const;
  Element* regionButtonHit(Point pos, bool touch) const;
  void drawRegionButtons(Painter* painter);
  // re-decide which ink a selected region carries - at the start of every gesture on it, since a corner
  //  drag or new writing changes that
  void refreshRegionSelection();
  ShapeParams newShapeParams(int shapeid, Point pos) const;
  void editShapeAfterDraw(Element* shape);
  Element* touchTapTarget(Point pos) const;
  // tap on empty canvas with something on the clipboard: a "Paste" popup, shown once it is clear no second
  //  tap (double tap zoom), pen or pan followed (docs/agent/touch-input.md)
  void scheduleTapPaste(Point pos);
  bool tapPasteValid() const;
  void showTapPaste();
  void pasteAtTap();
  Timer* tapPasteTimer = NULL;
  Timestamp tapPasteTime = 0;  // ScribbleInput::initPointerTime of the tap; any later press changes it
  Point tapPastePos;  // dim coordinates
  void selectTapped(Element* target);
  Element* createShapeElement(const ShapeParams& params);
  // a chisel pen's snapped or Draw Lines shape carries the pen's nib (ShapeParams::chisel): its set angle,
  //  or with Tilt the chisel the stylus' nib (tiltAxis, when there is one).  Any other pen: unchanged
  void applyPenNib(ShapeParams& params, const Point* tiltAxis) const;
  void cancelShape();
  Point snapShapePoint(Point pos) const;
  // soft 45 degree snap of point index of a line or polyline (shapeAngleSnap); see snapShapeAngle().
  //  Drawing with the shape tool and dragging a handle snap by distance from the axis line
  //  (SHAPE_ANGLE_SNAP_DIST screen units, so it follows zoom), capped at shapeAngleSnap degrees;
  //  localPerPage converts page units to the params' units (a transformed shape's node-local ones).
  //  A recognized (hold-to-snap) line snaps by angle alone, at a fraction of shapeAngleSnap.
  Point snapShapeAngleAt(const ShapeParams& params, int index, Point pos, Dim localPerPage = 1) const;
  Point snapRecognizedAngleAt(const ShapeParams& params, int index, Point pos) const;
  // swap in a ShapeSelector when the settled selection is exactly one shape (spec 5)
  bool useShapeSelector();

  // hold-to-snap: a pen stroke held still for shapeSnapDelay seconds is recognized (shaperec.h) and
  //  replaced by a line, box or ellipse that the rest of the gesture scales; a scratch-out erases.
  //  While a snapped shape is live it is held in currStroke, so it is painted and cleaned up exactly
  //  like the shape tool's drag gesture.
  Timer* snapTimer = NULL;
  std::vector<Point> snapSamples;  // the stroke's raw input in page coordinates
  Point snapHoldPos;  // where the pen has been (roughly) still since snapHoldStart
  Timestamp snapHoldStart = 0;
  bool snapHoldUsed = false;  // this hold already ran the recognizer; wait for the pen to move on
  mutable bool angleSnapHeld = false;  // the last snapShapeAngleAt() moved its point (haptic tick on the edge)
  bool snapActive = false;  // currStroke is a snapped shape following the pen
  ShapeParams snapParams;  // the shape as recognized, before the gesture scaled it
  Point snapAnchor;  // pen position when the shape snapped
  void startShapeSnap(Point pos);
  void trackShapeSnap(Point pos);
  void stopShapeSnap();
  // returns false once there is nothing left to wait for, which stops the timer
  bool checkShapeSnap(Timestamp now);
  bool snapStroke();
  bool scratchOutOnLift(Selection& erased);
  void discardStrokeBuilder();
  // Draw Lines (ScribblePen::LINE_DRAWING, docs/agent/pen-and-tools.md): a pen press is the Line shape
  //  tool's gesture (MODE_DRAWSHAPE with SHAPE_LINE) in the pen's own color and width; set for that gesture
  bool drawLinesGesture = false;
  void scaleSnapShape(Point pos);
  void commitSnapShape();
  int scratchOut(const std::vector<Point>& area);

  // for groupStrokes
  std::vector<Element*> recentStrokes;
  Dim strokeGroupYCenter = 0;
  typedef std::vector<Element*>::iterator RecentStrokesIter;

  // back/fwd navigation lives in ScribbleDoc::jumpHistory; these two feed and use it
  JumpLocation currentLocation() const;
  void recordJumpTo(int destPage);
  void restoreLocation(const JumpLocation& location);

  // experimental feature to select N most recent strokes
  int recentStrokeSelPos = -1;
#if !PLATFORM_MOBILE
  static bool staticInited;
  static std::unique_ptr<SDL_Cursor, SDL_Cursor_Deleter> penCursor;
  static std::unique_ptr<SDL_Cursor, SDL_Cursor_Deleter> panCursor;
  static std::unique_ptr<SDL_Cursor, SDL_Cursor_Deleter> eraseCursor;
  // (re)builds eraseCursor at ERASER_RADIUS
  static void makeEraserCursor();
#endif
public:
  // radius of every eraser (stroke, ruled, free, ruled free) and of its cursor, in screen units: the size
  //  picked on the eraser options row.  One radius, so the ring the user sees is what is erased
  static Dim ERASER_RADIUS;
  static void setEraserRadius(Dim radius);
  // a scratch-out erases a stroke when more than this fraction of the stroke's length lies inside the
  //  scratch-out's hull; at or below it the stroke was only grazed and is left (pen-and-tools.md)
  static constexpr Dim SCRATCHOUT_MIN_OVERLAP = 0.02;
  // the fraction (0..1) of s's length inside `polygon` (page coordinates): flattened path length, so a
  //  filled pen stroke counts its outline, a stroked path its centre line; a group sums its children
  static Dim scratchOutOverlap(Element* s, const std::vector<Point>& polygon);
protected:
  static const Dim PATHSELECT_RADIUS;
  static const Dim MIN_LASSO_POINT_DIST;
  static const Dim GROW_STEP;
  static const Dim GROW_TRIGGER;  // in multiples of GROW_STEP or ruling
  static const Dim GROW_EXTRA;  // in multiples of GROW_STEP or ruling
  static const Dim AUTOSCROLL_BORDER;
  static const Dim MIN_CURSOR_RADIUS;
public:
  // around the pages; must match --canvas in ugui/theme.cpp.  BACKGROUND_COLOR is set from
  //  ScribbleApp::loadConfig(), to one of the other two; those change only in the Qt host, which puts its own
  //  scheme's colors there (SumiHost::setCanvasBackground)
  static Color BACKGROUND_COLOR_DARK;
  static Color BACKGROUND_COLOR_LIGHT;
  static Color BACKGROUND_COLOR;
  // how a collapsed page end is marked (config collapsePageCue, drawCollapseCue())
  enum CollapseCue { CUE_NONE = 0, CUE_STACK = 1, CUE_CORNER = 2, CUE_WAVE = 3, CUE_BUTTON = 4 };
  // the expand button on a collapsed page's end (CUE_BUTTON); the Qt host sets its scheme's colors
  //  (SumiHost::setCollapseButtonColors)
  static Color COLLAPSE_BUTTON_COLOR;
  static Color COLLAPSE_BUTTON_ICON_COLOR;
  // the canvas's night mode map, or NULL - for UI that shows document colors (pen swatches)
  const ColorMap* nightColorMap() { return viewColorMap(); }
};
