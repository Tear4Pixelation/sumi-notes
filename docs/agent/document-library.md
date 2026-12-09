# Document library

The tag document browser owns **one directory, the library**, and every document opened from anywhere
else is copied into it - the library is the only place Write writes documents. Filesystem logic is in
`syncscribble/doclibrary.cpp` (no app dependencies, tested standalone by `scribbletest/librarytest.cpp`),
the policy in `ScribbleApp::initLibrary()` and its neighbours. Active whenever `useTagDocList` is on, on
every platform but wasm (`libraryManaged()`); with it off, everything behaves as before - on iOS that means
the system `UIDocumentBrowserViewController`.

- **Acquired, never assumed.** `DocLibrary::acquire(base)` takes `base`, `base 2`, ... - the first that is
  already a library, empty (OS litter like `.DS_Store` ignored), or creatable - and marks it with a
  `.write-library` file. The marker is what tells "our library from last run" from "a folder the user
  happens to call Write"; without it the browser would recurse into the user's folder and write its tag
  index there. The result is stored as `libraryPath` so later runs reuse it rather than re-searching.
- **Locations:** desktop `<documents>/Write` (XDG_DOCUMENTS_DIR on Linux, so it follows localized names),
  changeable under Preferences > Document List > Library folder (a text field; changing it *moves* the
  documents via `relocateLibrary()`, and a non-empty target gets a `Write` folder inside it). Android
  `/sdcard/Documents/Write`, i.e. shared storage that survives uninstall - **only once all-files access is
  granted**, because without it a reinstall cannot read the files it left there. Until then documents go
  to `Android/data/.../files/Write/` with a warning each time the browser opens, and
  `adoptPermanentLibrary()` moves them on the `STORAGE_PERMISSION` grant. `acquire()` rather than a plain
  create there is also how a reinstall finds the previous install's library again. iOS: `$HOME/Documents/Write`,
  which the Files app shows under Write (`UIFileSharingEnabled`), so the library stays reachable from outside.
- **An unreachable saved library is not forgotten.** A saved `libraryPath` whose parent is missing (an
  unmounted drive) puts the session in the fallback next to the config file without overwriting
  `libraryPath`; the next run that can reach it moves the fallback's documents back in. A library the user
  deleted (parent still there), or emptied marker and all, is simply recreated.
- **`--library DIR` (or `--library=DIR`) is a throwaway library for docs screenshots and demos.** DIR is
  created if missing and adopted even if it already holds documents (a prepared demo set; it gets a marker).
  It disables config saving outright (beating `--saveconfig`), so the real `libraryPath` and recent
  documents survive; it clears the recent list for the session and points `currFolder` at DIR, since Save As
  still opens the classic `DocumentList` there. There is no fallback and no migration offer: if DIR cannot be
  used the app logs and exits rather than showing the user's real library. Not the same as
  `--libraryPath=DIR`, which goes through the saved-library path and rejects a non-empty unmarked folder.
- **Import is one branch in `doOpenDocument(std::string)`**, which covers drag and drop, Android intents,
  Import Document... and recent files: open the original read-only, then `importActiveDocToLibrary()`
  saves it into the library as `docFileExt` and continues in the copy. Saving through the document rather
  than copying bytes is deliberate - it converts multi-file HTML, which the browser does not list. The
  original is dropped from recent documents, or picking it there would import a second copy. The command
  line opens via `activeDoc()->openDocument()` directly and does **not** import automatically: a file named
  there was picked deliberately from where it is, so a dialog offers Copy to Library or Edit Original, and
  declining edits the file in place. A `--out` conversion never asks or imports. PDF import writes straight into the library.
