/*
 * Copyright 2025 Google LLC
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * MODIFIED for Sumi: translated to C++ from the TypeScript sources of material-color-utilities
 * (typescript/dynamiccolor/color_spec_2025.ts, dynamic_scheme.ts and dynamic_color.ts), restructured, and
 * reduced to the "phone" platform. See docs/agent/material-colors.md.
 */
#include "colorspec2025.h"

#include <optional>
#include <vector>

#include "cpp/contrast/contrast.h"
#include "cpp/dynamiccolor/contrast_curve.h"
#include "cpp/dynamiccolor/dynamic_color.h"
#include "cpp/palettes/tones.h"
#include "cpp/utils/utils.h"

namespace mcu = material_color_utilities;

using mcu::ContrastCurve;
using mcu::DynamicScheme;
using mcu::Hct;
using mcu::TonalPalette;
using mcu::Variant;

namespace sumi {

// Not std::clamp: some callers' bounds cross (reference tone + delta above 100), which is undefined there
//  and must give the lower bound here, as upstream's clampDouble does
static double clampTone(double lowest, double highest, double tone)
{
  return tone < lowest ? lowest : (tone > highest ? highest : tone);
}

static bool isBlue(double hue) { return hue >= 250 && hue < 270; }
static bool isYellow(double hue) { return hue >= 105 && hue < 125; }
static bool isCyan(double hue) { return hue >= 170 && hue < 207; }

// ---- palettes (dynamic_scheme.ts, DynamicSchemePalettesDelegateImpl2025) ----

// the value of the range [breakpoints[i], breakpoints[i+1]) the hue is in; the ranges cover 0..360
static double piecewise(double hue, const std::vector<double>& breakpoints, const std::vector<double>& values)
{
  for(size_t i = 0; i < values.size(); ++i) {
    if(hue >= breakpoints[i] && hue < breakpoints[i + 1])
      return values[i];
  }
  return 0;
}

static double rotatedHue(double hue, const std::vector<double>& breakpoints, const std::vector<double>& rotations)
{
  return mcu::SanitizeDegreesDouble(hue + piecewise(hue, breakpoints, rotations));
}

static double expressiveNeutralHue(double hue)
{
  return rotatedHue(hue, {0, 71, 124, 253, 278, 300, 360}, {10, 0, 10, 0, 10, 0});
}

// also the hue of the secondary palette
static double vibrantNeutralHue(double hue)
{
  return rotatedHue(hue, {0, 38, 105, 140, 333, 360}, {-14, 10, -14, 10, -14});
}

bool spec2025HasVariant(Variant variant)
{
  return variant == Variant::kNeutral || variant == Variant::kTonalSpot || variant == Variant::kVibrant
      || variant == Variant::kExpressive;
}

DynamicScheme makeScheme2025(const Hct& source, Variant variant, bool dark, double contrast)
{
  const double hue = source.get_hue();
  const double errorHue = piecewise(hue, {0, 3, 13, 23, 33, 43, 153, 273, 360}, {12, 22, 32, 12, 22, 32, 22, 12});
  switch(variant) {
  case Variant::kNeutral:
    return DynamicScheme(source, variant, contrast, dark,
        TonalPalette(hue, isBlue(hue) ? 12 : 8),
        TonalPalette(hue, isBlue(hue) ? 6 : 4),
        TonalPalette(rotatedHue(hue, {0, 38, 105, 161, 204, 278, 333, 360}, {-32, 26, 10, -39, 24, -15, -32}), 20),
        TonalPalette(hue, 1.4),
        TonalPalette(hue, 1.4 * 2.2),
        TonalPalette(errorHue, 50));
  case Variant::kVibrant: {
    const double neutralHue = vibrantNeutralHue(hue);
    return DynamicScheme(source, variant, contrast, dark,
        TonalPalette(hue, 74),
        TonalPalette(neutralHue, 56),
        TonalPalette(rotatedHue(hue, {0, 38, 71, 105, 140, 161, 253, 333, 360},
            {-72, 35, 24, -24, 62, 50, 62, -72}), 56),
        TonalPalette(neutralHue, 28),
        TonalPalette(neutralHue, 28 * 1.29),
        TonalPalette(errorHue, 80));
  }
  case Variant::kExpressive: {
    const double neutralHue = expressiveNeutralHue(hue);
    const double neutralChroma = dark ? (isYellow(neutralHue) ? 6 : 14) : 18;
    return DynamicScheme(source, variant, contrast, dark,
        TonalPalette(hue, dark ? 36 : 48),
        TonalPalette(rotatedHue(hue, {0, 105, 140, 204, 253, 278, 300, 333, 360},
            {-160, 155, -100, 96, -96, -156, -165, -160}), dark ? 16 : 24),
        TonalPalette(rotatedHue(hue, {0, 105, 140, 204, 253, 278, 300, 333, 360},
            {-165, 160, -105, 101, -101, -160, -170, -165}), 48),
        TonalPalette(neutralHue, neutralChroma),
        TonalPalette(neutralHue, neutralChroma * (isYellow(neutralHue) ? 1.6 : 2.3)),
        TonalPalette(errorHue, 64));
  }
  case Variant::kTonalSpot:
  default:
    return DynamicScheme(source, Variant::kTonalSpot, contrast, dark,
        TonalPalette(hue, dark ? 26 : 32),
        TonalPalette(hue, 16),
        TonalPalette(rotatedHue(hue, {0, 20, 71, 161, 333, 360}, {-40, 48, -32, 40, -32}), 28),
        TonalPalette(hue, 5),
        TonalPalette(hue, 5 * 1.7),
        TonalPalette(errorHue, 60));
  }
}

// ---- tones by chroma (color_spec_2025.ts) ----

// the first tone from `tone` on, downwards or upwards, that reaches the chroma, else the one closest to it
static double bestToneForChroma(double hue, double chroma, double tone, bool downwards)
{
  double bestTone = tone;
  double bestChroma = Hct(hue, chroma, tone).get_chroma();
  while(bestChroma < chroma && tone >= 0 && tone <= 100) {
    tone += downwards ? -1.0 : 1.0;
    const double candidateChroma = Hct(hue, chroma, tone).get_chroma();
    if(bestChroma < candidateChroma) {
      bestChroma = candidateChroma;
      bestTone = tone;
    }
  }
  return bestTone;
}

// upstream's tMaxC / tMinC: the lightest / darkest tone at which the palette has its full chroma
static double lightestFullChromaTone(const TonalPalette& palette, double lowest = 0, double highest = 100,
    double chromaMultiplier = 1)
{
  return clampTone(lowest, highest,
      bestToneForChroma(palette.get_hue(), palette.get_chroma() * chromaMultiplier, 100, true));
}

static double darkestFullChromaTone(const TonalPalette& palette, double lowest = 0, double highest = 100)
{
  return clampTone(lowest, highest, bestToneForChroma(palette.get_hue(), palette.get_chroma(), 0, false));
}

// upstream's getCurve: the contrast ratio at contrast -1, 0, 0.5 and 1, named by the one at 0
static ContrastCurve contrastCurve(double normalRatio)
{
  if(normalRatio == 1.5) return ContrastCurve(1.5, 1.5, 3, 5.5);
  if(normalRatio == 3) return ContrastCurve(3, 3, 4.5, 7);
  if(normalRatio == 4.5) return ContrastCurve(4.5, 4.5, 7, 11);
  if(normalRatio == 6) return ContrastCurve(6, 6, 7, 11);
  if(normalRatio == 7) return ContrastCurve(7, 7, 11, 21);
  if(normalRatio == 9) return ContrastCurve(9, 9, 11, 21);
  if(normalRatio == 11) return ContrastCurve(11, 11, 21, 21);
  return ContrastCurve(normalRatio, normalRatio, 7, 21);
}

// ---- roles ----

namespace {

// Upstream's ToneDeltaPair seen from the role it moves: the reference role never moves
struct ToneDelta {
  Role reference;
  double delta;  // this role's tone minus the reference's
  bool exact;  // false: at least that far ("farther")
};

struct RoleSpec {
  const TonalPalette* palette = nullptr;
  std::optional<double> tone;  // none: starts at the background's tone, so the contrast alone decides
  double chromaMultiplier = 1;
  bool isBackground = false;  // something is drawn on it: kept out of the tones neither black nor white suit
  std::optional<Role> background;
  double contrastRatio = 0;  // against `background`, at normal contrast; 0: none required
  std::optional<ToneDelta> toneDelta;
};

// Solves the roles of one scheme, each tone once (roles are the background or reference of many others)
class RoleSolver
{
public:
  explicit RoleSolver(const DynamicScheme& scheme) : m_scheme(scheme) {}

