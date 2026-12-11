#include "rulingregion.h"

#include <cstdlib>
#include <cstdio>
#include <cctype>
#include <algorithm>

// RulingFrame

Point RulingFrame::toLocalAffine(Point p) const
{
  Point d = p - origin;
  Dim c = std::cos(angle), s = std::sin(angle);
  return Point(c*d.x + s*d.y, -s*d.x + c*d.y);
}

Point RulingFrame::toPageAffine(Point affineLocal) const
{
  return origin + toPageDir(affineLocal);
}

Point RulingFrame::pageDelta(Point pageAnchor, Point localDelta) const
{
  if(!lines)
    return toPageDir(localDelta);
  return toPage(toLocal(pageAnchor) + localDelta) - pageAnchor;
}

Point RulingFrame::localDelta(Point pageAnchor, Point pageDelta) const
{
  if(!lines)
    return toLocalDir(pageDelta);
  return toLocal(pageAnchor + pageDelta) - toLocal(pageAnchor);
}

// The warp: line i of the table (number base + i) is at line-space y (base + i)*yRuling, linear in
//  between, and past either end the end spacing goes on.  Continuous and strictly increasing.
Dim RulingFrame::warpY(Dim y) const
{
  if(!lines || lines->ys.size() < 2 || !(yRuling > 0))
    return y;
  const std::vector<Dim>& ys = lines->ys;
  size_t n = ys.size();
  Dim k;
  if(y < ys[0])
    k = (y - ys[0])/(ys[1] - ys[0]);
  else if(y >= ys[n-1])
    k = Dim(n - 1) + (y - ys[n-1])/(ys[n-1] - ys[n-2]);
  else {
    size_t i = size_t(std::upper_bound(ys.begin(), ys.end(), y) - ys.begin()) - 1;
    k = Dim(i) + (y - ys[i])/(ys[i+1] - ys[i]);
  }
  return (lines->base + k)*yRuling;
}

Dim RulingFrame::unwarpY(Dim u) const
{
  if(!lines || lines->ys.size() < 2 || !(yRuling > 0))
    return u;
  const std::vector<Dim>& ys = lines->ys;
  size_t n = ys.size();
  Dim k = u/yRuling - lines->base;
  if(k < 0)
    return ys[0] + k*(ys[1] - ys[0]);
  if(k >= Dim(n - 1))
    return ys[n-1] + (k - Dim(n - 1))*(ys[n-1] - ys[n-2]);
  size_t i = std::min(size_t(k), n - 2);
  return ys[i] + (k - Dim(i))*(ys[i+1] - ys[i]);
}

Rect RulingFrame::warpRect(const Rect& r) const
{
  if(!lines || !r.isValid())
    return r;
  return Rect::ltrb(r.left, warpY(r.top), r.right, warpY(r.bottom));
}

void RulingFrame::warpPath(Path2D& path) const
{
  if(!lines)
    return;
  for(Point& p : path.points)
    p.y = warpY(p.y);
}

Dim RulingFrame::bandHeight(int line, Dim fallback) const
{
  if(!lines)
    return yrulingOr(fallback);
  return unwarpY((line + 1)*yRuling) - unwarpY(line*yRuling);
}

Dim RulingFrame::lineHeightAt(Point p, Dim fallback) const
{
  return lines ? bandHeight(line(p, fallback), fallback) : yrulingOr(fallback);
}

RulingFrame RulingFrame::everyOtherLine(int line, Dim fallback) const
{
  RulingFrame skipped = *this;
  const Dim yr = yrulingOr(fallback);
  if(!lines) {
    skipped.origin = toPage(Point(0, line*yr));
    skipped.yRuling = 2*yr;
    return skipped;
  }
  // the table's lines of the same parity as `line`, rebased so `line` is line 0 at the new origin; the
  //  nominal pitch doubles with them
  const std::vector<Dim>& ys = lines->ys;
  int first = lines->base, last = lines->base + int(ys.size()) - 1;
  int start = line + 2*int(std::ceil((first - line)/2.0));
  Dim lineY = unwarpY(line*yr);
  auto table = std::make_shared<UnevenLines>();
  for(int k = start; k <= last; k += 2)
    table->ys.push_back(ys[k - first] - lineY);
  skipped.origin = toPageAffine(Point(0, lineY));
  skipped.yRuling = 2*yr;
  if(table->ys.size() < 2) {
    // too few lines of that parity in the table to warp with: even, at the band's own double spacing
    skipped.lines.reset();
    skipped.yRuling = unwarpY((line + 2)*yr) - lineY;
    return skipped;
  }
  table->base = (start - line)/2;
  skipped.lines = table;
  return skipped;
}

Point RulingFrame::toPageDir(Point localdir) const
{
  Dim c = std::cos(angle), s = std::sin(angle);
  return Point(c*localdir.x - s*localdir.y, s*localdir.x + c*localdir.y);
}

Point RulingFrame::toLocalDir(Point pagedir) const
{
  Dim c = std::cos(angle), s = std::sin(angle);
  return Point(c*pagedir.x + s*pagedir.y, -s*pagedir.x + c*pagedir.y);
}

// Transform2D(m0..m5) maps (x, y) to (m0 x + m2 y + m4, m1 x + m3 y + m5)
Transform2D RulingFrame::localTransform() const
{
  Dim c = std::cos(angle), s = std::sin(angle);
  return Transform2D(c, -s, s, c, -(c*origin.x + s*origin.y), s*origin.x - c*origin.y);
}

Transform2D RulingFrame::pageTransform() const
{
  Dim c = std::cos(angle), s = std::sin(angle);
  return Transform2D(c, s, -s, c, origin.x, origin.y);
}

Rect RulingFrame::localBBox(const Rect& r) const
{
  // the warp is y only and monotonic, so warping the affine box is the box of the warped points
  if(angle == 0)
    return r.isValid() ? warpRect(Rect(r).translate(-origin.x, -origin.y)) : r;
  Rect result;
  for(Point p : { Point(r.left, r.top), Point(r.right, r.top), Point(r.right, r.bottom), Point(r.left, r.bottom) })
    result.rectUnion(toLocal(p));
  return result;
}

