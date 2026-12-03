// ---- Points of interest (this port's own; docs/poi-plan.md) ----
// What stands at the 32 places marked on the map with the editor's tool 6. Each is laid out when the
// map edits are read (poiLayout, from poimap.inc's poiApplyMap): props drawn here over the map's
// cells (some solid), people who only talk, places to read or use, creatures that keep to their
// place, treasure, and the dungeons' rooms (carved in the far south-east rock, beside the lairs).
//
// Pins (cells), and what is there:
//   1 scout's body   2 traveller's body   3 black well   4 raven   5 talking tree   6 the Asp's hut
//   7 orc hole (a dungeon)   8 Grey Abbot shrine   9 will-o'-wisp   10 stone circle (a hum)
//   11 bear traps, the poacher   12 Elden waymarker   13 old battlefield   14 fisherman (sea monsters)
//   15 the Gypsy's caravan   16 archery stall (the bow)   17 great doors, south   18 the sunken mine
//   19 haunted graveyard (the Pale Knight)   20 bandit camp   21 river fisherman (a fish)
//   22 smugglers' caves   23 market stalls (arrows)   24 the north gate   25 old trade road
//   26 overturned cart   27 the green dragon's tower (five levels down)   28 the witch (a frog)
//   29 the little graveyard   30 the mad apprentice's ruin (stairs down)   31 the lighthouse   32 a ship at a wharf

static const int PIN[33][2] = {{0, 0},
    {658, 245}, {640, 218}, {612, 256}, {542, 166}, {446, 218}, {417, 129}, {338, 182}, {448, 282}, {318, 281}, {448, 541},
    {546, 404}, {832, 345}, {1330, 370}, {1349, 521}, {820, 625}, {864, 1412}, {955, 1423}, {1154, 1522}, {1856, 437}, {1470, 1480},
    {1474, 1401}, {1678, 1454}, {400, 648}, {300, 43}, {203, 369}, {297, 164}, {1214, 892}, {1498, 639}, {863, 727}, {708, 1312},
    {648, 1018}, {707, 1156}};
static int gGladeX = 0, gGladeY = 0;   // the stone circle's middle: near pin 10, where fewest trees go (poimap.inc)

// ---- The dungeons' shapes (blocks of 4x4 cells): the label's rectangle, the floors carved in it,
// the daylight exit (a block below a floor, or -1: stairs instead) ----
struct DunDef { const char* name; int x0, y0, x1, y1; std::vector<std::array<int, 4>> floors; int exitBx, exitBy; };
static const std::vector<DunDef>& dunDefs() {
    static const std::vector<DunDef> d = {
        {"OrcHole", 440, 489, 456, 502, {{444, 497, 449, 499}, {446, 494, 447, 496}, {441, 491, 448, 493}, {449, 492, 451, 493}, {452, 490, 455, 497}}, 446, 500},
        {"GreenTower", 380, 429, 392, 440, {{382, 431, 390, 438}}, -1, -1},
        {"GreenTower2", 395, 429, 407, 440, {{397, 431, 405, 438}}, -1, -1},
        {"GreenTower3", 410, 429, 422, 440, {{412, 431, 420, 438}}, -1, -1},
        {"GreenTower4", 425, 429, 437, 440, {{427, 431, 435, 438}}, -1, -1},
        {"GreenTower5", 441, 427, 457, 444, {{443, 429, 455, 442}}, -1, -1},
        {"Apprentice", 377, 491, 393, 504, {{380, 499, 386, 502}, {382, 496, 383, 498}, {379, 492, 388, 495}, {389, 493, 390, 495}, {389, 495, 392, 502}}, -1, -1},
        {"SunkenMine", 417, 489, 438, 504, {{425, 497, 429, 501}, {420, 499, 424, 500}, {419, 492, 423, 498}, {430, 498, 434, 499}, {431, 491, 436, 497}}, 427, 502},
        {"Smugglers", 395, 489, 415, 503, {{403, 497, 407, 500}, {397, 491, 401, 497}, {400, 497, 402, 498}, {408, 494, 409, 497}, {408, 490, 414, 493}}, 405, 501},
    };
    return d;
}
// The tower's levels: the way up (in) at the room's top-left, the way down at its bottom-right.
static void towerStairs(int level, int& upx, int& upy, int& downx, int& downy) {
    const DunDef& d = dunDefs()[1 + level];
    auto& f = d.floors[0];
    upx = f[0] * 4 + 5; upy = f[1] * 4 + 1;   // (the flight against the north wall)
    downx = f[2] * 4 - 1; downy = f[3] * 4 - 1;
}

enum PropKind { PR_BODY, PR_STUMP, PR_WELL, PR_FACE, PR_RUIN, PR_SHRINE, PR_STONE, PR_TRAP, PR_HUT, PR_WAYSTONE, PR_HOLE,
                PR_HELM, PR_BANNER, PR_CAIRN, PR_WAGON, PR_STALL, PR_TARGET, PR_DOORS, PR_CAVE, PR_GRAVE, PR_PIT, PR_TENT,
                PR_FIRE, PR_BARREL, PR_CART, PR_LIGHTHOUSE, PR_WHARF, PR_SHIP, PR_TOWER, PR_WITCHHUT, PR_CAULDRON,
                PR_ROADSTONE, PR_WHEEL, PR_SHAFTS, PR_PAD, PR_CRATE, PR_UP, PR_DOWN, PR_BOOKS, PR_VEIN, PR_PUDDLE, PR_SIGN, PR_APRON };
struct Prop { int kind, x, y, w, h, var; };            // the cells it covers: x, y, w, h
struct PoiNpc { int id, type, colour, cx, cy; };
struct Spot { int id, cx, cy, r; std::string verb, label; };
struct Foe { int cx, cy, type, colour; float hp, power; int kind; bool daily, nightOnly; };
struct Loot { int id, cx, cy; };
struct PoiDoor { int cx, cy; std::string name; };
enum FoeKind { FK_PLAIN, FK_BANDIT, FK_PALE, FK_DRAGON, FK_CAPTAIN, FK_APPRENTICE, FK_CHIEF };

static std::vector<Prop> gProps;
static std::vector<PoiNpc> gNpcs;
static std::vector<Spot> gSpots;
static std::vector<Foe> gFoes;
static std::vector<Loot> gLoot;
static std::vector<PoiDoor> gPoiDoors;                  // doors to add (poimap.inc)
static std::vector<char> gFoeSlain, gLootTaken;
static bool gPoiReady = false;

// What is remembered (saved): a handful of numbers.
enum PoiVar { V_SEAON, V_ALIGN, V_FISH21, V_FISHWAIT, V_RAVENWAIT, V_WITCHWAIT, V_WAYWAIT, V_WISPWAIT, V_HOURS,
              V_TRAPS, V_ASP, V_SHRINE, V_TREE, V_PRINCESS, V_CHAT, V_DAY, V_KEEPER, V_N = 32 };
static int gPV[V_N];
static std::string gPoiAsk;                             // a question over the choices (the Gypsy, the well...)
static int gGypL = 0, gGypG = 0;

static bool poiOn();
static int poiLabelId(int cx, int cy);
static bool inPoiDungeon();

// Special places found by the layout.
static int gRavenX, gRavenY, gWispX0, gWispY0, gCircleX, gCircleY, gCampX, gCampY, gPadX, gPadY, gPrincessX, gPrincessY;
static int gTrapX[5], gTrapY[5];

// ---- The map underneath ----
static int baseCls(int x, int y) { return cellClass(cellAt(x, y)); }
static bool isWater(int x, int y) { int c = cellAt(x, y); return c == gSeaCell || (c >= 160 && c < 192); }
static uint8_t& poiCell(int x, int y) { return gPoiCls[((y & 2047) << 11) | (x & 2047)]; }
static bool freeRect(int x, int y, int w, int h, int m) {
    for (int j = y - m; j < y + h + m; ++j)
        for (int i = x - m; i < x + w + m; ++i)
            if (baseCls(i, j) != 0 || buildingAt(i, j) >= 0 || poiCell(i, j) != 255) return false;
    return true;
}
// The nearest free w x h (with a margin) to a cell: its top-left.
static bool nearFree(int cx, int cy, int w, int h, int m, int maxR, int& ox, int& oy) {
    for (int r = 0; r <= maxR; ++r)
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                int x = cx + dx - w / 2, y = cy + dy - h / 2;
                if (freeRect(x, y, w, h, m)) { ox = x; oy = y; return true; }
            }
    ox = cx - w / 2; oy = cy - h / 2;
    return false;
}
static bool rock(int x, int y) { return baseCls(x, y) == 1 && !isWater(x, y); }
// A cliff: w columns where solid rock begins at row y (behind it two more rows of rock), with
// somewhere to stand within four rows in front - to the north (openN) or the south. The jagged
// rock just in front is paved over (an apron) so the way is clear.
static bool findFace(int cx, int cy, int w, bool openN, int maxR, int& ox, int& oy) {
    int best = 1 << 30;
    for (int dy = -maxR; dy <= maxR; ++dy)
        for (int dx = -maxR; dx <= maxR; ++dx) {
            int x = cx + dx - w / 2, y = cy + dy, s = openN ? 1 : -1;
            bool ok = true;
            int half = 0;
            for (int i = 0; i < w && ok; ++i) {
                ok = rock(x + i, y + s) && rock(x + i, y + 2 * s);
                half += rock(x + i, y);
            }
            if (!ok || half * 2 < w || !heroFits(x + w / 2, y - 4 * s)) continue;
            int d = dx * dx + dy * dy;
            if (d < best) { best = d; ox = x; oy = y; }
        }
    return best < (1 << 30);
}

static void addProp(int kind, int x, int y, int w, int h, int var, int cls) {   // cls: 1 solid, 0 walkable, -1 as the map is
    gProps.push_back({kind, x, y, w, h, var});
    if (cls >= 0) for (int j = y; j < y + h; ++j) for (int i = x; i < x + w; ++i) poiCell(i, j) = (uint8_t)cls;
}
static void addNpc(int id, int type, int colour, int cx, int cy) {
    gNpcs.push_back({id, type, colour, cx, cy});
    for (int j = cy; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) poiCell(i, j) = 1;
}
static void addSpot(int id, int cx, int cy, int r, const std::string& verb, const std::string& label) { gSpots.push_back({id, cx, cy, r, verb, label}); }
static void addFoe(int cx, int cy, int type, int colour = -1, float hp = 1, float power = 1, int kind = FK_PLAIN, bool daily = false, bool nightOnly = false) {
    gFoes.push_back({cx, cy, type, colour, hp, power, kind, daily, nightOnly});
}
static void addLoot(int id, int cx, int cy) { gLoot.push_back({id, cx, cy}); }
// Something solid, w x h, near a cell (with room to walk round it); returns where.
static void near(int kind, int cx, int cy, int w, int h, int var, int m, int& x, int& y, int cls = 1) {
    if (cls != 1 || !nearFree(cx, cy, w, h, m + 1, 5, x, y)) nearFree(cx, cy, w, h, m, 24, x, y);   // room round it, if there is room
    addProp(kind, x, y, w, h, var, cls);
}
// ---- The game's own cells, copied in (over the map, through the cell-override layer) ----
static void ovCell(int x, int y, int c) {
    x &= 2047; y &= 2047;
    gCellOv[(uint32_t)(y << 11 | x)] = (int16_t)c;
    gCellOvB[(y >> 2) * EB + (x >> 2)] = 1;
}
static float cellBlack(int c) {   // how much of a cell is drawn black (shadow)
    if (!gCellImg || c < 0 || c >= 640) return 0;
    int n = 0;
    for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) n += (gCellImg->px[((c / 40) * 8 + j) * gCellImg->w + (c % 40) * 8 + i] & 0xFFFFFF) == 0;
    return n / 64.f;
}
static int bldCell(int bi, int level, int x, int y) {   // a building's cell on one of its levels
    const Building& b = gBuildings[bi];
    const BuildingType& t = BTYPES[b.type];
    int v = gBld[t.off + level * t.w * t.h + ((y - b.y) / 4) * t.w + (x - b.x) / 4];
    return gT4[(207 + v) * 16 + (y & 3) * 4 + (x & 3)];
}
// A castle tower standing on its own, from the castle's corner towers (LORE's own cells): each has
// walls joined to two of its sides, so each part comes from one where that part is clean - the top
// rows from the north-west tower, the west side from the south-west one, the east side from the
// south-east one (all three are cell for cell alike). (ox, oy): where its brick roof's first cell
// goes; k: cells taken out of the middle each way (a smaller tower). Plain ground is left as it is.
static const int TOWER_R0 = -6, TOWER_R1 = 16;   // the cells it covers, about the roof's first cell
static void stampTower(int ox, int oy, int k) {
    static const int SRC[3][2] = {{540, 524}, {604, 668}, {716, 668}};
    for (int vv = TOWER_R0; vv <= TOWER_R1 - k; ++vv)
        for (int uu = TOWER_R0; uu <= TOWER_R1 - k; ++uu) {
            int u = uu < 3 ? uu : uu + k, v = vv < 3 ? vv : vv + k;
            int s = v <= 2 ? 0 : u <= 4 ? 1 : 2;
            int c = mapCell(SRC[s][0] + u, SRC[s][1] + v);
            if (cellClass(c) == 0 && cellBlack(c) < 0.2f) continue;
            ovCell(ox + uu, oy + vv, c);
        }
    for (int vv = -1; vv <= 9 - k; ++vv)   // its roof, within the battlements: not a place to stand
        for (int uu = -1; uu <= 9 - k; ++uu) poiCell(ox + uu, oy + vv) = 1;
}
// Is there room for a tower (k as above) with its roof's first cell at (ox, oy)?
static bool towerFits(int ox, int oy, int k) { return freeRect(ox + TOWER_R0, oy + TOWER_R0, TOWER_R1 - k - TOWER_R0 + 1, TOWER_R1 - k - TOWER_R0 + 1, 0); }
static bool nearTower(int cx, int cy, int k, int maxR, int& ox, int& oy) {
    int half = (TOWER_R1 - k + TOWER_R0) / 2;
    for (int r = 0; r <= maxR; ++r)
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx)
                if (std::max(std::abs(dx), std::abs(dy)) == r && towerFits(cx + dx - half, cy + dy - half, k)) { ox = cx + dx - half; oy = cy + dy - half; return true; }
    return false;
}
// The game's own stairs (the inn's, building 0): up - its ground floor's stone flight against the
// wall (7 x 6 cells); down - its upper floor's stairwell (4 x 4). The inn's brick floor is left out
// (the floor here shows through). (cx, cy): the cell to step on, where the door is.
static void stampStairs(bool up, int cx, int cy) {
    if (gBuildings.empty()) return;
    int lv = up ? 2 : 1, sx = up ? 569 : 572, sy = up ? 554 : 556, w = up ? 7 : 4, h = up ? 6 : 4;
    int dx = up ? cx - 4 : cx - 2, dy = up ? cy - 3 : cy - 2;   // (up: the middle of the steps; down: of the well)
    int floor = bldCell(0, lv, 566, 557);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            int c = bldCell(0, lv, sx + i, sy + j);
            if (c == floor) continue;
            ovCell(dx + i, dy + j, c);
            int k = cellClass(c);
            poiCell(dx + i, dy + j) = (uint8_t)(k == 3 || k == 4 ? 0 : k);
        }
    if (!up) for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) poiCell(dx + i, dy + j) = 0;   // into the well's mouth
}
static void nearNpc(int id, int type, int colour, int cx, int cy, int& x, int& y) {
    int ox, oy;
    nearFree(cx, cy, 3, 2, 2, 24, ox, oy);
    x = ox + 1; y = oy;
    addNpc(id, type, colour, x, y);
}

