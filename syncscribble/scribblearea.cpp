#include "scribblearea.h"

#include "usvg/svgpainter.h"
#include "scribbledoc.h"
#include "scribbleapp.h"
#include "screenshot.h"
#include "mainwindow.h"
#include "scribblewidget.h"
#include "pageextents.h"
#include "scribblesync.h"
#include "strokebuilder.h"
#include "shaperec.h"
#include "erasegeom.h"
#include <fstream>
#if SUMI_QT_HOST
#include "qthost/qthost_core.h"
#define HAPTIC_TICK() SumiHost::hapticTick()
#else
#define HAPTIC_TICK() ((void)0)
#endif


Dim ScribbleArea::ERASER_RADIUS = 7;
const Dim ScribbleArea::PATHSELECT_RADIUS = 7;
const Dim ScribbleArea::MIN_LASSO_POINT_DIST = 2;
const Dim ScribbleArea::GROW_STEP = 40;
const Dim ScribbleArea::GROW_TRIGGER = 1.625;  // in multiples of GROW_STEP or ruling
const Dim ScribbleArea::GROW_EXTRA = 2.5;  // in multiples of GROW_STEP or ruling
const Dim ScribbleArea::AUTOSCROLL_BORDER = 60;
const Dim ScribbleArea::MIN_CURSOR_RADIUS = 2;
Color ScribbleArea::BACKGROUND_COLOR_DARK = 0xFF333333;
Color ScribbleArea::BACKGROUND_COLOR_LIGHT = 0xFFBBBBBB;
Color ScribbleArea::BACKGROUND_COLOR = ScribbleArea::BACKGROUND_COLOR_DARK;
Color ScribbleArea::COLLAPSE_BUTTON_COLOR = 0xFF444444;
Color ScribbleArea::COLLAPSE_BUTTON_ICON_COLOR = Color::WHITE;

Image* ScribbleArea::watermark = NULL;
#if !PLATFORM_MOBILE
bool ScribbleArea::staticInited = false;
struct SDL_Cursor_Deleter { void operator()(void* x) { if(x) SDL_FreeCursor(static_cast<SDL_Cursor*>(x)); } };
std::unique_ptr<SDL_Cursor, SDL_Cursor_Deleter> ScribbleArea::penCursor;
std::unique_ptr<SDL_Cursor, SDL_Cursor_Deleter> ScribbleArea::panCursor;
std::unique_ptr<SDL_Cursor, SDL_Cursor_Deleter> ScribbleArea::eraseCursor;

void ScribbleArea::makeEraserCursor()
{
  const Dim eraserradius = ERASER_RADIUS/unitsPerPx;
  Image eraserimg(int(2*eraserradius + 3), int(2*eraserradius + 3));
  Painter eraserpaint(Painter::PAINT_SW | Painter::NO_TEXT, &eraserimg);
  eraserpaint.setBackgroundColor(Color::TRANSPARENT_COLOR);
  eraserpaint.beginFrame();
  eraserpaint.setAntiAlias(true);
  eraserpaint.setFillBrush(Color::WHITE);
  eraserpaint.setStrokeBrush(Color::BLACK);
  eraserpaint.setStrokeWidth(1);
  eraserpaint.drawPath(Path2D().addEllipse(eraserradius + 1, eraserradius + 1, eraserradius, eraserradius));
  eraserpaint.endFrame();
  SDL_Surface* erasersurf = SDL_CreateRGBSurfaceFrom((void*)eraserimg.bytes(),
      eraserimg.width, eraserimg.height, 32, 4*eraserimg.width, Color::R, Color::G, Color::B, Color::A);
  SDL_Cursor* cursor = SDL_CreateColorCursor(erasersurf, int(eraserradius + 1.5), int(eraserradius + 1.5));
  SDL_FreeSurface(erasersurf);
  // the old one may be showing: swap before it is freed
  if(eraseCursor && SDL_GetCursor() == eraseCursor.get())
    SDL_SetCursor(cursor);
  eraseCursor.reset(cursor);
}
#endif

void ScribbleArea::setEraserRadius(Dim radius)
{
  if(radius == ERASER_RADIUS)
    return;
  ERASER_RADIUS = radius;
#if !PLATFORM_MOBILE
  if(staticInited)
    makeEraserCursor();
#endif
}

ScribbleArea::ScribbleArea() : ScribbleView()
{
  currMode = MODE_NONE;
  // always need hover events to check for mouse motion so we can reset cursor to default
  scribbleInput->enableHoverEvents = true;
}

ScribbleArea::~ScribbleArea()
{
  if(focusExpandTimer && ScribbleApp::gui)
    ScribbleApp::gui->removeTimer(focusExpandTimer);
  if(measureTimer && ScribbleApp::gui)
    ScribbleApp::gui->removeTimer(measureTimer);
  stopExpandAnim();
}

// Members that are affected by config values get set here.  Right now, these are just config values that are
//  accessed very frequently and so "cached"
void ScribbleArea::loadConfig(ScribbleConfig* _cfg)
{
  ScribbleView::loadConfig(_cfg);
  pageSpacing = cfg->Float("pageSpacing");
  viewMode = (viewmode_t)cfg->Int("viewMode");
  centerPages = cfg->Bool("centerPages");
  growExtraLines = std::max(Dim(0), Dim(cfg->Float("growExtraLines", 2.5f)));
  collapsePageEnds = cfg->Bool("collapsePageEnds");
  if(!collapsePageEnds)
    expandedPages.clear();
  if(!collapsePageEnds)
    unseenNewPages.clear();
  collapseCue = cfg->Int("collapsePageCue");
  reflowWordSep = cfg->Float("minWordSep", 0.3f);
  selColMode = RuledSelector::ColMode(cfg->Int("columnDetectMode"));
  RuledSelector::separatorEndsSection = cfg->Bool("separatorEndsReflow");
  drawCursor = cfg->Int("drawCursor");
  //scribbleInput->enableHoverEvents = (drawCursor == 2);
#ifdef ONE_TIME_TIPS
  showHelpTips = scribbleDoc->scribbleMode && (app->oneTimeTip("ghostpage") || app->oneTimeTip("scalesel") ||
      app->oneTimeTip("rotatesel") || app->oneTimeTip("movesel") || app->oneTimeTip("imagesel") ||
      app->oneTimeTip("rectsel"));
#endif
  // this is done here because we need to update immediately when pen is detected
  RectSelector::HANDLE_PAD = cfg->Int("singleTouchMode") == INPUTMODE_DRAW ? 8 : 4;

#if !PLATFORM_MOBILE
  if(!staticInited) {
    staticInited = true;
    // cursors
    const Dim penradius = MIN_CURSOR_RADIUS/unitsPerPx;

    Image penimg(int(2*penradius + 3.5), int(2*penradius + 3.5));
    Painter penpaint(Painter::PAINT_SW | Painter::NO_TEXT, &penimg);
    penpaint.setBackgroundColor(Color::TRANSPARENT_COLOR);
    penpaint.beginFrame();
    penpaint.setStroke(Color::WHITE, 1);
    penpaint.setFillBrush(Color::BLACK);
    penpaint.drawPath(Path2D().addEllipse(penradius + 1, penradius + 1, penradius+0.5, penradius+0.5));
    penpaint.endFrame();
    SDL_Surface* pensurf = SDL_CreateRGBSurfaceFrom((void*)penimg.bytes(),
        penimg.width, penimg.height, 32, 4*penimg.width, Color::R, Color::G, Color::B, Color::A);
    penCursor.reset(SDL_CreateColorCursor(pensurf, int(penradius + 1.5), int(penradius + 1.5)));
    SDL_FreeSurface(pensurf);

    makeEraserCursor();

    panCursor.reset(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND));
  }
#endif
#ifdef SCRIBBLE_IAP
  if(!watermark && !iosIsPaid()) {
    Dim w = 227, h = 113;
    watermark = new Image(w, h, Image::PNG);
    Painter wmpaint(Painter::PAINT_SW, watermark);
    wmpaint.setBackgroundColor(0x00FFFFFF);  //Color::TRANSPARENT_COLOR);
    wmpaint.beginFrame();
    wmpaint.setFontSize(40);
    //wmpaint.setCompOp(Painter::CompOp_Src);  // don't blend w/ BG
    //nvgGlobalCompositeBlendFuncSeparate(Painter::vg, NVG_ONE, NVG_ZERO, NVG_ONE, NVG_ONE_MINUS_SRC_ALPHA);
    wmpaint.setFillBrush(Color(0xFF000000));
    wmpaint.setStroke(Color(0xFFFFFFFF), 1.0);
    wmpaint.rotate(-45*M_PI/180.0);
    for(Dim y = 0; y < h + w; y += 40) {
      for(Dim x = 0; x < 2*y && x < 1.414*w; x += 400)
        wmpaint.drawText(x - y + 20, y, "Sumi");
    }
    wmpaint.endFrame();
    // fill + stroke w/ alpha < 1 doesn't give desired effect...
    int nbytes = watermark->dataLen();
    unsigned char* bytes = watermark->bytes();
    for(int ii = 3; ii < nbytes; ii += 4)
      bytes[ii] >>= 3;  // alpha /= 8
  }
#endif
}

void ScribbleArea::reset()
{
  doCancelAction();
  recentStrokes.clear();  // occasionally saw crashes ... document being opened while still in MODE_STROKE?
  if(currSelection)
    clearSelection();
  // tags picked for the old notebook must not land in the one being opened; not cancelTagPlacement(), whose
  //  refresh would touch the document mid-switch - the SetDoc refresh takes the hint down
  for(Element* s : pendingTags)
    s->deleteNode();
  pendingTags.clear();
  placingPressed = false;
  todoPressed = NULL;
  currPage = NULL;
  // collapsed page ends: the next document starts with every page collapsed except the one in focus
  expandedPages.clear();
  unseenNewPages.clear();
  collapsedHeights.clear();
  shownPages.clear();
  collapseLaidOut = collapseHeldByPinch = false;
  stopExpandAnim();
  measureNext = 0;
  if(measureTimer && ScribbleApp::gui)
    ScribbleApp::gui->removeTimer(measureTimer);
  measureTimer = NULL;
}

Page* ScribbleArea::page(int n) const
{
  return n < numPages() ? scribbleDoc->document->pages[n] : NULL;
}

int ScribbleArea::numPages() const
{
  return scribbleDoc->document->numPages();
}

// changed from 375x625 and 0.5 zoom to 240x400 and 0.32 zoom to decrease thumbnail size
void ScribbleArea::drawThumbnail(Image* dest)
{
  bool thumbtest = cfg->Int("saveThumbnail") == 2;
  int srgb = thumbtest ? Painter::SRGB_AWARE : 0;  // disable sRGB for better contrast
  Painter thumbpaint(Painter::PAINT_SW | srgb, dest);
  thumbpaint.useImageProxies = true;  // a page scan is drawn from a small copy, not decoded at full size
  thumbpaint.beginFrame();
  thumbpaint.save();
  // aliasing in thumbnails is quite noticible on high-DPI displays
  thumbpaint.setAntiAlias(true);
  // thumbPaint.reset();  -- should make thumbPaint a member of ScribbleArea
  Rect dirty = thumbpaint.deviceRect;
  // the whole page, not the view: the document list draws every preview in a page-shaped frame
  //  (cover.h), so the page is scaled to fill dest and what does not fit is cut off at the right or
  //  bottom - a page of dest's proportions loses nothing, and there is never gray space around it.  The
  //  page is the one being viewed, or the first with thumbFirstPage.
  int pagenum = cfg->Bool("thumbFirstPage") ? 0 : currPageNum;
  Page* thumbPage = viewMode == VIEWMODE_SINGLE ? currPage : page(pagenum);
  Dim scale = std::max(dirty.width()/thumbPage->width(), dirty.height()/thumbPage->height());
  dirty.right /= scale;
  dirty.bottom /= scale;
  // a thumbnail shows the whole page, never a collapsed end: lay out at full heights until it is drawn
  fullPageLayout = true;
  Point savedCurrOrigin(currPageXOrigin, currPageYOrigin);  // drawImage()'s current page shortcut uses it
  Point fullCurrOrigin = getPageOrigin(currPageNum);
  currPageXOrigin = fullCurrOrigin.x;
  currPageYOrigin = fullCurrOrigin.y;
  Point dimpos = getPageOrigin(viewMode == VIEWMODE_SINGLE ? currPageNum : pagenum);
  dirty.translate(dimpos.x, dimpos.y);
  // this doesn't handle split view case in general!
  Element::FORCE_NORMAL_DRAW = true;  // suppress STROKEDRAW_SEL
  // setup painter
  thumbpaint.scale(scale, scale);
  thumbpaint.translate(-dimpos.x, -dimpos.y);
  drawImage(&thumbpaint, dirty);  // draw content
  // draw page number
  thumbpaint.restore();
  Element::FORCE_NORMAL_DRAW = false;
  fullPageLayout = false;
  currPageXOrigin = savedCurrOrigin.x;
  currPageYOrigin = savedCurrOrigin.y;
  // saveThumbnail == 2 for tests to hide page number
  /*if(cfg->Int("saveThumbnail") != 2) {
    dirty = thumbpaint.getSize();
    int dd = int(5*preScale + 0.5);  // text offset
    int n = cfg->Bool("thumbFirstPage") ? 0 : currPageNum;  // or hide page num if thumbFirstPage?
    thumbpaint.setBrush(Brush(TEXT_FG_COLOR));
    thumbpaint.setFontSize(fontSize);
    thumbpaint.setTextAlign(Painter::AlignRight | Painter::AlignBottom);
    drawTextwithBG(&thumbpaint, fstring("%d / %d", n+1, numPages()).c_str(),
        dirty.right - dd, dirty.bottom - dd, TEXT_FG_COLOR, TEXT_BG_COLOR);
  }*/
  thumbpaint.endFrame();
}

Point ScribbleArea::getPageOrigin(int pagenum) const
{
  Point origin(0, 0);
  Page* p = pagenum == numPages() ? scribbleDoc->ghostPage.get() : page(pagenum);
  if(viewMode == VIEWMODE_SINGLE || !p) {}
  else if(viewMode == VIEWMODE_VERT) {
    if(centerPages)
      origin.x = (contentWidth - p->width())/2;
    for(int ii = 0; ii < pagenum; ii++)
      origin.y += pageLayoutHeight(page(ii)) + pageSpacing;
  }
  else if(viewMode == VIEWMODE_HORZ) {
    if(centerPages)
      origin.y = (contentHeight - p->height())/2;
    for(int ii = 0; ii < pagenum; ii++)
      origin.x += page(ii)->width() + pageSpacing;
  }
  return origin;
}

void ScribbleArea::zoomCenter(Dim newZoom, bool snap)
{
  {
    ViewChange change(this);
    zoomTo(newZoom, getViewWidth()/2, getViewHeight()/2);
    if(snap)
      roundZoom(getViewWidth()/2, getViewHeight()/2);
  }
  uiChanged(UIState::Zoom);
  doRefresh();
}

// a fit width/height snap that changes the zoom by less than this is jitter from a two finger pan, not a
//  snap the user can see, so it must not move the view (see roundZoom())
static constexpr Dim ZOOM_SNAP_ALIGN_MIN = 0.02;

// the page exactly as wide as the view - no horzBorder margin either side (it used to leave one, so the
//  snap target had a gap on both sides; see docs/agent/navigation.md)
Dim ScribbleArea::fitWidthZoom(int pagenum) const
{
  return getViewWidth()/page(pagenum)->width()/preScale;
}

// whether a zoom gesture ending at `zoom` snaps to the fit width zoom `wzoom`: within 10% of it, unless fit
//  width is itself within 5% of 100%, or zoom rounds to the 100% step - 100% always has priority.  This is
//  the one predicate behind the snap (roundZoom()) and the "Fit" toast, so the toast never promises a snap
//  that does not happen
bool ScribbleArea::snapsToFitWidth(Dim zoom, Dim wzoom) const
{
  if(cfg->Bool("continuousZoom"))
    return false;
  if(!(wzoom < 1.1*zoom && zoom < 1.1*wzoom && (wzoom > 1.05 || wzoom < 0.95)))
    return false;
  return zoomSteps[nearestZoomStep(zoom)] != 1;
}

// the toast judges the same page the snap will fit: the one at the middle of the view (see roundZoom())
bool ScribbleArea::nearFitWidth() const
{
  if(numPages() < 1)
    return false;
  return snapsToFitWidth(mZoom, fitWidthZoom(dominantPageNum()));
}

// line the page up with the view after a fit snap, but only across the scroll direction (horizontally in
//  the usual vertical layout) - never along it, so the reading position never jumps
void ScribbleArea::alignFitPage(int pagenum, bool fitWidth)
{
  // this does not make the page current: the pan below leaves that to dominantPageNum(), the page at the
  //  middle of the view (keepPageAtMiddle() makes sure that is still the snapped page)
  if(numPages() < 1)
    return;
  pagenum = std::max(0, std::min(pagenum, numPages() - 1));
  Rect pageRect = page(pagenum)->rect().translate(getPageOrigin(pagenum));
  Point screenCenter = screenToDim(Point(getViewWidth()/2, getViewHeight()/2));
  Point shift(0, 0);  // in dim units, the amount the page moves on screen
  if(viewMode != VIEWMODE_HORZ)
    shift.x = fitWidth ? (screenToDim(Point(0, 0)).x - pageRect.left) : (screenCenter.x - pageRect.center().x);
  if(viewMode != VIEWMODE_VERT && !fitWidth)
    shift.y = screenCenter.y - pageRect.center().y;
  if(shift.x != 0 || shift.y != 0)
    doPan(shift.x*mScale, shift.y*mScale);
}

// After a zoom snap: if the snap carried the middle of the view off `pagenum` (the page the user was on),
//  scroll just far enough along the scroll direction to bring it back to that page's edge, so the page
//  stays current.  A snap zooms about the gesture point, not the middle, so a step or fit rounding of up
//  to ~12% moves the middle by that fraction of its distance from the fingers - enough to cross a page
//  boundary, which made the neighbour current ("sent to another page").  Nothing moves when the middle is
//  still on the page, so the reading position only changes when it would otherwise have left the page
void ScribbleArea::keepPageAtMiddle(int pagenum)
{
  if(viewMode == VIEWMODE_SINGLE || pagenum < 0 || pagenum >= numPages() || dominantPageNum() == pagenum)
    return;
  const bool horz = viewMode == VIEWMODE_HORZ;
  Point middle = screenToDim(screenRect).center();
  Point origin = getPageOrigin(pagenum);
  // the page owns the gap after it (dimToPageNum()); stay a pixel inside, as the limits are floating point
  Dim inset = 1/mScale;
  Dim start = (horz ? origin.x : origin.y) + inset;
  Dim end = (horz ? origin.x + page(pagenum)->width() : origin.y + pageLayoutHeight(page(pagenum))) + pageSpacing - inset;
  Dim pos = horz ? middle.x : middle.y;
  Dim target = std::max(start, std::min(pos, end));
  // panning by +d moves the content by d on screen, so the document point at the middle moves by -d
  Dim d = (pos - target)*mScale;
  doPan(horz ? d : 0, horz ? 0 : d);
}

void ScribbleArea::roundZoom(Dim px, Dim py)
{
  ViewChange change(this);
  // should we still snap to width, height if continuous zoom enabled? use continuousZoom > 1?
  if(cfg->Bool("continuousZoom"))
    return;
  if(numPages() < 1) {
    ScribbleView::roundZoom(px, py);
    return;
  }
  // Snap for the page the user is on when the gesture ends: the one at the middle of the view, which the
  //  pans during the gesture have already made current.  This used to be the page under the gesture point,
  //  a neighbour whenever the fingers were over one (and NULL past the last page: a crash)
  int pagenum = dominantPageNum();
  Dim wzoom = fitWidthZoom(pagenum);
  Dim hzoom = getViewHeight()/page(pagenum)->height()/preScale;
  Dim zoom = mZoom;
  bool fitWidth = snapsToFitWidth(zoom, wzoom);
  ScribbleView::roundZoom(px, py);
  bool fitHeight = !fitWidth && hzoom < 1.1*zoom && zoom < 1.1*hzoom && (hzoom > 1.05 || hzoom < 0.95);
  // zoom = 100% always has priority
  if(mZoom == 1 || (!fitWidth && !fitHeight)) {
    keepPageAtMiddle(pagenum);
    return;
  }
  Dim fitZoom = fitWidth ? wzoom : hzoom;
  // like a zoom step, the fit zoom is taken about the gesture point, so the content under the fingers stays
  //  put. Aligning the page to the view is then done only across the scroll direction (horizontally in the
  //  usual vertical layout), and only when the zoom really changed: a two finger pan at fit zoom always
  //  changes the zoom by a hair, and fit height used to center the whole page, so the view jumped along
  //  the page with no visible zoom snap (see docs/agent/navigation.md).  At or below fit width the
  //  horizontal pan is locked anyway (updateContentDim()), so a fit width page is flush regardless
  zoomTo(fitZoom, px, py);
  if(std::abs(fitZoom/zoom - 1) >= ZOOM_SNAP_ALIGN_MIN)
    alignFitPage(pagenum, fitWidth);
  keepPageAtMiddle(pagenum);
}

// the zoom button's tap in the Qt UI: fit width of the page at the middle of the view, exactly what the
//  snap does (the snap is skipped by continuousZoom, an explicit request is not)
void ScribbleArea::zoomFitWidth()
{
  if(numPages() < 1)
    return;
  ViewChange change(this);
  int pagenum = dominantPageNum();
  zoomTo(fitWidthZoom(pagenum), getViewWidth()/2, getViewHeight()/2);
  zoomStepsIdx = nearestZoomStep(mZoom);
  alignFitPage(pagenum, true);
  keepPageAtMiddle(pagenum);
  uiChanged(UIState::Zoom);
}

// Ctrl+wheel: no step rounding (the wheel is continuous), only the snap to fit width the toast promised
void ScribbleArea::wheelZoomFinish(Dim px, Dim py)
{
  bool snap = nearFitWidth();
  showFitHint(false);
  if(!snap)
    return;
  ViewChange change(this);
  int pagenum = dominantPageNum();  // the page the toast judged; see roundZoom()
  zoomTo(fitWidthZoom(pagenum), px, py);
  zoomStepsIdx = nearestZoomStep(mZoom);
  alignFitPage(pagenum, true);
  keepPageAtMiddle(pagenum);
  uiChanged(UIState::Zoom);
}

// At or below fit width there is no horizontal pan at all: the pages in view are centered, which at exactly
//  fit is flush with both edges.  Without this the horzBorder margins left 2*horzBorder of sideways play
//  between fit width and the zoom where the page is that much narrower than the view.  "Fit" is judged by
//  the widest page *in view*, not contentWidth (the widest page in the document): one landscape page must
//  not unlock sideways panning on every portrait page, so this is rechecked on every pan.  Not in the
//  horizontal layout, where horizontal is the scroll direction.  Half a pixel of tolerance, as fit width is
//  computed in floating point.  Returns true if the limits changed
bool ScribbleArea::updateHorzPanLock()
{
  Dim minx = freeMinOriginX, maxx = freeMaxOriginX;
  Dim viewwidth = getViewWidth();
  if(viewMode != VIEWMODE_HORZ && numPages() > 0) {
    Dim viswidth = 0;
    if(viewMode == VIEWMODE_SINGLE)
      viswidth = currPage->width();
    else {
      int firstvis = dimToPageNum(Point(0, viewportRect.top));
      int lastvis = std::min(dimToPageNum(Point(0, viewportRect.bottom)), numPages() - 1);
      for(int ii = firstvis; ii <= lastvis; ++ii)
        viswidth = std::max(viswidth, page(ii)->width());
    }
    // pages are centered in contentWidth with centerPages, else left aligned at 0
    if(viswidth > 0 && viswidth*mScale <= viewwidth + 0.5)
      minx = maxx = (viewwidth - (centerPages ? contentWidth : viswidth)*mScale)/2;
  }
  bool changed = minx != minOriginX || maxx != maxOriginX;
  minOriginX = minx;
  maxOriginX = maxx;
  return changed;
}

// The current page is the page containing the point at the middle of the view (along the scroll axis, which
//  is all dimToPageNum() looks at).  The gap below (or right of) a page belongs to that page, so while the
//  middle is in a gap the page above stays current; past the last page the last page is current and before
//  the first the first.  The result depends only on the view, so it cannot flicker.  Single page view:
//  the current page is the view.
int ScribbleArea::dominantPageNum() const
{
  int npages = numPages();
  if(viewMode == VIEWMODE_SINGLE || npages < 1)
    return currPageNum;
  Rect view = screenToDim(screenRect);
  if(!view.isValid())
    return currPageNum;
  Point middle = view.center();
  return std::max(0, std::min(dimToPageNum(middle), npages - 1));
}

void ScribbleArea::doPan(Dim dx, Dim dy)
{
  ScribbleView::doPan(dx, dy);
  // the pages now in view may lock (or unlock) sideways panning; pan by 0 to clamp to the new limits
  if(updateHorzPanLock())
    ScribbleView::doPan(0, 0);
  if(viewChangeDepth == 0)
    viewChanged();
}

void ScribbleArea::viewChanged()
{
  lastActivity = mSecSinceEpoch();
  if(!scribbleDoc || !scribbleDoc->document || numPages() < 1)
    return;
  // collapsed page ends: pages that left the view collapse again (the view compensates), and the page
  //  in focus expands once the view rests
  if(!updatingCollapse && collapseActive()) {
    updateCollapsedPages();
    scheduleFocusExpand();
    scheduleMeasure();
  }
  else if(!updatingCollapse)
    updateCollapsedPages();  // turned off or another view mode: back to full pages
  if(viewMode == VIEWMODE_SINGLE || (currMode != MODE_NONE && currMode != MODE_PAN))
    return;

  // Only a view that moved picks the page again: pageSizeChanged() pans by 0 (e.g. when a page grows
  //  after a stroke), and that must not take the current page away from the one just drawn on.  An
  //  explicit navigation (holdPageNum) records its view too, so the page it chose survives until a scroll
  Rect view = screenToDim(screenRect);
  if(view != pageChoiceView) {
    pageChoiceView = view;
    int dominant = holdPageNum ? currPageNum : dominantPageNum();
    if(dominant != currPageNum) {
      setPageNum(dominant);
      uiChanged(UIState::Pan);
    }
  }
#ifdef ONE_TIME_TIPS
  Rect screenrect = view;
  screenrect.pad(-screenrect.width()/6, -screenrect.height()/6);
  if(showHelpTips && dimToPageNum(Point(screenrect.right, screenrect.bottom + 80)) == numPages()) {
    app->oneTimeTip("ghostpage", Point(screenRect.center().x, screenRect.bottom + 80),
      _("Double tap or drag selection here to add a new page."));
  }
#endif
}

void ScribbleArea::pageSizeChanged()
{
  repaintAll();
  updateContentDim();
  ScribbleView::pageSizeChanged();
  // a page that grew, shrank, appeared or was loaded can change what is collapsed (ScribbleView's
  //  doPan(0, 0) above usually ran it already; this covers a view that did not pan)
  updateCollapsedPages();
  Point origin = getPageOrigin(currPageNum);
  currPageXOrigin = origin.x;
  currPageYOrigin = origin.y;
  // zoom, page number now displayed by UI, so must update
  uiChanged(UIState::PageSizeChange);
}

// pageCountChanged handles change in number or ordering of pages - tries to preserve view position
// pagenum indicates that page that was inserted or removed
void ScribbleArea::pageCountChanged(int pagenum, int prevpages)
{
  int prevpagenum = currPageNum;
  Point prevpos = dimToPageDim(screenToDim(Point(0,0)));
  // make sure current page is valid and consistent with page number
  setPageNum(currPageNum);
  pageSizeChanged();
  int currpages = numPages();
  if(prevpages >= 0 && pagenum >= 0 && prevpages != currpages && pagenum <= prevpagenum)
    prevpagenum += prevpages < currpages ? 1 : -1;
  // (jumpHistory entries are clamped to the page count when they are restored)
  // don't jump if first or last page removed
  if(prevpagenum < 0)
    gotoPage(-1);  // go to beginning of first page
  else if(currpages < prevpages && pagenum >= currpages)
    gotoPage(currpages);  // go to end of last page
  else
    gotoPos(prevpagenum, prevpos, false);
}

void ScribbleArea::setPageDims(Dim width, Dim height, bool pending)
{
  PageProperties props = currPage->getProperties();
  if((width <= 0 || props.width == width) && (height <= 0 || props.height == height))
    return;
  props.width = width > 0 ? width : props.width;
  props.height = height > 0 ? height : props.height;
  currPage->setProperties(&props);
  if(pending)
    scribbleDoc->repaintAll();
  else
    scribbleDoc->pageSizeChanged();
}

void ScribbleArea::nextPage(bool appendnew)
{
  // Note that we don't append a new page if the current page is empty
  if(currPageNum < numPages() - 1)
    gotoPage(currPageNum + 1);
  else if(appendnew && currPage->strokeCount() > 0)
    scribbleDoc->newPage();
}

void ScribbleArea::prevPage()
{
  if(currPageNum > 0)
    gotoPage(currPageNum - 1);
}

void ScribbleArea::setPageNum(int pagenum)
{
  // should be a Document::getPageCount() method!
  int totalpages = numPages();
  if(totalpages < 1) return;
  pagenum = std::max(0, std::min(pagenum, totalpages - 1));
  // on page insertion and deletion, page numbering changes, so also compare pointers
  if(currPage != page(pagenum) || currPageNum != pagenum) {
    // process recent strokes before changing page
    groupStrokes();
    finishShape();  // a multi-point shape belongs to the page it was started on
    currPage = page(pagenum);
    currPageNum = pagenum;
    currPage->ensureLoaded();  // needed for memory usage check if nothing else
    if(viewMode == VIEWMODE_SINGLE)
      pageSizeChanged();
    else {
      Point origin = getPageOrigin(currPageNum);
      currPageXOrigin = origin.x;
      currPageYOrigin = origin.y;
    }
    if(!currSelection)
      currSelPageNum = currPageNum;
    // page number must be updated in UI
    uiChanged(UIState::PageNumChange);
  }
}

void ScribbleArea::expandDown()
{
  Dim ystep = currPage->yruling() > 0 ? currPage->yruling() : GROW_STEP;
  scribbleDoc->startAction(currPageNum);
  setPageDims(-1, currPage->height() + (GROW_EXTRA+1)*ystep);
  scribbleDoc->endAction();
}

void ScribbleArea::expandRight()
{
  Dim xstep = currPage->xruling() > 0 ? currPage->xruling() : GROW_STEP;
  scribbleDoc->startAction(currPageNum);
  setPageDims(currPage->width() + (GROW_EXTRA+1)*xstep, -1);
  scribbleDoc->endAction();
}

// seems like some of the code here belongs in Page class
void ScribbleArea::growPage(Rect bbox, Dim maxdx, Dim maxdy, bool pending, bool insSpace)
{
  // a page whose background is an image (PDF, scan) is the size of that image: writing near its edge
  //  must not add blank paper past it.  Insert Space pushing content off the page still grows it, as do
  //  Expand Down/Right
  if(!insSpace && currPage->hasImageBackground())
    return;
  Dim newwidth = -1;
  Dim newheight = -1;
  Dim xstep = currPage->xruling() > 0 ? currPage->xruling() : GROW_STEP;
  Dim ystep = currPage->yruling() > 0 ? currPage->yruling() : GROW_STEP;
  // growExtraLines empty lines stay below the lowest content (right of the rightmost); the trigger keeps
  //  its old ratio to them (1.625 of 2.5 lines), so fewer kept lines also grow the page later
  Dim trigger = GROW_TRIGGER/GROW_EXTRA*growExtraLines;
  if(cfg->Bool("growDown") && currPage->height() - bbox.bottom < trigger*ystep)
    newheight = heightForContent(currPage, bbox.bottom);
  if(cfg->Bool("growRight") && currPage->width() - bbox.right < trigger*xstep)
    newwidth = xstep * (int)(bbox.right/xstep + 1) + growExtraLines*xstep;
  if(maxdx >= 0) newwidth = std::min(currPage->width() + maxdx, newwidth);
  if(maxdy >= 0) newheight = std::min(currPage->height() + maxdy, newheight);
  if(newheight > currPage->height() || newwidth > currPage->width())
    setPageDims(newwidth, newheight, pending);
}

Dim ScribbleArea::heightForContent(const Page* pg, Dim bottom) const
{
  return heightForLines(pg->yruling() > 0 ? pg->yruling() : GROW_STEP, bottom, growExtraLines);
}

Dim ScribbleArea::heightForLines(Dim ystep, Dim bottom, Dim extraLines)
{
  return ystep * (int)(bottom/ystep + 1) + extraLines*ystep;
}

// Collapsed page ends (docs/agent/paper.md, "Collapsed page ends").  Display only: nothing here touches a
//  page, its size or the undo history - the layout (getPageOrigin(), dimToPageNum(), updateContentDim(),
//  drawImage()) asks pageLayoutHeight() instead of Page::height(), and saving, export, sync and the
//  sidebar never see it.
Dim ScribbleArea::pageLayoutHeight(const Page* pg) const
{
  if(collapsedHeights.empty() || fullPageLayout || viewMode != VIEWMODE_VERT)
    return pg->height();
  auto it = collapsedHeights.find(pg->uid);
  return it == collapsedHeights.end() ? pg->height() : std::min(it->second, pg->height());
}

// Which pages are collapsed: every page except those in expandedPages, a page with an image background
//  (a PDF or scan is the size of its image) and a page whose content is not known (Page::contentExtent();
//  one close to the view is loaded to find out, the others are measured by measurePages() in idle time).
// A page the user can see never shrinks.  An expanded page goes back to collapsed once no part of it is in
//  the view, unless it is being edited, and any other page that was in the view after the last update and
//  still is keeps at least the height it had - measured late, or its lowest ink undone.  "In the view" is
//  only meaningful for a view that is really shown, so nothing is decided inside a ViewChange, nor during
//  a pinch: the Qt host shows a scaled copy of the pane then, in which every page still has the height it
//  had when the pinch began, so all pages in the view when the fingers lift count as seen.
//  Every change is applied around `anchorPage`: its origin is kept on screen by panning by however much
//  the pages above it changed, so what is on screen does not move.  Only the anchor page itself and the
//  pages below it can move on screen, and only when the anchor page changes height (an expansion pushes
//  what is below it down).
void ScribbleArea::updateCollapsedPages(int anchorPage)
{
  bool active = collapseActive() && widget;
  if(!active)
    collapseLaidOut = false;
  if(updatingCollapse || (!active && collapsedHeights.empty()))
    return;
  if(active && (viewChangeDepth > 0 || pinchZooming)) {
    collapseHeldByPinch = collapseHeldByPinch || pinchZooming;
    return;  // viewChanged() comes back here
  }
  int npages = numPages();
  if(npages < 1) {
    collapsedHeights.clear();
    return;
  }
  updatingCollapse = true;
  if(anchorPage < 0)
    anchorPage = dominantPageNum();
  anchorPage = std::max(0, std::min(anchorPage, npages - 1));
  // the first layout after a document opens (or the option is turned on) keeps the page in focus whole,
  //  rather than collapsing it under the reader and expanding it again a moment later
  const bool firstLayout = active && !collapseLaidOut;
  if(firstLayout)
    expandedPages.insert(page(anchorPage)->uid);

  Dim oldAnchorY = 0, newAnchorY = 0;
  bool changed = false;
  Rect view = screenToDim(screenRect);
  layoutHeights.resize(npages);
  Dim margin = view.height();  // pages this close to the view are measured even if that loads them
  bool editing = currMode != MODE_NONE && currMode != MODE_PAN;
  Dim top = 0, newTop = 0;
  for(int ii = 0; ii < npages; ++ii) {
    Page* pg = page(ii);
    const Dim shown = pageLayoutHeight(pg);
    if(ii == anchorPage) {
      oldAnchorY = top;
      newAnchorY = newTop;
    }
    bool inview = top < view.bottom && top + shown + pageSpacing > view.top;
    bool nearview = top < view.bottom + margin && top + shown > view.top - margin;
    Dim height = pg->height();
    bool expanded = !active || expandedPages.count(pg->uid);
    if(active && inview)
      unseenNewPages.erase(pg->uid);
    if(active && expanded && !inview && !(editing && ii == currPageNum) && !unseenNewPages.count(pg->uid)) {
      expandedPages.erase(pg->uid);
      expanded = false;
    }
    if(!expanded) {
      const PageExtent* extent = pg->contentExtent();
      if(!extent && nearview && pg->ensureLoaded(false))
        extent = pg->contentExtent();
      if(extent && !extent->imageBackground) {
        Dim ystep = extent->yRuling > 0 ? extent->yRuling : GROW_STEP;
        Dim collapsed = pg->scaleFactor*heightForLines(ystep, extent->bottom, growExtraLines);
        // seen since the last update (or all through a pinch): not smaller than it was
        if(inview && !firstLayout && (collapseHeldByPinch
            || std::find(shownPages.begin(), shownPages.end(), pg->uid) != shownPages.end()))
          collapsed = std::max(collapsed, shown);
        height = std::min(height, collapsed);
      }
    }
    layoutHeights[ii] = height;
    changed = changed || height != shown;
    top += shown + pageSpacing;
    newTop += height + pageSpacing;
  }
  collapseLaidOut = active;
  const bool allSeen = collapseHeldByPinch;
  collapseHeldByPinch = false;
  if(changed) {
    collapsedHeights.clear();
    for(int ii = 0; ii < npages; ++ii) {
      if(layoutHeights[ii] < page(ii)->height())
        collapsedHeights[page(ii)->uid] = layoutHeights[ii];
    }
    updateContentDim();
    // panning by +d moves the content down by d on screen; the anchor page moved down by new - old
    ScribbleView::doPan(0, (oldAnchorY - newAnchorY)*mScale);
    Point origin = getPageOrigin(currPageNum);
    currPageXOrigin = origin.x;
    currPageYOrigin = origin.y;
    // the whole layout below the first changed page moved: redraw everything, the canvas layer included
    repaintAll();
    invalidateLayer();
    ScribbleView::pageSizeChanged();  // scroll limits and scroller
    view = screenToDim(screenRect);
  }
  // Pages collapsing can bring one into the view that was too far away to be measured.  It is measured now,
  //  before it is ever painted, not once it has been seen whole and may not shrink any more
  bool again = false;
  std::vector<unsigned int> seenBefore;
  seenBefore.swap(shownPages);
  top = 0;
  for(int ii = 0; active && ii < npages && top < view.bottom; ++ii) {
    Page* pg = page(ii);
    if(top + layoutHeights[ii] + pageSpacing > view.top) {
      if(!allSeen && !pg->contentExtent() && !expandedPages.count(pg->uid)
          && std::find(seenBefore.begin(), seenBefore.end(), pg->uid) == seenBefore.end() && pg->ensureLoaded(false))
        again = true;
      else
        shownPages.push_back(pg->uid);
    }
    top += layoutHeights[ii] + pageSpacing;
  }
  updatingCollapse = false;
  if(again)
    updateCollapsedPages(anchorPage);  // ends: each time at least one more page is loaded
}

