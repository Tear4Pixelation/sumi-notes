"""Measures cusp-walk-1 palettes (from dump_palettes.cpp's JSON) for the themes review.

  python3 tools/themes-review/analyze.py palettes.json [material.json]
"""
import json
import statistics
import sys

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from colormath import (hex_to_oklch, contrast, delta_e, min_pairwise, count_pairs_below, simulate_cvd)


def default_row_indices(count, want=5):
    # PenToolbar's defaultThemeSwatches(): families (k*n)/5
    return [(k * count) // want for k in range(want)]


def summarize(palette):
    bases = [family['base'][:7] for family in palette['families']]
    paper = palette['paper'][:7]
    lch = [hex_to_oklch(color) for color in bases]
    lightness = [value[0] for value in lch]
    chroma = [value[1] for value in lch]
    contrasts = [contrast(color, paper) for color in bases]
    row = [palette['neutral'][:7]] + [bases[i] for i in default_row_indices(len(bases))]
    deutan_row = [simulate_cvd(color, 'deutan') for color in row]
    deutan_all = [simulate_cvd(color, 'deutan') for color in bases]
    return {
        'label': palette['label'],
        'paper': paper,
        'paperLCh': hex_to_oklch(paper),
        'L': (min(lightness), max(lightness), statistics.pstdev(lightness)),
        'C': (min(chroma), max(chroma), statistics.mean(chroma)),
        'contrast': (min(contrasts), max(contrasts)),
        'minDE12': min_pairwise(bases)[0],
        'pairs<0.06': count_pairs_below(bases, 0.06),
        'minDErow': min_pairwise(row)[0],
        'minDErowDeutan': min_pairwise(deutan_row)[0],
        'pairs<0.06deutan': count_pairs_below(deutan_all, 0.06),
        'rule': hex_to_oklch(palette['rule'][:7]),
        'ruleContrast': contrast(palette['rule'][:7], paper),
    }


def main():
    palettes = json.load(open(sys.argv[1]))
    print('%-22s %-8s %-15s %-17s %-17s %-11s %5s %3s %5s %6s %3s' % (
        'palette', 'paper', 'L min-max(sd)', 'C min-max(mean)', 'contrast', 'paperLCh', 'dE12', '<.06',
        'dErow', 'rowCVD', 'cvd'))
    for palette in palettes:
        stats = summarize(palette)
        print('%-22s %-8s %.2f-%.2f(%.2f) %.3f-%.3f(%.3f) %5.2f-%5.2f %.2f/%.3f/%3.0f %.3f %3d %.3f %.3f %3d' % (
            stats['label'], stats['paper'], *stats['L'], *stats['C'], *stats['contrast'],
            *stats['paperLCh'], stats['minDE12'], stats['pairs<0.06'], stats['minDErow'],
            stats['minDErowDeutan'], stats['pairs<0.06deutan']))
    if len(sys.argv) > 2:
        material = json.load(open(sys.argv[2]))
        for mode in ('light', 'dark'):
            print('material', mode, {role: '%.3f/%.3f/%.0f' % hex_to_oklch(value)
                                     for role, value in material[mode].items() if isinstance(value, str)})


if __name__ == '__main__':
    main()
