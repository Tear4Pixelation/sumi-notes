#include "element.h"
#include "basics.h"
#include "selection.h"
#include "usvg/svgparser.h"  // for toReal
#include "strokebuilder.h"  // for rebuilding stroke when scaling width
#include "erasegeom.h"


bool Element::ERASE_IMAGES = true;
bool Element::DEBUG_DRAW_COM = false;
bool Element::SVG_NO_TIMESTAMP = false;  // for ScribbleTest
bool Element::FORCE_NORMAL_DRAW = false;  // for bookmarks and thumbnail
const char* Element::STROKE_PEN_CLASS = "write-stroke-pen";
const char* Element::FLAT_PEN_CLASS = "write-flat-pen";
const char* Element::ROUND_PEN_CLASS = "write-round-pen";
const char* Element::CHISEL_PEN_CLASS = "write-chisel-pen";
const char* Element::RULING_REGION_CLASS = "write-ruling-region";
const char* Element::PAGE_TAG_CLASS = "write-pagetag";
const char* Element::TAPE_CLASS = "write-tape";
// the look of the marker before this was a setting: MARKER_ALPHA 165/255 (markercolor.h)
float Element::HIGHLIGHTER_OPACITY = 0.65f;
const char* Element::HIGHLIGHTER_CLASS = "write-highlighter";
const ScribbleTransform Element::NO_TRANSFORM{};
const ShapeParams Element::NO_SHAPE{};
const RulingRegionParams Element::NO_REGION{};

Element::ExtraPtr& Element::ExtraPtr::operator=(const ExtraPtr& other)
{
  if(this == &other)
    return *this;
  p.reset();
  if(other.p) {
    p.reset(new Extra);
    p->pendingTransform = other.p->pendingTransform;
    p->applyPending = other.p->applyPending;
    p->penPoints = other.p->penPoints;
    p->shape = other.p->shape;
    p->region = other.p->region;
    trim();
  }
  return *this;
}

Element::Element(SvgNode* n)
    : SvgNodeExtension(n), m_selection(NULL), m_timestamp(0), m_com(NaN, NaN)
{
  if(isMultiStroke()) {
    if(node->hasClass("hyperref")) {
      auto links = containerNode()->select("a");
      if(!links.empty() && links.back() != n) {
        SvgNode* a = links.back();
        node->setAttr(SvgAttr("xlink:href",
            a->getStringAttr("xlink:href", ""), SvgAttr::XMLSrc | SvgAttr::NoSerialize));
        containerNode()->removeChild(a);
        delete a;
      }
    }
    for(SvgNode* child : containerNode()->children()) {
      ASSERT(!child->hasExt() && "multi-stroke element must be created before child elements");
      new Element(child);
    }
  }
  updateFromNode();
}

Range<ElementIter> Element::children() const
{
  SvgContainerNode* g = containerNode();
  if(g)
    return Range<ElementIter>(ElementIter(g->children().begin()), ElementIter(g->children().end()));
  SCRIBBLE_LOG("children() called on non-structure node!");
  return Range<ElementIter>(ElementIter(), ElementIter());
}

void Element::addChild(Element* child)
{
  ASSERT(containerNode());
  containerNode()->addChild(child->node);
}

Element* Element::cloneNode() const
{
  SvgNode* newNode = node->clone();  // this clones extension (Element)
  Element* s = static_cast<Element*>(newNode->ext());
  s->setSelected(NULL); // clear any selection ... may only be used by Selection::toSorted() - do there instead?
  return s;
}

void Element::deleteNode()
{
  ASSERT(!node->parent() && "Cannot delete Element with parent!");
  delete node;  // deletes this (Element) since SvgNodeExtension is owned by SvgNode
}

// the node's own stroke-dasharray, without the parser's terminating -1
static std::vector<Dim> nodeDashes(const SvgNode* node)
{
  std::vector<Dim> dashes;
  const SvgAttr* attr = node->getAttr("stroke-dasharray");
  if(attr && attr->valueIs(SvgAttr::StringVal)) {
    // stored as floats, but not aligned in general (see SvgWriter)
    std::vector<float> dashesf(attr->stringLen()/sizeof(float));
    memcpy(dashesf.data(), attr->stringVal(), dashesf.size()*sizeof(float));
    for(float dash : dashesf) {
      if(dash < 0)
        break;
      dashes.push_back(dash);
    }
  }
  return dashes;
}

static std::string dashesToString(const std::vector<Dim>& dashes)
{
  if(dashes.empty())
    return "none";
  std::string str;
  for(Dim dash : dashes)
    str += fstring(str.empty() ? "%.9g" : " %.9g", dash);
  return str;
}

// "none" (or anything else with no numbers in it) removes the pattern
static void setNodeDashes(SvgNode* node, const std::string& dashes)
{
  if(dashes.empty() || dashes == "none")
    node->removeAttr("stroke-dasharray");
  else
    node->setAttribute("stroke-dasharray", dashes.c_str());  // dasharray is special, so let parser handle
}

// a dash pattern is part of how thick a line looks, so it scales with the width
static void scaleNodeDashes(SvgNode* node, Dim scale)
{
  std::vector<Dim> dashes = nodeDashes(node);
  if(dashes.empty() || scale == 1)
    return;
  for(Dim& dash : dashes)
    dash *= scale;
  setNodeDashes(node, dashesToString(dashes));
}

StrokeProperties Element::getProperties() const
{
  if(isMultiStroke())
    return StrokeProperties::get(children().begin(), children().end());

  Color color = Color::INVALID_COLOR;
  Dim width = -1;
  // currently fill color will supercede stroke color
  color = node->getColorAttr("fill").mulAlphaF(node->getFloatAttr("fill-opacity", 1));
  if(color.alpha() == 0)
    color = node->getColorAttr("stroke").mulAlphaF(node->getFloatAttr("stroke-opacity", 1));
  Dim avgScale = node->hasTransform() ? node->getTransform().avgScale() : 1;
  width = node->getFloatAttr("stroke-width", -1) * avgScale;
  StrokeProperties props(color, width);
  std::vector<Dim> dashes = nodeDashes(node);
  props.dashArray = dashesToString(dashes);
  // pattern and width are both in the node's own units, so the transform does not enter into the style
  bool stroked = node->getColorAttr("stroke", Color::NONE) != Color::NONE;
  props.dashStyle = !stroked || dashes.empty() ? ScribblePen::DASH_SOLID : ScribblePen::dashStyleOf(
      dashes[0], dashes.size() > 1 ? dashes[1] : dashes[0], node->getFloatAttr("stroke-width", 0));
  return props;
}

void setSvgFillColor(SvgNode* node, Color color)
{
  if(color.alpha() == 0)
    node->setAttr<color_t>("fill", Color::NONE);
  else {
    node->setAttr<color_t>("fill", color.opaque().color);
    if(color.alphaF() != node->getFloatAttr("fill-opacity", 1))
      node->setAttr<float>("fill-opacity", color.alphaF());
  }
}

void setSvgStrokeColor(SvgNode* node, Color color)
{
  if(color.alpha() == 0)
    node->setAttr<color_t>("stroke", Color::NONE);
  else {
    node->setAttr<color_t>("stroke", color.opaque().color);
    if(color.alphaF() != node->getFloatAttr("stroke-opacity", 1))
      node->setAttr<float>("stroke-opacity", color.alphaF());
  }
}

// we want to descend into any <g>s, not just multi-strokes
static bool applyProperties(const StrokeProperties& props, SvgNode* node)
{
  if(node->asContainerNode()) {
    for(SvgNode* child : node->asContainerNode()->children())
      applyProperties(props, child);
    //return true; ... let's also set style on container
  }

  // a recolor takes a highlighter's color, never its translucency: the new color is usually an opaque
  //  ink swatch, and writing its alpha made the stroke solid in other viewers and (before the render-time
  //  opacity) here too.  Its fallback opacity is kept, or set if it had none (docs/agent/highlighter.md)
  bool highlighter = Element::isHighlighter(node);
  float fillOpacity = node->getFloatAttr("fill-opacity", 1), strokeOpacity = node->getFloatAttr("stroke-opacity", 1);
  auto keepHighlighterOpacity = [&]() {
    if(!highlighter)
      return;
    if(node->getColorAttr("fill", Color::NONE) != Color::NONE)
      node->setAttr<float>("fill-opacity", fillOpacity < 1 ? fillOpacity : Element::HIGHLIGHTER_OPACITY);
    if(node->getColorAttr("stroke", Color::NONE) != Color::NONE)
      node->setAttr<float>("stroke-opacity", strokeOpacity < 1 ? strokeOpacity : Element::HIGHLIGHTER_OPACITY);
  };

  if(props.color.alpha() > 0) {
    // do not set if current color is none or not set
    if(node->getColorAttr("fill", Color::NONE) != Color::NONE)
      setSvgFillColor(node, props.color);
    if(node->getColorAttr("stroke", Color::NONE) != Color::NONE)
      setSvgStrokeColor(node, props.color);
  }
  if(props.fillColor.isValid())
    setSvgFillColor(node, props.fillColor);
  if(props.strokeColor.isValid())
    setSvgStrokeColor(node, props.strokeColor);
  if(props.color.alpha() > 0 || props.fillColor.isValid() || props.strokeColor.isValid())
    keepHighlighterOpacity();
  Dim sw = node->getFloatAttr("stroke-width", 0);
  if(props.width > 0 && sw > 0) {
    Dim avgScale = node->hasTransform() ? node->getTransform().avgScale() : 1;
    Dim scale = props.width/(sw * avgScale);
    if(scale != 1) {
      if(node->hasExt())
        static_cast<Element*>(node->ext())->scaleWidth(scale, scale);
      else {
        node->setAttr<float>("stroke-width", sw * scale);
        scaleNodeDashes(node, scale);
      }
    }
  }
  // after the width, since a style is sized by the width the node ends up with
  if(!props.dashArray.empty())
    setNodeDashes(node, props.dashArray);
  else if(props.dashStyle >= 0 && node->getColorAttr("stroke", Color::NONE) != Color::NONE) {
    Dim width = node->getFloatAttr("stroke-width", 0);
    if(width > 0) {
      Dim dash, gap;
      ScribblePen::dashFor(props.dashStyle, width, &dash, &gap);
      setNodeDashes(node, props.dashStyle == ScribblePen::DASH_SOLID ? "none" : fstring("%.9g %.9g", dash, gap));
      // a dot is a dash shorter than the line is wide, which a flat cap would all but hide
      if(props.dashStyle == ScribblePen::DASH_DOTTED)
        node->setAttr<int>("stroke-linecap", Painter::RoundCap);
    }
  }
  // TODO: return false if no change to element's properties
  return true;
}

