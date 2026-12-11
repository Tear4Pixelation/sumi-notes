# Marker: centre on line

`ScribblePen::CENTER_ON_LINE` (a pen flag, so saved with the pen) turns a stroke into a straight
horizontal line along the vertical centre of the ruled line the press lands in
(`getYforLine(getLine(y)) + yruling(true)/2`, fixed for the gesture in `ScribbleArea::centerLineLocalY`);
the stroke is one segment from the press to the pen at fixed pressure (the end point is replaced on every
move), so x follows the pen and no filters are installed. This used to be the `LINE_DRAWING` rubber band;
since Draw Lines became the Line shape (below) it is centre on line's own branch. The toggle is a
toolbutton on the pen options row itself, after the widths (`PenToolbar::centerLineToggle`, the ruled
eraser's `ic_menu_toggle_ruled` icon), shown only while the marker is the active tool - visibility is set
in `setPen()` *before* its early return, since switching tools with an identical pen still changes it.

**Offset (long press the toggle).** Writing often sits low in its line, so long press (or right click) the
toggle opens a popup with a slider and a percent box, -100%..+100%: -1 glues the stroke's bottom edge to the
bottom ruling, +1 its top edge to the top ruling, 0 is the centre (the default, and what every older pen
reads as), between is linear. The y is `CenterOffset::centerY(top, lineHeight, width, offset)`
(`centeroffset.h`, no dependencies) with the *resolved* width, so a relative marker is placed by its real
size; a stroke as thick as the line has no room to move, so the offset does nothing there (the control stays
enabled). Applied at both press sites that fix `centerLineLocalY` (marker and Tape - Tape has its own pen,
so its own offset).

Storage is the trap to keep: the offset is a signed byte of hundredths in **bits 16-23 of
`ScribblePen::flags`** (`setCenterOffset()`/`centerOffset()`), not a float member. `flags` is already saved
as a decimal integer, so the offset round trips exactly with no change to the config format or to
`operator==`, and an old config reads 0. Do not treat those bits as flags (`WIDTH_MASK`-style masks are all
below 0x10000). If pen storage grows real float fields, this can move there; the quantisation to 1% is
then the only thing lost. `PenToolbar::setCenterOffset()` (slider/box -> pen) and `showCenterOffset()`
(pen -> controls, called from `setPen()`, never calls `onChanged`) are the two directions; the slider
snaps to whole percents while dragging and is not rewritten by its own change.

Two UI traps: the long press handler must set `gui->pressedWidget = NULL` after opening the popup, or the
release that ends the press also toggles the button (and, with a right click, the popup never shows); and the
popup's slider is a plain `createSlider()` (the standard slider, see Spin boxes below; no per-use
styling). In agent-display a right click is the long press
(a held left press sends no `LONG_PRESS` there).

Tests: the math and the storage (every hundredth round trips, old flags read 0, one-line marker ignores the
offset) are `scribbletest/markeroffsettest.cpp`, standalone-buildable (command in its header) and part of
`runAll()`; flipping the interpolation's sign or dropping the `max(.., 0)` room clamp each fail it. The
popup and the stroke placement are checked by hand only.

# Draw Lines: the pen draws Line shapes

