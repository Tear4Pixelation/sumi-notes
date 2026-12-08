#pragma once

#include <QQuickImageProvider>

// image://thumb/<path>?<mtime> - a document's saved thumbnail (the page it was left at, 240 x 339), read
//  from the file by the core (ScribbleDoc::extractThumbnail).  The mtime is only there so a document saved
//  since gets a new URL, and so is not shown from Qt's cache.  Called on the GUI thread (the home screen's
//  images are not asynchronous): the core is single threaded.
class ThumbnailProvider : public QQuickImageProvider
{
public:
  ThumbnailProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
