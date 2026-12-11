#include "crashjournal.h"
#include <chrono>
#include <set>
#include <sstream>
#include "atomicfile.h"
#include "document.h"
#include "scribbledoc.h"
#include "scribbleconfig.h"
#include "undopersist.h"
#include "basics.h"
#include "usvg/svgparser.h"

// docs/agent/crash-journal.md has the design, the format and the traps; read it before changing this.

double CrashJournal::lastWriteMs = 0;
size_t CrashJournal::lastWriteBytes = 0;

static const char* MANIFEST_NAME = "manifest.xml";
// a journal (or one set aside because it no longer matched its file) older than this is removed
static constexpr Timestamp MAX_AGE_SECS = 60*24*3600;

static bool journalEnabled(ScribbleDoc* sd)
{
  return UndoPersist::enabled && !UndoPersist::dir.empty() && sd->document && sd->history
      && sd->scribbleMode && sd->fileName()[0] && sd->cfg->Bool("crashJournal", true);
}

static uint64_t mixHash(uint64_t hash, uint64_t value)
{
  hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
  return hash;
}

// Changes when anything a save would write changes: every page's revision is bumped by each change the
//  undo system records (undo and redo included) and never goes back, the document's own dirtyCount covers
//  the edits that are not page content (layer table, theme, tags), and the history position catches an
//  undo followed by a different edit.
uint64_t CrashJournal::stamp(ScribbleDoc* sd)
{
  Document* document = sd->document;
  uint64_t hash = mixHash(0, document->numPages());
  for(Page* page : document->pages) {
    hash = mixHash(hash, page->uid);
    hash = mixHash(hash, page->revision);
    hash = mixHash(hash, uint64_t(int64_t(page->dirtyCount)));
  }
  hash = mixHash(hash, uint64_t(int64_t(document->dirtyCount)));
  hash = mixHash(hash, sd->history->histPos());
  hash = mixHash(hash, sd->history->undoSteps());
  hash = mixHash(hash, sd->history->redoSteps());
  return hash;
}

std::string CrashJournal::journalDir(const std::string& docPath)
{
  if(UndoPersist::dir.empty() || docPath.empty())
    return "";
  return FSPath(UndoPersist::dir).childPath(fstring("%016llx.journal/",
      (unsigned long long)UndoPersist::keyHash(UndoPersist::docKey(docPath))));
}

static void removeJournalDir(const std::string& dirPath)
{
  if(!dirPath.empty() && FSPath(dirPath).exists())
    removeDir(FSPath(dirPath));
}

// a journal that cannot be applied any more (its file was changed by something else, or it does not read)
//  is the user's work all the same: it is moved aside, not deleted, and goes with the age cleanup
static void setAside(const std::string& dirPath, const char* why)
{
  std::string aside = FSPath(dirPath).filePath() + fstring(".unused-%lld/", (long long)mSecSinceEpoch());
  PLATFORM_LOG("Crash journal %s not replayed (%s); kept as %s\n", dirPath.c_str(), why, aside.c_str());
  if(!moveFile(FSPath(dirPath), FSPath(aside)))
    removeJournalDir(dirPath);
}

void CrashJournal::tick(ScribbleDoc* sd, int64_t nowMs)
{
  if(!journalEnabled(sd))
    return;
  JournalState& state = sd->journal;
  uint64_t current = stamp(sd);
  if(current != state.seenStamp) {
    state.seenStamp = current;
    state.changedAtMs = nowMs;
  }
  if(current == state.writtenStamp || nowMs - state.changedAtMs < WRITE_DELAY_MS)
    return;
  // never in the middle of a stroke or any other action: what is half done is not a state to come back to
  if(sd->getActiveMode() != MODE_NONE)
    return;
  write(sd);
}

bool CrashJournal::flush(ScribbleDoc* sd)
{
  if(!journalEnabled(sd) || stamp(sd) == sd->journal.writtenStamp)
    return true;
  return write(sd);
}

