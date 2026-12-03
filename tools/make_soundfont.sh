#!/bin/sh
# Makes soundfonts/tol-music.sf2 ("Better instruments"): GeneralUser GS cut down to the
# instruments src/music.cpp can choose (tools/music_palette.py), samples at half rate (5.8 MB).
set -e
cd "$(dirname "$0")/.."
OUT=soundfonts/tol-music.sf2
[ -f "$OUT" ] && [ "$OUT" -nt tools/music_palette.py ] && exit 0
mkdir -p build
python3 tools/music_palette.py build/palette.mid
python3 tools/sf2_subset.py --half soundfonts/GeneralUser-GS.sf2 "$OUT" build/palette.mid
