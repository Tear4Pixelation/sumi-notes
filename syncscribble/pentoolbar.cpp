#include "pentoolbar.h"
#include "scribbleapp.h"
#include "scribbledoc.h"
#include "themedialog.h"
#include "scribblearea.h"
#include "scribblemode.h"
#include "page.h"
#include "touchwidgets.h"
#include "configdialog.h"
#include "ugui/textedit.h"
#include "usvg/svgparser.h" // for parseNumbersList
#include "markercolor.h"
#include "centeroffset.h"

// or have spinbox buttons step by 1.25x or 0.8x of current value?
const Dim PenToolbar::PEN_WIDTHS[] = {
    0.1, 0.25, 0.5, 0.75, 1.0, 1.2, 1.4, 1.6, 1.8, 2.0, 2.4, 2.8,
    3.2, 3.6,  4.0, 5.0,  6.0, 8.0, 10,  12,  16,  20,  25,  30,
    35,  40,   48,  60,   72,  86,  100, 125, 150, 175, 200};

// the width display's line spacing, in layout units: how much room one line of the page gets.  Four
//  lines are drawn, and the stroke lies in the gap between the middle two - writing sits between the
//  rulings, not on one, so that gap is what a thickness has to be judged against
static const Dim RULING_PREVIEW_SPACING = 30;
static const int RULING_PREVIEW_LINES = 4;
static const Dim RULING_PREVIEW_WIDTH = 190;
// initial marker thickness presets, in line heights: three of them, matching the pen's row in the
//  design mockup, and all far thicker than a pen preset because a marker has to cover text
static const Dim MARKER_WIDTHS[] = {0.5, 0.75, 1.0};
// the Tape tool's, also in line heights: a strip that covers a line of writing with a little to spare is the
//  middle one, which is the tape pen's default (ScribbleMode::loadModes)
static const Dim TAPE_WIDTHS[] = {0.6, 0.9, 1.2};
// initial presets for every other tool, in document units - the same values as the pen's config default
static const Dim DEFAULT_WIDTHS[] = {1.4, 3.0, 6.0};
// The relative width spinbox shows the fraction as a percent of a line height and steps 1% a press (a
//  width is typically 3-7%, so 5% was far too coarse).  The value stays the fraction: the box multiplies by
//  this for display and divides typed text by it, and a step is whole percents divided by it (never
//  value + 0.01, which would drift), so 0.03 stays 0.03.
static const Dim RELATIVE_WIDTH_PERCENT = 100;
static const char *const RELATIVE_WIDTH_FORMAT = "%.3g%%";
static const char *const ABSOLUTE_WIDTH_FORMAT = "%.3g";

// The add-color grid: 4 columns of smaller-than-toolbar swatches, so the theme's 16 entries
//  (neutral + 15 families) land as a compact 4x4 block rather than a long strip.
static const Dim PALETTE_CELL = 30;
static const Dim PALETTE_DOT = 11;   // swatch radius within the cell
static const int PALETTE_GRID_COLS = 4;

// The active document's palette, or NULL when there is no document yet (the toolbar is built before
//  the first one is opened).  Defined up here because the constructor's lambdas need it.
static const Palette *docPalette() {
  ScribbleDoc *doc = ScribbleApp::app ? ScribbleApp::app->activeDoc() : NULL;
  return doc ? &doc->palette() : NULL;
}

static bool offPaletteAllowed() {
  ScribbleDoc *doc = ScribbleApp::app ? ScribbleApp::app->activeDoc() : NULL;
  return doc && doc->cfg->Bool("themeOffPalette");
}

std::unique_ptr<SvgNode> PenToolbar::widthBtnNode;
std::unique_ptr<SvgNode> PenToolbar::compactWidthBtnNode;
std::unique_ptr<SvgNode> PenToolbar::compactColorBtnNode;

// PaletteWidget::PaletteWidget(SvgNode* n, Widget* main, Widget* overflow,
// Widget* btn) : Widget(n),
//     mainGroup(main), overflowGroup(overflow), overflowBtn(btn) {}

// setupMenuItem requires a button
void PaletteWidget::addButton(Button *w) {
  w->setMargins(0, 1);
  setupMenuItem(
      w); // in case widget ends up on overflow menu; does no harm if not
  items.push_back(w);
  overflowBtn->setVisible(int(items.size()) > numMainGroup);

  int ii = items.size() - 1;
  (ii < numMainGroup ? mainGroup : overflowGroup)->addWidget(w);
  if (ii > numMainGroup && (ii - numMainGroup) % 4 == 0)
    w->node->setAttribute("flex-break", "before");
}

// this will typically be used with AutoAdjContainer
void PaletteWidget::setNumVisible(int n) {
  SvgGui *gui = window() ? window()->gui() : NULL;
  if (!gui || (numMainGroup >= int(items.size()) && n >= int(items.size()))) {
    numMainGroup = n;
    return;
  }

  numMainGroup = n;
  overflowBtn->setVisible(int(items.size()) > numMainGroup);
  for (Widget *w : items) {
    gui->onHideWidget(w);
    w->removeFromParent();
  }
  for (int ii = 0; ii < int(items.size()); ++ii) {
    items[ii]->node->removeAttr("flex-break");
    (ii < numMainGroup ? mainGroup : overflowGroup)->addWidget(items[ii]);
    if (ii > numMainGroup && (ii - numMainGroup) % 4 == 0)
      items[ii]->node->setAttribute("flex-break", "before");
  }
}

void PaletteWidget::clear() {
  SvgGui *gui = window() ? window()->gui() : NULL;
  if (gui) {
    gui->deleteContents(mainGroup);
    gui->deleteContents(overflowGroup);
    items.clear();
  }
}

PaletteWidget *createPaletteWidget() {
  static const char *moreMenuSVG = R"#(
    <g id="menu" class="menu" display="none" position="absolute" box-anchor="fill" layout="box">
      <rect box-anchor="fill" width="20" height="20"/>
      <g class="child-container" box-anchor="fill"
          layout="flex" flex-direction="row" flex-wrap="wrap" justify-content="flex-start" margin="6 6">
      </g>
    </g>
  )#";

  static std::unique_ptr<SvgNode> moreMenuNode;
  if (!moreMenuNode)
    moreMenuNode.reset(loadSVGFragment(moreMenuSVG));

  PaletteWidget *container = new PaletteWidget(new SvgG());
  container->node->setAttribute("layout", "flex");
  container->node->setAttribute("flex-direction", "row");

  Widget *mainGroup = createRow();
  mainGroup->node->setAttribute("box-anchor", ""); // no stretch
  Button *overflowBtn =
      createToolbutton(SvgGui::useFile("icons/chevron_down.svg"), _("More"));
  Menu *overflowMenu = new Menu(moreMenuNode->clone(), Menu::VERT_LEFT);
  overflowBtn->setMenu(overflowMenu);
  overflowBtn->setVisible(false); // hidden initially

  container->addWidget(mainGroup);
  container->addWidget(overflowBtn);

  // this hacky mess exposes some fundamental problems with our gui design
  container->mainGroup = mainGroup;
  container->overflowGroup = overflowMenu->selectFirst(".child-container");
  container->overflowBtn = overflowBtn;
  container->numMainGroup = 16;

  return container;
}

AutoAdjContainer *createPenToolbarAutoAdj(bool compact) {
  PenToolbar *tb = new PenToolbar(compact);

  AutoAdjContainer *adjtb = new AutoAdjContainer(new SvgG(), tb);
  adjtb->node->setAttribute("box-anchor", "hfill");
  adjtb->node->addClass("pen-toolbar-autoadj");

  adjtb->adjFn = [tb, adjtb](const Rect &src, const Rect &dest) {
    if (dest.width() <= src.width() + 0.5 &&
        tb->stretch->node->bounds().width() >= 1)
      return;
    // reset
    if (!tb->closeBtn->isVisible()) {
      for (Widget *sep : tb->select(".toolbar-separator"))
        sep->setVisible(true);
      tb->closeBtn->setVisible(true);
      tb->colorPalette->setVisible(true);
      tb->widthPalette->setVisible(true);
    }
    tb->colorPicker->setVisible(true);
    tb->colorPalette->setNumVisible(16);
    tb->widthPalette->setNumVisible(16);
    adjtb->repeatLayout(dest);
    // the saved color swatches are the primary control of this row, so they are
    // the last thing to be
    //  shrunk: first drop the hex/picker box, then the thickness presets, then
    //  the swatches
    if (tb->stretch->node->bounds().width() < 1) {
      tb->colorPicker->setVisible(false);
      adjtb->repeatLayout(dest);
    }
    while (tb->stretch->node->bounds().width() < 1 &&
           tb->widthPalette->numMainGroup > 0) {
      tb->widthPalette->setNumVisible(tb->widthPalette->numMainGroup - 1);
      adjtb->repeatLayout(dest);
    }
    while (tb->stretch->node->bounds().width() < 1 &&
           tb->colorPalette->numMainGroup > 0) {
      tb->colorPalette->setNumVisible(tb->colorPalette->numMainGroup - 1);
      adjtb->repeatLayout(dest);
    }
    if (tb->stretch->node->bounds().width() < 1) {
      for (Widget *sep : tb->select(".toolbar-separator"))
        sep->setVisible(false);
      tb->closeBtn->setVisible(false);
      tb->colorPalette->setVisible(false);
      tb->widthPalette->setVisible(false);
      adjtb->repeatLayout(dest);
    }
  };

  // feels hacky; should PenToolbar inherit from auto adj container instead?  We
  // need more examples!
  tb->closeBtn->onClicked = [adjtb]() { adjtb->setVisible(false); };

  return adjtb;
}

