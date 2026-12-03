// The game itself, following LORE.EXE (included by main.cpp after the world code).
// Tables come from world/creatures.txt, world/messages.txt and world/converse.txt, which
// tools/extract_assets.py reads out of the game's own files. One tick is one frame of the
// original: 18.2 a second.

static const float TICK = 1.0f / 18.2065f;
static int dsb(int o);          // the game's data segment (quest.inc)
static int dsw(int o);
static void questTick();
// The quest's doors and passages (quest.inc): 0 shut, 1 open, 2 you were taken elsewhere.
static int doorRule(int cx, int cy, int d);
static bool stairsRule(bool up);   // true when the stairs took you elsewhere
static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};   // up, right, down, left

// ---- Figures: raw colour codes drawn with an actor's own colour (EGA.DRV's rule) ----
static const uint32_t EGA16[16] = {
    0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA, 0xFFAA0000, 0xFFAA00AA, 0xFFAA5500, 0xFFAAAAAA,
    0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF, 0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF};
struct Fig { int w = 0, h = 0; std::vector<uint8_t> px; };
static std::vector<Fig> gSprites, gHeroFigs[3];

static void loadFigs(const char* name, std::vector<Fig>& out) {
    auto& d = pakFile(name);
    if (d.size() < 2) return;
    size_t n = d[0] | d[1] << 8, p = 2;
    for (size_t i = 0; i < n && p + 2 <= d.size(); ++i) {
        Fig f; f.w = d[p]; f.h = d[p + 1]; p += 2;
        if (p + (size_t)f.w * f.h > d.size()) break;
        f.px.assign(d.begin() + p, d.begin() + p + f.w * f.h);
        p += f.w * f.h;
        out.push_back(std::move(f));
    }
}
// A code v: transparent if v&1, else (v&2 ? 6 : 0) | (v&4 ? 1 : 0) | (v&8 ? colour : 0).
// skin: if set, what the brown (6) is drawn as (the Valkyrie's fair skin).
static void drawFig(const Fig& f, int x, int y, int colour, uint32_t skin = 0) {
    for (int j = 0; j < f.h; ++j)
        for (int i = 0; i < f.w; ++i) {
            int v = f.px[j * f.w + i];
            if (v & 1) continue;
            int c = (v & 2 ? 6 : 0) | (v & 4 ? 1 : 0) | (v & 8 ? colour : 0);
            put(x + i, y + j, skin && c == 6 ? skin : EGA16[c & 15]);
        }
}
static const uint32_t VALKYRIE_SKIN = 0xFFF8D2C4;   // fair, light pink

// ---- The game's tables ----
struct Anim { int nf = 0; std::vector<int> f; };          // nf 0: a sequence (death, vanish)
struct CType { int colour = 7, stat = 0, nameClass = 0, mode = 2, anim = 0, dir = 2, home = 255, dialog = 255;
               std::vector<int> sched; };                 // schedule: (op, phase, arg) triples
struct Loc { int x = 0, y = 0, bf = 255; };
struct Tele { int x = 0, y = 0, a = 0; };
static Anim gAnims[24];
static int gStatHp[10], gStatFlags[10];
static CType gTypes[71];
static Loc gLocs[118];
static Tele gTeles[30];
static std::vector<int> gGroups[16];
static std::map<std::string, std::vector<int>> gTab;     // the other small tables, by name
static std::map<std::string, std::string> gMsg;          // the game's messages, by purpose
static std::vector<std::string> gConverse;               // CONVERSE.DAT, string n on line n
static int gHome[71];                                    // where each character lives (255: gone)

static int tab(const char* name, int i, int def = 0) {
    auto it = gTab.find(name);
    return it != gTab.end() && i >= 0 && i < (int)it->second.size() ? it->second[i] : def;
}
static std::string msg(const char* key) { auto it = gMsg.find(key); return it != gMsg.end() ? it->second : ""; }
static std::string nameOf(int type) { return msg(("name" + std::to_string(gTypes[type].nameClass)).c_str()); }

static void loadTables() {
    loadFigs("world/sprites.fig", gSprites);
    loadFigs("world/knight.fig", gHeroFigs[0]);
    loadFigs("world/valkyrie.fig", gHeroFigs[1]);
    loadFigs("world/barbaran.fig", gHeroFigs[2]);
    auto lines = [](const char* file) {
        auto& d = pakFile(file);
        std::vector<std::string> out;
        std::string cur;
        for (uint8_t c : d) { if (c == '\n') { out.push_back(cur); cur.clear(); } else if (c != '\r') cur += (char)c; }
        if (!cur.empty()) out.push_back(cur);
        return out;
    };
    for (auto& l : lines("world/creatures.txt")) {
        std::vector<int> v;
        char key[32] = {0};
        int n = 0;
        if (sscanf(l.c_str(), "%31s%n", key, &n) != 1) continue;
        const char* p = l.c_str() + n;
        int x, m;
        while (sscanf(p, "%d%n", &x, &m) == 1) { v.push_back(x); p += m; }
        std::string k = key;
        if (k == "anim" && v.size() >= 2 && v[0] < 24) { gAnims[v[0]].nf = v[1]; gAnims[v[0]].f.assign(v.begin() + 2, v.end()); }
        else if (k == "stat" && v.size() >= 3 && v[0] < 10) { gStatHp[v[0]] = v[1]; gStatFlags[v[0]] = v[2]; }
        else if (k == "type" && v.size() >= 6 && v[0] < 71) {
            CType& t = gTypes[v[0]];
            t.colour = v[1] >> 4; t.stat = v[1] & 15;
            t.nameClass = v[2] & 31; t.mode = v[2] >> 5;
            t.anim = v[3] & 63; t.dir = v[3] >> 6;
            t.home = v[4]; t.dialog = v[5];
            t.sched.assign(v.begin() + 6, v.end());
        }
        else if (k == "loc" && v.size() >= 4 && v[0] < 118) gLocs[v[0]] = {v[1], v[2], v[3]};
        else if (k == "tele" && v.size() >= 4 && v[0] < 30) gTeles[v[0]] = {v[1], v[2], v[3]};
        else if (k == "group" && !v.empty() && v[0] < 16) gGroups[v[0]].assign(v.begin() + 1, v.end());
        else if (k == "dialog" && v.size() >= 2) { auto& d = gTab["dialog"]; if ((int)d.size() <= v[0]) d.resize(v[0] + 1, -1); d[v[0]] = v[1]; }
        else gTab[k] = v;
    }
    for (auto& l : lines("world/messages.txt")) {
        size_t sp = l.find(' ');
        if (sp != std::string::npos) gMsg[l.substr(0, sp)] = l.substr(sp + 1);
    }
    gConverse = lines("world/converse.txt");
    for (int t = 0; t < 71; ++t) gHome[t] = gTypes[t].home;
}