// Spots (what you can do where), by number.
enum SpotId { S_SCOUT = 1, S_TRAVELLER, S_WELL, S_TREE, S_RUIN, S_SHRINE, S_STONES, S_POACHER, S_WAYSTONE, S_ORDER, S_CAIRN,
              S_FISH14, S_GYPSY, S_ARCHERY, S_SDOORS, S_GRAVES19, S_FISH21, S_FLETCHER, S_TRINKET, S_MAPS, S_NGATE,
              S_ROADSTONE, S_LETTER, S_WITCH, S_KEEPER, S_LIGHTDOOR, S_SHIP, S_PRINCESS, S_PAD, S_BOOK1, S_BOOK2, S_DIARY,
              S_LEDGER, S_EPITAPH = 100 };

// ---- The layout ----
static void poiLayout() {
    gProps.clear(); gNpcs.clear(); gSpots.clear(); gFoes.clear(); gLoot.clear(); gPoiDoors.clear();
    gPoiCls.assign(2048 * 2048, 255);
    int x, y, nx, ny;
    auto P = [](int n, int k) { return PIN[n][k]; };

    // 1 The scout: on the path, his note; a ration beside him.
    near(PR_BODY, P(1, 0), P(1, 1), 3, 2, 0, 1, x, y, -1);
    addSpot(S_SCOUT, x + 1, y, 3, "Read the note", "a fallen scout");
    addLoot(19, x + 4, y + 1);
    // 2 The traveller, against a tree; a purse.
    near(PR_BODY, P(2, 0), P(2, 1), 3, 2, 1, 1, x, y, -1);
    addSpot(S_TRAVELLER, x + 1, y, 3, "Read the diary", "a dead traveller");
    addLoot(POUCH, x - 1, y + 1);
    // 3 The black well.
    near(PR_WELL, P(3, 0), P(3, 1), 3, 3, 0, 2, x, y);
    addSpot(S_WELL, x + 1, y + 1, 3, "Drop in a coin", "an old well");
    // 4 The raven, on a stump.
    near(PR_STUMP, P(4, 0), P(4, 1), 2, 2, 0, 2, x, y);
    gRavenX = x * 8 + 8; gRavenY = y * 8 - 2;
    // 5 The talking tree: a face in the bark of the nearest tree that stands by open ground.
    {
        int best = 1 << 30, fx = P(5, 0), fy = P(5, 1);
        for (int j = -10; j <= 10; ++j)
            for (int i = -10; i <= 10; ++i) {
                int tx = P(5, 0) + i, ty = P(5, 1) + j;
                if (!rock(tx, ty) || !rock(tx, ty - 1) || !rock(tx - 1, ty) || !rock(tx + 1, ty) || baseCls(tx, ty + 1) != 0 || baseCls(tx, ty + 2) != 0) continue;
                if (i * i + j * j < best) { best = i * i + j * j; fx = tx; fy = ty; }
            }
        addProp(PR_FACE, fx - 1, fy - 1, 3, 2, 0, -1);
        addSpot(S_TREE, fx, fy + 1, 3, "Talk", "an old willow");
    }
    // 6 The Asp's old hideout.
    near(PR_RUIN, P(6, 0), P(6, 1), 5, 3, 0, 1, x, y, -1);   // (rubble: walked over)
    addSpot(S_RUIN, x + 2, y + 3, 3, "Search the ashes", "a burnt-out hut");
    // 7 The orc hole: a pit with a ladder, the way into the orcs' warren.
    near(PR_HOLE, P(7, 0), P(7, 1), 4, 3, 0, 2, x, y, 0);
    gPoiDoors.push_back({x + 2, y + 1, "OrcHole"});
    // 8 The Grey Abbot's shrine.
    near(PR_SHRINE, P(8, 0), P(8, 1), 2, 2, 0, 2, x, y);
    addSpot(S_SHRINE, x + 1, y + 2, 3, "Look", "a defaced shrine");
    // 9 The wisp's haunt.
    nearFree(P(9, 0), P(9, 1), 1, 1, 1, 12, gWispX0, gWispY0);
    // 10 The stone circle: eight stones round a clearing (poimap.inc has cleared it of trees).
    {
        gCircleX = gGladeX ? gGladeX : P(10, 0); gCircleY = gGladeY ? gGladeY : P(10, 1);
        for (int k = 0; k < 8; ++k) {
            float a = k * 0.7854f + 0.39f;
            int sx = gCircleX + int(std::lround(std::cos(a) * 6)) - 1, sy = gCircleY + int(std::lround(std::sin(a) * 5)) - 1;
            addProp(PR_STONE, sx, sy, 2, 2, k, 1);
        }
        addSpot(S_STONES, gCircleX, gCircleY, 4, "Look", "a ring of standing stones");
    }
    // 11 The poacher's hut, the poacher, and five traps round about.
    near(PR_HUT, P(11, 0), P(11, 1), 5, 4, 0, 2, x, y);
    nearNpc(1, 10, 6, x + 7, y + 5, nx, ny);
    addSpot(S_POACHER, nx, ny + 1, 3, "Talk", "the poacher");
    {
        int n = 0;
        unsigned seed = 7;
        for (int tries = 0; tries < 4000 && n < 5; ++tries) {
            seed = seed * 1103515245u + 12345u;
            int tx = x + 2 + int((seed >> 8) % 29) - 14, ty = y + 2 + int((seed >> 16) % 25) - 12;
            if (std::abs(tx - (x + 2)) < 5 && std::abs(ty - (y + 2)) < 5) continue;
            if (!heroFits(tx, ty) || poiCell(tx, ty) != 255) continue;
            bool apart = true;
            for (int k = 0; k < n; ++k) if (std::abs(gTrapX[k] - tx) < 4 && std::abs(gTrapY[k] - ty) < 4) apart = false;
            if (!apart) continue;
            gTrapX[n] = tx; gTrapY[n] = ty;
            addProp(PR_TRAP, tx, ty, 1, 1, n, -1);
            n++;
        }
    }
    // 12 The Elden waymarker.
    near(PR_WAYSTONE, P(12, 0), P(12, 1) + 7, 2, 2, 0, 2, x, y);   // (in the meadow below the pin: the pin is in a narrow way)
    addSpot(S_WAYSTONE, x + 1, y + 2, 3, "Read the stone", "an ancient stone");
    addLoot(ARROWS, x + 4, y + 3);

    // 13 The old battlefield.
    near(PR_CAIRN, P(13, 0), P(13, 1), 2, 2, 0, 2, x, y);
    addSpot(S_CAIRN, x + 1, y + 2, 3, "Read", "a cairn");
    near(PR_BODY, P(13, 0) + 8, P(13, 1) + 3, 3, 2, 2, 1, nx, ny, -1);
    addSpot(S_ORDER, nx + 1, ny, 3, "Read the order", "a fallen captain");
    for (int k = 0; k < 6; ++k) { int hx, hy; nearFree(P(13, 0) - 10 + k * 4, P(13, 1) + (k % 3) * 4 - 4, 1, 1, 0, 6, hx, hy); addProp(k % 2 ? PR_HELM : PR_BANNER, hx, hy, 1, 1, k, -1); }
    for (int k = 0; k < 2; ++k) { int bx, by; nearFree(P(13, 0) - 6 + k * 14, P(13, 1) - 5, 3, 2, 1, 8, bx, by); addProp(PR_BODY, bx, by, 3, 2, 3 + k, -1); }
    for (int k = 0; k < 4; ++k) addFoe(P(13, 0) - 9 + k * 6, P(13, 1) + (k % 2 ? 6 : -6), 61, -1, 1, 1, FK_PLAIN, true);
    addFoe(P(13, 0) - 4, P(13, 1) + 10, 62, -1, 1, 1, FK_PLAIN, true);
    addFoe(P(13, 0) + 6, P(13, 1) - 10, 62, -1, 1, 1, FK_PLAIN, true);
    for (int k = 0; k < 3; ++k) addFoe(P(13, 0) - 12 + k * 12, P(13, 1) + 12, 61, -1, 1, 1, FK_PLAIN, true, true);
    addLoot(ARROWS, P(13, 0) + 3, P(13, 1) + 7);
    // 14 The fisherman by the sea.
    nearNpc(2, 10, 9, P(14, 0), P(14, 1), nx, ny);
    addSpot(S_FISH14, nx, ny + 1, 3, "Talk", "a fisherman");
    // 15 The Gypsy and her caravan.
    near(PR_WAGON, P(15, 0) - 4, P(15, 1), 6, 4, 0, 2, x, y);
    nearNpc(3, 47, 13, x + 8, y + 3, nx, ny);
    addSpot(S_GYPSY, nx, ny + 1, 3, "Talk", "the Gypsy");
    { int fx, fy; nearFree(x + 3, y + 7, 2, 2, 1, 6, fx, fy); addProp(PR_FIRE, fx, fy, 2, 2, 0, 1); }
    // 16 The archery stall: targets, and the bow on the counter.
    near(PR_STALL, P(16, 0), P(16, 1), 5, 3, 3, 2, x, y);
    addSpot(S_ARCHERY, x + 2, y + 3, 3, "Look", "an archery stall");
    addLoot(BOW, x + 2, y + 4);
    for (int k = 0; k < 3; ++k) { int tx, ty; nearFree(x + 10 + k * 5, y - 2, 2, 2, 1, 6, tx, ty); addProp(PR_TARGET, tx, ty, 2, 2, k, 1); }
    // 17 The great doors in the southern mountains.
    for (int w : {8, 6})
        if (findFace(P(17, 0), P(17, 1), w, true, 12, x, y)) { addProp(PR_APRON, x, y - 3, w, 3, 0, 0); addProp(PR_DOORS, x, y, w, 4, 0, 1); addSpot(S_SDOORS, x + w / 2, y - 2, 3, "Look", "great doors"); break; }
    // 18 The sunken mine: a dark mouth in the rock.
    if (findFace(P(18, 0), P(18, 1), 5, true, 14, x, y)) {
        addProp(PR_APRON, x, y - 3, 5, 3, 1, 0);
        addProp(PR_CAVE, x, y, 5, 2, 0, 0);
        gPoiDoors.push_back({x + 1, y + 1, "SunkenMine"}); gPoiDoors.push_back({x + 3, y + 1, "SunkenMine"});
    }
    // 19 The haunted graveyard: worn stones, the dead, and their lord.
    for (int k = 0; k < 8; ++k) { int gx, gy; nearFree(P(19, 0) - 9 + (k % 4) * 6, P(19, 1) - 4 + (k / 4) * 7, 2, 2, 1, 4, gx, gy); addProp(PR_GRAVE, gx, gy, 2, 2, 10 + k, 1); }
    addSpot(S_GRAVES19, P(19, 0), P(19, 1), 6, "Look", "worn gravestones");
    for (int k = 0; k < 5; ++k) addFoe(P(19, 0) - 12 + k * 6, P(19, 1) + (k % 2 ? 9 : -9), 61, -1, 1, 1, FK_PLAIN, true);
    for (int k = 0; k < 3; ++k) addFoe(P(19, 0) - 8 + k * 8, P(19, 1) + 12, 62, -1, 1, 1, FK_PLAIN, true);
    addFoe(P(19, 0), P(19, 1) + 3, 62, 11, 4, 1.5f, FK_PALE);
    // 20 The bandit camp.
    gCampX = P(20, 0); gCampY = P(20, 1);
    near(PR_FIRE, gCampX, gCampY, 2, 2, 0, 1, x, y);
    { int tx, ty; near(PR_TENT, gCampX - 8, gCampY - 5, 4, 3, 0, 1, tx, ty); near(PR_TENT, gCampX + 8, gCampY - 6, 4, 3, 1, 1, tx, ty);
      near(PR_BARREL, gCampX - 6, gCampY + 5, 1, 1, 0, 1, tx, ty); near(PR_CRATE, gCampX + 7, gCampY + 4, 2, 2, 0, 1, tx, ty); }
    addFoe(gCampX - 4, gCampY + 3, 49, -1, 1, 1, FK_BANDIT); addFoe(gCampX + 4, gCampY + 3, 49, -1, 1, 1, FK_BANDIT);
    addFoe(gCampX - 3, gCampY - 4, 46, 12, 1, 1, FK_BANDIT); addFoe(gCampX + 4, gCampY - 3, 46, 6, 1, 1, FK_BANDIT);
    addFoe(gCampX, gCampY + 6, 49, 8, 1, 1, FK_BANDIT);
    addLoot(ARROWS, gCampX + 11, gCampY + 7);
    // 21 The river fisherman.
    nearNpc(4, 10, 2, P(21, 0), P(21, 1), nx, ny);
    addSpot(S_FISH21, nx, ny + 1, 3, "Talk", "a fisherman");
    addLoot(ARROWS, nx - 6, ny + 6);
    // 22 The smugglers' caves.
    if (findFace(P(22, 0), P(22, 1), 5, true, 14, x, y)) {
        addProp(PR_APRON, x, y - 3, 5, 3, 1, 0);
        addProp(PR_CAVE, x, y, 5, 2, 1, 0);
        gPoiDoors.push_back({x + 1, y + 1, "Smugglers"}); gPoiDoors.push_back({x + 3, y + 1, "Smugglers"});
        int bx, by; nearFree(x + 8, y - 3, 1, 1, 1, 6, bx, by); addProp(PR_BARREL, bx, by, 1, 1, 1, 1);
    }
    // 23 The market stalls.
    {
        static const int who[3][3] = {{5, 41, 2}, {6, 6, 13}, {7, 7, 3}};
        static const int spot[3] = {S_FLETCHER, S_TRINKET, S_MAPS};
        static const char* label[3] = {"the fletcher", "a trinket seller", "a map seller"};
        for (int k = 0; k < 3; ++k) {
            near(PR_STALL, P(23, 0) - 9 + k * 9, P(23, 1) - 2, 5, 3, k, 1, x, y);
            addNpc(who[k][0], who[k][1], who[k][2], x + 2, y);   // behind the counter
            addSpot(spot[k], x + 2, y + 3, 3, "Talk", label[k]);
        }
    }
    // 24 The north gate.
    for (int w : {8, 6})
        if (findFace(P(24, 0), P(24, 1), w, false, 16, x, y)) { addProp(PR_APRON, x, y + 1, w, 3, 2, 0); addProp(PR_DOORS, x, y - 3, w, 4, 1, 1); addSpot(S_NGATE, x + w / 2, y + 3, 3, "Look", "the north gate"); break; }
    // 25 The old trade road.
    near(PR_ROADSTONE, P(25, 0), P(25, 1), 1, 2, 0, 2, x, y);
    addSpot(S_ROADSTONE, x, y + 2, 3, "Read", "a road stone");
    { int bx, by; near(PR_CART, P(25, 0) + 6, P(25, 1) + 2, 5, 3, 1, 1, bx, by);
      for (int k = 0; k < 4; ++k) near(PR_BARREL, P(25, 0) - 6 + k * 3, P(25, 1) + 5 + (k % 2), 1, 1, 2 + (k & 1), 0, bx, by);
      near(PR_WHEEL, P(25, 0) - 4, P(25, 1) - 3, 2, 2, 0, 0, bx, by, -1);
      for (int k = 0; k < 3; ++k) near(PR_HELM, P(25, 0) + 2 + k * 3, P(25, 1) - 4, 1, 1, 9, 0, bx, by, -1); }
    addFoe(P(25, 0) - 10, P(25, 1) + 8, 61, -1, 1, 1, FK_PLAIN, true); addFoe(P(25, 0) + 10, P(25, 1) - 6, 61, -1, 1, 1, FK_PLAIN, true);
    addLoot(ARROWS, P(25, 0) - 3, P(25, 1) + 9);
    // 26 The overturned cart, and orcs lying in wait.
    near(PR_CART, P(26, 0), P(26, 1), 5, 3, 0, 1, x, y);
    addSpot(S_LETTER, x + 2, y + 3, 3, "Read the letter", "an overturned cart");
    addLoot(POUCH, x + 6, y + 2);
    { int bx, by; near(PR_BARREL, x - 3, y + 1, 1, 1, 2, 0, bx, by); }
    for (int k = 0; k < 4; ++k) addFoe(P(26, 0) - 9 + k * 6, P(26, 1) + (k % 2 ? 8 : -7), 50);
    // 27 The green dragon's tower.
    {   // a castle tower of the game's own, its door in the south face
        int ox, oy;
        if (!nearTower(P(27, 0), P(27, 1), 4, 30, ox, oy)) { ox = P(27, 0); oy = P(27, 1); }
        stampTower(ox, oy, 4);
        addProp(PR_TOWER, ox, oy, 1, 1, 0, -1);
        gPoiDoors.push_back({ox + 6, oy + 12, "GreenTower"});
        if (getenv("TOL_TOWERAT")) printf("green tower roof at %d,%d\n", ox, oy);
    }
    // 28 The witch's hut and her cauldron.
    near(PR_WITCHHUT, P(28, 0), P(28, 1), 5, 4, 0, 2, x, y);
    { int cx, cy; nearFree(x + 7, y + 4, 2, 2, 1, 6, cx, cy); addProp(PR_CAULDRON, cx, cy, 2, 2, 0, 1); }
    nearNpc(8, 55, 5, x + 3, y + 7, nx, ny);
    addSpot(S_WITCH, nx, ny + 1, 3, "Talk", "the witch");
    // 29 The little graveyard: six stones and one empty grave.
    for (int k = 0; k < 6; ++k) {
        int gx, gy;
        nearFree(P(29, 0) - 8 + (k % 3) * 8, P(29, 1) - 3 + (k / 3) * 8, 2, 2, 1, 5, gx, gy);
        addProp(PR_GRAVE, gx, gy, 2, 2, k, 1);
        addSpot(S_EPITAPH + k, gx + 1, gy + 2, 2, "Read", "a gravestone");
        if (k == 1) addProp(PR_PIT, gx, gy + 2, 2, 3, 0, 1);   // Mark's grave stands open
    }
    addLoot(ARROWS, P(29, 0) + 13, P(29, 1) + 2);
    // 30 The mad apprentice's tower.
    {   // stairs going down among ruins: broken lengths of the castle's own wall, the inn's stairwell
        int cx = P(30, 0), cy = P(30, 1);
        for (int r = 0; r <= 30; ++r) {
            bool found = false;
            for (int dy = -r; dy <= r && !found; ++dy)
                for (int dx = -r; dx <= r && !found; ++dx)
                    if (std::max(std::abs(dx), std::abs(dy)) == r && freeRect(P(30, 0) + dx - 7, P(30, 1) + dy - 10, 20, 17, 0)) { cx = P(30, 0) + dx; cy = P(30, 1) + dy; found = true; }
            if (found) break;
        }
        auto piece = [](int sx, int sy, int w, int h, int dx, int dy) {   // a length of wall: only its stones
            for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
                int c = mapCell(sx + i, sy + j);
                if (cellClass(c) != 0) ovCell(dx + i, dy + j, c);
            }
        };
        piece(558, 530, 9, 6, cx - 6, cy - 8);   // the north wall
        piece(548, 541, 4, 8, cx + 6, cy - 5);   // the east wall, half fallen
        stampStairs(false, cx, cy);
        gPoiDoors.push_back({cx, cy, "Apprentice"});
        // Where the walls broke off, their stones lie heaped (over the cut ends); more about the place.
        addProp(PR_RUIN, cx - 8, cy - 7, 4, 5, 0, -1);
        addProp(PR_RUIN, cx + 1, cy - 7, 4, 5, 1, -1);
        addProp(PR_RUIN, cx + 3, cy + 1, 5, 4, 2, -1);
        addProp(PR_RUIN, cx - 6, cy + 2, 3, 3, 3, -1);
        addProp(PR_RUIN, cx + 9, cy - 3, 2, 2, 4, -1);
        if (getenv("TOL_TOWERAT")) printf("apprentice stairs at %d,%d\n", cx, cy);
    }
    // 31 The lighthouse: on the shore nearest the pin, the keeper beside it.
    {
        int best = 1 << 30, wx = P(31, 0) - 30, wy = P(31, 1);
        for (int j = -40; j <= 40; ++j)
            for (int i = -50; i <= 10; ++i) {
                int tx = P(31, 0) + i, ty = P(31, 1) + j;
                if (!isWater(tx, ty) || baseCls(tx + 1, ty) != 0 || baseCls(tx + 4, ty) != 0) continue;
                if (i * i + j * j < best) { best = i * i + j * j; wx = tx; wy = ty; }
            }
        int ox, oy;   // a castle tower of the game's own, by the water, a lamp on its roof
        if (!nearTower(wx + 10, wy, 4, 30, ox, oy)) { ox = wx + 10; oy = wy; }
        stampTower(ox, oy, 4);
        addProp(PR_LIGHTHOUSE, ox, oy, 1, 1, 0, -1);
        x = ox + 4; y = oy + 9;   // (the door, below)
        addSpot(S_LIGHTDOOR, ox + 6, oy + 13, 2, "Try the door", "the lighthouse");
        if (getenv("TOL_TOWERAT")) printf("lighthouse roof at %d,%d\n", ox, oy);
        nearNpc(9, 7, 1, x + 7, y + 4, nx, ny);
        addSpot(S_KEEPER, nx, ny + 1, 3, "Talk", "the lighthouse keeper");
    }
    // 32 The ship at its wharf: planks out from the beach, the ship moored beside them.
    {
        int wx = P(32, 0), sy = P(32, 1);
        while (sy < P(32, 1) + 30 && isWater(wx, sy)) ++sy;   // the beach
        int top = sy - 11;
        addProp(PR_WHARF, wx - 1, top, 4, sy - top, 0, 0);
        addProp(PR_SHIP, wx + 3, top - 7, 7, 15, 0, 1);   // alongside it, her bow to the sea
        addSpot(S_SHIP, wx + 1, top + 2, 4, "Look", "a ship");
    }

    // ---- Inside: the dungeons (poimap.inc carves their rooms) ----
    auto room = [](int d, int r, int& x0, int& y0, int& x1, int& y1) {
        auto& f = dunDefs()[d].floors[r];
        x0 = f[0] * 4; y0 = f[1] * 4; x1 = f[2] * 4 + 3; y1 = f[3] * 4 + 3;
    };
    int x0, y0, x1, y1;
    auto exitDoor = [](int d) { const DunDef& dd = dunDefs()[d]; gPoiDoors.push_back({dd.exitBx * 4 + 1, dd.exitBy * 4 + 2, dd.name}); };
    // The orcs' warren: a lot of orcs, a big one, their hoard.
    exitDoor(0);
    room(0, 0, x0, y0, x1, y1); addFoe(x0 + 6, y0 + 4, 50); addFoe(x1 - 6, y0 + 4, 50);
    room(0, 2, x0, y0, x1, y1); for (int k = 0; k < 4; ++k) addFoe(x0 + 4 + k * 7, y0 + 3 + (k % 2) * 5, 50);
    room(0, 4, x0, y0, x1, y1); for (int k = 0; k < 3; ++k) addFoe(x0 + 4 + k * 4, y0 + 8 + k * 6, 50);
    addFoe(x0 + 8, y0 + 4, 65, 6, 1, 1.2f);
    addLoot(HOARD, x0 + 8, y1 - 3); addLoot(19, x0 + 4, y1 - 3); addLoot(19, x0 + 11, y1 - 4);
    // The green dragon's tower: five levels, each worse than the last.
    for (int lv = 0; lv < 5; ++lv) {
        int ux, uy, dx, dy;
        towerStairs(lv, ux, uy, dx, dy);
        stampStairs(true, ux, uy);
        gPoiDoors.push_back({ux, uy, lv == 0 ? "GreenTower" : "GreenTower" + std::to_string(lv + 1)});
        if (lv < 4) { stampStairs(false, dx, dy); gPoiDoors.push_back({dx, dy, "GreenTower" + std::to_string(lv + 2)}); }
        room(1 + lv, 0, x0, y0, x1, y1);
        int mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
        switch (lv) {
            case 0: for (int k = 0; k < 4; ++k) addFoe(x0 + 8 + k * 7, my + (k % 2 ? 6 : -4), 63); for (int k = 0; k < 3; ++k) addFoe(mx - 8 + k * 8, y1 - 5, 50); break;
            case 1: for (int k = 0; k < 3; ++k) addFoe(x0 + 10 + k * 8, my - 5, 49); for (int k = 0; k < 3; ++k) addFoe(x0 + 10 + k * 8, my + 6, 46, 12); break;
            case 2: for (int k = 0; k < 3; ++k) addFoe(x0 + 10 + k * 8, my - 6 + k * 3, 61); addFoe(mx - 6, y1 - 6, 62); addFoe(mx + 8, y0 + 6, 62); break;
            case 3: addFoe(x0 + 10, my - 6, 61); addFoe(x1 - 10, my - 6, 61); addFoe(mx - 6, my + 5, 65); addFoe(mx + 6, my + 5, 65); addFoe(mx, y1 - 6, 65, 6, 2, 1.3f, FK_CHIEF); break;
            case 4: {
                addFoe(mx, y0 + 3, 0x43, 2, 120.f / 192.f, 1, FK_DRAGON);
                gPadX = mx; gPadY = y1 - 4; gPrincessX = mx - 6; gPrincessY = y1 - 7;
                addProp(PR_PAD, gPadX - 1, gPadY - 1, 3, 3, 0, -1);
                addSpot(S_PAD, gPadX, gPadY, 2, "Step on the pad", "a glowing pad");
                addSpot(S_PRINCESS, gPrincessX, gPrincessY + 1, 3, "Talk", "the princess");
                addLoot(HOARD, x1 - 6, y1 - 4);
                break;
            }
        }
    }
    // The mad apprentice: his slimes, what he called up, his books - and himself.
    {
        room(6, 0, x0, y0, x1, y1);
        stampStairs(true, x0 + 6, y0 + 1);   // (against the room's north wall, as the inn's are)
        gPoiDoors.push_back({x0 + 6, y0 + 1, "Apprentice"});
        addFoe(x1 - 6, y0 + 4, 63); addFoe(x1 - 4, y1 - 4, 63);
        room(6, 2, x0, y0, x1, y1);
        addProp(PR_BOOKS, x0 + 3, y0, 4, 2, 0, 1); addSpot(S_BOOK1, x0 + 5, y0 + 3, 3, "Read", "a journal");
        addProp(PR_BOOKS, x0 + 22, y0, 4, 2, 1, 1); addSpot(S_BOOK2, x0 + 24, y0 + 3, 3, "Read", "a last page");
        addFoe(x0 + 12, y0 + 8, 62); addFoe(x0 + 28, y0 + 9, 62); addFoe(x0 + 18, y1 - 3, 63);
        room(6, 4, x0, y0, x1, y1);
        addProp(PR_CAULDRON, x0 + 6, y0 + 6, 2, 2, 1, 1);
        addFoe(x0 + 4, y0 + 12, 63); addFoe(x1 - 3, y0 + 16, 63);
        addFoe(x0 + 8, y1 - 5, 55, 13, 3, 1.5f, FK_APPRENTICE);
    }
    // The sunken mine.
    {
        exitDoor(7);
        room(7, 0, x0, y0, x1, y1); addFoe(x0 + 10, y0 + 5, 63);
        addProp(PR_SHAFTS, x0 + 2, y0 + 1, 6, 1, 1, -1);
        room(7, 2, x0, y0, x1, y1);
        for (int k = 0; k < 3; ++k) addFoe(x0 + 4 + k * 6, y0 + 6 + k * 6, 63);
        addFoe(x0 + 6, y1 - 6, 61); addFoe(x1 - 4, y0 + 4, 61);
        for (int k = 0; k < 4; ++k) addProp(PR_PUDDLE, x0 + 2 + k * 4, y0 + 10 + (k % 2) * 6, 3, 2, k, -1);
        room(7, 4, x0, y0, x1, y1);
        addFoe(x0 + 6, y0 + 8, 61); addFoe(x1 - 6, y0 + 14, 61); addFoe(x0 + 10, y1 - 6, 63); addFoe(x1 - 4, y1 - 4, 63);
        addProp(PR_VEIN, x0 + 8, y0, 6, 2, 0, 1);
        addSpot(S_DIARY, x0 + 4, y0 + 5, 3, "Read", "a diary");
        addProp(PR_BODY, x0 + 2, y0 + 3, 3, 2, 5, -1);
        addLoot(HOARD, x1 - 5, y0 + 4); addLoot(14, x1 - 8, y0 + 4);
    }
    // The smugglers' caves.
    {
        exitDoor(8);
        room(8, 0, x0, y0, x1, y1); addFoe(x0 + 6, y0 + 4, 49); addFoe(x1 - 5, y0 + 6, 49);
        room(8, 1, x0, y0, x1, y1);
        for (int k = 0; k < 4; ++k) addProp(k % 2 ? PR_CRATE : PR_BARREL, x0 + 2 + k * 4, y0 + 1, k % 2 ? 2 : 1, k % 2 ? 2 : 1, k, 1);
        for (int k = 0; k < 3; ++k) addProp(PR_CRATE, x0 + 2 + k * 3, y1 - 3, 2, 2, k, 1);
        addFoe(x0 + 8, y0 + 10, 46, 6); addFoe(x0 + 14, y0 + 16, 46, 2); addFoe(x0 + 6, y0 + 18, 49);
        room(8, 4, x0, y0, x1, y1);
        addFoe(x0 + 6, y0 + 8, 49); addFoe(x1 - 6, y0 + 8, 49);
        addFoe(x0 + 14, y0 + 6, 49, 12, 4, 2, FK_CAPTAIN);
        addProp(PR_CRATE, x1 - 4, y0 + 1, 2, 2, 5, 1);
        addSpot(S_LEDGER, x1 - 3, y0 + 4, 3, "Read", "a ledger");
        addLoot(HOARD, x0 + 3, y0 + 3);
    }
    // Arrows lying about, here and there.
    addLoot(ARROWS, PIN[16][0] - 8, PIN[16][1] + 6);
    addLoot(ARROWS, PIN[14][0] - 6, PIN[14][1] - 8);
    // Each spot where you can stand: the nearest place a hero fits.
    for (auto& sp : gSpots) {
        if (heroFits(sp.cx, sp.cy)) continue;
        int best = 1 << 30, bx = sp.cx, by = sp.cy;
        for (int j = -8; j <= 8; ++j) for (int i = -8; i <= 8; ++i) if (i * i + j * j < best && heroFits(sp.cx + i, sp.cy + j)) { best = i * i + j * j; bx = sp.cx + i; by = sp.cy + j; }
        sp.cx = bx; sp.cy = by;
    }
    // (Loot on solid ground only: nudge anything that landed in a wall.)
    for (auto& l : gLoot) if (classAt(l.cx, l.cy) != 0) { int ox, oy; if (nearFree(l.cx, l.cy, 1, 1, 0, 8, ox, oy)) { l.cx = ox; l.cy = oy; } }
    gFoeSlain.resize(gFoes.size(), 0);
    gLootTaken.resize(gLoot.size(), 0);
    gPoiReady = true;
}

