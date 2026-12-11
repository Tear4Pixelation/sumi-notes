#pragma once

#include "basics.h"
#include "usvg/svgnode.h"
#include "usvg/svgwriter.h"
#include "usvg/svgpainter.h"
#include "shape.h"
#include "rulingregion.h"
#include "layers.h"
#include "scribblepen.h"

#define MAX_LINE_NUM INT_MAX

typedef uint64_t UUID_t;

template<typename It>
class Range
{
  It b, e;
public:
  Range(It _b, It _e) : b(_b), e(_e) {}
  It begin() const { return b; }
  It end() const { return e; }
};

class ScribbleTransform : public Transform2D
{
public:
  // scaling for internal dimensions, e.g. stroke width
  Dim internalScale[2];

  ScribbleTransform(const Transform2D& tf = Transform2D(), Dim isx = 1, Dim isy = 1)
      : Transform2D(tf), internalScale{isx, isy} {}
  const Transform2D& tf() const { return *static_cast<const Transform2D*>(this); }

  bool isIdentity() const
      { return Transform2D::isIdentity() && internalScale[0] == 1 && internalScale[1] == 1; }
  ScribbleTransform inverse() const
      { return ScribbleTransform(Transform2D::inverse(), 1.0/internalScale[0], 1.0/internalScale[1]); }
  ScribbleTransform& reset() { *this = ScribbleTransform(); return *this; }

  friend ScribbleTransform operator*(const ScribbleTransform& a, const ScribbleTransform& b)
  {
    return ScribbleTransform(operator*(a.tf(), b.tf()),
      a.internalScale[0] * b.internalScale[0], a.internalScale[1] * b.internalScale[1]);
  }

  friend bool operator==(const ScribbleTransform& a, const ScribbleTransform& b)
  {
    return operator==(a.tf(), b.tf())
      && a.internalScale[0] == b.internalScale[0] && a.internalScale[1] == b.internalScale[1];
  }

  friend bool operator!=(const ScribbleTransform& a, const ScribbleTransform& b) { return !(a == b); }

  friend bool approxEq(const ScribbleTransform& a, const ScribbleTransform& b, Dim eps)
  {
    return approxEq(a.tf(), b.tf(), eps) && std::abs(a.internalScale[0] - b.internalScale[0]) < eps
      && std::abs(a.internalScale[1] - b.internalScale[1]) < eps;
  }
};

template<typename V>
class SvgExtIter {
public:
  typedef SvgExtIter<V> Self;
  typedef std::list<SvgNode*>::iterator NodeIter;
  // required iterator traits
  typedef V value_type;
  typedef ptrdiff_t difference_type;
  typedef V* pointer;
  typedef V& reference;
  typedef std::forward_iterator_tag iterator_category;

  SvgExtIter() {}
  SvgExtIter(const NodeIter& iterator) : nodeIter(iterator) {}
  SvgExtIter(const Self& other) : nodeIter(other.nodeIter) {}

  Self& operator=(const Self& other) { nodeIter = other.nodeIter; return *this;}

  bool operator==(const Self& other) const { return nodeIter == other.nodeIter; }
  bool operator!=(const Self& other) const { return nodeIter != other.nodeIter; }

  V operator*() const { return static_cast<V>((*nodeIter)->ext()); }
  V* operator->() const { return &(static_cast<V>((*nodeIter)->ext())); }

  Self& operator++() { ++nodeIter; return *this; }
  Self operator++(int) { Self result(*this); ++(*this); return result; }

private:
   NodeIter nodeIter;
};

class StrokeProperties {
public:
  // if either or both of fillColor or strokeColor is valid, color should not be
  Color color;
  Dim width;
  Color fillColor = Color::INVALID_COLOR;
  Color strokeColor = Color::INVALID_COLOR;
  // ScribblePen::DASH_*: the pattern to give each stroked path, sized by that path's own width, so one
  //  choice suits a selection of mixed widths.  DASH_MIXED leaves it alone.
  int dashStyle = -1;
  // the exact stroke-dasharray, "none" for solid - what getProperties() reads, so that undo and sync put
  //  back precisely what was there.  Empty leaves it alone; takes precedence over dashStyle.
  std::string dashArray;

  StrokeProperties(Color c, Dim w) : color(c), width(w) {}