// ScribbleDoc::insertPage() calls this before the view moves to the new page (which may still be outside it) and
//  again after: on the way there the page can pass through the view and leave it, and be collapsed
void ScribbleArea::keepNewPageWhole(int pagenum)
{
  if(!collapsePageEnds || pagenum < 0 || pagenum >= numPages())
    return;
  unseenNewPages.insert(page(pagenum)->uid);
  expandPage(pagenum, false);
  // expandPage() lays out only when the page was collapsed; the update also notes that it is in the view
  updateCollapsedPages(pagenum);
}

void ScribbleArea::expandPage(int pagenum, bool animate)
{
  if(!collapseActive() || pagenum < 0 || pagenum >= numPages())
    return;
  Page* pg = page(pagenum);
  if(expandedPages.insert(pg->uid).second && collapsedHeights.count(pg->uid)) {
    const Dim shown = pageLayoutHeight(pg);
    updateCollapsedPages(pagenum);
    stopExpandAnim();
    if(animate && pageLayoutHeight(pg) > shown)
      startExpandAnim(pagenum, pageLayoutHeight(pg) - shown);
    doRefresh();
  }
}

// The page unfolds and pushes the ones below it down.  Drawing only (pageDrawnHeight()): the layout is the
//  expanded one from the first frame, so a press, a pan or a scroll limit never sees the animation.
void ScribbleArea::startExpandAnim(int pagenum, Dim growth)
{
  if(!ScribbleApp::gui || !widget)
    return;
  expandAnimPage = page(pagenum)->uid;
  expandAnimGrowth = growth;
  expandAnimStart = std::chrono::steady_clock::now();
  if(!setExpandProgress(pagenum, 0)) {
    stopExpandAnim();  // it all happens below the view
    return;
  }
  expandAnimTimer = ScribbleApp::gui->setTimer(EXPAND_ANIM_FRAME_MS, NULL, expandAnimTimer, [this]() {
    const std::chrono::duration<Dim, std::milli> elapsed = std::chrono::steady_clock::now() - expandAnimStart;
    int pagenum = 0;
    while(pagenum < numPages() && page(pagenum)->uid != expandAnimPage)
      ++pagenum;
    const bool running = pagenum < numPages() && setExpandProgress(pagenum, elapsed.count()/EXPAND_ANIM_MS);
    if(!running) {
      expandAnimTimer = NULL;  // returning 0 removes it
      stopExpandAnim();
    }
    doRefresh();
    return running ? EXPAND_ANIM_FRAME_MS : 0;
  });
}

// `progress` 0 to 1 in time; false once there is nothing left to animate.  Eased out: at full speed from the
//  first frame.  Only the part that is in the view moves - the end of a tall page is far below it, and a move
//  over all of it would be past the view after a frame or two.
bool ScribbleArea::setExpandProgress(int pagenum, Dim progress)
{
  const Dim shownEnd = getPageOrigin(pagenum).y + pageLayoutHeight(page(pagenum)) - expandAnimGrowth;
  const Dim travel = std::min(expandAnimGrowth, screenToDim(screenRect).bottom - shownEnd + pageSpacing);
  const bool running = progress < 1 && travel > 0;
  const Dim left = 1 - progress;
  expandAnimProgress = running ? progress : 1;
  expandAnimHidden = running ? expandAnimGrowth - travel*(1 - left*left*left) : 0;
  repaintAll();
  invalidateLayer();
  return running;
}

void ScribbleArea::stopExpandAnim()
{
  if(expandAnimTimer && ScribbleApp::gui)
    ScribbleApp::gui->removeTimer(expandAnimTimer);
  expandAnimTimer = NULL;
  if(expandAnimHidden > 0) {
    repaintAll();
    invalidateLayer();
  }
  expandAnimPage = 0;
  expandAnimHidden = 0;
  expandAnimProgress = 1;
}

// the height drawImage() shows a page at: its layout height but for a page that is just unfolding
Dim ScribbleArea::pageDrawnHeight(const Page* pg) const
{
  const Dim height = pageLayoutHeight(pg);
  // scrolled out of the view meanwhile, it is collapsed again
  return expandAnimHidden > 0 && !fullPageLayout && pg->uid == expandAnimPage && !collapsedHeights.count(pg->uid) ?
      std::max(Dim(1), height - expandAnimHidden) : height;
}

// A finger tap on a page whose end is collapsed shows that page whole, anchored on itself: what is under the
//  finger and everything above stays put, only what is below the page's shown end moves down.  A tap, not a
//  press: scrolling is one press after the other, and each used to open the page it landed on.  A tap that
//  only stopped a fling does not count either.  pos is in Dim coordinates; true if a page was expanded.
bool ScribbleArea::expandTapped(const Point& pos)
{
  if(panStoppedFling || !collapseActive() || collapsedHeights.empty())
    return false;
  int pagenum = dimToPageNum(pos);
  if(pagenum < 0 || pagenum >= numPages() || !collapsedHeights.count(page(pagenum)->uid))
    return false;
  // only a tap on the page itself (not in the gap past its shown end)
  Dim pageTop = getPageOrigin(pagenum).y;
  if(pos.y < pageTop || pos.y > pageTop + pageLayoutHeight(page(pagenum)))
    return false;
  expandPage(pagenum);
  return true;
}

bool ScribbleArea::doTouchButton(Point pos)
{
  int pagenum = panStoppedFling ? -1 : collapseButtonHit(screenToDim(pos), true);
  if(pagenum < 0)
    return false;
  expandPage(pagenum);
  return true;
}

// the page in focus - the one at the middle of the view, the current page (dominantPageNum()) - expands
//  once the view has stayed put for FOCUS_EXPAND_DWELL_MS; every pan restarts the wait.  Not after a finger
//  scrolled: it rests between two swipes, or to read, for longer than any wait that would not feel slow, and
//  a tap opens the page at once (expandTapped())
void ScribbleArea::scheduleFocusExpand()
{
  if(!collapseActive() || !ScribbleApp::gui || !widget)
    return;
  const Rect view = screenToDim(screenRect);
  const bool scrolling = scribbleInput->scribbling == ScribbleInput::SCRIBBLING_PAN || flingV.x != 0 || flingV.y != 0;
  if(scrolling && scribbleInput->currInputSource == INPUTSOURCE_TOUCH)
    touchScrollView = view;
  if(view == touchScrollView) {  // also a later update that did not move the view
    if(focusExpandTimer)
      ScribbleApp::gui->removeTimer(focusExpandTimer);
    focusExpandTimer = NULL;
    return;
  }
  focusExpandTimer = ScribbleApp::gui->setTimer(FOCUS_EXPAND_DWELL_MS, NULL, focusExpandTimer, [this]() {
    if(!collapseActive()) {
      focusExpandTimer = NULL;
      return 0;
    }
    // still scrolling (a finger down, a fling) or in the middle of an edit, which must not see the
    //  pages move: look again later
    if(currMode != MODE_NONE || flingV.x != 0 || flingV.y != 0)
      return FOCUS_EXPAND_DWELL_MS;
    focusExpandTimer = NULL;  // returning 0 removes it
    expandPage(dominantPageNum());
    return 0;
  });
}

static constexpr int IDLE_WORK_REST_MS = 150;

bool ScribbleArea::restingForIdleWork() const
{
  return currMode == MODE_NONE && !pinchZooming && flingV.x == 0 && flingV.y == 0
      && mSecSinceEpoch() - lastActivity >= IDLE_WORK_REST_MS;
}

void ScribbleArea::scheduleMeasure()
{
  if(!collapseActive() || !ScribbleApp::gui || !widget)
    return;
  // another layer hidden or shown: what is known of unloaded pages no longer holds
  const unsigned int layersKey = scribbleDoc->document->hiddenLayersKey();
  if(layersKey != measureLayersKey) {
    measureLayersKey = layersKey;
    measureNext = 0;
  }
  while(measureNext < numPages() && page(measureNext)->contentExtent())
    ++measureNext;
  if(measureNext < numPages() && !measureTimer)
    measureTimer = ScribbleApp::gui->setTimer(MEASURE_IDLE_MS, NULL, NULL, [this]() {
      int delay = measurePages();
      if(delay <= 0)
        measureTimer = NULL;  // returning 0 removes it
      return delay;
    });
}

// One step of measuring: loads at most one page and unloads it again, so the longest the app is held up is
//  the time one page takes to load, and a notebook's memory does not grow.  Returns the ms until the next
//  step, 0 when done.  The layout is changed only at the end (or by a pan before that), not page by page.
int ScribbleArea::measurePages()
{
  // a shared session keeps references into the pages it has seen: leave loading and unloading to it
  if(!collapseActive() || !widget || !scribbleDoc || !scribbleDoc->document || scribbleDoc->scribbleSync)
    return 0;
  if(currMode != MODE_NONE || pinchZooming || flingV.x != 0 || flingV.y != 0
      || mSecSinceEpoch() - lastActivity < MEASURE_IDLE_MS)
    return MEASURE_IDLE_MS;
  while(measureNext < numPages() && page(measureNext)->contentExtent())
    ++measureNext;
  if(measureNext < numPages()) {
    Page* pg = page(measureNext++);
    if(pg->loadStatus == Page::NOT_LOADED && pg->ensureLoaded(false)) {
      pg->contentExtent();
      // nothing can refer to its content yet, as it was loaded only just now
      if(pg->dirtyCount == 0 && pg != currPage)
        pg->unload();
    }
    if(measureNext < numPages())
      return MEASURE_STEP_MS;
  }
  if(scribbleDoc->document->extentsUnsaved)
    PageExtentCache::save(scribbleDoc->document, false);
  updateCollapsedPages();
  doRefresh();
  return 0;
}

void ScribbleArea::setStrokeProperties(const StrokeProperties& props, bool undoable)
{
  // a region's selection carries ink but is not an ink selection: nothing here recolors it
  if(!currSelection || regionSelector)
    return;
  viewSelection();
  if(undoable) {
    scribbleDoc->startAction(currPageNum);
    currSelection->setStrokeProperties(props);
    scribbleDoc->endAction();
  }
  else {
    for(Element* s : currSelection->strokes)
      s->setProperties(props);
  }
  // adjust selection region to account for possible stroke width change
  currSelection->shrink();
  doRefresh();
}

ScribblePen ScribbleArea::getPenForSelection(int* dashStyle) const
{
  if(dashStyle)
    *dashStyle = ScribblePen::DASH_SOLID;
  if(!currSelection)
    return ScribblePen(Color::INVALID_COLOR, -1);
  StrokeProperties props = currSelection->getStrokeProperties();
  if(dashStyle)
    *dashStyle = props.dashStyle;
  //auto isPressurePenFn = [](const Element* t) {
  //  return t->node->hasClass(Element::FLAT_PEN_CLASS) || t->node->hasClass(Element::ROUND_PEN_CLASS);
  //};
  //bool haspressure = currSelection->getFirstElement(isPressurePenFn) != NULL;
  return ScribblePen(props.color, props.width);  //, haspressure ? ScribblePen::WIDTH_PR : 0);
}

// The following two fns are used only for shared whiteboarding at the moment (specifically, when a stroke or
//  page is deleted by another user) ... also called when stroke is moved, since that can invalidate sel BG
void ScribbleArea::invalidateStroke(Element* s)
{
  // a peer changed ink a smart scale drag is holding per-stroke state for: drop the drag, keep the selection
  auto holds = [s](const std::vector<Element*>& v) { return std::find(v.begin(), v.end(), s) != v.end(); };
  if(smartScale && (holds(smartScale->strokes) || (tempSelection && std::find(tempSelection->strokes.begin(),
      tempSelection->strokes.end(), s) != tempSelection->strokes.end()))) {
    smartScaleCancel();
    clearTempSelection();
    currMode = MODE_NONE;
  }
  RecentStrokesIter it = std::find(recentStrokes.begin(), recentStrokes.end(), s);
  if(it != recentStrokes.end())
    recentStrokes.erase(it);
  // A peer edited or deleted the region selected here.  Its selection also holds the ink it carries, so
  //  it would not empty below and would be left pointing at a region it no longer holds - drop it all,
  //  and any gesture on it, so no undo item is made for a region that may be gone.
  if(s && s == selectedRegion()) {
    regionHandleStart = RulingRegionParams();
    int modetype = ScribbleMode::getModeType(currMode);
    if(currMode == MODE_SHAPEHANDLE || modetype == MODE_MOVESEL || currMode == MODE_SCALESEL
        || currMode == MODE_SCALESELW || currMode == MODE_ROTATESEL || currMode == MODE_ROTATESELW)
      currMode = MODE_NONE;
    clearSelection();
    return;
  }
  if(currSelection && currSelection->removeStroke(s)) {
    if(currSelection->count() == 0)
      clearSelection();
    else
      currSelection->shrink();
  }
}

// note that we do not handle setting new page - that is done in the same way as local undo (pageCountChanged)
void ScribbleArea::invalidatePage(Page* p)
{
  if(smartScale && currSelection && currSelection->page == p) {
    smartScaleCancel();
    clearTempSelection();
    currMode = MODE_NONE;
  }
  if(currSelection && currSelection->page == p)
    clearSelection();
  // recent strokes are always on currPage since groupStrokes() is called in setPageNum()
  if(currPage == p)
    recentStrokes.clear();
}

bool ScribbleArea::emptyAreaMarked() const
{
  return !currSelection && !shotRegion.empty() && shotRegionPage >= 0 && shotRegionPage < numPages();
}

void ScribbleArea::clearShotRegion()
{
  if(shotRegion.empty())
    return;
  dirtyShotRegion();
  shotRegion.clear();
  shotRegionPage = -1;
  doRefresh();
}

// the outline is an overlay (drawScreen), so it is the screen that needs repainting, not the page
void ScribbleArea::dirtyShotRegion()
{
  if(shotRegion.empty() || shotRegionPage < 0 || shotRegionPage >= numPages())
    return;
  if(shotRegionPage == currPageNum)
    dirtyScreen(shotRegion.getBBox().pad(4/mZoom));
  else
    scribbleDoc->dirtyPage(shotRegionPage);
}

bool ScribbleArea::clearSelection()
{
  endSelFloat();
  clearShotRegion();
  if(!currSelection) {
    scribbleDoc->clearSelection();
    return false;
  }
  //scribbleDoc->showSelToolbar(false); ... selection toolbar is closed like a regular popup menu
  int pagenum = currPageNum;
  if(currSelPageNum != currPageNum && viewMode != VIEWMODE_SINGLE)
    setPageNum(currSelPageNum);
  // necessary for case of selection on different page since dirtyScreen
  //  uses pageDimToDim
  dirtyScreen(selBGRect.rectUnion(currSelection->getBGBBox()));
  selBGRect = Rect();
  bool hadRegion = regionSelector != NULL;
  delete currSelection;
  currSelection = NULL;
  shapeSelector = NULL;
  regionSelector = NULL;
  if(hadRegion) {
    uiChanged(UIState::SelChange);  // the region options row goes away with it
    // outside select mode the "..." chips were shown only because a region was selected
    if(!regionButtonsShown())
      scribbleDoc->repaintAll();
  }
  if(pagenum != currPageNum) {
    scribbleDoc->dirtyPage(currPageNum);
    setPageNum(pagenum);
  }
  recentStrokeSelPos = -1;
  currSelPageNum = currPageNum;
  return true;
}

bool ScribbleArea::clearTempSelection()
{
  // selectors are owned by selection
  pathSelector = NULL;
  ruledSelector = NULL;
  rectSelector = NULL;
  lassoSelector = NULL;
  insSpaceEraseSelector = NULL;
  if(insSpaceEraseSelection) {
    insSpaceEraseSelection->clear();
    delete insSpaceEraseSelection;
    insSpaceEraseSelection = NULL;
  }
  if(tempSelection) {
    // must clear selection to update dirtyRect
    tempSelection->clear();
    delete tempSelection;
    tempSelection = NULL;
    return true;
  }
  return false;
}

ScribbleArea::HeldSelection ScribbleArea::holdSelection() const
{
  HeldSelection held;
  // a ruling region or a passive selection is not ink the user picked; those clear as before
  if(!currSelection || regionSelector || currSelection->selMode == Selection::SELMODE_PASSIVE)
    return held;
  held.page = currSelection->page;
  held.strokes.assign(currSelection->strokes.begin(), currSelection->strokes.end());
  return held;
}

bool ScribbleArea::restoreSelection(const HeldSelection& held)
{
  if(held.strokes.empty() || currSelection || page(currPageNum) != held.page)
    return false;
  // pointer comparison only: an element the step removed may already be freed
  std::vector<Element*> present;
  for(Element* child : static_cast<Element*>(held.page->contentNode->ext())->children()) {
    if(std::find(held.strokes.begin(), held.strokes.end(), child) != held.strokes.end())
      present.push_back(child);
  }
  if(present.empty())
    return false;
  currSelection = new Selection(currPage);
  currSelPageNum = currPageNum;
  new RectSelector(currSelection, mZoom, true);
  for(Element* element : present)
    currSelection->addStroke(element);
  currSelection->shrink();
  dirtyScreen(currSelection->getBGBBox());
  uiChanged(UIState::SelChange);
  return true;
}

void ScribbleArea::selectAll(Selection::StrokeDrawType drawtype)
{
  clearSelection();
  // select strokes from current page...
  currSelection = new Selection(currPage, drawtype);
  new RectSelector(currSelection, mZoom, true);  //isMoveSelFree());
  currSelection->selectAll();
  if(currSelection->count() == 0) {
    delete currSelection;
    currSelection = NULL;
  }
  else
    currSelection->shrink();
}

// TODO: option to display dialog box to allow user to select which properties to use
void ScribbleArea::selectSimilar()
{
  if(currSelection) {
    viewSelection();
    currSelection->selectbyProps(NULL, true, true);
    currSelection->shrink();
    repaintAll();
  }
}

void ScribbleArea::invertSelection()
{
  // inverting a region's selection would hand the region all the ink outside it
  if(regionSelector)
    clearSelection();
  if(currSelection) {
    //doCancelAction();
    viewSelection();
    currSelection->invertSelection();
    if(currSelection->count() > 0)
      currSelection->shrink();
    else
      clearSelection();
    repaintAll();
  }
  else
    selectAll();
}

void ScribbleArea::deleteSelection()
{
  // deleting a region deletes the region only: the ink it carried stays where it is, and the page's
  //  own lines come back under it
  if(Element* region = selectedRegion()) {
    Page* page = currSelection->page;
    scribbleDoc->startAction(currSelPageNum);
    page->removeStroke(region);
    scribbleDoc->endAction();
    currSelection->removeStroke(region);
    clearSelection();
    return;
  }
  if(currSelection) {
    viewSelection();
    scribbleDoc->startAction(currPageNum);
    currSelection->deleteStrokes();
    scribbleDoc->endAction();
    clearSelection();
  }
}

// Recent stroke select: selecting N most recent strokes with undo dial alternative mode
// it is safe to assume undo history is const, as any undo or redo will clear selection
bool ScribbleArea::recentStrokeSelect()
{
  bool selcleared = recentStrokeSelPos < 0;  // && currSelection;  -- split view may have selection
  if(selcleared)
    clearSelection();
  scribbleDoc->exitPageSelMode();
  if(!currSelection)
    recentStrokeSelPos = scribbleDoc->history->pos;
  // continue until we hit beginning of history or find a StrokeAddedItem
  bool strokeadded = false;
  UndoHistoryItem* item;
  while(recentStrokeSelPos > 0
      && (!(item = scribbleDoc->history->hist[--recentStrokeSelPos])->isA(UndoHistoryItem::HEADER) || !strokeadded)) {
    if(item->isA(UndoHistoryItem::STROKE_ADDED_ITEM)) {
      Element* s = static_cast<StrokeAddedItem*>(item)->getStroke();
      // we may have skipped over a StrokeDeletedItem for this stroke; a ruling region is not ink
      if(!s->parent() || s->isRulingRegion())
        continue;
      if(!currSelection) {
        // need to get page number from stroke - we could have skipped over add/delete page items, so page
        //  number in header may not be valid
        setPageNum(scribbleDoc->document->pageForElement(s)->getPageNum());
        currSelection = new Selection(currPage);
        rectSelector = new RectSelector(currSelection, mZoom, true);  //isMoveSelFree());
      }
      if(s->node->parent() == currSelection->page->contentNode) {
        currSelection->addStroke(s);
        strokeadded = true;
      }
    }
  }
  if(strokeadded) {
    currSelection->shrink();
    viewSelection();  // ensure selection is visible
  }
  else if(!currSelection)
    recentStrokeSelPos = -1;  // keep state consistent (!currSelection implies recentStrokeSelPos == -1)
  if(strokeadded || selcleared) {
    uiChanged(UIState::SelChange);
    doRefresh();
  }
  return strokeadded;
}

bool ScribbleArea::recentStrokeDeselect()
{
  int histsize = scribbleDoc->history->hist.size();
  if(!currSelection || recentStrokeSelPos < 0 || recentStrokeSelPos >= histsize)
    return false;
  UndoHistoryItem* item;
  bool strokeremoved = false;
  while(++recentStrokeSelPos < histsize
      && (!(item = scribbleDoc->history->hist[recentStrokeSelPos])->isA(UndoHistoryItem::HEADER) || !strokeremoved)) {
    if(item->isA(UndoHistoryItem::STROKE_ADDED_ITEM)) {
      Element* s = static_cast<StrokeAddedItem*>(item)->getStroke();
      if(s->isSelected(currSelection)) {
        currSelection->removeStroke(s);
        strokeremoved = true;
      }
    }
  }
  if(currSelection->count() == 0)
    clearSelection();
  else
    currSelection->shrink();
  uiChanged(UIState::SelChange);
  doRefresh();
  return strokeremoved;
}

void ScribbleArea::recentStrokeSelDone()
{
  if(currSelection && recentStrokeSelPos >= 0 && cfg->Bool("popupToolbar")) {
    //recentStrokeSelPos = -1; ... I think we actually don't want to do this
    Rect r = currSelection->getBGBBox();
    app->showSelToolbar(screenToGlobal(dimToScreen(pageDimToDim(Point(r.right, r.bottom)))));
  }
}

void ScribbleArea::hostSelBarAnchor(Point globalPos)
{
  Point screenPos = globalToScreen(globalPos);
  if(currSelection && currSelection->count() > 0) {
    Rect b = currSelection->getBGBBox();
    hostSelBarSel = currSelection;
    hostSelBarOffset = screenPos - dimToScreen(Point(b.right, b.bottom) + getPageOrigin(currSelPageNum));
  }
  else if(scribbleDoc->numSelPages > 0)
    hostPageSelAnchor = screenToDim(screenPos);
}

bool ScribbleArea::hostSelBarPlace(Point* globalPos, bool* exists)
{
  bool strokes = currSelection && currSelection->count() > 0;
  bool pages = scribbleDoc->numSelPages > 0;
  // a selection made without showSelToolbar (Select All, undo, a new one at a reused address) starts at its corner
  if(currSelection != hostSelBarSel) {
    hostSelBarSel = NULL;
    hostSelBarOffset = Point(0, 0);
  }
  if(!pages)
    hostPageSelAnchor = Point(NAN, NAN);
  // a Paper Patch has its own panel (RegionPanel.qml) and never had the bar
  //  a selection gesture that caught nothing left its area: the bar offers what can be done with that
  const bool emptyArea = !pages && emptyAreaMarked();
  *exists = (strokes && !selectedRegion()) || pages || emptyArea;
  // being drawn, dragged, scaled or rotated: whatever a pen, mouse or drawing finger does to it.  A pan or pinch
  //  (SCRIBBLING_PAN, also a palm when touch pans) leaves the bar up, following the selection
  if(!*exists || scribbleInput->scribbling == ScribbleInput::SCRIBBLING_DRAW)
    return false;
  Point pos;
  if(strokes) {
    Rect b = currSelection->getBGBBox();
    pos = b.isValid() ? dimToScreen(Point(b.right, b.bottom) + getPageOrigin(currSelPageNum)) + hostSelBarOffset
        : screenRect.center();
  }
  else if(emptyArea) {
    Rect b = shotRegion.getBBox();
    pos = dimToScreen(Point(b.right, b.bottom) + getPageOrigin(shotRegionPage));
  }
  else
    pos = hostPageSelAnchor.isNaN() ? screenRect.center() : dimToScreen(hostPageSelAnchor);
  // a selection scrolled out of view keeps its bar at the edge nearest to it
  *globalPos = screenToGlobal(Point(std::min(std::max(pos.x, screenRect.left), screenRect.right),
      std::min(std::max(pos.y, screenRect.top), screenRect.bottom)));
  return true;
}

// we take Selection instead of Clipboard so we can access source page
bool ScribbleArea::selectionDropped(Selection* selection, Point globalPos, Point offset, bool replaceids)
{
  // for now, selection is not shifted at all from drop position; no consideration of ruling
  Point pos = screenToDim(globalToScreen(globalPos));
  int pagenum = dimToPageNum(pos);
  Point pagepos = pos - getPageOrigin(pagenum);
  Page* newpage = page(pagenum);
  if(!newpage || !newpage->rect().contains(pagepos))
    return false;

  Clipboard clip;
  selection->toSorted(&clip);  // this clones strokes, so use PasteMoveClipboard so we don't clone again
  if(replaceids) {
    clip.replaceIds();
    // This has the effect of clearing timestamp for drops from another ScribbleArea; are there other
    //  instances where we should clear timestamp of pasted content?  Whenever ids are replaced?
    // since clipbboard came from selection, we know every node has an Element
    for(SvgNode* node : clip.content->children())
      static_cast<Element*>(node->ext())->setTimestamp(0);
  }
  return clipboardDropped(&clip, globalPos, offset);
}

bool ScribbleArea::clipboardDropped(Clipboard* clip, Point globalPos, Point offset)
{
  Point pos = screenToDim(globalToScreen(globalPos));
  // if already in undo action (as for drop on same doc split), don't call start/end in doPasteAt
  int flags = scribbleDoc->history->undoable() ? 0 : PasteUndoable;
  flags |= offset.isNaN() ? PasteCenter : PasteOrigin;
  // drag and drop selection currently doesn't support ruling, so don't use PasteNoHandles in any case
  doPasteAt(clip, offset.isNaN() ? pos : pos + offset, PasteFlags(flags | PasteMoveClipboard));
  uiChanged(UIState::Paste);
  doRefresh();
  return true;
}

void ScribbleArea::doPaste(Clipboard* clipboard, const Page* srcpage, int flags)
{
  Point pos = screenToDim(screenRect.center());
  // "write-page" class used to identify whole pages; works even pasting between separate processes
  if(clipboard->content->firstChild()->hasClass("write-page")) {
    // paste into page break nearest center of screen
    int pagenum = dimToPageNum(pos);
    Point wherep = (pos - getPageOrigin(pagenum)) - page(pagenum)->rect().center();
    int where = (viewMode == VIEWMODE_HORZ ? wherep.x : wherep.y) < 0 ? pagenum : pagenum + 1;
    scribbleDoc->pastePages(clipboard, where);
  }
  else {
    // paste onto the currently centered page
    bool origpos = page(std::min(dimToPageNum(pos), numPages() - 1)) != srcpage;
    doPasteAt(clipboard, pos, PasteFlags(flags |
        (origpos ? PasteOrigPos : PasteCenter) | PasteOffsetExisting | PasteRulingShift | PasteUndoable));
  }
}

// paste position:
// - PasteCenter: place center of clipboard bbox at specified position
// - PasteCorner: place upper left corner of clipboard bbox at specified position
// - PasteOrigin: place the (0,0) of the clipboard contents at specified position
// - PasteOrigPos: specified position is ignored (falls back to PasteCenter if not visible or off-page)
// PasteUndoable flag is a horrible hack - but it's the same hack used for insertPage, etc, so at least we're consistent
// instead of PasteMoveClipboard, we could consider passing Clipboard instead of Clipboard* and using
//  Clipboard::clone() (w/ copy ctor hidden) if we don't want to move strokes
void ScribbleArea::doPasteAt(Clipboard* clipboard, Point pos, PasteFlags flags)
{
  static constexpr Dim MIN_PASTE_OFFSET = 20;

  setPageNum(dimToPageNum(pos));
  Point p = dimToPageDim(pos);
  Point dr;
  bool offsetexisting = (flags & PasteOffsetExisting) && currSelection && currSelPageNum == currPageNum;
  Rect selbbox = offsetexisting ? currSelection->getBBox() : Rect();
  clearSelection();
  scribbleDoc->exitPageSelMode();
  currSelection = new Selection(currPage);
  rectSelector = new RectSelector(currSelection, mZoom, !(flags & PasteNoHandles));  //isMoveSelFree());
  if(flags & PasteUndoable)
    scribbleDoc->startAction(currPageNum);
  clipboard->paste(currSelection, flags & PasteMoveClipboard);
  Rect bbox = currSelection->getBBox();
  // scale external content to fit on page
  if(clipboard->content->hasClass("external")) {
    Dim scale = 0.75*std::min(currPage->width()/bbox.width(), currPage->height()/bbox.height());
    if(scale < 0.75) {
      Point tfxy = (1 - scale)*bbox.center();
      currSelection->stealthTransform(Transform2D(scale, 0, 0, scale, tfxy.x, tfxy.y));
      bbox = currSelection->getBBox();
    }
  }
  if(flags & PasteCorner)
    dr = p - bbox.origin();  // top left
  else if(flags & PasteOrigin)
    dr = p;
  else if((flags & PasteCenter) || !isVisible(pageDimToDim(bbox))
      || !currPage->rect().contains(bbox.center()) || !currPage->rect().contains(bbox.origin())) {
    // make sure bottom right corner is on page
    Dim minx = currPage->xruling()/2 + bbox.width()/2;
    Dim miny = currPage->yruling()/2 + bbox.height()/2;
    Dim maxx = currPage->width() - currPage->xruling()/2 - bbox.width()/2;
    Dim maxy = currPage->height() - currPage->yruling()/2 - bbox.height()/2;
    dr = Point(std::min(std::max(minx, p.x), maxx), std::min(std::max(miny, p.y), maxy)) - bbox.center();
  }
  // round dx and dy so that we translate by multiple of ruling
  // obviously not going to accomplish anything if source and target have different rulings
  if(flags & PasteRulingShift) {
    if(currPage->xruling() > 0)
      dr.x = quantize(dr.x, currPage->xruling());
    if(currPage->yruling() > 0)
      dr.y = quantize(dr.y, currPage->yruling());
  }
  // offset from existing selection, mainly to prevent exact overlap if paste is accidentily hit twice
  if(offsetexisting) {
    Dim offset = MAX(MIN_PASTE_OFFSET, MAX(currPage->xruling(), currPage->yruling()));
    if(ABS(bbox.left + dr.x - selbbox.left) < MIN_PASTE_OFFSET && ABS(bbox.top + dr.y - selbbox.top) < MIN_PASTE_OFFSET) {
      dr.x += currPage->xruling() > 0 ? currPage->xruling() : offset;
      dr.y += currPage->yruling() > 0 ? currPage->yruling() : offset;
    }
  }
  // apply new position to each stroke
  currSelection->stealthTransform(Transform2D::translating(dr.x, dr.y));
  currSelection->shrink();
  // endAction sends sync undo items, so must be done after stealthTransform()
  if(flags & PasteUndoable)
    scribbleDoc->endAction();
  // shrink should not be necessary
  //currSelection->shrink();
  clipboard->replaceIds();
#ifdef ONE_TIME_TIPS
  if(showHelpTips && rectSelector->singleImage) {
    Rect b = dimToScreen(pageDimToDim(currSelection->getBGBBox()));
    app->oneTimeTip("imagesel", Point(b.right, b.bottom), _("Side handles stretch the image one way, corners keep its proportions."));
  }
#endif
}

// shape tool (SHAPES_SPEC.md)

// The descriptor a freshly started shape begins with.  Arrowheads and corner rounding come from the
//  options row toggles rather than from the shape id, so the same two toggles serve a line, a box and
//  every polyline flavour; the preferences supply the starting radius and curve tightness, exactly as
//  the pen supplies the starting colour and width.
ShapeParams ScribbleArea::newShapeParams(int shapeid, Point pos) const
{
  const ShapeDef* def = shapeDef(shapeid);
  int modeFlags = scribbleDoc->scribbleMode->shapeFlags;
  ShapeParams params;
  params.id = shapeid;
  params.points = {pos, pos};
  if(def && def->allowsHeads)
    params.flags |= modeFlags & (SHAPEFLAG_HEADSTART | SHAPEFLAG_HEADEND);
  if(def && def->allowsRounding && (modeFlags & SHAPEFLAG_ROUNDED)) {
    params.flags |= SHAPEFLAG_ROUNDED;
    params.rx = cfg->Float("shapeCornerRadius");
    params.ry = params.rx;
  }
  if(shapeid == SHAPE_CURVE)
    params.tightness = cfg->Float("shapeCurveTightness");
  return params;
}

// spec 5: leave a newly drawn shape selected with its handles up, so the parameters can be adjusted
//  while the shape is still the thing being thought about
// ruling regions

// the "..." button: a chip in screen units, sitting inside the region's bottom-right corner (as seen in
//  the region's own frame, so it follows a turned region round), drawn upright
static constexpr Dim REGION_BTN_SIZE = 22;
static constexpr Dim REGION_BTN_INSET = 4;
// how far outside a region, in its own line heights, a ruled insert space or select press still counts
//  as in it
static constexpr Dim REGION_PRESS_SLOP = 0.5;

Element* ScribbleArea::selectedRegion() const
{
  return regionSelector ? regionSelector->region : NULL;
}

bool ScribbleArea::regionButtonsShown() const
{
  return regionSelector || ScribbleMode::getModeType(scribbleDoc->scribbleMode->getMode()) == MODE_SELECT;
}

Point ScribbleArea::regionButtonPos(const Element* region) const
{
  const RulingRegionParams& params = region->regionParams();
  RulingFrame f = params.frame();
  Point corner = f.toLocal(params.corners[params.bottomRightCorner()]);
  Dim inset = (REGION_BTN_SIZE/2 + REGION_BTN_INSET)/mZoom;
  return f.toPage(corner - Point(inset, inset));
}

Element* ScribbleArea::regionButtonHit(Point pos, bool touch) const
{
  Dim reach = (REGION_BTN_SIZE/2 + (touch ? 6 : 2))/mZoom;
  // topmost region first, as it is the one drawn over the others
  std::vector<Element*> regions = currPage->regions();
  for(auto it = regions.rbegin(); it != regions.rend(); ++it) {
    if(!currPage->isRegionEditable(*it))
      continue;
    Point c = regionButtonPos(*it);
    if(std::abs(pos.x - c.x) <= reach && std::abs(pos.y - c.y) <= reach)
      return *it;
  }
  return NULL;
}

void ScribbleArea::drawRegionButtons(Painter* painter)
{
  if(!regionButtonsShown())
    return;
  // the pages either side of the current one can be on screen too in a scrolling view
  int first = viewMode == VIEWMODE_SINGLE ? currPageNum : std::max(0, currPageNum - 1);
  int last = viewMode == VIEWMODE_SINGLE ? currPageNum : std::min(numPages() - 1, currPageNum + 1);
  Dim half = REGION_BTN_SIZE/2/mZoom;
  for(int pagenum = first; pagenum <= last; ++pagenum) {
    Page* pg = page(pagenum);
    if(!pg || pg->loadStatus != Page::LOAD_OK)
      continue;
    std::vector<Element*> regions = pg->regions();
    if(regions.empty())
      continue;
    painter->save();
    if(pagenum != currPageNum) {
      Point origin = getPageOrigin(pagenum);
      painter->translate(origin.x - currPageXOrigin, origin.y - currPageYOrigin);
    }
    painter->setAntiAlias(true);
    for(Element* region : regions) {
      // a locked layer's patch is out of reach from other layers, like its ink; a hidden one is not drawn
      if(!pg->isRegionEditable(region))
        continue;
      Point c = regionButtonPos(region);
      bool selected = region == selectedRegion();
      // a dark chip with its own border reads the same over paper, a scan or ink - the page behind it is
      //  never known to be one color
      painter->setFillBrush(selected ? Color(0x20, 0x60, 0xC0, 230) : Color(0x30, 0x30, 0x30, 230));
      painter->setStroke(Color::WHITE, 1.25/mZoom);
      painter->drawPath(Path2D().addRect(Rect::centerwh(c, 2*half, 2*half)));
      painter->setStrokeBrush(Color::NONE);
      painter->setFillBrush(Color::WHITE);
      Dim dotr = 1.6/mZoom, gap = 5/mZoom;
      for(int ii = -1; ii <= 1; ++ii)
        painter->drawPath(Path2D().addEllipse(c.x + ii*gap, c.y, dotr, dotr));
    }
    painter->restore();
  }
}

void ScribbleArea::refreshRegionSelection()
{
  Element* region = selectedRegion();
  if(!region)
    return;
  const RulingRegionParams& params = region->regionParams();
  std::vector<Element*> gone;
  for(Element* s : currSelection->strokes) {
    if(s != region && !RegionSelector::carries(params, s))
      gone.push_back(s);
  }
  for(Element* s : gone) {
    s->setSelected(NULL);
    currSelection->removeStroke(s);
  }
  Page* pg = currSelection->page;
  for(Element* s : pg->children()) {
    // ink on a locked layer stays where it is, as it would under any other selection
    // as doSelect: never take an element another selection (another view's) holds
    if(s != region && !s->selection() && pg->isEditable(s) && RegionSelector::carries(params, s))
      currSelection->addStroke(s);
  }
  currSelection->invalidateBBox();
}

void ScribbleArea::selectRegion(Element* region)
{
  // every view's selection, not only this one's: another view may hold the region or its ink
  scribbleDoc->clearSelection();
  clearSelection();
  bool chipsWereShown = regionButtonsShown();
  // the ink comes along but is not shown as selected: it is being carried, not picked
  currSelection = new Selection(currPage, Selection::STROKEDRAW_NORMAL);
  currSelPageNum = currPageNum;
  regionSelector = new RegionSelector(currSelection, region, mZoom);
  currSelection->addStroke(region);
  refreshRegionSelection();
  dirtyScreen(currSelection->getBGBBox());
  if(!chipsWereShown)
    scribbleDoc->repaintAll();  // the chips appear on every region, not only this one
  uiChanged(UIState::SelChange);
}

