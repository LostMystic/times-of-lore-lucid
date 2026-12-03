// ---- Local co-op (this port's own): two more players, each on a controller of their own ----
// Press Start (or A) on another controller while you play (modern interface) and a second hero
// joins - one of the two callings you are not - beside you, with a dagger of their own at their
// feet; a third controller, a third. Each has their own bag, gold, health, boots and weapons; only
// the first player (who began the game) takes the tale's own things, gives them, or talks of the
// tale - to the others, people chat or sell (the boots, the axe), and no more. The screen splits:
// two side by side; three with the first on the left and the others stacked on the right. Each
// part is that player's whole screen (prompts, messages, bag, map), drawn at twice its size and
// halved. A joined player's Start opens their menu: Resume, Bag, Map, Drop out.
//
// How: the globals the game uses for "you" (where you are, what you hold, your view, menus and
// messages) are swapped with a store for each player (activate) - so all the game's code serves
// whichever player is in hand. The world (creatures, the hour) runs once; each creature deals with
// the nearest of you in its room (gameTick).

struct PState {
    Player player;
    int inside = -1, floor = 0; bool dungeon = false, otherDim = false; int sector = -1;
    float camX = 0, camY = 0, view = 1; bool boundOn = false; int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0, zone = 0; bool onDoor = false;
    float haste = 0, might = 0, ward = 0, frog = 0, trapHold = 0; int invisible = 0, arrows = 0;
    int dash = 0; float dashT = 0, dashV = 0, dashSub = 0, heldT = 0, dashStep = 0;
    int healGlow = 0; float healthShow = 0; int hpDelta = 0; float moneyShow = 0; int goldWas = 0, foodWas = 0;
    std::vector<std::string> scroll; int scrollPage = 0, scrollTime = 0;
    std::vector<Thrown> thrown;
    std::vector<std::pair<std::string, int>> choices; int choiceSel = 0, choiceFor = -1; std::string poiAsk;
    int menuLevel = 0, menuSel = 0, bagSel = 0, itemSel = 0;
    bool gliding = false; float dust = 0, fog = 0;
    State state = ST_PLAY; SDL_GameController* pad = nullptr;
    int convSlot = -1; std::string convText; int convPage = 0;
    bool guestBoots = false; int spawnDelay = 0;
    float subX = 0, subY = 0, stepPx = 0;
};
static PState gSlot[3];
static bool gInP[3] = {true, false, false};
static bool coopIn(int k) { return k >= 0 && k < 3 && gInP[k]; }
static int coopCount() { return gInP[0] + gInP[1] + gInP[2]; }

static void swapIn(PState& s) {
    using std::swap;
    swap(gPlayer, s.player); swap(gInside, s.inside); swap(gFloor, s.floor); swap(gDungeon, s.dungeon); swap(gOtherDim, s.otherDim);
    swap(gSector, s.sector); swap(gCamX, s.camX); swap(gCamY, s.camY); swap(gView, s.view); swap(gBoundOn, s.boundOn);
    swap(gBx0, s.bx0); swap(gBy0, s.by0); swap(gBx1, s.bx1); swap(gBy1, s.by1); swap(gPlayerZone, s.zone); swap(gOnDoor, s.onDoor);
    swap(gHaste, s.haste); swap(gMight, s.might); swap(gWard, s.ward); swap(gFrog, s.frog); swap(gTrapHold, s.trapHold);
    swap(gInvisible, s.invisible); swap(gArrows, s.arrows);
    swap(gDash, s.dash); swap(gDashT, s.dashT); swap(gDashV, s.dashV); swap(gDashSub, s.dashSub); swap(gHeldT, s.heldT); swap(gDashStep, s.dashStep);
    swap(gHealGlow, s.healGlow); swap(gHealthShow, s.healthShow); swap(gHpDelta, s.hpDelta); swap(gMoneyShow, s.moneyShow);
    swap(gGoldWas, s.goldWas); swap(gFoodWas, s.foodWas);
    swap(gScroll, s.scroll); swap(gScrollPage, s.scrollPage); swap(gScrollTime, s.scrollTime);
    swap(gThrown, s.thrown);
    swap(gChoices, s.choices); swap(gChoiceSel, s.choiceSel); swap(gChoiceFor, s.choiceFor); swap(gPoiAsk, s.poiAsk);
    swap(gMenuLevel, s.menuLevel); swap(gMenuSel, s.menuSel); swap(gBagSel, s.bagSel); swap(gItemSel, s.itemSel);
    swap(gGliding, s.gliding); swap(gDust, s.dust); swap(gFog, s.fog);
    swap(gState, s.state); swap(gPad, s.pad);
    swap(gConvSlot, s.convSlot); swap(gConvText, s.convText); swap(gConvPage, s.convPage);
    swap(gGuestBoots, s.guestBoots); swap(gSpawnDelay, s.spawnDelay);
    swap(gSubX, s.subX); swap(gSubY, s.subY); swap(gStepPx, s.stepPx);
}
static void activate(int k) {
    if (k == gActive || k < 0 || k > 2) return;
    swapIn(gSlot[gActive]);   // the one in hand to their store...
    swapIn(gSlot[k]);         // ...and the other out of theirs
    gActive = k;
}
// Player k as stored (or in hand).
static const Player& playerOf(int k) { return k == gActive ? gPlayer : gSlot[k].player; }
static int insideOf(int k) { return k == gActive ? gInside : gSlot[k].inside; }
static int floorOf(int k) { return k == gActive ? gFloor : gSlot[k].floor; }
static int nearestPlayer(const Actor& a) {
    int best = 0, bd = 1 << 30;
    for (int k = 0; k < 3; ++k) {
        if (!coopIn(k)) continue;
        int in = insideOf(k);
        if (a.building != in || (in >= 0 && a.floor != floorOf(k))) continue;
        const Player& p = playerOf(k);
        int d = std::abs(a.x + 12 - p.x) + std::abs(a.y + 12 - p.y);
        if (d < bd) { bd = d; best = k; }
    }
    return best;
}
static const char* HERO_NAME[3] = {"Knight", "Valkyrie", "Barbarian"};