  // It should be an iterator over Element*
  template<typename It>
  static StrokeProperties get(It b, It e)
  {
    if(b == e)
      return StrokeProperties(Color::INVALID_COLOR, -1);
    StrokeProperties props = (*b)->getProperties();
    for(++b; b != e; ++b) {
      StrokeProperties p2 = (*b)->getProperties();
      if(p2.color.isValid() && p2.color != props.color)
        props.color = Color::INVALID_COLOR;
      if(p2.width > 0 && p2.width != props.width)
        props.width = -1;
      if(p2.dashStyle != props.dashStyle)
        props.dashStyle = -1;
      if(p2.dashArray != props.dashArray)
        props.dashArray.clear();
      if(!props.color.isValid() && props.width == -1 && props.dashStyle == -1)
        return props;
    }
    return props;
  }
};

void setSvgFillColor(SvgNode* node, Color color);
void setSvgStrokeColor(SvgNode* node, Color color);

class Selection;
// TODO: try SvgExtIter<Element> (extra deref)
class Element;
typedef SvgExtIter<Element*> ElementIter;

struct PenPoint
{
  using PathCommand = Path2D::PathCommand;
  enum Direction { Entering = 0x1000, Leaving = 0x2000 };
  Point p;
  Point dr;
  unsigned int cmd;

  PenPoint(const Point& _p, const Point& _dr, unsigned int _cmd) : p(_p), dr(_dr), cmd(_cmd) {}
  bool moveTo() const { return (cmd & 0xFF) == PathCommand::MoveTo; }
  Direction intersection() const { return Direction(cmd & (Entering | Leaving)); }
};

class Element : public SvgNodeExtension
{
public:
  Element(SvgNode* n);
  Element* createExt(SvgNode* n) const override { ASSERT(0 && "Elements must be created explicitly");  return new Element(n); }
  Element* clone() const override { return new Element(*this); }

  Element* cloneNode() const;
  void deleteNode();

  const ScribbleTransform& pendingTransform() const { return m_extra ? m_extra->pendingTransform : NO_TRANSFORM; }
  // the pending transform lives only in rendering (applyStyle) and bbox(), not in the path or node
  //  transform - true for a plain translate of ink until commitTransform()
  bool pendingDeferred() const
      { return m_extra && m_extra->applyPending && !m_extra->pendingTransform.isIdentity(); }
  void resetTransform();
  void applyTransform(const ScribbleTransform& tf);
  void commitTransform();
  void scaleWidth(Dim sx_int, Dim sy_int);
  StrokeProperties getProperties() const;
  bool setProperties(const StrokeProperties& props);
  // a filled outline from a flat, round or chisel pen - which a dash pattern cannot apply to, since
  //  stroke-dasharray acts only on a stroke
  bool isFilledPenStroke() const;
  // redraws a filled pen stroke as a stroked centreline of its mean width, losing the width variation;
  //  the way a dash style is given to one.  False, and nothing changed, for anything else.
  bool convertToStroked();

  void setSelected(const Selection* l);
  bool isSelected(const Selection* l) const { return m_selection == l; }
  const Selection* selection() const { return m_selection; }