// ---- Actors: the original had 16 slots; with the wider view here there are 48 ----
struct Actor {
    bool used = false, random = false;
    int type = 0, x = 0, y = 0, building = -1, floor = 0;    // x, y: top-left of the 24x21 figure
    int hp = 0, mode = 2, anim = 0, dir = 2, step = 0, colour = 7;
    int hit = 0, seq = -1, seqTick = 0, cool = 0, retreat = 0, moveTick = 0;
    int ax = 0, ay = 0, tx = -1, ty = -1;                     // anchor (home); walk target
    int savedAnim = 0, savedMode = 2, cursor = 0;
    float sub = 0;                                            // patrol speed below a pixel a tick
    unsigned seed = 0;                                        // a passer-by's own rumour
    int leg = 0, legLeft = 0;                                 // where a patrol is in its round
    bool giant = false;                                       // the giant (this port's own): see giantTick
    int placed = 0;                                           // a creature placed by the map edits: its number + 1
    int schedWait = -1;                                       // the hour its day's schedule ended (-1: not ended)
    float stun = 0;                                           // seconds left seeing stars (the charging boots)
    int poi = 0;                                              // a creature of a point of interest (poi.inc): its number + 1
    float power = 1;                                          // its blows (and bolts) this many times as hard
    int kind = 0;                                             // 1: a sea monster (poi.inc)
};
static const int MAX_ACTORS = 48;
static Actor gAct[MAX_ACTORS];
// A creature on patrol turns on you once you are about an axe's throw away.
static const int AGGRO_RANGE = 88;
struct GroundObject { int id, x, y, building, floor; };       // x, y in cells
static std::vector<GroundObject> gGround;
struct Missile { int x, y, dir, life; int dmg = 0, kind = 0; };   // dmg 0: the original's 4-11; kind 1: a sea monster's bolt
static std::vector<Missile> gMissiles;
// Your thrown axe (object 21) or dagger (20): it flies straight, strikes the first creature it
// meets, and lands where it stops, to be picked up again.
struct Thrown { int x, y, dir, life, id; int tx = 0, ty = 0, back = 0, n = 0; };   // x, y px; tx, ty target cell
// Hit sparks: the game's spark (SPRITES frame 38) over whoever is struck, for a moment.
struct Spark { int x, y, life, building, floor; };
static std::vector<Spark> gSparks;
static void sparkAt(int x, int y, int building, int floor) { gSparks.push_back({x, y, 6, building, floor}); }
static int gHealGlow = 0;
// The red potion (this port): a minute of play, 20% quicker on your feet and with the sword.
static float gHaste = 0;
// Points of interest (poi.inc): a frog for a while (the witch), held fast (a bear trap), arrows.
static float gFrog = 0, gTrapHold = 0;
static int gArrows = 0;
static const int BOW = 28, FISH = 29, ARROWS = 30, ARROW_FLY = 31;   // (31: an arrow in flight only)
// What the points of interest set over the map's own cells (props, a wharf): 255 none.
static std::vector<uint8_t> gPoiCls;
static void seaUpdate(struct Actor& a);
static void guestFall();   // (co-op, coop.inc)
static bool poiNoSpawn();
static bool poiSeaSpawn();
static float hasteBoost() { return gHaste > 0 ? 1.2f : 1.f; }
// The magic pool's gifts (forest.inc): seconds of mighty blows, of skin like bark.
static float gMight = 0, gWard = 0;
static int gDash = 0;             // the mended boots' charge (forest.inc): 0 no, 1 winding up, 2 charging, 3 skidding
static bool gPoolSleep = false;   // asleep by the magic pool: you wake elsewhere (poolWake)
static bool gBootsMagic = false;  // the boots, mended by the brownie (forest.inc): they charge
static int gCircletWait = 0;
// ---- The giant (this port's own, as the Apple II version had one) ----
// A blue orc twice the size, in the cave east of Rhyder: the dragon's strength, blows three times
// an orc's. It keeps near its cave. Slain, it leaves its pelt (object 24, this port's own), which
// the friar will bless once you have had his holy water: then your blows strike half again as hard.
static const int GIANT_TYPE = 65, GIANT_CX = 1518, GIANT_CY = 189, GIANT_TETHER = 120;
static const int PELT = 24;
static const int BAG_MAX = 30;   // things you can carry (the original: 9)
static const int FOOD_MAX = 9;   // rations (as the original)
static int gInvTop = 0;          // the original interface's pack: first line shown
// Things of this port's own, for the dungeons made with the map editor:
static const int WARP_SCROLL = 25;   // the scroll of town warp: to any of the six towns, three times
static const int HOARD = 26;         // a treasure hoard: gold, taken at once
static const int POUCH = 27;         // a small purse: a little gold
static int gUsesWarp = 0;
static std::vector<char> gSlain, gTaken;   // placed creatures slain, placed things taken (by number)
static bool gGiantDead = false, gPeltBlessed = false;   // hours until the circlet has its power again (3 days of 16 hours)
static std::vector<Thrown> gThrown;
static const int THROW_SPEED = 8, THROW_STEPS = 2, THROW_LIFE = 7;   // px per step, steps a tick, ticks
static long gTicks = 0;
static int gSector = -1;
static bool gAlarm = false;
static bool gGlide = false, gGliding = false, gPaused = false;
static bool gModern = true;   // Settings: modern controls (pixel steps, stop on release) or the original's
static bool gGhost = false, gInvincible = false;   // Settings, debug: walk through anything; take no harm
static float gHealthShow = 0;                      // (modern interface) seconds the health bar stays up
static int gSpawnDelay = 0;
static std::vector<std::string> gScroll;   // the message on the scroll, a page at a time
static int gScrollPage = 0, gScrollTime = 0;

static void say(const std::string& t) {
    gScroll = wrap(t, SCROLL_COLS);
    gScrollPage = 0;
    gScrollTime = 0;
}
static bool scrollMore() { return (gScrollPage + 1) * SCROLL_LINES < (int)gScroll.size(); }

static int sectorOf(int px, int py) { return (((py >> 11) & 7) * 8) + ((px >> 11) & 7); }
static bool sameRoom(const Actor& a) {
    return a.building == gInside && (gInside < 0 || a.floor == gFloor);
}
static void forestHour(int hours);
static void forestTick();
static bool inDungeon();
static const int POOL_X = 951, POOL_Y = 587;   // the Enchanted Forest's magic pool (forest.inc): its middle cell
static int classAt(int cx, int cy) {
    if (gInside < 0 && std::abs(cx - POOL_X) <= 1 && std::abs(cy - POOL_Y) <= 1) return 1;   // the pool's water (not underground: no such cells there)
    if (gInside < 0 && !gPoiCls.empty()) { uint8_t o = gPoiCls[((cy & 2047) << 11) | (cx & 2047)]; if (o != 255) return o; }
    int c = cellClass(cellAt(cx, cy));
    return c;
}
static int viewW();
static int viewH();
// Within what you can see (plus a margin): the view follows the zoom and the interface.
static bool inView(int x, int y, int margin = 0) {
    return std::abs(x + 12 - gPlayer.x) < viewW() / 2 + margin && std::abs(y + 10 - gPlayer.y) < viewH() / 2 + margin;
}
static bool onScreen(int x, int y) { return inView(x, y, 8); }

static int actorFrame(const Actor& a) {
    if (a.type == 0x43 && a.anim != 22 && a.anim != 23 && a.seq >= 97) return a.seq;   // the dragon's face
    const Anim& an = gAnims[a.anim];
    if (an.f.empty()) return 39;
    if (an.nf == 0) return an.f[std::min<int>(std::max(a.step, 0), an.f.size() - 1)];
    int i = (a.dir & 3) * an.nf + std::min(a.step, an.nf - 1);
    return an.f[std::min<int>(i, an.f.size() - 1)];
}

static void placeActor(Actor& a, int loc) {
    if (loc < 0 || loc >= 118) return;
    a.x = gLocs[loc].x; a.y = gLocs[loc].y;
    int bf = gLocs[loc].bf;
    a.building = bf == 255 ? -1 : bf & 63;
    a.floor = bf == 255 ? 0 : bf >> 6;
    a.ax = a.x; a.ay = a.y;
}

// The schedule: (op, phase, arg). 1: teleport (arg bit 7) or set anim/facing; 4: go to a
// location; 7: set the AI mode; 8: loop back; 6: end.
static void runSchedule(Actor& a, bool replay) {
    auto& s = gTypes[a.type].sched;
    for (int guard = 0; guard < 40 && a.cursor + 2 < (int)s.size(); ++guard) {
        int op = s[a.cursor], phase = s[a.cursor + 1], arg = s[a.cursor + 2];
        // The end of the day's schedule: it starts again the next day (once the hour has wrapped
        // round), not at once - starting at once replayed the morning's teleport every few ticks,
        // and people flicked between their morning place and where they were walking.
        if (op == 6) {
            if (replay) break;
            if (a.schedWait < 0) { a.schedWait = gHour; break; }
            if (gHour < a.schedWait && gHour >= phase) { a.cursor = 0; a.schedWait = -1; continue; }
            break;
        }
        // Replaying the day so far (placing someone) and living it run the same steps: what is due
        // by this hour. (They differed at the hour itself: placed in one spot, the next tick sent
        // them to another, out of sight - let go and placed again, over and over: the "blinking".)
        if (phase > gHour) break;
        if (op == 1) {
            if (arg & 0x80) {
                const Tele& t = gTeles[arg & 0x3F];
                a.x = t.x; a.y = t.y;
                a.anim = t.a & 0x1F; a.dir = t.a >> 5 & 3;
            } else { a.anim = arg & 0x1F; a.dir = arg >> 5 & 3; }
        } else if (op == 4) {
            if (replay) placeActor(a, arg);
            else if (arg < 118) { a.tx = gLocs[arg].x; a.ty = gLocs[arg].y; a.mode = 0; }
        } else if (op == 7) a.mode = arg & 7;
        else if (op == 8 && phase > gHour) { a.cursor = std::max(0, arg - 2); continue; }
        a.cursor += 3;
    }
}

static int freeSlot() { for (int i = 0; i < MAX_ACTORS; ++i) if (!gAct[i].used) return i; return -1; }

// Entering a sector rouses no one any more (the alarm calms down), as in the original.
static void populateSector() { gAlarm = false; }

// The people who live here appear when where they are (by their home and their day so far) is
// within sight; those far out of sight are let go, to come back when you return.
static void placeVisiblePeople() {
    for (auto& a : gAct)
        if (a.used && !a.random && a.mode != 1 && !inView(a.x, a.y, 200)) a.used = false;
    int half = std::max(viewW(), viewH()) / 2 + 64;
    std::vector<int> groups;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            int g = tab("sectorgroup", sectorOf(gPlayer.x + dx * half, gPlayer.y + dy * half), 255);
            if (g < 16 && std::find(groups.begin(), groups.end(), g) == groups.end()) groups.push_back(g);
        }
    for (int g : groups)
        for (int t : gGroups[g]) {
            if (t < 0 || t >= 71 || gHome[t] == 255) continue;
            bool there = false;
            for (auto& a : gAct) if (a.used && a.type == t && !a.random) there = true;
            if (there) continue;
            Actor a;
            a.used = true; a.type = t;
            const CType& ct = gTypes[t];
            a.colour = ct.colour; a.anim = ct.anim; a.dir = ct.dir;
            a.hp = gStatHp[ct.stat]; a.mode = 2;
            placeActor(a, gHome[t]);
            a.mode = ct.mode;
            runSchedule(a, true);
            if (!inView(a.x, a.y, 48)) continue;   // not where you can see
            a.savedAnim = a.anim; a.savedMode = a.mode;
            int s = freeSlot();
            if (s < 0) return;
            gAct[s] = a;
        }
}

