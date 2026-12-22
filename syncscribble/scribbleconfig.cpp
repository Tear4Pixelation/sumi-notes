#include <stdio.h>
#include <stdlib.h>
#include <cmath>
#include "scribbleconfig.h"
#include "document.h"
#include "atomicfile.h"
#include <sstream>


ScribbleConfig::ScribbleConfig() : upconfig(NULL)
{
  init();
}

void ScribbleConfig::init()
{
  // set defaults
  //cfg["limitToolToSel"] = 1;
  // erase strokes covered by negative ruled insert space
  cfg["insSpaceErase"] = 1;
  // touch vs. cover for ruled eraser
  cfg["greedyRuledErase"] = 1;
  // apply erasers to images?
  cfg["eraseOnImage"] = 1;
  // leave a freshly drawn shape selected with its parameter handles up
  cfg["shapeEditAfterDraw"] = 1;
  // a shape-tool press outside the selection clears it and starts the shape (off: it only clears, as clearSelOnly);
  //  a press on one of the selected shape's handles still drags the handle
  cfg["shapeDrawThrough"] = 1;
  // hint shown in the history panel until the user has actually scrubbed once; cleared by using the
  //  feature rather than by dismissing it, so it cannot be waved away without being understood
  cfg["historyHintDone"] = 0;
  // show floating toolbar when selection is made
  cfg["popupToolbar"] = 1;
  // lasso drawn as a dotted line only, selection computed on release
  cfg["simpleLasso"] = 1;
  // automatically enlarge page if strokes added near or beyond edge?
  cfg["growDown"] = 1;
  cfg["growRight"] = 0;
  cfg["growWithPen"] = 1;
  // display only: pages out of focus are shown without their empty end in the vertical layout
  //  (ScribbleArea::updateCollapsedPages(), docs/agent/paper.md)
  cfg["collapsePageEnds"] = 0;
  // how a collapsed page end is marked, ScribbleArea::CollapseCue: 0 not at all, 1 fade, 2 torn edge, 3
  //  dashed fold line.  No preference for it: the alternatives are there to compare
  cfg["collapsePageCue"] = 1;
  // reflow w/ insert space tool ... always does live reflow now
  cfg["reflow"] = 1;
  cfg["separatorEndsReflow"] = 1;
  // if selection is cleared on cursor down, don't do anything until cursor up
  cfg["clearSelOnly"] = 1;
  // group strokes (by setting com.y of all to same value) based on time, proximity
  cfg["groupStrokes"] = 1;
  // ruled mode setting needs to be retained!
  cfg["ruledMode"] = 1;
  // pen width adjusted when zoomed so that it appears the same width to the user
  //cfg["scalePenWithZoom"] = 0;
  // ruled selector column detect mode: 0 = none, 1 = normal, 2 = aggressive (full page)
  cfg["columnDetectMode"] = 1;
  // save pictures as smaller size if scaled down
  cfg["savePicScaled"] = 1;
  // snap bookmarks near left margin
  cfg["snapBookmarks"] = 1;

  // input modes: 0 = ignore, 1 = pan, 2 = draw or zoom (multitouch)
  cfg["mouseMode"] = 2;
  cfg["singleTouchMode"] = 2;  // touch will be disabled if pen input is detected
  cfg["multiTouchMode"] = 2;
  // detected pen type (0 = no pen. -1 = detect on startup)
  cfg["penType"] = -1;
  // alternative to singleTouchMode,multiTouchMode - only used for android at the moment
  //cfg["touchInputMode"] = 0;
  // Pen button setup: see codes in scribblemode.h (17 = MODE_SELECT)
  cfg["penButtonMode"] = 17;
  // smoothing: tau = 0.5*inputSmoothing/mZoom for single pole IIR (simple exponential filter)
  // (was (n + 1)/2, where n is window size of Savitzky-Golay filter used for stroke smoothing); 0 disables
  // 0.5/mZoom is sufficient for iPad, 1.0/mZoom for Galaxy Note 10
  // web was 6, from before the curve fit existed and for browsers that rounded input to whole pixels; on an
  //  iPad it made strokes trail visibly behind the Pencil, so it now takes the native iOS value
  cfg["inputSmoothing"] = PLATFORM_IOS || PLATFORM_EMSCRIPTEN ? 1 : (PLATFORM_ANDROID ? 2 : 0);
  // RDP line simplification threshold in 0.05 pixel steps
  cfg["inputSimplify"] = 0;
  // fit incoming samples to a smooth curve instead of connecting them with straight segments.  The value
  //  is the strength: how many times the B-spline relaxation is applied, each pass taking another factor
  //  of 3 off the whole-pixel lattice noise in the input (1/3, 1/9, 1/27, 1/81) at the cost of one more
  //  sample of lag and more rounding of genuinely sharp corners.  0 disables.
  cfg["inputCurveFit"] = 2;
  // pen-up simplification of each new stroke (strokesimplify.h): 0 Off, 1 Invisible (default: within
  //  0.01 units, sub-pixel even at maximum zoom), 2 Balanced, 3 Aggressive
  cfg["strokeSimplify"] = 1;
  // Linux on sdl2-compat: use the Wayland backend when a Wayland compositor is present instead of the
  //  X11 backend sdl2-compat picks (which runs under Xwayland and delivers whole-pixel pointer positions).
  //  Off by default: the switch currently segfaults at startup - see CLAUDE.md "Sub-pixel input on Linux"
  cfg["linuxWayland"] = 0;
  // volume button setup (Android only?) - see volUp/DownActions in mainwindow.cpp
  cfg["volButtonMode"] = 0;  //PLATFORM_MOBILE ? 3 : 0;  // 3 = Next Page/Prev Page
  // hidden option to disable back button to address accidental palm presses
  cfg["backKeyEnabled"] = 1;
  // the Qt host keeps the screen awake while a document is open (iOS idle timer, SumiCanvas::setKeepAwake);
  //  the ugui app's SDL_DisableScreenSaver() is for as long as it runs, so it stays off there
#if SUMI_QT_HOST
  cfg["keepScreenOn"] = PLATFORM_MOBILE;
#else
  cfg["keepScreenOn"] = 0;
#endif

  // 1 = use Wintab instead of WM_POINTER if available; can we be sure WM_POINTER works for all USB tablets?
  cfg["useWintab"] = 1;

  // 1 = swipe in from edge of screen to pan - not very useful on windows since win 8 uses swipes
  // 2 = pen down off page pans (undocumented)
  cfg["panFromEdge"] = PLATFORM_MOBILE;
  // position of pen press event is bad on some platforms (e.g. my X1 Yoga)
  cfg["dropFirstPenPoint"] = 0;
  // set by the first pen sample carrying tilt (ScribbleInput::doInputEvent): the stylus reports tilt, so the
  //  chisel tip offers Tilt the chisel (ScribblePen::TIP_TILT)
  cfg["penReportsTilt"] = 0;

  // autoscroll (scroll if pen nears edge of screen when making or moving selection)
  cfg["autoScrollSelect"] = 1;
  // continuous zoom, or only discrete steps?
  cfg["continuousZoom"] = 0;
  // number of undo/redo steps per rotation around undo/redo circle
  cfg["undoCircleSteps"] = 36;
  // timer period in milliseconds
  cfg["timerPeriod"] = 33;

  // view mode: 0 = single page, 1 = continuous vertical scrolling, 2 = cont. horz.
  cfg["viewMode"] = 1;
  // 1 = center pages narrower than max width (or shorter than max height for horz scroll); 0 = left/top align
  cfg["centerPages"] = 1;
  // multiple document views
  cfg["splitLayout"] = -1;
  // after delay, completely hide scroller (1) or just dim (0)?
  cfg["autoHideScroller"] = 0;
  // show pen toolbar (several users have requested this be persisted)
  cfg["showPenToolbar"] = 0;
  // 0 = hide cursor in draw mode, 1 = system cursors, 2 = custom drawn cursor in draw and erase modes
  cfg["drawCursor"] = PLATFORM_MOBILE ? 2 : 1;

  // compression level
  cfg["compressLevel"] = 2;
  // save documents as a single file instead of one SVG file per page ... deprecated, not exposed in UI
  cfg["singleFile"] = 1;
  // save unmodified files (to update thumbnail and viewing position)?
  cfg["saveUnmodified"] = 0;
  // prompt before save
  cfg["savePrompt"] = 0;
  // autosave interval in seconds; set <= 0 to disable
  cfg["autoSaveInterval"] = 0; //120;
  // Use custom document list dialog to open and create documents
  cfg["useDocList"] = 1;
  // open and create documents from the tag browser (TagDocList) rather than the folder list (DocumentList)
  cfg["useTagDocList"] = 1;
  // doc list icon (thumbnail) size
  cfg["thumbnailSize"] = 140;
  // doc list sort order; 0 = name; 1 = last modified time.  Newest first by default: what the Qt home screen
  //  always showed before it had a Sort menu (docs/agent/qt-spike.md "Home screen")
  cfg["docListSort"] = 1;
  // disallow browsing out of base directory
  cfg["docListSiloed"] = PLATFORM_IOS;
  // show thumbnail in document list
  cfg["showThumbnail"] = 1;
  // resolution (DPI) at which PDF pages are rasterized on import; higher = sharper but much bigger
  cfg["pdfImportDPI"] = 300;
  cfg["libraryMigrated"] = 0;  // the one-time offer to copy old documents into the library was made
  cfg["pageSizeAsked"] = 0;  // the one-time question whether new pages are A4 or Letter was asked
  // encode imported PDF pages as JPEG instead of PNG - much smaller for scans, blurrier for text
  cfg["pdfImportLossy"] = 0;
  // importing a Noteful folder export: tag each notebook with its folder path (NotefulImport::ArchiveOptions)
  cfg["notefulFolderTags"] = 1;
  // the Import menu's "Limit memory": what a PDF or Noteful import may take on top of what the app uses
  //  (PdfImport::MemoryBudget); a page that would not fit is rendered at a lower resolution instead
  cfg["importLimitMemory"] = 0;
  cfg["importMemoryLimitMB"] = 512;

  // persistent undo (docs/agent/undo-persistence.md): how many undo steps (and as many redo steps) of a
  //  document survive saving and reopening, and the most its saved history may take on disk.  50 steps
  //  covers a working session's worth of strokes and erasures at a few hundred KB; the KB cap is what
  //  bounds a step that deletes pages full of images.  0 for either disables it.
  cfg["undoPersistSteps"] = 50;
  cfg["undoPersistMaxKB"] = 4096;
  // crash journal (docs/agent/crash-journal.md): unsaved edits written a few seconds after each change and
  //  replayed after a crash or kill; 0 turns it off
  cfg["crashJournal"] = 1;
  // in-memory undo cap (same doc, "In-memory cap"): the oldest steps are dropped once a document's history
  //  has more than undoMaxSteps steps or holds more than about undoMaxKB, whichever comes first; deleted
  //  strokes and pages are what the KB estimate is for.  0 for either removes that limit.
  cfg["undoMaxSteps"] = 1000;
  cfg["undoMaxKB"] = 10240;
  // save thumbnail to HTML file - currently only disabled when running tests
  cfg["saveThumbnail"] = 1;
  // always use first page for thumbnail (so it serves as a title page)
  cfg["thumbFirstPage"] = 1;
  // include rule lines when sending page
  cfg["sendRuleLines"] = 0;
  // only load page when we first need to draw it
  cfg["delayLoad"] = 1;
  // "Open where I left off": the open tabs come back (restoreTabs) and the one that was active is shown.
  //  Off: the app starts in the library with no tabs
  cfg["reopenLastDoc"] = 1;
  // warn if file appears to be modified outside of Write
  cfg["warnExtModified"] = 1;
  // 1 = read system clipboard when focused, 0 = don't read until paste attempted
  cfg["preloadClipboard"] = PLATFORM_DESKTOP;
  // display time range - want to disable by default for touch UI
  cfg["displayTimeRange"] = 0;

  // UI theme (chrome only, never the paper): 0 = follow the system's light/dark, 1 = dark, 2 = light
  //  (ScribbleApp::isLightTheme(); the host says what the system is through systemLightTheme)
  cfg["uiTheme"] = 0;
  // screen DPI override - 0 uses autodetected value
  cfg["screenDPI"] = 0;
  // use sRGB color space properly if set - i.e. perform blending in linear space and convert back to sRGB
  cfg["sRGB"] = 1;
  // nanovg-2 flags for debugging - 1<<4 == 16 == NVG_NO_FB_FETCH; 1<<5 == 32 == NVG_NO_IMG_ATOMIC
  cfg["nvgGlFlags"] = 0;
  cfg["glRender"] = 1;  // we'll try GL on first run

  // advanced vs. basic prefs in Preferences dialog
  cfg["showAdvPrefs"] = 0;
  // prompt to convert old documents
  cfg["askConvertDocs"] = 1;

  // color inversion
  cfg["invertColors"] = 0;

  // document theme (COLORS_SPEC.md).  These are the defaults new documents get; a document that has
  //  been themed overrides them in its own config node, and one that has not inherits these.
  // themeFamilies is the only int - everything else is a float or the generator's string id.
  // 15 families + the neutral = 16, which fills the add-color grid's 4x4 exactly.  Note the jitter
  //  below must stay under half the family spacing (360/15 = 24, so under 12) or the families stop
  //  being in hue order and Palette::mapFrom()'s ordinal mapping loses its meaning.
  cfg["themeFamilies"] = 15;
  // The single escape hatch (COLORS_SPEC.md §6.2).  Per document rather than global, so turning it on
  //  for one note that needs an exact brand color does not quietly disable the feature everywhere.
  cfg["themeOffPalette"] = 0;
  // ask for a theme when a document is created.  A modal on every new document earns its keep only
  //  while the feature is new, so it is a preference rather than a hard rule.
  cfg["themeAskOnNew"] = 1;
  // General-purpose sidebar (sidebar.h).  Pinned by default: the sidebar is worth having open for a
  //  while, and pinned is the mode where it never covers what it is pointing at.
  cfg["sidebarVisible"] = 0;
  cfg["sidebarPinned"] = 1;
  cfg["sidebarLeft"] = 1;
  cfg["sidebarView"] = 0;  // Sidebar::OUTLINE
  // Qt UI only: the outline entries folded in each document, JSON [{p: path, k: [entry keys]}], newest last
  //  (sumi-qt, docs/agent/qt-spike.md)
  cfgS["sidebarFolds"] = "";
  // Editor tabs (docs/agent/editor-tabs.md): a background tab's document is unloaded after this many
  //  seconds without being shown, and reloaded from its file when it is switched back to; 0 = never
  cfg["tabUnloadSecs"] = 600;
  // which of the restored tabs (cfgS openTabs) was active, so a restart reopens that one
  cfg["activeTab"] = 0;
  // The top tab bar (docs/agent/top-tab-bar.md, TopBar::Mode): 0 = off (tabs only in the sidebar),
  //  1 = over the library only, 2 = over the library and the editor, where it replaces the sidebar's
  //  Tabs view and holds the View popup and the overflow menu.  On in both by default, including for
  //  existing installs that never saved a value.
  cfg["topTabBar"] = 2;
  // the app-level "system status bar shown" (ScribbleApp::statusBarShown, View > Status Bar): the space
  //  above the top bar (or the toolbar) left for it; mobile shows the system's, desktop has none
  cfg["showStatusBar"] = PLATFORM_MOBILE ? 1 : 0;

  cfgF["themeSeedHue"] = 218.0f;
  cfgF["themeVividness"] = 1.0f;
  cfgF["themeDepth"] = 0.10f;
  cfgF["themeContrast"] = 3.0f;
  cfgF["themeJitter"] = 11.0f;
  cfgF["themePaperL"] = 0.99f;
  cfgF["themePaperWarm"] = 0.35f;

  // page color
  cfg["pageColor"] = Color(Color::WHITE).argb();
  cfg["ruleColor"] = Color(0, 0, 0xFF, 0x9F).argb();
  // bookmark color and link color (default is blue)
  cfg["bookmarkColor"] = Color(Color::BLUE).argb();
  cfg["linkColor"] = Color(Color::BLUE).argb();

  // the update check (updateCheck, lastUpdateCheck, updateCheckInterval) is gone: it asked Stylus Labs' Write
  //  feed, the wrong product (docs/agent/qt-spike.md "Settings").  Old configs still carry the keys; unknown
  //  keys are skipped on load
  cfg["strokeCounter"] = 0;
  // review prompt
  cfg["lastReviewPrompt"] = 0;
  // show translations keys in place of strings in UI
  cfg["showTranslationKeys"] = 0;
  // sync
  cfg["syncCompress"] = 3;  // compression level for SWB data
  cfg["syncViewPageOffset"] = 0;
  cfg["syncMsgLevel"] = -100;  // only show messages w/ level >= this value
  cfg["perfTrace"] = 0;  // print performance traces?
  cfg["maxMemoryMB"] = 1024;  // start unloading pages when memory usage hits 1GB
  // the Choose Layout checkbox: 0 drops the red margin line from the built-in layouts (AddPageMenu)
  cfg["layoutMarginLine"] = 1;
  // 1 makes the default page music paper (see PageProperties::staff)
  cfg["staffRuling"] = 0;

  // floats
  // page defaults - initial values are determined from screen size on first run
  cfgF["pageWidth"] = 0.0f;
  cfgF["pageHeight"] = 0.0f;
  // ruling parameters ... back from being deprecated in favor of custom rulings
  cfgF["xRuling"] = 0.0f;
  cfgF["yRuling"] = 40.0f;
  cfgF["marginLeft"] = 100.0f;
  // > 0 draws the ruling as dots of this radius (see PageProperties::dotRadius)
  cfgF["dotRadius"] = 0.0f;
  // percent: every highlighter stroke is drawn at this opacity, whatever its file says (highlighter.md);
  //  65 is the marker's look from before it was a setting (MARKER_ALPHA 165/255)
  cfg["highlighterOpacity"] = 65;

  // ruling to be used by ruled selector on blank pages
  cfgF["blankYRuling"] = 60;
  // default corner radius for a new rounded box (spec 2)
  cfgF["shapeCornerRadius"] = 12;
  // starting tightness for a new fitted curve: 0 is the roundest (pure B-spline), 1 passes through
  //  every point (i.e. becomes the smooth curve)
  cfgF["shapeCurveTightness"] = 0.35;
  // seconds the pen must be held still at the end of a stroke before it snaps to a line, box or ellipse
  //  (or erases, for a scratch-out); 0 turns snapping off, anything else is kept within 0.5 - 1.5
  cfgF["shapeSnapDelay"] = 0.8;
  // what the hold may snap to besides lines, rectangles and ellipses: a closed stroke with three corners
  //  to a triangle, an open one made of straight segments (a square root sign) to a polyline
  cfg["shapeSnapTriangle"] = 1;
  cfg["shapeSnapPolyline"] = 1;
  // degrees: a shape's line segment within this of a multiple of 45 degrees snaps onto it; 0 is off
  cfgF["shapeAngleSnap"] = 8;
  // 1: append every stroke held for shape snapping, with what it was recognized as, to
  //  shape-strokes.strokes in the library - real strokes for labs/shape-recognition/fixtures
  cfg["recordShapeStrokes"] = 0;
  // a scratch-out erases the moment the pen lifts, without the hold, at liftScratchOutLevel: 1 careful,
  //  2 normal (shaperec::liftParams).  Needs shapeSnapDelay > 0, which collects the stroke's raw samples
  //  0 turns scratch-out off altogether, held or not (Settings' "Scratch out to erase": Off / When holding /
  //  On lift, careful / On lift)
  cfg["liftScratchOut"] = 1;
  cfg["liftScratchOutLevel"] = 2;
  // for continuous view
  cfgF["pageSpacing"] = 20;
  // allow slight overzoom for visual indication of zoom limits
  cfgF["MIN_ZOOM"] = 0.09f;
  cfgF["MAX_ZOOM"] = 11.0f;
  // a Wacom tablet with touch will likely be smaller than screen so, when scaled to screen coords, touch
  //  points will be relatively far apart and we need to give user the option to increase touchMinZoomPtrDist
  cfgF["touchMinZoomPtrDist"] = 150.0f;
  cfgF["touchMinPtrDist"] = 40.0f;
  // scale factor to account for screen dpi - now only used internally
  cfgF["preScale"] = 1.0f;
  // size of border around content, as fraction of window size
  cfgF["BORDER_SIZE"] = 0.2f;
  // reduced horz border (set to 0 to just use BORDER_SIZE)
  cfgF["horzBorder"] = 10;
  // autoscroll when selection dragged near edge of screen
  cfgF["autoScrollSpeed"] = 0.4f;
  // mouse wheel scroll speed; wheel.y is in 1/120ths of a notch, so this is pixels per notch / 120
  cfgF["wheelScrollSpeed"] = 0.5f;
  // Ctrl+mouse wheel zoom speed
  cfgF["wheelZoomSpeed"] = 1.0f;
  // minimum word break size, as fraction of Y ruling
  cfgF["minWordSep"] = 0.3f;  // = 12/40
  // empty ruled lines (or 40 unit steps on unruled paper) kept below the lowest stroke when a page grows
  cfgF["growExtraLines"] = 2.5f;
  // border size for pan from edge
  cfgF["panBorder"] = 10;
  // palm rejection threshold (platform reported major axis of touch in Dim units); 140 works well for recent iPad
  cfgF["palmThreshold"] = PLATFORM_IOS ? 140.0f : 0.0f;  // not tested on Android

  // strings
  // previously called "fileExt"; strings are always written to config file, so we can't change default
  cfgS["docFileExt"] = "svgz";
  //cfgS["mainWindowGeometry"] = "";
  cfgS["windowState"] = "";
  cfgS["recentDocs"] = "";
  // the open tabs, in order, as recentDocs: paths joined by ":::"
  cfgS["openTabs"] = "";
  // library sidebar: pinned tag ids (comma separated) and the pinned one that is a filter on start
  cfgS["pinnedTags"] = "";
  cfgS["defaultTag"] = "";
  cfgS["currFolder"] = "";
  cfgS["libraryPath"] = "";  // "" until the first run acquires one (ScribbleApp::initLibrary)
  cfgS["toolModes"] = "";
  // rulings most recently used to add a page, shown as previews in the add page menu
  cfgS["recentPageRulings"] = "";
  // for pen toobar
  // three of each, matching the design mockup's draw options row
  cfgS["savedColors"] = "black,red,blue";  // legacy literal list, read only while savedSwatches is empty
  // the swatch row as theme slots and literal colours (ColorRef, docs/agent/pen-storage.md)
  cfgS["savedSwatches"] = "";
  // each draw tool's colour as a theme slot, so it follows the document theme (ScribbleApp::followPalette)
  cfgS["penColorRefs"] = "";
  // one thickness preset list per draw tool (the marker's are far thicker: it has to cover text), each
  //  stored with its unit as "rel:..." or "abs:..." and seeded on first use, once the tool's unit is
  //  known - see WidthPresets and PenToolbar::prepareWidths
  cfgS["savedWidths"] = "";
  cfgS["savedMarkerWidths"] = "";
  cfgS["savedEphemeralWidths"] = "";
  cfgS["savedTapeWidths"] = "";
  // for the eraser options row: index into MainWindow's eraser radii
  cfg["eraserWidth"] = 1;
  // a new tape strip is solid (1) or see-through (0); a tap on a strip still flips it (tape.md)
  cfg["tapeSolid"] = 1;
#if PLATFORM_IOS
  cfgS["iosBookmark0"] = "";  // security-scoped bookmark for most recent doc (base64 encoded)
#endif

  // default toolbar config
  cfgS["toolBars"] = "";  // preserve users' old config for now
#if PLATFORM_ANDROID || PLATFORM_IOS  // we want save button for emscripten (which is PLATFORM_MOBILE)
  // this is really the small screen setup - iPad, e.g., should be same as desktop except save btn
  //cfgS["toolBars"] = "docTitle,stretch,tools,undoRedoBtn,"
  //    "actionSelection_Menu,actionSplitView,actionOverflow_Menu";
  cfgS["toolBars2"] = "docTitle,stretch,addPage,tools,separator,undoRedoBtn,separator,seltools,"
    "separator,actionSplitView,separator,actionOverflow_Menu";
#else
  // appropriate for Surface Pro portrait display
  cfgS["toolBars2"] = "docTitle,stretch,addPage,actionSave,separator,tools,separator,undoRedoBtn,separator,seltools,"
    "separator,actionSplitView,separator,actionOverflow_Menu";
#endif
  // strftime format string for doc title
  cfgS["newDocTitleFmt"] = "%b %e %Hh%M";
  // what the Create Notebook dialog offers first: the choices made for the last notebook (CreateNotebookDialog)
  cfg["newDocCover"] = 1;
  cfg["newDocCoverColor"] = 0;  // ARGB; 0 = the dialog's default
  cfgS["newDocLayout"] = "";  // an AddPageMenu layout string; empty = the default page
  // fallback fonts (user specified for now; maybe we try to figure out from locale in the future)
  cfgS["userFonts"] = "";
  cfgS["shortcutKeys"] = "";
  // translations
  cfgS["translations"] = "";
  cfgS["revTranslations"] = "";
  cfgS["locale"] = "";
  cfgS["guiSVG"] = "";
  cfgS["guiCSS"] = "";

  // document specific config
  cfg["docFormatVersion"] = Document::docFormatVersion;
  cfg["pageNum"] = 0;
  cfg["currentLayer"] = LayerList::DEFAULT_LAYER;
  cfgF["xOffset"] = -10.0f;
  cfgF["yOffset"] = -10.0f;
  cfgS["docTitle"] = "";
  cfgS["docTags"] = "";
  // Comma-separated tag ids (TagStore ids, not display names) this document carries in the
  // sidebar's tag system - unrelated to the legacy single-string "docTags" above, which only
  // ever held one folder-derived name for the old folder->tag migration tool.
  cfgS["tags"] = "";
  // the tagged pages, summarized on save from the pages' own tag elements so the document browser can
  //  list them without opening the file (TagStore::formatPageTags, docs/agent/page-tags.md)
  cfgS["pagetags"] = "";
  // the notebook's cover color (ARGB) - its seed only, the band is derived (cover.h); 0 = no cover, so
  //  the document list shows the first page instead
  cfg["coverColor"] = 0;
  //cfgS["backupFilename"] = "";

  // sync
  cfgS["syncServer"] = IS_DEBUG ? "localhost" : ""; // www.styluslabs.com
  cfgS["syncUser"] = "";
  cfgS["syncPass"] = "";

  // empty means "whatever generator this build considers current"; a themed document always writes an
  //  explicit id, so it keeps generating the palette it was authored with
  cfgS["themeGen"] = "";

  // The document's layer table (LAYERS_INVESTIGATION.md), serialized by LayerList.  Empty means the
  //  document has never been layered, which LayerList::parse() turns into the single default layer -
  //  so every document written before layers existed reads back as one unlocked layer holding
  //  everything, with no migration step anywhere.
  cfgS["layers"] = "";
}

