#include "pugixml.hpp"
#include "basics.h"
#include "document.h"
#include "atomicfile.h"
#include "strokebuilder.h"
#include "usvg/svgparser.h"


Dim Page::BLANK_Y_RULING = 40;
bool Page::enableDropShadow = true;

// for legacy support (esp. ScribbleTest); note that we force paper to be opaque
PageProperties::PageProperties(Dim w, Dim h, Dim xr, Dim yr, Dim ml, Color c, Color rc, Dim dr, bool st)
    : width(w), height(h), color(c.opaque()), xRuling(xr), yRuling(yr), marginLeft(ml), ruleColor(rc),
      dotRadius(dr), staff(st) {}

void Page::initDoc()
{
  contentNode = new SvgG;
  svgDoc->addChild(contentNode);
  new Element(svgDoc.get());
  new Element(contentNode);
  contentNode->addClass("write-content");
  svgDoc->addClass("write-page");
}

// constructor for page to be loaded
Page::Page(Dim w, Dim h, int idx) : props(w, h), svgDoc(new SvgDocument(0, 0, w, h)), blockIdx(idx)
{
  initDoc();
}

// blank page constructor
// note that we don't have a Page(SvgDocument*) constructor due to delay load feature
Page::Page(const PageProperties& _props, const SvgContainerNode* ruling) : props(_props), svgDoc(new SvgDocument)
{
  loadStatus = LOAD_OK;
  isCustomRuling = ruling != NULL;
  ruleNode = ruling ? ruling->clone() : new SvgG;  // replaced immediately if not custom
  svgDoc->addChild(ruleNode);
  initDoc();
  onPageSizeChange();
}

Range<ElementIter> Page::children() const
{
  return static_cast<Element*>(contentNode->ext())->children();
}

PageProperties Page::getProperties()
{
  ensureLoaded();
  return props;
}

bool Page::setProperties(const PageProperties* newprops)
{
  ensureLoaded();
  if(document->history->undoable())
    document->history->addItem(new PageChangedItem(this));
  Dim oldwidth = props.width, oldheight = props.height;
  props = *newprops;
  // require positive dimensions
  if(props.width <= 0) props.width = oldwidth;
  if(props.height <= 0) props.height = oldheight;
  onPageSizeChange();
  Rect r = getBBox();
  return (r.right > props.width && r.right < oldwidth) || (r.bottom > props.height && r.bottom < oldheight);
}

int Page::getPageNum() const
{
  // lookup page number; this should be made a method of Document
  for(unsigned int pp = 0; pp < document->pages.size(); pp++) {
    if(document->pages[pp] == this)
      return pp;
  }
  return -1;  // should never happen
}

int Page::getLine(Dim y) const
{
  return (int)floor((y - yRuleOffset)/yruling(true));
}

int Page::getLine(const Element* s) const
{
  return getLine(s->com().y);
}

std::function<bool(const Element* a, const Element* b)> Page::cmpRuled()
{
  return [this](const Element* a, const Element* b)
  {
    int linea = getLine(a);
    int lineb = getLine(b);
    if(linea == lineb)
      return a->bbox().left < b->bbox().left;
    else
      return linea < lineb;
  };
}

Dim Page::getYforLine(int line) const
{
  return yRuleOffset + yruling(true)*line;
}

Dim Page::yruling(bool usedefault) const
{
  return props.yRuling > 0 ? props.yRuling : (usedefault ? BLANK_Y_RULING : 0);
}

RulingFrame Page::pageFrame() const
{
  return RulingFrame(Point(0, yRuleOffset), 0, props.xRuling, props.yRuling, props.dotRadius, NULL, props.staff);
}

std::vector<Element*> Page::regions() const
{
  std::vector<Element*> result;
  if(!contentNode || !contentNode->hasExt())
    return result;
  // each region sits at the bottom of its own layer's run, so they are spread through the page
  for(Element* s : children()) {
    if(s->isRulingRegion())
      result.push_back(s);
  }
  return result;
}

bool Page::isRegionEditable(const Element* region) const
{
  return !document || document->layers.isEditable(region->layer());
}

Element* Page::regionAt(Point pos) const
{
  // the loop of regions() without building its vector: this runs per element in the ruled erasers
  Element* hit = NULL;
  if(!contentNode || !contentNode->hasExt())
    return hit;
  for(Element* s : children()) {
    if(!s->isRulingRegion())
      continue;
    // a region on a hidden layer is not drawn, so it rules nothing either
    if(document && document->layers.isHidden(s->layer()))
      continue;
    // later regions draw over earlier ones, so the last one containing pos is the one you see
    Point local = s->node->hasTransform() ? s->node->getTransform().inverse().map(pos) : pos;
    if(s->regionParams().contains(local))
      hit = s;
  }
  return hit;
}

RulingFrame Page::rulingAt(Point pos) const
{
  Element* region = regionAt(pos);
  return region ? regionFrame(region) : pageFrame();
}

Dim Page::lineHeightFor(const std::vector<Point>& centres) const
{
  return selectionLineHeight(centres, [this](Point pos) { return rulingAt(pos); }, BLANK_Y_RULING);
}

Element* Page::regionNear(Point pos, Dim lines) const
{
  Element* hit = NULL;
  for(Element* s : regions()) {
    RulingFrame frame = regionFrame(s);
    Rect extent = frameExtent(frame);
    if(extent.pad(lines*frame.yrulingOr(BLANK_Y_RULING)).contains(frame.toLocal(pos)))
      hit = s;
  }
  return hit;
}

RulingFrame Page::regionFrame(Element* region) const
{
  RulingFrame frame = region->regionParams().frame(region);
  // a region carries no node transform in practice (its transforms are applied to its parameters), but
  //  honour a translate should one arrive from a hand-edited file
  if(region->node->hasTransform())
    frame.origin = region->node->getTransform().map(frame.origin);
  return frame;
}

Rect Page::frameExtent(const RulingFrame& frame) const
{
  const Element* region = static_cast<const Element*>(frame.region);
  if(!region || !region->isRulingRegion())
    return frame.localBBox(rect());
  Rect local;
  for(const Point& p : region->regionParams().corners)
    local.rectUnion(frame.toLocal(p));
  return local;
}

