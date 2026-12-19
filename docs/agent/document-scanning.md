# Document scanning

Photo of a page → adjust four corners → flattened, cleaned-up image, inserted either as an element or
as a new page. Implemented from scratch in C++ rather than via a dependency: ML Kit requires Google
Play Services (ruled out - Write must run on de-Googled devices, and it would be Android-only anyway),
and OpenCV would cost ~1.5-3 MB per ABI plus a CMake build to wire into six toolchains, to use about
five functions. Writing it in `ulib` also means it works identically on Android, iOS, desktop and wasm.

Imaging lives in `ulib` (no dependency on `Painter`/nanovg, so it is unit testable on its own), UI in
`syncscribble/scandialog.cpp` - the set itself (photo, quad, filter, rotation, pending pages, render and
commit) in its widget-free `ScanModel`, which the ugui `ScanDialog` and the Qt host's QML dialog both drive
(qt-spike.md "Document scanning"):

- `homography.h`/`.cpp` - `Transform3D`, a 3x3 projective transform. `Transform2D` stays affine (6
  elements) since that is all the renderer needs; perspective correction cannot reuse it. Square-to-quad
  uses Heckbert's closed form, so no general linear solver is needed.
- `imagewarp.h`/`.cpp` - inverse-mapped bilinear warp, rows tiled across `ThreadPool`. **The pool is not
  optional**: 4000x3000 → 2200x1509 is 478 ms single-threaded vs 84 ms threaded. Box-supersamples when
  downscaling (grid from the source/dest area ratio, capped 4x4), or fine text aliases badly. CPU rather
  than GL because nanovg paints are affine, so a GL path would need a custom shader plus FBO readback.
- `imageenhance.h`/`.cpp` - what makes a photo read as a scan is even lighting, not resolution, so the
  core step divides the image by the paper's own color at every point. See "Enhancement" below for how that
  paper estimate is made (Dec 2026 rework; it replaced dividing by a blurred copy of the photo).
- `quaddetect.h`/`.cpp` - finds the page outline: downscale to ~480 px, Sobel with non-maximum
  suppression, gradient-directed Hough, then **score every left/top/right/bottom combination** of the
  strongest candidate lines and refit the winner. ~35 ms on a 4032x3024 photo. What is load bearing:
  - **No "outermost line" rule.** The first version took the outermost line of each orientation. That is
    right on a flat dark background and wrong on nearly every real photo - a table edge, plank seam,
    laptop, tablecloth or second sheet is always further out than the page - and it is why the user found
    detection "does not work at all" on the iPad. A candidate quad is scored instead by how much of each
    *side* (the segment between its corners, not the infinite line) is a page edge, minus a penalty if the
    edge runs on past the corners: page edges end at the page's corners, clutter lines do not.
  - **Polarity.** The accumulator covers 360 degrees, so a line's normal points to its brighter side, and a
    side only counts where its normal points into the quad. With 180 degrees the page edge and the outer
    edge of its own drop shadow, 2-3 px apart with opposite gradients, merged into one peak that sat on
    the shadow, and the side then found no support.
  - **Two tests per side sample**: an edge pixel within 2 px whose gradient points inward, *and* the pixel
    4 px inside brighter than the one 4 px outside. The second rejects ruled lines, text and pencil marks,
    which have edges of both polarities but the same paper on either side.
  - **Absolute edge threshold with a noise floor** (16, or 1.5x the median gradient), after thinning. The
    old percentile cut ("top 8%, never below 10% of the strongest") was set by handwriting or wood grain,
    and on a white or light desk it dropped the faint page outline entirely - those photos never
    detected at all.
  - The Hough angle alone is not accurate enough: half a degree across a 3500 px edge is ~160 px of
    corner error. Each side is refit by total least squares over the edge pixels **between its corners**
    (so a collinear table edge cannot pull it), **iterated three times** - one pass only sees pixels inside
    its own window and is biased toward the middle of the edge.
  - **Full resolution refit** (`refineQuadFullResolution()`). After that, the corners are only as good as
    the ~480 px working image. Each side is refit in the source photo:
    - 12-96 luma profiles across it, each averaged over 3 parallel lines;
    - the strongest dark-to-bright step toward the page, to sub-pixel by a parabola (a drop shadow has
      the opposite polarity and cannot win);
    - a total least squares line with outliers past 2.5 robust sigmas dropped, three passes, so a finger
      or a shadow crossing the edge cannot pull it.

    A side keeps its coarse line if the refit drifts more than the working resolution could have been off.
    On the randomized sweep (below), the median worst corner error went from 1.13 px to 0.14 px, p90 from
    2.15 to 0.28, at about 1 ms per photo.

  `scribbletest/scantest.cpp` draws realistic photos procedurally (`makeScenePhoto()`: wood with seams,
  gingham, light and white desks, dark fabric; table edge, laptop, pen, second sheet, hand shadow, drop
  shadow, uneven light, noise, JPEG round trip). The old detector failed 5 of those checks. For tuning,
  the standalone build takes `SCANTEST_DUMP=dir` (writes each scene with expected/found corners) and
  `SCANTEST_ONLY=name`. On a randomized sweep of 100 such photos the old detector got 27 right, 35 wrong
  and 38 missed (every light/white desk missed); this one 97 right, 3 wrong (gingham stripes almost
  parallel to a page edge that borders a white square, and a pen touching a corner). Synthetic photos are
  not real ones: if real iPad photos still fail, save one and add it as a fixture.

