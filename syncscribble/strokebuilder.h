#ifndef STROKEBUILDER_H
#define STROKEBUILDER_H

#include <algorithm>

#include "page.h"
#include "scribblepen.h"
#include "strokesimplify.h"

// abstractions for Stroke construction with support for filtering

struct StrokePoint : public Point
{
  Dim pr;
  Dim tiltX;
  Dim tiltY;
  Timestamp t;
  //Dim velocity;
  StrokePoint(Dim _x = 0, Dim _y = 0, Dim _p = 1.0, Dim _tiltX = 0, Dim _tiltY = 0, Timestamp _t = 0)
      : Point(_x, _y), pr(_p), tiltX(_tiltX), tiltY(_tiltY), t(_t) {}
};

class InputProcessor
{
  friend class StrokeBuilder;
public:
  InputProcessor() : next(NULL) {}
  virtual ~InputProcessor() {}

  virtual void addPoint(const StrokePoint& pt) = 0;  //{ next->addPoint(x, y, pr); }
  virtual void removePoints(int n) = 0;  //{ next->removePoints(n); }
  virtual void finalize() = 0;  //{ return next->finalize(); }

  InputProcessor* next;
};

class StrokeBuilder : public InputProcessor
{
public:
  StrokeBuilder() : firstProcessor(this) {}
  ~StrokeBuilder() override;
  void addFilter(InputProcessor* p);
  void addInputPoint(const StrokePoint& pt) { firstProcessor->addPoint(pt); }
  Element* getElement() { return element; }
  Path2D* getPath() { return stroke; }
  virtual Rect getDirty() { return element->bbox(); }
  Element* finish();  // caller assumes ownership of returned Element
  // Pen-up simplification of the stroke finish() just returned (see strokesimplify.h): call it after
  //  finish() and before the builder is deleted, while `elem` is still that stroke.  Uses the builder's
  //  own centre line and widths, never the live path.  Returns true if the path changed (bounds already
  //  invalidated); with params disabled it does nothing, so Off is bit-identical to no call at all.
  virtual bool simplifyFinished(Element* elem, const StrokeSimplifyParams& params) { return false; }
  // a chisel builder's nib axis at the last point so far; false for every other pen
  virtual bool lastNibAxis(Point* axisOut) const { return false; }

  static StrokeBuilder* create(const ScribblePen& pen);
  static Point calcCom(SvgNode* node, Path2D* path);
  // the same heuristic measured in another frame (a tilted ruling region's), where "up" is not page up
  static Point calcCom(SvgNode* node, Path2D* path, const Transform2D& toLocal, const Transform2D& toPage);

protected:
  Element* element;
  Path2D* stroke;
  void finalize() override;

private:
  InputProcessor* firstProcessor;
};

class StrokedStrokeBuilder : public StrokeBuilder
{
public:
  StrokedStrokeBuilder(const ScribblePen& pen);
  Rect getDirty() override;
  bool simplifyFinished(Element* elem, const StrokeSimplifyParams& params) override;

protected:
  void addPoint(const StrokePoint& pt) override;
  void removePoints(int n) override;

private:
  Dim width;
  bool dashed;
  Rect dirty;
};

class FilledStrokeBuilder : public StrokeBuilder {
public:
  FilledStrokeBuilder(const ScribblePen& _pen);
  Rect getDirty() override;
  bool simplifyFinished(Element* elem, const StrokeSimplifyParams& params) override;

  static void addRoundSubpath(Path2D& path, Point pt1, Dim w1, Point pt2, Dim w2);
  // the fixed upright nib: addChiselNibSubpath() with nibs (0, w1) and (0, w2), bit for bit what it always drew
  static void addChiselSubpath(Path2D& path, Point pt1, Dim w1, Point pt2, Dim w2);
  // A chisel segment from nib1 at pt1 to nib2 at pt2.  A nib is its long axis as a vector whose length is
  //  the width (the stroke's own frame, any direction; u and -u are the same nib).  Always one subpath of
  //  six corners - three of each nib's rectangle, p0..p2 at pt1 and p3..p5 at pt2 - which is the layout
  //  Element::toPenPoints() reads each nib back from (docs/agent/pen-and-tools.md, "Tilt the chisel").
  static void addChiselNibSubpath(Path2D& path, Point pt1, Point nib1, Point pt2, Point nib2);
  // the nib axis a long edge read off a chisel outline stands for, oriented like `previous` (none: pointing
  //  down the page, as the fixed nib's (0, w)), so nibs along a stroke interpolate without passing zero
  static Point orientNib(Point nib, const Point* previous);
  static constexpr Dim CHISEL_ASPECT_RATIO = 4;
  // the unit nib axis for a nib angle (ScribblePen::nibAngle, degrees counterclockwise from the page's
  //  horizontal as seen); the upright angle gives exactly (0, 1), the fixed nib's axis
  static Point nibAxisForAngle(Dim degrees);
  // ... and back: the angle of a nib axis, in [0, 180)
  static Dim nibAngleOf(Point axis);
  // the nib axis a stylus tilt (degrees, as QTabletEvent's xTilt/yTilt) asks for: across the lean.  False
  //  when the pen is held too upright to have a lean (or the device reports none)
  static bool tiltNibAxis(Dim tiltX, Dim tiltY, Point* axisOut);
  // a chisel outline along every segment of `centreline` (flattened), with one nib throughout: what a
  //  chisel shape (ShapeParams::chisel) draws, one addChiselNibSubpath() per segment, a lone point a dot
  static Path2D chiselOutline(const Path2D& centreline, Point nib);
  // the nib the stroke drawn so far ends with (chisel only): a hold-to-snap shape keeps it
  bool lastNibAxis(Point* axisOut) const override;

protected:
  void addPoint(const StrokePoint& pt) override;
  void removePoints(int n) override;

private:
  void assembleFlatStroke();
  // the unit nib axis for a sample: the pen's nib angle, or with TIP_TILT across the stylus' lean
  Point nibAxis(const StrokePoint& pt) const;

