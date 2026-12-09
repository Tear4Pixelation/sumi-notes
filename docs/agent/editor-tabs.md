# Editor tabs

Every open document with a file is a **tab**; a pane (one, or two in a split) shows one tab's document.
The tabs are listed in the sidebar's **Tabs** view and reached from a toolbar button - or, with the top tab bar
over the editor (the default), in that bar, which replaces both ([top-tab-bar.md](top-tab-bar.md)). Code:
`syncscribble/tablist.h/.cpp` (the list itself, no app dependencies), `editortabs.cpp` (`ScribbleApp`
methods: loading, showing, saving, closing, dropping on the canvas), `sidebartabs.cpp` (the rows),
plus hooks in `scribbleapp.cpp` (`doOpenDocument`, `closeSplit`, `onLoadFile`, quit/suspend, library moves).

## Ownership - the one rule

`scribbleDocs` keeps its old meaning: **the documents shown in a pane**, nothing else. A document no pane
shows is owned by its tab (`EditorTab::doc`) or deleted (`releaseDocIfOrphan`, `rebuildShownDocs`). This
is load bearing: a `ScribbleDoc` without a pane has `activeArea == NULL`, and `doCancelAction`,
`updateDocConfig`, the thumbnail in `saveDocument`, `getActiveMode` and more dereference it. Keeping
background documents out of `scribbleDocs` means none of the existing loops (`setMode`, autosave,
`checkExtModified()`, `appSuspending`, ...) can meet one. Those four `ScribbleDoc` spots were still made
NULL-safe, for the two cases that do touch a background document: a whiteboard peer editing it, and
saving it on exit (it is then saved without a thumbnail; its position is already in its cfg).

An **untitled** document is not a tab. Opening a file while one is shown opens over it, as before (the
usual Save/Discard prompt); Save As makes it a tab (`syncTabs()`, called from `onLoadFile`). The help
document (a temp copy) is never a tab.

## Opening, switching, closing

- `doOpenDocument(IOStream*)`: a path already in a tab switches to it (no reload, which would drop its
  undo history); any other file gets a **new `ScribbleDoc`** when the document being left is a tab (or is
  also shown in the other pane), so the old one stays open. New tabs go right after the active one
  (`tabInsertAnchor`). LOAD_FATAL puts the old document back where it was.
- `switchToTab()` = `maybeSave()` on the document being left (switching away is a save point; savePrompt
  and the untitled prompt behave as they always did) + `showTabInArea()`.
- Ctrl+Tab / Ctrl+Shift+Tab (`cycleTab()`, checked at the top of `ScribbleApp::keyPressEvent`, before the
  action shortcuts) switch the active pane to the next / previous tab, wrapping; from an untitled document
  forward goes to the first tab, back to the last. Control on the Mac too, as browsers do. Not while the
  library is shown. Verified in the agent display.
- `showTabInArea()` attaches *before* loading: `ScribbleDoc::openDocument` positions its views and repaints
  the bookmarks of the active pane's document, which must not be NULL meanwhile. A tab kept in memory gets
  `checkExtModified(doc)` after it is shown - verified: touching a loaded background tab's file and
  switching to it shows "Document reloaded".
- `closeTab()` saves first, then every pane showing it moves to the neighbour (`neighbourAfterClose`: the
  next tab, the previous one for the last). **Trap**: a shown document is deleted by `showTabInArea`'s
  `rebuildShownDocs()` as its last pane lets go, so `closeTab` must not touch it after the loop unless no
  pane held it (`wasShown`) - the first version was a use-after-free. Closing the last tab shows a blank
  untitled document and opens the library.
