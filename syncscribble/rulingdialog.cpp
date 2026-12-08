#include "rulingdialog.h"
#include "addpagemenu.h"
#include "ugui/textedit.h"
#include "scribbleapp.h"
#include "mainwindow.h"
#include "touchwidgets.h"
#include "scribbledoc.h"
#include "page.h"


// The page thumbnail.  Beside the controls it can be tall, since the controls already are; above
//  them (the scrolling phone layout) it has to stay small enough to leave the controls visible.
//  Either way it carries a magnifier showing the ruling at the size it will be on screen.
static const Dim PREVIEW_SIDE_W = 240;
static const Dim PREVIEW_SIDE_H = 330;
static const Dim PREVIEW_TOP_W = 120;
static const Dim PREVIEW_TOP_H = 150;

// move to touchwidgets.cpp if needed elsewhere
Widget* createTitledColumn(const char* title, Widget* control1, Widget* control2 = NULL)
{
  Widget* col = createColumn({}, "5 5", "space-between");
  SvgText* titlenode = createTextNode(title);
  titlenode->setAttribute("margin", "4 8 4 0");  // t r b l
  titlenode->setAttribute("box-anchor", "left");
  titlenode->addClass("column-text");
  col->containerNode()->addChild(titlenode);
  col->addWidget(control1);
  if(control2)
    col->addWidget(control2);
  return col;
}