bool Element::setProperties(const StrokeProperties& props)
{
  // a region's colors are the page's paper and rule colors (Page::refreshRegions), never ink colors
  if(isRulingRegion())
    return false;
  // applyProperties will only set color if fill or stroke is already present, so make sure one is!
  if(props.color.alpha() > 0 && !node->getAttr("fill") && !isMultiStroke())
    setSvgFillColor(node, Color::BLACK);
  bool changed = applyProperties(props, node);
  if(changed && isShape())
    rebuildShapePath();  // arrowhead size follows stroke-width
  return changed;
}

bool Element::isFilledPenStroke() const
{
  return isPathElement() && !isShape() && node->getColorAttr("stroke", Color::NONE) == Color::NONE
      && (node->hasClass(FLAT_PEN_CLASS) || node->hasClass(ROUND_PEN_CLASS)
          || node->hasClass(CHISEL_PEN_CLASS) || node->hasClass("write-fstroke"));
}

bool Element::convertToStroked()
{
  if(!isFilledPenStroke())
    return false;
  std::vector<PenPoint> pts = toPenPoints();
  if(pts.empty())
    return false;
  // the mean of the drawn width, not the pen's nominal width: under pressure a stroke is mostly
  //  narrower than its pen, and the line should look as heavy as it did
  Dim totalWidth = 0;
  for(const PenPoint& pt : pts)
    totalWidth += pt.dr.dist();
  Dim width = totalWidth > 0 ? totalWidth/pts.size() : node->getFloatAttr("stroke-width", 1);
  Color color = node->getColorAttr("fill").mulAlphaF(node->getFloatAttr("fill-opacity", 1));

  Path2D& path = *static_cast<SvgPath*>(node)->path();
  path.clear();
  for(const PenPoint& pt : pts) {
    if(pt.moveTo() || path.empty())
      path.moveTo(pt.p);
    else
      path.lineTo(pt.p);
  }
  node->setAttr<color_t>("fill", Color::NONE);
  node->removeAttr("fill-opacity");
  setSvgStrokeColor(node, color);
  node->setAttr<float>("stroke-width", width);
  node->setAttr<int>("stroke-linecap", Painter::RoundCap);
  node->setAttr<int>("stroke-linejoin", Painter::RoundJoin);
  for(const char* cls : {FLAT_PEN_CLASS, ROUND_PEN_CLASS, CHISEL_PEN_CLASS, "write-fstroke"})
    node->removeClass(cls);
  node->addClass(STROKE_PEN_CLASS);
  // they describe the filled outline that is gone
  if(m_extra) {
    std::vector<PenPoint>().swap(m_extra->penPoints);
    trimExtra();
  }
  node->invalidate(true);
  return true;
}

static bool erasePenPoints(std::vector<PenPoint>& in, const std::vector<Point>& clip)
{
  //SCRIBBLE_LOG("\n\nStart erase\n");
  //std::vector<PenPoint> in = subject;
  std::vector<PenPoint> out;
  // iterate over edges of clip polygon
  for(size_t cp1 = clip.size() - 1, cp2 = 0; cp2 < clip.size(); cp1 = cp2++) {
    out.reserve(in.size());
    // iterate over edges of subject polygon
    out.push_back(in[0]);
    for(size_t ii = 1; ii < in.size(); ++ii) {
      if(!in[ii].moveTo()) {
        // would this make a difference: Rect::corners(cp1, cp2).intersects(Rect::corners(ii-1, ii))?
        Point x = segmentIntersection(clip[cp1], clip[cp2], in[ii-1].p, in[ii].p);
        if(!x.isNaN()) {
          auto dir = cross(clip[cp2] - clip[cp1], in[ii].p - in[ii-1].p) > 0 ? PenPoint::Entering : PenPoint::Leaving;
          Dim t = (x - in[ii-1].p).dist() / (in[ii].p - in[ii-1].p).dist();
          Point dr = (t*in[ii].dr.dist() + (1-t)*in[ii-1].dr.dist()) * normal(in[ii].p - in[ii-1].p);
          out.emplace_back(x, dr, (Path2D::LineTo | dir));
        }
      }
      out.push_back(in[ii]);
    }
    out.swap(in);
    out.clear();
  }
  // no intersections doesn't mean not touched (e.g. subpath entirely inside erase path, possibly with other
  //  subpaths entirely outside)
  bool touched = false;
  out.reserve(in.size());
  for(size_t ii = 0; ii < in.size();) {
    // determine initial state of erase by finding first intersection; if no intersection, erase iff all
    //  points inside clip
    bool erase = pointInPolygon(clip, in[ii].p);
    for(size_t jj = ii+1; jj < in.size() && !in[jj].moveTo(); ++jj) {
      if(in[jj].intersection()) {
        erase = in[jj].intersection() == PenPoint::Leaving;
        break;
      }
      erase = erase && pointInPolygon(clip, in[jj].p);
    }

    do {
      if(in[ii].intersection()) {
        // inside -> outside: moveTo; outside -> inside: lineTo; note that we clear intersect flag
        out.emplace_back(in[ii].p, in[ii].dr, erase ? Path2D::MoveTo : Path2D::LineTo);
        erase = in[ii].intersection() == PenPoint::Entering;  //!erase;
      }
      else if(!erase)
        out.push_back(in[ii]);
      touched = touched || erase;
    } while(++ii < in.size() && !in[ii].moveTo());
  }
  out.swap(in);
  return touched;
}

// rebuild path from PenPoints
void Element::fromPenPoints(const std::vector<PenPoint>& pts)
{
  Path2D& path = *static_cast<SvgPath*>(node)->path();
  path.clear();
  // caller is expected to handle dirty rect/invalidating bounds
  //node->invalidate(false);

  // we use reserve for getEraseSubPaths, for which path initially has zero capacity
  if(node->hasClass(FLAT_PEN_CLASS)) {
    path.reserve(2*pts.size());
    for(size_t ii = 0; ii < pts.size();) {
      size_t ii0 = ii;
      path.moveTo(pts[ii].p + pts[ii].dr/2);
      for(++ii; ii < pts.size() && !pts[ii].moveTo(); ++ii)
        path.lineTo(pts[ii].p + pts[ii].dr/2);
      for(size_t jj = ii; jj-- > ii0;)
        path.lineTo(pts[jj].p - pts[jj].dr/2);
    }

    //int m = 0;
    //int n = path->isSimple() ? path->size() : 1;
    //for(; n <= path->size(); ++n) {
    //  if(n == path->size() || path->command(n) == PainterPath::MoveTo) {
    //    for(int ii = m, jj = n - 1; ii < jj; ++ii, --jj) {
    //      // recalculate points - compensate for overall scaling to keep stroke width constant
    //      Point center = 0.5*(points[ii] + points[jj]);
    //      Point dr = points[ii] - points[jj];
    //      Point dp(0.5*sx_int*dr.x, 0.5*sy_int*dr.y);
    //      points[ii] = center + dp;
    //      points[jj] = center - dp;
    //    }
    //    m = n;
    //  }
    //}
  }
  else if(node->hasClass(ROUND_PEN_CLASS)) {
    path.reserve(8*pts.size());
    for(size_t ii = 1; ii < pts.size(); ++ii) {
      if(!pts[ii].moveTo())
        FilledStrokeBuilder::addRoundSubpath(path, pts[ii-1].p, std::min(Dim(200), pts[ii-1].dr.dist()),
            pts[ii].p, std::min(Dim(200), pts[ii].dr.dist()));
    }
  }
  else if(node->hasClass(CHISEL_PEN_CLASS)) {
    // dr is the nib: its long axis, as long as the width (toPenPoints()) - upright for the fixed nib
    auto clampedNib = [](const Point& dr) {
      Dim width = dr.dist();
      return width > 200 ? dr*(200/width) : dr;
    };
    path.reserve(7*pts.size());
    for(size_t ii = 1; ii < pts.size(); ++ii) {
      if(!pts[ii].moveTo())
        FilledStrokeBuilder::addChiselNibSubpath(path, pts[ii-1].p, clampedNib(pts[ii-1].dr),
            pts[ii].p, clampedNib(pts[ii].dr));
    }
  }
  else if(node->hasClass(STROKE_PEN_CLASS)) { // if(hasStroke)
    path.reserve(pts.size());
    for(size_t ii = 0; ii < pts.size(); ++ii)
      path.addPoint(pts[ii].p, Path2D::PathCommand(pts[ii].cmd));
  }
}