PaletteRecipe ScribbleConfig::themeRecipe() const
{
  PaletteRecipe r;
  r.gen          = String("themeGen", "");
  r.seedHue      = Float("themeSeedHue", float(r.seedHue));
  r.vividness    = Float("themeVividness", float(r.vividness));
  r.depth        = Float("themeDepth", float(r.depth));
  r.minContrast  = Float("themeContrast", float(r.minContrast));
  r.jitter       = Float("themeJitter", float(r.jitter));
  r.paperL       = Float("themePaperL", float(r.paperL));
  r.paperWarm    = Float("themePaperWarm", float(r.paperWarm));
  r.families     = Int("themeFamilies", r.families);
  // Snap back to the shipped theme this is (within a hair): every field is a double stored as a float,
  //  so a recipe read back generates colors a fraction off the ones it was saved with - and restyle
  //  identifies a stroke by its color being an *exact* palette member.  Nothing is snapped unless the
  //  whole recipe, seed and jitter included, matches a theme, so a hand-tuned one is left alone.
  int themeIdx = paletteThemeIndexOf(r);
  const PaletteTheme* theme = paletteThemeByIndex(themeIdx);
  if(theme) {
    PaletteRecipe canonical = paletteThemeRecipe(*theme, r.paperL <= 0.5);
    if(std::fabs(r.seedHue - canonical.seedHue) < 1e-4 && std::fabs(r.jitter - canonical.jitter) < 1e-4
        && (r.gen.empty() || r.gen == canonical.gen))
      return canonical;
  }
  return r;
}

