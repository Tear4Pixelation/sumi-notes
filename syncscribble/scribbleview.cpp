#include "scribbleview.h"
#include <algorithm>
#include <cmath>
#include "usvg/svgpainter.h"
#include "scribblewidget.h"


const Dim ScribbleView::zoomSteps[] = {0.1, 0.125, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9,
                                       1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5, 6, 7, 8, 9, 10};
#define NUM_ZOOM_STEPS (sizeof(zoomSteps)/sizeof(zoomSteps[0]))
const unsigned int ScribbleView::DEFAULT_ZOOM_IDX = 12;  // default zoom = 1
const int ScribbleView::IMAGEBUFFER_BORDER = 200;
Dim ScribbleView::unitsPerPx = 1;
uint64_t ScribbleView::guiFrame = 0;
bool ScribbleView::testDirectPaint = false;
bool ScribbleView::deferImages = true;
bool ScribbleView::testSkipFloat = false;
bool ScribbleView::testHideFloat = false;
std::vector<ScribbleView*> ScribbleView::allViews;

// constants for pan/zoom behavior (these should be reviewed w/ new 150 dpi input reference)
// const int and constexpr int are the same, but not so for floats (!)
//static constexpr Dim TOUCH_TOLERANCE = 2;  // pixels
//const unsigned int MAX_CLICK_TIME = 500;  // milliseconds
// for rejecting two finger touch near edge of screen (likely to be accidental)
static constexpr Dim TOUCH_REJECT_FRAC = 0.1;
static constexpr Dim TOUCH_REJECT_PIX = 75;
// w/ single touch pan is disabled, so that two fingers are needed to pan, fingers closer than this will only pan - not zoom
static Dim TOUCH_MIN_ZOOM_POINTER_DIST = 150;  // was 150 * preScale
// touch points closer than this dist are assumed to be unintended and result in zoom/pan cancellation
static Dim TOUCH_MIN_POINTER_DIST = 40;

// kinetic scrolling
static constexpr size_t MAX_PREV_INPUT = 12;  // maximum length of prevInput list
// minimum time diff (in seconds) between points added to list
static constexpr Dim MIN_INPUT_DT = 0.005;
// minimum time period (in seconds) over which to calculate fling velocity
static constexpr Dim FLING_AVG_TIME = 0.05;
// these were previously read from config and multiplied by preScale (~1.33 on X1 Yoga) - need to review
// ... but if any of these vars should be in config, it's probably the touch rejection constants
static constexpr Dim FLING_DRAG = 0;
static constexpr Dim FLING_DECEL = 100;
static constexpr Dim FLING_MIN_V = 200;


ScribbleView::ScribbleView()
{
  zoomStepsIdx = DEFAULT_ZOOM_IDX;
  // shouldn't really be necessary since we expect loadConfig to be called
  // just pick some random but valid size to start
  screenRect = Rect::wh(100, 100);
  scribbleInput.reset(new ScribbleInput(this));
  allViews.push_back(this);
}

ScribbleView::~ScribbleView()
{
  allViews.erase(std::remove(allViews.begin(), allViews.end(), this), allViews.end());
}

// should be called from child class constructor and whenever config changes
void ScribbleView::loadConfig(ScribbleConfig* _cfg)
{
  cfg = _cfg;
  preScale = 1; //cfg->Float("preScale"); -- do not remove preScale yet!
  mScale = mZoom * preScale;
  timerPeriod = cfg->Int("timerPeriod", 50);
  TOUCH_MIN_ZOOM_POINTER_DIST = cfg->Float("touchMinZoomPtrDist", 150);
  TOUCH_MIN_POINTER_DIST = cfg->Float("touchMinPtrDist", 40);
  scribbleInput->loadConfig();
}

void ScribbleView::doResizeEvent(const Rect& newsize)
{
  screenRect = newsize.toSize();
  viewportRect = screenToDim(screenRect.toSize());

  doCancelAction();
  pageSizeChanged();
  doRefresh();
}

// should be called for content or screen size change - we assume min/maxOriginX/Y have already been updated
void ScribbleView::pageSizeChanged()
{
  // ensure that position is still valid
  doPan(0,0);
  Dim scrpos = maxOriginY > minOriginY ? (maxOriginY - rawyoffset)/(maxOriginY - minOriginY) : -1;
  if(widget)
    widget->setScrollPosition(scrpos, viewportRect.height()/(viewportRect.height() + maxOriginY - minOriginY));
}

bool ScribbleView::doTimerEvent(Timestamp)
{
  //bool needrefresh = false;
  if(flingV.x != 0 || flingV.y != 0) {
    // stop kinetic scrolling if we've hit a limit
    // TODO: can we move this into doPan?
    //Dim totalxoffset = xorigin + panxoffset;
    //Dim totalyoffset = yorigin + panyoffset;
    bool xlimit = rawxoffset <= minOriginX || rawxoffset >= maxOriginX;
    bool ylimit = rawyoffset <= minOriginY || rawyoffset >= maxOriginY;
    flingV = Point(xlimit ? 0 : flingV.x, ylimit ? 0 : flingV.y);
    doKineticScroll();
    //needrefresh = true;
    doRefresh();
  }
  return flingV.x != 0 || flingV.y != 0;
}

void ScribbleView::doCancelAction(bool refresh)
{
  // cancel kinetic scrolling
  cancelScrolling();
}

// pos is in Dim space - move to (0,0) in screen space
void ScribbleView::setCornerPos(Point pos)
{
  Point screenpos = dimToScreen(pos);
  doPan(-screenpos.x, -screenpos.y);
}

void ScribbleView::setCenterPos(Point pos)
{
  Point screenpos = dimToScreen(pos);
  Point ul = dimToScreen(Point(-10,-10));
  Dim dx = MIN(-ul.x, Dim(0.5)*getViewWidth() - screenpos.x);
  Dim dy = MIN(-ul.y, Dim(0.5)*getViewHeight() - screenpos.y);
  doPan(dx, dy);
}

