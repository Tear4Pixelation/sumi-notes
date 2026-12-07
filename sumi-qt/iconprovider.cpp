#include "iconprovider.h"

#include <QFile>
#include <QPainter>
#include <QSvgRenderer>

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

  QFile file(QStringLiteral(SUMI_ICON_DIR "/") + name + QStringLiteral(".svg"));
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
