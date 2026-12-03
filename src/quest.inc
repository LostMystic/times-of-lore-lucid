// The quest and the conversations, as LORE.EXE runs them (included at the end of gameplay.inc).
// The game's own data segment (world/ds.bin) is kept and changed here just as the original
// changes it: dialog slots ds:2E70, speech flags ds:2EFE, the string pointers ds:27D8 (into
// CONVERSE.DAT, loaded at ds:CF7A, or the EXE's own strings), building keys ds:2E59, object
// holders ds:2D5E, the quest flags ds:2E6E. All text comes from the player's own game files.

static std::vector<uint8_t> gDS, gConvRaw, gEndRaw;
static std::vector<int> gTopics;                 // what you can ask about (ids into the name table)
static int gPendKind = 7, gPendItem = 0, gPendActor = -1, gPendPrice = 0;   // ds:1BA2..1BA5
static int gTalkCool[MAX_ACTORS], gSpeakCool = 0;   // ds:4C46[], ds:55B2
static int gRound = 0;                           // the person whose turn it is to speak up
static int gInvisible = 0;                       // the circlet: ticks you cannot be seen
static bool gDungeon = false;                    // ds:ECC1: below ground
static uint32_t gThanked = 0;                    // which first thanks have been said (saved)
static int gUses22 = 0, gUses23 = 0;             // the green scroll's and red potion's uses
static bool gEnding = false;

static int dsb(int o) { return o >= 0 && o < (int)gDS.size() ? gDS[o] : 0; }
static int dsw(int o) { return dsb(o) | dsb(o + 1) << 8; }
static void setb(int o, int v) { if (o >= 0 && o < (int)gDS.size()) gDS[o] = uint8_t(v); }
static void setw(int o, int v) { setb(o, v & 255); setb(o + 1, (v >> 8) & 255); }
static int questFlags() { return dsb(0x2E6E); }
static void setQuestFlags(int v) { setb(0x2E6E, v); }

// A string of the game: one in CONVERSE.DAT (as loaded at ds:CF7A) or in the EXE's data.
static std::string gameText(int ptr) {
    const uint8_t* p = nullptr;
    size_t n = 0;
    if (ptr >= 0xCF7A && size_t(ptr - 0xCF7A) < gConvRaw.size()) { p = &gConvRaw[ptr - 0xCF7A]; n = gConvRaw.size() - (ptr - 0xCF7A); }
    else if (ptr > 0 && size_t(ptr) < gDS.size()) { p = &gDS[ptr]; n = gDS.size() - ptr; }
    std::string out;
    for (size_t i = 0; i < n && p[i]; ++i) {
        unsigned char c = p[i];
        if (c == '_' || c == '{') continue;          // soft hyphens, paragraph marks
        out += c >= 32 && c < 127 ? char(c) : ' ';
    }
    std::string t;                                   // tidy the spaces
    for (char c : out) if (!(c == ' ' && (t.empty() || t.back() == ' '))) t += c;
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t;
}
static std::string ptrText(int slot) { return gameText(dsw(slot)); }   // ptr[ds:slot]
static std::string lineText(int n) { return gameText(dsw(0x27D8 + 2 * n)); }   // CONVERSE string n, as it stands now
static std::string thingName(int id) { return ptrText(0x23E6 + 2 * id); }   // object or topic name
static bool heldObject(int id);
static int holderOf(int id) { return id >= 24 ? (heldObject(id) ? 0x70 : 0xFF) : dsb(0x2D5E + id); }
static void setHolder(int id, int v) {
    if (gActive != 0 && (id == 6 || id == 20 || id == 21)) return;   // (co-op) a joined player's own boots, dagger, axe: copies
    if (id < 24) setb(0x2D5E + id, v);
}
// (Co-op) What only the one who began the game may take: the tale's own things.
static bool questThing(int id) { return id <= 5 || (id >= 7 && id <= 12) || id == PELT; }
static const int HOLDER_YOU = 0x70, HOLDER_NOWHERE = 0x7F;

static void loadQuest() {
    gDS = pakFile("world/ds.bin");
    gConvRaw = pakFile("world/converse.raw");
    gEndRaw = pakFile("world/endgame.raw");
}

// A new game: the data segment as the EXE has it, with the start's one change (cs:505), and the
// objects that lie on the ground where the original puts them (ds:2D76/2DA6/2E06/2E1E).
// The things the map edits place (dungeon treasure): on the ground unless taken (gTaken).
struct PlacedObject { int cx, cy, id; };
static const std::vector<PlacedObject>& placedObjects();   // (editor.inc)
static void placeEditObjects() {
    auto& po = placedObjects();
    if (gTaken.size() < po.size()) gTaken.resize(po.size(), 0);
    for (int i = 0; i < (int)po.size(); ++i) {
        if (gTaken[i]) continue;
        bool there = false;
        for (auto& g : gGround) if (g.id == po[i].id && g.x == po[i].cx && g.y == po[i].cy) there = true;
        if (!there) gGround.push_back({po[i].id, po[i].cx, po[i].cy, -1, 0});
    }
}
static int questFlagsNow() { return questFlags(); }
static void questNewGame() {
    gCircletWait = 0; gGiantDead = false; gPeltBlessed = false; gUsesWarp = 0; gThanked = 0;
    gSlain.clear(); gTaken.clear();
    gDS = pakFile("world/ds.bin");
    gB64 = pakFile("world/block64.bin");      // the land as stored: passages shut, the lever up
    gBld = pakFile("world/building.bin");
    setw(0x27D8 + 2 * 51, dsw(0x252E));
    gTopics = {0x18};
    gPendKind = 7; gPendActor = -1;
    gSpeakCool = 0; gInvisible = 0; gDungeon = false; gUses22 = gUses23 = 0; gEnding = false;
    for (int& c : gTalkCool) c = 0;
    gGround.clear();
    for (int id = 0; id < 24; ++id) {
        int x = dsw(0x2D76 + 2 * id), y = dsw(0x2DA6 + 2 * id), b = dsb(0x2E06 + id), f = dsb(0x2E1E + id);
        if (holderOf(id) == 0xFF && x < 2048 && y < 2048)
            gGround.push_back({id, x, y, b == 0xFF ? -1 : b, b == 0xFF ? 0 : f});
    }
    placeEditObjects();
}

static void addTopic(int t) {
    if (t < 0 || t >= 0x29 || std::find(gTopics.begin(), gTopics.end(), t) != gTopics.end()) return;
    gTopics.push_back(t);
    Music::sfx(22);
}
static void removeTopic(int t) { gTopics.erase(std::remove(gTopics.begin(), gTopics.end(), t), gTopics.end()); }

static void giveToPlayer(int id) {   // a character hands you something (ds:EC7E)
    gPlayer.objects.push_back(id);
    setHolder(id, HOLDER_YOU);
    gPlayer.score += 8000;
    Music::sfx(25);
}

// The original frames every exchange (cs:A604, cs:ABAE): what you say ("you say to the *," and
// your words), then how they answer ("the * says," and theirs); * is the person, # the topic.
static std::string gYouSaid;   // your side of it, shown with the answer
// A conversation: the game stands still while it lasts. Its text (what was said last) and the
// replies you can give sit together; long text is read a page at a time.
static int gConvSlot = -1;
static std::string gConvText;
static int gConvPage = 0;
static bool inConversation() { return gConvSlot >= 0; }
// The conversation's text in pages: lines of `cols`, `rows` to a page.
static std::vector<std::string> convLines(int cols) { return wrap(gConvText, cols); }
static int gConvCols = 70, gConvRows = 7;
static bool convMorePages() { return (gConvPage + 1) * gConvRows < (int)convLines(gConvCols).size(); }
static std::string fillIn(std::string t, const std::string& who, const std::string& topic = "") {
    for (size_t i; (i = t.find('*')) != std::string::npos;) t.replace(i, 1, who);
    for (size_t i; (i = t.find('#')) != std::string::npos;) t.replace(i, 1, topic);
    return t;
}
static std::string whoName(const Actor& a) {
    std::string n = nameOf(a.type);
    if (!n.empty()) n[0] = (char)tolower(n[0]);
    return n;
}
static void youSay(int kind, int topic, int slot) {
    std::string words;
    if (kind == 6) words = ptrText(0x2486 + 2 * (rand() & 3));
    else if (kind == 4) words = ptrText(0x24BE);
    else if (kind == 5) words = ptrText(0x24C0);
    else words = fillIn(topic == 0x18 ? ptrText(0x24B8) : topic > 0x18 ? ptrText(0x24BA) : ptrText(0x24BC), "", thingName(topic));
    gYouSaid = fillIn(ptrText(0x24EA + 2 * (rand() & 3)), whoName(gAct[slot])) + " \"" + words + "\"";
}
static void speak(int slot, const std::string& text, bool smallTalk = false) {
    if (text.empty()) return;
    const Actor& a = gAct[slot];
    std::string intro = fillIn(ptrText(0x24C8 + 2 * (rand() & 3)), whoName(a));
    std::string words = smallTalk ? ptrText(0x24D0 + 2 * (rand() & 3)) + " " + ptrText(0x2536) + " " + text : text;
    std::string all = (gYouSaid.empty() ? "" : gYouSaid + "  ") + intro + " \"" + words + "\"";
    if (inConversation()) {   // what they say goes into the conversation, after anything already said
        gConvText = gConvText.empty() ? all : gConvText + "  " + all;
        gConvPage = 0;
    } else say(all);
    gYouSaid.clear();
    gTalkCool[slot] = gSpeakCool = 0xA0;
}

