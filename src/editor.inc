// The map editor (Settings, Map editor). It edits a layer over the original map, never the
// game's files: painted 4x4-cell blocks (a TILE4 entry each) and hidden blocks, kept in
// data/mapedits.txt (native: in the project folder; browser: its storage, and downloaded on save).
//   Arrow keys / WASD: move (Shift: faster)    Mouse wheel, + / -: zoom
//   1 Paint  2 Hide  3 Unhide  4 Erase         [ ]: brush 4, 16 or 64 cells
//   Right click or P: pick up the 16x16 patch under the cursor (what Paint lays down)
//   Left button: paint as you drag; with Shift: drag out a rectangle
//   Z: undo   Ctrl+S: save   Esc: save and leave   R twice: back to the original map
//   Gamepad: left stick move, right stick zoom, D-pad step, A paint (hold), X pick, Y next tool,
//   LB/RB brush, Back rectangle (A, then A again), B undo, Start save and leave.
// Edges: after painting, the blocks along the edge of what was painted are refitted with the tiles
// the original map uses where such land meets its neighbours (learned from the map itself).
// Each save first keeps the previous edits (data/mapedits-backups/, or in the browser's storage).

#ifdef __EMSCRIPTEN__
static const char* EDITS_PATH = "/save/mapedits.txt";
#else
static const char* EDITS_PATH = "data/mapedits.txt";
#endif

static float gEdX = 0, gEdY = 0, gEdZoom = 0.5f;   // the editor's view: centre (px) and zoom
static int gEdTool = 1, gEdBrush = 16;              // tool; brush size in cells
static int gEdPick[16];                             // the picked 16x16 patch: 4x4 TILE4 entries
static bool gEdPicked = false, gEdDirty = false;
static int gEdPickSolid = 0;                        // of the patch's 256 cells, how many block travel
static int gEdMouseX = 0, gEdMouseY = 0;            // the pointer, screen pixels
static bool gEdDown = false, gEdRect = false;
static int gEdRectX = 0, gEdRectY = 0;              // where a rectangle began (cells)
struct EdChange { int block, paint, hide; };
static std::vector<std::vector<EdChange>> gEdUndo;
static State gEdBack = ST_TITLE;
static bool gEdPadRect = false, gEdRevertAsk = false;
static bool gUseEdits = true;   // map edits are always used
// The game's 11 tunes (MUSIC/*.M), and what each goes with.
static const char* TUNES[11] = {"title1", "creat1", "creat2", "creat3", "creat4", "creat5", "creat6", "creat7", "creat8", "end1", "end2"};
static const char* TUNE_NAMES[11] = {"Title", "Story 1: the High King", "Story 2: the barbarians", "Story 3: the wizards",
                                     "Story 4: the walled towns", "Story 5: Eralan", "Story 6: the Council", "Story 7: the summons",
                                     "The tavern (choose your hero)", "Ending 1", "Ending 2"};
// ---- Music areas: rectangles of the map with a tune of their own ("none": silence) ----
struct EdMusic { int x0, y0, x1, y1; std::string tune; };   // blocks, inclusive
static std::vector<EdMusic> gMusicAreas;
// Creatures and things the edits place (C cx cy type, O cx cy id): the dungeons' monsters and treasure.
static std::vector<PlacedCreature> gPlacedC;
static std::vector<PlacedObject> gPlacedO;
static const std::vector<PlacedCreature>& placedCreatures() { return gPlacedC; }
static const std::vector<PlacedObject>& placedObjects() { return gPlacedO; }
static bool gEdTuneChoosing = false; static int gEdTuneSel = 0; static EdMusic gEdNewMusic;
static bool gEdHelp = false;
static std::string musicAreaAt(int cx, int cy) {
    for (size_t i = gMusicAreas.size(); i-- > 0;) {
        auto& m = gMusicAreas[i];
        if (cx >= m.x0 * 4 && cy >= m.y0 * 4 && cx < (m.x1 + 1) * 4 && cy < (m.y1 + 1) * 4) return m.tune;
    }
    return "";
}
static const char* tuneName(const std::string& t) {
    for (int i = 0; i < 11; ++i) if (t == TUNES[i]) return TUNE_NAMES[i];
    return "Silence";
}
static bool edChoosingTune() { return gEdTuneChoosing; }
static std::string edChosenTune() { return gEdTuneSel < 11 ? TUNES[gEdTuneSel] : ""; }

// ---- Dungeons: labelled areas and the doors that join them to the world ----
// A label names an area of the map (a rectangle of blocks) as part of a dungeon: say, "Dragon's
// Lair". Several rectangles may share a name. A door is a cell: one inside an area of its dungeon
// is the way in (where you arrive) and out; one outside it is the entrance in the world. Walking
// onto an entrance takes you to the inside door of the same name; onto the inside door, back out.
struct EdLabel { int x0, y0, x1, y1; std::string name; };   // blocks, inclusive
struct EdDoor { int cx, cy; std::string name; };
static std::vector<EdLabel> gLabels;
static std::vector<EdDoor> gDoors;
// Points of interest (tool 6): a cell, a unique id and a note of what is meant to go there - for
// building things later ("at POI-3, a cave entrance"). Not seen in play.
struct EdPoi { int cx, cy; std::string id, text; };
static std::vector<EdPoi> gPois;
static bool gPoiOpen = false;               // the point's window: typing its note
static int gPoiIdx = -1, gPoiCx = 0, gPoiCy = 0;   // which point (-1: a new one, at gPoiCx, gPoiCy)
static std::string gPoiId, gPoiTyped;
static int gPoiBtn[3][4];                   // the window's buttons on screen: Save, Cancel, Delete (x, y, w, h)
static std::string gEdName;                  // the dungeon new doors belong to
static bool gEdNaming = false;               // typing a label's name
static std::string gEdTyped;
static EdLabel gEdNewLabel;
static std::string gEdMsg; static float gEdMsgT = 0;
static void edSay(const std::string& m) { gEdMsg = m; gEdMsgT = 3; }
static bool inLabel(const std::string& name, int cx, int cy) {
    for (auto& l : gLabels)
        if (l.name == name && cx >= l.x0 * 4 && cy >= l.y0 * 4 && cx < (l.x1 + 1) * 4 && cy < (l.y1 + 1) * 4) return true;
    return false;
}
static const EdLabel* labelAt(int cx, int cy) {
    for (auto& l : gLabels)
        if (cx >= l.x0 * 4 && cy >= l.y0 * 4 && cx < (l.x1 + 1) * 4 && cy < (l.y1 + 1) * 4) return &l;
    return nullptr;
}
static bool inAnyDungeon(int cx, int cy) { return labelAt(cx, cy) != nullptr; }
static bool inMadeDungeon() { return gInside < 0 && inAnyDungeon(gPlayer.x >> 3, gPlayer.y >> 3); }
static std::vector<std::string> labelNames() {
    std::vector<std::string> n;
    for (auto& l : gLabels) if (std::find(n.begin(), n.end(), l.name) == n.end()) n.push_back(l.name);
    return n;
}

// ---- Caves: carved with the cave tiles ----
// The corners of blocks carry rock (1) or floor (2); each block shows the cave tile for its four
// corners (tiles 0..15 by which corners are rock), so walls, corners and inner corners follow.
static std::vector<uint8_t> gCaveV;          // (EB+1) x (EB+1) block corners: 0 none, 1 rock, 2 floor
static int caveTileOf(int t) { return gCaveBase >= 0 && t >= gCaveBase && t < gCaveBase + gCaveCount ? t - gCaveBase : -1; }
static void caveFromPaint() {   // the corners, read back from the cave tiles already painted
    gCaveV.assign((EB + 1) * (EB + 1), 0);
    for (int b = 0; b < EB * EB; ++b) {
        int k = caveTileOf(gPaint[b]);
        if (k < 0) continue;
        int m = k < 16 ? k : k == 16 ? 0 : k == 17 ? 12 : -1;
        if (m < 0) continue;
        int bx = b % EB, by = b / EB;
        int v[4] = {by * (EB + 1) + bx, by * (EB + 1) + bx + 1, (by + 1) * (EB + 1) + bx, (by + 1) * (EB + 1) + bx + 1};
        for (int i = 0; i < 4; ++i) if (!gCaveV[v[i]]) gCaveV[v[i]] = (m >> i) & 1 ? 1 : 2;
    }
}

static std::string gEdPath = EDITS_PATH;   // the edits file in use (native: saved back to it)
static void poiApplyMap();
static void coopRegroup();
static bool gOnDoor = false;   // standing on a door (stepped on, or arrived by): it waits till you step off
static void updateCam();
static void loadEdits() {
    std::fill(gPaint.begin(), gPaint.end(), -1);
    std::fill(gHide.begin(), gHide.end(), 0);
    gLabels.clear(); gDoors.clear(); gMusicAreas.clear(); gPlacedC.clear(); gPlacedO.clear(); gPois.clear();
    if (!gUseEdits) { zoneHidden(); return; }   // the original map, untouched
    std::string txt;
    std::string path = EDITS_PATH;
#ifndef __EMSCRIPTEN__
    // The newest of data/mapedits.txt and any mapedits*.txt in data/ or the project folder (say,
    // mapedits01.txt you are working on); saving goes back into that same file.
    {
        time_t best = 0;
        for (const char* dir : {"data", "."})
            if (DIR* d = opendir(dir)) {
                while (dirent* e = readdir(d)) {
                    std::string n = e->d_name;
                    if (n.rfind("mapedits", 0) != 0 || n.size() < 4 || n.substr(n.size() - 4) != ".txt") continue;
                    std::string full = std::string(dir) + "/" + n;
                    struct stat st;
                    if (stat(full.c_str(), &st) == 0 && st.st_mtime > best) { best = st.st_mtime; path = full; }
                }
                closedir(d);
            }
        if (const char* t = getenv("TOL_EDITS")) path = t;   // (tests: another edits file)
        gEdPath = path;
    }
#endif
#ifdef __EMSCRIPTEN__
    {   // The browser: the newer of its stored edits and those built into the game is used (each
        // save is stamped "# saved <time>"; an older stored copy is kept as a backup and replaced).
        auto& d = pakFile("data/mapedits.txt");
        auto stamp = [](const std::string& t) { long long v = 0; size_t k = t.find("# saved "); if (k != std::string::npos) v = atoll(t.c_str() + k + 8); return v; };
        std::string mine;
        if (FILE* f = fopen(EDITS_PATH, "rb")) { char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) mine.append(buf, n); fclose(f); }
        std::string shipped(d.begin(), d.end());
        if (!shipped.empty() && (mine.empty() || stamp(mine) < stamp(shipped))) {
            if (!mine.empty()) rename(EDITS_PATH, "/save/mapedits.bak-before-update");
            if (FILE* f = fopen(EDITS_PATH, "wb")) { fwrite(d.data(), 1, d.size(), f); fclose(f); }
            EM_ASM({ FS.syncfs(false, function(err) {}); });
        }
    }
