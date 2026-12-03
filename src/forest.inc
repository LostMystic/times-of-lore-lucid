// ---- The Enchanted Forest (this port's own): the brownie, the magic pool, the unicorn ----
// Three encounters in nooks of the forest round Treela, far apart (found by tools that look for
// spots the trees close round on nearly every side: TOL_DEADENDS in main.cpp).
//  - The brownie (1079,459, the north): a tiny brown fellow who slips away when you come near.
//    Leave your boots by him and he takes them; a day later they are back, mended - and the mended
//    boots, worn out of doors, let you hold the action button to charge (dashUpdate).
//  - The magic pool (951,587, the west): 25 gold for a wish, and the water decides (choosePool).
//  - The unicorn (1229,703, the south): seen from afar; come close and it is gone into the trees.

static const int BROWNIE_X = 1079, BROWNIE_Y = 459;
static const int UNI_X = 1229, UNI_Y = 703;

static int gBrownie = 0;          // 0 waiting, 1 he has your boots (gBrownieWait hours), 2 they are back, 3 you have them again
static int gBrownieWait = 0;
static bool gBrownieHere = true;  // he shows himself (not while you are near, nor while he mends)
static float gBrowniePuff = 0;    // the puff where he vanished
static int gUniState = 0;         // 0 there, 1 vanishing (gUniFade), 2 gone (gUniWait hours, and you far off)
static float gUniFade = 0;
static int gUniWait = 0, gUniSide = 1;
static int gPoolForce = -1;       // (tests) the pool's roll

struct Dust { float x, y, vx, vy; float life; uint32_t c; };
static std::vector<Dust> gDust_;   // kicked up by the charging boots, the brownie's going, the unicorn's
static void dustAt(float x, float y, int n, uint32_t c, float spread = 4) {
    for (int i = 0; i < n; ++i)
        gDust_.push_back({x + (rand() % 100 - 50) / 50.f * spread, y + (rand() % 100 - 50) / 100.f * spread,
                          (rand() % 100 - 50) / 25.f, -(rand() % 100) / 40.f, 0.4f + (rand() % 40) / 100.f, c});
}

static int cellDist(int px, int py, int cx, int cy) { return std::max(std::abs((px >> 3) - cx), std::abs((py >> 3) - cy)); }
static bool outdoors() { return gInside < 0 && !gDungeon && !gOtherDim && !inMadeDungeon(); }

// ---- The brownie ----
static void brownieTick() {   // every game tick
    if (!outdoors()) return;
    int d = cellDist(gPlayer.x, gPlayer.y, BROWNIE_X, BROWNIE_Y);
    if (gBrownieHere && d <= 6) {   // you came too close: gone
        gBrownieHere = false; gBrowniePuff = 0.8f;
        dustAt(BROWNIE_X * 8 + 4, BROWNIE_Y * 8 + 4, 14, EGA16[6], 5);
        Music::sfx(26);
    }
    if (!gBrownieHere && gBrownie != 1 && d >= 14) gBrownieHere = true;
    // Your boots, left by his nook: once you have walked off, he takes them.
    if (gBrownie == 0 && d >= 10)
        for (size_t i = 0; i < gGround.size(); ++i) {
            const GroundObject& o = gGround[i];
            if (o.id != 6 || o.building != -1 || std::max(std::abs(o.x - BROWNIE_X), std::abs(o.y - BROWNIE_Y)) > 6) continue;
            gGround.erase(gGround.begin() + i);
            setHolder(6, HOLDER_NOWHERE);
            gBrownie = 1; gBrownieWait = 16; gBrownieHere = false;   // a day (16 hours)
            if (inView(BROWNIE_X * 8 - 12, BROWNIE_Y * 8 - 10)) say("A tiny brown figure darts out from the roots, snatches up your boots, and is gone.");
            break;
        }
}
static void brownieHour(int hours) {
    if (gBrownie != 1) return;
    if ((gBrownieWait -= hours) > 0) return;
    gBrownie = 2; gBootsMagic = true;
    gGround.push_back({6, BROWNIE_X, BROWNIE_Y + 1, -1, 0});
    setHolder(6, 0xFF);
}
static void forestPickedUp(int id) {
    if (id == 6 && gBrownie == 2) {
        gBrownie = 3;
        say("Your boots! Every seam is stitched anew with fine silver thread, and the soles are springy as moss. "
            "Wear them out of doors and hold the action button: they will carry you like the wind.");
    }
}

