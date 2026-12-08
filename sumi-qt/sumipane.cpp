#include "sumipane.h"

#include "sumicanvas.h"
#include <QMouseEvent>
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

void SumiPane::mousePressEvent(QMouseEvent* event)
{
  if(fromTouch(event) || !m_canvas || !m_canvas->paneMouse(this, event, SumiCanvas::PanePress))
    event->ignore();
  else
    event->accept();
}

void SumiPane::mouseMoveEvent(QMouseEvent* event)
{
  if(m_canvas)
    m_canvas->paneMouse(this, event, SumiCanvas::PaneMove);
}

void SumiPane::mouseReleaseEvent(QMouseEvent* event)
{
  if(m_canvas)
    m_canvas->paneMouse(this, event, SumiCanvas::PaneRelease);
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
