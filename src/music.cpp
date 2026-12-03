// See music.h. The player follows the original's AdLib driver in LORE.EXE (timer interrupt at
// 60 Hz). Command byte: high nibble = command, low nibble = channel (0-8).
//   0n NN  set channel n's note, key off        1n NN  note, retriggered (key off, then on)
//   2n NN  note, key on (legato)                3n LL  carrier level (register 40h)
//   4n LL  modulator level                      5n SS  pitch slide: SS (signed) added each tick
//   6n DV  vibrato: depth D, size V             7n II  instrument II (defined by 83)
//   81 CC AAAA  call AAAA (from the tune's start) CC times     82 TT  wait TT ticks
//   83 II + 11 bytes  define instrument II: modulator 20,40,60,80,E0; carrier the same; C0
//   85 CR / 86 CR  fade channel C out / in, one level step every R+1 ticks
//   E0  loop point                              FF  return from call (or go to the loop point)
// A note byte: bits 5-7 octave (block), bits 0-4 note: 1-7 C..B, 9-15 sharps, 17-23 flats, 0 rest.
#include "music.h"
#include "sfx_programs.h"

#include <SDL.h>
#include <cmath>
#include <cstring>
#include <map>

extern "C" {
#include "nuked-opl3/opl3.h"
}
#define TSF_IMPLEMENTATION
#include "tsf/tsf.h"

namespace {

const uint8_t kModOp[9] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
const uint8_t kCarOp[9] = {3, 4, 5, 11, 12, 13, 19, 20, 21};
const uint16_t kFnum[24] = {0, 344, 386, 432, 460, 515, 577, 646,   // rest, C D E F G A B
                            0, 362, 406, 455, 484, 542, 607, 680,   // sharps
                            0, 327, 366, 410, 437, 489, 548, 614};  // flats
const int kTickRate = 60;

// ---- the tune player: command stream -> OPL register writes ----
struct Player {
    const std::vector<uint8_t>* d = nullptr;
    size_t pc = 0, loopPoint = 0;
    int wait = 0;
    uint16_t freq[9] = {};      // A0/B0 value: fnum | block << 10 | 0x2000 key on
    uint8_t level[9] = {};      // carrier level
    int8_t slide[9] = {};
    uint8_t vibDepth[9] = {}, vibSize[9] = {};
    int8_t vibPos[9] = {};
    bool vibDown[9] = {};
    int8_t fadeDir[9] = {};
    uint8_t fadeCount[9] = {}, fadeRate[9] = {};
    size_t instr[256] = {};
    bool instrSet[256] = {};
    struct Call { int count; size_t ret, target; };
    std::vector<Call> calls;
    std::vector<std::pair<uint8_t, uint8_t>> out;  // register writes this tick

    void reset(const std::vector<uint8_t>* data) {
        *this = Player();
        d = data;
        w(0x01, 0x20); w(0xBD, 0x00); w(0x08, 0x00);
        for (int c = 0; c < 9; ++c) writeFreq(c, 0);
    }
    void w(uint8_t r, uint8_t v) { out.push_back({r, v}); }
    int byte() { return pc < d->size() ? (*d)[pc++] : -1; }
    void writeFreq(int c, uint16_t f) { w(0xA0 + c, f & 0xFF); w(0xB0 + c, f >> 8); }
    static uint16_t note(int b) { return kFnum[(b & 0x1F) < 24 ? (b & 0x1F) : 0] + ((b & 0xE0) << 5); }

    void loadInstrument(int c, size_t at) {
        if (at + 11 > d->size()) return;
        const uint8_t* p = d->data() + at;
        const uint8_t regs[5] = {0x20, 0x40, 0x60, 0x80, 0xE0};
        for (int i = 0; i < 5; ++i) w(regs[i] + kModOp[c], p[i]);
        for (int i = 0; i < 5; ++i) w(regs[i] + kCarOp[c], p[5 + i]);
        w(0xC0 + c, p[10]);
    }

