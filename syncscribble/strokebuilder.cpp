#include "strokebuilder.h"

// removePoints() doesn't really work except for removing all points
// what about post-processing filters?  StrokeBuilder saves list all the points it gets and feeds them to
//  chain of post-processing filters in its finalize

// TODO: we shouldn't recalc filter coeffs for every stroke; instead, filters should be persistant (inited
//  in ScribbleArea::prefsChanged()) and reset themselves in finalize()

StrokeBuilder::~StrokeBuilder()
{
  while(firstProcessor != this) {
    InputProcessor* proc = firstProcessor->next;
    delete firstProcessor;
    firstProcessor = proc;
  }
  if(element)  // for, e.g, PenPreview, which doesn't finish()
    element->deleteNode();
}

// this gives up ownership of Element!
Element* StrokeBuilder::finish()
{
  firstProcessor->finalize();
  Element* elem = element;
  element = NULL;
  return elem;
}

// we take ownership of the processor
void StrokeBuilder::addFilter(InputProcessor* p)
{
  p->next = firstProcessor;
  firstProcessor = p;
}

// needed for Page::migrateLegacyDoc()
Point StrokeBuilder::calcCom(SvgNode* node, Path2D* path)
{
  if(path->empty()) return Point(NaN, NaN);
  // stroke->getBBox() does not include stroke width for stroked paths but does (unavoidably) for filled
  //  paths, so let's just always include stroke width
  Rect bbox = node->bounds();  //stroke->getBBox()
  Dim comy = 0;
  // presently, the only thing to do is calculate the COM of the stroke
  // we'll lose precision if there are many points ... probably not a big deal
  for(int ii = 0; ii < path->size(); ++ii)
    comy += path->point(ii).y;
  // for y, give 1/3 weight each to com, first point, and bbox top
  // just setting com = point[0] is almost perfect, except for capital letters
  // this will probably end up being something user configures according to his or her writing style
  // The biggest improvement to setting COM is the grouping of strokes as they're written (in ScribbleArea)
  return Point(bbox.center().x, (comy/path->size() + path->point(0).y + bbox.top)/3.0);
}

Point StrokeBuilder::calcCom(SvgNode* node, Path2D* path, const Transform2D& toLocal, const Transform2D& toPage)
{
  if(path->empty()) return Point(NaN, NaN);
  Path2D local = *path;
  local.transform(toLocal);
  Rect bbox = local.getBBox();
  Dim sw = node->getFloatAttr("stroke-width", 0);
  if(sw > 0)
    bbox.pad(sw/2);
  Dim comy = 0;
  for(int ii = 0; ii < local.size(); ++ii)
    comy += local.point(ii).y;
  return toPage.map(Point(bbox.center().x, (comy/local.size() + local.point(0).y + bbox.top)/3.0));
}

void StrokeBuilder::finalize()
{
  if(!stroke->empty())
    element->setCom(calcCom(element->node, stroke));
}

StrokeBuilder* StrokeBuilder::create(const ScribblePen& pen)
{
  StrokeBuilder* builder;
  if(pen.hasVarWidth() || pen.hasFlag(ScribblePen::TIP_CHISEL))
    builder = new FilledStrokeBuilder(pen);
  else
    builder = new StrokedStrokeBuilder(pen);
  // a marker multiplies, so the text under it stays as dark as it was - see pen-and-tools.md - and is
  //  drawn at the highlighterOpacity preference whatever its color (highlighter.md)
  if(pen.hasFlag(ScribblePen::DRAW_UNDER))
    Element::markHighlighter(builder->element->node);
  return builder;
}

// builder for stroked (non-pressure sensitive) stroke

StrokedStrokeBuilder::StrokedStrokeBuilder(const ScribblePen& pen) : width(pen.width), dashed(pen.dash > 0)
{
  SvgPath* svgPath = new SvgPath();
  stroke = svgPath->path();
  svgPath->setAttr<color_t>("fill", Color::NONE);
  setSvgStrokeColor(svgPath, pen.color);
  svgPath->setAttr<float>("stroke-width", pen.width);
  // only round cap and join give decent results with freehand input
  // should we consider setting stroke-linecap/-linejoin on content <g> instead of individual strokes?
  // a dot is a dash shorter than the line is wide, which only a round cap turns into a dot
  auto cap = pen.hasFlag(ScribblePen::TIP_FLAT) && pen.dashStyle() != ScribblePen::DASH_DOTTED
      ? Painter::FlatCap : Painter::RoundCap;
  auto join = pen.hasFlag(ScribblePen::TIP_FLAT) ? Painter::MiterJoin : Painter::RoundJoin;
  svgPath->setAttr<int>("stroke-linecap", cap);
  svgPath->setAttr<int>("stroke-linejoin", join);
  if(pen.dash > 0) {
    std::string dashes(pen.gap > 0 ? fstring("%f %f", pen.dash, pen.gap) : fstring("%f", pen.dash));
    svgPath->setAttribute("stroke-dasharray", dashes.c_str());  // dasharray is special, so let parser handle
  }
  svgPath->addClass(Element::STROKE_PEN_CLASS);
  element = new Element(svgPath);
}

void StrokedStrokeBuilder::addPoint(const StrokePoint& pt)
{
  if(stroke->empty())
    stroke->moveTo(pt.x, pt.y);
  else if(stroke->size() == 2 && stroke->point(0) == stroke->point(1))
    stroke->resize(1);
  stroke->lineTo(pt.x, pt.y);
  dirty.rectUnion(stroke->rpoint(2));
  dirty.rectUnion(stroke->rpoint(1));
  element->node->invalidate(false);
}

void StrokedStrokeBuilder::removePoints(int n)
{
  int newsize = (n < 0 || n >= stroke->size()) ? 0 : stroke->size() - n;
  // this complicates line drawing, so disable for now
  //if(n != 0 && stroke->size() == 2 && stroke->point(0) == stroke->point(1)) newsize = 0;
  for(int ii = std::max(0, newsize - 1); ii < stroke->size(); ++ii)
    dirty.rectUnion(stroke->point(ii));
  stroke->resize(newsize);
  element->node->invalidate(false);
}

