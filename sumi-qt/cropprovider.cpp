#include "cropprovider.h"
#include "qthost_api.h"

CropProvider::CropProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

static void copyCropImage(int width, int height, const unsigned char* rgba, void* context)
{
  // copied: the core keeps its image, and may replace it (a layer change) while Qt still holds this one
  *static_cast<QImage*>(context) = QImage(rgba, width, height, width * 4, QImage::Format_RGBA8888).copy();
}

QImage CropProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
  Q_UNUSED(id);
  QImage image;
  if(!SumiHost::cropImage(copyCropImage, &image))
    return QImage();
  // always the full image: the dialog maps its handles in the image's own pixels, and Qt scales it on screen
  Q_UNUSED(requestedSize);
  if(size)
    *size = image.size();
  return image;
}