    void tick() {
        if (!d || d->empty()) return;
        bool run = true;
        if (wait) { if (--wait) run = false; }
        for (int guard = 0; run && guard < 4096; ++guard) {
            int cmd = byte();
            if (cmd < 0) { pc = loopPoint; calls.clear(); break; }
            int c = cmd & 0x0F, hi = cmd >> 4;
            if (hi < 8 && c > 8) c = 8;  // (bad data: keep to the 9 channels)
            switch (hi) {
                case 0x0: { int n = byte(); freq[c] = note(n); writeFreq(c, freq[c]); break; }
                case 0x1: {
                    vibDown[c] = false; vibPos[c] = 0;
                    uint16_t f = note(byte());
                    writeFreq(c, f);
                    freq[c] = f | 0x2000;
                    writeFreq(c, freq[c]);
                    break;
                }
                case 0x2: { freq[c] = note(byte()) | 0x2000; writeFreq(c, freq[c]); break; }
                case 0x3: fadeDir[c] = 0; level[c] = (uint8_t)byte(); w(0x40 + kCarOp[c], level[c]); break;
                case 0x4: w(0x40 + kModOp[c], (uint8_t)byte()); break;
                case 0x5: slide[c] = (int8_t)byte(); break;
                case 0x6: { int v = byte(); vibDepth[c] = v >> 4; vibSize[c] = v & 15; break; }
                case 0x7: { int i = byte(); if (i >= 0 && instrSet[i]) loadInstrument(c, instr[i]); break; }
                case 0x8:
                    switch (c) {
                        case 1: {
                            int n = byte(), lo = byte(), hb = byte();
                            if (calls.size() < 16) {
                                size_t target = (size_t)(lo | hb << 8);
                                calls.push_back({n, pc, target});
                                pc = target;
                            }
                            break;
                        }
                        case 2: wait = byte(); run = false; break;
                        case 3: { int i = byte(); if (i >= 0) { instr[i] = pc; instrSet[i] = true; } pc += 11; break; }
                        case 5: case 6: {
                            int v = byte(), ch = (v >> 4) & 15;
                            if (ch < 9) {
                                fadeDir[ch] = c == 5 ? 1 : -1;
                                fadeRate[ch] = fadeCount[ch] = (v & 15) + 1;
                            }
                            break;
                        }
                        default: break;
                    }
                    break;
                case 0xE: loopPoint = pc; break;
                case 0xF:
                    if (calls.empty()) { pc = loopPoint; break; }
                    if (--calls.back().count > 0) pc = calls.back().target;
                    else { pc = calls.back().ret; calls.pop_back(); }
                    break;
                default: break;
            }
        }
        effects();
    }

    void effects() {
        for (int c = 8; c >= 0; --c) {
            if (slide[c]) {
                freq[c] += slide[c];
                writeFreq(c, freq[c]);
            } else if (vibSize[c] && (freq[c] & 0x2000)) {
                int a = vibPos[c];
                if (a >= vibDepth[c]) vibDown[c] = true;
                else if (a <= 0) vibDown[c] = false;
                a += vibDown[c] ? -1 : 1;
                vibPos[c] = a;
                writeFreq(c, freq[c] + (a - vibDepth[c] / 2) * vibSize[c]);
            }
            if (fadeDir[c] && --fadeCount[c] == 0) {
                fadeCount[c] = fadeRate[c];
                int l = level[c] + fadeDir[c];
                if (l > 0x3F) { l = 0x3F; fadeDir[c] = 0; }
                if (l < 0) { l = 0; fadeDir[c] = 0; }
                level[c] = l;
                w(0x40 + kCarOp[c], level[c]);
            }
        }
    }
};

// ---- "Better instruments": OPL register writes -> SoundFont notes ----
// The shadow keeps the chip's registers. A key-on starts a note at the nearest key, later pitch
// changes bend it (range 12 semitones), the carrier level sets the channel's volume.
struct Translator {
    uint8_t reg[256] = {};
    int key[9];
    std::map<uint32_t, int> program;  // (channel, instrument registers) -> GM program, from a dry run
    bool collecting = false;
    struct Stat { double sum = 0; int n = 0; };
    std::map<uint32_t, Stat> stats;

