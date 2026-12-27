#pragma once

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStringList>
#include <QElapsedTimer>
#include <QTimer>
#include <atomic>
class QEventLoop;
#include <QUrl>
#include <QVariantList>
#include <QPointer>
#include <QList>
#include <QHash>
class SumiPane;
class QTabletEvent;
class QTouchEvent;
class QMouseEvent;
class QWheelEvent;

// The document canvas: the core's ScribbleArea drawn by its own nanovg painter into this item's rectangle
//  of the window, under the QML scene (Application::hostRender), and the QML side's way into the core.
// Input: mouse and wheel arrive as item events; pen input is taken from the window before Qt Quick
//  delivers it (eventFilter), because an item only ever sees a tablet event as a synthesized mouse event,
//  which has no pressure.  A pen over a QML control is left to Qt, so the toolbar works with the pen.
//  Touch screen fingers are taken from the window too (touchInput): one gesture, one pane, all its fingers.
// Commands are the core's own: every ugui Action by name (trigger, isChecked ...), see qthost_api.h.
//  QML reads them in bindings that also read `revision`, which changes whenever the core's UI state may
//  have (SumiHost::uiStateHash), so a binding is re-evaluated exactly then.
class SumiCanvas : public QQuickItem
{
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
  // a document (or folder) was named on the command line, as `SumiQt file.svgz`: the editor shows it at start,
  //  not the library (the ugui app opens it in place of the reopen-last-document choice)
  Q_PROPERTY(bool commandLineDocument READ commandLineDocument CONSTANT)
  // the core's busy box (ProgressDialog.qml): shown while an import runs inside a core call
  Q_PROPERTY(bool progressShown READ progressShown NOTIFY progressChanged)
  Q_PROPERTY(QString progressTitle READ progressTitle NOTIFY progressChanged)
  Q_PROPERTY(QString progressMessage READ progressMessage NOTIFY progressChanged)
  Q_PROPERTY(int revision READ revision NOTIFY uiChanged)
  Q_PROPERTY(int tool READ tool WRITE setTool NOTIFY toolChanged)
  Q_PROPERTY(QColor penColor READ penColor WRITE setPenColor NOTIFY penColorChanged)
  Q_PROPERTY(QVariantList swatches READ swatches NOTIFY swatchesChanged)  // QColor each, the pen toolbar's row
  Q_PROPERTY(int penWidthCount READ penWidthCount NOTIFY uiChanged)
  Q_PROPERTY(int penWidthSelected READ penWidthSelected WRITE selectPenWidth NOTIFY uiChanged)
  // the pen's quick settings (SumiHost::PenState): penMode, relative, width, widthText, widthLabel, presets
  //  [{width, text}], tip, pressure, centerOffered, centerOnLine, centerOffset,
  //  snapToGrid, drawLines, dashStyle
  Q_PROPERTY(QVariantMap pen READ pen NOTIFY penChanged)
  // the multi-point shape being placed in the active pane (SumiHost::ShapeProgressState), for the shape bar
  //  (ShapeBar.qml): active, shapeId, curve, pointCount, closed, headStart, headEnd, rounded, allowsHeads,
  //  allowsRounding, hasTightness, tightness.  Its own signal, not uiChanged: placing points must not re-read
  //  the whole UI, and nothing in it changes while the last point is dragged
  Q_PROPERTY(QVariantMap shapeProgress READ shapeProgress NOTIFY shapeProgressChanged)
  Q_PROPERTY(QStringList tabs READ tabs NOTIFY uiChanged)
  Q_PROPERTY(int activeTab READ activeTab NOTIFY uiChanged)
  Q_PROPERTY(int currentPage READ currentPage NOTIFY pageChanged)
  Q_PROPERTY(int pageCount READ pageCount NOTIFY uiChanged)
  // the navigation bar's zoom readout and its field's range (1 = 100%)
  Q_PROPERTY(qreal zoom READ zoom NOTIFY zoomChanged)
  // a pinch, Ctrl+wheel or zoom button drag is on that would snap to fit width on release (ugui's "Fit" toast);
  //  announced by zoomChanged too
  Q_PROPERTY(bool fitHint READ fitHint NOTIFY zoomChanged)
  Q_PROPERTY(qreal minZoom READ minZoom NOTIFY readyChanged)
  Q_PROPERTY(qreal maxZoom READ maxZoom NOTIFY readyChanged)
  // the navigation bar's time range (ugui's clock button and label): the first and last stroke times of the
  //  selection, else of the page, "" while it is off (displayTimeRange 0) or there are none
  Q_PROPERTY(QString timeRange READ timeRange NOTIFY pageChanged)
  Q_PROPERTY(int timeRangeMode READ timeRangeMode NOTIFY uiChanged)  // displayTimeRange: 0 off, 1 on, 2 + size and strokes
  Q_PROPERTY(bool selectionPopupOpen READ selectionPopupOpen NOTIFY uiChanged)
  Q_PROPERTY(QPointF selectionPopupPos READ selectionPopupPos NOTIFY selectionPopupPosChanged)  // in this item's coordinates
  Q_PROPERTY(bool selectionPopupPasteOnly READ selectionPopupPasteOnly NOTIFY uiChanged)
  // while the popup is open, what it offers for the selection (SumiHost::SelectionState): hasInk, inkStyle,
  //  image, smartScaleOn, layerId, layerCount, color (QColor), dashStyle.  Re-read every poll while open: a recolor
  //  or a width change does not change the ui state hash
  Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
  Q_PROPERTY(bool lightTheme READ lightTheme NOTIFY uiChanged)
  // what the core draws around the pages in each theme (SumiHost::setCanvasBackground), Tokens.canvasDark/Light
  Q_PROPERTY(QColor canvasDark MEMBER m_canvasDark NOTIFY canvasBackgroundChanged)
  Q_PROPERTY(QColor canvasLight MEMBER m_canvasLight NOTIFY canvasBackgroundChanged)
  // the expand button on a page with a hidden end (SumiHost::setCollapseButtonColors), Tokens.collapseButton*
  Q_PROPERTY(QColor collapseButton MEMBER m_collapseButton NOTIFY collapseButtonChanged)
  Q_PROPERTY(QColor collapseButtonIcon MEMBER m_collapseButtonIcon NOTIFY collapseButtonChanged)
  // the selected Paper Patch, for RegionPanel.qml (SumiHost::selectedRegion): its outline's bounds and the
  //  canvas view in this item's coordinates, and what the panel shows
  Q_PROPERTY(bool regionSelected READ regionSelected NOTIFY uiChanged)
  Q_PROPERTY(QRectF regionRect READ regionRect NOTIFY uiChanged)
  Q_PROPERTY(QRectF regionView READ regionView NOTIFY uiChanged)
  Q_PROPERTY(int regionKind READ regionKind NOTIFY uiChanged)
  Q_PROPERTY(qreal regionSpacing READ regionSpacing NOTIFY uiChanged)
  Q_PROPERTY(qreal regionSliderPos READ regionSliderPos NOTIFY uiChanged)
  Q_PROPERTY(bool regionOpaque READ regionOpaque NOTIFY uiChanged)
  Q_PROPERTY(bool regionOutline READ regionOutline NOTIFY uiChanged)
  Q_PROPERTY(bool regionAngled READ regionAngled NOTIFY uiChanged)
  // Uneven off with the marks kept for turning it on again (SumiHost::RegionState::keptMarks)
  Q_PROPERTY(bool regionKeptMarks READ regionKeptMarks NOTIFY uiChanged)
  // uneven lines (RegionLineMarks.qml): the patch's left edge in canvas px, its marks and all its lines as
  //  fractions down that edge (SumiHost::regionLineMarks)
  Q_PROPERTY(QPointF regionEdgeTop READ regionEdgeTop NOTIFY uiChanged)
  Q_PROPERTY(QPointF regionEdgeBottom READ regionEdgeBottom NOTIFY uiChanged)
  Q_PROPERTY(QVariantList regionMarks READ regionMarks NOTIFY uiChanged)
  Q_PROPERTY(QVariantList regionLines READ regionLines NOTIFY uiChanged)
  Q_PROPERTY(bool editorTabBar READ editorTabBar NOTIFY uiChanged)
  // the sidebar's lists, kept only while `listsWanted`.  Building them never loads a page; while
  //  `outlineWanted` (the Outline view shows) the pages not read yet are read in idle slices and the outline
  //  fills in (outlineLoading until then).  outline: {title, level, page, hasChildren}
  //  in page order; layers: {id, name, locked, hidden, zIndex}, top layer first, as the sidebar lists them.
  Q_PROPERTY(bool listsWanted READ listsWanted WRITE setListsWanted NOTIFY listsWantedChanged)
  Q_PROPERTY(bool outlineWanted READ outlineWanted WRITE setOutlineWanted NOTIFY outlineWantedChanged)
  Q_PROPERTY(bool outlineLoading READ outlineLoading NOTIFY outlineLoadingChanged)
  Q_PROPERTY(QVariantList outline READ outline NOTIFY listsChanged)
  Q_PROPERTY(QVariantList layers READ layers NOTIFY listsChanged)
  Q_PROPERTY(int currentLayer READ currentLayer NOTIFY listsChanged)
  // the Pages view (PagesView.qml), also kept only while listsWanted: {uid, revision, aspect (height /
  //  width), paper (QColor)} per page in document order.  A stroke changes a page's revision, a move gives
  //  the moved pages new uids (clones), and the thumbnail URL image://page/<uid>?<revision> follows both
  Q_PROPERTY(QVariantList pages READ pages NOTIFY listsChanged)
  // tags riding on the pointer after the tag menu's Done (This Page), 0 for none: the "Place your tag"
  //  hint shows while there are some, and hover reaches the core only then
  Q_PROPERTY(int pendingTagCount READ pendingTagCount NOTIFY uiChanged)
  // the crop dialog the core wants (CropDialog.qml, SumiHost::cropState): 0 none, 1 Screenshot, 2 Edit Image;
  //  cropRevision changes with every new image (image://crop/<revision>), a layer change included
  Q_PROPERTY(int cropKind READ cropKind NOTIFY uiChanged)
  Q_PROPERTY(int cropRevision READ cropRevision NOTIFY uiChanged)
  // split view (docs/agent/qt-spike.md "Split view"): 0 unsplit, else where the second pane is - 1 below,
  //  2 above, 3 right, 4 left (the core's SPLIT_H12, H21, V12, V21)
  Q_PROPERTY(int splitLayout READ splitLayout NOTIFY uiChanged)
  Q_PROPERTY(int activePane READ activePane NOTIFY uiChanged)
  Q_PROPERTY(bool splitPlaceholder READ splitPlaceholder NOTIFY uiChanged)
  Q_PROPERTY(QVariantList paneTabs READ paneTabs NOTIFY uiChanged)  // the tab each pane shows, -1 untitled
  // document windows (docs/agent/qt-spike.md "Multiple windows"): per slot the tab its window shows, -1 an
  //  untitled document (its tab just closed), -2 not open (the core closed it: the window goes)
  Q_PROPERTY(QVariantList windowTabs READ windowTabs NOTIFY uiChanged)
  // a new window is possible: tabs exist and a slot is free (desktop), or the system allows scenes (iPad)
  Q_PROPERTY(bool documentWindowsAvailable READ documentWindowsAvailable NOTIFY uiChanged)
  // Page Setup, Change Margin or Theme, asked for by the core (SumiHost::dialogRequest): 0 none, 1 Page
  //  Setup, 2 Change Margin, 3 Theme, 4-6 whiteboard, 7 the library (home screen); dialogRevision changes
  //  with every request, so a second ask reopens
  Q_PROPERTY(int dialogKind READ dialogKind NOTIFY uiChanged)
  Q_PROPERTY(int dialogRevision READ dialogRevision NOTIFY uiChanged)
  // Create Link (LinkDialog.qml, SumiHost::linkState): a new number each time the core opens it, 0 while closed
  Q_PROPERTY(int linkRevision READ linkRevision NOTIFY uiChanged)
  // Scan Document (ScanDialog.qml, SumiHost::scanState): the step the core's scan session shows (0 closed,
  //  1 corners, 2 filter, 3 review grid) and a number that changes with anything the core changed in it
  Q_PROPERTY(int scanStep READ scanStep NOTIFY uiChanged)
  Q_PROPERTY(int scanRevision READ scanRevision NOTIFY uiChanged)
  // the desktop camera (CameraDialog.qml, SumiHost::cameraState): open while the core has a camera session
  Q_PROPERTY(bool cameraOpen READ cameraOpen NOTIFY uiChanged)
  // the active document's whiteboard session (SumiHost::whiteboardState): bit 1 a session, 2 another user is
  //  there (ScribbleSync::isSyncActive), 4 lecture mode and not leading; bits 8-15 the user count
  Q_PROPERTY(int whiteboardState READ whiteboardState NOTIFY uiChanged)
  // Settings > Advanced > Input diagnostics (InputDiagnostics.qml): every pointer event the window filter sees,
  //  with its device and the path it took (pen, touch, Qt) - for reports from devices nothing here can run on
  // Settings > Advanced > Expert > Scan feedback: ScanDialog's Detected badly button (kept in config scanFeedback)
  Q_PROPERTY(bool scanFeedback READ scanFeedback WRITE setScanFeedback NOTIFY scanFeedbackChanged)
  Q_PROPERTY(bool haptics READ haptics WRITE setHaptics NOTIFY hapticsChanged)
  Q_PROPERTY(bool inputDiagnostics READ inputDiagnostics WRITE setInputDiagnostics NOTIFY inputDiagnosticsChanged)
  Q_PROPERTY(QStringList inputLog READ inputLog NOTIFY inputLogChanged)
  // the readout's first line: frame rate and times, once a second while it is shown (QtFrameStats)
  Q_PROPERTY(QString frameStats READ frameStats NOTIFY frameStatsChanged)
  // iPadOS 26 window controls (iosplatform.mm), beyond the plain safe area QML's SafeArea gives: 0 elsewhere
  Q_PROPERTY(qreal windowControlsLeading READ windowControlsLeading NOTIFY windowInsetsChanged)
  Q_PROPERTY(qreal windowControlsTop READ windowControlsTop NOTIFY windowInsetsChanged)

public:
  enum Tool { Pen = 0, Highlighter, Eraser, Select, Pan, Other };
  Q_ENUM(Tool)
  enum PanePointer { PanePress = 0, PaneMove, PaneRelease };  // SumiHost::PointerEvent

