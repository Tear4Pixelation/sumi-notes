#include "touchtest.h"

#if SUMI_TOUCHTEST
#include <QFile>
#include <QGuiApplication>
#include <QMap>
#include <QPointer>
#include <QPointingDevice>
#include <QQuickWindow>
#include <QScreen>
#include <QStringList>
#include <QTimer>
#include <qpa/qwindowsysteminterface.h>
#include <qpa/qwindowsysteminterface_p.h>
#include <cstdio>

namespace {

class TouchDriver : public QObject
{
public:
  TouchDriver(const QString& commandPath, QObject* parent) : QObject(parent), m_commandPath(commandPath)
  {
    m_fingerDevice = new QPointingDevice(QStringLiteral("touchtest screen"), 0x5e16,
        QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Finger,
        QInputDevice::Capability::Position | QInputDevice::Capability::Area, 10, 0, QString(),
        QPointingDeviceUniqueId(), this);
    m_penDevice = new QPointingDevice(QStringLiteral("touchtest stylus"), 0x5e17,
        QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position, 1, 0, QString(), QPointingDeviceUniqueId(), this);
    // Qt drops touch events from a device it was not told about, as a platform plugin tells it of its own
    QWindowSystemInterface::registerInputDevice(m_fingerDevice);
    QWindowSystemInterface::registerInputDevice(m_penDevice);
    // a pen sending QTabletEvents, as the Apple Pencil does on iOS (Stylus, Pen, pressure and hover)
    m_tabletDevice = new QPointingDevice(QStringLiteral("touchtest tablet"), 0x5e18,
        QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure | QInputDevice::Capability::Hover,
        1, 0, QString(), QPointingDeviceUniqueId(), this);
    QWindowSystemInterface::registerInputDevice(m_tabletDevice);
    m_device = m_fingerDevice;
    connect(&m_pollTimer, &QTimer::timeout, this, &TouchDriver::poll);
    m_pollTimer.start(50);
    std::fprintf(stderr, "touchtest: watching %s\n", qPrintable(m_commandPath));
  }

private:
  // A tablet stylus as the iOS plugin reports the Apple Pencil (qiosintegration.mm).  Made when first needed and
  //  again whenever it is gone: xcb deletes every registered device it does not find on an XI2 hierarchy change
  //  (xi2SetupDevices: qDeleteAll of the devices no longer listed), which each agent-display click causes by
  //  adding its virtual pointer - a device kept from start-up was a dangling pointer by the first tablet line.
  QPointingDevice* tabletDevice()
  {
    if(!m_tabletDevice) {
      m_tabletDevice = new QPointingDevice(QStringLiteral("touchtest pencil"), 0x5e18,
          QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
          QInputDevice::Capability::Position | QInputDevice::Capability::Pressure | QInputDevice::Capability::Hover,
          1, 0, QString(), QPointingDeviceUniqueId::fromNumericId(0x5e18), this);
      QWindowSystemInterface::registerInputDevice(m_tabletDevice);
    }
    return m_tabletDevice;
  }

  void poll()
  {
    if(m_running || !QFile::exists(m_commandPath))
      return;
    QFile file(m_commandPath);
    if(!file.open(QIODevice::ReadOnly))
      return;
    const QString text = QString::fromUtf8(file.readAll());
    file.close();
    QFile::remove(m_commandPath);
    m_queue = text.split('\n', Qt::SkipEmptyParts);
    m_running = true;
    runNext();
  }

  void runNext()
  {
    while(!m_queue.isEmpty()) {
      const QString line = m_queue.takeFirst().trimmed();
      if(line.isEmpty() || line.startsWith('#'))
        continue;
      if(line.startsWith(QLatin1String("wait "))) {
        QTimer::singleShot(line.mid(5).toInt(), this, &TouchDriver::runNext);
        return;
      }
      runLine(line);
    }
    m_running = false;
  }

  // a point as the xcb plugin builds it from an XI2 touch event: screen position, a small contact patch
  static QWindowSystemInterface::TouchPoint touchPoint(QWindow* window, int fingerId, QPoint windowPos,
      QEventPoint::State state)
  {
    QWindowSystemInterface::TouchPoint point;
    point.id = fingerId;
    point.state = state;
    point.pressure = state == QEventPoint::State::Released ? 0 : 1;
    const QPointF screenPos = window->mapToGlobal(QPointF(windowPos));
    point.area = QRectF(screenPos.x() - 4, screenPos.y() - 4, 8, 8);
    const QSize screenSize = window->screen() ? window->screen()->geometry().size() : QSize(1, 1);
    point.normalPosition = QPointF(screenPos.x()/screenSize.width(), screenPos.y()/screenSize.height());
    return point;
  }