### Enhancement (Dec 2026 rework)

The first version divided by a box blur of radius 1/12 of the page, then applied a percentile level stretch,
and for mono a "darker than the local mean minus 10" threshold. Measured on a semi-synthetic set, that
failed in four ways:

- **Ink went into the background.** The blur averages ink into the background estimate, so dense text and
  highlighter came out grey: paper std 5.9 and 2% grey residue on paper.
- **Hard shadows.** A radius wide enough to ignore text cannot follow the hard edge of a hand's shadow. It
  left a grey band on the dark side and a bleached band on the bright side, each as wide as the radius.
  Mono turned that band into black blotches.
- **Colors drifted.** The per-channel blur division plus the stretch shifted ink colors: swatch dE about 19
  on average, 30 for blue, 23 for pink highlighter.
- **Highlighter in mono.** Mono blackened highlighter (17% of highlighted pixels) and fattened every
  stroke.

The set is real glyph shapes from a scanned worksheet, recolored into black, blue, red and green ink,
pencil, and yellow and pink highlighter. It adds solid swatches and a printed grey photo, and is degraded by
falloff, a hard hand shadow, a warm lamp cast, faded ink, blur, noise and JPEG.

What it does now (`enhanceDocument()`):

1. **Paper estimate** (`estimatePaperBackground()`), on a grid of ~512 cells along the long side:
   - **Brightness is the cell's brightest channel**, not luma. A highlighter leaves one channel at paper
     level, so it is never taken for a shadow and bleached.
   - **A morphological closing removes the ink**: max, then min, over a window 1/8 of the page wide.
     Unlike a blur, a closing keeps every dark area larger than its window, such as a shadow, *with its
     edge exactly where it was*. That is why the window can be large. At 11 cells (~45 px) a marker blob
     or printed photo survived as "paper" and was bleached; at 1/8 of the page they are removed.
     The closing is done in two steps:
     - a small closing removes the text;
     - the result is extended past the image edges by linear extrapolation, capped at the edge value,
       before the large closing. A window clipped at the edge biased a falloff by up to 27 levels.
   - **Anything darker than 0.4 of the lit paper within a quarter page is filled in from the paper
     around it**: a printed photo, a filled box, a strip of desk. It keeps its own darkness instead of
     being brightened as if it were a deep shadow.
   - **The paper's color** is each channel's ratio to the brightest, from cells whose ratios are near the
     page's *median* paper color, smoothed widely. A fixed saturation limit failed here: a warm lamp makes
     the paper itself as saturated as pink highlighter.

   The sliding max/min is van Herk/Gil-Werman, O(1) per cell for any radius, with the vertical pass run
   row-wise.
2. **Divide** (`flattenIllumination()`): the per-cell *gain* (255/paper) is interpolated bilinearly, so the
   per-pixel work is a multiply.
3. **Color and greyscale**:
   - `sharpenLuma()` (unsharp mask on luma, binomial sigma ~1, amount 1.0; the same offset on all three
     channels, so no color fringes);
   - `whitenPaper()`, which works on each pixel's darkness (255 minus its darkest channel). It applies a
     smoothstep knee, so darkness under 10 becomes white and darkness over 40 is untouched (pencil at ~70
     is kept). It also applies an ink gain that stretches the 95th percentile of clear ink to 235,
     bounded to 1.8x so a blank page stays blank. All three channels scale together, so hue is kept.
4. **Mono** (`binarizeDocument()`, after a luma-only flatten):
   - **Darkness**: darkness = 255 - luma, smoothed and sharpened in one step (2·[1 2 1] blur − [1 4 6 4 1]
     blur). Thin blurred strokes lose peak darkness and broke up without the sharpening.
   - **Highlighter is removed by width, not color**: a morphological opening (radius 1/300 of the page)
     keeps only marks wider than any pen line. It is subtracted where that wide mark is light (darkness
     under 80, tapering to nothing at 100). Judging by color instead lost red ink, which is as bright as
     paper in its red channel. Subtracting from darker wide marks too broke up a red "TIPP" box and its
     text.
   - **The threshold is half the darkest ink within ~3 cells** (1/140 of the page each), so a stroke is cut
     at its half-contrast edge whatever its darkness. It is capped at 85, so a thin colored line beside
     black text still counts.
   - **The floor is noise-adaptive**: the cell's median paper darkness plus 3 sigma, between 12 and 60
     (Dec 2026 light-pencil retune; was 4.5 sigma and 20).
     Sigma comes from the median |step| between horizontal neighbours on paper. The spread of levels was
     inflated by soft stroke edges and lifted the floor over pencil.
   - **Weak ink next to dark ink** (Dec 2026): pencil beside a pen line sat under the pen's threshold (half
     its darkness, capped at 85) and was lost. The threshold cannot just drop there, because it is what
     keeps a pen stroke at its true width (the "mono should keep a stroke's width" check: a 30-cap made
     6 px come out 9). So a second map, anything above the noise floor, counts as ink *unless* it is within
     `WEAK_REACH` (4 px) of ink found by the full threshold, i.e. not part of a stroke's soft edge.
   - **Highlighter mask grows 2 px and is subtracted 1.3x** (`EDGE_GROW`, `HIGHLIGHTER_OVERSHOOT`): the
     sharpening leaves a ridge ~25% above the band along a highlighter's edge, which the opening drops.
     It was under the old floor of 20; with the floor at 12 it became a black outline round highlighted
     lines (the scantest highlighter check caught it).
   - **Despeckle**: lone pixels are dropped.

