# Crash journal

Edits made since the last full save survive a crash or kill (iOS ending a backgrounded app, a power cut, a
desktop crash). Two seconds after the document was last changed, the changes are written to a journal; the next
open of the file replays it, edits and undo history both, so even the page deleted by accident just before the
kill can be undone. Code: `syncscribble/crashjournal.h`/`.cpp`; hooks in `ScribbleDoc::openDocument()`,
`saveDocument()`, `closeDocument()`, `ScribbleApp::loadConfig()` (timer), `journalTick()`, `appSuspending()`,
`maybeSave()` (Discard). Built on the persisted undo history ([undo-persistence.md](undo-persistence.md)).

Why: on the iPad a page was deleted by accident, the app was killed, and the undo was gone (the history was never
written on iOS - qt-spike.md, "Background save and undo history"). The user's ask: "you should never lose work.
Can't we just make it only save changes to pages you made without having to rewrite the entire save and then save
more often?" That is what this is.

## What is written, and when

- **Only what differs from the file.** A page whose `dirtyCount` is 0 and whose `uid` was in the file when it
  was last opened or saved (`JournalState::basePageIndex`) is that page of the file, and the manifest names it by
  its index there. Every other page (changed, new, or recovered from an earlier journal) is a **page snapshot**
  of its own (`Page::saveSVG`, the same SVG a pdef in the undo sidecar holds). A snapshot is written once per
  `Page::revision`: the next journal write reuses the file if the page has not changed since. So one stroke on
  page 80 of a 120 page notebook writes that page and the manifest, nothing else.
- **The manifest** (`manifest.xml`): a `<journal>` header (format version, document key, the fingerprint of the
  file it is against, the file's page count, the document's `dirtyCount`), `<pages>` (the current page order,
  `<p base="i"/>` or `<p file="..." dirty="n"/>`), `<config>` (the document's `ScribbleConfig`: layer table,
  theme, tags, and the current view position), then the undo history records exactly as the sidecar has them
  (`UndoPersist::writeHistory()`, references resolved against the document as it is at that moment, which is
  what replay rebuilds). The history obeys the sidecar's caps (50 steps, 4 MB, the page delete grace).
- **When**: `ScribbleApp::journalTick()` runs every second (`JOURNAL_TICK_MS`) over every loaded document, the
  background tabs included. `CrashJournal::tick()` hashes a change stamp (each page's uid, revision and dirty
  count, the document's dirty count, the history position and step counts - all bumped by every edit, undo and
  redo) and writes once the stamp has been unchanged for `WRITE_DELAY_MS` (2 s) **and no action is in progress**
  (`getActiveMode() == MODE_NONE`: never mid-stroke). `appSuspending()` flushes every shown document's journal
  first, then does its full save: if iOS kills the app before a large save finishes, the journal is there.
- **Where**: beside the undo sidecars, `UndoPersist::dir` + `<fnv1a of the doc key>.journal/` (same key and
  same folder rules as the sidecar: app-private, never in the library, the iOS HOME-relative key). Not in the
  document, for the sidecar's reason: unsaved and erased content must not travel with a shared file.
- **Atomic**: every snapshot and the manifest go through `AtomicFileStream::writeFile` (temp file, fsync,
  rename). Snapshots are written before the manifest that names them, and nothing the old manifest names is
  removed until the new one is in place, so at every instant the folder holds one complete journal. Files the
  manifest does not name (old revisions, pages since saved or deleted, temp files a kill left) are removed after.
- **Removed** when the file is saved (`CrashJournal::documentSaved()` from `ScribbleDoc::saveDocument()`, also
  for the path a Save As left), when the document is undone back to the saved state (the next tick finds it
  unmodified; `closeDocument()` does the same for an unmodified document right away), on Discard
  (`maybeSave()`), and with the document (`UndoPersist::documentMoved/documentDeleted` carry the journal along
  or delete it). A document closed while still modified keeps its journal: that is a failed save, whose edits
  only the journal still holds.
- **Off switch**: config `crashJournal` (default 1). No Settings row: there is nothing a user should have to
  decide; the existing "Auto save interval" row (Saving section) is the one that matters to them.

## Replay