Rect RulingFrame::pageBBox(const Rect& r) const
{
  if(angle == 0 && !lines)
    return r.isValid() ? Rect(r).translate(origin.x, origin.y) : r;
  if(angle == 0)
    return r.isValid() ? Rect::ltrb(r.left, unwarpY(r.top), r.right, unwarpY(r.bottom)).translate(origin.x, origin.y) : r;
  Rect result;
  for(Point p : { Point(r.left, r.top), Point(r.right, r.top), Point(r.right, r.bottom), Point(r.left, r.bottom) })
    result.rectUnion(toPage(p));
  return result;
}

int RulingFrame::line(Point p, Dim fallback) const
{
  return int(std::floor(toLocal(p).y/yrulingOr(fallback)));
}

std::vector<Point> RulingFrame::bandPolygon(int line, Dim x0, Dim x1, Dim fallback) const
{
  Dim top = yForLine(line, fallback);
  Dim bottom = top + yrulingOr(fallback);
  return { toPage(Point(x0, top)), toPage(Point(x1, top)), toPage(Point(x1, bottom)), toPage(Point(x0, bottom)) };
}

Point RulingFrame::snapToGrid(Point p, Dim fallback) const
{
  Dim yr = yrulingOr(fallback);
  Dim xr = xRuling > 0 ? xRuling : yr;
  Point local = toLocal(p);
  return toPage(Point(std::floor(local.x/xr + 0.5)*xr, std::floor(local.y/yr + 0.5)*yr));
}

InsertLinesStart insertLinesStart(Dim localY, Dim yr, const std::function<bool(int)>& lineHasInk)
{
  int rule = int(std::floor(localY/yr + 0.5));
  if(std::abs(localY - rule*yr) <= INSERT_LINES_SNAP*yr)
    return {lineHasInk(rule - 1) ? rule - 1 : rule, true};
  return {int(std::floor(localY/yr)), false};
}

Point snapCornerToRect(const RulingFrame& frame, const std::vector<Point>& corners, int index, Point pos, Dim tolerance)
{
  if(corners.size() != 4 || index < 0 || index >= 4 || tolerance <= 0)
    return pos;
  Point local = frame.toLocal(pos);
  Point prev = frame.toLocal(corners[(index + 3)%4]);
  Point next = frame.toLocal(corners[(index + 1)%4]);
  // the neighbour whose edge runs more nearly along x is the horizontal one; the other is the vertical one
  Point diffPrev = prev - local;
  bool prevHorizontal = std::abs(diffPrev.x) >= std::abs(diffPrev.y);
  Point horizontal = prevHorizontal ? prev : next;
  Point vertical = prevHorizontal ? next : prev;
  if(std::abs(local.y - horizontal.y) <= tolerance)
    local.y = horizontal.y;
  if(std::abs(local.x - vertical.x) <= tolerance)
    local.x = vertical.x;
  return frame.toPage(local);
}

// RulingRegionParams

constexpr Dim RulingRegionParams::MIN_PITCH;  // C++14: std::max takes it by reference

// a line count beyond which a region is not drawn line by line; only reachable with a pitch far below
//  anything the UI offers, but a corrupt file should not be able to hang the renderer
static constexpr int MAX_REGION_LINES = 4000;

static std::vector<Point> localCorners(const RulingRegionParams& params)
{
  RulingFrame frame = params.frame();
  std::vector<Point> local;
  local.reserve(params.corners.size());
  for(const Point& p : params.corners)
    local.push_back(frame.toLocalAffine(p));
  return local;
}

RulingRegionParams RulingRegionParams::resizedByHandle(Point startPos, Point pos, bool fromTopLeft, Dim minSize) const
{
  RulingRegionParams params = *this;
  RulingFrame frame = this->frame();
  Rect box;
  for(const Point& local : localCorners(*this))
    box.rectUnion(local);
  if(box.width() <= 0 || box.height() <= 0)
    return params;
  Point drag = frame.toLocalDir(pos - startPos);
  // the dragged edge moves by drag; the opposite one is the anchor
  Dim scaleX = std::max(box.width() + (fromTopLeft ? -drag.x : drag.x), minSize)/box.width();
  Dim scaleY = std::max(box.height() + (fromTopLeft ? -drag.y : drag.y), minSize)/box.height();
  Point anchor = fromTopLeft ? Point(box.right, box.bottom) : Point(box.left, box.top);
  for(Point& corner : params.corners) {
    Point local = frame.toLocalAffine(corner) - anchor;
    corner = frame.toPageAffine(anchor + Point(local.x*scaleX, local.y*scaleY));
  }
  return params;
}

bool RulingRegionParams::contains(Point p) const
{
  return isValid() && pointInPolygon(corners, p);
}

Point RulingRegionParams::clampInside(Point p) const
{
  if(!isValid() || contains(p))
    return p;
  Point best = p;
  Dim bestdist = MAX_DIM;
  for(size_t ii = 0; ii < corners.size(); ++ii) {
    Point a = corners[ii], b = corners[(ii + 1) % corners.size()];
    Point ab = b - a;
    Dim len2 = ab.x*ab.x + ab.y*ab.y;
    Dim t = len2 > 0 ? std::min(Dim(1), std::max(Dim(0), ((p.x - a.x)*ab.x + (p.y - a.y)*ab.y)/len2)) : 0;
    Point q = a + t*ab;
    Dim dist = q.dist(p);
    if(dist < bestdist) {
      bestdist = dist;
      best = q;
    }
  }
  return best;
}

Rect RulingRegionParams::bounds() const
{
  Rect r;
  for(const Point& p : corners)
    r.rectUnion(Rect::ltrb(p.x, p.y, p.x, p.y));
  return r;
}

Path2D RulingRegionParams::outlinePath() const
{
  Path2D path;
  if(!isValid())
    return path;
  path.moveTo(corners[0]);
  for(size_t ii = 1; ii < corners.size(); ++ii)
    path.lineTo(corners[ii]);
  path.closeSubpath();
  return path;
}

// Crossings of the horizontal line y = `level` with a polygon, as sorted x values.  Half-open on y, so
//  a line through a vertex counts it once and a line along a horizontal edge counts nothing; pairing
//  the sorted crossings then gives the inside spans of any simple polygon, convex or not.
static std::vector<Dim> spanCrossings(const std::vector<Point>& poly, Dim level)
{
  std::vector<Dim> xs;
  for(size_t ii = 0, jj = poly.size() - 1; ii < poly.size(); jj = ii++) {
    const Point& a = poly[jj];
    const Point& b = poly[ii];
    if((a.y <= level) != (b.y <= level))
      xs.push_back(a.x + (level - a.y)*(b.x - a.x)/(b.y - a.y));
  }
  std::sort(xs.begin(), xs.end());
  return xs;
}

