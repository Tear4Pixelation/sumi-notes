#include <sstream>
#include "scribbledoc.h"
#include "atomicfile.h"
#include "pentoolbar.h"  // the themed swatches are rebuilt from here when the theme changes
#include "scribblemode.h"
#include "scribblesync.h"
#include "strokebuilder.h"
#include "scribbleapp.h"
#include "tagstore.h"
#include "cover.h"
#include "undopersist.h"
#include "pageextents.h"


ScribbleDoc::ScribbleDoc(ScribbleApp* parent, ScribbleConfig* _cfg, ScribbleMode* _mode)
{
  app = parent;
  globalCfg = _cfg;
  scribbleMode = _mode;
  cfg = new ScribbleConfig(globalCfg);
}

ScribbleDoc::~ScribbleDoc()
{
  closeDocument();
}

void ScribbleDoc::addArea(ScribbleArea* area)
{
  area->scribbleDoc = this;
  area->app = app;
  views.push_back(area);
  if(!activeArea)
    activeArea = area;
  nViews = views.size();
  area->loadConfig(cfg);
  if(document) {
    DocPosition docpos = activeArea ? activeArea->getPos() : DocPosition(0, 0, 0);
    area->gotoPos(docpos.pagenum, docpos.pos, false);  // this ensures currPage is set
    area->pageSizeChanged();
  }
}

void ScribbleDoc::removeArea(ScribbleArea* area)
{
  area->reset();
  views.erase(std::remove(views.begin(), views.end(), area), views.end());
  nViews = views.size();
  if(activeArea == area)
    activeArea = views.empty() ? NULL : views[nViews-1];
  area->scribbleDoc = NULL;
}

// --- Layers (LAYERS_INVESTIGATION.md) ---

void ScribbleDoc::layersChanged(bool restack, bool dirty)
{
  cfg->set("layers", document->layers.serialize().c_str());
  cfg->set("currentLayer", document->layers.currentId);
  if(restack)
    restackLayers();
  document->applyLayerState();
  // the current layer is not an undo item, so nothing else marks the document as needing to be written
  if(dirty)
    document->dirtyCount++;
  uiChanged(UIState::SetPageProps);
  doRefresh();
}

bool ScribbleDoc::editLayer(int id, const std::function<bool(LayerList&)>& edit)
{
  // the edit runs on a copy, and only the resulting state of the one layer is applied: that is what
  //  the undo item records, so applying it any other way would let the two drift.  It also means a
  //  refused edit leaves no empty action behind, and startAction() - which can block on a whiteboard
  //  reconnect - is not reached for nothing.
  LayerList trial = document->layers;
  if(!edit(trial))
    return false;
  LayerInfo info;
  int below = LayerList::BELOW_NONE;
  bool present = trial.layerState(id, &info, &below);
  startAction(activeArea->currPageNum);
  LayerTableItem* item = new LayerTableItem(this, id);
  setLayerState(id, present ? &info : NULL, below);
  history->addItem(item);
  endAction();
  return true;
}

int ScribbleDoc::newLayerId() const
{
  if(!scribbleSync)
    return -1;  // the counter
  const LayerList& layers = document->layers;
  int id;
  do {
    id = LayerList::SHARED_ID_BASE + int(UndoHistory::newUuid() % UUID_t(INT_MAX - LayerList::SHARED_ID_BASE));
  } while(layers.find(id));
  return id;
}

void ScribbleDoc::setLayerState(int id, const LayerInfo* info, int belowId)
{
  LayerList& layers = document->layers;
  LayerInfo before;
  int beforeBelow = LayerList::BELOW_NONE;
  bool had = layers.layerState(id, &before, &beforeBelow);
  layers.setLayerState(id, info, belowId);
  // a layer appearing, disappearing or changing place changes the z-order of what is on it
  bool restack = had != (info != NULL) || (info && beforeBelow != belowId);
  // whatever is selected on a layer that just went out of reach has to be let go, exactly as it is
  //  when the edit is made locally; this is also the path a peer's lock or hide arrives by
  bool lostReach = !info || (info->hidden && !before.hidden)
      || (info->locked && !before.locked && id != layers.currentId);
  if(had && lostReach)
    clearSelection();
  layersChanged(restack, false);
}

void ScribbleDoc::replaceLayerTable(const LayerList& table)
{
  document->layers = LayerList::parse(table.serialize().c_str(), document->layers.currentId);
  clearSelection();
  layersChanged(true);
}

void ScribbleDoc::restackLayers()
{
  const LayerList& layers = document->layers;
  for(Page* page : document->pages) {
    if(page->loadStatus != Page::LOAD_OK)
      continue;
    std::vector<Element*> elements;
    for(Element* s : page->children())
      elements.push_back(s);
    // stable, so the order elements were drawn in within one layer survives a reorder of the layers
    std::stable_sort(elements.begin(), elements.end(), [&layers](const Element* a, const Element* b)
        { return layers.zIndexOf(a->layer()) < layers.zIndexOf(b->layer()); });
    // reinsert in the new order; this is a pure z-order change derived from the table, outside the
    //  undo system for the same reason the table itself is
    for(Element* s : elements) {
      page->contentNode->removeChild(s->node);
      page->contentNode->addChild(s->node);
    }
    page->dirtyCount++;
    page->revision++;
  }
}

bool ScribbleDoc::setCurrentLayer(int id)
{
  int prevId = document->layers.currentId;
  if(!document->layers.setCurrent(id))
    return false;
  // a locked layer is editable only while it is current, so leaving it puts anything selected on it
  //  back out of reach - the selection has to be let go, as it is when a layer is locked
  if(prevId != id && document->layers.isLocked(prevId))
    clearSelection();
  layersChanged();
  return true;
}

int ScribbleDoc::addLayer(const char* name, int aboveIdx)
{
  int id = newLayerId();
  if(id < 0)
    id = document->layers.nextId();
  std::string layername = name ? name : "";
  if(!editLayer(id, [&](LayerList& layers) { return layers.addLayer(layername, aboveIdx, id) == id; }))
    return LayerList::DEFAULT_LAYER;
  return id;
}

int ScribbleDoc::layerElementCount(int id) const
{
  int count = 0;
  for(Page* page : document->pages) {
    if(page->loadStatus != Page::LOAD_OK)
      continue;
    for(Element* s : page->children())
      count += s->layer() == id ? 1 : 0;
  }
  return count;
}

bool ScribbleDoc::removeLayer(int id, int moveContentTo)
{
  if(!document->layers.find(id) || document->layers.size() < 2)
    return false;
  // every page has to be loaded first: an unloaded page can still hold elements on this layer, and
  //  they would be left pointing at a layer that no longer exists
  document->ensurePagesLoaded();
  LayerList after = document->layers;
  if(!after.removeLayer(id))
    return false;
  int target = moveContentTo >= 0 && after.find(moveContentTo) ? moveContentTo : after.currentId;
  startAction(activeArea->currPageNum | UndoHistory::MULTIPAGE);
  for(Page* page : document->pages) {
    std::vector<Element*> elements;
    for(Element* s : page->children()) {
      if(s->layer() == id)
        elements.push_back(s);
    }
    for(Element* s : elements) {
      // the item records the state to *restore*; the move itself is applied here, so addItem's
      //  commit() is what dirties the page - calling redo() as well would count it twice
      int oldlayer = s->layer();
      Element* oldnext = page->moveToLayer(s, target);
      history->addItem(new StrokeLayerItem(s, page, oldlayer, oldnext));
    }
  }
  // the table entry goes *last* in the action, so undo restores the layer before the elements are
  //  moved back onto it, and a peer receives the moves while the layer still exists
  LayerTableItem* item = new LayerTableItem(this, id);
  setLayerState(id, NULL, LayerList::BELOW_NONE);
  history->addItem(item);
  endAction();
  return true;
}

bool ScribbleDoc::setLayerName(int id, const char* name)
{
  std::string layername = name ? name : "";
  return editLayer(id, [&](LayerList& layers) { return layers.setName(id, layername); });
}

// Letting go of a selection on a layer that goes out of reach - anything selected on a layer being
//  locked, unless it is current (which stays editable), and anything on a layer being hidden - is done
//  in setLayerState(), which a peer's edit and an undo pass through as well.
bool ScribbleDoc::setLayerLocked(int id, bool locked)
{
  return editLayer(id, [&](LayerList& layers) { return layers.setLocked(id, locked); });
}

bool ScribbleDoc::setLayerHidden(int id, bool hidden)
{
  return editLayer(id, [&](LayerList& layers) { return layers.setHidden(id, hidden); });
}

// recorded by id and the layer below it, not by index: a peer's concurrent add or remove shifts every
//  index above it, and replaying an index would move a different layer
bool ScribbleDoc::moveLayer(int fromIdx, int toIdx)
{
  const LayerInfo* layer = document->layers.byIndex(fromIdx);
  if(!layer)
    return false;
  return editLayer(layer->id, [&](LayerList& layers) { return layers.moveLayer(fromIdx, toIdx); });
}

// The target may be locked (or hidden): a lock guards a layer against edits made from other layers,
//  and filing ink onto it is exactly how a locked layer is meant to be filled.  What was moved is then
//  out of reach, so the selection is let go, as it is when the layer holding it is locked.
int ScribbleDoc::moveSelToLayer(int id)
{
  Selection* sel = activeArea ? activeArea->currSelection : NULL;
  if(!sel || sel->strokes.empty() || !document->layers.find(id))
    return 0;
  // copy the list: each move restacks the element, and StrokeLayerItem works off the page's node
  //  order, which the selection's own list does not track
  std::vector<Element*> elements(sel->strokes.begin(), sel->strokes.end());
  int nmoved = 0;
  startAction(activeArea->currPageNum);
  for(Element* s : elements) {
    if(s->layer() == id)
      continue;
    int oldlayer = s->layer();
    Element* oldnext = sel->page->moveToLayer(s, id);
    history->addItem(new StrokeLayerItem(s, sel->page, oldlayer, oldnext));
    ++nmoved;
  }
  endAction();
  if(!document->layers.isEditable(id))
    clearSelection();
  if(nmoved)
    doRefresh();
  return nmoved;
}