// TODO: don't want to pass in MainWindow ... move getScreenPageDims() somewhere else?
RulingDialog::RulingDialog(ScribbleDoc* doc, const PageProperties* initProps, bool layoutMode)
    : PopupDialog(createPopupDialogNode()), scribbleDoc(doc), newPageMode(initProps != NULL)
{
  Page* currPage = doc->activeArea->getCurrPage();
  props = newPageMode ? *initProps : currPage->getProperties();

  Dim xruling = props.xRuling; //ruleLayer->getXRuling();
  Dim yruling = props.yRuling; //ruleLayer->getYRuling();
  Dim marginLeft = props.marginLeft;  //ruleLayer->getXMargin();
  Color ruleColor = props.ruleColor;  //ruleLayer->getColor();
  // no rule color indicates no rulings, so use a valid value to make things work if user enters custom ruling
  if(ruleColor == Color::INVALID_COLOR)
    ruleColor = Page::DEFAULT_RULE_COLOR;

  int screenw, screenh;
  ScribbleApp::getScreenPageDims(&screenw, &screenh);
  predefSizes[0][0] = props.width;  predefSizes[0][1] = props.height;
  predefSizes[1][0] = screenw;  predefSizes[1][1] = screenh;
  predefSizes[2][0] = screenh;  predefSizes[2][1] = screenw;
  // current ruling
  predefRulings[0][0] = xruling;  predefRulings[0][1] = yruling;
  predefRulings[0][2] = marginLeft;
  predefDotRadii[0] = props.dotRadius;
  initialStaff = props.staff;
  staffPreset = initialStaff;

  clipWarning = new Widget(createTextNode(_("This page size will clip content!")));
  clipWarning->setVisible(false);

  comboPaperSize = createComboBox(
      {_("Current"), _("Screen"), _("Screen (landscape)"), _("Letter"), _("Letter (landscape)"), _("A4"), _("A4 (landscape)")});
  comboPaperSize->onChanged = [this](const char* s){ setPaperType(comboPaperSize->index()); };
  spinWidth = createTextSpinBox(props.width, xruling > 0 ? xruling : 50, 0, 100000);  // step by xruling
  spinWidth->onValueChanged = [this](Dim w){ checkClipping(); updatePreview(); };
  spinHeight = createTextSpinBox(props.height, yruling > 0 ? yruling : 50, 0, 100000);
  spinHeight->onValueChanged = [this](Dim h){ checkClipping(); updatePreview(); };

  // custom ruling cannot be changed - but a page that does not exist yet never has one
  if(currPage->isCustomRuling && !newPageMode)
    comboRuling = createComboBox({_("Custom")});
  else {
    comboRuling = createComboBox({_("Current"), presetName(1), presetName(2), presetName(3),
        presetName(4), presetName(5), presetName(6), presetName(7), presetName(8), presetName(9),
        presetName(10), presetName(11), presetName(12)});
    comboRuling->onChanged = [this](const char* s){ setRuleType(comboRuling->index()); };
  }

  spinXRuling = createTextSpinBox(xruling, 10, 0, 200);
  spinXRuling->onValueChanged = [this](Dim x){ updatePreview(); };
  spinYRuling = createTextSpinBox(yruling, 10, 0, 200);
  spinYRuling->onValueChanged = [this](Dim y){ updatePreview(); };
  spinLeftMargin = createTextSpinBox(marginLeft, 10, 0, 100000);
  spinLeftMargin->onValueChanged = [this](Dim m){ updatePreview(); };
  // 0 draws lines; anything above turns the same X/Y ruling into dots of this radius
  spinDotRadius = createTextSpinBox(props.dotRadius, 0.5, 0, 20, "%g");
  spinDotRadius->onValueChanged = [this](Dim r){ updatePreview(); };

  cbApplyToAll = createCheckBox();
  cbDocDefault = createCheckBox();
  cbGlobalDefault = createCheckBox();
  cbApplyToAll->onToggled = [this](bool){ checkClipping(); };

  pageColorPicker = createColorEditBox(false);
  ruleColorPicker = createColorEditBox();

  Widget* colorbtns = createRow({}, "0 0", "space-between");
  colorbtns->addWidget(createTitledColumn(_("Page Color"), pageColorPicker));
  colorbtns->addWidget(createTitledColumn(_("Rule Color"), ruleColorPicker));

  Widget* dialogBody = selectFirst(".body-container");
  Rect pbbox = ScribbleApp::win->winBounds();
  // ScrollWidget interferes a bit with combobox behavior, so don't use unless necessary
  if(pbbox.height() < 620 || (PLATFORM_MOBILE && pbbox.width() < 620)) {
    Widget* col = createColumn();
    col->node->setAttribute("box-anchor", "hfill");  // vertical scrolling only
    scrollWidget = new ScrollWidget(new SvgDocument(), col);
    scrollWidget->node->setAttribute("box-anchor", "fill");  // use vfill and mBounds.w = 0 for horz auto-size
    dialogBody->node->setAttribute("box-anchor", "fill");
    dialogBody->node->setAttribute("layout", "box");  // change from flex to box
    dialogBody->node->removeAttr("flex-direction");
    dialogBody->node->restyle();  // needed to pick up layout attribute changes
    dialogBody->addWidget(createFillRect());
    dialogBody->addWidget(scrollWidget);
    dialogBody = col;
    setWinBounds(Rect::centerwh(pbbox.center(), 300, std::min(pbbox.height() - 60, Dim(610))));
  }
  auto createIndentRow = [](const char* title, Widget* w)
      { Widget* row = createTitledRow(title, w); row->setMargins(5, 0, 5, 20); return row; };
  dialogBody->setMargins(0, 8);
  bool previewBeside = !scrollWidget;
  previewW = previewBeside ? PREVIEW_SIDE_W : PREVIEW_TOP_W;
  previewH = previewBeside ? PREVIEW_SIDE_H : PREVIEW_TOP_H;
  rulePreview = createRow({}, "8 0", "center");
  rulePreview->addWidget(new Widget(
      AddPageMenu::createPagePreviewNode(props, previewW, previewH, AddPageMenu::screenScale())));
  SvgText* lensCaption = createTextNode(_("Magnified: actual size on screen"));
  lensCaption->addClass("weak");
  Widget* previewCol = createColumn({rulePreview, new Widget(lensCaption)}, "0 0 0 16", "", "top");
  if(previewBeside) {
    // the controls are much taller than wide, so a preview above them left almost no room for it;
    //  beside them it gets the controls' own height
    Widget* bodyRow = createRow({}, "0 0", "", "hfill");
    Widget* controls = createColumn({}, "", "", "top");
    bodyRow->addWidget(controls);
    bodyRow->addWidget(previewCol);
    dialogBody->addWidget(bodyRow);
    dialogBody = controls;
  }
  else
    dialogBody->addWidget(previewCol);
  dialogBody->addWidget(createTitledRow(_("Page size"), comboPaperSize));
  dialogBody->addWidget(createIndentRow(_("Width"), spinWidth));
  dialogBody->addWidget(createIndentRow(_("Height"), spinHeight));
  dialogBody->addWidget(clipWarning);
  dialogBody->addWidget(createTitledRow(_("Ruling"), comboRuling));
  dialogBody->addWidget(createIndentRow(_("X Ruling"), spinXRuling));
  dialogBody->addWidget(createIndentRow(_("Y Ruling"), spinYRuling));
  dialogBody->addWidget(createIndentRow(_("Left Margin"), spinLeftMargin));
  dialogBody->addWidget(createIndentRow(_("Dot Radius"), spinDotRadius));
  if(!newPageMode) {
    const char* strapply = doc->numSelPages > 0 ? "Apply to selected pages" : "Apply to all existing pages";
    dialogBody->addWidget(createTitledRow(_(strapply), cbApplyToAll));
    dialogBody->addWidget(createTitledRow(_("Document default"), cbDocDefault));
    dialogBody->addWidget(createTitledRow(_("Global default"), cbGlobalDefault));
  }
  // The colors come from the document's theme, so choosing them here is the exception - kept behind
  //  Advanced, collapsed, rather than a pair of color pickers in the way of the ruling controls.  A
  //  layout has no colors of its own at all (see AddPageMenu::PageLayout), so there they never appear.
  if(!layoutMode) {
    CheckBox* cbAdvanced = createCheckBox();
    cbAdvanced->onToggled = [this, colorbtns](bool checked){
      if(!scrollWidget)  // height 0: let the dialog size itself to its new contents, as checkClipping does
        setWinBounds(Rect::centerwh(winBounds().center(), winBounds().width(), 0));
      colorbtns->setVisible(checked);
    };
    dialogBody->addWidget(createTitledRow(_("Advanced settings"), cbAdvanced));
  }
  dialogBody->addWidget(colorbtns);
  colorbtns->setVisible(false);

  // color picker has to be added to document before setColor can be called
  pageColorPicker->setColor(props.color);
  ruleColorPicker->setColor(ruleColor);
  pageColorPicker->onColorChanged = [this](Color c){ updatePreview(); };
  ruleColorPicker->onColorChanged = [this](Color c){ updatePreview(); };

  setTitle(newPageMode ? _("New Page") : _("Page Setup"));
  acceptBtn = addButton(_("OK"), [this](){ accept(); finish(ACCEPTED); });
  cancelBtn = addButton(_("Cancel"), [this](){ finish(CANCELLED); });
}