RulingFrame Page::gestureFrame(Point pos, Dim nearLines) const
{
  RulingFrame frame = rulingAt(pos);
  if(!frame.region && nearLines > 0) {
    if(Element* region = regionNear(pos, nearLines))
      frame = regionFrame(region);
  }
  // the page's own blank-page phase is set by the caller through yRuleOffset, which pageFrame() reads;
  //  a blank region gets the same treatment here, on its origin
  if(frame.region && frame.yRuling <= 0) {
    Dim ly = frame.toLocal(pos).y;
    Dim phase = ly - BLANK_Y_RULING/2 - BLANK_Y_RULING*std::floor((ly - BLANK_Y_RULING/2)/BLANK_Y_RULING);
    frame.origin = frame.toPage(Point(0, phase));
  }
  return frame;
}

void Page::refreshRegions()
{
  for(Element* s : regions())
    s->rebuildRegion(props.color, regionRuleColor());
}

Color Page::regionRuleColor() const
{
  if(isCustomRuling && document && document->themeRuleColor != Color::NONE)
    return document->themeRuleColor;
  return props.ruleColor;
}

// The problem with MAX(...) is that bbox gets updated when dragging a selection
Dim Page::height() const
{
  return scaleFactor*props.height; //MAX(height, layer0->getBBox().height());
}

Dim Page::width() const
{
  return scaleFactor*props.width; //MAX(width, layer0->getBBox().width());
}

void Page::onPageSizeChange()
{
  svgDoc->setWidth(props.width);
  svgDoc->setHeight(props.height);
  // write page props here instead of saveSVG() so that copy+paste of pages works properly
  contentNode->setAttr<float>("xruling", props.xRuling);
  contentNode->setAttr<float>("yruling", props.yRuling);
  contentNode->setAttr<float>("marginLeft", props.marginLeft);
  // only written when set, so a lined page's SVG is unchanged and older builds just see lines
  if(props.dotRadius > 0)
    contentNode->setAttr<float>("dotradius", props.dotRadius);
  else
    contentNode->removeAttr("dotradius");
  // likewise only when set: an older build shows the staves as plain lines at the band height
  if(props.staff)
    contentNode->setAttr("staff", "1");
  else
    contentNode->removeAttr("staff");
  //contentNode->setAttr<color_t>("papercolor", props.color.color);
  // write colors as strings to simplify reading back when pasting pages
  contentNode->setAttr("papercolor", fstring("#%06X", props.color.rgb()).c_str());
  // this would be the only case of #AARRGGBB for serializeColor - SVG 2 spec allows rgba() but not #AARRGGBB
  contentNode->setAttr("rulecolor", fstring("#%08X", props.ruleColor.argb()).c_str());

  if(!ruleNode && props.xRuling == 0 && props.yRuling == 0 && props.marginLeft == 0) {}
  else if(!isCustomRuling)
    generateRuleLayer(props.color, props.width, props.height);
  else if(ruleNode) {
    SvgNode* pagerect = ruleNode->selectFirst(".pagerect");
    if(pagerect && pagerect->type() == SvgNode::RECT) {
      static_cast<SvgRect*>(pagerect)->setRect(Rect::wh(props.width, props.height));
      setSvgFillColor(pagerect, props.color);
    }
    ruleNode->setAttr("color", props.ruleColor.color);  // custom rulings can use currColor
  }
  yRuleOffset = 0; //yruling > 0 ? ygroup->yOrigin : 0;
  // regions take the page's paper and rule colors, so a theme change or invert reaches them too
  refreshRegions();
}

// I think perhaps we shouldn't use <pattern> for built-in rulings, since it is not included in SVG-tiny spec!
void Page::generateRuleLayer(Color pageColor, Dim w, Dim h)
{
  SvgContainerNode* oldrulenode = ruleNode;
  ruleNode = new SvgG;
  setSvgFillColor(ruleNode, Color::NONE);
  setSvgStrokeColor(ruleNode, props.ruleColor);
  ruleNode->setAttr<float>("stroke-width", 1);
  ruleNode->setAttribute("shape-rendering", "crispEdges");
  ruleNode->setAttribute("vector-effect", "non-scaling-stroke");
  ruleNode->addClass("ruleline");
  ruleNode->addClass("write-std-ruling");
  ruleNode->addClass("write-scale-down");
  // add to document
  SvgNode* before = svgDoc->children().empty() ? NULL : svgDoc->children().front();
  svgDoc->addChild(ruleNode, oldrulenode ? oldrulenode : before);
  new Element(ruleNode);  // need an Element so we can enable AA when scale < 1 in Element::applyStyle()
  // seems like something like replaceNode(old, new) might be useful...
  if(oldrulenode) {
    svgDoc->removeChild(oldrulenode);
    delete oldrulenode;
  }

  SvgNode* s = new SvgRect(Rect::wh(w, h));
  setSvgFillColor(s, pageColor);
  setSvgStrokeColor(s, Color::NONE);
  s->addClass("pagerect");
  ruleNode->addChild(s);

  if(props.staff && props.yRuling > 0) {
    // one path for all the staves (11 or so per page, 5 lines each), like the dots below
    Path2D lines;
    for(Dim bandy = 0; bandy < h; bandy += props.yRuling) {
      for(int ii = 0; ii < STAFF_LINES; ++ii) {
        Dim ruley = bandy + staffLineOffset(ii, props.yRuling);
        if(ruley < h)
          lines.addLine(Point(0, ruley), Point(w, ruley));
      }
    }
    s = new SvgPath(lines);
    s->addClass("staffrule");
    ruleNode->addChild(s);
  }
  else if(props.dotRadius > 0 && (props.xRuling > 0 || props.yRuling > 0)) {
    // All dots are one filled path: a node per dot would be thousands of nodes on a fine grid.  With one
    //  ruling set, the dots run along its lines at a pitch of a few radii, reading as a dotted line.
    Dim r = props.dotRadius;
    Dim linePitch = std::max(4*r, Dim(4));
    Dim dx = props.xRuling > 0 ? props.xRuling : linePitch;
    Dim dy = props.yRuling > 0 ? props.yRuling : linePitch;
    Dim x0 = props.xRuling > 0 ? props.xRuling : dx/2;
    Dim y0 = props.yRuling > 0 ? props.yRuling : dy/2;
    Path2D dots;
    for(Dim doty = y0; doty < h; doty += dy) {
      for(Dim dotx = x0; dotx < w; dotx += dx)
        dots.addEllipse(dotx, doty, r, r);
    }
    s = new SvgPath(dots);
    setSvgFillColor(s, props.ruleColor);
    setSvgStrokeColor(s, Color::NONE);
    s->setAttribute("shape-rendering", "auto");  // the group's crispEdges would square the dots off
    s->addClass("dotrule");
    ruleNode->addChild(s);
  }
  else if(props.xRuling > 0 || props.yRuling > 0) {
    if(props.yRuling > 0) {
      for(Dim ruley = props.yRuling; ruley < h; ruley += props.yRuling) {
        s = new SvgPath(Path2D().addLine(Point(0, ruley), Point(w, ruley)));
        if(ruley < 2*props.yRuling)
          s->addClass("yrule_1");
        ruleNode->addChild(s);
      }
    }
    if(props.xRuling > 0) {
      for(Dim rulex = props.xRuling; rulex < w; rulex += props.xRuling) {
        s = new SvgPath(Path2D().addLine(Point(rulex, 0), Point(rulex, h)));
        if(rulex < 2*props.xRuling)
          s->addClass("xrule_1");
        ruleNode->addChild(s);
      }
    }
  }
  // draw left margin line (red)
  if(props.marginLeft > 0) {
    s = new SvgPath(Path2D().addLine(Point(props.marginLeft, 0), Point(props.marginLeft, h)));
    s->setAttr<color_t>("stroke", Color::RED);  // we'll let this have same opacity as other rulelines
    s->addClass("leftmargin");
    ruleNode->addChild(s);
  }
}