// storing penPoints in Element might help avoid any numerical issues caused by repeated scaling operations
std::vector<PenPoint> Element::toPenPoints()
{
  const Path2D& path = *static_cast<SvgPath*>(node)->path();
  std::vector<PenPoint> pts;

  if(node->hasClass(FLAT_PEN_CLASS) || node->hasClass("write-fstroke")) {
    pts.reserve(path.size()/2);
    for(int ii = 0, jj = path.size() - 1; ii < jj; ++ii, --jj) {
      Point p = (path.point(ii) + path.point(jj))/2;
      Point dr = path.point(ii) - path.point(jj);
      pts.emplace_back(p, dr, ii == 0 ? Path2D::MoveTo : Path2D::LineTo);
    }
  }
  else if(node->hasClass(ROUND_PEN_CLASS)) {
    pts.reserve(path.size()/8 + 1);  // very conservative
    int ii = 0;
    while(1) {
      while(ii < path.size() && path.command(ii) != Path2D::MoveTo) ++ii;
      if(ii >= path.size()) break;
      Point pt1a = path.point(ii);
      while(ii < path.size() && path.command(ii) != Path2D::LineTo) ++ii;  // skip to end of curve
      if(ii >= path.size()) break;
      Point pt1 = 0.5*(pt1a + path.point(ii-1));  // endpoint of curve
      Point dr1 = path.point(ii-1) - pt1a;
      Point pt2a = path.point(ii);
      ++ii;
      while(ii < path.size() && path.command(ii) != Path2D::LineTo) ++ii;  // skip to end of curve
      if(ii >= path.size()) break;
      Point pt2 = 0.5*(pt2a + path.point(ii-1));  // endpoint of curve
      Point dr2 = path.point(ii-1) - pt2a;
      if(pts.empty())
        pts.emplace_back(pt1, dr1, Path2D::MoveTo);
      pts.emplace_back(pt2, dr2, Path2D::LineTo);
    }
  }
  else if(node->hasClass(CHISEL_PEN_CLASS)) {
    pts.reserve(path.size()/7 + 1);
    // for the round pen, we avoid assumptions about how exactly the arc is constructed, but for chisel pen
    //  we just read points directly: each subpath is three corners of the nib at its start (0..2) and three
    //  at its end (3..5), FilledStrokeBuilder::addChiselNibSubpath().  Of the two edges between a nib's
    //  three corners one is the long one: that is the nib, its axis and width, upright or turned by tilt.
    //  Builds before nibs could turn read only the y of a diagonal - a tilted stroke scaled or erased there
    //  comes back upright, its width the nib's height on the page, but it renders unchanged until then.
    auto nibOf = [](const Point& a, const Point& b, const Point& c) {
      Point first = b - a, second = c - b;
      return first.dist() >= second.dist() ? first : second;
    };
    Point p = (path.point(0) + path.point(2))/2;
    Point dr = FilledStrokeBuilder::orientNib(nibOf(path.point(0), path.point(1), path.point(2)), NULL);
    pts.emplace_back(p, dr, Path2D::MoveTo);
    for(int ii = 0; ii + 5 < path.size(); ii += 7) {
      p = (path.point(ii+3) + path.point(ii+5))/2;
      dr = FilledStrokeBuilder::orientNib(nibOf(path.point(ii+3), path.point(ii+4), path.point(ii+5)), &dr);
      pts.emplace_back(p, dr, Path2D::LineTo);
    }
  }
  else if(node->hasClass(STROKE_PEN_CLASS)) {
    pts.reserve(path.size());
    for(int ii = 0; ii < path.size(); ++ii)
      pts.emplace_back(path.point(ii), Point(0,0), path.command(ii)); // == PainterPath::MoveTo);
  }
  return pts;
}

// we assume caller has already detemined that our bbox intersects eraser bbox
bool Element::freeErase(const Point& prevpos, const Point& pos, Dim radius, const std::vector<Point>* clipTo)
{
  bool touched = false;

  if(isMultiStroke()) {
    for(Element* s : children())
      touched = s->freeErase(prevpos, pos, radius, clipTo) || touched;
  }
  else if(isPathElement()) {
    // The eraser is the capsule swept from prevpos to pos (round ends - this was a rectangle reaching
    //  radius past both ends, so its corners erased ink up to 1.41 radius away), clipped against the
    //  stroke's centre line (the pen points).  The ink reaches half the stroke width past that line, so the
    //  capsule is widened by the half width: the eraser cuts as soon as its edge touches the ink, and what
    //  is left - centre line plus half width, i.e. a round cap at each cut - ends flush with the eraser.
    //  Without this a wide stroke only erased once the eraser reached its middle.
    const Transform2D inv = node->getTransform().inverse();
    const Point a = inv.map(prevpos), b = inv.map(pos);
    const Dim localRadius = radius*inv.avgScale();
    std::vector<PenPoint>& penPoints = extra().penPoints;
    if(penPoints.empty())
      penPoints = toPenPoints();
    // the width of the ink where the eraser is: the widest pen segment within reach (pressure varies it)
    Dim halfWidth = 0;
    if(node->hasClass(STROKE_PEN_CLASS))
      halfWidth = node->getFloatAttr("stroke-width", 0)/2;
    else {
      for(size_t ii = 1; ii < penPoints.size(); ++ii) {
        if(penPoints[ii].moveTo())
          continue;
        Dim segHalf = std::max(penPoints[ii-1].dr.dist(), penPoints[ii].dr.dist())/2;
        if(segHalf > halfWidth && segmentDist2(a, b, penPoints[ii-1].p, penPoints[ii].p)
            < (localRadius + segHalf)*(localRadius + segHalf))
          halfWidth = segHalf;
      }
    }
    std::vector<Point> eraser = capsulePolygon(a, b, localRadius + halfWidth);
    if(clipTo) {
      std::vector<Point> localClip;
      for(const Point& corner : *clipTo)
        localClip.push_back(inv.map(corner));
      eraser = clipToConvex(eraser, localClip);
      if(eraser.empty())
        return false;
    }
    if(polygonArea(eraser) > 0)
      std::reverse(eraser.begin(), eraser.end());

    if(!penPoints.empty())
      touched = erasePenPoints(penPoints, eraser);
    if(touched) {
      fromPenPoints(penPoints);
      // for wide stroke, dirty area may be larger than eraser bbox, so we just have to dirty whole stroke
      node->invalidate(false);  //node->invalidateBounds(false);  // we assume caller will take care of dirty rect
    }
    else if(penPoints.empty())
      trimExtra();
  }
  else if(node->type() == SvgNode::IMAGE) {
    SvgImage* imagenode = static_cast<SvgImage*>(node);
    // the ruled free eraser never cut images (an image is not on a line)
    if(clipTo || !ERASE_IMAGES || !imagenode->m_linkStr.empty())  // can't modify referenced images
      return false;
    //Painter painter(img);
    //painter.setPen(Brush(Color::NONE));
    //painter.setBrush(Brush(Color::BLACK));
    //painter.setCompositionMode(Painter::CompositionMode_Clear);
    //PainterPath eraser;
    //eraser.addEllipse(pos.x, pos.y, radius, radius);
    //painter.beginFrame();
    //painter.drawImage(Rect::wh(img->width, img->height), *img);
    //painter.drawPath(eraser);
    //painter.endFrame();

    Image* image = imagenode->image();
    Rect bounds = imagenode->viewport(); //bounds();
    unsigned int* pixels = image->pixels();

    const int hpixels = image->width;
    const int vpixels = image->height;
    const Dim sx = bounds.width()/hpixels;
    const Dim sy = bounds.height()/vpixels;

    Transform2D tf = node->getTransform() * Transform2D(sx, 0, 0, sy, bounds.left, bounds.top);

    const Dim radius2 = radius*radius;
    // translate pos to a pixel position
    const Rect r = tf.inverse().mapRect(Rect::corners(prevpos, pos).pad(radius));
    const int x0 = std::max(int(r.left + 0.5), 0);
    const int x1 = std::min(int(r.right + 0.5), hpixels-1);
    const int y0 = std::max(int(r.top + 0.5), 0);
    const int y1 = std::min(int(r.bottom + 0.5), vpixels-1);
    for(int y = y0; y <= y1; y++) {
      for(int x = x0; x <= x1; x++)
        // only clear alpha ... clearing RGB too (to black) gives ugly border due to GL_LINEAR interpolation
        if(distToSegment2(prevpos, pos, tf.map(Point(x + 0.5, y + 0.5))) < radius2)  //Point((x + 0.5)/sx + bounds.left, (y + 0.5)/sy + bounds.top)) < radius2)
          pixels[y*hpixels + x] &= ~Color::A;
    }
    touched = true;

    // we assume caller will set dirty rect, so we don't have to redraw whole image
    //node->setDirty(SvgNode::PIXELS_DIRTY);
    image->invalidate();
  }
  return touched;
}

// like freeErase(prevpos, pos, radius) above, but erases against a fixed axis-aligned rect instead of a
//  capsule swept between two points - used for the ruled free eraser, which erases only the portion of ink
//  falling within the current ruled line's row (so e.g. a descender dipping into the next line is left alone)
bool Element::freeErase(const Rect& rect)
{
  return freeErase(std::vector<Point>{ Point(rect.left, rect.top), Point(rect.right, rect.top),
      Point(rect.right, rect.bottom), Point(rect.left, rect.bottom) });
}

bool Element::freeErase(const std::vector<Point>& poly)
{
  bool touched = false;

  if(isMultiStroke()) {
    for(Element* s : children())
      touched = s->freeErase(poly) || touched;
  }
  else if(isPathElement() && poly.size() >= 3) {
    Path2D eraser;
    eraser.moveTo(poly[0]);
    for(size_t ii = 1; ii < poly.size(); ++ii)
      eraser.lineTo(poly[ii]);
    eraser.closeSubpath();
    eraser.transform(node->getTransform().inverse());
    if(polygonArea(eraser.points) > 0)
      std::reverse(eraser.points.begin(), eraser.points.end());

    std::vector<PenPoint>& penPoints = extra().penPoints;
    if(penPoints.empty())
      penPoints = toPenPoints();
    if(!penPoints.empty())
      touched = erasePenPoints(penPoints, eraser.points);
    if(touched) {
      fromPenPoints(penPoints);
      node->invalidate(false);
    }
    else if(penPoints.empty())
      trimExtra();
  }
  return touched;
}

std::vector<Element*> Element::getEraseSubPaths()
{
  if(isMultiStroke()) {
    Element* c = cloneNode();
    // delete children of copy
    while(!c->containerNode()->children().empty()) {
      SvgNode* node0 = c->containerNode()->children().front();
      c->containerNode()->removeChild(node0);
      delete node0;
    }

    for(Element* s : children()) {
      for(Element* t : s->getEraseSubPaths())
        c->addChild(t);
    }
    if(c->containerNode()->children().empty()) {
      c->deleteNode();
      return {};
    }
    return {c};
  }

  if(!isPathElement() || !m_extra || m_extra->penPoints.empty())
    return {};
  // don't copy path when cloning!
  static_cast<SvgPath*>(node)->path()->clear();
  node->invalidate(false);

  std::vector<Element*> pieces;
  std::vector<PenPoint> pts;
  pts.swap(m_extra->penPoints);
  trimExtra();
  auto a = pts.begin();
  for(auto b = a; b != pts.end();) {
    if(++b == pts.end() || b->moveTo()) {
      Element* s = cloneNode();
      std::vector<PenPoint>& piecePts = s->extra().penPoints;
      piecePts.assign(a, b);
      a = b;
      s->fromPenPoints(piecePts);
      // if we set com to NaN, we have to do removeAttr("__comx/y")
      s->setCom(s->bbox().center());  //Point(NaN, NaN));
      // the erase is over; a piece is a single run, which toPenPoints() normally reads back from its path,
      //  and keeping the cache would hold 40 bytes per point for good on top of the path
      s->releasePenPoints();
      pieces.push_back(s);
    }
  }
  return pieces;
}