// Lines of one ruling family, clipped to the outline.  Works in a frame where the family's lines are
//  horizontal: `local` is the outline in that frame and `toPage` maps a point back.  Lines lying on the
//  outline's own top or bottom extreme are skipped - a region's border is not one of its rule lines,
//  just as the page's ruling starts one pitch below the top edge.
template<typename ToPage>
static void addClippedLines(Path2D& path, const std::vector<Point>& local, Dim pitch, ToPage toPage)
{
  if(pitch <= 0 || local.size() < 3)
    return;
  Dim ymin = local[0].y, ymax = local[0].y;
  for(const Point& p : local) {
    ymin = std::min(ymin, p.y);
    ymax = std::max(ymax, p.y);
  }
  const Dim eps = 1E-6*std::max(Dim(1), ymax - ymin);
  int kmin = int(std::floor((ymin + eps)/pitch)) + 1;
  int kmax = int(std::ceil((ymax - eps)/pitch)) - 1;
  if(kmax - kmin > MAX_REGION_LINES)
    return;
  for(int k = kmin; k <= kmax; ++k) {
    Dim level = k*pitch;
    std::vector<Dim> xs = spanCrossings(local, level);
    for(size_t ii = 0; ii + 1 < xs.size(); ii += 2)
      path.addLine(toPage(Point(xs[ii], level)), toPage(Point(xs[ii+1], level)));
  }
}

// Staff lines, clipped to the outline.  Like addClippedLines, but the lines are 5 per band, not one, and a
//  line on the outline's extreme is kept: the border is no reason to lose half a staff.
template<typename ToPage>
static void addClippedStaves(Path2D& path, const std::vector<Point>& local, Dim yr, ToPage toPage)
{
  if(yr <= 0 || local.size() < 3)
    return;
  Dim ymin = local[0].y, ymax = local[0].y;
  for(const Point& p : local) {
    ymin = std::min(ymin, p.y);
    ymax = std::max(ymax, p.y);
  }
  int kmin = int(std::floor(ymin/yr)) - 1;
  int kmax = int(std::ceil(ymax/yr));
  if(kmax - kmin > MAX_REGION_LINES)
    return;
  for(int k = kmin; k <= kmax; ++k) {
    for(int ii = 0; ii < STAFF_LINES; ++ii) {
      Dim level = k*yr + staffLineOffset(ii, yr);
      if(level <= ymin || level >= ymax)
        continue;
      std::vector<Dim> xs = spanCrossings(local, level);
      for(size_t jj = 0; jj + 1 < xs.size(); jj += 2)
        path.addLine(toPage(Point(xs[jj], level)), toPage(Point(xs[jj+1], level)));
    }
  }
}

Path2D RulingRegionParams::linesPath() const
{
  Path2D path;
  if(!isValid() || dotRadius > 0)
    return path;
  RulingFrame frame = this->frame();
  std::vector<Point> local = localCorners(*this);
  if(staff) {
    addClippedStaves(path, local, yRuling, [&](Point p){ return frame.toPage(p); });
    return path;
  }
  if(frame.isUneven()) {
    // line k is at line-space k*yRuling; clipped in affine local, where the outline's edges are straight.
    //  Past the marks the end spacing goes on, so what is drawn is what every ruled tool sees.
    Dim ymin = local[0].y, ymax = local[0].y;
    for(const Point& p : local) {
      ymin = std::min(ymin, p.y);
      ymax = std::max(ymax, p.y);
    }
    const Dim eps = 1E-6*std::max(Dim(1), ymax - ymin);
    int kmin = int(std::floor(frame.warpY(ymin + eps)/yRuling)) + 1;
    int kmax = int(std::ceil(frame.warpY(ymax - eps)/yRuling)) - 1;
    if(kmax - kmin > MAX_REGION_LINES)
      return path;
    for(int k = kmin; k <= kmax; ++k) {
      Dim level = frame.unwarpY(k*yRuling);
      std::vector<Dim> xs = spanCrossings(local, level);
      for(size_t ii = 0; ii + 1 < xs.size(); ii += 2)
        path.addLine(frame.toPageAffine(Point(xs[ii], level)), frame.toPageAffine(Point(xs[ii+1], level)));
    }
    return path;
  }
  addClippedLines(path, local, yRuling, [&](Point p){ return frame.toPage(p); });
  // the x ruling's lines are horizontal in a frame turned a further quarter turn: swap the axes
  std::vector<Point> swapped;
  for(const Point& p : local)
    swapped.push_back(Point(p.y, p.x));
  addClippedLines(path, swapped, xRuling, [&](Point p){ return frame.toPage(Point(p.y, p.x)); });
  return path;
}

Path2D RulingRegionParams::dotsPath() const
{
  Path2D path;
  if(!isValid() || dotRadius <= 0 || (xRuling <= 0 && yRuling <= 0))
    return path;
  // same pattern as Page::generateRuleLayer: dots at the grid intersections with both rulings set,
  //  otherwise a dotted line along the one that is
  Dim r = dotRadius;
  Dim linePitch = std::max(4*r, Dim(4));
  Dim dx = xRuling > 0 ? xRuling : linePitch;
  Dim dy = yRuling > 0 ? yRuling : linePitch;
  RulingFrame frame = this->frame();
  std::vector<Point> local = localCorners(*this);
  Rect lb;
  for(const Point& p : local)
    lb.rectUnion(Rect::ltrb(p.x, p.y, p.x, p.y));
  Dim x0 = xRuling > 0 ? 0 : dx/2;
  Dim y0 = yRuling > 0 ? 0 : dy/2;
  int imin = int(std::ceil((lb.left - x0)/dx)), imax = int(std::floor((lb.right - x0)/dx));
  int jmin = int(std::ceil((lb.top - y0)/dy)), jmax = int(std::floor((lb.bottom - y0)/dy));
  if(double(imax - imin + 1)*double(jmax - jmin + 1) > double(MAX_REGION_LINES)*100)
    return path;
  for(int j = jmin; j <= jmax; ++j) {
    for(int i = imin; i <= imax; ++i) {
      Point lp(x0 + i*dx, y0 + j*dy);
      // keep a dot clear of the border, which a dot straddling it would blur
      if(!pointInPolygon(local, lp))
        continue;
      Point pp = frame.toPage(lp);
      path.addEllipse(pp.x, pp.y, r, r);
    }
  }
  return path;
}