// the default ruling color of a new page (cfg "ruleColor") is also what Paper Patch lines on a page with no
//  ruling of its own use (Page::regionRuleColor)
void ScribbleDoc::syncPageRuleColor()
{
  if(document)
    document->themeRuleColor = Color::fromArgb(cfg->Int("ruleColor"));
}

void ScribbleDoc::loadConfig(bool refresh)
{
  // the layer table is stored in the document config, so this - the one point every cfg swap passes
  //  through - is where it has to be read back, exactly as the theme palette is invalidated here
  document->layers = LayerList::parse(cfg->String("layers", ""),
      cfg->Int("currentLayer", LayerList::DEFAULT_LAYER));
  document->applyLayerState();
  // every path that swaps cfg (newDocument, openDocument) calls this immediately afterwards, and a
  //  change to the global prefs can move the recipe too, so this is the one place the cached palette
  //  has to be dropped
  paletteValid = false;
  syncPageRuleColor();
  // a different document can carry a different theme, so the swatches follow it; guarded because
  //  loadConfig() also runs while the app is still being constructed
  if(app && app->penToolbar)
    app->penToolbar->refreshPalette();
  for(unsigned int ii = 0; ii < views.size(); ii++)
    views[ii]->loadConfig(cfg);

  if(refresh) {
    pageSizeChanged();  // most forceful way to refresh
    doRefresh();
  }
}

void ScribbleDoc::updateDocConfig(Document::saveflags_t flags)
{
  // a background editor tab has no pane: the position it was left at is already in cfg (editortabs.cpp)
  if((flags & Document::SAVE_COPY) || activeArea) {
    DocPosition docpos = (flags & Document::SAVE_COPY) ? DocPosition(0, 0, 0) : activeArea->getPos();
    cfg->set("pageNum", docpos.pagenum);
    cfg->set("xOffset", docpos.pos.x);
    cfg->set("yOffset", docpos.pos.y);
  }
  cfg->set("docFormatVersion", Document::docFormatVersion);
  updatePageTagSummary(document, cfg);
  cfg->saveConfig(document->resetConfigNode());
}

// Page tags (docs/agent/page-tags.md)

// small enough that a notebook with many tagged pages stays small; wide enough for a hi-dpi card
static const int PAGE_THUMB_WIDTH = 200;

Image ScribbleDoc::renderPageThumbnail(Page* page, int width)
{
  if(!page->ensureLoaded() || page->width() <= 0 || page->height() <= 0 || width < 1)
    return Image(0, 0);
  int height = std::min(int(width*page->height()/page->width() + 0.5), 4*width);
  Image image(width, std::max(height, 1), Image::PNG);
  Painter painter(Painter::PAINT_SW, &image);
  painter.useImageProxies = true;  // a page scan is drawn from a small copy, not decoded at full size
  painter.beginFrame();
  painter.setAntiAlias(true);
  Dim scale = width/page->width();
  painter.scale(scale, scale);
  bool shadow = Page::enableDropShadow;
  Page::enableDropShadow = false;
  Element::FORCE_NORMAL_DRAW = true;  // no selection styling
  page->draw(&painter, page->rect());
  Element::FORCE_NORMAL_DRAW = false;
  Page::enableDropShadow = shadow;
  painter.endFrame();
  return image;
}

static std::string renderPageThumb(Page* page)
{
  Image image = ScribbleDoc::renderPageThumbnail(page, PAGE_THUMB_WIDTH);
  return image.isNull() ? std::string() : base64_encode(image.encode(Image::PNG));
}

void ScribbleDoc::updatePageTagSummary(Document* doc, ScribbleConfig* docCfg)
{
  std::vector<TagStore::PageTags> summary;
  for(int ii = 0; ii < doc->numPages(); ++ii) {
    Page* page = doc->pages[ii];
    if(page->pageTagIds.empty()) {
      page->pageTagThumb.clear();
      continue;
    }
    bool loaded = page->loadStatus == Page::LOAD_OK;
    // a page that has not been loaded has not changed, so its thumbnail from the file still holds
    if(page->pageTagThumb.empty() || (loaded && page->dirtyCount != 0))
      page->pageTagThumb = renderPageThumb(page);
    TagStore::PageTags entry;
    entry.page = ii;
    entry.tagIds = page->pageTagIds;
    entry.title = page->loadStatus == Page::LOAD_OK ? page->outlineTitle : page->pageTagTitle;
    summary.push_back(entry);
  }
  docCfg->set("pagetags", TagStore::formatPageTags(summary).c_str());
}

// outside any input event, nothing else would refresh the page number and the rest of the UI
void ScribbleDoc::gotoPage(int pagenum)
{
  if(!activeArea)
    return;
  activeArea->gotoPage(pagenum);
  doRefresh();
}

void ScribbleDoc::jumpToPage(int pagenum)
{
  if(!activeArea)
    return;
  activeArea->jumpToPage(pagenum);
  doRefresh();
}

bool ScribbleDoc::removePageTags(int pagenum, const std::vector<std::string>& tagIds)
{
  if(pagenum < 0 || pagenum >= document->numPages() || tagIds.empty())
    return false;
  Page* page = document->pages[pagenum];
  if(!page->ensureLoaded())
    return false;
  std::vector<Element*> toRemove;
  for(Element* s : page->children()) {
    if(s->isPageTag() && std::find(tagIds.begin(), tagIds.end(), s->pageTagId()) != tagIds.end())
      toRemove.push_back(s);
  }
  if(toRemove.empty())
    return false;
  clearSelection();
  startAction(pagenum);
  for(Element* s : toRemove)
    page->removeStroke(s);
  endAction();
  return true;
}

void ScribbleDoc::setDocTags(const std::vector<std::string>& tagIds)
{
  cfg->set("tags", TagStore::formatTagList(tagIds).c_str());
  // nothing else marks the document as needing to be written (see layersChanged())
  document->dirtyCount++;
  uiChanged(UIState::SetPageProps);
  doRefresh();
}

int ScribbleDoc::removePageTagElements(Document* doc, const std::vector<std::string>& tagIds)
{
  int changed = 0;
  for(Page* page : doc->pages) {
    if(!page->ensureLoaded())
      continue;
    std::vector<Element*> toRemove;
    for(Element* s : page->children()) {
      if(s->isPageTag() && std::find(tagIds.begin(), tagIds.end(), s->pageTagId()) != tagIds.end())
        toRemove.push_back(s);
    }
    for(Element* s : toRemove)
      page->removeStroke(s);  // not in an action, so deleted outright
    if(!toRemove.empty())
      page->pageTagThumb.clear();
    changed += int(toRemove.size());
  }
  return changed;
}

int ScribbleDoc::renamePageTagElements(Document* doc, const std::string& tagId, const std::string& name)
{
  int changed = 0;
  for(Page* page : doc->pages) {
    if(!page->ensureLoaded())
      continue;
    std::vector<Element*> tags;
    for(Element* s : page->children()) {
      if(s->isPageTag() && tagId == s->pageTagId())
        tags.push_back(s);
    }
    // a new label changes the pill's width, so the tag is rebuilt, keeping its right edge where it was
    for(Element* s : tags) {
      Rect bbox = s->bbox();
      Element* renamed = Element::createPageTag(tagId.c_str(), name.c_str(), Point(bbox.right, bbox.top),
          s->isTodoTag(), s->isTodoDone());
      // keep a color the user gave it
      Color color = s->node->getColorAttr("fill", Color::INVALID_COLOR);
      if(color.isValid())
        setSvgFillColor(renamed->node, color.mulAlphaF(s->node->getFloatAttr("fill-opacity", 1)));
      page->addStroke(renamed, s, s->layer());
      page->removeStroke(s);
    }
    if(!tags.empty())
      page->pageTagThumb.clear();
    changed += int(tags.size());
  }
  return changed;
}

bool ScribbleDoc::checkAndClearErrors(bool forceload)
{
  if(forceload)
    document->ensurePagesLoaded();
  return document->checkAndClearErrors();
}

void ScribbleDoc::openSharedDoc(const char* server, const pugi::xml_node& xml, bool master)
{
  if(!master)
    newDocument();
  if(scribbleSync)
    delete scribbleSync;
  scribbleSync = new ScribbleSync(this);
  scribbleSync->userMessage = [this](std::string msg, int level){ app->showNotify(msg, level); };
  scribbleSync->connectSync(server, xml, master);
  if(!scribbleSync->enableTX)
    ghostPage.reset();
}

void ScribbleDoc::closeDocument()
{
  // disconnectSync starts an event loop via waitForDisconnect, so we must disconnect before calling
  //  ScribbleArea::reset(), since ScribbleArea handling events when in an invalid state can cause crash
  exitPageSelMode();
  jumpHistory.clear();  // its locations belong to the document being closed
  // closed in the saved state: a journal left from before an undo back to it must not bring the undone
  //  edits back on the next open.  A document closed *modified* keeps its journal - that is a discard,
  //  which removes it itself (ScribbleApp::maybeSave), or a save that failed, whose edits it still holds
  // pages measured while it was open, for the next time
  if(document && document->extentsUnsaved)
    PageExtentCache::save(document, false);
  if(document && history && !isModified() && journal.written && journal.journalPath == fileName())
    CrashJournal::documentSaved(this);
  // the state belongs to the document closed here: carried over to the next one (newDocument() after a
  //  kill-like close), closing *that* one removed this document's journal
  journal = JournalState();
  if(scribbleSync)
    delete scribbleSync;
  for(unsigned int ii = 0; ii < views.size(); ii++)
    views[ii]->reset();
  delete document;
  delete cfg;
  ghostPage.reset();
  scribbleSync = NULL;
  document = NULL;
  history = NULL;  // history is owned by document
  cfg = NULL;
}

