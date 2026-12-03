// The importer: builds the game's data (lore.pak) from the player's own copy of Times of Lore
// (DOS), on their own machine. The build ships none of the original game: its art, maps, text,
// music and tables are all read here from the files the player points the game to - a folder
// holding LORE.EXE, or the zip it came in. Nothing is sent anywhere.
//
// This is the C++ form of tools/extract_assets.py (which stays for development); the two make
// the same entries, checked with `--import-check <folder>` against an assets.pak made by the script.
// Pictures are stored as "TIMG" (u32 w, u32 h, ARGB pixels; 0 = see-through), read by getImage.

namespace imp {

using Bytes = std::vector<uint8_t>;
using Files = std::map<std::string, Bytes>;   // upper-case base name -> contents

// The files a game needs, and what they are, for a player's eyes.
static const char* NEEDED[] = {
    "LORE.EXE", "CONVERSE.DAT", "CREATE.DAT", "ENDGAME.DAT", "TOL.CH", "TOL.PCS",
    "WORLDMAP", "256BLOCK", "64BLOCKS", "TILE16.TOL", "TILE4.TOL", "CHARTYPE", "ANIMCHAR", "BUILDING",
    "CELLS.16", "SPRITES.16", "KNIGHT.16", "VALKYRIE.16", "BARBARAN.16", "GAMEART.16", "ICONS.16",
    "INTRO1.16", "INTRO2.16", "INTRO3.16", "SKY.16", "END.16", "TITLE1.16", "TITLE2.16",
    "TITLE1.M", "CREAT1.M", "CREAT2.M", "CREAT3.M", "CREAT4.M", "CREAT5.M", "CREAT6.M", "CREAT7.M",
    "CREAT8.M", "END1.M", "END2.M"};
static const size_t EXE_SIZE = 79664;   // LORE.EXE of the DOS version this port reads
// Raised whenever the importer makes something new or different: a lore.pak of an older version is
// made again (from where the player's files were last time, if they are still there).
static const int VERSION = 2;

static std::string upper(std::string s) { for (char& c : s) c = (char)toupper((unsigned char)c); return s; }
static std::string baseName(const std::string& p) {
    size_t k = p.find_last_of("/\\");
    return k == std::string::npos ? p : p.substr(k + 1);
}

// The paper map that came in the box (a scan, if the player has one beside their game files):
// a picture whose name has "map" in it. Used by the map screen; without it the map screen draws
// the world. Its shape must be the scan's (2203 x 1551) for the marker to land right.
static bool isMapPicture(const std::string& up) {
    auto ends = [&](const char* e) { size_t n = strlen(e); return up.size() > n && up.compare(up.size() - n, n, e) == 0; };
    return up.find("MAP") != std::string::npos && (ends(".JPG") || ends(".JPEG") || ends(".PNG"));
}
static bool goodMap(const Bytes& b) {
    int w, h, n;
    if (b.empty() || !stbi_info_from_memory(b.data(), (int)b.size(), &w, &h, &n)) return false;
    float a = (float)w / h;
    return w >= 800 && std::fabs(a - 2203.f / 1551.f) < 0.06f;
}

// ---- LZW (*.16, *.TOL, *.M, story text): u32 size, then LSB-first 9..12-bit codes ----
static Bytes lzw(const Bytes& in) {
    Bytes out;
    if (in.size() < 4) return out;
    size_t pos = 4;
    uint32_t bit = 0; int nbits = 0;
    auto get = [&](int n, int& v) {
        while (nbits < n) {
            if (pos >= in.size()) return false;
            bit |= uint32_t(in[pos++]) << nbits; nbits += 8;
        }
        v = int(bit & ((1u << n) - 1)); bit >>= n; nbits -= n;
        return true;
    };
    std::vector<Bytes> dic;
    auto reset = [&] { dic.assign(0x102, Bytes()); for (int i = 0; i < 256; ++i) dic[i] = Bytes(1, uint8_t(i)); };
    reset();
    int bits = 9, threshold = 0x200;
    Bytes prev; bool havePrev = false;
    for (;;) {
        int c;
        if (!get(bits, c) || c == 0x101) break;
        if (c == 0x100) { reset(); bits = 9; threshold = 0x200; havePrev = false; continue; }
        Bytes e;
        if (c < (int)dic.size() && (c < 256 || c >= 0x102)) e = dic[c];
        else if (havePrev && c == (int)dic.size()) { e = prev; e.push_back(prev[0]); }
        else break;
        out.insert(out.end(), e.begin(), e.end());
        if (havePrev) {
            Bytes n = prev; n.push_back(e[0]);
            dic.push_back(std::move(n));
            if ((int)dic.size() >= threshold && bits < 12) { bits++; threshold <<= 1; }
        }
        prev = std::move(e); havePrev = true;
    }
    return out;
}

static const uint8_t EGA[16][3] = {
    {0, 0, 0}, {0, 0, 170}, {0, 170, 0}, {0, 170, 170}, {170, 0, 0}, {170, 0, 170}, {170, 85, 0}, {170, 170, 170},
    {85, 85, 85}, {85, 85, 255}, {85, 255, 85}, {85, 255, 255}, {255, 85, 85}, {255, 85, 255}, {255, 255, 85}, {255, 255, 255}};

static void put32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); }
static int u16(const Bytes& b, size_t o) { return o + 1 < b.size() ? b[o] | b[o + 1] << 8 : 0; }

