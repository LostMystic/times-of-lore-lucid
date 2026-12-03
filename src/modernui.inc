// The modern interface (Settings, Interface: Modern). Included by main.cpp before render().
// The world fills the screen; a health bar shows when you are hurt; what you can do with what
// is in front of you floats above it (with the stone buttons' own pictures); the stone's
// commands live in a pause menu (Esc / Start) with the bag, settings, saving and loading.
// Text here uses the game's 8x8 font at half size, on the full-resolution screen.

static bool gLastPad = false;          // the last input came from a gamepad: show its buttons

// The game's font on the full-resolution screen; s = physical pixels per font pixel.
static void textFine(int x, int y, const std::string& str, uint32_t col, int s = 2) {
    int cx = x;
    for (unsigned char c : str) {
        if (c < 128 && gHaveFont) {
            const uint8_t* g = gFont + c * 8;
            for (int j = 0; j < 8; ++j)
                for (int i = 0; i < 8; ++i)
                    if (g[j] & (0x80 >> i)) fillFine(cx + i * s, y + j * s, s, s, col);
        }
        cx += 8 * s;
    }
}
static int textFineWidth(const std::string& str, int s = 2) { return (int)str.size() * 8 * s; }

static void panelFine(int x, int y, int w, int h) {
    fillFine(x, y, w, h, argb(10, 8, 20, 225));
    fillFine(x, y, w, 2, argb(200, 170, 90));
    fillFine(x, y + h - 2, w, 2, argb(120, 90, 50));
    fillFine(x, y, 2, h, argb(200, 170, 90));
    fillFine(x + w - 2, y, 2, h, argb(120, 90, 50));
}

// A stone button's picture (ICONS.16), cut out once: 0 talk, 1 examine, 2 bag, 3 take, 4 drop,
// 5 give, 6 use, 7 disk.
static Image* buttonIcon(int b) {
    static Image icons[8];
    static bool made = false;
    if (!made) {
        made = true;
        auto& gui = gFrames["icons"];
        if (!gui.empty()) {
            Image* src = gui[0].img;
            for (int k = 0; k < 8; ++k) {
                Image& im = icons[k];
                im.w = BTN_X[k][1] - BTN_X[k][0] + 1; im.h = BTN_Y1 - BTN_Y0 + 1;
                im.px.resize(im.w * im.h);
                for (int j = 0; j < im.h; ++j)
                    for (int i = 0; i < im.w; ++i) {
                        uint32_t c = src->px[(BTN_Y0 + j) * src->w + BTN_X[k][0] + i];
                        // The stone around the carving becomes a plain plate.
                        im.px[j * im.w + i] = c ? c : argb(0, 0, 0);
                    }
            }
        }
    }
    return icons[b & 7].w ? &icons[b & 7] : nullptr;
}
static void imageFine(Image* im, int x, int y, int s) {
    if (!im) return;
    for (int j = 0; j < im->h; ++j)
        for (int i = 0; i < im->w; ++i)
            if (im->px[j * im->w + i]) fillFine(x + i * s, y + j * s, s, s, im->px[j * im->w + i]);
}

static std::string keyAction() { return gLastPad ? "A" : "Space"; }
static std::string keyExamine() { return gLastPad ? "X" : "E"; }