static bool inMadeDungeon();   // (editor.inc) inside a labelled dungeon area
static int dangerLevel() {
    long sc = gPlayer.score;
    if (gInside == 0x2E) return 5;
    if (inDungeon() || inMadeDungeon()) return 4;
    return sc < 5000 ? 0 : sc < 20000 ? 1 : sc < 90000 ? 2 : sc < 200000 ? 3 : 4;
}
static bool night() { return gHour < 3 || gHour > 13; }

// A wandering monster (or by day in town, a passer-by) just out of sight ahead of you.
static void trySpawn() {
    int L = dangerLevel(), alive = 0;
    for (auto& a : gAct) if (a.used && a.random) alive++;
    if (gSpawnDelay > 0) { gSpawnDelay--; return; }
    // The original's numbers are for its 176x104 window; a wider view holds a few more.
    float more = std::max(1.f, std::min(4.f, std::sqrt(viewW() * viewH() / (176.f * 104.f))));
    if (alive >= int(tab("spawnmax", L, 2) * more + 0.5f) || gInside >= 0 || poiNoSpawn()) return;
    // (A made dungeon - the lairs lie in the map's far corner, the sea's sector - draws on the
    // deeps' group, sector 32: their creatures, and never a passer-by.)
    bool made = inMadeDungeon();
    int g = tab("sectorgroup", made ? 32 : gSector, 255);
    if (g >= 16) g = 15;
    int r = rand() % 256 - (night() ? 48 : 0);
    if (made && r >= tab("gatelo", g)) return;
    int k;
    if (r < tab("gatelo", g)) {
        if (rand() % 256 >= tab("spawnchance", L, 18) || rand() % 256 >= gPlayer.hp) return;
        k = rand() % (L + 4);
        if (g == 13 && rand() % 4 == 0) k = 11;
    } else if (r < tab("gatehi", g) && !night()) k = 12;
    else return;
    if (poiSeaSpawn()) { gSpawnDelay = int((tab("spawndelay", L, 48) + rand() % 16) / more); return; }   // near water, now and then: a sea monster
    int s = freeSlot();
    if (s < 0) return;
    // Just past the edge of what you can see, on the side you are heading (or any side).
    int e = gPlayer.moving && rand() % 3 ? gPlayer.dir : rand() % 4;
    int hw = viewW() / 2, hh = viewH() / 2, x, y;
    if (e == 0 || e == 2) { x = gPlayer.x - 12 + (rand() % (2 * hw + 1)) - hw; y = gPlayer.y - 10 + (e == 0 ? -hh - 24 : hh + 8); }
    else { y = gPlayer.y - 10 + (rand() % (2 * hh + 1)) - hh; x = gPlayer.x - 12 + (e == 3 ? -hw - 28 : hw + 8); }
    for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i)
        if (classAt((x >> 3) + i, (y >> 3) + j) != 0 || buildingAt((x >> 3) + i, (y >> 3) + j) >= 0) return;
    int type = tab("rolltype", k, 49);
    Actor a;
    a.used = true; a.random = true; a.type = type;
    a.seed = (unsigned)rand();
    a.colour = k == 12 ? 2 + rand() % 14 : tab("rollcolour", k, 8);
    const CType& ct = gTypes[std::min(type, 70)];
    a.anim = ct.anim; a.dir = ct.dir; a.hp = gStatHp[ct.stat];
    a.mode = k == 12 ? (gAlarm ? 1 : 5) : 6;   // monsters patrol until you come near
    a.x = x; a.y = y; a.ax = x; a.ay = y; a.building = -1;
    a.savedAnim = a.anim; a.savedMode = a.mode;
    gAct[s] = a;
    gSpawnDelay = int((tab("spawndelay", L, 48) + rand() % 16) / more);
}

// Can a 24x21 figure at (x, y) stand there? Walls, water and furniture block; so do doors.
static bool actorFree(const Actor& self, int x, int y) {
    for (int j = 1; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            int c = classAt((x >> 3) + i, (y >> 3) + j);
            if (c == 1 || c == 2 || c == 6) return false;
            if (self.building < 0 && buildingAt((x >> 3) + i, (y >> 3) + j) >= 0) return false;   // no one walks on roofs
        }
    if (std::abs(x + 12 - gPlayer.x) < 16 && std::abs(y + 12 - gPlayer.y) < 14) return false;
    for (auto& o : gAct)
        if (o.used && &o != &self && sameRoom(o) == sameRoom(self) && std::abs(o.x - x) < 16 && std::abs(o.y - y) < 14) return false;
    return true;
}
static bool stepActor(Actor& a, int d, int px) {
    a.dir = d;
    int nx = a.x + DX[d] * px, ny = a.y + DY[d] * px;
    if (!actorFree(a, nx, ny)) return false;
    a.x = nx; a.y = ny;
    if (++a.moveTick % 2 == 0) a.step = a.step ? 0 : 1;
    return true;
}
static int towards(int dx, int dy) {
    return std::abs(dx) > std::abs(dy) ? (dx > 0 ? 1 : 3) : (dy > 0 ? 2 : 0);
}

// A change in your health shows: the bar comes up with the change beside it (modern interface).
static int gHpDelta = 0;
static void noteHp(int before) {
    int d = gPlayer.hp - before;
    if (!d) return;
    gHpDelta = gHealthShow > 0 ? gHpDelta + d : d;   // changes close together add up
    gHealthShow = 4;
}
// Gold and provisions changing (buying): small panels show before, the change, and after.
static float gMoneyShow = 0;
static int gGoldWas = 0, gFoodWas = 0;
static void noteMoney(int goldBefore, int foodBefore) {
    if (gPlayer.gold == goldBefore && gPlayer.food == foodBefore) return;
    if (gMoneyShow <= 0) { gGoldWas = goldBefore; gFoodWas = foodBefore; }   // changes close together add up
    gMoneyShow = 4;
}
static std::string moneyChange(int goldBefore, int foodBefore) {
    char b[120] = "";
    int n = 0;
    if (gPlayer.gold != goldBefore) n += snprintf(b + n, sizeof b - n, " Gold %d %+d = %d.", goldBefore, gPlayer.gold - goldBefore, gPlayer.gold);
    if (gPlayer.food != foodBefore) snprintf(b + n, sizeof b - n, " Provisions %d %+d = %d.", foodBefore, gPlayer.food - foodBefore, gPlayer.food);
    return b;
}
static std::string hpChange(int before) {
    char b[64];
    snprintf(b, sizeof b, " Health %d -> %d (%+d).", before, gPlayer.hp, gPlayer.hp - before);
    return b;
}

static void hurtPlayer(int d) {
    if (gInvincible) { gPlayer.hurt = 3; gHealthShow = 4; return; }
    d = std::max(0, d - tab("armour", gPlayer.hero, 0));
    if (gWard > 0) d /= 2;   // the magic pool's bark skin
    gHealthShow = 5;
    int before = gPlayer.hp;
    gPlayer.hp -= d;
    gPlayer.hurt = 3;
    sparkAt(gPlayer.x - 8, gPlayer.y - 14, gInside, gFloor);
    noteHp(before);
    if (gPlayer.hp <= 0) { gPlayer.hp = 0; if (gActive != 0) { guestFall(); return; } gState = ST_DEAD; Music::sfx(15); }
    else Music::sfx(2);
}

static bool isMonster(int type) {
    auto it = gTab.find("notalarm");
    if (it == gTab.end()) return true;
    for (int t : it->second) if (t == type) return true;
    return false;
}

static void dropObject(int id, int cx, int cy, int building, int floor) {
    gGround.push_back({id, cx, cy, building, floor});
}

static int holderOf(int id);
static void setHolder(int id, int v);
static void killActor(Actor& a) {
    gPlayer.score += 100L * tab("points", a.anim, 0);
    int cx = (a.x + 12) >> 3, cy = (a.y + 16) >> 3;
    // The Valkyrie has an eye for treasure: a monster she slays leaves something one time in ten
    // more often (this port's own).
    bool keenEye = gPlayer.hero % 3 == 1 && isMonster(a.type) && a.random && rand() % 10 == 0;
    if (a.anim == 8 || (a.anim == 7 && rand() % 256 < 96) || a.type == 0x43 || keenEye) {
        int r = rand() % 256, id = 13;
        for (int i = 0; i < 7; ++i) if (r < tab("droproll", i, 256)) { id = 13 + i; break; }
        id = std::min(id, 19);
        if (holderOf(id) == 0x7F) { setHolder(id, 0xFF); dropObject(id, cx, cy, a.building, a.floor); }
    }
    for (int i = 0; i < 24; ++i)
        if (holderOf(i) == a.type) { dropObject(i, cx, cy, a.building, a.floor); setHolder(i, 0xFF); }
    if (a.placed > 0 && a.placed <= (int)gSlain.size()) gSlain[a.placed - 1] = 1;   // a placed creature: for good
    if (a.giant) {                               // the giant: its pelt, and it is gone for good
        gGiantDead = true;
        dropObject(PELT, cx, cy, a.building, a.floor);
        gPlayer.score += 5000;
        Music::sfx(25);
    }
    if (!a.random) gHome[a.type] = 255;          // a character, gone for good
    if (!isMonster(a.type)) gAlarm = true;       // the town is roused
    bool vanish = a.anim == 11 || a.anim == 14 || a.anim == 16 || a.anim == 19;
    a.anim = vanish ? 23 : 22;
    a.colour = vanish ? 11 : 8;
    a.mode = 3;
    a.step = 0;
    a.seq = 0;
    a.seqTick = 0;
}

