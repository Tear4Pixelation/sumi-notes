#pragma once

// Ruling regions: an area of a page with its own ruling, overriding the page's inside it.
//
// The motivating case is a scanned or imported page whose printed lines are uneven or tilted: an
//  opaque region covers them with clean paper and draws its own lines, and every ruled tool - the
//  centre-on-line marker, ruled select and erase, insert space ruled, snap to grid - follows the
//  region's lines while the pen is inside it.
//
// This file is the geometry only, with no dependency on Element/Page, so it tests standalone like
//  shape.cpp.  The region itself is an Element (see Element::isRulingRegion()); what a ruled tool asks
//  is Page::rulingAt(point), which answers with a RulingFrame - the region's, or the page's own.
//
// Two separate things describe a region, deliberately:
//  - the outline (`corners`), where the region applies and what its paper covers.  Its corners are
//    dragged freely, so it can fit whatever space the page leaves.
//  - the ruling (`origin`, `angle`, pitches), which way the lines run.  Lines are always parallel and
//    evenly spaced: bending them to follow a skewed outline would give "line N" no single height, and
//    every ruled tool depends on that.
//  Reshaping the outline therefore never moves a line; transforming the region (move, rotate, scale)
//  moves both, together with the ink on it, so handwriting stays registered to its lines.

#include <functional>
#include <memory>
#include "basics.h"
#include "ulib/path2d.h"

// Uneven lines (an "uneven Paper Patch", docs/agent/ruling-regions.md): the rule lines of a region whose
//  lines are not evenly spaced, as true local y values (the frame's rotated coordinates, before the line
//  warp below), ascending, at least two.  Line number `base` is ys[0].  Beyond either end the lines go on
//  at the end spacing.
struct UnevenLines
{
  std::vector<Dim> ys;
  int base = 0;
};

// The ruling in effect at a point.  Local coordinates are the frame's own: lines of the y ruling are
//  horizontal there, at local y = k*yRuling, and the x ruling's are vertical at local x = k*xRuling.
//  The page's own ruling is the frame with angle 0 and origin (0, yRuleOffset).
//
// An uneven frame (`lines` set) keeps that promise by warping local y: toLocal() rotates into the frame
//  ("affine local") and then maps y monotonically, linearly within each band, so line k lands at
//  k*yRuling exactly as on an even frame ("line space"); yRuling is then the nominal pitch (the lines'
//  median spacing).  Every ruled tool works in line space unchanged.  What needs care is anything that
//  takes a *transform* or a *direction* across the warp: localTransform()/pageTransform() are the affine
//  part only (follow with warp()/unwarp(), or warpPath()), and a move by a local delta depends on where
//  it starts (pageDelta()/localDelta() instead of toPageDir()/toLocalDir()).  For an even frame every
//  warp is the identity and every one of these is what it always was.
struct RulingFrame
{
  Point origin;
  Dim angle = 0;  // radians, direction of the y ruling's lines
  Dim xRuling = 0;
  Dim yRuling = 0;
  Dim dotRadius = 0;
  // music staves (see staffLineOffsets): yRuling is then the height of one staff band, not a line pitch
  bool staff = false;
  // the region this frame belongs to (an Element*, opaque here); NULL for the page's own ruling
  const void* region = NULL;
  // uneven lines, NULL for evenly spaced ones (shared: frames are copied freely)
  std::shared_ptr<const UnevenLines> lines;

  RulingFrame() {}
  RulingFrame(Point o, Dim a, Dim xr, Dim yr, Dim dr = 0, const void* rg = NULL, bool st = false)
      : origin(o), angle(a), xRuling(xr), yRuling(yr), dotRadius(dr), staff(st), region(rg) {}