  double tone(Role role);
  mcu::Argb color(Role role);

private:
  const DynamicScheme& m_scheme;
  std::array<std::optional<double>, ROLE_COUNT> m_tones;

  RoleSpec spec(Role role);
  double solveTone(const RoleSpec& roleSpec);

  double byVariant(double neutral, double tonalSpot, double expressive, double vibrant) const;
  RoleSpec surfaceSpec(double darkTone, double lightYellowTone, double lightVibrantTone, double lightTone,
      double chromaMultiplier) const;
  RoleSpec onSurfaceSpec(double contrastRatio) const;
  Role highestSurface() const { return m_scheme.is_dark ? Role::SurfaceBright : Role::SurfaceDim; }

  RoleSpec accentSpec(const TonalPalette& palette, double tone, Role container) const;
  RoleSpec containerSpec(const TonalPalette& palette, double tone) const;
  RoleSpec onSpec(const TonalPalette& palette, Role background, double contrastRatio) const;
  RoleSpec fixedSpec(const TonalPalette& palette, Role container) const;
  RoleSpec fixedDimSpec(const TonalPalette& palette, Role fixed) const;

  double primaryTone() const;
  double primaryContainerTone() const;
  double secondaryTone() const;
  double secondaryContainerTone() const;
  double tertiaryTone() const;
  double tertiaryContainerTone() const;
};

double RoleSolver::byVariant(double neutral, double tonalSpot, double expressive, double vibrant) const
{
  switch(m_scheme.variant) {
  case Variant::kNeutral: return neutral;
  case Variant::kExpressive: return expressive;
  case Variant::kVibrant: return vibrant;
  default: return tonalSpot;
  }
}

RoleSpec RoleSolver::surfaceSpec(double darkTone, double lightYellowTone, double lightVibrantTone,
    double lightTone, double chromaMultiplier) const
{
  RoleSpec roleSpec;
  roleSpec.palette = &m_scheme.neutral_palette;
  roleSpec.tone = m_scheme.is_dark ? darkTone
      : isYellow(m_scheme.neutral_palette.get_hue()) ? lightYellowTone
      : m_scheme.variant == Variant::kVibrant ? lightVibrantTone : lightTone;
  roleSpec.chromaMultiplier = chromaMultiplier;
  roleSpec.isBackground = true;
  return roleSpec;
}

// text, icons and lines on the surfaces: measured against the surface with the least contrast to them
RoleSpec RoleSolver::onSurfaceSpec(double contrastRatio) const
{
  RoleSpec roleSpec = onSpec(m_scheme.neutral_palette, highestSurface(), contrastRatio);
  const bool yellow = isYellow(m_scheme.neutral_palette.get_hue());
  roleSpec.chromaMultiplier = byVariant(2.2, 1.7, yellow ? (m_scheme.is_dark ? 3.0 : 2.3) : 1.6, 1);
  return roleSpec;
}

RoleSpec RoleSolver::accentSpec(const TonalPalette& palette, double tone, Role container) const
{
  RoleSpec roleSpec = onSpec(palette, highestSurface(), 4.5);
  roleSpec.tone = tone;
  roleSpec.isBackground = true;
  roleSpec.toneDelta = ToneDelta{container, m_scheme.is_dark ? 5.0 : -5.0, false};
  return roleSpec;
}

RoleSpec RoleSolver::containerSpec(const TonalPalette& palette, double tone) const
{
  RoleSpec roleSpec = onSpec(palette, highestSurface(), m_scheme.contrast_level > 0 ? 1.5 : 0);
  roleSpec.tone = tone;
  roleSpec.isBackground = true;
  return roleSpec;
}

RoleSpec RoleSolver::onSpec(const TonalPalette& palette, Role background, double contrastRatio) const
{
  RoleSpec roleSpec;
  roleSpec.palette = &palette;
  roleSpec.background = background;
  roleSpec.contrastRatio = contrastRatio;
  return roleSpec;
}

// the "fixed" roles are the light containers in both brightnesses - from this scheme's palettes, which are
//  the dark ones in a dark scheme
RoleSpec RoleSolver::fixedSpec(const TonalPalette& palette, Role container) const
{
  DynamicScheme lightScheme = m_scheme;
  lightScheme.is_dark = false;
  lightScheme.contrast_level = 0;
  return containerSpec(palette, RoleSolver(lightScheme).tone(container));
}

RoleSpec RoleSolver::fixedDimSpec(const TonalPalette& palette, Role fixed) const
{
  RoleSpec roleSpec;
  roleSpec.palette = &palette;
  roleSpec.tone = 0;  // unused: an exact delta
  roleSpec.toneDelta = ToneDelta{fixed, -5, true};
  return roleSpec;
}

double RoleSolver::primaryTone() const
{
  const TonalPalette& palette = m_scheme.primary_palette;
  const double hue = palette.get_hue();
  const bool dark = m_scheme.is_dark;
  switch(m_scheme.variant) {
  case Variant::kNeutral: return dark ? 80 : 40;
  case Variant::kExpressive:
    return lightestFullChromaTone(palette, 0, dark ? (isCyan(hue) ? 88 : 98) : (isYellow(hue) ? 25 : 98));
  case Variant::kVibrant: return lightestFullChromaTone(palette, 0, isCyan(hue) ? 88 : 98);
  default: return dark ? 80 : lightestFullChromaTone(palette);
  }
}

double RoleSolver::primaryContainerTone() const
{
  const TonalPalette& palette = m_scheme.primary_palette;
  const double hue = palette.get_hue();
  const bool dark = m_scheme.is_dark;
  switch(m_scheme.variant) {
  case Variant::kNeutral: return dark ? 30 : 90;
  case Variant::kExpressive:
    return dark ? darkestFullChromaTone(palette, 30, 93) : lightestFullChromaTone(palette, 78, isCyan(hue) ? 88 : 90);
  case Variant::kVibrant:
    return dark ? darkestFullChromaTone(palette, 66, 93) : lightestFullChromaTone(palette, 66, isCyan(hue) ? 88 : 93);
  default: return dark ? darkestFullChromaTone(palette, 35, 93) : lightestFullChromaTone(palette, 0, 90);
  }
}

double RoleSolver::secondaryTone() const
{
  const TonalPalette& palette = m_scheme.secondary_palette;
  const bool dark = m_scheme.is_dark;
  switch(m_scheme.variant) {
  case Variant::kNeutral: return dark ? darkestFullChromaTone(palette, 0, 98) : lightestFullChromaTone(palette);
  case Variant::kVibrant: return lightestFullChromaTone(palette, 0, dark ? 90 : 98);
  default: return dark ? 80 : lightestFullChromaTone(palette);
  }
}

double RoleSolver::secondaryContainerTone() const
{
  const TonalPalette& palette = m_scheme.secondary_palette;
  const bool dark = m_scheme.is_dark;
  switch(m_scheme.variant) {
  case Variant::kVibrant: return dark ? darkestFullChromaTone(palette, 30, 40) : lightestFullChromaTone(palette, 84, 90);
  case Variant::kExpressive: return dark ? 15 : lightestFullChromaTone(palette, 90, 95);
  default: return dark ? 25 : 90;
  }
}

double RoleSolver::tertiaryTone() const
{
  const TonalPalette& palette = m_scheme.tertiary_palette;
  const bool dark = m_scheme.is_dark;
  switch(m_scheme.variant) {
  case Variant::kExpressive:
  case Variant::kVibrant:
    return lightestFullChromaTone(palette, 0, isCyan(palette.get_hue()) ? 88 : (dark ? 98 : 100));
  default: return lightestFullChromaTone(palette, 0, dark ? 98 : 100);
  }
}

double RoleSolver::tertiaryContainerTone() const
{
  const TonalPalette& palette = m_scheme.tertiary_palette;
  const bool dark = m_scheme.is_dark;
  switch(m_scheme.variant) {
  case Variant::kNeutral: return lightestFullChromaTone(palette, 0, dark ? 93 : 96);
  case Variant::kExpressive:
    return lightestFullChromaTone(palette, 75, isCyan(palette.get_hue()) ? 88 : (dark ? 93 : 100));
  case Variant::kVibrant: return dark ? lightestFullChromaTone(palette, 0, 93) : lightestFullChromaTone(palette, 72, 100);
  default: return lightestFullChromaTone(palette, 0, dark ? 93 : 100);
  }
}

RoleSpec RoleSolver::spec(Role role)
{
  const DynamicScheme& scheme = m_scheme;
  const bool dark = scheme.is_dark;
  const bool yellow = isYellow(scheme.neutral_palette.get_hue());
  const TonalPalette& primary = scheme.primary_palette;
  const TonalPalette& secondary = scheme.secondary_palette;
  const TonalPalette& tertiary = scheme.tertiary_palette;
  const TonalPalette& error = scheme.error_palette;

  switch(role) {
  case Role::Background:
  case Role::Surface: return surfaceSpec(4, 99, 97, 98, 1);
  case Role::SurfaceDim:
    return surfaceSpec(4, 90, 85, 87, dark ? 1 : byVariant(2.5, 1.7, yellow ? 2.7 : 1.75, 1.36));
  case Role::SurfaceBright:
    return surfaceSpec(18, 99, 97, 98, dark ? byVariant(2.5, 1.7, yellow ? 2.7 : 1.75, 1.36) : 1);
  case Role::SurfaceContainerLowest: return surfaceSpec(0, 100, 100, 100, 1);
  case Role::SurfaceContainerLow:
    return surfaceSpec(6, 98, 95, 96, byVariant(1.3, 1.25, yellow ? 1.3 : 1.15, 1.08));
  case Role::SurfaceContainer:
    return surfaceSpec(9, 96, 92, 94, byVariant(1.6, 1.4, yellow ? 1.6 : 1.3, 1.15));
  case Role::SurfaceContainerHigh:
    return surfaceSpec(12, 94, 90, 92, byVariant(1.9, 1.5, yellow ? 1.95 : 1.45, 1.22));
  case Role::SurfaceVariant:
  case Role::SurfaceContainerHighest:
    return surfaceSpec(15, 92, 88, 90, byVariant(2.2, 1.7, yellow ? 2.3 : 1.6, 1.29));

  case Role::OnBackground:
  case Role::OnSurface: {
    RoleSpec roleSpec = onSurfaceSpec(dark ? 11 : 9);
    if(scheme.variant == Variant::kVibrant)
      roleSpec.tone = lightestFullChromaTone(scheme.neutral_palette, 0, 100, 1.1);
    return roleSpec;
  }
  case Role::OnSurfaceVariant: return onSurfaceSpec(dark ? 6 : 4.5);
  case Role::Outline: return onSurfaceSpec(3);
  case Role::OutlineVariant: return onSurfaceSpec(1.5);
  case Role::InverseSurface: return surfaceSpec(98, 4, 4, 4, 1);
  case Role::InverseOnSurface: return onSpec(scheme.neutral_palette, Role::InverseSurface, 7);
  case Role::Shadow:
  case Role::Scrim: return surfaceSpec(0, 0, 0, 0, 1);

  case Role::SurfaceTint:
  case Role::Primary: return accentSpec(primary, primaryTone(), Role::PrimaryContainer);
  case Role::OnPrimary: return onSpec(primary, Role::Primary, 6);
  case Role::PrimaryContainer: return containerSpec(primary, primaryContainerTone());
  case Role::OnPrimaryContainer: return onSpec(primary, Role::PrimaryContainer, 6);
  case Role::PrimaryFixed: return fixedSpec(primary, Role::PrimaryContainer);
  case Role::PrimaryFixedDim: return fixedDimSpec(primary, Role::PrimaryFixed);
  case Role::OnPrimaryFixed: return onSpec(primary, Role::PrimaryFixedDim, 7);
  case Role::OnPrimaryFixedVariant: return onSpec(primary, Role::PrimaryFixedDim, 4.5);
  case Role::InversePrimary: {
    RoleSpec roleSpec = onSpec(primary, Role::InverseSurface, 6);
    roleSpec.tone = lightestFullChromaTone(primary);
    return roleSpec;
  }

  case Role::Secondary: return accentSpec(secondary, secondaryTone(), Role::SecondaryContainer);
  case Role::OnSecondary: return onSpec(secondary, Role::Secondary, 6);
  case Role::SecondaryContainer: return containerSpec(secondary, secondaryContainerTone());
  case Role::OnSecondaryContainer: return onSpec(secondary, Role::SecondaryContainer, 6);
  case Role::SecondaryFixed: return fixedSpec(secondary, Role::SecondaryContainer);
  case Role::SecondaryFixedDim: return fixedDimSpec(secondary, Role::SecondaryFixed);
  case Role::OnSecondaryFixed: return onSpec(secondary, Role::SecondaryFixedDim, 7);
  case Role::OnSecondaryFixedVariant: return onSpec(secondary, Role::SecondaryFixedDim, 4.5);

  case Role::Tertiary: return accentSpec(tertiary, tertiaryTone(), Role::TertiaryContainer);
  case Role::OnTertiary: return onSpec(tertiary, Role::Tertiary, 6);
  case Role::TertiaryContainer: return containerSpec(tertiary, tertiaryContainerTone());
  case Role::OnTertiaryContainer: return onSpec(tertiary, Role::TertiaryContainer, 6);
  case Role::TertiaryFixed: return fixedSpec(tertiary, Role::TertiaryContainer);
  case Role::TertiaryFixedDim: return fixedDimSpec(tertiary, Role::TertiaryFixed);
  case Role::OnTertiaryFixed: return onSpec(tertiary, Role::TertiaryFixedDim, 7);
  case Role::OnTertiaryFixedVariant: return onSpec(tertiary, Role::TertiaryFixedDim, 4.5);

  case Role::Error:
    return accentSpec(error, dark ? darkestFullChromaTone(error, 0, 98) : lightestFullChromaTone(error),
        Role::ErrorContainer);
  case Role::OnError: return onSpec(error, Role::Error, 6);
  case Role::ErrorContainer:
    return containerSpec(error, dark ? darkestFullChromaTone(error, 30, 93) : lightestFullChromaTone(error, 0, 90));
  case Role::OnErrorContainer: return onSpec(error, Role::ErrorContainer, 4.5);

  case Role::Count: break;
  }
  return surfaceSpec(0, 0, 0, 0, 1);
}

double RoleSolver::tone(Role role)
{
  std::optional<double>& cachedTone = m_tones[static_cast<size_t>(role)];
  if(!cachedTone)
    cachedTone = solveTone(spec(role));
  return *cachedTone;
}

// dynamic_color.ts, ColorCalculationDelegateImpl2025.getTone
double RoleSolver::solveTone(const RoleSpec& roleSpec)
{
  double solvedTone = roleSpec.tone ? *roleSpec.tone : tone(*roleSpec.background);

  if(roleSpec.toneDelta) {
    const double limit = tone(roleSpec.toneDelta->reference) + roleSpec.toneDelta->delta;
    if(roleSpec.toneDelta->exact)
      solvedTone = clampTone(0, 100, limit);
    else if(roleSpec.toneDelta->delta > 0)
      solvedTone = clampTone(limit, 100, solvedTone);
    else
      solvedTone = clampTone(0, limit, solvedTone);
  }
  if(roleSpec.contrastRatio <= 0)
    return solvedTone;

  // lowered contrast moves the tone to the bare minimum; otherwise what is good enough stays
  const double backgroundTone = tone(*roleSpec.background);
  const double ratio = contrastCurve(roleSpec.contrastRatio).get(m_scheme.contrast_level);
  if(mcu::RatioOfTones(backgroundTone, solvedTone) < ratio || m_scheme.contrast_level < 0)
    solvedTone = mcu::ForegroundTone(backgroundTone, ratio);

  if(roleSpec.isBackground)
    solvedTone = solvedTone >= 57 ? clampTone(65, 100, solvedTone) : clampTone(0, 49, solvedTone);
  return solvedTone;
}

static mcu::Argb averageColor(mcu::Argb first, mcu::Argb second)
{
  const auto average = [](int firstChannel, int secondChannel) { return (firstChannel + secondChannel + 1) / 2; };
  return mcu::ArgbFromRgb(average(mcu::RedFromInt(first), mcu::RedFromInt(second)),
      average(mcu::GreenFromInt(first), mcu::GreenFromInt(second)),
      average(mcu::BlueFromInt(first), mcu::BlueFromInt(second)));
}

mcu::Argb RoleSolver::color(Role role)
{
  const RoleSpec roleSpec = spec(role);
  const double roleTone = tone(role);
  const double hue = roleSpec.palette->get_hue();
  const double chroma = roleSpec.palette->get_chroma() * roleSpec.chromaMultiplier;
  // the C++ port's TonalPalette lacks upstream's exception: a yellow of tone 99 is mixed from 98 and 100
  if(roleTone == 99 && isYellow(hue))
    return averageColor(Hct(hue, chroma, 98).ToInt(), Hct(hue, chroma, 100).ToInt());
  return Hct(hue, chroma, roleTone).ToInt();
}

}  // namespace

RoleColors roleColors2025(const DynamicScheme& scheme)
{
  RoleSolver solver(scheme);
  RoleColors colors;
  for(int i = 0; i < ROLE_COUNT; ++i)
    colors[i] = solver.color(static_cast<Role>(i));
  return colors;
}

}  // namespace sumi