#endif
    if (FILE* f = fopen(path.c_str(), "rb")) {   // your own edits first
        char buf[4096]; size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) txt.append(buf, n);
        fclose(f);
    } else {                                    // else those that came with the build
        auto& d = pakFile("data/mapedits.txt");
        txt.assign(d.begin(), d.end());
    }
    size_t p = 0;
    while (p < txt.size()) {
        size_t e = txt.find('\n', p); if (e == std::string::npos) e = txt.size();
        std::string l = txt.substr(p, e - p); p = e + 1;
        int x, y, v, w, h;
        if (sscanf(l.c_str(), "P %d %d %d", &x, &y, &v) == 3 && x >= 0 && y >= 0 && x < EB && y < EB) gPaint[y * EB + x] = (int16_t)v;
        else if (sscanf(l.c_str(), "H %d %d %d %d", &x, &y, &w, &h) == 4)
            for (int j = y; j < y + h && j < EB; ++j) for (int i = x; i < x + w && i < EB; ++i) gHide[j * EB + i] = 1;
        else if (int n = 0; sscanf(l.c_str(), "L %d %d %d %d %n", &x, &y, &w, &h, &n) == 4 && n > 0)
            gLabels.push_back({x, y, w, h, l.substr(n)});
        else if (int n2 = 0; sscanf(l.c_str(), "D %d %d %n", &x, &y, &n2) == 2 && n2 > 0)
            gDoors.push_back({x, y, l.substr(n2)});
        else if (char tn[16] = {0}; sscanf(l.c_str(), "M %d %d %d %d %15s", &x, &y, &w, &h, tn) == 5)
            gMusicAreas.push_back({x, y, w, h, tn});
        else if (sscanf(l.c_str(), "C %d %d %d", &x, &y, &v) == 3) gPlacedC.push_back({x, y, v});
        else if (sscanf(l.c_str(), "O %d %d %d", &x, &y, &v) == 3) gPlacedO.push_back({x, y, v});
        else if (l.size() > 2 && l[0] == 'I' && l[1] == ' ') {   // a point of interest: I cx cy id note
            char id[64] = {0}; int n3 = 0;
            if (sscanf(l.c_str(), "I %d %d %63s%n", &x, &y, id, &n3) >= 3) {
                std::string t = n3 > 0 ? l.substr(n3) : "";
                while (!t.empty() && t[0] == ' ') t.erase(0, 1);
                while (!t.empty() && (t.back() == '\r' || t.back() == ' ')) t.pop_back();
                gPois.push_back({x, y, id, t});
            }
        }
    }
    if (gEdName.empty() && !gLabels.empty()) gEdName = gLabels.back().name;
    poiApplyMap();   // the points of interest's dungeons, doors and props (poimap.inc)
    zoneHidden();
}

static void saveEdits() {
    std::string out = "# saved " + std::to_string((long long)time(nullptr)) + "\n"
                      "# Map edits (Times of Lore port): P x y tile = 4x4-cell block painted with TILE4 entry tile;\n"
                      "# H x y w h = blocks hidden until you are inside them. Blocks: cell / 4.\n"
                      "# L x0 y0 x1 y1 name = a dungeon's area (blocks); D cx cy name = a door of that dungeon (cell).\n"
                      "# I cx cy id note = a point of interest (cell): something to be made there.\n";
    char line[64];
    for (int i = 0; i < EB * EB; ++i)
        if (gPaint[i] >= 0) { snprintf(line, sizeof line, "P %d %d %d\n", i % EB, i / EB, gPaint[i]); out += line; }
    for (int y = 0; y < EB; ++y)   // hidden blocks as runs along each row
        for (int x = 0; x < EB;) {
            if (!gHide[y * EB + x]) { ++x; continue; }
            int s = x;
            while (x < EB && gHide[y * EB + x]) ++x;
            snprintf(line, sizeof line, "H %d %d %d 1\n", s, y, x - s); out += line;
        }
    for (auto& l : gLabels) { snprintf(line, sizeof line, "L %d %d %d %d ", l.x0, l.y0, l.x1, l.y1); out += line + l.name + "\n"; }
    for (auto& d : gDoors) { snprintf(line, sizeof line, "D %d %d ", d.cx, d.cy); out += line + d.name + "\n"; }
    for (auto& m : gMusicAreas) { snprintf(line, sizeof line, "M %d %d %d %d %s\n", m.x0, m.y0, m.x1, m.y1, m.tune.c_str()); out += line; }
    for (auto& c : gPlacedC) { snprintf(line, sizeof line, "C %d %d %d\n", c.cx, c.cy, c.type); out += line; }
    for (auto& o : gPlacedO) { snprintf(line, sizeof line, "O %d %d %d\n", o.cx, o.cy, o.id); out += line; }
    for (auto& p : gPois) { snprintf(line, sizeof line, "I %d %d ", p.cx, p.cy); out += line + p.id + " " + p.text + "\n"; }
#ifndef __EMSCRIPTEN__
    { std::error_code ec; std::filesystem::create_directories("data", ec); }
    if (FILE* old = fopen(gEdPath.c_str(), "rb")) {   // keep what was there before
        { std::error_code ec; std::filesystem::create_directories("data/mapedits-backups", ec); }
        char name[96], when[32];
        time_t t = time(nullptr);
        strftime(when, sizeof when, "%Y%m%d-%H%M%S", localtime(&t));
        snprintf(name, sizeof name, "data/mapedits-backups/mapedits-%s.txt", when);
        if (FILE* b = fopen(name, "wb")) {
            char buf[4096]; size_t n;
            while ((n = fread(buf, 1, sizeof buf, old)) > 0) fwrite(buf, 1, n, b);
            fclose(b);
        }
        fclose(old);
    }
#else
    for (int i = 4; i >= 1; --i) {   // the browser keeps the last five
        std::string a = std::string("/save/mapedits.bak") + std::to_string(i), b = std::string("/save/mapedits.bak") + std::to_string(i + 1);
        rename(a.c_str(), b.c_str());
    }
    rename(EDITS_PATH, "/save/mapedits.bak1");
#endif
    if (FILE* f = fopen(gEdPath.c_str(), "wb")) { fwrite(out.data(), 1, out.size(), f); fclose(f); }
#ifdef __EMSCRIPTEN__
    EM_ASM({
        FS.syncfs(false, function(err) {});
        try {   // and hand the file over, to put in the project's data folder
            var d = FS.readFile(UTF8ToString($0));
            var a = document.createElement('a');
            a.href = URL.createObjectURL(new Blob([d], {type: 'text/plain'}));
            a.download = 'mapedits.txt';
            a.click();
        } catch (e) {}
    }, EDITS_PATH);
#endif
    gEdDirty = false;
    zoneHidden();
}

static void openEditor() {
    gBoundOn = false;   // (the editor sees everything)
    gEdBack = gState == ST_SETTINGS ? gSettingsBack : gState == ST_DEBUG ? gDebugBack : gState;
    gEdX = gPlayer.x ? gPlayer.x : 4640; gEdY = gPlayer.y ? gPlayer.y : 4464;
    gEdUndo.clear();
    caveFromPaint();
    gState = ST_EDITOR;
}
static void closeEditor() {
    if (gEdDirty) saveEdits();
    gState = gEdBack;
}

// Screen pixel -> world cell, in the editor's view.
static int edViewW() { return std::max(1, int(SW / gEdZoom)); }
static int edViewH() { return std::max(1, int(SH / gEdZoom)); }
static void edClamp() {   // the view stays over the world: no wrapping round
    gEdX = std::max(0.f, std::min(16384.f, gEdX));
    gEdY = std::max(0.f, std::min(16384.f, gEdY));
}
static void edCellAt(int sx, int sy, int& cx, int& cy) {
    float wx = gEdX - edViewW() / 2.f + sx * edViewW() / float(PW), wy = gEdY - edViewH() / 2.f + sy * edViewH() / float(PH);
    cx = int(std::floor(wx / 8)); cy = int(std::floor(wy / 8));
}

static void edPick(int cx, int cy) {   // the 16x16 patch under the cursor
    int bx0 = (cx >> 2) & ~3, by0 = (cy >> 2) & ~3;
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) {
            int b = ((by0 + j) & (EB - 1)) * EB + ((bx0 + i) & (EB - 1));
            gEdPick[j * 4 + i] = gPaint[b] >= 0 ? gPaint[b] : mapT4(bx0 + i, by0 + j);
        }
    gEdPicked = true;
    gEdPickSolid = 0;
    for (int k = 0; k < 16; ++k)
        for (int c = 0; c < 16; ++c) {
            int cell = gEdPick[k] >= 0 ? gT4[gEdPick[k] * 16 + c] : gSeaCell;
            gEdPickSolid += cellClass(cell) == 1;
        }
}