// A greeting just spoken may move the chain of Irial's lines (string 44) on (cs:B0F2).
static void greetingChain(int slot, int ptr) {
    if (ptr == dsw(0x252E)) {                       // the Prince has spoken: Irial has a task
        setw(0x27D8 + 2 * 44, dsw(0x254C));
        gHome[0x3B] = 255;
        setb(0x2FAD + 10, 0xFF);
    } else if (ptr == dsw(0x254C)) {
        setw(0x27D8 + 2 * 44, dsw(0x254E));
    } else if (ptr == dsw(0x2550)) {                // the Lyche is dead: Irial gives you the key
        giveToPlayer(5);
        setw(0x27D8 + 2 * 44, dsw(0x2552));
    }
    (void)slot;
}

static void dontKnow(int slot, int topic) {
    speak(slot, topic == 0x1B ? ptrText(0x2532) : ptrText(0x2574 + 2 * (rand() & 1)));
}

static void arrest() {   // a yes/no effect: taken away by the guards
    say(gameText(0x2ADC));
    gPlayer.hp = 0;
    gState = ST_DEAD;
    Music::sfx(15);
}
static void yesNoEffect(int e) {
    if (e == 0) setb(0x2E70 + 0x00, 14);
    else if (e == 1) arrest();
    else if (e == 2) setb(0x2E70 + 0x08, 8);
}

// The original's rumours (topic 0x18 to someone whose slot has flag bit 1). The original reads
// its sector table x-major here; that is kept.
static bool holding(int id);
static void originalRumour(int slot) {
    int idx = ((gPlayer.x >> 11) & 7) * 8 + ((gPlayer.y >> 11) & 7);
    int g = dsb(0x2180 + idx), mask = g == 0xFF ? dsb(0x2337) : dsb(0x2238 + g);
    if (!mask) { dontKnow(slot, 0x18); return; }
    int r;
    do r = rand() & 7; while (!(mask & (0x80 >> r)));
    // A rumour about what you have found or done (this port's own): they start to tell it, then see.
    std::string ack;
    switch (r) {
        case 0: if (gHome[0x43] == 255)
                    ack = "Have you heard about the dragon in the northern mountains? ...Ah, but they say it's dead now - slain in its own cave. "
                          "You've a scorched look about you. Was that you?";
                break;
        case 4: if (holding(6))
                    ack = bootsOn() ? "I've heard tell of magical boots in Treela... wait. Those boots. You fairly float across the ground in them - those are the ones, aren't they?"
                                    : "I've heard tell of magical boots in Treela... hold on, what's that in your pack? You found them!";
                break;
        case 5: if (gGiantDead)
                    ack = holding(PELT) ? "They say a great giant lives east of Rhyder... is that a giant's pelt you're carrying? By the stars - you killed it!"
                                        : "They say a great giant lived east of Rhyder - lived, mind. Word is someone slew it. Something tells me it was you.";
                break;
        case 6: if (holding(21))
                    ack = "A man from Lankwell boasted he knew about a magical axe... that wouldn't be it on your belt, would it? It would! Mind you don't drop it.";
                break;
        case 7: if (holding(22) || holding(WARP_SCROLL))
                    ack = "People say there's a magical scroll that can carry you about the kingdom... and here's you with a scroll tucked in your belt. Well, well.";
                break;
    }
    speak(slot, ack.empty() ? ptrText(0x2564 + 2 * r) : ack);
}

static const char* objectName(int id);
// ---- Thanks (this port's own) ----
// Once a deed is done, the people it touched say so: the first time you talk to them after, they
// thank you (or tell you what they heard); after that their small talk - and their answers about
// the matter - say how things are better now, instead of their old lines about the trouble.
enum Deed { D_CHIEF, D_URN, D_TABLET, D_ASSASSIN, D_PRINCE, D_LYCHE, D_GIANT, D_DRAGON };
struct Thanks { int type; Deed deed; int topic1, topic2; const char *first, *later; };
static const Thanks THANKS[] = {
    {0x0B, D_CHIEF, 0x1E, 0x1F,   // the woodsman
     "Was that you? Not an hour ago I heard the orcs howling and crashing off through the trees - they say their chieftain is dead. You have my thanks, friend.",
     "The forest is quiet again. I can fell a tree without looking over my shoulder, and that's thanks to you."},
    {0x06, D_URN, 0x1E, -1,       // Eralan's innkeeper
     "They say the Prior has his stones back - and that it was you who brought them out of the Dark Forest! Your next ale is on the house.",
     "Folk still talk of how you broke the orcs. Eralan sleeps easier for it."},
    {0x1E, D_TABLET, -1, -1,      // Smitty, at the Trollsbane
     "So the Tablet found its way home! I'd wager my tavern my old lever had a hand in it. Well done.",
     "Quiet times in Ganestor. The Warden still can't work out how you got in - and I'm not telling."},
    {0x17, D_TABLET, -1, -1,      // Barton
     "You did it, then - into the Warden's keep and out again with the Tablet! I'll keep the secret if you will.",
     "Ganestor's talked of nothing else for days. Not that anyone knows it was you."},
    {0x15, D_TABLET, -1, -1,      // the serf with the castle's secret
     "They say someone slipped into the Warden's castle and out again. I don't suppose... no, I never saw a thing.",
     "A fine day in Ganestor, friend. A fine day."},
    {0x2E, D_ASSASSIN, 0x1C, -1,  // the thug
     "The assassin's gone, and you're still breathing. I didn't think you had it in you.",
     "Business is slow since you saw off the assassin. Can't say I miss him."},
    {0x30, D_ASSASSIN, 0x1C, -1,  // the serf who knew where he lived
     "You found him, didn't you - the assassin? I'll sleep with my door unbarred tonight.",
     "No more knives in the dark, and it's thanks to you."},
    {0x1C, D_PRINCE, -1, -1,      // the Duke
     "You found the Prince! The realm owes you more than I can ever say.",
     "The Prince is safe, and the kingdom breathes again. I will not forget it."},
    {0x1A, D_LYCHE, -1, -1,       // the old man who knew of the Lyche
     "The Lyche is no more? Then the old tales were true - and you were braver than any of them.",
     "The desert is only sand and wind again. Thank you."},
    {0x2B, D_LYCHE, 0x09, -1,     // the friar
     "My holy water did its work, then - and your arm did the rest. Bless you.",
     "Go in peace, friend. The dead rest easier now."},
    {0x29, D_GIANT, -1, -1,       // Rhyder's innkeeper
     "The giant in the eastern hills is dead? Then the road is safe at last - and we know who to thank.",
     "Travellers come through from the east again. Rhyder owes you."},
    {0x2C, D_DRAGON, -1, -1,      // Rhyder's old man
     "They say the dragon in the northern cave has breathed its last. I never thought I'd live to hear it.",
     "No more smoke over the northern mountains. A wonder, and your doing."},
};
static const int N_THANKS = sizeof THANKS / sizeof THANKS[0];

static bool deedDone(Deed d) {
    switch (d) {
        case D_CHIEF: return gHome[0x33] == 255;
        case D_URN: return dsb(0x2E70 + 0x08) == 0xFF;
        case D_TABLET: return dsw(0x27D8 + 2 * 2) == dsw(0x2558);
        case D_ASSASSIN: return (questFlags() & 0x40) != 0;
        case D_PRINCE: { int s44 = dsw(0x27D8 + 2 * 44); return s44 == dsw(0x254C) || s44 == dsw(0x2550) || gHome[0x34] == 255; }
        case D_LYCHE: return gHome[0x34] == 255;
        case D_GIANT: return gGiantDead;
        case D_DRAGON: return gHome[0x43] == 255;
    }
    return false;
}
// What this person says now of a deed done: -1 nothing; else the THANKS entry (and whether first).
static int thanksFor(int type, bool& first) {
    for (int i = 0; i < N_THANKS; ++i)
        if (THANKS[i].type == type && deedDone(THANKS[i].deed)) { first = !(gThanked & (1u << i)); return i; }
    return -1;
}