void ScribbleArea::setSelRegionParams(const RulingRegionParams& params)
{
  Element* region = selectedRegion();
  if(!region)
    return;
  doCancelAction();
  dirtyScreen(currSelection->getBGBBox());
  scribbleDoc->startAction(currSelPageNum);
  // the item holds the parameters as they were; undo swaps them back
  scribbleDoc->history->addItem(new RegionChangedItem(region, currSelection->page));
  region->setRegionParams(params);
  // resized, it may now be bigger or smaller than an image of its layer (Page::regionInsertPos)
  currSelection->page->restackRegionsFor(region);
  scribbleDoc->endAction();
  currSelection->invalidateBBox();
  currSelection->xchgBGDirty(true);
  dirtyScreen(currSelection->getBGBBox());
  uiChanged(UIState::SetSelProps);
  doRefresh();  // edits come from the region panel, not from input on the canvas, which would refresh
}

bool ScribbleArea::setSelRegionUneven(bool on)
{
  Element* region = selectedRegion();
  if(!region)
    return false;
  RulingRegionParams params = region->regionParams();
  if(on ? params.inactiveMarks.empty() : params.lineMarks.empty())
    return false;  // nothing to move: no undo step
  params.setUneven(on);
  params.sanitize();
  setSelRegionParams(params);
  return true;
}

// The point a spacing change scales the selected region's ruling about: its red handle.  A default
//  handle sits on the first line, which a finer pitch would replace with a new first line above it, so it
//  is pinned where it is first - the user sees it stay put and the lines scale around it.  A coordinate
//  system's handle is its origin and is never pinned (it follows the origin anyway).
Point ScribbleArea::pinSelRegionHandle()
{
  if(!regionSelector || !selectedRegion())
    return Point(NaN, NaN);
  Point handle = regionSelector->originHandlePos();
  if(!regionSelector->region->regionParams().axes)
    regionSelector->setHandlePos(handle);
  return handle;
}

void ScribbleArea::previewSelRegionParams(const RulingRegionParams& params)
{
  Element* region = selectedRegion();
  if(!region)
    return;
  dirtyScreen(currSelection->getBGBBox());
  region->setRegionParams(params);
  currSelection->invalidateBBox();
  currSelection->xchgBGDirty(true);
  dirtyScreen(currSelection->getBGBBox());
  doRefresh();
}

Rect ScribbleArea::selRegionGlobalRect() const
{
  Element* region = selectedRegion();
  if(!region)
    return Rect();
  Rect bounds;
  for(const Point& corner : region->regionParams().corners)
    bounds.rectUnion(screenToGlobal(dimToScreen(pageDimToDim(corner))));
  return bounds;
}

Rect ScribbleArea::globalViewRect() const
{
  return Rect::corners(screenToGlobal(Point(0, 0)), screenToGlobal(Point(getViewWidth(), getViewHeight())));
}

Element* ScribbleArea::addRulingRegion(const Rect& r)
{
  Dim yr = currPage->yruling() > 0 ? currPage->yruling() : Page::BLANK_Y_RULING;
  RulingRegionParams params = RulingRegionParams::fromRect(r, currPage->xruling(), yr, currPage->props.dotRadius,
      currPage->props.staff);
  Element* region = Element::createRulingRegion(params, currPage->props.color, currPage->regionRuleColor());
  scribbleDoc->startAction(currPageNum);
  currPage->addStroke(region);
  scribbleDoc->endAction();
  selectRegion(region);
  return region;
}

// Page tags (docs/agent/page-tags.md)

static const Dim PENDING_TAG_STEP = 36;  // same stacking as ScribbleDoc's
static const Dim PENDING_TAG_MARGIN = 8;  // how far inside the page edge a tag placed beyond it ends up

void ScribbleArea::startTagPlacement(const std::vector<std::pair<std::string, std::string>>& tags, bool todo)
{
  cancelTagPlacement();
  if(tags.empty())
    return;
  // right-aligned under each other, the first one's centre under the pointer
  for(size_t ii = 0; ii < tags.size(); ++ii)
    pendingTags.push_back(Element::createPageTag(tags[ii].first.c_str(), tags[ii].second.c_str(),
        Point(0, ii*PENDING_TAG_STEP), todo));
  pendingTagsAnchor = pendingTags.front()->bbox().center();
  // until the pointer moves - and a finger never hovers - they wait in the middle of the view
  pendingTagsPos = dimToPageDim(screenToDim(Point(getViewWidth()/2, getViewHeight()/3)));
  dirtyScreen(pendingTagsRect());
  // puts up the "Place your tag" hint (MainWindow::syncTagPlaceHint()); this runs from the tag popup, outside
  //  any canvas event, so nothing else would refresh the UI
  uiChanged(UIState::Command);
  doRefresh();
}

void ScribbleArea::cancelTagPlacement()
{
  if(pendingTags.empty())
    return;
  dirtyScreen(pendingTagsRect());
  for(Element* s : pendingTags)
    s->deleteNode();
  pendingTags.clear();
  placingPressed = false;
  // takes the hint down; Esc and the hint's own cancel button are not canvas events either
  uiChanged(UIState::Command);
  doRefresh();
}

Rect ScribbleArea::pendingTagsRect() const
{
  Rect r;
  for(Element* s : pendingTags)
    r.rectUnion(s->bbox());
  Point offset = pendingTagsPos - pendingTagsAnchor;
  r.translate(offset.x, offset.y);
  return r.pad(2);
}

void ScribbleArea::movePendingTags(Point pos)
{
  if(pos == pendingTagsPos)
    return;
  dirtyScreen(pendingTagsRect());
  pendingTagsPos = pos;
  dirtyScreen(pendingTagsRect());
}

void ScribbleArea::placePendingTags(bool select)
{
  dirtyScreen(pendingTagsRect());
  // The press only switches page once it is well clear of the current one, and the drag can leave it, so the
  //  pointer may be in the gap between pages, beside a page or below the last one.  The tags go onto the page
  //  nearest the pointer, kept inside it: off the page they would still count, but no thumbnail would show
  //  them and opening the card would pulse empty space.
  Point gpos = pageDimToDim(pendingTagsPos);
  setPageNum(dimToPageNum(gpos));  // clamps the ghost page past the end to the last page
  pendingTagsPos = dimToPageDim(gpos);
  Point offset = pendingTagsPos - pendingTagsAnchor;
  Rect tagsRect;
  for(Element* s : pendingTags)
    tagsRect.rectUnion(s->bbox());
  tagsRect.translate(offset.x, offset.y);
  Rect pageRect = currPage->rect().pad(-PENDING_TAG_MARGIN);  // off the very edge
  Point shift(0, 0);
  if(tagsRect.right > pageRect.right)
    shift.x = pageRect.right - tagsRect.right;
  if(tagsRect.left + shift.x < pageRect.left)  // left and top win if the stack is bigger than the page
    shift.x = pageRect.left - tagsRect.left;
  if(tagsRect.bottom > pageRect.bottom)
    shift.y = pageRect.bottom - tagsRect.bottom;
  if(tagsRect.top + shift.y < pageRect.top)
    shift.y = pageRect.top - tagsRect.top;
  offset += shift;
  scribbleDoc->startAction(currPageNum);
  for(Element* s : pendingTags) {
    s->applyTransform(ScribbleTransform(Transform2D::translating(offset.x, offset.y)));
    s->commitTransform();
    currPage->addStroke(s);
  }
  scribbleDoc->endAction();
  if(select) {
    // a pen that does not hover had no preview until it touched down, so leave the tags ready to nudge
    clearSelection();
    currSelection = new Selection(currPage);
    currSelPageNum = currPageNum;
    rectSelector = new RectSelector(currSelection, mZoom, true);
    for(Element* s : pendingTags)
      currSelection->addStroke(s);
    currSelection->shrink();
    dirtyScreen(currSelection->getBGBBox());
    uiChanged(UIState::SelChange);
  }
  pendingTags.clear();  // the page owns them now
  placingPressed = false;
}

bool ScribbleArea::capturesPointer(const InputEvent& event) const
{
  if(placingTags())
    return true;
  // a finger that would pan still ticks a to-do it lands on
  Point pos = dimToPageDim(screenToDim(Point(event.points[0].x, event.points[0].y)));
  return todoBoxHit(pos, event.source == INPUTSOURCE_TOUCH) != NULL;
}

// the topmost, as it is the one drawn over the others; a tag on a locked or hidden layer is out of reach
//  like any other element there
Element* ScribbleArea::todoBoxHit(Point pos, bool touch) const
{
  Dim reach = (touch ? 6 : 2)/mZoom;
  Element* hit = NULL;
  for(Element* s : currPage->children()) {
    if(s->isTodoTag() && currPage->isEditable(s) && s->todoBoxRect().pad(reach).contains(pos))
      hit = s;  // later in the list is higher up
  }
  return hit;
}

// The ticked tag is a copy of the old one with the box flipped, swapped in as one action: undo, redo and sync
//  are then the ordinary add and delete, and Page::onAddStroke/onRemoveStroke recount the page's tags.
Element* ScribbleArea::toggleTodoTag(Element* tag)
{
  if(!tag || !tag->isTodoTag() || tag->node->parent() != currPage->contentNode)
    return NULL;
  if(tag->selection())
    clearSelection();
  Element* toggled = tag->cloneNode();
  toggled->setTodoDone(!tag->isTodoDone());
  scribbleDoc->startAction(currPageNum);
  currPage->addStroke(toggled, tag, tag->layer());
  currPage->removeStroke(tag);
  scribbleDoc->endAction();
  // a page that gains or loses a tag needs its thumbnail in the browser redrawn
  currPage->pageTagThumb.clear();
  return toggled;
}

// the topmost, as it is the one drawn over the others; tape on a locked or hidden layer is out of reach
Element* ScribbleArea::tapeHit(Point pos, bool touch) const
{
  if(!currPage || !currPage->hasTape())
    return NULL;
  Dim reach = (touch ? 6 : 2)/mZoom;
  Element* hit = NULL;
  for(Element* s : currPage->children()) {
    if(s->isTape() && currPage->isEditable(s) && s->node->isVisible() && s->tapeHit(pos, reach))
      hit = s;  // later in the list is higher up
  }
  return hit;
}

// Solid <-> see-through as toggleTodoTag() ticks a box: a copy with the state flipped swapped in as one
//  action, so undo, redo and sync are the ordinary add and delete and need no item of their own.  The copy
//  keeps any move, scale or color the strip was given.  Undoable, and so it marks the document modified:
//  the state is saved with the page and travels to a shared whiteboard, both of which only an undo item
//  does here (docs/agent/tape.md, "Toggling is an edit").
Element* ScribbleArea::toggleTape(Element* tape)
{
  if(!tape || !tape->isTape() || tape->node->parent() != currPage->contentNode)
    return NULL;
  if(tape->selection())
    clearSelection();
  Element* toggled = tape->cloneNode();
  toggled->setTapeSolid(!tape->isTapeSolid());
  scribbleDoc->startAction(currPageNum);
  currPage->addStroke(toggled, tape, tape->layer());
  currPage->removeStroke(tape);
  scribbleDoc->endAction();
  return toggled;
}

void ScribbleArea::updateTapeInProgress(Point pos)
{
  if(currStroke) {
    scribbleDoc->updateCurrStroke(currStroke->bbox());
    currStroke->deleteNode();
  }
  currStroke = Element::createTape(tapeStart, pos, tapeWidth, tapeColor, cfg->Bool("tapeSolid"));
  scribbleDoc->updateCurrStroke(currStroke->bbox());
}

// two fade-in, fade-out pulses of the active (--checked) blue, ~1.4 s in all
static const int PAGETAG_FLASH_FRAME_MS = 30;
static const int PAGETAG_FLASH_FRAMES = 48;
static const int PAGETAG_FLASH_PULSES = 2;
static const Dim PAGETAG_FLASH_STROKE = 3;  // screen pixels

void ScribbleArea::flashPageTags(const std::vector<std::string>& tagIds)
{
  flashRects.clear();
  for(Element* s : currPage->children()) {
    // a ticked to-do of the same tag is not what the card was listed for
    if(s->isPageTag() && !s->isTodoDone()
        && std::find(tagIds.begin(), tagIds.end(), s->pageTagId()) != tagIds.end())
      flashRects.push_back(s->bbox().pad(4));
  }
  if(flashRects.empty())
    return;
  flashPageNum = currPageNum;
  // opening at the page leaves its top in view; a tag further down would pulse off screen
  Rect tagsRect;
  for(const Rect& r : flashRects)
    tagsRect.rectUnion(r);
  viewRect(currPageNum, tagsRect);
  flashTicks = PAGETAG_FLASH_FRAMES;
  for(const Rect& r : flashRects)
    dirtyScreen(Rect(r).pad(PAGETAG_FLASH_STROKE/mScale));
  reqRepaint();
  flashTimer = ScribbleApp::gui->setTimer(PAGETAG_FLASH_FRAME_MS, NULL, flashTimer, [this]() {
    for(const Rect& r : flashRects)
      dirtyScreen(Rect(r).pad(PAGETAG_FLASH_STROKE/mScale));
    reqRepaint();
    if(--flashTicks > 0)
      return PAGETAG_FLASH_FRAME_MS;
    flashRects.clear();
    flashTimer = NULL;
    return 0;
  });
}

// Ephemeral pen: after a lift every ephemeral stroke fades out together; a new stroke while they fade brings
//  them all back to full opacity until the next lift.  Opacity only - no document edit, no undo item.
static const int EPHEMERAL_FADE_MS = 800;
static const int EPHEMERAL_FADE_FRAME_MS = 16;

float ScribbleArea::ephemeralAlpha() const
{
  if(!fadeRunning)
    return 1.0f;
  using namespace std::chrono;
  float elapsed = duration<float, std::milli>(steady_clock::now() - fadeStart).count();
  float progress = std::min(elapsed/EPHEMERAL_FADE_MS, 1.0f);
  return 1.0f - progress*progress*(3.0f - 2.0f*progress);  // smoothstep
}

void ScribbleArea::dirtyEphemeral()
{
  for(Element* stroke : fadeStrokes)
    dirtyScreen(stroke->bbox());
  reqRepaint();
}

void ScribbleArea::clearEphemeral()
{
  if(fadeTimer) {
    ScribbleApp::gui->removeTimer(fadeTimer);
    fadeTimer = NULL;
  }
  fadeRunning = false;
  dirtyEphemeral();
  for(Element* stroke : fadeStrokes)
    stroke->deleteNode();
  fadeStrokes.clear();
}

void ScribbleArea::reviveEphemeral()
{
  if(fadeTimer) {
    ScribbleApp::gui->removeTimer(fadeTimer);
    fadeTimer = NULL;
  }
  if(fadeRunning) {
    fadeRunning = false;
    dirtyEphemeral();
  }
}

void ScribbleArea::fadeEphemeral(Element* stroke)
{
  if(fadePageNum != currPageNum)
    clearEphemeral();  // strokes are in page coordinates of one page
  fadePageNum = currPageNum;
  fadeStrokes.push_back(stroke);
  fadeStart = std::chrono::steady_clock::now();
  fadeRunning = true;
  dirtyEphemeral();
  fadeTimer = ScribbleApp::gui->setTimer(EPHEMERAL_FADE_FRAME_MS, NULL, fadeTimer, [this]() {
    if(ephemeralAlpha() <= 0.0f || !fadeRunning) {
      fadeTimer = NULL;  // a timer returning 0 is removed by the GUI
      clearEphemeral();
      return 0;
    }
    dirtyEphemeral();
    return EPHEMERAL_FADE_FRAME_MS;
  });
}

void ScribbleArea::editShapeAfterDraw(Element* shape)
{
  if(!shape || !shape->isShape() || !cfg->Bool("shapeEditAfterDraw"))
    return;
  clearSelection();
  currSelection = new Selection(currPage);
  currSelPageNum = currPageNum;
  currSelection->addStroke(shape);
  if(!useShapeSelector())  // falls back to the usual scale/rotate handles if the shape was demoted
    rectSelector = new RectSelector(currSelection, mZoom, true);
  currSelection->shrink();
  dirtyScreen(currSelection->getBGBBox());
  uiChanged(UIState::SelChange);
}

// shapes use the current pen's colour, width and dash - reusing the pen is less UI and is what the
//  selection toolbar already knows how to edit (spec 5, 10)
Element* ScribbleArea::createShapeElement(const ShapeParams& params)
{
  // the marker's relative width has to be in document units
  ScribblePen resolved = resolvedPen(params.points.empty() ? Point(NaN, NaN) : params.points.front());
  const ScribblePen* pen = &resolved;
  SvgPath* svgPath = new SvgPath();
  // a chisel shape is a filled outline like a chisel stroke: stroke-width only holds the nib's width
  if(params.chisel) {
    setSvgFillColor(svgPath, pen->color);
    svgPath->setAttr<float>("stroke-width", pen->width);
  }
  else {
    svgPath->setAttr<color_t>("fill", Color::NONE);
    setSvgStrokeColor(svgPath, pen->color);
    svgPath->setAttr<float>("stroke-width", pen->width);
    svgPath->setAttr<int>("stroke-linecap", Painter::RoundCap);
    svgPath->setAttr<int>("stroke-linejoin", Painter::RoundJoin);
  }
  if(pen->dash > 0 && !params.chisel) {
    std::string dashes(pen->gap > 0 ? fstring("%f %f", pen->dash, pen->gap) : fstring("%f", pen->dash));
    svgPath->setAttribute("stroke-dasharray", dashes.c_str());
  }
  // deliberately no pen class: the pen classes drive toPenPoints(), which reinterprets a path as
  //  variable-width pen geometry - meaningless for a generated shape path (spec 7.9)
  // a marker multiplies like its freehand strokes (StrokeBuilder::create()), so a Draw Lines highlighter
  //  or a snapped marker shape over a PDF page or scan leaves the print dark - see pen-and-tools.md
  if(pen->hasFlag(ScribblePen::DRAW_UNDER))
    Element::markHighlighter(svgPath);
  Element* shape = new Element(svgPath);
  shape->setShapeParams(params);
  return shape;
}

// dashed pens keep the stroked shape: a dash pattern acts on a stroke, and a chisel outline is a fill
void ScribbleArea::applyPenNib(ShapeParams& params, const Point* tiltAxis) const
{
  const ScribblePen* pen = currPen();
  if(!pen->hasFlag(ScribblePen::TIP_CHISEL) || pen->dash > 0)
    return;
  params.chisel = true;
  params.nibAngle = pen->hasFlag(ScribblePen::TIP_TILT) && tiltAxis ?
      FilledStrokeBuilder::nibAngleOf(*tiltAxis) : pen->nibAngle;
}

Point ScribbleArea::snapShapePoint(Point pos) const
{
  if(!currPen()->hasFlag(ScribblePen::SNAP_TO_GRID))
    return pos;
  // the grid of the ruling the shape gesture started in (a region's, rotated or not)
  return gridFrame.snapToGrid(pos, Page::BLANK_Y_RULING);
}

// Editing snaps by how far the point is from the 0/45/90 degree line, not by the angle: by angle a long
//  line's end gets pulled across a long way, so it can never sit slightly off diagonal, while a short one
//  barely moves.  The angle cap (shapeAngleSnap) still applies, so 0 turns it off and a very short line
//  is not bent further than before.  In screen units, so zooming in gives finer control.
static constexpr Dim SHAPE_ANGLE_SNAP_DIST = 8;
// A recognized line is the pen's rough intent and is snapped by angle, a little less eagerly than the
//  setting allows (8 degrees -> 6).
static constexpr Dim RECOGNIZED_ANGLE_SNAP_FACTOR = 0.75;

static Dim angleSnapTolerance(Dim degrees)
{
  return std::min(Dim(22.5), degrees)*M_PI/180;
}

Point ScribbleArea::snapShapeAngleAt(const ShapeParams& params, int index, Point pos, Dim localPerPage) const
{
  // a grid-snapped pen already lands on grid points; bending those to 45 degrees would pull them off it
  if(currPen()->hasFlag(ScribblePen::SNAP_TO_GRID))
    return pos;
  Dim tolerance = angleSnapTolerance(cfg->Float("shapeAngleSnap"));
  Point snapped = snapShapeAngle(params, index, pos, tolerance, SHAPE_ANGLE_SNAP_DIST/mScale*localPerPage);
  // one haptic tick on the way into the snapped state, not on every move while it holds
  const bool moved = snapped.x != pos.x || snapped.y != pos.y;
  if(moved && !angleSnapHeld)
    HAPTIC_TICK();
  angleSnapHeld = moved;
  return snapped;
}

Point ScribbleArea::snapRecognizedAngleAt(const ShapeParams& params, int index, Point pos) const
{
  if(currPen()->hasFlag(ScribblePen::SNAP_TO_GRID))
    return pos;
  Dim tolerance = angleSnapTolerance(cfg->Float("shapeAngleSnap"))*RECOGNIZED_ANGLE_SNAP_FACTOR;
  return snapShapeAngle(params, index, pos, tolerance);
}

// commit an in-progress multi-point shape; a no-op in every other case, so it is safe to call from any
//  of the escape routes a multi-point gesture has to survive (spec 4)
void ScribbleArea::finishShape(bool select)
{
  Element* shape = shapeInProgress;
  if(!shape)
    return;
  shapeInProgress = NULL;
  scribbleDoc->updateCurrStroke(shape->bbox());
  Rect bbox = shape->bbox();
  const ShapeParams& params = shape->shapeParams();
  const ShapeDef* def = shapeDef(params.id);
  if(!def || int(params.points.size()) < def->minPoints || !bbox.isValid()
      || !currPage->rect().intersects(bbox)) {
    shape->deleteNode();
    return;
  }
  if(!currPage->rect().contains(bbox))
    dirtyScreen(bbox);
  if(cfg->Bool("growWithPen"))
    growPage(bbox);
  scribbleDoc->startAction(currPageNum);
  currPage->addStroke(shape);  // creates the StrokeAddedItem itself (spec 7.11)
  scribbleDoc->endAction();
  scribbleDoc->updateCurrStroke(bbox);
  // the history has a new step: without this, a shape committed by a tool switch (no press or release
  //  follows to refresh the UI) left Undo disabled until something else changed the UI state
  uiChanged(UIState::Command);
  if(select)
    editShapeAfterDraw(shape);
}

void ScribbleArea::cancelShape()
{
  if(!shapeInProgress)
    return;
  scribbleDoc->updateCurrStroke(shapeInProgress->bbox());
  shapeInProgress->deleteNode();
  shapeInProgress = NULL;
}

// the shape bar's options (and the options row's toggles while a shape is being placed): live, no undo
//  item - the shape is not in the document yet, and goes in as it then is (finishShape)
bool ScribbleArea::editShapeInProgress(int flags, int mask, Dim tightness, Dim radius)
{
  if(!shapeInProgress)
    return false;
  ShapeParams params = shapeInProgress->shapeParams();
  const ShapeDef* def = shapeDef(params.id);
  if(!def)
    return false;
  // as setSelShapeOptions: only what means something for this shape
  int allowed = SHAPEFLAG_CLOSED | (def->allowsHeads ? (SHAPEFLAG_HEADSTART | SHAPEFLAG_HEADEND) : 0)
      | (def->allowsRounding ? SHAPEFLAG_ROUNDED : 0);
  mask &= allowed;
  int newflags = (params.flags & ~mask) | (flags & mask);
  Dim newrx = params.rx, newry = params.ry;
  if((newflags & SHAPEFLAG_ROUNDED) && newrx <= 0 && newry <= 0) {
    newrx = radius;
    newry = radius;
  }
  Dim newtight = params.id == SHAPE_CURVE && tightness >= 0 ? std::min(Dim(1), tightness) : params.tightness;
  if(newflags == params.flags && newrx == params.rx && newry == params.ry && newtight == params.tightness)
    return true;
  scribbleDoc->updateCurrStroke(shapeInProgress->bbox());
  params.flags = newflags;
  params.rx = newrx;
  params.ry = newry;
  params.tightness = newtight;
  shapeInProgress->setShapeParams(params);
  scribbleDoc->updateCurrStroke(shapeInProgress->bbox());
  return true;
}

bool ScribbleArea::useShapeSelector()
{
  shapeSelector = NULL;
  if(!currSelection || currSelection->count() != 1 || !currSelection->strokes.front()->isShape())
    return false;
  delete currSelection->selector;  // Selector dtor clears Selection::selector
  pathSelector = NULL;
  ruledSelector = NULL;
  rectSelector = NULL;
  lassoSelector = NULL;
  shapeSelector = new ShapeSelector(currSelection, mZoom);
  currSelection->xchgBGDirty(true);
  return true;
}

// hold-to-snap: hold the pen still at the end of a stroke and it becomes the shape it looks like

// How far the pen may wander and still count as held, in screen units.  Loose on purpose: nobody holds a
//  pen perfectly still, and the recognizer trims the cluster of hold samples itself.
static constexpr Dim SNAP_HOLD_RADIUS = 6;
static constexpr int SNAP_POLL_MS = 40;
// once any point of a snapped shape has moved this far (screen units) under the pen, the shape as it
//  snapped gets an undo step of its own; less than this is jitter from lifting the pen
static constexpr Dim SNAP_CHANGE_MIN = 6;
// a tilted ellipse has no shape of its own; it becomes a closed curve through this many points on it
static constexpr int SNAP_ELLIPSE_POINTS = 8;

// the hold in ms, or 0 when snapping is off; any other value is kept inside the 0.5 - 1.5 s range
static int shapeSnapDelayMs(ScribbleConfig* cfg)
{
  Dim delay = cfg->Float("shapeSnapDelay");
  return delay > 0 ? int(1000*std::min(Dim(1.5), std::max(Dim(0.5), delay)) + 0.5) : 0;
}

// Erases what a scratch-out was drawn over: every element of which more than SCRATCHOUT_MIN_OVERLAP of its
//  length lies inside the scratch-out's hull (scratchOutOverlap()).  It used to take an element only if its
//  bbox centre was inside, which left a long stroke scratched out over half its length (centre outside)
//  and took a big stroke around the scratch-out (centre inside, ink nowhere near).  The small threshold is
//  what still leaves the strokes it merely grazed.  Going through Selection::doSelect() is what keeps
//  locked and hidden layers out of reach.
static void addNodeLengthInside(LengthInside& acc, SvgNode* node, const std::vector<Point>& polygon)
{
  if(node->asContainerNode()) {
    for(SvgNode* child : node->asContainerNode()->children())
      addNodeLengthInside(acc, child, polygon);
    return;
  }
  if(node->type() == SvgNode::IMAGE)
    return;
  if(node->type() != SvgNode::PATH) {
    // text and the like: its box's outline
    addLengthInside(acc, Path2D().addRect(node->bounds()), true, polygon);
    return;
  }
  // the ink as path select sees it (isNearSegment() in selection.cpp): flattened, in page coordinates; a
  //  filled pen stroke is its outline, a stroked one its centre line
  const Path2D& path = *static_cast<SvgPath*>(node)->path();
  Path2D flat = path.isSimple() ? path : path.toFlat();
  Transform2D tf = node->totalTransform();
  if(!tf.isIdentity())
    flat.transform(tf);
  bool filled = node->getColorAttr("fill", Color::NONE) != Color::NONE || node->hasClass(Element::TAPE_CLASS);
  addLengthInside(acc, flat, filled, polygon);
}

Dim ScribbleArea::scratchOutOverlap(Element* s, const std::vector<Point>& polygon)
{
  LengthInside acc;
  addNodeLengthInside(acc, s->node, polygon);
  return acc.fraction();
}

class ScratchOutSelector : public Selector
{
public:
  ScratchOutSelector(Selection* sel, const std::vector<Point>& area) : Selector(sel), polygon(area)
  {
    for(const Point& pt : polygon)
      hullBox.rectUnion(pt);
    hullBox.pad(1);
  }

  bool selectHit(Element* s) override
  {
    if(s->node->type() == SvgNode::IMAGE)
      return false;  // an image under a scratch-out is far more likely background than the target
    return ScribbleArea::scratchOutOverlap(s, polygon) > ScribbleArea::SCRATCHOUT_MIN_OVERLAP;
  }

  // nothing of an element whose box misses the hull's box can be inside the hull
  bool cannotHit(Element* s) override { return !s->bbox().pad(1).intersects(hullBox); }

private:
  std::vector<Point> polygon;
  Rect hullBox;
};

void ScribbleArea::startShapeSnap(Point pos)
{
  stopShapeSnap();
  snapActive = false;
  angleSnapHeld = false;
  const ScribblePen* pen = currPen();
  // a grid-snapped or centre-on-line pen is already making straight lines its own way (a Draw Lines pen
  //  never gets here: its press is the Line shape gesture)
  if(shapeSnapDelayMs(cfg) <= 0 || pen->hasFlag(ScribblePen::EPHEMERAL) || pen->hasFlag(ScribblePen::SNAP_TO_GRID)
      || pen->hasFlag(ScribblePen::CENTER_ON_LINE))
    return;
  snapSamples.push_back(pos);
  snapHoldPos = pos;
  snapHoldStart = mSecSinceEpoch();
  snapHoldUsed = false;
  // a callback timer of its own rather than the widget's, which autoscroll and fling already share -
  //  the pen held perfectly still sends no events at all, so something has to notice the time passing
  if(ScribbleApp::gui) {
    snapTimer = ScribbleApp::gui->setTimer(SNAP_POLL_MS, NULL, [this]() {
      if(checkShapeSnap(mSecSinceEpoch()))
        return SNAP_POLL_MS;
      snapTimer = NULL;  // returning 0 removes it
      return 0;
    });
  }
}

void ScribbleArea::trackShapeSnap(Point pos)
{
  if(snapSamples.empty())
    return;
  snapSamples.push_back(pos);
  if(pos.dist(snapHoldPos)*mScale > SNAP_HOLD_RADIUS) {
    snapHoldPos = pos;
    snapHoldStart = mSecSinceEpoch();
    snapHoldUsed = false;
  }
}

void ScribbleArea::stopShapeSnap()
{
  if(snapTimer && ScribbleApp::gui)
    ScribbleApp::gui->removeTimer(snapTimer);
  snapTimer = NULL;
  snapSamples.clear();
}

bool ScribbleArea::checkShapeSnap(Timestamp now)
{
  if(snapSamples.empty() || snapActive || currMode != MODE_STROKE || !scribbleDoc->strokeBuilder)
    return false;
  int delay = shapeSnapDelayMs(cfg);
  if(delay <= 0)
    return false;
  if(snapHoldUsed || now - snapHoldStart < delay)
    return true;
  // one try per hold: a stroke that is not a shape stays ink, and drawing on is how to try again
  snapHoldUsed = true;
  if(!snapStroke())
    return true;
  snapSamples.clear();
  doRefresh();
  return false;
}

void ScribbleArea::discardStrokeBuilder()
{
  StrokeBuilder* builder = scribbleDoc->strokeBuilder;
  if(!builder)
    return;
  Element* stroke = builder->finish();
  scribbleDoc->updateCurrStroke(builder->getDirty());
  delete builder;
  scribbleDoc->strokeBuilder = NULL;
  if(stroke) {
    scribbleDoc->updateCurrStroke(stroke->bbox());
    stroke->deleteNode();
  }
}

// The scratch-out test alone over a stroke just finished.  If it is one, returns true with what it was
//  drawn over in `erased` - selected, not yet deleted, and possibly nothing.  The scribble itself
//  is left alone: the caller commits it as an ordinary stroke first and only then deletes `erased` and the
//  scribble as a second undo step, so a detection that was wrong costs one undo to get the writing back,
//  with the scribble on the page as the ink it really was.
bool ScribbleArea::scratchOutOnLift(Selection& erased)
{
  std::vector<shaperec::Vec2> stroke;
  stroke.reserve(snapSamples.size());
  for(const Point& pt : snapSamples)
    stroke.emplace_back(pt.x*mScale, pt.y*mScale);
  shaperec::Result result = shaperec::recognizeScribble(stroke, shaperec::liftParams(cfg->Int("liftScratchOutLevel")));
  if(result.kind != shaperec::Kind::Scribble)
    return false;
  std::vector<Point> area;
  for(const shaperec::Vec2& pt : result.points)
    area.push_back(Point(pt.x/mScale, pt.y/mScale));
  if(area.size() < 3)
    return false;
  // the selector goes before `erased` does (and detaches itself from it); the scribble is not on the
  //  page yet, so it cannot select itself
  ScratchOutSelector selector(&erased, area);
  erased.doSelect();
  // a scratch-out over nothing is still a scratch-out: the caller records it (and removes the scribble)
  //  the same way, so it is always an undo step and a wrong detection always costs exactly one undo
  return true;
}

// Runs the recognizer over the stroke so far and, if it is a shape, swaps the ink for it.  Returns false
//  (and changes nothing) if the stroke is not recognized.
bool ScribbleArea::snapStroke()
{
  // the recognizer's absolute thresholds (hold radius, hook length, staircase chords) are in screen
  //  pixels, so it has to see the stroke at the size it appears on screen
  std::vector<shaperec::Vec2> stroke;
  stroke.reserve(snapSamples.size());
  for(const Point& pt : snapSamples)
    stroke.emplace_back(pt.x*mScale, pt.y*mScale);
  shaperec::Result result = shaperec::recognizeHold(stroke, cfg->Bool("shapeSnapTriangle"), cfg->Bool("shapeSnapPolyline"));
  if(cfg->Int("recordShapeStrokes") && !ScribbleApp::app->libraryRoot.empty()) {
    // the lab's .strokes format (labs/shape-recognition/strokefile.h); the label is left for a person to
    //  fill in with what was meant, the comment says what the recognizer made of it
    std::ofstream file(FSPath(ScribbleApp::app->libraryRoot, "shape-strokes.strokes").path, std::ios::app);
    file << "# recognized " << shaperec::kindName(result.kind) << ": " << result.reason << "\n"
         << "stroke " << mSecSinceEpoch() << "\nlabel unlabeled\npoints";
    for(const shaperec::Vec2& pt : stroke)
      file << " " << pt.x << " " << pt.y;
    file << "\nend\n";
  }
  auto toPage = [this](const shaperec::Vec2& pt) { return Point(pt.x/mScale, pt.y/mScale); };

  ShapeParams params;
  switch(result.kind) {
  case shaperec::Kind::Scribble:
  {
    // liftScratchOutLevel 0: scratch-out is off, held or not (the stroke stays ink)
    if(cfg->Int("liftScratchOutLevel") <= 0)
      return false;
    std::vector<Point> area;
    for(const shaperec::Vec2& pt : result.points)
      area.push_back(toPage(pt));
    scratchOut(area);  // takes over the stroke builder: the scribble becomes ink, then is erased
    // the rest of the gesture does nothing; release sees MODE_NONE
    currMode = MODE_NONE;
    return true;
  }
  case shaperec::Kind::Line:
    if(result.points.size() != 2)
      return false;
    params.id = SHAPE_LINE;
    params.points = {toPage(result.points[0]), toPage(result.points[1])};
    params.points[1] = snapRecognizedAngleAt(params, 1, params.points[1]);
    break;
  case shaperec::Kind::Quad:
  {
    if(result.points.size() != 4)
      return false;
    std::vector<Point> corners;
    for(const shaperec::Vec2& pt : result.points)
      corners.push_back(toPage(pt));
    // the recognizer snaps a nearly straight rectangle exactly onto the axes, so an exact test is enough
    Point side = corners[1] - corners[0];
    Dim eps = 1E-6*side.dist();
    if(std::abs(side.x) <= eps || std::abs(side.y) <= eps) {
      params.id = SHAPE_BOX;
      params.points = {corners[0], corners[2]};
    }
    else {
      // a box cannot be rotated (rotation demotes it), so a tilted rectangle is a closed polyline
      params.id = SHAPE_POLYLINE;
      params.flags = SHAPEFLAG_CLOSED;
      params.points = corners;
    }
    break;
  }
  case shaperec::Kind::Triangle:
    if(result.points.size() != 3)
      return false;
    // left as drawn: no 45 degree snap, which would move each corner relative to an unsnapped neighbour
    params.id = SHAPE_POLYLINE;
    params.flags = SHAPEFLAG_CLOSED;
    for(const shaperec::Vec2& pt : result.points)
      params.points.push_back(toPage(pt));
    break;
  case shaperec::Kind::Polyline:
    if(result.points.size() < 3)
      return false;
    params.id = SHAPE_POLYLINE;
    for(const shaperec::Vec2& pt : result.points)
      params.points.push_back(toPage(pt));
    // each point snaps relative to the one before it, already snapped (a square root's long top turns
    //  horizontal), and an interior point also to the next, so a corner can lock to a right angle
    for(int i = 1; i < int(params.points.size()); ++i)
      params.points[i] = snapRecognizedAngleAt(params, i, params.points[i]);
    break;
  case shaperec::Kind::Ellipse:
  {
    Point center = toPage(result.center);
    Dim radiusX = result.radiusX/mScale, radiusY = result.radiusY/mScale;
    Dim cosAngle = std::cos(result.angle), sinAngle = std::sin(result.angle);
    if(result.circle || std::abs(sinAngle) < 1E-6 || std::abs(cosAngle) < 1E-6) {
      if(!result.circle && std::abs(cosAngle) < 1E-6)
        std::swap(radiusX, radiusY);
      params.id = SHAPE_ELLIPSE;
      params.points = {center - Point(radiusX, radiusY), center + Point(radiusX, radiusY)};
    }
    else {
      // tightness 1 passes exactly through the points, which all lie on the ellipse
      params.id = SHAPE_CURVE;
      params.flags = SHAPEFLAG_CLOSED;
      params.tightness = 1;
      for(int i = 0; i < SNAP_ELLIPSE_POINTS; ++i) {
        Dim theta = 2*M_PI*i/SNAP_ELLIPSE_POINTS;
        Point local(radiusX*std::cos(theta), radiusY*std::sin(theta));
        params.points.push_back(center + Point(local.x*cosAngle - local.y*sinAngle,
            local.x*sinAngle + local.y*cosAngle));
      }
    }
    break;
  }
  default:
    return false;
  }

  // the nib the ink ended with: the pen's angle, or the stylus' with Tilt the chisel
  Point tiltAxis;
  bool hasTiltAxis = scribbleDoc->strokeBuilder && scribbleDoc->strokeBuilder->lastNibAxis(&tiltAxis);
  applyPenNib(params, hasTiltAxis ? &tiltAxis : NULL);
  discardStrokeBuilder();
  currStroke = createShapeElement(params);
  snapParams = currStroke->shapeParams();
  snapAnchor = snapSamples.back();
  snapActive = true;
  HAPTIC_TICK();  // once: the hold's snap, snapActive stays set until the pen lifts
  angleSnapHeld = true;  // the snap's own tick covers the angle it landed on
  scribbleDoc->updateCurrStroke(currStroke->bbox());
  return true;
}