PenToolbar::PenToolbar(bool _compact)
    : Toolbar(widgetNode("#toolbar")), pen(Color::BLACK, 0), compact(_compact) {
  // For width, I don't think we should change fill color to match currently
  // selected color - would be
  //  distracting and we'd have to change background to match page color
  static const char *widthBtnSVG = R"#(
    <g class="previewbtn" transform="translate(17,17)">
      <rect fill="white" stroke="currentColor" stroke-width="2" x="-17" y="-17" width="34" height="34"/>
      <line class="width-line" x1="-4" y1="0" x2="4" y2="0" stroke="black" stroke-width="1" stroke-linecap="round"/>
    </g>
  )#";

  // compact swatches follow the mockup: a SWATCH_W x SWATCH_H hit cell (so they
  // sit on the same
  //  baseline as the row's icon buttons) holding a bare 13px line or a 25px
  //  circle, drawn in the icon color so that .toolbutton.checked turns the
  //  selected one blue like every other tool
  // the cell geometry follows floatUIScale like the rest of the floating panels
  std::string compactWidthBtnSVG = fstring(R"#(
    <g class="toolbutton swatch-btn" layout="box">
      <rect class="background" width="%g" height="%g"/>
      <line class="icon width-line" x1="%g" y1="%g" x2="%g" y2="%g"
          fill="none" stroke="currentColor" stroke-width="1" stroke-linecap="round"/>
    </g>
  )#", 44*floatUIScale, 64*floatUIScale,
      15.5*floatUIScale, 32*floatUIScale, 28.5*floatUIScale, 32*floatUIScale);
  std::string compactColorBtnSVG = fstring(R"#(
    <g class="toolbutton swatch-btn" layout="box">
      <rect class="background" width="%g" height="%g"/>
      <circle class="sel-ring icon" cx="%g" cy="%g" r="%g" display="none"
          fill="none" stroke="currentColor" stroke-width="2"/>
      <circle class="btn-color" cx="%g" cy="%g" r="%g" fill="blue"/>
    </g>
  )#", 44*floatUIScale, 64*floatUIScale,
      22*floatUIScale, 32*floatUIScale, 15.5*floatUIScale,
      22*floatUIScale, 32*floatUIScale, 12.5*floatUIScale);

  // compact and roomy toolbars can coexist (e.g. desktop panel + a phone-style
  // row), so the two
  //  prototypes are cached separately rather than in one shared node
  auto &widthProto = compact ? compactWidthBtnNode : widthBtnNode;
  if (!widthProto)
    widthProto.reset(loadSVGFragment(
        compact ? compactWidthBtnSVG.c_str() : widthBtnSVG));
  // built even for a roomy toolbar: the single swatch and width (createSingleSwatch/Width) always use
  //  the compact cells
  if (!compactColorBtnNode)
    compactColorBtnNode.reset(loadSVGFragment(compactColorBtnSVG.c_str()));
  if (!compactWidthBtnNode)
    compactWidthBtnNode.reset(loadSVGFragment(compactWidthBtnSVG.c_str()));

  // the row as theme slots (savedSwatches); a config from before slots has only literal colours
  //  (savedColors), read once and adopted into slots by the first refreshPalette() (pen-storage.md)
  const char *swatchStr = ScribbleApp::cfg->String("savedSwatches", "");
  swatchesLegacy = !swatchStr[0];
  const char *colorStr = swatchesLegacy
      ? ScribbleApp::cfg->String("savedColors", "black,red,green,blue") : swatchStr;
  for (auto &token : splitStringRef(colorStr, ',', true)) {
    std::string tok = token.toString();
    ColorRef ref;
    if (ColorRef::parse(tok.c_str(), &ref))
      swatches.push_back(ref);
    else {
      Color color = parseColor(token);
      if (color.isValid())
        swatches.push_back(ColorRef::ofLiteral(color));
    }
  }

  // I think we may want to increase size of circles or use a short stroke
  // instead of circle
  preScale = ScribbleApp::getPreScale();
  // each list is stored with its unit ("rel:" / "abs:"), in the same config value as the numbers, so
  //  the two cannot be saved or loaded apart.  A list from an older config has no unit and gets that
  //  tool's pen's on first use; an empty one is seeded then (see prepareWidths)
  savedWidths.parse(ScribbleApp::cfg->String("savedWidths", ""));
  savedMarkerWidths.parse(ScribbleApp::cfg->String("savedMarkerWidths", ""));
  savedEphemeralWidths.parse(ScribbleApp::cfg->String("savedEphemeralWidths", ""));
  savedTapeWidths.parse(ScribbleApp::cfg->String("savedTapeWidths", ""));

  colorPalette = createPaletteWidget();
  widthPalette = createPaletteWidget();

  // context menus for saved colors, widths
  // ... instead of disabling delete when only one item, maybe we should add
  // context menu for preview button?
  colorCtxMenu = createMenu(Menu::FLOATING, false);
  colorCtxMenu->addItem(_("Insert Current"), [this]() {
    for (size_t ii = 0; ii < swatches.size();) {
      if (swatchColor(ii) == pen.color)
        swatches.erase(swatches.begin() + ii);
      else
        ++ii;
    }
    int pos = std::min(contextMenuIdx + 1, int(swatches.size()));
    swatches.insert(swatches.begin() + pos, ColorRef::inPalette(docPalette(), pen.color));
    rebuildGrids();
  });
  colorMenuDelete = colorCtxMenu->addItem(_("Delete"), [this]() {
    if (contextMenuIdx < 0 || contextMenuIdx >= int(swatches.size()))
      return;
    swatches.erase(swatches.begin() + contextMenuIdx);
    rebuildGrids();
  });

  // The thickness presets have no "insert current" or "delete": there are always exactly
  //  WidthPresets::COUNT of them, each edited in place (tap the selected one).  Deleting was the only
  //  way out of a preset that could not be edited, and it lost the slot for good.

  colorPicker = createColorEditBox();
  colorPicker->onColorChanged = [this](Color) { updateColor(); };
  // clamp length? ... user may want to paste in longer string and then cut down
  // colorPicker->hexEdit->maxLength = strlen("lightgoldenrodyellow") + 1;
  // in the compact row the picker is hidden entirely, so drop its hex text
  // field - it reserves a
  //  150px min-width even when invisible, which would pad the row out
  if (compact)
    colorPicker->selectFirst(".colorbox_text")->removeFromParent();

  spinWidth = createTextSpinBox(1.25, 0.01, 0, 200, ABSOLUTE_WIDTH_FORMAT);  // 3 significant digits
  // Return re-parses the text, which "%.3g" has rounded: a value that only reads back what the box
  //  already shows is no edit, and must not round the pen (0.0311111 -> 0.0311)
  spinWidth->onValueChanged = [this](Dim w) {
    if (showsPenWidth(w))
      spinWidth->setValue(pen.width);
    else
      updateWidth();
  };
  // override spinbox onStep to step though PEN_WIDTHS
  spinWidth->onStep = [this](int nsteps) {
    Dim w = 0, oldw = spinWidth->value();
    // PEN_WIDTHS is a list of absolute pen sizes; in fractions of a line height it means nothing, so
    //  relative widths step by a fixed fraction instead
    if (relativeWidths())
      return std::max(1.0, std::round(oldw*RELATIVE_WIDTH_PERCENT) + nsteps)/RELATIVE_WIDTH_PERCENT;
    if (nsteps > 0) {
      const Dim *next =
          std::upper_bound(std::begin(PEN_WIDTHS), std::end(PEN_WIDTHS), oldw);
      w = next != std::end(PEN_WIDTHS) ? *next
                                       : PEN_WIDTHS[NELEM(PEN_WIDTHS) - 1];
    } else {
      const Dim *next =
          std::lower_bound(std::begin(PEN_WIDTHS), std::end(PEN_WIDTHS), oldw);
      w = next != std::begin(PEN_WIDTHS) ? *(next - 1) : PEN_WIDTHS[0];
    }
    return w;
  };

  // detail editor for the selected thickness preset; more content (tip shape,
  // adding presets) is future work
  widthPopup = createArrowPopup(Menu::VERT_LEFT);
  // the width display: the page's ruling with the outer lines only half there, and a stroke of the
  //  pen's width and color lying in the gap between the middle two.  What matters is how much of a
  //  line the pen covers, which a number in document units cannot show; and it is the *gap* that
  //  matters, since writing sits between the rulings rather than on one - a stroke centred on a rule
  //  line would be showing coverage of the wrong band.  A width of one line height therefore fills
  //  the gap exactly.  Shown for every pen and in every unit, so the number always has a picture
  //  beside it; it is only the unit of the number that the relative size toggle changes.
  //  The rule lines are drawn after the stroke because the marker draws under the writing.
  //  No layout attribute: a box layout centres children that carry no box-anchor, which would stack
  //  all the lines and the stroke on top of each other - the coordinates here are the display.
  //  It is drawn in the page's own colors, set per page in updateWidthPopup(): the display is a
  //  picture of the page, and the usual pen is black, which on the dark popup would be invisible.
  //  Opacity rather than a dimmer gray for the outer two, so "half there" reads that way whatever
  //  the page and rule colors are.
  const Dim previewSpan = RULING_PREVIEW_LINES*RULING_PREVIEW_SPACING;
  std::string rulingPreviewSVG = fstring(R"#(
    <g class="ruling-preview" margin="0 8 8 8">
      <rect class="page-bg" fill="white" width="%g" height="%g"/>
      <line class="pen-line" x1="%g" y1="%g" x2="%g" y2="%g"
          stroke="black" stroke-width="%g" stroke-linecap="butt"/>
      <line class="rule-line" x1="0" y1="%g" x2="%g" y2="%g"
          stroke="#808080" stroke-width="1.5" stroke-opacity="0.35"/>
      <line class="rule-line" x1="0" y1="%g" x2="%g" y2="%g"
          stroke="#808080" stroke-width="1.5"/>
      <line class="rule-line" x1="0" y1="%g" x2="%g" y2="%g"
          stroke="#808080" stroke-width="1.5"/>
      <line class="rule-line" x1="0" y1="%g" x2="%g" y2="%g"
          stroke="#808080" stroke-width="1.5" stroke-opacity="0.35"/>
    </g>
  )#", RULING_PREVIEW_WIDTH, previewSpan,
      10.0, previewSpan/2, RULING_PREVIEW_WIDTH - 10, previewSpan/2, RULING_PREVIEW_SPACING,
      0.5*RULING_PREVIEW_SPACING, RULING_PREVIEW_WIDTH, 0.5*RULING_PREVIEW_SPACING,
      1.5*RULING_PREVIEW_SPACING, RULING_PREVIEW_WIDTH, 1.5*RULING_PREVIEW_SPACING,
      2.5*RULING_PREVIEW_SPACING, RULING_PREVIEW_WIDTH, 2.5*RULING_PREVIEW_SPACING,
      3.5*RULING_PREVIEW_SPACING, RULING_PREVIEW_WIDTH, 3.5*RULING_PREVIEW_SPACING);
  rulingPreview = new Widget(loadSVGFragment(rulingPreviewSVG.c_str()));
  // every pen gets this toggle, but only the marker has it on by default: it is the one tool sized to
  //  cover a line of text rather than to make a mark of a particular size, so it is the one for which
  //  a line height is the obvious unit - but a pen ruled to a fraction of a line is just as coherent
  cbRelWidth = createCheckBox("", true);
  cbRelWidth->onToggled = [this](bool on) { setRelativeWidth(on); };
  relWidthRow = createTitledRow(_("Relative size"), createStretch(), cbRelWidth);
  widthSpinRow = createTitledRow(_("Width"), spinWidth);
  widthPopup->addWidget(relWidthRow);
  widthPopup->addWidget(rulingPreview);
  widthPopup->addWidget(widthSpinRow);
  setupAutoClosePopup(widthPopup);

  // detail editor for a saved color swatch: tapping the already-selected
  // swatch, or the "+" button,
  //  opens this to edit that swatch's color in place; unlike the main
  //  colorPicker, the RGB/HSV sliders are placed directly in the popup instead
  //  of behind another menu on the preview button
  colorPopup = createArrowPopup(Menu::VERT_LEFT);
  ColorSliders *colorPopupSliders = new ColorSliders(new SvgG());
  colorPopupPicker = createColorEditBox(true, colorPopupSliders);
  colorPopupPicker->setMargins(0, 0, 0, 4);
  colorPopupPicker->onColorChanged = [this](Color c) {
    if (colorPopupIdx < 0 || colorPopupIdx >= int(swatches.size()))
      return;
    // This edits a swatch directly, bypassing updateColor(), so it needs its own snap - otherwise the
    //  custom-color route is a hole straight through the palette.
    c = themeSnapped(c);
    swatches[colorPopupIdx] = ColorRef::inPalette(docPalette(), c);
    colorPalette->items[colorPopupIdx]
        ->selectFirst(".btn-color")
        ->node->setAttr<color_t>("fill", ScribbleApp::displayColor(toolColor(c)).color);
    // through toolColor(), as every other route into the pen colour: the marker given the opaque ink
    //  drew solid, and no longer matched its own swatch (no ring)
    if (colorPalette->items[colorPopupIdx]->isChecked()) {
      colorPicker->setColor(toolColor(c));
      updateColor();
    }
  };
  Widget *colorPopupTabs =
      createTabBar({"RGB", "HSV"}, [colorPopupSliders](int tabnum) {
        colorPopupSliders->setVisibleGroup(tabnum != 0);
      });
  colorPopupTabs->setMargins(12, 0, 0, 0);
  Widget *colorPopupTitle = createTitledRow(_("Color"), colorPopupPicker);
  colorPopupTitle->selectFirst(".row-text")
      ->node->addClass("color-popup-title");
  colorPopup->addWidget(colorPopupTitle);
  colorPopup->addWidget(colorPopupTabs);
  colorPopup->addWidget(colorPopupSliders);
  setupAutoClosePopup(colorPopup);

  trackEditFocus(colorPicker);
  trackEditFocus(spinWidth);
  trackScrub(spinWidth);

  Menu *overflowMenu = createMenu(Menu::VERT_LEFT);
  cbSnaptoGrid = createCheckBoxMenuItem(_("Snap to Grid"));
  cbSnaptoGrid->onClicked = [this]() {
    cbSnaptoGrid->setChecked(!cbSnaptoGrid->checked());
    updatePen();
  };
  cbLineDrawing = createCheckBoxMenuItem(_("Draw Lines"));
  cbLineDrawing->onClicked = [this]() {
    cbLineDrawing->setChecked(!cbLineDrawing->checked());
    updatePen();
  };
  // in the compact (floating) toolbar the overflow button is hidden, so these two go into the pen
  //  settings popup instead - a widget can only have one parent, so it is one or the other
  if (!compact) {
    overflowMenu->addItem(cbSnaptoGrid);
    overflowMenu->addItem(cbLineDrawing);
  }

  overflowBtn = createToolbutton(SvgGui::useFile("icons/ic_menu_overflow.svg"),
                                 _("More Options"));
  overflowBtn->setMenu(overflowMenu);

  // A selection has no overflow menu: its one item, "Use as Pen", wrote the pen from outside the pen's own
  //  controls, and only those may change a pen (pen-and-tools.md, "Only the quick settings write a pen").

  closeBtn = createToolbutton(SvgGui::useFile("icons/ic_menu_cancel.svg"), "");
  // closeBtn->onClicked = [this](){ setVisible(false); };  -- must be set by
  // auto adj container

  // The theme's colors, as a 4x4 grid. Rows are forced with an explicit `flex-break` on every fourth
  //  cell - setting a width on the container does *not* wrap it, which is the same mechanism
  //  PaletteWidget::addButton() already uses for the overflow menu.
  palettePopup = createArrowPopup(Menu::VERT_LEFT);
  // the swatch cells carry their own spacing, so the popup's usual side padding would double up on it
  palettePopup->selectFirst(".child-container")->setMargins(8);
  // Cancel and delete for the edit route.  They live on a header row rather than as two more cells in
  //  the grid because they are not colors: mixing a destructive action in among the swatches would put
  //  it one slip away from every ordinary pick.
  Button *paletteCancelBtn = createToolbutton(
      SvgGui::useFile("icons/ic_menu_cancel.svg"), _("Cancel"));
  paletteCancelBtn->onClicked = [this]() { closeAutoClosePopup(palettePopup); };
  paletteDeleteBtn = createToolbutton(
      SvgGui::useFile("icons/ic_menu_discard.svg"), _("Delete Swatch"));
  paletteDeleteBtn->onClicked = [this]() {
    if (paletteEditIdx < 0 || paletteEditIdx >= int(swatches.size()))
      return;
    closeAutoClosePopup(palettePopup);
    int deleted = paletteEditIdx;
    swatches.erase(swatches.begin() + deleted);
    paletteEditIdx = -1;
    rebuildGrids();
    // The deleted swatch is the selected one - this route is only reachable by tapping it - so the pen
    //  would otherwise be left on a color the row no longer offers, with no swatch ringed.
    int next = std::min(deleted, int(swatches.size()) - 1);
    if (next >= 0) {
      colorPicker->setColor(toolColor(swatchColor(next)));
      updateColor();
    }
  };
  paletteHeader = createRow();
  paletteHeader->addWidget(paletteCancelBtn);
  paletteHeader->addWidget(createStretch());
  paletteHeader->addWidget(paletteDeleteBtn);
  palettePopup->addWidget(paletteHeader);
  paletteGrid = createRow({}, "0 0", "flex-start");
  paletteGrid->node->setAttribute("flex-wrap", "wrap");
  paletteGrid->node->setAttribute("margin", "4 4");
  palettePopup->addWidget(paletteGrid);
  setupAutoClosePopup(palettePopup);

  addColorBtn = createToolbutton(
      SvgGui::useFile(":/icons/ic_menu_add_color.svg"), _("Add Color"));
  addColorBtn->onClicked = [this]() { openPaletteGrid(-1); };

  // The pen tip is a flag on the pen, not a pref, so it is passed as an extra row rather than by name.
  // It picks the stroke builder: flat extrudes a quad per input segment and so has no defined direction
  //  when the pen is not moving, round sweeps a disc and does not care, chisel is a fixed-aspect nib.
  comboPenTip = createComboBox({_("Flat"), _("Round"), _("Chisel")});
  comboPenTip->onChanged = [this](const char *) { setPenTip(comboPenTip->index()); };
  penTipRow = createTitledRow(_("Pen Tip"), comboPenTip);

  // Like the tip, a value on the pen rather than a pref.  0% is a pen whose width never follows pressure
  //  (the marker's default); the default pens are 90%.  Shown in percent because the stored fraction,
  //  wRatio, means nothing to anyone who has not read strokebuilder.cpp.
  spinPressure = createTextSpinBox(0, 10, 0, 100, "%.0f%%");
  spinPressure->onValueChanged = [this](Dim percent) { setPressurePercent(percent); };
  trackEditFocus(spinPressure);
  pressureRow = createTitledRow(_("Pressure"), spinPressure);
  setupTooltip(pressureRow, _("How much thinner a light touch draws than a full press"));

  settingsBtn = createToolSettingsButton(
      "Pen Settings", {"inputSmoothing", "inputSimplify", "shapeDrawThrough", "shapeSnapDelay", "shapeSnapTriangle", "shapeSnapPolyline", "liftScratchOut", "liftScratchOutLevel"},
      compact ? std::vector<Button *>{cbSnaptoGrid, cbLineDrawing} : std::vector<Button *>{},
      {penTipRow, pressureRow});

  Button *helpBtn = createHelpButton(
      {{"ic_menu_add_color.svg", "Add Color",
        "Adds the current color to the saved colors."},
       {"ic_menu_set_pen.svg", "Thickness",
        "Sets stroke width; tap the selected preset again to edit its value."},
       {"ic_menu_settings2.svg", "Pen Settings",
        "Smoothing, simplification and other pen preferences."},
       {"ic_menu_toggle_ruled.svg", "Center on Line",
        "Marker only: draws a straight line along the middle of the ruled line you start in. Long press to shift it up or down."},
       {"ic_menu_overflow.svg", "More Options",
        "Snap strokes to the grid or draw straight lines."},
       {"ic_menu_cancel.svg", "Close", "Hides this options row."}});

  // a marker covers a line of text, so it can be made to run straight along the middle of one wherever
  //  the stroke is started within it; a toggle on the row itself, like the ruled eraser's
  centerLineToggle = createToolbutton(SvgGui::useFile(":/icons/ic_menu_toggle_ruled.svg"),
                                      _("Center on Line"));
  centerLineToggle->onClicked = [this]() { setCenterOnLine(!centerLineToggle->isChecked()); };
  setupTooltip(centerLineToggle,
      altTooltip(_("Draw along the middle of the ruled line"), _("Long press to offset")));
  centerLineToggle->setVisible(false);

  // the offset moves the centred stroke toward the bottom (-) or top (+) ruling of its line, for writing that
  //  sits low or high: -100% glues the stroke's bottom edge to the line below, +100% its top edge to the top
  //  ruling.  A slider for the gesture and a percent box for an exact value, like Pressure.
  centerOffsetPopup = createArrowPopup(Menu::VERT_LEFT);
  centerOffsetSlider = createSlider();
  centerOffsetSlider->onValueChanged = [this](real position) {
    setCenterOffset(std::round((2*position - 1)*CenterOffset::STEPS)/CenterOffset::STEPS, true);
  };
  spinCenterOffset = createTextSpinBox(0, 5, -100, 100, "%.0f%%");
  spinCenterOffset->onValueChanged = [this](Dim percent) {
    // showCenterOffset() pushing the pen's own value into the box must not rewrite the pen
    if (percent == std::round(100*pen.centerOffset()))
      return;
    setCenterOffset(percent/100);
  };
  trackEditFocus(spinCenterOffset);
  centerOffsetPopup->addWidget(createTitledRow(_("Offset"), createStretch(), spinCenterOffset));
  centerOffsetPopup->addWidget(centerOffsetSlider);
  setupAutoClosePopup(centerOffsetPopup);
  centerLineToggle->addWidget(centerOffsetPopup);
  SvgGui::setupRightClick(centerLineToggle, [this](SvgGui *gui, Widget *, Point) {
    openAutoClosePopup(centerOffsetPopup);
    gui->pressedWidget = NULL;  // the release that ends this press must not also toggle the button
  });

  static const char *spacerSVG =
      R"(<rect fill="none" width="12" height="20"/>)";
  widthGroup = createRow();
  widthGroup->node->setAttribute("box-anchor",
                                 ""); // no stretching for this subtoolbar!
  widthGroup->addWidget(widthPalette);
  widthGroup->addWidget(widthPopup);

  colorGroup = createRow();
  colorGroup->node->setAttribute("box-anchor",
                                 ""); // no stretching for this subtoolbar!
  // saved colors + "add color" are the primary controls of this row and always
  // come first; the
  //  hex/picker box is a secondary, advanced control and so goes last (it is
  //  the first thing to be pushed out of view when the row is too narrow for
  //  its contents)
  colorGroup->addWidget(colorPalette);
  colorGroup->addWidget(colorPopup);
  colorGroup->addWidget(palettePopup);
  colorGroup->addWidget(addColorBtn);
  if (!compact) {
    colorGroup->addWidget(new Widget(loadSVGFragment(spacerSVG)));
    colorGroup->addWidget(colorPicker);
  }

  stretch = createStretch();

  addWidget(stretch);
  addWidget(colorGroup);
  addSeparator();
  addWidget(widthGroup);
  addWidget(centerLineToggle);
  if (!compact)
    addSeparator();
  if (!compact)
    addWidget(settingsBtn);
  addWidget(overflowBtn);
  addWidget(helpBtn);
  if (!compact)
    addSeparator();
  addWidget(closeBtn);
  if (compact) {
    // the mockup's draw options row is just swatches | thicknesses (plus the
    // settings button we add),
    //  so the rest stays in the tree - to keep ownership and the auto-adjust
    //  wiring simple - but hidden
    for (Widget *w : {(Widget *)colorPicker, (Widget *)overflowBtn,
                      (Widget *)helpBtn, (Widget *)closeBtn})
      w->setVisible(false);
    addWidget(colorPicker);
    addWidget(createStretch()); // with the leading stretch, this centres the
                                // row under the tools
    addWidget(settingsBtn);     // past the stretch, so it sits at the very end of the row
    // "add color" sits in the swatch grid, so it gets the swatch cell rather
    // than a full icon cell
    addColorBtn->node->addClass("swatch-btn");
    Widget *addBg = addColorBtn->selectFirst(".background");
    if (addBg && addBg->node->type() == SvgNode::RECT)
      static_cast<SvgRect *>(addBg->node)
          ->setRect(Rect::wh(44*floatUIScale, 64*floatUIScale));
    Widget *addIcon = addColorBtn->selectFirst(".icon");
    if (addIcon && addIcon->node->type() == SvgNode::USE)
      static_cast<SvgUse *>(addIcon->node)
          ->setViewport(Rect::wh(25*floatUIScale, 25*floatUIScale));
    addColorBtn->setMargins(0);
    settingsBtn->node->addClass("float-small-btn");
  }
  addWidget(colorCtxMenu);

  addHandler([this](SvgGui *gui, SDL_Event *event) {
    // Return focus to ScribbleArea if Enter or Esc pressed (these keys are
    // propagated above TextEdit)
    if (event->type == SDL_KEYDOWN) {
      SDL_Keycode key = event->key.keysym.sym;
      // Uint16 mods = event->key.keysym.mod;
      if (key == SDLK_ESCAPE || key == SDLK_RETURN) {
        if (onChanged)
          onChanged(YIELD_FOCUS);
        return true;
      }
    }
    return false;
  });

  // populate color and width grids (rows)
  rebuildGrids();
  // hides the relative size toggle and its display until a marker pen is loaded
  updateWidthPopup();
}