// ---- Smart edges ----
static std::vector<uint8_t> gAdjH, gAdjV;   // cell pairs seen side by side (left|right, top/bottom) on the original map
static std::vector<int> gT4Use;             // how often each TILE4 entry is used on the original map
// Whole tiles seen side by side on the original map (left|right, top/bottom), with how often:
// the map's own way of joining, say, a mountain's edge to grass.
static std::unordered_map<uint32_t, int> gPairH, gPairV;
static int pairCount(const std::unordered_map<uint32_t, int>& m, int a, int b) {
    if (a < 0 || b < 0) return 0;
    auto it = m.find(uint32_t(a) << 16 | uint32_t(b));
    return it == m.end() ? 0 : it->second;
}
static void learnEdges() {
    if (!gAdjH.empty()) return;
    for (int by = 0; by < EB; ++by)
        for (int bx = 0; bx < EB; ++bx) {
            int t = mapT4(bx, by);
            if (t < 0) continue;
            if (bx + 1 < EB && mapT4(bx + 1, by) >= 0) gPairH[uint32_t(t) << 16 | uint32_t(mapT4(bx + 1, by))]++;
            if (by + 1 < EB && mapT4(bx, by + 1) >= 0) gPairV[uint32_t(t) << 16 | uint32_t(mapT4(bx, by + 1))]++;
        }
    gAdjH.assign(640 * 640 / 8 + 1, 0); gAdjV.assign(640 * 640 / 8 + 1, 0);
    gT4Use.assign(gT4.size() / 16, 0);
    auto cellOf = [](int bx, int by, int i, int j) {
        int t = mapT4(bx, by);
        return t < 0 ? gSeaCell : gT4[t * 16 + j * 4 + i];
    };
    auto mark = [](std::vector<uint8_t>& s, int a, int b) { if (a < 640 && b < 640) { int k = a * 640 + b; s[k >> 3] |= 1 << (k & 7); } };
    for (int by = 0; by < EB; ++by)
        for (int bx = 0; bx < EB; ++bx) {
            int t = mapT4(bx, by);
            if (t >= 0 && t < (int)gT4Use.size()) gT4Use[t]++;
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i) {
                    int c = cellOf(bx, by, i, j);
                    if (i < 3) mark(gAdjH, c, cellOf(bx, by, i + 1, j)); else if (bx + 1 < EB) mark(gAdjH, c, cellOf(bx + 1, by, 0, j));
                    if (j < 3) mark(gAdjV, c, cellOf(bx, by, i, j + 1)); else if (by + 1 < EB) mark(gAdjV, c, cellOf(bx, by + 1, i, 0));
                }
        }
}
static bool adj(const std::vector<uint8_t>& s, int a, int b) {
    if (a >= 640 || b >= 640) return false;
    int k = a * 640 + b;
    return s[k >> 3] & (1 << (k & 7));
}
static int blockTile(int bx, int by) {
    if (bx < 0 || by < 0 || bx >= EB || by >= EB) return -1;
    int p = gPaint[by * EB + bx];
    return p >= 0 ? p : mapT4(bx, by);
}
static int tileCell(int t, int i, int j) { return t < 0 ? gSeaCell : gT4[t * 16 + j * 4 + i]; }
// How well tile t fits at a block. Each side counts most when the original map has these very
// two tiles side by side there (more when it does so often); failing that, by how many of the
// four cell pairs across that side the map has side by side.
static int fitScore(int t, int bx, int by) {
    int sc = 0, L = blockTile(bx - 1, by), R = blockTile(bx + 1, by), U = blockTile(bx, by - 1), D = blockTile(bx, by + 1);
    auto side = [&](int whole, int cells) { return whole > 0 ? 40 + std::min(20, whole) : cells * 4; };
    int cl = 0, cr = 0, cu = 0, cd = 0;
    for (int k = 0; k < 4; ++k) {
        cl += adj(gAdjH, tileCell(L, 3, k), tileCell(t, 0, k));
        cr += adj(gAdjH, tileCell(t, 3, k), tileCell(R, 0, k));
        cu += adj(gAdjV, tileCell(U, k, 3), tileCell(t, k, 0));
        cd += adj(gAdjV, tileCell(t, k, 3), tileCell(D, k, 0));
    }
    sc += side(pairCount(gPairH, L, t), cl) + side(pairCount(gPairH, t, R), cr);
    sc += side(pairCount(gPairV, U, t), cu) + side(pairCount(gPairV, t, D), cd);
    return sc;
}
static const int FIT_PERFECT = 4 * 60;
// After a stroke: refit the painted blocks that border unpainted (or differently painted) land.
static void smartEdges(const std::vector<int>& blocks, std::vector<EdChange>& undo) {
    learnEdges();
    std::vector<int> cand;
    for (int t = 0; t < (int)gT4Use.size(); ++t) if (gT4Use[t] > 0) cand.push_back(t);
    for (int pass = 0; pass < 3; ++pass)
        for (int b : blocks) {
            int bx = b % EB, by = b / EB, stamp = gEdPick[(by & 3) * 4 + (bx & 3)];
            bool edge = false;
            for (int k = 0; k < 4 && !edge; ++k) {
                int nx = bx + (k == 0) - (k == 1), ny = by + (k == 2) - (k == 3);
                if (nx < 0 || ny < 0 || nx >= EB || ny >= EB) continue;
                edge = std::find(blocks.begin(), blocks.end(), ny * EB + nx) == blocks.end();
            }
            if (!edge) { gPaint[b] = (int16_t)stamp; continue; }
            int best = stamp, bestSc = fitScore(stamp, bx, by);
            if (bestSc >= 4 * 40) continue;   // every side already joins as the map does somewhere
            // Only tiles made of what is here: the painted land's cells and those of the unpainted
            // land next to it (so mountains meeting grass get mountain-and-grass edges, never water).
            std::vector<char> allowed(640, 0), mine(640, 0);
            for (int k = 0; k < 16; ++k) { int pt = gEdPick[k]; if (pt >= 0) for (int c = 0; c < 16; ++c) mine[gT4[pt * 16 + c]] = allowed[gT4[pt * 16 + c]] = 1; }
            for (int k = 0; k < 4; ++k) {
                int nx = bx + (k == 0) - (k == 1), ny = by + (k == 2) - (k == 3);
                if (nx < 0 || ny < 0 || nx >= EB || ny >= EB) continue;
                int nt = mapT4(nx, ny);
                if (nt >= 0) for (int c = 0; c < 16; ++c) allowed[gT4[nt * 16 + c]] = 1;
            }
            int bestMine = 0;
            for (int c = 0; c < 16; ++c) bestMine += mine[gT4[stamp * 16 + c]];
            for (int t : cand) {
                bool ok = true; int m = 0;
                for (int c = 0; c < 16 && ok; ++c) { int v = gT4[t * 16 + c]; ok = allowed[v]; m += mine[v]; }
                if (!ok || m < 4) continue;   // must be mostly allowed land, and partly the land you paint
                int sc = fitScore(t, bx, by);
                if (sc > bestSc || (sc == bestSc && m > bestMine)) { best = t; bestSc = sc; bestMine = m; }
            }
            if (best != gPaint[b]) {
                undo.push_back({b, gPaint[b], gHide[b]});
                gPaint[b] = (int16_t)best;
            }
        }
}

// ---- Variants: the other tiles that could stand at a block ----
// The original has no rotated or mirrored tiles: a turned edge is a different tile of its own.
// So "turning" a block steps through the tiles made of the same kinds of land (its own and its
// neighbours'), best fitting first: the map's own corner and edge pieces for that spot.
static int gVarBlock = -1, gVarIdx = 0;
static std::vector<int> gVarList;
static void edVariant(int cx, int cy, int dir) {
    learnEdges();
    int bx = std::max(0, std::min(EB - 1, cx >> 2)), by = std::max(0, std::min(EB - 1, cy >> 2)), b = by * EB + bx;
    if (b != gVarBlock) {
        gVarBlock = b; gVarIdx = 0; gVarList.clear();
        int cur = blockTile(bx, by);
        std::vector<char> allowed(640, 0), mine(640, 0);
        if (cur >= 0) for (int c = 0; c < 16; ++c) mine[gT4[cur * 16 + c]] = allowed[gT4[cur * 16 + c]] = 1;
        for (int k = 0; k < 4; ++k) {
            int nt = blockTile(bx + (k == 0) - (k == 1), by + (k == 2) - (k == 3));
            if (nt >= 0) for (int c = 0; c < 16; ++c) allowed[gT4[nt * 16 + c]] = 1;
        }
        std::vector<std::pair<int, int>> ranked;
        for (int t = 0; t < (int)gT4Use.size(); ++t) {
            if (!gT4Use[t] && t != cur) continue;
            bool ok = true; int m = 0;
            for (int c = 0; c < 16 && ok; ++c) { int v = gT4[t * 16 + c]; ok = allowed[v]; m += mine[v]; }
            if (!ok || (m < 2 && t != cur)) continue;
            ranked.push_back({-(fitScore(t, bx, by) * 4 + m) + (t == cur ? -100000 : 0), t});
        }
        std::sort(ranked.begin(), ranked.end());
        for (auto& r : ranked) gVarList.push_back(r.second);
        if (gVarList.empty()) return;
    }
    if (gVarList.size() < 2) return;
    int n = (int)gVarList.size();
    gVarIdx = ((gVarIdx + dir) % n + n) % n;
    gEdUndo.push_back({{b, gPaint[b], gHide[b]}});
    gPaint[b] = (int16_t)gVarList[gVarIdx];
    gEdDirty = true;
}