  explicit SumiCanvas(QQuickItem* parent = nullptr);
  static void setCommandLine(int argc, char** argv);

  bool ready() const { return m_ready; }
  bool inputDiagnostics() const { return m_inputDiagnostics; }
  bool scanFeedback() const { return m_scanFeedback; }
  void setScanFeedback(bool enabled) { if(m_scanFeedback != enabled) { m_scanFeedback = enabled; emit scanFeedbackChanged(); } }
  bool haptics() const;
  void setHaptics(bool enabled);
  void setInputDiagnostics(bool enabled);
  QStringList inputLog() const { return m_inputLog; }
  QString frameStats() const { return m_frameStatsText; }
  // one line in the diagnostics log; a line with the same mergeKey as the last one replaces it and counts up
  //  (the moves of one stroke are one line)
  void logInput(const QString& line, const QString& mergeKey = QString());
  qreal windowControlsLeading() const { return m_windowControlsLeading; }
  qreal windowControlsTop() const { return m_windowControlsTop; }
  // iOS: the status bar's text colour follows the app's theme (iosplatform.mm); nothing elsewhere
  Q_INVOKABLE void applySystemAppearance(bool dark);
  // Keep screen on (config keepScreenOn): the iOS idle timer is off while a document is open (Main.qml)
  Q_INVOKABLE void setKeepAwake(bool awake);
  // the eraser's size presets (radii in screen units) and the one in use (config eraserWidth); prefsChanged
  //  follows a change
  Q_INVOKABLE QVariantList eraserWidths() const;
  Q_INVOKABLE int eraserWidth() const;
  Q_INVOKABLE void setEraserWidth(int idx);
  bool commandLineDocument() const;
  int revision() const { return m_revision; }
  int tool() const { return m_tool; }
  void setTool(int tool);
  QColor penColor() const { return m_penColor; }
  void setPenColor(const QColor& color);
  QVariantList swatches() const { return m_swatches; }
  int penWidthCount() const;
  int penWidthSelected() const;
  void selectPenWidth(int idx);
  QVariantMap pen() const { return m_pen; }
  QVariantMap shapeProgress() const { return m_shapeProgress; }
  // the pen quick settings' edits (qthost_api.h, "the pen's quick settings"); presetIdx >= 0 redefines it
  Q_INVOKABLE void pickSwatch(int idx);
  Q_INVOKABLE int addSwatch(const QColor& color);
  Q_INVOKABLE void setSwatch(int idx, const QColor& color);
  Q_INVOKABLE void deleteSwatch(int idx);
  Q_INVOKABLE void insertCurrentSwatch(int idx);
  Q_INVOKABLE void pickPenColor(const QColor& color);
  Q_INVOKABLE QVariantList themeColors() const;   // [{raw, shown}] QColors, empty without a theme
  Q_INVOKABLE void setPenWidth(qreal width, int presetIdx);
  Q_INVOKABLE void setPenWidthText(const QString& text, int presetIdx);
  Q_INVOKABLE void stepPenWidth(int steps, int presetIdx);
  Q_INVOKABLE void setPenWidthRelative(bool relative);
  Q_INVOKABLE void setPenTip(int tip);
  Q_INVOKABLE void setPenPressure(int percent);
  Q_INVOKABLE void setPenCenterOnLine(bool on);
  Q_INVOKABLE void setPenCenterOffset(int percent);
  Q_INVOKABLE void setPenSnapToGrid(bool on);
  Q_INVOKABLE void setPenDrawLines(bool on);
  Q_INVOKABLE void setPenDashStyle(int style);
  Q_INVOKABLE void setPenTiltNib(bool on);
  Q_INVOKABLE void setPenNibAngle(double degrees);
  QStringList tabs() const { return m_tabs; }
  int activeTab() const;
  // the sidebar's folded outline entries of the active document, as the QML's entry keys (config sidebarFolds)
  Q_INVOKABLE QString activeDocumentPath() const;
  Q_INVOKABLE QStringList outlineFolds() const;
  Q_INVOKABLE void setOutlineFolds(const QStringList& keys);
  int currentPage() const;
  int pageCount() const;
  qreal zoom() const;
  bool fitHint() const;
  qreal minZoom() const;
  qreal maxZoom() const;
  QString timeRange() const;
  int timeRangeMode() const;
  bool selectionPopupOpen() const { return m_selectionPopupOpen; }
  QPointF selectionPopupPos() const { return m_selectionPopupPos; }
  bool selectionPopupPasteOnly() const { return m_selectionPopupPasteOnly; }
  QVariantMap selection() const { return m_selection; }
  bool lightTheme() const;
  bool editorTabBar() const;
  bool regionSelected() const { return m_regionSelected; }
  QRectF regionRect() const { return m_regionRect; }
  QRectF regionView() const { return m_regionView; }
  int regionKind() const { return m_regionKind; }
  qreal regionSpacing() const { return m_regionSpacing; }
  qreal regionSliderPos() const { return m_regionSliderPos; }
  bool regionOpaque() const { return m_regionOpaque; }
  bool regionOutline() const { return m_regionOutline; }
  bool regionAngled() const { return m_regionAngled; }
  bool regionKeptMarks() const { return m_regionKeptMarks; }
  QPointF regionEdgeTop() const { return m_regionEdgeTop; }
  QPointF regionEdgeBottom() const { return m_regionEdgeBottom; }
  QVariantList regionMarks() const { return m_regionMarks; }
  QVariantList regionLines() const { return m_regionLines; }
  bool listsWanted() const { return m_listsWanted; }
  bool outlineWanted() const { return m_outlineWanted; }
  void setOutlineWanted(bool wanted);
  bool outlineLoading() const { return m_outlineLoading; }
  // nothing is being drawn, scrolled or zoomed on the canvas: PagesView draws thumbnails only then
  Q_INVOKABLE bool restingForIdleWork() const;
  void setListsWanted(bool wanted);
  QVariantList outline() const { return m_outline; }
  QVariantList layers() const { return m_layers; }
  int currentLayer() const { return m_currentLayer; }
  QVariantList pages() const { return m_pages; }
  int pendingTagCount() const;
  int splitLayout() const;
  int activePane() const;
  bool splitPlaceholder() const;
  QVariantList paneTabs() const;
  QVariantList windowTabs() const;
  bool documentWindowsAvailable() const;
  Q_INVOKABLE bool closePane(int pane);
  Q_INVOKABLE void activatePane(int pane);
  Q_INVOKABLE void dismissSplitPlaceholder();
  Q_INVOKABLE int tabDropEdge(qreal width, qreal height, qreal x, qreal y) const;  // 0 left 1 right 2 top 3 bottom
  Q_INVOKABLE bool dropTab(int tabIdx, int pane, int edge);