// the preview is rebuilt rather than mutated: it is a handful of SVG nodes, redrawn only when a
//  control changes, so there is nothing to gain from patching attributes in place
void RulingDialog::updatePreview()
{
  SvgGui* gui = window() ? window()->gui() : NULL;
  if(!gui)
    return;  // still being constructed - the initial preview is added directly instead
  PageProperties preview = props;
  preview.width = spinWidth->value();
  preview.height = spinHeight->value();
  preview.xRuling = spinXRuling->value();
  preview.yRuling = spinYRuling->value();
  preview.marginLeft = spinLeftMargin->value();
  preview.dotRadius = spinDotRadius->value();
  preview.staff = staffActive();
  preview.color = pageColorPicker->color();
  preview.ruleColor = ruleColorPicker->color();
  gui->deleteContents(rulePreview);
  rulePreview->addWidget(new Widget(
      AddPageMenu::createPagePreviewNode(preview, previewW, previewH, AddPageMenu::screenScale())));
}

void RulingDialog::checkClipping()
{
  props.width = spinWidth->value();
  props.height = spinHeight->value();
  // a page that does not exist yet has no content to clip
  bool clip = !newPageMode && scribbleDoc->doesClipStrokes(&props, cbApplyToAll->isChecked());
  if(clipWarning->isVisible() == clip)
    return;
  if(!scrollWidget)
    setWinBounds(Rect::centerwh(winBounds().center(), winBounds().width(), 0));
  clipWarning->setVisible(clip);
}

void RulingDialog::accept()
{
  props.width = spinWidth->value();
  props.height = spinHeight->value();
  props.color = pageColorPicker->color();
  props.xRuling = spinXRuling->value();
  props.yRuling = spinYRuling->value();
  props.marginLeft = spinLeftMargin->value();
  props.dotRadius = spinDotRadius->value();
  props.staff = staffPreset;
  props.ruleColor = ruleColorPicker->color();
  finishProps(&props);
  // in new page mode props is the whole result; the page it describes does not exist yet
  if(newPageMode)
    return;
  bool applyall = cbApplyToAll->isChecked();
  bool docdefault = cbDocDefault->isChecked();
  bool globaldefault = cbGlobalDefault->isChecked();
  //if(xruling != predefRulings[0][0] || yruling != predefRulings[0][1]
  //    || marginLeft != predefRulings[0][2] || ruleColor != predefRulings[0][3]) {
  //  props.ruleLayer = new RuleLayer(xruling, yruling, marginLeft, ruleColor);
  //}
  //else if(!applyall && !docdefault && !globaldefault)
  //  props.ruleLayer = NULL;
  scribbleDoc->setPageProperties(&props, applyall, docdefault, globaldefault);
}