// ---- Pointing the way (this port's own) ----
// One villager in five who knows nothing of a topic knows who does: someone in another town
// (named), or here in town, the very person and which way to go. Who knows a topic comes from the
// game's own answer tables: the characters whose lines answer it, or who sell it.
// The underground (the original's dungeons): the corner of the map west of x 256, rows 1024..1279.
static bool underground(int cx, int cy) { return cx < 256 && cy >= 1024 && cy < 1280; }
static int townOf(int cx, int cy, int range) {   // the nearest of the six towns, within range cells
    int best = -1, bd = range;
    for (int n = 0; n < 6; ++n) {
        int d = std::max(std::abs(dsw(0x1F58 + 2 * (10 + n)) / 8 - cx), std::abs(dsw(0x2044 + 2 * (10 + n)) / 8 - cy));
        if (d < bd) { bd = d; best = n; }
    }
    return best;
}
static bool slotAnswers(int s, int topic) {
    int v = dsb(0x2F67 + s);
    if (v < 0x80) return (dsb(0x2FF3 + v) & 0x7F) == topic;
    if (v != 0xFF)
        for (int k = v & 0x7F; k < 9; ++k) {
            if ((dsb(0x3001 + k) & 0x7F) == topic) return true;
            if (dsb(0x300A + k) >= 0x80) break;
        }
    int o = dsb(0x2F8A + s);
    if (o < 3 && (dsb(0x1BAC + o) & 0x1F) == topic) return true;
    int k = dsb(0x2F44 + s);   // their small talk brings it up
    if (k != 0xFF && dsb(0x2FE1 + k) == topic) return true;
    k = dsb(0x2E36 + s);       // or their greeting does
    return k != 0xFF && dsb(0x2FAD + k) == topic;
}
static std::string questHint();
static std::string lowerFirst(std::string t);
static std::string pointTheWay(const Actor& a, int topic) {
    if (topic == 0x18 || topic == 0x19 || topic == 0x1A) return "";
    unsigned key = a.seed ? a.seed : unsigned(a.type) * 2654435761u + unsigned(a.ax * 31 + a.ay);
    if ((key >> 3) % 5 != 0) return "";
    int who = -1, bestD = 1 << 30;
    for (int t = 0; t < 71; ++t) {
        int s = dsb(0x2E70 + t);
        if (s >= 35 || t == a.type || gHome[t] == 255 || gHome[t] >= 118 || !slotAnswers(s, topic)) continue;
        int d = std::abs(gLocs[gHome[t]].x - gPlayer.x) + std::abs(gLocs[gHome[t]].y - gPlayer.y);
        if (d < bestD) { bestD = d; who = t; }
    }
    if (who < 0) {   // nobody knows of that: then at least where the quest goes next
        std::string h = questHint();
        return h.empty() ? "" : "I couldn't say. But " + lowerFirst(h);
    }
    int hx = gLocs[gHome[who]].x / 8, hy = gLocs[gHome[who]].y / 8;
    if (underground(hx, hy)) return "";   // somewhere underground: not for village talk
    int theirs = townOf(hx, hy, 160), mine = townOf(gPlayer.x / 8, (gPlayer.y / 8) & 2047, 120);
    std::string what = thingName(topic);
    if (what.rfind("the ", 0) != 0) what = "the " + what;
    static const char* idk[3] = {"I couldn't tell you myself.", "That's beyond me, I'm afraid.", "Not something I know about."};
    std::string start = idk[(key >> 7) % 3];
    if (theirs >= 0 && theirs != mine)
        return start + " But they say someone in " + thingName(41 + theirs) + " knows about " + what + ".";
    if (theirs < 0) {   // out in the wilds: near which town
        int near = townOf(hx, hy, 4096);
        if (near != mine) return start + " But I've heard of someone out past " + thingName(41 + near) + " who knows about " + what + ".";
    }
    // Here in town: the person, and which way.
    int dx = hx - gPlayer.x / 8, dy = hy - ((gPlayer.y / 8) & 2047);
    std::string way;
    if (std::abs(dx) + std::abs(dy) < 12) way = "just about here";
    else {
        const char* ns = dy < -std::abs(dx) / 2 ? "north" : dy > std::abs(dx) / 2 ? "south" : "";
        const char* ew = dx > std::abs(dy) / 2 ? "east" : dx < -std::abs(dy) / 2 ? "west" : "";
        std::string dir = std::string(ns) + (*ns && *ew ? "-" : "") + ew;
        way = theirs < 0 ? "out to the " + dir + ", beyond the town" : "off to the " + dir + " of here";
    }
    return start + " But ask the " + nameOf(who) + ", " + way + ".";
}

// ---- Where the quest goes next (this port's own, for village gossip) ----
// From the quest's own state (who holds what, which lines have moved on), who you should see next:
// a character (type), or a place (cell) when it is somewhere rather than someone.
struct Goal { int type = -1, cx = -1, cy = -1; const char* what = ""; };
static bool holding(int id) { return std::find(gPlayer.objects.begin(), gPlayer.objects.end(), id) != gPlayer.objects.end(); }
static int typeWithSlot(int s) { for (int t = 0; t < 71; ++t) if (dsb(0x2E70 + t) == s) return t; return -1; }
static Goal questGoal() {
    Goal g;
    auto who = [&](int t) { g.type = t; return g; };
    auto at = [&](int x, int y, const char* w) { g.cx = x; g.cy = y; g.what = w; return g; };
    if (dsb(0x2E70 + 0x08) != 0xFF) {                                       // the Prior's stones
        if (holding(4) || dsb(0x2E70 + 0x08) == 0) return who(0x08);
        return who(0x33);
    }
    if (dsw(0x27D8 + 2 * 2) != dsw(0x2558)) {                               // the Regent's Tablet
        if (holding(2)) return std::find(gTopics.begin(), gTopics.end(), 0x1B) != gTopics.end() ? who(0x00) : who(0x2C);
        if (dsb(0x2E70 + 0x00) != 14) return who(0x00);
        // Into the Warden's castle: the secret way (a serf's tale), Barton (who saw it), Smitty's
        // tunnel and its lever; then the castle itself, where the Tablet lies.
        auto has = [](int t) { return std::find(gTopics.begin(), gTopics.end(), t) != gTopics.end(); };
        if (gBld[0x6D0 + 0x8E] == 0x29) return at(1901, 1398, "castle");   // the lever is pulled: in you go
        if (has(0x24)) return who(0x1E);                                     // the tunnel: Smitty
        if (has(0x22)) return who(0x17);                                     // the secret way: Barton
        return who(0x15);                                                    // the serf who knows of it
    }
    if (!(questFlags() & 0x40)) return holding(11) || gHome[0x35] == 255 ? who(0x24) : who(0x35);   // the assassin
    if (gHome[0x3B] != 94) return who(holding(1) ? 0x24 : 0x22);              // the spy's note
    int s44 = dsw(0x27D8 + 2 * 44);
    if (s44 == dsw(0x254A)) return who(0x3B);                                // the Prince
    if (s44 == dsw(0x254C)) {                                                // the Lyche
        if (holding(9)) return at(1096, 1170, "ruins");
        return who(holderOf(9) == 0x2B ? 0x2B : 0x10);
    }
    if (s44 == dsw(0x2550) && !holding(5) && holderOf(5) == 0x10) return who(0x10);   // Irial's key
    if (!holding(7) && !holding(10) && !holding(8)) return at(864, 925, "crater");    // the chime, below
    if (holding(10)) return who(0x36);                                       // the Grey Abbot
    return who(0x38);                                                        // the temple's prisoner
}
// Which way to go, said as a villager would: the town to head for, or here in town, who and where.
static std::string lowerFirst(std::string t) { if (!t.empty()) t[0] = (char)tolower((unsigned char)t[0]); return t; }
static std::string wayTo(int hx, int hy, const std::string& name) {
    int theirs = townOf(hx, hy, 160), mine = townOf(gPlayer.x / 8, (gPlayer.y / 8) & 2047, 120);
    int dx = hx - gPlayer.x / 8, dy = hy - ((gPlayer.y / 8) & 2047);
    const char* ns = dy < -std::abs(dx) / 2 ? "north" : dy > std::abs(dx) / 2 ? "south" : "";
    const char* ew = dx > std::abs(dy) / 2 ? "east" : dx < -std::abs(dy) / 2 ? "west" : "";
    std::string dir = std::string(ns) + (*ns && *ew ? "-" : "") + ew;
    bool near = std::abs(dx) + std::abs(dy) < 200;
    if (theirs >= 0 && theirs != mine && !near) return "Word is, your road leads to " + thingName(41 + theirs) + " next.";
    if (theirs < 0 && !near) return "Word is, your road leads out past " + thingName(41 + townOf(hx, hy, 4096)) + ", to the " + dir + " of here.";
    if (std::abs(dx) + std::abs(dy) < 12) return "If I were you, I'd have a word with " + name + ", right about here.";
    return "If I were you, I'd look for " + name + (theirs < 0 ? ", out to the " + dir + "." : ", off to the " + dir + " of here.");
}
static std::string questHint() {
    Goal g = questGoal();
    if (g.type >= 0) {
        if (gHome[g.type] == 255 || gHome[g.type] >= 118) return "";
        int hx = gLocs[gHome[g.type]].x / 8, hy = gLocs[gHome[g.type]].y / 8;
        if (underground(hx, hy)) return "";
        std::string n = nameOf(g.type);
        bool proper = !n.empty() && isupper((unsigned char)n[0]) && n != "Prior" && n != "Regent" && n != "Warden" && n != "Duke" && n != "Prince" && n != "Chieftain" && n != "Assassin";
        std::string name = proper ? n : "the " + n;
        if (g.type == 0x17) name = "Barton";                                   // (known by name in Ganestor)
        if (g.type == 0x1E) name = "Smitty, the barkeep of the Trollsbane";
        if (g.type == 0x15) name = "the serf who talks of a secret way into the castle";
        std::string w = wayTo(hx, hy, name);
        if (g.type == 0x22) w += " Best in the afternoon.";
        return w;
    }
    std::string w = g.what;
    std::string place = w == "ruins" ? "the old ruins in the desert" : w == "castle" ? "the way down in Smitty's cellar, to the Warden's castle" : "a blasted crater in the hills";
    return wayTo(g.cx, g.cy, place);
}