// A picture: colour codes, see-through where clear (or where the mask says), as a TIMG entry.
static Bytes timg(int w, int h, const Bytes& pix, int clear, const std::vector<bool>* mask) {
    Bytes o = {'T', 'I', 'M', 'G'};
    put32(o, w); put32(o, h);
    for (int i = 0; i < w * h; ++i) {
        int v = pix[i];
        bool see = mask ? (size_t)i < mask->size() && (*mask)[i] : v == clear;
        put32(o, see ? 0 : 0xFF000000u | EGA[v & 15][0] << 16 | EGA[v & 15][1] << 8 | EGA[v & 15][2]);
    }
    return o;
}

static bool unpackSprite(const Bytes& buf, size_t off, int& w, int& h, Bytes& pix) {
    w = u16(buf, off); h = u16(buf, off + 2);
    if (w < 1 || h < 1 || w > 1024 || h > 1024) return false;
    size_t stride = (w + 7) / 8 * 4;
    pix.assign((size_t)w * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            size_t at = off + 4 + y * stride + x / 2;
            uint8_t b = at < buf.size() ? buf[at] : 0;
            pix[(size_t)y * w + x] = x % 2 == 0 ? b >> 4 : b & 15;
        }
    return true;
}

static std::vector<bool> unpackMask(const Bytes& buf, size_t off) {
    int w = u16(buf, off), h = u16(buf, off + 2);
    size_t stride = (w + 7) / 8;
    std::vector<bool> m((size_t)w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            size_t at = off + 4 + y * stride + x / 8;
            m[(size_t)y * w + x] = at < buf.size() && (buf[at] & (0x80 >> (x % 8)));
        }
    return m;
}

// Python's str.split() whitespace, for latin-1 text.
static bool pyspace(unsigned char c) {
    return c == ' ' || (c >= 9 && c <= 13) || (c >= 0x1C && c <= 0x1F) || c == 0x85 || c == 0xA0;
}
static std::string joinWords(const std::string& s) {   // ' '.join(s.split())
    std::string o; size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && pyspace(s[i])) i++;
        size_t j = i;
        while (j < s.size() && !pyspace(s[j])) j++;
        if (j > i) { if (!o.empty()) o += ' '; o.append(s, i, j - i); }
        i = j;
    }
    return o;
}
static std::string strip(const std::string& s, const char* set = nullptr) {
    auto in = [&](unsigned char c) { return set ? strchr(set, c) && c : pyspace(c); };
    size_t a = 0, b = s.size();
    while (a < b && in(s[a])) a++;
    while (b > a && in(s[b - 1])) b--;
    return s.substr(a, b - a);
}
static std::vector<std::string> splitNul(const std::string& s) {
    std::vector<std::string> v; size_t p = 0;
    for (;;) { size_t e = s.find('\0', p); if (e == std::string::npos) { v.push_back(s.substr(p)); break; } v.push_back(s.substr(p, e - p)); p = e + 1; }
    return v;
}
static std::string clean(const std::string& raw) {   // control codes to spaces, '_' gone
    std::string t;
    for (unsigned char c : raw) { if (c == '_') continue; t += (c >= 32 && c < 127) ? char(c) : ' '; }
    return joinWords(t);
}
static std::string str(const Bytes& b) { return std::string(b.begin(), b.end()); }
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