// ---- The charge (the mended boots) ----
// Hold the action button: you run on the spot, kicking up dust, then off you go the way you face
// at twice the boots' own speed. You cannot turn; let go and you skid to a stop. A wall stops you
// with a bump; a creature sends you bouncing back - and an ordinary one is left seeing stars for 3
// seconds (never the dragon, the giant or someone with a name). The Valkyrie's charge also hurts a
// little.
static float gDashT = 0, gDashV = 0, gDashSub = 0, gHeldT = 0, gDashStep = 0;
static bool gForceHold = false;   // (tests) the action button held
static bool dashAllowed() { return gBootsMagic && bootsOn() && outdoors(); }
static float dashSpeed() { return 8 * 18.2065f * bootsBoost() * 2 * hasteBoost(); }
static bool stunnable(const Actor& a) { return a.random && !a.giant && a.type != 0x43 && isEnemy(a); }
static void dashBounce(int back) {   // knocked back the way you came
    int d = (gPlayer.dir + 2) & 3;
    for (int i = 0; i < back; ++i) if (!tryMovePixel(d)) break;
    gDash = 0; gDashV = 0; gHeldT = -1;   // (let go before you can charge again)
}
// One pixel of the charge or the skid; false when it ended against something.
static bool dashPixel() {
    int fx = gPlayer.x + DX[gPlayer.dir] * 10, fy = gPlayer.y + 2 + DY[gPlayer.dir] * 10;
    for (auto& a : gAct) {
        if (!a.used || !sameRoom(a) || a.anim >= 21) continue;
        int r = a.giant ? 26 : 13;
        if (std::abs(a.x + 12 - fx) >= r || std::abs(a.y + 12 - fy) >= r) continue;
        if (stunnable(a)) {
            a.stun = 3.f;
            if (gPlayer.hero == 1) hurtActor(a, 3);   // the Valkyrie: a light blow
        }
        Music::sfx(3);
        sparkAt(fx - 4, fy - 12, gInside, gFloor);
        dashBounce(16);
        return false;
    }
    if (!tryMovePixel(gPlayer.dir)) { Music::sfx(5); dustAt(fx, fy, 8, EGA16[7], 3); dashBounce(6); return false; }
    if (++gDashStep >= 8) { gDashStep = 0; gPlayer.phase = (gPlayer.phase + 1) % 4; if (gPlayer.phase % 2 == 0) Music::sfx(1); }
    return true;
}
static void dashUpdate(float dt, float realDt, bool held) {
    if (!held) { if (gHeldT < 0 || gDash == 0) gHeldT = 0; } else if (gHeldT >= 0) gHeldT += realDt;
    if (gDash && !dashAllowed()) { gDash = 0; return; }
    auto kick = [&](int n) { dustAt(gPlayer.x + 4 - DX[gPlayer.dir] * 4, gPlayer.y + 12, n, rand() % 3 ? 0xFFE0D0A8 : EGA16[7], 4); };
    switch (gDash) {
        case 0:
            if (held && gHeldT >= 0.2f && dashAllowed()) { gDash = 1; gDashT = 0; }
            return;
        case 1:   // running on the spot
            if (!held) { gDash = 0; gPlayer.moving = false; return; }
            gPlayer.moving = true;
            gDashT += realDt;
            { static float ph = 0; if ((ph += realDt) >= 0.06f) { ph = 0; gPlayer.phase = (gPlayer.phase + 1) % 4; kick(2); if (gPlayer.phase % 2 == 0) Music::sfx(1); } }
            if (gDashT >= 0.45f) { gDash = 2; gDashSub = 0; Music::sfx(18); }
            return;
        case 2: {   // charging
            gPlayer.moving = true;
            if (!held) { gDash = 3; gDashV = dashSpeed(); }
            gDashSub += dashSpeed() * dt;
            while (gDashSub >= 1 && gDash == 2) { gDashSub -= 1; if (!dashPixel()) return; }
            if (rand() % 2) kick(1);
            return;
        }
        case 3: {   // skidding: a few cells to a stop
            gPlayer.moving = false;
            float decel = dashSpeed() * dashSpeed() / (2 * 28.f);   // about 3.5 cells
            gDashV -= decel * dt;
            if (gDashV <= 0) { gDash = 0; gDashV = 0; return; }
            gDashSub += gDashV * dt;
            while (gDashSub >= 1 && gDash == 3) { gDashSub -= 1; if (!dashPixel()) return; }
            kick(1);
            return;
        }
    }
}

