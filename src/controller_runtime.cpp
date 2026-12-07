#include "app_shared.h"
#include "controller_track.h"
#include "ctrl_bus.h"
#include "engine_midi.h"
#include "midi_devices.h"
#include "touch_gestures.h"
#include "vst_script.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

// src/controller_runtime.cpp - controller tracks (kind 8) and the VIRTUAL CONTROLLER.
//   * playback: once per UI frame the events between the last and the current playhead go out
//     through ctrl_bus (notes, programs, keys; CC / bend / aftertouch lanes are sampled and sent when
//     the value changes; caw:<Track>:P<N> lanes move the VST track's picked parameter).
//   * recording: an armed track (R) records everything that arrives from the MIDI-in device and
//     the virtual controller while the transport plays (notes with their length, CC into lanes, keys).
//   * import / export of Standard MIDI Files.
//   * the virtual controller window: computer keyboard -> notes or ASCII keys, an X/Y pad -> two CCs
//     (or bend + mod wheel) and a gate note.

namespace {

// ---------------------------------------------------------------- playback
double g_lastT = -1.0;
bool g_wasRun = false;
std::map<std::pair<int, std::string>, int> g_laneSent;   // (track, lane) -> last sent 0..16383 value
struct Hanging { int ch, pitch; double end; int trackId; };
std::vector<Hanging> g_hanging;

int laneSendValue(int type, double v) {   // lane value 0..1 -> MIDI data
    v = std::max(0.0, std::min(1.0, v));
    return type == 0xE0 ? (int)std::lround(v * 16383.0) : (int)std::lround(v * 127.0);
}
void sendLane(int type, int ch, int num, int value) {
    if (type == 0xB0) ctrlbus::send(0xB0 | ch, num, value, ctrlbus::Src::Track);
    else if (type == 0xD0) ctrlbus::send(0xD0 | ch, value, 0, ctrlbus::Src::Track);
    else ctrlbus::send(0xE0 | ch, value & 127, value >> 7, ctrlbus::Src::Track);
}
void routedMidi(const Track& ct, int status, int d1, int d2);
void hangingOff(const Hanging& h) {   // the note-off goes where the note went
    for (const Track& t : g_proj.tracks) if (t.id == h.trackId && t.kind == 8) { routedMidi(t, 0x80 | h.ch, h.pitch, 0); return; }
    ctrlbus::send(0x80 | h.ch, h.pitch, 0, ctrlbus::Src::Track);
}
void allOff() {
    for (const Hanging& h : g_hanging) hangingOff(h);
    g_hanging.clear();
}

bool trackAudible(const Track& t, bool anySolo) { return !t.muted && (!anySolo || t.solo); }

// ---- SENDS of a controller track (the SND window). No routes = the old behaviour (everything everywhere).
struct Dest { const Track* track; const Track::CtrlRoute* route; };
bool isVstKind(int k) { return k == 3 || k == 4; }
bool isEngineKind(int k) { return k == 0 || k == 5 || k == 6 || k == 7; }
// kind: 0 = NOTE-kind routes (resolveDests for routedMidi), 1 = CC-kind routes (routedLane).
void resolveDests(const Track& ct, std::vector<Dest>& out, int kind) {
    out.clear();
    for (const Track::CtrlRoute& r : ct.ctrlRoutes) {
        if (!r.on || r.kind != kind || r.name.empty()) continue;
        for (const Track& tr : g_proj.tracks) {
            if (tr.id == ct.id || !(isVstKind(tr.kind) || isEngineKind(tr.kind))) continue;
            bool hit = false;
            if (r.mode == 0) hit = tr.name == r.name;
            else for (const Clip& c : tr.clips) if (c.name == r.name) { hit = true; break; }
            if (!hit) continue;
            bool dup = false;
            for (const Dest& d : out) if (d.track->id == tr.id && d.route->ccAs == r.ccAs) dup = true;
            if (!dup) out.push_back({&tr, &r});
        }
    }
}
// notes, programs and every other MIDI message of the track. NOTE ON / OFF (0x90 / 0x80) to a VST,
// Csound, Pure Data or sample destination is NOT sent live here once any NOTE route exists for this
// track - those four already receive the SAME notes through the exact mechanism their own "MIDI
// clip" uses (buildVstSoloNotes / timelineEvents / pd_timeline::makePlan / the sample note voices;
// see controller_track.h's ctrl::noteTargets), read directly from ct.ctrlEvents, not from this live
// per-event call. SuperCollider has no such per-clip mechanism, so its notes stay live. Every other
// message (program change, etc.) is unaffected and always sent live, exactly as before.
void routedMidi(const Track& ct, int status, int d1, int d2) {
    bool hasNoteRoute = false;
    for (const Track::CtrlRoute& r : ct.ctrlRoutes) if (r.on && r.kind == 0 && !r.name.empty()) { hasNoteRoute = true; break; }
    if (!hasNoteRoute) { ctrlbus::send(status, d1, d2, ctrlbus::Src::Track); return; }   // no NOTE destinations set: the old behaviour (everything everywhere) for this kind
    const int ty = status & 0xF0;
    const bool isNote = ty == 0x90 || ty == 0x80;
    std::vector<Dest> dests; resolveDests(ct, dests, /*kind=*/0);
    bool enginesDone = false;
    bool anyPdTarget = false;
    for (const Dest& d : dests) if (d.track->kind == 6) anyPdTarget = true;
    std::set<int> vstDone;
    for (const Dest& d : dests) {
        if (isVstKind(d.track->kind)) {
            if (isNote) continue;   // delivered by buildVstSoloNotes() instead, exactly like a MIDI clip
            if (!vstDone.insert(d.track->id).second) continue;
            if (cawmidi::engineOn().load(std::memory_order_acquire) && cawmidi::sink().midi) cawmidi::sink().midi(d.track->id, status, d1 & 0x7F, d2 & 0x7F);
        } else if (!enginesDone) {   // the engines read one shared MIDI queue
            // Csound / Pure Data / sample: delivered structurally instead (see the comment above).
            // SuperCollider has no such mechanism and stays live - EXCEPT when this same route list
            // also targets Pure Data: PD's live note path broadcasts to every open patch (not just
            // the intended target), so sending live here would double-trigger that PD clip. In that
            // one combination SuperCollider misses this note rather than risk the double-trigger.
            if (isNote && (d.track->kind != 5 || anyPdTarget)) continue;
            ctrlbus::sendEngines((status & 0xF0) | (ct.ctrlChannel & 15), d1, d2, ctrlbus::Src::Track);
            enginesDone = true;
        }
    }
}
// a CC / bend / aftertouch lane value: v01 = 0..1, data = the MIDI data (0..127 or 0..16383)
void routedLane(const Track& ct, const std::string& lane, int type, int ch, int num, int data, double v01);
void sendLane(int type, int ch, int num, int value);
void routedLane(const Track& ct, const std::string& lane, int type, int ch, int num, int data, double v01) {
    bool hasCcRoute = false;
    for (const Track::CtrlRoute& r : ct.ctrlRoutes) if (r.on && r.kind == 1 && !r.name.empty()) { hasCcRoute = true; break; }
    if (!hasCcRoute) { sendLane(type, ch, num, data); return; }   // no CC destinations set: the old behaviour (everything everywhere) for this kind
    std::vector<Dest> dests; resolveDests(ct, dests, /*kind=*/1);
    for (const Dest& d : dests) {
        if (isVstKind(d.track->kind)) {
            if (!cawmidi::engineOn().load(std::memory_order_acquire)) continue;
            if (d.route->ccAs == 1) {   // parameters P1..P8 of the plugin: the lane's own position among this track's CC / bend / aftertouch lanes picks the slot
                const int idx = controllerParamNo(ct, lane) - 1;
                if (idx >= 0 && idx < 8 && cawmidi::sink().param) cawmidi::sink().param(d.track->id, idx, std::max(0.0, std::min(1.0, v01)));
            } else if (cawmidi::sink().midi) {
                if (type == 0xB0) cawmidi::sink().midi(d.track->id, 0xB0 | ch, num, data);
                else if (type == 0xD0) cawmidi::sink().midi(d.track->id, 0xD0 | ch, data, 0);
                else cawmidi::sink().midi(d.track->id, 0xE0 | ch, data & 127, data >> 7);
            }
        } else {   // an engine track: the hub channel is "<lane>_<ControllerTrackName>" - the
                    // destination clip reads it with the plain cawr/[r $0-cawr-..]/~cawr hub read, like
                    // any clip already reads a value another clip sent.
            const std::string hubName = controllerHubLaneName(ct.name, lane);
            const double hv = std::max(0.0, std::min(1.0, v01));
            g_cawHub.send(hubName, hv);   // "<lane>_<ControllerTrack>": unique per controller track (cc1 of Controller1 and cc1 of Controller2 never collide)
            static std::set<std::string> loggedOnce;   // diagnostic: one console line per target and lane, the first time THIS send actually fires
            if (loggedOnce.insert(d.track->name + "/" + hubName).second)
                logLine("[caw] \"" + ct.name + "\" sends " + lane + " to \"" + d.track->name + "\" - read it there as \"" + hubName + "\": "
                        + (d.track->kind == 6 ? "[r $0-cawr-" + hubName + "] (Pure Data)"
                           : d.track->kind == 5 ? "~cawr[\\" + hubName + "] (SuperCollider: a live signal inside a synth)"
                           : "kVal cawr \"" + hubName + "\" (Csound / sample)"));
        }
    }
}

void playRange(double t0, double t1, bool jumped) {
    bool anySolo = false;
    for (const Track& t : g_proj.tracks) if (t.solo && !t.muted) anySolo = true;
    for (Track& t : g_proj.tracks) {
        if (t.kind != 8 || !trackAudible(t, anySolo)) continue;
        for (const Track::CtrlEvent& e : t.ctrlEvents) {
            if (e.t < t0 || e.t >= t1) continue;
            if (e.type == 0x90) {
                routedMidi(t, 0x90 | (e.ch & 15), e.a, std::max(1, e.b));
                g_hanging.push_back({e.ch & 15, e.a, e.t + std::max(0.005, e.dur), t.id});
            } else if (e.type == 0x100) {
                ctrlbus::key(e.a, true, ctrlbus::Src::Track);
                ctrlbus::key(e.a, false, ctrlbus::Src::Track);   // keys play back as a press (sensekey semantics)
            } else if (e.type >= 0x80 && e.type <= 0xE0) {
                routedMidi(t, e.type | (e.ch & 15), e.a, e.b);
            }
        }
        // lanes: sample at t1, send on change (after a jump: always)
        for (const auto& [name, pts] : t.automation) {
            if (pts.empty()) continue;
            int type = 0, num = 0; std::string vt; int slot = -1;
            const double v = autoValueAt(pts, t1, -1.0);
            if (v < 0.0) continue;
            if (ctrl::laneIsMidi(name, type, num)) {
                const int send = laneSendValue(type, v);
                int& last = g_laneSent[{t.id, name}];
                if (!jumped && last == send + 1) continue;
                last = send + 1;
                routedLane(t, name, type, t.ctrlChannel, num, send, v);
            } else if (ctrl::laneIsCaw(name, vt, slot)) {
                const int send = (int)std::lround(std::max(0.0, std::min(1.0, v)) * 10000.0);
                int& last = g_laneSent[{t.id, name}];
                if (!jumped && last == send + 1) continue;
                last = send + 1;
                for (const Track& target : g_proj.tracks)
                    if ((target.kind == 3 || target.kind == 4) && (target.name == vt) && g_vstEngineOn)
                        vstSolo().pushParamOverride(target.id, slot, std::max(0.0, std::min(1.0, v)));
            }
        }
    }
    for (size_t i = 0; i < g_hanging.size();) {
        if (g_hanging[i].end <= t1) { hangingOff(g_hanging[i]); g_hanging[i] = g_hanging.back(); g_hanging.pop_back(); }
        else ++i;
    }
}

// ---------------------------------------------------------------- recording
ctrlbus::Reader g_recReader;
struct OpenNote { double t; int vel; };
std::map<std::pair<int, int>, OpenNote> g_recOpen;   // (ch, pitch) -> start
std::map<int, double> g_keyOpen;                      // key code -> start
std::map<std::string, std::vector<AutoPoint>> g_recLanes;   // lane name -> points (merged into each armed track at stop)
std::vector<Track::CtrlEvent> g_recEvents;
double g_recFrom = 0.0;

void recordMsg(const ctrlbus::Msg& m) {
    if (m.src != (int)ctrlbus::Src::Device && m.src != (int)ctrlbus::Src::Virtual) return;   // only what you play
    const double now = g_play;
    if (m.key) {
        if (m.down) g_keyOpen[m.d1] = now;
        else {
            auto it = g_keyOpen.find(m.d1);
            const double st = it != g_keyOpen.end() ? it->second : now;
            Track::CtrlEvent e; e.t = st; e.type = 0x100; e.a = m.d1; e.b = 1; e.dur = std::max(0.005, now - st);
            g_recEvents.push_back(e);
            if (it != g_keyOpen.end()) g_keyOpen.erase(it);
        }
        return;
    }
    const int ty = m.status & 0xF0, ch = m.status & 15;
    if (ty == 0x90 && m.d2 > 0) { g_recOpen[{ch, m.d1}] = {now, m.d2}; return; }
    if (ty == 0x80 || (ty == 0x90 && m.d2 == 0)) {
        auto it = g_recOpen.find({ch, m.d1});
        if (it == g_recOpen.end()) return;
        Track::CtrlEvent e; e.t = it->second.t; e.type = 0x90; e.ch = ch; e.a = m.d1; e.b = it->second.vel; e.dur = std::max(0.005, now - it->second.t);
        g_recEvents.push_back(e); g_recOpen.erase(it); return;
    }
    if (ty == 0xB0) { g_recLanes["cc" + std::to_string(m.d1)].push_back({now, m.d2 / 127.0, true}); return; }
    if (ty == 0xE0) { g_recLanes["bend"].push_back({now, ((m.d2 << 7) | m.d1) / 16383.0, true}); return; }
    if (ty == 0xD0) { g_recLanes["at"].push_back({now, m.d1 / 127.0, true}); return; }
    if (ty == 0xC0) { Track::CtrlEvent e; e.t = now; e.type = 0xC0; e.ch = ch; e.a = m.d1; e.b = 0; e.dur = 0; g_recEvents.push_back(e); }
}

void finishRecording() {
    const double now = g_play;
    for (auto& kv : g_recOpen) { Track::CtrlEvent e; e.t = kv.second.t; e.type = 0x90; e.ch = kv.first.first; e.a = kv.first.second; e.b = kv.second.vel; e.dur = std::max(0.005, now - kv.second.t); g_recEvents.push_back(e); }
    for (auto& kv : g_keyOpen) { Track::CtrlEvent e; e.t = kv.second; e.type = 0x100; e.a = kv.first; e.b = 1; e.dur = std::max(0.005, now - kv.second); g_recEvents.push_back(e); }
    g_recOpen.clear(); g_keyOpen.clear();
    if (g_recEvents.empty() && g_recLanes.empty()) return;
    historyFlush();
    int armed = 0;
    double takeEnd = now;
    for (const auto& e : g_recEvents) takeEnd = std::max(takeEnd, e.t + e.dur);
    for (Track& t : g_proj.tracks) {
        if (t.kind != 8 || !t.ctrlRecord) continue;
        ++armed;
        Track::CtrlTake take;   // the recorded MIDI clip: its notes are the events, its CC the lanes in this range
        take.start = std::min(g_recFrom, now);
        take.dur = std::max(0.05, takeEnd - take.start);
        take.name = "Take " + std::to_string(t.ctrlTakes.size() + 1);
        t.ctrlTakes.push_back(take);
        t.ctrlEvents.insert(t.ctrlEvents.end(), g_recEvents.begin(), g_recEvents.end());
        std::stable_sort(t.ctrlEvents.begin(), t.ctrlEvents.end(), [](const Track::CtrlEvent& a, const Track::CtrlEvent& b) { return a.t < b.t; });
        for (auto& [name, pts] : g_recLanes) {
            if (pts.empty()) continue;
            std::vector<AutoPoint> s = pts;
            thinToLimit(s, 0.002, 4000);
            if (!s.empty()) s.front().line = s.back().line = false;
            auto& lane = t.automation[name];
            if (!t.automationHeights.count(name)) t.automationHeights[name] = kAutomationLaneH;
            replaceDotsInRange(lane, s.front().t, s.back().t, s);
            t.hiddenAutomation.erase(name);
        }
    }
    logLine("[caw] Controller record: " + std::to_string(g_recEvents.size()) + " events, " + std::to_string(g_recLanes.size()) +
            " CC lane(s) into " + std::to_string(armed) + " track(s).");
    g_recEvents.clear(); g_recLanes.clear();
}

}  // namespace

