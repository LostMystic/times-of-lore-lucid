#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <ctime>
#include <sys/stat.h>
#include <dirent.h>
#include <set>
#include <unordered_map>
#include <filesystem>
#include <fstream>
#include <functional>
#include <array>
#include <map>
#include <deque>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#include "font8x8/font8x8_basic.h"
#ifdef _WIN32   // (used by tests only) Windows has _putenv_s instead
static int setenv(const char* n, const char* v, int) { return _putenv_s(n, v); }
static int unsetenv(const char* n) { return _putenv_s(n, ""); }
#endif
#include "importer.inc"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "music.h"

// The port's own name (window, start screen). The original game's is used only to say what it rebuilds.
static const char* GAME_NAME = "Times of Lore Lucid";

static int SW = 320, SH = 200;     // the original's screen: menus, pages and the stone are laid out on it
static const int RS = 4;                  // drawn at 4x: 1280 x 800, the world window at that full resolution
static int PW = SW * RS, PH = SH * RS;

struct Image { int w = 0, h = 0; std::vector<uint32_t> px; };
struct Frame { Image* img = nullptr; int w = 0, h = 0; };

// You. Position in pixels as the original keeps it (ds:2D22/2D24): the figure's top-left is at
// (x-8, y-12) and its footprint is the 3x3 cells around (x>>3, y>>3).
struct Player {
    int x = 0, y = 0;
    int dir = 2;                 // 0 up, 1 right, 2 down, 3 left
    int phase = 0;               // walk step 0-3
    int hero = 0;                // 0 Knight, 1 Valkyrie, 2 Barbarian
    int hp = 192, gold = 78, food = 3, satiety = 80;
    long score = 0;
    int swing = 0, cool = 0, hurt = 0;
    bool moving = false;
    std::vector<int> objects;    // held objects (ids), at most 9
    std::string klass = "Knight";
};

static SDL_Window* gWin;
static SDL_Renderer* gRen;
static SDL_Texture* gTex;
static std::vector<uint32_t> gFb;
// Where put() draws: the screen, or (drawWorld) the world view before it is zoomed onto the screen.
static uint32_t* gTarget = nullptr;
static int gTW = 320, gTH = 200;          // put()'s coordinates: the original's 320x200, or the world view's
static int gTS = RS;                      // pixels per coordinate on the target (RS on the screen, 1 in the world view)
static std::vector<uint32_t> gWorldFb;
static float gView = 1.0f;  // world zoom: 1 = the original's size; +/-, mouse wheel, right stick
static const float VIEW_MIN = 1.f / 3, VIEW_MAX = 1.0f;   // 1: the original's size; 1/3: three times further out (the user, 2026-12-03)
static uint8_t gFont[128 * 8];  // the game's own font (TOL.CH): leftmost pixel in the top bit
static bool gHaveFont = false;
static SDL_GameController* gPad = nullptr;

// The world is drawn at the original's scale into a view of the screen's size divided by the
// zoom, then stretched onto the screen above the HUD.
// The in-game screen is the original's (ICONS.16): stone frame, the window onto the world, the
// sky picture, the parchment scroll for messages and eight command buttons.
static const int VP_X = 71, VP_Y = 3, VP_W = 178, VP_H = 106;    // the window onto the world
static const int SKY_X = 8, SKY_Y = 50;                          // SKY.16 pictures, 40x40
static const int SCROLL_X = 46, SCROLL_Y = 121, SCROLL_COLS = 31, SCROLL_LINES = 5;
static const int BTN_Y0 = 172, BTN_Y1 = 199;
static const int BTN_X[8][2] = {{22, 47}, {54, 79}, {88, 118}, {121, 150}, {154, 179}, {182, 229}, {234, 262}, {266, 303}};
static int gButton = 0;          // the selected command button (mouse, 1-8, LB/RB)
static float gButtonShow = 0;    // seconds the selection stays outlined
static int gHour = 6;            // 0-15, one every 1024 ticks; picks the sky picture
static bool gModernUI = true;     // Settings, Interface: modern (full screen, prompts, a pause menu) or the original stone
static float gDust = 0, gFog = 0;   // the weather (see applyWeather): 0 clear .. 1 full
// The zoom in use: yours, drawn in close (1.5) while the dust storm blows.
// Underground (the deeps, a made dungeon, Irial's realm) the view keeps to the place: out no further
// than twice the original's distance, and never past its edges (gBound, cells; set by updateBounds).
static bool gBoundOn = false; static int gBx0, gBy0, gBx1, gBy1;
static float viewScale() { float v = gBoundOn ? std::max(gView, 0.5f) : gView; return v + (1.5f - v) * gDust; }
static int viewW() { return std::max(1, int((gModernUI ? SW : VP_W) / viewScale() + 0.5f)); }
static int viewH() { return std::max(1, int((gModernUI ? SH : VP_H) / viewScale() + 0.5f)); }

static std::map<std::string, std::vector<uint8_t>> gPak;
static std::map<std::string, Image> gImages;
static std::map<std::string, std::vector<Frame>> gFrames;
static std::map<std::string, std::vector<std::string>> gStory;
static Image* gCellImg = nullptr;  // CELLS.16: 640 cells of 8x8, 40 to a row
static uint32_t gTick = 0;
// The game's pace: everything in the world - you, the creatures, their animations, the water, the
// clock - runs at this rate. A quarter of the original's by default; Settings, Game speed changes it.
static float gGameSpeed = 0.25f;   // Normal: a quarter of the original's pace (Debug: Double, Quadruple = the original)
static const char* SPEED_NAMES[3] = {"Normal", "Double", "Quadruple (original)"};
static int speedLevel() { return gGameSpeed > 0.75f ? 2 : gGameSpeed > 0.375f ? 1 : 0; }
static float gWorldAnim = 0;   // the world's own animation clock (frames at the game's pace)
static bool gRun = true;

enum State { ST_DEBUG, ST_EDITOR, ST_ENDING, ST_CREDITS, ST_SLOTS, ST_OPTIONS, ST_TITLE, ST_STORY, ST_CREATE, ST_PLAY, ST_TOWN, ST_INV, ST_MAP, ST_DEAD, ST_SETTINGS };
static State gState = ST_TITLE;
static float gFrameTimer = 0;
static int gStoryPage = 0, gSel = 0;
static Player gPlayer;
static int gActive = 0;   // (co-op, coop.inc) which player the globals hold just now: 0 the first
static float gCamX = 0, gCamY = 0;
static bool gSaveExists = false;
static State gSettingsBack = ST_TITLE;  // where Settings returns to
static int gSetSel = 0;
static int gOptSel = 0;   // the disk button's menu
static MusicMode gMusicMode = MusicMode::Original;
static State gDebugBack = ST_PLAY;   // where Debug (F10) goes back to
static int gMusicVol = 8;
static bool gSounds = true;   // the game's sound effects
static bool gUpdateReady = false;   // (browser) a newer version is on the server
static std::string gVersion;        // (browser) the version running, from version.json

// The mouse in menus: each frame the menus note where their rows are drawn (in the 1280x800
// fine pixels). Pointing at a row selects it; clicking selects it and presses `key` (Enter, or
// Left/Right on a value's arrows). `pick` runs first when the mouse picks the row (e.g. the bag
// closing an open item's actions before another item is chosen); `hover` = pointing selects it.
struct MenuHit { int x, y, w, h; int* sel; int idx; int key; std::function<void()> pick; bool hover; };
static std::vector<MenuHit> gHits;
static void hitRow(int* sel, int idx, int x, int y, int w, int h, int key = 13 /* SDLK_RETURN */,
                   std::function<void()> pick = {}, bool hover = true) {
    gHits.push_back({x, y, w, h, sel, idx, key, std::move(pick), hover});
}
static const MenuHit* hitAt(int x, int y) {
    for (int i = (int)gHits.size() - 1; i >= 0; --i) {   // the last drawn is on top
        const MenuHit& h = gHits[i];
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return &h;
    }
    return nullptr;
}

static uint32_t argb(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (uint32_t(a) << 24) | (uint32_t(r) << 16) | (uint32_t(g) << 8) | b;
}

// Browser only: ask the page whether a newer version is on the server (web/shell.html checks
// version.json every few minutes), and leave for exit.html (versions, What's new, Update now).
static void say(const std::string& t);
static std::string addPaperMap(const std::string& path);

static void pollUpdate() {
#ifdef __EMSCRIPTEN__
    if (gUpdateReady || gTick % 60) return;
    if (EM_ASM_INT({ return Module.tolUpdateReady ? 1 : 0; })) {
        gUpdateReady = true;
        if (gState == ST_PLAY || gState == ST_TOWN) {
            say("A new update is available. Save (F5), then Esc and Exit to update.");
        }
    }
#endif
}

static void exitToUpdatePage() {
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (Module.tolExit) Module.tolExit(); });
#else
    gRun = false;
#endif
}

static inline uint32_t blend(uint32_t d, uint32_t c, uint8_t a) {
    int r = (((c >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255;
    int g = (((c >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
    int b = ((c & 255) * a + (d & 255) * (255 - a)) / 255;
    return argb(r, g, b);
}
// One pixel of the original's screen (an RS x RS block), or one world pixel in the world view.
static void put(int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= gTW || y >= gTH) return;
    uint8_t a = c >> 24;
    if (!a) return;
    int stride = gTW * gTS;
    uint32_t* p = gTarget + (size_t)y * gTS * stride + x * gTS;
    for (int j = 0; j < gTS; ++j, p += stride)
        for (int i = 0; i < gTS; ++i) p[i] = a == 255 ? c : blend(p[i], c, a);
}
// A pixel of the full-resolution screen (for finer detail than the original's pixels).
static void putFine(int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= PW || y >= PH || !(c >> 24)) return;
    uint32_t& d = gFb[(size_t)y * PW + x];
    d = (c >> 24) == 255 ? c : blend(d, c, c >> 24);
}
static void fillFine(int x, int y, int w, int h, uint32_t c) {
    for (int j = std::max(0, y); j < std::min(PH, y + h); ++j)
        for (int i = std::max(0, x); i < std::min(PW, x + w); ++i) putFine(i, j, c);
}

static void fill(int x, int y, int w, int h, uint32_t c) {
    for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) put(x + i, y + j, c);
}

[[maybe_unused]] static void panel(int x, int y, int w, int h) {
    fill(x, y, w, h, argb(8, 10, 24, 235));
    fill(x, y, w, 1, argb(180, 160, 90));
    fill(x, y + h - 1, w, 1, argb(90, 70, 40));
    fill(x, y, 1, h, argb(180, 160, 90));
    fill(x + w - 1, y, 1, h, argb(90, 70, 40));
}

static void drawImage(Image* img, int x, int y) {
    if (!img) return;
    for (int j = 0; j < img->h; ++j)
        for (int i = 0; i < img->w; ++i)
            put(x + i, y + j, img->px[j * img->w + i]);
}

static void text(int x, int y, const std::string& s, uint32_t col, int scale = 1) {
    int cx = x, cy = y;
    for (unsigned char c : s) {
        if (c == '\n') { cx = x; cy += 8 * scale; continue; }
        if (c < 128 && gHaveFont) {
            const uint8_t* g = gFont + c * 8;
            for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i)
                if (g[j] & (0x80 >> i)) fill(cx + i * scale, cy + j * scale, scale, scale, col);
        } else if (c < 128) {
            const unsigned char* g = font8x8_basic[c];
            for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i)
                if (g[j] & (1 << i)) fill(cx + i * scale, cy + j * scale, scale, scale, col);
        }
        cx += 8 * scale;
    }
}

static std::vector<std::string> wrap(const std::string& s, int cols) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') i++;
        size_t j = i, last = i;
        while (j < s.size() && j - i < (size_t)cols) { if (s[j] == ' ') last = j; j++; }
        if (j == i) break;
        if (j < s.size() && j - i >= (size_t)cols) j = last > i ? last : j;
        out.push_back(s.substr(i, j - i));
        i = j;
    }
    return out;
}

[[maybe_unused]] static void drawWrapped(int x, int y, const std::string& s, int cols, uint32_t col, int maxlines = 99) {
    auto lines = wrap(s, cols);
    for (int i = 0; i < (int)lines.size() && i < maxlines; ++i)
        text(x, y + i * 9, lines[i], col);
}

static std::vector<uint8_t> loadFile(const char* path) {
    std::vector<uint8_t> out;
    FILE* f = fopen(path, "rb");
    if (!f) return out;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    out.resize(n);
    if (n) fread(out.data(), 1, n, f);
    fclose(f);
    return out;
}

// Pak files: TOLPAK1, u32 count, then per file u16 name length, u32 size, name, bytes. Each one
// loaded is merged into gPak: port.pak (this port's own files, shipped with it), lore.pak (made
// on the player's machine from their own copy of the game: see importer.inc), or a developer's
// assets.pak (tools/pack.py: both in one).
static bool parsePak(const std::vector<uint8_t>& raw) {
    if (raw.size() < 12 || memcmp(raw.data(), "TOLPAK1\0", 8)) return false;
    size_t p = 12;
    uint32_t count = *(uint32_t*)(raw.data() + 8);
    for (uint32_t i = 0; i < count && p + 6 <= raw.size(); ++i) {
        uint16_t nl = *(uint16_t*)(raw.data() + p); p += 2;
        uint32_t len = *(uint32_t*)(raw.data() + p); p += 4;
        if (p + nl + len > raw.size()) break;
        std::string name((char*)raw.data() + p, nl); p += nl;
        gPak[name] = std::vector<uint8_t>(raw.begin() + p, raw.begin() + p + len);
        p += len;
    }
    return true;
}
static bool loadPak(const std::string& path) { return parsePak(loadFile(path.c_str())); }

static Image* getImage(const std::string& name) {
    auto it = gImages.find(name);
    if (it != gImages.end()) return &it->second;
    auto p = gPak.find("images/" + name);
    if (p == gPak.end()) p = gPak.find("tiles/" + name);
    if (p == gPak.end()) return nullptr;
    if (p->second.size() >= 12 && !memcmp(p->second.data(), "TIMG", 4)) {   // made by the importer
        const uint8_t* q = p->second.data();
        Image img; img.w = int(q[4] | q[5] << 8 | q[6] << 16); img.h = int(q[8] | q[9] << 8 | q[10] << 16);
        if (p->second.size() < 12 + (size_t)img.w * img.h * 4) return nullptr;
        img.px.resize((size_t)img.w * img.h);
        memcpy(img.px.data(), q + 12, img.px.size() * 4);
        return &(gImages[name] = std::move(img));
    }
    int w = 0, h = 0, n = 0;
    unsigned char* d = stbi_load_from_memory(p->second.data(), (int)p->second.size(), &w, &h, &n, 4);
    if (!d) return nullptr;
    Image img; img.w = w; img.h = h; img.px.resize(w * h);
    for (int i = 0; i < w * h; ++i)
        img.px[i] = (d[i * 4 + 3] < 8) ? 0 : argb(d[i * 4], d[i * 4 + 1], d[i * 4 + 2]);
    stbi_image_free(d);
    return &(gImages[name] = std::move(img));
}

static void loadWorld();
static void loadTables();
static void loadStoryText();
static void loadRumours();
static void loadQuest();
static void loadEdits();

static void loadData() {

    auto fr = gPak.find("frames.txt");
    if (fr != gPak.end()) {
        std::string s(fr->second.begin(), fr->second.end());
        size_t p = 0;
        while (p < s.size()) {
            size_t e = s.find('\n', p); if (e == std::string::npos) e = s.size();
            std::string line = s.substr(p, e - p); p = e + 1;
            char name[128], file[128]; int w, h;
            if (sscanf(line.c_str(), "%127s %127s %d %d", name, file, &w, &h) == 4) {
                Image* img = getImage(file);
                if (img) gFrames[name].push_back({img, img->w, img->h});
            }
        }
    }
    gCellImg = getImage("cells.png");

    auto st = gPak.find("data/story.txt");
    if (st != gPak.end()) {
        std::string s(st->second.begin(), st->second.end());
        std::string key;
        size_t p = 0;
        while (p < s.size()) {
            size_t e = s.find('\n', p); if (e == std::string::npos) e = s.size();
            std::string line = s.substr(p, e - p); p = e + 1;
            if (line.rfind("#", 0) == 0) {
                if (line == "#end") key.clear(); else key = line.substr(1);
            } else if (!key.empty() && !line.empty()) gStory[key].push_back(line);
        }
    }
    loadWorld();
    loadTables();
    loadStoryText();
    loadRumours();
    loadQuest();
    loadEdits();
}

// ---- The world (LORE.EXE's map lookup, decoded by tools/extract_assets.py into world/) ----
// 2048 x 2048 cells of 8x8 pixels, wrapping. A cell is found through four tables, each a 4x4
// grid of the next: WORLDMAP (8x8 sectors of 256 cells) -> 256BLOCK (blocks of 64) -> 64BLOCKS
// (16) -> TILE16 (4) -> TILE4 (the cell). Houses and castles are drawn over the map: their roof
// (level 0) from outside, their ground floor (the last level) while you are inside.
struct BuildingType { int off, w, h, levels; };  // offset in BUILDING; size in 4x4-cell tiles
static const BuildingType BTYPES[13] = {
    {0x000, 12, 12, 3}, {0x530, 12, 8, 3}, {0x3F0, 8, 4, 2}, {0x430, 4, 8, 2}, {0x470, 8, 4, 2},
    {0x4B0, 4, 4, 2}, {0x4D0, 8, 4, 3}, {0x1B0, 16, 12, 3}, {0x650, 8, 8, 2}, {0x6D0, 8, 8, 3},
    {0x970, 4, 4, 2}, {0x790, 12, 8, 2}, {0x850, 12, 8, 3}};
struct Building { int type, x, y; bool valid; };  // x, y in cells; kept at the game's own slot number (0-46)
static std::vector<uint8_t> gWm, gB256, gB64, gCharType, gAnim, gBld;
static std::vector<uint16_t> gT16, gT4;
static std::vector<Building> gBuildings;
static int gSeaCell = 127;
static int gInside = -1;        // the building you are in
static int gFloor = 0;          // its level you are on (0 = roof; the last level = ground floor)
static Image gMiniMap;          // the whole world, small, for the map
static const int MINI = 104;

static const std::vector<uint8_t>& pakFile(const char* name) {
    static const std::vector<uint8_t> none;
    auto it = gPak.find(name);
    return it != gPak.end() ? it->second : none;
}
static std::vector<uint16_t> words(const std::vector<uint8_t>& b) {
    std::vector<uint16_t> w(b.size() / 2);
    for (size_t i = 0; i < w.size(); ++i) w[i] = b[i * 2] | b[i * 2 + 1] << 8;
    return w;
}

// ---- The map editor's layer (data/mapedits.txt; see editor.inc) ----
// Per 4x4-cell block (512 x 512 of them): a TILE4 entry painted over the map (-1: the map's own),
// and whether the block is hidden - drawn black until you stand in that hidden area.
static const int EB = 512;
static std::vector<int16_t> gPaint(EB * EB, -1);
static std::vector<uint8_t> gHide(EB * EB, 0);
static std::vector<int> gHideZone(EB * EB, 0);   // connected hidden blocks share a number (0: not hidden)

// The map's own 4x4 tile at a block (before painting).
static int mapT4(int bx, int by) {
    int x = (bx * 4) & 2047, y = (by * 4) & 2047;
    int s = gWm.size() == 64 ? gWm[(y >> 8) * 8 + (x >> 8)] : 63;
    if (s * 16 + 16 > (int)gB256.size()) return -1;   // 63: nothing there (open sea)
    int b = gB256[s * 16 + ((y >> 6) & 3) * 4 + ((x >> 6) & 3)];
    int t16 = gB64[b * 16 + ((y >> 4) & 3) * 4 + ((x >> 4) & 3)];
    return gT16[t16 * 16 + ((y >> 2) & 3) * 4 + ((x >> 2) & 3)];
}
// (This port) Single cells redrawn over the map: whole trees cleared for a point of interest
// (poimap.inc). gCellOvB marks the blocks that have any, so the look-up costs nothing elsewhere.
static std::vector<uint8_t> gCellOvB(EB * EB, 0);
static std::unordered_map<uint32_t, int16_t> gCellOv;
static int mapCell(int x, int y) {
    x &= 2047; y &= 2047;
    if (gCellOvB[(y >> 2) * EB + (x >> 2)]) { auto it = gCellOv.find((uint32_t)(y << 11 | x)); if (it != gCellOv.end()) return it->second; }
    int t4 = gPaint[(y >> 2) * EB + (x >> 2)];
    if (t4 < 0) t4 = mapT4(x >> 2, y >> 2);
    if (t4 < 0) return gSeaCell;
    return gT4[t4 * 16 + (y & 3) * 4 + (x & 3)];
}
// Number the hidden areas: blocks joined side by side make one area.
static void zoneHidden() {
    std::fill(gHideZone.begin(), gHideZone.end(), 0);
    int next = 1;
    std::vector<int> stack;
    for (int i = 0; i < EB * EB; ++i) {
        if (!gHide[i] || gHideZone[i]) continue;
        gHideZone[i] = next;
        stack.push_back(i);
        while (!stack.empty()) {
            int k = stack.back(); stack.pop_back();
            int x = k % EB, y = k / EB;
            int nb[4] = {y * EB + (x + 1) % EB, y * EB + (x + EB - 1) % EB, ((y + 1) % EB) * EB + x, ((y + EB - 1) % EB) * EB + x};
            for (int n : nb) if (gHide[n] && !gHideZone[n]) { gHideZone[n] = next; stack.push_back(n); }
        }
        ++next;
    }
}
// Is this cell under the dark - hidden, and not the hidden area you are standing in?
static int gPlayerZone = 0;
static bool darkAt(int cx, int cy) {
    if (gBoundOn && (cx < gBx0 || cy < gBy0 || cx >= gBx1 || cy >= gBy1)) return true;   // beyond the place you are in
    int z = gHideZone[((cy >> 2) & (EB - 1)) * EB + ((cx >> 2) & (EB - 1))];
    return z && z != gPlayerZone;
}
static int buildingAt(int x, int y) {
    x &= 2047; y &= 2047;
    for (int i = 0; i < (int)gBuildings.size(); ++i) {
        const Building& b = gBuildings[i];
        if (!b.valid) continue;
        const BuildingType& t = BTYPES[b.type];
        if (x >= b.x && y >= b.y && x < b.x + t.w * 4 && y < b.y + t.h * 4) return i;
    }
    return -1;
}
// The cell at (x, y) as stored (animated water is still a slot 160-191 here).
static int cellAt(int x, int y) {
    x &= 2047; y &= 2047;
    int bi = buildingAt(x, y);
    if (bi < 0) return mapCell(x, y);
    const Building& b = gBuildings[bi];
    const BuildingType& t = BTYPES[b.type];
    int level = bi == gInside ? std::max(0, std::min(gFloor, t.levels - 1)) : 0;
    int v = gBld[t.off + level * t.w * t.h + ((y - b.y) / 4) * t.w + (x - b.x) / 4];
    return gT4[(207 + v) * 16 + (y & 3) * 4 + (x & 3)];
}
static int animFrame() { return int(gWorldAnim / 10) % 8; }
static int shownCell(int c) {   // slots 160-191 animate through ANIMCHAR's eight frames
    if (c >= 160 && c < 192 && gAnim.size() >= 256) return 320 + gAnim[animFrame() * 32 + c - 160];
    return c;
}

// The cave tiles (this port's own, tools/make_cave.py): cells from 1024 up, 16 to a tile, drawn
// from cave.png; TILE4 entries appended after the original's, from gCaveBase.
static const int CAVE_CELL0 = 1024;
static Image* gCaveImg = nullptr;
static std::vector<uint8_t> gCaveClass;
static std::vector<std::string> gCaveNames;
static int gCaveBase = -1, gCaveCount = 0;
static int cellClass(int c) {
    if (c >= CAVE_CELL0) { c -= CAVE_CELL0; return c < (int)gCaveClass.size() ? gCaveClass[c] : 1; }
    return c >= 0 && c < (int)gCharType.size() ? gCharType[c] : 1;
}
static void loadCave() {
    gCaveImg = getImage("cave.png");
    auto& d = pakFile("data/cave.txt");
    std::string txt(d.begin(), d.end());
    if (!gCaveImg || txt.empty() || gCaveBase >= 0) return;
    gCaveBase = (int)gT4.size() / 16;
    size_t p = 0;
    while (p < txt.size()) {
        size_t e = txt.find('\n', p); if (e == std::string::npos) e = txt.size();
        std::string l = txt.substr(p, e - p); p = e + 1;
        int k; char cls[17] = {0}; int used = 0;
        if (l.empty() || l[0] == '#' || sscanf(l.c_str(), "%d %16s %n", &k, cls, &used) < 2 || k != gCaveCount) continue;
        for (int i = 0; i < 16; ++i) {
            gT4.push_back(uint16_t(CAVE_CELL0 + k * 16 + i));
            gCaveClass.push_back(uint8_t(cls[i] - '0'));
        }
        gCaveNames.push_back(used > 0 ? l.substr(used) : "");
        gCaveCount++;
    }
}
static uint32_t cavePixel(int c, int i, int j) {   // pixel (i,j) of cave cell c
    c -= CAVE_CELL0;
    int k = c / 16, n = c % 16;
    return gCaveImg->px[((n / 4) * 8 + j) * gCaveImg->w + k * 32 + (n % 4) * 8 + i];
}
static void drawCell(int c, int x, int y) {
    if (c >= CAVE_CELL0 && gCaveImg) {
        if (c - CAVE_CELL0 >= gCaveCount * 16) return;
        for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) put(x + i, y + j, cavePixel(c, i, j));
        return;
    }
    if (!gCellImg || c < 0 || c >= 640) return;
    int sx = (c % 40) * 8, sy = (c / 40) * 8;
    for (int j = 0; j < 8; ++j) {
        const uint32_t* row = &gCellImg->px[(sy + j) * gCellImg->w + sx];
        for (int i = 0; i < 8; ++i) put(x + i, y + j, row[i] ? row[i] : argb(0, 0, 0));
    }
}

static void loadWorld() {
    gWm = pakFile("world/worldmap.bin");
    gB256 = pakFile("world/block256.bin");
    gB64 = pakFile("world/block64.bin");
    gT16 = words(pakFile("world/tile16.bin"));
    gT4 = words(pakFile("world/tile4.bin"));
    gCharType = pakFile("world/chartype.bin");
    gAnim = pakFile("world/animchar.bin");
    gBld = pakFile("world/building.bin");
    if (gT4.size() >= 8192) loadCave();
    if (gB64.size() < 4096 || gT16.size() < 4096 || gT4.size() < 8192) { gWm.clear(); return; }
    auto& bl = pakFile("world/buildings.txt");
    std::string txt(bl.begin(), bl.end());
    size_t p = 0;
    while (p < txt.size()) {
        size_t e = txt.find('\n', p); if (e == std::string::npos) e = txt.size();
        int t, x, y;
        if (sscanf(txt.c_str() + p, "%d %d %d", &t, &x, &y) == 3) {   // every slot keeps its number; empty or parked ones are not on the map
            bool ok = t >= 0 && t < 13 && x < 2048 && y < 2048;
            if (ok) { const BuildingType& bt = BTYPES[t]; ok = bt.off + bt.levels * bt.w * bt.h <= (int)gBld.size(); }
            gBuildings.push_back({ok ? t : 0, x, y, ok});
        }
        p = e + 1;
    }
    gSeaCell = 127;
    // The map: one sample per square of the world.
    gMiniMap.w = gMiniMap.h = MINI;
    gMiniMap.px.resize(MINI * MINI);
    for (int y = 0; y < MINI; ++y)
        for (int x = 0; x < MINI; ++x) {
            int wx = x * 2048 / MINI + 10, wy = y * 2048 / MINI + 10;
            int c = shownCell(cellAt(wx, wy));
            uint32_t v = c >= CAVE_CELL0 && gCaveImg && c - CAVE_CELL0 < gCaveCount * 16 ? cavePixel(c, 3, 4)
                       : gCellImg && c < 640 ? gCellImg->px[((c / 40) * 8 + 4) * gCellImg->w + (c % 40) * 8 + 3] : 0;
            gMiniMap.px[y * MINI + x] = v ? v : argb(0, 0, 0);
        }
}

#include "gameplay.inc"

// A new game: where and how LORE.EXE's initial state has you (world/start.txt, creatures.txt
// "start"): upstairs in the inn of the great town on the western coast.
static void coopReset();
static void newGame() {   // (finishCreate has chosen your calling)
    coopReset();
    gOtherDim = false;
    gBrownie = gBrownieWait = 0; gBootsMagic = false; gBrownieHere = true; gUniState = 0; gDash = 0; gMight = gWard = 0; gPoolSleep = false; gHaste = 0;
    int x = 4640, y = 4464, inside = 0, floor = 1;
    auto& st = pakFile("world/start.txt");
    std::string txt(st.begin(), st.end());
    sscanf(txt.c_str(), "%d %d %d %d", &x, &y, &inside, &floor);
    gPlayer.x = x; gPlayer.y = y; gPlayer.dir = 2;
    gPlayer.hp = tab("start", 0, 192); gPlayer.gold = tab("start", 1, 78);
    gPlayer.food = tab("start", 2, 3); gPlayer.satiety = tab("start", 3, 80);
    gHour = tab("start", 4, 6);
    gPlayer.score = 0; gPlayer.objects.clear();
    gInside = inside >= 0 && inside < (int)gBuildings.size() ? inside : -1;
    gFloor = floor;
    for (auto& a : gAct) a.used = false;
    for (int t = 0; t < 71; ++t) gHome[t] = gTypes[t].home;
    gMissiles.clear(); gChoices.clear(); gScroll.clear(); gThrown.clear();
    questNewGame();
    poiNewGame(); poiPlaceLoot();
    gSector = -1; gTicks = 0; gAlarm = false; gGliding = false; gPaused = false;
    gState = ST_PLAY;
}

// Eight save slots (tol1.sav .. tol8.sav; the browser keeps them in its storage). Saving and
// loading pick a slot; a night at the inn and F5 save to the slot last used.
// Where they live. In the browser: its storage (/save/). On the desktop: the player's own folder
// (SDL's pref path, e.g. ~/.local/share/Lucid/TimesOfLore/), never the folder the game runs from -
// so nothing done in the project folder (a build, a clean-up) can touch them. The test runs (--shot)
// use a folder of their own, emptied each run; TOL_SAVEDIR overrides both.
#ifdef __EMSCRIPTEN__
static std::string SAVE_DIR = "/save/";
#else
static std::string SAVE_DIR = "";
#endif
static const int SLOTS = 8;
static int gCurSlot = 1;
static std::string slotPath(int n) { return std::string(SAVE_DIR) + "tol" + std::to_string(n) + ".sav"; }

struct SlotInfo { bool used = false; int hero = 0, hp = 0; long score = 0; long when = 0; std::string place; };
static SlotInfo slotInfo(int n) {
    SlotInfo si;
    FILE* f = fopen(slotPath(n).c_str(), "rb");
    if (!f) return si;
    char magic[8] = {0}, place[32] = {0};
    int x, y, dir, gold, food, sat, hour;
    if (fscanf(f, "%7s", magic) == 1 && !strcmp(magic, "TOL4") && fscanf(f, "%ld %31s", &si.when, place) == 2 &&
        fscanf(f, "%d %d %d %d %d %d %d %d %d %ld", &x, &y, &dir, &si.hero, &si.hp, &gold, &food, &sat, &hour, &si.score) == 10) {
        si.used = true;
        si.place = place;
    }
    fclose(f);
    return si;
}
static int newestSlot() {
    int best = -1; long when = -1;
    for (int n = 1; n <= SLOTS; ++n) { SlotInfo si = slotInfo(n); if (si.used && si.when > when) { when = si.when; best = n; } }
    return best;
}