// After the snap the pen keeps control of the shape until it lifts: a line's or open polyline's end
//  follows it, anything closed is scaled about its centre by how far the pen has moved towards or away from that centre.
void ScribbleArea::scaleSnapShape(Point pos)
{
  if(!currStroke || snapParams.points.empty())
    return;
  ShapeParams params = snapParams;
  bool openPolyline = params.id == SHAPE_POLYLINE && !(params.flags & SHAPEFLAG_CLOSED);
  if(params.id == SHAPE_LINE || openPolyline) {
    // an open shape ends where the pen is held, so its end follows the pen (a square root's top is
    //  drawn out to cover what goes under it)
    params.points.back() += pos - snapAnchor;
    // by distance, like editing: the angle snap is only for the recognized shape itself
    params.points.back() = snapShapeAngleAt(params, int(params.points.size()) - 1, params.points.back());
  }
  else {
    Point lo = params.points.front(), hi = lo;
    for(const Point& pt : params.points) {
      lo = Point(std::min(lo.x, pt.x), std::min(lo.y, pt.y));
      hi = Point(std::max(hi.x, pt.x), std::max(hi.y, pt.y));
    }
    Point center = (lo + hi)/2;
    Dim startDist = snapAnchor.dist(center);
    if(startDist*mScale < 1)
      return;  // the pen is on the centre, so there is no distance to scale by
    Dim scale = std::max(Dim(0.05), pos.dist(center)/startDist);
    for(Point& pt : params.points)
      pt = center + (pt - center)*scale;
  }
  scribbleDoc->updateCurrStroke(currStroke->bbox());
  currStroke->setShapeParams(params);
  scribbleDoc->updateCurrStroke(currStroke->bbox());
}

// Called from the release with the undo action already open.  The shape as it snapped is always one
//  history step; if the gesture then changed it meaningfully, that change is a second step, so undo goes
//  back to what was recognized before it goes back to nothing.
void ScribbleArea::commitSnapShape()
{
  snapActive = false;
  Element* shape = currStroke;
  currStroke = NULL;
  if(!shape)
    return;
  Rect bbox = shape->bbox();
  scribbleDoc->updateCurrStroke(bbox);
  if(!bbox.isValid() || !currPage->rect().intersects(bbox) || (bbox.width() < 1 && bbox.height() < 1)) {
    shape->deleteNode();
    return;
  }
  if(!currPage->rect().contains(bbox))
    dirtyScreen(bbox);
  if(cfg->Bool("growWithPen"))
    growPage(bbox);

  ShapeParams scaled = shape->shapeParams();
  Dim moved = 0;
  if(scaled.points.size() == snapParams.points.size()) {
    for(size_t i = 0; i < scaled.points.size(); ++i)
      moved = std::max(moved, scaled.points[i].dist(snapParams.points[i]));
  }
  bool changed = moved*mScale > SNAP_CHANGE_MIN;
  if(changed)
    shape->setShapeParams(snapParams);
  // a snapped marker stroke goes under the layer's ink, as it would have unsnapped (DRAW_UNDER)
  Element* under = currPen()->hasFlag(ScribblePen::DRAW_UNDER) ?
      currPage->layerFirstElement(scribbleDoc->document->layers.currentId) : NULL;
  if(under)
    currPage->addStroke(shape, under);
  else
    currPage->addStroke(shape);  // creates the StrokeAddedItem
  // a shape is not handwriting, but it does end any stroke group in progress
  groupStrokes();
  if(changed) {
    scribbleDoc->endAction();
    scribbleDoc->startAction(currPageNum);  // closed by doReleaseEvent
    shape->setShapeParams(scaled);
    scribbleDoc->history->addItem(new ShapeChangedItem(shape, currPage, snapParams));
  }
  scribbleDoc->updateCurrStroke(shape->bbox());
}

// The held scratch-out, fired by the hold timer while the pen is still down (no action is open).  Like the
//  lift scratch-out it is two undo steps, so the history holds all three states - before, the scribble
//  over everything, and both gone: the scribble is committed as ink (step 1), then what it was drawn over
//  is deleted together with the scribble (step 2).  It used to discard the ink and erase in one step, so a
//  wrong detection could not be undone back to the scribble.  Returns the number of elements erased, not
//  counting the scribble.
int ScribbleArea::scratchOut(const std::vector<Point>& area)
{
  if(area.size() < 3) {
    discardStrokeBuilder();
    return 0;
  }
  // declared in this order so the selector is destroyed first, while the selection it points to lives;
  //  selected before the scribble is on the page, so it cannot select itself
  Selection erased(currPage, Selection::STROKEDRAW_NONE);
  ScratchOutSelector selector(&erased, area);
  erased.doSelect();
  int count = erased.count();

  Element* scribble = NULL;
  if(StrokeBuilder* builder = scribbleDoc->strokeBuilder) {
    scribble = builder->finish();
    if(scribble && !currPen()->hasFlag(ScribblePen::EPHEMERAL))
      builder->simplifyFinished(scribble, strokeSimplifyPreset(cfg->Int("strokeSimplify")));
    scribbleDoc->updateCurrStroke(builder->getDirty());
    delete builder;
    scribbleDoc->strokeBuilder = NULL;
  }
  if(scribble) {
    scribbleDoc->updateCurrStroke(scribble->bbox());
    if(currPage->rect().intersects(scribble->bbox()) && !currPen()->hasFlag(ScribblePen::EPHEMERAL)) {
      // step 1: the scribble as ordinary ink.  It is not handwriting to group, and the open group may hold
      //  strokes about to be erased, so end the group now while they are all alive
      scribbleDoc->startAction(currPageNum);
      groupStrokes(NULL);
      currPage->addStroke(scribble);
      scribbleDoc->endAction();
      erased.addStroke(scribble);
    }
    else {
      scribble->deleteNode();
      scribble = NULL;
    }
  }
  // step 2: the erase, of the scribble too.  A scratch-out over nothing is recorded the same way (as on lift)
  if(erased.count() > 0) {
    scribbleDoc->startAction(currPageNum);
    if(!scribble)
      groupStrokes(NULL);
    erased.deleteStrokes();
    scribbleDoc->endAction();
  }
  return count;
}

// groupStrokes():
//  called with Stroke* to add to recent stroke list; if passed NULL pointer (the default param) or if
//  stroke is not estimated to be on the same rule line as the previous strokes, all strokes in the recent
//  strokes list will be processed and the list cleared.
// Originally, I had tried to use the undo list instead of saving the Stroke ptrs to separate list; this
//  became very messy; really, it was a dumb idea from the start - what was I thinking?!?

void ScribbleArea::groupStrokes(Element* b)
{
  if(!cfg->Bool("groupStrokes"))
    return;
  // a shape is not handwriting; passing NULL still ends any open group, which is what we want
  if(b && b->isShape())
    b = NULL;

  if(!recentStrokes.empty()) {
    const Timestamp GROUP_DT_MAX = 2500;  // 2.5 seconds
    // a group is measured against the ruling it was written on, and a stroke on a different ruling (in
    //  or out of a region) ends it
    const RulingFrame groupFrame = currPage->rulingAt(recentStrokes.front()->com());
    // page distances, so on uneven lines the height of the line the group is on
    const Dim yruling = groupFrame.lineHeightAt(recentStrokes.front()->com(), Page::BLANK_Y_RULING);
    const Dim GROUP_DX_MIN = -0.25*yruling;
    const Dim GROUP_DX_MAX = 1.5*yruling;
    const Dim GROUP_DY_MIN = -1.25*yruling;
    const Dim GROUP_DY_MAX = 1.25*yruling;
    const Dim TIGHT_DY_MIN = -1.0*yruling;
    const Dim TIGHT_DY_MAX = 0.8*yruling;

    Element* a = recentStrokes.back();
    strokeGroupYCenter += a->bbox().center().y;
    Dim ycenter = strokeGroupYCenter/recentStrokes.size();
    Dim miny = ycenter + (recentStrokes.size() > 3 ? TIGHT_DY_MIN : GROUP_DY_MIN);
    Dim maxy = ycenter + (recentStrokes.size() > 3 ? TIGHT_DY_MAX : GROUP_DY_MAX);
    if(!b || a->timestamp() + GROUP_DT_MAX < b->timestamp()
          || currPage->regionAt(b->com()) != groupFrame.region
          || a->bbox().right + GROUP_DX_MAX < b->bbox().left
          || a->bbox().left + GROUP_DX_MIN > b->bbox().right
          || b->bbox().top < miny
          || b->bbox().bottom > maxy) {
      // end of group ... set com.y for each stroke to group's average
      // group must contain at least 4 strokes; the page-y alignment below means nothing on tilted lines,
      //  so a tilted region's handwriting is left ungrouped
      if(recentStrokes.size() > 3 && !groupFrame.isRotated()) {
        for(Element* s : recentStrokes)
          s->setCom(Point(s->com().x, ycenter));
        // special handling needed for whiteboarding since we are making a change outside the undo system
        scribbleDoc->strokesUpdated(recentStrokes);
      }
      // all done!
      recentStrokes.clear();
      strokeGroupYCenter = 0;
    }
  }
  if(b)
    recentStrokes.push_back(b);
}

void ScribbleArea::addRegionsToInsertSpace(Selection* sel, const std::function<bool(const Rect&)>& past)
{
  for(Element* region : sel->page->regions()) {
    if(sel->page->isRegionEditable(region) && past(region->bbox()))
      sel->addStroke(region);
  }
}

int ScribbleArea::dimToPageNum(const Point& pos) const
{
  if(viewMode == VIEWMODE_SINGLE)
    return currPageNum;

  Dim d = 0;
  unsigned int npages = numPages();
  if(viewMode == VIEWMODE_VERT) {
    for(unsigned int ii = 0; ii < npages; ii++) {
      d += pageLayoutHeight(page(ii)) + pageSpacing;
      if(d > pos.y)
        return ii;
    }
  }
  else if(viewMode == VIEWMODE_HORZ) {
    for(unsigned int ii = 0; ii < npages; ii++) {
      d += page(ii)->width() + pageSpacing;
      if(d > pos.x)
        return ii;
    }
  }
  return npages;  // past end (ghost page)
}

Point ScribbleArea::dimToPageDim(const Point& p) const
{
  return Point(p.x - currPageXOrigin, p.y - currPageYOrigin);
}

Rect ScribbleArea::dimToPageDim(Rect r) const
{
  return r.translate(-currPageXOrigin, -currPageYOrigin);
}

Point ScribbleArea::pageDimToDim(const Point& p) const
{
  return Point(p.x + currPageXOrigin, p.y + currPageYOrigin);
}

Rect ScribbleArea::pageDimToDim(Rect r) const
{
  return r.translate(currPageXOrigin, currPageYOrigin);
}

bool ScribbleArea::isPageVisible(int pagenum)
{
  return viewMode == VIEWMODE_SINGLE ? currPageNum == pagenum
      : pagenum < numPages() && isVisible(page(pagenum)->rect().translate(getPageOrigin(pagenum)));
}

// used by bookmarkview and mainwindow (for jumping to page)
// pos is in page Dim of specified page
void ScribbleArea::doGotoPos(int pagenum, Point pos, bool exact)
{
  doCancelAction();
  exact ? gotoPos(pagenum, pos) : viewPos(pagenum, pos);
  doRefresh();
}

// keeps the page an explicit navigation chose current through the pan that brings it into view (doPan())
namespace {
struct HoldPageNum
{
  bool& flag;
  bool wasHeld;
  HoldPageNum(bool& holdFlag) : flag(holdFlag), wasHeld(holdFlag) { flag = true; }
  ~HoldPageNum() { flag = wasHeld; }
};
}

void ScribbleArea::viewPos(int pagenum, Point pos)
{
  HoldPageNum hold(holdPageNum);
  recordJumpTo(pagenum);
  setPageNum(pagenum);
  setVisiblePos(pageDimToDim(pos));
}

void ScribbleArea::gotoPos(int pagenum, Point pos, bool savepos)
{
  HoldPageNum hold(holdPageNum);
  if(savepos)
    recordJumpTo(pagenum);
  setPageNum(pagenum);
  setCornerPos(pageDimToDim(pos));
}

void ScribbleArea::restoreView(int pagenum, Point pos, Dim zoom)
{
  if(zoom > 0) {
    setZoom(zoom);
    zoomStepsIdx = nearestZoomStep(mZoom);
  }
  // the file may have lost pages since the view was taken (reloaded after an outside edit)
  gotoPos(std::max(0, std::min(pagenum, numPages() - 1)), pos, false);
  uiChanged(UIState::Zoom);
}

// used for next page, prev page, so we never save previous position
void ScribbleArea::gotoPage(int pagenum)
{
  Point currpos = screenToDim(Point(0,0));
  if(pagenum >= numPages())  // goto end of last page
    gotoPos(numPages()-1, Point(viewMode == VIEWMODE_VERT ? currpos.x : -10, INT_MAX), false);
  else
    gotoPos(pagenum, Point(viewMode == VIEWMODE_VERT ? currpos.x : -10, -10), false);
}

// r is in page Dim of specified page
void ScribbleArea::viewRect(int pagenum, const Rect& r)
{
  HoldPageNum hold(holdPageNum);
  if(pagenum != currPageNum)
    setPageNum(pagenum);
  if(!isVisible(pageDimToDim(r)))
    setCenterPos(pageDimToDim(r.center()));
}

// adjust position and zoom to view entire rect r - used for optional view syncing for shared whiteboarding
void ScribbleArea::setViewBox(const DocViewBox& vb)
{
  HoldPageNum hold(holdPageNum);
  setPageNum(vb.pagenum);
  Rect r = pageDimToDim(vb.box);
  Rect s = screenToDim(screenRect);
  // ensure viewbox fits on screen
  Dim scale = std::min(s.width()/r.width(), s.height()/r.height());
  // don't set zoom level higher than master (e.g., in case our screen is bigger than master)
  Dim newzoom = zoomSteps[nearestZoomStep(std::min(scale*mZoom, vb.zoom))];
  if(newzoom != mZoom)
    setZoom(newzoom);
  setCenterPos(r.center());
}

// returns box enclosing page content only (not off-page regions); uses pagenum and page dim instead of
//  global dim to handle page growth on slaves due to annotations in SWB lecture mode
DocViewBox ScribbleArea::getViewBox() const
{
  Rect s = dimToPageDim(screenToDim(screenRect));
  // TODO: we don't account for multiple pages visible with different dimensions!
  if(viewMode != VIEWMODE_HORZ && s.width() > currPage->width()) {
    s.left = 0;
    s.right = currPage->width();
  }
  if(viewMode != VIEWMODE_VERT && s.height() > currPage->height()) {
    s.top = 0;
    s.bottom = currPage->height();
  }
  return DocViewBox(currPageNum, s, mZoom);
}

// ensure selection is visible
void ScribbleArea::viewSelection()
{
  if(currSelection)
    viewRect(currSelPageNum, currSelection->getBGBBox());
}

// the jump history is per document (ScribbleDoc::jumpHistory); only jumps over MIN_JUMP_PAGES or more pages
//  are recorded, so scrolling, paging and the like never end up in it
JumpLocation ScribbleArea::currentLocation() const
{
  DocPosition pos = getPos();
  JumpLocation location;
  location.pagenum = pos.pagenum;
  location.x = pos.pos.x;
  location.y = pos.pos.y;
  return location;
}

// call before the view moves
void ScribbleArea::recordJumpTo(int destPage)
{
  if(scribbleDoc && numPages() > 0 && currPageNum >= 0 && currPageNum < numPages())
    scribbleDoc->jumpHistory.recordJump(currentLocation(), destPage);
}

void ScribbleArea::jumpToPage(int pagenum)
{
  recordJumpTo(std::min(pagenum, numPages() - 1));
  gotoPage(pagenum);
}

// the document may have gained or lost pages since the location was recorded
void ScribbleArea::restoreLocation(const JumpLocation& location)
{
  gotoPos(std::max(0, std::min(location.pagenum, numPages() - 1)), Point(location.x, location.y), false);
  uiChanged(UIState::PageNumChange);
}

void ScribbleArea::prevView()
{
  JumpLocation target;
  if(scribbleDoc && scribbleDoc->jumpHistory.back(currentLocation(), &target))
    restoreLocation(target);
}

void ScribbleArea::nextView()
{
  JumpLocation target;
  if(scribbleDoc && scribbleDoc->jumpHistory.forward(currentLocation(), &target))
    restoreLocation(target);
}

DocPosition ScribbleArea::getPos() const
{
  return DocPosition(currPageNum, dimToPageDim(screenToDim(Point(0,0))));
}

// double tap zooms to the same gapless fit width a pinch snaps to; a second one, at fit, back to 100%
void ScribbleArea::doDblClickAction(Point pos)
{
  //scribbleDoc->setActiveArea(this);
  if(numPages() < 1)
    return;
  // the tapped page (clamped: past the last page dimToPageNum() gives the ghost page, which has no Page)
  int pagenum = std::min(dimToPageNum(screenToDim(pos)), numPages() - 1);
  Dim wzoom = fitWidthZoom(pagenum);
  if(std::abs(mZoom/wzoom - 1) < 1E-3) {
    zoomTo(1, pos.x, pos.y);
    roundZoom(pos.x, pos.y); // update zoom step index
  }
  else {
    zoomTo(wzoom, pos.x, pos.y);
    zoomStepsIdx = nearestZoomStep(mZoom);
    alignFitPage(pagenum, true);
  }
  uiChanged(UIState::Zoom);
}

bool ScribbleArea::viewHref(const char* href)
{
  // a page (anchor or number) rather than an element on one (docs/agent/links.md)
  int pagetarget = scribbleDoc->document->findPageTarget(href);
  if(pagetarget >= 0) {
    jumpToPage(pagetarget);
    return true;
  }
  int targetpagenum = currPageNum;  // search is done backwards from this page
  SvgNode* n = scribbleDoc->document->findNamedNode(href, &targetpagenum);
  if(!n)
    return false;
  Rect r = n->bounds();
  Page* pg = page(targetpagenum);
  Point cornerpos(r.left - 5, std::min(r.top, pg->getYforLine(pg->getLine(r.center().y)) - 5));
  viewPos(targetpagenum, cornerpos);
  return true;
}

// handle clicking on links
bool ScribbleArea::doClickAction(Point pos)
{
  //scribbleDoc->setActiveArea(this);
  // check for click on link
  Point gpos = screenToDim(pos);
  int pagenum = dimToPageNum(gpos);
  if(pagenum >= numPages())
    return false;
  // change the page ... should we be doing this? (Note that the pan tool already did this)
  if(pagenum != currPageNum)
    setPageNum(pagenum);
  // a tap with the Pan tool or a panning finger flips a strip of tape (docs/agent/tape.md); generous reach,
  //  since this is also where a finger's tap arrives
  if(Element* tape = tapeHit(dimToPageDim(gpos), true)) {
    toggleTape(tape);
    uiChanged(UIState::ReleaseEvent);
    return true;
  }
  const char* href = page(pagenum)->getHyperRef(dimToPageDim(gpos));
  // "#..." is within this document: a page anchor, a page number or (older documents) a bookmark's id
  if(!href || !href[0]) {}
  else if(href[0] == '#')
    viewHref(href);
  else
    scribbleDoc->openURL(href);
  return href != NULL;
}

// a two finger tap undoes one step
void ScribbleArea::doTwoFingerTap()
{
  scribbleDoc->doCommand(ID_UNDO);
}

// how near (screen units) a finger tap must land to a shape's outline: a fingertip is far blunter than
//  the pen PATHSELECT_RADIUS is sized for
static constexpr Dim TOUCH_TAP_RADIUS = 16;

// the shape or image a finger tap at pos (page coords) lands on, topmost first; handwriting is not
//  taken - a tap is too blunt to pick one stroke out of a word, and that is the Select tool's job
Element* ScribbleArea::touchTapTarget(Point pos) const
{
  Dim radius = TOUCH_TAP_RADIUS/mZoom;
  Element* hit = NULL;  // the last hit is the topmost, as it is drawn over the others
  for(Element* s : currPage->children()) {
    // a locked or hidden layer is out of reach here as it is for the Select tool
    if(!currPage->isEditable(s) || s->isRulingRegion() || s->isPageTag())
      continue;
    if(s->node->type() == SvgNode::IMAGE) {
      if(s->bbox().contains(pos))
        hit = s;
    }
    else if(s->isShape() && s->node->type() == SvgNode::PATH && Rect(s->bbox()).pad(radius).contains(pos)) {
      const Path2D& path = *static_cast<SvgPath*>(s->node)->path();
      const Transform2D tf = s->node->totalTransform();
      Dim dist = tf.isIdentity() ? path.distToPoint(pos) : Path2D(path).transform(tf).distToPoint(pos);
      if(dist < radius)
        hit = s;
    }
  }
  return hit;
}

// select one element as the Select tool would, with a shape's parameter handles up - without changing
//  the active tool, which is the point: fixing a shape that snapped a little wrong should not cost a trip
//  to the Select tool and back
void ScribbleArea::selectTapped(Element* target)
{
  // an open polyline is finished (not selected) first, as any other tool switch would - after this the
  //  shape tool must not go on adding points to it behind the selection
  finishShape();
  clearSelection();
  currSelection = new Selection(currPage);
  currSelPageNum = currPageNum;
  currSelection->addStroke(target);
  rectSelector = new RectSelector(currSelection, mZoom, true);
  useShapeSelector();
  currSelection->shrink();
  dirtyScreen(currSelection->getBGBBox());
  uiChanged(UIState::SelChange);
  if(cfg->Bool("popupToolbar")) {
    Rect r = currSelection->getBGBBox();
    app->showSelToolbar(screenToGlobal(dimToScreen(pageDimToDim(Point(r.right, r.bottom)))));
  }
}

// A finger tap where touch pans (i.e. a pen is in use) and no link took it: on a shape or image it selects
//  that element and enters its edit mode, whatever the tool; anywhere else it clears the selection - the
//  pen-free way out of shape edit mode.  A tap on the selection itself keeps it.
bool ScribbleArea::doTouchTap(Point pos)
{
  if(placingTags())
    return false;
  Point gpos = screenToDim(pos);
  int pagenum = dimToPageNum(gpos);
  Element* target = NULL;
  if(pagenum < numPages()) {
    if(pagenum != currPageNum)
      setPageNum(pagenum);
    Point pagepos = dimToPageDim(gpos);
    if(currSelection && currSelPageNum == currPageNum && selectionHit(pagepos, true))
      return true;
    target = touchTapTarget(pagepos);
  }
  if(target) {
    selectTapped(target);
    return true;
  }
  if(!currSelection) {
    // empty canvas; false so a second tap still counts as a double tap
    if(!expandTapped(gpos) && pagenum < numPages())
      scheduleTapPaste(gpos);
    return false;
  }
  clearSelection();
  uiChanged(UIState::SelChange);
  return true;
}

static constexpr int TAP_PASTE_DELAY_MS = 560;  // just past ScribbleInput's MAX_DBLCLICK_TIME (500)

void ScribbleArea::scheduleTapPaste(Point gpos)
{
  if(!app->clipboard || app->clipboard->count() < 1 || placingTags())
    return;
#if SUMI_QT_HOST
  if(app->hostPressClosedPaste)
    return;  // this tap dismissed the popup
#endif
  tapPasteTime = scribbleInput->initPointerTime;
  tapPastePos = gpos;
  tapPasteTimer = ScribbleApp::gui->setTimer(TAP_PASTE_DELAY_MS, NULL, tapPasteTimer, [this]() {
    tapPasteTimer = NULL;
    showTapPaste();
    return 0;
  });
}

// initPointerTime is reset by every new press from any source, so if it is not the tap's, something
//  touched the screen since (second tap, pan, pinch, pen) and the tap was not a lone one
bool ScribbleArea::tapPasteValid() const
{
  return tapPasteTime != 0 && scribbleInput->initPointerTime == tapPasteTime
      && scribbleInput->scribbling == ScribbleInput::NOT_SCRIBBLING && !currSelection
      && app->clipboard && app->clipboard->count() > 0;
}

void ScribbleArea::showTapPaste()
{
  if(!tapPasteValid())
    return;
  // the selection popup holding only Paste: what a region with nothing selected shows with only the camera
  app->showSelToolbar(screenToGlobal(dimToScreen(tapPastePos)), true);
}

void ScribbleArea::pasteAtTap()
{
  if(!app->clipboard || app->clipboard->count() < 1)
    return;
  Clipboard* clipboard = app->clipboard.get();
  // the bar of an area marked with nothing in it: into the middle of that area, which has then done its job
  if(emptyAreaMarked()) {
    tapPastePos = shotRegion.getBBox().center() + getPageOrigin(shotRegionPage);
    clearShotRegion();
  }
  if(clipboard->content->firstChild()->hasClass("write-page")) {
    doPaste(clipboard, app->clipboardPage, app->clipboardFlags);  // whole pages have no point to go to
  }
  else {
    doPasteAt(clipboard, tapPastePos, PasteFlags(app->clipboardFlags | PasteCenter | PasteOffsetExisting
        | PasteRulingShift | PasteUndoable));
  }
  uiChanged(UIState::Paste);
  doRefresh();
}

// consolidated fn for setting properties of current selection, including hyperref and bookmark creation
// initial motivation was to ensure only one undo item was created; also reduces code duplication
void ScribbleArea::setSelProperties(const StrokeProperties* props, const char* target, Element* bkmktarget,
    const char* idstr, bool forcenormal, Page* anchorpage)
{
  doCancelAction();
  if(!currSelection)
    return;
  viewSelection();
  scribbleDoc->startAction(currPageNum);

  // a link to a page names the page's anchor; the first link to a page assigns it, in this same undo step
  std::string anchorhref;
  if(anchorpage && !target && !bkmktarget && anchorpage->ensureLoaded()) {
    if(anchorpage->anchorId.empty()) {
      if(scribbleDoc->history->undoable())
        scribbleDoc->history->addItem(new PageAnchorItem(anchorpage));  // records the previous (no) anchor
      anchorpage->setAnchorId(("pg-" + randomStr(10)).c_str());
    }
    anchorhref = "#" + anchorpage->anchorId;
    target = anchorhref.c_str();
  }

  if(props && (props->color != Color::INVALID_COLOR || props->width > 0))
    currSelection->setStrokeProperties(*props);

  // create sorted list of strokes, flattening any hyperrefs and reverting any bookmarks
  std::vector<Element*> sorted;
  if(target || bkmktarget || idstr || forcenormal) {
    std::vector<Element*> sorted0;
    sorted0.reserve(currSelection->count());
    for(Element* s : currSelection->sourceNode->children()) {
      if(s->isSelected(currSelection))
        sorted0.push_back(s);
    }

    // can't (easily) add/remove strokes from page or selection while iterating, so do in 2 stages
    sorted.reserve(sorted0.size());
    for(Element* s : sorted0) {
      // flatten our structure nodes (but not external ones)
      if(s->isMultiStroke()) {
        for(Element* ss : s->children()) {
          Element* t = ss->cloneNode();
          currPage->addStroke(t, s);
          if(s->node->hasTransform()) {
            t->applyTransform(s->node->getTransform());
            t->commitTransform();
          }
          currSelection->addStroke(t);
          sorted.push_back(t);
        }
        currSelection->removeStroke(s);
        currPage->removeStroke(s);  // delete original
      }
      else if(s->isBookmark()) {
        Element* t = s->cloneNode();
        t->node->removeClass("bookmark");
        currPage->addStroke(t, s);
        currSelection->addStroke(t);
        currSelection->removeStroke(s);
        currPage->removeStroke(s);  // delete original
        sorted.push_back(t);
      }
      else
        sorted.push_back(s);
    }
  }

  if(target || bkmktarget) {
    // create hyperref, then *replace* strokes with it
    Element* h = new Element(new SvgG());  //SvgNode::A));
    h->node->addClass("hyperref");
    for(Element* s : sorted)
      h->addChild(s->cloneNode());
    // invisible rect (for browsers) is now inserted in Element::serializeAttr
    if(bkmktarget) {
      // bookmark pasted from clipboard (or in legacy document) may not have id set
      if(!bkmktarget->nodeId() || !bkmktarget->nodeId()[0] ) {
        // replace bookmark w/ labeled copy since we don't have a way to undo setting id string of original
        Element* newbkmk = bkmktarget->cloneNode();
        Page* page = scribbleDoc->document->pageForElement(bkmktarget);
        newbkmk->setNodeId(("b-" + randomStr(10)).c_str());
        page->addStroke(newbkmk, bkmktarget);
        page->removeStroke(bkmktarget);
        bkmktarget = newbkmk;
      }
      h->sethref((std::string("#") + bkmktarget->nodeId()).c_str());
    }
    else
      h->sethref(target);
    currPage->addStroke(h, sorted.back());
    currSelection->deleteStrokes();
    currSelection->addStroke(h);
  }
  else if(idstr) {
    // convert to bookmark with id
    Element* bkmk;
    if(sorted.size() > 1) {
      //SvgG* bkmkNode = new SvgG(NULL);
      bkmk = new Element(new SvgG());  //static_cast<Element*>(bkmkNode->ext());
      for(Element* s : sorted)
        bkmk->containerNode()->addChild(s->cloneNode()->node);
    }
    else
      bkmk = sorted.front()->cloneNode();
    bkmk->setNodeId(idstr);
    bkmk->node->addClass("bookmark");
    currPage->addStroke(bkmk, sorted.back());
    currSelection->deleteStrokes();
    currSelection->addStroke(bkmk);
  }
  scribbleDoc->endAction();
  uiChanged(UIState::SetSelProps);
  doRefresh();
}

// apply the head toggles to an already-drawn shape, so adding an arrow to an existing polyline does not
//  mean redrawing it.  Returns false if the selection is not a single shape that can carry heads.
bool ScribbleArea::setSelShapeOptions(int flags, Dim radius)
{
  // a polyline or curve being placed takes the toggles itself.  This has to come before
  //  doCancelAction(), which discards the shape in progress (cancelShape): toggling an arrowhead
  //  half way through a polyline used to throw the polyline away
  if(shapeInProgress) {
    editShapeInProgress(flags, SHAPEFLAG_HEADSTART | SHAPEFLAG_HEADEND | SHAPEFLAG_ROUNDED, -1, radius);
    return true;
  }
  doCancelAction();
  if(!currSelection || currSelection->count() != 1)
    return false;
  Element* shape = currSelection->strokes.front();
  const ShapeDef* def = shape->isShape() ? shapeDef(shape->shapeParams().id) : NULL;
  if(!def)
    return false;
  // only the toggles that mean something for this shape may touch it, so switching tools with a shape
  //  still selected cannot strip flags the shape legitimately carries
  int mask = (def->allowsHeads ? (SHAPEFLAG_HEADSTART | SHAPEFLAG_HEADEND) : 0)
      | (def->allowsRounding ? SHAPEFLAG_ROUNDED : 0);
  if(!mask)
    return false;
  ShapeParams params = shape->shapeParams();
  int newflags = (params.flags & ~mask) | (flags & mask);
  // a shape switched to rounded for the first time has no radius yet; give it the configured one
  Dim newrx = params.rx, newry = params.ry;
  if((newflags & SHAPEFLAG_ROUNDED) && newrx <= 0 && newry <= 0) {
    newrx = radius;
    newry = radius;
  }
  if(newflags == params.flags && newrx == params.rx && newry == params.ry)
    return true;
  viewSelection();
  dirtyScreen(currSelection->getBGBBox());
  scribbleDoc->startAction(currPageNum);
  scribbleDoc->history->addItem(new ShapeChangedItem(shape, currPage, params));
  params.flags = newflags;
  params.rx = newrx;
  params.ry = newry;
  shape->setShapeParams(params);
  currSelection->invalidateBBox();
  if(shapeSelector)
    shapeSelector->updateHandles();
  currSelection->xchgBGDirty(true);
  scribbleDoc->endAction();
  dirtyScreen(currSelection->getBGBBox());
  uiChanged(UIState::SetSelProps);
  doRefresh();
  return true;
}

// return the target of the first HyperRef found in currSelection or NULL
const char* ScribbleArea::getHyperRef() const
{
  Element* s;
  if(currSelection && (s = currSelection->getFirstElement( [](const Element* t){ return t->isHyperRef(); } )))
    return s->href();
  return NULL;
}

// return the idStr of the first bookmark in currSelection
const char* ScribbleArea::getIdStr() const
{
  Element* s;
  if(currSelection && (s = currSelection->getFirstElement( [](const Element* t){ return t->isBookmark(); } )))
    return s->nodeId();
  return NULL;
}

void ScribbleArea::ungroupSelection()
{
  if(!currSelection)
    return;
  viewSelection();
  scribbleDoc->startAction(currPageNum);
  currSelection->ungroup();
  scribbleDoc->endAction();
}

void ScribbleArea::insertImage(Image image, Dim fitWidth, Dim fitHeight)
{
  std::vector<Image> images;
  images.push_back(std::move(image));
  insertImages(std::move(images), fitWidth, fitHeight);
}

// Several images (the pages of a scan) as one paste, so one undo step and one selection: stacked top to
//  bottom in order, the first where a single image would go
void ScribbleArea::insertImages(std::vector<Image> images, Dim fitWidth, Dim fitHeight)
{
  static constexpr Dim STACK_GAP = 20;

  if(images.empty())
    return;
  doCancelAction();
  Clipboard clip;
  Point center = screenToDim(screenRect.center());
  Rect stack;
  for(Image& image : images) {
    Dim imgw = image.getWidth()*unitsPerPx, imgh = image.getHeight()*unitsPerPx;
    // a PDF page comes with its own size in page units and may fill the page; a photo is at most half of it
    Dim maxFraction = 0.5;
    if(fitWidth > 0 && fitHeight > 0) {
      imgw = fitWidth;
      imgh = fitHeight;
      maxFraction = 1.0;
    }
    Dim s = std::min(Dim(1), std::min(currPage->width()*maxFraction/imgw, currPage->height()*maxFraction/imgh));
    Rect bbox = stack.isValid() ? Rect::ltwh(center.x - imgw*s/2, stack.bottom + STACK_GAP, imgw*s, imgh*s)
        : Rect::centerwh(center, imgw*s, imgh*s);
    stack.rectUnion(bbox);
    clip.addStroke(new Element(new SvgImage(std::move(image), bbox)));
  }
  // doPasteAt pulls a stack that would hang off the page back onto it, so a stack that runs out of room
  //  overlaps at the bottom of the page rather than disappearing
  doPasteAt(&clip, stack.center(), PasteFlags(PasteOrigPos | PasteMoveClipboard | PasteUndoable));
  uiChanged(UIState::Paste);
  doRefresh();
}

// Copies the ink of another document's page onto the current page as one selected paste, centred on the
//  view like an inserted image and shrunk (by doPasteAt's "external" rule) when it is much bigger than this
//  page.  Elements stay real strokes; the source page's ruling is not part of its elements and stays behind.
void ScribbleArea::insertPageContent(Page* source)
{
  if(!source)
    return;
  source->ensureLoaded();
  doCancelAction();
  Clipboard clip;
  for(Element* element : source->children())
    clip.addStroke(element->cloneNode());
  if(clip.count() == 0)
    return;
  clip.content->addClass("external");
  doPasteAt(&clip, screenToDim(screenRect.center()), PasteFlags(PasteCenter | PasteMoveClipboard | PasteUndoable));
  uiChanged(UIState::Paste);
  doRefresh();
}

// page units around ink captured without a drawn outline: ~4 mm, enough that the capture does not look
//  cut off at the strokes
static constexpr Dim SCREENSHOT_INK_PADDING = 25;
// The capture reaches past the selection by half its longer side, at least ~1/2 inch and at most ~2 inches
//  (page units, 150 per inch), so the crop - which starts on the selection - can be widened to take in the
//  surroundings: a heading above an exercise, a figure beside it.  Clamped to the page.
static constexpr Dim SCREENSHOT_MARGIN_MIN = 75;
static constexpr Dim SCREENSHOT_MARGIN_MAX = 300;

// Captures the selection gesture's bounding box (or, for a ruled selection, the selected ink's) with a
//  margin around it in the document's own colors, offers a crop that starts on the selection, then copies
//  it or adds it to the current page as an image.
void ScribbleArea::screenshotSelection()
{
  captureScreenshot();
#if !SUMI_QT_HOST
  // an area marked with nothing selected existed only to be captured; its popup is gone now too.  (The Qt
  //  host's dialog does not block here: SumiHost clears the area when that dialog closes.)
  if(!currSelection)
    clearShotRegion();
#endif
}

bool ScribbleArea::prepareScreenshot(ScreenshotCapture* out) const
{
  int pagenum = !shotRegion.empty() ? shotRegionPage : currSelection ? currSelPageNum : -1;
  // A ruled or path selection has no outline of its own, only the ink it caught, whose bbox runs right up
  //  to the strokes; the padding gives the capture a margin.  A drawn outline is taken as the user drew it.
  Rect selected = !shotRegion.empty() ? shotRegion.getBBox()
      : currSelection ? currSelection->getBBox().pad(SCREENSHOT_INK_PADDING) : Rect();
  Page* srcPage = pagenum >= 0 && pagenum < numPages() ? page(pagenum) : NULL;
  if(!srcPage || !selected.isValid())
    return false;
  selected = selected.rectIntersect(srcPage->rect());
  if(!selected.isValid() || selected.width() < 1 || selected.height() < 1)
    return false;
  Dim margin = std::min(SCREENSHOT_MARGIN_MAX,
      std::max(SCREENSHOT_MARGIN_MIN, std::max(selected.width(), selected.height())/2));
  Rect region = Rect(selected).pad(margin).rectIntersect(srcPage->rect());
  Dim scale = screenshotScale(region);
  bool hasBackground = false;
  if(srcPage->ruleNode) {
    for(SvgNode* child : srcPage->ruleNode->children())
      hasBackground = hasBackground || child->type() == SvgNode::IMAGE;
  }
  out->pagenum = pagenum;
  out->page = srcPage;
  out->region = region;
  out->scale = scale;
  out->hasBackground = hasBackground;
  // the selection in pixels of the capture: where the crop starts
  out->initialCrop = Rect::ltrb((selected.left - region.left)*scale, (selected.top - region.top)*scale,
      (selected.right - region.left)*scale, (selected.bottom - region.top)*scale);
  return true;
}

