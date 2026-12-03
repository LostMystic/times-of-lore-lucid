#!/usr/bin/env python3
"""port.pak: this port's own files, the only game data a release carries (the game's own are made
on the player's machine from their copy: src/importer.inc). Made from data/ alone, never from
the extracted assets, so nothing of the original can get in.
    pack_port.py [OUT]      (default: port.pak in the project folder)
The map edits: the newest of mapedits*.txt in the project folder and data/ (as extract_assets.py
picks them), else data/release-mapedits.txt (the copy kept in the repository). The newest is
copied to data/release-mapedits.txt whenever it differs, so the repository's copy keeps up."""
import glob, os, struct, sys
root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'port.pak')
rel = os.path.join(root, 'data', 'release-mapedits.txt')
found = glob.glob(os.path.join(root, 'mapedits*.txt')) + glob.glob(os.path.join(root, 'data', 'mapedits*.txt'))
if found:
    src = max(found, key=os.path.getmtime)
    edits = open(src, 'rb').read()
    if not edits.startswith(b'# saved '):   # stamped (the browser keeps the newer of this and its own)
        edits = b'# saved %d\n' % int(os.path.getmtime(src)) + edits
    if not os.path.exists(rel) or open(rel, 'rb').read() != edits:
        open(rel, 'wb').write(edits)
else:
    edits = open(rel, 'rb').read()
d = lambda n: open(os.path.join(root, 'data', n), 'rb').read()
entries = sorted({'data/cave.txt': d('cave.txt'), 'data/mapedits.txt': edits, 'data/townsfolk.txt': d('townsfolk.txt'),
                  'images/cave.png': d('cave.png'), 'images/icon.png': d('icon.png')}.items())
with open(out, 'wb') as o:
    o.write(b'TOLPAK1\0' + struct.pack('<I', len(entries)))
    for name, data in entries:
        nb = name.encode()
        o.write(struct.pack('<HI', len(nb), len(data)) + nb + data)
print('port.pak: %d files, %d bytes' % (len(entries), os.path.getsize(out)))
