#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QQuickImageProvider>

// image://page/<uid>?<revision> - a page of the active document as the sidebar's Pages view shows it, drawn
//  by the core (ScribbleDoc::renderPageThumbnail, what the ugui Pages view draws) at the Image's sourceSize
//  width (docs/agent/qt-spike.md "Pages view").  uid and revision are Page::uid / Page::revision: a drawn-on
//  page has a new revision and so a new URL, a moved page is a clone with a new uid.
// Lazy: Qt asks only for the delegates a GridView has made (what is on screen and its cache buffer), and
//  PagesView hands those out one per event loop turn.  Cached here by uid, revision and width, so scrolling
//  back or reopening the view does not draw again; a newer revision of a page replaces the older one, and
//  the least recently used go past a byte cap.  Synchronous, on the GUI thread: the core is single threaded.
class PageProvider : public QQuickImageProvider
{
public:
  PageProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
  // whether a thumbnail is ready without drawing, so a delegate made again shows it at once
  static bool isCached(unsigned int uid, unsigned int revision, int widthPx);

private:
  static QString cacheKey(unsigned int uid, unsigned int revision, int widthPx);
  static void insert(unsigned int uid, unsigned int revision, int widthPx, const QImage& image);
  static void touch(const QString& key);

  static QHash<QString, QImage> s_images;
  static QList<QString> s_recentlyUsed;          // least recently used first
  static QHash<unsigned int, QString> s_keyByUid;  // the one cached version of each page
  static qint64 s_bytes;
};