bool CrashJournal::write(ScribbleDoc* sd)
{
  if(!journalEnabled(sd))
    return false;
  auto startTime = std::chrono::steady_clock::now();
  JournalState& state = sd->journal;
  Document* document = sd->document;
  std::string docPath = sd->fileName();
  uint64_t current = stamp(sd);
  std::string dirPath = journalDir(docPath);
  if(!sd->isModified()) {
    // undone back to the saved state: the file is the document again
    if(state.written || FSPath(dirPath).exists())
      removeJournalDir(dirPath);
    state.written = false;
    state.snapshots.clear();
    state.writtenStamp = current;
    return true;
  }
  if(state.baseFingerprint.empty())
    state.baseFingerprint = UndoPersist::fingerprint(docPath);
  if(state.baseFingerprint.empty())
    return false;  // there is no file yet to be the base (it is saved in full first)
  const std::string fingerprint = state.baseFingerprint;

  // the history first: inside an action it is not in a state to write, and then neither is anything else
  std::string historyText;
  UndoPersist::HistoryResult historyResult =
      UndoPersist::writeHistory(sd, [&fingerprint]() { return fingerprint; }, historyText);
  if(historyResult == UndoPersist::HISTORY_BUSY)
    return false;

  if(!createPath(FSPath(dirPath))) {
    PLATFORM_LOG("Cannot create crash journal folder %s\n", dirPath.c_str());
    return false;
  }
  static const long long runId = mSecSinceEpoch();
  size_t bytesWritten = 0;
  pugi::xml_document manifest;
  pugi::xml_node header = manifest.append_child("journal");
  header.append_attribute("version") = FORMAT_VERSION;
  header.append_attribute("doc") = UndoPersist::docKey(docPath).c_str();
  header.append_attribute("fingerprint") = fingerprint.c_str();
  header.append_attribute("basepages") = state.basePageCount;
  header.append_attribute("docdirty") = document->dirtyCount;
  pugi::xml_node pagesNode = manifest.append_child("pages");
  std::map<unsigned int, JournalState::Snapshot> keptSnapshots;
  for(Page* page : document->pages) {
    pugi::xml_node pageNode = pagesNode.append_child("p");
    auto base = state.basePageIndex.find(page->uid);
    if(base != state.basePageIndex.end() && page->dirtyCount == 0) {
      pageNode.append_attribute("base") = base->second;
      continue;
    }
    // a changed (or new) page: its snapshot, written once per revision of the page
    auto known = state.snapshots.find(page->uid);
    std::string fileName;
    if(known != state.snapshots.end() && known->second.revision == page->revision
        && FSPath(dirPath, known->second.fileName).exists())
      fileName = known->second.fileName;
    else {
      MemStream pageSvg;
      if(!page->saveSVG(pageSvg)) {
        PLATFORM_LOG("Crash journal: page %d could not be written\n", page->getPageNum());
        return false;
      }
      fileName = fstring("p%u-%u-%llx.svg", page->uid, page->revision, runId);
      if(!AtomicFileStream::writeFile(FSPath(dirPath, fileName).c_str(), pageSvg.data(), pageSvg.size())) {
        PLATFORM_LOG("Crash journal: writing %s failed\n", fileName.c_str());
        return false;
      }
      bytesWritten += pageSvg.size();
    }
    keptSnapshots[page->uid] = {page->revision, fileName};
    pageNode.append_attribute("file") = fileName.c_str();
    pageNode.append_attribute("dirty") = page->dirtyCount;
  }
  // the document's config (layer table, theme, tags ...) and where the user was
  if(sd->activeArea) {
    DocPosition docpos = sd->activeArea->getPos();
    sd->cfg->set("pageNum", docpos.pagenum);
    sd->cfg->set("xOffset", docpos.pos.x);
    sd->cfg->set("yOffset", docpos.pos.y);
  }
  sd->cfg->saveConfig(manifest.append_child("config"));

  std::ostringstream text;
  for(pugi::xml_node node : manifest.children()) {
    node.print(text, "", pugi::format_raw);
    text << "\n";
  }
  if(historyResult == UndoPersist::HISTORY_WRITTEN)
    text << historyText;
  std::string manifestText = text.str();
  // the manifest last, atomically: until it is renamed into place the previous one (and the snapshots it
  //  names, none of which is removed before this) is the journal
  if(!AtomicFileStream::writeFile(FSPath(dirPath, MANIFEST_NAME).c_str(), manifestText)) {
    PLATFORM_LOG("Crash journal: writing the manifest of %s failed\n", dirPath.c_str());
    return false;
  }
  bytesWritten += manifestText.size();
  // snapshots the new manifest does not name (older revisions, pages since deleted or saved), and temp
  //  files a kill left behind
  std::set<std::string> referenced;
  for(auto& entry : keptSnapshots)
    referenced.insert(entry.second.fileName);
  for(const std::string& name : lsDirectory(FSPath(dirPath))) {
    if(name != MANIFEST_NAME && !referenced.count(name))
      removeFile(FSPath(dirPath, name).path);
  }
  state.snapshots = std::move(keptSnapshots);
  state.journalPath = docPath;
  state.written = true;
  state.writtenStamp = current;
  lastWriteMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - startTime).count();
  lastWriteBytes = bytesWritten;
  cleanup();
  return true;
}