// predefined values (0th entry of each combo box is title, hence the decrement of index)

// {width, height}
int RulingDialog::predefSizes[][2] = {
  {0, 0},  // populated with current values
  {0, 0},  // populated based on screen size
  {0, 0},  // populated based on screen size
  {int(8.5 * 150), int(11 * 150)},  // Letter
  {int(11 * 150), int(8.5 * 150)},  // Letter landscape
  {int(8.27 * 150), int(11.7 * 150)},  // A4
  {int(11.7 * 150), int(8.27 * 150)}  // A4 landscape
};

void RulingDialog::setPaperType(int index)
{
  spinWidth->setValue(predefSizes[index][0]);
  spinHeight->setValue(predefSizes[index][1]);
  checkClipping();
  updatePreview();
}

// {x ruling, y ruling, left margin}
unsigned int RulingDialog::predefRulings[][3] = {
  {0, 0, 0},  // populated with current values
  {0, 0, 0},  // plain
  {0, 45, 100},  // wide ruled
  {0, 40, 100},  // medium ruled
  {0, 35, 100},  // narrow ruled
  {35, 35, 35},  // coarse grid
  {30, 30, 30},  // medium grid
  {20, 20, 20},  // fine grid
  // dotted: appended after the grids, since the document list indexes this table by its own 1-7.  Dot
  //  grids have no margin - a red line through a dot grid is exactly what the layout exists to avoid
  {0, 40, 100},  // dotted ruled
  {35, 35, 0},  // coarse dot grid
  {30, 30, 0},  // medium dot grid
  {20, 20, 0},  // fine dot grid
  // music paper: the Y ruling is the height of one staff band (see rulingregion.h), 144 = 12 staves on A4
  {0, 144, 0}  // music staves
};

Dim RulingDialog::predefDotRadii[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 1.5, 1.5, 0};
const int RulingDialog::STAFF_PRESET = 12;

const char* RulingDialog::presetName(int index)
{
  switch(index) {
  case 1: return _("Plain");
  case 2: return _("Wide ruled");
  case 3: return _("Medium ruled");
  case 4: return _("Narrow ruled");
  case 5: return _("Coarse grid");
  case 6: return _("Medium grid");
  case 7: return _("Fine grid");
  case 8: return _("Dotted ruled");
  case 9: return _("Coarse dot grid");
  case 10: return _("Medium dot grid");
  case 11: return _("Fine dot grid");
  case 12: return _("Music staves");
  default: return "";
  }
}

// music paper is a preset, but it also needs a flag the numbers cannot carry; it stays until another
//  preset is chosen, and gives way when a dot radius or an X ruling is entered, which staves have none of
bool RulingDialog::staffActive() const
{
  return staffApplies(staffPreset, spinXRuling->value(), spinYRuling->value(), spinDotRadius->value());
}

bool RulingDialog::staffApplies(bool staffPreset, Dim xRuling, Dim yRuling, Dim dotRadius)
{
  return staffPreset && xRuling <= 0 && dotRadius <= 0 && yRuling > 0;
}

void RulingDialog::finishProps(PageProperties* props)
{
  if(props->width != 0 && props->width < 20) props->width = 20;
  if(props->height != 0 && props->height < 20) props->height = 20;
  props->staff = staffApplies(props->staff, props->xRuling, props->yRuling, props->dotRadius);
  if(props->staff) {
    props->xRuling = 0;
    props->dotRadius = 0;
  }
}

