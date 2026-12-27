#pragma once

#include <functional>
#include "pugixml.hpp"
#include "ulib/painter.h"
#include "ugui/widgets.h"
#include "basics.h"
#include "application.h"
#include "scribblepen.h"
#include "colorref.h"
#include "tablist.h"
#if PLATFORM_ANDROID
#include "android/androidhelper.h"
#elif PLATFORM_IOS
#include "ios/ioshelper.h"

// move this somewhere else
struct UIDocStream : public MemStream
{
  std::string url;
  void* uiDocument;

  UIDocStream(void* src, size_t len, size_t reserve, const char* _url, void* uidoc)  //, size_t reserve = 0)
    : url(_url), uiDocument(uidoc) { buffer = (char*)src; buffsize = len; capacity = reserve; }  //MemStream(src, len, reserve)
  // UIDocument will free buffer
  ~UIDocStream() override { if(uiDocument) { iosCloseDocument(uiDocument); buffer = NULL; } }

  bool flush() override { iosSaveDocument(uiDocument, data(), size()); return true; }
  const char* name() const override { return url.c_str(); }
  int type() const override { return MEMSTREAM | UIDOCSTREAM; }
};
#endif

class MainWindow;
namespace PdfImport { struct MemoryBudget; }
class ScribbleConfig;
class Document;
class ScribbleDoc;
class ScribbleMode;
class ScribbleArea;
class OverlayWidget;
class DocumentList;
class TagDocList;
struct NewDocChoices;
class PenToolbar;
class Selection;
class Clipboard;
class ScanDialog;
class Page;
struct Url;

class ScribbleApp : public Application
{
public:
  void dropEvent(SDL_Event* event);
  void dropFile(const char* path, Point pos);
  bool keyPressEvent(SDL_Event* event);
  int sdlEventFilter(SDL_Event* event);
  bool sdlEventHandler(SDL_Event* event);

