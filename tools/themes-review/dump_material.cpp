// Dumps Material (material-color-utilities) scheme roles as JSON for the themes review.
// Analysis only.  From the repo root (after `git submodule update --init material-color-utilities`):
//   g++ -std=c++17 -O1 -include optional -I material-color-utilities -I sumi-qt/absl-shim \
//       tools/themes-review/dump_material.cpp $(ls material-color-utilities/cpp/{cam,contrast,dislike,\
//       dynamiccolor,palettes,scheme,temperature,utils}/*.cc material-color-utilities/cpp/quantize/lab.cc \
//       | grep -v _test) -o /tmp/dump_material && /tmp/dump_material 2EA3CF > material.json

#include <stdio.h>
#include <stdlib.h>
#include "cpp/scheme/scheme_tonal_spot.h"
#include "cpp/dynamiccolor/material_dynamic_colors.h"
#include "cpp/palettes/tones.h"

namespace mcu = material_color_utilities;

int main(int argc, char** argv)
{
  unsigned seedRgb = argc > 1 ? unsigned(strtoul(argv[1], NULL, 16)) : 0x2EA3CF;
  mcu::Argb seed = 0xFF000000u | seedRgb;
  printf("{");
  for(int dark = 0; dark < 2; ++dark) {
    mcu::SchemeTonalSpot scheme(mcu::Hct(seed), dark != 0, 0.0);
    printf("\"%s\":{", dark ? "dark" : "light");
#define ROLE(name) printf("\"" #name "\":\"#%06x\",", mcu::MaterialDynamicColors::name().GetArgb(scheme) & 0xFFFFFF);
    ROLE(Surface) ROLE(SurfaceContainer) ROLE(SurfaceContainerHigh) ROLE(OnSurface) ROLE(OnSurfaceVariant)
    ROLE(Outline) ROLE(OutlineVariant) ROLE(Primary) ROLE(PrimaryContainer) ROLE(Secondary)
    ROLE(SecondaryContainer) ROLE(Tertiary) ROLE(TertiaryContainer) ROLE(Error)
#undef ROLE
    printf("\"seedHue\":%g,\"seedChroma\":%g}%s", mcu::Hct(seed).get_hue(), mcu::Hct(seed).get_chroma(),
           dark ? "" : ",");
  }
  printf("}\n");
  return 0;
}