void ScribbleConfig::setThemeRecipe(const PaletteRecipe& recipe)
{
  // The generator id is written even when it matches this build's default.  A document that recorded
  //  only "whatever is current" would silently change palette the next time the default moves, which is
  //  the one thing COLORS_SPEC.md §3 exists to prevent.
  set("themeGen", recipe.gen.empty() ? defaultPaletteGen()->id : recipe.gen.c_str());
  set("themeSeedHue", float(recipe.seedHue));
  set("themeVividness", float(recipe.vividness));
  set("themeDepth", float(recipe.depth));
  set("themeContrast", float(recipe.minContrast));
  set("themeJitter", float(recipe.jitter));
  set("themePaperL", float(recipe.paperL));
  set("themePaperWarm", float(recipe.paperWarm));
  set("themeFamilies", recipe.families);
}

bool ScribbleConfig::loadConfigString(const char* cfgstr)
{
  pugi::xml_document doc;
  if(doc.load(cfgstr))
    return loadConfig(doc.child("map"));
  else
    return false;
}

bool ScribbleConfig::loadConfigFile(const char* cfgfile)
{
  pugi::xml_document doc;
  if(doc.load_file(PLATFORM_STR(cfgfile)))
    return loadConfig(doc.child("map"));
  else
    return false;
}

