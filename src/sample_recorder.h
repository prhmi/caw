#pragma once
// SAMPLE TRACK RECORDING (the R button of a sample track, kind 7).
//   R on  -> the soundcard input (Settings > Audio > Input) is written to a WAV file from the
//            playhead on; the timeline starts playing if it was stopped, so you hear the other tracks.
//   R off, or Stop -> the file is closed and becomes a sample clip on that track at the start point.
// One track records at a time. The capture reads CAW's single input stream (caw_audio_in.h) in its
// own thread, so neither the UI nor the audio callback ever waits for the disk.
// Files: <project folder>/Recordings/<track>_<date>_<time>.wav (32-bit float), or the CAW temp
// folder while the project is not saved yet.
// MONITOR (the I button): the input plays live as this track's sound - its volume, meter and every
// VSTe effect on it - so a guitar is heard through its effects while playing along. The DRY input is
// what is recorded; the effects stay live on the track, so they can still be changed afterwards.
// LATENCY: you play to what you HEAR (output latency later than the timeline) and the input arrives
// later again (input latency). The take is moved earlier by input + output latency (+ the manual
// "Record offset" in Settings > Audio) so it lands where it was played.
// Include after app_shared.h (it uses the project, makeClip, initAudioClip, the transport).
#include "caw_audio_in.h"
#include "wav_writer.h"
#include "audio_output.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <chrono>
#include <ctime>
#include <fstream>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace samplerec {

struct State {
    int trackId = 0;                 // 0 = not recording
    double startT = 0.0;             // timeline position of the first recorded sample
    std::string path;
    int rate = 48000, channels = 2;
    CawWavWriter wav;
    std::thread worker;
    std::atomic<bool> run{false};
    std::atomic<std::uint64_t> frames{0};
    std::atomic<float> peak{0.f};    // input level for the button (0..1)
    std::string error;
    bool sawRun = false;             // the transport was running at least once during this take
};
inline State& st() { static State* s = new State; return *s; }

// Manual extra shift of every take (ms; + = earlier). A machine setting (it depends on the
// soundcard, not the project): ~/.caw_record_offset (Windows: %USERPROFILE%).
inline std::filesystem::path offsetFile() {
    const std::string home = plat::getEnv(plat::isWindows ? "USERPROFILE" : "HOME");
    return home.empty() ? std::filesystem::path() : std::filesystem::u8path(home) / ".caw_record_offset";
}
inline int& recordOffsetMs() {
    static int v = [] { int x = 0; std::ifstream in(offsetFile()); if (in) in >> x; return std::max(-500, std::min(500, x)); }();
    return v;
}
inline void saveRecordOffset() { const auto f = offsetFile(); if (f.empty()) return; std::ofstream out(f, std::ios::trunc); if (out) out << recordOffsetMs(); }

// the monitored track (I button): 0 = none. Independent of recording, so you can rehearse first.
inline int& monitorId() { static int id = 0; return id; }
inline bool monitoring(int trackId) { return trackId != 0 && monitorId() == trackId; }
inline bool openInput() {
    if (cawin::isOpen()) return true;
    std::string err;
    const int ch = g_proj.cs.nchnlsIn > 0 ? g_proj.cs.nchnlsIn : 2;
    if (!cawin::open(g_proj.cs.inDev, g_proj.cs.sr, ch, err)) {
        logLine("[caw] Record: could not open the audio input (" + err + "). Choose an input in Settings > Audio.");
        playNotice("No audio input - choose one in Settings > Audio.", "No audio input");
        return false;
    }
    logLine("[caw] Audio input open: \"" + cawin::state().device + "\", " + std::to_string(cawin::channels()) + " ch, latency " +
            std::to_string((int)std::lround(cawin::state().latency * 1000.0)) + " ms.");
    return true;
}
inline void setMonitor(Track& t, bool on) {
    if (on && !openInput()) return;
    monitorId() = on ? t.id : 0;
    cawaudio::engine().setMonitor(on ? t.id : 0);
    logLine(std::string("[caw] Monitor ") + (on ? "on" : "off") + ": \"" + t.name + "\"" +
            (on ? " - the input plays through this track and its effects. Use headphones (feedback)." : "."));
}
// Total shift applied to a take (seconds): input + output latency + the manual offset (ms, may be < 0).
inline double compensation() {
    return std::max(0.0, cawin::state().latency) + std::max(0.0, cawOutputLatencySeconds().load(std::memory_order_relaxed)) +
           recordOffsetMs() / 1000.0;
}

inline bool recording() { return st().trackId != 0; }
inline bool recordingTrack(int trackId) { return trackId != 0 && st().trackId == trackId; }
inline double seconds() { const State& s = st(); return s.rate > 0 ? (double)s.frames.load() / s.rate : 0.0; }
inline float level() { return st().peak.load(std::memory_order_relaxed); }

inline std::filesystem::path recordingsFolder() {
    std::error_code ec;
    std::filesystem::path dir = g_projectPath.empty() ? workDir() / "Recordings"
                                                      : std::filesystem::u8path(g_projectPath).parent_path() / "Recordings";
    std::filesystem::create_directories(dir, ec);
    return dir;
}

inline std::string safeName(std::string n) {
    for (char& c : n) if (!(std::isalnum((unsigned char)c) || c == '-' || c == '_')) c = '_';
    return n.empty() ? std::string("take") : n;
}