// Multiply against dark paper hides a highlight entirely: in night mode (a light page mapped dark) and on a
//  document authored with dark paper.  Screen is multiply mirrored, so it reads the same way there.
bool Page::drawsDark(const Painter* painter, Color paper)
{
  const ColorMap* map = painter->colorMap();
  return (map ? map->map(paper) : paper).luma() < 128;
}

// Tape is drawn over everything on the page, every layer's ink included (docs/agent/tape.md), but it stays
//  in its own layer's run in the tree, so lock, hide, undo and sync treat it as any other element.  The
//  tree walk skips it and Page::draw paints it after; a skip already installed (the floating selection's)
//  still applies to both passes.
static bool (*tapePrevSkip)(const SvgNode* node) = NULL;
static bool skipTapeNode(const SvgNode* node)
{
  return (node->type() == SvgNode::PATH && node->hasClass(Element::TAPE_CLASS))
      || (tapePrevSkip && tapePrevSkip(node));
}

bool Page::hasTape() const
{
  if(!contentNode)
    return false;
  for(Element* s : children()) {
    if(s->isTape())
      return true;
  }
  return false;
}

void Page::draw(Painter* painter, const Rect& dirty, bool rulelines, Dim shownHeight)
{
  bool collapsed = shownHeight >= 0 && shownHeight < props.height;
  Dim shadowHeight = collapsed ? shownHeight : props.height;
  // draw red border around page if it failed to load
  ensureLoaded(false);  // skip memory check in case it is slow on some platforms
  if(loadStatus != LOAD_OK)
    painter->fillRect(Rect::ltrb(-10, -10, width()+10, height()+10), Color::RED);
  // draw drop shadow
  if(enableDropShadow && (!dirty.isValid() || collapsed || !rect().contains(dirty))) {
    // UI decoration, not document: night mode would flip the black shadow into a white glow
    painter->save();
    painter->setColorMap(NULL);
    const Dim d = 4;  // was 6 for non-gradient version
    Gradient grad = Gradient::box(-2, -2, props.width+4, shadowHeight+4, 0, 2*d);  // 2 == d-2
    grad.coordMode = Gradient::userSpaceOnUseMode;
    //grad.setObjectBBox(Rect::ltwh(d, props.height, props.width, d));
    grad.addStop(0, Color(Color::BLACK).setAlphaF(1));
    grad.addStop(1, Color(Color::BLACK).setAlphaF(0));
    painter->setFillBrush(&grad);
    // all 4 sides:
    //painter->drawRect(Rect::ltwh(-2*d, props.height, props.width + 4*d, 2*d));
    //painter->drawRect(Rect::ltwh(props.width, 0, 2*d, props.height));
    //painter->drawRect(Rect::ltwh(-2*d, -2*d, props.width + 4*d, 2*d));
    //painter->drawRect(Rect::ltwh(-2*d, 0, 2*d, props.height));
    // right and bottom only:
    painter->drawRect(Rect::ltwh(0, shadowHeight, props.width + 2*d, 2*d));
    painter->drawRect(Rect::ltwh(props.width, 0, 2*d, shadowHeight));
    // Painter has pointer to Gradient, so we must clear before it is destroyed
    painter->setFillBrush(Color::NONE);
    painter->restore();
  }
  if(collapsed) {
    painter->save();
    // only the bottom is cut: ink past the page's sides or top is drawn as it would be on a full page
    painter->clipRect(Rect::ltrb(-props.width, -props.height, 2*props.width, shownHeight));
  }
  // no ruling group means no page BG, so draw white BG manually
  if(!ruleNode)
    painter->fillRect(svgDoc->bounds(), Color::WHITE);

  painter->save();
  painter->setDarkBackdrop(drawsDark(painter, ruleNode ? props.color : Color(Color::WHITE)));
  if(loadStatus == LOAD_OK && hasTape()) {
    auto prevSkip = SvgPainter::skipNode;
    tapePrevSkip = prevSkip;
    SvgPainter::skipNode = skipTapeNode;
    SvgPainter(painter).drawNode(svgDoc.get(), dirty);
    SvgPainter::skipNode = prevSkip;
    tapePrevSkip = NULL;
    // AbsoluteMode is how an element in an eraser's tempSelection (STROKEDRAW_NONE) is hidden until release:
    //  the tree walk skips such children, so drawing the node directly has to as well (docs/agent/tape.md)
    for(Element* s : children()) {
      if(s->isTape() && s->node->isVisible() && s->node->displayMode() != SvgNode::AbsoluteMode
          && !(prevSkip && prevSkip(s->node)))
        SvgPainter(painter).drawNode(s->node, dirty);
    }
  }
  else
    SvgPainter(painter).drawNode(svgDoc.get(), dirty);
  painter->restore();

  if(isSelected && !Element::FORCE_NORMAL_DRAW)  //docElement()->selection())
    painter->fillRect(rect(), Color(props.color.luma() > 127 ? Color::BLUE : Color::YELLOW).setAlphaF(0.4f));
  if(collapsed)
    painter->restore();
}