// A dashed stroke is left alone: its dash pattern is laid out along the path length, and a chord is
//  shorter than the arc it replaces, so the dashes would drift along the stroke by an amount no local
//  deviation bound controls.
bool StrokedStrokeBuilder::simplifyFinished(Element* elem, const StrokeSimplifyParams& params)
{
  if(!params.enabled() || dashed || !simplifyPolyline(*stroke, params))
    return false;
  elem->node->invalidate(false);
  return true;
}

Rect StrokedStrokeBuilder::getDirty()
{
  Rect r = dirty.pad(width/2);
  dirty = Rect();
  return r;
}

// should we have a builder for filled shape? what fill rule? previous code removed 2 May 2019
// - dirtied area is triangle formed by last two points + first point

/*
Builder for FilledStroke

To support variable pressure (and other pen tips such as chisel tip for highlighter), we use "filled strokes",
i.e., we calculate the filled path directly.  This seems to work perfectly for constant width (pressure) and
segments longer than width - but usually neither of these hold for actual usage.  The results are still
acceptable for sufficiently small pen widths (< ~4 Dim), and require only 2x more path points than a simple
stroke.

For wider pen widths, we use a separate subpath for each segment; this greatly simplifies the calculation
and ensures that moving the pen is purely additive, i.e., adding points to the stroke never uncovers a
previously covered pixel.  It also has slightly better rendering performance w/ my nanovg-2 backend.
... unfortunately, we get AA artifacts with nanovg-2 due to overlapping subpaths

In general, both these cases will produce self-intersecting paths (intersection of separate subpaths counts
as path intersection) and we are relying on non-zero winding fill (as opposed to even-odd fill) to effectively
cover the "defects" - but of course the pen's path could always cross itself, so we need the behavior anyway
and there seems to be minimal benefit to doing an exact path union calculation just to remove intersections
from our fill calculation.  Qt's qstroker.cpp appears to use the same trick (vs. exact calculation of stroke)

Tried a few different fns mapping pressure to width, I think the current one gives good results, esp. with
 pressureparam = 2 (1/pressureparam is displayed to user so that higher value means greater sensitivity).
 I think most applications use a linear mapping (equiv to pressureparam = 1).  Quill definitely does
 Nice example: D:\temp\Scribble\samples\IMAG0199.jpg and IMAG0200.jpg
Pressure should be normalized to range of [0, 1]

Square end caps (flat pen): originally decided against these, but with adjustment preventing large changes in
 width over short distances, caps do seem to help supress artifacts from abrupt change in direction near ends
 of stroke.
*/

FilledStrokeBuilder::FilledStrokeBuilder(const ScribblePen& _pen) : pen(_pen)
{
  SvgPath* svgPath = new SvgPath();
  stroke = svgPath->path();
  setSvgFillColor(svgPath, _pen.color);
  svgPath->setAttr<float>("stroke-width", pen.width);
  element = new Element(svgPath);
  style = _pen.hasFlag(ScribblePen::TIP_CHISEL) ? Chisel : (_pen.hasFlag(ScribblePen::TIP_ROUND) ? Round : Flat);
  if(style == Chisel)
    svgPath->addClass(Element::CHISEL_PEN_CLASS);
  else if(style == Round)
    svgPath->addClass(Element::ROUND_PEN_CLASS);
  else
    svgPath->addClass(Element::FLAT_PEN_CLASS);
}

static void addArc(Path2D& path, Dim w, const Point& pc, const Point& p0, const Point& p1, bool ccw)
{
  if(p0 == p1)
    return;
  Dim sweep = calcAngle(p0, pc, p1);
  if(ccw && sweep > 0)
    sweep -= 2*M_PI;
  else if(!ccw && sweep < 0)
    sweep += 2*M_PI;
  if(std::abs(sweep) > degToRad(180.01))
    PLATFORM_LOG("Sweep angle: %f", sweep);
  // if arc distance is short (e.g. less than half Dim), just draw a line
  if(std::abs(sweep)*w/2 < 0.5) {
    path.lineTo(p1);
    return;
  }
  Dim startangle = calcAngle(Point(pc.x + w, pc.y), pc, p0);
  path.addArc(pc.x, pc.y, w/2, w/2, startangle, sweep);
}

void FilledStrokeBuilder::addRoundSubpath(Path2D& path, Point pt1, Dim w1, Point pt2, Dim w2)
{
  Point d12 = pt1 == pt2 ? Point(1, 0) : pt2 - pt1;
  Point n12 = normal(d12);

  path.moveTo(pt1 - n12*w1/2);
  addArc(path, w1, pt1, pt1 - n12*w1/2, pt1 + n12*w1/2, true);
  path.lineTo(pt2 + n12*w2/2);
  addArc(path, w2, pt2, pt2 + n12*w2/2, pt2 - n12*w2/2, true);
  path.closeSubpath();
}

void FilledStrokeBuilder::addChiselSubpath(Path2D& path, Point pt1, Dim w1, Point pt2, Dim w2)
{
  addChiselNibSubpath(path, pt1, Point(0, w1), pt2, Point(0, w2));
}