Results on the set (old → new, mean of 6 cases):

| | old | new |
|---|---|---|
| color: paper std / grey residue | 5.9 / 2.0% | 1.7 / 0.25% |
| color: swatch dE (7 inks and highlighters) | 19.3 | 5.8 |
| color: printed grey photo dE | 3.6 | 4.0 (kept, not bleached) |
| color / grey crispness (edge gradient vs ideal) | 0.735 / 0.746 | 0.772 / 0.798 |
| mono: F-measure vs true ink | 0.707 | 0.814 |
| mono: paper turned black | 0.34% (1.25% in hard shadow) | 0.01% |
| mono: highlighter turned black | 17% | 0.01% |
| mono: pencil text recall | 0.89 (by fattening everything) | 0.46 |

Known trade-offs:
- Mono keeps light pencil less than the old fattening threshold did. Dec 2026 retune: on a synthetic
  pencil photo (`tools/agent-output/pencil-bench.cpp`: textured paper, shadow, noise, lens blur, pencil
  rows of peak darkness 45/70/100, some with a black pen line 16 px away) the share of pencil pixels kept
  went 0.19 -> 0.45 (peak 45), 0.45 -> 0.75 (peak 70), 0.98 -> 0.97 (peak 100); pen 1.00; paper speckle
  0.0000% -> 0.010%; pen stroke width unchanged. Pencil with peak under ~45 (after blur) is still half
  lost, and pencil beside pen breaks into dashes. Before/after crops (photo, old mono, new mono):
  `docs/agent/images/mono-pencil-before-after.png`. Mono timing is a little higher (extra map and
  dilation), no cheap speedup found.
- A wide light pencil-shaded area, wider than 1/150 of the page, counts as highlighter and goes white in
  mono.
- Very light saturated pens fade in mono.

Timing (CPU ms, 1550x2200 page, best of 3 on a loaded desktop):
- color: 163 → 173;
- grey: 92 → 145;
- mono: 110 → 244.

Mono costs most because of the full-resolution opening and the two blurs. Everything is still single
threaded: rows could be tiled across `ThreadPool` as `imagewarp` does, if the iPad needs it.

The real photos in the library (worksheets photographed close up, book pages) have no page outline in frame.
Both detectors return "not found" on them, which is correct. On enhancement they show the same as the set:
- old color bleached an orange band of a book cover to pale yellow;
- old mono turned grey shading into speckle;
- new mono is thinner but faithful.

Detection on the 200-photo randomized sweep: 196 right, 3 wrong, 1 missed, the same for old and new.
- The 3 wrong are finger scenes: one picks a ruled line as the bottom edge, one the tablecloth beside the
  finger, and in one a second sheet overlaps the page's corner.
- The miss is a page on a desk of nearly the paper's color.

The sweep generator lives outside the repo; the fixed scenes in `testQuadDetectRealistic()` gained "finger"
and "cream".

### Paper color pipette (Dec 2026)

The automatic paper estimate fails on pages with a lot of colour on them:
- **Most of the page is colour** (a pink note sheet, a full-page picture): the paper's tint is the *median*
  of bright cells, which is then the content's, so the content is white balanced to white.
- **A large, fairly light picture** (lighter than 0.4 of the paper, wider than the closing) passes as
  paper by brightness and is bleached.

The pipette (Qt review step, `scanPickPaper`) samples the paper on the photo: each channel's median over a
square ~1/250 of the photo (`samplePaperColor`). It is the **set's**, like the filter, carried to the next
photos, and kept per page (`PendingScan::paperColor`, `restyle()` takes it). Only its **tint** is used,
never its brightness, since the light changes across the page. With a pick (`PaperColor` into
`enhanceDocument`), `estimatePaperBackground()` changes in four ways. Automatic is unchanged.

1. **The paper's tint is the pick**, not the median.
2. **Areas of another tint** (`otherTint`): a cell whose channel ratios are 0.12 or more from the pick's. The
   mask is closed by 2 cells, then opened by the small closing's radius, so ink strokes drop out. The closing
   is needed because where pink meets a yellow note, a cell mixing the two can land on the paper's tint. Taken
   for paper, it spread pink into the estimate within the 16-cell chroma radius, and the pink beside the note
   came out **white**.
3. **Each connected tinted area is content or colored paper, judged at its border** (step 3b): the median
   brightness ratio to the paper 3 cells across the border. Under 0.8 it is content (a picture) and is filled
   from the paper around it. Otherwise it is colored paper, whose brightest channel shows the light as white
   paper's does. Judging against paper further away (the 1/4-page envelope) failed: a lamp's falloff across
   the page is as large as a picture's darkness, so dimly lit pink was taken for a picture.
