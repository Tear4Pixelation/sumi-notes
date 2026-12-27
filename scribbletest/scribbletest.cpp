#include "scribbletest.h"
#include <fstream>
#include <set>
#include <thread>
#include <chrono>

#include "usvg/svgparser.h"
#include "application.h"
#include "strokebuilder.h"
#include "scribblesync.h"
#include "scribbleapp.h"  // only for sync tests
#include "mainwindow.h"  // arrowPopupTest
#include "sidebar.h"  // thumbRendererTest
#include "notefulimport.h"
#include "undopersist.h"
#include "pageextents.h"
#include "crashjournal.h"
#include "atomicfile.h"  // atomicSaveTest
#if !PLATFORM_WIN
#include <sys/stat.h>  // atomicSaveTest: permissions
#endif
#include "pdfimport.h"
#include "tagstore.h"
#include "tagdoclist.h"  // libraryResizeTest, topBarStateTest
#include "topbar.h"  // topBarStateTest
#include "screenshot.h"  // imageCropTest
#include "addpagemenu.h"  // addPageLayoutTest
#include "erasegeom.h"  // eraserEdgeTest
#include "usvg/svgwriter.h"
#include "miniz/miniz_zip.h"

// document scanning math; unlike everything else here it needs neither GL nor a document
#include "scantest.cpp"
#include "shapetest.cpp"
#include "simplifytest.cpp"
#include "colortest.cpp"
#include "layertest.cpp"
#include "tabstest.cpp"
#include "regiontest.cpp"
#include "cropshapetest.cpp"
#include "erasetest.cpp"
#include "smartscaletest.cpp"
#include "librarytest.cpp"
#include "notefultest.cpp"
#include "pagetagtest.cpp"
#include "widthpresettest.cpp"
#include "markeroffsettest.cpp"
#include "jumphistorytest.cpp"
#include "benchtest.cpp"
#include "canvaslayertest.cpp"
#include "simplifybench.cpp"
#include "pentoolbar.h"

// Ideally, these tests should be run under valgrind to help check for memory leaks
// renaming out files to refs (Linux):  for i in {0..13}; do mv "test${i}_out.html" "test${i}_ref.html"; done;

// runAll run times (tests 0 - 10):
//  Debian-NDK VM (Qt 4.7 gcc): 440 ms (debug build), 12600 ms (valgrind, 2nd run)
//  Dev-XP VM (Qt 4.8.4, MSVC 2010): 1300 ms (debug), 453 ms (release, standalone)
//  X61T: TBD
// standalone means not started from Qt Creator (so no qDebug output)

// Known sync test issues: 9 (randomStr for bookmark id), 12 (numerical), 14 (numerical)
bool ScribbleTest::exitAfterTest = false;


#ifndef SCRIBBLE_TEST_PATH
#define SCRIBBLE_TEST_PATH "."
#endif

ScribbleTest::ScribbleTest(const std::string& path)
{
  scribbleConfig = new ScribbleConfig();
  scribbleConfig->set("singleFile", true);
  scribbleConfig->set("reduceFileSize", 0);
  // don't use panBorder
  scribbleConfig->set("panFromEdge", false);
  scribbleConfig->set("popupToolbar", false);
  // disable input smoothing
  scribbleConfig->set("inputSmoothing", 0);
  scribbleConfig->set("inputCurveFit", 0);  // reference output is a polyline through the input points
  scribbleConfig->set("strokeSimplify", 0);  // ... every one of them - simplifyTest() turns it on itself
  // the hold timer runs off the wall clock; shapeSnapTest() turns it on and fires it by hand
  scribbleConfig->set("shapeSnapDelay", 0.0f);
  // include thumbnail in test output as a check of rendering
  //  but don't draw page num since fonts are different on different platforms
  scribbleConfig->set("saveThumbnail", 2);
  // don't rely on default page setup
  scribbleConfig->set("pageWidth", 768.0);
  scribbleConfig->set("pageHeight", 1024.0);
  scribbleConfig->set("xRuling", 0.0);
  scribbleConfig->set("yRuling", 40.0);
  scribbleConfig->set("marginLeft", 100.0);
  scribbleConfig->set("ruleColor", Color(Color::BLUE).argb());
  //scribbleConfig->migrateConfig();  // convert xRuling, yRuling, marginLeft to RuleLayer
  // disable DPI detection
  scribbleConfig->set("screenDPI", 150);  //int(ScribbleView::DEFAULT_DPI));
  // disable pen detection (so that mouse input doesn't get disabled)
  scribbleConfig->set("penType", ScribbleInput::DETECTED_PEN);
  //Painter::initPaintSystem();
  scribbleMode = new ScribbleMode(scribbleConfig);
  // NOTE: if you remove or change this, you must find another way to init erase, select, ins space modes!
  scribbleMode->setRuled(true);
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc = new ScribbleDoc(ScribbleApp::app, scribbleConfig, scribbleMode);
  scribbleArea = new ScribbleArea();
  scribbleDoc->addArea(scribbleArea);
  syncSlave = NULL;
  waitForSyncDone = false;
  outPath = path;
  // setup ScribbleArea
  scribbleDoc->newDocument();
  screenRect = Rect::ltwh(0,0,600,800);
  screenImg = new Image(screenRect.width(), screenRect.height());
  screenPaint = new Painter(Painter::PAINT_SW, screenImg);  //| Painter::SRGB_AWARE
  scribbleArea->screenRect = screenRect;
  screenPaint->beginFrame();
  scribbleArea->doPaintEvent(screenPaint);  // ensure that ScribbleView::imgPaint is inited
  screenPaint->endFrame();
  //scribbleArea->setGeometry(Painter::rectToQRect(screenRect));
  swbXML.append_child("swb");
  swbXML.first_child().append_attribute("token").set_value("SCRIBBLE_SYNC_TEST");
  swbXML.first_child().append_attribute("name");
}

ScribbleTest::ScribbleTest(ScribbleDoc* sd, ScribbleMode* sm)
{
  scribbleDoc = sd;
  scribbleArea = sd->activeArea;
  scribbleMode = sd->scribbleMode;
  scribbleConfig = NULL;
  screenImg = NULL;
  screenPaint = NULL;
  syncSlave = NULL;
}

ScribbleTest::~ScribbleTest()
{
  if(syncSlave) {
    // ensure disconnect SDL event has been processed before deleting scribbleDoc!
    SDL_Delay(20);
    ScribbleApp::processEvents();
    delete syncSlave;
  }
  if(scribbleConfig) {
    delete screenPaint;
    delete screenImg;
    delete scribbleDoc;
    delete scribbleArea;
    delete scribbleMode;
    delete scribbleConfig;
  }
}

static void distributeTransform(Document* doc)
{
  for(Page* page : doc->pages) {
    for(SvgNode* node : page->contentNode->children()) {
      if(node->type() == SvgNode::PATH && node->hasTransform()) {
        SvgPath* path = static_cast<SvgPath*>(node);
        path->m_path.transform(path->getTransform());
        float w = path->getFloatAttr("stroke-width");
        if(!std::isnan(w))
          path->setAttr<float>("stroke-width", w*path->getTransform().avgScale());
        path->setTransform(Transform2D());
      }
    }
  }
}

void ScribbleTest::startSyncTest(int testnum)
{
  syncTestNum = testnum;
  scribbleDoc->newDocument();
  swbXML.first_child().attribute("name").set_value(fstring("testdoc%d", testnum).c_str());
  scribbleDoc->openSharedDoc(scribbleConfig->String("syncServer"), swbXML.first_child(), false);
  scribbleDoc->scribbleSync->userMessage = [this](std::string msg, int level){ syncSlaveMsg(msg, level); };
  waitForSyncDone = true;
}

void ScribbleTest::checkStrokeMap(ScribbleDoc* doc, const char* msg)
{
  int n = 0;
  for(unsigned int pp = 0; pp < doc->document->pages.size(); pp++)
    n += doc->document->pages[pp]->strokeCount();
  int m = doc->scribbleSync->strokemap.size();
  if(n != m)
    SCRIBBLE_LOG("%s - strokemap count incorrect: %d strokes in document, %d strokes in strokemap", msg, n, m);
}

// wait on disconnect message to save and check slave document and advance to next test
// note that the slave doesn't load any documents
void ScribbleTest::syncSlaveMsg(std::string msg, int level)
{
  if(!StringRef(msg).contains("testuser1 disconnected"))
    return;

  // check strokemap count
  checkStrokeMap(scribbleDoc, "slave (testuser2)");
  distributeTransform(scribbleDoc->document);
  // write output file
  std::string basefile = fstring("%s/test%d", outPath.c_str(), syncTestNum);
  std::string outfile = basefile + "_out.html";
  scribbleDoc->saveDocument(outfile.c_str());
  // compare output to reference; tests of one-file-per-page must handle the svg files themselves
  if(testCompareFiles(outfile.c_str(), (basefile + "_ref.html").c_str(), true))
    scribbleDoc->document->deleteFiles();  //remove(outfile.c_str());
  else
    ++nFailed;
  waitForSyncDone = false;
}

// if svgonly is true, comparison will start from first "<svg" instead of beginning of file
bool ScribbleTest::testCompareFiles(const char* f1, const char* f2, bool svgonly)
{
  std::vector<char> b1;
  std::vector<char> b2;
  readFile(&b1, f1);
  readFile(&b2, f2);
  // fail if either file is missing
  if(b1.empty() || b2.empty())
    return false;
  // convert to null-terminated strings (overwrites last char)
  b1.back() = '\0';
  b2.back() = '\0';
  if(svgonly) {
    char* s1 = strstr(b1.data(), "<svg");
    char* s2 = strstr(b2.data(), "<svg");
    return s1 && s2 && strcmp(s1, s2) == 0;
  }
  return b1.size() == b2.size() && strcmp(b1.data(), b2.data()) == 0;
}

// a bunch of integration tests ... any "*_out.html" files present after test indicate a failure
// TODO: add some tests to capture scribbleArea->imgPaint->image and compare to a ref

// SHAPES_SPEC.md step 1 gate: draw a box, save, reload, resize, change a parameter - still correct.
// Reported through the unit-check count rather than as a testN, so it needs no reference file.
// Interrupting a shape gesture must never leave an orphan behind.  ScribbleInput restarts the gesture
// when the pen button goes down mid-stroke, and the shape tool has to survive that: the live element is
// held on ScribbleArea rather than in the page, so abandoning it without deleting it leaves a shape that
// is painted every frame but belongs to no page - unselectable, unerasable, undeletable.
int ScribbleTest::shapeInterruptTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: shape interrupt: %s\n", what); }
  };

  auto startShape = [&](int shapeid) {
    scribbleDoc->newDocument();
    scribbleMode->setMode(MODE_STROKE);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    scribbleMode->shapeId = shapeid;
    scribbleMode->shapeFlags = 0;
    scribbleMode->setMode(MODE_DRAWSHAPE);
  };

  // drag gesture interrupted by the pen button going down part way through
  startShape(SHAPE_BOX);
  ie(120, 160, 0, pen, press);
  ie(180, 190, 0, pen);
  ie(200, 200, 0, pen, 0, MODEMOD_PENBTN);   // button down mid-drag: input layer cancels and restarts
  ie(0, 0, 0, pen, release, MODEMOD_PENBTN);
  check(scribbleArea->currStroke == NULL, "no live shape may be left over after an interrupted drag");
  check(scribbleArea->shapeInProgress == NULL, "no multi-point shape may be left over either");

  // same again, but with the button already down on the very first press
  startShape(SHAPE_BOX);
  ie(120, 160, 0, pen, press, MODEMOD_PENBTN);
  ie(180, 190, 0, pen, 0, MODEMOD_PENBTN);
  ie(0, 0, 0, pen, release, MODEMOD_PENBTN);
  check(scribbleArea->currStroke == NULL, "pen button on the initial press leaves no live shape");

  // multi-point gesture interrupted between taps
  startShape(SHAPE_POLYLINE);
  ie(100, 100, 0, pen, press);
  ie(0, 0, 0, pen, release);
  ie(200, 100, 0, pen, press);
  ie(0, 0, 0, pen, release);
  check(scribbleArea->shapeInProgress != NULL, "the polyline should still be open between taps");
  ie(250, 300, 0, pen, press, MODEMOD_PENBTN);  // right-click while the polyline is open
  ie(0, 0, 0, pen, release, MODEMOD_PENBTN);
  check(scribbleArea->shapeInProgress == NULL, "interrupting an open polyline must resolve it");
  check(scribbleArea->currStroke == NULL, "interrupting an open polyline leaves no live shape");

  // No element may point at a Selection that is not the current one.  doPressEvent's mode switch assigns
  // currSelection directly without deleting what was there, relying on its earlier clearSelection() pass;
  // anything that installs a selection after that point leaks it, and the elements it held keep rendering
  // as selected while being absent from currSelection - visibly selected, but untouchable.
  for(Element* s : scribbleArea->currPage->children()) {
    check(s->selection() == NULL || s->selection() == scribbleArea->currSelection,
        "no element may be left pointing at an orphaned selection");
  }

  // whatever ended up on the page must be a real, selectable element - the symptom of the orphan bug is
  // that the shape is visible but selectAll() cannot see it
  scribbleArea->selectAll();
  int onPage = scribbleArea->currPage->strokeCount();
  int selected = scribbleArea->currSelection ? scribbleArea->currSelection->count() : 0;
  check(selected == onPage, "everything drawn must be selectable");
  scribbleArea->clearSelection();

  // The other half of the same rule, and the half a user actually notices: a shape the user *finished*
  // must be left selected with its handles up (shapeEditAfterDraw).  The fix above made finishShape()
  // default to not selecting, so this is what stops that default from swallowing the deliberate
  // finishes too - the side-effect paths must stay silent and these must not.
  startShape(SHAPE_POLYLINE);
  scribbleDoc->cfg->set("shapeEditAfterDraw", true);
  ie(100, 500, 0, pen, press);
  ie(0, 0, 0, pen, release);
  ie(250, 500, 0, pen, press);
  ie(0, 0, 0, pen, release);
  ie(250, 620, 0, pen, press);
  ie(0, 0, 0, pen, release);
  ie(250, 620, 0, pen, press);   // tap the last point again: the deliberate finish
  ie(0, 0, 0, pen, release);
  check(scribbleArea->shapeInProgress == NULL, "tapping the last point finishes the polyline");
  check(scribbleArea->currPage->strokeCount() == 1, "and commits exactly one element");
  check(scribbleArea->currSelection && scribbleArea->currSelection->count() == 1,
        "a deliberately finished shape must be left selected for editing");
  if(scribbleArea->currSelection && scribbleArea->currSelection->count() == 1) {
    Element* shape = scribbleArea->currSelection->strokes.front();
    check(shape->isShape(), "and the selected element must still be a shape");
    // the handles are the whole point of selecting it
    std::vector<ShapeHandle> handles;
    if(shape->isShape())
      getShapeHandles(shape->shapeParams(), handles);
    check(!handles.empty(), "and it must offer editing handles");
  }
  scribbleArea->clearSelection();
  scribbleArea->clearSelection();

  scribbleDoc->newDocument();
  return nbad;
}

// Phase 2 of COLORS_SPEC.md: the recipe has to survive the file format, an unthemed document has to
//  inherit the global recipe, and applying a theme must not flatten the pages it touches.
int ScribbleTest::themeRoundTripTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: theme round trip: %s\n", what); }
  };

  scribbleDoc->newDocument();

  // a document that has never been themed must still have a usable palette, inherited from the global
  //  config - this is what makes an untitled document need no special case
  check(!scribbleDoc->palette().families.empty(), "an unthemed document still has a palette");
  check(scribbleDoc->isThemeGenKnown(), "the default recipe names a generator this build has");

  // Give the two pages *different* rulings and widths, and check both afterwards.  Checking only the
  //  current page would be worthless: setPageProperties() pushes the current page's own properties onto
  //  the others, so the current page looks untouched however badly the rest are flattened - an
  //  assertion that passes against the broken code as well as the fixed one.
  PageProperties p0 = scribbleArea->currPage->getProperties();
  p0.yRuling = 40;
  p0.width = 800;
  scribbleArea->currPage->setProperties(&p0);
  Dim page0Ruling = scribbleArea->currPage->getProperties().yRuling;
  Dim page0Width = scribbleArea->currPage->getProperties().width;

  scribbleDoc->newPage();
  PageProperties p1 = scribbleArea->currPage->getProperties();
  p1.yRuling = 37;
  p1.width = 640;
  scribbleArea->currPage->setProperties(&p1);
  Dim page1Ruling = scribbleArea->currPage->getProperties().yRuling;
  Dim page1Width = scribbleArea->currPage->getProperties().width;
  check(page0Ruling != page1Ruling && page0Width != page1Width,
      "the two pages must actually differ for this check to mean anything");

  PaletteRecipe r;
  r.gen = "cusp-walk-1";
  r.seedHue = 47;
  r.vividness = 0.62f;
  r.depth = 0.17f;
  r.minContrast = 3.5f;
  r.jitter = 6;
  r.paperL = 0.97f;
  r.paperWarm = 0.8f;
  r.families = 12;
  scribbleDoc->setTheme(r, true, false);

  Color themedPaper = scribbleDoc->palette().paper;
  Color themedRule = scribbleDoc->palette().rule;
  check(scribbleDoc->document->pages.size() == 2, "the document should have two pages");
  for(size_t ii = 0; ii < scribbleDoc->document->pages.size(); ++ii) {
    PageProperties got = scribbleDoc->document->pages[ii]->getProperties();
    check(got.color == themedPaper, "applying a theme sets every page's paper color");
    check(got.ruleColor == themedRule, "applying a theme sets every page's rule color");
    // the reason setTheme() does not use setPageProperties(): that assigns the whole struct, so one
    //  shared PageProperties would push the current page's ruling and size onto every other page
    check(got.yRuling == (ii == 0 ? page0Ruling : page1Ruling),
        "applying a theme must not overwrite a page's own ruling");
    check(got.width == (ii == 0 ? page0Width : page1Width),
        "applying a theme must not overwrite a page's own width");
  }

  // Accents follow the theme too (phase 4).  These were global-only config values, so the failure
  //  mode is a bookmark or link in some unrelated blue - the one mark on the page ignoring the
  //  palette - which is easy to miss by eye and trivial to catch here.
  check(Color::fromArgb(scribbleDoc->cfg->Int("bookmarkColor")) == scribbleDoc->palette().bookmark,
      "the theme sets the document's bookmark color");
  check(Color::fromArgb(scribbleDoc->cfg->Int("linkColor")) == scribbleDoc->palette().link,
      "the theme sets the document's link color");
  // ScribbleApp caches the bookmark color in a member, so writing the config alone is not enough
  check(scribbleDoc->app->bookmarkColor == scribbleDoc->palette().bookmark,
      "the theme updates the cached bookmark color, not just the config value");

  // save and reload: the recipe has to survive the document config node
  std::string file = outPath + "/theme_roundtrip_out.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving the document should succeed");
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading should succeed");
  removeFile(file.c_str());

  PaletteRecipe back = scribbleDoc->cfg->themeRecipe();
  check(back.gen == "cusp-walk-1", "the generator id survives save/load");
  check(std::abs(back.seedHue - r.seedHue) < 0.01, "the seed hue survives save/load");
  check(std::abs(back.vividness - r.vividness) < 1e-4, "vividness survives save/load");
  check(std::abs(back.depth - r.depth) < 1e-4, "depth survives save/load");
  check(std::abs(back.minContrast - r.minContrast) < 1e-4, "contrast survives save/load");
  check(std::abs(back.paperWarm - r.paperWarm) < 1e-4, "paper warmth survives save/load");
  check(back.families == r.families, "the family count survives save/load");
  // and the reloaded recipe must regenerate the same colors it was saved with
  check(scribbleDoc->palette().paper == themedPaper,
      "the reloaded recipe regenerates the same palette");

  // Starting a fresh document must drop the cached palette.  Note the check above cannot catch a stale
  //  cache - a cache left over from setTheme() holds precisely the palette that check expects - so the
  //  invalidation is only observable somewhere the two answers differ, which is here.
  scribbleDoc->newDocument();
  check(!(scribbleDoc->palette().paper == themedPaper),
      "a new document must not keep the previous document's palette");

  // a document written by a newer build keeps its unknown generator id rather than having it rewritten
  PaletteRecipe future = r;
  future.gen = "cusp-walk-99";
  scribbleDoc->setTheme(future, false, false);
  check(!scribbleDoc->isThemeGenKnown(), "an unknown generator id is reported as such");
  check(!scribbleDoc->palette().families.empty(), "an unknown generator id still yields a palette");
  check(scribbleDoc->cfg->themeRecipe().gen == "cusp-walk-99",
      "an unknown generator id is preserved, not rewritten to this build's default");

  scribbleDoc->newDocument();
  return nbad;
}

// Outline (table of contents) entries must follow their page through document edits.  The whole point
//  of storing the entry inside the page's own SVG rather than in a {page number, title} list on
//  Document is that inserting or deleting a page above it cannot invalidate it - so that is what this
//  checks, along with the round trip, the level normalization and the undo step.
int ScribbleTest::notefulImportTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: noteful import: %s\n", what); }
  };
  const char* tmpdir = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  std::string notebookPath = std::string(tmpdir) + "/sumi-noteful-test.noteful";
  std::string savedPath = std::string(tmpdir) + "/sumi-noteful-test.svgz";

  // Converting a real notebook for inspection, with no UI for it yet:
  //  NOTEFUL_CONVERT=in.noteful NOTEFUL_OUT=out.svgz ./Debug/Sumi --test
  //  NOTEFUL_CONVERT=export.zip NOTEFUL_OUT=librarydir ./Debug/Sumi --test   (a zip or a directory)
  if(getenv("NOTEFUL_CONVERT") && getenv("NOTEFUL_OUT") && NotefulImport::isNotefulArchive(getenv("NOTEFUL_CONVERT"))) {
    NotefulImport::ArchiveResult result;
    std::string error;
    int docs = NotefulImport::importArchive(getenv("NOTEFUL_CONVERT"), getenv("NOTEFUL_OUT"),
        NotefulImport::ArchiveOptions(), &result, &error);
    printf("Noteful archive: %d documents, %d failed %s\n", docs, result.failed, error.c_str());
    for(const NotefulImport::ArchiveEntry& entry : result.entries) {
      printf("  %s -> %s %s\n", entry.archivePath.c_str(), entry.docPath.c_str(), entry.error.c_str());
      for(const std::string& tag : entry.tagPaths)
        printf("    tag %s\n", tag.c_str());
      for(const std::string& warning : entry.result.warnings)
        printf("    warning: %s\n", warning.c_str());
    }
  }
  else if(getenv("NOTEFUL_CONVERT") && getenv("NOTEFUL_OUT")) {
    Document converted;
    NotefulImport::Result result;
    std::string error;
    int pages = NotefulImport::importNoteful(&converted, getenv("NOTEFUL_CONVERT"), NotefulImport::Options(),
        &result, &error);
    float savedImageScale = SvgWriter::DEFAULT_SAVE_IMAGE_SCALED;
    SvgWriter::DEFAULT_SAVE_IMAGE_SCALED = 0;  // as for PDF import: keep the backgrounds' resolution
    bool saved = pages > 0 && converted.save(new FileStream(getenv("NOTEFUL_OUT"), "wb"), NULL, Document::SAVE_FORCE);
    SvgWriter::DEFAULT_SAVE_IMAGE_SCALED = savedImageScale;
    printf("Noteful convert: %d pages, %d text boxes skipped, saved: %d %s\n", pages, result.textBoxesSkipped,
        saved, error.c_str());
    for(const std::string& warning : result.warnings)
      printf("  warning: %s\n", warning.c_str());
  }

  // the synthetic notebook from notefultest.cpp: a grid page with ink on two layers, some of it below
  //  the page's bottom edge, and an imported page whose (fake) PDF cannot be rendered
  {
    std::string sample = sampleNotebook();
    FileStream out(notebookPath.c_str(), "wb");
    out.write(sample.data(), sample.size());
  }
  Document doc;
  NotefulImport::Result result;
  std::string error;
  int pages = NotefulImport::importNoteful(&doc, notebookPath.c_str(), NotefulImport::Options(), &result, &error);
  check(pages == 2 && doc.numPages() == 2, "both live pages imported");
  if(doc.numPages() != 2)
    return nbad;

  check(doc.layers.size() == 2 && doc.layers.byIndex(0)->name == "Layer 1" && doc.layers.byIndex(1)->name == "Layer 2",
      "layer table, bottom first");
  int topLayer = doc.layers.size() == 2 ? doc.layers.byIndex(1)->id : -1;
  Page* grid = doc.pages[0];
  int onBottom = 0, onTop = 0;
  for(Element* s : grid->children()) {
    if(s->layer() == LayerList::DEFAULT_LAYER) ++onBottom;
    else if(s->layer() == topLayer) ++onTop;
  }
  // bottom: the 3 point, flag-2 and four pressure strokes, the ellipse, the triangle and the highlighter;
  //  top: the 4 point stroke, the last box stroke and the line
  check(onBottom == 9 && onTop == 3, "each element on its layer");
  // Noteful stores a highlighter opaque: imported as a highlighter (drawn at the highlighterOpacity
  //  preference, which is also its fallback opacity - highlighter.md), under the ink of its layer
  //  (the bottom one, so first on the page) although it comes last among the elements
  Element* first = grid->children().begin() != grid->children().end() ? *grid->children().begin() : NULL;
  check(first && first->layer() == LayerList::DEFAULT_LAYER && Element::isHighlighter(first->node)
      && fabs(first->node->getFloatAttr("stroke-opacity", 1) - Element::HIGHLIGHTER_OPACITY) < 0.01,
      "highlighter translucent and under the ink");
  int pressureStrokes = 0;
  for(Element* s : grid->children())
    pressureStrokes += s->node->hasClass(Element::ROUND_PEN_CLASS);
  // a filled round-pen outline, as Sumi draws a pressure pen - not a constant-width stroked path
  check(pressureStrokes == 4, "pressure strokes become variable-width strokes");

  const Dim scale = 150.0/132;
  check(fabs(grid->props.yRuling - 20*150.0/72) < 1e-6 && fabs(grid->props.xRuling - grid->props.yRuling) < 1e-6,
      "grid paper becomes Sumi ruling at Noteful's spacing (points, not page units)");
  check(fabs(grid->width() - 1091.3385826771655*scale) < 1e-3, "page width scaled to Sumi units");
  // a stroke reaches y = 1800 on a 1543 unit page; Noteful keeps it, so the page grows
  check(grid->height() > 1800*scale, "page extended to hold ink below its edge");
  check(!grid->isCustomRuling, "paper page keeps a standard ruling");
  Page* imported = doc.pages[1];
  check(!result.warnings.empty(), "an unrenderable background is reported");
  check(fabs(imported->width() - 869*scale) < 1e-3 && fabs(imported->height() - 1315.8*scale) < 1e-3,
      "a cropped page keeps its own size");

  check(grid->outlineTitle == "Grundlagen" && grid->outlineLevel == 0, "outline entry on its page");
  check(imported->outlineTitle == "Anhang", "second outline entry on the second page");
  // Sumi has one entry per page; the child sharing Grundlagen's page is dropped and said so
  bool droppedReported = false;
  for(const std::string& warning : result.warnings)
    droppedReported = droppedReported || warning.find("Kettenregel") != std::string::npos;
  check(droppedReported, "a second entry on one page is dropped with a warning");

  check(result.title == "Mathe" && result.tags.size() == 2 && result.textBoxesSkipped == 1,
      "title, tags and skipped text boxes reported");

  // the layer table rides the document config; a Document saved directly must keep it
  check(doc.save(new FileStream(savedPath.c_str(), "wb"), NULL, Document::SAVE_FORCE), "saved");
  Document reloaded;
  check(reloaded.load(new FileStream(savedPath.c_str(), "rb")) == Document::LOAD_OK, "reloaded");
  // a default config, as a document load uses: loadConfig() only takes keys the config already knows
  ScribbleConfig reloadedCfg;
  reloadedCfg.loadConfig(reloaded.getConfigNode());
  LayerList reloadedLayers = LayerList::parse(reloadedCfg.String("layers", ""));
  check(reloadedLayers.size() == 2 && reloadedLayers.byIndex(1)->name == "Layer 2", "layer table survives save");
  check(reloaded.numPages() == 2 && reloaded.pages[0]->ensureLoaded(false)
      && std::distance(reloaded.pages[0]->children().begin(), reloaded.pages[0]->children().end()) == 12,
      "ink survives save");

  removeFile(notebookPath);
  removeFile(savedPath);
  return nbad;
}

int ScribbleTest::notefulArchiveTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: noteful archive: %s\n", what); }
  };
  const char* tmpdir = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  FSPath base(fstring("%s/sumi-noteful-archive-%lld", tmpdir, (long long)mSecSinceEpoch()));
  FSPath source = base.child("src"), library = base.child("lib"), zipLibrary = base.child("ziplib");
  std::string sample = sampleNotebook();
  auto writeBytes = [](const FSPath& path, const std::string& bytes) {
    createPath(path.parentPath());
    FileStream out(path.c_str(), "wb");
    out.write(bytes.data(), bytes.size());
  };
  // two notebooks, both titled "Mathe": one in KA, one in KA/Test
  writeBytes(source.child("KA").child("One.noteful"), sample);
  writeBytes(source.child("KA").child("Test").child("Two.noteful"), sample);
  writeBytes(source.child("KA").child("notes.txt"), "not a notebook");

  // tag path of a tag id, "/" separated, from the library's index
  auto tagPath = [](const TagStore& store, const std::string& id) {
    std::string path;
    for(const TagNode* node = store.tag(id); node; node = node->parentId.empty() ? NULL : store.tag(node->parentId))
      path = path.empty() ? node->name : node->name + "/" + path;
    return path;
  };
  auto docTagPaths = [&](const FSPath& lib, const std::string& doc) {
    TagStore store(lib.child(".write-tags").c_str());
    store.load();
    std::vector<std::string> paths;
    for(const std::string& id : ScribbleDoc::extractDocTags(doc.c_str()))
      paths.push_back(tagPath(store, id));
    std::sort(paths.begin(), paths.end());
    return paths;
  };

  NotefulImport::ArchiveResult result;
  std::string error;
  int imported = NotefulImport::importArchive(source.c_str(), library.c_str(), NotefulImport::ArchiveOptions(),
      &result, &error);
  check(imported == 2 && result.failed == 0, "directory: both notebooks imported, the text file ignored");
  check(library.child("Mathe.svgz").exists() && library.child("Mathe (2).svgz").exists(),
      "named after the notebook, a clash numbered");
  const NotefulImport::ArchiveEntry* inTest = NULL;
  for(const NotefulImport::ArchiveEntry& entry : result.entries)
    if(entry.folder == "KA/Test") inTest = &entry;
  check(inTest && !inTest->docPath.empty(), "the subfolder's notebook found");
  if(inTest) {
    std::vector<std::string> expected = {"Jahre/11", "KA/Test", "Schule/Mathe"};
    check(docTagPaths(library, inTest->docPath) == expected,
        "document carries its own tags and its folder, as subtags of their parents");
  }

  // importing again reuses the tags rather than creating a second "KA"
  NotefulImport::importArchive(source.c_str(), library.c_str());
  TagStore store(library.child(".write-tags").c_str());
  store.load();
  int kaTags = 0;
  for(const auto& pair : store.allTags())
    kaTags += pair.second.name == "KA";
  check(kaTags == 1, "tags are reused, not duplicated, by a second import");
  check(library.child("Mathe (4).svgz").exists(), "a second import adds documents rather than overwriting");

  // the same as a zip, as Noteful exports it (plus the junk macOS adds), with folder tags off
  {
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    mz_zip_writer_init_heap(&zip, 0, 0);
    mz_zip_writer_add_mem(&zip, "archive.json", "{}", 2, MZ_DEFAULT_COMPRESSION);
    mz_zip_writer_add_mem(&zip, "KA/", NULL, 0, 0);
    mz_zip_writer_add_mem(&zip, "KA/One.noteful", sample.data(), sample.size(), MZ_DEFAULT_COMPRESSION);
    mz_zip_writer_add_mem(&zip, "KA/Test/Two.noteful", sample.data(), sample.size(), 0);  // stored
    mz_zip_writer_add_mem(&zip, "__MACOSX/KA/._One.noteful", "junk", 4, 0);
    void* bytes = NULL;
    size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&zip, &bytes, &size);
    writeBytes(base.child("export.zip"), std::string((const char*)bytes, size));
    mz_free(bytes);  // finalize_heap_archive hands the buffer over; writer_end does not free it
    mz_zip_writer_end(&zip);
  }
  NotefulImport::ArchiveOptions noFolders;
  noFolders.folderTags = false;
  NotefulImport::ArchiveResult zipResult;
  imported = NotefulImport::importArchive(base.child("export.zip").c_str(), zipLibrary.c_str(), noFolders,
      &zipResult, &error);
  check(imported == 2 && zipResult.failed == 0, "zip: both notebooks imported, macOS junk skipped");
  bool noFolderTag = zipResult.entries.size() == 2;
  for(const NotefulImport::ArchiveEntry& entry : zipResult.entries) {
    std::vector<std::string> expected = {"Jahre/11", "Schule/Mathe"};
    noFolderTag = noFolderTag && docTagPaths(zipLibrary, entry.docPath) == expected;
  }
  check(noFolderTag, "folder tags off: only the notebooks' own tags");

  // a broken notebook is reported and does not stop the others
  writeBytes(source.child("KA").child("Broken.noteful"), sample.substr(0, sample.size()/2));
  NotefulImport::ArchiveResult brokenResult;
  imported = NotefulImport::importArchive(source.c_str(), base.child("lib3").c_str(), NotefulImport::ArchiveOptions(),
      &brokenResult, &error);
  check(imported == 2 && brokenResult.failed == 1, "a broken notebook fails alone");

  removeDir(base);
  return nbad;
}

int ScribbleTest::pdfImportTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pdf import: %s\n", what); }
  };
  if(!PdfImport::isAvailable())
    return 0;
  // three A4 pages, each with a blue square at (100, 100)-(300, 300) pt, PDF's y up - so 542..742 pt from
  //  the top.  No xref: MuPDF repairs that, as it would any damaged file.
  std::string pdf = "%PDF-1.4\n"
      "1 0 obj <</Type/Catalog/Pages 2 0 R>> endobj\n"
      "2 0 obj <</Type/Pages/Kids[3 0 R 5 0 R 6 0 R]/Count 3>> endobj\n"
      "3 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R>> endobj\n"
      "5 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R>> endobj\n"
      "6 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R>> endobj\n"
      "4 0 obj <</Length 29>> stream\n0 0 1 rg 100 100 200 200 re f\nendstream endobj\n"
      "trailer <</Root 1 0 R>>\n%%EOF\n";
  // RGBA of a decoded pixel
  auto pixel = [](Image& image, int x, int y) {
    const unsigned char* bytes = image.bytes() + (size_t(y)*image.width + x)*4;
    return std::vector<int>{bytes[0], bytes[1], bytes[2]};
  };
  auto isBlue = [](const std::vector<int>& rgb) { return rgb[0] < 40 && rgb[1] < 40 && rgb[2] > 200; };
  auto isWhite = [](const std::vector<int>& rgb) { return rgb[0] > 240 && rgb[1] > 240 && rgb[2] > 240; };
  const Dim scale = 300.0/72;

  PdfImport::Renderer renderer;
  check(renderer.openMemory(pdf, NULL) && renderer.numPages() == 3, "opened from memory");
  Dim widthPt = 0, heightPt = 0;
  Image page = renderer.render(0, 300, Image::PNG, &widthPt, &heightPt);
  // kept decoded, a 300 DPI page is ~35 MB, and a notebook of them ended the app on an iPad
  check(!page.isNull() && page.data == NULL && !page.encData.empty(), "page kept as its encoded bytes only");
  check(widthPt == 595 && heightPt == 842 && std::abs(page.width - int(595*scale + 0.5)) <= 1, "page size and resolution");
  if(!page.isNull()) {
    // MuPDF's RGB samples go to the encoder as they are: a swapped channel would make the square red
    check(isBlue(pixel(page, int(200*scale), int(642*scale))) && isWhite(pixel(page, int(50*scale), int(50*scale))),
        "square blue where the PDF put it, page white around it");
  }

  // the bottom-left quarter only, rendered no further: the square moves up by the 421 pt cut off above
  Image quarter = renderer.render(0, 300, Image::JPEG, NULL, NULL, Rect::ltrb(0, 0.5, 0.5, 1));
  check(!quarter.isNull() && std::abs(quarter.width - int(297.5*scale + 0.5)) <= 1
      && std::abs(quarter.height - int(421*scale + 0.5)) <= 1, "crop renders just that part");
  if(!quarter.isNull())
    check(isBlue(pixel(quarter, int(200*scale), int(221*scale))), "crop keeps the content in place");

  // a budget that cannot hold a 300 DPI page (8.7 Mpx) gets one at a lower resolution, and says so
  {
    PdfImport::MemoryBudget budget(size_t(40) << 20);
    PdfImport::Renderer limited;
    Image small = limited.openMemory(pdf, &budget) ? limited.render(0, 300, Image::PNG) : Image(0, 0);
    check(!small.isNull() && small.width < page.width/2 && small.width >= 594,
        "a page that does not fit the budget comes out smaller, never under 72 DPI");
    check(budget.reducedPages == 1 && budget.lowestDpi < 300, "the reduced page is counted");
  }
  // with the budget spent (a whole notebook held, say), a page still comes out, at 72 DPI - capped at
  //  what was left, MuPDF used to fail it and the page was dropped
  {
    PdfImport::MemoryBudget budget(size_t(1) << 20);
    budget.setInput(size_t(4) << 20);
    PdfImport::Renderer spent;
    Image coarse = spent.openMemory(pdf, &budget) ? spent.render(1, 300, Image::PNG) : Image(0, 0);
    check(!coarse.isNull() && std::abs(coarse.width - 595) <= 1, "a spent budget still gets a page, at 72 DPI");
  }

  // ImportSaver: each page written as it is made and unloaded, the file whole at the end
  const char* tmpdir = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  std::string pdfPath = fstring("%s/sumi-pdf-import-%lld.pdf", tmpdir, (long long)mSecSinceEpoch());
  std::string savedPath = pdfPath + ".svgz";
  {
    FileStream out(pdfPath.c_str(), "wb");
    out.write(pdf.data(), pdf.size());
  }
  int pages = -1;
  bool allUnloaded = true;
  bool finished = false;
  {
    Document doc;
    PdfImport::ImportSaver saver(&doc, savedPath);
    PdfImport::Options opts;
    opts.dpi = 72;  // the size of the pages does not matter here
    opts.saver = &saver;
    pages = PdfImport::importPdf(&doc, pdfPath.c_str(), opts);
    for(Page* imported : doc.pages)
      allUnloaded = allUnloaded && imported->loadStatus == Page::NOT_LOADED;
    finished = pages == 3 && saver.finish();
  }
  check(pages == 3, "every page imported");
  check(allUnloaded, "pages written are unloaded, so the import holds one at a time");
  check(finished, "saved");
  Document reloaded;
  check(reloaded.load(new FileStream(savedPath.c_str(), "rb")) == Document::LOAD_OK && reloaded.numPages() == 3,
      "the file written page by page loads with all its pages");
  bool backgrounds = reloaded.numPages() == 3;
  for(Page* loaded : reloaded.pages)
    backgrounds = backgrounds && loaded->ensureLoaded(false) && loaded->ruleNode && loaded->ruleNode->selectFirst("image");
  check(backgrounds, "every page has its background image");

  // A PDF page keeps the resolution it was imported at through ordinary saves that rewrite its page, with
  //  "Reduce image size" on - it used to come back at ~150 DPI from the first one - while a picture without
  //  the PDF background class is still reduced to its size in the document
  {
    float savedScale = SvgWriter::DEFAULT_SAVE_IMAGE_SCALED;
    const char* savedClass = SvgWriter::NO_RESAMPLE_CLASS;
    SvgWriter::DEFAULT_SAVE_IMAGE_SCALED = 1;  // savePicScaled on a 1x screen: one pixel per unit
    SvgWriter::NO_RESAMPLE_CLASS = PdfImport::BACKGROUND_CLASS;  // as ScribbleApp::loadConfig sets it
    std::string hiresPath = pdfPath + "-300.svgz", save1 = pdfPath + "-save1.svgz", save2 = pdfPath + "-save2.svgz";
    const int fullWidth = int(595*scale + 0.5);
    {
      Document doc;
      PdfImport::ImportSaver saver(&doc, hiresPath);
      PdfImport::Options opts;
      opts.dpi = 300;
      opts.saver = &saver;
      check(PdfImport::importPdf(&doc, pdfPath.c_str(), opts) == 3 && saver.finish(), "300 DPI import saved");
    }
    // pixel widths of page 0's rule layer images: the background, then the picture added below
    auto ruleImageWidths = [](const std::string& path) {
      std::vector<int> widths;
      Document doc;
      if(doc.load(new FileStream(path.c_str(), "rb")) == Document::LOAD_OK && doc.numPages() > 0
          && doc.pages[0]->ensureLoaded(false) && doc.pages[0]->ruleNode) {
        for(SvgNode* node : doc.pages[0]->ruleNode->select("image"))
          widths.push_back(static_cast<SvgImage*>(node)->m_image.width);
      }
      return widths;
    };
    // two ordinary saves, each rewriting every page (dirty pages are never copied verbatim)
    Document doc;
    bool loaded = doc.load(new FileStream(hiresPath.c_str(), "rb")) == Document::LOAD_OK && doc.numPages() == 3
        && doc.pages[0]->ensureLoaded(false);
    check(loaded, "300 DPI import reloads");
    if(loaded) {
      Image picture(800, 800);
      memset(picture.bytes(), 0xFF, size_t(800)*800*4);
      doc.pages[0]->ruleNode->addChild(new SvgImage(std::move(picture), Rect::ltwh(0, 0, 200, 200)));
      const char* paths[] = {save1.c_str(), save2.c_str()};
      for(const char* path : paths) {
        for(Page* docPage : doc.pages) {
          docPage->ensureLoaded(false);
          ++docPage->dirtyCount;
        }
        check(doc.save(new FileStream(path, "wb+"), NULL, Document::SAVE_FORCE | (Document::saveflags_t(2) << 24)),
            "ordinary save of the imported document");
      }
      std::vector<int> widths1 = ruleImageWidths(save1), widths2 = ruleImageWidths(save2);
      check(widths1.size() == 2 && std::abs(widths1[0] - fullWidth) <= 1 && widths2.size() == 2
          && std::abs(widths2[0] - fullWidth) <= 1, "a PDF page keeps its import resolution across two saves");
      check(widths1.size() == 2 && widths1[1] == 200 && widths2.size() == 2 && widths2[1] == 200,
          "a picture without the PDF class is still reduced to its size in the document");
    }
    SvgWriter::DEFAULT_SAVE_IMAGE_SCALED = savedScale;
    SvgWriter::NO_RESAMPLE_CLASS = savedClass;
    removeFile(hiresPath.c_str());
    removeFile(save1.c_str());
    removeFile(save2.c_str());
  }

  // Insert PDF: the pages go into the open document after the current page, as one undo step
  // (the same two calls as ScribbleApp::insertPdfPages, which needs the app's active document)
  {
    scribbleDoc->newDocument();
    scribbleDoc->newPage(-1);  // two pages, the second current
    scribbleDoc->newPage(-1);  // three; the current page is the last
    scribbleDoc->activeArea->gotoPage(0);
    int before = scribbleDoc->document->numPages();
    size_t undoBefore = scribbleDoc->history->undoSteps();
    {
      Document scratch;
      PdfImport::Options insertOpts;
      insertOpts.dpi = 72;
      check(PdfImport::importPdf(&scratch, pdfPath.c_str(), insertOpts) == 3 && scribbleDoc->insertPagesFrom(&scratch) == 3,
          "insert PDF succeeds");
    }
    Document* target = scribbleDoc->document;
    check(target->numPages() == before + 3, "the PDF's three pages are added to the open document");
    check(scribbleDoc->history->undoSteps() == undoBefore + 1, "inserting a PDF is a single undo step");
    // after the current page (the first), so the original second page follows the PDF
    bool placed = target->numPages() == before + 3;
    for(int ii = 1; placed && ii <= 3; ++ii)
      placed = target->pages[ii]->ensureLoaded(false) && target->pages[ii]->ruleNode
          && target->pages[ii]->ruleNode->selectFirst("image") && target->pages[ii]->isCustomRuling;
    check(placed, "the new pages follow the current page, with the PDF as their background");
    scribbleDoc->doUndoRedo(false);
    check(scribbleDoc->document->numPages() == before, "undo removes every inserted page");
    scribbleDoc->doUndoRedo(true);
    check(scribbleDoc->document->numPages() == before + 3, "redo brings them back");
    scribbleDoc->newDocument();
  }

  // pages come back in order although the next is rendered while the last is still being encoded
  {
    std::string sized = "%PDF-1.4\n1 0 obj <</Type/Catalog/Pages 2 0 R>> endobj\n"
        "2 0 obj <</Type/Pages/Kids[3 0 R 4 0 R 5 0 R 6 0 R]/Count 4>> endobj\n"
        "3 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]>> endobj\n"
        "4 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 400 400]>> endobj\n"
        "5 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 500 400]>> endobj\n"
        "6 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 600 400]>> endobj\n"
        "trailer <</Root 1 0 R>>\n%%EOF\n";
    std::string sizedPath = pdfPath + "-order.pdf";
    {
      FileStream out(sizedPath.c_str(), "wb");
      out.write(sized.data(), sized.size());
    }
    Document ordered;
    PdfImport::Options opts;
    opts.dpi = 100;
    int seen = 0;
    opts.onProgress = [&](int pageNum, int numPages) { return pageNum == seen++ && numPages == 4; };
    bool inOrder = PdfImport::importPdf(&ordered, sizedPath.c_str(), opts) == 4 && ordered.numPages() == 4;
    for(int ii = 0; inOrder && ii < 4; ++ii)
      inOrder = std::abs(ordered.pages[ii]->width() - (300 + 100*ii)*PdfImport::UNITS_PER_POINT) < 0.5;
    check(inOrder, "pages arrive in the PDF's order");
    removeFile(sizedPath.c_str());
  }

  // the import's PNG encoder (stripes on threads): exactly the pixels given, for each channel count, with
  //  stripe boundaries inside the image
  {
    const int w = 61, h = 517;
    std::vector<unsigned char> samples(size_t(w*4 + 3)*h);
    uint32_t seed = 12345;
    for(size_t ii = 0; ii < samples.size(); ++ii) {
      seed = seed*1103515245 + 12345;
      // mostly smooth with some noise, so every filter type gets chosen somewhere
      samples[ii] = (unsigned char)((ii % 7)*20 + (ii/(w*4))/3 + ((seed >> 16) & 0x7));
    }
    bool exact = true;
    for(int channels = 1; channels <= 4 && exact; ++channels) {
      ptrdiff_t stride = ptrdiff_t(w)*channels + 3;  // not tightly packed
      Image::EncodeBuff png = Image::encodePNGStriped(samples.data(), w, h, channels, stride, 5);
      Image decoded = Image::decodeBuffer(png.data(), png.size());
      const unsigned char* rgba = decoded.width == w && decoded.height == h ? decoded.bytes() : NULL;
      exact = rgba != NULL;
      for(int y = 0; exact && y < h; ++y) {
        for(int x = 0; exact && x < w; ++x) {
          const unsigned char* in = &samples[y*stride + x*channels];
          const unsigned char* out = &rgba[(size_t(y)*w + x)*4];
          int gray = in[0], alpha = channels == 2 ? in[1] : channels == 4 ? in[3] : 255;
          exact = channels <= 2 ? (out[0] == gray && out[1] == gray && out[2] == gray && out[3] == alpha)
              : (out[0] == in[0] && out[1] == in[1] && out[2] == in[2] && out[3] == alpha);
        }
      }
    }
    check(exact, "the striped PNG encoder is lossless");
  }

  // decoding ahead on a worker gives the pixels a plain decode does, also when the image moves meanwhile
  if(!page.encData.empty()) {
    // encoded only, as a page is held (`page` itself was decoded above)
    auto encodedPage = [&](){ return Image::decodeBuffer(page.encData.data(), page.encData.size()); };
    Image copy = encodedPage();
    Image fresh = encodedPage();
    bool started = copy.prefetchDecode();
    Image moved(std::move(copy));  // same encoded buffer, so the job still belongs to it
    // give the worker time to finish, so the pixels really come from it (one not started yet is dropped
    //  and the image decoded here, which would pass whatever the worker does)
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    unsigned char* ahead = moved.bytesOnce();
    unsigned char* plain = fresh.bytesOnce();
    check(started && ahead && plain && memcmp(ahead, plain, page.dataLen()) == 0, "a prefetched decode matches");
    free(ahead);
    free(plain);
    // an image destroyed while its decode runs must not crash the worker (it decodes a copy)
    {
      Image gone = encodedPage();
      gone.prefetchDecode();
    }
  }

  removeFile(pdfPath);
  removeFile(savedPath);
  return nbad;
}

// The pen's thickness presets with the relative size toggle on, seen from a selection.  A selection's
//  pen is absolute, but its row shows the draw pen's list: before the list carried its unit, the
//  presets were applied to the selection raw (three hairlines - line-height fractions read as units),
//  and a width edited in the selection's preset editor was stored raw into the line-height list, which
//  the pen then read as that many line heights - the 3.2 unit stroke that became a 144 unit pen.
// Uses only toolbar API that predates WidthPresets, so it can be run against the old toolbar.
int ScribbleTest::penWidthPresetTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pen width presets: %s\n", what); }
  };
  auto near = [](Dim a, Dim b) { return std::abs(a - b) < 1E-3*std::max(Dim(1), std::abs(b)); };
  ScribbleApp* app = scribbleDoc->app;
  PenToolbar* toolbar = app ? app->penToolbar : NULL;
  if(!toolbar) {
    check(false, "no pen toolbar");
    return nbad;
  }
  scribbleDoc->newDocument();
  scribbleMode->setMode(MODE_STROKE);
  int oldDrawTool = scribbleMode->drawTool;
  ScribblePen oldPen = *app->getPen();
  scribbleMode->drawTool = ScribbleMode::DRAWTOOL_PEN;
  std::vector<Dim> oldWidths;

  // an absolute pen first, so the list is in units, then a known set of presets and the toggle on
  ScribblePen absPen(Color::BLACK, 1.5, ScribblePen::TIP_FLAT);
  toolbar->setPen(ScribblePen(Color::BLACK, 1.4, ScribblePen::TIP_ROUND), PenToolbar::PEN_MODE);
  toolbar->setPen(absPen, PenToolbar::PEN_MODE);
  oldWidths = toolbar->activeWidths();
  toolbar->activeWidths() = {1.4, 3.0, 6.0};
  toolbar->rebuildGrids();
  Dim lineHeight = toolbar->lineHeight();
  toolbar->setRelativeWidth(true);
  check(toolbar->activeWidths().size() == 3 && near(toolbar->activeWidths()[1], 3.0/lineHeight),
      "the toggle converts the presets to line heights");
  ScribblePen relPen = toolbar->pen;
  check(relPen.hasFlag(ScribblePen::WIDTH_RELATIVE), "the toggle makes the pen relative");

  // a selected 3.2 unit stroke: tapping the thinnest preset must give it 1.4 units, not 1.4 line heights'
  //  worth of number (0.03)
  toolbar->setPen(ScribblePen(Color::BLACK, 3.2), PenToolbar::SELECTION_MODE);
  toolbar->selectWidth(0);
  check(near(toolbar->pen.width, 1.4), "a relative pen's preset applied to a selection is in document units");

  // the middle preset's editor opened from the selection: tap it, tap it again, type 3.2.  That is the
  //  selection's width, never the pen's preset - it used to redefine the preset as 3.2/lineHeight, which
  //  moved the relative pen on its next tap with no edit of the pen (docs/agent/pen-storage.md)
  std::vector<Dim> presetsBefore = toolbar->activeWidths();
  toolbar->selectWidth(1);
  check(near(toolbar->pen.width, 3.0), "the middle preset gives the selection 3 units");
  toolbar->selectWidth(1);
  check(toolbar->widthPopup->isVisible(), "tapping the selected preset opens its editor");
  if(toolbar->widthPopup->isVisible()) {
    toolbar->spinWidth->setValue(3.2);
    toolbar->updateWidth();
    check(near(toolbar->pen.width, 3.2), "a width typed into the editor goes to the selection");
    toolbar->widthPopup->setVisible(false);
  }
  toolbar->setPen(relPen, PenToolbar::PEN_MODE);
  const std::vector<Dim>& widths = toolbar->activeWidths();
  check(widths.size() == 3, "the pen still has three presets");
  check(widths == presetsBefore, "a width edited on a selection leaves the pen's presets exactly as they were");
  for(Dim width : widths)
    check(width <= 4, "no preset is past the relative spinbox limit, so every one stays editable");

  // a pen saved past the spinbox limit for its unit (here 144 line heights) is clamped on load, so the
  //  spinbox can show it and it stays editable
  {
    ScribbleConfig loadCfg;
    ScribbleMode loadedModes(&loadCfg);
    loadedModes.loadModes("0 0 0 0 0 0  4278190080 4096 144 0 0 0 0 0 0");
    check(loadedModes.drawPen.hasFlag(ScribblePen::WIDTH_RELATIVE), "the loaded pen is relative");
    check(loadedModes.drawPen.width <= 4, "a relative pen width past the spinbox limit is clamped on load");
  }

  // restore: the pen toolbar and the app's pen are app-wide state other tests rely on
  toolbar->setPen(absPen, PenToolbar::PEN_MODE);
  toolbar->setRelativeWidth(false);
  toolbar->activeWidths() = oldWidths;
  toolbar->rebuildGrids();
  scribbleMode->drawTool = oldDrawTool;
  app->setPen(oldPen);
  app->updatePenToolbar();
  scribbleDoc->newDocument();
  return nbad;
}

// The pen and a selection share the pen toolbar.  With ink selected and the pen back in hand (Switch Back
//  after a selection), the toolbar used to stay the selection's: the pen row showed the selection's
//  absolute width without the Relative size toggle and edited the selection.  And "Use as Pen" (removed)
//  handed the draw pen the selection's flagless absolute pen, so a relative pen became absolute for good.
int ScribbleTest::penSelectionTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pen and selection: %s\n", what); }
  };
  auto near = [](Dim a, Dim b) { return std::abs(a - b) < 1E-3*std::max(Dim(1), std::abs(b)); };
  ScribbleApp* app = scribbleDoc->app;
  PenToolbar* toolbar = app ? app->penToolbar : NULL;
  if(!toolbar) {
    check(false, "no pen toolbar");
    return nbad;
  }
  scribbleDoc->newDocument();
  int oldDrawTool = scribbleMode->drawTool;
  ScribblePen oldPen = *app->getPen();
  scribbleMode->drawTool = ScribbleMode::DRAWTOOL_PEN;

  // a stroke 3 units wide, selected
  scribbleDoc->app->setPen(ScribblePen(Color::BLUE, 3));
  scribbleMode->setMode(MODE_STROKE);
  ie(120, 160, 0, pen, press);  ie(300, 160, 0, pen);  ie(0, 0, 0, pen, release);
  scribbleArea->selectAll();
  check(scribbleArea->hasSelection(), "the stroke is selected");
  Element* stroke = scribbleArea->currPage->strokeCount() == 1 ? *scribbleArea->currPage->children().begin() : NULL;
  Dim strokeWidth = stroke ? stroke->node->getFloatAttr("stroke-width", 0) : 0;

  // whose toolbar it is: the select tool's, the selection's; the pen's, the pen's - unless the selection
  //  popup is open on it
  check(ScribbleApp::penToolbarEditsSelection(scribbleArea, MODE_SELECTLASSO, false),
      "with the select tool in hand the toolbar edits the selection");
  check(!ScribbleApp::penToolbarEditsSelection(scribbleArea, MODE_STROKE, false),
      "with the pen back in hand the toolbar edits the pen, though ink is still selected");
  check(ScribbleApp::penToolbarEditsSelection(scribbleArea, MODE_STROKE, true),
      "the selection popup's items edit the selection whatever the tool");
  check(!ScribbleApp::penToolbarEditsSelection(NULL, MODE_SELECTLASSO, true), "no area, no selection");

  // the pen row in the pen's hands: a relative pen keeps its unit and its toggle, and a width edit goes
  //  to the pen and leaves the stroke alone
  ScribblePen relPen(Color::BLACK, 0.1, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_RELATIVE);
  app->setPen(relPen);
  bool selMode = ScribbleApp::penToolbarEditsSelection(scribbleArea, MODE_STROKE, false);
  int dashStyle;
  toolbar->setPen(selMode ? scribbleArea->getPenForSelection(&dashStyle) : *app->getPen(),
      selMode ? PenToolbar::SELECTION_MODE : PenToolbar::PEN_MODE);
  check(toolbar->relativeWidths(), "the pen row shows the relative pen, not the selection's absolute width");
  check(toolbar->relWidthRow->isVisible(), "...with its Relative size toggle");
  toolbar->spinWidth->setValue(0.2);
  toolbar->updateWidth();
  check(near(app->getPen()->width, 0.2) && app->getPen()->hasFlag(ScribblePen::WIDTH_RELATIVE),
      "a width edit on the pen row sets the pen");
  if(stroke)
    check(near(stroke->node->getFloatAttr("stroke-width", 0), strokeWidth), "...and not the selected stroke");

  // a pen-only change sent while the toolbar is the selection's (it once meant "Use as Pen", since
  //  removed) writes nothing to the draw pen: only the pen's own quick settings change a pen
  ScribblePen penBefore = *app->getPen();
  toolbar->setPen(ScribblePen(Color::RED, 3.2), PenToolbar::SELECTION_MODE);
  toolbar->onChanged(PenToolbar::PEN_CHANGED);
  check(*app->getPen() == penBefore, "a selection's toolbar never writes the draw pen");

  scribbleDoc->clearSelection();
  scribbleMode->drawTool = oldDrawTool;
  app->setPen(oldPen);
  app->updatePenToolbar();
  scribbleDoc->newDocument();
  return nbad;
}

// Undo and redo keep the selection when its elements survive the step (pen-and-tools.md, "Selection across undo")
int ScribbleTest::undoSelectionTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: undo selection: %s\n", what); }
  };
  ScribbleApp* app = scribbleDoc->app;
  scribbleDoc->newDocument();
  int oldDrawTool = scribbleMode->drawTool;
  ScribblePen oldPen = *app->getPen();
  scribbleMode->drawTool = ScribbleMode::DRAWTOOL_PEN;
  app->setPen(ScribblePen(Color::BLUE, 3));
  scribbleMode->setMode(MODE_STROKE);
  ie(120, 160, 0, pen, press);  ie(300, 160, 0, pen);  ie(0, 0, 0, pen, release);
  Element* first = scribbleArea->currPage->strokeCount() == 1 ? *scribbleArea->currPage->children().begin() : NULL;
  ie(120, 260, 0, pen, press);  ie(300, 260, 0, pen);  ie(0, 0, 0, pen, release);
  check(first && scribbleArea->currPage->strokeCount() == 2, "two strokes drawn");
  if(!first)
    return nbad + 1;

  // the unrelated change (the second stroke) is undone: the first stroke stays selected
  scribbleArea->selectTapped(first);
  check(scribbleArea->hasSelection(), "the first stroke is selected");
  scribbleDoc->doUndoRedo(false);
  check(scribbleArea->currPage->strokeCount() == 1, "the second stroke was undone");
  check(scribbleArea->hasSelection() && scribbleArea->selection()->count() == 1
      && scribbleArea->selection()->strokes.front() == first, "undoing another stroke keeps the selection");
  scribbleDoc->doUndoRedo(true);
  check(scribbleArea->currPage->strokeCount() == 2, "redone");
  check(scribbleArea->hasSelection() && scribbleArea->selection()->count() == 1, "redo keeps it too");

  // both selected, the creation of one undone: only the survivor stays selected
  scribbleArea->selectAll();
  check(scribbleArea->selection() && scribbleArea->selection()->count() == 2, "both selected");
  scribbleDoc->doUndoRedo(false);
  check(scribbleArea->hasSelection() && scribbleArea->selection()->count() == 1
      && scribbleArea->selection()->strokes.front() == first, "the removed stroke drops out of the selection");

  // the selected stroke's own creation undone: nothing left, selection cleared
  scribbleDoc->doUndoRedo(false);
  check(scribbleArea->currPage->strokeCount() == 0, "the first stroke was undone");
  check(!scribbleArea->hasSelection(), "undoing the selected stroke's creation clears the selection");

  scribbleDoc->clearSelection();
  scribbleMode->drawTool = oldDrawTool;
  app->setPen(oldPen);
  scribbleDoc->newDocument();
  return nbad;
}

// A pen's width is written by the width control and by nothing else (pen-and-tools.md, "Pen width is
//  written in one place").  Each block below is a path that used to write it.
int ScribbleTest::penWidthWriteTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pen width write: %s\n", what); }
  };
  auto near = [](Dim a, Dim b) { return std::abs(a - b) < 1E-6*std::max(Dim(1), std::abs(b)); };
  ScribbleApp* app = scribbleDoc->app;
  PenToolbar* toolbar = app ? app->penToolbar : NULL;
  if(!toolbar) {
    check(false, "no pen toolbar");
    return nbad;
  }
  scribbleDoc->newDocument();
  int oldDrawTool = scribbleMode->drawTool;
  ScribblePen oldPen = *app->getPen();
  scribbleMode->drawTool = ScribbleMode::DRAWTOOL_PEN;
  scribbleMode->setMode(MODE_STROKE);
  SpinBox* spin = toolbar->spinWidth;
  TextBox* spinText = static_cast<TextBox*>(spin->containerNode()->selectFirst(".spinbox_text")->ext());
  const ScribblePen absPen(Color::BLACK, 1.6, ScribblePen::TIP_ROUND);
  const ScribblePen relPen(Color::BLUE, 0.75, ScribblePen::TIP_CHISEL | ScribblePen::WIDTH_RELATIVE);

  // a width typed and not committed (the iPad's number pad has no Return) is committed when the width
  //  popup hides - and setPen() hid it after taking the next pen, so 30 units typed for the pen became
  //  the relative pen's 30 line heights.  Hiding sends the focus loss only to a popup that is on screen,
  //  and the test's toolbar may not be, so whatever hides it is shown for the duration.
  std::vector<Widget*> unhidden;
  for(Widget* ancestor = toolbar->widthPopup->parent(); ancestor; ancestor = ancestor->parent()) {
    if(!ancestor->isVisible()) {
      ancestor->setVisible(true);
      unhidden.push_back(ancestor);
    }
  }
  app->setPen(absPen);
  app->updatePenToolbar();
  openAutoClosePopup(toolbar->widthPopup);
  app->gui->setFocused(spin);
  spinText->setText("30");
  check(toolbar->widthPopup->isDisplayed() && spin->window()->focusedWidget == spin,
      "(setup) the width popup is up with 30 typed into its box");
  app->setPen(relPen);
  app->updatePenToolbar();
  closeAutoClosePopup(toolbar->widthPopup);
  for(Widget* ancestor : unhidden)
    ancestor->setVisible(false);
  check(near(app->getPen()->width, 0.75) && app->getPen()->hasFlag(ScribblePen::WIDTH_RELATIVE),
      "a width typed for one pen does not land on the pen switched to");

  // any other change hands back the toolbar's whole pen: a width the toolbar holds and the pen does not
  //  must not become the pen's
  toolbar->pen.width = 2.5;
  toolbar->onChanged(PenToolbar::COLOR_CHANGED);
  check(near(app->getPen()->width, 0.75), "a color change does not write the width");
  toolbar->pen.setFlag(ScribblePen::WIDTH_RELATIVE, false);
  toolbar->onChanged(PenToolbar::PEN_CHANGED);
  check(app->getPen()->hasFlag(ScribblePen::WIDTH_RELATIVE) && near(app->getPen()->width, 0.75),
      "a flag change does not write the width's unit");
  app->updatePenToolbar();
  check(near(toolbar->pen.width, 0.75), "the toolbar shows the pen's width again");
  // ...while the width control still does
  spin->setValue(0.5);
  toolbar->updateWidth();
  check(near(app->getPen()->width, 0.5) && app->getPen()->hasFlag(ScribblePen::WIDTH_RELATIVE),
      "the width control sets the width");

  // the selection popup's width item, with the toolbar on the pen, edits nothing
  for(auto& sw : toolbar->singleWidths) {
    if(sw->selectionOnly)
      toolbar->setSingleWidth(sw.get(), 3.2);
  }
  check(near(app->getPen()->width, 0.5), "the selection popup's width item does not write the pen");

  // Return without an edit re-parses the box's "%.3g" text, which must not round the pen
  const Dim fine = 0.0311111;
  app->setPen(ScribblePen(Color::BLACK, fine, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_RELATIVE));
  app->updatePenToolbar();
  spin->updateValueFromText(spinText->text().c_str());
  check(app->getPen()->width == fine, "Return on the unchanged width does not round it");
  // ...shown in percent: 0.4365 shows as "43.6%" while "%.3g" of the fraction is "0.437", so a check made
  //  in the fraction's own units took the unedited text for an edit and set 0.436 (pen-storage.md)
  const Dim percentEdge = 0.4365;
  app->setPen(ScribblePen(Color::BLACK, percentEdge, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_RELATIVE));
  app->updatePenToolbar();
  spin->updateValueFromText(spinText->text().c_str());
  check(app->getPen()->width == percentEdge, "Return on an unchanged width shown in percent does not round it");

  // number keys pick tools, and no key recalls a pen: 1-8 (and ; and ') used to load a saved pen over the
  //  current one, the only width writer outside the quick settings left (saved pens are gone)
  if(app->win) {
    auto pressKey = [&](SDL_Keycode sym) {
      SDL_Event event = {};
      event.type = SDL_KEYDOWN;
      event.key.keysym.sym = sym;
      app->keyPressEvent(&event);
      ScribbleInput::pressedKey = 0;  // an unhandled key is held as the pen button's emulation
    };
    const ScribblePen keyPen(Color::BLUE, 0.4, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_RELATIVE);
    app->setPen(keyPen);
    app->updatePenToolbar();
    // the keys act on the app's tools: app->scribbleMode, not this test's own ScribbleMode, which
    //  ScribbleTest(path) builds for its document and which no key reaches - checking that one is why
    //  these two failed on every run
    ScribbleMode* appMode = app->scribbleMode;
    pressKey(SDLK_1);
    check(appMode->getMode() == MODE_PAN, "key 1 picks Pan, the toolbar's first tool");
    pressKey(SDLK_SEMICOLON);
    pressKey(SDLK_QUOTE);
    check(appMode->currDrawPen() == keyPen, "number and pen-cycling keys leave the pen alone");
    app->setMode(MODE_STROKE);
  }

  // saved and loaded: a marker the user turned absolute stays absolute (it was converted back to line
  //  heights on every start), and a fine relative pen keeps its width (it was raised to 0.01 line heights)
  {
    ScribbleConfig modesCfg;
    ScribbleMode saved(&modesCfg);
    saved.loadModes("");
    saved.highlightPen = ScribblePen(Color(255, 64, 224, 165), 30,
        ScribblePen::TIP_CHISEL | ScribblePen::DRAW_UNDER);
    saved.drawPen = ScribblePen(Color::BLACK, 0.25/40, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_RELATIVE);
    std::string modes = saved.saveModes();
    ScribbleMode loaded(&modesCfg);
    loaded.loadModes(modes.c_str());
    check(!loaded.highlightPen.hasFlag(ScribblePen::WIDTH_RELATIVE) && near(loaded.highlightPen.width, 30),
        "a marker turned absolute loads absolute and as wide");
    check(loaded.drawPen.hasFlag(ScribblePen::WIDTH_RELATIVE) && near(loaded.drawPen.width, 0.25/40),
        "a fine relative pen loads as fine");
    // a config from before relative widths (no unit word) still has its marker converted, once
    loaded.loadModes("0 0 0 0 0 0  4278190080 0 1.6 0 0 0 0 0 0  2768257216 0 30 0 0 0 0 0 0");
    check(loaded.highlightPen.hasFlag(ScribblePen::WIDTH_RELATIVE)
        && near(loaded.highlightPen.width, 30/Page::BLANK_Y_RULING), "an old absolute marker is converted");
  }

  scribbleMode->drawTool = oldDrawTool;
  app->setPen(oldPen);
  app->updatePenToolbar();
  scribbleDoc->newDocument();
  return nbad;
}

// MainWindow::refreshUI() pushes the pen into the toolbar after every stroke, and PenToolbar::setPen()
//  returns early when nothing it draws has changed.  That early-out was dead for years: operator==
//  compared the pen with memcmp, padding included, and identical pens built in different places
//  differed there.
int ScribbleTest::penToolbarRefreshTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pen toolbar refresh: %s\n", what); }
  };
  // two equal pens with different garbage in their padding - this is what memcmp got wrong.  The garbage
  //  is written after construction: -O2 merges the member stores into whole words, zeroing the padding,
  //  so pens merely built over different buffers came out byte-identical and compared equal either way.
  ScribblePen penA(Color::BLUE, 2.5, ScribblePen::TIP_ROUND, 0.5, 2);
  ScribblePen penB(Color::BLUE, 2.5, ScribblePen::TIP_ROUND, 0.5, 2);
  unsigned char* bytesB = reinterpret_cast<unsigned char*>(&penB);
  size_t afterColor = offsetof(ScribblePen, color) + sizeof(Color);
  size_t afterFlags = offsetof(ScribblePen, flags) + sizeof(penB.flags);
  memset(bytesB + afterColor, 0xA5, offsetof(ScribblePen, width) - afterColor);
  memset(bytesB + afterFlags, 0xA5, sizeof(ScribblePen) - afterFlags);
  check(afterColor < offsetof(ScribblePen, width) || afterFlags < sizeof(ScribblePen),
      "ScribblePen has padding (else this check tests nothing)");
  check(penA == penB, "equal pens compare equal whatever their padding holds");
  ScribblePen penC = penA;
  penC.width = 2.6;
  check(!(penA == penC), "...and a different width is a different pen");

  ScribbleApp* app = scribbleDoc->app;
  PenToolbar* toolbar = app ? app->penToolbar : NULL;
  if(!toolbar) {
    check(false, "no pen toolbar");
    return nbad;
  }
  scribbleDoc->newDocument();
  int oldDrawTool = scribbleMode->drawTool;
  ScribblePen oldPen = *app->getPen();
  scribbleMode->drawTool = ScribbleMode::DRAWTOOL_PEN;
  scribbleMode->setMode(MODE_STROKE);

  app->setPen(ScribblePen(Color::BLUE, 2));
  app->updatePenToolbar();
  check(toolbar->colorPicker->color() == Color(Color::BLUE), "the color box shows the pen's color");
  // the box changed behind the toolbar's back stays changed through a refresh with the same pen: the
  //  refresh after a stroke is the early-out, not a rewrite of the box
  toolbar->colorPicker->setColor(Color::GREEN);
  app->updatePenToolbar();
  check(toolbar->colorPicker->color() == Color(Color::GREEN), "a refresh with an unchanged pen is skipped");
  app->setPen(ScribblePen(Color::RED, 2));
  app->updatePenToolbar();
  check(toolbar->colorPicker->color() == Color(Color::RED), "...but a new color reaches the color box");

  // same pen, recolored page: the width display draws the page, so the early-out must not hold it back
  Page* page = toolbar->currentPage();  // the page the toolbar measures against
  if(page) {
    Color oldPageColor = page->props.color;
    page->props.color = Color(0x20, 0x40, 0x60);
    app->updatePenToolbar();
    SvgNode* bg = toolbar->rulingPreview->node->selectFirst(".page-bg");
    Color shown = bg ? bg->getColorAttr("fill") : Color(Color::INVALID_COLOR);
    Color expected = ScribbleApp::displayColor(page->props.color);
    if(!(shown == expected))
      printf("page-bg fill %08X, expected %08X\n", shown.argb(), expected.argb());
    check(shown == expected, "the width display follows the page color with the pen unchanged");
    page->props.color = oldPageColor;
  }

  scribbleMode->drawTool = oldDrawTool;
  app->setPen(oldPen);
  app->updatePenToolbar();
  scribbleDoc->newDocument();
  return nbad;
}

// A pen stays exactly as the user set it (docs/agent/pen-storage.md).  Part one is the swatch row across a
//  tab switch: the active document's palette changes under the toolbar (in memory - no loadConfig() - and
//  freshly loaded), and the row, the pen's colour and the selection ring have to follow it by slot, with
//  the user's edits kept.  Part two drives every tool's width through a long pseudo-random run of the
//  things that happen to a pen without the user touching its width, and requires it bit-identical.
int ScribbleTest::penPersistTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pen persist: %s\n", what); }
  };
  ScribbleApp* app = scribbleDoc->app;
  PenToolbar* toolbar = app ? app->penToolbar : NULL;
  ScribbleDoc* adoc = app && app->activeArea() ? app->activeArea()->scribbleDoc : NULL;
  if(!toolbar || !adoc) {
    check(false, "no pen toolbar or active document");
    return nbad;
  }
  // the app's tools, not this test's own ScribbleMode (ScribbleTest(path) builds one for its document)
  ScribbleMode* appMode = app->scribbleMode;
  // everything changed here is put back at the end
  std::string modesBefore = appMode->saveModes();
  std::vector<ColorRef> swatchesBefore = toolbar->swatches;
  WidthPresets* lists[4] = {&toolbar->savedWidths, &toolbar->savedMarkerWidths,
      &toolbar->savedEphemeralWidths, &toolbar->savedTapeWidths};
  WidthPresets listsBefore[4] = {*lists[0], *lists[1], *lists[2], *lists[3]};
  ColorRef refsBefore[4];
  std::copy(std::begin(app->penColorRefs), std::end(app->penColorRefs), refsBefore);
  PaletteRecipe recipeBefore = adoc->cfg->themeRecipe();
  Page* page = toolbar->currentPage();
  Dim rulingBefore = page ? page->props.yRuling : 0;

  PaletteRecipe recipeA = paletteThemeRecipe(*paletteThemeByIndex(0), false);
  PaletteRecipe recipeB = paletteThemeRecipe(*paletteThemeByIndex(1), false);
  Palette palA, palB;
  generatePalette(recipeA, &palA);
  generatePalette(recipeB, &palB);
  // a switch to another tab is, for the toolbar, the active document's palette changing under it: in
  //  memory (no loadConfig(), which is what a tab already loaded gets) or freshly loaded from its file
  auto showTheme = [&](const PaletteRecipe& recipe, bool fresh) {
    adoc->cfg->setThemeRecipe(recipe);
    adoc->invalidatePalette();
    if(fresh)
      adoc->loadConfig(false);
    app->updatePenToolbar();  // what refreshUI() runs after every switch
  };
  auto ringed = [&](size_t idx) {
    return idx < toolbar->colorPalette->items.size() && toolbar->colorPalette->items[idx]->isChecked();
  };
  auto pick = [&](int idx) {
    if(!ringed(idx))
      toolbar->selectColor(idx);  // a tap on the ringed one opens its editor instead
    closeAutoClosePopup(toolbar->palettePopup);
  };

  // --- part one: swatches and the pen's colour across tab switches
  for(int tool : {int(ScribbleMode::DRAWTOOL_PEN), int(ScribbleMode::DRAWTOOL_HIGHLIGHT)}) {
    bool marker = tool == ScribbleMode::DRAWTOOL_HIGHLIGHT;
    const char* toolName = marker ? "marker" : "pen";
    auto penSlot = [&](const Palette& pal, int family) {
      return marker ? vividMarker(pal.families[family].hl, pal.recipe.vividness) : pal.families[family].base;
    };
    showTheme(recipeA, true);
    app->setDrawTool(tool);
    app->updatePenToolbar();
    toolbar->swatches = {ColorRef::inPalette(&palA, palA.neutral), ColorRef::inPalette(&palA, palA.families[2].base),
        ColorRef::inPalette(&palA, palA.families[5].base), ColorRef::inPalette(&palA, palA.families[8].base)};
    toolbar->rebuildGrids();
    pick(1);
    check(ringed(1), fstring("%s: a picked swatch is ringed", toolName).c_str());
    // the user edits swatch 3 through the theme grid (tap the ringed swatch, pick another colour)
    toolbar->setSwatchColor(3, palA.families[10].base);
    pick(1);
    for(bool fresh : {false, true}) {
      const char* how = fresh ? "loaded tab" : "tab in memory";
      showTheme(recipeB, fresh);
      check(toolbar->swatchColor(3) == palB.families[10].base && toolbar->swatchColor(1) == palB.families[2].base,
          fstring("%s, %s: the row shows the other theme's colours in the same slots", toolName, how).c_str());
      // ...and draws them: a tab in memory runs no loadConfig(), so nothing rebuilt the row
      Widget* dot = toolbar->colorPalette->items.size() > 3 ? toolbar->colorPalette->items[3]->selectFirst(".btn-color") : NULL;
      check(dot && dot->node->getColorAttr("fill") == ScribbleApp::displayColor(toolbar->toolColor(palB.families[10].base)),
          fstring("%s, %s: the swatch is drawn in the other theme's colour", toolName, how).c_str());
      check(app->getPen()->color == penSlot(palB, 2) && appMode->penForDrawTool(tool).color == penSlot(palB, 2),
          fstring("%s, %s: the pen follows to its slot's colour", toolName, how).c_str());
      check(ringed(1) && !ringed(2), fstring("%s, %s: its swatch is still ringed", toolName, how).c_str());
      pick(2);
      check(ringed(2) && !ringed(1), fstring("%s, %s: a swatch picked after the switch is ringed", toolName, how).c_str());
      pick(1);
      showTheme(recipeA, fresh);
      check(toolbar->swatchColor(3) == palA.families[10].base,
          fstring("%s, %s: the edited swatch is still there back in the first theme", toolName, how).c_str());
      check(app->getPen()->color == penSlot(palA, 2) && ringed(1),
          fstring("%s, %s: the pen comes back to the first theme's colour exactly, ringed", toolName, how).c_str());
    }
    // the custom colour editor on the ringed swatch: the pen gets the tool's colour (the marker's vivid,
    //  translucent one), not the opaque ink - which drew the marker solid and lost the ring
    toolbar->colorPopupIdx = 1;
    toolbar->colorPopupPicker->onColorChanged(palA.families[6].base);
    check(ringed(1) && app->getPen()->color == penSlot(palA, 6),
        fstring("%s: a colour from the custom editor keeps the swatch ringed and the tool's colour", toolName).c_str());
    toolbar->colorPopupIdx = -1;
    // the row's config text brings back the same slots
    ScribbleConfig saved;
    toolbar->saveConfig(&saved);
    std::vector<ColorRef> reloaded;
    for(auto& token : splitStringRef(saved.String("savedSwatches", ""), ',', true)) {
      ColorRef ref;
      if(ColorRef::parse(token.toString().c_str(), &ref))
        reloaded.push_back(ref);
    }
    bool same = reloaded.size() == toolbar->swatches.size();
    for(size_t ii = 0; same && ii < reloaded.size(); ++ii)
      same = reloaded[ii].family == toolbar->swatches[ii].family && reloaded[ii].variant == toolbar->swatches[ii].variant;
    check(same, fstring("%s: the row is saved as its slots", toolName).c_str());
  }

  // --- part two: widths
  const int tools[4] = {ScribbleMode::DRAWTOOL_PEN, ScribbleMode::DRAWTOOL_HIGHLIGHT,
      ScribbleMode::DRAWTOOL_EPHEMERAL, ScribbleMode::DRAWTOOL_TAPE};
  Dim expected[4];
  std::vector<Dim> expectedPresets[4];
  for(int tool : tools) {
    app->setDrawTool(tool);
    app->updatePenToolbar();
    expected[tool] = appMode->penForDrawTool(tool).width;
    expectedPresets[tool] = lists[tool]->widths;
  }
  unsigned int seed = 20261019;
  auto rnd = [&](int n) { seed = seed*1103515245u + 12345u; return int((seed >> 16) % unsigned(n)); };
  // widths with every digit used, as a converted or typed width has
  auto userWidth = [&](int tool) {
    bool rel = appMode->penForDrawTool(tool).hasFlag(ScribblePen::WIDTH_RELATIVE);
    return rel ? 0.01 + rnd(2000)/1000.0/(1 + rnd(7)) : 0.1 + rnd(1000)/(7.0 + rnd(9));
  };
  const Dim rulings[] = {0, 40, 1500/37.8, 45, 100/3.0};
  const char* opNames[] = {"set width", "switch tool", "other ruling (tab with another paper)",
      "tab with another theme", "selection and back", "restart (save and load)", "Relative size off and on",
      "preset tap", "Return without an edit", "width editor opened and closed", "Relative size toggled once",
      "Relative size off, another ruling, on"};
  bool failed = false;
  for(int step = 0; step < 300 && !failed; ++step) {
    int tool = appMode->drawTool;
    int op = rnd(12);
    switch(op) {
    case 0:
      toolbar->spinWidth->setValue(userWidth(tool));
      toolbar->updateWidth();
      expected[tool] = toolbar->spinWidth->value();
      break;
    case 1:
      app->setDrawTool(tools[rnd(4)]);
      app->updatePenToolbar();
      break;
    case 2:
      if(page)
        page->props.yRuling = rulings[rnd(5)];
      app->updatePenToolbar();
      break;
    case 3:
      showTheme(rnd(2) ? recipeA : recipeB, rnd(2) != 0);
      break;
    case 4:
      toolbar->setPen(ScribblePen(Color::RED, rnd(2) ? 1.59 : 0.3), PenToolbar::SELECTION_MODE);
      app->updatePenToolbar();
      break;
    case 5: {
      std::string modes = appMode->saveModes();
      appMode->loadModes(modes.c_str());
      app->currPen = appMode->currDrawPen();
      for(WidthPresets* list : lists) {
        std::string text = list->serialize();
        list->parse(text.c_str());
      }
      toolbar->shownValid = false;  // as a new toolbar would be
      app->updatePenToolbar();
      break;
    }
    case 6: {
      bool rel = toolbar->relativeWidths();
      toolbar->setRelativeWidth(!rel);
      toolbar->setRelativeWidth(rel);
      break;
    }
    case 7: {
      int idx = rnd(3);
      if(!WidthPresets::sameWidth(toolbar->presetWidth(idx), toolbar->pen.width))
        expected[tool] = toolbar->presetWidth(idx);
      toolbar->selectWidth(idx);
      closeAutoClosePopup(toolbar->widthPopup);
      break;
    }
    case 8: {
      TextBox* text = static_cast<TextBox*>(toolbar->spinWidth->containerNode()->selectFirst(".spinbox_text")->ext());
      std::string shown = text->text();
      Dim penBefore = toolbar->pen.width, spinBefore = toolbar->spinWidth->value();
      int modeBefore = toolbar->mode;
      toolbar->spinWidth->updateValueFromText(shown.c_str());
      if(appMode->penForDrawTool(tool).width != expected[tool])
        printf("pen persist: Return on '%s', toolbar pen %.17g, spin %.17g, toolbar mode %d, tool %d widthsTool %d\n",
            shown.c_str(), penBefore, spinBefore, modeBefore, tool, toolbar->widthsTool);
      break;
    }
    case 9:
      for(int idx = 0; idx < 3; ++idx) {
        if(WidthPresets::sameWidth(toolbar->presetWidth(idx), toolbar->pen.width)) {
          toolbar->selectWidth(idx);  // the ringed preset: opens its editor
          app->gui->setFocused(toolbar->spinWidth);
          closeAutoClosePopup(toolbar->widthPopup);
          app->gui->setFocused(app->activeArea()->widget);
          break;
        }
      }
      break;
    case 10:
      toolbar->setRelativeWidth(!toolbar->relativeWidths());
      expected[tool] = appMode->penForDrawTool(tool).width;
      expectedPresets[tool] = lists[tool]->widths;
      break;
    case 11: {
      bool rel = toolbar->relativeWidths();
      toolbar->setRelativeWidth(!rel);
      if(page)
        page->props.yRuling = rulings[rnd(5)];
      app->updatePenToolbar();
      toolbar->setRelativeWidth(rel);
      break;
    }
    }
    for(int tt : tools) {
      if(appMode->penForDrawTool(tt).width != expected[tt] || lists[tt]->widths != expectedPresets[tt]) {
        printf("pen persist: step %d, %s: tool %d width %.17g, expected %.17g\n", step, opNames[op], tt,
            appMode->penForDrawTool(tt).width, expected[tt]);
        failed = true;
        break;
      }
    }
  }
  check(!failed, "every tool's width and presets stay exactly as set through 300 steps of switching, "
      "saving and loading");

  // --- part three: a relative pen (Relative size on throughout, 3-7% of a line) through what a user does
  //  with ink while it is in hand: selections on the page and in a Paper Patch, their widths edited from
  //  the toolbar row (a preset, the ringed preset's editor: steps, a typed width, a scrub, Return) and from
  //  the selection popup's width item, undo, Switch Back, other rulings, restarts.  None of that is an
  //  edit of the pen, so the pen and its presets must come out bit-identical; only the pen's own edits
  //  (a width set, a preset tapped, the pen's preset editor) move them.
  ScribbleArea* area = app->activeArea();
  Page* apage = area ? area->currPage : NULL;
  if(apage) {
    size_t stepsStart = adoc->history->undoSteps();
    app->setDrawTool(ScribbleMode::DRAWTOOL_PEN);
    app->setMode(MODE_STROKE);
    app->setPen(ScribblePen(Color::BLACK, 0.05, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_RELATIVE));
    toolbar->savedWidths.parse("rel:0.03,0.05,0.07");
    toolbar->shownValid = false;
    app->updatePenToolbar();
    Dim expPen = 0.05;
    std::vector<Dim> expPresets = toolbar->savedWidths.widths;
    // a Paper Patch with its own, finer line
    Rect patchRect = Rect::ltwh(apage->width()*0.55, apage->height()*0.5, apage->width()*0.4, apage->height()*0.3);
    Element* patch = area->addRulingRegion(patchRect);
    if(patch) {
      RulingRegionParams params = patch->regionParams();
      params.yRuling = 100/3.0;
      area->setSelRegionParams(params);
    }
    area->clearSelection();
    size_t stepsWithPatch = adoc->history->undoSteps();
    auto addInk = [&](bool inPatch) {
      Point a = inPatch ? Point(patchRect.left + 20 + rnd(100), patchRect.top + 30 + rnd(100))
                        : Point(140 + rnd(200), 120 + rnd(300));
      SvgPath* node = new SvgPath();
      node->path()->moveTo(a);
      node->path()->lineTo(a + Point(60 + rnd(40), rnd(9) - 4));
      node->setAttr<color_t>("fill", Color::NONE);
      setSvgStrokeColor(node, Color::BLACK);
      // as the pen draws it: its relative width resolved against the line it is drawn in
      node->setAttr<float>("stroke-width", float(area->resolvedPen(a).width));
      node->setAttr<int>("stroke-linecap", Painter::RoundCap);
      node->addClass(Element::STROKE_PEN_CLASS);
      Element* s = new Element(node);
      adoc->startAction(area->getCurrPageNum());
      apage->addStroke(s);
      adoc->endAction();
      return s;
    };
    // select one new stroke with the select tool in hand: the toolbar row is then the selection's
    auto selectInk = [&](bool inPatch) {
      Element* s = addInk(inPatch);
      area->clearSelection();
      Selection* sel = new Selection(apage);
      new RectSelector(sel, 1, true);
      s->setSelected(sel);
      sel->strokes.push_back(s);
      sel->shrink();
      area->currSelection = sel;
      app->setMode(MODE_SELECTRECT);
      app->updatePenToolbar();
    };
    PenToolbar::SingleWidth* selItem = NULL;
    for(auto& sw : toolbar->singleWidths)
      if(sw->selectionOnly)
        selItem = sw.get();
    auto ringedPreset = [&]() {
      for(int idx = 0; idx < int(toolbar->activeWidths().size()); ++idx)
        if(WidthPresets::sameWidth(toolbar->presetWidth(idx), toolbar->pen.width))
          return idx;
      return -1;
    };
    auto penMode = [&]() { return toolbar->mode == PenToolbar::PEN_MODE; };
    const char* selOpNames[] = {"pen: set width", "pen: preset tap", "select ink on the page",
        "select ink in the patch", "selection: preset tap", "selection: ringed preset's editor, step",
        "selection: ringed preset's editor, typed width", "selection: ringed preset's editor, scrub",
        "selection: ringed preset's editor, Return", "selection popup: preset", "selection popup: step",
        "undo", "deselect, pen back", "Switch Back (pen in hand, ink still selected)", "other ruling",
        "restart (save and load)", "pen: its ringed preset's editor, step"};
    bool selFailed = false;
    for(int step = 0; step < 1200 && !selFailed; ++step) {
      int op = rnd(17);
      switch(op) {
      case 0:
        if(penMode()) {
          toolbar->spinWidth->setValue(0.03 + rnd(4001)/100000.0);
          toolbar->updateWidth();
          expPen = toolbar->spinWidth->value();
        }
        break;
      case 1:
        if(penMode()) {
          int idx = rnd(3);
          if(!WidthPresets::sameWidth(toolbar->presetWidth(idx), toolbar->pen.width))
            expPen = toolbar->presetWidth(idx);
          toolbar->selectWidth(idx);
          closeAutoClosePopup(toolbar->widthPopup);
        }
        break;
      case 2:
      case 3:
        selectInk(op == 3);
        break;
      case 4:
        if(toolbar->mode == PenToolbar::SELECTION_MODE) {
          toolbar->selectWidth(rnd(3));
          closeAutoClosePopup(toolbar->widthPopup);
        }
        break;
      case 5: case 6: case 7: case 8:
        if(toolbar->mode == PenToolbar::SELECTION_MODE) {
          // the stroke at a preset's width, ringed, then the ringed preset tapped: its editor opens
          if(ringedPreset() < 0)
            toolbar->selectWidth(rnd(3));
          int idx = ringedPreset();
          if(idx < 0)
            break;
          toolbar->selectWidth(idx);
          SpinBox* spin = toolbar->spinWidth;
          if(op == 5)
            spin->updateValue(spin->onStep(rnd(2) ? 1 : -1));
          else if(op == 6)
            spin->updateValueFromText(fstring("%.2f", 0.5 + rnd(300)/100.0).c_str());
          else if(op == 7) {
            spin->onScrubBegin();
            for(int nn = 1 + rnd(3); nn > 0; --nn)
              spin->updateValue(spin->onStep(-1));
            spin->updateValue(spin->onStep(1));
            spin->onScrubEnd();
          }
          else {
            TextBox* text = static_cast<TextBox*>(spin->containerNode()->selectFirst(".spinbox_text")->ext());
            spin->updateValueFromText(text->text().c_str());
          }
          closeAutoClosePopup(toolbar->widthPopup);
        }
        break;
      case 9:
      case 10:
        if(selItem && area->hasSelection()) {
          app->updatePenToolbar(true);  // the selection popup opening
          if(op == 9)
            toolbar->setSingleWidth(selItem, toolbar->presetWidth(rnd(3)));
          else
            selItem->spin->updateValue(selItem->spin->onStep(rnd(2) ? 1 : -1));
          app->updatePenToolbar();  // ...and closing
        }
        break;
      case 11:
        if(adoc->history->undoSteps() > stepsWithPatch) {  // the patch and its ruling stay
          adoc->doCommand(ID_UNDO);
          app->updatePenToolbar();
        }
        break;
      case 12:
        area->clearSelection();
        app->setMode(MODE_STROKE);
        app->updatePenToolbar();
        break;
      case 13:
        app->setMode(MODE_STROKE);
        app->updatePenToolbar();
        break;
      case 14:
        apage->props.yRuling = rulings[rnd(5)];
        app->updatePenToolbar();
        break;
      case 15: {
        std::string modes = appMode->saveModes();
        appMode->loadModes(modes.c_str());
        app->currPen = appMode->currDrawPen();
        std::string text = toolbar->savedWidths.serialize();
        toolbar->savedWidths.parse(text.c_str());
        toolbar->shownValid = false;
        app->updatePenToolbar();
        break;
      }
      case 16:
        if(penMode()) {
          int idx = ringedPreset();
          if(idx < 0)
            break;
          toolbar->selectWidth(idx);  // opens the pen's preset editor
          toolbar->spinWidth->updateValue(toolbar->spinWidth->onStep(rnd(2) ? 1 : -1));
          expPen = toolbar->spinWidth->value();
          expPresets[idx] = expPen;
          closeAutoClosePopup(toolbar->widthPopup);
        }
        break;
      }
      const ScribblePen& drawPen = appMode->penForDrawTool(ScribbleMode::DRAWTOOL_PEN);
      if(drawPen.width != expPen || !drawPen.hasFlag(ScribblePen::WIDTH_RELATIVE)
          || toolbar->savedWidths.widths != expPresets || !toolbar->savedWidths.isRelative()) {
        printf("pen persist: relative pen, step %d, %s: width %.17g (expected %.17g), presets", step,
            selOpNames[op], drawPen.width, expPen);
        for(Dim w : toolbar->savedWidths.widths)
          printf(" %.17g", w);
        printf(" (expected");
        for(Dim w : expPresets)
          printf(" %.17g", w);
        printf(")\n");
        selFailed = true;
      }
    }
    check(!selFailed, "a relative pen and its presets stay exactly as set through selections, their width "
        "edits, undo and Switch Back");
    area->clearSelection();
    app->setMode(MODE_STROKE);
    while(adoc->history->undoSteps() > stepsStart && adoc->history->canUndo())
      adoc->doCommand(ID_UNDO);
  }

  // put everything back
  if(page)
    page->props.yRuling = rulingBefore;
  adoc->cfg->setThemeRecipe(recipeBefore);
  adoc->invalidatePalette();
  adoc->loadConfig(false);
  appMode->loadModes(modesBefore.c_str());
  for(int ii = 0; ii < 4; ++ii)
    *lists[ii] = listsBefore[ii];
  toolbar->swatches = swatchesBefore;
  std::copy(std::begin(refsBefore), std::end(refsBefore), app->penColorRefs);
  app->penRecipeValid = false;
  app->currPen = appMode->currDrawPen();
  app->setMode(MODE_STROKE);
  toolbar->shownValid = false;
  toolbar->refreshPalette();
  app->updatePenToolbar();
  return nbad;
}

// The start-up drift (docs/agent/pen-storage.md, root cause 5, "start-up").  ScribbleApp::init() refreshed the UI for its
//  untitled document while currPen was still the member's placeholder {black, 1} - absolute - so the
//  toolbar was shown a pen in the other unit from the active tool's relative presets, and prepareWidths()
//  converted the list to units at the untitled page's line height.  The next refresh, from opening the
//  last document, showed the real relative pen and converted the list back at *that* document's line
//  height: every start that reopened a document ruled differently from new pages scaled the presets by
//  the ratio of the two (40 vs 39.54 is +1.2%), and the next preset tap gave the pen the scaled width.
//  The rule checked here: showing the toolbar a pen in the other unit never rewrites a preset list.
int ScribbleTest::penStartupTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pen startup: %s\n", what); }
  };
  ScribbleApp* app = scribbleDoc->app;
  PenToolbar* toolbar = app ? app->penToolbar : NULL;
  Page* page = toolbar ? toolbar->currentPage() : NULL;
  if(!toolbar || !page) {
    check(false, "no pen toolbar or page");
    return nbad;
  }
  ScribbleMode* appMode = app->scribbleMode;
  std::string modesBefore = appMode->saveModes();
  WidthPresets widthsBefore = toolbar->savedWidths, markerBefore = toolbar->savedMarkerWidths;
  Dim rulingBefore = page->props.yRuling;

  struct Case { int tool; WidthPresets* list; const char* presets; ScribblePen pen; const char* name; };
  Case cases[] = {
    {ScribbleMode::DRAWTOOL_PEN, &toolbar->savedWidths, "rel:0.03,0.05,0.07",
        ScribblePen(Color::BLACK, 0.05, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_RELATIVE), "pen"},
    {ScribbleMode::DRAWTOOL_HIGHLIGHT, &toolbar->savedMarkerWidths, "rel:0.5,0.75,1",
        ScribblePen(Color(255, 64, 224, 165), 0.75, ScribblePen::TIP_CHISEL | ScribblePen::DRAW_UNDER
            | ScribblePen::WIDTH_RELATIVE), "marker"}
  };
  for(const Case& c : cases) {
    page->props.yRuling = 40;
    app->setDrawTool(c.tool);
    app->setPen(c.pen);
    c.list->parse(c.presets);
    toolbar->shownValid = false;
    app->updatePenToolbar();
    const std::vector<Dim> expected = c.list->widths;
    // start-up, three times over: the untitled document (new pages ruled 45) shown the placeholder pen,
    //  then the last document (ruled 39.54, as an imported notebook can be) shown the tool's own pen
    for(int start = 0; start < 3; ++start) {
      page->props.yRuling = 45;
      app->currPen = ScribblePen(Color::BLACK, 1);
      toolbar->shownValid = false;
      app->updatePenToolbar();
      page->props.yRuling = 39.54;
      app->currPen = appMode->currDrawPen();
      app->updatePenToolbar();
    }
    bool same = c.list->widths == expected && c.list->isRelative();
    if(!same)
      printf("pen startup: %s presets %.17g %.17g %.17g, set %.17g %.17g %.17g\n", c.name,
          c.list->widths.size() > 0 ? c.list->widths[0] : -1, c.list->widths.size() > 1 ? c.list->widths[1] : -1,
          c.list->widths.size() > 2 ? c.list->widths[2] : -1, expected[0], expected[1], expected[2]);
    check(same, c.name == std::string("pen") ? "a pen in the other unit shown at start-up leaves the pen's "
        "relative presets exactly as set" : "a pen in the other unit shown at start-up leaves the marker's "
        "relative presets exactly as set");
    // ...and a tap on the first preset gives the pen the width it was set to, not a scaled one
    toolbar->selectWidth(0);
    closeAutoClosePopup(toolbar->widthPopup);
    check(app->getPen()->width == expected[0], "a preset tapped after start-up gives the width it was set to");
  }

  page->props.yRuling = rulingBefore;
  appMode->loadModes(modesBefore.c_str());
  toolbar->savedWidths = widthsBefore;
  toolbar->savedMarkerWidths = markerBefore;
  app->currPen = appMode->currDrawPen();
  app->setMode(MODE_STROKE);
  toolbar->shownValid = false;
  app->updatePenToolbar();
  return nbad;
}

// Edit image (docs/agent/screenshot.md): the cropped pixels, the kept original and its shape surviving a save
//  and a load as attributes, and applying an edit as one undo step that brings the image back as it was
int ScribbleTest::imageCropTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: image crop: %s\n", what); }
  };
  Image original(40, 30, Image::PNG);
  original.fill(0xFF808080);  // opaque gray
  CropShape shape;
  shape.kind = CropShape::POLYGON;
  shape.radius = 3;
  shape.points = {Point(5, 2), Point(35, 4), Point(20, 28)};
  Rect px;
  Image edited = cropToShape(original, shape, &px);
  check(px.left >= 5 && px.top >= 2 && px.right <= 35 && px.bottom <= 28 && edited.width == int(px.width())
      && edited.height == int(px.height()), "the result is cut to the shape's pixel bounds");
  const unsigned char* pix = edited.constBytes();
  auto alphaAt = [&](int x, int y){ return int(pix[(size_t(y - int(px.top))*edited.width + (x - int(px.left)))*4 + 3]); };
  check(pix && alphaAt(int(px.right) - 1, int(px.bottom) - 1) == 0, "outside the polygon is transparent");
  check(pix && alphaAt(20, 12) == 255, "inside the polygon is kept");
  check(edited.encoding == Image::PNG, "a shaped crop is a PNG, for its transparency");

  // the kept original through the file format
  SvgImage* node = new SvgImage(edited.copy(), Rect::ltwh(100, 100, px.width(), px.height()));
  setImageOriginal(node, original, shape);
  MemStream strm;
  SvgWriter::save(node, strm);
  std::string xml = std::string("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\">")
      + std::string(strm.data(), strm.size()) + "</svg>";
  std::unique_ptr<SvgDocument> parsed(SvgParser().parseString(xml.c_str()));
  SvgNode* loaded = parsed ? parsed->selectFirst("image") : NULL;
  Image loadedOrig(0, 0);
  CropShape loadedShape;
  bool kept = loaded && getImageOriginal(static_cast<SvgImage*>(loaded), &loadedOrig, &loadedShape);
  check(kept, "the original and its shape survive a save and a load");
  check(kept && loadedOrig.width == 40 && loadedOrig.height == 30 && loadedShape.kind == CropShape::POLYGON
      && loadedShape.points.size() == 3 && loadedShape.radius == 3, "...unchanged");
  setImageOriginal(node, original, CropShape{CropShape::RECT, Rect::wh(40, 30)});
  check(!node->getStringAttr(IMAGE_ORIG_ATTR) && !node->getStringAttr(IMAGE_CROP_ATTR),
      "an edit back to the whole original drops both attributes");
  delete node;

  // applying an edit replaces the image as one undo step
  scribbleDoc->newDocument();
  Page* page = scribbleArea->currPage;
  Element* image = new Element(new SvgImage(original.copy(), Rect::ltwh(50, 50, 40, 30)));
  page->addStroke(image);
  scribbleArea->selectTapped(image);
  check(scribbleArea->selectedImage() == image, "a single selected image is offered for editing");
  Element* replaced = scribbleArea->applyImageEdit(original, shape, Rect::wh(40, 30));
  SvgImage* replacedNode = replaced ? static_cast<SvgImage*>(replaced->node) : NULL;
  check(replacedNode && replacedNode->m_image.width == int(px.width()), "the edit replaces the image's pixels");
  check(replacedNode && std::abs(replacedNode->m_bounds.left - (50 + px.left)) < 1E-3
      && std::abs(replacedNode->m_bounds.top - (50 + px.top)) < 1E-3, "the kept pixels stay where they were on the page");
  check(replacedNode && replacedNode->getStringAttr(IMAGE_CROP_ATTR), "the edited image keeps its original");
  scribbleArea->clearSelection();
  scribbleDoc->doCommand(ID_UNDO);
  int nImages = 0;
  SvgImage* restored = NULL;
  for(SvgNode* child : page->contentNode->children()) {
    if(child->type() == SvgNode::IMAGE) {
      restored = static_cast<SvgImage*>(child);
      ++nImages;
    }
  }
  check(nImages == 1 && restored && restored->m_image.width == 40 && !restored->getStringAttr(IMAGE_CROP_ATTR),
      "one undo brings the image back as it was");
  return nbad;
}

// Links to pages (docs/agent/links.md): a page link names the page's anchor, which follows the page,
//  is assigned in the link's own undo step, survives save/reload and goes on the sync wire
int ScribbleTest::linkTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: link: %s\n", what); }
  };
  Document* doc = scribbleDoc->document;
  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  scribbleDoc->newPage();  // 3 pages: 0, 1, 2
  doc = scribbleDoc->document;
  check(doc->numPages() == 3, "three pages to work with");

  check(doc->findPageTarget("#page=2") == 1, "#page=N is 1-based");
  check(doc->findPageTarget("#page=99") < 0 && doc->findPageTarget("#page=0") < 0,
      "an out-of-range page number names no page");
  check(doc->findPageTarget("#b-0123456789") < 0, "a bookmark id is not a page target");

  scribbleArea->gotoPage(0);
  s2(100, 100);
  doCommand(ID_SELALL);
  scribbleArea->createPageLink(doc->pages[2]);
  std::string anchor = doc->pages[2]->anchorId;
  check(anchor.compare(0, 3, "pg-") == 0, "linking to a page gives it an anchor");
  const char* href = scribbleArea->getHyperRef();
  check(href && std::string(href) == "#" + anchor, "the link names the page's anchor");
  check(doc->findPageTarget(("#" + anchor).c_str()) == 2, "the anchor resolves to its page");

  // one undo step takes both the link and the anchor; redo brings back the same anchor
  undo();
  check(doc->pages[2]->anchorId.empty(), "undoing the link removes the anchor it assigned");
  check(doc->findPageTarget(("#" + anchor).c_str()) < 0, "an undone anchor resolves to nothing");
  scribbleDoc->doCommand(ID_REDO);
  check(doc->pages[2]->anchorId == anchor, "redo restores the same anchor");

  // a second link to the same page reuses its anchor
  scribbleArea->gotoPage(0);
  doCommand(ID_SELALL);
  scribbleArea->createPageLink(doc->pages[2]);
  href = scribbleArea->getHyperRef();
  check(doc->pages[2]->anchorId == anchor && href && std::string(href) == "#" + anchor,
      "a second link to a page reuses its anchor");

  // *** the requirement: the link follows its page when pages move ***
  scribbleDoc->newPage(0);
  check(doc->findPageTarget(("#" + anchor).c_str()) == 3, "the anchor follows its page when one is inserted above");
  check(scribbleArea->viewHref(("#" + anchor).c_str()) && scribbleArea->getCurrPageNum() == 3,
      "following the link goes to the page it was made for");

  // save and reload: the anchor rides the page SVG
  std::string file = outPath + "/link_roundtrip_out.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving the document should succeed");
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading should succeed");
  removeFile(file.c_str());
  doc = scribbleDoc->document;
  check(doc->findPageTarget(("#" + anchor).c_str()) == 3, "the anchor survives save/reload");

  // sync wire format
  {
    MemStream strm;
    PageAnchorItem item(doc->pages[3]);
    item.serialize(strm);
    std::string wire(strm.data(), strm.size());
    pugi::xml_document wiredoc;
    check(wiredoc.load_buffer(wire.data(), wire.size()), "the serialized anchor item is well-formed XML");
    pugi::xml_node n = wiredoc.child("pageanchor");
    check(n.attribute("pagenum").as_int(-1) == 3, "the wire format carries the page number");
    check(anchor == n.attribute("id").as_string(), "the wire format carries the anchor");
  }
  // the anchor item must not pass for a PageChangedItem (ScribbleSync::removeItems() casts by isA())
  {
    PageAnchorItem item(doc->pages[3]);
    check(!item.isA(UndoHistoryItem::PAGE_CHANGED_ITEM) && !item.isA(UndoHistoryItem::PAGE_OUTLINE_ITEM),
        "the anchor item's type is distinct under isA()");
  }

  // pasting a copy of the anchored page: the copy must not take the anchor over
  scribbleDoc->clearSelection();
  scribbleArea->gotoPage(3);
  scribbleDoc->selectPages(3);
  doCommand(ID_COPYSEL);
  scribbleDoc->clearSelection();
  scribbleArea->gotoPage(0);
  doCommand(ID_PASTE);
  int anchored = 0;
  for(Page* page : doc->pages)
    anchored += page->anchorId == anchor ? 1 : 0;
  check(anchored == 1, "a pasted copy of a page does not duplicate its anchor");

  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::outlineTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: outline: %s\n", what); }
  };
  // find the entry for a given title, or NULL
  auto entryFor = [&](std::vector<OutlineEntry>& es, const char* title) -> OutlineEntry* {
    for(OutlineEntry& e : es) { if(e.title == title) return &e; }
    return NULL;
  };

  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  scribbleDoc->newPage();  // 3 pages: 0, 1, 2
  check(scribbleDoc->document->numPages() == 3, "three pages to work with");

  check(scribbleDoc->outline().empty(), "a fresh document has an empty outline");

  check(scribbleDoc->setPageOutline(0, "Intro", 0), "setting an entry succeeds");
  check(scribbleDoc->setPageOutline(2, "Results", 1), "setting a second entry succeeds");
  // a no-op must not push an empty undo step
  check(!scribbleDoc->setPageOutline(0, "Intro", 0), "setting the same entry again is a no-op");
  check(!scribbleDoc->setPageOutline(99, "Nowhere", 0), "an out-of-range page is refused");

  std::vector<OutlineEntry> es = scribbleDoc->outline();
  check(es.size() == 2, "two entries");
  check(es.size() == 2 && es[0].title == "Intro" && es[1].title == "Results",
      "entries come back in page order");
  check(entryFor(es, "Intro") && entryFor(es, "Intro")->pagenum == 0, "Intro is on page 0");
  check(entryFor(es, "Results") && entryFor(es, "Results")->pagenum == 2, "Results is on page 2");
  // page 2 asked for level 1 and follows a level 0, so it is a legal child and must stay at 1
  check(entryFor(es, "Results") && entryFor(es, "Results")->level == 1, "a legal nesting level is kept");

  // *** the requirement: insert a page above and the entries must still name the right pages ***
  scribbleDoc->newPage(0);  // insert a new page at the very front
  check(scribbleDoc->document->numPages() == 4, "the page was inserted");
  es = scribbleDoc->outline();
  check(es.size() == 2, "inserting a page adds no entries and loses none");
  check(entryFor(es, "Intro") && entryFor(es, "Intro")->pagenum == 1,
      "an entry follows its page when a page is inserted above it");
  check(entryFor(es, "Results") && entryFor(es, "Results")->pagenum == 3,
      "a later entry follows its page too");
  // and the title must be on the page it points at, not merely at a shifted index
  check(scribbleDoc->document->pages[1]->outlineTitle == "Intro",
      "the entry is stored on the page it names");
  check(!scribbleDoc->document->pages[0]->hasOutlineEntry(),
      "the newly inserted page has no entry of its own");

  // deleting a page above must shift them back
  scribbleDoc->deletePage(0);
  es = scribbleDoc->outline();
  check(entryFor(es, "Intro") && entryFor(es, "Intro")->pagenum == 0,
      "an entry follows its page when a page above it is deleted");

  // Level normalization: an entry may not sit more than one level below the one before it.  Here the
  //  first entry is level 0, so a level-3 request must come back as 1 - otherwise deleting the page
  //  that held a parent leaves children hanging under nothing.
  check(scribbleDoc->setPageOutline(1, "Orphan", 3), "setting a deep entry succeeds");
  es = scribbleDoc->outline();
  check(entryFor(es, "Orphan") && entryFor(es, "Orphan")->level == 1,
      "a level more than one deeper than the previous entry is normalized");
  // but the page keeps what was asked for, so restoring the parent restores the intent
  check(scribbleDoc->document->pages[1]->outlineLevel == 3,
      "the stored level is the user's request, not the normalized one");
  check(scribbleDoc->setPageOutline(1, NULL, 0), "clearing an entry succeeds");
  check(scribbleDoc->outline().size() == 2, "a cleared entry leaves the outline");

  // one undo step per change: undo the clear and the entry comes back
  scribbleDoc->doCommand(ID_UNDO);
  es = scribbleDoc->outline();
  check(entryFor(es, "Orphan") != NULL, "undo restores a cleared entry");
  check(entryFor(es, "Orphan") && scribbleDoc->document->pages[1]->outlineLevel == 3,
      "undo restores the entry's level too");
  scribbleDoc->doCommand(ID_REDO);
  check(scribbleDoc->outline().size() == 2, "redo clears it again");

  // save and reload: the entry rides the page SVG
  std::string file = outPath + "/outline_roundtrip_out.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving the document should succeed");
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading should succeed");
  removeFile(file.c_str());

  es = scribbleDoc->outline();
  check(es.size() == 2, "both entries survive save/reload");
  check(entryFor(es, "Intro") && entryFor(es, "Intro")->pagenum == 0, "Intro reloads on page 0");
  check(entryFor(es, "Results") && entryFor(es, "Results")->pagenum == 2, "Results reloads on page 2");
  check(entryFor(es, "Results") && entryFor(es, "Results")->level == 1,
      "the nesting level survives save/reload");

  // a title containing XML metacharacters must survive both the file and the sync wire format
  const char* nasty = "R&D <draft> \"one\" 'two'";
  check(scribbleDoc->setPageOutline(1, nasty, 1), "setting a title with markup characters succeeds");
  file = outPath + "/outline_escape_out.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving with a markup title should succeed");
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading should succeed");
  removeFile(file.c_str());
  check(scribbleDoc->document->pages[1]->outlineTitle == nasty,
      "a title containing & < > and quotes round-trips unmangled");

  // The check above only exercises the *file* format (SvgWriter escapes for us).  The sync wire
  //  format is hand-written, and a title is the first arbitrary user string to go on it, so serialize
  //  the undo item and parse it back the way ScribbleSync would - an unescaped & or ' produces a
  //  malformed item and desyncs the stream, which nothing else here would notice.
  {
    MemStream strm;
    PageOutlineItem item(scribbleDoc->document->pages[1]);
    item.serialize(strm);
    std::string wire(strm.data(), strm.size());
    pugi::xml_document wiredoc;
    bool parsed = wiredoc.load_buffer(wire.data(), wire.size());
    check(parsed, "the serialized outline item is well-formed XML");
    pugi::xml_node n = wiredoc.child("outlinechanged");
    check(!n.empty(), "the item serializes as <outlinechanged>");
    check(n.attribute("pagenum").as_int(-1) == 1, "the wire format carries the page number");
    check(n.attribute("level").as_int(-1) == 1, "the wire format carries the level");
    check(strcmp(n.attribute("title").as_string(), nasty) == 0,
        "a title with markup characters survives the sync wire format");
  }

  scribbleDoc->newDocument();
  return nbad;
}

// Dragging an outline entry onto another (Sidebar -> ScribbleDoc::nestOutlineEntry).  Nesting is
//  positional, so this moves pages; the checks are that each entry ends up at the right page *and*
//  level, that its whole section (untitled pages included) travels with it, and that it is one undo step.
int ScribbleTest::outlineNestTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: outline nest: %s\n", what); }
  };
  // the outline as "title@page:level ..." - one string to compare, and printed on failure
  auto shape = [&](){
    std::string result;
    for(const OutlineEntry& entry : scribbleDoc->outline())
      result += fstring("%s@%d:%d ", entry.title.c_str(), entry.pagenum, entry.level);
    return result;
  };
  auto expect = [&](const char* want, const char* what){
    std::string got = shape();
    check(got == want, what);
    if(got != want)
      printf("  expected '%s'\n  got      '%s'\n", want, got.c_str());
  };

  scribbleDoc->newDocument();
  for(int ii = 0; ii < 5; ++ii)
    scribbleDoc->newPage();  // 6 pages
  // an untitled page inside a section: pages 2 and 4 carry no entry and must move with theirs.  Their
  //  width marks them, since a title cannot
  PageProperties marked = scribbleDoc->document->pages[2]->getProperties();
  scribbleDoc->startAction(2 | UndoHistory::MULTIPAGE);  // setProperties records an undo item
  marked.width += 100;
  scribbleDoc->document->pages[2]->setProperties(&marked);
  marked.width += 100;
  scribbleDoc->document->pages[4]->setProperties(&marked);
  scribbleDoc->endAction();
  Dim width2 = scribbleDoc->document->pages[2]->width(), width4 = scribbleDoc->document->pages[4]->width();
  scribbleDoc->setPageOutline(0, "A", 0);
  scribbleDoc->setPageOutline(1, "A1", 1);
  scribbleDoc->setPageOutline(3, "B", 0);
  scribbleDoc->setPageOutline(5, "C", 0);
  const char* start = "A@0:0 A1@1:1 B@3:0 C@5:0 ";
  expect(start, "the starting outline");

  // a later entry under an earlier one: C goes to the end of A1's section, i.e. before B
  check(scribbleDoc->nestOutlineEntry(5, 1), "nesting C under A1 succeeds");
  expect("A@0:0 A1@1:1 C@3:2 B@4:0 ", "C lands at the end of A1's section, one level below it");
  check(scribbleDoc->document->numPages() == 6, "a move neither adds nor loses pages");
  check(scribbleDoc->document->pages[2]->width() == width2, "A1's untitled page stays in A1's section");
  check(scribbleDoc->document->pages[5]->width() == width4, "B's untitled page stays with B");

  scribbleDoc->doCommand(ID_UNDO);
  expect(start, "one undo puts the pages and the levels back");
  check(scribbleDoc->document->pages[4]->width() == width4, "undo puts the untitled page back too");
  scribbleDoc->doCommand(ID_REDO);
  expect("A@0:0 A1@1:1 C@3:2 B@4:0 ", "redo moves it again");
  scribbleDoc->doCommand(ID_UNDO);

  // an earlier entry, with its subtree, under a later one: A's section is pages 0-2
  check(scribbleDoc->nestOutlineEntry(0, 3), "nesting A under B succeeds");
  expect("B@0:0 A@2:1 A1@3:2 C@5:0 ", "A and its child move under B and both go one level deeper");
  check(scribbleDoc->document->pages[1]->width() == width4, "B's own untitled page stays first in its section");
  check(scribbleDoc->document->pages[4]->width() == width2, "A's untitled page travels with A");

  check(!scribbleDoc->nestOutlineEntry(2, 3), "an entry cannot go under its own child");
  check(!scribbleDoc->nestOutlineEntry(2, 2), "an entry cannot go under itself");
  check(!scribbleDoc->nestOutlineEntry(0, -1), "a top-level entry cannot be moved to the top level");
  expect("B@0:0 A@2:1 A1@3:2 C@5:0 ", "a refused move changes nothing");

  // to the top level: after the top-level section it was in, so it does not adopt what follows it
  check(scribbleDoc->nestOutlineEntry(2, -1), "moving A to the top level succeeds");
  expect("B@0:0 A@2:0 A1@3:1 C@5:0 ", "A, already last in B's section, only changes level");
  scribbleDoc->doCommand(ID_UNDO);
  scribbleDoc->setPageOutline(1, "B1", 1);  // now A is not last in B's section
  expect("B@0:0 B1@1:1 A@2:1 A1@3:2 C@5:0 ", "B1 inserted ahead of A, as its sibling");
  check(scribbleDoc->nestOutlineEntry(1, -1), "moving B1 to the top level succeeds");
  expect("B@0:0 A@1:1 A1@2:2 B1@4:0 C@5:0 ", "B1 moves past the rest of B's section, keeping A under B");

  // out of its parent (dragging it onto that parent): one level up, straight after the parent's section
  check(scribbleDoc->nestOutlineEntry(5, 1), "nesting C under A succeeds");
  expect("B@0:0 A@1:1 A1@2:2 C@4:2 B1@5:0 ", "C is now A's last child, after A1's section");
  check(scribbleDoc->nestOutlineEntry(2, ScribbleDoc::OUTLINE_OUTDENT), "moving A1 out of A succeeds");
  expect("B@0:0 A@1:1 C@2:2 A1@3:1 B1@5:0 ", "A1 lands after A's section, as A's sibling, leaving C under A");
  check(scribbleDoc->document->pages[4]->width() == width2, "A1's untitled page moves out with it");
  check(!scribbleDoc->nestOutlineEntry(0, ScribbleDoc::OUTLINE_OUTDENT), "a top-level entry has no parent to leave");
  scribbleDoc->doCommand(ID_UNDO);
  expect("B@0:0 A@1:1 A1@2:2 C@4:2 B1@5:0 ", "moving out is one undo step");

  scribbleDoc->newDocument();
  return nbad;
}

// The sidebar's Pages view (docs/agent/page-management.md): ScribbleDoc::movePages puts the moved pages
//  straight *after* the page they were dropped on, or at the front for after = -1, in their original
//  relative order whatever order they were picked in; deletePageList removes a set of pages.  Each is one
//  undo step.  Pages are told apart by their widths, since a page has no name of its own.
// Duplicate Page (docs/agent/page-management.md): a full copy right after the original, one undo step, fresh
//  identity (Page::uid, link anchor).  A PDF-style image background is what the feature exists for.
int ScribbleTest::duplicatePageTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: duplicate page: %s\n", what); }
  };
  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  scribbleDoc->newPage();  // 3 pages
  Document* doc = scribbleDoc->document;
  Page* original = doc->pages[1];
  // page 1: an image background as pdfimport.cpp makes one, an outline entry, a stroke, an anchor
  Image pixels(8, 8, Image::PNG);
  memset(pixels.data, 0x80, size_t(pixels.width)*pixels.height*4);
  SvgImage* background = new SvgImage(std::move(pixels), Rect::ltwh(0, 0, original->width(), original->height()));
  background->addClass("write-pdf-background");
  original->ruleNode->addChild(background);
  original->ruleNode->removeClass("write-std-ruling");
  original->isCustomRuling = true;
  scribbleDoc->setPageOutline(1, "Section", 1);
  scribbleArea->gotoPage(1);
  s2(100, 100);
  original->setAnchorId("pg-original");
  int strokes = original->strokeCount();
  check(strokes == 1 && original->hasImageBackground(), "page 1 set up with a stroke and an image background");

  check(!scribbleDoc->duplicatePages({}) && !scribbleDoc->duplicatePages({7, -1}), "nothing valid listed is refused");
  check(doc->numPages() == 3, "a refused duplicate adds nothing");
  int dest = -1;
  check(scribbleDoc->duplicatePages({1}, &dest), "duplicating page 1 succeeds");
  check(doc->numPages() == 4 && dest == 2, "the copy is page 2, right after the original");
  Page* copy = doc->pages[2];
  check(doc->pages[1] == original, "the original stays where it was");
  check(copy != original && copy->uid != original->uid, "the copy has a fresh uid");
  check(copy->strokeCount() == strokes, "the copy has the ink");
  check(copy->hasImageBackground(), "the copy has the image background");
  check(copy->ruleNode->hasClass("write-no-dup") == original->ruleNode->hasClass("write-no-dup")
      && copy->isCustomRuling, "the copy keeps the custom ruling");
  check(copy->width() == original->width() && copy->height() == original->height(), "the copy has the same size");
  check(copy->outlineTitle == "Section" && copy->outlineLevel == 1, "the copy has the outline entry");
  check(copy->anchorId.empty(), "the copy has no link anchor of its own yet");
  check(original->anchorId == "pg-original" && doc->findPageTarget("#pg-original") == 1,
      "the anchor still names the original");
  check(doc->pages[3] != copy && doc->pages[0] != copy, "the other pages are untouched");

  scribbleDoc->doCommand(ID_UNDO);
  check(doc->numPages() == 3 && doc->pages[1] == original, "one undo removes the copy");
  scribbleDoc->doCommand(ID_REDO);
  check(doc->numPages() == 4 && doc->pages[2]->strokeCount() == strokes, "redo brings it back");
  scribbleDoc->doCommand(ID_UNDO);

  // several pages: each copy follows its own original, in one undo step
  check(scribbleDoc->duplicatePages({2, 0}), "duplicating pages 0 and 2 succeeds");
  check(doc->numPages() == 5 && doc->pages[1]->uid != doc->pages[0]->uid
      && doc->pages[3] != original && doc->pages[2] == original, "each copy lands after its own original");
  scribbleDoc->doCommand(ID_UNDO);
  check(doc->numPages() == 3, "duplicating several pages is one undo step");

  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::pageMoveTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: page move: %s\n", what); }
  };
  const Dim baseWidth = 1000;
  // the document's pages as the original page numbers their widths encode, e.g. "0 2 3 1 4 5"
  auto order = [&](){
    std::string result;
    for(Page* page : scribbleDoc->document->pages)
      result += fstring("%s%d", result.empty() ? "" : " ", int(std::round(page->width() - baseWidth)));
    return result;
  };
  auto expect = [&](const char* want, const char* what){
    std::string got = order();
    check(got == want, what);
    if(got != want)
      printf("  expected '%s'\n  got      '%s'\n", want, got.c_str());
  };

  scribbleDoc->newDocument();
  for(int ii = 0; ii < 5; ++ii)
    scribbleDoc->newPage();  // 6 pages
  scribbleDoc->startAction(0 | UndoHistory::MULTIPAGE);
  for(int ii = 0; ii < 6; ++ii) {
    PageProperties props = scribbleDoc->document->pages[ii]->getProperties();
    props.width = baseWidth + ii;
    scribbleDoc->document->pages[ii]->setProperties(&props);
  }
  scribbleDoc->endAction();
  scribbleDoc->setPageOutline(1, "One", 0);
  const char* start = "0 1 2 3 4 5";
  expect(start, "the starting order");

  check(scribbleDoc->movePages({1}, 3), "moving page 1 after page 3 succeeds");
  expect("0 2 3 1 4 5", "a page dropped on another lands right after it");
  check(scribbleDoc->document->pages[3]->outlineTitle == "One", "the moved page keeps its outline entry");
  scribbleDoc->doCommand(ID_UNDO);
  expect(start, "one undo puts it back");
  scribbleDoc->doCommand(ID_REDO);
  expect("0 2 3 1 4 5", "redo moves it again");
  scribbleDoc->doCommand(ID_UNDO);

  check(scribbleDoc->movePages({4, 1}, 2), "moving pages 4 and 1 after page 2 succeeds");
  expect("0 2 1 4 3 5", "several pages land after the target in their document order, not the order picked");
  scribbleDoc->doCommand(ID_UNDO);
  expect(start, "moving several pages is one undo step");

  check(scribbleDoc->movePages({3, 5}, -1), "moving pages 3 and 5 to the front succeeds");
  expect("3 5 0 1 2 4", "after = -1 puts them before the first page");
  scribbleDoc->doCommand(ID_UNDO);
  check(scribbleDoc->movePages({0, 2}, 5), "moving pages 0 and 2 after the last page succeeds");
  expect("1 3 4 5 0 2", "after the last page means at the end");
  scribbleDoc->doCommand(ID_UNDO);
  check(scribbleDoc->movePages({0}, 1), "moving page 0 after page 1 succeeds");
  expect("1 0 2 3 4 5", "a page moved forward by one swaps with its neighbour");
  scribbleDoc->doCommand(ID_UNDO);
  expect(start, "back to the start");

  check(!scribbleDoc->movePages({2}, 2), "a page cannot be dropped on itself");
  check(!scribbleDoc->movePages({2, 3}, 3), "pages cannot be dropped on one of themselves");
  check(!scribbleDoc->movePages({2}, 1), "a page already after its target is not moved");
  check(!scribbleDoc->movePages({0, 1}, -1), "pages already at the front are not moved");
  check(!scribbleDoc->movePages({6}, 0), "a page out of range is refused");
  check(!scribbleDoc->movePages({}, 0), "an empty move is refused");
  expect(start, "a refused move changes nothing");
  check(scribbleDoc->document->numPages() == 6, "moves neither add nor lose pages");

  scribbleDoc->deletePageList({3, 1});
  expect("0 2 4 5", "the listed pages are deleted");
  scribbleDoc->doCommand(ID_UNDO);
  expect(start, "deleting a page list is one undo step");
  scribbleDoc->deletePageList({0, 1, 2, 3, 4, 5});
  check(scribbleDoc->document->numPages() == 1, "deleting every page leaves one blank page");
  scribbleDoc->doCommand(ID_UNDO);
  expect(start, "deleting every page is one undo step too");

  scribbleDoc->newDocument();
  return nbad;
}

// Phase 5: restyling must move the theme's own ink and nothing else, and must undo in one step.
// Layers (LAYERS_INVESTIGATION.md).  runLayerTests() in layertest.cpp covers the table's own logic;
//  everything here needs a document: the lock actually blocking the editing paths, the undo item, the
//  round trip through the document config, and the wire format.
int ScribbleTest::selectTouchingTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: select touching: %s\n", what); }
  };
  auto nSelected = [&]() { return scribbleArea->currSelection ? scribbleArea->currSelection->count() : 0; };
  auto rectSelect = [&](Dim x0, Dim y0, Dim x1, Dim y1) {
    scribbleDoc->clearSelection();
    scribbleMode->setMode(MODE_SELECTRECT);
    ie(x0, y0, 0, pen, press);  ie(x1, y1, 0, pen);  ie(0, 0, 0, pen, release);
    return nSelected();
  };
  auto lassoSelect = [&](Dim x0, Dim y0, Dim x1, Dim y1) {
    scribbleDoc->clearSelection();
    scribbleMode->setMode(MODE_SELECTLASSO);
    ie(x0, y0, 0, pen, press);  ie(x1, y0, 0, pen);  ie(x1, y1, 0, pen);  ie(x0, y1, 0, pen);
    ie(x0, y0 + 1, 0, pen);  ie(0, 0, 0, pen, release);
    return nSelected();
  };

  const bool wasTouching = scribbleMode->selectTouching;
  scribbleDoc->newDocument();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  // two straight strokes, so their outlines have no points in the middle
  scribbleMode->setMode(MODE_STROKE);
  ie(120, 160, 0, pen, press);  ie(300, 160, 0, pen);  ie(0, 0, 0, pen, release);
  ie(120, 260, 0, pen, press);  ie(300, 260, 0, pen);  ie(0, 0, 0, pen, release);
  check(scribbleArea->currPage->strokeCount() == 2, "two strokes drawn");

  scribbleMode->selectTouching = false;
  check(rectSelect(100, 140, 200, 180) == 0, "off: a rect over half a stroke selects nothing");
  check(rectSelect(100, 140, 320, 180) == 1, "off: a rect around a stroke selects it");
  check(lassoSelect(100, 140, 200, 180) == 0, "off: a lasso over half a stroke selects nothing");

  scribbleMode->selectTouching = true;
  check(rectSelect(100, 140, 200, 180) == 1, "on: a rect over half a stroke selects it");
  check(rectSelect(180, 140, 220, 280) == 2, "on: a rect crossing both strokes between their points selects both");
  check(rectSelect(100, 190, 320, 230) == 0, "on: a rect between the strokes selects nothing");
  check(lassoSelect(100, 140, 200, 180) == 1, "on: a lasso over half a stroke selects it");
  check(lassoSelect(180, 140, 220, 280) == 2, "on: a lasso crossing both strokes between their points selects both");
  check(lassoSelect(100, 190, 320, 230) == 0, "on: a lasso between the strokes selects nothing");

  scribbleDoc->clearSelection();
  scribbleMode->selectTouching = wasTouching;
  return nbad;
}

// two fingers tapped without moving undo exactly one step; two fingers that move only pan
int ScribbleTest::twoFingerTapTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: two finger tap: %s\n", what); }
  };
  ScribbleInput* input = scribbleArea->scribbleInput.get();
  const inputmode_t wasSingle = input->singleTouchMode, wasMulti = input->multiTouchMode;
  input->multiTouchMode = INPUTMODE_PAN;
  for(inputmode_t singleMode : {INPUTMODE_DRAW, INPUTMODE_PAN}) {
    input->singleTouchMode = singleMode;
    const char* modeName = singleMode == INPUTMODE_DRAW ? "touch draws" : "touch pans";
    scribbleDoc->newDocument();
    scribbleMode->setMode(MODE_STROKE);
    ie(120, 160, 0, pen, press);  ie(300, 160, 0, pen);  ie(0, 0, 0, pen, release);
    ie(120, 260, 0, pen, press);  ie(300, 260, 0, pen);  ie(0, 0, 0, pen, release);
    // still tap: second finger lands, first lifts, then the second
    mtinput(INPUTEVENT_PRESS, 200, 200, INPUTEVENT_NONE, 0, 0);
    mtinput(INPUTEVENT_MOVE, 201, 200, INPUTEVENT_PRESS, 260, 200);
    mtinput(INPUTEVENT_RELEASE, 201, 201, INPUTEVENT_MOVE, 260, 201);
    mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_RELEASE, 260, 201);
    check(scribbleArea->currPage->strokeCount() == 1, modeName);
    // the same fingers dragged 60px pan instead
    mtinput(INPUTEVENT_PRESS, 200, 200, INPUTEVENT_NONE, 0, 0);
    mtinput(INPUTEVENT_MOVE, 200, 200, INPUTEVENT_PRESS, 260, 200);
    mtinput(INPUTEVENT_MOVE, 200, 230, INPUTEVENT_MOVE, 260, 230);
    mtinput(INPUTEVENT_MOVE, 200, 260, INPUTEVENT_MOVE, 260, 260);
    mtinput(INPUTEVENT_RELEASE, 200, 260, INPUTEVENT_MOVE, 260, 260);
    mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_RELEASE, 260, 260);
    check(scribbleArea->currPage->strokeCount() == 1, "a two finger drag does not undo");
    // a quick pinch: the fingers spread 60px about a centroid that stays put
    mtinput(INPUTEVENT_PRESS, 200, 200, INPUTEVENT_NONE, 0, 0);
    mtinput(INPUTEVENT_MOVE, 200, 200, INPUTEVENT_PRESS, 260, 200);
    mtinput(INPUTEVENT_MOVE, 185, 200, INPUTEVENT_MOVE, 275, 200);
    mtinput(INPUTEVENT_MOVE, 170, 200, INPUTEVENT_MOVE, 290, 200);
    mtinput(INPUTEVENT_RELEASE, 170, 200, INPUTEVENT_MOVE, 290, 200);
    mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_RELEASE, 290, 200);
    check(scribbleArea->currPage->strokeCount() == 1, "a quick pinch does not undo");
  }
  input->singleTouchMode = wasSingle;
  input->multiTouchMode = wasMulti;
  return nbad;
}

// A pen stroke the system cancels (iOS touchesCancelled, Android ACTION_CANCEL) reaches ScribbleInput only as
//  a MULTITOUCH event whose points are the fingers.  It used to be dropped, leaving the pen "drawing": every
//  finger was then refused until the pen touched down again.  With no finger down, the pen's press must also
//  stop holding SvgGui::pressedWidget, or the next finger press anywhere is sent to the canvas.
int ScribbleTest::penCancelTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: pen cancel: %s\n", what); }
  };
  ScribbleInput* input = scribbleArea->scribbleInput.get();
  SvgGui* gui = ScribbleApp::gui;
  Widget* wasPressed = gui->pressedWidget;
  scribbleDoc->newDocument();
  scribbleMode->setMode(MODE_STROKE);
  for(bool palmDown : {false, true}) {
    const char* what = palmDown ? "with a palm down" : "with no finger down";
    ie(120, 160, 0, pen, press);  ie(300, 160, 0, pen);
    std::vector<SDL_Finger> fingers;
    if(palmDown)
      fingers.push_back(SDL_Finger{77, 400, 400, 1});
    SDL_Event cancel = {};
    cancel.type = SVGGUI_FINGERCANCEL;
    cancel.tfinger.touchId = PenPointerPen;
    cancel.tfinger.fingerId = SDL_BUTTON_LMASK;
    SDL_Event multitouch = {};
    multitouch.type = SvgGui::MULTITOUCH;
    multitouch.user.data1 = &cancel;
    multitouch.user.data2 = &fingers;
    // as the pen's press left it (the test view has no widget of its own, so any widget stands in)
    gui->pressedWidget = gui->windows.front();
    input->sdlEvent(gui, &multitouch);
    check(input->scribbling == ScribbleInput::NOT_SCRIBBLING, what);
    check(input->isTouchAccepted(), "a finger is accepted after the cancel");
    if(!palmDown)
      check(gui->pressedWidget == NULL, "the cancelled pen no longer holds the press");
    // the next stroke is a stroke of its own, not the cancelled one carried on to where the pen lands
    int before = scribbleArea->currPage->strokeCount();
    ie(120, 400, 0, pen, press);  ie(200, 400, 0, pen);  ie(0, 0, 0, pen, release);
    bool added = scribbleArea->currPage->strokeCount() == before + 1;
    check(added, "the next pen stroke is drawn");
    if(added) {
      Element* last = NULL;
      for(Element* stroke : scribbleArea->currPage->children())
        last = stroke;
      // drawn level; carried on from (300, 160) it would be taller than wide
      check(last->bbox().height() < last->bbox().width()/2, "the next pen stroke does not continue the cancelled one");
    }
    input->cancelAction();  // leave a clean state even if the checks failed
  }
  gui->pressedWidget = wasPressed;
  return nbad;
}

// A periodic timer whose callback outlasts its period (the sidebar's page thumbnails: a 1 ms timer, 12 ms or
//  more of rendering per tick) must not hold back other timers.  SvgGui::processTimers() used to advance it
//  by one period per tick and fire it again while it was behind, so its clock fell further back on every
//  tick and a 1 ms timer set meanwhile - a sidebar action, a fling step - waited seconds for it to catch up.
int ScribbleTest::timerBacklogTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: timer backlog: %s\n", what); }
  };
  SvgGui* gui = ScribbleApp::gui;
  const int maxSlowTicks = 1000;
  int slowTicks = 0;
  bool slowDone = false, quickFired = false;
  Timer* slowTimer = gui->setTimer(1, NULL, [&]() {
    Timestamp start = mSecSinceEpoch();
    while(mSecSinceEpoch() - start < 5) {}  // five times its period, as a thumbnail render is
    ++slowTicks;
    slowDone = quickFired || slowTicks >= maxSlowTicks;
    return slowDone ? 0 : 1;
  });
  // let it run a few ticks, so a timer that keeps its missed ticks has fallen behind
  Timestamp start = mSecSinceEpoch();
  while(slowTicks < 4 && mSecSinceEpoch() - start < 3000)
    gui->processTimers();
  int ticksAtQuick = slowTicks, ticksBeforeQuick = -1;
  Timer* quickTimer = gui->setTimer(1, NULL, [&]() {
    quickFired = true;
    ticksBeforeQuick = slowTicks - ticksAtQuick;
    return 0;
  });
  start = mSecSinceEpoch();
  while(!quickFired && mSecSinceEpoch() - start < 5000)
    gui->processTimers();
  check(quickFired, "a 1 ms timer fired at all beside a slow periodic timer");
  check(ticksBeforeQuick >= 0 && ticksBeforeQuick <= 2, "a 1 ms timer waits for at most a tick or two of a slow one");
  // both capture locals by reference
  if(!quickFired)
    gui->removeTimer(quickTimer);
  if(!slowDone)
    gui->removeTimer(slowTimer);
  return nbad;
}

// ugui's Widget::setLayoutBounds() scaled a node from its current size to the size layout gave it, and a
//  node of zero width (an empty container, such as the top bar's tab strip before it has tabs) got an
//  infinite scale: its layout transform, and so its bounds, were inf/NaN from then on.  Here a group whose
//  only content is a zero-width rect is laid out somewhere else and wider: it must move there, finite.
int ScribbleTest::zeroSizeLayoutTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: zero size layout: %s\n", what); }
  };
  Widget* widget = new Widget(new SvgG());
  widget->containerNode()->addChild(new SvgRect(Rect::ltwh(10, 10, 0, 20)));
  check(widget->node->bounds().isValid() && widget->node->bounds().width() == 0, "fixture: valid bounds, zero width");
  widget->setLayoutBounds(Rect::ltwh(30, 10, 100, 20));
  const Transform2D& tf = widget->layoutTransform();
  bool finite = true;
  for(real coeff : tf.m)
    finite = finite && std::isfinite(coeff);
  check(finite, "the layout transform stays finite");
  // bounds() asserts on the invalid rect a NaN transform makes, so only asked for when it is finite
  Rect after = finite ? widget->node->bounds() : Rect();
  check(after.isValid() && std::abs(after.left - 30) < 1E-3 && std::abs(after.top - 10) < 1E-3,
      "the node is moved to where layout put it");
  delete widget->node;
  return nbad;
}

// nanovg_gl (iOS) resets a fill's winding buffer only inside the fill's bounds quad (bounds +/- 0.5 px), while
//  the winding pass covers, per segment, its x extent +/- 0.55 px from its lowest end + 0.55 up to the path's
//  top - 0.55 (the vertex shader in nanovg_gl.h).  nanovg hands the renderer bounds clipped to the scissor, so
//  a ruling line through a small dirty rect left winding in the buffer above and below it: thin columns of
//  half-drawn top bar and floating toolbar on the iPad.  Application::windingFillBounds() must give bounds
//  whose quad contains every winding quad; the clipped bounds nanovg passes (the old behaviour) do not.
int ScribbleTest::addPageLayoutTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: add page layout: %s\n", what); }
  };
  // pages 1 and 2 are PDF pages, 0 is ruled, 3 is a PDF page too
  auto isImage = [](int idx){ return idx >= 1; };
  check(AddPageMenu::previousRuledPage(2, isImage) == 0, "skips PDF pages back to the ruled one");
  check(AddPageMenu::previousRuledPage(0, isImage) == 0, "a ruled current page is itself");
  check(AddPageMenu::previousRuledPage(2, [](int){ return true; }) == -1, "all PDF: none");
  AddPageMenu::PageLayout coarse;
  coarse.xRuling = 35;  coarse.yRuling = 35;
  const char* name = AddPageMenu::layoutPresetName(coarse);
  check(name && std::string(name) == "Coarse grid", "35x35 grid is named Coarse grid");
  coarse.marginLeft = 35;
  name = AddPageMenu::layoutPresetName(coarse);
  check(name && std::string(name) == "Coarse grid", "margin does not change the name");
  coarse.dotRadius = 2;
  name = AddPageMenu::layoutPresetName(coarse);
  check(name && std::string(name) == "Coarse dot grid", "dots: Coarse dot grid");
  coarse.dotRadius = 0;  coarse.yRuling = 36;
  check(!AddPageMenu::layoutPresetName(coarse), "no preset for an odd spacing");
  return nbad;
}

int ScribbleTest::windingFillBoundsTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: winding fill bounds: %s\n", what); }
  };
  // a stroked vertical ruling line from the page top (y = -300, under the top bar) to y = 900, as its
  //  outline: four segments, deliberately not end to end (stroke outlines are not), with an extra x
  //  extent only in a segment's start point
  NVGvertex segs[4] = {
    { 100.3f, -300.f, 101.3f, -300.f },
    { 101.3f, 900.f, 101.3f, -300.f },
    { 100.3f, 900.f, 101.3f, 900.f },
    { 99.9f, -300.f, 100.3f, 900.f },
  };
  NVGpath path = {};
  path.fill = segs;
  path.nfill = 4;
  path.bounds[0] = 100.3f;  path.bounds[1] = -300.f;  path.bounds[2] = 101.3f;  path.bounds[3] = 900.f;  // from x1,y1 only
  // drawn through a dirty rect 400..420 high: nanovg clips the bounds to it
  const float clipped[4] = { 100.3f, 400.f, 101.3f, 420.f };
  float out[4];
  Application::windingFillBounds(&path, 1, clipped, out);
  bool covered = true;
  for(const NVGvertex& seg : segs) {
    float qx0 = std::min(seg.x0, seg.x1) - 0.55f, qx1 = std::max(seg.x0, seg.x1) + 0.55f;
    float qy0 = path.bounds[1] - 0.55f, qy1 = std::max(seg.y0, seg.y1) + 0.55f;
    covered = covered && qx0 >= out[0] - 0.5f && qx1 <= out[2] + 0.5f && qy0 >= out[1] - 0.5f && qy1 <= out[3] + 0.5f;
  }
  check(covered, "the fill quad contains every winding quad (a clipped quad leaves winding behind)");
  // and stays tight: not more than a pixel beyond the segments
  check(out[0] > 99.9f - 1 && out[2] < 101.3f + 1 && out[1] > -301 && out[3] < 901, "the bounds stay within a pixel of the path");
  // a fill with nothing to accumulate keeps nanovg's bounds
  NVGpath empty = {};
  Application::windingFillBounds(&empty, 1, clipped, out);
  check(out[0] == clipped[0] && out[3] == clipped[3], "an empty path keeps the clipped bounds");
  return nbad;
}

// The Pages view renders thumbnails on a 1 ms timer, one thumbnail per event-loop turn.  Closing the sidebar
//  used to forget the timer's handle without removing the timer (hiding a widget does not drop its timers),
//  so every reopen started another renderer beside the old ones; a floating sidebar closes on every press
//  outside it.  With N renderers each turn renders N thumbnails: no fling, deferred actions late, and a
//  document switch (a whole new grid to render) of 15 s.  Pinned here by counting the sidebar's timers
//  (but for the one that scrolls to the current page, which it may have as well).
int ScribbleTest::thumbRendererTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: thumbnail renderer: %s\n", what); }
  };
  SvgGui* gui = ScribbleApp::gui;
  Sidebar* sidebar = ScribbleApp::win ? ScribbleApp::win->sidebar : NULL;
  if(!gui || !sidebar) {
    check(false, "no sidebar");
    return nbad;
  }
  auto sidebarTimers = [&](){
    return std::count_if(gui->timers.begin(), gui->timers.end(),
        [&](const Timer& timer){ return timer.widget == sidebar && &timer != sidebar->pageScrollTimer; });
  };
  Sidebar::View oldView = sidebar->view();
  bool wasOpen = sidebar->isOpen();
  sidebar->setOpen(false);
  size_t before = sidebarTimers();
  sidebar->setView(Sidebar::PAGES);
  sidebar->setOpen(true);
  for(int round = 0; round < 4; ++round) {
    sidebar->setOpen(false);
    sidebar->setOpen(true);
  }
  // no processTimers() in between, so a renderer that was only forgotten is still in the list
  check(sidebarTimers() <= before + 1, "at most one renderer after closing and reopening the Pages view");
  sidebar->setOpen(false);
  check(sidebarTimers() == before, "closing the sidebar stops its renderer");
  sidebar->setView(oldView);
  sidebar->setOpen(wasOpen);
  return nbad;
}

// Getting into and out of a shape's edit mode without visiting the Select tool (first-day report): with a
//  pen in use, a finger tap on a shape selects it with its handles up and leaves the tool alone; a finger
//  tap elsewhere, or the first shape-tool drag outside, only clears the selection.
int ScribbleTest::shapeTapEditTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: shape tap edit: %s\n", what); }
  };
  const int touch = INPUTSOURCE_TOUCH;
  ScribbleInput* input = scribbleArea->scribbleInput.get();
  const inputmode_t wasSingle = input->singleTouchMode, wasMulti = input->multiTouchMode;
  auto selectedCount = [&]() { return scribbleArea->currSelection ? scribbleArea->currSelection->count() : 0; };
  // taps are kept more than PANLENGTH_DBLCLICK apart so none of them reads as a double tap (zoom)
  auto fingerTap = [&](Dim x, Dim y) { ie(x, y, 1, touch, press);  ie(x, y, 0, touch, release); };
  auto penDrag = [&](Dim x0, Dim y0, Dim x1, Dim y1) {
    ie(x0, y0, 0.5, pen, press);  ie((x0 + x1)/2, (y0 + y1)/2, 0.5, pen);  ie(x1, y1, 0.5, pen);
    ie(0, 0, 0, pen, release);
  };

  scribbleDoc->newDocument();
  // the document's config, so only after newDocument() - which frees the previous one
  ScribbleConfig* cfg = scribbleDoc->cfg;
  const bool wasEditAfterDraw = cfg->Bool("shapeEditAfterDraw"), wasClearSelOnly = cfg->Bool("clearSelOnly");
  const bool wasDrawThrough = cfg->Bool("shapeDrawThrough");
  check(wasDrawThrough, "drawing a shape through a selection is on by default");
  cfg->set("shapeEditAfterDraw", true);
  cfg->set("clearSelOnly", true);
  // the "only deselects" behaviour below is the setting turned off; draw-through is checked after it
  cfg->set("shapeDrawThrough", false);
  // after newDocument() too, which reloads the input config
  input->singleTouchMode = INPUTMODE_PAN;  // what detecting a pen sets
  input->multiTouchMode = INPUTMODE_PAN;
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  scribbleMode->shapeId = SHAPE_LINE;
  scribbleMode->shapeFlags = 0;
  scribbleMode->setMode(MODE_DRAWSHAPE);
  penDrag(100, 200, 300, 200);
  check(scribbleArea->currPage->strokeCount() == 1 && selectedCount() == 1, "the drawn line is left in edit mode");

  // a finger tap away from it leaves edit mode
  fingerTap(200, 420);
  check(selectedCount() == 0, "a finger tap outside clears the selection");
  check(scribbleArea->currPage->strokeCount() == 1, "and draws nothing");

  // a finger tap near (not exactly on) the line selects it, handles and all, and keeps the shape tool
  fingerTap(150, 206);
  check(selectedCount() == 1 && scribbleArea->currSelection->strokes.front()->isShape(),
      "a finger tap on a shape selects it");
  check(scribbleArea->shapeSelector != NULL, "with its shape handles up");
  check(scribbleMode->getMode() == MODE_DRAWSHAPE, "without switching away from the shape tool");

  // the first shape-tool drag outside only deselects, like the first pen stroke outside a selection
  penDrag(100, 500, 300, 500);
  check(selectedCount() == 0, "a shape drag outside the selection clears it");
  check(scribbleArea->currPage->strokeCount() == 1, "and does not draw a second line");
  // ... and the next one draws
  penDrag(100, 500, 300, 500);
  check(scribbleArea->currPage->strokeCount() == 2, "the next shape drag draws");
  scribbleDoc->clearSelection();

  // draw-through on: a shape drag outside a selected shape deselects it and draws the new shape at once ...
  cfg->set("shapeDrawThrough", true);
  fingerTap(150, 206);
  check(selectedCount() == 1, "the line is selected again");
  int beforeThrough = scribbleArea->currPage->strokeCount();
  penDrag(100, 600, 300, 600);
  check(scribbleArea->currPage->strokeCount() == beforeThrough + 1, "draw through: the drag draws a new shape");
  scribbleDoc->clearSelection();
  // ... but a press on one of the selected shape's handles still drags the handle: no new shape, and the
  //  line's end moves (the first line is (100,200)-(300,200); pressed at its end, dragged down)
  fingerTap(150, 206);
  check(selectedCount() == 1 && scribbleArea->shapeSelector != NULL, "the line is selected with handles");
  int beforeHandle = scribbleArea->currPage->strokeCount();
  penDrag(300, 200, 300, 300);
  check(scribbleArea->currPage->strokeCount() == beforeHandle, "a press on a handle does not draw a new shape");
  check(selectedCount() == 1, "and the shape stays selected");
  {
    Element* handled = selectedCount() ? scribbleArea->currSelection->strokes.front() : NULL;
    check(handled && handled->isShape() && handled->bbox().height() > 50, "the handle drag moved the line's end");
  }
  penDrag(300, 300, 300, 200);  // put the end back for the checks below
  scribbleDoc->clearSelection();
  cfg->set("shapeDrawThrough", wasDrawThrough);

  // with the pen tool: handwriting is not a tap target, and the tool stays the pen
  scribbleMode->setMode(MODE_STROKE);
  penDrag(100, 320, 300, 330);
  int onPage = scribbleArea->currPage->strokeCount();
  fingerTap(200, 325);
  check(selectedCount() == 0, "a finger tap on handwriting selects nothing");
  fingerTap(250, 202);
  check(selectedCount() == 1 && scribbleArea->currSelection->strokes.front()->isShape(),
      "a finger tap on a shape selects it with the pen tool active too");
  check(scribbleMode->getMode() == MODE_STROKE, "and the pen tool stays active");
  check(scribbleArea->currPage->strokeCount() == onPage, "no tap draws anything");
  // tapping the selected shape again keeps it
  fingerTap(150, 200);
  check(selectedCount() == 1, "a finger tap on the selection keeps it");

  // the pen still selects nothing by tapping: only a finger does
  scribbleDoc->clearSelection();
  ie(200, 500, 0.5, pen, press);  ie(0, 0, 0, pen, release);
  check(selectedCount() == 0, "a pen tap on a shape does not select it");
  scribbleDoc->clearSelection();

  // the two finger tap is still undo, not a pair of single taps
  int beforeUndo = scribbleArea->currPage->strokeCount();
  mtinput(INPUTEVENT_PRESS, 200, 200, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 201, 200, INPUTEVENT_PRESS, 260, 200);
  mtinput(INPUTEVENT_RELEASE, 201, 201, INPUTEVENT_MOVE, 260, 201);
  mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_RELEASE, 260, 201);
  check(scribbleArea->currPage->strokeCount() == beforeUndo - 1, "a two finger tap on a shape still undoes");
  check(selectedCount() == 0, "and selects nothing");

  scribbleDoc->clearSelection();
  scribbleMode->setMode(MODE_STROKE);
  cfg->set("shapeEditAfterDraw", wasEditAfterDraw);
  cfg->set("clearSelOnly", wasClearSelOnly);
  input->singleTouchMode = wasSingle;
  input->multiTouchMode = wasMulti;
  return nbad;
}

// Draw Lines (docs/agent/pen-and-tools.md): with the pen tool, a stroke is the Line shape tool's gesture -
//  a live line shape from the press to the pen, 45 degree snap, an editable SHAPE_LINE left on release in
//  the pen's color and width.  Before, the pen drew ink (straightened on pen-up), which fails every check.
int ScribbleTest::drawLinesTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: draw lines: %s\n", what); }
  };
  scribbleDoc->newDocument();
  ScribbleConfig* cfg = scribbleDoc->cfg;
  const bool wasEditAfterDraw = cfg->Bool("shapeEditAfterDraw");
  cfg->set("shapeEditAfterDraw", true);
  Page* page = scribbleArea->currPage;
  auto lastElement = [&]() {
    Element* elem = NULL;
    for(Element* child : page->children())
      elem = child;
    return elem;
  };
  scribbleMode->setMode(MODE_STROKE);
  // armed arrowheads on the shape row must not reach the pen's lines
  scribbleMode->shapeFlags = SHAPEFLAG_HEADEND;
  scribbleDoc->app->setPen(ScribblePen(Color::RED, 3, ScribblePen::TIP_ROUND | ScribblePen::LINE_DRAWING));

  // nearly horizontal, wobbling on the way: live line while the pen is down, snapped flat
  ie(100, 200, 0.5, pen, press);
  ie(160, 208, 0.5, pen);
  Element* live = scribbleArea->currStroke;
  check(live && live->isShape() && live->shapeParams().id == SHAPE_LINE, "the pen draws a live line shape");
  check(live && live->shapeParams().points.size() == 2, "from the press to the pen, no intermediate points");
  ie(230, 195, 0.5, pen);
  ie(300, 203, 0.5, pen);
  check(scribbleArea->currStroke == live, "one shape follows the whole gesture");
  ie(0, 0, 0, pen, release);
  Element* line = lastElement();
  check(page->strokeCount() == 1 && line && line->isShape() && line->shapeParams().id == SHAPE_LINE,
      "release leaves one line shape and no ink");
  if(line && line->isShape()) {
    const ShapeParams& params = line->shapeParams();
    check(params.points.size() == 2 && params.points[0].y == params.points[1].y,
        "a nearly horizontal line snaps flat, like the Line tool");
    check(!(params.flags & (SHAPEFLAG_HEADSTART | SHAPEFLAG_HEADEND)), "no arrowheads from the shape row");
    check(line->node->getColorAttr("stroke", Color::NONE) == Color::RED, "in the pen's color");
    check(line->node->getFloatAttr("stroke-width") == 3, "and the pen's width");
  }
  check(!scribbleArea->currSelection && !scribbleArea->shapeSelector,
      "a pen's line is not put into edit mode (only the Line shape tool's is)");

  // a deliberate 30 degree line stays at 30 degrees
  ie(100, 400, 0.5, pen, press);
  ie(200, 400 - 100*std::tan(M_PI/6), 0.5, pen);
  ie(300, 400 - 200*std::tan(M_PI/6), 0.5, pen);
  ie(0, 0, 0, pen, release);
  Element* slope = lastElement();
  check(page->strokeCount() == 2 && slope && slope->isShape(), "the next press draws a second line");
  if(slope && slope->isShape() && slope->shapeParams().points.size() == 2) {
    Point delta = slope->shapeParams().points[1] - slope->shapeParams().points[0];
    check(std::abs(std::atan2(-delta.y, delta.x) - M_PI/6) < 0.01, "a 30 degree line is not snapped");
  }
  undo();
  check(page->strokeCount() == 1, "a line is one undo step");

  // a Draw Lines highlighter (DRAW_UNDER) goes under the layer's ink, like its freehand strokes
  scribbleDoc->app->setPen(ScribblePen(Color::YELLOW, 12, ScribblePen::TIP_ROUND | ScribblePen::LINE_DRAWING
      | ScribblePen::DRAW_UNDER));
  ie(100, 600, 0.5, pen, press);
  ie(200, 600, 0.5, pen);
  ie(300, 600, 0.5, pen);
  ie(0, 0, 0, pen, release);
  Element* firstElement = NULL;
  for(Element* child : page->children()) {
    firstElement = child;
    break;
  }
  check(page->strokeCount() == 2 && firstElement && firstElement->isShape()
      && firstElement->node->getFloatAttr("stroke-width") == 12, "a Draw Lines highlighter line goes under the ink");
  // ...and multiplies like a freehand marker stroke, or it covers a PDF page's text (the ruleNode image)
  check(firstElement && firstElement->node->getIntAttr("comp-op", Painter::CompOp_SrcOver) == Painter::CompOp_Multiply,
      "a Draw Lines highlighter line multiplies");
  // a plain pen's line does not
  Element* plainLine = lastElement();
  check(plainLine && plainLine != firstElement && !plainLine->node->getAttr("comp-op"), "a Draw Lines pen line does not multiply");

  scribbleDoc->clearSelection();
  scribbleMode->shapeFlags = 0;
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  cfg->set("shapeEditAfterDraw", wasEditAfterDraw);
  return nbad;
}

// A lone finger tap on empty canvas with something on the clipboard offers Paste at the tap point
//  (ScribbleArea::scheduleTapPaste).  The popup itself is shown by a timer once no second tap, pen or
//  pan has followed; tapPasteValid() is that decision, and pasteAtTap() is what the popup's item runs.
int ScribbleTest::tapPasteTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: tap paste: %s\n", what); }
  };
  const int touch = INPUTSOURCE_TOUCH;
  ScribbleInput* input = scribbleArea->scribbleInput.get();
  const inputmode_t wasSingle = input->singleTouchMode, wasMulti = input->multiTouchMode;
  auto fingerTap = [&](Dim x, Dim y) { ie(x, y, 1, touch, press);  ie(x, y, 0, touch, release); };
  auto penDrag = [&](Dim x0, Dim y0, Dim x1, Dim y1) {
    ie(x0, y0, 0.5, pen, press);  ie((x0 + x1)/2, (y0 + y1)/2, 0.5, pen);  ie(x1, y1, 0.5, pen);
    ie(0, 0, 0, pen, release);
  };
  scribbleDoc->newDocument();
  input->singleTouchMode = INPUTMODE_PAN;
  input->multiTouchMode = INPUTMODE_PAN;
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  ScribbleApp* app = scribbleDoc->app;
  // event timestamps have millisecond resolution, so let one tick pass between a tap and what follows it
  auto tick = [](){ std::this_thread::sleep_for(std::chrono::milliseconds(4)); };
  auto armed = [&]() { return scribbleArea->tapPasteTime != 0; };

  // empty clipboard: nothing is scheduled
  app->clipboard.reset();
  scribbleArea->tapPasteTime = 0;
  fingerTap(500, 600);
  check(!armed(), "an empty clipboard schedules nothing");

  // put a stroke on the clipboard
  penDrag(100, 320, 300, 330);
  scribbleDoc->doCommand(ID_SELALL);
  scribbleDoc->doCommand(ID_COPYSEL);
  scribbleDoc->clearSelection();
  scribbleMode->setMode(MODE_STROKE);  // selecting all switched to the Select tool
  check(app->clipboard && app->clipboard->count() == 1, "the clipboard holds the stroke");
  int strokes = scribbleArea->currPage->strokeCount();

  // a lone tap on empty canvas arms the popup and it stays valid
  fingerTap(500, 600);
  check(armed() && scribbleArea->tapPasteValid(), "a lone tap on empty canvas offers Paste");
  Point armedPos = scribbleArea->tapPastePos;
  // a second press (the start of a double tap) invalidates the first tap's popup
  tick();
  ie(500, 600, 1, touch, press);
  check(!scribbleArea->tapPasteValid(), "a second press cancels the popup");
  ie(500, 600, 0, touch, release);
  // a pen press after the tap invalidates it
  fingerTap(500, 700);
  Timestamp tapTime = scribbleArea->tapPasteTime;
  tick();
  penDrag(100, 400, 200, 400);
  check(tapTime != 0 && !scribbleArea->tapPasteValid(), "a pen stroke after the tap cancels the popup");
  // a pan after the tap invalidates it
  fingerTap(500, 700);
  check(scribbleArea->tapPasteValid(), "armed again");
  tick();
  ie(400, 500, 1, touch, press);  ie(400, 400, 1, touch);  ie(400, 300, 1, touch);  ie(400, 300, 0, touch, release);
  check(!scribbleArea->tapPasteValid(), "a pan after the tap cancels the popup");
  // a two finger tap is undo and offers nothing
  scribbleArea->tapPasteTime = 0;
  mtinput(INPUTEVENT_PRESS, 200, 200, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 201, 200, INPUTEVENT_PRESS, 260, 200);
  mtinput(INPUTEVENT_RELEASE, 201, 201, INPUTEVENT_MOVE, 260, 201);
  mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_RELEASE, 260, 201);
  check(!armed(), "a two finger tap does not offer Paste");
  // a pen tap does not
  scribbleArea->tapPasteTime = 0;
  ie(500, 650, 0.5, pen, press);  ie(0, 0, 0, pen, release);
  check(!armed(), "a pen tap does not offer Paste");

  // choosing Paste puts the clipboard at the tap
  fingerTap(500, 600);
  check(armed(), "armed for the paste");
  strokes = scribbleArea->currPage->strokeCount();
  scribbleArea->pasteAtTap();
  check(scribbleArea->currPage->strokeCount() == strokes + 1, "Paste adds the clipboard's stroke");
  Rect pasted = scribbleArea->currSelection ? scribbleArea->currSelection->getBBox() : Rect();
  Point where = scribbleArea->dimToPageDim(scribbleArea->screenToDim(Point(500, 600)));
  check(scribbleArea->currSelection && pasted.center().dist(where) < 60, "pasted at the tap location");
  (void)armedPos;

  // the popup is a modal menu: a finger press outside it only closes it (the event is consumed), or the tap
  //  on the canvas would offer Paste again at once.  Pen and the full selection popup let the press through.
  MainWindow* win = app->win;
  SvgGui* gui = ScribbleApp::gui;
  if(win && win->selPopup && gui) {
    SDL_Event press = {};
    press.type = SDL_FINGERDOWN;
    press.tfinger.touchId = SDL_TOUCH_MOUSEID;
    auto outsidePress = [&]() { return win->selPopup->sdlUserEvent(gui, SvgGui::OUTSIDE_MODAL, 0, &press, NULL); };
    app->showSelToolbar(Point(500, 600), true);
    check(win->selPopup->isVisible(), "the paste popup opens");
    check(outsidePress(), "a finger press outside the paste popup is consumed");
    check(!win->selPopup->isVisible(), "a finger press outside closes the paste popup");
    app->showSelToolbar(Point(500, 600), true);
    press.tfinger.touchId = PenPointerPen;
    check(!outsidePress(), "a pen press outside the paste popup is not consumed");
    press.tfinger.touchId = SDL_TOUCH_MOUSEID;
    scribbleDoc->doCommand(ID_SELALL);
    app->showSelToolbar(Point(500, 600), false);
    check(!outsidePress(), "a finger press outside the full selection popup is not consumed");
    gui->closeMenus();
  }

  scribbleDoc->clearSelection();
  input->singleTouchMode = wasSingle;
  input->multiTouchMode = wasMulti;
  return nbad;
}

int ScribbleTest::zoomSnapTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: zoom snap: %s\n", what); }
  };
  ScribbleArea* area = scribbleArea;
  // a landscape tablet-sized view, where fit width and fit height are far enough apart to snap separately
  const Rect wasScreenRect = area->screenRect;
  area->screenRect = Rect::ltwh(0, 0, 1180, 760);
  const bool wasContinuous = ScribbleApp::cfg->Bool("continuousZoom");
  ScribbleApp::cfg->set("continuousZoom", false);
  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  scribbleDoc->newPage();
  area->gotoPage(1);
  Page* page = area->page(1);
  // fit width has no margin: the page exactly as wide as the view
  Dim wzoom = area->getViewWidth()/page->width()/area->preScale;
  check(std::abs(area->fitWidthZoom(1) - wzoom) < 1e-9, "fit width is the gapless view width");
  Dim hzoom = area->getViewHeight()/page->height()/area->preScale;
  Point center(area->getViewWidth()/2, area->getViewHeight()/2);
  // the document point under the view's center, which a snap that only zooms about the center keeps there
  auto dimAtCenter = [&]() { return area->screenToDim(center); };

  // at fit height, scrolled part way down the page: a two finger pan whose zoom wobbled by 1%
  area->zoomTo(hzoom, center.x, center.y);
  area->doPan(37, -area->getViewHeight()/3);
  area->zoomTo(hzoom*1.01, center.x, center.y);
  Point before = dimAtCenter();
  area->roundZoom(center.x, center.y);
  Point after = dimAtCenter();
  check(std::abs(area->mZoom - hzoom) < 1e-9, "a 1% wobble at fit height snaps back to fit height");
  check(before.dist(after) < 0.5, "a 1% wobble at fit height does not move the view");

  // the same at fit width, panned sideways
  area->zoomTo(wzoom, center.x, center.y);
  area->doPan(23, -40);
  area->zoomTo(wzoom*0.99, center.x, center.y);
  before = dimAtCenter();
  area->roundZoom(center.x, center.y);
  after = dimAtCenter();
  check(std::abs(area->mZoom - wzoom) < 1e-9, "a 1% wobble at fit width snaps back to fit width");
  check(before.dist(after) < 0.5, "a 1% wobble at fit width does not move the view");

  if(area->viewMode == ScribbleArea::VIEWMODE_VERT) {
    // a real snap to fit height must not jump along the scroll direction (it used to center the page)
    area->zoomTo(hzoom*1.07, center.x, center.y);
    area->doPan(0, -area->getViewHeight()/4);
    before = dimAtCenter();
    area->roundZoom(center.x, center.y);
    after = dimAtCenter();
    check(std::abs(area->mZoom - hzoom) < 1e-9, "7% off fit height snaps to fit height");
    check(std::abs(before.y - after.y) < 0.5, "a snap to fit height does not scroll");

    // a real snap to fit width lines the page up with the border, and does not scroll either
    area->zoomTo(wzoom*1.07, center.x, center.y);
    area->doPan(15, -area->getViewHeight()/4);
    before = dimAtCenter();
    area->roundZoom(center.x, center.y);
    after = dimAtCenter();
    check(std::abs(area->mZoom - wzoom) < 1e-9, "7% off fit width snaps to fit width");
    check(std::abs(before.y - after.y) < 0.5, "a snap to fit width does not scroll");
    Point pageLeft = area->dimToScreen(area->pageDimToDim(Point(0, 0)));
    check(std::abs(pageLeft.x) < 1.5, "a snap to fit width puts the page flush with the view's left edge");
  }

  // at fit width there is no sideways pan, and the page is flush with both edges
  area->zoomTo(wzoom, center.x, center.y);
  Point pageLeftAtFit = area->dimToScreen(area->pageDimToDim(Point(0, 0)));
  check(std::abs(pageLeftAtFit.x) < 1.5, "at fit width the page is flush with the view's left edge");
  area->doPan(40, 0);
  check(std::abs(area->dimToScreen(area->pageDimToDim(Point(0, 0))).x - pageLeftAtFit.x) < 0.5,
      "at fit width a horizontal pan does nothing");
  Dim yBefore = area->dimToScreen(area->pageDimToDim(Point(0, 0))).y;
  area->doPan(-40, -60);
  check(std::abs(area->dimToScreen(area->pageDimToDim(Point(0, 0))).y - yBefore) > 30,
      "at fit width a vertical pan still scrolls");
  // below fit width: still no sideways pan, and the page stays centered
  area->zoomTo(wzoom*0.8, center.x, center.y);
  area->doPan(-50, 0);
  Rect pageOnScreen = area->dimToScreen(area->pageDimToDim(area->page(area->currPageNum)->rect()));
  check(std::abs(pageOnScreen.center().x - center.x) < 1.5, "below fit width the page stays centered");
  // above fit width, sideways panning works as before
  area->zoomTo(wzoom*1.5, center.x, center.y);
  Dim xBefore = area->dimToScreen(area->pageDimToDim(Point(0, 0))).x;
  area->doPan(-30, 0);
  check(std::abs(area->dimToScreen(area->pageDimToDim(Point(0, 0))).x - xBefore) > 20,
      "above fit width a horizontal pan still works");

  // the "Fit" toast's predicate: near fit width, not far from it
  area->zoomTo(wzoom*1.06, center.x, center.y);
  check(area->nearFitWidth(), "6% off fit width shows the Fit toast");
  area->zoomTo(wzoom*1.3, center.x, center.y);
  check(!area->nearFitWidth(), "30% off fit width shows no Fit toast");

  // a double tap zooms to the same gapless fit width, and a second one back to 100%
  area->zoomTo(2, center.x, center.y);
  area->doDblClickAction(center);
  check(std::abs(area->mZoom - wzoom) < 1e-9, "a double tap zooms to fit width");
  check(std::abs(area->dimToScreen(area->pageDimToDim(Point(0, 0))).x) < 1.5,
      "a double tap's fit width is flush with the view's left edge");
  area->doDblClickAction(center);
  check(area->mZoom == 1, "a double tap at fit width zooms to 100%");
  ScribbleApp::cfg->set("continuousZoom", wasContinuous);
  area->screenRect = wasScreenRect;
  area->resetZoom();
  return nbad;
}

// a shared screenshot is opaque, on the page's paper, and looks as the capture does over that paper
int ScribbleTest::screenshotPaperTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: screenshot paper: %s\n", what); }
  };
  Image capture(4, 1, Image::PNG);
  // nothing, black ink, ink's anti-aliased edge, half of red
  const unsigned char pixels[16] = {0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 128, 255, 0, 0, 128};
  memcpy(capture.bytes(), pixels, sizeof(pixels));
  Image shared = onPaper(capture, Color::fromRgb(0xFFF0C8));
  const unsigned char expected[16] = {255, 240, 200, 255, 0, 0, 0, 255, 127, 120, 100, 255, 255, 120, 100, 255};
  check(shared.width == 4 && shared.height == 1, "the size is the capture's");
  bool same = true;
  for(int i = 0; i < 16; ++i)
    same = same && std::abs(int(shared.constBytes()[i]) - int(expected[i])) <= 1;
  check(same, "transparent pixels take the paper's color, ink stays");
  // cut to a shape afterwards, the corners stay out
  CropShape shape;
  shape.rect = Rect::wh(40, 40);
  shape.radius = 20;
  Image blank(40, 40, Image::PNG);
  memset(blank.bytes(), 0, 40*40*4);
  Rect bounds;
  Image rounded = cropToShape(onPaper(blank, Color::WHITE), shape, &bounds);
  check(rounded.constBytes()[3] == 0, "a rounded corner stays transparent");
  check(rounded.constBytes()[(20*rounded.width + 20)*4 + 3] == 255, "the middle is opaque paper");
  return nbad;
}

int ScribbleTest::collapsePressTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: collapse press: %s\n", what); }
  };
  ScribbleArea* area = scribbleArea;
  ScribbleInput* input = area->scribbleInput.get();
  const Rect wasScreenRect = area->screenRect;
  const inputmode_t wasSingle = input->singleTouchMode;
  // collapsing needs the area to be shown (ScribbleArea::updateCollapsedPages()); the test area has no
  //  widget of its own, so it gets one, with its scroller, outside any window.  Left allocated: the area
  //  holds no other reference, and the few nodes are freed with the process
  Widget* testContainer = new Widget(new SvgG());
  ScribbleWidget::create(testContainer, area);
  area->screenRect = Rect::ltwh(0, 0, 800, 600);
  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  scribbleDoc->newPage();
  scribbleDoc->cfg->set("viewMode", int(ScribbleArea::VIEWMODE_VERT));
  scribbleDoc->cfg->set("collapsePageEnds", 1);
  area->loadConfig(scribbleDoc->cfg);
  input->singleTouchMode = INPUTMODE_PAN;  // a pen in use: one finger pans (after loadConfig, which resets it)
  area->pageSizeChanged();
  Point center(area->getViewWidth()/2, area->getViewHeight()/2);
  area->zoomTo(area->fitWidthZoom(0), center.x, center.y);
  area->gotoPage(0);
  // the second page starts 200 px into the view, below the end of the first; the second is empty and
  //  collapsed (and is the page in focus, which would expand only after FOCUS_EXPAND_DWELL_MS at rest)
  Page* second = area->page(1);
  auto screenTop = [&](int pagenum) { return area->dimToScreen(area->getPageOrigin(pagenum)).y; };
  area->doPan(0, 200 - screenTop(1));
  const Dim collapsedHeight = area->pageLayoutHeight(second);
  check(collapsedHeight < second->height(), "(setup) the second page is collapsed");
  const Dim pressY = screenTop(1) + 20;
  const Point pressOnPage = area->dimToPageDim(area->screenToDim(Point(400, pressY)));
  const Dim firstTop = screenTop(0), secondTop = screenTop(1);

  // a finger scrolling: the page it lands on stays as it is, during the swipe and once it rests
  check(area->focusExpandTimer != NULL, "(setup) a view that was not scrolled by a finger expands its page");
  mtinput(INPUTEVENT_PRESS, 400, pressY, INPUTEVENT_NONE, 0, 0);
  check(area->pageLayoutHeight(second) == collapsedHeight, "a finger press does not expand the page");
  mtinput(INPUTEVENT_MOVE, 400, pressY - 25, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 400, pressY - 50, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_RELEASE, 400, pressY - 50, INPUTEVENT_NONE, 0, 0);
  area->cancelScrolling();
  check(std::abs(screenTop(1) - (secondTop - 50)) <= 1, "the finger scrolls by its travel");
  check(area->pageLayoutHeight(second) == collapsedHeight, "a swipe does not expand the page");
  check(area->focusExpandTimer == NULL, "nothing expands by itself after a swipe");
  area->pageSizeChanged();
  check(area->focusExpandTimer == NULL, "nor after an update that did not move the view");
  area->doPan(0, 200 - screenTop(1));

  auto tap = [&](Dim xpos, Dim ypos) {
    input->lastClickTime = 0;  // each tap on its own, never the second half of a double tap
    mtinput(INPUTEVENT_PRESS, xpos, ypos, INPUTEVENT_NONE, 0, 0);
    mtinput(INPUTEVENT_RELEASE, xpos, ypos, INPUTEVENT_NONE, 0, 0);
  };
  // a tap that catches a fling only stops it
  area->flingV = Point(0, -1000);
  tap(400, pressY);
  check(area->flingV.y == 0 && area->pageLayoutHeight(second) == collapsedHeight,
      "a tap that stops a fling does not expand the page");

  // a tap on the collapsed page: whole at once, nothing on screen moved
  tap(400, pressY);
  check(area->pageLayoutHeight(second) == second->height(), "a finger tap expands the tapped page");
  check(std::abs(screenTop(1) - secondTop) <= 1, "the pressed page did not move");
  check(std::abs(screenTop(0) - firstTop) <= 1, "the page above did not move");
  Point underFinger = area->dimToScreen(area->pageDimToDim(pressOnPage));
  check(std::abs(underFinger.y - pressY) <= 1, "the content under the finger did not move");
  // a swipe on the whole page
  mtinput(INPUTEVENT_PRESS, 400, pressY, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 400, pressY - 25, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 400, pressY - 50, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_RELEASE, 400, pressY - 50, INPUTEVENT_NONE, 0, 0);
  area->cancelScrolling();
  check(std::abs(screenTop(1) - (secondTop - 50)) <= 1, "a swipe on the whole page pans, without a jump");
  check(area->pageLayoutHeight(second) == second->height(), "the page stays whole while in view");

  // a press on a page with nothing collapsed changes nothing
  area->updateCollapsedPages();
  auto heightsBefore = area->collapsedHeights;
  const Dim topBefore = screenTop(1);
  mtinput(INPUTEVENT_PRESS, 400, topBefore + 20, INPUTEVENT_NONE, 0, 0);
  check(area->collapsedHeights == heightsBefore && std::abs(screenTop(1) - topBefore) <= 1,
      "a press on a whole page changes nothing");
  mtinput(INPUTEVENT_RELEASE, 400, topBefore + 20, INPUTEVENT_NONE, 0, 0);

  // the expand button (collapsePageCue 4) is on the page only: the gap below it is not the button's
  const int wasCue = scribbleDoc->cfg->Int("collapsePageCue");
  auto collapseSecond = [&](int cue) {
    area->expandedPages.clear();
    area->shownPages.clear();
    scribbleDoc->cfg->set("collapsePageCue", cue);
    area->loadConfig(scribbleDoc->cfg);
    input->singleTouchMode = INPUTMODE_PAN;  // reset by loadConfig(), as above
    area->updateCollapsedPages(0);
    area->doPan(0, 200 - screenTop(1));
    return area->pageLayoutHeight(second) < second->height();
  };
  // `below` the page's shown end, in the middle, in document units
  auto buttonSpot = [&](Dim below) {
    Point origin = area->getPageOrigin(1);
    return area->dimToScreen(Point(origin.x + second->width()/2, origin.y + area->pageLayoutHeight(second) + below));
  };
  check(collapseSecond(ScribbleArea::CUE_BUTTON), "(setup) the second page is collapsed again");
  Point spot = buttonSpot(8);
  mtinput(INPUTEVENT_PRESS, spot.x, spot.y, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_RELEASE, spot.x, spot.y, INPUTEVENT_NONE, 0, 0);
  area->cancelScrolling();
  check(area->pageLayoutHeight(second) < second->height(), "a finger in the gap below the expand button does nothing");
  check(collapseSecond(ScribbleArea::CUE_BUTTON), "(setup) collapsed for the finger");
  spot = buttonSpot(-14);
  tap(spot.x, spot.y);
  check(area->pageLayoutHeight(second) == second->height(), "a finger tap on the expand button expands the page");
  // the pen on the button: the page opens and nothing is drawn
  check(collapseSecond(ScribbleArea::CUE_BUTTON), "(setup) collapsed for the pen");
  const int wasMode = scribbleDoc->scribbleMode->getMode();
  scribbleDoc->scribbleMode->setMode(MODE_STROKE);
  const int strokesBefore = second->strokeCount();
  spot = buttonSpot(-14);
  ie(spot.x, spot.y, 0.5, INPUTSOURCE_PEN, INPUTEVENT_PRESS);
  ie(spot.x + 30, spot.y, 0.5, INPUTSOURCE_PEN, INPUTEVENT_MOVE);
  ie(spot.x + 30, spot.y, 0, INPUTSOURCE_PEN, INPUTEVENT_RELEASE);
  check(area->pageLayoutHeight(second) == second->height(), "the pen on the expand button expands the page");
  check(second->strokeCount() == strokesBefore, "the pen on the expand button draws nothing");
  scribbleDoc->scribbleMode->setMode(wasMode);
  scribbleDoc->cfg->set("collapsePageCue", wasCue);

  // a page just added starts whole, wherever it goes in and wherever the view was, and collapses only once it
  //  was seen and has left the view
  auto newPageWhole = [&](int viewed, int where, const char* what) {
    area->gotoPage(viewed);
    scribbleDoc->newPage(where);
    int added = std::min(where, area->numPages() - 1);
    Page* page = area->page(added);
    check(area->pageLayoutHeight(page) == page->height(), what);
    area->doPan(0, -30);
    area->updateCollapsedPages();
    check(area->pageLayoutHeight(page) == page->height(), "a new page stays whole while it is in view");
    // to the farther end: collapsed pages are short, so page 3 can still be in the view from the first one
    area->gotoPage(added >= area->numPages()/2 ? 0 : area->numPages() - 1);
    area->updateCollapsedPages();
    check(area->pageLayoutHeight(page) < page->height(), "a new page collapses once it has left the view");
  };
  for(int ii = 0; ii < 4; ++ii)
    scribbleDoc->newPage();
  newPageWhole(0, INT_MAX, "a page added at the end, far from the view, starts whole");
  newPageWhole(area->numPages() - 1, INT_MAX, "a page added at the end from the last page starts whole");
  newPageWhole(3, 3, "a page added before the current one starts whole");
  newPageWhole(3, 4, "a page added after the current one starts whole");

  input->cancelAction();
  scribbleDoc->cfg->set("collapsePageEnds", 0);
  area->loadConfig(scribbleDoc->cfg);
  area->pageSizeChanged();
  input->singleTouchMode = wasSingle;
  area->widget = NULL;
  area->screenRect = wasScreenRect;
  return nbad;
}

#define SUMI_HAS_PAGE_EXTENTS 1
// A page that stays in the view never shrinks, whatever changes the zoom (docs/agent/paper.md, "Collapsed page
//  ends").  zoomTo() used to collapse pages by the view it passes through between setting the zoom and panning
//  back, which far down a document is several pages away.
int ScribbleTest::collapseZoomTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const std::string& what) {
    if(!ok) { ++nbad; printf("FAIL: collapse zoom: %s\n", what.c_str()); }
  };
  ScribbleArea* area = scribbleArea;
  ScribbleInput* input = area->scribbleInput.get();
  const Rect wasScreenRect = area->screenRect;
  const inputmode_t wasSingle = input->singleTouchMode, wasMulti = input->multiTouchMode;
  const bool wasCollapse = scribbleDoc->globalCfg->Bool("collapsePageEnds");
  Widget* testContainer = new Widget(new SvgG());  // as in collapsePressTest()
  ScribbleWidget::create(testContainer, area);
  area->screenRect = Rect::ltwh(0, 0, 800, 600);
  scribbleDoc->globalCfg->set("collapsePageEnds", 1);
  scribbleDoc->newDocument();
  // the pages before the one in focus are written down to near their end, so it is far down the document
  const int focus = 20;
  for(int ii = 0; ii < focus + 5; ++ii) {
    if(ii < focus) {
      Page* page = area->page(ii);
      SvgPath* line = new SvgPath(Path2D().addLine(Point(50, page->height()*0.8), Point(300, page->height()*0.8)));
      line->setAttr<color_t>("stroke", Color::BLACK);
      page->addStroke(new Element(line));
    }
    scribbleDoc->newPage();
  }
  area->loadConfig(scribbleDoc->cfg);
  input->singleTouchMode = INPUTMODE_PAN;
  input->multiTouchMode = INPUTMODE_ZOOM;
  const Point center(400, 300);
  auto inView = [&](int pagenum) {
    Dim top = area->dimToScreen(area->getPageOrigin(pagenum)).y;
    return top < 600 && top + area->pageLayoutHeight(area->page(pagenum))*area->mScale > 0;
  };
  // the focus page whole with its end at the middle of the view, and the collapsed one after it below it
  auto setup = [&]() {
    input->cancelAction();
    area->zoomTo(1, center.x, center.y);
    area->gotoPage(focus);
    area->expandPage(focus);
    area->doPan(0, 330 - area->dimToScreen(area->getPageOrigin(focus + 1)).y);
    check(area->pageLayoutHeight(area->page(focus)) == area->page(focus)->height() && inView(focus),
        "(setup) the page in focus is whole and in view");
    check(area->pageLayoutHeight(area->page(focus + 1)) < area->page(focus + 1)->height() && inView(focus + 1),
        "(setup) the next one is collapsed and in view");
  };
  // runs one step and checks every page that was in the view before it and still is, and the page under the
  //  middle: every step keeps that one there, so it may not shrink out of the view either
  auto step = [&](const std::string& name, const std::function<void()>& action) {
    std::vector<Dim> before(area->numPages(), -1);
    for(int ii = 0; ii < area->numPages(); ++ii)
      if(inView(ii)) before[ii] = area->pageLayoutHeight(area->page(ii));
    const int middlePage = area->dimToPageNum(area->screenToDim(center));
    action();
    for(int ii = 0; ii < area->numPages(); ++ii) {
      if(before[ii] >= 0 && (inView(ii) || ii == middlePage))
        check(area->pageLayoutHeight(area->page(ii)) >= before[ii] - 1E-6,
            name + fstring(": page %d shrank from %.0f to %.0f in view", ii, before[ii], area->pageLayoutHeight(area->page(ii))));
    }
  };

  // ctrl + wheel
  for(Dim factor : {1.1, 0.9}) {
    setup();
    for(int ii = 0; ii < 6; ++ii)
      step(fstring("wheel x%.1f", factor), [&]() { area->zoomBy(factor, center.x, center.y); });
    step("wheel finish", [&]() { area->wheelZoomFinish(center.x, center.y); });
  }
  // the zoom buttons, the zoom field, 100% and fit width
  setup();
  step("zoom in button", [&]() { area->zoomIn(); });
  setup();
  for(int ii = 0; ii < 4; ++ii)
    step("zoom out button", [&]() { area->zoomOut(); });
  step("reset zoom", [&]() { area->resetZoom(); });
  setup();
  step("zoom field", [&]() { area->zoomCenter(0.87, true); });
  step("zoom to fit width", [&]() { area->zoomFitWidth(); });

  // a pinch out and in again, each way it can end.  Pages that were in the view when it began keep their
  //  height all through it, even if they leave the view and come back: the Qt host shows a copy of them
  for(int ending = 0; ending < 3; ++ending) {
    setup();
    std::vector<int> seen;
    for(int ii = 0; ii < area->numPages(); ++ii)
      if(inView(ii)) seen.push_back(ii);
    std::vector<Dim> seenHeights;
    for(int pagenum : seen) seenHeights.push_back(area->pageLayoutHeight(area->page(pagenum)));
    auto checkSeen = [&](const char* when) {
      for(size_t ii = 0; ii < seen.size(); ++ii)
        check(area->pageLayoutHeight(area->page(seen[ii])) >= seenHeights[ii] - 1E-6,
            fstring("pinch, %s: page %d shrank", when, seen[ii]));
    };
    // both fingers land in the gap below the pages' content so neither expands anything
    mtinput(INPUTEVENT_PRESS, 300, 330, INPUTEVENT_PRESS, 500, 330);
    Dim half = 100;
    auto pinch = [&](Dim target) {
      for(; std::abs(half - target) > 1; half += half < target ? 10 : -10)
        step("pinch", [&]() { mtinput(INPUTEVENT_MOVE, 400 - half, 330, INPUTEVENT_MOVE, 400 + half, 330); });
    };
    pinch(300);  // the page in focus is still partly in view, others leave it
    checkSeen("zoomed in");
    pinch(60);
    checkSeen("zoomed out");
    if(ending == 0)
      step("pinch release", [&]() { mtinput(INPUTEVENT_RELEASE, 400 - half, 330, INPUTEVENT_RELEASE, 400 + half, 330); });
    else if(ending == 1) {
      step("pinch, one finger lifts", [&]() { mtinput(INPUTEVENT_RELEASE, 400 - half, 330, INPUTEVENT_MOVE, 400 + half, 330); });
      step("pinch, the other lifts", [&]() { mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_RELEASE, 400 + half, 330); });
    }
    else
      step("pinch cancelled", [&]() { input->cancelAction(); });
    area->cancelScrolling();
    checkSeen("ended");
    // and the pages it did not show can collapse again
    area->gotoPage(2);
    check(area->pageLayoutHeight(area->page(focus)) < area->page(focus)->height(),
        "the page in focus collapses once it is out of view after a pinch");
  }

  input->cancelAction();
  scribbleDoc->globalCfg->set("collapsePageEnds", wasCollapse ? 1 : 0);
  input->singleTouchMode = wasSingle;
  input->multiTouchMode = wasMulti;
  area->widget = NULL;
  area->screenRect = wasScreenRect;
  scribbleDoc->newDocument();
  area->resetZoom();
  return nbad;
}

// The page extents cache (docs/agent/paper.md, "Page extents cache"): with it a reopened notebook is laid out
//  in full before any page but the visible ones is loaded; without a valid one pages are measured, never
//  guessed.  Also what marks a collapsed page, and where that must not show up.
// The ghost page copies the last page's custom ruling, and every preference change rebuilds it.  The last page
//  may have been loaded and unloaded again (idle measuring, the memory limit): this used to crash, reading the
//  ruleNode that Page::unload() had dropped.
int ScribbleTest::unloadedRulingTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const std::string& what) {
    if(!ok) { ++nbad; printf("FAIL: unloaded ruling: %s\n", what.c_str()); }
  };
  const std::string file = outPath + "/unloaded_ruling_out.svgz";
  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  scribbleDoc->newPage();
  scribbleDoc->document->pages.back()->ruleNode->removeClass("write-std-ruling");
  scribbleDoc->saveDocument(file.c_str());
  scribbleDoc->openDocument(file.c_str());
  Page* last = scribbleDoc->document->pages.back();
  check(last->ensureLoaded(false) && last->isCustomRuling, "the last page has a custom ruling");
  last->unload();
  check(last->isCustomRuling && !last->ruleNode, "an unloaded page keeps the flag and drops the ruling");
  scribbleDoc->ghostPage.reset(new Page(PageProperties(100, 100, 0, 0, 0)));
  scribbleDoc->updateGhostPage();
  Page* ghost = scribbleDoc->ghostPage.get();
  check(ghost && ghost->isCustomRuling && ghost->ruleNode, "the ghost page copies the ruling of an unloaded page");
  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::pageExtentsTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const std::string& what) {
    if(!ok) { ++nbad; printf("FAIL: page extents: %s\n", what.c_str()); }
  };
  ScribbleArea* area = scribbleArea;
  ScribbleConfig* globalCfg = scribbleDoc->globalCfg;
  const Rect wasScreenRect = area->screenRect;
  const bool wasCollapse = globalCfg->Bool("collapsePageEnds");
  const float wasExtraLines = globalCfg->Float("growExtraLines", 2.5f);
  const std::string wasDir = UndoPersist::dir;
  const bool wasEnabled = UndoPersist::enabled;
  UndoPersist::dir = outPath + "/undo-history/";
  UndoPersist::enabled = true;
  Widget* testContainer = new Widget(new SvgG());  // as in collapsePressTest()
  ScribbleWidget::create(testContainer, area);
  area->screenRect = Rect::ltwh(0, 0, 800, 600);

  // no saved undo history: restoring it loads every page it refers to
  const int wasPersistSteps = globalCfg->Int("undoPersistSteps");
  globalCfg->set("undoPersistSteps", 0);
  // and the sidebar's outline loads every page of the document it lists
  Sidebar* sidebar = ScribbleApp::win->sidebar;
  const bool sidebarWasOpen = sidebar->isOpen();
  sidebar->setOpen(false);

  // 40 pages with writing down to different lines, two rulings and an empty page now and then
  const int npages = 40;
  const std::string file = outPath + "/page_extents_out.svgz";
  globalCfg->set("collapsePageEnds", 0);
  scribbleDoc->newDocument();
  for(int ii = 1; ii < npages; ++ii)
    scribbleDoc->newPage();
  for(int ii = 0; ii < npages; ++ii) {
    Page* page = area->page(ii);
    PageProperties props = page->getProperties();
    props.yRuling = ii % 3 == 1 ? 55 : 35;
    page->setProperties(&props);
    if(ii % 7 == 6)
      continue;
    Dim lineY = 60 + 47*(ii % 9);
    SvgPath* line = new SvgPath(Path2D().addLine(Point(50, lineY), Point(300, lineY + 10.123)));
    line->setAttr<color_t>("stroke", Color::BLACK);
    line->setAttr<float>("stroke-width", 2);
    page->addStroke(new Element(line));
  }
  scribbleDoc->saveDocument(file.c_str());
  std::vector<Dim> bottoms, rulings;
  for(int ii = 0; ii < npages; ++ii) {
    Rect bbox = area->page(ii)->getBBox();
    bottoms.push_back(bbox.isValid() ? bbox.bottom : 0);
    rulings.push_back(area->page(ii)->yruling());
  }
  auto wantHeight = [&](int pagenum, Dim extraLines) {
    Dim ystep = rulings[pagenum];
    return std::min(area->page(pagenum)->height(), ystep*int(bottoms[pagenum]/ystep + 1) + extraLines*ystep);
  };
  auto loadedPages = [&]() {
    int count = 0;
    for(Page* page : scribbleDoc->document->pages) count += page->loadStatus != Page::NOT_LOADED;
    return count;
  };
  auto wrongHeights = [&](Dim extraLines) {
    int wrong = 0;
    for(int ii = 0; ii < npages; ++ii)
      wrong += !area->expandedPages.count(area->page(ii)->uid)
          && std::abs(area->pageLayoutHeight(area->page(ii)) - wantHeight(ii, extraLines)) > 0.01;
    return wrong;
  };
  // idle time, without waiting for it: one page per step and never more than one more loaded
  auto idle = [&]() {
    int steps = 0;
#if SUMI_HAS_PAGE_EXTENTS
    area->scheduleMeasure();
    int delay = 1;
    while(delay > 0 && ++steps < 10*npages) {
      area->lastActivity = 0;
      int loadedBefore = loadedPages();
      delay = area->measurePages();
      check(loadedPages() <= loadedBefore + (delay > 0 ? 0 : 3), "measuring leaves no page loaded");
    }
#endif
    return steps;
  };
  // from top to bottom in thirds of the view, as benchtest: how often a page other than the one leaving focus
  //  changed its height on the way
  auto scrollShifts = [&]() {
    int shifts = 0;
    for(int ii = 0; ii < 1000 && area->getCurrPageNum() < npages - 1; ++ii) {
      std::vector<Dim> before;
      for(Page* page : scribbleDoc->document->pages) before.push_back(area->pageLayoutHeight(page));
      std::unordered_set<unsigned int> expandedBefore = area->expandedPages;
      area->doPan(0, -200);
      for(int jj = 0; jj < npages; ++jj)
        shifts += !expandedBefore.count(area->page(jj)->uid) && before[jj] != area->pageLayoutHeight(area->page(jj));
    }
    return shifts;
  };
  auto reopen = [&]() {
    scribbleDoc->openDocument(file.c_str());
    area->zoomTo(1, 400, 300);
    area->gotoPage(0);
  };

  globalCfg->set("collapsePageEnds", 1);
  globalCfg->set("growExtraLines", 2.5f);
  // first open: nothing remembered yet, so pages are measured in idle time
  reopen();
  check(loadedPages() < npages/2 && wrongHeights(2.5) > npages/3, "(setup) a first open knows only the pages nearby");
  idle();
  check(wrongHeights(2.5) == 0, fstring("after measuring in idle time every height is right (%d wrong)", wrongHeights(2.5)));
  // second open
  reopen();
  check(loadedPages() < npages/4, fstring("reopening loads only the pages in view (%d loaded)", loadedPages()));
  check(wrongHeights(2.5) == 0, fstring("the whole layout is known on opening (%d wrong)", wrongHeights(2.5)));
  check(scrollShifts() == 0, "scrolling a remembered notebook never changes the layout");
  check(wrongHeights(2.5) == 0, "and the heights still are right with the pages loaded");

  // more lines kept below the writing: what is remembered still holds, the heights follow
  globalCfg->set("growExtraLines", 4.0f);
  reopen();
  check(loadedPages() < npages/4 && wrongHeights(4) == 0, "another growExtraLines needs no new measurements");
  globalCfg->set("growExtraLines", 2.5f);

  // an edit, saved: the changed page is remembered as it is now
  reopen();
  {
    Page* page = area->page(1);
    page->ensureLoaded(false);
    SvgPath* line = new SvgPath(Path2D().addLine(Point(50, 400), Point(300, 400)));
    line->setAttr<color_t>("stroke", Color::BLACK);
    line->setAttr<float>("stroke-width", 2);
    scribbleDoc->startAction(1);
    page->addStroke(new Element(line));
    scribbleDoc->endAction();
    bottoms[1] = page->getBBox().bottom;
  }
  scribbleDoc->saveDocument();
  reopen();
  check(loadedPages() < npages/4 && wrongHeights(2.5) == 0,
      fstring("an edited page is remembered as saved (%d wrong)", wrongHeights(2.5)));

  // a hidden layer's ink does not count, so nothing measured with it shown may be used
  scribbleDoc->openDocument(file.c_str());
  auto readFile = [](const std::string& path) {
    FileStream stream(path.c_str(), "rb");
    std::string text(stream.is_open() ? stream.size() : 0, '\0');
    if(!text.empty()) text.resize(stream.read(&text[0], text.size()));
    return text;
  };
  auto writeFile = [](const std::string& path, const std::string& text) {
    FileStream stream(path.c_str(), "wb");
    stream.write(text.data(), text.size());
  };
#if SUMI_HAS_PAGE_EXTENTS
  const std::string sidecar = PageExtentCache::sidecarPath(file);
  const std::string good = readFile(sidecar);
  check(good.size() > 100, "(setup) there is a sidecar");
  Page* unloaded = area->page(npages - 1);
  check(unloaded->loadStatus == Page::NOT_LOADED && unloaded->contentExtent(), "(setup) an unloaded page is known");
  scribbleDoc->document->layers.layers.front().hidden = true;
  check(!unloaded->contentExtent(), "measurements made with another set of hidden layers are not used");
  scribbleDoc->document->layers.layers.front().hidden = false;

  // damaged or stale: measured again, never believed.  Swapping two pages' lines keeps everything well formed
  scribbleDoc->newDocument();
  std::string swapped = good, digit = good;
  size_t line4 = 0;
  for(int ii = 0; ii < 6; ++ii) line4 = good.find('\n', line4) + 1;
  digit[good.find('\n', line4) - 1] ^= 1;
  size_t bottomAt = good.find(' ', good.find(' ', good.find(' ', line4) + 1) + 1) + 1;
  swapped[bottomAt + 3] = swapped[bottomAt + 3] == '7' ? '6' : '7';
  const std::pair<const char*, std::string> damaged[] = {{"a changed digit", digit}, {"a changed bottom", swapped},
      {"a cut off file", good.substr(0, good.size()/2)}, {"an empty file", ""}, {"no sidecar", "-"},
      {"another version", "pageextents 99" + good.substr(good.find('\n'))}};
  for(const auto& damage : damaged) {
    if(damage.second == "-") removeFile(sidecar);
    else writeFile(sidecar, damage.second);
    reopen();
    check(!area->page(npages - 1)->contentExtent(), std::string(damage.first) + " is not used");
    idle();
    check(wrongHeights(2.5) == 0, std::string(damage.first) + ": the heights are measured instead");
    scribbleDoc->newDocument();
    check(readFile(sidecar) == good, std::string(damage.first) + ": and remembered again");
  }
  // the document changed behind the app's back
  std::string document = readFile(file);
  writeFile(file, document + std::string("\0", 1));
  scribbleDoc->openDocument(file.c_str());
  check(area->numPages() != npages || !area->page(npages - 1)->contentExtent(), "a changed file does not use the cache");
  scribbleDoc->newDocument();
  writeFile(file, document);
  // a rename takes it along, a delete removes it
  removeFile(sidecar);
  writeFile(sidecar, good);
  UndoPersist::documentMoved(file, file + ".moved.svgz");
  check(!FSPath(sidecar).exists() && FSPath(PageExtentCache::sidecarPath(file + ".moved.svgz")).exists(),
      "a renamed document keeps what is remembered");
  UndoPersist::documentDeleted(file + ".moved.svgz");
  check(!FSPath(PageExtentCache::sidecarPath(file + ".moved.svgz")).exists(), "a deleted one does not");
#endif

  // pages first seen while zooming out in a pinch, not measured yet: whole then, and whole when it ends
  scribbleDoc->openDocument(file.c_str());
  {
    ScribbleInput* input = area->scribbleInput.get();
    const inputmode_t wasSingle = input->singleTouchMode, wasMulti = input->multiTouchMode;
    input->singleTouchMode = INPUTMODE_PAN;
    input->multiTouchMode = INPUTMODE_ZOOM;
    area->zoomTo(1, 400, 300);
    area->gotoPage(10);
    auto inView = [&](int pagenum) {
      Dim top = area->dimToScreen(area->getPageOrigin(pagenum)).y;
      return top < 600 && top + area->pageLayoutHeight(area->page(pagenum))*area->mScale > 0;
    };
    mtinput(INPUTEVENT_PRESS, 150, 300, INPUTEVENT_PRESS, 650, 300);
    std::vector<Dim> seen(npages, -1);
    int shrunk = 0, unmeasured = 0;
    auto look = [&]() {
      for(int ii = 0; ii < npages; ++ii) {
        if(!inView(ii)) continue;
        Dim height = area->pageLayoutHeight(area->page(ii));
        shrunk += height < seen[ii] - 1E-6;
        unmeasured += seen[ii] < 0 && height == area->page(ii)->height();
        seen[ii] = height;
      }
    };
    for(int half = 250; half >= 80; half -= 10) {
      mtinput(INPUTEVENT_MOVE, 400 - half, 300, INPUTEVENT_MOVE, 400 + half, 300);
      look();
    }
    mtinput(INPUTEVENT_RELEASE, 320, 300, INPUTEVENT_RELEASE, 480, 300);
    look();
    check(unmeasured > 1, "(setup) the pinch showed pages not measured yet");
    check(shrunk == 0, fstring("a page first shown by a pinch does not shrink (%d did)", shrunk));
    input->cancelAction();
    area->cancelScrolling();
    input->singleTouchMode = wasSingle;
    input->multiTouchMode = wasMulti;
  }

#if SUMI_HAS_PAGE_EXTENTS
  // the cue: on a collapsed page end only, and in the view only
  area->zoomTo(1, 400, 300);
  area->gotoPage(0);
  area->expandPage(0, false);
  auto drawPage = [&](int pagenum, int cue) {
    area->collapseCue = cue;
    Point origin = area->getPageOrigin(pagenum);
    // with the gap below, where the folded paper is
    Rect rect = Rect::ltwh(origin.x, origin.y, area->page(pagenum)->width(),
        area->pageLayoutHeight(area->page(pagenum)) + area->pageSpacing);
    Image image(int(rect.width()/2), int(rect.height()/2), Image::PNG);
    Painter painter(Painter::PAINT_SW, &image);
    painter.beginFrame();
    painter.scale(0.5, 0.5);
    painter.translate(-rect.left, -rect.top);
    area->drawImage(&painter, rect);
    painter.endFrame();
    return image;
  };
  auto drawThumb = [&](int pagenum, int cue) {
    area->collapseCue = cue;
    area->gotoPage(pagenum);
    area->expandedPages.erase(area->page(pagenum)->uid);
    area->shownPages.clear();
    area->updateCollapsedPages();
    Image image(120, 170, Image::PNG);
    area->drawThumbnail(&image);
    return image;
  };
  check(area->pageLayoutHeight(area->page(0)) == area->page(0)->height()
      && area->pageLayoutHeight(area->page(2)) < area->page(2)->height(), "(setup) a whole and a collapsed page");
  Image wholeNoCue = drawPage(0, ScribbleArea::CUE_NONE), collapsedNoCue = drawPage(2, ScribbleArea::CUE_NONE);
  for(int cue = ScribbleArea::CUE_STACK; cue <= ScribbleArea::CUE_BUTTON; ++cue) {
    check(drawPage(0, cue) == wholeNoCue, fstring("cue %d: a whole page shows none", cue));
    check(drawPage(2, cue) != collapsedNoCue, fstring("cue %d: a collapsed page shows it", cue));
    Image thumbNoCue = drawThumb(2, ScribbleArea::CUE_NONE);
    check(area->pageLayoutHeight(area->page(2)) < area->page(2)->height(), "(setup) the thumbnail's page is collapsed");
    check(drawThumb(2, cue) == thumbNoCue, fstring("cue %d: a thumbnail does not have it", cue));
    area->gotoPage(0);
    area->expandPage(0, false);
  }
  // a page unfolding: the first frame is the view as it was, the last one the expanded layout, and the layout
  //  itself (what a press uses) is the expanded one all along
  auto drawView = [&]() {
    Image image(400, 300, Image::PNG);
    Painter painter(Painter::PAINT_SW, &image);
    painter.beginFrame();
    painter.scale(0.5, 0.5);
    Rect view = area->screenToDim(Rect::ltwh(0, 0, 800, 600));
    painter.translate(-view.left, -view.top);
    area->drawImage(&painter, view);
    painter.endFrame();
    return image;
  };
  area->collapseCue = ScribbleArea::CUE_BUTTON;
  area->gotoPage(2);
  area->expandedPages.clear();
  area->shownPages.clear();
  area->updateCollapsedPages();
  Page* unfolding = area->page(2);
  const Dim foldedHeight = area->pageLayoutHeight(unfolding);
  check(foldedHeight < unfolding->height(), "(setup) the page to unfold is collapsed");
  Image folded = drawView();
  area->expandPage(2);
  check(area->pageLayoutHeight(unfolding) == unfolding->height(), "an unfolding page has its full layout at once");
  check(drawView() == folded, "the first frame of the unfolding is the view as it was");
  area->setExpandProgress(2, 0.3);
  const Dim early = area->pageDrawnHeight(unfolding);
  Image part = drawView();
  area->setExpandProgress(2, 0.6);
  check(early > foldedHeight && area->pageDrawnHeight(unfolding) > early, "the page unfolds over time");
  area->setExpandProgress(2, 1);
  Image unfolded = drawView();
  check(part != folded && part != unfolded, "a frame half way is neither the folded nor the unfolded view");
  area->stopExpandAnim();
  check(drawView() == unfolded, "the last frame of the unfolding is the expanded page");
  // scrolled away while it unfolds, the page collapses again: nothing of the animation is left on it
  area->expandedPages.clear();
  area->shownPages.clear();
  area->updateCollapsedPages(0);
  area->expandPage(2);
  check(area->pageDrawnHeight(unfolding) < area->pageLayoutHeight(unfolding), "(setup) the page unfolds again");
  area->gotoPage(area->numPages() - 1);
  area->updateCollapsedPages();
  check(area->pageLayoutHeight(unfolding) == foldedHeight && area->pageDrawnHeight(unfolding) == foldedHeight,
      "a page that collapses while it unfolds is drawn at its collapsed height");
  area->stopExpandAnim();
  area->collapseCue = ScribbleArea::CUE_STACK;
#endif

  scribbleDoc->newDocument();
  UndoPersist::documentDeleted(file);
  removeFile(file);
  removeDir(FSPath(UndoPersist::dir));
  UndoPersist::dir = wasDir;
  UndoPersist::enabled = wasEnabled;
  globalCfg->set("collapsePageEnds", wasCollapse ? 1 : 0);
  globalCfg->set("growExtraLines", wasExtraLines);
  globalCfg->set("undoPersistSteps", wasPersistSteps);
  sidebar->setOpen(sidebarWasOpen);
  area->widget = NULL;
  area->screenRect = wasScreenRect;
  scribbleDoc->newDocument();
  area->resetZoom();
  return nbad;
}

int ScribbleTest::currentPageTest()
{
  int nbad = 0;
  ScribbleArea* area = scribbleArea;
  const Rect wasScreenRect = area->screenRect;
  // landscape view, so at fit width a page is taller than the view and only two pages share it
  area->screenRect = Rect::ltwh(0, 0, 800, 600);
  for(ScribbleArea::viewmode_t mode : {ScribbleArea::VIEWMODE_VERT, ScribbleArea::VIEWMODE_HORZ}) {
    const bool horz = mode == ScribbleArea::VIEWMODE_HORZ;
    auto check = [&](bool ok, const char* what) {
      if(!ok) { ++nbad; printf("FAIL: current page (%s): %s\n", horz ? "horizontal" : "vertical", what); }
    };
    scribbleDoc->newDocument();
    scribbleDoc->newPage();
    scribbleDoc->newPage();
    // the view mode is read from the document's config (newDocument() starts a fresh one from the prefs)
    scribbleDoc->cfg->set("viewMode", int(mode));
    area->loadConfig(scribbleDoc->cfg);
    area->pageSizeChanged();
    check(area->viewMode == mode && (area->getPageOrigin(1).x > 0) == horz, "the layout under test is in use");
    Point center(area->getViewWidth()/2, area->getViewHeight()/2);
    area->zoomTo(area->fitWidthZoom(0), center.x, center.y);
    area->gotoPage(0);
    // the length of the view along the scroll direction, and the gap between pages, in screen px
    const Dim viewLength = horz ? area->getViewWidth() : area->getViewHeight();
    const Dim gap = area->pageSpacing*area->mScale;
    // scroll so the start of page `nextPage` is `screenPos` px into the view
    auto placeBoundary = [&](int nextPage, Dim screenPos) {
      Point onScreen = area->dimToScreen(area->getPageOrigin(nextPage));
      if(horz)
        area->doPan(screenPos - onScreen.x, 0);
      else
        area->doPan(0, screenPos - onScreen.y);
    };
    check(area->currPageNum == 0, "the first page is current at the start");
    // the page holding the middle of the view is current: 30% of the view on page 1 and 70% on page 2
    placeBoundary(1, 0.3*viewLength);
    check(area->currPageNum == 1, "the middle of the view is on the second page: the second is current");
    placeBoundary(1, 0.7*viewLength);
    check(area->currPageNum == 0, "the middle is on the first page again: the first is current");
    // the middle one px either side of the start of the second page (the gap above it belongs to page 1)
    placeBoundary(1, viewLength/2);
    check(area->currPageNum == 1, "the middle on the first px of the second page: the second is current");
    placeBoundary(1, viewLength/2 + 1);
    check(area->currPageNum == 0, "the middle in the last px of the gap: the first is current");
    // the middle in the middle of the gap, scrolled slowly through it in both directions: no flicker
    placeBoundary(1, viewLength/2 + gap/2);
    check(area->currPageNum == 0, "the middle in the gap keeps the page above");
    placeBoundary(1, 0.3*viewLength);
    placeBoundary(1, viewLength/2 + gap/2);
    check(area->currPageNum == 0, "...also when coming from the page below");
    // a sliver of the second page at the edge of the view does not make it current
    placeBoundary(1, 0.9*viewLength);
    check(area->currPageNum == 0, "a sliver of the next page at the far edge does not take over");
    // going to a page keeps it current even where the pan to it leaves a neighbour showing more: here
    //  page 2 ends 30% into the view and page 3 fills the rest
    Page* second = area->page(1);
    Dim endInPage = 0.3*viewLength/area->mScale;
    area->gotoPos(1, horz ? Point(second->width() - endInPage, 0) : Point(0, second->height() - endInPage), false);
    check(area->dominantPageNum() == 2, "(setup) the third page shows more");
    check(area->currPageNum == 1, "an explicit jump to a page makes it current");
    // a page made current by drawing on it keeps that through a pan that does not move the view...
    placeBoundary(1, 0.6*viewLength);
    check(area->currPageNum == 0, "the first page is current again after scrolling");
    area->setPageNum(1);
    area->pageSizeChanged();
    check(area->currPageNum == 1, "a page drawn on stays current while the view does not move");
    // ...and loses it as soon as the view does
    area->doPan(horz ? -3 : 0, horz ? 0 : -3);
    check(area->currPageNum == 0, "after the view moves the page at its middle is current again");
  }
  area->screenRect = wasScreenRect;
  scribbleDoc->newDocument();
  area->pageSizeChanged();
  area->resetZoom();
  return nbad;
}

// A zoom snap keeps the page the user is on - the one at the middle of the view when the gesture ends.  The
//  snap zooms about the gesture point, so with the fingers far from the middle a 7% fit snap used to carry
//  the middle across the next page boundary and the neighbour became current ("sent to another page").
//  And with the fingers past the last page, the snap looked up the ghost page, which has no Page: a crash
int ScribbleTest::fitSnapPageTest()
{
  int nbad = 0;
  ScribbleArea* area = scribbleArea;
  const Rect wasScreenRect = area->screenRect;
  const bool wasContinuous = ScribbleApp::cfg->Bool("continuousZoom");
  ScribbleApp::cfg->set("continuousZoom", false);
  area->screenRect = Rect::ltwh(0, 0, 1180, 760);
  for(ScribbleArea::viewmode_t mode : {ScribbleArea::VIEWMODE_VERT, ScribbleArea::VIEWMODE_HORZ}) {
    const bool horz = mode == ScribbleArea::VIEWMODE_HORZ;
    for(bool wheel : {false, true}) {
      auto check = [&](bool ok, const char* what) {
        if(!ok) {
          ++nbad;
          printf("FAIL: fit snap page (%s, %s): %s\n", horz ? "horizontal" : "vertical", wheel ? "wheel" : "pinch", what);
        }
      };
      scribbleDoc->newDocument();
      scribbleDoc->newPage();
      scribbleDoc->newPage();
      scribbleDoc->cfg->set("viewMode", int(mode));
      area->loadConfig(scribbleDoc->cfg);
      area->pageSizeChanged();
      Point center(area->getViewWidth()/2, area->getViewHeight()/2);
      const Dim viewLength = horz ? area->getViewWidth() : area->getViewHeight();
      // the fit along the scroll direction (fit height, vertically) is the one whose snap scrolls the most;
      //  the wheel only snaps to fit width
      Dim fitZoom = (horz || wheel) ? area->fitWidthZoom(0) : area->getViewHeight()/area->page(0)->height()/area->preScale;
      // the gesture ends 7% below the fit zoom, with the fingers near the far end of the view
      Point gesture = horz ? Point(viewLength - 10, center.y) : Point(center.x, viewLength - 10);
      auto snap = [&]() {
        if(wheel)
          area->wheelZoomFinish(gesture.x, gesture.y);
        else
          area->roundZoom(gesture.x, gesture.y);
      };
      auto placeBoundary = [&](int nextPage, Dim screenPos) {
        Point onScreen = area->dimToScreen(area->getPageOrigin(nextPage));
        area->doPan(horz ? screenPos - (onScreen.x) : 0, horz ? 0 : screenPos - onScreen.y);
      };
      area->zoomTo(fitZoom*0.93, center.x, center.y);
      area->gotoPage(0);
      // the middle of the view 12 px before the start of the second page: the first is current, the
      //  fingers are over the second
      placeBoundary(1, viewLength/2 + 12);
      check(area->currPageNum == 0 && area->dimToPageNum(area->screenToDim(gesture)) == 1,
          "(setup) the middle on the first page, the fingers on the second");
      check(!wheel || area->nearFitWidth(), "(setup) the wheel zoom is near fit width");
      snap();
      check(std::abs(area->mZoom - fitZoom) < 1e-9, "the zoom snapped to fit");
      check(area->currPageNum == 0, "the page at the middle when the gesture ended stays current");
      // ...by scrolling no further than needed: the middle is back on the first page's last pixel
      Point boundary = area->dimToScreen(area->getPageOrigin(1));
      Dim past = (horz ? boundary.x : boundary.y) - viewLength/2;
      check(past > 0 && past < 3, "the snap scrolls only as far as it has to");

      // the fingers past the last page, over the ghost page: the snap fits the last page, without a crash
      area->zoomTo(fitZoom*0.93, center.x, center.y);
      area->doPan(horz ? -1E6 : 0, horz ? 0 : -1E6);  // to the end of the document
      if(area->dimToPageNum(area->screenToDim(gesture)) == area->numPages()) {
        area->nearFitWidth();
        snap();
        check(std::abs(area->mZoom - fitZoom) < 1e-9, "a snap with the fingers past the last page fits the last");
        check(area->currPageNum == area->numPages() - 1, "...and the last page stays current");
      }
      else
        check(false, "(setup) the fingers past the last page");
    }
  }
  ScribbleApp::cfg->set("continuousZoom", wasContinuous);
  area->screenRect = wasScreenRect;
  scribbleDoc->newDocument();
  area->pageSizeChanged();
  area->resetZoom();
  return nbad;
}

// Typed numbers in a SpinBox (ugui widgets.cpp, SpinBox::updateValueFromText): 0 in every form must be taken -
//  clamped to the minimum when the minimum is above 0, not silently refused - along with negatives and decimals,
//  and text that is not a number must leave the value alone.  Needs only the theme, no document.
int ScribbleTest::spinBoxTest()
{
  int nbad = 0;
  auto checkSpin = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: spin box: %s\n", what); }
  };
  auto typeInto = [](SpinBox* spin, const char* text) {
    TextEdit* edit = static_cast<TextEdit*>(spin->selectFirst(".textbox"));
    edit->setText(text);
    return spin->updateValueFromText(edit->text().c_str());
  };
  auto shownText = [](SpinBox* spin) { return static_cast<TextEdit*>(spin->selectFirst(".textbox"))->text(); };

  SpinBox* spinZeroMin = createTextSpinBox(5, 1, 0, 100, "%.0f");
  checkSpin(typeInto(spinZeroMin, "0") && spinZeroMin->value() == 0, "typing 0 into a field whose minimum is 0 sets 0");
  checkSpin(shownText(spinZeroMin) == "0", "and the field shows 0");
  spinZeroMin->setValue(5);
  checkSpin(typeInto(spinZeroMin, "00") && spinZeroMin->value() == 0 && shownText(spinZeroMin) == "0",
      "00 is 0, shown as 0");
  spinZeroMin->setValue(5);
  checkSpin(typeInto(spinZeroMin, "-0") && spinZeroMin->value() == 0 && shownText(spinZeroMin) == "0",
      "-0 is 0, not a negative zero shown as -0");

  // a minimum above 0 (the pen width field): 0 is clamped to it rather than refused
  SpinBox* spinPositiveMin = createTextSpinBox(3, 0.01, 0.01, 200, "%.3g");
  checkSpin(typeInto(spinPositiveMin, "0") && std::abs(spinPositiveMin->value() - 0.01) < 1e-9,
      "typing 0 where the minimum is 0.01 gives the minimum, not the old value");
  checkSpin(shownText(spinPositiveMin) == "0.01", "and the field shows the clamped value");

  // decimals and negatives
  SpinBox* spinSigned = createTextSpinBox(1, 0.1, -50, 50, "%g");
  checkSpin(typeInto(spinSigned, ".5") && spinSigned->value() == 0.5, ".5 is 0.5");
  checkSpin(typeInto(spinSigned, "5.") && spinSigned->value() == 5, "5. is 5");
  checkSpin(typeInto(spinSigned, "0.25") && spinSigned->value() == 0.25, "0.25 is 0.25");
  checkSpin(typeInto(spinSigned, "-3.5") && spinSigned->value() == -3.5, "-3.5 is -3.5");
  checkSpin(typeInto(spinSigned, "0,5") && spinSigned->value() == 0.5, "a comma decimal separator is read as a point");
  checkSpin(typeInto(spinSigned, "-100") && spinSigned->value() == -50, "a value past the limit is clamped to it");

  // not a number: refused, value untouched
  spinSigned->setValue(7);
  checkSpin(!typeInto(spinSigned, "12abc") && spinSigned->value() == 7, "12abc is refused");
  checkSpin(!typeInto(spinSigned, "-") && spinSigned->value() == 7, "a lone minus is refused");
  checkSpin(!typeInto(spinSigned, "") && spinSigned->value() == 7, "empty text is refused");
  return nbad;
}

int ScribbleTest::arrowPopupTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what, const Point& pos) {
    if(!ok) { ++nbad; printf("FAIL: arrow popup: %s (selection popup at %.0f, %.0f)\n", what, pos.x, pos.y); }
  };
  ScribbleApp* app = scribbleDoc->app;
  MainWindow* win = ScribbleApp::win;
  SvgGui* gui = ScribbleApp::gui;
  if(!app || !win || !gui || !win->selWidthItem) {
    printf("arrow popup test skipped: no main window\n");
    return 0;
  }
  scribbleDoc->newDocument();
  scribbleMode->setMode(MODE_STROKE);
  ie(120, 160, 0, pen, press);  ie(300, 180, 0, pen);  ie(0, 0, 0, pen, release);
  scribbleMode->setMode(MODE_SELECTRECT);
  ie(100, 140, 0, pen, press);  ie(320, 200, 0, pen);  ie(0, 0, 0, pen, release);
  if(!scribbleArea->currSelection || scribbleArea->currSelection->count() != 1) {
    printf("FAIL: arrow popup: could not select a stroke\n");
    return nbad + 1;
  }
  Button* widthBtn = static_cast<Button*>(win->selWidthItem->selectFirst(".swatch-btn"));
  ArrowPopup* popup = static_cast<ArrowPopup*>(win->selWidthItem->selectFirst(".arrowpopup"));
  Rect screen = gui->getScreenRect();
  for(Dim fy : {0.03, 0.5, 0.97}) {
    for(Dim fx : {0.03, 0.5, 0.97}) {
      Point pos(screen.left + fx*screen.width(), screen.top + fy*screen.height());
      gui->closeMenus();
      Application::layoutAndDraw();
      app->showSelToolbar(pos);
      Application::layoutAndDraw();
      if(widthBtn->onClicked)
        widthBtn->onClicked();
      Application::layoutAndDraw();
      Application::layoutAndDraw();  // a second pass, as the next frame would
      check(popup->isVisible(), "the width popup opened", pos);
      Rect content = popup->selectFirst(".child-container")->node->bounds();
      Rect bg = popup->selectFirst(".arrowpopup-bg")->node->bounds();
      Rect bgPadded = Rect(bg).pad(1);
      if(!bgPadded.contains(content)) {
        printf("  content %.1f %.1f %.1f %.1f, background %.1f %.1f %.1f %.1f\n", content.left, content.top,
            content.right, content.bottom, bg.left, bg.top, bg.right, bg.bottom);
      }
      check(bgPadded.contains(content), "the content stays inside the background", pos);
    }
  }
  gui->closeMenus();
  scribbleDoc->clearSelection();
  return nbad;
}

// The library browser (TagDocList) is a modal window of its own sized once in setup(); SvgGui reports a
//  main window resize to every window as SCREEN_RESIZED, and the browser has to follow it
//  (docs/agent/document-library.md). Fails without the handler: the bounds stay at their opening size.
int ScribbleTest::libraryResizeTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: library resize: %s\n", what); }
  };
  SvgGui* gui = ScribbleApp::gui;
  if(!gui || !ScribbleApp::win) {
    printf("library resize test skipped: no main window\n");
    return 0;
  }
  const char* tmpEnv = getenv("TMPDIR");
  FSPath scratch(fstring("%s/write-libresize-%d/", tmpEnv && tmpEnv[0] ? tmpEnv : "/tmp", rand() % 1000000));
  if(!createPath(scratch))
    return nbad + 1;
  {
    TagDocList browser(scratch.c_str());
    browser.setWinBounds(Rect::wh(1280, 720));
    Rect smaller = Rect::wh(900, 600);
    browser.sdlUserEvent(gui, SvgGui::SCREEN_RESIZED, 0, &smaller);
    check(browser.winBounds().toSize() == smaller, "shrinking the window shrinks the browser");
    Rect larger = Rect::wh(1600, 900);
    browser.sdlUserEvent(gui, SvgGui::SCREEN_RESIZED, 0, &larger);
    check(browser.winBounds().toSize() == larger, "growing the window grows the browser");
  }
  removeDir(scratch);
  return nbad;
}

// Three ways the top tab bar fell out of step (docs/agent/top-tab-bar.md, "State"):
//  - topTabBar was applied only at startup and on Preferences OK, so a mode that changed any other way (on
//    iOS it starts at 0: no library yet, so no tabs) left the bar missing until Preferences was closed
//  - the library is cached between openings, and its bar deferred its rebuild by a timer even while the
//    window was closed; when the timer did not run, the library showed the tabs of its previous opening
//  - the library took the status bar inset only in setup(), so View > Status Bar there did nothing
int ScribbleTest::topBarStateTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: top bar state: %s\n", what); }
  };
  SvgGui* gui = ScribbleApp::gui;
  MainWindow* win = ScribbleApp::win;
  ScribbleApp* app = ScribbleApp::app;
  if(!gui || !win || !app || !win->topBar || !app->tabsEnabled()) {
    printf("top bar state test skipped: no main window or no tabs\n");
    return 0;
  }
  ScribbleConfig* cfg = ScribbleApp::cfg;
  // what the event loop would do meanwhile: the editor's bar applies a mode change from a 1 ms timer
  auto pumpUntil = [&](const std::function<bool()>& done) {
    Timestamp start = mSecSinceEpoch();
    while(!done() && mSecSinceEpoch() - start < 1000) {
      SDL_Delay(2);
      gui->processTimers();
    }
  };

  // the mode, changed behind Preferences' back
  const int savedMode = cfg->Int("topTabBar");
  const int otherMode = savedMode == TopBar::LIBRARY_AND_WRITING ? TopBar::OFF : TopBar::LIBRARY_AND_WRITING;
  cfg->set("topTabBar", otherMode);
  win->refreshUI(app->activeDoc(), UIState::Command);
  pumpUntil([&](){ return win->topBar->isVisible() == app->topBarInEditor(); });
  check(win->topBar->isVisible() == app->topBarInEditor(), "a mode changed without Preferences reaches the editor");
  cfg->set("topTabBar", savedMode);
  win->refreshUI(app->activeDoc(), UIState::Command);
  pumpUntil([&](){ return win->topBar->isVisible() == app->topBarInEditor(); });
  check(win->topBar->isVisible() == app->topBarInEditor(), "and back");

  const char* tmpEnv = getenv("TMPDIR");
  FSPath scratch(fstring("%s/write-topbarstate-%d/", tmpEnv && tmpEnv[0] ? tmpEnv : "/tmp", rand() % 1000000));
  if(!createPath(scratch))
    return nbad + 1;
  std::vector<EditorTab> savedTabs = app->tabs.tabs;
  TagDocList* savedList = app->tagDocList;
  const bool savedStatusBar = cfg->Bool("showStatusBar");
  {
    TagDocList browser(scratch.c_str());
    TopBar* bar = browser.libraryTopBar();
    app->tabs.tabs.clear();
    for(const char* name : {"one.svgz", "two.svgz", "three.svgz"}) {
      EditorTab tab;
      tab.path = FSPath(scratch.c_str(), name).c_str();
      app->tabs.tabs.push_back(tab);
    }
    // the first opening: never shown, so built at once
    browser.setup(win, false);
    if(app->topBarInLibrary()) {
      check(bar->tabCount() == 3, "fixture: the library's bar shows the three tabs");
      // what an opening and closing (execWindow) leaves behind: closed, but with its SvgGui
      gui->showWindow(&browser, win, true);
      gui->closeWindow(&browser);
      // a tab closed in the editor; nothing here pumps timers, as nothing did in a library opened from one
      app->tabs.tabs.pop_back();
      browser.setup(win, false);
      check(bar->tabCount() == 2, "the library's next opening shows the tabs as they are now");
    }

    // View > Status Bar pressed while the library is up (MainWindow::applyStatusBar -> orientationChanged)
    app->tagDocList = &browser;
    const Dim padBefore = bar->topPadding();
    cfg->set("showStatusBar", !savedStatusBar);
    win->applyStatusBar();
    check(ScribbleApp::topInset != padBefore, "fixture: the status bar changes the inset");
    check(bar->topPadding() == ScribbleApp::topInset, "the library takes the new inset at once");
    cfg->set("showStatusBar", savedStatusBar);
    win->applyStatusBar();
    app->tagDocList = savedList;
    gui->removeTimers(&browser, true);
  }
  app->tabs.tabs = savedTabs;
  win->refreshUI(app->activeDoc(), UIState::Command);
  removeDir(scratch);
  return nbad;
}

// A rename, move or delete in the library closes the documents it touches (ScribbleApp::closeDocs).  A
//  modified one used to be skipped, so its tab stayed open and wrote the old path again on the next save,
//  switch or quit (the deleted file came back, the renamed one reappeared).  Now it is saved, then closed.
int ScribbleTest::closeDocsTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: close docs: %s\n", what); }
  };
  ScribbleApp* app = ScribbleApp::app;
  if(!app->tabsEnabled())
    return 0;  // no tabs to leave behind
  std::string file = outPath + "/closedocs_out.svgz";
  removeFile(file.c_str());
  scribbleDoc->newDocument();
  check(scribbleDoc->saveDocument(file.c_str()), "fixture: saving");
  file = scribbleDoc->fileName();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  scribbleMode->setMode(MODE_STROKE);
  ie(120, 200, 0, pen, press);  ie(300, 200, 0, pen);  ie(0, 0, 0, pen, release);
  check(scribbleDoc->isModified(), "fixture: the stroke left the document modified");
  // the test's document stands in for one shown in a pane, with its tab (the app's own panes are left alone)
  std::vector<EditorTab> savedTabs = app->tabs.tabs;
  app->scribbleDocs.push_back(scribbleDoc);
  EditorTab tab;
  tab.path = file;
  tab.doc = scribbleDoc;
  app->tabs.tabs.push_back(tab);

  check(app->closeDocs(FSPath(file)), "closing succeeds");
  check(app->tabs.find(file) < 0, "the modified document's tab is closed");
  check(!scribbleDoc->fileName()[0], "its pane is left with an untitled document");
  app->scribbleDocs.erase(std::remove(app->scribbleDocs.begin(), app->scribbleDocs.end(), scribbleDoc),
      app->scribbleDocs.end());
  app->tabs.tabs = savedTabs;
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening it succeeds");
  int strokes = 0;
  if(!scribbleDoc->document->pages.empty()) {
    for(Element* element : scribbleDoc->document->pages[0]->children()) { (void)element; ++strokes; }
  }
  check(strokes > 0, "the stroke was saved before closing, so it goes with a rename");

  scribbleDoc->newDocument();
  removeFile(file.c_str());
  return nbad;
}

int ScribbleTest::pageTagTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: page tags: %s\n", what); }
  };
  ScribbleArea* area = scribbleArea;
  auto screenAt = [&](int pagenum, Point p) { return area->dimToScreen(area->getPageOrigin(pagenum) + p); };
  auto tagsOn = [&](int pagenum) { return area->page(pagenum)->pageTagIds.size(); };
  // every tag element must lie inside the page it is on, or no thumbnail shows it and the pulse misses it
  auto allTagsInside = [&]() {
    for(int pagenum = 0; pagenum < area->numPages(); ++pagenum) {
      Page* page = area->page(pagenum);
      for(Element* s : page->children()) {
        if(s->isPageTag() && !page->rect().contains(s->bbox()))
          return false;
      }
    }
    return true;
  };
  // pick up one tag and press/release with the pen at a point given in a page's coordinates
  auto placeAt = [&](int pagenum, Point p) {
    area->startTagPlacement({{"t1", "homework"}});
    Point pos = screenAt(pagenum, p);
    ie(pos.x, pos.y, 0, pen, press);  ie(0, 0, 0, pen, release);
  };

  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  area->gotoPage(0);
  Page* first = area->page(0);
  Page* last = area->page(1);

  placeAt(0, Point(first->width()/2, first->height() + area->pageSpacing/2));
  check(tagsOn(0) + tagsOn(1) == 1, "a press in the gap between pages places the tag");
  check(allTagsInside(), "a press in the gap between pages keeps the tag on a page");
  check(!area->placingTags(), "the tag is no longer on the pointer once placed");
  placeAt(0, Point(first->width() + 150, first->height()/2));
  check(allTagsInside(), "a press beside the page keeps the tag on it");
  placeAt(1, Point(last->width()/2, last->height() + 400));
  check(tagsOn(1) >= 1 && allTagsInside(), "a press below the last page puts the tag on the last page");

  // a pen had no preview, so the tag comes up selected, ready to be dragged into place
  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  const Dim prevZoom = area->getZoom();
  area->setZoom(0.35);  // both pages on screen, so the drag below can reach the second
  area->gotoPage(0);
  placeAt(0, Point(200, 200));
  check(area->currSelection && area->currSelection->count() == 1, "a pen placement leaves the tag selected");

  // dragging the selected tag onto the next page moves it there, and undo brings it back
  Point from = screenAt(0, Point(200, 200));
  Point to = screenAt(1, Point(200, 200));
  ie(from.x, from.y, 0, pen, press);  ie((from.x + to.x)/2, (from.y + to.y)/2, 0, pen);  ie(to.x, to.y, 0, pen);
  ie(0, 0, 0, pen, release);
  check(tagsOn(0) == 0 && tagsOn(1) == 1, "a tag dragged to the next page is counted there and not on the first");
  check(allTagsInside(), "a tag dragged to the next page lands inside it");
  scribbleDoc->clearSelection();
  scribbleDoc->doCommand(ID_UNDO);
  check(tagsOn(0) == 1 && tagsOn(1) == 0, "undoing the move puts the tag back on the first page");
  scribbleDoc->doCommand(ID_REDO);
  check(tagsOn(0) == 0 && tagsOn(1) == 1, "redoing the move puts it on the next page again");

  // a to-do tag: ticking its box keeps it on the page but takes the tag off the page, unticking puts it back
  scribbleDoc->newDocument();
  area->gotoPage(0);
  scribbleMode->setMode(MODE_STROKE);  // a tap on the box ticks it rather than drawing a dot
  area->startTagPlacement({{"t2", "chores"}}, true);
  Point placePos = screenAt(0, Point(300, 300));
  ie(placePos.x, placePos.y, 0, pen, press);  ie(0, 0, 0, pen, release);
  scribbleDoc->clearSelection();
  auto todoTag = [&]() -> Element* {
    for(Element* s : area->page(0)->children()) { if(s->isTodoTag()) return s; }
    return NULL;
  };
  auto elementCount = [&]() { size_t count = 0; for(Element* s : area->page(0)->children()) { (void)s; ++count; } return count; };
  auto tapTodoBox = [&]() {
    if(!todoTag())
      return;  // already reported
    Point boxPos = screenAt(0, todoTag()->todoBoxRect().center());
    ie(boxPos.x, boxPos.y, 0, pen, press);  ie(boxPos.x, boxPos.y, 0, pen, release);
  };
  check(todoTag() && !todoTag()->isTodoDone() && tagsOn(0) == 1, "an open to-do tag tags its page");
  tapTodoBox();
  check(todoTag() && todoTag()->isTodoDone(), "tapping the box ticks the to-do and leaves it on the page");
  check(tagsOn(0) == 0, "a ticked to-do no longer tags its page");
  check(elementCount() == 1, "tapping the box draws nothing");
  scribbleDoc->doCommand(ID_UNDO);
  check(todoTag() && !todoTag()->isTodoDone() && tagsOn(0) == 1, "undo unticks the to-do and tags the page again");
  scribbleDoc->doCommand(ID_REDO);
  check(todoTag() && todoTag()->isTodoDone() && tagsOn(0) == 0, "redo ticks it again");
  ScribbleDoc::renamePageTagElements(scribbleDoc->document, "t2", "errands");
  check(todoTag() && todoTag()->isTodoDone() && tagsOn(0) == 0, "renaming the tag keeps the to-do ticked");
  tapTodoBox();
  check(todoTag() && !todoTag()->isTodoDone() && tagsOn(0) == 1, "tapping a ticked box unticks it and tags the page");

  // tags still on the pointer belong to the notebook they were picked for
  area->startTagPlacement({{"t1", "homework"}});
  scribbleDoc->newDocument();
  check(!area->placingTags(), "opening another document drops tags still on the pointer");

  scribbleDoc->clearSelection();
  area->setZoom(prevZoom);
  return nbad;
}

int ScribbleTest::layerTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: layer: %s\n", what); }
  };
  auto drawStroke = [&](Dim y) {
    scribbleMode->setMode(MODE_STROKE);
    ie(120, y, 0, pen, press);  ie(300, y, 0, pen);  ie(0, 0, 0, pen, release);
  };
  auto elementAt = [&](int idx) -> Element* {
    int ii = 0;
    for(Element* s : scribbleArea->currPage->children()) { if(ii++ == idx) return s; }
    return NULL;
  };

  scribbleDoc->newDocument();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  const int base = scribbleDoc->currentLayer();
  check(scribbleDoc->layers().size() == 1, "a fresh document has exactly one layer");

  drawStroke(160);
  check(elementAt(0) && elementAt(0)->layer() == base, "a stroke lands on the current layer");

  int top = scribbleDoc->addLayer("Top");
  check(scribbleDoc->layers().size() == 2, "a layer was added");
  check(scribbleDoc->setCurrentLayer(top), "the new layer can be made current");
  drawStroke(360);
  check(elementAt(1) && elementAt(1)->layer() == top, "a stroke lands on the new current layer");
  // an image is added by the same route (Clipboard::paste -> Page::addStroke), which is what makes
  //  "new content goes on the current layer" one rule rather than one per creation site
  scribbleArea->insertImage(Image(8, 8));
  Element* img = NULL;
  for(Element* s : scribbleArea->currPage->children()) {
    if(s->node->type() == SvgNode::IMAGE) img = s;
  }
  check(img != NULL, "an image was inserted");
  check(img && img->layer() == top, "an inserted image lands on the current layer too");

  // Layers stack: a stroke drawn on the lower layer goes *under* what is already on the upper one,
  //  even though it was drawn later.  Without this a layer would be only a tag, and moving content
  //  between layers would not change what covers what.
  // insertImage() leaves the image selected, and a press inside a selection moves it rather than
  //  drawing - so the selection has to go before the next stroke
  scribbleDoc->clearSelection();
  check(scribbleDoc->setCurrentLayer(base), "back to the lower layer");
  drawStroke(260);
  check(elementAt(0) && elementAt(0)->layer() == base
      && elementAt(1) && elementAt(1)->layer() == base,
      "a stroke drawn later on the lower layer is placed under the upper layer's content");
  check(elementAt(2) && elementAt(2)->layer() == top, "...which is still above it");
  // undo has to take it back out again, or the rest of this test counts the wrong elements
  scribbleDoc->doUndoRedo(false);
  check(elementAt(1) && elementAt(1)->layer() == top, "undoing that stroke leaves the rest in order");

  // *** the requirement: a locked layer is immune to selection and to erasing from other layers ***
  // the pen has to be on another layer first - the current layer is editable even while locked
  check(scribbleDoc->setCurrentLayer(top), "the pen is on the upper layer");
  check(scribbleDoc->setLayerLocked(base, true), "locking the lower layer succeeds");
  scribbleDoc->doCommand(ID_SELALL);
  int nsel = scribbleArea->currSelection ? scribbleArea->currSelection->count() : 0;
  check(nsel == 2, "Select All skips the locked layer and takes only the two unlocked elements");
  scribbleDoc->clearSelection();

  // a rect selection dragged right over the locked stroke must not pick it up either
  scribbleMode->setMode(MODE_SELECTRECT);
  ie(100, 140, 0, pen, press);  ie(320, 180, 0, pen);  ie(0, 0, 0, pen, release);
  check(!scribbleArea->currSelection || scribbleArea->currSelection->count() == 0,
      "a rect selection over a locked stroke selects nothing");
  scribbleDoc->clearSelection();

  int nstrokes = scribbleArea->currPage->strokeCount();
  // the stroke eraser is a selection, so it is covered by the same gate...
  scribbleMode->setMode(MODE_ERASESTROKE);
  ie(120, 160, 0, pen, press);  ie(300, 160, 0, pen);  ie(0, 0, 0, pen, release);
  check(scribbleArea->currPage->strokeCount() == nstrokes,
      "the stroke eraser cannot erase a stroke on a locked layer");
  // ...the free eraser is not, and needs its own check, because it does not build a Selection
  scribbleMode->setMode(MODE_ERASEFREE);
  ie(120, 160, 0, pen, press);  ie(300, 160, 0, pen);  ie(0, 0, 0, pen, release);
  check(scribbleArea->currPage->strokeCount() == nstrokes,
      "the free eraser cannot erase a stroke on a locked layer");
  check(elementAt(0) && elementAt(0)->layer() == base,
      "...and the locked stroke is still there, on its own layer");

  // Picking the locked layer is how it is edited: once current, it is selectable like any other...
  check(scribbleDoc->setCurrentLayer(base), "a locked layer can be picked as the current layer");
  scribbleDoc->doCommand(ID_SELALL);
  nsel = scribbleArea->currSelection ? scribbleArea->currSelection->count() : 0;
  check(nsel == 3, "Select All on the locked current layer takes its stroke as well");
  // ...and leaving it puts its ink back out of reach, including anything that was selected
  check(scribbleDoc->setCurrentLayer(top), "picking another layer succeeds");
  check(!scribbleArea->currSelection || scribbleArea->currSelection->count() == 0,
      "leaving a locked layer lets go of the selection that held its ink");
  scribbleDoc->doCommand(ID_SELALL);
  nsel = scribbleArea->currSelection ? scribbleArea->currSelection->count() : 0;
  check(nsel == 2, "...and Select All skips it again");
  scribbleDoc->clearSelection();

  // locking the layer the pen is on leaves the pen there, still able to write
  check(scribbleDoc->setLayerLocked(top, true), "locking the current layer succeeds");
  check(scribbleDoc->currentLayer() == top, "locking the current layer does not move the pen");
  check(scribbleDoc->layers().isEditable(top), "...and the current layer stays editable");
  scribbleDoc->setLayerLocked(top, false);
  scribbleDoc->setLayerLocked(base, false);

  // Moving an element between layers is one undoable action, and it restacks.  A *second* element on
  //  the lower layer is what gives this check teeth: with only one, the element being restored is the
  //  last of its layer's run either way, so recomputing the insertion point from the layer table
  //  happens to land in the right place and an undo item that dropped the recorded sibling position
  //  would still pass.  Moving the *first* of two makes the two answers differ.
  scribbleDoc->setCurrentLayer(base);
  drawStroke(260);
  scribbleMode->setMode(MODE_SELECTRECT);
  ie(100, 140, 0, pen, press);  ie(320, 180, 0, pen);  ie(0, 0, 0, pen, release);
  check(scribbleArea->currSelection && scribbleArea->currSelection->count() == 1,
      "just the first lower-layer stroke is selected");
  size_t undoBefore = scribbleDoc->history->undoSteps();
  Element* lower = elementAt(0);
  check(elementAt(1) && elementAt(1)->layer() == base, "there is a second element on that layer");
  int nmoved = scribbleDoc->moveSelToLayer(top);
  check(nmoved == 1, "exactly the one element not already on the target layer moves");
  check(lower->layer() == top, "the moved element reports the new layer");
  check(scribbleDoc->history->undoSteps() == undoBefore + 1, "the move is a single undo step");
  scribbleDoc->clearSelection();
  scribbleDoc->doUndoRedo(false);
  check(lower->layer() == base, "undo restores the element's layer");
  // the z-order half: a layer change restacks, so undoing only the id would leave the element
  //  somewhere the user never put it
  check(elementAt(0) == lower, "undo restores the element's position in z-order too");
  // undo the extra stroke as well, so what follows counts the three elements it expects
  scribbleDoc->doUndoRedo(false);
  check(scribbleArea->currPage->strokeCount() == 3, "back to one element per layer plus the image");

  // a hidden layer is not drawn and not editable
  check(scribbleDoc->setLayerHidden(top, true), "hiding a layer succeeds");
  check(elementAt(1) && elementAt(1)->node->displayMode() == SvgNode::NoneMode,
      "an element on a hidden layer is not drawn");
  check(elementAt(0)->node->displayMode() != SvgNode::NoneMode,
      "...while one on a visible layer still is");
  scribbleDoc->doCommand(ID_SELALL);
  check(scribbleArea->currSelection && scribbleArea->currSelection->count() == 1,
      "Select All skips a hidden layer");
  scribbleDoc->clearSelection();
  scribbleDoc->setLayerHidden(top, false);
  check(elementAt(1) && elementAt(1)->node->displayMode() != SvgNode::NoneMode,
      "unhiding puts it back");

  // reordering the layers restacks the page without touching a single element's layer id
  int lowerLayer = elementAt(0)->layer();
  check(scribbleDoc->moveLayer(1, 0), "moving the top layer to the bottom succeeds");
  check(elementAt(0)->layer() != lowerLayer,
      "the element that was at the bottom is no longer first after a reorder");
  check(scribbleDoc->layers().zIndexOf(lowerLayer) == 1, "...because its layer moved, not its id");
  scribbleDoc->moveLayer(1, 0);  // put it back

  // save and reload: the table rides the document config, the ids ride the elements.  The pen goes to
  //  the other layer first, since the current layer is editable even while locked.
  scribbleDoc->setCurrentLayer(base);
  scribbleDoc->setLayerLocked(top, true);
  scribbleDoc->setLayerName(top, "Ink, notes; 100%");
  LayerList saved = scribbleDoc->layers();
  std::string file = outPath + "/layer_roundtrip_out.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving the document should succeed");
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading should succeed");
  removeFile(file.c_str());

  check(scribbleDoc->layers() == saved, "the whole layer table survives save/reload");
  check(scribbleDoc->layers().isLocked(top), "the locked flag survives save/reload");
  check(scribbleDoc->layers().find(top)
      && scribbleDoc->layers().find(top)->name == "Ink, notes; 100%",
      "a name with the serializer's separators in it survives save/reload");
  check(elementAt(0) && elementAt(0)->layer() == base, "an element keeps its layer across a reload");
  check(elementAt(1) && elementAt(1)->layer() == top, "...and so does one on the other layer");
  // and the lock still bites after a reload, which is the point of saving it at all
  scribbleDoc->doCommand(ID_SELALL);
  check(scribbleArea->currSelection && scribbleArea->currSelection->count() == 1,
      "a layer locked before saving is still locked after reloading");
  scribbleDoc->clearSelection();

  // A document written before layers existed has no table and no __layer attributes; it must read
  //  back as one unlocked layer holding everything, with nothing to migrate.
  {
    Page* page = scribbleArea->currPage;
    LayerList none;
    scribbleDoc->document->layers = none;
    check(page->isEditable(elementAt(0)), "an element on an unknown layer is still editable");
    check(page->isEditable(elementAt(1)), "...whichever unknown layer it is on");
  }

  // the sync wire format: undo items *are* the sync protocol, so the item has to parse back
  {
    scribbleDoc->newDocument();
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    drawStroke(160);
    Element* s = elementAt(0);
    s->uuid = 12345;
    MemStream strm;
    StrokeLayerItem item(s, scribbleArea->currPage, 7);
    item.serialize(strm);
    std::string wire(strm.data(), strm.size());
    pugi::xml_document wiredoc;
    check(wiredoc.load_buffer(wire.data(), wire.size()),
        "the serialized layer item is well-formed XML");
    pugi::xml_node n = wiredoc.child("layerchanged");
    check(!n.empty(), "the item serializes as <layerchanged>");
    check(n.attribute("strokeuuid").as_ullong() == 12345, "the wire format carries the stroke uuid");
    // serialize() reports the element's *current* layer, which is what a peer has to apply
    check(n.attribute("layer").as_int(-1) == s->layer(), "the wire format carries the layer");
  }
  // a DRAW_UNDER marker goes above a scanned image on its layer, below the ink: put under the (opaque)
  //  image it would be invisible
  {
    scribbleDoc->newDocument();
    Page* page = scribbleArea->currPage;
    Element* scan = new Element(new SvgImage(Image(8, 8), Rect::ltwh(0, 0, 200, 200)));
    page->addStroke(scan);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    drawStroke(160);
    Element* ink = elementAt(1);
    Element* under = page->layerFirstElement(scribbleDoc->currentLayer());
    check(ink && under == ink, "a marker goes between the scan and the ink on its layer");
    check(under != scan, "a marker is never put under an image");
  }
  return nbad;
}

// A marker multiplies, so dark text under it - a scan or an imported PDF page - stays dark, as under a
//  real highlighter; drawn source-over, it tinted the text the marker's color.  Rendered with the software
//  painter (thumbnails, page images and the wasm build), so the GL blend is not covered here.
int ScribbleTest::markerBlendTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: marker blend: %s\n", what); }
  };

  scribbleDoc->newDocument();
  Page* page = scribbleArea->currPage;
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color(255, 64, 224, 165), 30,
      ScribblePen::TIP_CHISEL | ScribblePen::DRAW_UNDER));
  ie(120, 160, 0, pen, press);  ie(400, 160, 0, pen);  ie(0, 0, 0, pen, release);
  Element* marker = NULL;
  for(Element* s : page->children()) { marker = s; }
  check(marker != NULL, "a marker stroke was drawn");
  if(!marker)
    return nbad;
  const SvgAttr* compOp = marker->node->getAttr("comp-op");
  check(compOp && compOp->intVal() == Painter::CompOp_Multiply, "a marker stroke is written with comp-op multiply");

  // black "text" under the left half of the stroke, as an image element (a scan), white paper under the rest
  Rect box = marker->bbox();
  Image black(4, 4);
  for(int ii = 0; ii < 16; ++ii)
    black.pixels()[ii] = 0xFF000000;
  page->addStroke(new Element(new SvgImage(std::move(black),
      Rect::ltrb(box.left - 10, box.top - 10, box.center().x, box.bottom + 10))), marker);

  // one image pixel per page unit, so page coordinates are pixel coordinates
  auto sample = [&](Dim x, Dim y) {
    Image image = ScribbleDoc::renderPageThumbnail(page, int(page->width()));
    const unsigned char* px = image.constBytes() + (size_t(y)*image.width + size_t(x))*4;
    return Color(px[0], px[1], px[2], px[3]);
  };
  Point onText(box.left + box.width()/4, box.center().y), onPaper(box.right - box.width()/4, box.center().y);
  auto isDark = [](Color c) { return c.red() + c.green() + c.blue() < 3*24; };
  Color text = sample(onText.x, onText.y), paper = sample(onPaper.x, onPaper.y);
  check(isDark(text), "dark text under a marker stays dark");
  check(paper.green() < 200 && paper.red() > 200, "the marker still colors the paper around the text");

  // a marker from before comp-op was written: the chisel class and translucency make it a marker
  marker->node->removeAttr("comp-op");
  marker->node->invalidate(false);
  check(isDark(sample(onText.x, onText.y)), "a marker saved without comp-op multiplies too");
  marker->node->setAttr<int>("comp-op", Painter::CompOp_Multiply);

  // on dark paper multiply would hide the marker; it is screened instead, so it lightens the paper
  PageProperties props = page->props;
  props.color = Color(32, 32, 32);
  page->setProperties(&props);
  Color dark = sample(onPaper.x, onPaper.y);
  check(dark.red() > 32 + 64, "a marker on dark paper is not hidden");
  return nbad;
}

// A highlighter stays a highlighter whatever its color (docs/agent/highlighter.md): Change Color on a
//  selected marker stroke used to write the swatch's opaque alpha into fill-opacity, so it came out solid.
//  Its translucency is now the highlighterOpacity preference, applied when drawing.
int ScribbleTest::highlighterTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: highlighter: %s\n", what); }
  };
  float savedOpacity = Element::HIGHLIGHTER_OPACITY;
  Element::HIGHLIGHTER_OPACITY = 0.65f;

  scribbleDoc->newDocument();
  Page* page = scribbleArea->currPage;
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color(255, 64, 224, 165), 30,
      ScribblePen::TIP_CHISEL | ScribblePen::DRAW_UNDER));
  ie(120, 160, 0, pen, press);  ie(400, 160, 0, pen);  ie(0, 0, 0, pen, release);
  auto onlyStroke = [&]() {
    Element* last = NULL;
    for(Element* s : page->children()) { last = s; }
    return last;
  };
  Element* marker = onlyStroke();
  check(marker != NULL, "a marker stroke was drawn");
  if(!marker) {
    Element::HIGHLIGHTER_OPACITY = savedOpacity;
    return nbad;
  }
  check(marker->node->hasClass(Element::HIGHLIGHTER_CLASS), "a marker stroke carries the highlighter class");
  check(Element::isHighlighter(marker->node), "a marker stroke is a highlighter");
  check(std::abs(marker->node->getFloatAttr("fill-opacity", 1) - 0.65f) < 0.01f,
      "the file keeps the opacity it was drawn at, for other viewers");

  Color drawnColor = marker->node->getColorAttr("fill").opaque();  // the theme may have snapped the pen
  Rect box = marker->bbox();
  Point onPaper(box.center().x, box.center().y);
  auto sample = [&]() {
    Image image = ScribbleDoc::renderPageThumbnail(page, int(page->width()));
    const unsigned char* px = image.constBytes() + (size_t(onPaper.y)*image.width + size_t(onPaper.x))*4;
    return Color(px[0], px[1], px[2], px[3]);
  };

  // recolor through the selection, as the selection menu's Change Color does, with an opaque ink color
  scribbleDoc->doCommand(ID_SELALL);
  check(scribbleArea->currSelection && scribbleArea->currSelection->count() == 1, "the marker is selected");
  size_t stepsBefore = scribbleDoc->history->undoSteps();
  scribbleArea->setStrokeProperties(StrokeProperties(Color(0, 0, 255), -1), true);
  scribbleDoc->clearSelection();
  scribbleMode->setMode(MODE_STROKE);
  marker = onlyStroke();
  check(scribbleDoc->history->undoSteps() == stepsBefore + 1, "a recolor is one undo step");
  check(marker && Element::isHighlighter(marker->node), "a recolored marker is still a highlighter");
  check(marker && marker->node->getFloatAttr("fill-opacity", 1) < 1, "a recolor keeps the fallback opacity");
  check(marker && marker->node->getColorAttr("fill").opaque() == Color(0, 0, 255), "a recolor takes the color");
  // blue multiplied over white paper: opaque leaves no red at all, 65% leaves about a third
  Color recolored = sample();
  check(recolored.red() > 60 && recolored.blue() > 200, "a recolored marker is drawn translucent");

  // the opacity is the preference's, applied when drawing: nothing in the file changes
  Element::HIGHLIGHTER_OPACITY = 0.95f;
  marker->node->invalidate(false);
  Color strong = sample();
  check(strong.red() < recolored.red() - 30, "a higher highlighter opacity draws the stroke stronger");

  // a marker an older version had already made opaque by a recolor (comp-op multiply, fill-opacity 1) and
  //  one from before comp-op (chisel + translucent) both draw at the preference too
  Element::HIGHLIGHTER_OPACITY = 0.65f;
  marker->node->removeClass(Element::HIGHLIGHTER_CLASS);
  marker->node->setAttr<float>("fill-opacity", 1);
  marker->node->invalidate(false);
  check(sample().red() > 60, "a marker made opaque by an old recolor is drawn translucent again");
  marker->node->removeAttr("comp-op");
  marker->node->setAttr<float>("fill-opacity", 0.4f);
  marker->node->invalidate(false);
  check(Element::isLegacyMarker(marker->node) && std::abs(int(sample().red()) - int(recolored.red())) < 12,
      "a pre-multiply marker is drawn at the preference, not its stored alpha");

  // undo puts the old color back, still a highlighter
  marker->node->setAttr<int>("comp-op", Painter::CompOp_Multiply);
  marker->node->addClass(Element::HIGHLIGHTER_CLASS);
  scribbleDoc->doUndoRedo(false);
  marker = onlyStroke();
  check(marker && marker->node->getColorAttr("fill").opaque() == drawnColor, "undo restores the color");
  check(marker && Element::isHighlighter(marker->node), "undo leaves a highlighter");

  Element::HIGHLIGHTER_OPACITY = savedOpacity;
  return nbad;
}

// The layer table and the theme as undo steps and on the sync wire.  Undo items *are* the sync
//  protocol, so each edit is checked three ways: it is one undo step, undo and redo restore it, and
//  what it serializes reproduces the edit when fed back through ScribbleSync::processItem() - the
//  path a peer's client runs - after the edit has been undone locally.
int ScribbleTest::docStateSyncTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: doc state sync: %s\n", what); }
  };
  auto drawStroke = [&](Dim y) {
    scribbleMode->setMode(MODE_STROKE);
    ie(120, y, 0, pen, press);  ie(300, y, 0, pen);  ie(0, 0, 0, pen, release);
  };
  auto elementAt = [&](int idx) -> Element* {
    int ii = 0;
    for(Element* s : scribbleArea->currPage->children()) { if(ii++ == idx) return s; }
    return NULL;
  };
  auto steps = [&]() { return scribbleDoc->history->undoSteps(); };
  auto undo = [&]() { scribbleDoc->doUndoRedo(false); };
  auto redo = [&]() { scribbleDoc->doUndoRedo(true); };

  scribbleDoc->newDocument();
  // after newDocument(), which replaces the Document this refers into
  const LayerList& layers = scribbleDoc->layers();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  const int base = scribbleDoc->currentLayer();
  drawStroke(160);

  // --- every table edit is one undo step, and undo/redo restore it ---
  size_t before = steps();
  int top = scribbleDoc->addLayer("Top");
  check(steps() == before + 1, "adding a layer is one undo step");
  undo();
  check(!layers.find(top), "undo removes an added layer");
  redo();
  check(layers.find(top) && layers.find(top)->name == "Top", "redo restores it, with the same id");
  scribbleDoc->setCurrentLayer(top);
  drawStroke(360);
  Element* onTop = elementAt(1);
  check(onTop && onTop->layer() == top, "a stroke is on the new layer");
  scribbleDoc->setCurrentLayer(base);

  before = steps();
  check(scribbleDoc->setLayerName(top, "Renamed"), "renaming succeeds");
  check(steps() == before + 1, "a rename is one undo step");
  check(!scribbleDoc->setLayerName(top, "Renamed") && steps() == before + 1,
      "renaming to the same name is refused and adds no step");
  undo();
  check(layers.find(top)->name == "Top", "undo restores the old name");
  redo();
  check(layers.find(top)->name == "Renamed", "redo renames again");

  scribbleDoc->setLayerLocked(top, true);
  undo();
  check(!layers.isLocked(top), "undo unlocks");
  redo();
  check(layers.isLocked(top), "redo locks again");
  undo();

  scribbleDoc->setLayerHidden(top, true);
  check(onTop->node->displayMode() == SvgNode::NoneMode, "hiding hides the layer's stroke");
  undo();
  check(!layers.isHidden(top) && onTop->node->displayMode() != SvgNode::NoneMode,
      "undo unhides the layer, and its stroke is drawn again");

  scribbleDoc->moveLayer(1, 0);
  check(elementAt(0) == onTop, "moving the layer to the bottom restacks its stroke");
  undo();
  check(elementAt(1) == onTop && layers.zIndexOf(top) == 1, "undo puts the layer and its stroke back on top");

  // Removal moves the layer's content to another layer and removes the entry, as one step; undo has
  //  to bring back the layer *before* the elements are moved back onto it
  before = steps();
  check(scribbleDoc->removeLayer(top), "removing a layer with content succeeds");
  check(steps() == before + 1, "removing a layer, content and all, is one undo step");
  check(!layers.find(top) && onTop->layer() == base, "its content moved to the remaining layer");
  undo();
  check(layers.find(top) && onTop->layer() == top, "undo restores the layer and its content's layer");
  check(layers.zIndexOf(top) == 1 && elementAt(1) == onTop, "...in the same place in the stack");

  // --- the receive path: what an edit serializes, applied as a peer would apply it ---
  std::unique_ptr<ScribbleSync> sync(new ScribbleSync(scribbleDoc));
  auto receive = [&](const std::string& wire) {
    std::string xml = "<undo uuid='77' user='peer'>" + wire + "</undo>";
    pugi::xml_document doc;
    if(!doc.load_buffer(xml.data(), xml.size())) return false;
    pugi::xml_node item = doc.child("undo").first_child();
    sync->processItem(item);
    return true;
  };
  auto layerWire = [&](int id) {
    MemStream strm;
    LayerTableItem(scribbleDoc, id).serialize(strm);  // reports the live state, as sendHist relies on
    return std::string(strm.data(), strm.size());
  };

  // a name with every XML-significant character, since it is user text on the wire
  const char* odd = "Peer & 'quoted' <name>";
  scribbleDoc->setLayerName(top, odd);
  scribbleDoc->setLayerLocked(top, true);
  std::string wire = layerWire(top);
  undo();  undo();
  check(layers.find(top)->name == "Renamed" && !layers.isLocked(top), "the local edits are undone");
  before = steps();
  check(receive(wire), "a layer table item is well-formed XML");
  check(layers.find(top) && layers.find(top)->name == odd, "a received rename applies, escaping and all");
  check(layers.isLocked(top), "a received lock applies");
  check(steps() == before, "a received edit is not added to the local undo history");
  scribbleDoc->setLayerLocked(top, false);

  // a peer's new layer arrives at the same place in the stack; its removal takes it away again
  int added = scribbleDoc->addLayer("Peer layer", 0);  // directly above the bottom layer
  wire = layerWire(added);
  undo();
  check(!layers.find(added), "the local add is undone");
  receive(wire);
  check(layers.find(added) && layers.zIndexOf(added) == 1, "a received layer lands at the same z position");
  scribbleDoc->removeLayer(added);
  wire = layerWire(added);
  undo();
  receive(wire);
  check(!layers.find(added), "a received removal removes the layer");

  // A peer hiding the layer our pen is on moves the pen: new ink has to land somewhere visible.  Our
  //  current layer is otherwise not part of the wire format.
  scribbleDoc->setCurrentLayer(top);
  scribbleDoc->setLayerHidden(top, true);
  wire = layerWire(top);
  undo();
  scribbleDoc->setCurrentLayer(top);
  receive(wire);
  check(layers.isHidden(top) && scribbleDoc->currentLayer() != top,
      "a peer hiding our current layer moves the pen off it");

  // A stroke a peer draws on a layer we have hidden must arrive hidden.  Visibility is otherwise only
  //  applied when the table changes or a page loads, so it used to arrive drawn.
  scribbleDoc->setLayerHidden(top, false);
  scribbleDoc->setCurrentLayer(top);
  drawStroke(460);
  Element* peerStroke = elementAt(2);
  MemStream strokeStrm;
  StrokeAddedItem(peerStroke, scribbleArea->currPage, NULL).serialize(strokeStrm);
  std::string strokeWire(strokeStrm.data(), strokeStrm.size());
  undo();  // the stroke, which the peer now "draws"
  scribbleDoc->setCurrentLayer(base);
  scribbleDoc->setLayerHidden(top, true);
  int nbefore = scribbleArea->currPage->strokeCount();
  receive(strokeWire);
  Element* arrived = scribbleArea->currPage->strokeCount() == nbefore + 1 ? elementAt(2) : NULL;
  check(arrived && arrived->layer() == top, "the peer's stroke arrives on the peer's layer");
  check(arrived && arrived->node->displayMode() == SvgNode::NoneMode,
      "a peer's stroke on a layer we have hidden arrives hidden");
  undo();  // our hide

  // --- the joiner snapshot: the whole table, keeping the joiner's own current layer ---
  {
    LayerList table;
    table.setName(table.layers[0].id, "Snap base");
    int locked = table.addLayer("Snap locked");
    table.setLocked(locked, true);
    table.addLayer("Snap top");
    XmlStreamWriter xmlwriter;
    xmlwriter.writeStartElement("layersnapshot");
    xmlwriter.writeAttribute("table", table.serialize());
    xmlwriter.writeEndElement();
    MemStream strm;
    xmlwriter.save(strm);
    receive(std::string(strm.data(), strm.size()));
    check(layers.serialize() == table.serialize(), "a received snapshot replaces the whole table");
    check(layers.isEditable(scribbleDoc->currentLayer()), "...and leaves the pen on a layer that takes ink");
  }

  // --- the theme ---
  PaletteRecipe themeA;
  themeA.gen = "cusp-walk-1";
  themeA.seedHue = 200;
  PaletteRecipe themeB = themeA;
  themeB.seedHue = 40;
  scribbleDoc->setTheme(themeA, true, false);
  Color inkA = scribbleDoc->palette().families[2].base;
  before = steps();
  scribbleDoc->setTheme(themeB, true, false);
  Color inkB = scribbleDoc->palette().families[2].base;
  check(!(inkA == inkB), "the two themes differ");
  check(steps() == before + 1, "a theme change is one undo step, pages and all");
  MemStream themeStrm;
  ThemeChangedItem(scribbleDoc).serialize(themeStrm);
  undo();
  check(scribbleDoc->palette().families[2].base == inkA, "undo of a theme change restores the recipe");
  check(scribbleArea->currPage->props.color == scribbleDoc->palette().paper,
      "...and the paper with it, in the same step");
  receive(std::string(themeStrm.data(), themeStrm.size()));
  check(scribbleDoc->palette().families[2].base == inkB, "a received theme applies the peer's recipe exactly");
  check(steps() == before, "...without adding to the local undo history");

  sync.reset();
  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::restyleTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: restyle: %s\n", what); }
  };

  scribbleDoc->newDocument();
  PaletteRecipe themeA;
  themeA.gen = "cusp-walk-1";
  themeA.seedHue = 200;
  scribbleDoc->setTheme(themeA, true, false);

  // one stroke in a palette color, one in a color the palette cannot produce
  Palette palA = scribbleDoc->palette();
  check(palA.families.size() >= 3, "the theme should have families to draw with");
  Color inkA = palA.families[2].base;
  const Color offPalette(0x12, 0x34, 0x56);

  // Four strokes, one per behaviour the mapping has to get right: a family base, a *dark variant*
  //  (which must not collapse to the base), the *neutral* (which must stay neutral rather than being
  //  mapped by ordinal like a family), and an off-palette color (which must not move at all).
  Color darkA = palA.families[2].dark;
  Color neutralA = palA.neutral;
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(inkA, 2, ScribblePen::TIP_ROUND));
  ie(120, 160, 0, pen, press);  ie(200, 200, 0, pen);  ie(0, 0, 0, pen, release);
  scribbleDoc->app->setPen(ScribblePen(offPalette, 2, ScribblePen::TIP_ROUND));
  ie(120, 260, 0, pen, press);  ie(200, 300, 0, pen);  ie(0, 0, 0, pen, release);
  scribbleDoc->app->setPen(ScribblePen(darkA, 2, ScribblePen::TIP_ROUND));
  ie(120, 360, 0, pen, press);  ie(200, 400, 0, pen);  ie(0, 0, 0, pen, release);
  scribbleDoc->app->setPen(ScribblePen(neutralA, 2, ScribblePen::TIP_ROUND));
  ie(120, 460, 0, pen, press);  ie(200, 500, 0, pen);  ie(0, 0, 0, pen, release);

  Page* page = scribbleArea->currPage;
  check(page->strokeCount() == 4, "four strokes should have been drawn");
  if(page->strokeCount() != 4)
    return nbad;
  auto colorAt = [&](int idx) {
    int ii = 0;
    for(Element* s : page->children()) { if(ii++ == idx) return s->getProperties().color; }
    return Color(Color::INVALID_COLOR);
  };
  check(colorAt(0) == inkA, "the first stroke should be the theme's ink");
  check(colorAt(1) == offPalette, "the second stroke should be the off-palette color");

  size_t undoBefore = scribbleDoc->history->undoSteps();

  PaletteRecipe themeB = themeA;
  themeB.seedHue = 40;
  int nchanged = scribbleDoc->restyleToTheme(themeB, true, false);

  const Palette& palB = scribbleDoc->palette();
  // base and dark move; the neutral is unchanged by definition, so it is not counted
  check(nchanged == 2, "exactly the two non-neutral palette strokes should have been restyled");

  Color expected;
  check(palB.mapFrom(palA, inkA, &expected), "the old ink should map into theme B");
  check(colorAt(0) == expected, "the themed stroke takes theme B's matching color");
  check(!(colorAt(0) == inkA), "...and is actually different from what it was");

  // The off-palette stroke is untouched.  This is the half that protects imported PDFs and deliberate
  //  custom colors, and the one a careless "recolor everything" would break.
  check(colorAt(1) == offPalette, "an off-palette stroke must not be touched by a restyle");

  // A dark variant must land on theme B's *dark*, not on its base - otherwise every emphasis stroke
  //  in the document silently flattens into ordinary ink.
  int famB = -2, varB = -2;
  check(palB.indexOf(colorAt(2), &famB, &varB), "the restyled dark stroke is still a palette color");
  check(varB == PALETTE_DARK, "a dark variant must restyle to a dark variant, not to the base");

  // The neutral is exempt from the walk in both palettes, so mapping it by ordinal like a family
  //  would turn black-on-white into a colored ink - the one thing a neutral exists to prevent.
  check(colorAt(3) == palB.neutral, "the neutral maps to the neutral");
  check(colorAt(3) == neutralA, "...which for light paper means black stays black");

  // one action, so one Ctrl+Z puts every stroke back
  check(scribbleDoc->history->undoSteps() == undoBefore + 1,
      "a restyle is a single undo step, however many strokes it moved");
  scribbleDoc->doUndoRedo(false);
  check(colorAt(0) == inkA, "undoing a restyle restores the original ink");
  check(colorAt(1) == offPalette, "undo leaves the untouched stroke untouched");
  check(colorAt(2) == darkA, "undo restores the dark variant too");
  // ...and the recipe with them (ThemeChangedItem).  Without it the document is left holding theme B's
  //  recipe and theme A's ink, and the next restyle finds nothing it recognises.  Compared through the
  //  generated palette rather than the recipe, since the recipe is read back through float.
  check(scribbleDoc->palette().families[2].base == inkA, "undoing a restyle restores the theme's recipe too");

  // COLORS_SPEC.md §10.1: inverting a themed document mirrors its paper rather than XOR-ing to a
  //  negative, so inverting twice must land exactly back where it started - ink, paper and all.
  //  A lossy mirror would be invisible until someone toggled it twice and found their colors drifted.
  {
    // no setTheme(themeA) here: the undo above has to have left the document on theme A by itself,
    //  and the restyles below find nothing to map if it did not
    PaletteRecipe lightA = scribbleDoc->cfg->themeRecipe();
    Color inkBefore = colorAt(0), offBefore = colorAt(1), paperBefore = scribbleDoc->palette().paper;

    PaletteRecipe dark = lightA;
    dark.paperL = 1 - dark.paperL;
    scribbleDoc->restyleToTheme(dark, true, false);
    check(scribbleDoc->palette().isDarkPaper(), "mirroring the paper gives a dark-paper theme");
    check(!(colorAt(0) == inkBefore), "the ink actually changes on the dark theme");

    PaletteRecipe back = scribbleDoc->cfg->themeRecipe();
    back.paperL = 1 - back.paperL;
    scribbleDoc->restyleToTheme(back, true, false);
    check(colorAt(0) == inkBefore, "inverting twice restores the ink exactly");
    check(colorAt(1) == offBefore, "...and still never touches the off-palette stroke");
    check(scribbleDoc->palette().paper == paperBefore, "...and restores the paper exactly");
  }

  scribbleDoc->newDocument();
  return nbad;
}

// Dashed and dotted lines, as set from the selection's width popup.  A style is sized by each element's
//  own width; a filled pen stroke - the default pen, which stroke-dasharray alone cannot reach - is
//  redrawn as a stroked centreline to take one; the pattern scales with the width; and undo puts back
//  exactly what was there, geometry included.
int ScribbleTest::dashStyleTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: dash style: %s\n", what); }
  };
  // the first two numbers of an element's stroke-dasharray, 0 for none
  auto dashesOf = [](Element* s, Dim* dash, Dim* gap) {
    std::string str = s->getProperties().dashArray;
    char* end = NULL;
    *dash = str == "none" ? 0 : std::strtod(str.c_str(), &end);
    *gap = str == "none" ? 0 : std::strtod(end, NULL);
  };
  auto near = [](Dim a, Dim b) { return std::abs(a - b) < 1E-3*std::max(Dim(1), std::abs(b)); };

  scribbleDoc->newDocument();
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 4, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_PR));
  ie(120, 160, 1, pen, press);  ie(160, 180, 1, pen);  ie(200, 160, 1, pen);  ie(0, 0, 0, pen, release);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 3));
  ie(120, 260, 0, pen, press);  ie(200, 300, 0, pen);  ie(0, 0, 0, pen, release);

  Page* page = scribbleArea->currPage;
  check(page->strokeCount() == 2, "two strokes should have been drawn");
  if(page->strokeCount() != 2)
    return nbad;
  auto elementAt = [&](int idx) {
    int ii = 0;
    for(Element* s : page->children()) { if(ii++ == idx) return s; }
    return (Element*)NULL;
  };
  check(elementAt(0)->isFilledPenStroke(), "a pressure pen draws a filled outline");
  check(!elementAt(1)->isFilledPenStroke(), "a plain pen draws a stroked path");
  std::string filledPath = elementAt(0)->getProperties().dashArray;  // "none"
  Rect filledBox = elementAt(0)->bbox();
  size_t undoBefore = scribbleDoc->history->undoSteps();

  scribbleArea->selectAll();
  StrokeProperties dotted(Color::INVALID_COLOR, -1);
  dotted.dashStyle = ScribblePen::DASH_DOTTED;
  scribbleArea->setStrokeProperties(dotted);
  check(scribbleDoc->history->undoSteps() == undoBefore + 1, "a line style is a single undo step");

  Element* conv = elementAt(0);
  Element* plain = elementAt(1);
  check(conv && !conv->isFilledPenStroke(), "a dotted style redraws a filled stroke as a stroked one");
  check(conv && conv->node->getColorAttr("stroke", Color::NONE) != Color::NONE, "...which has a stroke");
  check(conv && conv->getProperties().dashStyle == ScribblePen::DASH_DOTTED, "...and is dotted");
  check(conv && conv->bbox().intersects(filledBox), "...along the path it had");
  Dim dash, gap, width = plain->node->getFloatAttr("stroke-width", 0);
  dashesOf(plain, &dash, &gap);
  check(plain->getProperties().dashStyle == ScribblePen::DASH_DOTTED, "a stroked path takes the style directly");
  // each element's pattern follows its own width (ScribblePen::dashFor)
  check(near(dash, 0.1*width) && near(gap, 2*width), "a dotted pattern is sized by the element's width");
  check(plain->node->getIntAttr("stroke-linecap", -1) == Painter::RoundCap, "dots need a round cap");
  int selDash = -2;
  scribbleArea->getPenForSelection(&selDash);
  check(selDash == ScribblePen::DASH_DOTTED, "the selection reports its line style");

  // the pattern is part of how thick the line looks, so doubling the width doubles it
  StrokeProperties wider(Color::INVALID_COLOR, 2*width);
  scribbleArea->setStrokeProperties(wider);
  Dim dash2, gap2;
  dashesOf(plain, &dash2, &gap2);
  check(near(dash2, 2*dash) && near(gap2, 2*gap), "the pattern scales with the width");
  check(plain->getProperties().dashStyle == ScribblePen::DASH_DOTTED, "...so the style is unchanged");

  scribbleDoc->doUndoRedo(false);
  dashesOf(plain, &dash2, &gap2);
  check(near(dash2, dash) && near(gap2, gap), "undoing the width restores the pattern exactly");
  scribbleDoc->doUndoRedo(false);
  check(elementAt(0)->isFilledPenStroke(), "undoing the style restores the filled stroke");
  check(elementAt(0)->getProperties().dashArray == filledPath, "...unchanged");
  check(elementAt(1)->getProperties().dashArray == "none", "...and the stroked path's solid line");
  check(elementAt(1)->getProperties().dashStyle == ScribblePen::DASH_SOLID, "...which reads as solid");

  // one dashed, one solid: the selection has no one style, so the popup must show none checked
  scribbleDoc->doUndoRedo(true);
  scribbleArea->clearSelection();  // redo keeps it, and a pen press with a selection only clears that
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 3));
  scribbleMode->setMode(MODE_STROKE);
  ie(120, 360, 0, pen, press);  ie(200, 400, 0, pen);  ie(0, 0, 0, pen, release);
  scribbleArea->selectAll();
  scribbleArea->getPenForSelection(&selDash);
  check(selDash == ScribblePen::DASH_MIXED, "a selection of several styles reports none");

  scribbleDoc->newDocument();
  return nbad;
}

// The curve fit exists to compensate for input that arrives on a whole-pixel lattice (CLAUDE.md,
// "Curve fitting the input").  This drives the real input path with samples taken off a known circular
// arc and *rounded to whole units* - which is exactly what the platform does to a real pen - and then
// measures the committed stroke two ways:
//   - the median turn angle between consecutive points.  A lattice staircase shows up here as tens of
//     degrees, because at 1-2 unit spacing an integer grid only permits a few segment directions.
//   - the worst deviation from the arc the samples were taken from, which is what says the fit is
//     following the input rather than merely flattening it.
// Both are measured at two sample spacings: the ~1.5 units a dense digitiser gives, and the ~10 units a
// 125 Hz mouse gives at writing speed.  The sparse case is not a smaller version of the dense one - the
// quantisation is the same half unit either way, so it is a far smaller *angle* when the samples are
// further apart - and only measuring the dense case would leave the common one untested.
int ScribbleTest::curveFitTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: curve fit: %s\n", what); }
  };

  const Point center(400, 420);
  const Dim radius = 320;
  const Dim a0 = 3.49, a1 = 4.36;  // a shallow arc, in radians

  // draws the arc at `step` units between samples, with every sample snapped to the integer lattice,
  // and returns the committed stroke's points
  auto drawArc = [&](Dim step, int fit) {
    scribbleDoc->cfg->set("inputCurveFit", fit);
    scribbleMode->setMode(MODE_STROKE);
    // a pen with no width flags and no chisel tip goes to StrokedStrokeBuilder, so the path *is* the
    // centreline - no outline to unpick before measuring it
    scribbleDoc->app->setPen(ScribblePen(Color::BLUE, 2, ScribblePen::TIP_ROUND));
    Dim dtheta = step/radius;
    bool first = true;
    for(Dim th = a0; th <= a1; th += dtheta) {
      Dim x = std::floor(center.x + radius*std::cos(th) + 0.5);
      Dim y = std::floor(center.y + radius*std::sin(th) + 0.5);
      ie(x, y, 0, pen, first ? press : 0);
      first = false;
    }
    ie(0, 0, 0, pen, release);
    std::vector<Point> pts;
    Element* elem = NULL;
    for(Element* s : scribbleArea->currPage->children())
      elem = s;  // the stroke just drawn is the last child
    if(elem && elem->isPathElement()) {
      Path2D* path = static_cast<SvgPath*>(elem->node)->path();
      for(int ii = 0; ii < path->size(); ++ii)
        pts.push_back(path->point(ii));
    }
    return pts;
  };

  // median turn angle in degrees, and the RMS residual against a circle fitted to the points themselves.
  // The residual is measured against a *fitted* circle rather than the arc the samples were taken from,
  // because ie() takes screen coordinates while the committed path is in document coordinates - the view
  // transform sits between them, so the original centre and radius do not describe the output at all.
  // Fitting instead asks the question that actually matters: is the result still the arc it was, or has
  // the fit cut the corner off it?
  auto measure = [&](const std::vector<Point>& pts, Dim& medTurn, Dim& rmsDev) {
    std::vector<Dim> turns;
    for(size_t ii = 1; ii + 1 < pts.size(); ++ii) {
      Point d0 = pts[ii] - pts[ii-1], d1 = pts[ii+1] - pts[ii];
      if(d0.dist() < 1E-9 || d1.dist() < 1E-9) continue;
      Dim c = std::min(Dim(1), std::max(Dim(-1), dot(d0.normalize(), d1.normalize())));
      turns.push_back(std::acos(c)*180/M_PI);
    }
    std::sort(turns.begin(), turns.end());
    medTurn = turns.empty() ? 0 : turns[turns.size()/2];
    // least-squares circle (Kasa): the linear system in (a, b, c) for x^2 + y^2 + a x + b y + c = 0
    rmsDev = 0;
    int n = int(pts.size());
    if(n < 4) return;
    Dim sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, sz = 0, sxz = 0, syz = 0;
    for(const Point& p : pts) {
      Dim z = p.x*p.x + p.y*p.y;
      sx += p.x; sy += p.y; sxx += p.x*p.x; syy += p.y*p.y; sxy += p.x*p.y;
      sz += z; sxz += p.x*z; syz += p.y*z;
    }
    Dim m[3][3] = {{sxx, sxy, sx}, {sxy, syy, sy}, {sx, sy, Dim(n)}};
    Dim rhs[3] = {-sxz, -syz, -sz};
    // Gaussian elimination with partial pivoting - three unknowns, so this is short enough to inline
    for(int col = 0; col < 3; ++col) {
      int piv = col;
      for(int row = col + 1; row < 3; ++row)
        if(std::abs(m[row][col]) > std::abs(m[piv][col])) piv = row;
      if(std::abs(m[piv][col]) < 1E-12) return;
      std::swap(m[col], m[piv]); std::swap(rhs[col], rhs[piv]);
      for(int row = 0; row < 3; ++row) {
        if(row == col) continue;
        Dim f = m[row][col]/m[col][col];
        for(int k = col; k < 3; ++k) m[row][k] -= f*m[col][k];
        rhs[row] -= f*rhs[col];
      }
    }
    Point fitCenter(-rhs[0]/m[0][0]/2, -rhs[1]/m[1][1]/2);
    Dim fitR2 = fitCenter.x*fitCenter.x + fitCenter.y*fitCenter.y - rhs[2]/m[2][2];
    if(fitR2 <= 0) return;
    Dim fitR = std::sqrt(fitR2);
    Dim sum = 0;
    for(const Point& p : pts) { Dim d = p.dist(fitCenter) - fitR; sum += d*d; }
    rmsDev = std::sqrt(sum/n);
  };

  char buf[256];
  // every strength at the dense spacing, to show what each extra pass is actually worth
  for(int lvl = 0; lvl <= 4; ++lvl) {
    Dim t = 0, d = 0;
    scribbleDoc->newDocument();
    measure(drawArc(1.5, lvl), t, d);
    printf("curve fit level %d: median turn %.1f deg, circle residual %.3f\n", lvl, double(t), double(d));
  }
  for(Dim step : {Dim(1.5), Dim(10)}) {
    Dim offTurn = 0, offDev = 0, fitTurn = 0, fitDev = 0;
    scribbleDoc->newDocument();
    measure(drawArc(step, 0), offTurn, offDev);
    scribbleDoc->newDocument();
    measure(drawArc(step, 4), fitTurn, fitDev);

    snprintf(buf, sizeof(buf), "curve fit @ %.1f unit spacing: median turn %.1f -> %.1f deg, "
        "circle residual %.3f -> %.3f units\n", double(step),
        double(offTurn), double(fitTurn), double(offDev), double(fitDev));
    printf("%s", buf);

    // The two spacings are different problems and are checked differently, which is the point of
    // measuring both.  Quantisation is half a unit either way, so it is a large *angle* between samples
    // 1.5 units apart and a small one between samples 10 units apart: the staircase is a slow-writing
    // artifact.  Asserting a big improvement at both spacings would be asserting something untrue of
    // the sparse case, where there is almost nothing there to remove.
    if(step < 5) {
      check(offTurn > 10, "samples this close together must show the lattice staircase without the fit");
      check(fitTurn < 5, "and the fit must take them down to something that reads as a curve");
    }
    else
      check(fitTurn <= offTurn, "the fit must never make a sparsely sampled stroke less smooth");
    // Either way it must still be the arc it was drawn as: a fit that cut corners rather than removing
    // noise would leave a *larger* residual against the circle its own points best fit.
    check(fitDev <= offDev + 0.05, "the fit must not pull the stroke off the arc it was drawn as");
  }
  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::shapeRoundTripTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: shape round trip: %s\n", what); }
  };

  scribbleDoc->newDocument();
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  scribbleMode->shapeId = SHAPE_BOX;
  scribbleMode->setMode(MODE_DRAWSHAPE);
  // drag out a box twice as wide as it is tall
  ie(120, 160, 0, pen, press);
  ie(180, 190, 0, pen);
  ie(200, 200, 0, pen);
  ie(0, 0, 0, pen, release);
  scribbleMode->setMode(MODE_STROKE);

  Page* page = scribbleArea->currPage;
  check(page->strokeCount() == 1, "exactly one element should have been added");
  if(page->strokeCount() != 1)
    return nbad;
  Element* shape = (*page->children().begin());
  check(shape->isShape(), "the new element should carry a shape descriptor");
  check(shape->shapeParams().id == SHAPE_BOX, "the new element should be a box");
  if(!shape->isShape())
    return nbad;
  Rect descriptorRect = shape->shapeParams().rect();
  // compare against the path, not Element::bbox(), which is padded by the stroke width
  Rect pathRect = static_cast<SvgPath*>(shape->node)->path()->getBBox();
  check(approxEq(pathRect, descriptorRect, 1e-6),
      "the rendered path must match the descriptor it was generated from");
  check(descriptorRect.width() > 1.5*descriptorRect.height()
      && descriptorRect.width() < 2.5*descriptorRect.height(),
      "the box should have the aspect ratio that was dragged");

  // save and reload: the descriptor has to survive the file format
  std::string file = outPath + "/shape_roundtrip_out.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving the document should succeed");
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading should succeed");
  removeFile(file.c_str());
  page = scribbleArea->currPage;
  check(page->strokeCount() == 1, "the reloaded page should hold one element");
  if(page->strokeCount() != 1)
    return nbad;
  shape = (*page->children().begin());
  check(shape->isShape() && shape->shapeParams().id == SHAPE_BOX,
      "the reloaded element should still be a box");
  check(approxEq(shape->shapeParams().rect(), descriptorRect, 1e-3),
      "the reloaded descriptor should match the saved one");
  check(approxEq(static_cast<SvgPath*>(shape->node)->path()->getBBox(), descriptorRect, 1e-3),
      "the reloaded path should match the descriptor");

  // spec 7.8: a non-rotating scale must update the descriptor, not just the path - otherwise the shape
  //  silently snaps back to its old size the next time a parameter changes
  shape->applyTransform(ScribbleTransform(Transform2D::scaling(2, 1), 2, 1));
  shape->commitTransform();
  Rect scaled = static_cast<SvgPath*>(shape->node)->path()->getBBox();
  check(approxEq(scaled.width(), 2*descriptorRect.width(), 1e-3), "scaling should widen the shape");
  check(approxEq(shape->shapeParams().rect(), scaled, 1e-6),
      "scaling must update the descriptor, not only the path");
  // now change a parameter; the shape must keep its resized dimensions
  ShapeParams params = shape->shapeParams();
  params.rx = 4;
  params.ry = 4;
  shape->setShapeParams(params);
  check(approxEq(static_cast<SvgPath*>(shape->node)->path()->getBBox().width(), scaled.width(), 1e-3),
      "changing a parameter after a resize must not snap the shape back to its old size");

  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::undoPersistTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: undo persist: %s\n", what); }
  };
  // what an undo step can change, in a form that survives a save and reload unchanged: per page its
  //  size and outline entry and each element's type, layer and (rounded) bounds; then the layer table
  auto docState = [&]() {
    Document* doc = scribbleDoc->document;
    std::string state = fstring("%d pages;", doc->numPages());
    for(Page* page : doc->pages) {
      page->ensureLoaded(false);
      state += fstring("[%.0fx%.0f '%s' %d:", page->width(), page->height(), page->outlineTitle.c_str(),
          page->outlineLevel);
      for(Element* s : page->children()) {
        Rect bbox = s->bbox();
        state += fstring("(%d L%d %.0f %.0f %.0f %.0f)", int(s->node->type()), s->layer(),
            bbox.left, bbox.top, bbox.right, bbox.bottom);
      }
      state += "]";
    }
    for(const LayerInfo& info : scribbleDoc->layers().layers)
      state += fstring("{%d %s %d %d}", info.id, info.name.c_str(), info.locked, info.hidden);
    return state;
  };
  auto drawStroke = [&](Dim y) {
    scribbleMode->setMode(MODE_STROKE);
    ie(120, y, 0, pen, press);  ie(300, y, 0, pen);  ie(0, 0, 0, pen, release);
  };

  std::string prevDir = UndoPersist::dir;
  bool prevEnabled = UndoPersist::enabled;
  UndoPersist::dir = outPath + "/undo-history/";
  UndoPersist::enabled = true;
  std::string file = outPath + "/undo_persist_out.html";
  removeFile(UndoPersist::sidecarPath(file));

  scribbleDoc->newDocument();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  std::vector<std::string> states;
  states.push_back(docState());
  drawStroke(160);
  states.push_back(docState());
  drawStroke(260);
  states.push_back(docState());
  int top = scribbleDoc->addLayer("Top");
  states.push_back(docState());
  doCommand(ID_SELALL);
  check(scribbleDoc->moveSelToLayer(top) == 2, "both strokes move to the new layer");
  scribbleDoc->clearSelection();
  states.push_back(docState());
  scribbleDoc->newPage();
  states.push_back(docState());
  // user text with every character XML cares about
  check(scribbleDoc->setPageOutline(1, "Notes & <\"odd\"> 'ones'", 1), "an outline entry is set");
  states.push_back(docState());
  // the strokes go out of the document with their page: the history alone holds them now
  scribbleDoc->deletePage(0);
  states.push_back(docState());
  // and one step to undo before saving, so there is a redo step to keep
  drawStroke(200);
  std::string redoneState = docState();
  check(redoneState != states.back(), "a stroke was drawn on the remaining page");
  scribbleDoc->doUndoRedo(false);
  check(docState() == states.back(), "undo of the last stroke before saving");
  size_t nUndo = scribbleDoc->history->undoSteps();
  check(nUndo == states.size() - 1, "one undo step per edit");

  check(scribbleDoc->saveDocument(file.c_str()), "saving succeeds");
  std::string sidecar = UndoPersist::sidecarPath(file);
  check(FSPath(sidecar).exists(), "saving writes the history beside saved/, not into the document");
  std::vector<char> docBytes;
  readFile(&docBytes, file.c_str());
  check(std::string(docBytes.begin(), docBytes.end()).find("undohistory") == std::string::npos,
      "the document itself carries no history");

  // reopen: the history is back, undo walks through every saved state
  scribbleDoc->newDocument();
  check(!scribbleDoc->history->canUndo(), "a new document has no history");
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening succeeds");
  check(scribbleDoc->history->undoSteps() == nUndo, "every undo step is restored");
  check(scribbleDoc->history->redoSteps() == 1, "the redo step is restored");
  check(docState() == states.back(), "the reopened document is the saved one");
  // UndoHistory::undo() must not be called with nothing to undo, so without the history there is
  //  nothing further to walk through
  auto cleanup = [&]() {
    scribbleDoc->newDocument();
    removeFile(file);
    removeFile(sidecar);
    UndoPersist::dir = prevDir;
    UndoPersist::enabled = prevEnabled;
  };
  if(scribbleDoc->history->undoSteps() != nUndo || scribbleDoc->history->redoSteps() != 1) {
    cleanup();
    return nbad;
  }
  scribbleDoc->doUndoRedo(true);
  check(docState() == redoneState, "redo after reopening draws the undone stroke again");
  scribbleDoc->doUndoRedo(false);
  for(size_t ii = states.size() - 1; ii-- > 0 && scribbleDoc->history->canUndo();) {
    scribbleDoc->doUndoRedo(false);
    if(docState() != states[ii]) {
      printf("  step %d: expected %s\n  got %s\n", int(ii), states[ii].c_str(), docState().c_str());
      check(false, "undo after reopening restores each earlier state");
      break;
    }
  }
  check(!scribbleDoc->history->canUndo(), "and stops at the first saved step");
  // all the way forward again: redo of restored items is as exact as undo
  while(scribbleDoc->history->canRedo())
    scribbleDoc->doUndoRedo(true);
  check(docState() == redoneState, "redo after reopening reaches the last state");

  // a history whose file changed behind its back is dropped, not applied to the wrong content
  if(scribbleDoc->history->canUndo())
    scribbleDoc->doUndoRedo(false);
  check(scribbleDoc->saveDocument(), "saving again succeeds");
  check(FSPath(sidecar).exists(), "saving again keeps a history");
  scribbleDoc->newDocument();
  {
    FileStream external(file.c_str(), "ab");
    external << "<!-- edited on another device -->\n";
  }
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "the changed file opens");
  check(!scribbleDoc->history->canUndo() && !scribbleDoc->history->canRedo(),
      "a file changed elsewhere opens with no history");
  check(!FSPath(sidecar).exists(), "and its stale history is deleted");

  // a page delete bigger than the byte cap is still kept when it is the newest step (the in-memory cap's
  //  rule): it used to remove the sidecar, so the delete could not be undone after the app was killed
  scribbleDoc->newDocument();
  scribbleDoc->newPage();
  for(int ii = 0; ii < 8; ++ii) {
    scribbleMode->setMode(MODE_STROKE);
    ie(120, 150 + 30*ii, 0, pen, press);
    for(int jj = 1; jj < 40; ++jj)
      ie(120 + 8*jj, 150 + 30*ii + (jj % 3), 0, pen);
    ie(0, 0, 0, pen, release);
  }
  std::string inkState = docState();
  scribbleDoc->deletePage(1);
  std::string deletedState = docState();
  int prevMaxKB = scribbleDoc->cfg->Int("undoPersistMaxKB", 4096);
  scribbleDoc->cfg->set("undoPersistMaxKB", 1);
  check(scribbleDoc->saveDocument(file.c_str()), "saving with a tiny byte cap succeeds");
  scribbleDoc->cfg->set("undoPersistMaxKB", prevMaxKB);
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening after the big delete succeeds");
  check(docState() == deletedState, "the reopened document is the one without the deleted page");
  check(scribbleDoc->history->undoSteps() == 1, "an over-cap newest step (the page delete) is kept alone");
  if(scribbleDoc->history->canUndo()) {
    scribbleDoc->doUndoRedo(false);
    check(docState() == inkState, "undo after reopening brings the deleted page back with its ink");
  }

  // page delete grace (UndoHistory::PAGE_DELETE_GRACE_STEPS): a page delete over both byte caps survives
  //  19 newer steps, in memory and through a save and reopen, and is dropped once 20 or more follow it.
  //  Before the grace, the first newer step dropped it in memory and the save kept only the newest step.
  auto inkPage = [&]() {
    scribbleDoc->newDocument();
    // after newDocument(), which resets the document's config
    scribbleDoc->cfg->set("undoMaxKB", 1);
    scribbleDoc->cfg->set("undoPersistMaxKB", 1);
    scribbleDoc->newPage();
    for(int ii = 0; ii < 8; ++ii) {
      scribbleMode->setMode(MODE_STROKE);
      ie(120, 150 + 30*ii, 0, pen, press);
      for(int jj = 1; jj < 40; ++jj)
        ie(120 + 8*jj, 150 + 30*ii + (jj % 3), 0, pen);
      ie(0, 0, 0, pen, release);
    }
    scribbleDoc->deletePage(1);
  };
  auto undoAll = [&]() { while(scribbleDoc->history->canUndo()) scribbleDoc->doUndoRedo(false); };
  int prevMemKB = scribbleDoc->cfg->Int("undoMaxKB", 10240);
  for(int newer : {19, 21}) {
    inkPage();
    check(scribbleDoc->history->heldBytes() > 1024, "the page delete is over both caps");
    for(int ii = 0; ii < newer; ++ii)
      drawStroke(100 + 4*ii);
    bool kept = newer < int(UndoHistory::PAGE_DELETE_GRACE_STEPS);
    check((scribbleDoc->history->undoSteps() >= size_t(newer + 1)) == kept,
        kept ? "a page delete with 19 newer steps is still in memory" : "with 21 newer steps it was dropped");
    check(scribbleDoc->saveDocument(file.c_str()), "saving after the newer steps succeeds");
    undoAll();
    check((scribbleDoc->document->numPages() == 2) == kept,
        kept ? "undo in memory brings the deleted page back" : "undo in memory no longer brings it back");
    scribbleDoc->newDocument();
    check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening after the newer steps succeeds");
    undoAll();
    check((scribbleDoc->document->numPages() == 2) == kept,
        kept ? "after reopening, undo brings the deleted page back" : "after reopening, undo no longer brings it back");
  }
  scribbleDoc->cfg->set("undoMaxKB", prevMemKB);
  scribbleDoc->cfg->set("undoPersistMaxKB", prevMaxKB);

  cleanup();
  return nbad;
}

// Crash journal (docs/agent/crash-journal.md): edits made after the last save survive the app dying - here
//  the document is dropped without a save, as a kill or crash would leave it, and opened again.  Against the
//  code before the journal the reopened document is the last saved one and the first checks fail.
int ScribbleTest::crashJournalTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: crash journal: %s\n", what); }
  };
  auto docState = [&]() {
    Document* doc = scribbleDoc->document;
    std::string state = fstring("%d pages;", doc->numPages());
    for(Page* page : doc->pages) {
      page->ensureLoaded(false);
      state += fstring("[%.0fx%.0f:", page->width(), page->height());
      for(Element* s : page->children()) {
        Rect bbox = s->bbox();
        state += fstring("(%d L%d %.0f %.0f %.0f %.0f)", int(s->node->type()), s->layer(),
            bbox.left, bbox.top, bbox.right, bbox.bottom);
      }
      state += "]";
    }
    for(const LayerInfo& info : scribbleDoc->layers().layers)
      state += fstring("{%d %s %d %d}", info.id, info.name.c_str(), info.locked, info.hidden);
    return state;
  };
  auto drawStroke = [&](Dim y, Dim x1 = 300) {
    scribbleMode->setMode(MODE_STROKE);
    ie(120, y, 0, pen, press);  ie((120 + x1)/2, y + 7, 0, pen);  ie(x1, y, 0, pen);  ie(0, 0, 0, pen, release);
  };
  // what a kill leaves: the in-memory document gone without a save.  newDocument() closes it the way a
  //  crash cannot, but a modified document keeps its journal when closed (only a discard removes it)
  auto kill = [&]() { scribbleDoc->newDocument(); CrashJournal::waitForWrites(); };
  // the files are written on the journal's worker thread: wait for it, as checks read them right after
  auto writeJournal = [&]() { bool ok = CrashJournal::write(scribbleDoc); CrashJournal::waitForWrites(); return ok; };
  auto snapshotFiles = [&](const std::string& dirPath) {
    std::set<std::string> names;
    for(const std::string& name : lsDirectory(FSPath(dirPath))) {
      if(FSPath(name).extension() == "svg")
        names.insert(name);
    }
    return names;
  };

  std::string prevDir = UndoPersist::dir;
  bool prevEnabled = UndoPersist::enabled;
  UndoPersist::dir = outPath + "/journal-test/";
  UndoPersist::enabled = true;
  removeDir(FSPath(UndoPersist::dir));
  // .svgz: pages load lazily from their own blocks, and unchanged ones are copied, not rewritten, on save -
  //  the journal must keep both working
  std::string file = outPath + "/crash_journal_out.svgz";
  removeFile(file);
  std::string journalDir = CrashJournal::journalDir(file);
  std::string manifest = FSPath(journalDir, "manifest.xml").path;

  // the saved base: three pages with a stroke each
  scribbleDoc->newDocument();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  drawStroke(160);
  scribbleDoc->newPage();
  drawStroke(170);
  scribbleDoc->newPage();
  drawStroke(180);
  check(scribbleDoc->saveDocument(file.c_str()), "saving the base succeeds");
  std::string baseState = docState();
  std::string baseFingerprint = UndoPersist::fingerprint(file);
  kill();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "opening the base succeeds");
  check(!FSPath(journalDir).exists(), "a saved document has no journal");
  // the steps that built the base came back from the undo sidecar; the session's edits are on top of them
  size_t baseSteps = scribbleDoc->history->undoSteps();

  // edits after the save: a stroke on the current (last) page, the middle page deleted, a new page with ink
  drawStroke(260);
  scribbleDoc->deletePage(1);
  scribbleDoc->newPage();
  drawStroke(200, 340);
  check(scribbleDoc->isModified(), "the edits leave the document modified");
  check(writeJournal(), "the journal is written");
  check(FSPath(manifest).exists(), "beside the undo history, not in the document");
  check(UndoPersist::fingerprint(file) == baseFingerprint, "writing the journal leaves the document file alone");
  {
    std::vector<char> manifestBytes;
    readFile(&manifestBytes, manifest.c_str());
    check(std::string(manifestBytes.begin(), manifestBytes.end()).find("<p base=\"0\"/>") != std::string::npos,
        "the untouched first page is named by its index in the file, not written");
  }
  std::set<std::string> firstFiles = snapshotFiles(journalDir);
  check(firstFiles.size() == 2, "a snapshot for each changed or new page, none for the unchanged one");
  printf("crash journal: first write %.2f ms on the UI thread + %.2f ms on the worker, %d bytes\n",
      CrashJournal::lastWriteMs, CrashJournal::lastFlushMs(), int(CrashJournal::lastWriteBytes));

  // incremental: nothing changed -> no snapshot written; one page changed -> only its snapshot replaced
  check(writeJournal(), "writing again succeeds");
  check(snapshotFiles(journalDir) == firstFiles, "an unchanged page's snapshot is not written again");
  drawStroke(300, 340);
  check(writeJournal(), "writing after one more stroke succeeds");
  std::set<std::string> secondFiles = snapshotFiles(journalDir);
  std::vector<std::string> common;
  std::set_intersection(firstFiles.begin(), firstFiles.end(), secondFiles.begin(), secondFiles.end(),
      std::back_inserter(common));
  check(secondFiles.size() == 2 && common.size() == 1, "only the page drawn on gets a new snapshot");
  std::string editedState = docState();
  size_t editSteps = scribbleDoc->history->undoSteps();

  // the app dies; the next open brings every edit back, still unsaved, with its undo history
  kill();
  check(FSPath(manifest).exists(), "a kill leaves the journal");
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening after the kill succeeds");
  check(docState() == editedState, "the reopened document has the edits made after the last save");
  check(scribbleDoc->isModified(), "and is modified, so the next save writes them into the file");
  check(scribbleDoc->history->undoSteps() == editSteps, "the undo history comes back with them");
  // undo the session's edits: back to the saved file, the deleted page included
  check(editSteps > baseSteps, "the session's edits are undo steps of their own");
  for(size_t ii = baseSteps; ii < editSteps && scribbleDoc->history->canUndo(); ++ii)
    scribbleDoc->doUndoRedo(false);
  check(docState() == baseState, "undo after the recovery goes back to the saved document, deleted page and all");
  check(!scribbleDoc->isModified(), "which is the saved state exactly (dirty counts carried over)");
  while(scribbleDoc->history->canRedo())
    scribbleDoc->doUndoRedo(true);
  check(docState() == editedState, "and redo comes forward to the recovered edits");

  // killed again before saving: the journal still holds the recovered edits
  check(writeJournal(), "the journal is written after the recovery");
  kill();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening after a second kill succeeds");
  check(docState() == editedState, "a second kill loses nothing either");

  // a full save writes the edits into the file and removes the journal
  check(scribbleDoc->saveDocument(), "saving the recovered document succeeds");
  CrashJournal::waitForWrites();
  check(!FSPath(journalDir).exists(), "a full save removes the journal");
  kill();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening the saved file succeeds");
  check(docState() == editedState, "the file now has the edits (the base pages were copied into it correctly)");
  check(!scribbleDoc->isModified(), "and opens unmodified");

  // undone back to the saved state: the journal goes, so the undone edit does not come back
  drawStroke(330);
  check(writeJournal() && FSPath(manifest).exists(), "a journal for one more stroke");
  scribbleDoc->doUndoRedo(false);
  check(writeJournal(), "writing in the saved state succeeds");
  check(!FSPath(journalDir).exists(), "an undo back to the saved state removes the journal");

  // discarded edits are not recovered
  drawStroke(330);
  check(writeJournal(), "a journal for a stroke to discard");
  CrashJournal::discard(scribbleDoc);
  kill();
  check(!FSPath(journalDir).exists(), "Discard removes the journal");
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK && docState() == editedState,
      "and the discarded stroke stays discarded");

  // a file changed by something else: the journal does not apply to it, and is set aside, not applied
  drawStroke(330);
  check(writeJournal(), "a journal before the file changes elsewhere");
  kill();
  {
    FileStream external(file.c_str(), "ab");
    external << "edited on another device";
  }
  scribbleDoc->openDocument(file.c_str());
  check(!FSPath(journalDir).exists(), "a journal for another version of the file is not replayed");
  bool setAside = false;
  for(const std::string& name : lsDirectory(FSPath(UndoPersist::dir)))
    setAside = setAside || name.find(".unused-") != std::string::npos;
  check(setAside, "but kept aside, not deleted");

  // timing on a large document: 120 pages with ink, then one stroke on one page - what writing the journal
  //  after that costs (only that page and the manifest) next to a full save
  {
    std::string bigFile = outPath + "/crash_journal_big_out.svgz";
    scribbleDoc->newDocument();
    for(int pageNum = 0; pageNum < 120; ++pageNum) {
      if(pageNum > 0)
        scribbleDoc->newPage();
      for(int line = 0; line < 12; ++line) {
        scribbleMode->setMode(MODE_STROKE);
        ie(120, 150 + 25*line, 0, pen, press);
        for(int jj = 1; jj < 30; ++jj)
          ie(120 + 10*jj, 150 + 25*line + (jj % 4), 0, pen);
        ie(0, 0, 0, pen, release);
      }
    }
    check(scribbleDoc->saveDocument(bigFile.c_str()), "saving the large document succeeds");
    kill();
    scribbleDoc->openDocument(bigFile.c_str());
    drawStroke(400);
    check(writeJournal(), "journal of the large document");
    double journalMs = CrashJournal::lastWriteMs, journalFlushMs = CrashJournal::lastFlushMs();
    size_t journalBytes = CrashJournal::lastWriteBytes;
    drawStroke(420);
    writeJournal();
    double secondMs = CrashJournal::lastWriteMs, secondFlushMs = CrashJournal::lastFlushMs();
    size_t secondBytes = CrashJournal::lastWriteBytes;
    auto start = std::chrono::steady_clock::now();
    check(scribbleDoc->saveDocument(), "full save of the large document");
    double saveMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    printf("crash journal: 120 pages, one page changed: UI thread %.2f ms + worker %.2f ms (%d bytes); "
        "next stroke: UI %.2f ms + worker %.2f ms (%d bytes); full save %.2f ms\n", journalMs, journalFlushMs,
        int(journalBytes), secondMs, secondFlushMs, int(secondBytes), saveMs);
    kill();
    removeFile(bigFile);
    removeFile(UndoPersist::sidecarPath(bigFile));
  }

  scribbleDoc->newDocument();
  removeFile(file);
  removeDir(FSPath(UndoPersist::dir));
  UndoPersist::dir = prevDir;
  UndoPersist::enabled = prevEnabled;
  return nbad;
}

int ScribbleTest::atomicSaveTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: atomic save: %s\n", what); }
  };
  auto drawStroke = [&](Dim y) {
    scribbleMode->setMode(MODE_STROKE);
    ie(120, y, 0, pen, press);  ie(200, y + 2, 0, pen);  ie(300, y, 0, pen);  ie(0, 0, 0, pen, release);
  };
  std::string dir = outPath + "/atomic-save";
  removeDir(dir);
  createPath(dir);
  std::string file = dir + "/atomic_save.svgz";
  auto tempFiles = [&]() {
    int count = 0;
    for(const std::string& name : lsDirectory(FSPath(dir)))
      count += StringRef(name).endsWith(AtomicFileStream::TEMP_SUFFIX) ? 1 : 0;
    return count;
  };
  auto fileBytes = [&]() {
    std::vector<char> bytes;
    readFile(&bytes, file.c_str());
    return bytes;
  };
  auto strokesInFile = [&]() {
    Document reread;
    if(reread.load(new FileStream(file.c_str(), "rb"), false) != Document::LOAD_OK || !reread.ensurePagesLoaded())
      return -1;
    int count = 0;
    for(Page* page : reread.pages)
      count += page->strokeCount();
    return count;
  };

  scribbleDoc->newDocument();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  drawStroke(160);
  scribbleDoc->newPage();
  drawStroke(200);
  scribbleDoc->newPage();
  drawStroke(240);
  check(scribbleDoc->saveDocument(file.c_str()), "the first save succeeds");
  std::vector<char> savedBytes = fileBytes();
  check(savedBytes.size() > 100 && strokesInFile() == 3, "and writes three pages with a stroke each");
  check(tempFiles() == 0, "a save leaves no temp file");

  // reopened, pages other than the current one stay unloaded and the next save is of the document's own file
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening succeeds");
  drawStroke(300);
  AtomicFileStream::failWritesAfter = (long long)savedBytes.size()/2;
  bool failingSaveOk = scribbleDoc->saveDocument();
  AtomicFileStream::failWritesAfter = -1;
  check(!failingSaveOk, "a save whose writes fail halfway reports the failure");
  check(fileBytes() == savedBytes, "and leaves the file byte for byte as it was");
  check(tempFiles() == 0, "and removes its temp file");
  check(scribbleDoc->document->ensurePagesLoaded(), "the unloaded pages still load from the old file");

  check(scribbleDoc->saveDocument(), "a save that can write succeeds");
  check(tempFiles() == 0, "and leaves no temp file");
  check(strokesInFile() == 4, "and the file has the new stroke");
  std::vector<char> newBytes = fileBytes();

  // Save As over the open file's own path: never truncated first
  drawStroke(340);
  AtomicFileStream::failWritesAfter = 64;
  bool failingSaveAsOk = scribbleDoc->saveDocument(file.c_str());
  AtomicFileStream::failWritesAfter = -1;
  check(!failingSaveAsOk, "a failing Save As over the open file reports the failure");
  check(fileBytes() == newBytes && tempFiles() == 0, "and leaves the file and no temp file");
  check(scribbleDoc->document->ensurePagesLoaded(), "the document still reads its file after a failed Save As");
  check(scribbleDoc->saveDocument(file.c_str()) && strokesInFile() == 5, "Save As over it then works");

#if !PLATFORM_WIN
  chmod(file.c_str(), 0640);
  drawStroke(380);
  check(scribbleDoc->saveDocument(), "saving a file with other permissions");
  struct stat fileStat;
  check(stat(file.c_str(), &fileStat) == 0 && (fileStat.st_mode & 0777) == 0640, "keeps its permissions");
#endif

  // whole-buffer writes (tag index, config, undo history) go the same way
  std::string textFile = dir + "/text.txt";
  check(AtomicFileStream::writeFile(textFile.c_str(), std::string("first")), "writeFile succeeds");
  AtomicFileStream::failWritesAfter = 2;
  check(!AtomicFileStream::writeFile(textFile.c_str(), std::string("second")), "a failing writeFile reports it");
  AtomicFileStream::failWritesAfter = -1;
  std::vector<char> textBytes;
  readFile(&textBytes, textFile.c_str());
  check(std::string(textBytes.begin(), textBytes.end()) == "first" && tempFiles() == 0,
      "and leaves the old contents and no temp file");

  scribbleDoc->newDocument();
  removeDir(dir);
  return nbad;
}

int ScribbleTest::backgroundTabTagsTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: background tab tags: %s\n", what); }
  };
  ScribbleApp* app = ScribbleApp::app;
  if(!app || !ScribbleApp::win) {
    printf("background tab tags test skipped: no app\n");
    return 0;
  }
  std::string dir = outPath + "/background-tab-tags";
  removeDir(dir);
  createPath(dir);
  std::string file = dir + "/background.svgz";

  // a document loaded in a background tab: no pane, owned by its tab
  ScribbleDoc* background = new ScribbleDoc(app, ScribbleApp::cfg, scribbleMode);
  background->newDocument();
  check(background->saveDocument(file.c_str()), "fixture: the background document is saved");
  std::vector<EditorTab> savedTabs = app->tabs.tabs;
  EditorTab tab;
  tab.path = file;
  tab.doc = background;
  app->tabs.tabs.push_back(tab);
  check(app->loadedDocFor(file) == background, "the background tab's document is found as loaded");

  {
    TagDocList library(dir.c_str());
    library.setDocumentTags(FSPath(file), {"tag-one"});
    check(ScribbleDoc::extractDocTags(file.c_str()) == std::vector<std::string>{"tag-one"},
        "the library's tag edit is in the file");
    check(TagStore::parseTagList(background->cfg->String("tags", "")) == std::vector<std::string>{"tag-one"},
        "and in the background tab's loaded document");
    // what switching away, closing or quitting does with the tab later
    background->saveDocument();
    check(ScribbleDoc::extractDocTags(file.c_str()) == std::vector<std::string>{"tag-one"},
        "so the tab's own later save keeps the tag");

    // an unmodified background copy is dropped before an edit that goes to the file itself
    check(app->unloadBackgroundDoc(file) && app->tabs.tabs.back().doc == NULL,
        "an unmodified background document is unloaded for a file-only edit");
    background = NULL;
    library.setDocumentTags(FSPath(file), {"tag-two"});
    check(ScribbleDoc::extractDocTags(file.c_str()) == std::vector<std::string>{"tag-two"},
        "with nothing loaded the edit goes to the file");
    ScribbleApp::gui->removeTimers(&library, true);
  }

  app->tabs.tabs = savedTabs;
  delete background;
  removeDir(dir);
  return nbad;
}

int ScribbleTest::undoCapTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: undo cap: %s\n", what); }
  };
  UndoHistory* hist = NULL;
  auto drawStroke = [&](Dim y) {
    scribbleMode->setMode(MODE_STROKE);
    ie(120, y, 0, pen, press);  ie(200, y + 2, 0, pen);  ie(300, y, 0, pen);  ie(0, 0, 0, pen, release);
  };
  auto strokes = [&]() { return scribbleArea->currPage->strokeCount(); };
  auto undoAll = [&]() { int n = 0; while(hist->canUndo()) { scribbleDoc->doUndoRedo(false); ++n; } return n; };
  auto redoAll = [&]() { int n = 0; while(hist->canRedo()) { scribbleDoc->doUndoRedo(true); ++n; } return n; };
  // largest stroke centre y on the page, to tell whether the stroke an undo removed came back
  auto maxY = [&]() {
    Dim y = -1;
    for(Element* s : scribbleArea->currPage->children())
      y = std::max(y, s->bbox().center().y);
    return y;
  };
  auto newDoc = [&]() {
    scribbleDoc->newDocument();
    hist = scribbleDoc->history;
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  };

  // --- step cap, with the shipped default of 1000 ---
  newDoc();
  check(scribbleDoc->cfg->Int("undoMaxSteps", 0) == 1000 && scribbleDoc->cfg->Int("undoMaxKB", 0) == 10240,
      "defaults are 1000 steps and 10 MB");
  const int nsteps = 1012;
  for(int ii = 0; ii < nsteps; ++ii)
    drawStroke(20 + (ii % 40)*10);
  check(strokes() == nsteps, "every stroke is drawn");
  check(hist->stepCount() == 1000 && hist->undoSteps() == 1000, "history holds at most 1000 steps");
  check(hist->heldBytes() < 1000*1024, "...and their byte estimate is small for plain strokes");
  check(hist->hist.size() <= 1000*3, "...and the oldest steps' items are gone, not just uncounted");
  Dim ylast = maxY();
  scribbleDoc->doUndoRedo(false);
  check(strokes() == nsteps - 1, "undo of the newest step removes one stroke");
  scribbleDoc->doUndoRedo(true);
  check(strokes() == nsteps && maxY() == ylast, "redo puts it back");
  check(undoAll() == 1000, "exactly 1000 undos are possible");
  check(strokes() == nsteps - 1000, "the oldest 12 strokes can no longer be undone");
  check(redoAll() == 1000 && strokes() == nsteps, "and all 1000 redo");
  check(hist->stepCount() == 1000, "undo and redo do not change the count");

  // --- byte cap: each step deletes a stroke, which only the history then keeps alive ---
  newDoc();
  const int capkb = 16;
  scribbleDoc->cfg->set("undoMaxSteps", 0);  // no step limit, so only bytes can trim
  scribbleDoc->cfg->set("undoMaxKB", capkb);
  for(int ii = 0; ii < 200; ++ii) {
    drawStroke(100);
    doCommand(ID_SELALL);
    doCommand(ID_DELSEL);
  }
  check(strokes() == 0, "every stroke drawn was deleted");
  check(hist->heldBytes() <= size_t(capkb)*1024, "held bytes stay under undoMaxKB");
  check(hist->stepCount() < 400 && hist->stepCount() > 10, "so the oldest of the 400 steps were dropped");
  size_t running = hist->heldBytes(), runSteps = hist->stepCount();
  hist->recount();
  check(hist->heldBytes() == running && hist->stepCount() == runSteps, "running totals match a recount");
  scribbleDoc->doUndoRedo(false);
  check(strokes() == 1, "undo of the newest delete brings its stroke back");
  scribbleDoc->doUndoRedo(true);
  check(strokes() == 0, "redo deletes it again");
  // a single step bigger than the cap is kept: an action that cannot be undone at all is worse
  scribbleDoc->cfg->set("undoMaxKB", 1);
  for(int ii = 0; ii < 30; ++ii)
    drawStroke(20 + ii*10);
  doCommand(ID_SELALL);
  doCommand(ID_DELSEL);
  check(hist->stepCount() == 1 && hist->heldBytes() > 1024, "an oversized newest step is kept alone");
  scribbleDoc->doUndoRedo(false);
  check(strokes() == 30, "...and still undoes");

  // --- sync: steps the server has not acknowledged are never dropped, and its indices follow the trim ---
  newDoc();
  scribbleDoc->cfg->set("undoMaxSteps", 5);
  for(int ii = 0; ii < 8; ++ii)
    drawStroke(20 + ii*10);
  check(hist->stepCount() == 5, "a lowered step cap applies");
  // a bare session (no connection) in which the oldest 3 of the 5 steps were sent and echoed back
  ScribbleSync* sync = new ScribbleSync(scribbleDoc);
  sync->history = hist;
  sync->syncState = ScribbleSync::SYNC_DISCONNECTED;
  size_t acked = 0;
  for(int nhdr = 0; acked < hist->hist.size(); ++acked) {
    if(hist->hist[acked]->isA(UndoHistoryItem::HEADER) && nhdr++ == 3) break;
  }
  UndoGroupHeader* ackedHdr = static_cast<UndoGroupHeader*>(hist->hist[acked]);
  ackedHdr->uuid = 0x1234;
  sync->rcvdPos = sync->sentPos = acked;
  scribbleDoc->scribbleSync = sync;
  for(int ii = 0; ii < 6; ++ii)
    drawStroke(120 + ii*10);
  check(hist->stepCount() == 8, "unacknowledged steps hold the history above the step cap");
  check(sync->rcvdPos == 0 && sync->sentPos == 0 && hist->hist[0] == ackedHdr,
      "only acknowledged steps were dropped, and sync's positions moved with them");
  check(ackedHdr->uuid == 0x1234, "rcvdPos still points at the same step's header");
  // once the server has echoed everything, the next action trims down to the cap
  sync->rcvdPos = sync->sentPos = hist->pos;
  drawStroke(400);
  check(hist->stepCount() == 5, "after acknowledgement the cap applies again");
  check(sync->rcvdPos == sync->sentPos && sync->rcvdPos < hist->hist.size()
      && hist->hist[sync->rcvdPos]->isA(UndoHistoryItem::HEADER), "positions stay on a step boundary");
  sync->syncState = ScribbleSync::SYNC_OFF;
  scribbleDoc->scribbleSync = NULL;
  delete sync;

  scribbleDoc->newDocument();
  return nbad;
}

// Tilt the chisel (docs/agent/pen-and-tools.md).  Checked to fail against the code before it: there the
//  builder ignored tilt and toPenPoints() read every chisel nib as upright, so the turned-nib checks fail;
//  and the smoothing filter dropped tilt, so the filtered stroke's nib was upright too.
int ScribbleTest::tiltChiselTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: tilt chisel: %s\n", what); }
  };
  // a slanted line of samples, each carrying the same tilt (degrees, as QTabletEvent's xTilt/yTilt)
  auto build = [](unsigned int flags, Dim tiltX, Dim tiltY, bool smoothed) {
    StrokeBuilder* builder = StrokeBuilder::create(ScribblePen(Color(255, 127, 255, 127), 12, ScribblePen::TIP_CHISEL | flags));
    if(smoothed)
      builder->addFilter(new LowPassIIR(4));
    for(int ii = 0; ii <= 20; ++ii)
      builder->addInputPoint(StrokePoint(100.3 + 7.1*ii, 200.7 - 2.6*ii, 1, tiltX, tiltY, Timestamp(ii*8)));
    Element* stroke = builder->finish();
    delete builder;
    return stroke;
  };
  auto pathPoints = [](Element* stroke) { return static_cast<SvgPath*>(stroke->node)->path()->points; };
  auto samePoints = [](const std::vector<Point>& a, const std::vector<Point>& b) {
    return a.size() == b.size() && (a.empty() || memcmp(a.data(), b.data(), a.size()*sizeof(Point)) == 0);
  };
  // every nib read back lies along `axis` (either way round), with the pen's width
  auto nibsAlong = [](Element* stroke, Point axis, Dim width) {
    std::vector<PenPoint> pts = stroke->toPenPoints();
    if(pts.size() < 2)
      return false;
    for(const PenPoint& pp : pts) {
      Dim len = pp.dr.dist();
      if(std::abs(len - width) > 1E-6 || std::abs(pp.dr.x*axis.y - pp.dr.y*axis.x)/len > 1E-6)
        return false;
    }
    return true;
  };

  // the fixed nib: one segment against the formula it always had (the old addChiselSubpath, inline)
  {
    Path2D drawn;
    FilledStrokeBuilder::addChiselSubpath(drawn, Point(100.3, 200.7), 12, Point(130.1, 190.2), 9.5);
    Point pt1(100.3, 200.7), pt2(130.1, 190.2);
    Dim w1 = 12, w2 = 9.5, h1 = w1/FilledStrokeBuilder::CHISEL_ASPECT_RATIO, h2 = w2/FilledStrokeBuilder::CHISEL_ASPECT_RATIO;
    Dim sgnx = pt2.x > pt1.x ? 1 : -1, sgny = pt2.y < pt1.y ? 1 : -1;
    std::vector<Point> expected = {
      Point(pt1.x - sgny*h1/2, pt1.y - sgnx*w1/2), Point(pt1.x - sgnx*h1/2, pt1.y + sgny*w1/2),
      Point(pt1.x + sgny*h1/2, pt1.y + sgnx*w1/2), Point(pt2.x + sgny*h2/2, pt2.y + sgnx*w2/2),
      Point(pt2.x + sgnx*h2/2, pt2.y - sgny*w2/2), Point(pt2.x - sgny*h2/2, pt2.y - sgnx*w2/2) };
    std::vector<Point> corners(drawn.points.begin(), drawn.points.begin() + std::min(size_t(6), drawn.points.size()));
    check(samePoints(corners, expected), "the fixed nib's outline is bit for bit the old one");
  }

  const Point upright(0, 1);
  // tilted 30, 30: the pen leans right and toward the user, so the nib lies across that, along (-1, 1)
  const Point across = Point(-1, 1)/std::sqrt(Dim(2));
  Element* fixedTilted = build(0, 30, 30, false);
  Element* fixedFlat = build(0, 0, 0, false);
  check(samePoints(pathPoints(fixedTilted), pathPoints(fixedFlat)), "without Tilt the chisel, tilt changes nothing");
  check(nibsAlong(fixedFlat, upright, 12), "the fixed nib reads back upright");

  Element* tilted = build(ScribblePen::TIP_TILT, 30, 30, false);
  check(nibsAlong(tilted, across, 12), "Tilt the chisel: the nib lies across the lean");
  check(!samePoints(pathPoints(tilted), pathPoints(fixedFlat)), "Tilt the chisel: the outline is not the fixed one");
  Element* noTiltData = build(ScribblePen::TIP_TILT, 0, 0, false);
  check(samePoints(pathPoints(noTiltData), pathPoints(fixedFlat)), "Tilt the chisel without tilt data draws the fixed nib");
  Element* smoothed = build(ScribblePen::TIP_TILT, 30, 30, true);
  check(nibsAlong(smoothed, across, 12), "the smoothing filter keeps the tilt");

  // a width change goes through toPenPoints()/fromPenPoints(): the nib stays turned and the outline is the
  //  builder's own at the new width
  tilted->scaleWidth(1.5, 1.5);
  check(nibsAlong(tilted, across, 18), "a width change keeps the turned nib");
  fixedFlat->scaleWidth(1.5, 1.5);
  check(nibsAlong(fixedFlat, upright, 18), "a width change keeps the fixed nib upright");

  for(Element* stroke : {fixedTilted, fixedFlat, tilted, noTiltData, smoothed})
    stroke->deleteNode();

  // the first tilted pen sample is remembered (the pen options then offer the option); one without tilt is not
  ScribbleConfig* upcfg = scribbleArea->cfg->getUpConfig();
  const bool reportedWas = upcfg->Bool("penReportsTilt");
  ScribbleInput* input = scribbleArea->scribbleInput.get();
  auto penSample = [&](inputevent_t type, Dim tiltX, Dim tiltY) {
    InputEvent event(INPUTSOURCE_PEN, MODEMOD_NONE, 0);
    event.points.push_back(InputPoint(type, 150, 150, 1, tiltX, tiltY));
    input->doInputEvent(event);
  };
  scribbleDoc->newDocument();
  scribbleMode->setMode(MODE_STROKE);
  upcfg->set("penReportsTilt", false);
  penSample(INPUTEVENT_PRESS, 0, 0);  penSample(INPUTEVENT_MOVE, 0, 0);  penSample(INPUTEVENT_RELEASE, 0, 0);
  check(!upcfg->Bool("penReportsTilt"), "a pen without tilt does not report tilt");
  penSample(INPUTEVENT_PRESS, 25, -10);  penSample(INPUTEVENT_MOVE, 25, -10);  penSample(INPUTEVENT_RELEASE, 25, -10);
  check(upcfg->Bool("penReportsTilt"), "a tilted pen sample sets penReportsTilt");
  upcfg->set("penReportsTilt", reportedWas);
  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::nibAngleTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: nib angle: %s\n", what); }
  };
  // the axis an angle means, worked out here rather than by the code under test: counterclockwise as seen
  auto axisAt = [](Dim degrees) { return Point(std::cos(degToRad(degrees)), -std::sin(degToRad(degrees))); };
  auto along = [](Point nib, Point axis) {
    Dim len = nib.dist();
    return len > 0 && std::abs(nib.x*axis.y - nib.y*axis.x)/len < 1E-6;
  };
  auto nibsAlong = [&](Element* stroke, Point axis) {
    std::vector<PenPoint> pts = stroke->toPenPoints();
    if(pts.size() < 2)
      return false;
    for(const PenPoint& pp : pts) {
      if(!along(pp.dr, axis))
        return false;
    }
    return true;
  };
  // a chisel shape's first nib, read off its outline's first three corners: the long edge is the nib
  auto outlineNib = [](Element* shape) {
    const Path2D& path = *static_cast<SvgPath*>(shape->node)->path();
    if(path.size() < 3)
      return Point(0, 0);
    Point edgeA = path.point(1) - path.point(0), edgeB = path.point(2) - path.point(1);
    return edgeA.dist() > edgeB.dist() ? edgeA : edgeB;
  };
  auto pathPoints = [](Element* stroke) { return static_cast<SvgPath*>(stroke->node)->path()->points; };
  auto samePoints = [](const std::vector<Point>& a, const std::vector<Point>& b) {
    return a.size() == b.size() && (a.empty() || memcmp(a.data(), b.data(), a.size()*sizeof(Point)) == 0);
  };
  auto build = [](const ScribblePen& pen, Dim tiltX, Dim tiltY) {
    StrokeBuilder* builder = StrokeBuilder::create(pen);
    for(int ii = 0; ii <= 20; ++ii)
      builder->addInputPoint(StrokePoint(100.3 + 7.1*ii, 200.7 - 2.6*ii, 1, tiltX, tiltY, Timestamp(ii*8)));
    Element* stroke = builder->finish();
    delete builder;
    return stroke;
  };

  // the builder: upright is the old nib exactly, a set angle turns it, Tilt the chisel overrides it
  {
    check(FilledStrokeBuilder::nibAxisForAngle(ScribblePen::UPRIGHT_NIB_ANGLE) == Point(0, 1),
        "the upright angle is exactly the fixed nib's axis");
    ScribblePen chisel(Color(255, 127, 255, 127), 12, ScribblePen::TIP_CHISEL);
    check(chisel.nibAngle == 90, "a new pen's nib is upright");
    ScribblePen turned = chisel;
    turned.setNibAngle(45);
    Element* upright = build(chisel, 0, 0);
    Element* custom = build(turned, 0, 0);
    check(nibsAlong(upright, Point(0, 1)), "the default nib reads back upright");
    check(nibsAlong(custom, axisAt(45)), "a 45 degree nib reads back at 45 degrees");
    check(!samePoints(pathPoints(custom), pathPoints(upright)), "a custom angle changes the outline");
    ScribblePen tilted = turned;
    tilted.setFlag(ScribblePen::TIP_TILT, true);
    Element* tiltedNoData = build(tilted, 0, 0);
    check(samePoints(pathPoints(tiltedNoData), pathPoints(custom)),
        "Tilt the chisel without tilt data draws the custom angle");
    Element* tiltedData = build(tilted, 30, 30);
    check(nibsAlong(tiltedData, Point(-1, 1)/std::sqrt(Dim(2))), "with tilt data the stylus sets the nib, not the angle");
    for(Element* stroke : {upright, custom, tiltedNoData, tiltedData})
      stroke->deleteNode();
    check(ScribblePen::normalizedNibAngle(-30) == 150 && ScribblePen::normalizedNibAngle(180) == 0,
        "angles wrap into [0, 180)");
  }

  // saved with the tool's pen, exactly; a config without the nib section keeps upright
  {
    ScribbleConfig modesCfg;
    ScribbleMode saved(&modesCfg);
    saved.loadModes("");
    saved.highlightPen.setNibAngle(37.25);
    saved.drawPen.setNibAngle(1.0/3);
    std::string modes = saved.saveModes();
    ScribbleMode loaded(&modesCfg);
    loaded.loadModes(modes.c_str());
    check(loaded.highlightPen.nibAngle == 37.25 && loaded.drawPen.nibAngle == 1.0/3
        && loaded.tapePen.nibAngle == 90, "nib angles load exactly as saved");
    loaded.loadModes("0 0 0 0 0 0  4278190080 0 1.6 0 0 0 0 0 0  2768257216 0 30 0 0 0 0 0 0");
    check(loaded.highlightPen.nibAngle == 90, "an old config keeps the upright nib");
  }

  Page* page = NULL;
  auto lastElement = [&]() {
    Element* elem = NULL;
    for(Element* child : page->children())
      elem = child;
    return elem;
  };
  ScribblePen chiselPen(Color::BLUE, 8, ScribblePen::TIP_CHISEL);
  chiselPen.setNibAngle(30);

  // Centre on Line: the marker's straight stroke has the angle
  {
    scribbleDoc->newDocument();
    scribbleMode->setMode(MODE_STROKE);
    page = scribbleArea->currPage;
    ScribblePen centred = chiselPen;
    centred.setFlag(ScribblePen::CENTER_ON_LINE, true);
    scribbleDoc->app->setPen(centred);
    ie(100, 205, 1, pen, press);
    ie(180, 210, 1, pen);
    ie(260, 207, 1, pen);
    ie(0, 0, 0, pen, release);
    Element* stroke = lastElement();
    check(stroke && nibsAlong(stroke, axisAt(30)), "a centred stroke has the pen's nib angle");
  }

  // hold to snap: the line is a chisel shape at the angle, and keeps it through an edit, save and reload
  {
    scribbleDoc->newDocument();
    const float snapDelayWas = scribbleDoc->cfg->Float("shapeSnapDelay");
    scribbleDoc->cfg->set("shapeSnapDelay", 0.8f);
    scribbleMode->setMode(MODE_STROKE);
    page = scribbleArea->currPage;
    scribbleDoc->app->setPen(chiselPen);
    for(int i = 0; i <= 40; ++i)
      ie(200 + 6*i, 300 + 0.3*std::sin(Dim(i)), 1, pen, i == 0 ? press : 0);
    for(int i = 0; i < 8; ++i)
      ie(440 + 0.4*(i % 2), 300 + 0.3*((i/2) % 2), 1, pen);
    scribbleArea->checkShapeSnap(scribbleArea->snapHoldStart + 1600);
    ie(0, 0, 0, pen, release);
    scribbleDoc->cfg->set("shapeSnapDelay", snapDelayWas);
    Element* line = lastElement();
    check(page->strokeCount() == 1 && line && line->isShape() && line->shapeParams().id == SHAPE_LINE,
        "a held chisel stroke snaps to a line");
    if(line && line->isShape()) {
      check(line->shapeParams().chisel && line->shapeParams().nibAngle == 30, "the snapped line is a chisel shape at 30");
      check(along(outlineNib(line), axisAt(30)), "the snapped line's outline has the 30 degree nib");
      check(line->node->getColorAttr("fill", Color::NONE) == Color::BLUE
          && line->node->getColorAttr("stroke", Color::NONE) == Color::NONE, "a chisel shape is filled, not stroked");
      ShapeParams edited = line->shapeParams();
      edited.points.back() += Point(0, 80);
      line->setShapeParams(edited);
      check(along(outlineNib(line), axisAt(30)), "an edited chisel line keeps its nib");
      Rect outlineBox = static_cast<SvgPath*>(line->node)->path()->getBBox();
      std::string file = outPath + "/nib_angle_out.html";
      check(scribbleDoc->saveDocument(file.c_str()), "saving the document should succeed");
      scribbleDoc->newDocument();
      check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading should succeed");
      removeFile(file.c_str());
      page = scribbleArea->currPage;
      Element* reloaded = lastElement();
      check(reloaded && reloaded->isShape() && reloaded->shapeParams().chisel
          && reloaded->shapeParams().nibAngle == 30, "a reloaded chisel line is still a chisel shape at 30");
      check(reloaded && approxEq(static_cast<SvgPath*>(reloaded->node)->path()->getBBox(), outlineBox, 1E-3),
          "and draws the same outline");
    }
  }

  // Draw Lines: the pen's line is a chisel shape at the angle; with Tilt the chisel, at the press' tilt
  {
    scribbleDoc->newDocument();
    scribbleMode->setMode(MODE_STROKE);
    page = scribbleArea->currPage;
    ScribblePen linePen = chiselPen;
    linePen.setFlag(ScribblePen::LINE_DRAWING, true);
    scribbleDoc->app->setPen(linePen);
    ie(100, 400, 1, pen, press);
    ie(200, 430, 1, pen);
    ie(300, 460, 1, pen);
    ie(0, 0, 0, pen, release);
    Element* line = lastElement();
    check(line && line->isShape() && line->shapeParams().chisel && line->shapeParams().nibAngle == 30
        && along(outlineNib(line), axisAt(30)), "a Draw Lines chisel line has the pen's nib angle");
    linePen.setFlag(ScribblePen::TIP_TILT, true);
    scribbleDoc->app->setPen(linePen);
    auto penSample = [&](inputevent_t type, Dim x, Dim y) {
      InputEvent event(INPUTSOURCE_PEN, MODEMOD_NONE, 0);
      event.points.push_back(InputPoint(type, x, y, 1, 30, 30));
      scribbleArea->scribbleInput->doInputEvent(event);
    };
    penSample(INPUTEVENT_PRESS, 100, 600);
    penSample(INPUTEVENT_MOVE, 200, 600);
    penSample(INPUTEVENT_MOVE, 300, 600);
    penSample(INPUTEVENT_RELEASE, 300, 600);
    Element* tiltedLine = lastElement();
    check(tiltedLine && tiltedLine != line && tiltedLine->isShape() && tiltedLine->shapeParams().chisel
        && std::abs(tiltedLine->shapeParams().nibAngle - 45) < 1E-6, "a tilted Draw Lines line takes the stylus' nib");
  }

  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  scribbleDoc->newDocument();
  return nbad;
}

// Pen-up stroke simplification (strokesimplify.h, docs/agent/stroke-input.md).  The geometry itself is
//  pinned by runSimplifyTests(); this drives the real builders and the real pen-up path:
//  - every pen kind (flat pressure/direction/speed, round, round pressure, chisel highlighter, dashed),
//    built through the curve fit like a drawn stroke: Off is bit-identical to no simplification at all,
//    and each preset keeps every point of the original outline/centre line within its tolerance
//  - drawn with the pref on: fewer points, the same centre of mass (line assignment unchanged), and the
//    stroke still erases into pieces, undoes and redoes exactly, and survives save and reload
// Checked to fail against a broken bound (tolerance tripled in chordBound()).
int ScribbleTest::strokeSimplifyTest()
{
  int nbad = 0;
  char what[256];
  auto check = [&](bool ok, const char* msg) {
    if(!ok) { ++nbad; printf("FAIL: stroke simplify: %s\n", msg); }
  };
  auto pathPoints = [](Element* s) { return static_cast<SvgPath*>(s->node)->path()->points; };
  auto samePoints = [](const std::vector<Point>& a, const std::vector<Point>& b) {
    return a.size() == b.size() && (a.empty() || memcmp(a.data(), b.data(), a.size()*sizeof(Point)) == 0);
  };
  // a line of loopy handwriting ("eeee") with the pressure swelling and fading, sampled on the whole-unit
  //  lattice like real input, so the curve fit densifies it the way it does a drawn stroke
  auto feed = [](StrokeBuilder* builder) {
    builder->addFilter(new CurveFitFilter(CURVEFIT_TOL, 2));
    for(int ii = 0; ii <= 260; ++ii) {
      Dim t = ii*0.06;
      Dim x = std::floor(200 + 6*t + 7*std::cos(t*1.7) + 0.5), y = std::floor(300 - 9*std::sin(t*1.7) + 0.5);
      builder->addInputPoint(StrokePoint(x, y, 0.55 + 0.2*std::sin(t*0.9) + 0.2*std::sin(t*3.1), 0, 0, Timestamp(ii*8)));
    }
  };
  auto build = [&](const ScribblePen& penSpec, int preset, bool* changed) {
    StrokeBuilder* builder = StrokeBuilder::create(penSpec);
    feed(builder);
    Element* s = builder->finish();
    bool ch = builder->simplifyFinished(s, strokeSimplifyPreset(preset));
    if(changed) *changed = ch;
    delete builder;
    return s;
  };
  // the centre line and width per point, as Element::toPenPoints() reads it back - the representation the
  //  eraser and Resize Handwriting work on
  auto centreLine = [](Element* s, std::vector<Point>& pts, std::vector<Dim>& widths) {
    pts.clear(); widths.clear();
    for(const PenPoint& pp : s->toPenPoints()) { pts.push_back(pp.p); widths.push_back(pp.dr.dist()); }
  };

  struct PenCase { const char* name; ScribblePen pen; };
  const PenCase pens[] = {
    {"flat pressure", ScribblePen(Color::BLACK, 1.6, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_PR, 0.9, 2.0)},
    {"flat direction", ScribblePen(Color::BLACK, 3.0, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_PR | ScribblePen::WIDTH_DIR, 0.8, 2.0, 0, 45)},
    {"flat speed", ScribblePen(Color::BLACK, 1.8, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_SPEED, 0.7, 0, 0.5, 0)},
    {"round", ScribblePen(Color::BLACK, 4.0, ScribblePen::TIP_ROUND)},
    {"round pressure", ScribblePen(Color::BLACK, 2.0, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_PR, 0.8, 2.0)},
    {"highlighter", ScribblePen(Color(255, 127, 255, 127), 34, ScribblePen::TIP_CHISEL | ScribblePen::DRAW_UNDER)},
    {"dashed", ScribblePen(Color::BLACK, 2.0, ScribblePen::TIP_ROUND, 0, 0, 0, 0, 4, 4)},
  };
  for(const PenCase& pc : pens) {
    bool changed = true;
    Element* ref = build(pc.pen, SIMPLIFY_OFF, &changed);
    std::vector<Point> refPts = pathPoints(ref);
    // the builder is deterministic, so a second unsimplified build is today's output to compare against
    Element* again = build(pc.pen, SIMPLIFY_OFF, NULL);
    snprintf(what, sizeof(what), "%s: Off is not bit-identical to the unsimplified stroke", pc.name);
    check(!changed && samePoints(refPts, pathPoints(again)), what);
    again->deleteNode();
    std::vector<Point> refLine, line;
    std::vector<Dim> refW, w;
    centreLine(ref, refLine, refW);
    const bool filledFlat = ref->node->hasClass(Element::FLAT_PEN_CLASS);
    const bool stroked = ref->node->hasClass(Element::STROKE_PEN_CLASS);
    for(int preset = SIMPLIFY_INVISIBLE; preset <= SIMPLIFY_AGGRESSIVE; ++preset) {
      StrokeSimplifyParams params = strokeSimplifyPreset(preset);
      const Dim tol = params.tol*(1 + 1E-6) + 1E-9;
      Element* s = build(pc.pen, preset, &changed);
      std::vector<Point> pts = pathPoints(s);
      if(pc.pen.dash > 0) {
        snprintf(what, sizeof(what), "%s: a dashed stroke is left alone (its dashes follow the path length)", pc.name);
        check(!changed && samePoints(refPts, pts), what);
        s->deleteNode();
        continue;
      }
      snprintf(what, sizeof(what), "%s preset %d: %d -> %d points, expected fewer", pc.name, preset, int(refPts.size()), int(pts.size()));
      check(changed && pts.size() < refPts.size(), what);
      Dim worst = 0;
      if(filledFlat || stroked) {
        // kept points are original points; every original point within tol of the new outline
        std::vector<Point> ring = pts;
        if(filledFlat) ring.push_back(ring.front());
        for(const Point& p : refPts) {
          Dim best = 1E30;
          for(size_t ii = 1; ii < ring.size(); ++ii)
            best = std::min(best, distToSegment(ring[ii-1], ring[ii], p));
          worst = std::max(worst, best);
        }
        size_t jj = 0;
        for(size_t ii = 0; ii < refPts.size() && jj < pts.size(); ++ii)
          if(memcmp(&refPts[ii], &pts[jj], sizeof(Point)) == 0) ++jj;
        snprintf(what, sizeof(what), "%s preset %d: kept points are not original points", pc.name, preset);
        check(jj == pts.size(), what);
      }
      else {
        // round and chisel: an outline per segment, so compare centre line + width
        centreLine(s, line, w);
        for(size_t ii = 0; ii < refLine.size(); ++ii) {
          Dim best = 1E30;
          for(size_t k = 1; k < line.size(); ++k) {
            Point d = line[k] - line[k-1];
            Dim len2 = dot(d, d);
            Dim t = len2 > 0 ? std::min(Dim(1), std::max(Dim(0), dot(refLine[ii] - line[k-1], d)/len2)) : 0;
            best = std::min(best, (refLine[ii] - (line[k-1] + t*d)).dist()
                + std::abs(refW[ii] - (w[k-1] + t*(w[k] - w[k-1])))/2);
          }
          worst = std::max(worst, best);
        }
      }
      snprintf(what, sizeof(what), "%s preset %d: moved the stroke by %.5f, over the %.3f tolerance", pc.name, preset, worst, params.tol);
      check(worst <= tol, what);
      s->deleteNode();
    }
    ref->deleteNode();
  }

  // the real pen-up path, with the pref
  auto drawLoops = [&](int preset) {
    scribbleDoc->cfg->set("strokeSimplify", preset);
    scribbleDoc->cfg->set("inputCurveFit", 2);
    scribbleMode->setMode(MODE_STROKE);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 1.6, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_PR, 0.9, 2.0));
    for(int ii = 0; ii <= 200; ++ii) {
      Dim t = ii*0.06;
      ie(std::floor(200 + 8*t + 9*std::cos(t*1.7) + 0.5), std::floor(300 - 12*std::sin(t*1.7) + 0.5),
          0.4 + 0.3*std::sin(t), pen, ii == 0 ? press : 0);
    }
    ie(0, 0, 0, pen, release);
    scribbleDoc->cfg->set("inputCurveFit", 0);
    scribbleDoc->cfg->set("strokeSimplify", 0);
    Element* last = NULL;
    for(Element* s : scribbleArea->currPage->children()) last = s;
    return last;
  };
  scribbleDoc->newDocument();
  doCommand(ID_RESETZOOM);
  Element* dense = drawLoops(SIMPLIFY_OFF);
  std::vector<Point> densePts = dense ? pathPoints(dense) : std::vector<Point>();
  Point denseCom = dense ? dense->com() : Point();
  scribbleDoc->newDocument();
  doCommand(ID_RESETZOOM);
  Element* simp = drawLoops(SIMPLIFY_INVISIBLE);
  check(dense && simp, "drawing a stroke");
  if(!dense || !simp) return nbad;
  std::vector<Point> simpPts = pathPoints(simp);
  snprintf(what, sizeof(what), "drawn with Invisible: %d -> %d points, expected fewer", int(densePts.size()), int(simpPts.size()));
  check(simpPts.size() < densePts.size(), what);
  check(simp->com() == denseCom, "the centre of mass (which line the stroke is on) is measured before simplifying");
  printf("stroke simplify: drawn flat pen stroke %d -> %d points with Invisible\n", int(densePts.size()), int(simpPts.size()));

  // save and reload
  const char* tmpdir = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  std::string file = std::string(tmpdir) + "/sumi-simplify-test.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving the document");
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading the document");
  Element* loaded = NULL;
  for(Element* s : scribbleArea->currPage->children()) loaded = s;
  // path data is written as 3 decimal relative coordinates, so the reloaded points wander by a few
  //  thousandths along the stroke (the rounding accumulates) - that is the save format, not simplification
  bool sameShape = loaded && pathPoints(loaded).size() == simpPts.size();
  for(size_t ii = 0; sameShape && ii < simpPts.size(); ++ii)
    sameShape = (pathPoints(loaded)[ii] - simpPts[ii]).dist() < 0.02;
  check(sameShape, "a simplified stroke survives save and reload");
  remove(file.c_str());

  // erase through the middle: two pieces, each still a well formed flat outline; undo restores it exactly
  Page* page = scribbleArea->currPage;
  Rect box = page->strokeCount() ? (*page->children().begin())->bbox() : Rect();
  std::vector<Point> before = loaded ? pathPoints(loaded) : std::vector<Point>();
  scribbleMode->setMode(MODE_ERASEFREE);
  Point top = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(Point(box.center().x, box.top - 5)));
  Point bottom = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(Point(box.center().x, box.bottom + 5)));
  ie(top.x, top.y, 0, pen, press);
  for(int ii = 1; ii <= 20; ++ii)
    ie(top.x, top.y + (bottom.y - top.y)*ii/20, 0, pen, INPUTEVENT_MOVE);
  ie(bottom.x, bottom.y, 0, pen, release);
  snprintf(what, sizeof(what), "erasing across a simplified stroke leaves pieces (%d strokes)", page->strokeCount());
  check(page->strokeCount() >= 2, what);
  bool wellFormed = true;
  for(Element* s : page->children())
    wellFormed = wellFormed && s->isPathElement() && pathPoints(s).size() % 2 == 0 && pathPoints(s).size() >= 4;
  check(wellFormed, "...each a paired flat outline");
  scribbleDoc->doUndoRedo(false);
  Element* restored = page->strokeCount() == 1 ? (*page->children().begin()) : NULL;
  check(restored && samePoints(pathPoints(restored), before), "undoing the erase restores the simplified stroke exactly");
  scribbleDoc->doUndoRedo(true);
  check(page->strokeCount() >= 2, "redo erases it again");

  // a width change rebuilds the outline from the pen points: it has to stay a paired outline
  scribbleDoc->doUndoRedo(false);
  scribbleArea->selectAll();
  StrokeProperties wider(Color::INVALID_COLOR, 3.2);
  scribbleArea->setStrokeProperties(wider);
  restored = page->strokeCount() == 1 ? (*page->children().begin()) : NULL;
  check(restored && pathPoints(restored).size() == before.size() && restored->bbox().width() > box.width(),
      "a simplified stroke takes a new width");
  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::shapeSnapTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: shape snap: %s\n", what); }
  };
  Page* page = NULL;
  auto lastElement = [&]() {
    Element* elem = NULL;
    for(Element* s : page->children())
      elem = s;
    return elem;
  };
  auto begin = [&](float delay) {
    scribbleDoc->newDocument();
    scribbleDoc->cfg->set("shapeSnapDelay", delay);
    scribbleMode->setMode(MODE_STROKE);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    page = scribbleArea->currPage;
  };
  // the pen resting at the end of a stroke: a few samples jittering within a pixel
  auto hold = [&](Dim x, Dim y) {
    for(int i = 0; i < 8; ++i)
      ie(x + 0.4*(i % 2), y + 0.3*((i/2) % 2), 0, pen);
  };
  // stands in for the timer: the hold has lasted as long as it needs to
  auto fire = [&]() { return scribbleArea->checkShapeSnap(scribbleArea->snapHoldStart + 1600); };
  const Point center(400, 400);
  const Dim radius = 110;
  auto drawCircle = [&]() {
    for(int i = 0; i <= 72; ++i) {
      Dim theta = 2*M_PI*i/72;
      ie(center.x + radius*std::cos(theta), center.y + radius*std::sin(theta), 0, pen, i == 0 ? press : 0);
    }
    hold(center.x + radius, center.y);
  };

  // a held circle snaps, and dragging away from its centre scales it
  begin(0.8f);
  drawCircle();
  scribbleArea->checkShapeSnap(scribbleArea->snapHoldStart + 100);
  check(!scribbleArea->snapActive, "nothing may snap before the hold has lasted the delay");
  fire();
  check(scribbleArea->snapActive && scribbleArea->currStroke && scribbleArea->currStroke->isShape()
      && scribbleArea->currStroke->shapeParams().id == SHAPE_ELLIPSE, "a held circle should snap to an ellipse");
  Rect snapped = scribbleArea->snapParams.rect();
  check(std::abs(snapped.width() - snapped.height()) < 1E-6*snapped.width(), "a circle should come out a true circle");
  ie(center.x + 1.5*radius, center.y, 0, pen);
  ie(0, 0, 0, pen, release);
  Element* shape = lastElement();
  check(page->strokeCount() == 1 && shape && shape->isShape(), "release should leave the shape and no ink");
  if(!shape || !shape->isShape())
    return nbad;
  check(approxEq(shape->shapeParams().rect().width(), 1.5*snapped.width(), 0.02*snapped.width()),
      "moving the pen 1.5x as far from the centre should scale the shape 1.5x");
  undo();
  check(page->strokeCount() == 1 && approxEq(lastElement()->shapeParams().rect(), snapped, 1E-3),
      "the first undo should go back to the shape as it snapped");
  undo();
  check(page->strokeCount() == 0, "the second undo should remove the shape");
  redo();
  redo();
  check(page->strokeCount() == 1 && approxEq(lastElement()->shapeParams().rect().width(),
      1.5*snapped.width(), 0.02*snapped.width()), "redo should bring back the scaled shape");

  // a shape the gesture did not change is one undo step, not two
  begin(0.8f);
  drawCircle();
  fire();
  ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 1 && lastElement()->isShape(), "an unchanged snap should still commit the shape");
  undo();
  check(page->strokeCount() == 0, "an unchanged snap should undo in one step");

  // a held line snaps to a line whose end then follows the pen
  begin(0.8f);
  for(int i = 0; i <= 40; ++i)
    ie(200 + 6*i, 300 + 0.3*std::sin(Dim(i)), 0, pen, i == 0 ? press : 0);
  hold(440, 300);
  fire();
  check(scribbleArea->snapActive && scribbleArea->currStroke->shapeParams().id == SHAPE_LINE,
      "a held straight stroke should snap to a line");
  Point lineEnd = scribbleArea->snapParams.points.back();
  ie(440, 360, 0, pen);
  ie(0, 0, 0, pen, release);
  shape = lastElement();
  check(shape && shape->isShape() && shape->shapeParams().points.back().y > lineEnd.y + 1,
      "the line's end should follow the pen after the snap");

  // a held rectangle snaps to a box
  begin(0.8f);
  {
    const Point corners[] = {{250, 250}, {500, 250}, {500, 400}, {250, 400}, {250, 250}};
    bool first = true;
    for(int side = 0; side < 4; ++side) {
      for(int i = 0; i < 25; ++i) {
        Point pt = corners[side] + (corners[side+1] - corners[side])*(i/Dim(25));
        ie(pt.x, pt.y, 0, pen, first ? press : 0);
        first = false;
      }
    }
    hold(250, 250);
  }
  fire();
  check(scribbleArea->snapActive && scribbleArea->currStroke->shapeParams().id == SHAPE_BOX,
      "a held rectangle should snap to a box");
  ie(0, 0, 0, pen, release);

  // a polyline through `verts`, about 3 units between samples, then held at the end
  auto drawThrough = [&](const std::vector<Point>& verts) {
    bool first = true;
    for(size_t seg = 0; seg + 1 < verts.size(); ++seg) {
      int steps = std::max(1, int(verts[seg].dist(verts[seg+1])/3));
      for(int i = 0; i < steps; ++i) {
        Point pt = verts[seg] + (verts[seg+1] - verts[seg])*(i/Dim(steps));
        ie(pt.x, pt.y, 0, pen, first ? press : 0);
        first = false;
      }
    }
    hold(verts.back().x, verts.back().y);
  };
  const std::vector<Point> triangle = {{350, 200}, {450, 380}, {250, 380}, {350, 200}, {355, 209}};
  const std::vector<Point> sqrtSign = {{200, 300}, {215, 330}, {245, 220}, {450, 220}};

  // a held triangle snaps to a closed three point polyline
  begin(0.8f);
  drawThrough(triangle);
  fire();
  check(scribbleArea->snapActive && scribbleArea->currStroke->shapeParams().id == SHAPE_POLYLINE
      && (scribbleArea->snapParams.flags & SHAPEFLAG_CLOSED) && scribbleArea->snapParams.points.size() == 3,
      "a held triangle should snap to a closed 3 point polyline");
  ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 1 && lastElement()->isShape(), "the triangle should be committed as a shape");

  // a held square root sign snaps to an open polyline, its top horizontal, and its end follows the pen
  begin(0.8f);
  drawThrough(sqrtSign);
  fire();
  check(scribbleArea->snapActive && scribbleArea->currStroke->shapeParams().id == SHAPE_POLYLINE
      && !(scribbleArea->snapParams.flags & SHAPEFLAG_CLOSED) && scribbleArea->snapParams.points.size() == 4,
      "a held square root should snap to an open 4 point polyline");
  if(scribbleArea->snapParams.points.size() == 4) {
    const std::vector<Point>& pts = scribbleArea->snapParams.points;
    check(std::abs(pts[3].y - pts[2].y) < 1E-6, "the square root's top should be snapped horizontal");
    Point sqrtEnd = pts[3];
    ie(520, 220, 0, pen);
    ie(0, 0, 0, pen, release);
    shape = lastElement();
    check(shape && shape->isShape() && shape->shapeParams().points.back().x > sqrtEnd.x + 30,
        "the square root's end should follow the pen after the snap");
  }
  else
    ie(0, 0, 0, pen, release);

  // each kind can be switched off
  begin(0.8f);
  scribbleDoc->cfg->set("shapeSnapPolyline", false);
  drawThrough(sqrtSign);
  fire();
  check(!scribbleArea->snapActive || scribbleArea->currStroke->shapeParams().id != SHAPE_POLYLINE,
      "with polyline snapping off a square root is not a polyline");
  ie(0, 0, 0, pen, release);
  scribbleDoc->cfg->set("shapeSnapPolyline", true);
  begin(0.8f);
  scribbleDoc->cfg->set("shapeSnapTriangle", false);
  drawThrough(triangle);
  fire();
  check(!scribbleArea->snapActive || scribbleArea->currStroke->shapeParams().id != SHAPE_POLYLINE,
      "with triangle snapping off a triangle is not a polyline");
  ie(0, 0, 0, pen, release);
  scribbleDoc->cfg->set("shapeSnapTriangle", true);

  // without the hold, or with snapping turned off, a stroke stays ink
  begin(0.8f);
  drawCircle();
  ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 1 && !lastElement()->isShape(), "a stroke that was never held must stay ink");
  begin(0.0f);
  drawCircle();
  check(!fire() && !scribbleArea->snapActive, "with the delay at 0 nothing may snap");
  ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 1 && !lastElement()->isShape(), "with snapping off a held circle stays ink");

  // a held scratch-out erases what it was drawn over, and nothing it was not
  begin(0.8f);
  ie(260, 300, 0, pen, press); ie(290, 310, 0, pen); ie(320, 305, 0, pen); ie(0, 0, 0, pen, release);
  ie(600, 600, 0, pen, press); ie(640, 610, 0, pen); ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 2, "two strokes to scratch over");
  for(int pass = 0; pass < 6; ++pass) {
    for(int i = 0; i <= 20; ++i) {
      Dim frac = i/Dim(20);
      Dim x = pass % 2 ? 380 - 180*frac : 200 + 180*frac;
      ie(x, 285 + 8*pass + 8*frac, 0, pen, pass == 0 && i == 0 ? press : 0);
    }
  }
  hold(200, 333);
  size_t stepsBeforeHeld = scribbleDoc->history->undoSteps();
  fire();
  check(!scribbleArea->snapActive, "a scratch-out must not become a shape");
  ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 1, "the scratch-out should erase the stroke under it and leave itself out");
  // three states in the history, as for the lift scratch-out: before, the scribble over everything, both
  //  gone (the held path used to drop the ink and erase in one step - the middle state was missing)
  check(scribbleDoc->history->undoSteps() == stepsBeforeHeld + 2, "a held scratch-out is two undo steps");
  undo();
  check(page->strokeCount() == 3, "the first undo of a held scratch-out brings the stroke back under the scribble");
  undo();
  check(page->strokeCount() == 2 && scribbleDoc->history->undoSteps() == stepsBeforeHeld,
      "the second undo of a held scratch-out removes the scribble");
  redo();
  check(page->strokeCount() == 3, "the first redo of a held scratch-out puts the scribble back");
  redo();
  check(page->strokeCount() == 1, "the second redo of a held scratch-out erases again");
  undo();
  undo();
  check(page->strokeCount() == 2, "undo should bring the erased stroke back");

  // a scratch-out detected on lift (no hold) is kept in the history: undo gives the erased stroke back with
  //  the scribble still on the page as ink, a second undo takes the scribble away
  begin(0.8f);
  scribbleDoc->cfg->set("liftScratchOut", 1);
  scribbleDoc->cfg->set("liftScratchOutLevel", 2);
  ie(260, 300, 0, pen, press); ie(290, 310, 0, pen); ie(320, 305, 0, pen); ie(0, 0, 0, pen, release);
  ie(600, 600, 0, pen, press); ie(640, 610, 0, pen); ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 2, "two strokes to scratch over on lift");
  for(int pass = 0; pass < 8; ++pass) {
    for(int i = 0; i <= 20; ++i) {
      Dim frac = i/Dim(20);
      Dim x = pass % 2 ? 380 - 180*frac : 200 + 180*frac;
      ie(x, 285 + 8*pass + 8*frac, 0, pen, pass == 0 && i == 0 ? press : 0);
    }
  }
  ie(0, 0, 0, pen, release);
  check(!scribbleArea->snapHoldUsed, "no hold was involved");
  // the target and the scribble are both gone; only the untouched stroke is left
  check(page->strokeCount() == 1, "a lift scratch-out erases the target and leaves no scribble behind");
  size_t stepsAfterErase = scribbleDoc->history->undoSteps();
  undo();
  check(page->strokeCount() == 3, "the first undo brings the erased stroke back with the scribble over it");
  undo();
  check(page->strokeCount() == 2 && scribbleDoc->history->undoSteps() == stepsAfterErase - 2,
      "the second undo removes the scribble");
  redo();
  check(page->strokeCount() == 3, "the first redo puts the scribble back");
  redo();
  check(page->strokeCount() == 1, "the second redo erases the target and the scribble again");
  // a scratch-out over nothing is still recorded: the same two undo steps, the scribble gone after the second
  //  (against the old code, which kept it as plain ink in one step, the count and step checks both fail)
  begin(0.8f);
  scribbleDoc->cfg->set("liftScratchOut", 1);
  scribbleDoc->cfg->set("liftScratchOutLevel", 2);
  size_t stepsBeforeEmpty = scribbleDoc->history->undoSteps();
  for(int pass = 0; pass < 8; ++pass) {
    for(int i = 0; i <= 20; ++i) {
      Dim frac = i/Dim(20);
      Dim x = pass % 2 ? 380 - 180*frac : 200 + 180*frac;
      ie(x, 285 + 8*pass + 8*frac, 0, pen, pass == 0 && i == 0 ? press : 0);
    }
  }
  ie(0, 0, 0, pen, release);
  check(page->strokeCount() == 0, "a lift scratch-out over nothing still takes the scribble away");
  check(scribbleDoc->history->undoSteps() == stepsBeforeEmpty + 2,
      "a lift scratch-out over nothing is recorded as the same two undo steps");
  undo();
  check(page->strokeCount() == 1, "undoing a scratch-out over nothing brings the scribble back as ink");
  undo();
  check(page->strokeCount() == 0, "a second undo removes the scribble");

  scribbleDoc->newDocument();
  return nbad;
}

// The eraser hit test is against the ink, swept as a capsule between events (erasegeom.h).  Every distance
//  is relative to the eraser radius r and the line's half width, so the checks hold at any zoom.  Against
//  the old code (centre line only, and a square-ended rectangle for the free eraser) the "edge" checks and
//  the free eraser's "corner" check fail; the "not yet" checks guard against an eraser grown too eager.
// The interaction fast paths must give exactly what the slow paths gave (see pen-and-tools.md, "Interaction
//  fast paths"): RuledSelector::cannotHit() may only skip elements selectHit() rejects, so a ruled select
//  or erase with the cull takes the same elements as testing every one; and the bounds a dragged
//  selection's strokes carry (shifted, not recomputed) must equal a fresh computation.
int ScribbleTest::interactCullTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: interaction cull: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  Page* page = NULL;
  auto line = [&](Point a, Point b, Dim width) {
    SvgPath* node = new SvgPath();
    node->path()->moveTo(a);
    node->path()->lineTo(b);
    node->setAttr<color_t>("fill", Color::NONE);
    setSvgStrokeColor(node, Color::BLACK);
    node->setAttr<float>("stroke-width", width);
    node->setAttr<int>("stroke-linecap", Painter::RoundCap);
    node->addClass(Element::STROKE_PEN_CLASS);
    Element* s = new Element(node);
    page->addStroke(s);
    return s;
  };
  uint32_t seed = 12345;
  auto rnd = [&]() { seed = seed*1664525u + 1013904223u; return Dim(seed >> 8)/Dim(1u << 24); };

  // *** ruled select/erase: the cull changes nothing ***
  scribbleDoc->newDocument();
  page = scribbleArea->currPage;
  Element* region = scribbleArea->addRulingRegion(Rect::ltrb(450, 500, 800, 800));
  check(region != NULL, "a ruling region can be added");
  if(!region) return nbad;
  RulingRegionParams params = region->regionParams();
  params.yRuling = 30;
  params.transform(Transform2D().rotate(0.3, Point(625, 650)));
  scribbleArea->setSelRegionParams(params);
  scribbleDoc->clearSelection();
  const RulingFrame pageFrame(Point(0, page->pageFrame().origin.y), 0, 0, 40);
  const RulingFrame regionFrame = region->regionParams().frame(region);

  for(int ii = 0; ii < 400; ++ii) {
    Point a(20 + 900*rnd(), 20 + 1000*rnd());
    Dim kind = rnd();
    Element* s;
    if(kind < 0.55)  // a short stroke, decided by its com
      s = line(a, a + Point(40*rnd() - 20, 30*rnd() - 15), 0.5 + 6*rnd());
    else if(kind < 0.8)  // a tall one, decided by its points, ending anywhere around a quarter line out
      s = line(a, a + Point(20*rnd() - 10, 50 + 90*rnd()), 0.5 + 12*rnd());
    else {
      // a com away from the box (grouped writing gets one), so the box alone does not decide it
      s = line(a, a + Point(30*rnd() - 15, 20*rnd() - 10), 1 + 4*rnd());
      s->setCom(s->bbox().center() + Point(0, 160*rnd() - 80));
    }
    (void)s;
  }

  int nhit = 0, nculled = 0, nwrongcull = 0, nmismatch = 0;
  for(int ff = 0; ff < 2; ++ff) {
    const RulingFrame& frame = ff == 0 ? pageFrame : regionFrame;
    const Dim yr = frame.yRuling;
    for(int rr = 0; rr < 40; ++rr) {
      int line0 = int(30*rnd()) - 3;
      int nlines = rr % 3 == 0 ? 1 + int(4*rnd()) : 1;
      Dim x0 = 900*rnd() - 100, x1 = x0 + 50 + 600*rnd();
      for(int mode = 0; mode < 2; ++mode) {
        for(int same = 0; same < 2; ++same) {
          std::unique_ptr<Selection> probe(new Selection(page, Selection::STROKEDRAW_NONE));
          probe->selMode = Selection::SELMODE_PASSIVE;
          probe->ruling = frame;
          RuledSelector* selector = new RuledSelector(probe.get(), RuledSelector::COL_NONE);
          selector->selMode = mode ? RuledSelector::SEL_OVERLAP : RuledSelector::SEL_CONTAINED;
          selector->sameRulingOnly = same != 0;
          selector->selectRuled(RuledRange(x0, line0*yr, x1, (line0 + nlines)*yr, 0, yr, frame));
          std::set<Element*> got(probe->strokes.begin(), probe->strokes.end());
          std::set<Element*> want;
          for(Element* s : page->children()) {
            bool hit = page->isEditable(s) && selector->selectHit(s);
            if(hit) want.insert(s);
            if(selector->cannotHit(s)) {
              ++nculled;
              if(selector->selectHit(s)) ++nwrongcull;
            }
          }
          nhit += want.size();
          if(got != want) ++nmismatch;
        }
      }
    }
  }
  check(nwrongcull == 0, "the ruled cull never skips an element the ruled selector would take");
  check(nmismatch == 0, "a ruled selection with the cull takes exactly the elements testing every one takes");
  // a test that selected nothing, or culled nothing, would prove nothing
  check(nhit > 200 && nculled > 10000, "the ruled cull checks hit and culled plenty of elements");

  // the same through the real ruled eraser, with and without the cull: on the page's ruling and in the region
  for(int ff = 0; ff < 2; ++ff) {
    Point from = ff == 0 ? Point(30, page->pageFrame().origin.y + 5.5*40) : regionFrame.toPage(Point(10, 3.5*30));
    Point to = ff == 0 ? Point(880, from.y) : regionFrame.toPage(Point(320, 3.5*30));
    int before = page->strokeCount();
    std::set<Element*> left[2];
    for(int cull = 0; cull < 2; ++cull) {
      Selector::cullEnabled = cull != 0;
      scribbleMode->setMode(MODE_ERASERULED);
      at(from, press);
      for(int ii = 1; ii <= 8; ++ii)
        at(from + (to - from)*(ii/8.0), INPUTEVENT_MOVE);
      at(to, release);
      for(Element* s : page->children()) left[cull].insert(s);
      scribbleDoc->doUndoRedo(false);
    }
    Selector::cullEnabled = true;
    char what[128];
    snprintf(what, sizeof(what), "the ruled eraser on the %s erases the same strokes with the cull as without",
        ff == 0 ? "page's ruling" : "tilted region");
    check(left[0] == left[1] && int(left[1].size()) < before, what);
    check(page->strokeCount() == before, "undoing the ruled erase brings every stroke back");
  }
  scribbleMode->setMode(MODE_STROKE);

  // *** stroke eraser (PathSelector::cannotHit): the cull changes nothing ***
  // thin and wide strokes, long ones, strokes with a transform of their own (scaled, rotated), filled
  //  outlines, and non-scaling strokes under a scale - their bounds are padded by the unscaled half width
  //  while the hit test reaches the scaled one, so only the cull's half width pad keeps them (an element
  //  hit with its bounds padded by just 1 missing the eraser - "edge" below - would be culled by a pad
  //  without the half width)
  scribbleDoc->newDocument();
  page = scribbleArea->currPage;
  struct ProbeTarget { Point pt; Dim reach; };
  std::vector<ProbeTarget> targets;
  for(int ii = 0; ii < 500; ++ii) {
    Point a(20 + 900*rnd(), 20 + 1000*rnd());
    Dim width = ii % 3 == 0 ? 0.5 + 3*rnd() : 0.5 + 40*rnd();
    Point b = a + Point(160*rnd() - 80, 160*rnd() - 80)*(ii % 7 == 0 ? 5 : 1);
    Dim kind = rnd(), scale = 1;
    Element* s;
    if(kind < 0.1) {  // filled outline, no stroke
      SvgPath* node = new SvgPath();
      node->path()->moveTo(a);
      node->path()->lineTo(b);
      node->path()->lineTo(a + Point(30*rnd() - 15, 60*rnd() + 5));
      node->path()->closeSubpath();
      node->setAttr<color_t>("fill", Color::BLACK);
      node->setAttr<color_t>("stroke", Color::NONE);
      s = new Element(node);
      page->addStroke(s);
      width = 0;
    }
    else
      s = line(a, b, width);
    if(kind >= 0.1 && kind < 0.3) {
      scale = 0.4 + 2.6*rnd();
      s->node->setTransform(Transform2D().scale(scale).translate(a.x*(1 - scale), a.y*(1 - scale)));
    }
    else if(kind >= 0.3 && kind < 0.4)
      s->node->setTransform(Transform2D().rotate(6*rnd(), a));
    else if(kind >= 0.4 && kind < 0.55) {
      scale = 2 + 2*rnd();
      s->node->setTransform(Transform2D().scale(scale).translate(a.x*(1 - scale), a.y*(1 - scale)));
      s->node->setAttr<int>("vector-effect", Painter::NonScalingStroke);
    }
    targets.push_back({a, width*scale/2});
  }

  int nhitP = 0, nculledP = 0, nwrongP = 0, nmismatchP = 0, nedgeP = 0;
  for(int rr = 0; rr < 600; ++rr) {
    Dim radius = 1 + 15*rnd();
    Point a;
    if(rr % 2 == 0)
      a = Point(900*rnd() + 50, 1000*rnd() + 50);
    else {  // around the edge of what a stroke's end can reach
      const ProbeTarget& tgt = targets[size_t(rnd()*targets.size()) % targets.size()];
      Dim angle = 2*M_PI*rnd();
      a = tgt.pt + Point(std::cos(angle), std::sin(angle))*((radius + tgt.reach)*(0.7 + 0.6*rnd()));
    }
    Point b = rr % 4 < 2 ? a : a + Point(60*rnd() - 30, 60*rnd() - 30);
    std::unique_ptr<Selection> probe(new Selection(page, Selection::STROKEDRAW_NONE));
    probe->selMode = Selection::SELMODE_PASSIVE;
    PathSelector* selector = new PathSelector(probe.get());
    selector->selectPath(b, radius);
    selector->selectPath(a, radius);  // the capsule from b to a
    std::set<Element*> got(probe->strokes.begin(), probe->strokes.end());
    std::set<Element*> want;
    Rect erasebox = Rect::corners(a, b).pad(radius);
    for(Element* s : page->children()) {
      bool hit = page->isEditable(s) && selector->selectHit(s);
      if(hit) {
        want.insert(s);
        if(!s->bbox().pad(1).intersects(erasebox)) ++nedgeP;
      }
      if(selector->cannotHit(s)) {
        ++nculledP;
        if(selector->selectHit(s)) ++nwrongP;
      }
    }
    nhitP += want.size();
    if(got != want) ++nmismatchP;
  }
  check(nwrongP == 0, "the stroke eraser cull never skips an element the stroke eraser would take");
  check(nmismatchP == 0, "a stroke eraser pass with the cull takes exactly the elements testing every one takes");
  check(nhitP > 300 && nculledP > 100000 && nedgeP > 5, "the stroke eraser cull checks hit, culled and reached plenty of edges");

  // and through the real stroke eraser, with and without the cull
  {
    // undo puts back copies, so what is left is compared by bounds, not by Element
    int before = page->strokeCount();
    std::multiset<std::string> left[3];
    for(int pass = 0; pass < 3; ++pass) {
      int cull = pass == 1 ? 1 : 0;
      Selector::cullEnabled = cull != 0;
      scribbleMode->setMode(MODE_ERASESTROKE);
      for(int row = 0; row < 3; ++row) {
        Point from(30, 150 + 300*row), to(900, 250 + 300*row);
        at(from, press);
        for(int ii = 1; ii <= 30; ++ii)
          at(from + (to - from)*(ii/30.0), INPUTEVENT_MOVE);
        at(to, release);
      }
      for(Element* s : page->children()) {
        Rect b = s->bbox();
        left[pass].insert(fstring("%.6f %.6f %.6f %.6f", b.left, b.top, b.right, b.bottom));
      }
      for(int row = 0; row < 3; ++row)
        scribbleDoc->doUndoRedo(false);
    }
    Selector::cullEnabled = true;
    char what[200];
    snprintf(what, sizeof(what), "the stroke eraser erases the same strokes with the cull as without"
        " (%d strokes, %d left without the cull, %d with, %d without again%s)", before, int(left[0].size()),
        int(left[1].size()), int(left[2].size()), left[0] == left[2] ? "" : ", differently");
    check(left[0] == left[1] && int(left[1].size()) < before, what);
    check(page->strokeCount() == before, "undoing the stroke erase brings every stroke back");
  }
  scribbleMode->setMode(MODE_STROKE);

  // *** a dragged selection's bounds equal fresh ones ***
  scribbleDoc->newDocument();
  page = scribbleArea->currPage;
  std::vector<Element*> strokes;
  for(int ii = 0; ii < 12; ++ii)
    strokes.push_back(line(Point(120 + 40*ii, 300 + 7*(ii % 3)), Point(150 + 40*ii, 340 - 5*(ii % 4)), 1 + ii));
  // one with a transform of its own: the deferred move is applied in page space, not the node's
  strokes.back()->node->setTransform(Transform2D().scale(1.5).translate(30, -40));
  std::vector<Rect> origBounds;
  for(Element* s : strokes) origBounds.push_back(s->bbox());
  scribbleDoc->doCommand(ID_SELALL);
  check(scribbleArea->currSelection && scribbleArea->currSelection->count() == int(strokes.size()),
      "Select All takes every stroke");
  auto freshBounds = [](Element* s) {
    Rect cached = s->node->m_cachedBounds;
    s->node->m_cachedBounds = Rect();
    Rect b = s->node->bounds();
    s->node->m_cachedBounds = cached;
    return b;
  };
  auto boundsMatch = [&](const char* when) {
    Dim worst = 0;
    bool valid = true;
    for(Element* s : strokes) {
      Rect b = s->bbox(), f = freshBounds(s);
      valid = valid && b.isValid();
      worst = std::max({worst, std::abs(b.left - f.left), std::abs(b.top - f.top),
          std::abs(b.right - f.right), std::abs(b.bottom - f.bottom)});
    }
    char what[128];
    snprintf(what, sizeof(what), "%s, every stroke's bounds equal freshly computed ones (off by %g)", when, worst);
    check(valid && worst < 1E-3, what);  // shifting and recomputing round differently (~1E-6)
  };
  Point grab = strokes[3]->bbox().center();
  Point offset(0, 0);
  at(grab, press);
  for(int ii = 1; ii <= 6; ++ii) {
    offset = Point(13.37*ii, -7.25*ii);
    at(grab + offset, INPUTEVENT_MOVE);
    // the frame's dirty rect is what reads (and caches) the bounds between moves
    for(Element* s : strokes) s->bbox();
  }
  boundsMatch("mid-drag");
  at(grab + offset, release);
  boundsMatch("after the drag");
  Point d0 = strokes[0]->bbox().origin() - origBounds[0].origin(), d5 = strokes[5]->bbox().origin() - origBounds[5].origin();
  check(d0.x > 10 && std::abs(d0.x - d5.x) < 1E-6 && std::abs(d0.y - d5.y) < 1E-6, "the drag moved the strokes together");
  scribbleDoc->doUndoRedo(false);
  bool back = true;
  for(size_t ii = 0; ii < strokes.size(); ++ii) {
    Rect b = strokes[ii]->bbox();
    back = back && std::abs(b.left - origBounds[ii].left) < 1E-6 && std::abs(b.top - origBounds[ii].top) < 1E-6;
  }
  check(back, "undoing the drag puts every stroke back where it was");
  scribbleDoc->clearSelection();
  return nbad;
}

int ScribbleTest::eraserHitTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: eraser hit: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  // a plain stroked line (a stroked pen's stroke, or a shape's): exact geometry, no input filtering
  Page* page = NULL;
  auto line = [&](Point a, Point b, Dim width) {
    SvgPath* node = new SvgPath();
    node->path()->moveTo(a);
    node->path()->lineTo(b);
    node->setAttr<color_t>("fill", Color::NONE);
    setSvgStrokeColor(node, Color::BLACK);
    node->setAttr<float>("stroke-width", width);
    node->setAttr<int>("stroke-linecap", Painter::RoundCap);
    node->addClass(Element::STROKE_PEN_CLASS);
    Element* s = new Element(node);
    page->addStroke(s);
    return s;
  };
  auto sweep = [&](int mode, Point from, Point to) {
    scribbleMode->setMode(mode);
    at(from, press);
    at(to, INPUTEVENT_MOVE);
    at(to, release);
  };
  auto fresh = [&]() {
    scribbleDoc->newDocument();
    page = scribbleArea->currPage;
  };

  const Dim halfWidth = 5;
  const Point left(100, 300), right(700, 300);  // a long line: two points, 600 apart
  for(int mode : {MODE_ERASESTROKE, MODE_ERASEFREE}) {
    const char* name = mode == MODE_ERASESTROKE ? "stroke eraser" : "free eraser";
    const Dim r = ScribbleArea::ERASER_RADIUS/scribbleArea->mZoom;
    char what[160];

    // crossing the middle of a long line in a single move, far from both of its points
    fresh();
    line(left, right, 2*halfWidth);
    sweep(mode, Point(400, 300 - 4*r - halfWidth), Point(400, 300 + 4*r + halfWidth));
    snprintf(what, sizeof(what), "%s: one move across the middle of a long line erases it", name);
    check(mode == MODE_ERASESTROKE ? page->strokeCount() == 0 : page->strokeCount() == 2, what);

    // running along the line's edge, the eraser's own edge inside the ink but nowhere near the centre line
    fresh();
    line(left, right, 2*halfWidth);
    Dim edgeY = 300 - halfWidth - 0.6*r;
    sweep(mode, Point(380, edgeY), Point(420, edgeY));
    snprintf(what, sizeof(what), "%s: touching only the edge of a wide line erases it", name);
    check(mode == MODE_ERASESTROKE ? page->strokeCount() == 0 : page->strokeCount() == 2, what);

    // the same, but with the eraser's edge still clear of the ink
    fresh();
    line(left, right, 2*halfWidth);
    Dim clearY = 300 - halfWidth - 1.2*r;
    sweep(mode, Point(380, clearY), Point(420, clearY));
    snprintf(what, sizeof(what), "%s: an eraser clear of a wide line does not erase it", name);
    check(page->strokeCount() == 1, what);

    // a thin line diagonally ahead of where the eraser stops: 1.13 r from its centre, so not reached - the
    //  old free eraser's square end reached r along both axes and erased it
    fresh();
    line(Point(400 + 0.8*r, 300 + 0.8*r), Point(400 + 0.8*r, 300 + 20*r), 0.2);
    sweep(mode, Point(300, 300), Point(400, 300));
    snprintf(what, sizeof(what), "%s: ink diagonally past the end of the eraser is not erased", name);
    check(page->strokeCount() == 1, what);
  }

  // what the free eraser leaves ends where the eraser's edge was: the cut is r + half width from the
  //  eraser's centre along the centre line, so the remaining round cap is flush with the eraser
  fresh();
  line(left, right, 2*halfWidth);
  {
    const Dim r = ScribbleArea::ERASER_RADIUS/scribbleArea->mZoom;
    sweep(MODE_ERASEFREE, Point(400, 300), Point(400, 301));
    Dim gapLeft = MAX_DIM, gapRight = -MAX_DIM;
    for(Element* s : page->children()) {
      Rect bbox = static_cast<SvgPath*>(s->node)->path()->controlPointRect();
      if(bbox.right < 400) gapLeft = std::min(gapLeft, 400 - bbox.right);
      if(bbox.left > 400) gapRight = std::max(gapRight, bbox.left - 400);
    }
    check(page->strokeCount() == 2, "free eraser: a tap on a line cuts it in two");
    // the polygon approximating the capsule is a hair inside it (0.5% of the radius)
    check(std::abs(gapLeft - (r + halfWidth)) < 0.02*(r + halfWidth)
        && std::abs(gapRight - (r + halfWidth)) < 0.02*(r + halfWidth),
        "free eraser: the cut is r + half width either side of the eraser's centre");
  }

  scribbleDoc->newDocument();
  return nbad;
}

// The default eraser is the ruled stroke eraser, which took a stroke only if the stroke's centre was on the
//  pointer's line and its box reached the x the pointer had reached - so ink of the pointer's line right
//  under the eraser was left when the pointer stopped at its edge or tapped it, while path select (the
//  same capsule test the stroke eraser uses) took it.  Each case runs path select, then the ruled eraser,
//  over the same ink with the same motion: whatever was selected must be erased - for ink of the pointer's
//  own line.  Ink of the next line under the eraser is selected but not erased (ruledEraseLineTest()).
//  The scratch-out took ink by its box's centre; it now takes it by the fraction of its length inside the
//  hull.  Against the code before f65f7a2 the "edge" and "tap" checks and both scratch-out "length" checks
//  fail.
int ScribbleTest::eraseLikeSelectTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: erase like select: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  Page* page = NULL;
  auto polyline = [&](const std::vector<Point>& pts, Dim width) {
    SvgPath* node = new SvgPath();
    node->path()->moveTo(pts.front());
    for(size_t ii = 1; ii < pts.size(); ++ii)
      node->path()->lineTo(pts[ii]);
    node->setAttr<color_t>("fill", Color::NONE);
    setSvgStrokeColor(node, Color::BLACK);
    node->setAttr<float>("stroke-width", width);
    node->setAttr<int>("stroke-linecap", Painter::RoundCap);
    node->addClass(Element::STROKE_PEN_CLASS);
    Element* s = new Element(node);
    page->addStroke(s);
    return s;
  };
  auto fresh = [&]() {
    scribbleDoc->newDocument();
    page = scribbleArea->currPage;
  };
  auto sweep = [&](int mode, Point from, Point to) {
    scribbleMode->setMode(mode);
    at(from, press);
    at(to, INPUTEVENT_MOVE);
    at(to, release);
  };
  auto contains = [&](Element* target) {
    for(Element* s : page->children())
      if(s == target) return true;
    return false;
  };

  scribbleDoc->cfg->set("greedyRuledErase", 1);
  const Dim r = ScribbleArea::ERASER_RADIUS/scribbleArea->mZoom;
  const Dim halfWidth = 1;
  struct Case { const char* name; std::vector<Point> ink; Point from, to; bool sameLine; };
  fresh();
  const RulingFrame frame = page->pageFrame();
  const Dim pitch = frame.yrulingOr(Page::BLANK_Y_RULING);
  auto onLine = [&](int line, Dim fraction, Dim x) {
    return frame.toPage(Point(x, frame.yForLine(line, Page::BLANK_Y_RULING) + fraction*pitch));
  };
  const Dim edgeX = 400 - halfWidth - 0.6*r;
  const Case cases[] = {
    // a short upright stroke from line 6 into line 7, its centre on line 6, crossed in line 7
    //  - selected, but the ruled eraser leaves it: it belongs to line 6
    {"crossing the part of a stroke on the next line", {onLine(6, 0.3, 400), onLine(6, 1.5, 400)},
        onLine(6, 1.3, 360), onLine(6, 1.3, 440), false},
    // an upright stroke reached only with the eraser's edge, the pointer stopping short of it
    {"stopping with the eraser's edge on a stroke", {onLine(6, 0.3, 400), onLine(6, 0.8, 400)},
        onLine(6, 0.5, 340), onLine(6, 0.5, edgeX), true},
    // a tap on a stroke
    {"tapping a stroke", {onLine(6, 0.5, 380), onLine(6, 0.5, 420)}, onLine(6, 0.5, 400), onLine(6, 0.5, 400), true},
    // and one clear of the ink, which neither may take
    {"passing clear of a stroke", {onLine(6, 0.3, 400), onLine(6, 0.8, 400)},
        onLine(6, 0.5, 340), onLine(6, 0.5, 400 - halfWidth - 1.5*r), true},
  };
  for(const Case& testcase : cases) {
    char what[200];
    fresh();
    polyline(testcase.ink, 2*halfWidth);
    sweep(MODE_SELECTPATH, testcase.from, testcase.to);
    bool selected = scribbleArea->currSelection && scribbleArea->currSelection->count() > 0;
    fresh();
    polyline(testcase.ink, 2*halfWidth);
    sweep(MODE_ERASERULED, testcase.from, testcase.to);
    bool erased = page->strokeCount() == 0;
    snprintf(what, sizeof(what), "%s: the ruled eraser erases what path select selects%s (selected %d, erased %d)",
        testcase.name, testcase.sameLine ? "" : " - unless it is another line's", selected, erased);
    check(testcase.sameLine ? selected == erased : !erased, what);
    bool clear = std::strcmp(testcase.name, "passing clear of a stroke") == 0;
    snprintf(what, sizeof(what), "%s: path select %s it", testcase.name, clear ? "does not take" : "takes");
    check(selected != clear, what);
  }

  // scratch-out on lift: 8 passes over x 200..380, y 285..349 (page units at zoom ~1; the recognizer works
  //  in screen pixels, as in shapeSnapTest())
  fresh();
  scribbleDoc->cfg->set("shapeSnapDelay", 0.8f);
  scribbleDoc->cfg->set("liftScratchOut", 1);
  scribbleDoc->cfg->set("liftScratchOutLevel", 2);
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  // half of it under the scribble, its middle (and box centre) far outside: 90 of 610 inside
  Element* longLine = polyline({Point(290, 317), Point(900, 317)}, 2);
  // a ring around the scribble: its box centre is inside, none of its ink
  std::vector<Point> ringPts;
  for(int ii = 0; ii <= 48; ++ii) {
    Dim angle = 2*M_PI*ii/48;
    ringPts.push_back(Point(290 + 200*std::cos(angle), 317 + 200*std::sin(angle)));
  }
  Element* ring = polyline(ringPts, 2);
  // grazed: 3 of 513 inside, under the threshold
  Element* grazed = polyline({Point(377, 300), Point(890, 300)}, 2);
  // a short stroke wholly under it
  Element* word = polyline({Point(260, 300), Point(320, 305)}, 2);
  for(int pass = 0; pass < 8; ++pass) {
    for(int ii = 0; ii <= 20; ++ii) {
      Dim frac = ii/Dim(20);
      Dim x = pass % 2 ? 380 - 180*frac : 200 + 180*frac;
      at(Point(x, 285 + 8*pass + 8*frac), pass == 0 && ii == 0 ? press : INPUTEVENT_MOVE);
    }
  }
  at(Point(200, 349), release);
  check(!contains(word), "scratch-out: a stroke wholly under it is erased");
  check(!contains(longLine), "scratch-out: a long stroke with 15% of its length under it is erased (length, not box centre)");
  check(contains(ring), "scratch-out: a ring around it, with none of its length under it, is left (length, not box centre)");
  check(contains(grazed), "scratch-out: a stroke it grazes (under 2% of its length) is left");

  scribbleDoc->newDocument();
  return nbad;
}

// The eraser's hitbox is the ink: every eraser mode takes (or cuts) a stroke when the ring the user sees -
//  the eraser size picked on its options row - reaches the ink, and not before, exactly as path select does
//  at its radius.  Each case draws a real stroke (thin, thick, pressure), then taps or sweeps parallel to
//  it at 0.95 and at 1.05 of the radius from the ink, measured against the stroke's own flattened geometry
//  (not the eraser's test), at zoom 1 and 2, and at both the default size (7, path select's radius) and the
//  large one (12).  Against the old code: the stroke and ruled erasers ignored the size (always 7), so every
//  "inside" check at size 12 fails; the ruled eraser's range took the stroke on a sweep well clear of it
//  (it reached the line's x range), and the ruled free eraser cut the whole row - the "outside" checks fail.
int ScribbleTest::eraserEdgeTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: eraser edge: %s\n", what); }
  };
  MainWindow* win = ScribbleApp::win;
  if(!win) {
    printf("eraser edge: no main window, skipped\n");
    return 0;
  }
  auto at = [&](Point pagept, int ev, Dim pressure) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, pressure, pen, ev);
    return scr;
  };
  Page* page = NULL;
  auto contains = [&](Element* target) {
    for(Element* s : page->children())
      if(s == target) return true;
    return false;
  };
  // distance from the segment a-b to the ink of s: the flattened path in page coordinates, less half the
  //  stroke width for a stroked path; a filled outline's closing edges count
  auto inkDistance = [](Element* s, Point a, Point b) {
    SvgNode* node = s->node;
    const Path2D& path = *static_cast<SvgPath*>(node)->path();
    Path2D flat = path.isSimple() ? path : path.toFlat();
    Transform2D tf = node->totalTransform();
    if(!tf.isIdentity())
      flat.transform(tf);
    bool stroked = node->getColorAttr("stroke", Color::NONE) != Color::NONE;
    bool filled = node->getColorAttr("fill", Color::NONE) != Color::NONE;
    Dim halfWidth = stroked ? node->getFloatAttr("stroke-width", 1)*tf.avgScale()/2 : 0;
    Dim best2 = MAX_DIM;
    int subpathStart = 0;
    for(int ii = 0; ii < flat.size(); ++ii) {
      if(ii == 0 || flat.command(ii) == Path2D::MoveTo) {
        if(ii > 0 && filled)
          best2 = std::min(best2, segmentDist2(a, b, flat.point(ii - 1), flat.point(subpathStart)));
        subpathStart = ii;
        best2 = std::min(best2, segmentDist2(a, b, flat.point(ii), flat.point(ii)));
      }
      else
        best2 = std::min(best2, segmentDist2(a, b, flat.point(ii - 1), flat.point(ii)));
    }
    if(filled && flat.size() > 0)
      best2 = std::min(best2, segmentDist2(a, b, flat.point(flat.size() - 1), flat.point(subpathStart)));
    return std::sqrt(best2) - halfWidth;
  };
  // the y above the stroke at which a horizontal segment from x0 to x1 is `target` from its ink
  auto yAtDistance = [&](Element* s, Dim x0, Dim x1, Dim target) {
    Dim far = s->bbox().top - 4*target - 20, near = s->bbox().center().y;
    for(int ii = 0; ii < 60; ++ii) {
      Dim mid = (far + near)/2;
      if(inkDistance(s, Point(x0, mid), Point(x1, mid)) > target)
        far = mid;
      else
        near = mid;
    }
    return (far + near)/2;
  };

  struct Ink { const char* name; ScribblePen pen; bool pressure; };
  const Ink inks[] = {
    {"thin", ScribblePen(Color::BLACK, 1, ScribblePen::TIP_ROUND), false},
    {"thick", ScribblePen(Color::BLACK, 10, ScribblePen::TIP_ROUND), false},
    {"pressure", ScribblePen(Color::BLACK, 8, ScribblePen::TIP_ROUND | ScribblePen::WIDTH_PR, 0.8, 2), true},
  };
  struct Tool { const char* name; int mode; };
  const Tool tools[] = { {"path select", MODE_SELECTPATH}, {"stroke eraser", MODE_ERASESTROKE},
      {"ruled eraser", MODE_ERASERULED}, {"free eraser", MODE_ERASEFREE}, {"ruled free eraser", MODE_ERASEFREERULED} };
  // the options row's size presets (mainwindow.cpp ERASER_RADII) by index, and path select's radius
  const int sizeIndex[] = {1, 2};
  const Dim sizeRadius[] = {7, 12};
  const Dim selectRadius = 7;
  // line 4 of a 40 pitch ruling (160..200), right of the 100 margin
  PageProperties ruled(768, 1024, 0, 40, 100);
  const Dim inkY = 190, inkLeft = 150, inkRight = 350;
  const Dim prevZoom = scribbleArea->getZoom();
  scribbleDoc->cfg->set("greedyRuledErase", 1);

  for(int sizeIdx = 0; sizeIdx < 2; ++sizeIdx) {
    win->setEraserWidth(sizeIndex[sizeIdx]);
    for(const Ink& ink : inks) {
      for(Dim zoom : {Dim(1), Dim(2)}) {
        for(const Tool& tool : tools) {
          if(tool.mode == MODE_SELECTPATH && sizeIdx > 0)
            continue;  // its radius is not the eraser's
          const Dim radius = (tool.mode == MODE_SELECTPATH ? selectRadius : sizeRadius[sizeIdx])/zoom;
          for(int tap = 0; tap < 2; ++tap) {
            for(int inside = 0; inside < 2; ++inside) {
              scribbleDoc->newDocument();
              scribbleDoc->setPageProperties(&ruled, true, false, false, false);
              page = scribbleArea->currPage;
              scribbleArea->setZoom(zoom);
              scribbleMode->setMode(MODE_STROKE);
              scribbleDoc->app->setPen(ink.pen);
              for(Dim x = inkLeft; x <= inkRight; x += 5) {
                Dim pressure = ink.pressure ? 0.3 + 0.7*std::sin(M_PI*(x - inkLeft)/(inkRight - inkLeft)) : 1;
                at(Point(x, inkY), x == inkLeft ? press : INPUTEVENT_MOVE, pressure);
              }
              at(Point(inkRight, inkY), release, ink.pressure ? 0.3 : 1);
              Element* stroke = page->strokeCount() == 1 ? *page->children().begin() : NULL;
              char what[240];
              snprintf(what, sizeof(what), "%s stroke at zoom %g: drawn as one stroke", ink.name, zoom);
              if(!stroke) {
                check(false, what);
                continue;
              }
              const Dim x0 = tap ? 250 : 220, x1 = tap ? 250 : 280;
              const Dim fraction = inside ? 0.95 : 1.05;
              const Dim y = yAtDistance(stroke, x0, x1, fraction*radius);
              scribbleMode->setMode(tool.mode);
              Point scr0 = at(Point(x0, y), press, 1);
              Point scr1 = scr0;
              if(!tap)
                scr1 = at(Point(x1, y), INPUTEVENT_MOVE, 1);
              at(Point(x1, y), release, 1);
              bool onScreen = scr0.x > 0 && scr1.x < scribbleArea->getViewWidth() && scr0.y > 0
                  && scr0.y < scribbleArea->getViewHeight();
              bool hit = tool.mode == MODE_SELECTPATH
                  ? scribbleArea->currSelection && scribbleArea->currSelection->count() > 0 : !contains(stroke);
              snprintf(what, sizeof(what), "%s, size %g, %s stroke, zoom %g, %s %s the ink's edge (%.2f r): %s",
                  tool.name, sizeRadius[sizeIdx], ink.name, zoom, tap ? "tap" : "sweep", inside ? "inside" : "outside",
                  fraction, inside ? "hits" : "misses");
              check(onScreen && hit == bool(inside), what);
              scribbleDoc->clearSelection();
            }
          }
        }
      }
    }
  }
  win->setEraserWidth(1);
  scribbleArea->setZoom(prevZoom);
  scribbleDoc->newDocument();
  return nbad;
}

// On ruled paper the ruled erasers take only ink of the pointer's line: a descender of the line above or an
//  ascender of the line below reaching into it is left, though the eraser passes right over it; a tall
//  stroke crossing the line belongs to it and goes.  The line is the one ruled select gives the ink (com for
//  a stroke under 1.75 lines tall).  Against the old code (f65f7a2: the ruled eraser took whatever its
//  capsule touched, whatever line it belonged to; the ruled free eraser cut whatever lay in the row) the
//  "descender" and "ascender" checks of both fail.
int ScribbleTest::ruledEraseLineTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: ruled erase line: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  Page* page = NULL;
  auto polyline = [&](const std::vector<Point>& pts) {
    SvgPath* node = new SvgPath();
    node->path()->moveTo(pts.front());
    for(size_t ii = 1; ii < pts.size(); ++ii)
      node->path()->lineTo(pts[ii]);
    node->setAttr<color_t>("fill", Color::NONE);
    setSvgStrokeColor(node, Color::BLACK);
    node->setAttr<float>("stroke-width", 2);
    node->setAttr<int>("stroke-linecap", Painter::RoundCap);
    node->addClass(Element::STROKE_PEN_CLASS);
    Element* s = new Element(node);
    page->addStroke(s);
    return s;
  };
  auto contains = [&](Element* target) {
    for(Element* s : page->children())
      if(s == target) return true;
    return false;
  };
  scribbleDoc->cfg->set("greedyRuledErase", 1);
  for(int mode : {MODE_ERASERULED, MODE_ERASEFREERULED}) {
    const char* name = mode == MODE_ERASERULED ? "ruled eraser" : "ruled free eraser";
    char what[200];
    scribbleDoc->newDocument();
    PageProperties ruled(768, 1024, 0, 40, 100);
    scribbleDoc->setPageProperties(&ruled, true, false, false, false);
    page = scribbleArea->currPage;
    scribbleArea->resetZoom();
    // pitch 40: line 5 is 200..240; the eraser runs along it at 225
    Element* own = polyline({Point(300, 225), Point(360, 226)});
    Element* descender = polyline({Point(200, 170), Point(201, 222)});  // line 4's (com 196), into line 5
    Element* ascender = polyline({Point(250, 275), Point(251, 228)});  // line 6's (com 251.5), into line 5
    Element* tall = polyline({Point(420, 170), Point(421, 280)});  // 110 tall: lines 4 to 6
    scribbleMode->setMode(mode);
    at(Point(180, 225), press);
    for(Dim x = 190; x <= 440; x += 10)
      at(Point(x, 225), INPUTEVENT_MOVE);
    at(Point(440, 225), release);
    snprintf(what, sizeof(what), "%s: the line's own stroke under the eraser is erased", name);
    check(!contains(own), what);
    snprintf(what, sizeof(what), "%s: a tall stroke crossing the line is erased", name);
    check(!contains(tall), what);
    snprintf(what, sizeof(what), "%s: a descender of the line above reaching into the line is left", name);
    check(contains(descender), what);
    snprintf(what, sizeof(what), "%s: an ascender of the line below reaching into the line is left", name);
    check(contains(ascender), what);
  }
  scribbleDoc->newDocument();
  return nbad;
}

// Ruling regions (rulingregion.h).  runRegionTests() in regiontest.cpp covers the geometry; this is
//  everything that needs a document.  The region used is tilted on purpose: an unrotated region would let
//  every check pass against code that only ever looked at page y.
// Reflow on a page with no margin (a dot grid): words wrapped onto an empty line start where the text does,
//  not at the page edge, and words wrapped onto a line with text are kept a word gap apart - the writer's gap,
//  not one sized from the pitch.  Against the old code the first came out at x = 9 against text at 19, and
//  the second at 11.25 (1.25 x 0.3 x pitch) against a written gap of 17.
int ScribbleTest::reflowIndentTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: reflow: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  const Dim pitch = 30, row = 4*pitch, textLeft = 20;
  // a word of n letters, each a zigzag in the lower part of the row starting at rowTop; returns its right end
  auto word = [&](Dim x, Dim rowTop, int n) {
    scribbleMode->setMode(MODE_STROKE);
    for(int ii = 0; ii < n; ++ii) {
      Dim lx = x + ii*14;
      at(Point(lx, rowTop + 0.35*pitch), press);
      at(Point(lx + 4, rowTop + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 8, rowTop + 0.35*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, rowTop + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, rowTop + 0.85*pitch), release);
    }
    return x + n*14;
  };
  auto onRow = [&](const Element* s, Dim rowTop) { return s->com().y >= rowTop && s->com().y < rowTop + pitch; };

  for(int nextLineText = 0; nextLineText < 2; ++nextLineText) {
    scribbleDoc->newDocument();
    doCommand(ID_RESETZOOM);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    PageProperties props(768, 1024, pitch, pitch, 0, Color::WHITE, Color::BLUE, 1.5);
    scribbleDoc->setPageProperties(&props, true, false, false, false);
    // a full line of 4-letter words 16 apart, and optionally a short word starting the next line
    Dim x = textLeft;
    while(x + 60 < 740) x = word(x, row, 4) + 16;
    std::set<Element*> existing;
    if(nextLineText) {
      word(textLeft, row + pitch, 3);
      for(Element* s : scribbleArea->currPage->children())
        if(onRow(s, row + pitch)) existing.insert(s);
    }
    Dim inkLeft = MAX_DIM, writtenGap = 0;
    for(Element* s : scribbleArea->currPage->children())
      inkLeft = std::min(inkLeft, s->bbox().left);
    {
      // the gap between the first two words' ink: first letter of word 2 minus last letter of word 1
      std::vector<Element*> line;
      for(Element* s : scribbleArea->currPage->children()) if(onRow(s, row)) line.push_back(s);
      writtenGap = line[4]->bbox().left - line[3]->bbox().right;
    }
    // ruled insert space from the gap after the first word, 160 to the right: the line overflows
    Dim px = textLeft + 4*14 + 8;
    scribbleMode->setMode(MODE_INSSPACERULED);
    at(Point(px, row + 0.5*pitch), press);
    for(int ii = 1; ii <= 16; ++ii) at(Point(px + 10*ii, row + 0.5*pitch), INPUTEVENT_MOVE);
    at(Point(px + 160, row + 0.5*pitch), release);

    Dim wrappedLeft = MAX_DIM, wrappedRight = MIN_DIM, existingLeft = MAX_DIM;
    for(Element* s : scribbleArea->currPage->children()) {
      if(!onRow(s, row + pitch)) continue;
      if(existing.count(s))
        existingLeft = std::min(existingLeft, s->bbox().left);
      else {
        wrappedLeft = std::min(wrappedLeft, s->bbox().left);
        wrappedRight = std::max(wrappedRight, s->bbox().right);
      }
    }
    check(wrappedLeft < MAX_DIM, "the overflowing words wrap onto the next line");
    if(!nextLineText)
      check(std::abs(wrappedLeft - inkLeft) < 0.5, "words wrapped onto an empty line start where the text does");
    else {
      check(std::abs(wrappedLeft - inkLeft) < 0.5, "words wrapped onto a line with text start where it did");
      check(std::abs((existingLeft - wrappedRight) - writtenGap) < 0.5,
          "wrapped words are the writer's word gap from the text already on the line");
    }
  }
  scribbleDoc->clearSelection();
  return nbad;
}

// Smart scale ("Resize Handwriting", smart-scale.md) end to end: three full lines of handwriting on lined
//  paper, a paragraph below them after a blank line.  The selection popup's toggle gives the selection its
//  handle; dragging it halfway shrinks the ink onto two lines, on the rules, strokes thinner, and pulls the
//  paragraph below up by the freed line - and one undo puts all of it back.
int ScribbleTest::smartScaleTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: smart scale: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  const Dim pitch = 30, row = 4*pitch, textLeft = 20;
  auto word = [&](Dim x, Dim rowTop, int n) {
    scribbleMode->setMode(MODE_STROKE);
    for(int ii = 0; ii < n; ++ii) {
      Dim lx = x + ii*14;
      at(Point(lx, rowTop + 0.35*pitch), press);
      at(Point(lx + 4, rowTop + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 8, rowTop + 0.35*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, rowTop + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, rowTop + 0.85*pitch), release);
    }
    return x + n*14;
  };
  auto lineOf = [&](const Element* s) { return int(std::floor(s->com().y/pitch)); };

  scribbleDoc->newDocument();
  doCommand(ID_RESETZOOM);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  PageProperties props(768, 1024, 0, pitch, 0, Color::WHITE, Color::BLUE, 1.5);
  scribbleDoc->setPageProperties(&props, true, false, false, false);
  for(int line = 0; line < 3; ++line) {
    Dim x = textLeft;
    while(x + 60 < 740) x = word(x, row + line*pitch, 4) + 16;
  }
  word(textLeft, row + 4*pitch, 4);  // the next paragraph, after a blank line
  std::map<Element*, Rect> before;
  std::vector<Element*> following;
  for(Element* s : scribbleArea->currPage->children()) {
    before[s] = s->bbox();
    if(lineOf(s) == 8) following.push_back(s);
  }
  check(following.size() == 4, "the paragraph below is written");

  scribbleMode->setMode(MODE_SELECTRECT);
  at(Point(5, row + 2), press);
  at(Point(400, row + 50), INPUTEVENT_MOVE);
  at(Point(760, row + 3*pitch - 2), INPUTEVENT_MOVE);
  at(Point(760, row + 3*pitch - 2), release);
  Selection* sel = scribbleArea->currSelection;
  check(sel && sel->count() == int(before.size()) - 4, "the three lines are selected");
  if(!sel)
    return nbad;
  check(scribbleArea->canSmartScale() && !scribbleArea->smartScaleOn(), "smart scale offered, off");
  doCommand(ID_SMARTSCALE);
  check(scribbleArea->smartScaleOn(), "the toggle turns it on");
  RectSelector* selector = sel->selector && sel->selector->offersSmartScale() ?
      static_cast<RectSelector*>(sel->selector) : NULL;
  check(selector != NULL, "a rect selection");
  if(!selector)
    return nbad;
  Rect r = selector->rect();
  check(std::isnan(selector->scaleHandleHit(Point(r.right, r.bottom), false).x),
      "the square scale handles are gone while it is on");
  size_t stepsBefore = scribbleDoc->history->undoSteps();

  // drag the round handle halfway towards the selection's top left
  const Point corner = sel->getBBox().origin(), grip(r.right, r.bottom);
  at(grip, press);
  for(int ii = 1; ii <= 10; ++ii)
    at(grip + (corner - grip)*(0.05*ii), INPUTEVENT_MOVE);
  at(grip + (corner - grip)*0.5, release);

  int lastLine = 0, offRule = 0;
  bool halved = true;
  for(Element* s : sel->strokes) {
    lastLine = std::max(lastLine, lineOf(s));
    // letters end 0.15 pitch above the rule (plus the pen's half width), half that once shrunk on the rule
    Dim fromRule = (lineOf(s) + 1)*pitch - s->bbox().bottom;
    Dim wasFromRule = (std::floor(before[s].bottom/pitch) + 1)*pitch - before[s].bottom;
    if(std::abs(fromRule - 0.5*wasFromRule) > 0.6) ++offRule;
    halved = halved && std::abs(s->bbox().height() - 0.5*before[s].height()) < 0.6;
  }
  check(lastLine == 5, "the three lines shrink onto two");
  check(offRule == 0, "shrunk letters still sit on their rules");
  check(halved, "letters (and their pen width) are half size");
  check(std::all_of(following.begin(), following.end(), [&](Element* s) { return lineOf(s) == 7; }),
      "the paragraph below is pulled up by the freed line");
  check(scribbleArea->smartScaleOn(), "still on after the drag");
  check(scribbleDoc->history->undoSteps() == stepsBefore + 1, "one undo step");

  doCommand(ID_UNDO);
  bool restored = true;
  for(Element* s : scribbleArea->currPage->children())
    restored = restored && before.count(s) && approxEq(s->bbox(), before[s], 0.01);
  check(restored, "one undo puts everything back");
  scribbleDoc->clearSelection();
  return nbad;
}

// The Skip Lines toggle (skippedLineFrame): with it on, reflow wraps to the next *text* line, an underline in
//  a blank line does not pull anything onto it, and vertical steps are two lines; with it off, nothing changes.
//  Default test page: lined, 40 pitch, margin 100.
int ScribbleTest::skippedLinesTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: skipped lines: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  const Dim pitch = 40, textLeft = 110;
  auto lineOf = [&](const Element* s) { return int(std::floor(s->com().y/pitch)); };
  // a word of 4 letters on `line`, starting at x; returns its strokes
  auto word = [&](Dim x, int line) {
    std::vector<Element*> letters;
    scribbleMode->setMode(MODE_STROKE);
    for(int ii = 0; ii < 4; ++ii) {
      Dim lx = x + ii*14, top = line*pitch;
      at(Point(lx, top + 0.35*pitch), press);
      at(Point(lx + 4, top + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 8, top + 0.35*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, top + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, top + 0.85*pitch), release);
      Element* last = NULL;
      for(Element* s : scribbleArea->currPage->children()) last = s;
      letters.push_back(last);
    }
    return letters;
  };
  // a descender: from the bottom of `line` well down into the line below
  auto descender = [&](Dim x, int line) {
    scribbleMode->setMode(MODE_STROKE);
    at(Point(x, line*pitch + 0.8*pitch), press);
    at(Point(x - 2, line*pitch + 1.3*pitch), INPUTEVENT_MOVE);
    at(Point(x - 6, line*pitch + 1.6*pitch), INPUTEVENT_MOVE);
    at(Point(x - 6, line*pitch + 1.6*pitch), release);
  };
  // an underline beneath the first word of `line`, in the upper part of the line below
  auto underline = [&](Dim x, int line) {
    scribbleMode->setMode(MODE_STROKE);
    at(Point(x, (line + 1.15)*pitch), press);
    at(Point(x + 30, (line + 1.2)*pitch), INPUTEVENT_MOVE);
    at(Point(x + 56, (line + 1.15)*pitch), INPUTEVENT_MOVE);
    at(Point(x + 56, (line + 1.15)*pitch), release);
  };
  // line 3 full of words (returns the last one, which must wrap), then two words on each of `others`
  auto setup = [&](const std::vector<int>& others) {
    scribbleDoc->newDocument();
    doCommand(ID_RESETZOOM);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    std::vector<Element*> lastWord;
    for(Dim x = textLeft; x + 60 < 740; x += 4*14 + 16)
      lastWord = word(x, 3);
    for(int line : others) {
      word(textLeft, line);
      word(textLeft + 4*14 + 16, line);
    }
    return lastWord;
  };
  // ruled insert space on line 3 from the gap after the first word, far enough right to overflow
  auto pushRight = [&]() {
    Dim px = textLeft + 4*14 + 8;
    scribbleMode->setMode(MODE_INSSPACERULED);
    at(Point(px, 3*pitch + 0.5*pitch), press);
    for(int ii = 1; ii <= 16; ++ii) at(Point(px + 10*ii, 3*pitch + 0.5*pitch), INPUTEVENT_MOVE);
    at(Point(px + 160, 3*pitch + 0.5*pitch), release);
  };
  auto allOn = [&](const std::vector<Element*>& strokes, int line) {
    for(Element* s : strokes) if(lineOf(s) != line) return false;
    return true;
  };

  const bool wasSkipping = scribbleMode->insSpaceSkipLines;
  scribbleMode->insSpaceSkipLines = true;
  std::vector<Element*> wrapped = setup({5, 7, 9});
  pushRight();
  check(allOn(wrapped, 5), "double spaced: words wrap to the next text line, not the blank one");
  {
    bool blankStaysBlank = true;
    for(Element* s : scribbleArea->currPage->children()) if(lineOf(s) == 4) blankStaysBlank = false;
    check(blankStaysBlank, "double spaced: the blank line stays blank");
  }

  // descenders stay on their line (calcCom leans on a stroke's first point and top), but an underline lies in
  //  the blank line below its word - that is the stray ink the detection has to see past
  wrapped = setup({5, 7, 9});
  descender(300, 3);
  descender(160, 5);
  for(int line : {3, 5, 7}) underline(textLeft, line);
  pushRight();
  check(allOn(wrapped, 5), "double spaced with underlines in the blank lines: still wraps to the next text line");


  // insert space from the margin on double spaced text moves it a text line, i.e. two lines
  setup({5, 7, 9});
  std::vector<Element*> line5;
  for(Element* s : scribbleArea->currPage->children()) if(lineOf(s) == 5) line5.push_back(s);
  scribbleMode->setMode(MODE_INSSPACERULED);
  at(Point(50, 5*pitch + 0.5*pitch), press);
  //  (a step happens when the pen reaches the next text line, as one does on a line without Skip Lines)
  at(Point(50, 5*pitch + 1.0*pitch), INPUTEVENT_MOVE);
  at(Point(50, 5*pitch + 2.5*pitch), INPUTEVENT_MOVE);
  at(Point(50, 5*pitch + 2.5*pitch), release);
  check(!line5.empty() && allOn(line5, 7), "double spaced: vertical insert space steps two lines");

  // pressed on the blank line between two text lines (where you would put the pen to push the text below
  //  down), nothing of the text line above the press moves: the frame used to start half a line above the
  //  pressed line, which on a blank line runs through the middle of the text above and took its letters
  //  (x-height letters sitting on the rule, as handwriting does, so their centre is in the lower half)
  setup({5, 7, 9});
  scribbleMode->setMode(MODE_STROKE);
  for(int ii = 0; ii < 4; ++ii) {
    Dim lx = 600 + ii*14, top = 3*pitch;
    at(Point(lx, top + 0.6*pitch), press);
    at(Point(lx + 4, top + 0.95*pitch), INPUTEVENT_MOVE);
    at(Point(lx + 8, top + 0.6*pitch), INPUTEVENT_MOVE);
    at(Point(lx + 11, top + 0.95*pitch), INPUTEVENT_MOVE);
    at(Point(lx + 11, top + 0.95*pitch), release);
  }
  std::vector<Element*> line3, line5b;
  for(Element* s : scribbleArea->currPage->children()) {
    if(lineOf(s) == 3) line3.push_back(s);
    if(lineOf(s) == 5) line5b.push_back(s);
  }
  scribbleMode->setMode(MODE_INSSPACERULED);
  at(Point(50, 4*pitch + 0.5*pitch), press);
  at(Point(50, 4*pitch + 1.0*pitch), INPUTEVENT_MOVE);
  at(Point(50, 4*pitch + 2.6*pitch), INPUTEVENT_MOVE);
  at(Point(50, 4*pitch + 2.6*pitch), release);
  check(!line3.empty() && allOn(line3, 3), "double spaced, pressed on a blank line: the text line above stays put");
  check(!line5b.empty() && allOn(line5b, 7), "double spaced, pressed on a blank line: the text below moves two lines");

  // Insert Lines dragged UP from the start of a line behaves as without Skip Lines, in text lines: the rest
  //  follows the pen a text line up at once, the text it lands on is only hidden while dragging (back down
  //  restores it), and releasing up there deletes only what the normal tool would.  The reflow used to
  //  refuse any move above line 0 of the gesture's frame - the page top for the normal tool, but the pressed
  //  line itself in the doubled frame - so the text never moved while the line above was hidden, and a
  //  release deleted it.  Run with the toggle off (single spaced, one line) and on (two lines).
  for(bool skip : {false, true}) {
    scribbleMode->insSpaceSkipLines = skip;
    const int step = skip ? 2 : 1, upper = 3, lower = upper + step;
    auto lineStrokes = [&](int line) {
      std::vector<Element*> found;
      for(Element* s : scribbleArea->currPage->children()) if(lineOf(s) == line) found.push_back(s);
      return found;
    };
    auto onPage = [&](const std::vector<Element*>& strokes) {
      for(Element* s : strokes) {
        bool found = false;
        for(Element* t : scribbleArea->currPage->children()) if(t == s) found = true;
        if(!found) return false;
      }
      return true;
    };
    auto movedBy = [&](const std::vector<Element*>& strokes, Dim dy) {
      for(Element* s : strokes) if(std::abs(s->pendingTransform().yoffset() - dy) > 0.5) return false;
      return true;
    };
    for(bool releaseUp : {false, true}) {
      scribbleDoc->newDocument();
      doCommand(ID_RESETZOOM);
      scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
      for(int line : {upper, lower}) { word(textLeft, line); word(textLeft + 4*14 + 16, line); }
      std::vector<Element*> above = lineStrokes(upper), moving = lineStrokes(lower);
      // just left of the line's first word, mid-line: Insert Lines splits there (the whole rest moves)
      const Point pressAt(textLeft - 4, (lower + 0.5)*pitch);
      scribbleMode->setMode(MODE_INSSPACEAUTO);
      at(pressAt, INPUTEVENT_PRESS);
      at(pressAt + Point(0, -10), INPUTEVENT_MOVE);
      at(pressAt + Point(0, -step*pitch), INPUTEVENT_MOVE);
      check(movedBy(moving, -step*pitch), skip ? "skip lines, dragged up: the line follows the pen a text line up"
          : "dragged up: the line follows the pen a line up");
      if(releaseUp) {
        at(pressAt + Point(0, -step*pitch), INPUTEVENT_RELEASE);
        check(!moving.empty() && allOn(moving, upper), skip ? "skip lines, released up: the line moved a text line up"
            : "released up: the line moved a line up");
        continue;
      }
      at(pressAt + Point(0, -10), INPUTEVENT_MOVE);
      at(pressAt, INPUTEVENT_MOVE);
      at(pressAt, INPUTEVENT_RELEASE);
      check(!above.empty() && onPage(above) && allOn(above, upper), skip ?
          "skip lines, dragged up and back: the text line above is restored" : "dragged up and back: the line above is restored");
      check(!moving.empty() && allOn(moving, lower), skip ? "skip lines, dragged up and back: the line is back on its line"
          : "dragged up and back: the line is back on its line");
    }
  }

  // off: the same double spaced text wraps onto the blank line, as ruled insert space always has
  scribbleMode->insSpaceSkipLines = false;
  wrapped = setup({5, 7, 9});
  pushRight();
  check(allOn(wrapped, 4), "toggle off: words wrap to the very next line");

  scribbleMode->insSpaceSkipLines = wasSkipping;
  scribbleDoc->clearSelection();
  return nbad;
}

// Ruled insert space split by direction (MODE_INSSPACEDOWN / MODE_INSSPACERIGHT): the same diagonal drag,
//  from the gap after a line's first word, moves the rest of the line down by whole lines without moving it
//  along the line with Down, and pushes it along the line without leaving it with Right.  The combined
//  MODE_INSSPACERULED does both, so either check fails if the axis is not held.  Then the one offered tool,
//  MODE_INSSPACEAUTO (dead zone: a drift is ignored, a diagonal does both), and Insert Lines' press zones
//  through it.  Default test page: lined, 40 pitch, margin 100.
int ScribbleTest::insSpaceAxisTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: insert space axis: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  const Dim pitch = 40, textLeft = 110;
  auto lineOf = [&](const Element* s) { return int(std::floor(s->com().y/pitch)); };
  auto word = [&](Dim x, int line) {
    std::vector<Element*> letters;
    scribbleMode->setMode(MODE_STROKE);
    for(int ii = 0; ii < 4; ++ii) {
      Dim lx = x + ii*14, top = line*pitch;
      at(Point(lx, top + 0.35*pitch), press);
      at(Point(lx + 4, top + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 8, top + 0.35*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, top + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, top + 0.85*pitch), release);
      Element* last = NULL;
      for(Element* s : scribbleArea->currPage->children()) last = s;
      letters.push_back(last);
    }
    return letters;
  };
  auto allOn = [&](const std::vector<Element*>& strokes, int line) {
    for(Element* s : strokes) if(lineOf(s) != line) return false;
    return true;
  };
  auto leftOf = [&](const std::vector<Element*>& strokes) {
    Dim left = MAX_DIM;
    for(Element* s : strokes) left = std::min(left, s->bbox().left);
    return left;
  };
  const bool wasSkipping = scribbleMode->insSpaceSkipLines;
  scribbleMode->insSpaceSkipLines = false;
  for(int mode : {MODE_INSSPACEDOWN, MODE_INSSPACERIGHT}) {
    scribbleDoc->newDocument();
    doCommand(ID_RESETZOOM);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    std::vector<Element*> first = word(textLeft, 3);
    std::vector<Element*> second = word(textLeft + 4*14 + 16, 3);
    std::vector<Element*> below = word(textLeft, 5);
    const Dim secondLeft = leftOf(second);
    // the same diagonal drag for both: 80 right and two lines down
    Dim px = textLeft + 4*14 + 8;
    scribbleMode->setMode(mode);
    at(Point(px, 3.5*pitch), press);
    for(int ii = 1; ii <= 8; ++ii) at(Point(px + 10*ii, (3.5 + 0.25*ii)*pitch), INPUTEVENT_MOVE);
    at(Point(px + 80, 5.5*pitch), release);
    check(allOn(first, 3), "the word before the press stays where it is");
    if(mode == MODE_INSSPACEDOWN) {
      check(allOn(second, 5), "down: the rest of the line moves down two lines");
      check(std::abs(leftOf(second) - secondLeft) < 0.5, "down: the rest of the line does not move along it");
      check(allOn(below, 7), "down: the text below moves down with it");
    }
    else {
      check(allOn(second, 3), "right: the rest of the line stays on its line");
      check(leftOf(second) > secondLeft + 40, "right: the rest of the line is pushed right");
      check(allOn(below, 5), "right: the text below stays on its line");
    }
  }

  // the one offered tool, MODE_INSSPACEAUTO: the drag picks the axis, a drift along the other is ignored
  //  inside the dead zone, a clear diagonal does both.  Each drag in 8 steps from the gap after a word.
  auto autoDrag = [&](Point from, Dim dx, Dim dy) {
    scribbleMode->setMode(MODE_INSSPACEAUTO);
    at(from, press);
    for(int ii = 1; ii <= 8; ++ii) at(Point(from.x + dx*ii/8, from.y + dy*ii/8), INPUTEVENT_MOVE);
    at(Point(from.x + dx, from.y + dy), release);
  };
  for(int drag = 0; drag < 3; ++drag) {
    scribbleDoc->newDocument();
    doCommand(ID_RESETZOOM);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    std::vector<Element*> first = word(textLeft, 3);
    std::vector<Element*> second = word(textLeft + 4*14 + 16, 3);
    std::vector<Element*> below = word(textLeft, 5);
    const Dim secondLeft = leftOf(second);
    const Point from(textLeft + 4*14 + 8, 3.5*pitch);
    if(drag == 0) {
      // two lines down, drifting 15 right: only down
      autoDrag(from, 15, 2*pitch);
      check(allOn(second, 5) && allOn(below, 7), "auto, down with a drift right: the rest of the line moves down");
      check(std::abs(leftOf(second) - secondLeft) < 0.5, "auto, down with a drift right: it does not move along the line");
    }
    else if(drag == 1) {
      // 80 right, drifting 0.6 of a line down (across the rule below): only right
      autoDrag(from, 80, 0.6*pitch);
      check(allOn(second, 3) && allOn(below, 5), "auto, right with a drift down: nothing changes line");
      check(leftOf(second) > secondLeft + 40, "auto, right with a drift down: the rest of the line is pushed right");
    }
    else {
      // 60 right and two lines down: a diagonal does both
      autoDrag(from, 60, 2*pitch);
      check(allOn(second, 5) && allOn(below, 7), "auto, diagonal: the rest of the line moves down");
      check(leftOf(second) > secondLeft + 30, "auto, diagonal: and along the line");
    }
    check(allOn(first, 3), "auto: the word before the press stays where it is");
  }

  // Insert Lines' zones (second-day report, see insertLinesStart()): a drag straight down or up, with the one
  //  offered tool, which sets up as Insert Lines once the drag is clearly down
  auto downDrag = [&](Point from, Dim dy) {
    scribbleMode->setMode(MODE_INSSPACEAUTO);
    at(from, press);
    for(int ii = 1; ii <= 8; ++ii) at(Point(from.x, from.y + dy*ii/8), INPUTEVENT_MOVE);
    at(Point(from.x, from.y + dy), release);
  };
  auto onPage = [&](const std::vector<Element*>& strokes) {
    for(Element* s : strokes) {
      bool found = false;
      for(Element* t : scribbleArea->currPage->children()) found = found || t == s;
      if(!found) return false;
    }
    return true;
  };
  auto fresh = [&]() {
    scribbleDoc->newDocument();
    doCommand(ID_RESETZOOM);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  };
  const Dim gapX = textLeft + 4*14 + 8;  // between the two words of a line
  {
    // pressed just below the rule above a line, between its words: the whole line moves, not its rest
    fresh();
    std::vector<Element*> first = word(textLeft, 3), second = word(textLeft + 4*14 + 16, 3);
    std::vector<Element*> below = word(textLeft, 5);
    downDrag(Point(gapX, 3*pitch + 3), 2*pitch);
    check(allOn(first, 5) && allOn(second, 5), "near the rule above a line: the whole line moves down");
    check(allOn(below, 7), "near the rule above a line: the text below moves with it");
  }
  // the third-day report: rules A (3) and B (4), text between them.  Near A with text on the line above A,
  //  that line moved nothing (only the text below A did); near B with nothing below, nothing moved at all.
  //  A rule's text is the line above it (sitting on it), the line below only when the line above is blank
  for(Dim offset : { -0.1*pitch, 0.1*pitch }) {
    fresh();
    std::vector<Element*> onA = word(textLeft, 2), onB = word(textLeft, 3);
    downDrag(Point(gapX, 3*pitch + offset), 2*pitch);
    check(allOn(onA, 4) && allOn(onB, 5), offset < 0 ? "just above rule A: the text on A and all below move"
                                                    : "just below rule A: the text on A and all below move");
    fresh();
    onB = word(textLeft, 3);
    downDrag(Point(gapX, 4*pitch + offset), 2*pitch);
    check(allOn(onB, 5), offset < 0 ? "just above rule B, nothing below: the text on B moves"
                                    : "just below rule B, nothing below: the text on B moves");
  }
  {
    // split a line in the middle, then press anywhere left of the rest it put on the next line and drag up:
    //  the rest rejoins its line, and the start of that line (ending left of the split) is not erased
    fresh();
    std::vector<Element*> first = word(textLeft, 3), second = word(textLeft + 4*14 + 16, 3);
    std::vector<Element*> below = word(textLeft, 5);
    downDrag(Point(gapX, 3.5*pitch), pitch);
    check(allOn(first, 3) && allOn(second, 4) && allOn(below, 6), "mid-line: the rest of the line moves to a new line");
    downDrag(Point(textLeft + 20, 4.5*pitch), -pitch);
    check(onPage(first) && onPage(second) && onPage(below), "rejoining a split erases nothing");
    check(onPage(first) && onPage(second) && allOn(first, 3) && allOn(second, 3), "rejoining a split: the line is whole again");
    check(onPage(below) && allOn(below, 5), "rejoining a split: the text below moves back up");
  }
  {
    // Skip Lines, text on lines 3, 5 and 7: pressed between the words but on the blank line 4, the whole
    //  of line 5 moves down a text line - it used to split line 5 at the pen
    // One rule with Skip Lines or without: text on lines 3, 5 and 7, pressed between the words within 1/8
    //  line above or below the rule over line 5 - the whole of line 5 moves down two lines with everything
    //  under it, line 3 stays.  Both toggles, both sides of the rule.
    for(bool skip : { false, true }) {
      for(Dim offset : { -0.1*pitch, 0.1*pitch }) {
        scribbleMode->insSpaceSkipLines = skip;
        fresh();
        std::vector<Element*> above = word(textLeft, 3);
        word(textLeft + 4*14 + 16, 3);
        std::vector<Element*> first = word(textLeft, 5), second = word(textLeft + 4*14 + 16, 5);
        std::vector<Element*> last = word(textLeft, 7);
        downDrag(Point(gapX, 5*pitch + offset), 2*pitch);
        std::string which = std::string(skip ? "skip lines" : "no skip") + (offset < 0 ? ", above rule: " : ", below rule: ");
        check(allOn(above, 3), (which + "the line above stays").c_str());
        check(allOn(first, 7) && allOn(second, 7), (which + "the whole line below moves").c_str());
        check(allOn(last, 9), (which + "everything under it moves").c_str());
      }
    }
    // just past 1/8 line below the rule (the zone used to be 0.2): a split, again the same either way
    for(bool skip : { false, true }) {
      scribbleMode->insSpaceSkipLines = skip;
      fresh();
      std::vector<Element*> left = word(textLeft, 5), right = word(textLeft + 4*14 + 16, 5);
      downDrag(Point(gapX, 5*pitch + 0.18*pitch), 2*pitch);
      check(allOn(left, 5) && allOn(right, 7), skip ? "skip lines, past 1/8 below a rule: split at the pen"
                                                    : "no skip, past 1/8 below a rule: split at the pen");
    }
    scribbleMode->insSpaceSkipLines = true;
    // inside a text line it splits there
    fresh();
    std::vector<Element*> first = word(textLeft, 5);
    std::vector<Element*> second = word(textLeft + 4*14 + 16, 5);
    downDrag(Point(gapX, 5.5*pitch), 2*pitch);
    check(allOn(first, 5) && allOn(second, 7), "skip lines, pressed inside a text line: split at the pen");
    scribbleMode->insSpaceSkipLines = false;
  }
  {
    // a vertical line from line 1 to line 10 at x = 320 splits the page in two columns: Insert Lines pressed
    //  near a rule moves only the pen's side of it, the line stays, and what is below the line's end moves
    const Dim divX = 320, rightX = 340;
    auto divider = [&](Dim top, Dim bottom) {
      scribbleMode->setMode(MODE_STROKE);
      at(Point(divX, top), press);
      for(int ii = 1; ii <= 8; ++ii) at(Point(divX, top + (bottom - top)*ii/8), INPUTEVENT_MOVE);
      at(Point(divX, bottom), release);
      Element* last = NULL;
      for(Element* s : scribbleArea->currPage->children()) last = s;
      return last;
    };
    fresh();
    Element* divLine = divider(1.2*pitch, 10.8*pitch);
    const Rect lineBox = divLine->bbox();
    std::vector<Element*> left3 = word(textLeft, 3), left5 = word(textLeft, 5);
    std::vector<Element*> right3 = word(rightX, 3), right5 = word(rightX, 5);
    std::vector<Element*> under = word(textLeft, 12);
    downDrag(Point(textLeft + 20, 3*pitch + 3), 2*pitch);
    check(allOn(left3, 5) && allOn(left5, 7), "vertical line: the pen's side moves down");
    check(allOn(right3, 3) && allOn(right5, 5), "vertical line: the other side stays");
    check(std::abs(divLine->bbox().top - lineBox.top) < 0.5 && std::abs(divLine->bbox().left - lineBox.left) < 0.5
        && std::abs(divLine->bbox().bottom - lineBox.bottom) < 0.5, "vertical line: the line itself stays");
    check(allOn(under, 14), "vertical line: the text below the line's end moves");
    // dragged back up on the left: the right column, on the lines the left lands on, is not erased
    downDrag(Point(textLeft + 20, 5*pitch + 3), -2*pitch);
    check(onPage(right3) && onPage(right5) && allOn(right3, 3) && allOn(right5, 5),
        "vertical line: dragging up erases nothing on the other side");
    check(onPage(left3) && onPage(left5) && allOn(left3, 3) && allOn(left5, 5), "vertical line: dragged back up");
    // pressed right of the line: only the right side moves
    downDrag(Point(rightX + 20, 3*pitch + 3), pitch);
    check(allOn(right3, 4) && allOn(right5, 6) && allOn(left3, 3) && allOn(left5, 5),
        "vertical line: pressed right of it, only the right side moves");
    // a vertical line starting on the moved line is not a boundary there: it moves with the block
    fresh();
    divLine = divider(3.2*pitch, 10.8*pitch);
    left3 = word(textLeft, 3);
    right3 = word(rightX, 3);
    downDrag(Point(textLeft + 20, 3*pitch + 3), 2*pitch);
    check(allOn(left3, 5) && allOn(right3, 5), "vertical line starting on the moved line: the whole line moves");
    check(std::abs(divLine->bbox().top - (3.2 + 2)*pitch) < 3, "vertical line starting on the moved line: it moves too");
  }
  scribbleMode->insSpaceSkipLines = wasSkipping;
  scribbleDoc->clearSelection();
  return nbad;
}

int ScribbleTest::separatorTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: separators: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  const Dim pitch = 40;
  auto lastElement = [&]() {
    Element* last = NULL;
    for(Element* s : scribbleArea->currPage->children()) last = s;
    return last;
  };
  // a straight pen stroke, drawn in 16 steps
  auto line = [&](Point a, Point b) {
    scribbleMode->setMode(MODE_STROKE);
    at(a, press);
    for(int ii = 1; ii <= 16; ++ii) at(a + (b - a)*(ii/16.0), INPUTEVENT_MOVE);
    at(b, release);
    return lastElement();
  };
  // four zigzag letters 14 apart, each 11 wide, in 0.35 - 0.85 of the band: 53 wide
  auto word = [&](Dim x, int ln) {
    std::vector<Element*> letters;
    scribbleMode->setMode(MODE_STROKE);
    for(int ii = 0; ii < 4; ++ii) {
      Dim lx = x + ii*14, top = ln*pitch;
      at(Point(lx, top + 0.35*pitch), press);
      at(Point(lx + 4, top + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 8, top + 0.35*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, top + 0.85*pitch), INPUTEVENT_MOVE);
      at(Point(lx + 11, top + 0.85*pitch), release);
      letters.push_back(lastElement());
    }
    return letters;
  };
  auto lineOf = [&](const Element* s) { return int(std::floor(s->com().y/pitch)); };
  auto allOn = [&](const std::vector<Element*>& strokes, int ln) {
    for(Element* s : strokes) if(lineOf(s) != ln) return false;
    return true;
  };
  auto fresh = [&]() {
    scribbleDoc->newDocument();
    doCommand(ID_RESETZOOM);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    PageProperties props(768, 1024, 0, pitch, 0, Color::WHITE, Color::BLUE, 1.5);
    scribbleDoc->setPageProperties(&props, true, false, false, false);
  };
  // a "/" diagonal from (760, 60) to (160, 360): x = 880 - 2y, so it moves 80 left per line
  auto diagX = [](Dim y) { return 880 - 2*y; };
  auto diagonal = [&]() { return line(Point(760, 60), Point(160, 360)); };
  const bool wasEnding = RuledSelector::separatorEndsSection;

  {
    // ruled select from line 3 to 4 beside a shallow "/" (x = 720 - 2y, 80 left per line): a word of
    //  letters slanting up to the right like the line, its last letter's foot 6 left of the line, so all of
    //  its ink is on the left - but its box's right edge is right of the line's least x over the band (its
    //  x at the band's bottom), which is where the selection used to end.  A word right of the line stays
    //  out.
    fresh();
    line(Point(600, 60), Point(120, 300));
    auto slanted = [&](Dim x, int ln) {
      std::vector<Element*> letters;
      scribbleMode->setMode(MODE_STROKE);
      for(int ii = 0; ii < 4; ++ii) {
        Dim lx = x + ii*14, top = ln*pitch;
        at(Point(lx, top + 0.85*pitch), press);
        at(Point(lx + 5, top + 0.6*pitch), INPUTEVENT_MOVE);
        at(Point(lx + 11, top + 0.35*pitch), INPUTEVENT_MOVE);
        at(Point(lx + 11, top + 0.35*pitch), release);
        letters.push_back(lastElement());
      }
      return letters;
    };
    // feet at y 154 and 194, where the line is at x 412 and 332; its least x over the bands is 400 and 320
    std::vector<Element*> near3 = slanted(412 - 6 - 42, 3), near4 = slanted(332 - 6 - 42, 4);
    std::vector<Element*> far3 = word(480, 3);
    std::vector<Element*> left3 = word(110, 3);
    scribbleMode->setMode(MODE_SELECTRULED);
    at(Point(100, 3.5*pitch), press);
    for(int ii = 1; ii <= 8; ++ii) at(Point(100 + 75*ii, 3.5*pitch + pitch*ii/8), INPUTEVENT_MOVE);
    at(Point(700, 4.5*pitch), release);
    Selection* sel = scribbleArea->currSelection;
    auto selected = [&](const std::vector<Element*>& strokes) {
      for(Element* s : strokes) if(!sel || s->selection() != sel) return false;
      return true;
    };
    auto noneSelected = [&](const std::vector<Element*>& strokes) {
      for(Element* s : strokes) if(sel && s->selection() == sel) return false;
      return true;
    };
    check(selected(left3), "ruled select beside a diagonal: the text is selected");
    check(selected(near3), "ruled select beside a diagonal: writing close to it on the first line is selected");
    check(selected(near4), "ruled select beside a diagonal: writing close to it on the next line is selected");
    check(noneSelected(far3), "ruled select beside a diagonal: writing on the other side is not");
    scribbleDoc->clearSelection();

    // Insert Space in Line pushing the line right: the slanted word, its foot 14 left of the line, still
    //  fits after a 1 unit push (reflow keeps half a word gap, 6, from the line) - it used to wrap at once,
    //  its box being right of the line's least x over the band - and wraps once pushed past it
    fresh();
    line(Point(600, 60), Point(120, 300));
    word(110, 3);
    std::vector<Element*> slant = slanted(412 - 14 - 42, 3);
    auto pushRight = [&](Dim dx) {
      scribbleMode->setMode(MODE_INSSPACERULED);
      const Point from(110 + 53 + 8, 3.5*pitch);
      at(from, press);
      for(int ii = 1; ii <= 8; ++ii) at(from + Point(dx*ii/8, 0), INPUTEVENT_MOVE);
      at(from + Point(dx, 0), release);
    };
    pushRight(1);
    check(allOn(slant, 3), "reflow beside a diagonal: writing that still fits at its height stays on the line");
    pushRight(60);
    bool clear = allOn(slant, 4);
    for(Element* s : slant) clear = clear && s->bbox().right < 720 - 2*s->bbox().bottom;
    check(clear, "reflow beside a diagonal: pushed past it, the writing wraps to the next line, clear of it");
    scribbleDoc->clearSelection();
  }

  // Insert Lines pressed on the rule above line 3, one line down
  auto downDrag = [&](Point from, Dim dy) {
    scribbleMode->setMode(MODE_INSSPACEAUTO);
    at(from, press);
    for(int ii = 1; ii <= 8; ++ii) at(Point(from.x, from.y + dy*ii/8), INPUTEVENT_MOVE);
    at(Point(from.x, from.y + dy), release);
  };
  for(bool ending : {true, false}) {
    // a long horizontal line along rule 6, text above and below it (the pref, set after the new document,
    //  which reloads the config into the flag)
    fresh();
    RuledSelector::separatorEndsSection = ending;
    std::vector<Element*> l3 = word(110, 3), l4 = word(110, 4), l7 = word(110, 7);
    Element* rule6 = line(Point(100, 6*pitch), Point(700, 6*pitch));
    const Rect ruleBox = rule6->bbox();
    downDrag(Point(130, 3*pitch + 3), pitch);
    check(allOn(l3, 4) && allOn(l4, 5), "horizontal separator: the text above it moves down");
    if(ending) {
      check(allOn(l7, 7), "horizontal separator: the text below it stays (the end of the page)");
      check(approxEq(rule6->bbox(), ruleBox, 0.5), "horizontal separator: the line itself stays");
    }
    else
      check(allOn(l7, 8), "horizontal separator, turned off: everything below moves as before");
  }
  {
    // an underlined word is not a separator: the underline is short, so what is below still moves
    fresh();
    RuledSelector::separatorEndsSection = true;
    std::vector<Element*> l3 = word(110, 3), l7 = word(110, 7);
    line(Point(105, 4*pitch), Point(170, 4*pitch));
    downDrag(Point(130, 3*pitch + 3), pitch);
    check(allOn(l3, 4) && allOn(l7, 8), "an underline is not a separator");
  }

  {
    // Resize Handwriting beside the diagonal: three lines written up to it, grown by 1.2.  The text used to
    //  fill every line to the first line's right end, across the diagonal on the lines below; and what is
    //  below moved in both columns
    fresh();
    Element* diag = diagonal();
    std::vector<Element*> text;
    for(int ln = 3; ln <= 5; ++ln) {
      for(Dim x = 20; x + 53 + 6 < diagX((ln + 1)*pitch); x += 53 + 16) {
        std::vector<Element*> w = word(x, ln);
        text.insert(text.end(), w.begin(), w.end());
      }
    }
    std::vector<Element*> belowLeft = word(20, 8), belowRight = word(300, 8);
    scribbleMode->setMode(MODE_SELECTRECT);
    at(Point(5, 3*pitch + 2), press);
    at(Point(400, 4*pitch), INPUTEVENT_MOVE);
    at(Point(700, 6*pitch - 2), INPUTEVENT_MOVE);
    at(Point(700, 6*pitch - 2), release);
    Selection* sel = scribbleArea->currSelection;
    check(sel && sel->count() == int(text.size()) && diag->selection() != sel, "smart scale: the text is selected");
    if(sel) {
      doCommand(ID_SMARTSCALE);
      RectSelector* selector = sel->selector && sel->selector->offersSmartScale() ?
          static_cast<RectSelector*>(sel->selector) : NULL;
      if(selector) {
        Rect r = selector->rect();
        const Point corner = sel->getBBox().origin(), grip(r.right, r.bottom);
        at(grip, press);
        for(int ii = 1; ii <= 4; ++ii)
          at(grip + (grip - corner)*(0.05*ii), INPUTEVENT_MOVE);
        at(grip + (grip - corner)*0.2, release);
        int crossing = 0, grown = 0;
        for(Element* s : text) {
          Rect box = s->bbox();
          // a "/" is furthest left at the box's bottom, so the bottom right corner is the test
          if(box.right > diagX(box.bottom)) ++crossing;
          if(box.height() > 1.2*20) ++grown;
        }
        check(grown == int(text.size()), "smart scale beside a diagonal: the text grew");
        check(crossing == 0, "smart scale beside a diagonal: grown text stays left of the diagonal");
        check(lineOf(belowLeft.front()) > 8 && allOn(belowLeft, lineOf(belowLeft.front())),
            "smart scale beside a diagonal: the column below moves down");
        check(allOn(belowRight, 8), "smart scale beside a diagonal: the other column below stays");
      }
      else
        check(false, "smart scale: a rect selection");
    }
    scribbleDoc->clearSelection();
  }
  RuledSelector::separatorEndsSection = wasEnding;
  return nbad;
}

int ScribbleTest::imageSaveCacheTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: image save cache: %s\n", what); }
  };
  auto saved = [](SvgNode* node) {
    MemStream strm;
    SvgWriter::save(node, strm);
    return std::string(strm.data(), strm.size());
  };
  float savedImageScale = SvgWriter::DEFAULT_SAVE_IMAGE_SCALED;
  SvgWriter::DEFAULT_SAVE_IMAGE_SCALED = 1;  // savePicScaled
  // 400 px shown 100 units wide: the writer shrinks it on every save
  Image image(400, 400, Image::PNG);
  unsigned int* pixels = image.pixels();
  for(int y = 0; y < 400; ++y) {
    for(int x = 0; x < 400; ++x)
      pixels[y*400 + x] = 0xFF000000 | (x*255/399) | ((y*255/399) << 8) | (((x + y)%256) << 16);
  }
  std::unique_ptr<SvgImage> node(new SvgImage(std::move(image), Rect::wh(100, 100)));
  std::string first = saved(node.get());
  check(first.find("data:image/png;base64,") != std::string::npos, "the image is saved inline");
  check(node->saveCache.contentId == node->m_image.contentId && !node->saveCache.data.empty(),
      "a rescaled image is cached after a save");
  check(saved(node.get()) == first, "an unchanged image is saved the same again");

  // each change is saved anew, and a copy of the node (no cache) saves exactly the same bytes
  node->m_image.fill(0xFF2040C0);  // fill() invalidates
  std::string filled = saved(node.get());
  check(filled != first, "changed pixels are saved, not the cached image");
  check(saved(std::unique_ptr<SvgNode>(node->clone()).get()) == filled, "changed pixels: same bytes as uncached");
  for(int y = 0; y < 400; ++y)
    node->m_image.pixels()[y*400 + y] = 0xFFFFFFFF;
  node->m_image.invalidate();
  std::string diagonal = saved(node.get());
  check(diagonal != filled, "pixels changed in place then invalidate()d are saved anew");
  node->srcRect = Rect::ltrb(0, 0, 200, 400);
  std::string cropped = saved(node.get());
  check(cropped != diagonal, "a new crop is saved anew");
  check(saved(std::unique_ptr<SvgNode>(node->clone()).get()) == cropped, "a crop: same bytes as uncached");
  node->setSize(Rect::wh(40, 80));
  std::string smaller = saved(node.get());
  check(smaller != cropped, "a new displayed size is saved anew");
  check(saved(std::unique_ptr<SvgNode>(node->clone()).get()) == smaller, "a new size: same bytes as uncached");
  SvgWriter::DEFAULT_SAVE_IMAGE_SCALED = savedImageScale;
  return nbad;
}

int ScribbleTest::rulingRegionTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: ruling region: %s\n", what); }
  };
  // input is in screen coordinates; everything checked is in page coordinates
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  auto elementAt = [&](int idx) -> Element* {
    int ii = 0;
    for(Element* s : scribbleArea->currPage->children()) { if(ii++ == idx) return s; }
    return NULL;
  };
  auto stroke = [&](const std::vector<Point>& pts) -> Element* {
    scribbleMode->setMode(MODE_STROKE);
    at(pts.front(), press);
    for(size_t ii = 1; ii < pts.size(); ++ii) at(pts[ii], INPUTEVENT_MOVE);
    at(pts.back(), release);
    Element* last = NULL;
    for(Element* s : scribbleArea->currPage->children()) last = s;
    return last;
  };
  auto pathOf = [](Element* s) { return *static_cast<SvgPath*>(s->node)->path(); };

  scribbleDoc->newDocument();
  Page* page = scribbleArea->currPage;
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  // ink written before the region: the region must still go *under* it
  Element* before = stroke({Point(150, 300), Point(250, 305)});

  Element* region = scribbleArea->addRulingRegion(Rect::ltrb(100, 200, 400, 440));
  check(region && region->isRulingRegion(), "the region tool makes a ruling region");
  if(!region) return nbad;
  // tilt it by 0.3 rad about its centre, with a 30 unit pitch; the ink written before it stays where it is
  RulingRegionParams params = region->regionParams();
  params.yRuling = 30;
  params.transform(Transform2D().rotate(0.3, Point(250, 320)));
  scribbleArea->setSelRegionParams(params);
  scribbleDoc->clearSelection();
  check(elementAt(0) == region && elementAt(1) == before, "a region goes below ink written before it");
  check(region->layer() == scribbleDoc->currentLayer(), "a region is on the layer it was made on");

  RulingFrame frame = region->regionParams().frame(region);
  Point inside = frame.toPage(frame.toLocal(Point(250, 320)));
  check(page->rulingAt(inside).region == region, "rulingAt() inside the region is the region's ruling");
  check(page->rulingAt(Point(700, 800)).region == NULL, "rulingAt() outside it is the page's");

  // *** the requirement: a centre-on-line stroke in a tilted region runs along the region's line ***
  int line = frame.line(inside, Page::BLANK_Y_RULING);
  Dim centre = (line + 0.5)*30;
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND | ScribblePen::CENTER_ON_LINE));
  Element* centred = stroke({frame.toPage(Point(60, centre - 9)), frame.toPage(Point(160, centre + 11)),
      frame.toPage(Point(220, centre + 4))});
  {
    Path2D path = pathOf(centred);
    bool ok = path.size() >= 2;
    for(int ii = 0; ii < path.size(); ++ii)
      ok = ok && std::abs(frame.toLocal(path.point(ii)).y - centre) < 1E-3;
    check(ok, "a centre-on-line stroke in a tilted region lies on the middle of the region's line");
    check(ok && std::abs(frame.toLocal(path.point(path.size()-1)).x - 220) < 1E-3,
        "...and still follows the pen along the line");
  }

  // snap to grid: onto the region's grid, not the page's
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND | ScribblePen::SNAP_TO_GRID));
  Element* snapped = stroke({frame.toPage(Point(47, 71)), frame.toPage(Point(107, 131))});
  {
    Path2D path = pathOf(snapped);
    Point l0 = frame.toLocal(path.point(0));
    // the region has no x ruling, so the grid is square at the y pitch
    check(std::abs(l0.x - 30*std::round(l0.x/30)) < 1E-3 && std::abs(l0.y - 30*std::round(l0.y/30)) < 1E-3,
        "a snap-to-grid stroke in a region snaps to the region's (tilted) grid");
  }
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));

  // a second stroke two lines down, for ruled select to leave alone
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND | ScribblePen::CENTER_ON_LINE));
  Element* lower = stroke({frame.toPage(Point(60, centre + 60)), frame.toPage(Point(200, centre + 60))});
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));

  // ruled select along one of the region's (tilted) lines takes that line's ink and nothing else
  scribbleMode->setMode(MODE_SELECTRULED);
  at(frame.toPage(Point(40, centre)), press);
  at(frame.toPage(Point(150, centre)), INPUTEVENT_MOVE);
  at(frame.toPage(Point(260, centre)), INPUTEVENT_MOVE);
  at(frame.toPage(Point(260, centre)), release);
  {
    Selection* sel = scribbleArea->currSelection;
    bool hasCentred = sel && centred->isSelected(sel);
    check(hasCentred, "ruled select along a tilted region line selects the ink on that line");
    check(sel && !lower->isSelected(sel), "...but not the ink two lines further down the region");
    check(sel && !region->isSelected(sel), "...and never the region itself");
  }
  scribbleDoc->clearSelection();

  // the region is out of reach of ink selection and erasers
  scribbleDoc->doCommand(ID_SELALL);
  check(scribbleArea->currSelection && !region->isSelected(scribbleArea->currSelection),
      "Select All takes the ink but not the region");
  scribbleDoc->clearSelection();
  int ncount = page->strokeCount();
  scribbleMode->setMode(MODE_ERASESTROKE);
  // across a stretch of the region's paper with no ink on it
  at(frame.toPage(Point(250, 200)), press);  at(frame.toPage(Point(290, 205)), INPUTEVENT_MOVE);
  at(frame.toPage(Point(290, 205)), release);
  check(page->strokeCount() == ncount && region->node->parent(), "the stroke eraser does not erase a region");

  // moving the region carries its ink, as one undo step; undo takes both back
  Point centredStart = pathOf(centred).point(0);
  Point cornerStart = region->regionParams().corners[0];
  Point beforeStart = pathOf(before).point(0);
  scribbleArea->selectRegion(region);
  size_t steps = scribbleDoc->history->undoSteps();
  scribbleMode->setMode(MODE_STROKE);
  // press away from every handle and from the button: the middle of the region
  Point grab = frame.toPage(Point(150, 90));
  at(grab, press);
  at(grab + Point(20, 30), INPUTEVENT_MOVE);
  at(grab + Point(40, 60), INPUTEVENT_MOVE);
  at(grab + Point(40, 60), release);
  auto offsetOf = [&](Element* s, Point start) { return pathOf(s).point(0) + Point(s->node->getTransform().xoffset(),
      s->node->getTransform().yoffset()) - start; };
  check(approxEq(region->regionParams().corners[0] - cornerStart, Point(40, 60), 1E-3), "the region moved");
  check(approxEq(offsetOf(centred, centredStart), Point(40, 60), 1E-3), "...and carried the ink inside it");
  check(approxEq(offsetOf(before, beforeStart), Point(40, 60), 1E-3),
      "...including ink written before the region was made");
  check(scribbleDoc->history->undoSteps() == steps + 1, "moving a region and its ink is one undo step");
  scribbleDoc->clearSelection();
  scribbleDoc->doUndoRedo(false);
  check(approxEq(region->regionParams().corners[0], cornerStart, 1E-3)
      && approxEq(offsetOf(centred, centredStart), Point(0, 0), 1E-3), "undo puts the region and its ink back");

  // the size handle makes more paper, not bigger lines: the outline grows - by different amounts each
  //  way - while the ruling and the ink inside stay exactly where they were
  {
    scribbleArea->selectRegion(region);
    RulingRegionParams start = region->regionParams();
    auto localSize = [](const RulingRegionParams& rp) {
      RulingFrame f = rp.frame();
      Rect r;
      for(Point p : rp.corners) r.rectUnion(f.toLocal(p));
      return Point(r.width(), r.height());
    };
    Point size0 = localSize(start);
    Point handle = scribbleArea->regionSelector ? scribbleArea->regionSelector->scaleHandlePos() : Point(NaN, NaN);
    Point drag = frame.toPageDir(Point(60, 20));
    steps = scribbleDoc->history->undoSteps();
    scribbleMode->setMode(MODE_STROKE);
    at(handle, press);
    at(handle + drag*0.5, INPUTEVENT_MOVE);
    at(handle + drag, INPUTEVENT_MOVE);
    at(handle + drag, release);
    const RulingRegionParams& now = region->regionParams();
    check(approxEq(localSize(now) - size0, Point(60, 20), 1E-2), "the size handle stretches the outline, freely");
    check(std::abs(now.yRuling - start.yRuling) < 1E-6 && approxEq(now.origin, start.origin, 1E-6)
        && std::abs(now.angle - start.angle) < 1E-9, "...without scaling or moving the lines");
    check(approxEq(offsetOf(centred, centredStart), Point(0, 0), 1E-3), "...or the ink on them");
    check(scribbleDoc->history->undoSteps() == steps + 1, "resizing a region is one undo step");
    scribbleDoc->clearSelection();
    scribbleDoc->doUndoRedo(false);
    check(approxEq(localSize(region->regionParams()), size0, 1E-3), "undo puts the old size back");
  }

  // the red handle is the lines' anchor: it stops at the outline and the lines stop with it.  Dragged into
  //  the top-left corner and on past it, nothing moves past either edge; from the corner, a drag up-left
  //  moves nothing, and a drag right-and-up slides the dot (and the lines) along the top edge only
  {
    scribbleArea->selectRegion(region);
    RegionSelector* sel = scribbleArea->regionSelector;
    check(sel != NULL, "the region is selected for the origin drag");
    if(sel) {
      RulingRegionParams start = region->regionParams();
      // the top-left corner in the region's (tilted) frame
      Point corner = start.corners[0];
      for(Point p : start.corners) {
        Point lp = frame.toLocal(p), lc = frame.toLocal(corner);
        if(lp.x + lp.y < lc.x + lc.y) corner = p;
      }
      Point dot = sel->originHandlePos();
      Point beyond = corner + frame.toPageDir(Point(-70, -55));
      size_t steps0 = scribbleDoc->history->undoSteps();
      scribbleMode->setMode(MODE_STROKE);
      at(dot, press);
      at(corner, INPUTEVENT_MOVE);
      at(beyond, INPUTEVENT_MOVE);
      at(beyond, release);
      check(approxEq(region->regionParams().origin - start.origin, corner - dot, 1E-3),
          "dragged into a corner and past it, the lines stop where the dot stops (at the corner)");
      check(approxEq(sel->originHandlePos(), corner, 1E-3), "...and the dot sits in the corner");
      check(scribbleDoc->history->undoSteps() == steps0 + 1, "dragging the origin handle is one undo step");
      // from the corner, outward both ways: nothing moves
      Point origin2 = region->regionParams().origin;
      Point out = corner + frame.toPageDir(Point(-40, -30));
      at(corner, press);
      at(corner + frame.toPageDir(Point(-20, -15)), INPUTEVENT_MOVE);
      at(out, INPUTEVENT_MOVE);
      at(out, release);
      check(approxEq(region->regionParams().origin, origin2, 1E-3),
          "from the corner, a drag out past both edges moves no line");
      // along the top edge and up past it: only the slide along the edge counts
      Point along = corner + frame.toPageDir(Point(60, -40));
      at(corner, press);
      at(corner + frame.toPageDir(Point(30, -20)), INPUTEVENT_MOVE);
      at(along, INPUTEVENT_MOVE);
      at(along, release);
      check(approxEq(region->regionParams().origin - origin2, frame.toPageDir(Point(60, 0)), 1E-3),
          "along an edge and past it, the lines move only along the edge, with the dot");
      check(approxEq(sel->originHandlePos(), corner + frame.toPageDir(Point(60, 0)), 1E-3),
          "...and the dot stays on the edge");
      scribbleDoc->clearSelection();
      while(scribbleDoc->history->undoSteps() > steps0)
        scribbleDoc->doUndoRedo(false);
      check(approxEq(region->regionParams().origin, start.origin, 1E-6), "undo puts the lines back");
    }
  }

  // deleting a region keeps its ink
  ncount = page->strokeCount();
  scribbleArea->selectRegion(region);
  scribbleArea->deleteSelection();
  check(!region->node->parent() && page->strokeCount() == ncount - 1, "deleting a region removes the region only");
  check(page->rulingAt(inside).region == NULL, "...and the page's ruling applies there again");
  scribbleDoc->doUndoRedo(false);
  check(elementAt(0) == region, "undoing the delete puts the region back below the ink");

  // Replaying a region's add with no recorded sibling - what a sync rebase does when the region was added
  //  to an empty page - must still put it below ink that arrived since, not on top of it.
  {
    scribbleDoc->newDocument();
    Page* pg = scribbleArea->currPage;
    Element* rg = scribbleArea->addRulingRegion(Rect::ltrb(100, 200, 400, 440));
    scribbleDoc->clearSelection();
    Element* ink = stroke({Point(150, 300), Point(250, 305)});
    // the item a region added to an empty page records: no sibling to go before
    StrokeAddedItem added(rg, pg, NULL);
    added.undo();
    added.redo();
    int ii = 0;
    for(Element* s : pg->children()) { if(s == rg) break; ++ii; }
    check(ii == 0 && ink->node->parent(), "a region re-added with no recorded sibling lands below ink, not on top");
  }

  // save and reload
  {
    scribbleDoc->newDocument();
    Element* rg = scribbleArea->addRulingRegion(Rect::ltrb(100, 200, 400, 440));
    RulingRegionParams p = rg->regionParams();
    p.transform(Transform2D().rotate(-0.2, Point(250, 320)));
    p.xRuling = 25;
    p.dotRadius = 1.5;
    p.opaque = false;
    p.outline = true;
    scribbleArea->setSelRegionParams(p);
    scribbleDoc->clearSelection();
    stroke({Point(150, 300), Point(250, 305)});
    std::string file = outPath + "/region_roundtrip_out.html";
    check(scribbleDoc->saveDocument(file.c_str()), "saving a document with a region succeeds");
    scribbleDoc->newDocument();
    check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading it succeeds");
    removeFile(file.c_str());
    Element* back = elementAt(0);
    check(back && back->isRulingRegion(), "the region is still a region, and still first, after a reload");
    if(back && back->isRulingRegion()) {
      const RulingRegionParams& q = back->regionParams();
      bool same = q.corners.size() == p.corners.size() && std::abs(q.angle - p.angle) < 1E-6
          && std::abs(q.xRuling - 25) < 1E-4 && std::abs(q.yRuling - p.yRuling) < 1E-4
          && std::abs(q.dotRadius - 1.5) < 1E-4 && !q.opaque && q.outline && approxEq(q.origin, p.origin, 1E-3);
      for(size_t ii = 0; same && ii < q.corners.size(); ++ii)
        same = approxEq(q.corners[ii], p.corners[ii], 1E-3);
      check(same, "outline, ruling, dots, paper and border all survive save/reload");
      scribbleDoc->doCommand(ID_SELALL);
      check(scribbleArea->currSelection && !back->isSelected(scribbleArea->currSelection),
          "a reloaded region is still out of reach of Select All");
      scribbleDoc->clearSelection();
    }
  }

  // the sync wire: what a region edit serializes reproduces it on the receive path
  {
    Element* rg = elementAt(0);
    if(rg && rg->isRulingRegion()) {
      rg->uuid = 424242;
      std::unique_ptr<ScribbleSync> sync(new ScribbleSync(scribbleDoc));
      sync->strokemap[rg->uuid] = rg;
      RulingRegionParams p = rg->regionParams();
      p.yRuling = 44;
      p.corners[2] = p.corners[2] + Point(30, 20);
      scribbleArea->selectRegion(rg);
      scribbleArea->setSelRegionParams(p);
      scribbleDoc->clearSelection();
      MemStream strm;
      RegionChangedItem(rg, scribbleArea->currPage).serialize(strm);  // the live (edited) state
      std::string wire(strm.data(), strm.size());
      scribbleDoc->doUndoRedo(false);
      check(std::abs(rg->regionParams().yRuling - 44) > 1, "the local edit is undone");
      std::string xml = "<undo uuid='78' user='peer'>" + wire + "</undo>";
      pugi::xml_document doc;
      check(doc.load_buffer(xml.data(), xml.size()), "the region item is well-formed XML");
      pugi::xml_node itemnode = doc.child("undo").first_child();
      sync->processItem(itemnode);
      check(std::abs(rg->regionParams().yRuling - 44) < 1E-6
          && approxEq(rg->regionParams().corners[2], p.corners[2], 1E-3), "a peer's region edit applies");
    }
    else
      check(false, "no region to test sync with");
  }

  // A Paper Patch follows layer order: made on an upper layer it draws over an image on a lower (locked)
  //  layer - a scan put on its own locked layer is exactly what a patch is for.  Regions used to be on
  //  no layer at all, first in the page, so every image on every layer covered them.
  {
    scribbleDoc->newDocument();
    Page* lpage = scribbleArea->currPage;
    const int base = scribbleDoc->currentLayer();
    auto indexOf = [lpage](const Element* target) {
      int idx = 0;
      for(Element* s : lpage->children()) { if(s == target) return idx; ++idx; }
      return -1;
    };
    scribbleDoc->startAction(scribbleArea->currPageNum);
    Element* scan = new Element(new SvgImage(Image(8, 8), Rect::ltwh(50, 50, 400, 400)));
    lpage->addStroke(scan);
    scribbleDoc->endAction();
    int top = scribbleDoc->addLayer("Top");
    scribbleDoc->setCurrentLayer(top);
    check(scribbleDoc->setLayerLocked(base, true), "the scan's layer can be locked");
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    Element* ink = stroke({Point(150, 300), Point(250, 305)});
    Element* patch = scribbleArea->addRulingRegion(Rect::ltrb(100, 200, 400, 440));
    scribbleDoc->clearSelection();
    check(patch && patch->layer() == top, "a patch made on the upper layer is on that layer");
    check(patch && indexOf(patch) > indexOf(scan), "a patch on an upper layer draws over a lower layer's image");
    check(patch && indexOf(patch) < indexOf(ink), "...and still under the ink of its own layer");
    // undo replay re-homes it the same way
    scribbleDoc->doUndoRedo(false);
    check(patch && !patch->node->parent(), "undo takes the patch away");
    scribbleDoc->doUndoRedo(true);
    check(patch && patch->node->parent() && indexOf(patch) > indexOf(scan) && indexOf(patch) < indexOf(ink),
        "undo and redo put the patch back between the image and the ink");
    // a marker drawn under (layerFirstElement) goes above the patch, not behind its paper
    Element* under = lpage->layerFirstElement(top);
    check(under == ink, "draw-under on the patch's layer lands above the patch");
    // On the image's own layer the patch goes over an image bigger than it (the scan it is laid on) and
    //  under one smaller than it (a sticker on the patch) - by area, Page::imageUnderRegion().  Every
    //  check below that has the patch above an image fails against the old rule, which put a patch at
    //  the bottom of its layer's run whatever was there.
    scribbleDoc->setLayerLocked(base, false);
    scribbleDoc->setCurrentLayer(base);
    Element* lowPatch = scribbleArea->addRulingRegion(Rect::ltrb(100, 500, 400, 600));  // 30000 vs 160000
    scribbleDoc->clearSelection();
    check(lowPatch && lowPatch->layer() == base && indexOf(lowPatch) > indexOf(scan),
        "a patch on the image's own layer draws over an image bigger than it");
    check(lpage->regions().size() == 2, "regions() finds patches on every layer");
    if(lowPatch) {
      scribbleDoc->doUndoRedo(false);
      check(!lowPatch->node->parent(), "undo takes the patch on the image's layer away");
      scribbleDoc->doUndoRedo(true);
      check(lowPatch->node->parent() && indexOf(lowPatch) > indexOf(scan),
          "...and redo puts it back over the bigger image, not at the bottom of the layer");
      // an image added after the patch: a bigger one goes under it, a smaller one over it
      scribbleDoc->startAction(scribbleArea->currPageNum);
      Element* scan2 = new Element(new SvgImage(Image(8, 8), Rect::ltwh(60, 380, 350, 350)));  // 122500
      lpage->addStroke(scan2, NULL, base);
      scribbleDoc->endAction();
      check(indexOf(lowPatch) > indexOf(scan2), "a bigger image added later goes under the patch");
      scribbleDoc->startAction(scribbleArea->currPageNum);
      Element* sticker = new Element(new SvgImage(Image(8, 8), Rect::ltwh(150, 520, 30, 30)));  // 900
      lpage->addStroke(sticker, NULL, base);
      scribbleDoc->endAction();
      check(indexOf(sticker) > indexOf(lowPatch) && indexOf(lowPatch) > indexOf(scan2),
          "a smaller image stays over the patch, which stays over the bigger ones");
      scribbleDoc->doUndoRedo(false);  // sticker
      scribbleDoc->doUndoRedo(false);  // scan2
      check(!scan2->node->parent() && indexOf(lowPatch) > indexOf(scan), "undoing the images keeps the patch over the scan");
      scribbleDoc->doUndoRedo(true);
      scribbleDoc->doUndoRedo(true);
      check(scan2->node->parent() && sticker->node->parent() && indexOf(lowPatch) > indexOf(scan2)
          && indexOf(sticker) > indexOf(lowPatch), "redoing them restacks the patch between the two again");
      // resized bigger than every image of the layer it drops under all of them; undo lifts it back
      scribbleArea->selectRegion(lowPatch);
      RulingRegionParams grown = lowPatch->regionParams();
      grown.corners = {Point(20, 20), Point(620, 20), Point(620, 760), Point(20, 760)};  // 444000
      scribbleArea->setSelRegionParams(grown);
      scribbleDoc->clearSelection();
      check(indexOf(lowPatch) < indexOf(scan) && indexOf(lowPatch) < indexOf(scan2)
          && indexOf(lowPatch) < indexOf(sticker), "a patch grown past the images drops under them");
      scribbleDoc->doUndoRedo(false);
      check(indexOf(lowPatch) > indexOf(scan2) && indexOf(lowPatch) < indexOf(sticker),
          "undoing the resize puts the patch back between the big and small images");
    }
    // and its "..." button obeys the lock: from another layer a locked layer's patch is out of reach
    check(lowPatch && scribbleArea->regionButtonHit(scribbleArea->regionButtonPos(lowPatch), false) == lowPatch,
        "a patch's button is reachable on its own layer");
    scribbleDoc->setCurrentLayer(top);
    scribbleDoc->setLayerLocked(base, true);
    check(lowPatch && scribbleArea->regionButtonHit(scribbleArea->regionButtonPos(lowPatch), false) == NULL,
        "a locked layer's patch has no button from another layer");
  }

  scribbleDoc->newDocument();
  return nbad;
}

// Convert to Subpage (docs/agent/ruling-regions.md).  The placement itself is checked in regiontest.cpp; this
//  is the document side: what lands on the new page, where, on which layer, and that undo gives back the
//  original page.
// Uneven Paper Patch (ruling-regions.md): a tilted patch whose marks leave a gap.  rulingAt() answers with
//  the uneven frame, centre on line centres in each band's own height, ruled select takes one uneven line,
//  insert space moves ink by one *uneven* line, the marks are one undo step, and they survive save and
//  reload next to the even fallback an older build reads.  The marks are 0, 20, 40 | gap | 190, 220, 250
//  (true local y from the first): the gap lies between spacings of 20 and 30, so it is filled with six
//  spacings 20, 22, ... 30 (lines at 60, 82, 106, 132, 160) and the median pitch is 26 - a value no band
//  near the top has, so code that still steps by yRuling lands visibly off.
int ScribbleTest::unevenRegionTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: uneven patch: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  auto stroke = [&](const std::vector<Point>& pts) -> Element* {
    scribbleMode->setMode(MODE_STROKE);
    at(pts.front(), press);
    for(size_t ii = 1; ii < pts.size(); ++ii) at(pts[ii], INPUTEVENT_MOVE);
    at(pts.back(), release);
    Element* last = NULL;
    for(Element* s : scribbleArea->currPage->children()) last = s;
    return last;
  };
  auto pathOf = [](Element* s) { return *static_cast<SvgPath*>(s->node)->path(); };
  auto findRegion = [&]() -> Element* {
    Element* found = NULL;
    for(Element* s : scribbleArea->currPage->children()) { if(s->isRulingRegion()) found = s; }
    return found;
  };

  scribbleDoc->newDocument();
  Page* page = scribbleArea->currPage;
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
  Element* region = scribbleArea->addRulingRegion(Rect::ltrb(100, 200, 500, 640));
  check(region && region->isRulingRegion(), "a patch is made");
  if(!region) return nbad;
  RulingRegionParams params = region->regionParams();
  params.transform(Transform2D().rotate(0.2, Point(300, 420)));
  scribbleArea->setSelRegionParams(params);
  // marks from 30 below the patch's top edge, in its own (tilted) frame
  RulingFrame tilted = params.frame();
  Dim top = MAX_DIM;
  for(const Point& corner : params.corners) top = std::min(top, tilted.toLocalAffine(corner).y);
  params.setLineMarks({top + 30, top + 50, top + 70, top + 220, top + 250, top + 280});
  size_t steps = scribbleDoc->history->undoSteps();
  scribbleArea->setSelRegionParams(params);
  check(scribbleDoc->history->undoSteps() == steps + 1, "setting marks is one undo step");
  scribbleDoc->clearSelection();

  const std::vector<Dim> expectLines = {0, 20, 40, 60, 82, 106, 132, 160, 190, 220, 250};
  const std::vector<Dim> lines = region->regionParams().unevenLineYs();
  bool linesOk = lines.size() == expectLines.size();
  for(size_t ii = 0; linesOk && ii < lines.size(); ++ii) linesOk = std::abs(lines[ii] - expectLines[ii]) < 1E-6;
  check(linesOk, "the gap is filled 20, 22, ... 30, both marks kept");
  check(std::abs(region->regionParams().yRuling - 26) < 1E-6, "the nominal pitch is the median spacing, 26");

  // undo takes the marks off (even lines), redo puts them back
  scribbleDoc->doUndoRedo(false);
  check(!region->regionParams().isUneven(), "undo of the marks gives even lines again");
  scribbleDoc->doUndoRedo(true);
  check(region->regionParams().isUneven() && region->regionParams().unevenLineYs() == lines, "redo brings the marks back");
  scribbleDoc->clearSelection();

  RulingFrame affineFrame = region->regionParams().frame();
  auto pagePt = [&](Dim x, Dim trueY) { return affineFrame.toPageAffine(Point(x, trueY)); };
  RulingFrame frame = page->rulingAt(pagePt(150, 205));
  check(frame.region == region && frame.isUneven(), "rulingAt() in the patch is its uneven frame");
  check(frame.line(pagePt(150, 205), Page::BLANK_Y_RULING) == 8, "a point 205 down is on line 8 (190..220)");
  check(frame.line(pagePt(150, 30), Page::BLANK_Y_RULING) == 1, "a point 30 down is on line 1 (20..40)");
  check(std::abs(frame.lineHeightAt(pagePt(150, 205), 40) - 30) < 1E-6
      && std::abs(frame.lineHeightAt(pagePt(150, 30), 40) - 20) < 1E-6, "each band reports its own height");

  // centre on line: in band 8 the middle is 205, in band 1 it is 30 - each band's own middle
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND | ScribblePen::CENTER_ON_LINE));
  auto centredAt = [&](Dim pressY, Dim wantY, const char* what) {
    Element* s = stroke({pagePt(60, pressY), pagePt(160, pressY + 5), pagePt(240, pressY + 3)});
    Path2D path = pathOf(s);
    bool ok = path.size() >= 2;
    for(int ii = 0; ii < path.size(); ++ii)
      ok = ok && std::abs(frame.toLocalAffine(path.point(ii)).y - wantY) < 1E-3;
    check(ok, what);
    return s;
  };
  Element* wide = centredAt(197, 205, "centre on line in a 30 tall band runs 15 below its top line");
  // offset +1 puts a 6 wide stroke's top edge on the top line: 3 below it in a band of any height.  Worked
  //  in line space (pitch 26) instead it would land 3/26 of the band down: 3.46 in a 30 band, 2.31 in a 20
  {
    ScribblePen offsetPen(Color::BLACK, 6, ScribblePen::TIP_ROUND | ScribblePen::CENTER_ON_LINE);
    offsetPen.setCenterOffset(1);
    scribbleDoc->app->setPen(offsetPen);
    centredAt(197, 193, "centre offset in a 30 tall band is measured in page units (3 below the line)");
    centredAt(24, 23, "centre offset in a 20 tall band is measured in page units (3 below the line)");
    scribbleDoc->doUndoRedo(false);
    scribbleDoc->doUndoRedo(false);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND | ScribblePen::CENTER_ON_LINE));
  }
  Element* narrow = centredAt(24, 30, "centre on line in a 20 tall band runs 10 below its top line");
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));

  // ruled select along band 8 takes that line's ink only
  scribbleMode->setMode(MODE_SELECTRULED);
  at(pagePt(40, 205), press);
  at(pagePt(150, 205), INPUTEVENT_MOVE);
  at(pagePt(280, 205), INPUTEVENT_MOVE);
  at(pagePt(280, 205), release);
  {
    Selection* sel = scribbleArea->currSelection;
    check(sel && wide->isSelected(sel) && !narrow->isSelected(sel), "ruled select takes the ink of one uneven line");
  }
  scribbleDoc->clearSelection();

  // insert space one line down: the stroke centred in band 1 (20..40) goes to the middle of band 2 (40..60),
  //  20 down - not the nominal 26
  {
    Point startCom = narrow->com();
    Selection* sel = new Selection(page, Selection::STROKEDRAW_NONE);
    sel->ruling = frame;
    sel->strokes.push_back(narrow);
    sel->insertSpace(0, 1);
    Dim moved = frame.toLocalAffine(narrow->com()).y - frame.toLocalAffine(startCom).y;
    check(std::abs(moved - 20) < 1E-3, "insert space moves ink down by its own line's height (20, not 26)");
    sel->insertSpace(0, -1);
    check(approxEq(narrow->com(), startCom, 1E-3), "...and back up by the same line");
    sel->strokes.clear();
    delete sel;
  }

  // save and reload: the marks come back, and the even attributes an older build reads are the median
  //  pitch from the first mark
  RulingRegionParams saved = region->regionParams();
  std::string file = outPath + "/uneven_patch_out.html";
  check(scribbleDoc->saveDocument(file.c_str()), "saving succeeds");
  {
    Element* reg = findRegion();
    // (a numeric attribute: getStringAttr would not see it)
    Dim yr = reg ? reg->node->getFloatAttr("__rryruling", 0) : 0;
    const char* marks = reg ? reg->node->getStringAttr("__rrlines") : NULL;
    check(std::abs(yr - 26) < 1E-6, "the file's __rryruling is the median pitch (what an older build draws)");
    check(marks && std::string(marks) == "0 20 40 190 220 250", "the file's __rrlines are the marks, from the first");
  }
  scribbleDoc->newDocument();
  check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading succeeds");
  removeFile(file.c_str());
  {
    Element* reg = findRegion();
    auto near = [](const std::vector<Dim>& a, const std::vector<Dim>& b) {
      bool same = a.size() == b.size();
      for(size_t ii = 0; same && ii < a.size(); ++ii) same = std::abs(a[ii] - b[ii]) < 1E-4;
      return same;
    };
    check(reg && near(reg->regionParams().lineMarks, saved.lineMarks) && near(reg->regionParams().unevenLineYs(), saved.unevenLineYs())
        && approxEq(reg->regionParams().origin, saved.origin, 1E-4), "marks and lines survive save and reload");
  }
  scribbleDoc->newDocument();
  return nbad;
}

// The Uneven toggle (RulingRegionParams::setUneven, MainWindow::setSelRegionUneven) and every ruled tool on
//  an uneven patch and on the same patch with Uneven turned off.  An unrotated patch over (20, 120)-(748,
//  1000) on a page lined at 30; marks 30, 70, 110 | 410, 470, 530 below its top edge, i.e. lines 150 +
//  0, 40, 80, 120, 164, 212, 264, 320, 380, 440, 500 (the gap between 40 and 60 filled 40, 44, ... 60) and
//  60 apart after that; median pitch 52.  Off, the patch is even at 52 from the first mark (y 150): what an
//  older build draws, and what every tool must then act on.
int ScribbleTest::unevenToolsTest()
{
  int nbad = 0;
  std::string state = "uneven";
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: uneven tools (%s): %s\n", state.c_str(), what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  auto lastElement = [&]() -> Element* {
    Element* last = NULL;
    for(Element* s : scribbleArea->currPage->children()) last = s;
    return last;
  };
  auto stroke = [&](const std::vector<Point>& pts) -> Element* {
    scribbleMode->setMode(MODE_STROKE);
    at(pts.front(), press);
    for(size_t ii = 1; ii < pts.size(); ++ii) at(pts[ii], INPUTEVENT_MOVE);
    at(pts.back(), release);
    return lastElement();
  };
  auto findRegion = [&]() -> Element* {
    Element* found = NULL;
    for(Element* s : scribbleArea->currPage->children()) { if(s->isRulingRegion()) found = s; }
    return found;
  };
  auto near = [](const std::vector<Dim>& a, const std::vector<Dim>& b) {
    bool same = a.size() == b.size();
    for(size_t ii = 0; same && ii < a.size(); ++ii) same = std::abs(a[ii] - b[ii]) < 1E-4;
    return same;
  };
  const Dim firstLine = 150, evenPitch = 52;
  const std::vector<Dim> unevenYs = {0, 40, 80, 120, 164, 212, 264, 320, 380, 440, 500};
  const std::vector<Dim> markYs = {0, 40, 80, 380, 440, 500};
  bool uneven = true;
  // page y of the top rule of band k, as the state under test draws it
  auto lineTop = [&](int k) -> Dim {
    if(!uneven) return firstLine + evenPitch*k;
    if(k < 0) return firstLine + 40*k;
    if(k < int(unevenYs.size())) return firstLine + unevenYs[k];
    return firstLine + 500 + 60*(k - 10);
  };
  auto bandOf = [&](Dim y) {
    int k = -1;
    while(k < 40 && lineTop(k + 1) <= y) ++k;
    return k;
  };
  // the panel's MainWindow functions act on the app's active area, so they are used only when that is this
  //  one; the toggle itself goes through ScribbleArea::setSelRegionUneven, which MainWindow calls
  MainWindow* win = ScribbleApp::win && scribbleDoc->app->activeArea() == scribbleArea ? ScribbleApp::win : NULL;
  auto setUneven = [&](Element* region, bool on) {
    scribbleArea->selectRegion(region);
    scribbleArea->setSelRegionUneven(on);
    scribbleDoc->clearSelection();
  };
  auto makePatch = [&]() -> Element* {
    scribbleDoc->newDocument();
    doCommand(ID_RESETZOOM);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    PageProperties props(768, 1024, 0, 30, 0, Color::WHITE, Color::BLUE, 1.5);
    scribbleDoc->setPageProperties(&props, true, false, false, false);
    Element* region = scribbleArea->addRulingRegion(Rect::ltrb(20, 120, 748, 1000));
    if(!region) return NULL;
    RulingRegionParams params = region->regionParams();
    params.setLineMarks({30, 70, 110, 410, 470, 530});
    scribbleArea->setSelRegionParams(params);
    scribbleDoc->clearSelection();
    if(!uneven)
      setUneven(region, false);
    return region;
  };
  // a word of n zigzag letters in band k from x, in the lower part of the band as handwriting sits
  auto word = [&](Dim x, int k, int n) {
    std::vector<Element*> letters;
    Dim top = lineTop(k), height = lineTop(k + 1) - top;
    for(int ii = 0; ii < n; ++ii) {
      Dim lx = x + ii*14;
      letters.push_back(stroke({Point(lx, top + 0.35*height), Point(lx + 4, top + 0.85*height),
          Point(lx + 8, top + 0.35*height), Point(lx + 11, top + 0.85*height)}));
    }
    return letters;
  };

  // --- the toggle itself, on the uneven patch
  {
    uneven = true;
    Element* region = makePatch();
    check(region && region->regionParams().isUneven(), "a patch with marks is uneven");
    if(!region) return nbad;
    RulingRegionParams before = region->regionParams();
    size_t steps = scribbleDoc->history->undoSteps();
    setUneven(region, false);
    const RulingRegionParams& off = region->regionParams();
    check(scribbleDoc->history->undoSteps() == steps + 1, "turning Uneven off is one undo step");
    check(!off.isUneven() && off.lineMarks.empty(), "off, the patch is even (no active marks)");
    check(near(off.inactiveMarks, markYs), "off, the marks are kept with the patch");
    check(std::abs(off.yRuling - evenPitch) < 1E-6 && approxEq(off.origin, before.origin, 1E-6),
        "off, the lines are even at the median pitch from the first mark");
    RulingFrame frame = scribbleArea->currPage->rulingAt(Point(300, 400));
    check(frame.region == region && !frame.isUneven() && std::abs(frame.yRuling - evenPitch) < 1E-6,
        "rulingAt() then gives the even frame");
    if(win) {
      scribbleArea->selectRegion(region);
      Point edgeTop, edgeBottom;
      std::vector<Dim> marks;
      check(win->selRegionMarks(edgeTop, edgeBottom, &marks, NULL) && marks.empty(),
          "the panel sees no marks, so it shows the even controls");
      check(win->selRegionUnevenState() == (1 | 4), "the panel sees kept marks");
      scribbleDoc->clearSelection();
    }
    setUneven(region, false);
    check(scribbleDoc->history->undoSteps() == steps + 1, "turning it off again adds no undo step");

    scribbleDoc->doUndoRedo(false);
    check(region->regionParams().isUneven() && near(region->regionParams().lineMarks, markYs)
        && region->regionParams().inactiveMarks.empty(), "undo makes it uneven again");
    scribbleDoc->doUndoRedo(true);
    check(!region->regionParams().isUneven() && near(region->regionParams().inactiveMarks, markYs), "redo turns it off");

    // the even lines slid and rescaled while off (spacing slider about a handle at y 400): the origin
    //  moves, the pattern must not
    {
      RulingRegionParams params = region->regionParams();
      params.setPitchesAbout(Point(300, 400), 0, 30);
      scribbleArea->selectRegion(region);
      scribbleArea->setSelRegionParams(params);
      scribbleDoc->clearSelection();
      check(std::abs(region->regionParams().yRuling - 30) < 1E-6
          && !approxEq(region->regionParams().origin, before.origin, 1), "the even lines rescale while off");
    }
    steps = scribbleDoc->history->undoSteps();
    setUneven(region, true);
    check(scribbleDoc->history->undoSteps() == steps + 1, "turning Uneven on is one undo step");
    {
      const RulingRegionParams& on = region->regionParams();
      check(on.isUneven() && on.inactiveMarks.empty() && near(on.lineMarks, markYs)
          && approxEq(on.origin, before.origin, 1E-4), "on, the same marks are back where they were on the page");
      check(near(on.unevenLineYs(), unevenYs) && std::abs(on.yRuling - before.yRuling) < 1E-6,
          "on, the same lines");
    }
    setUneven(region, true);
    check(scribbleDoc->history->undoSteps() == steps + 1, "turning it on again adds no undo step");
    scribbleDoc->doUndoRedo(false);
    check(!region->regionParams().isUneven() && std::abs(region->regionParams().yRuling - 30) < 1E-6,
        "undo of on: even at the slid spacing again");
    scribbleDoc->doUndoRedo(true);

    // a move of the patch (transform) while off carries the kept marks along
    setUneven(region, false);
    {
      RulingRegionParams params = region->regionParams();
      params.transform(Transform2D::translating(0, 37));
      scribbleArea->selectRegion(region);
      scribbleArea->setSelRegionParams(params);
      scribbleDoc->clearSelection();
    }
    setUneven(region, true);
    check(approxEq(region->regionParams().origin, before.origin + Point(0, 37), 1E-4)
        && near(region->regionParams().lineMarks, markYs), "a patch moved while off brings its marks along");
    {
      RulingRegionParams params = region->regionParams();
      params.transform(Transform2D::translating(0, -37));
      scribbleArea->selectRegion(region);
      scribbleArea->setSelRegionParams(params);
      scribbleDoc->clearSelection();
    }

    // another kind keeps the marks too, and Uneven on makes it lined with them again
    if(win) {
      scribbleArea->selectRegion(region);
      win->setSelRegionKind(1);  // REGION_SQUARED
      check(!region->regionParams().isUneven() && region->regionParams().xRuling > 0
          && near(region->regionParams().inactiveMarks, markYs), "Squared keeps the marks, unused");
      win->setSelRegionUneven(true);
      check(region->regionParams().isUneven() && region->regionParams().xRuling == 0
          && near(region->regionParams().lineMarks, markYs), "Uneven on is lined with the same marks");
      scribbleDoc->clearSelection();
    }

    // the sync wire carries the kept marks
    {
      setUneven(region, false);
      region->uuid = 434343;
      std::unique_ptr<ScribbleSync> sync(new ScribbleSync(scribbleDoc));
      sync->strokemap[region->uuid] = region;
      MemStream strm;
      RegionChangedItem(region, scribbleArea->currPage).serialize(strm);
      std::string wire(strm.data(), strm.size());
      scribbleDoc->doUndoRedo(false);
      check(region->regionParams().isUneven(), "the local off is undone");
      std::string xml = "<undo uuid='79' user='peer'>" + wire + "</undo>";
      pugi::xml_document doc;
      check(doc.load_buffer(xml.data(), xml.size()), "the region item is well-formed XML");
      pugi::xml_node itemNode = doc.child("undo").first_child();
      sync->processItem(itemNode);
      check(!region->regionParams().isUneven() && near(region->regionParams().inactiveMarks, markYs)
          && approxEq(region->regionParams().inactiveMarksOrigin, before.origin, 1E-3), "a peer's Uneven off keeps the marks");
      scribbleDoc->doUndoRedo(true);  // the local history's redo, so it ends in the off state too
    }

    // save while off: __rrlines gone, the kept marks in their own attributes, even fallback; reload, on
    std::string file = outPath + "/uneven_off_out.html";
    check(scribbleDoc->saveDocument(file.c_str()), "saving succeeds");
    {
      Element* reg = findRegion();
      const char* active = reg ? reg->node->getStringAttr("__rrlines") : NULL;
      const char* kept = reg ? reg->node->getStringAttr("__rrlinesoff") : NULL;
      const char* keptAt = reg ? reg->node->getStringAttr("__rrlinesoffat") : NULL;
      check(!active || !active[0], "off, the file has no __rrlines (an older build sees an even patch)");
      check(kept && std::string(kept) == "0 40 80 380 440 500" && keptAt && keptAt[0],
          "off, the file keeps the marks in __rrlinesoff / __rrlinesoffat");
      check(reg && std::abs(reg->node->getFloatAttr("__rryruling", 0) - evenPitch) < 1E-6, "__rryruling is the even pitch");
    }
    scribbleDoc->newDocument();
    check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reloading succeeds");
    removeFile(file.c_str());
    {
      Element* reg = findRegion();
      check(reg && !reg->regionParams().isUneven() && near(reg->regionParams().inactiveMarks, markYs),
          "reloaded, still off with the marks kept");
      if(reg) {
        setUneven(reg, true);
        check(reg->regionParams().isUneven() && near(reg->regionParams().unevenLineYs(), unevenYs)
            && approxEq(reg->regionParams().origin, before.origin, 1E-3), "reloaded, Uneven on restores the lines");
      }
    }
  }

  // --- undo persistence of both steps
  {
    std::string prevDir = UndoPersist::dir;
    bool prevEnabled = UndoPersist::enabled;
    UndoPersist::dir = outPath + "/undo-history/";
    UndoPersist::enabled = true;
    std::string file = outPath + "/uneven_persist_out.html";
    removeFile(UndoPersist::sidecarPath(file));
    uneven = true;
    Element* region = makePatch();
    if(region) {
      setUneven(region, false);
      setUneven(region, true);
      setUneven(region, false);
      size_t nUndo = scribbleDoc->history->undoSteps();
      check(scribbleDoc->saveDocument(file.c_str()), "saving with history succeeds");
      scribbleDoc->newDocument();
      check(scribbleDoc->openDocument(file.c_str()) == Document::LOAD_OK, "reopening with history succeeds");
      check(scribbleDoc->history->undoSteps() == nUndo, "the toggle steps are restored");
      Element* reg = findRegion();
      if(reg && scribbleDoc->history->undoSteps() == nUndo) {
        check(!reg->regionParams().isUneven() && near(reg->regionParams().inactiveMarks, markYs), "reopened: off");
        scribbleDoc->doUndoRedo(false);
        check(reg->regionParams().isUneven() && near(reg->regionParams().lineMarks, markYs), "persisted undo: on again");
        scribbleDoc->doUndoRedo(false);
        check(!reg->regionParams().isUneven() && near(reg->regionParams().inactiveMarks, markYs),
            "persisted undo: off with the kept marks");
      }
    }
    scribbleDoc->newDocument();
    removeFile(file);
    removeFile(UndoPersist::sidecarPath(file));
    UndoPersist::dir = prevDir;
    UndoPersist::enabled = prevEnabled;
  }

  // --- every ruled tool, on the uneven patch and with Uneven turned off
  for(int pass = 0; pass < 2; ++pass) {
    uneven = pass == 0;
    state = uneven ? "uneven" : "turned off";
    Element* region = makePatch();
    if(!region) { check(false, "no patch"); continue; }
    Page* page = scribbleArea->currPage;
    RulingFrame frame = page->rulingAt(Point(300, 400));
    check(frame.region == region && frame.isUneven() == uneven, "rulingAt() is the patch's frame in this state");
    bool bandsOk = true;
    for(int k = 0; k < 12; ++k) {
      Point mid(300, (lineTop(k) + lineTop(k + 1))/2);
      bandsOk = bandsOk && frame.line(mid, Page::BLANK_Y_RULING) == k
          && std::abs(frame.lineHeightAt(mid, 40) - (lineTop(k + 1) - lineTop(k))) < 1E-6;
    }
    check(bandsOk, "line numbers and band heights");

    // marker centre on line: the middle of the band pressed in (band 4: 164..212 uneven, 358..410 even)
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND | ScribblePen::CENTER_ON_LINE));
    {
      Dim top = lineTop(4), mid = (lineTop(4) + lineTop(5))/2;
      Element* s = stroke({Point(100, top + 6), Point(200, top + 9), Point(300, top + 4)});
      Path2D path = *static_cast<SvgPath*>(s->node)->path();
      bool ok = path.size() >= 2;
      for(int ii = 0; ii < path.size(); ++ii) ok = ok && std::abs(path.point(ii).y - mid) < 1E-3;
      check(ok, "the marker runs along the middle of its band");
      scribbleDoc->doUndoRedo(false);
    }
    // tape centre on line: the strip's middle is the band's middle, band 6 (264..320 / 462..514)
    {
      scribbleDoc->app->setPen(ScribblePen(Color::BLUE, 12,
          ScribblePen::TIP_FLAT | ScribblePen::TAPE | ScribblePen::CENTER_ON_LINE));
      Dim top = lineTop(6), mid = (lineTop(6) + lineTop(7))/2;
      Element* tape = stroke({Point(100, top + 5), Point(250, top + 12), Point(400, top + 8)});
      check(tape && std::abs(tape->bbox().center().y - mid) < 0.5, "the tape is centred on its band");
      if(tape) scribbleDoc->doUndoRedo(false);
    }
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));

    // ink: a line of words in band 4, one word in band 5 and one in band 3
    std::vector<Element*> band4, band5, band3;
    for(Dim x = 40; x + 60 < 720; x += 72) {
      std::vector<Element*> letters = word(x, 4, 4);
      band4.insert(band4.end(), letters.begin(), letters.end());
    }
    band5 = word(40, 5, 3);
    band3 = word(40, 3, 3);
    auto allInBand = [&](const std::vector<Element*>& letters, int k) {
      return std::all_of(letters.begin(), letters.end(), [&](Element* s) { return bandOf(s->com().y) == k; });
    };
    check(allInBand(band4, 4) && allInBand(band5, 5) && allInBand(band3, 3), "the words are written in their bands");

    // ruled select of band 4 takes that line only
    scribbleMode->setMode(MODE_SELECTRULED);
    Dim mid4 = (lineTop(4) + lineTop(5))/2;
    at(Point(30, mid4), press);
    at(Point(400, mid4), INPUTEVENT_MOVE);
    at(Point(740, mid4), INPUTEVENT_MOVE);
    at(Point(740, mid4), release);
    {
      Selection* sel = scribbleArea->currSelection;
      bool ok = sel && sel->count() == int(band4.size());
      for(Element* s : band4) ok = ok && s->isSelected(sel);
      check(ok, "ruled select takes the ink of one line");
    }
    scribbleDoc->clearSelection();

    // ruled eraser's filter: band 4 ink belongs to line 4, band 3 and 5 ink does not
    check(inkBelongsToLines(frame, 4, 4, band4.front()) && !inkBelongsToLines(frame, 4, 4, band5.front())
        && !inkBelongsToLines(frame, 4, 4, band3.front()), "the ruled eraser's line filter");

    // insert space one line down by Selection::insertSpace: band 5's word moves into band 6
    {
      Selection* sel = new Selection(page, Selection::STROKEDRAW_NONE);
      sel->ruling = frame;
      sel->strokes.assign(band5.begin(), band5.end());
      sel->insertSpace(0, 1);
      check(allInBand(band5, 6), "insert space moves a word one line down");
      sel->insertSpace(0, -1);
      check(allInBand(band5, 5), "...and back");
      sel->strokes.clear();
      delete sel;
    }

    // Insert Lines (whole lines down) pressed on band 3's top rule, the line above blank: band 3 and all
    //  below move one line
    {
      scribbleMode->setMode(MODE_INSSPACEDOWN);
      Dim rule = lineTop(3), drag = (lineTop(4) - lineTop(3))*1.1;
      at(Point(300, rule + 1), press);
      for(int ii = 1; ii <= 8; ++ii) at(Point(300, rule + 1 + drag*ii/8), INPUTEVENT_MOVE);
      at(Point(300, rule + 1 + drag), release);
      check(allInBand(band3, 4) && allInBand(band4, 5) && allInBand(band5, 6), "Insert Lines opens one line at the rule");
      scribbleDoc->clearSelection();
      scribbleDoc->doUndoRedo(false);
      check(allInBand(band3, 3) && allInBand(band4, 4) && allInBand(band5, 5), "...and undoes");
    }

    // reflow: ruled insert space after the first word of band 4, 160 right - the overflow wraps onto band 5
    {
      scribbleMode->setMode(MODE_INSSPACERULED);
      Dim px = 40 + 4*14 + 8;
      at(Point(px, mid4), press);
      for(int ii = 1; ii <= 16; ++ii) at(Point(px + 10*ii, mid4), INPUTEVENT_MOVE);
      at(Point(px + 160, mid4), release);
      scribbleDoc->clearSelection();
      int wrapped = 0, lost = 0;
      for(Element* s : band4) {
        int k = bandOf(s->com().y);
        if(k == 5) ++wrapped;
        else if(k != 4) ++lost;
      }
      check(wrapped > 0 && lost == 0, "reflow wraps words onto the next line, none off the lines");
      // a wrapped letter sits in band 5 as it sat in band 4: same fraction of the band from its top rule
      bool onRule = true;
      for(Element* s : band4) {
        if(bandOf(s->com().y) != 5) continue;
        Dim fraction = (s->bbox().bottom - lineTop(5))/(lineTop(6) - lineTop(5));
        onRule = onRule && fraction > 0.7 && fraction < 1.0;
      }
      check(onRule, "wrapped letters sit on their new rule");
      scribbleDoc->doUndoRedo(false);
      check(allInBand(band4, 4), "...and undoes");
    }

    // ruled move: a selection dragged down a little over one line steps one line
    {
      scribbleMode->setMode(MODE_SELECTRULED);
      Dim mid3 = (lineTop(3) + lineTop(4))/2;
      at(Point(30, mid3), press);
      at(Point(200, mid3), INPUTEVENT_MOVE);
      at(Point(200, mid3), release);
      Selection* ruledSel = scribbleArea->currSelection;
      check(ruledSel && ruledSel->count() == int(band3.size()), "band 3's word is selected");
      if(ruledSel && ruledSel->count() > 0) {
        Point grab = band3[1]->com();
        Dim step = (lineTop(4) - lineTop(3))*1.3;
        scribbleMode->setMode(MODE_SELECTRULED);
        at(grab, press);
        for(int ii = 1; ii <= 6; ++ii) at(grab + Point(0, step*ii/6), INPUTEVENT_MOVE);
        at(grab + Point(0, step), release);
        check(allInBand(band3, 4), "a ruled move steps the word one line down");
        scribbleDoc->clearSelection();
        scribbleDoc->doUndoRedo(false);
        check(allInBand(band3, 3), "...and undoes");
      }
      scribbleDoc->clearSelection();
    }

    // Resize Handwriting: band 4 and 5 selected by rect, shrunk to half: every letter stays inside one band
    {
      scribbleMode->setMode(MODE_SELECTRECT);
      at(Point(25, lineTop(4) + 2), press);
      at(Point(400, lineTop(5)), INPUTEVENT_MOVE);
      at(Point(745, lineTop(6) - 2), INPUTEVENT_MOVE);
      at(Point(745, lineTop(6) - 2), release);
      Selection* sel = scribbleArea->currSelection;
      check(sel && sel->count() == int(band4.size() + band5.size()), "the two lines are selected");
      if(sel && scribbleArea->canSmartScale()) {
        if(!scribbleArea->smartScaleOn()) doCommand(ID_SMARTSCALE);
        RectSelector* selector = sel->selector && sel->selector->offersSmartScale() ?
            static_cast<RectSelector*>(sel->selector) : NULL;
        if(selector) {
          Rect r = selector->rect();
          const Point corner = sel->getBBox().origin(), grip(r.right, r.bottom);
          size_t steps = scribbleDoc->history->undoSteps();
          at(grip, press);
          for(int ii = 1; ii <= 10; ++ii) at(grip + (corner - grip)*(0.05*ii), INPUTEVENT_MOVE);
          at(grip + (corner - grip)*0.5, release);
          int strayed = 0;
          for(Element* s : sel->strokes) {
            int k = bandOf(s->com().y);
            if(s->bbox().top < lineTop(k) - 0.5 || s->bbox().bottom > lineTop(k + 1) + 0.5) ++strayed;
          }
          check(strayed == 0, "resized letters each stay within one band");
          check(scribbleDoc->history->undoSteps() == steps + 1, "resize is one undo step");
          if(scribbleArea->smartScaleOn()) doCommand(ID_SMARTSCALE);
          scribbleDoc->clearSelection();
          scribbleDoc->doUndoRedo(false);
          check(allInBand(band4, 4) && allInBand(band5, 5), "...and undoes");
        }
        else
          check(false, "a rect selector offering resize");
      }
      else
        check(false, "Resize Handwriting is offered");
      scribbleDoc->clearSelection();
    }

    // Convert to Subpage: the patch comes along with its (active or kept) marks, moved with the page
    {
      RulingRegionParams was = region->regionParams();
      PageProperties props = page->getProperties();
      props.xRuling = 0;
      props.yRuling = 40;
      props.marginLeft = 0;
      SubpagePlacement place = subpagePlacement(page->width(), page->height(), props.width, props.height, 0, 40);
      check(scribbleDoc->convertToSubpage(0, props), "Convert to Subpage succeeds");
      Page* newPage = scribbleDoc->document->pages[0];
      Element* carried = NULL;
      for(Element* s : newPage->children()) {
        if(s->isRulingRegion() && (!s->regionParams().lineMarks.empty() || !s->regionParams().inactiveMarks.empty()))
          carried = s;
      }
      check(carried != NULL, "the patch with its marks is on the new page");
      if(carried) {
        const RulingRegionParams& now = carried->regionParams();
        check(now.isUneven() == uneven && near(uneven ? now.lineMarks : now.inactiveMarks, markYs)
            && approxEq(now.origin, was.origin + place.offset, 1E-3)
            && (uneven || approxEq(now.inactiveMarksOrigin, was.inactiveMarksOrigin + place.offset, 1E-3)),
            "its marks moved with the page, in the same state");
      }
      scribbleDoc->doCommand(ID_UNDO);
    }
  }
  scribbleDoc->newDocument();
  return nbad;
}

int ScribbleTest::subpageTest()
{
  int nbad = 0;
  auto check = [&](bool ok, const char* what) {
    if(!ok) { ++nbad; printf("FAIL: subpage: %s\n", what); }
  };
  auto at = [&](Point pagept, int ev) {
    Point scr = scribbleArea->dimToScreen(scribbleArea->pageDimToDim(pagept));
    ie(scr.x, scr.y, 0, pen, ev);
  };
  auto stroke = [&](const std::vector<Point>& pts) -> Element* {
    scribbleMode->setMode(MODE_STROKE);
    at(pts.front(), press);
    for(size_t ii = 1; ii < pts.size(); ++ii) at(pts[ii], INPUTEVENT_MOVE);
    at(pts.back(), release);
    Element* last = NULL;
    for(Element* s : scribbleArea->currPage->children()) last = s;
    return last;
  };
  auto children = [](Page* page) {
    std::vector<Element*> result;
    for(Element* s : page->children()) result.push_back(s);
    return result;
  };
  auto nearRect = [](const Rect& a, const Rect& b) {
    return std::abs(a.left - b.left) < 0.5 && std::abs(a.top - b.top) < 0.5
        && std::abs(a.right - b.right) < 0.5 && std::abs(a.bottom - b.bottom) < 0.5;
  };
  const Dim newPitch = 40;

  // a lined page with ink: it becomes a patch carrying its own ruling, ink on top, all shifted together
  {
    scribbleDoc->newDocument();
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 2, ScribblePen::TIP_ROUND));
    Page* orig = scribbleArea->currPage;
    PageProperties origprops = orig->getProperties();
    origprops.yRuling = 30;
    origprops.xRuling = 0;
    scribbleDoc->startAction(0);
    orig->setProperties(&origprops);
    scribbleDoc->endAction();
    scribbleDoc->setPageOutline(0, "Lecture", 0);
    Element* ink = stroke({Point(150, 300), Point(250, 305), Point(300, 310)});
    check(ink != NULL, "a stroke was written");
    if(!ink) return nbad;
    Rect inkBox = ink->bbox();
    int inkLayer = ink->layer();
    Dim origW = orig->width(), origH = orig->height();

    PageProperties props = orig->getProperties();
    props.xRuling = newPitch;
    props.yRuling = newPitch;
    props.marginLeft = 0;
    SubpagePlacement place = subpagePlacement(origW, origH, props.width, props.height, newPitch, newPitch);
    check(scribbleDoc->convertToSubpage(0, props), "converting the page succeeds");
    Page* page = scribbleDoc->document->pages[0];
    check(page != orig && scribbleDoc->document->numPages() == 1, "the page is replaced in place, not added");
    check(page->width() == place.width && page->height() == place.height, "the new page has the placement's size");
    check(page->width() >= origW + 2*SUBPAGE_MARGIN && page->height() >= origH + 2*SUBPAGE_MARGIN,
        "the new page holds the old one with a margin all round");
    check(page->yruling() == newPitch && page->xruling() == newPitch, "the new page has the chosen ruling");
    check(page->outlineTitle == "Lecture", "the outline entry stays with the page");
    std::vector<Element*> elements = children(page);
    check(elements.size() == 2, "the new page holds the patch and the stroke");
    Element* region = elements.size() == 2 ? elements[0] : NULL;
    Element* moved = elements.size() == 2 ? elements[1] : NULL;
    check(region && region->isRulingRegion(), "the patch comes first, under the ink");
    if(region && moved) {
      const RulingRegionParams& params = region->regionParams();
      check(nearRect(params.bounds(), Rect::ltwh(place.offset.x, place.offset.y, origW, origH)),
          "the patch is the old page, where the placement puts it");
      check(params.yRuling == 30 && params.xRuling == 0, "the patch carries the old page's ruling");
      // phased as on the old page: a rule line of the old page at y = 30 is one at offset.y + 30 now
      RulingFrame frame = params.frame(region);
      check(std::abs(frame.toLocal(place.offset + Point(0, 30)).y - 30) < 1E-3, "the patch's lines are the old page's lines");
      check(region->layer() == scribbleDoc->document->layers.byIndex(0)->id, "the patch is on the bottom layer");
      check(nearRect(moved->bbox(), Rect(inkBox).translate(place.offset.x, place.offset.y)), "the ink moved with its paper");
      check(moved->layer() == inkLayer, "the ink keeps its layer");
      check(page->rulingAt(moved->bbox().center()).region == region, "the ink is ruled by the patch, not the page");
    }

    scribbleDoc->doCommand(ID_UNDO);
    check(scribbleDoc->document->pages[0] == orig, "one undo brings back the original page");
    check(orig->width() == origW && orig->height() == origH && children(orig).size() == 1,
        "the original page is unchanged");
    check(children(orig).size() == 1 && nearRect(children(orig)[0]->bbox(), inkBox), "its ink is where it was");
    scribbleDoc->doCommand(ID_REDO);
    check(scribbleDoc->document->pages[0] == page && children(page).size() == 2, "redo puts the new page back");
  }

  // a PDF page: its background image comes across as an image element instead, with the ink over it
  {
    scribbleDoc->newDocument();
    Page* orig = scribbleArea->currPage;
    const Dim pdfW = 600, pdfH = 800;
    PageProperties pdfprops(pdfW, pdfH, 0, 0, 0, Color::WHITE, Color::BLUE);
    scribbleDoc->startAction(0);
    orig->setProperties(&pdfprops);
    scribbleDoc->endAction();
    Image picture(16, 16);
    memset(picture.bytes(), 0x80, size_t(16)*16*4);
    SvgImage* background = new SvgImage(std::move(picture), Rect::ltwh(0, 0, pdfW, pdfH));
    background->addClass(PdfImport::BACKGROUND_CLASS);
    orig->ruleNode->addChild(background);
    orig->ruleNode->removeClass("write-std-ruling");
    orig->ruleNode->addClass("write-no-dup");
    orig->isCustomRuling = true;
    check(orig->hasImageBackground(), "the test page has a PDF background");
    scribbleArea->gotoPage(0);
    Element* ink = stroke({Point(100, 200), Point(200, 210)});
    if(!ink) { check(false, "a stroke was written on the PDF page"); return nbad; }
    Rect inkBox = ink->bbox();

    PageProperties props(scribbleDoc->cfg->Float("pageWidth"), scribbleDoc->cfg->Float("pageHeight"),
        0, newPitch, 0, Color::WHITE, Color::BLUE);
    SubpagePlacement place = subpagePlacement(pdfW, pdfH, props.width, props.height, 0, newPitch);
    check(scribbleDoc->convertToSubpage(0, props), "converting the PDF page succeeds");
    Page* page = scribbleDoc->document->pages[0];
    std::vector<Element*> elements = children(page);
    check(!page->hasImageBackground(), "the new page has ordinary paper");
    check(elements.size() == 2, "the new page holds the image and the stroke");
    if(elements.size() == 2) {
      Element* image = elements[0];
      check(image->node->type() == SvgNode::IMAGE && !image->isRulingRegion(), "a PDF page comes across as an image, not a patch");
      check(image->node->hasClass(PdfImport::BACKGROUND_CLASS), "the image keeps the PDF class, so its resolution");
      check(nearRect(image->bbox(), Rect::ltwh(place.offset.x, place.offset.y, pdfW, pdfH)), "the image is where the placement puts it");
      check(nearRect(elements[1]->bbox(), Rect(inkBox).translate(place.offset.x, place.offset.y)), "the ink stays on its place on the image");
    }
    scribbleDoc->doCommand(ID_UNDO);
    check(scribbleDoc->document->pages[0] == orig && orig->hasImageBackground(), "undo brings back the PDF page");
  }

  scribbleDoc->newDocument();
  return nbad;
}

void ScribbleTest::runAll(bool runsynctest)
{
  nFailed = 0;
  // the fixtures save and reopen documents and must not pick up (or leave) persisted undo histories;
  //  undoPersistTest() turns it on for itself
  bool undoPersistWas = UndoPersist::enabled;
  UndoPersist::enabled = false;
  int nThumbsFailed = 0;
  int nUnitFailed = runScanTests() + runShapeTests() + runColorTests() + runLayerTests() + runLibraryTests()
      + runRegionTests() + runNotefulTests() + runPageTagTests() + runWidthPresetTests() + runMarkerOffsetTests() + runTabTests()
      + runJumpHistoryTests() + runEraseTests() + runSmartScaleTests() + runSimplifyTests() + runCropShapeTests();
  std::vector<std::string> slFailed;
  void (ScribbleTest::*tests[])() = {
    &ScribbleTest::test0,
    &ScribbleTest::test1,
    &ScribbleTest::test2,
    &ScribbleTest::test3,
    &ScribbleTest::test4,
    &ScribbleTest::test5,
    &ScribbleTest::test6,
    &ScribbleTest::test7,
    &ScribbleTest::test8,
    &ScribbleTest::test9,
    &ScribbleTest::test10,
    &ScribbleTest::test11,
    &ScribbleTest::test12,
    &ScribbleTest::test13,
    &ScribbleTest::test14,
    &ScribbleTest::test15,
    &ScribbleTest::synctest01
  };
  unsigned int totaltests = sizeof(tests)/sizeof(tests[0]);
  unsigned int nonsynctests = totaltests - 1;  // last test is for sync only

  // create sync slave for sync test
  if(runsynctest) {
    // we are testuser1; slave is testuser2
    scribbleConfig->set("syncUser", "testuser1");
    syncSlave = new ScribbleTest(outPath);
    syncSlave->scribbleConfig->set("syncUser", "testuser2");
    syncSlave->scribbleConfig->set("syncServer", scribbleConfig->String("syncServer"));
    syncSlave->nFailed = 0;
  }

  Dim unitsPerPx = ScribbleView::unitsPerPx;
  ScribbleView::unitsPerPx = 1;
  // these are set in ScribbleApp::loadConfig() ... would be better to pass our scribbleConfig to it
  //RectSelector::HANDLE_SIZE = 4;
  SvgWriter::DEFAULT_SAVE_IMAGE_SCALED = 1;
  Page::BLANK_Y_RULING = scribbleConfig->Float("blankYRuling");  // don't serialize timestamp

  Element::SVG_NO_TIMESTAMP = true;
  SvgWriter::DEFAULT_PATH_DATA_REL = false;
  srandpp(1);  // randomStr now used for bookmark ids
  Timestamp runAllTime = mSecSinceEpoch();
  // SCRIBBLE_TEST_UNIT_ONLY=1 skips the numbered document tests and runs only the unit checks below (the
  //  document tests currently abort in test7 in a Debug build, see docs/agent/tests.md)
  const bool unitOnly = getenv("SCRIBBLE_TEST_UNIT_ONLY") && !syncSlave;
  for(unsigned int ii = 0; !unitOnly; ii++) {
    std::string basefile = fstring("%s/test%d", outPath.c_str(), ii);
    doCommand(ID_RESETZOOM);
    // enable this to update ref files (saving as *_new.html)
#ifdef REFRESH_REFS
    if(scribbleDoc->openDocument((basefile + "_ref.html").c_str()) == Document::LOAD_OK)
      scribbleDoc->saveDocument((basefile + "_new.html").c_str());
#endif

    scribbleDoc->newDocument();
    // attempt to open input file; fails quietly if not present
    Document::loadresult_t res = scribbleDoc->openDocument((basefile + "_in.html").c_str());
    if(res == Document::LOAD_NONFATAL) {
      scribbleDoc->checkAndClearErrors();
      scribbleDoc->cfg->set("test_loadErrors", true);
    }
    // reset mode
    scribbleMode->setRuled(true);
    scribbleMode->setMode(MODE_STROKE);
    scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 1, ScribblePen::TIP_ROUND));
    scribbleDoc->app->bookmarkColor = Color::BLUE;
    // prevent unintended updates while inspecting:
    scribbleDoc->cfg->set("savePrompt", true);

    if(syncSlave) {
      // wait for slave to finish previous test
      while(syncSlave->waitForSyncDone)
        ScribbleApp::processEvents();
      if(ii >= totaltests) {
        syncSlave->scribbleDoc->newDocument();  // disconnect sync
        break;
      }
      // create whiteboard
      //SCRIBBLE_LOG("\nRUNNING TEST %d\n\n", ii);
      swbXML.first_child().attribute("name").set_value(fstring("testdoc%d", ii).c_str());
      scribbleDoc->openSharedDoc(scribbleConfig->String("syncServer"), swbXML.first_child(), true);
      // wait until we connect
      while(!scribbleDoc->scribbleSync->isSyncActive())
        ScribbleApp::processEvents();
      // connect the slave
      syncSlave->startSyncTest(ii);
      // wait until slave connects
      while(!syncSlave->scribbleDoc->scribbleSync->isSyncActive())
        ScribbleApp::processEvents();
    }
    else if(ii >= nonsynctests)
      break;

    // array of pointers to member functions, wow...
    (this->*tests[ii])();

    // when running sync test, slave writes output
    if(syncSlave) {
      // check strokemap count
      checkStrokeMap(scribbleDoc, "master (testuser1)");
      continue;
    }

    // distribute transform to stroke points to match old behavior ... remove this later(?)
    distributeTransform(scribbleDoc->document);
    //screenPaint->beginFrame();
    //bookmarkArea->doPaintEvent(screenPaint);
    //screenPaint->endFrame();
    screenPaint->beginFrame();
    scribbleArea->doPaintEvent(screenPaint);
    screenPaint->endFrame();
    // We haven't looked the png output in ages, so stop generating for now
    //screenImg->save(basefile + "_out.png", "png");
    // include dirtyCount in output file as a check on undo system
    int dirtycount = scribbleDoc->document->dirtyCount;
    for(unsigned int pp = 0; pp < scribbleDoc->document->pages.size(); pp++)
      dirtycount += scribbleDoc->document->pages[pp]->dirtyCount;
    scribbleDoc->cfg->set("test_dirtyCount", dirtycount);
    // write output file
    std::string outfile = basefile + "_out.html";
    if(!scribbleDoc->saveDocument(outfile.c_str()))
      SCRIBBLE_LOG("ScribbleTest: error saving %s", outfile.c_str());
    // compare output to reference; tests of one-file-per-page must handle the svg files themselves
    // we've had so many problems with thumbnails that we will count mismatches of those separately
    if(testCompareFiles(outfile.c_str(), (basefile + "_ref.html").c_str()))
      scribbleDoc->document->deleteFiles();  // remove(outfile.c_str());
    else if(testCompareFiles(outfile.c_str(), (basefile + "_ref.html").c_str(), true)) {
      Image refthumb = ScribbleDoc::extractThumbnail((basefile + "_ref.html").c_str());
      Image outthumb = ScribbleDoc::extractThumbnail(outfile.c_str());
      if(outthumb != refthumb) {  //Application::painter->sRGB() &&  && Application::glRender
        nThumbsFailed++;
        std::ofstream refstrm((basefile + "_ref.png").c_str(), std::ios::binary);
        auto refenc = refthumb.encodePNG();
        refstrm.write((char*)refenc.data(), refenc.size());
        std::ofstream outstrm((basefile + "_out.png").c_str(), std::ios::binary);
        auto outenc = outthumb.encodePNG();
        outstrm.write((char*)outenc.data(), outenc.size());
        // subtract() walks both images as one size; the references predate page-shaped thumbnails
        //  (240 x 400 then, PREVIEW_ASPECT now), and a diff of two sizes reads past the smaller one
        if(outthumb.width == refthumb.width && outthumb.height == refthumb.height) {
          std::ofstream diffstrm((basefile + "_diff.png").c_str(), std::ios::binary);
          auto diffenc = outthumb.subtract(refthumb, 10, 0).encodePNG();
          diffstrm.write((char*)diffenc.data(), diffenc.size());
        }
      }
    }
    else {
      slFailed.push_back(std::to_string(ii));
      nFailed++;
    }
  }
  // run after the testN loop so it cannot perturb their document/undo state
  nUnitFailed += shapeRoundTripTest();
  nUnitFailed += shapeInterruptTest();
  nUnitFailed += themeRoundTripTest();
  nUnitFailed += restyleTest();
  nUnitFailed += dashStyleTest();
  nUnitFailed += penWidthPresetTest();
  nUnitFailed += penSelectionTest();
  nUnitFailed += undoSelectionTest();
  nUnitFailed += penWidthWriteTest();
  nUnitFailed += penToolbarRefreshTest();
  nUnitFailed += penPersistTest();
  nUnitFailed += penStartupTest();
  nUnitFailed += outlineTest();
  nUnitFailed += linkTest();
  nUnitFailed += imageCropTest();
  nUnitFailed += outlineNestTest();
  nUnitFailed += pageMoveTest();
  nUnitFailed += duplicatePageTest();
  nUnitFailed += notefulImportTest();
  nUnitFailed += notefulArchiveTest();
  nUnitFailed += pdfImportTest();
  nUnitFailed += layerTest();
  nUnitFailed += markerBlendTest();
  nUnitFailed += highlighterTest();
  nUnitFailed += selectTouchingTest();
  nUnitFailed += twoFingerTapTest();
  nUnitFailed += penCancelTest();
  nUnitFailed += timerBacklogTest();
  nUnitFailed += zeroSizeLayoutTest();
  nUnitFailed += windingFillBoundsTest();
  nUnitFailed += addPageLayoutTest();
  nUnitFailed += thumbRendererTest();
  nUnitFailed += shapeTapEditTest();
  nUnitFailed += drawLinesTest();
  nUnitFailed += tapPasteTest();
  nUnitFailed += zoomSnapTest();
  nUnitFailed += currentPageTest();
  nUnitFailed += collapsePressTest();
  nUnitFailed += screenshotPaperTest();
  nUnitFailed += collapseZoomTest();
  nUnitFailed += unloadedRulingTest();
  nUnitFailed += pageExtentsTest();
  nUnitFailed += fitSnapPageTest();
  nUnitFailed += arrowPopupTest();
  nUnitFailed += spinBoxTest();
  nUnitFailed += libraryResizeTest();
  nUnitFailed += topBarStateTest();
  nUnitFailed += pageTagTest();
  nUnitFailed += docStateSyncTest();
  nUnitFailed += curveFitTest();
  nUnitFailed += strokeSimplifyTest();
  nUnitFailed += tiltChiselTest();
  nUnitFailed += nibAngleTest();
  nUnitFailed += shapeSnapTest();
  nUnitFailed += eraserHitTest();
  nUnitFailed += eraseLikeSelectTest();
  nUnitFailed += eraserEdgeTest();
  nUnitFailed += ruledEraseLineTest();
  nUnitFailed += interactCullTest();
  nUnitFailed += rulingRegionTest();
  nUnitFailed += subpageTest();
  nUnitFailed += unevenRegionTest();
  nUnitFailed += unevenToolsTest();
  nUnitFailed += reflowIndentTest();
  nUnitFailed += smartScaleTest();
  nUnitFailed += skippedLinesTest();
  nUnitFailed += insSpaceAxisTest();
  nUnitFailed += separatorTest();
  nUnitFailed += undoPersistTest();
  nUnitFailed += crashJournalTest();
  nUnitFailed += atomicSaveTest();
  nUnitFailed += backgroundTabTagsTest();
  nUnitFailed += undoCapTest();
  nUnitFailed += closeDocsTest();
  nUnitFailed += imageSaveCacheTest();
  runAllTime = mSecSinceEpoch() - runAllTime;
  // restore global config
  srandpp(mSecSinceEpoch());
  SvgWriter::DEFAULT_PATH_DATA_REL = true;
  Element::SVG_NO_TIMESTAMP = false;
  ScribbleView::unitsPerPx = unitsPerPx;
  ScribbleApp::app->loadConfig();
  UndoPersist::enabled = undoPersistWas;
  if(syncSlave)
    nFailed = syncSlave->nFailed;
  nFailed += nUnitFailed;
  resultStr = fstring(
      "Tests completed in %d ms with %d failed tests (%s), %d failed thumbnails and %d failed unit checks.",
      int(runAllTime), nFailed, joinStr(slFailed, ", ").c_str(), nThumbsFailed, nUnitFailed);
  //if(!Application::painter->sRGB() || !Application::glRender)
  //  resultStr += "\nWARNING: ScribbleTest requires GL render and sRGB=1 to get correct thumbnails!";
  if(exitAfterTest) {
    SCRIBBLE_LOG(resultStr.c_str());
    exit(nFailed * 0x100 + nThumbsFailed);
  }
}

void ScribbleTest::performanceTest()
{
  // frames are timed as work, not as waits for vblank (see benchtest.cpp; SUMI_BENCH_VSYNC=1 keeps vsync)
  if(Application::glRender && !(getenv("SUMI_BENCH_VSYNC") && atoi(getenv("SUMI_BENCH_VSYNC")) > 0))
    SDL_GL_SetSwapInterval(0);
  scribbleArea->gotoPos(0, Point(0,0));
  scribbleMode->setMode(MODE_STROKE);
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 1, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_PR, 1.0, 2.0));
  scribbleArea->frameCount = 0;
  Timestamp t0 = mSecSinceEpoch();

  // calibration - allocate 64 MB to ensure buffer doesn't fit in cache
  const int bufferSize = 8192*8192;
  Dim* calBuffer = new Dim[8192*8192];
  for(int ii = 0; ii < bufferSize; ++ii)
    calBuffer[ii] = Dim(ii*4 + 5);
  for(int ii = 0; ii < bufferSize; ++ii)
    calBuffer[ii] = sqrt(calBuffer[bufferSize-ii-1]*2.3 + 3.4);
  delete[] calBuffer;

  Timestamp t1 = mSecSinceEpoch();
  int calibrationTime = t1 - t0;
  t0 = t1;

  // draw many strokes
  for(Dim y = 20; y < 800; y += 20) {
    for(Dim x = 20; x < 800; x += 20) {
      benchFrame();  // was ScribbleApp::processEvents(): a blocking wait that painted nothing (benchtest.cpp)
      s3(x, y);
      scribbleArea->doRefresh();
    }
  }
  t1 = mSecSinceEpoch();
  int drawTime = t1 - t0;
  t0 = t1;
  int drawFrames = scribbleArea->frameCount;
  scribbleArea->frameCount = 0;
  // select them all
  doCommand(ID_SELALL);
  // move them around
  for(int ii = 0; ii < 10; ii++) {
    benchFrame();  // was ScribbleApp::processEvents(): a blocking wait that painted nothing (benchtest.cpp)
    s3(400, 400);
    scribbleArea->doRefresh();
  }
  t1 = mSecSinceEpoch();
  int moveTime = t1 - t0;
  t0 = t1;
  int moveFrames = scribbleArea->frameCount;
  scribbleArea->frameCount = 0;
  // scroll up and down a bunch
  scribbleMode->setMode(MODE_PAN);
  ie(400, 800, 0, pen, press);
  for(int ii = 0; ii < 2000; ii++) {
    // cleverly generate a triangle wave
    benchFrame();  // was ScribbleApp::processEvents(): a blocking wait that painted nothing (benchtest.cpp)
    ie(400, 16*ABS((ii % 100) - 50), 0, pen);
    scribbleArea->doRefresh();
  }
  benchFrame();  // was ScribbleApp::processEvents(): a blocking wait that painted nothing (benchtest.cpp)
  ie(0, 0, 1, pen, release);
  scribbleArea->doRefresh();
  benchFrame();  // was ScribbleApp::processEvents(): a blocking wait that painted nothing (benchtest.cpp)
  t1 = mSecSinceEpoch();
  int panTime = t1 - t0;
  t0 = t1;
  int panFrames = scribbleArea->frameCount;

  // save, then load file
  std::string outfile = std::string(SCRIBBLE_TEST_PATH) + "/perftest.html";
  scribbleDoc->cfg->set("singleFile", true);
  scribbleDoc->saveDocument(outfile.c_str());
  t1 = mSecSinceEpoch();
  int saveTime = t1 - t0;
  t0 = t1;
  scribbleDoc->openDocument(outfile.c_str());
  t1 = mSecSinceEpoch();
  int loadTime = t1 - t0;
  t0 = t1;
  int fileSize = getFileSize(outfile);
  scribbleDoc->document->deleteFiles();   //remove(outfile.c_str());

  resultStr = fstring(
      "Calibration: %d ms\nDraw: %d frames in %d ms (%f FPS)\nMove: %d frames in %d ms (%f FPS)\nPan: %d frames in %d ms (%f FPS)"
      "\nSave: %d bytes in %d ms\nLoad: %d ms", calibrationTime,
      drawFrames, drawTime, (drawFrames*1000.0)/drawTime, moveFrames, moveTime, (moveFrames*1000.0)/moveTime,
      panFrames, panTime, (panFrames*1000.0)/panTime, fileSize, saveTime, loadTime);
}

// input test; have to use touch since Windows only provides InjectTouchInput (not pen input)
void ScribbleTest::inputTest()
{
  scribbleArea->scribbleInput->singleTouchMode = INPUTMODE_DRAW;
  bool win8ok = false;
  bool injok = true;
#ifdef Q_OS_WIN_XXX
  if(QSysInfo::windowsVersion() > QSysInfo::WV_WINDOWS7) {
    QPoint origin = scribbleArea->mapToGlobal(QPoint(0, 0));
    int x = origin.x();
    int y = origin.y();
    injok = ScribbleInput::injectTouch(x + 150, y + 150, 0.25, press) && injok;
    injok = ScribbleInput::injectTouch(x + 200, y + 200, 0.75) && injok;
    injok = ScribbleInput::injectTouch(x + 250, y + 150, 0.5) && injok;
    injok = ScribbleInput::injectTouch(x + 250, y + 150, 0, release) && injok;
    win8ok = true;
  }
#endif
  if(!win8ok) {
    ie(150, 150, 0.25, INPUTSOURCE_TOUCH, press);
    ie(200, 200, 0.75, INPUTSOURCE_TOUCH);
    ie(250, 150, 0.5, INPUTSOURCE_TOUCH);
    ie(250, 150, 0, INPUTSOURCE_TOUCH, release);
  }
  ie(150, 150, 0.25, INPUTSOURCE_TOUCH, press);
  ie(200, 100, 0.75, INPUTSOURCE_TOUCH);
  ie(250, 150, 0.5, INPUTSOURCE_TOUCH);
  ie(250, 150, 0, INPUTSOURCE_TOUCH, release);
  scribbleArea->scribbleInput->singleTouchMode = INPUTMODE_NONE;
  // this attempted stroke should NOT appear
  ie(150, 200, 0.25, INPUTSOURCE_TOUCH, press);
  ie(200, 150, 0.75, INPUTSOURCE_TOUCH);
  ie(250, 200, 0.5, INPUTSOURCE_TOUCH);
  ie(250, 200, 0, INPUTSOURCE_TOUCH, release);

  resultStr = fstring("A diamond should have been drawn. Windows 8 touch injection OK: %s", (win8ok && injok) ? "true" : "false");
}

// long stroke
void ScribbleTest::s3(Dim xoffset, Dim yoffset)
{
  static const Dim xang[] = {1, 0, -1, 0};
  static const Dim yang[] = {0, -1, 0, 1};
  ie(xoffset, yoffset, 1, pen, press);
  for(int ii = 1; ii <= 100; ii++)
    ie(xoffset + ii*xang[ii % 4]/10.0, yoffset + ii*yang[ii % 4]/10.0, 1, pen);
  ie(0, 0, 1, pen, release);
}

void ScribbleTest::ie(Dim x, Dim y, Dim p, int src, int ev, int mm)
{
  scribbleArea->scribbleInput->doInputEvent(x, y, p, (inputsource_t)src, (inputevent_t)ev, mm, 0);
}

void ScribbleTest::mtinput(inputevent_t ev1, Dim x1, Dim y1, inputevent_t ev2, Dim x2, Dim y2)
{
  InputEvent ievent(INPUTSOURCE_TOUCH, MODEMOD_NONE);
  if(ev1 != INPUTEVENT_NONE)
    ievent.points.push_back(InputPoint(ev1, x1, y1, 1));  // pressure = 1
  if(ev2 != INPUTEVENT_NONE)
    ievent.points.push_back(InputPoint(ev2, x2, y2, 1));
  scribbleArea->scribbleInput->doInputEvent(ievent);
}

// draw a simple stroke
void ScribbleTest::ss(Dim offset)
{
  ie(104.4 + offset, 184.4 + offset, 0, pen, press);
  ie(124.5 + offset, 162.2 + offset, 0, pen);
  ie(131.8 + offset, 167.3 + offset, 0, pen);
  ie(0, 0, 0, pen, release);
}

void ScribbleTest::s1(Dim xoffset, Dim yoffset)
{
  ie(104.4 + xoffset, 184.4 + yoffset, 0, pen, press);
  ie(124.5 + xoffset, 162.2 + yoffset, 0, pen);
  ie(131.8 + xoffset, 167.3 + yoffset, 0, pen);
  ie(0, 0, 0, pen, release);
}

// stroke centered on (0,0)
void ScribbleTest::s2(Dim xoffset, Dim yoffset)
{
  ie(10 + xoffset, -14.8 + yoffset, 0, pen, press);
  ie(-9.9 + xoffset, 0.1 + yoffset, 0, pen);
  ie(9.8 + xoffset, 15.1 + yoffset, 0, pen);
  ie(0, 0, 0, pen, release);
}

// Filled stroke similar to s2
void ScribbleTest::f2(Dim xoffset, Dim yoffset)
{
  ScribblePen oldpen = *scribbleDoc->app->getPen();
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 1.2, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_PR, 1.0, 2.0));
  ie(10 + xoffset, -14.8 + yoffset, 0.3, pen, press);
  ie(-9.9 + xoffset, 0.1 + yoffset, 0.7, pen);
  ie(9.8 + xoffset, 15.1 + yoffset, 0.5, pen);
  ie(0, 0, 0, pen, release);
  scribbleDoc->app->setPen(oldpen);
}

// MultiStroke (HyperRef) consisting of two strokes
void ScribbleTest::hr(Dim xoffset, Dim yoffset)
{
  ie(-10.1 + xoffset, -14.8 + yoffset, 0, pen, press);
  ie(9.8 + xoffset, 0.1 + yoffset, 0, pen);
  ie(-9.7 + xoffset, 15.1 + yoffset, 0, pen);
  ie(0, 0, 0, pen, release);

  ie(-10 + 10 + xoffset, -13.8 + yoffset, 0, pen, press);
  ie(9.9 + 10 + xoffset, 0.1 + yoffset, 0, pen);
  ie(-9.8 + 10 + xoffset, 12.4 + yoffset, 0, pen);
  ie(0, 0, 0, pen, release);

  scribbleMode->setMode(MODE_SELECTRECT);
  ie(-12 + xoffset, -17 + yoffset, 0, pen, press);
  ie(xoffset, yoffset, 0, pen);
  ie(22 + xoffset, 17 + yoffset, 0, pen);
  ie(0, 0, 0, pen, release);
  scribbleArea->createHyperRef("http://www.styluslabs.com");
  // have to clear the selection ourselves now
  scribbleArea->clearSelection();
}

void ScribbleTest::s3()
{
  ie(213.000, 51.000, 0.200, 1, 1, 0);
  ie(211.000, 51.000, 0.250, 1, 0, 0);
  ie(210.000, 51.000, 0.320, 1, 0, 0);
  ie(206.000, 52.000, 0.390, 1, 0, 0);
  ie(201.000, 54.000, 0.420, 1, 0, 0);
  ie(194.000, 57.000, 0.450, 1, 0, 0);
  ie(188.000, 60.000, 0.440, 1, 0, 0);
  ie(182.000, 64.000, 0.370, 1, 0, 0);
  ie(179.000, 66.000, 0.390, 1, 0, 0);
  ie(175.000, 68.000, 0.310, 1, 0, 0);
  ie(174.000, 69.000, 0.280, 1, 0, 0);
  ie(173.000, 70.000, 0.220, 1, 0, 0);
  ie(172.000, 71.000, 0.210, 1, 0, 0);
  ie(172.000, 72.000, 0.170, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
  ie(176.000, 46.000, 0.190, 1, 1, 0);
  ie(178.000, 47.000, 0.260, 1, 0, 0);
  ie(181.000, 51.000, 0.330, 1, 0, 0);
  ie(185.000, 56.000, 0.370, 1, 0, 0);
  ie(190.000, 63.000, 0.420, 1, 0, 0);
  ie(194.000, 68.000, 0.390, 1, 0, 0);
  ie(197.000, 72.000, 0.340, 1, 0, 0);
  ie(202.000, 78.000, 0.250, 1, 0, 0);
  ie(203.000, 80.000, 0.280, 1, 0, 0);
  ie(205.000, 82.000, 0.230, 1, 0, 0);
  ie(205.000, 83.000, 0.190, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
}

void ScribbleTest::s4()
{
  ie(217.000, 46.000, 0.200, 1, 1, 0);
  ie(215.000, 46.000, 0.250, 1, 0, 0);
  ie(212.000, 48.000, 0.320, 1, 0, 0);
  ie(209.000, 51.000, 0.390, 1, 0, 0);
  ie(203.000, 55.000, 0.420, 1, 0, 0);
  ie(198.000, 58.000, 0.450, 1, 0, 0);
  ie(192.000, 62.000, 0.440, 1, 0, 0);
  ie(190.000, 63.000, 0.370, 1, 0, 0);
  ie(187.000, 66.000, 0.390, 1, 0, 0);
  ie(184.000, 68.000, 0.310, 1, 0, 0);
  ie(181.000, 71.000, 0.280, 1, 0, 0);
  ie(178.000, 72.000, 0.220, 1, 0, 0);
  ie(174.000, 75.000, 0.210, 1, 0, 0);
  ie(172.000, 76.000, 0.170, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
  ie(179.000, 54.000, 0.200, 1, 1, 0);
  ie(180.000, 54.000, 0.250, 1, 0, 0);
  ie(181.000, 54.000, 0.320, 1, 0, 0);
  ie(182.000, 55.000, 0.390, 1, 0, 0);
  ie(184.000, 58.000, 0.420, 1, 0, 0);
  ie(187.000, 62.000, 0.450, 1, 0, 0);
  ie(192.000, 68.000, 0.440, 1, 0, 0);
  ie(194.000, 71.000, 0.370, 1, 0, 0);
  ie(198.000, 75.000, 0.390, 1, 0, 0);
  ie(201.000, 80.000, 0.310, 1, 0, 0);
  ie(205.000, 82.000, 0.280, 1, 0, 0);
  ie(208.000, 84.000, 0.220, 1, 0, 0);
  ie(210.000, 85.000, 0.210, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
}

void ScribbleTest::test0()
{
  //scribbleArea->gotoPos(0, Point(0,0));
  ie(104.4, 184.4, 0, pen, press);
  ie(124.5, 162.2, 0, pen);
  ie(131.8, 167.3, 0, pen);
  ie(0, 0, 0, pen, release);

  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(14.4, 56.4, 0, pen, press);
  ie(16.5, 85.2, 0, pen);
  ie(16.5, 99.9, 0, pen);
  ie(15.8, 112.3, 0, pen);
  ie(0, 0, 0, pen, release);

  // pinch zoom (will also test rounding to nearest zoom level)
  mtinput(INPUTEVENT_PRESS, 120, 140, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 135, 128, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 132, 125, INPUTEVENT_PRESS, 345, 327);
  mtinput(INPUTEVENT_MOVE, 144, 137, INPUTEVENT_MOVE, 340, 317);
  mtinput(INPUTEVENT_MOVE, 200, 197, INPUTEVENT_MOVE, 290, 295);
  mtinput(INPUTEVENT_MOVE, 208, 204, INPUTEVENT_MOVE, 278, 275);  // zoom step >2 or <0.5 now cancels zoom
  mtinput(INPUTEVENT_MOVE, 216, 210, INPUTEVENT_MOVE, 264, 256);
  mtinput(INPUTEVENT_RELEASE, 216, 210, INPUTEVENT_MOVE, 262, 256);
  mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_MOVE, 260, 254);
  mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_MOVE, 260, 246);
  mtinput(INPUTEVENT_NONE, 0, 0, INPUTEVENT_RELEASE, 260, 246);

  // test cancellation of touch
  mtinput(INPUTEVENT_PRESS, 120, 140, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 135, 128, INPUTEVENT_NONE, 0, 0);
  mtinput(INPUTEVENT_MOVE, 132, 125, INPUTEVENT_PRESS, 345, 327);
  mtinput(INPUTEVENT_MOVE, 144, 137, INPUTEVENT_MOVE, 340, 317);
  // this doesn't do anything - rather the pen input from s2(...) call cancels and starts drawing
  //mtinput(INPUTEVENT_CANCEL, 200, 197, INPUTEVENT_CANCEL, 290, 295);

  // draw something else
  s2(301, 402);
}

// similar to test0, but loads file test1_in.html - a damaged (truncated) file to test error robustness
void ScribbleTest::test1()
{
  ie(104.4, 184.4, 0, pen, press);
  ie(114.5, 172.2, 0, pen);
  ie(121.8, 177.3, 0, pen);
  ie(0, 0, 0, pen, release);

  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(14.4, 56.4, 0, pen, press);
  ie(16.5, 86.2, 0, pen);
  ie(15.8, 113.3, 0, pen);
  ie(0, 0, 0, pen, release);
}

// draw an "X", select and move it, draw another "X"
void ScribbleTest::test2()
{
  ie(104.4, 184.4, 0, 1, 1, 0);
  ie(114.5, 172.2, 0, 1, 0, 0);
  ie(121.8, 177.3, 0, 1, 0, 0);
  ie(0, 0, 0, 1, -1, 0);
  undo();
  s3();
  ie(154.000, 29.000, 0.000, 1, 1, 2);
  ie(154.000, 30.000, 0.000, 1, 0, 0);
  ie(155.000, 30.000, 0.000, 1, 0, 0);
  ie(157.000, 33.000, 0.000, 1, 0, 0);
  ie(160.000, 36.000, 0.000, 1, 0, 0);
  ie(167.000, 46.000, 0.000, 1, 0, 0);
  ie(174.000, 55.000, 0.000, 1, 0, 0);
  ie(188.000, 67.000, 0.000, 1, 0, 0);
  ie(195.000, 76.000, 0.000, 1, 0, 0);
  ie(203.000, 85.000, 0.000, 1, 0, 0);
  ie(212.000, 96.000, 0.000, 1, 0, 0);
  ie(216.000, 102.000, 0.000, 1, 0, 0);
  ie(221.000, 108.000, 0.000, 1, 0, 0);
  ie(224.000, 112.000, 0.000, 1, 0, 0);
  ie(227.000, 115.000, 0.000, 1, 0, 0);
  ie(228.000, 117.000, 0.000, 1, 0, 0);
  ie(229.000, 117.000, 0.000, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
  ie(193.000, 65.000, 0.000, 1, 1, 0);
  ie(194.000, 65.000, 0.000, 1, 0, 0);
  ie(197.000, 68.000, 0.000, 1, 0, 0);
  ie(204.000, 73.000, 0.000, 1, 0, 0);
  ie(214.000, 81.000, 0.000, 1, 0, 0);
  ie(228.000, 90.000, 0.000, 1, 0, 0);
  ie(261.000, 116.000, 0.000, 1, 0, 0);
  ie(294.000, 142.000, 0.000, 1, 0, 0);
  ie(329.000, 166.000, 0.000, 1, 0, 0);
  ie(387.000, 218.000, 0.000, 1, 0, 0);
  ie(425.000, 257.000, 0.000, 1, 0, 0);
  ie(483.000, 315.000, 0.000, 1, 0, 0);
  ie(509.000, 363.000, 0.000, 1, 0, 0);
  ie(544.000, 438.000, 0.000, 1, 0, 0);
  ie(559.000, 476.000, 0.000, 1, 0, 0);
  ie(569.000, 535.000, 0.000, 1, 0, 0);
  ie(569.000, 562.000, 0.000, 1, 0, 0);
  ie(559.000, 602.000, 0.000, 1, 0, 0);
  ie(549.000, 625.000, 0.000, 1, 0, 0);
  ie(534.000, 649.000, 0.000, 1, 0, 0);
  ie(524.000, 663.000, 0.000, 1, 0, 0);
  ie(509.000, 683.000, 0.000, 1, 0, 0);
  ie(502.000, 693.000, 0.000, 1, 0, 0);
  ie(491.000, 707.000, 0.000, 1, 0, 0);
  ie(486.000, 714.000, 0.000, 1, 0, 0);
  ie(483.000, 719.000, 0.000, 1, 0, 0);
  ie(480.000, 723.000, 0.000, 1, 0, 0);
  ie(479.000, 726.000, 0.000, 1, 0, 0);
  ie(478.000, 728.000, 0.000, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
  ie(176.000, 70.000, 0.000, 1, 1, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
  s4();
}

// this test is mainly intended for finding memory leaks (so run it under valgrind)
// also, this test will now fail if undo does not preserve z-order
void ScribbleTest::test3()
{
  ss(0);
  hr(300, 300);
  ss(5);
  doCommand(ID_SELALL);
  doCommand(ID_DELSEL);
  undo();
  undo();
  ss(10);
  ss(15);
  undo();
  ss(20);
  doCommand(ID_SELALL);
  doCommand(ID_COPYSEL);
  doCommand(ID_DELSEL);
  ss(30);
  ss(40);
  doCommand(ID_SELALL);
  doCommand(ID_COPYSEL);
  doCommand(ID_PASTE);
  ss(50);
  undo();
  undo();
  doCommand(ID_PASTE);
  doCommand(ID_DELSEL);
  ss(60);
  undo();
  undo();
  ss(70);
  doCommand(ID_PASTE);
  doCommand(ID_DELSEL);
  undo();
  undo();
  ss(80);
  // none of the tests actually covered pasted strokes - there was a SWB bug
  doCommand(ID_PASTE);
}

// test deletion of page with active selection
void ScribbleTest::test4()
{
  ss(0);
  doCommand(ID_NEXTPAGENEW);
  ss(10);
  ss(20);
  doCommand(ID_SELALL);
  doCommand(ID_COPYSEL);
  doCommand(ID_DELPAGE);
  undo();
  // delete strokes from page, then undo that - added in response to SWB bug
  doCommand(ID_SELALL);
  doCommand(ID_DELSEL);
  undo();

  doCommand(ID_NEXTPAGE);  // make sure we're on second page
  //doCommand(ID_PASTE);
  scribbleMode->setMode(MODE_PAGESEL);
  // tap on page
  ie(300, 400, 0, pen, press);
  ie(301, 399, 0, pen);
  ie(0, 0, 0, pen, release);
  doCommand(ID_CUTSEL);

  doCommand(ID_NEXTSCREEN);  // want to paste after first page
  doCommand(ID_PASTE);
  doCommand(ID_PASTE);
  scribbleArea->gotoPage(0);  // restore view
}

// test setting page properties and growing page
void ScribbleTest::test5()
{
  PageProperties props(600, 800, 30, 30, 30, Color::YELLOW, Color(0, 0, 0xFF, 0x7F));
  ss(0);
  ss(10);
  scribbleDoc->setPageProperties(&props, false, true, false);
  ss(20);
  // add new page
  doCommand(ID_NEXTPAGENEW);
  ss(0);
  // grow new page ... off page strokes can't grow page any more, so delete afterwards!
  ie(104.4, 900, 0, pen, press);
  ie(124.5, 803, 0, pen);
  ie(131.8, 900, 0, pen);
  ie(0, 0, 0, pen, release);
  scribbleArea->recentStrokeSelect();
  doCommand(ID_DELSEL);
  ss(20);
}

// test opening file (test6_in.html) to saved position and lasso selection
void ScribbleTest::test6()
{
  // make a lasso selection
  scribbleMode->setMode(MODE_SELECTLASSO);
  ie(475.000, 199.000, 0.000, 1, 1, 0);
  ie(450.000, 175.000, 0.000, 1, 0, 0);
  ie(329.000, 269.000, 0.000, 1, 0, 0);
  ie(435.000, 386.000, 0.000, 1, 0, 0);
  ie(553.000, 268.000, 0.000, 1, 0, 0);
  ie(516.000, 240.000, 0.000, 1, 0, 0);
  ie(436.000, 317.000, 0.000, 1, 0, 0);
  ie(387.000, 269.000, 0.000, 1, 0, 0);
  ie(452.000, 215.000, 0.000, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);
  // tap selection to switch to ruled mode
  ie(442, 262, 0, pen, press);
  ie(441, 262, 0, pen);
  ie(0, 0, 0, pen, release);
  // now move the selection
  ie(441.000, 263.000, 0.000, 1, 1, 0);
  ie(432.000, 319.000, 0.000, 1, 0, 0);
  ie(431.000, 326.000, 0.000, 1, 0, 0);
  ie(431.000, 342.000, 0.000, 1, 0, 0);
  ie(429.000, 399.000, 0.000, 1, 0, 0);
  ie(429.000, 407.000, 0.000, 1, 0, 0);
  ie(424.000, 454.000, 0.000, 1, 0, 0);
  ie(425.000, 473.000, 0.000, 1, 0, 0);
  ie(429.000, 476.000, 0.000, 1, 0, 0);
  ie(0.000, 0.000, 0.000, 1, -1, 0);

  // tests added for dup sel (and for resaving page containing jpeg image)
  doCommand(ID_NEXTPAGE);
  // ruled select in left margin
  scribbleMode->setMode(MODE_SELECTRULED);
  ie(24, 61, 0, pen, press);
  ie(23, 139, 0, pen);
  ie(0, 0, 0, pen, release);
  doCommand(ID_DUPSEL);
  doCommand(ID_PREVPAGE);
}

// test insert space reflow
void ScribbleTest::test7()
{
  // easier to figure out what's going on if screen space and Dim space are the same
  scribbleArea->gotoPos(0, Point(0,0));
  PageProperties props(700, 800, 0, 40, 100);
  scribbleDoc->setPageProperties(&props, false, true, false);
  // create 3 lines of "text";  note: width of ss is 27.4
  for(int offset = 15; offset < 500; offset += 139) {
    s1(offset, 0);
    s1(offset + 30, 0);
    s1(offset + 60, 0);
    s1(offset + 90, 0);
  }
  for(int offset = 5; offset < 500; offset += 141) {
    s1(offset, 40);
    s1(offset + 30, 40);
    s1(offset + 60, 40);
    s1(offset + 90, 40);
  }
  for(int offset = 10; offset < 500; offset += 140) {
    s1(offset, 80);
    s1(offset + 30, 80);
    s1(offset + 60, 80);
    s1(offset + 90, 80);
  }
  // insert space on first line
  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(102, 180, 0, pen, press);
  ie(200, 180, 0, pen);
  ie(310, 180, 0, pen);
  ie(0, 0, 0, pen, release);

  // insert some more space, then undo
  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(102, 180, 0, pen, press);
  ie(200, 180, 0, pen);
  ie(310, 180, 0, pen);
  ie(0, 0, 0, pen, release);
  undo();

  // test non-ruled insert space
  s1(0, 280);
  s1(30, 280);
  s1(60, 280);
  s1(90, 280);
  scribbleMode->setMode(MODE_INSSPACEVERT);
  ie(102, 420, 0, pen, press);
  ie(103, 440, 0, pen);
  ie(105, 470, 0, pen);
  ie(0, 0, 0, pen, release);
}

// test ruled select and moving strokes between pages
void ScribbleTest::test8()
{
  PageProperties props(700, 800, 0, 40, 100);
  scribbleDoc->setPageProperties(&props, false, true, false);
  // add new page
  s2(400,60);
  doCommand(ID_NEXTPAGENEW);
  scribbleArea->gotoPos(0, Point(0,0));
  doCommand(ID_SELALL);
  doCommand(ID_DELSEL);
  s2(200, 380);
  s2(150, 420);
  s2(200, 420);
  f2(250, 420);
  s2(600, 420);
  s2(200, 460);
  scribbleMode->setMode(MODE_SELECTRULED);
  ie(110, 420, 0, pen, press);
  ie(275, 420, 0, pen);
  ie(350, 420, 0, pen);
  ie(0, 0, 0, pen, release);
  // hack to workaround new behavior that dropping selection outside screen area will not move
  scribbleArea->screenRect = Rect::ltwh(0, 0, 600, 1400);
  // drag selection to second page
  ie(200, 420, 0, pen, press);
  ie(210, 750, 0, pen);
  ie(215, 1300 - 40, 0, pen);  // -40 accounts for change of interpage gap from 60 to 20
  ie(0, 0, 0, pen, release);
  scribbleArea->screenRect = screenRect;
  // put pen down to clear selection
  s2(500, 1300);

  // return to first page and test erasers
  scribbleArea->gotoPos(0, Point(0,0));
  s2(200, 60);
  s2(150, 100);
  s2(200, 100);
  s2(250, 100);
  s2(600, 100);
  s2(200, 140);
  scribbleMode->setMode(MODE_ERASERULED);
  ie(110, 100, 0, pen, press);
  ie(150, 100, 0, pen);
  ie(200, 100, 0, pen);
  ie(250, 130, 0, pen);
  ie(150, 130, 0, pen);
  ie(0, 0, 0, pen, release);
  scribbleMode->setMode(MODE_ERASESTROKE);
  ie(599, 62, 0, pen, press);
  ie(600, 100, 0, pen);
  ie(602, 139, 0, pen);
  ie(0, 0, 0, pen, release);
}

// test ruled mode tools on unruled page
void ScribbleTest::test9()
{
  scribbleArea->gotoPos(0, Point(0,0));
  PageProperties props(700, 800, 0, 0, 0);
  scribbleDoc->setPageProperties(&props, false, true, false);
  // create 4 lines of "text"
  for(int offset = 125; offset < 600; offset += 125) {
    s2(offset, 41);
    s2(offset + 25, 37);
    s2(offset + 50, 42);
    s2(offset + 75, 40);
  }
  for(int offset = 125; offset < 600; offset += 118) {
    s2(offset, 82);
    s2(offset + 25, 79);
    s2(offset + 50, 77);
    s2(offset + 75, 81);
  }
  for(int offset = 115; offset < 600; offset += 121) {
    s2(offset, 118);
    s2(offset + 25, 117);
    s2(offset + 50, 123);
    s2(offset + 75, 120);
  }
  for(int offset = 120; offset < 600; offset += 120) {
    s2(offset, 160);
    s2(offset + 26, 161);
    s2(offset + 53, 157);
    s2(offset + 76, 159);
  }
  // add a bookmark
  scribbleMode->setMode(MODE_BOOKMARK);
  ie(135, 110, 0, pen, press);
  ie(106, 140, 0, pen);
  ie(60, 160, 0, pen);
  ie(0, 0, 0, pen, release);
  // insert space
  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(235, 110, 0, pen, press);
  ie(206, 140, 0, pen);
  ie(184, 195, 0, pen);
  ie(0, 0, 0, pen, release);
  // ruled erase
  scribbleMode->setMode(MODE_ERASERULED);
  ie(60, 90, 0, pen, press);
  ie(140, 92, 0, pen);
  ie(200, 87, 0, pen);
  ie(290, 86, 0, pen);
  ie(385, 89, 0, pen);
  ie(0, 0, 0, pen, release);

  // drop a bookmark off page, then undo - added because this used to cause crash on undo
  scribbleMode->setMode(MODE_BOOKMARK);
  ie(50, 50, 0, pen, press);
  ie(20, 20, 0, pen);
  ie(-100, -100, 0, pen);
  ie(0, 0, 0, pen, release);
  undo();
  redo();


  doCommand(ID_NEXTPAGENEW);
  scribbleArea->gotoPos(1, Point(-10,-10));  // account for previous behavior of NEXTPAGE
  // create hyperref, then convert (along with another stroke) to point to bookmark on first page
  hr(150, 100);
  s2(200, 100);
  doCommand(ID_SELALL);
  // the bookmark list (and the tool) is gone from the UI, but documents still carry bookmarks and links
  //  to them, so a link is made to the first page's bookmark directly - topmost, as the list showed it
  Element* firstbkmk = NULL;
  for(Element* s : scribbleDoc->document->pages[0]->children()) {
    if(s->isBookmark() && (!firstbkmk || s->bbox().top < firstbkmk->bbox().top))
      firstbkmk = s;
  }
  scribbleArea->createHyperRef(firstbkmk);

  // add bookmark to 2nd page ... id should not be serialized for this one
  scribbleMode->setMode(MODE_BOOKMARK);
  ie(135, 150, 0, pen, press);
  ie(106, 180, 0, pen);
  ie(65, 200, 0, pen);
  ie(0, 0, 0, pen, release);

  // return to first page and copy the bookmark - the was crashing before we fixed clone bug with idStr
  doCommand(ID_PREVPAGE);
  doCommand(ID_SELALL);
  doCommand(ID_COPYSEL);
  doCommand(ID_PASTE);
  doCommand(ID_DELSEL);
  // make sure *cut* and paste preserves id
  doCommand(ID_SELALL);
  doCommand(ID_CUTSEL);
  doCommand(ID_PASTE);
  doCommand(ID_NEXTPAGENEW);
}

// test changing properties and ins space ruled with hyperref
void ScribbleTest::test10()
{
  // test creating new doc with different view modes (added because of crash)
  if(!syncSlave) {
    scribbleConfig->set("viewMode", 0);
    scribbleDoc->newDocument();
    scribbleConfig->set("viewMode", 2);
    scribbleDoc->newDocument();
    scribbleConfig->set("viewMode", 1);
    scribbleDoc->newDocument();
  }

  scribbleArea->gotoPos(0, Point(0,0));
  hr(150, 100);
  s2(200, 100);
  f2(250, 100);
  doCommand(ID_SELALL);

  scribbleDoc->activeArea->setStrokeProperties(StrokeProperties(Color::BLUE, -1));
  scribbleDoc->activeArea->setStrokeProperties(StrokeProperties(Color::INVALID_COLOR, 2));
  scribbleDoc->activeArea->setStrokeProperties(StrokeProperties(Color::INVALID_COLOR, 3));
  undo();

  // added due to bug: failed to create undo items for translated multistrokes
  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(104, 100, 0, pen, press);
  ie(195, 98, 0, pen);
  ie(244, 103, 0, pen);
  ie(0, 0, 0, pen, release);
  undo();

  // Note pen not longer changed when selection active
  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(104, 100, 0, pen, press);
  ie(195, 98, 0, pen);
  ie(298, 103, 0, pen);
  ie(0, 0, 0, pen, release);
}

// test column detection and free erase
void ScribbleTest::test11()
{
  scribbleArea->gotoPos(0, Point(0,0));
  PageProperties props(1200, 800, 0, 40, 100);
  scribbleDoc->setPageProperties(&props, false, true, false);
  // create 2 columns with 4 lines of "text" each
  for(int col = 0; col < 1000; col += 550) {
    for(int offset = 125; offset < 600; offset += 125) {
      s2(col + offset, 61);
      s2(col + offset + 25, 67);
      s2(col + offset + 50, 62);
      s2(col + offset + 75, 60);
    }
    for(int offset = 130; offset < 600; offset += 119) {
      s2(col + offset, 102);
      s2(col + offset + 25, 99);
      s2(col + offset + 50, 97);
      s2(col + offset + 75, 101);
    }
    for(int offset = 125; offset < 600; offset += 121) {
      s2(col + offset, 138);
      s2(col + offset + 25, 137);
      s2(col + offset + 50, 143);
      s2(col + offset + 75, 140);
    }
    for(int offset = 120; offset < 600; offset += 120) {
      s2(col + offset, 180);
      s2(col + offset + 26, 181);
      s2(col + offset + 53, 177);
      s2(col + offset + 76, 179);
    }
  }
  // need dense points
  //PointDensityFilter::MAX_POINT_DIST = 2;
  // draw column divider - points need to be dense and we've disabled MAX_POINT_DIST
  ie(640, 20, 0, pen, press);
  ie(605, 220, 0, pen);
  ie(0, 0, 0, pen, release);

  // insert space
  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(225, 62, 0, pen, press);
  ie(350, 64, 0, pen);
  ie(505, 63, 0, pen);
  ie(0, 0, 0, pen, release);

  // apply free eraser to stroke, filled stroke, hyperref
  // ... also want a stroke which will be broken into > 2 pieces
  ie(140, 420, 0, pen, press);
  ie(145, 340, 0, pen);
  ie(150, 420, 0, pen);
  ie(155, 340, 0, pen);
  ie(160, 420, 0, pen);
  ie(0, 0, 0, pen, release);
  s2(200, 379);
  f2(250, 382);
  hr(300, 381);
  scribbleMode->setMode(MODE_ERASEFREE);
  ie(100, 380, 0, pen, press);
  ie(140, 380, 0, pen);
  ie(200, 380, 0, pen);
  ie(290, 380, 0, pen);
  ie(400, 380, 0, pen);
  ie(0, 0, 0, pen, release);
  //PointDensityFilter::MAX_POINT_DIST = 1000;
}

// test scaling ... test12_in.html includes an image
void ScribbleTest::test12()
{
  // easier to figure out what's going on if screen space and Dim space are the same
  scribbleArea->gotoPos(0, Point(0,0));
  // test added because of crash
  scribbleMode->setMode(MODE_BOOKMARK);
  ie(135, 110, 0, pen, press);
  ie(106, 100, 0, pen);
  ie(60, 60, 0, pen);
  ie(0, 0, 0, pen, release);
  undo();
  // back to our regularly scheduled programming...
  s2(200, 179);
  f2(250, 182);
  hr(300, 181);
  doCommand(ID_SELALL);
  // tap the selection to change to move sel free mode (since selectAll no longer ignores moveSelMode) ... nevermind
  //ie(300, 160, 0, pen, press);
  //ie(298, 162, 0, pen);
  //ie(0, 0, 0, pen, release);
  // resize selection
  ie(320, 198, 0, pen, press);
  ie(350, 250, 0, pen);
  ie(450, 300, 0, pen);
  ie(0, 0, 0, pen, release);
  // clear selection
  s2(550, 550);
  doCommand(ID_UNDO);
  doCommand(ID_REDO);
  // apply free eraser to image
  scribbleMode->setMode(MODE_ERASEFREE);
  ie(100, 40, 0, pen, press);
  ie(150, 90, 0, pen);
  ie(200, 140, 0, pen);
  ie(0, 0, 0, pen, release);
}

// test13 - test multiple file documents, since these have been the source of the two data loss bugs found so
//  far in Write
void ScribbleTest::test13()
{
  // setup output path
  std::string sfilename = outPath + u8"/test13_\u4E0B\u5348.html";
  const char* filename = sfilename.c_str();

  // create page 1
  scribbleArea->gotoPos(0, Point(0,0));
  s2(100, 100);
  // create page 2
  doCommand(ID_NEXTPAGENEW);
  scribbleArea->gotoPos(1, Point(-10,-10));  // account for previous behavior of NEXTPAGE
  s2(200, 200);
  // create page 3
  doCommand(ID_NEXTPAGENEW);
  scribbleArea->gotoPos(2, Point(-10,-10));  // account for previous behavior of NEXTPAGE
  s2(300, 300);
  // undo and redo page creation ... added because of a crash
  doCommand(ID_UNDO);
  doCommand(ID_UNDO);
  doCommand(ID_REDO);
  doCommand(ID_REDO);
  // return to page 1
  scribbleArea->gotoPos(0, Point(0,0));
  // save
  if(!syncSlave) {
    //scribbleArea->cfg->set("singleFile", false);
    scribbleDoc->saveDocument(filename, Document::SAVE_MULTIFILE);
    // reopen; only page 1 should be loaded
    scribbleDoc->openDocument(filename);
  }

  // change page properties - apply to all
  PageProperties props(0, 0, 30, 30, 30, Color::YELLOW, Color(0, 0, 0xFF, 0x7F));
  scribbleDoc->setPageProperties(&props, true, false, false);
  // save and reopen
  if(!syncSlave) {
    scribbleDoc->saveDocument(filename);
    scribbleDoc->openDocument(filename);
  }

  // insert a new page after page 1
  doCommand(ID_PAGEAFTER);
  scribbleArea->gotoPos(1, Point(-10,-10));  // account for previous behavior of NEXTPAGE
  s2(150, 150);
  // save and reopen
  if(!syncSlave) {
    scribbleDoc->saveDocument(filename);
    scribbleDoc->openDocument(filename);
  }

  // remove page 3 (formerly page 2)
  doCommand(ID_NEXTPAGENEW);
  doCommand(ID_DELPAGE);
  // save and reopen
  if(!syncSlave) {
    scribbleDoc->saveDocument(filename);
    scribbleDoc->openDocument(filename);
    // load all pages before deleting SVG files
    scribbleDoc->document->ensurePagesLoaded();
    // return to single file config for comparision of file result
    //scribbleArea->cfg->set("singleFile", true);
    // remove SVG files
    scribbleDoc->document->deleteFiles();   //ScribbleDoc::deleteDocument(filename);

    // test other file types
    std::string svgfile = outPath + u8"/test13_\u4E0B\u5348.svg";
    scribbleDoc->saveDocument(svgfile.c_str());
    scribbleDoc->openDocument(svgfile.c_str());
    scribbleDoc->document->ensurePagesLoaded();
    scribbleDoc->document->deleteFiles();   //ScribbleDoc::deleteDocument(svgfile.c_str());

    std::string svgzfile = outPath + u8"/test13_\u4E0B\u5348.svgz";
    scribbleDoc->saveDocument(svgzfile.c_str());
    scribbleDoc->openDocument(svgzfile.c_str());
    scribbleDoc->document->ensurePagesLoaded();
    scribbleDoc->document->deleteFiles();   //ScribbleDoc::deleteDocument(svgzfile.c_str());
  }
}

void ScribbleTest::test14()
{
  scribbleMode->moveSelMode = MODE_MOVESELFREE;  // selectAll no longer ignores moveSelMode
  // easier to figure out what's going on if screen space and Dim space are the same
  scribbleArea->gotoPos(0, Point(0,0));

  s2(200, 179);
  f2(250, 182);
  hr(300, 181);
  doCommand(ID_SELALL);
  // test scale selection with one negative and one positive scale factor
  ie(188, 162, 0, pen, press); // top left corner
  ie(350, 162, 0, pen);
  ie(450, 162, 0, pen);
  ie(0, 0, 0, pen, release);

  // test scale w/ stroke width scaling
  ie(450, 198, 0, pen, press, MODEMOD_PENBTN);
  ie(500, 250, 0, pen, INPUTEVENT_MOVE, MODEMOD_PENBTN);
  ie(550, 300, 0, pen, INPUTEVENT_MOVE, MODEMOD_PENBTN);
  ie(0, 0, 0, pen, release);

  // test rotation
  ie(435, 140, 0, pen, press);
  ie(460, 160, 0, pen);
  ie(490, 190, 0, pen);
  ie(0, 0, 0, pen, release);

  // why not...
  doCommand(ID_UNDO);
  doCommand(ID_REDO);
  scribbleArea->clearSelection();  // undo and redo keep it, and the next pen press would only clear it

  // test smoothing and simplification
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 1.2, ScribblePen::TIP_FLAT | ScribblePen::WIDTH_PR, 1.0, 2.0));
  scribbleDoc->cfg->set("inputSimplify", 4);
  s3();
  scribbleDoc->cfg->set("inputSmoothing", 4);
  s4();
  scribbleDoc->cfg->set("inputSmoothing", 0);
  scribbleDoc->cfg->set("inputSimplify", 0);
}

// add snap to grid and line drawing tests too!
void ScribbleTest::test15()
{
  // switch to relative path data
  SvgWriter::DEFAULT_PATH_DATA_REL = true;

  scribbleArea->gotoPos(0, Point(0,0));
  s2(200, 179);
  f2(250, 182);
  hr(300, 181);

  // make sure realToStr doesn't write "-0"
  ie(400, 180, 0, pen, press);
  ie(410, 180.0004, 0, pen);
  ie(420, 180, 0, pen);
  ie(0, 0, 0, pen, release);

  // test z-order for highlighter (draw under)
  scribbleDoc->app->setPen(ScribblePen(Color::YELLOW, 20, ScribblePen::TIP_CHISEL | ScribblePen::DRAW_UNDER));
  s2(250, 190);
  undo();
  redo();

  s2(310, 180);
  scribbleMode->setMode(MODE_ERASESTROKE);
  ie(300, 180, 0, pen, press);
  ie(300, 180, 0, pen);
  ie(0, 0, 0, pen, release);
  undo();

  // test of reflow that should fail w/ cmpRuled bug (not sorting strokes on line left-to-right)
  scribbleDoc->app->setPen(ScribblePen(Color::BLACK, 1, ScribblePen::TIP_ROUND));
  for(int offset = 15; offset < 500; offset += 139) {
    s1(offset + 60, 120);
    s1(offset + 90, 120);
    s1(offset, 120);
    s1(offset + 30, 120);
  }
  // insert space
  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(102, 300, 0, pen, press);
  ie(200, 300, 0, pen);
  ie(310, 300, 0, pen);
  ie(0, 0, 0, pen, release);

  // test erase on negative insert space
  s2(180 + 60, 420);
  s2(180 + 90, 420);
  s2(180,      420);
  s2(180 + 30, 420);

  scribbleMode->setMode(MODE_INSSPACERULED);
  ie(180 + 45, 420, 0, pen, press);
  ie(180, 420, 0, pen);
  ie(140, 420, 0, pen);
  ie(0, 0, 0, pen, release);

  SvgDocument* svgDoc = SvgParser().parseFragment(
      "<g stroke='green' transform='translate(50, 50)'><rect fill='rgba(0, 0, 255, 0.8)' stroke='none' x='0' y='0' width='20' height='20'/>"
      "<path fill='red' d='M10 10 l2 4 1 2 0 3 -1 1 -1 0z'/></g>");
  Clipboard* clip = scribbleDoc->app->importExternalDoc(svgDoc);
  scribbleDoc->app->clipboard.reset(clip);
  scribbleDoc->app->clipboardPage = NULL;

  doCommand(ID_PASTE);
  doCommand(ID_DELSEL);
  undo();
  undo();
  doCommand(ID_PASTE);
}

// back and forth test for whiteboard

void ScribbleTest::waitForSync()
{
  // wait until all items are sent and echoed back from server, then wait until slave has received all items (same number of byyes)
  // alternative, wait until master and slave stroke counts are equal?
  ScribbleSync* ss = scribbleDoc->scribbleSync;
  while(ss->canSendHist() || ss->rcvdPos != ss->sentPos || ss->bytesRcvd > syncSlave->scribbleDoc->scribbleSync->bytesRcvd)
    ScribbleApp::processEvents();
}

void ScribbleTest::synctest01()
{
  scribbleArea->gotoPos(0, Point(0,0));
  hr(150, 100);
  s2(200, 100);
  f2(250, 100);
  doCommand(ID_SELALL);

  waitForSync();
  syncSlave->synctest01slave1();

  // move the selection
  ie(200, 100, 0, pen, press);
  ie(210, 120, 0, pen);
  ie(220, 160, 0, pen);
  ie(0, 0, 0, pen, release);

  waitForSync();
  syncSlave->synctest01slave2();
}

void ScribbleTest::synctest01slave1()
{
  scribbleArea->gotoPos(0, Point(0,0));
  s2(550, 550);
  // apply free eraser to image
  scribbleMode->setMode(MODE_ERASERULED);
  ie(245, 101, 0, pen, press);
  ie(270, 99, 0, pen);
  ie(300, 100, 0, pen);
  ie(0, 0, 0, pen, release);
}

void ScribbleTest::synctest01slave2()
{
  // restore the deleted stroke
  undo();

  // disconnect and reconnect to whiteboard
  startSyncTest(16);
  // wait for connection
  while(!scribbleDoc->scribbleSync->isSyncActive())
    ScribbleApp::processEvents();
}