// The fixed nib was an upright rectangle (w tall, w/CHISEL_ASPECT_RATIO wide) and its segment the hull of
//  the two rectangles: six corners picked by the signs of the motion.  A turned nib is the same in its own
//  frame - along = its long axis u, across = v - so the corners are the old offsets put into that frame.
//  The signs come from pt1's frame, and pt2's nib is first turned to the same side as pt1's (u and -u are
//  the same nib, but the corners picked are not).  When the two nibs differ (tilt, from one sample to the
//  next) the six corners are not quite the hull, by a sliver the joining segments cover.
// For u = (0, 1), v = (1, -0) every product below is exact (x*1, x*0 + y == y), so the fixed nib's outline is
//  bit for bit what it was before nibs could turn - the test references depend on that.
void FilledStrokeBuilder::addChiselNibSubpath(Path2D& path, Point pt1, Point nib1, Point pt2, Point nib2)
{
  Dim w1 = nib1.dist(), w2 = nib2.dist();
  // divided component by component: p/w multiplies by 1/w, and w*(1/w) is not always 1
  // pt1's nib pointing down the page, so an upright nib read back either way round is exactly (0, 1)
  Point u1 = w1 > 0 ? orientNib(Point(nib1.x/w1, nib1.y/w1), NULL) : Point(0, 1);
  Point u2 = w2 > 0 ? Point(nib2.x/w2, nib2.y/w2) : u1;
  if(dot(u1, u2) < 0)
    u2 = -u2;
  Point v1(u1.y, -u1.x), v2(u2.y, -u2.x);
  auto corner = [](const Point& pt, const Point& u, const Point& v, Dim across, Dim along) {
    return Point(pt.x + (across*v.x + along*u.x), pt.y + (across*v.y + along*u.y));
  };
  // w is the extent along the nib (vertical for the fixed nib) and h the extent across it
  Dim h1 = w1/CHISEL_ASPECT_RATIO, h2 = w2/CHISEL_ASPECT_RATIO;
  Point motion = pt2 - pt1;
  Dim sgnx = dot(motion, v1) > 0 ? 1 : -1;
  Dim sgny = dot(motion, u1) < 0 ? 1 : -1;
  path.moveTo(corner(pt1, u1, v1, -sgny*h1/2, -sgnx*w1/2));
  path.lineTo(corner(pt1, u1, v1, -sgnx*h1/2, sgny*w1/2));
  path.lineTo(corner(pt1, u1, v1, sgny*h1/2, sgnx*w1/2));
  path.lineTo(corner(pt2, u2, v2, sgny*h2/2, sgnx*w2/2));
  path.lineTo(corner(pt2, u2, v2, sgnx*h2/2, -sgny*w2/2));
  path.lineTo(corner(pt2, u2, v2, -sgny*h2/2, -sgnx*w2/2));
  path.closeSubpath();
}

Point FilledStrokeBuilder::orientNib(Point nib, const Point* previous)
{
  if(previous ? dot(nib, *previous) < 0 : (nib.y < 0 || (nib.y == 0 && nib.x < 0)))
    return -nib;
  return nib;
}

// The fixed nib at an angle: upright (90) is (0, 1) exactly, not cos/sin of it, so the default pen's outline
//  stays bit for bit what it always was.  y grows down the page, so "counterclockwise as seen" is -y.
Point FilledStrokeBuilder::nibAxisForAngle(Dim degrees)
{
  if(degrees == ScribblePen::UPRIGHT_NIB_ANGLE)
    return Point(0, 1);
  Dim radians = degToRad(degrees);
  return orientNib(Point(std::cos(radians), -std::sin(radians)), NULL);
}

Dim FilledStrokeBuilder::nibAngleOf(Point axis)
{
  if(axis.x == 0)
    return ScribblePen::UPRIGHT_NIB_ANGLE;
  return ScribblePen::normalizedNibAngle(std::atan2(-axis.y, axis.x)*180/M_PI);
}

// Tilt the chisel (TIP_TILT): the nib's long axis lies across the direction the stylus leans - its azimuth,
//  from Qt's xTilt/yTilt in degrees (the Apple Pencil's azimuth and altitude become the same through Qt).
//  A pen held upright has no lean to read (the azimuth is noise), and a device without tilt reports 0, 0.
bool FilledStrokeBuilder::tiltNibAxis(Dim tiltX, Dim tiltY, Point* axisOut)
{
  static constexpr Dim MIN_TILT_DEGREES = 2;
  if(std::hypot(tiltX, tiltY) < MIN_TILT_DEGREES)
    return false;
  auto leanOf = [](Dim degrees) { return std::tan(degToRad(std::min(std::max(degrees, Dim(-85)), Dim(85)))); };
  Point lean(leanOf(tiltX), leanOf(tiltY));
  *axisOut = Point(-lean.y, lean.x)/lean.dist();
  return true;
}

// Without TIP_TILT every sample has the pen's own nib (its angle, upright by default).  With it, a sample
//  without a usable tilt keeps the stroke's previous nib, or the pen's own when there is none yet - so a
//  device without tilt draws exactly the fixed chisel.
Point FilledStrokeBuilder::nibAxis(const StrokePoint& pt) const
{
  if(!pen.hasFlag(ScribblePen::TIP_TILT))
    return nibAxisForAngle(pen.nibAngle);
  const Point* previous = nibs.empty() ? NULL : &nibs.back();
  Point axis;
  if(!tiltNibAxis(pt.tiltX, pt.tiltY, &axis))
    return previous ? *previous : nibAxisForAngle(pen.nibAngle);
  return orientNib(axis, previous);
}

bool FilledStrokeBuilder::lastNibAxis(Point* axisOut) const
{
  if(style != Chisel || nibs.empty())
    return false;
  *axisOut = nibs.back();
  return true;
}

Path2D FilledStrokeBuilder::chiselOutline(const Path2D& centreline, Point nib)
{
  Path2D outline;
  for(const Path2D& subpath : centreline.toFlat().getSubPaths()) {
    if(subpath.empty())
      continue;
    bool drawn = false;
    for(int ii = 1; ii < subpath.size(); ++ii) {
      if(subpath.point(ii) != subpath.point(ii-1)) {
        addChiselNibSubpath(outline, subpath.point(ii-1), nib, subpath.point(ii), nib);
        drawn = true;
      }
    }
    // a line not drawn out yet (the press of Draw Lines) is the nib itself, as a chisel stroke's first point
    if(!drawn)
      addChiselNibSubpath(outline, subpath.point(0), nib, subpath.point(0), nib);
  }
  return outline;
}

