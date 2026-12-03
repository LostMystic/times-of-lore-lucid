// Music: plays the original game's AdLib tunes (*.M, decoded by tools/extract_assets.py).
//
// One player reads a tune's command stream at 60 ticks a second, as the original's timer
// interrupt did, and produces AdLib (OPL2) register writes. They go either to an emulated chip
// (Nuked-OPL3: "Original") or to a translator that turns key-ons, pitches and volumes into
// SoundFont notes played by TinySoundFont ("Better instruments"), choosing an instrument for each
// of the tune's AdLib voices from its envelope, feedback and register.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum class MusicMode { Off = 0, Original = 1, Enhanced = 2 };

namespace Music {
// Opens the audio device. soundfont: file for Enhanced (may be missing: Enhanced then plays as
// Original).
// (Or the soundfont in memory, when the program carries it: mem/size.)
bool init(const std::string& soundfontPath, const void* mem = nullptr, int size = 0);
void shutdown();
// Plays a tune (the decoded *.M bytes); the same tune already playing carries on. Empty: silence.
void play(const std::string& name, const std::vector<uint8_t>* data);
void stop();
void setMode(MusicMode m);
void setVolume(int v);  // 0..10
bool enhancedAvailable();
void chip();  // the chisel sound of the title's carving
void sfx(int id);   // one of the game's sound effects (0-27, sfx_programs.h)
void setSfx(bool on);
// A low, soft hum (this port: the Dark Forest's stone circle), 0 (off) .. 1; it fades in and out.
void hum(float level);
}