void ScribbleDoc::newDocument()
{
  closeDocument();
  document = new Document();
  history = document->history;
  cfg = new ScribbleConfig(globalCfg);
  //if(props) setDefaultDims(cfg, props);
  loadConfig(false);
  document->insertPage(generatePage(0), 0);
  for(ScribbleArea* view : views) {
    view->setPageNum(0);  // updateContentDim() access currPage if VIEWMODE_SINGLE
    view->updateContentDim();
    view->gotoPos(0, Point(-10, -10), false);
  }
  pageSizeChanged();  // pageCountChanged() is only for changes due to editing
  // scribbleMode == NULL indicates we are a read-only doc, so no ghost page
  if(scribbleMode)
    ghostPage.reset(generatePage(INT_MAX));
  //fileName = "";
  fileLastMod = 0;
  uiChanged(UIState::SetDoc);
  doRefresh();
}

bool ScribbleDoc::deleteDocument(const char* filename)
{
  Document tempdoc;
  // OK to delay load when deleting doc
  return tempdoc.load(new FileStream(filename), true) == Document::LOAD_OK && tempdoc.deleteFiles();
}

Image ScribbleDoc::extractThumbnail(const char* filename)
{
  return extractEmbeddedImage(filename, "thumbnail", 1 << 18);  // 256KB
}

// Tagged pages' thumbnails follow the document's (and, in a plain .svg, its config), so the head read
//  for a plain file is larger; .svgz reads its whole final block either way.
Image ScribbleDoc::extractPageThumbnail(const char* filename, int pagenum)
{
  return extractEmbeddedImage(filename, fstring("pagethumb-%d", pagenum).c_str(), 1 << 22);
}

Image ScribbleDoc::extractEmbeddedImage(const char* filename, const char* id, size_t headLen)
{
  //static const size_t MAX_BUFF_SIZE = (1 << 20);

  StringRef buff;
  FileStream istrm(filename, "rb");  //std::ifstream istrm(filename, std::ios_base::in | std::ios::binary);
  MemStream infstrm;
  //size_t toread = 16384, bytesread = 0;

  FSPath fileinfo(filename);
  if(fileinfo.extension() == "svgz" || fileinfo.extension() == "gz") {
    minigz_io_t zistrm(istrm);
    auto blockInfo = bgz_get_index(zistrm);
    std::stringstream inf_block;
    if(blockInfo.empty() || !bgz_read_block(zistrm, &blockInfo.back() - 1, minigz_io_t(infstrm)))
      return Image(0,0);
    buff = StringRef(infstrm.data(), infstrm.size());  //buff.len = zstrm.readp((void**)&buff.str, SIZE_MAX);
  }
  else
    buff.len = istrm.readp((void**)&buff.str, headLen);

  int idx = buff.find(fstring("id=\"%s\"", id).c_str());
  if(idx < 0)
    idx = buff.find(fstring("id='%s'", id).c_str());
  if(idx >= 0) {
    idx = buff.find("base64,", idx);
    if(idx >= 0) {
      int end = buff.findFirstOf("'\"", idx);
      if(end >= 0) {
        idx += 7;
        auto dec64 = base64_decode(&buff[idx], end - idx);
        Image img = Image::decodeBuffer(dec64.data(), dec64.size());
        return img;
      }
    }
  }
  return Image(0,0);
}

std::string ScribbleDoc::extractDocConfigValue(const char* filename, const char* name)
{
  StringRef buff;
  FileStream istrm(filename, "rb");
  MemStream infstrm;

  FSPath fileinfo(filename);
  if(fileinfo.extension() == "svgz" || fileinfo.extension() == "gz") {
    minigz_io_t zistrm(istrm);
    auto blockInfo = bgz_get_index(zistrm);
    std::stringstream inf_block;
    if(blockInfo.empty() || !bgz_read_block(zistrm, &blockInfo.back() - 1, minigz_io_t(infstrm)))
      return "";
    buff = StringRef(infstrm.data(), infstrm.size());
  }
  else
    buff.len = istrm.readp((void**)&buff.str, 1 << 18);  // 256KB, same window extractThumbnail uses

  // looking for e.g. <string name="tags" value="t1,t2,..."/> as written by ScribbleConfig::saveConfig()
  int idx = buff.find(fstring("name=\"%s\"", name).c_str());
  if(idx < 0)
    idx = buff.find(fstring("name='%s'", name).c_str());
  if(idx < 0)
    return "";
  idx = buff.find("value=", idx);
  if(idx < 0)
    return "";
  idx += 6;
  char quote = size_t(idx) < buff.len ? buff[idx] : '\0';
  if(quote != '"' && quote != '\'')
    return "";
  ++idx;
  int end = buff.findFirstOf(quote == '"' ? "\"" : "'", idx);
  if(end < 0)
    return "";
  return std::string(&buff[idx], end - idx);
}

std::vector<std::string> ScribbleDoc::extractDocTags(const char* filename)
{
  return TagStore::parseTagList(extractDocConfigValue(filename, "tags").c_str());
}

Document::loadresult_t ScribbleDoc::openDocument(const char* filename, bool delayload)
{
  FileStream* strm = new FileStream(filename, "rb+");
  if(!strm->is_open())
    strm->open("rb");
  return openDocument(strm, delayload);
}

Document::loadresult_t ScribbleDoc::openDocument(IOStream* strm, bool delayload)
{
  Document* newdoc = new Document();
  auto res = newdoc->load(strm, delayload);
  if(res == Document::LOAD_FATAL || (res == Document::LOAD_EMPTYDOC
      && !containsWord("svg svgz html htm", FSPath(strm->name()).extension().c_str()))) {
    delete newdoc;
    return Document::LOAD_FATAL;
  }
  // replace this->document with newdoc
  closeDocument();
  document = newdoc;
  history = document->history;
  cfg = new ScribbleConfig(globalCfg);
  cfg->loadConfig(document->getConfigNode());
  // a page that is not loaded yet cannot say what it is tagged with, so it starts with what the summary
  //  saved with it says; a loaded page's own elements are the answer, and loading replaces this
  for(const TagStore::PageTags& entry : TagStore::parsePageTags(cfg->String("pagetags", ""))) {
    if(entry.page < 0 || entry.page >= document->numPages())
      continue;
    Page* page = document->pages[entry.page];
    if(page->loadStatus == Page::LOAD_OK)
      continue;
    page->pageTagIds = entry.tagIds;
    page->pageTagTitle = entry.title;
  }
  // likewise what is remembered of each page's extent, by its index in the file
  PageExtentCache::load(document);
  // unsaved edits a crash or kill cut off (docs/agent/crash-journal.md): after the summary above, which
  //  describes the file's pages by their index in the file, and before anything reads the config
  bool journalReplayed = scribbleMode && CrashJournal::replay(this, res == Document::LOAD_OK);
  if(!journalReplayed)
    CrashJournal::documentOpened(this);
  loadConfig(false);
  if(res == Document::LOAD_EMPTYDOC)
    document->insertPage(generatePage(0), 0);
  res = cfg->Int("docFormatVersion", 0) > Document::docFormatVersion ? Document::LOAD_NEWERVERSION : res;
  int pagenum = cfg->Int("pageNum", 0);
  Point pos(cfg->Float("xOffset", -10.0f), cfg->Float("yOffset", -10.0f));
  // we do this before calling pageSizeChanged() to prevent unnecessary loading of page 0
  for(ScribbleArea* view : views) {
    view->setPageNum(pagenum);  // updateContentDim() access currPage if VIEWMODE_SINGLE
    view->updateContentDim();
    view->gotoPos(pagenum, pos, false);
  }
  pageSizeChanged();  // pageCountChanged() is only for changes due to editing
  // no ghost page if any load errors to suggest user not modify document
  if((res == Document::LOAD_OK || res == Document::LOAD_EMPTYDOC) && scribbleMode)
    ghostPage.reset(generatePage(INT_MAX));
  // the undo history saved with this exact file, if any; here rather than in a UI path so that every
  //  open - the browser, a tab reloading an idle document, the command line - gets it back
  //  (a replayed journal brought its own, which is the history of the document as it is now)
  if(res == Document::LOAD_OK && scribbleMode && !journalReplayed)
    UndoPersist::restore(this);
  if(journalReplayed)
    app->journalRecovered(this);
  uiChanged(UIState::SetDoc);
  doRefresh();
#if !PLATFORM_IOS
  fileLastMod = getFileMTime(fileName());
#endif
  return res;
}

bool ScribbleDoc::saveDocument(const char* filename, Document::saveflags_t flags)
{
  // a temp file renamed over the target when complete (atomicfile.h); never truncates the target first
  return saveDocument(filename ? new AtomicFileStream(filename) : NULL, flags);
}