// pan to place pos.y at top of viewport; only pan x position if necessary
void ScribbleView::setVisiblePos(Point pos)
{
  Point screenpos = dimToScreen(pos);
  if(screenpos.x > 0 && screenpos.x < getViewWidth()/2)
    screenpos.x = 0;
  doPan(-screenpos.x, -screenpos.y);
}

// set a new zoom value
void ScribbleView::setZoom(Dim newZoom)
{
  mZoom = MIN(Dim(cfg->Float("MAX_ZOOM")), MAX(Dim(cfg->Float("MIN_ZOOM")), newZoom));
  mScale = mZoom * preScale;
  viewportRect = screenToDim(screenRect.toSize()); /// imgPaint->getSize());
  pageSizeChanged();
}

// change zoom by scale factor s, centered at point px, py
void ScribbleView::zoomBy(Dim s, Dim px, Dim py)
{
  zoomTo(mZoom*s, px, py);
}

// set new zoom value, centered at point px, py
void ScribbleView::zoomTo(Dim newZoom, Dim px, Dim py)
{
  ViewChange change(this);
  Point p0 = screenToDim(Point(px, py));
  setZoom(newZoom);
  // change origin so that screen point (px, py) corresponds to
  //  same canvas point as before zoom change
  Point p1 = dimToScreen(p0);
  doPan(px - p1.x, py - p1.y);
}

void ScribbleView::zoomIn()
{
  ViewChange change(this);
  if(mZoom != zoomSteps[zoomStepsIdx])
    roundZoom(getViewWidth()/2, getViewHeight()/2);
  if(zoomStepsIdx < NUM_ZOOM_STEPS-1)
    zoomTo(zoomSteps[++zoomStepsIdx], getViewWidth()/2, getViewHeight()/2);
}

void ScribbleView::zoomOut()
{
  ViewChange change(this);
  if(mZoom != zoomSteps[zoomStepsIdx])
    roundZoom(getViewWidth()/2, getViewHeight()/2);
  if(zoomStepsIdx > 0)
    zoomTo(zoomSteps[--zoomStepsIdx], getViewWidth()/2, getViewHeight()/2);
}

void ScribbleView::resetZoom()
{
  zoomStepsIdx = DEFAULT_ZOOM_IDX;
  zoomTo(zoomSteps[zoomStepsIdx], getViewWidth()/2, getViewHeight()/2);
}

int ScribbleView::nearestZoomStep(Dim zoom) const
{
  int idx = 0;
  if(zoom <= zoomSteps[0])
    idx = 0;
  else if(zoom >= zoomSteps[NUM_ZOOM_STEPS-1])
    idx = NUM_ZOOM_STEPS-1;
  else {
    for(unsigned int ii = 1; ii < NUM_ZOOM_STEPS; ++ii) {
      if(zoomSteps[ii-1] <= zoom && zoom < zoomSteps[ii]) {
        idx = (zoom/zoomSteps[ii-1] < zoomSteps[ii]/zoom) ? ii-1 : ii;
        break;
      }
    }
  }
  return idx;
}

void ScribbleView::roundZoom(Dim px, Dim py)
{
  // round current zoom to nearest step
  zoomStepsIdx = nearestZoomStep(mZoom);
  if(zoomSteps[zoomStepsIdx] != mZoom)
    zoomTo(zoomSteps[zoomStepsIdx], px, py);
}

void ScribbleView::showFitHint(bool show)
{
  fitHintShown = show;
  if(widget)
    widget->showFitToast(show);
}

// viewport is independent of pan offsets
//Rect ScribbleView::imageToDim(const Rect& r) const
//{
//  return Rect::ltrb((r.left - xorigin)/mScale, (r.top - yorigin)/mScale,
//      (r.right - xorigin)/mScale, (r.bottom - yorigin)/mScale);
//}
//
//Rect ScribbleView::dimToImage(const Rect& r) const
//{
//  return Rect::ltrb(r.left*mScale + xorigin, r.top*mScale + yorigin,
//      r.right*mScale + xorigin, r.bottom*mScale + yorigin);
//}

Point ScribbleView::screenToDim(const Point& p) const
{
  return Point((p.x - xorigin - panxoffset)/mScale, (p.y - yorigin - panyoffset)/mScale);
}

Rect ScribbleView::screenToDim(const Rect& r) const
{
  return Rect::ltrb((r.left - xorigin - panxoffset)/mScale, (r.top - yorigin - panyoffset)/mScale,
      (r.right - xorigin - panxoffset)/mScale, (r.bottom - yorigin - panyoffset)/mScale);
}

Point ScribbleView::dimToScreen(const Point& p) const
{
  return Point(p.x*mScale + xorigin + panxoffset, p.y*mScale + yorigin + panyoffset);
}

Rect ScribbleView::dimToScreen(const Rect& r) const
{
  return Rect::ltrb(r.left*mScale + xorigin + panxoffset, r.top*mScale + yorigin + panyoffset,
      r.right*mScale + xorigin + panxoffset, r.bottom*mScale + yorigin + panyoffset);
}

Point ScribbleView::screenToGlobal(const Point& p) const
{
  return p + screenOrigin;
}

Point ScribbleView::globalToScreen(const Point& p) const
{
  return p - screenOrigin;
}

bool ScribbleView::isVisible(const Rect& r) const
{
  return r.overlaps(screenToDim(screenRect));
}

void ScribbleView::reqRepaint()
{
  if(!dirtyRectDim.isValid() && !dirtyRectScreen.isValid() && !layerPanned && !overlayDirtyScreen.isValid())
    return;
  Rect dirty = dirtyRectDim;
  dirty.rectIntersect(viewportRect);
  dirtyRectScreen.rectUnion(dimToScreen(dirty));
  // rectToQRect fails badly if Rect dimensions exceed int limits
  dirtyRectScreen.rectIntersect(screenRect);

  if(widget)
    widget->node->setDirty(SvgNode::PIXELS_DIRTY);
}