  void newDocument();
  bool openDocument();
  bool importDocument();
  bool saveDocument();
  bool doSave(ScribbleDoc* doc);
  bool doSaveAs();
  bool openHelp();
  void sendPageImage();
  // share an image as a PNG: share sheet on mobile, download in the browser, Save As dialog on desktop
  void shareImage(const Image& image, const std::string& name);
  // save already encoded image bytes as name.ext: Save As dialog on desktop, share sheet on mobile (which
  //  offers Save Image), download in the browser
  void saveImageFile(const Image::EncodeBuff& bytes, const std::string& name, const char* ext);
  void sendPDF();
  void sendDocument();
  void about();
  static std::string versionText();
  void revert();
  void clipboardChange();
  void pasteClipboard();
  void openPreferences();
  void applyConfigChanges();
  void reloadConfig();
  void writeConfigFile();
  void resetDocPrefs();
  void setMode(int mode);
  void showPageSetup();
  void changeMargin();  // MarginDialog: margin width in line heights
  void convertToSubpage();  // chooses the new page's layout, then ScribbleDoc::convertToSubpage
  void showThemePicker();
  // shows TagDocList; openResult = false leaves acting on the result to the caller
  //  (openOrCreateDocTagged(), which also handles OPEN_WHITEBOARD)
  void execTagDocList(bool openResult = true);
  void askThemeForNewDoc();
  void applyNewDocChoices(const NewDocChoices& choices);
  void openRecentFile(const std::string& filename);
  void createLink();
  void exportPDF();
  // The sidebar's Pages view (docs/agent/page-management.md): the listed pages of the active document as a
  //  PDF (save dialog), as a new Sumi document handed to the share sheet (the save dialog on desktop,
  //  which has none), and as one PNG per page (save dialog, -N suffixes; the share sheet on mobile)
  void exportPagesPDF(const std::vector<int>& pages);
  void sharePagesDocument(const std::vector<int>& pages);
  void exportPagesPNG(const std::vector<int>& pages);
  // a page as an image at the size Send Page Image uses
  Image renderPageImage(Page* page);
  // the writers behind those exports, for a path already chosen (the dialogs above, or the Qt host's own):
  //  the pages as a Sumi document (svgz appended to a name without it, as Document::save picks the format
  //  by extension), and one PNG each - the chosen path itself for one page, name-N.png beside it for several
  bool savePagesDocument(const std::vector<int>& pages, const std::string& filename);
  bool writePagesPNG(const std::vector<int>& pages, const std::string& chosen, std::vector<std::string>* written = NULL);
  // pages: page numbers to write, in that order; empty = the whole document
  void writePDF(std::ostream& strm, const std::vector<int>& pages = {});
  bool writePDF(const std::string& filename, const std::vector<int>& pages = {});
  // the suggested file name (no extension) for an export of `pages`
  std::string pagesExportName(const std::vector<int>& pages);
  void importPDF();
  bool doImportPdf(const std::string& pdfPath);
  void insertPDF();
  bool insertPdfPages(const std::string& pdfPath);
  void insertPdfAsImage();
  void insertDocumentContent();
  bool insertPdfPageAsImage(const std::string& pdfPath);
  std::string importPdfToDocFile(const std::string& pdfPath, std::string* errorOut = NULL);
  // the document browser's import FAB: pick a file of the format and import it into the library;
  //  returns a document to open (one PDF or notebook), empty for an archive, a cancel or a failure
  void importFromBrowser(int kind);
  void browserImportDone(const std::string& docPath);
  std::string importNoteful(const std::string& filename);
  static size_t importMemoryLimit();
  void reportReducedPages(const PdfImport::MemoryBudget& budget, const char* title);
  void insertImage();
  void pickImage();
  void insertImage(const std::string& filename);
  void insertImage(Image image, bool fromintent = false);
  // document scanning: reuses the image picker, then runs the photo through ScanDialog.  asPage decides
  //  whether the result becomes a floating element or the background of a new page.
  void scanDocument(bool asPage);
  void captureScan();
  // fromCamera: the photo was just taken (desktop camera dialog, iOS Take Photo), not imported from a file or
  //  the photo library - the Qt review screen offers Retake for the first and Back for the second
  void finishScan(Image photo, bool fromCamera = false);
  void insertScanPages(std::vector<Image> scans);
  bool pendingScan = false;
  bool pendingScanAsPage = false;
  // the open scan dialog, while it waits for Add More's next photo (which on mobile arrives later, as an
  //  INSERT_IMAGE event); finishScan() hands photos to it rather than opening a second one
  ScanDialog* scanDialog = NULL;
  void showNotify(const std::string& msg, int level = 1);
  void dismissNotify();
  void appSuspending();
  // crash journal (docs/agent/crash-journal.md): every loaded document, once a second
  void journalTick();
  void journalRecovered(ScribbleDoc* doc);
  void insertDocument();
  bool closeDocs(const FSPath& path, bool discardChanges = false);
  void maybeQuit();
  bool saveForQuit();
  // android callbacks
  bool openDocument(std::string filename);
  static void storagePermission(bool granted);
  static void insertImageSync(Image image, bool fromintent = false);
  // syncing
  bool openSharedDoc(std::string sharename);
  bool openSharedDoc();
  void shareDocument();
  void syncSendImmed();
  void syncView();
  void showSyncInfo();
  //bool syncSignIn(const QUrl& baseurl);
  //void syncMessage(std::string msg, int level);
#ifdef SCRIBBLE_TEST
  std::string runTest(std::string runtype);
  void runTestUI(std::string runtype);
#endif

  ScribbleApp(int argc, char* argv[]);
  void init();
  ~ScribbleApp();

  // public so that RulingDialog can access
  ScribbleMode* scribbleMode = NULL;
  //ScribbleDoc* scribbleDoc = NULL;
  ScribbleArea* mActiveArea = NULL;
  OverlayWidget* overlayWidget = NULL;
  std::vector<ScribbleDoc*> scribbleDocs;
  std::vector<ScribbleArea*> scribbleAreas;

  std::unique_ptr<Clipboard> clipboard;
  bool newClipboard = false;
  bool clipboardExternal = true;
  const Page* clipboardPage = NULL;
  int clipboardFlags = 0;

  PenToolbar* penToolbar;
  ScribblePen currPen = {Color::BLACK, 1};
  Color bookmarkColor = Color::BLUE;
  // Each draw tool's colour as a theme slot (docs/agent/pen-storage.md), indexed by DRAWTOOL_*: when the
  //  active palette changes (a tab switch, a theme change), a pen still on its slot's colour is moved to
  //  the new theme's colour at the same slot, as the swatch row is.  Saved as `penColorRefs`.
  ColorRef penColorRefs[4];
  PaletteRecipe penRecipe;  // the palette the pens' colours were last checked against
  bool penRecipeValid = false;
  void followPalette();

