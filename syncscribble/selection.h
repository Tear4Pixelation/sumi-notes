#ifndef SELECTION_H
#define SELECTION_H

#include "page.h"

// Initially, I tried separate RectSelection, RuledSelection, etc
//  objects, but didn't like it
// To support multiple selections, we may need to have a single
//  selection object to which we add rectangles, lasso paths, etc.
class Selector;
class Clipboard;

class Selection {
public:
  Rect bbox;
  Page* page;
  ScribbleTransform transform;
  Element* sourceNode;
  std::list<Element*> strokes;
  // SELMODE_PASSIVE does not take ownership of strokes
  enum {SELMODE_REPLACE, SELMODE_UNION, SELMODE_PASSIVE, SELMODE_NONE} selMode = SELMODE_REPLACE;
  Selector* selector = NULL;
  Timestamp minTimestamp = MAX_TIMESTAMP;
  Timestamp maxTimestamp = 0;
  enum StrokeDrawType {STROKEDRAW_NORMAL, STROKEDRAW_SEL, STROKEDRAW_NONE};

  Selection(Page* source, StrokeDrawType drawtype = STROKEDRAW_SEL);
  ~Selection();  // destructor calls clear() to deselect all strokes

  template <class Predicate>
  Element* getFirstElement(Predicate pred)
  {
    // previously, we descended into groups to find a matching stroke
    auto it = find_if(strokes.begin(), strokes.end(), pred);
    return it != strokes.end() ? *it : NULL;
  }

  void addStroke(Element* s, Element* next = NULL);
  bool removeStroke(Element* s);

  void clear();
  void deleteStrokes();
  void selectAll();
  void invertSelection();
  void selectbyProps(Element* elproto, bool useColor, bool useWidth);
  // the ruling the ruled operations below work in - the page's own, or a ruling region's; set by
  //  whoever starts a ruled gesture, from Page::rulingAt() at the press point
  RulingFrame ruling;
  int sortRuled();
  void insertSpace(Dim dx, int dline);
  void reflowStrokes(Dim dx, int dline, Dim minWordSep);
  // measured from the ink as it was before the gesture, on the first reflowStrokes() call: where the
  //  paragraph's text starts (MAX_DIM if unknown) and the writer's gap between words (0 if unknown); with
  //  skippedLineFrame() these are per text line, so "the line above" is the previous text line
  bool reflowMeasured = false;
  Dim reflowIndent = MAX_DIM;
  Dim reflowWordGap = 0;
  void measureReflowInk(Dim minWordGap);
  int count() const { return int(strokes.size()); }
  void recalcTimeRange();
  void invalidateBBox() { bbox = Rect(); }
  // the default, STROKEDRAW_NONE uses the current draw type (since none doesn't make sense)
  void draw(Painter* painter, StrokeDrawType drawtype = STROKEDRAW_NONE);  //const Rect& dirty = Rect());

  void translate(Dim dx, Dim dy);
  void setOffset(Dim x, Dim y);
  void setOffset(Point p) { setOffset(p.x, p.y); }
  Point getOffset() const { return Point(transform.xoffset(), transform.yoffset()); }
  void rotate(Dim radians, Point origin);
  void scale(Dim sx, Dim sy, Point origin, bool scalewidths = false);
  void applyTransform(const ScribbleTransform& tf);
  void resetTransform();
  void stealthTransform(const ScribbleTransform& tf);
  void setStrokeProperties(const StrokeProperties& props);
  StrokeProperties getStrokeProperties() const;
  bool containsGroup();
  void ungroup();
  void toSorted(Clipboard* dest) const;

  //void growDirtyRect(const Rect& r);
  Rect getBBox();
  Rect getBGBBox();
  void setZoom(Dim zoom);
  void shrink();
  void commitTransform();
  // by default, nothing to draw (e.g. PathSelection)
  void drawBG(Painter* painter);
  void setDrawType(StrokeDrawType newtype);
  StrokeDrawType drawType() const { return m_drawType; }
  bool xchgBGDirty(bool b);

//private:
  void doSelect();

  StrokeDrawType m_drawType;
};

// an element's bounding box in a frame's local coordinates, from its own points when the frame is tilted
//  (rotating the page bbox would inflate it by several lines)
Rect localElementBBox(const RulingFrame& f, Element* s);

// for text written on every second line: a frame whose lines are the line at pos and every second one from it
RulingFrame skippedLineFrame(const RulingFrame& frame, Point pos);
// the same with its first text line given as a line of `frame` (Insert Lines picks it, see insertLinesStart())
RulingFrame skippedLineFrame(const RulingFrame& frame, int line);