    Translator() { for (int& k : key) k = -1; }

    uint32_t voiceId(int c) const {
        uint32_t h = 2166136261u;
        auto mix = [&](uint8_t v) { h = (h ^ v) * 16777619u; };
        for (uint8_t r : {0x20, 0x60, 0x80, 0xE0}) { mix(reg[r + kModOp[c]]); mix(reg[r + kCarOp[c]]); }
        mix(reg[0xC0 + c]);
        return (h & 0xFFFFFFF0u) | c;
    }
    static double pitch(uint16_t f) {
        int fnum = f & 0x3FF, block = (f >> 10) & 7;
        if (!fnum) return 0;
        double hz = fnum * 49716.0 / std::pow(2.0, 20 - block);
        return 69 + 12 * std::log2(hz / 440.0);
    }

    // The instrument most like an AdLib voice: plucked or held, its attack, brightness, register.
    int choose(int c, double avgNote) const {
        uint8_t car20 = reg[0x20 + kCarOp[c]], car60 = reg[0x60 + kCarOp[c]];
        uint8_t mod40 = reg[0x40 + kModOp[c]], c0 = reg[0xC0 + c];
        bool held = car20 & 0x20;
        int attack = car60 >> 4, decay = car60 & 15, feedback = (c0 >> 1) & 7;
        bool additive = c0 & 1, bright = (mod40 & 0x3F) < 0x18;
        if (!held) {
            if (avgNote < 46) return 32;            // acoustic bass
            if (decay >= 7) return 45;              // pizzicato strings
            if (decay >= 4) return 24;              // nylon guitar (a lute)
            return 46;                              // harp
        }
        if (avgNote < 45) return 42;                // cello
        if (attack <= 9) return 48;                 // strings
        if (additive) return 73;                    // flute
        if (feedback >= 4 && bright) return 60;     // french horn
        if (bright) return 68;                      // oboe
        return 71;                                  // clarinet
    }

