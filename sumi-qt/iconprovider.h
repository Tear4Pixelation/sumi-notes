#pragma once

#include <QQuickImageProvider>

// image://icon/<name>?<color> - an app icon from scribbleres/icons rendered in a theme color.  The app's
//  SVGs take their color from CSS (currentColor or an inherited fill), which Qt's SVG renderer does not
//  apply, so the color is written into the document before it is rendered.
class IconProvider : public QQuickImageProvider
{
public:
  IconProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
