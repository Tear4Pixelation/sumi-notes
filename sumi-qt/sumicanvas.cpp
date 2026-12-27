#include "sumicanvas.h"

#include <algorithm>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQuickGraphicsDevice>
#include <QSurfaceFormat>
#include <cstdio>
#include <QQuickWindow>
#include <QScreen>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QXmlStreamReader>
#include <QFileInfo>
#include <QEventLoop>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QStyleHints>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QStandardPaths>
#include <cmath>
#include <vector>
#include "qthost_api.h"
#include "pageprovider.h"
#include "sumipane.h"
#include "haptics.h"
#include <QMouseEvent>
#include <QHoverEvent>
#include <QWheelEvent>
#include <QMetaEnum>
#include <QTimer>
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
#include <QSocketNotifier>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#endif
#ifdef Q_OS_IOS
#include "ios/iosplatform.h"
#endif
#include <vector>

static int commandLineArgc = 0;
static char** commandLineArgv = nullptr;

// Frame statistics, for the input diagnostics readout (one line, once a second) and SUMI_FRAME_STATS (stderr):
//  Qt's whole frame (sync, the core's panes, QML), the core's share of it, the time between frames and the
//  time the canvas took per touch event.  SUMI_FRAME_STATS=1 adds glFinish() so the GPU's work counts too,
//  and logs a QTFRAMESTATS summary each second; =2 also a QTFRAME line per frame and a QTINPUT line per touch
//  event (as the core's own frame stats, application.cpp).  Without glFinish (the readout on a device) the
//  times are what the CPU spent; frames far apart while those stay short mean the GPU or vsync holds it.
namespace {
struct QtFrameStats
{
  int level = qEnvironmentVariableIntValue("SUMI_FRAME_STATS");
  bool readout = false;  // the input diagnostics readout is shown
  QElapsedTimer clock;
  qint64 frameStart = -1, coreStart = -1, previousEnd = -1, windowStart = -1;
  int frames = 0, inputEvents = 0, uiChanges = 0;
  double lastCoreMs = 0;
  double totalMs = 0, maxMs = 0, coreMs = 0, maxCoreMs = 0, intervalSumMs = 0, maxIntervalMs = 0, inputMs = 0;
  QString summary;

  bool active() const { return level > 0 || readout; }
  qint64 now()
  {
    if(!clock.isValid())
      clock.start();
    return clock.nsecsElapsed();
  }
  void begin()
  {
    if(active())
      frameStart = now();
    lastCoreMs = 0;
  }
  void beginCore()
  {
    if(active())
      coreStart = now();
  }
  void endCore()
  {
    if(coreStart < 0)
      return;
    const double ms = (now() - coreStart)/1e6;
    coreStart = -1;
    lastCoreMs = ms;
    coreMs += ms;
    maxCoreMs = std::max(maxCoreMs, ms);
  }
  void input(double ms)
  {
    if(!active())
      return;
    if(level > 1)
      std::fprintf(stderr, "QTINPUT %.3f ms\n", ms);
    ++inputEvents;
    inputMs += ms;
  }
  // the whole UI re-read (uiChanged): should be rare - not once per pan or pinch step
  void uiChanged()
  {
    if(!active())
      return;
    ++uiChanges;
    if(level > 1)
      std::fprintf(stderr, "QTUI\n");
    if(readout)
      qInfo("perf: uiChanged");
  }
  // true when a new summary is ready
  bool end()
  {
    if(frameStart < 0)
      return false;
    if(level > 0) {
      if(QOpenGLContext* context = QOpenGLContext::currentContext())
        context->functions()->glFinish();
    }
    const qint64 end = now();
    const double frameMs = (end - frameStart)/1e6;
    const double intervalMs = previousEnd < 0 ? 0 : (end - previousEnd)/1e6;
    previousEnd = end;
    frameStart = -1;
    if(level > 1)
      std::fprintf(stderr, "QTFRAME %.2f ms, interval %.2f ms\n", frameMs, intervalMs);
    // on a device (input diagnostics on): every frame in the system log, for idevicesyslog / Console
    if(readout)
      qInfo("perf: frame %.2f ms canvas %.2f ms gap %.1f ms", frameMs, lastCoreMs, intervalMs);
    // a pause (nothing to draw) is not a slow frame: the window restarts after one
    if(frames > 0 && intervalMs > 250)
      reset(end);
    if(frames == 0)
      windowStart = end;
    else {
      intervalSumMs += intervalMs;
      maxIntervalMs = std::max(maxIntervalMs, intervalMs);
    }
    ++frames;
    totalMs += frameMs;
    maxMs = std::max(maxMs, frameMs);
    if(end - windowStart < 1000000000LL || frames < 2)
      return false;
    summary = QStringLiteral("%1 fps (longest gap %2 ms) | frame %3 ms (max %4) | canvas %5 ms (max %6) | touch %7 ms | ui %8")
        .arg(1000.0*(frames - 1)/intervalSumMs, 0, 'f', 0).arg(maxIntervalMs, 0, 'f', 0)
        .arg(totalMs/frames, 0, 'f', 1).arg(maxMs, 0, 'f', 1).arg(coreMs/frames, 0, 'f', 1).arg(maxCoreMs, 0, 'f', 1)
        .arg(inputEvents ? inputMs/inputEvents : 0, 0, 'f', 2).arg(uiChanges);
    if(level > 0)
      std::fprintf(stderr, "QTFRAMESTATS %s\n", qPrintable(summary));
    if(readout)
      qInfo("perf: summary %s", qPrintable(summary));
    reset(end);
    return true;
  }
  void reset(qint64 at)
  {
    frames = inputEvents = uiChanges = 0;
    totalMs = maxMs = coreMs = maxCoreMs = intervalSumMs = maxIntervalMs = inputMs = 0;
    windowStart = at;
  }
};
QtFrameStats qtFrameStats;
}  // namespace

static void* resolveGlFunction(const char* name)
{
  QOpenGLContext* context = QOpenGLContext::currentContext();
  return context ? reinterpret_cast<void*>(context->getProcAddress(name)) : nullptr;
}

// SDL's button masks, which the core reads (ScribbleInput::sdlEvent)
static unsigned int buttonMask(Qt::MouseButtons buttons)
{
  unsigned int mask = 0;
  if(buttons & Qt::LeftButton) mask |= SumiHost::BUTTON_LEFT;
  if(buttons & Qt::MiddleButton) mask |= SumiHost::BUTTON_MIDDLE;
  if(buttons & Qt::RightButton) mask |= SumiHost::BUTTON_RIGHT;
  return mask;
}

static QColor colorFromArgb(unsigned int argb)
{
  return QColor::fromRgba(argb);
}

SumiCanvas::SumiCanvas(QQuickItem* parent) : QQuickItem(parent)
{
  // the panes (SumiPane, its children in QML) take the input; this item is only their frame and the
  //  coordinate space of the QML floating over them
  setAcceptedMouseButtons(Qt::NoButton);
  // set from QML before the core starts on the first frame, so it is there for that frame
  connect(this, &SumiCanvas::canvasBackgroundChanged, this, [this](){
    if(!m_canvasDark.isValid() || !m_canvasLight.isValid())
      return;
    SumiHost::setCanvasBackground(m_canvasDark.rgb() & 0xFFFFFF, m_canvasLight.rgb() & 0xFFFFFF);
    if(m_ready)
      requestFrame();
  });
  connect(this, &SumiCanvas::collapseButtonChanged, this, [this](){
    if(!m_collapseButton.isValid() || !m_collapseButtonIcon.isValid())
      return;
    SumiHost::setCollapseButtonColors(m_collapseButton.rgb() & 0xFFFFFF, m_collapseButtonIcon.rgb() & 0xFFFFFF);
    if(m_ready)
      requestFrame();
  });
  // SUMI_INPUT_DIAGNOSTICS=1: the readout on from the start, whatever the setting (testing)
  m_inputDiagnostics = qEnvironmentVariableIntValue("SUMI_INPUT_DIAGNOSTICS") != 0;
  Haptics::setLogging(m_inputDiagnostics);
  qtFrameStats.readout = m_inputDiagnostics;
  // nothing here is drawn by a scene graph node: the core draws each pane under the scene graph
  setFlag(ItemHasContents, false);
  // SDL's queue carries the core's timers (long press, kinetic scroll, hold to snap) and wakeups from
  //  its background threads.  It is pumped when something is pushed to it (wakeHandler, an SDL event watch),
  //  not polled: an idle app must not wake up (battery).  This timer only retries a pump the core could not
  //  take yet (a message box waiting)
  m_pumpTimer.setSingleShot(true);
  m_pumpTimer.setInterval(50);
  // the whole UI is re-read once the current page has stayed this long (syncFromCore, pageChanged)
  m_settleFrameTimer.setSingleShot(true);
  connect(&m_settleFrameTimer, &QTimer::timeout, this, &SumiCanvas::requestCanvasFrame);
  m_outlineLoadTimer.setInterval(16);
  connect(&m_outlineLoadTimer, &QTimer::timeout, this, &SumiCanvas::outlineLoadTick);
  m_pageSettleTimer.setSingleShot(true);
  m_pageSettleTimer.setInterval(250);
  connect(&m_pageSettleTimer, &QTimer::timeout, this, [this](){
    m_stateHash = 0;
    syncFromCore();
  });
  connect(&m_pumpTimer, &QTimer::timeout, this, &SumiCanvas::pumpCore);
  // direct: on iOS the state change arrives inside UIKit's callback, and the save must be done before it
  //  returns (the app may be killed once in the background)
  connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &SumiCanvas::onApplicationStateChanged,
      Qt::DirectConnection);
  // SUMI_LIFECYCLE_SIGNALS=1: SIGUSR1/SIGUSR2 act as going to the background / coming back (Linux, testing)
  if(qEnvironmentVariableIntValue("SUMI_LIFECYCLE_SIGNALS"))
    installLifecycleTestSignals();
}

// The ugui app saves on SDL_APP_WILLENTERBACKGROUND, which SDL sends on every resign active (Control Center, the
//  app switcher, a call, the home gesture) and stops drawing on DIDENTERBACKGROUND; Qt's Inactive and Suspended
//  are those two.  Desktop only gets Inactive when another window is focused: nothing to do there (window close
//  and SIGTERM save through shutdownCore)
void SumiCanvas::onApplicationStateChanged(Qt::ApplicationState state)
{
#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
  applyLifecycleState(state);
#else
  Q_UNUSED(state);
#endif
}

void SumiCanvas::applyLifecycleState(Qt::ApplicationState state)
{
  if(!m_ready)
    return;
  if(state == Qt::ApplicationActive) {
    if(m_appSuspended) {
      m_appSuspended = false;
      SumiHost::setSuspended(false);
      requestFrame();
    }
    return;
  }
  // inside a frame the core is mid-call; never seen in practice since Qt does not render in this callback.  A
  //  waiting message box or picker does not stop it: the ugui app saved from its event filter in any state too
  if(!m_rendering)
    SumiHost::appSuspending();
  else
    qWarning("Sumi: app suspending during a frame, not saved");
  if(state == Qt::ApplicationSuspended || state == Qt::ApplicationHidden) {
    m_appSuspended = true;
    m_settleFrameTimer.stop();
    SumiHost::setSuspended(true);
  }
}

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
// Debug hook for the mobile lifecycle on the desktop: SIGUSR1 runs what iOS's lock or home gesture does
//  (Inactive, then Suspended: the save, then no GL), SIGUSR2 what coming back does (Active).  With a SIGKILL
//  after SIGUSR1 this is "iOS killed the suspended app" (docs/agent/qt-spike.md, "Background save").  As in
//  main.cpp, the handler only writes to a socket; the notifier acts from the event loop, as UIKit's callback would
static int lifecycleSignalPipe[2] = {-1, -1};

static void onLifecycleSignal(int signum)
{
  const char byte = signum == SIGUSR1 ? 1 : 2;
  [[maybe_unused]] ssize_t written = ::write(lifecycleSignalPipe[0], &byte, 1);
}

void SumiCanvas::installLifecycleTestSignals()
{
  if(lifecycleSignalPipe[0] >= 0 || ::socketpair(AF_UNIX, SOCK_STREAM, 0, lifecycleSignalPipe) != 0)
    return;
  QSocketNotifier* notifier = new QSocketNotifier(lifecycleSignalPipe[1], QSocketNotifier::Read, this);
  connect(notifier, &QSocketNotifier::activated, this, [this](){
    char byte = 0;
    if(::read(lifecycleSignalPipe[1], &byte, 1) != 1)
      return;
    if(byte == 1) {
      fprintf(stderr, "Sumi: simulated background (Inactive, Suspended)\n");
      applyLifecycleState(Qt::ApplicationInactive);
      applyLifecycleState(Qt::ApplicationSuspended);
    }
    else {
      fprintf(stderr, "Sumi: simulated foreground (Active)\n");
      applyLifecycleState(Qt::ApplicationActive);
    }
  });
  struct sigaction action = {};
  action.sa_handler = onLifecycleSignal;
  sigemptyset(&action.sa_mask);
  action.sa_flags = SA_RESTART;
  sigaction(SIGUSR1, &action, nullptr);
  sigaction(SIGUSR2, &action, nullptr);
}
#else
void SumiCanvas::installLifecycleTestSignals() {}
#endif

void SumiCanvas::setCommandLine(int argc, char** argv)
{
  commandLineArgc = argc;
  commandLineArgv = argv;
}

// the core's rule (ScribbleApp's constructor): an argument that is not an option is the document
bool SumiCanvas::commandLineDocument() const
{
  for(int i = 1; i < commandLineArgc; ++i) {
    if(commandLineArgv[i][0] != '-')
      return true;
  }
  return false;
}

void SumiCanvas::itemChange(ItemChange change, const ItemChangeData& value)
{
  if(change == ItemSceneChange) {
    if(m_window) {
      qApp->removeEventFilter(this);
      disconnect(m_window, nullptr, this, nullptr);
    }
    m_window = value.window;
    if(m_window) {
      // before the window's first frame: the GL context every window draws with
      adoptSharedContext(m_window);
      // after the frame's clear, before Qt Quick draws its items: the canvas goes underneath the QML
      connect(m_window, &QQuickWindow::beforeRenderPassRecording, this, &SumiCanvas::renderCanvas,
          Qt::DirectConnection);
      // frame statistics (SUMI_FRAME_STATS, the input diagnostics readout); each a no-op while neither is on
      connect(m_window, &QQuickWindow::beforeSynchronizing, this, [](){ qtFrameStats.begin(); },
          Qt::DirectConnection);
      connect(m_window, &QQuickWindow::afterRendering, this, [this](){
        // a summary arrives inside the frame: shown from the event loop, as QML may not change mid frame
        if(qtFrameStats.end() && qtFrameStats.readout)
          QMetaObject::invokeMethod(this, [this](){
            m_frameStatsText = qtFrameStats.summary;
            emit frameStatsChanged();
          }, Qt::QueuedConnection);
      }, Qt::DirectConnection);
      // the GL context is still current here, so the core can free its textures and framebuffers
      connect(m_window, &QQuickWindow::sceneGraphInvalidated, this, &SumiCanvas::shutdownCore,
          Qt::DirectConnection);
      // The window's pointer events are taken from the application's event filter, which runs before any
      //  filter on the window itself (QCoreApplication::notify): a visible Qt Quick Controls overlay installs
      //  itself on the window (qquickoverlay.cpp, "installs itself as an event filter on the window"), after
      //  this item, so it ran first and ate every touch event and mouse press (returns true, delivering them
      //  to Qt Quick) - no finger ever reached touchInput.  eventFilter() looks at the window's events only.
      qApp->installEventFilter(this);
      // iPadOS 26 window controls come and go with the window's size (windowed vs full screen)
      connect(m_window, &QWindow::widthChanged, this, &SumiCanvas::updateWindowInsets);
      connect(m_window, &QWindow::heightChanged, this, &SumiCanvas::updateWindowInsets);
      connect(m_window, &QWindow::safeAreaMarginsChanged, this, &SumiCanvas::updateWindowInsets);
      updateWindowInsets();
      // as the ugui app on focus: documents changed on disk meanwhile are noticed (checkExtModified)
      connect(m_window, &QWindow::activeChanged, this, &SumiCanvas::onActiveChanged, Qt::QueuedConnection);
    }
  }
  QQuickItem::itemChange(change, value);
}

void SumiCanvas::renderCanvas()
{
  if(!m_window || m_initFailed || m_appSuspended)
    return;
  m_window->beginExternalCommands();
  m_rendering = true;
  if(!m_ready) {
    // the core is started on the first frame because nanovg needs the GL context, which only exists now
    const qreal ratio = m_window->effectiveDevicePixelRatio();
    QScreen* screen = m_window->screen();
    const QSize screenSize = screen ? screen->size() * ratio : QSize(1920, 1080);
    if(SumiHost::init(commandLineArgc, commandLineArgv, resolveGlFunction, float(ratio),
        screenSize.width(), screenSize.height())) {
      m_ready = true;
      // uiTheme 0 follows the system's light/dark (chrome only); unknown (no system preference) counts as light
      QStyleHints* styleHints = QGuiApplication::styleHints();
      SumiHost::setSystemLightTheme(styleHints->colorScheme() != Qt::ColorScheme::Dark);
      connect(styleHints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme scheme) {
        SumiHost::setSystemLightTheme(scheme != Qt::ColorScheme::Dark);
        syncFromCore();
        requestFrame();
        emit uiChanged();
        emit prefsChanged();
      });
#ifdef Q_OS_IOS
      // an iPad comes with a pen: one finger scrolls from the first launch (Settings > Pen & Touch > One finger)
      if(iosIsPad())
        SumiHost::assumePenDevice();
#endif
      SumiHost::setMessageBoxHandler(&SumiCanvas::messageBoxHandler, this);
      SumiHost::setFilePickerHandler(&SumiCanvas::filePickerHandler, this);
      SumiHost::setProgressHandler(&SumiCanvas::progressHandler, this);
      SumiHost::setPageNumberHandler(&SumiCanvas::pageNumberHandler, this);
      SumiHost::setWaitHandler(&SumiCanvas::waitHandler, &SumiCanvas::waitEndHandler, this);
      SumiHost::setWakeHandler(&SumiCanvas::wakeHandler, this);
      // whatever start-up queued before the handler was there
      QMetaObject::invokeMethod(this, &SumiCanvas::pumpCore, Qt::QueuedConnection);
      QMetaObject::invokeMethod(this, [this](){ syncFromCore(); emit readyChanged(); }, Qt::QueuedConnection);
      // the start-up questions wait until the screen behind them is up
      QMetaObject::invokeMethod(this, &SumiCanvas::runStartup, Qt::QueuedConnection);
    }
    else {
      m_initFailed = true;
      qWarning("Sumi core failed to start");
    }
  }
  if(m_ready)
    renderPanes(m_window);
  m_rendering = false;
  m_window->endExternalCommands();
}

void SumiCanvas::renderPanes(QQuickWindow* window)
{
  {
    // each pane's place in its window, in device pixels; a hidden pane (the second one, unsplit) and every
    //  pane of another window stay empty, so the core draws only this window's
    const qreal ratio = window->effectiveDevicePixelRatio();
    int rects[4*SumiHost::MAX_PANES] = {};
    for(const QPointer<SumiPane>& item : std::as_const(m_panes)) {
      if(!item || !item->isVisible() || item->window() != window || item->pane() < 0 || item->pane() >= SumiHost::MAX_PANES)
        continue;
      const int pane = item->pane();
      const QRectF rect = item->mapRectToScene(item->boundingRect());
      const int left = int(rect.left()*ratio + 0.5), top = int(rect.top()*ratio + 0.5);
      rects[4*pane] = left;
      rects[4*pane + 1] = top;
      rects[4*pane + 2] = int(rect.right()*ratio + 0.5) - left;
      rects[4*pane + 3] = int(rect.bottom()*ratio + 0.5) - top;
    }
    qtFrameStats.beginCore();
    SumiHost::render(rects, SumiHost::MAX_PANES, int(window->height()*ratio + 0.5));
    qtFrameStats.endCore();
    // a page image uploaded in bands wants the next frame; a pinch preview a sharp frame once it settles
    if(const int delay = SumiHost::canvasFrameDelay(); delay >= 0) {
      QMetaObject::invokeMethod(this, [this, delay](){
        if(delay == 0)
          requestFrame();
        else
          m_settleFrameTimer.start(delay);
      }, Qt::QueuedConnection);
    }
    for(const QPointer<SumiPane>& item : std::as_const(m_panes)) {
      if(item && item->isVisible() && item->window() == window)
        item->pollCore();
    }
    // a pane that moved or changed size was resized in the core just now: what QML places by the core's
    //  positions (the selection popup, the patch panel) is read again, after this frame
    if(m_panesMoved) {
      m_panesMoved = false;
      QMetaObject::invokeMethod(this, [this](){ m_stateHash = 0; syncFromCore(); }, Qt::QueuedConnection);
    }
  }
}