void ScribbleArea::captureScreenshot()
{
  ScreenshotCapture capture;
  if(!prepareScreenshot(&capture))
    return;
#if SUMI_QT_HOST
  SumiHost::openScreenshotCrop(this, capture);  // the QML dialog; it ends in finishScreenshot when accepted
#else
  Page* srcPage = capture.page;
  Rect region = capture.region;
  Dim scale = capture.scale;
  ImageCropDialog dialog([srcPage, region, scale](int layers){
    return renderPageRegion(srcPage, region, scale, layers);
  }, capture.hasBackground, capture.initialCrop);
  if(Application::execDialog(&dialog) != Dialog::ACCEPTED)
    return;
  finishScreenshot(capture, dialog.sourceImage(), dialog.cropShape(), dialog.choice);
#endif
}

void ScribbleArea::finishScreenshot(const ScreenshotCapture& capture, const Image& source, const CropShape& shape,
    int choice)
{
  const Rect& region = capture.region;
  Dim scale = capture.scale;
  if(choice == ImageCropDialog::CHOICE_SHARE) {
    // another app has no paper to put it on, so it takes its own along (a copy stays transparent, for any page).
    //  Before the crop: what a rounded or polygon shape cuts away stays cut away
    Rect sharedCrop;
    Image shot = cropToShape(onPaper(source, capture.page->props.color), shape, &sharedCrop);
    if(shot.width <= 0 || shot.height <= 0)
      return;
    app->shareImage(shot, "Screenshot");  // the PNG only; nothing is added to the document
    return;
  }
  Rect crop;
  Image shot = cropToShape(source, shape, &crop);
  if(shot.width <= 0 || shot.height <= 0)
    return;
  // at its real size: the crop in page units, where it was on the source page
  Rect bbox = Rect::ltwh(region.left + crop.left/scale, region.top + crop.top/scale,
      crop.width()/scale, crop.height()/scale);
  SvgImage* shotNode = new SvgImage(std::move(shot), bbox);
  // the whole capture goes along, so Edit image can widen the crop later
  setImageOriginal(shotNode, source, shape);
  if(choice == ImageCropDialog::CHOICE_COPY) {
    Clipboard* clip = new Clipboard;
    clip->addStroke(new Element(shotNode));
    app->setClipboard(clip, capture.page, 0);
    app->refreshUI(scribbleDoc, UIState::ClipboardChange);  // enables Paste, which may have had nothing to paste
    return;
  }
  // Add to page: dropped at the middle of the view, selected, so it can be dragged where it belongs
  clearSelection();
  doCancelAction();
  Clipboard clip;
  Point center = screenToDim(screenRect.center());
  shotNode->setSize(Rect::centerwh(center, bbox.width(), bbox.height()));
  clip.addStroke(new Element(shotNode));
  doPasteAt(&clip, center, PasteFlags(PasteOrigPos | PasteMoveClipboard | PasteUndoable));
  uiChanged(UIState::Paste);
  doRefresh();
}

Element* ScribbleArea::selectedImage() const
{
  if(!currSelection || currSelection->strokes.size() != 1)
    return NULL;
  Element* element = currSelection->strokes.front();
  if(element->node->type() != SvgNode::IMAGE)
    return NULL;
  // a linked image's pixels are not ours to rewrite (SvgWriter writes the link back, not the pixels)
  return static_cast<SvgImage*>(element->node)->m_linkStr.empty() ? element : NULL;
}

// Edit image (screenshot.md): the crop dialog on the image's original pixels - the ones kept by an earlier
//  edit, or else the image itself with any crop its handles made (srcRect) as the starting rectangle.  The
//  result replaces the image as one undo step, positioned so the original's pixels stay where they were on
//  the page: shrinking the crop leaves the rest in place, widening it brings back what was cut away.
bool ScribbleArea::prepareImageEdit(ImageEditRequest* out) const
{
  Element* target = selectedImage();
  if(!target)
    return false;
  SvgImage* imageNode = static_cast<SvgImage*>(target->node);
  Image original(0, 0);
  CropShape shape;
  Rect shownPx;  // the original's pixels the image's bounds show now
  std::string keptOrig;  // the original's attribute, reused as is rather than re-encoded
  if(getImageOriginal(imageNode, &original, &shape)) {
    shownPx = cropPixelBounds(roundedOutline(shape.corners(), shape.radius, 0.5), original.width, original.height);
    keptOrig = imageNode->getStringAttr(IMAGE_ORIG_ATTR, "");
  }
  else {
    original = imageNode->m_image.copy();
    Rect whole = Rect::wh(original.width, original.height);
    shape.rect = imageNode->srcRect.isValid() ? Rect(imageNode->srcRect).rectIntersect(whole) : whole;
    shownPx = shape.rect;
  }
  if(original.width <= 0 || original.height <= 0 || !shownPx.isValid() || shownPx.width() <= 0 || shownPx.height() <= 0)
    return false;
  out->target = target;
  out->original = std::move(original);
  out->shape = shape;
  out->shownPx = shownPx;
  out->keptOrig = keptOrig;
  return true;
}

void ScribbleArea::editSelectedImage()
{
  ImageEditRequest request;
  if(!prepareImageEdit(&request))
    return;
#if SUMI_QT_HOST
  // the QML dialog; its Apply re-checks the selection and calls applyImageEdit, as below
  SumiHost::openImageEditCrop(this, std::move(request));
#else
  Element* target = request.target;
  ImageCropDialog dialog(std::move(request.original), request.shape);
  if(Application::execDialog(&dialog) != Dialog::ACCEPTED || selectedImage() != target)
    return;
  applyImageEdit(dialog.sourceImage(), dialog.cropShape(), request.shownPx, request.keptOrig);
#endif
}

// Save Image: the selected image as it shows on the page.  Uncropped, its encoded bytes are written as they
//  are (a photo stays the JPEG it was inserted as); a crop made with its handles (srcRect) is cut out and
//  saved as a PNG, so the crop costs no further JPEG loss.
void ScribbleArea::saveSelectedImage()
{
  Element* target = selectedImage();
  if(!target)
    return;
  const SvgImage* imageNode = static_cast<const SvgImage*>(target->node);
  const Image& image = imageNode->m_image;
  Rect whole = Rect::wh(image.width, image.height);
  Rect shown = imageNode->srcRect.isValid() ? Rect(imageNode->srcRect).rectIntersect(whole) : whole;
  Image::EncodeBuff bytes;
  if(shown != whole)
    bytes = image.cropped(shown).encodePNG();
  else
    bytes = image.encData.empty() ? image.encodePNG() : image.encData;
  if(bytes.size() < 4)
    return;
  // the extension from the bytes themselves, since encData is whatever the image was loaded from
  bool isJpeg = bytes[0] == 0xFF && bytes[1] == 0xD8;
  std::string name = scribbleDoc && scribbleDoc->fileName()[0] ? FSPath(scribbleDoc->fileName()).baseName() : std::string("Image");
  app->saveImageFile(bytes, name + "-image", isJpeg ? "jpg" : "png");
}

// The selected image (selectedImage()) becomes `original` cut to `result`; `shownPx` is the part of the
//  original its bounds show now, which fixes where the new pixels go.  One undo step.
Element* ScribbleArea::applyImageEdit(const Image& original, const CropShape& result, const Rect& shownPx,
    const std::string& keptOrig)
{
  Element* target = selectedImage();
  if(!target || shownPx.width() <= 0 || shownPx.height() <= 0)
    return NULL;
  int pagenum = currSelPageNum;
  Page* targetPage = currSelection->page;
  SvgImage* imageNode = static_cast<SvgImage*>(target->node);
  Rect px;
  Image edited = cropToShape(original, result, &px);
  if(edited.width <= 0 || edited.height <= 0)
    return NULL;
  const Rect& bounds = imageNode->m_bounds;
  Dim sx = bounds.width()/shownPx.width(), sy = bounds.height()/shownPx.height();
  Rect newBounds = Rect::ltrb(bounds.left + (px.left - shownPx.left)*sx, bounds.top + (px.top - shownPx.top)*sy,
      bounds.left + (px.right - shownPx.left)*sx, bounds.top + (px.bottom - shownPx.top)*sy);

  clearSelection();
  doCancelAction();
  // a copy with the new pixels swapped in for the old, as one action: undo, redo and sync are the
  //  ordinary add and delete (as toggleTodoTag does), and the copy keeps the transform and the layer
  Element* replacement = target->cloneNode();
  SvgImage* newNode = static_cast<SvgImage*>(replacement->node);
  newNode->m_image = std::move(edited);
  newNode->srcRect = Rect();
  newNode->setSize(newBounds);
  setImageOriginal(newNode, original, result, keptOrig.empty() ? NULL : keptOrig.c_str());
  scribbleDoc->startAction(pagenum);
  targetPage->addStroke(replacement, target, target->layer());
  targetPage->removeStroke(target);
  scribbleDoc->endAction();
  scribbleDoc->dirtyPage(pagenum);
  if(pagenum == currPageNum)
    selectTapped(replacement);
  uiChanged(UIState::SetSelProps);
  doRefresh();
  return replacement;
}

// half the stroke width of a stroked path (page units), the widest for a group: how far its ink reaches
//  past the geometry bounds() may describe, so the free eraser's bbox cull cannot skip ink it touches
static Dim strokeHalfWidth(SvgNode* node)
{
  if(node->asContainerNode()) {
    Dim halfWidth = 0;
    for(SvgNode* child : node->asContainerNode()->children())
      halfWidth = std::max(halfWidth, strokeHalfWidth(child));
    return halfWidth*(node->hasTransform() ? node->getTransform().avgScale() : 1);
  }
  if(node->type() != SvgNode::PATH || node->getColorAttr("stroke", Color::NONE) == Color::NONE)
    return 0;
  return node->getFloatAttr("stroke-width", 1)*(node->hasTransform() ? node->getTransform().avgScale() : 1)/2;
}

void ScribbleArea::freeErase(Point prevpos, Point pos)
{
  // for now, let's fix the eraser size in screen space so that user can zoom to adjust how much is erased
  //  rather than selecting from different sized erasers
  Dim radius = ERASER_RADIUS/mZoom;
  bool touched = false;
  Rect erasebox = Rect::corners(prevpos, pos).pad(radius);
  auto strokes = currPage->children();
  for(auto ii = strokes.begin(); ii != strokes.end();) {
    Element* s = *ii++;
    // the free eraser is the one erase path that is not a Selection, so the lock check that covers
    //  the stroke and ruled erasers in Selection::doSelect does not reach it
    if(!currPage->isEditable(s))
      continue;
    // tape goes whole, as the stroke eraser takes it: cutting a hole in a strip of tape means nothing
    if(s->isTape()) {
      if(!s->isSelected(tempSelection) && erasebox.intersects(s->bbox())
          && (s->tapeHit(pos, radius) || s->tapeHit(prevpos, radius))) {
        tempSelection->addStroke(s);
        scribbleDoc->updateCurrStroke(s->bbox().pad(2));
      }
      continue;
    }
    if(!s->isSelected(tempSelection) && Rect(erasebox).pad(strokeHalfWidth(s->node)).intersects(s->bbox())) {
      if(s->isSelected(freeErasePieces)) {
        //Rect oldbbox = s->bbox();
        touched = s->freeErase(prevpos, pos, radius) || touched;
          //currPage->growDirtyRect(oldbbox.rectUnion(s->bbox()));
      }
      else {
        Element* s2 = s->cloneNode();
        if(s2->freeErase(prevpos, pos, radius)) {
          Element* nexts = ii != strokes.end() ? *ii : NULL;
          currPage->contentNode->addChild(s2->node, nexts ? nexts->node : NULL);
          ii = std::find(strokes.begin(), strokes.end(), nexts);
          freeErasePieces->addStroke(s2);
          // hide original stroke
          tempSelection->addStroke(s);
          //currPage->growDirtyRect(s->bbox());
          touched = true;
        }
        else
          s2->deleteNode();  //delete s2;
      }
    }
  }
  // Element::freeErase() does not set anything dirty
  if(touched)
    scribbleDoc->updateCurrStroke(erasebox.pad(1));
}

// ruled free eraser: the free eraser's capsule from prevpos to pos (freeErase() above, the same hit and the
//  same cut), clipped to the band of the lines [line0, line1] in the gesture's ruling - so only ink under the
//  eraser *and* in the pointer's line is removed (a descender of the line above reaching into it is left).
//  It used to erase the whole row between the x extremes the pointer had reached, so ink of the line the
//  pointer never came near (high in the row while the pointer ran low) was cut too.  Ink belonging to
//  another line (inkBelongsToLines(), the ruled stroke eraser's rule) is not cut at all.  Blank paper has
//  the BLANK_Y_RULING lines every ruled tool assumes.
void ScribbleArea::freeEraseRuled(Point prevpos, Point pos, int line0, int line1)
{
  Dim radius = ERASER_RADIUS/mZoom;
  if(line0 > line1)
    std::swap(line0, line1);
  // the band runs the frame's whole width (twice over, so it never ends inside the capsule) - only its
  //  top and bottom cut
  Rect extent = currPage->frameExtent(gestureFrame);
  Dim x0 = extent.left - extent.width() - radius, x1 = extent.right + extent.width() + radius;
  std::vector<Point> topBand = gestureFrame.bandPolygon(line0, x0, x1, Page::BLANK_Y_RULING);
  std::vector<Point> bottomBand = gestureFrame.bandPolygon(line1, x0, x1, Page::BLANK_Y_RULING);
  std::vector<Point> band = { topBand[0], topBand[1], bottomBand[2], bottomBand[3] };
  Rect bandBox;
  for(const Point& p : band)
    bandBox.rectUnion(p);
  Rect erasebox = Rect::corners(prevpos, pos).pad(radius);
  if(!erasebox.intersects(bandBox))
    return;
  const std::vector<Point>* clip = &band;
  bool touched = false;
  auto strokes = currPage->children();
  for(auto ii = strokes.begin(); ii != strokes.end();) {
    Element* s = *ii++;
    // the rect tests first: they are the cheapest of these and reject almost every element
    if(s->isSelected(tempSelection) || !s->bbox().intersects(bandBox)
        || !Rect(erasebox).pad(strokeHalfWidth(s->node)).intersects(s->bbox()))
      continue;
    if(!currPage->isEditable(s))
      continue;  // see freeErase()
    if(s->isTape()) {
      // whole, as in freeErase(), if the eraser is on it
      if(s->tapeHit(pos, radius) || s->tapeHit(prevpos, radius)) {
        tempSelection->addStroke(s);
        scribbleDoc->updateCurrStroke(s->bbox().pad(2));
      }
      continue;
    }
    // ink belongs to the ruling it sits on, as for RuledSelector::selectHit; pieces this gesture already
    //  cut are exempt, since cutting can move a piece's centre across a region's edge
    if(!s->isSelected(freeErasePieces) && (currPage->regionAt(s->com()) != gestureFrame.region
        || !inkBelongsToLines(gestureFrame, line0, line1, s)))
      continue;
    if(s->isSelected(freeErasePieces)) {
      touched = s->freeErase(prevpos, pos, radius, clip) || touched;
    }
    else {
      Element* s2 = s->cloneNode();
      if(s2->freeErase(prevpos, pos, radius, clip)) {
        Element* nexts = ii != strokes.end() ? *ii : NULL;
        currPage->contentNode->addChild(s2->node, nexts ? nexts->node : NULL);
        ii = std::find(strokes.begin(), strokes.end(), nexts);
        freeErasePieces->addStroke(s2);
        // hide original stroke
        tempSelection->addStroke(s);
        touched = true;
      }
      else
        s2->deleteNode();
    }
  }
  // Element::freeErase() does not set anything dirty
  if(touched)
    scribbleDoc->updateCurrStroke(erasebox.pad(1));
}

// dispatch fn for commands

void ScribbleArea::doCommand(int itemid)
{
  doCancelAction();
  switch(itemid) {
  case ID_SELRECENT: recentStrokeSelect();  break;
  case ID_DESELRECENT:  recentStrokeDeselect();  break;
  case ID_SELALL:  selectAll();  break;
  case ID_SELSIMILAR:  selectSimilar();  break;
  case ID_INVSEL:  invertSelection();  break;
  case ID_EXPANDDOWN:  expandDown();  break;
  case ID_EXPANDRIGHT:  expandRight();  break;
  case ID_ZOOMIN:  zoomIn();  break;
  case ID_ZOOMOUT:  zoomOut();  break;
  // Zoom all and zoom width (restored from r610) are not exposed in UI
  case ID_ZOOMALL:
    setZoom(std::min(getViewWidth()/currPage->width()/preScale, getViewHeight()/currPage->height()/preScale));
    setCenterPos(pageDimToDim(Point(currPage->width()/2/preScale, currPage->height()/2/preScale)));
    break;
  case ID_ZOOMWIDTH:
    setZoom(getViewWidth()/currPage->width()/preScale);
    setCornerPos(pageDimToDim(Point(0, 0)));
    break;
  case ID_RESETZOOM:  resetZoom();  break;
  case ID_PREVVIEW:  prevView();  break;
  case ID_NEXTVIEW:  nextView();  break;
  case ID_PREVPAGE:  prevPage();  break;
  case ID_NEXTPAGE:  nextPage(false);  break;
  case ID_NEXTPAGENEW:  nextPage(true);  break;
  case ID_PREVSCREEN:  doPan(0, screenRect.height());  break;  // doPan dx,dy are in screen, not dim units!
  case ID_NEXTSCREEN:  doPan(0, -screenRect.height());  break;
  case ID_SCROLLUP:  doPan(0, 20);  break;
  case ID_SCROLLDOWN:  doPan(0, -20);  break;
  case ID_STARTOFDOC:  jumpToPage(0);  break;
  case ID_ENDOFDOC:  jumpToPage(numPages());  break;
  case ID_LASTPAGE:  jumpToPage(numPages() - 1);  break;  // >=numPages() takes us to end of last page
  case ID_UNGROUP:  ungroupSelection();  break;
  case ID_SMARTSCALE:  toggleSmartScale();  break;
  default:  return;
  }
  uiChanged(UIState::Command);
  doRefresh();
}

void ScribbleArea::uiChanged(int reason)
{
  scribbleDoc->uiChanged(reason);
}

void ScribbleArea::doRefresh()
{
  scribbleDoc->doRefresh();
}

void ScribbleArea::updateUIState(UIState* state)
{
  if(!currPage) return;  // prevent crash ... saw on Android, not sure how
  // move,invert selection, select similar, delete, copy require an active selection
  state->activeSel = (currSelection != NULL);
  state->pageSel = scribbleDoc->numSelPages > 0;
  state->regionSel = regionSelector != NULL;
  // a region's selection holds a <g> (the region), which is not a group the user can ungroup
  state->selHasGroup = currSelection && !regionSelector && currSelection->containsGroup();
  state->pagemodified = (currPage->dirtyCount != 0);
  state->pageNum = currPageNum+1;
  state->totalPages = numPages();
  state->zoom = mZoom;
  state->currPageStrokes = currPage->strokeCount();
  state->pageHasMargin = currPage->props.marginLeft > 0 && currPage->props.yRuling > 0 && !currPage->props.staff;
  state->currSelStrokes = currSelection ? currSelection->count() : 0;
  state->prevView = scribbleDoc && scribbleDoc->jumpHistory.canBack();
  state->nextView = scribbleDoc && scribbleDoc->jumpHistory.canForward();
  state->pageWidth = currPage->width();
  state->pageHeight = currPage->height();

  if(currSelection)
    currSelection->recalcTimeRange();  // will only calculate if not set
  if(currSelection && currSelection->maxTimestamp > 0) {
    state->minTimestamp = currSelection->minTimestamp;
    state->maxTimestamp = currSelection->maxTimestamp;
  }
  else {
    currPage->recalcTimeRange();
    state->minTimestamp = currPage->minTimestamp;
    state->maxTimestamp = currPage->maxTimestamp;
  }
}

const ScribblePen* ScribbleArea::currPen() const
{
  return app->getPen();
}

// the text marker stores its width as a fraction of the page's line height (ScribblePen::
//  WIDTH_RELATIVE); everything downstream - stroke builders, shapes, the hover cursor - wants
//  document units, so this is the single place the multiplication happens.  Note the resolved width is
//  what lands in the document: strokes are always saved with an absolute stroke-width, so nothing in
//  the file format, the undo history or sync has to know about relative widths.
ScribblePen ScribbleArea::resolvedPen(Point at) const
{
  ScribblePen pen = *currPen();
  if(pen.hasFlag(ScribblePen::WIDTH_RELATIVE)) {
    if(!currPage)
      pen.width *= Page::BLANK_Y_RULING;
    else if(at.isNaN())
      pen.width *= currPage->yruling(true);
    else  // inside a ruling region, "a line" means the region's line
      pen.width *= currPage->rulingAt(at).lineHeightAt(at, Page::BLANK_Y_RULING);  // that line's own height
    // the dash pattern is sized in the width's unit (ScribblePen::dashFor), so it resolves with it
    pen.setDashStyle(currPen()->dashStyle());
  }
  // a tape pen with no color picked takes the document theme's (docs/agent/tape.md)
  if(pen.hasFlag(ScribblePen::TAPE) && !pen.color.isValid())
    pen.color = scribbleDoc->tapeThemeColor();
  return pen;
}

int ScribbleArea::selectionHit(Point pos, bool touch)
{
  if(!currSelection || !currSelection->selector)
    return 0;
  // the smart scale handle replaces the scale/rotate handles while it is on (smart-scale.md)
  if(currSelection->selector->smartScaleHandleHit(pos, touch))
    return MODEMOD_SMARTSCALE;
  // a shape's parameter handles replace the scale/rotate handles, so check them first
  shapeHandleIdx = currSelection->selector->shapeHandleHit(pos, touch);
  if(shapeHandleIdx >= 0)
    return MODEMOD_SHAPEHANDLE;
  // check for selection scale handle hit
  scaleOrigin = currSelection->selector->scaleHandleHit(pos, touch);
  if(!scaleOrigin.isNaN()) {
    // bottom right corner scales with fixed aspect ratio; others scale freely.  A region never gets here:
    //  its size handle is a shape handle (RegionSelector::resized).
    scaleLockRatio = scaleOrigin.x < pos.x && scaleOrigin.y < pos.y;
    // a page tag (pill + text) is never stretched: every handle keeps the aspect ratio (page-tags.md)
    if(currSelection->getFirstElement([](Element* s) { return s->isPageTag(); }))
      scaleLockRatio = true;
    // so is a lone image: every corner keeps its aspect ratio (the side handles stretch one way)
    if(rectSelectorSingleImage())
      scaleLockRatio = true;
    scaleAxis = SCALE_BOTH;
    prevXScale = 1;
    prevYScale = 1;
    return MODEMOD_SCALESEL;
  }

  // next check for rotate handle hit
  scaleOrigin = currSelection->selector->rotHandleHit(pos, touch);
  if(!scaleOrigin.isNaN())
    return MODEMOD_ROTATESEL;

  // side handle of an image: scale along one axis only.  scaleOrigin keeps NaN on the other axis for the
  //  hit test; the move code needs a real point, so fill it in from the selection's centre.
  scaleOrigin = currSelection->selector->sideHandleHit(pos, touch);
  if(!std::isnan(scaleOrigin.x) || !std::isnan(scaleOrigin.y)) {
    Point center = currSelection->selector->getBGBBox().center();
    scaleAxis = std::isnan(scaleOrigin.x) ? SCALE_Y_ONLY : SCALE_X_ONLY;
    if(std::isnan(scaleOrigin.x)) scaleOrigin.x = center.x;
    if(std::isnan(scaleOrigin.y)) scaleOrigin.y = center.y;
    scaleLockRatio = false;
    prevXScale = 1;
    prevYScale = 1;
    return MODEMOD_SCALESEL;
  }

  // hackish way to see if cursor is down within the (possibly complex) selection region
  SvgPath testStroke(Path2D().addLine(pos, pos), SvgNode::LINE);
  if(currSelection->selector->selectHit(new Element(&testStroke)))
    return MODEMOD_MOVESEL;

  return 0;
}

// For handling touch events, see the touch/fingerpaint example
// Ruled insert space, one tool (MODE_INSSPACEAUTO): the drag picks the axis.  Nothing moves until the pen
//  is INSSPACE_AXIS_START screen units from the press; the axis it is further along then engages.  The other
//  axis stays out (so pushing text right never also moves it down a line, and dragging lines down never
//  pushes them sideways) until the drag along it is past INSSPACE_MINOR_MIN screen units *and* past
//  INSSPACE_MINOR_RATIO of the drag along the first, about 27 degrees off it; then it engages too, for the
//  rest of the gesture (a deliberate diagonal does both).  Screen units, so the dead zone is the same for the
//  hand at any zoom.
static constexpr Dim INSSPACE_AXIS_START = 6;
static constexpr Dim INSSPACE_MINOR_MIN = 16;
static constexpr Dim INSSPACE_MINOR_RATIO = 0.5;

bool ScribbleArea::ruledInsSpaceEngage(Point pos)
{
  const Point pressLocal = insSpacePressFrame.toLocal(initialPos);
  const Point nowLocal = insSpacePressFrame.toLocal(pos);
  const Dim alongLine = std::abs(nowLocal.x - pressLocal.x)*mScale;
  const Dim acrossLines = std::abs(nowLocal.y - pressLocal.y)*mScale;
  if(!insSpaceDownEngaged && !insSpaceRightEngaged) {
    if(std::max(alongLine, acrossLines) < INSSPACE_AXIS_START)
      return false;
    if(acrossLines > alongLine) {
      // Down sets up as Insert Lines (press zones, its erase) - redone now that the drag says so
      insSpaceDownEngaged = true;
      insSpaceAxis = MODE_INSSPACEDOWN;
      clearTempSelection();
      ruledInsSpaceStart(initialPos);
      ruledInsSpaceSelect();
    }
    else {
      // the press already set up as Right: the press's own line and x
      insSpaceRightEngaged = true;
      insSpaceAxis = MODE_INSSPACERIGHT;
    }
  }
  if(!insSpaceRightEngaged && alongLine > std::max(INSSPACE_MINOR_MIN, INSSPACE_MINOR_RATIO*acrossLines))
    insSpaceRightEngaged = true;
  if(!insSpaceDownEngaged && acrossLines > std::max(INSSPACE_MINOR_MIN, INSSPACE_MINOR_RATIO*alongLine))
    insSpaceDownEngaged = true;
  return true;
}

void ScribbleArea::ruledInsSpaceStart(Point pos)
{
  // what ruled insert space moves: the line it starts on and the local x it starts at (MIN_DIM: that whole
  //  line); the press's own line and x for Right and the combined tool
  gestureFrame = insSpacePressFrame;
  const Dim marginLeft = gestureFrame.region ? MIN_DIM : currPage->marginLeft();
  prevLine = initialLine = gestureFrame.line(pos, Page::BLANK_Y_RULING);
  insSpaceSelLine = initialLine;
  insSpaceSelX = insSpaceColX = insSpaceAppliedX = gestureFrame.toLocal(pos).x;
  const bool skipLines = scribbleDoc->scribbleMode->insSpaceSkipLines;
  if(insSpaceAxis == MODE_INSSPACEDOWN) {
    // Insert Lines: within 1/8 line of a rule moves that rule's text (the whole line above it, or the line
    //  below when the one above is blank) and all under, otherwise the line splits at the pen - one rule,
    //  with Skip Lines or not (see insertLinesStart())
    const RulingFrame lineFrame = gestureFrame;
    const Dim yr = lineFrame.yrulingOr(Page::BLANK_Y_RULING);
    // ink on a line, as the gesture would select it (its own ruling, the pen's column)
    auto lineHasInk = [&](int line) {
      std::unique_ptr<Selection> probe(new Selection(currPage, Selection::STROKEDRAW_NONE));
      probe->selMode = Selection::SELMODE_PASSIVE;
      probe->ruling = lineFrame;
      RuledSelector* selector = new RuledSelector(probe.get(), selColMode);
      if(selColMode != RuledSelector::COL_NONE)
        selector->findStops(insSpaceColX, line - 1);
      selector->selectRuled(MIN_DIM, line, MAX_DIM, line);
      return probe->count() > 0;
    };
    InsertLinesStart start = insertLinesStart(lineFrame.toLocal(pos).y, yr, lineHasInk);
    if(skipLines)
      gestureFrame = skippedLineFrame(lineFrame, start.line);
    prevLine = initialLine = gestureFrame.line(pos, Page::BLANK_Y_RULING);
    insSpaceSelLine = skipLines ? 0 : start.line;
    if(start.wholeLine)
      insSpaceSelX = MIN_DIM;
  }
  // text written on every second line: insert space and reflow work in text lines (see skippedLineFrame)
  else if(skipLines) {
    gestureFrame = skippedLineFrame(gestureFrame, pos);
    prevLine = initialLine = insSpaceSelLine = gestureFrame.line(pos, Page::BLANK_Y_RULING);
  }
}

void ScribbleArea::ruledInsSpaceSelect()
{
  Page* selsource = currPage;
  const Dim marginLeft = insSpacePressFrame.region ? MIN_DIM : currPage->marginLeft();
  // Insert Lines moving whole lines keeps to the pen's side of a vertical line that crosses the rule it
  //  opens (ruled select's column stops, found from the pen and the line above the moved block, so a
  //  vertical line starting on the moved line itself moves with it).  Any other whole-line start moves
  //  whatever columns the line has, as a press in the margin does; a region has no margin to make
  //  findStops() stand down, so the selector is told directly
  const bool wholeLine = insSpaceSelX == MIN_DIM;
  const bool wholeLineCols = wholeLine && insSpaceAxis == MODE_INSSPACEDOWN && selColMode != RuledSelector::COL_NONE;
  const RuledSelector::ColMode colMode = wholeLine && !wholeLineCols ? RuledSelector::COL_NONE : selColMode;
  tempSelection = new Selection(selsource);
  tempSelection->ruling = gestureFrame;
  ruledSelector = new RuledSelector(tempSelection, colMode);
  if(wholeLineCols)
    ruledSelector->findStops(insSpaceColX, insSpaceSelLine - 1);
  ruledSelector->selectRuledAfter(insSpaceSelX, insSpaceSelLine);
  // if cursor down past left margin, we sort strokes, but we'll only
  //  enable inserting horz space if there are strokes on the first line
  int firstLine = tempSelection->sortRuled();
  if(insSpaceSelX > marginLeft && firstLine == insSpaceSelLine)
    insertSpaceX = true;
  else
    insertSpaceX = false;
  // Insert Lines dragged back up erases the ink the moved text lands on, from where that text starts
  //  rather than from the pen: pressed anywhere left of a line's rest that an earlier Insert Lines split
  //  off, the drag up rejoins it without eating the start of the line it rejoins (which ends left of the
  //  split, so short of the rest)
  insSpaceEraseX = insSpaceSelX;
  if(insSpaceAxis == MODE_INSSPACEDOWN && insSpaceSelX > marginLeft) {
    insSpaceEraseX = MAX_DIM;
    if(firstLine == insSpaceSelLine)
      insSpaceEraseX = std::max(insSpaceSelX, gestureFrame.localBBox(tempSelection->strokes.front()->bbox()).left);
  }
  // erase strokes convered by negative ruled insert space
  if(cfg->Bool("insSpaceErase")) {
    // second ruled selector for erasing strokes covered by negative insert space
    insSpaceEraseSelection = new Selection(selsource, Selection::STROKEDRAW_NONE);
    insSpaceEraseSelection->ruling = gestureFrame;
    insSpaceEraseSelector = new RuledSelector(insSpaceEraseSelection, colMode);
  }
}

// Centre on line: the local y a stroke `width` thick runs along in band `line`.  The pen width is page units
//  and so is the room it has, so on uneven lines it is worked out in the band's real height and mapped back
//  into line space, where the band is yRuling tall.
static Dim centerLineY(const RulingFrame& frame, int line, Dim width, Dim offset)
{
  const Dim top = frame.yForLine(line, Page::BLANK_Y_RULING);
  const Dim yr = frame.yrulingOr(Page::BLANK_Y_RULING);
  if(!frame.isUneven())
    return CenterOffset::centerY(top, yr, width, offset);
  const Dim height = frame.bandHeight(line, Page::BLANK_Y_RULING);
  return top + CenterOffset::centerY(0, height, width, offset)*yr/height;
}