// ---- Joining and leaving ----
static SDL_JoystickID padId(SDL_GameController* p) { return p ? SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(p)) : -1; }
static int playerOfPad(SDL_JoystickID id) {
    for (int k = 0; k < 3; ++k) {
        if (!coopIn(k)) continue;
        SDL_GameController* p = k == gActive ? gPad : gSlot[k].pad;
        if (padId(p) == id) return k;
    }
    return -1;
}
static void coopJoin(SDL_GameController* pad) {
    if (gActive != 0) activate(0);
    int k = !gInP[1] ? 1 : !gInP[2] ? 2 : -1;
    if (k < 0) return;
    bool used[3] = {false, false, false};
    for (int j = 0; j < 3; ++j) if (coopIn(j)) used[playerOf(j).hero % 3] = true;
    int hero = 0;
    while (hero < 3 && used[hero]) hero++;
    if (hero >= 3) return;
    PState s;
    s.player.hero = hero; s.player.klass = HERO_NAME[hero];
    s.player.hp = 192; s.player.gold = 30; s.player.food = 3; s.player.satiety = 80; s.player.score = 0;
    // Beside you: the nearest place a hero fits.
    int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3, bx = cx, by = cy, best = 1 << 30;
    for (int j = -6; j <= 6; ++j)
        for (int i = -6; i <= 6; ++i) {
            if ((i == 0 && j == 0) || std::abs(i) + std::abs(j) < 3) continue;
            int d = i * i + j * j;
            if (d < best && heroFits(cx + i, cy + j)) { best = d; bx = cx + i; by = cy + j; }
        }
    s.player.x = bx * 8 + 4; s.player.y = by * 8 + 4; s.player.dir = 2;
    s.inside = gInside; s.floor = gFloor; s.dungeon = gDungeon; s.otherDim = gOtherDim; s.view = gView;
    s.pad = pad; s.state = ST_PLAY;
    gSlot[k] = std::move(s);
    gInP[k] = true;
    dropObject(20, bx, by + 2, gInside, gFloor);   // a dagger of their own
    Music::sfx(25);
    say(std::string("The ") + HERO_NAME[hero] + " joins your journey! (Player " + std::to_string(k + 1) + ")");
    activate(k);
    say(std::string("You join the journey as the ") + HERO_NAME[hero] + ". A dagger lies at your feet; you may buy your own boots and axe. Start: your menu (Drop out is there).");
    activate(0);
}
static void coopDrop(int k) {
    if (k <= 0 || !gInP[k]) return;
    activate(0);
    std::string who = gSlot[k].player.klass;
    gInP[k] = false;
    gSlot[k] = PState();
    say("The " + who + " leaves your journey.");
}
static void coopReset() {
    activate(0);
    for (int k = 1; k < 3; ++k) { gInP[k] = false; gSlot[k] = PState(); }
}
static void coopRegroup() {   // (the map editor's warp) the joined players to the first's side
    for (int k = 1; k < 3; ++k) {
        if (!coopIn(k) || k == gActive) continue;
        PState& g = gSlot[k];
        g.player.x = gPlayer.x + 16 * k; g.player.y = gPlayer.y; g.inside = gInside; g.floor = gFloor; g.dungeon = gDungeon; g.otherDim = gOtherDim; g.sector = -1;
    }
}
static void guestFall() {   // a joined player who falls wakes beside the first
    const PState& p1 = gSlot[0];
    gPlayer.x = p1.player.x + 16; gPlayer.y = p1.player.y; gInside = p1.inside; gFloor = p1.floor; gDungeon = p1.dungeon; gOtherDim = p1.otherDim;
    gPlayer.hp = 96; gSector = -1; gHealthShow = 4;
    Music::sfx(15);
    say("You fall... and come to beside the " + p1.player.klass + ", battered but alive.");
}