// The answer to what you said (cs:B028). kind: 6 chitchat, 1 a question about `topic`, 4 yes, 5 no.
static void reply(int kind, int topic, int slot) {
    Actor& a = gAct[slot];
    if (a.anim == 12) {   // asleep: only that, as it stands (it is not speech)
        gYouSaid.clear();
        std::string t = fillIn(ptrText(0x24C6), whoName(a));
        if (inConversation()) gConvText = t; else say(t);
        return;
    }
    youSay(kind, topic, slot);
    if (gInvisible > 0) { speak(slot, ptrText(0x24C4)); return; }
    if (a.mode == 1) { speak(slot, ptrText(0x24C2)); return; }          // in no mood to talk
    {   // a deed done that touched them: no more talk of the old trouble
        bool first = false;
        int k = thanksFor(a.type, first);
        if (k >= 0 && (kind == 6 || (kind == 1 && (topic == THANKS[k].topic1 || topic == THANKS[k].topic2)))) {
            speak(slot, first ? THANKS[k].first : THANKS[k].later);
            gThanked |= 1u << k;
            return;
        }
    }
    int s = dsb(0x2E70 + a.type);
    if (s >= 35) {   // no lines of their own: small talk is what folk are saying hereabouts
        if ((kind == 6 || topic == 0x18) && rand() % 5 == 0) {   // one in five: where the quest goes next
            if (std::string h = questHint(); !h.empty()) { speak(slot, h); return; }
        }
        if (kind == 6) { std::string r = rumourFor(a); speak(slot, r.empty() ? ptrText(0x24D0 + 2 * (rand() & 3)) : r); }
        else if (std::string p = pointTheWay(a, topic); !p.empty()) speak(slot, p);
        else dontKnow(slot, topic);
        return;
    }
    int flags = dsb(0x2EFE + s);
    if (kind == 6) {
        if (dsb(0x2E36 + s) != 0xFF) flags |= 0x90;
        if (dsb(0x2F21 + s) != 0xFF) flags |= 0x88;
        setb(0x2EFE + s, flags);
        int k = dsb(0x2F44 + s);
        if (k == 0xFF) { std::string r = rumourFor(a); speak(slot, r.empty() ? ptrText(0x24D0 + 2 * (rand() & 3)) : r); return; }
        speak(slot, lineText(21 + k), true);
        addTopic(dsb(0x2FE1 + k));
        return;
    }
    if (kind == 4 || kind == 5) {
        int k = dsb(0x2F21 + s);
        if (k == 0xFF || gPendActor != slot || gPendKind != 0) { dontKnow(slot, 0); return; }
        gPendKind = 7; gPendActor = -1;
        speak(slot, lineText((kind == 4 ? 7 : 14) + k));
        addTopic(dsb((kind == 4 ? 0x2FC5 : 0x2FD3) + k));
        yesNoEffect(dsb((kind == 4 ? 0x2FCC : 0x2FDA) + k));
        return;
    }
    // The Regent on the High King (this port's own): he keeps Valwyn's throne, and misses him.
    if (a.type == 0x00 && kind == 1 && topic == 0x1B) {
        speak(slot, "Valwyn? Twenty years I have held his throne in trust, and twenty years I have watched the road for him. "
                    "I would give much to see him home. Until he comes, Albareth needs its Powers gathered - not wishes.");
        return;
    }
    // A question about a topic.
    if (topic == 0x18) { if (flags & 2) originalRumour(slot); else dontKnow(slot, topic); return; }
    int v = dsb(0x2F67 + s);
    if (v < 0x80) {
        int k = v, t = dsb(0x2FF3 + k);
        if ((t & 0x7F) == topic) {
            speak(slot, lineText(58 + k));
            int add = dsb(0x2FFA + k);
            if (add < 0x80) addTopic(add);
            if (t & 0x80) removeTopic(topic);
            if (k == 0) { a.savedAnim = a.anim; a.savedMode = a.mode; a.mode = 1; removeTopic(0x1D); }   // the spy, found out
            if (k == 3) { giveToPlayer(11); gHome[0x35] = 255; }   // the assassin hands over his confession
            return;
        }
    } else if (v != 0xFF) {
        for (int k = v & 0x7F; k < 9; ++k) {
            int t = dsb(0x3001 + k), add = dsb(0x300A + k);
            if ((t & 0x7F) == topic) {
                speak(slot, lineText(65 + k));
                if (add != 0xFF && (add & 0x7F) < 0x29) addTopic(add & 0x7F);
                if (t & 0x80) removeTopic(topic);
                return;
            }
            if (add >= 0x80) break;
        }
    }
    int o = dsb(0x2F8A + s);   // something for sale?
    if (o < 3) {
        int item = dsb(0x1BAC + o) & 0x1F;
        if (item == topic && holderOf(item) == a.type) {
            // (This port) the boots and the axe cost twice the original's 77 and 95 gold: the
            // seller says so, his line's number made to match.
            int price = dsb(0x1BB0 + o) * (item == 6 || item == 21 ? 2 : 1);
            std::string line = gameText(dsw(0x1BA6 + 2 * o));
            std::string was = std::to_string(dsb(0x1BB0 + o));
            if (size_t at = line.find(was); at != std::string::npos) line.replace(at, was.size(), std::to_string(price));
            speak(slot, line);
            gPendKind = 3; gPendItem = item; gPendActor = slot; gPendPrice = price;
            return;
        }
    }
    dontKnow(slot, topic);
}

// People speak up as you come near (cs:B3EA, cs:B212, cs:B0F2): a greeting, a question, a
// repeated word - each once, until small talk with them sets them going again.
static void volunteerSpeech() {
    if (!gScroll.empty() || !gChoices.empty() || gInvisible > 0) return;
    auto p = peopleNear();
    if (p.empty()) return;
    int slot = p[gRound++ % p.size()];
    Actor& a = gAct[slot];
    int s = dsb(0x2E70 + a.type);
    if (s >= 35 || a.anim == 12 || a.mode == 1) return;
    if (s == 0 || s == 5 || s == 13 || s == 15 || s == 27) gTalkCool[slot] = gSpeakCool = 0;
    int flags = dsb(0x2EFE + s);
    if (!(flags & 0x80) || !(flags & 0x79)) return;
    if (gTalkCool[slot]) { gTalkCool[slot]--; if (gSpeakCool) gSpeakCool--; return; }
    if (gSpeakCool) { gSpeakCool--; return; }
    if (flags & 0x10) {
        int k = dsb(0x2E36 + s), ptr = dsw(0x27D8 + 2 * (34 + k));
        setb(0x2EFE + s, flags & ~0x10);
        speak(slot, lineText(34 + k));
        addTopic(dsb(0x2FAD + k));
        greetingChain(slot, ptr);
    } else if (flags & 0x08) {
        int k = dsb(0x2F21 + s);
        setb(0x2EFE + s, flags & ~0x08);
        speak(slot, lineText(k));
        gPendKind = 0; gPendActor = slot;
    } else if (flags & 0x01) {
        int k = dsb(0x2F44 + s);
        setb(0x2EFE + s, flags & ~0x81);
        if (k != 0xFF) { speak(slot, lineText(21 + k)); addTopic(dsb(0x2FE1 + k)); }
    }
}

// ---- Talking: the menu (cs:A474) ----
// gChoiceFor: the person; codes: 6 chitchat, 1 ask (opens the topics), 0 lodging, 2 provisions,
// 4 yes, 5 no, 8 buy; topics come back as 100 + topic; 200 + topic for the Tablet's question.
static void talkMenu(int slot);
static void guestTalk(int slot);
static void talkTo(int slot) {
    if (gActive != 0) { guestTalk(slot); return; }   // (co-op) the tale is the first player's
    Actor& a = gAct[slot];
    if (a.anim == 12) {   // asleep: the sleeping line and nothing else, no conversation
        gYouSaid.clear();
        say(fillIn(ptrText(0x24C6), whoName(a)));
        return;
    }
    gConvSlot = slot;
    gConvText.clear();
    gConvPage = 0;
    gScroll.clear();
    // What they were waiting to say: their greeting, then their question (yes or no) - unless what
    // it was about is done (then only their thanks).
    int s = dsb(0x2E70 + a.type);
    { bool f0 = false; if (s < 35 && thanksFor(a.type, f0) >= 0) setb(0x2EFE + s, dsb(0x2EFE + s) & ~0x18); }
    if (s < 35 && a.anim != 12 && a.mode != 1 && gInvisible <= 0) {
        int flags = dsb(0x2EFE + s);
        if (flags & 0x10) {
            int k = dsb(0x2E36 + s), ptr = dsw(0x27D8 + 2 * (34 + k));
            setb(0x2EFE + s, flags &= ~0x10);
            speak(slot, lineText(34 + k));
            addTopic(dsb(0x2FAD + k));
            greetingChain(slot, ptr);
        }
        if (flags & 0x08) {
            int k = dsb(0x2F21 + s);
            setb(0x2EFE + s, flags & ~0x08);
            speak(slot, lineText(k));
            gPendKind = 0; gPendActor = slot;
        }
    }
    bool first = false;
    int k = a.mode != 1 && gInvisible <= 0 ? thanksFor(a.type, first) : -1;
    if (k >= 0 && first) { speak(slot, THANKS[k].first); gThanked |= 1u << k; }
    talkMenu(slot);
}
static void talkMenu(int slot) {
    Actor& a = gAct[slot];
    if ((questFlags() & 1) && !(questFlags() & 4)) {   // the Tablet's one question
        setQuestFlags(questFlags() | 6);
        gChoices.clear();
        for (int t : gTopics) gChoices.push_back({thingName(t), 200 + t});
        gChoiceSel = 0; gChoiceFor = slot;
        say(ptrText(0x24A0));
        return;
    }
    gChoices.clear();
    if (gPendActor == slot && gPendKind == 0) {   // they asked you something: only yes or no, until answered
        gChoices.push_back({ptrText(0x24D8 + 2 * 4), 4});
        gChoices.push_back({ptrText(0x24D8 + 2 * 5), 5});
        gChoiceSel = 0; gChoiceFor = slot;
        return;
    }
    if (gPendActor == slot && gPendKind == 3 && gPendPrice <= gPlayer.gold && holderOf(gPendItem) == a.type)
        gChoices.push_back({ptrText(0x24D8 + 2 * 8) + " " + thingName(gPendItem), 8});
    gChoices.push_back({ptrText(0x24D8 + 2 * 6), 6});
    gChoices.push_back({ptrText(0x24D8 + 2 * 1), 1});
    if (gTypes[a.type].nameClass == 6 && gPlayer.gold >= 10) {
        gChoices.push_back({ptrText(0x24D8 + 2 * 0), 0});
        gChoices.push_back({ptrText(0x24D8 + 2 * 2), 2});
    }
    // The friar blesses the giant's pelt, once you have had his holy water.
    if (a.type == 0x2B && holding(PELT) && !gPeltBlessed && holderOf(9) != 0x2B)
        gChoices.push_back({"Ask him to bless the pelt", 600});
    // Something they are waiting for (one of the quest's hand-overs) that you carry: offer it.
    for (int r = 0; r < 4; ++r) {
        int id = dsb(0x3D6C + r);
        if (dsb(0x3D68 + r) == a.type && std::find(gPlayer.objects.begin(), gPlayer.objects.end(), id) != gPlayer.objects.end())
            gChoices.push_back({"Give " + std::string(objectName(id)), 400 + id});
    }
    gChoices.push_back({"Goodbye", 99});
    gChoiceSel = 0; gChoiceFor = slot;
}
static void endConversation() {
    if (!gConvText.empty() && gConvSlot >= 0) gConvText.clear();
    gConvSlot = -1;
    gChoices.clear();
}

