#include "coreaction.h"

void CoreAction::setCanvas(SumiCanvas* canvas)
{
  if(canvas == m_canvas)
    return;
  if(m_canvas)
    disconnect(m_canvas, nullptr, this, nullptr);
  m_canvas = canvas;
  if(m_canvas) {
    connect(m_canvas, &SumiCanvas::uiChanged, this, &CoreAction::stateChanged);
    connect(m_canvas, &SumiCanvas::readyChanged, this, &CoreAction::stateChanged);
  }
  emit canvasChanged();
  emit stateChanged();
}

void CoreAction::setName(const QString& name)
{
  if(name == m_name)
    return;
  m_name = name;
  emit nameChanged();
  emit stateChanged();
}