struct Out {
    std::map<std::string, Bytes> pak;
    std::string frames, tiles;
};

static void images(const Files& g, Out& o) {
    static const std::set<std::string> SOLID = {"intro1", "intro2", "intro3", "sky", "end", "title1", "title2"};
    static const std::set<std::string> CLEAR1 = {"sprites", "knight", "valkyrie", "barbaran"};
    for (auto& [fn, data] : g) {   // (sorted by name, as the script does)
        if (fn.size() < 4 || fn.compare(fn.size() - 3, 3, ".16") || fn == "CELLS.16") continue;
        std::string name = fn.substr(0, fn.size() - 3);
        for (char& c : name) c = (char)tolower((unsigned char)c);
        Bytes buf = lzw(data);
        if (buf.size() < 2) continue;
        int count = u16(buf, 0);
        if (count > 4096 || 2 + (size_t)count * 4 > buf.size()) continue;
        for (int i = 0; i < count; ++i) {
            size_t off = u16(buf, 2 + i * 4), moff = u16(buf, 4 + i * 4);
            if (off + 4 > buf.size()) continue;
            int w, h; Bytes pix;
            if (!unpackSprite(buf, off, w, h, pix)) continue;
            std::vector<bool> mask;
            bool hasMask = moff && moff + 4 <= buf.size();
            if (hasMask) mask = unpackMask(buf, moff);
            int clear = SOLID.count(name) ? -1 : CLEAR1.count(name) ? 1 : 0;
            char file[64]; snprintf(file, sizeof file, "%s_%03d.png", name.c_str(), i);
            o.pak[std::string("images/") + file] = timg(w, h, pix, clear, hasMask ? &mask : nullptr);
            char line[128]; snprintf(line, sizeof line, "%s %s %d %d", name.c_str(), file, w, h);
            if (!o.frames.empty()) o.frames += '\n';
            o.frames += line;
        }
    }
}

static void tileSheet(const Bytes& src, Out& o, const char* name, int cols) {
    Bytes buf = lzw(src);
    int count = int(buf.size() / 32), rows = (count + cols - 1) / cols, W = cols * 8, H = rows * 8;
    Bytes pix((size_t)W * H, 0);
    for (int t = 0; t < count; ++t)
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x) {
                uint8_t b = buf[t * 32 + y * 4 + x / 2];
                pix[(size_t)((t / cols) * 8 + y) * W + (t % cols) * 8 + x] = x % 2 == 0 ? b >> 4 : b & 15;
            }
    o.pak[std::string("tiles/") + name + ".png"] = timg(W, H, pix, 0, nullptr);
    char line[96]; snprintf(line, sizeof line, "%s %s.png %d %d", name, name, cols, count);
    if (!o.tiles.empty()) o.tiles += '\n';
    o.tiles += line;
}

static std::string nums(const std::vector<int>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) { if (i) s += ' '; s += std::to_string(v[i]); }
    return s;
}

