#include "sumicanvas.h"

#include <algorithm>
#include <QOpenGLContext>
#include <QQuickWindow>
#include <QScreen>
#include <QTabletEvent>
#include "qthost_api.h"

static int commandLineArgc = 0;
static char** commandLineArgv = nullptr;

static void* resolveGlFunction(const char* name)
{
  QOpenGLContext* context = QOpenGLContext::currentContext();
  return context ? reinterpret_cast<void*>(context->getProcAddress(name)) : nullptr;
}

// SDL's button masks, which the core reads (ScribbleInput::sdlEvent)
static unsigned int buttonMask(Qt::MouseButtons buttons)
{
  unsigned int mask = 0;
  if(buttons & Qt::LeftButton) mask |= SumiHost::BUTTON_LEFT;
  if(buttons & Qt::MiddleButton) mask |= SumiHost::BUTTON_MIDDLE;
  if(buttons & Qt::RightButton) mask |= SumiHost::BUTTON_RIGHT;
  return mask;
}

static QColor colorFromArgb(unsigned int argb)
{
  return QColor::fromRgba(argb);
}

SumiCanvas::SumiCanvas(QQuickItem* parent) : QQuickItem(parent)
{
  setAcceptedMouseButtons(Qt::AllButtons);
  // the canvas is drawn by the core under the scene graph, not by a scene graph node
  setFlag(ItemHasContents, false);
  // SDL's queue carries the core's timers (long press, kinetic scroll, hold to snap) and wakeups from
  //  its background threads; nothing here can wait on it, so it is polled
  m_pumpTimer.setInterval(8);
  connect(&m_pumpTimer, &QTimer::timeout, this, &SumiCanvas::pumpCore);
}

void SumiCanvas::setCommandLine(int argc, char** argv)
{
  commandLineArgc = argc;
  commandLineArgv = argv;
}

void SumiCanvas::itemChange(ItemChange change, const ItemChangeData& value)
{
  if(change == ItemSceneChange) {
    if(m_window) {
      m_window->removeEventFilter(this);
      disconnect(m_window, nullptr, this, nullptr);
    }
    m_window = value.window;
    if(m_window) {
      // after the frame's clear, before Qt Quick draws its items: the canvas goes underneath the QML
      connect(m_window, &QQuickWindow::beforeRenderPassRecording, this, &SumiCanvas::renderCanvas,
          Qt::DirectConnection);
      // the GL context is still current here, so the core can free its textures and framebuffers
      connect(m_window, &QQuickWindow::sceneGraphInvalidated, this, &SumiCanvas::shutdownCore,
          Qt::DirectConnection);
      m_window->installEventFilter(this);
    }
  }
  QQuickItem::itemChange(change, value);
}

void SumiCanvas::renderCanvas()
{
  if(!m_window || m_initFailed)
    return;
  m_window->beginExternalCommands();
  if(!m_ready) {
    // the core is started on the first frame because nanovg needs the GL context, which only exists now
    const qreal ratio = m_window->effectiveDevicePixelRatio();
    QScreen* screen = m_window->screen();
    const QSize screenSize = screen ? screen->size() * ratio : QSize(1920, 1080);
    if(SumiHost::init(commandLineArgc, commandLineArgv, resolveGlFunction, float(ratio),
        screenSize.width(), screenSize.height())) {
      m_ready = true;
      m_pumpTimer.start();
      QMetaObject::invokeMethod(this, [this](){ syncFromCore(); emit readyChanged(); }, Qt::QueuedConnection);
    }
    else {
      m_initFailed = true;
      qWarning("Sumi core failed to start");
    }
  }
  if(m_ready) {
    const qreal ratio = m_window->effectiveDevicePixelRatio();
    SumiHost::render(int(m_window->width()*ratio + 0.5), int(m_window->height()*ratio + 0.5));
  }
  m_window->endExternalCommands();
}

void SumiCanvas::shutdownCore()
{
  if(!m_ready)
    return;
  m_pumpTimer.stop();
  m_ready = false;
  SumiHost::shutdown();
}

void SumiCanvas::pumpCore()
{
  if(m_ready && SumiHost::pumpEvents()) {
    syncFromCore();
    requestFrame();
  }
}

void SumiCanvas::requestFrame()
{
  if(m_window)
    m_window->update();
}

// the core can change its tool or pen itself (switch back after an erase, a pen button), so the
//  properties are read back after anything that reached it
void SumiCanvas::syncFromCore()
{
  if(!m_ready)
    return;
  int tool = SumiHost::currentTool();
  if(tool != m_tool) {
    m_tool = tool;
    emit toolChanged();
  }
  QColor color = colorFromArgb(SumiHost::penColor());
  if(color != m_penColor) {
    m_penColor = color;
    emit penColorChanged();
  }
  // the marker offers each swatch as its highlighter variant, so the row changes with the tool as well
  unsigned int argb[64];
  int count = SumiHost::penSwatches(argb, 64);
  QVariantList swatches;
  for(int i = 0; i < count; ++i)
    swatches.append(colorFromArgb(argb[i]));
  if(swatches != m_swatches) {
    m_swatches = swatches;
    emit swatchesChanged();
  }
}

void SumiCanvas::setTool(int tool)
{
  if(!m_ready)
    return;
  SumiHost::setTool(tool);
  syncFromCore();
  requestFrame();
}

void SumiCanvas::setPenColor(const QColor& color)
{
  if(!m_ready)
    return;
  SumiHost::setPenColor(color.rgba());
  syncFromCore();
}

