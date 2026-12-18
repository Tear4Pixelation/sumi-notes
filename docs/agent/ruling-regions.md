# Ruling regions

Called **Paper Patch** everywhere the user sees it (tool, help, tooltips, docs); "ruling region" is the
code's name only, and `write-ruling-region`/`__rr*`/`<regionchanged>` are storage and wire format, so they
stay. An area of a page with its own ruling, overriding the page's inside it - for scanned or imported pages
whose printed lines are uneven or tilted. Made with the **Paper Patch** entry on the shape row (a drag,
like the box; single use), selected **only** through the "..." button drawn in its bottom-right corner while
the select tool is in hand. Geometry in `syncscribble/rulingregion.*` (no app dependencies, tested
standalone by `scribbletest/regiontest.cpp`), the element in `Element` (`isRulingRegion()`), the
selection in `RegionSelector` (`selection.cpp`), the UI in `ScribbleArea` and the region panel in
`MainWindow::buildRegionPanel()`.

- **Outline and ruling are separate.** `corners` is a free quad (drag a corner: reshapes the outline only,
  lines and ink stay); `origin`/`angle`/pitches are the ruling, whose lines are always parallel and evenly
  spaced - bending them to a skewed outline would give "line N" no single height (an uneven patch keeps them
  parallel but lets the spacing vary, see below). The red handle slides the lines (origin); Level resets the angle.