  Point toLocal(Point p) const { return warp(toLocalAffine(p)); }
  Point toPage(Point local) const { return toPageAffine(unwarp(local)); }
  // the rotation alone, without the line warp
  Point toLocalAffine(Point p) const;
  Point toPageAffine(Point affineLocal) const;
  // a direction (not a position) in page coords, e.g. toPageDir(Point(0, 1)) is "down the lines"; affine,
  //  so for an uneven frame a move of ink is pageDelta(), not this
  Point toPageDir(Point localdir) const;
  Point toLocalDir(Point pagedir) const;
  // the page move that takes the point at `pageAnchor` by `localDelta` in line space, and back
  Point pageDelta(Point pageAnchor, Point localDelta) const;
  Point localDelta(Point pageAnchor, Point pageDelta) const;
  // the affine maps as transforms, for PathPointIter and friends (see the note above for uneven frames)
  Transform2D localTransform() const;
  Transform2D pageTransform() const;
  // the line warp, affine local <-> line space; y only, monotonic, identity for an even frame
  bool isUneven() const { return bool(lines); }
  Dim warpY(Dim affineY) const;
  Dim unwarpY(Dim lineY) const;
  Point warp(Point affineLocal) const { return lines ? Point(affineLocal.x, warpY(affineLocal.y)) : affineLocal; }
  Point unwarp(Point local) const { return lines ? Point(local.x, unwarpY(local.y)) : local; }
  Rect warpRect(const Rect& affineRect) const;
  // every point of an affine-local path into line space
  void warpPath(Path2D& affinePath) const;
  // bounding box, in local coordinates, of a page-space rect (exact for an unrotated frame)
  Rect localBBox(const Rect& pagerect) const;
  // bounding box, in page coordinates, of a local rect
  Rect pageBBox(const Rect& localrect) const;
  bool isRotated() const { return angle != 0; }
  // line height, with the blank-page fallback every ruled tool has always used; the nominal pitch of an
  //  uneven frame
  Dim yrulingOr(Dim fallback) const { return yRuling > 0 ? yRuling : fallback; }
  // the real height (page units) of band `line`, and of the band at page point p: yrulingOr() but for
  //  uneven lines the band's own spacing - what a size measured "in lines" (relative pen width) wants
  Dim bandHeight(int line, Dim fallback) const;
  Dim lineHeightAt(Point p, Dim fallback) const;
  // index of the line band containing p: band k is local y in [k*yr, (k+1)*yr)
  int line(Point p, Dim fallback) const;
  // local y of the top of band `line`
  Dim yForLine(int line, Dim fallback) const { return line*yrulingOr(fallback); }
  // the four page-space corners of band `line` spanning local x in [x0, x1]
  std::vector<Point> bandPolygon(int line, Dim x0, Dim x1, Dim fallback) const;
  // nearest grid point, in page coords; pitches <= 0 fall back to yr
  Point snapToGrid(Point p, Dim fallback) const;
  // Skip Lines: every second line from `line` is a line, so a "line" is a text line plus the blank one
  //  below it, starting with `line` as line 0
  RulingFrame everyOtherLine(int line, Dim fallback) const;
};

// The uneven patch's gap rule (frozen: the file stores the user's marks, and this turns them into lines,
//  so changing it moves every saved uneven patch's lines).  `marks` are the user's dots, one per line,
//  as local y, ascending.  Each spacing between neighbouring marks is either one line or a gap of several:
//  - a spacing is a *unit* if it is no more than LINE_GAP_UNIT_FACTOR times the smaller of its neighbouring
//    spacings (a spacing with no neighbours is a unit).  The smallest spacing is always a unit.
//  - any other spacing s is a gap candidate.  Its references are a, the nearest unit spacing before it, and
//    b, the nearest after it (one side missing: that side takes the other's).  It holds n lines' worth of
//    spacing: n is round(s/((a+b)/2)), clamped into [s/max(a,b), s/min(a,b)] when that range holds an
//    integer (so the fill's mean pitch lies between a and b), and at least 1.  n == 1 is no gap.
//  - a gap of n is filled with n spacings in arithmetic progression with mean s/n (so they sum to s: both
//    marks stay exactly where they are), spread as widely as staying between a and b allows - from a to b
//    exactly when s/n is their mean - so the spacing goes monotonically from the one before the gap to the
//    one after it.
//  Returns every line: the marks plus the filled-in ones.  Fewer than two marks: the marks.
constexpr Dim LINE_GAP_UNIT_FACTOR = 1.6;
std::vector<Dim> fillLineGaps(const std::vector<Dim>& marks);