void RulingRegionParams::sanitize()
{
  auto finite = [](Dim v) { return std::isfinite(v); };
  for(const Point& p : corners) {
    if(!finite(p.x) || !finite(p.y)) {
      corners.clear();
      break;
    }
  }
  if(!finite(origin.x) || !finite(origin.y))
    origin = corners.empty() ? Point(0, 0) : corners[0];
  if(!finite(angle))
    angle = 0;
  auto pitch = [](Dim v) { return std::isfinite(v) && v > 0 ? std::max(v, MIN_PITCH) : Dim(0); };
  xRuling = pitch(xRuling);
  yRuling = pitch(yRuling);
  dotRadius = std::isfinite(dotRadius) && dotRadius > 0 ? std::min(dotRadius, Dim(50)) : Dim(0);
  if(staff) {
    // a staff is horizontal lines only
    xRuling = 0;
    dotRadius = 0;
    axes = false;
  }
  if(axes) {
    // a coordinate system is a squared grid: plotted points need both pitches, and no dots
    if(xRuling <= 0)
      xRuling = yRuling;
    if(yRuling <= 0)
      yRuling = xRuling;
    dotRadius = 0;
    if(xRuling <= 0)
      axes = false;
  }
  // uneven lines: re-derived from the marks, never trusted from the source (setLineMarks makes it lined)
  if(!lineMarks.empty())
    setLineMarks(lineMarks);
  else
    lineTable.reset();
  // the kept (inactive) marks: the same cleaning as setLineMarks, rebased onto their first; dropped when
  //  marks are active (only one set at a time) or their point is not finite
  inactiveMarks.erase(std::remove_if(inactiveMarks.begin(), inactiveMarks.end(),
      [](Dim m) { return !std::isfinite(m); }), inactiveMarks.end());
  if(!lineMarks.empty() || !finite(inactiveMarksOrigin.x) || !finite(inactiveMarksOrigin.y))
    inactiveMarks.clear();
  std::sort(inactiveMarks.begin(), inactiveMarks.end());
  std::vector<Dim> kept;
  for(Dim mark : inactiveMarks) {
    if(kept.empty() || mark - kept.back() >= MIN_PITCH)
      kept.push_back(mark);
  }
  if(kept.size() > size_t(MAX_REGION_LINES))
    kept.resize(MAX_REGION_LINES);
  if(!kept.empty() && kept.front() != 0) {
    RulingFrame affine(inactiveMarksOrigin, angle, 0, 0);
    inactiveMarksOrigin = affine.toPageAffine(Point(0, kept.front()));
    Dim first = kept.front();
    for(Dim& mark : kept)
      mark -= first;
  }
  inactiveMarks = kept;
  if(inactiveMarks.empty())
    inactiveMarksOrigin = Point(0, 0);
}

void RulingRegionParams::setUneven(bool on)
{
  if(!on) {
    if(lineMarks.empty())
      return;
    inactiveMarks = lineMarks;
    inactiveMarksOrigin = origin;   // the origin sits on the first mark
    // even lines at the current yRuling (the median spacing), from the first mark
    setLineMarks({});
    return;
  }
  if(inactiveMarks.empty())
    return;
  // the kept marks as local y from the current origin (which the even lines may have moved)
  RulingFrame affine(origin, angle, 0, 0);
  Dim offset = affine.toLocalAffine(inactiveMarksOrigin).y;
  std::vector<Dim> marks;
  for(Dim mark : inactiveMarks)
    marks.push_back(offset + mark);
  inactiveMarks.clear();
  inactiveMarksOrigin = Point(0, 0);
  setLineMarks(marks);
}

void RulingRegionParams::transform(const Transform2D& tf)
{
  Point o = tf.map(origin);
  RulingFrame f = frame();
  Point ux = tf.map(origin + f.toPageDir(Point(1, 0))) - o;
  Point uy = tf.map(origin + f.toPageDir(Point(0, 1))) - o;
  for(Point& p : corners)
    p = tf.map(p);
  origin = o;
  // A mirror is not expressible (the ruling has no handedness to flip): taking the angle from the image
  //  of x alone would turn the frame upside down.  Take it from the image of y instead, so local y still
  //  points down the lines the ink was written on.
  if(cross(ux, uy) < 0)
    angle = std::atan2(-uy.x, uy.y);
  else
    angle = std::atan2(ux.y, ux.x);
  // pitches follow the scale along their own axes, so a uniformly scaled region keeps its ink on its lines
  xRuling *= ux.dist();
  yRuling *= uy.dist();
  dotRadius *= std::sqrt(ux.dist()*uy.dist());
  // the marks are local y from the origin, so they scale like a pitch along y
  if(!lineMarks.empty()) {
    for(Dim& mark : lineMarks)
      mark *= uy.dist();
    updateLineTable();
  }
  // kept marks: their own point moves with the patch, their spacings scale like the active ones
  if(!inactiveMarks.empty()) {
    inactiveMarksOrigin = tf.map(inactiveMarksOrigin);
    for(Dim& mark : inactiveMarks)
      mark *= uy.dist();
  }
}