// What is in front of you: a person to talk to (slot), or a thing on the ground (index).
struct Context { int person = -1, object = -1, enemy = -1, sw = -1, swx = 0, swy = 0, spot = -1; bool pool = false; };   // spot: a point of interest's (poi.inc)   // pool: the Enchanted Forest's magic pool   // sw: a switch (0 lever, 1 sealed door)
// A switch near you: the lever in the tavern cellar (a type 9 building's lowest floor), the
// temple's sealed door (type 12, floor 2): a cell of class 2 within reach.
static void switchHere(Context& c) {
    if (gInside < 0 || gInside >= (int)gBuildings.size()) return;
    int type = gBuildings[gInside].type;
    int kind = type == 9 && gFloor == 2 ? 0 : type == 12 && gFloor == 2 ? 1 : -1;
    if (kind < 0) return;
    int px = gPlayer.x >> 3, py = gPlayer.y >> 3, best = 99;
    for (int y = py - 4; y <= py + 4; ++y)
        for (int x = px - 4; x <= px + 4; ++x)
            if (classAt(x, y) == 2) {
                if (kind == 1 && std::abs(x - 1880) > 3) continue;
                int d = std::abs(x - px) + std::abs(y - py);
                if (d < best) { best = d; c.sw = kind; c.swx = x; c.swy = y; }
            }
}
static Context contextHere() {
    Context c;
    switchHere(c);
    c.pool = nearPool();
    c.spot = poiSpotHere();
    int bestE = 1 << 30;   // the nearest enemy within reach of a blow or two
    for (int i = 0; i < MAX_ACTORS; ++i) {
        const Actor& a = gAct[i];
        if (!a.used || !sameRoom(a) || a.anim >= 21 || !isEnemy(a)) continue;
        int d = std::abs(a.x + 12 - gPlayer.x) + std::abs(a.y + 12 - gPlayer.y);
        if (d < 64 && d < bestE) { bestE = d; c.enemy = i; }
    }
    auto p = peopleNear();
    for (int i : p) if (gAct[i].mode != 1) { c.person = i; break; }
    int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3, best = 99;
    for (int i = 0; i < (int)gGround.size(); ++i) {
        const GroundObject& o = gGround[i];
        if (o.building != gInside || (gInside >= 0 && o.floor != gFloor)) continue;
        int d = std::max(std::abs(o.x - cx), std::abs(o.y - cy));
        if (d <= 3 && d < best) { best = d; c.object = i; }
    }
    return c;
}

// World position -> full-resolution screen position.
static void worldToFine(float wx, float wy, int& sx, int& sy) {
    sx = int((wx - gCamX) * PW / viewW());
    sy = int((wy - gCamY) * PH / viewH());
}

static void drawPrompt(int sx, int sy, int icon, const std::string& line1, const std::string& line2) {
    int w = std::max(textFineWidth(line1), textFineWidth(line2)) + 90, h = line2.empty() ? 56 : 76;
    int x = std::max(8, std::min(PW - w - 8, sx - w / 2)), y = std::max(8, sy - h - 22);
    panelFine(x, y, w, h);
    imageFine(buttonIcon(icon), x + 10, y + 10, 2);
    textFine(x + 78, y + 14, line1, argb(255, 230, 140));
    if (!line2.empty()) textFine(x + 78, y + 40, line2, argb(210, 205, 190));
    for (int j = 0; j < 12; ++j) fillFine(sx - 12 + j, y + h + j, 24 - 2 * j, 1, argb(255, 230, 140));   // the little arrow
}

// Your health: name, HP of 192, a bar, and (while it is fresh) the latest change.
static void drawHealthBar(int x, int y, bool withChange) {
    int w = 420;
    panelFine(x, y, w + 24, 64);
    char b[48];
    snprintf(b, sizeof b, "%s  HP %d / 192", gPlayer.klass.c_str(), gPlayer.hp);
    textFine(x + 12, y + 8, b, argb(240, 225, 190));
    if (withChange && gHpDelta) {
        char d[16];
        snprintf(d, sizeof d, "%+d", gHpDelta);
        textFine(x + w + 12 - textFineWidth(d), y + 8, d, gHpDelta > 0 ? argb(120, 230, 110) : argb(240, 90, 70));
    }
    fillFine(x + 12, y + 36, w, 16, argb(60, 20, 20));
    fillFine(x + 12, y + 36, w * std::max(0, gPlayer.hp) / 192, 16, gPlayer.hp < 48 ? argb(230, 60, 40) : argb(200, 50, 40));
}