bool ScribbleConfig::loadConfig(const pugi::xml_node& cfgroot)
{
  for(pugi::xml_node pref = cfgroot.first_child(); pref; pref = pref.next_sibling()) {
    // <pen> was a saved pen (keys 1-8, removed: only the pen toolbar writes a pen - pen-and-tools.md);
    //  an old config or document still carries them, and they are dropped
    if(strcmp(pref.name(), "pen") == 0) {}
    else if(strcmp(pref.name(), "ruling") == 0) {} // old ruling ... ignore
    else {
      const char* name = pref.attribute("name").value();
      const char* val = pref.attribute("value").value();
      // allow value to be given as node contents for legacy support
      if(strlen(val) == 0)
        val = pref.child_value();
      setConfigValue(name, val);
    }
  }
  //migrateConfig();
  return true;
}

bool ScribbleConfig::setConfigValue(const char* name, const char* val)
{
  // we must not use the passed name pointer to create a new config value, since the string contents could be
  //  changed - this was happening with strings passed from JNI
  const char* key = NULL;
  if((key = isInt(name))) {
    // if atoi can't parse string, it returns 0, so "false" gets handled correctly
    if(val[0] == 't' || val[0] == 'T')
      cfg[key] = 1;
    else
      cfg[key] = strtol(val, NULL, 0);
  }
  else if((key = isFloat(name)))
    cfgF[key] = atof(val);
  else if((key = isString(name)))
    cfgS[key] = val;
  else
    return false;
  return true;
}