void RulingRegionParams::setPitchesAbout(Point fixedPoint, Dim newXRuling, Dim newYRuling)
{
  // the fixed point's local position, in pitches, is kept: new local = old local scaled per axis, and the
  //  origin follows from that.  The angle does not change, so the old frame's directions still hold.
  RulingFrame oldFrame = frame();
  if(!lineMarks.empty()) {
    // uneven: every mark is scaled about the fixed point in y, which keeps each line's phase there in the
    //  same sense (a line through it stays through it); the marks then rebase the origin as always
    Dim fixedY = oldFrame.toLocalAffine(fixedPoint).y;
    Dim scaleY = yRuling > 0 && newYRuling > 0 ? newYRuling/yRuling : 1;
    std::vector<Dim> marks;
    for(Dim mark : lineMarks)
      marks.push_back(fixedY + (mark - fixedY)*scaleY);
    setLineMarks(marks);
    // one mark only phases even lines, whose pitch is then the slider's
    if(!lineTable && newYRuling > 0)
      yRuling = newYRuling;
    return;
  }
  Point fixedLocal = oldFrame.toLocal(fixedPoint);
  Dim scaleX = xRuling > 0 && newXRuling > 0 ? newXRuling/xRuling : 1;
  Dim scaleY = yRuling > 0 && newYRuling > 0 ? newYRuling/yRuling : 1;
  origin = fixedPoint - oldFrame.toPageDir(Point(fixedLocal.x*scaleX, fixedLocal.y*scaleY));
  xRuling = newXRuling;
  yRuling = newYRuling;
}

// Uneven lines

void RulingRegionParams::setLineMarks(std::vector<Dim> marks)
{
  marks.erase(std::remove_if(marks.begin(), marks.end(), [](Dim m) { return !std::isfinite(m); }), marks.end());
  std::sort(marks.begin(), marks.end());
  std::vector<Dim> kept;
  for(Dim mark : marks) {
    if(kept.empty() || mark - kept.back() >= MIN_PITCH)
      kept.push_back(mark);
  }
  if(kept.size() > size_t(MAX_REGION_LINES))
    kept.resize(MAX_REGION_LINES);
  if(kept.empty()) {
    lineMarks.clear();
    lineTable.reset();
    return;
  }
  // the origin goes to the first mark (along the lines' normal: x is not the marks' business)
  RulingFrame affine(origin, angle, 0, 0);
  origin = affine.toPageAffine(Point(0, kept.front()));
  Dim first = kept.front();
  for(Dim& mark : kept)
    mark -= first;
  lineMarks = kept;
  xRuling = 0;
  dotRadius = 0;
  staff = false;
  axes = false;
  updateLineTable();
}

void RulingRegionParams::updateLineTable()
{
  lineTable.reset();
  if(lineMarks.size() < 2)
    return;
  std::vector<Dim> ys = fillLineGaps(lineMarks);
  if(ys.size() < 2 || ys.size() > size_t(MAX_REGION_LINES))
    return;
  std::vector<Dim> spacings;
  for(size_t ii = 1; ii < ys.size(); ++ii)
    spacings.push_back(ys[ii] - ys[ii-1]);
  std::nth_element(spacings.begin(), spacings.begin() + spacings.size()/2, spacings.end());
  yRuling = std::max(spacings[spacings.size()/2], MIN_PITCH);
  auto table = std::make_shared<UnevenLines>();
  table->ys = std::move(ys);
  lineTable = table;
}

const std::vector<Dim>& RulingRegionParams::unevenLineYs() const
{
  static const std::vector<Dim> none;
  return lineTable ? lineTable->ys : none;
}

std::vector<Dim> fillLineGaps(const std::vector<Dim>& marks)
{
  if(marks.size() < 2)
    return marks;
  const size_t nsp = marks.size() - 1;
  std::vector<Dim> spacing(nsp);
  for(size_t ii = 0; ii < nsp; ++ii)
    spacing[ii] = marks[ii+1] - marks[ii];
  // units: no more than LINE_GAP_UNIT_FACTOR times the smaller neighbouring spacing
  std::vector<bool> unit(nsp, true);
  for(size_t ii = 0; ii < nsp; ++ii) {
    Dim neighbour = MAX_DIM;
    if(ii > 0)
      neighbour = std::min(neighbour, spacing[ii-1]);
    if(ii + 1 < nsp)
      neighbour = std::min(neighbour, spacing[ii+1]);
    unit[ii] = neighbour == MAX_DIM || spacing[ii] <= LINE_GAP_UNIT_FACTOR*neighbour;
  }
  std::vector<Dim> lines = {marks[0]};
  for(size_t ii = 0; ii < nsp; ++ii) {
    const Dim s = spacing[ii];
    int count = 1;
    Dim before = 0, after = 0;
    if(!unit[ii]) {
      for(size_t jj = ii; jj-- > 0;) {
        if(unit[jj]) { before = spacing[jj]; break; }
      }
      for(size_t jj = ii + 1; jj < nsp; ++jj) {
        if(unit[jj]) { after = spacing[jj]; break; }
      }
      if(before <= 0)
        before = after;
      if(after <= 0)
        after = before;
      if(before > 0) {
        Dim lo = std::min(before, after), hi = std::max(before, after);
        Dim ideal = s/((before + after)/2);
        // the integers that put the fill's mean pitch between the two references, when there are any
        Dim minCount = std::ceil(s/hi - 1E-9), maxCount = std::floor(s/lo + 1E-9);
        Dim pick = std::floor(ideal + 0.5);
        if(minCount <= maxCount)
          pick = std::min(std::max(pick, minCount), maxCount);
        count = int(std::min(std::max(pick, Dim(1)), Dim(MAX_REGION_LINES)));
      }
    }
    if(count > 1) {
      // an arithmetic progression of `count` spacings with mean s/count, as wide as [lo, hi] allows
      const Dim mean = s/count;
      const Dim lo = std::min(before, after), hi = std::max(before, after);
      const Dim half = std::max(Dim(0), std::min(mean - lo, hi - mean));
      const Dim step = (after >= before ? 2 : -2)*half/(count - 1);
      Dim y = marks[ii];
      for(int jj = 0; jj + 1 < count; ++jj) {
        y += mean + step*(jj - (count - 1)/Dim(2));
        lines.push_back(y);
      }
    }
    // the mark itself, exactly: the fill's rounding never moves a dot
    lines.push_back(marks[ii+1]);
  }
  return lines;
}

// Detection.  All lengths below are local units (page units in an unscaled patch); converted to rows with
//  the profile's rowStep.
static constexpr Dim DETECT_BACKGROUND_HALF = 4;   // how much paper either side of a row is its background
static constexpr Dim DETECT_MAX_LINE_WIDTH = 4;    // a rule line is thin; a row of text is not
static constexpr Dim DETECT_MIN_PITCH = 8;
static constexpr Dim DETECT_MAX_PITCH = 200;
static constexpr int DETECT_MIN_LINES = 4;
static constexpr Dim DETECT_MIN_COVERAGE = 0.6;    // found / expected lines over the run
static constexpr Dim DETECT_MIN_EXPLAINED = 0.5;   // share of all thin dark rows' strength that is the lines
static constexpr Dim DETECT_MAX_IRREGULARITY = 0.12;  // median change of spacing between neighbours, relative
static constexpr Dim DETECT_SEARCH = 0.3;          // the next line is looked for within +-30% of a pitch
static constexpr int DETECT_MAX_MISSES = 2;        // missing lines in a row before a run ends

