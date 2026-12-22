#pragma once

#include <string>

class Document;

// Remembers across sessions what the layout of a notebook with collapsed page ends needs to know about pages
//  that are not loaded (Page::contentExtent()), so opening it needs no page loaded to be measured and
//  scrolling never changes the layout.  docs/agent/paper.md, "Page extents cache".
// A small sidecar beside the undo history (same folder, same path key and file fingerprint, same rules for
//  renames, deletes and cleanup), never in the document.  It holds measurements, not collapsed heights, so
//  a different growExtraLines needs no new cache.  Anything that does not check out - another version of
//  the file, a damaged or missing sidecar - means no cache: the pages are measured again.
class PageExtentCache
{
public:
  // right after a document is loaded, before anything edits or reorders its pages
  static void load(Document* document);
  // Writes what is known if the document is as it is in the file, else does nothing: `justSaved` takes a new
  //  fingerprint of the file, otherwise the one from when it was opened (or last saved) is used, so what was
  //  measured is never attached to a file someone else has changed since
  static bool save(Document* document, bool justSaved);

  static std::string sidecarPath(const std::string& docPath);
  static constexpr int FORMAT_VERSION = 1;
  static constexpr const char* EXTENSION = "extents";
};
