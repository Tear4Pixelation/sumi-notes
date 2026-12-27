#pragma once

#include <vector>
#include <string>
#include <functional>
#include "ulib/fileutil.h"
#include "element.h"

class PageProperties {
public:
  Dim width;
  Dim height;
  Color color;  // paper color
  Dim xRuling;
  Dim yRuling;
  Dim marginLeft;
  Color ruleColor;
  // > 0 draws the ruling as dots of this radius instead of lines: at the grid intersections when both
  //  xRuling and yRuling are set, otherwise as dotted lines along the one ruling that is
  Dim dotRadius;
  // music paper: yRuling is the height of one staff band, with STAFF_LINES lines in it (rulingregion.h);
  //  xRuling and dotRadius are not used
  bool staff;

  PageProperties(Dim w=0, Dim h=0, Dim xr=0, Dim yr=0, Dim ml=0, Color c=Color::WHITE, Color rc=Color::BLUE,
      Dim dr=0, bool st=false);
};

// 1 page = 1 <svg> node
class Document;

// What the layout needs to know about a page's content to collapse its empty end (ScribbleArea), kept while
//  the page is not loaded and across sessions (PageExtentCache).  Page::contentExtent() is the way to it
struct PageExtent
{
  bool known = false;
  bool fromCache = false;  // read from the sidecar, not yet compared with the loaded page
  bool imageBackground = false;
  unsigned int revision = 0;  // the Page::revision measured
  unsigned int layersKey = 0;  // Document::hiddenLayersKey() then: hidden layers have no bounds
  Dim bottom = 0;  // of the lowest content, 0 on an empty page
  Dim yRuling = 0;  // a page that was never loaded does not know its ruling
};

class Page {
public:
  PageProperties props;
  std::unique_ptr<SvgDocument> svgDoc;
  SvgContainerNode* contentNode = NULL;
  SvgContainerNode* ruleNode = NULL;
  bool isCustomRuling = false;
  Timestamp minTimestamp = MAX_TIMESTAMP;
  Timestamp maxTimestamp = 0;
  Document* document = NULL;  // parent document
  // Outline (table of contents) entry for this page; an empty title means the page has no entry.
  // These are a cache of the __outline/__outlinelevel attributes on contentNode - the page's own SVG
  // is the storage, deliberately, rather than a list of {page number, title} on Document.  A
  // document-level list keyed by page number would have to be fixed up by insertPage/deletePage,
  // by undo of either, and by sync, and would silently point at the wrong page whenever one of
  // those was missed.  Living on the page, an entry moves with its page for free.
  std::string outlineTitle;
  // the outline entry above has been read from the file (or the attempt failed): stays set through unload()
  bool outlineRead = false;
  int outlineLevel = 0;
  // Link anchor (docs/agent/links.md): a stable name for this page that a link targets as "#pg-...", so
  //  the link survives the page moving.  Cache of the __pageid attribute on contentNode, assigned on the
  //  first link to the page (PageAnchorItem) and stored in the page like the outline entry.
  std::string anchorId;
  // Page tags (docs/agent/page-tags.md).  The write-pagetag elements are the storage; pageTagIds is a
  //  cache of their ids, kept by onAddStroke/onRemoveStroke, so the document's summary can be written
  //  on save without loading every page.  A page not loaded yet has whatever the summary said when the
  //  document was opened, along with the outline title (unknown until the page loads) and thumbnail.
  std::vector<std::string> pageTagIds;
  std::string pageTagTitle;
  std::string pageTagThumb;  // base64 PNG; empty means it must be rendered on the next save
  void refreshPageTags(const Element* removing = NULL);
  enum loadstatus_t {LOAD_SVG_ERROR=-1, NOT_LOADED=0, LOAD_OK=1} loadStatus = NOT_LOADED;
  // dirtyCount is managed by undo system; page needs to be written out if != 0
  int dirtyCount = 0;
  // Bumped by every change the undo system records - undo and redo included - and never reset.  Unlike
  //  dirtyCount, which a save zeroes and an undo counts back down, it tells two versions of a page apart,
  //  so the sidebar's page thumbnails (docs/agent/page-management.md) key their cache on it.
  unsigned int revision = 0;
  // Unique for the life of the process, never reused - unlike the Page*, whose address a page allocated
  //  after this one is freed can take.  The sidebar's page thumbnails and selection are keyed by it.
  unsigned int uid = nextUid();
  static unsigned int nextUid() { static unsigned int lastUid = 0; return ++lastUid; }
  //int autoSavedDirtyCount = NOT_AUTO_SAVED;  // dirtyCount value of last autosave
  // see contentExtent(); written here and by PageExtentCache only
  PageExtent extent;
  // The page's content extent, or NULL if it is not known without loading the page.  Never loads it: a
  //  loaded page is measured (once per revision), an unloaded one answers from when it was last loaded or
  //  from the document's cache
  const PageExtent* contentExtent();
  int blockIdx = -1;
  std::string fileName;
  std::string autoSaveFileName;