static Dim medianOf(std::vector<Dim> values)
{
  if(values.empty())
    return 0;
  std::nth_element(values.begin(), values.begin() + values.size()/2, values.end());
  return values[values.size()/2];
}

std::vector<Dim> detectRuleLines(const std::vector<float>& profile, Dim rowStep, std::string* reportOut)
{
  std::vector<Dim> found;
  char buff[256];
  auto report = [&](const char* text) { if(reportOut) *reportOut = text; };
  const int n = int(profile.size());
  if(!(rowStep > 0) || n < 16) {
    report("profile too short");
    return found;
  }
  auto rows = [rowStep](Dim units) { return units/rowStep; };
  // 1. thin dark rows: how much darker a row is than the paper just above it *and* just below it (the
  //  larger of the two sides' medians, past a small gap for the line's own thickness).  A rule line is
  //  darker than both; the top or bottom edge of a row of handwriting is darker than one side only, so it
  //  is not mistaken for a thin line, as it would be against a centred median
  const int gap = std::max(1, int(std::ceil(rows(DETECT_MAX_LINE_WIDTH/2))));
  const int reach = gap + std::max(2, int(std::lround(rows(DETECT_BACKGROUND_HALF))));
  std::vector<Dim> high(n), window;
  auto sideMedian = [&](int from, int to) {
    from = std::max(0, from);
    to = std::min(n - 1, to);
    if(from > to)
      return Dim(-1);
    window.assign(profile.begin() + from, profile.begin() + to + 1);
    std::nth_element(window.begin(), window.begin() + window.size()/2, window.end());
    return Dim(window[window.size()/2]);
  };
  for(int ii = 0; ii < n; ++ii) {
    Dim above = sideMedian(ii - reach, ii - gap), below = sideMedian(ii + gap, ii + reach);
    Dim background = std::max(above, below);
    high[ii] = background < 0 ? 0 : profile[ii] - background;
  }
  std::vector<Dim> absDev(n);
  for(int ii = 0; ii < n; ++ii)
    absDev[ii] = std::abs(high[ii]);
  const Dim sigma = 1.4826*medianOf(absDev);
  const Dim threshold = std::max(Dim(4)*sigma, Dim(0.01));
  // 2. peaks: the top of each run of rows over the threshold, refined to a fraction of a row, kept if thin
  struct Peak { Dim row; Dim value; };
  std::vector<Peak> peaks;
  const Dim maxWidth = rows(DETECT_MAX_LINE_WIDTH);
  for(int ii = 0; ii < n;) {
    if(high[ii] <= threshold) { ++ii; continue; }
    int top = ii, jj = ii;
    for(; jj < n && high[jj] > threshold; ++jj) {
      if(high[jj] > high[top])
        top = jj;
    }
    int left = top, right = top;
    while(left > 0 && high[left-1] > high[top]/2) --left;
    while(right + 1 < n && high[right+1] > high[top]/2) ++right;
    if(right - left + 1 <= maxWidth + 1) {
      Dim offset = 0;
      if(top > 0 && top + 1 < n) {
        Dim a = high[top-1], b = high[top], c = high[top+1];
        Dim denom = a - 2*b + c;
        if(denom < 0)
          offset = std::min(Dim(0.5), std::max(Dim(-0.5), (a - c)/(2*denom)));
      }
      peaks.push_back(Peak{top + offset, high[top]});
    }
    ii = jj;
  }
  if(int(peaks.size()) < DETECT_MIN_LINES) {
    snprintf(buff, sizeof(buff), "only %d thin dark rows", int(peaks.size()));
    report(buff);
    return found;
  }
  // 3. the pitch to start from: the median spacing of neighbouring thin rows in the pitch range (robust to
  //  a minority of stray ones - an underline, the edge of a box)
  std::vector<Dim> spacings;
  for(size_t ii = 1; ii < peaks.size(); ++ii) {
    Dim spacing = peaks[ii].row - peaks[ii-1].row;
    if(spacing >= rows(DETECT_MIN_PITCH) && spacing <= rows(DETECT_MAX_PITCH))
      spacings.push_back(spacing);
  }
  if(int(spacings.size()) < DETECT_MIN_LINES - 1) {
    report("no spacing in the line pitch range");
    return found;
  }
  const Dim startPitch = medianOf(spacings);
  // 4. follow the lines from the strongest one, up and down, the expected pitch tracking the spacing just
  //  found (so a pitch that changes gradually down the page, as on a photographed page, is followed); a
  //  line that is missing (faded, written over) is skipped, which leaves a gap the gap rule fills
  size_t strongest = 0;
  for(size_t ii = 1; ii < peaks.size(); ++ii) {
    if(peaks[ii].value > peaks[strongest].value)
      strongest = ii;
  }
  std::vector<const Peak*> chain = {&peaks[strongest]};
  int expectedSlots = 1;
  for(int dir : {1, -1}) {
    Dim pitch = startPitch;
    Dim last = peaks[strongest].row;
    int misses = 0;
    Dim expect = last + dir*pitch;
    while(expect >= -pitch*DETECT_SEARCH && expect <= n - 1 + pitch*DETECT_SEARCH) {
      // the strongest candidate, discounted by how far it is from where the line was expected: a faint
      //  thin row in handwriting near the spot loses to the line a little further off
      const Peak* best = NULL;
      Dim bestScore = 0;
      for(const Peak& peak : peaks) {
        Dim off = std::abs(peak.row - expect)/(DETECT_SEARCH*pitch);
        Dim score = peak.value*(1 - 0.5*off);
        if(off <= 1 && score > bestScore) {
          best = &peak;
          bestScore = score;
        }
      }
      ++expectedSlots;
      if(best) {
        Dim measured = std::abs(best->row - last)/(misses + 1);
        pitch = 0.6*pitch + 0.4*measured;
        last = best->row;
        chain.push_back(best);
        misses = 0;
        expect = last + dir*pitch;
      }
      else if(++misses > DETECT_MAX_MISSES)
        break;
      else
        expect += dir*pitch;
    }
    // slots past the last line found on this side are the patch's end, not missing lines
    expectedSlots -= misses;
  }
  std::sort(chain.begin(), chain.end(), [](const Peak* a, const Peak* b) { return a->row < b->row; });
  // 5. is it a ruling?  Enough lines, few missing, most of the thin dark rows' strength on them, and a
  //  spacing that changes gradually if at all (each spacing per line against the one before)
  Dim chainStrength = 0, allStrength = 0;
  for(const Peak* peak : chain)
    chainStrength += peak->value;
  for(const Peak& peak : peaks)
    allStrength += peak.value;
  std::vector<Dim> perLine, changes;
  for(size_t ii = 1; ii < chain.size(); ++ii) {
    Dim spacing = chain[ii]->row - chain[ii-1]->row;
    Dim steps = std::max(Dim(1), std::floor(spacing/startPitch + 0.5));
    perLine.push_back(spacing/steps);
  }
  for(size_t ii = 1; ii < perLine.size(); ++ii)
    changes.push_back(std::abs(perLine[ii] - perLine[ii-1])/std::max(perLine[ii], perLine[ii-1]));
  const Dim coverage = Dim(chain.size())/std::max(1, expectedSlots);
  const Dim explained = allStrength > 0 ? chainStrength/allStrength : 0;
  const Dim irregularity = medianOf(changes);
  snprintf(buff, sizeof(buff), "%d lines, pitch ~%.1f, coverage %.2f, explained %.2f, irregularity %.3f",
      int(chain.size()), double(startPitch*rowStep), double(coverage), double(explained), double(irregularity));
  if(int(chain.size()) < DETECT_MIN_LINES || coverage < DETECT_MIN_COVERAGE || explained < DETECT_MIN_EXPLAINED
      || irregularity > DETECT_MAX_IRREGULARITY) {
    report((std::string("rejected: ") + buff).c_str());
    return found;
  }
  report(buff);
  for(const Peak* peak : chain)
    found.push_back((peak->row + 0.5)*rowStep);  // row i covers [i, i+1) steps
  return found;
}