Rect ScribbleView::pendingRepaint() const
{
  // after a pan the whole view is repainted (the canvas layer is shifted, not redrawn), as ScribbleWidget does
  if(layerPanned)
    return screenRect;
  Rect dirty = dirtyRectScreen;
  if(dirtyRectDim.isValid())
    dirty.rectUnion(dimToScreen(Rect(dirtyRectDim).rectIntersect(viewportRect)));
  if(overlayDirtyScreen.isValid())
    dirty.rectUnion(overlayDirtyScreen);
  return dirty.isValid() ? dirty.rectIntersect(screenRect) : Rect();
}

void ScribbleView::repaintAll(bool imagedirty)
{
  if(imagedirty)
    dirtyRectDim = viewportRect;
  dirtyRectScreen = screenRect;
}

void ScribbleView::scrollFrac(Dim dx, Dim dy)
{
  scrollBy(int(dx*(maxOriginX - minOriginX) + 0.5), int(dy*(maxOriginY - minOriginY) + 0.5));
}

Dim ScribbleView::getScrollPosition(Dim* extent)
{
  if(extent)
    *extent = viewportRect.height()/(viewportRect.height() + maxOriginY - minOriginY);
  return maxOriginY > minOriginY ? (maxOriginY - rawyoffset)/(maxOriginY - minOriginY) : -1;
}

Point ScribbleView::getScrollFrac()
{
  Dim scrollx = maxOriginX > minOriginX ? (panxoffset + xorigin)/(maxOriginX - minOriginX) : 0;
  Dim scrolly = maxOriginY > minOriginY ? (panyoffset + yorigin)/(maxOriginY - minOriginY) : 0;
  return Point(scrollx, scrolly);
}

void ScribbleView::scrollBy(int dx, int dy)
{
  if(!panning) {
    doPan(dx, dy);
    doRefresh();
  }
}

void ScribbleView::doPan(Dim dx, Dim dy)
{
  // note we're assuming xorigin, yorigin == 0
  rawxoffset = std::max(minOriginX, std::min(rawxoffset + dx, maxOriginX));
  rawyoffset = std::max(minOriginY, std::min(rawyoffset + dy, maxOriginY));
  if(quantize(rawxoffset, unitsPerPx) == panxoffset && quantize(rawyoffset, unitsPerPx) == panyoffset)
    return;
  // The canvas layer moves with the view (prepareLayer() shifts it and draws only the strip uncovered), so
  //  instead of dirtying the whole screen: what was already dirty is kept in Dim coordinates - its screen
  //  position is about to change - and layerPanned asks the GUI for a full repaint (ScribbleWidget::dirtyRect)
  if(dirtyRectScreen.isValid())
    layerDirtyDim.rectUnion(screenToDim(Rect(dirtyRectScreen).rectIntersect(screenRect)));
  panxoffset = quantize(rawxoffset, unitsPerPx);  //totalxoffset - xorigin;
  panyoffset = quantize(rawyoffset, unitsPerPx);  //totalyoffset - yorigin;
  dirtyRectScreen = Rect();
  layerPanned = true;
  viewportRect = screenToDim(screenRect.toSize());
  // note that we use rawyoffset here since panyoffset could be slightly out of range
  Dim scrpos = maxOriginY > minOriginY ? (maxOriginY - rawyoffset)/(maxOriginY - minOriginY) : -1;

  if(widget) {
    widget->showScroller();
    widget->setScrollPosition(scrpos, viewportRect.height()/(viewportRect.height() + maxOriginY - minOriginY));
  }
}

// pan/zoom and kinetic scrolling - moved back here from ScribbleInput

Dim ScribbleView::pointerDist(const std::vector<InputPoint>& points)
{
  Dim dx = points[0].x - points[1].x;
  Dim dy = points[0].y - points[1].y;
  return sqrt(dx*dx + dy*dy);
}

void ScribbleView::panZoomStart(const InputEvent& event)
{
  // ScribbleInput has just called cancelScrolling() for this press, which keeps the velocity it stopped
  panStoppedFling = prevFlingV.x != 0 || prevFlingV.y != 0;
  pinchZooming = false;
  initPanOrigin = screenToDim(Point(0,0));
  initPanZoom = mZoom;
  currPanLength = 0;
  prevPointerDist = 0;
  maxPointerDist = 0;
  panZoomMove(event, 0, event.points.size());
}