  // --- for SumiPane: the panes draw through this item and send it their input
  void registerPane(SumiPane* pane);
  void unregisterPane(SumiPane* pane);
  void paneGeometryChanged();
  bool paneMouse(SumiPane* pane, QMouseEvent* event, int pointerEvent);
  // iOS: the mouse event Qt makes from a Pencil touch the window filter left to Qt (processTabletEvent
  //  synthesizes it there, the platform does not) reaching a pane - drawn as the pen it is, with the pressure of
  //  the tablet event it came from
  bool paneStylusMouse(SumiPane* pane, QMouseEvent* event, int pointerEvent);
  bool paneHover(SumiPane* pane, const QPointF& pos);
  void paneHoverEnter(SumiPane* pane, const QPointF& pos);
  void paneScrollTo(SumiPane* pane, qreal position);
  bool paneWheel(SumiPane* pane, QWheelEvent* event);

  Q_INVOKABLE void undo();
  Q_INVOKABLE void redo();
  Q_INVOKABLE bool openDocument(const QString& path);
  // a core command (qthost_api.h): an Action's name, or "toggle:<name>" for an options row toggle
  Q_INVOKABLE bool trigger(const QString& name);
  Q_INVOKABLE bool exists(const QString& name) const;
  Q_INVOKABLE bool isEnabled(const QString& name) const;
  Q_INVOKABLE bool isChecked(const QString& name) const;
  Q_INVOKABLE bool isOnce(const QString& name) const;  // a tool picked for one use (Switch Back)
  Q_INVOKABLE QString title(const QString& name) const;
  Q_INVOKABLE QString shortcut(const QString& name) const;  // for a menu item's trailing text
  // the ugui button's tooltip for an action (its tooltip, else its title): a Qt button's hover tooltip
  Q_INVOKABLE QString tooltip(const QString& name) const;
  // the app's translation of an English UI text (keyed by the English, as every ugui label is), for the
  //  Qt labels that are the ugui app's words (tooltips, help tips); the text itself when there is none
  Q_INVOKABLE QString translate(const QString& text) const;
  // every keyboard shortcut as {key, action}; Main.qml registers them, since the core sees no keys
  Q_INVOKABLE QVariantList shortcuts() const;
  Q_INVOKABLE void switchToTab(int idx);
  Q_INVOKABLE void closeTab(int idx);
  Q_INVOKABLE void saveShownDocuments();  // going to the home screen saves, as the ugui library does
  Q_INVOKABLE bool moveTab(int from, int to);  // reorders the tabs (saved as openTabs)
  Q_INVOKABLE bool renameTab(int idx, const QString& name);  // saves the document under the new name
  Q_INVOKABLE void closeSelectionPopup();
  Q_INVOKABLE void setSelectionColor(const QColor& color);
  Q_INVOKABLE void setSelectionDashStyle(int style);
  // the shape bar (SumiHost::setShapeProgress*, finishShapeProgress, cancelShapeProgress)
  Q_INVOKABLE void setShapeHead(bool start, bool on);
  Q_INVOKABLE void setShapeRounded(bool on);
  Q_INVOKABLE void setShapeClosed(bool on);
  Q_INVOKABLE void setShapeTightness(qreal tightness);
  Q_INVOKABLE void finishShape();
  Q_INVOKABLE void cancelShape();
  // the selection's width typed or stepped in its width menu (only while the pen toolbar is on the selection)
  Q_INVOKABLE void setSelectionWidthText(const QString& text);
  Q_INVOKABLE void stepSelectionWidth(int steps);
  Q_INVOKABLE bool moveSelectionToLayer(int layerId);
  // the document's layers now, top first ({id, name, locked, hidden, zIndex}), for a menu opened outside
  //  the sidebar (the `layers` property is kept only while listsWanted)
  Q_INVOKABLE QVariantList layerList() const;
  // the Paper Patch panel's controls (qthost_api.h): each is what the ugui panel's control does
  Q_INVOKABLE QString regionKindTitle(int kind) const;
  Q_INVOKABLE void setRegionKind(int kind);
  Q_INVOKABLE qreal slideRegionSpacing(qreal sliderPos);  // previews; returns the spacing
  Q_INVOKABLE void endRegionSlide();                      // records the drag as one undo step
  Q_INVOKABLE void toggleRegionOpaque();
  Q_INVOKABLE void toggleRegionOutline();
  Q_INVOKABLE void levelRegion();
  Q_INVOKABLE void deleteRegion();
  // uneven lines: fractions down the patch's left edge; a drag previews then ends as one undo step, an add
  //  or remove (the whole new list) is one step; detect returns the number of lines found (0: none)
  Q_INVOKABLE void previewRegionMarks(const QVariantList& fractions);
  Q_INVOKABLE void endRegionMarks();
  Q_INVOKABLE void setRegionMarks(const QVariantList& fractions);
  Q_INVOKABLE int detectRegionLines();
  Q_INVOKABLE void setRegionUneven(bool on);
  // the History panel (HistoryPanel.qml): undo steps behind and ahead of now, read once per gesture, and a
  //  step in either lane; each step returns the part of delta that could not be applied (qthost_api.h)
  Q_INVOKABLE int historyStepsBack() const;
  Q_INVOKABLE int historyStepsForward() const;
  Q_INVOKABLE int historyStep(int delta);
  Q_INVOKABLE int recentSelectStep(int delta);
  Q_INVOKABLE int configInt(const QString& name, int fallback) const;
  Q_INVOKABLE void setConfigInt(const QString& name, int value);
  // the sidebar's actions, each one undo step in the core where it is an edit (qthost_api.h)
  Q_INVOKABLE void jumpToPage(int pagenum);
  Q_INVOKABLE void goToLastPage();                  // the status bar's Last Page (ID_LASTPAGE)
  Q_INVOKABLE void zoomFitWidth();  // the zoom button: fit width, as the snap
  Q_INVOKABLE void dragZoom(qreal zoom);  // the zoom button's drag: as setZoom(zoom, false), with the fit hint
  Q_INVOKABLE void setZoom(qreal zoom, bool snap);  // about the view's centre, clamped
  // the clock button (MainWindow::toggleTimeRange): on/off, or detailed (ugui: Shift+click) - size and strokes
  Q_INVOKABLE void toggleTimeRange(bool detailed);
  Q_INVOKABLE bool setOutlineTitle(int pagenum, const QString& title);
  Q_INVOKABLE bool removeOutlineEntry(int pagenum);
  Q_INVOKABLE bool outlineToTopLevel(int pagenum);
  Q_INVOKABLE bool nestOutline(int pagenum, int parentPage);  // parentPage -2: one level out
  Q_INVOKABLE bool setCurrentLayer(int id);
  Q_INVOKABLE int addLayer();
  Q_INVOKABLE bool removeLayer(int id);
  Q_INVOKABLE bool renameLayer(int id, const QString& name);
  Q_INVOKABLE bool setLayerLocked(int id, bool locked);
  Q_INVOKABLE bool setLayerHidden(int id, bool hidden);
  Q_INVOKABLE bool moveLayer(int fromIdx, int toIdx);
  // the Pages view's actions (qthost_api.h), pages as 0-based numbers.  movePages: after the page `after`
  //  (-1 the front), one undo step; returns where the moved block starts, -1 when the core refused.
  //  deletePages: one undo step.  exportPages: kind 0 PDF, 1 a Sumi document (svgz), 2 PNG per page, to
  //  the file a FileDialog picked.  pagesExportName: the suggested name, no extension
  Q_INVOKABLE int movePages(const QVariantList& pages, int after);
  Q_INVOKABLE bool deletePages(const QVariantList& pages);
  //  duplicatePages: a full copy of each page right after it, one undo step; returns the first copy's number or -1
  Q_INVOKABLE int duplicatePages(const QVariantList& pages);
  Q_INVOKABLE bool exportPages(int kind, const QVariantList& pages, const QUrl& file);
  Q_INVOKABLE QString pagesExportName(const QVariantList& pages) const;
  // a thumbnail already drawn at this size (PageProvider's cache), so a delegate shows it without waiting
  Q_INVOKABLE bool pageThumbnailCached(int uid, int revision, int widthPx) const;
  // Settings (SettingsDialog.qml): the Preferences dialog's <pref> list as {name, type, group, level, title,
  //  description, min, max, step, choices: [{label, value}]}, this platform's only.  A write applies at
  //  once and is saved (there is no OK), then prefsChanged fires so every row reads its value again.
  Q_INVOKABLE QVariantList preferences() const;
  Q_INVOKABLE QVariant prefValue(const QString& name, const QString& type) const;
  Q_INVOKABLE QVariant prefDefault(const QString& name) const;  // undefined when it has no number default
  Q_INVOKABLE bool setPref(const QString& name, const QString& type, const QVariant& value);
  // highlighter opacity during a slider drag: redrawn at once, nothing written (setPref on release)
  Q_INVOKABLE void previewHighlighterOpacity(int percent);
  Q_INVOKABLE QVariantList pageSizes() const;  // {label, width, height}
  Q_INVOKABLE void resetPrefs();
  Q_INVOKABLE void clearDocPrefs();
  Q_INVOKABLE QString buildInfo() const;
  Q_INVOKABLE bool openHelp();
  // Settings opening (the read-only config warning); the Home button's Recent Documents (docs/agent/qt-spike.md
  //  "Quit, Discard Changes, recent")
  Q_INVOKABLE void preferencesOpened();
  Q_INVOKABLE QStringList recentDocuments() const;
  Q_INVOKABLE bool openRecentDocument(const QString& path);
  // the window's close button and Exit: the ugui maybeQuit() (saves, asks about an untitled document); true
  //  to quit.  False while the core is inside another question, as ugui refuses to quit under a modal dialog
  Q_INVOKABLE bool requestQuit();
  // --- document windows (DocumentWindow.qml).  Open in New Window: tab `tab` in a window of its own; on
  //  desktop the core opens it at once and documentWindowRequested(slot) asks Main.qml for the window, on iOS a
  //  new scene is requested and the window follows when the system connects it.  False if it cannot
  Q_INVOKABLE bool openDocumentWindow(int tab);
  // the window takes the shared GL context and its input and frames come here; call before it is shown
  Q_INVOKABLE void attachWindow(QQuickWindow* window, int slot);
  // the window is closing (its close button, the scene dismissed): the core lets go of its document
  Q_INVOKABLE void closeDocumentWindow(QQuickWindow* window, int slot);
  // iOS: the scene the window belongs to (iosplatform.mm moves its view there); `scene` from documentWindowRequested
  Q_INVOKABLE void placeWindowInScene(QQuickWindow* window, const QString& scene);
  Q_INVOKABLE qreal windowControlsLeadingFor(QQuickWindow* window) const;
  Q_INVOKABLE QVariant configValueText(const QString& name) const;  // undefined: no such key
  Q_INVOKABLE bool setConfigValue(const QString& name, const QString& value);
  // the home screen (HomeScreen.qml): {docs: [{path, title, tags, modified (ms), cover, coverBand}],
  //  tags: [{id, name, depth, childCount}]} from a fresh scan of the library, or null without one.
  //  Edits rescan nothing themselves: they emit libraryChanged, and the home screen asks again.
  Q_INVOKABLE QVariant library();
  Q_INVOKABLE bool createDocument(const QString& name, const QStringList& tagIds);
  Q_INVOKABLE bool renameDocument(const QString& path, const QString& name);
  // the FAB menu: kind "document" | "pdf" | "noteful", the file a FileDialog picked (a URL).  Returns the
  //  library document to open, or "" (nothing to open: several came in, or it failed and said so).
  Q_INVOKABLE QString importFile(const QString& kind, const QUrl& file);
  Q_INVOKABLE bool pdfImportAvailable() const;
  // shared whiteboard (docs/agent/qt-spike.md "Whiteboard dialogs"; SumiHost's whiteboard calls): the core's
  //  Create / Open Whiteboard, which ask for dialogKind 4 / 5; the form's defaults {id, title, server}; its
  //  OK and the login's, each {result: 0 done, 1 stay on the form, 2 log in; message}; the login form's start
  //  {user, canSavePassword, savePasswordDefault}; the session {id, users: [names]}, empty without one
  Q_INVOKABLE bool requestWhiteboard(bool create);
  Q_INVOKABLE QVariantMap whiteboardDefaults() const;
  Q_INVOKABLE QVariantMap whiteboardSubmit(bool create, const QString& address, const QString& title, bool lectureMode);
  Q_INVOKABLE QVariantMap whiteboardLoginForm() const;
  Q_INVOKABLE QVariantMap whiteboardLogin(const QString& user, const QString& password, bool savePassword);
  Q_INVOKABLE void whiteboardCancel();
  Q_INVOKABLE QVariantMap whiteboardInfo() const;
  Q_INVOKABLE bool disconnectWhiteboard();
  int whiteboardState() const;
  // the button of waitRequested's box (WaitDialog.qml): the core stops waiting for the server
  Q_INVOKABLE void cancelWait(int id);
  Q_INVOKABLE bool setDocumentTags(const QString& path, const QStringList& tagIds);
  Q_INVOKABLE bool deleteDocument(const QString& path);
  Q_INVOKABLE QString addTag(const QString& name, const QString& parentId);
  Q_INVOKABLE bool renameTag(const QString& id, const QString& name);
  // select mode and the tag menu (HomeScreen.qml; TagDocList's select bar, tag Delete, Change Cover).  The
  //  batch calls rescan once: [{path, tags}] each written as setDocumentTags; deleteDocuments returns the
  //  names it could not delete.  A cover color with alpha 0 is no cover.
  Q_INVOKABLE int setDocumentsTags(const QVariantList& entries);
  Q_INVOKABLE QStringList deleteDocuments(const QStringList& paths);
  Q_INVOKABLE bool setDocumentCover(const QString& path, const QColor& cover);
  Q_INVOKABLE int docsWithTagCount(const QString& id, bool subtree);
  Q_INVOKABLE bool deleteTag(const QString& id, bool deleteChildren, bool retagDocs);
  Q_INVOKABLE bool undoTagDelete();
  Q_INVOKABLE QString tagUndoLabel() const;  // "" when no tag delete can be undone
  // paper layouts (docs/agent/qt-spike.md "Paper previews"): the Add Page chooser's entries as
  //  {category, label, layout, description, customIdx}, `layout` the core's layout string; view 0 the recent
  //  row, 1 the full grid.  Previews come from image://paper/ (PaperProvider), with paperRevision() in the URL.
  Q_INVOKABLE QVariantList pageLayouts(int view) const;
  Q_INVOKABLE QString paperRevision() const;
  Q_INVOKABLE bool addPageWithLayout(const QString& layout);  // a tap on a chooser tile: one undo step
  // Convert to Subpage's chooser picked a layout: the current page becomes a subpage of a new one (one undo step)
  Q_INVOKABLE bool convertToSubpage(const QString& layout);
  Q_INVOKABLE bool layoutMarginLine() const;
  Q_INVOKABLE void setLayoutMarginLine(bool on);
  // Create Notebook (CreateNotebookDialog.qml): what the dialog starts from, {name, coverOn, coverSeed,
  //  layout, covers: [{seed, band}]}, a seed's band, and the create itself (libraryChanged follows)
  Q_INVOKABLE QVariantMap newNotebookDefaults() const;
  Q_INVOKABLE QColor coverBand(const QColor& seed) const;
  Q_INVOKABLE bool createNotebook(const QString& name, const QStringList& tagIds, bool coverOn,
      const QColor& coverSeed, const QString& layout);

