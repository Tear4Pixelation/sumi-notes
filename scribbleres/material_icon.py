#!/usr/bin/python3
# Write icons/<app name>.svg from a Material Symbols Rounded glyph (Apache 2.0, Google).
#
# Material Symbols are the preferred source for new icons; reicon (reicon_import.py) and Penpot only fill
# gaps. The instance matches the Qt UI's icon font (sumi-qt/tools/make-symbols.py on branch qt):
# weight 400, grade 0, optical size 20, not filled - so both UIs draw the same glyph.
#
#   python3 material_icon.py ic_menu_download download [ic_menu_foo foo ...]
#   python3 embed.py icons/*.svg > res_icons.cpp     (or: make res_icons.cpp)
#
# Source font: Hiki's copy of the variable font (override with MATERIAL_SYMBOLS_FONT). Needs fontTools.
# Material glyphs sit on a 960 unit em with the baseline at the bottom, so the SVG uses Google's own
# viewBox "0 -960 960 960" with y negated - the same box Google's downloadable SVGs use.

import os
import re
import sys

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

DEFAULT_FONT = os.path.expanduser(
    '~/Documents/AppDev/Hiki/hiki/tools/fonts/MaterialSymbolsRounded[FILL,GRAD,opsz,wght].ttf')

TEMPLATE = """<?xml version="1.0" encoding="utf-8"?>
<svg version="1.2" baseProfile="tiny" xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink"
  x="0px" y="0px" viewBox="0 -960 960 960" xml:space="preserve">
<!-- Material Symbols Rounded "%s" (wght 400, grad 0, opsz 20, unfilled), Google - Apache 2.0 -->
<g class="icon">
  <path d="%s"/>
</g>
</svg>
"""


def main(pairs):
  if not pairs or len(pairs) % 2:
    sys.exit('usage: material_icon.py APP_NAME SYMBOL_NAME [APP_NAME SYMBOL_NAME ...]')
  font = TTFont(os.environ.get('MATERIAL_SYMBOLS_FONT', DEFAULT_FONT))
  font = instantiateVariableFont(font, {'wght': 400, 'GRAD': 0, 'opsz': 20, 'FILL': 0})
  glyphs = font.getGlyphSet()
  # the ligature glyphs are named after the symbol and reached through private-use codepoints
  names = {glyph for codepoint, glyph in font.getBestCmap().items() if codepoint >= 0xE000}
  outdir = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'icons')
  for app, symbol in zip(pairs[0::2], pairs[1::2]):
    if symbol not in names:
      sys.exit('Material symbol not found: ' + symbol)
    pen = SVGPathPen(glyphs)
    glyphs[symbol].draw(TransformPen(pen, (1, 0, 0, -1, 0, 0)))  # font y is up, SVG y is down
    with open(os.path.join(outdir, app + '.svg'), 'w') as svgfile:
      # quadratic control points come out as long fractions; a hundredth of a unit is invisible at 960/em
      commands = re.sub(r'-?\d+\.\d+', lambda match: '%g' % round(float(match.group()), 2), pen.getCommands())
      svgfile.write(TEMPLATE % (symbol, commands))
    print('wrote icons/%s.svg' % app)


if __name__ == '__main__':
  main(sys.argv[1:])
