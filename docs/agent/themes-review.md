# Themes review (Dec 2026): is cusp-walk-1 a good way to do it?

A research note, not a spec. Question asked: *"Did we make it too many colors? Is the algorithm good?
These colors sort of match but not as much as I'd like."* Nothing in production code was changed. The
scripts behind every number here are in `tools/themes-review/`, and the commands to rerun them are at the end.

## Verdict

**Keep the infrastructure. Replace the generator for new documents.** The storage model is sound and
worth keeping: literal stroke colours, a recipe plus a string generator id, frozen generators with golden
tables, restyle as one undo step, `ColorRef` slots, and `ThemeChangedItem`. The *generator* is the weak
part. It keeps the legibility promise it was built for (every ink reaches its contrast floor), but four
of its design choices work against cohesion:

- it rotates a rainbow from a seed that every theme fixes at 218;
- every ink sits at the edge of the gamut;
- lightness is whatever the contrast walk happens to give;
- there are 12 families, so adjacent ones blur.

On top of that, the paper, the ruling and the inks take nothing from the Qt UI's Material scheme.
"Sort of matches" is accurate: every colour is legible, but nothing ties the set together or to the
window around it.

Recommended: a new generator, called `tonal-ink-1` below. It has 8 named inks plus the neutral, one
lightness and one chroma target per theme, and the hues lean toward the seed instead of rotating with
it. The paper, rule and neutral take their tint from the same seed as the UI. Ship it under a new id;
`cusp-walk-1` stays as it is for every existing document.

## How cusp-walk-1 works (one paragraph)

The generator places `families` (12) hues at `seed + i*30°`, each with ±11° of deterministic jitter.
Family 0 is not jittered. For each hue it starts at the gamut cusp, steps `depth` away from the paper,
then keeps stepping in L until the WCAG contrast reaches `minContrast`. Chroma is then
`vividness × maxChroma(L, h)`, a fraction of the gamut edge. Paper is OKLCh(paperL, ≤0.022, **hue 80**),
the rule is OKLCh(≈0.69, 0.045, **hue 250**), and the neutral is pure black or pure white. The 12
shipped themes all use **seed 218** and vary vividness, depth, contrast and paper tint.

## Measurements

Source: `dump_palettes.cpp`, which links the real `ulib/palettegen.cpp`, so these are the exact shipped
colours. They are measured by `analyze.py`. dE is OKLab Euclidean distance; about 0.02 is a just-noticeable
difference for flat patches, and thin strokes need a good deal more. "Row" means the default toolbar row
(`defaultThemeSwatches()`: the neutral plus families 0, 2, 4, 7 and 9). CVD is the Machado 2009 simulation
at full severity.

| palette | ink L range | ink C range | contrast on paper | min dE (12) | pairs < 0.06 | row min dE | row, deuteranopia |
|---|---|---|---|---|---|---|---|
| bright / light | 0.49-0.67 | 0.113-0.284 | 3.0-7.1 | 0.042 | 1 | 0.131 | **0.025** |
| bright / dark | **0.53-0.95** | 0.123-0.280 | **3.4-18.4** | 0.066 | 0 | 0.164 | 0.127 |
| ink / light | 0.31-0.56 | 0.091-0.189 | 4.5-13.7 | 0.034 | 4 | 0.104 | 0.016 |
| slate / light | 0.39-0.55 | 0.087-0.221 | 4.0-8.2 | 0.031 | 2 | 0.100 | 0.022 |
| sepia / light | 0.29-0.51 | 0.081-0.175 | 4.5-11.7 | 0.030 | 5 | 0.093 | 0.019 |
| sepia / dark | 0.73-0.95 | 0.034-0.188 | 7.8-17.0 | 0.032 | 6 | 0.059 | 0.055 |

All 24 theme/mode combinations and the seed sweep are in `analysis.txt` (see Files). In deuteranopia,
**10-20 of the 66 family pairs** fall below 0.06 on light paper.

The UI chrome measures as follows. It is Material TonalSpot from `#2EA3CF`, dumped by `dump_material.cpp`
through the real material-color-utilities.