static void edApplyBlocks(int bx0, int by0, int bx1, int by1) {
    gVarBlock = -1;
    std::vector<EdChange> undo;
    std::vector<int> painted;
    bx0 = std::max(0, bx0); by0 = std::max(0, by0); bx1 = std::min(EB - 1, bx1); by1 = std::min(EB - 1, by1);
    for (int by = by0; by <= by1; ++by)
        for (int bx = bx0; bx <= bx1; ++bx) {
            int b = by * EB + bx;
            if (gEdTool == 1 && gEdPicked) painted.push_back(b);
            EdChange c{b, gPaint[b], gHide[b]};
            if (gEdTool == 1 && gEdPicked) gPaint[b] = (int16_t)gEdPick[(by & 3) * 4 + (bx & 3)];
            else if (gEdTool == 2) gHide[b] = 1;
            else if (gEdTool == 3) gHide[b] = 0;
            else if (gEdTool == 4) { gPaint[b] = -1; gHide[b] = 0; }
            else if (gEdTool == 5 || gEdTool == 6) {   // cave: the block's corners become floor or rock
                if (gCaveV.empty()) caveFromPaint();
                uint8_t v = gEdTool == 5 ? 2 : 1;
                gCaveV[by * (EB + 1) + bx] = gCaveV[by * (EB + 1) + bx + 1] = v;
                gCaveV[(by + 1) * (EB + 1) + bx] = gCaveV[(by + 1) * (EB + 1) + bx + 1] = v;
            }
            if (c.paint != gPaint[b] || c.hide != gHide[b]) undo.push_back(c);
        }
    if ((gEdTool == 5 || gEdTool == 6) && gCaveBase >= 0)   // the cave's tiles, here and around
        for (int by = std::max(0, by0 - 1); by <= std::min(EB - 1, by1 + 1); ++by)
            for (int bx = std::max(0, bx0 - 1); bx <= std::min(EB - 1, bx1 + 1); ++bx) {
                int v[4] = {gCaveV[by * (EB + 1) + bx], gCaveV[by * (EB + 1) + bx + 1], gCaveV[(by + 1) * (EB + 1) + bx], gCaveV[(by + 1) * (EB + 1) + bx + 1]};
                if (!v[0] && !v[1] && !v[2] && !v[3]) continue;
                int m = 0;
                for (int i = 0; i < 4; ++i) if (v[i] != 2) m |= 1 << i;
                int b = by * EB + bx, cur = caveTileOf(gPaint[b]);
                int t = m == 0 ? ((bx * 7 + by * 13) % 5 == 0 && gCaveCount > 16 ? 16 : 0) : m;
                if (cur == 17 && m == 12) continue;   // an exit stays
                if (m == 0 && (cur == 0 || cur == 16)) continue;
                if (gPaint[b] == gCaveBase + t) continue;
                undo.push_back({b, gPaint[b], gHide[b]});
                gPaint[b] = (int16_t)(gCaveBase + t);
            }
    if (!painted.empty()) smartEdges(painted, undo);
    if (!undo.empty()) {
        if (!gEdUndo.empty() && gEdDown && !gEdRect) gEdUndo.back().insert(gEdUndo.back().end(), undo.begin(), undo.end());
        else gEdUndo.push_back(undo);
        gEdDirty = true;
    }
}
// A rectangle from corner to corner, snapped to the brush's grid (16 or 64 cells) for the big brushes.
static void edRectFill(int x0, int y0, int x1, int y1) {
    int g = gEdBrush >= 16 ? gEdBrush : 4;
    int lx = std::min(x0, x1), ly = std::min(y0, y1), hx = std::max(x0, x1), hy = std::max(y0, y1);
    lx = lx / g * g; ly = ly / g * g; hx = (hx / g + 1) * g - 1; hy = (hy / g + 1) * g - 1;
    edApplyBlocks(lx >> 2, ly >> 2, hx >> 2, hy >> 2);
}
static void edBrushAt(int cx, int cy) {
    int bs = gEdBrush / 4, bx = (cx >> 2) - bs / 2, by = (cy >> 2) - bs / 2;
    if (bs >= 4) { bx = ((cx >> 2) / 4) * 4 - (bs / 4 / 2) * 4; by = ((cy >> 2) / 4) * 4 - (bs / 4 / 2) * 4; }
    edApplyBlocks(bx, by, bx + bs - 1, by + bs - 1);
}