static void tabletAnswer(int topic) {
    setQuestFlags(questFlags() & ~0x0A);
    std::string t = topic == 0x1B ? gameText(0x3B29) + ptrText(0x253C) : gameText(0x3B29) + ptrText(0x253E);
    if (topic == 0x1B) { addTopic(0x1C); setQuestFlags(questFlags() | 0x08); }
    if (inConversation()) gConvText = t; else say(t);
}

// ---- A night at the inn ----
// Fade to black (1.5 s), a short lullaby, then morning: health back, the day starting again, you
// standing by a bed in the inn, the journey saved; then the fade back in.
static float gNight = -1;
static const float NIGHT_DARK = 1.5f, NIGHT_WAKE = 3.3f, NIGHT_END = 4.6f;
static void startNight() { gNight = 0; Music::sfx(-1); }
static void poolWake();
static void forestPickedUp(int id);
static void wakeByBed() {
    { int before = gPlayer.hp; gPlayer.hp = 192; noteHp(before); }
    gCircletWait = std::max(0, gCircletWait - (5 - gHour + 16) % 16);   // the hours slept count
    forestHour((5 - gHour + 16) % 16);
    gHour = 5;
    gTicks -= gTicks % 1024;                         // the start of the hour
    if (gInside >= 0) {   // beside the nearest bed in this inn, on a spot you can walk away from
        const Building& b = gBuildings[gInside];
        const BuildingType& t = BTYPES[b.type];
        int bx0 = b.x, by0 = b.y, bw = t.w * 4, bh = t.h * 4;
        auto inB = [&](int x, int y) { return x >= bx0 && y >= by0 && x < bx0 + bw && y < by0 + bh; };
        auto open = [&](int x, int y) { int c = classAt(x, y); return inB(x, y) && c != 1 && c != 6; };
        // A hero standing at a cell (its centre) covers 4x4 cells, from one up and left (boxClass);
        // from a spot, can one walk to stairs or a door?
        auto fits = [&](int x, int y) { for (int j = -1; j <= 2; ++j) for (int i = -1; i <= 2; ++i) if (!open(x + i, y + j)) return false; return true; };
        auto leads = [&](int sx, int sy) {
            if (!fits(sx, sy)) return false;
            std::vector<char> seen((size_t)bw * bh, 0);
            std::vector<std::pair<int, int>> q{{sx, sy}};
            seen[(sy - by0) * bw + (sx - bx0)] = 1;
            for (size_t k = 0; k < q.size(); ++k) {
                auto [x, y] = q[k];
                for (int j = -2; j <= 3; ++j) for (int i = -2; i <= 3; ++i) {
                    int c = classAt(x + i, y + j);
                    if (c == 2 || c == 3 || c == 4) return true;   // a door or stairs: the way out
                }
                static const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (auto& d : D) {
                    int nx = x + d[0], ny = y + d[1];
                    if (!inB(nx, ny) || seen[(ny - by0) * bw + (nx - bx0)] || !fits(nx, ny)) continue;
                    seen[(ny - by0) * bw + (nx - bx0)] = 1;
                    q.push_back({nx, ny});
                }
            }
            return false;
        };
        int was = gFloor, best = 1 << 30, bx = -1, by = -1, bf = was;
        for (int f = 0; f < t.levels; ++f) {
            gFloor = f;
            for (int y = by0; y < by0 + bh; ++y)
                for (int x = bx0; x < bx0 + bw; ++x) {
                    if (cellAt(x, y) != 305) continue;   // a bed (its foot)
                    int d0 = std::abs(x * 8 - gPlayer.x) + std::abs(y * 8 - gPlayer.y) + (f != was) * 4000;
                    if (d0 >= best) continue;
                    // the spots round the bed, nearest first: the first one that leads out
                    for (int r = 1; r <= 7 && (bx < 0 || d0 < best); ++r) {
                        bool got = false;
                        for (int j = 1 - r; j <= 1 + r && !got; ++j)
                            for (int i = 1 - r; i <= 1 + r && !got; ++i) {
                                if (std::max(std::abs(i - 1), std::abs(j - 1)) != r || r > 7) continue;
                                if (leads(x + i, y + j)) { best = d0; bx = x + i; by = y + j; bf = f; got = true; }
                            }
                        if (got) break;
                    }
                }
        }
        gFloor = was;
        if (bx >= 0) { gFloor = bf; gPlayer.x = bx * 8 + 4; gPlayer.y = by * 8 + 4; gPlayer.dir = 2; gSector = -1; }
    }
    for (auto& a : gAct) if (a.used && a.mode == 1) a.used = false;   // no one waiting to pounce
    saveGame();
}
static void updateNight(float dt) {
    if (gNight < 0) return;
    float was = gNight;
    gNight += dt;
    if (was < NIGHT_DARK && gNight >= NIGHT_DARK) Music::sfx(101);
    if (was < NIGHT_WAKE && gNight >= NIGHT_WAKE) { if (gPoolSleep) poolWake(); else wakeByBed(); }
    if (gNight >= NIGHT_END) gNight = -1;
}
static float nightDarkness() {   // 0 clear .. 1 black
    if (gNight < 0) return 0;
    if (gNight < NIGHT_DARK) return gNight / NIGHT_DARK;
    if (gNight < NIGHT_WAKE) return 1;
    return std::max(0.f, 1 - (gNight - NIGHT_WAKE) / (NIGHT_END - NIGHT_WAKE));
}
static void chooseInnNow(int what, int slot);
static void chooseInn(int what) {   // a pick from the talk menu (name kept from before)
    int slot = gChoiceFor;
    gChoices.clear();
    if (what == 99 || slot < 0 || slot >= MAX_ACTORS || !gAct[slot].used) { endConversation(); return; }
    gConvText.clear();
    gConvPage = 0;
    chooseInnNow(what, slot);
    if (gState != ST_PLAY && gState != ST_TOWN) { endConversation(); return; }   // e.g. taken away
    if (inConversation() && gChoices.empty()) talkMenu(slot);   // carry on talking
}
static void giveTo(int id, int slot);
static void chooseInnNow(int what, int slot) {
    if (what == 600) {   // the friar's blessing
        gPeltBlessed = true;
        gConvText = "The friar sprinkles the pelt and murmurs a prayer over it. \"Wear it in good faith, and may your arm be strong.\"";
        Music::sfx(100); gHealGlow = 24;
        return;
    }
    if (what >= 500 && what < 600) { giveTo(what - 500, slot); return; }   // yes, hand it over
    if (what >= 400 && what < 500) {   // would you like to give it? yes or no
        gConvText = "Would you like to give the " + whoName(gAct[slot]) + " " + objectName(what - 400) + "?";
        gChoices = {{ptrText(0x24D8 + 2 * 4), 500 + what - 400}, {ptrText(0x24D8 + 2 * 5), 98}};
        gChoiceSel = 0; gChoiceFor = slot;
        return;
    }
    if (what >= 200) { tabletAnswer(what - 200); return; }
    if (what >= 100) { reply(1, what - 100, slot); return; }
    switch (what) {
        case 0:   // a room: the night passes (fade out, a lullaby, morning by a bed), the journey saved
            if (gPlayer.gold < 10) return;
            { int g = gPlayer.gold, f = gPlayer.food; gPlayer.gold -= 10; noteMoney(g, f); }
            endConversation();
            startNight();
            return;
        case 2:
            if (gPlayer.food >= FOOD_MAX) { gConvText = "You can't carry any more provisions - you have " + std::to_string(FOOD_MAX) + " rations already."; break; }
            if (gPlayer.gold < 10) { gConvText = "You haven't the gold for provisions."; break; }
            if (gPlayer.gold >= 10 && gPlayer.food < FOOD_MAX) {
                int g = gPlayer.gold, f = gPlayer.food;
                gPlayer.gold -= 10; gPlayer.food++;
                noteMoney(g, f);
                if (!gModernUI) gConvText = moneyChange(g, f).substr(1);
            }
            break;
        case 8:   // buy what was offered
            if (gPendKind == 3 && gPendPrice <= gPlayer.gold && holderOf(gPendItem) == gAct[slot].type) {
                { int g = gPlayer.gold; gPlayer.gold -= gPendPrice; noteMoney(g, gPlayer.food); }
                gPlayer.objects.push_back(gPendItem);
                setHolder(gPendItem, HOLDER_YOU);
                removeTopic(gPendItem);
                gPendKind = 7; gPendActor = -1;
                gConvText = ptrText(0x2534);
            }
            break;
        case 1:   // ask about...: the topics you know
            for (int t : gTopics) gChoices.push_back({thingName(t), 100 + t});
            gChoices.push_back({"(never mind)", 98});
            gChoiceSel = 0; gChoiceFor = slot;
            break;
        case 98: break;   // back to the replies
        default: reply(what, 0, slot); break;
    }
}