4. **Content is filled by push-pull** (`pushPullFill`), not the windowed `weightedBlurGrid`: a sheet over
   most of the page is far beyond the window. Past the window that fill dropped to the page average, and
   the colour came out in patches with hard edges (green 153 to 253 across one pink sheet).

Results (`flattenIllumination` only, before `whitenPaper`'s ink gain, which boosts a large flat picture's
contrast the same with or without a pick; target is the content over the paper, at 255):

| | automatic | picked | target |
|---|---|---|---|
| mid green picture, 45% | 171 254 202 | 115 178 136 | 117 179 137 |
| pastel yellow block, 60% | 253 252 251 | 253 251 170 | 260 257 174 |
| pink paper, 70% | 252 252 252 | 252 212 248 | 255 212 249 |
| pale blue picture, 45% | 190 231 255 | 190 230 255 | 181 218 280 |

Pale blue is as bright as paper at its border, so it is judged colored paper and stays slightly brighter.
That is the cost of rule 3. Cost of a pick: +6 ms at 2200x1509 (97 vs 91 ms). Checks in `scantest`
(`testFlattenIllumination` 6b): majority pink, light picture, an even pink sheet under a side lamp, and pink
beside a yellow note. Each one but the ink guard fails without its rule. A baseline check fails if
automatic ever stops bleaching majority colour, which would make the pipette unnecessary.

Corner editing (`ScanCornerWidget`) is **relative, not absolute**: a touch anywhere on the photo grabs
the nearest corner (no hit radius), and the corner then moves `DRAG_RATIO` (0.4) of the finger's travel
from where it went down. The corner never jumps to the finger, so it is never hidden under it and can be
placed more finely than a fingertip can point. Making it follow the finger again undoes both.

Dialog layout: Back (arrow) and Cancel (cross) are in a header around the title, not the bottom row - the
template's `.window-title` node is moved into that row rather than recreated, so it keeps its theme
styling. The bottom row holds only the ways forward: Next on the corner step, **Add More** and Done on the
filter step and the grid. `cancelBtn` is still the dialog's cancel button, so Escape / Android back keep working.

The bottom row's order is fixed on every platform: Add More at the left, Next / Done at the right, each
`BOTTOM_BUTTON_WIDTH` (150) wide with empty space between. The dialog passes `createPopupDialogNode(false)`
on purpose - the default reverses the button row on mobile, which put Done on the *left* on the iPad
(reported as "flipped"), and the full-width halves put the two right next to each other under the thumb.
Width comes from an invisible rect added to each button: the button background is `hfill`, so setting its
own width (`setMinWidth()`) does nothing.

### Add More and the review grid

**Scans stay pending in the dialog until the set is confirmed.** The first version closed the dialog on
Add More, inserted that page, and opened a new dialog for the next photo - so a page could not be taken
back without undo, and every page was its own undo step. Now the dialog stays open for the whole set:

- Steps are `CORNERS` -> `FILTER` -> `GRID`. Add More (filter step or grid) files the page in hand under
  `pending` (`commitCurrent()`: renders the output-size result and a thumbnail), shows the grid, and calls
  `onAddMore`, which is `ScribbleApp::captureScan()`. The photo comes back through `finishScan()`, which
  sees `ScribbleApp::scanDialog` set and calls `ScanDialog::addPhoto()` instead of opening a second dialog.
  On desktop the capture (CameraDialog, file picker) runs nested inside the dialog's click handler; on
  mobile `captureScan()` opens the picker and returns, and the photo arrives later as `INSERT_IMAGE` -
  which still reaches `ScribbleApp`, because SvgGui sends app events to the main window even under a
  modal. A cancelled capture just leaves the grid showing.
- Done on the filter step inserts a lone page at once (the old single-page flow, no grid). Once the set has
  a second page, or the grid has been shown at all (`gridShown`), Done returns to the grid instead, and the
  grid's Done confirms the set. `finishScan()` then inserts everything in order: as pages after the current
  page inside **one** `startAction(where | MULTIPAGE)` / `endAction()` (`insertScanPages()`), as elements
  through `ScribbleArea::insertImages()` - one clipboard, one `doPasteAt()`, stacked top to bottom
  `STACK_GAP` apart. One Ctrl+Z removes the whole set either way (verified for both).
- Cancel (and Escape / Android back) drops every pending page. There is no confirmation.
- Back from the corner step, when there are pending pages, returns to the grid and drops that photo (a
  reopened page keeps what it had).

![review grid: three pending pages, page 2 selected, floating bar](images/scan-grid.png)