void RulingDialog::setRuleType(int index)
{
  // maybe we should show input fields for x,y offset if clipboard options are selected?
  staffPreset = index == STAFF_PRESET || (index == 0 && initialStaff);
  spinXRuling->setValue(predefRulings[index][0]);
  spinYRuling->setValue(predefRulings[index][1]);
  spinLeftMargin->setValue(predefRulings[index][2]);
  spinDotRadius->setValue(predefDotRadii[index]);
  // A preset is geometry only.  The rule color is the document's (i.e. its theme's), the same color a
  //  theme switch gives existing pages - a preset carrying light-theme blue put blue rules on dark paper.
  if(index > 0)
    ruleColorPicker->setColor(Color::fromArgb(scribbleDoc->cfg->Int("ruleColor")));
  updatePreview();
}

// ---- MarginDialog ----

static const Dim MARGIN_PREVIEW_W = 220;
static const Dim MARGIN_PREVIEW_H = 280;

MarginDialog::MarginDialog(ScribbleDoc* doc)
    : PopupDialog(createPopupDialogNode()), scribbleDoc(doc)
{
  props = doc->activeArea->getCurrPage()->getProperties();
  lineHeight = props.yRuling;
  // starts on the page's real margin; snapping applies once the value is changed or the toggle is turned on
  spinLines = createTextSpinBox(props.marginLeft/lineHeight, 1, 0.25, maxLines(props), "%.2f");
  spinLines->onValueChanged = [this](Dim){ valueChanged(); };
  lastLines = spinLines->value();
  cbSnap = createCheckBox("", true);
  cbSnap->onToggled = [this](bool){ valueChanged(); };
  setupTooltip(cbSnap, _("Snap the margin to whole line heights"));

  preview = createRow({}, "8 0", "center");
  preview->addWidget(new Widget(
      AddPageMenu::createPagePreviewNode(props, MARGIN_PREVIEW_W, MARGIN_PREVIEW_H)));
  SvgText* caption = createTextNode(_("Margin width in line heights"));
  caption->addClass("weak");

  Widget* body = selectFirst(".body-container");
  body->setMargins(0, 8);
  body->addWidget(preview);
  body->addWidget(new Widget(caption));
  body->addWidget(createTitledRow(_("Margin (line heights)"), spinLines));
  body->addWidget(createTitledRow(_("Snap to whole lines"), cbSnap));

  setTitle(_("Change Margin"));
  acceptBtn = addButton(_("OK"), [this](){ accept(); finish(ACCEPTED); });
  cancelBtn = addButton(_("Cancel"), [this](){ finish(CANCELLED); });
  setWinBounds(Rect::centerwh(ScribbleApp::win->winBounds().center(), 0, 0));
}

void MarginDialog::valueChanged()
{
  if(updating)
    return;
  updating = true;
  if(cbSnap->isChecked()) {
    spinLines->setLimits(1, maxLines(props));
    // a step from a fractional value (2.5 -> 3.5) lands on the whole line in its direction, not 3.5 rounded up
    Dim value = spinLines->value();
    if(std::abs(std::abs(value - lastLines) - 1) < 0.01)
      value = value > lastLines ? std::floor(value) : std::ceil(value);
    spinLines->setValue(std::max(Dim(1), std::round(value)));
  }
  else
    spinLines->setLimits(0.25, maxLines(props));
  lastLines = spinLines->value();
  updating = false;
  updatePreview();
}

void MarginDialog::updatePreview()
{
  SvgGui* gui = window() ? window()->gui() : NULL;
  if(!gui)
    return;
  PageProperties shown = props;
  shown.marginLeft = spinLines->value()*lineHeight;
  gui->deleteContents(preview);
  preview->addWidget(new Widget(
      AddPageMenu::createPagePreviewNode(shown, MARGIN_PREVIEW_W, MARGIN_PREVIEW_H)));
}

void MarginDialog::accept()
{
  applyMargin(scribbleDoc, spinLines->value(), cbSnap->isChecked());
}

Dim MarginDialog::maxLines(const PageProperties& props)
{
  return props.yRuling > 0 ? std::max(Dim(1), std::floor(0.8*props.width/props.yRuling)) : Dim(1);
}

void MarginDialog::applyMargin(ScribbleDoc* doc, Dim lines, bool snap)
{
  PageProperties props = doc->activeArea->getCurrPage()->getProperties();
  Dim lineHeight = props.yRuling;
  if(lineHeight <= 0)
    return;
  Dim margin = (snap ? std::max(Dim(1), std::round(lines)) : lines)*lineHeight;
  if(std::abs(margin - props.marginLeft) < 0.01)
    return;
  props.marginLeft = margin;
  doc->setPageProperties(&props, false, false, false);  // one undo step
}
