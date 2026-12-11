// Editor tabs (docs/agent/editor-tabs.md): the ScribbleApp side of the open-document list in tablist.h.
//
// Ownership is the one rule everything here keeps: scribbleDocs holds exactly the documents shown in a
//  pane, as it always has, and a document no pane shows is owned by its tab (EditorTab::doc) or deleted.
//  A ScribbleDoc without a pane has no activeArea, which much of ScribbleDoc dereferences, so nothing
//  that iterates scribbleDocs may ever reach one.

#include "scribbleapp.h"
#include "scribbledoc.h"
#include "scribblearea.h"
#include "scribblewidget.h"
#include "scribblesync.h"
#include "scribbleconfig.h"
#include "mainwindow.h"
#include "sidebar.h"
#include "tagdoclist.h"
#include "undopersist.h"
#include "ulib/fileutil.h"
#include <algorithm>

bool ScribbleApp::tabsEnabled() const
{
  // iOS outside library mode edits through UIDocument streams, which cannot be reopened from a path
  return !(PLATFORM_IOS && !libraryManaged());
}

int ScribbleApp::activeTabIndex() const
{
  return activeArea() ? tabs.findDoc(activeDoc()) : -1;
}

// the top tab bar (docs/agent/top-tab-bar.md)
int ScribbleApp::topBarMode() const
{
  return tabsEnabled() ? std::min(std::max(cfg->Int("topTabBar"), 0), 2) : 0;
}

bool ScribbleApp::libraryShown() const
{
  return tagDocList && tagDocList->isVisible();
}

Dim ScribbleApp::editorTopInset()
{
  return app && app->topBarInEditor() ? 0 : topInset;
}

void ScribbleApp::applyLibraryInsets()
{
  if(tagDocList)
    tagDocList->applyInsets();
}

bool ScribbleApp::statusBarShown()
{
  return cfg->Bool("showStatusBar");
}

static TabViewState viewOf(ScribbleArea* area)
{
  TabViewState view;
  DocPosition pos = area->getPos();
  view.pagenum = pos.pagenum;
  view.x = pos.pos.x;
  view.y = pos.pos.y;
  view.zoom = area->getZoom();
  return view;
}

// The pane gives up its document; where it was looking goes to the document's tab, so showing the tab
//  again - from memory or reloaded from disk - comes back to the same place.
ScribbleDoc* ScribbleApp::detachDoc(ScribbleArea* area)
{
  ScribbleDoc* doc = area->scribbleDoc;
  if(!doc)
    return NULL;
  int idx = tabs.findDoc(doc);
  if(idx >= 0 && doc->document)
    tabs[idx].view = viewOf(area);
  doc->removeArea(area);
  if(idx >= 0 && doc->nViews == 0)
    tabs[idx].lastShownMs = mSecSinceEpoch();
  return doc;
}

void ScribbleApp::attachDoc(ScribbleDoc* doc, ScribbleArea* area, const TabViewState* view)
{
  doc->addArea(area);
  if(area == mActiveArea || !doc->activeArea)
    doc->activeArea = area;
  if(view && view->isValid() && doc->document)
    area->restoreView(view->pagenum, Point(view->x, view->y), view->zoom);
}

// a document neither a pane nor a tab holds on to is gone; the caller has already offered to save it
void ScribbleApp::releaseDocIfOrphan(ScribbleDoc* doc)
{
  if(!doc || doc->nViews > 0 || tabs.findDoc(doc) >= 0)
    return;
  scribbleDocs.erase(std::remove(scribbleDocs.begin(), scribbleDocs.end(), doc), scribbleDocs.end());
  delete doc;
}

// scribbleDocs = the documents in the panes, in pane order (the document windows' last); anything that
//  drops out of it with no tab to keep it is deleted
void ScribbleApp::rebuildShownDocs()
{
  std::vector<ScribbleDoc*> shown;
  for(ScribbleArea* area : shownAreas()) {
    if(area->scribbleDoc && std::find(shown.begin(), shown.end(), area->scribbleDoc) == shown.end())
      shown.push_back(area->scribbleDoc);
  }
  std::vector<ScribbleDoc*> previous;
  previous.swap(scribbleDocs);
  scribbleDocs = shown;
  for(ScribbleDoc* doc : previous) {
    if(std::find(shown.begin(), shown.end(), doc) == shown.end())
      releaseDocIfOrphan(doc);
  }
}