static void saveGame(int slot) {
    if (slot < 1 || slot > SLOTS) slot = gCurSlot;
    FILE* f = fopen(slotPath(slot).c_str(), "wb");
    if (!f) return;
    gCurSlot = slot;
    std::string place = placeOf(gPlayer.x, gPlayer.y);
    if (gInside >= 0) place += "-indoors";
    fprintf(f, "TOL4\n%ld %s\n", (long)time(nullptr), place.c_str());
    fprintf(f, "%d %d %d %d %d %d %d %d %d %ld %d %d %d %d\n", gPlayer.x, gPlayer.y, gPlayer.dir,
            gPlayer.hero, gPlayer.hp, gPlayer.gold, gPlayer.food, gPlayer.satiety, gHour, gPlayer.score,
            gInside, gFloor, gGlide ? 1 : 0, (int)gPlayer.objects.size());
    for (int o : gPlayer.objects) fprintf(f, "%d ", o);
    fprintf(f, "\n");
    for (int t = 0; t < 71; ++t) fprintf(f, "%d ", gHome[t]);
    fprintf(f, "\n%d\n", (int)gGround.size());
    for (auto& o : gGround) fprintf(f, "%d %d %d %d %d\n", o.id, o.x, o.y, o.building, o.floor);
    // The quest, as the original's SAVED.GAM keeps it: ds:2D0A..302A, the string pointers ds:27D8,
    // the ground graphics ds:27A8; and the topics, uses and where you are.
    fprintf(f, "QUEST %d %d %d %d", gUses22, gUses23, gDungeon ? 1 : 0, (int)gTopics.size());
    for (int t : gTopics) fprintf(f, " %d", t);
    fprintf(f, "\n");
    for (auto r : {std::pair<int, int>{0x2D0A, 0x302B}, {0x27D8, 0x27D8 + 148}, {0x27A8, 0x27A8 + 48}}) {
        fprintf(f, "%d %d ", r.first, r.second - r.first);
        for (int o = r.first; o < r.second; ++o) fprintf(f, "%02x", dsb(o));
        fprintf(f, "\n");
    }
    // What the quest changed in the land: opened passages (64BLOCKS) and buildings (BUILDING).
    {
        auto orig64 = pakFile("world/block64.bin"), origB = pakFile("world/building.bin");
        int n64 = 0, nb = 0;
        for (size_t i = 0; i < gB64.size() && i < orig64.size(); ++i) n64 += gB64[i] != orig64[i];
        for (size_t i = 0; i < gBld.size() && i < origB.size(); ++i) nb += gBld[i] != origB[i];
        fprintf(f, "CIRCLET %d GIANT %d PELT %d\n", gCircletWait, gGiantDead ? 1 : 0, gPeltBlessed ? 1 : 0);
        fprintf(f, "THANKED %u REALM %d\n", gThanked, gOtherDim ? 1 : 0);
        fprintf(f, "FOREST %d %d %d\n", gBrownie, gBrownieWait, gBootsMagic ? 1 : 0);
        fprintf(f, "POIS %d %d", gArrows, (int)V_N);   // the points of interest: arrows, what is remembered, who is slain, what is taken
        for (int v : gPV) fprintf(f, " %d", v);
        fprintf(f, " %d", (int)gFoeSlain.size()); for (char c : gFoeSlain) fprintf(f, " %d", (int)c);
        fprintf(f, " %d", (int)gLootTaken.size()); for (char c : gLootTaken) fprintf(f, " %d", (int)c);
        fprintf(f, "\n");
        fprintf(f, "DUNGEONS %d %d %d", gUsesWarp, (int)gSlain.size(), (int)gTaken.size());
        for (char c : gSlain) fprintf(f, " %d", (int)c);
        for (char c : gTaken) fprintf(f, " %d", (int)c);
        fprintf(f, "\n");
        fprintf(f, "LAND %d %d\n", n64, nb);
        for (size_t i = 0; i < gB64.size() && i < orig64.size(); ++i) if (gB64[i] != orig64[i]) fprintf(f, "%d %d\n", (int)i, gB64[i]);
        for (size_t i = 0; i < gBld.size() && i < origB.size(); ++i) if (gBld[i] != origB[i]) fprintf(f, "%d %d\n", (int)i, gBld[i]);
    }
    fclose(f);
    gSaveExists = true;
    say("Your journey is saved (slot " + std::to_string(slot) + ").");
#ifdef __EMSCRIPTEN__
    EM_ASM({ FS.syncfs(false, function(err) {}); });
#endif
}
static void saveGame() { saveGame(gCurSlot); }

static bool loadGame(int slot) {
    if (slot < 1 || slot > SLOTS) return false;
    coopReset();
    FILE* f = fopen(slotPath(slot).c_str(), "rb");
    if (!f) return false;
    char magic[8] = {0}, place[32] = {0};
    long when = 0;
    int n = 0, glide = 1;
    if (fscanf(f, "%7s", magic) != 1 || strcmp(magic, "TOL4") || fscanf(f, "%ld %31s", &when, place) != 2 ||
        fscanf(f, "%d %d %d %d %d %d %d %d %d %ld %d %d %d %d", &gPlayer.x, &gPlayer.y, &gPlayer.dir,
               &gPlayer.hero, &gPlayer.hp, &gPlayer.gold, &gPlayer.food, &gPlayer.satiety, &gHour,
               &gPlayer.score, &gInside, &gFloor, &glide, &n) != 14) { fclose(f); return false; }
    gPlayer.objects.clear();
    for (int i = 0, o; i < n && fscanf(f, "%d", &o) == 1; ++i) gPlayer.objects.push_back(o);
    for (int t = 0; t < 71; ++t) if (fscanf(f, "%d", &gHome[t]) != 1) gHome[t] = gTypes[t].home;
    questNewGame();   // the quest as it starts; a save made since the quest was kept says how far it went
    std::vector<GroundObject> questGround = gGround;
    gGround.clear();
    if (fscanf(f, "%d", &n) == 1)
        for (int i = 0; i < n; ++i) {
            GroundObject o;
            if (fscanf(f, "%d %d %d %d %d", &o.id, &o.x, &o.y, &o.building, &o.floor) == 5) gGround.push_back(o);
        }
    char tag[8] = {0};
    int u22 = 0, u23 = 0, dung = 0, nt = 0;
    bool hasQuest = fscanf(f, "%7s %d %d %d %d", tag, &u22, &u23, &dung, &nt) == 5 && !strcmp(tag, "QUEST");
    if (!hasQuest)   // saved before the quest was kept: its things lie where the tale begins
        for (auto& o : questGround) {
            bool have = std::find(gPlayer.objects.begin(), gPlayer.objects.end(), o.id) != gPlayer.objects.end();
            for (auto& g : gGround) have |= g.id == o.id;
            if (!have) gGround.push_back(o);
        }
    if (hasQuest) {
        gUses22 = u22; gUses23 = u23; gDungeon = dung != 0;
        gTopics.clear();
        for (int i = 0, t; i < nt && fscanf(f, "%d", &t) == 1; ++i) gTopics.push_back(t);
        int at, len;
        for (int blk = 0; blk < 3 && fscanf(f, "%d %d ", &at, &len) == 2; ++blk)
            for (int i = 0; i < len; ++i) { unsigned v; if (fscanf(f, "%2x", &v) == 1) setb(at + i, (int)v); }
        int n64 = 0, nb = 0;
        gCircletWait = 0; gGiantDead = false; gPeltBlessed = false;
        if (fscanf(f, " CIRCLET %d", &gCircletWait) != 1) gCircletWait = 0;
        int gd = 0, pb = 0;
        if (fscanf(f, " GIANT %d PELT %d", &gd, &pb) == 2) { gGiantDead = gd; gPeltBlessed = pb; }
        gThanked = 0;
        if (fscanf(f, " THANKED %u", &gThanked) != 1) gThanked = 0;
        int realm = 0; gOtherDim = fscanf(f, " REALM %d", &realm) == 1 && realm;
        { int b = 0, w = 0, m = 0; if (fscanf(f, " FOREST %d %d %d", &b, &w, &m) == 3) { gBrownie = b; gBrownieWait = w; gBootsMagic = m; } else { gBrownie = gBrownieWait = 0; gBootsMagic = false; } }
        gBrownieHere = gBrownie != 1; gUniState = 0; gDash = 0; gMight = gWard = 0; gPoolSleep = false;
        poiNewGame();
        {   int ar = 0, nv = 0;
            if (fscanf(f, " POIS %d %d", &ar, &nv) == 2) {
                gArrows = ar;
                for (int i = 0, v; i < nv && fscanf(f, "%d", &v) == 1; ++i) if (i < V_N) gPV[i] = v;
                int n = 0;
                if (fscanf(f, "%d", &n) == 1) for (int i = 0, v; i < n && fscanf(f, "%d", &v) == 1; ++i) if (i < (int)gFoeSlain.size()) gFoeSlain[i] = (char)v;
                if (fscanf(f, "%d", &n) == 1) for (int i = 0, v; i < n && fscanf(f, "%d", &v) == 1; ++i) if (i < (int)gLootTaken.size()) gLootTaken[i] = (char)v;
                wispReset();
                if (gPV[V_PRINCESS] == 2) gPrincessGo = 2;
            }
        }
        gUsesWarp = 0; gSlain.clear(); gTaken.clear();
        int ns = 0, nt = 0;
        if (fscanf(f, " DUNGEONS %d %d %d", &gUsesWarp, &ns, &nt) == 3) {
            for (int i = 0, v; i < ns && fscanf(f, "%d", &v) == 1; ++i) gSlain.push_back((char)v);
            for (int i = 0, v; i < nt && fscanf(f, "%d", &v) == 1; ++i) gTaken.push_back((char)v);
        }
        if (fscanf(f, " LAND %d %d", &n64, &nb) == 2) {
            for (int i = 0, k, v; i < n64 && fscanf(f, "%d %d", &k, &v) == 2; ++i) if (k < (int)gB64.size()) gB64[k] = uint8_t(v);
            for (int i = 0, k, v; i < nb && fscanf(f, "%d %d", &k, &v) == 2; ++i) if (k < (int)gBld.size()) gBld[k] = uint8_t(v);
        }
    }
    fclose(f);
    static const char* names[3] = {"Knight", "Valkyrie", "Barbarian"};
    gPlayer.hero = std::max(0, std::min(2, gPlayer.hero));
    gPlayer.klass = names[gPlayer.hero];
    if (gInside >= (int)gBuildings.size()) gInside = -1;
    gGlide = false; (void)glide;
    for (auto& a : gAct) a.used = false;
    gMissiles.clear(); gChoices.clear(); gScroll.clear();
    gSector = -1; gAlarm = false; gGliding = false; gPaused = false;
    placeEditObjects();   // dungeon treasure from the map edits that is not yet taken
    poiPlaceLoot();       // and the points of interest's
    gCurSlot = slot;
    gState = ST_PLAY;
    return true;
}
static bool loadGame() { int n = newestSlot(); return n > 0 && loadGame(n); }

// An older single save (tol.sav, "TOL3") becomes slot 1.
static void adoptOldSave() {
    std::string old = std::string(SAVE_DIR) + "tol.sav";
    FILE* f = fopen(old.c_str(), "rb");
    if (!f) return;
    std::vector<char> body;
    char magic[8] = {0};
    if (fscanf(f, "%7s", magic) == 1 && !strcmp(magic, "TOL3") && !slotInfo(1).used) {
        int c;
        fgetc(f);   // the newline after the magic
        while ((c = fgetc(f)) != EOF) body.push_back((char)c);
        FILE* o = fopen(slotPath(1).c_str(), "wb");
        if (o) {
            fprintf(o, "TOL4\n%ld eralan\n", (long)time(nullptr));
            fwrite(body.data(), 1, body.size(), o);
            fclose(o);
        }
    }
    fclose(f);
    remove(old.c_str());
}

// The slot list: choose where to save, or which journey to take up again.
static bool gSlotSave = false;
static int gSlotSel = 0;
static bool gSlotConfirm = false;
static State gSlotBack = ST_PLAY;
static void openSlots(bool save) {
    gSlotBack = gState == ST_OPTIONS ? ST_PLAY : gState;
    gSlotSave = save;
    int newest = newestSlot();
    gSlotSel = (save || newest < 1 ? gCurSlot : newest) - 1;   // loading: start on the newest journey
    gSlotConfirm = false;
    gState = ST_SLOTS;
}

static void drawOtherPlayers();   // (co-op, coop.inc)
static void drawWorldView() {
    int cx0 = int(std::floor(gCamX / 8)), cy0 = int(std::floor(gCamY / 8));
    int offX = -int(gCamX - cx0 * 8.f), offY = -int(gCamY - cy0 * 8.f);
    for (int j = 0; j < viewH() / 8 + 2; ++j)
        for (int i = 0; i < viewW() / 8 + 2; ++i)
            if (darkAt(cx0 + i, cy0 + j)) fill(i * 8 + offX, j * 8 + offY, 8, 8, argb(0, 0, 0));
            else drawCell(shownCell(cellAt(cx0 + i, cy0 + j)), i * 8 + offX, j * 8 + offY);

    // Things on the ground (drawn as the small item figure), the others, then you.
    auto inRoom = [](int b, int f) { return b == gInside && (gInside < 0 || f == gFloor); };
    for (auto& o : gGround)   // a thing on the ground is drawn as its own map cell (ds:27A8), with a glint
        if (inRoom(o.building, o.floor) && !darkAt(o.x, o.y)) {
            int gx = o.x * 8 - int(gCamX), gy = o.y * 8 - int(gCamY);
            if (o.id == WARP_SCROLL) drawCell(shownCell(dsw(0x27A8 + 2 * 22) & 1023), gx, gy);   // looks like the green scroll
            else if (o.id == HOARD || o.id == POUCH) {   // coins: a heap, or a purse
                static const char* hoard[8] = {"...yy...", "..yYYy..", ".yYyYYy.", "yYYYyYYy", "yYyYYYyY", "YYYYyYYY", ".yYYYYy.", "..yyyy.."};
                static const char* pouch[8] = {"........", "...bb...", "..b..b..", "..bBBb..", ".bBBBBb.", ".bBBYBb.", ".bBBBBb.", "..bbbb.."};
                const char** pic = o.id == HOARD ? hoard : pouch;
                for (int j = 0; j < 8; ++j)
                    for (int i = 0; i < 8; ++i) {
                        char ch = pic[j][i];
                        if (ch == '.') continue;
                        put(gx + i, gy + j, ch == 'Y' ? EGA16[14] : ch == 'y' ? EGA16[6] : ch == 'B' ? EGA16[6] : EGA16[0]);
                    }
            } else if (o.id == BOW || o.id == FISH || o.id == ARROWS) {   // (points of interest) the bow, a fish, a bundle of arrows
                static const char* bow[8] = {"..66....", ".6..f...", "6....f..", "6.....f.", "6.....f.", "6....f..", ".6..f...", "..66...."};
                static const char* fish[8] = {"........", "........", ".7777..7", "7787777.", "77777777", ".7777..7", "........", "........"};
                static const char* arr[8] = {"7......7", ".6....6.", "..6..6..", "...66...", "...66...", "..6..6..", ".f....f.", "f......f"};
                const char** pic = o.id == BOW ? bow : o.id == FISH ? fish : arr;
                for (int j = 0; j < 8; ++j)
                    for (int i = 0; i < 8; ++i) {
                        char ch = pic[j][i];
                        if (ch != '.') put(gx + i, gy + j, EGA16[ch <= '9' ? ch - '0' : ch - 'a' + 10]);
                    }
            } else if (o.id == PELT) {   // the giant's pelt: a heap of blue fur
                static const char* pelt[8] = {"..bbbb..", ".bBBBBb.", "bBBkBBBb", "bBBBBBkb", ".bBBBBBb", "bBkBBBb.", ".bbBBbb.", "...bb..."};
                for (int j = 0; j < 8; ++j)
                    for (int i = 0; i < 8; ++i) {
                        char ch = pelt[j][i];
                        if (ch != '.') put(gx + i, gy + j, ch == 'B' ? EGA16[9] : ch == 'b' ? EGA16[1] : EGA16[0]);
                    }
            } else drawCell(shownCell(dsw(0x27A8 + 2 * o.id) & 1023), gx, gy);
            int ph = int((gWorldAnim + o.id * 7) / 6) % 6;
            uint32_t c = ph < 3 ? argb(255, 255, 255) : argb(255, 230, 120);
            int r = ph < 3 ? ph + 1 : 6 - ph;
            put(gx + 4, gy - 2, c);
            for (int k = 1; k <= r; ++k) { put(gx + 4 - k, gy - 2, c); put(gx + 4 + k, gy - 2, c); put(gx + 4, gy - 2 - k, c); put(gx + 4, gy - 2 + k, c); }
        }
    drawForestBelow();
    poiDrawBelow();
    for (auto& a : gAct) {
        if (!a.used || !sameRoom(a) || gSprites.empty()) continue;
        if (a.building < 0 && buildingAt((a.x + 12) >> 3, (a.y + 16) >> 3) >= 0) continue;   // under a roof
        if (darkAt((a.x + 12) >> 3, (a.y + 16) >> 3)) continue;                                // in the dark
        if (a.kind == 1 && a.anim < 21) { drawSeaMonster(a); continue; }   // a sea monster (poi.inc)
        int sx = a.x - int(gCamX), sy = a.y - 4 - int(gCamY);
        int f = actorFrame(a);
        if (a.type == 0x43 && f >= 97 && f - 16 >= 0 && f < (int)gSprites.size()) {   // the dragon's head, on its neck
            // The neck: scaled segments from the cave mouth (its anchor) to the head.
            float bx = a.ax + 12, by = a.ay + 20, hx = a.x + 12, hy = a.y + 14;
            float len = std::sqrt((hx - bx) * (hx - bx) + (hy - by) * (hy - by));
            for (float t = 0; t < len; t += 5) {
                int cx = int(bx + (hx - bx) * t / std::max(1.f, len)) - int(gCamX), cy = int(by + (hy - by) * t / std::max(1.f, len)) - int(gCamY);
                for (int dy = -5; dy <= 5; ++dy)
                    for (int dx = -5; dx <= 5; ++dx) {
                        int d2 = dx * dx + dy * dy;
                        if (d2 > 25) continue;
                        put(cx + dx, cy + dy, d2 > 16 ? EGA16[0] : (dy < -1 ? EGA16[a.colour == 2 ? 10 : 12] : EGA16[a.colour == 2 ? 2 : 4]));
                    }
            }
            drawFig(gSprites[f], sx, sy + 12, a.colour);
            drawFig(gSprites[f - 16], sx, sy - 9, a.colour);
            continue;
        }
        if (a.giant && f < (int)gSprites.size()) {   // the giant: the orc twice the size, feet where its feet are
            const Fig& fg = gSprites[f];
            int ox = sx + 12 - fg.w, oy = sy + 30 - 2 * fg.h;
            for (int j = 0; j < fg.h; ++j)
                for (int i = 0; i < fg.w; ++i) {
                    int v = fg.px[j * fg.w + i];
                    if (v & 1) continue;
                    int c = (v & 2 ? 6 : 0) | (v & 4 ? 1 : 0) | (v & 8 ? a.colour : 0);
                    uint32_t col = EGA16[(a.hit > 0 ? 15 : c) & 15];
                    put(ox + 2 * i, oy + 2 * j, col); put(ox + 2 * i + 1, oy + 2 * j, col);
                    put(ox + 2 * i, oy + 2 * j + 1, col); put(ox + 2 * i + 1, oy + 2 * j + 1, col);
                }
            continue;
        }
        if (f < (int)gSprites.size()) drawFig(gSprites[f], sx, sy, a.colour);
    }
    auto& art = gFrames["gameart"];
    for (auto& t : gThrown) {   // your axe (GAMEART 16..23) or dagger (8..15), spinning as it flies
        int v = (t.n + t.dir) & 7;
        int f = (t.id == 21 ? 16 : 8) + ((v >> 1) & 3) + 4 * (v & 1);
        if (t.id == ARROW_FLY) f = 4 + (t.dir & 3);   // an arrow: as the skeletons' arrows look
        if ((int)art.size() > f) drawImage(art[f].img, t.x - 4 - int(gCamX), t.y - 4 - int(gCamY));
    }
    for (auto& m : gMissiles) {
        if (m.kind == 1) {   // a sea monster's bolt of water
            int mx = m.x - int(gCamX), my = m.y - int(gCamY);
            for (int j = -2; j <= 2; ++j) for (int i = -2; i <= 2; ++i) if (i * i + j * j <= 5) put(mx + i, my + j, i * i + j * j <= 1 ? EGA16[15] : EGA16[11]);
            continue;
        }
        if (art.size() > 8) drawImage(art[4 + (m.dir & 3)].img, m.x - 4 - int(gCamX), m.y - 4 - int(gCamY));
        else fill(m.x - 1 - int(gCamX), m.y - 1 - int(gCamY), 3, 3, EGA16[14]);
    }
    auto& me = gHeroFigs[gPlayer.hero % 3];
    if (!me.empty()) {
        // LORE.EXE ds:2770: walking up 3,4,3,5; right 6,7,6,8; down 0,1,0,2; left 9,10,9,11; swing 13,14,12,15.
        static const int walk[4][4] = {{3, 4, 3, 5}, {6, 7, 6, 8}, {0, 1, 0, 2}, {9, 10, 9, 11}};
        static const int swing[4] = {13, 14, 12, 15};
        int f = gPlayer.swing > 0 ? swing[gPlayer.dir & 3] : walk[gPlayer.dir & 3][gPlayer.phase & 3];
        f = std::min(f, (int)me.size() - 1);
        if (gFrog > 0) drawFrog(gPlayer.x - 8 - int(gCamX), gPlayer.y - 12 - int(gCamY));   // (the witch's doing)
        else drawFig(me[f], gPlayer.x - 8 - int(gCamX), gPlayer.y - 12 - int(gCamY), gPlayer.hurt ? 12 : 8,
                gPlayer.hero == 1 ? VALKYRIE_SKIN : 0);
    }
    drawOtherPlayers();   // (co-op) the others, where you can see them
    drawForestAbove();
    // Healing: green and white motes rising round you, and a soft green ring.
    if (gHealGlow > 0) {
        int t = 24 - gHealGlow, cx = gPlayer.x - int(gCamX), cy = gPlayer.y - int(gCamY);
        for (int i = 0; i < 16; ++i) {
            float a = i * 0.3927f + t * 0.25f;
            int mx = cx + int(std::cos(a) * (8 + (i % 3) * 3)), my = cy + 6 - ((t * 2 + i * 7) % 30);
            uint32_t c = (i + t) % 3 ? EGA16[10] : EGA16[15];
            put(mx, my, c); put(mx + 1, my, c); put(mx, my + 1, c); put(mx + 1, my + 1, c);
            if (i & 1) { put(mx, my - 1, EGA16[2]); put(mx + 1, my - 1, EGA16[2]); }
        }
        if (t < 8) for (int k = 0; k < 24; ++k) {
            float a = k * 0.2618f; int r = 6 + t * 2;
            put(cx + int(std::cos(a) * r), cy + 6 + int(std::sin(a) * r / 2), EGA16[10]);
        }
    }
    // Sparks where blows land, flickering red and yellow, over everyone.
    if (gSprites.size() > 38)
        for (auto& sp : gSparks)
            if (inRoom(sp.building, sp.floor)) drawFig(gSprites[38], sp.x - int(gCamX), sp.y - int(gCamY), sp.life % 2 ? 12 : 14);
}

// The light through the day (16 hours: night before 3 and after 13). Each key hour has a colour
// scale for red, green and blue and a little added blue; between them it blends, so the light
// shifts all day: rose at dawn, plain day, a warm afternoon, orange dusk, blue night.
struct Light { float h, r, g, b, addB; };
static const Light LIGHTS[] = {
    {0.0f, 0.48f, 0.56f, 0.80f, 22}, {2.0f, 0.48f, 0.56f, 0.80f, 22},   // night
    {3.0f, 0.96f, 0.84f, 0.86f, 8},                                     // dawn
    {4.5f, 1.00f, 1.00f, 1.00f, 0},  {9.5f, 1.00f, 1.00f, 1.00f, 0},    // day
    {11.0f, 1.00f, 0.92f, 0.80f, 0},                                    // afternoon
    {12.5f, 1.00f, 0.78f, 0.62f, 0},                                    // dusk
    {14.0f, 0.48f, 0.56f, 0.80f, 22}, {16.0f, 0.48f, 0.56f, 0.80f, 22}};
static Light lightNow() {
    float h = gHour + (gTicks % 1024) / 1024.f;
    const int n = sizeof LIGHTS / sizeof LIGHTS[0];
    for (int i = 0; i + 1 < n; ++i)
        if (h >= LIGHTS[i].h && h <= LIGHTS[i + 1].h) {
            const Light &a = LIGHTS[i], &b = LIGHTS[i + 1];
            float t = b.h > a.h ? (h - a.h) / (b.h - a.h) : 0;
            return {h, a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.addB + (b.addB - a.addB) * t};
        }
    return LIGHTS[0];
}

static void applyWeather(int vw, int vh);
static void drawWorld() {
    fill(0, 0, SW, SH, argb(0, 0, 0));
    int vw = viewW(), vh = viewH();
    gWorldFb.assign((size_t)vw * vh, argb(0, 0, 0));
    gTarget = gWorldFb.data(); gTW = vw; gTH = vh; gTS = 1;
    drawWorldView();
    applyWeather(vw, vh);
    gTarget = gFb.data(); gTW = SW; gTH = SH; gTS = RS;
    const int X0 = gModernUI ? 0 : VP_X * RS, Y0 = gModernUI ? 0 : VP_Y * RS;
    const int W = gModernUI ? PW : VP_W * RS, H = gModernUI ? PH : VP_H * RS;
    // The light of the hour (lightNow): day is untouched, the rest of the day tinted.
    Light L = lightNow();
    float t = (L.r < 0.999f || L.g < 0.999f || L.b < 0.999f || L.addB > 0.5f) ? 1.f : 0.f;
    uint8_t lr[256], lg[256], lb[256];
    for (int v = 0; v < 256; ++v) {
        lr[v] = uint8_t(std::min(255.f, v * L.r));
        lg[v] = uint8_t(std::min(255.f, v * L.g));
        lb[v] = uint8_t(std::min(255.f, v * L.b + L.addB));
    }
    for (int y = 0; y < H; ++y) {
        const uint32_t* row = &gWorldFb[(size_t)std::min(vh - 1, y * vh / H) * vw];
        uint32_t* out = &gFb[(size_t)(Y0 + y) * PW + X0];
        if (t <= 0) { for (int x = 0; x < W; ++x) out[x] = row[std::min(vw - 1, x * vw / W)]; continue; }
        for (int x = 0; x < W; ++x) {
            uint32_t c = row[std::min(vw - 1, x * vw / W)];
            out[x] = 0xFF000000u | lr[(c >> 16) & 255] << 16 | lg[(c >> 8) & 255] << 8 | lb[c & 255];
        }
    }
}

// ---- Weather (this port's own): the desert's dust storm, the fog round the Grey Abbot's temple ----
// The desert: where the ground about you is sand (cells mostly yellow). The storm comes in from the
// edges of sight as you enter, until you see only a few cells round you; the map is no use in it,
// and the view is held close. The fog lies round the temple in the north-east.
static float gWeatherT = 0;
static bool sandCell(int c) {
    static std::vector<char> sand;
    if (sand.empty() && gCellImg) {
        sand.assign(640, 0);
        for (int k = 0; k < 640; ++k) {
            int n = 0;
            for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) {
                uint32_t v = gCellImg->px[((k / 40) * 8 + j) * gCellImg->w + (k % 40) * 8 + i];
                int r = (v >> 16) & 255, g = (v >> 8) & 255, b = v & 255;
                n += r > 200 && g > 200 && b < 150;
            }
            sand[k] = n >= 32;
        }
    }
    return c >= 0 && c < (int)sand.size() && sand[c];
}
static float desertHere() {   // how much of the ground round you is sand
    if (gInside >= 0) return 0;
    int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3, n = 0, t = 0;
    for (int j = -12; j <= 12; j += 3) for (int i = -12; i <= 12; i += 3) { ++t; n += sandCell(mapCell((cx + i) & 2047, (cy + j) & 2047)); }
    return float(n) / t;
}
static float fogHere() {
    if (gInside >= 0 && gInside != 46) return 0;
    float d = std::hypot(float((gPlayer.x >> 3) - 1868), float((gPlayer.y >> 3) - 345));
    return d < 110 ? 1.f : d < 150 ? (150 - d) / 40 : 0.f;
}
static void weatherTick(float dt) {
    bool out = gState == ST_PLAY || gState == ST_TOWN || gState == ST_INV || gState == ST_MAP || gState == ST_OPTIONS;
    float dTarget = out && desertHere() > 0.55f ? 1.f : 0.f;
    float fTarget = out ? fogHere() : 0.f;
    gDust += std::max(-dt / 2.f, std::min(dt / 3.f, dTarget - gDust));   // in over 3 s, out over 2
    gFog += std::max(-dt / 2.f, std::min(dt / 4.f, fTarget - gFog));
    gWeatherT += dt;
}
static uint32_t hash2(int x, int y) { uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
static float smoothNoise(float x, float y) {   // value noise, smooth
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    auto v = [](int a, int b) { return (hash2(a, b) & 1023) / 1023.f; };
    float a = v(xi, yi), b = v(xi + 1, yi), c = v(xi, yi + 1), d = v(xi + 1, yi + 1);
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
}
// Over the world view (world pixels): beyond a circle round you, dust (or fog), thicker outward.
static void applyWeather(int vw, int vh) {
    if (gDust < 0.01f && gFog < 0.01f) return;
    float px = gPlayer.x - gCamX, py = gPlayer.y - 6 - gCamY;
    float diag = std::hypot(float(vw), float(vh)) * 0.6f;
    float rDust = diag + (34 - diag) * gDust, rFog = diag + (64 - diag) * gFog;   // clear radius, px
    float t = gWeatherT;
    for (int y = 0; y < vh; ++y) {
        uint32_t* row = &gWorldFb[(size_t)y * vw];
        for (int x = 0; x < vw; ++x) {
            float d = std::hypot(x - px, y - py);
            int wx = x + int(gCamX), wy = y + int(gCamY);
            uint32_t c = row[x];
            if (gDust > 0.01f && d > rDust - 26) {   // the storm: sand blowing west to east, in gusts
                float a = std::min(1.f, (d - (rDust - 26)) / 40.f) * (0.6f + 0.4f * gDust);
                float n = smoothNoise((wx - t * 90) / 18.f, wy / 9.f) * 0.6f + smoothNoise((wx - t * 140) / 6.f, wy / 3.f) * 0.4f;
                int r = 150 + int(n * 60), g = 105 + int(n * 45), b = 55 + int(n * 25);   // dust, browner than sand
                if ((hash2(wx - int(t * 160), wy) & 63) == 0) { r = 245; g = 225; b = 170; }   // a grain catching the light
                c = blend(c, argb(r, g, b), uint8_t(std::min(0.99f, a) * 255));
            }
            if (gFog > 0.01f && d > rFog - 40) {   // the fog: slow, pale, drifting
                float a = std::min(1.f, (d - (rFog - 40)) / 60.f) * (0.6f + 0.35f * gFog);
                float n = smoothNoise((wx + t * 6) / 40.f, (wy + t * 3) / 28.f) * 0.7f + smoothNoise((wx - t * 10) / 14.f, wy / 12.f) * 0.3f;
                a *= 0.6f + 0.4f * n;
                int v = 150 + int(n * 40);
                c = blend(c, argb(v, v + 4, v + 14), uint8_t(std::min(0.94f, a) * 255));
            }
            row[x] = c;
        }
    }
}

static void say(const std::string& t);
static void openMap() {   // the paper map - no use in a dust storm
    if (gDust > 0.4f) { say("The dust is too thick - you can't make out your map."); return; }
    gState = ST_MAP;
}
// Forests (the user, 2026-12-03): among the trees you cannot zoom out at all. A tree cell is a
// solid one (class 1) drawn mostly green; a forest is where they fill much of the ground round you.
static bool treeCell(int c) {
    static std::vector<int8_t> t;
    if (c < 0 || c >= 640 || !gCellImg) return false;
    if (t.empty()) {
        t.assign(640, 0);
        for (int k = 0; k < 640; ++k) {
            int green = 0;
            for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) {
                uint32_t v = gCellImg->px[((k / 40) * 8 + j) * gCellImg->w + (k % 40) * 8 + i];
                int r = (v >> 16) & 255, g = (v >> 8) & 255, b = v & 255;
                if ((v >> 24) && g > r + 40 && g > b + 40) green++;
            }
            t[k] = green >= 20;
        }
    }
    return t[c];
}
static float forestShare(int hx, int hy) {   // trees' share of the ground within 16 cells
    int n = 0, all = 0;
    for (int j = -16; j <= 16; j += 2)
        for (int i = -16; i <= 16; i += 2, ++all) {
            int x = (hx + i) & 2047, y = (hy + j) & 2047;
            if (classAt(x, y) == 1 && treeCell(cellAt(x, y))) n++;
        }
    return float(n) / all;
}
static bool inForest() {
    if (gInside >= 0 || gDungeon || gOtherDim || gBoundOn) return false;
    static int lx = -1, ly = -1; static bool was = false;
    int hx = (gPlayer.x >> 3) & 2047, hy = (gPlayer.y >> 3) & 2047;
    if (hx == lx && hy == ly) return was;
    lx = hx; ly = hy;
    float f = forestShare(hx, hy);
    was = was ? f > 0.18f : f > 0.25f;   // (a little apart, so the edge of a wood does not flicker)
    return was;
}
static void zoomBy(float f) {   // (underground: from no further out than twice the distance; in a forest: not at all)
    float lo = inForest() ? 1.0f : gBoundOn ? 0.5f : VIEW_MIN;
    gView = std::max(lo, std::min(VIEW_MAX, std::max(gView, lo) * f));
}

static void openSettings();
#include "modernui.inc"
#include "editor.inc"
static void handleKey(SDL_Keycode key);
#include "coop.inc"
static void updateBounds() {
    int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3;
    gBoundOn = false;
    if (gInside >= 0 || gState == ST_EDITOR) return;
    if (const EdLabel* l = labelAt(cx, cy)) { gBx0 = l->x0 * 4; gBy0 = l->y0 * 4; gBx1 = (l->x1 + 1) * 4; gBy1 = (l->y1 + 1) * 4; gBoundOn = true; }
    else if (gOtherDim) { gBx0 = 192; gBy0 = 1216; gBx1 = 256; gBy1 = 1280; gBoundOn = true; }   // Irial's room among the stars
    else if (gDungeon) { gBx0 = 0; gBy0 = 1024; gBx1 = 256; gBy1 = 1280; gBoundOn = true; }        // the deeps
}

static const uint32_t INK = 0xFF201810;  // dark ink on the parchment and the white pages

static void arrowRight(int x, int y, uint32_t c);

static void scrollText(const std::vector<std::string>& lines) {
    for (int i = 0; i < (int)lines.size() && i < SCROLL_LINES; ++i)
        text(SCROLL_X, SCROLL_Y + i * 10, lines[i], INK);
}