| role | light (L / C / h) | dark (L / C / h) |
|---|---|---|
| Surface | 0.983 / 0.007 / 248 | 0.187 / 0.010 / 234 |
| OnSurface | 0.223 / 0.010 / 234 | 0.914 / 0.007 / 248 |
| Primary | 0.478 / 0.086 / 228 | 0.822 / 0.083 / 231 |
| cusp-walk-1 paper | 0.99 / 0.008 / **74** | **0.10** / 0.006 / 73 |

## Findings: why it "sort of" matches

**1. Nothing ties the page to the UI.** The light paper's hue is 74-81 (warm) while every UI surface is
at 234-248 (cool), so a warm page sits in a cool frame. The dark paper is L 0.10 (`#040302`) inside a
UI surface at L 0.19: a black hole in a blue-grey frame (`01-current-themes.png`, dark column). The rule
is a fixed blue (hue 250) on every paper, including sepia and cream. The document seed (218) and the UI
seed (OKLCh 228) were chosen separately and only agree by accident. The UI seed is never set from
anywhere: `MaterialColors::m_seed` is the constant `#2EA3CF`.

**2. The inks sit at the gamut edge, roughly 2-3× the UI's chroma.** cusp-walk-1 sets chroma as a fraction
of each hue's maximum, so within one palette chroma runs from 0.11 (teal) to 0.28 (violet). The light inks
`#f500b4`, `#f50054`, `#f53c00` and `#6900f2` are display neon. The UI's most colourful role, Primary, is
C 0.086. Material, Radix and Tailwind all keep text colours consistent in weight across hues, and
Material keeps them far below the gamut edge. The *chroma budget* in themes.md (vividness ≥ 0.90) is
what forces this: 12 families 30° apart can only be told apart if each is as saturated as possible.
**The family count is what forces the neon.**

**3. Lightness, and so visual weight, is not controlled.** "Lightness is never chosen" guarantees a
*minimum* contrast and nothing more:

- On light paper, contrast runs from 3.0 to 7.1. Violet stays dark at 7:1 while the rest stop at 3:1.
- On dark paper, L runs from 0.53 to 0.95 and contrast from 3.4 to 18.4. Yellow and green glow at 18:1
  next to a violet at 3.4:1 (`07-lightness-chroma-by-hue.png`, panel 2).

Uneven weight is the biggest single reason a set of colours does not read as one set. It is also why
the dark variants clamp onto their bases in dark mode.

**4. Twelve families is too many, and they are not 12 different colours.** Equal OKLCh steps are not
equal steps between colour categories:

- At seed 218 the jitter puts violet (288°) and purple (300°) 12° apart, and gives two olives (107°, 122°).
- There is no true blue (about 262°) and no plain red (about 27°).
- Yellow cannot exist as ink on white, so it becomes olive or mustard.
- The minimum pairwise dE on light paper is 0.030-0.042.
- With deuteranopia, a quarter of all pairs collapse.

The themes collapse the same way:

- **Slate and Graphite have the same inks** (mean dE 0.003), and so do **Cream and Cool** (0.007).
  Each pair differs only in paper.
- Bold sits at 0.009-0.011 from both Slate and Graphite.

So 12 themes are really about 8 ink characters, multiplied by a paper tint.

**5. The default toolbar row has no red, no green and no blue.** At seed 218, families 0, 2, 4, 7 and 9
are cyan, violet, magenta, amber and olive (`06-default-row-cvd.png`, top row). Red, blue and green are
the three colours note-takers actually reach for. With deuteranopia the row falls to dE 0.025, so two
swatches look the same.

**6. The seed does nothing, by construction.** themes.md already measured this, and it is why hue was
dropped as a theme axis. It is a consequence of rotating a full wheel: moving every hue by the same
amount leaves the set looking the same. Seed 0 and seed 218 are a mean dE of 0.043 apart, about one
adjacent-family gap (`02-current-seeds.png`). A seed can only matter if the hues stay put and the seed
pulls on them. That is how Material harmonizes extra colours.

**What is good and should survive:**

- The OKLCh basis.
- A contrast floor checked against the actual paper.
- Black and white exempt from theming.
- Deterministic generation (no RNG), the cusp table literal, string ids, frozen generators with golden tables.
- Literal stroke colours.
- Restyle by exact membership.
- `ColorRef` slots.
- Mirroring dark mode through one code path.

## Against good practice