- **iOS runs in "library mode"** (`initLibraryMode()` in `ioshelper.m`): SDL's view controller stays the
  root instead of being presented over a `UIDocumentBrowserViewController`, and library documents are plain
  `FileStream`s rather than `UIDocument`s - so recents work there too (the title button's menu was hidden
  on iOS only because recents needed security-scoped bookmarks), and the browser is cancelable. Anything
  arriving from Files or another app's "Open in" still comes in as a `UIDocument`-backed `UIDocStream`;
  `dropEvent()` then imports it and never keeps editing through that `UIDocument`, which would write the
  original back. Import Document... and the browser's Import menu go through `FilePicker` instead (below).
  A file that is already in the library is reopened as a plain file instead of copied.
- **`/var` vs `/private/var`** (iOS, also macOS): `/var` is a symlink to `/private/var`, paths arrive in
  either spelling - the library's own included - and `canonicalPath()` does not resolve symlinks.
  `DocLibrary::contains()` strips the prefix from **both** sides. It used to be stripped from the file
  only, in `isInLibrary()`; with a library path that had the prefix, every document then looked external
  and every open from the browser imported another copy ("Copied ... into the document library", a new
  duplicate each time). `librarytest.cpp` pins both spellings.
- **The iOS container moves.** `.../Containers/Data/Application/<UUID>/` can change when the app is
  updated, while the saved `libraryPath` is absolute. `initLibrary()` rebases a saved path into another
  container onto the current `$HOME`, or every update would land in the fallback library.
- **The classic folder browser is gone as a browser**; its menu entry is now **Import Document...**, the
  system file picker whose result `doOpenDocument()` then copies in. The browser's Import FAB offers
  Document, PDF and Noteful on every platform (it used to be hidden on iOS).
- **Migration is a one-time offer, copying not moving** (`offerLibraryMigration()`, `libraryMigrated`):
  documents under the old `currFolder` (plus the legacy Android folders), depth 3 since that may be a home
  directory, excluding multi-file HTML. `.write-tags` is carried over so tag names survive; recent
  documents are remapped to the copies.
- Moving the library (`moveLibraryTo()`) saves and reopens open documents from their new path and
  repoints a live browser with `TagDocList::setRoot()` - deleting it could free a window still inside
  `execWindow`.

Known gaps: desktop Save As still writes wherever it is pointed and the document then lives there; the
library folder pref is a text field, not a folder picker; merging a fallback into a library that already
has a `.write-tags` keeps the destination's and leaves the other behind; verified on Linux only.

# Atomic save (`atomicfile.h`)

**A document file is written whole or not at all.** Before, a save rewrote the open `.svgz` in place
(truncate, then the bgz blocks from the first dirty page on), and a kill, crash, full disk or power cut mid-save
left a file `gzip -t` rejects - the Qt safety test produced exactly that. `AtomicFileStream` (a `FileStream`)
writes to `.<name>.<pid>-<n>.sumi-tmp` beside the target (a dot file, so no library scan lists it, same
directory so the rename cannot cross filesystems), and `commit()` does `fflush` + `fsync` (`F_FULLFSYNC` on
Apple, `_commit` on Windows; a filesystem that cannot sync is not a failure), `rename` over the target
(`ReplaceFileW`, falling back to `MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`, on Windows) and an fsync of the
folder. Destroyed or `abort()`ed uncommitted, the temp file is removed. Any short write is remembered, since not
every writer checks `write()`'s count, and makes `commit()` fail.
- **Where it is wired: `Document::save()`, once.** With no stream (the document's own file, every Save /
  autosave / tab save) and a `FILESTREAM` blockStream, it makes the `AtomicFileStream` itself; a caller's
  `AtomicFileStream` (Save As, `--out`, `savePagesCopy`, the library's tag/cover rewrites, `copyDocument`, PDF
  import's first write) is committed the same way. `commitSave()` runs at the end of `saveTo()`/`saveBgz()`,
  *before* the stream becomes `blockStream`, and closes the old blockStream first when it is the same file
  (Windows cannot replace an open file); after `commit()` the stream is an ordinary stream reopened on the new
  file, which the document reads unloaded pages from. On failure `save()` aborts the temp file and puts back
  `blockInfo` and the pages' `blockIdx`/`dirtyCount`, so unloaded pages still load from the untouched old file.
- **An atomic save is always a whole-file write**, never `SAVE_BGZ_PARTIAL`'s in-place append (`partial` needs
  the output to be the blockStream). Unchanged pages are still copied as compressed blocks (`canCopyBlock`), so
  a save is about as fast (0.8 s for a 67 MB notebook here, fsync included); a copied block is now read again
  when written instead of all being held in memory at once (`keepBytes`). Trap fixed on the way:
  `saveBgz` skipped the clean leading pages whenever the flag was set, even for a whole-file write - that
  would have dropped them; it now skips only when actually partial.