  std::string tempPath;
  std::string savedPath;
  //std::string backupPath;
  std::string docRoot;
  // The document library (see doclibrary.h): the one directory the tag document browser owns, and where
  //  every document opened from elsewhere is copied to. libraryTemporary means it is a fallback in app
  //  storage (Android without all-files access) that is deleted on uninstall; the documents are moved to
  //  the permanent location, libraryTarget, as soon as it becomes writable.
  std::string libraryRoot;
  std::string libraryTarget;
  bool libraryTemporary = false;
  // --library DIR: use DIR as the library for this run only (docs screenshots, demos); see initLibrary()
  std::string libraryOverride;
  std::string runType;
  std::string argDoc;
  std::string outDoc;
  bool isWindowActive = true;
  bool hasI18n = false;
  static Uint32 scribbleSDLEvent;
  enum scribbleSDLEventCode {INSERT_IMAGE=1, UPDATE_CHECK_UNUSED,
      STORAGE_PERMISSION, DISMISS_DIALOG, SIMULATE_PEN_BTN, IAP_COMPLETE, APP_SUSPEND, DEFERRED_CALL,
      SAFE_AREA_CHANGED};
  // Runs `fn` from the event loop once the current event is done.  For anything that may run a modal loop
  //  (the library, a message box): a 1 ms timer would run it inside SvgGui::processTimers(), and no timer
  //  fires again until that returns - the modal window would get none (docs/agent/top-tab-bar.md)
  static void postDeferred(std::function<void()> fn);

  ScribbleArea* activeArea() const { return mActiveArea; }
  ScribbleDoc* activeDoc() const;
  void setActiveArea(ScribbleArea* area);
  void openSplit();
  bool openSplitDoc();
  bool closeSplit();