bool ScribbleDoc::saveDocument(IOStream* strm, Document::saveflags_t flags)
{
  if(!strm)
    flags |= Document::SAVE_BGZ_PARTIAL;  // whole file will be written if this is not set

  doCancelAction();
  // when saving a copy for sharing, set position to start of document
  updateDocConfig(flags);
  flags |= cfg->Int("compressLevel", 2) << 24;  // ignored for uncompressed formats

  bool ok = false;
  // the thumbnail is drawn by a pane, so a background tab (saved on exit after a peer's edit) goes without
  if(cfg->Bool("saveThumbnail") && activeArea) {
#if PLATFORM_IOS
    IOStream* thumbstrm = strm ? strm : document->blockStream.get();
    if(thumbstrm->type() & IOStream::UIDOCSTREAM) {
      Image iosthumb(1024, 1024);
      activeArea->drawThumbnail(&iosthumb);
      iosSetDocThumbnail(static_cast<UIDocStream*>(thumbstrm)->uiDocument,
        iosthumb.bytes(), iosthumb.width, iosthumb.height);
    }
#endif
    // the frame the document list draws it in (cover.h)
    Image thumbnail(240, int(std::round(240*Cover::PREVIEW_ASPECT)), Image::PNG);
    activeArea->drawThumbnail(&thumbnail);
    auto buff = base64_encode(thumbnail.encode(Image::PNG));
    ok = document->save(strm, (char*)buff.data(), flags);
  }
  else if(cfg->Bool("saveThumbnail") && !strm && fileName()[0]) {
    // no pane to draw one (a background tab saved after a library edit or a peer's): keep the file's own
    //  rather than write none, which emptied the document's library card
    Image kept = extractThumbnail(fileName());
    std::string keptBuff = kept.isNull() ? std::string() : std::string(base64_encode(kept.encode(Image::PNG)));
    ok = document->save(strm, keptBuff.empty() ? NULL : keptBuff.c_str(), flags);
  }
  else
    ok = document->save(strm, NULL, flags);
  if(ok) {
#if !PLATFORM_IOS
    fileLastMod = getFileMTime(fileName());
#endif
    // after the document is safely written, and fingerprinting the file as written
    if(scribbleMode)
      UndoPersist::save(this);
    if(!(flags & Document::SAVE_COPY))
      PageExtentCache::save(document, true);
    // everything the journal held is in the file now (a copy elsewhere leaves the file and journal as they were)
    if(!(flags & Document::SAVE_COPY))
      CrashJournal::documentSaved(this);
    app->refreshUI(this, (1 << UIState::SaveDoc));
  }
  else
    delete strm;

  return ok;
}

// insert pages from another document into the current document (immediately following current page)
Document::loadresult_t ScribbleDoc::insertDocument(IOStream* strm)
{
  Document* otherdoc = new Document();
  Document::loadresult_t res = otherdoc->load(strm, false);
  if(res == Document::LOAD_OK)
    insertPagesFrom(otherdoc);
  delete otherdoc;
  return res;
}

// Moves every page of `otherdoc` (left empty) into this document right after the current page, as one
//  undo step that sync sends like any other.  Shared by Insert Document and Insert PDF
//  (docs/agent/pdf-import.md).  Returns the number of pages moved.
int ScribbleDoc::insertPagesFrom(Document* otherdoc)
{
  int count = otherdoc->numPages();
  if(count <= 0)
    return 0;
  int where = activeArea->currPageNum + 1;
  startAction((where - 1) | UndoHistory::MULTIPAGE);
  while(otherdoc->numPages() > 0) {
    Page* page = otherdoc->deletePage(otherdoc->numPages() - 1);
    document->insertPage(page, where);
  }
  endAction();
  updateGhostPage();
  pageCountChanged(where);
  activeArea->gotoPos(where + 1, Point(-10, -10), false);
  uiChanged(UIState::InsertDoc);
  doRefresh();
  return count;
}

void ScribbleDoc::resetDocPrefs()
{
  delete cfg;
  cfg = new ScribbleConfig(globalCfg);   //cfg->set("bookmarkSerialNum", n);
  paletteValid = false;  // the document's theme override went with the old cfg
}

void ScribbleDoc::doUndoRedo(bool redo)
{
  // keep each view's selection across the step when its elements survive it (pen-and-tools.md)
  std::vector<ScribbleArea::HeldSelection> held;
  for(ScribbleArea* view : views)
    held.push_back(numSelPages > 0 ? ScribbleArea::HeldSelection() : view->holdSelection());
  clearSelection();
  // clear page's dirty rect so we can jump to what was dirtied by undo
  dirtyPage(activeArea->currPageNum);
  int prevpages = document->numPages();
  // handle case of pages added and removed w/ no change in page count (currently just deletion of sole page)
  int docdirty = document->dirtyCount;
  int pagenum = redo ? history->redo() : history->undo();
  // An undone stroke stays in its view's recentStrokes, and the next undo item added - by any action,
  //  e.g. a layer or page property edit - discards it and frees it, leaving groupStrokes() reading
  //  freed memory.  Grouping only ever spans strokes just drawn, so after an undo there is nothing
  //  worth keeping.  Local undo is the only way strokes are left undone; sync restores its position.
  for(ScribbleArea* view : views)
    view->recentStrokes.clear();
  undoRedoUpdate(pagenum, document->numPages() == prevpages && document->dirtyCount != docdirty ? 0 : prevpages);
  for(size_t ii = 0; ii < views.size(); ++ii)
    views[ii]->restoreSelection(held[ii]);
}

// this is split out as a separate fn because it is also used by SyncScribble (for which viewdirty = false)
void ScribbleDoc::undoRedoUpdate(int pagenum, int prevpages, bool viewdirty)
{
  bool multipage = pagenum & UndoHistory::MULTIPAGE;
  pagenum = pagenum & ~UndoHistory::MULTIPAGE;
  int npages = document->numPages();
  if(prevpages != npages || pagenum < 0 || pagenum >= npages) {
    // try to restore each area's position
    pageCountChanged(pagenum, prevpages);
    if(viewdirty && pagenum >= 0) {
      if(pagenum < npages) {
        // page removed - show top of next page ... do this for page added too
        if(prevpages > npages || !activeArea->isPageVisible(pagenum))
          activeArea->viewRect(pagenum, Rect::wh(document->pages[pagenum]->width(), 0));
      }
      else
        activeArea->gotoPage(npages);  // last page removed - show bottom of prev page
    }
    return;
  }
  Page* page = document->pages[pagenum];
  Rect pagedirty = dirtyPage(pagenum);  // update dirty region for all views  //page->getDirty();
  if(!pagedirty.isValid())
    pagedirty = page->rect();
  else if(pagedirty.contains(page->rect())) {
    pageSizeChanged();
  }
  for(size_t ii = 0; ii < nViews; ++ii) {
    if(multipage)
      views[ii]->repaintAll();
    if(viewdirty && views[ii]->currPageNum == pagenum && views[ii]->isVisible(views[ii]->pageDimToDim(pagedirty)))
      viewdirty = false;
  }
  if(viewdirty)
    activeArea->viewRect(pagenum, pagedirty);  // ensure dirty rect is visible
}

// what we want to do: view a specified pos in activeArea; don't change other views
// - problems: we'd have to save other views before making change
void ScribbleDoc::pageCountChanged(int pagenum, int prevpages)
{
  for(unsigned int ii = 0; ii < nViews; ii++)
    views[ii]->pageCountChanged(pagenum, prevpages);
}

// insert a new page before page "where"; we make the new page the current page
Page* ScribbleDoc::generatePage(int where, const PageProperties* props) const
{
  Page* newPage = NULL;
  Page* refPage = document->numPages() > 0 ?
      document->pages[std::max(0, std::min(where, document->numPages()-1))] : NULL;
  // Page::unload() drops ruleNode but keeps isCustomRuling: load the page again before its ruling is copied
  if(!props && refPage && refPage->isCustomRuling && (!refPage->ensureLoaded(false) || !refPage->ruleNode))
    refPage = NULL;
  if(props)
    newPage = new Page(*props);
  // if page that will preceed page being inserted has custom ruling, duplicate it
  else if(refPage && refPage->isCustomRuling && !refPage->ruleNode->hasClass("write-no-dup"))
    newPage = new Page(refPage->getProperties(), refPage->ruleNode);
  else {
    PageProperties defprops(cfg->Float("pageWidth"), cfg->Float("pageHeight"),
        cfg->Float("xRuling"), cfg->Float("yRuling"), cfg->Float("marginLeft"),
        Color::fromRgb(cfg->Int("pageColor")), Color::fromArgb(cfg->Int("ruleColor")), cfg->Float("dotRadius"),
        cfg->Int("staffRuling") != 0);
    newPage = new Page(defprops);
  }
  if(globalCfg->Bool("sRGB"))
    newPage->svgDoc->setAttribute("color-interpolation", "linearRGB");  // SVG spec says default is "sRGB"
  return newPage;
}

void ScribbleDoc::updateGhostPage()
{
  if(ghostPage)
    ghostPage.reset(generatePage(INT_MAX));
}

void ScribbleDoc::newPage(int where, const PageProperties* props)
{
  // if appending page, give `where` appropriate value for undo/redo
  if(where < 0 || where > document->numPages())
    where = document->numPages();
  startAction(where);
  // for double tap to add page, looks like first tap will make last page current, so currPageNum is safe
  insertPage(generatePage(activeArea->currPageNum, props), where);
  endAction();
}

void ScribbleDoc::insertPage(Page* page, int where)
{
  clearSelection();
  where = document->insertPage(page, where);
  if(where >= document->numPages() - 1)
    updateGhostPage();
  for(unsigned int ii = 0; ii < nViews; ii++)
    views[ii]->keepNewPageWhole(where);
  // view the new page
  pageCountChanged(where, document->numPages() - 1);
  activeArea->gotoPage(where);
  activeArea->keepNewPageWhole(where);
  uiChanged(UIState::InsertPage);
}

