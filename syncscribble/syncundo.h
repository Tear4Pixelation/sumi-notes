#ifndef SYNCUNDO_H
#define SYNCUNDO_H

#include "ulib/fileutil.h"
#include "page.h"
#include "layers.h"
#include "ulib/palettegen.h"

class ScribbleDoc;
class UndoPersistWriter;

// persist() writes the item to the on-disk undo history (undopersist.cpp, docs/agent/undo-persistence.md)
#define UNDO_ITEM_METHODS \
  void undo() override; \
  void redo() override; \
  void serialize(IOStream& strm) override; \
  void persist(UndoPersistWriter& out) override; \
  UndoHistoryItem* inverse() override;

// for add/remove items that may need to delete objects
#define ADDRM_UNDO_ITEM_METHODS  UNDO_ITEM_METHODS  void discard(bool undone) override;


// Little point to combining the TargetLayerItem classes into a single class and using switch/case
//  since undo, redo, discard still need to be virtual.  (I've flip-flopped on this a few times)
// commit() was added so that dirtyCount isn't changed unless and until undo item is actually added
//  to history

class UndoHistoryItem {
public:
  virtual ~UndoHistoryItem() {}

  virtual void commit() {}
  virtual void undo() {}
  virtual void redo() {}
  virtual void discard(bool undone) {}
  virtual void serialize(IOStream& strm) {}
  // Unlike serialize(), which sends the live state a peer must reach, this writes the state the item
  //  holds - what undo (or redo) will swap in - plus enough to rebuild the item against the reopened
  //  document.  The default marks the writer failed, so an item type nobody taught to persist drops the
  //  whole saved history instead of saving one that silently skips a step.
  virtual void persist(UndoPersistWriter& out);
  virtual UndoHistoryItem* inverse() { return NULL; }
  // Rough heap held by this item for UndoHistory's memory cap (docs/agent/undo-persistence.md, "In-memory
  //  cap"): the item itself plus content only the history keeps alive, i.e. a deleted stroke or page.
  //  Computed once, when the item is added, so it must be cheap and must not depend on undo state.
  virtual size_t memSize() const { return ITEM_BYTES; }
  // object + allocator header + its slot in hist; a small item is 24-80 bytes
  static constexpr size_t ITEM_BYTES = 64;

  static constexpr unsigned int HEADER                 = 0x00000001;
  static constexpr unsigned int STROKE_ITEM            = 0x00000002;
  static constexpr unsigned int STROKE_ADDED_ITEM      = 0x00010002;
  static constexpr unsigned int STROKE_DELETED_ITEM    = 0x00020002;
  static constexpr unsigned int STROKE_TRANSFORM_ITEM  = 0x00030002;
  static constexpr unsigned int STROKE_TRANSLATE_ITEM  = 0x00040002;
  static constexpr unsigned int STROKE_CHANGE_ITEM     = 0x00050002;
  static constexpr unsigned int SHAPE_CHANGE_ITEM      = 0x00060002;
  static constexpr unsigned int STROKE_LAYER_ITEM      = 0x00070002;
  // carries the STROKE_ITEM bit so ScribbleSync::removeItems() disables it when a peer deletes the region
  static constexpr unsigned int REGION_CHANGE_ITEM     = 0x00080002;
  static constexpr unsigned int STROKES_ITEM           = 0x00000004;
  static constexpr unsigned int PAGE_ITEM              = 0x00000008;
  static constexpr unsigned int PAGE_CHANGED_ITEM      = 0x00010008;
  static constexpr unsigned int PAGE_OUTLINE_ITEM      = 0x00020008;
  static constexpr unsigned int PAGE_ANCHOR_ITEM       = 0x00040008;  // not 0x30008: isA() would take that for PAGE_CHANGED_ITEM
  static constexpr unsigned int DOCUMENT_ITEM          = 0x00000010;
  static constexpr unsigned int PAGE_ADDED_ITEM        = 0x00010010;
  static constexpr unsigned int PAGE_DELETED_ITEM      = 0x00020010;
  // document state that lives in the document config rather than in the SVG tree; deliberately not
  //  DOCUMENT_ITEM, which ScribbleSync::removeItems() treats as a DocumentUndoItem holding a page
  static constexpr unsigned int DOC_STATE_ITEM         = 0x00000020;
  static constexpr unsigned int LAYER_TABLE_ITEM       = 0x00010020;
  static constexpr unsigned int THEME_CHANGE_ITEM      = 0x00020020;
  static constexpr unsigned int DISABLED_ITEM          = 0x00008000;
  virtual unsigned int type() const { return 0; }