// The toolbar's *default* working set: the neutral plus a handful of families spread around the wheel.
// Deliberately small. The whole palette belongs in the add-color grid, not on the options row - a row
//  of thirteen swatches is a row nobody reads, and picking from it is slower than picking from five.
static std::vector<ColorRef> defaultThemeSwatches(const Palette *pal) {
  std::vector<ColorRef> out;
  out.push_back(ColorRef::inPalette(pal, pal->neutral));
  const int want = 5;
  int n = int(pal->families.size());
  for (int kk = 0; kk < want && n > 0; ++kk)
    out.push_back(ColorRef::inPalette(pal, pal->families[(kk * n) / want].base));
  return out;
}

// A swatch in the active document's palette.  A slot is that theme's colour at the slot; a literal is
//  itself, or - in a themed document that does not allow off-palette colours - the theme's nearest,
//  which is what a tap on it gives the pen anyway (updateColor() snaps), so the row shows what it draws.
Color PenToolbar::swatchColor(size_t idx) const {
  if (idx >= swatches.size())
    return Color::BLACK;
  const ColorRef &ref = swatches[idx];
  const Palette *pal = themed ? docPalette() : NULL;
  if (ref.isSlot() || !pal || offPaletteAllowed())
    return ref.resolve(pal);
  Color snapped = pal->nearest(ref.literal);
  snapped.setAlpha(ref.literal.alpha());
  return snapped;
}

