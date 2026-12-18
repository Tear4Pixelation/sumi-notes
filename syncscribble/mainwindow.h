#pragma once

#include <map>

#include "ugui/widgets.h"
#include "rulingregion.h"
#include "shape.h"

class ScribbleApp;
struct UIState;
class RegionPanel;

class ScribbleWidget;
class ScribbleView;
class ScribbleArea;
class ScribbleDoc;
class OverlayWidget;
class Sidebar;
class AutoAdjContainer;
class TopBar;

class MainWindow : public Window
{
public:
  MainWindow(SvgDocument* n) : Window(n) {}
  ~MainWindow();
  void setupUI(ScribbleApp* a);
  void setupActions();
  void createToolBars();
  Action* modeToAction(int mode);
  void updateMode();
  void refreshScribbleWidget(ScribbleWidget* w, const UIState* uiState);
  // the status bar's time range label ("" while displayTimeRange is 0 or there are no timestamps) and its
  //  clock button (detailed: displayTimeRange 2, ugui's Shift+click); shared with the Qt host
  static std::string timeRangeText(const UIState* uiState);
  void toggleTimeRange(bool detailed);
  void refreshCommonUI(ScribbleDoc* doc, const UIState* uiState);
  // sync the toolbar sidebar button's glyph (which edge) and checked state (open) with the sidebar
  void updateSidebarButton();
  // Editor tabs: highlight the half of `area` a dropped tab would open a new pane in (edge is a DropEdge,
  //  tablist.h), or the whole pane for edge -1; area NULL hides it
  void showTabDropPreview(ScribbleArea* area, int edge);
  void refreshUI(ScribbleDoc* doc, int reason);
  void orientationChanged();
  bool oneTimeTip(const char* id, Point pos = {}, const char* message = NULL);

  void selectTool(int modeType);
  void selectDrawTool(int tool);
  void selectShape(int shapeid);
  void setShapeOptions();
  void showOptionsRow(int modeType);
  void setEraserMode();
  void setEraserWidth(int idx);
  // the eraser size presets (ERASER_RADII, screen units), for the Qt host's eraser row
  static int eraserWidthCount();
  static Dim eraserRadius(int idx);

  void togglePenToolbar();
  void toggleFullscreen();
  void toggleDisableTouch();
  void toggleSyncView();
  void toggleSyncViewMaster();
  void toggleSplitView(int newstate);
  void toggleInvertColors();
  // View > Status Bar: the app-level "system status bar shown" (ScribbleApp::statusBarShown)
  void toggleStatusBar();
  // hide/show the system status bar to match the setting (iOS, Android) and redo the insets; `initial`
  //  only at startup, where a shown status bar is the system's default and needs nothing done
  void applyStatusBar(bool initial = false);
  // put the top tab bar, the toolbar's View/overflow panel, the Tabs button and the sidebar's Tabs view
  //  where the topTabBar setting says (docs/agent/top-tab-bar.md): at startup, once the library is known,
  //  on Preferences OK, and from refreshUI() whenever ScribbleApp::topBarMode() no longer matches what was
  //  applied (it also depends on the library: no library on iOS means no tabs)
  void applyTopBarMode();
  // the mode applyTopBarMode() last put on screen; -1 before the first time
  int appliedTopBarMode = -1;
  // the View popup: the old overflow menu's View submenu.  One per button that opens it (the toolbar's,
  //  the editor's bar, the library's bar - a popup must be its button's child); the library's leaves out
  //  what only acts on a document view
  ArrowPopup* createViewPopup(bool forLibrary);
  // an Action keeps raw pointers to its buttons and never learns they were deleted, so a window that
  //  added shared actions (the library's View popup) must hand its buttons back before it goes
  void detachButtons(const Widget* owner);

  Action* findAction(const char* name);

  //static ScribbleWidget* createScribbleWidget(Widget* container, ScribbleView* area);
  ScribbleWidget* createScribbleAreaWidget(Widget* container, ScribbleArea* area);
  // a document window's area (ScribbleApp::openWindowArea): its widget in a container of its own, never laid out
  ScribbleWidget* createWindowAreaWidget(ScribbleArea* area);
  Widget* createSplitPlaceholder(Widget* container);

  std::vector<Action*> actionList;
  std::unordered_map<std::string, Action*> shortcuts;

  Action* checkedMode = NULL;
  Action* checkedSubMode = NULL;