// Rule line detection for "Detect lines".  `profile` is a horizontal projection of the background inside a
//  patch: darkness (0 white .. 1 black) averaged across each row, rows `rowStep` local units apart, row i
//  covering local y [i*rowStep, (i+1)*rowStep).  Returns the detected lines' local y (to feed the patch as marks), ascending, or nothing when
//  there is no clear periodic pattern of thin lines - detection is a proposal, never required.
//  `reportOut`, when given, gets a one-line account of what was found and why it was accepted or not.
std::vector<Dim> detectRuleLines(const std::vector<float>& profile, Dim rowStep, std::string* reportOut = NULL);

// Where Insert Lines (ruled insert space held to Down) takes the text from.  `localY` is the press in a frame
//  of single pitch `yr`; the result is the line (band) the moved text starts on, in that frame, and whether
//  that whole line moves (a block) or only its part right of the pen (a split).  The same with or without
//  Skip Lines:
//  - within INSERT_LINES_SNAP (1/8) of a line height of a rule line, above or below it: that rule's own
//    text - the WHOLE line above it, which is where handwriting sitting on the rule is - and everything
//    under it.  When the line above holds no ink (`lineHasInk(rule - 1)` false: a blank line, the gap above
//    a paragraph, the top of a region) it is the whole line below the rule instead, so a press on the rule
//    over text still moves that text and a drag up from it deletes the blank line, not the line above
//  - otherwise the line the pen is in, split at the pen
struct InsertLinesStart
{
  int line;
  bool wholeLine;
};
constexpr Dim INSERT_LINES_SNAP = 0.125;
InsertLinesStart insertLinesStart(Dim localY, Dim yr, const std::function<bool(int)>& lineHasInk);

// Soft rectangle snap for dragging corner `index` of a four-corner outline to `pos`.  Measured in the
//  region's frame, relative to the two neighbouring corners, never to absolute x/y: the edge from the
//  dragged corner to the neighbour it runs more nearly horizontal to is made exactly horizontal (the
//  corner takes that neighbour's local y) when within `tolerance`, and the vertical edge likewise (the
//  corner takes the other neighbour's local x).  Each axis snaps on its own, so a corner that is close on
//  one axis only still gets that one; when both land, the outline is a rectangle in the frame if the
//  other three corners already were.  `tolerance` is in page units: callers pass
//  REGION_CORNER_SNAP_SCREEN/scale so the pull is the same few pixels at any zoom.  Not four corners,
//  or a bad index: `pos` unchanged.
constexpr Dim REGION_CORNER_SNAP_SCREEN = 5;
Point snapCornerToRect(const RulingFrame& frame, const std::vector<Point>& corners, int index, Point pos, Dim tolerance);

// The line height a selection's relative width is measured in: the ruling of the region most of its
//  strokes' centres lie in (frameAt answers per centre, as Page::rulingAt does), the page's own when that
//  is the plurality.  A tie goes to whichever of the tied regions holds the earliest stroke.  Strokes
//  spanning regions are therefore resolved by where most of the ink is, never by an average - a mean of
//  two pitches would be a line height that exists nowhere.  `fallback` stands in for an unruled frame.
Dim selectionLineHeight(const std::vector<Point>& centres, const std::function<RulingFrame(Point)>& frameAt, Dim fallback);
// the frame itself, by the same vote (a default RulingFrame, unruled, for no centres); smart scale lays the
//  selection out in it
RulingFrame selectionFrame(const std::vector<Point>& centres, const std::function<RulingFrame(Point)>& frameAt);

// Music paper ("staff" ruling).  The y ruling is the height of one band, which holds one staff of
//  STAFF_LINES lines; the staff spacing is yRuling/STAFF_BAND_SPACES and the staff sits centred in its
//  band, so a band is one "line of writing" for every ruled tool.  Lines of band k, as local y offsets
//  from k*yRuling.  A music ruling has no x ruling and no dots.
constexpr int STAFF_LINES = 5;
constexpr Dim STAFF_BAND_SPACES = 9;  // 4 spaces of staff + 5 of gap, so ~11 staves on A4 at yRuling 72
inline Dim staffLineOffset(int lineInStaff, Dim yRuling)
{
  return (STAFF_BAND_SPACES - (STAFF_LINES - 1))/2*yRuling/STAFF_BAND_SPACES + lineInStaff*yRuling/STAFF_BAND_SPACES;
}