// every swatch and preview shows its color through ScribbleApp::displayColor(), so a dark mode toggle
//  has to repaint them all
void PenToolbar::refreshDisplayColors() {
  rebuildGrids();
  updateSingles();
  updateWidthPopup();
}

// The swatches are the user's picks, the theme only the menu they were picked from - so the row is never
//  replaced because it does not belong to the document's theme.  It used to be (literal colours, "every
//  swatch a member of this theme or reseed"), and since another theme has none of this one's colours,
//  opening or switching to a document with another theme threw the user's row away, and a swatch edited
//  there was thrown away again by the next document (pen-storage.md).  Now each swatch is a slot and
//  shows each theme's own colour; nothing is reseeded except an empty row, or once, a legacy list.
void PenToolbar::refreshPalette() {
  const Palette *pal = docPalette();
  themed = pal && !pal->families.empty();
  if (themed) {
    // a literal that is exactly one of this theme's colours is that slot: a legacy list's colours, and
    //  a custom colour that landed on the palette
    for (ColorRef &ref : swatches) {
      if (!ref.isSlot())
        ref = ColorRef::inPalette(pal, ref.literal);
    }
    // Seeding: an empty row, or a legacy list in which no family made it (the old black/red/green/blue
    //  default has only the neutral).  Not when off-palette colours are allowed, where a custom swatch
    //  is legal, and only for the first themed document a legacy list meets - after that it is the
    //  user's row.
    bool anyFamily = false;
    for (const ColorRef &ref : swatches)
      anyFamily = anyFamily || ref.family >= 0;
    if (swatches.empty() || (swatchesLegacy && !anyFamily && !offPaletteAllowed()))
      swatches = defaultThemeSwatches(pal);
    swatchesLegacy = false;
    // what each slot is in this theme, kept as its fallback for a document with no theme (and so a
    //  config read by a build without slots still finds sensible colours)
    for (ColorRef &ref : swatches) {
      if (ref.isSlot())
        ref.literal = ref.resolve(pal);
    }
  }
  swatchRecipe = pal ? pal->recipe : PaletteRecipe();
  swatchRecipeValid = pal != NULL;
  rebuildGrids();
}

bool PenToolbar::syncPalette() {
  const Palette *pal = docPalette();
  if (swatchRecipeValid && pal && pal->recipe == swatchRecipe
      && themed == !pal->families.empty())
    return false;
  refreshPalette();
  return true;
}

int PenToolbar::addSwatchColor(Color color) {
  int idx = -1;
  for (size_t ii = 0; ii < swatches.size() && idx < 0; ++ii) {
    if (swatchColor(ii) == color)
      idx = int(ii);
  }
  if (idx < 0) {
    swatches.push_back(ColorRef::inPalette(themed ? docPalette() : NULL, color));
    idx = int(swatches.size()) - 1;
  }
  rebuildGrids();
  colorPicker->setColor(toolColor(swatchColor(idx)));
  updateColor();
  return idx;
}

// Replaces one swatch in place, keeping its position on the row - the edit route must never grow the
//  row, which is the thing it exists to be able to undo.
void PenToolbar::setSwatchColor(int idx, Color color) {
  if (idx < 0 || idx >= int(swatches.size()))
    return;
  swatches[idx] = ColorRef::inPalette(themed ? docPalette() : NULL, color);
  rebuildGrids();
  colorPicker->setColor(toolColor(swatchColor(idx)));
  updateColor();
}

// The custom-color route: the hex/slider popup, on an appended swatch (editIdx < 0) or on an existing
//  one. Reached from the end of the theme grid rather than directly, so the theme's own colors are
//  always the first answer offered and a custom color is the deliberate second step.
void PenToolbar::openCustomColor(int editIdx) {
  closeAutoClosePopup(palettePopup);
  int idx = editIdx >= 0 && editIdx < int(swatches.size())
      ? editIdx : addSwatchColor(colorPicker->color());
  // rebuildGrids() (via addSwatchColor) resets colorPopupIdx, so this must come after it
  colorPopupIdx = idx;
  colorPopupPicker->setColor(swatchColor(idx));
  openAutoClosePopup(colorPopup);
}

void PenToolbar::openPaletteGrid(int editIdx) {
  bool editing = editIdx >= 0 && editIdx < int(swatches.size());
  const Palette *pal = docPalette();
  if (!pal || pal->families.empty()) {
    // no theme: there is no grid to show, so both routes fall through to the color editor
    openCustomColor(editing ? editIdx : -1);
    return;
  }
  paletteEditIdx = editing ? editIdx : -1;
  paletteHeader->setVisible(editing);
  // the row must keep at least one swatch, as the pen's color has to come from somewhere
  paletteDeleteBtn->setEnabled(editing && swatches.size() > 1);

  fillColorGrid(paletteGrid, [this](Color c) {
    int idx = paletteEditIdx;
    closeAutoClosePopup(palettePopup);
    if (idx >= 0)
      setSwatchColor(idx, c);
    else
      addSwatchColor(c);
  }, [this]() { openCustomColor(paletteEditIdx); });
  openAutoClosePopup(palettePopup);
}

// The theme's colors as a grid, plus a trailing "custom color" cell; shared by the "+" and the single
//  swatch, which differ only in what a pick does.
void PenToolbar::fillColorGrid(Widget *grid, const std::function<void(Color)> &onPick,
    const std::function<void()> &onCustom) {
  const Palette *pal = docPalette();
  if (!pal)
    return;
  SvgGui *gui = window() ? window()->gui() : NULL;
  if (gui)
    gui->deleteContents(grid);
  // Bases only. Offering each family's dark variant too was tried and measured: it is better on light
  //  paper (17 cells at min pairwise dE 0.067 against 13 cells at 0.041) and much worse on dark, where
  //  the generator's `dL = min(0.92, L + 0.13)` clamps a dark onto its own base and the grid falls to
  //  0.014 - visually duplicate swatches. The variants stay reachable through restyle, which preserves
  //  them; they are just not worth a cell here.
  std::vector<Color> offer;
  offer.push_back(pal->neutral);
  for (const PaletteFamily &fam : pal->families)
    offer.push_back(fam.base);
  // A cell smaller than the toolbar's own swatches: this is a grid to scan, not a row to hit
  //  repeatedly, so density matters more than target size here.
  std::string cellSVG = fstring(R"#(
    <g class="toolbutton" layout="box">
      <rect class="background" width="%g" height="%g"/>
      <circle class="btn-color" cx="%g" cy="%g" r="%g"/>
    </g>
  )#", double(PALETTE_CELL), double(PALETTE_CELL), double(PALETTE_CELL/2),
      double(PALETTE_CELL/2), double(PALETTE_DOT));

  int cell = 0;
  auto addCell = [grid, &cell](Button *btn) {
    if (cell > 0 && cell % PALETTE_GRID_COLS == 0)
      btn->node->setAttribute("flex-break", "before");
    btn->setMargins(0);
    grid->addWidget(btn);
    ++cell;
  };
  for (Color c : offer) {
    Button *btn = new Button(loadSVGFragment(cellSVG.c_str()));
    btn->selectFirst(".btn-color")->node->setAttr<color_t>("fill", ScribbleApp::displayColor(toolColor(c)).color);
    setupTooltip(btn, colorToHex(c).c_str());
    btn->onClicked = [onPick, c]() { onPick(c); };
    addCell(btn);
  }
  // ...and the escape hatch, last, so it reads as "or something else"
  Button *customBtn = createToolbutton(
      SvgGui::useFile(":/icons/ic_menu_add_color.svg"), _("Custom Color"));
  customBtn->onClicked = onCustom;
  addCell(customBtn);
}

// filter to help reduce creation of unnecessary undo items
void PenToolbar::trackEditFocus(Widget *field) {
  field->addHandler([this](SvgGui *gui, SDL_Event *event) {
    if (event->type == SvgGui::FOCUS_GAINED)
      changesSinceFocused = 0;
    else if (event->type == SvgGui::FOCUS_LOST)
      changesSinceFocused = -1;
    return false; // continue
  });
}

// a drag scrubbing a spin box is one edit: the first change makes an undo item and the rest replace it
//  (as the changes of one focus do).  Not while the field is being typed in, which has its own run
void PenToolbar::trackScrub(SpinBox *spin) {
  spin->onScrubBegin = [this]() { changesSinceFocused = 0; };
  spin->onScrubEnd = [this]() { changesSinceFocused = -1; };
}

// the menu a single control sits in (the selection popup), or NULL on a toolbar row
static Widget *enclosingMenu(Widget *widget) {
  for (Widget *ancestor = widget->parent(); ancestor; ancestor = ancestor->parent()) {
    if (ancestor->node->hasClass("menu"))
      return ancestor;
  }
  return NULL;
}

// Closes the popups opened from `btn`, but not the menu `btn` sits in.  closeAutoClosePopup() closes
//  every open menu, which inside the selection popup would take the selection popup down with it.
static void closePopupsFrom(Button *btn) {
  SvgGui *gui = btn->window() ? btn->window()->gui() : NULL;
  if (gui)
    gui->closeMenus(btn);
}