- **The first save of a file the old Write wrote re-serializes every page** (`canCopyBlock` refuses its blocks;
  26 s for a 92 MB notebook in a Debug build) - unchanged by this, but that is the save a kill is most likely to
  hit.
- **Exceptions, deliberately in place:** iOS `UIDocStream` (a `MEMSTREAM`: `UIDocument` does its own safe
  save); PDF import's later batches (`SAVE_IN_PLACE`: rewriting the growing new file whole per batch would be
  quadratic, and a kill loses only the import's own new file); a document whose folder refuses a temp file
  falls back to the old in-place write, logged. A target that is not writable is refused (a rename only needs
  the folder, so it would otherwise replace a read-only file). A symlinked target is written through the link.
  POSIX permissions are copied (owner/group cannot be without root).
- **Other files through `AtomicFileStream::writeFile()`**: the tag index `.write-tags` (the only place tag
  names live), the config file (`ScribbleConfig::saveConfigFile`), undo sidecars, the tag-delete undo's file
  backups, multi-file html pages (`Page::saveSVGFile`).
- **Leftovers**: a killed save leaves its temp file. The next successful commit of the same target removes
  temps for it older than 10 minutes (younger ones may be another instance's save in progress);
  `UndoPersist::cleanup` removes `.sumi-tmp` files in the undo folder.
- **Test**: `ScribbleTest::atomicSaveTest` - writes made to fail halfway (`AtomicFileStream::failWritesAfter`)
  on a reopened 3-page notebook: the save reports failure, the file is byte for byte the old one, no temp file,
  unloaded pages still load; then a real save, a failing Save As over the open file, permissions kept,
  `writeFile`. Against in-place writing (temp path = target) three of its checks fail. Kill test: SIGKILL of the
  Qt host 30 MB into a 92 MB save left the original byte-identical (sha256) and `gzip -t` clean.

# System file picker (`filepicker.cpp`)

Every place a file is picked or saved uses the operating system's dialog - Import Document/PDF/Noteful,
the browser's Import menu, Insert Document, Insert Image (desktop; mobile already used the photo/camera
pickers), Save As and Export PDF. `DocumentList` is only the fallback (`FilePicker::setFallback()`), for
wasm and a Linux desktop with none of the dialogs below.

- **Linux:** the xdg-desktop-portal FileChooser over D-Bus (libdbus `dlopen`ed, so the binary still starts
  without it), then `zenity`, then `kdialog`. The wait pumps SDL so the window stays responsive, and drops
  the input queued meanwhile. `SUMI_FILE_PICKER=portal|zenity|kdialog|none` forces one;
  **`SUMI_FILE_PICKER=fixed:/path`** answers every pick with that path - use it in the agent display,
  where a portal dialog would open on the user's real desktop instead of inside cage.
- **Windows** `IFileOpenDialog`/`IFileSaveDialog`; **macOS** `NSOpenPanel`/`NSSavePanel` (`macoshelper.m`).
- **iOS** `UIDocumentPickerViewController` (`ioshelper.m`, `iosPickFile`), opened in place, not as a copy:
  a file under the app's own home is passed on by path (a copy of a library document would be imported
  as a duplicate); anything else is copied to `tmp/picked/<uuid>/` under security-scoped, coordinated
  access. Extensions without a system type (svgz, noteful) map to `public.data`.
