"""Renders the comparison sheets for docs/agent/themes-review.md.

  python3 tools/themes-review/render.py SCRATCH_DIR

SCRATCH_DIR must hold palettes.json (dump_palettes.cpp) and mi_<SEEDHEX>.json (dump_material_inks.cpp)
for every seed in SEEDS below; the sheets are written there too.  Analysis only.
"""
import json
import math
import os
import random
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from colormath import (hex_to_oklch, contrast, simulate_cvd, composite, min_pairwise, oklch_to_hex)
import proto_gen

SCALE = 3                       # supersampling for antialiased strokes
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FONT_PATH = os.path.join(ROOT, 'scribbleres', 'fonts', 'Roboto-Regular.ttf')
# Material seeds the prototype sheets are shown against: the UI's real seed plus four others
SEEDS = ['2EA3CF', 'C0504D', '4F8A3C', '8E5BB5', 'B58A4F']


def font(size):
    return ImageFont.truetype(FONT_PATH, size * SCALE)


def rgba(hex_color):
    hex_color = hex_color.lstrip('#')
    values = [int(hex_color[i:i + 2], 16) for i in range(0, len(hex_color), 2)]
    return tuple(values + [255] * (4 - len(values)))


def handwriting(draw, x, y, width, color, line_height, seed, stroke=2.4):
    """A cursive-looking scribble: loops of varying size grouped into words."""
    generator = random.Random(seed)
    cursor = x
    while cursor < x + width - 20:
        word_length = generator.randint(18, 60)
        points = []
        steps = word_length * 3
        phase = generator.random() * 6
        for i in range(steps):
            t = i / steps
            px = cursor + t * word_length
            loop = math.sin(phase + t * word_length * 0.42)
            height = line_height * (0.30 + 0.18 * math.sin(phase * 2 + t * 9))
            px += 2.2 * math.cos(phase + t * word_length * 0.42)
            points.append(((px) * SCALE, (y - height * (loop * 0.5 + 0.5)) * SCALE))
        draw.line(points, fill=rgba(color), width=max(1, int(stroke * SCALE)), joint='curve')
        cursor += word_length + generator.randint(6, 10)