// setupAutoClosePopup(), except that a press elsewhere in the menu holding `btn` closes only this popup
//  and then goes on to what was pressed - the selection popup's other items stay usable with one of
//  these open.  A press on `btn` itself is swallowed: it only closes the popup, where its click would
//  otherwise open it straight back up.
static void setupSinglePopup(ArrowPopup *popup, Button *btn) {
  popup->isPressedGroupContainer = true;
  popup->addHandler([btn](SvgGui *gui, SDL_Event *event) {
    if (event->type != SvgGui::OUTSIDE_PRESSED && event->type != SvgGui::OUTSIDE_MODAL)
      return false;
    Widget *target = static_cast<Widget *>(event->user.data2);
    Widget *menu = enclosingMenu(btn);
    if (menu && target && target->isDescendantOf(menu))
      gui->closeMenus(btn);
    else
      gui->closeMenus();
    bool onBtn = target && target->isDescendantOf(btn);
    return event->type == SvgGui::OUTSIDE_PRESSED || onBtn;
  });
}

Widget *PenToolbar::createSingleSwatch(std::function<void(Color)> onPicked) {
  singleSwatches.emplace_back(new SingleSwatch());
  singlesDashStyle = -2;  // drawn by the next refresh, which would otherwise skip updateSingles()
  SingleSwatch *sw = singleSwatches.back().get();
  sw->onPicked = onPicked;
  sw->btn = new Button(compactColorBtnNode->clone());
  sw->btn->setMargins(0);  // the swatch cell already includes the mockup's spacing
  setupTooltip(sw->btn, _("Color"));
  sw->btn->onClicked = [this, sw]() { openSingleSwatch(sw); };

  sw->palettePopup = createArrowPopup(Menu::VERT_LEFT);
  sw->palettePopup->selectFirst(".child-container")->setMargins(8);  // as for palettePopup
  sw->paletteGrid = createRow({}, "0 0", "flex-start");
  sw->paletteGrid->node->setAttribute("flex-wrap", "wrap");
  sw->paletteGrid->node->setAttribute("margin", "4 4");
  sw->palettePopup->addWidget(sw->paletteGrid);
  setupSinglePopup(sw->palettePopup, sw->btn);

  // the custom color editor, as for a saved swatch, but setting the pen directly
  sw->customPopup = createArrowPopup(Menu::VERT_LEFT);
  ColorSliders *sliders = new ColorSliders(new SvgG());
  sw->customPicker = createColorEditBox(true, sliders);
  sw->customPicker->setMargins(0, 0, 0, 4);
  sw->customPicker->onColorChanged = [this, sw](Color c) { pickSingleSwatch(sw, c); };
  Widget *tabs = createTabBar({"RGB", "HSV"}, [sliders](int tabnum) {
    sliders->setVisibleGroup(tabnum != 0);
  });
  tabs->setMargins(12, 0, 0, 0);
  Widget *title = createTitledRow(_("Color"), sw->customPicker);
  title->selectFirst(".row-text")->node->addClass("color-popup-title");
  sw->customPopup->addWidget(title);
  sw->customPopup->addWidget(tabs);
  sw->customPopup->addWidget(sliders);
  setupSinglePopup(sw->customPopup, sw->btn);

  Widget *group = createRow();
  group->node->setAttribute("box-anchor", "");
  group->addWidget(sw->btn);
  group->addWidget(sw->palettePopup);
  group->addWidget(sw->customPopup);
  updateSingles();
  return group;
}

void PenToolbar::openSingleSwatch(SingleSwatch *sw) {
  if (sw->palettePopup->isVisible() || sw->customPopup->isVisible()) {
    closePopupsFrom(sw->btn);
    return;
  }
  closePopupsFrom(sw->btn);  // a sibling's popup, if one is open
  auto openCustom = [this, sw]() {
    closePopupsFrom(sw->btn);
    sw->customPicker->setColor(pen.color);
    openAutoClosePopup(sw->customPopup);
  };
  const Palette *pal = docPalette();
  // no theme: no grid to show, so straight to the color editor, as the "+" does
  if (!pal || pal->families.empty()) {
    openCustom();
    return;
  }
  fillColorGrid(sw->paletteGrid, [this, sw](Color c) {
    closePopupsFrom(sw->btn);
    pickSingleSwatch(sw, toolColor(c));
  }, openCustom);
  openAutoClosePopup(sw->palettePopup);
}

// updateColor() does the snapping and, in SELECTION_MODE, recolors the selection
void PenToolbar::pickSingleSwatch(SingleSwatch *sw, Color color) {
  colorPicker->setColor(color);
  updateColor();
  if (sw->onPicked)
    sw->onPicked(pen.color);
}

Widget *PenToolbar::createSingleWidth(std::function<void()> onWidthChanged, bool selectionOnly) {
  singleWidths.emplace_back(new SingleWidth());
  singlesDashStyle = -2;  // drawn by the next refresh, which would otherwise skip updateSingles()
  SingleWidth *sw = singleWidths.back().get();
  sw->onChanged = onWidthChanged;
  sw->selectionOnly = selectionOnly;
  // the draw row's thickness cell, with a longer line so that a dash pattern has room to show
  std::string btnSVG = fstring(R"#(
    <g class="toolbutton swatch-btn" layout="box">
      <rect class="background" width="%g" height="%g"/>
      <line class="icon width-line" x1="%g" y1="%g" x2="%g" y2="%g"
          fill="none" stroke="currentColor" stroke-width="1" stroke-linecap="round"/>
    </g>
  )#", 56*floatUIScale, 64*floatUIScale, 12*floatUIScale, 32*floatUIScale, 44*floatUIScale, 32*floatUIScale);
  sw->btn = new Button(loadSVGFragment(btnSVG.c_str()));
  sw->btn->setMargins(0);
  setupTooltip(sw->btn, _("Width"));
  sw->btn->onClicked = [this, sw]() { openSingleWidth(sw); };

  sw->popup = createArrowPopup(Menu::VERT_LEFT);
  // the presets, filled in on each open since the list can change in between (see openSingleWidth)
  sw->presetRow = createRow({}, "0 0", "flex-start");
  sw->popup->addWidget(sw->presetRow);
  sw->spin = createTextSpinBox(1.25, 0.01, 0, 200, ABSOLUTE_WIDTH_FORMAT);
  // spinWidth always holds the same value as this one (setSingleWidth), so its stepping applies as is
  sw->spin->onStep = spinWidth->onStep;
  sw->spin->onValueChanged = [this, sw](Dim width) {
    if (showsPenWidth(width))
      sw->spin->setValue(pen.width);  // Return without an edit, as for spinWidth
    else
      setSingleWidth(sw, width);
  };
  trackEditFocus(sw->spin);
  trackScrub(sw->spin);
  sw->spinRow = createTitledRow(_("Width"), sw->spin);
  sw->popup->addWidget(sw->spinRow);

  // solid, dashed, dotted: each drawn as what it gives, at a thickness where the pattern reads
  const char *titles[] = {_("Solid"), _("Dashed"), _("Dotted")};
  const Dim iconWidth = 3;
  Widget *dashRow = createRow({}, "0 0", "flex-start");
  for (int style = ScribblePen::DASH_SOLID; style <= ScribblePen::DASH_DOTTED; ++style) {
    Dim dash, gap;
    ScribblePen::dashFor(style, iconWidth, &dash, &gap);
    std::string dashAttr = style == ScribblePen::DASH_SOLID ? ""
        : fstring("stroke-dasharray=\"%g %g\"", dash, gap);
    std::string iconSVG = fstring(R"#(
      <g class="toolbutton swatch-btn" layout="box">
        <rect class="background" width="60" height="34"/>
        <line class="icon" x1="10" y1="17" x2="50" y2="17"
            fill="none" stroke="currentColor" stroke-width="%g" stroke-linecap="round" %s/>
      </g>
    )#", iconWidth, dashAttr.c_str());
    Button *btn = new Button(loadSVGFragment(iconSVG.c_str()));
    btn->setMargins(0);
    setupTooltip(btn, titles[style]);
    btn->onClicked = [this, sw, style]() {
      setDashStyle(style);
      if (sw->onChanged)
        sw->onChanged();
    };
    dashRow->addWidget(btn);
    sw->dashBtns[style] = btn;
  }
  sw->popup->addWidget(createTitledRow(_("Line"), dashRow));
  setupSinglePopup(sw->popup, sw->btn);

  Widget *group = createRow();
  group->node->setAttribute("box-anchor", "");
  group->addWidget(sw->btn);
  group->addWidget(sw->popup);
  updateWidthPopup();  // the spin box's limits and label for the width's unit
  updateSingles();
  return group;
}

void PenToolbar::openSingleWidth(SingleWidth *sw) {
  if (sw->popup->isVisible()) {
    closePopupsFrom(sw->btn);
    return;
  }
  closePopupsFrom(sw->btn);  // a sibling's popup, if one is open
  // the presets are those of the tool in hand, which differ per tool and change as they are edited
  SvgGui *gui = sw->btn->window() ? sw->btn->window()->gui() : NULL;
  if (gui)
    gui->deleteContents(sw->presetRow);
  sw->presets.clear();
  bool relwidths = relativeWidths();
  for (size_t ii = 0; ii < activeWidths().size(); ++ii) {
    Dim width = presetWidth(ii);  // a selection's presets are absolute even while the pen's are not
    Button *btn = new Button(compactWidthBtnNode->clone());
    btn->containerNode()->selectFirst(".width-line")->setAttr("stroke-width", widthPreview(width));
    btn->setMargins(0);
    btn->onClicked = [this, sw, width]() { setSingleWidth(sw, width); };
    setupTooltip(btn, relwidths ? fstring(_("Pen width: %.2g line heights"), width).c_str()
                                : fstring(_("Pen width: %.1f"), width).c_str());
    sw->presetRow->addWidget(btn);
    sw->presets.push_back(btn);
  }
  updateSingles();
  openAutoClosePopup(sw->popup);
}

// through spinWidth and updateWidth(), which resize the selection in SELECTION_MODE
void PenToolbar::setSingleWidth(SingleWidth *sw, Dim width) {
  // the selection popup's item with the toolbar on the pen (the selection went while the popup was up,
  //  or a focus-lost commit arrived after it closed): the width was meant for ink, never for the pen
  if (settingPen || (sw->selectionOnly && mode != SELECTION_MODE)) {
    sw->spin->setValue(pen.width);
    return;
  }
  spinWidth->setValue(width);
  updateWidth();
  if (sw->onChanged)
    sw->onChanged();
}

void PenToolbar::updateSingles() {
  singlesDashStyle = dashStyle;
  for (auto &sw : singleSwatches)
    sw->btn->selectFirst(".btn-color")->node->setAttr<color_t>("fill", ScribbleApp::displayColor(pen.color).color);
  const std::vector<Dim> &widths = activeWidths();
  for (auto &sw : singleWidths) {
    // a selection of mixed widths has none to show, so it gets a hairline
    Dim preview = pen.width > 0 ? widthPreview(pen.width) : floatUIScale;
    SvgNode *line = sw->btn->containerNode()->selectFirst(".width-line");
    line->setAttr("stroke-width", preview);
    if (dashStyle > ScribblePen::DASH_SOLID) {
      Dim dash, gap;
      ScribblePen::dashFor(dashStyle, preview, &dash, &gap);
      line->setAttribute("stroke-dasharray", fstring("%g %g", dash, gap).c_str());
    }
    else
      line->removeAttr("stroke-dasharray");
    // only when it differs: this runs on every edit, including the ones typed into this very box
    if (pen.width > 0 && sw->spin->value() != pen.width)
      sw->spin->setValue(pen.width);
    for (size_t ii = 0; ii < sw->presets.size() && ii < widths.size(); ++ii)
      sw->presets[ii]->setChecked(WidthPresets::sameWidth(presetWidth(ii), pen.width));
    for (int style = ScribblePen::DASH_SOLID; style <= ScribblePen::DASH_DOTTED; ++style)
      sw->dashBtns[style]->setChecked(style == dashStyle);
  }
}