    void write(tsf* sf, uint8_t r, uint8_t v) {
        uint8_t old = reg[r];
        reg[r] = v;
        if (r >= 0xB0 && r <= 0xB8) {
            int c = r - 0xB0;
            uint16_t f = reg[0xA0 + c] | (v & 0x1F) << 8;
            bool on = v & 0x20, was = old & 0x20;
            if (on && !was) noteOn(sf, c, f);
            else if (!on && was) noteOff(sf, c);
            else if (on) bend(sf, c, f);
        } else if (r >= 0xA0 && r <= 0xA8) {
            int c = r - 0xA0;
            if (reg[0xB0 + c] & 0x20) bend(sf, c, v | (reg[0xB0 + c] & 0x1F) << 8);
        } else if (r >= 0x40 && r <= 0x55) {
            for (int c = 0; c < 9; ++c) if (r == 0x40 + kCarOp[c]) volume(sf, c);
        }
    }
    void volume(tsf* sf, int c) {
        if (!sf) return;
        int tl = reg[0x40 + kCarOp[c]] & 0x3F;
        tsf_channel_set_volume(sf, c, std::pow(10.0f, -0.75f * tl / 20.0f));
    }
    void noteOn(tsf* sf, int c, uint16_t f) {
        double p = pitch(f);
        if (p <= 0) return;
        uint32_t id = voiceId(c);
        if (collecting) { stats[id].sum += p; stats[id].n++; return; }
        if (!sf) return;
        noteOff(sf, c);
        auto it = program.find(id);
        int prog = it != program.end() ? it->second : choose(c, p);
        tsf_channel_set_presetnumber(sf, c, prog, 0);
        tsf_channel_set_pitchrange(sf, c, 12);
        volume(sf, c);
        key[c] = std::max(0, std::min(127, (int)std::lround(p)));
        tsf_channel_set_pitchwheel(sf, c, 8192 + (int)std::lround((p - key[c]) / 12.0 * 8191));
        tsf_channel_note_on(sf, c, key[c], 0.8f);
    }
    void noteOff(tsf* sf, int c) {
        if (key[c] >= 0 && sf) tsf_channel_note_off(sf, c, key[c]);
        key[c] = -1;
    }
    void bend(tsf* sf, int c, uint16_t f) {
        if (collecting || !sf || key[c] < 0) return;
        double p = pitch(f);
        if (p <= 0) return;
        int w = 8192 + (int)std::lround((p - key[c]) / 12.0 * 8191);
        tsf_channel_set_pitchwheel(sf, c, std::max(0, std::min(16383, w)));
    }
};

SDL_AudioDeviceID gDev = 0;
int gRate = 44100;
opl3_chip gChip;
tsf* gSf = nullptr;
Player gPlayer;
Translator gTr;
std::string gName;
const std::vector<uint8_t>* gData = nullptr;
MusicMode gMode = MusicMode::Original;
float gVolume = 0.8f;
double gTickAcc = 0;

// A chisel's chip (the title's carving): a click of filtered noise and a short stony ring.
struct Chip { int left = 0, len = 1; float pitch = 0, phase = 0, lp = 0; uint32_t seed = 1; } gChipFx;

// ---- The game's sound effects, on a PC speaker ----
// An effect's program is turned into segments when it starts: a square wave at hz (> 0), silence
// (0), or the speaker held on by the 19.9 kHz pulse carrier (-1: half level once smoothed).
struct Seg { float hz, secs; };
struct Speaker { std::vector<Seg> segs; size_t i = 0; float left = 0, phase = 0, lp = 0; bool on = true; } gSpk;
float gSfxVolume = 0.8f;

static int rnd(int lo, int hi) { return lo + rand() % std::max(1, hi - lo + 1); }

static std::vector<Seg> expandSfx(int id) {
    std::vector<Seg> out;
    if (id == 101) {   // good night (not the original's): a short falling lullaby
        static const float tune[][2] = {{784, .24f}, {659, .24f}, {523, .30f}, {0, .06f}, {659, .18f}, {587, .18f}, {523, .46f}};
        for (auto& n : tune)
            for (float t = 0; t < n[1]; t += 0.03f) { out.push_back({n[0], 0.022f}); out.push_back({0, 0.008f}); }   // soft, plucked
        return out;
    }
    if (id == 100) {   // healing (not the original's): a soft rising chime
        static const float notes[] = {523, 659, 784, 1047, 1319, 1568};
        for (float n : notes) for (int k = 0; k < 3; ++k) { out.push_back({n, 0.022f}); out.push_back({n * 2, 0.008f}); }
        for (int k = 0; k < 8; ++k) { out.push_back({2093, 0.015f}); out.push_back({1568, 0.015f}); }
        return out;
    }
    if (id < 0 || id >= SFX_COUNT) return out;
    const float U = 0.001f;                           // a unit: about a millisecond
    const short* p = SFX_PROG + SFX_START[id];
    float held = 0;                                    // what the speaker is doing (tone_on)
    int pending = -1, lo = 0, hi = 0;                  // a rand() for the next op's first value
    auto first = [&](int v) { if (pending >= 0) { pending = -1; return rnd(lo, hi); } return v; };
    while (*p) {
        int op = *p++;
        switch (op) {
            case 1: { int hz = first(p[0]); out.push_back({(float)hz, p[1] * U}); held = 0; p += 2; break; }
            case 2: { held = (float)first(p[0]); p += 1; break; }
            case 3: held = 0; break;
            case 4: { int u = first(p[0]); out.push_back({held, u * U}); p += 1; break; }
            case 5: {   // noise: a random pitch from 100 Hz to max, a new one every step/16 units
                int step = std::max(1, (int)p[0]), total = p[1], mx = first(p[2]);
                for (int acc = 0; acc < total; acc += step) out.push_back({(float)rnd(100, std::max(100, mx - 1)), step * U / 16});
                held = 0; p += 3; break;
            }
            case 6: {   // sweep
                int f1 = p[0], f2 = p[1], st = std::max(1, (int)p[2]), tot = p[3];
                int inc = (f2 - f1) * st / std::max(1, tot);
                float f = (float)f1;
                for (int t = 0; t < tot; t += st, f += inc) out.push_back({f, st * U});
                held = 0; p += 4; break;
            }
            case 7: {   // pulse: a 16-bit sawtooth against a ramp switches the carrier, ~40 us a step
                unsigned add = (unsigned short)p[0], cnt = (unsigned short)p[2];
                unsigned bx = (unsigned short)p[3], inc = (unsigned short)p[4], dx = 0;
                float wait = std::max(1, (int)p[1]) * 40e-6f;
                for (unsigned k = 0; k < cnt; ++k) {
                    dx = (dx + add) & 0xFFFF;
                    out.push_back({dx > bx ? -1.f : 0.f, wait});
                    bx = (bx + inc) & 0xFFFF;
                }
                held = 0; p += 5; break;
            }
            case 8: out.push_back({0, p[0] * 0.0549f}); held = 0; p += 1; break;
            case 9: pending = 1; lo = p[0]; hi = p[1]; p += 2; break;
            default: return out;
        }
    }
    return out;
}

static void mixSpeaker(float* out, int frames) {
    Speaker& s = gSpk;
    for (int n = 0; n < frames && s.i < s.segs.size(); ++n) {
        const Seg& g = s.segs[s.i];
        float v;
        if (g.hz > 0) {
            s.phase += g.hz / gRate;
            if (s.phase >= 1) s.phase -= std::floor(s.phase);
            v = s.phase < 0.5f ? 1.f : -1.f;
        } else v = g.hz < 0 ? 0.5f : 0.f;
        s.lp += 0.35f * (v - s.lp);                     // the little speaker's softness
        float o = s.lp * 0.22f * gSfxVolume * gVolume;
        out[n * 2] += o; out[n * 2 + 1] += o;
        s.left -= 1.0f / gRate;
        if (s.left <= 0) { if (++s.i < s.segs.size()) s.left += s.segs[s.i].secs; }
    }
}

static float gHumWant = 0, gHumNow = 0, gHumPh[3] = {0, 0, 0}, gHumWob = 0;
static void mixHum(float* out, int frames) {
    if (gHumWant <= 0 && gHumNow <= 0.0001f) return;
    static const float hz[3] = {55.f, 82.5f, 110.3f}, amp[3] = {0.6f, 0.3f, 0.12f};
    for (int n = 0; n < frames; ++n) {
        gHumNow += (gHumWant - gHumNow) * (1.f / (0.6f * gRate));   // fades over about half a second
        gHumWob += 0.13f / gRate;
        if (gHumWob >= 1) gHumWob -= 1;
        float v = 0;
        for (int k = 0; k < 3; ++k) {
            gHumPh[k] += hz[k] * (1 + 0.004f * std::sin(gHumWob * 6.2832f * (k + 1))) / gRate;
            if (gHumPh[k] >= 1) gHumPh[k] -= 1;
            v += std::sin(gHumPh[k] * 6.2832f) * amp[k];
        }
        float o = v * gHumNow * 0.12f * gSfxVolume * gVolume;
        out[n * 2] += o; out[n * 2 + 1] += o;
    }
}

void mixChip(float* out, int frames) {
    Chip& c = gChipFx;
    for (int i = 0; i < frames && c.left > 0; ++i, --c.left) {
        float t = 1.0f - (float)c.left / c.len;
        c.seed = c.seed * 1664525u + 1013904223u;
        float noise = ((c.seed >> 9) / 4194304.0f) - 1.0f;
        c.lp += 0.55f * (noise - c.lp);
        c.phase += c.pitch / gRate;
        float ring = std::sin(c.phase * 6.2831853f) * std::exp(-t * 14);
        float v = (noise - c.lp) * std::exp(-t * 40) * 0.9f + ring * 0.25f;
        out[i * 2] += v * gVolume * 0.6f;
        out[i * 2 + 1] += v * gVolume * 0.6f;
    }
}

MusicMode effectiveMode() { return gMode == MusicMode::Enhanced && !gSf ? MusicMode::Original : gMode; }

// On the real card the driver's delay loops keep a retriggered note's key off for a few chip
// cycles, so its envelope starts again. Writes here arrive in the same instant, so after a key
// goes off the chip runs a few samples (dropped, about 0.1 ms) before anything else is written.
void flushWrites() {
    MusicMode m = effectiveMode();
    for (auto& wv : gPlayer.out) {
        if (m == MusicMode::Original) {
            uint8_t r = wv.first, v = wv.second;
            bool keyOff = r >= 0xB0 && r <= 0xB8 && !(v & 0x20);
            OPL3_WriteReg(&gChip, r, v);
            if (keyOff) { int16_t s[2]; for (int i = 0; i < 4; ++i) OPL3_GenerateResampled(&gChip, s); }
        } else if (m == MusicMode::Enhanced) {
            gTr.write(gSf, wv.first, wv.second);
        }
    }
    gPlayer.out.clear();
}

// Two dry runs of the tune (three minutes each): the first learns each AdLib voice's average
// note, the second chooses its instrument at its first key-on (when its registers are set).
void learnVoices() {
    Player p;
    p.reset(gData);
    Translator t;
    t.collecting = true;
    for (int i = 0; i < kTickRate * 180; ++i) {
        p.tick();
        for (auto& wv : p.out) t.write(nullptr, wv.first, wv.second);
        p.out.clear();
    }
    gTr = Translator();
    Player q;
    q.reset(gData);
    Translator u;
    u.collecting = true;
    for (int i = 0; i < kTickRate * 180; ++i) {
        q.tick();
        for (auto& wv : q.out) {
            uint8_t r = wv.first, v = wv.second;
            if (r >= 0xB0 && r <= 0xB8 && (v & 0x20) && !(u.reg[r] & 0x20)) {
                int c = r - 0xB0;
                u.reg[r] = v;
                uint32_t id = u.voiceId(c);
                if (!gTr.program.count(id)) {
                    auto s = t.stats.find(id);
                    double avg = s != t.stats.end() && s->second.n ? s->second.sum / s->second.n : 60;
                    gTr.program[id] = u.choose(c, avg);
                }
            }
            u.reg[r] = v;
        }
        q.out.clear();
    }
}

void restartLocked() {
    OPL3_Reset(&gChip, gRate);
    if (gSf) { tsf_note_off_all(gSf); tsf_reset(gSf); }
    auto programs = gTr.program;
    gTr = Translator();
    gTr.program = programs;
    gPlayer.reset(gData);
    gTickAcc = 0;
    flushWrites();
}

void callback(void*, Uint8* stream, int len) {
    float* out = (float*)stream;
    int frames = len / (int)(2 * sizeof(float));
    std::memset(out, 0, len);
    MusicMode m = effectiveMode();
    if (!gData || m == MusicMode::Off) { mixChip(out, frames); mixSpeaker(out, frames); mixHum(out, frames); return; }
    double perTick = (double)gRate / kTickRate;
    int done = 0;
    while (done < frames) {
        if (gTickAcc <= 0) {
            gPlayer.tick();
            flushWrites();
            gTickAcc += perTick;
        }
        int n = std::min(frames - done, std::max(1, (int)std::ceil(gTickAcc)));
        if (m == MusicMode::Original) {
            int16_t s[2];
            for (int i = 0; i < n; ++i) {
                OPL3_GenerateResampled(&gChip, s);
                out[(done + i) * 2] = s[0] / 32768.0f * 3.0f * gVolume;
                out[(done + i) * 2 + 1] = s[1] / 32768.0f * 3.0f * gVolume;
            }
        } else {
            tsf_render_float(gSf, out + done * 2, n, 0);
            for (int i = 0; i < n * 2; ++i) out[done * 2 + i] *= gVolume;
        }
        done += n;
        gTickAcc -= n;
    }
    mixChip(out, frames);
    mixSpeaker(out, frames);
    mixHum(out, frames);
}

}  // namespace