void ScribbleApp::showUntitledInArea(ScribbleArea* area)
{
  ScribbleDoc* doc = new ScribbleDoc(this, cfg, scribbleMode);
  detachDoc(area);
  attachDoc(doc, area, NULL);
  doc->newDocument();
  rebuildShownDocs();
}

// no prompt: what a tab's document needs at the moments the tabs save (closing, exit)
bool ScribbleApp::saveTabDoc(ScribbleDoc* doc)
{
  if(!doc || !doc->document || !doc->isModified() || !doc->fileName()[0])
    return true;
  return doc->saveDocument();
}

bool ScribbleApp::showTabInArea(int idx, ScribbleArea* area)
{
  if(idx < 0 || idx >= tabs.size() || !area)
    return false;
  ScribbleDoc* prev = area->scribbleDoc;
  ScribbleDoc* next = tabs[idx].doc;
  if(prev && prev == next)
    return true;
  std::string path = tabs[idx].path;
  TabViewState view = tabs[idx].view;
  TabViewState prevView = (prev && prev->document) ? viewOf(area) : TabViewState();
  // A document another pane is showing (a split, or the tab dragged onto the canvas) opens where that
  //  pane is now: the tab's own view was captured when the document last left a pane, so it is stale
  //  while the document is being read elsewhere - it reopened the second pane at an old page.
  if(next && next->nViews > 0 && next->activeArea && next->document)
    view = viewOf(next->activeArea);
  bool fresh = !next;
  if(fresh)
    next = new ScribbleDoc(this, cfg, scribbleMode);
  detachDoc(area);
  // attached before loading: openDocument() positions the views it has, and refreshes the UI of the
  //  active pane's document, which must not be NULL meanwhile
  attachDoc(next, area, NULL);
  if(fresh) {
    Document::loadresult_t res =
        FSPath(path).exists() ? next->openDocument(path.c_str()) : Document::LOAD_FATAL;
    if(res == Document::LOAD_FATAL) {
      next->removeArea(area);
      delete next;
      if(prev)
        attachDoc(prev, area, &prevView);
      // a tab whose file is gone or unreadable is closed rather than left to fail again
      int stale = tabs.find(path);
      if(stale >= 0)
        tabs.remove(stale);
      messageBox(Warning, _("Error opening document"), fstring(_("\"%s\" could not be opened."), path.c_str()));
      refreshUI(activeDoc(), UIState::SetDoc);
      return false;
    }
    // the tab list is unchanged - nothing ran an event loop since idx was read - but look it up by path
    //  anyway, as everything after a load does
    int loaded = tabs.find(path);
    if(loaded >= 0)
      tabs[loaded].doc = next;
  }
  if(view.isValid())
    area->restoreView(view.pagenum, Point(view.x, view.y), view.zoom);
  rebuildShownDocs();  // deletes the document left behind if it was untitled
  if(area == activeArea())
    setWinTitle(next->fileName());
  updateSplitLabels();
  // A document kept in memory may have been changed on disk meanwhile; one just loaded cannot have been.
  //  checkExtModified() reloads it (it is unmodified - it was saved when it was left) and says so.
  if(!fresh)
    checkExtModified(next);
  refreshUI(activeDoc(), UIState::SetDoc);
  return true;
}

bool ScribbleApp::switchToTab(int idx, ScribbleArea* area)
{
  if(!area)
    area = activeArea();
  if(idx < 0 || idx >= tabs.size() || !area)
    return false;
  if(area->scribbleDoc && area->scribbleDoc == tabs[idx].doc) {
    setActiveArea(area);
    return true;
  }
  std::string path = tabs[idx].path;
  setActiveArea(area);
  // switching away is one of the moments a tab is saved (savePrompt still asks, an untitled document
  //  still offers Save/Discard/Cancel, exactly as when opening another document always did)
  if(!maybeSave())
    return false;
  idx = tabs.find(path);  // a save prompt runs an event loop
  if(idx < 0 || !showTabInArea(idx, area))
    return false;
  onLoadFile(activeDoc()->fileName());
  return true;
}

