#ifndef SCRIBBLETEST_H
#define SCRIBBLETEST_H

#include "scribbledoc.h"

struct BenchRng;  // benchtest.cpp

class ScribbleTest
{
friend class ScribbleApp;
public:
  ScribbleTest(const std::string &path);
  ScribbleTest(ScribbleDoc* sd, ScribbleMode* sm);
  ~ScribbleTest();

  void runAll(bool runsynctest = false);
  // draw/save/reload/resize round-trip for parametric shapes; returns the number of failed checks
  int shapeRoundTripTest();
  // interrupting a shape gesture (pen button / right-click) must leave no orphaned element
  int shapeInterruptTest();
  // the document theme recipe must survive save/reload, and applying it must not flatten page rulings
  int themeRoundTripTest();
  // restyling moves the theme's own ink, leaves everything else alone, and undoes in one step
  int restyleTest();
  // solid/dashed/dotted on a selection: sized per element, filled strokes converted, scales with width,
  //  one undo step that restores exactly
  int dashStyleTest();
  // SvgImage::saveCache: a rescaled or cropped image is written from the cache while nothing changed, and
  //  anew - the same bytes a fresh save writes - when its pixels, crop or size do (docs/agent/tests.md)
  int imageSaveCacheTest();
  // a selection shows a relative pen's thickness presets in document units, and a width edited there
  //  goes back into the pen's list in line heights (docs/agent/pen-and-tools.md, relative pen width)
  int penWidthPresetTest();
  int penSelectionTest();
  int undoSelectionTest();
  int penWidthWriteTest();
  // equal pens compare equal whatever their padding holds (memcmp did not), and the pen toolbar's
  //  per-refresh early-out still follows a new color and a recolored page
  int penToolbarRefreshTest();
  // a pen stays as the user set it (docs/agent/pen-storage.md): widths exact through tool and tab switches,
  //  rulings, selections, restarts and a toggle flipped back; swatches as theme slots across tab switches
  int penPersistTest();
  int penStartupTest();
  int outlineTest();
  int linkTest();
  // Edit image: shaped crop, the kept original through save and load, one undo step (screenshot.md)
  int imageCropTest();
  int outlineNestTest();
  // the sidebar's Pages view: moving pages after a target (or to the front) keeps the moved pages' order,
  //  is one undo step, and deleting a page list - all of them included - is one undo step too
  int pageMoveTest();
  int duplicatePageTest();
  // a Noteful notebook becomes pages with their ruling, ink on the right layers, the outline and an
  //  extended page for ink below the edge; the layer table survives a save of the bare Document
  int notefulImportTest();
  // a folder of notebooks (a directory or a zip) becomes one document each in the library, tagged with
  //  its own tags and optionally its folder
  int notefulArchiveTest();
  // a PDF page renders straight to its encoded bytes (never kept decoded), crops, comes out at a lower
  //  resolution when a memory limit cannot hold it, and an ImportSaver writes each page and unloads it
  int pdfImportTest();
  // a locked layer must be immune to selection and to every eraser, and moving an element between
  // layers must undo both the layer and the restacking it caused
  int layerTest();
  int markerBlendTest();
  int highlighterTest();
  // Select Touching: rect and lasso select take what they touch, including a stroke crossed with none of
  //  its points inside; off, only what lies entirely inside
  int selectTouchingTest();
  int twoFingerTapTest();
  int penCancelTest();
  // a periodic timer slower than its own period does not hold back other timers (SvgGui::processTimers)
  int timerBacklogTest();
  int zeroSizeLayoutTest();
  // nanovg_gl fills: the read pass's quad covers every winding quad (no winding left behind outside a clip)
  int windingFillBoundsTest();
  // Add Page: "Same as previous" skips PDF/scan pages back to a ruled one; tiles use the ruling dialog's names
  int addPageLayoutTest();
  // closing and reopening the sidebar's Pages view leaves one thumbnail renderer, not one per opening
  int thumbRendererTest();
  // shape edit mode without the Select tool: a finger tap on a shape selects it, a tap elsewhere and the
  //  first shape-tool drag outside only deselect
  int shapeTapEditTest();
  // Draw Lines: the pen draws the Line shape tool's editable, angle-snapped line in its own color and width
  int drawLinesTest();
  int tapPasteTest();
  // a fit width/height zoom snap aligns the page only across the scroll direction, and a two finger pan
  //  that barely changes the zoom does not move the view at all
  int zoomSnapTest();
  // the current page is the one taking up the most of the view, with a margin against flicker; explicit
  //  navigation and a page drawn on keep their page until the view moves
  int currentPageTest();
  // collapsed page ends: a finger pressed on a collapsed page expands it with the view held still, a pan
  //  from that press still pans, and a press on a page with nothing collapsed changes nothing
  int collapsePressTest();
  int screenshotPaperTest();
  int collapseZoomTest();
  int pageExtentsTest();
  int unloadedRulingTest();
  int fitSnapPageTest();
  // an arrow popup opened from the selection popup keeps its content inside its background wherever the
  //  selection popup sits, including where either one has to be moved to stay on screen
  int arrowPopupTest();
  // typed numbers in a SpinBox: zero in every form, negatives, decimals, junk refused
  int spinBoxTest();
  int libraryResizeTest();
  // the top tab bar follows topTabBar, the tab list and the status bar inset on every path (top-tab-bar.md)
  int topBarStateTest();
  // a library rename/delete closes a modified open document too, saving it first (ScribbleApp::closeDocs)
  int closeDocsTest();
  // page tags: placing never leaves one off a page (gap, beside, below the last page), a pen placement is
  //  selected, a tag dragged to another page moves its count there and undoes, and opening another document
  //  drops tags still on the pointer
  int pageTagTest();
  int docStateSyncTest();
  // the curve fit must take the whole-pixel lattice out of the stroke without moving it off the path
  // the samples came from, at both dense and sparse (mouse-rate) sample spacing
  int curveFitTest();
  // pen-up simplification: Off bit-identical, every preset within its tolerance for every pen kind, and a
  //  simplified stroke still erases, undoes, takes a new width and survives save/reload
  int strokeSimplifyTest();
  // Tilt the chisel (ScribblePen::TIP_TILT): the fixed nib's outline bit for bit as before, a tilted pen's
  //  nib across the lean, read back by toPenPoints() and kept through a width change, tilt kept by the
  //  smoothing filter, and the first tilted pen sample sets penReportsTilt
  int tiltChiselTest();
  // Custom nib angle (ScribblePen::nibAngle): the upright default is the old nib exactly, a set angle turns
  //  the outline, Tilt the chisel overrides it (falling back to it without tilt data), it is saved in
  //  toolModes, and Centre on Line, a hold-to-snap line and a Draw Lines line all carry it - the shapes as
  //  chisel shapes that keep the angle through an edit, a save and a reload
  int nibAngleTest();
  // hold-to-snap: a held stroke becomes a shape, the rest of the gesture scales it, and the shape as
  // recognized is its own undo step; a held scratch-out erases what it covers
  int shapeSnapTest();
  int eraserHitTest();
  // the ruled stroke eraser takes whatever path select would; a scratch-out takes ink by the fraction of
  //  its length under it, not by where its box's centre is
  int eraseLikeSelectTest();
  // every eraser (stroke, ruled, free, ruled free) hits exactly at the ink's edge at the size picked on the
  //  options row, as path select does at its radius: thin, thick and pressure strokes, two zooms
  int eraserEdgeTest();
  // the ruled erasers leave ink of the line above or below that reaches into the pointer's line
  int ruledEraseLineTest();
  int interactCullTest();
  // ruling regions: the ruled tools follow a (tilted) region's lines, the region stays below all ink and
  // out of reach of ink selection and erasers, moves with its ink, and survives undo, reload and sync
  int rulingRegionTest();
  // Convert to Subpage: the page becomes a patch (or, on a PDF page, an image) with its ink on a new page, in
  //  place, one undo step
  int subpageTest();
  int unevenRegionTest();
  // the Uneven toggle (off keeps the marks, on restores them; undo, sync, persistence, file) and every ruled
  //  tool on an uneven patch and on the same patch turned off
  int unevenToolsTest();
  int reflowIndentTest();
  int smartScaleTest();
  int skippedLinesTest();
  int insSpaceAxisTest();
  // separators (pen-and-tools.md "Separators"): ruled select takes writing beside a diagonal up to the line
  //  at each height, a horizontal line along a rule ends Insert Lines like the end of the page, and Resize
  //  Handwriting keeps grown text clear of a diagonal and moves only its own column below
  int separatorTest();
  // persistent undo (docs/agent/undo-persistence.md): strokes, a layer, a layer move, a page, an outline
  //  entry and a page deletion undo back step by step after save and reopen, redo survives too, and a
  //  file changed behind the sidecar's back opens with no history at all
  int undoPersistTest();
  int crashJournalTest();
  // atomic save (docs/agent/document-library.md, "Atomic save"): a save whose writes fail halfway leaves
  //  the file byte for byte as it was, no temp file behind, and the document still loading its unloaded
  //  pages from it; Save As over the file is the same; permissions survive the replace
  int atomicSaveTest();
  // library tag edits of a document loaded in a background tab (docs/agent/editor-tabs.md, "Library edits
  //  of an open document"): the tab's copy gets the tags, so its later save keeps them in the file
  int backgroundTabTagsTest();
  // in-memory undo cap (docs/agent/undo-persistence.md, "In-memory cap"): step and byte limits hold, the
  //  newest steps still undo and redo, the oldest are gone, and sync's unacknowledged steps are never dropped
  int undoCapTest();
  void performanceTest();
  // broad benchmark printing "BENCH <name>: <value> <unit>" lines (benchtest.cpp, tools/perf-bench.sh)
  void benchTest();
  // retained canvas layer vs direct drawing, pixel for pixel (canvaslayertest.cpp)
  void canvasLayerTest();
  // Import PDF file sizes/times per resolution, and whole-document resaves (benchtest.cpp, env SUMI_PDFSIZE_*)
  void pdfSizeTest();
  void simplifyBench();  // scribbletest/simplifybench.cpp, --simplifybenchtest
  int layerCompare(const char* name, int ignoreBelow = 1);
  int selDragLayerTest(BenchRng& rng);
  void inputTest();
  void syncSlaveMsg(std::string msg, int level);

