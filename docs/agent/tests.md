# Tests in detail

The document-scan math is tested in `scribbletest/scantest.cpp`. Unlike the rest of `scribbletest` it
needs neither GL nor a document, so it also builds and runs standalone - see the command in that file's
header (it needs `-DNDEBUG`, or `geom.cpp`'s `ASSERT` pulls in `platform_assert` from the application).
`ScribbleTest::runAll()` calls `runScanTests()` and counts its failures in the result string and exit
code. The dialog itself has no automated coverage. Quad detection is checked twice: on plain bright-quad
images (`testQuadDetect()`) and on procedurally drawn realistic photos (`testQuadDetectRealistic()` -
clutter, shadows, low-contrast desks, noise, JPEG), the latter added because the plain images passed
while detection failed on real iPad photos. The old outermost-line detector fails 5 of the realistic
checks; see [document-scanning.md](document-scanning.md) for the tuning env vars. Scenes added in Dec 2026:
a finger over the page's edge, and a desk the color of the paper. `testQuadDetectPrecision()` pins the
full resolution corner refit: the old detector is 0.39 px off and the new one 0.06 px, against a 0.25 px
tolerance. The enhancement checks pin the Dec 2026 rework, and each one was run against the old code:
9 checks fail there. They cover:
- paper beside a hard shadow edge;
- a highlighter kept yellow;
- a dark printed area kept dark;
- paper noise to white;
- a blank page staying white;
- sharpening;
- highlighter not turning black in mono;
- the precision check above.

The checks for lamp cast, pencil and red pen in mono, and stroke width pass on the old code too. They are
guards, not regression tests.

The ruling-region geometry, music staves included (band of 5 lines, phase, sanitize, clipping, tilt), spacing
changes keeping the red handle's phase (`setPitchesAbout`) and the coordinate system's ticks and numbers
(step of 2 cells, y up, clipping; each mutation-checked), is
tested the same way in `scribbletest/regiontest.cpp` (`runRegionTests()`; command in its header).

The Qt UI's Material color roles (the 2025 spec port against values from Google's TypeScript, and contrast) are
in `scribbletest/materialcolortest.cpp` (standalone only; command in its header) - see
[material-colors.md](material-colors.md#tests). `scribbletest/canvasbackgroundtest.sh` checks, on the agent
display, that the Qt host's canvas background follows the theme.

The crop dialog's shape math (rounded outlines, the nonzero coverage mask, the `__crop` format) is in
`scribbletest/cropshapetest.cpp` (`runCropShapeTests()`, standalone; command in its header), and
`ScribbleTest::imageCropTest()` covers the kept original through save and load and Edit Image as one undo
step - see [screenshot.md](screenshot.md#tests).

The eraser geometry (segment distance, capsule against a path's segments / stroke width / filled inside,
the capsule polygon's round ends) is tested the same way in `scribbletest/erasetest.cpp`
(`runEraseTests()`; command in its header); both erasers end to end in `ScribbleTest::eraserHitTest()`, the ruled eraser against path select and the
scratch-out's length measure in `ScribbleTest::eraseLikeSelectTest()`, every eraser mode's hit at the ink's
edge (0.95 / 1.05 r, thin, thick and pressure pens, two zooms, two eraser sizes, path select alongside) in
`ScribbleTest::eraserEdgeTest()` and the ruled erasers' line rule in `ScribbleTest::ruledEraseLineTest()` -
see [pen-and-tools.md](pen-and-tools.md#eraser-hit-test-stroke-and-free-eraser).

The smart scale layout ([smart-scale.md](smart-scale.md)) is tested the same way in
`scribbletest/smartscaletest.cpp` (`runSmartScaleTests()`; command in its header); the gesture end to end
(one undo step, later content pulled up) in `ScribbleTest::smartScaleTest()`.

Separators ([pen-and-tools.md](pen-and-tools.md#separators-vertical-diagonal-horizontal)): ruled select,
reflow, Insert Lines and Resize Handwriting beside a diagonal or above a horizontal line, in
`ScribbleTest::separatorTest()`; `params.bounds` of the layout standalone in `smartscaletest`.

Pen-up stroke simplification ([stroke-input.md](stroke-input.md)): `scribbletest/simplifytest.cpp`
(`runSimplifyTests()`; command in its header) for the geometry, `ScribbleTest::strokeSimplifyTest()` for
every pen kind through the real builders and pen-up path. `--simplifybenchtest` (`simplifybench.cpp`,
env `SUMI_SIMPLIFY_IN/OUT/FIRST/PAGES/SPACING/JITTER/LATTICE/PEN`) is a measurement, not a test: it
replays a notebook copy through the curve fit and saves it once per preset for size and render comparison.

The shape math is tested the same way in `scribbletest/shapetest.cpp` (`runShapeTests()`), which likewise
builds and runs standalone - see the command in that file's header. On top of it,
two checks that do need the application, both running after the `testN` loop and reporting through the
unit-check count, so neither needs a reference file:

- `ScribbleTest::shapeRoundTripTest()` - the spec's step-1 gate. Drives input events to draw a box,
  saves, reloads, resizes and then changes a parameter, checking the shape does not snap back to its
  pre-resize size.
- `ScribbleTest::shapeInterruptTest()` - interrupting a shape gesture (pen button down mid-drag, or a
  right-click between polyline taps) must leave neither an orphaned live element nor an element pointing
  at an orphaned `Selection`. Both failure modes look the same to the user: a shape that is drawn but
  belongs to nothing, so it cannot be selected, erased or deleted. It also pins the *positive* half:
  a shape the user deliberately finished must come back selected with handles, since the fix for the
  orphan bug made `finishShape()` default to not selecting and could otherwise silence those paths too.
- `ScribbleTest::shapeTapEditTest()` - with touch panning (a pen in use), a finger tap on a shape selects
  it with handles and keeps the tool, a tap on handwriting or empty page selects nothing / clears, the
  first shape-tool drag outside a selection only deselects, a pen tap selects nothing, and the two finger
  tap still undoes. See shapes.md, "Into and out of edit mode".

The palette math is tested the same way again in `scribbletest/colortest.cpp` (`runColorTests()`), also
standalone-buildable - see the command in its header. `./colortest --dump` prints the golden table in the
form pasted into `colortest_golden.inc`, which is only ever correct to do while a generator has never
shipped. Its checks are the generator freeze, the legibility invariant over ~1700 generated inks, sRGB
gamut, determinism, snap idempotence, `matchReference` injectivity, unknown-generator fallback, and the
OKLCh measurements `COLORS_SPEC.md` argues from (the Schuler palette, and yellow being 1.1:1 at its
cusp) - so if the spec and the code ever diverge, the tests say so.

The marker offset math and its flags storage are in `scribbletest/markeroffsettest.cpp` (`runMarkerOffsetTests()`,
standalone; see [pen-and-tools.md](pen-and-tools.md#marker-centre-on-line)).

The thickness preset lists ([pen-and-tools.md](pen-and-tools.md#relative-pen-width)) are tested in
`scribbletest/widthpresettest.cpp` (`runWidthPresetTests()`), standalone-buildable - see the command in its
header. Its checks are the `rel:`/`abs:` round trip (and a legacy list reading as unit-unknown), a relative
preset read and written in document units for a selection, conversion both ways, and `normalize()`:
clamping into the spinbox limits, refilling two presets to three, dropping a fourth, replacing NaN.
Mutation-checked: storing a selection's width raw, returning presets raw, no clamp, no refill, no
truncation, the old `%.3f` format and dropping the prefix each fail it. `ScribbleTest::penWidthPresetTest()`
drives the real `PenToolbar`: a relative pen's preset applied to a selected 3.2 unit stroke, a width
edited in the selection's preset editor going to the selection and leaving the pen's presets bit-identical
(it used to redefine the preset), and a 144 line height pen clamped by
`loadModes()`. Its toolbar checks fail three ways against the pre-fix toolbar, and the load check fails
with the clamp removed.

`ScribbleTest::penToolbarRefreshTest()` pins `PenToolbar::setPen()`'s early return (pen-and-tools.md,
"Pen toolbar refresh"): two equal pens with garbage written into their padding compare equal (fails
against the old `memcmp`; the garbage has to be written after construction, since -O2 merges the member
stores and zeroes the padding, which made a first version pass either way), a refresh with an unchanged
pen leaves the color box alone, a new color reaches it, and a recolored page reaches the width display with
the pen unchanged (fails with the `ShownContext` check removed from the early return).

`ScribbleTest::penPersistTest()` (pen-storage.md): swatches, the pen's colour and the selection ring across
a tab switch to another theme, in memory and freshly loaded, for the pen and the marker; then 300
pseudo-random steps that must leave every draw tool's width and presets bit-identical; then 1200 steps with
a relative pen (3-7%) and real ink in the active document, on the page and in a Paper Patch, selected and
width-edited from the row and the selection popup, undone, deselected, Switch Back, rulings, restarts. **It, and the key
checks in `penWidthWriteTest()`, must use `app->scribbleMode`**: `--test` builds `ScribbleTest(path)`, whose
`scribbleMode` is the test document's own, not the app's - the key checks read that one and failed on every
run. Mutation-checked: 6 digit `writePen()`, no toggle pair, no `followPalette()`, no `syncPalette()`, the
custom editor without `toolColor()` each fail it.

The relative-width reference for a selection (`selectionLineHeight()`: patch pitch, plurality across regions, tie to earliest stroke) is pinned in `scribbletest/regiontest.cpp`; mutation-checked by returning the fallback.

The page tag summary and the tag index's document cache are tested in `scribbletest/pagetagtest.cpp`
(`runPageTagTests()`), standalone-buildable - see the command in its header. Its checks are the
`pagetags` round trip (a title holding every separator and XML character), that the stored form needs no
XML escaping, malformed and tagless records, and that the index keeps a DOC line whose last fields are
empty (the getline split dropped them, so untagged documents were reread on every refresh) while a
pre-page-tag four-field line is a miss. All three kinds were confirmed to fail against the broken code.
`testFilterMatchOrder()` pins the browser's tag filter: a subtag (and a grandchild) meets its supertag but
not exactly, and below the separator exact matches sort before top-level ones in otherwise folder order -
it fails with `partialMatchBefore()` returning false (the old, unordered grid).

The layer table is tested the same way again in `scribbletest/layertest.cpp` (`runLayerTests()`),
standalone-buildable - see the command in its header. Its checks are the fail-open rule, the current
layer always being writable, z-order being independent of ids, ids never being reused across a save,
and the serialization round trip including a name containing the separators.

`scribbletest/realtostrtest.cpp` (standalone only, command in its header) keeps the original
digit-at-a-time `realToStr` verbatim and checks that the current one (digit pair table, written in place)
writes the same bytes - every number of every saved document goes through it. ~80 million comparisons by
default (an argument sets millions): random bit patterns, ratios, decimal ties x.xxx5 and their neighbours,
values near INT_MAX, -0, NaN, every prec 0-9, double and float. Printing the fraction digits of an
integer-valued number fails it.

`scribbletest/xmlwritertest.cpp` (standalone only, command in its header) checks that the streaming
`XmlStreamWriter` (`usvg/svgxml.h`) prints byte for byte what the pugixml-DOM writer it replaced
printed - every saved page goes through it. 20000 random documents with escapes, text and fragments
of every pugi node type, buffered and streamed. A broken `&gt;` escape or a wrong indent after a
text fragment both fail it.

- `ScribbleTest::layerTest()` - everything that needs a document: new content (including an
  **inserted image**) landing on the current layer, a later stroke on a lower layer stacking *under*
  the upper layer's content, a locked layer surviving Select All, a rect selection, the stroke eraser
  **and** the free eraser while another layer is current, the same layer becoming selectable once
  picked and out of reach again once left, a hidden layer not being drawn, reordering layers restacking the page, and
  the whole table plus every element's id surviving save/reload with the lock still biting
  afterwards. Two of its checks had to be rewritten after mutation testing proved them inert: the
  z-order half of the undo check passed against an item that dropped the recorded sibling position,
  because with one element on the layer the recomputed insertion point lands in the same place -
  it now moves the *first of two*; and the id-reuse check passed against a table that did not
  serialize its counter, because `parse()`'s max-id fallback covers every case except removing the
  *highest* id - it now removes that one.

- `ScribbleTest::pageTagTest()` - page tags placed with the pen through real input events: a press in the
  gap between pages, beside the page and below the last page each leave the tag inside a page; a pen
  placement comes up selected; dragging that selection onto the next page moves the page's tag count there,
  and undo/redo move it back and forth; opening another document drops tags still on the pointer. It zooms
  to 0.35 (and restores the zoom) so both pages are on screen for the drag. The placement and reset checks
  were confirmed to fail with the fixes disabled; the drag checks pin behaviour that was already right.

- `ScribbleTest::currentPageTest()` - the current page is the one containing the middle of the view, in the
  vertical and the horizontal layout ([navigation.md](navigation.md#the-current-page-follows-the-middle-of-the-view)):
  the middle one px either side of a page start, in a gap (page above stays), a sliver at the edge not taking
  over, `gotoPos` keeping its page where the next page is at the middle, and a page drawn on staying current
  until the view moves.

- `ScribbleTest::collapsePressTest()` - collapsed page ends ([paper.md](paper.md#collapsed-page-ends-experimental-collapsepageends-default-off)):
  a lone finger (touch pans) pressed on a collapsed page expands it with that page, the page above and the
  point under the finger unmoved to within 1 px; the same press then pans by exactly its travel; a press on a
  page with nothing collapsed changes nothing. Also: an added page starts whole wherever it goes in, stays whole
  in view and collapses once it left it. Alone: `Sumi --collapsetest`.
- `ScribbleTest::screenshotPaperTest()` - a shared screenshot is opaque on the page's paper color, the part a
  rounded crop cuts away stays transparent. Alone: `Sumi --screenshottest`.
- `ScribbleTest::collapseZoomTest()` - no page in the view shrinks through Ctrl+wheel, the zoom buttons, the
  zoom field, fit width and a pinch ended each way (release, one finger first, cancel). **Runs on page 21**: the
  bug it pins grows with the distance from the document's top and does not show on the first pages. The page
  under the middle of the view is judged even when it is no longer in view, because shrinking is what takes it
  out of view. During a pinch, pages that leave the view keep their height too.
- `ScribbleTest::pageExtentsTest()` - the page extents cache ([paper.md](paper.md#page-extents-cache)): a
  reopened notebook knows every height with only the visible pages loaded, scrolling it changes no height,
  damaged/stale/missing sidecars are measured instead, hidden layers, edits, rename and delete; and the marks
  on a collapsed page: on it, not on a whole page or a thumbnail. Every remembered height is compared with
  one measured from the loaded page. It turns `undoPersistSteps` off and closes the sidebar: both load pages.

- `ScribbleTest::fitSnapPageTest()` - a zoom snap (pinch `roundZoom` and Ctrl+wheel `wheelZoomFinish`, both
  layouts) keeps the page at the middle current when the fingers are over the next page, scrolling under
  3 px to do it, and a snap with the fingers past the last page fits the last page
  ([navigation.md](navigation.md#a-snap-keeps-the-page-you-are-on)). Confirmed against the old code: the
  page check fails in all four combinations, and the ghost-page case crashes (NULL `Page`).

- `ScribbleTest::docStateSyncTest()` - the layer table and the theme as undo steps and on the sync
  wire. Each edit is checked three ways: it is one undo step, undo/redo restore it, and what it
  serializes reproduces the edit when fed back through `ScribbleSync::processItem()` on a bare
  `ScribbleSync` - the receive path a peer runs, needing no server - after the edit is undone
  locally. Also pins the joiner snapshot, a peer's hide moving our pen, and a peer's stroke on a
  layer we have hidden arriving hidden. Mutation-tested: dropping the re-add visibility, not
  recording the theme change, and ignoring a received removal each fail it.
- `ScribbleTest::pdfImportTest()` - import memory ([pdf-import.md](pdf-import.md#memory-shared-with-noteful-import)),
  on a three-page PDF written inline (no xref - MuPDF repairs it, printing warnings). A rendered page
  is held encoded only (`data == NULL`), its blue square lands blue where the PDF put it (a swapped
  channel in the RGB-direct encoder makes it red), a crop renders just that part with the content in
  place, a 40 MB budget gets a smaller page and counts it, a spent budget still gets the page at 72 DPI
  rather than dropping it, and `ImportSaver` leaves every written page unloaded while the file reloads
  with all three backgrounds. Mutation-tested: keeping pages decoded, never lowering the DPI, never
  unloading, and capping MuPDF at only what is left each fail it. Also ([pdf-import.md](pdf-import.md#speed-png-encoding-the-renderencode-overlap-decoding-ahead)):
  four pages of different widths arrive in order through the render/encode overlap, `Image::encodePNGStriped`
  is lossless for 1-4 channels with a padded stride, and a prefetched decode (`Image::prefetchDecode`, the
  image moved meanwhile) gives the pixels a plain decode does. Mutation-tested: filtering a stripe's first row
  against zeros and flipping a byte in the worker's pixels each fail it.
  A 300 DPI import keeps its page width (2479 px) across two saves that rewrite every page with "Reduce image
  size" on (`DEFAULT_SAVE_IMAGE_SCALED` = 1), while an 800 px picture without `PdfImport::BACKGROUND_CLASS` on
  a 200 unit rect still comes back at 200 px. Verified to fail with `SvgWriter::NO_RESAMPLE_CLASS` unset
  (the old behavior: the page came back at ~1240 px).

- **Two-client sync (`--synctest`)** needs a real server: run stylusboard
  (github.com/styluslabs/stylusboard, Node; `npm install moment minimist` is enough without `--db`)
  with `node whiteboard.js --enable-test`, which accepts the test token on port 7001, then
  `tools/agent-display.sh run --debug -- --synctest --syncServer=localhost` and read the verdict from
  the session log. Its API server also wants port 7000; if that is taken, edit the `listen(7000)` in
  a scratch copy - the sync test never uses it. **Baseline: 4 failed tests (test9, 12, 14, 16)**,
  confirmed independent of the layer/theme sync by rerunning with it disabled: test9 is bookmark ids
  (each sync undo group draws a UUID from the same RNG, so ids cannot match refs recorded without
  sync), 12 and 14 are last-digit float rounding, and 16 (`synctest01`) differs in one translate and
  a page's width/height attributes - the one worth investigating.
- `ScribbleTest::themeRoundTripTest()` - the theme recipe must survive save/reload, an unthemed document
  must inherit a usable palette, applying a theme must not flatten page rulings or widths, and an
  unknown generator id must be preserved rather than rewritten. Two of its checks had to be rewritten
  after mutation testing proved them inert: one read the *current* page's properties, which
  `setPageProperties()` leaves untouched by construction (it is the source of what gets pushed onto the
  others), so it passed against the flattening bug; the other compared the reloaded palette against the
  themed palette, which is exactly what a stale cache also returns. Both now check somewhere the broken
  and fixed answers actually differ.

- `ScribbleTest::restyleTest()` - draws four strokes (a family base, a *dark variant*, the *neutral*
  and an off-palette color), restyles, and checks each one behaves differently: base and dark move,
  the dark stays a dark rather than flattening to the base, the neutral stays the neutral rather than
  being mapped by ordinal, and the off-palette stroke is not touched at all. Then it checks the whole
  restyle is a single undo step. Its first version drew only a base color, so the neutral and variant
  paths were never exercised and both corresponding mutations passed - the extra strokes exist
  precisely because of that.

- `ScribbleTest::tiltChiselTest()` - Tilt the chisel (pen-and-tools.md): the fixed nib's outline against
  the old `addChiselSubpath()` formula written out inline (bit for bit), tilt ignored without `TIP_TILT`,
  a tilted pen's nib read back across the lean by `toPenPoints()` and kept through `scaleWidth()`, no tilt
  data drawing the fixed nib, `LowPassIIR` keeping tilt, and `penReportsTilt` set only by a tilted pen
  sample. The turned-nib and filter checks fail against the code before it.

- `ScribbleTest::curveFitTest()` - drives `ie()` with samples taken off a circular arc and **rounded to
  whole units**, which is the lattice the curve fit exists to compensate for, and measures the committed
  stroke's median turn angle and its RMS residual against a circle fitted to its own points. It uses a
  pen with no width flags so the path *is* the centreline, and runs at two sample spacings, because they
  are different problems: quantisation is half a unit either way, so it is a large *angle* between
  samples 1.5 units apart and a small one at 10 units. Measured, fit 0 -> 4: **18.4 -> 2.4 deg** median
  turn at 1.5 units, but only **3.0 -> 1.7 deg** at 10 units. **The staircase is a slow-writing
  artifact** - a fast stroke's samples are far enough apart that the lattice barely bends them. The
  residual halves in both cases (0.294 -> 0.154, 0.250 -> 0.131), which is what says the fit removes
  noise rather than cutting corners. The checks are therefore written per regime; asserting a large
  improvement at both would assert something untrue of the sparse one. The fit-0 column measured in the
  same run is the control for the fit-4 assertion.
  Note the residual is measured against a *fitted* circle, not the arc the samples came from: `ie()`
  takes screen coordinates and the path is in document coordinates, so the original centre and radius
  do not describe the output. The first version compared against them and reported a meaningless 14.7.
  It also prints every relaxation level 0-4 as a diagnostic rather than a check; those lines are where
  the per-level numbers quoted above come from, and they are what a Bezier fitter was compared against
  before being removed.

When adding a check here, confirm it **fails against the broken code**, not just that it passes against
the fixed code - **seven** assertions in this area have now been written that were true either way and so
tested nothing. `colortest.cpp` was built this way: every check was run against a deliberately broken generator
(walk removed, constant changed, jitter made random, matcher collapsed to family 0, matcher off by one,
cusp interpolation dropped, an OKLab matrix coefficient corrupted, family 0 jittered, unknown generator
id silently rewritten) and each mutation was confirmed to fail. Doing this found a real defect: the
first version of the restyle check compared `matchReference` against itself, which is true however wrong
the matching is, and the injectivity check that replaced it found the hue-proximity collision above.

`scribbletest/nightmodetest.cpp` covers night mode's image handling standalone: which images are detected as
documents (worksheet, transparent clip) and which are left alone (photo, saturated pastel), that a declined
image is untouched byte for byte, and that the flip lands paper on the ink-drawn paper and keeps a blue
heading blue. See [night-mode.md](night-mode.md).


- `ScribbleTest::pageMoveTest()` - the sidebar's Pages view backend ([page-management.md](page-management.md)):
  `movePages` puts pages after the target (or at the front / end), keeps a multi-page move in document order,
  refuses no-ops and drops onto a moved page, keeps a page's outline entry, and is one undo step; `deletePageList`
  of a few pages and of every page is one undo step. Mutation-checked (insert before the target: 12 failures;
  reversed multi-page order: 1).
- `ScribbleTest::topBarStateTest()` (also alone: `Sumi --topbartest`, as `--test` aborts in `test7`) -
  a `topTabBar` change made without Preferences reaches the editor's bar; a cached library window, shown
  and closed, shows the current tabs on its next `setup()` without any timer running; View > Status Bar
  (`applyStatusBar`) gives the library's bar the new inset at once. Verified: 3 failures with the
  `refreshUI` mode check, the `isVisible()` condition in `TopBar::refresh` and `applyLibraryInsets()` removed.
- `ScribbleTest::libraryResizeTest()` - a `TagDocList` follows `SvgGui::SCREEN_RESIZED` (shrinking and growing);
  [document-library.md](document-library.md#following-the-window-size-browser). Mutation-checked: without the
  handler the bounds stay at the opening size and both checks fail.
- `ScribbleTest::timerBacklogTest()` - ugui's `SvgGui::processTimers()`: a 1 ms periodic timer whose
  callback takes 5 ms (as the Pages view's thumbnail timer does) must not hold back a 1 ms timer set
  meanwhile; the quick one may wait for at most two of the slow one's ticks. Mutation-checked: without the
  reschedule of a periodic timer that has fallen behind, it fails. Background in
  [page-management.md](page-management.md#thumbnails).
- `ScribbleTest::thumbRendererTest()` - the Pages view keeps one thumbnail renderer: opened, closed and
  reopened four times, the sidebar owns at most one timer besides `pageScrollTimer`, and none once closed (counted in
  `SvgGui::timers`, no `processTimers()` in between). Mutation-checked: with `setOpen(false)` only clearing
  `thumbTimer` again, both checks fail. Background in [page-management.md](page-management.md#thumbnails).
- `ScribbleTest::zeroSizeLayoutTest()` - ugui's `Widget::setLayoutBounds()` given a node of zero width (a
  group holding only a zero-width rect, the shape of the top bar's empty tab strip) and a wider destination:
  the layout transform must stay finite and the node must move there. Verified to fail (both checks) against
  the old svggui.cpp, which divided by the zero width (UBSan `float-divide-by-zero`) and left the transform
  inf/NaN for good; reading the bounds then asserts, so the check only does that when the transform is finite.
- `ScribbleTest::windingFillBoundsTest()` - `Application::windingFillBounds()` for a ruling line's outline
  drawn through a small clip: the fill quad (bounds +/- 0.5) must contain every winding quad nanovg_gl's vertex
  shader draws (segment extent +/- 0.55 up to the path top), from both segment ends, and stay within a pixel.
  Verified to fail ("covered") with nanovg's clipped bounds passed through, the old behaviour (standalone
  harness; at the time the in-app run aborted earlier, in `test7`, see below).
- **`--test` aborted in `test7` from c656ce1 until the fix (Oct 2026)**: `Cached bounds are wrong` for a
  `path.write-stroke-pen` in `Selection::getBBox()` from `ScribbleArea::doMoveEvent` (Insert Lines), and with
  `SCRIBBLE_TEST_UNIT_ONLY=1` in `interactCullTest()`, so no later check ran. Cause: the selection-drag fast
  path in `Element::applyTransform()` (pen-and-tools.md, "shifts cached bounds") moves `m_cachedBounds` by
  the translate offset, which is exact only to rounding (seen: cached `248.89999999999995`, recomputed
  `248.90000000000001`), while usvg's `DEBUG_CACHED_BOUNDS` - on in every build without `NDEBUG` -
  recomputes every `bounds()` and compares with exact `Rect ==`. Any Debug build could hit it by dragging
  a selection, not just the tests. Now, under `DEBUG_CACHED_BOUNDS`, the shift is checked against a recompute
  within 1E-4 ("Shifted cached bounds are wrong!") and the recomputed box is cached; Release still shifts.
  Mutation-checked: shifting by an extra 0.5 fires that assert.
- **Once test7 passed, `topBarStateTest()` crashed (heap-use-after-free)** in `Action::setChecked` from
  `MainWindow::applyStatusBar()`. A `TagDocList`'s View popup adds the shared `actionFullscreen` and
  `actionStatusBar`, and an `Action` keeps raw pointers to its buttons and is never told they were deleted.
  `libraryResizeTest()` built a `TagDocList` on the stack, so its freed buttons stayed in those actions.
  `~TagDocList()` now calls `MainWindow::detachButtons(this)`, which drops every action's buttons under that
  window. The app's own library is never deleted, so only tests hit this, but any temporary window
  that adds a shared action needs the same call. With both fixed, the full run reaches its verdict: 0 failed
  tests, 0 failed unit checks; every check after test7 (`topBarStateTest`, `tapPasteTest`, `imageCropTest`
  and the rest) passed on its first real run.
- An abort throws away stdout still in the buffer, so a check's `FAIL:` lines from before it can vanish -
  add a temporary `fflush(stdout)` after the check you care about rather than reading "no FAIL" as a pass.
  `SCRIBBLE_TEST_UNIT_ONLY=1 tools/agent-display.sh test` skips the numbered document tests and goes
  straight to the unit checks.

Marker multiply blending is tested by `ScribbleTest::markerBlendTest()` (unit-check count), rendered with
the software painter: details and mutation checks in [pen-and-tools.md](pen-and-tools.md#marker-multiplies-text-stays-dark).
`test15_ref.html` carries `comp-op="multiply"` on its marker strokes since then.

`ScribbleTest::imageSaveCacheTest()` (unit-check count) pins `SvgImage::saveCache`: a rescaled image is
saved the same twice from the cache, and changed pixels (`fill()`, or edited then `invalidate()`d), a new
crop or a new size are saved anew, byte-identical to a copy of the node that has no cache. Removing
`contentId` from the cache key fails three of its checks.

Persistent undo is tested by `ScribbleTest::undoPersistTest()` (unit-check count): edits covering
strokes, a layer, a layer move, a page, an outline entry and a page deletion undo back to each recorded
state after save and reopen, redo survives, and a file appended to externally opens with no history and
loses its sidecar. `runAll()` turns persistence off for everything else. Mutation-checked four ways; see
[undo-persistence.md](undo-persistence.md#tests).

Atomic save is tested by `ScribbleTest::atomicSaveTest()` (unit-check count): writes failing halfway
(`AtomicFileStream::failWritesAfter`) leave the file byte for byte as it was and no temp file, unloaded pages
still load, a failing Save As over the open file is the same, permissions survive, `writeFile` too. Three
checks fail against in-place writing ([document-library.md](document-library.md#atomic-save-atomicfileh)).
`ScribbleTest::backgroundTabTagsTest()`: a library tag edit reaches a background tab's loaded copy, so the
tab's later save keeps it; two checks fail without the loaded-copy path
([editor-tabs.md](editor-tabs.md#library-edits-of-an-open-document)).

**Reference thumbnails** (`testN_ref.html` embeds one) were redone on 2026-12-27: they were 240 x 400 from before
thumbnails became page-shaped (240 x 339), so all but a few "failed" for months and hid real changes. After an
intended change, look at the `testN_out.png` files, then copy the `<img id='thumbnail'>` line of `testN_out.html`
into the reference where everything from `<svg` on is identical.
**A test that draws after an undo or redo must clear the selection first**: undo keeps it (`25b2a6f`), and a pen
press with a selection only clears that. `test14` and `dashStyleTest()` lost a stroke this way.
**Trap:** a `--test` run saves its config at exit to `Debug/write.xml` beside the binary, with relative pen
presets (`savedWidths rel:...`), and every later run loads it: then three "pen width presets" checks fail too
(on master as well). Delete `syncscribble/Debug/write.xml` before a run whose counts you compare.
`SCRIBBLE_TEST_UNIT_ONLY=1` fails the same three checks even with a fresh config.

The in-memory undo cap is tested by `ScribbleTest::undoCapTest()` (unit-check count): the 1000 step default,
a byte cap over draw+delete steps, an oversized newest step kept, and sync's unacknowledged steps never
dropped (on a bare `ScribbleSync`). 12 checks fail with trimming disabled, 3 with the sync floor ignored; see
[undo-persistence.md](undo-persistence.md#in-memory-cap).

## Sanitizers and valgrind

The Debug build is ASan + UBSan (`SANITIZE=1`, `Makefile.unix`), and **a Debug build runs the whole
`ScribbleTest` suite again on exit** (`application.cpp`, after the window closes), so a clean quit
(Ctrl+Q) of any interactive session ends with a test run and the leak check. Suppressions for third-party
noise are in `tools/sanitizers/`: `lsan.supp` (NVIDIA GL driver, libdbus) and `ubsan.supp` (miniz's
deliberate unaligned access, stb_image_write's negative shift). A session that logs to files:

```
AGENT_DISPLAY_NAME=sanitize \
ASAN_OPTIONS=log_path=/tmp/sumi-asan,fast_unwind_on_malloc=0 \
LSAN_OPTIONS=suppressions=$PWD/tools/sanitizers/lsan.supp \
UBSAN_OPTIONS=print_stacktrace=1,suppressions=$PWD/tools/sanitizers/ubsan.supp \
  tools/agent-display.sh run --debug
```

UBSan reports go to the session log (`$RUNDIR/session.log`), once per source location; ASan/LSan reports to
`/tmp/sumi-asan.<pid>`. After suppressions, the leak report at exit is only *indirect* leaks (about 0.3-1.3 MB):
UI trees alive until exit (the reused library window, toolbars, the stylesheet) - parent/child pointers make
an unreachable tree a cycle, which LSan counts as indirect. Look for a **direct** leak, or for an allocation
site whose count grows with how often something was done. `stop` kills the app, so it reports nothing;
quit with `key ctrl+q` and wait for the process to exit (the exit tests take a minute or two under ASan).

The standalone tests above build and run clean under `-fsanitize=address,undefined` and under valgrind
memcheck (`-g -O1`, `valgrind --leak-check=full --error-exitcode=99`): build each with the command in its
header plus those flags.

## SpinBox typed numbers (`ScribbleTest::spinBoxTest`)

In-app check (needs only the theme). Pins `SpinBox::updateValueFromText` in ugui: 0 in every form (`0`, `00`,
`-0` shown as `0`), 0 clamped to a minimum above 0 (the pen width field) instead of silently refused, `.5`, `5.`,
`-3.5`, a comma decimal separator, clamping past the limits, and refusal of `12abc`, `-` and empty text. Verified to
fail (9 checks) against the old ugui widgets.cpp. Related behavior in ugui, not covered by a check: typed text is
applied on focus loss (a numeric soft keyboard has no Return), and a press on the -/+ buttons must not focus the
text field (iOS soft keyboard) - inside popups `pressedWidget` is the popup, so `SpinBox` checks `hoveredWidget`.
Input boxes are rounded by `--input-radius` in ugui `theme.cpp`.

## Benchmark (benchtest)

`tools/perf-bench.sh --mode benchtest [--runs 5]` runs `scribbletest/benchtest.cpp` headless in a fresh cage per
run and prints the median, min and max of every `BENCH <name>: <value> <unit>` line. It needs a binary with
the test modes: a plain Release build has none (`basics.h` defines `SCRIBBLE_TEST` only without `NDEBUG`), so
`--perftest`/`--benchtest` are silently ignored there and the run just times out. Build
`make USE_SYSTEM_SDL=1 BENCH=1` (Release flags plus `SCRIBBLE_TEST=1`, into `Bench/`), which is perf-bench's
default `--build`. One run takes about 35 s on this machine when it is quiet.

What it covers: full repaints, the perftest scenarios (now painted; `perf_move_selection` paints only after
each of its press-move-release drags, so `perf_drag_selection`/`perf_drag_sel_event` drags the 1521 strokes
with a frame per move - the selection drag layer's case, canvas-layer.md), a deterministic 100 page document (one
generated page of 300 handwritten words, drawn through the real input path, then replicated), scrolling through
all of it, zoom, goto page, pen move latency on a full page (mean/p95/max per event, the event plus its frame),
rect select / select all / move / undo / redo / delete, stroke and free erasers, 240 px page thumbnails, save
and load as .html and .svgz, PDF import of a generated vector PDF (`SUMI_BENCH_PDF_PAGES`, default 2) and
scrolling through it, a notebook of partly written pages scrolled with collapsed page ends on, first without and
then with a page extents cache (`collapse_first_*`, `collapse_again_*`: open, pages loaded by opening, frame
times, `_layout_changes` = frames in which a page changed its height; `SUMI_BENCH_PDF_PACED=1` adds `pdf_paced_scroll_frame`: a fresh import scrolled with 150 ms
idle before each step, where decoding ahead has time to work), startup to first
frame, and VmRSS/VmHWM at several points (plus `heap_*`, glibc's live heap `mallinfo2().uordblks`: RSS
keeps the pages of freed memory, so a smaller heap may only show there). Each total also has a `_cpu` twin (main thread CPU time).

Traps, each found the hard way:
- perftest calls `ScribbleApp::processEvents()`, a blocking `SDL_WaitEvent`, and never `layoutAndDraw()`:
  with nothing queued it sleeps, and it paints nothing. benchtest drains events without blocking and paints
  every step itself.
- The swap interval: with the driver default every frame waits for vblank (16.1 ms a frame in the headless
  cage, whatever the work). benchtest sets it to 0 for the run; `SUMI_BENCH_VSYNC=1` keeps the default.
- Generated wavy words get taken for a scratch-out on pen lift and erase themselves; benchtest turns
  `liftScratchOut` off in the app config. A new document's config falls back to the app's, so a value set
  on `scribbleDoc->cfg` is lost at the next `newDocument()`.
- `groupStrokes` only aligns words' centres: a page's element count is still one per stroke.
- The machine is shared: compare the `_cpu` numbers, and the min as well as the median, over >= 5 runs.
  Under a load average of ~25 on 12 cores, CPU metrics spread 20-60% from min to max, wall clock far more.

Env: `SUMI_BENCH_PAGES` (default 100), `SUMI_BENCH_VSYNC=1`, `SUMI_BENCH_KEEP=1` (leaves the generated
files in `$TMPDIR/sumi-bench-<pid>`).

**`--pdfsizetest`** (also in benchtest.cpp, not part of benchtest since it reads real files): imports each PDF of
`SUMI_PDFSIZE_FILES` (':'-separated) at each DPI of `SUMI_PDFSIZE_DPIS` (default `150:300`) into
`SUMI_PDFSIZE_OUT`, then saves the result twice with every page rewritten; and loads each document of
`SUMI_PDFSIZE_DOCS` and saves it whole `SUMI_PDFSIZE_REPS` times (default 3). Prints `PDFSIZE ...` lines: file
size and size per page, import wall/CPU time (CPU of all threads), the page image's pixel size before and after
each save, the decoded size and decode time of one page image, and save times. Run it like benchtest
(headless cage, `--library` on a scratch dir); pass `--savePicScaled 0` to time compression alone. Results of
the PDF resolution change are in [pdf-import.md](pdf-import.md#resolution-on-save-and-file-size).
