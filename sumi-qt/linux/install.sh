#!/bin/sh
# Installs the Sumi (Qt) desktop entry and icons for the current user, so the desktop lists it, opens .svgz and
#  .svg documents with it and groups its window under its icon (the app sets its desktop file name to SumiQt).
#
#   sumi-qt/linux/install.sh [--binary /path/to/SumiQt] [--uninstall]
#
# Everything goes under ${XDG_DATA_HOME:-$HOME/.local/share} - nothing outside it, no root.  The default
# binary is sumi-qt/build/SumiQt of this checkout; the app finds its fonts and icons in the source tree, so
# the entry points at the binary where it is rather than copying it.
set -e
here=$(dirname "$0")
root=$(realpath "$here/../..")
binary="$root/sumi-qt/build/SumiQt"
uninstall=0
while [ $# -gt 0 ]; do
  case "$1" in
    --binary) binary=$(realpath "$2"); shift 2 ;;
    --uninstall) uninstall=1; shift ;;
    *) echo "usage: $0 [--binary PATH] [--uninstall]" >&2; exit 2 ;;
  esac
done
data=${XDG_DATA_HOME:-$HOME/.local/share}
apps="$data/applications"
icons="$data/icons/hicolor"
sizes="48 64 128 256 512"

if [ "$uninstall" = 1 ]; then
  rm -f "$apps/SumiQt.desktop"
  for size in $sizes; do rm -f "$icons/${size}x${size}/apps/SumiQt.png"; done
else
  [ -x "$binary" ] || { echo "no executable at $binary (build first, or pass --binary)" >&2; exit 1; }
  mkdir -p "$apps"
  sed "s|@BINARY@|$binary|g" "$here/SumiQt.desktop.in" > "$apps/SumiQt.desktop"
  # the logo, as sumi-appicon/make-icons.py makes it (scribbleres/write_512.png), scaled down for the smaller sizes
  for size in $sizes; do
    mkdir -p "$icons/${size}x${size}/apps"
    if [ "$size" = 512 ]; then
      cp "$root/scribbleres/write_512.png" "$icons/${size}x${size}/apps/SumiQt.png"
    else
      magick "$root/scribbleres/write_512.png" -resize "${size}x${size}" "$icons/${size}x${size}/apps/SumiQt.png"
    fi
  done
fi
command -v update-desktop-database >/dev/null && update-desktop-database "$apps" 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t "$icons" 2>/dev/null || true
if [ "$uninstall" = 1 ]; then echo "removed Sumi (Qt) from $data"; else echo "installed Sumi (Qt) under $data (Exec=$binary)"; fi