// we could consider spliting FilledStrokeBuilder into separate classes for Flat, Round, and Chisel pens, but
//  there is considerable commonaility between Round and Chisel cases, so we'd maybe need a common base class
//  for those, and the initial setup code is shared by all ... so let's wait and see if we add a 4th style
void FilledStrokeBuilder::addPoint(const StrokePoint& pt)
{
  Point pt2 = Point(pt.x, pt.y);
  Point pt1 = points.empty() ? pt2 : points.back();
  Point pt0 = points.size() > 1 ? points[points.size() - 2] : pt1;

  // width calculation - initially we had separate class for each, but only velocity has any complexity
  Dim wscale = 1.0;
  int nscales = 0;
  if(pen.hasFlag(ScribblePen::WIDTH_SPEED) && pen.spdMax != 0) {
    // prevVelPt isn't affected by removal of points ... seems to work w/ smoothing OK though
    static constexpr Dim invTau = 1/20.0;
    const Dim minV = 0.1*pen.spdMax, maxV = pen.spdMax;  // or *0.2? or fixed min speed?
    totalDist += pt.dist(prevVelPt);
    Dim dt = (pt.t - prevt);
    if((totalDist > 0 && dt > 5) || vel == 0) {
      if(prevt == 0) {}
      else if(vel == 0)
        vel = totalDist/std::max(1.0, dt);  // second point
      else
        vel += (1 - std::exp(-dt*invTau))*(totalDist/dt - vel);  // IIR low pass
      //PLATFORM_LOG("vel: %f; filtered: %f\n", totalDist/dt, vel);
      prevt = pt.t;
      totalDist = 0;
    }
    prevVelPt = Point(pt.x, pt.y);  // note that prevt is not necessarily previous pt.t!
    wscale *= vel == 0 ? 0.5 : std::min(std::max(((maxV > 0 ? maxV : -minV) - vel)/(maxV - minV), 0.0), 1.0);
    ++nscales;
  }
  if(pen.hasFlag(ScribblePen::WIDTH_DIR)) {
    Dim rad = pen.dirAngle * M_PI/180.0;
    // use point sufficient distance away to calculate angle
    Point p = pt2;
    Dim dtot = 0;
    for(auto it = points.rbegin(); it != points.rend() && dtot < 2; ++it) {
      dtot += it->dist(p);
      p = *it;
    }
    wscale *= std::abs(dot((pt2 - p).normalize(), Point(std::cos(rad), std::sin(rad))));  //0.5*(1.0 + dot())
    ++nscales;
  }
  if(pen.hasFlag(ScribblePen::WIDTH_PR)) {  //pen.param1 != 0) {
    //Dim factr = pen.param2 == 0 ? 1.0 : std::pow(1-pen.param2, -pen.param1);  // param2 is min pressure
    wscale *= pen.prParam > 0 ? (1 - std::pow(1 - std::min(pt.pr, 1.0), pen.prParam)) :  // 1-factr*pow(...)
        std::pow(1 - std::min(pt.pr, 1.0), -pen.prParam);
    ++nscales;
  }
  if(nscales > 1)
    wscale = std::pow(wscale, 1.0/nscales);  // geometric mean seems to work well

  Dim w2 = pen.width*(1 - pen.wRatio*(1 - std::min(std::max(wscale, 0.0), 1.0)));
  // discard initial point for width fns that need two points to calculate
  if(widths.size() == 1 && (pen.hasFlag(ScribblePen::WIDTH_DIR) || pen.hasFlag(ScribblePen::WIDTH_SPEED)))
    widths.back() = w2;
  Dim w1 = widths.empty() ? w2 : widths.back();
  // dist from previous pt plus current radius should be >= radius at previous point
  if(!widths.empty())
    w2 = std::max(w2, w1 - 2*pt2.dist(pt1));  // std::min(w1, 2*w1 - 2*pt2.dist(pt1))
  points.push_back(pt2);
  widths.push_back(w2);
  if(style == Chisel)
    nibs.push_back(nibAxis(pt));

  // nothing to do if same as prev point(this can happen with, e.g., line drawing mode), but note that we
  //  still save point since caller may subsequently call removePoint (again, e.g., line drawing mode).
  if(points.size() > 1 && pt2 == pt1) {
    if(style != Flat)
      stroke->moveTo(pt2);
    return;
  }

  element->node->invalidate(false);

  if(style == Round) {
    if(points.size() == 2)
      stroke->clear();
    addRoundSubpath(*stroke, pt1, w1, pt2, w2);
    dirty.rectUnion(Rect::centerwh(pt1, w1, w1));
    dirty.rectUnion(Rect::centerwh(pt2, w2, w2));
    return;
  }

  if(style == Chisel) {
    if(points.size() == 2)
      stroke->clear();
    // the first point is a dot: pt1 is pt2, and its nib is pt2's
    const Point& nib1 = nibs.size() > 1 ? nibs[nibs.size() - 2] : nibs.back();
    const Point& nib2 = nibs.back();
    addChiselNibSubpath(*stroke, pt1, nib1*w1, pt2, nib2*w2);
    // the corners themselves: a turned nib reaches past the w by w square around its point
    for(int ii = stroke->size() - 7; ii < stroke->size(); ++ii)
      dirty.rectUnion(stroke->point(ii));
    return;
  }

  // style == Flat (Miter)
  if(points.size() == 1) {
    // create initial point in case no further points are added (discarded otherwise)
    stroke->moveTo(pt.x - w2/2, pt.y - w2/2);
    stroke->lineTo(pt.x - w2/2, pt.y + w2/2);
    stroke->lineTo(pt.x + w2/2, pt.y + w2/2);
    stroke->lineTo(pt.x + w2/2, pt.y - w2/2);  // note unclosed like longer flat paths
    flatAssembled = false;
    dirty.rectUnion(stroke->controlPointRect());
    return;
  }

  Point d01 = pt1 - pt0;
  Point d12 = pt2 - pt1;
  // calculate normals for two segments
  Point n01 = normal(d01);
  Point n12 = normal(d12);
  Dim hw = w1/2;  // half-width
  //Point extrude = hw*(n01 + n12).normalize();  // old, incorrect calculation
  Dim extrude_denom = 1 + dot(n01, n12);
  Point extrude = extrude_denom < 1E-6 ? hw*n01 : hw*(n01 + n12)/extrude_denom;

  if(path1.size() == 0) {
    // shift point to give something like a square end cap
    hw = std::max(hw, w2/2 - pt2.dist(pt1));  // ensure minimum cap size
    pt1 = pt1 - hw*d12.normalize();
    Point a = pt1 + hw*n12;  //extrude;
    Point b = pt1 - hw*n12;  //extrude;
    path1.moveTo(a);
    path2.moveTo(b);
    // would like to do path1.moveTo(b); path1.lineTo(a), but this would break recovery of original input pts
    dirty.rectUnion(a).rectUnion(b);  //Intersect(Rect::corners(a, b));
    dirty.rectUnion(stroke->controlPointRect());  // include square drawn for first point
  }
  else if(extrude_denom >= 1) {  // >= 90 deg bend - miter join
    Point a = pt1 + extrude;
    Point b = pt1 - extrude;
    path1.lineTo(a);
    path2.lineTo(b);
    dirty.rectUnion(a).rectUnion(b);  //Intersect(Rect::corners(a, b));
  }
  else {  // <90 bend - connect flat endpoints for segments - no miter (not the same as miter limit)
    //Dim over12 = pt1.dist(pt2 - hw*n12) - extrude.dist();
    //Dim over01 = pt1.dist(pt0 - hw*n01) - extrude.dist();
    Dim sign = cross(d01, d12) < 0 ? -1 : 1;
    Path2D& outer = sign < 0 ? path1 : path2;
    Path2D& inner = sign < 0 ? path2 : path1;
    inner.lineTo(pt1 + sign*hw*n01);  // inner01
    inner.lineTo(pt1 + sign*hw*n12);  // inner12
    outer.lineTo(pt1 - sign*hw*n01);  // outer01
    outer.lineTo(pt1 - sign*hw*n12);  // outer12
    dirty.rectUnion(Rect::centerwh(pt1, w1, w1));
  }
  assembleFlatStroke();
}