// ---- The unicorn ----
static void unicornTick() {
    if (!outdoors()) return;
    int d = cellDist(gPlayer.x, gPlayer.y, UNI_X, UNI_Y);
    if (gUniState == 0 && d <= 8) {
        gUniState = 1; gUniFade = 0; gUniSide = (gPlayer.x >> 3) < UNI_X ? 1 : -1;   // away from you
        Music::sfx(25);
    }
    if (gUniState == 2 && gUniWait <= 0 && d >= 40) gUniState = 0;
}

// ---- The magic pool ----
static const char* PAST[25] = {
    "Tall ships come out of the morning mist of the Great Sea. Strangers in shining mail wade ashore among quarrelling farmsteads: the Elden, eight hundred years ago.",
    "Natives with pitchforks face the newcomers - and then, year by year, learn from them to raise walls and keep fair laws, until the strangers are strangers no more.",
    "An Elden prince kneels before a crowd that cheers him. A golden medallion is hung about his neck: the first High King of Albareth.",
    "Wizards in a far land bend over three works: a tablet of dark stone, a set of shining stones, and a medallion of gold. The three Powers.",
    "A king asks a question of a black tablet, and letters of light rise across it - for none but one of the purest Elden blood.",
    "Robed monks of Marabout gather round shining stones; in them, far places and far times swim into view.",
    "Barbarians of the south pour over the walls of Ganestor. Smoke rises. The Ten Year War has begun.",
    "On the field of Ganestor a medallion sings, and a king's few knights stand like an army ten times their number. Yet neither side gives way.",
    "King Valwyn raises the Medallion and the fighting stops. Beneath a white banner he sits down with the barbarian chief, Heidric.",
    "Valwyn gives Ganestor to Heidric for his oath, and later the Tablet of Truth besides. The two old enemies clasp hands as friends.",
    "Weary of war, Valwyn sails for the homelands with the Medallion and his infant child, promising to return in a score of years. The steward Dariel watches the ship go.",
    "Dariel sits alone in the castle at Eralan, by candlelight, counting gold into the hand of a hooded man.",
    "A man in black, they call him the Asp, takes a steward's purse to murder 'a cruel lord' - and only at the deed learns whose blood it is.",
    "A hooded man lays a swaddled babe at a woodsman's door, knocks, and is gone into the night. The babe's face seems strangely familiar.",
    "A woodsman and his wife raise a foundling as their own, and one day send the child off to a rich uncle in Eralan.",
    "The Asp turns a golden medallion in his fingers and laughs: the steward will never have it. Years later he sells it to a priest in grey.",
    "Elden lords of the south, who never forgave the truce, march on Ganestor. In Eralan the steward hides in his castle, sick with fear.",
    "Orcs come down from the northern mountains; bandits take the roads; the farms empty as folk crowd into the walled towns.",
    "Gaunt priests from far mountain valleys come preaching in grey. A temple rises, and the Grey Abbot climbs its steps.",
    "In a dim cell of his temple the Grey Abbot hides a crystal sphere beneath his bed. Inside it something dark turns and turns.",
    "A wizard hungry for power chants in a grand house in the desert, and his flesh withers into a Lyche's. Around him, his house falls to ruin.",
    "Irial the Archmage, Valwyn's old friend, climbs a stair in his tower - and steps out into a hall among the stars, never to be seen in Albareth again.",
    "Orcs fall on a caravan on the road from Rhyder. An urn of shining stones is carried off north into the hills.",
    "A priest who dared defy the Grey Abbot is dragged in chains down to the temple's cells.",
    "Under an oak in Rhyder an old man tells two children this very tale - and their mother calls them in to dinner before he can finish it.",
};
// What the water shows of your road: the next step of the tale (as questGoal works it out).
static std::string questVision() {
    auto has = [](int t) { return std::find(gTopics.begin(), gTopics.end(), t) != gTopics.end(); };
    if (dsb(0x2E70 + 0x08) != 0xFF) {
        if (holding(4)) return "The Prior of Eralan holds out his hands for the urn you carry. Take the urn back to the Prior in Eralan.";
        if (dsb(0x2E70 + 0x08) == 0) return "The Prior of Eralan's abbey, and the Prior pacing, troubled. Go to Eralan and speak with the Prior.";
        return "A camp of orcs in the hills north of Eralan; their chieftain gloats over a stolen urn. Slay the orc chieftain and bring the urn back to the Prior.";
    }
    if (dsw(0x27D8 + 2 * 2) != dsw(0x2558)) {
        if (holding(2)) return has(0x1B) ? "The Regent's hall in Eralan, the Regent waiting. Bring the Tablet to the Regent in Eralan."
                                         : "An old man of Rhyder, bent over his stick, who remembers the High King. Ask the old man in Rhyder of the High King, then take the Tablet to the Regent.";
        if (dsb(0x2E70 + 0x00) != 14) return "The Regent of Eralan on his throne, looking for someone he can trust. Go to Eralan's castle and speak with the Regent.";
        if (gBld[0x6D0 + 0x8E] == 0x29) return "A dark stair, open in the cellar of the Ganestor tavern. Go down it, through the tunnel into the Warden's castle, and take the Tablet.";
        if (has(0x24)) return "Smitty the barkeep of Ganestor, wiping a mug, glancing at his cellar door. Ask Smitty about the tunnel - there is a lever below.";
        if (has(0x22)) return "A serf of Ganestor named Barton, who once saw someone slip into the castle unseen. Ask Barton about the secret way.";
        return "Townsfolk of Ganestor whispering of a secret way into the Warden's castle. Find the serf of Ganestor who speaks of it, and listen.";
    }
    if (!(questFlags() & 0x40)) return holding(11) || gHome[0x35] == 255
        ? "Warden Heidric in his castle at Ganestor, reaching for the scroll you carry. Take the scroll to the Warden."
        : "An old man in black alone in a house near Lankwell, across an old stone bridge: the assassin. Find him.";
    if (gHome[0x3B] != 94) return holding(1)
        ? "The Warden of Ganestor reading a note, his face darkening. Show the Warden the spy's note."
        : "One of the Warden's guards slipping away from his post about midday, a folded note in his hand. Watch the guards of Ganestor around midday, and take the note from the spy.";
    int s44 = dsw(0x27D8 + 2 * 44);
    if (s44 == dsw(0x254A)) return "The Prince of Ganestor, a captive behind a locked door near Hampton. The green key opens his prison: free the Prince.";
    if (s44 == dsw(0x254C)) {
        if (holding(9)) return "Crumbling ruins in the desert, and a Lyche among them. Take the holy water into the desert ruins and use it on the Lyche.";
        return holderOf(9) == 0x2B ? "Friar Kaine of Rhyder, with a flask of holy water. Go to the friar in Rhyder for the holy water."
                                   : "A lonely tower north of this very forest, and its stair climbing out of the world. Climb Irial's tower and speak with the Archmage.";
    }
    if (s44 == dsw(0x2550) && !holding(5) && holderOf(5) == 0x10) return "The Archmage Irial among the stars, holding out a key. Go back up the tower's stair to Irial.";
    if (!holding(7) && !holding(10) && !holding(8)) return "The blasted crater in the west, and far beneath it a chime. Go down below the crater and bring the chime back.";
    if (holding(10)) return "The Grey Abbot in his temple, and the crystal sphere breaking at his feet. Take the sphere to the Temple of Zangor and use it on the Grey Abbot.";
    return "A prisoner in the cells of the Temple of Zangor, once one of the Abbot's own. Find him in the temple: he knows how the Grey Abbot can be beaten.";
}
// Far off in the Dark Forest, nooks that lead out to open land (TOL_DEADENDS: the main region).
static const int WAKE[8][2] = {{205, 255}, {247, 203}, {375, 203}, {487, 323}, {503, 139}, {615, 259}, {391, 523}, {567, 331}};
static bool heroFits(int cx, int cy) {
    for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) if (classAt(cx + i, cy + j) != 0) return false;
    return true;
}
static void poolWake() {
    gPoolSleep = false;
    const int* w = WAKE[rand() % 8];
    int bx = w[0], by = w[1];
    for (int r = 0; r <= 12 && !heroFits(bx, by); ++r)   // (the nook itself, or the nearest spot a hero fits)
        for (int j = -r; j <= r; ++j) for (int i = -r; i <= r; ++i)
            if (std::max(std::abs(i), std::abs(j)) == r && heroFits(w[0] + i, w[1] + j) && !heroFits(bx, by)) { bx = w[0] + i; by = w[1] + j; }
    gInside = -1; gFloor = 0; gDungeon = false;
    gPlayer.x = bx * 8 + 4; gPlayer.y = by * 8 + 4; gPlayer.dir = 2; gSector = -1;
    gHour = (gHour + 6) % 16; gTicks -= gTicks % 1024;
    for (auto& a : gAct) if (a.used && a.mode == 1) a.used = false;
    say("You wake with a start among dark, unfamiliar trees. The pool is nowhere to be seen - and the sun has moved a long way.");
}
static void choosePool(int yes) {
    gChoices.clear();
    if (!yes) return;
    int g = gPlayer.gold;
    gPlayer.gold -= 25; noteMoney(g, gPlayer.food);
    Music::sfx(14);
    dustAt(POOL_X * 8 + 4, POOL_Y * 8 + 4, 18, EGA16[11], 8);
    int r = gPoolForce >= 0 ? gPoolForce : rand() % 100;
    std::string t = "The coins sink, glinting, and the water stirs. ";
    if (r < 25) {   // a gift from the water
        int id;
        if (r < 5 && !heldObject(WARP_SCROLL)) { id = WARP_SCROLL; gUsesWarp = 0; }
        else {
            std::vector<int> pick{13, 14, 15, 16};
            if (!heldObject(23)) pick.push_back(23);
            id = pick[rand() % pick.size()];
            if (id == 23) gUses23 = 0;
        }
        if ((int)gPlayer.objects.size() >= BAG_MAX) {
            dropObject(id, gPlayer.x >> 3, gPlayer.y >> 3, -1, 0);
            say(t + "Something floats up to the bank: " + objectName(id) + ". Your bag is full, so it lies at your feet.");
        } else {
            gPlayer.objects.push_back(id); setHolder(id, HOLDER_YOU);
            say(t + "Something floats up to the bank, and you fish it out: " + objectName(id) + ".");
        }
        Music::sfx(25);
    } else if (r < 50) {   // healing
        int before = gPlayer.hp; gPlayer.hp = 192; noteHp(before);
        Music::sfx(100); gHealGlow = 24;
        say(t + "A cool mist rises over you, and your wounds close." + (gPlayer.hp != before ? hpChange(before) : ""));
    } else if (r < 65) {   // a vision of your road
        Music::sfx(26);
        say(t + "The surface stills, and in it you see: " + questVision());
    } else if (r < 75) {   // a vision of the past
        Music::sfx(26);
        say(t + "The water darkens, and the past rises in it. " + PAST[rand() % 25]);
    } else if (r < 95) {   // a potion's power
        Music::sfx(100);
        switch (rand() % 4) {
            case 0: gHaste = 60; say(t + "Spray leaps up and over you. Your feet and your sword arm quicken."); break;
            case 1: gInvisible = 200 + rand() % 33; say(t + "A shimmer runs over your skin - and you can no longer see your own hands."); break;
            case 2: gMight = 60; say(t + "Warmth floods your arms. Your blows will land like hammer strokes for a while."); break;
            default: gWard = 60; say(t + "Your skin prickles and hardens like bark. Blows will glance off you for a while."); break;
        }
    } else {   // asleep, and elsewhere
        say(t + "The ripples go round and round... and round... your eyes grow heavy...");
        gPoolSleep = true; startNight();
    }
}
static bool nearPool() {
    return outdoors() && std::abs((gPlayer.x >> 3) - POOL_X) <= 4 && std::abs((gPlayer.y >> 3) - POOL_Y) <= 4;
}
static void usePool() {
    if (gPlayer.gold < 25) { say("Coins glint at the bottom of the pool. You haven't 25 gold to add to them."); return; }
    say("The water of the pool glimmers with a light of its own. Throw in 25 gold?");
    gChoices = {{"Yes, throw in 25 gold", 1}, {"No", 0}};
    gChoiceSel = 0; gChoiceFor = -5;
}

