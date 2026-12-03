#!/usr/bin/env python3
"""Writes a tiny MIDI file that selects every General MIDI program src/music.cpp can choose for
"Better instruments" (Translator::choose), so tools/sf2_subset.py keeps just those instruments.

    music_palette.py OUT.mid
"""
import struct
import sys

PROGRAMS = [0, 24, 32, 42, 45, 46, 48, 60, 68, 71, 73]  # keep in step with Translator::choose

track = b''.join(b'\x00' + bytes([0xC0 | (i % 9), p]) for i, p in enumerate(PROGRAMS)) + b'\x00\xff\x2f\x00'
with open(sys.argv[1], 'wb') as f:
    f.write(b'MThd' + struct.pack('>IHHH', 6, 0, 1, 96))
    f.write(b'MTrk' + struct.pack('>I', len(track)) + track)