void FilledStrokeBuilder::assembleFlatStroke()
{
  if(points.size() < 2)
    return;
  Point pt0 = points[points.size() - 2];
  Point pt1 = points.back();
  Dim hw = widths.back()/2;
  Point dr = (pt1 - pt0).normalize();
  // extend to create something like a square end cap - note that no change to Element::fromPenPoints needed!
  pt1 = pt1 + dr*hw;
  Point a = Point(pt1.x - dr.y*hw, pt1.y + dr.x*hw);
  Point b = Point(pt1.x + dr.y*hw, pt1.y - dr.x*hw);
  // stroke = path1 + a + b + reversed path2.  This runs several times per input sample (the curve fit's
  //  provisional tip is removed and re-added, and each chord is a point), so it must not cost O(n) per call:
  //  copying path1 into the stroke and appending path2.toReversed() allocated two whole outlines every time
  //  (2 GB per perftest).  Instead the stroke is updated in place: path1's unchanged prefix stays where it
  //  is, the unchanged part of reversed path2 (the stroke's tail) slides over by one memmove, and only the
  //  new points and the cap are written.  If the stroke is not exactly what the last assembly left (first
  //  call, the single-point square, a clear) it is rebuilt from scratch.  path1/path2 only ever get moveTo +
  //  lineTo, so they are simple (no commands); the general path below is kept for safety.
  if(path1.isSimple() && path2.isSimple()) {
    std::vector<Point>& out = stroke->points;
    size_t n1 = path1.points.size(), n2 = path2.points.size();
    if(!flatAssembled || !stroke->isSimple() || out.size() != flatN1 + 2 + flatN2) {
      out.clear();
      stroke->commands.clear();
      stroke->fillRule = path1.fillRule;
      flatKeep1 = flatKeep2 = 0;
    }
    size_t oldSize = out.size(), newSize = n1 + 2 + n2;
    size_t oldTail = oldSize - flatKeep2, newTail = newSize - flatKeep2;
    if(newSize > oldSize)
      out.resize(newSize);
    if(newTail > oldTail)
      std::copy_backward(out.begin() + oldTail, out.begin() + oldTail + flatKeep2, out.begin() + newTail + flatKeep2);
    else if(newTail < oldTail)
      std::copy(out.begin() + oldTail, out.begin() + oldTail + flatKeep2, out.begin() + newTail);
    if(newSize < oldSize)
      out.resize(newSize);
    std::copy(path1.points.begin() + flatKeep1, path1.points.end(), out.begin() + flatKeep1);
    out[n1] = a;
    out[n1 + 1] = b;
    Point* dst = out.data() + n1 + 2;
    const Point* src = path2.points.data();
    for(size_t jj = 0; jj < n2 - flatKeep2; ++jj)
      dst[jj] = src[n2 - 1 - jj];
    flatAssembled = true;
    flatN1 = flatKeep1 = n1;
    flatN2 = flatKeep2 = n2;
  }
  else {
    *stroke = path1;
    stroke->lineTo(a.x, a.y);
    stroke->lineTo(b.x, b.y);
    stroke->connectPath(path2.toReversed());
    flatAssembled = false;
  }
  dirty.rectUnion(a).rectUnion(b);  //Intersect(Rect::corners(a, b));
}

void FilledStrokeBuilder::removePoints(int n)
{
  // smoothing is enabled by default on iOS, so to avoid redrawing entire stroke w/ every point, we need to
  //  calculate tight dirty rect
  element->node->invalidate(false);
  if(n < 0 || n >= int(points.size())) {
    dirty.rectUnion(stroke->getBBox());
    points.clear();
    widths.clear();
    nibs.clear();
    path1.clear();
    path2.clear();
    stroke->clear();
    flatAssembled = false;
  }
  else if(style != Flat) {
    for(; n > 0; --n) {
      points.pop_back();
      widths.pop_back();
      if(!nibs.empty())
        nibs.pop_back();
      int ii = stroke->size() - 1;
      for(; ii >= 0 && stroke->command(ii) != Path2D::MoveTo; --ii)
        dirty.rectUnion(stroke->point(ii));
      stroke->resize(ii);
    }
  }
  else {
    // include endcap in dirty!
    dirty.rectUnion(stroke->point(path1.size()));
    dirty.rectUnion(stroke->point(path1.size() + 1));
    for(; n > 0; --n) {
      Point p = points.back();
      points.pop_back();
      widths.pop_back();
      if(!points.empty() && points.back() == p)
        continue;
      bool two = path1.size() > 1 && path2.size() > 1 && approxEq(p, (path1.rpoint(2) + path2.rpoint(2))/2, 1E-6);
      dirty.rectUnion(path1.rpoint(1));
      dirty.rectUnion(path2.rpoint(1));
      if(two) {
        dirty.rectUnion(path1.rpoint(2));
        dirty.rectUnion(path2.rpoint(2));
      }
      path1.resize(path1.size() - (two ? 2 : 1));
      path2.resize(path2.size() - (two ? 2 : 1));
      flatKeep1 = std::min(flatKeep1, size_t(path1.size()));
      flatKeep2 = std::min(flatKeep2, size_t(path2.size()));
    }
    if(!path1.empty() && !path2.empty()) {
      dirty.rectUnion(path1.rpoint(1));
      dirty.rectUnion(path2.rpoint(1));
    }
    assembleFlatStroke();
  }
}