static void world(const Files& g, Out& o) {
    const Bytes& exe = g.at("LORE.EXE");
    const size_t ds = 0x200 + 0xEEC0;
    auto B = [&](size_t off) -> int { return ds + off < exe.size() ? exe[ds + off] : 0; };
    auto b = [&](int off, int n) { std::vector<int> v; for (int i = 0; i < n; ++i) v.push_back(B(off + i)); return v; };
    auto w = [&](int off, int n) { std::vector<int> v; for (int i = 0; i < n; ++i) v.push_back(B(off + 2 * i) | B(off + 2 * i + 1) << 8); return v; };
    auto hw = [&](int off) { return B(off) | B(off + 1) << 8; };

    auto& P = o.pak;
    P["world/worldmap.bin"] = g.at("WORLDMAP");
    Bytes b256 = g.at("256BLOCK"); b256.resize(std::min<size_t>(640, b256.size())); P["world/block256.bin"] = b256;
    P["world/block64.bin"] = lzw(g.at("64BLOCKS"));
    P["world/tile16.bin"] = lzw(g.at("TILE16.TOL"));
    P["world/tile4.bin"] = lzw(g.at("TILE4.TOL"));
    P["world/chartype.bin"] = g.at("CHARTYPE");
    Bytes an = g.at("ANIMCHAR"); an.resize(std::min<size_t>(256, an.size())); P["world/animchar.bin"] = an;
    P["world/building.bin"] = g.at("BUILDING");

    std::string s;   // the 47 building slots
    for (int i = 0; i < 47; ++i)
        s += std::to_string(B(0x2578 + i)) + " " + std::to_string(hw(0x25A8 + 2 * i)) + " " + std::to_string(hw(0x2606 + 2 * i)) + "\n";
    P["world/buildings.txt"] = bytes(s);

    // Figures: raw colour codes.
    for (auto [fn, name] : {std::pair{"SPRITES.16", "sprites"}, {"KNIGHT.16", "knight"}, {"VALKYRIE.16", "valkyrie"}, {"BARBARAN.16", "barbaran"}}) {
        Bytes buf = lzw(g.at(fn));
        int count = u16(buf, 0);
        Bytes out = {uint8_t(count & 255), uint8_t(count >> 8)};
        for (int i = 0; i < count; ++i) {
            size_t off = u16(buf, 2 + i * 4) | (size_t)u16(buf, 4 + i * 4) << 16;
            int fw, fh; Bytes pix;
            unpackSprite(buf, off, fw, fh, pix);
            out.push_back(uint8_t(fw)); out.push_back(uint8_t(fh));
            out.insert(out.end(), pix.begin(), pix.end());
        }
        P[std::string("world/") + name + ".fig"] = out;
    }

    std::vector<std::string> L;
    auto nf = b(0x1C5A, 24); auto fp = w(0x1D56, 24);
    for (int a = 0; a < 24; ++a) {
        if (nf[a]) L.push_back("anim " + std::to_string(a) + " " + std::to_string(nf[a]) + " " + nums(b(fp[a], nf[a] * 4)));
        else {
            std::vector<int> seq; int p = fp[a];
            while (B(p) && seq.size() < 9) { seq.push_back(B(p)); p++; }
            L.push_back("anim " + std::to_string(a) + " 0 " + nums(seq));
        }
    }
    auto hp = b(0x1C7C, 10), fl = b(0x1C72, 10);
    for (int i = 0; i < 9; ++i) L.push_back("stat " + std::to_string(i) + " " + std::to_string(hp[i]) + " " + std::to_string(fl[i]));
    auto c1 = b(0x1DB4, 71), c2 = b(0x1DFC, 71), c3 = b(0x1E44, 71), home = b(0x2EB7, 71), dlg = b(0x2E70, 71);
    auto sched = w(0x2358, 71);
    for (int t = 0; t < 71; ++t) {
        std::vector<int> ops;
        if (sched[t])
            for (int i = 0; i < 64; i += 2) {
                int c = B(sched[t] + i), arg = B(sched[t] + i + 1);
                ops.push_back(c >> 4); ops.push_back(c & 15); ops.push_back(arg);
                if (c >> 4 == 6) break;
            }
        L.push_back("type " + nums({t, c1[t], c2[t], c3[t], home[t], dlg[t]}) + " " + nums(ops));
    }
    auto lx = w(0x1E8C, 118), ly = w(0x1F78, 118), lb = b(0x2064, 118);
    for (int i = 0; i < 118; ++i) L.push_back("loc " + nums({i, lx[i], ly[i], lb[i]}));
    auto tx = w(0x2108, 30), ty = w(0x2144, 30), ta = b(0x20EA, 30);
    for (int i = 0; i < 30; ++i) L.push_back("tele " + nums({i, tx[i], ty[i], ta[i]}));
    auto gp = w(0x2218, 16);
    for (int gi = 0; gi < 16; ++gi) {
        std::vector<int> lst;
        for (int i = 0; !(B(gp[gi] + i) & 0x80) && i < 4096; ++i) lst.push_back(B(gp[gi] + i));
        L.push_back("group " + std::to_string(gi) + " " + nums(lst));
    }
    struct T { const char* n; int off, cnt; };
    for (T t : {T{"sectorgroup", 0x2180, 64}, {"gatelo", 0x304E, 16}, {"gatehi", 0x305E, 16}, {"spawnchance", 0x308A, 6},
                {"spawndelay", 0x3090, 6}, {"spawnmax", 0x3096, 6}, {"missile", 0x309C, 6}, {"rolltype", 0x306E, 13},
                {"rollcolour", 0x307C, 12}, {"provoke", 0x1BFA, 24}, {"points", 0x1C42, 24}, {"notalarm", 0x3ACA, 12},
                {"armour", 0x1BE0, 3}, {"edgex", 0x3036, 5}, {"edgerx", 0x3042, 5}, {"edgey", 0x303C, 5}, {"edgery", 0x3048, 5}})
        L.push_back(std::string(t.n) + " " + nums(b(t.off, t.cnt)));
    L.push_back("start " + nums({B(0x2D58), hw(0x2E66), B(0x2E6C), B(0x2E6D), B(0x2D59)}));
    for (T t : {T{"entryfloor", 0x269C, 13}, {"exitdir", 0x26AA, 13}, {"buildkey", 0x2E59, 13}, {"holders", 0x2D5E, 24}})
        L.push_back(std::string(t.n) + " " + nums(b(t.off, t.cnt)));
    L.push_back("droproll " + nums(w(0x3AD6, 7)));
    const Bytes& conv = g.at("CONVERSE.DAT");
    std::vector<int> starts = {0};
    for (size_t i = 0; i < conv.size(); ++i) if (conv[i] == 0) starts.push_back(int(i + 1));
    auto cp = w(0x27D8, 74); auto f21 = b(0x2F21, 35);
    auto convIndex = [&](int k) {
        int off = (k >= 0 && k < 74) ? cp[k] - 0xCF7A : -1;
        auto it = std::find(starts.begin(), starts.end(), off);
        return it == starts.end() ? -1 : int(it - starts.begin());
    };
    for (int sl = 0; sl < 35; ++sl) L.push_back("dialog " + std::to_string(sl) + " " + std::to_string(convIndex(f21[sl] < 0x80 ? f21[sl] : sl + 7)));
    std::string cr;
    for (auto& l : L) cr += l + "\n";
    P["world/creatures.txt"] = bytes(cr);

    std::string ct;
    for (int st : starts) {
        size_t e = std::find(conv.begin() + st, conv.end(), 0) - conv.begin();
        ct += clean(std::string(conv.begin() + st, conv.begin() + e)) + "\n";
    }
    P["world/converse.txt"] = bytes(ct);

    auto cstr = [&](int off) { std::string r; for (int i = off; B(i) && i < off + 4096; ++i) r += char(B(i)); return r; };
    std::vector<std::pair<std::string, std::string>> M = {{"talk_nobody", cstr(hw(0x24A4))}, {"talk_whom", cstr(hw(0x248E))}, {"talk_menu", cstr(hw(0x2492))}};
    for (int i = 0; i < 9; ++i) M.push_back({"talk_option" + std::to_string(i), cstr(hw(0x24D8 + 2 * i))});
    for (int i = 0; i < 32; ++i) M.push_back({"name" + std::to_string(i), cstr(hw(0x2444 + 2 * i))});
    for (auto [k, off] : {std::pair{"hour3", 0x334D}, {"hour7", 0x335F}, {"hour13", 0x3370}, {"hungry", 0x364E},
                          {"starving", 0x363A}, {"eat", 0x3660}, {"locked", 0x36E8}, {"locked2", 0x369F}})
        M.push_back({k, cstr(off)});
    std::string ms;
    for (auto& [k, v] : M) ms += k + " " + clean(v) + "\n";
    P["world/messages.txt"] = bytes(ms);

    P["world/ds.bin"] = Bytes(exe.begin() + std::min(ds, exe.size()), exe.end());
    P["world/converse.raw"] = conv;
    P["world/endgame.raw"] = lzw(g.at("ENDGAME.DAT"));
    P["world/start.txt"] = bytes(nums({hw(0x2D22), hw(0x2D24), B(0x2D36), B(0x2D47)}) + "\n");
}