// clipboard owns its strokes, unlike Selection
class Clipboard
{
public:
  std::unique_ptr<SvgDocument> content;

  Clipboard() : content(new SvgDocument) {}
  Clipboard(SvgDocument* doc) : content(doc) {}
  int count() const { return content->children().size(); }
  void addStroke(Element* s) { content->addChild(s->node); }
  void paste(Selection* sel, bool move);
  void replaceIds() { content->replaceIds(); }
  void saveSVG(std::ostream& file);
};

// Selection object manages the Selector - it will delete selector in its destructor

class Selector
{
public:
  Selection* selection;

  Selector(Selection* _sel);
  virtual ~Selector();

  virtual bool selectHit(Element* s) = 0;
  // a cheap test run before selectHit (and the layer check) for every element of the page: true only
  //  when selectHit(s) would certainly be false, so the expensive tests are skipped for far away ink
  virtual bool cannotHit(Element* s) { return false; }
  // off only in ScribbleTest, to compare against testing every element
  static bool cullEnabled;
  virtual Rect getBGBBox() { return Rect(); }
  virtual void shrink() {}
  virtual void drawBG(Painter* painter) {}
  virtual void setZoom(Dim zoom) {}
  virtual void transform(const Transform2D& tf) {}

  virtual Point scaleHandleHit(Point pos, bool touch) { return Point(NaN, NaN); }
  // index into the shape handle list, or -1; only ShapeSelector ever returns a hit
  virtual int shapeHandleHit(Point pos, bool touch) { return -1; }
  virtual Point rotHandleHit(Point pos, bool touch) { return Point(NaN, NaN); }
  // single-axis scale handle on a side (images only): the origin has NaN on the axis that is not scaled
  virtual Point sideHandleHit(Point pos, bool touch) { return Point(NaN, NaN); }
  // smart scale ("Resize Handwriting", smart-scale.md): while on, the selection offers one handle that
  //  resizes the handwriting on its lines instead of the scale/rotate handles; only RectSelector has it
  virtual bool smartScaleHandleHit(Point pos, bool touch) { return false; }
  virtual bool offersSmartScale() const { return false; }
  bool smartScale = false;

  bool drawHandles = true;
  bool bgDirty = false;

protected:
  Color bgStroke;
  Color bgFill;

};

// The path select tool's hit test: the capsule of `radius` swept from the previous pointer position to this
//  one, against the ink (erasegeom.h).  It is the one hit test of every tool that takes whole strokes from
//  under the pointer - path select, the stroke eraser and the ruled stroke eraser - so anything path select
//  would take, the erasers take too (pen-and-tools.md, "Eraser hit test").
class SweepHit
{
public:
  // moves the capsule on to end at `pos` (a first call is a dot); fetches what cannotHit() needs once
  void advance(Point pos, Dim radius, const Selection* selection);
  bool active() const { return !selPos.isNaN(); }
  bool hits(Element* s) const;
  // exact cull: true only if hits(s) is certainly false
  bool cannotHit(Element* s) const;
  Dim radius() const { return selRadius; }

private:
  Point selPos = Point(NaN, NaN);
  Point selPrev = Point(NaN, NaN);
  Dim selRadius = 0;
  // for cannotHit(): the elements' parent and its totalTransform(), fetched once per advance()
  const SvgNode* cullParent = NULL;
  Transform2D cullParentTf;
};

class PathSelector : public Selector
{
public:
  PathSelector(Selection* _sel) : Selector(_sel) {}

  void selectPath(Point p, Dim radius);
  bool selectHit(Element* s) override;
  bool cannotHit(Element* s) override;
  Rect getBGBBox() override;
  void drawBG(Painter* painter) override;

private:
  Path2D path;
  SweepHit sweep;
};

class RectSelector : public Selector
{
public:
  // RECTSEL_BBOX takes what lies entirely inside the rect, RECTSEL_ANY what it touches
  enum {RECTSEL_BBOX, RECTSEL_COM, RECTSEL_ANY} rectSelMode = RECTSEL_BBOX;
  // set by shrink(): the selection is exactly one image, which gets side handles and proportional corners
  bool singleImage = false;

  RectSelector(Selection* _sel, Dim zoom = 1, bool handles = true)
      : Selector(_sel), mZoom(zoom) { drawHandles = handles;  }
  void selectRect(Dim x0, Dim y0, Dim x1, Dim y1);
  Rect rect() const { return selRect; }
  bool selectHit(Element* s) override;
  void shrink() override;
  Rect getBGBBox() override;
  void drawBG(Painter* painter) override;
  void setZoom(Dim zoom) override;
  void transform(const Transform2D& tf) override;

