# Persistent undo history

The most recent undo (and redo) steps of a document survive saving, closing and reopening. Code:
`syncscribble/undopersist.h`/`.cpp`; hooks in `ScribbleDoc::saveDocument()` and
`ScribbleDoc::openDocument()`; every undo item's `persist()` (declared through the
`UNDO_ITEM_METHODS` macros in `syncundo.h`, defined in `undopersist.cpp`).

## What is kept, and where

- **Up to `undoPersistSteps` (50) undo steps and as many redo steps**, capped at `undoPersistMaxKB`
  (4096 KB) per document. 0 for either turns it off. A step of strokes costs a few hundred bytes (live
  content is referenced, not copied), so 50 steps of drawing is a few KB; what the byte cap is for is a
  step that deletes content - a deleted page full of images is written in full. Undo steps win over
  redo steps under the cap, recent over old. **The newest undo step is always kept**, even alone over the
  cap (as the in-memory cap does): before 2026-12-10 a page delete over 4 MB left no history at all.
  A page delete is also kept over the cap until 20 newer steps follow it ("Page delete grace" below).
- **Redo is kept.** The mechanism handles undone content exactly like deleted content, so it cost
  nothing extra, and editor tabs save on switch: dropping redo would lose it every time the user
  looked at another document.
- **Never in the document.** A sidecar in app-private storage: `undo-history/` beside `saved/` (on
  Linux `~/.config/sumi/undo-history/`, debug builds `Debug/undo-history/`, Android
  `<app storage>/.undo-history/`, iOS `$HOME/Library/undo-history/` - absolute: until 2026-12-10 it was
  the relative `Library/undo-history/`, iOS apps do not run in HOME, and no history was ever kept on iOS;
  qt-spike.md, "Background save and undo history"). A shared or exported file must not carry
  content its author erased - a deleted stroke would be recoverable from it.
- **Keyed by path**, file name `<fnv1a-64 of the key>.undo`. Documents have no id of their own (no doc
  uuid exists; sync ids are per session), and adding one to the file was rejected: it changes the
  format, makes copies of a file linkable, and the path plus the fingerprint already does the job. The key
  is the canonical *folder* plus the file name, so it is the same whether or not the file still exists (a
  rename is reported after the fact). On iOS it is taken relative to HOME, because the container path
  changes with app updates, after both sides are reduced to the `/var` spelling (`/private/var` is the
  same folder and `canonicalPath()` does not resolve the link). In-app renames and moves (`TagDocList::renameDoc`, `DocumentList`
  rename and cut/paste) carry the sidecar along (`UndoPersist::documentMoved`); deletes from
  `TagDocList` remove it (`documentDeleted`). DocumentList's trash delete leaves it, since that delete
  can be undone and brings the file back to the same path; age cleanup takes it otherwise.
- **Version check**: the header stores a fingerprint of the file as just saved - size, mtime (seconds)
  and FNV-1a over its first and last 64 KB (the tail is where every save of either format changes:
  the bgz index of `.svgz`, the config/thumbnail block of `.html`). Hashing the whole file was ruled out
  because imported PDFs make documents of tens of MB and this runs on every save. On open, any mismatch
  (fingerprint, page count, format version) deletes the sidecar silently. A cloud client that rewrites
  identical bytes with a new mtime costs the history; that is the safe direction.
- **Second check, per reference**: the header's `<verify>` record holds the node type and bounds of
  every on-page element a step refers to. Load reorders ruling regions to the front of a page
  (`Page::loadSVG`), and saving can in principle skip nodes, so an index alone could point at a different
  element after the round trip; a bounds mismatch drops the whole history rather than apply it to the
  wrong element.
- **Cleanup**, at most once a run on the first save: sidecars not rewritten for 60 days, leftover
  `.tmp`/`.sumi-tmp` files, then the oldest until the folder is under 64 MB.
- **Sync**: while a doc has a `ScribbleSync` (a shared session), nothing is persisted and its sidecar is
  removed - the history then holds peers' items, and a session re-sends the whole history when it
  starts, so a persisted copy would send them back later as ours. A restored history in a document that
  then *starts* a session behaves exactly like in-memory history from before the session: it is undone,
  pages sent, and redone/sent (`ScribbleSync` start-up).