static void hurtActor(Actor& a, int d) {
    if (a.anim == 4 || (a.anim >= 9 && a.anim <= 11) || a.anim >= 21) return;   // never fight
    if (a.type == 0x43) d = rand() % 2 ? 0 : d / 2;
    a.hit = 2;
    sparkAt(a.x, a.y - 4, a.building, a.floor);
    if (a.hp <= d) { killActor(a); return; }
    a.hp -= d;
    if (a.mode != 1) {
        a.savedAnim = a.anim; a.savedMode = a.mode;
        int pv = tab("provoke", a.anim, 255);
        if (pv < 128) a.anim = pv;
        a.mode = 1;
    }
}

static int gInvisibleTicks();
// The dead see what the living cannot: skeletons and wraiths are not fooled by the circlet.
static bool seesUnseen(const Actor& a) { int n = gTypes[std::min(a.type, 70)].nameClass; return n == 18 || n == 19; }
static bool seesPlayer(const Actor& a) {
    if (gInvisibleTicks() > 0 && !seesUnseen(a)) return false;
    int dx = gPlayer.x - (a.x + 12), dy = gPlayer.y - (a.y + 12);
    if (std::abs(dx) < 32 && std::abs(dy) < 32) return true;
    return towards(dx, dy) == a.dir && std::abs(dx) + std::abs(dy) < 96 && (std::abs(dx) < 12 || std::abs(dy) < 12);
}

// How each kind of creature patrols (by its figure set), and how fast (pixels a tick).
static void patrol(Actor& a) {
    auto go = [&](int d, float speed) {   // a step of `speed` (may be below a pixel) that way
        a.dir = d;
        a.sub += speed;
        bool ok = true;
        while (a.sub >= 1 && ok) { a.sub -= 1; ok = stepActor(a, d, 1); }
        if (!ok) a.sub = 0;
        return ok;
    };
    int hx = a.ax - a.x, hy = a.ay - a.y;
    switch (a.anim) {
        case 17: {   // skeletons shamble back and forth along a line
            int span = 48;
            if (a.legLeft <= 0) { a.leg ^= 1; a.legLeft = span * 2; }
            if (!go(a.leg ? 1 : 3, 0.5f)) { a.leg ^= 1; a.legLeft = span * 2; }
            a.legLeft--;
            break;
        }
        case 16: {   // wraiths drift round in a slow circle
            if (a.legLeft <= 0) { a.leg = (a.leg + 1) % 4; a.legLeft = 40; }
            static const int round4[4] = {1, 2, 3, 0};
            go(round4[a.leg], 0.75f);
            a.legLeft--;
            break;
        }
        case 14:     // swarms flit about without aim
            if (rand() % 4 == 0) a.dir = rand() % 4;
            go(a.dir, 1.5f);
            break;
        case 15:     // beasts roam far, in long wandering walks
            if (std::abs(hx) + std::abs(hy) > 200) go(towards(hx, hy), 1.f);
            else { if (a.legLeft-- <= 0) { a.dir = rand() % 4; a.legLeft = 40 + rand() % 80; } if (!go(a.dir, 1.f)) a.legLeft = 0; }
            break;
        case 7:      // hooded ones stand guard, looking about, now and then a few steps
            if (a.legLeft-- <= 0) { a.dir = rand() % 4; a.legLeft = 30 + rand() % 60; a.leg = rand() % 3 == 0; }
            if (a.leg) go(a.dir, 0.5f);
            else if (std::abs(hx) + std::abs(hy) > 24) go(towards(hx, hy), 0.5f);
            break;
        case 8: {    // robed ones walk a small square round
            static const int sq[4] = {1, 2, 3, 0};
            if (a.legLeft <= 0) { a.leg = (a.leg + 1) % 4; a.legLeft = 40; }
            if (!go(sq[a.leg], 0.75f)) a.legLeft = 0;
            else a.legLeft--;
            break;
        }
        default:     // anything else wanders slowly near where it began
            if (std::abs(hx) + std::abs(hy) > 120) go(towards(hx, hy), 0.75f);
            else { if (rand() % 32 == 0 || !go(a.dir, 0.75f)) a.dir = rand() % 4; }
            break;
    }
}

// Figures with no walking frames - seated, leaning at the bar, at work, behind a counter, a
// pikeman at his post (sets 1-4, 6, 9-13) - keep their place and only fidget.
static bool standsStill(int anim) {
    return (anim >= 1 && anim <= 4) || anim == 6 || (anim >= 9 && anim <= 13);
}

// The dragon (type 0x43) is a head in its cave. It stays there; when you come near, its head
// reaches out on a neck - a little further than an axe's throw - and bites with fire, then draws
// back. Its frames: jaws 97..101 as it watches, 102..103 breathing fire.
static const int DRAGON_REACH = 100;
static void updateDragon(Actor& a) {
    if (a.hit > 0) a.hit--;
    if (a.cool > 0) a.cool--;
    int hx = a.x + 12, hy = a.y + 12;                    // the head
    int ax = a.ax + 12, ay = a.ay + 12;                  // the cave mouth
    int px = gPlayer.x, py = gPlayer.y;
    int toAnchor = std::abs(px - ax) + std::abs(py - ay);
    int tx = ax, ty = ay;                                // where the head wants to be
    if (toAnchor < DRAGON_REACH + 40 && gInvisibleTicks() <= 0) {
        float dx = float(px - ax), dy = float(py - ay), d = std::max(1.f, std::sqrt(dx * dx + dy * dy));
        float reach = std::min(d, float(DRAGON_REACH));
        tx = ax + int(dx / d * reach); ty = ay + int(dy / d * reach);
        if (a.retreat > 0) { a.retreat--; tx = ax; ty = ay; }   // drawing back after a bite
    }
    int step = 4;
    hx += std::max(-step, std::min(step, tx - hx));
    hy += std::max(-step, std::min(step, ty - hy));
    a.x = hx - 12; a.y = hy - 12;
    bool close = std::abs(px - hx) < 18 && std::abs(py - hy) < 16;
    if (close && a.cool == 0) {                          // the bite
        a.anim = 19; a.step = 3;
        int flags = gStatFlags[gTypes[0x43].stat];
        hurtPlayer((rand() % 8) | ((flags & 15) << 1));
        Music::sfx(27);
        a.cool = 14;
        a.retreat = 10;
        a.leg = 6;                                       // show the fire a moment
    }
    // The face: fire while biting, else the jaws working.
    if (a.leg > 0) { a.leg--; a.seq = 102 + (a.leg & 1); }
    else a.seq = 97 + int((gTicks / 5) % 5);
}