// The lanes that can be a parameter, in a fixed order: CC lanes by number, then pitch bend, then aftertouch.
std::vector<std::string> controllerParamLanes(const Track& t) {
    struct L { int order, num; std::string name; };
    std::vector<L> v;
    for (const auto& kv : t.automation) {
        int type = 0, num = 0;
        if (!ctrl::laneIsMidi(kv.first, type, num)) continue;
        v.push_back({type == 0xB0 ? 0 : (type == 0xE0 ? 1 : 2), num, kv.first});
    }
    std::sort(v.begin(), v.end(), [](const L& a, const L& b) { return a.order != b.order ? a.order < b.order : a.num < b.num; });
    std::vector<std::string> out;
    for (const L& l : v) out.push_back(l.name);
    return out;
}

// The parameter slot of a CC lane for a VST target set to Parameters (1 = P1): an old project's
// saved override (t.ctrlParamOf, from a removed "parameter numbers" panel) still wins if present,
// else the lane's own place in controllerParamLanes' order. An engine target no longer uses this at
// all - it reads the lane by its own name directly (see routedLane).
int controllerParamNo(const Track& t, const std::string& lane) {
    const auto it = t.ctrlParamOf.find(lane);
    if (it != t.ctrlParamOf.end() && it->second > 0) return std::min(64, std::max(0, it->second));
    const std::vector<std::string> order = controllerParamLanes(t);
    for (size_t k = 0; k < order.size(); ++k) if (order[k] == lane) return (int)k + 1;
    return 0;
}

