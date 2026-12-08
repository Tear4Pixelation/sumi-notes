#include "materialcolors.h"

#include <memory>

#include "cpp/cam/hct.h"
#include "cpp/dynamiccolor/dynamic_scheme.h"
#include "cpp/scheme/scheme_content.h"
#include "cpp/scheme/scheme_expressive.h"
#include "cpp/scheme/scheme_fidelity.h"
#include "cpp/scheme/scheme_fruit_salad.h"
#include "cpp/scheme/scheme_monochrome.h"
#include "cpp/scheme/scheme_neutral.h"
#include "cpp/scheme/scheme_rainbow.h"
#include "cpp/scheme/scheme_tonal_spot.h"
#include "cpp/scheme/scheme_vibrant.h"

namespace mcu = material_color_utilities;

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

static std::unique_ptr<mcu::DynamicScheme> makeScheme(int variant, mcu::Hct source, bool dark, double contrast)
{
  switch(variant) {
  case MaterialColors::Monochrome: return std::make_unique<mcu::SchemeMonochrome>(source, dark, contrast);
  case MaterialColors::Neutral: return std::make_unique<mcu::SchemeNeutral>(source, dark, contrast);
  case MaterialColors::Vibrant: return std::make_unique<mcu::SchemeVibrant>(source, dark, contrast);
  case MaterialColors::Expressive: return std::make_unique<mcu::SchemeExpressive>(source, dark, contrast);
  case MaterialColors::Fidelity: return std::make_unique<mcu::SchemeFidelity>(source, dark, contrast);
  case MaterialColors::Content: return std::make_unique<mcu::SchemeContent>(source, dark, contrast);
  case MaterialColors::Rainbow: return std::make_unique<mcu::SchemeRainbow>(source, dark, contrast);
  case MaterialColors::FruitSalad: return std::make_unique<mcu::SchemeFruitSalad>(source, dark, contrast);
  case MaterialColors::TonalSpot:
  default: return std::make_unique<mcu::SchemeTonalSpot>(source, dark, contrast);
  }
}

void MaterialColors::regenerate()
{
  const mcu::Argb seed = m_seed.rgba() | 0xFF000000u;
  std::unique_ptr<mcu::DynamicScheme> scheme = makeScheme(m_variant, mcu::Hct(seed), m_dark, m_contrast);
  const auto toColor = [](mcu::Argb argb) { return QColor::fromRgba(argb); };
  // the getters are PascalCase: one line per role keeps them greppable against dynamic_scheme.h
  m_background = toColor(scheme->GetBackground());
  m_onBackground = toColor(scheme->GetOnBackground());
  m_surface = toColor(scheme->GetSurface());
  m_surfaceDim = toColor(scheme->GetSurfaceDim());
  m_surfaceBright = toColor(scheme->GetSurfaceBright());
  m_surfaceContainerLowest = toColor(scheme->GetSurfaceContainerLowest());
  m_surfaceContainerLow = toColor(scheme->GetSurfaceContainerLow());
  m_surfaceContainer = toColor(scheme->GetSurfaceContainer());
  m_surfaceContainerHigh = toColor(scheme->GetSurfaceContainerHigh());
  m_surfaceContainerHighest = toColor(scheme->GetSurfaceContainerHighest());
  m_onSurface = toColor(scheme->GetOnSurface());
  m_surfaceVariant = toColor(scheme->GetSurfaceVariant());
  m_onSurfaceVariant = toColor(scheme->GetOnSurfaceVariant());
  m_inverseSurface = toColor(scheme->GetInverseSurface());
  m_inverseOnSurface = toColor(scheme->GetInverseOnSurface());
  m_outline = toColor(scheme->GetOutline());
  m_outlineVariant = toColor(scheme->GetOutlineVariant());
  m_shadow = toColor(scheme->GetShadow());
  m_scrim = toColor(scheme->GetScrim());
  m_surfaceTint = toColor(scheme->GetSurfaceTint());
  m_primary = toColor(scheme->GetPrimary());
  m_onPrimary = toColor(scheme->GetOnPrimary());
  m_primaryContainer = toColor(scheme->GetPrimaryContainer());
  m_onPrimaryContainer = toColor(scheme->GetOnPrimaryContainer());
  m_inversePrimary = toColor(scheme->GetInversePrimary());
  m_secondary = toColor(scheme->GetSecondary());
  m_onSecondary = toColor(scheme->GetOnSecondary());
  m_secondaryContainer = toColor(scheme->GetSecondaryContainer());
  m_onSecondaryContainer = toColor(scheme->GetOnSecondaryContainer());
  m_tertiary = toColor(scheme->GetTertiary());
  m_onTertiary = toColor(scheme->GetOnTertiary());
  m_tertiaryContainer = toColor(scheme->GetTertiaryContainer());
  m_onTertiaryContainer = toColor(scheme->GetOnTertiaryContainer());
  m_error = toColor(scheme->GetError());
  m_onError = toColor(scheme->GetOnError());
  m_errorContainer = toColor(scheme->GetErrorContainer());
  m_onErrorContainer = toColor(scheme->GetOnErrorContainer());
  m_primaryFixed = toColor(scheme->GetPrimaryFixed());
  m_primaryFixedDim = toColor(scheme->GetPrimaryFixedDim());
  m_onPrimaryFixed = toColor(scheme->GetOnPrimaryFixed());
  m_onPrimaryFixedVariant = toColor(scheme->GetOnPrimaryFixedVariant());
  m_secondaryFixed = toColor(scheme->GetSecondaryFixed());
  m_secondaryFixedDim = toColor(scheme->GetSecondaryFixedDim());
  m_onSecondaryFixed = toColor(scheme->GetOnSecondaryFixed());
  m_onSecondaryFixedVariant = toColor(scheme->GetOnSecondaryFixedVariant());
  m_tertiaryFixed = toColor(scheme->GetTertiaryFixed());
  m_tertiaryFixedDim = toColor(scheme->GetTertiaryFixedDim());
  m_onTertiaryFixed = toColor(scheme->GetOnTertiaryFixed());
  m_onTertiaryFixedVariant = toColor(scheme->GetOnTertiaryFixedVariant());
  emit colorsChanged();
}