// ---- Points of interest (tool 6) ----
// Click on the map: a new point at that very cell (the brush's size does not matter), its window
// open to type what it is for. Click on a point already there: the same window, to change its note
// or delete it. Save keeps it; Cancel leaves things as they were.
static int edPoiNear(int cx, int cy) {   // the point under the pointer: within a cell, or 8 screen pixels
    float px = 8.f * PW / edViewW();     // a cell's size on screen
    int r = std::max(1, int(10 / px + 0.5f));
    int best = -1, bd = 1 << 30;
    for (int i = 0; i < (int)gPois.size(); ++i) {
        int d = std::max(std::abs(gPois[i].cx - cx), std::abs(gPois[i].cy - cy));
        if (d <= r && d < bd) { bd = d; best = i; }
    }
    return best;
}
static std::string edNewPoiId() {
    int n = 0;
    for (auto& p : gPois) if (p.id.rfind("POI-", 0) == 0) n = std::max(n, atoi(p.id.c_str() + 4));
    return "POI-" + std::to_string(n + 1);
}
static void edPoiAt(int cx, int cy) {
    gPoiIdx = edPoiNear(cx, cy);
    if (gPoiIdx >= 0) { gPoiId = gPois[gPoiIdx].id; gPoiTyped = gPois[gPoiIdx].text; gPoiCx = gPois[gPoiIdx].cx; gPoiCy = gPois[gPoiIdx].cy; }
    else { gPoiId = edNewPoiId(); gPoiTyped.clear(); gPoiCx = cx & 2047; gPoiCy = cy & 2047; }
    gPoiOpen = true;
    SDL_StartTextInput();
}
static void edPoiClose() { gPoiOpen = false; SDL_StopTextInput(); }
static void edPoiSave() {
    if (gPoiIdx >= 0 && gPoiIdx < (int)gPois.size()) gPois[gPoiIdx].text = gPoiTyped;
    else gPois.push_back({gPoiCx, gPoiCy, gPoiId, gPoiTyped});
    gEdDirty = true;
    edSay(gPoiId + " at " + std::to_string(gPoiCx) + "," + std::to_string(gPoiCy) + (gPoiIdx >= 0 ? " changed" : " placed"));
    edPoiClose();
}
static void edPoiDelete() {
    if (gPoiIdx >= 0 && gPoiIdx < (int)gPois.size()) { edSay(gPois[gPoiIdx].id + " deleted"); gPois.erase(gPois.begin() + gPoiIdx); gEdDirty = true; }
    edPoiClose();
}
static void edPoiKey(SDL_Keycode key) {
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    bool ctrl = k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RCTRL];
    if (key == SDLK_ESCAPE) edPoiClose();
    else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) edPoiSave();
    else if (key == SDLK_DELETE && (ctrl || gPoiTyped.empty())) edPoiDelete();
    else if (key == SDLK_BACKSPACE && !gPoiTyped.empty()) gPoiTyped.pop_back();
}
static bool edPoiClick(int mx, int my) {   // the window's buttons; true when the click was the window's
    if (!gPoiOpen) return false;
    for (int b = 0; b < 3; ++b) {
        int* r = gPoiBtn[b];
        if (mx >= r[0] && my >= r[1] && mx < r[0] + r[2] && my < r[1] + r[3]) {
            if (b == 0) edPoiSave(); else if (b == 1) edPoiClose(); else if (gPoiIdx >= 0) edPoiDelete();
            return true;
        }
    }
    return true;
}
static void editorKey(SDL_Keycode key);
static void edCaveTile(int dir) {   // the cave tiles, one by one, to Paint with
    if (gCaveCount <= 0) return;
    static int k = -1;
    k = ((k + dir) % gCaveCount + gCaveCount) % gCaveCount;
    for (int i = 0; i < 16; ++i) gEdPick[i] = gCaveBase + k;
    gEdPicked = true; gEdTool = 1; gEdBrush = 4;
    gEdPickSolid = 0;
    for (int c = 0; c < 16; ++c) gEdPickSolid += 16 * (cellClass(gT4[(gCaveBase + k) * 16 + c]) == 1);
    edSay("Cave tile " + std::to_string(k) + ": " + gCaveNames[k]);
}
static void edNextDungeon(int dir) {
    auto n = labelNames();
    if (n.empty()) { edSay("No dungeons yet: label an area first (7)"); return; }
    int i = int(std::find(n.begin(), n.end(), gEdName) - n.begin());
    if (i >= (int)n.size()) i = dir > 0 ? -1 : 0;
    gEdName = n[((i + dir) % (int)n.size() + (int)n.size()) % (int)n.size()];
    edSay("Dungeon: " + gEdName);
}
static void editorKey(SDL_Keycode key) {
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    bool ctrl = k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RCTRL];
    if (key == SDLK_s && ctrl) { saveEdits(); return; }
    if (gEdTuneChoosing) {   // which tune for the music area (it plays as you choose)
        if (key == SDLK_LEFT || key == SDLK_UP) gEdTuneSel = (gEdTuneSel + 11) % 12;
        if (key == SDLK_RIGHT || key == SDLK_DOWN) gEdTuneSel = (gEdTuneSel + 1) % 12;
        if (key == SDLK_ESCAPE) gEdTuneChoosing = false;
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
            gEdNewMusic.tune = gEdTuneSel < 11 ? TUNES[gEdTuneSel] : "none";
            gMusicAreas.push_back(gEdNewMusic);
            gEdTuneChoosing = false; gEdDirty = true;
            edSay(std::string("Music area: ") + tuneName(gEdNewMusic.tune));
        }
        return;
    }
    if (gPoiOpen) { edPoiKey(key); return; }
    if (key == SDLK_F1) { gEdHelp = !gEdHelp; return; }
    if (gEdHelp && key == SDLK_ESCAPE) { gEdHelp = false; return; }
    if (gEdNaming) {   // typing a dungeon's name
        if (key == SDLK_ESCAPE) { gEdNaming = false; SDL_StopTextInput(); return; }
        if (key == SDLK_BACKSPACE && !gEdTyped.empty()) gEdTyped.pop_back();
        if (key == SDLK_TAB) {   // the names already used, in turn
            auto n = labelNames();
            if (!n.empty()) { auto it = std::find(n.begin(), n.end(), gEdTyped); gEdTyped = it == n.end() || ++it == n.end() ? n[0] : *it; }
        }
        if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && !gEdTyped.empty()) {
            gEdNewLabel.name = gEdTyped;
            gLabels.push_back(gEdNewLabel);
            gEdName = gEdTyped;
            int t = gEdTool; gEdTool = 2;   // its area lies in darkness until you are inside it
            gEdUndo.push_back({});
            edApplyBlocks(gEdNewLabel.x0, gEdNewLabel.y0, gEdNewLabel.x1, gEdNewLabel.y1);
            gEdTool = t;
            zoneHidden();
            gEdDirty = true;
            gEdNaming = false; SDL_StopTextInput();
            edSay("Labelled: " + gEdName + ". Now place its doors (8).");
        }
        return;
    }
    if (key == SDLK_ESCAPE) { closeEditor(); return; }
    if (key == SDLK_5) { edSay("5 is free now (caves: paint with the cave tiles, C)"); return; }
    if (key >= SDLK_1 && key <= SDLK_9) gEdTool = key - SDLK_0;
    if (key == SDLK_TAB) { edNextDungeon(1); return; }   // which dungeon the doors are for
    if (key == SDLK_DELETE || key == SDLK_BACKSPACE) {   // remove the label (or door) under the pointer
        int cx, cy; edCellAt(gEdMouseX, gEdMouseY, cx, cy);
        if (int p = edPoiNear(cx, cy); p >= 0) { edSay(gPois[p].id + " deleted"); gPois.erase(gPois.begin() + p); gEdDirty = true; return; }
        for (size_t i = 0; i < gDoors.size(); ++i)
            if (std::abs(gDoors[i].cx - cx) <= 1 && std::abs(gDoors[i].cy - cy) <= 1) { edSay("Door removed"); gDoors.erase(gDoors.begin() + i); gEdDirty = true; return; }
        for (size_t i = gMusicAreas.size(); i-- > 0;) {
            auto& m = gMusicAreas[i];
            if (cx >= m.x0 * 4 && cy >= m.y0 * 4 && cx < (m.x1 + 1) * 4 && cy < (m.y1 + 1) * 4) {
                edSay(std::string("Music area removed: ") + tuneName(m.tune)); gMusicAreas.erase(gMusicAreas.begin() + i); gEdDirty = true; return;
            }
        }
        for (size_t i = gLabels.size(); i-- > 0;) {
            auto& l = gLabels[i];
            if (cx >= l.x0 * 4 && cy >= l.y0 * 4 && cx < (l.x1 + 1) * 4 && cy < (l.y1 + 1) * 4) {
                edSay("Label removed: " + l.name + " (its darkness stays: 3 Unhide)"); gLabels.erase(gLabels.begin() + i); gEdDirty = true; return;
            }
        }
        return;
    }
    if (key == SDLK_c) {   // the cave tiles (Shift: back)
        const Uint8* ks = SDL_GetKeyboardState(nullptr);
        edCaveTile(ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_RSHIFT] ? -1 : 1);
        return;
    }
    if (key == SDLK_LEFTBRACKET) gEdBrush = gEdBrush == 64 ? 16 : 4;
    if (key == SDLK_RIGHTBRACKET) gEdBrush = gEdBrush == 4 ? 16 : 64;
    if (key == SDLK_EQUALS || key == SDLK_PLUS || key == SDLK_KP_PLUS) gEdZoom = std::min(2.f, gEdZoom * 1.25f);
    if (key == SDLK_MINUS || key == SDLK_KP_MINUS) gEdZoom = std::max(0.015f, gEdZoom / 1.25f);
    if (key == SDLK_COMMA || key == SDLK_PERIOD) {   // turn the block under the pointer: its other tiles
        int cx, cy; edCellAt(gEdMouseX, gEdMouseY, cx, cy);
        edVariant(cx, cy, key == SDLK_PERIOD ? 1 : -1);
        return;
    }
    if (key == SDLK_i) {   // import: read an edits file
#ifdef __EMSCRIPTEN__
        EM_ASM({   // pick a file; it becomes your edits (the old ones kept as a backup)
            var inp = document.createElement('input');
            inp.type = 'file'; inp.accept = '.txt,text/plain';
            inp.onchange = function() {
                var f = inp.files[0]; if (!f) return;
                f.arrayBuffer().then(function(buf) {
                    try { FS.rename('/save/mapedits.txt', '/save/mapedits.bak1'); } catch (e) {}
                    FS.writeFile('/save/mapedits.txt', new Uint8Array(buf));
                    FS.syncfs(false, function(err) {});
                    Module.tolImported = 1;
                });
            };
            inp.click();
        });
#else
        loadEdits();   // (re)read data/mapedits.txt, or the newest mapedits*.txt
        gEdUndo.clear();
#endif
        return;
    }
    if (key == SDLK_g) {   // warp: the hero goes to the cell under the pointer, and the game goes on from there
        if (gEdBack != ST_PLAY && gEdBack != ST_TOWN) { edSay("Start or load a journey first, then warp (G)."); return; }
        int cx, cy; edCellAt(gEdMouseX, gEdMouseY, cx, cy);
        int saveIn = gInside, saveFl = gFloor;
        // On a building: inside it, on the floor its door opens onto (never up on its roof).
        int b = buildingAt(cx, cy);
        gInside = b; gFloor = b >= 0 ? tab("entryfloor", gBuildings[b].type, BTYPES[gBuildings[b].type].levels - 1) : 0;
        auto dark = [](int x, int y) {   // a cell drawn all black: the void between the deeps, not ground
            int c = mapCell(x, y);
            for (int j = 0; j < 8; ++j)
                for (int i = 0; i < 8; ++i) {
                    uint32_t p = c >= CAVE_CELL0 ? cavePixel(c, i, j) : gCellImg && c >= 0 && c < 640 ? gCellImg->px[((c / 40) * 8 + j) * gCellImg->w + (c % 40) * 8 + i] : 0;
                    if (p & 0xFFFFFF) return false;
                }
            return true;
        };
        auto stand = [&](int x, int y) {
            if (!heroFits(x, y) || buildingAt(x, y) != b) return false;
            int lit = 0;
            for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) lit += !dark(x + i, y + j);
            return !dark(x, y) && lit >= 6;
        };
        int best = 1 << 30, bx = cx, by = cy;
        for (int j = -24; j <= 24; ++j)
            for (int i = -24; i <= 24; ++i)
                if (i * i + j * j < best && stand(cx + i, cy + j)) { best = i * i + j * j; bx = cx + i; by = cy + j; }
        if (best == 1 << 30) { gInside = saveIn; gFloor = saveFl; edSay("Nowhere to stand near there: only rock, water or walls."); return; }
        gPlayer.x = bx * 8 + 4; gPlayer.y = by * 8 + 4;
        gOtherDim = bx >= 192 && bx < 256 && by >= 1216 && by < 1280;   // Irial's room among the stars
        gDungeon = !gOtherDim && !labelAt(bx, by) && bx < 256 && by >= 1024 && by < 1280;   // the deeps gSector = -1; gOnDoor = true;
        coopRegroup();   // any joined players come along
        closeEditor();
        updateCam();
        say("You find yourself at " + std::to_string(bx) + "," + std::to_string(by) + (b >= 0 ? ", indoors." : "."));
        return;
    }
    if (key == SDLK_r) {   // twice: everything back to the original map (the edits kept as a backup)
        if (!gEdRevertAsk) { gEdRevertAsk = true; return; }
        gEdRevertAsk = false;
        saveEdits();   // (keeps the current edits as the backup)
        std::fill(gPaint.begin(), gPaint.end(), -1);
        std::fill(gHide.begin(), gHide.end(), 0);
        gEdUndo.clear();
        saveEdits();
        return;
    }
    gEdRevertAsk = false;
    if (key == SDLK_p) { int cx, cy; edCellAt(gEdMouseX, gEdMouseY, cx, cy); edPick(cx, cy); }
    gVarBlock = -1;
    if (key == SDLK_z && !gEdUndo.empty()) {
        for (auto it = gEdUndo.back().rbegin(); it != gEdUndo.back().rend(); ++it) { gPaint[it->block] = (int16_t)it->paint; gHide[it->block] = (uint8_t)it->hide; }
        gEdUndo.pop_back();
        gEdDirty = true;
        zoneHidden();
    }
}