  // the editor's tag button (PageTagMenu.qml, the ugui TagMenu; docs/agent/page-tags.md): the library's tag
  //  tree [{id, depth, name}] read fresh, the open notebook's own tags (set at each tick), a page's tags
  //  (0-based), and This Page's Done: removeIds off the page as one undo step, placeIds onto the pointer
  Q_INVOKABLE QVariantList tagTree() const;
  Q_INVOKABLE QStringList notebookTags() const;
  Q_INVOKABLE bool setNotebookTags(const QStringList& tagIds);
  Q_INVOKABLE QStringList pageTags(int pagenum) const;
  Q_INVOKABLE bool tagPage(int pagenum, const QStringList& removeIds, const QStringList& placeIds, bool todo);
  Q_INVOKABLE void cancelTagPlacement();
  // the core's message boxes (askMessageBox): the button the user picked in messageBoxRequested's dialog,
  //  by its index in `buttons`, or -1 when it was dismissed
  Q_INVOKABLE void answerMessageBox(int id, int buttonIndex);
  // the page pageNumberRequested's dialog picked, 1-based, or 0 when it was cancelled
  Q_INVOKABLE void answerPageNumber(int id, int pageNum);
  bool progressShown() const { return m_progressShown; }
  QString progressTitle() const { return m_progressTitle; }
  QString progressMessage() const { return m_progressMessage; }