The grid is the document list's select mode applied to pending pages (ui-floating-bar.md): every cell
shows the empty check badge, a tap toggles the ring and check, and the floating bar (bottom right, 48 / 43,
radius 14, 44x44 buttons) holds a fixed-width count label ("3 pages" / "1 selected"), **Edit Corners**
(enabled with exactly one selected) and **Discard** (destructive, enabled with any). No exit button, since
the grid is a step rather than a mode. The CSS is `ScanDialog::stylesheet`, scoped to `.scan-dialog` and
added by `createStylesheet()` the way `TopBar::stylesheet` is, so no `ugui/theme.cpp` change was needed; it
uses only theme variables (`--doclist-bg`, `--floating-*`, `--badge-*`, `--checked`, `--danger`).
Cells hug the page as the sidebar's page cards do: fixed 132x176 slot, page at its bottom, number under it.
The grid is anchored `top hfill` in its scroller - with only `hfill` a short grid sat about 50 units too
high and clipped the first row.

Edit Corners decodes the stored photo, restores its quad, filter and rotation, and goes to the corner step
with `editIndex` set; committing replaces that page in place, so the warp and enhance are redone from the
original photo, not from the flattened result. Pending photos are kept as JPEG (`photoJpeg`), not raw: a
12 MP photo is ~48 MB decoded, a few MB encoded. A photo decoded from a JPEG file hands back its own bytes
from `encodeJPEG()`, so only camera frames are actually encoded (q92). Results are kept raw at output size
(up to 2200 px, ~13 MB each), which is what the document holds once they are inserted anyway.

### The Qt host's flow: review, then the pages grid

The Qt Quick UI (qt-spike.md "Document scanning") uses the same `ScanModel`, captures and insert path but a
different order of steps, as the user specified (Dec 2026); the ugui dialog above is unchanged:

1. **Capture** - `ScribbleApp::captureScan()`, exactly as above per platform.
2. **Review** (`SCAN_CORNERS`) - the photo with the detected quad and its corner handles, the set's filter row and a
   Rotate button (turns this page only; its result is rendered once, at Done). The left button is **Retake** when
   the page came from the camera and **Back** when it was imported (below). **Retake** drops the
   photo and captures again; **Done** commits it (`commitCurrent()`) and always goes to the grid, even for a
   lone page - there is no "insert a single page at once" shortcut and no filter step.
3. **Pages grid** (`SCAN_GRID`) - every pending page plus an empty **"+" page** at the end, which captures the
   next page (back to 1). The grid scrolls to its end whenever it is shown or its count changes, so "+" is
   in view. Selection and floating bar as the Add More grid, with **Rotate** added (Edit Corners, Rotate,
   Discard). The **filter** is a connected choice group under the grid and applies to the whole set.
   Where the group does not fit beside the pipette (a phone), it becomes one drop-down (`filterDropdown`
   opening a `MenuPopup`). The group is still laid out at zero width so it can be measured, and the
   switch does not depend on its own result.
   The **pipette** follows the group ("Paper color pipette" above). On the review it arms a pick: a tap on
   the photo samples instead of grabbing a corner, the straighten chips and Rotate hide, and a chip "Tap the
   page background" sits `scanHintMargin` above the photo area's bottom. Once a color is picked it is a cross
   that goes back to automatic, which works on the grid too. Picking needs the photo, so on the grid it is
   dimmed until there is a pick.
   While armed, a **loupe** (`pickLoupe`) shows where the pick will land. A mouse shows it on hover; a finger
   gets it on press, can drag it, and picks on release, so the spot is seen before it counts. The loupe
   magnifies the photo around the pointer, marks the exact square the median is taken over
   (`paperSampleRadius()`), and draws its ring in the color a pick there would take, live
   (`scanSamplePaper`, the same sample without picking). It sits `scanPickLoupeGap` above the pointer, or
   below near the top. It lives outside the turned stage, so "above" is above on screen, and its photo is
   turned to match.
4. **Done** on the grid inserts the set, one undo step (`insertScanPages()` / `insertImages()`).

`ScanModel` gained two things for it:
- `restyle(index, filter, quarterTurns, paperColor)` redoes a pending page from its stored photo (decode, warp at output
  size, enhance) by borrowing the photo slot: `editPending()` + `commitCurrent()`, restoring the set's filter.
  So Rotate and a filter change on the grid cost a full render per page (~0.2-0.5 s for a 12 MP photo); a
  filter change redoes only pages whose filter differs.
- `retake()` / `replaceIndex`: Retake on a page reopened with Edit Corners must replace *that* page with the
  new photo's result, but `setPhoto()` resets `editIndex`, and `commitCurrent()` with `editIndex` set reuses the
  *stored* photo's JPEG. So `retake()` moves `editIndex` into `replaceIndex`, which survives `setPhoto()`;
  `commitCurrent()` then encodes the new photo and writes it at `replaceIndex`. Back (`dropPhoto()`),
  `editPending()`, `discard()` and the grid's "+" clear it, so a cancelled Retake cannot make a later "+"
  overwrite a page.

**Result preview (Qt host).** Done on the review renders the page (`commitCurrent()`, filter and rotation applied,
curve-flattened) and the grid then shows it at once; `ScanDialog.qml` also lays that finished page over the grid for
~1.3 s (eases in 220 ms, holds 800 ms, fades 250 ms; `scanPreview*` tokens), served full result scaled to fit by
`image://scan/result/<index>/<revision>` (`SumiHost::scanResult`, `ScanProvider`). It is not a step: no input, the grid
under it is live, Done stays one tap. `forward()` records `previewTarget` (the reopened page's index, else the new
last); `refresh()` starts the play when the grid arrives with that page present. The render itself runs on the GUI
thread (as before), so the preview starts when the render ends, not earlier. Never read `state.revision` from
`scanState()`: that map has no such key (use `canvas.scanRevision`) - the assignment error aborted `refresh()`.
Grid thumbnails were already the processed result (`PendingScan::thumbnail` is made from `result`).