  // Editor tabs (docs/agent/editor-tabs.md, editortabs.cpp).  Every document with a file is a tab; a pane
  //  shows one tab's document.  scribbleDocs stays what it always was - the documents shown in a pane -
  //  and a background tab's document is owned by its tab alone, so nothing iterating scribbleDocs ever
  //  meets a document with no pane (doCancelAction, updateDocConfig and the thumbnail need one).
  TabList tabs;
  bool tabsEnabled() const;
  // the tab of the active pane's document, -1 for an untitled document
  int activeTabIndex() const;
  // show tab `idx` in `area` (the active pane by default), saving the document it replaces first
  bool switchToTab(int idx, ScribbleArea* area = NULL);
  // Ctrl+Tab / Ctrl+Shift+Tab: the next (step 1) or previous (step -1) tab in the active pane, wrapping
  bool cycleTab(int step);
  // save the tab's document and close it; every pane showing it moves to a neighbouring tab, or to the
  //  library when it was the last
  bool closeTab(int idx);
  void moveTab(int from, int to);
  // the tab menu's Rename (the active tab tapped again): the library's prompt; an open document is saved
  //  under the new name, keeping its undo history
  bool renameTab(int idx);
  bool renameTabToName(int idx, const std::string& name);  // renameTab without the prompt (Qt host)
  bool renameTabTo(int idx, const FSPath& newPath);
  // a tab dragged out of the sidebar or the top bar and released over a pane at `pos` (window
  //  coordinates): onto the existing pane of a split, or - unsplit - into a new pane on the edge nearest
  //  the drop.  The active tab too: unsplit, both panes then show its document
  bool dropTabOnCanvas(int idx, Point pos);
  bool dropTabOnArea(int idx, ScribbleArea* target, int edge);  // edge: a DropEdge, -1 onto the pane
  bool closePane(int pane);  // 0 or 1: closes that half of the split
  // Document windows (Qt host; docs/agent/qt-spike.md "Multiple windows"): a window of its own showing one
  //  tab's document in an area beside scribbleAreas, which stay the main window's split panes.  The window's
  //  document is shown like a pane's - it is in scribbleDocs, so autosave, the suspend save, mode changes and
  //  library edits reach it - and a document in two windows is one ScribbleDoc, as in a split.  Slots stay
  //  put while a window is open (the host's pane index is 2 + slot); an area is kept for reuse once its
  //  window closes, as scribbleAreas[1] outlives an unsplit.
  static constexpr int MAX_WINDOW_AREAS = 6;
  ScribbleArea* windowAreas[MAX_WINDOW_AREAS] = {};
  bool windowOpen[MAX_WINDOW_AREAS] = {};
  // opens tab `idx` in a free slot, returns the slot or -1 (no free slot, no such tab, the load failed)
  int openWindowArea(int idx);
  // the window is gone: its document goes back to its tab, saved if no other pane shows it (a save point,
  //  as leaving a tab)
  void closeWindowArea(int slot);
  int windowSlotOf(const ScribbleArea* area) const;
  // every area that shows a document: the main window's panes, then the open windows'
  std::vector<ScribbleArea*> shownAreas() const;
  // feedback while dragging: highlight what dropTabOnCanvas would do at `pos`; NaN hides it
  void previewTabDrop(Point pos);
  // bring the list in line with the documents in the panes (new file, Save As, a document reset to
  //  untitled); called from onLoadFile
  void syncTabs();
  // The library writes a document's own config (tags, cover) by loading and saving its file.  A copy of
  //  the document already loaded - in a pane, or in a background tab - would save its old config back
  //  over that later (docs/agent/editor-tabs.md, "Library edits of an open document"), so:
  // the loaded document for this file, shown or in a background tab, or NULL
  ScribbleDoc* loadedDocFor(const std::string& path) const;
  // give the loaded document the edit and save it; false (nothing done) if the file is not loaded, else
  //  *saved says whether the save worked
  bool editLoadedDoc(const std::string& path, const std::function<void(Document&, ScribbleConfig&)>& edit,
      bool* saved);
  // for an edit that must go to the file itself: drop a background tab's loaded copy, read again from disk
  //  when shown.  Not if it is shown, unsaved or in a whiteboard session (returns false then)
  bool unloadBackgroundDoc(const std::string& path);
  // The top tab bar (docs/agent/top-tab-bar.md): the topTabBar setting (TopBar::Mode), OFF whenever there
  //  are no tabs to show (iOS outside library mode)
  int topBarMode() const;
  bool topBarInLibrary() const { return topBarMode() >= 1; }
  bool topBarInEditor() const { return topBarMode() == 2; }
  // whether the library is up (the modal TagDocList), e.g. so closing the last tab does not reopen it
  bool libraryShown() const;