// The stone screen: the world in its window, the frame over it, the sky for the time of day, the
// scroll (a message, the pack, or how you are) and the outline of the chosen button.
static void drawHud() {
    auto& gui = gFrames["icons"];
    if (!gui.empty()) drawImage(gui[0].img, 0, 0);
    auto& sky = gFrames["sky"];
    if (sky.size() >= 6) {
        // LORE.EXE cs:2888: hour 0 -> 4, 1-2 -> 5, 3-4 -> 0, 5-10 -> 1, 11-12 -> 2, 13-14 -> 3, 15 -> 4.
        static const int bySky[16] = {4, 5, 5, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 3, 3, 4};
        drawImage(sky[bySky[gHour & 15]].img, SKY_X, SKY_Y);
    }
    // The candle (cs:4104): it burns down as you weaken. h = 62 * HP / 192; ten pieces in a column
    // at x 272 (SKY.16: wax 14..6 while 8i < h + 2, else bare wall 23..15; 24 at the top), the
    // flame (GAMEART 0,1,2,1 ...) at (280, 66 - h). Only x 272-303 belongs to the candle.
    if (sky.size() >= 25 && gState != ST_TITLE) {
        int h = std::max(0, std::min(62, 62 * gPlayer.hp / 192));
        auto clip = [](Image* im, int x, int y, int maxw) {
            if (!im) return;
            for (int j = 0; j < im->h; ++j)
                for (int i = 0; i < im->w && i < maxw; ++i) put(x + i, y + j, im->px[j * im->w + i]);
        };
        for (int i = 0; i < 9; ++i) {
            bool wax = h != 0 && 8 * i < h + 2;
            clip(sky[wax ? 14 - i : 23 - i].img, 272, 88 - 8 * i, 32);
        }
        clip(sky[24].img, 272, 0, 32);
        auto& art = gFrames["gameart"];
        if (gPlayer.hp > 0 && art.size() > 2) {
            static const int flame[4] = {0, 1, 2, 1};
            Image* fl = art[flame[gTicks % 4]].img;
            // Only the candle's own column: the flame may not spill over the frame.
            for (int j = 0; j < fl->h; ++j)
                for (int i = 0; i < fl->w; ++i)
                    if (280 + i < 304 && 66 - h + j >= 0) put(280 + i, 66 - h + j, fl->px[j * fl->w + i]);
        }
    }
    std::vector<std::string> lines;
    char buf[96];
    if (inConversation()) {                         // a conversation on the scroll: pages, then replies
        gConvCols = SCROLL_COLS; gConvRows = SCROLL_LINES;
        auto cl = convLines(gConvCols);
        if (convMorePages() || gChoices.empty()) {
            for (int i = 0; i < SCROLL_LINES; ++i) {
                size_t k = (size_t)gConvPage * SCROLL_LINES + i;
                if (k < cl.size()) lines.push_back(cl[k]);
            }
            scrollText(lines);
            arrowRight(SCROLL_X + SCROLL_COLS * 8 - 4, SCROLL_Y + 40, INK);
        } else {
            for (int i = 0; i < (int)gChoices.size() && i < SCROLL_LINES; ++i) {
                int k = std::max(0, gChoiceSel - (SCROLL_LINES - 1)) + i;
                if (k >= (int)gChoices.size()) break;
                if (k == gChoiceSel) arrowRight(SCROLL_X - 10, SCROLL_Y + i * 10, INK);
                text(SCROLL_X, SCROLL_Y + i * 10, gChoices[k].first.substr(0, SCROLL_COLS), INK);
                hitRow(&gChoiceSel, k, (SCROLL_X - 10) * RS, (SCROLL_Y + i * 10 - 1) * RS, (SCROLL_COLS * 8 + 10) * RS, 10 * RS);
            }
        }
    } else if (!gChoices.empty()) {                       // a choice: the arrow picks
        for (int i = 0; i < (int)gChoices.size() && i < SCROLL_LINES; ++i) {
            int k = std::max(0, gChoiceSel - (SCROLL_LINES - 1)) + i;
            if (k >= (int)gChoices.size()) break;
            if (k == gChoiceSel) arrowRight(SCROLL_X - 10, SCROLL_Y + i * 10, INK);
            text(SCROLL_X, SCROLL_Y + i * 10, gChoices[k].first.substr(0, SCROLL_COLS), INK);
            hitRow(&gChoiceSel, k, (SCROLL_X - 10) * RS, (SCROLL_Y + i * 10 - 1) * RS, (SCROLL_COLS * 8 + 10) * RS, 10 * RS);
        }
    } else if (gState == ST_INV) {
        snprintf(buf, sizeof buf, "The %s", gPlayer.klass.c_str()); lines.push_back(buf);
        snprintf(buf, sizeof buf, "Gold %d   Food %d", gPlayer.gold, gPlayer.food); lines.push_back(buf);
        if (gPlayer.objects.empty()) lines.push_back("You carry nothing else.");
        int room = (int)SCROLL_LINES - 2, n = (int)gPlayer.objects.size();   // the rest scrolls (Up/Down)
        gInvTop = std::max(0, std::min(gInvTop, n - room));
        for (int i = gInvTop; i < n && (int)lines.size() < (int)SCROLL_LINES; ++i) lines.push_back(objectName(gPlayer.objects[i]));
        scrollText(lines);
        if (gInvTop > 0) arrowRight(SCROLL_X + SCROLL_COLS * 8 - 4, SCROLL_Y + 20, INK);   // more above
        if (gInvTop + room < n) arrowRight(SCROLL_X + SCROLL_COLS * 8 - 4, SCROLL_Y + 40, INK);   // more below
    } else if (gPaused) {
        scrollText({"Paused.", "", "Press F10 or Enter to go on."});
    } else if (!gScroll.empty()) {
        for (int i = 0; i < SCROLL_LINES; ++i) {
            size_t k = (size_t)gScrollPage * SCROLL_LINES + i;
            if (k < gScroll.size()) lines.push_back(gScroll[k]);
        }
        scrollText(lines);
        if (scrollMore()) arrowRight(SCROLL_X + SCROLL_COLS * 8 - 4, SCROLL_Y + 40, INK);
    } else {
        snprintf(buf, sizeof buf, "The %s", gPlayer.klass.c_str()); lines.push_back(buf);
        snprintf(buf, sizeof buf, "Health %d of 192", gPlayer.hp); lines.push_back(buf);
        snprintf(buf, sizeof buf, "Gold %d   Food %d", gPlayer.gold, gPlayer.food); lines.push_back(buf);
        snprintf(buf, sizeof buf, "Score %ld", gPlayer.score); lines.push_back(buf);
        scrollText(lines);
    }
    if (gButtonShow > 0) {
        uint32_t c = argb(255, 220, 90);
        int x0 = BTN_X[gButton][0], x1 = BTN_X[gButton][1];
        fill(x0, BTN_Y0, x1 - x0 + 1, 1, c); fill(x0, BTN_Y1, x1 - x0 + 1, 1, c);
        fill(x0, BTN_Y0, 1, BTN_Y1 - BTN_Y0 + 1, c); fill(x1, BTN_Y0, 1, BTN_Y1 - BTN_Y0 + 1, c);
    }
}

// ---- The opening story, as LORE.EXE draws it (cs:4C86) ----
// Eight white pages in a black-lined frame with knotwork corners; each picture solid at its
// place, the text (CREATE.DAT, in the proportional font TOL.PCS, black) flowing around it. The
// last page is the tavern: a red hand picks your calling; then that calling's portrait page.
struct PcsGlyph { int w = 0, h = 0; uint8_t rows[16] = {}; };
static PcsGlyph gPcs[96];                    // characters 0x20 upwards
static std::vector<std::string> gCreateRaw;  // CREATE.DAT's sections as stored ('{' indent, '_' soft hyphen)
static float gHandX = 112;                   // the tavern hand, sliding 8 px a tick to 112 + 56*k
static bool storyPickPage(int page) { return page == 7; }

static void loadStoryText() {
    auto it = gPak.find("data/story.pcs");
    if (it != gPak.end() && it->second.size() > 2) {
        auto& d = it->second;
        int n = std::min<int>(96, d[0] | d[1] << 8);
        for (int i = 0; i < n && 2 + i * 2 + 1 < (int)d.size(); ++i) {
            size_t o = d[2 + i * 2] | d[3 + i * 2] << 8;
            if (o + 4 > d.size()) continue;
            PcsGlyph& g = gPcs[i];
            g.w = d[o] | d[o + 1] << 8; g.h = std::min(16, d[o + 2] | d[o + 3] << 8);
            for (int r = 0; r < g.h && o + 4 + r < d.size(); ++r) g.rows[r] = d[o + 4 + r];
        }
    }
    auto t = gPak.find("data/create_raw.txt");
    if (t != gPak.end()) {
        std::string cur;
        for (uint8_t c : t->second) { if (c == '\n') { gCreateRaw.push_back(cur); cur.clear(); } else cur += (char)c; }
    }
}
static int pcsAdvance(char c) {
    if ((unsigned char)c <= 0x20) return 5;
    if (c == '{') return 15;
    if (c == '_') return 0;
    int i = (unsigned char)c - 0x20;
    return i < 96 ? gPcs[i].w + 2 : 5;
}
static void pcsGlyph(char c, int x, int y) {
    int i = (unsigned char)c - 0x20;
    if (i <= 0 || i >= 96 || y >= 192) return;
    const PcsGlyph& g = gPcs[i];
    for (int r = 0; r < g.h; ++r)
        for (int b = 0; b < 8; ++b)
            if (g.rows[r] & (0x80 >> b)) put(x + b, y + r, argb(0, 0, 0));
}

// Where the text may go: two bands so it can flow around the picture (cs:47A2).
struct TextArea { int l0, r0, l1, r1, ysplit, yend; };
static int areaLeft(const TextArea& a, int y) { return a.ysplit < y && y < a.yend ? a.l1 : a.l0; }
static int areaRight(const TextArea& a, int y) { return a.ysplit < y && y < a.yend ? a.r1 : a.r0; }

// Lays out (and draws) text greedily, word by word; a word may break at a '_' with a '-'.
static void flowText(const std::string& t, const TextArea& a, int& x, int& y) {
    size_t i = 0;
    while (i < t.size()) {
        if ((unsigned char)t[i] <= 0x20) { x += 5; ++i; continue; }
        size_t j = i;
        while (j < t.size() && (unsigned char)t[j] > 0x20) ++j;
        std::string w = t.substr(i, j - i);
        i = j;
        for (int guard = 0; !w.empty() && guard < 20; ++guard) {
            int width = 0;
            for (char c : w) width += pcsAdvance(c);
            if (x + width <= areaRight(a, y)) {
                for (char c : w) { if (c != '_' && c != '{') pcsGlyph(c, x, y); x += pcsAdvance(c); }
                break;
            }
            // Break at the last soft hyphen that still fits with its '-', else on a new line.
            int best = -1, acc = 0, dash = pcsAdvance('-');
            for (int k = 0; k < (int)w.size(); ++k) {
                if (w[k] == '_' && x + acc + dash <= areaRight(a, y)) best = k;
                acc += pcsAdvance(w[k]);
            }
            if (best > 0) {
                for (int k = 0; k < best; ++k) { if (w[k] != '{') pcsGlyph(w[k], x, y); x += pcsAdvance(w[k]); }
                pcsGlyph('-', x, y);
                w = w.substr(best + 1);
            } else if (x == areaLeft(a, y)) {   // a word longer than the line: set it anyway
                for (char c : w) { if (c != '_' && c != '{') pcsGlyph(c, x, y); x += pcsAdvance(c); }
                break;
            }
            y += 8;
            x = areaLeft(a, y);
        }
    }
}

// Pages 1-7: picture position and text bands (LORE.EXE ds:3544/3552 and ds:34F0 ...).
struct StoryPage { int px, py; TextArea area; };
static const StoryPage STORY[7] = {
    {16, 20, {192, 308, 12, 308, 120, 200}}, {144, 21, {12, 140, 12, 308, 108, 200}},
    {144, 64, {12, 308, 12, 140, 56, 164}},  {16, 21, {188, 308, 12, 308, 116, 200}},
    {16, 57, {12, 308, 182, 308, 44, 148}},  {120, 78, {12, 308, 12, 123, 60, 200}},
    {112, 12, {20, 116, 20, 308, 116, 200}}};

// The curtain between pages: black bands close from top and bottom, then the new page opens
// from the middle (cs:4A7E), 25 steps each way.
static float gCurtain = -1;          // seconds into the curtain; -1: none
static std::function<void()> gCurtainThen;
static const float CURTAIN_STEP = 0.017f;
static void curtainTo(std::function<void()> then) {
    if (gCurtain >= 0) return;
    gCurtain = 0;
    gCurtainThen = std::move(then);
}
static void drawCurtain() {
    if (gCurtain < 0) return;
    int step = int(gCurtain / CURTAIN_STEP);
    if (step < 25) {                 // closing over the old page
        int sz = step * 4 + 4;
        fill(0, 0, SW, sz, argb(0, 0, 0));
        fill(0, SH - sz, SW, sz, argb(0, 0, 0));
    } else {                         // opening onto the new one
        int sz = std::max(0, 100 - (step - 25) * 4 - 4);
        fill(0, 0, SW, sz, argb(0, 0, 0));
        fill(0, SH - sz, SW, sz, argb(0, 0, 0));
    }
}
static void updateCurtain(float dt) {
    if (gCurtain < 0) return;
    float before = gCurtain;
    gCurtain += dt;
    if (before < 25 * CURTAIN_STEP && gCurtain >= 25 * CURTAIN_STEP && gCurtainThen) { auto f = gCurtainThen; gCurtainThen = nullptr; f(); }
    if (gCurtain >= 50 * CURTAIN_STEP) gCurtain = -1;
}

static std::string settingsPath() { return SAVE_DIR + "settings.txt"; }
// ---- Debug (F10 in play): the map editor, ghost, invincible, the hour ----
// In every build, the browser's and the downloads' too (a build made with -DTOL_DEBUG=OFF leaves
// it out altogether).
#ifndef TOL_DEBUG
#define TOL_DEBUG 1
#endif
static bool debugAllowed() {   // (everywhere it is built in: the user's own wish, 2026-12-03)
    return TOL_DEBUG != 0;
}
static bool gWorldMusic = true;     // Settings, World music: tunes for places (this port's own)
static std::string gTestTune;       // Settings, Music test: the tune being tried
static void applySettings() {
    Music::setMode(gMusicMode);
    Music::setVolume(gMusicVol);
    Music::setSfx(gSounds);
}
static void loadSettings() {
    FILE* f = fopen(settingsPath().c_str(), "r");
    if (!f) return;
    int m = 1, v = 8, c = 1, fx = 1, ui = 1, gl = 0, gh = 0, inv = 0, ed = 1;
    int got = fscanf(f, "music %d volume %d controls %d sounds %d interface %d glide %d ghost %d invincible %d edits %d",
                     &m, &v, &c, &fx, &ui, &gl, &gh, &inv, &ed);
    (void)ed; (void)gl;   // (map edits are always used; glide is gone)
    int wm = 1;
    if (fscanf(f, " world %d", &wm) == 1) gWorldMusic = wm != 0;
    int fast = 0;
    if (fscanf(f, " speed %d", &fast) == 1) gGameSpeed = 0.25f * float(1 << std::max(0, std::min(2, fast)));
    if (got >= 4) gSounds = fx != 0;
    if (got >= 8) { gModernUI = ui != 0; gGhost = gh != 0 && debugAllowed(); gInvincible = inv != 0 && debugAllowed(); }
    if (got >= 2) {
        gMusicMode = (MusicMode)std::max(0, std::min(2, m));
        gMusicVol = std::max(0, std::min(10, v));
    }
    if (got >= 3) gModern = c != 0;
    fclose(f);
}
static void saveSettings() {
    FILE* f = fopen(settingsPath().c_str(), "w");
    if (!f) return;
    fprintf(f, "music %d volume %d controls %d sounds %d interface %d glide 0 ghost %d invincible %d edits 1 world %d speed %d\n",
            (int)gMusicMode, gMusicVol, gModern ? 1 : 0, gSounds ? 1 : 0, gModernUI ? 1 : 0,
            gGhost ? 1 : 0, gInvincible ? 1 : 0, gWorldMusic ? 1 : 0, speedLevel());
    fclose(f);
#ifdef __EMSCRIPTEN__
    EM_ASM({ FS.syncfs(false, function(err) {}); });
#endif
}

// Which tune goes with the screen: the title's on the title (and Settings, as a preview), one of
// the eight story tunes per page of the opening story, none in the world (as in the original).
// Tunes for places (this port's own; the original is silent in the world): a music area painted in
// the editor first, then by building - an inn (where an innkeeper lives) the title tune, the
// Ganestor tavern the tavern page's, the Regent's castle the High King's, the Warden's castle the
// Council's, the temple the wizards', the prison the summons' - and the dungeons the barbarians'.
static std::string musicAreaAt(int cx, int cy);
static std::string worldTune() {
    if (!gWorldMusic) return "";
    int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3;
    std::string area = musicAreaAt(cx, cy);
    if (!area.empty()) return area == "none" ? "" : area;
    if (gInside >= 0 && gInside < (int)gBuildings.size()) {
        int type = gBuildings[gInside].type;
        if (type == 9) return "creat8";
        for (int t = 0; t < 71; ++t)
            if (gTypes[t].nameClass == 6 && gHome[t] < 118 && gLocs[gHome[t]].bf != 255 && (gLocs[gHome[t]].bf & 63) == gInside) return "title1";
        if (type == 0) return "creat1";
        if (type == 7) return "creat6";
        if (type == 12) return "creat3";
        if (type == 11) return "creat7";
        return "";
    }
    if (gDungeon || inMadeDungeon()) return "creat2";
    return "";
}
static void updateMusic() {
    std::string want;
    if (gState == ST_SETTINGS && !gTestTune.empty()) want = gTestTune;
    else if (gState == ST_EDITOR && edChoosingTune()) want = edChosenTune();
    else if (gState == ST_PLAY || gState == ST_TOWN || gState == ST_INV || gState == ST_MAP || gState == ST_DEBUG) want = worldTune();
    else if (gState == ST_TITLE || gState == ST_SETTINGS) want = "title1";
    else if (gState == ST_STORY) want = "creat" + std::to_string(gStoryPage % 8 + 1);
    else if (gState == ST_CREATE) want = "creat8";
    else if (gState == ST_ENDING) want = gEndPage >= 4 ? "end2" : "end1";
    if (want.empty()) { Music::stop(); return; }
    auto it = gPak.find("music/" + want + ".m");
    Music::play(want, it != gPak.end() ? &it->second : nullptr);
}

static float gTitleT = 0;
static const float TITLE_DOORS = 2.4f, TITLE_SLAB = 0.6f, TITLE_CARVE = 2.6f, TITLE_COLOUR = 0.9f;
static const float TITLE_LOGO = TITLE_SLAB + TITLE_CARVE + TITLE_COLOUR + 0.4f;

static const int TITLE_LOGO_X = 48, TITLE_LOGO_Y = 0;   // LORE.EXE cs:5054

// A plain pointer: a small filled triangle pointing right (title) or up (the tavern).
static void arrowRight(int x, int y, uint32_t c) {
    for (int i = 0; i < 8; ++i) fill(x + i, y + i / 2, 1, 8 - (i / 2) * 2, c);
}

// Draws the columns of `top` left of `edge` (a ragged, chipped edge) over what is there.
static void revealImage(Image* top, int x0, int y0, float edge) {
    if (!top) return;
    for (int j = 0; j < top->h; ++j) {
        float e = edge + ((j * 7 + int(edge) * 3) % 5) - 2;
        for (int i = 0; i < top->w && i < e; ++i) put(x0 + i, y0 + j, top->px[j * top->w + i]);
    }
}

// ---- The title's menu, in the menu picture's own lettering (TITLE1 frame 4) ----
// The picture holds two lines - Start new game, Return to Times of Lore - and the (c)1988 Origin
// line. They are taken apart here: the two lines kept whole, single letters cut out to spell
// Settings, Credits and Exit (C, D and X made from pieces of G, I, O and W), and the Origin line
// lifted out to sit small at the top right.
struct Glyph { int w = 0, h = 12; std::vector<uint32_t> px; };
static Image gMenuLine[5];       // the five menu lines, ready to draw
static Image gOriginLine;        // (c)1988 Origin, its coloured pixels only
static bool gMenuBuilt = false;

static bool greyInk(uint32_t c) {   // the letters are greys and white; the logo is coloured
    if (!(c >> 24)) return false;
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return std::abs(r - g) < 24 && std::abs(g - b) < 24 && (r + g + b) > 120;
}
static Glyph cutGlyph(Image* m, int x0, int x1, int y0) {
    Glyph gl; gl.w = x1 - x0 + 1; gl.px.assign(gl.w * gl.h, 0);
    for (int y = 0; y < gl.h; ++y)
        for (int x = 0; x < gl.w; ++x) {
            uint32_t c = m->px[(y0 + y) * m->w + x0 + x];
            if (greyInk(c)) gl.px[y * gl.w + x] = c;
        }
    return gl;
}
static Image wordImage(const std::vector<Glyph>& glyphs) {
    Image im; im.h = 12;
    for (auto& g : glyphs) im.w += g.w + 2;
    im.px.assign(std::max(1, im.w) * im.h, 0);
    int x = 0;
    for (auto& g : glyphs) {
        for (int y = 0; y < g.h; ++y) for (int i = 0; i < g.w; ++i) if (g.px[y * g.w + i]) im.px[y * im.w + x + i] = g.px[y * g.w + i];
        x += g.w + 2;
    }
    return im;
}
static void buildTitleMenu() {
    gMenuBuilt = true;
    auto& logo = gFrames["title1"];
    if (logo.size() < 4) return;
    Image* m = logo[3].img;
    if (m->w < 272 || m->h < 68) return;
    auto line = [&](int y0) {   // a whole line, letters only
        Image im; im.w = m->w; im.h = 12; im.px.assign(im.w * im.h, 0);
        int lo = im.w, hi = 0;
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < im.w; ++x) {
                if (y0 > 0 && x >= 112 && x <= 121) continue;   // the Origin star's tip, between TO and TIMES
                uint32_t c = m->px[(y0 + y) * m->w + x];
                if (greyInk(c)) { im.px[y * im.w + x] = c; lo = std::min(lo, x); hi = std::max(hi, x); }
            }
        Image out; out.w = std::max(1, hi - lo + 1); out.h = 12; out.px.assign(out.w * 12, 0);
        for (int y = 0; y < 12; ++y) for (int x = 0; x < out.w; ++x) out.px[y * out.w + x] = im.px[y * im.w + lo + x];
        return out;
    };
    gMenuLine[0] = line(0);
    gMenuLine[1] = line(17);
    // Letters (columns in the picture; first line rows 0-11, second 17-28).
    Glyph S = cutGlyph(m, 48, 57, 0), E = cutGlyph(m, 129, 141, 0), T = cutGlyph(m, 29, 38, 17);
    Glyph I = cutGlyph(m, 132, 135, 17), N = cutGlyph(m, 115, 126, 0), G = cutGlyph(m, 167, 180, 0);
    Glyph R = cutGlyph(m, 1, 13, 17), O = cutGlyph(m, 187, 200, 17), W = cutGlyph(m, 143, 160, 0);
    // C: the O, opened on its right side.
    Glyph C = O;
    for (int y = 3; y < C.h - 3; ++y) for (int x = C.w * 6 / 10; x < C.w; ++x) C.px[y * C.w + x] = 0;
    (void)G;
    // D: the I's stroke with the right half of the O.
    Glyph D; D.w = I.w + 1 + O.w / 2 + 1; D.px.assign(D.w * D.h, 0);
    for (int y = 0; y < D.h; ++y) {
        for (int x = 0; x < I.w; ++x) D.px[y * D.w + x] = I.px[y * I.w + x];
        for (int x = O.w / 2; x < O.w; ++x) if (O.px[y * O.w + x]) D.px[y * D.w + I.w + 1 + x - O.w / 2] = O.px[y * O.w + x];
    }
    // X: the W's first stroke, stretched across, and its mirror.
    Glyph X; X.w = 11; X.px.assign(X.w * X.h, 0);
    int ws = W.w / 4;   // the first down-stroke of the W
    for (int y = 0; y < X.h; ++y)
        for (int x = 0; x < ws; ++x) {
            uint32_t c = W.px[y * W.w + x];
            if (!c) continue;
            int dx = (y * (X.w - 3)) / (X.h - 1);   // along the diagonal
            for (int k = 0; k < 2; ++k) {
                int a = std::min(X.w - 1, dx + k), b = X.w - 1 - a;
                X.px[y * X.w + a] = c; X.px[y * X.w + b] = c;
            }
            break;
        }
    gMenuLine[2] = wordImage({S, E, T, T, I, N, G, S});
    gMenuLine[3] = wordImage({C, R, E, D, I, T, S});
    gMenuLine[4] = wordImage({E, X, I, T});
    // The Origin line: everything coloured below the second line.
    int y0 = 29, h = m->h - y0, lo = m->w, hi = 0;
    for (int y = 17; y < m->h; ++y)
        for (int x = 0; x < m->w; ++x) if ((m->px[y * m->w + x] >> 24) && !greyInk(m->px[y * m->w + x])) { lo = std::min(lo, x); hi = std::max(hi, x); y0 = std::min(y0, y); }
    h = m->h - y0;
    gOriginLine.w = std::max(1, hi - lo + 1); gOriginLine.h = h; gOriginLine.px.assign(gOriginLine.w * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < gOriginLine.w; ++x) {
            uint32_t c = m->px[(y0 + y) * m->w + lo + x];
            if ((c >> 24) && (c & 0xFFFFFF) && !greyInk(c)) gOriginLine.px[y * gOriginLine.w + x] = c;   // its colours only
        }
}
static const int TITLE_ITEMS = 5;
static const int MENU_Y0 = 125, MENU_STEP = 15;

static void drawTitle() {
    fill(0, 0, SW, SH, argb(0, 0, 0));
    auto& doors = gFrames["title2"];
    auto& logo = gFrames["title1"];
    float t = gTitleT;
    if (t < TITLE_DOORS) {
        // Doors swing open onto the landscape.
        int n = std::min<int>(4, (int)doors.size());
        if (n > 0) {
            int f = std::min(n - 1, int(t / TITLE_DOORS * n));
            drawImage(doors[f].img, TITLE_LOGO_X, TITLE_LOGO_Y);
        }
        return;
    }
    // The bare slab; the words chipped out of it left to right; then the colour sweeps in.
    if (logo.size() >= 3) {
        float lt = t - TITLE_DOORS;
        int x0 = TITLE_LOGO_X, w = logo[0].w;
        float carve = std::max(0.f, std::min(1.f, (lt - TITLE_SLAB) / TITLE_CARVE));
        float colour = std::max(0.f, std::min(1.f, (lt - TITLE_SLAB - TITLE_CARVE) / TITLE_COLOUR));
        drawImage(logo[0].img, x0, TITLE_LOGO_Y);
        if (carve > 0) revealImage(logo[1].img, x0, TITLE_LOGO_Y, carve * (w + 4));
        if (colour > 0) revealImage(logo[2].img, x0, TITLE_LOGO_Y, colour * (w + 4));
    }
    if (t < TITLE_DOORS + TITLE_LOGO) return;
    // The menu: the original's two lines, then Settings, Credits, Exit in the same lettering.
    if (!gMenuBuilt) buildTitleMenu();
    for (int i = 0; i < TITLE_ITEMS; ++i)
        if (gMenuLine[i].w > 1) {
            drawImage(&gMenuLine[i], (SW - gMenuLine[i].w) / 2, MENU_Y0 + i * MENU_STEP);
            hitRow(&gSel, i, ((SW - gMenuLine[i].w) / 2 - 8) * RS, (MENU_Y0 + i * MENU_STEP - 2) * RS, (gMenuLine[i].w + 16) * RS, MENU_STEP * RS);
        }
    if (doors.size() > 4) drawImage(doors[4].img, 0, MENU_Y0 + gSel * MENU_STEP - 2);   // the red hand
    // (c)1988 Origin, small, at the top right.
    if (gOriginLine.w > 1) imageFine(&gOriginLine, PW - gOriginLine.w - 16, 12, 1);
    if (gUpdateReady) text((SW - 8 * 27) / 2, 122, "New update! Press Esc for it", argb(255, 220, 110));
}

// Settings, in the finer lettering so it all fits. Interface, Controls and Music are drop-down
// lists (Enter opens one, Up/Down choose, Enter takes it); the rest change with Left/Right.
static const int SET_N = 9;
static int gDropOpen = -1, gDropSel = 0;
static int gTestSel = 0;
static std::vector<std::string> dropChoices(int row) {
    if (row == 0) return {"Modern", "Original"};
    if (row == 1) return {"Modern", "Classic"};
    if (row == 2) return {"Off", "Original (AdLib)", "Better instruments"};
    return {};
}
static int dropValue(int row) {
    return row == 0 ? (gModernUI ? 0 : 1) : row == 1 ? (gModern ? 0 : 1) : row == 2 ? (int)gMusicMode : 0;
}
static void setDrop(int row, int v) {
    if (row == 0) gModernUI = v == 0;
    if (row == 1) { gModern = v == 0; gGliding = false; }
    if (row == 2) gMusicMode = (MusicMode)v;
}
// A panel of rows for Settings and Debug: labels, values, a help line for the chosen row.
static void drawMenuPanel(const char* title, int n, const char* const* labels, const std::string* vals, int* selp,
                          unsigned lrRows, const char* help, const char* keys) {
    int sel = *selp;
    if (gSettingsBack == ST_TITLE && gState == ST_SETTINGS) fill(0, 0, SW, SH, argb(0, 0, 0));
    else if (gModernUI) drawModernPlay();
    else { drawWorld(); drawHud(); }
    fillFine(0, 0, PW, PH, argb(0, 0, 0, 110));
    int x = 160, y = 70, w = PW - 320, h = PH - 140;
    panelFine(x, y, w, h);
    textFine(x + 40, y + 24, title, argb(255, 230, 140), 3);
    for (int i = 0; i < n; ++i) {
        int ry = y + 96 + i * 44;
        uint32_t c = i == sel ? argb(255, 230, 120) : argb(210, 205, 190);
        textFine(x + 60, ry, std::string(i == sel ? "> " : "  ") + labels[i], c);
        textFine(x + 460, ry, vals[i], c);
        // The mouse: the label presses Enter; a "< value >" is Left on its left half, Right on its right.
        if (lrRows >> i & 1) {
            int vw = std::max(120, textFineWidth(vals[i]));
            hitRow(selp, i, x + 40, ry - 8, 410, 40);
            hitRow(selp, i, x + 450, ry - 8, vw / 2 + 10, 40, SDLK_LEFT);
            hitRow(selp, i, x + 460 + vw / 2, ry - 8, vw / 2 + 10, 40, SDLK_RIGHT);
        } else hitRow(selp, i, x + 40, ry - 8, w - 80, 40);
    }
    auto lines = wrap(help, 54);
    for (int i = 0; i < (int)lines.size() && i < 2; ++i) textFine(x + 60, y + h - 110 + i * 28, lines[i], argb(170, 165, 145));
    textFine(x + 60, y + h - 44, keys, argb(130, 125, 110));
}
static void drawSettings() {
    std::string vol = std::string(gMusicVol, '#') + std::string(10 - gMusicVol, '.');
    auto onoff = [](bool b) { return std::string(b ? "On" : "Off"); };
    std::string vals[SET_N] = {
        dropChoices(0)[dropValue(0)] + "  v", dropChoices(1)[dropValue(1)] + "  v", dropChoices(2)[dropValue(2)] + "  v",
        "< " + vol + " >", "< " + onoff(gSounds) + " >", "< " + onoff(gWorldMusic) + " >",
        std::string(gTestTune.empty() ? "" : "(playing) ") + "< " + TUNE_NAMES[gTestSel] + " >",
        std::string("< ") + SPEED_NAMES[speedLevel()] + " >", ""};
    static const char* labels[SET_N] = {"Interface", "Controls", "Music", "Volume", "Sounds", "World music", "Music test", "Game speed", "Back"};
    static const char* help[SET_N] = {
        "Modern: the world fills the screen, with prompts and a pause menu (Esc). Original: the 1988 stone screen.",
        "Modern: smooth, you stop the moment you let go. Classic: a cell at a time, as in 1988.",
        "The game's own AdLib tunes, the same tunes on real instruments, or none.",
        "Left/Right: quieter or louder.",
        "The game's own sounds: steps, blows, doors.",
        "Tunes for places: inns, taverns, castles, the temple, dungeons (and your own music areas). Off: silent, as in 1988.",
        "Left/Right: choose one of the game's 11 tunes. Enter: play it (again: stop).",
        "Normal: a quarter of the original's pace. Double: half. Quadruple: the original's own speed.",
        "Enter or Esc: back."};
    if (gDropOpen < 0) drawMenuPanel("Settings", SET_N, labels, vals, &gSetSel, 0xF8, help[gSetSel], "Up/Down  Enter: open  Left/Right: change  Esc / right-click");
    else {   // an open list takes the mouse: a click off it closes it
        drawMenuPanel("Settings", SET_N, labels, vals, &gSetSel, 0xF8, help[gSetSel], "Up/Down  Enter: open  Left/Right: change  Esc / right-click");
        gHits.clear();
        hitRow(nullptr, 0, 0, 0, PW, PH, SDLK_ESCAPE, {}, false);
    }
    if (gDropOpen >= 0) {   // the open list, below its line
        int x = 160, y = 70;
        auto ch = dropChoices(gDropOpen);
        int dx = x + 440, dy = y + 96 + gDropOpen * 44 + 34;
        panelFine(dx, dy, 460, 20 + (int)ch.size() * 36);
        for (int i = 0; i < (int)ch.size(); ++i) {
            uint32_t c = i == gDropSel ? argb(255, 230, 120) : argb(210, 205, 190);
            textFine(dx + 20, dy + 14 + i * 36, (i == gDropSel ? "> " : "  ") + ch[i], c);
            hitRow(&gDropSel, i, dx + 8, dy + 8 + i * 36, 444, 36);
        }
    }
}
// Debug (F10): only where debugAllowed().
static int gDebugSel = 0;
static const int DEBUG_N = 5;
static void openDebug() {
    if (!debugAllowed()) return;
    gDebugBack = gState; gDebugSel = 0; gState = ST_DEBUG;
}
static void drawDebug() {
    auto onoff = [](bool b) { return std::string(b ? "On" : "Off"); };
    std::string vals[DEBUG_N] = {"Open", "< " + onoff(gGhost) + " >", "< " + onoff(gInvincible) + " >",
                                 "< hour " + std::to_string(gHour) + " of 16 >", ""};
    static const char* labels[DEBUG_N] = {"Map editor", "Ghost", "Invincible", "Time of day", "Back"};
    static const char* help[DEBUG_N] = {
        "Paint the map, carve caves, label dungeons and their doors, set music areas. F1 in it: all its controls.",
        "Walk through walls, water and doors.",
        "Take no harm from blows or hunger.",
        "Set the hour (night is before 3 and after 13).",
        "Enter or Esc (or F10): back to the game. (Game speed is in Settings.)"};
    drawMenuPanel("Debug", DEBUG_N, labels, vals, &gDebugSel, 0x1E, help[gDebugSel], "Up/Down  Enter  Left/Right: change  Esc / F10 / right-click: back");
}
static void openEditor();
static void debugKey(SDL_Keycode key) {
    bool ok = key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_KP_ENTER;
    if (key == SDLK_UP) gDebugSel = (gDebugSel + DEBUG_N - 1) % DEBUG_N;
    if (key == SDLK_DOWN) gDebugSel = (gDebugSel + 1) % DEBUG_N;
    int d = key == SDLK_LEFT ? -1 : key == SDLK_RIGHT ? 1 : ok ? 1 : 0;
    if (ok && gDebugSel == 0) { openEditor(); return; }
    if (d && gDebugSel == 1) gGhost = !gGhost;
    if (d && gDebugSel == 2) gInvincible = !gInvincible;
    if (d && gDebugSel == 3) gHour = (gHour + d + 16) % 16;
    if (d && gDebugSel > 0 && gDebugSel < 4) saveSettings();
    if (key == SDLK_ESCAPE || key == SDLK_F10 || (ok && gDebugSel == DEBUG_N - 1)) gState = gDebugBack;
}

