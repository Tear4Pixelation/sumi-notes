//#include <fstream>
#include <stdio.h>
#include <string>
//#include <sstream>
#include <algorithm>
#include "usvg/svgparser.h"
#include "ulib/threadutil.h"
#include "document.h"
#include "atomicfile.h"
#include "basics.h"

// Document structure and navigation:
// document is a ordered set of pages, each of which may have different sizes, rulings, etc.
// File formats supported:
// - html + separate svg per page (<name>_page001.svg, etc.)
// - single file svgz w/ full flush before each page to allow independent decompression; directory w/ page
//  block offsets, sizes, and CRCs in gzip header extra data (see block gzip description in miniz_gzip.h)
// - single file html or svg (to support manually unzipped svgz)

// Why split a document into pages instead of having a single continuous canvas?
// - support different rulings
// - support different page widths (esp. given our reflow feature)
// - it is natural to start a new topic on a new page
// - backend: faster and simpler drawing code; one file per page

static const char* HTML_SKELETON =
"<!DOCTYPE html PUBLIC '-//W3C//DTD XHTML 1.0 Strict//EN'\n"
"  'http://www.w3.org/TR/xhtml1/DTD/xhtml1-strict.dtd'>\n"
"<html xmlns='http://www.w3.org/1999/xhtml'>\n"
"<head> <title>Handwritten Document</title> </head>\n"
" <body>\n"
" </body>\n"
"</html>\n";

// these apply to .svg and .svgz formats
static const char* SVGZ_HEADER =
R"(<svg id="write-document" xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink">
<rect id="write-doc-background" width="100%" height="100%" fill="#808080"/>
)";

// Inkscape, e.g., doesn't like width,height=100% on rect
static const char* SVGZ_CSS =
R"(
<style type="text/css"><![CDATA[
  #write-document, #write-doc-background { width: %.0fpx;  height: %.0fpx; }
]]></style>
)";

static const int SVGZ_BORDER = 10;
size_t Document::memoryLimit = 0;

// Page tags (docs/agent/page-tags.md): a thumbnail for each tagged page, beside the document's own, so
//  the document browser can show the page without opening the file.  Keyed by page index, which is fine
//  for a snapshot written from the pages as they are now.  Pages with no tags write nothing.
static void writePageThumbs(IOStream* strm, const std::vector<Page*>& pages, bool html)
{
  for(size_t ii = 0; ii < pages.size(); ++ii) {
    const Page* page = pages[ii];
    if(page->pageTagIds.empty() || page->pageTagThumb.empty())
      continue;
    if(html)
      *strm << "  <img id='pagethumb-" << fstring("%d", int(ii)).c_str()
            << "' style='display:none;' src='data:image/png;base64," << page->pageTagThumb.c_str() << "'/>\n";
    else
      *strm << "<image id=\"pagethumb-" << fstring("%d", int(ii)).c_str()
            << "\" xlink:href=\"data:image/png;base64," << page->pageTagThumb.c_str() << "\"/>\n";
  }
}

Document::Document()
{
  history = new UndoHistory;
  xmldoc.load(HTML_SKELETON, pugi::parse_default | pugi::parse_doctype);
}

Document::~Document()
{
  // undo item discard() accesses page->dirtyCount, so history must be deleted before pages
  // order of member destruction is well defined, so we could rely on that, but I'd rather be explicit
  delete history;
  history = NULL;
  for(Page* page : pages)
    delete page;
}

int Document::insertPage(Page* p, int where)
{
  p->document = this;
  if(where >= 0 && where < (int)pages.size()) {
    // if e.g. we insert a new page after page 1 when other pages haven't been loaded, when document is saved,
    //  new page 2 will overwrite old page 2 before it is loaded and saved and all subsequent pages will be
    //  copies of new page 2.
    if(!blockInfo.empty() || ensurePagesLoaded())
      pages.insert(pages.begin() + where, p);
  }
  else {
    pages.push_back(p);
    where = pages.size() - 1;
  }
  if(history->undoable())
    history->addItem(new PageAddedItem(p, where, this));
  return where;
}

// if delstrokes is true, we first delete all elements from the page - this greatly simplifies SWB
Page* Document::deletePage(int where)  //, bool delstrokes)
{
  if(where < 0 || where >= (int)pages.size())
    return NULL;
  Page* page = *(pages.begin() + where);
  // this is to handle case of replace page (delete, add new), save, then undo replacement
  page->ensureLoaded(false);  // shouldn't be necessary
  page->fileName.clear();
  page->blockIdx = -1;

  //if(delstrokes)
  //  page->removeAll();
  if(history->undoable())
    history->addItem(new PageDeletedItem(page, where, this));
  pages.erase(pages.begin() + where);
  return page;
}

int Document::pageNumForElement(const Element* s) const
{
  SvgDocument* doc = s->node->rootDocument();
  if(doc) {
    for(size_t ii = 0; ii < pages.size(); ++ii) {
      if(pages[ii]->svgDoc.get() == doc)
        return ii;
    }
  }
  return -1;
}

Page* Document::pageForElement(const Element* s) const
{
  int n = pageNumForElement(s);
  return n >= 0 ? pages[n] : NULL;
}

void Document::applyLayerState()
{
  // pages written while a layer is hidden carry display="none", so saveBgz() stops copying blocks
  for(const LayerInfo& layer : layers.layers)
    layersEverHidden = layersEverHidden || layer.hidden;
  // deliberately only the loaded pages - a page that has never been loaded gets its layer state
  //  from Page::loadSVG(), and loading the whole document to hide a layer is exactly the cost
  //  Document::outline() documents as a known gap for the same reason
  for(Page* page : pages)
    page->applyLayerState();
}

bool Document::ensurePagesLoaded()
{
  bool ok = true;
  for(Page* page : pages)
    ok = page->ensureLoaded(false) && ok;
  return ok;
}