  void refreshUI(ScribbleDoc* doc, int reason);
  bool oneTimeTip(const char* id, Point pos = {}, const char* message = NULL);
  void showSelToolbar(Point pos, bool pasteOnly = false);
#if SUMI_QT_HOST
  // the Qt host draws its own selection popup where showSelToolbar would open ugui's (qthost.cpp)
  bool hostSelPopupOpen = false;
  bool hostSelPopupPasteOnly = false;
  // a press on the canvas closes the tap-paste popup (or an empty marked area's bar); the tap that press turns into must not offer Paste again
  //  (ScribbleArea::scheduleTapPaste), which ugui gets by consuming the press.  Per press: the next one resets it
  bool hostPressClosedPaste = false;
  void hostPressClosesPaste(const ScribbleArea* area);
  Point hostSelPopupPos;
  // the Qt Settings wrote a pref: what the Preferences dialog's OK does, at once (the ghost page for the
  //  default page size, a new libraryPath moving the documents), then the config is saved
  void hostPrefsChanged(const std::string& prevLibraryPath);
  // the start-up questions (library migration, default page size), which the constructor leaves to the host:
  //  it starts the core while drawing its first frame, where it cannot wait for an answer (qthost.cpp)
  void hostStartupPrompts();
  bool hostStartupPromptsDue = false;
  std::string hostOutsideLibraryDoc;  // command line document to offer copying into the library
  // the Qt window gained or lost focus: what SDL_WINDOWEVENT_FOCUS_GAINED/LOST do for the external change check
  void hostWindowActivated(bool active);
  // the window's close button or Exit (Ctrl+Q): maybeQuit() without finish(), true to go on and quit.  After
  //  a yes, hostQuitConfirmed tells the shutdown that the documents were dealt with (saved, or discarded by
  //  the user), so it does not save them again as it must on a signal (Application::hostShutdown)
  bool hostRequestQuit();
  bool hostQuitConfirmed = false;
  // read by the host: the Settings warning (as openPreferences()) and the Home button's Recent Documents
  bool hostConfigSaveDisabled() const { return disableConfigSave; }
  const std::vector<std::string>& hostRecentDocs() const { return recentDocs; }
  // the whiteboard dialogs' core half (scribbleapp.cpp, after syncSignIn): the steps of the ugui
  //  shareDocument/openSharedDoc loops between their dialogs.  Results are SumiHost's WHITEBOARD_* values
  enum { HOST_SWB_DONE = 0, HOST_SWB_FORM = 1, HOST_SWB_LOGIN = 2 };
  void hostWhiteboardDefaults(std::string* id, std::string* title, std::string* server);
  int hostWhiteboardSubmit(bool create, const std::string& address, const std::string& title, bool lectureMode,
      std::string* message);
  void hostWhiteboardLoginForm(std::string* user, bool* canSavePassword, bool* savePasswordDefault);
  int hostWhiteboardLogin(const std::string& user, const std::string& password, bool savePassword,
      std::string* message);
  void hostWhiteboardCancel();
  bool hostDisconnectWhiteboard();
  // a submit waiting for its login
  struct HostWhiteboard {
    bool pending = false;
    bool create = false;
    bool saveUser = false;
    std::string address, query, user;
  } hostSwb;
#endif
  void doCommand(int cmd);
  void setClipboard(Clipboard* cb, const Page* srcpage, int flags);
  void loadClipboardText(const char* clipText, size_t len = 0);
  void loadClipboard();
  bool storeClipboard();
  void setClipboardToImage(Image img, bool lossy = false);
  void penChanged(int changed);
  // forSelPopup: the selection popup is about to open, so its color and width items need the selection
  void updatePenToolbar(bool forSelPopup = false);
  // whether the pen toolbar edits `area`'s selection rather than the pen, with the tool `mode` in hand
  static bool penToolbarEditsSelection(const ScribbleArea* area, int mode, bool selPopupOpen);
  void setPen(const ScribblePen& pen);
  void setDrawTool(int tool);
  const ScribblePen* getPen() const { return &currPen; }
  void loadConfig();

  static ScribbleApp* app;
  // a document color as the canvas currently draws it (dark mode maps it); for swatches and previews,
  //  never for comparing against or storing a pen color
  static Color displayColor(Color c);
  static MainWindow* win;
  static ScribbleConfig* cfg;
  // uiTheme 0 follows the system: the host says which the system is (the Qt host from QStyleHints; the ugui
  //  app never sets it, so it stays dark there, as before)
  static bool systemLightTheme;
  static bool isLightTheme();
  static Dialog* currDialog;
  // UI units at the top of the window that system UI covers (the iOS status bar, the notch); the window
  //  draws edge to edge, so the toolbar and the browser's search row step down by this much
  static Dim topInset;
  // topInset for what sits below the top tab bar: 0 while the bar is shown, since it takes the inset as
  //  padding above itself (the toolbar, the pinned sidebar)
  static Dim editorTopInset();
  // the library (TagDocList, cached between openings) takes topInset again: MainWindow::orientationChanged()
  void applyLibraryInsets();
  // the app-level "system status bar shown" (cfg showStatusBar, View > Status Bar): on by default on
  //  iOS/Android, off on desktop.  Shown, topInset is the status bar's height (desktop previews 24)
  static bool statusBarShown();

  enum MessageType {Info, Question, Warning, Error};
  static std::string messageBox(
      MessageType type, std::string title, std::string message, std::vector<std::string> buttons = {"OK"});
  static Dim getPreScale();
  static void getScreenPageDims(int* w, int* h);
  struct PageSizePreset { std::string title; int width, height; };
  static std::vector<PageSizePreset> pageSizePresets();
  static bool localeUsesLetter();
  static bool openURL(const char* url);
#if PLATFORM_ANDROID
  static bool hasAndroidPermission();
  static bool requestAndroidPermission();
#endif

  // the folder the tag document browser lists, whose .write-tags holds the tags page tags come from
  std::string tagBrowserRoot() const;
  // the config file's path (its folder holds scan-reports/)
  const std::string& configFilePath() const { return cfgFile; }

private:
  friend class ScribbleTest;