  Dim yRuleOffset = 0;
  // this is a hack for drawing clippings, but in the new SVG model, pages can have an arbitrary 2D
  //  transform, so this is really just a special case of that
  Dim scaleFactor = 1;
  bool isSelected = false;

  Page(Dim w=0, Dim h=0, int idx = -1);
  Page(const PageProperties& _props, const SvgContainerNode* ruling = NULL);
  void initDoc();
  PageProperties getProperties();
  bool setProperties(const PageProperties* props);
  //void changeSpacing(Dim newxruling, Dim newyruling, Dim newmarginLeft);
  void onPageSizeChange();
  void generateRuleLayer(Color pageColor, Dim w, Dim h);
  int getPageNum() const;
  int getLine(Dim y) const;
  int getLine(const Element* s) const;
  std::function<bool(const Element* a, const Element* b)> cmpRuled();
  Dim getYforLine(int line) const;
  Dim height() const;
  Dim width() const;
  Dim yruling(bool usedefault = false) const;
  // The ruling in effect at `pos`: the topmost ruling region containing it, else the page's own.  This
  //  is what every ruled tool should ask, with the gesture's anchor point (usually where it was pressed),
  //  rather than yruling()/getLine(y), which only know the page's ruling.
  RulingFrame rulingAt(Point pos) const;
  // line height relative widths of strokes with these centres are measured in (selectionLineHeight())
  Dim lineHeightFor(const std::vector<Point>& centres) const;
  RulingFrame pageFrame() const;
  // the topmost region containing `pos`, or NULL
  Element* regionAt(Point pos) const;
  std::vector<Element*> regions() const;
  // a region's own controls ("..." button, insert space) obey its layer's lock and visibility, as ink
  //  does; Page::isEditable() stays false for it, which is about ink tools, not these
  bool isRegionEditable(const Element* region) const;
  // the area a frame's ruled tools may act over, in the frame's local coordinates: the page for the
  //  page's own ruling, the region's bounding box for a region's
  Rect frameExtent(const RulingFrame& frame) const;
  // the frame a ruled gesture starting at `pos` works in: rulingAt(pos), and on an unruled page (or
  //  region) the blank line height phased so `pos` sits in the middle of a line - what yRuleOffset
  //  does for the page's own ruling
  //  `nearLines` > 0 lets a press that misses every region still take the frame of one whose outline is
  //  within that many of its own line heights (regionNear)
  RulingFrame gestureFrame(Point pos, Dim nearLines = 0) const;
  // the topmost region whose outline, grown by `lines` of its own line height, contains `pos`
  Element* regionNear(Point pos, Dim lines) const;
  RulingFrame regionFrame(Element* region) const;
  // re-color every region from the page's paper and rule colors (theme change, invert, load)
  void refreshRegions();
  // the rule color a Paper Patch is drawn in: the page's own, except on a page with no ruling of its own
  //  (custom/image background) where it is the theme's, as the default ruling of a new page
  Color regionRuleColor() const;
  Dim xruling() const { return props.xRuling; }
  Dim marginLeft() const { return props.marginLeft; }
  Rect rect() const { return Rect::ltwh(0, 0, width(), height()); }
  // an image in the rule layer: an imported PDF or Noteful page, a scanned page
  bool hasImageBackground() const;
  Color color() const { return props.color; }
  // shownHeight >= 0 (unscaled page units) draws only the top of the page, its drop shadow at that height:
  //  a collapsed page end (ScribbleArea::updateCollapsedPages()); the page itself is unchanged
  void draw(Painter* painter, const Rect& dirty, bool rulelines = true, Dim shownHeight = -1);
  // whether paper of this color comes out dark through the painter's color map (night mode) - where a
  //  marker's multiply would hide it, so it is drawn as screen (Painter::setDarkBackdrop())
  static bool drawsDark(const Painter* painter, Color paper);

  Rect getDirty() const { return SvgPainter::calcDirtyRect(svgDoc.get()); }
  void clearDirty() { SvgPainter::clearDirty(svgDoc.get()); }
  int strokeCount() const { return contentNode ? contentNode->children().size() : 0; }
  Rect getBBox() const { return contentNode->bounds(); }
  void recalcTimeRange(bool force = false);