// ---- Treasure: on the ground until taken ----
static void poiPlaceLoot() {
    if (!poiOn()) return;
    for (size_t i = 0; i < gLoot.size(); ++i) {
        if (i < gLootTaken.size() && gLootTaken[i]) continue;
        bool there = false;
        for (auto& g : gGround) if (g.id == gLoot[i].id && g.x == gLoot[i].cx && g.y == gLoot[i].cy && g.building == -1) there = true;
        if (!there) gGround.push_back({gLoot[i].id, gLoot[i].cx, gLoot[i].cy, -1, 0});
    }
}
static void poiTaken(const GroundObject& o) {
    for (size_t i = 0; i < gLoot.size(); ++i)
        if (gLoot[i].id == o.id && gLoot[i].cx == o.x && gLoot[i].cy == o.y && o.building == -1 && i < gLootTaken.size()) gLootTaken[i] = 1;
}
// Picking up: arrows go to your quiver; the bow brings ten with it. True when done here.
static bool poiPickUp(size_t i) {
    GroundObject o = gGround[i];
    poiTaken(o);
    if (o.id == ARROWS) {
        if (gArrows >= 99) { say("Your quiver is full - 99 arrows."); return true; }
        int before = gArrows;
        gArrows = std::min(99, gArrows + 5);
        gGround.erase(gGround.begin() + i);
        Music::sfx(12);
        say("You gather up a bundle of arrows. Arrows " + std::to_string(before) + " -> " + std::to_string(gArrows) + ".");
        return true;
    }
    if (o.id == BOW && !heldObject(BOW)) {
        if ((int)gPlayer.objects.size() >= BAG_MAX) return false;
        gPlayer.objects.push_back(BOW);
        gGround.erase(gGround.begin() + i);
        gArrows = std::min(99, gArrows + 10);
        Music::sfx(25);
        say("You take the bow, and the quiver of ten arrows beside it. With nothing in reach of your sword, Fight looses an arrow (the axe flies first, if you have it).");
        return true;
    }
    return false;
}