- **Android** `ACTION_OPEN_DOCUMENT`; `MainActivity.copyToCache()` copies the content URI into
  `cache/picked/<n>/` on a worker thread and reports back through `jniFilePicked`.
- **Results are always asynchronous**: the callback runs from the event loop (`FilePicker::handleEvent`,
  first thing in `sdlEventHandler`), never inside `openFile()`, even on desktop where the dialog is modal.
  iOS and Android cannot do otherwise, and this way the desktop runs - and tests - the same path. The
  browser's Import therefore shows the browser again right after starting the picker; the result arrives
  while it is up, and `browserImportDone()` ends it with `EXISTING_DOC` on the imported document, as if
  it had been tapped.
- **Saving:** desktop asks for the path synchronously (`FilePicker::savePath()`), since Save As and
  `maybeSave()` need the answer at once. On Android and iOS `saveFile()` writes to `tmp/export/` and hands
  that file to `ACTION_CREATE_DOCUMENT` / the export picker - so mobile **Save As saves a copy** and the
  document stays in the library (iOS without the library keeps `iosSaveAs`). This also made Export PDF
  work on iOS, where it used to do nothing.
  **iOS exports share instead of picking:** `saveFile()` hands the staged file to `iosShareFile()` (a
  `UIActivityViewController`, popover anchored for iPad; its Save to Files covers the old picker) and deletes
  the staged file in the completion handler; `onDone` gets the path if shared, "" if dismissed. Covers Export
  PDF, page-set PDF/SVGZ, PNG (single) and screenshot. Save As passes `shareOnIOS = false` and keeps the export
  picker, since it needs a folder. Untested on device (PNG sets already used `iosSendFiles`).

Gaps: only the Linux implementation has run; the Windows, macOS, Android and iOS code was written
without a compiler for those platforms. New strings are untranslated.

# Browser fonts

The browser's theme uses Raleway (the "Sumi" title) and Satoshi (everything else) with no fallback family
(`ugui/theme.cpp`). fontstash reads a font file only when it first draws with it, so `loadFont()` succeeds
for a file that does not exist and the text silently never appears: that is how the iOS browser lost its
title, "All Documents", both search placeholders, tag names and document names - the fonts were never
in `IOSRES`. Both now ship on every platform (`DISTRES`/`IOSRES`, Android assets extracted to `.saved/`,
the WiX installer), and `setupResources()` registers the UI sans font under a face's name when its file
is missing - checking existence, not `loadFont()`'s result.

# Create Notebook (new document dialog)

The tag browser's "+" opens `CreateNotebookDialog` (`newdocdialog.cpp`; `NewDocDialog` was taken, by
`documentlist.h`): a Cover tile, a Pages tile, the name, tag chips with "+ Add tags", and a Cover toggle.
Designed in the Penpot page "Create page" as a proposition, not followed to the pixel.

- **A cover is one stored color.** `coverColor` (ARGB, per-document config; 0 = no cover) holds only the
  seed; `Cover::bandColor()` (`cover.cpp`) derives the band by moving OKLab lightness towards the middle -
  darker on a light seed, lighter on a dark one, chroma clamped to what the new lightness holds - so black
  gets a gray band. Nothing derived is stored, so a cover cannot disagree with itself.
- **The grid draws the cover instead of the page thumbnail** when `coverColor` is set, read with
  `ScribbleDoc::extractDocConfigValue()` - `extractDocTags()` generalized to any config value.
- **Every preview shares one frame** (`cover.h`): `PREVIEW_ASPECT` (1:sqrt 2, A-series) tall, corners of
  `previewRadius()`, and `outlineSVG()` on top (`.preview-outline`, `--preview-outline` in `theme.cpp`). A
  cover, a notebook thumbnail and the cell itself are all that size, so a notebook with a cover is not a
  different shape from one without; a page card keeps its page's own shape inside the box. usvg clips only
  to rectangles, so `Cover::roundCorners()` makes the bitmap's corners transparent instead
  (`createFramedThumbnail()` in `tagdoclist.cpp`). The cover stays *outside* the document (config, not
  page 1, which is how Noteful does it) - a page would shift numbering, land in PDF exports, and turn
  changing a cover into editing a page.