bool Page::saveSVG(IOStream& file, Dim x, Dim y)
{
  // ensure that page is actually loaded ... not a big deal if we fail since we're not
  //   overwriting the original
  if(!ensureLoaded())
    return false;

  // write-v3 class is only set in output SVG, not internally, to enable browser-only CSS
  contentNode->addClass("write-v3");
  // move the rule node into content node for saving so document can be read by old versions of Write
  //SvgNode* rulenode = props.ruleLayer->node();
  if(ruleNode) {
    svgDoc->removeChild(ruleNode);
    SvgNode* before = contentNode->children().empty() ? NULL : contentNode->children().front();
    contentNode->addChild(ruleNode, before);
  }
  // do not use SvgDocument::m_x,m_y since those will affect bounds!
  if(x != 0 || y != 0) {
    svgDoc->setAttr("x", x);
    svgDoc->setAttr("y", y);
  }
  // write SVG - streamed straight to file, no intermediate DOM
  XmlStreamWriter xmlwriter(file);
  SvgWriter(xmlwriter).serialize(svgDoc.get());
  xmlwriter.save(file);
  svgDoc->removeAttr("x");
  svgDoc->removeAttr("y");
  contentNode->removeClass("write-v3");
  // restore rule node
  if(ruleNode) {
    contentNode->removeChild(ruleNode);
    svgDoc->addChild(ruleNode, contentNode);
  }
  return true;
}

bool Page::saveSVGFile(const char* filename)
{
  // ensure that page is actually loaded - we must check this here because opening the file
  //  for writing will prevent us from reading from it!
  if(!ensureLoaded())
    return false;
  AtomicFileStream file(filename);
  if(!file.is_open())
    return false;
  return saveSVG(file) && file.commit();
}

// Document structure:
//   <svg><g id="page_1" xruling= ...>
//     <g class=ruleline >...</g>
//     <path ...>, etc - content nodes
//   </g></svg>

static void migrateLegacyPaths(SvgContainerNode* container)
{
  for(SvgNode* node : container->children()) {
    if(node->type() == SvgNode::G && (node->hasClass("hyperref") || node->hasClass("bookmark")))
      migrateLegacyPaths(node->asContainerNode());
    else if(node->xmlClass()[0])
      continue;  // skip nodes with any other class
    else if(node->type() == SvgNode::PATH) {
      Path2D* path = static_cast<SvgPath*>(node)->path();
      if(node->getColorAttr("fill", Color::NONE) != Color::NONE) {
        node->addClass(Element::FLAT_PEN_CLASS);
        // although Write didn't close path internally, it did add 'Z' when writing SVG, so we must remove
        //  the closing point
        int n = path->size();
        if(n > 2 && n % 2 && path->point(n-1) == path->point(0))
          path->resize(n - 1);
      }
      else if(node->getColorAttr("stroke", Color::NONE) != Color::NONE) {
        node->addClass(Element::STROKE_PEN_CLASS);
        node->setAttr<color_t>("fill", Color::NONE);
        node->setAttr<int>("stroke-linecap", Painter::RoundCap);
        node->setAttr<int>("stroke-linejoin", Painter::RoundJoin);
      }
      // before stroke grouping was added, Write didn't serialize com
      if(!node->getAttr("__comx") && !node->getAttr("__comy") && !path->empty()) {
        Point com = StrokeBuilder::calcCom(node, path);
        // Element::updateFromNode() reads com as strings, unfortunately
        node->setAttr("__comx", fstring("%.3f", com.x).c_str());
        node->setAttr("__comy", fstring("%.3f", com.y).c_str());
      }
    }
  }
}

void Page::migrateLegacySVG()
{
  contentNode->setXmlId("");  // remove id="page_1"
  contentNode->addClass("write-content");

  // remove leading <defs> section with CSS style (all previous versions)
  if(!svgDoc->children().empty() && svgDoc->children().front()->type() == SvgNode::DEFS) {
    SvgNode* defs0 = svgDoc->children().front();
    svgDoc->removeChild(defs0);
    delete defs0;
  }
  // remove the CSS styling ... set empty SvgCssStylesheet instead to remove CSS attributes from nodes?
  svgDoc->setStylesheet(NULL);

  // remove <rect class="pagebg" (Write 2017) ... old versions also wrote <rect> for non-white page bg
  if(!contentNode->children().empty()) {
    SvgNode* pagebg = contentNode->children().front();
    if(pagebg->type() == SvgNode::RECT) {  //&& strcmp(pagebg->xmlId(), "pagebg") == 0) {
      contentNode->removeChild(pagebg);
      delete pagebg;
    }
  }

  // remove <path class="ruleline"... nodes from content node (Write pre-2017)
  while(!contentNode->children().empty() && contentNode->children().front()->hasClass("ruleline")) {
    SvgNode* node0 = contentNode->children().front();
    contentNode->removeChild(node0);
    delete node0;
  }

  // remove named patterns for Write 2017 ruling group, then delete ruleNode
  if(ruleNode && !ruleNode->hasClass("customruling")) {
    auto rects = ruleNode->select("rect");
    for(SvgNode* rect : rects) {
      SvgNode* ref = rect->getRefTarget(rect->getStringAttr("fill"));
      if(ref && ref->type() == SvgNode::PATTERN)
        svgDoc->removeNamedNode(ref);
    }
    svgDoc->removeChild(ruleNode);
    delete ruleNode;
    ruleNode = NULL;
    isCustomRuling = false;
  }

  // convert paths
  migrateLegacyPaths(contentNode);
}

