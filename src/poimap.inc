// ---- Points of interest: what they change on the map (after the edits are read) ----
// The dungeons' rooms carved with the cave tiles in the south-east rock (dunDefs, poi.inc), each a
// labelled, hidden area; their doors (the ways in from the world, the stairs between the tower's
// levels); and a glade cleared for the stone circle. All of it goes into the edits as if painted
// in the editor - so the editor shows it, and saving there keeps it - and is put back each time
// the edits are read (it is the same every time).

static bool poiOn() { return gUseEdits && gPoiReady; }
static int poiLabelId(int cx, int cy) {
    for (int i = 0; i < (int)gLabels.size(); ++i) {
        const EdLabel& l = gLabels[i];
        if (cx >= l.x0 * 4 && cx < (l.x1 + 1) * 4 && cy >= l.y0 * 4 && cy < (l.y1 + 1) * 4) return i;
    }
    return -1;
}
static bool inPoiDungeon() {
    if (gInside >= 0) return false;
    int k = poiLabelId(gPlayer.x >> 3, gPlayer.y >> 3);
    if (k < 0) return false;
    for (auto& d : dunDefs()) if (gLabels[k].name == d.name) return true;
    return false;
}

static void poiCarve(const DunDef& d) {
    if (gCaveBase < 0) return;
    int w = d.x1 - d.x0 + 1, h = d.y1 - d.y0 + 1;
    std::vector<uint8_t> v((w + 1) * (h + 1), 1);   // block corners: 1 rock, 2 floor
    for (auto& f : d.floors)
        for (int by = f[1]; by <= f[3]; ++by)
            for (int bx = f[0]; bx <= f[2]; ++bx)
                for (int k = 0; k < 4; ++k) v[(by - d.y0 + (k >> 1)) * (w + 1) + (bx - d.x0 + (k & 1))] = 2;
    for (int by = d.y0; by <= d.y1; ++by)
        for (int bx = d.x0; bx <= d.x1; ++bx) {
            int i = bx - d.x0, j = by - d.y0, m = 0;
            int c[4] = {v[j * (w + 1) + i], v[j * (w + 1) + i + 1], v[(j + 1) * (w + 1) + i], v[(j + 1) * (w + 1) + i + 1]};
            for (int k = 0; k < 4; ++k) if (c[k] != 2) m |= 1 << k;
            int t = m == 0 ? ((bx * 7 + by * 13) % 5 == 0 && gCaveCount > 16 ? 16 : 0) : m;
            gPaint[by * EB + bx] = (int16_t)(gCaveBase + t);
            gHide[by * EB + bx] = 1;
        }
    if (d.exitBx >= 0 && gCaveCount > 17) gPaint[d.exitBy * EB + d.exitBx] = (int16_t)(gCaveBase + 17);
    bool have = false;
    for (auto& l : gLabels) have |= l.name == d.name;
    if (!have) gLabels.push_back({d.x0, d.y0, d.x1, d.y1, d.name});
}