// --- document windows (docs/agent/qt-spike.md "Multiple windows")

void SumiCanvas::adoptSharedContext(QQuickWindow* window)
{
  static QOpenGLContext* sharedContext = nullptr;
  if(!sharedContext) {
    sharedContext = new QOpenGLContext(qApp);
    // the format Qt Quick asks of its windows (depth and stencil included): a context made from the plain
    //  default format could not be made current on Qt's offscreen fallback surface when a window's
    //  renderer is torn down ("QRhiGles2: Failed to make context current" at quit)
    sharedContext->setFormat(window ? window->requestedFormat() : QSurfaceFormat::defaultFormat());
    if(window && window->screen())
      sharedContext->setScreen(window->screen());
    if(!sharedContext->create())
      qWarning("Sumi: the shared GL context could not be created");
  }
  if(window && !window->isSceneGraphInitialized())
    window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(sharedContext));
}

void SumiCanvas::attachWindow(QQuickWindow* window, int slot)
{
  if(!window || m_documentWindows.contains(window))
    return;
  adoptSharedContext(window);
  m_documentWindows.insert(window, slot);
  connect(window, &QQuickWindow::beforeRenderPassRecording, this, [this, window](){
    // the core starts in the main window's first frame; until then, and suspended, nothing to draw
    if(!m_ready || m_appSuspended || !m_documentWindows.contains(window))
      return;
    window->beginExternalCommands();
    m_rendering = true;
    renderPanes(window);
    m_rendering = false;
    window->endExternalCommands();
  }, Qt::DirectConnection);
  // the keyboard came to this window (a click, Alt+Tab, the iPad scene made key): its pane is the one the
  //  toolbar and the shortcuts act on
  connect(window, &QWindow::activeChanged, this, [this, window](){
    if(window->isActive())
      activateWindowPane(window);
  }, Qt::QueuedConnection);
  connect(window, &QObject::destroyed, this, [this, window](){ m_documentWindows.remove(window); });
  requestFrame();
}

void SumiCanvas::closeDocumentWindow(QQuickWindow* window, int slot)
{
  m_documentWindows.remove(window);
#ifdef Q_OS_IOS
  if(window) {
    iosForgetWindow(window);
    // closed from inside (its tab closed, Exit): its scene would stay, empty; a scene that went is not here any more
    const QString scene = m_sceneWindows.key(window);
    if(!scene.isEmpty()) {
      m_sceneWindows.remove(scene);
      if(!m_quitting)
        iosDismissScene(scene.toUtf8().constData());
    }
  }
#endif
  // quitting: the main window's close already saved everything (saveForQuit), and the core shuts down next
  if(m_quitting || !m_ready || slot < 0 || SumiHost::windowTab(slot) == -2)
    return;
  // the core may be inside a question (a save prompt in the main window): the slot is closed once it is free
  if(!coreAvailable()) {
    QTimer::singleShot(100, this, [this, slot](){ closeDocumentWindow(nullptr, slot); });
    return;
  }
  SumiHost::closeWindow(slot);
  syncFromCore();
  requestFrame();
}

void SumiCanvas::activateWindowPane(QQuickWindow* window)
{
  if(!coreAvailable() || !window)
    return;
  const int current = SumiHost::activePane();
  int wanted = current;
  if(window == m_window)
    wanted = current < 2 ? current : (m_mainActivePane == 1 && SumiHost::splitLayout() > 0 ? 1 : 0);
  else if(m_documentWindows.contains(window))
    wanted = 2 + m_documentWindows.value(window);
  if(wanted == current)
    return;
  if(current < 2)
    m_mainActivePane = current;
  SumiHost::activatePane(wanted);
  syncFromCore();
  requestFrame();
}

bool SumiCanvas::openDocumentWindow(int tab)
{
  if(!coreAvailable() || tab < 0 || tab >= m_tabs.size())
    return false;
#ifdef Q_OS_IOS
  // the system makes the scene; the window is made when it connects (iosSceneConnected), showing this tab
  char path[4096];
  if(SumiHost::tabPath(tab, path, sizeof(path)) <= 0)
    return false;
  return iosRequestDocumentScene(path);
#else
  if(SumiHost::activePane() < 2)
    m_mainActivePane = SumiHost::activePane();
  const int slot = SumiHost::openWindow(tab);
  syncFromCore();
  requestFrame();
  if(slot < 0)
    return false;
  emit documentWindowRequested(slot, QString());
  return true;
#endif
}

void SumiCanvas::placeWindowInScene(QQuickWindow* window, const QString& scene)
{
#ifdef Q_OS_IOS
  m_sceneWindows.insert(scene, window);
  iosPlaceWindowInScene(window, scene.toUtf8().constData());
#else
  Q_UNUSED(window);
  Q_UNUSED(scene);
#endif
}

qreal SumiCanvas::windowControlsLeadingFor(QQuickWindow* window) const
{
#ifdef Q_OS_IOS
  double leading = 0, top = 0;
  iosWindowControlsInsets(window, &leading, &top);
  return leading;
#else
  Q_UNUSED(window);
  return 0;
#endif
}

QVariantList SumiCanvas::windowTabs() const
{
  QVariantList tabs;
  for(int slot = 0; slot < SumiHost::MAX_WINDOWS; ++slot)
    tabs.append(m_ready ? SumiHost::windowTab(slot) : -2);
  return tabs;
}

bool SumiCanvas::documentWindowsAvailable() const
{
  if(!m_ready || m_tabs.isEmpty())
    return false;
#ifdef Q_OS_IOS
  return iosSupportsMultipleScenes();
#else
  for(int slot = 0; slot < SumiHost::MAX_WINDOWS; ++slot) {
    if(SumiHost::windowTab(slot) == -2)
      return true;
  }
  return false;
#endif
}

void SumiCanvas::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
  QQuickItem::geometryChange(newGeometry, oldGeometry);
  requestFrame();
}

void SumiCanvas::shutdownCore()
{
  if(!m_ready)
    return;
  SumiHost::setWakeHandler(nullptr, nullptr);
  m_pumpTimer.stop();
  m_ready = false;
  // a box asked while the core shuts down cannot be shown any more: noted in the log, answered as dismissed
  SumiHost::setMessageBoxHandler(nullptr, nullptr);
  SumiHost::setFilePickerHandler(nullptr, nullptr);
  SumiHost::setProgressHandler(nullptr, nullptr);
  SumiHost::setPageNumberHandler(nullptr, nullptr);
  SumiHost::setWaitHandler(nullptr, nullptr, nullptr);
  if(m_waitLoop)
    m_waitLoop->exit();
  if(m_messageBoxLoop)
    m_messageBoxLoop->exit();
  if(m_filePickerLoop)
    m_filePickerLoop->exit();
  if(m_pageNumberLoop)
    m_pageNumberLoop->exit();
  SumiHost::shutdown();
}

// any thread: an event was pushed to the core's queue.  One pump is posted until it has run
void SumiCanvas::wakeHandler(void* context)
{
  SumiCanvas* canvas = static_cast<SumiCanvas*>(context);
  if(!canvas->m_wakePosted.exchange(true))
    QMetaObject::invokeMethod(canvas, [canvas](){
      canvas->m_wakePosted = false;
      canvas->pumpCore();
    }, Qt::QueuedConnection);
}

void SumiCanvas::pumpCore()
{
  if(!m_ready)
    return;
  ++m_pumpWakeups;
  if(qtFrameStats.level > 1)
    std::fprintf(stderr, "QTPUMP %d\n", m_pumpWakeups);
  if(qtFrameStats.readout)
    qInfo("perf: wakeup %d", m_pumpWakeups);
  // not while a message box waits: a timer could run a second core call inside the waiting one.  A wait for
  //  the server is the exception: what it waits for arrives as core events (waitForCore)
  if(waitMayPump()) {
    m_waitPumping = true;
    const bool processed = SumiHost::pumpEvents();
    m_waitPumping = false;
    if(processed) {
      syncFromCore();
      requestCanvasFrame();
    }
    return;
  }
  if(!coreAvailable()) {
    m_pumpTimer.start();  // what woke us is still queued: try again shortly
    return;
  }
  if(SumiHost::pumpEvents()) {
    syncFromCore();
    requestCanvasFrame();
  }
}

// after a pump: a frame only if the canvas changed - QML that changed asks for its own frame.  A timer that
//  changed nothing (the external modification check every 5 s) then costs no frame
void SumiCanvas::requestCanvasFrame()
{
  if(SumiHost::canvasNeedsRender())
    requestFrame();
}

void SumiCanvas::requestFrame()
{
  // suspended: iOS refuses GL in the background; the frame is asked for again on becoming active
  if(m_window && !m_appSuspended) {
    m_window->update();
    // a document window's pane can change from anywhere (the same document edited in the main window, a
    //  tool change); a window whose panes have nothing new copies its retained framebuffers, nothing more
    for(auto it = m_documentWindows.cbegin(); it != m_documentWindows.cend(); ++it)
      it.key()->update();
  }
}

// the core can change its tool or pen itself (switch back after an erase, a pen button), so the
//  properties are read back after anything that reached it
// diagnostics: which state signal syncFromCore() emitted (QTSIG lines, perf: lines on a device) - a
//  signal firing on every pan step re-evaluates its QML bindings every frame
static void logSignal(const char* name)
{
  if(qtFrameStats.level > 1)
    std::fprintf(stderr, "QTSIG %s\n", name);
  if(qtFrameStats.readout)
    qInfo("perf: sig %s", name);
}

void SumiCanvas::syncFromCore()
{
  if(!m_ready)
    return;
  takeNotices();
  const int zoomPercent = int(SumiHost::zoomLevel()*100 + 0.5f);
  const bool fitHint = SumiHost::fitHint();
  // one tick when a pinch comes within reach of Fit (the core's hint turns on), not while it stays there
  if(fitHint && !m_fitHint)
    Haptics::fire(QStringLiteral("fit"));
  // the core's own snaps (a recognized shape, a 45 degree angle), counted there
  const unsigned long long hapticTicks = SumiHost::hapticTicks();
  if(hapticTicks != m_hapticTicks) {
    m_hapticTicks = hapticTicks;
    Haptics::fire(QStringLiteral("snap"));
  }
  if(zoomPercent != m_zoomPercent || fitHint != m_fitHint) {
    m_zoomPercent = zoomPercent;
    m_fitHint = fitHint;
    logSignal("zoom");
    emit zoomChanged();
  }
  const unsigned long long hash = SumiHost::uiStateHash();
  // The current page alone (dragging the scroller, a fast pan: a new page every frame) updates the navigation
  //  bar through pageChanged; the whole UI is re-read once the page has stayed for a moment, for anything else
  //  showing the page (pageSettled).  Re-reading it every frame cost more than the frame on the iPad
  const unsigned long long pageHash = SumiHost::pageStateHash();
  if(pageHash != m_pageHash) {
    m_pageHash = pageHash;
    logSignal("page");
    emit pageChanged();
    if(hash == m_stateHash)
      m_pageSettleTimer.start();
  }
  if(hash != m_stateHash) {
    m_stateHash = hash;
    m_pageSettleTimer.stop();
    QStringList tabs;
    char title[512];
    for(int i = 0; i < SumiHost::tabCount(); ++i) {
      SumiHost::tabTitle(i, title, sizeof(title));
      tabs.append(QString::fromUtf8(title));
    }
    m_tabs = tabs;
    float popupX = 0, popupY = 0;
    bool pasteOnly = false;
    const bool popupWasOpen = m_selectionPopupOpen;
    m_selectionPopupOpen = SumiHost::selectionPopup(&popupX, &popupY, &pasteOnly);
    // the core's positions are the active pane's; QML places things in this item
    const QPointF paneOffset = activePaneOffset();
    setSelectionPopupPos(QPointF(popupX, popupY) + paneOffset);
    m_selectionPopupPasteOnly = pasteOnly;
    // input diagnostics: when the selection bar opens and closes (a close caused by a pointer event is
    //  listed just before that event's own line)
    if(m_selectionPopupOpen != popupWasOpen) {
      logInput(m_selectionPopupOpen ? QStringLiteral("selection bar open at (%1,%2) in %3x%4%5")
          .arg(qRound(m_selectionPopupPos.x())).arg(qRound(m_selectionPopupPos.y()))
          .arg(qRound(width())).arg(qRound(height())).arg(pasteOnly ? QStringLiteral(", paste only") : QString())
          : QStringLiteral("selection bar closed"));
    }
    SumiHost::RegionState region;
    m_regionSelected = SumiHost::selectedRegion(&region);
    if(m_regionSelected) {
      m_regionRect = QRectF(QPointF(region.rect[0], region.rect[1]), QPointF(region.rect[2], region.rect[3]))
          .translated(paneOffset);
      m_regionView = QRectF(QPointF(region.view[0], region.view[1]), QPointF(region.view[2], region.view[3]))
          .translated(paneOffset);
      m_regionKind = region.kind;
      m_regionSpacing = region.spacing;
      m_regionSliderPos = region.sliderPos;
      m_regionOpaque = region.opaque;
      m_regionOutline = region.outline;
      m_regionAngled = region.angled;
      m_regionKeptMarks = region.keptMarks;
      float edge[4];
      std::vector<float> marks(1024), lines(4096);
      int lineCount = 0;
      int markCount = SumiHost::regionLineMarks(edge, marks.data(), int(marks.size()), lines.data(), int(lines.size()), &lineCount);
      m_regionMarks.clear();
      m_regionLines.clear();
      if(markCount >= 0) {
        m_regionEdgeTop = QPointF(edge[0], edge[1]) + paneOffset;
        m_regionEdgeBottom = QPointF(edge[2], edge[3]) + paneOffset;
        for(int ii = 0; ii < std::min(markCount, int(marks.size())); ++ii)
          m_regionMarks.append(qreal(marks[ii]));
        for(int ii = 0; ii < std::min(lineCount, int(lines.size())); ++ii)
          m_regionLines.append(qreal(lines[ii]));
      }
    }
    SumiHost::CropState crop;
    const bool cropWanted = SumiHost::cropState(&crop);
    m_cropKind = cropWanted ? crop.kind : 0;
    m_cropRevision = cropWanted ? int(crop.revision) : 0;
    unsigned int dialogRevision = 0;
    m_dialogKind = SumiHost::dialogRequest(&dialogRevision);
    m_dialogRevision = int(dialogRevision);
    SumiHost::LinkState link;
    m_linkRevision = SumiHost::linkState(&link) ? int(link.revision) : 0;
    SumiHost::ScanState scan;
    const bool scanOpen = SumiHost::scanState(&scan);
    m_scanStep = scanOpen ? scan.step : 0;
    m_scanRevision = scanOpen ? int(scan.revision) : 0;
    SumiHost::CameraState camera;
    m_cameraOpen = SumiHost::cameraState(&camera);
    ++m_revision;
    if(m_listsWanted)
      rebuildLists();
    qtFrameStats.uiChanged();
    emit uiChanged();
  }
  if(m_selectionPopupOpen) {
    // the bar follows the selection through a pan, a pinch or a move without the whole UI being re-read:
    //  whether it shows is in uiStateHash, where it is only here
    float popupX = 0, popupY = 0;
    bool pasteOnly = false;
    if(SumiHost::selectionPopup(&popupX, &popupY, &pasteOnly))
      setSelectionPopupPos(QPointF(popupX, popupY) + activePaneOffset());
    refreshSelection();
  }
  int tool = SumiHost::currentTool();
  if(tool != m_tool) {
    m_tool = tool;
    logSignal("tool");
    emit toolChanged();
  }
  QColor color = colorFromArgb(SumiHost::penColor());
  if(color != m_penColor) {
    m_penColor = color;
    logSignal("penColor");
    emit penColorChanged();
  }
  // the marker offers each swatch as its highlighter variant, so the row changes with the tool as well
  unsigned int argb[64];
  int count = SumiHost::penSwatches(argb, 64);
  QVariantList swatches;
  for(int i = 0; i < count; ++i)
    swatches.append(colorFromArgb(argb[i]));
  if(swatches != m_swatches) {
    m_swatches = swatches;
    logSignal("swatches");
    emit swatchesChanged();
  }
  // the width previews are drawn relative to each other (Tokens.penPreviewLine), not to the page's line
  //  spacing, so a page change needs no pen re-read
  refreshPen();
  refreshShapeProgress();
}

// the shape bar's state: compared on its own after every input and pump, a handful of fields and no point
//  positions, so dragging the last point of a polyline emits nothing
void SumiCanvas::refreshShapeProgress()
{
  SumiHost::ShapeProgressState state;
  QVariantMap progress{{"active", false}};
  if(SumiHost::shapeProgress(&state)) {
    progress = QVariantMap{
      {"active", true}, {"shapeId", state.shapeId}, {"curve", state.hasTightness},
      {"pointCount", state.pointCount}, {"closed", state.closed}, {"headStart", state.headStart},
      {"headEnd", state.headEnd}, {"rounded", state.rounded}, {"allowsHeads", state.allowsHeads},
      {"allowsRounding", state.allowsRounding}, {"hasTightness", state.hasTightness},
      // whole hundredths, the slider's steps: a float that round-trips differently is no change
      {"tightness", qRound(state.tightness * 100) / 100.0}};
  }
  if(progress != m_shapeProgress) {
    m_shapeProgress = progress;
    logSignal("shapeProgress");
    emit shapeProgressChanged();
  }
}

void SumiCanvas::afterShapeEdit()
{
  syncFromCore();
  requestFrame();
}

void SumiCanvas::setShapeHead(bool start, bool on)
{
  if(!coreAvailable())
    return;
  SumiHost::setShapeProgressHead(start, on);
  afterShapeEdit();
}

void SumiCanvas::setShapeRounded(bool on)
{
  if(!coreAvailable())
    return;
  SumiHost::setShapeProgressRounded(on);
  afterShapeEdit();
}

void SumiCanvas::setShapeClosed(bool on)
{
  if(!coreAvailable())
    return;
  SumiHost::setShapeProgressClosed(on);
  afterShapeEdit();
}

void SumiCanvas::setShapeTightness(qreal tightness)
{
  if(!coreAvailable())
    return;
  SumiHost::setShapeProgressTightness(float(tightness));
  afterShapeEdit();
}

void SumiCanvas::finishShape()
{
  if(!coreAvailable())
    return;
  SumiHost::finishShapeProgress();
  afterShapeEdit();
}

void SumiCanvas::cancelShape()
{
  if(!coreAvailable())
    return;
  SumiHost::cancelShapeProgress();
  afterShapeEdit();
}