bool ScribbleApp::cycleTab(int step)
{
  int tabCount = tabs.size();
  if(!tabsEnabled() || libraryShown() || !activeArea() || tabCount < 1)
    return false;
  int current = activeTabIndex();
  // an untitled document is not a tab: forward goes to the first tab, back to the last
  int next = current < 0 ? (step > 0 ? 0 : tabCount - 1) : ((current + step) % tabCount + tabCount) % tabCount;
  return next != current && switchToTab(next);
}

bool ScribbleApp::closeTab(int idx)
{
  if(idx < 0 || idx >= tabs.size())
    return false;
  ScribbleDoc* doc = tabs[idx].doc;
  std::string path = tabs[idx].path;
  // closing is one of the moments a tab is saved
  if(doc && doc->isModified()) {
    if(doc->nViews > 0) {
      setActiveArea(doc->activeArea);
      if(!maybeSave())
        return false;
    }
    else if(!saveTabDoc(doc)) {
      messageBox(Warning, _("Save error"), _("An error occurred saving the document.  Please try saving"
          " to a different location.  Contact support@styluslabs.com if this error persists."));
      return false;
    }
  }
  idx = tabs.find(path);
  if(idx < 0)
    return false;
  int neighbour = tabs.neighbourAfterClose(idx);
  // neighbourAfterClose() indexes the list after the removal; read its path before removing
  std::string neighbourPath = neighbour >= 0 ? tabs[neighbour >= idx ? neighbour + 1 : neighbour].path : "";
  tabs.remove(idx);
  if(doc) {
    // A shown document is deleted by showTabInArea()'s rebuildShownDocs() as its last pane lets go of it,
    //  so `doc` must not be touched after the loop unless no pane held it (a background tab).
    bool wasShown = doc->nViews > 0;
    // a document window shows one tab: closing the tab closes its windows (the host notices the slot
    //  gone).  Saved above, so nothing is lost; the document is released below once no pane holds it
    for(int slot = 0; slot < MAX_WINDOW_AREAS; ++slot) {
      if(windowOpen[slot] && windowAreas[slot]->scribbleDoc == doc)
        closeWindowArea(slot);
    }
    // every pane that shows it moves on; the second pane first, so the first pane's document is the
    //  last thing touched
    for(int ii = int(scribbleAreas.size()) - 1; ii >= 0; --ii) {
      ScribbleArea* area = scribbleAreas[ii];
      if(area->scribbleDoc != doc)
        continue;
      int next = neighbourPath.empty() ? -1 : tabs.find(neighbourPath);
      if(next < 0 || !showTabInArea(next, area))
        showUntitledInArea(area);
    }
    if(!wasShown)
      releaseDocIfOrphan(doc);  // a background tab: no pane held it
  }
  rebuildShownDocs();
  updateSplitLabels();
  onLoadFile(activeDoc()->fileName());
  refreshUI(activeDoc(), UIState::SetDoc);
  // the last tab: back to the library, as when the app starts with no document - unless it was closed
  //  from the library's own top bar, which is already showing it (a second, nested library otherwise)
  if(tabs.empty() && !activeDoc()->fileName()[0] && !activeDoc()->isModified() && !libraryShown())
    openOrCreateDoc(!PLATFORM_IOS || libraryManaged());
  return true;
}

// The tab menu's Rename: the library's prompt (TagDocList::askRenamePath), but an open document is not
//  moved - it is saved under the new name and the old file removed.  Document::save() retargets the
//  document's stream to the new file, so it keeps its undo history and pages; moving the file under it
//  would leave its stream on the old name (and Windows cannot move an open file at all).  The library's
//  own Rename closes the document instead (closeDocs), which here would close the tab being renamed.
bool ScribbleApp::renameTab(int idx)
{
  if(idx < 0 || idx >= tabs.size())
    return false;
  std::string path = tabs[idx].path;
  FSPath newPath = TagDocList::askRenamePath(FSPath(path));
  if(newPath.isEmpty())
    return false;
  return renameTabTo(tabs.find(path), newPath);  // the dialog ran an event loop
}

// The rename without the prompt, for a host that asks for the name its own way (the Qt UI's text dialog)
bool ScribbleApp::renameTabToName(int idx, const std::string& name)
{
  if(idx < 0 || idx >= tabs.size())
    return false;
  FSPath path(tabs[idx].path);
  std::string trimmed = StringRef(name).trimmed().toString();
  if(trimmed.empty() || trimmed == path.baseName())
    return false;
  FSPath newPath = path.parent().child(trimmed + "." + path.extension());
  if(newPath.exists()) {
    messageBox(Error, _("Rename Document"), fstring(_("\"%s\" already exists."), newPath.fileName().c_str()));
    return false;
  }
  return renameTabTo(idx, newPath);
}

