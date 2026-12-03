#!/bin/sh
DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$DIR"
exec "$DIR/build/bin/times-of-lore" "$@"