// Convert to Subpage (docs/agent/ruling-regions.md).  The new page is built complete before it enters the
//  document, while no action is open, so building it records nothing; the swap itself is then a
//  PageDeletedItem + PageAddedItem in one action - one undo step that restores the original page object,
//  and for sync one <deletepage> plus one <addpage>, which carries the finished page's content (an
//  <addpage> serializes its page when sent, so stroke items on top of it would arrive twice).
bool ScribbleDoc::convertToSubpage(int pagenum, const PageProperties& props)
{
  if(pagenum < 0 || pagenum >= document->numPages())
    return false;
  Page* orig = document->pages[pagenum];
  if(!orig->ensureLoaded())
    return false;
  clearSelection();

  SubpagePlacement place = subpagePlacement(orig->width(), orig->height(), props.width, props.height,
      props.xRuling, props.yRuling);
  PageProperties newprops = props;
  newprops.width = place.width;
  newprops.height = place.height;
  Page* page = generatePage(pagenum, &newprops);
  // before `document` is set: with one, ensureLoaded() would run the memory check for a page not in it
  if(orig->hasOutlineEntry())
    page->setOutlineEntry(orig->outlineTitle.c_str(), orig->outlineLevel);
  // addStroke reads the layer table through it; nothing reaches the history since no action is open
  page->document = document;
  // the old page's paper goes under everything, on the bottom layer: its ink keeps its own layers above it
  const LayerInfo* bottom = document->layers.byIndex(0);
  int bottomlayer = bottom ? bottom->id : LayerList::DEFAULT_LAYER;
  ScribbleTransform shift = ScribbleTransform().translate(place.offset.x, place.offset.y);
  // added in the old page's coordinates, then shifted, as Selection::stealthTransform does
  auto addShifted = [&](Element* element, int layer) {
    page->addStroke(element, NULL, layer);
    element->applyTransform(shift);
    element->commitTransform();
  };

  // A page whose background is an image (PDF, scan, Noteful) has no ruling a patch could reproduce, so the
  //  image itself comes across, as content.  It keeps write-pdf-background, so it keeps its resolution.
  if(orig->hasImageBackground()) {
    for(SvgNode* node : orig->ruleNode->children()) {
      if(node->type() != SvgNode::IMAGE)
        continue;
      SvgNode* image = node->clone();
      addShifted(image->hasExt() ? static_cast<Element*>(image->ext()) : new Element(image), bottomlayer);
    }
  }
  else {
    // the patch carries the old page's ruling, phased as on the old page (pageFrame: the blank-page offset)
    RulingFrame frame = orig->pageFrame();
    RulingRegionParams params = RulingRegionParams::fromRect(orig->rect(), frame.xRuling, frame.yRuling,
        frame.dotRadius, frame.staff);
    params.origin = frame.origin;
    params.sanitize();
    addShifted(Element::createRulingRegion(params, orig->props.color, orig->regionRuleColor()), bottomlayer);
  }
  // then the content in document order, each on its own layer: added after the patch or image, so ink on the
  //  bottom layer stays over them, and regions already on the page restack over the new patch as usual
  for(Element* element : orig->children())
    addShifted(element->cloneNode(), element->layer());

  startAction(pagenum);
  document->deletePage(pagenum);
  document->insertPage(page, pagenum);
  endAction();
  if(pagenum >= document->numPages() - 1)
    updateGhostPage();
  pageCountChanged(pagenum, document->numPages());
  activeArea->gotoPage(pagenum);
  uiChanged(UIState::InsertPage);
  doRefresh();
  return true;
}

void ScribbleDoc::deletePage(int where)
{
  if(document->numPages() < 2)
    return;
  clearSelection();
  document->pages[where]->isSelected = true;
  deletePages();
}

void ScribbleDoc::deletePages()
{
  int where = -1;
  int prevpages = document->numPages();
  // find first visible page that will not be deleted
  Page* prevpospage = NULL;
  Point prevpos;
  for(int ii = 0; ii < document->numPages(); ++ii) {
    Page* p = document->pages[ii];
    if(!p->isSelected && activeArea->isPageVisible(ii)) {
      prevpospage = p;
      prevpos = activeArea->screenToDim(Point(0,0)) - activeArea->getPageOrigin(ii);
      break;
    }
  }

  for(int ii = 0; ii < document->numPages();) {
    if(document->pages[ii]->isSelected) {
      if(where < 0)
        startAction(ii | UndoHistory::MULTIPAGE);
      where = ii;
      document->pages[ii]->isSelected = false;
      document->deletePage(ii);
    }
    else
      ++ii;
  }
  if(where < 0)
    return;
  if(document->numPages() < 1)
    document->insertPage(generatePage(0), 0);
  endAction();
  if(where >= document->numPages())
    updateGhostPage();
  pageCountChanged(where, prevpages);  // this will set curr page to "where"
  // restore view position
  // what if no deleted pages were visible initially? ... difficult to determine if this is the case
  if(prevpospage)
    activeArea->gotoPos(prevpospage->getPageNum(), prevpos, false);

  uiChanged(UIState::DeletePage);
}

void ScribbleDoc::pastePages(Clipboard* clipboard, int where)
{
  clearSelection();  // clear stroke selection/page selection
  int prevpages = document->numPages();

  // getPos() uses the current page, so make sure it's the first visible page!
  activeArea->setPageNum(activeArea->dimToPageNum(activeArea->screenToDim(Point(0,0))));
  DocPosition prevpos = activeArea->getPos();
  Page* prevpospage = document->pages[prevpos.pagenum];
  int numpaste = clipboard->content->children().size();

  startAction((where - 1) | UndoHistory::MULTIPAGE);
  for(SvgNode* n : clipboard->content->children()) {
    Page* p = new Page;
    if(n->type() == SvgNode::DOC)
      p->loadSVG(static_cast<SvgDocument*>(n->clone()));
    // a copy of a page must not take over the original's link anchor (docs/agent/links.md); not yet in
    //  the document, so this needs no undo
    if(!p->anchorId.empty() && document->findPageTarget(p->anchorId.c_str()) >= 0)
      p->setAnchorId("");
    document->insertPage(p, where++);
  }
  endAction();
  updateGhostPage();
  pageCountChanged(where - numpaste, prevpages);

  activeArea->gotoPos(prevpospage->getPageNum(), prevpos.pos, false);
  // pasted pages being visible takes precedence
  if(!activeArea->isPageVisible(where - 1) && !activeArea->isPageVisible(where - numpaste))
    activeArea->gotoPage(where - numpaste);

  uiChanged(UIState::InsertPage);
}

// pagenum < 0 to select range from previous page to -pagenum-1; 0 - npages-1 to toggle single page;
//  SelectPagesFlags for select all, invert selection
void ScribbleDoc::selectPages(int pagenum)  //, Point toolpos)
{
  int first = pagenum, last = pagenum;
  bool forcesel = pagenum < 0 || pagenum == PAGESEL_ALL;
  if(pagenum < 0) {
    pagenum = std::min(-pagenum-1, document->numPages() - 1);
    first = std::min(pagenum, prevSelPageNum);
    last = std::max(pagenum, prevSelPageNum);
  }
  else if(pagenum > document->numPages() - 1) {
    first = 0;
    last = document->numPages() - 1;
  }
  for(int ii = first; ii <= last; ++ii) {
    Page* p = document->pages[ii];
    numSelPages += !p->isSelected ? 1 : (forcesel ? 0 : -1);
    p->setSelected(forcesel ? true : !p->isSelected);
  }
  if(pagenum < document->numPages())
    prevSelPageNum = pagenum;
  if(first != last)
    repaintAll();
  // popup tools not shown for stroke selection sel all/inv sel either (tools avail on overflow menu anyway)
  //if(numSelPages > 0 && cfg->Bool("popupToolbar"))  //&& !toolpos.isNaN()
  //  app->showSelToolbar(activeArea->screenToGlobal(toolpos.isNaN() ? activeArea->screenRect.center() : toolpos));
}

void ScribbleDoc::deleteSelection()
{
  if(numSelPages > 0) {
    deletePages();
    numSelPages = 0;
    prevSelPageNum = 0;
  }
  else
    activeArea->deleteSelection();
}

void ScribbleDoc::clearSelection()
{
  if(numSelPages > 0) {
    for(Page* p : document->pages)
      p->setSelected(false);
    numSelPages = 0;
    prevSelPageNum = 0;
  }
  else {
    for(unsigned int ii = 0; ii < views.size(); ii++) {
      if(views[ii]->currSelection)
        views[ii]->clearSelection();
    }
  }
}

// can't include in clearSelection() since we also call that for, e.g., undo and pasting pages
void ScribbleDoc::exitPageSelMode()
{
  if(scribbleMode && scribbleMode->getMode() == MODE_PAGESEL) {
    clearSelection();
    scribbleMode->setMode(MODE_STROKE);
  }
}

void ScribbleDoc::doCancelAction()
{
  // no pane, no action in progress: a background editor tab
  if(activeArea)
    activeArea->doCancelAction();
}

// set dimensions for future pages
void ScribbleDoc::setDefaultDims(ScribbleConfig* c, const PageProperties* props)
{
  if(props->width > 0)
    c->set("pageWidth", props->width);
  if(props->height > 0)
    c->set("pageHeight", props->height);
  c->set("xRuling", props->xRuling);
  c->set("yRuling", props->yRuling);
  c->set("marginLeft", props->marginLeft);
  c->set("dotRadius", props->dotRadius);
  c->set("staffRuling", props->staff ? 1 : 0);
  c->set("pageColor", int(props->color.argb()));
  c->set("ruleColor", int(props->ruleColor.argb()));
  //if(props->ruleLayer) {
  //  c->setRuling("default", new RuleLayer(*props->ruleLayer));
  //}
}

// should move this (these?) somewhere else; also, get rid of clip check in setPageProperties
static bool doesClipPageStrokes(const PageProperties* props, Page* page)
{
  Rect r = page->getBBox();
  return (props->width != 0 && r.right > props->width && r.right < page->props.width)
      || (props->height != 0 && r.bottom > props->height && r.bottom < page->props.height);
}

bool ScribbleDoc::doesClipStrokes(const PageProperties* props, bool applytoall)
{
  if(!applytoall)
    return doesClipPageStrokes(props, activeArea->currPage);
  for(Page* page : document->pages) {
    if((numSelPages == 0 || page->isSelected) && doesClipPageStrokes(props, page))
      return true;
  }
  return false;
}

