# Paper: page size, dotted paper, page layouts

# Default page size

New pages take `pageWidth`/`pageHeight` from the config. `askDefaultPageSize()` asks once at startup
(`pageSizeAsked`, so existing installs are asked too) whether that is **A4 or Letter**, with the one the
locale suggests first (`localeUsesLetter()`: `LC_ALL`/`LC_PAPER`/`LANG`, then `SDL_GetPreferredLocales`
where the SDL branch has it - the Windows and macOS branches do not, so those fall back to A4 first).
It replaced a screen-derived default, the display turned portrait, which on a 16:9 monitor is a 0.56
strip. Since pages grow as they are written on, the width, i.e. the shape, is all this really decides,
and a tablet gains nothing from the screen's shape either - so the prompt offers paper only.
Preferences > General > Default page size (`type="pagesize"`, handled specially in `ConfigDialog`, as it
writes two values) offers A4, Letter, their landscape forms and the screen size; a size set any other
way shows as Custom and is left alone on OK. Paper sizes are `RulingDialog::predefSizes`, shared with
Page Setup. The startup Untitled document predates the answer, so it is recreated if still untouched.

# Ruling spacing in real units

Page units are 150 per inch (A4 = 1240 wide), so the presets in mm: Wide ruled 45 = 7.6 mm, Medium 40 = 6.8 mm,
Narrow 35 = 5.9 mm; Coarse grid 35 = 5.9 mm, Medium 30 = 5.1 mm, Fine 20 = 3.4 mm. There is no unit bug - they are as
intended, just compact: real paper is college ruled ~7.1 mm, wide ~8.7 mm, grid 5 mm (Coarse grid is already above it).
"Wide" is thus between college and wide ruled, and the only sizes a user with large handwriting has beyond it are
custom ones. Raising the presets would change what "Wide ruled" means for existing documents' next pages, so they
were left alone; recommendation: add a larger tier (~52 units = 8.8 mm, plus a ~45 grid / 9 mm) rather than moving these.

# Dotted paper

`PageProperties::dotRadius` > 0 turns a standard ruling into dots of that radius (page units):
dots at the intersections when both `xRuling` and `yRuling` are set, dotted lines along the one
ruling that is otherwise (pitch `max(4r, 4)`). `Page::generateRuleLayer()` builds all dots as **one**
filled `SvgPath` (a node per dot is thousands of nodes on a fine grid), with `shape-rendering="auto"`
overriding the rule group's `crispEdges`. Stored as `dotradius` on `contentNode` - written only when
set, so lined pages are byte-identical and older builds simply show lines - plus the `dotRadius`
config default, a `dotradius` attribute on `<pagechanged>` (sync), and an optional 8th field in
`recentPageRulings`. Page Setup has a Dot Radius spin box and four dotted presets, appended *after*
index 7 of `predefRulings` because the document list indexes that table by its own 1-7; radii live in
the parallel `predefDotRadii` since the table is `unsigned int`.

# Music staves

`PageProperties::staff` (and `RulingFrame::staff`, `RulingRegionParams::staff`, `PageLayout::staff`) turns
the y ruling into music paper. **`yRuling` is then the height of one staff band, not a line pitch**: a band
is `STAFF_BAND_SPACES` (9) staff spaces tall, the staff of `STAFF_LINES` (5) lines sits centred in it
(`staffLineOffset()`, `rulingregion.h`, shared by page, region and previews), so the staff space is
`yRuling/9` and a band is one "line of writing" for every ruled tool (insert lines, ruled select, reflow). The
presets use 144 (space 16 = 2.7 mm at 150 units/inch, 12 staves on A4, 11 on Letter). A staff has no x
ruling, no dots (`sanitize()` and the page loader force both to 0) and no margin line in the presets.
- Storage: `staff="1"` on the page's `contentNode` and `__rrstaff` on a region, **written only when set**, so
  other pages are byte-identical and an older build just shows plain lines at the band height. Also on
  `<pagechanged>`/`<regionchanged>` (sync) and in the undo persistence items, the `staffRuling` config
  default, and an optional 7th field of a saved layout string (`customPageLayouts`, `recentPageLayouts`).
