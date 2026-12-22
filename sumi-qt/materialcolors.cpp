#include "materialcolors.h"

MaterialColors::MaterialColors(QObject* parent) : QObject(parent)
{
  regenerate();
}

void MaterialColors::setSeed(const QColor& seed)
{
  if(seed == m_seed)
    return;
  m_seed = seed;
  emit inputsChanged();
  regenerate();
}

void MaterialColors::setDark(bool dark)
{
  if(dark == m_dark)
    return;
  m_dark = dark;
  emit inputsChanged();
  regenerate();
}

void MaterialColors::setVariant(int variant)
{
  if(variant == m_variant || variant < Monochrome || variant > FruitSalad)
    return;
  m_variant = variant;
  emit inputsChanged();
  regenerate();
}

void MaterialColors::setContrast(qreal contrast)
{
  contrast = qBound(-1.0, contrast, 1.0);
  if(contrast == m_contrast)
    return;
  m_contrast = contrast;
  emit inputsChanged();
  regenerate();
}

void MaterialColors::regenerate()
{
  const auto variant = static_cast<material_color_utilities::Variant>(m_variant);
  const sumi::RoleColors colors = sumi::materialRoleColors(m_seed.rgba(), variant, m_dark, m_contrast);
  const sumi::RoleColors otherColors = sumi::materialRoleColors(m_seed.rgba(), variant, !m_dark, m_contrast);
  const int surfaceDim = static_cast<int>(sumi::Role::SurfaceDim);
  m_surfaceDimOfDark = QColor::fromRgba((m_dark ? colors : otherColors)[surfaceDim]);
  m_surfaceDimOfLight = QColor::fromRgba((m_dark ? otherColors : colors)[surfaceDim]);
#define SUMI_ROLE_ASSIGN(name, libraryName) \
  m_##name = QColor::fromRgba(colors[static_cast<int>(sumi::Role::libraryName)]);
  SUMI_MATERIAL_ROLES(SUMI_ROLE_ASSIGN)
#undef SUMI_ROLE_ASSIGN
  emit colorsChanged();
}