void ScribbleArea::doPressEvent(const InputEvent& event)
{
  lastActivity = mSecSinceEpoch();
  // an area marked with nothing selected is only there for its popup; any press on the canvas moves on
  if(!currSelection)
    clearShotRegion();
  int modemod = event.modemod;
  Point rawpos = Point(event.points[0].x, event.points[0].y);
  Point gpos = screenToDim(rawpos);
  Point pos = dimToPageDim(gpos);
  // take focus
  //scribbleDoc->setActiveArea(this);
  // TODO: maybe refactor this, move logic into setCurrPos
  if((viewMode == VIEWMODE_VERT && (pos.y < -pageSpacing || pos.y > currPage->height() + pageSpacing))
      || (viewMode == VIEWMODE_HORZ && (pos.x < -pageSpacing || pos.x > currPage->width() + pageSpacing))) {
    int newpagenum = dimToPageNum(gpos);
    if(newpagenum != currPageNum) {
      setPageNum(newpagenum);
      pos = dimToPageDim(gpos);
    }
  }

  // tags waiting to be placed go where this press is, on the page it is on (the release puts them there)
  if(placingTags()) {
    placingPressed = true;
    currMode = MODE_NONE;
    movePendingTags(pos);
    prevPos = initialPos = pos;
    prevRawPos = rawpos;
    return;
  }

  // the expand button on a collapsed page's end, for the pen, the mouse and a finger that draws (one that pans
  //  taps it: doTouchButton()): shows the page whole, and the tool does nothing
  if(!(modemod & (MODEMOD_PENBTN | MODEMOD_ERASE | MODEMOD_EDGEMASK))) {
    const int expandPageNum = collapseButtonHit(gpos, event.source == INPUTSOURCE_TOUCH);
    if(expandPageNum >= 0) {
      currMode = MODE_NONE;
      expandPage(expandPageNum);
      prevPos = initialPos = dimToPageDim(screenToDim(rawpos));
      prevRawPos = rawpos;
      return;
    }
  }

  // a to-do tag's checkbox, like a region's "..." button, is tested before the tool gets the press - but
  //  not for the eraser, which should be able to start on one
  todoPressed = NULL;
  if(!(modemod & (MODEMOD_PENBTN | MODEMOD_ERASE | MODEMOD_EDGEMASK))) {
    int toolMode = scribbleDoc->getScribbleMode(modemod);
    bool erasing = toolMode == MODE_ERASE || toolMode == MODE_ERASESTROKE || toolMode == MODE_ERASERULED
        || toolMode == MODE_ERASEFREE || toolMode == MODE_ERASEFREERULED;
    if(!erasing && (todoPressed = todoBoxHit(pos, event.source == INPUTSOURCE_TOUCH))) {
      currMode = MODE_NONE;
      prevPos = initialPos = pos;
      prevRawPos = rawpos;
      return;
    }
  }

  // offset should be a property of RuledSelector, not Page, but this is easier for now
  if(currPage->yruling() == 0)
    currPage->yRuleOffset = fmod(pos.y - Page::BLANK_Y_RULING/2, Page::BLANK_Y_RULING);

  // A press on a selection's handle is never a pan-from-edge: a patch's size handle sits past its corner, so
  //  with a patch spanning the page it lies off the page and, on a phone or tablet, in the edge strip.
  //  Handles are hit-tested in page coordinates and do not care where the page ends, so test them first.
  bool selvisible = currSelection &&
      currSelPageNum == currPageNum && isVisible(pageDimToDim(currSelection->getBGBBox()));
  int selhit = selvisible ? selectionHit(pos, event.source == INPUTSOURCE_TOUCH) : 0;
  bool onHandle = selhit & (MODEMOD_SHAPEHANDLE | MODEMOD_SCALESEL | MODEMOD_ROTATESEL | MODEMOD_SMARTSCALE);
  switch(onHandle ? 0 : cfg->Int("panFromEdge")) {
  case 1: {
    Dim border = cfg->Float("panBorder") * preScale;
    // all edges are treated the same for now, so just set EDGEMASK
    if(rawpos.x < border || rawpos.x > getViewWidth() - border || rawpos.y > getViewHeight() - border)
      modemod |= MODEMOD_EDGEMASK;
    break;
  }
  case 2:
    // pointer down off page pans instead of draws
    if(pos.x < 0 || pos.x > currPage->width() || pos.y < 0 || pos.y > currPage->height())
      modemod |= MODEMOD_EDGEMASK;
  }
  // A live shape or bookmark element belongs to the gesture that created it and is held here rather than
  //  in the page, so it is painted every frame but is not part of the document.  If a new press arrives
  //  with one still held, that gesture was abandoned without going through release or cancel - the input
  //  layer restarts a gesture when the pen button changes mid-stroke, for one.  Dropping it here is the
  //  invariant that keeps an abandoned gesture from leaving a shape on screen that belongs to no page
  //  and so cannot be selected, erased or deleted.
  stopShapeSnap();
  snapActive = false;
  if(currStroke) {
    scribbleDoc->updateCurrStroke(currStroke->bbox());
    currStroke->deleteNode();
    currStroke = NULL;
  }
  gestureFrame = currPage->gestureFrame(pos);
  gridFrame = currPage->rulingAt(pos);
  if(!gridFrame.region)
    gridFrame.origin = Point(0, 0);  // the page's grid is anchored at its origin, never at yRuleOffset
  prevLine = gestureFrame.line(pos, Page::BLANK_Y_RULING);
  initialLine = prevLine;
  initialPageSize = currPage->rect();
  // position along the ruled lines, which for the page's own ruling is just pos.x
  Dim lx = gestureFrame.toLocal(pos).x;
  // a region has no margin, so nothing in it counts as "in the left margin"
  Dim marginLeft = gestureFrame.region ? MIN_DIM : currPage->marginLeft();

  // a region's "..." button is the one way to select the region; it sits over the region's ink, so it is
  //  tested before anything else, and only with no modifier (pen button, eraser end) that asks otherwise
  if(regionButtonsShown() && !(modemod & (MODEMOD_PENBTN | MODEMOD_ERASE | MODEMOD_EDGEMASK))) {
    if(Element* region = regionButtonHit(pos, event.source == INPUTSOURCE_TOUCH)) {
      if(selectedRegion() != region)
        selectRegion(region);
      currMode = MODE_NONE;
      prevPos = initialPos = pos;
      prevRawPos = rawpos;
      return;
    }
  }

  modemod |= selhit;
  // get the mode!
  currMode = scribbleDoc->getScribbleMode(modemod);
  // Draw Lines: the pen draws exactly what the Shapes Line tool does - live line from the press, 45 degree
  //  snap, an editable line shape left on release - in the pen's own color and width (createShapeElement()
  //  takes them from currPen()).  Switched here, before the selection is looked at, so a press outside the
  //  line just drawn (and left selected by shapeEditAfterDraw) draws through it like the shape tool.  Centre
  //  on line and Tape keep their own gestures.
  drawLinesGesture = false;
  if(currMode == MODE_STROKE) {
    const ScribblePen* pen = currPen();
    if(pen->hasFlag(ScribblePen::LINE_DRAWING) && !pen->hasFlag(ScribblePen::CENTER_ON_LINE)
        && !pen->hasFlag(ScribblePen::TAPE)) {
      currMode = MODE_DRAWSHAPE;
      drawLinesGesture = true;
    }
  }
  // Down and Right are ruled insert space held to one axis: everything about the gesture - selection, Skip
  //  Lines, region slop, erase, page growth - is ruled insert space's, only the drag is cut to one direction
  //  The one offered tool, MODE_INSSPACEAUTO, picks Down, Right or both from the drag (see doMoveEvent)
  insSpaceAxis = MODE_INSSPACERULED;
  insSpaceAutoAxes = insSpaceDownEngaged = insSpaceRightEngaged = false;
  if(currMode == MODE_INSSPACEDOWN || currMode == MODE_INSSPACERIGHT || currMode == MODE_INSSPACEAUTO) {
    insSpaceAxis = currMode;
    insSpaceAutoAxes = currMode == MODE_INSSPACEAUTO;
    currMode = MODE_INSSPACERULED;
  }
  // do pan-from-edge through ScribbleInput to avoid inappropriately reverting to sticky tool after panning
  if(currMode == MODE_PAN && modemod & MODEMOD_EDGEMASK) {
    currMode = MODE_NONE;
    scribbleInput->cancelAction();
    scribbleInput->forcePanMode(event);
  }
  // Ruled insert space and ruled select pressed just outside a region still act on it: with the top line
  //  on the region's edge, a press must otherwise land inside the edge yet not below that line.  The
  //  press keeps its real position, so it is on line -1 of the region - "this line and everything after"
  //  then takes the top line too, and the drag is measured in the same frame, so nothing jumps.
  if(!gestureFrame.region && (currMode == MODE_INSSPACERULED || currMode == MODE_SELECTRULED)) {
    RulingFrame nearFrame = currPage->gestureFrame(pos, REGION_PRESS_SLOP);
    if(nearFrame.region) {
      gestureFrame = nearFrame;
      prevLine = initialLine = gestureFrame.line(pos, Page::BLANK_Y_RULING);
      lx = gestureFrame.toLocal(pos).x;
      marginLeft = MIN_DIM;
    }
  }
  if(currMode == MODE_INSSPACERULED) {
    insSpacePressFrame = gestureFrame;
    ruledInsSpaceStart(pos);
  }
  if(currSelection) {
    // clear selection depending on mode
    switch(currMode) {
    case MODE_STROKE:
    case MODE_DRAWSHAPE:
      // ignore this stroke if it clears selection (optionally) - the shape tool too, or a shape left in
      //  edit mode after drawing (shapeEditAfterDraw) could only be left by drawing another one; unless
      //  shapeDrawThrough lets the shape tool draw straight through that press
      if(cfg->Bool("clearSelOnly") && !(currMode == MODE_DRAWSHAPE && cfg->Bool("shapeDrawThrough")))
        currMode = MODE_NONE;
    case MODE_SELECTRECT:
    case MODE_SELECTRULED:
    case MODE_SELECTLASSO:
    case MODE_SELECTPATH:
    case MODE_BOOKMARK:
    case MODE_ERASESTROKE:
    case MODE_ERASERULED:
    case MODE_ERASEFREE:
    case MODE_ERASEFREERULED:
    case MODE_INSSPACEVERT:
    case MODE_INSSPACEHORZ:
    case MODE_INSSPACERULED:
      clearSelection();
      break;
    case MODE_MOVESEL:
      currMode = currSelection->selector->drawHandles ? MODE_MOVESELFREE : MODE_MOVESELRULED;
      // ruled move steps in the ruling of the ink being moved, not of wherever it was grabbed
      if(currSelection->ruling.region)
        gridFrame = currSelection->ruling;
      else {
        gridFrame = currPage->pageFrame();
        gridFrame.origin = Point(0, 0);
      }
      break;
    default:
      break;
    }
  }
  else if(currMode != MODE_PAN && currMode != MODE_NONE && currMode != MODE_PAGESEL)
    scribbleDoc->clearSelection();
  // a collapsed page is shown whole as soon as it is written on, anchored on itself so the press stays
  //  where it is on the page (pos is in page coordinates)
  //  At once, without the animation: nothing should move next to the pen
  if(currMode != MODE_PAN && currMode != MODE_NONE && collapseActive())
    expandPage(currPageNum, false);
  Page* selsource = currPage;

  // process any recent strokes
  if(currMode != MODE_STROKE)
    groupStrokes();
  // a multi-point shape is abandoned by switching to any other tool
  if(shapeInProgress && currMode != MODE_DRAWSHAPE)
    finishShape();
  // second pass
  switch(currMode) {
  case MODE_PAN:
    panZoomStart(event);
    break;
  case MODE_STROKE:
  {
    ScribblePen resolved = resolvedPen(pos);  // the marker's relative width has to be in document units
    const ScribblePen* pen = &resolved;
    // the Tape tool is a draw tool, so its pen gets the width, color and centre-on-line machinery, but the
    //  gesture lays a strip (docs/agent/tape.md)
    if(pen->hasFlag(ScribblePen::TAPE)) {
      currMode = MODE_TAPE;
      tapeWidth = pen->width;
      tapeColor = pen->color;
      // centred on the ruled line the press lands in, as the marker is, so the strip covers that line
      tapeCentered = pen->hasFlag(ScribblePen::CENTER_ON_LINE);
      if(tapeCentered) {
        centerLineLocalY = centerLineY(gestureFrame, prevLine, pen->width, pen->centerOffset());
        pos = gestureFrame.toPage(Point(lx, centerLineLocalY));
      }
      tapeStart = pos;
      updateTapeInProgress(pos);
      break;
    }
    if(pen->hasFlag(ScribblePen::SNAP_TO_GRID))
      pos = gridFrame.snapToGrid(pos, Page::BLANK_Y_RULING);
    // the whole stroke runs along the middle of the ruled line the press lands in - in a tilted region,
    //  that line is tilted too, and so is the stroke
    if(pen->hasFlag(ScribblePen::CENTER_ON_LINE)) {
      centerLineLocalY = centerLineY(gestureFrame, prevLine, pen->width, pen->centerOffset());
      pos = gestureFrame.toPage(Point(lx, centerLineLocalY));
    }
    //Dim w = cfg->Bool("scalePenWithZoom") ? pen->width/mZoom : pen->width;
    // centre on line draws one segment from the press to the pen, along the line (x follows the pen)
    bool centerOnLine = pen->hasFlag(ScribblePen::CENTER_ON_LINE);
    StrokeBuilder* builder = StrokeBuilder::create(*pen);
    // install filters
    if(!centerOnLine && !pen->hasFlag(ScribblePen::SNAP_TO_GRID)) {
      // reasonable values are inputSimplify = 2 (0.1 pixel) and inputSmoothing = 5
      Dim simp = cfg->Int("inputSimplify")*0.05/mZoom;
      if(simp > 0)
        builder->addFilter(new SimplifyFilter(simp, pen->usesPressure() ? simp/pen->width : 1.0));
      // low pass preceeds simplify
      int smooth = cfg->Int("inputSmoothing");
      if(smooth > 0)
        builder->addFilter(new LowPassIIR(smooth*0.5/mZoom));   //SymmetricFIR(smooth));
      // added last so it runs first: it has to see the raw samples, and simplify - which retracts points
      //  it has already emitted - cannot be upstream of a filter that turns one point into several
      // inputCurveFit is the *strength* (how many times the relaxation is applied); the chord flatness
      //  tolerance is not a user knob - it only trades points for accuracy and has no visible effect
      int fit = cfg->Int("inputCurveFit");
      if(fit > 0)
        builder->addFilter(new CurveFitFilter(CURVEFIT_TOL/mZoom, fit));
    }
    if(!cfg->Bool("dropFirstPenPoint") || event.source != INPUTSOURCE_PEN) {
      if(centerOnLine) {
        // two points at fixed pressure: the second is replaced by every move
        // at fixed pressure, but with the pen's tilt, which a tilted chisel's nib follows
        const InputPoint& sample = event.points[0];
        builder->addInputPoint(StrokePoint(pos.x, pos.y, 1, sample.tiltX, sample.tiltY, event.t));
        builder->addInputPoint(StrokePoint(pos.x, pos.y, 1, sample.tiltX, sample.tiltY, event.t));
      }
      else {
        StrokePoint sample(pos.x, pos.y,
            event.points[0].pressure, event.points[0].tiltX, event.points[0].tiltY, event.t);
        builder->addInputPoint(sample);
      }
    }
    scribbleDoc->strokeBuilder = builder;
    if(currPen()->hasFlag(ScribblePen::EPHEMERAL))
      reviveEphemeral();
    scribbleDoc->updateCurrStroke(builder->getDirty());  // necessary for single point stroke to show up
    startShapeSnap(pos);
    break;
  }
  case MODE_DRAWSHAPE:
  {
    if(scribbleDoc->scribbleMode->drawRegion && !drawLinesGesture) {
      // the region tool is a drag, like the box: the region is live (painted each frame) until release
      finishShape();
      Dim yr = currPage->yruling() > 0 ? currPage->yruling() : Page::BLANK_Y_RULING;
      RulingRegionParams params = RulingRegionParams::fromRect(Rect::corners(pos, pos), currPage->xruling(),
          yr, currPage->props.dotRadius, currPage->props.staff);
      if(scribbleDoc->scribbleMode->drawAxes) {
        // a coordinate system: the page's line height as the grid cell, squared, no dots or staves
        params.axes = true;
        params.staff = false;
        params.xRuling = yr;
        params.sanitize();
      }
      regionInProgress = Element::createRulingRegion(params, currPage->props.color, currPage->regionRuleColor());
      break;
    }
    int shapeid = drawLinesGesture ? int(SHAPE_LINE) : scribbleDoc->scribbleMode->shapeId;
    const ShapeDef* def = shapeDef(shapeid);
    if(!def)
      break;
    if(shapeInProgress && shapeInProgress->shapeParams().id != shapeid)
      finishShape();  // changing shape while a polyline is open commits the polyline
    pos = snapShapePoint(pos);
    if(def->gesture == SHAPEGESTURE_MULTIPOINT) {
      if(shapeInProgress) {
        ShapeParams params = shapeInProgress->shapeParams();
        // generous hit radius, scaled with zoom so it works the same at any magnification
        Dim hitr = PATHSELECT_RADIUS/mZoom;
        if((pos - params.points.back()).dist() < hitr) {
          finishShape(true);  // tap the last placed point to finish
          break;
        }
        if(params.points.size() > 2 && (pos - params.points.front()).dist() < hitr) {
          params.flags |= SHAPEFLAG_CLOSED;  // tap the first point to close the shape and finish
          shapeInProgress->setShapeParams(params);
          finishShape(true);
          break;
        }
        scribbleDoc->updateCurrStroke(shapeInProgress->bbox());
        params.points.push_back(pos);
        params.points.back() = snapShapeAngleAt(params, int(params.points.size()) - 1, pos);
        shapeInProgress->setShapeParams(params);
        scribbleDoc->updateCurrStroke(shapeInProgress->bbox());
      }
      else {
        shapeInProgress = createShapeElement(newShapeParams(shapeid, pos));
        scribbleDoc->updateCurrStroke(shapeInProgress->bbox());
      }
      break;
    }
    ShapeParams params = newShapeParams(shapeid, pos);
    // the arrowhead toggles live on the shape options row, which the pen does not show
    if(drawLinesGesture) {
      params.flags &= ~(SHAPEFLAG_HEADSTART | SHAPEFLAG_HEADEND);
      // a chisel pen's line is drawn with its nib, at the stylus' tilt on the press with Tilt the chisel
      Point tiltAxis;
      bool hasTiltAxis = FilledStrokeBuilder::tiltNibAxis(event.points[0].tiltX, event.points[0].tiltY, &tiltAxis);
      applyPenNib(params, hasTiltAxis ? &tiltAxis : NULL);
    }
    currStroke = createShapeElement(params);
    break;
  }
  case MODE_SHAPEHANDLE:
    // remember the descriptor so the whole drag collapses into a single undo item
    if(regionSelector) {
      regionHandleStart = regionSelector->region->regionParams();
      regionHandleStartPos = pos;
      regionHandleStartHandle = regionSelector->originHandlePos();
    }
    else if(shapeSelector && shapeSelector->shapeElement())
      shapeHandleStart = shapeSelector->shapeElement()->shapeParams();
    break;
  case MODE_BOOKMARK:
  {
    const Dim BKMK_W = 16;
    const Dim BKMK_H = 30;
    const Point BOOKMARK_POINTS[] = {{0,0}, {BKMK_W,0}, {BKMK_W,BKMK_H}, {BKMK_W/2,(5*BKMK_H)/6}, {0,BKMK_H}, {0,0}};
    Path2D bkmk;
    for(const Point& p : BOOKMARK_POINTS)
      bkmk.addPoint(p);

    currStroke = new Element(new SvgPath(bkmk));
    currStroke->node->addClass("bookmark");
    setSvgFillColor(currStroke->node, app->bookmarkColor);
    //currStroke->setCom(currStroke->bbox().center());
    // note no background for this selection
    currSelection = new Selection(currPage);
    currSelection->addStroke(currStroke);
    Rect bbox = currStroke->bbox();
    bookmarkSnapX = cfg->Bool("snapBookmarks") ? currPage->marginLeft() - 1.5*bbox.width() : 0;
    if(currPage->xruling() > 0)
      pos.x = currPage->xruling() * int(pos.x/currPage->xruling());
    else if(bookmarkSnapX > 0 && pos.x > bookmarkSnapX)
      pos.x -= std::min(pos.x - bookmarkSnapX, bbox.width());
    if(currPage->yruling() > 0)
      pos.y = currPage->yruling() * int(pos.y/currPage->yruling());
    // note the adjustment of dy to move to center vertically in ruleline
    // I'm not sure there is anyway to avoid bookmark not being centered in x if bookmark snap enabled
    currSelection->translate(pos.x, pos.y + (currPage->yruling() - bbox.height())/2);
    break;
  }
  case MODE_ERASESTROKE:
    tempSelection = new Selection(selsource, Selection::STROKEDRAW_NONE);
    tempSelection->selMode = Selection::SELMODE_UNION;
    pathSelector = new PathSelector(tempSelection);
    pathSelector->selectPath(pos, ERASER_RADIUS/mZoom);
    break;
  case MODE_ERASERULED:
    tempSelection = new Selection(selsource, Selection::STROKEDRAW_NONE);
    tempSelection->selMode = Selection::SELMODE_UNION;
    tempSelection->ruling = gestureFrame;
    ruledSelector = new RuledSelector(tempSelection, selColMode);
    if(cfg->Bool("greedyRuledErase"))
      ruledSelector->selMode = RuledSelector::SEL_OVERLAP;
    // what is under the eraser, by path select's hit test, if it belongs to the pointer's line: a tap
    //  erases what it is on (pen-and-tools.md, "The ruled stroke eraser")
    ruledSelector->sweepTo(pos, ERASER_RADIUS/mZoom, prevLine, prevLine);
    eraseCurrLine = prevLine;
    eraseXmax = lx;
    eraseXmin = lx;
    break;
  case MODE_ERASEFREE:
    // use tempSelection to track strokes touched by free eraser
    tempSelection = new Selection(selsource, Selection::STROKEDRAW_NONE);
    tempSelection->selMode = Selection::SELMODE_UNION;
    freeErasePieces = new Selection(selsource, Selection::STROKEDRAW_NORMAL);
    freeErase(pos, pos);
    break;
  case MODE_ERASEFREERULED:
    // use tempSelection to track strokes touched by free eraser
    tempSelection = new Selection(selsource, Selection::STROKEDRAW_NONE);
    tempSelection->selMode = Selection::SELMODE_UNION;
    freeErasePieces = new Selection(selsource, Selection::STROKEDRAW_NORMAL);
    freeEraseRuled(pos, pos, prevLine, prevLine);
    break;
  case MODE_SELECTRECT:
    currSelection = new Selection(currPage);  // cfg->Bool("liveSelect") ? Selection::SELMODE_NONE
    rectSelector = new RectSelector(currSelection, mZoom, false);  // no handles while selecting
    if(scribbleDoc->scribbleMode->selectTouching)
      rectSelector->rectSelMode = RectSelector::RECTSEL_ANY;
    break;
  case MODE_SELECTRULED:
    currSelection = new Selection(currPage);
    currSelection->ruling = gestureFrame;
    ruledSelector = new RuledSelector(currSelection, selColMode);
    if(scribbleDoc->scribbleMode->selectTouching)
      ruledSelector->selMode = RuledSelector::SEL_OVERLAP;
    break;
  case MODE_SELECTLASSO:
    currSelection = new Selection(currPage);
    lassoSelector = new LassoSelector(currSelection, 0.5/mZoom);
    lassoSelector->touching = scribbleDoc->scribbleMode->selectTouching;
    lassoSelector->simple = cfg->Bool("simpleLasso");
    lassoSelector->addPoint(pos.x, pos.y);
    break;
  case MODE_SELECTPATH:
    currSelection = new Selection(currPage);
    currSelection->selMode = Selection::SELMODE_UNION;
    pathSelector = new PathSelector(currSelection);
    pathSelector->selectPath(pos, PATHSELECT_RADIUS/mZoom);
    break;
  case MODE_SCALESEL:
  case MODE_SCALESELW:
  case MODE_ROTATESEL:
  case MODE_ROTATESELW:
  case MODE_MOVESELFREE:
  case MODE_MOVESELRULED:
    // protect against crash if UI allows move sel mode when it shouldn't
    if(!currSelection)
      currMode = MODE_NONE;
    // a region carries whatever ink is inside it *now*
    else if(regionSelector)
      refreshRegionSelection();
    // nothing to do until mouse actually moves
    break;
  case MODE_SMARTSCALE:
    if(!canSmartScale())
      currMode = MODE_NONE;
    else
      smartScaleStart();
    break;
  case MODE_INSSPACEVERT:
    tempSelection = new Selection(selsource);
    rectSelector = new RectSelector(tempSelection);
    rectSelector->selectRect(MIN_DIM, pos.y, MAX_DIM, MAX_DIM);
    addRegionsToInsertSpace(tempSelection, [&](const Rect& r) { return r.top >= pos.y; });
    break;
  case MODE_INSSPACEHORZ:
    tempSelection = new Selection(selsource);
    rectSelector = new RectSelector(tempSelection);
    rectSelector->selectRect(pos.x, MIN_DIM, MAX_DIM, MAX_DIM);
    addRegionsToInsertSpace(tempSelection, [&](const Rect& r) { return r.left >= pos.x; });
    break;
  case MODE_INSSPACERULED:
    ruledInsSpaceSelect();
  default:
    break;
  }
  prevPos = pos;
  initialPos = pos;
  prevRawPos = rawpos;

  if(currMode != MODE_STROKE && widget)
    widget->startTimer(timerPeriod);  // for autoscroll
}

void ScribbleArea::doMoveEvent(const InputEvent& event)
{
  if(placingPressed || todoPressed)
    return;  // doMotionEvent moves the tags; a press on a to-do box waits for its release
  Point rawpos = Point(event.points[0].x, event.points[0].y);
  Point pos = dimToPageDim(screenToDim(rawpos));
  // tablet will happily send many points with same position
  if(pos.x == prevPos.x && pos.y == prevPos.y)
    return;

  Dim dx = pos.x - prevPos.x;
  Dim dy = pos.y - prevPos.y;
  // ruled modes work in the ruling the gesture started in (see gestureFrame)
  int line = gestureFrame.line(pos, Page::BLANK_Y_RULING);
  Dim lx = gestureFrame.toLocal(pos).x;
  Dim ldx = lx - gestureFrame.toLocal(prevPos).x;
  // ruled insert space held to its axes: an axis not engaged leaves the line (Right only) or the x along it
  //  (Down only) where the press was.  The one offered tool engages them from the drag, with a dead zone
  //  (ruledInsSpaceEngage(), which can restart the gesture as Insert Lines, so the frame is read after it)
  if(currMode == MODE_INSSPACERULED) {
    bool moveDown = insSpaceAxis != MODE_INSSPACERIGHT;
    bool moveRight = insSpaceAxis != MODE_INSSPACEDOWN;
    if(insSpaceAutoAxes) {
      if(!ruledInsSpaceEngage(pos))
        return;  // in the dead zone: nothing moves yet (prevPos stays the press, which nothing here needs)
      moveDown = insSpaceDownEngaged;
      moveRight = insSpaceRightEngaged;
      line = gestureFrame.line(pos, Page::BLANK_Y_RULING);
      lx = gestureFrame.toLocal(pos).x;
    }
    if(!moveDown)
      line = initialLine;
    if(!moveRight)
      lx = gestureFrame.toLocal(initialPos).x;
    // incremental from the last applied x, so an axis engaging late takes the whole drag along it at once
    ldx = lx - insSpaceAppliedX;
    insSpaceAppliedX = lx;
  }
  const Dim marginLeft = gestureFrame.region ? MIN_DIM : currPage->marginLeft();
  switch(currMode) {
  case MODE_PAN:
    panZoomMove(event, event.points.size(), event.points.size());
    break;
  case MODE_TAPE:
    if(tapeCentered)
      pos = gestureFrame.toPage(Point(lx, centerLineLocalY));
    updateTapeInProgress(pos);
    break;
  case MODE_STROKE:
    if(snapActive) {
      scaleSnapShape(pos);
      break;
    }
    if(currPen()->hasFlag(ScribblePen::SNAP_TO_GRID)) {
      Point snappos = gridFrame.snapToGrid(pos, Page::BLANK_Y_RULING);
      // second check provides some hysteresis
      if(approxEq(snappos, prevPos, 1E-9) || 3*pos.dist(snappos) > pos.dist(prevPos))
        return;
      pos = snappos;
    }
    if(currPen()->hasFlag(ScribblePen::CENTER_ON_LINE))
      pos = gestureFrame.toPage(Point(lx, centerLineLocalY));
    // A stroke begun in a region stays in it, as against a ruler.  Ink belongs to the ruling its centre
    //  is on and the ruled tools only reach ink inside that ruling's outline, so a stroke running past
    //  the edge could be reached by neither the region's ruled tools nor the page's.
    if(gestureFrame.region)
      pos = static_cast<const Element*>(gestureFrame.region)->regionParams().clampInside(pos);
    if(currPen()->hasFlag(ScribblePen::CENTER_ON_LINE)) {
      // one segment from the press to the pen: the end point is replaced on every move
      const InputPoint& sample = event.points[0];
      scribbleDoc->strokeBuilder->removePoints(1);
      if(scribbleDoc->strokeBuilder->getPath()->empty())
        scribbleDoc->strokeBuilder->addInputPoint(StrokePoint(pos.x, pos.y, 1, sample.tiltX, sample.tiltY, event.t));
      scribbleDoc->strokeBuilder->addInputPoint(StrokePoint(pos.x, pos.y, 1, sample.tiltX, sample.tiltY, event.t));
    }
    else
      scribbleDoc->strokeBuilder->addInputPoint(StrokePoint(pos.x, pos.y,
          event.points[0].pressure, event.points[0].tiltX, event.points[0].tiltY, event.t));
    // current stroke is drawn directly to screen; note that in reqRepaint(),
    //  currPage->getDirty() will return invalid rect since currStroke is not added
    //  to page until cursor release.
    scribbleDoc->updateCurrStroke(scribbleDoc->strokeBuilder->getDirty());
    trackShapeSnap(pos);
    break;
  case MODE_ERASESTROKE:
    pathSelector->selectPath(pos, ERASER_RADIUS/mZoom);
    break;
  case MODE_ERASERULED:
    if(lx < marginLeft) {
      // behave like select ruled if cursor in left margin - allows for very fast erasing: the whole lines
      //  from where the pointer left the text to here, plus what the capsule touches on the way
      ruledSelector->setSweep(pos, ERASER_RADIUS/mZoom, prevLine, line);
      ruledSelector->selectRuled(eraseXmin, eraseCurrLine, lx, line);
      break;
    }
    if(eraseCurrLine == line) {
      eraseXmax = std::max(eraseXmax, lx);
      eraseXmin = std::min(eraseXmin, lx);
    }
    else {
      eraseCurrLine = line;
      eraseXmax = lx;
      eraseXmin = lx;
    }
    // in the text only the capsule hits: a ruled range over [eraseXmin, eraseXmax] would also take ink of
    //  this line the pointer never came near (above or below it within the row), which is what made the
    //  eraser "erase before it gets there".  The line it belongs to is the filter, not the hit test
    ruledSelector->sweepTo(pos, ERASER_RADIUS/mZoom, prevLine, line);
    break;
  case MODE_ERASEFREE:
    freeErase(prevPos, pos);
    break;
  case MODE_ERASEFREERULED:
    freeEraseRuled(prevPos, pos, prevLine, line);
    break;
  case MODE_SELECTRECT:
    // selection can either grow or shrink - dirty rect of union of before and after!
    rectSelector->selectRect(initialPos.x, initialPos.y, pos.x, pos.y);
    break;
  case MODE_SELECTRULED:
    // force redraw of selection BG
    ruledSelector->selectRuled(gestureFrame.toLocal(initialPos).x, initialLine, lx, line);
    break;
  case MODE_SELECTLASSO:
    // limit number of points in lasso and number of calls to doSelect
    // we can't use rawpos here because that doesn't work with autoscroll
    if(pos.dist(prevPos) < MIN_LASSO_POINT_DIST/mScale)
      return;
    lassoSelector->addPoint(pos.x, pos.y);
    break;
  case MODE_SELECTPATH:
    pathSelector->selectPath(pos, PATHSELECT_RADIUS/mZoom);
    break;
  case MODE_SCALESEL:
  case MODE_SCALESELW:
  {
    Dim xscale = (pos.x - scaleOrigin.x)/(initialPos.x - scaleOrigin.x);
    Dim yscale = (pos.y - scaleOrigin.y)/(initialPos.y - scaleOrigin.y);
    if(regionSelector) {
      // one positive factor, from the drag projected on the handle's diagonal: a region's ruling can
      //  neither stretch one way nor be mirrored
      Point d0 = initialPos - scaleOrigin;
      xscale = yscale = std::max(Dim(0.01), dot(pos - scaleOrigin, d0)/std::max(dot(d0, d0), Dim(1E-9)));
    }
    else if(scaleAxis == SCALE_X_ONLY)
      yscale = 1;
    else if(scaleAxis == SCALE_Y_ONLY)
      xscale = 1;
    else if(scaleLockRatio) {
      Dim scale = std::max(Dim(0.01), std::min(std::abs(xscale), std::abs(yscale)));
      xscale = SGN(xscale)*scale;
      yscale = SGN(yscale)*scale;
    }
    // prevent divide by zero (and excessive shrinkage in a single action)
    if(ABS(xscale) < 0.01) xscale = SGN(xscale)*0.01;
    if(ABS(yscale) < 0.01) yscale = SGN(yscale)*0.01;
    // last arg: scale stroke widths too?
    currSelection->scale(xscale/prevXScale, yscale/prevYScale, scaleOrigin, currMode == MODE_SCALESELW);
    prevXScale = xscale;
    prevYScale = yscale;
    break;
  }
  case MODE_ROTATESEL:
    currSelection->rotate(calcAngle(prevPos, scaleOrigin, pos), scaleOrigin);
    break;
  case MODE_SMARTSCALE:
    smartScaleMove(pos);
    break;
  case MODE_ROTATESELW:
  {
    // alternate (pen button) mode: rotate in 15 deg increments
    Dim prevangle = (M_PI/12)*int(calcAngle(initialPos, scaleOrigin, prevPos)/(M_PI/12));
    Dim angle = (M_PI/12)*int(calcAngle(initialPos, scaleOrigin, pos)/(M_PI/12));
    if(angle != prevangle)
      currSelection->rotate(angle - prevangle, scaleOrigin);
    break;
  }
  case MODE_DRAWSHAPE:
  {
    if(regionInProgress) {
      scribbleDoc->updateCurrStroke(regionInProgress->bbox());
      RulingRegionParams params = regionInProgress->regionParams();
      Rect r = Rect::corners(initialPos, pos);
      params.corners = { Point(r.left, r.top), Point(r.right, r.top), Point(r.right, r.bottom), Point(r.left, r.bottom) };
      // lines are phased from the top edge, so the first line sits one pitch below it; a coordinate
      //  system's (0, 0) starts in the middle, so all four quadrants show
      params.origin = params.axes ? r.center() : Point(r.left, r.top);
      regionInProgress->setRegionParams(params);
      scribbleDoc->updateCurrStroke(regionInProgress->bbox());
      break;
    }
    Element* shape = currStroke ? currStroke : shapeInProgress;
    if(!shape || shape->shapeParams().points.size() < 2)
      break;
    scribbleDoc->updateCurrStroke(shape->bbox());
    ShapeParams params = shape->shapeParams();
    params.points.back() = snapShapePoint(pos);
    if(event.modemod & MODEMOD_PENBTN)
      applyShapeConstraint(params);
    else
      params.points.back() = snapShapeAngleAt(params, int(params.points.size()) - 1, params.points.back());
    shape->setShapeParams(params);
    scribbleDoc->updateCurrStroke(shape->bbox());
    break;
  }
  case MODE_SHAPEHANDLE:
  {
    if(regionSelector) {
      // a corner reshapes the outline only, the size handle stretches it, and the origin handle slides
      //  the lines.  None of them moves ink.
      Element* region = regionSelector->region;
      RulingRegionParams params = regionHandleStart;
      if(shapeHandleIdx == regionSelector->moveGripIndex()) {
        // relocate the origin handle only: no parameter changes, so no undo item either
        regionHandleStart = RulingRegionParams();
        dirtyScreen(currSelection->getBGBBox());
        // the grip sits up-right of the handle: keep that gap by moving the handle to follow the pointer
        regionSelector->setHandlePos(regionHandleStartHandle + (pos - regionHandleStartPos));
        currSelection->invalidateBBox();
        currSelection->xchgBGDirty(true);
        dirtyScreen(currSelection->getBGBBox());
        break;
      }
      if(shapeHandleIdx >= 0 && shapeHandleIdx < int(params.corners.size()))
        params.corners[shapeHandleIdx] = snapCornerToRect(params.frame(), params.corners, shapeHandleIdx, pos,
            REGION_CORNER_SNAP_SCREEN/mScale);
      else if(shapeHandleIdx == int(params.corners.size()))
      {
        // The dot is the lines' anchor: it stops at the outline and the lines stop with it.  So the lines
        //  move by how far the *clamped* dot moved, not the pointer - at a corner nothing moves past either
        //  edge, on an edge only the slide along it counts.  (Moving them by the raw pointer delta let the
        //  lines run on while the dot sat clipped, so the dot no longer marked where the lines were.)
        Point dot = regionHandleStart.clampInside(regionHandleStartHandle + (pos - regionHandleStartPos));
        params.origin = params.origin + (dot - regionHandleStartHandle);
        // the handle rides along with the lines it is dragging.  A default handle would otherwise be
        //  re-derived on the first line and appear to snap to the ruling.
        if(!params.axes)
          regionSelector->setHandlePos(dot);
      }
      else if(shapeHandleIdx == regionSelector->resizeHandleIndex()
          || shapeHandleIdx == regionSelector->resizeHandleTopLeftIndex())
        params = regionSelector->resized(regionHandleStart, shapeHandleIdx, regionHandleStartPos, pos);
      else
        break;
      dirtyScreen(currSelection->getBGBBox());
      region->setRegionParams(params);
      currSelection->invalidateBBox();
      currSelection->xchgBGDirty(true);
      scribbleDoc->updateCurrStroke(currSelection->getBGBBox());
      break;
    }
    Element* shape = shapeSelector ? shapeSelector->shapeElement() : NULL;
    if(!shape || shapeHandleIdx < 0 || shapeHandleIdx >= int(shapeSelector->handles().size()))
      break;
    dirtyScreen(currSelection->getBGBBox());
    ShapeParams params = shape->shapeParams();
    const ShapeHandle& handle = shapeSelector->handles()[shapeHandleIdx];
    Point local = shapeSelector->toLocal(snapShapePoint(pos));
    if(handle.type == ShapeHandle::POINT) {
      // the points are node-local, so a scaled shape needs the screen distance in its own units
      Dim localPerPage = shapeSelector->toLocal(pos + Point(1, 0)).dist(shapeSelector->toLocal(pos));
      local = snapShapeAngleAt(params, handle.index, local, localPerPage > 0 ? localPerPage : 1);
    }
    dragShapeHandle(params, handle, local);
    shape->setShapeParams(params);
    currSelection->invalidateBBox();
    shapeSelector->updateHandles();
    currSelection->xchgBGDirty(true);
    scribbleDoc->updateCurrStroke(currSelection->getBGBBox());
    break;
  }
  case MODE_BOOKMARK:
    if(currPage->xruling() == 0 && bookmarkSnapX > 0 && pos.x > bookmarkSnapX) {
      pos.x -= std::min(pos.x - bookmarkSnapX, currStroke->bbox().width());
      dx = pos.x - prevPos.x;
    }
    scribbleDoc->updateCurrStroke(currStroke->bbox());
    if(currPage->xruling() > 0)
      dx = currPage->xruling() * (int(pos.x/currPage->xruling()) - int(prevPos.x/currPage->xruling()));
    if(currPage->yruling() > 0)
      dy = currPage->yruling() * (int(pos.y/currPage->yruling()) - int(prevPos.y/currPage->yruling()));
    currSelection->translate(dx, dy);
    scribbleDoc->updateCurrStroke(currStroke->bbox());
    break;  // note that we don't draw new bookmark on overlay (crashes anyway due to lack of selector)
  case MODE_MOVESELRULED:
  case MODE_MOVESELFREE:
    // we had a comment saying setOffset didn't work as well as translate, but we've arrogantly ignored it to
    //  fix a minor issue with dragging selections between pages
    dx = pos.x - initialPos.x;
    dy = pos.y - initialPos.y;
    // if pos is outside page, draw selection on overlay - we don't use overlay to draw selection inside
    //  page to preserve z-order (relative to unselected strokes)
    if(!currPage->rect().contains(pos) || !screenRect.contains(rawpos)) {
      endSelFloat();  // on the overlay instead (the strokes are hidden)
      currSelection->setOffset(dx, dy);
      // if we encounter further issues here, consider using a copy of selection (cloning strokes) for overlay
      currSelection->setDrawType(Selection::STROKEDRAW_NONE);
      app->overlayWidget->drawSelection(currSelection, screenToGlobal(rawpos), -pos, mScale);
      break;
    }
    if(currSelection->drawType() == Selection::STROKEDRAW_NONE) {
      // a region's ink is not shown as selected - it is being carried, not picked
      currSelection->setDrawType(regionSelector ? Selection::STROKEDRAW_NORMAL : Selection::STROKEDRAW_SEL);
      app->overlayWidget->drawSelection(NULL);
    }
    if(currMode == MODE_MOVESELRULED) {
      // quantized in the ruling the drag started in; for the page's own that is exactly the old
      //  int(pos/ruling) arithmetic, and in a tilted region the steps run along its lines
      const RulingFrame& f = gridFrame;
      Point l = f.toLocal(pos), l0 = f.toLocal(initialPos);
      Point step(f.xRuling > 0 ? f.xRuling * (int(l.x/f.xRuling) - int(l0.x/f.xRuling)) : l.x - l0.x,
          f.yRuling > 0 ? f.yRuling * (int(l.y/f.yRuling) - int(l0.y/f.yRuling)) : l.y - l0.y);
      // (uneven lines: the move a whole-line step makes at the press point; the selection moves rigidly)
      Point d = f.pageDelta(initialPos, step);
      dx = d.x;
      dy = d.y;
    }
    if(!selFloat && (dx != 0 || dy != 0) && wantSelFloat())
      startSelFloat();
    currSelection->setOffset(dx, dy);
    break;
  case MODE_INSSPACEVERT:
  {
    tempSelection->translate(0, dy);
    Dim ystep = currPage->yruling() > 0 ? currPage->yruling() : GROW_STEP;
    Dim h = tempSelection->count() > 0 ?
        std::max(quantize(tempSelection->getBBox().bottom + 2*ystep, ystep), initialPageSize.height()) :
        quantize(initialPageSize.height() + (pos.y - initialPos.y), ystep/2);
    setPageDims(-1, h, true);
    break;
  }
  case MODE_INSSPACEHORZ:
  {
    tempSelection->translate(dx, 0);
    Dim xstep = currPage->xruling() > 0 ? currPage->xruling() : GROW_STEP;
    Dim w = tempSelection->count() > 0 ?
        std::max(quantize(tempSelection->getBBox().right + 2*xstep, xstep), initialPageSize.width()) :
        quantize(initialPageSize.width() + (pos.x - initialPos.x), xstep/2);
    setPageDims(w, -1, true);
    break;
  }
  case MODE_INSSPACERULED:
  {
    Dim dy0 = tempSelection->count() > 0 ? tempSelection->strokes.back()->pendingTransform().yoffset() : 0;
    if(insertSpaceX && cfg->Bool("reflow"))
      tempSelection->reflowStrokes(lx - gestureFrame.toLocal(initialPos).x, line - initialLine, reflowWordSep);
    else
      tempSelection->insertSpace(insertSpaceX ? ldx : 0, line - prevLine);
    // resizing page - a region's lines say nothing about the page's height, so only the page's own
    //  ruling grows the page by lines
    if(gestureFrame.region) {}
    else if(tempSelection->count() > 0) {
      // this could be greater due to reflow
      Dim maxdy = tempSelection->strokes.back()->pendingTransform().yoffset();
      if(dy0 != maxdy) {
        setPageDims(initialPageSize.width(), initialPageSize.height(), true);
        growPage(tempSelection->getBBox(), 0, std::max(Dim(0), maxdy), true, true);
      }
    }
    else
      setPageDims(-1, initialPageSize.height() + gestureFrame.yrulingOr(Page::BLANK_Y_RULING) * (line - initialLine), true);
    // erase for negative insert space
    //  (a drag that started as Insert Lines and then engaged Right as well moves along the line too, so it
    //  erases as the combined tool does)
    if(insSpaceEraseSelection && insSpaceAxis == MODE_INSSPACEDOWN && !(insSpaceRightEngaged && insertSpaceX)) {
      // Insert Lines moves what it selected (from insSpaceSelX on insSpaceSelLine) by whole lines; the ink
      //  it lands on runs from insSpaceEraseX on its new first line to where it started
      int target = insSpaceSelLine + (line - initialLine);
      if(target < insSpaceSelLine) {
        // columns found from the pen, as always; for whole lines the same stops the move found
        if(insSpaceSelX == MIN_DIM)
          insSpaceEraseSelector->findStops(insSpaceColX, insSpaceSelLine - 1);
        else
          insSpaceEraseSelector->findStops(insSpaceSelX, target);
        insSpaceEraseSelector->selectRuled(insSpaceEraseX, target, insSpaceSelX, insSpaceSelLine);
      }
      else
        insSpaceEraseSelection->clear();
    }
    else if(insSpaceEraseSelection) {
      Dim lx0 = gestureFrame.toLocal(initialPos).x;
      if(line < initialLine || (line == initialLine && lx < lx0))
        insSpaceEraseSelector->selectRuled(lx, line, lx0, initialLine);
      else
        insSpaceEraseSelection->clear();
    }
  }
  default:
    break;
  }
  prevPos = pos;
  prevRawPos = rawpos;
  // note that we don't actually need prevLine since it is just getLine(prevPos.y)
  prevLine = line;
}