namespace Music {

bool init(const std::string& soundfontPath, const void* mem, int size) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { SDL_Log("audio: %s", SDL_GetError()); return false; }
    SDL_AudioSpec want{}, have{};
    want.freq = 44100;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = callback;
    gDev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!gDev) { SDL_Log("audio: %s", SDL_GetError()); return false; }
    gRate = have.freq;
    OPL3_Reset(&gChip, gRate);
    gSf = mem ? tsf_load_memory(mem, size) : tsf_load_filename(soundfontPath.c_str());
    if (gSf) {
        tsf_set_output(gSf, TSF_STEREO_INTERLEAVED, gRate, -6.0f);
        tsf_set_max_voices(gSf, 64);
        SDL_Log("audio: %d Hz, soundfont %s", gRate, soundfontPath.c_str());
    } else {
        SDL_Log("audio: %d Hz, no soundfont at %s (Better instruments unavailable)", gRate, soundfontPath.c_str());
    }
    SDL_PauseAudioDevice(gDev, 0);
    return true;
}

void shutdown() {
    if (gDev) SDL_CloseAudioDevice(gDev);
    gDev = 0;
    if (gSf) tsf_close(gSf);
    gSf = nullptr;
}

void play(const std::string& name, const std::vector<uint8_t>* data) {
    if (!gDev || name == gName) return;
    SDL_LockAudioDevice(gDev);
    gName = name;
    gData = data && !data->empty() ? data : nullptr;
    if (gData) learnVoices();
    restartLocked();
    SDL_UnlockAudioDevice(gDev);
}

