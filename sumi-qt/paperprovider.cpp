#include "paperprovider.h"
#include <QUrl>
#include "qthost_api.h"

PaperProvider::PaperProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

static void copyPreview(int width, int height, const unsigned char* rgba, void* context)
{
  // copied: the core's image is freed when renderPaperPreview returns
  *static_cast<QImage*>(context) = QImage(rgba, width, height, width * 4, QImage::Format_RGBA8888).copy();
}

QImage PaperProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
  const QStringList parts = id.section('?', 0, 0).split('/');
  if(parts.size() != 4)
    return QImage();
  const int kind = parts[0] == "tile" ? SumiHost::PREVIEW_TILE : SumiHost::PREVIEW_PAGE;
  const bool forActiveDoc = parts[1] == "doc";
  const QStringList box = parts[2].split('x');
  const float boxWidth = box.value(0).toFloat();
  const float boxHeight = box.value(1).toFloat();
  const QByteArray layout = QUrl::fromPercentEncoding(parts[3].toUtf8()).toUtf8();
  if(boxWidth <= 0 || boxHeight <= 0)
    return QImage();
  // the box in logical px, drawn at the device px the Image asked for (sourceSize)
  const float pxPerUnit = requestedSize.width() > 0 ? requestedSize.width() / boxWidth : 1;
  QImage image;
  if(!SumiHost::renderPaperPreview(layout.constData(), kind, forActiveDoc, boxWidth, boxHeight, pxPerUnit,
      copyPreview, &image))
    return QImage();
  if(size)
    *size = image.size();
  return image;
}
