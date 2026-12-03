#!/bin/bash
# Builds the browser version into build-web/web/ and writes its version.json.
#   ./web/build.sh          for yourself: with Debug (F10; it opens only on this computer or a
#                           local network)
#   ./web/build.sh release  for publishing (GitHub, a public site): into build-web-release/web/,
#                           with no debug menu, map editor or cheats in it at all
# (tools/web_version.py: the version, the files, and "What's new" from web/CHANGES.txt).
set -e
cd "$(dirname "$0")/.."
EMSDK=${EMSDK:-/data/ai/CCode/games/fantemp/work/emsdk}
source "$EMSDK/emsdk_env.sh" >/dev/null 2>&1
python3 tools/pack.py
sh tools/make_soundfont.sh
B=build-web; DBG=ON
if [ "$1" = release ]; then B=build-web-release; DBG=OFF; fi
emcmake cmake -S . -B $B -DCMAKE_BUILD_TYPE=Release -DTOL_DEBUG=$DBG >/dev/null
cmake --build $B -j"$(nproc)"
W=$B/web
cp -f web/static/* $W/
cp -f $W/times-of-lore.html $W/index.html
python3 tools/web_version.py $W $W/times-of-lore.js $W/times-of-lore.wasm $W/times-of-lore.data $W/index.html $W/exit.html
ls -la $W