// TODO: enum RulingFlags {RULING_ALL=1, RULING_DFLT=2, RULING_GLOBAL=4, RULING_NOUNDO=8};
bool ScribbleDoc::setPageProperties(const PageProperties* props, bool applytoall, bool docdefault, bool global, bool undoable)
{
  if(undoable)
    startAction(activeArea->currPageNum | (applytoall ? UndoHistory::MULTIPAGE : 0));
  bool clipped = false;
  if(applytoall) {
    for(Page* page : document->pages) {
      if(numSelPages == 0 || page->isSelected)
        clipped = page->setProperties(props) || clipped;
    }
  }
  else
    clipped = activeArea->currPage->setProperties(props);
  if(undoable)
    endAction();
  pageSizeChanged();
  // set doc and/or global defaults
  if(docdefault)
    setDefaultDims(cfg, props);
  if(global)
    setDefaultDims(globalCfg, props);
  //if(docdefault || global || (activeArea->currPageNum == document->numPages() - 1 && activeArea->currPage->isCustomRuling))
  updateGhostPage();
  uiChanged(UIState::SetPageProps);
  doRefresh();
  return clipped;
}

Color ScribbleDoc::tapeThemeColor()
{
  const Palette& pal = palette();
  return (pal.families.empty() ? pal.neutral : pal.families.front().base).opaque();
}

const Palette& ScribbleDoc::palette()
{
  if(!paletteValid) {
    PaletteRecipe recipe = cfg->themeRecipe();
    if(!themePaletteGenerated || recipe != themePaletteRecipe) {
      themeGenKnown = generatePalette(recipe, &themePalette);
      themePaletteRecipe = recipe;
      themePaletteGenerated = true;
    }
    paletteValid = true;
  }
  return themePalette;
}

void ScribbleDoc::setTheme(const PaletteRecipe& recipe, bool applyPages, bool globalDefault, bool ownAction)
{
  // One action for the recipe and the page recolor, so one Ctrl+Z puts both back - and so the recipe
  //  reaches a whiteboard peer at all, since undo items are the sync protocol (COLORS_SPEC.md §8).
  if(ownAction)
    startAction(activeArea->currPageNum | (applyPages ? UndoHistory::MULTIPAGE : 0));
  ThemeChangedItem* item = new ThemeChangedItem(this);  // the theme to restore
  cfg->setThemeRecipe(recipe);
  if(globalDefault)
    globalCfg->setThemeRecipe(recipe);
  paletteValid = false;
  const Palette& pal = palette();

  // the recipe is also the source of the page defaults, so a page added later matches the theme
  cfg->set("pageColor", int(pal.paper.argb()));
  cfg->set("ruleColor", int(pal.rule.argb()));
  syncPageRuleColor();
  // Accents are part of the theme too (COLORS_SPEC.md §10.3): a bookmark or link in some unrelated
  //  blue is the one thing on the page that ignores the palette.  These were global-only; writing
  //  them to the document config as well is what resolves the inconsistency the spec flagged, and
  //  costs nothing because cfg falls through to globalCfg for documents that have no theme.
  cfg->set("bookmarkColor", int(pal.bookmark.argb()));
  cfg->set("linkColor", int(pal.link.argb()));
  if(globalDefault) {
    globalCfg->set("pageColor", int(pal.paper.argb()));
    globalCfg->set("ruleColor", int(pal.rule.argb()));
    globalCfg->set("bookmarkColor", int(pal.bookmark.argb()));
    globalCfg->set("linkColor", int(pal.link.argb()));
  }
  history->addItem(item);

  if(applyPages) {
    // Deliberately not setPageProperties(): that applies one PageProperties to every page, and since
    //  Page::setProperties() assigns the whole struct, it would flatten each page's own ruling and
    //  (for any page whose size differs) its dimensions onto the current page's. A theme changes two
    //  colors and must leave the rest of each page alone, so each page gets its own props back with
    //  only color and ruleColor replaced.
    for(Page* page : document->pages) {
      // Pages whose background is an image - PDF import, document scan - are skipped: their paper is
      //  the image, so recoloring underneath it does nothing visible and only dirties the page.
      if(page->isCustomRuling) {
        page->refreshRegions();  // patches there follow the new theme rule color via regionRuleColor()
        continue;
      }
      PageProperties props = page->getProperties();
      props.color = pal.paper;
      props.ruleColor = pal.rule;
      page->setProperties(&props);
    }
  }
  if(ownAction)
    endAction();
  if(applyPages)
    pageSizeChanged();
  themeApplied();
}

ThemeState ScribbleDoc::themeState() const
{
  ThemeState state;
  state.recipe = cfg->themeRecipe();
  state.pageColor = Color::fromArgb(cfg->Int("pageColor"));
  state.ruleColor = Color::fromArgb(cfg->Int("ruleColor"));
  state.bookmarkColor = Color::fromArgb(cfg->Int("bookmarkColor"));
  state.linkColor = Color::fromArgb(cfg->Int("linkColor"));
  return state;
}

// The document half of setTheme() only: the machine-wide default is this user's, and the pages are
//  recolored by their own PageChangedItems.  Note that undoing the theming of a document that had
//  none leaves it with an explicit recipe equal to the inherited one - the same palette, now pinned.
void ScribbleDoc::applyThemeState(const ThemeState& state)
{
  cfg->setThemeRecipe(state.recipe);
  cfg->set("pageColor", int(state.pageColor.argb()));
  cfg->set("ruleColor", int(state.ruleColor.argb()));
  cfg->set("bookmarkColor", int(state.bookmarkColor.argb()));
  cfg->set("linkColor", int(state.linkColor.argb()));
  themeApplied();
}

void ScribbleDoc::themeApplied()
{
  paletteValid = false;
  // ScribbleApp caches the bookmark color in a member, so the config write alone would not take
  //  effect until the next restart
  app->bookmarkColor = Color::fromArgb(cfg->Int("bookmarkColor"));
  updateGhostPage();
  // the pen toolbar's swatches are generated from this palette, so they have to be rebuilt here -
  //  setPen() early-returns when the pen has not changed, which a theme change does not do
  if(app->penToolbar)
    app->penToolbar->refreshPalette();
  uiChanged(UIState::SetPageProps);
  doRefresh();
}

// Restyle (COLORS_SPEC.md §7).  Deliberate deviation from the spec: strokes carry **no `__inkbase`**.
//
// The spec had each stroke record which reference-palette entry it came from, so a restyle could look
//  it up later.  That is unnecessary here, because at the moment of restyling we know both palettes -
//  the old recipe is still in cfg, and the new one is the argument - so a stroke can be identified by
//  its literal color being an exact member of the *old* palette.  Two things fall out of that, both
//  strictly better: no new file-format attribute, and strokes drawn before this feature existed are
//  restyleable, where a tag-based scheme could only ever restyle strokes drawn after it shipped.
//
// The cost is that a document carried through several themes without restyling keeps only its most
//  recent theme's strokes mappable; older ink is left alone.  That is the same "leave it alone" rule
//  that protects imported PDFs and deliberately off-palette strokes, so it fails safe.
int ScribbleDoc::restyleToTheme(const PaletteRecipe& recipe, bool applyPages, bool globalDefault)
{
  // Copy, not reference: setTheme() regenerates the cached palette in place and would leave this
  //  dangling - and every mapping below is from the OLD palette.
  Palette oldPal = palette();
  document->ensurePagesLoaded();  // a delay-loaded page cannot be restyled

  // One action around *both* halves.  setTheme() opens its own action for the recipe and the page
  //  recolor, so letting it do that here would make a restyle two undo steps - press Ctrl+Z once and
  //  the strokes revert while the paper and the recipe stay on the new theme, which looks like a bug
  //  and is one.
  int nchanged = 0;
  startAction(activeArea->currPageNum | UndoHistory::MULTIPAGE);
  setTheme(recipe, applyPages, globalDefault, false);
  const Palette& newPal = palette();
  for(Page* page : document->pages) {
    // copy the element list: setProperties() can replace an element (see Selection::setStrokeProperties)
    std::vector<Element*> elements;
    for(Element* s : page->children())
      elements.push_back(s);
    for(Element* s : elements) {
      // Groups and text descend recursively and need the clone dance that Selection does; a plain
      //  stroke is the overwhelming case and the only one handled here.  Skipping the rest is why
      //  this reports a count rather than claiming to have restyled everything.
      if(s->containerNode() || s->node->type() == SvgNode::TEXT)
        continue;
      StrokeProperties props = s->getProperties();
      if(!props.color.isValid())
        continue;
      Color mapped;
      if(!newPal.mapFrom(oldPal, props.color, &mapped))
        continue;              // not the old theme's ink - leave it exactly as it is
      if(mapped == props.color)
        continue;              // already right; do not manufacture an undo item for a no-op
      StrokeChangedItem* undoitem = new StrokeChangedItem(s, page);
      if(s->setProperties(StrokeProperties(mapped, -1))) {
        history->addItem(undoitem);
        ++nchanged;
      }
      else
        delete undoitem;
    }
  }
  endAction();
  pageSizeChanged();
  doRefresh();
  return nchanged;
}

// Set or clear a page's outline entry.  Note this goes through the undo system rather than calling
//  Page::setOutlineEntry() directly: undo items are the sync protocol, so doing it here is also what
//  makes the entry reach other clients of a shared document.
bool ScribbleDoc::setPageOutline(int pagenum, const char* title, int level)
{
  if(pagenum < 0 || pagenum >= document->numPages())
    return false;
  Page* page = document->pages[pagenum];
  if(!page->ensureLoaded())
    return false;
  std::string newtitle(title ? title : "");
  int newlevel = newtitle.empty() ? 0 : std::min(std::max(0, level), int(Page::MAX_OUTLINE_LEVEL));
  if(page->outlineTitle == newtitle && page->outlineLevel == newlevel)
    return false;  // nothing to do; don't push an empty undo step

  startAction(pagenum);
  if(history->undoable())
    history->addItem(new PageOutlineItem(page));  // records the *previous* entry, as PageChangedItem does
  // no dirtyCount++ here: UndoHistory::addItem() calls commit(), which does it - the same convention
  //  Page::setProperties() follows
  page->setOutlineEntry(newtitle.c_str(), newlevel);
  endAction();
  return true;
}

