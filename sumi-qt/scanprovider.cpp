#include "scanprovider.h"
#include "qthost_api.h"

ScanProvider::ScanProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

static void copyScanImage(int width, int height, const unsigned char* rgba, void* context)
{
  // copied: the core replaces its images (a new photo, a re-render) while Qt may still hold this one
  *static_cast<QImage*>(context) = QImage(rgba, width, height, width * 4, QImage::Format_RGBA8888).copy();
}

QImage ScanProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
  const QStringList parts = id.split(QLatin1Char('/'));
  const QString kind = parts.value(0);
  QImage image;
  bool served = false;
  if(kind == QLatin1String("photo"))
    served = SumiHost::scanPhoto(copyScanImage, &image);
  else if(kind == QLatin1String("thumb"))
    served = SumiHost::scanThumbnail(parts.value(1).toInt(), copyScanImage, &image);
  else if(kind == QLatin1String("result"))
    served = SumiHost::scanResult(parts.value(1).toInt(), copyScanImage, &image);
  else if(kind == QLatin1String("camera"))
    served = SumiHost::cameraFrame(copyScanImage, &image);
  if(!served)
    return QImage();
  // the photo stays full size whatever the item asks: the corner editor maps its handles in photo pixels,
  //  and the magnifier shows it at more than screen resolution
  if(kind != QLatin1String("photo") && requestedSize.isValid() && !requestedSize.isEmpty()
      && (image.width() > requestedSize.width() || image.height() > requestedSize.height()))
    image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  if(size)
    *size = image.size();
  return image;
}