- **Material dynamic colour** chooses *tone* (HCT tone is CIELAB L\*, so it fixes luminance), not hue. All
  accent roles sit at the same tone (40 on light, 80 on dark), so contrast is the same by construction.
  Chroma is fixed per palette (TonalSpot: primary 36, tertiary 24, neutrals 4-8 in HCT units). Extra brand
  colours are *harmonized*: rotated toward the source hue by half the difference, at most 15°. Neutrals
  carry the seed hue at very low chroma, which is why the chrome looks tinted. cusp-walk-1 does the
  opposite on each point: it fixes hue spacing, lets lightness float, and pushes chroma to the maximum.
- **Radix and Tailwind (v4 is OKLCH)** use hand-tuned 12-step scales per hue. Lightness at a given step is
  nearly constant across hues; chroma varies by hue, close to the gamut edge for the 500-600 steps. For
  example, Tailwind blue-600 is OKLCh 0.55 / 0.22 / 263 and red-600 is 0.58 / 0.22 / 27. The lesson
  is to fix L per role and let C follow what each hue can hold, but use one *step* for all text inks.
- **Note apps (from memory, not re-verified for this review).** GoodNotes, Notability, Apple
  Notes/Freeform and Samsung Notes ship a fixed, curated pen palette: a short default row (black, blue,
  red and a few more) and a larger preset grid. Paper colour is a separate choice. None of them derive
  inks from a theme. What makes their sets feel cohesive is the curation: named hues with similar
  weight. Sumi's extra is the theme, and that is worth keeping as long as the base set is curated.
- **How many colours.** For categorical colours on thin lines, practice tops out at 8-10: Okabe-Ito has 8
  colourblind-safe colours, Tableau 10, and English has 11 basic colour terms. Twelve hue families plus
  white or black is beyond what can be told apart as 3px strokes, as finding 4 measures.

## Prototypes

**A. `tonal-ink`** (`tools/themes-review/proto_gen.py`) answers findings 1-6 one at a time:

- **Eight named anchors:** blue 262, red 27, green 150, orange 58, purple 305, teal 195, pink 350,
  and brown (hue 50, darker and with lower chroma), plus the neutral.
- **One ink L per theme and side of paper.** Bright uses 0.55 on light paper and 0.80 on dark. There is
  a small *deliberate* ladder on top (±0.02-0.09: red darker, orange lighter, purple darkest) so that
  red, green and orange stay apart for deuteranopes. With one exact L they collapse, because CVD keeps
  only the blue-yellow axis and lightness.
- **One chroma target** (0.19 light / 0.15 dark for Bright), capped by the gamut.
- **Harmony:** each anchor turns toward the seed by half the distance, at most 15°.
- **The paper takes the seed's hue** at C 0.006 by default, or a fixed hue for a "cream" theme. Dark
  paper is at L 0.19, the same as Material's dark surface. The rule takes the paper's hue. The neutral
  is OKLCh(0.22, 0.01, seed), the same as Material OnSurface (0.223 / 0.010 / 234).
- The **default row** is the neutral plus blue, red, green, orange and purple.

**B. `material-ink`** (`dump_material_inks.cpp`) is Material's own recipe for extra colours: harmonize
a fixed anchor, then take HCT tone 40 on light and 80 on dark at chroma 48. The paper is Material
Surface. By construction it matches the UI perfectly. It shows what happens if Material is taken
literally.

| | ink L | ink C | contrast | min dE (inks) | row min dE | row, deuteranopia | row, protanopia |
|---|---|---|---|---|---|---|---|
| cusp-walk-1 bright / light (12) | 0.49-0.67 | 0.11-0.28 | 3.0-7.1 | 0.042 | 0.131 | 0.025 | 0.037 |
| **tonal-ink bright / light (8)** | 0.43-0.62 | 0.10-0.19 | 3.6-8.0 | **0.087** | **0.171** | **0.063** | **0.079** |
| cusp-walk-1 bright / dark (12) | 0.53-0.95 | 0.12-0.28 | 3.4-18.4 | 0.066 | 0.164 | 0.127 | 0.122 |
| **tonal-ink bright / dark (8)** | 0.68-0.87 | 0.08-0.15 | 6.3-12.3 | **0.090** | 0.125 | 0.062 | 0.048 |
| material-ink, light (8) | 0.40-0.50 | 0.08-0.13 | 6.1-8.9 | **0.036** | 0.036 | 0.017 | 0.022 |