// serialization format was initially based on android shared_prefs xml file
void ScribbleConfig::saveConfig(pugi::xml_node cfgroot, bool skipdefaults)
{
  pugi::xml_node node;
  ScribbleConfig* df = skipdefaults ? new ScribbleConfig() : NULL;
  for(cfgIterator ii = cfg.begin(); ii != cfg.end(); ii++) {
    if(!df || df->Int(ii->first) != ii->second) {
      node = cfgroot.append_child("int");
      node.append_attribute("name").set_value(ii->first);
      node.append_attribute("value").set_value(ii->second);
    }
  }
  for(cfgFIterator ii = cfgF.begin(); ii != cfgF.end(); ii++) {
    if(!df || df->Float(ii->first) != ii->second) {
      node = cfgroot.append_child("float");
      node.append_attribute("name").set_value(ii->first);
      node.append_attribute("value").set_value(ii->second);
    }
  }
  for(cfgSIterator ii = cfgS.begin(); ii != cfgS.end(); ii++) {
    // we always write string unless both value and default are empty string
    if(!df || df->String(ii->first, "")[0] || ii->second.c_str()[0]) {
      node = cfgroot.append_child("string");
      node.append_attribute("name").set_value(ii->first);
      node.append_attribute("value").set_value(ii->second.c_str());
    }
  }
  if(df)
    delete df;
}

