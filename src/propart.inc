// ---- Points of interest: the things drawn over the map (this port's own art) ----
// All seen as the game sees its world: from above and a little to the south-east, a thing's top up
// and to the left of its foot, so the tops of things show, and their south and east sides; light
// from the top left; the EGA's sixteen colours. (Included by poi.inc, before drawProp.)

static uint32_t C(int k) { return EGA16[k & 15]; }
static uint32_t shade(int a) { return argb(0, 0, 0, a); }   // a shadow laid over what is there
static unsigned phash(int i, int j, int s = 0) { return (unsigned(i * 73856093) ^ unsigned(j * 19349663) ^ unsigned(s * 83492791)) * 2654435761u; }

// A soft shadow on the ground (an ellipse), cast to the lower left.
static void groundShadow(int cx, int cy, int rx, int ry, int a = 110) {
    for (int j = -ry; j <= ry; ++j)
        for (int i = -rx; i <= rx; ++i)
            if (float(i * i) / (rx * rx + 0.1f) + float(j * j) / (ry * ry + 0.1f) <= 1) put(cx + i, cy + j, shade(a));
}
// A box: its top (w x d) at x, y; standing h high, so its foot is h to the right and h down. Its
// sides first (east, then south), then the top over them. f(face, i, j) gives each pixel's colour:
// face 0 the top (i across, j down it), 1 the south side (i across, j down from its top edge),
// 2 the east side (i down it, j outwards).
template <class F> static void obBox(int x, int y, int w, int d, int h, F f) {
    for (int k = 1; k <= h; ++k)
        for (int j = 0; j < d; ++j) { uint32_t c = f(2, j, k); if (c) put(x + w - 1 + k, y + j + k, c); }
    for (int k = 1; k <= h; ++k)
        for (int i = 0; i < w; ++i) { uint32_t c = f(1, i, k); if (c) put(x + i + k, y + d - 1 + k, c); }
    for (int j = 0; j < d; ++j)
        for (int i = 0; i < w; ++i) { uint32_t c = f(0, i, j); if (c) put(x + i, y + j, c); }
}
// A plain one: its top in colour a (lit edge b), the south side s, the east side e; outlined below.
static void obPlain(int x, int y, int w, int d, int h, int a, int b, int s, int e) {
    obBox(x, y, w, d, h, [&](int face, int i, int j) -> uint32_t {
        if (face == 0) return C(i == 0 || j == 0 ? b : a);
        if (face == 1) return C(j == h ? 0 : s);
        return C(j == h ? 0 : e);
    });
}
// A round thing standing up (a barrel, a pot, a stump): its top an ellipse, its body below it.
template <class F> static void obCyl(int cx, int cy, int rx, int ry, int h, F side, uint32_t top) {
    for (int k = h; k >= 1; --k)
        for (int j = -ry; j <= ry; ++j)
            for (int i = -rx; i <= rx; ++i) {
                if (float(i * i) / (rx * rx) + float(j * j) / (ry * ry) > 1) continue;
                put(cx + i, cy + j + k, side(i, k));
            }
    if (top) for (int j = -ry; j <= ry; ++j)
        for (int i = -rx; i <= rx; ++i)
            if (float(i * i) / (rx * rx) + float(j * j) / (ry * ry) <= 1) put(cx + i, cy + j, top);
}
static void ring(int cx, int cy, float rx, float ry, uint32_t c, int steps = 48) {
    for (int a = 0; a < steps; ++a) put(cx + int(std::lround(std::cos(a * 6.2832f / steps) * rx)), cy + int(std::lround(std::sin(a * 6.2832f / steps) * ry)), c);
}
static void line(int x0, int y0, int x1, int y1, uint32_t c) {
    int n = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
    for (int k = 0; k <= n; ++k) put(x0 + (n ? (x1 - x0) * k / n : 0), y0 + (n ? (y1 - y0) * k / n : 0), c);
}