// Flat: the outline itself is simplified pair by pair (both sides bounded), so kept points are the
//  original outline points and the cap pairs are untouched.  Round and chisel: their outline is a subpath
//  per segment, so the centre line + widths are simplified and the subpaths rebuilt - from the builder's
//  own points/widths, not Element::toPenPoints(), which misreads the stray moveTo a repeated point leaves.
// The rebuild mirrors addPoint(): a segment for each pair of consecutive points that differ (a repeated
//  point draws nothing and splits the stroke into runs, simplified separately with their ends kept), plus
//  the first point's dot when the second point repeated it (addPoint() only clears that dot on a second
//  point that moves).
bool FilledStrokeBuilder::simplifyFinished(Element* elem, const StrokeSimplifyParams& params)
{
  if(!params.enabled())
    return false;
  if(style == Flat) {
    if(!flatAssembled || !simplifyFlatOutline(*stroke, params))
      return false;
    flatAssembled = false;
    elem->node->invalidate(false);
    return true;
  }
  size_t n = points.size();
  if(n < 3 || widths.size() != n || (style == Chisel && nibs.size() != n))
    return false;
  std::vector<std::pair<size_t, size_t>> segs;  // kept segments as (from, to) indices
  size_t nOrigSegs = 0;
  for(size_t s = 0; s < n;) {
    size_t e = s;
    while(e + 1 < n && points[e + 1] != points[e]) ++e;
    if(e > s) {
      nOrigSegs += e - s;
      std::vector<Point> runPts(points.begin() + s, points.begin() + e + 1);
      std::vector<double> runW(widths.begin() + s, widths.begin() + e + 1);
      std::vector<int> kept = simplifyWidthPoints(runPts, runW, params);
      for(size_t k = 1; k < kept.size(); ++k)
        segs.emplace_back(s + kept[k-1], s + kept[k]);
    }
    s = e + 1;
  }
  if(segs.size() >= nOrigSegs)
    return false;
  stroke->clear();
  // a kept point keeps its own nib (tilt): the outline is rebuilt from the same per-point nibs addPoint() drew
  auto addSub = [this](size_t from, size_t to) {
    if(style == Round)
      addRoundSubpath(*stroke, points[from], widths[from], points[to], widths[to]);
    else
      addChiselNibSubpath(*stroke, points[from], nibs[from]*widths[from], points[to], nibs[to]*widths[to]);
  };
  if(points[1] == points[0])
    addSub(0, 0);
  for(const auto& seg : segs)
    addSub(seg.first, seg.second);
  elem->node->invalidate(false);
  return true;
}

Rect FilledStrokeBuilder::getDirty()
{
  Rect r = dirty;
  dirty = Rect();
  return r;
}

// filters

// when accounting for pressure, the decrease in number of points is fairly minor (maybe ~20%), esp. when
//  writing at normal speed (decrease can be larger when writing unnaturally slow) on Windows; perhaps
//  other platforms might have higher input rates and thus see bigger improvement
void SimplifyFilter::addPoint(const StrokePoint& pt)
{
  //simpPts++; origPts++;
  if(!pts.empty() && std::abs(pts.front().pr - pt.pr) > threshPr) {
    if(pts.size() > 2) {
      // this is the case that pts simplifies to just start and end (i.e. on previous run of simplifyRDP())
      next->removePoints(pts.size() - 1);
      next->addPoint(pts.back());
    }
    next->addPoint(pt);
    pts = { pt };
    return;
  }
  pts.push_back(pt);
  // idea here is to process path in chunks - we keep collecting points until at least one point (since last
  //  simplification) exceeds threshold, then simplify the path between 2nd to last point of prev
  //  simplication (not last point!) and current end point
  std::vector<StrokePoint> simp = simplifyRDP(pts, 0, pts.size() - 1, threshDist);
  if(simp.size() > 2) {
    if(pts.size() > 3) {
      next->removePoints(pts.size() - 1);  // we haven't added current point to `next` yet
      for(const StrokePoint& p : simp)
        next->addPoint(p);
      //simpPts += simp.size() - pts.size();
    }
    else
      next->addPoint(pt);
    pts.assign(simp.end() - 2, simp.end());
  }
  else
    next->addPoint(pt);
}

void SimplifyFilter::removePoints(int n)
{
  pts.resize(n < 0 || n > int(pts.size()) ? 0 : pts.size() - n);
  next->removePoints(n);
}

void SimplifyFilter::finalize()
{
  //PLATFORM_LOG("Thresh: %f; Orig points: %d; Simp points: %d\n", threshDist, origPts, simpPts);
  next->finalize();
}

// this was written because of concerns about using FIR w/o PointDensityFilter ... but w/ stylus, points are
//  usually denser anyway, and FIR might be fine (but this IIR seems to work well too, and is streaming!)
// tau ~ 2 - 10 /mZoom seems reasonable
void LowPassIIR::addPoint(const StrokePoint& pt)
{
  // this is a bit of a hack to handle low pass followed by simplify - since streaming low pass (necessarily)
  //  lags input (but stroke must extend to current pen position), adding current pos to simplify filter will
  //  likely flush it due to large difference (and indeed we see very little simplification w/o this fix) - so
  //  we add current point directly to StrokeBuilder; an alternative hack would be to have simplify filter not
  //  process current point (i.e. call simplifyRDP() before adding current point to pts), but this seemed easier
  InputProcessor* last = next;
  while(last->next) last = last->next;

  Dim a = prevPt.isNaN() ? 1 : 1 - std::exp(-pt.dist(prevPt)*invTau);
  filtPt += a*(pt - filtPt);
  filtPt.pr += a*(pt.pr - filtPt.pr);
  // tilt filtered like pressure: left out, every smoothed point had tilt 0 (a tilted chisel saw none)
  filtPt.tiltX += a*(pt.tiltX - filtPt.tiltX);
  filtPt.tiltY += a*(pt.tiltY - filtPt.tiltY);
  if(!prevPt.isNaN()) {
    last->removePoints(1);
    next->addPoint(filtPt);
  }
  last->addPoint(pt);
  prevPt = pt;
}

