#!/usr/bin/env python3
import os, struct
root = os.path.join(os.path.dirname(__file__), '..', 'assets')
root = os.path.normpath(root)
entries = []
for dp, _, fs in os.walk(root):
    for f in fs:
        p = os.path.join(dp, f)
        entries.append((os.path.relpath(p, root).replace(os.sep, '/'), open(p, 'rb').read()))
entries.sort()
out = os.path.join(os.path.dirname(root), 'assets.pak')
with open(out, 'wb') as o:
    o.write(b'TOLPAK1\0')
    o.write(struct.pack('<I', len(entries)))
    for name, d in entries:
        nb = name.encode()
        o.write(struct.pack('<HI', len(nb), len(d)))
        o.write(nb)
        o.write(d)
print('%d files, %d bytes' % (len(entries), os.path.getsize(out)))

# port.pak (only this port's own files, what a release carries): tools/pack_port.py.
import subprocess, sys
subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pack_port.py')], check=True)
