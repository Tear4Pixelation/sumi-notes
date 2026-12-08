#pragma once

#include <QQuickImageProvider>

// image://paper/<kind>/<colors>/<width>x<height>/<layout>?<revision> - a paper layout's preview, drawn by
//  the core's own preview renderer (AddPageMenu's rulingSVG, what the ugui chooser tiles show), so it matches
//  the pages it adds (docs/agent/qt-spike.md "Paper previews").
//  kind: "tile" (the whole page, then a window onto the ruling at 1:1) or "page" (the whole page fitted).
//  colors: "doc" (the active document's paper and rules, through night mode's map) or "app" (the app config's,
//  for a notebook not made yet).  width x height: the box in logical px; the image is requestedSize device px.
//  layout: the core's layout string (percent-encoded).  revision: SumiCanvas::paperRevision(), only there so a
//  theme, zoom or night mode change gets a new URL instead of Qt's cached image.
// Synchronous, on the GUI thread: the core is single threaded.
class PaperProvider : public QQuickImageProvider
{
public:
  PaperProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