// save() takes ownership of outstrm iff it returns true.  Saving a file is atomic (atomicfile.h,
//  docs/agent/document-library.md "Atomic save"): with no outstrm - the document's own file - the save goes to
//  a temp file that is renamed over the file, and a caller's AtomicFileStream is committed the same way.  A
//  failed save removes the temp file, leaves the old file as it was, and puts back the block index that
//  describes it, so unloaded pages still load from it.
bool Document::save(IOStream* outstrm, const char* thumb, saveflags_t flags)
{
  IOStream* target = outstrm ? outstrm : blockStream.get();
  if(!target)
    return false;
  std::unique_ptr<AtomicFileStream> ownStream;
  if(target == blockStream.get() && !(flags & SAVE_IN_PLACE) && target->type() == IOStream::FILESTREAM
      && target->name()[0]) {
    ownStream.reset(new AtomicFileStream(target->name()));
    if(ownStream->is_open())
      target = ownStream.get();
    else {
      // no temp file can be made beside it (or it is read-only): in place, which fails or works as it always did
      PLATFORM_LOG("Saving %s in place\n", target->name());
      ownStream.reset();
    }
  }
  AtomicFileStream* atomic = AtomicFileStream::find(target);
  std::vector<bgz_block_info_t> oldBlockInfo;
  std::vector<int> oldBlockIdx, oldDirtyCount;
  if(atomic) {
    oldBlockInfo = blockInfo;
    for(Page* p : pages) {
      oldBlockIdx.push_back(p->blockIdx);
      oldDirtyCount.push_back(p->dirtyCount);
    }
  }
  if(saveTo(target, thumb, flags)) {
    ownStream.release();  // blockStream has it now
    return true;
  }
  if(atomic) {
    atomic->abort();
    blockInfo = oldBlockInfo;
    for(size_t ii = 0; ii < pages.size() && ii < oldBlockIdx.size(); ++ii) {
      pages[ii]->blockIdx = oldBlockIdx[ii];
      pages[ii]->dirtyCount = oldDirtyCount[ii];
    }
  }
  return false;
}

// Makes a finished atomic save the file (true for any other stream).  The open file it replaces is closed
//  first - Windows cannot replace an open file - and opened again if the replace fails.
bool Document::commitSave(IOStream* outstrm)
{
  AtomicFileStream* atomic = AtomicFileStream::find(outstrm);
  if(!atomic || atomic->isCommitted())
    return true;
  std::string reopenPath;
  if(blockStream && blockStream.get() != outstrm && (FSPath(blockStream->name()).path == FSPath(atomic->targetName).path
      || FSPath(blockStream->name()).path == FSPath(atomic->targetPath).path)) {
    reopenPath = blockStream->name();
    blockStream.reset();
  }
  if(atomic->commit())
    return true;
  if(!reopenPath.empty()) {
    FileStream* strm = new FileStream(reopenPath.c_str(), "rb+");
    if(!strm->is_open())
      strm->open("rb");
    blockStream.reset(strm);
  }
  return false;
}

bool Document::saveTo(IOStream* outstrm, const char* thumb, saveflags_t flags)
{
  FSPath fileinfo(outstrm->name()[0] ? outstrm->name() : "untitled.svgz");
  if(fileinfo.extension() == "svgz")
    return saveBgz(outstrm, thumb, flags);

  if(outstrm == blockStream.get())  // otherwise, assumed that outstrm is at beginning (ftell() == 0)
    outstrm->truncate(0);  // this will reopen in wb+ mode
  if(!outstrm->is_open())
    return false;

  bool svgtop = fileinfo.extension() == "svg";
  bool singlefile = svgtop || !((flags & SAVE_MULTIFILE) || FSPath(fileinfo.basePath() + "_page001.svg").exists());
  bool ok = true;
  PugiXMLWriter xmlWriter(*outstrm);
  pugi::xml_node body;
  std::string outstring;
  size_t pos = 0;
  if(svgtop) {
    *outstrm << SVGZ_HEADER << "<defs id=\"write-defs\">\n";
    if(thumb)
      *outstrm << "<image id='thumbnail' xlink:href='data:image/png;base64," << thumb << "'/>\n\n";
    pugi::xml_node cfgnode = getConfigNode();
    if(cfgnode)
      cfgnode.print(xmlWriter, "  ");
    // after the config, which the browser reads from a fixed-size head of the file
    writePageThumbs(outstrm, pages, false);
    *outstrm << "</defs>\n";
  }
  else {
    // set title
    xmldoc.child("html").child("head").child("title").text().set(fileinfo.baseName().c_str());
    // ensure that body is not empty
    body = xmldoc.child("html").child("body");
    pugi::xml_node pagesdiv = body.find_child_by_attribute("div", "id", "pages");
    while(pagesdiv) {
      body = pagesdiv;
      pagesdiv = pagesdiv.child("div");
    }

    pugi::xml_node stopnode = body.append_child("stopprintinghere");
    std::ostringstream outstream;
    // use .print() instead of passing format_no_declaration flag to .save()
    xmldoc.print(outstream, " ");
    body.remove_child(stopnode);
    outstring = outstream.str();
    pos = outstring.rfind("<stopprintinghere");
    outstrm->write(outstring.c_str(), pos);
    *outstrm << "\n";
    if(thumb)
      *outstrm << "  <img id='thumbnail' style='display:none;' src='data:image/png;base64," << thumb << "'/>\n\n";
    writePageThumbs(outstrm, pages, true);
  }

  // for svg(z), pages have to be manually positioned and total width and height have to be set on top-level
  //  <svg> (overflow="scroll", e.g., does not work)
  Dim totalheight = 0, maxwidth = 0;
  unsigned int pagenum = 0;
  for(; pagenum < pages.size(); ++pagenum) {
    Page* p = pages[pagenum];
    if(svgtop)
      ok = p->saveSVG(*outstrm, SVGZ_BORDER, totalheight + SVGZ_BORDER) && ok;
    else if(singlefile)
      ok = p->saveSVG(*outstrm) && ok;
    else {
      pugi::xml_node objnode = body.append_child("object");
      // Force explicit </object> closing - this is necessary because although <object ... /> is valid XHTML,
      //  it is not valid HTML and browsers actually ignore the doctype tag and instead use HTTP content
      //  type or local file extension to determine doctype - and we use .html not .xhtml extension!
      objnode.text().set("");

      // write out SVG if page is dirty, if we are saving under a new name, or if page has never been saved
      //  before (to ensure that blank pages get included); note that filenames start from 001 instead of 000
      std::string svgfile = fileinfo.basePath() + fstring("_page%03d.svg", pagenum+1);
      if(p->dirtyCount != 0 || flags & SAVE_FORCE || p->fileName != svgfile) {
        ok = p->saveSVGFile(svgfile.c_str()) && ok;
        p->fileName = svgfile;
      }
      // use relative path for link to file
      // we need to use pugixml to write filename to ensure it is properly escaped (&quot;, etc)
      objnode.append_attribute("data").set_value(FSPath(svgfile).fileName().c_str());

      objnode.append_attribute("type").set_value("image/svg+xml");
      // width and height (valid HTML attributes for <object>) allow continuous scrolling to work with delay loading
      objnode.append_attribute("width").set_value(p->props.width);
      objnode.append_attribute("height").set_value(p->props.height);
      objnode.print(xmlWriter, " ");
      body.remove_child(objnode);
    }
    if(ok)
      p->dirtyCount = 0;
      //p->autoSavedDirtyCount = Page::NOT_AUTO_SAVED;
    totalheight += p->props.height + 2*SVGZ_BORDER;
    maxwidth = std::max(maxwidth, p->props.width);
  }

  if(svgtop)
    *outstrm << "<defs>" << fstring(SVGZ_CSS, maxwidth + 2*SVGZ_BORDER, totalheight) << "</defs>\n</svg>\n";
  else
    *outstrm << (outstring.c_str() + pos + 20);  // finish writing html - skip "<stopprintinghere />"

  outstrm->flush();  //close();
  ok = ok && commitSave(outstrm);
  if(ok && outstrm != blockStream.get())
    blockStream.reset(outstrm);

  // remove any extra files, in case pages were deleted ... should we actually
  //  keep track of number of pages in loaded doc instead?
  std::string svgfile;
  do {
    // preincrement pagenum to account for filename numbers starting at 1
    svgfile = fileinfo.basePath() + fstring("_page%03d.svg", ++pagenum);
  } while(!singlefile && ok && FSPath(svgfile).exists() && removeFile(svgfile));
  // document is now clean
  if(ok)
    dirtyCount = 0;
  return ok;
}