void PenToolbar::setDashStyle(int style) {
  dashStyle = style;
  // a pen carries the pattern itself; a selection's is applied by the app, element by element, since
  //  each is sized by that element's own width
  if (mode != SELECTION_MODE)
    pen.setDashStyle(style);
  updateSelected();
  if (onChanged)
    onChanged(mode == SELECTION_MODE ? DASH_CHANGED : PEN_CHANGED);
}

void PenToolbar::rebuildGrids() {
  closeAutoClosePopup(colorPopup);
  colorPopupIdx = -1;
  // the indices both popups hold are into the list being rebuilt, so neither may outlive it
  closeAutoClosePopup(palettePopup);
  paletteEditIdx = -1;
  colorPalette->clear();
  widthPalette->clear();

  for (size_t ii = 0; ii < swatches.size(); ++ii) {
    Color color = toolColor(swatchColor(ii));
    Button *btn =
        compact ? new Button(compactColorBtnNode->clone()) : createColorBtn();
    btn->selectFirst(".btn-color")->node->setAttr<color_t>("fill", ScribbleApp::displayColor(color).color);
    // setting on <g class=toolbutton gets overridden by toolbutton CSS fill -
    // do we need class=toolbutton?
    btn->onClicked = [this, ii]() { selectColor(int(ii)); };

    // A themed swatch has no "insert current" or "delete": the list is generated, so editing one
    //  entry would be undone by the next rebuild. Leaving the menu wired up would offer an action
    //  that silently does nothing.
    if (!themed) {
      SvgGui::setupRightClick(btn, [this, ii](SvgGui *gui, Widget *w, Point p) {
        contextMenuIdx = ii;
        gui->showContextMenu(colorCtxMenu, p, w);
      });
      setupTooltip(btn, altTooltip(colorToHex(color).c_str(), _("Edit")));
    }
    else
      setupTooltip(btn, altTooltip(
          ii == 0 ? _("Neutral") : colorToHex(color).c_str(), _("Edit")));
    colorPalette->addButton(btn);
    if (compact)
      btn->setMargins(
          0); // the swatch cell already includes the mockup's spacing
  }
  colorMenuDelete->setEnabled(swatches.size() > 1);

  const std::vector<Dim> &widths = activeWidths();
  bool relwidths = relativeWidths();
  for (size_t ii = 0; ii < widths.size(); ++ii) {
    Dim width = presetWidth(ii);
    Button *btn =
        new Button((compact ? compactWidthBtnNode : widthBtnNode)->clone());
    // btn->containerNode()->selectFirst(".width-circle")->setTransform(Transform2D::scaling(sc));
    btn->containerNode()
        ->selectFirst(".width-line")
        ->setAttr("stroke-width", widthPreview(width));
    btn->onClicked = [this, ii]() { selectWidth(int(ii)); };
    setupTooltip(btn, altTooltip(
        relwidths ? fstring(_("Pen width: %.2g line heights"), width).c_str()
                  : fstring(_("Pen width: %.1f"), width).c_str(), _("Edit")));
    widthPalette->addButton(btn);
    if (compact)
      btn->setMargins(0);
  }
  updateSelected();
}

void PenToolbar::setCenterOnLine(bool on) {
  centerLineToggle->setChecked(on);
  pen.setFlag(ScribblePen::CENTER_ON_LINE, on);
  if (onChanged)
    onChanged(PEN_CHANGED);
}

// flat extrudes a quad per input segment and so has no defined direction when the pen is not moving,
//  round sweeps a disc and does not care, chisel is a fixed-aspect nib
void PenToolbar::setPenTip(int index) {
  pen.setFlag(ScribblePen::TIP_MASK, false);
  pen.setFlag(index == 0 ? ScribblePen::TIP_FLAT
      : (index == 2 ? ScribblePen::TIP_CHISEL : ScribblePen::TIP_ROUND), true);
  updatePen();
}

void PenToolbar::setPressurePercent(Dim percent) {
  // setPen() pushing the pen's own (rounded) value into the box, which must not rewrite the pen
  if (percent == std::round(100*pen.pressureSensitivity()))
    return;
  pen.setPressureSensitivity(percent/100);
  updatePen();
}

Color PenToolbar::themeSnapped(Color c) const {
  if (themed && !offPaletteAllowed()) {
    const Palette *pal = docPalette();
    if (pal) {
      int alpha = c.alpha();
      c = pal->nearest(c);
      c.setAlpha(alpha);
    }
  }
  return c;
}

// the offset from the slider or the box; the other control follows
void PenToolbar::setCenterOffset(Dim offset, bool fromSlider) {
  pen.setCenterOffset(offset);
  showCenterOffset(pen.centerOffset(), fromSlider);
  if (onChanged)
    onChanged(PEN_CHANGED);
}

// only shows: never touches the pen or calls onChanged.  keepSlider: the slider is the one being dragged.
void PenToolbar::showCenterOffset(Dim offset, bool keepSlider) {
  if (!keepSlider)
    centerOffsetSlider->setValue((offset + 1)/2);
  spinCenterOffset->setValue(std::round(100*offset));
}

// tapping the already selected preset opens the detail editor for it
void PenToolbar::selectWidth(int idx) {
  if (WidthPresets::sameWidth(presetWidth(idx), pen.width)) {
    widthPopupIdx = idx;
    if (widthPopup->isVisible())
      closeAutoClosePopup(widthPopup);
    else
      openAutoClosePopup(widthPopup);
    return;
  }
  closeAutoClosePopup(widthPopup);
  widthPopupIdx = idx;
  spinWidth->setValue(presetWidth(idx));
  updateWidth();
}

// Tapping the already selected swatch opens the theme's grid on it: the same menu the "+" gives, plus
//  cancel and delete, so a swatch added by mistake can be replaced or taken back where it sits.
void PenToolbar::selectColor(int idx) {
  if (idx < 0 || idx >= int(swatches.size()))
    return;
  if (toolColor(swatchColor(idx)) == pen.color) {
    if (palettePopup->isVisible() || colorPopup->isVisible()) {
      closeAutoClosePopup(palettePopup);
      closeAutoClosePopup(colorPopup);
    }
    else
      openPaletteGrid(idx);
    return;
  }
  closeAutoClosePopup(palettePopup);
  closeAutoClosePopup(colorPopup);
  colorPicker->setColor(toolColor(swatchColor(idx)));
  updateColor();
}

void PenToolbar::updateSelected() {
  for (size_t ii = 0;
       ii < colorPalette->items.size() && ii < swatches.size(); ++ii) {
    bool sel = toolColor(swatchColor(ii)) == pen.color;
    colorPalette->items[ii]->setChecked(sel);
    // a circular swatch has no background to tint, so mark the selected one
    // with a ring instead
    Widget *ring = colorPalette->items[ii]->selectFirst(".sel-ring");
    if (ring)
      ring->setVisible(sel);
  }
  const std::vector<Dim> &widths = activeWidths();
  for (size_t ii = 0; ii < widthPalette->items.size() && ii < widths.size(); ++ii)
    widthPalette->items[ii]->setChecked(WidthPresets::sameWidth(presetWidth(ii), pen.width));
  updateSingles();
}

void PenToolbar::saveConfig(ScribbleConfig *cfg) const {
  // Always saved, themed or not: the user's working set, as theme slots and literal colours (ColorRef).
  //  savedColors, the literal list older builds read, is left as it was: it is read only when there is
  //  no savedSwatches, and writing a second copy would be a second source of truth to drift.
  std::vector<std::string> colorStrs;
  for (const ColorRef &ref : swatches)
    colorStrs.emplace_back(ref.serialize());
  cfg->set("savedSwatches", joinStr(colorStrs, ",").c_str());

  // the unit goes into the same string as the numbers, so no save or load can pair them wrongly.  Not
  //  "%.3f" as before: a pen width in line heights is around 0.04, and three decimals of that would
  //  move a preset off the width it was set to, unselecting it after a restart
  cfg->set("savedWidths", savedWidths.serialize().c_str());
  cfg->set("savedMarkerWidths", savedMarkerWidths.serialize().c_str());
  cfg->set("savedEphemeralWidths", savedEphemeralWidths.serialize().c_str());
  cfg->set("savedTapeWidths", savedTapeWidths.serialize().c_str());
}

void PenToolbar::setPen(const ScribblePen &newpen, Mode m, int selDashStyle) {
  // no width edit can start from in here (updateWidth()); restored on every return
  struct SettingPen {
    bool &flag, prev;
    SettingPen(bool &f) : flag(f), prev(f) { flag = true; }
    ~SettingPen() { flag = prev; }
  } settingPenGuard(settingPen);
  mode = m;
  dashStyle = m == SELECTION_MODE ? selDashStyle : newpen.dashStyle();
  widthGroup->setEnabled(true);
  overflowBtn->setEnabled(mode == PEN_MODE);
  overflowBtn->setVisible(!compact && mode != SELECTION_MODE);
  settingsBtn->setVisible(mode == PEN_MODE);

  // each tool keeps its own thickness presets, in its own unit, so switching tools (or loading a pen
  //  whose relative size setting differs) rebuilds the palette rather than just re-checking it
  int tool = drawToolForMode(m);
  // the marker and the tape both cover a line of writing, so both can be centred on it
  centerLineToggle->setVisible(mode == PEN_MODE
      && (tool == ScribbleMode::DRAWTOOL_HIGHLIGHT || tool == ScribbleMode::DRAWTOOL_TAPE));
  centerLineToggle->setChecked(newpen.hasFlag(ScribblePen::CENTER_ON_LINE));
  showCenterOffset(newpen.centerOffset());
  // MainWindow::refreshUI() lands here after every stroke and edit, nearly always with the same pen, and
  //  the full path below rewrites the color box, its sliders and hex text, the width display and every
  //  swatch (~110K instructions).  It is skipped only when the pen and everything else that path draws
  //  from is unchanged: the mode and tool, the document (its palette), and the page's colors and line
  //  height (the width display, relative widths).  This early-out was dead for a long time because
  //  ScribblePen::operator== compared padding bytes; with it working, a caller that changes anything
  //  else the toolbar shows must refresh it itself (refreshPalette, refreshDisplayColors).
  ShownContext context;
  context.doc = ScribbleApp::app ? ScribbleApp::app->activeDoc() : NULL;
  context.mode = mode;
  Page *page = currentPage();
  context.pageColor = page ? page->props.color : Color::WHITE;
  context.ruleColor = page ? page->props.ruleColor : Color(0, 0, 0xFF, 0x9F);
  context.lineHeight = lineHeight();
  if (newpen == pen && tool == widthsTool && shownValid && context == shownContext) {
    // a selection's line style is not part of its pen, so it may still have changed
    if (dashStyle != singlesDashStyle)
      updateSingles();
    else {
      // the one thing updateSingles() reads that is not the pen, the line style or the context: a spin
      //  box left showing something other than the width
      for (auto &sw : singleWidths)
        if (pen.width > 0 && sw->spin->value() != pen.width)
          sw->spin->setValue(pen.width);
    }
    return;
  }
  shownContext = context;
  shownValid = true;
  bool rebuild = tool != widthsTool
      || relativeWidths() != newpen.hasFlag(ScribblePen::WIDTH_RELATIVE);
  widthsTool = tool;
  pen = newpen;
  rebuild = prepareWidths() || rebuild;
  closeAutoClosePopup(widthPopup);
  closeAutoClosePopup(colorPopup);
  colorPicker->setColor(pen.color);
  updateWidthPopup();  // sets the spinbox limits for the width's unit, so it must precede setValue
  spinWidth->setValue(pen.width);
  cbSnaptoGrid->setChecked(pen.hasFlag(ScribblePen::SNAP_TO_GRID));
  cbLineDrawing->setChecked(pen.hasFlag(ScribblePen::LINE_DRAWING));
  // a pen carrying neither flag is drawn by StrokedStrokeBuilder, whose cap and join are round - so it
  //  shows as Round, which is what it looks like.  setIndex() does not fire onChanged, unlike
  //  updateIndex(), so this cannot write the pen back to itself.
  comboPenTip->setIndex(pen.hasFlag(ScribblePen::TIP_FLAT) ? 0
      : (pen.hasFlag(ScribblePen::TIP_CHISEL) ? 2 : 1));
  // rounded, so a legacy pen's 0.85 shows as 85% and is not rewritten until the user edits it
  spinPressure->setValue(std::round(100*pen.pressureSensitivity()));
  if (rebuild)
    // refreshPalette() rather than rebuildGrids(): switching to or from the marker changes which
    //  variant the swatches show, so the color list itself has to be rebuilt, not just redrawn
    refreshPalette();
  else
    updateSelected();
}