void Element::releasePenPoints()
{
  if(isMultiStroke()) {
    for(Element* s : children())
      s->releasePenPoints();
  }
  if(!m_extra || m_extra->penPoints.empty())
    return;
  // only a cache the path gives back: toPenPoints() misreads some outlines - a round pen segment so thin
  //  that its cap was drawn as a line has no curve to find - and the cache is then the only true copy.
  //  Equal up to rounding is enough (an ulp of difference is what a reload gives as well).
  const std::vector<PenPoint>& cache = m_extra->penPoints;
  std::vector<PenPoint> rebuilt = toPenPoints();
  if(rebuilt.size() != cache.size())
    return;
  // round and chisel outlines are drawn from the width alone, flat ones from the full vector, and a
  //  stroked path not from the pen points' widths at all
  bool noWidth = node->hasClass(STROKE_PEN_CLASS);
  bool widthOnly = node->hasClass(ROUND_PEN_CLASS);
  // a chisel's nib is its axis as well (tilt), either way round
  bool nibAxis = node->hasClass(CHISEL_PEN_CLASS);
  const Dim tol = 1E-6;
  for(size_t ii = 0; ii < cache.size(); ++ii) {
    const PenPoint& c = cache[ii];
    const PenPoint& r = rebuilt[ii];
    if((c.cmd & 0xFF) != (r.cmd & 0xFF) || (c.p - r.p).dist() > tol)
      return;
    if(noWidth)
      continue;
    if(nibAxis) {
      if(std::min((c.dr - r.dr).dist(), (c.dr + r.dr).dist()) > tol)
        return;
    }
    else if(widthOnly ? std::abs(c.dr.dist() - r.dr.dist()) > tol : (c.dr - r.dr).dist() > tol)
      return;
  }
  std::vector<PenPoint>().swap(m_extra->penPoints);
  trimExtra();
}

bool Element::isHyperRef() const
{
  // && static_cast<SvgG*>(node)->groupType == SvgNode::A
  return node->type() == SvgNode::G && node->hasClass("hyperref");
}

const char* Element::href() const
{
  if(!isHyperRef())
    SCRIBBLE_LOG("Warning: requesting href for invalid node!");
  //SvgNode* a = structureNode()->selectFirst("a");
  // SVG 2 spec states href overrides xlink:href, so maybe we should reverse this
  const char* s = node->getStringAttr("xlink:href");
  if(!s)
    s = node->getStringAttr("href");
  return s;
}

void Element::sethref(const char* s)
{
  if(!isHyperRef())
    SCRIBBLE_LOG("Warning: sethref() called on invalid node!");
  node->setAttr(SvgAttr("xlink:href", s, SvgAttr::XMLSrc | SvgAttr::NoSerialize));
  //node->setAttribute("xlink:href", s);
  //if(s[0] != '#')
  //  node->setAttribute("target", "_top");
}

void Element::setSelected(const Selection* l)
{
  auto olddraw = m_selection ? m_selection->drawType() : Selection::STROKEDRAW_NORMAL;
  auto newdraw = l ? l->drawType() : Selection::STROKEDRAW_NORMAL;
  m_selection = l;
  if(newdraw == Selection::STROKEDRAW_NONE || olddraw == Selection::STROKEDRAW_NONE)
    node->setDisplayMode(newdraw == Selection::STROKEDRAW_NONE ? SvgNode::AbsoluteMode : SvgNode::BlockMode);
  else if(olddraw != newdraw)
    node->setDirty(SvgNode::PIXELS_DIRTY);
}

void Element::scaleWidth(Dim sx_int, Dim sy_int)
{
  if(!isPathElement())
    return;

  node->invalidate(false);
  Dim sw = node->getFloatAttr("stroke-width", 1);
  Dim scale = std::sqrt(std::abs(sx_int * sy_int));
  node->setAttr<float>("stroke-width", sw * scale);
  scaleNodeDashes(node, scale);
  // an arrowhead is sized from the stroke width, so the path has to follow it
  if(isShape())
    rebuildShapePath();
  // nothing else to do for stroked element
  if(node->getColorAttr("stroke", Color::NONE) != Color::NONE)
    return;

  // this will be a no-op except for known Write path types
  std::vector<PenPoint>& penPoints = extra().penPoints;
  if(penPoints.empty())
    penPoints = toPenPoints();
  for(PenPoint& p : penPoints) {
    p.dr.x *= sx_int;
    p.dr.y *= sy_int;
  }
  if(!penPoints.empty())
    fromPenPoints(penPoints);
  // a selection keeps the cache until it lets go (Selection::clear()); nothing else will want it again
  if(!m_selection)
    releasePenPoints();
  trimExtra();
}

void Element::applyTransform(const ScribbleTransform& tf)
{
  if(tf.isIdentity())
    return;
  // a pure translate of a path whose painted transform is already a pure deferred translate (or none)
  //  moves its styled bounds by exactly tf's offset (Element::applyStyle applies the pending transform in
  //  root space, the space bounds are cached in), so shift the cached bounds below instead of leaving them
  //  to be recomputed for every dirty rect while a selection is dragged (see pen-and-tools.md)
  // (this runs per stroke per move event, so it is kept to plain compares - see perf_move_selection)
  Extra& ext = extra();
  const Rect oldBounds = node->m_cachedBounds;
  const bool shiftBounds = tf.isTranslate() && tf.internalScale[0] == 1 && tf.internalScale[1] == 1
      && ext.pendingTransform.isTranslate() && ext.pendingTransform.internalScale[0] == 1
      && ext.pendingTransform.internalScale[1] == 1 && (ext.applyPending || ext.pendingTransform.isIdentity())
      && oldBounds.left <= oldBounds.right && oldBounds.top <= oldBounds.bottom  // Rect::isValid()
      && node->type() == SvgNode::PATH;
  ext.pendingTransform = tf * ext.pendingTransform;
  ext.applyPending = false;  // will be set to true if none of special cases below apply
  if(!m_com.isNaN())
    m_com = tf.map(m_com);
  node->invalidate(true);
  // we've redefined internal scale to mean additional scale on top of scale from tf
  Dim sx_int = tf.internalScale[0];
  Dim sy_int = tf.internalScale[1];

  if(isMultiStroke()) {
    for(Element* s : children())
      s->applyTransform(tf);
  }
  else if(node->type() == SvgNode::IMAGE && (sx_int == 0 || sy_int == 0 || std::isinf(sx_int) || std::isinf(sy_int))) {
    // internalScale == 0 or inf indicates crop
    SvgImage* svgimg = static_cast<SvgImage*>(node);
    if(!svgimg->getTransform().isIdentity()) {
      svgimg->m_bounds = svgimg->getTransform().mapRect(svgimg->m_bounds);
      svgimg->setTransform(Transform2D());
    }
    // get transform mapping viewport to srcRect
    Dim sx = svgimg->srcRect.width()/svgimg->m_bounds.width();
    Dim sy = svgimg->srcRect.height()/svgimg->m_bounds.height();
    Transform2D srctf = Transform2D::translating(-svgimg->m_bounds.origin()).scale(sx, sy).translate(svgimg->srcRect.origin());
    //Rect testr = srctf.mapRect(svgimg->m_bounds);
    //Transform2D srctf(sx, 0, 0, sy, (1 - sx)*scaleOrigin.x, (1 - sy)*scaleOrigin.y);
    svgimg->m_bounds = tf.mapRect(svgimg->m_bounds);
    svgimg->srcRect = srctf.mapRect(svgimg->m_bounds);
  }
  else if(isRulingRegion()) {
    // like a shape, the parameters are transformed and the children regenerated; the region UI only makes
    //  similarities without reflection (move/rotate/uniform positive scale), which the parameters express
    //  exactly - anything else is approximated by RulingRegionParams::transform()
    Transform2D pttf = node->getTransform().inverse() * tf.tf() * node->getTransform();
    RulingRegionParams params = ext.region;
    params.transform(pttf);
    setRegionParams(params);
  }
  else if(isShape()) {
    // spec 7.8: the generic path branch below would rewrite the geometry and leave the descriptor stale,
    //  so the shape must never reach it - the descriptor itself is transformed and the path regenerated
    bool bboxShape = ext.shape.id == SHAPE_BOX || ext.shape.id == SHAPE_ELLIPSE;
    if(tf.isRotating() && bboxShape) {
      dropShape();  // a rotated axis-aligned rect is not representable in the descriptor
      ext.applyPending = true;
    }
    else if(tf.isRotating() || !(approxEq(sx_int, 1, 1E-7) && approxEq(sy_int, 1, 1E-7))) {
      Transform2D pttf = node->getTransform().inverse() * tf.tf() * node->getTransform();
      ShapeParams params = ext.shape;
      for(Point& p : params.points)
        p = pttf.map(p);
      // a non-uniform scale legitimately makes rx and ry diverge; that is representable, so keep it
      params.rx *= std::abs(tf.xscale());
      params.ry *= std::abs(tf.yscale());
      // a chisel shape's nib turns with it, like a chisel stroke's (whose corners are transformed)
      if(params.chisel && tf.isRotating()) {
        Point axis = FilledStrokeBuilder::nibAxisForAngle(params.nibAngle);
        params.nibAngle = FilledStrokeBuilder::nibAngleOf(pttf.map(axis) - pttf.map(Point(0, 0)));
      }
      setShapeParams(params);
    }
    else
      ext.applyPending = true;  // pure translate: node transform, descriptor stays node-local
  }
  else if(isPathElement() && !tf.isRotating() && !(approxEq(sx_int, 1, 1E-7) && approxEq(sy_int, 1, 1E-7))) {
    SvgPath* pathnode = static_cast<SvgPath*>(node);
    // we assume rotation is never combined with scaling
    // this is basically a hack that assumes this case can only happen via Selection
    Transform2D pttf = node->getTransform().inverse() * tf.tf() * node->getTransform();
    if(node->hasClass(FLAT_PEN_CLASS) || node->hasClass(ROUND_PEN_CLASS) || node->hasClass(CHISEL_PEN_CLASS)) {
      std::vector<PenPoint>& penPoints = ext.penPoints;
      if(penPoints.empty())
        penPoints = toPenPoints();
      for(PenPoint& p : penPoints) {
        p.p = pttf.map(p.p);
        if(tf.yscale() < 0)  // note x flipped for y scale < 0 (and y for x scale < 0)
          p.dr.x = -p.dr.x;
        if(tf.xscale() < 0)
          p.dr.y = -p.dr.y;
      }
      if(!penPoints.empty())
        fromPenPoints(penPoints);
    }
    else  // this will apply to any stroked path ... limit to STROKE_PEN_CLASS?
      pathnode->path()->transform(pttf);
    if(tf.xscale() != tf.yscale() && pathnode->pathType() == SvgNode::CIRCLE)
      pathnode->m_pathType = SvgNode::PATH;
  }
  else
    ext.applyPending = true;
  // invalidate() above still marked the node BOUNDS_DIRTY and cleared the parents' bounds, so the dirty
  //  rect unites the old rendered bounds with these
  if(shiftBounds && ext.applyPending) {
    const Dim dx = tf.xoffset(), dy = tf.yoffset();
    const Rect shifted = Rect::ltrb(oldBounds.left + dx, oldBounds.top + dy, oldBounds.right + dx, oldBounds.bottom + dy);
#ifdef DEBUG_CACHED_BOUNDS
    // usvg's debug build recomputes every bounds() and asserts the cache matches *exactly*, but the shift
    //  is only exact to rounding (~1E-13), so check it within a tolerance and cache the recomputed box
    //  instead (see tests.md)
    const Rect exact = node->bounds();
    ASSERT(approxEq(shifted.left, exact.left, 1E-4) && approxEq(shifted.top, exact.top, 1E-4)
        && approxEq(shifted.right, exact.right, 1E-4) && approxEq(shifted.bottom, exact.bottom, 1E-4)
        && "Shifted cached bounds are wrong!");
#else
    node->m_cachedBounds = shifted;
#endif
  }
}

