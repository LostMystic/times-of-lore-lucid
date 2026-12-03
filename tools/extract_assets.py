#!/usr/bin/env python3
"""Convert an original Times of Lore DOS install into assets for the SDL port.

    python3 tools/extract_assets.py --game "/path/to/Times Of Lore/times-of-lore" --out assets

Original formats:
  *.16 / *.4      LZW-compressed display lists.  Header: u32 uncompressed size.
                  Stream: LSB-first LZW, 9..12 bit codes, 0x100 = clear, 0x101 = end.
                  Decoded: u16 sprite count, u32 sprite offsets, then per sprite
                  u16 width, u16 height, rows of packed 4bpp pixels (2 px/byte,
                  rows padded to an even byte count).  Index 0 is transparent.
  TILE16.TOL      256 tiles, 8x8 packed 4bpp (32 bytes/tile).
  CELLS.16        640 font tiles, 8x8 packed 4bpp.
  story .DAT      LZW text with a u32 size header.
  maps            plain bytes (WORLDMAP 8x8, CHARTYPE 64x10, 256BLOCK 32x32,
                  BUILDING 48x51).
"""
import argparse
import json
import os

frames_lines = []
tile_lines = []

EGA = [
    (0, 0, 0), (0, 0, 170), (0, 170, 0), (0, 170, 170),
    (170, 0, 0), (170, 0, 170), (170, 85, 0), (170, 170, 170),
    (85, 85, 85), (85, 85, 255), (85, 255, 85), (85, 255, 255),
    (255, 85, 85), (255, 85, 255), (255, 255, 85), (255, 255, 255),
]