bool ScribbleApp::renameTabTo(int idx, const FSPath& newPath)
{
  if(idx < 0 || idx >= tabs.size())
    return false;
  std::string path = tabs[idx].path;
  ScribbleDoc* doc = tabs[idx].doc;
  if(doc && doc->document) {
    doc->checkAndClearErrors(true);
    if(!doc->saveDocument(newPath.c_str(), Document::SAVE_FORCE)) {
      removeFile(newPath.path);
      messageBox(Error, _("Rename Document"), fstring(_("Unable to rename \"%s\"."), FSPath(path).baseName().c_str()));
      return false;
    }
    removeFile(path);
    UndoPersist::documentDeleted(path);  // saveDocument() wrote the history under the new name
  }
  else {
    // an unloaded tab is just a file
    if(!moveFile(FSPath(path), newPath)) {
      messageBox(Error, _("Rename Document"), fstring(_("Unable to rename \"%s\"."), FSPath(path).baseName().c_str()));
      return false;
    }
    UndoPersist::documentMoved(path, newPath.path);
  }
  tabs[idx].path = newPath.path;
  if(doc && doc == activeDoc())
    onLoadFile(newPath.path);
  updateSplitLabels();
  refreshUI(activeDoc(), UIState::SetDoc);
  return true;
}

void ScribbleApp::moveTab(int from, int to)
{
  tabs.move(from, to);
  refreshUI(activeDoc(), UIState::SetDoc);
  // the order is a user choice worth keeping if the app is killed rather than quit (openTabs)
  saveConfig();
  writeConfigFile();
}

ScribbleArea* ScribbleApp::areaAt(Point pos) const
{
  if(!win || pos.isNaN())
    return NULL;
  // By the panes' bounds rather than a hit test: this runs on every motion event of a drag, and RowDrag
  //  has already decided the point is off the sidebar.  The pane's container rather than its widget, so
  //  the split placeholder covering a fresh second pane still counts as that pane.
  for(ScribbleArea* area : scribbleAreas) {
    Widget* container = area->widget ? area->widget->parent() : NULL;
    if(area->scribbleDoc && container && container->isVisible() && container->node->bounds().contains(pos))
      return area;
  }
  return NULL;
}

static int splitStateForEdge(DropEdge edge)
{
  // the new pane is scribbleAreas[1]; H12/V12 put it below/right, H21/V21 above/left (toggleSplitView)
  switch(edge) {
  case DropEdge::LEFT: return MainWindow::SPLIT_V21;
  case DropEdge::RIGHT: return MainWindow::SPLIT_V12;
  case DropEdge::TOP: return MainWindow::SPLIT_H21;
  default: return MainWindow::SPLIT_H12;
  }
}

void ScribbleApp::previewTabDrop(Point pos)
{
  ScribbleArea* target = areaAt(pos);
  if(!target) {
    win->showTabDropPreview(NULL, -1);
    return;
  }
  if(win->splitState > 0) {
    win->showTabDropPreview(target, -1);  // the whole pane: the tab replaces what it shows
    return;
  }
  Rect bounds = target->widget->node->bounds();
  DropEdge edge = nearestDropEdge(bounds.left, bounds.top, bounds.width(), bounds.height(), pos.x, pos.y);
  win->showTabDropPreview(target, int(edge));
}

bool ScribbleApp::dropTabOnCanvas(int idx, Point pos)
{
  win->showTabDropPreview(NULL, -1);
  ScribbleArea* target = areaAt(pos);
  if(!target || idx < 0 || idx >= tabs.size())
    return false;
  if(win->splitState > 0)
    return dropTabOnArea(idx, target, -1);
  Rect bounds = target->widget->node->bounds();
  DropEdge edge = nearestDropEdge(bounds.left, bounds.top, bounds.width(), bounds.height(), pos.x, pos.y);
  return dropTabOnArea(idx, target, int(edge));
}

