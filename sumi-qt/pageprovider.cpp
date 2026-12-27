#include "pageprovider.h"
#include "qthost_api.h"

#include <QElapsedTimer>
#include <cstdio>

// about the ugui Pages view's 8 MB of PNG bytes, as decoded pixels: a few hundred thumbnails of a sidebar cell
static constexpr qint64 maxCacheBytes = 48 * 1024 * 1024;

QHash<QString, QImage> PageProvider::s_images;
QList<QString> PageProvider::s_recentlyUsed;
QHash<unsigned int, QString> PageProvider::s_keyByUid;
qint64 PageProvider::s_bytes = 0;

PageProvider::PageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QString PageProvider::cacheKey(unsigned int uid, unsigned int revision, int widthPx)
{
  return QStringLiteral("%1/%2/%3").arg(uid).arg(revision).arg(widthPx);
}

bool PageProvider::isCached(unsigned int uid, unsigned int revision, int widthPx)
{
  return s_images.contains(cacheKey(uid, revision, widthPx));
}

void PageProvider::touch(const QString& key)
{
  s_recentlyUsed.removeOne(key);
  s_recentlyUsed.append(key);
}

void PageProvider::insert(unsigned int uid, unsigned int revision, int widthPx, const QImage& image)
{
  // a page keeps one version: the one drawn last
  const QString oldKey = s_keyByUid.value(uid);
  if(!oldKey.isEmpty()) {
    s_bytes -= s_images.value(oldKey).sizeInBytes();
    s_images.remove(oldKey);
    s_recentlyUsed.removeOne(oldKey);
  }
  const QString key = cacheKey(uid, revision, widthPx);
  s_images.insert(key, image);
  s_keyByUid.insert(uid, key);
  s_recentlyUsed.append(key);
  s_bytes += image.sizeInBytes();
  while(s_bytes > maxCacheBytes && s_recentlyUsed.size() > 1) {
    const QString evicted = s_recentlyUsed.takeFirst();
    s_bytes -= s_images.value(evicted).sizeInBytes();
    s_images.remove(evicted);
    s_keyByUid.remove(evicted.section('/', 0, 0).toUInt());
  }
}

static void copyThumbnail(int width, int height, const unsigned char* rgba, void* context)
{
  // copied: the core's image is freed when renderPageThumbnail returns
  *static_cast<QImage*>(context) = QImage(rgba, width, height, width * 4, QImage::Format_RGBA8888).copy();
}

QImage PageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
  bool parsed = false;
  const unsigned int uid = id.section('?', 0, 0).toUInt(&parsed);
  const unsigned int revision = id.section('?', 1, 1).toUInt();
  const int widthPx = requestedSize.width();
  if(!parsed || widthPx <= 0)
    return QImage();
  const QString key = cacheKey(uid, revision, widthPx);
  QImage image = s_images.value(key);
  if(!image.isNull())
    touch(key);
  else {
    static const bool logTimes = qEnvironmentVariableIntValue("SUMI_FRAME_STATS") > 0;
    QElapsedTimer renderTimer;
    renderTimer.start();
    if(!SumiHost::renderPageThumbnail(uid, widthPx, copyThumbnail, &image))
      return QImage();
    if(logTimes)
      std::fprintf(stderr, "QTSIDEBAR thumbnail %u %.1f ms\n", uid, renderTimer.nsecsElapsed()/1e6);
    insert(uid, revision, widthPx, image);
  }
  if(size)
    *size = image.size();
  return image;
}