def lzw(data):
    data = data[4:]
    out = bytearray()
    pos = bit = nbits = 0

    def get(n):
        nonlocal pos, bit, nbits
        while nbits < n:
            if pos >= len(data):
                return None
            bit |= data[pos] << nbits
            pos += 1
            nbits += 8
        v = bit & ((1 << n) - 1)
        bit >>= n
        nbits -= n
        return v

    bits, nxt, threshold = 9, 0x102, 0x200
    dic = {i: bytes([i]) for i in range(256)}
    prev = None
    while True:
        c = get(bits)
        if c is None or c == 0x101:
            break
        if c == 0x100:
            dic = {i: bytes([i]) for i in range(256)}
            bits, nxt, threshold, prev = 9, 0x102, 0x200, None
            continue
        if c in dic:
            e = dic[c]
        elif prev is not None and c == nxt:
            e = prev + prev[:1]
        else:
            break
        out += e
        if prev is not None:
            dic[nxt] = prev + e[:1]
            nxt += 1
            if nxt >= threshold and bits < 12:
                bits += 1
                threshold <<= 1
        prev = e
    return out


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def write_png(path, width, height, pixels, clear=0, mask=None):
    """clear: the colour that is see-through (0 by default; 1 in the figures' sheets; -1 none: the
    picture is solid, its colour 0 black). mask: per-pixel see-through flags (GAMEART)."""
    from PIL import Image
    im = Image.new('RGBA', (width, height), (0, 0, 0, 0))
    px = im.load()
    for i, v in enumerate(pixels):
        if (mask is None and v != clear) or (mask is not None and not mask[i]):
            r, g, b = EGA[v & 15]
            px[i % width, i // width] = (r, g, b, 255)
    im.save(path)


def unpack_sprite(buf, off):
    w = int.from_bytes(buf[off:off + 2], 'little')
    h = int.from_bytes(buf[off + 2:off + 4], 'little')
    stride = (w + 7) // 8 * 4   # rows are padded to a multiple of 8 pixels
    pix = bytearray(w * h)
    for y in range(h):
        row = off + 4 + y * stride
        for x in range(w):
            b = buf[row + x // 2]
            pix[y * w + x] = (b >> 4) if x % 2 == 0 else (b & 15)
    return w, h, pix


def unpack_mask(buf, off):
    """A frame's mask: u16 w, u16 h, rows of ceil(w/8) bytes, MSB left; a set bit is see-through."""
    w = int.from_bytes(buf[off:off + 2], 'little')
    h = int.from_bytes(buf[off + 2:off + 4], 'little')
    stride = (w + 7) // 8
    return [bool(buf[off + 4 + y * stride + x // 8] & (0x80 >> (x % 8))) for y in range(h) for x in range(w)]


# Pictures the game draws solid (no mask): their colour 0 is black, as behind the story pictures.
SOLID = {'intro1', 'intro2', 'intro3', 'sky', 'end', 'title1', 'title2'}
# The figures' sheets use colour 1 (dark blue) as the see-through colour; colour 0 is their black.
SPRITE_CLEAR = {'sprites': 1, 'knight': 1, 'valkyrie': 1, 'barbaran': 1}


def extract_world(g, out):
    """The world's tables (see src/world.cpp), decoded, plus the building list from LORE.EXE."""
    d = os.path.join(out, 'world')
    os.makedirs(d, exist_ok=True)
    files = {'worldmap.bin': read(os.path.join(g, 'WORLDMAP')),
             'block256.bin': read(os.path.join(g, '256BLOCK'))[:640],   # the game loads 40 sectors
             'block64.bin': lzw(read(os.path.join(g, '64BLOCKS'))),
             'tile16.bin': lzw(read(os.path.join(g, 'TILE16.TOL'))),
             'tile4.bin': lzw(read(os.path.join(g, 'TILE4.TOL'))),
             'chartype.bin': read(os.path.join(g, 'CHARTYPE')),
             'animchar.bin': read(os.path.join(g, 'ANIMCHAR'))[:256],   # 8 frames x 32 slots
             'building.bin': read(os.path.join(g, 'BUILDING'))}
    for name, data in files.items():
        with open(os.path.join(d, name), 'wb') as f:
            f.write(data)
    # 47 building slots in LORE.EXE's data segment (image offset 0xEEC0, after the 0x200 header):
    # type u8 at ds:2578 (127 = empty), x u16 at ds:25A8, y u16 at ds:2606, in cells.
    exe = read(os.path.join(g, 'LORE.EXE'))
    ds = 0x200 + 0xEEC0
    with open(os.path.join(d, 'buildings.txt'), 'w') as f:
        for i in range(47):
            t = exe[ds + 0x2578 + i]
            x = int.from_bytes(exe[ds + 0x25A8 + 2 * i:ds + 0x25AA + 2 * i], 'little')
            y = int.from_bytes(exe[ds + 0x2606 + 2 * i:ds + 0x2608 + 2 * i], 'little')
            f.write('%d %d %d\n' % (t, x, y))
    extract_creatures(g, d, exe, ds)

    # The quest and conversations (src/quest.inc) work on the game's own data segment, as the
    # original does: its tables, the pointers into CONVERSE.DAT (loaded at ds:CF7A) and the EXE's
    # strings. So: the data segment as it is, CONVERSE.DAT as it is, and the ending text decoded.
    with open(os.path.join(d, 'ds.bin'), 'wb') as f:
        f.write(exe[ds:])
    with open(os.path.join(d, 'converse.raw'), 'wb') as f:
        f.write(read(os.path.join(g, 'CONVERSE.DAT')))
    with open(os.path.join(d, 'endgame.raw'), 'wb') as f:
        f.write(lzw(read(os.path.join(g, 'ENDGAME.DAT'))))

    # Where a new game begins: the player's position in pixels (ds:2D22, ds:2D24), the building
    # slot they are in (ds:2D36) and its floor (ds:2D47), as initialised in LORE.EXE.
    w = lambda o: int.from_bytes(exe[ds + o:ds + o + 2], 'little')
    with open(os.path.join(d, 'start.txt'), 'w') as f:
        f.write('%d %d %d %d\n' % (w(0x2D22), w(0x2D24), exe[ds + 0x2D36], exe[ds + 0x2D47]))


def extract_creatures(g, d, exe, ds):
    """Creatures and townsfolk (src/actors.cpp): LORE.EXE's tables, and the figures' raw pixels.

    Figures (SPRITES, KNIGHT, VALKYRIE, BARBARAN) are written as raw colour codes, not colours:
    the game draws a code v as transparent if v&1, else (v&2 ? 6 : 0) | (v&4 ? 1 : 0) |
    (v&8 ? the actor's own colour : 0), so one figure serves townsfolk of many colours.
    """
    b = lambda o, n: list(exe[ds + o:ds + o + n])
    w = lambda o, n: [exe[ds + o + 2 * i] | exe[ds + o + 2 * i + 1] << 8 for i in range(n)]
    for fn, name in [('SPRITES.16', 'sprites'), ('KNIGHT.16', 'knight'), ('VALKYRIE.16', 'valkyrie'),
                     ('BARBARAN.16', 'barbaran')]:
        buf = lzw(read(os.path.join(g, fn)))
        count = int.from_bytes(buf[:2], 'little')
        out = bytearray(count.to_bytes(2, 'little'))
        for i in range(count):
            off = int.from_bytes(buf[2 + i * 4:6 + i * 4], 'little')
            fw, fh, pix = unpack_sprite(buf, off)
            out += bytes([fw, fh]) + bytes(pix)
        with open(os.path.join(d, name + '.fig'), 'wb') as f:
            f.write(out)
    L = []
    nf, fp = b(0x1C5A, 24), w(0x1D56, 24)
    for a in range(24):          # animation sets: frames per facing (up, right, down, left)
        if nf[a]:
            L.append('anim %d %d %s' % (a, nf[a], ' '.join(map(str, b(fp[a], nf[a] * 4)))))
        else:                    # 21-23: a sequence, ended by 0
            seq, p = [], fp[a]
            while exe[ds + p] and len(seq) < 9:
                seq.append(exe[ds + p]); p += 1
            L.append('anim %d 0 %s' % (a, ' '.join(map(str, seq))))
    hp, fl = b(0x1C7C, 10), b(0x1C72, 10)
    for i in range(9):
        L.append('stat %d %d %d' % (i, hp[i], fl[i]))
    c1, c2, c3, home, dlg = b(0x1DB4, 71), b(0x1DFC, 71), b(0x1E44, 71), b(0x2EB7, 71), b(0x2E70, 71)
    sched = w(0x2358, 71)
    for t in range(71):
        ops = []
        if sched[t]:
            for i in range(0, 64, 2):
                c, arg = b(sched[t] + i, 2)
                ops += [c >> 4, c & 15, arg]
                if c >> 4 == 6:
                    break
        L.append('type %d %d %d %d %d %d %s' % (t, c1[t], c2[t], c3[t], home[t], dlg[t], ' '.join(map(str, ops))))
    lx, ly, lb = w(0x1E8C, 118), w(0x1F78, 118), b(0x2064, 118)
    for i in range(118):
        L.append('loc %d %d %d %d' % (i, lx[i], ly[i], lb[i]))
    tx, ty, ta = w(0x2108, 30), w(0x2144, 30), b(0x20EA, 30)
    for i in range(30):
        L.append('tele %d %d %d %d' % (i, tx[i], ty[i], ta[i]))
    gp = w(0x2218, 16)
    for gi in range(16):
        lst, i = [], 0
        while not exe[ds + gp[gi] + i] & 0x80:
            lst.append(exe[ds + gp[gi] + i]); i += 1
        L.append('group %d %s' % (gi, ' '.join(map(str, lst))))
    for name, off, n in [('sectorgroup', 0x2180, 64), ('gatelo', 0x304E, 16), ('gatehi', 0x305E, 16),
                         ('spawnchance', 0x308A, 6), ('spawndelay', 0x3090, 6), ('spawnmax', 0x3096, 6),
                         ('missile', 0x309C, 6), ('rolltype', 0x306E, 13), ('rollcolour', 0x307C, 12),
                         ('provoke', 0x1BFA, 24), ('points', 0x1C42, 24), ('notalarm', 0x3ACA, 12),
                         ('armour', 0x1BE0, 3), ('edgex', 0x3036, 5), ('edgerx', 0x3042, 5),
                         ('edgey', 0x303C, 5), ('edgery', 0x3048, 5)]:
        L.append('%s %s' % (name, ' '.join(map(str, b(off, n)))))
    hw = lambda o: exe[ds + o] | exe[ds + o + 1] << 8
    L.append('start %d %d %d %d %d' % (exe[ds + 0x2D58], hw(0x2E66), exe[ds + 0x2E6C], exe[ds + 0x2E6D], exe[ds + 0x2D59]))
    for name, off, n in [('entryfloor', 0x269C, 13), ('exitdir', 0x26AA, 13), ('buildkey', 0x2E59, 13),
                         ('holders', 0x2D5E, 24)]:
        L.append('%s %s' % (name, ' '.join(map(str, b(off, n)))))
    L.append('droproll %s' % ' '.join(map(str, w(0x3AD6, 7))))
    # Conversation: dialog slot s -> CONVERSE.DAT string; 2F21[s] < 0x80 picks ptr[27D8 + 2*2F21[s]],
    # otherwise ptr[27D8 + 2*(s+7)]. The pointers point into CONVERSE.DAT as loaded at ds:CF7A.
    conv = read(os.path.join(g, 'CONVERSE.DAT'))
    starts = [0] + [i + 1 for i, c in enumerate(conv) if c == 0]
    cp, f21 = w(0x27D8, 74), b(0x2F21, 35)
    def conv_index(k):
        o = cp[k] - 0xCF7A if 0 <= k < 74 else -1
        return starts.index(o) if o in starts else -1
    for sl in range(35):
        L.append('dialog %d %d' % (sl, conv_index(f21[sl] if f21[sl] < 0x80 else sl + 7)))
    with open(os.path.join(d, 'creatures.txt'), 'w') as f:
        f.write('\n'.join(L) + '\n')
    with open(os.path.join(d, 'converse.txt'), 'w', encoding='latin-1') as f:
        for i in range(len(starts)):
            e = conv.find(b'\0', starts[i])
            f.write(clean(conv[starts[i]:e if e >= 0 else len(conv)]) + '\n')
    # The game's own messages (LORE.EXE), by what they are for.
    cstr = lambda o: exe[ds + o:exe.index(b'\0', ds + o)]
    M = [('talk_nobody', cstr(hw(0x24A4))), ('talk_whom', cstr(hw(0x248E))), ('talk_menu', cstr(hw(0x2492)))]
    M += [('talk_option%d' % i, cstr(hw(0x24D8 + 2 * i))) for i in range(9)]
    M += [('name%d' % i, cstr(hw(0x2444 + 2 * i))) for i in range(32)]
    M += [(k, cstr(o)) for k, o in [('hour3', 0x334D), ('hour7', 0x335F), ('hour13', 0x3370),
                                    ('hungry', 0x364E), ('starving', 0x363A), ('eat', 0x3660),
                                    ('locked', 0x36E8), ('locked2', 0x369F)]]
    with open(os.path.join(d, 'messages.txt'), 'w', encoding='latin-1') as f:
        for k, v in M:
            f.write('%s %s\n' % (k, clean(v)))


def clean(raw):
    """Game text for one line: control codes become spaces, '_' (hyphenation points) go."""
    t = raw.decode('latin-1').replace('_', '')
    return ' '.join(''.join(c if 32 <= ord(c) < 127 else ' ' for c in t).split())


def extract_image(src, dst, manifest, name):
    buf = lzw(read(src))
    if len(buf) < 2:
        return
    count = int.from_bytes(buf[:2], 'little')
    if count > 4096 or 2 + count * 4 > len(buf):
        return
    frames = []
    for i in range(count):
        # Each entry: u16 image offset, u16 mask offset (0: none).
        off = int.from_bytes(buf[2 + i * 4:4 + i * 4], 'little')
        moff = int.from_bytes(buf[4 + i * 4:6 + i * 4], 'little')
        if off + 4 > len(buf):
            continue
        w, h, pix = unpack_sprite(buf, off)
        if w < 1 or h < 1 or w > 1024 or h > 1024:
            continue
        mask = unpack_mask(buf, moff) if moff and moff + 4 <= len(buf) else None
        clear = -1 if name in SOLID else SPRITE_CLEAR.get(name, 0)
        fn = '%s_%03d.png' % (name, i)
        try:
            write_png(os.path.join(dst, fn), w, h, pix, clear, mask)
        except Exception as e:
            print('skip', name, i, w, h, e)
            continue
        frames.append({'file': fn, 'w': w, 'h': h})
        frames_lines.append('%s %s %d %d' % (name, fn, w, h))
    if frames:
        manifest['images'][name] = frames


def extract_tiles(src, dst, manifest, name, cols):
    buf = lzw(read(src))
    count = len(buf) // 32
    rows = (count + cols - 1) // cols
    width, height = cols * 8, rows * 8
    pix = bytearray(width * height)
    for t in range(count):
        base = t * 32
        tx, ty = (t % cols) * 8, (t // cols) * 8
        for y in range(8):
            for x in range(8):
                b = buf[base + y * 4 + x // 2]
                v = (b >> 4) if x % 2 == 0 else (b & 15)
                pix[(ty + y) * width + tx + x] = v
    write_png(os.path.join(dst, name + '.png'), width, height, pix)
    manifest['tiles'][name] = {'cols': cols, 'count': count, 'image': name + '.png'}
    tile_lines.append('%s %s %d %d' % (name, name + '.png', cols, count))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', required=True)
    ap.add_argument('--out', required=True)
    args = ap.parse_args()
    g, out = args.game, args.out
    os.makedirs(os.path.join(out, 'images'), exist_ok=True)
    os.makedirs(os.path.join(out, 'tiles'), exist_ok=True)
    os.makedirs(os.path.join(out, 'data'), exist_ok=True)
    man = {'images': {}, 'tiles': {}}

    for fn in sorted(os.listdir(g)):
        low = fn.lower()
        if low == 'cells.16':
            continue
        if low.endswith('.16'):
            extract_image(os.path.join(g, fn), os.path.join(out, 'images'), man, low[:-3])
    extract_tiles(os.path.join(g, 'TILE16.TOL'), os.path.join(out, 'tiles'), man, 'tile16', 16)
    extract_tiles(os.path.join(g, 'CELLS.16'), os.path.join(out, 'tiles'), man, 'cells', 40)

    extract_world(g, out)

    # What the townsfolk say (written for this port, data/townsfolk.txt in the project).
    talk = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'townsfolk.txt')
    if os.path.exists(talk):
        with open(talk, 'rb') as f, open(os.path.join(out, 'data', 'townsfolk.txt'), 'wb') as o:
            o.write(f.read())

    # Map edits made with the game's map editor (data/mapedits.txt in the project), if any.
    # The newest of data/mapedits.txt and any mapedits*.txt in data/ or the project folder.
    import glob
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    found = glob.glob(os.path.join(root, 'mapedits*.txt')) + glob.glob(os.path.join(root, 'data', 'mapedits*.txt'))
    edits = max(found, key=os.path.getmtime) if found else os.path.join(root, 'data', 'mapedits.txt')
    print('map edits:', os.path.relpath(edits, root))
    if os.path.exists(edits):
        with open(edits, 'rb') as f, open(os.path.join(out, 'data', 'mapedits.txt'), 'wb') as o:
            data = f.read()
            if not data.startswith(b'# saved '):   # stamp it (the browser uses the newer of this and its own)
                data = b'# saved %d\n' % int(os.path.getmtime(edits)) + data
            o.write(data)

    # The cave tiles (this port's own art, tools/make_cave.py): made if missing, then shipped.
    here = os.path.dirname(os.path.abspath(__file__))
    cave_png, cave_txt = os.path.join(here, '..', 'data', 'cave.png'), os.path.join(here, '..', 'data', 'cave.txt')
    if not (os.path.exists(cave_png) and os.path.exists(cave_txt)):
        import subprocess, sys
        subprocess.run([sys.executable, '-I', os.path.join(here, 'make_cave.py')], check=False)
    if os.path.exists(cave_png) and os.path.exists(cave_txt):
        os.makedirs(os.path.join(out, 'images'), exist_ok=True)
        with open(cave_png, 'rb') as f, open(os.path.join(out, 'images', 'cave.png'), 'wb') as o: o.write(f.read())
        with open(cave_txt, 'rb') as f, open(os.path.join(out, 'data', 'cave.txt'), 'wb') as o: o.write(f.read())

    # The window icon (this port's own: the logo's "L" on carved stone).
    icon = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'icon.png')
    if os.path.exists(icon):
        os.makedirs(os.path.join(out, 'images'), exist_ok=True)
        with open(icon, 'rb') as f, open(os.path.join(out, 'images', 'icon.png'), 'wb') as o: o.write(f.read())

    # The paper map that came with the game (a scan in the project folder), for the map screen.
    scan = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'TimesOfLore_Map.jpg')
    if os.path.exists(scan):
        from PIL import Image
        im = Image.open(scan).convert('RGB')
        im = im.resize((1400, round(1400 * im.height / im.width)), Image.LANCZOS)
        im.save(os.path.join(out, 'images', 'papermap.jpg'), quality=88)

    # AdLib music (*.M): LZW like the pictures; the decoded bytes are the player's command
    # stream (src/music.cpp). The Tandy versions (*.TM) are not used.
    os.makedirs(os.path.join(out, 'music'), exist_ok=True)
    for fn in sorted(os.listdir(g)):
        if fn.lower().endswith('.m'):
            with open(os.path.join(out, 'music', fn.lower()), 'wb') as f:
                f.write(lzw(read(os.path.join(g, fn))))

    story = {}
    # Sections end with NUL and start with '{'; '_' marks where a word may be hyphenated.
    # CREATE.DAT: eight story pages (one per picture in INTRO1/INTRO2 and tune CREAT1-8), then
    # the Knight's, Valkyrie's and Barbarian's histories for choosing a calling.
    for fn, key in [('CREATE.DAT', 'create'), ('ENDGAME.DAT', 'endgame')]:
        text = lzw(read(os.path.join(g, fn))).decode('latin-1')
        text = text.replace('_', '')
        story[key] = [' '.join(p.lstrip('{').split()) for p in text.split('\0') if p.strip('{ \r\n')]
    conv = read(os.path.join(g, 'CONVERSE.DAT')).decode('latin-1')
    story['talk'] = [p.strip() for p in conv.split('\x00') if p.strip()]
    # The story pages' proportional font (TOL.PCS: u16 count, u16 offsets, glyphs u16 w, u16 h, rows).
    with open(os.path.join(out, 'data', 'story.pcs'), 'wb') as f:
        f.write(read(os.path.join(g, 'TOL.PCS')))
    # The story text as the game lays it out: sections end with NUL; '{' indents, '_' may hyphenate.
    raw = lzw(read(os.path.join(g, 'CREATE.DAT'))).decode('latin-1')
    with open(os.path.join(out, 'data', 'create_raw.txt'), 'w', encoding='latin-1') as f:
        for sec in raw.split('\0'):
            f.write(' '.join(sec.split()) + '\n')
    # The game's own 8x8 font: 128 characters, 8 bytes each, leftmost pixel in the top bit.
    with open(os.path.join(out, 'data', 'font.ch'), 'wb') as f:
        f.write(read(os.path.join(g, 'TOL.CH')))
    with open(os.path.join(out, 'data', 'story.txt'), 'w') as f:
        for key, paras in story.items():
            f.write('#%s\n' % key)
            for para in paras:
                f.write(para.replace('\n', ' ') + '\n')
            f.write('#end\n')

    data = {}
    for fn, key, dims in [('WORLDMAP', 'world', (8, 8)),
                          ('CHARTYPE', 'chartype', (64, 10)),
                          ('256BLOCK', 'sector', (32, 32)),
                          ('BUILDING', 'building', (48, 51)),
                          ('ANIMCHAR', 'animchar', (1280,)),
                          ('WORLDMAP', 'worldmap', (8, 8))]:
        raw = read(os.path.join(g, fn))
        data[key] = list(raw)
        data[key + '_dims'] = dims
    with open(os.path.join(out, 'data', 'maps.bin'), 'wb') as f:
        for key in ['world', 'chartype', 'sector', 'building', 'animchar']:
            f.write(bytes(data[key]))

    with open(os.path.join(out, 'manifest.json'), 'w') as f:
        json.dump(man, f)
    with open(os.path.join(out, 'frames.txt'), 'w') as f:
        f.write('\n'.join(frames_lines))
    with open(os.path.join(out, 'tiles.txt'), 'w') as f:
        f.write('\n'.join(tile_lines))
    print('extracted %d image sets, %d tile sets' % (len(man['images']), len(man['tiles'])))


if __name__ == '__main__':
    main()