// void PenToolbar::dragWidth(int delta)
//{
//   // 1 pixel = 1% change, but done such that only absolute change matters
//   (i.e. 1,1 gives same result as 2) pen.width = MIN(Dim(200),
//   Dim(pen.width*pow(1.01, delta)));
//   // this will result in call to updatePen()
//   spinWidth->setValue(pen.width);
// }

#if SUMI_QT_HOST
void PenToolbar::hostSetColor(Color color) {
  colorPicker->setColor(color);
  updateColor();
}

void PenToolbar::hostPickSwatch(int idx) {
  if (idx < 0 || idx >= int(swatches.size()))
    return;
  colorPicker->setColor(toolColor(swatchColor(idx)));
  updateColor();
}

// as paletteDeleteBtn, which only the selected swatch reaches; from the Qt swatch menu any swatch can go,
//  and the pen moves only when it was on the one deleted
void PenToolbar::hostDeleteSwatch(int idx) {
  if (idx < 0 || idx >= int(swatches.size()) || swatches.size() <= 1)
    return;
  bool wasPen = toolColor(swatchColor(idx)) == pen.color;
  swatches.erase(swatches.begin() + idx);
  rebuildGrids();
  int next = std::min(idx, int(swatches.size()) - 1);
  if (wasPen && next >= 0) {
    colorPicker->setColor(toolColor(swatchColor(next)));
    updateColor();
  }
}

// colorCtxMenu's Insert Current
void PenToolbar::hostInsertCurrent(int idx) {
  for (size_t ii = 0; ii < swatches.size();) {
    if (toolColor(swatchColor(ii)) == pen.color) {
      swatches.erase(swatches.begin() + ii);
      if (int(ii) <= idx)
        --idx;
    }
    else
      ++ii;
  }
  int pos = std::max(0, std::min(idx + 1, int(swatches.size())));
  swatches.insert(swatches.begin() + pos, ColorRef::inPalette(themed ? docPalette() : NULL, pen.color));
  rebuildGrids();
}

std::vector<Color> PenToolbar::hostThemeColors() const {
  std::vector<Color> offer;
  const Palette *pal = docPalette();
  if (!pal || pal->families.empty())
    return offer;
  offer.push_back(pal->neutral);
  for (const PaletteFamily &fam : pal->families)
    offer.push_back(fam.base);
  return offer;
}

void PenToolbar::hostSetWidth(Dim width, int presetIdx) {
  if (settingPen)
    return;
  if (mode == PEN_MODE && presetIdx >= 0 && presetIdx < int(activeWidths().size())) {
    widthPopupIdx = presetIdx;
    hostEditingPreset = true;
  }
  spinWidth->setValue(width);
  updateWidth();
  hostEditingPreset = false;
}

void PenToolbar::hostSetWidthText(const char* text, int presetIdx) {
  char* end = NULL;
  Dim shown = strtod(text, &end);
  if (end == text)
    return;
  bool rel = relativeWidths();
  Dim width = shown/(rel ? RELATIVE_WIDTH_PERCENT : 1);
  width = std::max(WidthPresets::minWidth(rel), std::min(WidthPresets::maxWidth(rel), width));
  // Return on an unedited width re-parses the rounded text: no edit, the pen keeps its exact width
  if (showsPenWidth(width))
    return;
  hostSetWidth(width, presetIdx);
}

void PenToolbar::hostStepWidth(int steps, int presetIdx) {
  if (spinWidth->onStep)
    hostSetWidth(spinWidth->onStep(steps), presetIdx);
}

std::string PenToolbar::hostWidthText(Dim width) const {
  bool rel = relativeWidths();
  return fstring(rel ? RELATIVE_WIDTH_FORMAT : ABSOLUTE_WIDTH_FORMAT, width*(rel ? RELATIVE_WIDTH_PERCENT : 1));
}

const char* PenToolbar::hostWidthLabel() const {
  return relativeWidths() ? _("% of line") : _("Width");
}

int PenToolbar::hostPenTip() const {
  return pen.hasFlag(ScribblePen::TIP_FLAT) ? 0 : (pen.hasFlag(ScribblePen::TIP_CHISEL) ? 2 : 1);
}

void PenToolbar::hostSetPenTip(int index) {
  comboPenTip->setIndex(index);
  setPenTip(index);
}

bool PenToolbar::hostCenterOffered() const {
  return mode == PEN_MODE
      && (widthsTool == ScribbleMode::DRAWTOOL_HIGHLIGHT || widthsTool == ScribbleMode::DRAWTOOL_TAPE);
}

void PenToolbar::hostSetSnapToGrid(bool on) {
  cbSnaptoGrid->setChecked(on);
  updatePen();
}

void PenToolbar::hostSetDrawLines(bool on) {
  cbLineDrawing->setChecked(on);
  updatePen();
}

// a pen flag like Center on Line's: written here, saved with the tool's pen (toolModes) like every other
//  flag.  Kept when the tip changes (setPenTip clears TIP_MASK only), so it comes back with the chisel.
void PenToolbar::hostSetTiltNib(bool on) {
  if (mode != PEN_MODE || pen.hasFlag(ScribblePen::TIP_TILT) == on)
    return;
  pen.setFlag(ScribblePen::TIP_TILT, on);
  if (onChanged)
    onChanged(PEN_CHANGED);
}

// the one writer of a pen's nib angle; kept with the pen whatever its tip, like TIP_TILT, so it comes
//  back with the chisel.  Offered whatever Tilt the chisel says (greyed out while it is on, in the UI only)
void PenToolbar::hostSetNibAngle(Dim degrees) {
  Dim angle = ScribblePen::normalizedNibAngle(degrees);
  if (mode != PEN_MODE || pen.nibAngle == angle)
    return;
  pen.nibAngle = angle;
  if (onChanged)
    onChanged(PEN_CHANGED);
}
#endif

void PenToolbar::updateColor() {
  pen.color = colorPicker->color();
  // The reluctance (COLORS_SPEC.md §6.1): a color typed into the hex box or dialled on the sliders is
  //  answered with the nearest thing that belongs to the theme rather than refused. Snapping happens
  //  here, after the picker has reported, so every route into the pen color goes through it.
  // The picker is only pushed back if the value actually moved, or setColor() would re-enter this.
  if (themed && !offPaletteAllowed()) {
    const Palette *pal = docPalette();
    if (pal) {
      // alpha is the marker's business, not the palette's, so it is carried across; and the marker's
      //  vivid swatch colors count as members, or a tap on one would snap it off its own swatch
      Color snapped = snapThemedPenColor(*pal, pen.color,
          mode == PEN_MODE && widthsTool == ScribbleMode::DRAWTOOL_HIGHLIGHT);
      if (!(snapped == pen.color)) {
        pen.color = snapped;
        colorPicker->setColor(snapped);
      }
    }
  }
  updateSelected();
  updateWidthPopup();  // the relative size display draws its stroke in the pen color
  if (onChanged)
    onChanged(COLOR_CHANGED | (changesSinceFocused > 0 ? UNDO_PREV : 0));
  if (changesSinceFocused >= 0)
    ++changesSinceFocused;
}

// The one place a pen's width is written from (pen-and-tools.md, "Pen width is written in one place"):
//  the spin box, a preset tap and the shape row's width all end here, and only this sends WIDTH_CHANGED,
//  the only change the app takes a pen's width from.
void PenToolbar::updateWidth() {
  // a focus-lost commit fired by setPen() closing the width popup: `pen` is already the next pen (or
  //  the selection's), and the typed number belongs to neither - this is how a width typed for the pen
  //  became the marker's, in line heights
  if (settingPen) {
    spinWidth->setValue(pen.width);
    return;
  }
  pen.width = spinWidth->value();
  // a pen's dash pattern is sized by its width (a selection's is rescaled element by element)
  if (mode != SELECTION_MODE)
    pen.setDashStyle(dashStyle);
  // editing the pen's width while the detail popup is open redefines that preset.  Only the pen's: with
  //  the row on a selection (the select tool in hand) the ringed preset opens the same editor, and a width
  //  stepped, scrubbed or typed there is the selection's.  It used to redefine the pen's preset too, from
  //  the stroke's absolute width divided by the selection's line height, so the next tap on that preset
  //  gave the pen a width nobody set for it - a relative pen 5% wide came back 4.5% after a step on a
  //  selection, with Relative size on the whole time (docs/agent/pen-storage.md)
  bool presetEditorOpen = widthPopup->isVisible();
#if SUMI_QT_HOST
  presetEditorOpen = presetEditorOpen || hostEditingPreset;
#endif
  if (mode == PEN_MODE && presetEditorOpen && widthPopupIdx >= 0 &&
      widthPopupIdx < int(activeWidths().size())) {
    // in the list's own unit (a legacy unit-less list takes the pen's)
    activePresets().setFrom(widthPopupIdx, pen.width, relativeWidths(), lineHeight());
    widthPalette->items[widthPopupIdx]
        ->containerNode()
        ->selectFirst(".width-line")
        ->setAttr("stroke-width", widthPreview(pen.width));
  }
  updateSelected();
  updateWidthPopup();

  if (onChanged)
    onChanged(WIDTH_CHANGED | (changesSinceFocused > 0 ? UNDO_PREV : 0));
  if (changesSinceFocused >= 0)
    ++changesSinceFocused;
}

void PenToolbar::updatePen() {
  pen.setFlag(ScribblePen::SNAP_TO_GRID, cbSnaptoGrid->isChecked());
  pen.setFlag(ScribblePen::LINE_DRAWING, cbLineDrawing->isChecked());

  if (onChanged)
    onChanged(PEN_CHANGED);
}

// which tool's presets belong on the row: only a pen has a draw tool, so a selection's
//  width falls back to the plain pen's list, which is the one in absolute units by default
int PenToolbar::drawToolForMode(Mode m) const {
  ScribbleMode *scribbleMode =
      ScribbleApp::app ? ScribbleApp::app->scribbleMode : NULL;
  return m == PEN_MODE && scribbleMode ? scribbleMode->drawTool
                                       : int(ScribbleMode::DRAWTOOL_PEN);
}

WidthPresets& PenToolbar::activePresets() {
  switch (widthsTool) {
  case ScribbleMode::DRAWTOOL_HIGHLIGHT: return savedMarkerWidths;
  case ScribbleMode::DRAWTOOL_EPHEMERAL: return savedEphemeralWidths;
  case ScribbleMode::DRAWTOOL_TAPE: return savedTapeWidths;
  default: return savedWidths;
  }
}

const WidthPresets& PenToolbar::activePresets() const {
  return const_cast<PenToolbar*>(this)->activePresets();
}

std::vector<Dim>& PenToolbar::activeWidths() { return activePresets().widths; }