static void drawModernPlay() {
    drawWorld();
    // What you can do here, floating over it.
    Context c = contextHere();
    if (gChoices.empty() && !gPaused && !inConversation()) {
        if (c.enemy >= 0) {   // an enemy: only the blow
            const Actor& a = gAct[c.enemy];
            int sx, sy;
            worldToFine(a.x + 12, a.y - 4, sx, sy);
            drawPrompt(sx, sy, 6, "[" + keyAction() + "] Attack", actorTitle(a));   // who it is: chieftain or guard
        } else if (c.person >= 0) {
            const Actor& a = gAct[c.person];
            int sx, sy;
            worldToFine(a.x + 12, a.y - 4, sx, sy);
            drawPrompt(sx, sy, 0, "[" + keyAction() + "] Talk", "[" + keyExamine() + "] Examine");
        } else if (c.object >= 0) {
            const GroundObject& o = gGround[c.object];
            int sx, sy;
            worldToFine(o.x * 8 + 4, o.y * 8 - 8, sx, sy);
            drawPrompt(sx, sy, 3, "[" + keyAction() + "] Pick up", "[" + keyExamine() + "] Examine");
        } else if (c.spot >= 0) {
            const Spot& sp = gSpots[c.spot];
            int sx, sy;
            worldToFine(sp.cx * 8 + 4, sp.cy * 8 - 20, sx, sy);
            drawPrompt(sx, sy, sp.verb == "Talk" ? 0 : 3, "[" + keyAction() + "] " + sp.verb, sp.label);
        } else if (c.pool) {
            int sx, sy;
            worldToFine(POOL_X * 8 + 4, POOL_Y * 8 - 10, sx, sy);
            drawPrompt(sx, sy, 3, "[" + keyAction() + "] Throw in 25 gold", "A magic pool");
        } else if (c.sw >= 0) {
            int sx, sy;
            worldToFine(c.swx * 8 + 4, c.swy * 8 - 4, sx, sy);
            drawPrompt(sx, sy, 3, "[" + keyAction() + "] " + (c.sw == 0 ? "Pull the lever" : "Open the door"), "");
        }
    }
    // Health, while you are hurt (and whenever you are low).
    if (gHealthShow > 0 || gPlayer.hp < 48) drawHealthBar(16, 16, gHealthShow > 0);
    // Buying: gold and provisions, each before, the change, and now.
    if (gMoneyShow > 0) {
        int y = 16;
        auto row = [&](const char* name, int was, int now) {
            if (was == now) return;
            char a[32], d[16], n[16];
            snprintf(a, sizeof a, "%s  %d", name, was);
            snprintf(d, sizeof d, "%+d", now - was);
            snprintf(n, sizeof n, "= %d", now);
            int w = 20 + textFineWidth(a) + 18 + textFineWidth(d) + 18 + textFineWidth(n) + 20;
            int x = PW - w - 16;
            panelFine(x, y, w, 46);
            int tx = x + 20;
            textFine(tx, y + 10, a, argb(240, 225, 190)); tx += textFineWidth(a) + 18;
            textFine(tx, y + 10, d, now > was ? argb(120, 230, 110) : argb(240, 90, 70)); tx += textFineWidth(d) + 18;
            textFine(tx, y + 10, n, argb(255, 230, 140));
            y += 56;
        };
        row("Gold", gGoldWas, gPlayer.gold);
        row("Provisions", gFoodWas, gPlayer.food);
    }
    // A conversation: what was said, a page at a time, and below it your replies.
    if (inConversation()) {
        gConvCols = 72; gConvRows = 7;
        auto lines = convLines(gConvCols);
        bool more = convMorePages();
        int nc = more ? 0 : (int)gChoices.size();
        int h = 40 + gConvRows * 30 + (nc ? 16 + nc * 30 : 30);
        int y0 = PH - h - 16;
        panelFine(48, y0, PW - 96, h);
        for (int i = 0; i < gConvRows; ++i) {
            size_t k = (size_t)gConvPage * gConvRows + i;
            if (k < lines.size()) textFine(80, y0 + 20 + i * 30, lines[k], argb(235, 230, 210));
        }
        int cy = y0 + 32 + gConvRows * 30;
        fillFine(72, cy - 8, PW - 144, 2, argb(200, 170, 90, 120));
        if (more) textFine(80, cy, gLastPad ? "A: more" : "Enter: more", argb(170, 165, 145));
        for (int i = 0; i < nc; ++i) {
            uint32_t col = i == gChoiceSel ? argb(255, 230, 120) : argb(210, 205, 190);
            textFine(80, cy + i * 30, (i == gChoiceSel ? "> " : "  ") + gChoices[i].first, col);
            hitRow(&gChoiceSel, i, 64, cy + i * 30 - 6, PW - 128, 30);
        }
        return;
    }
    // A message or a choice, in a box along the bottom.
    if (!gChoices.empty()) {
        std::vector<std::string> q;   // a point of interest's question, over its answers
        if (gChoiceFor == -6 && !gPoiAsk.empty()) q = wrap(gPoiAsk, 62);
        int n = (int)gChoices.size(), qh = q.empty() ? 0 : (int)q.size() * 28 + 14, h = 24 + n * 30 + qh;
        panelFine(160, PH - h - 24, PW - 320, h);
        for (int i = 0; i < (int)q.size(); ++i) textFine(200, PH - h - 12 + i * 28, q[i], argb(235, 230, 210));
        for (int i = 0; i < n; ++i) {
            uint32_t col = i == gChoiceSel ? argb(255, 230, 120) : argb(210, 205, 190);
            textFine(200, PH - h - 12 + qh + i * 30, (i == gChoiceSel ? "> " : "  ") + gChoices[i].first, col);
            hitRow(&gChoiceSel, i, 176, PH - h - 18 + qh + i * 30, PW - 352, 30);
        }
    } else if (gPaused) {
        panelFine(PW / 2 - 200, PH / 2 - 40, 400, 80);
        textFine(PW / 2 - textFineWidth("Paused") / 2, PH / 2 - 8, "Paused", argb(240, 225, 190));
    } else if (!gScroll.empty()) {
        std::string all;
        for (auto& l : gScroll) all += (all.empty() ? "" : " ") + l;
        auto lines = wrap(all, 70);
        int n = std::min<int>(6, lines.size()), h = 24 + n * 28;
        panelFine(64, PH - h - 24, PW - 128, h);
        for (int i = 0; i < n; ++i) textFine(96, PH - h - 12 + i * 28, lines[i], argb(235, 230, 210));
    }
}