static void story(const Files& g, Out& o) {
    auto& P = o.pak;
    for (auto& [fn, data] : g)
        if (fn.size() > 2 && fn.compare(fn.size() - 2, 2, ".M") == 0) {
            std::string n = fn;
            for (char& c : n) c = (char)tolower((unsigned char)c);
            P["music/" + n] = lzw(data);
        }
    std::string st;
    for (auto [fn, key] : {std::pair{"CREATE.DAT", "create"}, {"ENDGAME.DAT", "endgame"}}) {
        std::string t;
        for (uint8_t c : lzw(g.at(fn))) if (c != '_') t += char(c);
        st += std::string("#") + key + "\n";
        for (auto& p : splitNul(t)) {
            if (strip(p, "{ \r\n").empty()) continue;
            size_t a = p.find_first_not_of('{');
            st += joinWords(a == std::string::npos ? "" : p.substr(a)) + "\n";
        }
        st += "#end\n";
    }
    st += "#talk\n";
    for (auto& p : splitNul(str(g.at("CONVERSE.DAT")))) {
        std::string q = strip(p);
        if (q.empty()) continue;
        for (char& c : q) if (c == '\n') c = ' ';
        st += q + "\n";
    }
    st += "#end\n";
    P["data/story.txt"] = bytes(st);
    P["data/story.pcs"] = g.at("TOL.PCS");
    std::string raw;
    for (auto& sec : splitNul(str(lzw(g.at("CREATE.DAT"))))) raw += joinWords(sec) + "\n";
    P["data/create_raw.txt"] = bytes(raw);
    P["data/font.ch"] = g.at("TOL.CH");
}

