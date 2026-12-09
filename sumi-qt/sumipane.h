#pragma once

#include <QCursor>
#include <QPointer>
#include <QQuickItem>

class SumiCanvas;

// One half of the editor's canvas: the place one core ScribbleArea (scribbleAreas[pane]) is drawn and takes
//  its input (docs/agent/qt-spike.md "Split view").  Unsplit only pane 0 shows; split, pane 1 is the second
//  ScribbleArea.  The SumiCanvas it names starts the core and draws every pane in one go before Qt Quick
//  draws its items, each into this item's place; this item forwards its mouse, hover and wheel events to the
//  core with its pane index and positions relative to itself.  A press makes the pane the active one.
class SumiPane : public QQuickItem
{
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(SumiCanvas* canvas READ canvas WRITE setCanvas NOTIFY canvasChanged)
  Q_PROPERTY(int pane READ pane WRITE setPane NOTIFY paneChanged)
  // the canvas scroller (ScrollerOverlay.qml): the vertical scroll position, 0 at the top of the content, 1 at
  //  the bottom, -1 when it fits; and the viewport's share of the scrollable height
  Q_PROPERTY(qreal scrollPosition READ scrollPosition NOTIFY scrollChanged)
  Q_PROPERTY(qreal scrollExtent READ scrollExtent NOTIFY scrollChanged)

public:
  explicit SumiPane(QQuickItem* parent = nullptr);
  ~SumiPane() override;

  SumiCanvas* canvas() const { return m_canvas; }
  void setCanvas(SumiCanvas* canvas);
  int pane() const { return m_pane; }
  void setPane(int pane);
  qreal scrollPosition() const { return m_scrollPosition; }
  qreal scrollExtent() const { return m_scrollExtent; }
  // the scroller was dragged to `position` (0..1)
  Q_INVOKABLE void scrollTo(qreal position);
  // After a frame (SumiCanvas::renderCanvas): reads the scroll position and the cursor the core wants over
  //  this pane, and applies what changed from the event loop
  void pollCore();

signals:
  void scrollChanged();
  void canvasChanged();
  void paneChanged();

protected:
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void hoverEnterEvent(QHoverEvent* event) override;
  void hoverMoveEvent(QHoverEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

private:
  QPointer<SumiCanvas> m_canvas;
  int m_pane = 0;
  qreal m_scrollPosition = -1;
  qreal m_scrollExtent = 1;
  // what the last poll read; applied (signals, setCursor) from the event loop, not from inside the frame
  qreal m_polledPosition = -1;
  qreal m_polledExtent = 1;
  int m_polledCursor = 0;
  float m_polledCursorRadius = 0;
  int m_appliedCursor = -1;
  float m_appliedCursorRadius = 0;
  bool m_applyQueued = false;
  void applyPolled();
};