// The drop itself, once the pane and edge are known - ugui finds them from its widgets' bounds
//  (dropTabOnCanvas), the Qt host from its pane items (qthost.cpp dropTab).  Split: the tab replaces what
//  `target` shows (edge ignored).  Unsplit: the second pane opens at `edge` (a DropEdge) showing the tab.
bool ScribbleApp::dropTabOnArea(int idx, ScribbleArea* target, int edgeIndex)
{
  if(!target || idx < 0 || idx >= tabs.size())
    return false;
  if(win->splitState > 0)
    return switchToTab(idx, target);
  if(edgeIndex < 0)
    return false;
  DropEdge edge = DropEdge(edgeIndex);
  std::string path = tabs[idx].path;
  // where the new pane should open: a document already shown (the active tab dragged out) where it is
  //  being read, any other at its tab's own view (where it was last read)
  ScribbleDoc* shownDoc = tabs[idx].doc && tabs[idx].doc->nViews > 0 ? tabs[idx].doc : NULL;
  TabViewState paneView = shownDoc && shownDoc->activeArea && shownDoc->document ?
      viewOf(shownDoc->activeArea) : tabs[idx].view;
  // opens the second pane on the active document and makes it the active pane; the tab then replaces it
  //  there, so nothing is left to save - the active document stays in the first pane
  win->toggleSplitView(splitStateForEdge(edge));
  if(win->splitPlaceholder)
    win->splitPlaceholder->setVisible(false);
  if(win->splitState <= 0 || scribbleAreas.size() < 2)
    return false;
  int now = tabs.find(path);
  ScribbleArea* pane = scribbleAreas[1];
  if(now < 0 || !showTabInArea(now, pane))
    return false;
  // showTabInArea() / addArea() put the pane there already, but the pane had no size yet (hidden until
  //  now), and its first layout landed it on page 1 - so the view is applied again once it is laid out
  if(paneView.isValid() && pane->widget) {
    gui->setTimer(1, pane->widget, [this, pane, paneView](){
      if(pane->scribbleDoc && pane->scribbleDoc->document) {
        pane->restoreView(paneView.pagenum, Point(paneView.x, paneView.y), paneView.zoom);
        // the pane's page label: its page number may not have changed since the UI last read it, as
        //  addArea() had already set it, so nothing else refreshes it
        refreshUI(pane->scribbleDoc, UIState::SetDoc);
      }
      return 0;
    });
  }
  onLoadFile(activeDoc()->fileName());
  return true;
}

// Closes one half of a split.  The second pane is MainWindow's toggle (closeSplit, as the ugui app always
//  did); closing the first moves the second pane's document and view into it first, so what stays is what
//  the second pane showed.  An untitled document in the second pane is no tab and cannot move: then the
//  second pane closes instead, as the toggle would.
bool ScribbleApp::closePane(int pane)
{
  if(!win || win->splitState <= 0 || scribbleAreas.size() < 2)
    return false;
  ScribbleArea* first = scribbleAreas[0];
  ScribbleArea* second = scribbleAreas[1];
  if(pane == 0 && second->scribbleDoc && second->scribbleDoc->document) {
    TabViewState view = viewOf(second);
    int idx = second->scribbleDoc != first->scribbleDoc ? tabs.findDoc(second->scribbleDoc) : -2;
    if(idx >= 0 || idx == -2) {
      // switchToTab() is a save point for the first pane's document, as switching tabs there would be
      if(idx >= 0 && !switchToTab(idx, first))
        return false;
      win->toggleSplitView(-std::abs(win->splitState));
      if(win->splitState > 0)
        return false;  // a save prompt was cancelled
      if(view.isValid() && first->scribbleDoc && first->scribbleDoc->document) {
        first->restoreView(view.pagenum, Point(view.x, view.y), view.zoom);
        refreshUI(first->scribbleDoc, UIState::SetDoc);
      }
      return true;
    }
  }
  win->toggleSplitView(-std::abs(win->splitState));
  return win->splitState <= 0;
}

void ScribbleApp::updateSplitLabels()
{
  bool separate = scribbleAreas.size() > 1 && scribbleAreas[1]->scribbleDoc
      && scribbleAreas[0]->scribbleDoc != scribbleAreas[1]->scribbleDoc;
  for(ScribbleArea* area : scribbleAreas) {
    if(!area->widget)
      continue;
    if(separate)
      area->widget->fileNameLabel->setText(docShortName(area->scribbleDoc->fileName()).c_str());
    area->widget->fileNameLabel->setVisible(separate);
  }
}