// What is missing or wrong with a set of files, in words for the player ("" when all is well).
static std::string check(const Files& g) {
    std::vector<std::string> miss;
    for (const char* n : NEEDED) if (!g.count(n)) miss.push_back(n);
    if (miss.size() == sizeof NEEDED / sizeof *NEEDED)
        return "No Times of Lore files there. Pick the folder that holds LORE.EXE (the DOS version), or its zip.";
    if (!miss.empty()) {
        std::string s = "Some of the game's files are missing: ";
        for (size_t i = 0; i < miss.size() && i < 6; ++i) s += (i ? ", " : "") + miss[i];
        if (miss.size() > 6) s += " and " + std::to_string(miss.size() - 6) + " more";
        return s + ". Pick the folder that holds LORE.EXE and all its files.";
    }
    if (g.at("LORE.EXE").size() != EXE_SIZE)
        return "This LORE.EXE is a different version (" + std::to_string(g.at("LORE.EXE").size()) +
               " bytes; this port reads the DOS version's, " + std::to_string(EXE_SIZE) + " bytes).";
    return "";
}

static Bytes pack(const std::map<std::string, Bytes>& pak) {
    Bytes o = {'T', 'O', 'L', 'P', 'A', 'K', '1', 0};
    put32(o, (uint32_t)pak.size());
    for (auto& [n, d] : pak) {
        o.push_back(uint8_t(n.size() & 255)); o.push_back(uint8_t(n.size() >> 8));
        put32(o, (uint32_t)d.size());
        o.insert(o.end(), n.begin(), n.end());
        o.insert(o.end(), d.begin(), d.end());
    }
    return o;
}

// Everything the game reads from the original, as pak entries.
static std::string build(const Files& g, std::map<std::string, Bytes>& pak) {
    std::string err = check(g);
    if (!err.empty()) return err;
    Out o;
    images(g, o);
    tileSheet(g.at("TILE16.TOL"), o, "tile16", 16);
    tileSheet(g.at("CELLS.16"), o, "cells", 40);
    world(g, o);
    story(g, o);
    const Bytes* map = nullptr;   // the paper map, if one came with the files: the biggest that fits
    for (auto& [n, d] : g) if (isMapPicture(n) && goodMap(d) && (!map || d.size() > map->size())) map = &d;
    if (map) o.pak["images/papermap.jpg"] = *map;
    o.pak["lore/version"] = bytes(std::to_string(VERSION));
    o.pak["frames.txt"] = bytes(o.frames);
    o.pak["tiles.txt"] = bytes(o.tiles);
    pak = std::move(o.pak);
    return "";
}

// ---- Reading the player's files: a folder (searched a few levels down for LORE.EXE) or a zip ----
[[maybe_unused]] static Bytes readAll(const std::string& path) {   // (UTF-8 path, on Windows too)
    Bytes out;
    std::error_code ec;
    auto p = std::filesystem::u8path(path);
    auto n = std::filesystem::file_size(p, ec);
    if (ec || n == 0 || n > (64u << 20)) return out;
    std::ifstream f(p, std::ios::binary);
    out.resize(n);
    if (!f.read((char*)out.data(), (std::streamsize)n)) out.clear();
    return out;
}

static uint32_t rd32(const Bytes& b, size_t o) { return o + 3 < b.size() ? b[o] | b[o + 1] << 8 | b[o + 2] << 16 | uint32_t(b[o + 3]) << 24 : 0; }