  Point scaleHandleHit(Point pos, bool touch) override;
  Point rotHandleHit(Point pos, bool touch) override;
  Point sideHandleHit(Point pos, bool touch) override;
  bool smartScaleHandleHit(Point pos, bool touch) override;
  bool offersSmartScale() const override { return true; }

  static Dim HANDLE_PAD;

private:
  Rect selRect;
  Dim mZoom;
  static Dim HANDLE_SIZE;
};

// selector for a selection holding exactly one parametric shape (SHAPES_SPEC.md 5): instead of the
//  scale/rotate handles of a RectSelector, it offers one handle per defining parameter
class ShapeSelector : public Selector
{
public:
  ShapeSelector(Selection* _sel, Dim zoom = 1) : Selector(_sel), mZoom(zoom) { updateHandles(); }

  bool selectHit(Element* s) override;
  void shrink() override;
  Rect getBGBBox() override;
  void drawBG(Painter* painter) override;
  void setZoom(Dim zoom) override { mZoom = zoom; }
  void transform(const Transform2D& tf) override;
  int shapeHandleHit(Point pos, bool touch) override;

  // the element being edited, or NULL if the selection is no longer a single shape
  Element* shapeElement() const;
  const std::vector<ShapeHandle>& handles() const { return m_handles; }
  void updateHandles();
  // descriptor points are node-local; handle positions are in page coordinates
  Point toLocal(Point pagepos) const;

  static Dim HANDLE_SIZE;

private:
  std::vector<ShapeHandle> m_handles;
  Rect selRect;
  Dim mZoom;
};

// x0/x1 and ymin/ymax are in the frame's local coordinates, where its lines are horizontal
// Selector for a ruling region, reached only through the region's "..." button.  The Selection holds
//  the region *and* the ink inside it (bbox centre in the outline), drawn as ordinary ink: moving,
//  rotating or scaling the region carries its handwriting with it through the usual Selection
//  transforms, whose undo items already know how to transform a region (Element::applyTransform).
//  What the handles do:
//   - a corner (shapeHandleHit index 0..n-1) reshapes the outline only - the lines and the ink stay put
//   - the red origin handle (index n) slides the lines, to line them up with a scan's
//   - the rotate handle above the top edge rotates everything; the grip past the bottom-right corner
//     scales everything, uniformly (a region's ruling cannot stretch one way only)
class RegionSelector : public Selector
{
public:
  RegionSelector(Selection* _sel, Element* _region, Dim zoom = 1) : Selector(_sel), region(_region), mZoom(zoom) {}

  bool selectHit(Element* s) override;
  Rect getBGBBox() override;
  void drawBG(Painter* painter) override;
  void setZoom(Dim zoom) override { mZoom = zoom; }
  void transform(const Transform2D& tf) override { bgDirty = true; if(handleMoved) handlePage = tf.map(handlePage); }
  int shapeHandleHit(Point pos, bool touch) override;
  Point rotHandleHit(Point pos, bool touch) override;
  // Where the red origin handle sits.  By default on the left edge at the first line, but the small grip
  //  beside it (moveGripIndex()) relocates it anywhere inside the outline, onto something recognisable in
  //  the content to line the ruling up with.  Relocating changes no parameter and makes no undo item.
  //  Transient: lives in this selector (page coordinates), so it is gone when the region is deselected.
  Point originHandlePos() const;
  Point moveGripPos() const;
  int moveGripIndex() const { return originHandleIndex() + 2; }
  void setHandlePos(Point pos) { handlePage = pos; handleMoved = true; bgDirty = true; }
  bool handleMoved = false;
  Point handlePage;
  // the size handle is a shape handle (resizeHandleIndex()), not a scale handle: see resized()
  Point scaleHandleHit(Point pos, bool touch) override { return Point(NaN, NaN); }

  int originHandleIndex() const { return int(region->regionParams().corners.size()); }
  int resizeHandleIndex() const { return originHandleIndex() + 1; }
  // the second size handle, past the top-left corner: stretches about the bottom-right one
  int resizeHandleTopLeftIndex() const { return originHandleIndex() + 3; }
  // the outline of `start` stretched by a size handle drag (handle index) from startPos to pos, about the
  //  opposite corner of its box (in its own frame); the ruling and the ink stay where they are
  RulingRegionParams resized(const RulingRegionParams& start, int handleIndex, Point startPos, Point pos) const;
  // the ink a region carries: its bbox centre is inside the outline
  static bool carries(const RulingRegionParams& params, Element* s);