void Element::resetTransform()
{
  if(!m_extra)
    return;
  applyTransform(m_extra->pendingTransform.inverse());
  m_extra->pendingTransform.reset();
  trimExtra();
}

void Element::commitTransform()
{
  if(!m_extra || m_extra->pendingTransform.isIdentity())
    return;
  if(isMultiStroke()) {
    for(Element* s : children())
      s->commitTransform();
  }
  else if(m_extra->applyPending)
    node->setTransform(m_extra->pendingTransform.tf() * node->getTransform());
  m_extra->pendingTransform.reset();
  m_extra->applyPending = false;
  // a selection keeps the pen point cache across its drags until it lets go (Selection::clear()); a
  //  transform from anywhere else (undo, sync) is done once this returns
  if(!m_selection)
    releasePenPoints();
  trimExtra();
}

// the attributes serializeAttr() writes after __comx/__comy
static bool isPostComAttr(const SvgAttr& attr)
{
  const char* name = attr.name();
  return strncmp(name, "__rr", 4) == 0 || strncmp(name, "__shape", 7) == 0
      || strcmp(name, "__layer") == 0 || strcmp(name, "__timestamp") == 0;
}

// index of the first of node's XML attributes that serializeAttr() writes after __comx/__comy, or -1
static int firstPostComAttr(const SvgNode* node)
{
  const std::vector<SvgAttr>& attrs = node->attrs;
  for(size_t ii = 0; ii < attrs.size() && attrs[ii].src() == SvgAttr::XMLSrc; ++ii) {
    if(isPostComAttr(attrs[ii]))
      return int(ii);
  }
  return -1;
}

// __comx/__comy duplicate m_com, and a stroke would carry the two attributes (80 bytes) for good just to
//  keep their place in the file.  Where that place is fixed by the attributes after them - all of them
//  ones serializeAttr() writes after __comx/__comy, at least one, and none before - they are dropped and
//  serializeAttr() writes them from m_com right there, so the file comes out byte for byte the same.
void Element::stripComAttrs()
{
  std::vector<SvgAttr>& attrs = node->attrs;
  if(m_com.isNaN() || attrs.size() < 3)
    return;
  size_t xmlEnd = 0;
  while(xmlEnd < attrs.size() && attrs[xmlEnd].src() == SvgAttr::XMLSrc)
    ++xmlEnd;
  size_t ix = 0;
  while(ix < xmlEnd && !attrs[ix].nameIs("__comx")) {
    if(isPostComAttr(attrs[ix]))
      return;
    ++ix;
  }
  if(ix + 2 >= xmlEnd || !attrs[ix+1].nameIs("__comy"))
    return;
  for(size_t jj = ix + 2; jj < xmlEnd; ++jj) {
    if(!isPostComAttr(attrs[jj]))
      return;
  }
  attrs.erase(attrs.begin() + ix, attrs.begin() + ix + 2);
  // not shrink_to_fit(): without exceptions libstdc++ makes that a no-op
  std::vector<SvgAttr>(std::make_move_iterator(attrs.begin()), std::make_move_iterator(attrs.end())).swap(attrs);
  m_comStripped = true;
}

// the normal and preferred way to handle attributes not subject to CSS and that we wish to store directly in
//  ext is to provide createExt to SvgParser, but for legacy reasons we will instead read from string
//  attribute and update string attribute when serializing
void Element::updateFromNode()
{
  m_com.x = toReal(node->getStringAttr("__comx"), m_com.x);
  m_com.y = toReal(node->getStringAttr("__comy"), m_com.y);
  const char* ts = node->getStringAttr("__timestamp");
  if(ts && ts[0])
    m_timestamp = strtoull(ts, NULL, 0);
  // absent __layer means the default layer, which is what every document written before layers
  //  existed - and every element of one - is on
  const char* layerstr = node->getStringAttr("__layer");
  m_layer = layerstr && layerstr[0] ? int(strtol(layerstr, NULL, 0)) : LayerList::DEFAULT_LAYER;
  stripComAttrs();
  if(node->type() == SvgNode::G && node->hasClass(RULING_REGION_CLASS)) {
    RulingRegionParams params;
    parseRegionPoints(node->getStringAttr("__rrpts"), params.corners);
    std::vector<Point> origin;
    parseRegionPoints(node->getStringAttr("__rrorigin"), origin);
    params.origin = origin.empty() ? (params.corners.empty() ? Point(0, 0) : params.corners[0]) : origin[0];
    params.angle = toReal(node->getStringAttr("__rrangle"), 0)*M_PI/180;
    params.xRuling = std::max(Dim(0), toReal(node->getStringAttr("__rrxruling"), 0));
    params.yRuling = std::max(Dim(0), toReal(node->getStringAttr("__rryruling"), 0));
    params.dotRadius = std::max(Dim(0), toReal(node->getStringAttr("__rrdotradius"), 0));
    params.staff = toReal(node->getStringAttr("__rrstaff"), 0) != 0;
    params.opaque = toReal(node->getStringAttr("__rropaque"), 1) != 0;
    params.outline = toReal(node->getStringAttr("__rroutline"), 0) != 0;
    params.axes = toReal(node->getStringAttr("__rraxes"), 0) != 0;
    // uneven lines: the user's marks; sanitize() derives the lines by the gap rule
    parseRegionValues(node->getStringAttr("__rrlines"), params.lineMarks);
    // uneven turned off: the marks kept for turning it on again, from their own point
    parseRegionValues(node->getStringAttr("__rrlinesoff"), params.inactiveMarks);
    std::vector<Point> inactiveOrigin;
    parseRegionPoints(node->getStringAttr("__rrlinesoffat"), inactiveOrigin);
    if(!inactiveOrigin.empty())
      params.inactiveMarksOrigin = inactiveOrigin[0];
    else
      params.inactiveMarks.clear();
    // a build that saw only a plain <g> may have moved it with a transform attribute; fold that into the
    //  parameters, which are otherwise always in page coordinates
    if(node->hasTransform()) {
      params.transform(node->getTransform());
      node->setTransform(Transform2D());
    }
    params.sanitize();
    if(params.isValid()) {
      // the region keeps the __layer it was read with: it is paper, but paper on a layer, stacked within
      //  that layer's run by the size rule (Page::regionInsertPos)
      extra().region = params;
      rebuildRegion();
    }
    return;
  }
  // shape descriptor; when present the rendered path is regenerated from it rather than trusted
  int aliasFlags = 0;
  Dim aliasTight = -1;
  bool chiselShape = false;
  const char* shapeStr = stripChiselShapePrefix(node->getStringAttr("__shape"), &chiselShape);
  int shapeid = shapeIdByStringId(shapeStr, &aliasFlags, &aliasTight);
  const ShapeDef* def = shapeDef(shapeid);
  if(def && isPathElement()) {
    ShapeParams shape;
    shape.id = shapeid;
    shape.chisel = chiselShape;
    if(chiselShape)
      shape.nibAngle = ScribblePen::normalizedNibAngle(toReal(node->getStringAttr("__shapenib"), ScribblePen::UPRIGHT_NIB_ANGLE));
    parseShapePoints(node->getStringAttr("__shapepts"), shape.points);
    shape.rx = toReal(node->getStringAttr("__shaperx"), 0);
    shape.ry = toReal(node->getStringAttr("__shapery"), 0);
    shape.tightness = toReal(node->getStringAttr("__shapetight"), 0);
    if(aliasTight >= 0)
      shape.tightness = aliasTight;
    const char* flags = node->getStringAttr("__shapeflags");
    shape.flags = (flags && flags[0] ? int(strtol(flags, NULL, 0)) : 0) | aliasFlags;
    if(int(shape.points.size()) < def->minPoints) {
      if(m_extra)
        m_extra->shape = ShapeParams();  // descriptor is unusable; keep the path as saved
    }
    else {
      extra().shape = std::move(shape);
      rebuildShapePath();
    }
  }
}

