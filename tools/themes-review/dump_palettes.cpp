// Dumps cusp-walk-1 palettes as JSON for the themes review (docs/agent/themes-review.md).
// Analysis only - not part of any build.  From the repo root:
//   g++ -std=c++14 -O2 -DNDEBUG -I . tools/themes-review/dump_palettes.cpp ulib/oklab.cpp \
//       ulib/palettegen.cpp ulib/geom.cpp -o /tmp/dump_palettes && /tmp/dump_palettes > palettes.json

#include <stdio.h>
#include "ulib/palettegen.h"

static void printColor(const char* key, Color color, bool comma = true)
{
  printf("\"%s\":\"#%02x%02x%02x%02x\"%s", key, color.red(), color.green(), color.blue(), color.alpha(),
         comma ? "," : "");
}

static void dumpPalette(const char* label, const PaletteRecipe& recipe, bool comma)
{
  Palette palette;
  generatePalette(recipe, &palette);
  printf("{\"label\":\"%s\",\"seed\":%g,\"vividness\":%g,\"depth\":%g,\"contrast\":%g,\"paperL\":%g,",
         label, double(recipe.seedHue), double(recipe.vividness), double(recipe.depth),
         double(recipe.minContrast), double(recipe.paperL));
  printColor("paper", palette.paper);
  printColor("rule", palette.rule);
  printColor("neutral", palette.neutral);
  printf("\"families\":[");
  for(size_t i = 0; i < palette.families.size(); ++i) {
    const PaletteFamily& family = palette.families[i];
    printf("{\"hue\":%g,", double(family.hue));
    printColor("base", family.base);
    printColor("dark", family.dark);
    printColor("hl", family.hl, false);
    printf("}%s", i + 1 < palette.families.size() ? "," : "");
  }
  printf("]}%s\n", comma ? "," : "");
}

int main()
{
  printf("[\n");
  char label[128];
  for(int themeIndex = 0; themeIndex < paletteThemeCount(); ++themeIndex) {
    const PaletteTheme* theme = paletteThemeByIndex(themeIndex);
    for(int dark = 0; dark < 2; ++dark) {
      snprintf(label, sizeof(label), "%s/%s", theme->id, dark ? "dark" : "light");
      dumpPalette(label, paletteThemeRecipe(*theme, dark != 0), true);
    }
  }
  // seed sweep on the default theme ("bright" is index 0; use the struct defaults instead, i.e. the
  //  recipe a never-themed document inherits)
  const real seeds[] = { 0, 30, 60, 120, 218, 280, 330 };
  for(size_t seedIndex = 0; seedIndex < sizeof(seeds)/sizeof(seeds[0]); ++seedIndex) {
    for(int dark = 0; dark < 2; ++dark) {
      PaletteRecipe recipe;
      recipe.gen = "cusp-walk-1";
      recipe.seedHue = seeds[seedIndex];
      if(dark) recipe.paperL = 0.10;
      snprintf(label, sizeof(label), "default-seed%g/%s", double(seeds[seedIndex]), dark ? "dark" : "light");
      bool last = seedIndex + 1 == sizeof(seeds)/sizeof(seeds[0]) && dark;
      dumpPalette(label, recipe, !last);
    }
  }
  printf("]\n");
  return 0;
}
