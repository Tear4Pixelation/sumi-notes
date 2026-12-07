#pragma once

#include <QColor>
#include <QQuickItem>
#include <QTimer>
#include <QVariantList>

// The document canvas: the core's ScribbleArea drawn by its own nanovg painter into the window, under the
//  QML scene.  The item must fill the window (Application::hostRender draws the canvas window sized).
// Input: mouse and wheel arrive as item events; pen input is taken from the window before Qt Quick
//  delivers it (eventFilter), because an item only ever sees a tablet event as a synthesized mouse event,
//  which has no pressure.  A pen over a QML control is left to Qt, so the toolbar works with the pen.
class SumiCanvas : public QQuickItem
{
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
  Q_PROPERTY(int tool READ tool WRITE setTool NOTIFY toolChanged)
  Q_PROPERTY(QColor penColor READ penColor WRITE setPenColor NOTIFY penColorChanged)
  Q_PROPERTY(QVariantList swatches READ swatches NOTIFY swatchesChanged)  // QColor each, the pen toolbar's row

public:
  enum Tool { Pen = 0, Highlighter, Eraser, Select, Pan, Other };
  Q_ENUM(Tool)

  explicit SumiCanvas(QQuickItem* parent = nullptr);
  static void setCommandLine(int argc, char** argv);

  bool ready() const { return m_ready; }
  int tool() const { return m_tool; }
  void setTool(int tool);
  QColor penColor() const { return m_penColor; }
  void setPenColor(const QColor& color);
  QVariantList swatches() const { return m_swatches; }

  Q_INVOKABLE void undo();
  Q_INVOKABLE void redo();
  Q_INVOKABLE bool openDocument(const QString& path);

signals:
  void readyChanged();
  void toolChanged();
  void penColorChanged();
  void swatchesChanged();

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  bool eventFilter(QObject* watched, QEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

private:
  void renderCanvas();
  void shutdownCore();
  void pumpCore();
  void syncFromCore();
  bool canvasIsTopmostAt(const QPointF& scenePos) const;
  void requestFrame();

  QQuickWindow* m_window = nullptr;
  QTimer m_pumpTimer;
  bool m_ready = false;
  bool m_initFailed = false;
  bool m_penOnCanvas = false;  // a pen press went to the canvas: its moves and release follow it there
  int m_tool = Other;
  QColor m_penColor;
  QVariantList m_swatches;
};