// The CAW hub channel a controller track's lane is read back from an engine clip with (cawr /
// [r $0-cawr-..] / ~cawr): "<lane>_<ControllerTrackName>", so two controller tracks both using
// "cc1" never collide on the same hub value - each track's own name tells them apart, the same way
// a track name already disambiguates everything else in CAW. Sanitized like any other CAW-generated
// channel/object name (letters, digits, - and _ only; everything else becomes _).
std::string controllerHubLaneName(const std::string& trackName, const std::string& lane) {
    std::string n;
    for (char c : trackName) n += (std::isalnum((unsigned char)c) || c == '-' || c == '_') ? c : '_';
    return lane + "_" + n;
}

// ---------------------------------------------------------------- public: once per UI frame
void controllerTick() {
    static bool sinksSet = false;
    if (!sinksSet) {
        sinksSet = true;
        ctrlbus::toVst() = [](int s, int a, int b) { cawmidi::route(s, a, b); };
        ctrlbus::toMidiOut() = [](int s, int a, int b) { mididev::send(s, a, b); };
    }
    // recording (armed tracks, transport running)
    bool anyArmed = false;
    for (const Track& t : g_proj.tracks) if (t.kind == 8 && t.ctrlRecord) anyArmed = true;
    if (g_timelineRun && anyArmed) {
        if (!g_wasRun) { g_recReader.started = false; g_recFrom = g_play; }
        g_recReader.drain([](const ctrlbus::Msg& m) { recordMsg(m); });
    }
    // playback
    if (g_timelineRun) {
        const bool jumped = !g_wasRun || g_lastT < 0.0 || g_play < g_lastT - 1e-6 || g_play - g_lastT > 0.5;
        if (jumped) { allOff(); g_laneSent.clear(); }
        const double from = jumped ? g_play : g_lastT;
        playRange(from, g_play + 1e-9, jumped);
        g_lastT = g_play;
    } else if (g_wasRun) {
        allOff();
        ctrlbus::send(0xB0, 123, 0, ctrlbus::Src::Track);   // all notes off on channel 1 (VSTs / MIDI out)
        finishRecording();
        g_lastT = -1.0;
    }
    g_wasRun = g_timelineRun;
}

int addControllerTrack() {
    const int idx = addTrack("Controller" + std::to_string(++g_trackCounter), "");
    Track& t = g_proj.tracks[(size_t)idx];
    t.kind = 8;
    t.height = kFixedTrackH;
    return idx;
}

// Import a .mid: one controller track per MIDI track with events. Notes / programs -> events,
// CC / bend / aftertouch -> lanes. Returns the index of the first new track (-1 = nothing).
int importMidiFile(const std::string& path, double at) {
    std::vector<ctrl::MidiTrack> tracks; std::string err;
    if (!ctrl::readMidiFile(path, tracks, err)) { logLine("[caw] MIDI import: " + err + " (" + path + ")"); return -1; }
    historyFlush();
    int first = -1; size_t notes = 0, ccs = 0;
    for (const ctrl::MidiTrack& mt : tracks) {
        const int idx = addControllerTrack();
        if (first < 0) first = idx;
        Track& t = g_proj.tracks[(size_t)idx];
        if (!mt.name.empty()) { t.name = mt.name; ensureUniqueInstrumentName(idx); }
        std::map<int, int> chCount;
        for (const ctrl::Event& e : mt.events) {
            const double tt = at + e.t;
            if (e.type == 0x90 || e.type == 0xC0 || e.type == 0xA0) {
                Track::CtrlEvent ce; ce.t = tt; ce.type = e.type; ce.ch = e.ch; ce.a = e.a; ce.b = e.b; ce.dur = e.type == 0x90 ? e.dur : 0.0;
                t.ctrlEvents.push_back(ce); if (e.type == 0x90) ++notes;
                ++chCount[e.ch];
            } else if (e.type == 0xB0) { t.automation["cc" + std::to_string(e.a)].push_back({tt, e.b / 127.0, false}); ++ccs; ++chCount[e.ch]; }
            else if (e.type == 0xE0) { t.automation["bend"].push_back({tt, ((e.b << 7) | e.a) / 16383.0, false}); ++ccs; ++chCount[e.ch]; }
            else if (e.type == 0xD0) { t.automation["at"].push_back({tt, e.a / 127.0, false}); ++ccs; ++chCount[e.ch]; }
        }
        int best = 0, bestN = -1; for (auto& kv : chCount) if (kv.second > bestN) { best = kv.first; bestN = kv.second; }
        t.ctrlChannel = best;
        {   // the imported data is one take: move it, open it and edit it like a recorded one
            double a = 1e300, b = 0.0;
            for (const Track::CtrlEvent& e : t.ctrlEvents) { a = std::min(a, e.t); b = std::max(b, e.t + e.dur); }
            for (const auto& kv : t.automation) if (!kv.second.empty()) { a = std::min(a, kv.second.front().t); b = std::max(b, kv.second.back().t); }
            if (a < 1e299) { Track::CtrlTake take; take.start = a; take.dur = std::max(0.05, b - a + 0.01); take.name = mt.name.empty() ? "Imported" : mt.name; t.ctrlTakes.push_back(take); }
        }
        for (auto& [name, pts] : t.automation) {
            t.automationHeights[name] = kAutomationLaneH;
            // a stepped controller: hold each value until the next one (two dots per change)
            std::vector<AutoPoint> held;
            for (size_t k = 0; k < pts.size(); ++k) {
                if (k > 0) held.push_back({std::max(held.back().t, pts[k].t - 0.0005), pts[k - 1].v, false});
                held.push_back(pts[k]);
            }
            pts = held;
            if (pts.size() > 3000) thinToLimit(pts, 0.002, 3000);
        }
    }
    logLine("[caw] MIDI import: " + std::to_string(tracks.size()) + " track(s), " + std::to_string(notes) + " notes, " +
            std::to_string(ccs) + " controller values from " + path);
    return first;
}