// ---- Things: names, looking at them, taking, dropping, giving, using ----
static bool poiAct();
static bool poiPickUp(size_t i);
static void poiTaken(const GroundObject& o);
static const char* objectName(int id) {
    if (id == BOW) return "the bow";
    if (id == FISH) return "a fish";
    if (id == ARROWS) return "a bundle of arrows";
    if (id == PELT) return gPeltBlessed ? "the blessed pelt" : "the giant's pelt";
    if (id == WARP_SCROLL) return "the scroll of town warp";
    if (id == HOARD) return "a treasure hoard";
    if (id == POUCH) return "a small purse";
    static std::string names[24];
    if (id < 0 || id >= 24) return "something";
    if (names[id].empty()) names[id] = thingName(id);
    return names[id].c_str();
}
static std::string examineTextRaw(int id);
// A faint clue to what a thing does, after the original's description (this port's own words).
static const char* itemHint(int id) {
    switch (id) {
        case 3:  return "It is oddly hard to keep your eyes on it.";
        case 6:  return "They make no sound at all as you set them down.";
        case 7:  return "It hums very faintly, though nothing struck it.";
        case 9:  return "It glints clean and bright, even in shadow.";
        case 10: return "Something dark seems to drift inside it.";
        case 13: return "It smells of aloe and mint.";
        case 14: return "It smells faintly of honey and chamomile.";
        case 15: return "The runes are drawn in sharp, jagged strokes.";
        case 16: return "The ink is a deep red, and the parchment feels warm.";
        case 22: return "Some of the runes look like the names of places.";
        case 23: return "Tiny bubbles race up the glass and never stop.";
        default: return nullptr;
    }
}
static std::string examineText(int id) {
    if (id == BOW) return "A hunting bow of yew, well oiled. With nothing in reach of your sword, Fight looses an arrow (the axe flies first, if you have it). Arrows: " + std::to_string(gArrows) + ".";
    if (id == FISH) return "A fat river fish, fresh this morning. It would make a fine meal.";
    if (id == ARROWS) return "Five arrows, tied with twine.";
    if (id == WARP_SCROLL) return "The runes on it name the six towns. It looks good for a few readings.";
    if (id == HOARD) return "A heap of coins and trinkets, glinting in the dark.";
    if (id == POUCH) return "A small leather purse that clinks.";
    if (id == PELT) return gPeltBlessed ? "The thick blue pelt is warm, and seems to lend strength to your arm."
                                        : "A huge, coarse blue pelt. It smells of smoke and old caves.";
    std::string base = examineTextRaw(id);
    if (const char* h = itemHint(id)) base += "  " + std::string(h);
    if (id == 6 && gBootsMagic) base += "  Fine silver thread now runs through every seam. Worn out of doors, hold the action button and they will carry you like the wind.";
    return base;
}
static std::string examineTextRaw(int id) {
    int e = id;
    if (e == 5 || e == 12) e = 0;
    else if (e == 14 || e == 23) e = 13;
    else if (e == 16 || e == 22) e = 15;
    else if (e == 18) e = 17;
    if (id == 2 && (questFlags() & 8)) return gameText(0x3BAC) + gameText(0x3BE0);   // the Tablet, read
    return ptrText(0x24F2 + 2 * e);
}
static bool objectHere(const GroundObject& o) {
    int cx = gPlayer.x >> 3, cy = gPlayer.y >> 3;
    return o.building == gInside && (gInside < 0 || o.floor == gFloor) && std::abs(o.x - cx) <= 3 && std::abs(o.y - cy) <= 3;
}
static void revealSphere() {   // the sphere shows itself the first time you look nearby (cs:B624)
    for (auto& o : gGround)
        if (o.id == 10 && objectHere(o) && dsw(0x27A8 + 20) != 0x0D) { setw(0x27A8 + 20, 0x0D); Music::sfx(25); }
}

static void doTalk() {
    auto p = peopleNear();
    if (gFrog > 0) { say("Ribbit."); return; }
    if (p.empty()) { if (!poiAct()) say(msg("talk_nobody")); return; }
    talkTo(p[0]);
}

static void doExamine() {
    revealSphere();
    for (auto& o : gGround) if (objectHere(o)) { say(examineText(o.id)); return; }
    auto p = peopleNear();
    if (!p.empty()) { say(nameOf(gAct[p[0]].type) + "."); return; }
    if (poiAct()) return;
    if (!gPlayer.objects.empty()) { say(examineText(gPlayer.objects.back())); return; }
    say(msg("talk_nobody").empty() ? "" : "");
}

static void startEnding();

static void doPickUp() {
    revealSphere();
    for (size_t i = 0; i < gGround.size(); ++i) {
        GroundObject o = gGround[i];
        if (!objectHere(o)) continue;
        if (gActive != 0 && questThing(o.id)) { say(std::string("That is not yours to take - leave ") + objectName(o.id) + " for the one whose tale this is."); return; }
        if (poiPickUp(i)) return;   // arrows, the bow (poi.inc)
        if (o.id >= 25) {   // the dungeons' own things: marked taken for good
            auto& po = placedObjects();
            if (gTaken.size() < po.size()) gTaken.resize(po.size(), 0);
            for (int k = 0; k < (int)po.size(); ++k) if (po[k].id == o.id && po[k].cx == o.x && po[k].cy == o.y) gTaken[k] = 1;
        }
        if (o.id == HOARD || o.id == POUCH) {
            int g = gPlayer.gold, n = o.id == HOARD ? 150 + rand() % 51 : 20 + rand() % 11;
            gPlayer.gold += n; noteMoney(g, gPlayer.food);
            gGround.erase(gGround.begin() + i);
            Music::sfx(25);
            say(std::string("You gather ") + std::to_string(n) + " gold" + (o.id == HOARD ? " from the hoard!" : "."));
            return;
        }
        if (o.id == 19) {
            if (gPlayer.food >= FOOD_MAX) { say("You can't carry any more food - you have " + std::to_string(FOOD_MAX) + " rations already."); return; }
            gPlayer.food++; setHolder(19, HOLDER_NOWHERE);
        }
        else if (o.id == 17 || o.id == 18) { gPlayer.gold += 6 + rand() % 4; setHolder(o.id, HOLDER_NOWHERE); }
        else {
            if ((int)gPlayer.objects.size() >= BAG_MAX) { say(std::string("Your bag is full - you can't carry ") + objectName(o.id) + " as well. Drop something first."); return; }
            gPlayer.objects.push_back(o.id);
            setHolder(o.id, HOLDER_YOU);
        }
        gGround.erase(gGround.begin() + i);
        Music::sfx(o.id == 1 || o.id == 2 || o.id == 4 || o.id == 7 ? 25 : 12);
        say(std::string("You take ") + objectName(o.id) + ".");
        forestPickedUp(o.id);
        if (o.id == 2 && !(questFlags() & 1)) {   // the Tablet, the first time
            setQuestFlags(questFlags() | 1);
            say(gameText(0x3C89) + " " + gameText(0x3CC4) + " " + gameText(0x3CFC));
        }
        if (o.id == 8) startEnding();               // the medallion: the end of the tale
        return;
    }
}

static void dropHeld(int id) {
    auto it = std::find(gPlayer.objects.begin(), gPlayer.objects.end(), id);
    if (it == gPlayer.objects.end()) return;
    gPlayer.objects.erase(it);
    setHolder(id, 0xFF);
    dropObject(id, gPlayer.x >> 3, gPlayer.y >> 3, gInside, gFloor);
    if (id == 6) setQuestFlags(questFlags() & ~0x20);   // the boots come off
    Music::sfx(13);
    say(std::string("You set down ") + objectName(id) + ".");
}
static void doDrop() { if (!gPlayer.objects.empty()) dropHeld(gPlayer.objects.back()); }

// Giving (cs:C838): the thing always goes to them; four gifts move the quest on (ds:3D68/3D6C).
static void giveTo(int id, int slot) {
    if (gActive != 0) { say("They look past you, as if waiting for someone else."); return; }   // (co-op)
    Actor& a = gAct[slot];
    auto it = std::find(gPlayer.objects.begin(), gPlayer.objects.end(), id);
    if (it == gPlayer.objects.end()) return;
    gPlayer.objects.erase(it);
    setHolder(id, a.type);
    if (id == 6) setQuestFlags(questFlags() & ~0x20);
    int rule = -1, goldWas = gPlayer.gold;
    for (int r = 0; r < 4; ++r) if (dsb(0x3D68 + r) == a.type && dsb(0x3D6C + r) == id) rule = r;
    struct Note { int g; ~Note() { noteMoney(g, gPlayer.food); } } note{goldWas};   // a reward shows
    switch (rule) {
        case 0:   // the urn to the Prior: the Regent's castle opens
            setb(0x2E70 + 0x08, 0xFF); gHome[0x08] = 255;
            setb(0x2E59 + 0, 0xFF);
            setw(0x27D8 + 2 * 37, dsw(0x2556));
            gPlayer.gold += 149; gPlayer.score += 5000;
            Music::sfx(25);
            speak(slot, ptrText(0x2554));
            break;
        case 1:   // the Tablet to the Regent
            setw(0x27D8 + 2 * 2, dsw(0x2558));
            gPlayer.gold += 153;
            setw(0x27D8 + 2 * 44, dsw(0x254A));
            setb(0x2FAD + 3, 0x1C);
            speak(slot, ptrText(0x255A));
            break;
        case 2:   // the confession to the Warden: his castle opens; a spy is about
            setw(0x27D8 + 2 * 42, dsw(0x255C));
            addTopic(0x1D);
            setb(0x2E70 + 0x21, 3);
            setb(0x2E59 + 7, 0xFF);
            gPlayer.score += 9000;
            Music::sfx(25);
            setQuestFlags(questFlags() | 0x50);
            speak(slot, ptrText(0x255E));
            break;
        case 3:   // the spy's note to the Warden: the Prince is found
            setw(0x27D8 + 2 * 42, dsw(0x2562));
            gHome[0x3A] = 93; gHome[0x3B] = 94; gHome[0x3C] = 95;
            setb(0x2E70 + 0x1C, 25);
            gPlayer.score += 20000;
            Music::sfx(25);
            speak(slot, ptrText(0x2560));
            break;
        default:
            say(gameText(0x3D43) + objectName(id) + gameText(0x3D4A));
            break;
    }
}
static void doGive() {
    auto p = peopleNear();
    if (p.empty()) { say(msg("talk_nobody")); return; }
    if (!gPlayer.objects.empty()) giveTo(gPlayer.objects.back(), p[0]);
}