  Action* action_Previous_Page;
  Action* action_Next_Page;
  Action* actionZoom_In;
  Action* actionZoom_Out;
  Action* actionPan;
  Action* actionNew_Page_Before;
  Action* actionNew_Page_After;
  Action* action_About;
  Action* action_Open;
  Action* actionSave_As;
  Action* actionExit;
  Action* actionSelect_All;
  Action* actionSelect_Similar;
  Action* actionInvert_Selection;
  Action* actionDelete_Selection;
  Action* actionCopy;
  Action* actionPaste;
  Action* actionTapPaste;  // Paste at the tapped point, shown alone in the selection popup
  Action* actionDupSel;
  Action* actionInsertDocument;
  Action* actionInsert_PDF;
  Action* actionSave;
  Action* actionPage_Setup;
  Action* actionConvert_Subpage;
  Action* actionChange_Margin;
  Action* actionTheme;
  Action* actionShow_Sidebar = NULL;
  // opens the sidebar in its Tabs view for a moment, leaving its own view, pin and open state alone
  Action* actionShow_Tabs = NULL;
  Action* actionTagDocList;
  Action* actionUndo;
  Action* actionRedo;
  Action* actionExpand_Down;
  Action* actionExpand_Right;
  Action* actionCut;
  Action* actionRevert;
  Action* actionReset_Zoom;
  Action* actionNew_Document;
  Action* actionSend_Page;
  Action* actionStroke_Eraser;
  Action* actionRuled_Eraser;
  Action* actionRect_Select;
  Action* actionRuled_Select;
  Action* actionInsert_Space_Vert;
  Action* actionRuled_Insert_Space;  // down and/or right, picked by the drag (MODE_INSSPACEAUTO)
  Action* actionCustom_Pen;
  Action* actionDraw;
  Action* actionHighlight;
  Action* actionEphemeral;
  Action* actionTape;
  Action* actionErase;
  Action* actionSelect;
  Action* actionInsert_Space;
  Action* actionLasso_Select;
  Action* actionPath_Select;
  Action* actionShapes;
  Action* actionShape[SHAPE_COUNT];
  Action* actionRulingRegion;
  // the "+" beside Add Page (AddPageMenu::createAddMenuButton)
  Action* actionAddPatch;
  Action* actionAddAxesPatch;  // a coordinate system patch (RulingRegionParams::axes)
  Action* actionAddScan;
  Action* actionAddDocument;
  Action* actionAddNativeDocument;
  Action* actionAddPhoto;
  std::vector<Action*> addMenuActions() const { return {actionAddPatch, actionAddAxesPatch, actionAddScan, actionAddNativeDocument, actionAddDocument, actionAddPhoto}; }
  static const SvgNode* axesPatchIcon();
  Action* actionExport_PDF;
  Action* actionImport_PDF;
  Action* actionPreferences;
  Action* actionCreate_Link;
  Action* actionScreenshot;
  Action* actionSaveImage;  // the one selected image to a file (Save As / share sheet)
  Action* actionEditImage;  // the crop dialog on the one selected image (screenshot.md)
  Action* actionSmart_Scale;  // Resize Handwriting (smart-scale.md), on the selection popup only
  Action* actionUngroup;
  Action* actionFree_Eraser;
  Action* actionPrevious_View;
  Action* actionNext_View;
  Action* actionSend_HTML;
  Action* actionSend_PDF;
  Action* actionInsert_Image;
  Action* actionScan_Element;
  Action* actionScan_Page;
  Action* actionShare_Document;
  Action* actionOpen_Shared_Doc;
  Action* actionSendImmed;
  Action* actionOverflow_Menu;
  Action* actionSelection_Menu;
  Action* actionFullscreen;
  Action* actionSplitView;
  Action* actionSelect_Pages;
  Action* actionDelete_Page;
  Action* actionDuplicate_Page;  // Duplicate Current Page (docs/agent/page-management.md)
  Action* actionViewSync;
  Action* actionViewSyncMaster;
  Action* actionDisable_Touch;
  Action* actionSyncInfo;
  Action* actionInvertColors;
  Action* actionStatusBar = NULL;
  Action* actionView_Menu = NULL;
  Action* actionExport_PNG = NULL;