// Coordinate system patch ("axes"): a squared grid with an x and a y axis through `origin`, which is
//  then the (0, 0) of the plot.  A tick (and its number) every AXIS_TICK_CELLS grid cells, so grid size
//  21 puts the ticks 42 apart.  Math orientation: x grows right and y grows *up* the page (local -y).
constexpr int AXIS_TICK_CELLS = 2;

// a tick's number, placed in the region's local frame (font size `fontSize`, same units)
struct AxisLabel
{
  Point local;     // the text's anchor point at its baseline
  int value;
  bool alignEnd;   // text-anchor: end (y axis numbers, right-aligned against the axis) vs middle
};

struct RulingRegionParams
{
  std::vector<Point> corners;  // outline, in order around it; normally 4
  Point origin;                // a point every y ruling line is an integer number of pitches from
  Dim angle = 0;
  Dim xRuling = 0;
  Dim yRuling = 0;
  Dim dotRadius = 0;
  bool staff = false;          // music staves instead of lines (see staffLineOffset)
  bool opaque = true;          // paper-colored fill hides the page's ruling (or scan) behind it
  bool outline = false;        // a border in the rule color, a little heavier than a rule line
  bool axes = false;           // coordinate system: grid plus axes through origin (see AXIS_TICK_CELLS)
  // Uneven lines: the user's line marks (dots), true local y from `origin`, ascending, the first at 0 (the
  //  origin sits on the first mark, so an older build draws even lines at the median pitch from there).
  //  Empty: even lines.  One mark only phases even lines through it.  Two or more: the lines are
  //  fillLineGaps(lineMarks), held in `lineTable`, and yRuling is their median spacing.  Lined only.
  std::vector<Dim> lineMarks;
  std::shared_ptr<const UnevenLines> lineTable;
  // Uneven turned off (the panel's Uneven toggle, the kind menu): the marks kept with the patch but not
  //  used, so turning Uneven on again restores the same pattern.  Same convention as lineMarks (ascending,
  //  the first at 0) but measured from their own point `inactiveMarksOrigin` (page coordinates, on the
  //  first mark), not from `origin`: the even lines may be slid or rescaled meanwhile, which moves `origin`
  //  but must not move the pattern off the scan.  transform() maps both.  Never set together with
  //  lineMarks (sanitize drops these when lineMarks has any).  The patch rules as even while only these exist.
  std::vector<Dim> inactiveMarks;
  Point inactiveMarksOrigin;

