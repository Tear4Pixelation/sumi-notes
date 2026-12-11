#pragma once

#include <QQuickImageProvider>

// image://scan/... - Scan Document's images (ScanDialog.qml, CameraDialog.qml), as the core's scan and camera
//  sessions hand them over (qthost_api.h "document scanning"):
//   photo/<photoRevision>          the photo whose corners are being placed, full size
//   thumb/<index>/<scanRevision>   a pending page's thumbnail (the revision only defeats Qt's cache)
//   result/<index>/<scanRevision>  a pending page's finished result, scaled to the item (the preview after Done)
//   camera/<frameRevision>         the newest camera frame
// Every id carries a revision that changes with the image, so Qt's cache never serves an old one.
// Synchronous, on the GUI thread, like CropProvider: the core is single threaded.
class ScanProvider : public QQuickImageProvider
{
public:
  ScanProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