- **Across five seeds, tonal-ink keeps a minimum dE of 0.084-0.106** (`04-proto-tonal-ink-seeds.png`).
  The seed now visibly changes the page, the rule, the neutral and the lean of every ink. Red, green and
  blue stay red, green and blue.
- **Material-ink fails.** At tone 40 and chroma 48, red, orange and brown converge on brick, with dE
  down to 0.013 at a red seed (`05-proto-material-ink.png`). Tone 40 is too dark and too muted to keep
  warm hues apart. Material's tones are right for UI roles but too narrow a band for 8 inks. Tonal-ink
  takes Material's *structure* (fixed weight, harmonize, tinted neutrals) and keeps more chroma and a
  lightness ladder.
- Tonal-ink's light orange lands at 3.6:1. A production version should keep cusp-walk-1's walk as a
  *guard* (step L until the floor is met) rather than as the thing that chooses L, with a floor of about
  4.5 for ink on light paper.

## Recommendation

1. **Replace the generator, not the system.** Append `tonal-ink-1` to `s_paletteGens`. It becomes
   `defaultPaletteGen()` for new documents, and `cusp-walk-1` stays as it is for every existing one.
   Give it its own golden table in `colortest.cpp`.
2. **Number of colours: 8 inks plus the neutral.** The default row has 6: the neutral, blue, red, green,
   orange and purple. The `+` grid shows all 9 bases, plus one row of "emphasis" (dark) variants. The
   current clamp problem does not apply, because the inks now sit mid-band with room on both sides.
   Teal, pink and brown are the second tier.
3. **Cut the themes from 12 to about 4 ink characters.** For example Bright, Ink (deep), Soft and Pastel.
   Make **paper a separate axis**: seed-tinted, white, cream or grey. That covers everything the current
   12 do; Slate, Graphite, Cool and Cream are already only paper.
4. **One seed for the document and the UI.** Feed `MaterialColors.seed` and the generator the same seed,
   so the chrome's tinted neutrals, the paper tint, the rule and the ink harmony all point the same way.
   This is the single biggest "matches more" lever, and it costs nothing in legibility. Who owns the
   seed is a decision for you (see the open questions).
5. **Keep legibility as a tested property.** In `colortest.cpp`, test per theme and side:
   - every ink at ≥ 4.5:1 on light paper and ≥ 4.5:1 on dark;
   - the default row's minimum dE ≥ 0.10 with normal vision;
   - ≥ 0.045 under the deuteranopia and protanopia simulations;
   - ink L standard deviation ≤ 0.06, the cohesion property cusp-walk-1 lacks.

## Migration constraints (what a new id has to handle)

- **Existing documents never change.** Strokes are literal, and the recipe stores `gen="cusp-walk-1"`
  explicitly (`setThemeRecipe()` always writes it). A document that was never themed *inherits the global
  recipe*. Before the default moves, every inheriting document must be pinned to `cusp-walk-1`, or it
  will pick up the new palette in the picker. Its strokes stay literal, so only the picker changes.
- **The `ColorRef` invariant breaks.** colorref.h states that every theme "has the same family count and
  seed, so index i is the same tone in each". With two generators, slot 9 means olive in one document and
  nothing at all in an 8-family document; `entry()` clamps it to the last family. Slots need a *stable
  key*. Options:
  - the anchor name ("red") for `tonal-ink-1`, with a fixed 12→8 table for `cusp-walk-1` ordinals
    (cyan→teal, azure→blue, violet and purple→purple, magenta→pink, rose and red-orange→red,
    amber→orange, olive→brown, yellow-green and green→green, teal→teal);
  - or resolve a slot across generators by nearest hue.

  Either way, `savedSwatches` needs a format bump that old builds read as literals.
- **`mapFrom()` across generators.** Proportional ordinal mapping is correct within one generator and
  meaningless across two: cusp-walk-1's family 0 is the seed cyan, while tonal-ink-1's is blue. A
  restyle from cusp-walk-1 to tonal-ink-1 should match by the same 12→8 table or by the nearest anchor.
  It is necessarily many-to-one. That is acceptable for an explicit, undoable restyle, but the dialog
  should say so.
