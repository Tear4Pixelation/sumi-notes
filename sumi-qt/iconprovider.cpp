#include "iconprovider.h"

#include <QCoreApplication>
#include <QFile>
#include <QPainter>
#include <QSvgRenderer>

QString sumiResourcePath(const QString& relative)
{
#if SUMI_BUNDLED_RESOURCES
  // iOS: copied into the app bundle (sumi-qt/ios/ios.cmake), which is the executable's own directory.  The
  //  scribbleres fonts sit at the bundle's top, where the core looks for them (appDir, as in the ugui app)
  const QString bundleDir = QCoreApplication::applicationDirPath() + QLatin1Char('/');
  if(relative.startsWith(QLatin1String("fonts/")))
    return bundleDir + relative.mid(6);
  return bundleDir + relative;
#else
  // desktop builds read the source tree for now (a real build embeds them): icons/ and fonts/ from
  //  scribbleres, qtfonts/ is sumi-qt/fonts
  const QString prefixes[3] = {QStringLiteral("icons/"), QStringLiteral("fonts/"), QStringLiteral("qtfonts/")};
  const QString dirs[3] = {QStringLiteral(SUMI_ICON_DIR "/"), QStringLiteral(SUMI_FONT_DIR "/"),
      QStringLiteral(SUMI_QT_FONT_DIR "/")};
  for(int i = 0; i < 3; ++i) {
    if(relative.startsWith(prefixes[i]))
      return dirs[i] + relative.mid(prefixes[i].size());
  }
  return relative;
#endif
}

IconProvider::IconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage IconProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
  const int separator = id.indexOf('?');
  const QString name = separator < 0 ? id : id.left(separator);
  // the color comes without its '#' (it would start the URL's fragment)
  const QString color = separator < 0 ? QStringLiteral("#000000") : QStringLiteral("#") + id.mid(separator + 1);
  const QSize imageSize = requestedSize.isValid() ? requestedSize : QSize(48, 48);
  if(size)
    *size = imageSize;

  QFile file(sumiResourcePath(QStringLiteral("icons/")) + name + QStringLiteral(".svg"));
  QImage image(imageSize, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);
  if(!file.open(QIODevice::ReadOnly))
    return image;
  QByteArray svg = file.readAll();
  const QByteArray colorBytes = color.toLatin1();
  svg.replace("currentColor", colorBytes);
  // an icon with no fill of its own is filled with the root's inherited fill (black by default)
  svg.replace("<svg ", "<svg fill=\"" + colorBytes + "\" color=\"" + colorBytes + "\" ");

  QSvgRenderer renderer(svg);
  QPainter painter(&image);
  renderer.render(&painter);
  return image;
}