  // the crop dialog (docs/agent/screenshot.md; qthost_api.h "the crop dialog"): what it starts from,
  //  {kind, width, height, revision, hasBackground, layers, shapeKind (0 rect, 1 polygon), rect (QRectF),
  //  radius, points [QPointF]}, all in image pixels; the rounded outline of a shape, as the core cuts it
  //  ([QPointF], empty while it encloses nothing); and the accept, which runs ImageCropDialog's own
  //  (choice: 1 Copy, 2 Add to page, 3 Share, 4 Apply)
  int cropKind() const { return m_cropKind; }
  int cropRevision() const { return m_cropRevision; }
  Q_INVOKABLE QVariantMap cropState() const;
  Q_INVOKABLE void setCropLayers(int layers);
  Q_INVOKABLE QVariantList cropOutline(int shapeKind, const QRectF& rect, const QVariantList& points,
      qreal radius, qreal maxSegLen) const;
  Q_INVOKABLE bool finishCrop(int choice, int shapeKind, const QRectF& rect, const QVariantList& points, qreal radius);
  Q_INVOKABLE void cancelCrop();

  // Page Setup, Change Margin, Theme (docs/agent/qt-spike.md "Page Setup, margin and theme dialogs").  A
  //  setup is {width, height, xRuling, yRuling, marginLeft, dotRadius, staff, pageColor, ruleColor} (colors
  //  QColor), the state adds {customRuling, selectedPages, themeRuleColor, screenWidth, screenHeight}.
  int dialogKind() const { return m_dialogKind; }
  int dialogRevision() const { return m_dialogRevision; }
  Q_INVOKABLE void clearDialogRequest();
  Q_INVOKABLE QVariantMap pageSetupState() const;
  Q_INVOKABLE QVariantMap layoutSetupState(const QString& layout) const;
  // 0: sizes [{label, width, height}] (Letter, A4, landscapes); 1: rulings [{label, xRuling, yRuling,
  //  marginLeft, dotRadius, staff}] (the presets after Current)
  Q_INVOKABLE QVariantList pageSetupPresets(int which) const;
  Q_INVOKABLE QString pageSetupLayout(const QVariantMap& setup) const;  // its preview's layout string
  Q_INVOKABLE bool pageSetupClips(const QVariantMap& setup, bool applyAll) const;
  Q_INVOKABLE bool applyPageSetup(const QVariantMap& setup, bool applyAll, bool docDefault, bool globalDefault);
  Q_INVOKABLE bool saveEditedLayout(const QVariantMap& setup, int customIdx, bool remove);
  Q_INVOKABLE QVariantMap marginState() const;  // {lines, maxLines}, empty without a margin
  Q_INVOKABLE bool applyMargin(qreal lines, bool snap);
  Q_INVOKABLE QVariantMap themeState() const;   // {names, current, dark, offPalette}
  Q_INVOKABLE bool applyTheme(int index, bool dark, bool applyPages, bool restyle, bool offPalette);
  // Create Link (docs/agent/links.md; qthost_api.h "Create Link"): what the dialog starts from, {color, type
  //  (0 Outline, 1 Page, 2 URL), outlineIndex, docIndex, page (0-based), pageCount, url}; the outline
  //  [{title, level, page}]; the documents a page link can point into (the first is this document, ""); a
  //  document picked (its page count / its index, -1 if unreadable); and the accept, LinkDialog's OK (false:
  //  nothing to link to, the dialog stays)
  int linkRevision() const { return m_linkRevision; }
  Q_INVOKABLE QVariantMap linkState() const;
  Q_INVOKABLE QVariantList linkOutline() const;
  Q_INVOKABLE QStringList linkDocuments() const;
  Q_INVOKABLE int linkSelectDocument(int idx);
  Q_INVOKABLE int linkAddDocument(const QUrl& file);
  Q_INVOKABLE bool acceptLink(const QColor& color, int type, int outlineIdx, int docIdx, int page, const QString& url);
  Q_INVOKABLE void cancelLink();
  // Scan Document (docs/agent/document-scanning.md; qthost_api.h "document scanning"): the session as {step,
  //  photoRevision, photoWidth, photoHeight, quad: [4 QPointF], filter, paperPicked, paperColor, pendingCount,
  //  editIndex, asPage}, or
  //  {} while closed; images are image://scan/... (ScanProvider).  Steps: 1 review a capture, 2 the pages grid.
  int scanStep() const { return m_scanStep; }
  int scanRevision() const { return m_scanRevision; }
  Q_INVOKABLE QVariantMap scanState() const;
  Q_INVOKABLE bool scanQuadValid(const QVariantList& quad) const;
  Q_INVOKABLE void scanSetQuad(const QVariantList& quad, const QVariantList& edgeBend = QVariantList(),
      const QVariantList& edgeShift = QVariantList());
  // curved sides: the outline to draw and the sides' handles (photo pixels) for these corners, bends and
  //  shifts (where along its side each handle sits)
  Q_INVOKABLE QVariantList scanOutline(const QVariantList& quad, const QVariantList& edgeBend,
      const QVariantList& edgeShift) const;
  Q_INVOKABLE QVariantList scanEdgeHandles(const QVariantList& quad, const QVariantList& edgeBend,
      const QVariantList& edgeShift) const;
  // the bend (x) and shift (y) that put side edge's handle at point, or undefined past the photo's horizon
  Q_INVOKABLE QVariant scanEdgeHandleFor(const QVariantList& quad, int edge, const QPointF& point) const;
  Q_INVOKABLE void scanSetFilter(int filter);             // the whole set's
  // the pipette: point in photo pixels, review step only; false off the photo.  Clear: back to automatic
  Q_INVOKABLE bool scanPickPaper(const QPointF& point);
  // what a pick there would take, without picking: {color, radius (photo pixels)}, or undefined off the photo
  Q_INVOKABLE QVariant scanSamplePaper(const QPointF& point) const;
  Q_INVOKABLE void scanClearPaper();
  Q_INVOKABLE void scanRotate(const QVariantList& indices);
  Q_INVOKABLE void scanReportDetectedBadly();  // scan feedback: save this photo and its corners for review
  Q_INVOKABLE void scanBack();
  Q_INVOKABLE bool scanDone();     // true: the set went into the document, the dialog closes
  Q_INVOKABLE void scanRetake();   // these two may wait in the file picker before they return
  Q_INVOKABLE void scanAddMore();
  Q_INVOKABLE void scanEditPending(int index);
  Q_INVOKABLE void scanDiscard(const QVariantList& indices);
  Q_INVOKABLE void scanCancel();
  // the desktop camera: {cameras: [names], current, frameRevision, frameWidth, frameHeight, message}; poll is
  //  CameraDialog's timer (true when a new frame came: image://scan/camera/<frameRevision>)
  bool cameraOpen() const { return m_cameraOpen; }
  Q_INVOKABLE QVariantMap cameraState() const;
  Q_INVOKABLE bool cameraPoll();
  Q_INVOKABLE void cameraSelect(int index);
  Q_INVOKABLE void cameraCapture();
  Q_INVOKABLE void cameraChooseFile();
  Q_INVOKABLE void cameraCancel();

