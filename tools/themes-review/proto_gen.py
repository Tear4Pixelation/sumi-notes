"""Prototype generator "tonal-ink" for the themes review (docs/agent/themes-review.md).

NOT production code and NOT frozen - a sketch of what a successor to cusp-walk-1 could do, so the
comparison sheets have something concrete to show.  The differences from cusp-walk-1, each answering a
measured problem:

  1. Fixed, named hue anchors (blue, red, green, orange, purple, teal, pink, brown) instead of n equal
     OKLCh steps from the seed.  Equal OKLCh steps are not equal *category* steps: cusp-walk-1's 12
     families include two violets 12 degrees apart and two olives, and no true blue or plain red.
  2. One lightness for every ink (per theme and paper side), not "cusp minus depth, then walk".  OKLab L
     is a cube root of luminance, so equal L gives nearly equal WCAG contrast - every ink has the same
     visual weight, which is most of what reads as "a set".  cusp-walk-1 lands anywhere from 3:1 to 7:1
     on light paper and 3.4:1 to 18:1 on dark.
  3. One target chroma for every ink (capped by the gamut), not a fraction of each hue's maximum.  The
     gamut-edge chroma of cusp-walk-1 runs 0.11 (teal) to 0.28 (violet) in one palette.
  4. The seed *harmonizes* instead of rotating: every anchor turns toward the seed by half the distance,
     at most `harmony` degrees (Material's Blend.harmonize rule, in OKLCh).  The seed also tints the paper,
     the rule and the neutral, which is what ties the page to the UI chrome built from the same seed.
"""
import sys

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from colormath import oklch_to_hex, max_chroma, contrast

# name, OKLCh hue, lightness offset, chroma factor - brown is a dark, low-chroma orange
# The small lightness ladder (red darker, orange lighter) is deliberate: at one exact L, red, green and
#  orange collapse for deuteranopes, who only keep the blue-yellow axis and lightness.  +/-0.06 keeps
#  the set even (sd ~0.05) while giving those three different weights.  Offsets are absolute, not
#  mirrored on dark paper, so the ladder survives the dark side too.
ANCHORS = [
    ('blue', 262, 0.02, 1.0),
    ('red', 27, -0.05, 1.0),
    ('green', 150, 0.02, 1.0),
    ('orange', 58, 0.07, 1.0),
    ('purple', 305, -0.09, 1.0),
    ('teal', 195, 0.03, 1.0),
    ('pink', 350, 0.0, 1.0),
    ('brown', 50, -0.12, 0.55),
]

# name: (ink L on light, ink L on dark, chroma on light, chroma on dark, paper chroma, paper offset,
#  paper hue).  Paper hue None = the seed's (the page continues the UI); a number = a fixed tint such as
#  cream, which then ignores the seed - cream is cream whatever the accent.
THEMES = {
    'bright': (0.55, 0.80, 0.19, 0.15, 0.006, 0.00, None),
    'ink': (0.44, 0.84, 0.15, 0.11, 0.006, 0.00, None),
    'soft': (0.52, 0.80, 0.12, 0.10, 0.010, 0.01, None),
    'cream': (0.50, 0.80, 0.15, 0.12, 0.022, 0.04, 80),
}


def hue_toward(hue, seed, harmony):
    difference = ((seed - hue + 540) % 360) - 180
    rotation = max(-harmony, min(harmony, difference * 0.5))
    return (hue + rotation) % 360


def generate(seed_hue, theme='bright', dark=False, harmony=15.0, count=8, paper_hue=None):
    ink_light, ink_dark, chroma_light, chroma_dark, paper_chroma, paper_offset, theme_paper_hue = THEMES[theme]
    if paper_hue is None:
        paper_hue = seed_hue if theme_paper_hue is None else theme_paper_hue
    paper_lightness = 0.19 + paper_offset if dark else 0.985 - paper_offset
    paper = oklch_to_hex(paper_lightness, paper_chroma * (0.8 if dark else 1.0), paper_hue)
    ink_lightness = ink_dark if dark else ink_light
    target_chroma = chroma_dark if dark else chroma_light
    families = []
    for name, anchor_hue, lightness_offset, chroma_factor in ANCHORS[:count]:
        hue = hue_toward(anchor_hue, seed_hue, harmony)
        lightness = ink_lightness + lightness_offset
        base = oklch_to_hex(lightness, target_chroma * chroma_factor, hue)
        emphasis_lightness = lightness + (0.08 if dark else -0.10)
        emphasis = oklch_to_hex(emphasis_lightness, target_chroma * chroma_factor, hue)
        highlight_lightness = 0.40 if dark else 0.90
        highlight = oklch_to_hex(highlight_lightness, min(0.09, max_chroma(highlight_lightness, hue)), hue)
        families.append({'name': name, 'hue': hue, 'base': base, 'dark': emphasis, 'hl': highlight})
    rule = oklch_to_hex(paper_lightness + (0.17 if dark else -0.17), 0.035, paper_hue)
    neutral = oklch_to_hex(0.92 if dark else 0.22, 0.010, seed_hue)
    return {'label': 'tonal-ink %s/%s seed%g' % (theme, 'dark' if dark else 'light', seed_hue),
            'paper': paper, 'rule': rule, 'neutral': neutral, 'families': families,
            # the default toolbar row: the neutral plus the first five anchors (blue red green orange purple)
            'row': [neutral] + [family['base'] for family in families[:5]]}


if __name__ == '__main__':
    for dark in (False, True):
        palette = generate(228, 'bright', dark)
        print(palette['label'], palette['paper'], palette['rule'], palette['neutral'])
        for family in palette['families']:
            print('  %-7s %s cr %.2f' % (family['name'], family['base'], contrast(family['base'], palette['paper'])))