void ScribbleApp::syncTabs()
{
  if(!tabsEnabled())
    return;
  // a loaded tab follows its document: Save As renames it, a document reset to untitled closes it
  for(int ii = tabs.size() - 1; ii >= 0; --ii) {
    ScribbleDoc* doc = tabs[ii].doc;
    if(!doc)
      continue;
    std::string name = doc->document ? doc->fileName() : "";
    if(name.empty()) {
      tabs.remove(ii);
      releaseDocIfOrphan(doc);
    }
    else
      tabs[ii].path = name;
  }
  // a pane showing a file no tab has yet: just opened, created, or saved under a name for the first time
  for(ScribbleArea* area : scribbleAreas) {
    ScribbleDoc* doc = area->scribbleDoc;
    if(!doc || !doc->document || !doc->fileName()[0] || tabs.findDoc(doc) >= 0)
      continue;
    std::string name = doc->fileName();
    // the help document is a scratch copy in the temp folder, not something to come back to
    if(!tempPath.empty() && StringRef(name).startsWith(tempPath.c_str()))
      continue;
    int existing = tabs.find(name);
    if(existing >= 0) {
      // a tab restored at startup, opened another way (the command line opens straight into the pane)
      if(!tabs[existing].doc)
        tabs[existing].doc = doc;
      continue;
    }
    EditorTab tab;
    tab.path = name;
    tab.doc = doc;
    tabs.insert(tab, area == activeArea() ? tabInsertAnchor : -1);
  }
  tabInsertAnchor = -1;
  // A document window shows a tab; its document reset to untitled (Discard Changes, the library deleting or
  //  renaming the file) closed that tab above, so the window goes too.  Later, from the event loop: this
  //  runs inside onLoadFile(), whose callers still hold the document
  bool orphanWindow = false;
  for(int slot = 0; slot < MAX_WINDOW_AREAS; ++slot)
    orphanWindow = orphanWindow || (windowOpen[slot] && tabs.findDoc(windowAreas[slot]->scribbleDoc) < 0);
  if(orphanWindow) {
    postDeferred([this](){
      for(int slot = 0; slot < MAX_WINDOW_AREAS; ++slot) {
        if(windowOpen[slot] && tabs.findDoc(windowAreas[slot]->scribbleDoc) < 0)
          closeWindowArea(slot);
      }
    });
  }
}

// --- Document windows (Qt host, docs/agent/qt-spike.md "Multiple windows")

std::vector<ScribbleArea*> ScribbleApp::shownAreas() const
{
  std::vector<ScribbleArea*> areas;
  for(ScribbleArea* area : scribbleAreas) {
    if(area->scribbleDoc)
      areas.push_back(area);
  }
  for(int slot = 0; slot < MAX_WINDOW_AREAS; ++slot) {
    if(windowOpen[slot] && windowAreas[slot]->scribbleDoc)
      areas.push_back(windowAreas[slot]);
  }
  return areas;
}

int ScribbleApp::windowSlotOf(const ScribbleArea* area) const
{
  for(int slot = 0; slot < MAX_WINDOW_AREAS; ++slot) {
    if(area && windowOpen[slot] && windowAreas[slot] == area)
      return slot;
  }
  return -1;
}

int ScribbleApp::openWindowArea(int idx)
{
  if(!tabsEnabled() || !win || idx < 0 || idx >= tabs.size())
    return -1;
  int slot = 0;
  while(slot < MAX_WINDOW_AREAS && windowOpen[slot])
    ++slot;
  if(slot >= MAX_WINDOW_AREAS)
    return -1;
  if(!windowAreas[slot]) {
    windowAreas[slot] = new ScribbleArea();
    win->createWindowAreaWidget(windowAreas[slot]);
    windowAreas[slot]->widget->focusIndicator->node->addClass("inactive");
  }
  ScribbleArea* area = windowAreas[slot];
  windowOpen[slot] = true;
  area->widget->setVisible(true);  // hidden while closed, so the canvas layer frees its memory
  // as a tab shown in a pane: a document already loaded (shown elsewhere, or a background tab) is shared,
  //  opening where another pane is looking at it; an unloaded tab is read from disk
  if(!showTabInArea(idx, area) || !area->scribbleDoc) {
    windowOpen[slot] = false;
    area->widget->setVisible(false);
    rebuildShownDocs();
    return -1;
  }
  setActiveArea(area);
  return slot;
}

