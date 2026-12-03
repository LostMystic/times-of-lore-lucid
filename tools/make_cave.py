#!/usr/bin/env python3
"""The cave tile set (this port's own art, in the game's EGA colours and 8x8 cells).

Each tile is 32x32 pixels (a TILE4 block: 4x4 cells). Tiles 0..15 are the 16 ways rock and floor
can meet at a tile's four corners (bit 1 NW, 2 NE, 4 SW, 8 SE = rock there): mask 0 is open floor,
15 solid rock, the rest edges, outer and inner corners. Their edges are irregular but meet exactly
from tile to tile (the roughness repeats every 32 pixels). Tile 16 is a second floor; tile 17 an
exit: the south wall with an opening of daylight, light spilling onto the floor.

Writes data/cave.png (the tiles in a row, 32 px each) and data/cave.txt (per tile: its name and
the class of its 16 cells, row by row: 0 open, 1 solid).
"""
import os, random
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'data')
EGA = {'k': (0, 0, 0), 'd': (85, 85, 85), 'l': (170, 170, 170), 'w': (255, 255, 255),
       'b': (170, 85, 0), 'y': (255, 255, 85), 'r': (170, 0, 0), 'B': (0, 0, 170)}
P = 32

def tile_noise(seed, cells=4):
    """Smooth noise repeating every 32 px: a 4x4 lattice, wrapped, smoothly interpolated."""
    rnd = random.Random(seed)
    g = [[rnd.random() for _ in range(cells)] for _ in range(cells)]
    s = P / cells
    def f(x, y):
        gx, gy = x / s, y / s
        i, j = int(gx) % cells, int(gy) % cells
        fx, fy = gx - int(gx), gy - int(gy)
        fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
        a, b = g[j][i], g[j][(i + 1) % cells]
        c, d = g[(j + 1) % cells][i], g[(j + 1) % cells][(i + 1) % cells]
        return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy
    return f

N1, N2 = tile_noise(11), tile_noise(23, 8)

def rock_map(mask):
    nw, ne, sw, se = [(mask >> k) & 1 for k in range(4)]
    out = [[False] * P for _ in range(P)]
    for y in range(P):
        for x in range(P):
            u, v = (x + 0.5) / P, (y + 0.5) / P
            base = (nw * (1 - u) + ne * u) * (1 - v) + (sw * (1 - u) + se * u) * v
            n = 0.28 * (N1(x, y) - 0.5) + 0.12 * (N2(x, y) - 0.5)
            out[y][x] = base + n > 0.5 if 0 < mask < 15 else bool(mask)
    return out

def paint(rock, seed, light=None):
    """Colour a tile: dark rock, the wall's lit face where rock stands above floor (seen from the
    south, as the game draws its walls), a shadow at its foot, and a speckled floor."""
    rnd = random.Random(seed)
    im = Image.new('RGB', (P, P))
    clump = tile_noise(seed + 5, 8)
    for y in range(P):
        for x in range(P):
            if rock[y][x]:
                below = next((k for k in range(1, 8) if y + k < P and not rock[y + k][x]), None)
                if y > 0 and not rock[y - 1][x]: c = 'l'                      # rim along its top
                elif below is not None:                                       # the face
                    c = 'b' if below > 1 else 'd'
                    if below in (3, 6) and rnd.random() < 0.5: c = 'd'        # strata
                    if rnd.random() < 0.07: c = 'k'
                else:                                                         # the rock mass
                    t = clump(x, y)
                    c = 'd' if t > 0.62 and rnd.random() < 0.7 else 'k'
                    if t > 0.75 and rnd.random() < 0.15: c = 'b'
            else:
                if y > 0 and rock[y - 1][x]: c = 'k'                          # shadow at the wall's foot
                else:
                    r = rnd.random()
                    c = 'k' if r < 0.12 else 'b' if r < 0.16 else 'l' if r < 0.175 else 'd'
                if light and light(x, y): c = light(x, y)
            im.putpixel((x, y), EGA[c])
    return im

def classes(rock, open_cells=()):
    out = []
    for cy in range(4):
        for cx in range(4):
            n = sum(rock[cy * 8 + j][cx * 8 + i] for j in range(8) for i in range(8))
            out.append('0' if (cx, cy) in open_cells or n < 26 else '1')
    return ''.join(out)

tiles, names, cls = [], [], []
NAMES = {0: 'floor', 15: 'rock', 3: 'wall north', 12: 'wall south', 5: 'wall west', 10: 'wall east',
         1: 'corner NW', 2: 'corner NE', 4: 'corner SW', 8: 'corner SE',
         14: 'inner NW', 13: 'inner NE', 11: 'inner SW', 7: 'inner SE', 6: 'diagonal /', 9: 'diagonal \\'}
for m in range(16):
    r = rock_map(m)
    tiles.append(paint(r, 100 + m)); names.append(NAMES[m]); cls.append(classes(r))
# A second floor.
r = rock_map(0)
tiles.append(paint(r, 777)); names.append('floor 2'); cls.append(classes(r))
# The exit: the south wall (as mask 12) with an opening of daylight in the middle; light on the floor.
r = rock_map(12)
for y in range(P):
    for x in range(9, 23):
        if y >= 12: r[y][x] = False
def light(x, y):
    if y >= 25 and 9 <= x <= 22: return 'w' if (y >= 28 or (x + y) % 2) else 'y'   # the opening: daylight
    d = 25 - y; spread = 7 + d * 0.7                                            # spilling north onto the floor
    if 0 <= d <= 22 and abs(x - 15.5) <= spread:
        k = abs(x - 15.5) / spread * 0.7 + d / 26
        if k < 0.35: return 'w' if (x + y) % 2 else 'y'
        if k < 0.6: return 'y' if (x + y) % 2 else None
        if k < 0.85 and (x * 3 + y) % 4 == 0: return 'y'
    return None
tiles.append(paint(r, 888, light)); names.append('exit (daylight, south)'); cls.append(classes(r, {(1, 3), (2, 3)}))

sheet = Image.new('RGB', (P * len(tiles), P))
for i, t in enumerate(tiles): sheet.paste(t, (i * P, 0))
os.makedirs(OUT, exist_ok=True)
sheet.save(os.path.join(OUT, 'cave.png'))
with open(os.path.join(OUT, 'cave.txt'), 'w') as f:
    f.write('# Cave tiles (tools/make_cave.py): index, cell classes (16, row by row), name\n')
    for i, (n, c) in enumerate(zip(names, cls)): f.write(f'{i} {c} {n}\n')
print(len(tiles), 'cave tiles')