`CrashJournal::replay()` runs inside `ScribbleDoc::openDocument()` right after the file is loaded and the page
tag summary is applied (the summary describes the file's pages by their index in the file), before anything
reads the config, and only for an editing open (`scribbleMode`) that loaded cleanly.

- The header must match: format version, the **fingerprint of the file as it is now** (`UndoPersist::fingerprint`:
  size, mtime, first and last 64 KB) and the file's page count. A mismatch means the file was written by
  something else since (another device, a cloud client, an older build): the journal's pages cannot be put
  together with it. It is then **set aside, not deleted** (renamed to `<hash>.journal.unused-<ms>/`, logged) -
  it is still the user's work - and the 60 day age cleanup takes it.
- The page list is rebuilt: base pages are the loaded (often not yet loaded - `.svgz` pages load lazily) page
  objects of the file, so their `blockIdx` still lets a later partial save copy their compressed blocks;
  snapshot pages are parsed (`Page::loadSVG`) and get the `dirtyCount` they had in the session. Pages of the file
  the list does not name were deleted in the session and are freed (the history has its own copy of any it can
  bring back). The document's `dirtyCount` and config are restored.
- **Dirty counts are carried over exactly**, so undo after a recovery reaches the saved state where it did
  before the kill: undoing every recovered step leaves the document unmodified (the test checks it).
- The undo history is restored from the manifest (`UndoPersist::restoreHistory`), and the sidecar is **not**
  applied: it describes the file, not the recovered document. A history that does not apply is dropped with a
  log line; the edits are recovered without it.
- The recovered document is left **modified**: the next save point (switching tabs, the library, background,
  quit, autosave) writes it into the file and removes the journal. Until then a second crash replays the same
  journal again. The user sees "Recovered unsaved changes" (`ScribbleApp::journalRecovered`, `showNotify`, which
  the Qt host shows as a snackbar).

## Autosave

The full save on a timer is `autoSaveInterval` (Settings, Saving). Its default stays 0: the journal is what
makes a crash lose nothing, and the existing save points already write the file whenever the user leaves the
document; an interval only makes the *file* more current for other programs, at the cost of Discard Changes
dropping only what came after the last autosave. Fixed with it: the timer used `activeDoc()`'s mode for every
document and could not be turned off without a restart (it is now removed and re-created by `loadConfig()`).

## Cost

`crashJournalTest()` ends with a timing run - a 120 page `.svgz` with 12 lines of ink per page, one stroke
drawn, then the journal write, a second write after one more stroke, and a full save - and prints
`crash journal: 120 pages, one page changed: journal ... ms` to the test log. **Not yet run** (2026-12-11:
running the app was not permitted in the session that wrote this); record the numbers here when it is.

The write runs on the UI thread, 2 s after the last change and never during a stroke, so it cannot stall the pen
mid-stroke; at these numbers it is below a frame at 60 Hz. A page heavy with images (a PDF page) costs its
encoded size per write of a changed revision of it; unchanged pages cost nothing however large.

## Traps

- **A page is "the file's" only if both `dirtyCount == 0` and its uid was in the file.** A new page that never
  got dirty, or a page restored from an earlier journal, is a snapshot. Never key the base on `Page*` (a freed
  page's address is reused) or on `blockIdx` (`.html` documents have none).
- **The base page count is stored separately** (`basePageCount`): after a replay, `basePageIndex` only holds
  the pages the journal still uses, and writing its size as the header's `basepages` made the next replay
  refuse the journal as "file changed".
- **Inside an action** (`UndoPersist::HISTORY_BUSY`, history position not on a group header) nothing is
  written: a journal without its history would replay edits that cannot be undone. The tick tries again.
- **Sync sessions**: the pages and config are journaled, the history is not (`HISTORY_REFUSED`, the sidecar's
  rule); replay then restores the edits without history.
- **`newDocument()` is not a discard.** It closes the document (`closeDocument()`) without touching a journal
  of a modified document - which is how the test simulates a kill. Discard paths must call
  `CrashJournal::discard()`; one that does not makes the discarded edits come back on the next open (annoying,
  but not a loss).
- **Only named documents.** An untitled document has no path to key a journal by; `appSuspending()` already
  saves a modified untitled one as "Untitled - recovered".

## Tests

`ScribbleTest::crashJournalTest()`, on an `.svgz`: a saved three page document, then a stroke, the middle page
deleted and a new page with ink; the journal is written (the untouched page stays unloaded, the file is not
touched, two snapshots), written again unchanged (no snapshot rewritten) and after one more stroke (only that
page's snapshot replaced). The document is then dropped without a save (a kill) and reopened: the edits are back,
modified, with every undo step; undoing them all gives the saved document - deleted page included - unmodified,
and redo comes back. A second kill loses nothing; a full save removes the journal and the file then has the
edits; an undo back to the saved state removes the journal; Discard removes it; a file appended to by another
program does not get the journal replayed onto it, which is kept aside. Then the timing above.

Against the code before the journal (no replay) the reopened document would be the saved one, so "the
reopened document has the edits...", "is modified", "the undo history comes back" and "a second kill loses
nothing" must fail. **Neither this nor a pass has been run yet**, nor the end-to-end check (agent display, a
stroke, wait 3 s, `kill -9` of the app, relaunch: the stroke is there and Ctrl+Z removes it).