bool exportControllerTrack(const Track& t, const std::string& path) {
    std::vector<ctrl::Event> evs;
    for (const Track::CtrlEvent& e : t.ctrlEvents) { ctrl::Event x; x.t = e.t; x.type = e.type; x.ch = e.ch; x.a = e.a; x.b = e.b; x.dur = e.dur; evs.push_back(x); }
    for (const auto& [name, pts] : t.automation) {
        int type = 0, num = 0;
        if (!ctrl::laneIsMidi(name, type, num)) continue;
        int last = -1;
        const double end = pts.empty() ? 0.0 : pts.back().t;
        for (double tt = pts.empty() ? 0.0 : pts.front().t; tt <= end; tt += 0.01) {
            const int v = laneSendValue(type, autoValueAt(pts, tt, 0.0));
            if (v == last) continue;
            last = v;
            ctrl::Event x; x.t = tt; x.type = type; x.ch = t.ctrlChannel;
            if (type == 0xB0) { x.a = num; x.b = v; } else if (type == 0xD0) { x.a = v; } else { x.a = v & 127; x.b = v >> 7; }
            evs.push_back(x);
        }
    }
    std::string err;
    if (!ctrl::writeMidiFile(path, evs, err)) { logLine("[caw] MIDI export: " + err); return false; }
    logLine("[caw] MIDI export: " + path);
    return true;
}

// The lanes the + menu of a controller track offers.
void controllerLaneMenu(Track& t) {
    auto add = [&](const std::string& name) {
        if (!t.automation.count(name)) { t.automation[name] = {}; t.automationHeights[name] = kAutomationLaneH; }
        t.hiddenAutomation.erase(name);
        g_collapsedAuto.erase(t.id);
    };
    // CC: type the number, then + adds the lane
    static int ccNum = 1;
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("CC");
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(56));
    ImGui::InputInt("##cc_num", &ccNum, 0, 0); ccNum = std::max(0, std::min(127, ccNum));
    ImGui::SameLine();
    if (ImGui::SmallButton("+##add_cc")) add("cc" + std::to_string(ccNum));
    if (ImGui::IsItemHovered()) helpTip("%s", "Add a lane for this MIDI controller (0..127).");
    if (ImGui::MenuItem("+  Pitch bend", nullptr, false, !t.automation.count("bend") || t.hiddenAutomation.count("bend"))) add("bend");
    if (ImGui::MenuItem("+  Aftertouch", nullptr, false, !t.automation.count("at") || t.hiddenAutomation.count("at"))) add("at");
    ImGui::Separator();
    ImGui::TextDisabled("CAW automation (P1..P8)");
    bool anyVst = false;
    for (const Track& v : g_proj.tracks) {
        if (v.kind != 3 && v.kind != 4) continue;
        anyVst = true;
        for (int k = 0; k < 8; ++k) {
            const std::string pick = k < (int)v.vstPickName.size() ? v.vstPickName[(size_t)k] : std::string();
            const std::string n = "caw:" + v.name + ":P" + std::to_string(k + 1);
            if (t.automation.count(n) && !t.hiddenAutomation.count(n)) continue;   // already a lane: the - on it removes it
            const std::string label = "+  " + v.name + "  P" + std::to_string(k + 1) + (pick.empty() ? "" : "  " + pick);
            if (ImGui::MenuItem(label.c_str())) add(n);
        }
    }
    if (!anyVst) ImGui::TextDisabled("(add a VSTi / VSTe track first)");
    ImGui::Separator();
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("MIDI channel");
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(56));
    int ch = t.ctrlChannel + 1;
    if (ImGui::InputInt("##ctl_ch", &ch, 0, 0)) t.ctrlChannel = std::max(0, std::min(15, ch - 1));
    if (ImGui::MenuItem("Import MIDI file...")) {
        const std::string p = plat::chooseFile(false, "Import MIDI file", "MIDI file", {"mid", "midi"}, "");
        if (!p.empty()) importMidiFile(p, g_play);
    }
    if (ImGui::MenuItem("Export as MIDI file...")) {
        const std::string p = plat::chooseFile(true, "Export MIDI file", "MIDI file", {"mid"}, t.name + ".mid");
        if (!p.empty()) exportControllerTrack(t, p);
    }
    if (ImGui::MenuItem("Clear events")) { historyFlush(); t.ctrlEvents.clear(); }
}

// A lane's value (0..1) at the playhead - for the track's meters. Live input (MIDI in / the virtual
// controller) shows while it moves, the drawn lane otherwise.
double controllerLaneValue(const Track& t, const std::string& lane) {
    const auto it = t.automation.find(lane);
    if (it == t.automation.end() || it->second.empty()) return 0.0;
    const double v = autoValueAt(it->second, g_play, 0.0);
    return std::min(1.0, std::max(0.0, v));
}

// ---------------------------------------------------------------- drawing on the lane
void drawControllerLane(const Track& t, ImDrawList* dl, float x0, float x1, float y0, float y1,
                        double scrollX, double pps, uint32_t rgb) {
    auto tx = [&](double tt) { return x0 + (float)((tt - scrollX) * pps); };
    const bool live = t.ctrlRecord && g_timelineRun;   // recording now: show the take as it grows
    const ImU32 clipFill = IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 40);
    const ImU32 clipEdge = IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 160);
    for (size_t ki = 0; ki < t.ctrlTakes.size(); ++ki) {   // recorded takes = MIDI clips of this track (click, drag, double-click: see the timeline)
        const Track::CtrlTake& k = t.ctrlTakes[ki];
        const float cx0 = tx(k.start), cx1 = tx(k.start + k.dur);
        if (cx1 < x0 || cx0 > x1) continue;
        const bool picked = g_takeTrackId == t.id && g_takeIdx == (int)ki;
        dl->AddRectFilled(ImVec2(cx0, y0), ImVec2(cx1, y1), picked ? IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 80) : clipFill, 3.f);
        dl->AddRect(ImVec2(cx0, y0), ImVec2(cx1, y1), picked ? IM_COL32(255, 255, 255, 235) : clipEdge, 3.f, 0, picked ? 2.f : 1.f);
        if (picked) dl->AddRectFilled(ImVec2(std::max(cx0, cx1 - 5.f), y0 + 2.f), ImVec2(cx1 - 1.f, y1 - 2.f), IM_COL32(255, 255, 255, 120), 2.f);   // resize grip
        dl->AddText(ImVec2(cx0 + 3.f, y0 + 1.f), IM_COL32(230, 230, 230, 200), k.name.c_str());
    }
    std::vector<Track::CtrlEvent> pending;   // the take being recorded: finished notes + held notes up to the playhead
    if (live) {
        pending = g_recEvents;
        for (const auto& kv : g_recOpen) { Track::CtrlEvent e; e.t = kv.second.t; e.ch = kv.first.first; e.a = kv.first.second; e.b = kv.second.vel; e.dur = std::max(0.01, g_play - kv.second.t); pending.push_back(e); }
        for (const auto& kv : g_keyOpen) { Track::CtrlEvent e; e.t = kv.second; e.type = 0x100; e.a = kv.first; e.dur = std::max(0.01, g_play - kv.second); pending.push_back(e); }
        const float rx0 = tx(std::min(g_recFrom, g_play)), rx1 = tx(g_play);
        dl->AddRectFilled(ImVec2(rx0, y0), ImVec2(std::max(rx0 + 2.f, rx1), y1), IM_COL32(200, 40, 40, 45), 3.f);
        dl->AddRect(ImVec2(rx0, y0), ImVec2(std::max(rx0 + 2.f, rx1), y1), IM_COL32(230, 60, 60, 200), 3.f);
        // live CC / bend / aftertouch: one line per lane over the whole lane height
        int li = 0;
        for (const auto& [name, pts] : g_recLanes) {
            if (pts.size() < 1) continue;
            std::vector<ImVec2> poly;
            for (const AutoPoint& pt : pts) poly.push_back(ImVec2(tx(pt.t), y1 - 2.f - (float)pt.v * (y1 - y0 - 4.f)));
            poly.push_back(ImVec2(tx(g_play), poly.back().y));
            const ImU32 c = IM_COL32(255, 200 - (li * 40) % 160, 80 + (li * 70) % 170, 220);
            dl->AddPolyline(poly.data(), (int)poly.size(), c, 0, 1.5f);
            dl->AddText(ImVec2(poly.back().x + 3.f, poly.back().y - 7.f), c, name.c_str());
            ++li;
        }
    }
    if (t.ctrlEvents.empty() && pending.empty()) return;
    std::vector<Track::CtrlEvent> all = t.ctrlEvents;
    all.insert(all.end(), pending.begin(), pending.end());
    const float h = std::max(4.f, y1 - y0 - 4.f);
    int lo = 127, hi = 0;
    for (const Track::CtrlEvent& e : all) if (e.type == 0x90) { lo = std::min(lo, e.a); hi = std::max(hi, e.a); }
    if (lo > hi) { lo = 48; hi = 72; }
    const int span = std::max(12, hi - lo + 1);
    const ImU32 note = IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 230);
    for (const Track::CtrlEvent& e : all) {
        const float ex0 = tx(e.t), ex1 = tx(e.t + std::max(0.01, e.dur));
        if (ex1 < x0 || ex0 > x1 + 4000.f) continue;
        if (e.type == 0x90) {
            const float ny = y1 - 2.f - (float)(e.a - lo + 1) / (float)span * h;
            dl->AddRectFilled(ImVec2(ex0, ny), ImVec2(std::max(ex0 + 2.f, ex1), ny + std::max(2.f, h / span - 1.f)), note, 1.f);
        } else if (e.type == 0x100) {
            dl->AddRectFilled(ImVec2(ex0, y0 + 2.f), ImVec2(std::max(ex0 + 3.f, ex1), y0 + 10.f), IM_COL32(120, 200, 255, 220), 2.f);
            const char txt[2] = {(char)(e.a >= 32 && e.a < 127 ? e.a : '?'), 0};
            if (ex1 - ex0 > 6.f) dl->AddText(ImVec2(ex0 + 1.f, y0 + 10.f), IM_COL32(160, 220, 255, 255), txt);
        } else {
            dl->AddLine(ImVec2(ex0, y0 + 2.f), ImVec2(ex0, y1 - 2.f), IM_COL32(220, 200, 90, 200), 1.f);
        }
    }
}