- **The theme table is per generator.** `paletteThemeIndexOf()` and `PaletteTheme` assume one field set.
  The new generator has different knobs (ink L, chroma, paper hue), so it needs its own table, or a
  generator field on `PaletteTheme`.
- **The marker.** `vividMarker(hl, recipe.vividness)` reads a cusp-walk-1 field. The new generator needs
  an equivalent, or should store its highlighter colours in their final form.
- **Night mode** (`paperL → 1 - paperL` plus `mapFrom`) stays within one generator, so it is fine if
  tonal-ink-1 mirrors through the same path.
- **Sync and older builds.** An unknown id already degrades safely: literal rendering, a fallback picker,
  and the id preserved on save. A peer on an older build sees the right strokes but offers cusp-walk-1
  swatches.
- `referencePalette()` and `__inkbase` stay on cusp-walk-1 forever. Do not move them.

## Open questions for you

1. **Who owns the seed?** Either a fixed app accent (today's `#2EA3CF`, so every document's paper and
   inks lean the same way), or each document's theme, so the UI recolours per tab like Material You.
   The second matches more but makes tab switches visibly repaint the chrome.
2. **Pure black neutral or tinted?** The current exemption ("people write black on white") is sensible.
   Tonal-ink's tinted near-black (L 0.22) matches the UI. It could be a per-theme choice.
3. **Is 8 enough, or 8 plus a "more colours" tier** (teal, pink, brown, grey, navy) in the grid only?
4. **Should existing documents be offered a one-time "update to the new palette"** (a restyle across
   generators), or just keep cusp-walk-1 quietly?
5. **Dark paper at L 0.19**, matching the UI surface, **or keep near-black L 0.10** for OLED and contrast?

## Files

Sheets, in `/tmp/claude-1000/-home-jan-Documents-AppDev-Write/f8b0734a-75ab-5d8b-a1d0-60f5b00de3c7/scratchpad/themes/`.
That is a scratch directory; rerun the commands below if it has been cleared.

| file | shows |
|---|---|
| `01-current-themes.png` | six current themes, light and dark, as strokes inside the Qt UI chrome |
| `02-current-seeds.png` | six seeds on the default recipe: only family 0 moves |
| `03-proto-tonal-ink-themes.png` | tonal-ink, four themes, light and dark, at the UI seed |
| `04-proto-tonal-ink-seeds.png` | tonal-ink across five seeds, each inside Material chrome from the same seed |
| `05-proto-material-ink.png` | material-ink: cohesive, but red, orange and brown collapse |
| `06-default-row-cvd.png` | default toolbar rows: normal vision, deuteranopia, protanopia |
| `07-lightness-chroma-by-hue.png` | ink L and C against hue for each generator |
| `analysis.txt` | the full measurement table, all 24 theme/mode combinations plus the seed sweep |

To reproduce, run from the repo root. The ulib and material-color-utilities submodules must be
initialised; no GL or app build is needed.

```
S=<scratch dir>; mkdir -p $S
g++ -std=c++14 -O2 -DNDEBUG -I . tools/themes-review/dump_palettes.cpp ulib/oklab.cpp ulib/palettegen.cpp \
    ulib/geom.cpp -o $S/dump_palettes && $S/dump_palettes > $S/palettes.json
MCU=$(ls material-color-utilities/cpp/{blend,cam,contrast,dislike,dynamiccolor,palettes,scheme,temperature,utils}/*.cc \
      material-color-utilities/cpp/quantize/lab.cc | grep -v _test)
g++ -std=c++17 -O1 -include optional -I material-color-utilities -I sumi-qt/absl-shim \
    tools/themes-review/dump_material.cpp $MCU -o $S/dump_material && $S/dump_material 2EA3CF > $S/material.json
g++ -std=c++17 -O1 -include optional -I material-color-utilities -I sumi-qt/absl-shim \
    tools/themes-review/dump_material_inks.cpp $MCU -o $S/mi
for seed in 2EA3CF C0504D 4F8A3C 8E5BB5 B58A4F; do $S/mi $seed > $S/mi_$seed.json; done
python3 tools/themes-review/analyze.py $S/palettes.json $S/material.json > $S/analysis.txt
python3 tools/themes-review/render.py $S
```
