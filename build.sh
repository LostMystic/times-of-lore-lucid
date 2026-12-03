#!/bin/sh
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
# Your copy of the game: the argument, else the path in .gamepath (not in the repository).
GAME="${1:-$(cat "$DIR/.gamepath" 2>/dev/null)}"
cd "$DIR"
if [ ! -f "$GAME/times-of-lore/TILE16.TOL" ] && [ ! -f "$GAME/TILE16.TOL" ] && [ ! -f "$GAME/Times-of-Lore_DOS_EN.zip" ]; then
  echo "Game data not found: $GAME"
  exit 1
fi
mkdir -p /tmp/tol-extract
if [ -f "$GAME/TILE16.TOL" ]; then SRC="$GAME"; else
  unzip -oq "$GAME/Times-of-Lore_DOS_EN.zip" -d /tmp/tol-extract
  SRC=/tmp/tol-extract/times-of-lore
fi
rm -rf assets
python3 -I tools/extract_assets.py --game "$SRC" --out assets
python3 tools/pack.py
sh tools/make_soundfont.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build build -j"$(nproc)"
echo "Done: ./run.sh"