// convert page content to ruling (for use with external SVG files)
void Page::contentToRuling()
{
  if(ruleNode) {
    ruleNode->parent()->asContainerNode()->removeChild(ruleNode);
    delete ruleNode;
  }
  ruleNode = contentNode;
  ruleNode->removeClass("write-content");
  ruleNode->addClass("ruleline");
  isCustomRuling = true;
  contentNode = new SvgG;
  new Element(contentNode);
  contentNode->addClass("write-content");
  svgDoc->addChild(contentNode);
  // add a pagerect
  SvgNode* s = new SvgRect(Rect::wh(props.width, props.height));
  s->setAttr<color_t>("fill", Color::WHITE);
  s->addClass("pagerect");
  ruleNode->addChild(s, ruleNode->firstChild());
}

bool Page::loadSVG(SvgDocument* doc)
{
  SvgNode* cn = doc->selectFirst(".write-content");  // new version
  if(doc->hasExt()) {
    if(!cn)  // should never happen, but if it does, leave as unloaded page
      return false;
    svgDoc.reset(doc);
    contentNode = cn->asContainerNode();
    SvgNode* rulenode = doc->selectFirst(".ruleline");
    ruleNode = rulenode ? rulenode->asContainerNode() : NULL;
    isCustomRuling = ruleNode && !ruleNode->hasClass("write-std-ruling");
  }
  else {
    // remove x,y attributes
    doc->m_x = 0;
    doc->m_y = 0;
    if(!cn)
      cn = doc->selectFirst("#page_1");  // old versions
    if(!cn || !cn->asContainerNode()) {
      // non-Write document
      Rect r = doc->viewBox().isValid() ? doc->viewBox() : doc->bounds();
      if(!r.isValid()) r = Rect::wh(300, 300);
      svgDoc->setWidth(doc->width().isPercent() ? r.width() : doc->width().px());
      svgDoc->setHeight(doc->height().isPercent() ? r.height() : doc->height().px());
      if(doc->getTransform().isIdentity() && !doc->viewBox().isValid()) {
        for(SvgNode* n : doc->children())
          contentNode->addChild(n);
        doc->children().clear();
        // copy attributes (only standard attributes)
        for(const SvgAttr& attr : doc->attrs) {
          if(attr.stdAttr() != SvgAttr::UNKNOWN)
            contentNode->setAttr(attr);
        }
        delete doc;
        doc = NULL;
      }
      else
        contentNode->addChild(doc);
    }
    else {
      svgDoc.reset(doc);
      new Element(svgDoc.get());  // create Element for doc node
      contentNode = cn->asContainerNode();
      contentNode->removeClass("write-v3");
      contentNode->removeAttr("width");  // remove deprecated attributes
      contentNode->removeAttr("height");
      new Element(contentNode);  // create Element for content node
      SvgNode* rulenode = contentNode->selectFirst(".ruleline");
      if(rulenode && (rulenode->type() == SvgNode::G || rulenode->type() == SvgNode::DOC)) {
        // move rule node out of content node (has to be there in SVG file for old versions of Write)
        contentNode->removeChild(rulenode);
        svgDoc->addChild(rulenode, contentNode);  // insert before contentNode
        ruleNode = rulenode->asContainerNode();
        // id="write-ruling" is from pre-release version - we can remove check in the future
        isCustomRuling = !ruleNode->hasClass("write-std-ruling") && strcmp(ruleNode->xmlId(), "write-ruling") != 0;
        new Element(ruleNode);  // needed for custom ruling (will get replaced immediately for standard ruling)
      }
      if(!svgDoc->hasClass("write-page"))
        svgDoc->addClass("write-page");  // was not added until Sept 2020 :-(
      if(strcmp(contentNode->xmlId(), "page_1") == 0)
        migrateLegacySVG();
      if(!ruleNode) {
        ruleNode = new SvgG;  // replaced immediately by onPageSizeChange()
        svgDoc->addChild(ruleNode, contentNode);
      }
    }

    // create elements for each stroke - assuming implicit creation is disabled
    // the page's own elements now say what it is tagged with, not the summary it was opened with
    pageTagIds.clear();
    for(SvgNode* node : contentNode->children())
      onAddStroke(new Element(node));
    // a region goes where Page::regionInsertPos() puts it within its layer's run; a file (or an older
    //  build) may have put it elsewhere.  restackRegions() keeps document order among them.
    std::vector<int> regionLayers;
    for(SvgNode* node : contentNode->children()) {
      if(node->hasExt() && static_cast<Element*>(node->ext())->isRulingRegion()) {
        int layer = static_cast<Element*>(node->ext())->layer();
        if(std::find(regionLayers.begin(), regionLayers.end(), layer) == regionLayers.end())
          regionLayers.push_back(layer);
      }
    }
    for(int layer : regionLayers)
      restackRegions(layer);
  }

  if(svgDoc->width().isPercent() || svgDoc->height().isPercent()) {
    Rect r = svgDoc->bounds();  // w/ width or height as % (and no canvasRect) this will be content bounds
    if(r.isValid()) {
      props.width = r.width();
      props.height = r.height();
    }
  }
  else {
    props.width = svgDoc->width().px();
    props.height = svgDoc->height().px();
  }
  // support float and string types for pasting pages and loading files, respectively
  Dim xr = contentNode->getFloatAttr("xruling", atof(contentNode->getStringAttr("xruling", "0")));
  Dim yr = contentNode->getFloatAttr("yruling", atof(contentNode->getStringAttr("yruling", "0")));
  Dim margin = contentNode->getFloatAttr("marginLeft", atof(contentNode->getStringAttr("marginLeft", "0")));
  props.color = parseColor(contentNode->getStringAttr("papercolor", "#fff"));
  Color rulecolor = parseColor(contentNode->getStringAttr("rulecolor", "#00f"));
  if(props.width <= 0 || props.height <= 0) {
    Rect docbbox = svgDoc->bounds();
    props.width = docbbox.width();
    props.height = docbbox.height();
  }
  props.xRuling = xr;
  props.yRuling = yr;
  props.marginLeft = margin;
  props.dotRadius = contentNode->getFloatAttr("dotradius", atof(contentNode->getStringAttr("dotradius", "0")));
  props.staff = atof(contentNode->getStringAttr("staff", "0")) != 0;
  if(props.staff) {
    props.xRuling = 0;
    props.dotRadius = 0;
  }
  props.ruleColor = rulecolor;
  props.color.setAlphaF(1);

  // outline entry - note the "__" prefix: an unprefixed "outline" would collide with the CSS property
  //  of that name, which usvg does support, so the parser could plausibly claim it as a presentation
  //  attribute.  The other page attributes above predate CSS support and are left as they are.
  outlineTitle = contentNode->getStringAttr("__outline", "");
  outlineRead = true;
  outlineLevel = std::min(std::max(0,
      int(contentNode->getFloatAttr("__outlinelevel", atof(contentNode->getStringAttr("__outlinelevel", "0"))))),
      int(MAX_OUTLINE_LEVEL));
  anchorId = contentNode->getStringAttr("__pageid", "");

  // load content
  onPageSizeChange();
  loadStatus = props.width > 0 && props.height > 0 ? LOAD_OK : LOAD_SVG_ERROR;
  // a delay-loaded page arrives after the layer table has been read from the document config, so
  //  hidden layers have to be applied here as well as when the table changes
  applyLayerState();
  return loadStatus == LOAD_OK;
}