// --- block gzip (svgz) save and load ---
// A page block is an independent raw deflate stream (miniz_go/miniz_deflate_mem start a fresh compressor
//  per block and end it with a full flush), so a block's compressed bytes are valid at any offset in the
//  file and blocks can be compressed in any order.  saveBgz() relies on both:
// - a page that is not loaded, not dirty, and would be written exactly where it was (same y, which is the
//   only thing in its block that depends on the pages before it) has its old compressed block copied
//   verbatim instead of being loaded, re-serialized and re-deflated - a partial save after editing an early
//   page used to load every later page and keep them all resident;
// - pages that are serialized are deflated on worker threads; blocks are still written in page order, so
//   the file is byte-identical to a sequential save.
// The copy is only made when re-serializing the page could not give different bytes - see canCopyBlock().

// text XmlStreamWriter produces for Page::saveSVG's x and y: a float attribute, printed as an int if it is
//  one, otherwise with 3 decimals (XmlStreamWriter::writeAttribute(const char*, double))
static std::string svgzCoordStr(Dim val)
{
  double dval = float(val);
  char buff[64];
  int len = int(dval) == dval ? intToStr(buff, int(dval)) : realToStr(buff, dval, 3);
  buff[len] = '\0';
  return buff;
}

// attributes of a start tag written by XmlStreamWriter: ` name="value"` pairs, values with no raw '"'
static bool startTagAttr(const std::string& tag, const char* name, std::string* value)
{
  size_t pos = tag.find_first_of(" />");
  while(pos < tag.size() && tag[pos] == ' ') {
    size_t eq = tag.find('=', pos);
    if(eq == std::string::npos || eq + 1 >= tag.size() || tag[eq + 1] != '"') return false;
    size_t end = tag.find('"', eq + 2);
    if(end == std::string::npos) return false;
    if(tag.compare(pos + 1, eq - pos - 1, name) == 0) {
      *value = tag.substr(eq + 2, end - eq - 2);
      return true;
    }
    pos = end + 1;
  }
  return false;
}

// Deflate level for one page block: level 2 (the default compressLevel) drops to 1 when the block is mostly
//  base64 image data.  That is already-compressed PNG/JPEG bytes in a 64-letter alphabet: deflate's string
//  matching finds next to nothing in it at any level, and what it gains (about 25%) comes from Huffman
//  coding, which level 1 does just as well.  Measured on image pages: level 1 ~4x faster (534 vs 2316 ms)
//  for ~2% more bytes (63.1% vs 61.7% of the input).  On ink, level 2 is worth its cost (27.5% vs 31.8%),
//  so a block switches only when the images are at least 3/4 of it - pages are either a PDF/scan/photo
//  background with some ink on top (>90% image) or ink with at most a small picture, so the threshold is
//  not delicate - and hold at least 64 KiB of image data, below which the time does not matter.  A page
//  without an inline image is never affected, so a stroke-only document saves byte for byte as before;
//  deflate output at any level is read by any inflater, old versions included.
static int bgzBlockLevel(int level, const char* text, size_t len)
{
  if((level & 0x0F) != 2)
    return level;  // an explicitly chosen compressLevel is respected
  static const char key[] = "data:image/";
  const size_t keylen = sizeof(key) - 1;
  const char* end = text + len;
  const char* pos = text;
  size_t imagebytes = 0;
  // memchr + memcmp rather than memmem, which MSVC lacks; the payload itself is skipped in one memchr
  while(size_t(end - pos) > keylen && (pos = (const char*)memchr(pos, 'd', end - pos - keylen))) {
    if(memcmp(pos, key, keylen) != 0) { ++pos; continue; }
    const char* attrend = (const char*)memchr(pos, '"', end - pos);
    if(!attrend) attrend = end;
    const char* comma = (const char*)memchr(pos, ',', attrend - pos);
    if(comma) imagebytes += attrend - (comma + 1);
    pos = attrend;
  }
  return imagebytes >= (64 << 10) && imagebytes >= len - len/4 ? (level & ~0x0F) | 1 : level;
}

struct BgzBlock
{
  Page* page = NULL;
  bool copied = false;  // compressed bytes taken verbatim from the old file
  bool saveok = true;
  std::vector<uint8_t> oldBytes;  // copied block (empty until written, if read again then)
  size_t oldOffset = 0, oldLen = 0;  // where the copied block is in the old file
  MemStream svg;  // serialized page, deflated into zbytes (possibly on a worker thread)
  uint8_t* zbytes = NULL;
  size_t zlen = 0;
  int nout = 0;  // uncompressed length, or < 0 on deflate error
  uint32_t ulen = 0;  // uncompressed length of a copied block
  uint32_t crc = 0;  // CRC32 of this block's uncompressed bytes alone
  std::future<void> done;