  bool isPathElement() const { return node->type() == SvgNode::PATH; }
  // parametric shapes (SHAPES_SPEC.md): the descriptor is the document, the path is a cache
  bool isShape() const { return m_extra && m_extra->shape.isValid(); }
  const ShapeParams& shapeParams() const { return m_extra ? m_extra->shape : NO_SHAPE; }
  void setShapeParams(const ShapeParams& params);  // updates descriptor and regenerates the path
  void rebuildShapePath();
  // degradation contract: any operation that cannot be expressed in the descriptor must drop it and
  //  leave a plain path behind, or the next parameter change would silently undo that operation
  void dropShape();
  // Ruling regions (rulingregion.h): a <g class="write-ruling-region"> whose parameters are the
  //  document and whose children - the paper fill and the rule lines - are a cache, like a shape's path.
  //  A region is not ink: ink selection and every eraser skip it, and it sits at the bottom of its own layer.
  bool isRulingRegion() const { return m_extra && m_extra->region.isValid(); }
  const RulingRegionParams& regionParams() const { return m_extra ? m_extra->region : NO_REGION; }
  void setRegionParams(const RulingRegionParams& params);  // updates parameters and rebuilds the children
  // rebuild the children; invalid colors keep the ones the children already carry
  void rebuildRegion(Color paper = Color::INVALID_COLOR, Color rule = Color::INVALID_COLOR);
  static Element* createRulingRegion(const RulingRegionParams& params, Color paper, Color rule);
  static const char* RULING_REGION_CLASS;
  // Page tags (docs/agent/page-tags.md): a <g class="write-pagetag" __pagetag="t5"> holding a pill and
  //  the tag's name.  It is ordinary content - selecting and deleting it is how a tag comes off a page,
  //  and undo and sync handle it like any other element.  The id is what counts; the text is a label.
  bool isPageTag() const { return node->type() == SvgNode::G && node->hasClass(PAGE_TAG_CLASS); }
  const char* pageTagId() const { return node->getStringAttr("__pagetag", ""); }
  // a tag with its top right corner at `topRight`, in page coordinates; a to-do tag has a checkbox left of
  //  its name, and while that is ticked the page does not count as carrying the tag
  static Element* createPageTag(const char* tagId, const char* name, Point topRight,
      bool todo = false, bool done = false);
  static const char* PAGE_TAG_CLASS;
  bool isTodoTag() const { return isPageTag() && node->getStringAttr("__todo", "")[0]; }
  bool isTodoDone() const { return isTodoTag() && node->getStringAttr("__todo", "")[0] == '1'; }
  void setTodoDone(bool done);  // only the attribute and the look; recording it is the caller's business
  Rect todoBoxRect() const;  // the checkbox, in page coordinates; invalid if this is not a to-do tag
  // Tape (docs/agent/tape.md): a <path class="write-tape" __tape="1"> rectangle laid over the page, like
  //  masking tape over answers.  "1" is solid - filled, and drawn over everything on the page, every layer's
  //  ink included (Page::draw) - and "0" see-through, a dashed outline.  The look follows from the state,
  //  but both are on the node, so an older build shows the same thing.
  bool isTape() const { return node->type() == SvgNode::PATH && node->hasClass(TAPE_CLASS); }
  bool isTapeSolid() const { return isTape() && node->getStringAttr("__tape", "1")[0] != '0'; }
  void setTapeSolid(bool solid);  // the attribute and the look; recording it is the caller's business
  // inside the strip, or within reach (page units) of its edge
  bool tapeHit(Point pos, Dim reach) const;
  // a strip of the given width whose centre line runs from a to b
  static Element* createTape(Point a, Point b, Dim width, Color color, bool solid = true);
  static const char* TAPE_CLASS;
  bool isBookmark() const { return node->hasClass("bookmark"); }
  bool isHyperRef() const;
  // all children of multi-stroke have Element exts; may extend to include bookmark groups later
  bool isMultiStroke() const { return isHyperRef(); }
  const char* href() const;
  void sethref(const char* s);

  Element* parent() const { return node->parent() ? static_cast<Element*>(node->parent()->ext()) : NULL; }
  SvgContainerNode* containerNode() const { return node->asContainerNode(); }
  Range<ElementIter> children() const;
  void addChild(Element* child);

  Rect bbox() const { return node->bounds(); }
  Point com() const { return m_com.isNaN() ? bbox().center() : m_com; }
  void setCom(const Point& p) { m_com = p; }
  Timestamp timestamp() const { return m_timestamp; }
  void setTimestamp(Timestamp t) { m_timestamp = t; }

  // The element's layer, serialized as __layer (LAYERS_INVESTIGATION.md).  This is only a tag: what
  //  it means - locked, hidden, where in z-order - is the document's LayerList.  An element with no
  //  __layer attribute, i.e. everything in every document written before layers existed, is on
  //  LayerList::DEFAULT_LAYER.
  int layer() const { return m_layer; }
  void setLayer(int layer) { m_layer = layer; }

  void setNodeId(const char* id) { node->setXmlId(id); }
  const char* nodeId() const { return node->xmlId(); }

  // the eraser's capsule from prevpos to pos (page coordinates); with `clipTo`, a convex polygon (page
  //  coordinates), only the part of the capsule inside it erases - the ruled free eraser's line band
  bool freeErase(const Point& prevpos, const Point& pos, Dim radius, const std::vector<Point>* clipTo = NULL);
  bool freeErase(const Rect& rect);
  // erase against any polygon (page coordinates), e.g. a ruled line's band in a tilted region
  bool freeErase(const std::vector<Point>& poly);
  std::vector<Element*> getEraseSubPaths();
  // frees the pen point cache that erasing and scaling build (toPenPoints()), for when the gesture or
  //  selection that wanted it is over - unless the path cannot give the same points back
  void releasePenPoints();