// A guardian (the giant, a creature placed in a dungeon) comes for you when you are near.
static void rouse(Actor& g) {
    int pdx = gPlayer.x - (g.x + 12), pdy = gPlayer.y - (g.y + 12);
    if (g.mode != 1 && std::abs(pdx) + std::abs(pdy) < (g.giant ? 110 : 140) && (gInvisibleTicks() <= 0 || seesUnseen(g))) {
        g.savedAnim = g.anim; g.savedMode = 2;
        int pv = tab("provoke", g.anim, 255);
        if (pv < 128) g.anim = pv;
        g.mode = 1; g.retreat = 0;
        Music::sfx(17);
    }
}
struct PlacedCreature { int cx, cy, type; };
static const std::vector<PlacedCreature>& placedCreatures();   // (editor.inc) from the map edits
// The dungeons' own creatures: each appears when its place comes into sight, until slain.
static void placedTick() {
    auto& pc = placedCreatures();
    if ((int)gSlain.size() < (int)pc.size()) gSlain.resize(pc.size(), 0);
    for (auto& a : gAct) if (a.used && a.placed > 0 && a.anim < 21) rouse(a);
    if (gInside >= 0) return;
    for (int i = 0; i < (int)pc.size(); ++i) {
        if (gSlain[i]) continue;
        int x = pc[i].cx * 8, y = pc[i].cy * 8;
        if (!inView(x - 12, y - 12, 32)) continue;
        bool there = false;
        for (auto& a : gAct) if (a.used && a.placed == i + 1) there = true;
        if (there) continue;
        int s = freeSlot();
        if (s < 0) return;
        int t = std::max(0, std::min(70, pc[i].type));
        Actor a;
        a.used = true; a.random = true; a.placed = i + 1; a.type = t;
        const CType& ct = gTypes[t];
        a.colour = ct.colour; a.anim = ct.anim; a.dir = 2;
        a.hp = gStatHp[ct.stat];
        a.mode = 2;
        a.x = a.ax = x - 12; a.y = a.ay = y - 12;
        gAct[s] = a;
    }
}
// The giant comes out when you are near its cave, and never strays far from it.
static void giantTick() {
    Actor* g = nullptr;
    for (auto& a : gAct) if (a.used && a.giant) g = &a;
    int ax = GIANT_CX * 8, ay = GIANT_CY * 8;
    if (!g) {
        if (gGiantDead || gInside >= 0 || std::abs(gPlayer.x - ax) > 320 || std::abs(gPlayer.y - ay) > 240) return;
        int s = freeSlot();
        if (s < 0) return;
        Actor a;
        a.used = true; a.random = true; a.giant = true; a.type = GIANT_TYPE;
        const CType& ct = gTypes[GIANT_TYPE];
        a.colour = 9; a.anim = ct.anim; a.dir = 2;
        a.hp = gStatHp[gTypes[0x43].stat];
        a.mode = 6;
        a.x = a.ax = ax - 12; a.y = a.ay = ay - 12;
        gAct[s] = a;
        return;
    }
    if (g->anim >= 21) return;
    rouse(*g);
    int pdx = gPlayer.x - (g->x + 12), pdy = gPlayer.y - (g->y + 12);
    (void)pdx; (void)pdy;
    int dx = g->x - g->ax, dy = g->y - g->ay;   // tethered to its cave
    if (std::abs(dx) > GIANT_TETHER) g->x = g->ax + (dx > 0 ? GIANT_TETHER : -GIANT_TETHER);
    if (std::abs(dy) > GIANT_TETHER) g->y = g->ay + (dy > 0 ? GIANT_TETHER : -GIANT_TETHER);
    if (std::abs(gPlayer.x - ax) > 420 || std::abs(gPlayer.y - ay) > 320) g->used = false;   // back in its cave
}
static void updateActor(Actor& a) {
    if (a.kind == 1 && a.anim < 21) { seaUpdate(a); return; }
    if (a.type == 0x43 && a.anim != 22 && a.anim != 23) { updateDragon(a); return; }
    if (a.stun > 0 && a.anim != 22 && a.anim != 23) { if (a.hit > 0) a.hit--; return; }   // seeing stars
    if (a.hit > 0) a.hit--;
    if (a.cool > 0) a.cool--;
    // Death and vanishing play out, then the slot is free.
    if (a.anim == 22 || a.anim == 23) {
        if (++a.seqTick >= 2) { a.seqTick = 0; a.step++; }
        int len = a.anim == 23 ? 2 : 4;
        if (a.anim == 23) a.step = std::min(a.step, 0);
        if (a.step >= len || (a.anim == 23 && a.seqTick == 1 && ++a.seq > 3)) { a.used = false; Music::sfx(4); }
        return;
    }
    if (!sameRoom(a)) return;
    if (a.random && !inView(a.x, a.y, 160)) { a.used = false; return; }   // well out of sight: gone
    const CType& ct = gTypes[std::min(a.type, 70)];
    int flags = gStatFlags[ct.stat];
    bool guard = a.anim == 5 || a.anim == 6;
    if (a.mode != 1 && seesPlayer(a) && ((flags & 0x80) || (guard && gAlarm))) {
        a.savedAnim = a.anim; a.savedMode = a.mode;
        int pv = tab("provoke", a.anim, 255);
        if (pv < 128) a.anim = pv;
        a.mode = 1;
    }
    int dx = gPlayer.x - (a.x + 12), dy = gPlayer.y - (a.y + 12);
    if (standsStill(a.anim) && a.mode != 1) {
        if (a.mode == 0 && a.tx >= 0) { a.x = a.tx; a.y = a.ty; a.ax = a.x; a.ay = a.y; }   // sent elsewhere: there it is
        if (a.mode != 2) a.mode = 2;                  // no wandering: stand and fidget
    }
    if (a.mode == 6 && std::abs(dx) + std::abs(dy) < AGGRO_RANGE && (gInvisibleTicks() <= 0 || seesUnseen(a))) {   // close enough: it comes for you
        a.savedMode = 6; a.mode = 1; a.retreat = 0;
    }
    switch (a.mode) {
        case 0: {   // walk to a place
            if (a.tx < 0) { a.mode = 2; break; }
            int ex = a.tx - a.x, ey = a.ty - a.y;
            if (std::abs(ex) + std::abs(ey) <= 2) { a.mode = 2; break; }
            if (!stepActor(a, towards(ex, ey), std::min(6, std::max(std::abs(ex), std::abs(ey)))))
                stepActor(a, (a.dir + (rand() % 2 ? 1 : 3)) % 4, 6);
            break;
        }
        case 1: {   // hostile
            int dist = std::abs(dx) + std::abs(dy);
            if (dist > 260) {   // lost you: back to its patrol, here
                a.anim = a.savedAnim; a.mode = a.savedMode == 1 ? 5 : a.savedMode;
                a.ax = a.x; a.ay = a.y; a.leg = 0; a.legLeft = 0;
                break;
            }
            if (a.retreat > 0) { a.retreat--; stepActor(a, (towards(dx, dy) + 2) % 4, 6); break; }
            int ty = a.type;
            if ((ty == 0x31 || ty == 0x3D || ty == 0x40) && dist >= 35 && (std::abs(dx) < 15 || std::abs(dy) < 15) &&
                a.cool == 0 && rand() % 256 < tab("missile", dangerLevel(), 32)) {
                a.dir = towards(dx, dy);
                gMissiles.push_back({a.x + 12, a.y + 10, a.dir, 40, a.power != 1 ? int((4 + rand() % 8) * a.power) : 0});
                Music::sfx(17);
                a.cool = 15;
                break;
            }
            if (dist < (a.giant ? 40 : 38)) {
                a.dir = towards(dx, dy);
                if (!a.giant && rand() % 256 < 24) { a.retreat = 4 + rand() % 8; break; }
                if (a.cool == 0 && rand() % 256 < 64) {
                    a.step = gAnims[a.anim].nf >= 3 ? 2 : (a.step ? 0 : 1);
                    a.cool = 4 + rand() % 4;
                    if (ty == 0x3F) { hurtPlayer(8 + rand() % 8); a.used = false; Music::sfx(4); break; }
                    hurtPlayer(int(((rand() % 8) | ((flags & 15) << 1)) * (a.giant ? 3 : 1) * a.power));
                }
            } else if (dist <= 72 && !a.giant && rand() % 256 >= (flags & 0x70) * 2) {
                a.retreat = 4 + rand() % 8;
            } else if (!stepActor(a, towards(dx, dy), 6)) {
                int alt = std::abs(dx) > std::abs(dy) ? (dy > 0 ? 2 : 0) : (dx > 0 ? 1 : 3);
                stepActor(a, alt, 6);
            }
            break;
        }
        case 2:     // stand; some figures fidget
            if (gAnims[a.anim].nf >= 3 && a.anim != 5 && a.anim != 7 && a.anim != 8 && rand() % 64 < 4)
                a.step = (a.step + 1) % gAnims[a.anim].nf;
            else if (gAnims[a.anim].nf == 2 && (a.anim == 9 || a.anim == 10 || a.anim == 11) && rand() % 64 < 4)
                a.step ^= 1;
            break;
        case 4: {   // wander near home
            int hx = a.ax - a.x, hy = a.ay - a.y;
            if (std::abs(hx) + std::abs(hy) > 255) stepActor(a, towards(hx, hy), 2);
            else if (rand() % 16 == 0 || !stepActor(a, a.dir, 2)) a.dir = rand() % 4;
            break;
        }
        case 5:     // walk about (a passer-by: an easy stroll)
            a.sub += 1.f;
            while (a.sub >= 1) {
                a.sub -= 1;
                if (rand() % 24 == 0 || !stepActor(a, a.dir, 1)) a.dir = (a.dir + (rand() % 3 == 0 ? 2 : rand() % 2 ? 1 : 3)) % 4;
            }
            break;
        case 6:     // on patrol, slowly, each kind in its own way, until you come near
            patrol(a);
            break;
        default: break;
    }
    if (!a.random && gTypes[a.type].sched.size() >= 3) runSchedule(a, false);
}

// ---- You ----
static bool heldObject(int id);
static int heroDamage() {
    static const int d[3] = {21, 16, 28};
    int v = d[gPlayer.hero % 3];
    if (gPeltBlessed && heldObject(PELT)) v = v * 3 / 2;   // the blessed pelt: half again
    if (gMight > 0) v = v * 3 / 2;                         // the magic pool's might
    return v;
}

static void eat() {
    if (gPlayer.food <= 0) return;
    gPlayer.food--;
    gPlayer.satiety += 42;
    say(msg("eat"));
}

static bool heldObject(int id);

static bool throwWeapon();
static void updateThrown();