void SumiCanvas::refreshPen()
{
  SumiHost::PenState state;
  if(!SumiHost::penState(&state))
    return;
  QVariantList presets;
  for(int i = 0; i < SumiHost::penWidthCount() && i < 8; ++i)
    presets.append(QVariantMap{{"width", state.presetWidths[i]},
        {"text", QString::fromUtf8(state.presetTexts[i])}});
  const QVariantMap pen{
    {"penMode", state.penMode}, {"relative", state.relative}, {"width", state.width},
    {"widthText", QString::fromUtf8(state.widthText)}, {"widthLabel", QString::fromUtf8(state.widthLabel)},
    {"presets", presets}, {"tip", state.tip},
    {"pressure", state.pressure}, {"centerOffered", state.centerOffered}, {"centerOnLine", state.centerOnLine},
    {"centerOffset", state.centerOffset}, {"snapToGrid", state.snapToGrid}, {"drawLines", state.drawLines},
    {"dashStyle", state.dashStyle}, {"drawTool", state.drawTool},
    {"tiltOffered", state.tiltOffered}, {"tiltNib", state.tiltNib},
    {"nibAngleOffered", state.nibAngleOffered}, {"nibAngle", state.nibAngle}};
  if(pen != m_pen) {
    m_pen = pen;
    logSignal("pen");
    emit penChanged();
  }
}

void SumiCanvas::afterPenEdit()
{
  syncFromCore();
  requestFrame();
}

void SumiCanvas::pickSwatch(int idx) { if(!m_ready) return; SumiHost::pickPenSwatch(idx); afterPenEdit(); }

int SumiCanvas::addSwatch(const QColor& color)
{
  if(!m_ready)
    return -1;
  const int idx = SumiHost::addPenSwatch(color.rgba());
  afterPenEdit();
  return idx;
}

void SumiCanvas::setSwatch(int idx, const QColor& color) { if(!m_ready) return; SumiHost::setPenSwatch(idx, color.rgba()); afterPenEdit(); }
void SumiCanvas::deleteSwatch(int idx) { if(!m_ready) return; SumiHost::deletePenSwatch(idx); afterPenEdit(); }
void SumiCanvas::insertCurrentSwatch(int idx) { if(!m_ready) return; SumiHost::insertCurrentPenSwatch(idx); afterPenEdit(); }
void SumiCanvas::pickPenColor(const QColor& color) { if(!m_ready) return; SumiHost::setPenColorPicked(color.rgba()); afterPenEdit(); }

QVariantList SumiCanvas::themeColors() const
{
  QVariantList colors;
  if(!m_ready)
    return colors;
  unsigned int raw[64], shown[64];
  const int count = SumiHost::penThemeColors(raw, shown, 64);
  for(int i = 0; i < count; ++i)
    colors.append(QVariantMap{{"raw", colorFromArgb(raw[i])}, {"shown", colorFromArgb(shown[i])}});
  return colors;
}

void SumiCanvas::setPenWidth(qreal width, int presetIdx) { if(!m_ready) return; SumiHost::setPenWidth(float(width), presetIdx); afterPenEdit(); }

void SumiCanvas::setPenWidthText(const QString& text, int presetIdx)
{
  if(!m_ready)
    return;
  SumiHost::setPenWidthText(text.toUtf8().constData(), presetIdx);
  afterPenEdit();
}

void SumiCanvas::stepPenWidth(int steps, int presetIdx) { if(!m_ready) return; SumiHost::stepPenWidth(steps, presetIdx); afterPenEdit(); }
void SumiCanvas::setPenWidthRelative(bool relative) { if(!m_ready) return; SumiHost::setPenWidthRelative(relative); afterPenEdit(); }
void SumiCanvas::setPenTip(int tip) { if(!m_ready) return; SumiHost::setPenTip(tip); afterPenEdit(); }
void SumiCanvas::setPenPressure(int percent) { if(!m_ready) return; SumiHost::setPenPressure(percent); afterPenEdit(); }
void SumiCanvas::setPenCenterOnLine(bool on) { if(!m_ready) return; SumiHost::setPenCenterOnLine(on); afterPenEdit(); }
void SumiCanvas::setPenCenterOffset(int percent) { if(!m_ready) return; SumiHost::setPenCenterOffset(percent); afterPenEdit(); }
void SumiCanvas::setPenSnapToGrid(bool on) { if(!m_ready) return; SumiHost::setPenSnapToGrid(on); afterPenEdit(); }
void SumiCanvas::setPenDrawLines(bool on) { if(!m_ready) return; SumiHost::setPenDrawLines(on); afterPenEdit(); }
void SumiCanvas::setPenDashStyle(int style) { if(!m_ready) return; SumiHost::setPenDashStyle(style); afterPenEdit(); }
void SumiCanvas::setPenTiltNib(bool on) { if(!m_ready) return; SumiHost::setPenTiltNib(on); afterPenEdit(); }
void SumiCanvas::setPenNibAngle(double degrees) { if(!m_ready) return; SumiHost::setPenNibAngle(degrees); afterPenEdit(); }

void SumiCanvas::takeNotices()
{
  char text[512];
  // the core's status messages (its notify bar): shown as they are
  while(SumiHost::takeStatus(text, sizeof(text)) > 0)
    emit notice(QString::fromUtf8(text).trimmed());
  while(SumiHost::takeNotice(text, sizeof(text)) > 0) {
    const QString message = QString::fromUtf8(text).trimmed();
    // an empty notice is a skipped dialog, named after the command that opened it
    if(message.isEmpty())
      emit notice(m_lastCommandTitle.isEmpty() ? tr("This dialog isn't in the Qt UI yet")
          : tr("%1 isn't in the Qt UI yet").arg(m_lastCommandTitle));
    else
      emit notice(tr("Message not shown: %1").arg(message));
  }
}

int SumiCanvas::messageBoxHandler(void* context, int type, const char* title, const char* message,
    const char* const* buttons, int buttonCount)
{
  QStringList labels;
  for(int i = 0; i < buttonCount; ++i)
    labels.append(QString::fromUtf8(buttons[i]));
  return static_cast<SumiCanvas*>(context)->askMessageBox(type, QString::fromUtf8(title),
      QString::fromUtf8(message), labels);
}

// Every caller of ScribbleApp::messageBox needs the answer before it goes on, so a question waits for it in
//  a nested event loop, as the ugui app's execDialog() did in its own.  While it waits the core is inside
//  that call: coreAvailable() turns away input, pumping and commands, so only rendering reaches it (which
//  ugui's loop did too).  A box with one button has a known answer and is only shown - nothing waits.  The
//  request is queued either way, so boxes reach QML in the order they were asked, and never from inside a
//  frame being rendered.
int SumiCanvas::askMessageBox(int type, const QString& title, const QString& message, const QStringList& buttons)
{
  if(buttons.size() <= 1) {
    const QStringList shown = buttons.isEmpty() ? QStringList{tr("OK")} : buttons;
    QMetaObject::invokeMethod(this, [this, type, title, message, shown](){
      emit messageBoxRequested(0, type, title, message, shown);
    }, Qt::QueuedConnection);
    return 0;
  }
  // a frame is being drawn (the core starts inside the first one), the window is gone, or a box already
  //  waits (nothing should be able to reach the core then): the core shows a notice instead
  if(m_rendering || m_messageBoxLoop || m_filePickerLoop || !m_window || !m_window->isVisible())
    return SumiHost::MESSAGE_NOT_SHOWN;
  QEventLoop loop;
  const int id = ++m_messageBoxSerial;
  m_messageBoxLoop = &loop;
  m_messageBoxId = id;
  m_messageBoxAnswer = SumiHost::MESSAGE_DISMISSED;
  QMetaObject::invokeMethod(this, [this, id, type, title, message, buttons](){
    emit messageBoxRequested(id, type, title, message, buttons);
  }, Qt::QueuedConnection);
  // quitting the app ends every event loop, this one too: then it counts as dismissed
  loop.exec();
  m_messageBoxLoop = nullptr;
  m_messageBoxId = 0;
  return m_messageBoxAnswer;
}

void SumiCanvas::answerMessageBox(int id, int buttonIndex)
{
  if(!m_messageBoxLoop || id != m_messageBoxId)
    return;  // a box that only informed, or one whose wait already ended
  m_messageBoxAnswer = buttonIndex >= 0 ? buttonIndex : int(SumiHost::MESSAGE_DISMISSED);
  m_messageBoxLoop->exit();
}

// FileDialog filters for the core's extension list: one for all of them and "All files" to open; to save, one
//  per extension in the core's order (the first is the format a name without an extension gets)
static QStringList fileFilters(bool save, const QString& exts)
{
  const QStringList extensions = exts.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  auto label = [](const QStringList& group) {
    QStringList globs;
    for(const QString& ext : group)
      globs.append(QStringLiteral("*.") + ext);
    const QString first = group.value(0);
    const QString kind = first == QLatin1String("svgz") || first == QLatin1String("svg") || first.startsWith(QLatin1String("htm"))
        ? SumiCanvas::tr("Sumi documents") : first == QLatin1String("pdf") ? SumiCanvas::tr("PDF files")
        : first == QLatin1String("noteful") ? SumiCanvas::tr("Noteful notebooks")
        : first == QLatin1String("png") && group.size() == 1 ? SumiCanvas::tr("PNG images")
        : first == QLatin1String("jpg") || first == QLatin1String("png") ? SumiCanvas::tr("Images")
        : first.toUpper();
    return kind + QStringLiteral(" (") + globs.join(QLatin1Char(' ')) + QLatin1Char(')');
  };
  QStringList filters;
  if(extensions.isEmpty())
    return {SumiCanvas::tr("All files (*)")};
  if(save) {
    for(const QString& ext : extensions)
      filters.append(label({ext}));
  }
  else
    filters = {label(extensions), SumiCanvas::tr("All files (*)")};
  return filters;
}

int SumiCanvas::filePickerHandler(void* context, bool save, const char* title, const char* suggestedName,
    const char* exts, char* pathOut, int maxLen)
{
  QString path;
  const int answer = static_cast<SumiCanvas*>(context)->askFilePath(save, QString::fromUtf8(title),
      QString::fromUtf8(suggestedName), QString::fromUtf8(exts), &path);
  const QByteArray utf8 = path.toUtf8();
  if(answer == SumiHost::FILE_PICKED && (utf8.isEmpty() || utf8.size() >= maxLen))
    return SumiHost::FILE_CANCELLED;
  if(answer == SumiHost::FILE_PICKED)
    memcpy(pathOut, utf8.constData(), utf8.size() + 1);
  return answer;
}

// The core's FilePicker is synchronous on desktop (Save As needs the path before it goes on), so a picker
//  waits in a nested event loop exactly as a message box does (askMessageBox): coreAvailable() is false
//  meanwhile, and a picker asked inside a frame or while another dialog waits is not shown (the core falls
//  back to a notice).  The dialog is QML's FileDialog (FilePicker.qml), the platform's or portal's dialog
//  where Qt has one.
int SumiCanvas::askFilePath(bool save, const QString& title, const QString& suggestedName, const QString& exts,
    QString* path)
{
  if(m_rendering || m_messageBoxLoop || m_filePickerLoop || !m_window || !m_window->isVisible())
    return SumiHost::FILE_NOT_SHOWN;
  QEventLoop loop;
  const int id = ++m_messageBoxSerial;
  m_filePickerLoop = &loop;
  m_filePickerId = id;
  m_filePickerPath.clear();
  const QStringList filters = fileFilters(save, exts);
  const QUrl folderUrl = pickerFolder();
  QMetaObject::invokeMethod(this, [this, id, save, title, suggestedName, filters, folderUrl](){
    emit filePickerRequested(id, save, title, suggestedName, filters, folderUrl);
  }, Qt::QueuedConnection);
  loop.exec();
  m_filePickerLoop = nullptr;
  m_filePickerId = 0;
  *path = m_filePickerPath;
  return path->isEmpty() ? SumiHost::FILE_CANCELLED : SumiHost::FILE_PICKED;
}

void SumiCanvas::progressHandler(void* context, const char* title, const char* message)
{
  static_cast<SumiCanvas*>(context)->reportProgress(title, message);
}

// The core's ProgressBox (PDF and Noteful import), which runs the whole import inside one core call on this
//  thread - as the ugui box did, which drew the window itself between pages.  Here the box is
//  ProgressDialog.qml, and a frame is let through when it opens and then at most every 100 ms: events are
//  processed with user input held back (it is delivered once the import returns, as SDL queued it), and
//  coreAvailable() is false while the box is up, so the pump timer, commands and input stay out of the core.
//  Only rendering reaches it, as during a message box.  Each such update waits for the frame to be swapped,
//  since the window's update request is itself an event that may not be pending yet.  title NULL: done.
void SumiCanvas::reportProgress(const char* title, const char* message)
{
  if(!title) {
    if(m_progressShown) {
      m_progressShown = false;
      emit progressChanged();
      requestFrame();
    }
    return;
  }
  if(!m_window || !m_window->isVisible())
    return;  // a conversion from the command line, or the window is going away: no box
  const bool opening = !m_progressShown;
  m_progressShown = true;
  m_progressTitle = QString::fromUtf8(title);
  m_progressMessage = QString::fromUtf8(message);
  emit progressChanged();
  // pages of a small PDF go by faster than they could be drawn; and no event loop runs inside a frame
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if(m_rendering || m_messageBoxLoop || m_filePickerLoop || m_pageNumberLoop
      || (!opening && now - m_progressFrameTime < 100))
    return;
  bool swapped = false;
  const QMetaObject::Connection connection = connect(m_window, &QQuickWindow::frameSwapped, this,
      [&swapped](){ swapped = true; }, Qt::DirectConnection);
  m_window->update();
  QElapsedTimer waited;
  waited.start();
  // the pump timer (8 ms) keeps the wait from blocking for good; it does nothing while the box is up
  while(!swapped && waited.elapsed() < 250)
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents | QEventLoop::WaitForMoreEvents);
  disconnect(connection);
  m_progressFrameTime = QDateTime::currentMSecsSinceEpoch();
}

int SumiCanvas::pageNumberHandler(void* context, const char* title, const char* prompt, int pageCount)
{
  return static_cast<SumiCanvas*>(context)->askPageNumber(QString::fromUtf8(title), QString::fromUtf8(prompt),
      pageCount);
}

// The ugui TagNameDialog "Insert page (1-N)" as PageNumberDialog.qml, waited for in a nested loop with the
//  rules of askMessageBox.
int SumiCanvas::askPageNumber(const QString& title, const QString& prompt, int pageCount)
{
  if(m_rendering || m_messageBoxLoop || m_filePickerLoop || m_pageNumberLoop || !m_window || !m_window->isVisible())
    return SumiHost::PAGE_NOT_SHOWN;
  QEventLoop loop;
  const int id = ++m_messageBoxSerial;
  m_pageNumberLoop = &loop;
  m_pageNumberId = id;
  m_pageNumberAnswer = 0;
  QMetaObject::invokeMethod(this, [this, id, title, prompt, pageCount](){
    emit pageNumberRequested(id, title, prompt, pageCount);
  }, Qt::QueuedConnection);
  loop.exec();
  m_pageNumberLoop = nullptr;
  m_pageNumberId = 0;
  return m_pageNumberAnswer;
}

void SumiCanvas::answerPageNumber(int id, int pageNum)
{
  if(!m_pageNumberLoop || id != m_pageNumberId)
    return;
  m_pageNumberAnswer = std::max(0, pageNum);
  m_pageNumberLoop->exit();
}

QUrl SumiCanvas::pickerFolder() const
{
  QString folder = m_filePickerFolder;
  if(folder.isEmpty() || !QDir(folder).exists())
    folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  if(folder.isEmpty() || !QDir(folder).exists())
    folder = QDir::homePath();
  return QUrl::fromLocalFile(folder);
}

void SumiCanvas::answerFilePicker(int id, const QUrl& file)
{
  if(!m_filePickerLoop || id != m_filePickerId)
    return;
  m_filePickerPath = file.isEmpty() ? QString() : file.isLocalFile() ? file.toLocalFile() : file.toString();
  if(!m_filePickerPath.isEmpty())
    m_filePickerFolder = QFileInfo(m_filePickerPath).absolutePath();
  m_filePickerLoop->exit();
}

void SumiCanvas::dropFile(const QUrl& file, qreal x, qreal y)
{
  if(!coreAvailable() || !file.isLocalFile())
    return;
  SumiHost::dropFile(file.toLocalFile().toUtf8().constData(), float(x), float(y));
  syncFromCore();
  requestFrame();
}

void SumiCanvas::runStartup()
{
  if(!coreAvailable())
    return;
  SumiHost::runStartupPrompts();
  onActiveChanged();
  syncFromCore();
  requestFrame();
#ifdef Q_OS_IOS
  // from now on every other scene shows a document window (restored ones included)
  IosSceneHandlers handlers;
  handlers.context = this;
  handlers.connected = [](void* context, const char* sceneId, const char* documentPath) {
    SumiCanvas* canvas = static_cast<SumiCanvas*>(context);
    const QString scene = QString::fromUtf8(sceneId), path = QString::fromUtf8(documentPath);
    QMetaObject::invokeMethod(canvas, [canvas, scene, path](){ canvas->openSceneWindow(scene, path); },
        Qt::QueuedConnection);
  };
  handlers.disconnected = [](void* context, const char* sceneId) {
    SumiCanvas* canvas = static_cast<SumiCanvas*>(context);
    const QString scene = QString::fromUtf8(sceneId);
    QMetaObject::invokeMethod(canvas, [canvas, scene](){
      // the scene is gone already: closing the window must not ask the system to dismiss it
      QPointer<QQuickWindow> window = canvas->m_sceneWindows.take(scene);
      if(window)
        window->close();
    }, Qt::QueuedConnection);
  };
  iosWatchScenes(m_window, handlers);
#endif
}

#ifdef Q_OS_IOS
// a scene with no window of ours: a document window for `path` (what Open in New Window asked for, or what the
//  scene showed before), else the active tab; with no tab at all the scene is closed again
void SumiCanvas::openSceneWindow(const QString& scene, const QString& path)
{
  if(!m_ready)
    return;
  if(!coreAvailable()) {
    QTimer::singleShot(100, this, [this, scene, path](){ openSceneWindow(scene, path); });
    return;
  }
  int tab = -1;
  char tabPath[4096];
  for(int i = 0; i < m_tabs.size() && tab < 0 && !path.isEmpty(); ++i) {
    if(SumiHost::tabPath(i, tabPath, sizeof(tabPath)) > 0 && QString::fromUtf8(tabPath) == path)
      tab = i;
  }
  if(tab < 0)
    tab = SumiHost::activeTab();
  const int slot = tab >= 0 ? SumiHost::openWindow(tab) : -1;
  syncFromCore();
  requestFrame();
  if(slot < 0) {
    iosDismissScene(scene.toUtf8().constData());
    return;
  }
  if(SumiHost::tabPath(tab, tabPath, sizeof(tabPath)) > 0)
    iosSetSceneDocument(scene.toUtf8().constData(), tabPath);
  emit documentWindowRequested(slot, scene);
}
#endif

void SumiCanvas::onActiveChanged()
{
  // inside a waiting box the check would be a second core call; the 5 s timer catches up afterwards
  if(!coreAvailable() || !m_window)
    return;
  // the main window has the keyboard again (or the iPad made its scene key): its pane is the active one
  if(m_window->isActive())
    activateWindowPane(m_window);
  SumiHost::windowActivated(m_window->isActive());
  syncFromCore();
  requestFrame();
}

int SumiCanvas::penWidthCount() const { return m_ready ? SumiHost::penWidthCount() : 0; }
int SumiCanvas::penWidthSelected() const { return m_ready ? SumiHost::penWidthSelected() : -1; }
// Per document, by the document's path.  The entries are the QML sidebar's keys (title + ordinal among equal
//  titles), never a page number or row index, so a reorder between runs does not fold the wrong entry.
QString SumiCanvas::activeDocumentPath() const
{
  if(!m_ready)
    return QString();
  char path[2048];
  return SumiHost::tabPath(SumiHost::activeTab(), path, sizeof(path)) > 0 ? QString::fromUtf8(path) : QString();
}

static QJsonArray readFoldStore()
{
  static char text[65536];
  SumiHost::configString("sidebarFolds", text, sizeof(text));
  return QJsonDocument::fromJson(QByteArray(text)).array();
}

QStringList SumiCanvas::outlineFolds() const
{
  const QString path = activeDocumentPath();
  QStringList keys;
  if(path.isEmpty())
    return keys;
  for(const QJsonValue& document : readFoldStore()) {
    if(document.toObject().value("p").toString() != path)
      continue;
    for(const QJsonValue& key : document.toObject().value("k").toArray())
      keys.append(key.toString());
  }
  return keys;
}