  DocumentList* documentList = NULL;
  TagDocList* tagDocList = NULL;
  std::string cfgFile;
  std::string fileExt;
  std::string httpUserAgent;
  std::string currFolder;
  std::vector<std::string> recentDocs;
  std::vector< std::unique_ptr<Action> > recentFileActions;
  //std::string backupFilename;
  int clipboardSerial = 0;  // iOS and Windows
  bool backToDocList = true;
  bool delayedShowDocList = false;
  bool disableConfigSave = false;
  size_t historyPos = 0;  // used in penChanged

  bool maybeSave(bool prompt = false);
  // editor tabs, see the public section
  bool showTabInArea(int idx, ScribbleArea* area);
  void attachDoc(ScribbleDoc* doc, ScribbleArea* area, const TabViewState* view);
  ScribbleDoc* detachDoc(ScribbleArea* area);
  void releaseDocIfOrphan(ScribbleDoc* doc);
  void rebuildShownDocs();
  void showUntitledInArea(ScribbleArea* area);
  bool saveTabDoc(ScribbleDoc* doc);
  void unloadIdleTabs();
  void restoreTabs();
  void updateSplitLabels();
  ScribbleArea* areaAt(Point pos) const;
  int tabInsertAnchor = -1;
  Timer* tabUnloadTimer = NULL;
  bool checkExtModified();
  bool checkExtModified(ScribbleDoc* doc);
  void doNewDocument();
  bool doOpenDocument(std::string filename);
  bool doOpenDocument(IOStream* filestrm);
  void populateRecentFiles();
  void saveConfig();
  void setWinTitle(const std::string& filename);
  void onLoadFile(const std::string& filename, bool addrecent = true);
  void sendFile(const std::string& body, const std::string& attachfile);
  // several files in one share sheet (mobile only)
  void sendFiles(const std::string& body, const std::vector<std::string>& attachfiles);
  bool openOrCreateDoc(bool cancelable = false);
  // the two document browsers behind openOrCreateDoc(), chosen by the useTagDocList pref
  bool openOrCreateDocClassic(bool cancelable = false);
  bool openOrCreateDocTagged(bool cancelable = false);
  void gotoSelectedPage();
  std::string execDocumentList(int mode, const char* exts = NULL, bool cancelable = true) ;
  std::string createRecoveryName(std::string filename, const char* toappend = " - recovered");
  std::string docDisplayName(std::string filename, int maxwidth=0);
  std::string docShortName(const std::string& filename, int maxwidth=0);
  Clipboard* importExternalDoc(SvgDocument* doc);
  bool openExternalDoc();
  // the library is in use whenever the tag document browser is (iOS keeps its own document picker)
  bool libraryManaged() const;
  bool isInLibrary(const std::string& filename) const;
  std::string defaultLibraryBase() const;
  void initLibrary();
  void adoptPermanentLibrary();
  bool relocateLibrary(const std::string& newBase);
  void offerLibraryMigration();
  void askDefaultPageSize();
  bool moveLibraryTo(const std::string& newRoot);
  bool importActiveDocToLibrary(const std::string& srcFile);
#if PLATFORM_ANDROID
  Semaphore saveSem;
#endif
  // sync
  bool syncSignIn(const Url& baseurl);
  bool syncSavedLogin(const Url& baseurl, std::string* user, std::string* pwHash);
  static std::string syncPasswordHash(const std::string& password);
  bool syncAuth(const Url& baseurl, const std::string& user, const std::string& pwHash, bool saveuser, bool savepw,
      std::string* error);
#if SUMI_QT_HOST
  int hostWhiteboardOpen(std::string* message);
#endif
  std::string syncAPICall(const Url& baseurl, const std::string& route);
  bool doSharedDoc(std::string host, std::string reply, bool master);

  Toolbar* notifyBar = NULL;
  TextBox* notifyText = NULL;
  Timer* notifyTimer = NULL;
  Timer* autoSaveTimer = NULL;
  Timer* journalTimer = NULL;
  Timer* penSaveTimer = NULL;  // debounced config write after a pen or width preset change
  std::string syncSession;  // session cookie

  static const int volUpActions[];
  static const int volDnActions[];
};
