#pragma once
// PATCH ACTIVITY (Score > Map score > Live): every bridge counts what passes through it - an audio bus
// block that carries signal, a hub number that changed, a MIDI message, a key. The engines only add to
// a counter (lock-free after the first use of a name); the Map window compares the counters frame by
// frame and lights what moved. Always on: one atomic add per block / message costs nothing.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace patchact {
struct Slot { std::atomic<std::uint64_t> hits{0}; std::atomic<float> peak{0.f}; };
inline std::mutex& m() { static std::mutex x; return x; }
inline std::map<std::string, std::shared_ptr<Slot>>& slots() { static auto* s = new std::map<std::string, std::shared_ptr<Slot>>(); return *s; }
// kind 0 audio, 1 number, 2 MIDI, 3 keys; names are lower-case-insensitive as written in the code
inline std::shared_ptr<Slot> slot(int kind, const std::string& name) {
    const std::string key = std::to_string(kind) + ":" + name;
    std::lock_guard<std::mutex> l(m());
    auto& s = slots()[key];
    if (!s) s = std::make_shared<Slot>();
    return s;
}
inline std::atomic<bool>& enabled() { static std::atomic<bool> on{true}; return on; }   // kept for callers; always counting
// audio: count a block that is not silent
inline void audio(Slot& s, const float* lr, size_t frames) {
    float pk = 0.f;
    for (size_t i = 0; i < frames * 2; ++i) { const float v = std::fabs(lr[i]); if (v > pk) pk = v; }
    if (pk > 0.0002f) { s.hits.fetch_add(1, std::memory_order_relaxed); s.peak.store(pk, std::memory_order_relaxed); }
}
inline void hit(Slot& s) { s.hits.fetch_add(1, std::memory_order_relaxed); }
inline void hit(int kind, const std::string& name) { hit(*slot(kind, name)); }   // UI / non-real-time callers
inline std::uint64_t hits(int kind, const std::string& name) { return slot(kind, name)->hits.load(std::memory_order_relaxed); }
// for the real-time MIDI path: the two fixed slots, made once
inline Slot& midiSlot() { static std::shared_ptr<Slot> s = slot(2, ""); return *s; }
inline Slot& keySlot() { static std::shared_ptr<Slot> s = slot(3, ""); return *s; }
}  // namespace patchact
