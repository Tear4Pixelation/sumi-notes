#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <qqmlintegration.h>
#include "sumicanvas.h"

// One of the core's commands as QML sees it: an Action by name, or an options row toggle ("toggle:<name>",
//  qthost_api.h), with its state as properties that notify whenever the core's UI state changes
//  (SumiCanvas::uiChanged).  QML binds to these rather than calling SumiCanvas::isEnabled() and friends in a
//  binding, which would not know when to re-run.
class CoreAction : public QObject
{
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(SumiCanvas* canvas READ canvas WRITE setCanvas NOTIFY canvasChanged)
  Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
  Q_PROPERTY(bool exists READ exists NOTIFY stateChanged)
  Q_PROPERTY(bool enabled READ enabled NOTIFY stateChanged)
  Q_PROPERTY(bool checked READ checked NOTIFY stateChanged)
  Q_PROPERTY(bool once READ once NOTIFY stateChanged)  // a tool picked for one use (Switch Back)
  Q_PROPERTY(QString title READ title NOTIFY stateChanged)
  Q_PROPERTY(QString shortcut READ shortcut NOTIFY stateChanged)
  // what ugui's button says on hover: the action's tooltip, else its title (Menubar::addAction)
  Q_PROPERTY(QString tooltip READ tooltip NOTIFY stateChanged)

public:
  explicit CoreAction(QObject* parent = nullptr) : QObject(parent) {}

  SumiCanvas* canvas() const { return m_canvas; }
  void setCanvas(SumiCanvas* canvas);
  QString name() const { return m_name; }
  void setName(const QString& name);
  bool exists() const { return m_canvas && m_canvas->exists(m_name); }
  bool enabled() const { return m_canvas && m_canvas->isEnabled(m_name); }
  bool checked() const { return m_canvas && m_canvas->isChecked(m_name); }
  bool once() const { return m_canvas && m_canvas->isOnce(m_name); }
  QString title() const { return m_canvas ? m_canvas->title(m_name) : QString(); }
  QString shortcut() const { return m_canvas ? m_canvas->shortcut(m_name) : QString(); }
  QString tooltip() const { return m_canvas ? m_canvas->tooltip(m_name) : QString(); }

  Q_INVOKABLE bool trigger() { return m_canvas && m_canvas->trigger(m_name); }

signals:
  void canvasChanged();
  void nameChanged();
  void stateChanged();

private:
  QPointer<SumiCanvas> m_canvas;
  QString m_name;
};