  static constexpr int SAVED_STATE_DISCARDED = INT_MAX/2;

  bool isA(unsigned int t) const { return (type() & t) == t; }
};

class UndoGroupHeader : public UndoHistoryItem {
public:
  int pageNum;
  UndoGroupHeader(int pagenum) : pageNum(pagenum), uuid(0) {}
  // memSize() of this header and every item of its group, summed as they are added; UndoHistory's
  //  running total is the sum of these, so it stays right however the group's items change later
  size_t bytes = ITEM_BYTES;
  // in the future, this could include name of action to be undone
  unsigned int type() const override { return HEADER; }

  UUID_t uuid;
};

class DisabledUndoItem : public UndoHistoryItem {
public:
  unsigned int type() const override { return DISABLED_ITEM; }
};

// Stroke level undo items

class StrokeUndoItem : public UndoHistoryItem {
  friend class UndoHistory;
protected:
  Element* s;
  Page* page;
public:
  void commit() override;
  void undo() override;
  void redo() override;
  void discard(bool undone) override;
  unsigned int type() const override { return STROKE_ITEM; }
  StrokeUndoItem(Element* s_, Page* p_);
  Element* getStroke() const { return s; }
  Page* getPage() const { return page; }
};

// next is the stroke immediately preceding this one in the stroke list (i.e. in the z-order)
class StrokeAddedItem : public StrokeUndoItem {
protected:
  Element* next;
public:
  StrokeAddedItem(Element* s_, Page* p_, Element* _next) : StrokeUndoItem(s_, p_), next(_next) {}
  ADDRM_UNDO_ITEM_METHODS
  unsigned int type() const override { return STROKE_ADDED_ITEM; }
};

class StrokeDeletedItem : public StrokeUndoItem {
protected:
  Element* next;
public:
  StrokeDeletedItem(Element* s_, Page* p_, Element* _next) : StrokeUndoItem(s_, p_), next(_next) {}
  ADDRM_UNDO_ITEM_METHODS
  size_t memSize() const override;
  unsigned int type() const override { return STROKE_DELETED_ITEM; }
};

class StrokeChangedItem : public StrokeUndoItem {
private:
  StrokeProperties props;
  void swapProps();
public:
  StrokeChangedItem(Element* s_, Page* p_) : StrokeUndoItem(s_, p_), props(s_->getProperties()) {}
  StrokeChangedItem(Element* s_, Page* p_, const StrokeProperties& props_)
      : StrokeUndoItem(s_, p_), props(props_) {}
  UNDO_ITEM_METHODS
  unsigned int type() const override { return STROKE_CHANGE_ITEM; }
};

// records a change to a shape descriptor (SHAPES_SPEC.md 6); StrokeChangedItem cannot be reused because
//  its StrokeProperties carries only colour and width, never geometry
class ShapeChangedItem : public StrokeUndoItem {
private:
  ShapeParams params;
  void swapParams();
public:
  ShapeChangedItem(Element* s_, Page* p_) : StrokeUndoItem(s_, p_), params(s_->shapeParams()) {}
  ShapeChangedItem(Element* s_, Page* p_, const ShapeParams& params_)
      : StrokeUndoItem(s_, p_), params(params_) {}
  UNDO_ITEM_METHODS
  size_t memSize() const override { return sizeof(*this) + params.points.size()*sizeof(Point); }
  unsigned int type() const override { return SHAPE_CHANGE_ITEM; }
};