// A door here (or, if there is one, away with it), for the dungeon being worked on.
static void edDoorAt(int cx, int cy) {
    for (size_t i = 0; i < gDoors.size(); ++i)
        if (std::abs(gDoors[i].cx - cx) <= 1 && std::abs(gDoors[i].cy - cy) <= 1) { gDoors.erase(gDoors.begin() + i); gEdDirty = true; edSay("Door removed"); return; }
    if (gEdName.empty()) { edSay("Label a dungeon's area first (7), then place its doors."); return; }
    gDoors.push_back({cx, cy, gEdName});
    gEdDirty = true;
    edSay(std::string(inLabel(gEdName, cx, cy) ? "Inside door" : "Entrance") + " for " + gEdName);
}
// A label's rectangle drawn: now its name (snapped to blocks).
static void edStartLabel(int x0, int y0, int x1, int y1) {
    int g = gEdBrush >= 16 ? gEdBrush : 4;
    int lx = std::min(x0, x1) / g * g, ly = std::min(y0, y1) / g * g;
    int hx = (std::max(x0, x1) / g + 1) * g - 1, hy = (std::max(y0, y1) / g + 1) * g - 1;
    gEdNewLabel = {std::max(0, lx >> 2), std::max(0, ly >> 2), std::min(EB - 1, hx >> 2), std::min(EB - 1, hy >> 2), ""};
    gEdTyped = gEdName;
    gEdNaming = true;
    SDL_StartTextInput();
}
// A music area's rectangle drawn: now its tune.
static void edStartMusic(int x0, int y0, int x1, int y1) {
    int g = gEdBrush >= 16 ? gEdBrush : 4;
    int lx = std::min(x0, x1) / g * g, ly = std::min(y0, y1) / g * g;
    int hx = (std::max(x0, x1) / g + 1) * g - 1, hy = (std::max(y0, y1) / g + 1) * g - 1;
    gEdNewMusic = {std::max(0, lx >> 2), std::max(0, ly >> 2), std::min(EB - 1, hx >> 2), std::min(EB - 1, hy >> 2), ""};
    gEdTuneChoosing = true;
}
static void editorText(const char* t) {
    if (gPoiOpen) { for (const char* p = t; *p; ++p) if (*p >= 32 && *p < 127 && gPoiTyped.size() < 160) gPoiTyped += *p; return; }
    if (!gEdNaming) return;
    for (const char* p = t; *p; ++p) if (*p >= 32 && *p < 127 && gEdTyped.size() < 32) gEdTyped += *p;
}
static void editorMouse(const SDL_Event& ev) {
    if (ev.type == SDL_MOUSEMOTION) { gEdMouseX = ev.motion.x; gEdMouseY = ev.motion.y; }
    if (ev.type == SDL_MOUSEWHEEL) gEdZoom = std::max(0.015f, std::min(2.f, gEdZoom * (ev.wheel.y > 0 ? 1.15f : 1 / 1.15f)));
    int cx, cy;
    edCellAt(gEdMouseX, gEdMouseY, cx, cy);
    if (gPoiOpen) { if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) edPoiClick(ev.button.x, ev.button.y); return; }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_RIGHT) edPick(cx, cy);
    if (gEdNaming || gEdTuneChoosing) return;
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT && gEdTool == 6) { edPoiAt(cx, cy); return; }
    if (gEdTool == 6 || gEdTool == 5) return;
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT && gEdTool == 8) { edDoorAt(cx, cy); return; }
    if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT && gEdDown && (gEdTool == 7 || gEdTool == 9)) {
        gEdDown = false;
        if (!gEdUndo.empty() && gEdUndo.back().empty()) gEdUndo.pop_back();
        if (gEdTool == 7) edStartLabel(gEdRectX, gEdRectY, cx, cy); else edStartMusic(gEdRectX, gEdRectY, cx, cy);
        return;
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        const Uint8* k = SDL_GetKeyboardState(nullptr);
        gEdRect = k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT] || gEdTool == 7 || gEdTool == 9;
        gEdRectX = cx; gEdRectY = cy;
        gEdUndo.push_back({});
        gEdDown = true;
        if (!gEdRect) edBrushAt(cx, cy);
    }
    if (ev.type == SDL_MOUSEMOTION && gEdDown && !gEdRect) edBrushAt(cx, cy);
    if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT && gEdDown) {
        if (gEdRect) {
            gEdDown = false;   // one change for the whole rectangle
            edRectFill(gEdRectX, gEdRectY, cx, cy);
        }
        gEdDown = false;
        if (!gEdUndo.empty() && gEdUndo.back().empty()) gEdUndo.pop_back();
        zoneHidden();
    }
}

static void editorUpdate(float dt) {
#ifdef __EMSCRIPTEN__
    if (EM_ASM_INT({ var v = Module.tolImported || 0; Module.tolImported = 0; return v; })) { loadEdits(); gEdUndo.clear(); }
#endif
    if (gEdMsgT > 0) gEdMsgT -= dt;
    if (gEdNaming || gEdTuneChoosing || gPoiOpen) return;
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    float sp = (k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT] ? 1600 : 500) / gEdZoom * dt;
    if (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A]) gEdX -= sp;
    if (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D]) gEdX += sp;
    if (k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W]) gEdY -= sp;
    if (k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S]) gEdY += sp;
    if (gPad) {   // the gamepad: the cursor is the middle of the screen
        float lx = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.f;
        float ly = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.f;
        float ry = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.f;
        if (std::fabs(lx) > 0.2f) gEdX += lx * 700 / gEdZoom * dt;
        if (std::fabs(ly) > 0.2f) gEdY += ly * 700 / gEdZoom * dt;
        if (std::fabs(ry) > 0.25f) gEdZoom = std::max(0.015f, std::min(2.f, gEdZoom * std::pow(2.f, -ry * dt * 1.5f)));
        if (gLastPad) { gEdMouseX = PW / 2; gEdMouseY = PH / 2; }
        static bool ltWas = false, rtWas = false;   // the triggers turn the block under the cursor
        bool lt = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
        bool rt = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
        if (lt && !ltWas) { int cx, cy; edCellAt(PW / 2, PH / 2, cx, cy); edVariant(cx, cy, -1); }
        if (rt && !rtWas) { int cx, cy; edCellAt(PW / 2, PH / 2, cx, cy); edVariant(cx, cy, 1); }
        ltWas = lt; rtWas = rt;
        static float paintWait = 0;
        paintWait -= dt;
        if (SDL_GameControllerGetButton(gPad, SDL_CONTROLLER_BUTTON_A) && !gEdPadRect && paintWait <= 0 && gEdTool != 5 && gEdTool != 6 && gEdTool != 7 && gEdTool != 8 && gEdTool != 9 && !gEdNaming && !gEdTuneChoosing) {
            int cx, cy; edCellAt(PW / 2, PH / 2, cx, cy);
            gEdDown = true; edBrushAt(cx, cy); gEdDown = false;
            paintWait = 0.08f;
        }
    }
    edClamp();
}
static void editorPad(int b) {   // gamepad buttons in the editor
    int cx, cy; edCellAt(PW / 2, PH / 2, cx, cy);
    if (gPoiOpen) {   // the point's window: A save, B cancel, X delete
        if (b == SDL_CONTROLLER_BUTTON_A) edPoiSave();
        else if (b == SDL_CONTROLLER_BUTTON_B) edPoiClose();
        else if (b == SDL_CONTROLLER_BUTTON_X && gPoiIdx >= 0) edPoiDelete();
        return;
    }
    switch (b) {
        case SDL_CONTROLLER_BUTTON_A:
            if (gEdNaming || gEdTuneChoosing) { editorKey(SDLK_RETURN); break; }
            if (gEdTool == 9) {   // a music area: two corners, then its tune
                if (gEdRectX < 0 || !gEdPadRect) { gEdPadRect = true; gEdRectX = cx; gEdRectY = cy; }
                else { edStartMusic(gEdRectX, gEdRectY, cx, cy); gEdPadRect = false; gEdRectX = -1; }
                break;
            }
            if (gEdTool == 8) { edDoorAt(cx, cy); break; }
            if (gEdTool == 6) { edPoiAt(cx, cy); break; }
            if (gEdTool == 5) break;
            if (gEdTool == 7) {   // a label: two corners; its name, typed (or "Dungeon n" from the pad)
                if (gEdRectX < 0 || !gEdPadRect) { gEdPadRect = true; gEdRectX = cx; gEdRectY = cy; }
                else {
                    edStartLabel(gEdRectX, gEdRectY, cx, cy);
                    if (gEdTyped.empty()) gEdTyped = "Dungeon " + std::to_string(labelNames().size() + 1);
                    gEdPadRect = false; gEdRectX = -1;
                }
                break;
            }
            if (gEdPadRect) {   // the second corner: fill
                if (gEdRectX >= 0) { gEdUndo.push_back({}); edRectFill(gEdRectX, gEdRectY, cx, cy); gEdPadRect = false; gEdRectX = -1; zoneHidden(); }
                else { gEdRectX = cx; gEdRectY = cy; }
            } else gEdUndo.push_back({});
            break;
        case SDL_CONTROLLER_BUTTON_X: edPick(cx, cy); break;
        case SDL_CONTROLLER_BUTTON_Y: gEdTool = gEdTool % 9 + 1; if (gEdTool == 5) gEdTool = 6; break;
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: gEdPadRect = !gEdPadRect; gEdRectX = -1; break;   // a rectangle: A at each corner
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: { gEdMouseX = PW / 2; gEdMouseY = PH / 2; editorKey(SDLK_DELETE); break; }   // remove what is here
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: editorKey(SDLK_LEFTBRACKET); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: editorKey(SDLK_RIGHTBRACKET); break;
        case SDL_CONTROLLER_BUTTON_BACK: gEdHelp = !gEdHelp; break;
        case SDL_CONTROLLER_BUTTON_B: if (gEdNaming || gEdTuneChoosing) editorKey(SDLK_ESCAPE); else if (gEdHelp) gEdHelp = false; else editorKey(SDLK_z); break;
        case SDL_CONTROLLER_BUTTON_START: closeEditor(); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:   // cave tiles (or tunes, choosing)
            if (gEdTuneChoosing) editorKey(b == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? SDLK_LEFT : SDLK_RIGHT);
            else edCaveTile(b == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 1);
            break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: case SDL_CONTROLLER_BUTTON_DPAD_DOWN:      // which dungeon (or tunes, choosing)
            if (gEdTuneChoosing) editorKey(b == SDL_CONTROLLER_BUTTON_DPAD_UP ? SDLK_UP : SDLK_DOWN);
            else edNextDungeon(b == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 1);
            break;
        default: break;
    }
    if (!gEdUndo.empty() && gEdUndo.back().empty() && b != SDL_CONTROLLER_BUTTON_A) gEdUndo.pop_back();
}