// a coordinate system's marks, in grid cells
static constexpr Dim AXIS_ARROW_CELLS = 0.6;      // arrowhead length (its half width is half that)
static constexpr Dim AXIS_TICK_HALF_CELLS = 0.2;  // a tick reaches this far either side of its axis
static constexpr Dim AXIS_LABEL_CELLS = 0.55;     // number height
static constexpr Dim AXIS_LABEL_MAX = 18;         // ... but no larger than body text, however coarse the grid

// The ticks of one axis, as multiples k of the tick step: the axis lies along local y = 0 of `local`
//  (crossings `xs`, sorted), and its positive end, where the arrowhead goes, is at the larger x when
//  positiveDir > 0, else at the smaller.  0 (the origin) is no tick, and none crowds the arrowhead.
static std::vector<int> axisTickIndices(const std::vector<Dim>& xs, Dim tickStep, Dim arrowLen, Dim positiveDir)
{
  std::vector<int> ticks;
  if(xs.size() < 2 || tickStep <= 0)
    return ticks;
  Dim tip = positiveDir > 0 ? xs.back() : xs.front();
  int kmin = int(std::ceil(xs.front()/tickStep)), kmax = int(std::floor(xs.back()/tickStep));
  if(kmax - kmin > MAX_REGION_LINES)
    return ticks;
  for(int k = kmin; k <= kmax; ++k) {
    Dim pos = k*tickStep;
    if(k == 0 || std::abs(pos - tip) < arrowLen)
      continue;
    // only on the axis itself: a concave outline can split it into several spans
    bool onAxis = false;
    for(size_t ii = 0; ii + 1 < xs.size(); ii += 2)
      onAxis = onAxis || (pos >= xs[ii] && pos <= xs[ii+1]);
    if(onAxis)
      ticks.push_back(k);
  }
  return ticks;
}

// One axis, in a frame where it is horizontal at y = 0: its line clipped to the outline, an open arrowhead
//  at its positive end and a tick every tickStep.
template<typename ToPage>
static void addAxis(Path2D& path, const std::vector<Point>& local, Dim cell, Dim positiveDir, ToPage toPage)
{
  std::vector<Dim> xs = spanCrossings(local, 0);
  if(xs.size() < 2)
    return;
  for(size_t ii = 0; ii + 1 < xs.size(); ii += 2)
    path.addLine(toPage(Point(xs[ii], 0)), toPage(Point(xs[ii+1], 0)));
  Dim arrowLen = AXIS_ARROW_CELLS*cell;
  Dim tip = positiveDir > 0 ? xs.back() : xs.front();
  Point arrowBack(tip - positiveDir*arrowLen, 0);
  path.moveTo(toPage(arrowBack + Point(0, arrowLen/2)));
  path.lineTo(toPage(Point(tip, 0)));
  path.lineTo(toPage(arrowBack - Point(0, arrowLen/2)));
  Dim tickHalf = AXIS_TICK_HALF_CELLS*cell;
  for(int k : axisTickIndices(xs, AXIS_TICK_CELLS*cell, arrowLen, positiveDir))
    path.addLine(toPage(Point(k*AXIS_TICK_CELLS*cell, -tickHalf)), toPage(Point(k*AXIS_TICK_CELLS*cell, tickHalf)));
}

Path2D RulingRegionParams::axesPath() const
{
  Path2D path;
  Dim cell = axisCell();
  if(!isValid() || !axes || cell <= 0)
    return path;
  RulingFrame frame = this->frame();
  std::vector<Point> local = localCorners(*this);
  // x axis: local y = 0, positive to the right
  addAxis(path, local, cell, 1, [&](Point p){ return frame.toPage(p); });
  // y axis: local x = 0, made horizontal by swapping the axes as linesPath does; math y grows up the page,
  //  which is local -y, so its positive end is the smaller swapped x
  std::vector<Point> swapped;
  for(const Point& p : local)
    swapped.push_back(Point(p.y, p.x));
  addAxis(path, swapped, cell, -1, [&](Point p){ return frame.toPage(Point(p.y, p.x)); });
  return path;
}