// ---- Choices ----
static void ask(const std::string& q, std::vector<std::pair<std::string, int>> opts) {
    gPoiAsk = q;
    say(q);
    gChoices = std::move(opts);
    gChoiceSel = 0; gChoiceFor = -6;
}
static const char* ALIGN[9] = {"Lawful Good", "Neutral Good", "Chaotic Good", "Lawful Neutral", "True Neutral", "Chaotic Neutral",
                               "Lawful Evil", "Neutral Evil", "Chaotic Evil"};
static std::string alignName() { return gPV[V_ALIGN] > 0 ? ALIGN[gPV[V_ALIGN] - 1] : ""; }
static void gypsyQuestion(int q) {
    if (q == 0) ask("She turns the first card: The Crown. \"The king's law forbids what your heart says is right. What do you do?\"",
                    {{"Obey the law", 100}, {"Weigh each case as it comes", 101}, {"Follow my own heart", 102}});
    if (q == 1) ask("The second card: The Wolf. \"A starving wolf lies caught in a hunter's trap. What do you do?\"",
                    {{"Free it", 110}, {"Leave it be", 111}, {"Take its pelt", 112}});
    if (q == 2) ask("The third card: The Mirror. \"A stranger drops a purse of gold in the road. What do you do?\"",
                    {{"Call after him and give it back", 120}, {"Leave it where it fell", 121}, {"Keep it", 122}});
}
static std::string fortune(int a) {
    static const char* F[9] = {
        "\"A shining road, and a hard one. You keep faith when others break it. Songs will be sung - though perhaps not until after.\"",
        "\"Kindness before rules, and rules when they are kind. Many will owe you, and few will know it.\"",
        "\"A free heart and a good one. You will break a few laws, and a few chains with them.\"",
        "\"Order above all. You keep your word, whoever it is given to. Be careful whom you give it to.\"",
        "\"The balance. Neither saint nor sinner - the scales sit level in you. That is rarer than either.\"",
        "\"The wind. You go where you please and answer to no one. Even I could not say where you will blow next.\"",
        "\"The iron hand. You will rule, or serve one who does, and you will call it justice.\"",
        "\"The self. What serves you is good, and what does not is nothing. The cards grow cold under my hand.\"",
        "\"Fire. Wild and cruel. The cards... I think I will put them away now.\""};
    return F[a];
}
static void poiChoose(int what) {
    gChoices.clear();
    gPoiAsk.clear();
    std::string calling = gPlayer.klass;
    if (what >= 100 && what < 130) {   // the Gypsy's cards
        int q = (what - 100) / 10, a = what % 10;
        if (q == 0) { gGypL = 0; gGypG = 0; }
        static const int L[3][3] = {{1, 0, -1}, {0, 0, 0}, {1, 0, -1}}, G[3][3] = {{0, 0, 0}, {1, 0, -1}, {1, 0, -1}};
        gGypL += L[q][a]; gGypG += G[q][a];
        if (q < 2) { gypsyQuestion(q + 1); return; }
        int l = gGypL > 0 ? 0 : gGypL < 0 ? 2 : 1, g = gGypG > 0 ? 0 : gGypG < 0 ? 2 : 1;
        gPV[V_ALIGN] = 1 + g * 3 + l;
        Music::sfx(26);
        say("She gathers the cards and looks at you a long while. \"" + std::string(ALIGN[gPV[V_ALIGN] - 1]) + ".\" " + fortune(gPV[V_ALIGN] - 1));
        return;
    }
    switch (what) {
        case 200: {   // the witch's frog
            gFrog = 20; gPV[V_WITCHWAIT] = 16;
            Music::sfx(26);
            say("She cackles and flicks a drop from her cauldron at you. The world grows very large, very quickly. Ribbit.");
            break;
        }
        case 201: say("\"Suit yourself, dearie. Everyone should be a frog once.\""); break;
        case 300: {   // ten arrows
            if (gPlayer.gold < 10) { say("\"Ten gold for ten. You haven't got ten, have you? No.\""); break; }
            if (gArrows >= 99) { say("\"Your quiver's full to bursting already, friend.\""); break; }
            int g = gPlayer.gold, before = gArrows;
            gPlayer.gold -= 10; noteMoney(g, gPlayer.food);
            gArrows = std::min(99, gArrows + 10);
            Music::sfx(14);
            say("\"Straight and true, every one.\" Arrows " + std::to_string(before) + " -> " + std::to_string(gArrows) + ".");
            break;
        }
        case 301: say("\"Suit yourself.\""); break;
        case 400: {   // the well
            if (gPlayer.gold < 1) break;
            int g = gPlayer.gold; gPlayer.gold -= 1; noteMoney(g, gPlayer.food);
            Music::sfx(26);
            int r = rand() % 10;
            static const char* W[6] = {"...not yet...", "...cold... so cold down here...", "...we see you...", "...the Abbot listens...", "...throw another...", "...who is it? who is it?..."};
            std::string t = "The coin drops into the dark. No splash - only a whisper, coming back up: \"" + std::string(W[rand() % 6]) + "\"";
            if (r < 2) { int before = gPlayer.hp; gPlayer.hp = std::min(192, gPlayer.hp + 10); noteHp(before); gHealGlow = 24; say(t + " A breath of warm air rises after it." + hpChange(before)); }
            else if (r < 4) {
                say(t + " Something scrabbles up the inside of the well!");
                int s = freeSlot();
                if (s >= 0) { Actor a; a.used = a.random = true; a.type = 50; const CType& ct = gTypes[50]; a.colour = ct.colour; a.anim = ct.anim; a.hp = gStatHp[ct.stat]; a.mode = 1;
                    a.x = gPlayer.x - 12 + 24; a.y = gPlayer.y - 12; a.ax = a.x; a.ay = a.y; a.savedAnim = a.anim; a.savedMode = 6; gAct[s] = a; }
            } else say(t);
            break;
        }
        case 500: {   // the shrine's offerings
            gPV[V_SHRINE] = 1;
            int g = gPlayer.gold; gPlayer.gold += 12; noteMoney(g, gPlayer.food);
            Music::sfx(17);
            say("You scoop up the coins. The candles gutter out together - and grey shapes come through the trees.");
            for (int k = 0; k < 2; ++k) {
                int s = freeSlot();
                if (s < 0) break;
                int t = k ? 62 : 55;
                Actor a; a.used = a.random = true; a.type = t; const CType& ct = gTypes[t]; a.colour = k ? ct.colour : 8; a.anim = ct.anim; a.hp = gStatHp[ct.stat]; a.mode = 1;
                a.x = gPlayer.x - 12 + (k ? -40 : 40); a.y = gPlayer.y - 12 - 24; a.ax = a.x; a.ay = a.y; a.savedAnim = a.anim; a.savedMode = 6;
                gAct[s] = a;
            }
            break;
        }
        case 501: say("You leave the offerings be."); break;
    }
}

