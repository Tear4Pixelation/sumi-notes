#pragma once

#include <QQuickImageProvider>

// image://crop/<revision> - the crop dialog's image (CropDialog.qml): the screenshot the core rendered, or
//  the original pixels of the image being edited, as SumiHost::cropImage hands them over.  The revision
//  (SumiCanvas::cropRevision) changes with every new image, so Qt's cache never serves an old one.
// Synchronous, on the GUI thread, like PaperProvider: the core is single threaded.
class CropProvider : public QQuickImageProvider
{
public:
  CropProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