  bool isValid() const { return corners.size() >= 3; }
  bool isUneven() const { return bool(lineTable); }
  // Turn uneven lines off (the marks move to inactiveMarks, the lines become even at the current median
  //  pitch from the first mark - what an older build draws) or on (inactiveMarks back to lineMarks, in
  //  the same place on the page).  Nothing to move: no change.
  void setUneven(bool on);
  // Set the marks, as true local y relative to the current origin, in any order: sorted, a mark closer
  //  than MIN_PITCH to the one before it dropped, the origin moved to the first, the table and yRuling
  //  derived; a patch with marks is lined (no x ruling, dots, staff or axes).  Empty: back to even lines
  //  at the current yRuling.
  void setLineMarks(std::vector<Dim> marks);
  // the derived state (lineTable, yRuling) from lineMarks as they are; sanitize() and transform() call it
  void updateLineTable();
  // all the region's rule lines in true local y (marks plus gap fill), empty when even
  const std::vector<Dim>& unevenLineYs() const;
  // Clamp what came from a file or a peer to something drawable: finite numbers, and a pitch no finer
  //  than MIN_PITCH (a pitch of 1e-9 would otherwise ask for billions of lines).  A non-finite outline
  //  is cleared, which makes the params invalid.
  void sanitize();
  static constexpr Dim MIN_PITCH = 2;
  RulingFrame frame(const void* region = NULL) const
  {
    RulingFrame f(origin, angle, xRuling, yRuling, dotRadius, region, staff);
    f.lines = lineTable;
    return f;
  }
  bool contains(Point p) const;
  // p itself when inside the outline, else the nearest point on it - what keeps a stroke begun in the
  //  region from leaving it
  Point clampInside(Point p) const;
  Rect bounds() const;
  // the outline as a closed path (the paper fill)
  Path2D outlinePath() const;
  // rule lines clipped to the outline, as a path to be stroked; empty when dotRadius > 0
  Path2D linesPath() const;
  // dots clipped to the outline, as a path to be filled; empty when dotRadius <= 0
  Path2D dotsPath() const;
  // apply a similarity transform (move/rotate/uniform scale) to outline and ruling alike
  void transform(const Transform2D& tf);
  // Change the pitches to newXRuling/newYRuling, scaling the ruling about `fixedPoint` (the red handle):
  //  the lines keep their phase there, so a line through it stays through it and the point stays the same
  //  fraction of a band from its neighbours.  The outline is untouched.  An axis whose old pitch is 0 has
  //  no phase to keep and stays as it is.  For a coordinate system the handle is the origin, so the axes
  //  stay put and only the grid and ticks scale.
  void setPitchesAbout(Point fixedPoint, Dim newXRuling, Dim newYRuling);
  // the axes, arrowheads and ticks of a coordinate system, clipped to the outline, as a path to be
  //  stroked; empty unless `axes`
  Path2D axesPath() const;
  // the tick numbers of a coordinate system (only those whose anchor falls inside the outline), and their
  //  font size; empty unless `axes`
  std::vector<AxisLabel> axisLabels() const;
  Dim axisLabelFontSize() const;
  // the grid cell of a coordinate system: its x pitch, else its y pitch
  Dim axisCell() const { return xRuling > 0 ? xRuling : yRuling; }
  // corner index (0-3) of the outline's bottom-right corner as seen in the ruling's frame - where the
  //  region's "..." button sits
  int bottomRightCorner() const;
  // the outline stretched, freely in x and y in the ruling's frame, by dragging a size handle from startPos
  //  to pos; the ruling is untouched.  The bottom-right handle (fromTopLeft false) holds the top-left
  //  corner of the outline's local box still, the top-left one holds the bottom-right corner; neither
  //  makes the box smaller than minSize in a direction.  `*this` is the outline at drag start.
  RulingRegionParams resizedByHandle(Point startPos, Point pos, bool fromTopLeft, Dim minSize) const;

  // an axis-aligned region over `r` with the given ruling, lines phased from r's top-left corner; new
  //  regions are outlined, so they can be told apart from the page
  static RulingRegionParams fromRect(const Rect& r, Dim xr, Dim yr, Dim dotr = 0, bool staff = false);
};

// serialization helpers for the __rr* attributes
std::string serializeRegionPoints(const std::vector<Point>& points);
void parseRegionPoints(const char* str, std::vector<Point>& points);
// __rrlines / the wire's `lines`: the line marks, space separated
std::string serializeRegionValues(const std::vector<Dim>& values);
void parseRegionValues(const char* str, std::vector<Dim>& values);

// Convert to Subpage (docs/agent/ruling-regions.md): a page of size innerW x innerH is put on a new page of
//  at least pageW x pageH with ruling xRuling/yRuling.  The new page grows to hold it with `margin` on every
//  side; it sits centred across, `margin` from the top, both edges moved out to the new page's own lines
//  (a top edge on a rule line, a left edge on a grid line) so the patch lines up with the paper around it.
//  Returns the new page's size and where the old page's top-left corner lands on it.
constexpr Dim SUBPAGE_MARGIN = 75;  // page units (150 per inch): 1/2 inch
struct SubpagePlacement
{
  Dim width;
  Dim height;
  Point offset;
};
SubpagePlacement subpagePlacement(Dim innerW, Dim innerH, Dim pageW, Dim pageH, Dim xRuling, Dim yRuling,
    Dim margin = SUBPAGE_MARGIN);