// A page to re-insert in a move: a clone, never the page itself.  PageDeletedItem frees its page when
//  the history is discarded, so a page both deleted and re-added would be freed while still in the
//  document.  This is what cut and paste of pages does too (pastePages).
static Page* clonePage(Page* page)
{
  page->ensureLoaded();
  SvgNode* svg = page->svgDoc->clone();
  if(!svg->hasClass("write-page"))
    svg->addClass("write-page");
  Page* clone = new Page;
  clone->loadSVG(static_cast<SvgDocument*>(svg));
  return clone;
}

bool ScribbleDoc::nestOutlineEntry(int srcpage, int parentpage)
{
  std::vector<OutlineEntry> entries = outline(true);
  int nentries = int(entries.size());
  auto indexOf = [&](int pagenum){
    for(int ii = 0; ii < nentries; ++ii) {
      if(entries[ii].pagenum == pagenum)
        return ii;
    }
    return -1;
  };
  // one past the last entry nested under entries[idx]
  auto subtreeEnd = [&](int idx){
    int end = idx + 1;
    while(end < nentries && entries[end].level > entries[idx].level)
      ++end;
    return end;
  };
  // the page an entry's section ends at: that of the next entry not nested under it
  auto sectionEndPage = [&](int idx){
    int end = subtreeEnd(idx);
    return end < nentries ? entries[end].pagenum : document->numPages();
  };

  int src = indexOf(srcpage);
  if(src < 0)
    return false;
  int srcend = subtreeEnd(src);
  int newlevel, insertat;
  if(parentpage == OUTLINE_OUTDENT) {
    // out of its parent, to straight after the parent's section - where dragging it out of a group puts it
    int parent = src - 1;
    while(parent >= 0 && entries[parent].level >= entries[src].level)
      --parent;
    if(parent < 0)
      return false;
    newlevel = entries[parent].level;
    insertat = sectionEndPage(parent);
  }
  else if(parentpage >= 0) {
    int parent = indexOf(parentpage);
    if(parent < 0 || (parent >= src && parent < srcend))
      return false;
    newlevel = std::min(entries[parent].level + 1, int(Page::MAX_OUTLINE_LEVEL));
    insertat = sectionEndPage(parent);
  }
  else {
    if(entries[src].level == 0)
      return false;
    // After the top-level section it sits in, not where it is: promoted in place, it would adopt every
    //  sibling that follows it, since nesting is only ever positional.
    int top = src;
    while(top > 0 && entries[top].level > 0)
      --top;
    newlevel = 0;
    insertat = sectionEndPage(top);
  }

  int firstpage = entries[src].pagenum;
  int npages = sectionEndPage(src) - firstpage;
  int delta = newlevel - entries[src].level;
  // insertat == firstpage + npages means the section already ends where it is going
  bool movepages = insertat < firstpage || insertat > firstpage + npages;
  if(delta == 0 && !movepages)
    return false;

  clearSelection();
  int dest = movepages && insertat > firstpage ? insertat - npages : (movepages ? insertat : firstpage);
  startAction(std::min(firstpage, dest) | UndoHistory::MULTIPAGE);
  if(movepages) {
    // clones are inserted, never the pages just deleted (clonePage)
    std::vector<Page*> clones;
    for(int ii = firstpage; ii < firstpage + npages; ++ii)
      clones.push_back(clonePage(document->pages[ii]));
    for(int ii = 0; ii < npages; ++ii)
      document->deletePage(firstpage);
    for(int ii = 0; ii < npages; ++ii)
      document->insertPage(clones[ii], dest + ii);
  }
  // Levels are changed after the move, on pages that are in the document: <outlinechanged> names its
  //  page by its current page number, which a page already deleted no longer has.
  for(int ii = src; ii < srcend; ++ii) {
    Page* page = document->pages[entries[ii].pagenum - firstpage + dest];
    int level = std::min(std::max(0, entries[ii].level + delta), int(Page::MAX_OUTLINE_LEVEL));
    if(page->outlineLevel == level)
      continue;
    if(history->undoable())
      history->addItem(new PageOutlineItem(page));
    page->setOutlineEntry(page->outlineTitle.c_str(), level);
  }
  endAction();

  if(movepages) {
    pageCountChanged(std::min(firstpage, dest), document->numPages());
    activeArea->gotoPage(dest);
    uiChanged(UIState::InsertPage);
  }
  doRefresh();
  return true;
}

// Page management (docs/agent/page-management.md)

std::vector<int> ScribbleDoc::movedPageOrder(int npages, std::vector<int> pages, int after)
{
  std::sort(pages.begin(), pages.end());
  pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
  if(pages.empty() || pages.front() < 0 || pages.back() >= npages || after < -1 || after >= npages
      || std::binary_search(pages.begin(), pages.end(), after))
    return {};
  std::vector<int> order;
  if(after < 0)
    order = pages;
  for(int ii = 0; ii < npages; ++ii) {
    if(!std::binary_search(pages.begin(), pages.end(), ii))
      order.push_back(ii);
    if(ii == after)
      order.insert(order.end(), pages.begin(), pages.end());
  }
  return order;
}

bool ScribbleDoc::movePages(std::vector<int> pages, int after, int* destOut)
{
  int npages = document->numPages();
  std::vector<int> order = movedPageOrder(npages, pages, after);
  if(order.empty())
    return false;
  // the first page whose position changes; if none does (the pages already follow `after`), nothing to do
  int firstchanged = 0;
  while(firstchanged < npages && order[firstchanged] == firstchanged)
    ++firstchanged;
  if(firstchanged == npages)
    return false;
  std::sort(pages.begin(), pages.end());
  pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
  // where the moved block starts - read off the order, so movedPageOrder() is the one statement of where
  //  pages go (the test checks it through this function)
  int dest = int(std::find(order.begin(), order.end(), pages.front()) - order.begin());
  if(destOut)
    *destOut = dest;

  clearSelection();
  std::vector<Page*> clones;
  for(int pagenum : pages)
    clones.push_back(clonePage(document->pages[pagenum]));
  startAction(firstchanged | UndoHistory::MULTIPAGE);
  // back to front, so the page numbers still to delete stay valid
  for(auto it = pages.rbegin(); it != pages.rend(); ++it)
    document->deletePage(*it);
  for(size_t ii = 0; ii < clones.size(); ++ii)
    document->insertPage(clones[ii], dest + int(ii));
  endAction();

  // the ghost page copies the last page's custom ruling, and the last page may be another one now
  updateGhostPage();
  pageCountChanged(firstchanged, npages);
  activeArea->gotoPage(dest);
  uiChanged(UIState::MovePage);
  return true;
}

bool ScribbleDoc::duplicatePages(std::vector<int> pages, int* destOut)
{
  int npages = document->numPages();
  std::sort(pages.begin(), pages.end());
  pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
  pages.erase(std::remove_if(pages.begin(), pages.end(), [npages](int pagenum){ return pagenum < 0 || pagenum >= npages; }),
      pages.end());
  if(pages.empty())
    return false;
  clearSelection();
  std::vector<Page*> copies;
  for(int pagenum : pages) {
    Page* copy = clonePage(document->pages[pagenum]);
    // the clone is not in the document yet, so clearing the anchor records nothing; two pages must never
    //  answer to one `#pg-` link (docs/agent/links.md)
    copy->setAnchorId("");
    copies.push_back(copy);
  }
  startAction(pages.front() | UndoHistory::MULTIPAGE);
  // back to front, so the page numbers still to insert at stay valid; the copy of page N lands at N + 1
  for(size_t ii = pages.size(); ii-- > 0;)
    document->insertPage(copies[ii], pages[ii] + 1);
  endAction();
  updateGhostPage();
  int dest = pages.front() + 1;
  if(destOut)
    *destOut = dest;
  pageCountChanged(pages.front(), npages);
  activeArea->gotoPage(dest);
  uiChanged(UIState::InsertPage);
  return true;
}

void ScribbleDoc::deletePageList(const std::vector<int>& pages)
{
  clearSelection();
  bool any = false;
  for(int pagenum : pages) {
    if(pagenum >= 0 && pagenum < document->numPages()) {
      document->pages[pagenum]->isSelected = true;
      any = true;
    }
  }
  // deletePages() is the one place that deletes a page selection, and it already keeps a document that
  //  loses every page valid (a fresh blank page, inside the same undo step)
  if(any)
    deletePages();
}

bool ScribbleDoc::savePagesCopy(const std::vector<int>& pages, const char* path)
{
  Document copy;
  for(int pagenum : pages) {
    if(pagenum >= 0 && pagenum < document->numPages())
      copy.insertPage(clonePage(document->pages[pagenum]));
  }
  if(copy.numPages() < 1)
    return false;
  copy.layers = document->layers;
  // this document's own settings (theme, layer table, ruling defaults, cover), opened at its start, as
  //  SAVE_COPY does - but not its library tags, whose ids mean nothing outside this library
  ScribbleConfig copyCfg(*cfg);
  copyCfg.set("pageNum", 0);
  copyCfg.set("xOffset", 0.0f);
  copyCfg.set("yOffset", 0.0f);
  copyCfg.set("docFormatVersion", Document::docFormatVersion);
  copyCfg.set("tags", "");
  updatePageTagSummary(&copy, &copyCfg);
  copyCfg.saveConfig(copy.resetConfigNode());

  std::string thumb;
  if(cfg->Bool("saveThumbnail")) {
    // the document list's frame (cover.h), filled by the first page as ScribbleArea::drawThumbnail does
    Page* first = copy.pages.front();
    Image image(240, int(std::round(240*Cover::PREVIEW_ASPECT)), Image::PNG);
    Painter painter(Painter::PAINT_SW, &image);
    painter.beginFrame();
    painter.setAntiAlias(true);
    Dim scale = std::max(image.width/first->width(), image.height/first->height());
    painter.scale(scale, scale);
    Element::FORCE_NORMAL_DRAW = true;
    first->draw(&painter, Rect::wh(image.width/scale, image.height/scale));
    Element::FORCE_NORMAL_DRAW = false;
    painter.endFrame();
    thumb = base64_encode(image.encode(Image::PNG));
  }
  Document::saveflags_t flags = Document::SAVE_FORCE | (cfg->Int("compressLevel", 2) << 24);
  AtomicFileStream* strm = new AtomicFileStream(path);
  bool ok = copy.save(strm, thumb.empty() ? NULL : thumb.c_str(), flags);
  if(!ok)
    delete strm;  // save() takes ownership only on success
  return ok;
}

