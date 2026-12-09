#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#ifdef Q_OS_UNIX
#include <QSocketNotifier>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "iconprovider.h"
#include "thumbnailprovider.h"
#include "paperprovider.h"
#include "cropprovider.h"
#include "scanprovider.h"
#include "pageprovider.h"
#include "sumicanvas.h"
#include "touchtest.h"

#ifdef Q_OS_UNIX
// SIGTERM and SIGINT quit like closing the window, so the core saves (SumiCanvas::shutdownCore).  A signal
//  handler may only write to a pipe; the notifier on the other end quits from the event loop.  The core
//  asks SDL for no signal handlers of its own (Application::hostInit), or SDL turned these into an
//  SDL_QUIT event nobody reads and the app ignored them
static int quitSignalPipe[2] = {-1, -1};

static void onQuitSignal(int)
{
  const char byte = 1;
  [[maybe_unused]] ssize_t written = ::write(quitSignalPipe[0], &byte, 1);
}

static void quitOnSignals(QGuiApplication& app)
{
  if(::socketpair(AF_UNIX, SOCK_STREAM, 0, quitSignalPipe) != 0)
    return;
  QSocketNotifier* notifier = new QSocketNotifier(quitSignalPipe[1], QSocketNotifier::Read, &app);
  QObject::connect(notifier, &QSocketNotifier::activated, &app, [notifier](){
    notifier->setEnabled(false);
    char byte;
    [[maybe_unused]] ssize_t bytesRead = ::read(quitSignalPipe[1], &byte, 1);
    // exit(), not quit(): Qt 6's quit() first closes the windows, and the window's onClosing asks the core
    //  (Main.qml, requestQuit) - an untitled document then put up Save/Discard/Cancel and the app ignored
    //  the signal.  exit() ends the loop without asking; shutdownCore() then saves everything
    QCoreApplication::exit(0);
  });
  struct sigaction action = {};
  action.sa_handler = onQuitSignal;
  sigemptyset(&action.sa_mask);
  action.sa_flags = SA_RESTART;
  sigaction(SIGTERM, &action, nullptr);
  sigaction(SIGINT, &action, nullptr);
}
#endif

int main(int argc, char* argv[])
{
  // The core is single threaded: its input, timers and drawing all run on one thread.  The basic render
  //  loop renders on the GUI thread, so SumiCanvas can call into the core from its render hook too.
  qputenv("QSG_RENDER_LOOP", "basic");
  // nanovg's GL backend draws the canvas into Qt's framebuffer, so Qt Quick must render with OpenGL
  QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
  QSurfaceFormat format = QSurfaceFormat::defaultFormat();
#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
  // Qt Quick's default there is Metal (iOS) / Vulkan-or-GLES; the core's nanovg GLES 3 backend needs a GLES 3
  //  context (the core is built with NANOVG_GLES3_IMPLEMENTATION on mobile, application.cpp)
  format.setRenderableType(QSurfaceFormat::OpenGLES);
  format.setVersion(3, 0);
#else
  format.setRenderableType(QSurfaceFormat::OpenGL);
  format.setVersion(3, 3);  // nanovg's gl3 backend
  format.setProfile(QSurfaceFormat::CoreProfile);
#endif
  QSurfaceFormat::setDefaultFormat(format);

  QGuiApplication app(argc, argv);
  app.setApplicationName("Sumi");
  // the desktop entry (sumi-qt/linux/install.sh): Wayland groups the window under its icon by this name
  app.setDesktopFileName("SumiQt");
#ifdef Q_OS_UNIX
  quitOnSignals(app);
#endif
  SumiCanvas::setCommandLine(argc, argv);
  // the UI font, from the source tree like the icons (Tokens.fontFamily; the app bundle on iOS)
  QFontDatabase::addApplicationFont(sumiResourcePath(QStringLiteral("fonts/Satoshi-Medium.otf")));
  // the icons: Material Symbols Rounded, cut down to the glyphs the UI uses (tools/make-symbols.py)
  QFontDatabase::addApplicationFont(sumiResourcePath(QStringLiteral("qtfonts/MaterialSymbolsSumi.ttf")));
  // variable Satoshi (wght 300-900) for titles, which want a weight between the static Medium and Bold
  QFontDatabase::addApplicationFont(sumiResourcePath(QStringLiteral("qtfonts/Satoshi-Variable.ttf")));

  QQmlApplicationEngine engine;
  engine.addImageProvider("icon", new IconProvider());
  engine.addImageProvider("thumb", new ThumbnailProvider());
  engine.addImageProvider("paper", new PaperProvider());
  engine.addImageProvider("crop", new CropProvider());
  engine.addImageProvider("scan", new ScanProvider());
  engine.addImageProvider("page", new PageProvider());
  QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
      [](){ QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("Sumi", "Main");
#if SUMI_TOUCHTEST
  TouchTest::startFromEnvironment(&app);
#endif
  return app.exec();
}