static void openSettings() {
    gSettingsBack = gState;
    gSetSel = 0;
    gState = ST_SETTINGS;
}

// The story's pages are white, with the knotwork corners from INTRO2.
static void drawImageFlipV(Image* img, int x, int y) {
    if (!img) return;
    for (int j = 0; j < img->h; ++j)
        for (int i = 0; i < img->w; ++i) put(x + i, y + j, img->px[(img->h - 1 - j) * img->w + i]);
}
// The page frame (cs:4B14, cs:4C44): white, knotwork corners, black rules, the corners trimmed.
static void storyFrame() {
    const uint32_t W = argb(255, 255, 255), K = argb(0, 0, 0);
    fill(0, 0, SW, SH, W);
    auto& orn = gFrames["intro2"];
    if (orn.size() >= 3) {
        drawImage(orn[1].img, 0, 0);
        drawImage(orn[2].img, 296, 0);
        drawImageFlipV(orn[1].img, 0, 175);
        drawImageFlipV(orn[2].img, 296, 175);
    }
    for (int y : {1, 2, 4, 195, 197, 198}) fill(24, y, 272, 1, K);
    for (int x : {1, 2, 4, 315, 317, 318}) fill(x, 24, 1, 152, K);
    fill(5, 20, 310, 160, W);
    fill(20, 5, 280, 15, W);
    fill(20, 180, 280, 15, W);
}

static const char* CALLINGS[3] = {"Knight", "Valkyrie", "Barbarian"};

static void drawStory() {
    storyFrame();
    int p = gStoryPage;
    if (p < 7) {
        const StoryPage& sp = STORY[p];
        auto& pics = gFrames["intro1"];
        if (p < (int)pics.size()) drawImage(pics[p].img, sp.px, sp.py);
        int x = sp.area.l0, y = 12;
        if (p < (int)gCreateRaw.size()) flowText(gCreateRaw[p], sp.area, x, y);
    } else {   // the tavern: the three of them, and the hand
        auto& pics = gFrames["intro2"];
        if (!pics.empty()) drawImage(pics[0].img, 72, 12);
        TextArea a{12, 308, 12, 308, 0, 0};
        int x = 12, y = 116;
        if (gCreateRaw.size() > 7) flowText(gCreateRaw[7], a, x, y);
        auto& art = gFrames["gameart"];
        if (art.size() > 3) drawImage(art[3].img, int(gHandX), 40);
        for (int k = 0; k < 3; ++k) hitRow(&gSel, k, (104 + 56 * k) * RS, 12 * RS, 56 * RS, 100 * RS);
    }
    drawCurtain();
}

// The ending (cs:5392): the score, then five pages - END.16's pictures and ENDGAME.DAT's text, laid
// out by ds:3626/3630 (picture) and ds:35EA.. (text bands), on the story's page.
static void drawEnding() {
    if (gEndPage < 0) {
        fillFine(0, 0, PW, PH, argb(0, 0, 0));
        char sc[24];
        snprintf(sc, sizeof sc, "%ld", gPlayer.score);
        std::string t = gameText(0x3582) + " " + sc + gameText(0x35AD);
        auto lines = wrap(t, 60);
        for (int i = 0; i < (int)lines.size(); ++i)
            textFine((PW - textFineWidth(lines[i], 3)) / 2, PH / 2 - 40 + i * 40, lines[i], argb(255, 230, 140), 3);
        return;
    }
    storyFrame();
    int i = std::min(gEndPage, 4);
    auto& end = gFrames["end"];
    if (i < (int)end.size()) drawImage(end[i].img, dsw(0x3626 + 2 * i), dsw(0x3630 + 2 * i));
    TextArea a{dsw(0x35EA + 2 * i), dsw(0x35F4 + 2 * i), dsw(0x35FE + 2 * i), dsw(0x3608 + 2 * i),
               dsw(0x3612 + 2 * i), dsw(0x361C + 2 * i)};
    int off = dsw(0x34AE + 2 * i);
    std::string t;
    for (size_t k = off; k < gEndRaw.size() && gEndRaw[k]; ++k) t += char(gEndRaw[k]);
    int x = a.l0, y = 12;
    flowText(t, a, x, y);
}

// The calling you picked: portrait and history (cs:4F6C).
static void drawCreate() {
    storyFrame();
    auto& portraits = gFrames["intro3"];
    if (gSel < (int)portraits.size()) drawImage(portraits[gSel].img, 128, 6);
    TextArea a{12, 124, 12, 124, 0, 0};
    int x = 12, y = 28;
    if ((int)gCreateRaw.size() > 8 + gSel) flowText(gCreateRaw[8 + gSel], a, x, y);
    if (gCreateRaw.size() > 11) flowText(" " + gCreateRaw[11], a, x, y);
    drawCurtain();
}

static void drawInv() {   // the pack: listed on the scroll (drawHud), the world stays in view
    drawWorld();
    drawHud();
}

// The map: the paper map that came with the game (papermap.jpg, from the scan in the project
// folder), full screen, with a marker where you are. The paper map is drawn by hand, so world
// cells are tied to it by landmarks (each town's people's homes in LORE.EXE, matched to where the
// town is drawn): a best-fit stretch, then nudged by the nearest landmarks' differences.
struct Landmark { float wx, wy, mx, my; };   // world cell; position on the 2203 x 1551 scan
static const Landmark MAP_MARKS[] = {
    {659, 588, 735, 632},    // Eralan
    {1367, 667, 1420, 640},  // Treela
    {1205, 154, 1360, 165},  // Rhyder
    {1875, 348, 1880, 420},  // the Temple of Zangor
    {1505, 895, 1705, 1085}, // Hampton
    {1883, 1405, 2010, 1385},// Ganestor
    {694, 1205, 735, 1265},  // Lankwell
    {1115, 1000, 1290, 1080},// the hut on the road south of the Enchanted Forest
    {860, 930, 895, 875},    // the crater
    {1250, 1180, 1270, 1150},// the middle of the desert
    {1700, 1310, 1770, 1270},// the lake by Ganestor
};
static void mapPosition(float wx, float wy, float& mx, float& my) {
    static double A[2][3];
    static bool fitted = false;
    const int n = sizeof MAP_MARKS / sizeof MAP_MARKS[0];
    if (!fitted) {   // least squares: m = a*wx + b*wy + c, for x and y of the map
        fitted = true;
        double M[3][3] = {}, R[2][3] = {};
        for (auto& l : MAP_MARKS) {
            double v[3] = {l.wx, l.wy, 1};
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) M[r][c] += v[r] * v[c];
                R[0][r] += v[r] * l.mx; R[1][r] += v[r] * l.my;
            }
        }
        for (int k = 0; k < 2; ++k) {   // solve M a = R[k] (Cramer)
            auto det = [](double m[3][3]) {
                return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                       m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
            };
            double d = det(M);
            for (int c = 0; c < 3; ++c) {
                double T[3][3];
                for (int r = 0; r < 3; ++r) for (int q = 0; q < 3; ++q) T[r][q] = q == c ? R[k][r] : M[r][q];
                A[k][c] = d ? det(T) / d : 0;
            }
        }
    }
    double ax = A[0][0] * wx + A[0][1] * wy + A[0][2], ay = A[1][0] * wx + A[1][1] * wy + A[1][2];
    double sw = 0, ex = 0, ey = 0;
    for (auto& l : MAP_MARKS) {   // the landmarks' own differences, nearest counting most
        double fx = A[0][0] * l.wx + A[0][1] * l.wy + A[0][2], fy = A[1][0] * l.wx + A[1][1] * l.wy + A[1][2];
        double d2 = (l.wx - wx) * (l.wx - wx) + (l.wy - wy) * (l.wy - wy) + 400.0;
        double w = 1.0 / (d2 * d2);
        sw += w; ex += w * (l.mx - fx); ey += w * (l.my - fy);
    }
    mx = float(ax + ex / sw); my = float(ay + ey / sw);
    (void)n;
}

// Without the paper map (it came in the box, not with the game's files, so a release has none):
// the world itself, one pixel per 4x4 cells, each the average colour of its cell, on parchment.
static void drawWorldMap() {
    static Image world;
    if (world.px.empty() && gCellImg) {
        uint32_t avg[640];
        for (int c = 0; c < 640; ++c) {
            int r = 0, g = 0, b = 0;
            for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) {
                uint32_t v = gCellImg->px[((c / 40) * 8 + j) * gCellImg->w + (c % 40) * 8 + i];
                r += (v >> 16) & 255; g += (v >> 8) & 255; b += v & 255;
            }
            avg[c] = argb(r / 64, g / 64, b / 64);
        }
        const int N = 512;
        world.w = world.h = N; world.px.resize(N * N);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                int c = shownCell(cellAt(x * 4 + 2, y * 4 + 2));
                if (x < 64 && y >= 256 && y < 320) c = gSeaCell;   // (the deeps lie below the sea there: not on a map)
                uint32_t v = c >= CAVE_CELL0 && gCaveImg && c - CAVE_CELL0 < gCaveCount * 16 ? cavePixel(c, 3, 4) : c >= 0 && c < 640 ? avg[c] : 0;
                int r = (v >> 16) & 255, g = (v >> 8) & 255, b = v & 255;   // toned toward old paper
                world.px[y * N + x] = argb((r * 3 + 222) / 4, (g * 3 + 196) / 4, (b * 3 + 150) / 4);
            }
    }
    if (world.px.empty()) return;
    fillFine(0, 0, PW, PH, argb(222, 196, 150));
    float s = (float)PH / world.h;
    int w = int(world.w * s), h = PH, x0 = (PW - w) / 2, y0 = 0;
    for (int y = 0; y < h; ++y) {
        const uint32_t* row = &world.px[(size_t)std::min(world.h - 1, int(y / s)) * world.w];
        uint32_t* out = &gFb[(size_t)(y0 + y) * PW + x0];
        for (int x = 0; x < w; ++x) out[x] = row[std::min(world.w - 1, int(x / s))];
    }
    int px = x0 + int(((gPlayer.x >> 3) & 2047) / 4.f * s), py = y0 + int(((gPlayer.y >> 3) & 2047) / 4.f * s);
    float pulse = 0.5f + 0.5f * std::sin(gTick * 0.15f);
    int r = 10 + int(pulse * 6);
    for (int dy = -r - 3; dy <= r + 3; ++dy)
        for (int dx = -r - 3; dx <= r + 3; ++dx) {
            float d = std::sqrt(float(dx * dx + dy * dy));
            if (d <= 5 || std::fabs(d - r) <= 1.5f) putFine(px + dx, py + dy, argb(230, 30, 20));
            else if (std::fabs(d - r) <= 3.f) putFine(px + dx, py + dy, argb(255, 255, 255, 200));
        }
    const char* hint = gLastPad ? "Back: close" : "M or Esc: close";
    fillFine(x0 + 8, h - 40, textFineWidth(hint) + 16, 30, argb(250, 240, 210, 220));
    textFine(x0 + 16, h - 33, hint, argb(40, 30, 20));
}

static void drawMap() {
    fillFine(0, 0, PW, PH, argb(0, 0, 0));
    Image* map = getImage("papermap.jpg");
    if (!map) { drawWorldMap(); return; }
    // Fit the whole sheet on the screen.
    float s = std::min((float)PW / map->w, (float)PH / map->h);
    int w = int(map->w * s), h = int(map->h * s), x0 = (PW - w) / 2, y0 = (PH - h) / 2;
    for (int y = 0; y < h; ++y) {
        const uint32_t* row = &map->px[(size_t)std::min(map->h - 1, int(y / s)) * map->w];
        uint32_t* out = &gFb[(size_t)(y0 + y) * PW + x0];
        for (int x = 0; x < w; ++x) out[x] = row[std::min(map->w - 1, int(x / s))];
    }
    // You are here: a pulsing red ring.
    float mx, my;
    mapPosition((gPlayer.x >> 3) & 2047, (gPlayer.y >> 3) & 2047, mx, my);
    int px = x0 + int(mx * map->w / 2203.f * s), py = y0 + int(my * map->h / 1551.f * s);
    float pulse = 0.5f + 0.5f * std::sin(gTick * 0.15f);
    int r = 10 + int(pulse * 6);
    for (int dy = -r - 3; dy <= r + 3; ++dy)
        for (int dx = -r - 3; dx <= r + 3; ++dx) {
            float d = std::sqrt(float(dx * dx + dy * dy));
            if (d <= 5) putFine(px + dx, py + dy, argb(230, 30, 20));
            else if (std::fabs(d - r) <= 1.5f) putFine(px + dx, py + dy, argb(230, 30, 20));
            else if (std::fabs(d - r) <= 3.f) putFine(px + dx, py + dy, argb(255, 255, 255, 200));
        }
    const char* hint = gLastPad ? "Back: close" : "M or Esc: close";
    fillFine(x0 + 8, y0 + h - 40, textFineWidth(hint) + 16, 30, argb(250, 240, 210, 220));
    textFine(x0 + 16, y0 + h - 33, hint, argb(40, 30, 20));
}

static void drawOptions() {
    drawWorld();
    drawHud();
    fill(VP_X + 34, VP_Y + 22, 110, 58, argb(255, 255, 255));
    const char* o[4] = {"Save game", "Load game", "Settings", "Leave"};
    for (int i = 0; i < 4; ++i) {
        if (i == gOptSel) arrowRight(VP_X + 40, VP_Y + 28 + i * 13, INK);
        text(VP_X + 52, VP_Y + 28 + i * 13, o[i], INK);
    }
}

static void drawDead() {
    fill(0, 0, SW, SH, argb(0, 0, 0));
    text(96, 80, "You collapse, dead.", argb(230, 90, 80));
    char buf[64];
    snprintf(buf, sizeof buf, "Score: %ld", gPlayer.score);
    text(120, 100, buf, argb(220, 215, 195));
    text(76, 130, "Press Enter to return to the title.", argb(180, 175, 150));
}

// The hosting credit: two links on the credits page, clicked with the mouse (or opened with
// W for the website and G for the game's page).
static const char* CREDIT_LINKS[2] = {"https://evergamer.com/", "https://evergamer.com/#/game/times-of-lore-lucid-czxd"};
static SDL_Rect gCreditLink[2];

static void openLink(const char* url) {
#ifdef __EMSCRIPTEN__
    EM_ASM({ window.open(UTF8ToString($0), "_blank", "noopener"); }, url);
#elif SDL_VERSION_ATLEAST(2, 0, 14)
    SDL_OpenURL(url);
#else
    (void)url;
#endif
}

static int creditLinkAt(int x, int y) {
    for (int i = 0; i < 2; ++i) {
        const SDL_Rect& r = gCreditLink[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return i;
    }
    return -1;
}

static void drawCredits() {
    fillFine(0, 0, PW, PH, argb(0, 0, 0));
    if (gOriginLine.w > 1) imageFine(&gOriginLine, (PW - gOriginLine.w * 2) / 2, 30, 2);
    const char* lines[] = {
        "TIMES OF LORE",
        "Origin Systems, 1988. Designed by Chris Roberts.",
        "",
        "Times of Lore Lucid: mod by Mark Barazzuol",
        "This port reads your own copy of the game:",
        "its pictures, maps, music, text and rules.",
        "",
        "Made with:",
        "  SDL2 - windows, input and sound",
        "  Nuked-OPL3 by Nuke.YKT - the AdLib music",
        "  TinySoundFont by Bernhard Schelling",
        "  GeneralUser GS by S. Christian Collins - instruments",
        "  stb_image by Sean Barrett",
        "  Emscripten - the browser version",
        "",
        "Rumours of the townsfolk written for this port.",
        "This patch is hosted on EverGamer:",
        "@1evergamer.com/#/game/times-of-lore-lucid-czxd",
        "",
        "Old classics, new adventures - find more games",
        "and mods like this one at @0evergamer.com",
        "",
        "Click a link to open it. Any key to return."};
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    float sx = 1, sy = 1;
    SDL_RenderGetScale(gRen, &sx, &sy);
    SDL_Rect vp;
    SDL_RenderGetViewport(gRen, &vp);
    mx = int(mx / sx) - vp.x; my = int(my / sy) - vp.y;
    int y = 135;
    for (const char* l : lines) {
        bool head = l == lines[0];
        // "@N" marks where link N starts; it runs to the end of the line.
        std::string all = l, pre = all, url;
        int link = -1;
        if (size_t at = all.find('@'); at != std::string::npos) {
            link = all[at + 1] - '0';
            pre = all.substr(0, at); url = all.substr(at + 2);
        }
        int sc = head ? 4 : 2, wp = textFineWidth(pre, sc), wu = url.empty() ? 0 : textFineWidth(url, sc);
        int x = (PW - wp - wu) / 2;
        uint32_t c = head ? argb(255, 220, 120) : argb(220, 215, 200);
        if (!pre.empty()) textFine(x, y, pre, c, sc);
        if (link >= 0) {
            int ux = x + wp;
            gCreditLink[link] = {ux - 6, y - 4, wu + 12, 26};
            bool over = creditLinkAt(mx, my) == link;
            uint32_t lc = over ? argb(255, 240, 160) : argb(120, 190, 255);
            fillFine(ux, y + 19, wu, 2, lc);   // underlined, like a link
            textFine(ux, y, url, lc, sc);
        }
        y += head ? 52 : 27;
    }
}

static void drawSlots() {
    if (gSlotBack == ST_TITLE) fill(0, 0, SW, SH, argb(0, 0, 0));
    else if (gModernUI) drawModernPlay();
    else { drawWorld(); drawHud(); }
    fillFine(0, 0, PW, PH, argb(0, 0, 0, 120));
    int x = 120, y = 60, w = PW - 240;
    panelFine(x, y, w, 110 + SLOTS * 66 + 60);
    textFine(x + 40, y + 24, gSlotSave ? "Save your journey" : "Take up a journey", argb(255, 230, 140), 3);
    static const char* names[3] = {"Knight", "Valkyrie", "Barbarian"};
    for (int n = 1; n <= SLOTS; ++n) {
        SlotInfo si = slotInfo(n);
        int ry = y + 96 + (n - 1) * 66;
        bool sel = n - 1 == gSlotSel;
        if (sel) fillFine(x + 24, ry - 10, w - 48, 58, argb(255, 230, 140, 40));
        hitRow(&gSlotSel, n - 1, x + 24, ry - 10, w - 48, 58, SDLK_RETURN, [n] { if (gSlotSel != n - 1) gSlotConfirm = false; });
        uint32_t c = sel ? argb(255, 230, 120) : argb(210, 205, 190);
        textFine(x + 40, ry, std::to_string(n), c, 3);
        if (!si.used) { textFine(x + 110, ry + 4, "- empty -", argb(140, 135, 120)); continue; }
        char line[96], when[40] = "";
        std::string place = si.place;
        bool in = place.find("-indoors") != std::string::npos;
        if (in) place = place.substr(0, place.find("-indoors"));
        if (!place.empty()) place[0] = (char)toupper(place[0]);
        if (place == "Country") place = "the countryside";
        time_t t = (time_t)si.when;
        if (struct tm* tm = localtime(&t)) strftime(when, sizeof when, "%d %b %Y  %H:%M", tm);
        snprintf(line, sizeof line, "%s   HP %d   Score %ld", names[si.hero % 3], si.hp, si.score);
        textFine(x + 110, ry - 4, line, c);
        textFine(x + 110, ry + 22, std::string(in ? "Indoors, " : "") + place + "      " + when, argb(170, 165, 145));
        if (n == gCurSlot) textFine(x + w - 40 - textFineWidth("(current)"), ry - 4, "(current)", argb(150, 145, 130));
    }
    std::string hint = gSlotConfirm ? "This slot has a journey. Enter again to save over it, Esc to keep it."
                                    : gSlotSave ? "Up/Down: choose   Enter: save here   Esc: back"
                                                : "Up/Down: choose   Enter: take it up   Esc: back";
    textFine(x + 40, y + 110 + SLOTS * 66, hint, gSlotConfirm ? argb(255, 200, 110) : argb(150, 145, 130));
}

static void render() {
    gHits.clear();
    switch (gState) {
        case ST_TITLE: drawTitle(); break;
        case ST_STORY: drawStory(); break;
        case ST_CREATE: drawCreate(); break;
        case ST_PLAY:
        case ST_TOWN: if (gModernUI) drawModernPlay(); else { drawWorld(); drawHud(); } break;
        case ST_OPTIONS: if (gModernUI) drawModernMenu(); else drawOptions(); break;
        case ST_INV: drawInv(); break;
        case ST_MAP: drawMap(); break;
        case ST_DEAD: drawDead(); break;
        case ST_SETTINGS: drawSettings(); break;
        case ST_SLOTS: drawSlots(); break;
        case ST_CREDITS: drawCredits(); break;
        case ST_ENDING: drawEnding(); break;
        case ST_EDITOR: drawEditor(); break;
        case ST_DEBUG: drawDebug(); break;
    }
}

static void beginCreate() {
    gStoryPage = 0; gState = ST_STORY; gSel = 0; gHandX = 112;
}

static void finishCreate() {
    gPlayer = Player();
    gPlayer.hero = std::max(0, std::min(2, gSel));   // the calling sets your armour and blow (gameplay.inc)
    gPlayer.klass = CALLINGS[gPlayer.hero];
    newGame();
}

// The eight buttons on the stone, left to right, as in LORE.EXE: talk, examine, inventory, pick
// up, drop, give, use, and the game's options. F1-F8 (or 1-8, or a click) press them; Space opens
// the row so Left/Right and Enter can choose.
static bool gBar = false;

static void pressButton(int b) {
    gButtonShow = 1.5f;
    gBar = false;
    switch (b) {
        case 0: doTalk(); break;
        case 1: doExamine(); break;
        case 2: if (gModernUI) openMenu(1); else gState = ST_INV; break;
        case 3: doPickUp(); break;
        case 4: doDrop(); break;
        case 5: doGive(); break;
        case 6: doUse(); break;
        case 7: doOptions(); break;
    }
}

static void chooseOption(int what) {
    gChoices.clear();
    switch (what) {
        case 10: { char b[48]; snprintf(b, sizeof b, "Your score is %ld.", gPlayer.score); say(b); break; }
        case 11: openSlots(true); break;
        case 12: if (newestSlot() > 0) openSlots(false); else say("There is no saved journey."); break;
        case 13: gPaused = true; break;

        case 15: openSettings(); break;
        case 16: gState = ST_TITLE; gSel = 0; break;
    }
}

static void handleKey(SDL_Keycode key) {
    if (gState == ST_TITLE) {
        if (gTitleT < TITLE_DOORS + TITLE_LOGO) { gTitleT = TITLE_DOORS + TITLE_LOGO; return; }
        if (key == SDLK_UP) gSel = (gSel + TITLE_ITEMS - 1) % TITLE_ITEMS;
        if (key == SDLK_DOWN) gSel = (gSel + 1) % TITLE_ITEMS;
        if (key == SDLK_RETURN || key == SDLK_SPACE) {
            if (gSel == 0) beginCreate();
            else if (gSel == 1) { if (!loadGame()) beginCreate(); }   // Return to Times of Lore: the newest journey
            else if (gSel == 2) openSettings();
            else if (gSel == 3) gState = ST_CREDITS;
            else exitToUpdatePage();
        }
        if (key == SDLK_F2 || key == SDLK_F12) openSettings();
        if (key == SDLK_ESCAPE) exitToUpdatePage();
        return;
    }
    if (gState == ST_CREDITS) {
        if (key == SDLK_w) { openLink(CREDIT_LINKS[0]); return; }
        if (key == SDLK_g) { openLink(CREDIT_LINKS[1]); return; }
        gState = ST_TITLE; return;
    }
    if (gState == ST_ENDING) { endingKey(key); return; }
    if (gState == ST_EDITOR) { editorKey(key); return; }
    if (gState == ST_DEBUG) { debugKey(key); return; }
    if (gState == ST_SLOTS) {
        bool ok = key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_KP_ENTER;
        if (key == SDLK_UP) { gSlotSel = (gSlotSel + SLOTS - 1) % SLOTS; gSlotConfirm = false; }
        if (key == SDLK_DOWN) { gSlotSel = (gSlotSel + 1) % SLOTS; gSlotConfirm = false; }
        if (key == SDLK_ESCAPE) { if (gSlotConfirm) gSlotConfirm = false; else gState = gSlotBack; return; }
        if (!ok) return;
        int n = gSlotSel + 1;
        if (gSlotSave) {
            if (slotInfo(n).used && !gSlotConfirm) { gSlotConfirm = true; return; }
            gState = gSlotBack;
            saveGame(n);
        } else if (slotInfo(n).used) loadGame(n);
        return;
    }
    if (gState == ST_SETTINGS) {
        bool ok = key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_KP_ENTER;
        if (gDropOpen >= 0) {   // choosing in an open list
            int n = (int)dropChoices(gDropOpen).size();
            if (key == SDLK_UP) gDropSel = (gDropSel + n - 1) % n;
            if (key == SDLK_DOWN) gDropSel = (gDropSel + 1) % n;
            if (ok) { setDrop(gDropOpen, gDropSel); gDropOpen = -1; applySettings(); saveSettings(); }
            if (key == SDLK_ESCAPE) gDropOpen = -1;
            return;
        }
        if (key == SDLK_UP) gSetSel = (gSetSel + SET_N - 1) % SET_N;
        if (key == SDLK_DOWN) gSetSel = (gSetSel + 1) % SET_N;
        if (ok && gSetSel <= 2) { gDropOpen = gSetSel; gDropSel = dropValue(gSetSel); return; }
        int d = key == SDLK_LEFT ? -1 : key == SDLK_RIGHT ? 1 : 0;
        if (ok && ((gSetSel >= 3 && gSetSel <= 5) || gSetSel == 7)) d = 1;
        if (d && gSetSel <= 2) { int n = (int)dropChoices(gSetSel).size(); setDrop(gSetSel, (dropValue(gSetSel) + d + n) % n); }
        if (d && gSetSel == 3) gMusicVol = std::max(0, std::min(10, gMusicVol + d));
        if (d && gSetSel == 4) gSounds = !gSounds;
        if (d && gSetSel == 5) gWorldMusic = !gWorldMusic;
        if (d && gSetSel == 7) gGameSpeed = 0.25f * float(1 << ((speedLevel() + d + 3) % 3));
        if (gSetSel == 6) {   // the music test
            if (d) { gTestSel = (gTestSel + d + 11) % 11; if (!gTestTune.empty()) gTestTune = TUNES[gTestSel]; }
            if (ok) gTestTune = gTestTune.empty() ? TUNES[gTestSel] : "";
        } else if (d) { applySettings(); saveSettings(); }
        if (key == SDLK_ESCAPE || key == SDLK_F2 || key == SDLK_F12 || (ok && gSetSel == SET_N - 1)) { gTestTune.clear(); gState = gSettingsBack; }
        return;
    }
    if (gState == ST_STORY) {
        if (gCurtain >= 0) return;
        bool pick = storyPickPage(gStoryPage);
        bool dirKey = key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN;
        if (pick) {
            if (key == SDLK_LEFT && gSel > 0) gSel--;
            if (key == SDLK_RIGHT && gSel < 2) gSel++;
            int direct = key == SDLK_k ? 0 : key == SDLK_v ? 1 : key == SDLK_b ? 2 : -1;
            if (direct >= 0) gSel = direct;
            if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_KP_ENTER || direct >= 0)
                curtainTo([] { gState = ST_CREATE; });
            return;
        }
        if (key == SDLK_ESCAPE) curtainTo([] { gStoryPage = 7; gSel = 0; gHandX = 112; });
        else if (!dirKey) curtainTo([] { gStoryPage++; if (gStoryPage == 7) { gSel = 0; gHandX = 112; } });
        return;
    }
    if (gState == ST_CREATE) {
        if (gCurtain >= 0) return;
        if (key == SDLK_ESCAPE) { curtainTo([] { gState = ST_STORY; gHandX = 112 + 56 * gSel; }); return; }
        bool dirKey = key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN;
        if (!dirKey) curtainTo([] { finishCreate(); });
        return;
    }
    if (gState == ST_DEAD) {
        if (key == SDLK_RETURN || key == SDLK_SPACE) { gState = ST_TITLE; gSel = 0; }
        return;
    }
    if (gState == ST_INV) {
        if (key == SDLK_i || key == SDLK_ESCAPE || key == SDLK_3) { gState = ST_PLAY; gInvTop = 0; }
        if (key == SDLK_UP) gInvTop = std::max(0, gInvTop - 1);
        if (key == SDLK_DOWN) gInvTop++;
        return;
    }
    if (gState == ST_OPTIONS) { modernMenuKey(key); return; }
    if (gState == ST_MAP) {
        if (key == SDLK_m || key == SDLK_ESCAPE) gState = ST_PLAY;
        return;
    }
    if (gState == ST_PLAY || gState == ST_TOWN) {
        if (gPaused) { if (key == SDLK_p || key == SDLK_PAUSE || key == SDLK_RETURN || key == SDLK_ESCAPE) gPaused = false; return; }
        if (inConversation()) {                     // talking: read the page, then pick a reply
            bool askedYesNo = gChoices.size() == 2 && gChoices[0].second == 4 && gChoices[1].second == 5;
            if (key == SDLK_ESCAPE && !askedYesNo) { endConversation(); return; }   // (a question: answer it first)
            if (convMorePages()) { if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_KP_ENTER) gConvPage++; return; }
            int n = (int)gChoices.size();
            if (!n) { if (key == SDLK_RETURN || key == SDLK_SPACE) endConversation(); return; }
            if (key == SDLK_UP) gChoiceSel = (gChoiceSel + n - 1) % n;
            if (key == SDLK_DOWN) gChoiceSel = (gChoiceSel + 1) % n;
            if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_KP_ENTER) chooseInn(gChoices[gChoiceSel].second);
            return;
        }
        if (!gChoices.empty()) {                    // the innkeeper's offer or the options
            int n = (int)gChoices.size();
            if (key == SDLK_UP) gChoiceSel = (gChoiceSel + n - 1) % n;
            if (key == SDLK_DOWN) gChoiceSel = (gChoiceSel + 1) % n;
            if (key == SDLK_ESCAPE || key == SDLK_SPACE) gChoices.clear();
            if (key == SDLK_RETURN) {
                int what = gChoices[gChoiceSel].second;
                if (gChoiceFor == -2) chooseOption(what);
                else if (gChoiceFor == -3) chooseScroll(what - 300);
                else if (gChoiceFor == -4) chooseWarp(what - 300);
                else if (gChoiceFor == -5) choosePool(what);
                else if (gChoiceFor == -6) poiChoose(what);
                else if (gChoiceFor == -7) guestBuy(what);
                else chooseInn(what);
            }
            return;
        }
        if (key == SDLK_F12 || (gModernUI && key == SDLK_F2)) { openSettings(); return; }   // (F1-F8 are the original's commands)
        if (gModernUI && modernPlayKey(key)) return;
        if (gBar) {                                 // Space opened the row of buttons
            if (key == SDLK_LEFT) { gButton = (gButton + 7) % 8; gButtonShow = 60; }
            if (key == SDLK_RIGHT) { gButton = (gButton + 1) % 8; gButtonShow = 60; }
            if (key == SDLK_RETURN) pressButton(gButton);
            if (key == SDLK_SPACE || key == SDLK_ESCAPE) { gBar = false; gButtonShow = 0; }
            return;
        }
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) { if (scrollMore()) { gScrollPage++; gScrollTime = 0; } else if (nearPool()) usePool(); else if (!poiAct()) fight(); }
        else if (key == SDLK_SPACE) { gBar = true; gButtonShow = 60; Music::sfx(6); }
        else if (key >= SDLK_F1 && key <= SDLK_F8) { gButton = key - SDLK_F1; pressButton(gButton); }
        else if (key >= SDLK_1 && key <= SDLK_8) { gButton = key - SDLK_1; pressButton(gButton); }
        else if (key == SDLK_F10) openDebug();
        else if (key == SDLK_p || key == SDLK_PAUSE) gPaused = true;
        else if (key == SDLK_e) doTalk();
        else if (key == SDLK_i) gState = ST_INV;
        else if (key == SDLK_m) openMap();
        else if (key == SDLK_F5) saveGame();
        else if (key == SDLK_EQUALS || key == SDLK_PLUS || key == SDLK_KP_PLUS) zoomBy(1.25f);
        else if (key == SDLK_MINUS || key == SDLK_KP_MINUS) zoomBy(0.8f);
        else if (key == SDLK_ESCAPE) { gState = ST_TITLE; gSel = 0; }
        else if (heldDirection() < 0) gGliding = false;   // any other key stops a glide
        return;
    }
}