  ~BgzBlock() { free(zbytes); }
  const uint8_t* data() const { return copied ? oldBytes.data() : zbytes; }
  size_t size() const { return copied ? oldBytes.size() : zlen; }
  void compress(int level) {
    crc = 0;
    level = bgzBlockLevel(level, (const char*)svg.data(), svg.size());
    nout = miniz_deflate_mem(level, svg.data(), svg.size(), &zbytes, &zlen, &crc);
  }
};

static ThreadPool* bgzThreadPool()
{
#if PLATFORM_EMSCRIPTEN
  return NULL;  // the wasm build has no threads
#else
  // never deleted: idle workers just wait, and joining them in a static destructor at exit buys nothing
  static ThreadPool* pool = [](){
    int ncores = int(std::thread::hardware_concurrency());
    int nthreads = std::min(4, ncores - 1);
    return nthreads > 0 ? new ThreadPool(nthreads) : (ThreadPool*)NULL;
  }();
  return pool;
#endif
}

// Can page p's block in the current file be copied verbatim when it is written at y?  Only if
//  re-serializing it would produce the same bytes: it must be unloaded (so unchanged since it was read)
//  and clean, the file must hold its block, and the block must have been written at this y.  Hidden
//  layers are written into the pages as display="none", so a document that has (or had) any is always
//  re-serialized.  On success the old block is in blk, and the page has the exact size from the block's
//  <svg> tag, as loading it would have given it (a later page's y adds these heights up).
bool Document::canCopyBlock(Page* p, Dim y, BgzBlock& blk, bool keepBytes)
{
  if(p->loadStatus != Page::NOT_LOADED || p->dirtyCount != 0 || p->blockIdx < 1
      || size_t(p->blockIdx) + 1 >= blockInfo.size() || !blockStream || layersEverHidden)
    return false;
  if(std::any_of(layers.layers.begin(), layers.layers.end(), [](const LayerInfo& l){ return l.hidden; }))
    return false;
  const bgz_block_info_t* info = &blockInfo[p->blockIdx];
  if(info[1].offset <= info[0].offset || info[1].len_cum < info[0].len_cum)
    return false;
  size_t clen = info[1].offset - info[0].offset;
  blk.oldBytes.resize(clen);
  if(!blockStream->seek(info[0].offset) || blockStream->read(blk.oldBytes.data(), clen) != clen)
    return false;
  // the start tag is all we need: x, y, width, height
  uint8_t* head = NULL;
  long headlen = miniz_inflate_mem(blk.oldBytes.data(), clen, 4096, &head, 4096);
  std::string tag = headlen > 0 ? std::string((const char*)head, headlen) : std::string();
  free(head);
  size_t tagend = tag.find('>');
  if(tag.compare(0, 5, "<svg ") != 0 || tagend == std::string::npos || tag[tagend - 1] == '/')
    return false;
  tag.resize(tagend + 1);
  std::string xstr, ystr;
  if(!startTagAttr(tag, "x", &xstr) || !startTagAttr(tag, "y", &ystr)
      || xstr != svgzCoordStr(SVGZ_BORDER) || ystr != svgzCoordStr(y))
    return false;
  std::string svgtag = tag + "</svg>";
  std::unique_ptr<SvgDocument> sizedoc(SvgParser().parseString(svgtag.c_str(), int(svgtag.size())));
  if(!sizedoc || sizedoc->width().isPercent() || sizedoc->height().isPercent())
    return false;
  Dim width = sizedoc->width().px(), height = sizedoc->height().px();
  if(!(width > 0 && height > 0))
    return false;
  // the size a load would give the page (Page::loadSVG) - the footer's is rounded to whole pixels, so an
  //  A4 page (1240.157 x 1753.937) never matches it; later pages' y and the footer are computed from this
  if(width != p->props.width || height != p->props.height) {
    p->props.width = width;
    p->props.height = height;
    p->svgDoc->setWidth(width);
    p->svgDoc->setHeight(height);
  }
  blk.ulen = info[1].len_cum - info[0].len_cum;
  // crc of the block alone, from the cumulative CRCs either side of it
  blk.crc = info[1].crc32_cum ^ miniz_crc32_combine(info[0].crc32_cum, 0, blk.ulen);
  blk.copied = true;
  blk.oldOffset = info[0].offset;
  blk.oldLen = clen;
  if(!keepBytes)
    blk.oldBytes = std::vector<uint8_t>();
  return true;
}