- **Thumbnails are the whole page, not the view** (`ScribbleArea::drawThumbnail()`): 240 x 339, the page
  scaled to fill it, cut at the right/bottom if its proportions differ - never the gray around a page.
  Thumbnails saved before this (240 x 400 crops of the view) are cut to the frame from their top left when
  shown, and are replaced the next time the document is saved. The `testN_ref.html` thumbnails are the old
  size, so ScribbleTest skips writing a `_diff.png` when the sizes differ (`Image::subtract()` reads past the
  smaller image otherwise); they were failing on pixels across GPUs already.
- **Change Cover** (document menu in the browser): `ChangeCoverDialog` (`newdocdialog.cpp`) - the same
  swatch grid as Create Notebook (`createCoverSwatchGrid()`), a custom color in a popup (the
  `ColorEditBox` trap below), and No cover. `TagDocList::changeCover()` writes it through
  `rewriteDocument()`, the load-everything-and-save path tags use: slow on a big notebook (about 25 s for
  9 MB in an ASan debug build, no busy indicator) and it re-encodes the file (a 9.2 MB import came out
  at 11.8 MB).
- **Pages reuses the Add Page grid**: `AddPageMenu::createLayoutGrid()` is the same builder with a tile
  action passed in. The pick becomes the document default as well as the first page's ruling.
- **Tags**: the browser's own `TagStore` is passed in; tags made in the dialog are saved at once (so they
  survive Cancel), and the tags being filtered on when "+" was pressed are pre-selected.
- The dialog touches no files: `TagDocList::newDoc()` creates the file and carries `NewDocChoices` to
  `ScribbleApp::applyNewDocChoices()`, which applies them to the opened document and saves it right
  away - an untouched new document is otherwise never written, and the cover and tags live in it.
  The theme prompt still follows (`askThemeForNewDoc()`).
- The last cover/layout are remembered globally (`newDocCover`, `newDocCoverColor`, `newDocLayout`).
- Traps hit: `ColorEditBox::setColor()` segfaults before the widget is in a document (its slider
  gradients resolve by reference), so the custom color is set when the popup opens; chips and the
  "Create tag" row are removed by rebuilds their own clicks trigger, so those rebuilds go through a
  1 ms `setTimer`; in a flex column a child without `box-anchor` is centred, and an empty `hfill` row
  takes the whole width.

Known gaps: the classic `DocumentList` new-document path (non-library platforms) is unchanged; the Pages
popup opens downwards and runs off a 720 px screen's bottom; no automated test; new strings are untranslated.

# Tags under a notebook's title (browser)

Two notebooks named nearly alike ("Lecture Notes", "Lecture Notes (1)") are told apart by their tags, so
every notebook cell carries one line under its title: the tag glyph (`ic_tag.svg`, the `#` the sidebar
uses) and the notebook's own tag names, comma-separated (`addDocTagsLine()` in `tagdoclist.cpp`).

- **From the cache only**: the ids are `DocEntry::tagIds`, which `collectDocuments()` has already read
  from the `.write-tags` cache (by mtime), and the names come from the `TagStore`. Nothing opens a file
  for it - unlike the cover color and thumbnail beside it, which each still read the file per cell.
- **Document tags only, not page tags.** A notebook's tagged pages already appear as their own page cards
  when filtering, and every page tag listed on the notebook would make the line long and noisy.
- **Fitted, not wrapped**: as many whole names as fit the cell width, then `+N` for the rest; if not even
  the first fits, it is elided with `...` and the count kept. Measured with the same bounds calculator
  `elideText()` uses, so the cell must already be in the document (it is: `addWidget()` comes first).
- **Tags being filtered on go last**: every notebook in the grid then carries them, so they tell nothing
  apart; the others are what is worth the room.