// A gamepad works like the original's joystick: A fights (and chooses), B opens the row of
// buttons on the stone (and goes back); in the row the D-pad picks and A presses. Also X talk,
// Y inventory, LB/RB pick a button straight away, Back map, Start settings; the right stick zooms.
static void padButton(int b) {
    bool play = gState == ST_PLAY || gState == ST_TOWN;
    if (gModernUI && (play || gState == ST_OPTIONS)) {   // A action, X examine, Y bag, Start/B menu, Back map
        bool menu = gState == ST_OPTIONS || !gChoices.empty();
        switch (b) {
            case SDL_CONTROLLER_BUTTON_A: handleKey(SDLK_RETURN); return;
            case SDL_CONTROLLER_BUTTON_B: handleKey(SDLK_ESCAPE); return;
            case SDL_CONTROLLER_BUTTON_X: if (!menu) handleKey(SDLK_e); return;
            case SDL_CONTROLLER_BUTTON_Y: if (!menu) handleKey(SDLK_i); return;
            case SDL_CONTROLLER_BUTTON_START: handleKey(SDLK_ESCAPE); return;
            case SDL_CONTROLLER_BUTTON_BACK: if (!menu) handleKey(SDLK_m); return;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: if (menu) handleKey(SDLK_UP); return;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (menu) handleKey(SDLK_DOWN); return;
            default: return;
        }
    }
    bool menu = play && (gBar || !gChoices.empty() || gPaused);
    switch (b) {
        case SDL_CONTROLLER_BUTTON_A: handleKey(SDLK_RETURN); break;
        case SDL_CONTROLLER_BUTTON_B: handleKey(play ? SDLK_SPACE : SDLK_ESCAPE); break;
        case SDL_CONTROLLER_BUTTON_X: if (play && !menu) handleKey(SDLK_e); break;
        case SDL_CONTROLLER_BUTTON_Y: if ((play && !menu) || gState == ST_INV) handleKey(SDLK_i); break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
            if (play && gChoices.empty()) {
                if (!gBar) handleKey(SDLK_SPACE);
                handleKey(b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ? SDLK_LEFT : SDLK_RIGHT);
            }
            break;
        case SDL_CONTROLLER_BUTTON_BACK: if ((play && !menu) || gState == ST_MAP) handleKey(SDLK_m); break;
        case SDL_CONTROLLER_BUTTON_START:
            if (play) openSettings();
            else if (gState == ST_SETTINGS) handleKey(SDLK_ESCAPE);
            else handleKey(SDLK_RETURN);
            break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: if (!play || menu) handleKey(SDLK_UP); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (!play || menu) handleKey(SDLK_DOWN); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: if (!play || menu) handleKey(SDLK_LEFT); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: if (!play || menu) handleKey(SDLK_RIGHT); break;
        default: break;
    }
}

// The mouse: point at a stone button to see it outlined, click to press it; in menus and the
// story a click is Enter.
static int buttonAt(int x, int y) {
    if (y < BTN_Y0 || y > BTN_Y1) return -1;
    for (int i = 0; i < 8; ++i) if (x >= BTN_X[i][0] && x <= BTN_X[i][1]) return i;
    return -1;
}

// The mouse outside the editor: menus (gHits), the stone's buttons, right-click for back.
static void mouseEvent(const SDL_Event& ev0) {
    SDL_Event ev = ev0;
    if (gMouseSplit) {   // (co-op) the first player's part of a split screen, drawn at twice its size
        if (ev.type == SDL_MOUSEMOTION) { ev.motion.x = (ev.motion.x - gMouseVX) * 2; ev.motion.y = (ev.motion.y - gMouseVY) * 2; }
        if (ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP) { ev.button.x = (ev.button.x - gMouseVX) * 2; ev.button.y = (ev.button.y - gMouseVY) * 2; }
    }
    if (ev.type == SDL_MOUSEMOTION && (gState == ST_PLAY || gState == ST_TOWN) && !gModernUI) {
        int b = buttonAt(ev.motion.x / RS, ev.motion.y / RS);
        if (b >= 0) { gButton = b; gButtonShow = 0.3f; }
    }
    if (ev.type == SDL_MOUSEMOTION) {   // pointing at a menu row selects it
        const MenuHit* h = hitAt(ev.motion.x, ev.motion.y);
        if (h && h->hover && h->sel && *h->sel != h->idx) {
            if (h->pick) h->pick();
            *h->sel = h->idx;
        }
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_RIGHT) {   // right-click: back
        bool play = gState == ST_PLAY || gState == ST_TOWN;
        if (gState == ST_OPTIONS || gState == ST_SETTINGS || gState == ST_DEBUG || gState == ST_SLOTS ||
            gState == ST_MAP || gState == ST_INV || (play && (!gChoices.empty() || inConversation() || gBar)))
            handleKey(gBar ? SDLK_SPACE : SDLK_ESCAPE);
        else if (play && gModernUI && !gPaused) handleKey(SDLK_ESCAPE);   // the pause menu
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        if (const MenuHit* h = hitAt(ev.button.x, ev.button.y)) {   // a menu row: choose it
            MenuHit c = *h;
            gHits.clear();   // (the menu may change: wait for the next frame's rows)
            if (c.pick) c.pick();
            if (c.sel) *c.sel = c.idx;
            handleKey(c.key);
            return;
        }
        bool play = gState == ST_PLAY || gState == ST_TOWN;
        if (play && gPaused) { gPaused = false; return; }   // a click goes on
        if (play && inConversation() && (convMorePages() || gChoices.empty())) { handleKey(SDLK_RETURN); return; }
        if ((gState == ST_PLAY || gState == ST_TOWN) && !gModernUI) {   // the stone's buttons
            int b = buttonAt(ev.button.x / RS, ev.button.y / RS);
            if (b >= 0) { gButton = b; pressButton(b); }
        } else if (gState == ST_CREDITS) {
            int l = creditLinkAt(ev.button.x, ev.button.y);
            if (l >= 0) openLink(CREDIT_LINKS[l]); else gState = ST_TITLE;
        } else if (gState == ST_TITLE || gState == ST_STORY || gState == ST_CREATE || gState == ST_DEAD) {
            handleKey(SDLK_RETURN);
        }
    }
}

// The left stick in menus: a push is one step, held it repeats.
static void padMenuStick(float dt) {
    static float repeat = 0;
    static int held = 0;
    bool inGame = gState == ST_PLAY || gState == ST_TOWN;
    if (!gPad || (inGame && !gBar && gChoices.empty()) || false) { held = 0; return; }
    float x = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.f;
    float y = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.f;
    int dir = y < -0.6f ? SDLK_UP : y > 0.6f ? SDLK_DOWN : x < -0.6f ? SDLK_LEFT : x > 0.6f ? SDLK_RIGHT : 0;
    if (!dir) { held = 0; return; }
    if (dir != held) { held = dir; repeat = 0.4f; handleKey(dir); return; }
    if ((repeat -= dt) <= 0) { repeat = 0.15f; handleKey(dir); }
}

static void padZoom(float dt) {
    if (!gPad || !(gState == ST_PLAY || gState == ST_TOWN)) return;
    float y = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.f;
    if (std::fabs(y) > 0.25f) zoomBy(std::pow(2.0f, -y * dt * 1.5f));  // up: closer
}

static void update(float dt) {
    gTick++;
    gFrameTimer += dt;
    pollUpdate();
    updateMusic();
    padMenuStick(dt);
    padZoom(dt);
    if (gView < 1.f && (gState == ST_PLAY || gState == ST_TOWN) && inForest())   // into a forest: the view closes in
        gView = std::min(1.f, gView + (1.f - gView) * std::min(1.f, dt * 3.f) + dt * 0.05f);
    static State prev = ST_TITLE;
    if (gState == ST_TITLE && prev != ST_TITLE) gTitleT = TITLE_DOORS + TITLE_LOGO;  // back from game: no replay
    if (gState == ST_TITLE) {
        // A chisel's chip every so often while the words are being carved.
        float before = gTitleT - TITLE_DOORS - TITLE_SLAB;
        gTitleT += dt;
        float after = gTitleT - TITLE_DOORS - TITLE_SLAB;
        const float step = 0.11f;
        if (after > 0 && after < TITLE_CARVE && int(after / step) != int(std::max(0.f, before) / step))
            Music::chip();
    }
    prev = gState;
    updateCurtain(dt);
    if (gState == ST_EDITOR) editorUpdate(dt);
    if (gState == ST_STORY && storyPickPage(gStoryPage)) {   // the hand slides 8 px a tick
        static float handAcc = 0;
        handAcc += dt;
        float target = 112.f + 56 * gSel;
        while (handAcc >= TICK) {
            handAcc -= TICK;
            if (gHandX < target) gHandX = std::min(target, gHandX + 8);
            else if (gHandX > target) gHandX = std::max(target, gHandX - 8);
        }
    }
    // The game runs in the original's ticks (18.2 a second) while you are out in the world.
    static float acc = 0;
    updateNight(dt);
    if ((gState == ST_PLAY || gState == ST_TOWN) && !gPaused && gChoices.empty() && !gBar && !inConversation() && gNight < 0) {
        acc += dt * gGameSpeed;
        gWorldAnim += gGameSpeed;
        axeTick(dt);
        if (gHaste > 0 && (gHaste -= dt) <= 0) { gHaste = 0; say("The red potion's quickness wears off."); }
        {   // the action button held: the mended boots' charge (forest.inc)
            const Uint8* k = SDL_GetKeyboardState(nullptr);
            bool held = gForceHold || k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_RETURN] || (gPad && SDL_GameControllerGetButton(gPad, SDL_CONTROLLER_BUTTON_A));
            forestFrame(dt);
            poiFrame(dt);
            dashUpdate(dt * gGameSpeed, dt, held);
        }
        if (gModern && !gDash) modernMove(dt * gGameSpeed);
        for (int n = 0; acc >= TICK && n < 4; ++n) { acc -= TICK; gameTick(); }
        if (acc > TICK) acc = 0;
        doorTick();
    } else acc = 0;
    if (gButtonShow > 0 && !gBar) gButtonShow -= dt;
    if (gHealthShow > 0) gHealthShow -= dt;
    weatherTick(dt);
    if (gMoneyShow > 0 && !inConversation()) gMoneyShow -= dt;
    // The joined players (coop.inc): their sticks, and - while the world runs - their steps and doors.
    if (coopCount() > 1) {
        bool runs = (gState == ST_PLAY || gState == ST_TOWN) && !gPaused && gChoices.empty() && !gBar && !inConversation() && gNight < 0;
        for (int k = 1; k < 3; ++k) {
            if (!coopIn(k)) continue;
            activate(k);
            guestStick(dt);
            padZoom(dt);
            if (gView < 1.f && inForest()) gView = std::min(1.f, gView + (1.f - gView) * std::min(1.f, dt * 3.f) + dt * 0.05f);
            if (runs) {
                guestFrame(dt);
                if (gState == ST_PLAY && gChoices.empty() && !inConversation()) modernMove(dt * gGameSpeed);
                doorTick();
            }
            activate(0);
        }
        if (gState == ST_TITLE || gState == ST_DEAD || gState == ST_ENDING || gState == ST_STORY || gState == ST_CREATE || !gModernUI) coopReset();
    }
    updateCam();
}
// The view follows you (kept within an underground place, centred on it when it is smaller).
static void updateCam() {
    gPlayerZone = gHideZone[(((gPlayer.y >> 3) >> 2) & (EB - 1)) * EB + (((gPlayer.x >> 3) >> 2) & (EB - 1))];
    updateBounds();
    int vw = viewW(), vh = viewH();
    gCamX = gPlayer.x + 4 - vw / 2.f;
    gCamY = gPlayer.y - 2 - vh / 2.f;
    if (gBoundOn) {
        auto keep = [](float& c, int v, int lo, int hi) { c = hi - lo <= v ? (lo + hi - v) / 2.f : std::max<float>(lo, std::min<float>(c, hi - v)); };
        keep(gCamX, vw, gBx0 * 8, gBx1 * 8); keep(gCamY, vh, gBy0 * 8, gBy1 * 8);
    }
}

static void frame() {
#ifdef __EMSCRIPTEN__
    static bool storageRead = false;   // the browser's storage comes in after start: then read it
    if (!storageRead && EM_ASM_INT({ return Module.tolFsReady || 0; })) {
        storageRead = true;
        loadSettings();
        applySettings();   // (the music's instruments too, read only now)
        loadEdits();
    }
#endif
    static uint32_t last = SDL_GetTicks();
    uint32_t now = SDL_GetTicks();
    float dt = std::min(0.05f, (now - last) / 1000.0f);
    last = now;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) gRun = false;
#ifndef __EMSCRIPTEN__
        if (ev.type == SDL_DROPFILE) {   // the paper map's scan, dropped on the window: kept with the game's files
            std::string p = ev.drop.file; SDL_free(ev.drop.file);
            std::string e = addPaperMap(p);
            say(e.empty() ? "The paper map is added: M shows it." : e);
            continue;
        }
#endif
        if (ev.type == SDL_KEYDOWN && !ev.key.repeat) { gLastPad = false; handleKey(ev.key.keysym.sym); }
        if (ev.type == SDL_CONTROLLERBUTTONDOWN) gLastPad = true;
        if (gState == ST_EDITOR && ev.type == SDL_TEXTINPUT) { editorText(ev.text.text); continue; }
        if (gState == ST_EDITOR && (ev.type == SDL_MOUSEMOTION || ev.type == SDL_MOUSEBUTTONDOWN ||
                                    ev.type == SDL_MOUSEBUTTONUP || ev.type == SDL_MOUSEWHEEL)) { editorMouse(ev); continue; }
        if (ev.type == SDL_MOUSEWHEEL && (gState == ST_PLAY || gState == ST_TOWN))
            zoomBy(ev.wheel.y > 0 ? 1.15f : ev.wheel.y < 0 ? 1 / 1.15f : 1.f);
        if (ev.type == SDL_CONTROLLERDEVICEADDED) {   // every controller is opened: the first is yours, the others can join (coop.inc)
            SDL_GameController* c = SDL_GameControllerOpen(ev.cdevice.which);
            if (!gPad) gPad = c;
        }
        if (ev.type == SDL_CONTROLLERDEVICEREMOVED) {
            int k = playerOfPad(ev.cdevice.which);
            if (k > 0) coopDrop(k);
            if (k == 0 && gPad) { SDL_GameControllerClose(gPad); gPad = nullptr; }
            else if (SDL_GameController* c = SDL_GameControllerFromInstanceID(ev.cdevice.which)) SDL_GameControllerClose(c);
        }
        if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
            int k = playerOfPad(ev.cbutton.which);
            int b = ev.cbutton.button;
            if (k > 0) { activate(k); padButton(b); activate(0); }   // a joined player's own buttons
            else if (k < 0) {   // a controller no one plays with: Start or A joins (or, with none of yours, it is yours)
                SDL_GameController* c = SDL_GameControllerFromInstanceID(ev.cbutton.which);
                if (!gPad) { gPad = c; padButton(b); }
                else if ((b == SDL_CONTROLLER_BUTTON_START || b == SDL_CONTROLLER_BUTTON_A) && gModernUI && (gState == ST_PLAY || gState == ST_TOWN)) coopJoin(c);
            } else if (gState == ST_EDITOR) editorPad(b);
            else padButton(b);
        }
        mouseEvent(ev);
    }
    update(dt);
    std::fill(gFb.begin(), gFb.end(), argb(0, 0, 0));
    gTarget = gFb.data(); gTW = SW; gTH = SH; gTS = RS;
    gMouseSplit = false;
    if (coopSplit()) renderSplit(); else render();   // (several of you: the screen split, coop.inc)
    if (float k = nightDarkness(); k > 0) {   // the night at the inn: fading to black and back
        int keep = int(256 * (1 - k));
        for (auto& p : gFb) {
            uint32_t r = ((p >> 16) & 255) * keep >> 8, g = ((p >> 8) & 255) * keep >> 8, b = (p & 255) * keep >> 8;
            p = 0xFF000000u | r << 16 | g << 8 | b;
        }
    }
    SDL_UpdateTexture(gTex, nullptr, gFb.data(), PW * 4);
    SDL_RenderClear(gRen);
    SDL_RenderCopy(gRen, gTex, nullptr, nullptr);
    SDL_RenderPresent(gRen);
}

// (Desktop) The save folder: see SAVE_DIR. Saves and settings left in the folder the game was run
// from (where they used to be kept) are copied over the first time - and left where they were.
static void initSaveDir(bool test) {
#ifndef __EMSCRIPTEN__
    namespace fs = std::filesystem;
    std::error_code ec;
    if (const char* d = getenv("TOL_SAVEDIR")) SAVE_DIR = d;
    else if (test) {
        fs::path t = fs::temp_directory_path(ec) / "tol-test-saves";
        fs::remove_all(t, ec);   // (only ever the tests' own folder)
        SAVE_DIR = t.string();
    } else if (char* pref = SDL_GetPrefPath("Lucid", "TimesOfLore")) { SAVE_DIR = pref; SDL_free(pref); }
    if (!SAVE_DIR.empty() && SAVE_DIR.back() != '/' && SAVE_DIR.back() != '\\') SAVE_DIR += '/';
    fs::create_directories(SAVE_DIR, ec);
    if (test || getenv("TOL_SAVEDIR")) return;
    const char* names[] = {"tol.sav", "tol1.sav", "tol2.sav", "tol3.sav", "tol4.sav", "tol5.sav", "tol6.sav", "tol7.sav", "tol8.sav", "settings.txt"};
    for (const char* n : names)
        if (fs::exists(n, ec) && !fs::exists(SAVE_DIR + n, ec)) {
            fs::copy_file(n, SAVE_DIR + n, ec);
            if (!ec) printf("Moved your %s into %s (the old copy is left where it was).\n", n, SAVE_DIR.c_str());
        }
#else
    (void)test;
#endif
}

// ---- The player's own game files (importer.inc) ----
// The port ships none of the original game. The first time it runs it asks for the player's copy
// (the DOS version's folder, or its zip), builds lore.pak from it in the save folder, remembers
// where the copy was (gamefiles.txt), and from then on starts straight away. In the browser the
// page asks for the files (web/shell.html) and calls tol_import; on the desktop this screen does.
[[maybe_unused]] static const char* ORIGINAL_URL = "https://www.myabandonware.com/game/times-of-lore-jg";
static std::string gBaseDir;   // the program's own folder
#if TOL_EMBED
const unsigned char* tolEmbedded(const char* name, size_t* size);   // embedded.cpp (tools/embed.py)
#endif
#ifndef __EMSCRIPTEN__
std::string pickNative(bool zip);   // pickfolder.cpp
#endif

// A file of the port's own (port.pak, the soundfont): where the game was run from, else beside the program.
static std::string dataPath(const char* n) {
    if (access(n, R_OK) == 0 || gBaseDir.empty()) return n;
    std::string b = gBaseDir + n;
    return access(b.c_str(), R_OK) == 0 ? b : std::string(n);
}
// The port's own files: carried in the program (a download), else port.pak beside it.
static bool loadPortPak() {
#if TOL_EMBED
    size_t n = 0;
    if (const unsigned char* d = tolEmbedded("port.pak", &n)) return parsePak(std::vector<uint8_t>(d, d + n));
#endif
    return loadPak(dataPath("port.pak"));
}

static std::string rememberedGameFiles() {
    auto d = loadFile((SAVE_DIR + "gamefiles.txt").c_str());
    std::string p(d.begin(), d.end());
    while (!p.empty() && (p.back() == '\n' || p.back() == '\r')) p.pop_back();
    return p;
}

static bool writeLorePak(const std::map<std::string, std::vector<uint8_t>>& pak) {
    auto bytes = imp::pack(pak);
    std::string out = SAVE_DIR + "lore.pak", tmp = out + ".new";
    FILE* f = fopen(tmp.c_str(), "wb");
    bool ok = f && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    if (f) fclose(f);
    if (ok) { remove(out.c_str()); ok = rename(tmp.c_str(), out.c_str()) == 0; }   // (Windows: rename does not replace)
    if (!ok) remove(tmp.c_str());
    return ok;
}

// Builds lore.pak from the player's files and loads it; from (if given) is remembered as where
// they are. "" when it worked, else what is wrong.
static std::string importFrom(const imp::Files& files, const std::string& from = "") {
    std::map<std::string, std::vector<uint8_t>> pak;
    std::string err = imp::build(files, pak);
    if (!err.empty()) return err;
    if (!writeLorePak(pak)) return "Could not write " + SAVE_DIR + "lore.pak.";
    if (!from.empty()) {
        std::error_code ec;
        std::string abs = std::filesystem::absolute(std::filesystem::u8path(from), ec).u8string();
        if (FILE* f = fopen((SAVE_DIR + "gamefiles.txt").c_str(), "wb")) { fprintf(f, "%s\n", ec ? from.c_str() : abs.c_str()); fclose(f); }
    }
    for (auto& [n, d] : pak) gPak[n] = std::move(d);
    gImages.clear();
    return "";
}

// The paper map, dropped on the window later: added to lore.pak (desktop).
static std::string addPaperMap(const std::string& path) {
    auto data = imp::readAll(path);
    if (!imp::goodMap(data)) return "That picture is not the paper map (it should be the scan of the map from the box).";
    auto raw = loadFile((SAVE_DIR + "lore.pak").c_str());
    auto keep = gPak;
    gPak.clear();
    if (!parsePak(raw)) { gPak = keep; return "No lore.pak to add it to."; }
    std::map<std::string, std::vector<uint8_t>> pak(gPak.begin(), gPak.end());
    gPak = keep;
    pak["images/papermap.jpg"] = data;
    if (!writeLorePak(pak)) return "Could not write lore.pak.";
    gPak["images/papermap.jpg"] = data;
    gImages.erase("papermap.jpg");
    return "";
}

#ifdef __EMSCRIPTEN__
// The page has written the player's chosen files under dir (in the browser's memory only).
extern "C" EMSCRIPTEN_KEEPALIVE const char* tol_import(const char* dir) {
    static std::string err;
    err = importFrom(imp::fromPath(dir));
    return err.c_str();
}
#else
static bool importScreen(const char* given) {
    std::string path = given ? given : "", msg;
    bool tried = false;
    auto attempt = [&](const std::string& p) {
        tried = true;
        msg = importFrom(imp::fromPath(p), p);
        if (msg.empty()) printf("Read your game files from %s into %slore.pak\n", p.c_str(), SAVE_DIR.c_str());
        return msg.empty();
    };
    if (!path.empty() && attempt(path)) return true;
    if (!gBaseDir.empty()) {   // a "game" folder (or zip) put beside the program
        imp::Files f = imp::fromPath(gBaseDir + "game");
        if (f.count("LORE.EXE") && importFrom(f, gBaseDir + "game").empty()) return true;
    }
    if (const char* e = getenv("TOL_GAME"); e && attempt(e)) return true;
    auto choose = [&](bool zip) {
        std::string p = pickNative(zip);
        if (p.empty()) { msg = "No folder chosen. You can also drop it on this window, or type its path and press Enter."; tried = true; return false; }
        path = p;
        return attempt(p);
    };
    SDL_StartTextInput();
    bool typed = false;
    for (;;) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) return false;
            if (ev.type == SDL_DROPFILE || ev.type == SDL_DROPTEXT) {
                std::string p = ev.drop.file; SDL_free(ev.drop.file);
                if (p.rfind("file://", 0) == 0) p = p.substr(7);
                while (!p.empty() && (p.back() == '\n' || p.back() == '\r')) p.pop_back();
                path = p;
                if (attempt(p)) { SDL_StopTextInput(); return true; }
            }
            if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT)
                if (choose(false)) { SDL_StopTextInput(); return true; }
            if (ev.type == SDL_TEXTINPUT) {
                if (!typed && (ev.text.text[0] == 'z' || ev.text.text[0] == 'Z') && path.empty()) { if (choose(true)) { SDL_StopTextInput(); return true; } continue; }
                path += ev.text.text; typed = true;
            }
            if (ev.type == SDL_KEYDOWN) {
                SDL_Keycode k = ev.key.keysym.sym;
                if (k == SDLK_ESCAPE) return false;
                if (k == SDLK_BACKSPACE && !path.empty()) { path.pop_back(); if (path.empty()) typed = false; }
                if (k == SDLK_v && (ev.key.keysym.mod & (KMOD_CTRL | KMOD_GUI))) if (char* c = SDL_GetClipboardText()) { path += c; typed = true; SDL_free(c); }
                if (k == SDLK_F1) SDL_OpenURL(ORIGINAL_URL);
                if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
                    if (!typed || path.empty()) { if (choose(false)) { SDL_StopTextInput(); return true; } continue; }
                    std::string p = path;
                    if (p.size() > 1 && p[0] == '~' && getenv("HOME")) p = getenv("HOME") + p.substr(1);
                    if (p.size() > 1 && (p[0] == '"' || p[0] == '\'')) p = p.substr(1, p.size() - 2);
                    if (attempt(p)) { SDL_StopTextInput(); return true; }
                }
            }
        }
        std::fill(gFb.begin(), gFb.end(), argb(0, 0, 0));
        gTarget = gFb.data(); gTW = SW; gTH = SH; gTS = RS;
        uint32_t gold = argb(216, 176, 72), fg = argb(232, 220, 192), dim = argb(138, 128, 112), red = argb(232, 112, 96);
        auto lines = [&](int y, const std::string& s, uint32_t c) { for (auto& l : wrap(s, 38)) { text(8, y, l, c); y += 10; } return y; };
        text(160 - 4 * (int)strlen(GAME_NAME), 10, GAME_NAME, gold);
        int y = lines(28, "This game plays with your own copy of Times of Lore (DOS, 1988). It is read once, on this computer, and remembered.", fg);
        y += 6;
        fill(60, y, 200, 16, gold);
        text(160 - 4 * 18, y + 4, "Choose game folder", argb(0, 0, 0));
        y = lines(y + 22, "Enter or click: the folder with LORE.EXE in it. Z: its zip. Or drop either on this window.", dim);
        if (typed) {
            std::string shown = "> " + path + ((SDL_GetTicks() / 400) % 2 ? "_" : " ");
            if (shown.size() > 38) shown = "> ..." + shown.substr(shown.size() - 33);
            text(8, y + 2, shown, gold);
            y += 14;
        }
        if (tried && !msg.empty()) y = lines(y + 4, msg, red);
        text(8, 178, "No copy? F1: where to get it.", dim);
        text(8, 189, "Esc quits.", dim);
        SDL_UpdateTexture(gTex, nullptr, gFb.data(), PW * 4);
        SDL_RenderClear(gRen);
        SDL_RenderCopy(gRen, gTex, nullptr, nullptr);
        SDL_RenderPresent(gRen);
        if (const char* shot = getenv("TOL_IMPORTSHOT")) {   // (tests) this screen as import.ppm, then stop
            if (*shot == '2' && !tried) { attempt("/nowhere"); continue; }
            FILE* f = fopen("import.ppm", "wb");
            fprintf(f, "P6 %d %d 255\n", PW, PH);
            for (uint32_t c : gFb) { fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); }
            fclose(f);
            return false;
        }
        SDL_Delay(16);
    }
}
#endif

// --import-check <folder>: the importer's entries against a developer's assets.pak (made by
// tools/extract_assets.py), entry by entry; pictures compared by their pixels.
static int importCheck(const char* dir) {
    std::map<std::string, std::vector<uint8_t>> pak;
    std::string err = imp::build(imp::fromPath(dir), pak);
    if (!err.empty()) { printf("%s\n", err.c_str()); return 1; }
    if (!loadPak("assets.pak")) { printf("no assets.pak to compare with\n"); return 1; }
    int bad = 0, same = 0;
    auto old = gPak;
    for (auto& [n, d] : pak) {
        auto it = old.find(n);
        if (it == old.end()) { printf("only in import: %s\n", n.c_str()); bad++; continue; }
        bool eq = it->second == d;
        if (!eq && n.size() > 4 && n.compare(n.size() - 4, 4, ".png") == 0) {
            gPak[n] = d; gImages.erase(n.substr(n.find('/') + 1));
            Image a = *getImage(n.substr(n.find('/') + 1));
            gPak[n] = it->second; gImages.erase(n.substr(n.find('/') + 1));
            Image* b = getImage(n.substr(n.find('/') + 1));
            eq = b && a.w == b->w && a.h == b->h && a.px == b->px;
            gImages.clear();
        }
        if (eq) same++; else { printf("differs: %s (%zu vs %zu bytes)\n", n.c_str(), d.size(), it->second.size()); bad++; }
    }
    for (auto& [n, d] : old)
        if (!pak.count(n)) printf("not made by the importer: %s\n", n.c_str());
    printf("%d same, %d different\n", same, bad);
    return bad ? 1 : 0;
}

int main(int argc, char** argv) {
#ifdef __EMSCRIPTEN__
    EM_ASM({
        if (Module.tolMounted) { Module.tolFsReady = 1; return; }   // the page has already read /save (shell.html)
        try { FS.mkdir('/save'); } catch (e) {}
        try { FS.mount(IDBFS, {}, '/save'); } catch (e) {}
        Module.tolFsReady = 0;
        FS.syncfs(true, function(err) { Module.tolFsReady = 1; });   // the saved files arrive later
    });
#endif
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER);
    gWin = SDL_CreateWindow(GAME_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                            PW, PH, SDL_WINDOW_RESIZABLE);
    gRen = SDL_CreateRenderer(gWin, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!gRen) gRen = SDL_CreateRenderer(gWin, -1, 0);
    SDL_RenderSetLogicalSize(gRen, PW, PH);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    gTex = SDL_CreateTexture(gRen, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, PW, PH);
    gFb.resize((size_t)PW * PH);
    gTarget = gFb.data();
    if (char* b = SDL_GetBasePath()) { gBaseDir = b; SDL_free(b); }
    bool shot = argc > 1 && !strcmp(argv[1], "--shot");
    if (argc > 2 && !strcmp(argv[1], "--import-check")) return importCheck(argv[2]);
    initSaveDir(shot);
    // The port's own files, then the game's own (lore.pak, made from the player's copy). A
    // developer's assets.pak holds both (TOL_OWNFILES=1 leaves it out, to try the release's way).
    if (getenv("TOL_OWNFILES") || !loadPak(dataPath("assets.pak"))) {
        if (!loadPortPak()) { SDL_Log("port.pak missing"); return 1; }
        loadPak(SAVE_DIR + "lore.pak");
#ifndef __EMSCRIPTEN__
        // Made by an older version of the importer (or gone): made again from where the player's
        // files were last time, if they are still there.
        auto& v = pakFile("lore/version");
        if (std::string(v.begin(), v.end()) != std::to_string(imp::VERSION)) {
            std::string from = rememberedGameFiles();
            if (!from.empty()) {
                imp::Files f = imp::fromPath(from);
                if (f.count("LORE.EXE")) importFrom(f, from);
            }
        }
#endif
    }
    if (!gPak.count("world/ds.bin")) {
#ifdef __EMSCRIPTEN__
        SDL_Log("no game files: the page asks for them first");
        return 1;
#else
        const char* given = argc > 2 && !strcmp(argv[1], "--game") ? argv[2] : nullptr;
        if (!importScreen(given)) return 0;
#endif
    }
    if (Image* ic = getImage("icon.png")) {   // the window's icon
        if (SDL_Surface* sf = SDL_CreateRGBSurfaceFrom(ic->px.data(), ic->w, ic->h, 32, ic->w * 4, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)) {
            SDL_SetWindowIcon(gWin, sf);
            SDL_FreeSurface(sf);
        }
    }
    loadData();
    {
        auto it = gPak.find("data/font.ch");
        if (it != gPak.end() && it->second.size() >= sizeof gFont) {
            memcpy(gFont, it->second.data(), sizeof gFont);
            gHaveFont = true;
        }
    }
    loadSettings();
    {
#if TOL_EMBED
        size_t sfn = 0;
        if (const unsigned char* sf = tolEmbedded("soundfonts/tol-music.sf2", &sfn)) Music::init("(carried in the program)", sf, (int)sfn);
        else
#endif
        Music::init(dataPath("soundfonts/tol-music.sf2").c_str());
    }
    applySettings();
    adoptOldSave();
    gSaveExists = newestSlot() > 0;
    gState = ST_TITLE;
