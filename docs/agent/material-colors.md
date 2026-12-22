# Material color roles and the 2025 spec (`sumi-qt/materialroles.h`, `colorspec2025.cpp`)

The Qt UI's chrome takes every color from a Material 3 role generated from one seed. Google's
material-color-utilities (submodule) has the 2025 color spec in TypeScript, Kotlin and Java but not in its
C++ port, so Sumi has its own port on top of that C++ code. Role names, the seed (`#2EA3CF`) and the variant
(TonalSpot) did not change, only the generated values. Ink, paper and the OKLCh theme generator
([themes.md](themes.md)) have nothing to do with this.

## Pieces

- `materialroles.h/.cpp` - the role list (`SUMI_MATERIAL_ROLES`), `sumi::Role`, and the one entry point
  `materialRoleColors(seed, variant, dark, contrast, spec)` returning plain ARGB values. No Qt.
  **`ACTIVE_COLOR_SPEC` in that header is the switch**: `Spec2021` gives back the old colors exactly.
- `colorspec2025.h/.cpp` - the port (Apache 2.0, Google's notice kept, marked as modified). It fills the
  library's `DynamicScheme` with the 2025 palettes and solves the tones itself. **Never call a `Get...()` of a
  scheme from `makeScheme2025()`**: those apply the 2021 rules to the 2025 palettes.
- `materialcolors.h/.cpp` - the QML singleton, now only the Qt wrapper.
- All but the wrapper build into the `materialcolor` static target. The submodule is not modified.

## Decisions

- **Phone platform only.** The spec's other platform is a watch. All `s.platform === 'watch'` branches are
  left out, and with them what only they use (`mainTone`, `dimTone`, `containerTone`, second backgrounds).
- **Neutral, TonalSpot, Vibrant and Expressive** are what the 2025 spec defines. Upstream falls back to 2021
  for the others, and so does this. The newer CMF variant (2026 spec) is not ported.
- **No `primaryDim`, `secondaryDim`, `tertiaryDim`, `errorDim`**: new role names in 2025, unused by the UI.
- Restructured, not line by line: one `RoleSpec` per role instead of `DynamicColor` closures, and a
  `ToneDeltaPair` is stored on the role it moves (the accent, at least 5 tones from its container).
- Upstream mixes a yellow of tone 99 from tones 98 and 100; the C++ `TonalPalette` lacks that, so
  `RoleSolver::color()` does it (light Surface with yellow neutrals).
- Cost: about 1.5 ms per scheme at `-O2`, once per theme or input change.

## What changed on screen (TonalSpot, Sumi's seed)

- **Dark surfaces are much darker**: toolbar and tabs `303538` -> `1F272B` (tone 22 -> 15), dialogs
  `262B2E` -> `1A2124`, window frame `1B2023` -> `141A1E`. Neighbouring surfaces are closer. The gray around
  the page is the core's fixed `333333` (`BACKGROUND_COLOR_DARK`), about the toolbars' tone before and now
  clearly lighter than them.
- **The dark accent is paler** (`8CCFF1` -> `A3CCE3`), secondary text dimmer (`C0C7CD` -> `A4ACB2`).
- **Light accent containers are stronger**: current tab and FAB `BFE8FF` -> `A1D9F7`. Light text is softer:
  `171C1F` -> `2B3438`, secondary `40484C` -> `586065`. Light surfaces barely move.
- **Error is less saturated in light, more in dark**: dark `FFB4AB` -> `FA746F`, light `BA1A1A` -> `A83836`.
- Snackbars and tooltips: near black in light, near white in dark, with gray text.
- `tertiaryContainer` is a light tone (82) in both brightnesses: a settings search match (and a vibrant
  toolbar, off by default) is a pale block in the dark theme.

## Tests

`scribbletest/materialcolortest.cpp` (standalone, command in its header) compares all 49 roles with
`materialcolor_ref.txt`: 328 schemes, 4 variants x light/dark, 26 seeds (one in every hue range the spec
distinguishes, plus black, white and gray) and 6 contrast levels. **The values come from running Google's
TypeScript** (`bun scribbletest/materialcolor_ref.ts`), never from this port; regenerate them only after a
submodule update. `./materialcolortest scribbletest/materialcolor_ref.txt 2021` compares the 2021 colors and
must fail. It also checks the contrast of the role pairs `Tokens.qml` makes and prints them for both specs.
Lowest: secondary text on the light toolbar/tab surface, 4.97 (was 7.24); outlines 3.32 (was 3.67). All pass
4.5 for text and 3 for graphics, before hover and press layers are drawn.

- The checked-in schemes match exactly. A sweep of 5000 pseudo-random schemes (`materialcolor_ref.ts sweep
  5000`) differed in 4 of 245000 colors, by 1 in one channel: rounding in the HCT solver.
- **Upstream's own 2021 ports disagree**: for Fidelity and Content the C++ port gives other colors (mostly
  tertiary) than TypeScript. Not touched, since the UI uses neither; hence the fallback check compares with
  the submodule's C++ colors.

## ugui

Not connected. ugui's theme is fixed hex variables (`ugui/theme.cpp`: `--dark`, `--window`, `--checked`, ...,
one block per brightness), no Material roles. It would need: `materialroles.cpp`, `colorspec2025.cpp` and the
submodule's `cpp/` files in `syncscribble/Makefile`, built as C++17 (the core is C++14; `materialroles.h` alone
is fine in C++14) with `sumi-qt/absl-shim` on their include path and `-include optional`; a decision which role
each variable takes (they do not map one to one: `--hovered`, `--doclist-*`, `--floating-*`); and generating
the two variable blocks at start and on a theme change instead of the constants.