static void drawEditor() {
    // The map as it stands (paint included), all of it lit; hidden blocks tinted so you can see them.
    int vw = edViewW(), vh = edViewH();
    edClamp();
    if (gEdZoom < 0.15f) {   // far out: one colour for each cell (its middle pixel), straight to the screen
        static std::vector<uint32_t> cellColour;
        if (cellColour.empty() && gCellImg) {
            cellColour.resize(640);
            for (int c = 0; c < 640; ++c) {
                uint32_t v = gCellImg->px[((c / 40) * 8 + 4) * gCellImg->w + (c % 40) * 8 + 3];
                cellColour[c] = v ? v : argb(0, 0, 0);
            }
        }
        float camX = gEdX - vw / 2.f, camY = gEdY - vh / 2.f;
        for (int y = 0; y < PH; ++y) {
            int wy = int(camY + y * vh / float(PH)) >> 3;
            uint32_t* out = &gFb[(size_t)y * PW];
            for (int x = 0; x < PW; ++x) {
                int wx = int(camX + x * vw / float(PW)) >> 3;
                if (wx < 0 || wy < 0 || wx >= 2048 || wy >= 2048) { out[x] = argb(40, 40, 48); continue; }
                int c = shownCell(cellAt(wx, wy));
                uint32_t v = c < (int)cellColour.size() ? cellColour[c] : c >= CAVE_CELL0 && c - CAVE_CELL0 < gCaveCount * 16 ? cavePixel(c, 3, 4) : 0;
                if (gHide[(wy >> 2) * EB + (wx >> 2)]) v = blend(v, argb(0, 0, 0), 150);
                out[x] = v | 0xFF000000u;
            }
        }
        goto overlay;
    }
    gWorldFb.assign((size_t)vw * vh, argb(0, 0, 0));
    gTarget = gWorldFb.data(); gTW = vw; gTH = vh; gTS = 1;
    {
    float camX = gEdX - vw / 2.f, camY = gEdY - vh / 2.f;
    int cx0 = int(std::floor(camX / 8)), cy0 = int(std::floor(camY / 8));
    int offX = -int(camX - cx0 * 8.f), offY = -int(camY - cy0 * 8.f);
    for (int j = 0; j < vh / 8 + 2; ++j)
        for (int i = 0; i < vw / 8 + 2; ++i) {
            int cx = cx0 + i, cy = cy0 + j;
            if (cx < 0 || cy < 0 || cx >= 2048 || cy >= 2048) { fill(i * 8 + offX, j * 8 + offY, 8, 8, argb(40, 40, 48)); continue; }
            drawCell(shownCell(cellAt(cx, cy)), i * 8 + offX, j * 8 + offY);
            if (gHide[((cy >> 2) & (EB - 1)) * EB + ((cx >> 2) & (EB - 1))]) fill(i * 8 + offX, j * 8 + offY, 8, 8, argb(0, 0, 0, 150));
        }
    gTarget = gFb.data(); gTW = SW; gTH = SH; gTS = RS;
    for (int y = 0; y < PH; ++y) {
        const uint32_t* row = &gWorldFb[(size_t)std::min(vh - 1, y * vh / PH) * vw];
        uint32_t* out = &gFb[(size_t)y * PW];
        for (int x = 0; x < PW; ++x) out[x] = row[std::min(vw - 1, x * vw / PW)];
    }
    }
overlay:
    // The brush (or the rectangle being drawn) under the pointer.
    int cx, cy;
    edCellAt(gEdMouseX, gEdMouseY, cx, cy);
    float camX = gEdX - vw / 2.f, camY = gEdY - vh / 2.f;
    auto cellToScreen = [&](int ccx, int ccy, int& sx, int& sy) { sx = int((ccx * 8 - camX) * PW / vw); sy = int((ccy * 8 - camY) * PH / vh); };
    int x0, y0, x1, y1;
    if ((gEdDown && gEdRect) || gEdPadRect) {   // the rectangle, snapped as it will be filled
        int g = gEdBrush >= 16 ? gEdBrush : 4;
        int lx = std::min(gEdRectX, cx) / g * g, ly = std::min(gEdRectY, cy) / g * g;
        int hx = (std::max(gEdRectX, cx) / g + 1) * g, hy = (std::max(gEdRectY, cy) / g + 1) * g;
        cellToScreen(lx, ly, x0, y0);
        cellToScreen(hx, hy, x1, y1);
    } else {
        int bs = gEdBrush, bx = (cx & ~3) - (bs / 4 / 2) * 4, by = (cy & ~3) - (bs / 4 / 2) * 4;
        if (bs >= 16) { bx = (cx & ~15) - (bs / 16 / 2) * 16; by = (cy & ~15) - (bs / 16 / 2) * 16; }
        cellToScreen(bx, by, x0, y0);
        cellToScreen(bx + bs, by + bs, x1, y1);
    }
    if (gEdTool == 6 && !gEdPadRect) {   // a point goes at this very cell: the cursor is that cell
        cellToScreen(cx, cy, x0, y0); cellToScreen(cx + 1, cy + 1, x1, y1);
        if (x1 - x0 < 6) { int mx = (x0 + x1) / 2, my = (y0 + y1) / 2; x0 = mx - 3; x1 = mx + 4; y0 = my - 3; y1 = my + 4; }
        fillFine((x0 + x1) / 2 - 14, (y0 + y1) / 2, 28, 1, argb(255, 150, 40)); fillFine((x0 + x1) / 2, (y0 + y1) / 2 - 14, 1, 28, argb(255, 150, 40));
    }
    uint32_t bc = gEdTool == 1 ? argb(255, 230, 120) : gEdTool == 4 ? argb(240, 90, 70) : argb(140, 200, 255);
    fillFine(x0, y0, x1 - x0, 2, bc); fillFine(x0, y1 - 2, x1 - x0, 2, bc);
    fillFine(x0, y0, 2, y1 - y0, bc); fillFine(x1 - 2, y0, 2, y1 - y0, bc);
    // Dungeons: their areas, names and doors.
    for (auto& l : gLabels) {
        int lx0, ly0, lx1, ly1;
        cellToScreen(l.x0 * 4, l.y0 * 4, lx0, ly0);
        cellToScreen((l.x1 + 1) * 4, (l.y1 + 1) * 4, lx1, ly1);
        uint32_t lc = l.name == gEdName ? argb(255, 120, 255) : argb(190, 90, 200);
        fillFine(lx0, ly0, lx1 - lx0, 2, lc); fillFine(lx0, ly1 - 2, lx1 - lx0, 2, lc);
        fillFine(lx0, ly0, 2, ly1 - ly0, lc); fillFine(lx1 - 2, ly0, 2, ly1 - ly0, lc);
        if (lx1 - lx0 > 40) textFine(lx0 + 6, ly0 + 4, l.name, lc);
    }
    for (auto& d : gDoors) {
        int dx, dy, dx1, dy1;
        cellToScreen(d.cx, d.cy, dx, dy);
        cellToScreen(d.cx + 1, d.cy + 1, dx1, dy1);
        int s = std::max(10, dx1 - dx);
        bool inside = inLabel(d.name, d.cx, d.cy);
        uint32_t dc = inside ? argb(120, 230, 255) : argb(255, 220, 90);
        fillFine(dx - 2, dy - 2, s + 4, s + 4, argb(0, 0, 0));
        fillFine(dx, dy, s, s, dc);
        if (gEdZoom > 0.2f) textFine(dx + s + 6, dy - 4, (inside ? "in: " : "entrance: ") + d.name, dc);
    }
    // The dungeons' creatures (red) and treasure (gold).
    for (auto& c : gPlacedC) { int px, py; cellToScreen(c.cx, c.cy, px, py); fillFine(px - 4, py - 4, 9, 9, argb(230, 60, 50)); }
    for (auto& o : gPlacedO) { int px, py; cellToScreen(o.cx, o.cy, px, py); fillFine(px - 5, py - 5, 11, 11, argb(255, 220, 60)); }
    // Points of interest: an orange pin, its id and (near enough) its note.
    for (auto& p : gPois) {
        int px, py, px1, py1;
        cellToScreen(p.cx, p.cy, px, py); cellToScreen(p.cx + 1, p.cy + 1, px1, py1);
        int mx = (px + px1) / 2, my = (py + py1) / 2;
        uint32_t pc = argb(255, 150, 40);
        for (int j = -9; j <= 9; ++j) { int w = 9 - std::abs(j); fillFine(mx - w - 2, my + j, 2 * w + 5, 1, argb(0, 0, 0)); }
        for (int j = -7; j <= 7; ++j) { int w = 7 - std::abs(j); fillFine(mx - w, my + j, 2 * w + 1, 1, pc); }
        fillFine(mx - 1, my - 1, 3, 3, argb(255, 255, 255));
        std::string t = p.id;
        if (gEdZoom > 0.12f && !p.text.empty()) t += ": " + (p.text.size() > 40 ? p.text.substr(0, 38) + "..." : p.text);
        fillFine(mx + 10, my - 15, textFineWidth(t) + 10, 30, argb(0, 0, 0, 170));
        textFine(mx + 14, my - 12, t, pc);
    }
    // Music areas: their outlines and tunes.
    for (auto& m : gMusicAreas) {
        int mx0, my0, mx1, my1;
        cellToScreen(m.x0 * 4, m.y0 * 4, mx0, my0);
        cellToScreen((m.x1 + 1) * 4, (m.y1 + 1) * 4, mx1, my1);
        uint32_t mc = argb(120, 240, 150);
        fillFine(mx0, my0, mx1 - mx0, 2, mc); fillFine(mx0, my1 - 2, mx1 - mx0, 2, mc);
        fillFine(mx0, my0, 2, my1 - my0, mc); fillFine(mx1 - 2, my0, 2, my1 - my0, mc);
        if (mx1 - mx0 > 40) textFine(mx0 + 6, my1 - 26, std::string("Music: ") + tuneName(m.tune), mc);
    }
    // The panel: just what matters now; F1 (or Back) for every control.
    static const char* tools[10] = {"", "Paint", "Hide", "Unhide", "Erase", "(free)", "Point of interest", "Label dungeon", "Door", "Music area"};
    panelFine(12, 12, 740, 150);
    textFine(28, 22, "Map editor", argb(255, 230, 140), 3);
    char b[160];
    snprintf(b, sizeof b, "Tool %d: %s    Brush %d    Zoom %.2f%s", gEdTool, tools[gEdTool], gEdBrush, gEdZoom, gEdDirty ? "   (not saved)" : "");
    textFine(28, 62, b, argb(230, 225, 210));
    snprintf(b, sizeof b, "Cell %d,%d   %s", cx & 2047, cy & 2047,
             !gEdPicked ? "right-click: pick a patch" : gEdPickSolid > 160 ? "patch blocks travel" : gEdPickSolid > 32 ? "patch partly passable" : "patch passable");
    textFine(28, 88, b, argb(190, 185, 170));
    snprintf(b, sizeof b, "Dungeon: %s", gEdName.empty() ? "none yet (tool 7)" : gEdName.c_str());
    textFine(28, 114, b, argb(255, 150, 255));
    textFine(420, 22, gLastPad ? "Back: all controls" : "F1: all controls", argb(150, 230, 255));
    if (gEdRevertAsk) textFine(28, 170, "R again: ALL edits go, back to the original map", argb(255, 120, 90));
    if (gEdPicked) {   // the picked patch, small
        for (int j = 0; j < 16; ++j)
            for (int i = 0; i < 16; ++i) {
                int t4 = gEdPick[(j / 4) * 4 + i / 4];
                int c = shownCell(gT4[t4 * 16 + (j & 3) * 4 + (i & 3)]);
                if (c >= CAVE_CELL0 && gCaveImg) {
                    for (int py = 0; py < 8; ++py) for (int px = 0; px < 8; ++px) putFine(670 + i * 4 + px / 2, 62 + j * 4 + py / 2, cavePixel(c, px, py));
                    continue;
                }
                if (!gCellImg || c >= 640) continue;
                for (int py = 0; py < 8; ++py)
                    for (int px = 0; px < 8; ++px) {
                        uint32_t v = gCellImg->px[((c / 40) * 8 + py) * gCellImg->w + (c % 40) * 8 + px];
                        if (v) putFine(670 + i * 4 + px / 2, 62 + j * 4 + py / 2, v);
                    }
            }
    }
    if (gEdTuneChoosing) {
        panelFine(PW / 2 - 360, PH / 2 - 90, 720, 180);
        textFine(PW / 2 - 330, PH / 2 - 70, "Tune for this music area (it plays now):", argb(255, 230, 140));
        textFine(PW / 2 - 330, PH / 2 - 26, std::string("< ") + (gEdTuneSel < 11 ? TUNE_NAMES[gEdTuneSel] : "Silence") + " >", argb(255, 255, 255), 3);
        textFine(PW / 2 - 330, PH / 2 + 44, gLastPad ? "D-pad: choose   A: OK   B: cancel" : "Left/Right: choose   Enter: OK   Esc: cancel", argb(170, 165, 145));
    }
    if (gEdHelp) {   // every control: what it does, its key, its button
        struct Row { const char *what, *key, *pad; };
        static const Row rows[] = {
            {"#Tools", "", ""},
            {"Paint", "1", "Y: next tool"}, {"Hide / Unhide", "2 / 3", "Y"},
            {"Erase (to original)", "4", "Y"}, {"Point of interest (new/edit)", "6, click", "Y; A"},
            {"Label a dungeon", "7, drag", "Y; A at 2 corners"}, {"Door (in / out)", "8, click", "Y; A"},
            {"Music area", "9, drag", "Y; A at 2 corners"},
            {"#Painting", "", ""},
            {"Use the tool", "Left mouse", "A (hold)"}, {"Rectangle", "Shift + drag", "L3; A at 2 corners"},
            {"Pick up a patch", "Right click / P", "X"}, {"Brush size", "[  ]", "LB / RB"},
            {"Turn a block", ",  .", "LT / RT"}, {"Cave tiles", "C / Shift+C", "D-pad left/right"},
            {"Undo", "Z", "B"}, {"Remove label/door/music/point", "Del", "R3"},
            {"Point window: save/cancel/del", "Enter/Esc/Ctrl+Del", "A / B / X"},
            {"#Dungeons", "", ""},
            {"Next dungeon", "Tab", "D-pad up/down"},
            {"#View and file", "", ""},
            {"Move (Shift: fast)", "Arrows / WASD", "Left stick"}, {"Zoom", "Wheel / + -", "Right stick"},
            {"Save", "Ctrl+S", "-"}, {"Save and leave", "Esc", "Start"}, {"Import an edits file", "I", "-"},
            {"Warp the hero to the pointer", "G", "-"}, {"Revert to original map", "R twice", "-"}, {"This list", "F1", "Back"}};
        int n = sizeof rows / sizeof rows[0];
        int x = 80, y = 40, w = PW - 160, rh = 25;
        panelFine(x, y, w, 70 + n * rh);
        textFine(x + 24, y + 14, "Map editor controls", argb(255, 230, 140));
        textFine(x + 440, y + 14, "Keyboard / mouse", argb(150, 230, 255));
        textFine(x + 740, y + 14, "Controller", argb(150, 230, 255));
        for (int i = 0; i < n; ++i) {
            int ry = y + 52 + i * rh;
            if (rows[i].what[0] == '#') { textFine(x + 24, ry, rows[i].what + 1, argb(255, 150, 255)); continue; }
            textFine(x + 44, ry, rows[i].what, argb(225, 220, 205));
            textFine(x + 440, ry, rows[i].key, argb(200, 195, 180));
            textFine(x + 740, ry, rows[i].pad, argb(200, 195, 180));
        }
    }
    if (gEdMsgT > 0) { int w = textFineWidth(gEdMsg) + 40; panelFine((PW - w) / 2, PH - 70, w, 46); textFine((PW - w) / 2 + 20, PH - 60, gEdMsg, argb(255, 230, 140)); }
    if (gPoiOpen) {   // the point's window
        int w = 1000, h = 250, x = (PW - w) / 2, y = PH / 2 - 125;
        panelFine(x, y, w, h);
        textFine(x + 28, y + 18, gPoiId + "  at cell " + std::to_string(gPoiCx) + "," + std::to_string(gPoiCy) + (gPoiIdx >= 0 ? "  (editing)" : "  (new)"), argb(255, 170, 70));
        textFine(x + 28, y + 50, "What is this point for?", argb(210, 205, 190));
        std::string t = gPoiTyped + ((SDL_GetTicks() / 400) % 2 ? "_" : " ");
        int per = (w - 56) / std::max(1, textFineWidth("M"));
        for (int l = 0; l < 3 && (size_t)l * per < t.size(); ++l) textFine(x + 28, y + 84 + l * 30, t.substr(l * per, per), argb(255, 255, 255));
        const char* names[3] = {"Save (Enter)", "Cancel (Esc)", "Delete (Ctrl+Del)"};
        const char* padNames[3] = {"A: Save", "B: Cancel", "X: Delete"};
        int bx = x + 28;
        for (int b = 0; b < 3; ++b) {
            if (b == 2 && gPoiIdx < 0) { gPoiBtn[b][2] = 0; continue; }   // (nothing to delete yet)
            std::string n = gLastPad ? padNames[b] : names[b];
            int bw = textFineWidth(n) + 36;
            gPoiBtn[b][0] = bx; gPoiBtn[b][1] = y + h - 64; gPoiBtn[b][2] = bw; gPoiBtn[b][3] = 44;
            uint32_t bg = b == 2 ? argb(120, 40, 30) : b == 0 ? argb(40, 90, 50) : argb(60, 60, 70);
            fillFine(bx, y + h - 64, bw, 44, bg);
            textFine(bx + 18, y + h - 54, n, argb(255, 245, 225));
            bx += bw + 20;
        }
    }
    if (gEdNaming) {
        panelFine(PW / 2 - 330, PH / 2 - 80, 660, 160);
        textFine(PW / 2 - 300, PH / 2 - 60, "Name this dungeon's area:", argb(255, 230, 140));
        textFine(PW / 2 - 300, PH / 2 - 16, gEdTyped + ((SDL_GetTicks() / 400) % 2 ? "_" : " "), argb(255, 255, 255), 3);
        textFine(PW / 2 - 300, PH / 2 + 40, "Enter: OK   Esc: cancel   Tab: a name already used", argb(170, 165, 145));
    }
}