bool Page::loadSVGFile(const char* filename, bool delayload)
{
  // don't load over a dirty page (should never happen)
  if(dirtyCount != 0)
    return false;
  if(filename)
    fileName = filename;
  // do not delay loading if dimensions missing (for legacy files w/o width and height in <object> tag)
  if(delayload && props.width > 0 && props.height > 0) {
    loadStatus = NOT_LOADED;
    return FSPath(filename).exists();
  }
  SvgDocument* doc = SvgParser().parseFile(fileName.c_str()); //pugi::parse_default | pugi::parse_comments);
  loadStatus = doc && loadSVG(doc) ? LOAD_OK : LOAD_SVG_ERROR;
  return loadStatus == LOAD_OK;
}

bool Page::ensureLoaded(bool checkmem)
{
  if(!document) return true;  // ghost page has no document
  if(checkmem)
    document->checkMemoryUsage(getPageNum());
  return loadStatus == NOT_LOADED ?
      (blockIdx >= 0 ? document->loadBgzPage(this) : loadSVGFile()) :
      loadStatus == LOAD_OK;
}

void Page::unload()
{
  ASSERT(dirtyCount == 0 && "Attempting to unload a dirty page!");
  ruleNode = NULL;
  svgDoc.reset(new SvgDocument(0, 0, props.width, props.height));
  initDoc();
  loadStatus = NOT_LOADED;
}

Element* Page::layerInsertPos(int layer) const
{
  if(!document)
    return NULL;
  int z = document->layers.zIndexOf(layer);
  // zIndexOf() never exceeds the top index, so nothing goes above the top layer - skip the walk over the
  //  page (every pen-up on a one-layer document, and drawing on the top layer, ends here)
  if(z >= 0 && z == document->layers.size() - 1)
    return NULL;
  for(Element* s : children()) {
    if(document->layers.zIndexOf(s->layer()) > z)
      return s;
  }
  return NULL;
}

Element* Page::layerFirstElement(int layer) const
{
  if(!document)
    return NULL;
  int z = document->layers.zIndexOf(layer);
  // An image on the layer (a scan, a placed photo) is opaque, so a stroke put under it is invisible:
  //  "under the ink" must mean above the last image of the run, i.e. between the picture and the
  //  writing, so the scan's dark text still shows through the highlight.
  Element* first = NULL;
  for(Element* s : children()) {
    int sz = document->layers.zIndexOf(s->layer());
    if(sz < z)
      continue;
    // a region on the layer is paper: a stroke put under it would vanish behind an opaque one
    if(sz == z && (s->node->type() == SvgNode::IMAGE || s->isRulingRegion())) {
      first = NULL;
      continue;
    }
    if(!first)
      first = s;
  }
  return first;
}

int Page::layerZ(int layer) const
{
  return document ? document->layers.zIndexOf(layer) : 0;
}

bool Page::imageUnderRegion(const Element* image, const Element* region)
{
  if(image->node->type() != SvgNode::IMAGE || !region->isRulingRegion())
    return false;
  // the region's own outline (shoelace), not its bbox: a tilted patch's bbox is far larger than it is
  const std::vector<Point>& pts = region->regionParams().corners;
  Dim twiceArea = 0;
  for(size_t i = 0; i < pts.size(); ++i) {
    const Point& a = pts[i];
    const Point& b = pts[(i + 1) % pts.size()];
    twiceArea += a.x*b.y - b.x*a.y;
  }
  Rect ib = image->bbox();
  return ib.isValid() && ib.width()*ib.height() > std::abs(twiceArea)/2;
}

Element* Page::regionInsertPos(const Element* region, int layer) const
{
  // no document (a clipping, the ghost page, a page loading before it has one): one layer
  int z = layerZ(layer);
  // `open`: nothing of the run seen since the last image bigger than the region (or since the run
  //  began), so the region goes before the next element that is not itself a region
  Element* pos = NULL;
  bool open = true;
  for(Element* s : children()) {
    if(s == region)
      continue;
    int sz = layerZ(s->layer());
    if(sz < z)
      continue;
    if(sz > z)
      return open ? s : pos;
    if(s->isRulingRegion())
      continue;
    if(imageUnderRegion(s, region))
      open = true;
    else if(open) {
      pos = s;
      open = false;
    }
  }
  return open ? NULL : pos;
}