bool Document::saveBgz(IOStream* outstrm, const char* thumb, saveflags_t flags)
{
  static size_t MAX_BLOCK_INFO_COUNT = 1024;  // MAX_BLOCK_INFO_COUNT*sizeof(bgz_block_info_t) must be < 64KB

  int level = (flags >> 24) & 0x0F;
  Dim totalheight = 0, maxwidth = 0;
  uint32_t crc_32 = MINIZ_GZ_CRC32_INIT;
  uint32_t len = 0;
  int nout = 0;

  // writing from pagenum on in place after the unchanged blocks, or else a whole new file (an atomic save is
  //  always one: it goes to a new file, not over the old)
  bool partial = (flags & SAVE_BGZ_PARTIAL) && outstrm == blockStream.get() && !blockInfo.empty();
  size_t pagenum = 0;
  if(partial) {
    // find first dirty page
    while(pagenum < pages.size() && pages[pagenum]->dirtyCount == 0 && pages[pagenum]->blockIdx == int(pagenum+1))
      ++pagenum;
  }
  Dim starty = 0;
  if(partial) {
    for(size_t ii = 0; ii < pagenum; ++ii)
      starty += pages[ii]->props.height + 2*SVGZ_BORDER;
  }

  // Every page from pagenum on is either copied from the old file or loaded (and later serialized).  All
  //  reading from the old file happens here, before anything is written: the save may overwrite it.  Pages
  //  are decided in order since a page's y depends on the (possibly just loaded) heights before it.  A save
  //  to another file (atomic saves included) reads a copied block again when it writes it, instead of
  //  holding every copied block in memory at once.
  bool keepBytes = outstrm == blockStream.get();
  std::vector<std::unique_ptr<BgzBlock>> blocks;
  std::vector<Page*> loadedForSave;
  bool loadok = true;
  Dim y = starty;
  for(size_t ii = pagenum; ii < pages.size(); ++ii) {
    Page* p = pages[ii];
    blocks.emplace_back(new BgzBlock);
    blocks.back()->page = p;
    if(!canCopyBlock(p, y, *blocks.back(), keepBytes)) {
      blocks.back()->copied = false;
      blocks.back()->oldBytes = std::vector<uint8_t>();
      if(p->loadStatus == Page::NOT_LOADED)
        loadedForSave.push_back(p);
      loadok = p->ensureLoaded(false) && loadok;
    }
    y += p->props.height + 2*SVGZ_BORDER;
  }
  if(!loadok && !(flags & SAVE_FORCE))
    return false;

  // now it is safe to close stream
  if(!(flags & SAVE_BGZ_PARTIAL) || outstrm != blockStream.get())
    blockInfo.clear();

  minigz_io_t zoutstrm(*outstrm);
  uint8_t* zbuf = NULL;
  size_t zlen = 0;
  auto writeBlock = [&](const char* text, size_t textlen, int lv) {
    zlen = 0;
    int n = miniz_deflate_mem(lv, text, textlen, &zbuf, &zlen, &crc_32);
    if(n >= 0 && outstrm->write(zbuf, zlen) != zlen)
      n = -1;
    return n;
  };

  uint32_t fileSize = blockInfo.empty() ? 0 : blockInfo.back().offset;  // excluding 8 byte gzip footer
  if(blockInfo.empty()) {  // || pagenum+1 >= blockInfo.size()  -- should never happen
    // writing entire file
    outstrm->truncate(0);
    if(!outstrm->is_open()) {
      free(zbuf);
      return false;
    }
    bgz_header(zoutstrm, MAX_BLOCK_INFO_COUNT*sizeof(bgz_block_info_t));
    blockInfo.push_back({uint32_t(outstrm->tell()), crc_32, len, 0});
    nout = writeBlock(SVGZ_HEADER, strlen(SVGZ_HEADER), level | MINIZ_GZ_NO_FINISH);
    if(nout < 0) { free(zbuf); return false; }
    len += (uint32_t)nout;
    blockInfo.push_back({uint32_t(outstrm->tell()), crc_32, len, 0});
  }
  else {
    // writing partial file starting at pagenum
    size_t blockidx = pagenum+1;
    outstrm->seek(blockInfo[blockidx].offset);
    crc_32 = blockInfo[blockidx].crc32_cum;
    len = blockInfo[blockidx].len_cum;
    blockInfo.resize(blockidx+1);
    // get SVG position for pages[pagenum]
    for(size_t ii = 0; ii < pagenum; ++ii) {
      totalheight += pages[ii]->props.height + 2*SVGZ_BORDER;
      maxwidth = std::max(maxwidth, pages[ii]->props.width);
    }
  }

  // Serialize pages here (the page tree is not thread-safe) and deflate them on the pool; write finished
  //  blocks in order.  At most a few blocks are in flight, bounding the extra memory.
  ThreadPool* pool = bgzThreadPool();
  const size_t maxInFlight = 6;
  size_t svgSizeHint = 64 << 10;
  size_t nextWrite = 0;
  bool ok = true, writeok = true;
  auto writeNext = [&]() {
    BgzBlock* blk = blocks[nextWrite++].get();
    if(!blk->copied && blk->done.valid())
      blk->done.wait();
    if(!blk->copied && blk->nout < 0)
      writeok = false;
    else if(blk->copied && blk->oldBytes.empty() && writeok) {
      blk->oldBytes.resize(blk->oldLen);
      if(!blockStream || !blockStream->seek(long(blk->oldOffset))
          || blockStream->read(blk->oldBytes.data(), blk->oldLen) != blk->oldLen)
        writeok = false;
    }
    if(writeok && (blk->copied || blk->nout >= 0)) {
      if(outstrm->write(blk->data(), blk->size()) != blk->size())
        writeok = false;
      uint32_t ulen = blk->copied ? blk->ulen : uint32_t(blk->nout);
      crc_32 = miniz_crc32_combine(crc_32, blk->crc, ulen);
      len += ulen;
      blockInfo.push_back({uint32_t(outstrm->tell()), crc_32, len, 0});
      Page* p = blk->page;
      if(blk->saveok) {
        p->blockIdx = blockInfo.size() - 2;  // needed to handle page deletions properly
        p->dirtyCount = 0;
        //p->autoSavedDirtyCount = Page::NOT_AUTO_SAVED;
      }
    }
    // release memory now rather than at the end
    blk->oldBytes = std::vector<uint8_t>();
    blk->svg = MemStream();
    free(blk->zbytes);
    blk->zbytes = NULL;
  };
  for(size_t ii = 0; ii < blocks.size(); ++ii, ++pagenum) {
    BgzBlock* blk = blocks[ii].get();
    Page* p = blk->page;
    if(!blk->copied) {
      blk->svg.reserve(svgSizeHint);  // pages tend to be alike: skip most of the doubling reallocs
      blk->saveok = p->saveSVG(blk->svg, SVGZ_BORDER, totalheight);
      svgSizeHint = blk->svg.size() + blk->svg.size()/4;
      ok = blk->saveok && ok;
      if(pool)
        blk->done = pool->enqueue([blk, level](){ blk->compress(level | MINIZ_GZ_NO_FINISH); });
      else
        blk->compress(level | MINIZ_GZ_NO_FINISH);
    }
    totalheight += p->props.height + 2*SVGZ_BORDER;
    maxwidth = std::max(maxwidth, p->props.width);
    // blocks after ii are not serialized yet; copied ones among them go out once ii reaches them
    while(nextWrite <= ii && (blocks[nextWrite]->copied || ii + 1 - nextWrite >= maxInFlight))
      writeNext();
  }
  while(nextWrite < blocks.size())
    writeNext();
  if(!writeok) {
    free(zbuf);
    return false;
  }

  // final block is thumbnail, config, and CSS for browser
  MemStream tempstrm;
  tempstrm << "<defs id=\"write-defs\">\n";
  if(thumb)  // style='display:none;' ... not needed inside <defs>
    tempstrm << "<image id=\"thumbnail\" xlink:href=\"data:image/png;base64," << thumb << "\"/>\n\n";
  writePageThumbs(&tempstrm, pages, false);

  // page sizes
  tempstrm << "<g id=\"write-pages\">\n";
  for(pagenum = 0; pagenum < pages.size(); ++pagenum) {
    tempstrm << fstring("  <use href=\"#page_%03d\" width=\"%.0f\" height=\"%.0f\"/>\n",
        pagenum+1, pages[pagenum]->width(), pages[pagenum]->height());
  }
  tempstrm << "</g>\n\n";

  PugiXMLWriter xmlWriter(tempstrm);
  pugi::xml_node cfgnode = getConfigNode();
  if(cfgnode)
    cfgnode.print(xmlWriter, "  ");
  tempstrm << fstring(SVGZ_CSS, maxwidth + 2*SVGZ_BORDER, totalheight + SVGZ_BORDER) << "</defs>\n</svg>\n";

  nout = writeBlock(tempstrm.data(), tempstrm.size(), level);  // final block
  free(zbuf);
  if(nout < 0) return false;
  len += (uint32_t)nout;
  blockInfo.push_back({uint32_t(outstrm->tell()), crc_32, len, 0});

  gzip_footer(zoutstrm, len, crc_32);
  // seek back to extra header region and write index (unless too long)
  bgz_write_index(zoutstrm, blockInfo.data(), blockInfo.size() > MAX_BLOCK_INFO_COUNT ? 0 : blockInfo.size());

  outstrm->flush();
  if(blockInfo.back().offset < fileSize)
    ok = outstrm->truncate(blockInfo.back().offset + 8) && ok;
  ok = ok && commitSave(outstrm);
  if(ok)
    dirtyCount = 0;
  if(ok && outstrm != blockStream.get())
    blockStream.reset(outstrm);
  // Pages this save had to load only to write them go back to unloaded: they are clean, now in the file
  //  just written, and nothing can hold them - a page anything displays or edits was already loaded.
  //  Otherwise a save after editing page 1 of a long document leaves the whole document resident, and the
  //  mobile low-memory handler (which saves) would grow memory exactly when asked to shrink it.
  if(ok && outstrm == blockStream.get()) {
    for(Page* p : loadedForSave) {
      if(p->loadStatus == Page::LOAD_OK && p->dirtyCount == 0 && p->blockIdx >= 0)
        p->unload();
    }
  }
  return ok;
}