void stop() { play("", nullptr); }

void setMode(MusicMode m) {
    if (!gDev) { gMode = m; return; }
    SDL_LockAudioDevice(gDev);
    if (m != gMode) { gMode = m; restartLocked(); }
    SDL_UnlockAudioDevice(gDev);
}

void setVolume(int v) {
    if (gDev) SDL_LockAudioDevice(gDev);
    gVolume = std::max(0, std::min(10, v)) / 10.0f;
    if (gDev) SDL_UnlockAudioDevice(gDev);
}

bool enhancedAvailable() { return gSf != nullptr; }

void sfx(int id) {
    if (!gDev || !gSpk.on) return;
    auto segs = expandSfx(id);
    SDL_LockAudioDevice(gDev);
    gSpk.segs = std::move(segs);   // one at a time, as on the speaker
    gSpk.i = 0;
    gSpk.left = gSpk.segs.empty() ? 0 : gSpk.segs[0].secs;
    SDL_UnlockAudioDevice(gDev);
}

void setSfx(bool on) { gSpk.on = on; }

void hum(float level) { gHumWant = gSpk.on ? std::max(0.f, std::min(1.f, level)) : 0.f; }

void chip() {
    if (!gDev) return;
    SDL_LockAudioDevice(gDev);
    Chip& c = gChipFx;
    c.seed = c.seed * 69069u + 7u;
    c.len = c.left = gRate * 9 / 100;
    c.pitch = 1800.0f + (c.seed >> 22) * 1.6f;
    c.phase = 0;
    c.lp = 0;
    SDL_UnlockAudioDevice(gDev);
}

}  // namespace Music