  ScribblePen pen;
  enum Style { Flat, Round, Chisel } style;
  Rect dirty;
  Path2D path1;
  Path2D path2;
  // what assembleFlatStroke() last wrote into the stroke (path1 + cap + reversed path2): the sizes of path1
  //  and path2 then, and how many leading points of each are unchanged since - only removePoints() shrinks
  //  them, everything else appends.  Lets the next assembly rewrite only what changed.
  bool flatAssembled = false;
  size_t flatN1 = 0, flatN2 = 0, flatKeep1 = 0, flatKeep2 = 0;
  std::vector<Point> points;
  std::vector<Dim> widths;
  std::vector<Point> nibs;  // chisel only: unit nib axis per point (nibAxis()), kept with points/widths

  // for WIDTH_VEL
  Dim vel = 0;
  Dim totalDist = 0;
  Timestamp prevt = 0;
  Point prevVelPt;
};

// filters

class SimplifyFilter : public InputProcessor
{
public:
  SimplifyFilter(Dim dist = 0.1, Dim pr = 0.1) : threshDist(dist), threshPr(pr) {}

protected:
  void addPoint(const StrokePoint& pt) override;
  void removePoints(int n) override;
  void finalize() override;

private:
  Dim threshDist;
  Dim threshPr;
  std::vector<StrokePoint> pts;
  //int origPts = 0;  // for testing
  //int simpPts = 0;
};

class LowPassIIR : public InputProcessor
{
public:
  LowPassIIR(Dim tau) : prevPt(NaN, NaN), invTau(1/tau) {}
  void addPoint(const StrokePoint& pt) override;
  void removePoints(int n) override;
  void finalize() override;  // { next->finalize(); }

  StrokePoint prevPt;
  StrokePoint filtPt;
  Dim invTau;
};

// pulls the rendered point toward the raw input point once the raw point strays further than `radius`
//  away, like a stroke tethered by a rope of that length - stronger stabilization = larger radius
class StreamStabilizer : public InputProcessor
{
public:
  StreamStabilizer(Dim _radius) : prevPt(NaN, NaN), filtPt(NaN, NaN), radius(_radius) {}
  void addPoint(const StrokePoint& pt) override;
  void removePoints(int n) override;
  void finalize() override;

  StrokePoint prevPt;
  StrokePoint filtPt;
  Dim radius;
};

// chord flatness tolerance, in document units at zoom 1 - divided by the zoom at construction, so
//  drawing zoomed in gets more chords.  Not a user setting: it only trades output points for accuracy
//  of the curve, where what anyone reaching for this wants is the strength (passes).
static constexpr Dim CURVEFIT_TOL = 0.15;

// replaces the straight segments between input samples with a smooth curve
// input positions arrive on a whole-pixel lattice on most platforms, and at the 1-2 px spacing a mouse
//  delivers, a polyline through them can only step in the handful of directions that lattice allows - so
//  the stroke reads as a staircase rather than a line.  Each interior point is relaxed towards its uniform
//  cubic B-spline knot (which attenuates lattice noise to a third of its amplitude while leaving the shape
//  of the stroke alone), then a centripetal Catmull-Rom curve through the relaxed points is emitted as
//  chords flat to `tol`.  This is a curve fit, not a low pass: nothing is averaged over time and the
//  stroke does not trail the pen.
// A curve segment is only final once two further samples have arrived, so the raw current point is
//  appended to the builder as a provisional tip and retracted on the next call - the same trick LowPassIIR
//  uses.  Because this filter turns one input point into several output points, it cannot map a
//  removePoints(n) from upstream, so it must be installed first in the chain (i.e. added last).
// `passes` is the strength: how many times the relaxation is applied, each pass taking another factor
//  of 3 off the lattice noise.  `tol` is not a user knob - see CURVEFIT_TOL.
class CurveFitFilter : public InputProcessor
{
public:
  CurveFitFilter(Dim _tol = 0.15, int _passes = 1, Dim _relax = 1.0)
      : tol(std::max(_tol, Dim(1E-4))), passes(std::min(4, std::max(0, _passes))),
        relax(std::min(Dim(1), std::max(Dim(0), _relax))) {}
  void addPoint(const StrokePoint& pt) override;
  void removePoints(int n) override;
  void finalize() override;

private:
  void segmentKnots(int ii, int n, StrokePoint knots[4]) const;
  void emitSegment(int ii, int n);

  std::vector<StrokePoint> pts;
  int emitted = -1;  // index of the last point up to which the curve has been emitted
  bool tipAdded = false;
  Dim tol;
  int passes;
  Dim relax;
};

class SymmetricFIR : public InputProcessor
{
public:
  SymmetricFIR(int ncoeffs);

protected:
  void addPoint(const StrokePoint& pt) override;
  void removePoints(int n) override;
  void finalize() override;

private:
  void applyFilter(Dim in[], Dim out[], int N);

  std::vector<Dim> X;
  std::vector<Dim> Y;
  std::vector<Dim> P;
  //std::vector<StrokePoint> points;
  std::vector<Dim> coeffs;

  static Dim identity[];
  static Dim gaussian5[];
  static Dim gaussian11[];
  static Dim savitzky_golay5[];
  static Dim savitzky_golay11[];
};

#endif
