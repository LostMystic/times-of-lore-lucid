#!/bin/bash
# Uploads the browser release (./web/build.sh release -> build-web-release/web/) to the web server:
#   https://72.167.37.133/lore/   public, no login, shown in EverGamer's frame.
# It holds none of the original game (port.pak and the soundfont only: checked below); players
# choose their own copy in the page. Server side: web/SERVER-NOTES.md.
set -e
cd "$(dirname "$0")/.."
HOST=${TOL_HOST:-godaddy}
DEST=/var/www/private/lore
W=build-web-release/web
[ -f $W/index.html ] || { echo "build it first: ./web/build.sh release"; exit 1; }
# Nothing of the original: the bundle may carry only these two files.
files=$(grep -o 'filename:"[^"]*"' $W/times-of-lore.js | sort | tr '\n' ' ')
[ "$files" = 'filename:"/port.pak" filename:"/soundfonts/tol-music.sf2" ' ] || { echo "unexpected files in the bundle: $files"; exit 1; }
OUT=build-web-release/upload
rm -rf $OUT; mkdir -p $OUT
cp -f $W/index.html $W/exit.html $W/times-of-lore.js $W/times-of-lore.wasm $W/times-of-lore.data $W/version.json $W/favicon* $OUT/
for f in $OUT/*.js $OUT/*.wasm $OUT/*.data $OUT/*.html $OUT/version.json; do gzip -9kf "$f"; done
tar -C $OUT -czf build-web-release/lore.tgz .
scp -q -o ForwardX11=no build-web-release/lore.tgz "$HOST":/tmp/lore.tgz
ssh -o ForwardX11=no "$HOST" "set -e
  sudo rm -rf $DEST.new && sudo mkdir -p $DEST.new
  sudo tar -C $DEST.new -xzf /tmp/lore.tgz --no-same-owner && rm -f /tmp/lore.tgz
  sudo chown -R root:root $DEST.new && sudo find $DEST.new -type d -exec chmod 755 {} + && sudo find $DEST.new -type f -exec chmod 644 {} +
  if [ -d $DEST ]; then sudo rm -rf $DEST.old && sudo mv $DEST $DEST.old; fi
  sudo mv $DEST.new $DEST && sudo rm -rf $DEST.old"
echo "uploaded $(du -sh build-web-release/lore.tgz | cut -f1) to $HOST:$DEST; version $(grep -o '"version": *"[^"]*"' $W/version.json)"