#ifdef __EMSCRIPTEN__
    {
        char* v = (char*)EM_ASM_PTR({ return stringToNewUTF8(Module.tolVersion || ""); });
        gVersion = v; free(v);
    }
#endif
    if (argc > 1 && !strcmp(argv[1], "--shot")) {
        std::string m = argc > 2 ? argv[2] : "title";
        if (m == "title") { gState = ST_TITLE; gTitleT = argc > 3 ? (float)atof(argv[3]) : 10.f; }
        else if (m == "credits") { gState = ST_CREDITS; buildTitleMenu(); }
        else if (m == "editor") { finishCreate(); gPlayer.x = 690 * 8; gPlayer.y = 610 * 8; openEditor(); gEdZoom = 0.25f; gEdMouseX = 640; gEdMouseY = 400; edPick(1520, 460);
            if (getenv("TOL_EDZOOM")) gEdZoom = (float)atof(getenv("TOL_EDZOOM"));
            if (getenv("TOL_EDAT")) { int x, y; sscanf(getenv("TOL_EDAT"), "%d,%d", &x, &y); gEdX = x * 8.f; gEdY = y * 8.f; }
            if (getenv("TOL_EDHELP")) gEdHelp = true;
            if (getenv("TOL_EDWARP")) { if (atoi(getenv("TOL_EDWARP")) == 2) { gModernUI = true; gState = ST_PLAY; coopJoin(nullptr); gState = ST_EDITOR; } gEdBack = ST_PLAY; gEdMouseX = PW / 2; gEdMouseY = PH / 2; editorKey(SDLK_g); printf("warp: state %d hero at %d,%d inside %d\n", (int)gState, gPlayer.x >> 3, gPlayer.y >> 3, gInside); }
            if (getenv("TOL_EDPOI")) {   // two points, the window open on the first
                gEdTool = 6; gPois.push_back({1100, 600, "POI-1", "Cave entrance into the hillside"}); gPois.push_back({1112, 606, "POI-2", "An encounter: a hermit by the stream"});
                gEdX = 1106 * 8; gEdY = 603 * 8; gEdMouseX = 900; gEdMouseY = 500;
                if (atoi(getenv("TOL_EDPOI")) == 2) { edPoiAt(1100, 600); gLastPad = false; }
            }
            if (getenv("TOL_EDPAINT")) { gEdTool = 1; edApplyBlocks(672 >> 2, 592 >> 2, 715 >> 2, 627 >> 2); gEdX = 694 * 8; gEdY = 610 * 8; } }
        else if (m == "story") { gState = ST_STORY; gStoryPage = argc > 3 ? atoi(argv[3]) : 0; gSel = argc > 4 ? atoi(argv[4]) : 0; gHandX = 112 + 56 * gSel; }
        else if (m == "create") { gState = ST_CREATE; gSel = argc > 3 ? atoi(argv[3]) : 1; }
        else if (m == "inv") { finishCreate(); gState = ST_INV; }
        else if (m == "map") { finishCreate(); gState = ST_MAP; }
        else if (m == "settings") { finishCreate(); gState = ST_PLAY; openSettings(); gSetSel = argc > 3 ? atoi(argv[3]) : 7; }
        else if (m == "debug") { finishCreate(); gState = ST_PLAY; openDebug(); }
        else if (m == "options") { finishCreate(); doOptions(); }
        else if (m == "town") { finishCreate(); }
        else if (m == "play") { finishCreate(); if (argc > 3) gView = (float)atof(argv[3]); }
        int ticks = argc > 4 ? atoi(argv[4]) : 40;   // let the world run a little
        if (gState == ST_PLAY) for (int i = 0; i < ticks; ++i) gameTick();
        // argv[5]: a walk, e.g. "2:6,1:4" = down for 6 ticks, then right for 4 (0 up 1 right 2 down 3 left)
        if (getenv("TOL_CLASSIC")) gModern = false;
        if (getenv("TOL_HP")) gPlayer.hp = atoi(getenv("TOL_HP"));
        if (getenv("TOL_HOUR")) gHour = atoi(getenv("TOL_HOUR"));
        if (getenv("TOL_GIVE")) gPlayer.objects.push_back(atoi(getenv("TOL_GIVE")));
        if (const char* bt = getenv("TOL_BLINK")) {   // watch one character tick by tick
            int t = (int)strtol(bt, nullptr, 0);
            const Loc& L = gLocs[gHome[t]];
            gInside = L.bf == 255 ? -1 : L.bf & 63; gFloor = L.bf == 255 ? 0 : L.bf >> 6;
            gPlayer.x = L.x + 12 + 40; gPlayer.y = L.y + 12; gSector = -1;
            if (getenv("TOL_BLINKAT")) { int x, y; sscanf(getenv("TOL_BLINKAT"), "%d,%d", &x, &y); gPlayer.x = x; gPlayer.y = y; }
            for (auto& a : gAct) a.used = false;
            printf("home %d at %d,%d bf %d; hour %d\n", gHome[t], L.x / 8, L.y / 8, L.bf, gHour);
            for (int i = 0; i < 40; ++i) {
                gameTick();
                int k = -1; for (int j = 0; j < MAX_ACTORS; ++j) if (gAct[j].used && gAct[j].type == t) k = j;
                if (k < 0) printf("t%d: gone\n", i);
                else { auto& a = gAct[k]; printf("t%d: slot %d at %d,%d b%d f%d anim %d mode %d cur %d wait %d tx %d,%d\n", i, k, a.x, a.y, a.building, a.floor, a.anim, a.mode, a.cursor, a.schedWait, a.tx, a.ty); }
            }
        }
        if (const char* wt = getenv("TOL_WEATHER")) {   // stand somewhere and let the weather come in
            int x, y; float secs; sscanf(wt, "%d,%d,%f", &x, &y, &secs);
            gPlayer.x = x * 8 + 4; gPlayer.y = y * 8 + 4; gInside = -1; gFloor = 0; gSector = -1;
            for (float e = 0; e < secs; e += 0.05f) weatherTick(0.05f);
            printf("weather at %d,%d: desert %.2f dust %.2f fog %.2f\n", x, y, desertHere(), gDust, gFog);
        }
        if (getenv("TOL_RUMACK")) {   // rumours of things you have: boots worn, the giant dead with its pelt
            gPlayer.objects.push_back(6); gPlayer.objects.push_back(PELT); setQuestFlags(questFlags() | 0x20); gGiantDead = true;
            int s = freeSlot(); Actor v; v.used = true; v.type = 0x40; v.x = gPlayer.x; v.y = gPlayer.y - 20; v.anim = 3; v.mode = 2; gAct[s] = v;
            std::set<std::string> seen;
            for (int pass = 0; pass < 6; ++pass) {
                gPlayer.x = (pass < 3 ? 1378 : 1202) * 8; gPlayer.y = (pass < 3 ? 665 : 185) * 8;
                for (int i = 0; i < 40; ++i) { gScroll.clear(); originalRumour(s); std::string t; for (auto& l : gScroll) t += l + " "; seen.insert(t); }
            }
            for (auto& t : seen) if (t.find("boots") != std::string::npos || t.find("giant") != std::string::npos) printf("R: %s\n", t.c_str());
        }
        if (getenv("TOL_BOOTS")) {   // how far you walk in a second, without and with the boots
            gInside = -1; gFloor = 0;
            for (int hero = 0; hero < 3; ++hero)
            for (int pass = 0; pass < 2; ++pass) {
                gPlayer.hero = hero;
                if (pass == 0) { auto it = std::find(gPlayer.objects.begin(), gPlayer.objects.end(), 6); if (it != gPlayer.objects.end()) gPlayer.objects.erase(it); setQuestFlags(questFlags() & ~0x20); }
                for (int cls = 0; cls < 2; ++cls) {
                    gModern = cls == 0;
                    gPlayer.x = 1510 * 8 + 4; gPlayer.y = 205 * 8 + 4;
                    int x0 = gPlayer.x;
                    float acc = 0;
                    for (int i = 0; i < 18; ++i) { gForceDir = 3; acc += TICK * gGameSpeed; if (gModern) modernMove(TICK * gGameSpeed); while (acc >= TICK) { acc -= TICK; gameTick(); } }
                    gForceDir = -1;
                    printf("%s, %s: %d cells in a second\n", pass ? "boots on" : "no boots", gModern ? "modern" : "classic", (gPlayer.x - x0) / 8);
                }
                gPlayer.objects.push_back(6); setHolder(6, HOLDER_YOU); useItem(6);
            }
            gModern = true;
        }
        if (getenv("TOL_BAGFULL")) {   // a full bag: the list scrolls; food and things that won't fit
            for (int id : {0, 2, 3, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21, 22, 23}) gPlayer.objects.push_back(id);
            gPlayer.food = FOOD_MAX;
            dropObject(19, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor);
            doPickUp(); printf("food: %s\n", gScroll.empty() ? "" : gScroll[0].c_str()); gScroll.clear();
            while ((int)gPlayer.objects.size() < BAG_MAX) gPlayer.objects.push_back(21);
            gGround.pop_back(); dropObject(4, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor);
            doPickUp(); std::string t; for (auto& l : gScroll) t += l + " "; printf("full bag: %s\n", t.c_str()); gScroll.clear();
            gPlayer.objects.resize(17);
            openMenu(1); gBagSel = 13;
        }
        if (getenv("TOL_TUNES")) {   // which tune plays where
            struct P { const char* n; int x, y, b, f; } ps[] = {{"Eralan inn", 580, 558, 0, 1}, {"outdoors", 600, 600, -1, 0},
                {"Regent's castle", 650, 570, 1, 0}, {"Ganestor tavern", 1830, 1400, 36, 1}, {"temple", 1870, 345, 46, 1}, {"dungeon", 69, 1045, -1, 0}};
            for (auto& p : ps) {
                gPlayer.x = p.x * 8; gPlayer.y = p.y * 8; gInside = p.b; gFloor = p.f; gDungeon = p.y >= 1024;
                printf("%-16s -> %s\n", p.n, worldTune().c_str());
            }
            gDungeon = false;
        }
        if (getenv("TOL_CAVETEST")) {   // a cave carved and labelled in memory; walk in by its entrance
            caveFromPaint();
            gEdTool = 6; edApplyBlocks(100, 100, 111, 110);
            gEdTool = 5; edApplyBlocks(102, 102, 106, 107); edApplyBlocks(106, 104, 109, 106); edApplyBlocks(104, 108, 105, 108); gPaint[109 * EB + 104] = (int16_t)(gCaveBase + 17);
            gLabels.push_back({100, 100, 111, 110, "Test Cave"});
            gEdTool = 2; edApplyBlocks(100, 100, 111, 110); zoneHidden();
            gDoors.push_back({104 * 4 + 1, 109 * 4 + 2, "Test Cave"});
            gInside = -1; gFloor = 0;
            int ex = gPlayer.x / 8, ey = gPlayer.y / 8 - 3;
            gDoors.push_back({ex, ey, "Test Cave"});
            printf("cave tiles %d base %d; entrance %d,%d\n", gCaveCount, gCaveBase, ex, ey);
            for (int i = 0; i < 16; ++i) { gForceDir = 0; if (gModern) modernMove(TICK); gameTick(); doorTick(); }
            gForceDir = -1; gNight = -1;
            printf("now at %d,%d dungeon %d danger %d\n", gPlayer.x / 8, gPlayer.y / 8, inMadeDungeon(), dangerLevel());
        }
        if (getenv("TOL_HINT2")) {   // after the Regent's task: hints in Eralan, and villagers asked
            setb(0x2E70 + 0x08, 0xFF); setb(0x2E70 + 0x00, 14);
            gPlayer.x = 661 * 8; gPlayer.y = 617 * 8; gInside = -1;
            printf("hint: %s\n", questHint().c_str());
            gPlayer.x = 1833 * 8; gPlayer.y = 1426 * 8;
            printf("in Ganestor: %s\n", questHint().c_str());
            gTopics.push_back(0x22); printf("  with the secret way: %s\n", questHint().c_str());
            gTopics.push_back(0x24); printf("  with the tunnel: %s\n", questHint().c_str());
            pullLever(); printf("  lever pulled: %s\n", questHint().c_str()); pullLever();
            gTopics.pop_back(); gTopics.pop_back();
            gPlayer.x = 661 * 8; gPlayer.y = 617 * 8;
            { Goal g = questGoal(); printf("goal type 0x%x home %d loc %d,%d bf %d; slot10 type 0x%x\n", g.type, g.type >= 0 ? gHome[g.type] : -1,
                g.type >= 0 && gHome[g.type] < 118 ? gLocs[gHome[g.type]].x / 8 : -1, g.type >= 0 && gHome[g.type] < 118 ? gLocs[gHome[g.type]].y / 8 : -1,
                g.type >= 0 && gHome[g.type] < 118 ? gLocs[gHome[g.type]].bf : -1, typeWithSlot(10)); }
            int hints = 0, n = 0;
            for (int t = 0; t < 71; ++t) if (dsb(0x2E70 + t) >= 35 && !isEnemy(gAct[0])) {}
            for (int i = 0; i < 40; ++i) {
                int s = freeSlot(); Actor v; v.used = true; v.random = true; v.type = 0x40; v.seed = 1000 + i * 7919u; v.x = gPlayer.x; v.y = gPlayer.y - 20; v.anim = 3; v.mode = 2; gAct[s] = v;
                gScroll.clear(); reply(6, 0, s); std::string t; for (auto& l : gScroll) t += l + " ";
                if (t.find("Ganestor") != std::string::npos) ++hints; ++n; gAct[s].used = false;
            }
            {   // asking about the Tablet, and the Regent about the High King
                int hits2 = 0;
                for (int i = 0; i < 40; ++i) {
                    int s = freeSlot(); Actor v; v.used = true; v.random = true; v.type = 0x40; v.seed = 5000 + i * 7919u; v.x = gPlayer.x; v.y = gPlayer.y - 20; v.anim = 3; v.mode = 2; gAct[s] = v;
                    gScroll.clear(); reply(1, 2, s); std::string t; for (auto& l : gScroll) t += l + " ";
                    if (t.find("Ganestor") != std::string::npos) { ++hits2; if (hits2 == 1) printf("asked: %s\n", t.c_str()); } gAct[s].used = false;
                }
                printf("asked about the Tablet: %d of 40 point to Ganestor\n", hits2);
                int s = freeSlot(); Actor r; r.used = true; r.type = 0x00; r.x = gPlayer.x; r.y = gPlayer.y - 20; r.anim = 3; r.mode = 2; gAct[s] = r;
                gScroll.clear(); reply(1, 0x1B, s); std::string t; for (auto& l : gScroll) t += l + " "; printf("regent: %s\n", t.c_str());
            }
            printf("villagers chatting: %d of %d point to Ganestor; type 0x40 slot %d\n", hints, n, dsb(0x2E70 + 0x40));
        }
        if (getenv("TOL_HINT")) {   // the quest hint from a few places, at the start
            for (auto pt : {std::pair<int,int>{661, 617}, {1202, 185}, {1833, 1426}, {600, 570}}) {
                gPlayer.x = pt.first * 8; gPlayer.y = pt.second * 8; gInside = -1;
                printf("at %d,%d: %s\n", pt.first, pt.second, questHint().c_str());
            }
            setb(0x2E70 + 0x08, 8);   // the Prior's task taken
            gPlayer.x = 661 * 8; gPlayer.y = 617 * 8; printf("task taken, Eralan: %s\n", questHint().c_str());
            gPlayer.x = 700 * 8; gPlayer.y = 200 * 8; printf("task taken, near camp: %s\n", questHint().c_str());
        }
        if (getenv("TOL_POINT")) {   // villagers asked about topics: who points the way
            int px, py; sscanf(getenv("TOL_POINT"), "%d,%d", &px, &py);
            gPlayer.x = px * 8; gPlayer.y = py * 8; gInside = -1;
            int hits = 0;
            for (int topic : {0x1B, 0x09, 0x1C, 0x1E, 0x22}) for (unsigned sd = 1; sd <= 40; ++sd) {
                Actor v; v.type = 0x40; v.random = true; v.seed = sd * 7919u;
                std::string r = pointTheWay(v, topic);
                if (!r.empty()) { ++hits; printf("topic 0x%x: %s\n", topic, r.c_str()); }
            }
            printf("pointed %d of 200\n", hits);
        }
        if (getenv("TOL_WHO")) {   // who lives near a cell: type, name, dialog slot, home
            int cx, cy; sscanf(getenv("TOL_WHO"), "%d,%d", &cx, &cy);
            for (int t = 0; t < 71; ++t) {
                int h = gTypes[t].home; if (h < 0 || h >= 118) continue;
                int x = gLocs[h].x / 8, y = gLocs[h].y / 8;
                if (std::abs(x - cx) > 110 || std::abs(y - cy) > 110) continue;
                int sl = dsb(0x2E70 + t);
                printf("type 0x%02x %-22s slot %3d at %d,%d bf %d holds:", t, nameOf(t).c_str(), sl, x, y, gLocs[h].bf);
                for (int o = 0; o < 24; ++o) if (holderOf(o) == t) printf(" %d", o);
                printf("\n");
            }
        }
        if (getenv("TOL_INNS")) {   // a night in every inn: where you wake, and can you walk off?
            for (int t = 0; t < 71; ++t) {
                if (gTypes[t].nameClass != 6 || gHome[t] >= 118 || gLocs[gHome[t]].bf == 255) continue;
                const Loc& L = gLocs[gHome[t]];
                gInside = L.bf & 63; gFloor = L.bf >> 6; gPlayer.x = L.x + 12; gPlayer.y = L.y + 12; gSector = -1;
                for (auto& a : gAct) a.used = false;
                wakeByBed();
                int wx = gPlayer.x, wy = gPlayer.y, wf = gFloor;
                printf("inn of type 0x%x (building %d): wake at %d,%d floor %d; walks:", t, gInside, wx / 8, wy / 8, wf);
                for (int d = 0; d < 4; ++d) {
                    gPlayer.x = wx; gPlayer.y = wy; gFloor = wf;
                    for (int i = 0; i < 12; ++i) { gForceDir = d; modernMove(TICK); }
                    gForceDir = -1; modernMove(TICK);
                    printf(" %c%d", "NESW"[d], (std::abs(gPlayer.x - wx) + std::abs(gPlayer.y - wy)) / 8);
                }
                printf("\n");
                gPlayer.x = wx; gPlayer.y = wy; gFloor = wf;
            }
        }
        if (getenv("TOL_NIGHT")) {   // a night at the inn: where do you wake?
            gHour = 12; gPlayer.hp = 80;
            printf("before: %d,%d inside %d floor %d hour %d\n", gPlayer.x / 8, gPlayer.y / 8, gInside, gFloor, gHour);
            startNight();
            float t = atof(getenv("TOL_NIGHT"));
            for (float e = 0; e < t; e += 0.05f) updateNight(0.05f);
            printf("after: %d,%d inside %d floor %d hour %d hp %d dark %.2f\n", gPlayer.x / 8, gPlayer.y / 8, gInside, gFloor, gHour, gPlayer.hp, nightDarkness());
        }
        if (getenv("TOL_BUY")) { int g = gPlayer.gold, f = gPlayer.food; gPlayer.gold -= 10; gPlayer.food++; noteMoney(g, f); }
        if (getenv("TOL_CELLS")) {   // the cells round you (id/class), on your floor
            int x0 = gPlayer.x / 8 - 12, y0 = gPlayer.y / 8 - 8;
            printf("inside %d floor %d at %d,%d\n", gInside, gFloor, gPlayer.x / 8, gPlayer.y / 8);
            for (int y = y0; y < y0 + 18; ++y) { for (int x = x0; x < x0 + 26; ++x) printf("%3d%c", cellAt(x, y), "._DUdT#"[classAt(x, y)]); printf("\n"); }
        }
        if (getenv("TOL_HEALTEST")) { gPlayer.hp = 60; useItem(14); for (int i = 0; i < 6; ++i) gameTick(); printf("hp %d glow %d\n%s\n", gPlayer.hp, gHealGlow, examineText(13).c_str()); }
        if (getenv("TOL_T4")) {   // the original map's TILE4 entries for a rectangle of blocks
            int x0, y0, x1, y1; sscanf(getenv("TOL_T4"), "%d,%d,%d,%d", &x0, &y0, &x1, &y1);
            for (int by = y0; by <= y1; ++by) for (int bx = x0; bx <= x1; ++bx) printf("T4 %d %d %d\n", bx, by, mapT4(bx, by));
        }
        if (const char* lm = getenv("TOL_LAIRMOB")) {   // stand in a lair: who comes?
            int x, y; sscanf(lm, "%d,%d", &x, &y);
            gPlayer.x = x * 8 + 4; gPlayer.y = y * 8 + 4; gInside = -1; gFloor = 0; gSector = -1;
            for (auto& a : gAct) a.used = false;
            printf("placed creatures in the edits: %d\n", (int)placedCreatures().size());
            int hp0 = gPlayer.hp;
            for (int i = 0; i < 30; ++i) gameTick();
            for (auto& a : gAct) if (a.used && a.placed > 0) printf("placed #%d %s at %d,%d mode %d\n", a.placed, nameOf(a.type).c_str(), a.x / 8, a.y / 8, a.mode);
            printf("you %d -> %d hp\n", hp0, gPlayer.hp);
        }
        if (getenv("TOL_THANKS")) {   // the woodsman before and after the chieftain falls
            gPlayer.x = 709 * 8; gPlayer.y = 340 * 8; gInside = -1;
            int s = freeSlot(); Actor w; w.used = true; w.type = 0x0B; w.x = gPlayer.x + 8; w.y = gPlayer.y - 12; w.mode = 2; w.anim = 3; gAct[s] = w;
            auto all = [] { std::string t; for (auto& l : gScroll) t += l + " "; gScroll.clear(); return t; };
            gScroll.clear(); reply(6, 0, s); printf("before: %s\n", all().c_str());
            gHome[0x33] = 255;
            talkTo(s); printf("talk after: %s\n", gConvText.c_str()); endConversation();
            reply(6, 0, s); printf("chat later: %s\n", all().c_str());
        }
        if (getenv("TOL_LOOT")) {   // the giant lair's end: take the hoard and the scroll, read the scroll
            gInside = -1; gFloor = 0;
            gPlayer.x = 1902 * 8 + 4; gPlayer.y = 1934 * 8 + 4; int g0 = gPlayer.gold; doPickUp();
            gPlayer.x = 1890 * 8 + 4; gPlayer.y = 1934 * 8 + 4; doPickUp();
            printf("gold %d -> %d; holding the warp scroll %d\n", g0, gPlayer.gold, (int)heldObject(WARP_SCROLL));
            useItem(WARP_SCROLL); printf("it offers %d towns\n", (int)gChoices.size());
            chooseWarp(3); printf("read for Rhyder: now at %d,%d\n", gPlayer.x / 8, gPlayer.y / 8);
        }
        if (getenv("TOL_HASTE")) {   // the red potion: speed on foot and with the sword, before and after
            auto run = [&]() { int x0 = gPlayer.x; for (int i = 0; i < 18; ++i) { gForceDir = 1; modernMove(TICK); } gForceDir = -1; modernMove(TICK); int d = gPlayer.x - x0; gPlayer.x = x0; return d; };
            auto swings = [&]() { int n = 0; gPlayer.cool = 0; for (int i = 0; i < 400; ++i) { if (gPlayer.cool == 0) { gPlayer.cool = 2 + rand() % 4; n++; } gameTick(); } return n; };
            gModern = true; gInside = -1; gFloor = 0; gDungeon = false; gPlayer.x = 600 * 8; gPlayer.y = 600 * 8; gGhost = true; srand(1); int w0 = run(), s0 = swings();
            gPlayer.objects.push_back(23); useItem(23); printf("haste %.0f s, %s\n", gHaste, gScroll.empty() ? "" : gScroll[0].c_str());
            srand(1); int w1 = run(), s1 = swings();
            printf("walk %d -> %d px a second; swings in 400 ticks %d -> %d\n", w0, w1, s0, s1);
            gHaste = 0.01f; float dt = 0.02f; if (gHaste > 0 && (gHaste -= dt) <= 0) { gHaste = 0; say("The red potion's quickness wears off."); }
            printf("after: %s\n", gScroll.empty() ? "" : gScroll[0].c_str());
        }
        if (const char* lt = getenv("TOL_LAIR")) {   // walk into a lair by its entrance: where do you come out?
            int ex, ey; sscanf(lt, "%d,%d", &ex, &ey);
            gPlayer.x = ex * 8 + 4; gPlayer.y = (ey + 5) * 8 + 4; gInside = -1; gFloor = 0; gSector = -1;
            for (auto& a : gAct) a.used = false;
            gGiantDead = true; gHome[0x43] = 255;   // (not to be eaten on the way in)
            for (int i = 0; i < 40; ++i) { gForceDir = 0; if (gModern) modernMove(TICK); gameTick(); doorTick(); if (inMadeDungeon()) break; }
            gForceDir = -1; gNight = -1;
            for (int i = 0; i < 6; ++i) gameTick();
            int n = 0; for (auto& a : gAct) n += a.used && a.placed > 0;
            printf("lair: now at %d,%d in a dungeon %d, tune %s, %d placed creatures near, %d things on the ground\n",
                   gPlayer.x / 8, gPlayer.y / 8, inMadeDungeon(), worldTune().c_str(), n, (int)std::count_if(gGround.begin(), gGround.end(), [](const GroundObject& o) { return o.id >= 25; }));
            if (getenv("TOL_LAIRSPAWN")) {   // who wanders in, over a long while
                std::map<std::string, int> seen; gInvincible = true;
                for (int i = 0; i < 20000; ++i) { gameTick(); for (auto& a : gAct) if (a.used && a.random && a.seed) { seen[nameOf(a.type)]++; a.seed = 0; } }
                for (auto& k : seen) printf("spawned %s x%d\n", k.first.c_str(), k.second);
            }
            if (getenv("TOL_LAIROUT")) {   // and back out the way you came
                for (int i = 0; i < 6; ++i) { gameTick(); doorTick(); }
                for (int i = 0; i < 40; ++i) { gForceDir = 2; if (gModern) modernMove(TICK); gameTick(); doorTick(); if (!inMadeDungeon()) break; }
                gForceDir = -1;
                printf("out: now at %d,%d (px %d,%d) in a dungeon %d\n", gPlayer.x / 8, gPlayer.y / 8, gPlayer.x, gPlayer.y, inMadeDungeon());
            }
        }
        if (const char* de = getenv("TOL_DEADENDS")) {   // where the hero fits in an area, and its dead ends
            int x0, y0, x1, y1; sscanf(de, "%d,%d,%d,%d", &x0, &y0, &x1, &y1);
            gInside = -1; gDungeon = false;
            int W = x1 - x0, H = y1 - y0;
            std::vector<char> fit(W * H, 0);
            for (int y = 1; y < H - 1; ++y) for (int x = 1; x < W - 1; ++x) {
                bool ok = true;
                for (int j = -1; j <= 1 && ok; ++j) for (int i = -1; i <= 1 && ok; ++i) ok = classAt(x0 + x + i, y0 + y + j) == 0;
                fit[y * W + x] = ok;
            }
            // the largest connected region (reachable from the open land)
            std::vector<int> comp(W * H, -1); int best = -1, bestN = 0, nc = 0;
            for (int i = 0; i < W * H; ++i) if (fit[i] && comp[i] < 0) {
                std::vector<int> st{i}; comp[i] = nc; int n = 0;
                while (!st.empty()) { int k = st.back(); st.pop_back(); n++; int x = k % W, y = k / W;
                    for (int d = 0; d < 4; ++d) { int nx = x + DX[d], ny = y + DY[d]; if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue; int q = ny * W + nx; if (fit[q] && comp[q] < 0) { comp[q] = nc; st.push_back(q); } } }
                if (n > bestN) { bestN = n; best = nc; } nc++;
            }
            printf("fit cells %d, main region %d\n", (int)std::count(fit.begin(), fit.end(), 1), bestN);
            if (FILE* pg = fopen("fit.pgm", "wb")) { fprintf(pg, "P5 %d %d 255\n", W, H); for (int k = 0; k < W * H; ++k) fputc(comp[k] == best ? 255 : fit[k] ? 120 : classAt(x0 + k % W, y0 + k / W) == 0 ? 60 : 0, pg); fclose(pg); }
            // dead ends: trim the region's tips again and again; a long trimmed chain is a cul-de-sac
            std::vector<int> deg(W * H, 0), len(W * H, 0), tip(W * H, -1);
            std::vector<char> alive(W * H, 0);
            for (int k = 0; k < W * H; ++k) alive[k] = comp[k] == best;
            std::deque<int> q;
            for (int y = 1; y < H - 1; ++y) for (int x = 1; x < W - 1; ++x) { int k = y * W + x; if (!alive[k]) continue;
                for (int d = 0; d < 4; ++d) deg[k] += alive[(y + DY[d]) * W + x + DX[d]];
                if (deg[k] == 1) { q.push_back(k); tip[k] = k; len[k] = 1; } }
            std::map<int, int> chain;
            while (!q.empty()) { int k = q.front(); q.pop_front(); if (!alive[k]) continue; alive[k] = 0; chain[tip[k]] = std::max(chain[tip[k]], len[k]);
                int x = k % W, y = k / W;
                for (int d = 0; d < 4; ++d) { int n = (y + DY[d]) * W + x + DX[d]; if (!alive[n]) continue; if (--deg[n] == 1) { tip[n] = tip[k]; len[n] = len[k] + 1; q.push_back(n); } } }
            {   // pockets: walkable spots the trees close round on nearly every side
                std::vector<std::array<int, 3>> pk;
                for (int y = 8; y < H - 8; ++y) for (int x = 8; x < W - 8; ++x) {
                    if (comp[y * W + x] != best) continue;
                    int sc = 0;
                    for (int r = 0; r < 16; ++r) { float a = r * 0.3927f, dx = std::cos(a), dy = std::sin(a);
                        for (int t = 2; t <= 6; ++t) if (classAt(x0 + x + int(std::lround(dx * t)), y0 + y + int(std::lround(dy * t))) != 0) { sc++; break; } }
                    if (sc >= 14) pk.push_back({sc, x0 + x, y0 + y});
                }
                std::sort(pk.begin(), pk.end(), [](auto& a, auto& b) { return a[0] > b[0]; });
                std::vector<std::array<int, 3>> kept;
                for (auto& p : pk) { bool near = false; for (auto& k : kept) near |= std::abs(k[1] - p[1]) < 12 && std::abs(k[2] - p[2]) < 12; if (!near) kept.push_back(p); }
                for (auto& k : kept) printf("pocket %d,%d score %d\n", k[1], k[2], k[0]);
            }
            for (auto& c : chain) if (c.second >= 10) {
                int x = c.first % W, y = c.first / W, trees = 0;
                for (int j = -4; j <= 4; ++j) for (int i = -4; i <= 4; ++i) trees += classAt(x0 + x + i, y0 + y + j) != 0;
                printf("end %d,%d length %d trees %d\n", x0 + x, y0 + y, c.second, trees);
            }
        }
        if (getenv("TOL_TYPES")) for (int t = 0; t < 71; ++t) printf("type %d 0x%02x %s hp %d anim %d colour %d flags 0x%x\n", t, t, nameOf(t).c_str(), gStatHp[gTypes[t].stat], gTypes[t].anim, gTypes[t].colour, gStatFlags[gTypes[t].stat]);
        if (getenv("TOL_NAMES")) { for (int i = 0; i < 28; ++i) printf("name %d %s\n", i, objectName(i));
            for (int t : {0x00, 0x08, 0x33, 0x2C, 0x15, 0x17, 0x1E, 0x24, 0x35, 0x22, 0x3B, 0x2B, 0x10, 0x36, 0x38}) { int h = gTypes[t].home; int x = h >= 0 && h < 118 ? gLocs[h].x / 8 : -1, y = h >= 0 && h < 118 ? gLocs[h].y / 8 : -1; printf("type 0x%02x %s at %d,%d town %s\n", t, nameOf(t).c_str(), x, y, x >= 0 && townOf(x, y, 4096) >= 0 ? thingName(41 + townOf(x, y, 4096)).c_str() : "-"); } }
        if (getenv("TOL_ZOOMTEST")) {   // zooming out as far as it goes: in the inn's town, then in the Dark Forest
            gInside = -1; gDungeon = false; gOtherDim = false; gBoundOn = false;
            gPlayer.x = 700 * 8; gPlayer.y = 640 * 8; gView = 1; for (int i = 0; i < 40; ++i) zoomBy(0.8f);
            printf("zoomtest: open country %.3f (forest %d)\n", gView, (int)inForest());
            for (auto [nm, x, y] : {std::tuple{"Eralan", 659, 588}, {"Eralan inn", 690, 610}, {"Treela", 1367, 667}, {"Rhyder", 1205, 154}, {"Hampton", 1505, 895}, {"dark forest", 400, 300}, {"dark forest 2", 500, 380}, {"enchanted", 1100, 600}, {"enchanted pool", 951, 587}})
                printf("zoomtest: share at %s %.2f\n", nm, forestShare(x, y));
            gPlayer.x = 400 * 8; gPlayer.y = 300 * 8; for (int i = 0; i < 40; ++i) zoomBy(0.8f);
            printf("zoomtest: dark forest %.3f (forest %d, share %.2f, inside %d dungeon %d other %d bound %d)\n", gView, (int)inForest(), forestShare(400, 300), gInside, (int)gDungeon, (int)gOtherDim, (int)gBoundOn);
        }
        if (getenv("TOL_FORESTMAP")) {   // where you cannot zoom out: '#' forest, '.' trees but not enough, every 16 cells
            gInside = -1; gDungeon = false; gOtherDim = false; gBoundOn = false;
            for (int y = 0; y < 1024; y += 16) { for (int x = 0; x < 2048; x += 16) { float f = forestShare(x, y); printf("%c", f > 0.25f ? '#' : f > 0.12f ? '.' : ' '); } printf("|%d\n", y); }
        }
        if (getenv("TOL_FORESTS")) {   // the Enchanted Forest's tree cells; where else they grow thick
            gInside = -1; gDungeon = false;
            std::map<int, int> trees;
            for (int y = 450; y < 700; ++y) for (int x = 950; x < 1350; ++x) if (classAt(x, y) == 1 && cellAt(x, y) != gSeaCell && !(cellAt(x, y) >= 160 && cellAt(x, y) < 192)) trees[cellAt(x, y)]++;
            std::vector<std::pair<int, int>> tv; for (auto& t : trees) tv.push_back({t.second, t.first});
            std::sort(tv.rbegin(), tv.rend()); std::set<int> tset;
            for (int i = 0; i < (int)tv.size() && i < 60; ++i) tset.insert(tv[i].second);
            printf("tree cells: %zu kinds, top %d %d\n", tv.size(), tv[0].second, tv[0].first);
            for (int by = 0; by < 2048 / 32; ++by) { for (int bx = 0; bx < 2048 / 32; ++bx) {
                int n = 0; for (int y = 0; y < 32; y += 2) for (int x = 0; x < 32; x += 2) n += tset.count(cellAt(bx * 32 + x, by * 32 + y));
                printf("%c", n > 120 ? '#' : n > 60 ? '+' : n > 20 ? '.' : ' '); } printf("|%d\n", by * 32); }
        }
        if (getenv("TOL_DASHSHOT")) {   // a picture of the charge: dust behind, a creature seeing stars
            gInside = -1; gFloor = 0; gPlayer.x = 1250 * 8 + 4; gPlayer.y = 385 * 8 + 4; gSector = -1; gPlayer.dir = 1;
            gBootsMagic = true; gPlayer.objects.push_back(6); setHolder(6, HOLDER_YOU); setQuestFlags(questFlags() | 0x20);
            for (auto& a : gAct) a.used = false;
            int s = freeSlot(); Actor o; o.used = true; o.random = true; o.type = tab("rolltype", 0, 50); o.anim = gTypes[o.type].anim; o.hp = 60; o.mode = 1;
            o.x = gPlayer.x - 60; o.y = gPlayer.y - 14; o.ax = o.x; o.ay = o.y; o.stun = 3; gAct[s] = o;
            for (int i = 0; i < 60; ++i) { dashUpdate(1 / 60.f * gGameSpeed, 1 / 60.f, true); forestFrame(1 / 60.f * 0.3f); gWorldAnim += 1; }
            gAct[s].stun = 3;
            printf("dashshot: actor used %d at %d,%d anim %d, you at %d,%d, dust %zu, dash %d\n", (int)gAct[s].used, gAct[s].x, gAct[s].y, gAct[s].anim, gPlayer.x, gPlayer.y, gDust_.size(), gDash);
        }
        if (getenv("TOL_WAKEALL")) for (int w = 0; w < 8; ++w) {   // every spot the pool's sleep can leave you: can you walk out?
            gInside = -1; gDungeon = false;
            int bx = WAKE[w][0], by = WAKE[w][1], fit = heroFits(bx, by);
            std::vector<char> seen(401 * 401, 0); std::vector<int> q{200 * 401 + 200}; seen[q[0]] = 1; int far = 0;
            for (size_t k = 0; k < q.size() && !far; ++k) { int x = q[k] % 401, y = q[k] / 401;
                if (std::abs(x - 200) > 150 || std::abs(y - 200) > 150) far = 1;
                for (int d = 0; d < 4; ++d) { int nx = x + DX[d], ny = y + DY[d]; if (nx < 1 || ny < 1 || nx > 399 || ny > 399) continue; int qq = ny * 401 + nx; if (!seen[qq] && heroFits(bx + nx - 200, by + ny - 200)) { seen[qq] = 1; q.push_back(qq); } } }
            printf("wake %d,%d fits %d, walks 150 cells away %d (%zu cells reached)\n", bx, by, fit, far, q.size());
        }
        if (getenv("TOL_FOREST")) {   // the Enchanted Forest's three encounters, and the mended boots' charge
            auto line = [&]() { std::string t; for (auto& l : gScroll) t += l + " "; gScroll.clear(); return t; };
            auto at = [&](int x, int y) { gInside = -1; gFloor = 0; gDungeon = false; gPlayer.x = x * 8 + 4; gPlayer.y = y * 8 + 4; gSector = -1; };
            gInvincible = true;
            // The brownie
            at(BROWNIE_X, BROWNIE_Y + 20); for (int i = 0; i < 3; ++i) gameTick();
            printf("brownie: seen from afar %d;", (int)gBrownieHere);
            at(BROWNIE_X, BROWNIE_Y + 4); gameTick(); printf(" up close %d;", (int)gBrownieHere);
            gPlayer.objects.push_back(6); setHolder(6, HOLDER_YOU); dropHeld(6);
            gameTick(); printf(" boots left, you near: %d;", gBrownie);
            at(BROWNIE_X, BROWNIE_Y + 20); gameTick(); printf(" you walk off: %d (%s)\n", gBrownie, line().c_str());
            forestHour(8); printf("  after 8 hours %d;", gBrownie); forestHour(8);
            printf(" after a day %d, boots on the ground %d\n", gBrownie, (int)std::count_if(gGround.begin(), gGround.end(), [](const GroundObject& o) { return o.id == 6; }));
            at(BROWNIE_X, BROWNIE_Y + 1); gameTick(); line(); doPickUp(); printf("  picked up: holding %d, mended %d: %s\n", (int)heldObject(6), (int)gBootsMagic, line().c_str());
            printf("  examine: %s\n", examineText(6).c_str());
            // The charge: in the open south of Eralan, facing east
            useItem(6); line(); printf("charge: boots on %d, allowed %d\n", (int)bootsOn(), (int)dashAllowed());
            at(1250, 385); gGhost = false; gPlayer.dir = 1; for (auto& a : gAct) a.used = false;
            gForceHold = true; float T = 1 / 60.f; int x0 = gPlayer.x;
            for (int i = 0; i < 30; ++i) dashUpdate(T * gGameSpeed, T, true);
            printf("  after 0.5 s held: state %d, moved %d px, dust %zu\n", gDash, gPlayer.x - x0, gDust_.size());
            for (int i = 0; i < 6; ++i) dashUpdate(T * gGameSpeed, T, true);
            x0 = gPlayer.x; for (int i = 0; i < 60; ++i) { int bx = gPlayer.x, by = gPlayer.y; dashUpdate(T * gGameSpeed, T, true); if (getenv("TOL_DASHDBG")) printf("   f%d x %d (+%d) y %d (%+d) state %d sub %.2f\n", i, gPlayer.x, gPlayer.x - bx, gPlayer.y, gPlayer.y - by, gDash, gDashSub); }
            printf("  charging: state %d, %d px in a second (boots alone: %.0f)\n", gDash, gPlayer.x - x0, 8 * 18.2065f * bootsBoost() * gGameSpeed);
            x0 = gPlayer.x; int n = 0; while (gDash && n < 600) { dashUpdate(T * gGameSpeed, T, false); n++; }
            printf("  let go: skid %d px (%.1f cells) in %.2f s\n", gPlayer.x - x0, (gPlayer.x - x0) / 8.f, n * T);
            // into an orc
            int s = freeSlot(); Actor o; o.used = true; o.random = true; o.type = tab("rolltype", 0, 50); o.anim = gTypes[o.type].anim; o.hp = 60; o.mode = 1;
            o.x = gPlayer.x + 80 - 12; o.y = gPlayer.y - 12; o.ax = o.x; o.ay = o.y; o.building = -1; gAct[s] = o;
            for (int i = 0; i < 36; ++i) dashUpdate(T * gGameSpeed, T, true);
            x0 = gPlayer.x; for (int i = 0; i < 90 && gDash; ++i) dashUpdate(T * gGameSpeed, T, true);
            printf("  into %s: stunned %.1f s, hp %d, state %d, bounced %d px\n", nameOf(o.type).c_str(), gAct[s].stun, gAct[s].hp, gDash, gPlayer.x - x0);
            gAct[s].used = false;
            for (int i = 0; i < 36; ++i) dashUpdate(T * gGameSpeed, T, false);
            gForceHold = false;
            gInside = 0; printf("  indoors allowed %d\n", (int)dashAllowed()); gInside = -1;
            // The pool
            at(POOL_X + 3, POOL_Y);
            printf("pool: near %d, cells %d %d\n", (int)nearPool(), classAt(POOL_X, POOL_Y), classAt(POOL_X + 3, POOL_Y));
            for (int r : {0, 10, 30, 55, 70, 80, 85, 90, 97}) {
                gPlayer.gold = 100; gPoolForce = r; srand(r);
                choosePool(1); printf("  roll %d: gold %d, %s\n", r, gPlayer.gold, line().c_str());
                if (gPoolSleep) {
                    float t = 0; while (gNight >= 0 && t < 10) { updateNight(0.05f); t += 0.05f; }
                    int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3;
                    std::vector<char> seen(401 * 401, 0); std::vector<int> q{200 * 401 + 200}; seen[q[0]] = 1; int far = 0;
                    for (size_t k = 0; k < q.size() && !far; ++k) { int x = q[k] % 401, y = q[k] / 401;
                        if (std::abs(x - 200) > 150 || std::abs(y - 200) > 150) far = 1;
                        for (int d = 0; d < 4; ++d) { int nx = x + DX[d], ny = y + DY[d]; if (nx < 1 || ny < 1 || nx > 399 || ny > 399) continue; int qq = ny * 401 + nx; if (!seen[qq] && heroFits(cx + nx - 200, cy + ny - 200)) { seen[qq] = 1; q.push_back(qq); } } }
                    printf("    woke at %d,%d hour %d fits %d, walks 150 cells away %d: %s\n", cx, cy, gHour, (int)heroFits(cx, cy), far, line().c_str());
                }
            }
            printf("  might %.0f ward %.0f haste %.0f unseen %d\n", gMight, gWard, gHaste, gInvisible);
            printf("  a dozen past visions:\n"); for (int i = 0; i < 3; ++i) { gPoolForce = 70; choosePool(1); printf("   - %s\n", line().c_str()); }
            gPoolForce = -1;
            // The unicorn
            at(UNI_X, UNI_Y + 30); gameTick(); printf("unicorn: from afar %d;", gUniState);
            at(UNI_X - 6, UNI_Y); gameTick(); printf(" close %d;", gUniState);
            for (int i = 0; i < 80; ++i) forestFrame(1 / 60.f); printf(" a moment later %d;", gUniState);
            at(UNI_X, UNI_Y + 50); gameTick(); printf(" you walk off %d;", gUniState); forestHour(2); gameTick(); printf(" two hours on %d\n", gUniState);
        }
        if (getenv("TOL_PROPLIST")) { for (auto& b : gBuildings) printf("bld %d at %d,%d\n", b.type, b.x, b.y); for (auto& p : gProps) printf("prop %d var %d at %d,%d %dx%d\n", p.kind, p.var, p.x, p.y, p.w, p.h); return 0; }
        if (getenv("TOL_POICHECK")) {   // points of interest: is everything there, and can you reach it?
            printf("props %d npcs %d spots %d foes %d loot %d doors %d labels %d\n", (int)gProps.size(), (int)gNpcs.size(), (int)gSpots.size(), (int)gFoes.size(), (int)gLoot.size(), (int)gPoiDoors.size(), (int)gLabels.size());
            std::set<long> seen;
            auto key = [](int x, int y) { return (long)y * 4096 + x; };
            auto bfs = [&](int sx, int sy, int R) {
                std::deque<std::pair<int, int>> q; q.push_back({sx, sy}); seen.insert(key(sx, sy));
                while (!q.empty()) { auto [x, y] = q.front(); q.pop_front();
                    for (int d = 0; d < 4; ++d) { int nx = x + DX[d], ny = y + DY[d];
                        if (std::abs(nx - sx) > R || std::abs(ny - sy) > R || seen.count(key(nx, ny)) || !heroFits(nx, ny)) continue;
                        seen.insert(key(nx, ny)); q.push_back({nx, ny}); } }
            };
            gInside = -1; gDungeon = false;
            for (int n = 1; n <= 32; ++n) {
                int bx = -1, by = -1;
                for (int r = 0; r < 20 && bx < 0; ++r) for (int j = -r; j <= r && bx < 0; ++j) for (int i = -r; i <= r && bx < 0; ++i)
                    if (std::max(std::abs(i), std::abs(j)) == r && heroFits(PIN[n][0] + i, PIN[n][1] + j)) { bx = PIN[n][0] + i; by = PIN[n][1] + j; }
                if (bx < 0) { printf("POI-%d: nowhere to stand near the pin\n", n); continue; }
                bfs(bx, by, 60);
            }
            for (auto& d : gDoors) {   // arrivals inside
                if (poiLabelId(d.cx, d.cy) < 0) continue;
                static const int off[10][2] = {{0, 3}, {0, -3}, {3, 0}, {-3, 0}, {0, 4}, {0, 5}, {0, -5}, {5, 0}, {-5, 0}, {0, 6}};   // (as doorTick)
                bool fit = false;
                for (auto& o : off) if (heroFits(d.cx + o[0], d.cy + o[1])) { bfs(d.cx + o[0], d.cy + o[1], 90); fit = true; break; }
                if (!fit) printf("arrival by door %s %d,%d is cramped\n", d.name.c_str(), d.cx, d.cy);
            }
            auto near = [&](int cx, int cy, int r) { for (int j = -r; j <= r; ++j) for (int i = -r; i <= r; ++i) if (seen.count(key(cx + i, cy + j))) return true; return false; };
            int bad = 0;
            for (auto& sp : gSpots) if (!near(sp.cx, sp.cy, sp.r)) { printf("spot %d (%s) at %d,%d unreachable\n", sp.id, sp.label.c_str(), sp.cx, sp.cy); bad++; }
            for (auto& d : gDoors) {
                if (d.name.find("Lair") != std::string::npos) continue;
                bool ok = false;
                for (int j = -2; j <= 1 && !ok; ++j) for (int i = -1; i <= 1 && !ok; ++i) ok = seen.count(key(d.cx + i, d.cy + j)) > 0;
                if (!ok) { printf("door %s at %d,%d unreachable\n", d.name.c_str(), d.cx, d.cy); bad++; }
            }
            for (size_t i = 0; i < gFoes.size(); ++i) if (!near(gFoes[i].cx, gFoes[i].cy, 3)) { printf("foe %d (type %d) at %d,%d unreachable/in rock\n", (int)i, gFoes[i].type, gFoes[i].cx, gFoes[i].cy); bad++; }
            for (auto& l : gLoot) if (!near(l.cx, l.cy, 2)) { printf("loot %d at %d,%d unreachable\n", l.id, l.cx, l.cy); bad++; }
            for (int k = 0; k < 5; ++k) printf("trap %d at %d,%d\n", k, gTrapX[k], gTrapY[k]);
            if (getenv("TOL_POIPROPS")) for (auto& p : gProps) { int bn = 1, bd = 1 << 30; for (int n = 1; n <= 32; ++n) { int d = std::abs(PIN[n][0] - p.x) + std::abs(PIN[n][1] - p.y); if (d < bd) { bd = d; bn = n; } } printf("prop kind %d at %d,%d (POI-%d, %+d,%+d)\n", p.kind, p.x, p.y, bn, p.x - PIN[bn][0], p.y - PIN[bn][1]); }
            for (auto& p : gProps) if (p.kind == PR_DOORS || p.kind == PR_CAVE || p.kind == PR_TOWER || p.kind == PR_LIGHTHOUSE || p.kind == PR_SHIP || p.kind == PR_WHARF) printf("prop %d at %d,%d %dx%d\n", p.kind, p.x, p.y, p.w, p.h);
            for (auto& pd : gPoiDoors) printf("door %s %d,%d\n", pd.name.c_str(), pd.cx, pd.cy);
            printf("problems: %d\n", bad);
            // Through every door of the points of interest, both ways.
            auto where = [&]() { int k = poiLabelId(gPlayer.x >> 3, gPlayer.y >> 3); return k >= 0 ? gLabels[k].name : std::string("outside"); };
            for (auto& d : gPoiDoors) {
                gOnDoor = false; gNight = -1;
                bool inside = poiLabelId(d.cx, d.cy) >= 0 && gLabels[poiLabelId(d.cx, d.cy)].name == d.name;
                int ay = inside ? d.cy : (classAt(d.cx, d.cy + 1) == 0 ? d.cy + 1 : d.cy - 1);
                gPlayer.x = d.cx * 8 + 4; gPlayer.y = ay * 8 + 4;
                std::string from = where();
                doorTick();
                printf("  %-12s %4d,%-4d (%s) -> %4d,%-4d %s%s\n", d.name.c_str(), d.cx, d.cy, from.c_str(), gPlayer.x >> 3, gPlayer.y >> 3, where().c_str(), heroFits(gPlayer.x >> 3, gPlayer.y >> 3) ? "" : "  (CRAMPED)");
            }
            return 0;
        }
        if (getenv("TOL_POIPLAY")) {   // points of interest, played through
            finishCreate(); gModernUI = true; gState = ST_PLAY; gInside = -1; gFloor = 0;
            auto at = [](int x, int y) { gPlayer.x = x * 8 + 4; gPlayer.y = y * 8 + 4; gInside = -1; gDungeon = false; gSector = -1; };
            auto line = []() { std::string a; for (auto& l : gScroll) a += l + " "; return a.substr(0, 150); };
            auto spotAt = [&](int id) { for (auto& s : gSpots) if (s.id == id) { at(s.cx, s.cy); return true; } return false; };
            auto ticks = [](int n) { for (int i = 0; i < n; ++i) { gameTick(); } };
            gInvincible = false; gPlayer.hp = 192;
            // The river fisherman: today, tomorrow.
            spotAt(S_FISH21); printf("fisher21 near spot %d: %s\n", poiSpotHere() >= 0, line().c_str()); poiAct(); printf("  %s\n", line().c_str());
            poiHour(16); poiAct(); printf("  a day on: fish in bag %d: %s\n", heldObject(FISH), line().c_str());
            gPlayer.hp = 150; useItem(FISH); printf("  ate it: hp %d, still have %d\n", gPlayer.hp, heldObject(FISH));
            // The Gypsy.
            spotAt(S_GYPSY); poiAct(); printf("gypsy asks (%d choices): %s\n", (int)gChoices.size(), gPoiAsk.c_str());
            poiChoose(100); poiChoose(110); poiChoose(120); printf("  -> %s | %s\n", alignName().c_str(), line().c_str());
            poiAct(); printf("  again: %s\n", line().c_str());
            // The witch.
            spotAt(S_WITCH); poiAct(); printf("witch: choices %d\n", (int)gChoices.size()); poiChoose(200); printf("  frog %.0f\n", gFrog);
            gPlayer.cool = 0; fight(); printf("  fight as a frog: %s\n", line().c_str());
            for (int i = 0; i < 25; ++i) poiFrame(1); printf("  after 25 s: frog %.0f: %s\n", gFrog, line().c_str());
            // The bow, the fletcher, arrows.
            spotAt(S_FLETCHER); poiAct(); printf("fletcher, no bow: %s\n", line().c_str());
            for (size_t i = 0; i < gGround.size(); ++i) if (gGround[i].id == BOW) { at(gGround[i].x, gGround[i].y); break; }
            doPickUp(); printf("bow: held %d arrows %d: %s\n", heldObject(BOW), gArrows, line().c_str());
            spotAt(S_FLETCHER); gPlayer.gold = 50; poiAct(); poiChoose(300); printf("  bought: arrows %d gold %d\n", gArrows, gPlayer.gold);
            {   at(1250, 385); gPlayer.dir = 1;   // shoot an orc
                for (auto& a : gAct) a.used = false;
                Actor o; o.used = o.random = true; o.type = 50; o.anim = 7; o.hp = 32; o.mode = 2; o.x = gPlayer.x - 12 + 64; o.y = gPlayer.y - 12; o.ax = o.x; o.ay = o.y; gAct[0] = o;
                int a0 = gArrows; gPlayer.cool = 0; bool shot = throwWeapon(); for (int i = 0; i < 20; ++i) updateThrown();
                printf("  arrow loosed %d: arrows %d -> %d, orc hp 32 -> %d, arrows on the ground %d\n", shot, a0, gArrows, gAct[0].hp, (int)std::count_if(gGround.begin(), gGround.end(), [](const GroundObject& g) { return g.id == ARROW_FLY; }));
                gAct[0].used = false; }
            // A bear trap.
            at(gTrapX[0], gTrapY[0]); int hp = gPlayer.hp; gPV[V_TRAPS] = 0; trapsTick();
            int x0 = gPlayer.x; bool moved = tryMovePixel(1);
            printf("trap: hp %d -> %d, held %.0f s, can move %d (x %d -> %d): %s\n", hp, gPlayer.hp, gTrapHold, moved, x0, gPlayer.x, line().c_str());
            for (int i = 0; i < 4; ++i) poiFrame(1); printf("  later: held %.0f, can move %d\n", gTrapHold, tryMovePixel(1));
            // The raven.
            at(gRavenX / 8, gRavenY / 8 + 5); ravenTick(); printf("raven: %s (state %d)\n", line().c_str(), gRavenState);
            // The wisp.
            gScroll.clear(); at(gWispX0, gWispY0 + 4); { int s0x = gWispCx, s0y = gWispCy; for (int i = 0; i < 400 && gWispOn; ++i) { poiFrame(0.1f); int dx = gWispCx - (gPlayer.x >> 3), dy = gWispCy - (gPlayer.y >> 3); if (std::abs(dx) + std::abs(dy) > 5) { gPlayer.x += (dx > 0) - (dx < 0); gPlayer.x += 0; at((gPlayer.x >> 3) + (dx > 0) - (dx < 0), (gPlayer.y >> 3) + (dy > 0) - (dy < 0)); } }
              int slimes = 0; for (auto& a : gAct) slimes += a.used && a.type == 63; printf("wisp: from %d,%d led to %d,%d in %d steps; out %d; slimes %d: %s\n", s0x, s0y, gWispCx, gWispCy, gWispSteps, !gWispOn, slimes, line().c_str()); }
            for (auto& a : gAct) a.used = false;
            // The bandits' talk.
            gScroll.clear(); at(gCampX, gCampY - 24); ticks(3); for (int i = 0; i < 12; ++i) { poiFrame(1); }
            { int b = 0; for (auto& a : gAct) b += a.used && a.poi > 0; printf("bandit camp: bandits about %d, lines heard %d: %s\n", b, gPV[V_CHAT], line().c_str()); }
            for (auto& a : gAct) a.used = false;
            // The haunted graveyard and the Pale Knight.
            at(PIN[19][0], PIN[19][1] - 8); ticks(3);
            { int n = 0; Actor* pk = nullptr; for (auto& a : gAct) if (a.used && a.poi > 0) { n++; if (gFoes[a.poi - 1].kind == FK_PALE) pk = &a; }
              printf("graveyard: undead %d, Pale Knight %s hp %d power %.1f\n", n, pk ? actorTitle(*pk).c_str() : "-", pk ? pk->hp : 0, pk ? pk->power : 0.f);
              if (pk) { killActor(*pk); ticks(1); bool scroll = false; for (auto& g : gGround) scroll |= g.id == WARP_SCROLL; printf("  slain: scroll dropped %d: %s\n", scroll, line().c_str()); } }
            for (auto& a : gAct) a.used = false;
            // The green dragon and the princess.
            { int ux, uy, dx, dy; towerStairs(4, ux, uy, dx, dy); at(ux + 2, uy + 4); gOnDoor = true; ticks(3);
              Actor* dr = nullptr; for (auto& a : gAct) if (a.used && a.type == 0x43) dr = &a;
              printf("tower top: dragon %s colour %d hp %d at %d,%d\n", dr ? actorTitle(*dr).c_str() : "none", dr ? dr->colour : -1, dr ? dr->hp : 0, dr ? dr->x / 8 : 0, dr ? dr->y / 8 : 0);
              if (dr) { killActor(*dr); ticks(1); printf("  slain: princess %d: %s\n", gPV[V_PRINCESS], line().c_str());
                at(gPrincessX, gPrincessY + 2); printf("  near her: spot %d\n", poiSpotHere() >= 0 ? gSpots[poiSpotHere()].id : -1); poiAct(); for (int i = 0; i < 3; ++i) poiFrame(0.5f); printf("  -> %s gone %d\n", line().c_str(), gPV[V_PRINCESS]); } }
            for (auto& a : gAct) a.used = false;
            // A sea monster, after the fisherman's warning.
            spotAt(S_FISH14); poiAct(); printf("fisher14: sea monsters on %d\n", gPV[V_SEAON]);
            { at(PIN[14][0] - 1, PIN[14][1]); int tries = 0; while (!poiSeaSpawn() && tries < 20000) tries++;
              Actor* sm = nullptr; for (auto& a : gAct) if (a.used && a.kind == 1) sm = &a;
              printf("  spawned after %d tries: %s hp %d at %d,%d (water there %d)\n", tries, sm ? actorTitle(*sm).c_str() : "none", sm ? sm->hp : 0, sm ? (sm->ax + 12) / 8 : 0, sm ? (sm->ay + 12) / 8 : 0, sm ? (int)isWater((sm->ax + 12) / 8, (sm->ay + 12) / 8) : 0);
              int hp0 = gPlayer.hp, shots = 0; size_t m0 = 0;
              for (int i = 0; i < 300 && sm; ++i) { m0 = gMissiles.size(); if (sm->used) seaUpdate(*sm); if (gMissiles.size() > m0) shots++; for (auto& m : gMissiles) { for (int k = 0; k < 2 && m.life > 0; ++k) { m.x += DX[m.dir] * 4; m.y += DY[m.dir] * 4; int c = classAt(m.x >> 3, m.y >> 3); int cell = cellAt(m.x >> 3, m.y >> 3); bool ow = m.kind == 1 && (cell == gSeaCell || (cell >= 160 && cell < 192)); if ((c == 1 || c == 2) && !ow) m.life = 0; else if (std::abs(m.x - gPlayer.x) < 8 && std::abs(m.y - gPlayer.y) < 8) { hurtPlayer(m.dmg > 0 ? m.dmg : 4 + rand() % 8); m.life = 0; } } m.life--; } gMissiles.erase(std::remove_if(gMissiles.begin(), gMissiles.end(), [](const Missile& m) { return m.life <= 0; }), gMissiles.end()); gTicks++; }
              printf("  300 ticks beside it: bolts %d, hp %d -> %d\n", shots, hp0, gPlayer.hp); }
            // The well, the shrine, the waymarker, the ruin, the epitaphs.
            gPlayer.hp = 100; spotAt(S_WAYSTONE); poiAct(); printf("waymarker: hp %d: %s\n", gPlayer.hp, line().c_str());
            spotAt(S_RUIN); gPlayer.gold = 0; poiAct(); printf("ruin: gold %d\n", gPlayer.gold);
            spotAt(S_EPITAPH + 2); poiAct(); printf("grave: %s\n", line().c_str());
            spotAt(S_SDOORS); poiAct(); printf("south doors: %s\n", line().c_str());
            // Saved and read back.
            std::string bak; if (FILE* f = fopen(slotPath(7).c_str(), "rb")) { fclose(f); printf("(slot 7 in use: not testing save)\n"); }
            else { int al = gPV[V_ALIGN], ar = gArrows; size_t sl = std::count(gFoeSlain.begin(), gFoeSlain.end(), 1); saveGame(7); gPV[V_ALIGN] = 0; gArrows = 0; loadGame(7);
                printf("save/load: alignment %d -> %d, arrows %d -> %d, slain %d -> %d\n", al, gPV[V_ALIGN], ar, gArrows, (int)sl, (int)std::count(gFoeSlain.begin(), gFoeSlain.end(), 1)); remove(slotPath(7).c_str()); }
            return 0;
        }
        if (getenv("TOL_COOPTEST")) {   // local co-op: join, walk, take, buy, fight, fall, split screen, drop out
            finishCreate(); gModernUI = true; gState = ST_PLAY;
            gPlayer.x = 640 * 8 + 4; gPlayer.y = 620 * 8 + 4; gInside = -1; gFloor = 0; gSector = -1;
            for (auto& a : gAct) a.used = false;
            auto ppm = [](const char* n) { FILE* f = fopen(n, "wb"); fprintf(f, "P6 %d %d 255\n", PW, PH); for (uint32_t c : gFb) { fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); } fclose(f); };
            auto line = []() { std::string a; for (auto& l : gScroll) a += l + " "; return a.substr(0, 110); };
            coopJoin(nullptr);
            printf("joined: %d players; P2 the %s at %d,%d (P1 the %s at %d,%d); P1 hears: %s\n", coopCount(), gSlot[1].player.klass.c_str(), gSlot[1].player.x / 8, gSlot[1].player.y / 8, gPlayer.klass.c_str(), gPlayer.x / 8, gPlayer.y / 8, line().c_str());
            activate(1); printf("  P2 hears: %s\n", line().c_str());
            int p1x = gSlot[0].player.x, x0 = gPlayer.x;
            gForceDir = 1; for (int i = 0; i < 20; ++i) modernMove(0.05f); gForceDir = -1;
            printf("  P2 walks: x %d -> %d; P1 stays %d\n", x0 / 8, gPlayer.x / 8, gSlot[0].player.x == p1x);
            for (auto& g : gGround) if (g.id == 20) { gPlayer.x = g.x * 8 + 4; gPlayer.y = g.y * 8 + 4; }
            int h20 = dsb(0x2D5E + 20); doPickUp(); printf("  P2 takes the dagger: held %d, P1's dagger holder unchanged %d\n", heldObject(20), dsb(0x2D5E + 20) == h20);
            dropObject(2, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor); doPickUp(); printf("  P2 and the Tablet: held %d: %s\n", heldObject(2), line().c_str());
            for (size_t i = 0; i < gGround.size(); ++i) if (gGround[i].id == 2 && gGround[i].building == gInside) { gGround.erase(gGround.begin() + i); break; }
            int ob = -1; for (int o = 0; o < 3; ++o) if ((dsb(0x1BAC + o) & 0x1F) == 6) ob = o;
            gPlayer.gold = 300; guestBuy(700 + ob); printf("  P2 buys boots: held %d gold %d\n", heldObject(6), gPlayer.gold);
            useItem(6); printf("  P2 boots on %d; ", bootsOn()); activate(0); printf("P1 boots on %d\n", bootsOn());
            // An orc beside P2, far from P1.
            activate(1); gPlayer.x = 700 * 8 + 4; gPlayer.y = 620 * 8 + 4; gPlayer.hp = 192; activate(0);
            { Actor o; o.used = o.random = true; o.type = 50; const CType& ct = gTypes[50]; o.anim = ct.anim; o.colour = ct.colour; o.hp = 32; o.mode = 1; o.x = 700 * 8 + 4 - 12 + 20; o.y = 620 * 8 + 4 - 12; o.ax = o.x; o.ay = o.y; gAct[0] = o; }
            if (!actorFree(gAct[0], gAct[0].x, gAct[0].y)) printf("  (orc spot crowded)\n");
            int hp1 = gPlayer.hp; gInvincible = false;
            for (int i = 0; i < 200; ++i) { gameTick(); gAct[0].used = true; if (gAct[0].anim >= 21) break; }
            printf("  orc by P2: P2 hp 192 -> %d, P1 hp %d -> %d\n", gSlot[1].player.hp, hp1, gPlayer.hp);
            gAct[0].used = false;
            activate(1); gPlayer.hp = 3; hurtPlayer(60); printf("  P2 falls: hp %d at %d,%d (P1 at %d,%d): %s\n", gPlayer.hp, gPlayer.x / 8, gPlayer.y / 8, gSlot[0].player.x / 8, gSlot[0].player.y / 8, line().c_str()); activate(0);
            // A third player; the split screens.
            coopJoin(nullptr);
            printf("joined: %d players; P3 the %s\n", coopCount(), gSlot[2].player.klass.c_str());
            activate(2); openMenu(0); activate(0);
            renderSplit(); ppm("coop3.ppm");
            activate(2); gMenuSel = 3; modernMenuKey(SDLK_RETURN); printf("P3 drops out: %d players; P1 hears: %s\n", coopCount(), line().c_str());
            renderSplit(); ppm("coop2.ppm");
            coopReset(); printf("reset: %d\n", coopCount());
            return 0;
        }
        if (getenv("TOL_CLICKTEST")) {   // the mouse in the menus: point, click, right-click
            auto ev = [](Uint32 t, int x, int y, int b) { SDL_Event e{}; e.type = t;
                if (t == SDL_MOUSEMOTION) { e.motion.x = x; e.motion.y = y; } else { e.button.x = x; e.button.y = y; e.button.button = (Uint8)b; }
                render(); mouseEvent(e); };
            auto hover = [&](int x, int y) { ev(SDL_MOUSEMOTION, x, y, 0); };
            auto click = [&](int x, int y, int b = SDL_BUTTON_LEFT) { ev(SDL_MOUSEBUTTONDOWN, x, y, b); };
            static const char* NM[] = {"DEBUG","EDITOR","ENDING","CREDITS","SLOTS","OPTIONS","TITLE","STORY","CREATE","PLAY","TOWN","INV","MAP","DEAD","SETTINGS"};
            // The title: point at Credits, click it.
            gState = ST_TITLE; gTitleT = 100; gSel = 0;
            hover(PW / 2, (MENU_Y0 + 3 * MENU_STEP + 4) * RS); printf("title: pointing at row 3 selects %d;", gSel);
            click(PW / 2, (MENU_Y0 + 3 * MENU_STEP + 4) * RS); printf(" click -> %s\n", NM[gState]);
            // The pause menu (modern).
            finishCreate(); gModernUI = true; gState = ST_PLAY;
            click(600, 400, SDL_BUTTON_RIGHT); printf("right-click in play -> %s level %d\n", NM[gState], gMenuLevel);
            int mx = PW / 2 - 300, my = 120;
            for (int i = 0; i < MENU_N; ++i) { hover(PW / 2, my + 92 + i * 40); printf("  point at %s -> sel %d\n", MENU_ITEMS[i], gMenuSel); }
            click(PW / 2, my + 92 + 1 * 40); printf("click Bag -> level %d\n", gMenuLevel);
            if (gPlayer.objects.empty()) gPlayer.objects.push_back(6);
            int n = (int)bagItems().size();
            hover(mx, my + 100 + (n - 1) * 34); printf("  point at the last item -> bag sel %d of %d\n", gBagSel, n);
            click(mx, my + 100); printf("  click the first item -> level %d, item %d\n", gMenuLevel, gBagSel);
            int ay = my + 90 + 8 + 14 + 1 * 34;   // its second action, Examine
            hover(mx + 300, ay); printf("  point at action 1 -> %d\n", gItemSel);
            click(mx + 300, ay); printf("  click Examine -> %s, says '%s'\n", NM[gState], gScroll.empty() ? "" : gScroll[0].c_str());
            openMenu(0); click(PW / 2, my + 92 + 3 * 40); printf("menu Settings -> %s\n", NM[gState]);
            int v0 = gMusicVol, rowY = 70 + 96 + 3 * 44 + 10, vw = textFineWidth("< ########## >");
            click(160 + 460 + vw - 10, rowY); click(160 + 460 + vw - 10, rowY); int up = gMusicVol;
            click(160 + 465, rowY); click(160 + 465, rowY); printf("  volume %d: right arrow twice -> %d, left twice -> %d (sel %d)\n", v0, up, gMusicVol, gSetSel);
            click(400, 70 + 96 + 0 * 44 + 10); printf("  click Interface -> list open %d;", gDropOpen);
            click(80, 780); printf(" click off it -> %d\n", gDropOpen);
            click(400, 70 + 96 + 7 * 44 + 10); printf("  click Back -> %s\n", NM[gState]);
            openMenu(0); click(PW / 2, my + 92 + 1 * 40); click(5, 5, SDL_BUTTON_RIGHT); printf("bag, right-click -> level %d;", gMenuLevel);
            click(5, 5, SDL_BUTTON_RIGHT); printf(" again -> %s\n", NM[gState]);
            openMenu(0); click(PW / 2, my + 92); printf("click Resume -> %s\n", NM[gState]);
            // Choices: the original's options on the scroll, in the classic interface.
            gModernUI = false; doOptions(); int nc = (int)gChoices.size();
            for (int i = 0; i < nc; ++i) if (gChoices[i].second == 13) {
                hover((SCROLL_X + 20) * RS, (SCROLL_Y + i * 10 + 3) * RS); printf("classic options: point at '%s' -> sel %d;", gChoices[i].first.c_str(), gChoiceSel);
                click((SCROLL_X + 20) * RS, (SCROLL_Y + i * 10 + 3) * RS); printf(" click -> paused %d;", gPaused);
                click(600, 300); printf(" click -> paused %d\n", gPaused);
            }
            gModernUI = true; gState = ST_PLAY; gChoices = {{"Yes", 4}, {"No", 5}}; gChoiceSel = 0; gChoiceFor = -5;
            hover(400, PH - (24 + 60) - 12 + 30 + 6); printf("modern choice box: point at No -> %d\n", gChoiceSel);
            gChoices.clear();
            // The tavern: point at the Barbarian.
            gState = ST_STORY; gStoryPage = 7; gSel = 0; hover((104 + 56 * 2 + 20) * RS, 60 * RS); printf("tavern: point at the third -> %d\n", gSel);
            gState = ST_PLAY;
            return 0;
        }
        if (const char* pf = getenv("TOL_POITEST")) {   // points of interest: new, typed, saved, read back, edited, deleted (into a scratch file)
            std::string keep = gEdPath; gEdPath = pf;
            auto typed = [](const char* t) { editorText(t); };
            gEdTool = 6; edPoiAt(1100, 600); typed("Cave entrance into the hill"); editorKey(SDLK_RETURN);
            edPoiAt(1300, 650); typed("An encounter: a hermit"); editorKey(SDLK_RETURN);
            edPoiAt(1101, 600); printf("click near the first: editing %d, id %s, note '%s'\n", gPoiIdx, gPoiId.c_str(), gPoiTyped.c_str());
            for (int i = 0; i < 4; ++i) editorKey(SDLK_BACKSPACE); typed("hillside"); editorKey(SDLK_RETURN);
            edPoiAt(1500, 500); typed("not wanted"); editorKey(SDLK_ESCAPE);
            printf("after cancel: %zu points\n", gPois.size());
            saveEdits(); setenv("TOL_EDITS", pf, 1); loadEdits(); unsetenv("TOL_EDITS");
            for (auto& p : gPois) printf("read back: %s at %d,%d '%s'\n", p.id.c_str(), p.cx, p.cy, p.text.c_str());
            edPoiAt(1300, 650); edPoiDelete(); printf("after delete: %zu points; next new id %s\n", gPois.size(), edNewPoiId().c_str());
            gEdPath = keep; loadEdits();
        }
        if (getenv("TOL_GROUNDALL")) for (auto& o : gGround) printf("thing %d (%s) at %d,%d building %d floor %d\n", o.id, std::string(objectName(o.id)).c_str(), o.x, o.y, o.building, o.floor);
        if (getenv("TOL_AXE")) {   // the axe dropped where it can't be fetched: back in 30 seconds of play
            gPlayer.objects.push_back(21); setHolder(21, HOLDER_YOU); dropHeld(21);
            printf("dropped: held %d holder 0x%x\n", (int)heldObject(21), holderOf(21));
            for (int i = 0; i < 29 * 50; ++i) axeTick(0.02f);
            printf("after 29 s: held %d\n", (int)heldObject(21));
            for (int i = 0; i < 1 * 50 + 1; ++i) axeTick(0.02f);
            printf("after 30 s: held %d, on the ground %d, %s\n", (int)heldObject(21), (int)std::count_if(gGround.begin(), gGround.end(), [](const GroundObject& o) { return o.id == 21; }), gScroll.empty() ? "" : gScroll[0].c_str());
        }
        if (getenv("TOL_TOWER")) {   // the tower: in by its door, up its stairs into Irial's realm, and back by the stairs there
            gInside = -1; gFloor = 0; gPlayer.x = 1124 * 8 + 4; gPlayer.y = 344 * 8 + 4; gSector = -1;
            auto walk = [&](int d, int n) { for (int i = 0; i < n; ++i) { gForceDir = d; if (gModern) modernMove(TICK); gameTick(); } gForceDir = -1; if (gModern) modernMove(TICK);
                printf("  dir %d: at %d,%d inside %d floor %d realm %d\n", d, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor, (int)gOtherDim); };
            walk(3, 12); walk(0, 3); walk(3, 3); walk(0, 12);
            printf("  says: %s\n", gScroll.empty() ? "" : gScroll[0].c_str());
            for (int i = 0; i < 10; ++i) gameTick();
            for (auto& a : gAct) if (a.used && a.type == 0x10) printf("  Irial is here, at %d,%d\n", a.x >> 3, a.y >> 3);
            if (getenv("TOL_TOWERBACK")) { walk(2, 7); walk(1, 10); walk(2, 10); }
        }
        if (const char* bc = getenv("TOL_BCELLS")) {   // a building's cell classes, floor by floor
            int b = atoi(bc); const Building& B = gBuildings[b]; const BuildingType& t = BTYPES[B.type];
            for (int f = 0; f < t.levels; ++f) {
                gInside = b; gFloor = f; printf("building %d type %d floor %d at %d,%d\n", b, B.type, f, B.x, B.y);
                for (int y = B.y; y < B.y + t.h * 4; ++y) { for (int x = B.x; x < B.x + t.w * 4; ++x) printf("%d", classAt(x, y)); printf("  %d\n", y); }
            }
        }
        if (getenv("TOL_LEVERCELLS")) {   // the tavern cellar's cells of class 2 (the lever) and stairs
            gInside = 36; gFloor = 2;
            const Building& b = gBuildings[36]; const BuildingType& t = BTYPES[b.type];
            for (int y = b.y; y < b.y + t.h * 4; ++y) { for (int x = b.x; x < b.x + t.w * 4; ++x) printf("%d", classAt(x, y)); printf("  %d\n", y); }
            printf("x from %d\n", b.x);
        }
        if (getenv("TOL_DTILES")) { for (int r = 0; r < 4; ++r) { for (int t = 44; t <= 70; ++t) { printf(" "); for (int i = 0; i < 4; ++i) printf("%c", cellClass(gT4[t * 16 + r * 4 + i]) ? 0x23 : 0x2e); } printf("\n"); } }
        if (const char* fc = getenv("TOL_FINDCELL")) {   // "x,y": every 4x4 block holding that cell's id, clustered
            int fx, fy; sscanf(fc, "%d,%d", &fx, &fy); int id = mapCell(fx, fy);
            printf("cell id %d\n", id);
            std::vector<std::pair<int,int>> hits;
            for (int y = 0; y < 2048; y += 1) for (int x = 0; x < 2048; ++x) if (mapCell(x, y) == id) hits.push_back({x, y});
            std::vector<int> lab(hits.size(), -1); int n = 0;
            for (size_t i = 0; i < hits.size(); ++i) { if (lab[i] >= 0) continue; lab[i] = n; std::vector<size_t> st{i};
                while (!st.empty()) { size_t k = st.back(); st.pop_back(); for (size_t m = 0; m < hits.size(); ++m) if (lab[m] < 0 && std::abs(hits[m].first - hits[k].first) <= 3 && std::abs(hits[m].second - hits[k].second) <= 3) { lab[m] = n; st.push_back(m); } }
                ++n; }
            for (int c = 0; c < n; ++c) { int x0 = 9999, y0 = 9999, x1 = -1, y1 = -1, cnt = 0; for (size_t i = 0; i < hits.size(); ++i) if (lab[i] == c) { x0 = std::min(x0, hits[i].first); y0 = std::min(y0, hits[i].second); x1 = std::max(x1, hits[i].first); y1 = std::max(y1, hits[i].second); ++cnt; }
                printf("cluster %d: %d,%d - %d,%d (%d cells)\n", c, x0, y0, x1, y1, cnt); }
            return 0;
        }
        if (const char* ft = getenv("TOL_FINDT4")) {   // where a TILE4 is used: in the world's blocks and the buildings' levels
            int want = atoi(ft), shown = 0;
            for (int i = 0; i < (int)gBuildings.size(); ++i) { const Building& b = gBuildings[i]; if (!b.valid) continue; const BuildingType& t = BTYPES[b.type];
                for (int l = 0; l < t.levels; ++l) for (int ty = 0; ty < t.h; ++ty) for (int tx = 0; tx < t.w; ++tx)
                    if (207 + gBld[t.off + l * t.w * t.h + ty * t.w + tx] == want) printf("building %d type %d level %d cell %d,%d\n", i, b.type, l, b.x + tx * 4, b.y + ty * 4); }
            for (int by = 0; by < 512 && shown < 20; ++by) for (int bx = 0; bx < 512 && shown < 20; ++bx) if (blockTile(bx, by) == want) { printf("world cell %d,%d\n", bx * 4, by * 4); ++shown; }
            return 0;
        }
        if (getenv("TOL_STAIRT4")) {   // every TILE4 with stairs (class 3 up, 4 down) in it: stairt4.ppm, one tile per 40 px, 16 to a row
            std::vector<int> ts;
            for (int t = 0; t < (int)gT4.size() / 16; ++t) { bool st = false; for (int k = 0; k < 16; ++k) { int c = cellClass(gT4[t * 16 + k]); st |= c == 3 || c == 4; } if (st) ts.push_back(t); }
            int n = (int)ts.size(), IW = 16 * 40, IH = ((n + 15) / 16) * 40;
            std::vector<uint32_t> im((size_t)IW * IH, 0xFF303030);
            for (int q = 0; q < n; ++q) {
                printf("t4 %d:", ts[q]); for (int k = 0; k < 16; ++k) printf("%d", cellClass(gT4[ts[q] * 16 + k])); printf("\n");
                for (int k = 0; k < 16; ++k) { int c = gT4[ts[q] * 16 + k];
                    for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) { uint32_t px = gCellImg && c >= 0 && c < 640 ? gCellImg->px[((c / 40) * 8 + j) * gCellImg->w + (c % 40) * 8 + i] : 0;
                        im[(size_t)((q / 16) * 40 + (k / 4) * 8 + j) * IW + (q % 16) * 40 + (k % 4) * 8 + i] = px | 0xFF000000; } }
            }
            FILE* o = fopen("stairt4.ppm", "wb"); fprintf(o, "P6 %d %d 255\n", IW, IH);
            for (uint32_t c : im) { unsigned char b3[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c}; fwrite(b3, 1, 3, o); }
            fclose(o); return 0;
        }
        if (const char* cr = getenv("TOL_CROP")) {   // "x,y,w,h": those cells to crop.ppm, 4x, a grid line every 4 cells
            int x0, y0, w, h; sscanf(cr, "%d,%d,%d,%d", &x0, &y0, &w, &h);
            if (const char* ci = getenv("TOL_CROPIN")) sscanf(ci, "%d,%d", &gInside, &gFloor);
            const int Z = 4; int IW = w * 8 * Z, IH = h * 8 * Z;
            std::vector<uint32_t> im((size_t)IW * IH);
            for (int cy = 0; cy < h; ++cy) for (int cx = 0; cx < w; ++cx) {
                int c = cellAt(x0 + cx, y0 + cy);
                for (int j = 0; j < 8; ++j) for (int i = 0; i < 8; ++i) {
                    uint32_t px = c >= CAVE_CELL0 ? cavePixel(c, i, j) : gCellImg && c >= 0 && c < 640 ? gCellImg->px[((c / 40) * 8 + j) * gCellImg->w + (c % 40) * 8 + i] : 0;
                    for (int b = 0; b < Z; ++b) for (int a2 = 0; a2 < Z; ++a2) {
                        int X = (cx * 8 + i) * Z + a2, Y = (cy * 8 + j) * Z + b;
                        bool grid = ((x0 + cx) % 4 == 0 && i == 0 && a2 == 0) || ((y0 + cy) % 4 == 0 && j == 0 && b == 0);
                        bool fine = (i == 0 && a2 == 0) || (j == 0 && b == 0);
                        im[(size_t)Y * IW + X] = grid ? 0xFFFF00FF : fine && getenv("TOL_CROPFINE") ? 0xFF00FFFF : px;
                    }
                }
            }
            FILE* o = fopen("crop.ppm", "wb"); fprintf(o, "P6 %d %d 255\n", IW, IH);
            for (uint32_t c : im) { unsigned char b3[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c}; fwrite(b3, 1, 3, o); }
            fclose(o);
            if (getenv("TOL_CROPCLS")) for (int cy = 0; cy < h; ++cy) { printf("%4d ", y0 + cy); for (int cx = 0; cx < w; ++cx) printf("%d", cellClass(cellAt(x0 + cx, y0 + cy))); printf("\n"); }
            return 0;
        }
        if (getenv("TOL_DBLK")) { int x0, y0, w, h; sscanf(getenv("TOL_DBLK"), "%d,%d,%d,%d", &x0, &y0, &w, &h); for (int y = y0; y < y0 + h; ++y) { for (int x = x0; x < x0 + w; ++x) printf("%4d", blockTile(x, y)); printf("\n"); } }
        if (getenv("TOL_DMAP")) { int x0, y0, w = 24, h = 18; sscanf(getenv("TOL_DMAP"), "%d,%d,%d,%d", &x0, &y0, &w, &h); for (int y = y0; y < y0 + h; ++y) { for (int x = x0; x < x0 + w; ++x) printf("%d", classAt(x, y)); printf("\n"); } }
        if (getenv("TOL_DSTAIRS")) {   // the dungeon's stairs up: find them, walk onto one
            gDungeon = true; gInside = -1; gSector = -1;
            int found = 0;
            for (int y = 1024; y < 1280 && found < 6; ++y) for (int x = 0; x < 256 && found < 6; ++x)
                if (classAt(x, y) == 3 && classAt(x, y - 1) != 3) { printf("stairs up at %d,%d (below %d)\n", x, y, classAt(x, y + 3)); found++;
                    if (found == atoi(getenv("TOL_DSTAIRS"))) {
                        for (int d0 = 0; d0 < 4; ++d0) {
                            int d = getenv("TOL_DDIR") ? atoi(getenv("TOL_DDIR")) : d0;
                            int sx = x - DX[d] * 5, sy = y + 1 - DY[d] * 5;
                            if (classAt(sx, sy) != 0) continue;
                            gPlayer.x = sx * 8 + 4; gPlayer.y = sy * 8 + 4;
                            for (int i = 0; i < 30; ++i) { gForceDir = d; if (gModern) modernMove(TICK); gameTick(); }
                            gForceDir = -1;
                            printf("  walked dir %d: now %d,%d dungeon %d inside %d\n", d, gPlayer.x >> 3, gPlayer.y >> 3, gDungeon, gInside);
                            break;
                        }
                    } }
        }
        if (getenv("TOL_PLATE")) {   // walk onto each dungeon plate from the side
            int n = atoi(getenv("TOL_PLATE"));
            int tx = dsb(0x26CC + n), ty = dsb(0x26EA + n) + 1024;
            printf("plate %d at %d,%d act 0x%x class here %d\n", n, tx, ty, dsb(0x2708 + n), classAt(tx, ty));
            gDungeon = true; gInside = -1; gSector = -1;
            for (int d = 0; d < 4; ++d) {
                int sx = tx - DX[d] * 4, sy = ty - DY[d] * 4;
                if (classAt(sx, sy) != 0) continue;
                gPlayer.x = sx * 8 + 4; gPlayer.y = sy * 8 + 4;
                int hp = gPlayer.hp; size_t mis = gMissiles.size();
                for (int i = 0; i < 20; ++i) { gForceDir = d; if (gModern) modernMove(TICK); gameTick(); }
                gForceDir = -1;
                printf(" fired %d;", gPlateLast[n] != 0); printf(" from dir %d: now cell %d,%d (moved %d), missiles %zu->%zu hp %d->%d\n", d, gPlayer.x >> 3, gPlayer.y >> 3,
                       std::abs((gPlayer.x >> 3) - sx) + std::abs((gPlayer.y >> 3) - sy), mis, gMissiles.size(), hp, gPlayer.hp);
                break;
            }
        }
        if (getenv("TOL_GIANT")) {   // near the giant's cave: does it come, how hard, its pelt
            gPlayer.x = GIANT_CX * 8; gPlayer.y = (GIANT_CY + 12) * 8; gInside = -1; gSector = -1; gPlayer.hp = 192;
            for (auto& a : gAct) a.used = false;
            int ticks = atoi(getenv("TOL_GIANT"));
            for (int i = 0; i < ticks; ++i) { gameTick(); for (auto& a : gAct) if (a.used && a.giant && i % 10 == 0) printf("  t%d mode %d anim %d at %d,%d px\n", i, a.mode, a.anim, a.x, a.y); }
            for (auto& a : gAct) if (a.used && a.giant)
                printf("giant at %d,%d hp %d (dragon's %d); you %d hp after %d ticks\n", a.x / 8, a.y / 8, a.hp, gStatHp[gTypes[0x43].stat], gPlayer.hp, ticks);
            if (getenv("TOL_GIANTKILL")) {
                for (auto& a : gAct) if (a.used && a.giant) killActor(a);
                for (auto& o : gGround) if (o.id == PELT) printf("pelt on the ground at %d,%d\n", o.x, o.y);
                gPlayer.objects.push_back(PELT);
                int d0 = heroDamage(); gPeltBlessed = true; int d1 = heroDamage();
                printf("damage %d -> blessed %d; %s / %s\n", d0, d1, objectName(PELT), examineText(PELT).c_str());
            }
        }
        if (getenv("TOL_DRAGON")) {   // stand near the dragon's cave and let it reach
            gPlayer.x = (909 + 2) * 8 + 4; gPlayer.y = (76 + 9) * 8; gInside = -1; gSector = -1;
            for (auto& a : gAct) a.used = false;
            int hp0 = 0;
            for (int i = 0; i < 40; ++i) { gameTick(); if (i == 8) hp0 = gPlayer.hp; }
            for (auto& a : gAct) if (a.used && a.type == 0x43)
                printf("dragon: anchor %d,%d head %d,%d (reach %d px) frame %d; you %d hp (was %d)\n", a.ax >> 3, a.ay >> 3, a.x >> 3, a.y >> 3,
                       int(std::sqrt(float((a.x - a.ax) * (a.x - a.ax) + (a.y - a.ay) * (a.y - a.ay)))), actorFrame(a), gPlayer.hp, hp0);
        }
        if (getenv("TOL_CHIEF")) {   // the orc camp: is the chieftain there, does he carry the urn, does it drop?
            gPlayer.x = 716 * 8; gPlayer.y = 160 * 8; gInside = -1; gSector = -1;
            for (auto& a : gAct) a.used = false;
            for (int i = 0; i < 30; ++i) gameTick();
            int chief = -1;
            for (int i = 0; i < MAX_ACTORS; ++i) if (gAct[i].used && gAct[i].type == 0x33) chief = i;
            printf("chief slot %d, home %d, urn holder 0x%x\n", chief, gHome[0x33], holderOf(4));
            for (int i = 0; i < MAX_ACTORS; ++i) if (gAct[i].used) printf("  near: type 0x%x anim %d at %d,%d mode %d\n", gAct[i].type, gAct[i].anim, gAct[i].x >> 3, gAct[i].y >> 3, gAct[i].mode);
            if (chief >= 0) {
                killActor(gAct[chief]);
                bool urn = false;
                for (auto& o : gGround) if (o.id == 4) { urn = true; printf("urn on the ground at %d,%d b%d\n", o.x, o.y, o.building); }
                printf("urn dropped %d, holder now 0x%x\n", urn, holderOf(4));
            }
        }
        if (getenv("TOL_LEVER")) {   // the tavern lever: the cellar cell before and after (class 4 = stairs down)
            gInside = 36; gFloor = 2;
            int cx = gBuildings[36].x + 6 * 4 + 1, cy = gBuildings[36].y + 1 * 4 + 1;
            printf("slot 36 type %d at %d,%d valid %d\n", gBuildings[36].type, gBuildings[36].x, gBuildings[36].y, gBuildings[36].valid);
            auto tileClasses = [&]() { std::string t; for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) t += char('0' + classAt(cx - 1 + i, cy - 1 + j)); return t; };
            std::string tb = tileClasses();
            int before = classAt(cx, cy);
            pullLever();
            std::string ta = tileClasses();
            printf("tile classes before %s after %s\n", tb.c_str(), ta.c_str());
            int after = classAt(cx, cy);
            gInside = 18; int castle = classAt(gBuildings[18].x + 3 * 4 + 1, gBuildings[18].y + 1 * 4 + 1);
            pullLever(); gInside = 36;
            printf("lever: cellar cell class %d -> %d, castle end %d, back again %d\n", before, after, castle, classAt(cx, cy));
        }
        if (getenv("TOL_EDITTEST")) {   // pick a mountain patch, paint a block of it, hide a stretch, save, reload
            edPick(1520, 460);
            gEdTool = 1; edApplyBlocks((700 >> 2), (620 >> 2), (764 >> 2), (684 >> 2));
            gEdTool = 2; edApplyBlocks((620 >> 2), (600 >> 2), (650 >> 2), (630 >> 2));
            saveEdits(); loadEdits();
            int painted = 0, hidden = 0;
            for (int i = 0; i < EB * EB; ++i) { painted += gPaint[i] >= 0; hidden += gHide[i]; }
            printf("edits: %d blocks painted, %d hidden; cell 720,640 class %d (mountain blocks?)\n", painted, hidden, classAt(720, 640));
        }
        if (const char* at = getenv("TOL_AT")) {   // "x,y,building,floor" in cells: stand there
            int x, y, b, f;
            if (sscanf(at, "%d,%d,%d,%d", &x, &y, &b, &f) == 4) { gPlayer.x = x * 8; gPlayer.y = y * 8; gInside = b; gFloor = f; gSector = -1; }
        }
        if (getenv("TOL_HERO")) { gPlayer.hero = atoi(getenv("TOL_HERO")); gPlayer.klass = CALLINGS[gPlayer.hero % 3]; }
        if (argc > 5 && gState == ST_PLAY) {
            for (const char* q = argv[5]; *q;) {
                int d = 0, n = 0, used = 0;
                if (sscanf(q, "%d:%d%n", &d, &n, &used) != 2) break;
                gGlide = false;
                gForceDir = d;
                for (int i = 0; i < n; ++i) { if (gModern) modernMove(TICK); gameTick(); }
                gForceDir = -1;
                if (gModern) modernMove(TICK);   // let go: you stop at once
                q += used;
                if (*q == ',') ++q;
            }
            for (int i = 0; i < 4; ++i) gameTick();
            if (const char* nd = getenv("TOL_NEAR")) {   // stand this far from the first wanderer, then wait
                for (auto& a : gAct) if (a.used && a.random) {
                    gPlayer.x = a.x + 12 + atoi(nd); gPlayer.y = a.y + 12;
                    for (int i = 0; i < 12; ++i) gameTick();
                    printf("near %d: mode %d\n", atoi(nd), a.mode);
                    break;
                }
            }
            if (getenv("TOL_SPARK")) {   // strike the nearest creature and be struck, then draw
                for (auto& a : gAct) if (a.used && sameRoom(a)) { gPlayer.x = a.x + 12 + 18; gPlayer.y = a.y + 12; gPlayer.dir = 3; break; }
                fight();
                hurtPlayer(20);
            }
            if (getenv("TOL_QUEST")) {   // the quest machinery, in numbers (no game text)
                for (auto& o : gGround) if (o.id == 20 || o.id == 2 || o.id == 7 || o.id == 10)
                    printf("ground obj %d at %d,%d b%d f%d\n", o.id, o.x, o.y, o.building, o.floor);
                int prior = -1;
                for (int i = 0; i < MAX_ACTORS; ++i) if (gAct[i].used && gAct[i].type == 8) prior = i;
                printf("prior slot %d (dialog %d)\n", prior, dsb(0x2E70 + 8));
                if (prior >= 0) {
                    gPlayer.x = gAct[prior].x + 12 + 20; gPlayer.y = gAct[prior].y + 12;
                    gInside = gAct[prior].building; gFloor = gAct[prior].floor;
                    for (int i = 0; i < 120 && gPendKind != 0; ++i) { gScroll.clear(); gameTick(); }
                    printf("volunteered: pending kind %d by prior %d\n", gPendKind, gPendActor == prior);
                    reply(4, 0, prior);
                    printf("after yes: prior dialog slot %d (want 8)\n", dsb(0x2E70 + 8));
                    gPlayer.objects.push_back(4); setHolder(4, 0x70);
                    int g0 = gPlayer.gold;
                    giveTo(4, prior);
                    printf("urn given: castle key %d (want 255), gold +%d, score %ld\n", dsb(0x2E59), gPlayer.gold - g0, gPlayer.score);
                }
                gChoices.clear(); gScroll.clear();
                // throwing, out of doors
                gInside = -1; gPlayer.x = 6504; gPlayer.y = 5272; gPlayer.dir = 1;
                for (auto& a : gAct) a.used = false;
                gPlayer.objects = {21}; setHolder(21, 0x70);
                bool t1 = throwWeapon();
                for (int i = 0; i < 60; ++i) updateThrown();
                printf("axe thrown %d, in the air %d, still held %d\n", t1, (int)gThrown.size(), heldObject(21));
                gPlayer.objects = {20}; setHolder(20, 0x70);
                size_t g = gGround.size();
                bool t2 = throwWeapon();
                for (int i = 0; i < 60; ++i) updateThrown();
                printf("dagger thrown %d, held %d, landed %d\n", t2, heldObject(20), (int)(gGround.size() - g));
                saveGame(8);
                setb(0x2E59, 127); setb(0x2E70 + 8, 0);
                loadGame(8);
                printf("after save/load: castle key %d, prior dialog %d, topics %d\n", dsb(0x2E59), dsb(0x2E70 + 8), (int)gTopics.size());
            }
            if (getenv("TOL_CLASSIC")) printf("(classic)\n");
            printf("at %d,%d cell %d,%d inside %d floor %d\n", gPlayer.x, gPlayer.y, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor);
            if (getenv("TOL_GRID")) {   // cell classes around you: . open # solid D door U/V stairs up/down T threshold F furniture
                int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3;
                for (int y = cy - 12; y <= cy + 22; ++y) {
                    for (int x = cx - 10; x <= cx + 40; ++x) printf("%c", x == cx && y == cy ? '@' : ".#DUVTF"[std::min(6, classAt(x, y))]);
                    printf("  %d\n", y);
                }
            }
            for (auto& a : gAct) if (a.used) printf("actor type %d anim %d at %d,%d b%d f%d mode %d%s\n", a.type, a.anim, a.x, a.y, a.building, a.floor, a.mode, a.random ? " random" : "");
            printf("hp %d score %ld hour %d\n", gPlayer.hp, gPlayer.score, gHour);
            if (getenv("TOL_URN")) { gPlayer.objects.push_back(4); setHolder(4, HOLDER_YOU); }
            if (const char* nt = getenv("TOL_NEARTYPE")) {   // stand beside that character (facing them)
                for (auto& a : gAct) if (a.used && a.type == atoi(nt)) {
                    gInside = a.building; gFloor = a.floor;
                    gPlayer.x = a.x + 12 + 20; gPlayer.y = a.y + 12; gPlayer.dir = 3;
                    break;
                }
            }
            if (const char* keys = getenv("TOL_KEYS")) {   // e.g. "esc,down,ret": keys pressed afterwards
                std::map<std::string, SDL_Keycode> k = {{"esc", SDLK_ESCAPE}, {"ret", SDLK_RETURN}, {"up", SDLK_UP},
                    {"down", SDLK_DOWN}, {"left", SDLK_LEFT}, {"right", SDLK_RIGHT}, {"e", SDLK_e}, {"i", SDLK_i},
                    {"space", SDLK_SPACE}, {"f2", SDLK_F2}, {"m", SDLK_m}, {"f10", SDLK_F10}, {"f1", SDLK_F1}, {"g", SDLK_g}};
                std::string ks = keys;
                for (size_t a = 0; a <= ks.size();) {
                    size_t b = ks.find(',', a); if (b == std::string::npos) b = ks.size();
                    auto it = k.find(ks.substr(a, b - a));
                    if (it != k.end()) handleKey(it->second);
                    a = b + 1;
                }
            }
            if (getenv("TOL_RUMOUR")) {   // what one townsperson without lines of their own says, to each hero, by stage
                for (auto& a : gAct) {
                    if (!a.used || a.random || gTypes[a.type].dialog < 35) continue;
                    printf("type %d in %s\n", a.type, placeOf(a.x, a.y));
                    long scores[4] = {0, 6000, 30000, 100000};
                    for (int st = 0; st < 4; ++st)
                        for (int h = 0; h < 3; ++h) {
                            gPlayer.score = scores[st]; gPlayer.hero = h;
                            printf("  stage %d hero %d: %s\n", st, h, rumourFor(a).substr(0, 70).c_str());
                        }
                    gPlayer.score = 0; gPlayer.hero = 0;
                    printf("  again stage 0 hero 0: %s\n", rumourFor(a).substr(0, 70).c_str());
                    break;
                }
            }
            if (getenv("TOL_KEYS")) printf("after keys: %d,%d hero %d slot %d state %d\n", gPlayer.x, gPlayer.y, gPlayer.hero, gCurSlot, (int)gState);
            if (getenv("TOL_TALK")) {   // talk, and show what the scroll says (lengths only)
                doTalk();
                printf("talk: %d choices, scroll lines %d\n", (int)gChoices.size(), (int)gScroll.size());
                for (auto& c : gChoices) printf("  choice %d (%d chars)\n", c.second, (int)c.first.size());
            }
        }
        for (int i = 0; i < (getenv("TOL_FRAMES") ? atoi(getenv("TOL_FRAMES")) : 3); ++i) { update(0.016f); std::fill(gFb.begin(), gFb.end(), 0); if (coopSplit()) renderSplit(); else render(); }
        FILE* o = fopen((m + ".ppm").c_str(), "wb");
        fprintf(o, "P6 %d %d 255\n", PW, PH);
        for (uint32_t c : gFb) { unsigned char b[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c}; fwrite(b, 1, 3, o); }
        fclose(o);
        Music::shutdown();
        return 0;
    }
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(frame, 0, 1);
#else
    while (gRun) frame();
    Music::shutdown();
    SDL_DestroyTexture(gTex);
    SDL_DestroyRenderer(gRen);
    SDL_DestroyWindow(gWin);
    SDL_Quit();
#endif
    return 0;
}