// the path is a cache of the descriptor, so it is regenerated rather than edited
void Element::rebuildShapePath()
{
  if(!isShape() || !isPathElement())
    return;
  ShapeParams& shape = m_extra->shape;
  shape.strokeWidth = node->getFloatAttr("stroke-width", 1);
  Path2D* path = static_cast<SvgPath*>(node)->path();
  *path = buildShapePath(shape);
  // a chisel shape is the outline a chisel pen would draw along it, with its one nib (filled, not stroked)
  if(shape.chisel)
    *path = FilledStrokeBuilder::chiselOutline(*path,
        FilledStrokeBuilder::nibAxisForAngle(shape.nibAngle)*shape.strokeWidth);
  // not releasePenPoints(): this runs inside applyTransform(), which holds on to the Extra
  std::vector<PenPoint>().swap(m_extra->penPoints);
  node->invalidate(false);
}

// neither trims the Extra: both run inside applyTransform(), which holds on to it
void Element::setShapeParams(const ShapeParams& params)
{
  if(params.isValid() || m_extra)
    extra().shape = params;
  rebuildShapePath();
}

void Element::setRegionParams(const RulingRegionParams& params)
{
  if(params.isValid() || m_extra)
    extra().region = params;
  rebuildRegion();
}

// The children: [0] the paper, filled in the page color when opaque, [1] the rule lines (stroked) or
//  dots (filled) in the rule color, [2] the border, stroked in the rule color when outline is on (an
//  empty path otherwise).  They are what an older build of Write draws, so a document with
//  regions still looks right there - it just treats the region as an ordinary group.
void Element::rebuildRegion(Color paper, Color rule)
{
  SvgContainerNode* g = containerNode();
  if(!g || !isRulingRegion())
    return;
  const RulingRegionParams& region = m_extra->region;
  SvgPath* paperNode = NULL;
  SvgPath* rulesNode = NULL;
  SvgPath* outlineNode = NULL;
  SvgPath* axesNode = NULL;
  SvgG* labelsNode = NULL;
  for(SvgNode* child : g->children()) {
    if(child->type() == SvgNode::G && child->hasClass("rr-labels")) labelsNode = static_cast<SvgG*>(child);
    if(child->type() != SvgNode::PATH) continue;
    if(child->hasClass("rr-axes")) axesNode = static_cast<SvgPath*>(child);
    if(child->hasClass("rr-paper")) paperNode = static_cast<SvgPath*>(child);
    else if(child->hasClass("rr-rules")) rulesNode = static_cast<SvgPath*>(child);
    else if(child->hasClass("rr-outline")) outlineNode = static_cast<SvgPath*>(child);
  }
  if(!paper.isValid())
    paper = paperNode ? parseColor(paperNode->getStringAttr("__rrpaper", "#fff")) : Color(Color::WHITE);
  // the rule color keeps its alpha (the page's rule lines are usually translucent), which the stroke or
  //  fill attribute alone would drop, so it is kept whole beside the paper color
  if(!rule.isValid())
    rule = rulesNode ? parseColor(rulesNode->getStringAttr("__rrrule", "#ff0000ff")) : Color(Color::BLUE);
  if(!paperNode) {
    paperNode = new SvgPath;
    paperNode->addClass("rr-paper");
    g->addChild(paperNode, g->firstChild());
  }
  if(!rulesNode) {
    rulesNode = new SvgPath;
    rulesNode->addClass("rr-rules");
    g->addChild(rulesNode);
  }

  *paperNode->path() = region.outlinePath();
  // the paper color is kept on the node even when transparent, so toggling opaque back on restores it
  paperNode->setAttr("__rrpaper", fstring("#%06X", paper.rgb()).c_str());
  setSvgFillColor(paperNode, region.opaque ? paper.opaque() : Color(Color::NONE));
  setSvgStrokeColor(paperNode, Color::NONE);
  paperNode->invalidate(false);

  rulesNode->setAttr("__rrrule", fstring("#%08X", rule.argb()).c_str());
  bool dots = region.dotRadius > 0;
  *rulesNode->path() = dots ? region.dotsPath() : region.linesPath();
  if(dots) {
    setSvgFillColor(rulesNode, rule);
    setSvgStrokeColor(rulesNode, Color::NONE);
    rulesNode->removeAttr("stroke-width");
    rulesNode->removeAttr("vector-effect");
    rulesNode->setAttribute("shape-rendering", "auto");
  }
  else {
    setSvgFillColor(rulesNode, Color::NONE);
    setSvgStrokeColor(rulesNode, rule);
    rulesNode->setAttr<float>("stroke-width", 1);
    rulesNode->setAttribute("vector-effect", "non-scaling-stroke");
    // crisp edges only while the lines are on the pixel grid; a tilted region wants antialiasing
    rulesNode->setAttribute("shape-rendering", std::abs(std::sin(region.angle)) < 1E-9 ? "crispEdges" : "auto");
  }
  rulesNode->invalidate(false);

  if(region.outline && !outlineNode) {
    outlineNode = new SvgPath;
    outlineNode->addClass("rr-outline");
    g->addChild(outlineNode);
  }
  if(outlineNode) {
    // twice a rule line's width, in screen pixels like the lines, so it reads as the region's edge
    //  rather than as one more line at any zoom
    *outlineNode->path() = region.outline ? region.outlinePath() : Path2D();
    setSvgFillColor(outlineNode, Color::NONE);
    setSvgStrokeColor(outlineNode, rule);
    outlineNode->setAttr<float>("stroke-width", 2);
    outlineNode->setAttribute("vector-effect", "non-scaling-stroke");
    outlineNode->setAttribute("stroke-linejoin", "round");
    outlineNode->invalidate(false);
  }

  // coordinate system: axes, arrowheads and ticks (rr-axes), then the tick numbers (rr-labels), both in the
  //  rule color made opaque - the page's rule color is translucent, and the axes must read above the grid
  //  they sit on.  Like the outline, created on first need and emptied (not removed) when turned off.
  if(region.axes && !axesNode) {
    axesNode = new SvgPath;
    axesNode->addClass("rr-axes");
    g->addChild(axesNode);
  }
  if(axesNode) {
    *axesNode->path() = region.axes ? region.axesPath() : Path2D();
    setSvgFillColor(axesNode, Color::NONE);
    setSvgStrokeColor(axesNode, rule.opaque());
    axesNode->setAttr<float>("stroke-width", 3.0f);  // twice the outline, 3x a rule line
    axesNode->setAttribute("vector-effect", "non-scaling-stroke");
    axesNode->setAttribute("stroke-linejoin", "round");
    axesNode->setAttribute("stroke-linecap", "round");
    axesNode->invalidate(false);
  }
  if(region.axes && !labelsNode) {
    labelsNode = new SvgG;
    labelsNode->addClass("rr-labels");
    g->addChild(labelsNode);
  }
  if(labelsNode) {
    // removeChild() returns the next sibling, not the node it removed
    while(SvgNode* oldLabel = labelsNode->firstChild()) {
      labelsNode->removeChild(oldLabel);
      delete oldLabel;
    }
    if(region.axes) {
      RulingFrame frame = region.frame();
      Dim cosAngle = std::cos(frame.angle), sinAngle = std::sin(frame.angle);
      setSvgFillColor(labelsNode, rule.opaque());
      labelsNode->setAttribute("font-family", "satoshi, ui-sans, sans-serif");
      labelsNode->setAttribute("font-size", fstring("%g", double(region.axisLabelFontSize())).c_str());
      for(const AxisLabel& label : region.axisLabels()) {
        SvgText* text = new SvgText();
        text->setAttribute("text-anchor", label.alignEnd ? "end" : "middle");
        // a minus sign, not a hyphen, as a plotted axis is printed
        text->addText(label.value < 0 ? fstring("\xE2\x88\x92%d", -label.value).c_str() : fstring("%d", label.value).c_str());
        // upright in the region's frame, so the numbers turn with a tilted patch
        Point anchor = frame.toPage(label.local);
        text->setTransform(Transform2D(cosAngle, sinAngle, -sinAngle, cosAngle, anchor.x, anchor.y));
        labelsNode->addChild(text);
      }
    }
    labelsNode->invalidate(true);
  }
  // rule lines fade when zoomed out, exactly as the page's do (see applyStyle)
  node->addClass("write-scale-down");
  node->invalidate(true);
}

Element* Element::createRulingRegion(const RulingRegionParams& params, Color paper, Color rule)
{
  SvgG* g = new SvgG;
  g->addClass(RULING_REGION_CLASS);
  Element* region = new Element(g);
  region->setRegionParams(params);
  region->rebuildRegion(paper, rule);
  return region;
}

// Built from nodes rather than parsed from a string, so a tag name needs no escaping.  The color sits on
//  the <g> alone - the pill is the same fill at low opacity - so the selection's color button restyles the
//  whole tag.  The font is on the <text> itself, since its bounds are measured before it has a parent.
static const Dim PAGETAG_FONT_SIZE = 15, PAGETAG_PAD_X = 12, PAGETAG_HEIGHT = 28;
// a to-do tag's checkbox, in the tag's own coordinates: at the left end of the pill, before the name
static const Dim TODO_BOX_SIZE = 14, TODO_BOX_GAP = 7, TODO_BOX_LINE = 1.75;
static const Rect TODO_BOX_RECT = Rect::ltwh(PAGETAG_PAD_X - 2, (PAGETAG_HEIGHT - TODO_BOX_SIZE)/2,
    TODO_BOX_SIZE, TODO_BOX_SIZE);
static const char* TODO_CHECK_CLASS = "write-todo-check";
static const char* PAGETAG_TEXT_CLASS = "write-pagetag-text";