static void fight() {
    if (gPlayer.cool > 0) return;
    if (gFrog > 0) { say("Ribbit."); gPlayer.cool = 6; return; }   // (the witch's doing)
    gPlayer.swing = 2;
    gPlayer.cool = 2 + rand() % 4;
    int tx = gPlayer.x + DX[gPlayer.dir] * 16, ty = gPlayer.y + DY[gPlayer.dir] * 16;
    bool hit = false, near = false;
    for (auto& a : gAct)
        if (a.used && sameRoom(a) && a.anim < 21 && std::abs(a.x + 12 - tx) < (a.giant ? 30 : 18) && std::abs(a.y + 12 - ty) < (a.giant ? 30 : 18)) {
            hurtActor(a, heroDamage());
            hit = near = true;
        }
    if (!near && throwWeapon()) return;   // nothing adjacent: throw instead
    Music::sfx(hit ? 3 : 17);
}

// Which building has a door here: its bottom row (going up) or its right column (going left).
static int doorBuilding(int pcx, int pcy, int d) {
    for (int i = 0; i < (int)gBuildings.size(); ++i) {
        const Building& b = gBuildings[i];
        if (!b.valid) continue;
        const BuildingType& t = BTYPES[b.type];
        int w = t.w * 4, h = t.h * 4;
        if (d == 0 && pcy - 2 == b.y + h - 1 && pcx > b.x && pcx < b.x + w) return i;
        if (d == 3 && pcx - 2 == b.x + w - 1 && pcy > b.y && pcy < b.y + h) return i;
    }
    return -1;
}

static int questFlagsNow();
static bool heldObject(int id);
static bool gGuestBoots = false;   // (co-op) a joined player's own boots, worn
static bool bootsOn() { return (gActive == 0 ? (questFlagsNow() & 0x20) != 0 : gGuestBoots) && heldObject(6); }   // worn (Use them), and still yours
// How much faster the boots make each hero (this port's own): the Valkyrie, light of foot, twice
// as fast; the Barbarian 1.8 times; the Knight, in his armour, 1.5 times.
static float bootsBoost() { static const float b[3] = {1.5f, 2.0f, 1.8f}; return b[gPlayer.hero % 3]; }
static bool heldObject(int id) {
    for (int o : gPlayer.objects) if (o == id) return true;
    return false;
}

// One step of 8 pixels, with the original's probe of the three cells two cells ahead.
static bool stepPlayer(int d) {
    if (gTrapHold > 0) return false;   // a bear trap has you
    int pcx = gPlayer.x >> 3, pcy = gPlayer.y >> 3;
    int cls[3];
    for (int k = 0; k < 3; ++k) {
        int cx = pcx + (d == 1 ? 2 : d == 3 ? -2 : k - 1);
        int cy = pcy + (d == 0 ? -2 : d == 2 ? 2 : k - 1);
        cls[k] = classAt(cx, cy);
    }
    bool solid = false, door = false, up = false, down = false;
    for (int c : cls) { solid |= c == 1 || c == 6; door |= c == 2; up |= c == 3; down |= c == 4; }
    if (gInside < 0 && !solid && door && (d == 0 || d == 3)) {
        int b = doorBuilding(pcx, pcy, d);
        if (b >= 0) {
            int type = gBuildings[b].type, key = dsb(0x2E59 + type);
            if (key == 127 || (key != 255 && !heldObject(key))) { say(msg("locked")); return false; }
            gInside = b;
            gFloor = tab("entryfloor", type, BTYPES[type].levels - 1);
            door = false;
            Music::sfx(16);
        }
    }
    if (gGhost) { solid = false; door = false; }
    if (!solid && door) {   // a door that is not a way into a house: the quest's doors
        int dcx = pcx + (d == 1 ? 2 : d == 3 ? -2 : 0), dcy = pcy + (d == 0 ? -2 : d == 2 ? 2 : 0);
        int r = doorRule(dcx, dcy, d);
        if (r == 2) return true;
        if (r == 1) door = false;
    }
    if (solid || door) return false;
    if ((up || down) && stairsRule(up)) return true;
    if (gInside >= 0 && (up || down)) {
        int levels = BTYPES[gBuildings[gInside].type].levels;
        gFloor = std::max(0, std::min(levels - 1, gFloor + (up ? -1 : 1)));
        Music::sfx(up ? 10 : 11);
    }
    if (gInside >= 0) {   // out through the doorway: its threshold at your back
        int type = gBuildings[gInside].type, ex = tab("exitdir", type, 2);
        if (d == ex) {
            bool sill = false;
            for (int k = -1; k <= 1; ++k) {
                int c = d == 2 ? classAt(pcx + k, pcy - 1) : classAt(pcx - 1, pcy + k);
                sill |= c == 5;
            }
            if (sill) { gInside = -1; Music::sfx(24); }
        }
    }
    gPlayer.x += DX[d] * 8;
    gPlayer.y += DY[d] * 8;
    gPlayer.phase = (gPlayer.phase + 1) % 4;
    if (gPlayer.phase % 2 == 0) Music::sfx(1);   // a footstep every second step
    return true;
}

static int gForceDir = -1;   // (screenshot tests) a direction held by script

// ---- Modern controls: move by the pixel, stop the moment you let go, turn on the spot ----
// Your footprint is the original's 24x24 (cells x-1..x+1 around (x>>3, y>>3) when x, y are on
// a cell): the box [x-8, x+16) x [y-8, y+16). The same cell classes decide: 1 and 6 block, a
// door (2) walked into going up or left takes you in, stairs (3, 4) change the floor once per
// visit, and stepping out of the building's rectangle takes you out.
static bool gOnStairs = false;
static bool gOtherDim = false;   // ds:8EF8: up the tower's stairs, in the realm beyond (Irial's)
static float gSubX = 0, gSubY = 0, gStepPx = 0;

static bool boxClass(int x, int y, int cls) {
    for (int cy = (y - 8) >> 3; cy <= (y + 15) >> 3; ++cy)
        for (int cx = (x - 8) >> 3; cx <= (x + 15) >> 3; ++cx)
            if (classAt(cx, cy) == cls) return true;
    return false;
}

// Ghost (debug): through walls and doors; the building you stand in is the one you are inside.
static bool ghostMove(int d) {
    gPlayer.x += DX[d]; gPlayer.y += DY[d];
    int b = buildingAt(gPlayer.x >> 3, gPlayer.y >> 3);
    if (b != gInside) { gInside = b; if (b >= 0) gFloor = tab("entryfloor", gBuildings[b].type, 1); }
    return true;
}

// Like the original, only what you step into matters: the cells a pixel's step brings into
// your footprint on its leading edge (none, while you stay within the same cells). What you
// already overlap - a roof behind you as you leave a house - never holds you back.
static bool leadClass(int x, int y, int d, int cls) {
    int nx = x + DX[d], ny = y + DY[d];
    if (d == 1 || d == 3) {
        int col = d == 1 ? (nx + 15) >> 3 : (nx - 8) >> 3, was = d == 1 ? (x + 15) >> 3 : (x - 8) >> 3;
        if (col == was) return false;
        for (int cy = (y - 8) >> 3; cy <= (y + 15) >> 3; ++cy) if (classAt(col, cy) == cls) return true;
    } else {
        int row = d == 2 ? (ny + 15) >> 3 : (ny - 8) >> 3, was = d == 2 ? (y + 15) >> 3 : (y - 8) >> 3;
        if (row == was) return false;
        for (int cx = (x - 8) >> 3; cx <= (x + 15) >> 3; ++cx) if (classAt(cx, row) == cls) return true;
    }
    return false;
}

// Could you take one pixel's step that way from (x, y)? (A door you can go in by counts as open.)
static bool canStep(int x, int y, int d) {
    if (leadClass(x, y, d, 1) || leadClass(x, y, d, 6)) return false;
    if (leadClass(x, y, d, 2)) return gInside < 0 && (d == 0 || d == 3);
    return true;
}

// Never stuck: if your footprint overlaps something solid, ease out to the nearest free spot.
static void unstick() {
    auto solid = [](int x, int y) { return boxClass(x, y, 1) || boxClass(x, y, 6) || (gInside >= 0 && boxClass(x, y, 2)); };
    if (gGhost || !solid(gPlayer.x, gPlayer.y)) return;
    for (int r = 1; r <= 24; ++r)
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                if (!solid(gPlayer.x + dx, gPlayer.y + dy)) { gPlayer.x += dx; gPlayer.y += dy; return; }
            }
}