Element* Page::skipLayerRegions(Element* next, int layer) const
{
  if(!next || !next->isRulingRegion())
    return next;
  int z = layerZ(layer);
  bool found = false;
  for(Element* s : children()) {
    if(!found && s != next)
      continue;
    found = true;
    if(!(s->isRulingRegion() && layerZ(s->layer()) == z))
      return s;
  }
  return NULL;
}

Element* Page::restorePos(const Element* s, Element* next, int layer) const
{
  // A region: a NULL `next` (it was last), a peer's ink arriving since, or the sibling deleted by a
  //  peer (which also appends) would all put an opaque region over ink; only a sibling that is itself a
  //  region on the same layer is a safe place to go back to, and restackRegions() settles even that.
  if(s->isRulingRegion()) {
    if(next && next->isRulingRegion() && next->node->parent() == contentNode
        && layerZ(next->layer()) == layerZ(layer))
      return next;
    return regionInsertPos(s, layer);
  }
  if(!next)
    return NULL;
  // recorded as the first element of a higher layer: the end of our own run.  That element may be a
  //  region, which can since have moved up inside its own run - going before it would then put `s` in
  //  the wrong layer's run.
  if(layerZ(next->layer()) != layerZ(layer))
    return layerInsertPos(layer);
  return skipLayerRegions(next, layer);
}

bool Page::restackRegions(int layer)
{
  if(!contentNode)
    return false;
  int z = layerZ(layer);
  std::vector<Element*> regions;
  for(Element* s : children()) {
    if(s->isRulingRegion() && layerZ(s->layer()) == z)
      regions.push_back(s);
  }
  // in place when each region's successor (past its fellow regions) is where the rule puts it
  bool inPlace = true;
  for(Element* region : regions) {
    if(skipLayerRegions(region, region->layer()) != regionInsertPos(region, region->layer())) {
      inPlace = false;
      break;
    }
  }
  if(inPlace)
    return false;
  for(Element* region : regions)
    contentNode->removeChild(region->node);
  // in document order: regions that land at the same place keep their order among themselves
  for(Element* region : regions) {
    Element* at = regionInsertPos(region, region->layer());
    contentNode->addChild(region->node, at ? at->node : NULL);
  }
  return true;
}

void Page::restackRegionsFor(const Element* s)
{
  if(s && (s->isRulingRegion() || s->node->type() == SvgNode::IMAGE))
    restackRegions(s->layer());
}

Element* Page::moveToLayer(Element* s, int layer, Element* next)
{
  int oldlayer = s->layer();
  SvgNode* nextNode = contentNode->removeChild(s->node);
  Element* prevnext = nextNode ? static_cast<Element*>(nextNode->ext()) : NULL;
  // what undo puts it back before: past its old layer's regions, which the restack below may move
  if(!s->isRulingRegion())
    prevnext = skipLayerRegions(prevnext, oldlayer);
  s->setLayer(layer);
  if(document)
    s->node->setDisplayMode(document->layers.isHidden(layer) ? SvgNode::NoneMode : SvgNode::BlockMode);
  Element* at = next ? restorePos(s, next, layer)
      : (s->isRulingRegion() ? regionInsertPos(s, layer) : layerInsertPos(layer));
  contentNode->addChild(s->node, at ? at->node : NULL);
  // an image or region leaving one layer and joining another changes what both layers' regions sit on
  if(s->isRulingRegion() || s->node->type() == SvgNode::IMAGE) {
    restackRegions(oldlayer);
    restackRegions(layer);
  }
  return prevnext;
}

void Page::applyLayerState()
{
  if(!document || loadStatus != LOAD_OK)
    return;
  for(Element* s : children())
    s->node->setDisplayMode(document->layers.isHidden(s->layer()) ?
        SvgNode::NoneMode : SvgNode::BlockMode);
}

const PageExtent* Page::contentExtent()
{
  const unsigned int layersKey = document ? document->hiddenLayersKey() : 0;
  const bool current = extent.known && extent.revision == revision && extent.layersKey == layersKey;
  if(loadStatus != LOAD_OK)
    return current ? &extent : NULL;
  if(current && !extent.fromCache)
    return &extent;
  Rect bbox = getBBox();
  PageExtent measured;
  measured.known = true;
  measured.imageBackground = hasImageBackground();
  measured.revision = revision;
  measured.layersKey = layersKey;
  measured.bottom = bbox.isValid() ? bbox.bottom : 0;
  measured.yRuling = yruling();
  // the cache may have been written from the page as it was before its coordinates were rounded for the file:
  //  a hair's difference must not move the bottom over a line and with it the layout
  const Dim roundingTolerance = 0.05;
  if(current && std::abs(measured.bottom - extent.bottom) < roundingTolerance
      && std::abs(measured.yRuling - extent.yRuling) < roundingTolerance) {
    measured.bottom = extent.bottom;
    measured.yRuling = extent.yRuling;
  }
  else if(document)
    document->extentsUnsaved = true;
  if(document)
    document->extentsUsed = true;
  extent = measured;
  return &extent;
}

bool Page::hasImageBackground() const
{
  if(!ruleNode)
    return false;
  for(const SvgNode* node : ruleNode->children()) {
    if(node->type() == SvgNode::IMAGE)
      return true;
  }
  return false;
}

bool Page::isEditable(const Element* s) const
{
  // a ruling region is not ink: it is reached only through its own "..." button, never by ink
  //  selection or an eraser.  This has to be explicit: a region is on an ordinary layer.
  if(s && s->isRulingRegion())
    return false;
  // no document means the ghost page or a clipping, neither of which has a layer table
  return !document || !s || document->layers.isEditable(s->layer());
}