// Built from nodes rather than parsed from a string, so a tag name needs no escaping.  The color sits on
//  the <g> alone - the pill is the same fill at low opacity - so the selection's color button restyles the
//  whole tag.  The font is on the <text> itself, since its bounds are measured before it has a parent.
// A to-do tag's box and tick are filled shapes with no color of their own (the box an outline drawn as a
//  ring with even-odd), for the same reason: a stroke color would be recolored to the tag's fill, and a
//  white tick on a filled box would vanish.  The tick is always there and hidden while open, so ticking a
//  clone of the tag keeps any move, scale or color it was given (ScribbleArea::toggleTodoTag()).
Element* Element::createPageTag(const char* tagId, const char* name, Point topRight, bool todo, bool done)
{
  SvgText* text = new SvgText();
  text->addClass(PAGETAG_TEXT_CLASS);
  text->setAttribute("font-family", "satoshi, ui-sans, sans-serif");
  text->setAttribute("font-size", fstring("%g", PAGETAG_FONT_SIZE).c_str());
  text->addText(fstring("#%s", name).c_str());
  Rect textBounds = text->bounds();
  Dim textWidth = textBounds.isValid() ? textBounds.width() : PAGETAG_FONT_SIZE*strlen(name)*0.55;
  Dim textLeft = PAGETAG_PAD_X + (todo ? TODO_BOX_RECT.width() - 2 + TODO_BOX_GAP : 0);
  Dim width = textLeft + textWidth + PAGETAG_PAD_X;
  // baseline placed so the cap height sits in the middle of the pill
  text->setTransform(Transform2D::translating(textLeft, PAGETAG_HEIGHT/2 + 0.35*PAGETAG_FONT_SIZE));

  // ry does not default to rx
  SvgRect* pill = new SvgRect(Rect::wh(width, PAGETAG_HEIGHT), PAGETAG_HEIGHT/2, PAGETAG_HEIGHT/2);
  pill->setAttr<float>("fill-opacity", 0.16f);

  SvgG* g = new SvgG;
  g->addClass(PAGE_TAG_CLASS);
  g->setAttr("__pagetag", tagId);
  if(todo)
    g->setAttr("__todo", "0");  // makes it a to-do tag; setTodoDone() below gives the real state
  setSvgFillColor(g, Color(0x2F, 0x6B, 0xB8));
  g->addChild(pill);
  if(todo) {
    const Rect& box = TODO_BOX_RECT;
    Dim inset = TODO_BOX_LINE;
    Path2D ring;
    ring.addRect(box);
    ring.addRect(Rect(box).pad(-inset));
    SvgPath* boxNode = new SvgPath(ring);
    boxNode->setAttribute("fill-rule", "evenodd");
    g->addChild(boxNode);
    // a tick as a filled polygon: two bars meeting at the bottom
    Dim left = box.left, top = box.top, size = box.width();
    Path2D tick;
    tick.moveTo(left + 0.20*size, top + 0.50*size);
    tick.lineTo(left + 0.42*size, top + 0.72*size);
    tick.lineTo(left + 0.82*size, top + 0.24*size);
    tick.lineTo(left + 0.90*size, top + 0.34*size);
    tick.lineTo(left + 0.42*size, top + 0.90*size);
    tick.lineTo(left + 0.10*size, top + 0.60*size);
    tick.closeSubpath();
    SvgPath* tickNode = new SvgPath(tick);
    tickNode->addClass(TODO_CHECK_CLASS);
    g->addChild(tickNode);
  }
  g->addChild(text);
  g->setTransform(Transform2D::translating(topRight.x - width, topRight.y));
  Element* tag = new Element(g);
  if(todo)
    tag->setTodoDone(done);
  return tag;
}

void Element::setTodoDone(bool done)
{
  if(!isTodoTag())
    return;
  node->setAttr("__todo", done ? "1" : "0");
  for(SvgNode* child : containerNode()->children()) {
    if(child->hasClass(TODO_CHECK_CLASS))
      child->setDisplayMode(done ? SvgNode::BlockMode : SvgNode::NoneMode);
    // a finished to-do reads as done at a glance
    else if(child->hasClass(PAGETAG_TEXT_CLASS)) {
      if(done)
        child->setAttr<float>("opacity", 0.5f);
      else
        child->removeAttr("opacity");
    }
  }
}

// the outline's width as a share of the strip's: thin enough to read as an edge, never a hairline that
//  vanishes when zoomed out or a band that eats into the strip
static Dim tapeOutlineWidth(Dim width) { return std::min(std::max(width*Dim(0.04), Dim(0.75)), Dim(3)); }

Element* Element::createTape(Point a, Point b, Dim width, Color color, bool solid)
{
  Point dir = b - a;
  Dim len = dir.dist();
  dir = len > 0 ? dir/len : Point(1, 0);
  Point half = Point(-dir.y, dir.x)*(width/2);
  Path2D path;
  path.moveTo(a + half);
  path.lineTo(b + half);
  path.lineTo(b - half);
  path.lineTo(a - half);
  path.closeSubpath();
  SvgPath* svgPath = new SvgPath(path);
  svgPath->addClass(TAPE_CLASS);
  // the outline is always there, in the tape's color: it is the see-through look, and the stroke is where
  //  the color lives while the fill is off (a recolor sets only paint that is present)
  setSvgStrokeColor(svgPath, color.opaque());
  svgPath->setAttr<float>("stroke-width", tapeOutlineWidth(width));
  svgPath->setAttr<int>("stroke-linejoin", Painter::MiterJoin);
  svgPath->setAttr("__tape", "1");
  Element* tape = new Element(svgPath);
  tape->setTapeSolid(solid);
  return tape;
}

void Element::setTapeSolid(bool solid)
{
  if(!isTape())
    return;
  node->setAttr("__tape", solid ? "1" : "0");
  Color color = node->getColorAttr("stroke", Color::NONE);
  if(solid) {
    setSvgFillColor(node, color.opaque());
    node->removeAttr("stroke-dasharray");
  }
  else {
    node->setAttr<color_t>("fill", Color::NONE);
    node->removeAttr("fill-opacity");
    Dim w = node->getFloatAttr("stroke-width", 1);
    node->setAttribute("stroke-dasharray", fstring("%g %g", 4*w, 3*w).c_str());
  }
}

bool Element::tapeHit(Point pos, Dim reach) const
{
  if(!isTape())
    return false;
  const Path2D& path = *static_cast<SvgPath*>(node)->path();
  if(path.size() < 3)
    return false;
  Transform2D tf = node->hasTransform() ? node->getTransform() : Transform2D();
  std::vector<Point> poly;
  for(int ii = 0; ii < int(path.size()); ++ii)
    poly.push_back(tf.map(path.point(ii)));
  // even-odd crossing test, then the distance to each edge for the reach
  bool inside = false;
  size_t n = poly.size();
  for(size_t ii = 0, jj = n - 1; ii < n; jj = ii++) {
    const Point& pi = poly[ii];
    const Point& pj = poly[jj];
    if((pi.y > pos.y) != (pj.y > pos.y) && pos.x < (pj.x - pi.x)*(pos.y - pi.y)/(pj.y - pi.y) + pi.x)
      inside = !inside;
  }
  if(inside)
    return true;
  for(size_t ii = 0, jj = n - 1; ii < n; jj = ii++) {
    Point seg = poly[ii] - poly[jj];
    Dim len2 = seg.x*seg.x + seg.y*seg.y;
    Dim t = len2 > 0 ? std::min(std::max(((pos - poly[jj]).x*seg.x + (pos - poly[jj]).y*seg.y)/len2, Dim(0)), Dim(1)) : 0;
    if(pos.dist(poly[jj] + seg*t) <= reach)
      return true;
  }
  return false;
}

Rect Element::todoBoxRect() const
{
  if(!isTodoTag())
    return Rect();
  return node->hasTransform() ? node->getTransform().mapRect(TODO_BOX_RECT) : TODO_BOX_RECT;
}

void Element::dropShape()
{
  if(!isShape())
    return;
  m_extra->shape = ShapeParams();  // not trimmed here: applyTransform() calls this and holds on to the Extra
  // the attributes are only written by serializeAttr(), but a node parsed from file still carries them
  node->removeAttr("__shape");
  node->removeAttr("__shapepts");
  node->removeAttr("__shaperx");
  node->removeAttr("__shapery");
  node->removeAttr("__shapetight");
  node->removeAttr("__shapeflags");
  node->removeAttr("__shapenib");
}