// ---- The ship: lying north-south along the wharf, her bow out to sea (north), seen from above:
// the curve of her hull, her deck's planks running fore and aft, the rail round them; two masts,
// their yards across her with the sails furled on them (up and to the left, as tall things are);
// the hatch, the raised deck aft with the wheel; her starboard side in shade, the sea at her waterline.
static void artShip(int X, int Y, int W, int H, float t) {
    const int L = H - 6, B = W - 10;   // length, beam
    int cx = X + B / 2 + 2, y0 = Y + 4;
    auto half = [&](int y) -> float {   // her half-breadth, row by row from the bow
        float v = float(y - y0) / L;
        if (v < 0 || v > 1) return -1;
        float h = B / 2.f;
        if (v < 0.32f) h *= std::sqrt(std::sin(v / 0.32f * 1.5708f));
        if (v > 0.86f) h *= 1 - (v - 0.86f) * 1.6f;
        return h;
    };
    // The water round her: a dark band where she sits, foam at the waterline.
    for (int y = y0 - 2; y < y0 + L + 6; ++y) {
        float h = half(std::min(std::max(y - 4, y0), y0 + L)) + 6;
        for (int i = -int(h) - 2; i <= int(h) + 2; ++i) put(cx + i + 4, y + 2, shade(70));
    }
    // The hull's side (east) and her stern (south), dark wood, the deck's edge lifted above them.
    const int hs = 5;
    for (int y = y0; y <= y0 + L; ++y) {
        float h = half(y);
        if (h < 0) continue;
        for (int k = 1; k <= hs; ++k) {
            put(cx + int(h) + k, y + k, C(k == hs ? 0 : (y + k) % 3 == 0 ? 0 : 6));
            if (y == y0 + L) for (int i = -int(h); i <= int(h); ++i) put(cx + i + k, y + k, C(k == hs ? 0 : k % 2 ? 6 : 8));
        }
    }
    for (int y = y0 + 6; y < y0 + L; y += 5)   // the foam where the sea slaps her side
        if (int(t * 3 + y) % 4) { float h = half(y); put(cx + int(h) + hs + 1, y + hs, C(15)); put(cx + int(h) + hs + 2, y + hs + 1, C(11)); }
    // The deck: planks fore and aft (their seams, the joints staggered), the rail round them.
    for (int y = y0; y <= y0 + L; ++y) {
        float h = half(y);
        if (h < 0) continue;
        int hi = int(h);
        bool aft = y > y0 + L * 0.76f;
        for (int i = -hi; i <= hi; ++i) {
            uint32_t c;
            if (i <= -hi + 1 || i >= hi - 1) c = C(i <= -hi ? 0 : i >= hi ? 0 : (i < 0 ? 14 : 6));   // the rail, lit on the left
            else if (aft) c = (y % 4 == 0) ? C(0) : ((i + (y / 4) * 5) % 11 == 0 ? C(0) : (y % 4 == 1 && (y / 4) % 2 ? C(14) : C(6)));   // athwartships up there
            else {
                int col = i + hi;
                bool seam = col % 4 == 0;
                bool joint = (y + col * 7) % 23 == 0;
                c = seam || joint ? C(0) : ((phash(col / 4, (y + col * 7) / 23) >> 11) % 5 == 0 ? dith(col, y, 6, 14) : C(6));
            }
            put(cx + i, y, c);
        }
        if (aft && y == int(y0 + L * 0.76f) + 1) for (int i = -hi + 2; i <= hi - 2; ++i) { put(cx + i, y - 1, C(0)); put(cx + i, y, C(15)); }   // the step up to it
    }
    // The wheel, aft; the hatch amidships, a grating; a coil of rope; two casks.
    int wy = y0 + int(L * 0.86f);
    ring(cx, wy, 4, 3, C(6)); ring(cx, wy, 2, 1, C(14));
    for (int a = 0; a < 8; ++a) put(cx + int(std::lround(std::cos(a * 0.785f) * 5)), wy + int(std::lround(std::sin(a * 0.785f) * 4)), C(6));
    int hy = y0 + int(L * 0.44f);
    for (int j = 0; j < 9; ++j) for (int i = -5; i <= 5; ++i) put(cx + i, hy + j, C(j == 0 || i == -5 ? 14 : j == 8 || i == 5 ? 0 : ((i + j) % 2 ? 0 : 8)));
    for (int a = 0; a < 30; ++a) { float r = 1 + a / 8.f; put(cx - B / 2 + 6 + int(std::cos(a * 0.7f) * r), y0 + int(L * 0.62f) + int(std::sin(a * 0.7f) * r * 0.8f), C(a % 2 ? 14 : 6)); }
    for (int k = 0; k < 2; ++k) obCyl(cx + B / 2 - 7, y0 + int(L * 0.62f) + k * 7, 3, 2, 3, [](int i, int) { return C(i > 1 ? 0 : 6); }, C(14));
    // The masts and their yards, sails furled: the higher up, the further up and left.
    for (int m = 0; m < 2; ++m) {
        int my = y0 + int(L * (m ? 0.58f : 0.27f)), up = m ? 16 : 13;
        float span = half(my) + 7;
        groundShadow(cx + 3, my + 2, 3, 2, 90);
        line(cx, my, cx - up, my - up, C(0)); line(cx + 1, my, cx - up + 1, my - up, C(6));   // the mast
        int ty = my - up, tx = cx - up;
        for (int i = -int(span); i <= int(span); ++i) {
            put(tx + i, ty, C(6)); put(tx + i, ty + 1, C(0));   // the yard
            if (std::abs(i) < span - 2) { put(tx + i, ty - 2, C(15)); put(tx + i, ty - 1, C(i % 5 == 0 ? 8 : 7)); put(tx + i, ty + 2, C((i % 5 == 0) ? 7 : 15)); }   // the sail, rolled
        }
        box(tx - 1, ty - 4, 3, 2, C(6));   // the masthead
    }
    // Her bowsprit, out over the sea; her flag at the stern.
    line(cx, y0, cx - 6, y0 - 12, C(6)); line(cx + 1, y0, cx - 5, y0 - 12, C(0));
    int fx = cx + B / 2 - 12, fy = y0 + L - 16;   // (from the stern's corner, the staff leaning up and left)
    line(fx + 10, fy + 14, fx, fy, C(6));
    for (int j = 0; j < 5; ++j) for (int i = 0; i < 9 - j; ++i) put(fx + 1 + i + int(std::sin(t * 5 + i * 0.6f) * 0.8f), fy + j, C(j == 2 ? 15 : 4));
}

// ---- A cauldron, from above: the black iron rim, the brew within (bubbling), its belly below the
// rim on the near side, its fire's glow under it, and the steam. var 1: the apprentice's (purple).
static void artCauldron(int X, int Y, int var, float t) {
    int cx = X + 8, cy = Y + 6, liq = var ? 5 : 2, lit = var ? 13 : 10;
    groundShadow(cx - 1, cy + 9, 10, 4, 90);
    for (int k = 0; k < 3; ++k) {   // the fire under it: embers and flames peeking out below
        int fx = cx - 6 + k * 6, fl = 2 + int(2.5f * std::fabs(std::sin(t * 9 + k * 2.1f)));
        box(fx - 1, cy + 12, 4, 2, C(8));
        for (int j = 0; j < fl; ++j) put(fx + (j % 2), cy + 11 - j, C(j == fl - 1 ? 14 : 12));
    }
    for (int k = -1; k <= 1; k += 2) box(cx + k * 6, cy + 9, 2, 4, C(0));   // its legs
    obCyl(cx, cy, 8, 5, 5, [](int i, int k) { return C(k == 5 ? 0 : i < -3 ? 8 : 0); }, 0);   // the belly
    for (int j = -5; j <= 5; ++j)
        for (int i = -8; i <= 8; ++i) {
            float e = float(i * i) / 64 + float(j * j) / 25;
            if (e > 1) continue;
            uint32_t c = e > 0.62f ? ((i < 0 && j < 0) ? C(7) : (i + j < 0 ? C(8) : C(0))) : (e > 0.5f ? C(0) : ((i + j) & 1 ? C(liq) : C(lit)));
            put(cx + i, cy + j, c);
        }
    for (int k = 0; k < 4; ++k) {   // bubbles: rising, swelling, bursting
        float ph = std::fmod(t * 1.3f + k * 0.27f, 1.f);
        int bx = cx - 4 + (k * 5) % 9, by = cy - 2 + (k * 3) % 4, r = ph < 0.8f ? int(ph * 3) : 0;
        if (ph < 0.8f) { ring(bx, by, r + 0.5f, r + 0.5f, C(15), 12); put(bx - 1, by - 1, C(15)); }
        else { put(bx - 2, by, C(lit)); put(bx + 2, by - 1, C(lit)); }
    }
    for (int k = 0; k < 5; ++k) {   // steam
        float ph = std::fmod(t * 0.6f + k * 0.2f, 1.f);
        int sx = cx - 3 + k * 2 + int(std::sin(t * 2 + k) * 2), sy = cy - 2 - int(ph * 18);
        put(sx, sy, argb(230, 230, 230, int(180 * (1 - ph))));
        put(sx + 1, sy - 1, argb(200, 200, 200, int(120 * (1 - ph))));
    }
}