// ---- Talking, reading, looking ----
static int gPrincessGo = 0;          // 1: she walks to the pad; 2: gone
static float gPrincessT = 0;
static bool princessHere() { return gPV[V_PRINCESS] == 1; }
static void poiSpot(int id) {
    std::string calling = gPlayer.klass;
    auto lower = [](std::string s) { if (!s.empty()) s[0] = (char)tolower(s[0]); return s; };
    if (id >= S_EPITAPH) {
        static const char* E[6] = {
            "Here lies PacBilly.",
            "Here lies Mark. Husband, father, builder. (The grave before the stone lies open - and empty.)",
            "Lady Wren. She finally found kindness from a stranger.",
            "Here lies a goat. He was a good goat.",
            "Wilf the innkeeper. His stew was the death of him. And of several guests.",
            "Here lies Karl. Even his best friend didn't come to the funeral."};
        say(std::string("The stone reads: \"") + E[std::min(5, id - S_EPITAPH)] + "\"");
        return;
    }
    switch (id) {
        case S_SCOUT: say("A scout in the Regent's colours, an arrow in his back. In his hand, a note: \"To the captain at Eralan. Orcs in the forest, more than I can count. They gather at a hole in the ground to the west of here, and more come up out of it every night. I'm hurt. If this reaches you, send men. - Tam, the Regent's watch.\""); break;
        case S_TRAVELLER: say("A traveller, slumped against the tree as if asleep. His diary's last page: \"Third day. I followed the lights into the trees - such lovely pale lights, always just ahead. I can't find the road. The lights have gone out. Something is moving in the dark...\""); break;
        case S_WELL:
            if (gPlayer.gold < 1) { say("An old well, black and silent. You haven't a coin to drop in it."); break; }
            ask("An old well, black and silent. Drop a coin in?", {{"Drop in a gold coin", 400}, {"Leave it", 401}});
            break;
        case S_TREE: {
            static const char* L[5] = {
                "\"Hmmm. Little one. I was old when the tall ships came out of the mist, and the Elden waded ashore. Even then, these woods were dark.\"",
                "\"A man in black came this way, years ago, with a babe in his arms. He left it at the woodsman's door and wept, I think. Men are strange.\"",
                "\"The steward's coin bought a death. I heard it whispered under my branches, by the one they call the Asp. His hut is ash now, to the north.\"",
                "\"Beware the pale lights, little one. They lead the lost deeper, and the deep does not give them back.\"",
                "\"The iron-biters come and go from their hole in the ground, west of here. They cut my children for their fires. Cut them back, if you would.\""};
            Music::sfx(26);
            say(L[gPV[V_TREE] % 5]);
            gPV[V_TREE]++;
            break;
        }
        case S_RUIN:
            if (!gPV[V_ASP]) {
                gPV[V_ASP] = 1;
                int g = gPlayer.gold; gPlayer.gold += 15; noteMoney(g, gPlayer.food);
                Music::sfx(14);
                say("Charred timbers and ash. Something glints in it: half of a wax seal, pressed with the steward's own arms. Under a loose hearthstone, a few coins - 15 gold. Whoever lived here was paid well, once.");
            } else say("Charred timbers and ash, and a broken seal with the steward's arms. Nothing more.");
            break;
        case S_SHRINE:
            if (gPV[V_SHRINE]) { say("A defaced shrine. The grey candles are cold, the offering bowl empty."); break; }
            ask("A roadside shrine, its carvings chiselled away. Grey candles, grey ribbons - and a little heap of coins, left as offerings. Take them?",
                {{"Take the coins", 500}, {"Leave them be", 501}});
            break;
        case S_STONES: say("Eight grey stones in a ring, older than any song, carved with marks you cannot read. Close by, the air hums - you feel it in your teeth more than hear it."); break;
        case S_POACHER: {
            static const char* L[3] = {
                "\"Mind where you put your feet, stranger. This is my trapping ground, and I don't share it.\"",
                "\"Lost a toe to my own trap last winter. Don't laugh. It's not funny. It was a good toe.\"",
                "\"Orcs don't come this way. They step in my traps, see. Ha!\""};
            say(L[rand() % 3]);
            break;
        }
        case S_WAYSTONE:
            if (gPV[V_WAYWAIT] > 0) { say("An ancient stone, carved with a ship beneath a single star - the Elden's mark from the first landing. It is cool under your hand."); break; }
            {
                gPV[V_WAYWAIT] = 16;
                int before = gPlayer.hp; gPlayer.hp = std::min(192, gPlayer.hp + 10); noteHp(before);
                Music::sfx(100); gHealGlow = 24;
                say("An ancient stone, carved with a ship beneath a single star - the Elden's mark from the first landing. Your hand rests on it, and you feel a little stronger." + (gPlayer.hp != before ? hpChange(before) : std::string()));
            }
            break;
        case S_ORDER: say("A captain of Rhyder, long dead, his orders still folded in his glove: \"Hold the line at the stones. They come down from the mountains by night. If the line breaks, fall back to Rhyder and warn the town. Do not let them reach the bridge.\""); break;
        case S_CAIRN: say("A cairn of grey stones, and words cut in the topmost: \"Raised by the men of Rhyder for those who held the north road against the orcs. They held.\""); break;
        case S_FISH14:
            if (!gPV[V_SEAON]) {
                gPV[V_SEAON] = 1;
                say("\"Wouldn't fish these waters if I were you, friend. Old Jory went out past the point last spring - came back without his boat, and without his left hand. Sea monsters, he said. They come creeping up the shallows when you're in the wrong place. Keep away from the water's edge - or keep your blade handy.\"");
            } else say("\"Still here? Mind the water. They come up when you least expect it.\"");
            break;
        case S_GYPSY:
            if (gPV[V_ALIGN] > 0) { say("\"The cards have spoken, " + lower(calling) + ". " + alignName() + ". They do not speak twice.\""); break; }
            say("\"Cross my palm with silver? No, no - for you, the cards are free. Once. Sit, and let us see what you are made of.\"");
            gypsyQuestion(0);
            break;
        case S_ARCHERY: say("An archery stall: \"ONE GOLD A SHOT\", says the sign. The straw targets are riddled with holes, and the keeper is long gone."); break;
        case S_SDOORS: say("Massive double doors, set deep in the mountainside - much like the ones that swung open when your tale began. They don't look too heavy to open... yet a chain as thick as your arm runs through their rings, fast in a great padlock. Push as you might, they will not budge."); break;
        case S_GRAVES19: say("The stones are worn smooth by wind and rain. Not a name can be read on any of them."); break;
        case S_FISH21:
            if (gPV[V_FISH21] == 0) {
                gPV[V_FISH21] = 1; gPV[V_FISHWAIT] = 16;
                say("\"Hardly a bite all week. Something's spooked the fish... or someone. There's rough folk camped to the south of here - I see their smoke at dusk. I'd keep clear of them. Come back tomorrow, maybe my luck will have turned.\"");
            } else if (gPV[V_FISH21] == 1 && gPV[V_FISHWAIT] > 0) say("\"Nothing yet. Come back tomorrow.\"");
            else if (gPV[V_FISH21] == 1) {
                gPV[V_FISH21] = 2;
                if ((int)gPlayer.objects.size() >= BAG_MAX) { dropObject(FISH, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor); say("\"There you are! Caught a beauty this morning - here, take it.\" Your bag is full, so he lays it at your feet."); }
                else { gPlayer.objects.push_back(FISH); say("\"There you are! Caught a beauty this morning - here, take it. Fills an empty belly.\" He gives you a fish."); }
                Music::sfx(25);
            } else say("\"Fish are biting again. Funny how that goes.\"");
            break;
        case S_FLETCHER:
            if (!heldObject(BOW)) { say("\"Arrows! Straight as a sunbeam, ten for ten gold. ...But you've no bow to shoot them with, have you? Come back when you do.\""); break; }
            ask("\"Arrows! Straight as a sunbeam, ten for ten gold.\" (You have " + std::to_string(gArrows) + ".)", {{"Buy 10 arrows for 10 gold", 300}, {"No, thank you", 301}});
            break;
        case S_TRINKET: say("\"A real dragon's tooth! Only three hundred gold! ...Too dear? A lucky rabbit's foot, then. Slightly used.\" You're not interested."); break;
        case S_MAPS: say("\"A map to the northern kingdoms, friend! Every road, every pass - well, most of them. Five hundred gold.\" You're not interested."); break;
        case S_NGATE: say("Great doors of iron-bound oak, set in the living rock and taller than three men. Above them is carved a crown over mountains. Beyond lie the northern kingdoms, say the old songs - but a chain and a padlock the size of a shield hold them shut."); break;
        case S_ROADSTONE: say("A road stone, worn smooth by a thousand passing wagons: \"NORTH\". The old coast road. No wagons pass now."); break;
        case S_LETTER: say("Tucked under the cart, a letter, torn and rain-blotted: \"...from the northern holds... the pass at... the snows came early and the orcs with them... food for six days... in the name of the King, send help before the snows close the...\" The rest is gone."); break;
        case S_WITCH:
            if (gFrog > 0) { say("\"Ribbit yourself, dearie.\""); break; }
            say("\"Ah, a visitor. Sit, sit... mind the toads. I knew him, you know - the one they call the Lyche. A handsome young thing he was, and clever. Too clever. He wanted to live forever, and look at him now: all bones and bitterness out in the desert.\"");
            if (gPV[V_WITCHWAIT] > 0) { say("\"Come back tomorrow, dearie. The cauldron needs to cool.\""); break; }
            ask("\"Now. Would you like to see the world from a little lower down?\" She stirs the cauldron, grinning.",
                {{"Yes - show me", 200}, {"No, thank you", 201}});
            break;
        case S_KEEPER:
            say(gPV[V_KEEPER]++ % 2 == 0
                ? "\"Can't let you in, friend - the stair's rotten through, and the lamp's been dark for years. Still, somebody has to watch.\""
                : "\"Ships used to round the point every week, laden down from the homelands. Haven't seen a sail since the old king went over the sea. Still... one day.\"");
            break;
        case S_LIGHTDOOR: say("The lighthouse door is locked and barred."); break;
        case S_SHIP: say("A two-masted ship, her sails furled and grey with salt, tied up at the wharf. There is no crew aboard. She hasn't sailed in years."); break;
        case S_PRINCESS:
            if (!princessHere() || gPrincessGo) break;
            Music::sfx(25);
            say("\"You came! Oh, thank you - thank you very much, " + lower(calling) + ". The dragon has kept me here so long I had forgotten the sun. My father's people will be waiting.\" She gathers her skirts, steps lightly onto the glowing pad - and is gone in a flash of green light.");
            gPrincessGo = 1; gPrincessT = 0;
            break;
        case S_PAD: say("The pad's glow fades under your feet, then brightens again as you step off. Whatever magic it holds, it isn't for you."); break;
        case S_BOOK1: say("A journal in a cramped, eager hand: \"Master Irial climbs his stair and walks among the stars. Why not I? The stair is only stone; the stars are only stars. Tonight I try again.\""); break;
        case S_BOOK2: say("The journal's last page, the writing wild: \"The stair would not take me. The things I called up instead will not go away. They will not go away.\""); break;
        case S_DIARY: say("The foreman's diary: \"Silver, deep and sweet - then the water came in, and the dark came with it. The men won't go below any more. I'll go down myself, and show them there's nothing there.\" It ends there."); break;
        case S_LEDGER: say("A smugglers' ledger. \"Treela silver - next moon. Orc-skins, twelve bales. The north road: cut it at the old crossing, and they'll pay what we ask.\""); break;
        default: break;
    }
}

// The spot within reach (an NPC's, a stone's...), or -1; the nearest.
static int poiSpotHere() {
    if (!gPoiReady || !poiOn() || gInside >= 0 || gDungeon || gOtherDim) return -1;
    int px = gPlayer.x >> 3, py = gPlayer.y >> 3, best = 99, k = -1;
    for (int i = 0; i < (int)gSpots.size(); ++i) {
        const Spot& s = gSpots[i];
        if (s.id == S_PRINCESS && (!princessHere() || gPrincessGo)) continue;
        int d = std::max(std::abs(s.cx - px), std::abs(s.cy - py));
        if (d <= s.r && d < best) { best = d; k = i; }
    }
    return k;
}
static bool poiAct() {   // the action (or Talk, Examine) near a spot: true if something happened
    int k = poiSpotHere();
    if (k < 0) return false;
    if (gFrog > 0 && gSpots[k].verb == "Talk") { say("Ribbit."); return true; }
    poiSpot(gSpots[k].id);
    return true;
}