  Point scaleHandlePos() const;
  Point scaleHandleTopLeftPos() const;

  Element* region;
  static Dim HANDLE_SIZE;

private:
  Point rotHandlePos() const;
  Dim mZoom;
};

// One side of a column within one line band (RuledSelector::findStops(), docs/agent/pen-and-tools.md
//  "Separators").  `segs` are the separators' ink clipped to the band (plus half a line either side), in
//  the frame's local coordinates, so a diagonal's x is known at every height instead of only at its
//  extreme over the band; `flat` is one x for the whole band (a barrier with no outline: an image).
//  Every column test asks this, so ruled select, reflow, Insert Lines and smart scale agree on where a
//  separator is.
struct StopEdge
{
  Dim flat;
  std::vector<std::pair<Point, Point>> segs;

  StopEdge(Dim f = 0) : flat(f) {}
  // the boundary's x over local y in [y0, y1]: `inner` = nearest the column (a right edge's least x, a
  //  left edge's greatest), else farthest.  Heights the ink does not reach take its nearest end.
  Dim over(Dim y0, Dim y1, bool right, bool inner = true) const;
  Dim at(Dim y, bool right) const { return over(y, y, right); }
  void clip(Dim limit, bool right) { flat = right ? std::min(flat, limit) : std::max(flat, limit); }
};

struct RuledRange
{
  RulingFrame frame;
  Dim x0;
  Dim ymin;
  Dim x1;
  Dim ymax;
  Dim xruling;
  Dim yruling;
  std::vector<Dim> lstops;
  std::vector<Dim> rstops;
  // the same stops with their shape, per line of the range (empty: lstops/rstops only)
  std::vector<StopEdge> ledges;
  std::vector<StopEdge> redges;

  RuledRange(Dim _x0, Dim _ymin, Dim _x1, Dim _ymax, Dim _xruling, Dim _yruling,
      const RulingFrame& f = RulingFrame()) :
      frame(f), x0(_x0), ymin(_ymin), x1(_x1), ymax(_ymax), xruling(_xruling), yruling(_yruling) {}

  bool isSingleLine() const;
  bool isValid() const;
  RuledRange& translate(Dim dx, Dim dy);

  Dim lstop(int idx) const;
  Dim rstop(int idx) const;
  // the stops of range line idx over local y in [y0, y1] (see StopEdge::over()); lstop()/rstop() where
  //  the line has no shape
  Dim lstopOver(int idx, Dim y0, Dim y1, bool inner = true) const;
  Dim rstopOver(int idx, Dim y0, Dim y1, bool inner = true) const;
  bool hasEdges(int idx) const { return idx >= 0 && idx < int(redges.size())
      && (!ledges[idx].segs.empty() || !redges[idx].segs.empty()); }
  // clamped: "to the end" is MAX_LINE_NUM (INT_MAX) lines, so a range starting above line 0 - a press just
  //  outside a region's top edge - spans one more than an int holds, and the overflow selected nothing
  int nlines() const { Dim n = (ymax - ymin)/yruling; return n >= Dim(INT_MAX) ? INT_MAX : int(n); }
};

// Does `s` belong to one of the lines [line0, line1] of `frame`, as ruled select assigns ink to lines?  A
//  stroke under 1.75 lines tall by its com, a taller one by any of its ink in those lines, an image or text
//  by its box (overlapRuled()).  True for any ink when the frame has no y ruling: there are no lines then.
//  The ruled erasers' line rule (pen-and-tools.md); the caller checks the ruling (region) itself.
bool inkBelongsToLines(const RulingFrame& frame, int line0, int line1, Element* s);