// ---- In play: the doors of the dungeons ----
// Step onto an entrance and you are taken to its dungeon's inside door; onto the inside door, back
// out to the entrance. You arrive beside the door (south if there is room), not on it.
static void doorTick() {
    if (gInside >= 0 || gDoors.empty() || gNight >= 0) { gOnDoor = false; return; }
    int px = gPlayer.x >> 3, py = gPlayer.y >> 3;
    const EdDoor* on = nullptr;
    // (Up to two rows short of it from the north: in a cave's daylight exit the hero, three cells
    // wide, stops one row above a door set in its two-cell opening. You arrive three cells away.)
    for (auto& d : gDoors) if (std::abs(d.cx - px) <= 1 && py - d.cy >= -2 && py - d.cy <= 1) on = &d;
    if (!on) { gOnDoor = false; return; }
    if (gOnDoor) return;
    gOnDoor = true;
    bool inside = inLabel(on->name, on->cx, on->cy);
    // Pair the n-th entrance with the n-th inside door (the last one if there are fewer).
    std::vector<const EdDoor*> outs, ins;
    for (auto& d : gDoors) if (d.name == on->name) (inLabel(d.name, d.cx, d.cy) ? ins : outs).push_back(&d);
    auto& from = inside ? ins : outs;
    auto& to = inside ? outs : ins;
    if (to.empty()) { say(inside ? "This way out leads nowhere yet." : "The way in is blocked."); return; }
    size_t k = std::find(from.begin(), from.end(), on) - from.begin();
    const EdDoor* t = to[std::min(k, to.size() - 1)];
    static const int off[10][2] = {{0, 3}, {0, -3}, {3, 0}, {-3, 0}, {0, 4}, {0, 5}, {0, -5}, {5, 0}, {-5, 0}, {0, 6}};
    int ax = t->cx, ay = t->cy + 3;
    bool found = false;
    for (auto& o : off)   // where the whole of you fits (a flight of stairs is solid beside its steps)
        if (heroFits(t->cx + o[0], t->cy + o[1])) { ax = t->cx + o[0]; ay = t->cy + o[1]; found = true; break; }
    if (!found)
        for (auto& o : off)
            if (classAt(t->cx + o[0], t->cy + o[1]) == 0 && classAt(t->cx + o[0] + 1, t->cy + o[1]) == 0) { ax = t->cx + o[0]; ay = t->cy + o[1]; break; }
    gPlayer.x = ax * 8 + 4; gPlayer.y = ay * 8 + 4;
    gPlayer.dir = ay > t->cy ? 2 : ay < t->cy ? 0 : ax > t->cx ? 1 : 3;
    gSector = -1;
    for (auto& a : gAct) if (a.used && !inView(a.x, a.y, 64)) a.used = false;
    Music::sfx(25);
    gNight = NIGHT_END - 0.5f;   // a moment's fade in from black
}

#include "poimap.inc"