// ---- A joined player talks: people chat, sellers sell (boots, axe); the tale waits ----
static void guestTalk(int slot) {
    Actor& a = gAct[slot];
    std::string first = playerOf(0).klass;
    for (auto& c : first) c = (char)tolower(c);
    if (a.anim == 12) { say(nameOf(a.type) + " is asleep."); return; }
    int s = dsb(0x2E70 + a.type);
    int o = s < 35 ? dsb(0x2F8A + s) : 0xFF;
    if (o < 3) {
        int item = dsb(0x1BAC + o) & 0x1F;
        if (item == 6 || item == 21) {
            int price = dsb(0x1BB0 + o) * 2;
            if (heldObject(item)) { say("\"You've one already, friend.\""); return; }
            gPoiAsk = "\"" + std::string(objectName(item)) + "? " + std::to_string(price) + " gold, and worth every coin.\"";
            say(gPoiAsk);
            gChoices = {{"Buy " + std::string(objectName(item)) + " for " + std::to_string(price) + " gold", 700 + o}, {"No, thank you", 799}};
            gChoiceSel = 0; gChoiceFor = -7;
            return;
        }
    }
    if (a.random) { say(rumourFor(a)); return; }
    say(nameOf(a.type) + " nods to you politely - but it is the " + first + " they are waiting to speak with.");
}
static void guestBuy(int what) {
    gChoices.clear();
    gPoiAsk.clear();
    if (what < 700 || what > 702) return;
    int o = what - 700, item = dsb(0x1BAC + o) & 0x1F, price = dsb(0x1BB0 + o) * 2;
    if (gPlayer.gold < price) { say("\"" + std::to_string(price) + " gold, friend - and you haven't got it.\""); return; }
    if ((int)gPlayer.objects.size() >= BAG_MAX) { say("Your bag is full."); return; }
    int g = gPlayer.gold;
    gPlayer.gold -= price; noteMoney(g, gPlayer.food);
    gPlayer.objects.push_back(item);
    Music::sfx(14);
    say(std::string("You buy ") + objectName(item) + ".");
}