// ---- Foes: each appears when its place comes into sight ----
static std::string actorTitle(const Actor& a) {
    if (a.kind == 1) return "sea monster";
    if (a.poi > 0 && a.poi <= (int)gFoes.size())
        switch (gFoes[a.poi - 1].kind) {
            case FK_BANDIT: return "bandit";
            case FK_PALE: return "the Pale Knight";
            case FK_DRAGON: return "green dragon";
            case FK_CAPTAIN: return "smuggler captain";
            case FK_APPRENTICE: return "mad apprentice";
            case FK_CHIEF: return "orc chief";
        }
    return a.giant ? std::string("giant") : nameOf(a.type);
}
static void foesTick() {
    // Those slain.
    for (auto& a : gAct) {
        if (!a.used || a.poi <= 0 || a.anim < 21) continue;
        int i = a.poi - 1;
        a.poi = 0;
        if (i >= (int)gFoes.size()) continue;
        gFoeSlain[i] = 1;
        int cx = (a.x + 12) >> 3, cy = (a.y + 16) >> 3;
        switch (gFoes[i].kind) {
            case FK_PALE:
                dropObject(WARP_SCROLL, cx, cy, -1, 0);
                Music::sfx(25);
                say("The Pale Knight's armour falls empty, and the cold goes out of the air. Among the bones lies a scroll.");
                break;
            case FK_DRAGON:
                gPV[V_PRINCESS] = 1;
                Music::sfx(25);
                say("The green dragon crashes down, and is still. From behind a pillar, a voice: \"Is it... is it dead?\"");
                break;
            case FK_APPRENTICE: {
                int id = -1;
                for (int s : {16, 15, 22}) if (holderOf(s) == HOLDER_NOWHERE) { id = s; break; }
                if (id < 0) id = heldObject(WARP_SCROLL) ? POUCH : WARP_SCROLL;
                if (id < 24) setHolder(id, 0xFF);
                dropObject(id, cx, cy, -1, 0);
                say("\"Not... the stars...\" The apprentice crumples. Something falls from his sleeve.");
                break;
            }
            case FK_CAPTAIN: say("The smuggler captain falls. \"Should've... stayed a sailor...\""); break;
            case FK_CHIEF: say("The orc chief falls with a roar that shakes dust from the ceiling."); break;
            default: break;
        }
    }
    if (gInside >= 0 || gDungeon || gOtherDim) return;
    int myLabel = poiLabelId(gPlayer.x >> 3, gPlayer.y >> 3);
    for (int i = 0; i < (int)gFoes.size(); ++i) {
        if (gFoeSlain[i]) continue;
        const Foe& f = gFoes[i];
        if (f.nightOnly && !night()) continue;
        if (f.kind == FK_DRAGON && gPV[V_PRINCESS]) continue;
        int x = f.cx * 8, y = f.cy * 8;
        if (!inView(x - 12, y - 12, 32)) continue;
        if (poiLabelId(f.cx, f.cy) != myLabel) continue;
        bool there = false;
        for (auto& a : gAct) if (a.used && a.poi == i + 1) there = true;
        if (there) continue;
        int s = freeSlot();
        if (s < 0) return;
        Actor a;
        a.used = true; a.random = true; a.poi = i + 1; a.type = f.type;
        const CType& ct = gTypes[std::min(f.type, 70)];
        a.colour = f.colour >= 0 ? f.colour : ct.colour; a.anim = ct.anim; a.dir = 2;
        a.hp = std::max(1, int(gStatHp[ct.stat] * f.hp));
        a.power = f.power;
        a.mode = f.kind == FK_BANDIT ? 2 : f.type == 0x43 ? 2 : 6;
        a.x = a.ax = x - 12; a.y = a.ay = y - 12;
        a.savedAnim = a.anim; a.savedMode = a.mode;
        gAct[s] = a;
    }
    // Bosses and the dungeons' creatures come for you when you are near.
    for (auto& a : gAct)
        if (a.used && a.poi > 0 && a.anim < 21 && a.type != 0x43 && a.mode != 1) {
            int d = std::abs(gPlayer.x - (a.x + 12)) + std::abs(gPlayer.y - (a.y + 12));
            if (d < (gFoes[a.poi - 1].kind == FK_BANDIT ? 80 : 110) && (gInvisibleTicks() <= 0 || seesUnseen(a))) {
                a.savedAnim = a.anim; a.savedMode = 6;
                int pv = tab("provoke", a.anim, 255);
                if (pv < 128) a.anim = pv;
                a.mode = 1;
            }
        }
}

// ---- The sea monsters (after the fisherman's warning) ----
static int waterAround(int cx, int cy, int r) {
    int n = 0;
    for (int j = -r; j <= r; ++j) for (int i = -r; i <= r; ++i) n += isWater(cx + i, cy + j);
    return n;
}
static bool poiSeaSpawn() {
    if (!gPV[V_SEAON] || !outdoors() || rand() % 100 != 0) return false;
    for (auto& a : gAct) if (a.used && a.kind == 1) return false;
    int px = gPlayer.x >> 3, py = gPlayer.y >> 3;
    if (waterAround(px, py, 8) < 20) return false;
    for (int tries = 0; tries < 60; ++tries) {
        int cx = px + rand() % 19 - 9, cy = py + rand() % 19 - 9;
        if (std::max(std::abs(cx - px), std::abs(cy - py)) < 4 || waterAround(cx, cy, 2) < 25 || waterAround(cx, cy, 7) < 80) continue;
        int s = freeSlot();
        if (s < 0) return false;
        Actor a;
        a.used = true; a.random = true; a.kind = 1; a.type = 50; a.anim = 7; a.colour = 3;
        a.hp = 2 * gStatHp[gTypes[50].stat];
        a.mode = 1;
        a.x = a.ax = cx * 8 - 12; a.y = a.ay = cy * 8 - 12;
        a.seq = 97;
        gAct[s] = a;
        Music::sfx(27);
        say("The water churns - and a long neck rises out of it, crowned with a dragon's head!");
        return true;
    }
    return false;
}
static void seaUpdate(Actor& a) {
    if (a.hit > 0) a.hit--;
    if (a.cool > 0) a.cool--;
    int ax = a.ax + 12, ay = a.ay + 12, px = gPlayer.x, py = gPlayer.y;
    if (std::abs(px - ax) + std::abs(py - ay) > 420) { a.used = false; return; }   // gone back under
    if (gTicks % 5 == 0) {   // it swims along the shallows after you
        int d = towards(px - ax, py - ay);
        int nx = ax + DX[d] * 8, ny = ay + DY[d] * 8;
        if (waterAround(nx >> 3, ny >> 3, 1) == 9 && std::abs(px - nx) + std::abs(py - ny) > 40) { a.ax += DX[d] * 8; a.ay += DY[d] * 8; ax += DX[d] * 8; ay += DY[d] * 8; }
    }
    int tx = ax, ty = ay;
    float dx = float(px - ax), dy = float(py - ay), dist = std::max(1.f, std::sqrt(dx * dx + dy * dy));
    if (dist < 150 && a.retreat <= 0) { float reach = std::min(dist, 30.f); tx = ax + int(dx / dist * reach); ty = ay + int(dy / dist * reach); }
    if (a.retreat > 0) a.retreat--;
    int hx = a.x + 12, hy = a.y + 12;
    hx += std::max(-3, std::min(3, tx - hx)); hy += std::max(-3, std::min(3, ty - hy));
    a.x = hx - 12; a.y = hy - 12;
    int ddx = px - hx, ddy = py - hy;
    if (std::abs(ddx) < 18 && std::abs(ddy) < 16 && a.cool == 0) {   // the bite
        hurtPlayer(5 + rand() % 6);
        Music::sfx(27);
        a.cool = 14; a.retreat = 10; a.leg = 6;
    } else if (a.cool == 0 && std::abs(ddx) + std::abs(ddy) < 100 && (std::abs(ddx) < 14 || std::abs(ddy) < 14) && rand() % 256 < 40) {
        // A bolt of sea water - as far as an axe flies; a point harder than a skeleton's arrow.
        int dir = towards(ddx, ddy);
        gMissiles.push_back({hx, hy, dir, 11, 5 + rand() % 8, 1});
        Music::sfx(17);
        a.cool = 22; a.leg = 6;
    }
    if (a.leg > 0) { a.leg--; a.seq = 102 + (a.leg & 1); }
    else a.seq = 97 + int((gTicks / 5) % 5);
}
static void drawSeaMonster(const Actor& a) {
    float bx = a.ax + 12, by = a.ay + 16, hx = a.x + 12, hy = a.y + 14;
    float len = std::sqrt((hx - bx) * (hx - bx) + (hy - by) * (hy - by));
    float t = gWorldAnim / 18.f;
    for (int k = 0; k < 10; ++k) {   // the swirl of water where it rises
        float an = k * 0.628f + t * 2;
        put(int(bx + std::cos(an) * 11) - int(gCamX), int(by + std::sin(an) * 5) - int(gCamY), k % 2 ? EGA16[15] : EGA16[11]);
    }
    for (float s = 0; s < len; s += 4) {
        int cx = int(bx + (hx - bx) * s / std::max(1.f, len)) - int(gCamX), cy = int(by + (hy - by) * s / std::max(1.f, len)) - int(gCamY);
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                int d2 = dx * dx + dy * dy;
                if (d2 > 16) continue;
                put(cx + dx, cy + dy, d2 > 9 ? EGA16[0] : (dy < -1 ? EGA16[11] : EGA16[3]));
            }
    }
    int f = a.seq;
    if (f >= 16 && f < (int)gSprites.size()) {
        int sx = a.x - int(gCamX), sy = a.y - 4 - int(gCamY);
        drawFig(gSprites[f], sx, sy + 12, a.hit > 0 ? 15 : 3);
        drawFig(gSprites[f - 16], sx, sy - 9, a.hit > 0 ? 15 : 3);
    }
}

// ---- The will-o'-wisp ----
static bool gWispOn = true;
static float gWispX = 0, gWispY = 0, gWispFade = 0;
static int gWispCx = 0, gWispCy = 0, gWispSteps = 0, gWispDir = 0;
static float gWispMove = 0;
static void wispReset() { gWispOn = gPV[V_WISPWAIT] <= 0; gWispCx = gWispX0; gWispCy = gWispY0; gWispX = gWispCx * 8 + 4; gWispY = gWispCy * 8 + 4; gWispSteps = 0; gWispFade = 0; }
static void wispOut() {
    gWispOn = false; gPV[V_WISPWAIT] = 16; gWispFade = 1;
    Music::sfx(26);
    say("The pale light winks out. In the sudden dark, something wet slides towards you...");
    for (int k = 0; k < 3; ++k) {
        int s = freeSlot();
        if (s < 0) break;
        Actor a; a.used = a.random = true; a.type = 63; const CType& ct = gTypes[63]; a.colour = ct.colour; a.anim = ct.anim; a.hp = gStatHp[ct.stat];
        a.mode = 1; a.x = gWispCx * 8 - 12 + (k - 1) * 20; a.y = gWispCy * 8 - 12 - 16 + (k == 1 ? -8 : 0); a.ax = a.x; a.ay = a.y; a.savedAnim = a.anim; a.savedMode = 6;
        if (!actorFree(a, a.x, a.y)) { a.x = gWispCx * 8 - 12; a.y = gWispCy * 8 - 12; }
        gAct[s] = a;
    }
    if (rand() % 3 == 0) dropObject(POUCH, gWispCx, gWispCy, -1, 0);
}
static void wispFrame(float dt) {
    if (gWispFade > 0) gWispFade -= dt;
    if (!gWispOn || !outdoors()) return;
    int px = gPlayer.x >> 3, py = gPlayer.y >> 3;
    int d = std::max(std::abs(px - gWispCx), std::abs(py - gWispCy));
    gWispX += (gWispCx * 8 + 4 - gWispX) * std::min(1.f, dt * 5);
    gWispY += (gWispCy * 8 + 4 - gWispY) * std::min(1.f, dt * 5);
    if (d > 9 || (gWispMove += dt) < 0.22f) return;
    gWispMove = 0;
    // Away from you along the paths, keeping on the way it was going; out at a dead end.
    int bestD = -1, bestScore = -(1 << 30);
    for (int k = 0; k < 4; ++k) {
        int nx = gWispCx + DX[k] * 2, ny = gWispCy + DY[k] * 2;
        if (!heroFits(nx, ny)) continue;
        int score = (std::abs(nx - px) + std::abs(ny - py)) * 4 + (k == gWispDir ? 3 : 0) - (k == ((gWispDir + 2) & 3) ? 12 : 0);
        if (score > bestScore) { bestScore = score; bestD = k; }
    }
    int nd = bestD >= 0 ? std::abs(gWispCx + DX[bestD] * 2 - px) + std::abs(gWispCy + DY[bestD] * 2 - py) : 0;
    if (bestD < 0 || (gWispSteps > 12 && nd <= std::abs(gWispCx - px) + std::abs(gWispCy - py) - 1) || gWispSteps > 45) { wispOut(); return; }
    gWispDir = bestD; gWispCx += DX[bestD] * 2; gWispCy += DY[bestD] * 2; gWispSteps++;
}

// ---- The raven ----
static int gRavenState = 0;   // 0 perched, 1 flying off
static float gRavenT = 0;
static void ravenTick() {
    if (gRavenState != 0 || gPV[V_RAVENWAIT] > 0 || !outdoors()) return;
    if (cellDist(gPlayer.x, gPlayer.y, gRavenX >> 3, gRavenY >> 3) > 7) return;
    std::string c = gPlayer.klass;
    for (auto& ch : c) ch = (char)tolower(ch);
    const std::string L[6] = {
        "\"Kraa! Another little " + c + ", come to die among the trees!\"",
        "\"Kraa! The orcs will pick your bones, " + c + ". I'll have the eyes!\"",
        "\"Turn back, turn back! The forest is hungry tonight! Kraa!\"",
        "\"Kraa! I saw the last one who came this way. Saw what was left of him, anyway.\"",
        "\"Such a brave " + c + ". Such a short life. Kraa! Kraa!\"",
        "\"Kraa! Lost, lost, lost! Kraa!\""};
    say("A raven on the stump cocks its head at you. " + L[rand() % 6] + " Then off it flaps, cackling.");
    Music::sfx(26);
    gRavenState = 1; gRavenT = 0; gPV[V_RAVENWAIT] = 16;
}

// ---- The bear traps ----
static void trapsTick() {
    if (!outdoors()) return;
    int px = gPlayer.x >> 3, py = gPlayer.y >> 3;
    for (int k = 0; k < 5; ++k) {
        if (gPV[V_TRAPS] & (1 << k)) continue;
        if (std::abs(px - gTrapX[k]) > 1 || std::abs(py - gTrapY[k]) > 1 || gGhost) continue;
        gPV[V_TRAPS] |= 1 << k;
        gTrapHold = 3;
        Music::sfx(3);
        say("SNAP! A bear trap, hidden in the leaves, bites into your leg!");
        hurtPlayer(4 + tab("armour", gPlayer.hero, 0));   // (armour is no help against steel jaws)
    }
}