  void runLine(const QString& line)
  {
    QQuickWindow* window = nullptr;
    for(QWindow* topLevel : QGuiApplication::topLevelWindows()) {
      if((window = qobject_cast<QQuickWindow*>(topLevel)))
        break;
    }
    if(!window)
      return;
    if(line.startsWith(QLatin1String("log "))) {
      std::fprintf(stderr, "touchtest: %s\n", qPrintable(line.mid(4)));
      return;
    }
    if(line == QLatin1String("tablet nosynth")) {
      // as the iOS plugin does: only Qt makes mouse events from tablet events, from unaccepted ones
      QWindowSystemInterfacePrivate::TabletEvent::setPlatformSynthesizesMouse(false);
      return;
    }
    if(line.startsWith(QLatin1String("tablet "))) {
      const QStringList words = line.split(' ', Qt::SkipEmptyParts);
      if(words.size() < 4)
        return;
      const QPointF windowPos(words[2].toDouble(), words[3].toDouble());
      Qt::MouseButtons buttons = Qt::NoButton;
      if(words[1] == QLatin1String("press") || words[1] == QLatin1String("move"))
        buttons = Qt::LeftButton;
      // "hover" and "release" carry no button
      const qreal pressure = buttons ? 0.5 : 0;
      QWindowSystemInterface::handleTabletEvent(window, tabletDevice(), windowPos, window->mapToGlobal(windowPos),
          buttons, pressure, 0, 0, 0, 0, 0);
      return;
    }
    if(line.startsWith(QLatin1String("device "))) {
      const QString name = line.mid(7).trimmed();
      m_device = name == QLatin1String("pen") ? m_penDevice
          : name == QLatin1String("tablet") ? m_tabletDevice : m_fingerDevice;
      return;
    }
    if(m_device == m_tabletDevice) {
      // "down|move|up|hover <id> x y": tablet events with the tip as the left button, hover with none
      const QStringList words = line.split(' ', Qt::SkipEmptyParts);
      if(words.size() < 4)
        return;
      const QPointF windowPos(words[2].toInt(), words[3].toInt());
      const bool tipDown = words[0] == QLatin1String("down") || words[0] == QLatin1String("move");
      QWindowSystemInterface::handleTabletEvent(window, m_tabletDevice, windowPos, window->mapToGlobal(windowPos),
          tipDown ? Qt::LeftButton : Qt::NoButton, tipDown ? 0.5 : 0, 0, 0, 0, 0, 0);
      return;
    }
    QMap<int, QPoint>& fingers = m_fingersByDevice[m_device];
    if(line == QLatin1String("cancel")) {
      QWindowSystemInterface::handleTouchCancelEvent(window, m_device);
      fingers.clear();
      return;
    }
    QMap<int, QEventPoint::State> changed;
    for(const QString& operation : line.split(';', Qt::SkipEmptyParts)) {
      const QStringList words = operation.split(' ', Qt::SkipEmptyParts);
      if(words.size() < 2)
        continue;
      const int fingerId = words[1].toInt();
      if(words.size() >= 4)
        fingers[fingerId] = QPoint(words[2].toInt(), words[3].toInt());
      if(words[0] == QLatin1String("down"))
        changed[fingerId] = QEventPoint::State::Pressed;
      else if(words[0] == QLatin1String("move"))
        changed[fingerId] = QEventPoint::State::Updated;
      else if(words[0] == QLatin1String("up"))
        changed[fingerId] = QEventPoint::State::Released;
    }
    // every finger down goes in each event, those not named as stationary, as a platform sends them
    QList<QWindowSystemInterface::TouchPoint> points;
    for(auto finger = fingers.cbegin(); finger != fingers.cend(); ++finger)
      points.append(touchPoint(window, finger.key(), finger.value(),
          changed.value(finger.key(), QEventPoint::State::Stationary)));
    QWindowSystemInterface::handleTouchEvent(window, m_device, points);
    for(auto change = changed.cbegin(); change != changed.cend(); ++change) {
      if(change.value() == QEventPoint::State::Released)
        fingers.remove(change.key());
    }
  }

  QString m_commandPath;
  QTimer m_pollTimer;
  QStringList m_queue;
  bool m_running = false;
  QPointingDevice* m_fingerDevice = nullptr;
  QPointingDevice* m_penDevice = nullptr;
  QPointingDevice* m_tabletDevice = nullptr;
  QPointingDevice* m_device = nullptr;
  QPointer<QPointingDevice> m_tabletDevice;
  QMap<QPointingDevice*, QMap<int, QPoint>> m_fingersByDevice;  // down, with their last position
};

}  // namespace

void TouchTest::startFromEnvironment(QObject* parent)
{
  const QString commandPath = qEnvironmentVariable("SUMI_TOUCHTEST");
  if(!commandPath.isEmpty())
    new TouchDriver(commandPath, parent);
}
#endif