static void teleportTo(int n);
static void killNear(int type) {
    for (auto& a : gAct)
        if (a.used && a.type == type && sameRoom(a) && onScreen(a.x, a.y)) { killActor(a); return; }
}
static bool nearType(int type) {
    for (auto& a : gAct) if (a.used && a.type == type && sameRoom(a) && onScreen(a.x, a.y) && a.anim < 21) return true;
    return false;
}

// Using (cs:C442): each thing its own way.
static void useItem(int id) {
    if (id < 0) { eat(); return; }
    if (std::find(gPlayer.objects.begin(), gPlayer.objects.end(), id) == gPlayer.objects.end()) return;
    int before = gPlayer.hp;
    bool consumed = false;
    switch (id) {
        case WARP_SCROLL: {   // to any of the six towns, three times
            gChoices.clear();
            for (int n = 0; n < 6; ++n) gChoices.push_back({thingName(41 + n), 300 + n});
            gChoiceSel = 0; gChoiceFor = -4;
            return;
        }
        case PELT: say(gPeltBlessed ? "You draw the blessed pelt about your shoulders." : "You draw the pelt about your shoulders. It is heavy, and smells."); return;
        case 3:   // the circlet: unseen a while; then it rests three days before it works again
            if (gCircletWait > 0) {
                int days = (gCircletWait + 15) / 16;
                say(std::string("The circlet is dull and cold. It will need ") + (days > 1 ? std::to_string(days) + " more days" : "another day") + " to regain its power.");
                return;
            }
            gInvisible = 200 + rand() % 33;
            gCircletWait = 48;
            Music::sfx(25);
            say("You slip on the circlet, and fade from sight.");
            return;
        case 6:   // the boots: on, and you run twice as fast; Use again to take them off
            if (gActive != 0) {   // (co-op) a joined player's own pair
                gGuestBoots = !gGuestBoots;
                say(gGuestBoots ? std::string("You put on ") + objectName(id) + ". Your feet feel light as air!" : std::string("You take off ") + objectName(id) + ".");
                return;
            }
            if (questFlags() & 0x20) { setQuestFlags(questFlags() & ~0x20); say(std::string("You take off ") + objectName(id) + "."); }
            else { setQuestFlags(questFlags() | 0x20); say(std::string("You put on ") + objectName(id) + ". Your feet feel light as air!"); }
            return;
        case 9:   // holy water: only against the Lyche
            if (!nearType(0x34)) break;
            consumed = true; killNear(0x34);
            setw(0x27D8 + 2 * 44, dsw(0x2550));
            break;
        case 10:  // the sphere: only against the Grey Abbot
            if (!nearType(0x36)) break;
            consumed = true; killNear(0x36);
            break;
        case 13: gPlayer.hp = 192; consumed = true; break;
        case FISH: gPlayer.hp = std::min(192, gPlayer.hp + 5); consumed = true; gPlayer.satiety += 10; break;   // (the river fisherman's)
        case BOW: say("With nothing in reach of your sword, Fight looses an arrow from it. You have " + std::to_string(gArrows) + (gArrows == 1 ? " arrow." : " arrows.")); return;
        case 14: gPlayer.hp = std::min(192, gPlayer.hp + 48 + rand() % 33); consumed = true; break;
        case 15: Music::sfx(26); for (auto& a : gAct) if (a.used && sameRoom(a) && a.anim < 21) a.retreat = 100 + rand() % 32; consumed = true; break;
        case 16: Music::sfx(26); for (auto& a : gAct) if (a.used && sameRoom(a) && a.mode == 1 && a.type != 0x43) killActor(a); consumed = true; break;
        case 22: {   // the green scroll: away to one of six towns, three times
            gChoices.clear();
            for (int n = 0; n < 6; ++n) gChoices.push_back({thingName(41 + n), 300 + n});
            gChoiceSel = 0; gChoiceFor = -3;
            return;
        }
        case 23: {   // the red potion, five draughts: (this port) a minute 20% quicker on foot and with the sword
            gHaste = 60;
            Music::sfx(100);
            say("You drink of the red potion. Your feet and your sword arm quicken.");
            if (++gUses23 >= 5) { dropHeld(23); gGround.pop_back(); setHolder(23, HOLDER_NOWHERE); say("You drink of the red potion; it is the last of it. Your feet and your sword arm quicken."); }
            return;
        }
        default: break;
    }
    if (!consumed) { say(gameText(0x3D08) + objectName(id) + ptrText(0x252C)); return; }
    gPlayer.objects.erase(std::find(gPlayer.objects.begin(), gPlayer.objects.end(), id));
    setHolder(id, id >= 13 && id <= 19 ? HOLDER_NOWHERE : 0xFE);
    noteHp(before);
    if (gPlayer.hp > before) { Music::sfx(100); gHealGlow = 24; }
    say(std::string("You use ") + objectName(id) + "." + (gPlayer.hp != before ? hpChange(before) : ""));
}
static void doUse() {
    if (!gPlayer.objects.empty()) useItem(gPlayer.objects.back());
    else if (gPlayer.food > 0) eat();
}
static void chooseWarp(int n) {   // where the scroll of town warp takes you
    gChoices.clear();
    teleportTo(10 + n);
    if (++gUsesWarp >= 3) {
        auto it = std::find(gPlayer.objects.begin(), gPlayer.objects.end(), WARP_SCROLL);
        if (it != gPlayer.objects.end()) gPlayer.objects.erase(it);
        say("The scroll crumbles to dust.");
    }
}
static void chooseScroll(int n) {   // where the green scroll takes you
    gChoices.clear();
    teleportTo(10 + n);
    if (++gUses22 >= 3) {
        auto it = std::find(gPlayer.objects.begin(), gPlayer.objects.end(), 22);
        if (it != gPlayer.objects.end()) gPlayer.objects.erase(it);
        setHolder(22, 0xFE);
    }
}

// ---- Places: the teleport table (cs:5BA2: ds:1F58 x, ds:2044 y, ds:20CA building, ds:20DA facing) ----
static void teleportTo(int n) {
    if (n < 0 || n >= 16) return;
    gPlayer.x = dsw(0x1F58 + 2 * n); gPlayer.y = dsw(0x2044 + 2 * n);
    int b = dsb(0x20CA + n), f = dsb(0x20DA + n);
    gInside = b < (int)gBuildings.size() ? b : -1;
    if (f != 0xFF) gPlayer.dir = f & 3;
    gSector = -1;
    Music::sfx(25);
}

// The quest's clockwork, every tick: the spy's hours (ds:2E6E bit 0x10), the circlet wearing off.
static void questTick() {
    if (gInvisible > 0) gInvisible--;
    int h1 = holderOf(1);
    if (h1 == 0x22 || h1 == HOLDER_NOWHERE) {
        bool spy = (questFlags() & 0x10) && gHour >= 11 && gHour <= 15;
        setHolder(1, spy ? 0x22 : HOLDER_NOWHERE);
        if (questFlags() & 0x10) setb(0x2E70 + 0x22, spy ? 6 : 3);
    }
    (void)volunteerSpeech;   // (people speak when you talk to them)
}

// ---- The ending (cs:5392): picking up the medallion ----
static int gEndPage = -1;
static void startEnding() {
    gEnding = true;
    gEndPage = -1;   // first the score
    gState = ST_ENDING;
}
static void drawEnding();

static void endingKey(SDL_Keycode key) {
    bool dirKey = key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN;
    if (dirKey) return;
    if (++gEndPage > 4) { gEnding = false; gState = ST_TITLE; gSel = 0; }
}

// ---- Thrown weapons (cs:CDD2, cs:9FDC, cs:9D1C) ----
// With nothing at sword's reach, Fight throws the axe if you have it, else the dagger; it flies
// a cell a step (two steps a tick, one in the boots) toward a point 11 cells ahead, striking the
// first creature (the original's 17; 9 in this port for the axe, 3 for the dagger; never the dragon). The dagger lands where it stops; the axe slows, then
// comes back to your hand, landing only if a wall bars its way.
static const char* AXE_OUT = "1111110101010100100010001";   // its outward pace, a step at a time
static bool throwWeapon() {
    // The axe first; then the bow, while there are arrows (this port); then the dagger.
    int id = heldObject(21) ? 21 : heldObject(BOW) && gArrows > 0 ? ARROW_FLY : heldObject(20) ? 20 : -1;
    if (id < 0) return false;
    for (auto& t : gThrown) if (t.id == id) return false;   // that one is still in the air
    Thrown t;
    t.x = (gPlayer.x & ~7) + 4; t.y = (gPlayer.y & ~7) + 4;
    t.dir = gPlayer.dir; t.life = 1; t.id = id;
    t.tx = (gPlayer.x >> 3) + DX[gPlayer.dir] * 11; t.ty = (gPlayer.y >> 3) + DY[gPlayer.dir] * 11;
    if (id == ARROW_FLY) { t.tx = (gPlayer.x >> 3) + DX[gPlayer.dir] * 13; t.ty = (gPlayer.y >> 3) + DY[gPlayer.dir] * 13; gArrows--; }
    gThrown.push_back(t);
    gPlayer.swing = 2;
    gPlayer.cool = id == ARROW_FLY ? 8 : 10;
    Music::sfx(id == ARROW_FLY ? 17 : 18);
    return true;
}