**Source of a page.** `ScanModel::setPhoto(photo, fromCamera)` and `PendingScan::fromCamera` record whether a page
was taken or imported, so a reopened page (Edit Corners) shows the right button. Desktop: `cameraCapture()` (and the
ugui CameraDialog result) is camera, the file picker is an import. iOS: the Take Photo / Photo Library sheet decides
(`iosLastPickWasCamera()` in `ioshelper.m`). Android's chooser mixes both and counts as camera. **Back** on an
import returns to the grid, or cancels the scan when the set is empty; it never reopens the camera.

**Filter and rotation on the review.** Rotate only changes the photo in hand's `quarterTurns`; the filter is still the
set's: the page in hand takes it at once and the other pages are `restyle()`d once, when the review is left
(`applySetFilter()`), not per click. So the review never renders anything extra; the full per-page redo of the grid
(see `restyle()` above) stays confined to grid edits.

### Scan feedback ("Detected badly")

Settings > Advanced > Expert > **Scan feedback** (`scanFeedback`, default off) adds a **Detected badly** button to the
Qt review of a fresh capture. Tapping it (only then) writes the ORIGINAL photo (a JPEG file's own bytes, a camera
frame encoded at q95) and a JSON sidecar `scan-<date>-<time>-<n>.{jpg,json}` into a report folder, and shows "Saved
for review". The JSON holds `detectedQuad` (what detection gave), `userQuad` and `edgeBend` (the four sides' bends, top/right/bottom/left; both rewritten with the user's final corners
when they press Done, Back, Retake or cancel), `imageWidth/Height`, `filter`, `quarterTurns`, `source`
(camera/import), `appVersion` (`SCRIBBLE_REV_NUMBER`), `platform`, `timestamp`. Reopened pages have no detection of
their own, so the button is not shown for them. Code: `scanReport()` / `writeScanReportJson()` in `qthost.cpp`.

- **iOS**: `<app Documents>/Scan Reports/`. `UIFileSharingEnabled` and `LSSupportsOpeningDocumentsInPlace` are already set
  in `sumi-qt/ios/Info.plist`, so it shows in the Files app under Sumi and over USB. Pull it with
  `ifuse --documents de.gipflig.sumi /mnt/ipad && cp "/mnt/ipad/Scan Reports/"* .` or
  `pymobiledevice3 apps pull de.gipflig.sumi "/Documents/Scan Reports" ./reports`.
- **Desktop**: `scan-reports/` in the config folder (beside `sumi.xml`, e.g. `~/.config/sumi/scan-reports/`; beside the
  binary in a Debug / portable build).
- Never inside the library.

While a capture is out (camera dialog, file picker, the iOS sheet or camera), the grid is the step shown, so a
cancelled capture simply leaves the set and its "+" on screen; with no pages yet that is a grid holding only
"+" (Done disabled).

To drive this in the agent display, `SUMI_CAMERA=none SUMI_FILE_PICKER=fixed:/path/photo.jpg` makes every
capture, Add More included, return that photo at once.

### Curved pages (Qt host's corner editor)

A page that is not lying flat (a book page, paper on a bumpy surface) has curved sides. Each side of the quad
has a **handle**, starting in its middle; dragging it bends that side through it, and it moves freely: across
the side sets how far the side bows, along it where the bow peaks (a page curling up toward the spine peaks
off-centre). A small **reset** chip (an undo arrow, `ic_menu_undo`) appears just inside a bent or moved side's
handle and makes the side straight with its handle back in the middle. It was the `straighten` symbol until
the user found it read as a ruler. The flattening then maps the region bounded by the four curved sides onto
the flat page.

![corner editor: four bent sides, their handles and straighten chips](images/scan-curved-edges.png)

- **Curve model** (`ulib/imagewarp.h`, "curved sides"): two numbers per side, `edgeBend[4]` (top, right,
  bottom, left; + outward, 0 straight, clamped to `MAX_EDGE_BEND` 0.3) and `edgeShift[4]` (where along the side
  the handle sits: 0 the middle, + toward larger u or v, clamped to `MAX_EDGE_SHIFT` 0.4 so the handle stays
  in the middle 80%). The curve lives in the **rectified space** - the unit square that `unitToQuad(quad)`
  maps onto the photo - and offsets the side only along its outward normal by `bend * edgeBow(t, shift)`:
  two parabola halves, 0 at the corners and 1 at `0.5 + shift`, meeting there with zero slope. With shift 0
  that is the single parabola `4t(1-t)` the first version had, so its pages come out the same. In the photo it
  is that curve through the homography, so a bent side keeps the photo's perspective. Both numbers are in
  unit-square units, so they follow the corners when they move.
  **Why normal-only, not a Bezier through the handle**: a quadratic Bezier with its middle point at a shifted
  handle also moves points *along* the side, so dragging the handle sideways would stretch the page's content
  toward one end. The half-parabolas keep `x(u) = u` on the top and bottom (and `y(v) = v` on the sides): the
  peak moves, the content does not. Its curvature jumps at the peak, which is invisible at these bends.