void SumiCanvas::setOutlineFolds(const QStringList& keys)
{
  const QString path = activeDocumentPath();
  if(path.isEmpty())
    return;
  QJsonArray kept;
  for(const QJsonValue& document : readFoldStore())
    if(document.toObject().value("p").toString() != path)
      kept.append(document);
  if(!keys.isEmpty())
    kept.append(QJsonObject{{"p", path}, {"k", QJsonArray::fromStringList(keys)}});
  while(kept.size() > 200)   // the documents not touched for longest go first
    kept.removeFirst();
  SumiHost::setConfigValue("sidebarFolds", QJsonDocument(kept).toJson(QJsonDocument::Compact).constData());
}

int SumiCanvas::activeTab() const { return m_ready ? SumiHost::activeTab() : -1; }
int SumiCanvas::currentPage() const { return m_ready ? SumiHost::currentPage() : 0; }
int SumiCanvas::pageCount() const { return m_ready ? SumiHost::pageCount() : 0; }
qreal SumiCanvas::zoom() const { return m_ready ? SumiHost::zoomLevel() : 1; }
bool SumiCanvas::fitHint() const { return m_ready && m_fitHint; }
qreal SumiCanvas::minZoom() const { return m_ready ? SumiHost::minZoom() : 0.1; }
qreal SumiCanvas::maxZoom() const { return m_ready ? SumiHost::maxZoom() : 10; }
QString SumiCanvas::timeRange() const
{
  if(!m_ready)
    return QString();
  char text[256];
  return SumiHost::timeRangeText(text, sizeof(text)) > 0 ? QString::fromUtf8(text) : QString();
}
int SumiCanvas::timeRangeMode() const { return m_ready ? SumiHost::configInt("displayTimeRange", 0) : 0; }
bool SumiCanvas::lightTheme() const { return m_ready && SumiHost::lightTheme(); }
// on by default (topTabBar 2); before the core is up the bar keeps its default rather than flickering
bool SumiCanvas::editorTabBar() const { return !m_ready || SumiHost::editorTabBar(); }

void SumiCanvas::selectPenWidth(int idx)
{
  if(!coreAvailable())
    return;
  SumiHost::selectPenWidth(idx);
  syncFromCore();
}

bool SumiCanvas::trigger(const QString& name)
{
  if(!coreAvailable())
    return false;
  // "Page Setup..." names the dialog it opens: without the dots
  m_lastCommandTitle = title(name);
  while(m_lastCommandTitle.endsWith('.') || m_lastCommandTitle.endsWith(QChar(0x2026)))
    m_lastCommandTitle.chop(1);
  const bool ran = SumiHost::triggerAction(name.toUtf8().constData());
  syncFromCore();
  requestFrame();
  return ran;
}

bool SumiCanvas::exists(const QString& name) const
{
  return m_ready && (SumiHost::actionState(name.toUtf8().constData()) & SumiHost::ACTION_EXISTS);
}

bool SumiCanvas::isEnabled(const QString& name) const
{
  return m_ready && (SumiHost::actionState(name.toUtf8().constData()) & SumiHost::ACTION_ENABLED);
}

bool SumiCanvas::isChecked(const QString& name) const
{
  return m_ready && (SumiHost::actionState(name.toUtf8().constData()) & SumiHost::ACTION_CHECKED);
}

bool SumiCanvas::isOnce(const QString& name) const
{
  return m_ready && (SumiHost::actionState(name.toUtf8().constData()) & SumiHost::ACTION_ONCE);
}

QString SumiCanvas::title(const QString& name) const
{
  if(!m_ready)
    return QString();
  char text[256];
  return SumiHost::actionTitle(name.toUtf8().constData(), text, sizeof(text)) > 0 ? QString::fromUtf8(text) : QString();
}

QString SumiCanvas::shortcut(const QString& name) const
{
  if(!m_ready)
    return QString();
  char text[128];
  return SumiHost::actionShortcut(name.toUtf8().constData(), text, sizeof(text)) > 0 ? QString::fromUtf8(text) : QString();
}

QString SumiCanvas::tooltip(const QString& name) const
{
  if(!m_ready)
    return QString();
  char text[512];
  return SumiHost::actionTooltip(name.toUtf8().constData(), text, sizeof(text)) > 0 ? QString::fromUtf8(text) : QString();
}

QString SumiCanvas::translate(const QString& text) const
{
  if(text.isEmpty())
    return text;
  char out[2048];
  return SumiHost::translate(text.toUtf8().constData(), out, sizeof(out)) > 0 ? QString::fromUtf8(out) : text;
}

QVariantList SumiCanvas::shortcuts() const
{
  QVariantList result;
  if(!m_ready)
    return result;
  char key[128], action[128];
  for(int i = 0; i < SumiHost::shortcutCount(); ++i) {
    if(SumiHost::shortcutAt(i, key, sizeof(key), action, sizeof(action)))
      result.append(QVariantMap{{"key", QString::fromUtf8(key)}, {"action", QString::fromUtf8(action)}});
  }
  return result;
}

void SumiCanvas::switchToTab(int idx)
{
  if(!coreAvailable())
    return;
  SumiHost::switchToTab(idx);
  syncFromCore();
  requestFrame();
}

void SumiCanvas::closeTab(int idx)
{
  if(!coreAvailable())
    return;
  SumiHost::closeTab(idx);
  syncFromCore();
  requestFrame();
}

void SumiCanvas::saveShownDocuments()
{
  if(!coreAvailable())
    return;
  SumiHost::saveShownDocuments();
  syncFromCore();
  requestFrame();
}

bool SumiCanvas::moveTab(int from, int to)
{
  if(!coreAvailable())
    return false;
  const bool moved = SumiHost::moveTab(from, to);
  syncFromCore();
  requestFrame();
  return moved;
}

bool SumiCanvas::renameTab(int idx, const QString& name)
{
  if(!coreAvailable())
    return false;
  const bool renamed = afterCore(SumiHost::renameTab(idx, name.toUtf8().constData()));
  emit libraryChanged();
  return renamed;
}

void SumiCanvas::refreshSelection()
{
  SumiHost::SelectionState state = {};
  if(!SumiHost::selectionState(&state))
    return;
  const QVariantMap selection{
    {"hasInk", state.hasInk}, {"pasteIntoArea", state.pasteIntoArea}, {"inkStyle", state.inkStyle}, {"image", state.image},
    {"smartScaleOn", state.smartScaleOn}, {"layerId", state.layerId}, {"layerCount", state.layerCount},
    {"color", colorFromArgb(state.color)}, {"dashStyle", state.dashStyle}};
  if(selection != m_selection) {
    m_selection = selection;
    emit selectionChanged();
  }
}

void SumiCanvas::setSelectionColor(const QColor& color)
{
  if(!coreAvailable())
    return;
  SumiHost::setSelectionColor(color.rgba());
  refreshSelection();
  update();
}

void SumiCanvas::setSelectionDashStyle(int style)
{
  if(!coreAvailable())
    return;
  SumiHost::setSelectionDashStyle(style);
  refreshSelection();
  update();
}

void SumiCanvas::setSelectionWidthText(const QString& text)
{
  if(!coreAvailable())
    return;
  SumiHost::setSelectionWidthText(text.toUtf8().constData());
  refreshSelection();
  afterPenEdit();  // the menu's width field shows the pen state, which is the selection's in this mode
}

void SumiCanvas::stepSelectionWidth(int steps)
{
  if(!coreAvailable())
    return;
  SumiHost::stepSelectionWidth(steps);
  refreshSelection();
  afterPenEdit();
}

bool SumiCanvas::moveSelectionToLayer(int layerId)
{
  if(!coreAvailable())
    return false;
  const bool moved = SumiHost::moveSelectionToLayer(layerId);
  refreshSelection();
  update();
  return moved;
}

QVariantList SumiCanvas::layerList() const
{
  QVariantList layers;
  if(!m_ready)
    return layers;
  char name[512];
  for(int i = SumiHost::layerCount() - 1; i >= 0; --i) {
    SumiHost::layerName(i, name, sizeof(name));
    layers.append(QVariantMap{
      {"id", SumiHost::layerId(i)},
      {"name", QString::fromUtf8(name)},
      {"locked", SumiHost::layerLocked(i)},
      {"hidden", SumiHost::layerHidden(i)},
      {"zIndex", i}});
  }
  return layers;
}

void SumiCanvas::closeSelectionPopup()
{
  if(!coreAvailable())
    return;
  SumiHost::closeSelectionPopup();
  syncFromCore();
}

QString SumiCanvas::regionKindTitle(int kind) const
{
  if(!m_ready)
    return QString();
  char title[256];
  return SumiHost::regionKindTitle(kind, title, sizeof(title)) > 0 ? QString::fromUtf8(title) : QString();
}

// each edits the document: the canvas redraws, and syncFromCore reads the new params back
void SumiCanvas::setRegionKind(int kind)
{
  if(!coreAvailable())
    return;
  SumiHost::setRegionKind(kind);
  syncFromCore();
  requestFrame();
}

qreal SumiCanvas::slideRegionSpacing(qreal sliderPos)
{
  return m_ready ? afterCore(qreal(SumiHost::slideRegionSpacing(float(sliderPos)))) : 0;
}