// ---- The pause menu: Resume, Bag, Map, Settings, Save, Load, Score, Leave ----
// The bag lists what you carry; an item can be used, dropped, or offered to someone nearby.
static int gMenuLevel = 0, gMenuSel = 0, gBagSel = 0, gItemSel = 0;
static std::vector<int> bagItems() {   // -1: a food ration, else an object id
    std::vector<int> v;
    if (gPlayer.food > 0) v.push_back(-1);
    if (gArrows > 0) v.push_back(-2);   // arrows: a count, not a thing in the bag
    for (int o : gPlayer.objects) v.push_back(o);
    return v;
}
static std::vector<std::string> itemActions(int person) {
    std::vector<std::string> a = {"Use", "Examine", "Drop"};
    if (person >= 0) a.push_back("Offer to " + nameOf(gAct[person].type));
    a.push_back("Back");
    return a;
}
static const char* MENU_ITEMS[] = {"Resume", "Bag", "Map", "Settings", "Save game", "Load game", "Leave to the title"};
static const int MENU_N = 7;
static const char* GUEST_ITEMS[] = {"Resume", "Bag", "Map", "Drop out"};   // (co-op) a joined player's menu
static void coopDrop(int k);
static int menuN() { return gActive ? 4 : MENU_N; }
static const char* menuItem(int i) { return gActive ? GUEST_ITEMS[i] : MENU_ITEMS[i]; }

static void openMenu(int level = 0) { gState = ST_OPTIONS; gMenuLevel = level; gMenuSel = 0; gBagSel = 0; gItemSel = 0; Music::sfx(6); }