  Range<ElementIter> children() const;
  // whether any element on the page is tape, which Page::draw paints after everything else
  bool hasTape() const;
  // `layer` defaults to LAYER_CURRENT, i.e. the element is stamped with the document's current
  //  layer.  Every route by which the *user* adds content - a finished stroke, a shape, a pasted
  //  selection, an inserted image, a scanned page - funnels through here, which is what makes "new
  //  things land on the current layer" one rule rather than one per creation site.  Callers that
  //  must preserve an existing layer (free-erase subpaths) pass it explicitly.
  // With no `next`, the insertion point is the end of the element's own layer's run, not the end of
  //  the page, so layers stack.  Undo and sync are unaffected: both express position as a sibling
  //  node, which this only chooses differently.
  void addStroke(Element* s, Element* next = NULL, int layer = LayerList::LAYER_CURRENT);
  void removeStroke(Element* s);
  // first element that sorts above `layer` in z-order, i.e. where a new element on `layer` goes
  Element* layerInsertPos(int layer) const;
  // first element at or above `layer` - where a DRAW_UNDER pen puts its stroke, which must mean
  //  "under all the ink on my layer", not under the whole page.  Images on the layer (scans) are
  //  skipped: the stroke goes above the last one, or a marker would vanish behind the picture
  Element* layerFirstElement(int layer) const;
  // The stacking rule for a ruling region within its own layer's run (docs/agent/ruling-regions.md):
  //  the region goes just above the topmost image of the run that is bigger than it (by area,
  //  imageUnderRegion()), or at the bottom of the run if there is none, above any regions already
  //  there and below every other element - so it is paper over a scan and under the layer's ink and its
  //  small images, and over every lower layer.  `region` may or may not be in the page; it is skipped.
  Element* regionInsertPos(const Element* region, int layer) const;
  // the size test behind it: true when `image` is an image whose bounding box has a larger area than
  //  the region's outline.  Area, not position, so moving either never restacks; only resizing does.
  static bool imageUnderRegion(const Element* image, const Element* region);
  // Put `layer`'s regions where regionInsertPos() says, in document order; nothing moves when they
  //  already are.  Only regions move - ink and images keep the order the user gave them.  The order is
  //  derived, outside the undo system: every path that adds, removes, resizes or restacks an image or
  //  region calls this (or restackRegionsFor()) afterwards, undo/redo and sync included, so each client
  //  arrives at the same order.  Returns whether anything moved.
  bool restackRegions(int layer);
  // restackRegions() for `s`'s layer when `s` is an image or a region - the only elements the rule reads
  void restackRegionsFor(const Element* s);
  // `next`, or if it is a region on `layer`, the first element after it that is not - the sibling an
  //  undo item should record for an element of `layer`, since a region's place is derived and may have
  //  changed by the time the item replays.  An element not on the page is returned as NULL.
  Element* skipLayerRegions(Element* next, int layer) const;
  // where `s` goes back into the page (onto `layer`) when an undo item, sync or a layer move's undo
  //  recorded `next` as its successor: a region beside the same-layer region it was recorded before, or
  //  where the rule puts it; anything else before `next`, but past that layer's regions, and at the end
  //  of its own run if `next` is now on another layer.  NULL `next` is the end of the page.
  Element* restorePos(const Element* s, Element* next, int layer) const;
  // z index of a layer id, 0 when there is no document (a clipping, the ghost page: one layer)
  int layerZ(int layer) const;
  // Move an element to another layer, restacking it into that layer's run (at `next` if given).
  //  Returns the element it used to precede (NULL = it was last), which is exactly what an undo item
  //  needs to put it back: a layer change is also a z-order change, so restoring only the layer id
  //  would leave the element somewhere the user never moved it to.
  Element* moveToLayer(Element* s, int layer, Element* next = NULL);
  // push the layer table's hidden flags onto the nodes; drawing is a tree walk with no access to
  //  the table, so visibility has to be expressed as SVG display
  void applyLayerState();
  // the one gate the editing paths consult: selection, all four erasers, insert space, group,
  //  restyle.  An element on an unknown layer is editable - see LayerList's fail-open rule.
  bool isEditable(const Element* s) const;
  void onAddStroke(Element* s);
  void onRemoveStroke(Element* s);
  const char* getHyperRef(Point pos) const;
  SvgNode* findNamedNode(const char* idstr) const;

  bool saveSVG(IOStream& file, Dim x = 0, Dim y = 0);
  bool saveSVGFile(const char* filename);
  bool loadSVG(SvgDocument* doc);
  bool loadSVGFile(const char* filename = NULL, bool delayload = false);
  bool ensureLoaded(bool checkmem = true);
  void migrateLegacySVG();
  void contentToRuling();
  bool hasOutlineEntry() const { return !outlineTitle.empty(); }
  // set (or clear, with a NULL/empty title) this page's outline entry, writing through to the SVG
  void setOutlineEntry(const char* title, int level);
  void setAnchorId(const char* id);
  void setSelected(bool sel);
  void unload();

  // deepest nesting level an entry may claim; keeps a malformed document from producing a silly tree
  static const int MAX_OUTLINE_LEVEL = 8;
  static Dim BLANK_Y_RULING;
  static const color_t DEFAULT_RULE_COLOR = Color::BLUE;
  //static const int NOT_AUTO_SAVED = INT_MAX;
  static bool enableDropShadow;
};
