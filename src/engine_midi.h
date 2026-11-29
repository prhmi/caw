#pragma once
// ENGINE MIDI -> VST TRACKS. Csound, Pure Data and SuperCollider send ordinary MIDI with their own
// MIDI-out objects; CAW hands the bytes straight to the VST tracks (no conversion, no extra language):
//   Csound   midiout / noteondur / noteondur2 / midion / outkc / outic ...   (CAW is Csound's MIDI-out device)
//   PD       [noteout] [ctlout] [bendout] [pgmout] [touchout] [polytouchout]  (libpd's MIDI hooks)
//   SC       Pbind(\type, \midi, \midiout, ~cawmidi, ...)  or  ~cawmidi.noteOn(0, 60, 100)
// Which track hears what is set in the track's Routing window (the same text as out<n> = in<m>):
//   midi = all        every engine MIDI message (the default of a VSTi)
//   midi = 2          only MIDI channel 2            midi = 1, 3   channels 1 and 3
//   midi = off        nothing (the default of a VSTe - a VSTe hears MIDI only when you set it)
//   p1 = cc20         CC 20 moves the track's picked parameter P1 (0..127 -> 0..1) instead of going
//                     to the plugin - for plugins without their own MIDI learn
// Messages go to the VST engine's next audio block (block accurate). Thread safe: the engines call
// fromEngine() on their own threads.
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>
#include "ctrl_bus.h"

namespace cawmidi {

struct Target {
    int trackId = 0;
    unsigned channels = 0;          // bit c = MIDI channel c+1 accepted (0 = none)
    std::array<int, 128> ccToP{};   // ccToP[cc] = picked parameter slot 0..7, -1 = to the plugin
};
struct Table { std::vector<Target> targets; };

inline std::mutex& tableMutex() { static std::mutex m; return m; }
inline std::shared_ptr<const Table>& table() { static std::shared_ptr<const Table> t = std::make_shared<Table>(); return t; }
inline std::atomic<bool>& engineOn() { static std::atomic<bool> on{false}; return on; }

// The routing text of one VST track -> its MIDI target.
inline Target parse(int trackId, bool instrument, const std::string& code) {
    Target t; t.trackId = trackId; t.channels = instrument ? 0xFFFFu : 0u; t.ccToP.fill(-1);
    std::istringstream in(code); std::string line;
    while (std::getline(in, line)) {
        const size_t hash = line.find('#'); if (hash != std::string::npos) line.resize(hash);
        std::string s; for (char c : line) if (!std::isspace((unsigned char)c)) s += (char)std::tolower((unsigned char)c);
        if (s.rfind("midi=", 0) == 0) {
            const std::string v = s.substr(5);
            if (v == "all" || v == "omni") t.channels = 0xFFFFu;
            else if (v == "off" || v == "none" || v == "0") t.channels = 0;
            else {
                t.channels = 0; std::stringstream list(v); std::string n;
                while (std::getline(list, n, ',')) { const int c = std::atoi(n.c_str()); if (c >= 1 && c <= 16) t.channels |= 1u << (c - 1); }
            }
        } else if (s.size() >= 6 && s[0] == 'p' && s[1] >= '1' && s[1] <= '8' && s.compare(2, 3, "=cc") == 0) {
            const int cc = std::atoi(s.c_str() + 5);
            if (cc >= 0 && cc < 128) t.ccToP[(size_t)cc] = s[1] - '1';
        }
    }
    return t;
}
inline void setTable(std::shared_ptr<const Table> t) { std::lock_guard<std::mutex> lock(tableMutex()); table() = std::move(t); }
inline std::shared_ptr<const Table> getTable() { std::lock_guard<std::mutex> lock(tableMutex()); return table(); }

// The sink: set once at startup (app.cpp) to the VST engine (stageMidi / pushParamOverride).
struct Sink {
    void (*midi)(int trackId, int status, int d1, int d2) = nullptr;
    void (*param)(int trackId, int slot, double value) = nullptr;
};
inline Sink& sink() { static Sink s; return s; }

// One MIDI message -> the VST tracks (their "midi =" routing). Called by ctrl_bus.h for every
// source (controller tracks, MIDI-in device, virtual controller, engine MIDI out).
inline void route(int status, int d1, int d2) {
    if (status < 0x80 || status > 0xEF) return;          // channel messages only (no sysex / clock)
    if (!engineOn().load(std::memory_order_acquire) || !sink().midi) return;   // the VST engine is off: nothing can play it
    const int ch = status & 0x0F, type = status & 0xF0;
    const auto t = getTable();
    for (const Target& tg : t->targets) {
        if (!(tg.channels & (1u << ch))) continue;
        if (type == 0xB0 && d1 >= 0 && d1 < 128 && tg.ccToP[(size_t)d1] >= 0) {
            if (sink().param) sink().param(tg.trackId, tg.ccToP[(size_t)d1], d2 / 127.0);
            continue;
        }
        sink().midi(tg.trackId, status, d1 & 0x7F, d2 & 0x7F);
    }
}

// One complete MIDI message OUT OF an engine (Csound / PD / SC): to the VST tracks and the MIDI
// out, never back into the engines (no feedback loops).
inline void message(int status, int d1, int d2) { ctrlbus::send(status, d1, d2, ctrlbus::Src::Engine); }

// Raw MIDI bytes (Csound's MIDI-out writes): running status is handled per caller.
struct Parser {
    int status = 0, need = 0, have = 0; int d[2] = {0, 0};
    void feed(const unsigned char* b, int n) {
        for (int i = 0; i < n; ++i) {
            const int x = b[i];
            if (x >= 0xF8) continue;                         // realtime bytes
            if (x >= 0x80) {
                if (x >= 0xF0) { status = 0; need = 0; continue; }   // system common / sysex: ignored
                status = x; have = 0;
                const int ty = x & 0xF0; need = (ty == 0xC0 || ty == 0xD0) ? 1 : 2;
                continue;
            }
            if (!status) continue;
            d[have++] = x;
            if (have == need) { message(status, d[0], need == 2 ? d[1] : 0); have = 0; }
        }
    }
};
inline void fromEngine(const unsigned char* bytes, int n) {
    thread_local Parser p;
    p.feed(bytes, n);
}

// SuperCollider prints "CAWMIDI <status> <d1> <d2>" (~cawmidi): true when the line was one.
inline bool line(const std::string& l) {
    const size_t at = l.find("CAWMIDI ");
    if (at == std::string::npos) return false;
    std::istringstream in(l.substr(at + 8));
    int s = 0, a = 0, b = 0;
    if (in >> s >> a) { in >> b; message(s, a, b); }
    return true;
}

}  // namespace cawmidi