bool ScribbleConfig::saveConfigFile(const char* cfgfile, bool skipdefaults)
{
  pugi::xml_document doc;
  saveConfig(doc.append_child("map"), skipdefaults);
  // whole or not at all (atomicfile.h): a config cut short loses the library path and the open tabs
  std::ostringstream out;
  doc.save(out, "  ");
  return AtomicFileStream::writeFile(cfgfile, out.str());
}

// right now, these are only used when loading a config string, but I can imagine other uses
const char* ScribbleConfig::isInt(const char* s) const
{
  cfgIterator it = cfg.find(s);
  if(it != cfg.end())
    return it->first;
  else if(upconfig)
    return upconfig->isInt(s);
  else
    return NULL;
}

const char* ScribbleConfig::isFloat(const char* s) const
{
  cfgFIterator it = cfgF.find(s);
  if(it != cfgF.end())
    return it->first;
  else if(upconfig)
    return upconfig->isFloat(s);
  else
    return NULL;
}

const char* ScribbleConfig::isString(const char* s) const
{
  cfgSIterator it = cfgS.find(s);
  if(it != cfgS.end())
    return it->first;
  else if(upconfig)
    return upconfig->isString(s);
  else
    return NULL;
}

int ScribbleConfig::Int(const char* s, int defaultval) const
{
  cfgIterator it = cfg.find(s);
  if(it != cfg.end())
    return it->second;
  else if(upconfig)
    return upconfig->Int(s, defaultval);
  else {
#if IS_DEBUG
    SCRIBBLE_LOG("Config value %s (Int/Bool) not present!\n", s);
#endif
    return defaultval;
  }
}