class RuledSelector : public Selector
{
public:
  enum SelMode {SEL_CONTAINED, SEL_OVERLAP} selMode;
  enum ColMode {COL_NONE=0, COL_NORMAL=1, COL_AGGRESSIVE=2} colMode;
  std::vector<Dim> lstops;
  std::vector<Dim> rstops;
  // the separators' shape per line (StopEdge), beside lstops/rstops, which stay each line's extreme
  std::vector<StopEdge> ledges;
  std::vector<StopEdge> redges;
  // a horizontal separator that ended selectRuledAfter() (findSectionEnd()), never selected itself
  Element* sectionEnd = NULL;
  // a ruled gesture acts only on ink of its own ruling (region or page); display-only callers that just
  //  want "what is on this line" (the bookmark list) turn it off
  bool sameRulingOnly = true;
  // the ruled eraser only: the pointer's capsule (path select's hit test, SweepHit) decides what is
  //  touched, and of that only ink belonging to one of the lines the capsule spans this event is taken
  //  (sweepOwns(): the line ruled select gives it).  On a frame without a y ruling there are no lines to
  //  belong to and the capsule alone decides.  pen-and-tools.md, "The ruled stroke eraser".
  bool useSweep = false;
  SweepHit sweep;
  // moves the capsule on to `pos`, spanning lines [line0, line1] of the selection's ruling, without
  //  running the selection (a selectRuled() after it runs it with both)
  void setSweep(Point pos, Dim radius, int line0, int line1);
  // setSweep() with no ruled range (dropped, see clearRange()), then runs the selection
  void sweepTo(Point pos, Dim radius, int line0, int line1);
  // drops the ruled range: until the next selectRuled() only the capsule hits
  void clearRange();
  // does `s` belong to one of the capsule's lines?  Its ruling (region or page) first, then its line as
  //  ruled select sees it: a stroke under 1.75 lines tall by its com, a taller one by any ink in the lines
  bool sweepOwns(Element* s) const;

  RuledSelector(Selection* _sel, ColMode cm = COL_NORMAL) : Selector(_sel), selMode(SEL_CONTAINED),
      colMode(cm), selRange(MAX_DIM, MAX_DIM, MIN_DIM, MIN_DIM, 0, 0) {}
  void selectRuled(Dim x0, int line0, Dim x1, int line1);
  void selectRuled(const RuledRange& range);
  // selections for ruled insert space
  void selectRuledAfter(Dim x, int linenum);
  //void selectRuledBelow(int linenum);
  void findStops(Dim x, int linenum);
  // The first rule below line `linenum` with a horizontal separator on it - a long straight stroke along
  //  the rule, across most of the column - or -1.  Reflow tools treat it as the end of the page.
  int findSectionEnd(Dim x, int linenum);
  // the column's stops on `line` over local y in [y0, y1] (StopEdge::over()); MIN_DIM/MAX_DIM without stops
  Dim lstopOver(int line, Dim y0, Dim y1, bool inner = true) const;
  Dim rstopOver(int line, Dim y0, Dim y1, bool inner = true) const;
  bool selectHit(Element* s) override;
  bool cannotHit(Element* s) override;
  void shrink() override;
  Rect getBGBBox() override;
  void drawBG(Painter* painter) override;

  static Dim MIN_DIV_HEIGHT;
  // the separatorEndsReflow pref: selectRuledAfter() stops at findSectionEnd()
  static bool separatorEndsSection;

private:
  RuledRange selRange;
  // false until the first selectRuled(): the default range is empty with a zero line pitch
  bool rangeSet = false;
  bool ruledCannotHit(Element* s) const;
  // the lines the capsule spans (setSweep())
  int sweepLine0 = 0;
  int sweepLine1 = 0;
};

// Note that a base class (here, Selector) destructor must be virtual if any derived classes so much as
//  contain members which could allocate memory.  In this case, LassoSelector contains Stroke which contains
//  vector<Points>, which may dynamically allocate memory (to grow the vector).  Without a virtual destructor,
//  "delete (Selector*)selector" will call ~Selector() so the destructors for Stroke and hence vector<> never
//  get called, resulting in a memory leak.

class LassoSelector : public Selector
{
public:
  // take everything the lasso touches rather than only what it encloses
  bool touching = false;
  // "Simple lasso" (simpleLasso pref): while drawing, only a dotted trail - no fill, no live selection;
  //  the owner calls finish() on release to select what the lasso encloses
  bool simple = false;

  LassoSelector(Selection* sel, Dim simplify = 0);
  //void selectRect(Dim x0, Dim y0, Dim x1, Dim y1);
  void addPoint(Dim x, Dim y);
  void finish() { checkCollision = false; selection->doSelect(); }
  bool selectHit(Element* s) override;
  //void shrink();
  Rect getBGBBox() override;
  void drawBG(Painter* painter) override;

  const Path2D& path() const { return lasso; }
private:
  Path2D lasso;
  Rect lassoBBox;

  int nextSimpStart = 0;
  Dim simplifyThresh;
  bool checkCollision = false;
  Point norm1, norm2, norm3;
  Dim txmin, txmax, tymin, tymax;
  Dim s1min, s1max, s2min, s2max, s3min, s3max;
  bool projectRect(const Point& p, const Rect& r, Dim smin, Dim smax);
  bool rectCollide(const Rect& r);
  //bool encloses(const PainterPath& path) const;
};

#endif // SELECTION_H