void SumiCanvas::endRegionSlide()
{
  if(!coreAvailable())
    return;
  SumiHost::endRegionSlide();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::toggleRegionOpaque()
{
  if(!coreAvailable())
    return;
  SumiHost::toggleRegionOpaque();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::toggleRegionOutline()
{
  if(!coreAvailable())
    return;
  SumiHost::toggleRegionOutline();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::levelRegion()
{
  if(!coreAvailable())
    return;
  SumiHost::levelRegion();
  syncFromCore();
  requestFrame();
}

static std::vector<float> toFractions(const QVariantList& list)
{
  std::vector<float> fractions;
  for(const QVariant& value : list)
    fractions.push_back(value.toFloat());
  return fractions;
}

void SumiCanvas::previewRegionMarks(const QVariantList& fractions)
{
  if(!coreAvailable())
    return;
  std::vector<float> values = toFractions(fractions);
  SumiHost::previewRegionLineMarks(values.data(), int(values.size()));
  syncFromCore();
  requestFrame();
}

void SumiCanvas::endRegionMarks()
{
  if(!coreAvailable())
    return;
  SumiHost::endRegionLineMarks();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::setRegionMarks(const QVariantList& fractions)
{
  if(!coreAvailable())
    return;
  std::vector<float> values = toFractions(fractions);
  SumiHost::setRegionLineMarks(values.data(), int(values.size()));
  syncFromCore();
  requestFrame();
}

void SumiCanvas::setRegionUneven(bool on)
{
  if(!coreAvailable())
    return;
  SumiHost::setRegionUneven(on);
  syncFromCore();
  requestFrame();
}

int SumiCanvas::detectRegionLines()
{
  if(!coreAvailable())
    return 0;
  return afterCore(SumiHost::detectRegionLines());
}

void SumiCanvas::deleteRegion()
{
  if(!coreAvailable())
    return;
  SumiHost::deleteRegion();
  syncFromCore();
  requestFrame();
}

int SumiCanvas::historyStepsBack() const
{
  int stepsBack = 0, stepsForward = 0;
  if(m_ready)
    SumiHost::historyRange(&stepsBack, &stepsForward);
  return stepsBack;
}

int SumiCanvas::historyStepsForward() const
{
  int stepsBack = 0, stepsForward = 0;
  if(m_ready)
    SumiHost::historyRange(&stepsBack, &stepsForward);
  return stepsForward;
}

int SumiCanvas::historyStep(int delta)
{
  return coreAvailable() ? afterCore(SumiHost::historyStep(delta)) : delta;
}

int SumiCanvas::recentSelectStep(int delta)
{
  return coreAvailable() ? afterCore(SumiHost::recentSelectStep(delta)) : delta;
}

void SumiCanvas::setTool(int tool)
{
  if(!coreAvailable())
    return;
  SumiHost::setTool(tool);
  syncFromCore();
  requestFrame();
}

void SumiCanvas::setPenColor(const QColor& color)
{
  if(!coreAvailable())
    return;
  SumiHost::setPenColor(color.rgba());
  syncFromCore();
}

void SumiCanvas::undo()
{
  if(!coreAvailable())
    return;
  SumiHost::undo();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::redo()
{
  if(!coreAvailable())
    return;
  SumiHost::redo();
  syncFromCore();
  requestFrame();
}

bool SumiCanvas::openDocument(const QString& path)
{
  if(!coreAvailable())
    return false;
  bool opened = SumiHost::openDocument(path.toUtf8().constData());
  syncFromCore();
  requestFrame();
  return opened;
}

// Qt Quick Controls' overlay has an open popup: a visible QQuickPopupItem child
static bool overlayHasOpenPopup(const QQuickItem* overlay)
{
  const QList<QQuickItem*> children = overlay->childItems();
  return std::any_of(children.cbegin(), children.cend(),
      [](QQuickItem* child) { return child->isVisible() && child->inherits("QQuickPopupItem"); });
}

// Topmost item under the point, Qt Quick's way: children above their parent, later and higher z above
//  earlier.  Only items that take pointer input count - a toolbar's plain Rectangle does not, so the
//  toolbar puts a MouseArea under its buttons to keep the pen off the canvas there.
static QQuickItem* topmostInputItem(QQuickItem* item, const QPointF& scenePos)
{
  if(!item->isVisible() || !item->isEnabled())
    return nullptr;
  QList<QQuickItem*> children = item->childItems();
  std::stable_sort(children.begin(), children.end(),
      [](QQuickItem* first, QQuickItem* second){ return first->z() < second->z(); });
  for(auto it = children.rbegin(); it != children.rend(); ++it) {
    if(QQuickItem* hit = topmostInputItem(*it, scenePos))
      return hit;
  }
  // Qt Quick Controls' overlay is visible, full window and takes every button whenever it has any child item
  //  (qquickoverlay.cpp, itemChange / constructor) - always here, the tooltip (PlainTooltip.qml) living in it.
  //  It stands for the open popups only: with none open, a press goes through it to the items below (Qt
  //  delivers it on), so it is not counted; with one open it is, and the press is Qt's (a non-modal popup
  //  closes on it, a modal one keeps the canvas from drawing).  Counted always, it hid every pane: the pen and
  //  fingers went to Qt, the Pencil reaching the canvas as Qt's mouse with no pressure.
  if(item->inherits("QQuickOverlay") && !overlayHasOpenPopup(item))
    return nullptr;
  // a MouseArea's `enabled` is its own property, not the item's: a disabled one is still an enabled item,
  //  so the full-canvas pass-through areas (NavigationBar's, the floating sidebar's) hid the canvas from the
  //  pen and every finger.  property("enabled") reads the MouseArea's for it and isEnabled() for any other item.
  //  Enabled, such an area (`pressThrough: true`) still does not count: it only watches presses and lets them
  //  go on, so the pen and fingers go to the pane under it and SumiCanvas::canvasPressed tells it instead -
  //  counted, it took the press for Qt and the stroke never reached the canvas
  if(item->acceptedMouseButtons() != Qt::NoButton && item->property("enabled").toBool()
      && !item->property("pressThrough").toBool() && item->contains(item->mapFromScene(scenePos)))
    return item;
  return nullptr;
}

SumiPane* SumiCanvas::paneAt(const QPointF& scenePos) const
{
  QQuickWindow* window = inputWindow();
  if(!window)
    return nullptr;
  SumiPane* pane = qobject_cast<SumiPane*>(topmostInputItem(window->contentItem(), scenePos));
  return pane && pane->canvas() == this ? pane : nullptr;
}

// The overlay is a child of the window's content item (QQuickOverlay::overlay creates it there)
bool SumiCanvas::popupOpen() const
{
  QQuickWindow* window = inputWindow();
  if(!window)
    return false;
  const QList<QQuickItem*> children = window->contentItem()->childItems();
  return std::any_of(children.cbegin(), children.cend(), [](QQuickItem* child) {
    return child->inherits("QQuickOverlay") && child->isVisible() && overlayHasOpenPopup(child);
  });
}

SumiPane* SumiCanvas::paneItem(int pane) const
{
  for(const QPointer<SumiPane>& item : m_panes) {
    if(item && item->pane() == pane)
      return item;
  }
  return nullptr;
}

void SumiCanvas::setSelectionPopupPos(QPointF pos)
{
  if(pos == m_selectionPopupPos)
    return;
  m_selectionPopupPos = pos;
  emit selectionPopupPosChanged();
}

QPointF SumiCanvas::activePaneOffset() const
{
  SumiPane* pane = paneItem(activePane());
  if(!pane)
    return QPointF(0, 0);
  // a document window's pane: in its own window's coordinates (DocumentWindow.qml lays the popups out there)
  if(pane->window() != m_window)
    return pane->mapToScene(QPointF(0, 0));
  return pane->mapToItem(this, QPointF(0, 0));
}

void SumiCanvas::registerPane(SumiPane* pane)
{
  if(!m_panes.contains(pane))
    m_panes.append(pane);
  paneGeometryChanged();
}

void SumiCanvas::unregisterPane(SumiPane* pane)
{
  m_panes.removeAll(pane);
  if(m_penPane == pane)
    m_penPane = nullptr;
}

void SumiCanvas::paneGeometryChanged()
{
  m_panesMoved = true;
  requestFrame();
}

bool SumiCanvas::eventFilter(QObject* watched, QEvent* event)
{
  const QEvent::Type type = event->type();
  QQuickWindow* window = qobject_cast<QQuickWindow*>(watched);
  if(!window || (window != m_window && !m_documentWindows.contains(window)))
    return QQuickItem::eventFilter(watched, event);
  // a press in a window makes its pane the active one first (as a press in the other half of a split does),
  //  so the toolbar, the shortcuts and the stroke itself all go to the document under the pointer
  if(type == QEvent::MouseButtonPress || type == QEvent::TabletPress || type == QEvent::TouchBegin)
    activateWindowPane(window);
  // the input functions below look panes and popups up in this window
  QQuickWindow* previousEventWindow = m_eventWindow;
  m_eventWindow = window;
  const bool taken = filterWindowEvent(event);
  m_eventWindow = previousEventWindow;
  return taken || QQuickItem::eventFilter(watched, event);
}

bool SumiCanvas::filterWindowEvent(QEvent* event)
{
  const QEvent::Type type = event->type();
  const bool tablet = type == QEvent::TabletPress || type == QEvent::TabletMove || type == QEvent::TabletRelease;
  const bool touch = type == QEvent::TouchBegin || type == QEvent::TouchUpdate || type == QEvent::TouchEnd
      || type == QEvent::TouchCancel;
  if(tablet) {
    const QTabletEvent* tabletEvent = static_cast<QTabletEvent*>(event);
    m_lastTabletPressure = float(tabletEvent->pressure());
    m_lastTabletTilt = QPointF(tabletEvent->xTilt(), tabletEvent->yTilt());
  }
  if(coreAvailable() && tablet) {
    QElapsedTimer inputTimer;
    if(qtFrameStats.active())
      inputTimer.start();
    const bool taken = tabletInput(static_cast<QTabletEvent*>(event));
    if(qtFrameStats.active())
      qtFrameStats.input(inputTimer.nsecsElapsed()/1e6);
    if(m_inputDiagnostics)
      logPointerEvent(event, m_tabletAsMouse ? QStringLiteral("Qt mouse (popup open)")
          : taken ? QStringLiteral("pen") : QStringLiteral("Qt (not over a pane)"));
    return taken;
  }
  if(coreAvailable() && touch) {
    QElapsedTimer inputTimer;
    if(qtFrameStats.active())
      inputTimer.start();
    const bool taken = touchInput(static_cast<QTouchEvent*>(event));
    if(qtFrameStats.active())
      qtFrameStats.input(inputTimer.nsecsElapsed()/1e6);
    if(m_inputDiagnostics)
      logPointerEvent(event, m_touchPath);
    return taken;
  }
  // the rest goes on to Qt Quick: a mouse event's pane logs what it did with it (SumiPane)
  if(m_inputDiagnostics && (tablet || touch || type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease
      || type == QEvent::MouseMove))
    logPointerEvent(event, coreAvailable() ? QStringLiteral("Qt") : QStringLiteral("Qt (core busy)"));
  return false;
}

// Qt's tablet pressure as the core wants it.  On iOS Qt gives the Pencil's force over its maximum (quiview.mm,
//  pressureForTouch: force / maximumPossibleForce, which is 4.17 for an Apple Pencil); the ugui app gives
//  force / 2 (ioshelper.m, sendTouchEvent) and StrokeBuilder clamps that to 1 - so the same hand draws the
//  same widths in both.  Elsewhere unchanged.
static float tabletPressure(qreal qtPressure)
{
#ifdef Q_OS_IOS
  static constexpr float applePencilMaxForce = 4.1666665f;
  return std::min(1.0f, float(qtPressure) * applePencilMaxForce / 2);
#else
  return float(qtPressure);
#endif
}

bool SumiCanvas::tabletInput(QTabletEvent* tablet)
{
  const QEvent::Type type = tablet->type();
  const int pointerEvent = type == QEvent::TabletPress ? SumiHost::POINTER_PRESS
      : type == QEvent::TabletRelease ? SumiHost::POINTER_RELEASE : SumiHost::POINTER_MOVE;
  const bool eraser = tablet->pointerType() == QPointingDevice::PointerType::Eraser;
  const bool barrel = tablet->buttons() & (Qt::RightButton | Qt::MiddleButton);
  const bool hovering = type == QEvent::TabletMove && tablet->buttons() == Qt::NoButton;
  m_tabletAsMouse = false;
  if(type == QEvent::TabletPress)
    m_penToQtMouse = false;
  else if(m_penToQtMouse) {
    if(type == QEvent::TabletRelease)
      m_penToQtMouse = false;
    return tabletToQtMouse(tablet);
  }
  // the tilt as Qt gives it: xcb/Wayland/Windows from the tablet's own, iOS from the Pencil's azimuth and
  //  altitude; a device without tilt sends 0, 0 (a tilted chisel then keeps the fixed nib)
  if(!penInput(pointerEvent, tablet->position(), tabletPressure(tablet->pressure()), eraser, barrel, hovering,
      nullptr, QPointF(tablet->xTilt(), tablet->yTilt()))) {
    // A pen press off every pane while a popup is open (the overlay is then the topmost input item) goes to the
    //  popup as the mouse.  Delivered as a tablet event, the overlay's window filter accepts it for a modal popup
    //  (every menu here) without closing it (QQuickOverlayPrivate::eatEventIfBlockedByModal ->
    //  QQuickPopup::overlayEvent: TabletPress is accepted when modal), so Qt made no mouse press and
    //  CloseOnPressOutside never saw one: a Pencil tap outside a menu did nothing.  Only on a press that missed
    //  the panes - a stroke on the canvas never gets here.
    if(type == QEvent::TabletPress && popupOpen()) {
      m_penToQtMouse = true;
      return tabletToQtMouse(tablet);
    }
    return false;
  }
  tablet->accept();
  return true;
}

// Keeps a tablet event from Qt Quick (true: the event filter stops it) but leaves it unaccepted, so QGuiApplication
//  makes the mouse event from it that it makes for any unhandled tablet event (processTabletEvent,
//  AA_SynthesizeMouseForUnhandledTabletEvents; source MouseEventSynthesizedByQt, the pen's device) - the press
//  then reaches the overlay exactly as a mouse press does: it closes the popup per its closePolicy and goes no
//  further (a modal popup's overlay takes it), so the canvas does not draw.  iOS, xcb and Wayland all turn the
//  platform's own synthesis off (platformSynthesizesMouse false); where a platform keeps it, its mouse events
//  arrive anyway.
bool SumiCanvas::tabletToQtMouse(QTabletEvent* tablet)
{
  m_tabletAsMouse = true;
  tablet->ignore();
  return true;
}

// A pen, from a QTabletEvent or from a touch screen that reports its stylus as a touch point (touchInput).
//  True if the canvas took it; false leaves it to Qt (a pen on a QML control gets the mouse press Qt
//  synthesizes).  scenePos is in window coordinates.
bool SumiCanvas::penInput(int pointerEvent, const QPointF& scenePos, float pressure, bool eraser, bool barrel,
    bool hovering, SumiPane* forcedPane, QPointF tilt)
{
  if(pointerEvent == SumiHost::POINTER_PRESS) {
    m_penPane = forcedPane ? forcedPane : paneAt(scenePos);
    if(!m_penPane)
      return false;  // a pen on the toolbar: Qt synthesizes the mouse press the button wants
    emit canvasPressed();
  }
  else if(!m_penPane) {
    // hover, or a stroke that started on a control
    SumiPane* hovered = hovering ? paneAt(scenePos) : nullptr;
    if(!hovered)
      return false;
    // a hovering pen carries tags being placed, as in the ugui app
    if(SumiHost::pendingTagCount() > 0) {
      const QPointF pos = hovered->mapFromScene(scenePos);
      SumiHost::pointer(hovered->pane(), SumiHost::POINTER_MOVE, SumiHost::SOURCE_PEN, float(pos.x()),
          float(pos.y()), 0, 0);
      requestFrame();
    }
    return true;
  }
  SumiPane* pane = m_penPane;
  const QPointF pos = pane->mapFromScene(scenePos);
  // the tip is the left button; a barrel button is read by the core as the pen button
  unsigned int buttons = SumiHost::BUTTON_LEFT;
  if(barrel)
    buttons |= SumiHost::BUTTON_RIGHT;
  SumiHost::pointer(pane->pane(), pointerEvent, eraser ? SumiHost::SOURCE_ERASER : SumiHost::SOURCE_PEN,
      float(pos.x()), float(pos.y()), pressure, buttons, float(tilt.x()), float(tilt.y()));
  if(pointerEvent == SumiHost::POINTER_RELEASE || pointerEvent == SumiHost::POINTER_CANCEL)
    m_penPane = nullptr;
  syncFromCore();
  requestFrame();
  return true;
}

// Touch screens (docs/agent/qt-spike.md "Touch").  Taken from the window like the pen rather than as SumiPane
//  touch events: a gesture belongs to the pane its first finger landed on (the pen's, while the pen is down),
//  and every later finger joins it wherever it lands - over the other pane or a toolbar - as SvgGui sends
//  every finger to the canvas once multitouch has begun; Qt Quick would deliver each point to the item under
//  it.  A gesture whose first finger lands on a QML control is Qt's throughout, so the toolbar works by touch.
//  The core does the rest: SumiHost::touch keeps SvgGui's finger set, ScribbleInput decides pan or draw,
//  pinch, the finger taps and palm rejection.
bool SumiCanvas::touchInput(QTouchEvent* touch)
{
  const QPointingDevice* device = touch->pointingDevice();
  // m_touchPath: what the diagnostics log shows for this event - the path, or why the canvas left it to Qt
  m_touchPath = QStringLiteral("Qt (no device)");
  if(!device)
    return false;
  const QPointingDevice::PointerType pointerType = device->pointerType();
  const QInputDevice::DeviceType deviceType = device->type();
  // a stylus that comes as touch points rather than tablet events: by its pointer type, or by its device
  const bool stylus = pointerType == QPointingDevice::PointerType::Pen
      || pointerType == QPointingDevice::PointerType::Eraser || deviceType == QInputDevice::DeviceType::Stylus
      || deviceType == QInputDevice::DeviceType::Airbrush;
  // a touchpad's touches stay Qt's: they arrive as scrolling and the mouse
  if(deviceType != QInputDevice::DeviceType::TouchScreen && !stylus) {
    m_touchPath = QStringLiteral("Qt (not a touch screen)");
    return false;
  }
  const QEvent::Type type = touch->type();
  const bool hasPressure = device->capabilities().testFlag(QInputDevice::Capability::Pressure);
  // Window coordinates are QEventPoint::position() here: at the window's event filter Qt has set
  //  scenePosition() to the *global* position (qguiapplication.cpp, processTouchEvent: "make the *scene*
  //  position the same as the *global* position"); Qt Quick only puts the window's back later
  //  (qquickdeliveryagent.cpp, translateTouchEvent).  The two agree only for a window at the screen's origin -
  //  true in cage, not for an iOS window below the status bar or a desktop window anywhere else.
  if(stylus) {
    m_touchPath = QStringLiteral("pen");
    // a stylus on a touch screen: one point, the pen's - the pen path, whatever the finger setting
    if(type == QEvent::TouchCancel) {
      m_touchPath = QStringLiteral("Qt (stylus cancel, no stroke)");
      if(!m_penPane)
        return false;
      m_touchPath = QStringLiteral("pen");
      SumiHost::pointer(m_penPane->pane(), SumiHost::POINTER_CANCEL, SumiHost::SOURCE_PEN, 0, 0, 0,
          SumiHost::BUTTON_LEFT);
      m_penPane = nullptr;
      syncFromCore();
      requestFrame();
      touch->accept();
      return true;
    }
    if(touch->points().isEmpty()) {
      m_touchPath = QStringLiteral("Qt (stylus, no points)");
      return false;
    }
    const QEventPoint& point = touch->points().constFirst();
    const int pointerEvent = point.state() == QEventPoint::State::Pressed ? SumiHost::POINTER_PRESS
        : point.state() == QEventPoint::State::Released ? SumiHost::POINTER_RELEASE : SumiHost::POINTER_MOVE;
    if(!penInput(pointerEvent, point.position(), hasPressure ? float(point.pressure()) : 1,
        pointerType == QPointingDevice::PointerType::Eraser, false, false)) {
      m_touchPath = QStringLiteral("Qt (stylus not over a pane)");
      return false;
    }
    touch->accept();
    return true;
  }

  if(type == QEvent::TouchBegin) {
    // no finger is down as far as Qt knows: anything the core still holds is from a gesture whose end never
    //  reached it (a message box held the input meanwhile) - cancel that before starting anew
    cancelTouch();
    const QPointF firstPos = touch->points().isEmpty() ? QPointF() : touch->points().constFirst().position();
    m_touchPane = m_penPane ? m_penPane.data() : paneAt(firstPos);
    m_touchToQt = !m_touchPane;
    m_touchPaneIndex = m_touchPane ? m_touchPane->pane() : -1;
    if(m_touchPane && !m_penPane)
      emit canvasPressed();
  }
  if(m_touchToQt || !m_touchPane) {
    m_touchPath = m_touchToQt ? QStringLiteral("Qt (gesture began on a control, not a pane)")
        : QStringLiteral("Qt (gesture's pane went away)");
    if(!m_touchToQt && !m_touchFingers.isEmpty())
      cancelTouch();  // the pane went away mid-gesture
    if(type == QEvent::TouchEnd || type == QEvent::TouchCancel)
      m_touchToQt = false;
    return false;
  }
  m_touchPath = QStringLiteral("touch");
  if(type == QEvent::TouchCancel) {
    cancelTouch();
    syncFromCore();
    requestFrame();
    touch->accept();
    return true;
  }
  const bool hasArea = device->capabilities().testFlag(QInputDevice::Capability::Area);
  for(const QEventPoint& point : touch->points()) {
    int pointerEvent;
    switch(point.state()) {
    case QEventPoint::State::Pressed: pointerEvent = SumiHost::POINTER_PRESS; break;
    case QEventPoint::State::Updated: pointerEvent = SumiHost::POINTER_MOVE; break;
    case QEventPoint::State::Released: pointerEvent = SumiHost::POINTER_RELEASE; break;
    default: continue;  // stationary: the core keeps its last position
    }
    const int fingerId = point.id();
    if(pointerEvent == SumiHost::POINTER_PRESS)
      m_touchFingers.append(fingerId);
    else if(!m_touchFingers.contains(fingerId))
      continue;  // a finger from before a cancel
    else if(pointerEvent == SumiHost::POINTER_RELEASE)
      m_touchFingers.removeAll(fingerId);
    const QPointF pos = m_touchPane->mapFromScene(point.position());
    // many screens report no pressure (Qt then gives 0 or 1): a finger then presses fully, as SvgGui's do
    const float pressure = hasPressure && point.pressure() > 0 ? float(point.pressure()) : 1;
    const QSizeF contact = point.ellipseDiameters();
    const float diameter = hasArea ? float(std::max(contact.width(), contact.height())) : 0;
    SumiHost::touch(m_touchPaneIndex, pointerEvent, fingerId, float(pos.x()), float(pos.y()), pressure, diameter);
  }
  if(type == QEvent::TouchEnd) {
    m_touchFingers.clear();
    m_touchPane = nullptr;
  }
  syncFromCore();
  requestFrame();
  touch->accept();
  return true;
}

// ends the gesture the core holds as a platform cancel does: ScribbleInput reverts a pan or zoom in progress
void SumiCanvas::cancelTouch()
{
  for(int fingerId : std::as_const(m_touchFingers))
    SumiHost::touch(m_touchPaneIndex, SumiHost::POINTER_CANCEL, fingerId, 0, 0, 1, 0);
  m_touchFingers.clear();
  m_touchPane = nullptr;
}

bool SumiCanvas::paneStylusMouse(SumiPane* pane, QMouseEvent* event, int pointerEvent)
{
  if(!coreAvailable())
    return false;
  const int hostEvent = pointerEvent == PanePress ? SumiHost::POINTER_PRESS
      : pointerEvent == PaneRelease ? SumiHost::POINTER_RELEASE : SumiHost::POINTER_MOVE;
  // a move with no stroke of this pane's (hover, or the stroke ended through the filter) is not drawn
  if(hostEvent != SumiHost::POINTER_PRESS && m_penPane != pane)
    return false;
  const bool eraser = event->pointingDevice()
      && event->pointingDevice()->pointerType() == QPointingDevice::PointerType::Eraser;
  return penInput(hostEvent, pane->mapToScene(event->position()), tabletPressure(m_lastTabletPressure), eraser,
      false, false, pane, m_lastTabletTilt);
}

// --- input diagnostics (InputDiagnostics.qml) ---

void SumiCanvas::setInputDiagnostics(bool enabled)
{
  if(m_inputDiagnostics == enabled)
    return;
  m_inputDiagnostics = enabled;
  Haptics::setLogging(enabled);
  qtFrameStats.readout = enabled;
  m_frameStatsText.clear();
  m_inputLog.clear();
  m_inputLogLastKey.clear();
  m_inputLogRepeat = 0;
  emit inputDiagnosticsChanged();
  emit inputLogChanged();
  emit frameStatsChanged();
}

bool SumiCanvas::haptics() const { return Haptics::enabled(); }

void SumiCanvas::setHaptics(bool enabled)
{
  if(Haptics::enabled() == enabled)
    return;
  Haptics::setEnabled(enabled);
  emit hapticsChanged();
}

void SumiCanvas::logInput(const QString& line, const QString& mergeKey)
{
  if(!m_inputDiagnostics)
    return;
  // also to the log (stderr; the device console on iOS), moves included, for a full record
  qInfo("input: %s", qPrintable(line));
  static constexpr int maxLines = 16;
  if(!mergeKey.isEmpty() && mergeKey == m_inputLogLastKey && !m_inputLog.isEmpty()) {
    ++m_inputLogRepeat;
    m_inputLog.last() = QStringLiteral("%1  x%2").arg(line).arg(m_inputLogRepeat);
  }
  else {
    m_inputLogRepeat = 1;
    m_inputLog.append(line);
    while(m_inputLog.size() > maxLines)
      m_inputLog.removeFirst();
  }
  m_inputLogLastKey = mergeKey;
  emit inputLogChanged();
}

// (both are Q_FLAG enums, which QMetaEnum::fromType does not take as single values)
static QString deviceTypeName(QInputDevice::DeviceType type)
{
  switch(type) {
  case QInputDevice::DeviceType::Mouse: return QStringLiteral("Mouse");
  case QInputDevice::DeviceType::TouchScreen: return QStringLiteral("TouchScreen");
  case QInputDevice::DeviceType::TouchPad: return QStringLiteral("TouchPad");
  case QInputDevice::DeviceType::Puck: return QStringLiteral("Puck");
  case QInputDevice::DeviceType::Stylus: return QStringLiteral("Stylus");
  case QInputDevice::DeviceType::Airbrush: return QStringLiteral("Airbrush");
  case QInputDevice::DeviceType::Keyboard: return QStringLiteral("Keyboard");
  default: return QStringLiteral("Device%1").arg(int(type));
  }
}

static QString pointerTypeName(QPointingDevice::PointerType type)
{
  switch(type) {
  case QPointingDevice::PointerType::Generic: return QStringLiteral("Generic");
  case QPointingDevice::PointerType::Finger: return QStringLiteral("Finger");
  case QPointingDevice::PointerType::Pen: return QStringLiteral("Pen");
  case QPointingDevice::PointerType::Eraser: return QStringLiteral("Eraser");
  case QPointingDevice::PointerType::Cursor: return QStringLiteral("Cursor");
  default: return QStringLiteral("Pointer%1").arg(int(type));
  }
}

// "Type pointer 'name' #systemId", as the device is registered by the platform plugin
static QString describeDevice(const QPointingDevice* device)
{
  if(!device)
    return QStringLiteral("no device");
  return QStringLiteral("%1/%2 '%3' #%4").arg(deviceTypeName(device->type()), pointerTypeName(device->pointerType()),
      device->name()).arg(device->systemId());
}

QString SumiCanvas::describeHit(const QPointF& scenePos) const
{
  QQuickWindow* window = inputWindow();
  if(!window)
    return QStringLiteral("-");
  QQuickItem* hit = topmostInputItem(window->contentItem(), scenePos);
  if(!hit)
    return QStringLiteral("nothing");
  QString name = QString::fromLatin1(hit->metaObject()->className());
  if(!hit->objectName().isEmpty())
    name += QLatin1Char('#') + hit->objectName();
  return name;
}

void SumiCanvas::logPointerEvent(QEvent* event, const QString& path)
{
  const QEvent::Type type = event->type();
  const QString typeName = QString::fromLatin1(QMetaEnum::fromType<QEvent::Type>().valueToKey(int(type)));
  auto* pointerEvent = static_cast<QPointerEvent*>(event);
  const QString device = describeDevice(pointerEvent->pointingDevice());
  if(pointerEvent->points().isEmpty()) {
    logInput(QStringLiteral("%1  %2  -> %3").arg(typeName, device, path), typeName + device + path);
    return;
  }
  const QEventPoint& point = pointerEvent->points().constFirst();
  // for touch, position() is the window's (scenePosition() is still the global one at the filter)
  const QPointF windowPos = point.position();
  const QPointF globalPos = point.globalPosition();
  const bool press = type == QEvent::TabletPress || type == QEvent::TouchBegin || type == QEvent::MouseButtonPress;
  QString line = QStringLiteral("%1  %2  n=%3  p=%4  (%5,%6) g(%7,%8)  -> %9")
      .arg(typeName, device).arg(pointerEvent->pointCount()).arg(point.pressure(), 0, 'f', 2)
      .arg(windowPos.x(), 0, 'f', 0).arg(windowPos.y(), 0, 'f', 0)
      .arg(globalPos.x(), 0, 'f', 0).arg(globalPos.y(), 0, 'f', 0).arg(path);
  if(press)
    line += QStringLiteral("  hit %1").arg(describeHit(windowPos));
  // (a mouse event Qt made from a tablet or touch event carries that event's device, so it reads as one here)
  // the moves of one gesture are one counted line
  const bool move = type == QEvent::TabletMove || type == QEvent::TouchUpdate || type == QEvent::MouseMove;
  logInput(line, move ? typeName + device + path : QString());
}

// --- iOS safe area pieces Qt does not expose (iosplatform.mm) ---

void SumiCanvas::updateWindowInsets()
{
#ifdef Q_OS_IOS
  // UIKit lays the window out after Qt reports the resize: read now and once more after that layout
  auto readInsets = [this]() {
    double leading = 0, top = 0;
    iosWindowControlsInsets(m_window, &leading, &top);
    if(qFuzzyCompare(leading + 1, m_windowControlsLeading + 1) && qFuzzyCompare(top + 1, m_windowControlsTop + 1))
      return;
    m_windowControlsLeading = leading;
    m_windowControlsTop = top;
    emit windowInsetsChanged();
  };
  readInsets();
  QTimer::singleShot(250, this, readInsets);
#endif
}

void SumiCanvas::setKeepAwake(bool awake)
{
#ifdef Q_OS_IOS
  iosSetIdleTimerDisabled(awake);
#else
  Q_UNUSED(awake);  // desktop: the pref is not offered (exclude="desktop"); Android has no Qt build yet
#endif
}

QVariantList SumiCanvas::eraserWidths() const
{
  QVariantList radii;
  if(m_ready)
    for(int i = 0; i < SumiHost::eraserWidthCount(); ++i)
      radii.append(double(SumiHost::eraserWidthRadius(i)));
  return radii;
}

int SumiCanvas::eraserWidth() const { return m_ready ? SumiHost::eraserWidth() : 1; }

void SumiCanvas::setEraserWidth(int idx)
{
  if(!coreAvailable())
    return;
  SumiHost::setEraserWidth(idx);
  SumiHost::setConfigInt("eraserWidth", idx);  // already, through MainWindow; kept when there is none
  emit prefsChanged();
  requestFrame();
}

void SumiCanvas::applySystemAppearance(bool dark)
{
#ifdef Q_OS_IOS
  iosSetDarkAppearance(m_window, dark);
#else
  Q_UNUSED(dark);
#endif
}

bool SumiCanvas::paneMouse(SumiPane* pane, QMouseEvent* event, int pointerEvent)
{
  if(!coreAvailable())
    return false;
  const QPointF pos = event->position();
  // press and release name the button that changed, a move every button held
  const unsigned int buttons = buttonMask(pointerEvent == PaneMove ? event->buttons() : Qt::MouseButtons(event->button()));
  SumiHost::pointer(pane->pane(), pointerEvent, SumiHost::SOURCE_MOUSE, float(pos.x()), float(pos.y()), 1, buttons);
  // a press can make the other half active; it and a release can change what the UI shows
  if(pointerEvent != PaneMove)
    syncFromCore();
  requestFrame();
  if(pointerEvent == PanePress)
    emit canvasPressed();
  return true;
}

// Buttonless motion goes to the core only while tags ride on the pointer (ScribbleArea::doMotionEvent moves
//  them).  The ugui app sends all hover, but here every frame redraws the whole canvas, so other hover is
//  left out until something needs it.
bool SumiCanvas::paneHover(SumiPane* pane, const QPointF& pos)
{
  if(!coreAvailable() || SumiHost::pendingTagCount() <= 0)
    return false;
  SumiHost::pointer(pane->pane(), SumiHost::POINTER_MOVE, SumiHost::SOURCE_MOUSE, float(pos.x()), float(pos.y()), 1, 0);
  requestFrame();
  return true;
}

void SumiCanvas::paneHoverEnter(SumiPane* pane, const QPointF& pos)
{
  if(!coreAvailable())
    return;
  SumiHost::pointer(pane->pane(), SumiHost::POINTER_MOVE, SumiHost::SOURCE_MOUSE, float(pos.x()), float(pos.y()), 1, 0);
  requestFrame();
}

// the scroller's handle dragged (ScrollerOverlay.qml)
void SumiCanvas::paneScrollTo(SumiPane* pane, qreal position)
{
  if(!coreAvailable())
    return;
  SumiHost::setPaneScroll(pane->pane(), float(position));
  syncFromCore();  // the page number follows a scroll
  requestFrame();
}

// the pane under the pointer scrolls or zooms, active or not
bool SumiCanvas::paneWheel(SumiPane* pane, QWheelEvent* event)
{
  if(!coreAvailable())
    return false;
  const QPointF pos = event->position();
  const QPoint angle = event->angleDelta();
  const Qt::KeyboardModifiers mods = event->modifiers();
  SumiHost::wheel(pane->pane(), angle.x()/120.0f, angle.y()/120.0f, mods & Qt::ControlModifier,
      mods & Qt::ShiftModifier, float(pos.x()), float(pos.y()));
  syncFromCore();  // the page number follows a scroll
  requestFrame();
  return true;
}

// --- split view

int SumiCanvas::splitLayout() const { return m_ready ? SumiHost::splitLayout() : 0; }
int SumiCanvas::activePane() const { return m_ready ? SumiHost::activePane() : 0; }
bool SumiCanvas::splitPlaceholder() const { return m_ready && SumiHost::splitPlaceholderShown(); }

QVariantList SumiCanvas::paneTabs() const
{
  if(!m_ready)
    return {-1, -1};
  return {SumiHost::paneTab(0), SumiHost::paneTab(1)};
}

bool SumiCanvas::closePane(int pane)
{
  return coreAvailable() && afterCore(SumiHost::closePane(pane));
}

void SumiCanvas::activatePane(int pane)
{
  if(!coreAvailable())
    return;
  SumiHost::activatePane(pane);
  syncFromCore();
  requestFrame();
}

void SumiCanvas::dismissSplitPlaceholder()
{
  if(!coreAvailable())
    return;
  SumiHost::dismissSplitPlaceholder();
  syncFromCore();
}

int SumiCanvas::tabDropEdge(qreal width, qreal height, qreal x, qreal y) const
{
  return m_ready ? SumiHost::tabDropEdge(float(width), float(height), float(x), float(y)) : 3;
}

bool SumiCanvas::dropTab(int tabIdx, int pane, int edge)
{
  return coreAvailable() && afterCore(SumiHost::dropTab(tabIdx, pane, edge));
}

// --- the sidebar ---

void SumiCanvas::setListsWanted(bool wanted)
{
  if(wanted == m_listsWanted)
    return;
  m_listsWanted = wanted;
  QElapsedTimer listsTimer;
  listsTimer.start();
  if(wanted)
    rebuildLists();
  // SUMI_FRAME_STATS: what opening the sidebar costs before its first frame (docs/agent/qt-spike.md, "Pages view")
  if(qtFrameStats.level > 0 && wanted)
    std::fprintf(stderr, "QTSIDEBAR lists %.1f ms\n", listsTimer.nsecsElapsed()/1e6);
  updateOutlineLoading();
  emit listsWantedChanged();
}

void SumiCanvas::setOutlineWanted(bool wanted)
{
  if(wanted == m_outlineWanted)
    return;
  m_outlineWanted = wanted;
  updateOutlineLoading();
  emit outlineWantedChanged();
}

bool SumiCanvas::restingForIdleWork() const { return !m_ready || SumiHost::restingForIdleWork(); }

// also from rebuildLists(): another document may have pages to read
void SumiCanvas::updateOutlineLoading()
{
  const bool loading = m_ready && m_listsWanted && m_outlineWanted && !SumiHost::outlineComplete();
  if(loading == m_outlineLoading)
    return;
  m_outlineLoading = loading;
  if(loading) {
    m_outlineListedTimer.start();
    m_outlineLoadTimer.start();
  }
  else
    m_outlineLoadTimer.stop();
  emit outlineLoadingChanged();
}

void SumiCanvas::outlineLoadTick()
{
  static constexpr int LOAD_BUDGET_MS = 8;
  static constexpr int SHOW_FOUND_MS = 500;
  if(!coreAvailable())
    return;
  const bool done = SumiHost::loadOutlineStep(LOAD_BUDGET_MS);
  if(done || m_outlineListedTimer.elapsed() >= SHOW_FOUND_MS) {
    m_outlineListedTimer.restart();
    rebuildLists();  // ends the loading when it is done
  }
}

void SumiCanvas::rebuildLists()
{
  if(!m_ready)
    return;
  char text[512];
  QVariantList outline;
  const int entryCount = SumiHost::outlineCount();
  for(int i = 0; i < entryCount; ++i) {
    SumiHost::outlineTitle(i, text, sizeof(text));
    const int level = SumiHost::outlineLevel(i);
    outline.append(QVariantMap{
      {"title", QString::fromUtf8(text)},
      {"level", level},
      {"page", SumiHost::outlinePage(i)},
      {"hasChildren", i + 1 < entryCount && SumiHost::outlineLevel(i + 1) > level}});
  }
  const QVariantList layers = layerList();
  const int currentLayer = SumiHost::currentLayerId();
  QVariantList pages;
  SumiHost::PageInfo info;
  for(int i = 0; SumiHost::pageInfo(i, &info); ++i) {
    pages.append(QVariantMap{
      {"uid", int(info.uid)},
      {"revision", int(info.revision)},
      {"aspect", info.width > 0 ? qreal(info.height / info.width) : qreal(1)},
      {"paper", colorFromArgb(info.paperColor)}});
  }
  if(outline != m_outline || layers != m_layers || currentLayer != m_currentLayer || pages != m_pages) {
    m_outline = outline;
    m_layers = layers;
    m_currentLayer = currentLayer;
    m_pages = pages;
    emit listsChanged();
  }
  updateOutlineLoading();
}

int SumiCanvas::configInt(const QString& name, int fallback) const
{
  return m_ready ? SumiHost::configInt(name.toUtf8().constData(), fallback) : fallback;
}

void SumiCanvas::setConfigInt(const QString& name, int value)
{
  if(m_ready)
    SumiHost::setConfigInt(name.toUtf8().constData(), value);
}

void SumiCanvas::jumpToPage(int pagenum)
{
  if(!coreAvailable())
    return;
  SumiHost::jumpToPage(pagenum);
  syncFromCore();
  requestFrame();
}

void SumiCanvas::toggleTimeRange(bool detailed)
{
  if(!coreAvailable())
    return;
  SumiHost::toggleTimeRange(detailed);
  syncFromCore();
}

void SumiCanvas::goToLastPage()
{
  if(!coreAvailable())
    return;
  SumiHost::goToLastPage();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::zoomFitWidth()
{
  if(!coreAvailable())
    return;
  SumiHost::zoomFitWidth();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::dragZoom(qreal zoom)
{
  if(!coreAvailable())
    return;
  SumiHost::dragZoom(float(zoom));
  syncFromCore();
  requestFrame();
}

void SumiCanvas::setZoom(qreal zoom, bool snap)
{
  if(!coreAvailable())
    return;
  SumiHost::setZoom(float(zoom), snap);
  syncFromCore();
  requestFrame();
}

bool SumiCanvas::setOutlineTitle(int pagenum, const QString& title)
{
  return m_ready && afterCore(SumiHost::setOutlineTitle(pagenum, title.toUtf8().constData()));
}

bool SumiCanvas::removeOutlineEntry(int pagenum) { return m_ready && afterCore(SumiHost::removeOutlineEntry(pagenum)); }
bool SumiCanvas::outlineToTopLevel(int pagenum) { return m_ready && afterCore(SumiHost::outlineToTopLevel(pagenum)); }
bool SumiCanvas::nestOutline(int pagenum, int parentPage) { return m_ready && afterCore(SumiHost::nestOutline(pagenum, parentPage)); }
bool SumiCanvas::setCurrentLayer(int id) { return m_ready && afterCore(SumiHost::setCurrentLayer(id)); }
int SumiCanvas::addLayer() { return m_ready ? afterCore(SumiHost::addLayer()) : -1; }
bool SumiCanvas::removeLayer(int id) { return m_ready && afterCore(SumiHost::removeLayer(id)); }
bool SumiCanvas::renameLayer(int id, const QString& name)
{
  return m_ready && afterCore(SumiHost::renameLayer(id, name.toUtf8().constData()));
}
bool SumiCanvas::setLayerLocked(int id, bool locked) { return m_ready && afterCore(SumiHost::setLayerLocked(id, locked)); }
bool SumiCanvas::setLayerHidden(int id, bool hidden) { return m_ready && afterCore(SumiHost::setLayerHidden(id, hidden)); }
bool SumiCanvas::moveLayer(int fromIdx, int toIdx) { return m_ready && afterCore(SumiHost::moveLayer(fromIdx, toIdx)); }

// --- the Pages view ---

static std::vector<int> pageNumbers(const QVariantList& pages)
{
  std::vector<int> numbers;
  numbers.reserve(pages.size());
  for(const QVariant& page : pages)
    numbers.push_back(page.toInt());
  return numbers;
}

int SumiCanvas::movePages(const QVariantList& pages, int after)
{
  const std::vector<int> numbers = pageNumbers(pages);
  int dest = -1;
  if(!m_ready || numbers.empty() || !SumiHost::movePages(numbers.data(), int(numbers.size()), after, &dest))
    return -1;
  return afterCore(dest);
}

bool SumiCanvas::deletePages(const QVariantList& pages)
{
  const std::vector<int> numbers = pageNumbers(pages);
  return m_ready && !numbers.empty() && afterCore(SumiHost::deletePages(numbers.data(), int(numbers.size())));
}

int SumiCanvas::duplicatePages(const QVariantList& pages)
{
  const std::vector<int> numbers = pageNumbers(pages);
  int dest = -1;
  if(!m_ready || numbers.empty() || !SumiHost::duplicatePages(numbers.data(), int(numbers.size()), &dest))
    return -1;
  return afterCore(dest);
}

bool SumiCanvas::exportPages(int kind, const QVariantList& pages, const QUrl& file)
{
  const std::vector<int> numbers = pageNumbers(pages);
  const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
  const bool written = m_ready && !numbers.empty() && !path.isEmpty()
      && SumiHost::exportPages(kind, numbers.data(), int(numbers.size()), path.toUtf8().constData());
  if(!written)
    qWarning("Pages export (kind %d, %d pages) to '%s' failed", kind, int(numbers.size()), qPrintable(path));
  return written;
}

QString SumiCanvas::pagesExportName(const QVariantList& pages) const
{
  const std::vector<int> numbers = pageNumbers(pages);
  char name[512];
  if(!m_ready || numbers.empty() || SumiHost::pagesExportName(numbers.data(), int(numbers.size()), name, sizeof(name)) <= 0)
    return QString();
  return QString::fromUtf8(name);
}

bool SumiCanvas::pageThumbnailCached(int uid, int revision, int widthPx) const
{
  return PageProvider::isCached(unsigned(uid), unsigned(revision), widthPx);
}

// --- Settings ---

// the core's translation (keyed by the English text, as every ugui label is)
static QString translated(const QString& text)
{
  if(text.isEmpty())
    return text;
  char out[1024];
  return SumiHost::translate(text.toUtf8().constData(), out, sizeof(out)) > 0 ? QString::fromUtf8(out) : text;
}

QVariantList SumiCanvas::preferences() const
{
  QVariantList result;
  const QString platformName = QString::fromLatin1(SumiHost::platformName());
  const QString platformType = QString::fromLatin1(SumiHost::platformType());
  // trimmed: the raw string starts with a newline, and an XML declaration must come first
  QXmlStreamReader xml(QByteArray(SumiHost::prefInfoXml()).trimmed());
  while(!xml.atEnd()) {
    if(xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("pref"))
      continue;
    const QXmlStreamAttributes attrs = xml.attributes();
    const QStringList excluded = attrs.value("exclude").toString().split(',', Qt::SkipEmptyParts);
    if(excluded.contains(platformName) || excluded.contains(platformType))
      continue;
    const QString type = attrs.value("type").toString();
    QVariantMap pref{
      {"name", attrs.value("name").toString()},
      {"type", type},
      {"group", attrs.value("group").toString()},
      {"level", attrs.value("level").toInt()},
      {"title", translated(attrs.value("title").toString())},
      {"description", translated(attrs.value("description").toString())},
    };
    if(attrs.hasAttribute("min")) pref["min"] = attrs.value("min").toDouble();
    if(attrs.hasAttribute("max")) pref["max"] = attrs.value("max").toDouble();
    pref["step"] = attrs.hasAttribute("step") ? attrs.value("step").toDouble() : 1.0;
    if(attrs.hasAttribute("enum")) {
      const QStringList labels = attrs.value("enum").toString().split(';', Qt::SkipEmptyParts);
      const QStringList values = attrs.value("enumvals").toString().split(';', Qt::SkipEmptyParts);
      QVariantList choices;
      for(int i = 0; i < labels.size(); ++i) {
        // a string pref (docFileExt) stores the label itself; an int one the index or its enumvals entry
        QVariant value = type == QLatin1String("string") ? QVariant(labels[i])
            : QVariant(i < values.size() ? values[i].toInt() : i);
        // file extensions are not words to translate (the ugui dialog leaves docFileExt alone too)
        const QString label = type == QLatin1String("string") ? labels[i] : translated(labels[i]);
        choices.append(QVariantMap{{"label", label}, {"value", value}});
      }
      pref["choices"] = choices;
    }
    result.append(pref);
  }
  return result;
}

QVariant SumiCanvas::prefValue(const QString& name, const QString& type) const
{
  if(!m_ready)
    return QVariant();
  const QByteArray key = name.toUtf8();
  if(type == QLatin1String("bool"))
    return SumiHost::configInt(key.constData(), 0) != 0;
  if(type == QLatin1String("int"))
    return SumiHost::configInt(key.constData(), 0);
  if(type == QLatin1String("float"))
    return double(SumiHost::configFloat(key.constData(), 0));
  if(type == QLatin1String("string")) {
    char text[1024];
    SumiHost::configString(key.constData(), text, sizeof(text));
    return QString::fromUtf8(text);
  }
  if(type == QLatin1String("pagesize"))
    return QVariantMap{{"width", int(SumiHost::configFloat("pageWidth", 0) + 0.5f)},
        {"height", int(SumiHost::configFloat("pageHeight", 0) + 0.5f)}};
  return QVariant();
}

QVariant SumiCanvas::prefDefault(const QString& name) const
{
  const float value = SumiHost::configDefault(name.toUtf8().constData());
  return std::isnan(value) ? QVariant() : QVariant(double(value));
}

bool SumiCanvas::setPref(const QString& name, const QString& type, const QVariant& value)
{
  if(!coreAvailable())
    return false;
  QElapsedTimer prefTimer;
  prefTimer.start();
  const QByteArray key = name.toUtf8();
  bool written = false;
  if(type == QLatin1String("bool"))
    written = SumiHost::setPrefInt(key.constData(), value.toBool() ? 1 : 0);
  else if(type == QLatin1String("int"))
    written = SumiHost::setPrefInt(key.constData(), value.toInt());
  else if(type == QLatin1String("float"))
    written = SumiHost::setPrefFloat(key.constData(), value.toFloat());
  else if(type == QLatin1String("string"))
    written = SumiHost::setPrefString(key.constData(), value.toString().toUtf8().constData());
  else if(type == QLatin1String("pagesize")) {
    const QVariantMap size = value.toMap();
    written = SumiHost::setPrefFloat("pageWidth", size.value("width").toFloat())
        && SumiHost::setPrefFloat("pageHeight", size.value("height").toFloat());
  }
  syncFromCore();
  requestFrame();
  emit prefsChanged();
  // SUMI_FRAME_STATS: what one pref write costs (core reload, config file, every prefsChanged binding)
  if(qtFrameStats.level > 0)
    std::fprintf(stderr, "QTPREF %s %.3f ms\n", key.constData(), prefTimer.nsecsElapsed()/1E6);
  return written;
}

void SumiCanvas::previewHighlighterOpacity(int percent)
{
  if(!coreAvailable())
    return;
  QElapsedTimer previewTimer;
  previewTimer.start();
  SumiHost::previewHighlighterOpacity(percent);
  requestFrame();
  if(qtFrameStats.level > 0)
    std::fprintf(stderr, "QTPREVIEW highlighterOpacity %d %.3f ms\n", percent, previewTimer.nsecsElapsed()/1E6);
}

QVariantList SumiCanvas::pageSizes() const
{
  QVariantList result;
  char title[256];
  for(int i = 0; i < SumiHost::pageSizePresetCount(); ++i) {
    SumiHost::pageSizePresetTitle(i, title, sizeof(title));
    result.append(QVariantMap{{"label", QString::fromUtf8(title)},
        {"width", SumiHost::pageSizePresetWidth(i)}, {"height", SumiHost::pageSizePresetHeight(i)}});
  }
  return result;
}

void SumiCanvas::resetPrefs()
{
  SumiHost::resetPrefs();
  syncFromCore();
  requestFrame();
  emit prefsChanged();
}

void SumiCanvas::clearDocPrefs()
{
  SumiHost::clearDocPrefs();
  syncFromCore();
  requestFrame();
}

QString SumiCanvas::buildInfo() const
{
  char text[256];
  return SumiHost::buildInfo(text, sizeof(text)) > 0 ? QString::fromUtf8(text) : QString();
}

bool SumiCanvas::openHelp()
{
  return afterCore(SumiHost::openHelp());
}

void SumiCanvas::preferencesOpened()
{
  if(coreAvailable())
    SumiHost::preferencesOpened();
}

QStringList SumiCanvas::recentDocuments() const
{
  if(!m_ready)
    return {};
  char text[16384];
  const int length = SumiHost::recentDocuments(text, sizeof(text));
  return length > 0 ? QString::fromUtf8(text).split(QLatin1Char('\n'), Qt::SkipEmptyParts) : QStringList();
}

bool SumiCanvas::openRecentDocument(const QString& path)
{
  if(!coreAvailable())
    return false;
  return afterCore(SumiHost::openRecentDocument(path.toUtf8().constData()));
}

bool SumiCanvas::requestQuit()
{
  if(!m_ready)
    return true;
  if(!coreAvailable())
    return false;
  const bool quit = afterCore(SumiHost::requestQuit());
  // the main window is the app: the document windows go with it, their documents saved just now
  if(quit && !m_quitting) {
    m_quitting = true;
    emit closeDocumentWindows();
  }
  return quit;
}

QVariant SumiCanvas::configValueText(const QString& name) const
{
  char text[1024];
  const int length = SumiHost::configValueText(name.toUtf8().constData(), text, sizeof(text));
  return length < 0 ? QVariant() : QVariant(QString::fromUtf8(text));
}

bool SumiCanvas::setConfigValue(const QString& name, const QString& value)
{
  const bool written = SumiHost::setConfigValue(name.toUtf8().constData(), value.toUtf8().constData());
  syncFromCore();
  requestFrame();
  emit prefsChanged();
  return written;
}

// --- home screen ---

static QColor argbColor(unsigned int argb)
{
  return QColor::fromRgba(argb);  // QRgb is ARGB too
}

QVariant SumiCanvas::library()
{
  if(!m_ready)
    return QVariant();
  const int count = SumiHost::libraryScan();
  if(count < 0)
    return QVariant();
  char text[4096];
  QVariantList docs;
  for(int i = 0; i < count; ++i) {
    SumiHost::libraryDocPath(i, text, sizeof(text));
    const QString path = QString::fromUtf8(text);
    SumiHost::libraryDocTags(i, text, sizeof(text));
    const unsigned int cover = SumiHost::libraryDocCover(i);
    QVariantMap doc{
      {"path", path},
      {"title", QFileInfo(path).completeBaseName()},
      {"tags", QString::fromUtf8(text).split(',', Qt::SkipEmptyParts)},
      {"modified", double(SumiHost::libraryDocModified(i)) * 1000},
    };
    if(cover) {
      doc["cover"] = argbColor(cover);
      doc["coverBand"] = argbColor(SumiHost::libraryDocCoverBand(i));
    }
    docs.append(doc);
  }
  QVariantList tags;
  for(int i = 0; i < SumiHost::libraryTagCount(); ++i) {
    SumiHost::libraryTagId(i, text, sizeof(text));
    const QString id = QString::fromUtf8(text);
    SumiHost::libraryTagName(i, text, sizeof(text));
    tags.append(QVariantMap{{"id", id}, {"name", QString::fromUtf8(text)},
        {"depth", SumiHost::libraryTagDepth(i)}, {"childCount", SumiHost::libraryTagChildCount(i)}});
  }
  return QVariantMap{{"docs", docs}, {"tags", tags}};
}

bool SumiCanvas::createDocument(const QString& name, const QStringList& tagIds)
{
  const bool created = afterCore(SumiHost::createLibraryDocument(name.toUtf8().constData(),
      tagIds.join(',').toUtf8().constData()));
  emit libraryChanged();
  return created;
}

bool SumiCanvas::renameDocument(const QString& path, const QString& name)
{
  const bool renamed = afterCore(SumiHost::renameLibraryDocument(path.toUtf8().constData(), name.toUtf8().constData()));
  emit libraryChanged();
  return renamed;
}

bool SumiCanvas::pdfImportAvailable() const { return SumiHost::pdfImportAvailable(); }

QString SumiCanvas::importFile(const QString& kind, const QUrl& file)
{
  const QByteArray path = file.toLocalFile().toUtf8();
  QString docPath;
  if(kind == QLatin1String("document")) {
    // opening a document from outside copies it into the library (ScribbleApp::doOpenDocument)
    docPath = QString::fromUtf8(path);
  }
  else {
    char out[4096] = {0};
    const int length = kind == QLatin1String("pdf") ? SumiHost::importPdf(path.constData(), out, sizeof(out))
                                                    : SumiHost::importNoteful(path.constData(), out, sizeof(out));
    docPath = length > 0 ? QString::fromUtf8(out) : QString();
    afterCore(true);
  }
  emit libraryChanged();
  return docPath;
}

// --- shared whiteboard (docs/agent/qt-spike.md "Whiteboard dialogs")

bool SumiCanvas::requestWhiteboard(bool create)
{
  if(!coreAvailable())
    return false;
  return afterCore(SumiHost::requestWhiteboard(create));
}

QVariantMap SumiCanvas::whiteboardDefaults() const
{
  char id[256], title[512], server[512];
  if(!m_ready || !SumiHost::whiteboardDefaults(id, sizeof(id), title, sizeof(title), server, sizeof(server)))
    return QVariantMap();
  return QVariantMap{{"id", QString::fromUtf8(id)}, {"title", QString::fromUtf8(title)},
      {"server", QString::fromUtf8(server)}};
}

// both can take seconds (the core's API calls block, as in ugui) and joining waits for the server inside
//  (waitForCore), so they run from a button's handler, never from inside a frame
QVariantMap SumiCanvas::whiteboardSubmit(bool create, const QString& address, const QString& title, bool lectureMode)
{
  if(!coreAvailable())
    return QVariantMap{{"result", int(SumiHost::WHITEBOARD_FORM)}, {"message", QString()}};
  char message[512] = "";
  const int result = SumiHost::whiteboardSubmit(create, address.toUtf8().constData(), title.toUtf8().constData(),
      lectureMode, message, sizeof(message));
  afterCore(true);
  return QVariantMap{{"result", result}, {"message", QString::fromUtf8(message)}};
}

QVariantMap SumiCanvas::whiteboardLoginForm() const
{
  char user[256] = "";
  bool canSave = false, saveDefault = false;
  if(!m_ready || !SumiHost::whiteboardLoginForm(user, sizeof(user), &canSave, &saveDefault))
    return QVariantMap();
  return QVariantMap{{"user", QString::fromUtf8(user)}, {"canSavePassword", canSave},
      {"savePasswordDefault", saveDefault}};
}

QVariantMap SumiCanvas::whiteboardLogin(const QString& user, const QString& password, bool savePassword)
{
  if(!coreAvailable())
    return QVariantMap{{"result", int(SumiHost::WHITEBOARD_FORM)}, {"message", QString()}};
  char message[512] = "";
  const int result = SumiHost::whiteboardLogin(user.toUtf8().constData(), password.toUtf8().constData(),
      savePassword, message, sizeof(message));
  afterCore(true);
  return QVariantMap{{"result", result}, {"message", QString::fromUtf8(message)}};
}

void SumiCanvas::whiteboardCancel()
{
  if(m_ready)
    SumiHost::whiteboardCancel();
}

QVariantMap SumiCanvas::whiteboardInfo() const
{
  char id[512] = "", users[4096] = "";
  if(!m_ready || !SumiHost::whiteboardInfo(id, sizeof(id), users, sizeof(users)))
    return QVariantMap();
  return QVariantMap{{"id", QString::fromUtf8(id)},
      {"users", QString::fromUtf8(users).split(QLatin1Char('\n'), Qt::SkipEmptyParts)}};
}

bool SumiCanvas::disconnectWhiteboard()
{
  if(!coreAvailable())
    return false;
  return afterCore(SumiHost::disconnectWhiteboard());
}

int SumiCanvas::whiteboardState() const
{
  return m_ready ? int(SumiHost::whiteboardState()) : 0;
}

int SumiCanvas::waitHandler(void* context, const char* title, const char* message, const char* cancelLabel)
{
  return static_cast<SumiCanvas*>(context)->waitForCore(QString::fromUtf8(title), QString::fromUtf8(message),
      QString::fromUtf8(cancelLabel));
}

void SumiCanvas::waitEndHandler(void* context)
{
  static_cast<SumiCanvas*>(context)->endWait();
}

// ScribbleSync's "Connecting to whiteboard ... please wait" (and "Reconnecting"): in ugui a one-button
//  message box whose modal loop went on processing SDL events until the socket's data closed it.  Here a
//  nested loop like askMessageBox's, except that pumpCore keeps running the core's events in it
//  (waitMayPump): that is how the sync socket's data reaches ScribbleSync, which then calls endWait.
//  Input and commands stay out (coreAvailable() is false).
int SumiCanvas::waitForCore(const QString& title, const QString& message, const QString& cancelLabel)
{
  if(m_rendering || m_waitLoop || m_messageBoxLoop || m_filePickerLoop || m_pageNumberLoop || m_progressShown
      || !m_window || !m_window->isVisible())
    return SumiHost::WAIT_NOT_SHOWN;
  QEventLoop loop;
  const int id = ++m_messageBoxSerial;
  m_waitLoop = &loop;
  m_waitId = id;
  m_waitAnswer = SumiHost::WAIT_CANCELLED;
  QMetaObject::invokeMethod(this, [this, id, title, message, cancelLabel](){
    emit waitRequested(id, title, message, cancelLabel);
  }, Qt::QueuedConnection);
  loop.exec();
  m_waitLoop = nullptr;
  m_waitId = 0;
  // queued too, so a box that was asked and ended before it reached QML still goes away
  QMetaObject::invokeMethod(this, [this, id](){ emit waitEnded(id); }, Qt::QueuedConnection);
  return m_waitAnswer;
}

void SumiCanvas::endWait()
{
  if(!m_waitLoop)
    return;
  m_waitAnswer = SumiHost::WAIT_ENDED;
  m_waitLoop->exit();
}

void SumiCanvas::cancelWait(int id)
{
  if(!m_waitLoop || id != m_waitId)
    return;
  m_waitAnswer = SumiHost::WAIT_CANCELLED;
  m_waitLoop->exit();
}

bool SumiCanvas::setDocumentTags(const QString& path, const QStringList& tagIds)
{
  const bool changed = afterCore(SumiHost::setLibraryDocumentTags(path.toUtf8().constData(),
                                                                  tagIds.join(',').toUtf8().constData()));
  emit libraryChanged();
  return changed;
}

bool SumiCanvas::deleteDocument(const QString& path)
{
  const bool deleted = afterCore(SumiHost::deleteLibraryDocument(path.toUtf8().constData()));
  emit libraryChanged();
  return deleted;
}

QString SumiCanvas::addTag(const QString& name, const QString& parentId)
{
  char id[256];
  const int length = SumiHost::addLibraryTag(name.toUtf8().constData(), parentId.toUtf8().constData(), id, sizeof(id));
  emit libraryChanged();
  return length > 0 ? QString::fromUtf8(id) : QString();
}

bool SumiCanvas::renameTag(const QString& id, const QString& name)
{
  const bool renamed = SumiHost::renameLibraryTag(id.toUtf8().constData(), name.toUtf8().constData());
  emit libraryChanged();
  return renamed;
}

int SumiCanvas::setDocumentsTags(const QVariantList& entries)
{
  if(!coreAvailable())
    return 0;
  int written = 0;
  for(const QVariant& entry : entries) {
    const QVariantMap fields = entry.toMap();
    const QStringList tagIds = fields.value("tags").toStringList();
    if(SumiHost::setLibraryDocumentTags(fields.value("path").toString().toUtf8().constData(),
                                        tagIds.join(',').toUtf8().constData()))
      ++written;
  }
  afterCore(true);
  emit libraryChanged();
  return written;
}

QStringList SumiCanvas::deleteDocuments(const QStringList& paths)
{
  QStringList failed;
  if(!coreAvailable())
    return paths;
  for(const QString& path : paths) {
    if(!SumiHost::deleteLibraryDocument(path.toUtf8().constData()))
      failed.append(QFileInfo(path).completeBaseName());
  }
  afterCore(true);
  emit libraryChanged();
  return failed;
}

bool SumiCanvas::setDocumentCover(const QString& path, const QColor& cover)
{
  if(!coreAvailable())
    return false;
  const unsigned int argb = cover.isValid() && cover.alpha() > 0 ? cover.rgba() : 0;
  const bool changed = afterCore(SumiHost::setLibraryDocumentCover(path.toUtf8().constData(), argb));
  emit libraryChanged();
  return changed;
}

int SumiCanvas::docsWithTagCount(const QString& id, bool subtree)
{
  return m_ready ? SumiHost::libraryDocsWithTagCount(id.toUtf8().constData(), subtree) : 0;
}

bool SumiCanvas::deleteTag(const QString& id, bool deleteChildren, bool retagDocs)
{
  if(!coreAvailable())
    return false;
  const bool deleted = afterCore(SumiHost::deleteLibraryTag(id.toUtf8().constData(), deleteChildren, retagDocs));
  emit libraryChanged();
  return deleted;
}

bool SumiCanvas::undoTagDelete()
{
  if(!coreAvailable())
    return false;
  const bool undone = afterCore(SumiHost::undoLibraryTagDelete());
  emit libraryChanged();
  return undone;
}

QString SumiCanvas::tagUndoLabel() const
{
  if(!m_ready)
    return QString();
  char label[1024];
  return SumiHost::libraryTagUndoLabel(label, sizeof(label)) > 0 ? QString::fromUtf8(label) : QString();
}

// --- paper layouts

QVariantList SumiCanvas::pageLayouts(int view) const
{
  QVariantList entries;
  if(!m_ready)
    return entries;
  QByteArray buffer(64 * 1024, '\0');
  const int length = SumiHost::pageLayoutList(view, buffer.data(), buffer.size());
  const QStringList lines = QString::fromUtf8(buffer.constData(), length).split('\n', Qt::SkipEmptyParts);
  for(const QString& line : lines) {
    const QStringList fields = line.split('\t');
    if(fields.size() < 5)
      continue;
    entries.append(QVariantMap{{"category", fields[0]}, {"label", fields[1]}, {"layout", fields[2]},
        {"description", fields[3]}, {"customIdx", fields[4].toInt()}});
  }
  return entries;
}

QString SumiCanvas::paperRevision() const
{
  return m_ready ? QString::number(SumiHost::paperPreviewRevision(), 16) : QString();
}

bool SumiCanvas::addPageWithLayout(const QString& layout)
{
  return afterCore(SumiHost::addPageWithLayout(layout.toUtf8().constData()));
}

bool SumiCanvas::convertToSubpage(const QString& layout)
{
  return afterCore(SumiHost::convertToSubpageWithLayout(layout.toUtf8().constData()));
}

bool SumiCanvas::layoutMarginLine() const
{
  return m_ready && SumiHost::layoutMarginLine();
}

void SumiCanvas::setLayoutMarginLine(bool on)
{
  if(m_ready)
    SumiHost::setLayoutMarginLine(on);
}

// --- Create Notebook

QVariantMap SumiCanvas::newNotebookDefaults() const
{
  QVariantMap defaults;
  if(!m_ready)
    return defaults;
  char text[1024];
  SumiHost::newNotebookName(text, sizeof(text));
  defaults["name"] = QString::fromUtf8(text);
  defaults["coverOn"] = SumiHost::newNotebookCoverOn();
  defaults["coverSeed"] = argbColor(SumiHost::newNotebookCoverSeed());
  SumiHost::newNotebookLayout(text, sizeof(text));
  defaults["layout"] = QString::fromUtf8(text);
  QVariantList covers;
  for(int i = 0; i < SumiHost::coverPresetCount(); ++i) {
    const unsigned int seed = SumiHost::coverPreset(i);
    covers.append(QVariantMap{{"seed", argbColor(seed)}, {"band", argbColor(SumiHost::coverBand(seed))}});
  }
  defaults["covers"] = covers;
  return defaults;
}

QColor SumiCanvas::coverBand(const QColor& seed) const
{
  return m_ready ? argbColor(SumiHost::coverBand(seed.rgba())) : seed;
}

bool SumiCanvas::createNotebook(const QString& name, const QStringList& tagIds, bool coverOn,
    const QColor& coverSeed, const QString& layout)
{
  const bool created = afterCore(SumiHost::createNotebook(name.toUtf8().constData(),
      tagIds.join(',').toUtf8().constData(), coverOn, coverSeed.rgba(), layout.toUtf8().constData()));
  emit libraryChanged();
  return created;
}

// --- the editor's tag button (PageTagMenu.qml; the ugui TagMenu's calls, qthost_api.h)

int SumiCanvas::pendingTagCount() const
{
  return m_ready ? SumiHost::pendingTagCount() : 0;
}

static QStringList splitIds(const char* text, int length)
{
  return QString::fromUtf8(text, length).split(',', Qt::SkipEmptyParts);
}

QVariantList SumiCanvas::tagTree() const
{
  QVariantList tags;
  if(!m_ready)
    return tags;
  QByteArray buffer(256 * 1024, '\0');
  const int length = SumiHost::tagTree(buffer.data(), buffer.size());
  const QStringList lines = QString::fromUtf8(buffer.constData(), length).split('\n', Qt::SkipEmptyParts);
  for(const QString& line : lines) {
    const int firstTab = line.indexOf('\t');
    const int secondTab = line.indexOf('\t', firstTab + 1);
    if(firstTab < 0 || secondTab < 0)
      continue;
    tags.append(QVariantMap{{"id", line.left(firstTab)},
        {"depth", line.mid(firstTab + 1, secondTab - firstTab - 1).toInt()}, {"name", line.mid(secondTab + 1)}});
  }
  return tags;
}

QStringList SumiCanvas::notebookTags() const
{
  if(!m_ready)
    return {};
  QByteArray buffer(16 * 1024, '\0');
  return splitIds(buffer.constData(), SumiHost::notebookTags(buffer.data(), buffer.size()));
}

bool SumiCanvas::setNotebookTags(const QStringList& tagIds)
{
  return m_ready && afterCore(SumiHost::setNotebookTags(tagIds.join(',').toUtf8().constData()));
}

QStringList SumiCanvas::pageTags(int pagenum) const
{
  if(!m_ready)
    return {};
  QByteArray buffer(16 * 1024, '\0');
  return splitIds(buffer.constData(), SumiHost::pageTags(pagenum, buffer.data(), buffer.size()));
}

bool SumiCanvas::tagPage(int pagenum, const QStringList& removeIds, const QStringList& placeIds, bool todo)
{
  return m_ready && afterCore(SumiHost::tagPage(pagenum, removeIds.join(',').toUtf8().constData(),
      placeIds.join(',').toUtf8().constData(), todo));
}

void SumiCanvas::cancelTagPlacement()
{
  if(!coreAvailable())
    return;
  SumiHost::cancelTagPlacement();
  syncFromCore();
  requestFrame();
}

// --- the crop dialog (CropDialog.qml)

static std::vector<float> flatPoints(const QVariantList& points)
{
  std::vector<float> flat;
  flat.reserve(points.size() * 2);
  for(const QVariant& point : points) {
    const QPointF position = point.toPointF();
    flat.push_back(float(position.x()));
    flat.push_back(float(position.y()));
  }
  return flat;
}

static void rectToArray(const QRectF& rect, float* out)
{
  out[0] = float(rect.left());
  out[1] = float(rect.top());
  out[2] = float(rect.right());
  out[3] = float(rect.bottom());
}

QVariantMap SumiCanvas::cropState() const
{
  QVariantMap state;
  SumiHost::CropState crop;
  if(!m_ready || !SumiHost::cropState(&crop))
    return state;
  state["kind"] = crop.kind;
  state["width"] = crop.imageWidth;
  state["height"] = crop.imageHeight;
  state["revision"] = int(crop.revision);
  state["hasBackground"] = crop.hasBackground;
  state["layers"] = crop.layers;
  state["shapeKind"] = crop.shapeKind;
  state["rect"] = QRectF(QPointF(crop.rect[0], crop.rect[1]), QPointF(crop.rect[2], crop.rect[3]));
  state["radius"] = crop.radius;
  state["minCropPx"] = crop.minCropPx;
  std::vector<float> flat(std::max(0, crop.pointCount) * 2);
  SumiHost::cropPoints(flat.data(), crop.pointCount);
  QVariantList points;
  for(int i = 0; i < crop.pointCount; ++i)
    points.append(QPointF(flat[2 * i], flat[2 * i + 1]));
  state["points"] = points;
  return state;
}

void SumiCanvas::setCropLayers(int layers)
{
  if(!m_ready)
    return;
  SumiHost::setCropLayers(layers);
  syncFromCore();
}

QVariantList SumiCanvas::cropOutline(int shapeKind, const QRectF& rect, const QVariantList& points,
    qreal radius, qreal maxSegLen) const
{
  QVariantList outline;
  if(!m_ready)
    return outline;
  const std::vector<float> flat = flatPoints(points);
  float rectValues[4];
  rectToArray(rect, rectValues);
  std::vector<float> outlineXY(2 * 512);
  int count = SumiHost::cropOutline(shapeKind, rectValues, flat.data(), int(points.size()), float(radius),
      float(maxSegLen), outlineXY.data(), int(outlineXY.size() / 2));
  if(count > int(outlineXY.size() / 2)) {
    outlineXY.resize(2 * count);
    count = SumiHost::cropOutline(shapeKind, rectValues, flat.data(), int(points.size()), float(radius),
        float(maxSegLen), outlineXY.data(), count);
  }
  outline.reserve(count);
  for(int i = 0; i < count; ++i)
    outline.append(QPointF(outlineXY[2 * i], outlineXY[2 * i + 1]));
  return outline;
}

bool SumiCanvas::finishCrop(int choice, int shapeKind, const QRectF& rect, const QVariantList& points, qreal radius)
{
  if(!m_ready)
    return false;
  const std::vector<float> flat = flatPoints(points);
  float rectValues[4];
  rectToArray(rect, rectValues);
  return afterCore(SumiHost::finishCrop(choice, shapeKind, rectValues, flat.data(), int(points.size()), float(radius)));
}

QVariantMap SumiCanvas::linkState() const
{
  SumiHost::LinkState state;
  if(!m_ready || !SumiHost::linkState(&state))
    return {};
  char url[4096];
  SumiHost::linkUrl(url, sizeof(url));
  const QColor color = QColor::fromRgba(state.colorArgb);
  return {{QStringLiteral("color"), color}, {QStringLiteral("type"), state.type},
      {QStringLiteral("outlineIndex"), state.outlineIndex}, {QStringLiteral("docIndex"), state.docIndex},
      {QStringLiteral("page"), state.page}, {QStringLiteral("pageCount"), state.pageCount},
      {QStringLiteral("url"), QString::fromUtf8(url)}};
}

QVariantList SumiCanvas::linkOutline() const
{
  QVariantList entries;
  char title[1024];
  int level = 0, page = 0;
  for(int i = 0; m_ready && SumiHost::linkOutlineEntry(i, title, sizeof(title), &level, &page) >= 0; ++i)
    entries.append(QVariantMap{{QStringLiteral("title"), QString::fromUtf8(title)},
        {QStringLiteral("level"), level}, {QStringLiteral("page"), page}});
  return entries;
}

QStringList SumiCanvas::linkDocuments() const
{
  QStringList names;
  char name[1024];
  for(int i = 0; m_ready && SumiHost::linkDocument(i, name, sizeof(name)) >= 0; ++i)
    names.append(QString::fromUtf8(name));
  return names;
}

int SumiCanvas::linkSelectDocument(int idx)
{
  return m_ready ? afterCore(SumiHost::linkSelectDocument(idx)) : -1;
}

int SumiCanvas::linkAddDocument(const QUrl& file)
{
  if(!m_ready || !file.isLocalFile())
    return -1;
  return afterCore(SumiHost::linkAddDocument(file.toLocalFile().toUtf8().constData()));
}

bool SumiCanvas::acceptLink(const QColor& color, int type, int outlineIdx, int docIdx, int page, const QString& url)
{
  if(!m_ready)
    return true;
  return afterCore(SumiHost::acceptLink(color.rgba(), type, outlineIdx, docIdx, page, url.toUtf8().constData()));
}

void SumiCanvas::cancelLink()
{
  if(!m_ready)
    return;
  SumiHost::cancelLink();
  syncFromCore();
  requestFrame();
}

void SumiCanvas::cancelCrop()
{
  if(!m_ready)
    return;
  SumiHost::cancelCrop();
  syncFromCore();
  requestFrame();
}

// --- Scan Document (ScanDialog.qml, CameraDialog.qml)

static bool quadToArray(const QVariantList& quad, float* out)
{
  if(quad.size() != 4)
    return false;
  for(int i = 0; i < 4; ++i) {
    const QPointF corner = quad[i].toPointF();
    out[2 * i] = float(corner.x());
    out[2 * i + 1] = float(corner.y());
  }
  return true;
}

// a side's bend (or shift) for each of the four sides; anything else is straight (or centred)
static void bendsToArray(const QVariantList& edgeBend, float* out)
{
  for(int i = 0; i < 4; ++i)
    out[i] = i < edgeBend.size() ? edgeBend[i].toFloat() : 0;
}

QVariantMap SumiCanvas::scanState() const
{
  SumiHost::ScanState state;
  if(!m_ready || !SumiHost::scanState(&state))
    return {};
  QVariantList quad;
  for(int i = 0; i < 4; ++i)
    quad.append(QPointF(state.quad[2 * i], state.quad[2 * i + 1]));
  QVariantList edgeBend, edgeShift;
  for(int i = 0; i < 4; ++i) {
    edgeBend.append(qreal(state.edgeBend[i]));
    edgeShift.append(qreal(state.edgeShift[i]));
  }
  return {{QStringLiteral("edgeBend"), edgeBend}, {QStringLiteral("edgeShift"), edgeShift}, {QStringLiteral("step"), state.step}, {QStringLiteral("photoRevision"), int(state.photoRevision)},
      {QStringLiteral("photoWidth"), state.photoWidth}, {QStringLiteral("photoHeight"), state.photoHeight},
      {QStringLiteral("quad"), quad}, {QStringLiteral("filter"), state.filter},
      {QStringLiteral("paperPicked"), state.paperPicked},
      {QStringLiteral("paperColor"), QColor(qRound(state.paperRgb[0]), qRound(state.paperRgb[1]), qRound(state.paperRgb[2]))},
      {QStringLiteral("pendingCount"), state.pendingCount}, {QStringLiteral("editIndex"), state.editIndex},
      {QStringLiteral("quarterTurns"), state.quarterTurns}, {QStringLiteral("fromCamera"), state.fromCamera},
      {QStringLiteral("canReport"), state.canReport}, {QStringLiteral("reported"), state.reported},
      {QStringLiteral("asPage"), state.asPage}};
}

bool SumiCanvas::scanQuadValid(const QVariantList& quad) const
{
  float corners[8];
  return m_ready && quadToArray(quad, corners) && SumiHost::scanQuadValid(corners);
}

void SumiCanvas::scanSetQuad(const QVariantList& quad, const QVariantList& edgeBend, const QVariantList& edgeShift)
{
  float corners[8], bends[4], shifts[4];
  if(!coreAvailable() || !quadToArray(quad, corners))
    return;
  bendsToArray(edgeBend, bends);
  bendsToArray(edgeShift, shifts);
  SumiHost::scanSetQuad(corners, bends, shifts);
  syncFromCore();
}

QVariantList SumiCanvas::scanOutline(const QVariantList& quad, const QVariantList& edgeBend,
    const QVariantList& edgeShift) const
{
  static const int SAMPLES_PER_EDGE = 24;
  float corners[8], bends[4], shifts[4];
  if(!m_ready || !quadToArray(quad, corners))
    return {};
  bendsToArray(edgeBend, bends);
  bendsToArray(edgeShift, shifts);
  float outlineXY[2 * (4 * SAMPLES_PER_EDGE + 1)];
  const int count = SumiHost::scanOutline(corners, bends, shifts, SAMPLES_PER_EDGE, outlineXY,
      4 * SAMPLES_PER_EDGE + 1);
  QVariantList outline;
  for(int i = 0; i < count; ++i)
    outline.append(QPointF(outlineXY[2 * i], outlineXY[2 * i + 1]));
  return outline;
}

QVariantList SumiCanvas::scanEdgeHandles(const QVariantList& quad, const QVariantList& edgeBend,
    const QVariantList& edgeShift) const
{
  float corners[8], bends[4], shifts[4], handlesXY[8];
  if(!m_ready || !quadToArray(quad, corners))
    return {};
  bendsToArray(edgeBend, bends);
  bendsToArray(edgeShift, shifts);
  SumiHost::scanEdgeHandles(corners, bends, shifts, handlesXY);
  QVariantList handles;
  for(int i = 0; i < 4; ++i)
    handles.append(QPointF(handlesXY[2 * i], handlesXY[2 * i + 1]));
  return handles;
}

QVariant SumiCanvas::scanEdgeHandleFor(const QVariantList& quad, int edge, const QPointF& point) const
{
  float corners[8], bend = 0, shift = 0;
  if(!m_ready || !quadToArray(quad, corners)
      || !SumiHost::scanEdgeHandleFor(corners, edge, float(point.x()), float(point.y()), &bend, &shift))
    return QVariant();
  return QPointF(bend, shift);
}

void SumiCanvas::scanSetFilter(int filter)
{
  if(coreAvailable())
    afterCore((SumiHost::scanSetFilter(filter), 0));
}

QVariant SumiCanvas::scanSamplePaper(const QPointF& point) const
{
  float rgb[3];
  int radius = 0;
  if(!m_ready || !SumiHost::scanSamplePaper(float(point.x()), float(point.y()), rgb, &radius))
    return {};
  return QVariantMap{{QStringLiteral("color"), QColor(qRound(rgb[0]), qRound(rgb[1]), qRound(rgb[2]))},
      {QStringLiteral("radius"), radius}};
}

bool SumiCanvas::scanPickPaper(const QPointF& point)
{
  return coreAvailable() && afterCore(SumiHost::scanPickPaper(float(point.x()), float(point.y())));
}

void SumiCanvas::scanClearPaper()
{
  if(coreAvailable())
    afterCore((SumiHost::scanClearPaper(), 0));
}

static std::vector<int> scanIndices(const QVariantList& indices)
{
  std::vector<int> picked;
  for(const QVariant& index : indices)
    picked.push_back(index.toInt());
  return picked;
}

void SumiCanvas::scanRotate(const QVariantList& indices)
{
  if(!coreAvailable())
    return;
  const std::vector<int> picked = scanIndices(indices);
  afterCore((SumiHost::scanRotate(picked.data(), int(picked.size())), 0));
}

void SumiCanvas::scanReportDetectedBadly()
{
  if(!coreAvailable())
    return;
  const bool saved = SumiHost::scanReport();
  emit notice(saved ? tr("Saved for review") : tr("Could not save the report"));
  syncFromCore();
}

void SumiCanvas::scanBack()
{
  if(coreAvailable())
    afterCore((SumiHost::scanBack(), 0));
}

bool SumiCanvas::scanDone()
{
  return coreAvailable() ? afterCore(SumiHost::scanDone()) : false;
}

void SumiCanvas::scanRetake()
{
  if(coreAvailable())
    afterCore((SumiHost::scanRetake(), 0));
}

void SumiCanvas::scanAddMore()
{
  if(coreAvailable())
    afterCore((SumiHost::scanAddMore(), 0));
}

void SumiCanvas::scanEditPending(int index)
{
  if(coreAvailable())
    afterCore((SumiHost::scanEditPending(index), 0));
}

void SumiCanvas::scanDiscard(const QVariantList& indices)
{
  if(!coreAvailable())
    return;
  const std::vector<int> picked = scanIndices(indices);
  afterCore((SumiHost::scanDiscard(picked.data(), int(picked.size())), 0));
}

void SumiCanvas::scanCancel()
{
  if(m_ready)
    afterCore((SumiHost::scanCancel(), 0));
}

QVariantMap SumiCanvas::cameraState() const
{
  SumiHost::CameraState state;
  if(!m_ready || !SumiHost::cameraState(&state))
    return {};
  QStringList cameras;
  char text[1024];
  for(int i = 0; i < state.cameraCount; ++i) {
    SumiHost::cameraName(i, text, sizeof(text));
    cameras.append(QString::fromUtf8(text));
  }
  SumiHost::cameraMessage(text, sizeof(text));
  return {{QStringLiteral("cameras"), cameras}, {QStringLiteral("current"), state.current},
      {QStringLiteral("frameRevision"), int(state.frameRevision)},
      {QStringLiteral("frameWidth"), state.frameWidth}, {QStringLiteral("frameHeight"), state.frameHeight},
      {QStringLiteral("message"), QString::fromUtf8(text)}};
}

bool SumiCanvas::cameraPoll()
{
  return coreAvailable() && SumiHost::cameraPoll();
}

void SumiCanvas::cameraSelect(int index)
{
  if(coreAvailable())
    afterCore((SumiHost::cameraSelect(index), 0));
}

void SumiCanvas::cameraCapture()
{
  if(coreAvailable())
    afterCore((SumiHost::cameraCapture(), 0));
}

void SumiCanvas::cameraChooseFile()
{
  if(coreAvailable())
    afterCore((SumiHost::cameraChooseFile(), 0));
}

void SumiCanvas::cameraCancel()
{
  if(m_ready)
    afterCore((SumiHost::cameraCancel(), 0));
}

// --- Page Setup, Change Margin, Theme (PageSetupDialog.qml, MarginDialog.qml, ThemeDialog.qml)

void SumiCanvas::clearDialogRequest()
{
  if(!m_ready)
    return;
  SumiHost::clearDialogRequest();
  syncFromCore();
}

static unsigned int argbFromColor(const QVariant& value)
{
  const QColor color = value.value<QColor>();
  return color.isValid() ? color.rgba() : 0xFF000000u;
}

static QVariantMap setupToMap(const SumiHost::PageSetupState& setup)
{
  return QVariantMap{{"width", setup.width}, {"height", setup.height}, {"xRuling", setup.xRuling},
      {"yRuling", setup.yRuling}, {"marginLeft", setup.marginLeft}, {"dotRadius", setup.dotRadius},
      {"staff", setup.staff}, {"pageColor", colorFromArgb(setup.pageColor)},
      {"ruleColor", colorFromArgb(setup.ruleColor)}, {"customRuling", setup.customRuling},
      {"selectedPages", setup.selectedPages}, {"themeRuleColor", colorFromArgb(setup.themeRuleColor)},
      {"screenWidth", setup.screenWidth}, {"screenHeight", setup.screenHeight}};
}

static SumiHost::PageSetupState setupFromMap(const QVariantMap& map)
{
  SumiHost::PageSetupState setup = {};
  setup.width = map.value("width").toFloat();
  setup.height = map.value("height").toFloat();
  setup.xRuling = map.value("xRuling").toFloat();
  setup.yRuling = map.value("yRuling").toFloat();
  setup.marginLeft = map.value("marginLeft").toFloat();
  setup.dotRadius = map.value("dotRadius").toFloat();
  setup.staff = map.value("staff").toBool();
  setup.pageColor = argbFromColor(map.value("pageColor"));
  setup.ruleColor = argbFromColor(map.value("ruleColor"));
  return setup;
}

QVariantMap SumiCanvas::pageSetupState() const
{
  SumiHost::PageSetupState setup;
  if(!m_ready || !SumiHost::pageSetupState(&setup))
    return QVariantMap();
  return setupToMap(setup);
}

QVariantMap SumiCanvas::layoutSetupState(const QString& layout) const
{
  SumiHost::PageSetupState setup;
  if(!m_ready || !SumiHost::layoutSetupState(layout.toUtf8().constData(), &setup))
    return QVariantMap();
  return setupToMap(setup);
}

QVariantList SumiCanvas::pageSetupPresets(int which) const
{
  QVariantList result;
  if(!m_ready)
    return result;
  QByteArray buffer(8 * 1024, '\0');
  const int length = SumiHost::pageSetupPresets(which, buffer.data(), buffer.size());
  const QStringList lines = QString::fromUtf8(buffer.constData(), length).split('\n', Qt::SkipEmptyParts);
  for(const QString& line : lines) {
    const QStringList fields = line.split('\t');
    if(which == SumiHost::PRESETS_SIZES && fields.size() >= 3)
      result.append(QVariantMap{{"label", fields[0]}, {"width", fields[1].toDouble()}, {"height", fields[2].toDouble()}});
    else if(which == SumiHost::PRESETS_RULINGS && fields.size() >= 6)
      result.append(QVariantMap{{"label", fields[0]}, {"xRuling", fields[1].toDouble()},
          {"yRuling", fields[2].toDouble()}, {"marginLeft", fields[3].toDouble()},
          {"dotRadius", fields[4].toDouble()}, {"staff", fields[5] == "1"}});
  }
  return result;
}

QString SumiCanvas::pageSetupLayout(const QVariantMap& setup) const
{
  if(!m_ready)
    return QString();
  const SumiHost::PageSetupState state = setupFromMap(setup);
  char buffer[512];
  const int length = SumiHost::pageSetupLayout(&state, buffer, sizeof(buffer));
  return QString::fromUtf8(buffer, std::min(length, int(sizeof(buffer)) - 1));
}

bool SumiCanvas::pageSetupClips(const QVariantMap& setup, bool applyAll) const
{
  if(!m_ready)
    return false;
  const SumiHost::PageSetupState state = setupFromMap(setup);
  return SumiHost::pageSetupClips(&state, applyAll);
}

bool SumiCanvas::applyPageSetup(const QVariantMap& setup, bool applyAll, bool docDefault, bool globalDefault)
{
  if(!coreAvailable())
    return false;
  const SumiHost::PageSetupState state = setupFromMap(setup);
  return afterCore(SumiHost::applyPageSetup(&state, applyAll, docDefault, globalDefault));
}

bool SumiCanvas::saveEditedLayout(const QVariantMap& setup, int customIdx, bool remove)
{
  if(!coreAvailable())
    return false;
  const SumiHost::PageSetupState state = setupFromMap(setup);
  return afterCore(SumiHost::saveEditedLayout(&state, customIdx, remove));
}

QVariantMap SumiCanvas::marginState() const
{
  float lines = 0, maxLines = 0;
  if(!m_ready || !SumiHost::marginState(&lines, &maxLines))
    return QVariantMap();
  return QVariantMap{{"lines", lines}, {"maxLines", maxLines}};
}

bool SumiCanvas::applyMargin(qreal lines, bool snap)
{
  if(!coreAvailable())
    return false;
  return afterCore(SumiHost::applyMargin(float(lines), snap));
}

QVariantMap SumiCanvas::themeState() const
{
  SumiHost::ThemeState theme;
  if(!m_ready || !SumiHost::themeState(&theme))
    return QVariantMap();
  QStringList names;
  char name[256];
  for(int i = 0; i < theme.count; ++i) {
    SumiHost::themeName(i, name, sizeof(name));
    names.append(QString::fromUtf8(name));
  }
  return QVariantMap{{"names", names}, {"current", theme.current}, {"dark", theme.dark},
      {"offPalette", theme.offPalette}};
}

bool SumiCanvas::applyTheme(int index, bool dark, bool applyPages, bool restyle, bool offPalette)
{
  if(!coreAvailable())
    return false;
  return afterCore(SumiHost::applyTheme(index, dark, applyPages, restyle, offPalette));
}