- **Warp** (`warpBentQuadRGBA()`): destination (u, v) -> Coons patch of the four sides **in the rectified
  space** -> homography -> photo. Because the corners never move, the patch reduces to
  `(u + u*right*bow(v) - (1-u)*left*bow(v), v + v*bottom*bow(u) - (1-v)*top*bow(u))` (each side's `bow` with its
  own shift), which is exactly `(u, v)` with every bend 0, so straight sides are exactly the plain homography. **Why not a Coons patch in the photo**: with straight
  sides that is bilinear, not perspective - it would bend every straight scan's text lines toward the near
  edge. Same bilinear taps, box supersampling (`autoSupersample()` from the straight quad), premultiplied
  alpha and 16-band `ThreadPool` split as `warpPerspectiveRGBA()`; the row output (`writeAccumRow()`) is shared.
  `ScanModel::render()` takes the incremental-homography path when no side is bent and the Coons path when
  any is. Output size (`bentQuadOutputSize()`) measures the curved sides' arc lengths, the chords when straight.
- **Handles**: `edgeHandlePoint()` puts a side's handle at H(middle + shift * axis + bend * normal), which is
  the curve's peak; `edgeHandleForPoint()` maps the pointer back through H^-1 and reads bend (across) and
  shift (along) there, clamped. Past the horizon H^-1 lands on the far side of the plane (the homogeneous w
  changes sign from the page's), so it returns false and the QML leaves the handle where it was. The first
  version moved the handle only along the normal, pinned to the middle; the user asked for it to be movable.
- **Not modelled**: foreshortening *along* a curved side (a book page curving away near the spine has its text
  compressed horizontally there). The Coons patch spreads content evenly along each side. mzucker's
  page_dewarp fits a cubic sheet from the text lines, which would be the next step if that shows.
- **Storage**: `ScanModel::edgeBend`/`edgeShift` and `PendingScan::edgeBend`/`edgeShift`; `setPhoto()` resets
  them, `commitCurrent()` and `editPending()` copy them, so Edit Corners reopens a page with its curves, and Rotate / filter changes
  (`restyle()`) redo it with them. The ugui `ScanDialog` has no side handles; its bends stay 0.
- **Host API**: `ScanState::edgeBend`/`edgeShift`, `scanSetQuad(quad, edgeBend, edgeShift)`, and three pure
  helpers the QML calls live while dragging so the curve math stays in ulib: `scanOutline()` (24 segments per
  bent side, 1 per straight one), `scanEdgeHandles()`, `scanEdgeHandleFor()` (bend and shift for a point, false
  past the horizon; `SumiCanvas::scanEdgeHandleFor` returns them as a point's x and y, or undefined). The scan
  report JSON has `edgeShift` beside `edgeBend`.
- **QML** (`ScanDialog.qml`, corner overlay only): `dragIndex` 0-3 is a corner, 4-7 a side handle. A press
  anywhere grabs the nearest of the eight handles and it moves `scanDragRatio` of the pointer's travel, as
  corners do; the loupe follows the dragged handle. Side handles look like the corner handles plus a bar
  along the side (`scanEdgeHandleMark*`). The reset chips (`scanEdgeReset*`, 36 px) sit above the drag area,
  so tapping one is not a drag; they hide while anything is dragged. The edits are local while dragging and
  sent on release, as before.
- **Not done**: the quad detector does not propose curved sides (it fits straight lines; on a strongly bowed
  page it may put a corner off the page, as the test photo shows); the per-side `edge pixels between corners`
  refit already has the data to fit a parabola instead.

Measured (standalone `scantest`, -O2, 12 MP photo to 2200x1557): homography 49 ms, curved 64 ms threaded, 218 ms
single-threaded. The render still runs on the GUI thread at Done (as before, together with enhance); the live
drag only computes outlines (a few hundred points).

Tests (`scribbletest/scantest.cpp`, `testBentWarp()`): straight sides through the Coons path match
`warpQuadRGBA()` within 1 per channel (supersampled and not); handle -> bend and shift round trip; each handle
lies on its side's curve; a centred bow is `4t(1-t)` and a shifted one peaks at the handle; a bent side's
points move only across it. A grid page bent along all four sides, with three handles off-centre, and
photographed in perspective (`makeBentGridPhoto()`, inverse patch by Newton) flattens with every grid line
within 1 px of where it belongs (0.29 px measured), while the plain homography leaves it 8.7 px off and the
same bends with every handle centred 7.3 px - both themselves checks, so the fixture cannot silently stop
being bent or shifted. With `edgeBow()` ignoring the shift, five checks fail.

Moving handle verified in the agent display (Qt build, a PIL photo of a ruled page whose top peaks at 70% of
its width): the top handle dragged right and up sat on the page's peak with the outline following the
asymmetric edge; the reset chip straightened and recentred it; bent again, Done flattened the ruled lines.

![the top handle moved to an off-centre peak, with its reset chip](images/scan-curve-handle-moved.png) `SCANTEST_DUMP=dir` writes `bent-photo.png`, `bent-flattened.png`,
`bent-homography.png`.

Verified in the agent display on a generated photo (ruled page with handwriting, bowed with a cosine rather than
the app's parabola, in perspective, on wood): corners moved onto the page, sides bent by their handles with the
outline following live, Done; the same photo scanned with straight sides for comparison - the straight one keeps
the bowed lines, the curved one comes out flat. Edit Corners reopened the curved page with its curves; the left
side's chip straightened just that side; Done inserted both as images and one Ctrl+Z removed them.

![inserted: straight sides (top, lines still bowed), curved sides (bottom)](images/scan-curved-result.png)

Where the photo comes from is per platform (`ScribbleApp::scanDocument()`); in every case a
`pendingScan` flag on `ScribbleApp` diverts it into `ScanDialog`:

- **Android** - `insertImage()`'s picker, which is already a chooser merging every
  `MediaStore.ACTION_IMAGE_CAPTURE` activity with the gallery (`MainActivity.getImage()`). The installed
  camera app does the capture, so this needs **no Play Services and no CAMERA permission**.
- **iOS** - `showScanImagePicker()` (`ios/ioshelper.m`): a Take Photo / Photo Library action sheet when
  `UIImagePickerController` reports a camera, the library directly when not (simulator). The camera
  picker cannot reach the library, hence asking first. On iPad the sheet is a popover and must be given
  an anchor, or presenting it throws. Camera photos arrive sideways with an EXIF orientation that
  stb_image ignores, so the picker delegate **redraws any non-`Up` image upright** before encoding - this
  also fixes rotated library photos for plain Insert Image. Needs `NSCameraUsageDescription` in both
  iOS plists, or iOS kills the app when the camera opens.
- **Desktop** - `Camera::list()` (`camera.h`); if it finds anything, `CameraDialog` shows a live preview
  with Capture, a camera combo when there are several, and Choose File... to fall back to the picker.
  No camera means the file picker, exactly as before. `SUMI_CAMERA=none` skips the camera; with
  `SUMI_FILE_PICKER=fixed:/path/photo.jpg` that drives the whole dialog in the agent display without
  opening the host's webcam; `SUMI_CAMERA=fail` instead offers one camera at a path that does not exist, to
  see the dialog's failure path. Backends, all with the largest frame size the
  camera offers, since a scan wants pixels:
  - Linux `linux/camera_v4l2.cpp` - raw V4L2 mmap streaming, MJPEG preferred over YUYV (bandwidth limited
    to a few fps at full size). Filters on `device_caps`, because a UVC camera exposes a second
    metadata-only `/dev/videoN`. Verified on an eMeet Nova: 1920x1080 MJPEG at ~26 fps, live preview,
    Capture into `ScanDialog`, and the device is closed again on both Capture and Cancel.
  - Windows `windows/camera_mf.cpp` - Media Foundation source reader asked for RGB32 with
    `MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING`, so it inserts the MJPEG/NV12 decoder itself. **Not yet
    compiled or run** - written without a Windows toolchain.
  - macOS `macos/camera_avf.m` (plain C interface, so no Objective-C++ rule) + `macos/camera_mac.cpp`.
    Needs `NSCameraUsageDescription` in `macos/Info.plist`, and the `com.apple.security.device.camera`
    entitlement once the app is signed with a hardened runtime. **Not yet compiled or run.**
  - everything else (wasm) compiles the stub in `camera.cpp`, which lists no cameras.

  **MJPEG trap:** UVC webcams may omit the Huffman tables (DHT) from each frame, and stb_image does not
  fail on that - it decodes noise. `decodeMjpegFrame()` inserts the standard Annex K tables when a frame
  has none (checked: without them stb's output differed from the original by 466832 summed byte values,
  with them by 0).

The `pendingScan` flag must be checked in **two** places: Android and iOS post an `INSERT_IMAGE` event,
but the desktop picker returns a filename and calls `insertImage(filename)` directly, never touching that
event - miss it and desktop silently inserts the raw photo. `insertImage()` clears the flag so a
cancelled picker cannot hijack a later plain image insert.

Output is either an element (`ScribbleArea::insertImage()`, unchanged) or a page background. The page
path follows the same convention as PDF import - image in `ruleNode`, `write-std-ruling` removed,
`write-no-dup` added, `isCustomRuling = true` - but goes through `ScribbleDoc::insertPage()` rather than
writing a file, so it gets undo and sync. Page size comes from the *current page's width* with the
height following the scan's aspect ratio: a scan has no physical scale (`UNITS_PER_POINT` is a PDF
points conversion and is meaningless here), and matching the document keeps scrolling and zoom consistent.

Known gap: a scan of ruled paper leaves `yRuling == 0`, so `Page::yruling(true)` falls back to
`BLANK_Y_RULING` and the ruled tools (insert space ruled, select ruled, ruled eraser) snap to a spacing
unrelated to the lines in the image. The detector's Hough pass already has the data to fix this.