// ---------------------------------------------------------------- VIRTUAL CONTROLLER
// Settings live in the window (machine settings, not the project).
namespace vctl {
bool open = false;
int mode = 0;            // 0 MIDI (notes), 1 ASCII keys, 2 both
int octave = 4;          // C4 = 60 at the Z row
int velocity = 100;
int channel = 0;
int padX = 1, padY = 74; // CC numbers of the pad axes; 128 = pitch bend
bool padGate = true;     // click/hold on the pad = a note (the pad's own note)
int padNote = 60;
bool captureKeys = true; // the keyboard plays while this window has focus
std::set<int> heldNotes;
std::set<int> heldKeys;
// touchpad gestures -> CAW code (the Touchpad map window)
bool mapOpen = false;
bool gesturesOn = true;
std::string mapCode =
    "# Touchpad -> MIDI. Runs every frame while the controller window is focused.\n"
    "# fingers x y scrollx scrolly sx sy zoom zoomv rotate tap   (see the list on the right)\n"
    "when fingers == 2 { cc 1, int(sy * 127) }          # two-finger scroll = mod wheel\n"
    "when zoom != 0 { cc 74, int(zoomv * 127) }         # pinch = cutoff\n"
    "when tap == 1 { note 60, 100, 0.2 }                # tap = a note\n"
    "when fingers == 3 { cc 11, int(x * 127) }          # three fingers: pad x = expression\n";
std::string mapError;
vstscript::Program prog;
vstscript::Runtime rt;
bool compiled = false;
double sx = 0.5, sy = 0.5, zoomv = 0.5;
double lastX = 0.5, lastY = 0.5;
std::vector<std::pair<int, double>> held;   // gesture notes: pitch, off time
}

static void compileGestureMap() {
    using namespace vctl;
    vstscript::Compiler c;
    prog = c.compile(mapCode);
    mapError = prog.error;
    rt.init(prog, nullptr);
    compiled = true;
}

// One frame of gesture input -> the CAW code -> ctrl_bus (on the controller's MIDI channel).
static void runGestureMap(double dt) {
    using namespace vctl;
    if (!compiled) compileGestureMap();
    const gesture::Frame f = gesture::take();
    sx += f.scrollX * 0.02; sx -= std::floor(sx);
    sy += f.scrollY * 0.02; sy -= std::floor(sy);
    zoomv = std::min(1.0, std::max(0.0, zoomv + f.zoom * 0.5));
    auto setVar = [&](const char* name, double v) {
        for (size_t k = 0; k < prog.varNames.size() && k < rt.vars.size(); ++k) if (prog.varNames[k] == name) rt.vars[k] = v;
    };
    const bool scrolling = std::fabs(f.scrollX) + std::fabs(f.scrollY) > 0.0;
    setVar("fingers", f.fingerCountKnown ? (double)f.fingers : (scrolling ? 2.0 : 0.0));   // no finger count from the OS: scrolling = 2
    setVar("x", lastX); setVar("y", lastY);
    setVar("scrollx", f.scrollX); setVar("scrolly", f.scrollY);
    setVar("sx", sx); setVar("sy", sy);
    setVar("zoom", f.zoom); setVar("zoomv", zoomv);
    setVar("rotate", f.rotate); setVar("tap", f.taps > 0 ? 1.0 : 0.0);
    vstscript::Env env; env.t = ImGui::GetTime(); env.dt = dt; env.dur = 1e9;
    vstscript::Events ev;
    vstscript::tick(prog, env, rt, ev);
    const double now = ImGui::GetTime();
    for (const auto& n : ev.notes) {
        ctrlbus::send(0x90 | channel, n.pitch, n.vel, ctrlbus::Src::Virtual);
        held.push_back({n.pitch, now + std::max(0.01, n.len)});
    }
    for (const auto& m : ev.midi) {
        const int st = m.status & 0xF0;
        ctrlbus::send(st | ((m.status & 0x0F) ? (m.status & 0x0F) : channel), m.d1, m.d2, ctrlbus::Src::Virtual);
    }
    for (size_t i = 0; i < held.size();) {
        if (held[i].second <= now) { ctrlbus::send(0x80 | channel, held[i].first, 0, ctrlbus::Src::Virtual); held[i] = held.back(); held.pop_back(); }
        else ++i;
    }
}

static void drawGestureMap() {
    using namespace vctl;
    if (!mapOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(760), S(420)), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Touchpad map (CAW code)###caw_vctl_map", &mapOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    if (ImGui::Button("Run")) compileGestureMap();
    if (ImGui::IsItemHovered()) helpTip("%s", "Apply the code (also Ctrl+Enter in the text).");
    ImGui::SameLine(); ImGui::Checkbox("Gestures on", &gesturesOn);
    if (!mapError.empty()) { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.35f, 1.f), "%s", mapError.c_str()); }
    const float listW = S(260);
    inputMulti("##gesture_code", mapCode, ImVec2(ImGui::GetContentRegionAvail().x - listW - S(8), -1.f), ImGuiInputTextFlags_AllowTabInput);
    if (ImGui::IsItemFocused() && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) compileGestureMap();
    ImGui::SameLine();
    ImGui::BeginChild("##gesture_vars", ImVec2(listW, -1.f), true);
    ImGui::TextDisabled("Gesture values");
    const char* rows[][2] = {{"fingers", "fingers touching (0..5)"}, {"x  y", "pad position 0..1"}, {"scrollx scrolly", "scroll this frame"},
                             {"sx  sy", "scroll kept, 0..1"}, {"zoom", "pinch this frame"}, {"zoomv", "pinch kept, 0..1"},
                             {"rotate", "rotation this frame"}, {"tap", "1 on a tap"}};
    for (auto& r : rows) { ImGui::TextUnformatted(r[0]); ImGui::SameLine(S(115)); ImGui::TextDisabled("%s", r[1]); }
    ImGui::Separator();
    ImGui::TextDisabled("Send (as in VST clip code)");
    ImGui::TextUnformatted("note p, v, len"); ImGui::TextUnformatted("cc n, v"); ImGui::TextUnformatted("msg status, d1, d2");
    ImGui::TextDisabled("every / when / once, lfo, rnd, smooth ...");
    ImGui::EndChild();
    ImGui::End();
}

