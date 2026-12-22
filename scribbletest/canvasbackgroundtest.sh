#!/bin/bash
# The Qt host's canvas background follows the color scheme (SumiHost::setCanvasBackground,
#  docs/agent/material-colors.md): what the core draws around the pages is surfaceDim, a step below the QML top bar,
#  in both themes, in both panes of a split, right after switching the theme in Settings, and the dark one under
#  Invert Colors.  With the core's own greys every comparison fails.
#
#   scribbletest/canvasbackgroundtest.sh SUMIQT DOCUMENT.svgz
#
# SUMIQT: the built sumi-qt binary (fonts beside it, docs/agent/qt-spike.md), or a wrapper that sets its HOME.
#  Runs on the agent display (docs/agent/agent-display.md; AGENT_DISPLAY_NAME picks the session) with a scratch
#  library, needs ImageMagick, and exits with the number of failed comparisons.
set -u
app=$(realpath "$1"); document=$(realpath "$2")
display="$(cd "$(dirname "$0")/.." && pwd)/tools/agent-display.sh"
export AGENT_DISPLAY_NAME=${AGENT_DISPLAY_NAME:-canvas-background} AGENT_DISPLAY_APP=$app
scratch=$(mktemp -d); trap '"$display" stop >/dev/null 2>&1; rm -rf "$scratch"' EXIT
failures=0

pixel() { magick "$scratch/shot.png" -format "%[hex:u.p{$1,$2}]" info: | cut -c1-6; }
click() { "$display" click "$1" "$2" >/dev/null; sleep "${3:-1}"; }
shot() { "$display" shot "$scratch/shot.png" >/dev/null; }
# compare NAME X Y EXPECTED
compare() {
  local actual; actual=$(pixel "$2" "$3")
  if [ "$actual" = "$4" ]; then echo "ok    $1: $actual"
  else echo "FAIL  $1: $actual, expected $4"; failures=$((failures + 1)); fi
}
start() {
  "$display" stop >/dev/null 2>&1; sleep 1
  mkdir -p "$scratch/library"; cp "$document" "$scratch/library/note.svgz"
  "$display" run -- "$scratch/library/note.svgz" --library="$scratch/library" --uiTheme="$1" --pageSizeAsked=1 \
      >/dev/null 2>&1
  sleep 6
}
# the window is 1280 x 720: the top bar's bare corner, and the canvas left of the page
bar() { pixel 3 3; }
# surfaceDim of Sumi's seed in each scheme (Tokens.canvasDark/Light)
darkCanvas=0B0F11; lightCanvas=D3DBE1
lifted() {
  if [ "$(bar)" != "$2" ]; then echo "ok    $1: top bar $(bar)"
  else echo "FAIL  $1: the top bar is the canvas color"; failures=$((failures + 1)); fi
}

start 1; shot
lifted "dark" "$darkCanvas"
compare "dark" 150 400 "$darkCanvas"
click 1212 28; click 1066 503 2; click 640 581 3; shot    # View menu: Split View, then This Document
compare "dark, first pane" 150 250 "$darkCanvas"
compare "dark, second pane" 150 500 "$darkCanvas"
click 1212 28; click 1066 503 2
click 28 28 2; click 32 683 2; click 750 417; click 1098 214 2  # Settings (closing its command line note): Light
click 1160 79; click 200 28 2; shot                       # close, back to the tab
lifted "light" "$lightCanvas"
compare "switched to light" 150 400 "$lightCanvas"
click 1212 28; click 1066 395 2; shot                     # View menu: Dark Mode (Invert Colors)
compare "light, colors inverted" 150 400 "$darkCanvas"

start 2; shot
compare "light from the start" 150 400 "$lightCanvas"
echo "$failures failed"
exit $failures
