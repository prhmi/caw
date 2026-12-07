#pragma once
// CONTROLLER TRACKS (kind 8) - the MIDI / key data track of CAW.
//
//   A controller track holds ControlEvents (notes, CC, pitch bend, aftertouch, program change and
//   ASCII keys) on the timeline, plus CC lanes. When the transport plays, every event is sent at its
//   time through ONE path:  ctrlbus::send()  ->  the VST tracks ("midi =" routing), the hardware MIDI
//   out (Settings > MIDI), Csound (its MIDI-in opcodes and sensekey), Pure Data ([notein] [ctlin]
//   [r caw-key]) and SuperCollider (~cawmidiin / ~cawkey).
//
//   Import:  a Standard MIDI File (type 0 / 1, the export of any DAW incl. Cubase) -> one controller
//            track per MIDI track that has events: notes, every CC, bend, aftertouch, program
//            changes; the tempo map is applied (tick -> seconds).
//   Lanes:   "cc<N>", "bend", "at" (channel aftertouch) are CC lanes (draw them like automation);
//            "caw:<Track>:P<N>" is a CAW automation lane that moves P1..P8 of that VST track.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include "model.h"

namespace ctrl {

// one event. type: 0x80..0xE0 = the MIDI status type (channel in `ch`), 0x100 = ASCII key down,
// 0x101 = ASCII key up (a = key code).
struct Event {
    double t = 0.0;
    int type = 0x90, ch = 0, a = 0, b = 0;
    double dur = 0.0;   // notes: length (the note-off is generated), 0 = a separate note-off event exists
};
inline bool isKey(const Event& e) { return e.type == 0x100 || e.type == 0x101; }

// ---------------------------------------------------------------- Standard MIDI File reader
struct MidiTrack { std::string name; std::vector<Event> events; };

inline bool readMidiFile(const std::string& path, std::vector<MidiTrack>& out, std::string& err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { err = "could not open the file"; return false; }
    std::vector<unsigned char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t p = 0;
    auto u32 = [&](size_t at) { return (uint32_t)d[at] << 24 | (uint32_t)d[at + 1] << 16 | (uint32_t)d[at + 2] << 8 | d[at + 3]; };
    auto u16 = [&](size_t at) { return (uint32_t)d[at] << 8 | d[at + 1]; };
    if (d.size() < 14 || std::string((const char*)d.data(), 4) != "MThd") { err = "not a MIDI file (no MThd)"; return false; }
    const uint32_t hlen = u32(4);
    const int format = (int)u16(8), ntrk = (int)u16(10), div = (int)u16(12);
    if (format > 2) { err = "unknown MIDI file format"; return false; }
    if (div & 0x8000) { err = "SMPTE time code files are not supported (use ticks per quarter)"; return false; }
    const int ppq = std::max(1, div);
    p = 8 + hlen;
    struct Raw { uint64_t tick; Event e; };
    struct Tempo { uint64_t tick; double usPerQ; };
    std::vector<std::vector<Raw>> raws; std::vector<std::string> names; std::vector<Tempo> tempos;
    for (int tr = 0; tr < ntrk && p + 8 <= d.size(); ++tr) {
        if (std::string((const char*)d.data() + p, 4) != "MTrk") { p += 8 + u32(p + 4); --tr; continue; }
        const size_t end = std::min(d.size(), p + 8 + u32(p + 4));
        size_t q = p + 8; p = end;
        uint64_t tick = 0; int run = 0;
        std::vector<Raw> rv; std::string name;
        auto vlq = [&]() { uint32_t v = 0; for (int k = 0; k < 4 && q < end; ++k) { const unsigned char c = d[q++]; v = (v << 7) | (c & 0x7F); if (!(c & 0x80)) break; } return v; };
        while (q < end) {
            tick += vlq();
            if (q >= end) break;
            int st = d[q];
            if (st == 0xFF) {
                ++q; if (q >= end) break;
                const int type = d[q++]; const uint32_t len = vlq();
                if (q + len > end) break;
                if (type == 0x51 && len == 3) tempos.push_back({tick, (double)((uint32_t)d[q] << 16 | (uint32_t)d[q + 1] << 8 | d[q + 2])});
                else if (type == 0x03 && name.empty()) name.assign((const char*)d.data() + q, len);
                q += len; continue;
            }
            if (st == 0xF0 || st == 0xF7) { ++q; const uint32_t len = vlq(); q += len; continue; }   // sysex: skipped
            if (st & 0x80) { run = st; ++q; } else st = run;
            if (!(st & 0x80)) break;
            const int ty = st & 0xF0, ch = st & 0x0F;
            const int n = (ty == 0xC0 || ty == 0xD0) ? 1 : 2;
            if (q + n > end) break;
            Raw r; r.tick = tick; r.e.type = ty; r.e.ch = ch; r.e.a = d[q]; r.e.b = n == 2 ? d[q + 1] : 0;
            q += n;
            if (ty == 0x90 && r.e.b == 0) r.e.type = 0x80;   // note-on velocity 0 = note-off
            rv.push_back(r);
        }
        raws.push_back(std::move(rv)); names.push_back(name);
    }
    // tempo map: ticks -> seconds
    std::stable_sort(tempos.begin(), tempos.end(), [](const Tempo& a, const Tempo& b) { return a.tick < b.tick; });
    if (tempos.empty() || tempos.front().tick != 0) tempos.insert(tempos.begin(), {0, 500000.0});
    auto seconds = [&](uint64_t tick) {
        double s = 0.0; uint64_t at = 0; double us = tempos.front().usPerQ;
        for (const Tempo& tp : tempos) {
            if (tp.tick >= tick) break;
            s += (double)(tp.tick - at) * us / 1e6 / ppq; at = tp.tick; us = tp.usPerQ;
        }
        return s + (double)(tick - at) * us / 1e6 / ppq;
    };
    for (size_t i = 0; i < raws.size(); ++i) {
        MidiTrack mt; mt.name = names[i];
        // notes: pair on/off into one event with a duration (CAW draws and edits notes as boxes)
        std::map<int, std::vector<size_t>> open;   // ch*128+pitch -> indexes of open notes
        for (const Raw& r : raws[i]) {
            Event e = r.e; e.t = seconds(r.tick);
            if (e.type == 0x90) { open[e.ch * 128 + e.a].push_back(mt.events.size()); mt.events.push_back(e); }
            else if (e.type == 0x80) {
                auto& v = open[e.ch * 128 + e.a];
                if (!v.empty()) { Event& on = mt.events[v.front()]; on.dur = std::max(0.001, e.t - on.t); v.erase(v.begin()); }
            } else mt.events.push_back(e);
        }
        for (auto& kv : open) for (size_t k : kv.second) mt.events[k].dur = 0.25;   // never closed
        if (!mt.events.empty()) out.push_back(std::move(mt));
    }
    if (out.empty()) { err = "the file has no note or controller events"; return false; }
    return true;
}

// ---------------------------------------------------------------- Standard MIDI File writer (export)
inline bool writeMidiFile(const std::string& path, const std::vector<Event>& evs, std::string& err) {
    const int ppq = 960; const double usPerQ = 500000.0;   // 120 bpm: 1 s = 1920 ticks
    struct M { uint64_t tick; int order; unsigned char b[3]; int n; };
    std::vector<M> ms;
    auto tk = [&](double s) { return (uint64_t)std::llround(std::max(0.0, s) * 1e6 / usPerQ * ppq); };
    for (const Event& e : evs) {
        if (isKey(e)) continue;
        const int n = (e.type == 0xC0 || e.type == 0xD0) ? 2 : 3;
        M m{tk(e.t), 1, {(unsigned char)(e.type | (e.ch & 15)), (unsigned char)(e.a & 127), (unsigned char)(e.b & 127)}, n};
        ms.push_back(m);
        if (e.type == 0x90 && e.dur > 0) ms.push_back({tk(e.t + e.dur), 0, {(unsigned char)(0x80 | (e.ch & 15)), (unsigned char)(e.a & 127), 0}, 3});
    }
    std::stable_sort(ms.begin(), ms.end(), [](const M& a, const M& b) { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });
    std::vector<unsigned char> trk;
    auto vlq = [&](uint64_t v) { unsigned char buf[5]; int n = 0; buf[n++] = v & 0x7F; while ((v >>= 7)) buf[n++] = 0x80 | (v & 0x7F); while (n) trk.push_back(buf[--n]); };
    trk.insert(trk.end(), {0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20});
    uint64_t last = 0;
    for (const M& m : ms) { vlq(m.tick - last); last = m.tick; trk.insert(trk.end(), m.b, m.b + m.n); }
    trk.insert(trk.end(), {0x00, 0xFF, 0x2F, 0x00});
    std::ofstream f(path, std::ios::binary);
    if (!f) { err = "could not write the file"; return false; }
    auto w32 = [&](uint32_t v) { const char b[4] = {(char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v}; f.write(b, 4); };
    f.write("MThd", 4); w32(6); f.put(0); f.put(0); f.put(0); f.put(1); f.put((char)(ppq >> 8)); f.put((char)(ppq & 255));
    f.write("MTrk", 4); w32((uint32_t)trk.size()); f.write((const char*)trk.data(), (std::streamsize)trk.size());
    return (bool)f;
}

// ---------------------------------------------------------------- lanes <-> events
// A CC lane named "cc7" (0..127), "bend" (-8192..8191 shown as 0..1 with 0.5 = centre) or "at".
// MIDI import puts controller data into lanes (editable like automation); playback reads the lanes.
inline bool laneIsMidi(const std::string& name, int& type, int& num) {
    if (name.rfind("cc", 0) == 0 && name.size() > 2) { num = std::atoi(name.c_str() + 2); type = 0xB0; return num >= 0 && num < 128; }
    if (name == "bend") { type = 0xE0; num = 0; return true; }
    if (name == "at") { type = 0xD0; num = 0; return true; }
    return false;
}
// "caw:<Track>:P<N>" -> track name + slot 0..7
inline bool laneIsCaw(const std::string& name, std::string& track, int& slot) {
    if (name.rfind("caw:", 0) != 0) return false;
    const size_t c = name.find(":P", 4);
    if (c == std::string::npos) return false;
    track = name.substr(4, c - 4); slot = std::atoi(name.c_str() + c + 2) - 1;
    return slot >= 0 && slot < 8 && !track.empty();
}

// ---------------------------------------------------------------- "snd" NOTE destinations, resolved
// A controller track's NOTE-kind routes (Track::CtrlRoute, kind 0), resolved to concrete targets -
// shared by every engine so each can inject these notes through the EXACT mechanism a real MIDI
// clip assigned to that same clip already uses there (a Csound score event, a Pure Data plan note,
// a VSTi/VSTe direct-scheduled note, a sample-track note voice), instead of a live MIDI message.
// targetClipId is 0 only for a VST track (which has no clip-scoped note mechanism to match) or a
// Csound/Pure Data "track" mode route whose target track happens to have no clips at all.
struct NoteTarget { int targetTrackId = 0; int targetClipId = 0; int targetKind = 0; };

// The "track" mode (CtrlRoute::mode == 0) heuristic for Csound / Pure Data / the sample engine - all
// three are clip-scoped, like Csound/PD's own cawget and the sample engine's MIDI-lane note trigger.
// The SAME rule the massign-based routing originally used for Csound: the first clip whose code
// reads MIDI input, else the track's first clip. One clip per track keeps this a
// one-instrument-per-track shortcut, exactly like picking a specific clip by name (mode 1) does for
// a track with several clips.
inline int firstMidiReadingClipId(const Track& t) {
    if (t.clips.empty()) return 0;
    static const char* needles[] = {"notnum", "veloc", "cpsmidi", "massign", "midiin", "ctrl7", "notein"};
    for (const Clip& c : t.clips)
        for (const char* n : needles)
            if (c.code.find(n) != std::string::npos) return c.id;
    return t.clips.front().id;
}

inline std::vector<NoteTarget> noteTargets(const Project& p, const Track& ct) {
    std::vector<NoteTarget> out;
    for (const Track::CtrlRoute& r : ct.ctrlRoutes) {
        if (!r.on || r.kind != 0 || r.name.empty()) continue;
        for (const Track& tr : p.tracks) {
            if (tr.id == ct.id) continue;
            const bool isVst = tr.kind == 3 || tr.kind == 4;
            const bool isClipScoped = tr.kind == 0 || tr.kind == 6 || tr.kind == 7;   // Csound / Pure Data / sample
            const bool isEngine = isClipScoped || tr.kind == 5;                       // + SuperCollider (track-scoped only)
            if (!isVst && !isEngine) continue;
            bool hit = false; int clipId = 0;
            if (r.mode == 0) {
                if (tr.name != r.name) continue;
                hit = true;
                if (isClipScoped) clipId = firstMidiReadingClipId(tr);
            } else {
                for (const Clip& c : tr.clips) if (c.name == r.name) { hit = true; clipId = c.id; break; }
            }
            if (!hit) continue;
            bool dup = false;
            for (const NoteTarget& o : out) if (o.targetTrackId == tr.id && o.targetClipId == clipId) dup = true;
            if (!dup) out.push_back({tr.id, clipId, tr.kind});
        }
    }
    return out;
}

}  // namespace ctrl