bool CrashJournal::replay(ScribbleDoc* sd)
{
  if(!journalEnabled(sd))
    return false;
  std::string docPath = sd->fileName();
  std::string dirPath = journalDir(docPath);
  std::string manifestPath = FSPath(dirPath, MANIFEST_NAME).path;
  if(dirPath.empty() || !FSPath(manifestPath).exists())
    return false;
  Document* document = sd->document;

  std::string text;
  {
    FileStream file(manifestPath.c_str(), "rb");
    if(!file.is_open())
      return false;
    text.resize(file.size());
    text.resize(file.read(&text[0], text.size()));
  }
  pugi::xml_document xml;
  bool parsed = xml.load_buffer(text.data(), text.size(), pugi::parse_default | pugi::parse_fragment);
  pugi::xml_node header = xml.child("journal");
  std::string fingerprint = UndoPersist::fingerprint(docPath);
  if(!parsed || !header || header.attribute("version").as_int() != FORMAT_VERSION) {
    setAside(dirPath, "unreadable");
    return false;
  }
  if(header.attribute("fingerprint").as_string() != fingerprint
      || header.attribute("basepages").as_int() != document->numPages()) {
    // written against another version of the file: saved since by something that did not remove it, or
    //  changed by another device or program - its pages cannot be put together with this file's
    setAside(dirPath, "the file has changed since");
    return false;
  }

  // the page list: unchanged pages from the file, by their index in it; changed ones from their snapshots
  std::vector<Page*> basePages = document->pages;
  std::vector<bool> used(basePages.size(), false);
  std::vector<Page*> newPages;
  std::vector<Page*> created;
  std::map<unsigned int, JournalState::Snapshot> snapshots;
  bool ok = true;
  for(pugi::xml_node pageNode : xml.child("pages").children("p")) {
    pugi::xml_attribute baseAttr = pageNode.attribute("base");
    if(baseAttr) {
      int index = baseAttr.as_int(-1);
      if(index < 0 || index >= int(basePages.size()) || used[index]) { ok = false; break; }
      used[index] = true;
      newPages.push_back(basePages[index]);
      continue;
    }
    std::string fileName = pageNode.attribute("file").as_string();
    if(fileName.empty() || fileName.find('/') != std::string::npos) { ok = false; break; }
    Page* page = new Page();
    page->document = document;
    SvgDocument* pageSvg = SvgParser().parseFile(FSPath(dirPath, fileName).c_str());
    if(!pageSvg || !page->loadSVG(pageSvg)) {
      delete page;
      ok = false;
      break;
    }
    page->loadStatus = Page::LOAD_OK;
    // what it was in the session, so undo reaches the saved state exactly where it did there
    page->dirtyCount = pageNode.attribute("dirty").as_int(1);
    created.push_back(page);
    newPages.push_back(page);
    snapshots[page->uid] = {page->revision, fileName};
  }
  if(!ok || newPages.empty()) {
    for(Page* page : created)
      delete page;
    setAside(dirPath, "a page does not load");
    return false;
  }

  // pages of the file not in the list were deleted in the session; the history keeps its own copy of any
  //  it can bring back
  for(size_t ii = 0; ii < basePages.size(); ++ii) {
    if(!used[ii])
      delete basePages[ii];
  }
  document->pages = newPages;
  document->dirtyCount = header.attribute("docdirty").as_int(0);
  sd->cfg->loadConfig(xml.child("config"));

  JournalState& state = sd->journal;
  state = JournalState();
  state.baseFingerprint = fingerprint;
  state.basePageCount = int(basePages.size());
  for(size_t ii = 0; ii < basePages.size(); ++ii) {
    if(used[ii])
      state.basePageIndex[basePages[ii]->uid] = int(ii);
  }
  state.snapshots = std::move(snapshots);
  state.journalPath = docPath;
  state.written = true;

  int steps = 0;
  if(!sd->scribbleSync && xml.child("undohistory")) {
    steps = UndoPersist::restoreHistory(sd, xml);
    if(steps < 0)
      PLATFORM_LOG("Crash journal of %s: its undo history does not apply; the edits are recovered without it\n",
          docPath.c_str());
  }
  // a document that is not modified now would mean the journal held nothing; keep it modified regardless,
  //  so the recovered state is saved
  if(!document->isModified())
    document->dirtyCount = std::max(document->dirtyCount, 1);
  state.writtenStamp = state.seenStamp = stamp(sd);
  PLATFORM_LOG("Recovered unsaved changes to %s from the crash journal (%d pages, %d undo steps)\n",
      docPath.c_str(), document->numPages(), std::max(steps, 0));
  return true;
}