bool Document::loadBgzPage(Page* page)
{
  const bgz_block_info_t* info = &blockInfo[page->blockIdx];
  // read the compressed block and inflate it straight into a buffer of the known size, rather than through
  //  a 4 MB MemStream and miniz_go's two 1 MB chunk buffers
  bool ok = false;
  SvgDocument* doc = NULL;
  if(info[1].offset > info[0].offset && info[1].len_cum >= info[0].len_cum) {
    size_t clen = info[1].offset - info[0].offset;
    std::vector<uint8_t> block(clen);
    if(blockStream->seek(info[0].offset) && blockStream->read(block.data(), clen) == clen) {
      uint8_t* svg = NULL;
      long svglen = miniz_inflate_mem(block.data(), clen, info[1].len_cum - info[0].len_cum, &svg);
      if(svglen >= 0) {
        block = std::vector<uint8_t>();
        ok = miniz_crc32(info[0].crc32_cum, svg, svglen) == info[1].crc32_cum;
        doc = SvgParser().parseString((const char*)svg, int(svglen),
            XmlStreamReader::BufferInPlace | XmlStreamReader::ParseDefault);
        free(svg);
        return doc && page->loadSVG(doc) && ok;
      }
      free(svg);
    }
  }
  // fall back to the streaming reader, which tolerates a block info that does not match the data
  MemStream inf_block;
  ok = bgz_read_block(minigz_io_t(*blockStream.get()), &blockInfo[page->blockIdx], minigz_io_t(inf_block));
  doc = SvgParser().parseString(
      inf_block.data(), inf_block.size(), XmlStreamReader::BufferInPlace | XmlStreamReader::ParseDefault);
  return doc && page->loadSVG(doc) && ok;
}

Document::loadresult_t Document::loadBgzDoc(IOStream* instrm)
{
  if(!instrm->is_open())
    return LOAD_FATAL;
  pugi::xml_document doc;
  minigz_io_t zinstrm(*instrm);
  blockInfo = bgz_get_index(zinstrm);
  if(!blockInfo.empty()) {
    std::stringstream footerstrm;
    if(bgz_read_block(zinstrm, &blockInfo.back() - 1, footerstrm)) {
      doc.load(footerstrm);
      // load page sizes
      pugi::xml_node pg = doc.child("defs").find_child_by_attribute("id", "write-pages").first_child();
      if(pg) {
        // we need to store block index in Page since page number could change due to page insert or delete
        int blockidx = 1;
        for(; pg; pg = pg.next_sibling())
          insertPage(new Page(pg.attribute("width").as_float(0), pg.attribute("height").as_float(0), blockidx++));
        // tagged pages' thumbnails, kept so a save need not load a page just to draw it again
        for(pugi::xml_node img = doc.child("defs").child("image"); img; img = img.next_sibling("image")) {
          StringRef id(img.attribute("id").value());
          const char* href = strstr(img.attribute("xlink:href").value(), "base64,");
          if(!id.startsWith("pagethumb-") || !href)
            continue;
          size_t pagenum = strtoul(id.constData() + 10, NULL, 10);
          if(pagenum < pages.size())
            pages[pagenum]->pageTagThumb = href + 7;
        }
        resetConfigNode(doc.child("defs").find_child_by_attribute("script", "type", "text/writeconfig"));
        return LOAD_OK;
      }
    }
    blockInfo.clear();  // something went wrong
  }
  // if anything goes wrong above, just unzip whole file and try to load
  instrm->seek(0);  // reset input stream to beginning
  size_t inlen = instrm->size();
  if(inlen > 0) {
    MemStream gzout(inlen*4);  // typical compression ratio is 3x
    bool ok = gunzip(zinstrm, minigz_io_t(gzout)) > 0;
    if(gzout.size() > 0) {
      ok = doc.load_buffer_inplace(gzout.data(), gzout.size(), pugi::parse_default | pugi::parse_doctype) && ok;
      return load(doc, FSPath(instrm->name()).parentPath().c_str(), false, ok);
    }
    return LOAD_FATAL;
  }
  return LOAD_EMPTYDOC;
}

