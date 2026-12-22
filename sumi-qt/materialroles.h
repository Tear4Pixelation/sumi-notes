#pragma once

// Material 3 color roles from a seed color, as plain ARGB integers: the one entry point to Google's
//  material-color-utilities (submodule) for both color specs.  No Qt and no Sumi core here, so either
//  frontend can link it (with the submodule's C++ sources).  See docs/agent/material-colors.md.

#include <array>
#include <cstdint>

#include "cpp/dynamiccolor/variant.h"

namespace sumi {

// X(QML name, library name): every role the UI can use, the same names in both specs
#define SUMI_MATERIAL_ROLES(X) \
  X(background, Background) X(onBackground, OnBackground) \
  X(surface, Surface) X(surfaceDim, SurfaceDim) X(surfaceBright, SurfaceBright) \
  X(surfaceContainerLowest, SurfaceContainerLowest) X(surfaceContainerLow, SurfaceContainerLow) \
  X(surfaceContainer, SurfaceContainer) X(surfaceContainerHigh, SurfaceContainerHigh) \
  X(surfaceContainerHighest, SurfaceContainerHighest) X(onSurface, OnSurface) \
  X(surfaceVariant, SurfaceVariant) X(onSurfaceVariant, OnSurfaceVariant) \
  X(inverseSurface, InverseSurface) X(inverseOnSurface, InverseOnSurface) \
  X(outline, Outline) X(outlineVariant, OutlineVariant) \
  X(shadow, Shadow) X(scrim, Scrim) X(surfaceTint, SurfaceTint) \
  X(primary, Primary) X(onPrimary, OnPrimary) \
  X(primaryContainer, PrimaryContainer) X(onPrimaryContainer, OnPrimaryContainer) \
  X(inversePrimary, InversePrimary) \
  X(secondary, Secondary) X(onSecondary, OnSecondary) \
  X(secondaryContainer, SecondaryContainer) X(onSecondaryContainer, OnSecondaryContainer) \
  X(tertiary, Tertiary) X(onTertiary, OnTertiary) \
  X(tertiaryContainer, TertiaryContainer) X(onTertiaryContainer, OnTertiaryContainer) \
  X(error, Error) X(onError, OnError) \
  X(errorContainer, ErrorContainer) X(onErrorContainer, OnErrorContainer) \
  X(primaryFixed, PrimaryFixed) X(primaryFixedDim, PrimaryFixedDim) \
  X(onPrimaryFixed, OnPrimaryFixed) X(onPrimaryFixedVariant, OnPrimaryFixedVariant) \
  X(secondaryFixed, SecondaryFixed) X(secondaryFixedDim, SecondaryFixedDim) \
  X(onSecondaryFixed, OnSecondaryFixed) X(onSecondaryFixedVariant, OnSecondaryFixedVariant) \
  X(tertiaryFixed, TertiaryFixed) X(tertiaryFixedDim, TertiaryFixedDim) \
  X(onTertiaryFixed, OnTertiaryFixed) X(onTertiaryFixedVariant, OnTertiaryFixedVariant)

enum class Role {
#define SUMI_ROLE_ENUM(name, libraryName) libraryName,
  SUMI_MATERIAL_ROLES(SUMI_ROLE_ENUM)
#undef SUMI_ROLE_ENUM
  Count
};

constexpr int ROLE_COUNT = static_cast<int>(Role::Count);

using RoleColors = std::array<uint32_t, ROLE_COUNT>;  // 0xAARRGGBB, indexed by Role

enum class ColorSpec { Spec2021, Spec2025 };

// THE switch between the specs: Spec2021 here gives back the colors from before the 2025 port
constexpr ColorSpec ACTIVE_COLOR_SPEC = ColorSpec::Spec2025;

// contrast: -1 (least) .. 0 (as designed) .. 1 (most).  The 2025 spec defines only the Neutral, TonalSpot,
//  Vibrant and Expressive variants; as upstream, the others keep their 2021 colors whatever `spec` says.
RoleColors materialRoleColors(uint32_t seed, material_color_utilities::Variant variant, bool dark,
    double contrast, ColorSpec spec = ACTIVE_COLOR_SPEC);

}  // namespace sumi