- `Page::generateRuleLayer()` draws all staves as **one** path (class `staffrule`) in the ordinary rule group,
  so night mode (render-time `ColorMap`), PDF/SVG export and page thumbnails need nothing of their own.
  Regions use `RulingRegionParams::linesPath()` (clipped staff lines, phased from the region's top-left like
  its other lines; unlike plain lines a line on the outline's extreme edge is dropped, not kept).
- UI: Page Setup's ruling combo has "Music staves" (`RulingDialog::STAFF_PRESET`; the flag lives in
  `staffPreset` since the presets are numbers and survives editing Y Ruling), the Add Page grid has a "Music"
  tile under Special, and the Paper Patch panel's kind dropdown has Music (switching converts the number
  between a line pitch and a band by `9/2.5`; its slider has its own 63-270 range).
- Previews (`rulingSVG`): a thumbnail whose staff space is under `MIN_LINE_SEP` draws only each staff's
  middle line, since five lines a pixel apart are a smear; the 1:1 window and lens draw all five.
- Known gaps: the centre-on-line marker and snap to grid still snap to band boundaries (the gap between
  staves), not to a staff line - they follow `yRuling` like everything ruled. Page Setup has no spinner for the
  staff space itself, only the band height. The strings are not in `strings.xml` (neither are the other
  layout names), so they are English until translated.

# Change Margin (overflow menu)

"Change Margin..." (`actionChange_Margin`, overflow popup after Convert to Subpage) opens `MarginDialog`
(`rulingdialog.cpp`) to set the current page's margin line in **line heights** (`marginLeft / yRuling`).
- Shown only while the page has a margin: `UIState::pageHasMargin` (`marginLeft > 0`, `yRuling > 0`, not staff,
  set in `ScribbleArea::updateUIState`) drives `Action::setVisible` in `MainWindow::refreshCommonUI`; hidden on
  whiteboard rx-only. Ruling regions have no margin, so only the page's own is edited.
- A "Snap to whole lines" checkbox, **on by default**, rounds the value to integers (min 1) and sets spin step 1;
  off allows free values (min 0.25). A step from a fractional value lands on the whole line in its direction
  (2.5 up -> 3, not 3.5 rounded to 4). The dialog opens on the page's true margin (e.g. 2.50) and only snaps once
  the value or the toggle changes, so OK without touching anything is a no-op (no undo step).
- Live preview is `createPagePreviewNode()` (no lens, it would cover the margin), rebuilt on every change.
- OK is `ScribbleDoc::setPageProperties(&props, false, false, false)` with only `marginLeft` changed: one undo
  step (a `PageChangedItem`), verified by Ctrl+Z restoring the old margin. Strings are in `strings.xml`.
- Known gap: margins are capped at 80% of the page width; the action reuses the Page Setup icon.

# Page layouts (Add Page popup)