// records a change to a ruling region's parameters (outline, ruling, paper); the counterpart of
//  ShapeChangedItem.  Moving, rotating or scaling a region is a StrokeTransformItem instead, like any
//  element - applyTransform() maps the parameters - so this is only for edits a transform cannot express.
class RegionChangedItem : public StrokeUndoItem {
private:
  RulingRegionParams params;
  void swapParams();
public:
  RegionChangedItem(Element* s_, Page* p_) : StrokeUndoItem(s_, p_), params(s_->regionParams()) {}
  RegionChangedItem(Element* s_, Page* p_, const RulingRegionParams& params_)
      : StrokeUndoItem(s_, p_), params(params_) {}
  UNDO_ITEM_METHODS
  unsigned int type() const override { return REGION_CHANGE_ITEM; }
};

// Moves one element to another layer (LAYERS_INVESTIGATION.md).  It carries the sibling position as
//  well as the layer id because the two are not independent: z-order within a page follows the layer
//  table, so changing an element's layer restacks it.  Recording only the id would undo the layer and
//  leave the element where the redo had moved it, which is a change the user never asked for and
//  cannot see a reason for.
class StrokeLayerItem : public StrokeUndoItem {
private:
  int layer;
  Element* next;
  void swapLayer();
public:
  StrokeLayerItem(Element* s_, Page* p_, int layer_, Element* next_ = NULL)
      : StrokeUndoItem(s_, p_), layer(layer_), next(next_) {}
  UNDO_ITEM_METHODS
  unsigned int type() const override { return STROKE_LAYER_ITEM; }
};

class StrokeTranslateItem : public StrokeUndoItem {
private:
  Dim xoffset;
  Dim yoffset;
public:
  //StrokeTranslateItem(Element* s_);
  StrokeTranslateItem(Element* s_, Page* p_, Dim xoffset_, Dim yoffset_);
  UNDO_ITEM_METHODS
  unsigned int type() const override { return STROKE_TRANSLATE_ITEM; }
};

class StrokeTransformItem : public StrokeUndoItem {
private:
  ScribbleTransform transform;
public:
  StrokeTransformItem(Element* s_, Page* p_, const ScribbleTransform& tf) : StrokeUndoItem(s_, p_), transform(tf) {}
  UNDO_ITEM_METHODS
  unsigned int type() const override { return STROKE_TRANSFORM_ITEM; }
};

// Page level undo items

class PageChangedItem : public UndoHistoryItem {
public:
  Page* p;
  PageProperties props;
  void swapProps();
//public:
  PageChangedItem(Page* p_); //, bool saveruling = false);
  PageChangedItem(Page* p_, const PageProperties& props_) : p(p_), props(props_) {}
  void commit() override;
  ADDRM_UNDO_ITEM_METHODS
  unsigned int type() const override { return PAGE_CHANGED_ITEM; }
};

// Change to a page's outline (table of contents) entry.  Deliberately *not* folded into
//  PageProperties/PageChangedItem: ScribbleDoc::setPageProperties(applytoall) assigns one
//  PageProperties struct to every page, so an outline title carried in that struct would be stamped
//  onto the whole document by an unrelated ruling or theme change.
class PageOutlineItem : public UndoHistoryItem {
public:
  Page* p;
  std::string title;
  int level;
  void swapOutline();
//public:
  PageOutlineItem(Page* p_) : p(p_), title(p_->outlineTitle), level(p_->outlineLevel) {}
  PageOutlineItem(Page* p_, const char* title_, int level_)
      : p(p_), title(title_ ? title_ : ""), level(level_) {}
  void commit() override;
  ADDRM_UNDO_ITEM_METHODS
  unsigned int type() const override { return PAGE_OUTLINE_ITEM; }
};