const std::vector<Dim>& PenToolbar::activeWidths() const { return activePresets().widths; }

Dim PenToolbar::presetWidth(size_t idx) const {
  return activePresets().inUnit(idx, relativeWidths(), lineHeight());
}

// A preset list's numbers mean nothing without its unit, so the list carries one (WidthPresets).  Lists
//  start empty and are seeded here, once the tool is in hand and its unit is known: a fixed default in
//  the config could only be in one unit.  Only the Relative size toggle converts a list
//  (setRelativeWidth()); a list in another unit than the pen shown - in any mode - is left as it is and
//  read through presetWidth(), which resolves it against the current line height without writing it.
//  Converting it in place here was a round trip through two line heights: at start-up the toolbar was
//  shown a placeholder absolute pen, the relative list went into units at the untitled page's line
//  height and came back at the reopened document's, a few percent off each start (pen-storage.md).
bool PenToolbar::prepareWidths() {
  WidthPresets &presets = activePresets();
  Dim lh = lineHeight();
  bool changed = false;
  if (presets.unit == WidthPresets::UNIT_UNKNOWN) {
    // a list saved before the unit was: the pairing the old code assumed, with that tool's own pen (the
    //  stored one, not whatever the toolbar is showing).  Only the unit is set; no number changes.
    ScribbleMode *scribbleMode = ScribbleApp::app ? ScribbleApp::app->scribbleMode : NULL;
    bool toolRelative = scribbleMode ? scribbleMode->penForDrawTool(widthsTool).hasFlag(ScribblePen::WIDTH_RELATIVE)
        : (mode == PEN_MODE && relativeWidths());
    presets.convertTo(toolRelative, lh);
    changed = true;
  }
  bool marker = widthsTool == ScribbleMode::DRAWTOOL_HIGHLIGHT;
  bool tape = widthsTool == ScribbleMode::DRAWTOOL_TAPE;
  // MARKER_WIDTHS and TAPE_WIDTHS are line heights, DEFAULT_WIDTHS document units
  return presets.normalize(marker ? MARKER_WIDTHS : (tape ? TAPE_WIDTHS : DEFAULT_WIDTHS), marker || tape, lh)
      || changed;
}

// A marker stroke is its family at another alpha (Palette::indexOf ignores alpha), so this maps a
//  swatch to the highlighter variant of whatever family it belongs to.  The saved list itself is left
//  in ink colors: it is shared by every tool, and storing it per tool would mean the user's picks
//  splitting into three lists that drift apart.
// Off-palette colors are passed through untouched apart from the marker's alpha - the point of the
//  escape hatch is that the color asked for is the color drawn.
// The vivid marker colors themselves (vividMarker(), MARKER_ALPHA) are in markercolor.h.
Color PenToolbar::toolColor(Color c) const {
  // tape is opaque: its job is to hide what is under it (docs/agent/tape.md)
  if (mode == PEN_MODE && widthsTool == ScribbleMode::DRAWTOOL_TAPE)
    return c.opaque();
  if (widthsTool != ScribbleMode::DRAWTOOL_HIGHLIGHT)
    return c;
  const Palette *pal = themed ? docPalette() : NULL;
  int family = -1, variant = PALETTE_BASE;
  if (pal && pal->indexOf(c, &family, &variant) && family >= 0)
    return vividMarker(pal->families[family].hl, pal->recipe.vividness);
  // the neutral has no highlighter variant of its own (it is exempt from the walk), and neither does
  //  an off-palette color; both simply take the marker's alpha
  Color out = c;
  out.setAlpha(MARKER_ALPHA);
  return out;
}

// Compared as the box shows them - scaled and formatted exactly as updateWidthPopup() set it up - never in
//  the value's own units: a relative width is shown in percent, and 0.4365 shows as "43.6%" (43.65 is
//  43.6499.. in binary) while "%.3g" of 0.4365 itself is "0.437", so Return on an unedited 43.6% read
//  back as an edit and rounded the pen to 0.436 (docs/agent/pen-storage.md).
bool PenToolbar::showsPenWidth(Dim w) const {
  bool rel = relativeWidths();
  Dim scale = rel ? RELATIVE_WIDTH_PERCENT : 1;
  const char *format = rel ? RELATIVE_WIDTH_FORMAT : ABSOLUTE_WIDTH_FORMAT;
  return pen.width > 0 && fstring(format, w*scale) == fstring(format, pen.width*scale);
}

bool PenToolbar::relativeWidths() const {
  return pen.hasFlag(ScribblePen::WIDTH_RELATIVE);
}

// the page being drawn on, which the relative width and the display are both measured against
Page* PenToolbar::currentPage() const {
  ScribbleArea *area = ScribbleApp::app ? ScribbleApp::app->activeArea() : NULL;
  return area ? area->getCurrPage() : NULL;
}

Dim PenToolbar::lineHeight() const {
  Page *page = currentPage();
  // yruling(true) falls back to the blank page ruling, so this is never zero
  if (!page)
    return Page::BLANK_Y_RULING;
  // a selection inside a Paper Patch is measured in the patch's line, as drawing there is
  ScribbleArea *area = ScribbleApp::app->activeArea();
  const Selection *sel = mode == SELECTION_MODE && area ? area->selection() : NULL;
  if (sel && !sel->strokes.empty()) {
    std::vector<Point> centres;
    for (Element *stroke : sel->strokes)
      centres.push_back(stroke->com());
    return page->lineHeightFor(centres);
  }
  return page->yruling(true);
}

// a preset is previewed at the thickness it will actually draw at, so a relative one has to be
//  resolved against the line height first - otherwise every marker preset would be a hairline
Dim PenToolbar::widthPreview(Dim w) const {
  Dim unit = relativeWidths() ? lineHeight() : 1;
  Dim maxw = 0;
  for (size_t ii = 0; ii < activeWidths().size(); ++ii)
    maxw = std::max(maxw, presetWidth(ii)*unit);
  Dim sc = w*unit;
  // every marker preset is well past the cell's cap, so clamping them would draw three identical
  //  bars; once anything in the set exceeds the cap the whole set is scaled down to it instead,
  //  which keeps the presets apart.  A pen's presets are all below the cap, so nothing changes there.
  if (maxw > penWidthPreviewMax)
    sc *= penWidthPreviewMax/maxw;
  sc = std::min(penWidthPreviewMax, sc);  // the width being edited can be past the largest preset
  return compact ? sc*floatUIScale : sc;  // the compact swatch cell is scaled too
}

// The toggle converts the pen's width and its presets between units instead of reinterpreting the
//  numbers, so nothing changes thickness on screen when it is flipped: 0.75 of a 40 unit ruling
//  becomes 30, and 30 becomes 0.75 again.  The presets are one list per tool kept in that tool's
//  current unit rather than two lists per tool, since a second list would have to be kept in step
//  with this one to no benefit - the two are the same set of thicknesses either way.
void PenToolbar::setRelativeWidth(bool relative) {
  // only a pen has a unit (the row is hidden otherwise); setPen() syncing the box must not convert
  if (mode != PEN_MODE || settingPen || relative == pen.hasFlag(ScribblePen::WIDTH_RELATIVE))
    return;
  Dim lh = lineHeight();
  WidthPresets &presets = activePresets();
  // The toggle keeps both renderings of the pen and its presets - the absolute and the relative numbers
  //  - for as long as neither is edited, and flipping it only switches between them.  So off and on again
  //  is exactly what it was, on any ruling, however many times.  Converting back multiplied by the line
  //  height of the page in hand: a pen set to 1.6, turned relative on a 40 unit ruling and back on
  //  another (a blank page is 60, a Paper Patch or another document's paper anything) came back 1.59 or
  //  2.4, its presets with it; and even on the same ruling w/lh*lh is not always w
  //  (docs/agent/pen-storage.md).  A width or preset edit, or another tool, ends the pair.
  bool wasRelative = pen.hasFlag(ScribblePen::WIDTH_RELATIVE);
  RelToggle::Rendering &current = wasRelative ? relToggle.relative : relToggle.absolute;
  RelToggle::Rendering &target = relative ? relToggle.relative : relToggle.absolute;
  if (!(relToggle.valid && relToggle.tool == widthsTool && current.pen == pen.width
      && current.presets == presets.widths)) {
    relToggle.valid = true;
    relToggle.tool = widthsTool;
    current.pen = pen.width;
    current.presets = presets.widths;
    WidthPresets converted = presets;
    converted.convertTo(relative, lh);
    target.pen = relative ? pen.width/lh : pen.width*lh;
    target.presets = converted.widths;
  }
  pen.width = target.pen;
  presets.widths = target.presets;
  presets.unit = relative ? WidthPresets::UNIT_RELATIVE : WidthPresets::UNIT_ABSOLUTE;
  pen.setFlag(ScribblePen::WIDTH_RELATIVE, relative);
  pen.setDashStyle(dashStyle);  // the pattern is in the width's unit
  updateWidthPopup();  // new limits for the new unit, so this must precede setValue
  spinWidth->setValue(pen.width);
  rebuildGrids();
  // both the width and a flag changed, so the whole pen has to go back to the app - WIDTH_CHANGED too,
  //  since the app keeps its own width and unit on anything else
  if (onChanged)
    onChanged(PEN_CHANGED | WIDTH_CHANGED);
}

void PenToolbar::updateWidthPopup() {
  // a selection's width is a number in the document, with no pen to carry the flag
  relWidthRow->setVisible(mode == PEN_MODE);
  cbRelWidth->setChecked(pen.hasFlag(ScribblePen::WIDTH_RELATIVE));
  bool rel = relativeWidths();
  // in line heights, 4 is already absurdly thick and 200 would be nonsense
  spinWidth->setLimits(WidthPresets::minWidth(rel), WidthPresets::maxWidth(rel));
  spinWidth->setDisplay(rel ? RELATIVE_WIDTH_PERCENT : 1, rel ? RELATIVE_WIDTH_FORMAT : ABSOLUTE_WIDTH_FORMAT);
  widthSpinRow->selectFirst(".row-text")
      ->setText(rel ? _("% of line") : _("Width"));
  for (auto &sw : singleWidths) {
    sw->spin->setLimits(WidthPresets::minWidth(rel), WidthPresets::maxWidth(rel));
    sw->spin->setDisplay(rel ? RELATIVE_WIDTH_PERCENT : 1, rel ? RELATIVE_WIDTH_FORMAT : ABSOLUTE_WIDTH_FORMAT);
    sw->spinRow->selectFirst(".row-text")->setText(rel ? _("% of line") : _("Width"));
  }
  // the display is always up, so an absolute width is shown against the ruling too - it is drawn from
  //  the width in line heights either way, which is what the display's scale is
  Page *page = currentPage();
  rulingPreview->node->selectFirst(".page-bg")
      ->setAttr<color_t>("fill", ScribbleApp::displayColor(page ? page->props.color : Color::WHITE).color);
  Color rulecolor = ScribbleApp::displayColor(page ? page->props.ruleColor : Color(0, 0, 0xFF, 0x9F));
  for (SvgNode *rule : rulingPreview->node->select(".rule-line"))
    rule->setAttr<color_t>("stroke", rulecolor.color);
  Widget *penLine = rulingPreview->selectFirst(".pen-line");
  Dim lineheights = rel ? pen.width : pen.width/lineHeight();
  penLine->node->setAttr<color_t>("stroke", ScribbleApp::displayColor(pen.color).color);
  // a stroke wider than the display is clamped rather than allowed to spill out of it
  penLine->node->setAttr("stroke-width", std::min(
      (RULING_PREVIEW_LINES - 1)*RULING_PREVIEW_SPACING, lineheights*RULING_PREVIEW_SPACING));
}