Writing happens after `Document::save()` succeeds, through `AtomicFileStream::writeFile()` (a temp file
fsynced and renamed over the sidecar; document-library.md, "Atomic save"). Only
`ScribbleDoc::saveDocument/openDocument` with a `scribbleMode` participate - bare `Document::save`
(DocumentList's multi-file copy, imports) does not, which is right: those are not the user's editing
session. Because the hooks are in `ScribbleDoc`, every UI path gets it, including editor tabs that
unload an idle document and reopen it through the normal open path.

## Format (version 1)

A stream of top-level XML records, parsed with `pugi::parse_fragment` - deliberately no single root
element, so records can be appended:

```
<undohistory version="1" doc="<key>" fingerprint="<size> <mtime> <hash>" pages="2" undo="7" redo="1"/>
<verify><v r="L0.1" sig="16 172.66 146.60 490.30 200.23"/>...</verify>
<step page='0'><addstroke s="L0.1" pg="L0" next=""/></step>
<step page='1'><pdef id='0'><svg ...page.../></pdef><delpage pg="P0" pagenum="1"/></step>
```

One `<step>` per `UndoGroupHeader` group (`page` is the header's `pageNum`), oldest first; the last
`redo` of them are the undone ones, and `pos` goes to the first of those on restore. **References** are resolved against
the document as it is *at the moment the record is written* - for the sidecar, the file just saved:

| ref | meaning |
|---|---|
| `L3` / `L3.12` | live page 3 / its element 12 (`Page::children()` order) |
| `P2` / `P2.5` | detached page definition 2 / its element 5 |
| `E7` | detached element definition 7 |
| empty | NULL (e.g. `next` of an element that was last) |

Detached content - deleted elements and pages, and added-then-undone ones on the redo side - is written
in full as `<edef id>` (the element's SVG, as `<addstroke>` sends it) or `<pdef id>` (`Page::saveSVG`).
Each definition goes in the **first step that uses it**, so a step only ever refers back, never forward.

Item records, one per `UndoHistoryItem` type: `addstroke`, `delstroke`, `strokechanged`,
`shapechanged`, `regionchanged`, `layerchanged`, `translate`, `transform`, `pagechanged`,
`outlinechanged`, `addpage`, `delpage`, `layertable`, `themechanged`. The names follow the sync wire
format, but the **content is different**, see the first trap.

## Traps

- **`persist()` writes what the item holds, never the live state.** `serialize()` (sync) sends the state
  a peer must *reach*; an undo item holds the state undo (or, if undone, redo) will *swap in*. E.g.
  `StrokeChangedItem::props`, `StrokeLayerItem::layer/next`, `PageChangedItem::props`,
  `LayerTableItem::info`. Writing `s->layer()` instead of `layer` passes every save and fails only when
  the user undoes after reopening (the test catches exactly this - see below). Also `serialize()` has a
  side effect (`StrokeAddedItem` assigns a new uuid), another reason not to reuse it.
- **Ownership** (the `PageDeletedItem` trap, generalised): content out of the document is owned by the
  item nearest `pos` that holds it - a not-undone delete on the undo side, an undone add on the redo
  side - and freed by that item's `discard()`. The kept steps are therefore always **contiguous with
  `pos`** on each side: the count cap, the byte cap and a step that fails to write all cut there, never in
  the middle, so no kept step can refer to content whose owner was dropped. Restored items are not
  `commit()`ed (that would bump dirty counts) and on a failed restore they are deleted *without*
  `discard()`, with the definitions freed directly, since nothing was installed in the history yet.
- **A new undo item type must get a `persist()`**, and a reader branch in `UndoPersist::readItem()`.
  The base class default fails the writer, which stops the history at that step (older steps are not
  written) rather than writing a history that silently skips one. `DISABLED_ITEM`s (sync's
  `removeItems`) are skipped: they are no-ops.
- **An element must be top-level on a page or fully detached.** Anything else (nested in a group) has no
  index that finds it again; the writer fails that step. The editing paths clone their way around groups
  (`Selection::ungroup`, `setProperties`), so this should not happen.
- **Pages load lazily**: the reader calls `ensureLoaded(false)` on each referenced live page. `false`
  skips the memory check, which (under `SCRIBBLE_MEMORY_LIMIT`, not defined in any build) would unload
  clean pages - including pages the history refers to. That latent hazard predates this feature: a
  saved page has `dirtyCount == 0` while in-memory history still points into it.
- **`ScribbleTest::runAll()` disables persistence** (`UndoPersist::enabled`) so the fixtures' saves and
  reopens neither leave nor pick up sidecars; `undoPersistTest()` turns it on with its own folder.

## Tests

`ScribbleTest::undoPersistTest()`: two strokes, a new layer, both strokes moved to it, a new page, an
outline entry with every XML character, deleting page 1 (its strokes now exist only in the history), then
a stroke drawn and undone (a redo step). Save, reopen: step counts match, the document equals the saved
state, redo then undo, and each further undo yields exactly the recorded state before that edit (page
sizes, outline, every element's type/layer/bounds, the layer table); redo all the way forward. Then the
file is appended to externally: it opens with no history and the sidecar is gone. Mutation-checked:
skipping the fingerprint check, persisting the live layer in `StrokeLayerItem`, not restoring `pos`, and
not calling `restore()` each fail it (2-3 checks each). ASan with leak detection shows no leaks from it.

Verified in agent-display on a library document: strokes, Add Page, a stroke on the new page, Add
Layer, lock Layer 1, Delete Current Page, Ctrl+S, kill the app, reopen: Ctrl+Z brought the deleted page
back, then unlocked Layer 1, removed Layer 2, and so on to the original document; a file appended to by
another program opened with the undo button disabled and its sidecar deleted.

## In-memory cap

Separate from the on-disk caps above: the live `UndoHistory` keeps at most **`undoMaxSteps` (1000)
steps or about `undoMaxKB` (10240 KB) of estimated memory**, whichever is hit first, dropping the oldest
whole steps. 0 for either removes that limit. Before this the history grew for the whole session, and
every stroke the eraser cut or a delete removed stayed alive in it (measured: +14 MB of heap over a
5000 stroke draw-and-erase session; capped, flat at +0.06 MB once 1000 steps are reached, and with only
the byte cap active it levels off at ~10 MB of estimate / ~9 MB of real heap).

- **Where**: `ScribbleDoc::trimHistory()`, called from `ScribbleDoc::endAction()` *after* `sendHist()`,
  so it runs once per finished action, never in the middle of one, during undo/redo, or during a
  `ButtonDragTimeline` drag. `UndoHistory::trimFront()` does the work.
- **Memory is an estimate, kept as a running total.** Each item's `memSize()` is taken once, when
  `addItem()` records it, and summed into its group's `UndoGroupHeader::bytes`; `histBytes` is the sum of
  those. Only content the history alone keeps alive counts beyond a flat 64 bytes per item: a deleted
  stroke (`StrokeDeletedItem`) or page (`PageDeletedItem`), estimated from the node tree's point,
  attribute and image buffers (`nodeMemSize()` in `syncundo.cpp`, within ~3% of real heap growth on a
  flat-pen erase session). Undone *added* strokes are not counted, though the redo side owns them -
  trimming only ever touches the undo side, and the redo side is gone at the next action anyway. Totals
  are per group, so `ScribbleSync::removeItems()` disabling items later leaves them merely stale, never
  inconsistent. Anything that rebuilds `hist` directly must call `recount()` (`UndoPersist` restore does).
- **Oldest first, as not undone** (`discard(false)`): that frees the deleted strokes and pages those steps
  own. Safe because such content left the document in a step older than every kept one; only undoing that
  step could bring it back, and it is gone. Same contiguity argument as the persisted history.
- **The newest undo step is always kept**, even when it alone is over the byte cap (deleting a page full
  of images): an action that cannot be undone at all is worse than the memory. Redo steps are never
  trimmed. A page delete stays over the byte cap for 20 more steps ("Page delete grace" below).
- **Indices into `hist` held elsewhere shift.** `trimFront()` returns the number of items removed;
  `trimHistory()` moves `ScribbleSync::rcvdPos/sentPos` and every view's
  `ScribbleArea::recentStrokeSelPos` down by it. `UndoHistory::histPos()` now returns pos *plus* the
  items trimmed so far, so `ScribbleApp::penChanged`'s saved `historyPos` keeps meaning "no step added or
  undone since". A new holder of a hist index must be added to `trimHistory()`.
- **Sync**: received items are applied and discarded, never put into the history, and the server keeps
  the log for peers - so a step is safe to drop once it is sent and the server has echoed it. While a
  `ScribbleSync` is not `SYNC_OFF`, the floor is `min(rcvdPos, sentPos)` (`historyTrimFloor()`): nothing at
  or after it is dropped, which also keeps `strokemap` from pointing at a stroke a trimmed delete freed
  (sending the delete erases it from the map first). While connecting, both are 0, so nothing is trimmed
  until the session has sent the history; a long-disconnected session lets the history grow past the cap
  until it reconnects. `startSession()` undoes to the oldest *kept* step and sends pages in that state,
  exactly as after opening a document with that history.
- **Saved state**: a page whose saved state lies in or before the trimmed steps keeps a non-zero
  `dirtyCount` forever (those increments can no longer be undone), which is right - it can no longer be
  returned to the saved state by undo.
- Not verified against a live sync server (none is available here; `--synctest` needs Stylus Labs'
  server). `undoCapTest()` drives a bare `ScribbleSync` instead: it checks the floor holds, that only
  acknowledged steps go, that `rcvdPos` still names the same header (by uuid) after the shift, and that
  the cap applies once everything is acknowledged.

`ScribbleTest::undoCapTest()`: 1012 strokes with the shipped defaults (1000 steps kept, 1000 undos then
1000 redos, the oldest 12 strokes stay), a byte cap of 16 KB over 200 draw+delete pairs (bytes stay under,
a recount matches the running totals, the newest delete undoes and redoes), an oversized newest step kept
alone, and the sync floor above. Against an uncapped history 12 of its checks fail; ignoring the sync floor
fails 3.

## Page delete grace

Keeping only the newest step was not enough: a delete of a PDF or scan page is over both byte caps, so
the very next stroke dropped it from memory, and a save after any later step dropped it from disk - an
accidental page delete became un-undoable (it happened to the user). The rule since 2026-12-11:

- **A step that deletes pages is not dropped for size until 20 newer steps follow it**
  (`UndoHistory::PAGE_DELETE_GRACE_STEPS`). "Deletes pages" is `UndoHistory::deletesPages()`: the group
  holds a `PageDeletedItem` - one page, several at once (`deletePages()` is one group), or every page
  (which also adds a blank page, so comparing deletes with adds would miss it). A page move and Convert to
  Subpage hold one too and are graced as well: their delete item owns the original page object, so they
  are just as big, and the ceiling bounds them. "Newer steps" counts every step after it in `hist`, redo
  steps included, the same in memory and on disk.
- **Only the byte caps yield.** The step caps (`undoMaxSteps`, `undoPersistSteps`) still apply; both
  default far above 20. Other steps keep the old rules.
- **Ceiling: 64 MB** (`UndoHistory::PAGE_DELETE_MAX_BYTES`), an absolute cap on what the grace keeps -
  the delete *and every step newer than it*, which must stay because the kept steps are contiguous with
  `pos`. Past 64 MB the normal byte caps apply again (the newest step is still always kept). Chosen
  over "at most N exempt deletes" because it bounds what actually costs memory: several deletes in the
  window share it, and 20 small deletes are cheap while one 80 MB delete is not graced at all. Memory is
  therefore at most max(64 MB, `undoMaxKB`, the newest step), not unbounded.
- **In memory**: `trimFront()` stops at the oldest kept group when it is a graced delete (fewer than 20
  steps after it, held bytes within the ceiling) and the trim is for bytes only (`steps <= maxSteps`).
  Steps older than the delete are still trimmed normally.
- **On disk**: `UndoPersist::save()` finds the oldest graced delete among the written undo steps
  (`graceEnd`) and admits the steps up to it newest first while the total stays within 64 MB, then
  carries on under `undoPersistMaxKB` as before. Restored on reopen like any step, so the delete still
  undoes after the app is killed; once 20 newer steps follow, the next trim or save drops it.
- **Test** (end of `undoPersistTest()`): a page of ink deleted with both caps at 1 KB, then 19 strokes:
  in memory the delete is still there and undo brings the page back, and the same after save + reopen;
  with 21 strokes neither brings it back. Against the old code 3 checks fail (in memory, and after
  reopen); with only the in-memory half of the fix, the after-reopen check still fails, so it pins the
  `UndoPersist` half on its own.

## Building the crash journal on this

The journal (append each step on pen-up, replay after a crash) can reuse the record format as is:
open the stream with the same header (fingerprint of the last saved file), then append one `<step>` per
`UndoHistory::addItem` group as it closes. Because references resolve against the document *at the time
the record is written*, a step appended right after it happened resolves correctly when replayed in order
on top of the saved file plus the earlier journal steps. Two differences from the sidecar:

- **Replay is forward** (`redo()`), so a step must carry what redo needs that is not yet in the
  document: an `addstroke`/`addpage` refers to its content as a *live* ref at write time, which does not
  exist yet at replay - the journal has to write that content as an `edef`/`pdef` instead (a writer
  flag forcing definitions for the item's own subject).
- The `<verify>` record is written once, up front, for the sidecar; a journal would put per-step
  verification in each step, or rely on replay order alone.