inline void captureLoop() {
    State& s = st();
    cawin::State& in = cawin::state();
    std::uint64_t pos = in.head.load(std::memory_order_acquire);   // start NOW, not with old ring audio
    std::vector<float> block;
    while (s.run.load(std::memory_order_acquire)) {
        const std::uint64_t head = in.head.load(std::memory_order_acquire);
        if (head < pos) pos = head;
        if (head - pos > cawin::kCap - 4096) pos = head - (cawin::kCap - 4096);   // disk too slow: skip rather than read overwritten audio
        const size_t n = (size_t)(head - pos);
        if (n > 0) {
            block.resize(n * (size_t)s.channels);
            const int inCh = std::max(1, in.channels.load(std::memory_order_acquire));
            float pk = s.peak.load(std::memory_order_relaxed) * 0.9f;
            for (size_t f = 0; f < n; ++f) {
                const float* src = &in.buf[(size_t)((pos + f) % cawin::kCap) * cawin::kMaxCh];
                for (int c = 0; c < s.channels; ++c) {
                    const float v = src[c < inCh ? c : 0];   // a mono input fills both channels
                    block[f * (size_t)s.channels + (size_t)c] = v;
                    pk = std::max(pk, std::fabs(v));
                }
            }
            s.peak.store(std::min(1.f, pk), std::memory_order_relaxed);
            std::string err;
            if (!s.wav.write(block.data(), n, 1.0, 1.f, err)) { s.error = err; s.run.store(false); break; }
            s.frames.fetch_add(n);
            pos = head;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// Starts recording on the track (a sample track). Returns false with a log line when it cannot.
inline bool start(Track& t) {
    State& s = st();
    if (recording()) return false;
    if (t.kind != 7) return false;
    if (trackFrozen(t)) { logLine("[caw] Record: the track is locked (LKD) - unlock it first."); return false; }
    std::string err;
    if (!openInput()) return false;
    if (!monitoring(t.id)) setMonitor(t, true);   // arming a track also monitors it (click I to turn it off)
    s.rate = cawin::state().rate > 0 ? cawin::state().rate : g_proj.cs.sr;
    s.channels = std::min(2, std::max(1, cawin::channels()));
    if (s.channels == 1) s.channels = 2;   // mono mic -> stereo file (both sides), like the other sample clips
    char stamp[32] = {};
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", std::localtime(&now));
    s.path = (recordingsFolder() / (safeName(t.name) + "_" + stamp + ".wav")).u8string();
    if (!s.wav.open(s.path, s.rate, s.channels, 2, err)) { logLine("[caw] Record: " + err + " (" + s.path + ")"); return false; }
    s.trackId = t.id;
    s.startT = g_play;
    s.frames.store(0); s.peak.store(0.f); s.error.clear(); s.sawRun = false;
    s.run.store(true);
    s.worker = std::thread(captureLoop);
    if (!g_timelineRun) toggleTimelinePlay();   // play the rest of the project while recording
    logLine("[caw] Record: \"" + t.name + "\" from " + std::to_string(s.startT).substr(0, 6) + " s, input \"" +
            cawin::state().device + "\" -> " + s.path);
    return true;
}

// Stops and puts the take on its track as a sample clip.
inline void stop() {
    State& s = st();
    if (!recording()) return;
    s.run.store(false);
    if (s.worker.joinable()) s.worker.join();
    const int trackId = s.trackId;
    s.trackId = 0;
    std::string err;
    const bool empty = s.wav.dataBytes() == 0;
    if (!s.wav.finish(err)) logLine("[caw] Record: " + err);
    if (!s.error.empty()) logLine("[caw] Record: " + s.error);
    std::error_code ec;
    if (empty) { std::filesystem::remove(std::filesystem::u8path(s.path), ec); logLine("[caw] Record: nothing was recorded (no input signal arrived)."); return; }
    Track* t = findTrackById(trackId);
    if (!t) { logLine("[caw] Record: the track is gone - the take is kept in " + s.path); return; }
    // latency: the audio recorded at file time x was played at timeline time startT + x - comp.
    // Move the clip earlier by comp; what would land before 0 s is cut from the start of the take.
    const double comp = compensation();
    double clipStart = s.startT - comp, skip = 0.0;
    if (clipStart < 0.0) { skip = -clipStart; clipStart = 0.0; }
    Clip c = makeClip(*t, clipStart, std::max(0.05, seconds()), "");
    if (!initAudioClip(c, s.path)) { logLine("[caw] Record: the take is kept in " + s.path); return; }
    if (skip > 0.0 && !c.audioSegs.empty() && c.audioSegs.front().dur > skip + 0.01) {
        c.audioSegs.front().srcOffset += skip;
        c.audioSegs.front().dur -= skip;
        c.dur = std::max(0.05, c.dur - skip);
    }
    t->clips.push_back(c);
    logLine("[caw] Record: latency compensation " + std::to_string((int)std::lround(comp * 1000.0)) + " ms (input " +
            std::to_string((int)std::lround(cawin::state().latency * 1000.0)) + " + output " +
            std::to_string((int)std::lround(cawOutputLatencySeconds().load() * 1000.0)) + " + offset " +
            std::to_string(recordOffsetMs()) + ").");
    logLine("[caw] Record: " + std::to_string(seconds()).substr(0, 5) + " s take \"" + c.name + "\" added to \"" + t->name + "\".");
}

// Once per frame: Stop (the transport stopping) ends the take.
inline void tick() {
    if (!recording()) return;
    if (g_timelineRun) { st().sawRun = true; return; }
    if (st().sawRun) stop();   // Stop pressed (if Play could not start, the take runs until R is clicked again)
}

}  // namespace samplerec