  // the core's file pickers (askFilePath): the file chosen in filePickerRequested's dialog, empty if cancelled
  Q_INVOKABLE void answerFilePicker(int id, const QUrl& file);
  // where a file dialog opens: the folder of the last pick, else Documents, else home (one that exists)
  Q_INVOKABLE QUrl pickerFolder() const;
  // a file dropped on the editor (ScribbleApp::dropFile): a document opens, an image is inserted
  Q_INVOKABLE void dropFile(const QUrl& file, qreal x, qreal y);

signals:
  // Main.qml makes a DocumentWindow for the slot; `scene` names the iOS scene to place it in (empty on desktop)
  void documentWindowRequested(int slot, const QString& scene);
  // the app is quitting (the main window's close accepted): every document window closes without asking
  void closeDocumentWindows();
  void readyChanged();
  void inputDiagnosticsChanged();
  void hapticsChanged();
  void scanFeedbackChanged();
  void inputLogChanged();
  void frameStatsChanged();
  void windowInsetsChanged();
  void uiChanged();
  void canvasBackgroundChanged();
  void collapseButtonChanged();
  void zoomChanged();  // not uiChanged: a pinch changes it on every step
  void selectionPopupPosChanged();  // not uiChanged: the bar follows the selection through a pan or pinch
  void pageChanged();  // the current page or its time range; not uiChanged: dragging the scroller changes it every frame
  void selectionChanged();
  void toolChanged();
  void penColorChanged();
  void swatchesChanged();
  void penChanged();
  void shapeProgressChanged();  // not uiChanged: see shapeProgress
  void listsWantedChanged();
  void outlineWantedChanged();
  void outlineLoadingChanged();
  void listsChanged();
  void prefsChanged();
  void libraryChanged();
  // something the core would have shown in a ugui window the Qt UI has no version of yet
  void notice(const QString& text);
  // a core message box (ScribbleApp::messageBox) to show.  id 0: the core already has its answer (a box with
  //  one button does not hold it up); otherwise the core waits for answerMessageBox(id, ...)
  void messageBoxRequested(int id, int type, const QString& title, const QString& message,
      const QStringList& buttons);
  // a core file picker (FilePicker, SumiHost::askFilePath) to show; the core waits for answerFilePicker(id, ...).
  //  nameFilters as FileDialog takes them ("PDF (*.pdf)"); suggestedName for a save; folder: where the last
  //  pick was made, else Documents, else home - always one that exists (a missing one opens the cwd)
  void filePickerRequested(int id, bool save, const QString& title, const QString& suggestedName,
      const QStringList& nameFilters, const QUrl& folder);
  // which page of a document of pageCount pages to insert (SumiHost::askPageNumber); the core waits for
  //  answerPageNumber(id, ...)
  void pageNumberRequested(int id, const QString& title, const QString& prompt, int pageCount);
  void progressChanged();
  // a press (mouse, pen, or a gesture's first finger) went to a pane: the floating sidebar and a typed
  //  navigation readout close on it.  Their full-canvas MouseAreas (pressThrough) only see presses Qt
  //  delivers; the pen and fingers over the canvas are taken in the window event filter before that
  void canvasPressed();
  // a wait the core ends itself (SumiHost::waitForCore: "Connecting to whiteboard"): show the box until
  //  waitEnded(id); its button is cancelWait(id)
  void waitRequested(int id, const QString& title, const QString& message, const QString& cancelLabel);
  void waitEnded(int id);

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  bool eventFilter(QObject* watched, QEvent* event) override;
  bool filterWindowEvent(QEvent* event);  // an event of one of our windows (inputWindow() is that window)

private:
  void renderCanvas();
  // one window's frame: its panes, drawn by the core into that window's framebuffer
  void renderPanes(QQuickWindow* window);
  void shutdownCore();
  void pumpCore();
  void requestCanvasFrame();
  static void wakeHandler(void* context);
  void syncFromCore();
  void takeNotices();
  static int messageBoxHandler(void* context, int type, const char* title, const char* message,
      const char* const* buttons, int buttonCount);
  int askMessageBox(int type, const QString& title, const QString& message, const QStringList& buttons);
  static int filePickerHandler(void* context, bool save, const char* title, const char* suggestedName,
      const char* exts, char* pathOut, int maxLen);
  static void progressHandler(void* context, const char* title, const char* message);
  void reportProgress(const char* title, const char* message);
  static int pageNumberHandler(void* context, const char* title, const char* prompt, int pageCount);
  int askPageNumber(const QString& title, const QString& prompt, int pageCount);
  static int waitHandler(void* context, const char* title, const char* message, const char* cancelLabel);
  static void waitEndHandler(void* context);
  int waitForCore(const QString& title, const QString& message, const QString& cancelLabel);
  void endWait();
  // inside a wait for the server, with no other dialog over it: the pump timer may run the core's events,
  //  which is what the wait waits for (the sync socket's data, timers) - nothing else reaches the core
  bool waitMayPump() const
  {
    return m_ready && m_waitLoop && !m_waitPumping && !m_messageBoxLoop && !m_filePickerLoop && !m_pageNumberLoop
        && !m_progressShown;
  }
  int askFilePath(bool save, const QString& title, const QString& suggestedName, const QString& exts, QString* path);
  void runStartup();
  void onActiveChanged();
  void onApplicationStateChanged(Qt::ApplicationState state);
  void applyLifecycleState(Qt::ApplicationState state);  // what a mobile state change does (also the debug hook)
  void installLifecycleTestSignals();
  bool m_appSuspended = false;  // iOS/Android: in the background, where GL must not be touched
  // false while the core waits for a message box's, file picker's or page prompt's answer, or runs an import
  //  with its busy box up: nothing but rendering may call into it then
  bool coreAvailable() const
  {
    return m_ready && !m_messageBoxLoop && !m_filePickerLoop && !m_pageNumberLoop && !m_progressShown && !m_waitLoop;
  }
  SumiPane* paneAt(const QPointF& scenePos) const;  // the pane topmost under the point, if any
  bool popupOpen() const;  // a Qt Quick Controls popup is open in the window's overlay
  bool tabletInput(QTabletEvent* tablet);
  bool tabletToQtMouse(QTabletEvent* tablet);  // leaves the event to Qt as the mouse (m_penToQtMouse)
  // forcedPane: the pane a press goes to whatever paneAt says (paneStylusMouse); tilt: xTilt, yTilt in degrees
  bool penInput(int pointerEvent, const QPointF& scenePos, float pressure, bool eraser, bool barrel, bool hovering,
      SumiPane* forcedPane = nullptr, QPointF tilt = QPointF());
  bool touchInput(QTouchEvent* touch);
  void cancelTouch();
  // diagnostics (inputDiagnostics): one line for a pointer event the window filter saw, and the path it took
  void logPointerEvent(QEvent* event, const QString& path);
  QString describeHit(const QPointF& scenePos) const;  // the item paneAt finds at the point
  void updateWindowInsets();
  SumiPane* paneItem(int pane) const;
  QPointF activePaneOffset() const;  // the active pane's top left in this item
  void setSelectionPopupPos(QPointF pos);  // emits selectionPopupPosChanged
  void requestFrame();
  void rebuildLists();
  // after a call that may have changed the document or the UI state
  template<typename Result> Result afterCore(Result result) { syncFromCore(); requestFrame(); return result; }