static bool tryMovePixel(int d) {
    if (gTrapHold > 0) return false;   // a bear trap has you
    if (gGhost) return ghostMove(d);
    int nx = gPlayer.x + DX[d], ny = gPlayer.y + DY[d];
    int x0 = gPlayer.x, y0 = gPlayer.y;
    if (leadClass(x0, y0, d, 1) || leadClass(x0, y0, d, 6)) return false;
    if (leadClass(x0, y0, d, 2)) {
        int r = doorRule(d == 1 ? (nx + 15) >> 3 : d == 3 ? (nx - 8) >> 3 : nx >> 3,
                         d == 2 ? (ny + 15) >> 3 : d == 0 ? (ny - 8) >> 3 : ny >> 3, d);
        if (r == 2) return true;
        if (r == 1) goto through;
        if (gInside >= 0 || !(d == 0 || d == 3)) return false;
        // The door's building: the door cell is on its bottom row (going up) or right column (left).
        int cx = d == 0 ? nx >> 3 : (nx - 8) >> 3, cy = d == 0 ? (ny - 8) >> 3 : ny >> 3;
        int b = -1;
        for (int k = -1; k <= 2 && b < 0; ++k) {
            int tx = d == 0 ? cx + k : cx, ty = d == 0 ? cy : cy + k;
            if (classAt(tx, ty) == 2) b = buildingAt(tx, ty);
        }
        if (b < 0) return false;
        int type = gBuildings[b].type, key = dsb(0x2E59 + type);
        if (key == 127 || (key != 255 && !heldObject(key))) { if (gScroll.empty()) say(msg("locked")); return false; }
        gInside = b;
        gFloor = tab("entryfloor", type, BTYPES[type].levels - 1);
        gOnStairs = true;
        Music::sfx(16);
    }
through:
    gPlayer.x = nx; gPlayer.y = ny;
    if (gInside >= 0) unstick();
    nx = gPlayer.x; ny = gPlayer.y;
    if (gInside < 0 && gOtherDim) {   // Irial's realm: any stairs lead back to the tower (cs:68F0)
        bool st = boxClass(nx, ny, 3) || boxClass(nx, ny, 4);
        if (st && !gOnStairs && stairsRule(boxClass(nx, ny, 3))) { gOnStairs = true; return true; }
        gOnStairs = st;
    }
    if (gInside < 0 && inDungeon()) {   // the deeps: the stairs up lead out
        bool up = boxClass(nx, ny, 3);
        if (up && !gOnStairs && stairsRule(true)) { gOnStairs = true; return true; }
        gOnStairs = up;
    }
    if (gInside >= 0) {
        bool stairs = boxClass(nx, ny, 3) || boxClass(nx, ny, 4);
        if (stairs && !gOnStairs && stairsRule(boxClass(nx, ny, 3))) { gOnStairs = true; return true; }
        if (stairs && !gOnStairs) {
            int levels = BTYPES[gBuildings[gInside].type].levels, was = gFloor;
            gFloor = std::max(0, std::min(levels - 1, gFloor + (boxClass(nx, ny, 3) ? -1 : 1)));
            Music::sfx(gFloor < was ? 10 : 11);
            // The stairs on the next floor sit a little further on: carry on until you are clear.
            auto solid = [](int x, int y) { return boxClass(x, y, 1) || boxClass(x, y, 6); };
            int k = 0;
            while (solid(gPlayer.x, gPlayer.y) && k < 24) { gPlayer.x += DX[d]; gPlayer.y += DY[d]; ++k; }
            if (solid(gPlayer.x, gPlayer.y)) { gPlayer.x = nx; gPlayer.y = ny; gFloor = was; }
            nx = gPlayer.x; ny = gPlayer.y;
            stairs = boxClass(nx, ny, 3) || boxClass(nx, ny, 4);
        }
        gOnStairs = stairs;
        const Building& b = gBuildings[gInside];
        const BuildingType& t = BTYPES[b.type];
        int cx = nx >> 3, cy = ny >> 3;
        // Out only when walking the building's way out (as the original: ds:26AA, right or down) and
        // your middle has left it; walking in by the door you are briefly still outside its edge.
        bool out = cx < b.x || cy < b.y || cx >= b.x + t.w * 4 || cy >= b.y + t.h * 4;
        if (out && d == tab("exitdir", b.type, 2)) { gInside = -1; Music::sfx(24); }
    }
    return true;
}