  // result string to be read by caller
  std::string resultStr;

  static bool exitAfterTest;

private:
  ScribbleConfig* scribbleConfig;
  ScribbleDoc* scribbleDoc;
  ScribbleArea* scribbleArea;
  ScribbleMode* scribbleMode;
  Image* screenImg;
  Painter* screenPaint;
  Rect screenRect;
  std::string outPath;
  int nFailed;

  // shared whiteboard testing
  pugi::xml_document swbXML;
  ScribbleTest* syncSlave;
  int syncTestNum;
  bool waitForSyncDone;
  void startSyncTest(int testnum);
  void waitForSync();
  void checkStrokeMap(ScribbleDoc* doc, const char* msg);

  static const int pen = INPUTSOURCE_PEN;
  static const int press = INPUTEVENT_PRESS;
  static const int release = INPUTEVENT_RELEASE;
  void undo() { scribbleDoc->doCommand(ID_UNDO); }
  void redo() { scribbleDoc->doCommand(ID_REDO); }
  void doCommand(int cmd) { scribbleDoc->doCommand(cmd); }
  bool testCompareFiles(const char* f1, const char* f2, bool svgonly = false);
  void ie(Dim x, Dim y, Dim p, int src, int ev = 0, int mm = 0);
  void mtinput(inputevent_t ev1, Dim x1, Dim y1, inputevent_t ev2, Dim x2, Dim y2);
  void ss(Dim offset);
  void s1(Dim xoffset, Dim yoffset);
  void s2(Dim xoffset, Dim yoffset);
  void s3(Dim xoffset, Dim yoffset);
  void f2(Dim xoffset, Dim yoffset);
  void hr(Dim xoffset, Dim yoffset);
  void s3();
  void s4();
  // benchtest.cpp
  void benchFrame();
  void benchFullFrame();
  Point benchPageToScreen(Point pagept);
  void benchWord(BenchRng& rng, Point origin, std::vector<double>* latency);
  void benchHandwriting(BenchRng& rng, int lines, int words, Dim pitch);
  void benchDrag(Point from, Point to, int steps, int src, std::vector<double>* latency, Dim zigzag = 0);

  void test0();
  void test1();
  void test2();
  void test3();
  void test4();
  void test5();
  void test6();
  void test7();
  void test8();
  void test9();
  void test10();
  void test11();
  void test12();
  void test13();
  void test14();
  void test15();
  void synctest01();
  void synctest01slave1();
  void synctest01slave2();
};

#endif