  QQuickWindow* m_window = nullptr;
  // --- document windows (docs/agent/qt-spike.md "Multiple windows")
  // Every window renders with one GL context, made here and adopted by each QQuickWindow before its first
  //  frame (QQuickGraphicsDevice::fromOpenGLContext): the core's framebuffers, textures and nanovg's vertex
  //  array are objects of the context they were made in, and framebuffers and vertex arrays are never shared
  //  between contexts, so a second context would leave the core unable to draw there
  static void adoptSharedContext(QQuickWindow* window);
  QHash<QQuickWindow*, int> m_documentWindows;  // window -> slot (pane 2 + slot)
  QQuickWindow* m_eventWindow = nullptr;  // the window whose event the filter is handling
  QQuickWindow* inputWindow() const { return m_eventWindow ? m_eventWindow : m_window; }
  int m_mainActivePane = 0;  // the split pane last active, made active again when the main window is
  void activateWindowPane(QQuickWindow* window);  // a press or focus in the window: its pane becomes the active one
  bool m_quitting = false;
#ifdef Q_OS_IOS
  QHash<QString, QPointer<QQuickWindow>> m_sceneWindows;  // scene id -> its document window
  void openSceneWindow(const QString& scene, const QString& path);
#endif
  QTimer m_pumpTimer;
  std::atomic<bool> m_wakePosted{false};  // a pump is posted (wakeHandler) and has not run yet
  int m_pumpWakeups = 0;  // pumps run, for the idle statistics (SUMI_FRAME_STATS)
  bool m_ready = false;
  QColor m_canvasDark, m_canvasLight;
  QColor m_collapseButton, m_collapseButtonIcon;
  bool m_initFailed = false;
  QPointer<SumiPane> m_penPane;  // a pen press went to this pane: its moves and release follow it there
  // the touch gesture: its pane (every finger goes there) and the fingers the core holds - or the whole
  //  gesture is Qt's, its first finger having landed on a QML control
  QPointer<SumiPane> m_touchPane;
  int m_touchPaneIndex = -1;
  QList<int> m_touchFingers;
  bool m_touchToQt = false;
  QString m_touchPath;  // the last touch event's path, for the diagnostics log
  float m_lastTabletPressure = 1;  // the last tablet event's (paneStylusMouse)
  QPointF m_lastTabletTilt;  // ... its xTilt, yTilt in degrees
  // a pen press landed while a popup was open and off every pane: it and its moves and release are left to Qt as
  //  the mouse events Qt makes from an unaccepted tablet event, never delivered as tablet events (tabletInput)
  bool m_penToQtMouse = false;
  bool m_tabletAsMouse = false;  // the current tablet event went that way, for the diagnostics log
  bool m_inputDiagnostics = false;
  QStringList m_inputLog;
  QString m_frameStatsText;
  QString m_inputLogLastKey;
  int m_inputLogRepeat = 0;
  qreal m_windowControlsLeading = 0;
  qreal m_windowControlsTop = 0;
  QList<QPointer<SumiPane>> m_panes;
  bool m_panesMoved = false;  // a pane moved or resized: positions read from the core are read again
  int m_revision = 0;
  unsigned long long m_stateHash = 0;
  int m_zoomPercent = -1;
  bool m_fitHint = false;
  unsigned long long m_hapticTicks = 0;
  unsigned long long m_pageHash = 0;  // SumiHost::pageStateHash() last seen
  QTimer m_settleFrameTimer;  // a sharp frame after a pinch preview (SumiHost::canvasFrameDelay)
  QTimer m_pageSettleTimer;  // the whole UI re-read after the current page settles  // the zoom last announced (zoomChanged), in whole percent as the readout shows it
  int m_tool = Other;
  QColor m_penColor;
  QVariantList m_swatches;
  QVariantMap m_pen;
  QVariantMap m_shapeProgress;
  void refreshPen();
  void refreshShapeProgress();
  void afterShapeEdit();
  // after a pen edit: read everything back, redraw (a width or colour change shows in the canvas' cursor)
  void afterPenEdit();
  QStringList m_tabs;
  bool m_selectionPopupOpen = false;
  bool m_selectionPopupPasteOnly = false;
  QVariantMap m_selection;
  void refreshSelection();
  QPointF m_selectionPopupPos;
  bool m_regionSelected = false;
  QRectF m_regionRect;
  QRectF m_regionView;
  int m_regionKind = 0;
  qreal m_regionSpacing = 0;
  qreal m_regionSliderPos = 0;
  bool m_regionOpaque = false;
  bool m_regionOutline = false;
  bool m_regionAngled = false;
  bool m_regionKeptMarks = false;
  QPointF m_regionEdgeTop, m_regionEdgeBottom;
  QVariantList m_regionMarks, m_regionLines;
  bool m_listsWanted = false;
  bool m_outlineWanted = false;
  bool m_outlineLoading = false;
  QTimer m_outlineLoadTimer;           // one idle slice of reading pages for the outline per tick
  QElapsedTimer m_outlineListedTimer;  // since the entries found so far were last shown
  void updateOutlineLoading();
  void outlineLoadTick();
  QVariantList m_outline;
  QVariantList m_layers;
  int m_currentLayer = -1;
  QVariantList m_pages;
  QString m_lastCommandTitle;  // names a dialog the core skipped while running it
  int m_cropKind = 0;
  int m_cropRevision = 0;
  int m_dialogKind = 0;
  int m_dialogRevision = 0;
  bool m_rendering = false;    // inside renderCanvas (the core starts there): no event loop may run
  QEventLoop* m_messageBoxLoop = nullptr;  // the nested loop waiting for a message box's answer
  int m_messageBoxId = 0;      // the box that loop waits for
  int m_messageBoxAnswer = -1;
  int m_messageBoxSerial = 0;
  int m_linkRevision = 0;
  int m_scanStep = 0;
  int m_scanRevision = 0;
  bool m_scanFeedback = false;
  bool m_cameraOpen = false;
  QEventLoop* m_filePickerLoop = nullptr;  // the nested loop waiting for a file picker's answer
  int m_filePickerId = 0;
  QString m_filePickerPath;
  QString m_filePickerFolder;  // where the last file was picked
  QEventLoop* m_pageNumberLoop = nullptr;  // the nested loop waiting for a page prompt's answer
  int m_pageNumberId = 0;
  int m_pageNumberAnswer = 0;
  bool m_progressShown = false;  // the core's busy box is up: the core is inside an import
  QString m_progressTitle;
  QString m_progressMessage;
  qint64 m_progressFrameTime = 0;  // when reportProgress last let a frame be drawn (ms since epoch)
  QEventLoop* m_waitLoop = nullptr;  // the nested loop of a wait for the server (waitForCore)
  int m_waitId = 0;
  int m_waitAnswer = 0;
  bool m_waitPumping = false;  // pumpCore is running the core's events inside that wait
};
