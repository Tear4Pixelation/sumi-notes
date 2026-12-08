#include "paperprovider.h"
#include <QUrl>
#include "qthost_api.h"

PaperProvider::PaperProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

static void copyPreview(int width, int height, const unsigned char* rgba, void* context)
{
  // copied: the core's image is freed when renderPaperPreview returns
  *static_cast<QImage*>(context) = QImage(rgba, width, height, width * 4, QImage::Format_RGBA8888).copy();
}

// image://paper/<tile|page|lens>/<doc|app>/<w>x<h>/<layout>[/<pageArgb>-<ruleArgb>]?<revision>: a layout's preview;
//  the optional colors (8 hex digits each) replace the theme's (Page Setup, Change Margin).
// image://paper/theme/<index>/<0|1 dark>/<w>x<h>: a theme's gallery tile (ThemeDialog.qml)
QImage PaperProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
  const QStringList parts = id.section('?', 0, 0).split('/');
  if(parts.size() < 4)
    return QImage();
  const QStringList box = parts[parts[0] == "theme" ? 3 : 2].split('x');
  const float boxWidth = box.value(0).toFloat();
  const float boxHeight = box.value(1).toFloat();
  if(boxWidth <= 0 || boxHeight <= 0)
    return QImage();
  // the box in logical px, drawn at the device px the Image asked for (sourceSize)
  const float pxPerUnit = requestedSize.width() > 0 ? requestedSize.width() / boxWidth : 1;
  QImage image;
  if(parts[0] == "theme") {
    if(!SumiHost::renderThemePreview(parts[1].toInt(), parts[2] == "1", boxWidth, boxHeight, pxPerUnit,
        copyPreview, &image))
      return QImage();
  }
  else {
    const int kind = parts[0] == "tile" ? SumiHost::PREVIEW_TILE
        : parts[0] == "lens" ? SumiHost::PREVIEW_LENS : SumiHost::PREVIEW_PAGE;
    const bool forActiveDoc = parts[1] == "doc";
    const QByteArray layout = QUrl::fromPercentEncoding(parts[3].toUtf8()).toUtf8();
    const QStringList colors = parts.value(4).split('-');
    const unsigned int pageArgb = colors.value(0).toUInt(nullptr, 16);
    const unsigned int ruleArgb = colors.value(1).toUInt(nullptr, 16);
    if(!SumiHost::renderPaperPreview(layout.constData(), kind, forActiveDoc, boxWidth, boxHeight, pxPerUnit,
        copyPreview, &image, pageArgb, ruleArgb))
      return QImage();
  }
  if(size)
    *size = image.size();
  return image;
}
