// Prototype "material-ink": Material's own recipe for extra brand colors (harmonize a fixed design color
//  toward the seed, then take tone 40 on light / tone 80 on dark of a chroma-48 tonal palette), applied to
//  a note-taking ink set.  Analysis only - see docs/agent/themes-review.md.  Build like dump_material.cpp:
//   g++ -std=c++17 -O1 -include optional -I material-color-utilities -I sumi-qt/absl-shim \
//       tools/themes-review/dump_material_inks.cpp <the same MCU sources plus cpp/blend/blend.cc> -o /tmp/mi
//   /tmp/mi SEEDHEX [chroma] > inks.json

#include <stdio.h>
#include <stdlib.h>
#include "cpp/blend/blend.h"
#include "cpp/cam/hct.h"
#include "cpp/palettes/tones.h"
#include "cpp/scheme/scheme_tonal_spot.h"
#include "cpp/dynamiccolor/material_dynamic_colors.h"

namespace mcu = material_color_utilities;

// design colors: the note-taking set, as Tailwind-600-like anchors (only their hue survives)
static const struct { const char* name; unsigned rgb; } kAnchors[] = {
  { "blue", 0x2563eb }, { "red", 0xdc2626 }, { "green", 0x16a34a }, { "orange", 0xea580c },
  { "purple", 0x9333ea }, { "teal", 0x0d9488 }, { "pink", 0xdb2777 }, { "brown", 0x92400e },
};

int main(int argc, char** argv)
{
  unsigned seedRgb = argc > 1 ? unsigned(strtoul(argv[1], NULL, 16)) : 0x2EA3CF;
  double chroma = argc > 2 ? atof(argv[2]) : 48.0;
  mcu::Argb seed = 0xFF000000u | seedRgb;
  printf("{\"seed\":\"#%06x\",", seedRgb);
  for(int dark = 0; dark < 2; ++dark) {
    mcu::SchemeTonalSpot scheme(mcu::Hct(seed), dark != 0, 0.0);
    printf("\"%s\":{\"surface\":\"#%06x\",\"onSurface\":\"#%06x\",\"outlineVariant\":\"#%06x\","
           "\"primary\":\"#%06x\",\"surfaceContainer\":\"#%06x\",\"inks\":[",
           dark ? "dark" : "light",
           mcu::MaterialDynamicColors::Surface().GetArgb(scheme) & 0xFFFFFF,
           mcu::MaterialDynamicColors::OnSurface().GetArgb(scheme) & 0xFFFFFF,
           mcu::MaterialDynamicColors::OutlineVariant().GetArgb(scheme) & 0xFFFFFF,
           mcu::MaterialDynamicColors::Primary().GetArgb(scheme) & 0xFFFFFF,
           mcu::MaterialDynamicColors::SurfaceContainer().GetArgb(scheme) & 0xFFFFFF);
    int count = int(sizeof(kAnchors)/sizeof(kAnchors[0]));
    for(int i = 0; i < count; ++i) {
      mcu::Argb harmonized = mcu::BlendHarmonize(0xFF000000u | kAnchors[i].rgb, seed);
      mcu::Hct hct(harmonized);
      // brown is a dark, low-chroma orange: it gets its own tone and chroma
      bool brown = kAnchors[i].rgb == 0x92400e;
      mcu::TonalPalette palette(hct.get_hue(), brown ? chroma * 0.6 : chroma);
      double tone = dark ? (brown ? 70 : 80) : (brown ? 30 : 40);
      printf("{\"name\":\"%s\",\"ink\":\"#%06x\",\"emph\":\"#%06x\",\"hl\":\"#%06x\"}%s", kAnchors[i].name,
             palette.get(tone) & 0xFFFFFF, palette.get(dark ? tone + 10 : tone - 10) & 0xFFFFFF,
             palette.get(dark ? 30 : 90) & 0xFFFFFF, i + 1 < count ? "," : "");
    }
    printf("]}%s", dark ? "" : ",");
  }
  printf("}\n");
  return 0;
}