Document::loadresult_t Document::load(IOStream* instrm, bool delayload)  //const char* filename
{
  // we take ownership of passed IOStream regardless of errors
  blockStream.reset(instrm);
  // decompose filename
  FSPath fileinfo(instrm->name());
  if(fileinfo.extension() == "svgz" || fileinfo.extension() == "gz")
    return loadBgzDoc(instrm);

  // open index file
  pugi::xml_document doc;
  bool ok = false;
  // uncompressed svg or html doc
  size_t inlen = instrm->size();
  if(inlen > 0 && inlen != SIZE_MAX) {
    unsigned char* buff = static_cast<unsigned char*>(pugi::get_memory_allocation_function()(inlen));
    instrm->read(buff, inlen);
    // handle svgz incorrectly renamed to svg (this was observed to happen somehow on iOS)
    if(inlen > 2 && buff[0] == 0x1F && buff[1] == 0x8B && buff[2] == 8) {
      instrm->seek(0);
      auto res = loadBgzDoc(instrm);
      if(res != LOAD_FATAL) {
        pugi::get_memory_deallocation_function()(buff);
        return res;
      }
    }
    ok = doc.load_buffer_inplace_own(buff, inlen, pugi::parse_default | pugi::parse_doctype);  //| pugi::parse_comments);
  }
  // error from load_file doesn't mean doc is completely unreadable, so proceed anyway
  // if HTML file corrupt or empty but _page001.svg file is present, try to load all svg files present
  if((!ok || !doc.first_child()) && FSPath(fileinfo.basePath() + "_page001.svg").exists()) {
    for(int pagenum = 1;;) {
      std::string svgfile = fileinfo.basePath() + fstring("_page%03d.svg", pagenum++);
      if(!FSPath(svgfile).exists())
        break;
      Page* p = new Page();
      insertPage(p);
      p->loadSVGFile(svgfile.c_str());
    }
    return LOAD_NONFATAL;
  }
  // treat empty file as new file if _page001.svg doesn't exist (which we already have verified)
  if(!doc.first_child())
    return inlen == 0 && instrm->is_open() ? LOAD_EMPTYDOC : LOAD_FATAL;

  return load(doc, fileinfo.parentPath().c_str(), delayload, ok);
}

pugi::xml_node Document::resetConfigNode(pugi::xml_node newcfg)
{
  pugi::xml_node head = xmldoc.child("html").child("head");
  pugi::xml_node oldcfg = head.find_child_by_attribute("script", "type", "text/writeconfig");
  pugi::xml_node cfgnode;
  if(newcfg)
    cfgnode = oldcfg ? head.insert_copy_before(newcfg, oldcfg) : head.append_copy(newcfg);
  else {
    cfgnode = oldcfg ? head.insert_child_before("script", oldcfg) : head.append_child("script");
    cfgnode.append_attribute("type").set_value("text/writeconfig");
  }
  head.remove_child(oldcfg);
  return cfgnode;
}

pugi::xml_node Document::getConfigNode()
{
  return xmldoc.child("html").child("head").find_child_by_attribute("script", "type", "text/writeconfig");
}

// For HTML documents, we remove <svg> or <object> elements from the pugixml document as they are processed,
//  then retain a copy of the pugixml document, which is written back out when the document is saved

Document::loadresult_t Document::load(const pugi::xml_document& doc, const char* path, bool delayload, bool ok)
{
  pugi::xml_node body = doc.child("html").child("body");
  // allow pages to be contained in <div>s under a top level <div id="pages"> (for layout purposes)
  pugi::xml_node pagesdiv = body.find_child_by_attribute("div", "id", "pages");
  while(pagesdiv) {
    body = pagesdiv;
    pagesdiv = pagesdiv.child("div");
  }
  // handle svg container document (for new .svgz format)
  pugi::xml_node svgcontainer = body ? body : doc.find_child_by_attribute("svg", "id", "write-document");
  // if no svg container, try to load as plain SVG (will return LOAD_NONFATAL if successful
  pugi::xml_node svgem = svgcontainer ? svgcontainer.child("svg") : doc.child("svg");
  // note that for html, any inline <svg> prevents loading of external <object> SVG files
  if(svgem) {
    for(; svgem; svgem = svgem.next_sibling("svg")) {
      Page* p = new Page();
      insertPage(p);
      XmlStreamReader reader(svgem);
      // path w/o name works (as long as it ends with '/')
      SvgDocument* pagesvgdoc = SvgParser().setFileName(path).parseXml(&reader);
      ok = pagesvgdoc && p->loadSVG(pagesvgdoc) && ok;
    }
    if(body)
      while(body.remove_child("svg")) {}
  }
  else {
    pugi::xml_node svgobj = body.child("object");
    for(; svgobj; svgobj = svgobj.next_sibling("object")) {
      Page* p = new Page(svgobj.attribute("width").as_float(0), svgobj.attribute("height").as_float(0));
      std::string svgfile = svgobj.attribute("data").value();
      // check for absolute path (used by autosave backup)
      if(svgfile.compare(0, 7, "file://") == 0)
        svgfile.erase(0, 7);
      else
        svgfile.insert(0, path);
      insertPage(p);
      ok = p->loadSVGFile(svgfile.c_str(), delayload) && ok;
    }
    while(body.remove_child("object")) {}
  }
  // for html, we preserve the doc contents; for svg, we just copy the config
  if(body) {
    body.remove_child(body.find_child_by_attribute("img", "id", "thumbnail"));
    // tagged pages' thumbnails too, or each save would write them again after the kept ones
    for(pugi::xml_node img = body.child("img"); img;) {
      pugi::xml_node next = img.next_sibling("img");
      if(StringRef(img.attribute("id").value()).startsWith("pagethumb-"))
        body.remove_child(img);
      img = next;
    }
    xmldoc.reset(doc);  // copies contents of doc to xmldoc, including config node if present
  }
  else
    resetConfigNode(svgcontainer.find_child_by_attribute("defs", "id", "write-defs")
        .find_child_by_attribute("script", "type", "text/writeconfig"));
  // probably isn't necessary
  dirtyCount = 0;
  if(pages.empty()) return LOAD_FATAL;
  if(!ok) return LOAD_NONFATAL;
  if(!svgcontainer) return LOAD_NONWRITE;
  return LOAD_OK;
}