- **Dangling else** in `sdlEventHandler`'s `scribbleSDLEvent` chain (fixed): `else if(SAFE_AREA_CHANGED)
  if(win) ...` had no braces, so every later `else if` bound to `if(win)` and the update check's answer,
  the simulated pen button, IAP_COMPLETE and Android's APP_SUSPEND save were never handled.
- `closeSplit()` no longer resets the second pane's document: it stays open as a background tab.
- Saving: switching away, closing, going to the library (`openDocument()` already did `maybeSave()`), and
  quit (`maybeQuit` -> `saveForQuit()` also saves background tabs, which only a whiteboard peer can have
  changed). Nothing else.
- **Discard Changes (Ctrl+W, `revert()`) resets the document in place** (`doc->newDocument()`), which closes
  its tab through `syncTabs()`, then opens the library. It used to call `doNewDocument()`, which with tabs on
  opens a new untitled document *beside* the still-modified one: the tab kept the "discarded" edits and
  the next switch or quit saved them into the file. No theme question on that path any more.
- **Library rename / move / delete close modified documents too** (`closeDocs(path, discardChanges)`). A
  modified one used to be skipped, so its tab wrote the old path again (a deleted file came back, a renamed
  one reappeared under its old name). Now its edits are saved first (rename, move, the document list's
  undoable trash), or dropped for a permanent delete the user confirmed (`discardChanges`); a failed save
  returns false and the caller leaves the file alone. ScribbleTest `closeDocsTest` pins it (fails against
  the old skip).

## Memory

A background tab stays loaded; `unloadIdleTabs()` (timer started in `loadConfig()`, every quarter of the
timeout, 1-60 s) deletes documents out of every pane for longer than **`tabUnloadSecs`** (default 600,
0 = never). Kept regardless: shown, modified (a save failed), or in a sync session (`scribbleSync`). An
unloaded tab is its path plus `TabViewState` (page, corner position, zoom, captured in `detachDoc()`),
restored by `ScribbleArea::restoreView()` after the reload. Verified with `tabUnloadSecs=8`: a tab left
15 s showed no reload notice when its file was touched (it had been unloaded) and came back
pixel-identical at its 125 % zoom and scroll.

## Persistence

`saveConfig()` writes `openTabs` (paths joined by `:::`, like `recentDocs`) and `activeTab`;
`restoreTabs()` (after `initLibrary()`, not for `--out`) recreates them unloaded. `reopenLastDoc` still
decides whether a document is shown at start - if so, the active tab. **`--library DIR` disables config
saving** (by design, `scribbleapp.cpp`), so persistence can only be tried with a `write.xml` beside the
debug binary that sets `libraryPath`. View state is not persisted; the file's own saved position covers it.

## Sidebar: Tabs view and the temporary showing

`Sidebar::TABS` (rows in `sidebartabs.cpp`, same row shape as the outline). Tap = switch (deferred by
`ScribbleApp::postDeferred`, an event tied to no widget: a temporary showing hides the sidebar, and a timer
callback would starve a save prompt or the library of timers - top-tab-bar.md, State);
`x` = close; grip + row are both draggable (`RowDrag::addRow(..., rowToo)`): the grip for vertical
reorders on touch, the row for sideways drags onto the canvas. `+` opens the library.

The toolbar **Tabs** button (`actionShow_Tabs`, reicon `files` as `ic_menu_tabs`, next to the Sidebar
button) calls `Sidebar::showTemporary(TABS)`: stores view/pinned/open, shows Tabs - floating if the
sidebar was closed - and writes nothing to the config. Any close (outside press, a tab picked, the button
again) runs `endTemporary()`, which puts all three back (the reparent deferred, as in `schedulePlacement`).
Picking a view while temporary only changes what is shown; pressing the pin is a real choice and becomes
the stored pin. **Trap**: the press-outside dismiss filter used to see the press on the toolbar button
itself, so the floating sidebar closed on press and the click reopened it - the button could never close
it (the plain Sidebar button had the same bug when floating). Both buttons carry class `sb-toggle`, which
the filter skips.

## Dragging a tab onto the canvas

`RowDrag` gained `onDragOutside`/`onDropOutside` (additive; unset = old behaviour). "Outside" means off
the list's owner widget entirely, decided from the one `widgetAt()` hit test the drag already does - each
costs ~4 ms in the ASan build and motion arrives every 8 ms, and a second hit test plus a relayout per
event put the debug build seconds behind a slow drag. The preview (`MainWindow::showTabDropPreview`,
`.tab-drop-preview` in ugui's theme, `--checked` at 0.3) is only touched when its pane or edge changes.
`ScribbleApp::areaAt()` uses pane container bounds. Unsplit, the drop opens the second pane on the
**nearest edge relative to the pane's size** (`nearestDropEdge`: left = `SPLIT_V21`, right = `V12`,
top = `H21`, bottom = `H12`) and shows the tab there; split, it replaces the document of the pane under the
point. All four edges and the onto-a-pane case were driven in agent-display.

The drop itself is `dropTabOnArea(idx, area, edge)` (edge a `DropEdge`, -1 onto a pane of a split):
`dropTabOnCanvas` finds the pane and edge from widget bounds and calls it, and the Qt host calls it from its
own pane items (qt-spike.md, "Split view"). The host also closes the *first* pane (`closePane(0)`: the second
pane's tab and view move into it, then `closeSplit`); ugui only ever closes the second.

**From the top bar** (mode 2, the default, where the sidebar's Tabs view is gone): `TopBar` (editor bar
only) has its own `RowDrag` over the tab buttons, owner = the bar, so "outside" means off the bar. Along the
bar = reorder (`onMoveTab` -> `moveTab`; `.dragging` / `.drop-target` styling in `TopBar::stylesheet`); off it
= the same `previewTabDrop` / `dropTabOnCanvas` as the sidebar, the drop sent through `postDeferred` because
a split onto an existing pane can run a save prompt (top-tab-bar.md, State). The tabs are in no ScrollWidget,
so any direction picks one up. `rebuild()` calls `tabDrag->clear()` before deleting the cells.

**The active tab works too.** Unsplit, `toggleSplitView` opens the second pane on the active document
(`openSplit` -> `addArea`) and `showTabInArea` returns at once (`prev == next`), so both panes show it -
nothing special was needed beyond the top bar making the drag possible.

**Where the second view opens.** `addArea()` puts a new pane at the document's active pane's position, but
`showTabInArea` then restored `tabs[idx].view`, captured when the document last *left* a pane - stale
while another pane is showing it, so dropping a shown document onto the other pane of a split (or picking it
there through the library) opened at an old page. Now a document another pane shows takes that pane's
current view (page, position, zoom: `viewOf(next->activeArea)`); a background tab still gets its own saved
view, which is where it was last read.

**Trap: a pane opened by the drop has no size yet.** Unsplit, the second pane is hidden until
`toggleSplitView`, so `addArea`/`restoreView` position it before its first layout, and that layout landed it
on page 1 (seen: the active tab dragged out from page 3 opened the new pane at page 1). `dropTabOnCanvas`
therefore re-applies the view from a 1 ms timer on the pane's widget, after the layout, and then
`refreshUI`s the document: the page number had not changed since `addArea` set it, so `setPageNum` sent no
`PageNumChange` and the pane's page label kept saying 1.

Verified in agent-display (fixture: three 5-page documents, page N with N bars): active tab dragged from page
3 to the right edge -> split, both panes page 3; split with Bravo on the right, left on Alpha page 4, Alpha's
tab dropped on the right pane -> right shows Alpha page 4 (4 / 5); unsplit, background Charlie dropped on the
bottom half -> horizontal split, Charlie below.

## Tab menu (the active tab tapped again)

`MainWindow::onTab`: a tap on the active tab opens `tabMenu` (ArrowPopup, the library's document-menu style)
with **Rename** and **Manage Tags...**, pointing at the tab (`TopBar::hostPopup`). Hosted popups are closed and
detached by `TopBar::rebuild()` before the cells are deleted, so they outlive the tabs. A tap whose press
closed the menu (`gui->lastClosedMenu`) only closes it, as the toolbar's tag button does.

- **Rename** = `ScribbleApp::renameTab`: the library's prompt, factored out as `TagDocList::askRenamePath`
  (dialog, unchanged name = cancel, "already exists"). The library's own Rename then closes the document
  (`closeDocs`) and moves the file; for an open tab that would close the tab being renamed, so instead the
  document is **saved under the new name** (`Document::save` retargets its stream, as OPEN_COPY relies on) and
  the old file removed; undo history stays in memory, the persisted one is written under the new name and the
  old entry deleted. An unloaded tab is just moved (`moveFile` + `UndoPersist::documentMoved`).
- **Manage Tags...** = the toolbar tag button's popup (`TagMenu`) opened straight on its Whole Notebook
  checklist (`TagMenu::createNotebookTagsPopup`): ticks go through `ScribbleDoc::setDocTags` on the open
  document. The library's Manage Tags popup was not reused: it rewrites the file on disk
  (`TagDocList::setDocumentTags` -> `rewriteDocument`), which under an open document is either reverted by its
  next save or reloaded over its undo history. The two checklists are the same shape.

Verified in agent-display: tap active tab -> menu under it; Manage Tags -> Tag Notebook checklist on the tab,
a tag created there ticked and written to the document (`tags` in the file after the rename's save); Rename
-> the library's Rename Document dialog, Alpha -> Delta: tab, file and window follow, document still open and
saved, 5 pages kept, old file gone.

## Library edits of an open document

The library writes a document's own config (tags, cover) by loading and saving its file
(`TagDocList::rewriteDocument`, the Qt host's `rewriteLibraryDocument`). A copy already loaded - shown, or
**a background tab (loaded, no pane)** - used to keep its old config and save it back over the file at its next
save (switching away, closing, quitting): a tag set in the library on a background tab's document was lost.
The Qt host checked only `scribbleDocs`, which are the *shown* documents; ugui checked nothing.
- `ScribbleApp::loadedDocFor(path)` finds the loaded copy (shown docs, then tabs' docs);
  `editLoadedDoc(path, edit, &saved)` applies the same `edit(Document&, ScribbleConfig&)` to it and saves it
  (`SAVE_FORCE`). Both rewrite paths try that first for config edits.
- Edits of page content (renaming/removing page tag elements, `pagesEdit` / `fileOnly`) still go to the file -
  an edit behind the open document's undo history is not safe - but first `unloadBackgroundDoc(path)` drops an
  unmodified background copy (not shown, not modified, no whiteboard session), so it is read again when shown.
- A save with no pane (`ScribbleDoc::saveDocument`, `activeArea` NULL) now keeps the file's own thumbnail
  instead of writing none, which emptied the library card of a background tab saved this way.
- Test: `ScribbleTest::backgroundTabTagsTest` (a document owned by a background tab, `TagDocList::setDocumentTags`,
  then the tab's own save). With the loaded-copy path bypassed, the tab's save writes the old tags back and two
  of its checks fail.

## Tests

`scribbletest/tabstest.cpp` (`runTabTests()`, standalone command in its header): neighbour on close, move
in both directions, insert after the active tab, idle selection with the veto and a zero timeout, the
config round trip, and the relative nearest edge (two points where relative and absolute disagree).
Six mutations each fail it: absolute distance, neighbour off by one, move landing before the target,
insert ignoring the anchor, idle ignoring the veto, parse keeping empty entries.

## Gaps

- With the temporary showing open, the Sidebar button closes it (restoring the stored state) rather than
  switching to the normal sidebar in one press.
- A whiteboard document left in the background and saved on exit keeps the file's old thumbnail, not one of
  the peers' edits; deleting a closed tab's
  document that has a sync session relies on `closeDocument()`'s disconnect, as `newDocument()` did.
- The tab menu's Rename leaves the old path in the library's tag index (`TagStore`) until the library next
  rescans; the library's own Rename removes it at once. Recent Documents keeps the old path too.
- Top bar tab drags were driven with the mouse only; a pen/finger drag on a tab goes through the same
  RowDrag press/motion path but was not run.
- iOS outside library mode (UIDocument streams) has no tabs (`tabsEnabled()`): old single-document code path.
- Touch/pen drags of tab rows go through ugui's `draggable` path, read but not driven (agent-pointer is a mouse).
- The `.drop-target`/`.dragging` row feedback rules that `sidebar.md` describes are uncommitted work in
  the main checkout's ugui, not in this branch's ugui pin, so in this branch a reorder drag shows no row
  highlight; the canvas preview rule was committed to ugui separately.