static void drawModernMenu() {
    drawWorld();
    fillFine(0, 0, PW, PH, argb(0, 0, 0, 120));
    int x = PW / 2 - 300, y = 120, w = 600;
    if (gMenuLevel == 0) {
        const int MENU_N = menuN();
        panelFine(x, y, w, 180 + MENU_N * 40);
        textFine(x + 40, y + 24, "Paused", argb(255, 230, 140), 3);
        char sc[48];
        snprintf(sc, sizeof sc, "Hour %d   Score %ld", gHour, gPlayer.score);
        textFine(x + w - 40 - textFineWidth(sc), y + 30, sc, argb(200, 195, 180));
        drawHealthBar(x + (w - 444) / 2, y + 90 + MENU_N * 40, gHealthShow > 0);
        if (!alignName().empty()) textFine(x + w - 40 - textFineWidth("Alignment: " + alignName()), y + 62, "Alignment: " + alignName(), argb(200, 170, 230));
        for (int i = 0; i < MENU_N; ++i) {
            uint32_t col = i == gMenuSel ? argb(255, 230, 120) : argb(210, 205, 190);
            textFine(x + 60, y + 80 + i * 40, (i == gMenuSel ? "> " : "  ") + std::string(menuItem(i)), col);
            hitRow(&gMenuSel, i, x + 40, y + 72 + i * 40, w - 80, 40);
        }
        return;
    }
    // The bag.
    auto items = bagItems();
    int person = contextHere().person;
    panelFine(x - 100, y, w + 200, 520);
    textFine(x - 60, y + 24, "Bag", argb(255, 230, 140), 3);
    char g[48];
    snprintf(g, sizeof g, "Gold %d", gPlayer.gold);
    textFine(x + w + 60 - textFineWidth(g), y + 30, g, argb(240, 210, 120));
    drawHealthBar(x - 60, y + 420, gHealthShow > 0);
    if (items.empty()) textFine(x - 40, y + 100, "You carry nothing.", argb(210, 205, 190));
    // The list scrolls: nine lines show, kept round the chosen one.
    const int ROWS = 9;
    int top = std::max(0, std::min(gBagSel - ROWS / 2, (int)items.size() - ROWS));
    for (int r = 0; r < ROWS && top + r < (int)items.size(); ++r) {
        int i = top + r;
        std::string name = items[i] == -2 ? "Arrows (" + std::to_string(gArrows) + ")" : items[i] < 0 ? thingName(19) + " (" + std::to_string(gPlayer.food) + ")" : objectName(items[i]);
        if (items[i] == 6 && bootsOn()) name += " (worn)";
        uint32_t col = i == gBagSel ? argb(255, 230, 120) : argb(210, 205, 190);
        textFine(x - 40, y + 90 + r * 34, (i == gBagSel ? "> " : "  ") + name, col);
        hitRow(&gBagSel, i, x - 60, y + 84 + r * 34, 360, 34, SDLK_RETURN, [] { gMenuLevel = 1; }, gMenuLevel == 1);
    }
    char cnt[40];
    snprintf(cnt, sizeof cnt, "%d / %d things", (int)gPlayer.objects.size(), BAG_MAX);
    textFine(x - 40, y + 60, cnt, argb(170, 165, 145));
    if (top > 0) textFine(x + 200, y + 60, "^ more", argb(150, 230, 255));
    if (top + ROWS < (int)items.size()) textFine(x + 200, y + 90 + ROWS * 34 - 6, "v more", argb(150, 230, 255));
    if (person >= 0) {   // someone is near: their picture, to offer them something
        const Actor& a = gAct[person];
        textFine(x + w - 40, y + 90, "Nearby:", argb(200, 195, 180));
        int f = actorFrame(a);
        if (f < (int)gSprites.size()) {
            const Fig& fg = gSprites[f];
            for (int j = 0; j < fg.h; ++j)
                for (int i = 0; i < fg.w; ++i) {
                    int v = fg.px[j * fg.w + i];
                    if (v & 1) continue;
                    int c = (v & 2 ? 6 : 0) | (v & 4 ? 1 : 0) | (v & 8 ? a.colour : 0);
                    fillFine(x + w - 20 + i * 4, y + 120 + j * 4, 4, 4, EGA16[c & 15]);
                }
        }
        textFine(x + w - 40, y + 220, nameOf(a.type).substr(0, 14), argb(210, 205, 190));
    }
    if (gMenuLevel == 2 && gBagSel < (int)items.size()) {
        auto acts = itemActions(person);
        int ax = x + 260, ay = y + 90 + (gBagSel - std::max(0, std::min(gBagSel - 4, (int)items.size() - 9))) * 34;
        panelFine(ax, ay, 420, 24 + (int)acts.size() * 34);
        for (int i = 0; i < (int)acts.size(); ++i) {
            uint32_t col = i == gItemSel ? argb(255, 230, 120) : argb(210, 205, 190);
            textFine(ax + 20, ay + 14 + i * 34, (i == gItemSel ? "> " : "  ") + acts[i], col);
            hitRow(&gItemSel, i, ax + 8, ay + 8 + i * 34, 404, 34);
        }
    }
    textFine(x + w - 420, y + 490, "Enter: choose   Esc / right-click: back", argb(150, 145, 130));
}

static void dropItem(int item) {   // a ration, or something you carry
    if (item >= 0) { dropHeld(item); return; }
    if (gPlayer.food <= 0) return;
    gPlayer.food--;
    dropObject(19, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor);
    Music::sfx(13);
}