void LowPassIIR::removePoints(int n)
{
  next->removePoints(n);
}

void LowPassIIR::finalize()
{
  InputProcessor* last = next;
  while(last->next) last = last->next;

  last->removePoints(1);
  next->addPoint(prevPt);
  next->finalize();
}

// stabilizer: unlike LowPassIIR (which always chases the raw point, just with lag), the filtered point
//  here doesn't move at all until the raw point pulls further than `radius` away, then gets dragged along
//  behind it, staying exactly `radius` from the raw point - this is the usual "rope"/"catch-up circle"
//  stabilizer found in drawing apps; larger radius = more aggressive smoothing, but more lag and more
//  corner-cutting on sharp turns
void StreamStabilizer::addPoint(const StrokePoint& pt)
{
  InputProcessor* last = next;
  while(last->next) last = last->next;

  if(prevPt.isNaN())
    filtPt = pt;
  else {
    Dim d = pt.dist(filtPt);
    if(d > radius) {
      Dim a = (d - radius)/d;
      filtPt += a*(pt - filtPt);
      filtPt.pr += a*(pt.pr - filtPt.pr);
    }
    // the rope holds back the position, not the pen's lean: tilt is the raw sample's (it stayed the first's)
    filtPt.tiltX = pt.tiltX;
    filtPt.tiltY = pt.tiltY;
  }

  if(!prevPt.isNaN()) {
    last->removePoints(1);
    next->addPoint(filtPt);
  }
  last->addPoint(pt);
  prevPt = pt;
}

void StreamStabilizer::removePoints(int n)
{
  next->removePoints(n);
}

void StreamStabilizer::finalize()
{
  InputProcessor* last = next;
  while(last->next) last = last->next;

  // snap to the exact raw pen-up position rather than leaving the stroke short by up to `radius`
  last->removePoints(1);
  next->addPoint(prevPt);
  next->finalize();
}

// curve fit - see comment in strokebuilder.h

// The relaxed positions of points ii-1 .. ii+2 (the four knots segment ii..ii+1 needs), given that
//  pts[0..n-1] is the stroke so far.  The pure uniform cubic B-spline would put its knot at
//  (P[i-1] + 4P[i] + P[i+1])/6; relax is how far of the way there we go, so 1 is the B-spline and 0 leaves
//  the input points untouched, and this is applied `passes` times.  Indices outside the stroke are reflected
//  rather than clamped, which makes the curve's end tangent come out along the first/last segment; the two
//  end points themselves are never relaxed, so a stroke starts and stops exactly where the pen did.
// Computed level by level over the window the four knots depend on.  This used to be a recursive
//  knotAt(ii, n, level) that recomputed each knot's whole 3^passes dependency tree, separately for each of
//  the four; the arithmetic per point and level is the same expression, so the knots are bit-identical.
void CurveFitFilter::segmentKnots(int ii, int n, StrokePoint knots[4]) const
{
  int lo = std::max(0, ii - 1), hi = std::min(n - 1, ii + 2);
  int base = std::max(0, lo - passes), top = std::min(n - 1, hi + passes);
  StrokePoint cur[4 + 2*4], below[4 + 2*4];  // passes <= 4
  for(int i = base; i <= top; ++i)
    cur[i - base] = pts[i];
  // level l is only needed over [lo - (passes - l), hi + (passes - l)]: those read level l-1 one further out
  for(int level = 1; level <= passes; ++level) {
    std::copy(cur, cur + (top - base + 1), below);
    int from = std::max(0, lo - (passes - level)), to = std::min(n - 1, hi + (passes - level));
    for(int i = from; i <= to; ++i) {
      StrokePoint k = below[i - base];
      if(relax > 0 && i > 0 && i < n - 1) {
        const StrokePoint& prev = below[i - 1 - base];
        const StrokePoint& nxt = below[i + 1 - base];
        Point bspline = (Point(prev) + 4*Point(k) + Point(nxt))/6;
        k.x += relax*(bspline.x - k.x);
        k.y += relax*(bspline.y - k.y);
      }
      cur[i - base] = k;
    }
  }
  for(int jj = 0; jj < 4; ++jj) {
    int idx = ii - 1 + jj;
    if(idx < 0 || idx > n - 1) {
      int refl = idx < 0 ? 0 : n - 1, next = idx < 0 ? std::min(1, n - 1) : std::max(0, n - 2);
      StrokePoint a = cur[refl - base];
      const StrokePoint& b = cur[next - base];
      a.x = 2*a.x - b.x;
      a.y = 2*a.y - b.y;
      knots[jj] = a;
    }
    else
      knots[jj] = cur[idx - base];
  }
}

// emit the curve from knot ii to knot ii+1 as chords; pressure, tilt and time are interpolated along it
void CurveFitFilter::emitSegment(int ii, int n)
{
  StrokePoint knots[4];
  segmentKnots(ii, n, knots);
  StrokePoint s1 = knots[1], s2 = knots[2];
  Point p0 = knots[0], p1 = s1, p2 = s2, p3 = knots[3];
  // knot spacing; 0.5 (i.e. sqrt of distance) is centripetal - uniform overshoots badly on the uneven
  //  spacing that real input has, and chordal is loose at sharp turns
  Dim d1 = std::sqrt((p1 - p0).dist()), d2 = std::sqrt((p2 - p1).dist()), d3 = std::sqrt((p3 - p2).dist());
  Point m1, m2;
  if(d1 < 1E-9 || d2 < 1E-9 || d3 < 1E-9) {  // coincident points collapse the parameterisation
    m1 = (p2 - p0)/2;
    m2 = (p3 - p1)/2;
  }
  else {
    m1 = d2*((p1 - p0)/d1 - (p2 - p0)/(d1 + d2) + (p2 - p1)/d2);
    m2 = d2*((p2 - p1)/d2 - (p3 - p1)/(d2 + d3) + (p3 - p2)/d3);
  }
  Point b1 = p1 + m1/3, b2 = p2 - m2/3;
  // how far the curve strays from the chord we would otherwise have drawn; the error of an nsub-chord
  //  approximation of a cubic falls off as 1/nsub^2, hence the sqrt
  Dim dev = ((p1 + 3*b1 + 3*b2 + p2)/8 - (p1 + p2)/2).dist();
  int nsub = std::min(16, std::max(1, int(std::ceil(std::sqrt(dev/tol)))));
  for(int jj = 1; jj <= nsub; ++jj) {
    Dim u = Dim(jj)/nsub, v = 1 - u;
    Point c = v*v*v*p1 + 3*v*v*u*b1 + 3*v*u*u*b2 + u*u*u*p2;
    next->addPoint(StrokePoint(c.x, c.y, s1.pr + u*(s2.pr - s1.pr), s1.tiltX + u*(s2.tiltX - s1.tiltX),
        s1.tiltY + u*(s2.tiltY - s1.tiltY), Timestamp(s1.t + u*(s2.t - s1.t))));
  }
}

