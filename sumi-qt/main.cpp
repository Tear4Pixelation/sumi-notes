#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include "iconprovider.h"
#include "thumbnailprovider.h"
#include "paperprovider.h"
#include "sumicanvas.h"

int main(int argc, char* argv[])
{
  // The core is single threaded: its input, timers and drawing all run on one thread.  The basic render
  //  loop renders on the GUI thread, so SumiCanvas can call into the core from its render hook too.
  qputenv("QSG_RENDER_LOOP", "basic");
  // nanovg's GL backend draws the canvas into Qt's framebuffer, so Qt Quick must render with OpenGL
  QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
  QSurfaceFormat format = QSurfaceFormat::defaultFormat();
  format.setRenderableType(QSurfaceFormat::OpenGL);
  format.setVersion(3, 3);  // nanovg's gl3 backend
  format.setProfile(QSurfaceFormat::CoreProfile);
  QSurfaceFormat::setDefaultFormat(format);

  QGuiApplication app(argc, argv);
  app.setApplicationName("Sumi");
  SumiCanvas::setCommandLine(argc, argv);
  // the UI font, from the source tree like the icons (Tokens.fontFamily)
  QFontDatabase::addApplicationFont(QStringLiteral(SUMI_FONT_DIR "/Satoshi-Medium.otf"));
  // the icons: Material Symbols Rounded, cut down to the glyphs the UI uses (tools/make-symbols.py)
  QFontDatabase::addApplicationFont(QStringLiteral(SUMI_SYMBOL_FONT));
  // variable Satoshi (wght 300-900) for titles, which want a weight between the static Medium and Bold
  QFontDatabase::addApplicationFont(QStringLiteral(SUMI_TITLE_FONT));

  QQmlApplicationEngine engine;
  engine.addImageProvider("icon", new IconProvider());
  engine.addImageProvider("thumb", new ThumbnailProvider());
  engine.addImageProvider("paper", new PaperProvider());
  QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
      [](){ QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("Sumi", "Main");
  return app.exec();
}