// ---- Each frame, for the joined players: their timers, steps, doors, sticks ----
static void guestFrame(float dt) {
    if (gHaste > 0 && (gHaste -= dt) <= 0) { gHaste = 0; say("The red potion's quickness wears off."); }
    if (gMight > 0) gMight = std::max(0.f, gMight - dt);
    if (gWard > 0) gWard = std::max(0.f, gWard - dt);
    if (gFrog > 0 && (gFrog -= dt) <= 0) { gFrog = 0; say("With a pop, you are yourself again."); }
    if (gTrapHold > 0) gTrapHold -= dt;
    if (gHealthShow > 0) gHealthShow -= dt;
    if (gMoneyShow > 0) gMoneyShow -= dt;
}
static void guestStick(float dt) {   // the left stick in a joined player's menus
    static float repeat[3] = {0, 0, 0};
    static int held[3] = {0, 0, 0};
    int k = gActive;
    if (!gPad || (gState == ST_PLAY && gChoices.empty())) { held[k] = 0; return; }
    float x = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.f;
    float y = SDL_GameControllerGetAxis(gPad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.f;
    int dir = y < -0.6f ? SDLK_UP : y > 0.6f ? SDLK_DOWN : x < -0.6f ? SDLK_LEFT : x > 0.6f ? SDLK_RIGHT : 0;
    if (!dir) { held[k] = 0; return; }
    if (dir != held[k]) { held[k] = dir; repeat[k] = 0.4f; handleKey(dir); return; }
    if ((repeat[k] -= dt) <= 0) { repeat[k] = 0.15f; handleKey(dir); }
}

// ---- The others, drawn in your view ----
static void drawOtherPlayers() {
    for (int k = 0; k < 3; ++k) {
        if (k == gActive || !coopIn(k)) continue;
        const PState& s = gSlot[k];
        if (s.inside != gInside || (gInside >= 0 && s.floor != gFloor)) continue;
        const Player& p = s.player;
        auto& figs = gHeroFigs[p.hero % 3];
        if (figs.empty()) continue;
        static const int walk[4][4] = {{3, 4, 3, 5}, {6, 7, 6, 8}, {0, 1, 0, 2}, {9, 10, 9, 11}};
        static const int swing[4] = {13, 14, 12, 15};
        int f = std::min(p.swing > 0 ? swing[p.dir & 3] : walk[p.dir & 3][p.phase & 3], (int)figs.size() - 1);
        int sx = p.x - 8 - int(gCamX), sy = p.y - 12 - int(gCamY);
        if (s.frog > 0) drawFrog(sx, sy);
        else drawFig(figs[f], sx, sy, p.hurt ? 12 : 8, p.hero == 1 ? VALKYRIE_SKIN : 0);
        static const uint32_t tag[3] = {0xFFFFE070, 0xFF70D0FF, 0xFFFF80C0};
        text(sx + 8, sy - 10, std::to_string(k + 1), tag[k]);
    }
}

// ---- The split screen ----
static void render();
static void updateCam();
static int gMouseVX = 0, gMouseVY = 0;
static bool gMouseSplit = false;
static std::vector<uint32_t> gScreenFb;
static bool coopSplit() {
    if (coopCount() < 2 || !gModernUI) return false;
    State s = gActive == 0 ? gState : gSlot[0].state;
    return s == ST_PLAY || s == ST_TOWN || s == ST_OPTIONS || s == ST_MAP || s == ST_SETTINGS || s == ST_SLOTS || s == ST_INV;
}
static void setCanvas(int w, int h) {
    PW = w; PH = h; SW = w / RS; SH = h / RS;
    gFb.assign((size_t)PW * PH, argb(0, 0, 0));
    gTarget = gFb.data(); gTW = SW; gTH = SH; gTS = RS;
}
static void renderSplit() {
    const int FW = 1280, FH = 800;
    int ids[3], n = 0;
    for (int k = 0; k < 3; ++k) if (coopIn(k)) ids[n++] = k;
    SDL_Rect vp[3];
    vp[0] = {0, 0, FW / 2, FH};
    if (n == 2) vp[1] = {FW / 2, 0, FW / 2, FH};
    else { vp[1] = {FW / 2, 0, FW / 2, FH / 2}; vp[2] = {FW / 2, FH / 2, FW / 2, FH / 2}; }
    gScreenFb.assign((size_t)FW * FH, argb(0, 0, 0));
    for (int i = n - 1; i >= 0; --i) {   // (the first player last: the mouse's rows are theirs)
        int k = ids[i];
        activate(k);
        const SDL_Rect& r = vp[i];
        setCanvas(r.w * 2, r.h * 2);
        updateCam();
        render();
        // Who this is, at the foot of their part.
        std::string tag = "P" + std::to_string(k + 1) + "  " + gPlayer.klass;
        static const uint32_t col[3] = {0xFFFFE070, 0xFF70D0FF, 0xFFFF80C0};
        int tw = textFineWidth(tag) + 24;
        fillFine(PW - tw - 12, PH - 52, tw, 40, argb(0, 0, 0, 150));
        textFine(PW - tw, PH - 46, tag, col[k]);
        for (int y = 0; y < r.h; ++y) {   // halved into its place
            uint32_t* out = &gScreenFb[(size_t)(r.y + y) * FW + r.x];
            const uint32_t* a = &gFb[(size_t)(2 * y) * PW];
            const uint32_t* b = a + PW;
            for (int x = 0; x < r.w; ++x) {
                uint32_t p0 = a[2 * x], p1 = a[2 * x + 1], p2 = b[2 * x], p3 = b[2 * x + 1];
                uint32_t rr = (((p0 >> 16) & 255) + ((p1 >> 16) & 255) + ((p2 >> 16) & 255) + ((p3 >> 16) & 255)) / 4;
                uint32_t gg = (((p0 >> 8) & 255) + ((p1 >> 8) & 255) + ((p2 >> 8) & 255) + ((p3 >> 8) & 255)) / 4;
                uint32_t bb = ((p0 & 255) + (p1 & 255) + (p2 & 255) + (p3 & 255)) / 4;
                out[x] = 0xFF000000u | rr << 16 | gg << 8 | bb;
            }
        }
        if (k == 0) { gMouseVX = r.x; gMouseVY = r.y; }
    }
    activate(0);
    gMouseSplit = true;
    PW = FW; PH = FH; SW = FW / RS; SH = FH / RS;
    gFb.swap(gScreenFb);
    gTarget = gFb.data(); gTW = SW; gTH = SH; gTS = RS;
    for (int y = 0; y < FH; ++y) for (int x = FW / 2 - 1; x <= FW / 2; ++x) gFb[(size_t)y * FW + x] = 0xFF101010;   // the dividers
    if (n == 3) for (int x = FW / 2; x < FW; ++x) for (int y = FH / 2 - 1; y <= FH / 2; ++y) gFb[(size_t)y * FW + x] = 0xFF101010;
    updateCam();
}
