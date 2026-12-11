#pragma once

#include <cstdint>
#include <map>
#include <string>

class ScribbleDoc;

// Crash journal (docs/agent/crash-journal.md): unsaved edits of a document, written a few seconds after
//  each change so a crash or a kill (iOS ending a backgrounded app, a power cut) loses at most those few
//  seconds.  Only what changed since the last full save is written: every page that differs from the file
//  as a page snapshot of its own (written once per revision of that page), and a small manifest - the page
//  order (unchanged pages by their index in the file), the document's config and its undo history, in the
//  undo sidecar's format (undo-persistence.md).  Opening the file again replays it: unchanged pages come
//  from the file, changed ones from their snapshots, and the undo history is restored on top, so the
//  delete that was just made can still be undone.  A full save removes it.
//
// Lives beside the undo sidecars: UndoPersist::dir + "<key hash>.journal/", keyed like them by the
//  document's path and tied to the exact file it was written against by the same fingerprint.

// what one document's journal knows about the file and what it has written; one per ScribbleDoc
struct JournalState
{
  // the file as last opened or saved: its fingerprint, and the page uid -> index of every page in it.  A page
  //  with dirtyCount 0 whose uid is here is that page of the file, unchanged
  std::string baseFingerprint;
  std::map<unsigned int, int> basePageIndex;
  int basePageCount = 0;
  // page snapshots already in the journal folder: page uid -> {revision, file name}
  struct Snapshot { unsigned int revision; std::string fileName; };
  std::map<unsigned int, Snapshot> snapshots;
  // the path the journal was written for (a Save As moves the document away from it)
  std::string journalPath;
  // change detection: stamp of the document when last looked at / last written, and when it last changed
  uint64_t seenStamp = 0;
  uint64_t writtenStamp = 0;
  int64_t changedAtMs = 0;
  bool written = false;
  unsigned int failuresSeen = 0;  // the worker's failure count when last looked at
};

class CrashJournal
{
public:
  // how long the document must be left alone after a change before it is journaled
  static constexpr int WRITE_DELAY_MS = 2000;

  // called about once a second for every loaded document: writes the journal once a change has rested for
  //  WRITE_DELAY_MS with no stroke or other action in progress; removes it when the document is back to
  //  the saved state (undone to it)
  static void tick(ScribbleDoc* sd, int64_t nowMs);
  // write now if anything changed since the last write (app going to the background, about to quit)
  static bool flush(ScribbleDoc* sd);
  // write unconditionally (if there is anything unsaved); false on failure
  static bool write(ScribbleDoc* sd);

  // the document was opened: replay a journal written against exactly this file.  Called by
  //  ScribbleDoc::openDocument() after the file is loaded; true if one was replayed (the undo history is
  //  then restored from the journal, and the sidecar must not be applied on top)
  static bool replay(ScribbleDoc* sd, bool loadedCleanly);
  // the document was opened and no journal replayed: the file as loaded is the base
  static void documentOpened(ScribbleDoc* sd);
  // the document was saved to its file: the file is the new base, and any journal for it - or for the path
  //  it was saved away from - is obsolete
  static void documentSaved(ScribbleDoc* sd);
  // the user chose to discard the document's unsaved changes
  static void discard(ScribbleDoc* sd);
  // the library renamed, moved or deleted a document (called from UndoPersist's hooks of the same name)
  static void documentMoved(const std::string& from, const std::string& to);
  static void documentDeleted(const std::string& path);

  // exposed for tests
  static std::string journalDir(const std::string& docPath);
  static constexpr int FORMAT_VERSION = 1;
  // the files are written by a worker thread (crashjournal.cpp, JournalWorker); this waits until it is idle
  static void waitForWrites();
  // timing of the last write, for measurements (the test logs them): the UI thread's part (serializing),
  //  the bytes, and the worker's part (writing, fsync, rename)
  static double lastWriteMs;
  static size_t lastWriteBytes;
  static double lastFlushMs();

private:
  static uint64_t stamp(ScribbleDoc* sd);
  static void resetBase(ScribbleDoc* sd);
  static void cleanup();
};