void ScribbleView::panZoomMove(const InputEvent& event, int prevpoints, int nextpoints)
{
  int npoints = event.points.size();
  Point com = event.com;
  if(prevpoints < npoints) {
    if(npoints > 1) {
      prevPointerDist = pointerDist(event.points);
      if(scribbleInput->singleTouchMode != INPUTMODE_PAN && prevPointerDist < TOUCH_MIN_ZOOM_POINTER_DIST)
        prevPointerDist = 0;
    }
    prevPointerCOM = com;
    prevInput.clear();
    prevInput.push_front(InputPoint(INPUTEVENT_PRESS, com.x, com.y, 0));
    prevPointerTime = event.t;
    initPointerTime = prevPointerTime;
    return;
  }
  // reject touches starting near edge (making sure not to block pan from edge events!)
  Rect touchacceptrect = Rect(screenRect).pad(
      -MIN(screenRect.width()*TOUCH_REJECT_FRAC, preScale*TOUCH_REJECT_PIX),
      -MIN(screenRect.height()*TOUCH_REJECT_FRAC, preScale*TOUCH_REJECT_PIX));
  // if we started inside touch accept region, currPanLength will be > 0; we check
  // ... actually, let's not reject single touch input anywhere in screen
  //|| (scribbleInput->singleTouchMode == INPUTMODE_PAN && event.source == INPUTSOURCE_TOUCH))
  if(currPanLength == 0 && npoints > 1 && !touchacceptrect.contains(prevPointerCOM))
    return;

  if(npoints >= 2 && nextpoints < 2) {
    ViewChange change(this);
    pinchZooming = false;
    showFitHint(false);
    if(mZoom != initPanZoom)
      roundZoom(prevPointerCOM.x, prevPointerCOM.y);
    //initPanZoom = mZoom;'
    prevPointerCOM = com;
    return;
  }

  const Dim TOUCH_TOLERANCE = 0.5*unitsPerPx;  // 0.5 px
  if(npoints > 1 && scribbleInput->multiTouchMode == INPUTMODE_ZOOM && prevPointerDist > 0) {
    Dim newPointerDist = pointerDist(event.points);
    maxPointerDist = std::max(maxPointerDist, newPointerDist);
    if(newPointerDist < preScale*TOUCH_MIN_POINTER_DIST
        || newPointerDist / prevPointerDist < 0.5 || newPointerDist / prevPointerDist > 2) {
      scribbleInput->cancelAction();
      return;
    }
    if(ABS(newPointerDist - prevPointerDist) >= TOUCH_TOLERANCE) {
      pinchZooming = true;  // before the first step: what it holds back must not run for that one either
      zoomBy(newPointerDist / prevPointerDist, com.x, com.y);
      prevPointerDist = newPointerDist;
      // while the fingers are still down: "Fit" if letting go here would snap to fit width
      showFitHint(nearFitWidth());
    }
  }
  // don't call this fn unless you want to pan!
  Dim dx = com.x - prevPointerCOM.x;
  Dim dy = com.y - prevPointerCOM.y;
  if(ABS(dx) >= TOUCH_TOLERANCE || ABS(dy) >= TOUCH_TOLERANCE) {
    doPan(dx, dy);
    currPanLength += sqrt(dx*dx + dy*dy);
    Dim dt = (Dim)0.001 * (Dim)(event.t - prevPointerTime);  // milliseconds to seconds
    // save point if it isn't too soon after prev point
    if(dt > MIN_INPUT_DT) {
      while(prevInput.size() >= MAX_PREV_INPUT)
        prevInput.pop_back();
      //SCRIBBLE_LOG("Saved point: %.3f, %.3f, dt = %f", com.x, com.y, dt);
      // hack: we're storing dt in pressure
      prevInput.push_front(InputPoint(INPUTEVENT_MOVE, com.x, com.y, dt));
      prevPointerTime = event.t;
    }
    prevPointerCOM = com;
  }
}

void ScribbleView::panZoomFinish(const InputEvent& event)
{
  pinchZooming = false;
  showFitHint(false);
  // any zooming prevents clicking or kinetic scroll
  if(mZoom != initPanZoom) {
    ViewChange change(this);
    roundZoom(prevPointerCOM.x, prevPointerCOM.y);
    return;
  }
  // this prevents attempted zooming when at zoom limits from triggering kinetic scroll
  if(maxPointerDist > TOUCH_MIN_ZOOM_POINTER_DIST)
    return;
  if(event.modemod & MODEMOD_CLICK) {
    // undo the little bit of panning
    setCornerPos(initPanOrigin);
    if(event.source == INPUTSOURCE_TOUCH && doTouchButton(prevPointerCOM))
      scribbleInput->lastClickTime = 0;  // not half of a double click
    else if(event.modemod & MODEMOD_DBLCLICK)
      doDblClickAction(prevPointerCOM);
    else if(doClickAction(prevPointerCOM)
        || (event.source == INPUTSOURCE_TOUCH && doTouchTap(prevPointerCOM))) {
      // if click was accepted, don't use for potential double click
      //lastClickPos = Point();
      scribbleInput->lastClickTime = 0;  // bit of a hack now that click handling lives in ScribbleInput
    }
  }
  else if(prevInput.size() > 1 && FLING_MIN_V > 0 && currPanLength > TOUCH_MIN_POINTER_DIST) {
    // include time between last move event and release event in dt
    Dim dt = Dim(0.001) * Dim(event.t - prevPointerTime);
    auto ii = prevInput.begin();
    for(; ii+1 != prevInput.end() && dt < FLING_AVG_TIME; ++ii)
      dt += ii->pressure;  // we're storing dt in pressure
    // if gesture duration is less than FLING_AVG_TIME, it is ignored
    // minimum time requirement together with min velocity req gives us a minimum gesture distance req!
    //if(ii != prevInput.end()) {
      Dim velx = (prevInput.front().x - ii->x)/dt;
      Dim vely = (prevInput.front().y - ii->y)/dt;
      // only fling along one axis (zero the smaller component of flingV); not sure about this
      if(ABS(velx) < ABS(vely))
        velx = 0;
      else
        vely = 0;
      Dim minflinginitv = FLING_MIN_V + FLING_DECEL;
      if(velx*velx + vely*vely >= minflinginitv*minflinginitv) {
        flingV = Point(velx, vely);
        if(dot(flingV, prevFlingV) > 0)  // only add previous velocity if in same direction!
          flingV += prevFlingV;
        prevFlingV = Point(0, 0);
        if(widget)
          widget->startTimer(timerPeriod);
      }
    //}
  }
}

void ScribbleView::panZoomCancel()
{
  ViewChange change(this);
  pinchZooming = false;
  showFitHint(false);
  if(mZoom != initPanZoom)
    setZoom(initPanZoom);
  setCornerPos(initPanOrigin);
}