bool ScribbleConfig::Bool(const char* s, bool defaultval) const
{
  return Int(s, defaultval ? 1 : 0) != 0;
}

float ScribbleConfig::Float(const char* s, float defaultval) const
{
  cfgFIterator it = cfgF.find(s);
  if(it != cfgF.end())
    return it->second;
  else if(upconfig)
    return upconfig->Float(s, defaultval);
  else {
#if IS_DEBUG
    SCRIBBLE_LOG("Config value %s (Float) not present!\n", s);
#endif
    return defaultval;
  }
}

const char* ScribbleConfig::String(const char* s, const char* defaultval) const
{
  cfgSIterator it = cfgS.find(s);
  if(it != cfgS.end())
    return it->second.c_str();
  else if(upconfig)
    return upconfig->String(s, defaultval);
  else {
#if IS_DEBUG
    SCRIBBLE_LOG("Config value %s (String) not present!\n", s);
#endif
    return defaultval;
  }
}

int ScribbleConfig::removeInt(const char* s) { return cfg.erase(s); }
int ScribbleConfig::removeFloat(const char* s) { return cfgF.erase(s); }
int ScribbleConfig::removeString(const char* s) { return cfgS.erase(s); }

void ScribbleConfig::set(const char* s, bool x)
{
  cfg[s] = x ? 1 : 0;
}

void ScribbleConfig::set(const char* s, int x)
{
  cfg[s] = x;
}

void ScribbleConfig::set(const char* s, float x)
{
  cfgF[s] = x;
}

void ScribbleConfig::set(const char* s, double x)
{
  cfgF[s] = (float)x;
}

void ScribbleConfig::set(const char* s, const char* x)
{
  cfgS[s] = x;
}