Dim RulingRegionParams::axisLabelFontSize() const
{
  return std::min(AXIS_LABEL_CELLS*axisCell(), AXIS_LABEL_MAX);
}

std::vector<AxisLabel> RulingRegionParams::axisLabels() const
{
  std::vector<AxisLabel> labels;
  Dim cell = axisCell();
  if(!isValid() || !axes || cell <= 0)
    return labels;
  std::vector<Point> local = localCorners(*this);
  std::vector<Point> swapped;
  for(const Point& p : local)
    swapped.push_back(Point(p.y, p.x));
  Dim fontSize = axisLabelFontSize();
  Dim tickStep = AXIS_TICK_CELLS*cell;
  Dim arrowLen = AXIS_ARROW_CELLS*cell;
  // clear of the tick, by a quarter of the number's height
  Dim gap = AXIS_TICK_HALF_CELLS*cell + fontSize/4;
  auto addLabel = [&](Point anchor, int value, bool alignEnd) {
    if(pointInPolygon(local, anchor))
      labels.push_back(AxisLabel{anchor, value, alignEnd});
  };
  // x axis numbers below it, centred on their ticks
  for(int k : axisTickIndices(spanCrossings(local, 0), tickStep, arrowLen, 1))
    addLabel(Point(k*tickStep, gap + 0.75*fontSize), k, false);
  // y axis numbers left of it, against it, vertically centred on their ticks (0.35 em: half a digit's
  //  height above the baseline); up the page is positive
  for(int k : axisTickIndices(spanCrossings(swapped, 0), tickStep, arrowLen, -1))
    addLabel(Point(-gap, k*tickStep + 0.35*fontSize), -k, true);
  // one 0, below and left of the origin, where neither axis's numbers go
  if(pointInPolygon(local, Point(0, 0)))
    addLabel(Point(-gap, gap + 0.75*fontSize), 0, true);
  return labels;
}

int RulingRegionParams::bottomRightCorner() const
{
  if(!isValid())
    return 0;
  std::vector<Point> local = localCorners(*this);
  int best = 0;
  for(size_t ii = 1; ii < local.size(); ++ii) {
    if(local[ii].x + local[ii].y > local[best].x + local[best].y)
      best = int(ii);
  }
  return best;
}

RulingRegionParams RulingRegionParams::fromRect(const Rect& r, Dim xr, Dim yr, Dim dotr, bool staff)
{
  RulingRegionParams params;
  params.corners = { Point(r.left, r.top), Point(r.right, r.top), Point(r.right, r.bottom), Point(r.left, r.bottom) };
  params.origin = Point(r.left, r.top);
  params.xRuling = xr;
  params.yRuling = yr;
  params.dotRadius = dotr;
  params.staff = staff;
  params.outline = true;
  return params;
}

std::string serializeRegionPoints(const std::vector<Point>& points)
{
  std::string out;
  char buff[64];
  for(const Point& p : points) {
    if(!out.empty())
      out += ' ';
    snprintf(buff, sizeof(buff), "%.9g,%.9g", double(p.x), double(p.y));
    out += buff;
  }
  return out;
}

void parseRegionPoints(const char* str, std::vector<Point>& points)
{
  points.clear();
  if(!str)
    return;
  const char* s = str;
  while(*s) {
    char* end = NULL;
    double x = strtod(s, &end);
    if(end == s)
      break;
    s = end;
    while(*s == ',' || isspace((unsigned char)*s)) ++s;
    double y = strtod(s, &end);
    if(end == s)
      break;
    s = end;
    while(*s == ',' || isspace((unsigned char)*s)) ++s;
    points.push_back(Point(x, y));
  }
}

std::string serializeRegionValues(const std::vector<Dim>& values)
{
  std::string out;
  char buff[32];
  for(Dim value : values) {
    if(!out.empty())
      out += ' ';
    snprintf(buff, sizeof(buff), "%.9g", double(value));
    out += buff;
  }
  return out;
}

void parseRegionValues(const char* str, std::vector<Dim>& values)
{
  values.clear();
  if(!str)
    return;
  const char* s = str;
  while(*s) {
    while(*s == ',' || isspace((unsigned char)*s)) ++s;
    char* end = NULL;
    double value = strtod(s, &end);
    if(end == s)
      break;
    values.push_back(value);
    s = end;
  }
}

RulingFrame selectionFrame(const std::vector<Point>& centres, const std::function<RulingFrame(Point)>& frameAt)
{
  std::vector<RulingFrame> frames;
  std::vector<int> votes;
  int best = -1;
  for(const Point& centre : centres) {
    RulingFrame frame = frameAt(centre);
    size_t idx = 0;
    while(idx < frames.size() && frames[idx].region != frame.region)
      ++idx;
    if(idx == frames.size()) {
      frames.push_back(frame);
      votes.push_back(0);
    }
    ++votes[idx];
    // strictly greater: a tie stays with the region met first
    if(best < 0 || votes[idx] > votes[best])
      best = int(idx);
  }
  return best < 0 ? RulingFrame() : frames[best];
}

Dim selectionLineHeight(const std::vector<Point>& centres, const std::function<RulingFrame(Point)>& frameAt, Dim fallback)
{
  return centres.empty() ? fallback : selectionFrame(centres, frameAt).yrulingOr(fallback);
}

SubpagePlacement subpagePlacement(Dim innerW, Dim innerH, Dim pageW, Dim pageH, Dim xRuling, Dim yRuling, Dim margin)
{
  // up to the next multiple of pitch (tolerant of a value already on one), unchanged when there is no ruling
  auto upToPitch = [](Dim value, Dim pitch) {
    return pitch > 0 ? std::ceil(value/pitch - Dim(1E-6))*pitch : value;
  };
  SubpagePlacement place;
  place.width = std::max(pageW, innerW + 2*margin);
  Dim left = (place.width - innerW)/2;
  if(xRuling > 0)
    left = std::max(upToPitch(margin, xRuling), std::floor(left/xRuling)*xRuling);
  Dim top = upToPitch(margin, yRuling);
  place.offset = Point(left, top);
  // snapping can eat into the far margins, so the page grows again where it did
  place.width = std::max(place.width, left + innerW + margin);
  place.height = std::max(pageH, top + innerH + margin);
  return place;
}