// ---- Bookshelves against the wall: a frame of boards, three shelves; on them books, spines out, of
// all heights and colours, some leaning, a few pulled half out (their tops showing), some gaps.
static void artBooks(int X, int Y, int W, int var) {
    const int top = Y - 14, h = 30;
    groundShadow(X + W / 2 + 2, Y + 17, W / 2 + 2, 3, 80);
    obPlain(X, top - 3, W, 3, 0, 14, 15, 6, 6);   // its top: the board's upper face
    for (int j = 0; j < h; ++j)   // the frame: the back, the two uprights
        for (int i = 0; i < W; ++i) {
            bool side = i < 2 || i >= W - 2;
            put(X + i, top + j, side ? C(i == 0 ? 14 : i == W - 1 ? 0 : 6) : C(0));
        }
    unsigned s = 0x9E3779B9u * unsigned(var + 1);
    auto rnd = [&](int n) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return int(s % unsigned(n)); };
    static const int cols[8] = {4, 1, 2, 5, 6, 3, 8, 12};
    for (int shelf = 0; shelf < 3; ++shelf) {
        int by = top + 1 + shelf * 10, base = by + 8;   // each shelf's books stand on the board at base
        int x = X + 2;
        while (x < X + W - 3) {
            if (rnd(9) == 0) { x += 2 + rnd(2); continue; }   // a gap
            int bw = 2 + rnd(2), bh = 5 + rnd(3), col = cols[rnd(8)];
            if (x + bw > X + W - 2) break;
            bool out = rnd(6) == 0, lean = !out && rnd(7) == 0;
            int ox = out ? 0 : 0, oy = out ? 2 : 0;
            for (int j = 0; j < bh; ++j) {
                int sh = lean ? (bh - 1 - j) / 3 : 0;
                for (int i = 0; i < bw; ++i) {
                    int yy = base - bh + j + oy;
                    uint32_t c = C(i == 0 ? (col == 8 ? 7 : col + 8 > 15 ? 15 : col + 8) : col);
                    if (j == 1 || j == bh - 2) c = (col == 6 || col == 4) ? C(14) : c;   // gilt bands
                    put(x + i + ox + sh, yy, c);
                }
            }
            if (out) for (int i = 0; i < bw; ++i) { put(x + i, base - bh + 1, C(15)); put(x + i, base - bh, C(7)); }   // pulled out: its top, the pages
            x += bw + (lean ? 1 : 0);
        }
        for (int i = 2; i < W - 2; ++i) { put(X + i, base + 1, C(14)); put(X + i, base + 2, C(6)); }   // the board
    }
    for (int i = 0; i < W; ++i) put(X + i, top + h, C(0));
}