  void updateFromNode();
  void serializeAttr(SvgWriter* writer) override;
  void applyStyle(SvgPainter* svgp) const override;

  UUID_t uuid;
  Point scratch;

  static bool ERASE_IMAGES;
  static bool DEBUG_DRAW_COM;
  static bool SVG_NO_TIMESTAMP;
  static bool FORCE_NORMAL_DRAW;
  // a marker stroke saved before markers were written with comp-op multiply: drawn multiplied anyway
  static bool isLegacyMarker(const SvgNode* node);
  // Highlighter (docs/agent/highlighter.md): a marker stroke is drawn at HIGHLIGHTER_OPACITY (the
  //  highlighterOpacity preference) whatever opacity its file carries; the stored opacity is only the
  //  fallback other viewers and older versions see.  Recognized by HIGHLIGHTER_CLASS, comp-op multiply
  //  (only markers write it) or isLegacyMarker().
  static float HIGHLIGHTER_OPACITY;
  static const char* HIGHLIGHTER_CLASS;
  static bool isHighlighter(const SvgNode* node);
  // makes a new stroke or shape a highlighter: class, comp-op multiply and the fallback opacity
  static void markHighlighter(SvgNode* node);
  static const char* STROKE_PEN_CLASS;
  static const char* FLAT_PEN_CLASS;
  static const char* ROUND_PEN_CLASS;
  static const char* CHISEL_PEN_CLASS;

protected:
  ~Element() override {}

private:
  friend class ScribbleTest;  // strokeSimplifyTest() and simplifyBench() read the pen points back
  std::vector<PenPoint> toPenPoints();
  void fromPenPoints(const std::vector<PenPoint>& pts);

  // State that ordinary ink never has, kept out of line so a stroke pays one pointer for it
  //  (docs/agent/pen-and-tools.md, "Element memory"): allocated on first use, freed by trimExtra() once
  //  it is all default again.  An identity pending transform counts as default whatever applyPending
  //  says - nothing reads applyPending without first checking the transform.  Never trim while a
  //  reference into it is held: applyTransform() holds one across setShapeParams()/dropShape() etc.
  struct Extra
  {
    ScribbleTransform pendingTransform;
    bool applyPending = false;
    // centre line + width per point, rebuilt from the path by toPenPoints() for erasing and scaling and
    //  kept while a gesture or selection is working on the element, since repeated rebuilding from the
    //  path would accumulate rounding (and mid-erase the path has subpaths toPenPoints() cannot pair up);
    //  releasePenPoints() frees it after
    std::vector<PenPoint> penPoints;
    ShapeParams shape;
    RulingRegionParams region;

    bool isDefault() const
      { return pendingTransform.isIdentity() && penPoints.empty() && !shape.isValid() && !region.isValid(); }
  };
  // copying, i.e. clone(), is a deep copy
  class ExtraPtr
  {
  public:
    ExtraPtr() {}
    ExtraPtr(const ExtraPtr& other) { *this = other; }
    ExtraPtr& operator=(const ExtraPtr& other);
    Extra* operator->() const { return p.get(); }
    explicit operator bool() const { return bool(p); }
    Extra& get() { if(!p) p.reset(new Extra); return *p; }
    void trim() { if(p && p->isDefault()) p.reset(); }
  private:
    std::unique_ptr<Extra> p;
  };

  Extra& extra() { return m_extra.get(); }
  void trimExtra() { m_extra.trim(); }

  static const ScribbleTransform NO_TRANSFORM;
  static const ShapeParams NO_SHAPE;
  static const RulingRegionParams NO_REGION;

  void stripComAttrs();

  const Selection* m_selection;
  int m_layer = LayerList::DEFAULT_LAYER;
  // __comx/__comy are not kept in node->attrs but written from m_com, just before the first of the
  //  attributes serializeAttr() writes after them - where they would otherwise sit (stripComAttrs())
  bool m_comStripped = false;
  Timestamp m_timestamp;
  Point m_com;
  ExtraPtr m_extra;
};
