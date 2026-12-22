// Tests of the Qt UI's Material color roles (sumi-qt/materialroles.cpp and the port of Google's 2025 color
//  spec in sumi-qt/colorspec2025.cpp; docs/agent/material-colors.md).  No Qt, no core, no GL:
//
//   g++ -std=c++17 -O2 -include optional -I sumi-qt/absl-shim -I material-color-utilities -I sumi-qt
//       scribbletest/materialcolortest.cpp sumi-qt/materialroles.cpp sumi-qt/colorspec2025.cpp
//       $(find material-color-utilities/cpp/{cam,contrast,dislike,dynamiccolor,palettes,scheme,temperature,utils}
//       -name '*.cc' ! -name '*_test.cc') material-color-utilities/cpp/quantize/lab.cc
//       -o materialcolortest && ./materialcolortest
//   (one command, run from the repo root in bash or zsh)
//
// Arguments: the file of expected values (default scribbletest/materialcolor_ref.txt, written by Google's
//  TypeScript implementation through materialcolor_ref.ts), then `2021` to compare that spec's colors instead,
//  which must fail.  Exits with the number of failed checks, at most 100.

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "materialroles.h"

using sumi::ColorSpec;
using sumi::Role;
using sumi::RoleColors;
using material_color_utilities::Variant;

static int failures = 0;

static const char* roleNames[] = {
#define ROLE_NAME(name, libraryName) #name,
  SUMI_MATERIAL_ROLES(ROLE_NAME)
#undef ROLE_NAME
};

static const char* variantNames[] = {"Monochrome", "Neutral", "TonalSpot", "Vibrant", "Expressive", "Fidelity",
    "Content", "Rainbow", "FruitSalad"};

static void fail(const std::string& message)
{
  if(++failures <= 20)
    printf("FAIL: %s\n", message.c_str());
}

static void compareWithReference(const char* referencePath, ColorSpec spec)
{
  std::ifstream referenceFile(referencePath);
  std::string line;
  std::getline(referenceFile, line);  // comment
  std::getline(referenceFile, line);
  std::istringstream header(line);
  std::string word;
  for(int i = 0; i < 4; ++i)
    header >> word;
  for(const char* roleName : roleNames) {
    if(!(header >> word) || word != roleName)
      return fail(std::string("reference file lacks the role ") + roleName);
  }

  int schemeCount = 0, wrongColors = 0;
  while(std::getline(referenceFile, line)) {
    std::istringstream fields(line);
    int variant = 0, dark = 0;
    double contrast = 0;
    uint32_t seed = 0;
    fields >> variant >> dark >> contrast >> std::hex >> seed;
    const RoleColors colors = sumi::materialRoleColors(seed, static_cast<Variant>(variant), dark, contrast, spec);
    for(int i = 0; i < sumi::ROLE_COUNT; ++i) {
      uint32_t expected = 0;
      if(!(fields >> expected))
        return fail("reference line too short: " + line.substr(0, 40));
      if(colors[i] != (0xFF000000u | expected)) {
        char message[200];
        snprintf(message, sizeof(message), "%s %s contrast %g seed %06X %s: expected %06X, got %06X",
            variantNames[variant], dark ? "dark" : "light", contrast, seed, roleNames[i], expected,
            colors[i] & 0xFFFFFF);
        fail(message);
        ++wrongColors;
      }
    }
    ++schemeCount;
  }
  if(schemeCount == 0)
    fail(std::string("no expected values in ") + referencePath);
  printf("%d schemes, %d of %d colors differ from upstream\n", schemeCount, wrongColors,
      schemeCount * sumi::ROLE_COUNT);
}

// The 2025 spec does not define these: upstream falls back to 2021, and so must the port.  Compared with the
//  submodule's own 2021 colors, not with TypeScript's: upstream's two ports disagree on Fidelity and Content
//  (material-colors.md).
static void checkFallback()
{
  for(const Variant variant : {Variant::kMonochrome, Variant::kFidelity, Variant::kContent, Variant::kRainbow,
      Variant::kFruitSalad}) {
    if(sumi::materialRoleColors(0xFF2EA3CF, variant, true, 0, ColorSpec::Spec2025)
        != sumi::materialRoleColors(0xFF2EA3CF, variant, true, 0, ColorSpec::Spec2021))
      fail(std::string("no 2021 fallback for ") + variantNames[static_cast<int>(variant)]);
  }
}