static void modernMenuKey(SDL_Keycode key) {
    bool back = key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_TAB;
    bool ok = key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_KP_ENTER;
    if (gMenuLevel == 0) {
        const int MENU_N = menuN();
        if (key == SDLK_UP) gMenuSel = (gMenuSel + MENU_N - 1) % MENU_N;
        if (key == SDLK_DOWN) gMenuSel = (gMenuSel + 1) % MENU_N;
        if (back) { gState = ST_PLAY; return; }
        if (!ok) return;
        if (gActive) {   // a joined player
            switch (gMenuSel) {
                case 0: gState = ST_PLAY; break;
                case 1: gMenuLevel = 1; gBagSel = 0; break;
                case 2: openMap(); if (gState != ST_MAP) gState = ST_PLAY; break;
                case 3: gState = ST_PLAY; coopDrop(gActive); break;
            }
            return;
        }
        switch (gMenuSel) {
            case 0: gState = ST_PLAY; break;
            case 1: gMenuLevel = 1; gBagSel = 0; break;
            case 2: openMap(); if (gState != ST_MAP) gState = ST_PLAY; break;
            case 3: gState = ST_PLAY; openSettings(); gSettingsBack = ST_PLAY; break;
            case 4: openSlots(true); break;
            case 5: if (newestSlot() > 0) openSlots(false); else { gState = ST_PLAY; say("There is no saved journey."); } break;
            case 6: gState = ST_TITLE; gSel = 0; break;
        }
        return;
    }
    auto items = bagItems();
    if (gMenuLevel == 1) {
        int n = (int)items.size();
        if (n && key == SDLK_UP) gBagSel = (gBagSel + n - 1) % n;
        if (n && key == SDLK_DOWN) gBagSel = (gBagSel + 1) % n;
        if (back) { gMenuLevel = 0; return; }
        if (ok && n) { gMenuLevel = 2; gItemSel = 0; }
        return;
    }
    int person = contextHere().person;
    auto acts = itemActions(person);
    int n = (int)acts.size();
    if (key == SDLK_UP) gItemSel = (gItemSel + n - 1) % n;
    if (key == SDLK_DOWN) gItemSel = (gItemSel + 1) % n;
    if (back) { gMenuLevel = 1; return; }
    if (!ok || gBagSel >= (int)items.size()) return;
    int item = items[gBagSel];
    const std::string& a = acts[gItemSel];
    if (item == -2) {   // the arrows
        if (a == "Back") { gMenuLevel = 1; return; }
        gState = ST_PLAY;
        say(a == "Examine" ? "Straight ash shafts, fletched with goose feathers. You have " + std::to_string(gArrows) + "."
                           : "Fight with nothing in reach of your sword, and your bow looses one (the axe flies first, if you have it).");
        return;
    }
    if (a == "Use") { gState = ST_PLAY; useItem(item); }
    else if (a == "Examine") { gState = ST_PLAY; say(item < 0 ? thingName(19) : examineText(item)); }
    else if (a == "Drop") { dropItem(item); gState = ST_PLAY; }
    else if (a == "Back") gMenuLevel = 1;
    else if (person >= 0 && item >= 0) { gState = ST_PLAY; giveTo(item, person); }
}

// Keys while walking about in the modern interface. Returns true when used.
static bool modernPlayKey(SDL_Keycode key) {
    if (key == SDLK_SPACE || key == SDLK_RETURN || key == SDLK_KP_ENTER) {   // the action: talk, pick up or fight
        if (!gScroll.empty() && scrollMore()) { gScrollPage++; gScrollTime = 0; return true; }
        Context c = contextHere();
        if (c.enemy >= 0) fight();               // enemies are for fighting
        else if (c.person >= 0) talkTo(c.person);
        else if (c.object >= 0) doPickUp();
        else if (c.spot >= 0) poiAct();
        else if (c.pool) usePool();
        else if (c.sw == 0) pullLever();
        else if (c.sw == 1) doorRule(c.swx, c.swy, 0);
        else fight();
        return true;
    }
    if (key == SDLK_e) {   // examine what is in front of you
        Context c = contextHere();
        if (c.person >= 0) say(nameOf(gAct[c.person].type) + ".");
        else doExamine();
        return true;
    }
    if (key == SDLK_ESCAPE || key == SDLK_TAB) { openMenu(0); return true; }
    if (key == SDLK_i) { openMenu(1); return true; }
    return false;
}