// Held directions as a vector (diagonals allowed); returns false when nothing is held.
static bool heldVector(int& hx, int& hy) {
    static const Uint8 none[SDL_NUM_SCANCODES] = {};
    const Uint8* k = gActive == 0 ? SDL_GetKeyboardState(nullptr) : none;   // (the keyboard is the first player's)
    auto btn = [](SDL_GameControllerButton b) { return gPad && SDL_GameControllerGetButton(gPad, b); };
    float ax = gPad ? SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.f : 0;
    float ay = gPad ? SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.f : 0;
    hx = hy = 0;
    if (gForceDir >= 0) { hx = DX[gForceDir]; hy = DY[gForceDir]; return true; }
    if (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP] || btn(SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -0.4f) hy = -1;
    if (k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN] || btn(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > 0.4f) hy = 1;
    if (k[SDL_SCANCODE_A] || k[SDL_SCANCODE_LEFT] || btn(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -0.4f) hx = -1;
    if (k[SDL_SCANCODE_D] || k[SDL_SCANCODE_RIGHT] || btn(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > 0.4f) hx = 1;
    return hx || hy;
}

// Called every frame (not every tick) in modern mode: the original's walking speed, by the pixel.
static void modernMove(float dt) {
    int hx, hy;
    if (!heldVector(hx, hy)) { gPlayer.moving = false; gSubX = gSubY = 0; return; }
    // The original's 8 pixels a tick; in the boots, twice that (the original ran its whole loop
    // twice as often with them on and halved everyone else's steps: you went twice as fast).
    const float speed = 8 * 18.2065f * (bootsOn() ? bootsBoost() : 1.f) * hasteBoost();
    float f = (hx && hy) ? 0.7071f : 1.f;
    gPlayer.dir = hy < 0 ? 0 : hy > 0 ? 2 : hx > 0 ? 1 : 3;
    if (hx && !hy) gPlayer.dir = hx > 0 ? 1 : 3;
    gSubX += hx * speed * f * dt;
    gSubY += hy * speed * f * dt;
    bool moved = false;
    // Lining up with a doorway: blocked going one way with nothing pressed across it, slide
    // across (up to 24 px) toward the nearest place where the way is open.
    auto align = [&](int d, int budget) {
        int a = (d == 0 || d == 2) ? 1 : 0;           // the axis to slide along (1: x, 0: y)
        for (int k = 1; k <= 24; ++k)                  // a doorway's width
            for (int sgn : {-1, 1}) {
                int ox = a ? sgn * k : 0, oy = a ? 0 : sgn * k;
                bool clear = true;                     // the slide itself must be free
                for (int t = 1; t <= k && clear; ++t)
                    clear = canStep(gPlayer.x + (a ? sgn * (t - 1) : 0), gPlayer.y + (a ? 0 : sgn * (t - 1)), a ? (sgn > 0 ? 1 : 3) : (sgn > 0 ? 2 : 0));
                if (clear && canStep(gPlayer.x + ox, gPlayer.y + oy, d)) {
                    int sd = a ? (sgn > 0 ? 1 : 3) : (sgn > 0 ? 2 : 0);
                    for (int t = 0; t < std::min(k, budget); ++t) tryMovePixel(sd);
                    return true;
                }
            }
        return false;
    };
    while (std::fabs(gSubX) >= 1) {
        int d = gSubX > 0 ? 1 : 3; gSubX -= gSubX > 0 ? 1 : -1;
        if (tryMovePixel(d)) { moved = true; gStepPx++; }
        else { if (!hy && align(d, 3)) { moved = true; gStepPx++; } gSubX = 0; break; }
    }
    while (std::fabs(gSubY) >= 1) {
        int d = gSubY > 0 ? 2 : 0; gSubY -= gSubY > 0 ? 1 : -1;
        if (tryMovePixel(d)) { moved = true; gStepPx++; }
        else { if (!hx && align(d, 3)) { moved = true; gStepPx++; } gSubY = 0; break; }
    }
    gPlayer.moving = moved;
    if (gStepPx >= 8) {
        gStepPx -= 8;
        gPlayer.phase = (gPlayer.phase + 1) % 4;
        if (gPlayer.phase % 2 == 0) Music::sfx(1);   // a footstep every second step, as in the original
    }
    static float bumpWait = 0;   // walking into a wall: a bump now and then, not every frame
    bumpWait -= dt;
    if (!moved && bumpWait <= 0) { Music::sfx(5); bumpWait = 0.35f; }
}

static int heldDirection() {
    if (gForceDir >= 0) return gForceDir;
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    auto btn = [](SDL_GameControllerButton b) { return gPad && SDL_GameControllerGetButton(gPad, b); };
    float ax = gPad ? SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.f : 0;
    float ay = gPad ? SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.f : 0;
    if (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP] || btn(SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -0.5f) return 0;
    if (k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN] || btn(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > 0.5f) return 2;
    if (k[SDL_SCANCODE_A] || k[SDL_SCANCODE_LEFT] || btn(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -0.5f) return 3;
    if (k[SDL_SCANCODE_D] || k[SDL_SCANCODE_RIGHT] || btn(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > 0.5f) return 1;
    return -1;
}

// (Local co-op, coop.inc) Who plays, and which of you the globals hold just now.
static void activate(int k);
static int coopCount();
static bool coopIn(int k);
static int nearestPlayer(const Actor& a);
static void guestFall();

// One player's share of a tick: their blows, steps, hunger, and the world about them.
static void tickPlayer(bool first) {
    if (gPlayer.swing > 0) gPlayer.swing--;
    if (gPlayer.cool > 0) gPlayer.cool--;
    static float quick[3] = {0, 0, 0};   // the red potion: the sword's rest a fifth shorter
    float& q = quick[gActive % 3];
    if (gHaste > 0 && gPlayer.cool > 0 && (q += 0.25f) >= 1) { q -= 1; gPlayer.cool--; }   // 5 ticks' rest become 4
    if (gPlayer.hurt > 0) gPlayer.hurt--;
    // Walking; with glide on, you keep going the way you were until you stop or bump.
    // (Modern controls move in modernMove, every frame.)
    if (first) {
        int d = gModern || gDash ? -1 : heldDirection();
        if (d >= 0) gGliding = gGlide;
        else if (gGliding && !gModern) d = gPlayer.dir;
        if (!gModern) {
            gPlayer.moving = false;
            if (d >= 0) {
                gPlayer.dir = d;
                if (stepPlayer(d)) {   // the boots: extra steps, as many as the hero's boost gives
                    gPlayer.moving = true;
                    static float extra = 0;
                    extra += (bootsOn() ? bootsBoost() : 1.f) * hasteBoost() - 1;
                    for (; extra >= 1; extra -= 1) stepPlayer(d);
                }
                else { if (gGliding || gTicks % 4 == 0) Music::sfx(5); gGliding = false; }
            }
        }
    }
    // A new sector brings its people.
    int sec = sectorOf(gPlayer.x, gPlayer.y);
    if (sec != gSector) { gSector = sec; populateSector(); }
    // Food and health every 128 ticks.
    if (gTicks % 128 == 0) {
        if (gPlayer.satiety <= 0) {
            int before = gPlayer.hp; if (!gInvincible) gPlayer.hp--; noteHp(before); eat();
            if (gPlayer.hp <= 0) { gPlayer.hp = 0; if (first) gState = ST_DEAD; else guestFall(); }
        } else {
            if (!gPlayer.moving && gPlayer.hp < 192) gPlayer.hp++;
            gPlayer.satiety--;
            if (gPlayer.satiety < 21) { say(msg("starving")); eat(); }
            else if (gPlayer.satiety < 37) { say(msg("hungry")); eat(); }
        }
    }
    if (gTicks % 9 == 0) placeVisiblePeople();
    forestTick();
    trySpawn();
    giantTick();
    placedTick();
    updateThrown();
    if (gHealGlow > 0) gHealGlow--;
    if (!gScroll.empty() && ++gScrollTime > 110) {   // a page stays about six seconds
        gScrollTime = 0;
        if (scrollMore()) gScrollPage++; else gScroll.clear();
    }
}

static void gameTick() {
    gTicks++;
    int me = gActive;
    // Each of you (the first: the one who began the game; then any who joined).
    for (int k = 0; k < 3; ++k) if (coopIn(k)) { activate(k); tickPlayer(k == 0); }
    activate(0);
    if (gTicks % 1024 == 0) {   // the hour
        gHour = (gHour + 1) % 16;
        if (gCircletWait > 0) gCircletWait--;
        forestHour(1);
        if (gHour == 3) say(msg("hour3"));
        if (gHour == 7) say(msg("hour7"));
        if (gHour == 13) say(msg("hour13"));
    }
    questTick();
    // The creatures: each deals with whichever of you is nearest, in its room.
    for (auto& a : gAct) {
        if (!a.used) continue;
        if (coopCount() > 1) activate(nearestPlayer(a));
        updateActor(a);
    }
    activate(0);
    for (auto& sp : gSparks) sp.life--;
    gSparks.erase(std::remove_if(gSparks.begin(), gSparks.end(), [](const Spark& sp) { return sp.life <= 0; }), gSparks.end());
    for (auto& m : gMissiles) {
        for (int k = 0; k < 2 && m.life > 0; ++k) {
            m.x += DX[m.dir] * 4; m.y += DY[m.dir] * 4;
            int c = classAt(m.x >> 3, m.y >> 3);
            int cell = cellAt(m.x >> 3, m.y >> 3);
            bool overWater = m.kind == 1 && (cell == gSeaCell || (cell >= 160 && cell < 192));   // a sea monster's bolt skims the water
            if ((c == 1 || c == 2) && !overWater) { m.life = 0; break; }
            for (int p = 0; p < 3 && m.life > 0; ++p) {   // whichever of you it meets
                if (!coopIn(p)) continue;
                activate(p);
                if (std::abs(m.x - gPlayer.x) < 8 && std::abs(m.y - gPlayer.y) < 8) { hurtPlayer(m.dmg > 0 ? m.dmg : 4 + rand() % 8); m.life = 0; }
            }
            activate(0);
        }
        m.life--;
    }
    gMissiles.erase(std::remove_if(gMissiles.begin(), gMissiles.end(), [](const Missile& m) { return m.life <= 0; }), gMissiles.end());
    activate(me);
}

// ---- The commands on the stone (and their keys) ----
// Something to fight rather than talk to: a monster (the game's own list), anything that attacks
// on sight, any wandering creature but the passers-by, or anyone who has turned on you.
static bool isEnemy(const Actor& a) {
    if (a.mode == 1) return true;
    if (a.random) return a.type != 0x40;
    return isMonster(a.type) || (gStatFlags[gTypes[std::min(a.type, 70)].stat] & 0x80);
}
static std::vector<int> peopleNear() {
    std::vector<int> out;
    for (int i = 0; i < MAX_ACTORS; ++i) {
        const Actor& a = gAct[i];
        if (!a.used || !sameRoom(a) || a.anim >= 21 || isEnemy(a)) continue;
        if (std::abs(a.x + 12 - gPlayer.x) < 48 && std::abs(a.y + 12 - gPlayer.y) < 40) out.push_back(i);
    }
    std::sort(out.begin(), out.end(), [](int p, int q) {
        auto d = [](int i) { return std::abs(gAct[i].x + 12 - gPlayer.x) + std::abs(gAct[i].y + 12 - gPlayer.y); };
        return d(p) < d(q);
    });
    return out;
}

// A small list on the scroll (the innkeeper's offer, the disk's options).
static std::vector<std::pair<std::string, int>> gChoices;
static int gChoiceSel = 0, gChoiceFor = -1;   // gChoiceFor: which actor (innkeeper) or -2 options

static void saveGame();
static bool loadGame();

// ---- What the townsfolk say (data/townsfolk.txt) ----
// Rumours by place and by how far the quest has gone, each in a version for the Knight, the
// Valkyrie and the Barbarian. A person keeps to one rumour until the quest moves on.
struct Rumour { std::string say[3]; };
static std::map<std::string, std::vector<Rumour>> gRumours;   // "place stage" -> rumours

static void loadRumours() {
    auto it = gPak.find("data/townsfolk.txt");
    if (it == gPak.end()) return;
    std::string cur, line;
    std::string txt(it->second.begin(), it->second.end());
    size_t p = 0;
    while (p <= txt.size()) {
        size_t e = txt.find('\n', p); if (e == std::string::npos) e = txt.size();
        line = txt.substr(p, e - p); p = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > 1 && line[0] == '@') { cur = line.substr(1); continue; }
        if (cur.empty() || line.size() < 3 || line[1] != ':') continue;
        int h = line[0] == 'K' ? 0 : line[0] == 'V' ? 1 : line[0] == 'B' ? 2 : -1;
        if (h < 0) continue;
        auto& v = gRumours[cur];
        if (h == 0 || v.empty()) v.push_back({});
        v.back().say[h] = line.substr(line[2] == ' ' ? 3 : 2);
    }
}

// The quest's stage, by the original's own measure of how far you have come (its score levels).
static int questStage() {
    long s = gPlayer.score;
    return s < 5000 ? 0 : s < 20000 ? 1 : s < 90000 ? 2 : 3;
}
static const char* placeOf(int px, int py) {
    switch (tab("sectorgroup", sectorOf(px, py), 255)) {
        case 0: return "eralan";
        case 7: return "lankwell";
        case 6: return "rhyder";
        case 1: return "treela";
        case 4: return "hampton";
        case 5: return "ganestor";
        default: return "country";
    }
}
static std::string rumourFor(const Actor& a) {
    std::string key = std::string(placeOf(a.x, a.y)) + " " + std::to_string(questStage());
    auto it = gRumours.find(key);
    if (it == gRumours.end() || it->second.empty()) return "";
    unsigned id = a.random ? a.seed : 0x9E3779B9u * (unsigned)(a.type + 1);
    unsigned h = (id ^ (unsigned)questStage() * 2654435761u) * 2246822519u;
    const Rumour& r = it->second[(h >> 7) % it->second.size()];
    return r.say[gPlayer.hero % 3];
}

#include "quest.inc"
#include "forest.inc"
#include "poi.inc"

static void doOptions() {
    char sc[48];
    snprintf(sc, sizeof sc, "Score %ld", gPlayer.score);
    gChoices = {{sc, 10}, {"Save game", 11}, {"Load game", 12}, {"Pause", 13},
                {"Settings", 15}, {"Leave", 16}};
    gChoiceSel = 0; gChoiceFor = -2;
}

static int gInvisibleTicks() { return gInvisible; }