static int keyToNote(ImGuiKey k) {
    // two piano rows: Z S X D C V G B H N J M ,  (C..B, +12 at Q row)
    static const std::pair<ImGuiKey, int> map[] = {
        {ImGuiKey_Z, 0}, {ImGuiKey_S, 1}, {ImGuiKey_X, 2}, {ImGuiKey_D, 3}, {ImGuiKey_C, 4}, {ImGuiKey_V, 5}, {ImGuiKey_G, 6},
        {ImGuiKey_B, 7}, {ImGuiKey_H, 8}, {ImGuiKey_N, 9}, {ImGuiKey_J, 10}, {ImGuiKey_M, 11}, {ImGuiKey_Comma, 12},
        {ImGuiKey_Q, 12}, {ImGuiKey_2, 13}, {ImGuiKey_W, 14}, {ImGuiKey_3, 15}, {ImGuiKey_E, 16}, {ImGuiKey_R, 17}, {ImGuiKey_5, 18},
        {ImGuiKey_T, 19}, {ImGuiKey_6, 20}, {ImGuiKey_Y, 21}, {ImGuiKey_7, 22}, {ImGuiKey_U, 23}, {ImGuiKey_I, 24}};
    for (const auto& m : map) if (m.first == k) return m.second;
    return -1;
}

void drawVirtualController() {
    using namespace vctl;
    drawGestureMap();
    if (!vctl::open) { g_vctlKeys = false; gesture::captured().store(false); return; }
    ImGui::SetNextWindowSize(ImVec2(S(560), S(420)), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Virtual Controller###caw_vctl", &vctl::open, ImGuiWindowFlags_NoCollapse)) { g_vctlKeys = false; ImGui::End(); return; }
    const char* modes[] = {"MIDI notes", "ASCII keys", "MIDI + ASCII"};
    ImGui::SetNextItemWidth(S(150)); ImGui::Combo("Keyboard sends", &mode, modes, 3);
    if (ImGui::IsItemHovered()) helpTip("%s", "MIDI: the keys play notes (Z..M and Q..U rows). ASCII: every key goes to the engines as its character code (Csound sensekey, PD [r caw-key], SC ~cawkey) and can be recorded on a controller track.");
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(90)); ImGui::InputInt("Ch", &channel, 0, 0); channel = std::max(0, std::min(15, channel));
    ImGui::SetNextItemWidth(S(90)); ImGui::InputInt("Octave", &octave, 0, 0); octave = std::max(0, std::min(8, octave));
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(140)); ImGui::SliderInt("Velocity", &velocity, 1, 127);
    ImGui::Checkbox("Play with the keyboard while this window is focused", &captureKeys);
    ImGui::TextDisabled("Z S X D C V G B H N J M = C..B   Q 2 W 3 E R 5 T 6 Y 7 U I = +1 octave   - / + octave   Esc = all off");
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput;
    g_vctlKeys = focused && captureKeys;   // CAW's own shortcuts are off while the controller plays the keyboard
    gesture::captured().store(focused && gesturesOn, std::memory_order_relaxed);
    ImGui::SameLine();
    if (ImGui::Button("Touchpad map...")) mapOpen = true;
    if (ImGui::IsItemHovered()) helpTip("%s", "Map touchpad gestures (fingers, scroll, pinch, rotate, tap, the pad position) to MIDI with CAW code.");
    if (focused && gesturesOn) runGestureMap(ImGui::GetIO().DeltaTime);
    const bool midiOn = mode != 1, asciiOn = mode != 0;
    if (focused && captureKeys) {
        if (ImGui::IsKeyPressed(ImGuiKey_Minus, false)) octave = std::max(0, octave - 1);
        if (ImGui::IsKeyPressed(ImGuiKey_Equal, false)) octave = std::min(8, octave + 1);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            for (int n : heldNotes) ctrlbus::send(0x80 | channel, n, 0, ctrlbus::Src::Virtual);
            heldNotes.clear();
        }
        for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
            const ImGuiKey key = (ImGuiKey)k;
            if (midiOn) {
                const int off = keyToNote(key);
                if (off >= 0) {
                    const int note = std::min(127, (octave + 1) * 12 + off);
                    if (ImGui::IsKeyPressed(key, false) && !heldNotes.count(note)) { heldNotes.insert(note); ctrlbus::send(0x90 | channel, note, velocity, ctrlbus::Src::Virtual); }
                    if (ImGui::IsKeyReleased(key) && heldNotes.count(note)) { heldNotes.erase(note); ctrlbus::send(0x80 | channel, note, 0, ctrlbus::Src::Virtual); }
                }
            }
        }
        if (asciiOn) {
            ImGuiIO& io = ImGui::GetIO();
            for (int i = 0; i < io.InputQueueCharacters.Size; ++i) {
                const int c = (int)io.InputQueueCharacters[i];
                if (c > 0 && c < 128) { ctrlbus::key(c, true, ctrlbus::Src::Virtual); heldKeys.insert(c); }
            }
            // releases: a held character goes up when no key is down any more (ImGui has no char-up event)
            bool anyDown = false;
            for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) if (ImGui::IsKeyDown((ImGuiKey)k)) { anyDown = true; break; }
            if (!anyDown && !heldKeys.empty()) { for (int c : heldKeys) ctrlbus::key(c, false, ctrlbus::Src::Virtual); heldKeys.clear(); }
        }
    }
    // little piano display
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, kh = S(46);
        const int base = (octave + 1) * 12, keys = 25;
        int whites = 0; for (int i = 0; i < keys; ++i) { const int s = i % 12; if (!(s == 1 || s == 3 || s == 6 || s == 8 || s == 10)) ++whites; }
        const float ww = w / whites;
        int wi = 0;
        for (int i = 0; i < keys; ++i) {
            const int s = i % 12; if (s == 1 || s == 3 || s == 6 || s == 8 || s == 10) continue;
            const bool on = heldNotes.count(base + i) > 0;
            dl->AddRectFilled(ImVec2(p.x + wi * ww, p.y), ImVec2(p.x + (wi + 1) * ww - 1, p.y + kh), on ? IM_COL32(237, 128, 38, 255) : IM_COL32(220, 220, 225, 255));
            ++wi;
        }
        wi = 0;
        for (int i = 0; i < keys; ++i) {
            const int s = i % 12;
            if (s == 1 || s == 3 || s == 6 || s == 8 || s == 10) {
                const bool on = heldNotes.count(base + i) > 0;
                const float x = p.x + wi * ww - ww * 0.3f;
                dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + ww * 0.6f, p.y + kh * 0.6f), on ? IM_COL32(237, 128, 38, 255) : IM_COL32(30, 30, 34, 255));
            } else ++wi;
        }
        ImGui::Dummy(ImVec2(w, kh + S(6)));
    }
    // the X/Y pad (the laptop touchpad moves the mouse; drag here)
    ImGui::SetNextItemWidth(S(80)); ImGui::InputInt("Pad X CC", &padX, 0, 0); padX = std::max(0, std::min(128, padX));
    if (ImGui::IsItemHovered()) helpTip("%s", "0..127 = that CC, 128 = pitch bend");
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(80)); ImGui::InputInt("Pad Y CC", &padY, 0, 0); padY = std::max(0, std::min(128, padY));
    ImGui::SameLine(); ImGui::Checkbox("Click = note", &padGate);
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(70)); ImGui::InputInt("##padnote", &padNote, 0, 0); padNote = std::max(0, std::min(127, padNote));
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 sz(ImGui::GetContentRegionAvail().x, std::max(S(120.f), ImGui::GetContentRegionAvail().y - S(4)));
        ImGui::InvisibleButton("##xypad", sz);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), IM_COL32(28, 30, 36, 255), S(6));
        dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), IM_COL32(80, 84, 96, 255), S(6));
        static float lastX = -1.f, lastY = -1.f; static bool gate = false;
        const bool active = ImGui::IsItemActive();
        if (active) {
            const ImVec2 m = ImGui::GetIO().MousePos;
            const float fx = std::max(0.f, std::min(1.f, (m.x - p.x) / sz.x)), fy = std::max(0.f, std::min(1.f, 1.f - (m.y - p.y) / sz.y));
            vctl::lastX = fx; vctl::lastY = fy;   // the gesture map's x / y
            auto axis = [&](int cc, float v, float& last) {
                if (std::fabs(v - last) < 1.f / 255.f) return;
                last = v;
                if (cc == 128) { const int b = (int)std::lround(v * 16383.f); ctrlbus::send(0xE0 | channel, b & 127, b >> 7, ctrlbus::Src::Virtual); }
                else ctrlbus::send(0xB0 | channel, cc, (int)std::lround(v * 127.f), ctrlbus::Src::Virtual);
            };
            axis(padX, fx, lastX); axis(padY, fy, lastY);
            if (padGate && !gate) { gate = true; ctrlbus::send(0x90 | channel, padNote, velocity, ctrlbus::Src::Virtual); }
            dl->AddCircleFilled(m, S(9), IM_COL32(237, 128, 38, 230));
        } else if (gate) { gate = false; ctrlbus::send(0x80 | channel, padNote, 0, ctrlbus::Src::Virtual); }
        if (!active && lastX >= 0.f) dl->AddCircle(ImVec2(p.x + lastX * sz.x, p.y + (1.f - lastY) * sz.y), S(7), IM_COL32(237, 128, 38, 150));
        dl->AddText(ImVec2(p.x + S(8), p.y + S(6)), IM_COL32(140, 145, 160, 255), "drag with the touchpad / mouse:  X / Y = the CCs above,  hold = note");
    }
    ImGui::End();
}
void openVirtualController() { vctl::open = true; }
void toggleVirtualController() { vctl::open = !vctl::open; if (!vctl::open) g_vctlKeys = false; }

