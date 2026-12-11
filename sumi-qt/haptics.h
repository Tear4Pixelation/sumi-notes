#pragma once
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

// Light haptic feedback (docs/agent/qt-spike.md, "Haptic feedback").  A tick is one light impact, only on a
//  device with a vibration motor (iPhone, Android phone; an iPad has none, so it is a no-op there) and only
//  while the Haptics setting (config `haptics`, default on) allows it.  Desktop does nothing.
//  SUMI_HAPTICS_LOG=1, or Input diagnostics, logs every tick as "haptic: <reason>" so the triggers can be
//  checked without a device.
class Haptics : public QObject
{
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
public:
  explicit Haptics(QObject* parent = nullptr) : QObject(parent) {}
  // from QML: a long press opened a menu, the history ended, ...
  Q_INVOKABLE void tick(const QString& reason = QString()) { fire(reason); }
  static void fire(const QString& reason);
  static void setEnabled(bool enabled);
  static bool enabled();
  static void setLogging(bool logging);
};