  Menu* menuRecent_Files;
  ArrowPopup* overflowPopup;
  // the top tab bar over the editor (topbar.h); owned by the widget tree
  TopBar* topBar = NULL;
  // the toolbar's right end panel holding View and the overflow menu; hidden while the top bar holds them
  Widget* overflowRow = NULL;
  // the overflow popup is one widget that moves to whichever button opens it (toolbar or top bar)
  void hostOverflowPopup(Button* btn);
  // the active tab tapped again: Rename and Manage Tags for its document (editor-tabs.md), and the
  //  notebook tag checklist Manage Tags opens (TagMenu); both point at the tab (TopBar::hostPopup)
  ArrowPopup* tabMenu = NULL;
  ArrowPopup* tabTagsPopup = NULL;
  std::function<void()> openTabTags;
  std::string tabMenuPath;  // the tab the menu was opened on
  void showTabMenu(const std::string& path);
  ArrowPopup* menuWhiteboard;
  Button* menuWhiteboardBtn;
  Button* undoRedoBtn;
  // unprompted tip on the History button, shown once history exists (see refreshCommonUI); the panel's
  //  own hint only reaches someone who already pressed the button, which is not who needs telling
  ArrowPopup* historyTip = NULL;
  bool historyTipShown = false;
  Button* titleButton;
  Widget* titleSeparator = NULL;  // the divider after it in the page ops panel
  Button* iapButton = NULL;  // iOS IAP
  Widget* toolBarStretch;
  Widget* selPopup = NULL;
  // "Move to Layer" on the selection popup, and its list of layers, rebuilt each time the popup opens
  Button* moveLayerBtn = NULL;
  Button* selSkipLinesBtn = NULL;  // Skip Lines on the selection popup, shown while Resize Handwriting is on
  // selection popup buttons that act on ink, hidden when the gesture caught none (Screenshot remains)
  std::vector<Button*> selInkButtons;
  // Edit image on the selection popup, shown only when the selection is a single image
  Button* editImageBtn = NULL;
  Button* saveImageBtn = NULL;
  Button* selPasteBtn = NULL;
  ArrowPopup* moveLayerPopup = NULL;
  // color and width on the selection popup, shown only for an ink selection (PenToolbar::SELECTION_MODE)
  Widget* selColorItem = NULL;
  Widget* selWidthItem = NULL;
  void refreshSelPopup(bool pasteOnly = false);
  AutoAdjContainer* penToolbarAutoAdj;
  Widget* eraseOptsRow;
  Widget* selectOptsRow;
  Widget* insSpaceOptsRow;
  Widget* shapeOptsRow;
  // floating column of panels beside the selected ruling region (see buildRegionPanel)
  RegionPanel* regionPanel = NULL;
  Button* regionKindBtn = NULL;
  Slider* regionSpacingSlider = NULL;
  TextBox* regionSpacingText = NULL;
  Button* regionPaperToggle = NULL;
  // the checkboxes inside the Background and Outline buttons
  SvgNode* regionPaperCheck = NULL;
  SvgNode* regionOutlineCheck = NULL;
  Button* regionStraightenBtn = NULL;
  // parameters from before a spacing slider drag, which is previewed and committed as one step on release
  std::unique_ptr<RulingRegionParams> regionSlideStart;
  Point regionSlideHandle;  // what the drag scales about: the red handle when it began
  void buildRegionPanel();
  void syncRegionRow();
  void editSelRegion(const std::function<void(RulingRegionParams&)>& change);
  // what the panel's controls do, shared by the ugui panel and the Qt host's (qthost.cpp): the kind menu's
  //  pick (REGION_LINED ... REGION_AXES in mainwindow.cpp), a spacing slider step (pos 0..1, previewed;
  //  returns the spacing) and the end of the drag (records it as one undo step)
  void setSelRegionKind(int kind);
  // what the History panel's lanes do (docs/agent/history-panel.md), shared by ugui's ButtonDragTimeline
  //  and the Qt host's panel: the undo steps either side of now, and a step of delta in the Undo / Redo or
  //  Select recent lane, returning the part of delta that could not be applied.  recentSelectStep(0) ends
  //  a select gesture (shows the selection's popup)
  void historyRange(int& back, int& fwd);
  int historyStep(int delta);
  int recentSelectStep(int delta);
  Dim slideSelRegionSpacing(real pos);
  void endSelRegionSlide();
  bool selRegionSliding() const { return bool(regionSlideStart); }
  // Uneven lines (docs/agent/ruling-regions.md, "Uneven Paper Patch"): the selected patch's line marks as
  //  fractions 0..1 along its outline's left edge (top to bottom in the patch's frame), which a change of
  //  marks never moves - the outline stays, only the origin rebases.  selRegionMarks() gives that edge's
  //  ends in page coordinates, the marks and all the lines (marks plus the gap rule's) as fractions.  A
  //  drag of a mark previews each step from its start (previewSelRegionMarks) and endSelRegionMarks
  //  records it as one undo step, as the spacing slider does; setSelRegionMarks (a mark added or removed)
  //  is one step.  detectSelRegionLines sets the marks from the background behind the patch: one step,
  //  returns the number of lines found (0: nothing changed) and what the detector saw in `report`.
  bool selRegionMarks(Point& edgeTop, Point& edgeBottom, std::vector<Dim>* marks, std::vector<Dim>* lines) const;
  void previewSelRegionMarks(const std::vector<Dim>& fractions);
  void endSelRegionMarks();
  void setSelRegionMarks(const std::vector<Dim>& fractions);
  int detectSelRegionLines(std::string* report = NULL);
  // The panel's Uneven toggle: off keeps the marks with the patch (RulingRegionParams::inactiveMarks) and
  //  rules it evenly at the median pitch; on brings the kept marks back where they were.  One undo step
  //  each, none when there is nothing to move.  selRegionUnevenState: 0 when no patch is selected, else 1,
  //  plus 2 when it has active marks and 4 when it has kept (inactive) ones.
  void setSelRegionUneven(bool on);
  int selRegionUnevenState() const;
  std::unique_ptr<RulingRegionParams> regionMarksStart;
  // the panel's readouts: kind of a region's ruling, its title, the slider position of a spacing
  static int regionKindOf(const RulingRegionParams& params);
  static const char* regionKindName(int kind);
  static real regionSliderPos(Dim spacing, bool staff);
  // "Place your tag" under the toolbar while page tags ride on the pointer (docs/agent/page-tags.md)
  Toolbar* tagPlaceHint = NULL;
  TextBox* tagPlaceHintText = NULL;
  void syncTagPlaceHint();
  Button* shapeHeadStartToggle = NULL;
  Button* shapeHeadEndToggle = NULL;
  Button* shapeRoundedToggle = NULL;
  // the tools row, the divider and the open options row are children of one floating panel with a
  //  single (fully rounded) background, so showing/hiding an options row is just a visibility change
  Widget* mainToolbarPanel = NULL;
  Widget* optsRowDivider = NULL;
  // horizontally scrolling viewport holding the four options rows (only one is ever visible)
  Widget* optsRowContainer = NULL;
  std::vector<Button*> eraserWidthBtns;
  Button* eraseStrokeToggle;
  Button* eraseRuledToggle;
  Button* eraseSwitchBackToggle;
  Button* selectSwitchBackToggle;
  Button* selectTouchingToggle;
  Button* insSpaceSwitchBackToggle;
  Button* insSpaceSkipLinesToggle;
  // mode type of the options row currently shown, 0 if none
  int openOptionsRow = 0;
  std::vector<Widget*> tbWidgets;
  // when auto-adjust hides a toolbar widget, the menu items mirroring its action(s) are shown at the top
  //  of the overflow menu, so nothing becomes unreachable on a narrow window
  std::map<Widget*, std::vector<Button*>> tbOverflowItems;
  Widget* overflowHiddenGroup = NULL;
  Widget* overflowHiddenSep = NULL;
  std::string titleStr;