- **The region is a `<g class="write-ruling-region">` in `contentNode`**, parameters as `__rr*` attributes,
  children (paper fill + rule lines/dots) a regenerated cache like a shape's path. So undo (`StrokeAdded/
  Deleted/Transform`), sync (`<addstroke>`) and copying pages need nothing new, and an older Write draws it
  as a plain group. Parameter edits are `RegionChangedItem` (`<regionchanged>`); move/rotate/scale are
  ordinary transform items, because `Element::applyTransform()` has a region branch that maps the
  parameters (never a node transform, which would leave `__rr*` stale).
- **On its layer, over the images bigger than it.** A region gets the layer it was made on (`addStroke`
  stamps the current layer like any element, `__layer` is written like any element's). Across layers it
  follows layer order: over every lower layer, under every higher one. Within its own layer's run,
  `Page::regionInsertPos()` puts it just above the topmost image of the run that is **bigger than it**,
  or at the bottom of the run if there is none - above regions already there, below every other
  element. So a patch laid on a scan draws over the scan, and a sticker or photo smaller than the patch
  still sits on it; ink of the layer stays over the patch.
  - **"Bigger" = area** (`Page::imageUnderRegion()`): the image's bounding-box area against the area of
    the region's own outline (shoelace over its corners, so a tilted patch is not inflated by its bbox);
    a tie counts as smaller (image on top). Area, not "the image covers the patch": a patch laid over a
    scan but poking past its edge would otherwise go *under* the scan and vanish, and an area test does
    not depend on position, so moving an image or patch never restacks - only adding, removing,
    resizing or changing layer does. Only top-level `<image>` elements count (not an image in a group),
    as in `layerFirstElement`.
  - **Only regions move.** Ink and images keep the order the user gave them; the regions' place is
    derived. `Page::restackRegions(layer)` re-places a layer's regions by the rule (document order kept
    among regions that land at the same spot; a no-op when already in place), outside the undo system,
    and every path that can change the outcome calls it or `restackRegionsFor(s)` (images and regions
    only): `addStroke`/`removeStroke` (create, paste, insert, Edit Image's replace), `moveToLayer` (both
    layers), `Selection::commitTransform` and smart scale (a scale), the region panel and size handle
    (`setSelRegionParams`, `MODE_SHAPEHANDLE` release), the undo items (`StrokeAdded`/`Deleted`,
    `StrokeTransform`, `RegionChanged`; `StrokeLayerItem` via `moveToLayer`), which sync and persisted
    undo replay too, and page load. Since the order is a function of the state, every client and every
    undo/redo arrives at the same one.
  - **Recorded siblings skip regions.** An undo item's `next` for ink or an image is taken past the
    layer's regions (`skipLayerRegions()` in `removeStroke` and `moveToLayer`), because a restack may
    move them before the item replays; replay goes through `Page::restorePos()` (`reinsertPos()` in
    `syncundo.cpp` and `moveToLayer` with a `next`): a region goes back beside a same-layer region it was
    recorded before, else where the rule puts it; anything else goes before its sibling, past regions,
    and to the end of its own run if the sibling is now on another layer (it was the first element of
    the layer above, possibly a region that has since moved up inside its own run).
  `layerFirstElement` skips a layer's regions as it skips its images, so draw-under lands above the
  patch's paper. `regions()`/`regionAt()` scan the whole page, as regions are no longer contiguous;
  `regionAt()` ignores a hidden layer's region (not drawn, so it rules nothing). The "..." button and
  insert space obey the layer's lock and visibility (`Page::isRegionEditable()`).
  *Why:* regions used to be on no layer (`REGION_LAYER`, -2, `zIndexOf() == -1`), always first in the page.
  That put every patch below **every** image, so a patch drawn on an upper layer vanished behind a scan
  on a lower (typically locked) layer - the very case a patch exists for. Then (47bf513) a patch went to
  the bottom of its own layer, so on the scan's own layer it still drew under the scan; the size rule
  fixes that while keeping small images on top. Pinned by the layer block at the end of
  `ScribbleTest::rulingRegionTest()` (big image under, small image over, undo/redo, resize past the
  images). An older file's region has no `__layer`, so it lands on the default layer and is restacked
  by the rule on load.
- **Not ink.** `Page::isEditable()` returns false for a region - explicitly, since an unknown layer fails
  open - which keeps it out of every selection, eraser and insert space; `findStops` and the history panel's
  select lane needed their own skips. Deleting a selected region deletes only the region.
- **Moving it carries its ink.** The region selection holds the region plus every editable element whose
  bbox centre is inside the outline, re-decided at the start of each gesture (`refreshRegionSelection`),
  drawn as ordinary ink (`STROKEDRAW_NORMAL`). A tap, or a drop off the window or on another page, is not
  a move.
- **The size handles make more paper, not bigger lines** (`RegionSelector::resized()` ->
  `RulingRegionParams::resizedByHandle()`, tested in regiontest). There are two, past opposite corners: bottom-right
  (`resizeHandleIndex()`) stretches about the top-left corner, top-left (`resizeHandleTopLeftIndex()`, index
  `n+3`; `n+2` is the move grip) about the bottom-right one, so every edge can move. Each is a shape
  handle (a `RegionChangedItem` like a corner drag), not a scale handle: it stretches
  the outline about the opposite corner in the region's frame, freely in x and y, and leaves origin, angle,
  pitches and the ink alone - scaling ink under lines that did not scale would lift it off them. Line
  spacing is the panel's slider. `RulingRegionParams::transform()` still scales pitches, for transforms
  that move the ink with the region.
- **Every ruled tool asks `Page::rulingAt(point)`** (a `RulingFrame`: origin, angle, pitches), with the
  gesture's press point, never `yruling()`/`getLine(y)`. `ScribbleArea::gestureFrame` is fixed at the
  press, so a stroke that wanders out of a region keeps its lines; `gridFrame` is the same without the
  blank-page phase, for snapping. `Selection::ruling` carries it into ruled select, ruled erase, insert
  space and reflow, which work in the frame's local coordinates (`RuledRange` is local; for the page's own
  ruling local is the page shifted by `yRuleOffset`, so behaviour there is unchanged - the `testN` fixtures
  confirm it). Ink belongs to the ruling it sits on: a ruled gesture in a region acts on that region's ink
  only, and one on the page leaves regions' ink alone.
- **Tilted frames needed two things beyond the mapping**, both found by the test, not by reading:
  rotating an element's page bbox into the frame inflates it (a stroke along a tilted line gets a box three
  lines tall and fails `containedRuled`'s early reject), so `localElementBBox()` measures a path's own
  points in the frame; and `StrokeBuilder::calcCom()`'s heuristic leans on page "up" (first point, bbox
  top), which put a stroke along a tilted line half a line high - strokes committed in a tilted region get
  their com measured in the frame. `groupStrokes()` skips com alignment on tilted lines for the same reason.
- **Found by review, each a one-line fix that is easy to undo by accident:** `localElementBBox()` adds a
  *deferred* pending transform (`Element::pendingDeferred()`), or tilted reflow subtracts the drag offset
  twice; `Page::loadSVG()` moves regions to the front (a file may have ink ahead of one, and `regions()`
  stops at the first non-region); a region's node transform from an older build is folded into its
  parameters on load; `invalidateStroke()` drops the whole selection when a peer edits the selected region
  (its selection also holds ink, so it never empties); a mirror keeps local y along the image of y; the
  bookmark list's ruled selector opts out of the same-ruling rule (`sameRulingOnly`); ruled move steps in
  the *selection's* ruling, not the press point's; `findStops` keeps the page's old line count.
- The "..." button is a screen-unit chip (`drawRegionButtons`), shown only in select mode (or while a region
  is selected), so `ScribbleApp::setMode` repaints when select-ness changes.
- **The region panel floats beside the selected region**, not in the toolbar: a column of separate rounded
  panels (kind dropdown - Lined/Squared/Dotted in an arrow popup -, a spacing slider, Background, Level,
  Delete). `RegionPanel::calcOffset()` picks the side at *layout* time - right, left, below, above, else over
  the region at the right edge - because only then is the panel's own size known; `syncRegionRow()` (from
  every `refreshUI`, which pan and zoom also reach) hands it the region's and view's window rects and marks
  it `BOUNDS_DIRTY`. The kind is derived, not stored: music if `staff` (its `yRuling` is a staff band, see paper.md), dots if `dotRadius > 0`, squared if `xRuling > 0`.
  Squared and dotted keep `xRuling == yRuling`, so the one slider sets both. The slider is logarithmic
  (10-120) and **previews** a drag through `previewSelRegionParams()` (no undo item), then on the handle's
  `SDL_FINGERUP` puts the old parameters back and commits the result with `setSelRegionParams()` - the
  `RegionChangedItem` records whatever is on the region when it is made, so skipping the restore would
  make undo a no-op. Both call `doRefresh()`: panel clicks are not canvas input, which is what normally
  repaints, so without it edits only showed after the next pointer event. The kind pick and the slider's
  step / release live in `MainWindow::setSelRegionKind`, `slideSelRegionSpacing` and `endSelRegionSlide`,
  shared with the Qt host's panel (`RegionPanel.qml`, qt-spike.md), so change them there, not in the
  ugui widgets' callbacks.
- **A stroke begun in a region stays in it** (`RulingRegionParams::clampInside()` in `doMoveEvent`'s
  `MODE_STROKE`): each point outside is moved to the nearest point on the outline, so the pen slides along
  the edge like a ruler. Without it, a stroke running past the edge belonged to the region (by its centre)
  but lay partly outside its outline, where neither the region's ruled tools nor the page's could reach
  it. Strokes begun on the page may still cross into a region. Existing out-of-bounds ink is untouched.
- **Outline** is on for new regions (`fromRect()` sets it); a file or peer that does not say so still
  loads as off, so older regions keep their look. (`RulingRegionParams::outline`, `__rroutline`, written
  only when on) is a third child,
  `rr-outline`: the outline path stroked in the rule color at 2 px non-scaling, twice a rule line. It is
  on the `<regionchanged>` wire as `outline`.
- **Ruled insert space and ruled select pressed just outside a region still act on it** - within half
  the region's line height of its outline (`REGION_PRESS_SLOP`, `Page::regionNear`, the `nearLines`
  argument of `gestureFrame`). The press keeps its real position, so above the top edge it is on line -1:
  "that line and everything after" then includes the top line, and the drag is measured in the same
  frame, so nothing jumps. This needed `RuledRange::nlines()` clamped: "to the end" is `MAX_LINE_NUM`
  (INT_MAX) lines, a range starting at line -1 is one more than an int holds, and the overflow made
  every range starting above line 0 select nothing. Not covered by an automated test.
- **The red origin handle can be relocated** (`RegionSelector::originHandlePos()`, `moveGripPos()`): a small
  hollow grip tied to it by a stem (up-right, screen units) drags the handle anywhere inside the outline, so
  it can sit on something visible in the scan and the offset be dragged from there. Relocating is shape
  handle index `n+2` (`moveGripIndex()`); it changes no parameter and makes no undo item (the move case
  clears `regionHandleStart`, which is what release uses to decide to add a `RegionChangedItem` - do not
  drop that). Dragging the handle itself still slides the origin, and the handle rides along with
  the pointer *exactly* (no snapping): the drag pins a default handle at its spot (`setHandlePos`) on every
  move, since an unpinned default is re-derived on the first line and looked like it snapped to the ruling.
  Nothing in the docs asked for that snap; coordinate systems excepted (handle = origin).
  **The dot stops at the outline and the lines stop with it** (user decision, Dec 2026): the origin moves
  by how far the *clamped* dot moved (`clampInside(startHandle + pointer delta) - startHandle`), never by
  the raw pointer delta. In a corner nothing moves past either edge (top-right: no movement up or right),
  on an edge only the slide along it counts. Before, the lines followed the raw pointer while the dot sat
  clipped on the outline, so the dot stopped marking where the lines were. The one-line trap is adding
  `pos - regionHandleStartPos` back onto the origin. Pinned by the in-app `rulingRegionTest` (tilted patch:
  into the corner and past it, out of the corner, along the top edge and up); those checks fail on the old
  code. **Transient by decision**: the position lives in the selector (page coordinates, mapped by
  `transform()` when the region moves, clamped inside the outline by `clampInside` at use), so deselecting
  resets it to the left edge. Storing it would need an attribute plus a `<regionchanged>` field for no
  persistent meaning. The standalone regiontest does not cover it (selector needs the app); checked with
  agent-display. The grip is black-on-white/bgStroke like the rotate grip, no new colors.

- **Spacing changes scale about the red handle** (`RulingRegionParams::setPitchesAbout()`, the slider and
  the kind menu's pitch conversions): the origin is moved so the handle keeps its local position *in
  pitches*, i.e. the lines keep their phase at the handle - a line through it stays through it, a handle
  mid-band stays mid-band. Before, origin stayed put, so the lines scaled about the region's top edge and
  slid off whatever the handle had been lined up with. Two traps: the slider computes every step from
  `regionSlideStart`, never from the previous step (the integer-rounded pitches would creep the phase), and
  `ScribbleArea::pinSelRegionHandle()` pins a *default* handle at its current spot before the first step -
  the default sits on "the first line", which a finer pitch replaces with a new first line above, so
  unpinned it would hop. Exactness limits: an axis whose old pitch is 0 (lined -> squared) has no phase,
  so x stays as it is; the outline does not scale (the size handle still only makes more paper, above).
  Mutation-checked in `regiontest.cpp`.
- **Coordinate System** (`RulingRegionParams::axes`, `__rraxes`, `axes` on `<regionchanged>` and in undo
  persistence): a squared grid plus x and y axes through `origin`, which is the plot's (0, 0). Made from the
  "+" menu's Coordinate System entry (same drag tool as Patch, `ScribbleMode::drawAxes`; origin starts at
  the box's centre) or the kind dropdown (origin moved to the centre on switching to it). Cell = the grid
  pitch (the slider); ticks and numbers every `AXIS_TICK_CELLS` = 2 cells, so grid 21 ticks every 42. Math
  orientation: y grows *up* the page (local -y), negative numbers use U+2212. The red handle *is* the origin
  (`defaultOriginHandlePos` returns it, clamped inside), so dragging it moves the axes; the relocation grip
  is hidden and `handleMoved` ignored for axes - a handle that was not the origin would plot nothing. Drawn
  as two more children: `rr-axes` (path: axes, open arrowheads, ticks; 3 px non-scaling, 3x a grid line) and `rr-labels`
  (a `<g>` of `<text>`, upright in the frame so they tilt with the patch, `satoshi` like page tags), both
  in the page's rule color made opaque - the theme's rule color, never a literal, and opaque so the axes
  read above the translucent grid. Numbers whose anchor falls outside the outline, and ticks within an
  arrowhead's length of the tip, are dropped. `sanitize()` keeps it squared and dotless and a staff never
  has axes. Geometry (tick step, y up, clipping, sanitize) tested in `regiontest.cpp`, mutation-checked.

- **Corner drag snaps softly back to a rectangle** (`snapCornerToRect()`, `REGION_CORNER_SNAP_SCREEN` = 5
  screen units / `mScale`, so a few pixels at any zoom). Relative to the *neighbouring corners*, measured in
  the region's frame (so tilted patches work), never absolute x/y: the neighbour whose edge runs more nearly
  along x gives the dragged corner its local y, the other gives its local x, each axis only when within
  tolerance. Two such snaps make a rectangle if the other three corners were one. Only four-corner outlines.
  Tested in `regiontest.cpp` (mutation-checked: stubbing the function fails 7 checks).
- **Handles are tested before pan-from-edge** (`doPressEvent`: `selectionHit` now runs before the
  `panFromEdge` switch, and a handle hit skips it). The size handle sits past the bottom-right corner, so
  for a patch spanning the page it is off the page and, with `panFromEdge` on (default on phones/tablets;
  2 = any press off the page) the press became `MODE_PAN`, and the pan's tap then cleared the selection.
  All handles (shape, scale, rotate, crop) are hit-tested in page coordinates with no page-bounds check, so
  they work off-page once the edge pan is out of the way. Not covered by an automated test (needs the app).

## Uneven Paper Patch

A lined patch whose lines are not evenly spaced, to match the printed lines of a scan or photo (perspective,
a page bent in the scanner, a worksheet), so every ruled tool lines up with the scan: reflow, insert space,
smart scale, centre on line, ruled select/erase, relative widths. The user puts one dot ("mark") per printed
line along the patch's left edge; big gaps between marks are filled with lines.

- **Storage**: `__rrlines="0 20 40 190 220 250"` on the region element - the user's marks, true local y in
  the region's frame, measured from `__rrorigin`, which always sits on the first mark (`setLineMarks()`
  rebases it). The lines are *derived* from the marks on load (`fillLineGaps`), never stored, so the gap rule
  below is part of the format and **frozen**. Written only when there are marks, so an even patch is
  byte-identical to before. Wire: `lines` on `<regionchanged>` and in undo persistence. `RulingRegionParams::
  lineMarks` is the data, `lineTable` (shared `UnevenLines`) the derived lines; `sanitize()` (every load, wire
  and undo-persist path) re-derives them and forces the patch lined (no x ruling, dots, staff or axes).
- **Older builds**: `__rryruling` is the lines' **median** spacing and the origin the first mark, so an
  older Sumi or Write draws even lines at the typical pitch from the first printed line - close, never
  absurd. It keeps `__rrlines` on the node untouched (unknown attribute) unless it rewrites the region; a
  peer too old to send `lines` in `<regionchanged>` clears the marks (its region has none), which is the
  honest outcome.
- **Gap rule** (`fillLineGaps`, `rulingregion.h` has the exact statement): a spacing is a *unit* when it is at
  most `LINE_GAP_UNIT_FACTOR` (1.6) times the smaller neighbouring spacing (the smallest spacing always is
  one). Any other spacing s gets references a / b = the nearest unit spacing before / after it (one missing:
  the other). It holds n = round(s / ((a+b)/2)) lines' worth, clamped into [s/max(a,b), s/min(a,b)] when that
  range holds an integer, at least 1; n = 1 is no gap. A gap of n is filled with n spacings in arithmetic
  progression with mean s/n, spread as widely as staying within [a, b] allows (exactly a ... b when s/n is
  their mean). So both marks stay exactly put, the line count is an integer, and the spacing goes
  monotonically from the spacing before the gap to the one after it. Example (regiontest): marks 0, 10, 20 |
  170, 190, 210 -> 150 between pitch 10 and 20 -> 10 spacings 10, 11.1, ... 20. A jump in spacing without
  a long spacing (0, 10, 20, 40, 60) fills nothing. Beyond the first/last mark the end spacing goes on, both
  in what is drawn and in what the tools see.
- **Line space, the one idea behind every consumer**: an uneven `RulingFrame` (`lines` set) warps local y
  monotonically, linearly within each band, so line k is at k*yRuling exactly as on an even frame.
  `toLocal()`/`toPage()` include the warp, so the ruled tools' local arithmetic (line numbers, ranges, stops,
  reflow layout, smart scale layout, Insert Lines' snap) is unchanged. What crosses the warp needed care,
  each found by grepping `localTransform|pageTransform|toPageDir|toLocalDir|yRuling` (all listed here so the
  next change knows): `localTransform()`/`pageTransform()` are the affine part only - path points from
  `PathPointIter` are `warp()`ed (`betweenStops`, `containedRuled`, `overlapRuled`, reflow's `overflows`),
  flattened outlines `warpPath()`ed (`findStops`, smart scale's ink), path bboxes `warpRect()`ed
  (`localElementBBox`), the ruled selection's staircase `unwarp()`ed before drawing; a *move* by a local
  delta depends on where it starts, so it is `pageDelta(anchor, delta)` / `localDelta()` from the element's
  com (`Selection::insertSpace`, reflow's final offsets and `pendingLocalOffset`, smart scale's "later
  content follows", ruled move - which moves the selection rigidly by the step at the press point); Skip
  Lines is `everyOtherLine()` (the table's lines of the pressed line's parity); smart scale places each word
  with a similarity scaled by the ratio of the target and source bands' real heights; centre on line
  (`centerLineY` in scribblearea.cpp) and relative widths (`lineHeightAt()`, also the stroke grouping
  distances) use the band's own height in page units, not the nominal pitch. Even frames: every warp is the
  identity and every one of these returns exactly what it did before (`testN` fixtures unchanged).
- **Mark Lines** (Qt panel, `RegionPanel.qml` + `RegionLineMarks.qml`): a toggle (`format_line_spacing`) shows
  a strip on the patch's left edge, tilted with it, half outside the outline. Tap the strip: a mark there;
  drag a mark: it moves (each step previewed from the drag's start, one undo step on release, like the
  spacing slider); tap a mark: removed (one step). Filled lines show as ticks, marks as dots, and the core
  draws the lines live. Positions travel as fractions down the edge (`MainWindow::selRegionMarks`,
  `previewSelRegionMarks`/`endSelRegionMarks`/`setSelRegionMarks`; host `regionLineMarks` etc.), which marks
  never move - only the origin rebases. A row under the slider while marking: **Detect lines** (`auto_fix`),
  **Clear** (back to even lines at the median pitch), and a one-line hint. The kind menu picking anything but
  Lined turns Uneven off (marks kept, below); the spacing slider scales the marks about the red handle (`setPitchesAbout`). One
  mark only phases even lines through it. The ugui panel has no marks UI.
- **Uneven on/off keeps the pattern** (user report: turning the toggle off left an uneven patch without its
  controls - the toggle was only the strip's visibility). The `format_line_spacing` toggle is now the
  patch's state: on whenever it has marks (selecting an uneven patch shows the strip and Detect/Clear), or
  after a tap before the first mark. **Off** (`setSelRegionUneven(false)` -> `RulingRegionParams::
  setUneven`): the marks move to `inactiveMarks`, `lineMarks` is emptied, the patch is even at the current
  median pitch from the first mark (exactly the fallback an older build draws), and every tool and the
  panel's slider see an even patch, because every consumer reads `frame().lines`. **On**: the kept marks come
  back *where they were on the page*. One undo step each (`RegionChangedItem`, none when there is nothing to
  move). The kind menu's non-Lined kinds also keep the marks this way instead of dropping them; **Clear**
  still discards them.
  - Format: `__rrlinesoff="0 40 80 380"` (same convention as `__rrlines`) plus `__rrlinesoffat="x,y"`, the
    page point of their first mark. Their own point, not `__rrorigin`: while off, the slider
    (`setPitchesAbout`) and the red handle move the origin, and marks measured from it would come back
    shifted off the scan. `transform()` maps the point and scales the marks, so moving/rotating/scaling the
    patch (and Convert to Subpage's shift) carries them; the slider, Level and corner drags do not touch
    them. `sanitize()` cleans them like marks and drops them whenever `lineMarks` is set - only one set
    exists at a time. Written only when there are any. Wire and undo persistence: `linesoff` /
    `linesoffat`. Older builds: no `__rrlines`, so they draw (and rule) an even patch - which is what it
    is; they keep the unknown attributes unless they rewrite the region, and an older peer's
    `<regionchanged>` drops them, as it drops `lines`. The gap rule is untouched (marks are only moved).
  - Host: `SumiHost::setRegionUneven`, `RegionState::keptMarks` (`canvas.regionKeptMarks`, the toggle's
    tooltip). `RegionPanel.qml`: `marking = uneven || markingRequested`. The guard and the edit live in
    `ScribbleArea::setSelRegionUneven` (MainWindow only forwards), so the in-app test reaches them without
    the window's active area.
  - Tested: `ScribbleTest::unevenToolsTest()` (toggle: one step each, none when nothing moves, undo/redo,
    the slid origin, a move while off, kind change, sync wire, file attributes and reload, persisted undo)
    and, on the same patch uneven **and** turned off, every ruled tool by gesture or its API: line numbers
    and band heights, marker and tape centre on line, ruled select, the ruled eraser's `inkBelongsToLines`,
    insert space, Insert Lines on a rule, reflow by ruled insert space (wrapped words on their new rule),
    ruled move, Resize Handwriting (letters stay within a band, one step), Convert to Subpage (marks or kept
    marks shifted with the page). All passed with no tool code changed: every consumer reads `frame().lines`,
    so off is exactly even. Standalone in `regiontest.cpp`. Mutation-checked: restoring the marks from the
    current origin fails 2 standalone checks; not writing `__rrlinesoff` plus not parsing `linesoff` fails 5
    in-app. The kind-menu check runs only when the test's area is the app's active one (it is not in
    `--test`, so it is skipped there). Checked in SumiQt (agent display): selecting an uneven patch shows the
    strip, off gives even lines at 52 and the plain panel, on brings the same dots back, undo is one step.
- **Detect lines** (`detectRuleLines`, `regionBackgroundProfile` in screenshot.cpp): renders what is behind the
  patch - the rule layer's scan/PDF image and `<image>` elements among the ink (`SHOT_IMAGES`), never ink or
  patches - at 2 px per unit, and projects it along the patch's own (affine) rows inside the outline. Then:
  thin dark rows = darker than the paper both just above *and* just below (larger of two side medians; a
  centred median let the top edge of a row of handwriting pass as a thin line); peaks no wider than 4
  units; start pitch = median neighbour spacing; follow lines up and down from the strongest, the expected
  pitch tracking the last spacing (so perspective is followed), choosing the strongest candidate
  discounted by distance, up to 2 missing lines in a row (they become gaps the gap rule fills). Accepted
  only with >= 4 lines, coverage >= 0.6, >= 50% of all thin-row strength on the chain, and a median
  spacing change <= 12% per line; otherwise nothing changes and a status says "No lines found behind the
  patch" - detection is a proposal, never required. Measured on copies of the user's library (harness:
  profile of a page rectangle -> `detectRuleLines`): lined Noteful page with handwriting 30/30 lines,
  spacing spread 52.01-52.15; the same page perspective-warped (spacing 40 -> 61) 26 of 28 true lines, all
  within 0.05 units, the two missed at the rectangle's bottom edge; vertically warped copy 29/30 within 0.1,
  one taken 5.6 off by handwriting; squared vocabulary and maths pages 36 and 31 lines (spread < 0.3); a
  worksheet's answer column 13 lines plus one 2-line gap; printed text pages and a worksheet table
  rejected. It does not detect the lines' **angle**: Level/rotate the patch onto the lines first (a tilt
  of a degree over a wide patch smears thin lines out of the profile).
- Tests: `runRegionTests()` (`runUnevenTests` in regiontest.cpp: the user's example, a jump, warp round
  trip and band numbers, `pageDelta`, drawn lines, Skip Lines, transform, sanitize of a hand-made file,
  attribute round trip, detection on a synthetic uneven scan with handwriting, blank and two-line
  rejections) and `ScribbleTest::unevenRegionTest()` (tilted patch with a gap: one undo step, undo/redo,
  `rulingAt`, centre on line in a 20 and a 30 band - with offset 0 and with a +1 offset, which only band-height
  arithmetic gets right (offset 0 lands mid-band through the warp either way) -, ruled select of one uneven
  line, insert space by 20 not the nominal 26, the saved fallback attributes, save/reload). Mutation-checked:
  standalone, no gap fill fails 5 checks, an identity warp 4, `pageDelta` as a plain direction 1, detection
  off 1 (the two-sided background median is *not* pinned: a centred median still passes the synthetic
  scan); in-app, with the consumer changes reversed, insert space and the offset checks fail.
- Known gaps: ruled move (drag a ruled selection) moves rigidly by the press point's step; ink moved
  between bands of different height keeps its size (only smart scale rescales); a word moved by insert space
  keeps its position as a fraction of the band only for its com; the marks UI is Qt-only.

## Convert to Subpage

Overflow menu > **Convert to Subpage...** (`actionConvert_Subpage` -> `ScribbleApp::convertToSubpage()` ->
`ScribbleDoc::convertToSubpage(pagenum, props)`) puts the current page, as it looks, onto a bigger new page of
another ruling, so there is room around it for notes.

- **The ruling is chosen with the Add Page chooser itself**, not a copy: `AddPageMenu::chooseLayout(title,
  onChosen)` hosts the same `LayoutChooser` (recent row with "Same as previous" = the current page's ruling,
  "+" for the full grid, Margin line, right-click to edit a layout) in a `createPopupDialog` with Cancel. The
  popup and the dialog differ only in their `pick`/`close` callbacks (`addpagemenu.cpp`). A dialog keeps the
  size of its first layout, so "More" calls `onViewChanged`, which sets the window bounds to 0 x 0 to make it
  fit the grid (the RulingDialog trick); without it the grid is clipped to the recent row's size. A pick goes
  into `recentPageLayouts` like an Add Page pick.
- **The old page becomes a Paper Patch** over its own outline (`fromRect(orig->rect())`) with its ruling
  phased as on the page (`origin` = `pageFrame().origin`, i.e. including the blank-page `yRuleOffset`),
  outline on. **A page with an image background** (`hasImageBackground()`: PDF, scan, Noteful) has no ruling a
  patch could draw, so each `<image>` of its rule layer comes across as an ordinary image element instead; it
  keeps `write-pdf-background`, so it keeps its import resolution on save (`NO_RESAMPLE_CLASS`). It becomes
  selectable/erasable ink-layer content, which is the point - it is a picture on the page now.
- **Placement** is `subpagePlacement()` (`rulingregion.cpp`, tested standalone in `regiontest.cpp`,
  mutation-checked): the new page is at least the chosen layout's size and grows to hold the old page with
  `SUBPAGE_MARGIN` (75 units, 1/2 inch) on every side; the old page is centred across and `margin` from the
  top, both edges moved out to the new page's own lines (top on a rule line, left on a grid line) so the patch
  lines up with the paper around it; snapping can eat into the far margins, so the page grows again after.
- **Layers and order**: the patch (or image) goes on the **bottom layer** (`layers.byIndex(0)`), added first;
  then every element of the old page is cloned in document order onto *its own* layer (`addStroke(clone,
  NULL, layer)`), shifted by the placement (`applyTransform` + `commitTransform`, as
  `Selection::stealthTransform`; a region's branch maps its parameters). So ink on the bottom layer stays over
  the patch, higher layers stay higher, and patches already on the page restack over the new one by the usual
  rule. The outline entry is copied; page tags and bookmarks are elements and come along.
- **One undo step, sync for free**: the new page is built completely while no action is open (with
  `page->document` set so `addStroke` can read the layer table; nothing is recorded since `undoable()` is
  false), then swapped in by `deletePage` + `insertPage` in one action. Undo restores the original `Page`
  object. Building the page *after* inserting it would be wrong for sync: `<addpage>` serializes its page's
  content when it is sent, so stroke items on top would arrive twice. Trap: `setOutlineEntry()` is called
  before `page->document` is set, since with a document `ensureLoaded()` runs the memory check for a page that
  is not in it.
- The patch's colors are the new page's paper and rule colors (`onAddStroke` rebuilds a region with its
  page's colors, as on undo and sync) - the theme's, same as the old page's in practice.
- Tested by `ScribbleTest::subpageTest()` (lined page: size, patch rect/ruling/phase/layer, ink offset and
  layer, ink ruled by the patch, outline kept, undo/redo; PDF page: image not patch, class kept, positions,
  undo). Mutation-checked: dropping the shift fails 5 checks. Checked in agent-display for a lined page with
  strokes onto Medium squared, and a PDF-style page onto the default lined layout, with undo.
- Known gaps: the old page's **margin line** is not reproduced (a region has no margin); a custom ruling
  that is not an image (pdf2write's vector rulings, an inherited custom rule layer) falls back to the page's
  standard ruling numbers; the old page's own paper color, if it differed from the theme, is not kept.

Known gaps: page-level ruled insert space does not move regions below it (vertical/horizontal insert space
do); content pushed past a region's edge by ruled insert space leaves it; a corner drag can make a
self-intersecting outline; the hover cursor for a relative-width marker uses the page's line height; regions
on PDF/scan pages take the default new-page rule color (see Patch line color on image pages); line
detection proposes marks but not the angle (Uneven Paper Patch below). Tested by `ScribbleTest::rulingRegionTest()`
(mutation-tested, see the file) and `runRegionTests()`.

- **Paper Patch is single use and returns to the pen.** After the drag the tool does not stay on the Shapes
  tool (whose last shape - e.g. the box - used to be left active, so the next stroke drew a rectangle):
  `MODE_DRAWSHAPE` release calls `app->setMode(MODE_STROKE)` together with clearing `drawRegion`/`drawAxes`.
  Only done for a kept region; a discarded sliver leaves the tool armed.

## Patch line color on image pages

PDF import creates its pages with a placeholder rule color (`Color::BLUE`), and `setTheme()` skips
image-background pages (`isCustomRuling`), so a patch built from `props.ruleColor` there came out an odd
opaque blue instead of the line color a new page has. Fix: patch colors go through `Page::regionRuleColor()`
- the page's own `props.ruleColor`, except on a custom-ruling page where it is `Document::themeRuleColor`,
cfg's `ruleColor` (the default ruling color of a new page; the theme writes it too). `ScribbleDoc::syncPageRuleColor()` keeps that
field current (called from `loadConfig()`, so it is set at open before any lazily loaded page builds a
region, and from `setTheme()` after it writes `ruleColor`), and `setTheme()` calls `refreshRegions()` on image pages. Every `rebuildRegion` / `createRulingRegion`
call site uses it. Night mode is untouched: it is a render-time `ColorMap` over whatever color the region has.