The pen's **Draw Lines** option (`ScribblePen::LINE_DRAWING`, pen overflow menu / compact pen popup) makes
the pen behave exactly like the Shapes **Line** tool, in the pen's own color, width and dash: a live line
from pen-down to the pen, the Line tool's 45 degree snap (`snapShapeAngleAt()`, by distance, see
[shapes.md](shapes.md#45-degree-angle-snap)), and on release an
editable `SHAPE_LINE` element, one undo step. It is **not** left selected / in edit mode (`shapeEditAfterDraw`
is the Shapes tool's own Line only: the release skips `editShapeAfterDraw()` when `drawLinesGesture`); select it
later to edit. A `DRAW_UNDER` pen (the highlighter) inserts the line via `layerFirstElement()` like its ink does.

- **One code path.** `doPressEvent()` turns a `MODE_STROKE` press with a Draw Lines pen into
  `MODE_DRAWSHAPE` right after `getScribbleMode()` and sets `drawLinesGesture`, which makes the shape branch
  use `SHAPE_LINE` instead of `ScribbleMode::shapeId` and skip the Paper Patch tool. Move, release and
  cancel are the shape tool's. `createShapeElement()` already took its style from `currPen()`, which is the
  pen while the pen tool is active. Done before the selection is looked at, so with `shapeDrawThrough` (on
  by default) a press draws through a selection instead of only deselecting it.
- **No arrowheads.** The shape row's head toggles are armed in `ScribbleMode::shapeFlags`, which the pen
  does not show, so they are cleared for Draw Lines.
- **Centre on line and Tape win**: a pen with either flag keeps its own gesture.
- Hold-to-snap never sees a Draw Lines pen (the press is no `MODE_STROKE`), nor does the lift scratch-out.

History: Draw Lines was first a rubber band of ink (one segment, filters off, fixed pressure), then
briefly (Oct 2026, `linestraighten.cpp`) freehand ink straightened on pen-up when nearly straight. Both
left **ink**: the rebuilt stroke went through a `StrokeBuilder` as a pen path, never an `Element` with
`ShapeParams`, and hold-to-snap (which does make shapes) was switched off for Draw Lines pens - so neither
was editable with handles. Both are gone, not kept as options.

Tested by `ScribbleTest::drawLinesTest()`: live line shape during the drag, a nearly horizontal line
snapped flat, a 30 degree one not, pen color/width, no armed arrowheads, not left selected, highlighter line under the ink,
one undo step. With the switch to the shape gesture disabled (ink again) 5 checks fail; the rest only run
once a shape exists.

# Marker over scanned images

The marker is `DRAW_UNDER`: it goes under the ink on its layer. A scan or photo inserted as an
**image element** is opaque and sits first in the layer's run, so "under everything" put the stroke
*behind the picture* and the highlight vanished. `Page::layerFirstElement()` therefore skips images
on the layer: the stroke goes above the last image and below the ink. Pages whose scan/PDF is the
page background (`ruleNode`) were never affected - that is drawn below all elements.

Tested by `ScribbleTest::layerTest()` (marker between scan and ink; the old code returned the image).

# Marker multiplies (text stays dark)

Z-order alone was not enough: over a PDF page (the `ruleNode` image) or a scan (an image element) the
marker is necessarily *above* the text, and drawn source-over it tinted black text the marker's color
(measured: black came out (210, 51, 184) under the default magenta). A real highlighter is
transparent ink - the paper takes the color, the print stays black - which is **multiply**. Now
measured (0, 0, 0) on a PDF and (20, 9, 17) on a scan's (20, 20, 20) text, the highlight over
paper unchanged.

- **In the file:** `StrokeBuilder::create()` gives every `DRAW_UNDER` stroke `comp-op="multiply"`
  (usvg's existing `comp-op` attribute; `SvgPainter` applies it per node). Noteful highlighters get
  it too (`notefulimport.cpp`). An attribute rather than a rule because it is per stroke, travels
  through undo, sync, copy/paste and selection recolor for free (recolor only touches fill), and
  reaches export. Stylus Labs Write reads it and ignores it (`setCompOp()` there skips multiply).
  Since the highlighter preference, all of it is set by `Element::markHighlighter()` (class, comp-op,
  fallback opacity) and the marker's translucency is applied when drawing - see
  [highlighter.md](highlighter.md).
- **Every path that makes a marker element must set it.** Shapes are built by
  `ScribbleArea::createShapeElement()`, not `StrokeBuilder`, so a **Draw Lines highlighter** line and
  a marker stroke turned into a shape by **hold-to-snap** were source-over until Nov 2026: under the
  handwriting (`layerFirstElement()`) but over the PDF text, tinting it - the "highlighter covers the
  PDF" bug. `createShapeElement()` now sets `comp-op` for a `DRAW_UNDER` pen, `commitSnapShape()`
  puts a snapped marker shape under the ink as the unsnapped stroke would have gone, and
  `drawScreen()` sets the dark backdrop for the live shape (`currStroke`/`shapeInProgress`) as it
  does for the live stroke. Lines drawn before the fix have neither `comp-op` nor the chisel class,
  so `isLegacyMarker()` does not catch them (a translucent shape could equally be a pen's): they
  stay tinted until redrawn. Tested in `drawLinesTest()` (highlighter line carries `comp-op`, a plain
  pen's line does not).
- **Why not draw the marker under the PDF instead?** The obvious alternative - paint the paper
  fill, then markers, then the page image with multiply (the scan/PDF is mostly white) - was
  rejected: the page image lives in `ruleNode`, drawn as one unit below all elements, and splitting
  it would mean a second ruleNode pass per page in `Page::draw()`, the canvas layer, thumbnails,
  `PdfWriter` and PNG export, plus the same for scans that are image *elements* (where "under the
  image" is a per-layer z-order question, see "Marker over scanned images"). It also only works if
  the image is multiplied, i.e. it is the same blend on the other node. Multiplying the marker is one
  attribute on one node, already handled by GL, nanovg_sw (wasm, thumbnails), PDF export
  (`/BM /Multiply`) and night mode (screen on dark paper); the visual result is identical (multiply
  is commutative), and ruling lines under the marker darken the same way either way.
- **Old markers** (no `comp-op`): `Element::isLegacyMarker()` - path, `write-chisel-pen` class,
  `fill-opacity` < 1 - is multiplied at render time in `Element::applyStyle()` and by PDF export
  (`PdfWriter::defaultCompOp`). Nothing is rewritten on load. Old Noteful imports (stroked, no
  class) are not caught; re-import them.
- **Backends** (`Painter::setCompOp()`): GL is `glBlendFuncSeparate(GL_DST_COLOR,
  GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA)` (premultiplied). The desktop/Android
  renderer is `nanovg_vtex.h`, iOS is `nanovg_gl.h` with framebuffer fetch, which blends in the
  shader - so the shader has its own multiply/screen (`GLNVG_BLEND_*` bits in `fillMode`). The
  software renderer (thumbnails, page images, wasm) implements blend factors per channel now.
- **Multiply against transparency does nothing** in the GL blend (the S*(1 - Da) term has no
  factor). The screen is fine - every frame is drawn straight into the window framebuffer, page under
  the marker, no offscreen layer or stroke cache. The software renderer and the FB fetch shader do
  the full formula, so a screenshot without paper (transparent) still shows the marker.
- **Dark paper** (night mode, or a document authored dark): multiply would hide the marker, so
  `Painter::setDarkBackdrop()` turns multiply into **screen**, its mirror image (light text stays
  light, dark paper is lightened). Set by `Page::draw()` from `Page::drawsDark()` (paper color through
  the color map), by the in-progress stroke in `ScribbleArea::drawScreen()` and by `PenPreview`. PDF
  export uses `PdfWriter::darkBackdrop` from the page color. See night-mode.md.
- **PDF export:** `/BM /Multiply` (or `/Screen`) via ExtGState `GSMultiply`/`GSScreen`/`GSNormal`.
  **SVG export** writes `comp-op`, which browsers ignore (they would want `mix-blend-mode`), so an
  SVG opened elsewhere shows the old tint - no worse than before.
- Not covered: the cross-view drag overlay (`OverlayWidget`) does not set the dark backdrop, so a
  dragged marker in night mode multiplies until dropped.

Tested by `ScribbleTest::markerBlendTest()` (software renderer): the stroke carries `comp-op`, black
under it stays black, paper around it is colored, a marker without `comp-op` still multiplies, and on
dark paper it lightens. Mutation-checked: drawing multiply as source-over fails the two dark-text
checks; dropping the dark-backdrop swap fails the dark-paper check. The GL path was checked by
screenshot in agent-display (PDF page and scan, normal and night mode); the FB fetch shader was
compiled on Mesa's GLES 3.2 but has not run (iOS only).

# Relative pen width

(How pens are stored, saved exactly and kept from drifting - and swatches as theme slots - is
[pen-storage.md](pen-storage.md).)

Any pen's thickness can be expressed as a **multiple of the page's line height** rather than in
document units - `ScribblePen::WIDTH_RELATIVE`, with `width` holding the fraction. The **Relative size**
toggle in the Width popup (`PenToolbar`) switches a pen between the two, and is **on by default for the
text marker only** (`DRAWTOOL_HIGHLIGHT`): a marker's job is to cover a line of text, so "three quarters
of a line" is the number that means something, where a pen is drawing a mark of a particular size. The
mechanism is the same for all three draw tools, and only the default differs.

- **The marker starts relative.** The flag is the constructor's default, and `loadModes()` converts a
  marker pen read without it (width divided by `Page::BLANK_Y_RULING`, since the page being drawn on is
  not known yet) - **but only for a config without the trailing `markerunit` word** `saveModes()` now
  writes. It used to do this on every start, so a marker the user had turned absolute came back relative
  (see "Pen width is written in one place"). For a list saved without its unit it clears
  `savedMarkerWidths` so the presets reseed in the new unit (a list with a `rel:`/`abs:` prefix is
  converted by `prepareWidths()`) - that runs before the toolbar is built, which is what makes clearing
  the config value enough. The numbers are converted, never reinterpreted: 30 units would otherwise load
  as 30 line heights.
- **`ScribbleArea::resolvedPen()` is the only place the multiplication happens**, and every consumer of
  the pen's width goes through it - the stroke builder, `createShapeElement()` and the hover cursor.
  What lands in the document is therefore always an absolute `stroke-width`, so the file format, the
  undo history and sync know nothing about relative widths.
- **A selection inside a Paper Patch resolves against the patch's line**, as drawing does
  (`resolvedPen(at)` -> `rulingAt(at)`). `PenToolbar::lineHeight()` is the one unit for presets, the
  preview and `mainwindow.cpp`'s selection-to-pen conversion; in `SELECTION_MODE` it is
  `Page::lineHeightFor()` of the strokes' centres (`selectionLineHeight()` in `rulingregion.cpp`), not the
  page's `yruling()`. Strokes spanning regions: **the region (or the page) holding the most stroke centres
  wins, a tie going to the earliest stroke** - never an average, since a mean pitch is a line height that
  exists nowhere; the choice is by ink, so tilt does not matter (a pitch is the same tilted). The width
  still lands as an absolute `stroke-width`, one value for the whole selection. Tested in
  `scribbletest/regiontest.cpp` (fails if the function returns the page's pitch); the toolbar wiring is
  compile-checked only.
- **The toggle converts, it does not reinterpret.** Flipping it multiplies or divides the pen's width
  *and its presets* by the current line height, so nothing changes thickness on screen: 0.75 of a 40 unit
  ruling becomes 30, and back. Without that, turning it off would leave a 0.75 unit hairline. **Flipping
  it back with nothing edited in between restores the numbers from before exactly**, on any ruling
  (`PenToolbar::relToggle`): converting back at another page's line height was what turned 1.6 into 1.59
  (pen-storage.md).
- **One preset list per draw tool** (`savedWidths`, `savedMarkerWidths`, `savedEphemeralWidths`). They
  cannot share a list: two tools can be in different units at the same time, and the shared list would
  then be read in the wrong one by whichever tool is not holding it - three identical-looking hairlines,
  or three identical-looking slabs. Every list starts empty in the config and `prepareWidths()` seeds it
  on first use, once the unit is known: the marker from `MARKER_WIDTHS` (line heights), everything else
  from `DEFAULT_WIDTHS` (document units).
- **Each list carries its own unit** (`WidthPresets` in `widthpresets.h`), and it is saved in the *same*
  config string as the numbers: `rel:0.0311,0.0667,0.133` or `abs:1.4,3,6`. This is the fix for the
  first-day report of pens coming back 144 wide (3.2 units read as 3.2 line heights) or 0.6 wide. The
  save itself was never the problem - `ScribbleApp::saveConfig()` sets `toolModes` (which holds the pen
  and its flag) and the lists together, and the file is written whole on `SDL_APP_WILLENTERBACKGROUND`,
  so an iOS kill in the background loses nothing and one in the foreground falls back to the last
  consistent pair. The problem was that the unit was *implied* by the pen's flag, and several paths
  paired a list with a pen in the other unit:
  - **A selection shows the pen's list** (`drawToolForMode()` maps every non-pen mode to
    `DRAWTOOL_PEN`), but a selection's pen is always absolute. Tapping a preset gave the stroke 0.03
    units; editing one in the selection's preset editor (tap the checked preset, type) stored the
    selection's 3.2 *units* raw into the line-height list, and the pen then drew 3.2 line heights.
    Now a selection reads presets through `presetWidth()` (`WidthPresets::inUnit()`, resolved against
    the current page's line height) and **never writes them**: the editor opened from a selection edits
    the selection's width only (`updateWidth()` redefines a preset in `PEN_MODE` alone). Writing it
    back through `WidthPresets::setFrom()` kept the unit right but still changed the pen's preset from
    a stroke's width, so the next tap on it moved a relative pen (pen-storage.md, root cause 4).
  - A saved pen recalled with the other relative setting (`penSelected()`, then keys 1-8; saved pens are
    gone now) kept the list in the old unit. `prepareWidths()` then converted the list to the pen's unit
    in place; it no longer does (only the toggle converts a list), since start-up showed the toolbar a
    placeholder absolute pen and that conversion, undone at another document's line height, scaled the
    presets a little on every start (pen-storage.md, root cause 5). A list in another unit is read through
    `presetWidth()`.
  - A list from an older config has no prefix (`UNIT_UNKNOWN`); it takes that tool's pen's unit once,
    which is the pairing the old code assumed, and is written with a prefix from then on.
  `penSelected()` with **applyPenToSel** also resolved nothing, giving a selection a relative pen's
  line-height fraction as its width (both removed with saved pens).
- **Always three presets, always editable.** The width row's right-click "Insert Current"/"Delete" menu
  is gone; `WidthPresets::normalize()` (run by `prepareWidths()` on every `setPen()`) keeps exactly
  `WidthPresets::COUNT` (3), refilling a short list from that slot's default and sorting, dropping extra
  ones, and replacing non-finite ones. It also **clamps every preset into the spinbox's limits** for its
  unit (0.0005-4 line heights, 0.01-200 units; `WidthPresets::minWidth()`), and `readPen()` in `scribblemode.cpp` does the same for a
  loaded pen. An out-of-range preset was not merely ugly: `selectWidth()` sets the spinbox to the preset,
  the spinbox clamps, so the pen never equals the preset, so the second tap never opens the editor - the
  preset can never be selected or edited, and Delete was the only way out. Presets are compared with
  `WidthPresets::sameWidth()` (relative tolerance), not `==`, since a converted width is not bit-identical.
  The lists are written exactly (`exactNumber()`, pen-storage.md), not the old `%.3f`, which rounded 1.6
  units in line heights (0.0356) far enough to unselect the preset after a restart, nor the `%.6g` after it.
- `PenToolbar::widthPreview()` **scales the whole preset set down** once any of them exceeds the swatch
  cap (`penWidthPreviewMax`), instead of clamping each. Every marker preset is past the cap, so clamping
  drew three identical bars. A pen's presets are all below it, so pen swatches are unchanged.
- The width display in the popup is a plain SVG fragment - four rule lines with the outer two faded,
  and the stroke lying **in the gap between the middle two**. The gap, not a line, because writing sits
  between the rulings: a stroke centred on a rule line would be showing coverage of the wrong band. One
  line height therefore fills the gap exactly. It is **always shown**, in both units (an absolute width
  is simply divided by the line height first), so the number always has a picture beside it.
  Three things about it: it carries **no `layout` attribute**, because a box layout centres children
  that have no `box-anchor` and would stack all five lines on top of each other; it is drawn in the
  **page's own colors** (`props.color`/`props.ruleColor`, set per page in `updateWidthPopup()`), since
  the usual pen is black and would be invisible against the dark popup; and the outer lines' 0.35
  `stroke-opacity` is opacity rather than a dimmer gray so that "half there" reads that way whatever the
  page and rule colors are.

Also fixed here: `.toolbutton.checked > g > .icon` in `theme.cpp` never matched the swatch prototypes
(pen thickness, eraser radius), which put `.icon` directly in the button rather than in the icon/title
row, so a selected thickness stayed gray. The added rules set only `color`, never `fill`: these icons
are strokes with `fill="none"`, CSS outranks presentation attributes in usvg, and filling them would
blot out the color swatch's selection ring.

Known gap: the toggle converts against the *current page's* ruling, so flipping a pen to absolute on a
blank page and then drawing on a ruled one gives a width picked for the wrong line height. Leaving it on
is the answer, which is why it is the marker's default.

# Pressure sensitivity

**Pen Settings → Pressure** (`PenToolbar::spinPressure`, next to Pen Tip) sets, per pen, how much
thinner the lightest touch draws than a full press, from 0% to 100%. It is `ScribblePen::wRatio`
shown as a percentage: `FilledStrokeBuilder::addPoint()` draws `width*(1 - wRatio*(1 - wscale))`, and
`wscale` runs from 0 at no pressure to 1 at full pressure. The default pens are 90%. The marker is 0%
(no `WIDTH_PR`, `wRatio` 0), so its width never follows pressure. That is deliberate, and nothing here
changes it.

- **The rules live in `ScribblePen::pressureSensitivity()`/`setPressureSensitivity()`**, not in the
  toolbar. 0% clears `WIDTH_PR`. A pen without that flag reads as 0% whatever its `wRatio` is.
- **0% leaves `wRatio` alone if a speed or direction variant still uses it**, since the fountain pen
  (`WIDTH_DIR`) and the speed pen share the one ratio. The other side of sharing: raising pressure on
  those pens also changes their direction or speed range.
- **Turning pressure on sets `prParam` to 2 if it was 0.** `prParam` is the curve's exponent, and at 0
  `1 - pow(1 - p, 0)` is 0 for every pressure, so the pen would draw at its thinnest everywhere.
  `prParam` itself is not exposed; 2 is what upstream picked after trying several curves (see the
  comment above `FilledStrokeBuilder`).
- **The box is rounded on display and ignores its own echo.** `setPen()` pushes the rounded percentage
  in, and `onValueChanged` returns early when the value already matches the pen. A legacy 0.85 shows
  as 85% and is only rewritten once someone edits it.
- The value is saved with the pen like every other field (`ScribbleMode` serializes `wRatio`, `flags`
  and `prParam`), so it survives restarts and saved tool modes.

Not covered by automated tests.

# Tilt the chisel

`ScribblePen::TIP_TILT` (0x8000, a pen flag, so saved with the tool's pen in `toolModes` like every other
flag) makes a chisel pen's nib - the pen's or the marker's - turn with the stylus per point instead of
standing upright. The Qt pen options (`PenOptionsMenu.qml`, under the Pen tip buttons) offer it only on a
chisel and only once a stylus that reports tilt has drawn; the ugui toolbar has no control for it.

- **The nib.** `FilledStrokeBuilder::nibAxis()`: the long axis lies across the direction the pen leans
  (its azimuth), from `(tan xTilt, tan yTilt)` turned 90 degrees - a right hander's pen leaning down-right
  gives the classic `/` broad edge. A sample under 2 degrees of tilt (a pen held upright: the azimuth is
  noise) or with no tilt at all keeps the stroke's previous nib, or the fixed upright one when there is
  none yet - so a device without tilt draws exactly the fixed chisel. Successive nibs are kept the same way
  round (`orientNib()`), as u and -u are one nib but pick different corners.
- **Tilt reaches the core** through `SumiHost::pointer(..., tiltX, tiltY)` (QTabletEvent `xTilt`/`yTilt`;
  on iOS Qt derives them from the Pencil's azimuth and altitude), `Application::hostPointer()`, which puts
  a pen's tilt in the SDL finger's `dx`/`dy` - where `ScribbleInput::sdlEvent` already read tilt into
  `InputPoint` - and on to `StrokePoint`. Before this nothing filled it in: every sample had tilt 0.
  `LowPassIIR` (smoothing) filters tilt like pressure and `StreamStabilizer` passes the raw sample's; both
  used to drop it. Centre on Line's two points carry the pen's tilt too.
- **Detection, not platform guessing.** The first pen sample with a non-zero tilt sets the global config
  `penReportsTilt` (`ScribbleInput::doInputEvent`, beside the pen type detection); it is never cleared.
  `qthost penState()` offers the option (`tiltOffered`) for a chisel pen in pen mode when it is set, and
  `uiStateHash()` mixes it in so the menu updates as soon as the first tilted stroke lands.
- **Writer.** `PenToolbar::hostSetTiltNib()` (`SumiHost::setPenTiltNib`), through `onChanged(PEN_CHANGED)`
  as Center on Line's toggle. `setPenTip()` clears only `TIP_MASK` (0xF00), so the flag survives switching
  tips and comes back with the chisel.

**Storage: still an outline, same layout.** A chisel stroke has always been stored as its filled outline
(`write-chisel-pen`), one subpath per segment: three corners of the nib's rectangle at the segment's start
(points 0..2) and three at its end (3..5), the hull of the two rectangles. A turned nib is the same six
corners computed in the nib's own frame (`addChiselNibSubpath()`, signs from the start nib's frame). So:

- **Every viewer draws it the same** - it is just a filled path; nothing to interpret, no new attribute.
- **The angle is read back from the corners**: of the two edges between a nib's three corners one is 4x
  the other (`CHISEL_ASPECT_RATIO`), and the long one is the nib - axis and width. `toPenPoints()` gives it
  as `PenPoint::dr` (the long axis, as long as the width), and `fromPenPoints()` draws from it, so erasing,
  Resize Handwriting and width changes keep each point's angle. For the fixed nib `dr` is `(0, w)` exactly
  as before, and `addChiselSubpath(w1, w2)` (now `addChiselNibSubpath((0, w1), (0, w2))`) produces the old
  outline bit for bit: with u = (0, 1) every product is exact (tested). `orientNib()` on the start nib
  makes an upright nib read back either way round exactly (0, 1).
- **Old builds degrade gracefully**: they render a tilted stroke exactly (the outline). Their
  `toPenPoints()` reads a nib as `(0, diagonal.y)`, so the first erase or scale of a tilted stroke in an old
  build redraws it upright, at the nib's height on the page - still a valid chisel stroke, thinner where the
  nib lay flat. A new build reads old strokes as upright, as they are.
- `consistencyCheck()`'s pen point cache comparison for a chisel compares the nib vector either way round
  (it was width only).
- When the two nibs of a segment differ, the six corners are not quite the hull of two rectangles at
  different angles; the slivers are covered by the neighbouring segments (consecutive samples turn by a
  fraction of a degree).

Test: `ScribbleTest::tiltChiselTest()` - fixed outline against the old formula inline, tilt ignored without
the flag, turned nib read back and kept through `scaleWidth()`, no tilt data = fixed nib, the smoothing
filter keeps tilt, and `penReportsTilt` set by a tilted sample only. `touchtest` takes the tilt as
`tablet press|move|release|hover X Y [xTilt yTilt]`.

## Custom nib angle (and the nib on lines that are not freehand)

User request (2026-12-11): a set tilt for the chisel that also applies to snapped lines and Centre on Line;
under the chisel, Tilt and a Custom angle that is greyed out while Tilt is on.

- **The pen field.** `ScribblePen::nibAngle`, degrees counterclockwise from the page's horizontal as seen
  (y grows down, so the axis is `(cos a, -sin a)`), kept in `[0, 180)` by `normalizedNibAngle()` (u and -u
  are one nib; NaN reads upright). Default `UPRIGHT_NIB_ANGLE` = 90, the nib every chisel had:
  `FilledStrokeBuilder::nibAxisForAngle(90)` returns `(0, 1)` literally, not cos/sin of it, so the default
  outline is bit for bit the old one. Not a constructor argument (every pen starts upright); compared in
  `operator==`.
- **The nib per sample** (`nibAxis()`): without `TIP_TILT` the pen's angle; with it the stylus' lean
  (`tiltNibAxis()`), and a sample without usable tilt keeps the previous nib or, at the start, **the
  custom angle** (it was upright - the same at the default). That is what "greyed out while Tilt is on"
  means in the core: Tilt wins wherever there is tilt; the custom angle is the fallback.
- **Storage (toolModes).** One writer: `PenToolbar::hostSetNibAngle()` (`SumiHost::setPenNibAngle`,
  `onChanged(PEN_CHANGED)` like Tilt), kept whatever the tip so it comes back with the chisel. Saved after
  `markerunit`, the last word older builds read: ` nib <draw> <marker> <laser> <tape>` with `exactNumber()`.
  An older build stops before it; a config without it keeps 90 (`loadModes()`).
- **Qt UI** (`PenOptionsMenu.qml`): a "Custom angle" `StepperField` segment after Pen tip, for every chisel
  (`PenState::nibAngleOffered`, no tilt hardware needed), steps of 5, a typed value in degrees;
  `enabled: !pen.tiltNib`, and `StepperField` now draws its content at `Tokens.disabledContentOpacity` when
  disabled (the field and buttons stop taking input with it). No ugui control.
- **Centre on Line** is a `FilledStrokeBuilder` stroke, so it gets the nib with no extra code (its two
  points carry the tilt, as before).
- **Snapped lines and Draw Lines are shapes**, which were always a round-capped *stroked* centre line, even
  with a chisel pen. Now a chisel pen's hold-to-snap result and its Draw Lines line are **chisel shapes**
  (`ShapeParams::chisel` + `nibAngle`, `ScribbleArea::applyPenNib()`): `rebuildShapePath()` turns the
  centre line into `FilledStrokeBuilder::chiselOutline()` - the flattened centre line, one
  `addChiselNibSubpath()` per segment with one nib, a point not drawn out yet a dot - filled in the ink
  colour, never stroked (`createShapeElement()`); `stroke-width` holds the nib's width, as on a chisel
  stroke. The nib is the pen's angle, or with Tilt the chisel the stylus' at the press (Draw Lines) or the
  stroke's last nib (`StrokeBuilder::lastNibAxis()`, hold-to-snap); it stays fixed while the line is drawn
  out and edited. A dashed chisel pen keeps the stroked shape (dashes act on a stroke). The Shapes tool's
  own shapes are untouched, as are shapes from any other tip. No pen class on the path (the pen classes
  drive `toPenPoints()`), so erase is whole-shape and width/colour changes regenerate from the descriptor.
- **Shape format.** `__shape="chisel:<id>"` plus `__shapenib="<degrees>"` (`shapeStringId()`,
  `stripChiselShapePrefix()`); the sync item and the saved undo step the same (`<shapechanged
  shape='chisel:line' nib='30'>`). The prefix is the compatibility: an older build does not know the id,
  so it keeps the outline path as saved (draws right, just not editable as a shape) and ignores the sync
  item - with a plain `line` id it would regenerate an unstroked, filled centre line, which is invisible.
  Unprefixed shapes are written exactly as before. A rotation turns the nib with the shape
  (`applyTransform()`), as a chisel stroke's corners turn.

Test: `ScribbleTest::nibAngleTest()` - upright is exactly `(0, 1)`, a 45 degree pen's nibs read back at 45
and the outline differs, Tilt without data draws the custom angle and with data ignores it, wrap, toolModes
round trip (exact) and an old config upright; a Centre on Line stroke, a hold-to-snap line and a Draw Lines
line at 30 degrees (the shapes filled not stroked, the nib read off the outline's corners, kept through an
edit, a save and a reload), and a tilted Draw Lines press taking the stylus' 45.

# Selection color, width and line style

The selection popup carries a color swatch and a width item, and the shape tool's options row has the
same width item next to its swatch. Both are `PenToolbar::createSingleSwatch()`/`createSingleWidth()`,
which may be called any number of times; they edit `PenToolbar::pen`, so with ink selected
(`SELECTION_MODE`) they edit the selection through `ScribbleApp::penChanged`, and otherwise the pen. The
width popup has the presets, the width, and **Solid / Dashed / Dotted**.

- **The style is derived, never stored.** A path stores `stroke-dasharray`, a pen `dash`/`gap`, both
  absolute; `ScribblePen::dashStyleOf()` reads the style back against the width (a dash shorter than half
  the width is dotted). Patterns are sized in widths (`dashFor()`: dashed 3w/3w, dotted 0.1w/2w with a
  round cap - a zero-length dash has no direction and nanovg merges it away).
- **`StrokeProperties` carries both a `dashStyle` and the raw `dashArray`.** The UI sends a style, which
  `applyProperties()` sizes per element from its own width; `getProperties()` returns the raw pattern too,
  so `StrokeChangedItem` and `<strokechanged dash=...>` restore exactly. Older peers ignore `dash`.
- **`Element::scaleWidth()` scales the dash pattern**, so a width change or a width-scaling transform keeps
  a line's look.
- **A filled pen stroke is converted to take a style** (`Element::convertToStroked()`): dasharray only acts
  on a stroke, and the default pressure pen draws a filled outline. It becomes a stroked centreline of its
  mean width, losing the width variation; `Selection::setStrokeProperties()` replaces the element, so undo
  brings the original back. Setting it back to solid does not re-fill it.
- The popups close only up to the menu holding their button (`closeMenus(btn)`, `setupSinglePopup()`):
  `closeAutoClosePopup()` would take the selection popup down with them. The selection popup's key
  handler no longer closes it while its own width box has focus.
- On the shape row, a change with a shape selected edits only that shape, never the pen (the user's rule:
  only the pen's quick settings write a pen). Shapes share the draw pen, so a dashed shape pen also dashes
  non-pressure pen strokes.

Known gaps: undoing a dotted style leaves the round cap it set; the width item's preview only shows a
pattern clearly at thin widths. Tested by `ScribbleTest::dashStyleTest()` (mutation-checked: no
conversion, no dash scaling).

# Pen toolbar refresh after every stroke

`MainWindow::refreshUI()` runs after every stroke and edit and ends in `PenToolbar::setPen()`, nearly
always with the same pen. The full path rewrites the color box (hex text, preview, four slider gradients
and thumbs), the width display and every swatch - about 110K instructions a stroke, 1.8% of the perftest.
Its early return was dead for years: `ScribblePen::operator==` was a `memcmp`, and the struct's padding
(after `color`, after `flags`) holds whatever the copy or temporary left there, so identical pens compared
different. It is now member by member - **a new pen member must be added to `operator==`**, and never go
back to `memcmp` (the removed saved-pens list's dedupe depended on it too and was failing the same way).

With the early return working it must not swallow anything else the full path draws, so it also keys on
`PenToolbar::ShownContext`: the active document (the swatches' palette follows it - a switch to a tab
already in memory does not run `loadConfig()`/`refreshPalette()`), the mode, and the current page's
colors and `lineHeight()` (width display, relative widths). It skips `updateSingles()` too unless the
selection's line style moved, keeping only the spin-box resync. Anything else the toolbar shows has to be
refreshed by whoever changes it: `themeApplied()`/`loadConfig()` call `refreshPalette()`, night mode calls
`refreshDisplayColors()`, a new single swatch/width resets `singlesDashStyle`. Below it, ugui's
`ColorEditBox`/`ColorSliders::setColor()`, `TextEdit::setText()` and usvg's `SvgTspan::setText()` return
early on an unchanged value (each comparing its own state; `TextEdit` only when it already has no
selection and the cursor at 0, which is what `setText` would leave). Pinned by
`ScribbleTest::penToolbarRefreshTest()`. Perftest: `MainWindow::refreshUI` 213M -> 54M Ir.

# Pen and selection

The pen and a selection share the one `PenToolbar` (one `pen`, one `mode`), so something has to say
whose it is: `ScribbleApp::penToolbarEditsSelection()`, used by `updatePenToolbar()`.

- **A draw tool's row is the pen's**, even with ink still selected. It used to be the selection's
  whenever ink was selected. Select with Switch Back on (the default) and the pen comes back with the
  selection still up, so the pen row showed the selection's absolute width with no Relative size
  toggle (`relWidthRow` is PEN_MODE only), and its colour and width edited the selection.
- **The selection popup's colour and width items are how a selection is edited then**, so the toolbar
  is the selection's while that popup is open: `refreshSelPopup()` passes `forSelPopup` (it runs before
  the popup is visible), later refreshes see `selPopup->isVisible()`, and the popup's close paths
  (outside press, outside modal, keys) call `updatePenToolbar()` to hand it back. The pen row cannot be
  used while the popup is open: the outside press that would reach it closes the popup and is swallowed.
- Other tools (select, move, a shape with its handles - the shape row edits the shape) keep the toolbar
  on the selection, as before. A selected ruling region still never takes it.
- **"Use as Pen" is gone** (with the selection row's overflow button, its only item). It wrote the draw
  pen from a selection, outside the pen's quick settings (see "Only the quick settings write a pen").
  Before that it had set the selection's flagless absolute pen as the draw pen whole, so a relative pen
  became absolute and the marker lost its chisel tip. `penChanged()` in SELECTION_MODE now ignores a
  change that carries no colour, width or dash flag (centre on line, say) instead of reading it as Use
  as Pen.

Tested by `ScribbleTest::penSelectionTest()`. The test's document is not the app's active one, so
`penToolbarEditsSelection()` takes the area as a parameter. Mutation-checked: the old "any ink selection"
rule plus the old Use as Pen fail 7 checks (the Use as Pen checks are now one: a `PEN_CHANGED` from the
selection's toolbar leaves the draw pen equal to what it was). "...and not the selected stroke" passes either way (the
toolbar edits the app's active area, not the test's), so it pins nothing on its own. Verified in
agent-display: rect select with Switch Back, Esc closes the popup, the selection stays, the pen row
shows the pen's settings button again, and picking a colour there recolours the pen, not the stroke.

# Pen width is written in one place

**A pen's width (and its unit, `WIDTH_RELATIVE`) is written only by the width control**: the width spin
box, a preset tap, the shape row's width while it shows the pen, and the Relative size toggle - all in
`PenToolbar::updateWidth()` / `setRelativeWidth()`, the only senders of `WIDTH_CHANGED`. In PEN_MODE
`ScribbleApp::penChanged()` takes the width and unit from the toolbar **only on `WIDTH_CHANGED`**; on
any other change (color, tip, dash, snap, centre on line) it keeps `currPen`'s and re-shows the pen if the
toolbar disagreed. Nothing replaces a whole pen any more (see the next section). Do not add a writer:
route a new width UI through `updateWidth()`.

**The cause.** The toolbar keeps its own copy of the pen and every change used to hand that whole copy
back (`setPen(pen)`), so any number that ended up in the copy's `width` became the pen's on the next
color tap. Several things put one there, most of them through the relative unit:
- **A typed width landed on the next pen.** A spin box commits typed text on focus loss (the iPad's
  number pad has no Return, so that is how every typed width is committed), and hiding the width popup
  is a focus loss. `PenToolbar::setPen()` hid it *after* taking the new pen and mode, so a width typed
  for the pen was committed to whatever pen the toolbar was switching to - a relative one got the
  number in line heights (30 units -> 30 line heights). `setPen()` now sets `settingPen`, and
  `updateWidth()`/`setSingleWidth()` drop a commit that arrives while it is set. The typed number is
  lost (there is no pen left it belongs to); committing it to the old pen is not possible because the
  app has already switched.
- **The selection popup's width item wrote the pen** whenever the toolbar was on the pen while the item
  was usable (the selection went while the popup was up, a late focus-lost commit). It is created with
  `selectionOnly` and does nothing outside SELECTION_MODE.
- **The shape row wrote the selected shape's width into the pen** - converted through the selection's
  line height - on a width change *and on every dash-style click*. It now carries only the line style
  (and the swatch only the color) over to the pen.
- **The marker was forced relative on every start** (above): a marker turned absolute came back as
  `30/BLANK_Y_RULING` line heights, a different thickness on any other ruling. Now once, for an old config.
- **A fine relative pen was raised on every start**: `readPen()` and the spin box used the absolute floor
  (0.01) for line heights too, and 0.01 of a 40 unit line is 0.4 units - a 0.25 pen turned relative came
  back 0.4. The floor is per unit now (`WidthPresets::minWidth()`, 0.0005 line heights).
- **Return without an edit rounded the pen**: it re-parses the box's `"%.3g"` text (0.0311111 ->
  0.0311). A value that reads back as what the box already shows is ignored (`showsPenWidth()`).

Not writers, checked: zoom (nothing in the view touches the pen), theme restyle (`refreshPalette()`
rebuilds swatches only), Switch Back and tool switching (`setDrawTool()` reads the tool's stored pen),
`resolvedPen()` (a copy), the saved preset lists (presets are not the pen's width).

Tested by `ScribbleTest::penWidthWriteTest()`: the typed-then-switched commit, a color and a flag change
carrying a stale width, the selection item on the pen, Return on an unchanged width, and ScribbleMode's
`saveModes()`/`loadModes()` round trip of an absolute marker and a 0.006 line-height pen (plus an old
config still converting). Mutation-checked: with every guard reverted at once (whole-pen `penChanged()`, no `settingPen`, no
`selectionOnly`, no `showsPenWidth()`, marker always converted, absolute floor for line heights) all
9 checks fail, one per guard plus "the toolbar shows..." and "the width control sets..." following the
flag change; restored, 0 fail. The typed-width check needs the popup on screen (hiding sends the focus
loss only to a displayed widget), so the test unhides the toolbar's hidden ancestors for it.

# Only the quick settings write a pen

**A pen - its width above all, but also its colour, tip, flags and line style - is changed only by the
user working the pen's quick settings**: the pen toolbar (draw tools' options row) and its popups, all of
which reach the app through `PenToolbar::onChanged` -> `ScribbleApp::penChanged()` in PEN_MODE. Nothing
else may replace it. Removed for this rule (Oct 2026):
- **Saved pens.** `ScribbleConfig::pens`, `getPen(int)`, `savePen()`, the eight default pens pushed at
  start, the `savePenMode` pref (and the PenRelease save in `MainWindow::refreshUI()`),
  `ScribbleApp::penSelected()`/`currPenIndex`, the `;`/`'` cycling keys and keys 1-8, and the
  `applyPenToSel` pref that only `penSelected()` read. An old config or document still has `<pen>`
  nodes: `ScribbleConfig::loadConfig()` skips them, and the two old prefs are unknown names, which
  `setConfigValue()` ignores. They are not written back.
- **"Use as Pen"** on the selection row (above, "Pen and selection").

**Keys 1-9 pick tools**, in the main toolbar's order (`addTools()`): 1 Pan, 2 Draw, 3 Erase, 4 Highlight,
5 Select, 6 Shapes, 7 Ephemeral, 8 Tape, 9 Insert Space. They are entries in `MainWindow::shortcuts`
(set up after `actionInsert_Space` in `createActions()`), so a key triggers the tool's `Action` exactly
like a click, plain keys only (a modifier makes the lookup `Shift+1` etc.), and a focused text field
takes digits before the shortcut path sees them (`TextEdit` consumes the key down). Pen Setup lost its
`9`; `0` is still Add Bookmark. A user's `shortcutKeys` config entry still overrides any of them. If the
toolbar order changes, change the `toolKeys` list with it.

The shape row's swatch and line style used to copy a *selected* shape's colour and dash style into the
pen, to arm the next shape. Removed at the user's word ("it should never do that in the first place"):
in SELECTION_MODE they edit the shape only.

Remaining non-writers, all deliberate:
- **Tape follows the theme** while no colour was picked (`setPen()` stores `INVALID_COLOR`); a theme
  change alters the drawn colour without writing the pen.
- **Loading the tool's own pen** on a tool switch (`setDrawTool()`) and at start (`loadModes()`, which
  clamps a width out of range) - these restore the user's pen, they do not replace it.

Tested in `penWidthWriteTest()` (key 1 lands on Pan; 1, `;` and `'` leave the stored draw pen equal to
what it was - with saved pens back, key 1 would load pen 0 and stay in MODE_STROKE, failing both) and
`penSelectionTest()` (selection toolbar `PEN_CHANGED`).

# Switch back (single-use tools)

The eraser, the selection tool and insert space each have a **Switch Back** toggle on their options row
(`ScribbleMode::eraseSwitchBack`/`selectSwitchBack`/`insSpaceSwitchBack`, `setSwitchBack()`); on, the
tool is used once and hands back to the previous one. `hasSwitchBack()` is the one place that says
which tools have a toggle. The draw tools, shapes, pan and page select always stay; anything else
(Add Bookmark) is single use. **There is no double tap to lock, and no `doubleTapSticky` pref** - both
were removed: picking the active tool again is also how its options row is closed, so closing the row
locked the tool by accident, and nothing on screen explained it. Pan joined the always-stay list then,
since without the double tap it would have had no way to stick at all.

- **The toggle also edits the active tool**, not just the next selection of it: turning it off makes the
  tool sticky immediately, turning it on hands the tool back to `prevStickyMode`, which `setMode()`
  records for exactly this reason. Without that, the toggle appears inert until the tool is reselected -
  which is how the eraser's toggle looked for as long as it was unimplemented.
- **The flags are initialized in the `ScribbleMode` constructor as well as in `loadModes()`.**
  `ScribbleTest` builds a `ScribbleMode` directly and never calls `loadModes`, so anything read by
  `setMode()` but only initialized there is uninitialized memory during tests. That cost six failing
  `testN` fixtures with no obvious connection to the change.
- `eraseSwitchBack` had a slot in the `toolModes` config string from when the toggle did nothing, so
  every config written before this has a 0 in it. That slot is still written (positions after it depend
  on it) but is **not** read back; all three flags are read from tokens appended at the end of the string
  instead, so upgrading does not silently make everyone's eraser sticky.

# Eraser hit test (stroke and free eraser)

Both erasers test the **ink**, swept as a **capsule** from the previous pointer position to this one
(`syncscribble/erasegeom.*`, pure geometry). Before, three things made the hitbox disagree with what is
drawn, and the user saw them as "must go past the line before it erases", "erases before it gets there"
and "scribbling over a long horizontal line sometimes leaves it":

- **Stroke eraser** (`PathSelector`, `isNearSegment()` in `selection.cpp`): was a point test against the
  path's centre line (`Path2D::distToPoint`), sampled every radius/2 along the eraser's motion. It ignored
  the stroke width, so a wide stroked line was only hit within r of its *centre*, and the file's own header
  said the test looked at the path's points, not its segments - a long two-point line (a ruler line, a shape)
  could be crossed without a hit. Now: one capsule per event, against every flattened segment (curves via
  `toFlat()`), widened by half the `stroke-width` for a stroked path (times the transform's `avgScale`),
  and anywhere inside a filled outline (filled pen strokes are outlines; per-subpath nonzero winding, since
  the round pen is one overlapping subpath per segment). Images still only hit on their frame.
- **Free eraser** (`Element::freeErase(prevpos, pos, radius)`): the eraser polygon was a *rectangle*
  reaching r past both ends, so its corners erased up to 1.41 r away diagonally; it is now
  `capsulePolygon()` (round ends, 16 edges per cap, vertices on the outline). It clips the stroke's
  centre line (pen points), so it is widened by the local half width (the widest pen segment within reach;
  `stroke-width`/2 for a stroked pen): the cut lands r + w/2 from the eraser's centre and the round cap
  left there ends flush with the eraser's edge. A flat-pen end is square, so it is left w/2 short of the
  eraser - the price of cutting the centre line rather than the outline.
- **Culling**: `ScribbleArea::freeErase()` pads its bbox cull by the stroke half width
  (`strokeHalfWidth()`), and `isNearSegment()` pads both rects, since `bounds()` may be the geometry
  alone and a tap or a horizontal line has a zero-area rect.

The ruled free eraser now uses this capsule too, clipped to the pointer's line band (below). Tested by
`ScribbleTest::eraserHitTest()` (both erasers, at the
real radius: crossing a 600-long two-point line in one move, touching only a wide line's edge, clear of the
edge, ink diagonally past the eraser's end, and where the free eraser's cut lands) and standalone by
`scribbletest/erasetest.cpp` (`runEraseTests()`). Against the old code the edge checks of both erasers,
the diagonal check of the free eraser and the cut position fail.

## One eraser radius: the size on the options row

`ScribbleArea::ERASER_RADIUS` (screen units, divided by `mZoom` for the page) is the radius of **every**
eraser mode and of its cursor; `MainWindow::setEraserWidth()` sets it through `setEraserRadius()` (presets
3/7/12, `ERASER_RADII`), which also rebuilds the SDL cursor. Before, that size reached only the free
erasers (`ERASEFREE_RADIUS`): the stroke and ruled erasers always hit at a fixed 7 (`ERASESTROKE_RADIUS`)
and the system cursor always showed 7, so at size 12 the stroke eraser missed ink under the ring's edge and
the free eraser cut ink outside it; the drawn cursor (`drawCursor` 2) showed the size while the stroke
eraser hit at 7. Path select keeps its own `PATHSELECT_RADIUS` (7).

**Qt host cursor**: `hostCursorKind()` returns the radius in the area's screen units (the units pointer
positions arrive in) and qthost `paneCursor()` divides by `gui->inputScale` to get Qt logical px, which
`SumiPane::makeRoundCursor()` draws at. It used to return `radius/unitsPerPx` (device px) straight through,
so on a 2x screen the eraser ring was twice the radius it erased at: ink under the ring's outer half was
"clearly passed through" and left.

## The ruled erasers: exact hit, then the line rule

The **default eraser is the ruled stroke eraser** (`MODE_ERASERULED`, `loadModes()`). History:

1. Until f65f7a2 it was a pure `RuledSelector` range: `overlapRuled()` over the x extremes the pointer had
   reached on its line, no radius. A stroke under 1.75 lines tall belonged to the line holding its **com**;
   a taller one to every line its ink crosses. So it never took the line above's descender (good), but it
   missed ink of its own line at the eraser's edge or on a tap, and it took ink of the line the pointer never
   came near (anywhere in the row between the extremes: "erases before it gets there").
2. f65f7a2 made it **sweep OR range**, the sweep being path select's capsule (`SweepHit`), and the sweep
   ignored both the line and `sameRulingOnly` - ink of the line above or below reaching under the eraser
   went too. That was the ruled regression; the range still erased outside the ring.
3. Now: **hit = `SweepHit` AND `inkBelongsToLines()`** (`RuledSelector::sweepOwns()`): the capsule decides
   what is touched, exactly as path select; of that, only ink belonging to one of the lines the capsule
   spans this event (the previous event's line to this one's) is taken, by the same rule `overlapRuled()`
   always used (com line under 1.75 lines tall, any ink in the lines for a taller stroke, an image by its
   top or bottom line) and only ink of the gesture's ruling (region or page). In the text there is **no
   ruled range** any more (`sweepTo()` calls `clearRange()`): it was what erased outside the ring. The left
   margin keeps the whole-line gesture (`setSweep()` then `selectRuled()`, stops and all). Blank paper has
   the invisible `BLANK_Y_RULING` lines every ruled tool assumes there (`test9`, ruled tools on an unruled
   page, depends on it).

The **ruled free eraser** (`freeEraseRuled(prevpos, pos, line0, line1)`) is the free eraser's capsule
(widened by the local half width, as above) clipped to the band of those lines (`clipToConvex()` in
`erasegeom`, `Element::freeErase(..., clipTo)`), skipping ink that `inkBelongsToLines()` gives another line;
pieces this gesture already cut are exempt. It used to clip the centre line against the whole row between
the x extremes, so it also cut where the pointer had not been, and it cut the line above's descender. Tape
goes whole when the eraser is on it (it used the band's middle). Images are never cut by it (as before).

What every behaviour of the eraser does now (checked against d475bca and fa04e1e~1):

| behaviour | before f65f7a2 | f65f7a2 | now |
|---|---|---|---|
| stroke vs partial (free) modes, Switch Back | yes | yes | unchanged |
| ruled: ink of the line above/below left | yes (com) | lost | restored (`inkBelongsToLines`) |
| ruled: other ruling's (region's) ink left | yes | lost for sweep hits | restored |
| ruled: hit = ink under the ring | no radius | sweep OR range | exact sweep only |
| ruled: whole lines from the left margin | yes | yes | yes (+ capsule hits) |
| ruled: `greedyRuledErase` off (contained) | in text | in text | margin gesture only |
| ruled free: only this line's band cut | row x range | row x range | capsule within band |
| locked/hidden layers untouched | `doSelect()`, `isEditable()` | same | same |
| highlighter | geometric hit | same | same (filled/stroked ink) |
| tape | whole, filled hit | same | same; ruled free by the capsule |
| shapes (stroked paths) | edge hit | same | same |
| images | stroke: frame; ruled: box on line | stroke: frame | ruled: frame hit on its top/bottom line |
| eraser size | free only | free only | every mode and the cursor |

Trade-off to know: a quick pass along a line no longer takes small ink the pointer never came within a
radius of (an i-dot above the path); with the range it did, and that is exactly the "erases before it gets
there" the range caused. Tested by `ScribbleTest::eraserEdgeTest()` (every eraser mode and path select, tap
and sweep at 0.95 and 1.05 r from the ink measured on the stroke's own geometry, thin/thick/pressure pens,
zoom 1 and 2, sizes 7 and 12) and `ruledEraseLineTest()` (line 5 erased along: its own stroke and a tall
stroke go, line 4's descender and line 6's ascender stay; both ruled erasers). Against d475bca (verified,
same tests built on the old `syncscribble/`) 53 edge checks fail - the stroke eraser and the ruled tap
"inside" at size 12, the ruled sweep and the ruled free tap/sweep "outside" at both sizes - plus all four
descender/ascender checks and the next-line case of `eraseLikeSelectTest()`. `test9_ref.html` (ruled
erase on an unruled page) gained 5 strokes: line 2's ink 12 units below the pass, which the range used to
take and the ring never reaches.

## Scratch-out: by length inside the hull

A scratch-out (`ScratchOutSelector` in `scribblearea.cpp`, held and lift) took an element when its **bbox
centre** lay inside the scratch-out's convex hull. A long stroke scratched over half its length (centre
outside) survived; a big stroke around the scratch-out (centre inside, no ink under it) was erased. Now the
measure is **the fraction of the element's flattened path length inside the hull**
(`ScribbleArea::scratchOutOverlap()`, `addLengthInside()` in `erasegeom.*`): the same flattened ink path
select tests (outline for a filled pen stroke including closing edges, centre line for a stroked path, a
group summed over its children, text by its box outline), cut at the hull's edges, each piece judged by
its midpoint. A path with no length (a tapped dot) is all in or all out by its point. The element is
erased when the fraction is **above `ScribbleArea::SCRATCHOUT_MIN_OVERLAP` (0.02)**; at or below it the
scratch-out only grazed it and it stays. Length, not point count, because pen points are dense in curves
and sparse on straight runs. Images are still never taken; locked/hidden layers are still kept out by
`doSelect()`.

Tested by `ScribbleTest::eraseLikeSelectTest()`: each ruled-eraser case runs path select and then the
ruled eraser with the same motion over the same ink and requires the same result (edge stop, tap, clear
pass) - except next-line ink, which path select takes and the ruled eraser must leave (the line rule
above) - then a lift scratch-out over a stroke wholly under it, a long line 15% under it, a
ring around it and a line it grazes (0.6%). Against the old code the next-line, edge-stop and tap checks
and the long-line and ring checks fail (verified). The length measure is checked standalone in `erasetest.cpp`.

# Element memory

Per-stroke state that ordinary ink never has lives in `Element::Extra` behind one pointer (`m_extra`):
the pending transform (+ `applyPending`), the pen point cache, `ShapeParams` and `RulingRegionParams`.
`Element` went from 328 to 88 bytes. `extra()` allocates it, `trimExtra()` frees it once everything in it
is default (an identity pending transform counts as default whatever `applyPending` says). Traps:

- **Never trim while holding a reference into it.** `applyTransform()` holds `Extra& ext` across
  `setShapeParams()`, `setRegionParams()`, `dropShape()` and `rebuildShapePath()`, so none of those trims;
  trimming happens in `commitTransform()`, `resetTransform()`, `scaleWidth()`, `releasePenPoints()`.
- **The pen point cache** (`toPenPoints()`, 40 B per centre-line point) is built by erasing and by scaling
  filled pens. It is needed while a gesture runs - mid-erase the path has several subpaths that
  `toPenPoints()` cannot pair up, and a live resize/reset round-trips through it - and used to be kept
  for good after any erase, resize or width change (an erased stroke's pieces held 2x their point memory).
  `releasePenPoints()` now drops it when the gesture or selection is over: erase pieces in
  `getEraseSubPaths()`, `Selection::clear()`/`deleteStrokes()`, and `commitTransform()`/`scaleWidth()`
  on an element no selection holds (undo, sync). It only drops a cache that `toPenPoints()` gives back from
  the path (within 1e-6; in practice ~3e-13): a round pen segment so thin that `addArc()` drew its cap as a
  line has no curve for `toPenPoints()` to find, and there the cache is the only true copy and stays.
  Consequence: an edit after a dropped cache starts from the path, so a saved coordinate can differ from
  the old build's in the last written digit where it sits on a rounding tie - exactly what the old build
  did after a reload. `clone()` still copies the cache.
- **`__comx`/`__comy`** are no longer kept in `node->attrs` when their place in the file is fixed by what
  follows them (`stripComAttrs()`: nothing but attributes `serializeAttr()` writes after them -
  `__rr*`, `__layer`, `__timestamp`, `__shape*` - at least one, none before). `serializeAttr()` then writes
  them from `m_com` through `SvgWriter::extraAttrs` just before the first of those, so files stay byte
  for byte the same; `m_comStripped` remembers this. Anything else keeps the old store-on-save path,
  since baseline order there depends on when the attributes were first appended. Code that reads
  `__comx` from a node after load must use `Element::com()` instead.

# Select touching

A toggle on the select options row (`ScribbleMode::selectTouching`, appended at the end of `toolModes`,
off by default) makes lasso, rect and ruled select take everything the selection area touches instead of only
what lies entirely inside it. Disabled while Path Select is the submode, which always selects by touch.
Rect uses the formerly unused `RECTSEL_ANY`, ruled the existing `SEL_OVERLAP` (what `greedyRuledErase` uses),
lasso a `touching` flag. Rect and lasso test the flattened outline (`flatOutline()`, since a curve's
control points lie outside it) segment by segment, not just its points: a straight stroke has no points in
its middle, so a small area across it would miss. The lasso's quick "no change" path stays valid, since the
lasso only changes inside the triangle it tests. Tested by `ScribbleTest::selectTouchingTest()`
(mutation-checked: dropping the segment tests fails it). The new string is untranslated.

# Simple lasso

Pref `simpleLasso` (default on; config dialog "User Interface" and the Selection Settings quick-settings
popup, `res_ui.cpp` / `mainwindow.cpp`). The live fill and live selection preview confused users mid-gesture, so
with it on `LassoSelector::simple` (set at press from `cfg->Bool("simpleLasso")`) makes the lasso draw only the
dotted trail (`drawBG`: no fill, no closing segment, dashes `{4,4}` in screen pixels via `NonScalingStroke`, the
selection `bgStroke` colour - blue on light paper, yellow on dark) and `addPoint()` skip `doSelect()`. The
selection is computed once on release by `finish()`, called from the `MODE_SELECTLASSO` release case before the
`count()` check. `finish()` must run: the quick "no change" path in `selectHit` trusts the stale live state, which
in simple mode is empty. Off keeps the old filled live preview. `bgStroke` is the existing selection colour
(`Selector` ctor), not a theme token - there is no token for it yet.

# Reflow (ruled insert space)

**Ruled insert space is one tool whose drag picks the direction** (`MODE_INSSPACEAUTO`, action
`actionRuled_Insert_Space`, "Ruled Insert Space", the ruled icon). History: the original combined tool moved
the text down a line whenever the pen drifted while pushing it right, and sideways while dragging it down
(first-day report), so it was split into **Insert Lines** (`MODE_INSSPACEDOWN`) and **Insert Space in Line**
(`MODE_INSSPACERIGHT`, commit 424d519). Two picks for one job was the next complaint, so they are merged
again, with a dead zone instead of a second tool (constants above `ruledInsSpaceEngage()` in
`scribblearea.cpp`, all in **screen units**, so the hand gets the same dead zone at any zoom):

- **Nothing moves until the pen is `INSSPACE_AXIS_START` (6) from the press.** The axis it is further
  along then engages: down = Insert Lines, right = Insert Space in Line.
- **The other axis is ignored until the drag along it exceeds both `INSSPACE_MINOR_MIN` (16) and
  `INSSPACE_MINOR_RATIO` (0.5) x the drag along the first** - roughly 27 degrees off the first axis. Then it
  engages and **stays engaged** for the rest of the gesture, and takes the whole drag along it at once (the
  text jumps to the pen rather than lagging by the threshold). So pushing text right across a rule never
  changes its line, dragging lines down with a wobble never pushes them sideways, and a deliberate diagonal
  does both. The ratio does most of the work: on a long drag the minor axis needs half the major's length,
  the 16 only matters for short ones.
- **The press zones need to know it is Down, which the press does not.** The press sets up as Right (the
  press's own line and x, which is what the combined tool did too); when Down engages first,
  `ruledInsSpaceEngage()` throws that selection away (nothing has moved yet) and reruns
  `ruledInsSpaceStart()` + `ruledInsSpaceSelect()` as Insert Lines from `insSpacePressFrame` (the frame
  before Skip Lines doubled it). That is why the press-time start and selection are functions now.
- Down first and then Right: a whole-line start (near a rule, in the margin) has nothing to push sideways
  (`insertSpaceX` is false), so it stays Insert Lines; a mid-line split also reflows, and erases like the
  combined tool (Insert Lines' own erase only applies while Right is not engaged).

`doMoveEvent()` cuts the drag to the engaged axes: not Down pins `line` to `initialLine`, not Right pins `lx`
to the press. `ldx` is taken from `insSpaceAppliedX`, the x last applied, so a late Right is not lost.
`MODE_INSSPACEDOWN`/`MODE_INSSPACERIGHT` (fixed axes) and `MODE_INSSPACERULED` (both, no dead zone) remain
for the tests and as internal starts; a config saved with any of the three loads as the one tool. All run
as the `MODE_INSSPACERULED` gesture (`doPressEvent()` swaps `currMode` before anything looks at it, so
selection, Skip Lines, region slop, erase and page growth are shared). Tested by
`ScribbleTest::insSpaceAxisTest()`: the fixed-axis diagonal, then the one tool's down-with-drift,
right-with-drift (across the rule below) and diagonal, and every press-zone check below runs through the
one tool. Mutation-checked: no dead zone (the combined tool) fails 9 checks, a minor axis that never engages
fails the diagonal. Verified in agent-display on lined paper (right with a drift across the rule, down with a
drift, diagonal). `ic_menu_insert_space_ruled_right.svg` is no longer used by the UI but is still embedded.
The help text and tooltip are new and untranslated.

Where wrapped words go and how far apart they sit are measured from the writing, not the page
(`Selection::measureReflowInk()`, once per gesture, from the ink before it moved):

- **Onto an empty line, wrapped words start where the text does** - the leftmost ink on the reflow's line
  and the line above (so an indented first line does not indent the rest of its paragraph), never left of
  the margin or a column stop, ignoring ink in the margin (bookmarks). It used to be margin + minWordGap,
  which on a dot grid (no margin) put words against the page edge, left of the text.
- **Onto a line with text, the gap is the writer's**: the median gap between words in the selection,
  clamped to [1.25 x minWordGap, one line height]. It used to be a fixed 1.25 x 0.3 x pitch - 11 units on
  a 30 unit grid, tighter than most handwriting.

Both apply to every paper; `test7`/`test11`/`test15` refs were regenerated for it (7-8 unit sideways
shifts). Tested by `ScribbleTest::reflowIndentTest()`, mutation-checked (reverting either fails it).
Not fixed: on dot paper, ink straddling a dot row is split between rows by centre of mass, which can
leave strokes out of a ruled selection and make reflow see text on an "empty" next line.

**Skip Lines** (a toggle on the insert space options row, `ScribbleMode::insSpaceSkipLines`, appended at
the end of `toolModes`; icon `ic_menu_toggle_skip_lines.svg`, the ruled icon with writing on the first and
third lines). For text written on every second line: the line pressed on is a text line, and so is every
second line from it. `skippedLineFrame()` (`selection.cpp`) gives the gesture a frame with the pitch doubled
and its origin on the top of the pressed line, so each "line" is a text line plus the blank line below it.
Nothing downstream changed: reflow wraps to the next text line, vertical steps are two lines (a step happens
when the pen reaches the next text line), stops and the indent's "line above" follow, and an underline in a
blank line stays with the text above it.

**The origin must not be above the pressed line.** It used to be half a line above (each "line" = text line
plus half the blank line either side). That is fine for a press on a text line, but the natural place to put
the pen to push text down is the blank line *between* two text lines, and then that half line is the lower
half of the text line above - where handwriting sitting on the rule has its centre (`calcCom`), so the line
above the press moved too (first-day report: "selects stuff in the line above as well"). With the origin on
the pressed line's top, nothing above the line you press on ever moves, wherever you press; a press on the
blank line pairs it with the text line below, which is the text you meant to move. Cost: a tall ascender
whose centre lies in the blank line above a pressed text line stays behind - press on the blank line above
instead. Pinned by the "pressed on a blank line" checks in `skippedLinesTest()` (fails against the old
origin; letters there sit on the rule, the zigzag letters of the other checks are centred high enough to
pass either way).
Only ruled insert space uses it (the toggle is disabled for vertical insert space); ruled select, ruled
erase and ruled move still step single lines.

**Dragged up, Skip Lines behaves as without it, in text lines** (fourth-day report: "removes the text
above but doesn't move up until far away, and the text is gone"). There was no separate code path - the
frame was the only difference, and one guard in `Selection::reflowStrokes()` read it wrongly: it refused any
move that put the first moved line above **line 0 of the gesture's frame**. For the page's ruling line 0 is
the page top, so the guard only stopped text leaving the page; in the doubled frame line 0 is the pressed
line itself, so every move up was refused - while the negative-space erase (which does not go through
reflow) still hid the text the line would land on, and deleted it on release. Only reflow starts were hit
(a mid-line press with text on its line, `insertSpaceX`); whole-line starts use `insertSpace()`, which has no
guard. The guard is now the frame's first whole line inside the page or region (`frameExtent(ruling).top`),
which is 0 for the page's ruling (unchanged) and the page top for any other frame. So the line follows the
pen a text line up as soon as the pen crosses into it, the text it covers is only hidden while dragging and
comes back when dragged down again, and a release up there deletes exactly what the normal tool would.
Pinned by the "dragged up" checks in `skippedLinesTest()` (toggle off and on; 3 of them fail against the old
guard).

**It is a toggle, not detected, on purpose.** Detection by counting strokes per line parity was built and
worked in tests, and was removed: when a guess misfires, text lands on the wrong line with no visible
reason, and a user would have to understand the heuristic to use the tool. (For the record, the stray ink
that reaches blank lines is underlines, not descenders - `calcCom` leans on a stroke's first point and top,
so descenders stay on their line.) Tested by `ScribbleTest::skippedLinesTest()`, mutation-checked: ignoring
the toggle and forcing it on each fail it.

**Insert Lines has three press zones** (second-day report; `insertLinesStart()` in `rulingregion.cpp`,
applied in `ruledInsSpaceStart()`). "Insert Lines" is now the one tool once its drag engages Down first
(see above); `MODE_INSSPACEDOWN` is the same start with the axis fixed. A drag that engages Right first, and
the internal combined `MODE_INSSPACERULED`, still take the press's own line and x. Lines are the gesture's
frame (`rulingAt()`, so a Paper Patch's pitch and tilt), at single pitch even with Skip Lines:

- **Within `INSERT_LINES_SNAP` (1/8) of a line height of a rule line**, on either side of it: that rule's
  own text - the WHOLE line *above* the rule, where handwriting sitting on it is - and everything under it
  moves, whatever x the pen is at. Only when the line above holds no ink (as the gesture would select it:
  its ruling, the pen's column) is it the whole line *below* the rule instead.
- **Otherwise (mid-line)**: the line splits at the pen. Its part right of the pen, and everything below, moves.

**Root cause of the third-day report** ("near rule A it takes the whole line below and nothing above; near
rule B, with no text below, it does nothing"): the zone used to always pick the band *below* the rule
(`{rule, true}`). Bands are `[k*yr, (k+1)*yr)` and handwriting sits on the rule at the band's bottom, so
the text "on" rule B is band B-1. Pressing at B therefore moved the empty band under the text (nothing
visible), and pressing at A skipped the text written on A. The zone itself was fine; the side was wrong.
The blank-above fallback keeps the old result where it was right: the rule over a paragraph (blank line
above) still moves that paragraph, Skip Lines text is moved from either rule around it, and a drag up from
the rule under a blank line deletes that blank line rather than the text above it.

This is ONE rule, `insertLinesStart(localY, yr, lineHasInk)`, with no Skip Lines special case; the only look
at the ink is "is the line above the rule blank" (`lineHasInk`, a probe `RuledSelector` in
`ruledInsSpaceStart()`). It
used to treat a mid-line press on a blank line with Skip Lines as a whole-line press and the zone was 0.2, so
the same press gave a different selection with the toggle on; do not reintroduce a parameter for it. Skip
Lines only changes the *frame* the gesture then runs in (doubled pitch from the chosen line's top), i.e. the
step size, not what is picked. Known residue: in that doubled frame a mid-line split of a band still covers
two bands (the pressed one and the next), and the column-stop line above the block is a double line.

A whole-line start is `insSpaceSelX = MIN_DIM`, like a press in the margin: no sideways move, no reflow,
and column stops only as described under "A vertical line is a boundary" below. For a split,
`insSpaceSelLine`/`insSpaceSelX` are the press. Steps are still counted from the line under the pen, so a
press just above a rule moves the block one line as soon as the pen crosses that rule. With Skip Lines the
doubled frame starts at the chosen line's top (`skippedLineFrame(frame, line)`). For a snapped press that
can put the pen on line -1 of that frame, which is fine for the same reason.

**Rejoining a split** is Insert Lines dragged back up. The negative-space erase used to start on the target
line at the pen's x. So a press left of the split-off rest, which is where the pen naturally goes, ate the
end of the line it was rejoining. For a split, Insert Lines now starts that erase at the left edge of the
moved text's first line (`insSpaceEraseX`, never left of the pen; MAX_DIM if that line is empty). It erases
only what the moved text lands on, and the line being rejoined ends left of the split, so the rejoin is
clean wherever the pen goes down. Whole-line starts and margin presses keep the full-line erase, because
dragging a block up over lines is how lines get deleted. Column stops are still found from the pen
(`findStops()` is called explicitly before `selectRuled()`, which would otherwise use the erase's start).
Each gesture is one undo step. Insert Space in Line pulled back left rejoins as it always has.

The third-day fix is pinned by `regiontest` (rule's own text above, blank-above fallback; the old
below-only rule fails 5 checks) and by the "rule A / rule B" checks in `insSpaceAxisTest()` (text on A and
B, press 0.1 line either side of each; the old rule fails all 4).
Tested standalone by `regiontest` (the zones, now incl. exactly 1/8 and just past it; with the zones removed, 5 checks fail) and in-app by the end of
`ScribbleTest::insSpaceAxisTest()`: near-rule block, split then rejoin without erasing, and the near-rule whole line / past-1/8 split
run with Skip Lines off and on (identical results, both sides of the rule). With the press zones and the erase change reverted, 4 checks fail. Verified
in agent-display on lined paper: near-rule block, mid-line split, rejoin from left of the rest, and one
Ctrl+Z back to the split.

**A vertical line is a boundary for Insert Lines** (two columns, a cue column, a divider). The mid-line
split always had this: it selects like ruled select, whose column stops (`RuledSelector::findStops()`,
`columnDetectMode`) end each line at the nearest tall stroke left and right of the pen. The whole-line
starts (near a rule, Skip Lines on a blank line) used `COL_NONE`, so a press near a rule moved both sides.
Now Insert Lines finds stops for those too, from the pen's x (`insSpaceColX`) and the line *above* the
moved block (`insSpaceSelLine - 1`), before `selectRuledAfter()`; `findStops()` runs once, so the
selector's own call then does nothing. Using the line above means a vertical line has to cross the rule
being opened to count: one that starts on the moved line (under a heading, say) is not in the way and
moves with the block. The negative-space erase of a drag back up uses the same stops, so it does not eat
the other column. A press in the page margin still moves whole lines across every column (`findStops()`
stands down left of the margin), and Insert Space in Line and the combined tool are unchanged.

The line itself **stays**: it is not selected (it reaches above the moved block) and is not stretched.
Stretching would rewrite the user's stroke, and the side that did not move still needs it where it is.
Below the line's end the stops stop (`findStops()` clears every line after the first without one), so
everything there moves with the column, as it would have to - the column pushed down runs into it. The
cost is a gap of the inserted height between the line's end and the moved text below; extend the line if
it matters. Not handled: dragged up past the vertical line's top, the erase is full width on the lines
above it (those lines have no stops), and plain Insert Space (`MODE_INSSPACEVERT`, a rect selection)
ignores vertical lines entirely.

Tested by the "vertical line" checks at the end of `ScribbleTest::insSpaceAxisTest()`: left side moves,
right side and the line stay, text below the line's end moves, a drag back up erases nothing on the
right, a press right of the line moves only the right, and a line starting on the moved line moves with
it. Mutation-checked: without the whole-line stops 2 checks fail; with them but the erase still finding
stops the old way, 2 fail (one is the erase check). Verified in agent-display on lined paper.

# Separators (vertical, diagonal, horizontal)

Every ruled tool asks one place where a column ends: `RuledSelector::findStops()` (`selection.cpp`), which
ruled select, ruled erase, Insert Lines / Insert Space in Line (and their reflow), the negative-space erase
and Resize Handwriting all go through. Fix separator behaviour there, not per tool.

**A separator has a shape, not one x per line.** `findStops()` used to keep only `lstops`/`rstops`, each
line's extreme: for a diagonal, its least x over the band (a "/" at the band's bottom). So writing beside a
diagonal's upper end on a "/", on the correct side, had its box right of that x and was left out of a ruled
selection ("cuts off as soon as it touches the line"), reflow wrapped it too early, and smart scale, which
had no stops at all, ran grown text across it. Now each line also has a `StopEdge` per side
(`ledges`/`redges`): the separator's flattened outline clipped to the band plus half a line either side
(so ink reaching a little out of its band is judged where the separator really is) and split at the pen's
x, and `StopEdge::over(y0, y1)` gives its x over any height range (`inner` = nearest the column, else the
farthest). A box-only barrier (an image) is `flat`, one x for the band. `lstops`/`rstops` stay, now set
from the edges, for code that wants one x per line (wrap start, indent, drawing the selection).

- **Ruled select / erase** (`containedRuled()`/`overlapRuled()`, `betweenStops()`): box against the stop
  over the box's own height first; only if that fails beside a shaped stop, the ink point by point against
  the separator's x at each point's height. Tall strokes were already tested per point; they now use the x
  at the point's height too. `RuledRange` carries the edges per range line (`ledges`/`redges`); the first
  line's x0 and the last line's x1 are folded into `flat`.
- **Reflow** (`reflowStrokes()`): a stroke overflows if its box passes the right stop at its own heights,
  and, beside a shaped stop, if a point of its ink (where the reflow has moved it so far: path + scratch,
  mirroring `localElementBBox()`) is within half a word gap of the separator at that height. A wrapped
  word starts right of a left separator where it will sit on the next line.
- **Resize Handwriting** (`smartScaleStart()`): stops are found from the selection's first word (centre of
  its first stroke) on its first line, and copied into the gesture with every stroke's flattened ink.
  `SmartScaleParams::bounds` asks, per word, scale and line, the range its left edge may take so all of its
  scaled ink is between the separators (`smartScaleLayout()` wraps on it and starts a line at its minimum).
  Each word keeps the slack it already had (ink the writer put across a line), so scale 1 is still
  identity. Later content is now a `RuledSelector` (`selectRuled()` after `findStops()`), so only the
  text's column moves, and a separator through the selection's lines no longer counts as blocking ink.

**A horizontal line along a rule is the end of the page** for every reflow tool
(`RuledSelector::findSectionEnd()`, called from `selectRuledAfter()` and by smart scale for its later
content). A separator is a path no taller than 0.35 lines, its middle within 0.3 lines of a rule, at least 3
lines long and across at least half of its column (the stops on the line above it, else margin to page
edge); the first such rule below the start line ends the range, and the line itself is never selected
(`sectionEnd`, its centre can sit just inside the last line). So Insert Lines moves the column's lines down
to it and leaves it and everything under it; with a vertical separator the column test means a horizontal
line under one column ends only that column. Pref `separatorEndsReflow` (Ruled Tools, also in the Insert
Space settings button), on by default, read into the static `RuledSelector::separatorEndsSection` by
`ScribbleArea::loadConfig()` - which a new document reruns, so a test must set the flag after `newDocument()`.
A heading's long underline counts as one; turn the pref off if that bites.

Not handled: text pushed down past the separator (Insert Lines, a reflow wrapping onto it, grown smart-scale
text) overlaps it and what is below, exactly as text pushed past the page end would - the separator does not
move out of the way. Plain Insert Space (`MODE_INSSPACEVERT`) and ruled select ignore horizontal separators.
The selection background (`RuledSelector::drawBG()`) still draws one x per line. A word judged by its points
uses the stroke's centre line for stroked paths (Line shapes), the outline for pen strokes.

Tested by `ScribbleTest::separatorTest()`: ruled select beside a shallow "/" takes slanted writing whose box
crosses the line's band minimum (both lines) and not the word beyond; reflow keeps such a word on its line
after a 1 unit push and wraps it clear of the line when pushed past; Insert Lines above a horizontal line
leaves the line and the text below (and moves everything with the pref off); an underline is not a
separator; Resize Handwriting grown 1.2 beside a "/" keeps every box left of it and moves only its own column
below. Against the old code 6 of these fail (both select checks, both horizontal-line checks, grown text
crossing, the other column moving); the reflow check fails with the overflow test put back to the band
extreme. `smartscaletest` covers `bounds` standalone (ignoring it fails 3). Verified in agent-display (Debug,
lined paper): Insert Lines above a long line along a rule moved the two lines above it, the line and the
word under it stayed.

# Marker: vivid colour and alpha

The marker used to read as a pale wash. Now: alpha **165** (was 127 for the default pen, 97 for a themed
family's `hl`), and a themed swatch's highlighter colour is its family's `hl` with the chroma cap lifted
from 0.13 to **0.19** (OKLCH, same hue and lightness, still clamped to the gamut, scaled by the recipe's
`vividness`). The unthemed default pen colour went from (255,127,255) to (255,64,224) - the old RGB was
itself pale, so alpha alone could not make it vivid.

- **`cusp-walk-1` is not touched** (frozen). The boost lives in `vividMarker()` (`markercolor.h`) /
  `PenToolbar::toolColor()`, so it is a property of the pen colour, not of the palette.
- **The theme's snap must leave the vivid colours alone.** `PenToolbar::updateColor()` snaps every pen
  colour to the nearest palette member (the reluctance, COLORS_SPEC.md §6.1), and every swatch tap goes
  through it. A vivid marker colour is off the palette by design, so it was snapped back to the nearest
  `hl`/base: the pen no longer equalled `toolColor(swatch)`, so `updateSelected()` drew no ring and
  `selectColor()`'s second tap (open the editor) never fired, while the colour still drew (the snapped,
  paler one). It hit every family whose `hl` the boost actually changes - 240 of 288 swatches across the
  shipped themes, light and dark - hence "some highlighter colours". `snapThemedPenColor()` treats each
  family's vivid marker colour as a member for the marker (compared without alpha, as `Palette::indexOf()`
  does). Tested by `testMarkerSwatchesKeptBySnap()` in `scribbletest/colortest.cpp` (standalone, no GL);
  without the exemption it fails with 240 of 288 moved. Verified in agent-display: all five marker swatches
  ring, and a second tap opens the editor.
- **Existing strokes keep their colour**: a stroke stores its own RGBA, and nothing rewrites documents.
  Only strokes drawn from now on use the new values. A saved config's marker pen keeps its old alpha until
  a swatch is picked again.
- Legibility: the marker is `DRAW_UNDER`, so ink on the same layer is painted over it; more alpha does not
  hide text. Night mode is a render-time `ColorMap` (see night-mode.md) and maps whatever colour is stored.
- Verified in agent-display (Debug build) with a marker stroke over a pen line on lined paper: clearly
  saturated pink, line fully visible. Themed variants were not screenshotted.

# Interaction fast paths (selection drag, ruled erase)

- **Dragging a selection shifts cached bounds instead of recomputing them.** `Element::applyTransform()` with a
  pure translate on a path whose pending transform is itself a pure deferred translate (or none) moves
  `node->m_cachedBounds` by the offset after `invalidate()`. The node stays `BOUNDS_DIRTY` and the parents'
  bounds are cleared, so the dirty rect still unites old and new. This is exact because `Element::applyStyle()`
  applies the pending transform in root space, which is the space bounds are cached in. It is not exact for
  scale, rotation, crops, groups, regions or a pending transform the painter does not apply, so those keep the
  full invalidate. Without it a drag recomputed every moved stroke's styled bounds once per input event (63%
  of a full page drag). Shifted and recomputed boxes can differ by about 1E-6 from rounding. The commit on
  release recomputes them. A Debug build must not keep the shifted box: usvg's `DEBUG_CACHED_BOUNDS` compares
  it exactly and aborts (this broke `--test` in test7), so there the shift is only checked within a tolerance
  and the recomputed box is cached (tests.md).
- **Ruled select/erase culls before testing.** `Selection::doSelect()` asks `Selector::cannotHit()` before
  the layer check and `selectHit()`. `RuledSelector::cannotHit()` rejects an element only if its frame box
  misses the range's rows padded by a quarter line plus 1, *and* its com is outside them too. Small strokes
  are decided by com, which grouping can move outside the box. Groups are never culled. In a tilted frame the
  pad also gets half the stroke width (`localElementBBox()` pads the path's own box). Changing
  `containedRuled()`/`overlapRuled()` so that a hit no longer needs one of those means changing the cull too.
  `ScribbleTest::interactCullTest()` compares against testing every element (`Selector::cullEnabled = false`).
  `freeEraseRuled()` likewise does its rect test before `isEditable()`/`regionAt()`. `Page::regionAt()` no
  longer builds the `regions()` vector on every call.
- **The stroke eraser culls before the layer check, the same way.** `PathSelector::cannotHit()` is
  `isNearSegment()`'s own first test - bounds padded by the half width + 1 against the capsule's box - on
  the same values, so it is exact by construction: the stroke color decides whether there is a half width at
  all (filled pen outlines have none, so they cost one attribute lookup), and a stroked path's
  `totalTransform()` is the parent's, fetched once per `selectPath()`, times its own transform, which is how
  `totalTransform()` computes it (bit-identical). Changing that first test in `isNearSegment()` means
  changing `cannotHit()` with it. `interactCullTest()` compares both on 500 strokes (wide, transformed,
  filled, non-scaling under a scale - only those need the half width pad) and fails with a pad of 1.

# Stroke rendering fast paths (nanovg)

Pan and scroll frames are almost all path submission and flattening, so the per-point path is trimmed.
Each of these must stay **pixel-identical** (checked by screenshot AE=0 on GL and `--glRender=0`):

- `Painter::drawPath` hands each run of MoveTo/LineTo to `nvgPolylined()` (one call per run, not one
  `nvgLineTo` per point). It must round each double to float *before* transforming, use the same
  `x*t[0] + y*t[2] + t[4]` expression as `nvgTransformPoint`, and leave `commandx/y` at the last
  untransformed point, exactly as `nvg__appendCommands` does.
- `nvg__flattenPaths` handles a run of LINETOs inline (same `distTol` duplicate-point test as
  `nvg__addPoint`); `nvg__expandFill` computes the fill bounds while writing the segments, so `nvgFill`
  skips `nvg__calcBounds` (strokes still use it - their bounds come from the expanded stroke vertices).
- A selected pen stroke (STROKEDRAW_SEL, a filled path) used to be submitted and flattened twice: the
  coloured outline in `Element::applyStyle`, then the white fill in `SvgPainter::_draw`. Now applyStyle
  sets the white fill plus `Painter::setStrokeUnderFill(true)` and `_draw`'s single `drawPath` strokes
  first, then fills the same flattened path (`nvgStroke` restores the path cache). `strokeOpacity` is set
  to 1 so `_draw` takes its one-pass branch at the opacity the old outline used. Paths with a dash
  array or a fill/stroke paint server keep the old two-pass code.
- vtex: when a flush's edges fit in one layer, the edge texture is specified with only the rows holding
  edges (height < 256) instead of a whole 1 MB layer. It is still re-specified *with its data* every
  flush. Allocating once and updating with `glTexSubImage3D` (in place, or after orphaning with a NULL
  `glTexImage3D`) cut the Ir but made Move Selection ~2x and pan ~16% slower in wall and CPU time on
  NVIDIA (driver sync / clear) - measured, don't redo it. The per-call `type`/`nedges`/`offset` uniforms
  are set only when they change.

## Image handles (scale only, no crop)

A selection that is exactly one image (`RectSelector::singleImage`, set in `shrink()`) has no crop handles any
more (`MODE_CROPSEL`, `MODEMOD_CROPSEL`, `cropHandleHit`, the red dots and the "Drag red handles to crop" tip
are gone; cropping moves to a dialog). Instead:

- The four **side handles** scale one axis only (`sideHandleHit()` returns the opposite edge with NaN on the
  untouched axis; `selectionHit()` fills the NaN from the selection centre and sets `scaleAxis`, and
  `moveEvent` forces the other factor to 1). They run through `MODE_SCALESEL`, so a drag is one undo step like
  any scale.
- All four **corners** keep the aspect ratio (`scaleLockRatio` forced on for a lone image; other selections
  still scale freely except the bottom right corner).
- Side handles are drawn as short round-capped bars along the edge in `bgStroke` (the selection's themed
  colour), not as dots in a fixed colour, so they do not read as crop handles.
- Known limit: handles act in page axes, so a rotated image scaled from a side shears, as free corner scaling
  of any rotated selection already did.

# Spin boxes (`SpinBox`, ugui `widgets.cpp`)

Every numeric field in the app is a `createTextSpinBox()`; the fixes live in the shared widget.

- **The - / + buttons are their own container** (`.spinbox_buttons` in `theme.cpp`: `--button` fill,
  `--button-radius`, 8 from the field), beside a field that is only the text (`.spinbox_field`). Both
  used to sit in one box whose focusable widget was the SpinBox, so a press on a button was a press
  on the field: it took focus and the soft keyboard came up (on iPad the popup then went with it).
  `Widget::noFocusOnPress` now makes `SvgGui::setFocused(.., REASON_PRESSED)` stop at the button, the
  container and the buttons themselves; focus stays wherever it was. An earlier fix (a FOCUS_GAINED
  veto inside `SpinBox`) failed inside popups; do not bring it back.
- **Scrubbing**: a press on the *unfocused* field is held back (`SCRUB_PENDING`). A horizontal move
  past 8 units starts a scrub (right = `onStep(1)`, left = `onStep(-1)` per 10 units, from where
  the drag began); it never focuses the text or opens the keyboard. A tap (no such move) replays the
  held press to the text, so tapping still focuses and edits exactly as before. A vertical move
  drops the press. A focused field (being typed in) takes presses straight to the text, so
  cursor placement and mouse selection work. `SvgGui::dragGrabWidget` routes the drag's motion/up to
  the box even once the pointer leaves it inside an auto-close popup (whose pressed widget is the
  popup). Scrubbing steps through `onStep`, so it uses the same context step as the buttons.
- **One undo step per scrub**: `onScrubBegin`/`onScrubEnd` -> `PenToolbar::trackScrub()` sets
  `changesSinceFocused` to 0 and back to -1, so the first change makes the undo item and the rest
  replace it (`UNDO_PREV`), as for one focus. Button taps stay one undo step each.
- **Display scale**: `SpinBox::setDisplay(scale, format)` shows `value * scale` and divides typed
  text by it; the value is never rounded or rescaled. The relative width shows a percent of a
  line height (`RELATIVE_WIDTH_PERCENT` = 100, "%.3g%%"), 3 not 0.03; typing "5" or "5%" gives 0.05.
  A step is whole percents divided by 100 (`round(value*100) + n` / 100), not `value + 0.01`, so no
  drift: 0.03 stays the literal 0.03 and a width of 0.0311 snaps to a whole percent on its first step.
  Absolute widths still step through `PEN_WIDTHS` (0.1, 0.25, 0.5, ... not a fixed 0.02).
- **Field width**: the minimum width belongs to the *field* (`.min-width-rect` inside `.spinbox_field`,
  default 96, `createTextSpinBox`'s `minwidth` argument sets it), not the whole control, so the -/+ container
  never eats into it; the field takes whatever width the row gives the control. The popups no longer pass a
  `minwidth` of 120 (that was the total, which left ~50 for "100%").
- **The standard slider** (ugui `#slider`, `createSlider()`): the rounded bar and caret that the ruling region
  panel and crop bar used to build themselves (those two now call `createSlider()`). Colors are theme
  tokens in `theme.cpp`, scoped to `.slider-plain` so the gradient color sliders keep their own fills:
  bar `--button`, caret `--text`, caret gap `--dark` (the popup/panel surface). The crop bar overrides the
  three with its floating-bar tokens (`.imagecrop-bar` in `screenshot.cpp`). `PenToolbar::stylesheet` is gone.
- Not verified here: the iPad behaviour (keyboard/popup). The cause of the popup closing was not
  found in the code; the fix removes the trigger (the button tap no longer starts text input).

# Ephemeral pen fades out

An ephemeral stroke is never added to the page (no document edit, no undo item). It used to be deleted at
pen up; now `ScribbleArea::fadeEphemeral()` (scribblearea.cpp, near `flashPageTags`) keeps it in
`fadeStrokes` and `drawScreen()` paints those with `painter->setOpacity(ephemeralAlpha())`, after the
in-progress stroke. They are an overlay like the stroke itself, so they are not part of the canvas layer
(canvas-layer.md); the fade only has to dirty the strokes' bboxes (`dirtyEphemeral()`) and `reqRepaint()` each
timer tick (16 ms).

- Pen up: every stroke in the list fades together, 800 ms smoothstep, clock `fadeStart` (time based, so
  frame rate does not change the length). Another lift restarts the clock for all of them.
- Pen down with an ephemeral pen (`reviveEphemeral()`): timer cancelled, alpha back to 1, strokes stay
  until the next lift. Not a per-stroke timer, so strokes drawn quickly in a row fade as one.
- Overlapping strokes each take the alpha (no group layer), so overlaps are slightly denser while fading.
- Known limits: the list lives on the `ScribbleArea` that drew it, so a second view of the same document shows
  the stroke vanish at the lift; strokes are in one page's coordinates, so lifting on another page clears
  the earlier ones; the timer has no owning widget (like `flashTimer`).

# Selection across undo

`ScribbleDoc::doUndoRedo()` no longer just clears the selection. Each view's `holdSelection()` records the
selected elements (and their page) first; the selection is cleared as before (resetting transforms), the step
runs, and `restoreSelection()` rebuilds a rect-selector selection from the held elements that are still
children of that page, then `uiChanged(SelChange)` so the selection bbox and the Qt popup follow. An element the
step removed (undoing its creation) or replaced (a property edit swaps the element) drops out; if none remain
the selection stays cleared. Only pointers are compared until an element is found among the page's children -
a removed one may already be freed. Region and passive selections, page selection, and a selection on another
page than the current one still clear. Sync's `undoRedoUpdate()` path is untouched. Tested by
`ScribbleTest::undoSelectionTest()` (unrelated undo keeps it, redo keeps it, the removed stroke drops out, undoing
the selected stroke's creation clears).