void ScribbleArea::doReleaseEvent(const InputEvent& event)
{
  lastActivity = mSecSinceEpoch();
  if(placingPressed) {
    placePendingTags(event.source == INPUTSOURCE_PEN);
    uiChanged(UIState::ReleaseEvent);  // undo and save buttons, as at the end of every other release
    return;
  }
  if(todoPressed) {
    // only if the release is still on the box it pressed - a hit test, so a tag deleted meanwhile (sync)
    //  is never touched through a stale pointer
    Point pos = dimToPageDim(screenToDim(Point(event.points[0].x, event.points[0].y)));
    Element* tag = todoBoxHit(pos, event.source == INPUTSOURCE_TOUCH);
    if(tag == todoPressed)
      toggleTodoTag(tag);
    todoPressed = NULL;
    uiChanged(UIState::ReleaseEvent);
    return;
  }
  // A press that does not drag flips a strip of tape between solid and see-through: with the Tape tool
  //  itself, or with a finger that draws (one that pans gets here through doClickAction).  The tap's dot or
  //  stub of tape is dropped first.  Done before startAction(), since toggleTape() is its own action.
  if(currMode == MODE_TAPE || (currMode == MODE_STROKE && event.source == INPUTSOURCE_TOUCH)) {
    Point pos = dimToPageDim(screenToDim(Point(event.points[0].x, event.points[0].y)));
    Dim stub = currMode == MODE_TAPE ? tapeStart.dist(prevPos) : 0;
    bool tap = (event.modemod & MODEMOD_CLICK)
        || (currMode == MODE_TAPE && stub < std::max(tapeWidth/4, Dim(8)/mZoom));
    Element* hit = tap ? tapeHit(pos, event.source == INPUTSOURCE_TOUCH) : NULL;
    if(hit || (tap && currMode == MODE_TAPE)) {
      doCancelAction(false);
      if(hit)
        toggleTape(hit);
      scribbleDoc->scribbleDone();
      uiChanged(UIState::ReleaseEvent);
      return;
    }
  }
  // MODE_PAGESEL is unique in that it involves also clicking on pages
  if(event.modemod & MODEMOD_DBLCLICK && dimToPageNum(screenToDim(prevRawPos)) == numPages()
      && currMode != MODE_PAGESEL && currMode != MODE_DRAWSHAPE) {
    doCancelAction();
    Point oldpos = screenToDim(Point(0, 0));  // save before newPage() jumps position
    scribbleDoc->newPage();
    Point pagetop = pageDimToDim(Point(0,0));  // top-left of new page
    // net effect to scroll up so new page takes 2/3 of screen
    if(viewMode == VIEWMODE_VERT)
      setCornerPos(Point(oldpos.x, pagetop.y - getViewHeight()/mScale/3));
    return;
  }

  // restore original page size (MODE_INSERTSPACE)
  setPageDims(initialPageSize.width(), initialPageSize.height(), true);
  // no changes are made to persistent data structures until release event
  auto currModeType = ScribbleMode::getModeType(currMode);
  // move sel has several cases that require special handling for undo, e.g. drag to different page
  bool undoable = ScribbleMode::isUndoable(currMode) && currModeType != MODE_MOVESEL;
  if(undoable)
    scribbleDoc->startAction(currPageNum);

  // what the selection gesture covered, kept for Screenshot once the selectors are gone
  Path2D gestureRegion;
  switch(currMode) {
  case MODE_PAN:
    panZoomFinish(event);
    break;
  case MODE_PAGESEL:
    if(event.modemod & MODEMOD_CLICK) {
      int pagenum = dimToPageNum(screenToDim(prevRawPos));
      Page* p = page(pagenum);
      if(p && p->rect().contains(prevPos)) {
        // select page range; MODE_ERASE used to detect Shift key pressed
        bool isRange = (event.modemod & MODEMOD_PENBTN) || (event.modemod >> 24) == MODE_ERASE;
        scribbleDoc->selectPages(isRange ? -pagenum-1 : pagenum);  //, prevRawPos + Point(4,4));
      }
      if(scribbleDoc->numSelPages > 0 && cfg->Bool("popupToolbar"))
        app->showSelToolbar(screenToGlobal(prevRawPos + Point(4,4)));  // shift slightly from tap point
    }
    break;
  case MODE_DRAWSHAPE:
    if(regionInProgress) {
      Element* region = regionInProgress;
      regionInProgress = NULL;
      scribbleDoc->updateCurrStroke(region->bbox());
      Rect r = region->regionParams().bounds();
      // a tap, or a sliver no line fits in, is not a region
      Dim yr = region->regionParams().yRuling;
      if(!r.isValid() || r.width() < 2*RegionSelector::HANDLE_SIZE/mZoom || r.height() < std::max(yr, Dim(8)/mZoom)
          || !currPage->rect().intersects(r)) {
        region->deleteNode();
        break;
      }
      currPage->addStroke(region);
      // a region is edited right after it is drawn: its lines usually need lining up with the page's
      selectRegion(region);
      // the region tool is single use - a second region is rare, and the next press is almost always
      //  writing in the one just made
      scribbleDoc->scribbleMode->drawRegion = false;
      scribbleDoc->scribbleMode->drawAxes = false;
      // back to the pen, not left on whichever shape the Shapes tool last held
      app->setMode(MODE_STROKE);
      break;
    }
    // the multi-point gesture deliberately survives the release; only drag gestures commit here
    if(currStroke) {
      scribbleDoc->updateCurrStroke(currStroke->bbox());
      Rect bbox = currStroke->bbox();
      // discard a shape that is degenerate or entirely off the page
      if(!bbox.isValid() || !currPage->rect().intersects(bbox)
          || (bbox.width() < 1 && bbox.height() < 1)) {
        currStroke->deleteNode();
        currStroke = NULL;
        break;
      }
      if(!currPage->rect().contains(bbox))
        dirtyScreen(bbox);
      if(cfg->Bool("growWithPen"))
        growPage(bbox);
      // Page::addStroke() creates the StrokeAddedItem itself (spec 7.11)
      // a Draw Lines highlighter goes under the layer's ink like its freehand strokes (DRAW_UNDER)
      Element* under = drawLinesGesture && currPen()->hasFlag(ScribblePen::DRAW_UNDER) ?
          currPage->layerFirstElement(scribbleDoc->document->layers.currentId) : NULL;
      if(under)
        currPage->addStroke(currStroke, under);
      else
        currPage->addStroke(currStroke);
      // shapes are deliberately kept out of recentStrokes: groupStrokes() would rewrite their
      //  centre of mass as if they were handwriting (spec 7.6)
      groupStrokes();
      Element* drawn = currStroke;
      currStroke = NULL;
      // only the Shapes tool's own line is edited right after drawing; a Draw Lines pen just draws
      if(!drawLinesGesture)
        editShapeAfterDraw(drawn);
    }
    break;
  case MODE_TAPE:
    if(currStroke) {
      Element* laid = currStroke;
      currStroke = NULL;
      scribbleDoc->updateCurrStroke(laid->bbox());
      if(!currPage->rect().intersects(laid->bbox())) {
        laid->deleteNode();
        break;
      }
      // Page::addStroke() stamps the current layer and records the StrokeAddedItem; tape stays out of
      //  recentStrokes, which would regroup it as handwriting
      currPage->addStroke(laid);
    }
    break;
  case MODE_SHAPEHANDLE:
  {
    if(regionSelector) {
      if(regionHandleStart.isValid()) {
        scribbleDoc->history->addItem(new RegionChangedItem(regionSelector->region, currPage, regionHandleStart));
        // resized by a handle: it may now be bigger or smaller than an image of its layer
        currPage->restackRegionsFor(regionSelector->region);
      }
      regionHandleStart = RulingRegionParams();
      shapeHandleIdx = -1;
      break;
    }
    Element* shape = shapeSelector ? shapeSelector->shapeElement() : NULL;
    // one undo item for the whole drag: we mutated live, and record the starting descriptor here
    if(shape && shapeHandleStart.isValid())
      scribbleDoc->history->addItem(new ShapeChangedItem(shape, currPage, shapeHandleStart));
    shapeHandleStart = ShapeParams();
    shapeHandleIdx = -1;
    break;
  }
  case MODE_BOOKMARK:
    // previously, we fell through to MODE_STROKE, but now bookmarks are handled separately
    scribbleDoc->updateCurrStroke(currStroke->bbox());
    if(currStroke->bbox().overlaps(currPage->rect())) {
      // set id for bookmark (otherwise, bookmark page will be dirtied when link to bookmark is created)
      currStroke->setNodeId(("b-" + randomStr(10)).c_str());
      // just commit translation directly instead of using Selection::commitTransform() so that we don't
      //  unnecessarily create undo item
      currStroke->commitTransform();
      currPage->addStroke(currStroke);
      delete currSelection;
    }
    else {
      // bookmark dropped off page
      currSelection->strokes.clear();
      delete currSelection;
      currStroke->deleteNode();
    }
    app->overlayWidget->drawSelection(NULL);
    currStroke = NULL;
    currSelection = NULL;
    // we're going to set bookmark id only when it's actually linked to
    break;
  case MODE_STROKE:
  {
    // a scratch-out needs no hold: it erases as the pen lifts.  The scribble is committed as ink below and
    //  the erase - of the scribble too - follows as its own undo step, so undoing the erase after a false
    //  detection gives the writing back with the scribble over it
    Selection scratchedOut(currPage, Selection::STROKEDRAW_NONE);
    bool scratchOutDetected = false;
    if(!snapActive && snapSamples.size() > 2 && cfg->Bool("liftScratchOut") && cfg->Int("liftScratchOutLevel") > 0)
      scratchOutDetected = scratchOutOnLift(scratchedOut);
    stopShapeSnap();
    if(snapActive) {
      commitSnapShape();
      break;
    }
    strokeCounter++;
    currStroke = scribbleDoc->strokeBuilder->finish();
    // The centre of mass is what says which line a stroke is on, and its heuristic leans on "up" (first
    //  point, bbox top).  On a tilted region's lines up is the region's up, so measure it there - in page
    //  axes a stroke along a tilted line comes out half a line high.
    if(gestureFrame.isRotated() && currStroke->isPathElement())
      currStroke->setCom(StrokeBuilder::calcCom(currStroke->node, static_cast<SvgPath*>(currStroke->node)->path(),
          gestureFrame.localTransform(), gestureFrame.pageTransform()));
    // pen-up simplification (strokesimplify.h), after the centre of mass so line assignment is measured on
    //  the stroke as drawn.  Only ever here, on a finished new stroke - never live, never on loaded documents
    if(!currPen()->hasFlag(ScribblePen::EPHEMERAL))
      scribbleDoc->strokeBuilder->simplifyFinished(currStroke, strokeSimplifyPreset(cfg->Int("strokeSimplify")));
    scribbleDoc->updateCurrStroke(scribbleDoc->strokeBuilder->getDirty());
    delete scribbleDoc->strokeBuilder;  // we now own the stroke
    scribbleDoc->strokeBuilder = NULL;
    // discard stroke if entirely off page
    if(currPen()->hasFlag(ScribblePen::EPHEMERAL)) {
      Element* faded = currStroke;
      currStroke = NULL;
      fadeEphemeral(faded);
      break;
    }
    if(!currPage->rect().intersects(currStroke->bbox())) {
      // no more growing page w/ off-page strokes - interferes w/ ghost page
      scribbleDoc->updateCurrStroke(currStroke->bbox());  //dirtyScreen(currStroke->bbox());
      currStroke->deleteNode();
      currStroke = NULL;
      break;
    }
    // if stroke is partially off-page, we need to dirty its bbox since strokes on page are clipped to page
    if(!currPage->rect().contains(currStroke->bbox()))
      dirtyScreen(currStroke->bbox());
    if(cfg->Bool("growWithPen"))
      growPage(currStroke->bbox());  // grow page if needed

    // if page is clean, clear page dirty after adding normal stroke so we don't redraw it unnecessarily
    // addChild clears m_renderedBounds, so restore since these are needed if stroke is immediately changed
    Rect r = currStroke->node->m_renderedBounds;
    // DRAW_UNDER means under the other ink on this layer, not under the whole page: going under a
    //  lower layer would put the stroke outside its own layer's run and break the stacking
    // (only looked up for a draw-under pen: it walks the whole page)
    Element* under = currPen()->hasFlag(ScribblePen::DRAW_UNDER) ?
        currPage->layerFirstElement(scribbleDoc->document->layers.currentId) : NULL;
    if(under)
      currPage->addStroke(currStroke, under);
    // we expect page to usually be clean, so this call is cheap.  The stroke was painted onto the canvas as
    //  it was drawn, over everything, so a page with tape must be repainted for the tape to cover it again
    //  (docs/agent/tape.md)
    else if(currPage->getDirty().isValid() || currPage->hasTape())
      currPage->addStroke(currStroke);
    else {
      currPage->addStroke(currStroke);
      currPage->clearDirty();
    }
    currStroke->node->m_renderedBounds = r;
    if(scratchOutDetected) {
      // The erase step takes the scribble away with what it was drawn over, so nothing of it is left on
      //  the page; undoing the erase brings both back.  The scribble is not handwriting to group, and the
      //  open group may hold strokes about to be erased, so end the group now while they are all alive.
      groupStrokes(NULL);
      scratchedOut.addStroke(currStroke);
      currStroke = NULL;
      scribbleDoc->endAction();
      scribbleDoc->startAction(currPageNum);  // closed by the end of this release
      scratchedOut.deleteStrokes();
      break;
    }
    // if this is the first stroke created since last call to groupStrokes(), record it
    groupStrokes(currStroke);
    currStroke = NULL;
    break;
  }
  case MODE_ERASEFREE:
  case MODE_ERASEFREERULED:
  {
    auto strokes = currPage->children();
    for(auto ii = strokes.begin(); ii != strokes.end();) {
      Element* s = *ii++;
      if(s->isSelected(freeErasePieces)) {
        Element* nexts = ii != strokes.end() ? *ii : NULL;
        s->setSelected(NULL);
        if(s->isPathElement() || s->isMultiStroke()) {
          currPage->contentNode->removeChild(s->node);
          // the pieces of an erased stroke belong to the layer that stroke was on, which need not be
          //  the current one - without the explicit layer, free-erasing on a two-layer page would
          //  quietly migrate what it cut into whichever layer the pen happens to be on
          for(Element* ss : s->getEraseSubPaths())
            currPage->addStroke(ss, nexts, s->layer());
          freeErasePieces->removeStroke(s);
          s->deleteNode();
          ii = std::find(strokes.begin(), strokes.end(), nexts);
          continue;
        }
        else
          scribbleDoc->history->addItem(new StrokeAddedItem(s, currPage, nexts));
      }
    }
    delete freeErasePieces;
    freeErasePieces = NULL;
    // fall through to delete tempSelection
  }
  case MODE_ERASESTROKE:
  case MODE_ERASERULED:
    tempSelection->deleteStrokes();
    break;
  case MODE_SELECTRECT:
    gestureRegion.addRect(rectSelector->rect());
    rectSelector->drawHandles = true;
    useShapeSelector();
    break;
  case MODE_SELECTRULED:
    // lasso and ruled selectors don't support any interaction, so always convert to rect sel for now
    if(currSelection->count() > 0) {
      // replace ruled selector with rect selector
      delete ruledSelector;
      ruledSelector = NULL;
      rectSelector = new RectSelector(currSelection, mZoom, false);  // ruled sel starts in move ruled mode
      useShapeSelector();
    }
    break;
  case MODE_SELECTLASSO:
    if(lassoSelector->simple)
      lassoSelector->finish();  // the selection is only computed now
    gestureRegion = lassoSelector->path();
    if(currSelection->count() > 0) {
      // replace lasso selector with rect selector
      delete lassoSelector;
      lassoSelector = NULL;
      rectSelector = new RectSelector(currSelection, mZoom, true);
      useShapeSelector();
    }
    break;
  case MODE_SELECTPATH:
    if(currSelection->count() > 0) {
      delete pathSelector;
      pathSelector = NULL;
      rectSelector = new RectSelector(currSelection, mZoom, true);
      useShapeSelector();
    }
    break;
  case MODE_MOVESELFREE:
  case MODE_MOVESELRULED:
  {
    // NOTE: move sel modes must handle undo (startAction, endAction) explicitly!
    endSelFloat();  // drawn normally again from here
    // remove from overlay
    currSelection->setDrawType(regionSelector ? Selection::STROKEDRAW_NORMAL : Selection::STROKEDRAW_SEL);
    app->overlayWidget->drawSelection(NULL);
    // A region is part of its page: a tap does not toggle ruled move, and a drop outside the window or on
    //  another page is not a move at all (the cut-and-paste those do would lose the region's identity).
    if(regionSelector && ((event.modemod & MODEMOD_FASTCLICK) || !screenRect.contains(prevRawPos)
        || dimToPageNum(screenToDim(prevRawPos)) != currPageNum)) {
      currSelection->setOffset(0, 0);
      currSelection->xchgBGDirty(true);
      break;
    }
    // use fast click thresholds to minimize interference with small intentional movements
    if(event.modemod & MODEMOD_FASTCLICK) {
      // tap selection to toggle move free/ruled
      currSelection->selector->drawHandles = !currSelection->selector->drawHandles;
      scribbleDoc->scribbleMode->moveSelMode =
          currSelection->selector->drawHandles ? MODE_MOVESELFREE : MODE_MOVESELRULED;
      // cancel any translation
      currSelection->setOffset(0, 0);
      // force redraw of selection BG
      currSelection->xchgBGDirty(true);
      // redisplay tools
      if(cfg->Bool("popupToolbar")) {
        Rect r = currSelection->getBGBBox();
        app->showSelToolbar(screenToGlobal(dimToScreen(pageDimToDim(Point(r.right, r.bottom)))));
      }
      break;
    }

    // handle drop outside of widget
    if(!screenRect.contains(prevRawPos)) {
      currSelection->setOffset(0, 0);  // leave selected
      scribbleDoc->startAction(currPageNum | UndoHistory::MULTIPAGE);
      // if we pass offset to dropSelection, pos + offset is used by doPasteAt to determine page; instead,
      //  pos and offset should be passed separately to doPasteAt, and only pos used to determine page
      currSelection->setOffset(-initialPos);
      // hack to prevent selection from being cleared in case of same-doc drop
      Selection* sel = currSelection;
      currSelection = NULL;
      bool accepted = app->overlayWidget->dropSelection(sel, screenToGlobal(prevRawPos), Point(0,0));  //-initialPos);
      currSelection = sel;
      currSelection->setOffset(0, 0);
      if(accepted) {
        currSelection->deleteStrokes();
        clearSelection();
      }
      scribbleDoc->endAction();
      break;
    }

    Point pos = screenToDim(prevRawPos);
    int newpagenum = dimToPageNum(pos);
    Point pagepos = pos - getPageOrigin(newpagenum);  // getPageOrigin now works for ghost page
    Page* newpage = page(newpagenum);
    // dropped on ghost page - create the page ... after starting undo action!
    if(newpagenum == numPages() && scribbleDoc->ghostPage && scribbleDoc->ghostPage->rect().contains(pagepos)) {}
    else if(!newpage || !newpage->rect().contains(pagepos)) {
      // dropped outside page - do nothing
      currSelection->setOffset(0, 0);
      break;
    }
    if(newpagenum != currPageNum) {
      // handle drop outside of current page
      bool isMoveFree = currSelection->selector->drawHandles;  // preserve mode
      Point origin1 = pageDimToDim(currSelection->getBBox().origin());
      if(!newpage) {
        scribbleDoc->startAction(newpagenum | UndoHistory::MULTIPAGE);
        scribbleDoc->document->insertPage(scribbleDoc->generatePage(newpagenum), newpagenum);
        keepNewPageWhole(newpagenum);
        pageSizeChanged();
        uiChanged(UIState::InsertPage);
      }
      else
        scribbleDoc->startAction(currPageNum | UndoHistory::MULTIPAGE);
      Clipboard clipboard;
      currSelection->setOffset(0, 0);
      currSelection->toSorted(&clipboard);
      currSelection->deleteStrokes();
      clearSelection();
      setPageNum(newpagenum);
      currSelection = new Selection(currPage);
      rectSelector = new RectSelector(currSelection, mZoom, isMoveFree);
      clipboard.paste(currSelection, true);
      Point origin2 = pageDimToDim(currSelection->getBBox().origin());
      Point dr = origin1 - origin2;

      if(currMode == MODE_MOVESELRULED && currPage->xruling() > 0)
        dr.x = quantize(dr.x, currPage->xruling());
      if(currMode == MODE_MOVESELRULED && currPage->yruling() > 0)
        dr.y = quantize(dr.y, currPage->yruling());
      currSelection->stealthTransform(Transform2D::translating(dr));
    }
    else {
      scribbleDoc->startAction(currPageNum);
      currSelection->commitTransform();
    }
    growPage(currSelection->getBBox());
    scribbleDoc->endAction();
    break;
  }
  case MODE_SMARTSCALE:
    smartScaleFinish();  // one undo step: the action started above, ended below
    break;
  case MODE_SCALESEL:
  case MODE_SCALESELW:
  case MODE_ROTATESEL:
  case MODE_ROTATESELW:
    currSelection->commitTransform();
    // possible shrink of image on commit() can invalidate bbox
    currSelection->invalidateBBox();
    growPage(currSelection->getBBox());
    break;
  case MODE_INSSPACEVERT:
    // TODO: enforcing a minimum page size; maybe in Page::setProperties()
    // use insert space tool above empty space to change page size
    // This probably should happen in real time (i.e. in moveEvent!)
    if(tempSelection->count() > 0) {
      tempSelection->commitTransform();
      growPage(tempSelection->getBBox(), 0, std::max(Dim(0), prevPos.y - initialPos.y), false, true);
    }
    else
      setPageDims(-1, currPage->height() + (prevPos.y - initialPos.y));
    break;
  case MODE_INSSPACEHORZ:
    if(tempSelection->count() > 0) {
      tempSelection->commitTransform();
      growPage(tempSelection->getBBox(), std::max(Dim(0), prevPos.x - initialPos.x), 0, false, true);
    }
    else
      setPageDims(currPage->width() + (prevPos.x - initialPos.x), -1);
    break;
  case MODE_INSSPACERULED:
    // use insert space tool above empty space to change page size
    if(tempSelection->count() > 0) {
      // this could be greater due to reflow
      Dim maxdy = tempSelection->strokes.back()->pendingTransform().yoffset();
      tempSelection->commitTransform();
      growPage(tempSelection->getBBox(), 0, std::max(Dim(0), maxdy), false, true);
    }
    else if(!gestureFrame.region)  // a region's lines say nothing about the page's height
      setPageDims(-1, currPage->height() + gestureFrame.yrulingOr(Page::BLANK_Y_RULING) * (prevLine - initialLine));
    if(insSpaceEraseSelection)
      insSpaceEraseSelection->deleteStrokes();
  default:
    break;
  }
  // a gesture that caught nothing still marks an area, which Screenshot can capture
  bool regionOnly = currSelection && currSelection->count() == 0 && currModeType == MODE_SELECT
      && gestureRegion.getBBox().isValid() && gestureRegion.getBBox().width() > 0
      && gestureRegion.getBBox().height() > 0;
  int gesturePage = currSelPageNum;
  auto keepRegion = [&](){
    shotRegion = gestureRegion;
    shotRegionPage = gesturePage;
    dirtyShotRegion();
  };
  // set before the popup opens, which offers Screenshot only when there is a region
  if(currSelection && currSelection->count() > 0 && currModeType == MODE_SELECT && !gestureRegion.empty())
    keepRegion();
  if(currSelection) {
    if(currSelection->count() == 0) {
      clearSelection();  // for select or erase within selection
      if(regionOnly) {
        keepRegion();
        if(cfg->Bool("popupToolbar"))
          app->showSelToolbar(screenToGlobal(prevRawPos));
      }
    }
    else {
      currSelection->shrink();
      Rect b = dimToScreen(pageDimToDim(currSelection->getBGBBox()));
      if(currModeType == MODE_SELECT) {
        if(cfg->Bool("popupToolbar")) {
          // prevent overlap w/ selection; might need to revisit to handle being shifted to stay on-screen
          Dim y = b.right + 2 > prevRawPos.x && b.bottom + 2 > prevRawPos.y ? b.bottom + 2 : prevRawPos.y;
          if(cfg->Bool("popupToolbar"))
            app->showSelToolbar(screenToGlobal(Point(prevRawPos.x, y)));
        }
      }
#ifdef ONE_TIME_TIPS
      // one-time help tips for selection - on mobile, there is no hover to allow for regular tooltips
      if(!showHelpTips) {}
      else if(currMode == MODE_SCALESEL)
        app->oneTimeTip("scalesel", Point(b.right, b.bottom), _("Bottom right handle scales proportionally.\n"
            "Use other corners to scale freely.\nHold pen button to also scale stroke widths.\n"));
      else if(currMode == MODE_ROTATESEL)
        app->oneTimeTip("rotatesel", Point(b.right, b.bottom), _("Hold pen button to rotate in 15 degree steps.\n"));
      else if(currModeType != MODE_SELECT) {}
      else if(!rectSelector->drawHandles || !rectSelector)
        app->oneTimeTip("movesel", Point(b.right, b.bottom), _("Tap selection to toggle ruled/free mode."));
      else if(rectSelector->singleImage)
        app->oneTimeTip("imagesel", Point(b.right, b.bottom), _("Side handles stretch the image one way, corners keep its proportions."));
      else  // sel toolbar will be shown in this case, so shift the help tip up
        app->oneTimeTip("rectsel", Point(b.right, b.bottom + 50), _("Scale with square handles, rotate with round handle."));
#endif
    }
  }
  clearTempSelection();
  if(undoable)
    scribbleDoc->endAction();

  if(currPage->yruling() == 0)
    currPage->yRuleOffset = 0;
  uiChanged(UIState::ReleaseEvent | (currMode == MODE_STROKE ? UIState::PenRelease : 0));
  currMode = MODE_NONE;
  scribbleDoc->scribbleDone();
}

// For stroke, erase, insert space, and move selection, cancel is equiv to release + undo
// But we still need cancel for pan and select
void ScribbleArea::doCancelAction(bool refresh)
{
  // Should we also call BookmarkView's doCancelAction() in case it's scrolling?
  ScribbleView::doCancelAction();
  cancelShape();
  if(!currSelection)
    clearShotRegion();  // Esc on an area marked with nothing selected
  // a press placing tags is over, but the tags stay on the pointer: this runs on every save too, and an
  //  autosave must not drop them - only Esc does (ScribbleApp::keyPressEvent)
  placingPressed = false;
  todoPressed = NULL;
  switch(currMode) {
  case MODE_DRAWSHAPE:
    if(currStroke) {
      scribbleDoc->updateCurrStroke(currStroke->bbox());
      currStroke->deleteNode();
      currStroke = NULL;
    }
    if(regionInProgress) {
      scribbleDoc->updateCurrStroke(regionInProgress->bbox());
      regionInProgress->deleteNode();
      regionInProgress = NULL;
    }
    break;
  case MODE_SHAPEHANDLE:
  {
    if(regionSelector && regionHandleStart.isValid()) {
      dirtyScreen(currSelection->getBGBBox());
      regionSelector->region->setRegionParams(regionHandleStart);
      currSelection->invalidateBBox();
      currSelection->xchgBGDirty(true);
      dirtyScreen(currSelection->getBGBBox());
      regionHandleStart = RulingRegionParams();
      shapeHandleIdx = -1;
      break;
    }
    Element* shape = shapeSelector ? shapeSelector->shapeElement() : NULL;
    if(shape && shapeHandleStart.isValid()) {
      dirtyScreen(currSelection->getBGBBox());
      shape->setShapeParams(shapeHandleStart);
      currSelection->invalidateBBox();
      shapeSelector->updateHandles();
      currSelection->xchgBGDirty(true);
      dirtyScreen(currSelection->getBGBBox());
    }
    shapeHandleStart = ShapeParams();
    shapeHandleIdx = -1;
    break;
  }
  case MODE_NONE:
    groupStrokes();
    return;
  case MODE_PAN:
    panZoomCancel();
    break;
  case MODE_BOOKMARK:
    // must commit selection so that stroke bbox is correct for repaint
    currSelection->commitTransform();
    delete currSelection;
    app->overlayWidget->drawSelection(NULL);
    currSelection = NULL;
    // fall through
  case MODE_TAPE:  // the strip being laid is currStroke
  case MODE_STROKE:
    // a snapped shape is in currStroke, so it is discarded below like the ink it replaced
    stopShapeSnap();
    snapActive = false;
    if(scribbleDoc->strokeBuilder) {
      currStroke = scribbleDoc->strokeBuilder->finish();
      delete scribbleDoc->strokeBuilder;
      scribbleDoc->strokeBuilder = NULL;
    }
    if(currStroke) {
      // need to redraw screen (but not image)
      scribbleDoc->updateCurrStroke(currStroke->bbox());
      currStroke->deleteNode();
      currStroke = NULL;
    }
    break;
  case MODE_ERASEFREE:
  case MODE_ERASEFREERULED:
    if(freeErasePieces)  // should never be NULL, but was in one case due to a bug
      freeErasePieces->deleteStrokes();
    delete freeErasePieces;
    freeErasePieces = NULL;
  case MODE_ERASESTROKE:
  case MODE_ERASERULED:
    // handled by clearTempSelection()
    break;
  case MODE_SELECTRECT:
  case MODE_SELECTRULED:
  case MODE_SELECTLASSO:
  case MODE_SELECTPATH:
    // note that we have not called shrink() yet here!
    clearSelection();
    break;
  case MODE_MOVESELFREE:
  case MODE_MOVESELRULED:
    // return to previous position but leave selected
    currSelection->setOffset(0, 0);
    currSelection->setDrawType(Selection::STROKEDRAW_SEL);
    app->overlayWidget->drawSelection(NULL);
    break;
  case MODE_SCALESEL:
  case MODE_SCALESELW:
  case MODE_ROTATESEL:
  case MODE_ROTATESELW:
    currSelection->resetTransform();
    break;
  case MODE_SMARTSCALE:
    smartScaleCancel();  // the later content in tempSelection goes back with clearTempSelection() too
    break;
  case MODE_INSSPACEVERT:
  case MODE_INSSPACEHORZ:
  case MODE_INSSPACERULED:
    setPageDims(initialPageSize.width(), initialPageSize.height());
    // delete selection without commiting - will return strokes to original position
    // setOffset(0, 0) is still necessary to update dirtyRect properly
    tempSelection->setOffset(0, 0);
    break;
  default:
    break;
  }
  clearTempSelection();

  if(currPage->yruling() == 0)
    currPage->yRuleOffset = 0;
  currMode = MODE_NONE;
  if(refresh) {  // && currMode != MODE_NONE ???
    scribbleDoc->scribbleDone();
    uiChanged(UIState::CancelEvent);
  }
}

bool ScribbleArea::doTimerEvent(Timestamp t)
{
  bool res = ScribbleView::doTimerEvent(t);
  // previously, we had config flags for erase, select, move sel and ins space - but these were never touched,
  //  so just hard code for select and move sel w/ a single flag
  if(!cfg->Bool("autoScrollSelect"))
    return res;
  // since selection can be dragged between areas, only auto scroll for move sel if still within current area
  int modetype = ScribbleMode::getModeType(currMode);
  if(modetype != MODE_MOVESEL && modetype != MODE_SELECT)
    return res;
  if(modetype == MODE_MOVESEL && !screenRect.contains(prevRawPos)
       && app->overlayWidget->canDrop(screenToGlobal(prevRawPos)))
    return true;  // don't autoscroll if over a drop target ... but don't stop timer

  Dim autoScrollJump = -cfg->Float("autoScrollSpeed");
  Dim dxright = std::min(AUTOSCROLL_BORDER, prevRawPos.x - (getViewWidth() - AUTOSCROLL_BORDER));
  Dim dxleft = std::max(-AUTOSCROLL_BORDER, prevRawPos.x - AUTOSCROLL_BORDER);
  int pandx = (dxright > 0 ? dxright : (dxleft < 0 ? dxleft : 0)) * autoScrollJump;
  Dim dyright = std::min(AUTOSCROLL_BORDER, prevRawPos.y - (getViewHeight() - AUTOSCROLL_BORDER));
  Dim dyleft = std::max(-AUTOSCROLL_BORDER, prevRawPos.y - AUTOSCROLL_BORDER);
  int pandy = (dyright > 0 ? dyright : (dyleft < 0 ? dyleft : 0)) * autoScrollJump;
  // do the actual panning
  if(pandx != 0 || pandy != 0) {
    doPan(pandx, pandy);
    // position of cursor in Dim space changes to keep screen position the same...
    InputEvent inevent;
    inevent.points.push_back(InputPoint(INPUTEVENT_MOVE, prevRawPos.x, prevRawPos.y));
    doMoveEvent(inevent);
  }
  // kinetic scrolling and "autoscroll" never happen simultaneously, so doRefresh() is only called once
  doRefresh();
  return true;
}

// cursor mode values (in addition to scribble modes, which start at 10)
static constexpr int CURSORMODE_SYSTEM = 0;
static constexpr int CURSORMODE_HIDE = 1;

#if SUMI_QT_HOST
int ScribbleArea::hostCursorKind(float* radiusPx) const
{
  *radiusPx = 0;
  if(cursorMode == CURSORMODE_HIDE || (drawCursor == 2 && (cursorMode == MODE_STROKE || cursorMode == MODE_ERASE)))
    return 1;
  if(cursorMode == MODE_PAN)
    return 4;
  if(cursorMode == MODE_STROKE) {
    *radiusPx = float(MIN_CURSOR_RADIUS);
    return 2;
  }
  if(cursorMode == MODE_ERASE) {
    *radiusPx = float(ERASER_RADIUS);
    return 3;
  }
  return 0;
}
#endif

// generic input event handler called for all motion (pressed or not) over area
void ScribbleArea::doMotionEvent(const InputEvent& event, inputevent_t eventtype)
{
  if(!event.points.empty() && eventtype != INPUTEVENT_RELEASE)
    rawPos = Point(event.points[0].x, event.points[0].y);
  // hover and drag alike carry tags being placed
  if(placingTags() && !event.points.empty() && eventtype != INPUTEVENT_RELEASE)
    movePendingTags(dimToPageDim(screenToDim(rawPos)));

  // previously, this was a separate fn, but we need input source information to fully determine cursorMode
  // ideally, we would hide cursor and reset releasePos on pen proximity exit
  int newCursorMode = cursorMode;
  // show system cursor as soon as the mouse moves unless it is enabled for drawing; also use system cursor if
  //  selection present (e.g., to make grabbing handles easier) - also hides frozen cursor bug w/ popup
  //  toolbar after clicking selection; consider using SvgGui.hoveredWidget instead of enter/leave events
  if(currSelection || eventtype == INPUTEVENT_LEAVE ||
      (event.source == INPUTSOURCE_MOUSE && scribbleInput->mouseMode != INPUTMODE_DRAW))
    newCursorMode = CURSORMODE_SYSTEM;
  // hide cursor on finger up; also need to do this for pen on mobile since we don't get hover events
  else if(eventtype == INPUTEVENT_RELEASE && (PLATFORM_MOBILE || event.source == INPUTSOURCE_TOUCH))
    newCursorMode = CURSORMODE_HIDE;
  // we need to set cursor on enter but we need to wait for the motion event with input source set
  // there are too many complications with touch+pen+mouse+window focus gain/lost to not check every event
  else if(eventtype == INPUTEVENT_PRESS || eventtype == INPUTEVENT_RELEASE || eventtype == INPUTEVENT_MOVE) {
    // except for above cases, cursor can only change on press, release, and enter
    int mode = scribbleDoc->getScribbleMode(event.modemod);
    // never hide mouse cursor
    if(currMode == MODE_STROKE)
      newCursorMode = CURSORMODE_HIDE;
    else if(drawCursor == 0 && mode == MODE_STROKE) {
      if(eventtype == INPUTEVENT_RELEASE) {
        releasePos = rawPos;
        newCursorMode = CURSORMODE_HIDE;
      }
      else if(!releasePos.isNaN() && releasePos.dist(rawPos) < 100)
        newCursorMode = CURSORMODE_HIDE;
      else {
        releasePos = Point(NAN, NAN);
        newCursorMode = MODE_STROKE;
      }
    }
    else {
      // current mode overrides mode passed in
      if(scribbleInput->scribbling == ScribbleInput::SCRIBBLING_PAN)
        mode = MODE_PAN;
      else if(scribbleInput->scribbling == ScribbleInput::SCRIBBLING_DRAW)
        mode = currMode;
      // override MODE_BOOKMARK mode type of MODE_STROKE
      newCursorMode = mode == MODE_BOOKMARK ? CURSORMODE_SYSTEM : ScribbleMode::getModeType(mode);
    }
  }
  // mouse cursor can NEVER be hidden; CURSORMODE_HIDE implies MODE_STROKE; must check this every time in
  //  case, e.g., mouse is moved after pen input with drawCursor == 0
  if(event.source == INPUTSOURCE_MOUSE && newCursorMode == CURSORMODE_HIDE) // || scribbleInput->currInputSource == INPUTSOURCE_MOUSE
    newCursorMode = MODE_STROKE;
  if(newCursorMode != cursorMode) {
    cursorMode = newCursorMode;
#if !PLATFORM_MOBILE
    // in the future, we will have custom cursors for other modes to support pen hover on iOS/Android
    if(cursorMode == CURSORMODE_HIDE || (drawCursor == 2 && (cursorMode == MODE_STROKE || cursorMode == MODE_ERASE))) {
      SDL_ShowCursor(SDL_DISABLE);
    }
    else {
      if(cursorMode == MODE_PAN)
        SDL_SetCursor(panCursor.get());
      else if(cursorMode == MODE_STROKE)
        SDL_SetCursor(penCursor.get());
      else if(cursorMode == MODE_ERASE)
        SDL_SetCursor(eraseCursor.get());
      else
        SDL_SetCursor(SDL_GetDefaultCursor());
      SDL_ShowCursor(SDL_ENABLE);
    }
#endif
  }

  if(drawCursor == 2 && (cursorMode == MODE_STROKE || cursorMode == MODE_ERASE)) {
    Dim hw = MIN_CURSOR_RADIUS*preScale, hh = MIN_CURSOR_RADIUS*preScale;
    if(cursorMode == MODE_STROKE) {
      Rect penbox = resolvedPen().getBBox();
      hw = std::max(hw, mScale*penbox.width()/2);
      hh = std::max(hh, mScale*penbox.height()/2);
    }
    else {
      hw = preScale*(ERASER_RADIUS + 1);
      hh = hw;
    }
    Rect r = Rect::centerwh(rawPos, 2*hw, 2*hh).pad(1.5);  //ltrb(-hw, -hh, hw, hh).pad(1.5).translate(rawPos);
    dirtyRectScreen.rectUnion(hoverRect.rectUnion(r));
    hoverRect = r;
  }
  else if(hoverRect.isValid()) {
    // hide custom cursor
    dirtyRectScreen.rectUnion(hoverRect);
    hoverRect = Rect();
  }
}