// (This port) Clearing ground among trees for a point of interest, a whole tree at a time: each
// tree shape (its cells joined side by side) that reaches into the ellipse goes, cell by cell,
// down to bare ground; every other tree, and every cell of ground, stays as it was.
static int gTreeDbg = 0;
static int poiClearTrees(int cx, int cy, int rx, int ry, bool apply) {
    const int R = 40, W = 2 * R + 1;
    auto at = [&](int i, int j) { return cellAt(cx - R + i, cy - R + j); };
    std::vector<int> comp(W * W, -1);
    std::vector<int> size;
    std::vector<bool> edge, want;
    for (int j = 0; j < W; ++j)
        for (int i = 0; i < W; ++i) {
            if (comp[j * W + i] >= 0 || cellClass(at(i, j)) == 0) continue;
            int id = (int)size.size(), n = 0; bool e = false, w = false;
            std::vector<int> st{j * W + i}; comp[j * W + i] = id;
            while (!st.empty()) {
                int k = st.back(); st.pop_back(); ++n;
                int x = k % W, y = k / W;
                e |= x == 0 || y == 0 || x == W - 1 || y == W - 1;
                float dx = float(x - R) / rx, dy = float(y - R) / ry;
                w |= dx * dx + dy * dy <= 1;
                const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (auto& d : D) {
                    int nx = x + d[0], ny = y + d[1];
                    if (nx < 0 || ny < 0 || nx >= W || ny >= W || comp[ny * W + nx] >= 0 || cellClass(at(nx, ny)) == 0) continue;
                    comp[ny * W + nx] = id; st.push_back(ny * W + nx);
                }
            }
            size.push_back(n); edge.push_back(e); want.push_back(w);
        }
    int cost = 0;
    for (size_t k = 0; k < size.size(); ++k) if (want[k]) cost += edge[k] ? 1 << 20 : size[k];
    if (!apply) return cost;
    if (gTreeDbg) for (size_t k = 0; k < size.size(); ++k) if (want[k]) printf("tree shape %zu: %d cells%s\n", k, size[k], edge[k] ? " (runs on)" : "");
    // Bare ground: the tiles nearby that are open in every cell; and their cells.
    std::vector<int> ground;
    std::vector<bool> isGround(4096, false);
    for (int by = (cy - R) / 4; by <= (cy + R) / 4; ++by)
        for (int bx = (cx - R) / 4; bx <= (cx + R) / 4; ++bx) {
            int t = blockTile(bx, by);
            if (t < 0) continue;
            bool open = true;
            for (int k = 0; k < 16 && open; ++k) open = cellClass(gT4[t * 16 + k]) == 0;
            if (!open) continue;
            if (std::find(ground.begin(), ground.end(), t) == ground.end()) ground.push_back(t);
            for (int k = 0; k < 16; ++k) if (gT4[t * 16 + k] >= 0 && gT4[t * 16 + k] < 4096) isGround[gT4[t * 16 + k]] = true;
        }
    if (ground.empty()) return cost;
    // What goes: the shapes reaching in (never one running on past the edge of the search: that is
    // a whole wood); then the canopy's overhang - cells you can walk on, drawn as no ground, that
    // touch what goes and no tree that stays.
    std::vector<uint8_t> gone(W * W, 0);
    for (int k = 0; k < W * W; ++k) if (comp[k] >= 0 && want[comp[k]] && !edge[comp[k]]) gone[k] = 1;
    auto keptTree = [&](int x, int y) { int c = comp[y * W + x]; return c >= 0 && !gone[y * W + x]; };
    for (int ring = 0; ring < 3; ++ring) {
        std::vector<int> add;
        for (int y = 1; y < W - 1; ++y)
            for (int x = 1; x < W - 1; ++x) {
                if (gone[y * W + x] || comp[y * W + x] >= 0) continue;
                int c = at(x, y);
                if (c >= 0 && c < 4096 && isGround[c]) continue;
                bool byGone = false, byKept = false;
                for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { byGone |= gone[(y + j) * W + x + i] != 0; byKept |= keptTree(x + i, y + j); }
                if (byGone && !byKept) add.push_back(y * W + x);
            }
        for (int k : add) gone[k] = 1;
    }
    for (int y = 0; y < W; ++y)
        for (int x = 0; x < W; ++x) {
            if (!gone[y * W + x]) continue;
            int wx = (cx - R + x) & 2047, wy = (cy - R + y) & 2047;
            int t = ground[((wx >> 2) * 7 + (wy >> 2) * 13) % ground.size()];
            gCellOv[(uint32_t)(wy << 11 | wx)] = (int16_t)gT4[t * 16 + (wy & 3) * 4 + (wx & 3)];
            gCellOvB[(wy >> 2) * EB + (wx >> 2)] = 1;
        }
    return cost;
}

// A glade for the stone circle.
static void poiGlade() {
    if (getenv("TOL_NOGLADE")) return;
    gTreeDbg = getenv("TOL_TREEDBG") != nullptr;
    // Where, near the pin, the fewest trees need to go (the nearer the better, between equals).
    int best = 1 << 30;
    gGladeX = PIN[10][0]; gGladeY = PIN[10][1];
    for (int dy = -14; dy <= 14; dy += 2)
        for (int dx = -14; dx <= 14; dx += 2) {
            int c = poiClearTrees(PIN[10][0] + dx, PIN[10][1] + dy, 8, 6, false) * 4 + dx * dx + dy * dy;
            if (c < best) { best = c; gGladeX = PIN[10][0] + dx; gGladeY = PIN[10][1] + dy; }
        }
    poiClearTrees(gGladeX, gGladeY, 8, 6, true);
    if (gTreeDbg) printf("glade at %d,%d (pin %d,%d)\n", gGladeX, gGladeY, PIN[10][0], PIN[10][1]);
}

static void poiApplyMap() {
    gCellOv.clear(); std::fill(gCellOvB.begin(), gCellOvB.end(), 0);
    if (!gUseEdits) return;
    poiGlade();
    for (auto& d : dunDefs()) poiCarve(d);
    gCaveV.clear();   // (the editor reads the cave's corners afresh)
    gPoiReady = false;
    poiLayout();
    for (auto& pd : gPoiDoors) {
        bool have = false;
        for (auto& d : gDoors) have |= d.cx == pd.cx && d.cy == pd.cy && d.name == pd.name;
        if (!have) gDoors.push_back({pd.cx, pd.cy, pd.name});
    }
}