// The files in a zip (stored or deflated), the folder holding LORE.EXE winning when there are several.
static Files fromZip(const Bytes& z) {
    Files all; std::map<std::string, std::string> dirOf;
    size_t eocd = std::string::npos;
    for (size_t i = z.size() >= 22 ? z.size() - 22 : 0; i + 1 > 0 && i + 22 <= z.size() && z.size() - i < 70000; --i) {
        if (rd32(z, i) == 0x06054b50) { eocd = i; break; }
        if (i == 0) break;
    }
    if (eocd == std::string::npos) return all;
    size_t n = u16(z, eocd + 10), p = rd32(z, eocd + 16);
    std::map<std::string, Files> byDir;
    for (size_t k = 0; k < n && rd32(z, p) == 0x02014b50; ++k) {
        int method = u16(z, p + 10);
        size_t csize = rd32(z, p + 20), usize = rd32(z, p + 24), nl = u16(z, p + 28), xl = u16(z, p + 30), cl = u16(z, p + 32);
        size_t lh = rd32(z, p + 42);
        std::string name(z.begin() + std::min(z.size(), p + 46), z.begin() + std::min(z.size(), p + 46 + nl));
        p += 46 + nl + xl + cl;
        if (name.empty() || name.back() == '/' || usize > (40u << 20) || rd32(z, lh) != 0x04034b50) continue;
        size_t data = lh + 30 + u16(z, lh + 26) + u16(z, lh + 28);
        if (data + csize > z.size()) continue;
        Bytes out;
        if (method == 0) out.assign(z.begin() + data, z.begin() + data + csize);
        else if (method == 8) {
            out.resize(usize);
            int got = stbi_zlib_decode_noheader_buffer((char*)out.data(), (int)usize, (const char*)&z[data], (int)csize);
            if (got != (int)usize) continue;
        } else continue;
        size_t sl = name.find_last_of('/');
        byDir[sl == std::string::npos ? "" : name.substr(0, sl)][upper(baseName(name))] = std::move(out);
    }
    for (auto& [d, f] : byDir) if (f.count("LORE.EXE")) {
        Files r = f;
        for (auto& [d2, f2] : byDir) for (auto& [n, b] : f2) if (isMapPicture(n) && !r.count(n)) r[n] = b;
        return r;
    }
    for (auto& [d, f] : byDir) return f;   // (nothing of the game: check() says so)
    return all;
}

// A folder (or a zip, or a file inside the folder). Looks a few folders down for LORE.EXE, so
// the folder above the game's own (or a zip next to it) will do too.
static Files fromPath(std::string path, int depth = 0) {
    namespace fs = std::filesystem;
    std::error_code ec;
    while (!path.empty() && (path.back() == '/' || path.back() == '\\') && path.size() > 1) path.pop_back();
    if (fs::is_regular_file(fs::u8path(path), ec)) {
        if (upper(fs::u8path(path).extension().u8string()) == ".ZIP") return fromZip(readAll(path));
        path = fs::u8path(path).parent_path().u8string();   // a file in the game's folder: its folder
    }
    Files f;
    if (!fs::is_directory(fs::u8path(path), ec)) return f;
    std::vector<fs::path> subs, zips;
    for (auto& e : fs::directory_iterator(fs::u8path(path), ec)) {
        if (e.is_directory(ec)) subs.push_back(e.path());
        else if (e.is_regular_file(ec)) {
            std::string n = upper(e.path().filename().u8string());
            if (n.size() > 4 && n.compare(n.size() - 4, 4, ".ZIP") == 0) zips.push_back(e.path());
            else if (e.file_size(ec) < (4u << 20) || (isMapPicture(n) && e.file_size(ec) < (40u << 20))) f[n] = readAll(e.path().u8string());
        }
    }
    if (f.count("LORE.EXE") || depth >= 3) return f;
    auto withMaps = [&](Files g) { for (auto& [n, b] : f) if (isMapPicture(n) && !g.count(n)) g[n] = b; return g; };
    std::sort(subs.begin(), subs.end()); std::sort(zips.begin(), zips.end());
    for (auto& s : subs) { Files g = fromPath(s.u8string(), depth + 1); if (g.count("LORE.EXE")) return withMaps(g); }
    for (auto& z : zips) { Files g = fromZip(readAll(z.u8string())); if (g.count("LORE.EXE")) return withMaps(g); }
    return f;
}

}  // namespace imp