void ScribbleView::doKineticScroll()
{
  // fling gesture scrolling
  if(flingV.x != 0 || flingV.y != 0) {
    //SCRIBBLE_LOG("flingV: %f, %f", flingV.x, flingV.y);
    doPan(flingV.x * (timerPeriod/1000), flingV.y * (timerPeriod/1000));
    // alternative deceleration curve
    //Dim v2 = flingV.x*flingV.x + flingV.y*flingV.y;
    //Dim newv = sqrt(v2 - flingEnergyLoss);
    Dim v = flingV.dist();
    Dim newv = (1 - FLING_DRAG)*v - FLING_DECEL*(timerPeriod/33);  // FLING_DECEL was set for 30 fps default
    if(newv > FLING_MIN_V) {
      Dim s = newv/v;
      flingV.x *= s;
      flingV.y *= s;
    }
    else
      flingV = Point(0,0);
  }
}

// cancel kinetic scrolling
void ScribbleView::cancelScrolling()
{
  prevFlingV = flingV;
  flingV = Point(0, 0);
}

// drawing stuff

/*
void ScribbleView::scrollImage()
{
  if(panxoffset < -2*IMAGEBUFFER_BORDER || panxoffset > 0) {
    int imagedx = panxoffset + IMAGEBUFFER_BORDER;
    //imgPaint.scroll(imagedx, 0);
    imgPaint->drawImage(Rect::ltwh(imagedx, 0, contentImage->width, contentImage->height), *contentImage);
    xorigin += imagedx;
    panxoffset -= imagedx;
    Rect newViewportRect = imageToDim(imgPaint->getSize());
    Rect dirtyX = newViewportRect;
    if(imagedx < 0)
      dirtyX.left = viewportRect.right;
    else if(imagedx > 0)
      dirtyX.right = viewportRect.left;
    viewportRect = newViewportRect;
    //willupdate = dirtyX.overlaps(screenToDim(srect));
    //emit paintImg(dirtyX, willupdate ? srect : Rect());
    updateImage(dirtyX);
  }
  if(panyoffset < -2*IMAGEBUFFER_BORDER || panyoffset > 0) {
    int imagedy = panyoffset + IMAGEBUFFER_BORDER;
    //imgPaint.scroll(0, imagedy);
    imgPaint->drawImage(Rect::ltwh(0, imagedy, contentImage->width, contentImage->height), *contentImage);
    yorigin += imagedy;
    panyoffset -= imagedy;
    Rect newViewportRect = imageToDim(imgPaint->getSize());
    Rect dirtyY = newViewportRect;
    if(imagedy < 0)
      dirtyY.top = viewportRect.bottom;
    else if(imagedy > 0)
      dirtyY.bottom = viewportRect.top;
    viewportRect = newViewportRect;
    //willupdate = dirtyY.overlaps(screenToDim(srect));
    //emit paintImg(dirtyY, willupdate ? srect : Rect());
    updateImage(dirtyY);
  }
}

void ScribbleView::updateImage(Rect dirty)
{
  dirty.rectIntersect(viewportRect);
  if(!dirty.isValid())
    return;
  // NOTE: currently, calling reset() after beginFrame() will incorrectly clear -y scale needed
  //imgPaint->reset();
  imgPaint->beginFrame();

  // with OpenGL, have to draw entire orignal image, then draw on top of it
  imgPaint->drawImage(Rect::wh(contentImage->width, contentImage->height), *contentImage);

  imgPaint->translate(xorigin, yorigin);
  imgPaint->scale(mScale, mScale);
  imgPaint->setClipRect(dirty);
  // ensure that dirty rect is bigger than clip rect
  dirty = dirty.pad(1/mScale);
  drawImage(imgPaint, dirty);
#ifdef DEBUG_RENDERING
  // draw dirty rect for testing
  //imgPaint.fillRect(dirty, Painter::setAlpha(Painter::GREEN, 0x3F));
  SCRIBBLE_LOG("Rendering image (Dim LTRB): %.3f %.3f %.3f %.3f", dirty.left, dirty.top, dirty.right, dirty.bottom);
#endif
  imgPaint->endFrame();
}
*/

// Drawing overview:
// 1. strokes are drawn to image (contained in imgPaint Painter); only dirty region (as determined from currPage->getDirty())
//   and any regions not previously included in image are redrawn by passing dirty rect to Layer::qtDraw.
//  - viewportRect is region of Dim space covered by image (not the visible screen region!)
// 2. image is drawn to screen, clipped by dirty screen region (set by update() calls and determined from QPaintEvent::rect())
//  - clipping rect for screen is not implemented for skia ... because of how double buffering mechanism works, it may
//   not actually be any faster (we're drawing to an old buffer ... last buffer is being used by compositor)
// 3. selection "background" highlighting (semi-transparent) is drawn direcly to screen, clipped by screen dirty rect
// 4. current stroke is drawn directly to screen
// To force a complete redraw, delete image
// Debugging steps:
// 1. First try switching drawImage to repaint entire screen in paintEvent
// 2. Then try not using dirty rect in updateImage

bool ScribbleView::isShown() const
{
  if(!widget || !widget->window())
    return false;
  for(const SvgNode* n = widget->node; n; n = n->parent()) {
    if(n->displayMode() == SvgNode::NoneMode)
      return false;
  }
  const auto& wins = widget->window()->gui()->windows;
  return std::find(wins.begin(), wins.end(), widget->window()) != wins.end();
}

void ScribbleView::beginDeferImages(Painter* p)
{
  p->deferImageDecode = deferImages && !testDirectPaint;
  p->deferredImages = 0;
}

void ScribbleView::endDeferImages(Painter* p)
{
  if(p->deferredImages > 0)
    imagesPending = true;
  p->deferImageDecode = false;
  p->deferredImages = 0;
}

void ScribbleView::imagesDecoded()
{
  for(ScribbleView* view : allViews) {
    if(!view->imagesPending)
      continue;
    view->imagesPending = false;
    view->repaintAll(true);
    view->reqRepaint();
  }
}