void Page::addStroke(Element* s, Element* next, int layer)
{
  if(document)
    s->setLayer(layer == LayerList::LAYER_CURRENT ? document->layers.currentId : layer);
  // z-order within the page follows the layer table; an explicit `next` still wins, since the
  //  callers that pass one (draw-under, free-erase subpaths, undo replay) are placing the element
  //  relative to a sibling they already know is on the right layer
  // a region goes where the stacking rule puts it within its layer (over bigger images, under the
  //  layer's ink and smaller images, over every lower layer), whatever sibling a caller names
  //  (docs/agent/ruling-regions.md)
  if(s->isRulingRegion())
    next = regionInsertPos(s, s->layer());
  else if(!next || next->isRulingRegion())
    next = layerInsertPos(s->layer());
  contentNode->addChild(s->node, next ? next->node : NULL);
  if(document->history->undoable())
    document->history->addItem(new StrokeAddedItem(s, this, next));
  if(s->timestamp() <= 0)
    s->setTimestamp(mSecSinceEpoch());
  onAddStroke(s);
  // a new image may be bigger than a region of its layer, which then goes over it
  if(!s->isRulingRegion())
    restackRegionsFor(s);
}

void Page::removeStroke(Element* s)
{
  onRemoveStroke(s);
  // read before s can be deleted below
  bool isImage = s->node->type() == SvgNode::IMAGE;
  int layer = s->layer();
  SvgNode* nextNode = contentNode->removeChild(s->node);
  if(document->history->undoable()) {
    Element* next = nextNode ? static_cast<Element*>(nextNode->ext()) : NULL;
    // past the layer's regions: the restack below can move them, and undo must put `s` back among the
    //  ink and images, which do not move
    if(!s->isRulingRegion())
      next = skipLayerRegions(next, s->layer());
    document->history->addItem(new StrokeDeletedItem(s, this, next));
  }
  else
    s->deleteNode();
  // a region that sat over this image goes back down to where the rule now puts it
  if(isImage)
    restackRegions(layer);
}

void Page::onAddStroke(Element* s)
{
  if(s->isPageTag()) {
    refreshPageTags();
    return;
  }
  // a region arriving by undo or sync may have been drawn with colors from before a theme change; and
  //  it is not writing, so it takes no part in the page's time range
  if(s->isRulingRegion()) {
    if(loadStatus == LOAD_OK)
      s->rebuildRegion(props.color, regionRuleColor());
    return;
  }
  // update timestamp range
  if(s->timestamp() < minTimestamp || strokeCount() == 1)
    minTimestamp = s->timestamp();
  if(s->timestamp() > maxTimestamp || strokeCount() == 1)
    maxTimestamp = s->timestamp();
}

void Page::onRemoveStroke(Element* s)
{
  if(s->isPageTag())
    refreshPageTags(s);  // still in the page at this point
  // see if we must recalc timestamp range
  if(s->timestamp() == minTimestamp || s->timestamp() == maxTimestamp) {
    minTimestamp = MAX_TIMESTAMP;
    maxTimestamp = 0;
  }
}

// in the order the tags sit on the page, each id once - a page can carry the same tag twice.  A ticked to-do
//  stays on the page but no longer tags it: the page drops out of that tag's list until it is unticked.
void Page::refreshPageTags(const Element* removing)
{
  pageTagIds.clear();
  for(Element* s : children()) {
    if(s == removing || !s->isPageTag() || !s->pageTagId()[0] || s->isTodoDone())
      continue;
    std::string id = s->pageTagId();
    if(std::find(pageTagIds.begin(), pageTagIds.end(), id) == pageTagIds.end())
      pageTagIds.push_back(id);
  }
}

void Page::recalcTimeRange(bool force)
{
  if(!force && maxTimestamp != 0)
    return;
  if(strokeCount() == 0) {
    minTimestamp = mSecSinceEpoch();
    maxTimestamp = minTimestamp;
    return;
  }
  minTimestamp = MAX_TIMESTAMP;
  maxTimestamp = 0;
  for(Element* s : children()) {
    if(s->isRulingRegion())
      continue;
    minTimestamp = MIN(minTimestamp, s->timestamp());
    maxTimestamp = MAX(maxTimestamp, s->timestamp());
  }
}

const char* Page::getHyperRef(Point pos) const
{
  // support any href, not just those create by Write
  SvgNode* node = contentNode->nodeAt(pos, false);
  const char* s = NULL;
  while(node && !(s = node->getStringAttr("xlink:href", NULL)) && !(s = node->getStringAttr("href", NULL)))
    node = node->parent();
  return s;
}

SvgNode* Page::findNamedNode(const char* idstr) const
{
  const_cast<Page*>(this)->ensureLoaded();
  return svgDoc->namedNode(idstr);
}

// Set or clear this page's outline entry.  Writing the attributes here rather than in
//  onPageSizeChange() (where the other page attributes are written) keeps them off the page-geometry
//  path, but like those they are written eagerly so copy+paste of a page carries the entry with it.
void Page::setOutlineEntry(const char* title, int level)
{
  // the attributes live in the page SVG, so an unloaded page has nowhere to put them; the reload
  //  would overwrite whatever we wrote into the placeholder svgDoc that unload() left behind
  if(!ensureLoaded()) return;
  outlineTitle = title ? title : "";
  outlineLevel = std::min(std::max(0, level), int(MAX_OUTLINE_LEVEL));
  if(outlineTitle.empty()) {
    outlineLevel = 0;
    contentNode->removeAttr("__outline");
    contentNode->removeAttr("__outlinelevel");
  }
  else {
    contentNode->setAttr("__outline", outlineTitle.c_str());
    contentNode->setAttr<float>("__outlinelevel", float(outlineLevel));
  }
}

// Set or clear the page's link anchor (docs/agent/links.md); written eagerly like the outline entry
void Page::setAnchorId(const char* id)
{
  if(!ensureLoaded()) return;
  anchorId = id ? id : "";
  if(anchorId.empty())
    contentNode->removeAttr("__pageid");
  else
    contentNode->setAttr("__pageid", anchorId.c_str());
}

void Page::setSelected(bool sel)
{
  if(isSelected != sel)
    svgDoc->setDirty(SvgNode::PIXELS_DIRTY);
  isSelected = sel;
}
