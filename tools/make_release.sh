#!/bin/sh
# The Linux download made here (GitHub makes all three: .github/workflows/release.yml):
# dist/TimesOfLoreLucid-linux-x86_64.tar.gz, one program carrying port.pak and the soundfont,
# SDL2 built in. None of the original game is in it (port.pak is made from data/ alone).
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build-one -DCMAKE_BUILD_TYPE=Release -DTOL_DEBUG=OFF -DTOL_BUNDLED_SDL=ON -DTOL_EMBED=ON >/dev/null
cmake --build build-one -j"$(nproc)" >/dev/null
rm -rf dist/TimesOfLoreLucid; mkdir -p dist/TimesOfLoreLucid
cp build-one/bin/times-of-lore dist/TimesOfLoreLucid/TimesOfLoreLucid
strip dist/TimesOfLoreLucid/TimesOfLoreLucid
cp tools/release-readme.txt dist/TimesOfLoreLucid/README.txt
tar -C dist -czf dist/TimesOfLoreLucid-linux-x86_64.tar.gz TimesOfLoreLucid
ls -la dist/TimesOfLoreLucid-linux-x86_64.tar.gz