// ---- The bandits' talk, before they see you ----
static float gChatT = 0;
static void chatterFrame(float dt) {
    if (!outdoors() || gPV[V_CHAT] >= 5) return;
    int px = gPlayer.x >> 3, py = gPlayer.y >> 3;
    if (std::max(std::abs(px - gCampX), std::abs(py - gCampY)) > 30) return;
    bool any = false;   // some bandit left, and none of them onto you yet
    for (size_t i = 0; i < gFoes.size(); ++i) if (gFoes[i].kind == FK_BANDIT && !gFoeSlain[i]) any = true;
    for (auto& a : gAct) if (a.used && a.poi > 0 && gFoes[a.poi - 1].kind == FK_BANDIT && a.mode == 1) return;
    if (!any || (gChatT -= dt) > 0) return;
    gChatT = 5;
    static const char* L[5] = {
        "\"...and the next wagon north carries Treela silver, I'm telling you.\"",
        "\"Last one only had turnips. Turnips! We nearly starved on our own loot.\"",
        "\"Keep your voice down. The rest goes to the store in the hills, east of here, same as always.\"",
        "\"Once the north road's cut, they'll pay double for every barrel that gets through. Double!\"",
        "\"Who's on watch? ...You're on watch. Don't look at me like that.\""};
    say(std::string("Voices from the camp: ") + L[gPV[V_CHAT]++]);
}

// ---- Every tick, hour, frame ----
static void poiTick() {
    if (!gPoiReady || !poiOn()) return;
    foesTick();
    ravenTick();
    trapsTick();
}
static void poiHour(int hours) {
    for (int v : {V_FISHWAIT, V_RAVENWAIT, V_WITCHWAIT, V_WAYWAIT, V_WISPWAIT}) gPV[v] = std::max(0, gPV[v] - hours);
    if (gPV[V_WISPWAIT] == 0 && !gWispOn && gWispFade <= 0) wispReset();
    if (gPV[V_RAVENWAIT] == 0) gRavenState = 0;
    gPV[V_HOURS] += hours;
    while (gPV[V_HOURS] >= 16) {   // a new day: the dead walk again, the poacher re-sets his traps
        gPV[V_HOURS] -= 16;
        for (size_t i = 0; i < gFoes.size() && i < gFoeSlain.size(); ++i) if (gFoes[i].daily) gFoeSlain[i] = 0;
        gPV[V_TRAPS] = 0;
    }
}
static void poiFrame(float dt) {
    if (!gPoiReady || !poiOn()) { Music::hum(0); return; }
    if (gFrog > 0 && (gFrog -= dt) <= 0) { gFrog = 0; Music::sfx(25); say("With a pop, you are yourself again - a little damp, and very fond of flies."); }
    if (gTrapHold > 0) { gTrapHold -= dt; if (gTrapHold <= 0) say("You prise the trap's jaws apart and limp free."); }
    if (gRavenState == 1) gRavenT += dt;
    if (gPrincessGo == 1 && (gPrincessT += dt) > 1.2f) { gPrincessGo = 2; gPV[V_PRINCESS] = 2; }
    wispFrame(dt);
    chatterFrame(dt);
    // The stone circle's hum: louder as you near the middle.
    float hum = 0;
    if (outdoors()) {
        float d = std::sqrt(float((gPlayer.x / 8 - gCircleX) * (gPlayer.x / 8 - gCircleX) + (gPlayer.y / 8 - gCircleY) * (gPlayer.y / 8 - gCircleY)));
        hum = std::max(0.f, std::min(1.f, (24 - d) / 18));
    }
    Music::hum(gState == ST_PLAY || gState == ST_TOWN ? hum : 0);
}
static void poiNewGame() {
    for (int& v : gPV) v = 0;
    std::fill(gFoeSlain.begin(), gFoeSlain.end(), 0);
    std::fill(gLootTaken.begin(), gLootTaken.end(), 0);
    gArrows = 0; gFrog = 0; gTrapHold = 0; gPrincessGo = 0; gRavenState = 0;
    wispReset();
}
static bool poiNoSpawn() { return inPoiDungeon(); }

// ---- Drawing ----
// Pixel art: '.' clear, hex digits the 16 colours.
static void hexArt(int x, int y, const char* const* rows, int h, bool flip = false) {
    for (int j = 0; j < h; ++j) {
        int w = (int)strlen(rows[j]);
        for (int i = 0; i < w; ++i) {
            char ch = rows[j][flip ? w - 1 - i : i];
            if (ch == '.') continue;
            int c = ch <= '9' ? ch - '0' : ch - 'a' + 10;
            put(x + i, y + j, EGA16[c & 15]);
        }
    }
}
static void box(int x, int y, int w, int h, uint32_t c) { for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) put(x + i, y + j, c); }
static uint32_t dith(int i, int j, int a, int b) { return EGA16[((i + j) & 1) ? a : b]; }
static void drawNpcFig(int type, int colour, int cx, int cy, int dir, int step) {
    Actor tmp; tmp.type = type; tmp.anim = gTypes[std::min(type, 70)].anim; tmp.dir = dir; tmp.step = step;
    int f = actorFrame(tmp);
    if (f >= 0 && f < (int)gSprites.size()) drawFig(gSprites[f], cx * 8 + 4 - 12 - int(gCamX), cy * 8 + 4 - 12 - 4 - int(gCamY), colour);
}

#include "propart.inc"