// ---- The great doors.
// North (var 1): a gatehouse in the cliff's face, seen from the south: the top of its wall (merlons,
// as the castle's), its face of dressed stone, the arch going in (its inner side and the doors set
// back in it), the east side in shade. South (var 0): you come at it from the north and see only the
// tops of things: two great doors lying on the slope at the cliff's foot, in a frame of stone.
static void chainAndLock(int X, int mx, int my, int span) {
    for (int i = -span; i <= span; ++i) {
        int sag = int(2.5f * std::cos(1.5708f * i / span));
        bool link = (i / 2) % 2;
        put(mx + i, my + sag, link ? C(7) : C(8));
        put(mx + i, my + sag + 1, link ? C(8) : C(0));
        if (!link) put(mx + i, my + sag - 1, C(7));
    }
    int lx = mx - 5, ly = my + 3;
    ring(lx + 5, ly + 1, 3, 3, C(7), 16);
    box(lx, ly + 1, 10, 9, C(6)); box(lx + 1, ly + 2, 8, 7, C(14)); box(lx + 1, ly + 2, 2, 7, C(15));
    box(lx + 4, ly + 4, 2, 2, C(0)); box(lx + 5, ly + 6, 1, 2, C(0));
    (void)X;
}
static void doorLeaf(int x, int y, int w, int h, bool vertical, bool left) {   // oak planks, iron straps, a ring
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            int along = vertical ? i : j, across = vertical ? j : i;
            uint32_t c = along % 5 == 0 ? C(0) : ((phash(along / 5, across) >> 7) % 9 == 0 ? C(4) : C(6));
            int strapAt = vertical ? h : w;
            for (int s = 1; s <= 2; ++s) { int p = strapAt * s / 3; if (std::abs(across - p) <= 1) c = (along % 5 == 2 && across == p) ? C(15) : C(8); }
            if ((vertical ? i : j) == 0) c = C(14);
            put(x + i, y + j, c);
        }
    int rx = vertical ? (left ? x + w - 6 : x + 5) : x + w / 2, ry = vertical ? y + h / 2 : (left ? y + h - 6 : y + 5);
    ring(rx, ry, 3, 3, C(14), 16);
}
static void artGateNorth(int X, int Y, int W, int H, float t, bool grand) {
    const int wallTop = Y - 26, faceTop = Y - 14;   // the wall's top (seen from above), then its face, to the foot at Y + H
    // The wall's top: flagstones, merlons along its front edge, lit from the top left.
    for (int j = wallTop; j < faceTop; ++j)
        for (int i = -4; i < W + 4; ++i) {
            bool merlon = j >= faceTop - 5 && ((i + 64) % 10) < 6;
            uint32_t c = merlon ? (j == faceTop - 5 || (i + 64) % 10 == 0 ? C(15) : C(7)) : (((i + 64) % 8 == 0 || (j - wallTop) % 5 == 0) ? C(8) : C(7));
            if (!merlon && j >= faceTop - 5) c = C(0);   // the gaps between them
            put(X + i, j, c);
        }
    // The east side, slanting away: from the wall's top right corner down to its foot.
    for (int k = 0; k < 10; ++k) for (int j = wallTop + k; j < Y + H; ++j) put(X + W + 4 + k, j, C(((j + k) % 4 == 0) ? 0 : 8));
    // The face: dressed stone, courses with staggered joints; the arch's stones about the way in.
    int r = (W - 16) / 2, cxA = X + W / 2, archTop = Y + H - 30;
    for (int j = faceTop; j < Y + H; ++j)
        for (int i = -4; i < W + 4; ++i) {
            int row = (j - faceTop) / 6, ii = i + (row % 2) * 6 + 64;
            uint32_t c = ((j - faceTop) % 6 == 0 || ii % 12 == 0) ? C(8) : C(7);
            if (i < -2) c = C(15);
            float dx = X + i + 0.5f - cxA, dy = float(j - (archTop + r));
            bool inOpen = std::abs(dx) < r && (dy >= 0 || dx * dx + dy * dy < r * r);
            bool inArch = std::abs(dx) < r + 5 && (dy >= 0 || dx * dx + dy * dy < (r + 5) * (r + 5));
            if (inArch && !inOpen) {   // the voussoirs
                float a = std::atan2(-dy, dx);
                bool joint = dy < 0 ? std::fmod((a + 3.2f) * 4.5f, 1.f) < 0.2f : (j - faceTop) % 6 == 0;
                c = joint ? C(0) : (dx < 0 ? C(15) : C(7));
            }
            if (!inOpen) put(X + i, j, c);
        }
    // In the opening: its inner left side (lit), the doors set back from the face.
    for (int j = archTop; j < Y + H; ++j)
        for (int i = -r; i < r; ++i) {
            float dy = float(j - (archTop + r)), dx = i + 0.5f;
            if (dy < 0 && dx * dx + dy * dy >= r * r) continue;
            bool reveal = i < -r + 4 || (dy < 0 && dx * dx + dy * dy > (r - 4) * (r - 4));
            if (reveal) { put(cxA + i, j, C((i + j) % 3 ? 8 : 7)); continue; }
            bool seam = i == 0 || i == -1;
            int pi = i + r;
            uint32_t c = seam ? C(0) : (pi % 5 == 0 ? C(0) : C(6));
            int b1 = j - (Y + H - 24), b2 = j - (Y + H - 9);
            if ((b1 >= 0 && b1 < 3) || (b2 >= 0 && b2 < 3)) c = (pi % 5 == 2 && (b1 == 1 || b2 == 1)) ? C(15) : C(8);
            put(cxA + i, j, c);
        }
    for (int k = -1; k <= 1; k += 2) ring(cxA + k * 6, Y + H - 16, 3, 3, C(14), 16);
    chainAndLock(X, cxA, Y + H - 16, r - 5);
    for (int i = -4; i < W + 14; ++i) put(X + i, Y + H, shade(120));   // its foot
    if (grand) {   // a crown over the arch, torches either side
        int cy = archTop - 8;
        box(cxA - 8, cy, 17, 4, C(14)); box(cxA - 8, cy + 3, 17, 1, C(6));
        for (int k = 0; k < 3; ++k) { box(cxA - 8 + k * 7, cy - 5, 3, 5, C(14)); put(cxA - 7 + k * 7, cy - 6, C(15)); }
        box(cxA - 1, cy + 1, 3, 2, C(4));
        for (int k = -1; k <= 1; k += 2) {
            int tx = k < 0 ? X + 2 : X + W - 6;
            box(tx, Y + H - 26, 4, 8, C(8)); box(tx, Y + H - 26, 1, 8, C(7));
            int fl = 4 + int(std::sin(t * 9 + k) * 1.5f);
            box(tx + 1, Y + H - 26 - fl, 2, fl, C((int(t * 10) % 2) ? 14 : 12)); put(tx + 1, Y + H - 27 - fl, C(14));
        }
    }
}
static void artDoorsSouth(int X, int Y, int W, int H, float t) {
    (void)t;
    groundShadow(X + W / 2 - 2, Y + H / 2 + 2, W / 2 + 6, H / 2 + 5, 90);
    // The frame: big dressed blocks, their tops lit at the top left; the sill nearest you.
    for (int j = -6; j < H + 2; ++j)
        for (int i = -6; i < W + 6; ++i) {
            bool in = i >= 0 && i < W && j >= 0 && j < H - 2;
            if (in) continue;
            int bi = (i + 6) / 8, bj = (j + 6) / 6;
            bool joint = (i + 6) % 8 == 0 || (j + 6) % 6 == 0;
            uint32_t c = joint ? C(8) : ((bi + bj) % 3 == 0 ? C(15) : C(7));
            if (j >= H - 2) c = joint ? C(0) : C(8);   // the sill's edge, in shade
            put(X + i, Y + j, c);
        }
    for (int i = 0; i < W; ++i) put(X + i, Y, C(0));   // the far edge: they go in under the rock
    // The two doors, lying on the slope: planks running down it, iron straps across, a ring each.
    int hw = W / 2;
    doorLeaf(X, Y + 1, hw - 1, H - 3, true, true);
    doorLeaf(X + hw + 1, Y + 1, W - hw - 1, H - 3, true, false);
    for (int j = 1; j < H - 2; ++j) { put(X + hw - 1, Y + j, C(0)); put(X + hw, Y + j, C(0)); }
    chainAndLock(X, X + hw, Y + (H - 3) / 2 - 2, 7);
}