// drawing related methods

void ScribbleArea::reqRepaint()
{
  //scribbleDoc->dirtyPage(currPageNum); ... this has to be done for all views before reqRepaint!
  // see if we need to redraw selection background
  // a selection drag ended by anything but its release (cancel, mode change, the selection replaced)
  if(selFloat && !floatWanted())
    endSelFloat();
  Rect newbg = currSelection ? currSelection->getBGBBox() : Rect();
  if((currSelection && currSelection->xchgBGDirty(false)) || newbg != selBGRect) {
    // the background is a drawScreen() overlay: while the selection floats, it is not canvas content
    if(selFloat)
      overlayDirtyScreen.rectUnion(dimToScreen(pageDimToDim(selBGRect.rectUnion(newbg))));
    else
      dirtyScreen(selBGRect.rectUnion(newbg));
  }
  selBGRect = newbg;
  if(selFloat) {
    // the float layer's area (prepareFloat() pads by 3 device px and rounds the offset)
    Rect bounds = floatBoundsDim();
    Rect fr = bounds.isValid() ? dimToScreen(bounds).pad(5*unitsPerPx) : Rect();
    if(fr != selFloatScreen) {
      overlayDirtyScreen.rectUnion(selFloatScreen).rectUnion(fr);
      selFloatScreen = fr;
    }
  }
  ScribbleView::reqRepaint();
}

void ScribbleArea::dirtyPage(int pagenum, Rect dirty)
{
  //Rect dirty = page(pagenum)->getDirty();
  // the floating selection's strokes moving leave the canvas under them as it was: their dirt is the union
  //  of where each was last drawn and is now, inside where the drag started, was last drawn and is
  if(selFloat && pagenum == selFloatPageNum && pagenum == currPageNum && currSelection == selFloatSel) {
    Rect moved = selFloatOrig;
    moved.rectUnion(selFloatDrawn).rectUnion(currSelection->getBBox()).pad(4);
    if(moved.contains(dirty)) {
      selFloatDiscarded.rectUnion(dirty);
      return;
    }
  }
  dirty = (pagenum == currPageNum) ? pageDimToDim(dirty) : dirty.translate(getPageOrigin(pagenum));
  // pad by 2 units in Dim space since stroke bbox does not include widening of selected stroke
  // TODO: it would be better to do this in StrokeGroup if STROKEDRAW_SEL; also why 2 instead of 1???
  // this is only needed after union with dirtyBG for selections < min sel size and zoom > 1
  dirty.pad(2);
  // avoid merging in a dirty rect outside viewport - it would unnecessarily enlarge dirtyRectDim
  if(dirty.overlaps(viewportRect))
    dirtyRectDim.rectUnion(dirty);
}

void ScribbleArea::dirtyScreen(const Rect& dirty)
{
  // pad dirty rect by 2 pixels to account for antialiasing ... padding for AA now handled at a higher level
  dirtyRectScreen.rectUnion(dimToScreen(pageDimToDim(dirty)));  //.pad(2));
}

// drawing strokes must be as fast as possible, so just draw on top without
//  using the dirty rect mechanism when possible
void ScribbleArea::drawStrokeOnImage(Element* stroke)
{
#ifdef QT_CORE_LIB
  imgPaint->reset();
  imgPaint->setAntiAlias(true);
  imgPaint->translate(xorigin, yorigin);
  imgPaint->scale(mScale, mScale);
  imgPaint->translate(currPageXOrigin, currPageYOrigin);
  //stroke->draw(&imgPaint, Rect());
  SvgExtraStates extrastates;
  stroke->node->draw(imgPaint, extrastates);
#endif
}

void ScribbleArea::updateContentDim()
{
  contentHeight = 0;
  contentWidth = 0;
  // determine content dimensions based on view mode
  // TODO: I think we can cache these values and update in pageSizeChanged()
  switch(viewMode) {
  case VIEWMODE_SINGLE:
    contentHeight = currPage->height();
    contentWidth = currPage->width();
    break;
  case VIEWMODE_VERT:
    for(int ii = 0; ii < numPages(); ii++) {
      contentHeight += pageLayoutHeight(page(ii)) + pageSpacing;
      // TODO: this should be based on visible pages, not all pages!
      contentWidth = std::max(contentWidth, page(ii)->width());
    }
    break;
  case VIEWMODE_HORZ:
    for(int ii = 0; ii < numPages(); ii++) {
      // TODO: this should be based on visible pages, not all pages!
      contentHeight = std::max(contentHeight, page(ii)->height());
      contentWidth += page(ii)->width() + pageSpacing;
    }
    //default: break;
  }
  // calculate scroll limits from content and view dimensions
  // our approach to limiting horz scrolling is a bit cheesy ... can we improve it?
  Dim viewwidth = getViewWidth();
  Dim viewheight = getViewHeight();
  Dim border = cfg->Float("BORDER_SIZE");
  maxOriginX = cfg->Float("horzBorder");
  if(maxOriginX <= 0 || viewMode == VIEWMODE_HORZ)  // disable for horz scroll - need room for ghost page
    maxOriginX = border * viewwidth;
  //maxOriginX = MAX(maxOriginX, cfg->Float("panBorder")*preScale + 5);
  maxOriginY = border * viewheight;
  minOriginX = -contentWidth*mScale - maxOriginX + viewwidth;
  minOriginY = -contentHeight*mScale - maxOriginY + viewheight;
  // minOriginX/Y == maxOriginX/Y means no scrolling is possible, so make sure
  //  content is centered in window
  if(minOriginX > maxOriginX)
    minOriginX = maxOriginX = (minOriginX + maxOriginX)/2;
  freeMinOriginX = minOriginX;
  freeMaxOriginX = maxOriginX;
  updateHorzPanLock();
  // +10 to prevent very small scroll range which causes undesired behavior with scroll handle
  if(minOriginY + 10 > maxOriginY)
    minOriginY = maxOriginY = (minOriginY + maxOriginY)/2;
}

void ScribbleArea::drawWatermark(Painter* painter, Page* page, const Rect& dirty)
{
#ifdef SCRIBBLE_IAP
  if(!watermark)
    return;
  painter->clipRect(Rect::wh(page->props.width, page->props.height));
  Dim w = watermark->width, h = watermark->height;
  for(Dim y = 0; y < page->props.height; y += h) {
    for(Dim x = 0; x < page->props.width; x += w) {
      Rect dest = Rect::ltwh(x, y, w, h);
      if(dest.intersects(dirty))
        painter->drawImage(dest, *watermark);
    }
  }
#endif
}

// Note that we assume dirty rect is larger than clip rect so we don't have to deal with weirdness at the
//  boundaries from some stuff being antialiased but other stuff not, non-pixel aligned boundaries, etc.
// Night mode is "force dark": a document that is already dark is drawn as it is, not flipped to light.
//  It is a per-device reading preference, hence the global config rather than the document's.
const ColorMap* ScribbleArea::viewColorMap()
{
  if(!ScribbleApp::cfg->Bool("invertColors") || !scribbleDoc)
    return NULL;
  const Palette& pal = scribbleDoc->palette();
  if(!pal.families.empty()) {
    if(pal.isDarkPaper())
      return NULL;
    nightMap.setPalette(&pal);
  }
  else {
    if(currPage && oklchFromColor(currPage->props.color).L < 0.5)
      return NULL;
    nightMap.setPalette(NULL);
  }
  return &nightMap;
}

// Selection drag layer.  A big selection dragged by a move used to redraw every selected stroke each
//  frame (twice in the selected style).  Now, from the first move of the drag, it is drawn once into the
//  float layer (ScribbleView::prepareFloat) and the canvas layer is drawn without it; a frame then only
//  composites the two.  Moving it changes nothing in the canvas: the page dirt its strokes make is left out
//  of this view (dirtyPage(), kept in selFloatDiscarded) and the float layer's old and new areas go to
//  overlayDirtyScreen.  endSelFloat() - on release, or once anything else ends the drag - dirties the start
//  and end positions as content, so everything is drawn normally again, and what was left out too if the
//  page was changed from elsewhere meanwhile.  Visible while it floats: the selection is on top of other
//  ink (z-order) and offset to whole device pixels.  See docs/agent/canvas-layer.md.
// SUMI_SEL_LAYER_MIN overrides it (-1: never), for A/B comparisons
int ScribbleArea::selLayerMinStrokes = getenv("SUMI_SEL_LAYER_MIN") ? atoi(getenv("SUMI_SEL_LAYER_MIN")) : 48;

static const Selection* floatHiddenSel = NULL;

static bool skipFloatingNode(const SvgNode* node)
{
  // only document nodes are drawn while this is set; their extension is always an Element
  return node->hasExt() && static_cast<const Element*>(node->ext(false))->selection() == floatHiddenSel;
}

// elements that a comp-op (marker multiply) would blend with what is under them: not in a layer of their own
static bool selBlendsWithBackdrop(Element* s)
{
  if(s->node->getAttr("comp-op") || Element::isLegacyMarker(s->node))
    return true;
  if(s->isMultiStroke()) {
    for(Element* child : s->children()) {
      if(selBlendsWithBackdrop(child))
        return true;
    }
  }
  return false;
}

bool ScribbleArea::wantSelFloat()
{
  if(selLayerMinStrokes < 0 || !currSelection || regionSelector || currSelPageNum != currPageNum
      || currSelection->page != currPage || currSelection->drawType() != Selection::STROKEDRAW_SEL
      || currPage->scaleFactor != 1 || !Application::painter || !widget)
    return false;
  int n = 0;
  for(Element* s : currSelection->strokes) {
    if(selBlendsWithBackdrop(s))
      return false;
    int members = 0;
    if(s->isMultiStroke()) {
      for(Element* child : s->children()) { (void)child; ++members; }
    }
    n += std::max(1, members);
  }
  return n >= selLayerMinStrokes;
}

void ScribbleArea::startSelFloat()
{
  // what changed before the drag goes to every view as usual; from here the page's dirt is the drag's
  scribbleDoc->dirtyPage(currPageNum);
  selFloat = true;
  selFloatSel = currSelection;
  selFloatPageNum = currPageNum;
  selFloatRevision = currPage->revision;
  selFloatOrig = currSelection->getBBox();
  selFloatDrawn = selFloatOrig;
  selFloatDiscarded = Rect();
  selFloatScreen = Rect();
  resetFloat(true);
  // the canvas under the selection, now without it
  if(selFloatOrig.isValid())
    dirtyRectDim.rectUnion(pageDimToDim(selFloatOrig).pad(2 + 4*unitsPerPx/mScale));
}

void ScribbleArea::endSelFloat()
{
  if(!selFloat)
    return;
  selFloat = false;
  resetFloat();
  overlayDirtyScreen.rectUnion(selFloatScreen);
  selFloatScreen = Rect();
  if(currSelection != selFloatSel || currPageNum != selFloatPageNum || !currPage) {
    repaintAll(true);  // gone or elsewhere: no bbox to go by
    return;
  }
  // the selected strokes are drawn into the canvas again: where they are now and where they started
  Dim pad = 2 + 4*unitsPerPx/mScale;
  Rect dirty = selFloatOrig;
  dirty.rectUnion(currSelection->getBBox());
  if(currPage->revision != selFloatRevision)
    dirty.rectUnion(selFloatDiscarded);  // a change from elsewhere may be in what was left out
  if(dirty.isValid())
    dirtyRectDim.rectUnion(pageDimToDim(dirty).pad(pad));
  // and its background and handles in full: a repaint edge across the rotate handle's stem leaves it
  //  drawn twice on the row nanovg_sw paints past the clip
  dirtyScreen(Rect(selBGRect).rectUnion(currSelection->getBGBBox()));
  selFloatDiscarded = Rect();
}

bool ScribbleArea::floatWanted()
{
  return selFloat && currSelection == selFloatSel && currPageNum == selFloatPageNum
      && (currMode == MODE_MOVESELFREE || currMode == MODE_MOVESELRULED)
      && currSelection->drawType() == Selection::STROKEDRAW_SEL;
}

Rect ScribbleArea::floatBoundsDim()
{
  // + 2 for the selected style's widening, as dirtyPage() pads
  Rect bbox = currSelection ? currSelection->getBBox() : Rect();
  return bbox.isValid() ? pageDimToDim(bbox).pad(2) : Rect();
}

Point ScribbleArea::floatOffsetDim()
{
  return currSelection ? currSelection->getOffset() : Point(0, 0);
}

void ScribbleArea::drawFloat(Painter* painter)
{
  if(!currSelection)
    return;
  selFloatDrawn = currSelection->getBBox();
  // as drawImage() and Page::draw() draw the page; in page order, as there
  painter->translate(currPageXOrigin, currPageYOrigin);
  painter->setDarkBackdrop(Page::drawsDark(painter, currPage->ruleNode ? currPage->props.color : Color(Color::WHITE)));
  for(Element* s : currSelection->sourceNode->children()) {
    if(s->isSelected(currSelection))
      SvgPainter(painter).drawNode(s->node);
  }
}

// A few small paths per collapsed page in the dirty rect, over what Page::draw() drew.  Part of the canvas
//  layer like the page itself, so a scroll step draws it only where a page end comes into view.  Nothing goes
//  further below the page than the gap: the next page is drawn after it.
//  `background` is the color drawImage() put behind the pages (never the document's, so it is not mapped by
//  night mode).
void ScribbleArea::drawCollapseCue(Painter* painter, const Page* pg, Dim shownHeight, Color background) const
{
  if(collapseCue == CUE_NONE)
    return;
  const Dim shadow = 9;  // Page::draw()'s drop shadow, past the right and bottom edges
  const Dim width = pg->props.width, end = shownHeight;
  // the back of the paper: its own color as the page shows it (night mode included), a step darker, or
  //  lighter on dark paper.  Mixed here rather than by drawing a translucent layer, which blends in linear
  //  light and turns black paper mid grey
  Color paper = pg->ruleNode ? pg->props.color : Color(Color::WHITE);
  const bool darkPaper = Page::drawsDark(painter, paper);
  if(painter->colorMap())
    paper = painter->colorMap()->map(paper);
  auto shaded = [darkPaper](int channel) {
    return darkPaper ? channel + (255 - channel)*18/100 : channel*93/100;
  };
  const Color back(shaded(paper.red()), shaded(paper.green()), shaded(paper.blue()));
  const Color edgeLine = Color(Color::BLACK).setAlphaF(0.35f);

  painter->save();
  painter->setColorMap(NULL);
  painter->setStrokeBrush(Color::NONE);
  if(pg->uid == expandAnimPage)
    painter->setOpacity(1 - expandAnimProgress);  // fades out as the page unfolds
  if(collapseCue == CUE_STACK) {
    // the rest of the paper folded underneath: two sheet edges, each a bit narrower than the one above it
    painter->fillRect(Rect::ltrb(0, end, width + shadow, end + shadow), background);
    const Dim insets[] = {12, 6}, depths[] = {12, 6};
    for(int ii = 0; ii < 2; ++ii) {
      Rect sheet = Rect::ltrb(insets[ii], end, width - insets[ii], end + depths[ii]);
      painter->fillRect(Rect(sheet).translate(1.5, 1.5), edgeLine);
      painter->fillRect(sheet, back);
    }
    painter->fillRect(Rect::ltrb(insets[1], end, width - insets[1], end + 1.5), edgeLine);
  }
  else if(collapseCue == CUE_CORNER) {
    // the bottom right corner turned up over the page
    const Dim fold = std::min(Dim(52), std::min(width, end)/2), round = fold/6;
    Path2D cut;
    cut.moveTo(width - fold, end);
    cut.lineTo(width, end - fold);
    cut.lineTo(width + shadow, end - fold);
    cut.lineTo(width + shadow, end + shadow);
    cut.lineTo(width - fold, end + shadow);
    cut.closeSubpath();
    painter->setFillBrush(background);
    painter->drawPath(cut);
    Path2D cutShadow;
    cutShadow.moveTo(width - fold, end);
    cutShadow.lineTo(width, end - fold);
    cutShadow.lineTo(width + 2.5, end - fold + 2.5);
    cutShadow.lineTo(width - fold + 2.5, end + 2.5);
    cutShadow.closeSubpath();
    painter->setFillBrush(edgeLine);
    painter->drawPath(cutShadow);
    Path2D flapEdge;  // where the turned up paper lies on the page
    flapEdge.moveTo(width, end - fold);
    flapEdge.lineTo(width - fold + round, end - fold);
    flapEdge.quadTo(width - fold, end - fold, width - fold, end - fold + round);
    flapEdge.lineTo(width - fold, end);
    Path2D flap = flapEdge;
    flap.closeSubpath();
    painter->setFillBrush(back);
    painter->drawPath(flap);
    painter->setFillBrush(Color::NONE);
    painter->setStroke(edgeLine, 1.25);
    painter->drawPath(flapEdge);
  }
  else if(collapseCue == CUE_WAVE) {
    // cut along one slow wave, within the empty lines; half a wave is a cubic with level ends
    const Dim height = 9;
    const int halves = 2*std::max(1, int(std::round(width/160)));
    const Dim step = width/halves, handle = 0.3642*step;
    // from left to right, or back
    auto addWave = [&](Path2D& path, Dim drop, bool back) {
      for(int ii = 0; ii < halves; ++ii) {
        const int from = back ? halves - ii : ii, to = back ? from - 1 : from + 1;
        const Dim dir = back ? -1 : 1;
        const Dim fromY = end + drop - (from % 2 ? height : 0), toY = end + drop - (to % 2 ? height : 0);
        path.cubicTo(from*step + dir*handle, fromY, to*step - dir*handle, toY, to*step, toY);
      }
    };
    Path2D cut;
    cut.moveTo(0, end);
    addWave(cut, 0, false);
    cut.lineTo(width + shadow, end);
    cut.lineTo(width + shadow, end + shadow);
    cut.lineTo(0, end + shadow);
    cut.closeSubpath();
    painter->setFillBrush(background);
    painter->drawPath(cut);
    painter->setFillBrush(Color(Color::BLACK).setAlphaF(0.18f));
    for(Dim drop : {Dim(1.75), Dim(3.5)}) {
      Path2D band;
      band.moveTo(0, end);
      addWave(band, 0, false);
      band.lineTo(width, end + drop);
      addWave(band, drop, true);
      band.closeSubpath();
      painter->drawPath(band);
    }
    if(darkPaper) {
      // a shadow does not show around dark paper on a dark canvas: a lit edge does
      Path2D edge;
      edge.moveTo(0, end);
      addWave(edge, 0, false);
      painter->setFillBrush(Color::NONE);
      painter->setStroke(back, 1.5);
      painter->drawPath(edge);
    }
  }
  else if(collapseCue == CUE_BUTTON) {
    // a notch in the page's lower edge: on the page only, so it is clear which page it opens.  Round at the
    //  top, flat on the edge, and flaring out into it at the bottom
    const Rect notch = collapseButtonRect(pg, shownHeight);
    const Dim round = 0.5*notch.height(), flare = 0.3*notch.height();
    const Dim keep = 1 - 0.5523;  // of a radius, from a corner to the handles of a quarter circle
    const Dim left = notch.left + flare, right = notch.right - flare;  // the straight sides
    Path2D shape;
    // half a pixel lower: the page's edge is cut on whole pixels, and paper would show under the notch
    const Dim foot = end + 0.5/(mScale*pg->scaleFactor);
    shape.moveTo(notch.left, foot);
    shape.lineTo(notch.left, end);
    shape.cubicTo(left - keep*flare, end, left, end - keep*flare, left, end - flare);
    shape.lineTo(left, notch.top + round);
    shape.cubicTo(left, notch.top + keep*round, left + keep*round, notch.top, left + round, notch.top);
    shape.lineTo(right - round, notch.top);
    shape.cubicTo(right - keep*round, notch.top, right, notch.top + keep*round, right, notch.top + round);
    shape.lineTo(right, end - flare);
    shape.cubicTo(right, end - keep*flare, right + keep*flare, end, notch.right, end);
    shape.lineTo(notch.right, foot);
    shape.closeSubpath();
    painter->setFillBrush(COLLAPSE_BUTTON_COLOR);
    painter->drawPath(shape);
    painter->setFillBrush(Color::NONE);
    painter->setStroke(COLLAPSE_BUTTON_ICON_COLOR, 0.085*notch.height(), Painter::RoundCap, Painter::RoundJoin);
    // down: the way the page unfolds
    const Point center = notch.center();
    const Dim arm = 0.25*notch.height();
    Path2D chevron;
    chevron.moveTo(center.x - arm, center.y - arm/2);
    chevron.lineTo(center.x, center.y + arm/2);
    chevron.lineTo(center.x + arm, center.y - arm/2);
    painter->drawPath(chevron);
  }
  painter->restore();
}

// where CUE_BUTTON's notch is, in page units: on the page's shown end, in the middle
Rect ScribbleArea::collapseButtonRect(const Page* pg, Dim shownHeight) const
{
  const Dim height = std::min(Dim(32), shownHeight/2), halfWidth = std::min(1.6*height, pg->props.width/2);
  const Dim middle = pg->props.width/2;
  return Rect::ltrb(middle - halfWidth, shownHeight - height, middle + halfWidth, shownHeight);
}

// the page whose expand button (CUE_BUTTON) is at `pos` (document units), or -1
int ScribbleArea::collapseButtonHit(const Point& pos, bool touch) const
{
  if(collapseCue != CUE_BUTTON || !collapseActive() || collapsedHeights.empty())
    return -1;
  const int pagenum = dimToPageNum(pos);
  if(pagenum < 0 || pagenum >= numPages() || !collapsedHeights.count(page(pagenum)->uid))
    return -1;
  const Page* pg = page(pagenum);
  const Dim scale = pg->scaleFactor;
  Rect notch = Transform2D::scaling(scale).mult(collapseButtonRect(pg, pageLayoutHeight(pg)/scale));
  notch.translate(getPageOrigin(pagenum));
  if(touch) {
    // a finger gets 44 px, however far zoomed out - up and to the sides, as the gap below is not the button's
    const Dim least = 44/mScale, middle = notch.center().x;
    notch.top = std::min(notch.top, notch.bottom - least);
    notch.left = std::min(notch.left, middle - least/2);
    notch.right = std::max(notch.right, middle + least/2);
  }
  return notch.contains(pos) ? pagenum : -1;
}

void ScribbleArea::drawImage(Painter* painter, const Rect& dirty)
{
  // the canvas layer under a floating selection is drawn without it
  struct SkipFloating {
    bool on;
    SkipFloating(bool b, const Selection* sel) : on(b) {
      if(on) { floatHiddenSel = sel; SvgPainter::skipNode = skipFloatingNode; }
    }
    ~SkipFloating() { if(on) { SvgPainter::skipNode = NULL; floatHiddenSel = NULL; } }
  } skipFloating((drawingLayerContent || testHideFloat) && floatWanted(), currSelection);
  // draw the gray background - UI chrome, not document, so it bypasses the night mode map; night mode
  //  still wants the dark gray around dark pages whatever the UI theme is
  painter->save();
  Color background = painter->colorMap() ? BACKGROUND_COLOR_DARK : BACKGROUND_COLOR;
  painter->setColorMap(NULL);
  painter->setAntiAlias(false);
  painter->fillRect(dirty, background);
  painter->restore();

  // handle special case of dirty rect limited to current page
  Rect pagedirty = dimToPageDim(dirty);
  Dim currshown = pageDrawnHeight(currPage);
  if(viewMode == VIEWMODE_SINGLE ||
     Rect::ltwh(0, 0, currPage->width() + pageSpacing, currshown + pageSpacing).contains(pagedirty)) {
    painter->save();
    painter->translate(currPageXOrigin, currPageYOrigin);
    if(currPage->scaleFactor != 1) {
      painter->scale(currPage->scaleFactor);
      pagedirty = Transform2D::scaling(1/currPage->scaleFactor).mult(pagedirty);
    }
    const bool collapsed = currshown < currPage->height();
    currPage->draw(painter, pagedirty, true, collapsed ? currshown/currPage->scaleFactor : -1);
    if(collapsed)
      drawCollapseCue(painter, currPage, currshown/currPage->scaleFactor, background);
    drawWatermark(painter, currPage, pagedirty);
    painter->restore();
    return;
  }
  // general case
  Dim w = 0;
  Dim h = 0;
  for(int ii = 0; ii <= numPages(); ii++) {
    bool ghost = ii == numPages();
    Page* pg = ghost ? scribbleDoc->ghostPage.get() : page(ii);
    if(!pg) break;  // a read-only ScribbleArea, e.g., has no ghost page
    Dim shown = ghost ? pg->height() : pageDrawnHeight(pg);  // collapsed page end: updateCollapsedPages()
    // its shadow and collapse cue reach into the gap after it
    if((viewMode == VIEWMODE_VERT && h + shown + pageSpacing > dirty.top)
       || (viewMode == VIEWMODE_HORZ && w + pg->width() + pageSpacing > dirty.left))  {
      // account for page centering
      if(!centerPages) {}
      else if(viewMode == VIEWMODE_VERT)
        w = (contentWidth - pg->width())/2;
      else if(viewMode == VIEWMODE_HORZ)
        h = (contentHeight - pg->height())/2;
      // convert global dirty rect to page dirty rect
      pagedirty = dirty;
      pagedirty.translate(-w, -h);
      // draw
      painter->save();
      painter->translate(w, h);
      if(pg->scaleFactor != 1) {
        painter->scale(pg->scaleFactor);
        pagedirty = Transform2D::scaling(1/pg->scaleFactor).mult(pagedirty);
      }
      if(ghost)
        painter->setOpacity(0.25);
      const bool collapsed = shown < pg->height();
      pg->draw(painter, pagedirty, true, collapsed ? shown/pg->scaleFactor : -1);
      if(collapsed)
        drawCollapseCue(painter, pg, shown/pg->scaleFactor, background);
      drawWatermark(painter, pg, pagedirty);
      painter->restore();
    }
    if(viewMode == VIEWMODE_VERT)
      h += shown + pageSpacing;
    else if(viewMode == VIEWMODE_HORZ)
      w += pg->width() + pageSpacing;
    if((viewMode == VIEWMODE_VERT && h > dirty.bottom) || (viewMode == VIEWMODE_HORZ && w > dirty.right))
      break;
  }
}

// The page images of imported PDFs and scans (300 DPI PNG, kept encoded) were decoded on the UI thread the
//  first time they were drawn: a 50-130 ms frame each time a page scrolled into view.  So once the visible
//  pages change, the page next to them in the direction of travel (the following one after a jump) is
//  loaded and its big undecoded images handed to a worker (Image::prefetchDecode), and drawing them later
//  only uploads the texture.  Nothing changes on screen.  One page, not both neighbours: the decoded pixels
//  (~35 MB a page) are held until drawn.
void ScribbleArea::prefetchImages()
{
  if(!Painter::cachingPainter || numPages() < 1)
    return;  // without a texture cache every draw decodes anyway
  int first = currPageNum, last = currPageNum;
  if(viewMode != VIEWMODE_SINGLE) {
    Rect view = screenToDim(screenRect);
    first = dimToPageNum(Point(view.left, view.top));
    last = dimToPageNum(Point(view.right, view.bottom));
  }
  // by page rather than number, so another document showing the same numbers still gets its turn
  Page* firstPage = page(first);
  Page* lastPage = page(last);
  if(firstPage == prefetchFirst && lastPage == prefetchLast)
    return;
  // scrolled back: the view moved up but still shares a page with the last one (a jump guesses forward)
  bool backward = prefetchFirst && first < prefetchFirstNum && last >= prefetchFirstNum;
  prefetchFirst = firstPage;
  prefetchLast = lastPage;
  prefetchFirstNum = first;
  prefetchLastNum = last;
  // a page's images: the rule layer (PDF and scan backgrounds) and pictures among the strokes
  auto prefetchNode = [](SvgNode* node) {
    if(node->type() != SvgNode::IMAGE)
      return;
    const Image* image = static_cast<SvgImage*>(node)->image();
    if(image->width*image->height >= 512*512 && !Painter::isImageCached(*image))
      image->prefetchDecode();
  };
  int pagenum = backward ? first - 1 : last + 1;
  Page* pg = pagenum >= 0 ? page(pagenum) : NULL;
  if(!pg || !pg->ensureLoaded(false))  // as Page::draw() would load it
    return;
  for(SvgContainerNode* layer : {pg->ruleNode, pg->contentNode}) {
    if(!layer) continue;
    for(SvgNode* node : layer->children()) {
      prefetchNode(node);
      if(SvgContainerNode* group = node->asContainerNode()) {
        for(SvgNode* child : group->children())
          prefetchNode(child);
      }
    }
  }
}

void ScribbleArea::drawScreen(Painter* painter, const Rect& dirty)
{
  // we want the option of not having to redraw strokes while selection is being
  //  made (this is liveSelect = false), so selection background must be drawn on top of
  //  paper and strokes
  // Note that background is not drawn for tempSelection
  painter->save();
  painter->translate(xorigin + panxoffset, yorigin + panyoffset);
  painter->scale(mScale, mScale);
  painter->translate(currPageXOrigin, currPageYOrigin);
  // draw in-progress stroke
  if(scribbleDoc->strokeBuilder) {
    painter->save();
    // this is a hack to fix the drawing of current stroke on top of any page except the correct one in other
    //  views; an alternative fix would be to just add the current stroke to the page (also allowing
    //  strokeBuilder to be moved back to ScribbleArea, among other simplifications), but I was concerned
    //  (probably prematurely and irrationally) about performance for very big pages
    if(scribbleDoc->activeArea->currPageNum != currPageNum) {
      Point origin = getPageOrigin(scribbleDoc->activeArea->currPageNum);
      painter->translate(origin.x - currPageXOrigin, origin.y - currPageYOrigin);
    }
    // as Page::draw() does for the stroke once it is on the page: a marker screens on dark paper
    if(Page* strokePage = page(scribbleDoc->activeArea->currPageNum))
      painter->setDarkBackdrop(Page::drawsDark(painter, strokePage->color()));
    //scribbleDoc->strokeBuilder->draw(painter, Rect());
    SvgPainter(painter).drawNode(scribbleDoc->strokeBuilder->getElement()->node);
    painter->restore();
  }
  if(!fadeStrokes.empty() && fadePageNum >= 0 && fadePageNum < numPages()) {
    painter->save();
    if(fadePageNum != currPageNum) {
      Point origin = getPageOrigin(fadePageNum);
      painter->translate(origin.x - currPageXOrigin, origin.y - currPageYOrigin);
    }
    if(Page* fadePage = page(fadePageNum))
      painter->setDarkBackdrop(Page::drawsDark(painter, fadePage->color()));
    painter->setOpacity(ephemeralAlpha());
    for(Element* stroke : fadeStrokes)
      SvgPainter(painter).drawNode(stroke->node);
    painter->restore();
  }
  // currStroke is used for Add Bookmark and for the in-progress drag-gesture shape; a marker's shape
  //  (Draw Lines highlighter) multiplies, and screens on dark paper like the stroke above
  if(currStroke || shapeInProgress) {
    painter->save();
    if(Page* shapePage = page(currPageNum))
      painter->setDarkBackdrop(Page::drawsDark(painter, shapePage->color()));
    if(currStroke)
      SvgPainter(painter).drawNode(currStroke->node);
    if(shapeInProgress)
      SvgPainter(painter).drawNode(shapeInProgress->node);
    painter->restore();
  }
  if(regionInProgress)
    SvgPainter(painter).drawNode(regionInProgress->node);
  drawRegionButtons(painter);
  // a tag found from the document browser: fades in and out PAGETAG_FLASH_PULSES times
  if(!flashRects.empty() && flashPageNum < numPages()) {
    Dim progress = Dim(PAGETAG_FLASH_FRAMES - flashTicks)/PAGETAG_FLASH_FRAMES;
    float strength = float(0.5 - 0.5*std::cos(2*M_PI*PAGETAG_FLASH_PULSES*progress));
    painter->save();
    if(flashPageNum != currPageNum) {
      Point origin = getPageOrigin(flashPageNum);
      painter->translate(origin.x - currPageXOrigin, origin.y - currPageYOrigin);
    }
    Color checked(0x2E, 0xA3, 0xCF);  // the theme's --checked, same in light and dark (ugui/theme.cpp)
    painter->setFillBrush(Color(checked).setAlphaF(0.3f*strength));
    painter->setStroke(Color(checked).setAlphaF(strength), PAGETAG_FLASH_STROKE/mScale,
        Painter::RoundCap, Painter::RoundJoin);
    for(const Rect& r : flashRects)
      painter->drawPath(Path2D().addRect(r));
    painter->restore();
  }
  if(!pendingTags.empty()) {
    painter->save();
    Point offset = pendingTagsPos - pendingTagsAnchor;
    painter->translate(offset.x, offset.y);
    for(Element* s : pendingTags)
      SvgPainter(painter).drawNode(s->node);
    painter->restore();
  }

  // the last selection gesture's area, dashed; it stays where it was drawn when the selection is moved
  if(!shotRegion.empty() && shotRegionPage < numPages()
      && (shotRegionPage == currPageNum || viewMode != VIEWMODE_SINGLE)) {
    painter->save();
    if(shotRegionPage != currPageNum) {
      Point origin = getPageOrigin(shotRegionPage);
      painter->translate(origin.x - currPageXOrigin, origin.y - currPageYOrigin);
    }
    // the dash array is read when the path is stroked, so it has to outlive this block's locals
    shotRegionDashes[0] = 6/mZoom;
    shotRegionDashes[1] = 4/mZoom;
    shotRegionDashes[2] = -1;
    bool lightPaper = page(shotRegionPage)->props.color.luma() > 127;
    painter->setFillBrush(Color::NONE);
    painter->setStroke(lightPaper ? Color::BLUE : Color::YELLOW, 1.5/mZoom, Painter::FlatCap, Painter::MiterJoin);
    painter->setDashArray(shotRegionDashes);
    painter->drawPath(shotRegion);
    painter->setDashArray(NULL);
    painter->restore();
  }

  // a region's selection draws its ink normally but still has handles
  if(currSelection && (currSelection->drawType() == Selection::STROKEDRAW_SEL || regionSelector)
      && (currSelPageNum == currPageNum || viewMode != VIEWMODE_SINGLE)) {
    if(currSelPageNum != currPageNum) {
      Point origin = getPageOrigin(currSelPageNum);
      painter->translate(origin.x - currPageXOrigin, origin.y - currPageYOrigin);
    }
    currSelection->setZoom(mZoom);
    currSelection->drawBG(painter);
  }
  painter->restore();

  // draw the current pen or tool when hovering - note different scaling for pen vs. eraser
  if(dirty.overlaps(hoverRect)) {
    painter->save();
    painter->translate(rawPos.x, rawPos.y);
    if(cursorMode == MODE_STROKE) {
      Rect penbox = resolvedPen().getBBox();
      // minimum pen cursor size = 2 pix * preScale
      Dim hw = std::max(MIN_CURSOR_RADIUS, mScale*penbox.width()/2);
      Dim hh = std::max(MIN_CURSOR_RADIUS, mScale*penbox.height()/2);
      painter->setStroke(Color::WHITE, 1);
      painter->setFillBrush(currPen()->color);
      if(currPen()->hasFlag(ScribblePen::TIP_CHISEL))
        painter->drawPath(Path2D().addRect(
            Rect::centerwh(Point(0,0), 2*hw/FilledStrokeBuilder::CHISEL_ASPECT_RATIO, 2*hw)));
      else
        painter->drawPath(Path2D().addEllipse(0, 0, hw + 0.5, hh + 0.5));
      // if rawPos is ever updated w/o updating hoverRect, this needs to become a rectUnion
      hoverRect = Rect::centerwh(rawPos, 2*hw, 2*hh).pad(1.5);
    }
    else if(cursorMode == MODE_ERASE) {
      Dim d = 2*ERASER_RADIUS;
      //painter->scale(preScale, preScale);
      painter->setStroke(Color::BLACK, 1);
      painter->setFillBrush(Color::WHITE);
      painter->drawPath(Path2D().addEllipse(0, 0, d/2, d/2));
      hoverRect = Rect::centerwh(rawPos, d, d).pad(1);
    }
    painter->restore();
  }
}