void CrashJournal::documentSaved(ScribbleDoc* sd)
{
  JournalState& state = sd->journal;
  std::string docPath = sd->document && sd->fileName()[0] ? sd->fileName() : "";
  if(UndoPersist::enabled) {
    if(!state.journalPath.empty() && state.journalPath != docPath)
      removeJournalDir(journalDir(state.journalPath));
    removeJournalDir(journalDir(docPath));
  }
  resetBase(sd);
}

void CrashJournal::documentOpened(ScribbleDoc* sd)
{
  resetBase(sd);
}

void CrashJournal::resetBase(ScribbleDoc* sd)
{
  JournalState& state = sd->journal;
  state = JournalState();
  std::string docPath = sd->document && sd->fileName()[0] ? sd->fileName() : "";
  if(docPath.empty())
    return;
  state.journalPath = docPath;
  state.baseFingerprint = UndoPersist::fingerprint(docPath);
  state.basePageCount = int(sd->document->pages.size());
  for(size_t ii = 0; ii < sd->document->pages.size(); ++ii)
    state.basePageIndex[sd->document->pages[ii]->uid] = int(ii);
  if(sd->history)
    state.writtenStamp = state.seenStamp = stamp(sd);
}

void CrashJournal::discard(ScribbleDoc* sd)
{
  JournalState& state = sd->journal;
  if(UndoPersist::enabled) {
    if(!state.journalPath.empty())
      removeJournalDir(journalDir(state.journalPath));
    if(sd->document && sd->fileName()[0])
      removeJournalDir(journalDir(sd->fileName()));
  }
  state = JournalState();
}

void CrashJournal::documentMoved(const std::string& from, const std::string& to)
{
  std::string source = journalDir(from), dest = journalDir(to);
  if(source.empty() || dest.empty() || source == dest)
    return;
  removeJournalDir(dest);
  if(FSPath(source).exists())
    moveFile(FSPath(FSPath(source).filePath()), FSPath(FSPath(dest).filePath()));
}

void CrashJournal::documentDeleted(const std::string& path)
{
  removeJournalDir(journalDir(path));
}

// at most once a run: journals (and set-aside ones) whose manifest was not written for MAX_AGE_SECS.  Never
//  by size - a journal is unsaved work, unlike the undo sidecars UndoPersist::cleanup() trims
void CrashJournal::cleanup()
{
  static bool cleaned = false;
  if(cleaned || UndoPersist::dir.empty())
    return;
  cleaned = true;
  Timestamp now = mSecSinceEpoch()/1000;
  for(const std::string& name : lsDirectory(FSPath(UndoPersist::dir))) {
    if(name.find(".journal") == std::string::npos)
      continue;
    FSPath journal = FSPath(UndoPersist::dir).child(name);
    if(!isDirectory(journal.c_str()))
      continue;
    std::string dirPath = journal.filePath() + "/";
    FSPath manifest(dirPath, MANIFEST_NAME);
    Timestamp mtime = manifest.exists() ? getFileMTime(manifest) : getFileMTime(FSPath(journal.filePath()));
    if(now - mtime > MAX_AGE_SECS)
      removeDir(FSPath(dirPath));
  }
}
