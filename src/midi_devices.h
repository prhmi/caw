#pragma once
// MIDI DEVICES (Settings > MIDI): one MIDI-in and one MIDI-out port, through RtMidi (Windows MM,
// macOS CoreMIDI, Linux ALSA). MIDI in -> ctrl_bus (Src::Device): the VST tracks, the engines and
// controller-track recording hear it. MIDI out <- ctrl_bus: controller tracks, the virtual
// controller and the engines' MIDI out play external gear / other programs.
// Built only when CAW_RTMIDI is defined (CMake fetches RtMidi); otherwise the menu says so.
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "ctrl_bus.h"
#ifdef CAW_RTMIDI
#include "RtMidi.h"
#endif

namespace mididev {

struct State {
#ifdef CAW_RTMIDI
    std::unique_ptr<RtMidiIn> in;
    std::unique_ptr<RtMidiOut> out;
#endif
    std::mutex outMutex;
    std::string inName, outName, error;
};
inline State& st() { static State* s = new State; return *s; }

inline bool available() {
#ifdef CAW_RTMIDI
    return true;
#else
    return false;
#endif
}

inline std::vector<std::string> inputs() {
    std::vector<std::string> v;
#ifdef CAW_RTMIDI
    try { RtMidiIn probe; for (unsigned i = 0; i < probe.getPortCount(); ++i) v.push_back(probe.getPortName(i)); } catch (...) {}
#endif
    return v;
}
inline std::vector<std::string> outputs() {
    std::vector<std::string> v;
#ifdef CAW_RTMIDI
    try { RtMidiOut probe; for (unsigned i = 0; i < probe.getPortCount(); ++i) v.push_back(probe.getPortName(i)); } catch (...) {}
#endif
    return v;
}

#ifdef CAW_RTMIDI
inline void onInput(double, std::vector<unsigned char>* m, void*) {
    if (!m || m->empty()) return;
    const int s = (*m)[0];
    if (s < 0x80 || s > 0xEF) return;   // channel messages only (no clock / sysex)
    const int d1 = m->size() > 1 ? (*m)[1] : 0, d2 = m->size() > 2 ? (*m)[2] : 0;
    ctrlbus::send(s, d1, d2, ctrlbus::Src::Device);
}
#endif

// Open by name ("" = closed). Returns false with st().error on failure.
inline bool openIn(const std::string& name) {
    State& s = st();
#ifdef CAW_RTMIDI
    try {
        s.in.reset();
        s.inName.clear();
        if (name.empty()) return true;
        auto in = std::make_unique<RtMidiIn>();
        for (unsigned i = 0; i < in->getPortCount(); ++i)
            if (in->getPortName(i) == name) {
                in->openPort(i, "CAW in");
                in->ignoreTypes(true, true, true);   // sysex, timing, active sensing
                in->setCallback(&onInput, nullptr);
                s.in = std::move(in); s.inName = name; return true;
            }
        s.error = "MIDI input \"" + name + "\" is not connected.";
    } catch (const std::exception& e) { s.error = e.what(); }
    return false;
#else
    (void)name; s.error = "This build has no MIDI device support."; return name.empty();
#endif
}
inline bool openOut(const std::string& name) {
    State& s = st();
#ifdef CAW_RTMIDI
    try {
        std::lock_guard<std::mutex> l(s.outMutex);
        s.out.reset();
        s.outName.clear();
        if (name.empty()) return true;
        auto out = std::make_unique<RtMidiOut>();
        for (unsigned i = 0; i < out->getPortCount(); ++i)
            if (out->getPortName(i) == name) { out->openPort(i, "CAW out"); s.out = std::move(out); s.outName = name; return true; }
        s.error = "MIDI output \"" + name + "\" is not connected.";
    } catch (const std::exception& e) { s.error = e.what(); }
    return false;
#else
    (void)name; s.error = "This build has no MIDI device support."; return name.empty();
#endif
}
// ctrl_bus target (any thread).
inline void send(int status, int d1, int d2) {
#ifdef CAW_RTMIDI
    State& s = st();
    std::lock_guard<std::mutex> l(s.outMutex);
    if (!s.out) return;
    const int ty = status & 0xF0;
    std::vector<unsigned char> m{(unsigned char)status, (unsigned char)d1};
    if (ty != 0xC0 && ty != 0xD0) m.push_back((unsigned char)d2);
    try { s.out->sendMessage(&m); } catch (...) {}
#else
    (void)status; (void)d1; (void)d2;
#endif
}

}  // namespace mididev