- **Untagged notebooks get no line and no reserved gap.** Instead every grid item is `box-anchor="top"`
  (`gridItemProto`), so a shorter cell aligns to its row's top - unanchored, a flex child is centred
  across the row and its preview sat lower than its neighbours' (page cards, with their notebook line,
  had the same problem). A row is one line taller only if one of its cells has tags.
- Colors are the existing `text.weak` (`--text-weak`) and `.icon` rules; no new CSS or token.

Gaps: tag names only, not their parent path, so two subtags of the same name under different parents
look the same; the line is not tappable (it does not filter by that tag); light theme not looked at.

# Select mode (browser)

The Select FAB (`ic_menu_multiselect`, reicon `check-square`) puts `TagDocList` into select mode: the
FAB row is hidden and `selectBar` takes its place - one rounded container with the count, Select All,
Select None, Delete and Done (X). Escape also leaves it; every `setup()` starts outside it.

- **Tapping a cell toggles it** instead of opening it, and the long-press menu is off. The ring and
  check badge exist only on cells built in select mode, so entering/leaving rebuilds the grid, but a
  toggle restyles the cell in place (`Button::setChecked()`, `.doc-cell.checked` in `ugui/theme.cpp`) -
  a rebuild reloads every thumbnail.
- **Selection is by path, pruned to what the grid shows** at every rebuild: a search or tag filter that
  hides a selected document drops it, so Delete never removes something off screen. Clearing the search
  does not bring it back.
- **Page cards are not selectable** (dimmed): whether deleting one means the page or its notebook is
  unclear. A notebook in both grid groups has two cells; `docCells` is a multimap for that.
- Delete is permanent, like the context menu's `deleteDoc()`: one confirmation for the lot.

# Context popups are reparented, and can be parentless

`docContextPopup`, `docTagsPopup` and `tagContextPopup` are each one widget, moved onto whichever cell
or row opened them. `rebuildDocGrid()` / `rebuildTagTree()` detach them first (else `deleteContents()`
would destroy them along with their host), so between a rebuild and the next show they are
**parentless, with their old contents still inside**. Every reopen of the browser runs `refresh()`, and
every keystroke in the document search runs `rebuildDocGrid()`.

Anything that deletes widgets inside a parentless popup must not use `SvgGui::deleteWidget()` /
`deleteContents()`: `onHideWidget()` dereferences `widget->window()`, which is NULL there. Build 121
crashed on the iPad exactly so (EXC_BAD_ACCESS at 0x78, `SvgNode::ext()` on a NULL root document; the
optimizer drops `window()`'s own NULL check because the caller dereferences the result anyway): Manage
Tags on a document, leave and reopen the browser, Manage Tags again. `showDocTagsPopup()` now
reattaches the popup to the cell *before* `rebuildDocTagsList()`, and `rebuildDocTagsList()` deletes
the rows plainly if it is ever called while detached. Repro in agent-display (right-click = long-press):
open the browser, right-click a card > Manage Tags > Done, back, reopen the browser, right-click >
Manage Tags.

# Manage Tags popup (`docTagsPopup`)

A search box and a checkbox per tag, toggled live. Three bugs, three causes:

- **A tap on its empty parts closed it.** The popup is a child of the card it was opened on, and a
  press nobody inside the popup took (padding, the header gap, between rows) bubbled on through
  `SvgGui::sendEvent()` past the popup to the card's Button, whose press handler calls
  `closeMenus()` - and whose release could open the notebook. Fixed in **ugui** (`sendEvent()`): while a
  menu or popup is open, bubbling stops at the top of that modal layer and the event is swallowed there.
  The card, the grid's ScrollWidget (which also took wheel turns over the popup and scrolled the grid
  under it) and the window are outside the popup and no longer see what happens inside it. Repro was with
  the mouse in agent-display: Manage Tags, click the empty strip between the title and the search box.