// A heap of fallen building stones, top-down as the game sees things: each block's top lit, its
// south and east sides in shade, the biggest low in the middle of the heap.
static void stoneBlock(int x, int y, int w, int d, int h, int shade) {
    for (int k = 1; k <= h; ++k) {
        for (int j = 0; j < d; ++j) put(x + w - 1 + k, y + j + k, EGA16[shade ? 0 : 8]);   // the east side
        for (int i = 0; i < w; ++i) put(x + i + k, y + d - 1 + k, EGA16[(i + k) % 4 == 0 ? 0 : 8]);   // the south side
    }
    for (int j = 0; j < d; ++j)
        for (int i = 0; i < w; ++i) put(x + i, y + j, i == 0 || j == 0 ? EGA16[15] : ((i * 3 + j * 5) % 7 == 0 ? EGA16[8] : EGA16[7]));
}
static void drawRubble(int X, int Y, int W, int H, int seed) {
    unsigned h = unsigned(seed) * 2654435761u;
    auto rnd = [&](int n) { h ^= h << 13; h ^= h >> 17; h ^= h << 5; return int(h % unsigned(n)); };
    for (int k = 0; k < 7 + W * H / 40; ++k) {   // grit and small stones over the ground
        int x = X + rnd(W), y = Y + rnd(H);
        put(x, y, EGA16[rnd(3) ? 8 : 7]); if (rnd(2)) put(x + 1, y, EGA16[0]);
    }
    int n = 3 + W * H / 90;
    for (int k = 0; k < n; ++k) {   // the blocks: back (north) first, so the near ones lie over them
        float f = (k + 0.5f) / n;
        int w = 4 + rnd(6), d = 3 + rnd(4), z = 2 + rnd(3);
        int x = X + int((0.15f + 0.7f * float(rnd(100)) / 100.f) * (W - w - z)), y = Y + int(f * (H - d - z));
        stoneBlock(x, y, w, d, z, rnd(2));
    }
}
// A door in a stamped tower's south face (the roof's first cell at X, Y): an arch of stone, upright as
// the game's own house doors are; open, the dark within, or shut, oak and iron.
static void towerDoor(int X, int Y, bool open) {
    int bx = X + 6 * 8 + 4, by = Y + 12 * 8 - 1;   // its foot, in the middle of the face
    const int w = 14, h = 21;
    for (int r = 0; r < h + 3; ++r)
        for (int i = -w / 2 - 3; i < w / 2 + 3; ++i) {
            int x = bx + i, y = by - r;
            float ry = r - (h - w / 2.f);   // above this, the arch's round top
            bool inDoor = std::abs(i + 0.5f) < w / 2.f && (ry < 0 || (i + 0.5f) * (i + 0.5f) + ry * ry < (w / 2.f) * (w / 2.f));
            bool inArch = std::abs(i + 0.5f) < w / 2.f + 3 && (ry < 0 || (i + 0.5f) * (i + 0.5f) + ry * ry < (w / 2.f + 3) * (w / 2.f + 3));
            if (!inArch) continue;
            uint32_t c;
            if (!inDoor) c = ((i + r) % 5 == 0) ? EGA16[8] : (i < 0 ? EGA16[15] : EGA16[7]);
            else if (open) c = r < 2 ? EGA16[8] : (i + w / 2 < 3 ? EGA16[8] : EGA16[0]);   // the jamb's inside, then the dark
            else {
                int pi = i + w / 2;
                c = (pi % 4 == 0 || std::abs(i + 0.5f) < 1) ? EGA16[0] : EGA16[6];
                if (r == 6 || r == 16) c = (pi % 4 == 2) ? EGA16[15] : EGA16[8];
                if (r == 11 && (i == -3 || i == 2)) c = EGA16[14];
            }
            put(x, y, c);
        }
    for (int i = -w / 2 - 3; i < w / 2 + 3; ++i) put(bx + i + 1, by + 1, EGA16[8]);   // the sill
}
static void drawProp(const Prop& p, float t) {
    int X = p.x * 8 - int(gCamX), Y = p.y * 8 - int(gCamY), W = p.w * 8, H = p.h * 8;
    switch (p.kind) {
        case PR_BODY: {   // a fallen figure
            static const char* B[9] = {
                "........77..........",
                "......7ff7......c...",
                ".....7ff7766666.c...",
                "....88886666666666..",
                "...8888886666666661.",
                "...8888866666666611.",
                "....888.66.66..611..",
                ".........11..11.....",
                "...................."};
            static const char* S[9] = {
                "....................",
                "..........7777......",
                "........77777777....",
                "....7.7.77777777.7..",
                "...777777777777777..",
                "....7.7.77777777.7..",
                "........77777777....",
                "..........7777......",
                "...................."};
            if (p.var == 5) hexArt(X + 2, Y + 3, S, 9);   // the miner: only bones
            else hexArt(X + 2, Y + 3, B, 9, p.var % 2);
            if (p.var == 0 || p.var == 2) box(X + 14, Y + 1, 1, 6, EGA16[6]);   // an arrow in him
            break;
        }
        case PR_STUMP: artStump(X, Y); break;
        case PR_WELL: artWell(X, Y); break;
        case PR_FACE: {   // eyes and a mouth in the bark
            bool talk = int(t * 4) % 2 == 0 && gScrollTime < 30 && !gScroll.empty();
            int ex = X + 6, ey = Y + 3;
            box(ex - 1, ey - 1, 4, 4, EGA16[0]); box(ex + 9, ey - 1, 4, 4, EGA16[0]);
            box(ex, ey, 2, 2, EGA16[14]); box(ex + 10, ey, 2, 2, EGA16[14]);
            box(ex + 3, ey + 8, 6, talk ? 3 : 1, EGA16[0]);
            box(ex - 2, ey - 3, 5, 1, EGA16[6]); box(ex + 9, ey - 3, 5, 1, EGA16[6]);
            break;
        }
        case PR_RUIN: drawRubble(X, Y, W, H, p.var + p.x * 7 + p.y * 13); break;
        case PR_SHRINE: artShrine(X, Y, !gPV[V_SHRINE]); break;
        case PR_STONE: artStone(X, Y, p.var); break;
        case PR_TRAP: if (gPV[V_TRAPS] & (1 << p.var)) artTrap(X, Y); break;   // hidden until it bites
        case PR_HUT: case PR_WITCHHUT: artHut(X, Y, W, H, p.kind == PR_WITCHHUT, t); break;
        case PR_WAYSTONE: artPostStone(X + 2, Y, 12, 30, false); break;
        case PR_HOLE: {   // the orcs' hole: a pit in a ring of dug earth, a ladder going down, a skull on a stake
            int cx = W / 2, cy = H / 2 + 2;
            for (int j = -4; j < H + 2; ++j) for (int i = -4; i < W + 4; ++i) {
                float dx = (i - cx) / (W / 2.f + 3), dy = (j - cy) / (H / 2.f + 1);
                float e = dx * dx + dy * dy;
                if (e > 1) continue;
                unsigned hsh = unsigned(i * 7 + 3) * 2654435761u ^ unsigned(j * 13 + 1) * 40503u;
                float in = ((i - cx) * (i - cx)) / (W * W / 6.5f) + ((j - cy) * (j - cy)) / (H * H / 6.f);
                uint32_t c = in <= 1 ? (in > 0.7f ? dith(i, j, 6, 0) : EGA16[0]) : ((hsh >> 9) % 6 == 0 ? EGA16[8] : (hsh >> 12) % 4 == 0 ? EGA16[14] : EGA16[6]);
                if (e > 0.85f && (hsh >> 5) % 2) continue;   // the dirt thins out at the edge
                put(X + i, Y + j, c);
            }
            int lx = X + cx - 4;   // the ladder, its rails standing up out of the hole
            box(lx, Y - 6, 2, H + 4, EGA16[6]); box(lx + 7, Y - 6, 2, H + 4, EGA16[6]);
            box(lx, Y - 6, 1, H + 4, EGA16[14]); box(lx + 7, Y - 6, 1, H + 4, EGA16[14]);
            for (int k = 0; k < 4; ++k) box(lx + 2, Y - 3 + k * 5, 5, 1, k < 2 ? EGA16[6] : EGA16[8]);
            box(X + W + 1, Y - 14, 2, 22, EGA16[6]);   // the stake
            static const char* SK[7] = {".ffff.", "ffffff", "f00f00", "f00f00", "ffffff", ".f0f0.", ".ffff."};
            hexArt(X + W - 1, Y - 20, SK, 7);
            break;
        }
        case PR_HELM: artHelm(X, Y); break;
        case PR_BANNER: artBanner(X, Y, p.var, t); break;
        case PR_CAIRN: artCairn(X, Y); break;
        case PR_WAGON: artWagon(X, Y, W, H, t); break;
        case PR_STALL: artStall(X, Y, W, p.var, false); break;
        case PR_TARGET: artTarget(X, Y); break;
        case PR_DOORS: if (p.var == 1) artGateNorth(X, Y, W, H, t, true); else artDoorsSouth(X, Y, W, H, t); break;
        case PR_CAVE: {   // a way down into the rock, entered from the north (var 0: a mine, timbered, with rails; 1: the smugglers', a lantern)
            int top = Y - 6, hh = H + 14, r = W / 2;   // the opening: top-down, sloping away south into the dark
            for (int j = -3; j < hh + 4; ++j)
                for (int i = -3; i < W + 3; ++i) {
                    float dx = (i + 0.5f - r) / (r + 3), dy = (j - hh / 2.f) / (hh / 2.f + 3);
                    float e = dx * dx + dy * dy;
                    if (e > 1) continue;
                    unsigned hsh = unsigned(i * 7 + 11 + p.var * 3) * 2654435761u ^ unsigned(j * 13 + 5) * 40503u;
                    float ix = (i + 0.5f - r) / (r - 1.5f), iy = (j - hh / 2.f + 1) / (hh / 2.f - 1);
                    float in = ix * ix + iy * iy;
                    uint32_t c;
                    if (in > 1) {   // the rim: rough rocks, lit from the north-west
                        if (e > 0.9f && (hsh >> 6) % 3 == 0) continue;
                        c = (hsh >> 9) % 5 == 0 ? EGA16[15] : (hsh >> 11) % 3 ? EGA16[8] : EGA16[7];
                    } else {
                        float depth = float(j) / hh;   // the light reaches only the near (north) end
                        if (depth < 0.22f) c = dith(i, j, 6, 8);
                        else if (depth < 0.4f) c = dith(i, j, 8, 0);
                        else c = EGA16[0];
                        if (depth < 0.45f && (j % 4) == 0) c = EGA16[7];   // steps going down
                        if (depth >= 0.45f && depth < 0.5f && (j % 4) == 0 && i % 2) c = EGA16[8];
                    }
                    put(X + i, top + j, c);
                }
            if (p.var == 0) {   // the timbers: posts either side, a beam over the far end; rails running down into it
                box(X - 1, top + 2, 4, hh - 2, EGA16[6]); box(X + W - 3, top + 2, 4, hh - 2, EGA16[6]);
                box(X - 1, top + 2, 1, hh - 2, EGA16[14]); box(X + W - 3, top + 2, 1, hh - 2, EGA16[14]);
                box(X - 1, top + hh - 4, W + 3, 4, EGA16[6]); box(X - 1, top + hh - 4, W + 3, 1, EGA16[14]);
                box(X - 1, top + 2, W + 3, 3, EGA16[6]); box(X - 1, top + 2, W + 3, 1, EGA16[14]);
                for (int j = top - 20; j < top + hh - 6; ++j) {
                    bool lit = j < top + hh / 2;
                    put(X + r - 5, j, EGA16[lit ? 7 : 8]); put(X + r + 4, j, EGA16[lit ? 7 : 8]);
                    if ((j - top) % 4 == 0 && j < top + 6) box(X + r - 7, j, 14, 1, EGA16[6]);
                }
                box(X + W + 4, top - 12, 2, 16, EGA16[6]); box(X + W, top - 16, 11, 6, EGA16[6]); box(X + W + 1, top - 15, 9, 4, EGA16[14]); box(X + W + 2, top - 14, 7, 1, EGA16[0]);   // a sign
            } else {   // a lantern on a pole, and a coil of rope by the way down
                box(X - 6, top - 22, 2, 28, EGA16[6]); box(X - 6, top - 22, 7, 2, EGA16[6]);
                bool f = int(t * 6) % 3 == 0;
                box(X - 1, top - 20, 5, 7, EGA16[8]); box(X, top - 19, 3, 5, EGA16[f ? 12 : 14]);
                for (int a = 0; a < 20; ++a) put(X + W + 5 + int(std::cos(a * 0.6f) * (2 + a / 7)), top + 4 + int(std::sin(a * 0.6f) * (1 + a / 10)), EGA16[6]);
            }
            break;
        }
        case PR_APRON: {   // the way to a door or a mouth: flagstones (var 0, 2) or trodden earth (1), ragged at the edges
            bool stone = p.var != 1;
            int far = p.var == 2 ? H - 1 : 0;   // the row furthest from the door (it narrows that way)
            for (int j = 0; j < H; ++j) {
                float f = std::abs(j - far) / float(H);   // 0 at the far end, 1 at the door
                int inset = int((1 - f) * W * 0.22f);
                for (int i = 0; i < W; ++i) {
                    unsigned hsh = unsigned(p.x * 31 + i) * 2654435761u ^ unsigned(p.y * 17 + j) * 40503u;
                    int e = std::min(i, W - 1 - i) - inset;
                    int fringe = int((hsh >> 7) % 5);
                    if (std::abs(j - far) < int((hsh >> 3) % 3)) e = -9;   // the far end ragged too
                    if (e < fringe - 2) continue;
                    if (e < fringe) { if ((hsh >> 13) % 2) put(X + i, Y + j, EGA16[6]); continue; }   // crumbling into the rock
                    uint32_t c;
                    if (stone) { bool joint = (i % 8 == 0) || ((j + (i / 8) * 3) % 6 == 0); c = joint ? EGA16[8] : ((hsh >> 9) % 9 == 0 ? EGA16[8] : EGA16[7]); }
                    else c = (hsh >> 9) % 7 == 0 ? EGA16[8] : ((hsh >> 11) % 9 == 0 ? EGA16[0] : EGA16[6]);
                    put(X + i, Y + j, c);
                }
            }
            break;
        }
        case PR_SHAFTS: artShafts(X, Y, W); break;
        case PR_GRAVE: artGrave(X, Y, p.var); break;
        case PR_PIT: artPit(X, Y, W, H); break;
        case PR_TENT: artTent(X, Y, W, H, p.var); break;
        case PR_FIRE: artFire(X, Y, t); break;
        case PR_BARREL: artBarrel(X, Y, p.var); break;
        case PR_CART: artCart(X, Y, W, H, p.var); break;
        case PR_WHEEL: artWheel(X, Y); break;
        case PR_LIGHTHOUSE: {   // on the tower's roof (its cells are the map's): a great lamp, a glass ball in a ring of iron
            towerDoor(X, Y, false);
            int cx = X + 20, cy = Y + 18;
            for (int j = -9; j <= 9; ++j) for (int i = -11; i <= 11; ++i) {   // the plinth: a round stone step
                float e = (i * i) / 121.f + (j * j) / 64.f;
                if (e <= 1) put(cx + i + 2, cy + j + 5, e > 0.8f ? EGA16[0] : (i + j < 0 ? EGA16[15] : EGA16[7]));
            }
            float g = 0.5f + 0.5f * std::sin(t * 3);
            for (int j = -14; j <= 14; ++j) for (int i = -14; i <= 14; ++i) {   // its light on the stones about it
                float d = std::sqrt(float(i * i + j * j));
                if (d > 9 && d < 11 + 4 * g && ((i + j) & 1)) put(cx + i, cy + j, EGA16[14]);
            }
            for (int j = -8; j <= 8; ++j) for (int i = -8; i <= 8; ++i) {   // the ball, lit from the top left
                float d = std::sqrt(float(i * i + j * j));
                if (d > 8.2f) continue;
                float l = (-(i + 3) - (j + 3)) / 16.f;
                uint32_t c = d > 7.2f ? EGA16[0] : (i + 3) * (i + 3) + (j + 3) * (j + 3) < 5 ? EGA16[15] : l > 0.05f ? EGA16[15] : l > -0.35f ? EGA16[14] : EGA16[6];
                put(cx + i, cy + j, c);
            }
            for (int i = -8; i <= 8; ++i) put(cx + i, cy, (i & 1) ? EGA16[8] : EGA16[0]);   // the iron band round it
            box(cx - 1, cy - 11, 3, 3, EGA16[8]); put(cx, cy - 12, EGA16[7]);   // the finial
            break;
        }
        case PR_WHARF: artWharf(X, Y, W, H); break;
        case PR_SHIP: artShip(X, Y, W, H, t); break;
        case PR_TOWER:   // the green dragon's tower (the map's cells): its open door, a green banner on the roof
            towerDoor(X, Y, true);
            box(X + 4, Y - 18, 2, 30, EGA16[6]); box(X + 4, Y - 18, 1, 30, EGA16[14]);
            for (int j = 0; j < 9; ++j) { int w = 14 - j / 2 + int(std::sin(t * 4 + j * 0.5f) * 1.5f); box(X + 6, Y - 17 + j, w, 1, EGA16[(j == 0 || j == 8) ? 0 : (j % 3 == 1 ? 10 : 2)]); }
            break;
        case PR_CAULDRON: artCauldron(X, Y, p.var, t); break;
        case PR_ROADSTONE: artPostStone(X, Y, 8, 24, true); break;
        case PR_PAD: {
            float g = 0.5f + 0.5f * std::sin(t * 4);
            for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) {
                float d = std::sqrt((i - W / 2.f) * (i - W / 2.f) + (j - H / 2.f) * (j - H / 2.f)) / (W / 2.f);
                if (d <= 1) put(X + i, Y + j, d > 0.85f ? EGA16[8] : (d < 0.4f + 0.2f * g ? EGA16[10] : EGA16[2]));
            }
            break;
        }
        case PR_CRATE: artCrate(X, Y, W, H); break;
        case PR_BOOKS: artBooks(X, Y, W, p.var); break;
        case PR_VEIN: for (int k = 0; k < 14; ++k) { int sx = X + (k * 17) % W, sy = Y + (k * 7) % H; put(sx, sy, EGA16[15]); if (int(t * 3 + k) % 5 == 0) { put(sx + 1, sy, EGA16[15]); put(sx, sy - 1, EGA16[11]); } } break;
        case PR_PUDDLE: for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) { float e = ((i - W / 2.f) * (i - W / 2.f)) / (W * W / 4.f) + ((j - H / 2.f) * (j - H / 2.f)) / (H * H / 4.f); if (e <= 1) put(X + i, Y + j, std::sin(i * 0.7f + t * 2) > 0.8f ? EGA16[9] : EGA16[1]); } break;
        default: break;
    }
}
static bool propVisible(const Prop& p) {
    int x = p.x * 8 - int(gCamX), y = p.y * 8 - int(gCamY);
    return x > -160 && y > -160 && x < viewW() + 160 && y < viewH() + 160;
}
static void poiDrawBelow() {   // under the people
    if (!gPoiReady || !poiOn() || gInside >= 0 || gDungeon || gOtherDim) return;
    float t = gWorldAnim / 18.f;
    for (auto& p : gProps) {
        if (!propVisible(p)) continue;
        if (darkAt(p.x + p.w / 2, p.y + p.h / 2)) continue;
        drawProp(p, t);
    }
    // People who only talk: they face you when you are near.
    for (auto& n : gNpcs) {
        int x = n.cx * 8 - int(gCamX), y = n.cy * 8 - int(gCamY);
        if (x < -40 || y < -40 || x > viewW() + 40 || y > viewH() + 40) continue;
        int dx = gPlayer.x - n.cx * 8, dy = gPlayer.y - n.cy * 8;
        int dir = std::abs(dx) + std::abs(dy) < 120 ? towards(dx, dy) : 2;
        drawNpcFig(n.type, n.colour, n.cx, n.cy, dir, int(t * 1.5f + n.id) % 2);
    }
    for (auto& p : gProps)   // the stalls' counters, in front of the vendors
        if (p.kind == PR_STALL && propVisible(p)) artStall(p.x * 8 - int(gCamX), p.y * 8 - int(gCamY), p.w * 8, p.var, true);
    if (princessHere() && gPrincessGo < 2 && !darkAt(gPrincessX, gPrincessY)) {
        float k = gPrincessGo == 1 ? std::min(1.f, gPrincessT / 0.8f) : 0;
        int cx = int(gPrincessX + (gPadX - gPrincessX) * k), cy = int(gPrincessY + (gPadY - 1 - gPrincessY) * k);
        if (gPrincessGo == 1 && gPrincessT > 0.8f) {
            for (int s = 0; s < 12; ++s) { float a = s * 0.52f + t * 6; put(cx * 8 + 4 + int(std::cos(a) * 10) - int(gCamX), cy * 8 - 4 + int(std::sin(a) * 14) - int(gCamY), s % 2 ? EGA16[10] : EGA16[15]); }
        } else drawNpcFig(59, 13, cx, cy, 2, int(t * 2) % 2);
    }
    // The raven.
    if (gPV[V_RAVENWAIT] <= 0 || gRavenState == 1) {
        static const char* R[6] = {"....00..", "...0080.", "..00000e", ".000000.", "0.0000..", "...0.0.."};
        static const char* Fl[6] = {"0......0", "00....00", ".000000e", "..0000..", "...00...", "........"};
        int rx = gRavenX - int(gCamX), ry = gRavenY - int(gCamY);
        if (gRavenState == 1) { rx += int(gRavenT * 50); ry -= int(gRavenT * 35); if (gRavenT < 2.5f) hexArt(rx, ry, int(t * 10) % 2 ? R : Fl, 6); }
        else if (!darkAt(gRavenX >> 3, gRavenY >> 3)) hexArt(rx, ry - 4, R, 6, int(t) % 4 == 0);
    }
    // The wisp: a pale light, pulsing.
    if ((gWispOn || gWispFade > 0) && !darkAt(int(gWispX) >> 3, int(gWispY) >> 3)) {
        int wx = int(gWispX) - int(gCamX), wy = int(gWispY) - int(gCamY) - 6 + int(std::sin(t * 3) * 2);
        float g = gWispOn ? 0.6f + 0.4f * std::sin(t * 5) : gWispFade;
        for (int j = -5; j <= 5; ++j) for (int i = -5; i <= 5; ++i) {
            float d = std::sqrt(float(i * i + j * j)) / 5.f;
            if (d > g) continue;
            put(wx + i, wy + j, d < 0.35f ? EGA16[15] : d < 0.7f ? EGA16[11] : EGA16[3]);
        }
    }
}
static void drawFrog(int x, int y) {
    static const char* F[10] = {
        "..aa....aa..",
        ".a0aa..aa0a.",
        ".aaaaaaaaaa.",
        "aaaaaaaaaaaa",
        "a2aaaaaaaa2a",
        "aa2222222aa.",
        ".aaaaaaaaaa.",
        "aa.aa..aa.aa",
        "a...a..a...a",
        "............"};
    hexArt(x + 6, y + 8, F, 10);
}