void ScribbleView::prepareLayers(Painter* p, const Rect& guiDirty, const std::vector<const ScribbleView*>* only)
{
  ++guiFrame;
  // SUMI_NO_CANVAS_LAYER=1: draw every view directly, as before the layer existed (for A/B comparisons)
  static const bool disabled = getenv("SUMI_NO_CANVAS_LAYER") && atoi(getenv("SUMI_NO_CANVAS_LAYER")) > 0;
  if(disabled || testDirectPaint)
    return;
  for(ScribbleView* view : allViews) {
    const bool inFrame = !only || std::find(only->begin(), only->end(), view) != only->end();
    if(!inFrame && view->isShown())
      continue;
    if(view->layer && !view->isShown()) {
      view->layer.reset();  // e.g. a hidden tab's view: free the memory, it is redrawn in full when shown
      view->layerValid = false;
      view->resetFloat();
    }
    else if(view->usesCanvasLayer())
      view->prepareLayer(p, guiDirty);
  }
}

// Retained canvas layer: drawImage() output, kept from frame to frame in a texture (GL) or pixel buffer (SW)
//  the size of the view in device pixels.  Panning used to redraw every visible stroke each frame; now the
//  layer is shifted by the pan - always whole device pixels, since doPan() quantizes the offsets to
//  unitsPerPx - and only the uncovered strip is drawn, plus whatever content was dirtied.  doPaintEvent()
//  then draws the layer 1:1 and the drawScreen() overlays on top, which are never part of the layer.
// Invalidation: dirtyRectDim and dirtyRectScreen are the only ways content changes reach the view (the
//  GUI only knows ScribbleWidget::dirtyRect()), and both are drawn into the layer here, or folded into
//  layerDirtyDim by a frame that does not use the layer; a pan folds the pending screen dirty rect into
//  layerDirtyDim before the offsets change.  See docs/agent/canvas-layer.md.  Zoom, a new size or position,
//  and a different night mode map (pointer or generation) redraw the whole layer.  Anything unexpected -
//  the painter transform at paint time not matching, a view painted that was not prepared - falls back to
//  drawing directly, as before, and redraws the whole layer the next time.
void ScribbleView::prepareLayer(Painter* p, const Rect& guiDirty)
{
  if(!widget || paintStable < 1 || paintScreenRect != screenRect || paintXf.isRotating())
    return;
  Rect devRect = paintXf.mapRect(screenRect);
  // only a view the frame will repaint: its device rect against the frame's dirty rect (window coords)
  Rect guiDev = Rect(guiDirty).scale(1/unitsPerPx);
  if(!guiDev.intersects(Rect(devRect).pad(4)))
    return;
  // Only a pure pan is drawn through the layer.  Any other frame - a pen stroke, eraser, zoom - is drawn
  //  directly, as before: the layer would cost a second nanovg frame and the composite for nothing saved.
  //  Its changes are kept in Dim coordinates and drawn into the layer by the next pan (a zoom makes that
  //  a full redraw anyway, via mScale).
  auto deferToNextPan = [this](){
    if(dirtyRectDim.isValid())
      layerDirtyDim.rectUnion(dirtyRectDim);
    if(dirtyRectScreen.isValid())
      layerDirtyDim.rectUnion(screenToDim(Rect(dirtyRectScreen).rectIntersect(screenRect)));
    layerDeferredFrame = guiFrame;
  };
  // ... except while float content is moved (a dragged selection): the canvas layer is drawn without it,
  //  and the frame is only the two layers composited, plus whatever else changed
  const bool floating = floatWanted();
  if(!floating && (!layerPanned || mScale != paintedScale)) {
    deferToNextPan();
    return;
  }
  int lx = int(std::floor(devRect.left + 0.001)), ly = int(std::floor(devRect.top + 0.001));
  int lw = int(std::ceil(devRect.right - 0.001)) - lx, lh = int(std::ceil(devRect.bottom - 0.001)) - ly;
  // A pan that moves the view far since the last frame (a jump, a page scroll) is drawn directly too: little
  //  of the layer survives, and the composite is not free - on GL a textured quad, but nanovg_sw blends
  //  the image pixel by pixel, which costs about as much as drawing sparse content.  (Measured: SW gains
  //  from small steps - 16 px per frame, -91% - and loses on thirds of the view, so SW takes a quarter.)
  Dim maxStep = p->usesGPU() ? 0.5 : 0.25;
  if(!floating && (std::abs(panxoffset - paintedPanX)*paintXf.xscale() > maxStep*lw
      || std::abs(panyoffset - paintedPanY)*paintXf.yscale() > maxStep*lh)) {
    deferToNextPan();
    return;
  }
  if(!layer)
    layer.reset(new CanvasLayer);
  bool fresh = layer->resize(lw, lh) || !layerValid;
  if(!layer->isValid()) {
    layer.reset();
    layerValid = false;
    return;
  }
  Transform2D xf = paintXf;
  xf.translate(-lx, -ly);
  const ColorMap* cmap = viewColorMap();
  int ckey = cmap ? cmap->imageKey() : 0;
  if(xf != layerXf || mScale != layerScale || xorigin != layerXorigin || yorigin != layerYorigin
      || cmap != layerColorMap || ckey != layerColorKey)
    fresh = true;
  // pan since the layer was drawn, in device pixels - whole pixels unless something unexpected happened
  Dim fdx = (panxoffset - layerPanX)*xf.xscale(), fdy = (panyoffset - layerPanY)*xf.yscale();
  int dx = int(std::lround(fdx)), dy = int(std::lround(fdy));
  if(std::abs(fdx - dx) > 0.01 || std::abs(fdy - dy) > 0.01 || std::abs(dx) >= lw || std::abs(dy) >= lh)
    fresh = true;

  // A layer that has to be drawn in full saves nothing this frame - a jump (go to page) is often a single
  //  pan - so the first such pan is drawn directly and the layer is built by the next one
  if(fresh && !layerBuildNext && !floating) {
    layerBuildNext = true;
    layerValid = false;
    layerDirtyDim = Rect();
    layerDeferredFrame = guiFrame;
    return;
  }
  layerBuildNext = false;
  Rect full = Rect::wh(lw, lh);
  std::vector<Rect> rects;
  if(fresh)
    rects.push_back(full);
  else {
    if(dx != 0 || dy != 0) {
      layer->shift(dx, dy);
      if(dx > 0) rects.push_back(Rect::ltrb(0, 0, dx, lh));
      else if(dx < 0) rects.push_back(Rect::ltrb(lw + dx, 0, lw, lh));
      if(dy > 0) rects.push_back(Rect::ltrb(0, 0, lw, dy));
      else if(dy < 0) rects.push_back(Rect::ltrb(0, lh + dy, lw, lh));
    }
    Rect view = screenToDim(screenRect);
    Rect dirtyDim = Rect(layerDirtyDim).rectIntersect(view);
    dirtyDim.rectUnion(Rect(dirtyRectDim).rectIntersect(view));
    Rect dirtyScr = dirtyDim.isValid() ? dimToScreen(dirtyDim) : Rect();
    dirtyScr.rectUnion(Rect(dirtyRectScreen).rectIntersect(screenRect));
    if(dirtyScr.isValid()) {
      // as the GUI does, pad by a unit, then out to whole pixels
      Rect r = xf.mapRect(dirtyScr.pad(1));
      r = Rect::ltrb(std::floor(r.left), std::floor(r.top), std::ceil(r.right), std::ceil(r.bottom));
      r.rectIntersect(full);
      if(r.isValid() && r.width() > 0 && r.height() > 0)
        rects.push_back(r);
    }
  }

  Transform2D layerToScreen = xf.inverse();
  beginDeferImages(p);
  layer->render(p, rects, [&](Painter* lp, const Rect& r){
    lp->setTransform(xf);
    lp->translate(xorigin + panxoffset, yorigin + panyoffset);
    lp->scale(mScale, mScale);
    lp->setsRGBAdjAlpha(false);  // as ScribbleWidget::draw() sets it for the view
    lp->setColorMap(cmap);
    // the dirty rect passed down must be larger than the clip, as in doPaintEvent(): by 2 pixels, since
    //  nanovg_sw's integer bounds are inclusive and it paints a row or column past the clip - with a
    //  tighter dirty rect, the page fill would land there without the (culled) rule lines on top
    drawingLayerContent = floating;
    drawImage(lp, screenToDim(layerToScreen.mapRect(Rect(r).pad(2))));
    drawingLayerContent = false;
  });
  endDeferImages(p);

  layerValid = true;
  layerFrame = guiFrame;
  layerDevXf = paintXf;
  layerXf = xf;
  layerX = lx;
  layerY = ly;
  layerInner = Rect::ltrb(std::ceil(devRect.left - 0.001), std::ceil(devRect.top - 0.001),
      std::floor(devRect.right + 0.001), std::floor(devRect.bottom + 0.001));
  layerPanX = panxoffset;
  layerPanY = panyoffset;
  layerScale = mScale;
  layerXorigin = xorigin;
  layerYorigin = yorigin;
  layerColorMap = cmap;
  layerColorKey = ckey;
  layerDirtyDim = Rect();
  // without the float layer, the canvas layer lacks the float content: draw this frame directly
  if(floating && !prepareFloat(p))
    layerFrame = 0;
}