`addpagemenu.cpp`. The popup opens on a short row - **"Same as previous"** first, then the document default
(only if it differs), the last two layouts used (`recentPageLayouts`), and a "+".
"Same as previous" (`previousPageLayout()`) is the ruling of the current page, i.e. the one the new page is
inserted after, read from `Page::getProperties()`: x/y ruling, margin, dots, staff. It is the first tile and
so the default choice (the entries it equals are dropped from the rest of the row). It carries the **ruling
only**: the size stays "document default" (a page grown by writing, or a PDF/scan page, has a size that was
never a layout choice), and **ruling regions (Paper Patch) do not carry over** - a patch is a local fix to
one page's paper, not its layout. Falls back to the default layout if there is no such page.
The page it reads is the nearest one at or before the current page that is **not an image-only page** (`previousRuledPage()`:
`hasImageBackground()` with no x/y ruling - a PDF/scan page, whose empty ruling says nothing about what the user
writes on), so a page added after an imported PDF page copies the last real ruling before it; an all-PDF document
falls back to the default. Convert to Subpage's chooser (same `LayoutChooser`) gets this too.
**The popup's short row is at most 3 tiles wide and 2 rows tall** (`RECENT_COLS`/`RECENT_ROWS`; "More" always takes
the last slot, extra tiles are dropped). **Tile labels use the ruling dialog's preset names** ("Coarse grid", "Wide
ruled"; `layoutPresetName()` matches x/y ruling and dots-or-not, margin ignored, via `RulingDialog::presetName()`,
the same function that fills Page Setup's combo); only a layout that is no preset keeps "Grid 36" style labels. The "+" switches the same popup to the full grid: 13 built-in
layouts (three each of Lined, Squared, Dotted, then Special's four - Plain, Dotted lines, Wide margin, Music), then the user's custom layouts
(`customPageLayouts`) and a "New layout" tile. Both views are built on open and only toggled visible
afterwards - rebuilding from the "+" handler would free the widget being dispatched to.
Right-click / long press edits a tile in `RulingDialog` layout mode; a built-in is fixed, so its edit
is saved as a new custom layout.

- **A layout is geometry only; colors come from the document** (`layoutToProps()` reads
  `pageColor`/`ruleColor` from `doc->cfg`, which the theme writes). The old presets hardcoded blue,
  which put light-theme blue rules on dark paper. Page Setup's presets now take the rule color the
  same way, and layout mode hides the color pickers.
- **Each tile is split**: the whole page on the left (only its own width), the rest a window onto the
  ruling at 1:1 - page units times `ScribbleView::getScale()`, which maps straight to UI units.
  `rulingSVG()` is one renderer for thumbnail, 1:1 window and lens, parameterised by a `PageMap` and a
  rect-or-circle `Clip`; only thumbnails thin lines.
- **1:1 views are phased to the cells, not the page origin** (`cellPhase()`, and the lens centres on
  a cell middle). From the page origin a coarse grid could show a single dot or one line - nothing
  that conveys the size of a square. Lined pages without vertical rules start at the margin instead.
- `RulingDialog` puts the preview **beside** the controls (it sat above them and was squeezed), with a
  magnifier lens at 1:1, except in the scrolling phone layout, where it stays on top.

# The "+" menu beside Add Page

`AddPageMenu::createAddMenuButton()` (`addpagemenu.cpp`): a `ic_menu_plus` toolbutton right after Add Page
in both places Add Page lives (the vertical toolbar's `addPage` entry and the floating file-ops panel),
opening an arrow popup of "add things to this page": Patch, Scan Document, Insert Document, Insert PDF, Insert Photo. (The Add Page popup itself ends with Scan Document as Page, Insert Document... and Insert PDF... - pages from a native file / a PDF, after the current page, one undo step; `createAddPageButton` takes the list of actions.) They are
their own `MainWindow` actions (`actionAddPatch/Scan/Document/Photo`, `addMenuActions()`) because the wording
differs from the overflow menu's; each forwards to an existing flow:

- **Patch** triggers `actionRulingRegion` (Paper Patch, ruling-regions.md).
- **Scan Document** is `scanDocument(false)`, the scan-and-place flow (document-scanning.md).
- **Insert Document** is `ScribbleApp::insertDocumentContent()`: file picker for a native `.svgz/.svg/.html`, asks
  which page when there are several (like Insert PDF), then `ScribbleArea::insertPageContent()` clones that page's
  elements (real, editable strokes; its ruling stays behind) into a Clipboard and `doPasteAt` centres it on the view,
  selected, one undo step; content bigger than the page is shrunk by the "external" rule.
- **Insert PDF** is `ScribbleApp::insertPdfAsImage()`: system file picker for a PDF, then ONE page of it
  becomes an image on the current page (content, unlike the Add Page popup's Insert PDF, which adds pages).
  A multi-page PDF asks which page (a `TagNameDialog` with a page number, 1 suggested, clamped to the range);
  a single page goes straight in. Rendered with `PdfImport::Renderer` at `pdfImportDPI`, placed through
  `ScribbleArea::insertImage(image, below, fitWidth, fitHeight)` at the PDF page's real size
  (points * `UNITS_PER_POINT`) shrunk to fit the page - a photo is capped at half the page, a PDF page may
  fill it. One undoable paste, selected afterwards so it can be moved.
- **Insert Photo** is `insertImage()` (file picker / Android image chooser).

There is no Paper entry any more (it opened the Add Page popup, which the Add Page button already does);
`AddPageMenu::showAddPagePopup()` and its closure are now unused.

Like Add Page, the popup opens on press (a popup shown on release is closed by that release). 

The chooser (recent row + grid) is a `LayoutChooser` that the Add Page popup and `chooseLayout()` (a dialog,
used by Convert to Subpage - ruling-regions.md) both host; they differ only in what a pick and a close do.
Its entries come from `recentChooserEntries()` / `gridChooserEntries()`, which the Qt host's chooser reads
as well (qt-spike.md "Add Page chooser"), so change what the chooser offers there, not in the widget code.

# Page growth: empty lines below the writing

`ScribbleArea::growPage()` grows a page (`growDown`/`growRight`) when ink comes within the trigger of its
edge, to the end of the line holding the lowest content plus **`growExtraLines`** empty lines (config,
float, default 2.5 - the old hard coded `GROW_EXTRA`; "Empty lines below writing" in Preferences >
General). Unruled pages count 40 unit steps (`GROW_STEP`) as lines. The trigger keeps its old ratio to the
kept lines (`GROW_TRIGGER/GROW_EXTRA` = 1.625/2.5), so the defaults behave exactly as before and fewer kept
lines also wait longer before growing. `heightForContent()` is the one formula, shared with the collapsed
height below. Expand Down / Expand Right and Insert Space still use the constants.

# Collapsed page ends (experimental, `collapsePageEnds`, default off)

In the vertical layout, pages that are not in focus are laid out and drawn only down to
`heightForContent(content bottom)` - what the page would be had it just grown for its lowest ink - so a
document of mostly empty page ends scrolls tight. **Display only**: no page is resized, nothing goes in
the undo history, saving, export, sync, thumbnails and the sidebar see the full page.

- **Layout**: every layout function (`getPageOrigin()`, `dimToPageNum()`, `updateContentDim()`,
  `keepPageAtMiddle()`, `drawImage()`) uses `pageLayoutHeight(page)` instead of `Page::height()`; it reads
  `collapsedHeights` (by `Page::uid`), so the layout changes only when `updateCollapsedPages()` rebuilds it.
  `Page::draw(..., shownHeight)` clips the page at that height (bottom only) and puts the drop shadow
  there. `drawThumbnail()` sets `fullPageLayout` (and the current page origin to match) so the saved
  thumbnail is the whole page.
- **Focus** = the page at the middle of the view (`dominantPageNum()`, the current page). After the view
  has not moved for `FOCUS_EXPAND_DWELL_MS` (700 ms; every pan restarts the timer, and it waits while a
  finger is down, a fling runs or any edit is in progress) that page joins `expandedPages`. A press that
  starts any tool other than pan expands the pressed page at once (anchored on itself, so the press stays
  where it was on the page). **A finger tap on a collapsed page** (`expandTapped()`,
  from `doTouchTap()`) expands that page as the finger lifts, unless it hit a link, tape or shape, or dropped a
  selection; the expand button (`doTouchButton()`) comes before all of those. **Never on the press**: it did
  that until 2026-12-23, and as scrolling is one press after the other, every swipe opened the page it landed on.
  A tap that only stopped a fling (`panStoppedFling`) opens nothing. **After a finger scrolled there is no dwell
  expand either** (`touchScrollView`): the pauses between swipes are longer than any wait that does not feel slow.
  The dwell stays for the wheel, the scroller and jumps to a page. Only the tapped page expands,
  anchored on itself: the content under the finger and everything above stay put and only what is below
  its shown end moves down; expanding pages above the finger would move it. A tap in the gap below a
  page's shown end, or on a page with nothing collapsed, changes nothing (a finger that draws goes through the
  tool path above). Pinned by
  `collapsePressTest`. An expanded page collapses again only once **no part of it is in the view**
  (and it is not the page being edited) - a visible page never shrinks.
- **A new page starts whole** (user, Dec 2026: "like I tapped it"). `ScribbleDoc::insertPage()` calls
  `keepNewPageWhole()` in every view before the layout is updated and again after `gotoPage()`: the page is
  expanded and stays in `unseenNewPages` until it has been in the view once, because on the way there it counts as
  out of view and would collapse. From then on it is an ordinary expanded page. Pinned by `collapsePressTest`.
- **A visible page never shrinks, zooming included.** `zoomTo()` sets the zoom and then pans back to the zoom
  point; the layout used to be updated in between, by a view that far down a long document is pages away, so
  the page on screen counted as out of view and collapsed (at 90% on page 20; page 2 never shows it). Now a
  `ScribbleView::ViewChange` guard spans every view change of more than one step (zoom, buttons, snaps, pinch
  cancel) and `viewChanged()` - collapsing, the current page - runs once, on the final view. **Any new code
  that sets the zoom and pans separately needs the guard.** A pinch (`pinchZooming`) holds the layout until
  the fingers lift, for pages that leave the view too: the Qt host shows a scaled copy of the canvas
  meanwhile (`hostPinchPreview`), which is only right while the layout is the one copied. `shownPages` (seen
  since the last update) keeps a page first measured while visible from shrinking then; it collapses once it
  has left the view.
- **Never moving the viewport**: `updateCollapsedPages(anchor)` records the anchor page's origin (the
  page in focus, or the page being expanded), rebuilds the map, and pans by the anchor's origin change, so
  pages above changing size (one collapsing as it scrolls off the top) do not move what is on screen.
  Expanding the page in focus moves nothing above its end: only what is below it is pushed down (the page's
  hidden end appears there), which is the point. Then `repaintAll()` + `invalidateLayer()`: the canvas
  layer (canvas-layer.md) must not be shifted after a layout change, it is redrawn whole.
- **Which pages collapse**: not those with an image background (a PDF or scan is the size of its image),
  not one whose content is unknown. What is known is `Page::contentExtent()` (below). A page never measured is
  loaded for it only when within a view height of the view (it would be loaded to be drawn anyway), or when
  other pages collapsing brings it into the view: measured before it is painted, not after. An empty page
  collapses to one line plus the kept lines.
- `updateCollapsedPages()` runs from `viewChanged()` (every scroll frame - one O(pages) pass; the map is only
  rebuilt when a height changed) and `pageSizeChanged()`; turning the option off (or another view mode)
  expands everything the same anchored way.

Open: the horizontal layout does not collapse widths; zoom to fit height judges the full page; a one
finger pan cancelled mid gesture (`panZoomCancel()`) returns to its start in document coordinates, which a
collapse during that gesture shifted (a pinch holds the layout, so not there).

## Marking a collapsed page

`collapsePageCue` (`ScribbleArea::CollapseCue`; Settings > Advanced > Display, "Hidden page end marker"): 0
nothing, 1 folded underneath (two narrower sheet edges in the gap), 2 turned-up corner, 3 wavy edge,
**4 expand button** (default, the user's pick on 2026-12-22: a notch in the page's lower edge). A fade, zigzag teeth
and a dashed line were tried before and dropped ("the fade is hideous"), do not bring them back.
- Drawn by `drawCollapseCue()`, called only from `drawImage()` for a page laid out shorter than it is: a page
  whose content reaches its end shows nothing, and thumbnails (`fullPageLayout`), export and saving never
  come through there. A few paths per collapsed page, no image or offscreen pass, and on a scroll the
  canvas layer shifts it like the rest.
- **The folded sheets are in the gap below the page, never past it**: the next page is drawn afterwards and would cover it.
  So `drawImage()` also draws a page when only the gap after it is dirty; a strip uncovered by a pan can start there.
- Colors: the canvas background `drawImage()` was given, and the page's own paper for the folded parts, as shown
  (night mode included), a step darker or, on dark paper, lighter. That is mixed in `drawCollapseCue()`: a
  translucent white layer blends in linear light and turned black paper mid grey. On dark paper the wave gets a lit
  edge, as its shadow does not show. The button has the floating toolbar's colors, from the Qt host
  (`Tokens.collapseButton*` -> `SumiHost::setCollapseButtonColors()`).
- **The expand button** (`collapseButtonRect()`) is on the page only, docked to its lower edge like a notch: a pill
  across the gap did not say which of the two pages it opens (user, 2026-12-22). It scales with the page, like
  everything on the canvas. `collapseButtonHit()` is tested at the start of `doPressEvent()` (pen, mouse, a finger that
  draws: the page opens, the tool does nothing; not with the pen button or eraser). A finger that pans opens
  the page with a tap anywhere on it (`expandTapped()`), and on the button even with something selected. For a finger the target is at least 44 px, never into the gap.
  Pinned by `collapsePressTest`.

## Unfolding

A page that expands unfolds in `EXPAND_ANIM_MS` (220 ms, eased out), its marker fading out on the way.
- **Drawing only**: `expandPage()` applies the expanded layout at once, and `drawImage()` alone uses
  `pageDrawnHeight()`, which hides what has not unfolded yet. So presses, pans and scroll limits never see a layout
  in between. Do not animate `collapsedHeights` instead.
- Only the distance to the bottom of the view is animated (`setExpandProgress()`): an A4 page is often two views
  tall, and a move over all of it leaves the view within a frame or two.
- Each frame redraws the whole view (the canvas layer cannot be shifted when only part of it moves).
- A press that writes expands without it, so nothing moves next to the pen.
- Pinned by the last checks of `pageExtentsTest`.

# Page extents cache

The layout of collapsed pages needs each page's content bottom, and measuring loads the page. So a scroll into
unvisited pages changed the layout (and moved the scroll bar) as they came near.
- **What is kept**: `PageExtent` (content bottom, ruling, image background), not collapsed heights: another
  `growExtraLines` needs no new measurement. It counts only for the page's `revision` and for the set of
  hidden layers it was measured with (`Document::hiddenLayersKey()`): hidden layers have no bounds.
- **Where**: `<hash>.extents` beside the undo history (`pageextents.cpp`), with its path key, file fingerprint,
  renames, deletes and cleanup ([undo-persistence.md](undo-persistence.md)) - never in the document. Doubles
  are written as their bits in hex, since Qt sets the user's locale. The last line is a hash of the rest.
- **Anything that does not check out is no cache** (other fingerprint, page count or version, damage): the
  pages are measured, a height is never guessed. `ScribbleDoc::openDocument()` loads it before the crash
  journal is replayed, so replayed edits outdate their pages through `revision`.
- **Written** after a save (new fingerprint), and on close or after idle measuring if something new was
  measured - then with the fingerprint from opening, so measurements never attach to a file someone else
  changed since, and only while the document is unmodified.
- **First open**: `scheduleMeasure()` / `measurePages()` load, measure and unload one page per timer tick once
  the view has rested 600 ms, and stop for any input, fling or edit. The layout is applied once at the end (or
  by the next pan), anchored, not page by page. Not in a shared session, which keeps references into pages.
- `.svgz` only: an `.html` document loads all its pages at open anyway.
- Two other things still load pages at open, cache or not: a restored undo history (every page its steps refer
  to) and an open Outline sidebar (every page). Loading does not change the layout, it only costs time.
- **Measured** (benchtest, Release flags, medians of 5 interleaved runs, 100 pages, 491 scroll steps of 120 px,
  reopened): frames in which a page changed height 94 -> 0, frame mean 1.32 -> 1.15 ms, p95 2.78 -> 2.22 ms.
  A first open scrolled at once, before anything was measured, still has the 94 (1.33 -> 1.26 ms, noise).
  The cues cost nothing measurable.