static void landThrown(Thrown& t) {
    auto it = std::find(gPlayer.objects.begin(), gPlayer.objects.end(), t.id);
    if (it != gPlayer.objects.end()) gPlayer.objects.erase(it);
    setHolder(t.id, 0xFF);
    dropObject(t.id, t.x >> 3, t.y >> 3, gInside, gFloor);
    Music::sfx(14);
    t.life = -1;
}

static void updateThrown() {
    int steps = 2;   // (the original's 1 in the boots was only because its loop ran twice as fast)
    for (auto& t : gThrown) {
        for (int k = 0; k < steps && t.life > 0; ++k) {
            ++t.n;
            int cx = t.x >> 3, cy = t.y >> 3;
            if (!t.back) {
                if (t.id == 21 && t.n <= (int)strlen(AXE_OUT) && AXE_OUT[t.n - 1] == '0') continue;   // the axe tires
                int nx = cx + DX[t.dir], ny = cy + DY[t.dir];
                int c = classAt(nx, ny);
                bool stop = !(c == 0 || c == 5 || c == 6) || !inView(nx * 8 - 12, ny * 8 - 10);
                if (!stop) { t.x += DX[t.dir] * 8; t.y += DY[t.dir] * 8; }
                bool hit = false;
                for (auto& a : gAct)
                    if (a.used && sameRoom(a) && a.anim < 21 && a.type != 0x43 &&
                        std::abs(a.x + 12 - t.x) < 12 && std::abs(a.y + 12 - t.y) < 12) {
                        hurtActor(a, t.id == ARROW_FLY ? 5 : t.id == 20 ? 3 : 9);   // (the original's 17, halved in this port for the axe; the dagger 3, an arrow 5)
                        Music::sfx(2);
                        hit = true;
                        break;
                    }
                if (hit || stop || ((t.x >> 3) == t.tx && (t.y >> 3) == t.ty)) {
                    if (t.id == 20) { landThrown(t); break; }
                    if (t.id == ARROW_FLY) { t.life = -1; break; }   // spent
                    t.back = 1;   // the axe turns home
                }
            } else {   // back to wherever you stand now
                int px = gPlayer.x >> 3, py = gPlayer.y >> 3;
                if (cx == px && cy == py) { t.life = -1; break; }   // caught: it was in your hand all along
                int dx = (px > cx) - (px < cx), dy = (py > cy) - (py < cy);
                int c = classAt(cx + dx, cy + dy);
                if (!(c == 0 || c == 5 || c == 6) && std::max(std::abs(px - cx), std::abs(py - cy)) > 1) { landThrown(t); break; }
                t.x += dx * 8; t.y += dy * 8;
            }
        }
        if (t.n > 80 && t.life > 0) { if (t.id == ARROW_FLY) t.life = -1; else landThrown(t); }   // never lost in flight
    }
    gThrown.erase(std::remove_if(gThrown.begin(), gThrown.end(), [](const Thrown& t) { return t.life < 0; }), gThrown.end());
}

// (This port) The axe is never lost for good: once yours, if it lies anywhere (fallen short of a
// wall on its way back, left behind) for 30 seconds of play, it finds its way back to your bag.
static float gAxeAway = 0;
static void axeTick(float dt) {
    if (heldObject(21) || holderOf(21) != 0xFF) { gAxeAway = 0; return; }   // yours, or never was
    if ((gAxeAway += dt) < 30) return;
    gAxeAway = 0;
    for (size_t i = 0; i < gGround.size(); ++i) if (gGround[i].id == 21) { gGround.erase(gGround.begin() + i); break; }
    gPlayer.objects.push_back(21);
    setHolder(21, HOLDER_YOU);
    Music::sfx(14);
    say("Your axe comes flying back to you, and you catch it.");
}

// ---- Doors and passages of the quest (INTERACT, QUEST 2.6) ----
static bool inDungeon() { return gDungeon; }
static void pullLever() {
    bool open = gBld[0x6D0 + 0x8E] == 0x29;
    gBld[0x6D0 + 0x8E] = open ? 0x28 : 0x29;
    gBld[0x1B0 + 0x193] = open ? 0x2B : 0x29;
    Music::sfx(23);
}

// The dungeons' trap plates (cs:6B5A): 29 of them (x ds:26CC, y ds:26EA, both cells, y within the
// dungeon's 256 rows); each does ds:2708: with bit 7 a missile from just out of sight (0x80..0x83)
// or a sudden move elsewhere (0x84: ds:26C0/26C6 by ds:2726); else a wall becomes a way, or a way
// a wall (64BLOCKS entry 0x690 + ds:275A becomes ds:2744).
// A plate is stepped on (cell cx,cy): it is floor, and it goes off once as you step onto it (again
// only after you have been off it a while).
static int gPlateLast[29];
static bool trapPlate(int cx, int cy) {
    int px = cx, py = cy & 255;
    for (int i = 0; i < 29; ++i) {
        int tx = dsb(0x26CC + i), ty = dsb(0x26EA + i);
        if (std::abs(tx - px) > 2 || std::abs(ty - py) > 2) continue;
        bool fresh = gPlateLast[i] == 0 || (int)gTicks - gPlateLast[i] > 40;
        gPlateLast[i] = (int)gTicks;
        if (!fresh) return true;
        int act = dsb(0x2708 + i);
        if (act & 0x80) {
            int k = act & 0x3F;
            if (k == 4) {
                int j = dsb(0x2726 + i);
                if (j < 6) {
                    gPlayer.x = dsb(0x26C0 + j) * 8; gPlayer.y = dsb(0x26C6 + j) * 8 + 0x2000;
                    gSector = -1;
                    Music::sfx(6);
                }
            } else if (k < 3) {   // a bolt from the edge of sight (the view's own cells, you at 19,6)
                int sx = gPlayer.x + (dsw(0x3770 + 2 * k) - 19) * 8, sy = gPlayer.y + (dsw(0x3776 + 2 * k) - 6) * 8;
                int dx = gPlayer.x - sx, dy = gPlayer.y - sy;
                gMissiles.push_back({sx, sy, std::abs(dx) > std::abs(dy) ? (dx > 0 ? 1 : 3) : (dy > 0 ? 2 : 0), 60});
                Music::sfx(17);
            }
        } else {
            int at = 0x690 + dsb(0x275A + i), v = dsb(0x2744 + i);
            if (at < (int)gB64.size() && gB64[at] != v) { gB64[at] = uint8_t(v); Music::sfx(23); }
        }
        return true;
    }
    return false;
}

static int doorRule(int cx, int cy, int d) {
    auto near = [&](int x, int y) { return std::abs(cx - x) <= 2 && std::abs(cy - y) <= 2; };
    if (gDungeon && gInside < 0) return trapPlate(cx, cy) ? 1 : 0;
    if (gInside < 0) {
        if (near(864, 925)) {   // the blasted spot: down, with Irial's key
            if (!heldObject(5)) { say(gameText(0x369F)); return 0; }
            say(gameText(0x36B6)); teleportTo(2); gDungeon = true; return 2;
        }
        if (near(1096, 1170)) { say(gameText(0x36B6)); teleportTo(3); gDungeon = true; return 2; }   // the ruins
        return 0;
    }
    int type = gBuildings[gInside].type;
    // The tunnel's lever (cs:6C10), in the tavern's cellar: it turns a wall of the cellar and one
    // of the Warden's castle's lowest floor into stairs (BUILDING bytes type 9 +0x8E, type 7
    // +0x193 become tile 0x29), and back again. The stairs lead through (stairsRule).
    if (type == 9 && gFloor == 2) { pullLever(); return 0; }
    if (type == 9) return 1;
    if (type == 11) return heldObject(12) ? 1 : 0;             // the Prince's prison: the green key
    if (type == 12 && gFloor == 2 && std::abs(cx - 1880) <= 3) {   // the temple's door: the white key (cs:6C56)
        if (!heldObject(0)) { say(gameText(0x377C)); return 0; }
        if (gBld[0x850 + 0x101] != 0x17) {
            say(gameText(0x3793));
            gBld[0x850 + 0x101] = 0x17; gBld[0x850 + 0x102] = 0x19;
            Music::sfx(23);
        }
        return 0;
    }
    (void)d;
    return 0;
}
// Stairs that lead elsewhere: down from a top floor (the tavern tunnel / the castle's way back),
// and the way up out of the deeps.
static bool stairsRule(bool up) {
    if (gDungeon && gInside < 0 && up) {
        teleportTo((gPlayer.x & 0xFF00) == 0x300 ? 4 : 5);
        gDungeon = false;
        return true;
    }
    if (gOtherDim) {   // any stairs there: back to the tower (teleport 8)
        gOtherDim = false;
        teleportTo(8); gFloor = BTYPES[gBuildings[gInside].type].levels - 1;
        Music::sfx(10);
        return true;
    }
    if (gInside < 0) return false;
    int type = gBuildings[gInside].type, levels = BTYPES[type].levels;
    if (type == 10) {   // the tower's stairs lead out of this world (teleport 9)
        gOtherDim = true;
        say(gameText(0x36FF));
        Music::sfx(0x19);
        teleportTo(9); gDungeon = false; gFloor = 0;
        return true;
    }
    if (!up && gFloor == levels - 1 && levels == 3 && (type == 7 || type == 9)) {
        teleportTo(type == 7 ? 0 : 1);
        return true;
    }
    return false;
}