// A page's link anchor (Page::anchorId, docs/agent/links.md) being assigned, as part of the action that
//  creates the first link to the page - so undoing the link takes the anchor with it, and a sync peer
//  gets the anchor its copy of the link points at
class PageAnchorItem : public UndoHistoryItem {
public:
  Page* p;
  std::string anchorId;
  void swapAnchor();
//public:
  PageAnchorItem(Page* p_) : p(p_), anchorId(p_->anchorId) {}
  PageAnchorItem(Page* p_, const char* id_) : p(p_), anchorId(id_ ? id_ : "") {}
  void commit() override;
  ADDRM_UNDO_ITEM_METHODS
  unsigned int type() const override { return PAGE_ANCHOR_ITEM; }
};

// Document level undo items

class DocumentUndoItem : public UndoHistoryItem {
public:
  Page* p;
  int pagenum;
  Document* document;
//public:
  void commit() override;
  void undo() override;
  void redo() override;
  void discard(bool undone) override;
  DocumentUndoItem(Page* p_, int pagenum_, Document* document_);
  unsigned int type() const override { return DOCUMENT_ITEM; }
};

class PageAddedItem : public DocumentUndoItem {
public:
  PageAddedItem(Page* p_, int pagenum_, Document* document_)
      : DocumentUndoItem(p_, pagenum_, document_) {}
  ADDRM_UNDO_ITEM_METHODS
  unsigned int type() const override { return PAGE_ADDED_ITEM; }
};

class PageDeletedItem : public DocumentUndoItem {
public:
  PageDeletedItem(Page* p_, int pagenum_, Document* document_)
      : DocumentUndoItem(p_, pagenum_, document_) {}
  ADDRM_UNDO_ITEM_METHODS
  size_t memSize() const override;
  unsigned int type() const override { return PAGE_DELETED_ITEM; }
};

// Document config state (layer table, theme).  These are undo items for the same reason everything
//  else is: undo items *are* the sync protocol, so state that is not one cannot reach a peer.  Both
//  apply through ScribbleDoc, which owns the config they are persisted in and the UI that follows it.

// One layer's entry in the table; see LayerList::layerState() for why it is per layer.  Like the
//  stroke items, it holds the state to swap *in*, and serialize() reports the live state.
class LayerTableItem : public UndoHistoryItem {
public:
  ScribbleDoc* sd;
  int id;
  bool present;
  LayerInfo info;
  int belowId;
  void swapState();
//public:
  // captures the layer's current state, i.e. what undo restores
  LayerTableItem(ScribbleDoc* sd_, int id_);
  LayerTableItem(ScribbleDoc* sd_, int id_, bool present_, const LayerInfo& info_, int belowId_)
      : sd(sd_), id(id_), present(present_), info(info_), belowId(belowId_) {}
  void commit() override;
  UNDO_ITEM_METHODS
  unsigned int type() const override { return LAYER_TABLE_ITEM; }
};

// The theme recipe plus the document colors derived from it.  The machine-wide default a theme can
//  also be saved as is not here: it is this user's preference, not the document's.
struct ThemeState {
  PaletteRecipe recipe;
  Color pageColor, ruleColor, bookmarkColor, linkColor;
};

class ThemeChangedItem : public UndoHistoryItem {
public:
  ScribbleDoc* sd;
  ThemeState state;
  void swapState();
//public:
  ThemeChangedItem(ScribbleDoc* sd_);  // captures the current theme
  ThemeChangedItem(ScribbleDoc* sd_, const ThemeState& state_) : sd(sd_), state(state_) {}
  void commit() override;
  UNDO_ITEM_METHODS
  unsigned int type() const override { return THEME_CHANGE_ITEM; }
};

// The history is capped by both step count and estimated memory (trimFront(); ScribbleDoc::endAction()
//  applies the undoMaxSteps / undoMaxKB config values) - see docs/agent/undo-persistence.md