// ---- Every tick, every hour, every frame ----
static void poiTick();
static void poiHour(int hours);
static void forestTick() { brownieTick(); unicornTick(); poiTick(); }
static void forestHour(int hours) {
    brownieHour(hours);
    poiHour(hours);
    if (gUniState == 2 && gUniWait > 0) gUniWait = std::max(0, gUniWait - hours);
}
static void forestFrame(float dt) {   // real time, while the game runs
    if (gMight > 0) gMight = std::max(0.f, gMight - dt);
    if (gWard > 0) gWard = std::max(0.f, gWard - dt);
    for (auto& a : gAct) if (a.stun > 0) a.stun = std::max(0.f, a.stun - dt);
    for (auto& d : gDust_) { d.x += d.vx * dt * 10; d.y += d.vy * dt * 10; d.vy += dt * 2; d.life -= dt; }
    gDust_.erase(std::remove_if(gDust_.begin(), gDust_.end(), [](const Dust& d) { return d.life <= 0; }), gDust_.end());
    if (gBrowniePuff > 0) gBrowniePuff -= dt;
    if (gUniState == 1) {
        gUniFade += dt;
        if (rand() % 3 == 0) dustAt(UNI_X * 8 + 4 + gUniSide * gUniFade * 30, UNI_Y * 8, 1, rand() % 2 ? EGA16[15] : EGA16[13], 10);
        if (gUniFade >= 1.2f) { gUniState = 2; gUniWait = 2; }
    }
}

