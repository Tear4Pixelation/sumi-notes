#pragma once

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

public:
  explicit SumiPane(QQuickItem* parent = nullptr);
  ~SumiPane() override;

  SumiCanvas* canvas() const { return m_canvas; }
  void setCanvas(SumiCanvas* canvas);
  int pane() const { return m_pane; }
  void setPane(int pane);

signals:
  void canvasChanged();
  void paneChanged();

protected:
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void hoverMoveEvent(QHoverEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

private:
  QPointer<SumiCanvas> m_canvas;
  int m_pane = 0;
};