void ScribbleApp::closeWindowArea(int slot)
{
  if(slot < 0 || slot >= MAX_WINDOW_AREAS || !windowOpen[slot])
    return;
  ScribbleArea* area = windowAreas[slot];
  ScribbleDoc* doc = area->scribbleDoc;
  // nothing may act on the area once it is gone: the main window's pane takes over as the active one
  if(mActiveArea == area) {
    ScribbleArea* next = scribbleAreas[0];
    for(ScribbleArea* other : shownAreas()) {
      if(other != area && other->scribbleDoc == doc) {
        next = other;  // the same document elsewhere: it stays the active document
        break;
      }
    }
    setActiveArea(next);
  }
  if(doc) {
    doc->doCancelAction();
    // a save point, as leaving a tab: unless another pane still shows the document, whose own save
    //  points cover it (one ScribbleDoc, saved once)
    if(doc->nViews <= 1 && !saveTabDoc(doc))
      messageBox(Warning, _("Save error"), _("An error occurred saving the document.  Please try saving"
          " to a different location.  Contact support@styluslabs.com if this error persists."));
    detachDoc(area);
  }
  windowOpen[slot] = false;
  area->widget->setVisible(false);
  // the document stays open as its tab (a failed save keeps it modified, so it is not unloaded); an
  //  untitled one, which no tab holds, is released here
  rebuildShownDocs();
  refreshUI(activeDoc(), UIState::SetDoc);
}

void ScribbleApp::restoreTabs()
{
  if(!tabsEnabled())
    return;
  for(const std::string& path : TabList::parse(cfg->String("openTabs", ""))) {
    if(tabs.find(path) < 0 && FSPath(path).exists()) {
      EditorTab tab;
      tab.path = path;
      tabs.tabs.push_back(tab);
    }
  }
}

// Background tabs are kept in memory for switching back quickly, and dropped once they have been out of
//  every pane for tabUnloadSecs; an unloaded tab is just its path and view, and is reloaded from disk.
void ScribbleApp::unloadIdleTabs()
{
  int64_t timeoutMs = int64_t(cfg->Int("tabUnloadSecs"))*1000;
  auto keep = [](const EditorTab& tab){
    // shown, unsaved (a save on leaving failed), or in a whiteboard session, whose peers keep editing it
    return tab.doc->nViews > 0 || tab.doc->isModified() || tab.doc->scribbleSync;
  };
  std::vector<int> idle = tabs.idleTabs(mSecSinceEpoch(), timeoutMs, keep);
  for(int idx : idle) {
    ScribbleDoc* doc = tabs[idx].doc;
    tabs[idx].doc = NULL;
    delete doc;
  }
  if(!idle.empty())
    refreshUI(activeDoc(), UIState::SetDoc);
}

// Library edits of an open document (docs/agent/editor-tabs.md)

ScribbleDoc* ScribbleApp::loadedDocFor(const std::string& path) const
{
  std::string wanted = FSPath(path).path;
  for(ScribbleDoc* doc : scribbleDocs) {
    if(doc->document && doc->fileName()[0] && FSPath(doc->fileName()).path == wanted)
      return doc;
  }
  for(const EditorTab& tab : tabs.tabs) {
    if(tab.doc && tab.doc->document && FSPath(tab.path).path == wanted)
      return tab.doc;
  }
  return NULL;
}

bool ScribbleApp::editLoadedDoc(const std::string& path,
    const std::function<void(Document&, ScribbleConfig&)>& edit, bool* saved)
{
  ScribbleDoc* doc = loadedDocFor(path);
  if(!doc)
    return false;
  edit(*doc->document, *doc->cfg);
  // a background tab has no pane to draw a thumbnail: saveDocument() keeps the file's own then
  *saved = doc->saveDocument((IOStream*)NULL, Document::SAVE_FORCE);
  return true;
}

bool ScribbleApp::unloadBackgroundDoc(const std::string& path)
{
  std::string wanted = FSPath(path).path;
  for(EditorTab& tab : tabs.tabs) {
    ScribbleDoc* doc = tab.doc;
    if(!doc || FSPath(tab.path).path != wanted)
      continue;
    if(doc->nViews > 0 || doc->isModified() || doc->scribbleSync)
      return false;
    tab.doc = NULL;
    delete doc;
    return true;
  }
  return true;
}