// would be nice to have some limited branching of undo history, but we'd need a simple interface
// ... full-blown tree view is way too complicated (http://e-texteditor.com/blog/2006/making-undo-usable)
class UndoHistory {
#ifdef SCRIBBLE_TEST
  friend class ScribbleTest;
#endif
  friend class ScribbleSync;
  friend class UndoPersist;  // reads and rebuilds hist/pos for the on-disk history
  friend class ScribbleArea;  // used for recent stroke select ... we should instead provide methods

public:
  UndoHistory();
  ~UndoHistory();

  void startAction(int pagenum);
  void endAction();
  void addItem(UndoHistoryItem* undoItem);
  // single step through history
  // fancier version would take arg for number of items to undo or redo.  We'd need a method to
  //  return types for last N undo items to display in MS Word style undo dropdown
  int undo();
  int redo();
  bool canUndo() const;
  bool canRedo() const;
  // number of undo/redo *steps* (i.e. actions) available; one step is one UndoGroupHeader-delimited
  //  group, not one item, so these are not derivable from hist.size() and pos
  size_t undoSteps() const;
  size_t redoSteps() const;
  bool undoable() const;
  // pos counted from the start of the session, i.e. including steps trimFront() has dropped since, so a
  //  saved value still compares equal only if no step was added or undone in between (ScribbleApp::penChanged)
  size_t histPos() const { return pos + frontTrimmed; }
  // Drops the oldest whole steps, oldest first, while there are more than maxSteps steps or their
  //  memSize() total exceeds maxBytes.  Never drops a step at or beyond `floor` (an index into hist; sync
  //  passes what the server has not acknowledged yet) or beyond pos, and always keeps the newest undo
  //  step.  Returns the number of items removed from the front: hist indices held elsewhere (ScribbleSync's
  //  rcvdPos/sentPos, ScribbleArea::recentStrokeSelPos) must be shifted down by it.
  //  A page delete gets a grace period from the byte cap (not the step cap): see PAGE_DELETE_GRACE_STEPS.
  size_t trimFront(size_t maxSteps, size_t maxBytes, size_t floor = SIZE_MAX);
  // Page delete grace (docs/agent/undo-persistence.md, "Page delete grace"): a step that deletes pages is
  //  not dropped for size, here or by UndoPersist::save(), until PAGE_DELETE_GRACE_STEPS newer steps follow
  //  it - a deleted PDF or scan page is big, and the size caps made exactly that delete un-undoable.  The
  //  ceiling: the grace only holds while everything it keeps (the delete and every step newer than it)
  //  stays within PAGE_DELETE_MAX_BYTES; past that the normal caps apply.
  static constexpr size_t PAGE_DELETE_GRACE_STEPS = 20;
  static constexpr size_t PAGE_DELETE_MAX_BYTES = size_t(64) << 20;
  // whether the group whose header is hist[header] has a PageDeletedItem (deleting the only page also adds
  //  a blank one, so counting adds against deletes would miss it; moves and Convert to Subpage qualify too)
  bool deletesPages(size_t header) const;
  size_t stepCount() const { return histSteps; }
  size_t heldBytes() const { return histBytes; }
  // recomputes the step count and byte totals after hist was rebuilt directly (UndoPersist::restore)
  void recount();
  static UUID_t newUuid();

  enum { MULTIPAGE = 0x40000000 };  // flag to OR with pagenum to indicate multiple pages are dirtied

private:
  std::vector<UndoHistoryItem*> hist;
  size_t pos;
  unsigned int inAction;
  int actionPageNum;
  size_t histSteps = 0;  // number of HEADER items in hist
  size_t histBytes = 0;  // sum of their UndoGroupHeader::bytes
  size_t frontTrimmed = 0;  // items trimFront() has removed so far
  size_t openGroup = 0;  // index of the header of the group addItem() is filling (valid while inAction > 1)
  void clearUndone(bool undone = true);
};

#endif // UNDO_H