// Build the table of contents.  Levels are normalized as we go: an entry may not sit more than one
//  level deeper than the entry before it.  Without that, deleting the page that held a level-0 entry
//  would leave its level-2 children dangling under nothing, and a renderer walking the list would
//  have to cope with a hole it cannot draw.  Normalizing here means the stored level is a preference
//  and the returned level is always a well-formed tree, whatever editing the document has been through.
std::vector<OutlineEntry> Document::outline(bool loadpages)
{
  std::vector<OutlineEntry> entries;
  int prevlevel = -1;
  for(unsigned int ii = 0; ii < pages.size(); ++ii) {
    Page* page = pages[ii];
    // a page that has never been loaded has no cached title; only pay to load it if asked to.  One
    //  that was loaded and then unloaded (memory limit) keeps its cached title - unload() only takes
    //  clean pages - so it still counts without loading, and loadpages=false does not drop it.
    if(page->loadStatus == Page::NOT_LOADED && loadpages && !page->ensureLoaded())
      continue;
    if(!page->hasOutlineEntry()) continue;
    int level = std::min(page->outlineLevel, prevlevel + 1);
    entries.emplace_back(int(ii), page->outlineTitle, level);
    prevlevel = level;
  }
  return entries;
}

bool Document::checkAndClearErrors()
{
  for(unsigned int ii = 0; ii < pages.size(); ++ii) {
    if(pages[ii]->loadStatus == Page::LOAD_SVG_ERROR) {
      ensurePagesLoaded();  // load all pages
      // reset page state; we expect caller to change filename of course
      for(unsigned int jj = 0; jj < pages.size(); ++jj) {
        pages[jj]->fileName.clear();
        // TODO: Need to enable page to be saved while still indicating damaged state!
        pages[jj]->loadStatus = Page::LOAD_OK;
      }
      return true;
    }
  }
  return false;
}

unsigned int Document::hiddenLayersKey() const
{
  unsigned int key = 0;
  for(const LayerInfo& layer : layers.layers) {
    if(layer.hidden)
      key = (key ^ (unsigned int)(layer.id + 1))*16777619u + 1;
  }
  return key;
}

bool Document::isModified() const
{
  if(dirtyCount != 0)
    return true;
  for(const Page* page : pages) {
    if(page->dirtyCount != 0)
      return true;
  }
  return false;
}

// this assumes caller has already checked that doc is unmodified; perhaps we should set flag on
//  LOAD_EMPTYDOC, but I'd like to minimize number of state variables
bool Document::isEmptyFile() const
{
  // first two checks are just to avoid checking size()
  return numPages() == 1 && pages[0]->strokeCount() == 0 && blockStream && blockStream->size() == 0;
}

// To delete a document, first load it with delayload = true, then
//  call this function, then close it; mainly needed for android
 bool Document::deleteFiles()  //const char* filename
{
  if(!blockStream) return false;
  bool ok = true;
  for(const Page* page : pages) {
    if(!page->fileName.empty())
      ok = removeFile(page->fileName) && ok;
  }
  std::string filename = blockStream->name();
  blockStream.reset();  // close file
  // now delete the html file
  return removeFile(filename) && ok;
}

// initial page number (e.g. page on which the id was referenced) can be passed in pagenumout - we search
//  backwards from initial page, wrapping around as needed
SvgNode* Document::findNamedNode(const char* idstr, int* pagenumout) const
{
  int n = pages.size();
  int p0 = pagenumout ? *pagenumout : n - 1;
  for(int ii = n; ii > 0; --ii) {
    int pagenum = (p0 + ii) % n;
    SvgNode* b = pages[pagenum]->findNamedNode(idstr);
    if(b) {
      if(pagenumout)
        *pagenumout = pagenum;
      return b;
    }
  }
  return NULL;
}

// A link fragment naming a page rather than an element (docs/agent/links.md): "#pg-..." is a page anchor
//  (Page::anchorId, follows the page when it moves), "#page=N" a 1-based page number (what a link into
//  another document uses, since linking must not write into a document that is not open)
int Document::findPageTarget(const char* href) const
{
  if(!href) return -1;
  if(href[0] == '#') ++href;
  if(strncmp(href, "page=", 5) == 0) {
    int pagenum = atoi(href + 5) - 1;
    return pagenum >= 0 && pagenum < numPages() ? pagenum : -1;
  }
  if(strncmp(href, "pg-", 3) != 0)
    return -1;
  // loaded pages first, since checking an unloaded one means loading it
  for(int pass = 0; pass < 2; ++pass) {
    for(int ii = 0; ii < numPages(); ++ii) {
      Page* page = pages[ii];
      if((page->loadStatus == Page::LOAD_OK) != (pass == 0))
        continue;
      if(pass == 1 && !page->ensureLoaded())
        continue;
      if(page->anchorId == href)
        return ii;
    }
  }
  return -1;
}

// we'll keep this around for possible future use (e.g. supporting unlimited number of open documents), but
//  since we've implemented a better fix for images, disable for now
#ifdef SCRIBBLE_MEMORY_LIMIT  // mallinfo not available on Windows, Mac, iOS
#include <malloc.h>
#endif

void Document::checkMemoryUsage(int currpage)
{
#ifdef SCRIBBLE_MEMORY_LIMIT
  if(memoryLimit <= 0 || blockInfo.empty()) return;
  //const size_t limit = (size_t(1) << 30);
  struct mallinfo2 info = mallinfo2();
  if(info.uordblks < memoryLimit) return;
  int idxfront = 0, idxback = pages.size() - 1;
  while(info.uordblks > memoryLimit/2) {
    if(idxfront == currpage && idxback == currpage)
      return;
    // choose page most distance from currpage
    int idx = currpage - idxfront > idxback - currpage ? idxfront++ : idxback--;
    if(pages[idx]->dirtyCount != 0) continue;
    pages[idx]->unload();
    info = mallinfo2();
    PLATFORM_LOG("Memory usage after unloading page %d: %lu", idx + 1, info.uordblks);
  }
#endif
}