// ---- Drawing ----
static void forestPix(int x, int y, const char* const* rows, int h, bool flip, int keepEvery = 0, int seed = 0) {
    for (int j = 0; j < h; ++j) {
        int w = (int)strlen(rows[j]);
        for (int i = 0; i < w; ++i) {
            char ch = rows[j][flip ? w - 1 - i : i];
            if (ch == '.') continue;
            if (keepEvery && ((i * 7 + j * 13 + seed) % 8) < keepEvery) continue;   // fading away
            int c = ch == 'W' ? 15 : ch == 'g' ? 7 : ch == 'k' ? 0 : ch == 'Y' ? 14 : ch == 'm' ? 13 : ch == 'p' ? 5 : ch == 'c' ? 11 : 8;
            put(x + i, y + j, EGA16[c]);
        }
    }
}
static void drawForestBelow() {   // the pool, the brownie, the unicorn: on the ground, under the people
    if (gInside >= 0 || gDungeon || gOtherDim) return;
    float t = gWorldAnim / 18.f;
    // The pool: a ring of stones round glimmering water, sparks of light rising off it.
    {
        int cx = POOL_X * 8 + 4 - int(gCamX), cy = POOL_Y * 8 + 4 - int(gCamY);
        if (cx > -40 && cy > -40 && cx < viewW() + 40 && cy < viewH() + 40)
            for (int dy = -13; dy <= 13; ++dy)
                for (int dx = -14; dx <= 14; ++dx) {
                    float e = dx * dx / 196.f + dy * dy / 169.f;
                    if (e > 1) continue;
                    uint32_t c;
                    if (e > 0.72f) c = ((dx * 3 + dy * 5) & 7) < 2 ? EGA16[8] : ((dx + dy) & 1) ? EGA16[7] : EGA16[8];   // stones
                    else {
                        float w = std::sin(std::sqrt(float(dx * dx + dy * dy)) * 0.9f - t * 3);
                        c = w > 0.75f ? EGA16[11] : e > 0.45f ? EGA16[1] : EGA16[9];
                        if (((dx * 13 + dy * 7 + int(t * 6)) % 37) == 0) c = EGA16[15];
                    }
                    put(cx + dx, cy + dy, c);
                }
        if (cx > -40 && cy > -40 && cx < viewW() + 40 && cy < viewH() + 40)
            for (int k = 0; k < 4; ++k) {   // motes of light drifting up
                float ph = std::fmod(t * 0.6f + k * 0.25f, 1.f);
                int mx = cx + int(std::sin(k * 2.1f + t) * 8), my = cy - int(ph * 22);
                put(mx, my, k % 2 ? EGA16[13] : EGA16[11]);
            }
    }
    // The brownie: a villager half the size, all in brown.
    if (gBrownieHere) {
        int type = tab("rolltype", 12, 49);
        Actor tmp; tmp.type = type; tmp.anim = gTypes[std::min(type, 70)].anim; tmp.dir = 2; tmp.step = int(t * 2) % 2;
        int f = actorFrame(tmp);
        if (f >= 0 && f < (int)gSprites.size()) {
            const Fig& fg = gSprites[f];
            int ox = BROWNIE_X * 8 + 4 - fg.w / 4 - int(gCamX), oy = BROWNIE_Y * 8 + 8 - fg.h / 2 - int(gCamY);
            for (int j = 0; j < fg.h / 2; ++j)
                for (int i = 0; i < fg.w / 2; ++i) {
                    int v = fg.px[(2 * j) * fg.w + 2 * i];
                    if (v & 1) continue;
                    int c = (v & 2 ? 6 : 0) | (v & 4 ? 1 : 0) | (v & 8 ? 6 : 0);
                    put(ox + i, oy + j, c == 6 ? 0xFFC89060 : c == 7 ? EGA16[6] : EGA16[c & 15]);
                }
        }
    }
    // The unicorn: white, a golden horn, a pink mane; fading into the trees as you come near.
    if (gUniState < 2) {
        static const char* U[18] = {
            "......................Y.",
            ".....................Y..",
            "................mm..YY..",
            "...............mmmkkW...",
            "..............mmmkWWWk..",
            ".............mmmkWWkWWk.",
            ".............mmkWWWWWWWk",
            "............mmkWWWkkkkk.",
            "...........mmkWWWk......",
            "..kkkkkkkkkkkWWWWk......",
            ".kWWWWWWWWWWWWWWWk......",
            "mkWWWWWWWWWWWWWWgk......",
            "mkWWWWWWWWWWWWWWgk......",
            "m.kWWWWWWWWWWWWgk.......",
            "m..kWgkkkkkkkWgk........",
            "...kWk.......kWk........",
            "...kWk.......kWk........",
            "...kgk.......kgk........"};
        bool flip = gUniState == 1 ? gUniSide < 0 : (gPlayer.x >> 3) < UNI_X;   // facing you; then away
        int ox = UNI_X * 8 + 4 - 12 - int(gCamX) + (gUniState == 1 ? int(gUniSide * gUniFade * 30) : 0);
        int oy = UNI_Y * 8 + 6 - 18 - int(gCamY) - (gUniState == 0 ? int(std::sin(t * 2) > 0.9f) : 0);
        int fade = gUniState == 1 ? std::min(8, int(gUniFade / 1.2f * 9)) : 0;
        forestPix(ox, oy, U, 18, flip, fade, int(t * 20));
        if (gUniState == 0 && int(t * 3) % 5 == 0) put(ox + (flip ? 1 : 22), oy, EGA16[15]);   // the horn glints
    }
}
static void drawForestAbove() {   // dust, and stars round the stunned
    for (auto& d : gDust_) {
        int x = int(d.x - gCamX), y = int(d.y - gCamY);
        int r = d.life > 0.45f ? 2 : d.life > 0.2f ? 1 : 0;   // a puff, thinning out
        for (int j = -r; j <= r; ++j) for (int i = -r; i <= r; ++i) if (std::abs(i) + std::abs(j) <= r) put(x + i, y + j, d.c);
    }
    float t = gWorldAnim / 18.f;
    for (auto& a : gAct) {
        if (!a.used || a.stun <= 0 || !sameRoom(a)) continue;
        int cx = a.x + 12 - int(gCamX), cy = a.y - 6 - int(gCamY);
        for (int k = 0; k < 3; ++k) {
            float ang = t * 8 + k * 2.094f;
            int sx = cx + int(std::cos(ang) * 8), sy = cy + int(std::sin(ang) * 2.5f);
            uint32_t c = EGA16[14];
            put(sx, sy, c); put(sx - 1, sy, c); put(sx + 1, sy, c); put(sx, sy - 1, c); put(sx, sy + 1, c);
        }
    }
}