void ScribbleView::resetFloat(bool keep)
{
  floatValid = false;
  if(!keep)
    floatLayer.reset();
}

// Float layer: the float content (floatBoundsDim(), drawFloat()) drawn once, at the canvas layer's
//  transform, into a transparent layer covering its device bbox - clipped to the view plus half the view's
//  size around it, so a selection much bigger than the view does not need a huge texture - and then only
//  moved: composited each frame at the device pixel offset the content has moved by since (rounded, so
//  it stays sharp; the exact position is drawn on release).  Drawn again when that offset would expose a
//  part the layer does not cover, or zoom, painter transform or night mode map change.
bool ScribbleView::prepareFloat(Painter* p)
{
  static constexpr int FLOAT_PAD = 3;  // device px around the content's bounds, for antialiasing
  const ColorMap* cmap = viewColorMap();
  int ckey = cmap ? cmap->imageKey() : 0;
  Rect devView = paintXf.mapRect(screenRect);
  Rect bounds = floatBoundsDim();
  Rect devBounds = bounds.isValid() ? paintXf.mapRect(dimToScreen(bounds)).pad(FLOAT_PAD) : Rect();
  // what has to be covered: the content, give or take the rounding of the offset (< 1 px of the pad)
  Rect needed = bounds.isValid() ? paintXf.mapRect(dimToScreen(bounds)).pad(1) : Rect();
  needed.rectIntersect(Rect(devView).pad(1));
  Point anchor = paintXf.map(dimToScreen(floatOffsetDim()));
  if(floatValid && floatLayer && paintXf == floatXf && mScale == floatScale && cmap == floatColorMap
      && ckey == floatColorKey) {
    int dx = int(std::lround(anchor.x - floatAnchor.x)), dy = int(std::lround(anchor.y - floatAnchor.y));
    Rect covered = floatEmpty ? Rect() : Rect::ltwh(floatX + dx, floatY + dy, floatLayer->width, floatLayer->height);
    if(!needed.isValid() || needed.width() <= 0 || needed.height() <= 0 || covered.contains(needed)) {
      floatCompX = floatX + dx;
      floatCompY = floatY + dy;
      floatEmpty = floatEmpty || !needed.isValid() || needed.width() <= 0 || needed.height() <= 0;
      floatFrame = guiFrame;
      return true;
    }
  }
  floatValid = true;
  floatXf = paintXf;
  floatScale = mScale;
  floatColorMap = cmap;
  floatColorKey = ckey;
  floatAnchor = anchor;
  floatFrame = guiFrame;
  Rect area = Rect(devBounds).rectIntersect(Rect(devView).pad(devView.width()/2, devView.height()/2));
  int lx = 0, ly = 0, lw = 0, lh = 0;
  if(area.isValid()) {
    lx = int(std::floor(area.left));  ly = int(std::floor(area.top));
    lw = int(std::ceil(area.right)) - lx;  lh = int(std::ceil(area.bottom)) - ly;
  }
  floatEmpty = lw <= 0 || lh <= 0;
  if(floatEmpty) {
    floatLayer.reset();  // nothing of it is anywhere near the view
    return true;
  }
  if(!floatLayer)
    floatLayer.reset(new CanvasLayer(true));
  floatLayer->resize(lw, lh);
  if(!floatLayer->isValid()) {
    floatLayer.reset();
    floatValid = false;
    return false;
  }
  floatX = floatCompX = lx;
  floatY = floatCompY = ly;
  Transform2D xf = paintXf;
  xf.translate(-lx, -ly);
  floatLayer->render(p, {Rect::wh(lw, lh)}, [&](Painter* lp, const Rect& r){
    lp->setTransform(xf);
    lp->translate(xorigin + panxoffset, yorigin + panyoffset);
    lp->scale(mScale, mScale);
    lp->setsRGBAdjAlpha(false);
    lp->setColorMap(cmap);
    drawFloat(lp);
  });
  return true;
}