  const SvgNode* appIcon;
  const SvgNode* drawIcon;
  const SvgNode* nextPageIcon;
  const SvgNode* appendPageIcon;
  const SvgNode* editBoxIcon;
  const SvgNode* swbIcon;

  OverlayWidget* overlayWidget;
  // the outline/layers sidebar (sidebar.h); owned by the widget tree, not by MainWindow
  Sidebar* sidebar = NULL;

  Widget* scribbleContainer2 = NULL;
  Widget* scribbleFocusContainer2 = NULL;
  Splitter* scribbleSplitter = NULL;
  Widget* focusIndicator2 = NULL;
  Widget* splitPlaceholder = NULL;
  // what a tab dragged onto the canvas would do, one per pane (showTabDropPreview)
  Widget* tabDropPreview[2] = {NULL, NULL};
  ScribbleArea* tabDropPreviewArea = NULL;
  int tabDropPreviewEdge = -1;
  //enum {SplitNone, SplitHorz, SplitVert, SplitNumStates};
  // splitState = +/- SPLIT_XXX : > 0 if open, < 0 if not; toggle just flips sign
  enum SplitState { SPLIT_TOGGLE=0, SPLIT_H12, SPLIT_H21, SPLIT_V12, SPLIT_V21 };
  int splitState = -SPLIT_H12;
  Point scribbleAreaStatusInset = {6, 6};
  bool vertToolbar = false;  // probably will have to become toolbarPos = top/left/right/bottom

private:
  ScribbleApp* app;

  void setupTheme();
  void setupHelpTips();
  Action* createAction(const char* name,
      const char* title, const char* iconfile, const char* shortcut, const std::function<void()>& callback = NULL);
  Menu* createMenu(const char* name, const char* title, Menu::Align = Menu::VERT_RIGHT, bool showicons = true); //Widget* parent = 0);
};

MainWindow* createMainWindow();
