#pragma once
// CAW CONTROL BUS - every MIDI / key message inside CAW goes through here, once:
//
//   sources:  controller tracks (timeline playback), the MIDI-in device (Settings > MIDI), the
//             virtual controller, Csound / PD / SC MIDI out (engine_midi.h)
//   targets:  the VST tracks ("midi =" routing, engine_midi.h), the MIDI-out device, Csound (MIDI in +
//             sensekey), Pure Data ([notein] [ctlin] ... and [r caw-key]), SuperCollider (~cawmidiin, ~cawkey)
//
// The engines poll their own queue (one reader each), so no engine ever waits for another.
#include <array>
#include <chrono>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>
#include "patch_activity.h"

namespace ctrlbus {

struct Msg { int status = 0, d1 = 0, d2 = 0; bool key = false; bool down = false; int src = 0; };   // key: ASCII key event (d1 = code); src = ctrlbus::Src

// A single-producer-per-call, multi-reader ring: every reader keeps its own position.
struct Ring {
    static constexpr size_t kCap = 4096;
    std::array<Msg, kCap> buf{};
    std::atomic<uint64_t> head{0};
    std::mutex w;   // writers from several threads (UI, MIDI-in callback, engines)
    void push(const Msg& m) { std::lock_guard<std::mutex> l(w); const uint64_t h = head.load(std::memory_order_relaxed); buf[h % kCap] = m; head.store(h + 1, std::memory_order_release); }
};
inline Ring& ring() { static Ring r; return r; }
struct Reader {
    uint64_t pos = 0; bool started = false;
    template<class F> void drain(F&& f) {
        Ring& r = ring();
        const uint64_t h = r.head.load(std::memory_order_acquire);
        if (!started || h - pos > Ring::kCap) { pos = h; started = true; return; }   // new reader / fell behind: start at now
        for (; pos < h; ++pos) f(r.buf[pos % Ring::kCap]);
    }
};

// Where engine MIDI goes: to the VST tracks and the MIDI out (set by app.cpp).
inline void (*&toVst())(int, int, int) { static void (*f)(int, int, int) = nullptr; return f; }
inline void (*&toMidiOut())(int, int, int) { static void (*f)(int, int, int) = nullptr; return f; }

// Where a message came from decides where it goes (no loops, no double notes):
//   Track / Virtual  -> VST tracks, MIDI out, the engines, recording
//   Device (MIDI in) -> VST tracks, the engines, recording        (no MIDI thru: avoids hardware loops)
//   Engine (Csound / PD / SC MIDI out) -> VST tracks, MIDI out     (never back into the engines)
enum class Src { Track, Virtual, Device, Engine };
// Last time (steady clock, ms) a message came IN from the MIDI device or the virtual controller:
// the controller track's input LED lights while this is recent.
inline std::atomic<long long>& lastInputMs() { static std::atomic<long long> v{0}; return v; }
inline long long nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
inline bool inputActive(long long windowMs = 150) { return nowMs() - lastInputMs().load(std::memory_order_relaxed) < windowMs; }
inline void send(int status, int d1, int d2, Src src) {
    if (status < 0x80 || status > 0xEF) return;
    d1 &= 127; d2 &= 127;
    patchact::hit(patchact::midiSlot());   // Map score > Live
    if (src == Src::Device || src == Src::Virtual) lastInputMs().store(nowMs(), std::memory_order_relaxed);
    if (toVst()) toVst()(status, d1, d2);
    if (src != Src::Device && toMidiOut()) toMidiOut()(status, d1, d2);
    if (src != Src::Engine) { Msg m; m.status = status; m.d1 = d1; m.d2 = d2; m.src = (int)src; ring().push(m); }
}
// Engines only (their queues): no VST tracks, no MIDI out. A controller track with sends uses it for its engine targets
// (the VST targets are fed one by one through engine_midi.h).
inline void sendEngines(int status, int d1, int d2, Src src) {
    if (status < 0x80 || status > 0xEF) return;
    patchact::hit(patchact::midiSlot());
    Msg m; m.status = status; m.d1 = d1 & 127; m.d2 = d2 & 127; m.src = (int)src; ring().push(m);
}
// ASCII key from the virtual controller (or a controller track playing one back).
inline void key(int code, bool down, Src src) {
    patchact::hit(patchact::keySlot());
    if (src == Src::Device || src == Src::Virtual) lastInputMs().store(nowMs(), std::memory_order_relaxed);
    Msg m; m.key = true; m.down = down; m.d1 = code; m.src = (int)src; ring().push(m); }

}  // namespace ctrlbus
