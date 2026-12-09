#include "sumipane.h"

#include "sumicanvas.h"
#include "qthost_api.h"
#include <QQuickWindow>
#include <QPainter>
#include <QPixmap>
#include <QMouseEvent>
#include <cmath>
#include <QHoverEvent>
#include <QWheelEvent>

SumiPane::SumiPane(QQuickItem* parent) : QQuickItem(parent)
{
  setAcceptedMouseButtons(Qt::AllButtons);
  // hover moves tags riding on the pointer (SumiCanvas::paneHover); nothing else is sent
  setAcceptHoverEvents(true);
  // drawn by the core under the scene graph (SumiCanvas::renderCanvas), not by a scene graph node
  setFlag(ItemHasContents, false);
}

SumiPane::~SumiPane()
{
  if(m_canvas)
    m_canvas->unregisterPane(this);
}

void SumiPane::setCanvas(SumiCanvas* canvas)
{
  if(canvas == m_canvas)
    return;
  if(m_canvas)
    m_canvas->unregisterPane(this);
  m_canvas = canvas;
  if(m_canvas)
    m_canvas->registerPane(this);
  emit canvasChanged();
}

void SumiPane::setPane(int pane)
{
  if(pane == m_pane)
    return;
  m_pane = pane;
  if(m_canvas)
    m_canvas->paneGeometryChanged();
  emit paneChanged();
}

void SumiPane::scrollTo(qreal position)
{
  if(m_canvas)
    m_canvas->paneScrollTo(this, position);
}

void SumiPane::pollCore()
{
  float position = -1, extent = 1, radius = 0;
  int kind = SumiHost::CURSOR_ARROW;
  if(!SumiHost::paneScroll(m_pane, &position, &extent))
    position = -1;
  else
    kind = SumiHost::paneCursor(m_pane, &radius);
  const bool changed = !qFuzzyCompare(1 + qreal(position), 1 + m_polledPosition)
      || !qFuzzyCompare(1 + qreal(extent), 1 + m_polledExtent) || kind != m_polledCursor || radius != m_polledCursorRadius;
  m_polledPosition = position;
  m_polledExtent = extent;
  m_polledCursor = kind;
  m_polledCursorRadius = radius;
  if(changed && !m_applyQueued) {
    m_applyQueued = true;
    QMetaObject::invokeMethod(this, &SumiPane::applyPolled, Qt::QueuedConnection);
  }
}

// The cursors ugui makes with SDL_CreateColorCursor (ScribbleArea's constructor): the pen's black dot with a
//  white ring, the eraser's white disc with a black ring, both radius px across; the pan cursor is SDL's hand
static QCursor makeRoundCursor(bool pen, float radius, qreal ratio)
{
  const qreal size = 2*radius + 3.5;
  QPixmap pixmap(QSize(int(std::ceil(size*ratio)), int(std::ceil(size*ratio))));
  pixmap.setDevicePixelRatio(ratio);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(QPen(pen ? Qt::white : Qt::black, 1));
  painter.setBrush(pen ? Qt::black : Qt::white);
  const qreal center = radius + 1.5;
  painter.drawEllipse(QPointF(center, center), pen ? radius + 0.5 : radius, pen ? radius + 0.5 : radius);
  painter.end();
  return QCursor(pixmap, int(center), int(center));
}

void SumiPane::applyPolled()
{
  m_applyQueued = false;
  if(!qFuzzyCompare(1 + m_scrollPosition, 1 + m_polledPosition) || !qFuzzyCompare(1 + m_scrollExtent, 1 + m_polledExtent)) {
    m_scrollPosition = m_polledPosition;
    m_scrollExtent = m_polledExtent;
    emit scrollChanged();
  }
  if(m_polledCursor == m_appliedCursor && m_polledCursorRadius == m_appliedCursorRadius)
    return;
  m_appliedCursor = m_polledCursor;
  m_appliedCursorRadius = m_polledCursorRadius;
  switch(m_appliedCursor) {
  case SumiHost::CURSOR_NONE: setCursor(Qt::BlankCursor); break;
  case SumiHost::CURSOR_PAN: setCursor(Qt::PointingHandCursor); break;
  case SumiHost::CURSOR_PEN:
  case SumiHost::CURSOR_ERASER:
    setCursor(makeRoundCursor(m_appliedCursor == SumiHost::CURSOR_PEN, m_appliedCursorRadius,
        window() ? window()->effectiveDevicePixelRatio() : 1));
    break;
  default: unsetCursor(); break;
  }
}