// ---- The rest, small things about the land.
static void artStump(int X, int Y) {   // a stump: the cut top (its rings), the bark below, roots
    groundShadow(X + 6, Y + 12, 8, 3);
    obCyl(X + 8, Y + 6, 6, 4, 5, [](int i, int k) { return C(k == 5 ? 0 : (i + k) % 3 == 0 ? 0 : i < -2 ? 6 : 8); }, 0);
    for (int j = -4; j <= 4; ++j) for (int i = -6; i <= 6; ++i) {
        float e = float(i * i) / 36 + float(j * j) / 16;
        if (e <= 1) put(X + 8 + i, Y + 6 + j, e > 0.75f ? C(6) : (int(std::sqrt(e) * 5) % 2 ? C(14) : C(6)));
    }
    line(X + 1, Y + 13, X - 2, Y + 15, C(6)); line(X + 14, Y + 12, X + 18, Y + 14, C(6));
}
static void artWell(int X, int Y) {   // a well: a ring of stones round the black water, a frame and winch over it
    int cx = X + 12, cy = Y + 12;
    groundShadow(cx - 2, cy + 6, 14, 6);
    obCyl(cx, cy, 11, 8, 4, [](int i, int k) { return C(k == 4 ? 0 : (i * 3 + k * 5) % 7 == 0 ? 0 : i < -4 ? 7 : 8); }, 0);
    for (int j = -8; j <= 8; ++j) for (int i = -11; i <= 11; ++i) {
        float e = float(i * i) / 121 + float(j * j) / 64;
        if (e > 1) continue;
        bool water = e < 0.42f;
        float a = std::atan2(float(j), float(i));
        bool joint = !water && std::fmod(a + 3.2f, 0.55f) < 0.1f;
        put(cx + i, cy + j, water ? ((i + j) % 7 == 0 && i < 0 ? C(1) : C(0)) : joint ? C(8) : (i + j < 0 ? C(15) : C(7)));
    }
    for (int k = -1; k <= 1; k += 2) { int px = cx + k * 10; line(px, cy, px - 6, cy - 9, C(0)); line(px + 1, cy, px - 5, cy - 9, C(6)); }   // the posts (their tops up and left)
    for (int i = -11; i <= 11; ++i) { put(cx - 6 + i, cy - 10, C(14)); put(cx - 6 + i, cy - 9, C(6)); }   // the winch's beam
    line(cx - 6, cy - 8, cx - 1, cy - 3, C(7));   // the rope down to the bucket
    box(cx - 2, cy - 3, 5, 3, C(6)); box(cx - 2, cy - 3, 5, 1, C(14));
}
static void artShrine(int X, int Y, bool lit) {   // a wayside shrine: a little stone house, a niche, a candle
    groundShadow(X + 6, Y + 14, 9, 3);
    obBox(X, Y - 6, 14, 8, 8, [&](int f, int i, int j) -> uint32_t {
        if (f == 0) return C(i == 0 || j == 0 ? 15 : (i + j) % 6 == 0 ? 8 : 7);   // its slab roof
        if (f == 1) { if (i >= 4 && i <= 9 && j >= 2 && j <= 7) return C(j == 2 ? 8 : 0); return C(j == 8 ? 0 : (j % 3 == 0) ? 8 : 7); }
        return C(j == 8 ? 0 : 8);
    });
    put(X + 7 + 4, Y + 4 + 4, C(15)); put(X + 8 + 4, Y + 3 + 4, C(14));   // the carved sign in the niche
    if (lit) { put(X + 6 + 3, Y + 9, C(14)); put(X + 6 + 3, Y + 8, C(12)); }
}
static void artStone(int X, int Y, int var) {   // a standing stone: tall, its top lit, its east side in shade, lichen
    int h = 22 + (var % 3) * 4, w = 10, cx = X + 3;
    groundShadow(cx + 4, Y + 15, 9, 3);
    for (int j = 0; j < h; ++j)
        for (int i = -1; i <= w + 2; ++i) {
            int y = Y + 14 - h + j;
            int lw = j < 3 ? w - (3 - j) * 2 : w;
            int li = i - (w - lw) / 2;
            if (li < 0 || li > lw + 2) continue;
            uint32_t c;
            if (li >= lw) c = C(li == lw + 2 ? 0 : 8);   // the east side
            else c = li == 0 ? C(15) : ((phash(i, j, var) >> 9) % 9 == 0 ? C(2) : ((phash(i, j, var) >> 13) % 13 == 0 ? C(8) : C(7)));
            if (j == h - 1) c = C(0);
            put(cx + i, y, c);
        }
    for (int i = 1; i < w - 1; ++i) put(cx + i + 1 - (w - (w - 6)) / 2 + 2, Y + 14 - h, C(15));   // its top
}
static void artTrap(int X, int Y) {   // a bear trap, sprung open: two jaws in a ring, teeth
    int cx = X + 4, cy = Y + 4;
    ring(cx, cy, 5, 3, C(8), 32); ring(cx, cy, 4, 2, C(7), 24);
    for (int k = 0; k < 8; ++k) { float a = k * 0.785f; put(cx + int(std::cos(a) * 3), cy + int(std::sin(a) * 2), C(15)); }
    box(cx - 1, cy - 1, 3, 2, C(8)); line(cx + 5, cy, cx + 9, cy + 2, C(8));   // the plate, the chain
}
static void artHut(int X, int Y, int W, int H, bool witch, float t) {   // a hut: its roof from above (ridge east-west), the front wall and door below
    const int roofH = H - 12, eave = Y + roofH;
    groundShadow(X + W / 2 + 2, Y + H + 2, W / 2 + 4, 4);
    // The front wall (south), logs; a door; a window. Its east end.
    for (int j = eave; j < Y + H; ++j)
        for (int i = 2; i < W - 2; ++i) put(X + i, j, C((j - eave) % 3 == 2 ? 0 : (i * 7 + j) % 13 == 0 ? 8 : 6));
    for (int k = 0; k < 6; ++k) for (int j = eave - 6 + k; j < Y + H; ++j) put(X + W - 2 + k, j, C((j + k) % 3 == 0 ? 0 : 8));
    box(X + W / 2 - 4, Y + H - 11, 8, 11, C(witch ? 5 : 0)); box(X + W / 2 - 4, Y + H - 11, 8, 1, C(14));
    box(X + 6, eave + 3, 5, 4, C(witch ? 10 : 14)); box(X + 6, eave + 5, 5, 1, C(6));
    // The roof: two slopes up to the ridge, the near (south) one in light, rows of thatch or shingle.
    for (int j = Y - 4; j < eave + 1; ++j) {
        float v = float(j - (Y - 4)) / (eave + 1 - (Y - 4));   // 0 at the far eave, 1 at the near one
        bool nearSlope = v > 0.42f;
        int inset = int((1 - std::fabs(v - 0.42f) * 1.6f) * 4);
        for (int i = -2 + inset / 2; i < W + 2 - inset / 2; ++i) {
            uint32_t c;
            if (std::fabs(v - 0.42f) < 0.04f) c = witch ? C(8) : C(6);   // the ridge
            else if (witch) c = ((j % 4 == 0) || (i + (j / 4) * 3) % 6 == 0) ? C(0) : (nearSlope ? C((i + j) % 9 == 0 ? 13 : 5) : C(8));
            else c = (j % 3 == 0) ? C(6) : (nearSlope ? C(((i * 5 + j) % 11 == 0) ? 6 : 14) : C(6));
            if (witch && ((i + j * 2) % 17 == 0)) c = C(2);   // moss
            put(X + i + (witch ? int(std::sin(j * 0.4f)) : 0), j, c);
        }
    }
    for (int i = -2; i < W + 2; ++i) put(X + i, eave + 1, C(0));
    int chx = X + W - 12, chy = Y - 2;   // the chimney
    obPlain(chx, chy - 6, 5, 4, 3, witch ? 8 : 4, witch ? 7 : 12, witch ? 0 : 4, 0);
    for (int k = 0; k < 4; ++k) { float ph = std::fmod(t * 0.5f + k * 0.25f, 1.f); put(chx + 2 - int(ph * 8) + int(std::sin(t * 2 + k) * 2), chy - 8 - int(ph * 16), argb(witch ? 120 : 200, witch ? 200 : 200, witch ? 120 : 200, int(200 * (1 - ph)))); }
}
static void artPostStone(int X, int Y, int w, int h, bool road) {   // a waymark or a road stone: an upright, lettered
    groundShadow(X + w / 2 + 2, Y + 15, w / 2 + 3, 3);
    int top = Y + 14 - h;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w + 2; ++i) {
            uint32_t c = i >= w ? C(i == w + 1 ? 0 : 8) : (i == 0 ? C(15) : C(7));
            if (j < 2 && i < w) c = C(15);
            if (j == h - 1) c = C(0);
            put(X + i, top + j, c);
        }
    if (road) for (int k = 0; k < 5; ++k) box(X + 2, top + 4 + k * 3, w - 4, 1, C(8));
    else { box(X + w / 2 - 1, top + 5, 1, 7, C(8)); box(X + 2, top + 8, w - 4, 1, C(8)); for (int i = 2; i < w - 2; ++i) put(X + i, top + 14, C(8)); }
}
static void artCairn(int X, int Y) {   // a cairn: a heap of rounded stones, smaller as it rises
    groundShadow(X + 9, Y + 14, 11, 4);
    static const int S[10][3] = {{2, 10, 5}, {8, 11, 5}, {14, 10, 4}, {4, 6, 4}, {10, 6, 5}, {16, 7, 3}, {6, 2, 4}, {12, 2, 4}, {9, -2, 3}, {10, -5, 2}};
    for (auto& s : S) {
        int cx = X + s[0], cy = Y + s[1], r = s[2];
        for (int j = -r; j <= r; ++j) for (int i = -r - 1; i <= r + 1; ++i) {
            float e = float(i * i) / ((r + 1) * (r + 1)) + float(j * j) / (r * r);
            if (e > 1) continue;
            put(cx + i, cy + j, e > 0.8f ? C(0) : (i + j < -r / 2 ? C(15) : (i + j > r / 2 ? C(8) : C(7))));
        }
    }
}
static void artWagon(int X, int Y, int W, int H, float t) {   // the Gypsy's caravan: a painted barrel roof from above, its side and wheels
    (void)t;
    groundShadow(X + W / 2 + 3, Y + H + 3, W / 2 + 4, 5);
    const int roofTop = Y - 6, eave = Y + H - 14;
    for (int j = eave; j < Y + H - 4; ++j)   // its side (south): painted boards, a little window, the door at the back
        for (int i = 2; i < W - 2; ++i) put(X + i, j, C((i % 6 == 0) ? 6 : (j - eave) == 2 ? 14 : 4));
    box(X + 8, eave + 3, 6, 4, C(14)); box(X + 9, eave + 4, 4, 2, C(1));
    box(X + W - 10, eave + 2, 6, 9, C(1)); box(X + W - 10, eave + 2, 6, 1, C(14));
    for (int k = 0; k < 6; ++k) for (int j = eave - 6 + k; j < Y + H - 4; ++j) put(X + W - 2 + k, j, C((j + k) % 4 == 0 ? 0 : 6));   // its back
    for (int j = roofTop; j <= eave; ++j) {   // the roof: a curved canvas, its stripes along the wagon
        float v = float(j - roofTop) / (eave - roofTop);
        float lightness = std::sin(v * 3.1416f);
        for (int i = 0; i < W; ++i) {
            bool stripe = ((j - roofTop) / 3) % 2;
            uint32_t c = stripe ? C(lightness > 0.6f ? 14 : 6) : C(lightness > 0.6f ? 13 : 5);
            if (i == 0 || i == W - 1) c = C(0);
            put(X + i, j, c);
        }
    }
    for (int k = 0; k < 2; ++k) {   // the wheels: seen edge on, a little turned to you
        int wx = X + 6 + k * (W - 18);
        for (int j = 0; j < 12; ++j) for (int i = 0; i < 7; ++i) {
            float e = float((i - 3) * (i - 3)) / 9 + float((j - 6) * (j - 6)) / 36;
            if (e <= 1) put(wx + i, Y + H - 9 + j, e > 0.6f ? C(6) : (j == 6 || i == 3 ? C(14) : C(0)));
        }
    }
    line(X - 2, Y + H - 2, X - 12, Y + H + 2, C(6)); line(X - 2, Y + H, X - 12, Y + H + 4, C(6));   // the shafts
}
static void artStall(int X, int Y, int W, int var, bool counter) {   // a market stall: its awning from above, the counter in front
    static const int awn[5] = {4, 2, 1, 6, 5};
    int c = awn[var % 5];
    if (!counter) {
        for (int k = 0; k < 2; ++k) box(X + 2 + k * (W - 6), Y - 4, 2, 12, C(6));   // the back posts
        for (int j = 0; j < 16; ++j)   // the awning, sloping down to you: stripes running towards you
            for (int i = -2; i < W + 2; ++i) {
                uint32_t col = ((i + 64) / 5) % 2 ? C(15) : C(c);
                if (j < 2) col = C(j == 0 ? 0 : 7);
                if (j > 12) col = ((i + 64) % 5 < 3) ? (((i + 64) / 5) % 2 ? C(7) : C(c)) : 0;   // its scalloped edge
                if (col) put(X + i, Y - 20 + j, col);
            }
        for (int i = -2; i < W + 2; ++i) put(X + i, Y - 3, shade(110));
        return;
    }
    obBox(X + 1, Y + 6, W - 2, 4, 6, [&](int f, int i, int j) -> uint32_t {
        if (f == 0) return C(i == 0 || j == 0 ? 14 : 6);
        if (f == 1) return C(j == 6 ? 0 : (i % 6 == 0 ? 0 : 6));
        return C(j == 6 ? 0 : 8);
    });
    if (var == 3) for (int k = 0; k < 4; ++k) { line(X + 6 + k * 7, Y + 8, X + 10 + k * 7, Y + 6, C(6)); put(X + 10 + k * 7, Y + 6, C(15)); }   // arrows laid out
    else for (int k = 0; k < 4; ++k) obPlain(X + 4 + k * 8, Y + 4, 5, 3, 2, (k + var) % 2 ? 14 : 13, 15, (k + var) % 2 ? 6 : 5, 0);   // wares
}
static void artTarget(int X, int Y) {   // an archery butt: a straw boss on legs, its face to the south
    groundShadow(X + 9, Y + 15, 8, 2);
    for (int k = 0; k < 2; ++k) line(X + 3 + k * 10, Y + 15, X + 5 + k * 6, Y + 4, C(6));
    for (int j = -7; j <= 7; ++j) for (int i = -7; i <= 8; ++i) {
        float d = std::sqrt(float(i * i + j * j));
        if (i == 8) { if (std::abs(j) < 6) put(X + 8 + i, Y + 4 + j, C(6)); continue; }   // its thickness, east
        if (d > 7) continue;
        put(X + 8 + i, Y + 4 + j, d < 1.6f ? C(14) : d < 3.5f ? C(4) : d < 5.5f ? C(15) : d < 6.4f ? C(1) : C(14));
    }
}
static void artGrave(int X, int Y, int var) {   // a headstone, its face to the south, and the mound before it
    bool worn = var >= 10;
    int s = var % 3;
    for (int j = 0; j < 7; ++j) for (int i = -1; i <= 13; ++i) {   // the mound: earth, grassed over if old
        float e = float((i - 6) * (i - 6)) / 49 + float((j - 3) * (j - 3)) / 12;
        if (e <= 1) put(X + 1 + i, Y + 9 + j, (worn || (i + j) % 4) ? ((i * 7 + j * 3) % 5 == 0 ? C(10) : C(2)) : C(6));
    }
    for (int j = 0; j < 14; ++j) for (int i = 0; i < 12; ++i) {
        if (s == 0 && j < 3 && (i < 3 - j || i > 8 + j)) continue;
        if (s == 1 && j < 2 && (i < 2 || i > 9)) continue;
        uint32_t c = i == 0 ? C(15) : i >= 10 ? C(8) : worn ? dith(i, j, 8, 7) : C(7);
        put(X + 2 + i, Y - 4 + j, c);
    }
    if (s == 2) { box(X + 7, Y - 8, 2, 5, C(7)); box(X + 5, Y - 6, 6, 2, C(7)); }
    if (!worn) for (int k = 0; k < 3; ++k) box(X + 4, Y + k * 3, 6 - k * 2, 1, C(8));
    for (int i = 0; i < 12; ++i) put(X + 2 + i, Y + 10, C(0));
}
static void artPit(int X, int Y, int W, int H) {   // an open grave: the far side's earth wall going down, the dark, the spoil heaped beside
    for (int j = 0; j < H - 3; ++j) for (int i = 1; i < W - 1; ++i) put(X + i, Y + 1 + j, j < 5 ? C(j < 1 ? 14 : (i + j) % 3 ? 6 : 8) : (j < 8 ? dith(i, j, 0, 6) : C(0)));
    for (int i = 0; i < W; ++i) { put(X + i, Y, C(2)); put(X + i, Y + H - 2, C(2)); }
    for (int j = 0; j < H - 2; ++j) { put(X, Y + j, C(2)); put(X + W - 1, Y + j, C(2)); }
    for (int j = 0; j < 12; ++j) for (int i = 0; i < 8; ++i) {   // the spoil
        float e = float((i - 4) * (i - 4)) / 16 + float((j - 6) * (j - 6)) / 36;
        if (e <= 1) put(X + W + i, Y + 4 + j, i + j < 8 ? C(14) : (i * 3 + j) % 5 == 0 ? C(8) : C(6));
    }
}
static void artTent(int X, int Y, int W, int H, int var) {   // a ridge tent from above: the ridge running to you, two slopes, its open front
    int a = var ? 6 : 7, b = var ? 14 : 15;
    groundShadow(X + W / 2 + 3, Y + H + 1, W / 2 + 3, 4);
    int top = Y - 4, foot = Y + H - 6, mid = X + W / 2;
    for (int j = top; j <= foot; ++j)
        for (int i = 0; i < W; ++i) {
            bool left = i < W / 2;
            uint32_t c = left ? C((j - top) % 6 == 0 ? a : b) : C((j - top) % 6 == 0 ? 8 : a);   // the lit slope, the shaded one; their seams
            if (i == 0 || i == W - 1) c = C(left ? a : 8);
            if (X + i == mid || X + i == mid - 1) c = C(left ? 15 : 8);   // the ridge
            put(X + i, j, c);
        }
    for (int i = 0; i < W; ++i) put(X + i, top, C(8));
    for (int j = 0; j < 7; ++j) {   // the front: a triangle under the ridge's end, the flaps tied back, the dark within
        int hw = 1 + j * (W / 2 - 1) / 6;
        for (int i = -hw; i < hw; ++i) put(mid + i, foot + 1 + j, C(std::abs(i + 0.5f) > hw - 2 ? (i < 0 ? b : a) : 0));
    }
    line(mid - 1, foot + 1, mid - 1, foot - 3, C(6));   // the pole's top
    for (int k = 0; k < 2; ++k) { line(X + (k ? W - 1 : 0), top + 2, X + (k ? W + 5 : -6), top - 2, C(8)); line(X + (k ? W - 1 : 0), foot - 2, X + (k ? W + 5 : -6), foot + 2, C(8)); }   // guy ropes
}
static void artFire(int X, int Y, float t) {   // a camp fire: a ring of stones, crossed logs, flames, a little smoke
    int cx = X + 8, cy = Y + 9;
    for (int k = 0; k < 9; ++k) { float a = k * 0.698f; obPlain(cx + int(std::cos(a) * 7) - 2, cy + int(std::sin(a) * 4) - 1, 3, 2, 1, 7, 15, 8, 8); }
    line(cx - 5, cy - 1, cx + 4, cy + 2, C(6)); line(cx - 4, cy + 2, cx + 5, cy - 1, C(6));
    for (int k = 0; k < 6; ++k) { int fx = cx - 3 + k, fh = 3 + int(5 * std::fabs(std::sin(t * 7 + k * 1.3f))); for (int j = 0; j < fh; ++j) put(fx, cy - j, C(j > fh - 2 ? 14 : j > fh / 2 ? 12 : 4)); }
    for (int k = 0; k < 4; ++k) { float ph = std::fmod(t * 0.7f + k * 0.25f, 1.f); put(cx - int(ph * 6) + int(std::sin(t * 3 + k) * 2), cy - 8 - int(ph * 16), argb(160, 160, 160, int(160 * (1 - ph)))); }
}
static void artBarrel(int X, int Y, int var) {   // a cask: standing (its lid, its hoops) or on its side (its end to the east)
    if (var >= 2) {
        groundShadow(X + 5, Y + 8, 7, 2);
        for (int j = 0; j < 7; ++j) for (int i = 0; i < 9; ++i) put(X - 1 + i, Y + 1 + j, C(i == 1 || i == 6 ? 8 : j == 0 ? 14 : j == 6 ? 0 : 6));
        for (int j = -3; j <= 3; ++j) for (int i = -2; i <= 2; ++i) if (float(i * i) / 4 + float(j * j) / 9 <= 1) put(X + 9 + i, Y + 4 + j, C(std::abs(i) == 2 || std::abs(j) == 3 ? 8 : 14));
        return;
    }
    groundShadow(X + 3, Y + 8, 6, 2);
    obCyl(X + 4, Y - 1, 4, 3, 7, [](int i, int k) { return C(k == 2 || k == 6 ? 8 : k == 7 ? 0 : i < -1 ? 14 : i > 2 ? 0 : 6); }, 0);
    for (int j = -3; j <= 3; ++j) for (int i = -4; i <= 4; ++i) { float e = float(i * i) / 16 + float(j * j) / 9; if (e <= 1) put(X + 4 + i, Y - 1 + j, e > 0.6f ? C(8) : (i % 2 ? C(6) : C(14))); }
}
static void artCart(int X, int Y, int W, int H, int var) {   // a cart from above: its bed of planks and sides; overturned (0), its underside and wheels up
    groundShadow(X + W / 2 + 3, Y + H, W / 2 + 4, 4);
    if (var == 0) {
        obBox(X + 2, Y, W - 4, H - 6, 4, [&](int f, int i, int j) -> uint32_t {
            if (f == 0) return C(j % 5 == 0 ? 0 : (i % 8 == 0 ? 8 : 6));   // the underside: boards, axles
            return C(j == 4 ? 0 : 8);
        });
        for (int k = 0; k < 2; ++k) { int wx = X + 6 + k * (W - 16), wy = Y + 2; ring(wx + 3, wy + 4, 5, 4, C(6), 32); ring(wx + 3, wy + 4, 4, 3, C(14), 28); line(wx - 1, wy + 4, wx + 7, wy + 4, C(6)); line(wx + 3, wy, wx + 3, wy + 8, C(6)); }
        for (int k = 0; k < 6; ++k) put(X + W + 2 + k, Y + H - 2 + (k % 2), C(k % 2 ? 6 : 14));   // spilled sacks' grain
        return;
    }
    obBox(X + 2, Y, W - 4, H - 6, 6, [&](int f, int i, int j) -> uint32_t {
        if (f == 0) return C(i == 0 || i == W - 5 || j == 0 || j == H - 7 ? 14 : (j % 4 == 0 ? 8 : 6));
        return C(j == 6 ? 0 : (i % 6 == 0 ? 0 : 6));
    });
    for (int k = 0; k < 2; ++k) for (int j = 0; j < 10; ++j) for (int i = 0; i < 3; ++i) put(X + 4 + k * (W - 10) + i + 6, Y + H - 8 + j, C(j % 4 == 0 ? 14 : 6));   // its wheels, edge on
    line(X + 2, Y + H / 2, X - 10, Y + H / 2 + 2, C(6));
}
static void artWheel(int X, int Y) {   // a broken wheel lying in the grass
    int cx = X + 8, cy = Y + 8;
    ring(cx, cy, 6, 5, C(6), 40); ring(cx, cy, 5, 4, C(14), 36);
    for (int a = 0; a < 6; ++a) if (a != 2) line(cx, cy, cx + int(std::cos(a * 1.047f) * 5), cy + int(std::sin(a * 1.047f) * 4), C(6));
    box(cx - 1, cy - 1, 3, 2, C(8));
}
static void artWharf(int X, int Y, int W, int H) {   // the wharf: planks across, its east side in shade, posts with round tops
    for (int k = 1; k <= 4; ++k) for (int j = 0; j < H; ++j) put(X + W - 1 + k, Y + j + k, C(k == 4 ? 0 : 8));
    for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) put(X + i, Y + j, C(j % 4 == 3 ? 0 : i == 0 ? 14 : ((i + j * 7) % 13 == 0 ? 8 : 6)));
    for (int j = 2; j < H; j += 16) for (int k = 0; k < 2; ++k) {
        int px = k ? X + W + 1 : X - 3, py = Y + j;
        obCyl(px + 1, py, 2, 2, 4, [](int i, int) { return C(i < 0 ? 6 : 0); }, C(14));
    }
}
static void artCrate(int X, int Y, int W, int H) {   // a crate: its lid, its south and east sides, the slats
    obBox(X, Y - 3, W - 3, H - 2, 3, [&](int f, int i, int j) -> uint32_t {
        if (f == 0) return C(i == 0 || j == 0 ? 14 : (i == W - 4 || j == H - 3) ? 6 : (i + j) % 4 == 0 ? 6 : 14);
        if (f == 1) return C(j == 3 ? 0 : i % 4 == 0 ? 6 : 14);
        return C(j == 3 ? 0 : 6);
    });
}
static void artShafts(int X, int Y, int W) {   // the mine's timbering against the wall: posts and a cap, top lit
    for (int i = 0; i < W; i += 12) obPlain(X + i, Y - 10, 3, 2, 2, 14, 14, 6, 8), box(X + i + 2, Y - 8, 3, 18, C(6)), box(X + i + 2, Y - 8, 1, 18, C(14));
    obPlain(X, Y - 12, W, 3, 2, 14, 14, 6, 8);
}
static void artHelm(int X, int Y) {   // a dented helm in the grass: its dome from above
    for (int j = -3; j <= 3; ++j) for (int i = -4; i <= 4; ++i) { float e = float(i * i) / 16 + float(j * j) / 9; if (e <= 1) put(X + 4 + i, Y + 4 + j, e > 0.7f ? C(0) : (i + j < -1 ? C(15) : C(8))); }
    box(X + 1, Y + 7, 7, 1, C(8));
}
static void artBanner(int X, int Y, int var, float t) {   // a torn banner on a broken pole, leaning
    line(X + 4, Y + 8, X + 1, Y - 12, C(6)); line(X + 5, Y + 8, X + 2, Y - 12, C(0));
    for (int j = 0; j < 8; ++j) for (int i = 0; i < 7 - (j % 3); ++i) put(X + 3 + i + int(std::sin(t * 3 + i * 0.7f) * 0.8f) - j / 3, Y - 11 + j, C(var % 3 == 0 ? (j == 3 ? 14 : 4) : (j == 3 ? 15 : 1)));
}