void CurveFitFilter::addPoint(const StrokePoint& pt)
{
  InputProcessor* last = next;
  while(last->next) last = last->next;

  if(tipAdded) {
    last->removePoints(1);
    tipAdded = false;
  }
  pts.push_back(pt);
  int n = int(pts.size());
  if(emitted < 0) {
    next->addPoint(pts[0]);
    emitted = 0;
  }
  // segment ii..ii+1 needs knot ii+2, and a knot relaxed `passes` times reaches `passes` points either
  //  side of itself - so the segment is only final 2 + passes samples later
  while(emitted + 2 + passes <= n - 1)
    emitSegment(emitted++, n);
  // the stroke must reach the current pen position, so the raw point goes straight to the builder
  if(emitted < n - 1) {
    last->addPoint(pt);
    tipAdded = true;
  }
}

void CurveFitFilter::removePoints(int n)
{
  // one input point becomes several output points, so there is no mapping for a partial removal; this is
  //  only reachable if the filter is installed somewhere other than first in the chain
  pts.clear();
  emitted = -1;
  tipAdded = false;
  next->removePoints(-1);
}

void CurveFitFilter::finalize()
{
  InputProcessor* last = next;
  while(last->next) last = last->next;

  if(tipAdded) {
    last->removePoints(1);
    tipAdded = false;
  }
  int n = int(pts.size());
  while(emitted >= 0 && emitted < n - 1)
    emitSegment(emitted++, n);
  next->finalize();
}

// Savitzky-Golay seems to work better than Gaussian - e.g., shrinks loops less for given amount of overall
//  smoothing (subjective).  But ideally, we would pass both filtertype and filterstrength parameters
// Savitzky-Golay has the advantage of a very flat passband, so it preserves overall stroke shape very
//  well (at the cost of reduced stopband attenuation - wiggles aren't suppressed as much as possible)

SymmetricFIR::SymmetricFIR(int ncoeffs)
{
  coeffs.resize(ncoeffs);
  const Dim m = 2*ncoeffs - 1;
  // calculate normalized coefficients for quadratic (N = 2) Savitzky-Golay filter
  // ref: http://en.wikipedia.org/wiki/Savitzky%E2%80%93Golay_filter, eq. for C_{0i}
  for(int ii = 0; ii < ncoeffs; ii++)
    coeffs[ii] = (3*(3*m*m - 7 - 20*ii*ii))/(4*m*(m*m - 4));
}

void SymmetricFIR::addPoint(const StrokePoint& pt)
{
  X.push_back(pt.x);
  Y.push_back(pt.y);
  P.push_back(pt.pr);
  next->addPoint(pt);
}

void SymmetricFIR::removePoints(int n)
{
  int newsize = n < 0 ? 0 : X.size() - n;
  X.resize(newsize);
  Y.resize(newsize);
  P.resize(newsize);
  next->removePoints(n);
}

void SymmetricFIR::finalize()
{
  std::vector<Dim> outX(X.size());
  std::vector<Dim> outY(Y.size());
  std::vector<Dim> outP(P.size());
  applyFilter(&X[0], &outX[0], X.size());
  applyFilter(&Y[0], &outY[0], Y.size());
  applyFilter(&P[0], &outP[0], P.size());

  // remove and replace all downstream points
  next->removePoints(-1);
  for(unsigned int ii = 0; ii < X.size(); ii++)
    next->addPoint(StrokePoint(outX[ii], outY[ii], outP[ii]));
  next->finalize();
}

// symmetric FIR filter; coefficients w/ negative indicies are not stored
// N = length of out = length of in; we must have out != in
void SymmetricFIR::applyFilter(Dim in[], Dim out[], int N)
{
  int ii;
  Dim sum, norm;

  // split [0 .. N-1] into [ 0, .., i_pre-1] + [i_pre, ..., i_post-1], [i_post, ..., N-1 ]
  // such that i_pre = length-1 and i_post = N-length if there is enough space
  int ncoeffs = coeffs.size();
  int i_pre  = std::min(ncoeffs - 1, N/2);
  int i_post = std::max(N - ncoeffs, N/2);

  for(ii = 0; ii < i_pre; ii++) {
    norm = coeffs[0];
    sum = in[ii] * coeffs[0];
    for(int n = 1; n <= ii; n++) {
      sum += (in[ii-n] + in[ii+n]) * coeffs[n];
      norm += 2 * coeffs[n];
    }
    out[ii] = sum / norm;
  }

  for(ii = i_pre; ii < i_post; ii++) {
    sum = in[ii] * coeffs[0];
    for(int n = 1; n < ncoeffs; n++)
      sum += (in[ii-n] + in[ii+n]) * coeffs[n];
    out[ii] = sum;
  }

  for(ii = i_post; ii < N; ii++) {
    norm = coeffs[0];
    sum = in[ii] * coeffs[0];
    for(int n = 1; n < N - ii; n++) {
      sum += (in[ii-n] + in[ii+n]) * coeffs[n];
      norm += 2 * coeffs[n];
    }
    out[ii] = sum / norm;
  }
}