void ScribbleView::doPaintEvent(Painter* painter, const Rect& dirty)
{
  dirtyRectDim = Rect();
  dirtyRectScreen = dirty.isValid() ? Rect(dirty).rectIntersect(screenRect) : screenRect;
  //painter->clipRect(screenRect);  -- this is done by ScribbleWidget
  const ColorMap* colorMap = viewColorMap();
  Transform2D xf = painter->getTransform();
  beginDeferImages(painter);
  if(!testDirectPaint && layer && layerValid && layerFrame == guiFrame && xf == layerDevXf && colorMap == layerColorMap) {
    // The layer is composited only over device pixels wholly inside the view.  Where an edge falls inside
    //  a pixel (fractional paintScale), the band of partial pixels is drawn directly: the direct path's
    //  unantialiased background stops partway and leaves what is under the view there, which a
    //  composited layer pixel would not match.  Each band reaches outside the view, so on that side only
    //  the widget's own clip applies, as when drawing directly.  (nanovg_sw also bleeds a row past the
    //  widget clip when drawing directly, depending on float rounding; that is outside the view.)
    Rect outer = Rect::ltwh(layerX, layerY, layer->width, layer->height);
    Rect inner = layerInner;
    painter->save();
    painter->setTransform(Transform2D());
    painter->clipRect(inner);
    layer->composite(painter, layerX, layerY);
    painter->restore();
    const Dim m = 4;
    Rect strips[4] = { Rect::ltrb(outer.left - m, outer.top - m, outer.right + m, inner.top),
        Rect::ltrb(outer.left - m, inner.bottom, outer.right + m, outer.bottom + m),
        Rect::ltrb(outer.left - m, inner.top, inner.left, inner.bottom),
        Rect::ltrb(inner.right, inner.top, outer.right + m, inner.bottom) };
    Rect dirtyDev = xf.mapRect(dirtyRectScreen).pad(1);
    Transform2D devToScreen = xf.inverse();
    bool fractional[4] = { inner.top > outer.top, inner.bottom < outer.bottom,
        inner.left > outer.left, inner.right < outer.right };
    const bool floating = floatFrame == guiFrame && floatValid;
    for(int ii = 0; ii < 4; ++ii) {
      const Rect& strip = strips[ii];
      if(!fractional[ii] || strip.width() <= 0 || strip.height() <= 0 || !strip.intersects(dirtyDev))
        continue;
      painter->save();
      painter->setTransform(Transform2D());
      painter->clipRect(strip);
      painter->setTransform(xf);
      painter->translate(xorigin + panxoffset, yorigin + panyoffset);
      painter->scale(mScale, mScale);
      painter->setColorMap(colorMap);
      // dirty clamped to the view as in the direct path: its unantialiased background fill stops at the
      //  view's fractional edge, leaving what is under the view in the rest of that pixel
      drawingLayerContent = floating;
      drawImage(painter, screenToDim(devToScreen.mapRect(Rect(strip).pad(2)).rectIntersect(dirtyRectScreen)));
      drawingLayerContent = false;
      painter->restore();
    }
    // the float content, on top of everything in the canvas (z-order is not kept while it floats)
    if(floating && !floatEmpty && floatLayer && !testSkipFloat) {
      painter->save();
      painter->setTransform(Transform2D());
      floatLayer->composite(painter, floatCompX, floatCompY);
      painter->restore();
    }
  }
  else {
    painter->save();
    painter->translate(xorigin + panxoffset, yorigin + panyoffset);
    painter->scale(mScale, mScale);
    painter->setColorMap(colorMap);
    drawImage(painter, screenToDim(dirtyRectScreen));
    painter->restore();
    // unless deferred on purpose (not a pan), the layer missed this frame's changes or another transform
    if(!testDirectPaint && layerDeferredFrame != guiFrame) {
      layerDirtyDim = Rect();
      layerValid = false;
    }
  }
  endDeferImages(painter);
  paintStable = (xf == paintXf && screenRect == paintScreenRect) ? paintStable + 1 : 0;
  paintXf = xf;
  paintScreenRect = screenRect;
  paintedScale = mScale;
  paintedPanX = panxoffset;
  paintedPanY = panyoffset;
  layerPanned = false;

  painter->setColorMap(colorMap);
  drawScreen(painter, dirtyRectScreen);
  //painter->endFrame();
  dirtyRectScreen = Rect();
  overlayDirtyScreen = Rect();
  ++frameCount;
  prefetchImages();
}