void ScribbleDoc::openURL(const char* url)
{
  // address starting with a '.' (so '.' or '..') is assumed to point to a local file, relative to this
  //  document; one starting with '/' (or file://) is a local file too - what a link into another document
  //  is written as when this one has no folder to be relative to yet (docs/agent/links.md)
  bool relative = url[0] == '.';
  if(strncmp(url, "file://", 7) == 0 && url[7] == '/')
    url += 7;
  if(relative || url[0] == '/') {
    FSPath urlfile = relative ? FSPath(fileName()).parent().child(url) : FSPath(url);
    std::string href;
    if(!urlfile.exists()) {
      size_t pnd = urlfile.path.find_last_of('#');
      if(pnd != std::string::npos) {
        href = urlfile.path.substr(pnd);
        urlfile.path.resize(pnd);
      }
    }
    // assume link to local HTML file is a Write document
    // QProcess::startDetached(QApplication::applicationFilePath(), QStringList(filename));
    std::string ext = urlfile.extension();
    if(urlfile.exists() && (ext == cfg->String("docFileExt") || ext == "svgz" || ext == "svg" || ext == "html")) {
      // a link into this same document is just a jump
      if(fileName()[0] && canonicalPath(urlfile) == canonicalPath(FSPath(fileName()))) {
        if(!href.empty())
          activeArea->viewHref(href.c_str());
      }
      else if(app->openDocument(canonicalPath(urlfile)) && !href.empty())
        app->activeArea()->viewHref(href.c_str());
    }
    else
#if PLATFORM_OSX
      ScribbleApp::openURL(("file:///" + urlEncode(urlfile.path.c_str())).c_str());
#else
      ScribbleApp::openURL(("file:///" + urlfile.path).c_str());
#endif
  }
  else
    ScribbleApp::openURL(url);
}

bool ScribbleDoc::canUndo() const
{
  return history->canUndo() && (!scribbleSync || scribbleSync->canUndo());
}

bool ScribbleDoc::canRedo() const
{
  return history->canRedo();
}

// we could consider moving some (most) of these to Application
void ScribbleDoc::doCommand(int itemid)
{
  doCancelAction();
  switch(itemid) {
  case ID_UNDO:
    if(canUndo()) {
      doUndoRedo();
      if(scribbleSync)
        scribbleSync->sendHist();
    }
    break;
  case ID_REDO:
    if(canRedo()) {
      doUndoRedo(true);
      if(scribbleSync)
        scribbleSync->sendHist();
    }
    break;
  // clipboard related
  case ID_DELSEL:
    deleteSelection();
    break;
  case ID_INVSEL:
    if(scribbleMode->getMode() == MODE_PAGESEL)
      selectPages(PAGESEL_INV);
    else
      activeArea->invertSelection();
    break;
  case ID_SELALL:
    if(scribbleMode->getMode() == MODE_PAGESEL)
      selectPages(PAGESEL_ALL);
    else
      activeArea->selectAll();
    break;
  case ID_COPYSEL:
  case ID_CUTSEL:
  case ID_DUPSEL:
  {
    std::unique_ptr<Clipboard> cb(new Clipboard);
    Selection* sel = activeArea->currSelection;
    int flags = 0;
    if(!sel) {
      for(Page* p : document->pages) {
        if(p->isSelected) {
          SvgNode* p2 = p->svgDoc->clone();
          // make sure "write-page" class is set even for foreign docs - used to distinguish pages when pasting
          if(!p2->hasClass("write-page"))
            p2->addClass("write-page");
          cb->content->addChild(p2);  //addStroke(p->docElement());
        }
      }
    }
    else {
      flags = sel->selector && !sel->selector->drawHandles ? ScribbleArea::PasteNoHandles : 0;
      sel->toSorted(cb.get());
      if(itemid != ID_CUTSEL)
        cb->replaceIds();
    }
    if(!cb->count())  // normally prevented by button disabled in UI, but happened running test with Ctrl pressed
      break;
    if(itemid == ID_DUPSEL)
      activeArea->doPaste(cb.get(), NULL, flags | ScribbleArea::PasteMoveClipboard);
    else
      app->setClipboard(cb.release(), (sel && itemid == ID_COPYSEL) ? activeArea->getCurrPage() : NULL, flags);
    if(itemid == ID_CUTSEL)
      deleteSelection();
    break;
  }
  case ID_PASTE:
    if(app->clipboard)
      activeArea->doPaste(app->clipboard.get(), app->clipboardPage, app->clipboardFlags);
    break;
  case ID_PAGEAFTER:
    newPage(activeArea->currPageNum + 1);
    break;
  case ID_PAGEBEFORE:
    newPage(activeArea->currPageNum);
    break;
  case ID_DELPAGE:
    deletePage(activeArea->currPageNum);
    break;
  case ID_DUPPAGE:
    duplicatePages({activeArea->currPageNum});
    break;
  default:
    activeArea->doCommand(itemid);
    return;
  }
  uiChanged(UIState::Command);
  doRefresh();
}

// returned rect only needed for jumping view for undo
// we could consider instead scanning all pages for dirtiness, instead of only active pages of each area
Rect ScribbleDoc::dirtyPage(int pagenum)
{
  Rect dirty = document->pages[pagenum]->getDirty();
  if(dirty.isValid()) {
    for(size_t ii = 0; ii < nViews; ii++)
      views[ii]->dirtyPage(pagenum, dirty);
    document->pages[pagenum]->clearDirty();
  }
  return dirty;
}

void ScribbleDoc::pageSizeChanged()
{
  for(unsigned int ii = 0; ii < nViews; ii++)
    views[ii]->pageSizeChanged();
}

void ScribbleDoc::repaintAll()
{
  for(unsigned int ii = 0; ii < nViews; ii++)
    views[ii]->repaintAll();
}

void ScribbleDoc::doRefresh()
{
  if(autoSaveReq && getActiveMode() == MODE_NONE) {
    autoSaveReq = false;
    if(fileName()[0])
      saveDocument();
  }
  // won't actually repaint unless dirty
  // shouldn't we just check all (visible) pages? then we wouldn't need explicit repaintAll calls (?)
  for(ScribbleArea* view : views)
    dirtyPage(view->currPageNum);  // first build directRectDim from each potentially dirty page
  for(ScribbleArea* view : views)
    view->reqRepaint();  // then update dirtyRectScreen for each view and set PIXELS_DIRTY if needed

  if(uiDirty)
    app->refreshUI(this, uiDirty);
  uiDirty = 0;
}

void ScribbleDoc::uiChanged(int reason)
{
  ASSERT((1 << reason) > 0 && "Too many UIChangeFlags values!");
  uiDirty |= (1 << reason);
}

int ScribbleDoc::getScribbleMode(int modemod)
{
  return scribbleMode ? scribbleMode->getScribbleMode(modemod) : MODE_NONE;
}

int ScribbleDoc::getActiveMode() const
{
  return activeArea ? activeArea->currMode : int(MODE_NONE);
}

Color ScribbleDoc::getCurrPageColor() const
{
  return activeArea->getCurrPage()->props.color;
}

// dirty is relative to activeArea's current page!
void ScribbleDoc::updateCurrStroke(Rect dirty)
{
  if(!dirty.isValid()) {}
  else if(nViews > 1) {
    // we just want to dirty screen, but this is the easiest way since `dirty` is relative to activeArea's
    //  page and other views could have different page number
    for(size_t ii = 0; ii < nViews; ii++)
      views[ii]->dirtyPage(activeArea->currPageNum, dirty);
    //activeArea->currPage->growDirtyRect(dirty);
  }
  else
    activeArea->dirtyScreen(dirty);
}

void ScribbleDoc::scribbleDone()
{
  // cursor update will now be handled by refreshUI
  if(scribbleMode)
    scribbleMode->scribbleDone();
  // process any received items that we're held back until local user input release
  if(scribbleSync)
    scribbleSync->processRecvBuff();
}

// handles update to strokes outside of the undo system - currently the only place this happens is COM update
//  by ScribbleArea::groupStrokes
void ScribbleDoc::strokesUpdated(const std::vector<Element*>& strokes)
{
  if(scribbleSync)
    scribbleSync->sendStrokeUpdate(strokes);
}

void ScribbleDoc::startAction(int pagenum)
{
  if(scribbleSync)
    scribbleSync->syncClearUndone();
  history->startAction(pagenum);
}

void ScribbleDoc::endAction()
{
  history->endAction();
  if(scribbleSync)
    scribbleSync->sendHist();
  trimHistory();
}

// The in-memory undo cap (docs/agent/undo-persistence.md, "In-memory cap"): oldest steps go first once
//  there are more than undoMaxSteps or they hold more than undoMaxKB.  After sendHist(), so steps this
//  action just sent can count as sent.
void ScribbleDoc::trimHistory()
{
  int maxsteps = cfg->Int("undoMaxSteps", 1000);
  int maxkb = cfg->Int("undoMaxKB", 10240);
  size_t floor = scribbleSync ? scribbleSync->historyTrimFloor() : SIZE_MAX;
  size_t removed = history->trimFront(maxsteps > 0 ? size_t(maxsteps) : SIZE_MAX,
      maxkb > 0 ? size_t(maxkb) << 10 : SIZE_MAX, floor);
  if(!removed)
    return;
  if(scribbleSync)
    scribbleSync->historyTrimmed(removed);
  for(ScribbleArea* view : views) {
    if(view->recentStrokeSelPos >= 0)
      view->recentStrokeSelPos = std::max(0, view->recentStrokeSelPos - int(removed));
  }
}
