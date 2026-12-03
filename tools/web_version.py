#!/usr/bin/env python3
"""Writes version.json for the browser build.

    web_version.py OUT_DIR FILE...

The version is a hash of the given files (the game's .js, .wasm and .data, the pages), so any
change to the game gives a new version. The page loads the game's files as <name>?v=<version>
and compares versions to say "New update"; exit.html lists the files to download ahead of time
and shows "What's new" from web/CHANGES.txt (newest first, one line each, '#' lines skipped).
"""
import hashlib
import json
import os
import sys
import time

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), '..'))


def main():
    out, files = sys.argv[1], sys.argv[2:]
    h = hashlib.sha1()
    listed = []
    for f in files:
        data = open(f, 'rb').read()
        h.update(os.path.basename(f).encode() + b'\0' + hashlib.sha1(data).digest())
        listed.append({'name': os.path.basename(f), 'size': len(data)})
    notes = []
    changes = os.path.join(ROOT, 'web', 'CHANGES.txt')
    if os.path.exists(changes):
        notes = [l.strip() for l in open(changes, encoding='utf-8')
                 if l.strip() and not l.startswith('#')][:20]
    # Only the files the game itself loads are worth downloading ahead of time.
    game = [f for f in listed if f['name'].startswith('times-of-lore.') and not f['name'].endswith('.html')]
    m = {'version': h.hexdigest()[:10], 'built': time.strftime('%Y-%m-%d %H:%M'),
         'files': game, 'notes': notes}
    with open(os.path.join(out, 'version.json'), 'w') as f:
        json.dump(m, f, indent=1)
    print('version', m['version'])


if __name__ == '__main__':
    main()