def page_tile(palette, inks, width, height, chrome=None, title='', subtitle='', marker=None):
    """One page: optional Material chrome around ruled paper with a handwriting line per ink."""
    image = Image.new('RGBA', (width * SCALE, height * SCALE), rgba(chrome['frame'] if chrome else '#808080'))
    draw = ImageDraw.Draw(image)
    margin = 10
    header = 34
    paper_box = (margin, header, width - margin, height - 46)
    draw.rounded_rectangle([value * SCALE for value in paper_box], radius=6 * SCALE, fill=rgba(palette['paper']))
    text_color = chrome['text'] if chrome else '#000000'
    draw.text((margin * SCALE, 4 * SCALE), title, font=font(13), fill=rgba(text_color))
    draw.text((margin * SCALE, 19 * SCALE), subtitle, font=font(9), fill=rgba(text_color))
    line_height = (paper_box[3] - paper_box[1] - 8) / max(1, len(inks) + 1)
    rule = palette['rule']
    rule_alpha = int(rule[7:9], 16) / 255 if len(rule) > 7 else 1.0
    rule_hex = composite(rule[:7], rule_alpha, palette['paper'][:7])
    for i in range(len(inks) + 1):
        rule_y = paper_box[1] + 8 + (i + 1) * line_height
        draw.line([(paper_box[0] + 4) * SCALE, rule_y * SCALE, (paper_box[2] - 4) * SCALE, rule_y * SCALE],
                  fill=rgba(rule_hex), width=SCALE)
    for i, ink in enumerate(inks):
        baseline = paper_box[1] + 8 + (i + 1) * line_height - 2
        if marker and i == len(inks) - 1:
            pass
        handwriting(draw, paper_box[0] + 10, baseline, paper_box[2] - paper_box[0] - 34, ink, line_height,
                    seed=i * 7 + 3)
    if marker:
        # a highlighter swipe over the last line
        last = paper_box[1] + 8 + len(inks) * line_height - line_height * 0.35
        overlay = Image.new('RGBA', image.size, (0, 0, 0, 0))
        overlay_draw = ImageDraw.Draw(overlay)
        overlay_draw.line([(paper_box[0] + 10) * SCALE, last * SCALE, (paper_box[0] + 140) * SCALE, last * SCALE],
                          fill=rgba(marker), width=int(line_height * 0.8 * SCALE))
        image = Image.alpha_composite(image, overlay)
        draw = ImageDraw.Draw(image)
    # toolbar swatch row below the paper, on the chrome
    row = [palette['neutral']] + [inks[(k * (len(inks))) // 5] for k in range(5)] if inks else []
    row = row if 'row' not in palette else palette['row']
    for i, swatch in enumerate(row):
        center_x = margin + 14 + i * 26
        center_y = height - 23
        draw.ellipse([(center_x - 10) * SCALE, (center_y - 10) * SCALE, (center_x + 10) * SCALE,
                      (center_y + 10) * SCALE], fill=rgba(swatch[:7]),
                     outline=rgba(chrome['outline'] if chrome else '#888888'), width=SCALE)
    if chrome and 'primary' in chrome:
        # the UI's primary as a filled button, for comparison with the inks
        draw.rounded_rectangle([(width - margin - 64) * SCALE, (height - 35) * SCALE, (width - margin) * SCALE,
                                (height - 11) * SCALE], radius=12 * SCALE, fill=rgba(chrome['primary']))
        draw.text(((width - margin - 54) * SCALE, (height - 30) * SCALE), 'primary', font=font(10),
                  fill=rgba(chrome['onPrimary']))
    return image.resize((width, height), Image.LANCZOS)


def sheet(tiles, columns, background='#d8d8d8', title=None):
    tile_width, tile_height = tiles[0].size
    rows = (len(tiles) + columns - 1) // columns
    top = 36 if title else 0
    out = Image.new('RGB', (columns * tile_width + (columns + 1) * 8, rows * tile_height + (rows + 1) * 8 + top),
                    background)
    if title:
        ImageDraw.Draw(out).text((10, 8), title, font=ImageFont.truetype(FONT_PATH, 18), fill=(20, 20, 20))
    for i, tile in enumerate(tiles):
        out.paste(tile, (8 + (i % columns) * (tile_width + 8), top + 8 + (i // columns) * (tile_height + 8)), tile)
    return out


def material_chrome(material, dark):
    mode = material['dark' if dark else 'light']
    return {'frame': mode['surfaceContainer'], 'text': mode['onSurface'], 'outline': mode['outlineVariant'],
            'primary': mode['primary'], 'onPrimary': mode['surface']}


def stats_line(palette, inks):
    paper = palette['paper'][:7]
    lightness = [hex_to_oklch(ink)[0] for ink in inks]
    chroma = [hex_to_oklch(ink)[1] for ink in inks]
    contrasts = [contrast(ink, paper) for ink in inks]
    return 'L %.2f-%.2f  C %.2f-%.2f  contrast %.1f-%.1f  min dE %.3f' % (
        min(lightness), max(lightness), min(chroma), max(chroma), min(contrasts), max(contrasts),
        min_pairwise(inks)[0])


def lc_chart(series, path):
    """L and C against hue for several palettes, one panel each."""
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    figure, axes = plt.subplots(2, len(series), figsize=(4.2 * len(series), 6.4), sharey='row')
    for column, (name, palette, inks) in enumerate(series):
        lch = [hex_to_oklch(ink) for ink in inks]
        for row, (index, label, limits) in enumerate(((0, 'OKLCh L', (0.2, 1.0)), (1, 'OKLCh C', (0.0, 0.3)))):
            axis = axes[row][column]
            axis.set_facecolor(palette['paper'][:7])
            for (lightness, chroma, hue), ink in zip(lch, inks):
                axis.scatter(hue, (lightness, chroma)[index], s=160, color=ink, edgecolors='#555555', zorder=3)
            axis.set_ylim(*limits)
            axis.set_xlim(0, 360)
            axis.set_xticks(range(0, 361, 60))
            axis.grid(alpha=0.3)
            if column == 0:
                axis.set_ylabel(label)
            if row == 0:
                axis.set_title(name, fontsize=10)
            else:
                axis.set_xlabel('hue')
    figure.tight_layout()
    figure.savefig(path, dpi=110)
    plt.close(figure)


def main():
    out_dir = sys.argv[1]
    palettes = {palette['label']: palette for palette in json.load(open(os.path.join(out_dir, 'palettes.json')))}
    materials = {seed: json.load(open(os.path.join(out_dir, 'mi_%s.json' % seed))) for seed in SEEDS}
    ui = materials['2EA3CF']
    tile_width, tile_height = 360, 330

    # 1. current themes, light and dark, inside the real UI chrome (seed #2EA3CF)
    tiles = []
    for theme in ('bright', 'ink', 'cream', 'slate', 'pastel', 'sepia'):
        for dark in (False, True):
            palette = palettes['%s/%s' % (theme, 'dark' if dark else 'light')]
            inks = [family['base'][:7] for family in palette['families']]
            tiles.append(page_tile(palette, inks, tile_width, tile_height, material_chrome(ui, dark),
                                   'cusp-walk-1  %s / %s' % (theme, 'dark' if dark else 'light'),
                                   stats_line(palette, inks)))
    sheet(tiles, 4, title='Current: cusp-walk-1, 12 families, in the Qt UI chrome (Material TonalSpot #2EA3CF)'
          ).save(os.path.join(out_dir, '01-current-themes.png'))

    # 2. current seeds - the full wheel barely moves
    tiles = []
    for seed in (0, 60, 120, 218, 280, 330):
        palette = palettes['default-seed%d/light' % seed]
        inks = [family['base'][:7] for family in palette['families']]
        tiles.append(page_tile(palette, inks, tile_width, tile_height, material_chrome(ui, False),
                               'cusp-walk-1  default recipe, seed %d' % seed, stats_line(palette, inks)))
    sheet(tiles, 3, title='Current: six seeds 0-330 on the default recipe - only family 0 visibly moves'
          ).save(os.path.join(out_dir, '02-current-seeds.png'))

    # 3. prototype A, tonal-ink: four themes at the UI seed, light and dark
    ui_seed_hue = hex_to_oklch('#2EA3CF')[2]
    tiles = []
    for theme in ('bright', 'ink', 'soft', 'cream'):
        for dark in (False, True):
            palette = proto_gen.generate(ui_seed_hue, theme, dark)
            inks = [family['base'] for family in palette['families']]
            tiles.append(page_tile(palette, inks, tile_width, tile_height, material_chrome(ui, dark),
                                   'tonal-ink  %s / %s' % (theme, 'dark' if dark else 'light'),
                                   stats_line(palette, inks)))
    sheet(tiles, 4, title='Prototype A: tonal-ink, 8 named inks + neutral, harmonized to the UI seed #2EA3CF'
          ).save(os.path.join(out_dir, '03-proto-tonal-ink-themes.png'))

    # 4. prototype A across seeds, each inside Material chrome built from the same seed
    tiles = []
    for seed in SEEDS:
        seed_hue = hex_to_oklch('#' + seed)[2]
        for dark in (False, True):
            palette = proto_gen.generate(seed_hue, 'bright', dark)
            inks = [family['base'] for family in palette['families']]
            tiles.append(page_tile(palette, inks, tile_width, tile_height, material_chrome(materials[seed], dark),
                                   'tonal-ink  seed #%s / %s' % (seed, 'dark' if dark else 'light'),
                                   stats_line(palette, inks)))
    sheet(tiles, 4, title='Prototype A across seeds: paper, rule, neutral and a +/-15 deg hue pull follow the seed; '
          'chrome = Material from the same seed').save(os.path.join(out_dir, '04-proto-tonal-ink-seeds.png'))

    # 5. prototype B, material-ink (MCU harmonize + tone 40/80)
    tiles = []
    for seed in SEEDS[:3]:
        for dark in (False, True):
            mode = materials[seed]['dark' if dark else 'light']
            inks = [ink['ink'] for ink in mode['inks']]
            palette = {'paper': mode['surface'], 'rule': mode['outlineVariant'], 'neutral': mode['onSurface']}
            tiles.append(page_tile(palette, inks, tile_width, tile_height, material_chrome(materials[seed], dark),
                                   'material-ink  seed #%s / %s' % (seed, 'dark' if dark else 'light'),
                                   stats_line(palette, inks)))
    sheet(tiles, 4, title='Prototype B: material-ink - Material harmonize + HCT tone 40 / 80, chroma 48 '
          '(paper = Material surface)').save(os.path.join(out_dir, '05-proto-material-ink.png'))

    # 6. side by side: default toolbar rows, normal vision and simulated CVD, as strokes on paper
    current_light = palettes['bright/light']
    current_dark = palettes['bright/dark']
    rows = []
    for label, palette, inks in (
            ('cusp-walk-1 bright / light', current_light,
             [current_light['neutral'][:7]] + [current_light['families'][(k * 12) // 5]['base'][:7] for k in range(5)]),
            ('tonal-ink bright / light', proto_gen.generate(ui_seed_hue, 'bright', False), None),
            ('material-ink / light', None, None),
            ('cusp-walk-1 bright / dark', current_dark,
             [current_dark['neutral'][:7]] + [current_dark['families'][(k * 12) // 5]['base'][:7] for k in range(5)]),
            ('tonal-ink bright / dark', proto_gen.generate(ui_seed_hue, 'bright', True), None)):
        if palette is None:
            mode = ui['light']
            palette = {'paper': mode['surface'], 'rule': mode['outlineVariant'] + '9f', 'neutral': mode['onSurface']}
            inks = [mode['onSurface']] + [ink['ink'] for ink in mode['inks'][:5]]
        elif inks is None:
            inks = [palette['neutral']] + [family['base'] for family in palette['families'][:5]]
        for vision in ('normal', 'deutan', 'protan'):
            shown = inks if vision == 'normal' else [simulate_cvd(ink, vision) for ink in inks]
            paper = palette['paper'][:7] if vision == 'normal' else simulate_cvd(palette['paper'][:7], vision)
            shown_palette = dict(palette, paper=paper, row=shown)
            shown_palette.pop('families', None)
            tile = page_tile(shown_palette, shown, 300, 250, material_chrome(ui, 'dark' in label),
                             label, '%s   default row min dE %.3f' % (vision, min_pairwise(shown)[0]))
            rows.append(tile)
    sheet(rows, 3, title='Default toolbar rows (neutral + 5) - normal vision, deuteranopia, protanopia (Machado 2009)'
          ).save(os.path.join(out_dir, '06-default-row-cvd.png'))

    # 7. L/C against hue
    proto_light = proto_gen.generate(ui_seed_hue, 'bright', False)
    proto_dark = proto_gen.generate(ui_seed_hue, 'bright', True)
    lc_chart([
        ('cusp-walk-1 bright/light', current_light, [family['base'][:7] for family in current_light['families']]),
        ('cusp-walk-1 bright/dark', current_dark, [family['base'][:7] for family in current_dark['families']]),
        ('tonal-ink bright/light', proto_light, [family['base'] for family in proto_light['families']]),
        ('tonal-ink bright/dark', proto_dark, [family['base'] for family in proto_dark['families']]),
        ('material-ink light', {'paper': ui['light']['surface']}, [ink['ink'] for ink in ui['light']['inks']]),
    ], os.path.join(out_dir, '07-lightness-chroma-by-hue.png'))
    print('wrote sheets to', out_dir)


if __name__ == '__main__':
    main()
