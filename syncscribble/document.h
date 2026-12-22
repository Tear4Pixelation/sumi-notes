#pragma once

#include "ulib/fileutil.h"
#include "ulib/miniz_gzip.h"
#include "page.h"
#include "syncundo.h"
#include "pugixml.hpp"

struct DocPosition {
  int pagenum;
  Point pos;

  DocPosition(int _pagenum = -1, Dim x = 0, Dim y = 0) : pagenum(_pagenum), pos(x, y) {}
  DocPosition(int _pagenum, Point _pos) : pagenum(_pagenum), pos(_pos) {}
};

struct DocViewBox {
  int pagenum;
  Rect box;
  Dim zoom;

  DocViewBox(int pp = -1, const Rect& r = Rect(), Dim z = 1) : pagenum(pp), box(r), zoom(z) {}
  bool operator==(const DocViewBox& b) { return pagenum == b.pagenum && box == b.box; }
  bool operator!=(const DocViewBox& b) { return !operator==(b); }
  bool isValid() { return pagenum >= 0 && box.isValid(); }
};

struct BgzBlock;  // document.cpp

// One entry of the document's outline (table of contents).  pagenum is computed when the outline is
//  built, never stored, which is what makes an entry immune to pages being inserted or removed above it.
struct OutlineEntry {
  int pagenum;
  std::string title;
  int level;  // nesting depth, 0 = top level

  OutlineEntry(int pn, const std::string& t, int lvl) : pagenum(pn), title(t), level(lvl) {}
};

class Document {
public:
  std::vector<Page*> pages;
  UndoHistory* history;
  // The document's layers (LAYERS_INVESTIGATION.md).  Elements carry only an id; this says what the
  //  ids mean.  Persistence is ScribbleDoc's job - the table rides the per-document config, exactly
  //  as the theme recipe does - so Document just holds it, and a Document with no ScribbleDoc (a
  //  clipping, a thumbnail read) gets the default single layer.
  LayerList layers;
  int dirtyCount = 0;  // managed just as Page.dirtyCount
  // The default ruling color for new pages (cfg ruleColor), set by ScribbleDoc. Image-background pages (PDF, scan) have no ruling of their
  //  own, so the rule color they store is a placeholder; Paper Patch lines on them use this instead.
  Color themeRuleColor = Color::NONE;
  int autoSaveSerialNum = 0;
  pugi::xml_document xmldoc;

  std::unique_ptr<IOStream> blockStream;
  std::vector<bgz_block_info_t> blockInfo;

  enum loadresult_t {LOAD_OK=0, LOAD_FATAL=-1, LOAD_NONFATAL=-2, LOAD_EMPTYDOC=-3, LOAD_NEWERVERSION=-4, LOAD_NONWRITE=-5};
  // document format version
  static const int docFormatVersion = 2;
  // save flags
  typedef unsigned int saveflags_t;
  static constexpr saveflags_t SAVE_NORMAL = 0x0, SAVE_FORCE = 0x1, SAVE_MULTIFILE = 0x2, SAVE_COPY = 0x4,
      /*SAVE_AUTO_BACKUP = 0x8,*/ SAVE_BGZ_PARTIAL = 0x10,
      // write over the open file itself instead of a temp file renamed over it (PDF import's appends to the
      //  file it is creating); every other save of a file is atomic (atomicfile.h)
      SAVE_IN_PLACE = 0x20;
  static size_t memoryLimit;

  Document();
  ~Document();
  int insertPage(Page* p, int where = -1);
  Page* deletePage(int where);  // , bool delstrokes = false);
  bool ensurePagesLoaded();
  bool checkAndClearErrors();
  pugi::xml_node resetConfigNode(pugi::xml_node newcfg = pugi::xml_node());
  pugi::xml_node getConfigNode();

  // Build the outline in page order.  Nothing is cached: page numbers come from the pages' current
  //  positions, so the result is correct by construction after any page insertion, deletion or undo
  //  thereof.  loadpages=false skips pages that have never been loaded (they cannot be known to have
  //  an entry); pages loaded once and since unloaded still count, from their cached title.
  std::vector<OutlineEntry> outline(bool loadpages = true);

  // push the layer table's hidden flags onto every loaded page's elements
  void applyLayerState();

  SvgNode* findNamedNode(const char* idstr, int* pagenumout = NULL) const;
  // page number named by a link fragment ("#pg-..." page anchor or "#page=N", 1-based), or -1
  int findPageTarget(const char* href) const;
  Page* pageForElement(const Element* s) const;
  int pageNumForElement(const Element* s) const;

  bool save(IOStream* outstrm, const char* thumb, saveflags_t flags = SAVE_NORMAL);
  loadresult_t load(IOStream* instrm, bool delayload = false);
  loadresult_t load(const pugi::xml_document& doc, const char* path= "", bool delayload = false, bool ok = true);
  bool deleteFiles();
  bool isModified() const;
  bool isEmptyFile() const;
  int numPages() const { return int(pages.size()); }

  bool saveTo(IOStream* outstrm, const char* thumb, saveflags_t flags);
  bool commitSave(IOStream* outstrm);
  bool saveBgz(IOStream* outstrm, const char* thumb, saveflags_t flags);
  bool canCopyBlock(Page* p, Dim y, BgzBlock& blk, bool keepBytes = true);
  // set once any layer has been hidden: page blocks then carry display="none" that a reload would rewrite
  bool layersEverHidden = false;
  bool loadBgzPage(Page* page);
  Document::loadresult_t loadBgzDoc(IOStream* instrm);
  const char* fileName() const { return blockStream ? blockStream->name() : ""; }
  void checkMemoryUsage(int currpage);

  // --- page extents (Page::contentExtent(), PageExtentCache) ---
  // identifies which layers are hidden: their content has no bounds
  unsigned int hiddenLayersKey() const;
  std::string fileFingerprint;  // UndoPersist::fingerprint() of the file as opened or last saved
  bool extentsUsed = false;  // the layout asked for extents, so they are worth keeping
  bool extentsUnsaved = false;  // measured something the sidecar does not have
};
