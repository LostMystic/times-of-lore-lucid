#!/usr/bin/env python3
"""Writes a C++ file carrying files inside the program (a one-file download):
    embed.py OUT.cpp name=path ...
gives tolEmbedded("name", &size) -> the bytes (nullptr if not carried)."""
import sys
out, items = sys.argv[1], [a.split('=', 1) for a in sys.argv[2:]]
with open(out, 'w') as f:
    f.write('// Made by tools/embed.py: the port\'s own files, carried in the program.\n#include <cstddef>\n#include <cstring>\n')
    for i, (name, path) in enumerate(items):
        data = open(path, 'rb').read()
        f.write('alignas(16) static const unsigned char E%d[%d] = {\n' % (i, len(data) + 1))
        for k in range(0, len(data), 40):
            f.write(','.join(str(b) for b in data[k:k + 40]) + ',\n')
        f.write('0};\n')
    f.write('const unsigned char* tolEmbedded(const char* name, size_t* size) {\n')
    for i, (name, path) in enumerate(items):
        import os
        f.write('    if (!strcmp(name, "%s")) { *size = %d; return E%d; }\n' % (name, os.path.getsize(path), i))
    f.write('    *size = 0; return nullptr;\n}\n')