void Element::serializeAttr(SvgWriter* writer)
{
  if(isHyperRef()) {
    const char* s = href();
    SvgG* a = new SvgG(SvgNode::A);
    a->setAttr("xlink:href", s);
    // add target="_top" since html <object>s are considered iframes, so default behavior would be to only
    //  replace <object> content rather than navigate (whole tab/window) to link target
    if(s && s[0] != '#')
      a->setAttr("target", "_top");
    // transforms are propagated to children on multi-stroke, so this should never actually happen
    if(node->hasTransform())
      a->setTransform(node->getTransform().inverse());
    SvgNode* r = new SvgRect(bbox());
    // we should probably just use opacity="0"
    r->setAttr("fill-opacity", 0.0f);
    r->setAttr("stroke-opacity", 0.0f);
    a->addChild(r);
    containerNode()->addChild(a);
    writer->tempNodes.push_back(a);
  }
  // __comx/__comy go just before the attributes written below, which are appended after them if new: written
  //  from m_com without being stored (stripComAttrs()) unless something other than those attributes might
  //  later be appended after them
  bool writeCom = false;
  if(!m_com.isNaN()) {
    if(node->getAttr("__comx", SvgAttr::XMLSrc) || (!m_comStripped && firstPostComAttr(node) >= 0)) {
      node->setAttr<Dim>("__comx", m_com.x);
      node->setAttr<Dim>("__comy", m_com.y);
      m_comStripped = false;
    }
    else
      writeCom = true;
  }
  if(isRulingRegion()) {
    const RulingRegionParams& region = m_extra->region;
    node->setAttr("__rrpts", serializeRegionPoints(region.corners).c_str());
    node->setAttr("__rrorigin", serializeRegionPoints({region.origin}).c_str());
    // degrees, so a hand-edited file reads naturally; full precision, since sync compares nothing here
    //  but a region transformed by a peer must land exactly where it did locally
    node->setAttr("__rrangle", fstring("%.9g", double(region.angle*180/M_PI)).c_str());
    node->setAttr<Dim>("__rrxruling", region.xRuling);
    node->setAttr<Dim>("__rryruling", region.yRuling);
    if(region.dotRadius > 0)
      node->setAttr<Dim>("__rrdotradius", region.dotRadius);
    else
      node->removeAttr("__rrdotradius");
    // written only when on, so a region without it is byte-identical to before and older builds show lines
    if(region.staff)
      node->setAttr("__rrstaff", "1");
    else
      node->removeAttr("__rrstaff");
    node->setAttr("__rropaque", region.opaque ? "1" : "0");
    // written only when on, so a region without one is byte-identical to before
    if(region.outline)
      node->setAttr("__rroutline", "1");
    else
      node->removeAttr("__rroutline");
    if(region.axes)
      node->setAttr("__rraxes", "1");
    else
      node->removeAttr("__rraxes");
    // Uneven lines: the marks, written only when there are any.  __rryruling and __rrorigin still hold a
    //  sensible even ruling (median pitch, from the first mark), which is what an older build draws.
    if(!region.lineMarks.empty())
      node->setAttr("__rrlines", serializeRegionValues(region.lineMarks).c_str());
    else
      node->removeAttr("__rrlines");
    // Uneven turned off: the kept marks and their point, written only when there are any.  Not __rrlines,
    //  so an older build (and this one) rules the patch evenly, as it looks; the older build leaves the
    //  unknown attributes on the node unless it rewrites the region.
    if(!region.inactiveMarks.empty()) {
      node->setAttr("__rrlinesoff", serializeRegionValues(region.inactiveMarks).c_str());
      node->setAttr("__rrlinesoffat", serializeRegionPoints({region.inactiveMarksOrigin}).c_str());
    }
    else {
      node->removeAttr("__rrlinesoff");
      node->removeAttr("__rrlinesoffat");
    }
  }
  // written only when non-default, so an unlayered document gains no attributes at all.  A region has
  //  one too (it used to be on no layer and draw below every layer, behind a lower layer's image)
  if(m_layer != LayerList::DEFAULT_LAYER)
    node->setAttr("__layer", fstring("%d", m_layer).c_str());
  if(m_timestamp > 0 && !SVG_NO_TIMESTAMP)
    node->setAttr("__timestamp",
        fstring("0x%x%08x", uint32_t(m_timestamp >> 32), uint32_t(m_timestamp)).c_str());
  if(isShape()) {
    const ShapeParams& shape = m_extra->shape;
    node->setAttr("__shape", shapeStringId(shape).c_str());
    if(shape.chisel)
      node->setAttr<Dim>("__shapenib", shape.nibAngle);
    node->setAttr("__shapepts", serializeShapePoints(shape.points).c_str());
    if(shape.rx != 0 || shape.ry != 0) {
      node->setAttr<Dim>("__shaperx", shape.rx);
      node->setAttr<Dim>("__shapery", shape.ry);
    }
    if(shape.tightness != 0)
      node->setAttr<Dim>("__shapetight", shape.tightness);
    if(shape.flags)
      node->setAttr("__shapeflags", fstring("%d", shape.flags).c_str());
  }
  if(writeCom) {
    int ix = firstPostComAttr(node);
    if(ix < 0) {
      // nothing after them to hold their place, so they are kept on the node as they always were
      node->setAttr<Dim>("__comx", m_com.x);
      node->setAttr<Dim>("__comy", m_com.y);
      m_comStripped = false;
    }
    else {
      writer->extraAttrs.emplace_back(size_t(ix),
          SvgAttr("__comx", m_com.x, SvgAttr::XMLSrc | SvgAttr::nameToStdAttr("__comx")));
      writer->extraAttrs.emplace_back(size_t(ix),
          SvgAttr("__comy", m_com.y, SvgAttr::XMLSrc | SvgAttr::nameToStdAttr("__comy")));
      m_comStripped = true;
    }
  }
}

// A marker stroke multiplies (StrokeBuilder::create() writes comp-op).  Ones saved before that have no
//  comp-op, but are recognizable: a chisel tip is the marker's, and only a marker is translucent.  Drawing
//  (applyStyle()) and PDF export multiply them too, rather than a rewrite on load, so the file is untouched.
bool Element::isLegacyMarker(const SvgNode* node)
{
  return node->type() == SvgNode::PATH && node->hasClass(CHISEL_PEN_CLASS) && !node->getAttr("comp-op")
      && node->getFloatAttr("fill-opacity", 1) < 1;
}

// Three generations of marker stroke, all drawn the same way (docs/agent/highlighter.md): the class
//  (written since highlighterOpacity), comp-op multiply alone (written only for markers - StrokeBuilder,
//  Draw Lines/snapped shapes, Noteful import - including ones a recolor had already made opaque), and the
//  pre-multiply chisel stroke.  Recognized here rather than rewritten on load, so opening a document
//  neither dirties it nor costs an undo step.
bool Element::isHighlighter(const SvgNode* node)
{
  if(node->hasClass(HIGHLIGHTER_CLASS))
    return true;
  if(const SvgAttr* compOp = node->getAttr("comp-op"))
    return compOp->intVal() == Painter::CompOp_Multiply;
  return isLegacyMarker(node);
}

// the stored opacity is the fallback for other SVG viewers and older versions (which have no setting):
//  it is what this app showed when the stroke was made
void Element::markHighlighter(SvgNode* node)
{
  node->addClass(HIGHLIGHTER_CLASS);
  node->setAttr<int>("comp-op", Painter::CompOp_Multiply);
  if(node->getColorAttr("fill", Color::NONE) != Color::NONE)
    node->setAttr<float>("fill-opacity", HIGHLIGHTER_OPACITY);
  if(node->getColorAttr("stroke", Color::NONE) != Color::NONE)
    node->setAttr<float>("stroke-opacity", HIGHLIGHTER_OPACITY);
}

void Element::applyStyle(SvgPainter* svgp) const
{
  Painter* painter = svgp->p;
  if(pendingDeferred()) {
    // ideally, we would not have to get inverse of existing transform
    Transform2D tf = node->totalTransform();
    if(!tf.isIdentity())
      painter->transform(tf.inverse() * m_extra->pendingTransform.tf() * tf);
    else
      painter->transform(m_extra->pendingTransform);
  }

  // rulelines shouldn't get bigger when we zoom in (one reason - so they don't look ugly at zooms slightly
  //  above 100%) but should get smaller when we zoom out; move this to a dedicated subclass for rule node?
  if(node->hasClass("write-scale-down")) {
    // because of sqrt, avgScale shows up in profiling, so only compute if necessary
    Dim avgScale = painter->getTransform().avgScale();
    if(avgScale < 1)
      svgp->extraState().strokeOpacity *= avgScale*avgScale;
  }

  // a highlighter's translucency is the preference's, not the file's (docs/agent/highlighter.md); set
  //  after SvgPainter read fill-/stroke-opacity, and only for this node (the state is pushed per node)
  if(isHighlighter(node)) {
    if(painter->compOp() == Painter::CompOp_SrcOver)
      painter->setCompOp(Painter::CompOp_Multiply);
    SvgPainter::ExtraState& state = svgp->extraState();
    state.fillOpacity = state.strokeOpacity = HIGHLIGHTER_OPACITY;
  }

  // selection draw style must be applied to every graphic node individually, so we must ascend to see if any
  //  parent is selected; valid dirtyRect indicates we are drawing, as opposed to calculating bounds
  if(isPathElement() && svgp->dirtyRect.isValid()) {
    const Selection* sel = selection();
    Element* parent = this->parent();
    while(!sel && parent) {
      sel = parent->selection();
      parent = parent->parent();
    }
    if(sel && sel->drawType() == Selection::STROKEDRAW_SEL && !FORCE_NORMAL_DRAW) {
      Dim width = painter->strokeWidth();
      bool hasFill = !painter->fillBrush().isNone();
      bool hasStroke = !painter->strokeBrush().isNone();
      Dim avgScale = painter->getTransform().avgScale();
      if(hasFill && !hasStroke) {
        Color color = painter->fillBrush().color().setAlphaF(svgp->extraState().fillOpacity);
        painter->setStrokeBrush(color);
        painter->setStrokeWidth(width > 0 && width*avgScale < 2 ? width : 2/avgScale);
        SvgPainter::ExtraState& es = svgp->extraState();
        if(!es.dashServer && !es.fillServer && !es.strokeServer) {
          // outline and white fill in SvgPainter's one drawPath: path flattened once, stroke painted first;
          //  strokeOpacity = 1 keeps the outline at the opacity the separate drawPath used
          painter->setFillBrush(Color::WHITE);
          painter->setStrokeUnderFill(true);
          es.strokeOpacity = 1;
        }
        else {
          painter->setFillBrush(Color::NONE);
          painter->drawPath(*static_cast<SvgPath*>(node)->path());
          painter->setStrokeBrush(Color::NONE);
          painter->setFillBrush(Color::WHITE);
        }
        es.fillOpacity = 1;  // opaque to cover internal structure (subpaths)
      }
      else if(hasStroke && !hasFill) {
        // Stroke once with normal color and width + 2, again with white
        painter->setStrokeWidth(width + 2/avgScale);
        painter->drawPath(*static_cast<SvgPath*>(node)->path());
        painter->setStrokeBrush(Color::WHITE);
        painter->setStrokeWidth(width);
      }
    }
  }

#if IS_DEBUG
  if(DEBUG_DRAW_COM && svgp->dirtyRect.isValid() && !m_com.isNaN()) {
    Dim avgScale = painter->getTransform().avgScale();
    painter->save();
    painter->setStrokeBrush(Color::NONE);
    painter->setFillBrush(Color(255, 128, 0));

    Point com = pendingTransform().inverse().map(m_com);
    if(node->hasTransform())
      com = node->getTransform().inverse().map(com);

    painter->drawPath(Path2D().addEllipse(com.x, com.y, 2/avgScale, 2/avgScale));
    painter->restore();
  }
#endif
}
