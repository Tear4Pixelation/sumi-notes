#include "pageextents.h"
#include <cmath>
#include <cstring>
#include <sstream>
#include "atomicfile.h"
#include "document.h"
#include "undopersist.h"

// Text, one line per known page: "<index in file> <image background> <height> <bottom> <y ruling>".  The
//  numbers are the bits of the double in hex: exact, and independent of the locale's decimal separator (Qt
//  sets the user's locale).  The last line is a hash of everything before it, against a damaged file.
static std::string doubleBits(double value)
{
  uint64_t bits = 0;
  memcpy(&bits, &value, sizeof(bits));
  return fstring("%016llx", (unsigned long long)bits);
}

static double doubleFromBits(const std::string& text)
{
  uint64_t bits = strtoull(text.c_str(), NULL, 16);
  double value = 0;
  memcpy(&value, &bits, sizeof(value));
  return value;
}

static std::string checkLine(const std::string& text)
{
  return fstring("end %016llx\n", (unsigned long long)UndoPersist::keyHash(text));
}

std::string PageExtentCache::sidecarPath(const std::string& docPath)
{
  if(UndoPersist::dir.empty() || docPath.empty())
    return "";
  return FSPath(UndoPersist::dir).childPath(fstring("%016llx.%s",
      (unsigned long long)UndoPersist::keyHash(UndoPersist::docKey(docPath)), EXTENSION));
}

// Only .svgz: its pages load one at a time from this one file, which the fingerprint covers.  An .html
//  loads every page when opened (nothing to remember), and one that keeps its pages in separate files is
//  not covered by the fingerprint of its index
static bool cacheable(const Document* document)
{
  return UndoPersist::enabled && !UndoPersist::dir.empty() && !document->blockInfo.empty()
      && document->fileName()[0];
}

void PageExtentCache::load(Document* document)
{
  if(!cacheable(document))
    return;
  std::string docPath = document->fileName();
  document->fileFingerprint = UndoPersist::fingerprint(docPath);
  std::string sidecar = sidecarPath(docPath);
  if(document->fileFingerprint.empty() || !FSPath(sidecar).exists())
    return;
  std::string text;
  {
    FileStream file(sidecar.c_str(), "rb");
    if(!file.is_open())
      return;
    text.resize(file.size());
    text.resize(file.read(&text[0], text.size()));
  }
  auto discard = [&]() {
    PLATFORM_LOG("Saved page extents for %s do not match the file; discarded\n", docPath.c_str());
    removeFile(sidecar);
  };
  size_t endLine = text.rfind("end ");
  if(endLine == std::string::npos || text.substr(endLine) != checkLine(text.substr(0, endLine)))
    return discard();
  std::istringstream lines(text.substr(0, endLine));
  std::string line;
  if(!std::getline(lines, line) || line != fstring("pageextents %d", FORMAT_VERSION))
    return discard();
  if(!std::getline(lines, line) || line != document->fileFingerprint)
    return discard();
  int pageCount = -1;
  unsigned int layersKey = 0;
  if(!std::getline(lines, line) || sscanf(line.c_str(), "%d %u", &pageCount, &layersKey) != 2
      || pageCount != document->numPages())
    return discard();
  while(std::getline(lines, line)) {
    std::istringstream fields(line);
    int pageIndex = -1, imageBackground = 0;
    std::string height, bottom, yRuling;
    if(!(fields >> pageIndex >> imageBackground >> height >> bottom >> yRuling))
      continue;
    if(pageIndex < 0 || pageIndex >= pageCount)
      continue;
    Page* page = document->pages[pageIndex];
    PageExtent extent;
    extent.known = true;
    extent.fromCache = true;
    extent.revision = page->revision;
    extent.layersKey = layersKey;
    extent.bottom = doubleFromBits(bottom);
    extent.yRuling = doubleFromBits(yRuling);
    extent.imageBackground = imageBackground != 0;
    // the height is only a check that this is the page that was measured
    if(page->loadStatus != Page::NOT_LOADED || !std::isfinite(extent.bottom) || !std::isfinite(extent.yRuling)
        || extent.yRuling < 0 || !(std::abs(doubleFromBits(height) - page->props.height) < 0.5))
      continue;
    page->extent = extent;
    document->extentsUsed = true;
  }
}

bool PageExtentCache::save(Document* document, bool justSaved)
{
  if(!cacheable(document) || !document->extentsUsed || document->isModified())
    return false;
  std::string docPath = document->fileName();
  if(justSaved)
    document->fileFingerprint = UndoPersist::fingerprint(docPath);
  if(document->fileFingerprint.empty())
    return false;
  std::string text = fstring("pageextents %d\n", FORMAT_VERSION) + document->fileFingerprint + "\n"
      + fstring("%d %u\n", document->numPages(), document->hiddenLayersKey());
  int known = 0;
  for(int ii = 0; ii < document->numPages(); ++ii) {
    Page* page = document->pages[ii];
    const PageExtent* extent = page->contentExtent();
    if(!extent)
      continue;
    text += fstring("%d %d ", ii, int(extent->imageBackground)) + doubleBits(page->props.height) + " "
        + doubleBits(extent->bottom) + " " + doubleBits(extent->yRuling) + "\n";
    ++known;
  }
  document->extentsUnsaved = false;
  if(known == 0 || !createPath(FSPath(UndoPersist::dir)))
    return false;
  text += checkLine(text);
  bool ok = AtomicFileStream::writeFile(sidecarPath(docPath).c_str(), text);
  if(!ok)
    PLATFORM_LOG("Writing page extents for %s failed\n", docPath.c_str());
  return ok;
}