// ---------------------------------------------------------------- Settings > MIDI
void drawMidiSettings() {
    static std::vector<std::string> ins, outs; static bool scanned = false;
    if (!scanned || ImGui::Button("Refresh MIDI devices")) { ins = mididev::inputs(); outs = mididev::outputs(); scanned = true; }
    if (!mididev::available()) { ImGui::TextColored(ImVec4(0.95f, 0.6f, 0.3f, 1.f), "This build has no MIDI device support (RtMidi was not found when CAW was built)."); return; }
    auto combo = [](const char* label, const std::vector<std::string>& list, const std::string& cur, bool input) {
        if (ImGui::BeginCombo(label, cur.empty() ? "None" : cur.c_str())) {
            if (ImGui::Selectable("None", cur.empty())) { input ? mididev::openIn("") : mididev::openOut(""); saveMidiSettings(); }
            for (const std::string& n : list)
                if (ImGui::Selectable(n.c_str(), n == cur)) {
                    if (!(input ? mididev::openIn(n) : mididev::openOut(n))) logLine("[caw] MIDI: " + mididev::st().error);
                    saveMidiSettings();
                }
            ImGui::EndCombo();
        }
    };
    ImGui::SetNextItemWidth(S(320)); combo("MIDI input", ins, mididev::st().inName, true);
    if (ImGui::IsItemHovered()) helpTip("%s", "A keyboard / controller: it plays the VST tracks (their midi = routing), reaches Csound / PD / SC as MIDI in, and is recorded on armed controller tracks.");
    ImGui::SetNextItemWidth(S(320)); combo("MIDI output", outs, mididev::st().outName, false);
    if (ImGui::IsItemHovered()) helpTip("%s", "Controller tracks, the virtual controller and the engines' MIDI out are also sent here (external synths, other programs via a virtual MIDI port).");
    if (ImGui::Button("Virtual controller...")) openVirtualController();
}

// machine settings: ~/.caw_midi (input name, output name)
void loadMidiSettings() {
    const std::string home = plat::getEnv(plat::isWindows ? "USERPROFILE" : "HOME");
    if (home.empty()) return;
    std::ifstream in(std::filesystem::u8path(home) / ".caw_midi");
    std::string i, o;
    if (in) { std::getline(in, i); std::getline(in, o); }
    if (!i.empty() && !mididev::openIn(i)) logLine("[caw] MIDI input \"" + i + "\" is not connected now.");
    if (!o.empty() && !mididev::openOut(o)) logLine("[caw] MIDI output \"" + o + "\" is not connected now.");
}
void saveMidiSettings() {
    const std::string home = plat::getEnv(plat::isWindows ? "USERPROFILE" : "HOME");
    if (home.empty()) return;
    std::ofstream out(std::filesystem::u8path(home) / ".caw_midi", std::ios::trunc);
    if (out) out << mididev::st().inName << '\n' << mididev::st().outName << '\n';
}

static bool isVstKindUi(int k) { return k == 3 || k == 4; }
static bool isEngineKindUi(int k) { return k == 0 || k == 5 || k == 6 || k == 7; }
// The track a CtrlRoute resolves to right now (mode 0 = the named track; mode 1 = whichever track
// holds the named clip), or nullptr if nothing matches. Self (the controller track) is excluded.
Track* resolveRouteTargetTrack(const Track& self, const Track::CtrlRoute& r) {
    if (r.name.empty()) return nullptr;
    for (Track& o : g_proj.tracks) {
        if (o.id == self.id) continue;
        bool hit = r.mode == 0 && o.name == r.name;
        if (r.mode == 1) for (const Clip& c : o.clips) if (c.name == r.name) { hit = true; break; }
        if (hit) return &o;
    }
    return nullptr;
}

