#include "thumbnailprovider.h"
#include <QUrl>
#include "qthost_api.h"

ThumbnailProvider::ThumbnailProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

static void copyThumbnail(int width, int height, const unsigned char* rgba, void* context)
{
  // copied: the core's image is freed when documentThumbnail returns
  *static_cast<QImage*>(context) = QImage(rgba, width, height, width * 4, QImage::Format_RGBA8888).copy();
}

QImage ThumbnailProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
  const QString path = QUrl::fromPercentEncoding(id.section('?', 0, 0).toUtf8());
  QImage image;
  if(!SumiHost::documentThumbnail(path.toUtf8().constData(), copyThumbnail, &image))
    return QImage();
  if(size)
    *size = image.size();
  if(requestedSize.isValid() && !requestedSize.isEmpty())
    image = image.scaled(requestedSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
  return image;
}