void SumiPane::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
  QQuickItem::geometryChange(newGeometry, oldGeometry);
  if(m_canvas)
    m_canvas->paneGeometryChanged();
}

// A mouse event Qt made from a touch point (a finger of a gesture SumiCanvas left to Qt, as one that began on
//  a toolbar) must not draw: fingers reach the core only through SumiCanvas::touchInput
static bool fromTouch(const QMouseEvent* event)
{
  const QPointingDevice* device = event->pointingDevice();
  return device && device->type() == QInputDevice::DeviceType::TouchScreen;
}

// A mouse event Qt made from a tablet event the window filter left to it.  Only on iOS, where the platform
//  plugin turns off its own mouse synthesis for the Pencil (qiosintegration.mm: setPlatformSynthesizesMouse(false))
//  and so every such event comes from QGuiApplicationPrivate::processTabletEvent, for an unaccepted tablet
//  event only.  Desktop platforms send their own mouse events beside the tablet's, which stay mouse input.
static bool fromStylus(const QMouseEvent* event)
{
#ifdef Q_OS_IOS
  const QPointingDevice* device = event->pointingDevice();
  if(!device)
    return false;
  const QPointingDevice::PointerType pointerType = device->pointerType();
  return device->type() == QInputDevice::DeviceType::Stylus || pointerType == QPointingDevice::PointerType::Pen
      || pointerType == QPointingDevice::PointerType::Eraser;
#else
  Q_UNUSED(event);
  return false;
#endif
}

void SumiPane::mousePressEvent(QMouseEvent* event)
{
  bool taken = false;
  QString path;
  if(!m_canvas)
    path = QStringLiteral("ignored (no canvas)");
  else if(fromStylus(event)) {
    taken = m_canvas->paneStylusMouse(this, event, SumiCanvas::PanePress);
    path = taken ? QStringLiteral("pen (from Qt's mouse)") : QStringLiteral("ignored (core busy)");
  }
  else if(fromTouch(event))
    path = QStringLiteral("ignored (a finger Qt kept)");
  else {
    taken = m_canvas->paneMouse(this, event, SumiCanvas::PanePress);
    path = taken ? QStringLiteral("mouse") : QStringLiteral("ignored (core busy)");
  }
  if(m_canvas && m_canvas->inputDiagnostics())
    m_canvas->logInput(QStringLiteral("  pane %1 press -> %2").arg(m_pane).arg(path));
  if(taken)
    event->accept();
  else
    event->ignore();
}

void SumiPane::mouseMoveEvent(QMouseEvent* event)
{
  if(!m_canvas)
    return;
  if(fromStylus(event))
    m_canvas->paneStylusMouse(this, event, SumiCanvas::PaneMove);
  else
    m_canvas->paneMouse(this, event, SumiCanvas::PaneMove);
}

void SumiPane::mouseReleaseEvent(QMouseEvent* event)
{
  if(!m_canvas)
    return;
  if(fromStylus(event))
    m_canvas->paneStylusMouse(this, event, SumiCanvas::PaneRelease);
  else
    m_canvas->paneMouse(this, event, SumiCanvas::PaneRelease);
}

// the core sets its cursor on the pointer's motion (ScribbleArea::doMotionEvent), so one move on entering a pane
//  (its frame then reads the cursor); all later hover stays out (paneHover)
void SumiPane::hoverEnterEvent(QHoverEvent* event)
{
  if(m_canvas)
    m_canvas->paneHoverEnter(this, event->position());
}

void SumiPane::hoverMoveEvent(QHoverEvent* event)
{
  if(!m_canvas || !m_canvas->paneHover(this, event->position()))
    event->ignore();
}

void SumiPane::wheelEvent(QWheelEvent* event)
{
  if(m_canvas && m_canvas->paneWheel(this, event))
    event->accept();
  else
    event->ignore();
}
