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
  where it was on the page). **A lone finger pressed on a collapsed page** expands that page at once too,
  whether the press goes on to pan, tap or become the first finger of a pinch (`ScribbleArea::panPressed()`,
  a hook `ScribbleView::panZoomStart()` calls *before* it records the pan's starting origin, so the pan that
  follows starts from the expanded layout and never jumps). Only the pressed page (not every collapsed one):
  anchored on itself, the content under the finger and everything above stay put and only what is below
  its shown end moves down; expanding pages above the finger would move it. A press in the gap below a
  page's shown end, on a page with nothing collapsed, a pen or mouse pan, or two fingers landing
  at once changes nothing here (a finger that draws goes through the tool path above). Pinned by
  `collapsePressTest`. An expanded page collapses again only once **no part of it is in the view**
  (and it is not the page being edited) - a visible page never shrinks.
- **Never moving the viewport**: `updateCollapsedPages(anchor)` records the anchor page's origin (the
  page in focus, or the page being expanded), rebuilds the map, and pans by the anchor's origin change, so
  pages above changing size (one collapsing as it scrolls off the top) do not move what is on screen.
  Expanding the page in focus moves nothing above its end: only what is below it is pushed down (the page's
  hidden end appears there), which is the point. Then `repaintAll()` + `invalidateLayer()`: the canvas
  layer (canvas-layer.md) must not be shifted after a layout change, it is redrawn whole.
- **Which pages collapse**: not those with an image background (a PDF or scan is the size of its image),
  not one whose content is unknown. A loaded page is measured (`getBBox()`, cached in `pageExtents` by uid
  and `revision`); an unloaded page uses its cached measurement, and one never measured is loaded only
  when within a view height of the view (it would be loaded to be drawn anyway). An empty page collapses to
  one line plus the kept lines.
- `updateCollapsedPages()` runs from `doPan()` (every scroll frame - O(pages) with a hash lookup each,
  cheap next to drawing) and `pageSizeChanged()`; turning the option off (or another view mode) expands
  everything the same anchored way.

Open: the horizontal layout does not collapse widths; zoom to fit height judges the full page; a pan
cancelled mid gesture (`panZoomCancel()`) returns to its start in document coordinates, which a collapse
during that gesture shifted.