- **The list could not scroll.** There was no scrolling at all: the list stopped at 10 rows with a "type
  to search" hint, and in a short window those 10 rows plus the chrome were already taller than the
  screen, so the last rows (and the popup's end) were out of reach. Now every tag is in `docTagsRows`,
  and `showDocTagsRows()` makes widgets for the rows that fit `docTagsListMaxHeight()` (window height
  less the popup's chrome, at most 440) from `docTagsFirstRow` on. The list's `eventFilter` moves that
  window: three rows per wheel notch; a finger or the pen drags it a row per row pitch once it has moved
  12 px (before that it is an ordinary tap on a checkbox; once a drag, the checkbox is sent
  OUTSIDE_PRESSED and the list takes the press over, so the release makes no click). The row pitch is
  measured from the rows last shown, **in logical units** (the UI is scaled: bounds are ~1.3x the
  agent-display's pixels, so a pitch read off a screenshot is wrong). A `ScrollWidget` was tried first
  and dropped: nested in this popup, which lives inside the grid's own ScrollWidget, it got the right
  size but drew its rows clipped to a sliver. Search and reopening start at the top; a chevron keeps the
  position.
- **After typing a search, taps on tags did nothing for a while (iPad).** Not stale layout: SDL shifts
  the whole view up on iOS to keep the focused text box clear of the keyboard, and back down the moment
  the keyboard hides, unanimated, while touches are read in the shifted view. A tap on a checkbox moves
  focus off the search box (CheckBox is focusable), which hid the keyboard *between the press and the
  release*: the release arrived the keyboard overlap higher, outside the checkbox, so no click. Once the
  keyboard was gone, taps worked again - the "waiting". Fixed in **ugui** (`SvgGui::layoutAndDraw()`):
  starting, stopping or moving the text input (`SDL_StartTextInput` / `SDL_StopTextInput` /
  `SDL_SetTextInputRect`) waits while a finger or the pen is down. The input rect is also re-sent when
  the focused box moves (the popup reflowing as it filters moved the box, and SDL kept shifting for the
  old position). Not reproducible in agent-display (no touch, no soft keyboard); verify on the iPad:
  Manage Tags on a card low on the screen, type in the search, tap a tag - it must toggle at once.

# Following the window size (browser)

`TagDocList` is a modal `Window` of its own with no `sdlWindow`, sized to the main window once in `setup()`.
SvgGui tells such windows about a resize only through `SvgGui::SCREEN_RESIZED` (sent from
`sdlWindowEvent`'s `SIZE_CHANGED` to every window), so the browser needs its own handler for it, as
`DocumentList` and `Dialog` have: without one it kept the size it opened at - cropped when the window shrank,
leaving the editor showing around it when it grew. The handler is the first branch of the window handler in
`createUI()`; the grid is a wrapping flex row, so setting the bounds is all the relayout it needs (no cached
column count). The pinned sidebar and split view do not matter here: the browser covers the whole window,
not the canvas area. Pinned in `ScribbleTest::libraryResizeTest()`. Resizing live cannot be driven from
agent-display: cage forces its single toplevel to the output size (1280x720) and ignores `xdotool windowsize`.

# Top inset (iOS status bar)

The editor used to paint `#ios-statusbar-bg`, a full-width toolbar-colored strip that pushed the whole
canvas below the status bar. It is gone: the window draws edge to edge and `ScribbleApp::topInset`
(`iosTopSafeInset()` - the top safe area on every device, iPad included - times `inputScale`, refreshed
in `MainWindow::orientationChanged()` and on fullscreen toggles) steps down only the floating toolbar
(`#main-toolbar-container`'s top margin), the sidebar panel (`Sidebar::updateInsets()`) and the browser's
search row (`TagDocList::setup()`). On desktop, View > Status Bar (`showStatusBar`) previews it: 24 units, or
`SUMI_TOP_INSET`. Not yet run on a device. With the top tab bar shown, the bar takes the inset as padding
above itself and what is below it takes none (`ScribbleApp::editorTopInset()`, [top-tab-bar.md](top-tab-bar.md)).