// WCAG 2 contrast ratio
static double luminance(uint32_t color)
{
  const auto linear = [](uint32_t channel) {
    const double value = (channel & 0xFF) / 255.0;
    return value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linear(color >> 16) + 0.7152 * linear(color >> 8) + 0.0722 * linear(color);
}

static double contrastRatio(uint32_t first, uint32_t second)
{
  const double firstLuminance = luminance(first), secondLuminance = luminance(second);
  return (std::max(firstLuminance, secondLuminance) + 0.05) / (std::min(firstLuminance, secondLuminance) + 0.05);
}

// The foreground/background pairs Tokens.qml makes (text and icons 4.5, as WCAG AA for text; outlines and
//  graphics 3), at Sumi's seed.  Both specs' ratios are printed.
struct RolePair { const char* use; Role foreground; Role background; double minimum; };

static const RolePair rolePairs[] = {
  {"toolbar icon, tab text", Role::OnSurfaceVariant, Role::SurfaceContainerHighest, 4.5},
  {"menu label", Role::OnSurface, Role::SurfaceContainerHighest, 4.5},
  {"menu text button", Role::Primary, Role::SurfaceContainerHighest, 4.5},
  {"menu danger", Role::Error, Role::SurfaceContainerHighest, 4.5},
  {"selected tool icon", Role::OnPrimary, Role::Primary, 4.5},
  {"selected tool on toolbar", Role::Primary, Role::SurfaceContainerHighest, 3},
  {"vibrant toolbar icon", Role::OnTertiaryContainer, Role::TertiaryContainer, 4.5},
  {"vibrant selected icon", Role::OnTertiary, Role::Tertiary, 4.5},
  {"history tick, idle", Role::Outline, Role::SurfaceContainerHighest, 3},
  {"current tab, FAB", Role::OnPrimaryContainer, Role::PrimaryContainer, 4.5},
  {"top bar Home", Role::OnSurface, Role::SurfaceContainer, 4.5},
  {"top bar icon", Role::OnSurfaceVariant, Role::SurfaceContainer, 4.5},
  {"scroll indicator", Role::Outline, Role::SurfaceDim, 3},
  {"sidebar row", Role::OnSurface, Role::SurfaceContainer, 4.5},
  {"sidebar subtle", Role::OnSurfaceVariant, Role::SurfaceContainer, 4.5},
  {"sidebar drop target", Role::OnSurface, Role::SecondaryContainer, 4.5},
  {"sidebar drop target, page", Role::OnSurfaceVariant, Role::SecondaryContainer, 3},
  {"home text", Role::OnSurface, Role::Surface, 4.5},
  {"home subtle", Role::OnSurfaceVariant, Role::Surface, 4.5},
  {"list row label", Role::OnSurface, Role::Surface, 4.5},
  {"list row supporting", Role::OnSurfaceVariant, Role::Surface, 4.5},
  {"list row action", Role::Primary, Role::Surface, 4.5},
  {"list row danger", Role::Error, Role::Surface, 4.5},
  {"field outline on a row", Role::Outline, Role::Surface, 3},
  {"slider, switch on a row", Role::Primary, Role::Surface, 3},
  {"search field icon", Role::OnSurface, Role::SurfaceContainerHigh, 4.5},
  {"dialog text", Role::OnSurfaceVariant, Role::SurfaceContainerHigh, 4.5},
  {"dialog action, chip icon", Role::Primary, Role::SurfaceContainerHigh, 4.5},
  {"dialog error", Role::Error, Role::SurfaceContainerHigh, 4.5},
  {"field outline", Role::Outline, Role::SurfaceContainerHigh, 3},
  {"switch off", Role::Outline, Role::SurfaceContainerHighest, 3},
  {"switch off, active", Role::OnSurfaceVariant, Role::SurfaceContainerHighest, 3},
  {"switch on, active", Role::PrimaryContainer, Role::Primary, 3},
  {"settings match", Role::OnTertiaryContainer, Role::TertiaryContainer, 4.5},
  {"unselected choice, chip", Role::OnSecondaryContainer, Role::SecondaryContainer, 4.5},
  {"selected choice", Role::OnSecondary, Role::Secondary, 4.5},
  {"snackbar, tooltip", Role::InverseOnSurface, Role::InverseSurface, 4.5},
};

// Text over a selection (Tokens.textSelection) keeps its color; the selection is primary at this opacity
static const double SELECTION_OPACITY = 0.4;
static const RolePair selectedTextPairs[] = {
  {"selected text, dialog", Role::OnSurface, Role::SurfaceContainerHigh, 4.5},
  {"selected text, row", Role::OnSurface, Role::Surface, 4.5},
  {"selected text, toolbar", Role::OnSurface, Role::SurfaceContainerHighest, 4.5},
};

// `layer` at `opacity` over `base`, blended as Qt Quick does (on the encoded values)
static uint32_t blend(uint32_t base, uint32_t layer, double opacity)
{
  uint32_t result = 0xFF000000;
  for(int shift = 0; shift <= 16; shift += 8) {
    const double value = ((base >> shift) & 0xFF)*(1 - opacity) + ((layer >> shift) & 0xFF)*opacity;
    result |= static_cast<uint32_t>(lround(value)) << shift;
  }
  return result;
}

static void checkPair(const char* use, double minimum, double ratio, const char* state, bool dark)
{
  if(ratio < minimum)
    fail(std::string("contrast too low: ") + use + state + (dark ? ", dark" : ", light"));
}

static void checkContrast(uint32_t seed)
{
  for(const bool dark : {false, true}) {
    const RoleColors colors2021 = sumi::materialRoleColors(seed, Variant::kTonalSpot, dark, 0, ColorSpec::Spec2021);
    const RoleColors colors = sumi::materialRoleColors(seed, Variant::kTonalSpot, dark, 0, ColorSpec::Spec2025);
    const auto ratioIn = [](const RolePair& pair, const RoleColors& scheme) {
      return contrastRatio(scheme[static_cast<int>(pair.foreground)], scheme[static_cast<int>(pair.background)]);
    };
    printf("\ncontrast, TonalSpot %s, seed %06X%17s 2021   2025  hover  press\n", dark ? "dark " : "light",
        seed & 0xFFFFFF, "");
    for(const RolePair& pair : rolePairs) {
      const uint32_t foreground = colors[static_cast<int>(pair.foreground)];
      const uint32_t background = colors[static_cast<int>(pair.background)];
      const double ratio = ratioIn(pair, colors);
      // a state layer is the content's own color over its container: Tokens.hoverStateOpacity, and
      //  pressedStateOpacity / focusStateOpacity.  It lasts as long as the pointer is there, and Material's own
      //  pairs drop below 4.5 under it, so the floor there is the 3:1 of a UI component
      const double hovered = contrastRatio(foreground, blend(background, foreground, 0.08));
      const double pressed = contrastRatio(foreground, blend(background, foreground, 0.10));
      printf("  %-26s min %.1f  %18.2f  %5.2f  %5.2f  %5.2f\n", pair.use, pair.minimum, ratioIn(pair, colors2021),
          ratio, hovered, pressed);
      checkPair(pair.use, pair.minimum, ratio, "", dark);
      if(pair.minimum >= 4.5)
        checkPair(pair.use, 3, pressed, ", pressed", dark);
    }
    for(const RolePair& pair : selectedTextPairs) {
      const uint32_t selection = blend(colors[static_cast<int>(pair.background)],
          colors[static_cast<int>(Role::Primary)], SELECTION_OPACITY);
      const double ratio = contrastRatio(colors[static_cast<int>(pair.foreground)], selection);
      printf("  %-26s min %.1f  %18s  %5.2f\n", pair.use, pair.minimum, "", ratio);
      checkPair(pair.use, pair.minimum, ratio, "", dark);
    }
    // the canvas has to set white paper apart: surface, 1.05 in light, does not
    const double paper = contrastRatio(0xFFFFFFFF, colors[static_cast<int>(Role::SurfaceDim)]);
    printf("  %-26s min %.1f  %18s  %5.2f\n", "white page on the canvas", 1.3, "", paper);
    checkPair("white page on the canvas", 1.3, paper, "", dark);
  }
}

int main(int argc, char* argv[])
{
  const char* referencePath = argc > 1 ? argv[1] : "scribbletest/materialcolor_ref.txt";
  const bool use2021 = argc > 2 && strcmp(argv[2], "2021") == 0;
  compareWithReference(referencePath, use2021 ? ColorSpec::Spec2021 : ColorSpec::Spec2025);
  checkFallback();
  checkContrast(0xFF2EA3CF);

  const auto startTime = std::chrono::steady_clock::now();
  for(int i = 0; i < 100; ++i)
    sumi::materialRoleColors(0xFF2EA3CF, Variant::kTonalSpot, i % 2, 0, ColorSpec::Spec2025);
  const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - startTime;
  printf("\none scheme: %.2f ms\n%d failed checks\n", elapsed.count() / 100, failures);
  return std::min(failures, 100);
}