// ---------------------------------------------------------------- the SND window: where a controller track sends
// Laid out like the audio inputs of a VSTe: one row per send (on / remove / number / track or clip / name), a + for the next one.
// NOTES and CC / AUTOMATION are two SEPARATE destination lists (Track::CtrlRoute::kind 0 / 1) - a
// clip can receive this track's notes without also getting its CC lanes, and the other way round.
// No sends at all (in a kind) = the old behaviour for that kind (everything everywhere).
void drawControllerSendWindows() {
    for (Track& t : g_proj.tracks) {
        if (t.kind != 8 || !t.ctrlSndOpen) continue;
        ImGui::SetNextWindowSize(ImVec2(S(680), S(560)), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(S(300), S(120)), ImGuiCond_FirstUseEver);
        const std::string title = "Sends - " + t.name + "###ctl_snd_" + std::to_string(t.id);
        bool open = true;
        if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
            // One section per kind: the same row layout, filtered to r.kind == kind, with its own
            // Add button (a new route is created with that kind) and its own count.
            auto drawSection = [&](int kind, const char* label, const char* addHint) {
                ImGui::TextColored(ImVec4(1.f, .66f, .20f, 1.f), "%s", label);
                int remove = -1;
                int shown = 0;
                for (size_t i = 0; i < t.ctrlRoutes.size(); ++i) {
                    Track::CtrlRoute& r = t.ctrlRoutes[i];
                    if (r.kind != kind) continue;
                    ImGui::PushID((int)i);
                    ImGui::Checkbox("##snd_on", &r.on);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Turn this send on / off (works while playing).");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("-##snd_remove")) remove = (int)i;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove this send (the row disappears).");
                    ImGui::SameLine(); ImGui::TextDisabled("%d", ++shown);
                    ImGui::SameLine(); ImGui::SetNextItemWidth(S(90));
                    static const char* modes[] = { "track", "clips" };
                    int m = r.mode;
                    if (caw_ui::combo("##snd_mode", &m, modes, 2)) r.mode = m == 1 ? 1 : 0;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("track = every clip of the named track; clips = the track that holds the clip with that name.");
                    ImGui::SameLine(); ImGui::SetNextItemWidth(S(190));
                    const std::string preview = r.name.empty() ? (r.mode == 0 ? "(no track)" : "(no clip)") : r.name;
                    if (caw_ui::beginCombo("##snd_name", preview.c_str())) {
                        if (r.mode == 0) {
                            for (const Track& o : g_proj.tracks) {
                                if (o.id == t.id || !(isVstKindUi(o.kind) || isEngineKindUi(o.kind))) continue;
                                const char* kindText = o.kind == 0 ? "Csound" : o.kind == 3 ? "VSTi" : o.kind == 4 ? "VSTe" : o.kind == 5 ? "SuperCollider" : o.kind == 7 ? "Sample" : "Pure Data";
                                const std::string tag = o.name + "  (" + kindText + ")##snd_t" + std::to_string(o.id);
                                if (ImGui::Selectable(tag.c_str(), o.name == r.name)) r.name = o.name;
                            }
                        } else {
                            std::set<std::string> seen;
                            for (const Track& o : g_proj.tracks) {
                                if (o.id == t.id || !(isVstKindUi(o.kind) || isEngineKindUi(o.kind))) continue;
                                for (const Clip& c : o.clips)
                                    if (seen.insert(c.name).second && ImGui::Selectable((c.name + "##snd_c" + std::to_string(c.id)).c_str(), c.name == r.name)) r.name = c.name;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    // what the target is, and how this kind reaches it
                    int targetKind = -1;
                    for (const Track& o : g_proj.tracks) {
                        if (o.id == t.id) continue;
                        bool hit = r.mode == 0 && o.name == r.name;
                        if (r.mode == 1) for (const Clip& c : o.clips) if (c.name == r.name) { hit = true; break; }
                        if (hit) { targetKind = o.kind; break; }
                    }
                    ImGui::SameLine();
                    if (kind == 1 && (targetKind == 3 || targetKind == 4)) {   // CC on a VST track: MIDI CC or the plugin's own parameters (+ opens the choice)
                        if (ImGui::SmallButton("+##snd_ccas")) ImGui::OpenPopup("##snd_ccas_menu");
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("What the CC lanes do on this VST track: MIDI CC, or its picked parameters P1..P8.");
                        if (ImGui::BeginPopup("##snd_ccas_menu")) {
                            if (ImGui::MenuItem("CC  (MIDI control change)", nullptr, r.ccAs == 0)) r.ccAs = 0;
                            if (ImGui::MenuItem("Parameters  (P1..P8 of the plugin)", nullptr, r.ccAs == 1)) r.ccAs = 1;
                            ImGui::EndPopup();
                        }
                        ImGui::SameLine(); ImGui::TextDisabled("%s", r.ccAs == 1 ? "parameters P1..P8" : "MIDI CC");
                    } else if (kind == 1 && targetKind >= 0) {
                        ImGui::TextDisabled(targetKind == 5 ? "read: ~cawr[\\cc1_%s]" : targetKind == 6 ? "read: [r $0-cawr-cc1_%s]" : "read: cawr \"cc1_%s\"", controllerHubLaneName(t.name, "").substr(1).c_str());
                    } else if (kind == 0 && targetKind == 5) {
                        ImGui::TextDisabled("live (~cawmidiin - SuperCollider has no per-clip note target)");
                    } else if (kind == 0 && targetKind >= 0) {
                        ImGui::TextDisabled("direct, like a MIDI clip");
                    } else if (!r.name.empty()) {
                        ImGui::TextColored(ImVec4(1.f, .45f, .40f, 1.f), "not found");
                    }
                    ImGui::PopID();
                }
                if (remove >= 0) t.ctrlRoutes.erase(t.ctrlRoutes.begin() + remove);
                ImGui::PushID(kind);
                if (t.ctrlRoutes.size() < 32 && ImGui::SmallButton("+##snd_add")) {
                    Track::CtrlRoute r; r.kind = kind; t.ctrlRoutes.push_back(r);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", addHint);
                ImGui::SameLine(); ImGui::TextDisabled("%d / 16", shown);
                ImGui::PopID();
            };
            drawSection(0, "NOTES", "Add a destination for this track's notes (and program changes): a track, or a specific clip.");
            ImGui::Separator();
            drawSection(1, "CC / AUTOMATION", "Add a destination for the CC / pitch bend / aftertouch lanes below: a track, or a specific clip.");
            const std::vector<std::string> lanes = controllerParamLanes(t);
            // The first VST destination set to Parameters (kind 1, ccAs 1): its own 8 learned slots
            // (the VST's Learn map, same names shown in that track's own Parameters window) give the
            // real names for the per-lane picker below, instead of a silent lane-order guess.
            Track* vstParamTarget = nullptr;
            int vstParamRoutes = 0;
            for (const Track::CtrlRoute& r : t.ctrlRoutes) {
                if (!r.on || r.kind != 1 || r.ccAs != 1 || r.name.empty()) continue;
                Track* tgt = resolveRouteTargetTrack(t, r);
                if (tgt && (tgt->kind == 3 || tgt->kind == 4)) { if (!vstParamTarget) vstParamTarget = tgt; ++vstParamRoutes; }
            }
            if (!lanes.empty()) {
                ImGui::Separator();
                if (vstParamTarget) {
                    ImGui::TextColored(ImVec4(1.f, .66f, .20f, 1.f), "PARAMETER MAP");
                    ImGui::SameLine(); ImGui::TextDisabled("-> %s", vstParamTarget->name.c_str());
                    if (vstParamRoutes > 1 && ImGui::IsItemHovered())
                        ImGui::SetTooltip("More than one destination is set to Parameters: the picked slot number is shared by all of them, named here from \"%s\".", vstParamTarget->name.c_str());
                    ImGui::TextWrapped("Pick which of %s's 8 Learn-mapped parameters each CC / bend / aftertouch lane drives.", vstParamTarget->name.c_str());
                    for (const std::string& lane : lanes) {
                        ImGui::PushID(lane.c_str());
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(lane.c_str());
                        ImGui::SameLine(S(90)); ImGui::TextDisabled("->"); ImGui::SameLine();
                        ImGui::SetNextItemWidth(S(220));
                        const int current = controllerParamNo(t, lane);   // 1-based; 0 = lane-order fallback (no explicit pick yet)
                        std::string preview = "(use lane order)";
                        if (current >= 1 && current <= (int)vstParamTarget->vstPick.size() && vstParamTarget->vstPick[(size_t)current - 1] >= 0) {
                            const std::string& nm = vstParamTarget->vstPickName[(size_t)current - 1];
                            preview = "P" + std::to_string(current) + (nm.empty() ? "" : "  " + nm);
                        } else if (current >= 1) {
                            preview = "P" + std::to_string(current) + "  (empty slot)";
                        }
                        if (caw_ui::beginCombo("##snd_vstslot", preview.c_str())) {
                            if (ImGui::Selectable("(use lane order)", current == 0)) t.ctrlParamOf[lane] = 0;
                            for (size_t k = 0; k < vstParamTarget->vstPick.size() && k < 8; ++k) {
                                if (vstParamTarget->vstPick[k] < 0) continue;   // an empty slot has no plugin parameter to drive
                                const std::string& nm = k < vstParamTarget->vstPickName.size() ? vstParamTarget->vstPickName[k] : std::string();
                                const std::string label = "P" + std::to_string(k + 1) + (nm.empty() ? "" : "  " + nm);
                                if (ImGui::Selectable(label.c_str(), current == (int)k + 1)) t.ctrlParamOf[lane] = (int)k + 1;
                            }
                            ImGui::EndCombo();
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Which learned parameter (from %s's own Parameters / Learn map) this lane's value drives.\n\"use lane order\" picks P1, P2 ... in the order the lanes were added (the old default).", vstParamTarget->name.c_str());
                        ImGui::PopID();
                    }
                    ImGui::Spacing();
                }
                std::string names;
                for (const std::string& l : lanes) { if (!names.empty()) names += ", "; names += l; }
                ImGui::TextDisabled("Lanes on this track: %s", names.c_str());
                if (ImGui::IsItemHovered()) {
                    const std::string hubName = controllerHubLaneName(t.name, lanes[0]);
                    ImGui::SetTooltip("An engine destination reads a lane as \"<lane>_<this track's name>\", so two controller tracks never collide:\nCsound: kVal cawr \"%s\"\nPure Data: [r $0-cawr-%s]\nSuperCollider: ~cawr[\\%s] (a live signal inside a synth; ~cawget is only for the lanes of the clip's own track).", hubName.c_str(), hubName.c_str(), hubName.c_str());
                }
            }
        }
        ImGui::End();
        if (!open) t.ctrlSndOpen = false;
    }
}