void SumiCanvas::undo()
{
  if(!m_ready)
    return;
  SumiHost::undo();
  requestFrame();
}

void SumiCanvas::redo()
{
  if(!m_ready)
    return;
  SumiHost::redo();
  requestFrame();
}

bool SumiCanvas::openDocument(const QString& path)
{
  if(!m_ready)
    return false;
  bool opened = SumiHost::openDocument(path.toUtf8().constData());
  syncFromCore();
  requestFrame();
  return opened;
}

// Topmost item under the point, Qt Quick's way: children above their parent, later and higher z above
//  earlier.  Only items that take pointer input count - a toolbar's plain Rectangle does not, so the
//  toolbar puts a MouseArea under its buttons to keep the pen off the canvas there.
static QQuickItem* topmostInputItem(QQuickItem* item, const QPointF& scenePos)
{
  if(!item->isVisible() || !item->isEnabled())
    return nullptr;
  QList<QQuickItem*> children = item->childItems();
  std::stable_sort(children.begin(), children.end(),
      [](QQuickItem* first, QQuickItem* second){ return first->z() < second->z(); });
  for(auto it = children.rbegin(); it != children.rend(); ++it) {
    if(QQuickItem* hit = topmostInputItem(*it, scenePos))
      return hit;
  }
  if(item->acceptedMouseButtons() != Qt::NoButton && item->contains(item->mapFromScene(scenePos)))
    return item;
  return nullptr;
}

bool SumiCanvas::canvasIsTopmostAt(const QPointF& scenePos) const
{
  if(!m_window)
    return false;
  QQuickItem* hit = topmostInputItem(m_window->contentItem(), scenePos);
  return hit == this;
}

bool SumiCanvas::eventFilter(QObject* watched, QEvent* event)
{
  const QEvent::Type type = event->type();
  if(watched != m_window || !m_ready
      || (type != QEvent::TabletPress && type != QEvent::TabletMove && type != QEvent::TabletRelease))
    return QQuickItem::eventFilter(watched, event);

  auto* tablet = static_cast<QTabletEvent*>(event);
  const QPointF pos = tablet->position();  // window coordinates: the canvas fills the window
  if(type == QEvent::TabletPress) {
    if(!canvasIsTopmostAt(pos))
      return false;  // a pen on the toolbar: Qt synthesizes the mouse press the button wants
    m_penOnCanvas = true;
  }
  else if(!m_penOnCanvas) {
    // hover, or a stroke that started on a control
    if(type == QEvent::TabletMove && tablet->buttons() == Qt::NoButton && canvasIsTopmostAt(pos)) {
      tablet->accept();
      return true;
    }
    return false;
  }
  const bool eraser = tablet->pointerType() == QPointingDevice::PointerType::Eraser;
  // the tip is the left button; a barrel button is read by the core as the pen button
  unsigned int buttons = SumiHost::BUTTON_LEFT;
  if(tablet->buttons() & (Qt::RightButton | Qt::MiddleButton))
    buttons |= SumiHost::BUTTON_RIGHT;
  const int pointerEvent = type == QEvent::TabletPress ? SumiHost::POINTER_PRESS
      : type == QEvent::TabletRelease ? SumiHost::POINTER_RELEASE : SumiHost::POINTER_MOVE;
  SumiHost::pointer(pointerEvent, eraser ? SumiHost::SOURCE_ERASER : SumiHost::SOURCE_PEN,
      float(pos.x()), float(pos.y()), float(tablet->pressure()), buttons);
  if(type == QEvent::TabletRelease) {
    m_penOnCanvas = false;
    syncFromCore();
  }
  requestFrame();
  tablet->accept();
  return true;
}

void SumiCanvas::mousePressEvent(QMouseEvent* event)
{
  if(!m_ready) {
    event->ignore();
    return;
  }
  const QPointF pos = event->scenePosition();
  SumiHost::pointer(SumiHost::POINTER_PRESS, SumiHost::SOURCE_MOUSE, float(pos.x()), float(pos.y()), 1,
      buttonMask(event->button()));
  requestFrame();
  event->accept();
}

void SumiCanvas::mouseMoveEvent(QMouseEvent* event)
{
  if(!m_ready)
    return;
  const QPointF pos = event->scenePosition();
  SumiHost::pointer(SumiHost::POINTER_MOVE, SumiHost::SOURCE_MOUSE, float(pos.x()), float(pos.y()), 1,
      buttonMask(event->buttons()));
  requestFrame();
}

void SumiCanvas::mouseReleaseEvent(QMouseEvent* event)
{
  if(!m_ready)
    return;
  const QPointF pos = event->scenePosition();
  SumiHost::pointer(SumiHost::POINTER_RELEASE, SumiHost::SOURCE_MOUSE, float(pos.x()), float(pos.y()), 1,
      buttonMask(event->button()));
  syncFromCore();
  requestFrame();
}

void SumiCanvas::wheelEvent(QWheelEvent* event)
{
  if(!m_ready)
    return;
  const QPointF pos = event->scenePosition();
  const QPoint angle = event->angleDelta();
  const Qt::KeyboardModifiers mods = event->modifiers();
  SumiHost::wheel(angle.x()/120.0f, angle.y()/120.0f, mods & Qt::ControlModifier, mods & Qt::ShiftModifier,
      float(pos.x()), float(pos.y()));
  requestFrame();
  event->accept();
}
