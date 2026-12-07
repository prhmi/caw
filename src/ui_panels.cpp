#include "app_shared.h"
#include "sample_recorder.h"
#include "key_commands.h"
#include "engine_midi.h"
#include "patch_activity.h"
#include "score_svg.h"
#include <mutex>
#include <ctime>
#include <vector>
#include "platform.h"

// src/ui_panels.cpp (phase 2: extracted from app.cpp; the shared state is app_state.h, the
//  internal declarations are app_internal.h - all included through app_shared.h.)

int scopeDiv() {
    const double period = (double)std::max(1, g_proj.cs.ksmps) / (double)std::max(1, g_proj.cs.sr);
    return std::max(1, (int)std::lround(g_scopeMs / 1000.0 / (kScopePoints * period)));
}
#include "app.h"
int scopeWindowMs() {
    return (int)std::lround(scopeDiv() * kScopePoints * (double)std::max(1, g_proj.cs.ksmps) / (double)std::max(1, g_proj.cs.sr) * 1000.0);
}
#include "app.h"
std::string clipLineMessage(const std::string& l);
#include "app.h"
void logCsoundLine(const std::string& raw);
#include "app.h"
void helpTip(const char* fmt, ...) {
    if (!g_helpOn || !fmt) return;
    char buf[2048];
    va_list ap; va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    g_helpNext = buf;
}
#include "app.h"
void logLine(const std::string& s);
#include "app.h"
void logLine(const std::string& s);
#include "app.h"
void logScriptError(const char* what, int clipId, const std::string& clipName, const vstscript::Program& prog) {
    if (prog.error.empty()) return;
    static std::map<int, std::string> lastLogged;
    auto it = lastLogged.find(clipId);
    if (it != lastLogged.end() && it->second == prog.error) return;
    lastLogged[clipId] = prog.error;
    logLine(std::string("[caw] CAW code error (") + what + " '" + clipName + "'): " + prog.error);
}
#include "app.h"
LogLine classifyLog(const std::string& text) {
    static const std::regex clipRe(R"re((?:instr|clip)\s+(\w+))re");
    LogLine l;
    l.text = text;
    std::string low = text;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    std::smatch m;
    if (std::regex_search(text, m, clipRe)) l.clip = m[1].str();
    const bool app = text.rfind("[caw]", 0) == 0;
    l.level = app ? kLogMessage : kLogDetail;
    if (low.find("error") != std::string::npos || low.find("failed") != std::string::npos || low.find("invalid") != std::string::npos) l.level = kLogError;
    else if (!app && (low.find("couldn't create") != std::string::npos || low.find("not understood") != std::string::npos || low.find("no method for") != std::string::npos ||
                      low.find("used before defined") != std::string::npos || low.find("undefined variable") != std::string::npos || low.find("syntax") != std::string::npos)) l.level = kLogError;
    else if (low.find("warning") != std::string::npos || (!app && low.find("extra arguments") != std::string::npos)) l.level = kLogImportant;
    else if (app)
        for (const char* key : {"run ", "rendered", "render", "playback", "stopped", "saved", "opened",
                                "build", "vst", "sample engine", "input", "output", "silent", "silence", "not active", "problem"})
            if (low.find(key) != std::string::npos) { l.level = kLogImportant; break; }
    return l;
}
#include "app.h"
void pushLog(LogLine&& l) {
    g_log.push_back(std::move(l));
    if (g_log.size() > 5000) {
        g_logSel.clear();
        g_log.erase(g_log.begin(), g_log.begin() + 1000);
        if (g_scErrorLogIndex >= 0) {
            if (g_scErrorLogIndex < 1000) g_scErrorLogIndex = -1;
            else g_scErrorLogIndex -= 1000;
        }
    }
    g_logDirty = true;
}
#include "app.h"
void fillLoc(LogLine& l, const std::string& clipName, int line, const std::string& markText) {
    const Clip* first = nullptr;
    std::vector<double> times;
    for (const Track& t : g_proj.tracks)
        for (const Clip& c : t.clips)
            if (c.name == clipName) { if (!first) first = &c; times.push_back(c.start); }
    if (!first) return;
    std::sort(times.begin(), times.end());
    l.clip = clipName; l.clipId = first->id; l.line = line; l.times = times;
    if (g_playing) l.playhead = g_play;
    if (l.level == kLogError && line > 0) {
        std::string mk = markText;
        while (!mk.empty() && std::isspace((unsigned char)mk.front())) mk.erase(mk.begin());
        while (!mk.empty() && std::isspace((unsigned char)mk.back())) mk.pop_back();
        if (mk.size() > 300) mk.resize(300);
        auto& marks = g_diagMarks[first->id];
        if (!marks.count(line)) marks[line] = mk.empty() ? std::string("error") : mk;
    }
}
#include "app.h"
void logClipError(const char* language, const Clip& clip, const std::string& message) {
    LogLine entry = classifyLog(std::string("[") + language + "] ERROR: " + message);
    entry.level = kLogError;
    fillLoc(entry, clip.name, 0, message);
    pushLog(std::move(entry));
}
#include "app.h"
void logClipErrorById(const char* language, int clipId, const std::string& message) {
    for (const Track& track : g_proj.tracks)
        for (const Clip& clip : track.clips)
            if (clip.id == clipId) { logClipError(language, clip, message); return; }
    LogLine entry = classifyLog(std::string("[") + language + "] ERROR: " + message);
    entry.level = kLogError;
    pushLog(std::move(entry));
}
#include "app.h"
void logPdClipMessage(int clipId, const std::string& message) {
    std::string low = message;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    const bool warning = low.rfind("warning:", 0) == 0 || low.rfind("notice:", 0) == 0;
    LogLine entry = classifyLog(std::string("[PureData] ") + (warning ? "WARNING: " : "ERROR: ") + message);
    entry.level = warning ? kLogImportant : kLogError;
    if (Clip* clip = findClip(clipId)) {
        const auto location = inferPdEditorLocation(*clip, message);
        fillLoc(entry, clip->name, location.line, message);
        entry.lineApprox = location.approximate;
        entry.lineCandidates = location.candidates;
        if (location.line > 0) {
            entry.lineApprox = location.approximate;
            g_gotoLine[clip->id] = location.line;
        }
    }
    pushLog(std::move(entry));
}
#include "app.h"
void logPdNote(const std::string& note);
#include "app.h"
void logPdFailureStatus(const std::string& status) {
    static const std::regex clipError(R"re(PD clip\s+(\d+):\s*(.*))re");
    std::smatch match;
    if (std::regex_search(status, match, clipError)) {
        logPdClipMessage(std::atoi(match[1].str().c_str()), match[2].str());
    } else {
        LogLine entry = classifyLog("[PureData] ERROR: " + status);
        entry.level = kLogError;
        pushLog(std::move(entry));
    }
}
#include "app.h"
void logLine(const std::string& s) {
    {   // the crash-proof trail: the console log is memory-only and a hard crash loses it; every
        // line also lands in caw_log.txt next to caw.exe, flushed per line
        static std::mutex s_logMu;
        std::lock_guard<std::mutex> lock(s_logMu);
        static FILE* s_logFile = nullptr;
        if (!s_logFile) {
            const std::string own = plat::cawOwnFolder();   // the folder of caw.exe / caw (portable)
            {
                const std::string base = own.empty() ? std::string() : own + "/";
                s_logFile = fopen((base + "caw_log.txt").c_str(), "a");
                if (s_logFile) {
                    time_t now = time(nullptr);
                    char stamp[32] = {};
                    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime(&now));
                    fprintf(s_logFile, "---- CAW started %s ----\n", stamp);
                }
            }
        }
        if (s_logFile) {
            long long size = ftell(s_logFile);
            if (size > 8 * 1024 * 1024) {   // rotate: a runaway log must not grow forever
                fclose(s_logFile);
                const std::string own = plat::cawOwnFolder();
                const std::string base = own.empty() ? std::string() : own + "/";
                s_logFile = fopen((base + "caw_log.txt").c_str(), "w");
                if (s_logFile) fprintf(s_logFile, "---- log rotated ----\n");
            }
            fprintf(s_logFile, "%s\n", s.c_str());
            fflush(s_logFile);
        }
    }
    LogLine l = classifyLog(s);
    if (l.level == kLogError && !l.clip.empty() && l.clipId < 0) fillLoc(l, l.clip, 0, s);
    pushLog(std::move(l));
}
#include "app.h"
void logPdNote(const std::string& note) {
    static const std::regex clipMessage(R"re(PD clip\s+\d+:)re");
    if (std::regex_search(note, clipMessage)) logPdFailureStatus(note);
    else logLine("[caw] " + note);
}
#include "app.h"
void playNotice(const std::string& text, const std::string& shortText);
#include "app.h"
void drawMasterFxWindow();   // defined near the clip editors: the 8-slot master effects chain (FX button under the master meter)
#include "app.h"
const char* renderExtension(int format) {
    return format == 3 ? ".flac" : format == 4 ? ".mp3" : ".wav";
}
#include "app.h"
std::filesystem::path renderFilePath() {
    std::filesystem::path file = g_proj.cs.renderFile.empty() ? "render.wav" : g_proj.cs.renderFile;
    file.replace_extension(renderExtension(g_proj.cs.renderFormat));
    if (file.is_absolute()) return file;
    return (g_projectPath.empty() ? workDir() : std::filesystem::path(g_projectPath).parent_path()) / file;
}
#include "app.h"
void drawScoreMarkList(const char* idPrefix, std::vector<ScoreMark>& list, bool section) {
    int erase = -1;
    for (int i = 0; i < (int)list.size(); ++i) {
        ScoreMark& mk = list[(size_t)i];
        ImGui::PushID(i);
        float t = (float)mk.t;
        ImGui::SetNextItemWidth(S(90));
        if (ImGui::DragFloat("##t", &t, 0.1f, 0.f, 36000.f, "%.1f s")) mk.t = std::max(0.f, t);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(S(section ? 44 : 150));
        inputStr("##label", mk.label, 0);
        if (section) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(S(200));
            inputStr("##text", mk.text, 0);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) erase = i;
        ImGui::PopID();
    }
    if (erase >= 0) list.erase(list.begin() + erase);
    (void)idPrefix;
}
#include "app.h"
// ---- Score > Map score: a PATCH SHEET of the project. Every track that sends or receives something
// to / from ANOTHER track is a module; every connection is a cable from an output jack to an input
// jack. Connections inside one track are ignored. Found by reading each clip's code:
//   audio  : Csound cawbsend / cawbrecv, cawsa, cawra · PD [caws~] / [cawr~] · SC ~cawbsend / ~cawbrecv ·
//            sample tracks (smp_<name>) · VSTe audio inputs
//   number : Csound caws / cawr · PD [s $0-caws-x] / [r $0-cawr-x] · SC "CAWS x" / ~cawr[\x]
//   MIDI   : engine MIDI out (midiout, [noteout], ~cawmidi), controller tracks -> VST tracks (midi = routing)
//            and engine MIDI in (massign, [notein], ~cawmidiin)
//   keys   : controller tracks with key events -> sensekey / [r caw-key] / ~cawkey
namespace patchmap {
enum Kind { Audio, Number, Midi, Keys };
struct Jack { int kind; std::string name; };
struct Module { int trackId; std::string title, tag; std::vector<Jack> ins, outs; };
struct Cable { int from, to; Jack jack; std::string key; int srcKind = 0; };   // module indexes; key = the activity name (the real bus / number)

static uint32_t& patchRgb() { static uint32_t v = 0x000000u; return v; }
static uint32_t& paperRgb() { static uint32_t v = 0xFFFFFFu; return v; }
static uint32_t& liveRgb() { static uint32_t v = 0xED8026u; return v; }   // the Live light (default CAW orange)
static ImU32 liveCol(int alpha = 255) { const uint32_t c = liveRgb(); return IM_COL32((c >> 16) & 255, (c >> 8) & 255, c & 255, alpha); }
static std::string settingsFile() { const std::string h = plat::getEnv(plat::isWindows ? "USERPROFILE" : "HOME"); return h.empty() ? h : h + "/.caw_patchmap"; }
static void loadColors() { static bool done = false; if (done) return; done = true; std::ifstream in(settingsFile()); unsigned a, b, c; if (in >> std::hex >> a >> b) { patchRgb() = a; paperRgb() = b; if (in >> c) liveRgb() = c; } }
static void saveColors() { std::ofstream out(settingsFile(), std::ios::trunc); out << std::hex << patchRgb() << ' ' << paperRgb() << ' ' << liveRgb() << '\n'; }

static std::string readPdPatch(const Clip& c) {
    const std::string& k = c.code;
    if (k.size() < 4 || k.substr(k.size() - 3) != ".pd") return {};
    const std::string path = k.find(':') == std::string::npos && !g_projectPath.empty()
        ? (std::filesystem::u8path(g_projectPath).parent_path() / std::filesystem::u8path(k)).u8string() : k;
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
static std::string stripComments(const std::string& code, const char* mark) {
    std::string out; std::istringstream in(code); std::string l;
    while (std::getline(in, l)) { const size_t p = l.find(mark); if (p != std::string::npos) l.erase(p); out += l; out += '\n'; }
    return out;
}
static void scan(const std::string& text, const std::regex& re, int kind, std::vector<Jack>& into) {
    for (std::sregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it)
        into.push_back({kind, it->size() > 1 && (*it)[1].matched ? (*it)[1].str() : std::string()});
}
static void addUnique(std::vector<Jack>& v, const Jack& j) {
    for (const Jack& x : v) if (x.kind == j.kind && x.name == j.name) return;
    v.push_back(j);
}

static void build(std::vector<Module>& mods, std::vector<Cable>& cables) {
    mods.clear(); cables.clear();
    struct Raw { std::vector<Jack> ins, outs; bool midiOutToEngines = false; };
    std::vector<Raw> raw(g_proj.tracks.size());
    // Csound
    static const std::regex csHubOut(R"re(\bcaws\s+[^;\n]+,\s*"([^"]+)")re"), csHubIn(R"re(\bcawr\s+"([^"]+)")re");
    static const std::regex csBusOut(R"re(\bcawbsend\s+"([^"]+)")re"), csBusIn(R"re(\bcawbrecv\s+"([^"]+)")re");
    static const std::regex csVstOut(R"re(\bcawsa\s+"([^"]+)")re"), csVstIn(R"re(\bcawra\s+"([^"]+)")re");
    static const std::regex csMidiOut(R"re(\b(midiout|midiout_i|noteondur2?|noteon|noteoff|midion2?|outkc|outic|outkc14|outic14|outkpb|outipb|outkat|outiat|outkpc|outipc|outkpat|outipat)\b)re");
    static const std::regex csMidiIn(R"re(\b(massign|notnum|veloc|ctrl7|ctrl14|ctrl21|midiin|midictrl|pchbend|aftouch|polyaft|cpsmidi|ampmidi|midinoteon\w*|initc7)\b)re");
    static const std::regex csKeyIn(R"re(\bsensekey\b)re");
    // Pure Data (the saved patch)
    static const std::regex pdHubOut(R"re((?:^|\s)(?:s|send)\s+\\?\$0-caws-([A-Za-z0-9_-]+))re"), pdHubIn(R"re((?:^|\s)(?:r|receive)\s+\\?\$0-cawr-([A-Za-z0-9_-]+))re");
    static const std::regex pdBusOut(R"re(\bcaws~\s+([A-Za-z0-9_-]+))re"), pdBusIn(R"re(\bcawr~\s+([A-Za-z0-9_-]+))re");
    static const std::regex pdMidiOut(R"re(\b(noteout|ctlout|bendout|pgmout|touchout|polytouchout|midiout)\b)re");
    static const std::regex pdMidiIn(R"re(\b(notein|ctlin|bendin|pgmin|touchin|polytouchin|midiin)\b)re");
    static const std::regex pdKeyIn(R"re((?:r|receive)\s+caw-key)re");
    // SuperCollider
    static const std::regex scHubOut(R"re("CAWS\s+([A-Za-z0-9_/-]+))re"), scHubIn(R"re(~cawr\s*\[\s*\\([A-Za-z0-9_]+))re");
    static const std::regex scBusOut(R"re(~cawbsend\.\(\s*"([^"]+)")re"), scBusIn(R"re(~cawbrecv\.\(\s*"([^"]+)")re");
    static const std::regex scMidiOut(R"re(~cawmidi\b(?!in))re"), scMidiIn(R"re(~caw(midiin|noteon|noteoff|cc|ccval)\b)re");
    static const std::regex scKeyIn(R"re(~cawkey\b)re");
    for (size_t ti = 0; ti < g_proj.tracks.size(); ++ti) {
        const Track& t = g_proj.tracks[ti];
        Raw& r = raw[ti];
        std::vector<Jack> o, in;
        for (const Clip& c : t.clips) {
            if (t.kind == 0) {
                const std::string code = stripComments(c.code, ";");
                scan(code, csHubOut, Number, o); scan(code, csHubIn, Number, in);
                scan(code, csBusOut, Audio, o); scan(code, csBusIn, Audio, in);
                for (std::sregex_iterator it(code.begin(), code.end(), csVstOut), e; it != e; ++it) o.push_back({Audio, "vste:" + (*it)[1].str()});
                for (std::sregex_iterator it(code.begin(), code.end(), csVstIn), e; it != e; ++it) in.push_back({Audio, "vstbus:" + (*it)[1].str()});
                if (std::regex_search(code, csMidiOut)) o.push_back({Midi, ""});
                if (std::regex_search(code, csMidiIn)) in.push_back({Midi, ""});
                if (std::regex_search(code, csKeyIn)) in.push_back({Keys, ""});
            } else if (t.kind == 6) {
                const std::string pd = readPdPatch(c);
                scan(pd, pdHubOut, Number, o); scan(pd, pdHubIn, Number, in);
                scan(pd, pdBusOut, Audio, o); scan(pd, pdBusIn, Audio, in);
                if (std::regex_search(pd, pdMidiOut)) o.push_back({Midi, ""});
                if (std::regex_search(pd, pdMidiIn)) in.push_back({Midi, ""});
                if (std::regex_search(pd, pdKeyIn)) in.push_back({Keys, ""});
            } else if (t.kind == 5) {
                const std::string code = stripComments(c.code, "//");
                scan(code, scHubOut, Number, o); scan(code, scHubIn, Number, in);
                scan(code, scBusOut, Audio, o); scan(code, scBusIn, Audio, in);
                if (std::regex_search(code, scMidiOut)) o.push_back({Midi, ""});
                if (std::regex_search(code, scMidiIn)) in.push_back({Midi, ""});
                if (std::regex_search(code, scKeyIn)) in.push_back({Keys, ""});
            }
        }
        if (t.kind == 7 && !t.clips.empty()) o.push_back({Audio, "smp_" + vstlang::cleanBus(t.name)});
        if (t.kind == 8) {
            bool notes = false, keysEv = false;
            for (const Track::CtrlEvent& e : t.ctrlEvents) { if (e.type == 0x100) keysEv = true; else notes = true; }
            if (notes || !t.automation.empty()) { o.push_back({Midi, ""}); r.midiOutToEngines = true; }
            if (keysEv) o.push_back({Keys, ""});
        }
        if (t.kind == 3 || t.kind == 4) {
            if (cawmidi::parse(t.id, t.kind == 3, t.vstRouteCode).channels) in.push_back({Midi, ""});
            o.push_back({Audio, "vstbus:" + vstlang::busName(t)});   // what cawra reads
            in.push_back({Audio, "vste:" + vstlang::busName(t)});    // what cawsa sends to
            if (t.kind == 4) for (const auto& vi : t.vstInputs)
                if (vi.on && vi.mode != 2 && !vi.name.empty()) in.push_back({Audio, "src:" + vi.name});
        }
        for (const Jack& j : o) addUnique(r.outs, j);
        for (const Jack& j : in) addUnique(r.ins, j);
    }
    // VSTe inputs name a source track: that track has the matching output
    for (size_t ti = 0; ti < g_proj.tracks.size(); ++ti) addUnique(raw[ti].outs, {Audio, "src:" + g_proj.tracks[ti].name});
    // connect: same kind + name, different tracks. MIDI: any sender to any receiver, but engine MIDI
    // out never feeds an engine (CAW's one MIDI path) - only VST tracks; controllers feed everything.
    std::vector<int> modOf(g_proj.tracks.size(), -1);
    auto mod = [&](size_t ti) {
        if (modOf[ti] < 0) {
            const Track& t = g_proj.tracks[ti];
            static const char* tags[] = {"CSD", "MRK", "GRF", "VSTi", "VSTe", "SC", "PD", "SMP", "CTL"};
            Module m; m.trackId = t.id; m.title = t.name; m.tag = tags[std::min(8, std::max(0, t.kind))];
            mods.push_back(std::move(m));
            modOf[ti] = (int)mods.size() - 1;
        }
        return modOf[ti];
    };
    for (size_t a = 0; a < raw.size(); ++a)
        for (const Jack& out : raw[a].outs)
            for (size_t b = 0; b < raw.size(); ++b) {
                if (a == b) continue;   // inside one track: not drawn
                for (const Jack& in : raw[b].ins) {
                    if (in.kind != out.kind || in.name != out.name) continue;
                    if (out.kind == Midi) {
                        const int kb = g_proj.tracks[b].kind;
                        if (!(kb == 3 || kb == 4) && !raw[a].midiOutToEngines) continue;
                    }
                    const int ma = mod(a), mb = mod(b);
                    std::string label = out.name;
                    for (const char* pre : {"vste:", "vstbus:", "src:"}) if (label.rfind(pre, 0) == 0) label = label.substr(std::strlen(pre));
                    if (out.name.rfind("src:", 0) == 0 || out.name.rfind("vste:", 0) == 0) label = "audio in";
                    const Jack j{out.kind, label};
                    addUnique(mods[(size_t)ma].outs, j);
                    addUnique(mods[(size_t)mb].ins, j);
                    Cable cb; cb.from = ma; cb.to = mb; cb.jack = j; cb.srcKind = g_proj.tracks[a].kind;
                    // the name the bridge reports its activity under
                    if (out.kind == Audio) {
                        // cawsa / cawra and VSTe inputs run inside the engines, not on a CAW bus: they
                        // pulse while the transport plays (key "@play"); the CAW buses report real signal.
                        if (out.name.rfind("vste:", 0) == 0 || out.name.rfind("vstbus:", 0) == 0 || out.name.rfind("src:", 0) == 0) cb.key = "@play";
                        else cb.key = out.name;
                    } else if (out.kind == Number) cb.key = out.name;
                    cables.push_back(cb);
                }
            }
}

// Is a track active NOW (Live): the transport plays and the playhead is inside one of its (unmuted)
// clips, or - for controller tracks - between its first and last event / lane point. Muted / not
// soloed tracks are never active. A connection animates only while BOTH ends are active.
static bool trackActiveNow(int trackId) {
    if (!g_timelineRun) return false;
    bool anySolo = false;
    for (const Track& t : g_proj.tracks) if (t.solo && !t.muted) anySolo = true;
    for (const Track& t : g_proj.tracks) {
        if (t.id != trackId) continue;
        if (t.muted || (anySolo && !t.solo)) return false;
        const double p = g_play;
        for (const Clip& c : t.clips) if (!c.muted && p >= c.start && p < c.start + c.dur) return true;
        for (const MidiClip& m : t.midiClips) if (!m.muted && p >= m.start && p < m.start + m.dur) return true;
        if (t.kind == 8) {
            for (const Track::CtrlEvent& e : t.ctrlEvents) if (p >= e.t && p < e.t + std::max(0.15, e.dur)) return true;
            for (const auto& kv : t.automation) if (!kv.second.empty() && p >= kv.second.front().t && p <= kv.second.back().t) return true;
        }
        if (t.kind == 3 || t.kind == 4) return true;   // a VST track sounds while the engine plays (its notes / inputs decide the rest)
        return false;
    }
    return false;
}

static const char* kindName(int k) { return k == Audio ? "audio" : k == Number ? "number" : k == Midi ? "MIDI" : "keys"; }
static std::string jackLabel(const Jack& j) { return j.name.empty() ? std::string(kindName(j.kind)) : j.name; }

// a cable: a sagging curve from jack to jack, its line style tells the kind
static void cable(ImDrawList* dl, ImVec2 a, ImVec2 b, int kind, ImU32 col, float k) {
    const float dist = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
    const float sag = 25.f * k + dist * 0.18f;
    const ImVec2 c1(a.x + std::max(30.f * k, (b.x - a.x) * 0.3f), a.y + sag), c2(b.x - std::max(30.f * k, (b.x - a.x) * 0.3f), b.y + sag);
    std::vector<ImVec2> pts;
    for (int i = 0; i <= 48; ++i) {
        const float t = i / 48.f, u = 1.f - t;
        pts.push_back(ImVec2(u * u * u * a.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * b.x,
                             u * u * u * a.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * b.y));
    }
    const float w = (kind == Audio ? 3.f : 2.f) * k;
    if (kind == Audio) { dl->AddPolyline(pts.data(), (int)pts.size(), col, 0, w); return; }
    // dashed (number), dotted (MIDI), dash-dot (keys): walk along the curve
    const float on = kind == Number ? 9.f * k : kind == Midi ? 2.5f * k : 9.f * k, off = kind == Number ? 6.f * k : 5.f * k;
    float acc = 0.f; bool draw = true; int phase = 0;
    for (size_t i = 1; i < pts.size(); ++i) {
        const ImVec2 p = pts[i - 1], q = pts[i];
        const float seg = std::sqrt((q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y));
        if (draw) dl->AddLine(p, q, col, w);
        acc += seg;
        const float len = draw ? (kind == Keys && phase % 2 ? 2.5f * k : on) : off;
        if (acc >= len) { acc = 0.f; draw = !draw; if (draw) ++phase; }
    }
}
}  // namespace patchmap

// ---- the SCHEMATIC view: a signal-flow diagram of the PIECE.
//   blocks   one per track, drawn by ROLE:
//              source    (makes sound, no audio in)          - a box with an oscillator symbol
//              processor (audio in -> audio out)             - a box with a filter / effect symbol
//              control   (sends data only: numbers / MIDI / keys, no sound) - a rounded box, dashed
//              sink      (sounds, receives data / audio)     - a box with a speaker symbol at its output
//            each block carries: engine, clip count, the time it plays (first - last clip), and a
//            line of what it does (the first comment of its first clip)
//   wires    audio = thick, double line (a signal); data = thin single line; the WEIGHT is drawn as
//            the line width: how many clips use the connection x how long it is used in the piece
//   master   every block that sounds feeds the MASTER bus on the right edge (a vertical bus bar)
//   time     a strip under every block: where in the piece it is active (0 .. project end)
namespace schem {
struct Info { int role = 0; std::string engine, what; int clips = 0; double t0 = 0, t1 = 0; bool sounds = false; };
enum { Source, Processor, Control, Sink };
static Info info(const patchmap::Module& m, const std::vector<patchmap::Cable>& cables, size_t idx) {
    Info in;
    const Track* t = nullptr;
    for (const Track& x : g_proj.tracks) if (x.id == m.trackId) t = &x;
    if (!t) return in;
    static const char* engines[] = {"Csound", "marker", "graph", "VST instrument", "VST effect", "SuperCollider", "Pure Data", "sample", "controller"};
    in.engine = engines[std::min(8, std::max(0, t->kind))];
    in.clips = (int)t->clips.size();
    in.t0 = 1e18; in.t1 = 0;
    for (const Clip& c : t->clips) { in.t0 = std::min(in.t0, c.start); in.t1 = std::max(in.t1, c.start + c.dur); }
    for (const Track::CtrlEvent& e : t->ctrlEvents) { in.t0 = std::min(in.t0, e.t); in.t1 = std::max(in.t1, e.t + e.dur); }
    for (const auto& kv : t->automation) if (!kv.second.empty()) { in.t0 = std::min(in.t0, kv.second.front().t); in.t1 = std::max(in.t1, kv.second.back().t); }
    if (in.t0 > in.t1) in.t0 = in.t1 = 0;
    if (!t->clips.empty()) {   // the first comment line of the first clip: what the block does
        std::istringstream ls(t->clips.front().code); std::string l;
        while (std::getline(ls, l)) {
            size_t p = l.find_first_not_of(" \t");
            if (p == std::string::npos) continue;
            if (l.compare(p, 1, ";") == 0 || l.compare(p, 2, "//") == 0 || l.compare(p, 1, "#") == 0) {
                p = l.find_first_not_of(" \t;/#", p);
                if (p != std::string::npos) { in.what = l.substr(p); break; }
            } else if (l.find('(') != 0 && l.find(".pd") == std::string::npos) break;
        }
        if (in.what.empty() && t->kind == 6) in.what = "patch " + t->clips.front().code;
    }
    if (t->kind == 8) in.what = std::to_string(t->ctrlEvents.size()) + " events, " + std::to_string(t->automation.size()) + " lanes";
    bool audioIn = false, audioOut = false, dataOut = false;
    for (const auto& c : cables) {
        if (c.to == (int)idx && c.jack.kind == patchmap::Audio) audioIn = true;
        if (c.from == (int)idx && c.jack.kind == patchmap::Audio) audioOut = true;
        if (c.from == (int)idx && c.jack.kind != patchmap::Audio) dataOut = true;
    }
    // does it make sound of its own? (an out / dac / Out / the track kinds that always sound)
    bool own = t->kind == 3 || t->kind == 4 || t->kind == 7;
    for (const Clip& c : t->clips) {
        const std::string& k = c.code;
        if (k.find("outch") != std::string::npos || k.find("\nout ") != std::string::npos || k.find(" outs ") != std::string::npos ||
            k.find(".play") != std::string::npos || k.find(".pd") != std::string::npos) own = true;
        if (t->kind == 5 && k.find("Silent.ar") != std::string::npos && k.find("~cawbsend") != std::string::npos && k.find("SinOsc") == std::string::npos) own = false;
    }
    if (t->kind == 0) for (const std::string& ip : g_proj.instrPool) if (ip.find("outch") != std::string::npos) {
        for (const Clip& c : t->clips) if (c.code.find("event") != std::string::npos || c.code.find("schedule") != std::string::npos) own = true;
    }
    in.sounds = own;
    if (!own && (dataOut || audioOut) && !audioIn) in.role = audioOut ? Source : Control;
    else if (audioIn && (audioOut || own)) in.role = Processor;
    else if (own && !audioIn && !audioOut) in.role = (dataOut ? Source : Sink);
    else in.role = audioOut ? Source : (own ? Sink : Control);
    if (t->kind == 8) in.role = Control;
    return in;
}
// how heavy a connection is in the piece: the time both ends play together, relative to the piece
static double weight(const Info& a, const Info& b, double end) {
    const double ov = std::max(0.0, std::min(a.t1, b.t1) - std::max(a.t0, b.t0));
    return end > 0 ? std::min(1.0, ov / end) : 0.0;
}
}  // namespace schem

// ---- the SCHEMATIC: the project drawn like an electronics schematic (Moog style). Every track is a
// circuit STAGE (U1, U2 ...) built from component symbols for what its code really does - oscillator,
// noise, VCA (envelope), filter (RC), delay, reverb, sequencer / clock, LFO, MIDI in. Connections between
// tracks run on RAILS above the stages: audio = a wire, a NUMBER link = a resistor (R1 ..), MIDI = a
// capacitor (C1 ..), keys = a diode (D1 ..), each with its name and value (% of the piece it is used).
// Everything that sounds goes to the OUT bus and the terminal strip (MASTER L / R, GROUND); generators
// and filter capacitors have ground symbols. A frame, a title block and notes close the sheet.
namespace sch {
enum Kind { Midi, Seq, Lfo, Osc, Noise, Vca, Filt, Dly, Rev, Box };
struct Stage { int kind; std::string op; };
static bool has(const std::string& code, const char* w) {
    for (size_t p = code.find(w); p != std::string::npos; p = code.find(w, p + 1)) {
        const size_t e = p + std::strlen(w);
        const bool l = p == 0 || !(std::isalnum((unsigned char)code[p - 1]) || code[p - 1] == '_');
        const bool r = e >= code.size() || !(std::isalnum((unsigned char)code[e]) || code[e] == '_');
        if (l && r) return true;
    }
    return false;
}
// the stages of a track, from its clips (and the pool instruments they start) and its PD patch
static std::vector<Stage> stages(const Track& t) {
    std::string code;
    for (const Clip& c : t.clips) {
        code += c.code + "\n";
        if (t.kind == 6) code += patchmap::readPdPatch(c);
    }
    for (const std::string& ip : g_proj.instrPool) {
        const size_t a = ip.find("instr "); if (a == std::string::npos) continue;
        std::string name = ip.substr(a + 6); name = name.substr(0, name.find_first_of(" \t\r\n"));
        if (!name.empty() && code.find("\"" + name + "\"") != std::string::npos) code += ip + "\n";
    }
    struct Cat { int kind; std::vector<const char*> words; };
    static const std::vector<Cat> cats = {
        {Midi, {"midiin", "massign", "notnum", "ctrl7", "notein", "ctlin", "cawnoteon", "cawmidiin"}},
        {Seq, {"metro", "changed2", "schedule", "Routine", "Pbind", "Impulse", "seq", "cawRun", "event"}},
        {Lfo, {"lfo", "LFNoise0", "LFNoise1", "LFNoise2", "jspline", "randi", "sensekey", "cawkey"}},
        {Osc, {"oscili", "oscil", "poscil", "vco2", "vco", "foscili", "foscil", "pluck", "buzz", "gbuzz", "SinOsc", "Saw", "Pulse", "LFTri", "LFSaw", "osc~", "phasor~", "Blip"}},
        {Noise, {"noise", "rand", "PinkNoise", "WhiteNoise", "BrownNoise", "Dust", "noise~"}},
        {Vca, {"linseg", "expseg", "expsegr", "linen", "madsr", "adsr", "EnvGen", "Decay2", "Decay", "line~", "vline~", "Env"}},
        {Filt, {"moogladder", "tone", "atone", "butlp", "buthp", "butbp", "lowpass2", "reson", "LPF", "HPF", "BPF", "RLPF", "Ringz", "lop~", "hip~", "bp~", "vcf~"}},
        {Dly, {"vdelay3", "vdelay", "delay", "delayr", "delwrite", "DelayN", "DelayL", "CombN", "CombL", "AllpassN", "delwrite~"}},
        {Rev, {"reverbsc", "freeverb", "reverb", "FreeVerb", "GVerb", "JPverb"}},
    };
    std::vector<Stage> out;
    for (const Cat& c : cats)
        for (const char* w : c.words) if (has(code, w)) { out.push_back({c.kind, w}); break; }
    if (t.kind == 3 || t.kind == 4) out.push_back({Box, t.kind == 3 ? "VSTi" : "VSTe"});
    if (t.kind == 7) out.push_back({Box, "SAMPLE"});
    if (out.empty()) out.push_back({Box, t.kind == 8 ? "CTRL" : "U"});
    return out;
}
}  // namespace sch

static void drawSchematic(ImDrawList* dl, const std::vector<patchmap::Module>& mods, const std::vector<patchmap::Cable>& cables,
                          ImVec2 o, float W, float top, ImU32 ink, ImU32 paper, bool live, float& outH) {
    using namespace patchmap;
    const size_t n = mods.size();
    const ImU32 hot = patchmap::liveCol();
    const float lw = S(1.3f);                       // the pen
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * 0.78f;  // schematic lettering: small caps-like
    auto txt = [&](ImVec2 p, ImU32 c, const std::string& t, int anchor = 0) {
        const ImVec2 sz = font->CalcTextSizeA(fs, FLT_MAX, 0.f, t.c_str());
        const float x = anchor == 1 ? p.x - sz.x * 0.5f : anchor == 2 ? p.x - sz.x : p.x;
        dl->AddText(font, fs, ImVec2(x, p.y), c, t.c_str());
    };
    auto dot = [&](ImVec2 p, ImU32 c) { dl->AddCircleFilled(p, S(2.8f), c); };
    auto ground = [&](ImVec2 p, ImU32 c) {   // the earth symbol hanging from p
        dl->AddLine(p, ImVec2(p.x, p.y + S(8)), c, lw);
        for (int k = 0; k < 3; ++k) dl->AddLine(ImVec2(p.x - S(8) + k * S(2.6f), p.y + S(8) + k * S(3)), ImVec2(p.x + S(8) - k * S(2.6f), p.y + S(8) + k * S(3)), c, lw);
    };
    auto resistor = [&](ImVec2 a, ImVec2 b, ImU32 c) {   // a zigzag between a and b (vertical or horizontal)
        const bool v = std::fabs(b.y - a.y) > std::fabs(b.x - a.x);
        const float len = v ? b.y - a.y : b.x - a.x;
        const float z0 = len * 0.3f, z1 = len * 0.7f;
        ImVec2 pts[10]; int k = 0;
        pts[k++] = a;
        auto P = [&](float u, float w) { return v ? ImVec2(a.x + w, a.y + u) : ImVec2(a.x + u, a.y + w); };
        pts[k++] = P(z0, 0);
        for (int q = 0; q < 6; ++q) pts[k++] = P(z0 + (z1 - z0) * (q + 0.5f) / 6.f, (q % 2 ? -1.f : 1.f) * S(4.5f));
        pts[k++] = P(z1, 0);
        pts[k++] = b;
        dl->AddPolyline(pts, k, c, 0, lw);
    };
    auto capacitor = [&](ImVec2 a, ImVec2 b, ImU32 c) {   // two plates across a vertical wire
        const float m = (a.y + b.y) * 0.5f;
        dl->AddLine(a, ImVec2(a.x, m - S(3)), c, lw); dl->AddLine(ImVec2(a.x, m + S(3)), b, c, lw);
        dl->AddLine(ImVec2(a.x - S(8), m - S(3)), ImVec2(a.x + S(8), m - S(3)), c, lw * 1.4f);
        dl->AddLine(ImVec2(a.x - S(8), m + S(3)), ImVec2(a.x + S(8), m + S(3)), c, lw * 1.4f);
    };
    auto diode = [&](ImVec2 a, ImVec2 b, ImU32 c) {   // a triangle pointing down onto a bar
        const float m = (a.y + b.y) * 0.5f;
        dl->AddLine(a, ImVec2(a.x, m - S(5)), c, lw); dl->AddLine(ImVec2(a.x, m + S(5)), b, c, lw);
        dl->AddTriangle(ImVec2(a.x - S(6), m - S(5)), ImVec2(a.x + S(6), m - S(5)), ImVec2(a.x, m + S(5)), c, lw);
        dl->AddLine(ImVec2(a.x - S(6), m + S(5)), ImVec2(a.x + S(6), m + S(5)), c, lw * 1.4f);
    };
    // ---- per track: its stages, its info (role, time, what), whether it plays now
    std::vector<std::vector<sch::Stage>> st(n);
    std::vector<schem::Info> inf(n);
    std::vector<bool> act(n, false);
    double end = 1.0;
    for (size_t i = 0; i < n; ++i) {
        for (const Track& t : g_proj.tracks) if (t.id == mods[i].trackId) st[i] = sch::stages(t);
        inf[i] = schem::info(mods[i], cables, i);
        end = std::max(end, inf[i].t1);
        act[i] = live && trackActiveNow(mods[i].trackId);
    }
    // ---- live traffic per cable (only while both ends play)
    static std::vector<float> glow, runT;
    static std::map<std::string, std::uint64_t> seen;
    if (glow.size() != cables.size()) { glow.assign(cables.size(), 0.f); runT.assign(cables.size(), -1.f); }
    const float dt = std::min(0.1f, ImGui::GetIO().DeltaTime);
    for (size_t ci = 0; ci < cables.size() && live; ++ci) {
        const Cable& c = cables[ci];
        const int kind = c.jack.kind;
        const std::string name = (kind == Midi || kind == Keys) ? std::string() : c.key;
        if (name == "@play" && g_timelineRun) patchact::hit(0, "@play");
        if ((kind == Audio || kind == Number) && name.empty()) continue;
        const std::uint64_t h = patchact::hits(kind, name);
        std::uint64_t& sv = seen[std::to_string(ci) + "|" + std::to_string(kind) + ":" + name];
        if (h != sv) { sv = h; if (act[(size_t)c.from] && act[(size_t)c.to]) { glow[ci] = 1.f; if (runT[ci] < 0.f) runT[ci] = 0.f; } }
        glow[ci] = std::max(0.f, glow[ci] - dt * 2.f);
    }
    // ---- layout: one row per track; rails above the components for every incoming link
    const float leftM = S(130), stageW = S(118), compY = S(0);
    std::vector<int> railsIn(n, 0);
    for (const Cable& c : cables) ++railsIn[(size_t)c.to];
    std::vector<float> rowY(n), rowTop(n), rowH(n);
    float y = top + S(10), maxRowW = 0.f;
    for (size_t i = 0; i < n; ++i) {
        const float railBand = S(16) + S(11) * (float)railsIn[i];
        rowTop[i] = y;
        rowY[i] = y + railBand + S(26);          // the signal line of the stage
        rowH[i] = railBand + S(26) + S(56);
        y += rowH[i] + S(14);
        maxRowW = std::max(maxRowW, leftM + stageW * (float)st[i].size() + S(40));
    }
    (void)compY;
    const float chanX = o.x + S(20) + maxRowW + S(20);                  // the right wiring channel
    const float laneW = S(11);
    const float busX = chanX + laneW * (float)std::max<size_t>(1, cables.size()) + S(24);   // the OUT bus
    const float stripX = busX + S(40), stripW = S(130);
    const float sheetW = std::max(W - S(10), stripX + stripW + S(20) - o.x);
    const float sheetH = std::max(y - top + S(150), S(380));
    // the frame
    dl->AddRect(ImVec2(o.x + S(6), top - S(4)), ImVec2(o.x + sheetW, top + sheetH), ink, 0.f, 0, S(1.8f));
    // ---- each stage row
    struct Pin { ImVec2 in, out, ctl; };
    std::vector<std::vector<Pin>> pins(n);
    int ic = 0;
    for (size_t i = 0; i < n; ++i) {
        const ImU32 col = act[i] ? hot : ink;
        const float yy = rowY[i];
        float x = o.x + S(20) + leftM;
        // designator and name (left column)
        txt(ImVec2(o.x + S(20), yy - S(22)), col, "U" + std::to_string(i + 1));
        txt(ImVec2(o.x + S(20), yy - S(8)), col, mods[i].title);
        txt(ImVec2(o.x + S(20), yy + S(6)), ink, inf[i].engine + " / " + std::to_string(inf[i].clips) + " CLIP" + (inf[i].clips == 1 ? "" : "S"));
        {   // when it plays, as a tiny ruler
            const float rx0 = o.x + S(20), rx1 = o.x + S(20) + leftM - S(24), ry = yy + S(24);
            dl->AddLine(ImVec2(rx0, ry), ImVec2(rx1, ry), ink, S(0.8f));
            dl->AddLine(ImVec2(rx0 + (rx1 - rx0) * (float)(inf[i].t0 / end), ry), ImVec2(rx0 + (rx1 - rx0) * (float)(inf[i].t1 / end), ry), col, S(3.f));
            if (live && g_timelineRun) { const float px = rx0 + (rx1 - rx0) * (float)std::min(1.0, g_play / end); dl->AddLine(ImVec2(px, ry - S(4)), ImVec2(px, ry + S(4)), hot, S(1.5f)); }
        }
        // the input node of the row
        const ImVec2 rowIn(x - S(18), yy);
        dl->AddLine(rowIn, ImVec2(x, yy), col, lw);
        pins[i].clear();
        for (size_t k = 0; k < st[i].size(); ++k) {
            const sch::Stage& sg = st[i][k];
            const float cx = x + stageW * 0.5f;
            Pin pin; pin.in = ImVec2(x, yy); pin.out = ImVec2(x + stageW, yy); pin.ctl = ImVec2(cx, yy - S(22));
            ++ic;
            std::string des;
            switch (sg.kind) {
            case sch::Osc: case sch::Noise: case sch::Lfo: {   // a generator: a circle with its wave, grounded
                const float r = sg.kind == sch::Lfo ? S(10) : S(13);
                dl->AddLine(ImVec2(x, yy), ImVec2(cx - r, yy), col, lw);
                dl->AddCircle(ImVec2(cx, yy), r, col, 24, lw);
                ImVec2 wv[13];
                for (int q = 0; q <= 12; ++q) {
                    const float u = q / 12.f, px = cx - r * 0.65f + r * 1.3f * u;
                    float py = sg.kind == sch::Osc ? std::sin(u * 6.2831853f) : sg.kind == sch::Lfo ? (u < 0.5f ? 1 - 4 * u : 4 * u - 3) : ((q * 7) % 5 - 2) / 2.f;
                    wv[q] = ImVec2(px, yy - py * r * 0.42f);
                }
                dl->AddPolyline(wv, 13, col, 0, lw);
                dl->AddLine(ImVec2(cx + r, yy), ImVec2(x + stageW, yy), col, lw);
                ground(ImVec2(cx, yy + r), ink);
                des = (sg.kind == sch::Lfo ? "LFO" : sg.kind == sch::Noise ? "N" : "Q") + std::to_string(ic);
                break;
            }
            case sch::Vca: {   // an op-amp triangle, the envelope enters its top pin
                const float h = S(15);
                dl->AddLine(ImVec2(x, yy), ImVec2(cx - h, yy), col, lw);
                dl->AddTriangle(ImVec2(cx - h, yy - h), ImVec2(cx - h, yy + h), ImVec2(cx + h, yy), col, lw);
                txt(ImVec2(cx - h + S(3), yy - S(10)), col, "-"); txt(ImVec2(cx - h + S(3), yy + S(1)), col, "+");
                dl->AddLine(ImVec2(cx, yy - h * 0.5f), ImVec2(cx, yy - S(22)), col, lw);
                pin.ctl = ImVec2(cx, yy - S(22));
                dl->AddLine(ImVec2(cx + h, yy), ImVec2(x + stageW, yy), col, lw);
                des = "IC" + std::to_string(ic);
                break;
            }
            case sch::Filt: {  // RC low-pass: a series resistor, a capacitor to ground
                resistor(ImVec2(x, yy), ImVec2(cx + S(6), yy), col);
                dl->AddLine(ImVec2(cx + S(6), yy), ImVec2(x + stageW, yy), col, lw);
                dot(ImVec2(cx + S(18), yy), col);
                capacitor(ImVec2(cx + S(18), yy), ImVec2(cx + S(18), yy + S(22)), col);
                ground(ImVec2(cx + S(18), yy + S(22)), ink);
                dl->AddLine(ImVec2(cx - S(14), yy - S(9)), ImVec2(cx - S(14), yy - S(22)), col, lw);   // the cutoff control (an arrow onto the resistor)
                dl->AddTriangleFilled(ImVec2(cx - S(14), yy - S(6)), ImVec2(cx - S(17), yy - S(12)), ImVec2(cx - S(11), yy - S(12)), col);
                pin.ctl = ImVec2(cx - S(14), yy - S(22));
                des = "R" + std::to_string(ic) + "/C" + std::to_string(ic);
                break;
            }
            case sch::Dly: case sch::Rev: case sch::Seq: case sch::Midi: case sch::Box: default: {   // an IC package (box) with its function
                const float bw = S(44), bh = S(30);
                dl->AddLine(ImVec2(x, yy), ImVec2(cx - bw * 0.5f, yy), col, lw);
                dl->AddRect(ImVec2(cx - bw * 0.5f, yy - bh * 0.5f), ImVec2(cx + bw * 0.5f, yy + bh * 0.5f), col, 0.f, 0, lw);
                const char* fn = sg.kind == sch::Dly ? "DLY" : sg.kind == sch::Rev ? "REV" : sg.kind == sch::Seq ? "SEQ" : sg.kind == sch::Midi ? "MIDI" : sg.op.c_str();
                txt(ImVec2(cx, yy - S(7)), col, fn, 1);
                if (sg.kind == sch::Dly) {   // the feedback path over the box
                    dl->AddLine(ImVec2(cx + bw * 0.5f + S(6), yy), ImVec2(cx + bw * 0.5f + S(6), yy - bh * 0.5f - S(6)), col, lw);
                    dl->AddLine(ImVec2(cx + bw * 0.5f + S(6), yy - bh * 0.5f - S(6)), ImVec2(cx - bw * 0.5f - S(6), yy - bh * 0.5f - S(6)), col, lw);
                    dl->AddLine(ImVec2(cx - bw * 0.5f - S(6), yy - bh * 0.5f - S(6)), ImVec2(cx - bw * 0.5f - S(6), yy), col, lw);
                    dot(ImVec2(cx + bw * 0.5f + S(6), yy), col); dot(ImVec2(cx - bw * 0.5f - S(6), yy), col);
                }
                if (sg.kind == sch::Rev) {   // a spring inside
                    ImVec2 sp[9]; for (int q = 0; q < 9; ++q) sp[q] = ImVec2(cx - S(14) + q * S(3.5f), yy + S(7) + (q % 2 ? -S(3) : S(3)));
                    dl->AddPolyline(sp, 9, col, 0, lw);
                }
                if (sg.kind == sch::Seq) {   // a clock: a square wave
                    ImVec2 sq[] = {ImVec2(cx - S(14), yy + S(9)), ImVec2(cx - S(14), yy + S(3)), ImVec2(cx - S(5), yy + S(3)), ImVec2(cx - S(5), yy + S(9)),
                                   ImVec2(cx + S(4), yy + S(9)), ImVec2(cx + S(4), yy + S(3)), ImVec2(cx + S(13), yy + S(3))};
                    dl->AddPolyline(sq, 7, col, 0, lw);
                }
                if (sg.kind == sch::Midi) {  // the 5-pin socket
                    for (int q = 0; q < 5; ++q) { const float an = 3.14159f * (0.15f + 0.175f * q); dl->AddCircleFilled(ImVec2(cx + std::cos(an) * S(9), yy + S(10) - std::sin(an) * S(4)), S(1.3f), col); }
                }
                dl->AddLine(ImVec2(cx, yy - bh * 0.5f), ImVec2(cx, yy - S(22)), col, lw * 0.8f);
                pin.ctl = ImVec2(cx, yy - S(22));
                dl->AddLine(ImVec2(cx + bw * 0.5f, yy), ImVec2(x + stageW, yy), col, lw);
                des = (sg.kind == sch::Box ? "U" : "IC") + std::to_string(ic);
                break;
            }
            }
            // reference designator and value (the opcode) under the part, like R12 / 47K
            txt(ImVec2(cx, yy + S(24)), col, des, 1);
            txt(ImVec2(cx, yy + S(36)), ink, sg.op, 1);
            pins[i].push_back(pin);
            x += stageW;
        }
        // the row's output: to the channel, then to the OUT bus when it sounds
        const ImVec2 rowOut(x, yy);
        if (inf[i].sounds) {
            dl->AddLine(rowOut, ImVec2(busX, yy), col, lw);
            dot(ImVec2(busX, yy), col);
        } else {
            dl->AddLine(rowOut, ImVec2(x + S(12), yy), col, lw);
            dl->AddCircle(ImVec2(x + S(15), yy), S(3), col, 10, lw);   // an open terminal: data only, no sound
        }
        pins[i].insert(pins[i].begin(), Pin{rowIn, rowOut, rowIn});   // pins[i][0] = the row's own in / out
    }
    // ---- the links between tracks: from the sender's output, through the channel, along a rail above
    // the receiver, down into its input (audio) or into a control pin through R / C / D (data)
    std::vector<int> railUsed(n, 0);
    int rN = 0, cN = 0, dN = 0;
    for (size_t ci = 0; ci < cables.size(); ++ci) {
        const Cable& c = cables[ci];
        const size_t a = (size_t)c.from, b = (size_t)c.to;
        const bool hotW = live && glow[ci] > 0.08f;
        const ImU32 col = hotW ? hot : ink;
        const float lane = chanX + laneW * (float)ci;
        const ImVec2 from(pins[a][0].out.x, rowY[a]);
        const float railY = rowTop[b] + S(12) + S(11) * (float)railUsed[b]++;
        // which pin of the receiver: audio -> the row input; data -> the control pin of the first VCA / filter / box
        ImVec2 dst = pins[b][0].in;
        if (c.jack.kind != Audio) {
            for (size_t k = 1; k < pins[b].size(); ++k) {
                const int kd = st[b][k - 1].kind;
                if (kd == sch::Vca || kd == sch::Filt || kd == sch::Seq || kd == sch::Midi || kd == sch::Box || kd == sch::Osc) { dst = pins[b][k].ctl; break; }
            }
        }
        std::vector<ImVec2> path = {from, ImVec2(lane, from.y), ImVec2(lane, railY), ImVec2(dst.x, railY), dst};
        if (c.jack.kind == Audio) path = {from, ImVec2(lane, from.y), ImVec2(lane, railY), ImVec2(dst.x - S(10), railY), ImVec2(dst.x - S(10), dst.y), dst};
        // the wire, with the part on its last vertical drop (data)
        for (size_t k = 1; k + 1 < path.size(); ++k) dl->AddLine(path[k - 1], path[k], col, c.jack.kind == Audio ? lw * 1.6f : lw);
        dot(ImVec2(lane, from.y), col);
        dot(ImVec2(lane, railY), col);
        const ImVec2 p0 = path[path.size() - 2], p1 = path.back();
        std::string ref;
        const double wgt = schem::weight(inf[a], inf[b], end);
        char val[64]; std::snprintf(val, sizeof val, "%s %d%%", jackLabel(c.jack).c_str(), (int)std::lround(wgt * 100.0));
        if (c.jack.kind == Number) { resistor(p0, p1, col); ref = "R" + std::to_string(++rN); }
        else if (c.jack.kind == Midi) { capacitor(p0, p1, col); ref = "C" + std::to_string(++cN); }
        else if (c.jack.kind == Keys) { diode(p0, p1, col); ref = "D" + std::to_string(++dN); }
        else { dl->AddLine(p0, p1, col, lw * 1.6f); ref = "W" + std::to_string(ci + 1); }
        dot(p0, col);
        txt(ImVec2(p0.x + S(8), (p0.y + p1.y) * 0.5f - S(12)), col, ref);
        txt(ImVec2(p0.x + S(8), (p0.y + p1.y) * 0.5f - S(1)), col, val);
        // the live pulse along the wire
        if (live && runT[ci] >= 0.f) {
            float total = 0.f; for (size_t k = 1; k < path.size(); ++k) total += std::fabs(path[k].x - path[k - 1].x) + std::fabs(path[k].y - path[k - 1].y);
            float at = runT[ci] * total;
            ImVec2 q = path.back();
            for (size_t k = 1; k < path.size(); ++k) {
                const float l = std::fabs(path[k].x - path[k - 1].x) + std::fabs(path[k].y - path[k - 1].y);
                if (at <= l) { const float u = l > 0 ? at / l : 0.f; q = ImVec2(path[k - 1].x + (path[k].x - path[k - 1].x) * u, path[k - 1].y + (path[k].y - path[k - 1].y) * u); break; }
                at -= l;
            }
            dl->AddCircleFilled(q, S(6.f), patchmap::liveCol(80));
            dl->AddCircleFilled(q, S(3.5f), hot);
            runT[ci] += dt * std::max(0.7f, S(420.f) / std::max(S(40.f), total));
            if (runT[ci] >= 1.f) runT[ci] = (c.jack.kind == Audio && glow[ci] > 0.3f) ? 0.f : -1.f;
        }
    }
    // ---- the OUT bus and the terminal strip (MASTER L / R, GROUND)
    const float busTop = top + S(10), busBot = top + sheetH - S(130);
    dl->AddLine(ImVec2(busX, busTop), ImVec2(busX, std::max(busBot, busTop + S(60))), ink, lw * 2.f);
    txt(ImVec2(busX + S(4), busTop - S(2)), ink, "OUT BUS");
    {
        const float sy = busTop + S(10), rowH2 = S(22);
        const char* names[] = {"MASTER L", "MASTER R", "GROUND", "+ DSP"};
        dl->AddRect(ImVec2(stripX, sy), ImVec2(stripX + stripW, sy + rowH2 * 4), ink, 0.f, 0, lw);
        for (int k = 0; k < 4; ++k) {
            const float ty = sy + rowH2 * (k + 0.5f);
            if (k) dl->AddLine(ImVec2(stripX, sy + rowH2 * k), ImVec2(stripX + stripW, sy + rowH2 * k), ink, S(0.8f));
            dl->AddCircle(ImVec2(stripX + S(10), ty), S(4), ink, 12, lw);
            txt(ImVec2(stripX + S(22), ty - S(6)), ink, names[k]);
            txt(ImVec2(stripX + stripW + S(6), ty - S(6)), ink, std::string(1, (char)('A' + k)));
        }
        // the bus feeds MASTER L and R
        dl->AddLine(ImVec2(busX, sy + rowH2 * 0.5f), ImVec2(stripX + S(6), sy + rowH2 * 0.5f), ink, lw);
        dl->AddLine(ImVec2(busX, sy + rowH2 * 1.5f), ImVec2(stripX + S(6), sy + rowH2 * 1.5f), ink, lw);
        dot(ImVec2(busX, sy + rowH2 * 0.5f), ink); dot(ImVec2(busX, sy + rowH2 * 1.5f), ink);
        ground(ImVec2(stripX - S(14), sy + rowH2 * 2.5f), ink);
        dl->AddLine(ImVec2(stripX - S(14), sy + rowH2 * 2.5f), ImVec2(stripX + S(6), sy + rowH2 * 2.5f), ink, lw);
    }
    // ---- notes (bottom left) and the title block (bottom right)
    {
        const float ny = top + sheetH - S(108);
        txt(ImVec2(o.x + S(20), ny), ink, "NOTE:");
        txt(ImVec2(o.x + S(30), ny + S(14)), ink, "1.  R = number link (caws / cawr),  C = MIDI,  D = keys,  plain wire = audio bus.");
        txt(ImVec2(o.x + S(30), ny + S(28)), ink, "2.  % = share of the piece in which both ends of a link play.");
        txt(ImVec2(o.x + S(30), ny + S(42)), ink, "3.  Q / N / LFO = generators, IC = VCA (envelope), R/C = filter, DLY / REV / SEQ = processors.");
        txt(ImVec2(o.x + S(30), ny + S(56)), ink, "4.  The bar under every name: where in the piece the stage plays.");
    }
    {
        const float bw = S(230), bh = S(64);
        const ImVec2 b1(o.x + sheetW - S(10), top + sheetH - S(10)), b0(b1.x - bw, b1.y - bh);
        dl->AddRect(b0, b1, ink, 0.f, 0, lw);
        dl->AddLine(ImVec2(b0.x, b0.y + S(22)), ImVec2(b1.x, b0.y + S(22)), ink, S(0.8f));
        std::string title = g_proj.score.title;
        if (title.empty()) title = g_projectPath.empty() ? std::string("UNTITLED") : std::filesystem::u8path(g_projectPath).stem().u8string();
        txt(ImVec2(b0.x + S(8), b0.y + S(5)), ink, "CAW - CODE AUDIO WORKSTATION");
        txt(ImVec2(b0.x + S(8), b0.y + S(27)), ink, "SCHEMATIC, " + title);
        char ln[96]; std::snprintf(ln, sizeof ln, "%zu STAGES  %zu LINKS  %.0f s", n, cables.size(), end);
        txt(ImVec2(b0.x + S(8), b0.y + S(42)), ink, ln);
    }
    (void)paper;
    outH = sheetH + S(10);
}

// ---- PATCH view: the block diagram of the piece (roles, weighted wires, MASTER bus, time strips)
static void drawBlockDiagram(ImDrawList* dl, const std::vector<patchmap::Module>& mods, const std::vector<patchmap::Cable>& cables,
                          ImVec2 o, float W, float top, ImU32 ink, ImU32 paper, bool live, float& outH) {
    using namespace patchmap;
    const size_t n = mods.size();
    std::vector<schem::Info> inf(n);
    double end = 1.0;
    for (size_t i = 0; i < n; ++i) { inf[i] = schem::info(mods[i], cables, i); end = std::max(end, inf[i].t1); }
    // columns: controls first, then sources, processors, sinks; inside a role: by signal depth
    std::vector<int> depth(n, 0);
    for (size_t pass = 0; pass < n; ++pass) {
        bool changed = false;
        for (const Cable& c : cables)
            if (depth[(size_t)c.to] < depth[(size_t)c.from] + 1 && depth[(size_t)c.from] + 1 < (int)n) { depth[(size_t)c.to] = depth[(size_t)c.from] + 1; changed = true; }
        if (!changed) break;
    }
    int cols = 0; for (int d : depth) cols = std::max(cols, d + 1);
    const float masterW = S(46);
    const float blkW = S(190), headH = S(22), bodyH = S(56), portH = S(16), gapY = S(40);
    const float colW = std::max(blkW + S(120), (W - S(40) - masterW - S(40)) / (float)std::max(1, cols));
    std::vector<ImVec2> pos(n); std::vector<float> hgt(n);
    std::vector<float> colY((size_t)std::max(1, cols), 0.f);
    float maxY = 0.f;
    for (size_t i = 0; i < n; ++i) {
        const int rows = (int)std::max<size_t>(1, std::max(mods[i].ins.size(), mods[i].outs.size()));
        hgt[i] = headH + std::max(bodyH, portH * (float)rows + S(30)) + S(10);
        float& y = colY[(size_t)depth[i]];
        pos[i] = ImVec2(o.x + S(20) + colW * (float)depth[i], top + y);
        y += hgt[i] + gapY;
        maxY = std::max(maxY, y);
    }
    const float masterX = o.x + W - S(20) - masterW;
    auto port = [&](size_t m, bool out, const Jack& j) {
        const auto& v = out ? mods[m].outs : mods[m].ins;
        size_t idx = 0; for (size_t q = 0; q < v.size(); ++q) if (v[q].kind == j.kind && v[q].name == j.name) { idx = q; break; }
        return ImVec2(pos[m].x + (out ? blkW : 0.f), pos[m].y + headH + S(8) + portH * ((float)idx + 0.5f));
    };
    const ImU32 hot = patchmap::liveCol();
    const ImU32 soft = IM_COL32((ink >> IM_COL32_R_SHIFT) & 255, (ink >> IM_COL32_G_SHIFT) & 255, (ink >> IM_COL32_B_SHIFT) & 255, 60);
    // ---- the master bus bar on the right: everything that sounds goes there
    const float busTop = top, busBot = top + std::max(maxY - gapY, S(120));
    dl->AddRectFilled(ImVec2(masterX, busTop), ImVec2(masterX + S(10), busBot), ink);
    dl->AddText(ImVec2(masterX - S(4), busBot + S(6)), ink, "MASTER");
    {   // speaker symbol under the bus
        const float cx = masterX + S(5), cy = busBot + S(36);
        dl->AddRectFilled(ImVec2(cx - S(9), cy - S(6)), ImVec2(cx - S(3), cy + S(6)), ink);
        dl->AddTriangleFilled(ImVec2(cx - S(3), cy - S(6)), ImVec2(cx + S(7), cy - S(13)), ImVec2(cx + S(7), cy + S(13)), ink);
        dl->AddTriangleFilled(ImVec2(cx - S(3), cy + S(6)), ImVec2(cx + S(7), cy - S(13)), ImVec2(cx + S(7), cy + S(13)), ink);
        for (int r = 1; r <= 2; ++r) dl->PathArcTo(ImVec2(cx + S(9), cy), S(6) * (float)r + S(3), -0.8f, 0.8f, 10), dl->PathStroke(ink, 0, S(1.5f));
    }
    // ---- live state of each block (playing now)
    std::vector<bool> act(n, false);
    for (size_t i = 0; i < n; ++i) act[i] = live && trackActiveNow(mods[i].trackId);
    // ---- wires: orthogonal; audio = double line, width by weight; data = single thin line with its symbol
    static std::vector<float> runT, glow;
    static std::map<std::string, std::uint64_t> seen;
    if (runT.size() != cables.size()) { runT.assign(cables.size(), -1.f); glow.assign(cables.size(), 0.f); }
    const float dt = std::min(0.1f, ImGui::GetIO().DeltaTime);
    int backCount = 0;
    std::vector<std::vector<ImVec2>> paths(cables.size());
    for (size_t ci = 0; ci < cables.size(); ++ci) {
        const Cable& c = cables[ci];
        const ImVec2 a = port((size_t)c.from, true, c.jack), b = port((size_t)c.to, false, c.jack);
        const float lane = S(12) + S(7) * (float)(ci % 8);
        if (b.x > a.x + S(30)) { const float mx = std::min(b.x - S(16), a.x + lane + S(14)); paths[ci] = {a, ImVec2(mx, a.y), ImVec2(mx, b.y), b}; }
        else { const float y = top + maxY - gapY + S(20) + S(14) * (float)(backCount++ % 6);
               paths[ci] = {a, ImVec2(a.x + lane, a.y), ImVec2(a.x + lane, y), ImVec2(b.x - lane, y), ImVec2(b.x - lane, b.y), b}; }
    }
    auto polyLen = [](const std::vector<ImVec2>& p) { float t = 0; for (size_t k = 1; k < p.size(); ++k) t += std::fabs(p[k].x - p[k - 1].x) + std::fabs(p[k].y - p[k - 1].y); return t; };
    auto pointAt = [](const std::vector<ImVec2>& p, float at) {
        for (size_t k = 1; k < p.size(); ++k) {
            const float l = std::fabs(p[k].x - p[k - 1].x) + std::fabs(p[k].y - p[k - 1].y);
            if (at <= l || k + 1 == p.size()) { const float u = l > 0 ? std::min(1.f, at / l) : 0.f; return ImVec2(p[k - 1].x + (p[k].x - p[k - 1].x) * u, p[k - 1].y + (p[k].y - p[k - 1].y) * u); }
            at -= l;
        }
        return p.back();
    };
    for (size_t ci = 0; ci < cables.size(); ++ci) {
        const Cable& c = cables[ci];
        const auto& p = paths[ci];
        const double wgt = schem::weight(inf[(size_t)c.from], inf[(size_t)c.to], end);
        const bool audio = c.jack.kind == Audio;
        // live: traffic, but only while both ends play
        bool hotW = false;
        if (live) {
            const int kind = c.jack.kind;
            const std::string name = (kind == Midi || kind == Keys) ? std::string() : c.key;
            if (name == "@play" && g_timelineRun) patchact::hit(0, "@play");
            if (!((kind == Audio || kind == Number) && name.empty())) {
                const std::uint64_t h = patchact::hits(kind, name);
                std::uint64_t& sv = seen[std::to_string(ci) + "|" + std::to_string(kind) + ":" + name];
                if (h != sv) { sv = h; if (act[(size_t)c.from] && act[(size_t)c.to]) { glow[ci] = 1.f; if (runT[ci] < 0.f) runT[ci] = 0.f; } }
            }
            hotW = glow[ci] > 0.08f;
            glow[ci] = std::max(0.f, glow[ci] - dt * 2.f);
        }
        const ImU32 col = hotW ? hot : ink;
        const float w = audio ? S(1.6f) + S(4.5f) * (float)wgt : S(1.2f);
        for (size_t k = 1; k < p.size(); ++k) {
            if (audio) {   // a signal: a filled band of the weight's width with a light core
                dl->AddLine(p[k - 1], p[k], col, w + S(2.f));
                if (w > S(2.4f)) dl->AddLine(p[k - 1], p[k], paper, std::max(S(0.8f), w - S(2.4f)));
            } else {       // data: thin, dashed (number), dotted (MIDI), dash-dot (keys)
                const ImVec2 a = p[k - 1], b = p[k];
                const float len = std::fabs(b.x - a.x) + std::fabs(b.y - a.y);
                const float on = c.jack.kind == Midi ? S(2.f) : S(6.f), off = S(4.f);
                for (float t = 0; t < len; t += on + off) {
                    const float t1 = std::min(len, t + on);
                    dl->AddLine(ImVec2(a.x + (b.x - a.x) * t / len, a.y + (b.y - a.y) * t / len), ImVec2(a.x + (b.x - a.x) * t1 / len, a.y + (b.y - a.y) * t1 / len), col, w);
                }
            }
        }
        // the input symbol
        const ImVec2 e = p.back(); const float r = S(4.5f);
        if (audio) dl->AddTriangleFilled(e, ImVec2(e.x - r * 2.f, e.y - r * 1.2f), ImVec2(e.x - r * 2.f, e.y + r * 1.2f), col);
        else if (c.jack.kind == Number) { dl->AddCircleFilled(ImVec2(e.x - r, e.y), r, paper); dl->AddCircle(ImVec2(e.x - r, e.y), r, col, 12, S(1.4f)); }
        else if (c.jack.kind == Midi) dl->AddRectFilled(ImVec2(e.x - r * 2, e.y - r), ImVec2(e.x, e.y + r), col);
        else dl->AddQuadFilled(ImVec2(e.x - r, e.y - r), e, ImVec2(e.x - r, e.y + r), ImVec2(e.x - 2 * r, e.y), col);
        dl->AddCircleFilled(p.front(), S(2.6f), col);
        // label: bus name + weight
        char lb[96]; std::snprintf(lb, sizeof lb, "%s  %d%%", jackLabel(c.jack).c_str(), (int)std::lround(wgt * 100.0));
        size_t best = 1; float bl = 0.f;
        for (size_t k = 1; k < p.size(); ++k) { const float l = std::fabs(p[k].x - p[k - 1].x) + std::fabs(p[k].y - p[k - 1].y); if (l > bl) { bl = l; best = k; } }
        const ImVec2 mid((p[best - 1].x + p[best].x) * 0.5f, (p[best - 1].y + p[best].y) * 0.5f);
        const ImVec2 ts = ImGui::CalcTextSize(lb);
        if (bl > ts.x + S(10)) {
            dl->AddRectFilled(ImVec2(mid.x - ts.x * 0.5f - S(3), mid.y - ts.y - S(4)), ImVec2(mid.x + ts.x * 0.5f + S(3), mid.y - S(3)), paper);
            dl->AddText(ImVec2(mid.x - ts.x * 0.5f, mid.y - ts.y - S(4)), col, lb);
        }
        if (live && runT[ci] >= 0.f) {
            const float total = polyLen(p);
            const ImVec2 q = pointAt(p, runT[ci] * total);
            dl->AddCircleFilled(q, S(7.f), patchmap::liveCol(80));
            dl->AddCircleFilled(q, S(4.f), hot);
            runT[ci] += dt * std::max(0.7f, S(420.f) / std::max(S(40.f), total));
            if (runT[ci] >= 1.f) runT[ci] = (audio && glow[ci] > 0.3f) ? 0.f : -1.f;
        }
    }
    // ---- blocks
    for (size_t i = 0; i < n; ++i) {
        const schem::Info& f = inf[i];
        const ImVec2 a = pos[i], b(a.x + blkW, a.y + hgt[i]);
        const ImU32 edge = act[i] ? hot : ink;
        const float ew = act[i] ? S(2.6f) : S(1.8f);
        if (f.role == schem::Control) {   // data only: rounded, dashed outline
            dl->AddRectFilled(a, b, paper, S(10));
            const float per = 2 * (blkW + hgt[i]);
            for (float t = 0; t < per; t += S(10)) {
                auto P = [&](float u) {
                    u = std::fmod(u, per);
                    if (u < blkW) return ImVec2(a.x + u, a.y);
                    u -= blkW; if (u < hgt[i]) return ImVec2(b.x, a.y + u);
                    u -= hgt[i]; if (u < blkW) return ImVec2(b.x - u, b.y);
                    u -= blkW; return ImVec2(a.x, b.y - u);
                };
                dl->AddLine(P(t), P(t + S(6)), edge, ew);
            }
        } else {
            dl->AddRectFilled(a, b, paper);
            dl->AddRect(a, b, edge, 0.f, 0, ew);
            if (f.role == schem::Processor) { dl->AddRect(ImVec2(a.x + S(3), a.y + S(3)), ImVec2(b.x - S(3), b.y - S(3)), edge, 0.f, 0, S(0.8f)); }
        }
        // header: name + role
        static const char* roles[] = {"SOURCE", "PROCESSOR", "CONTROL", "OUTPUT"};
        dl->AddRectFilled(ImVec2(a.x + S(1), a.y + S(1)), ImVec2(b.x - S(1), a.y + headH), f.role == schem::Control ? soft : ink, f.role == schem::Control ? S(9) : 0.f, ImDrawFlags_RoundCornersTop);
        const ImU32 headInk = f.role == schem::Control ? ink : paper;
        dl->PushClipRect(a, ImVec2(b.x - S(76), a.y + headH), true);
        dl->AddText(ImVec2(a.x + S(7), a.y + S(4)), headInk, mods[i].title.c_str());
        dl->PopClipRect();
        const ImVec2 rs = ImGui::CalcTextSize(roles[f.role]);
        dl->AddText(ImVec2(b.x - rs.x - S(7), a.y + S(4)), headInk, roles[f.role]);
        // the role symbol (left of the body)
        const ImVec2 sc(a.x + S(22), a.y + headH + S(26));
        if (f.role == schem::Source) {          // oscillator: a circle with a sine
            dl->AddCircle(sc, S(13), ink, 24, S(1.6f));
            ImVec2 pt[17]; for (int q = 0; q <= 16; ++q) pt[q] = ImVec2(sc.x - S(9) + S(18) * q / 16.f, sc.y - S(6) * std::sin(6.2831853f * q / 16.f));
            dl->AddPolyline(pt, 17, ink, 0, S(1.4f));
        } else if (f.role == schem::Processor) { // filter: a box with a slope
            dl->AddRect(ImVec2(sc.x - S(13), sc.y - S(11)), ImVec2(sc.x + S(13), sc.y + S(11)), ink, 0, 0, S(1.4f));
            dl->AddLine(ImVec2(sc.x - S(10), sc.y - S(4)), ImVec2(sc.x + S(2), sc.y - S(4)), ink, S(1.4f));
            dl->AddLine(ImVec2(sc.x + S(2), sc.y - S(4)), ImVec2(sc.x + S(10), sc.y + S(8)), ink, S(1.4f));
        } else if (f.role == schem::Control) {   // control: a knob
            dl->AddCircle(sc, S(11), ink, 20, S(1.6f));
            dl->AddLine(sc, ImVec2(sc.x + S(7), sc.y - S(8)), ink, S(2));
            for (int q = 0; q < 7; ++q) { const float an = 2.4f + q * 0.75f; dl->AddLine(ImVec2(sc.x + std::cos(an) * S(14), sc.y + std::sin(an) * S(14)), ImVec2(sc.x + std::cos(an) * S(17), sc.y + std::sin(an) * S(17)), ink, S(1)); }
        } else {                                 // output: a speaker
            dl->AddRectFilled(ImVec2(sc.x - S(11), sc.y - S(6)), ImVec2(sc.x - S(4), sc.y + S(6)), ink);
            dl->AddTriangleFilled(ImVec2(sc.x - S(4), sc.y - S(6)), ImVec2(sc.x + S(8), sc.y - S(13)), ImVec2(sc.x + S(8), sc.y + S(13)), ink);
            dl->AddTriangleFilled(ImVec2(sc.x - S(4), sc.y + S(6)), ImVec2(sc.x + S(8), sc.y - S(13)), ImVec2(sc.x + S(8), sc.y + S(13)), ink);
        }
        // details: engine + clips, what it does
        char d1[96]; std::snprintf(d1, sizeof d1, "%s  -  %d clip%s", f.engine.c_str(), f.clips, f.clips == 1 ? "" : "s");
        dl->PushClipRect(ImVec2(a.x + S(42), a.y + headH), ImVec2(b.x - S(4), b.y), true);
        dl->AddText(ImVec2(a.x + S(44), a.y + headH + S(6)), ink, d1);
        if (!f.what.empty()) {
            std::string w = f.what; if (w.size() > 40) w = w.substr(0, 38) + "..";
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.85f, ImVec2(a.x + S(44), a.y + headH + S(24)), ink, w.c_str());
        }
        dl->PopClipRect();
        // time strip: where in the piece the block plays (and the playhead)
        const float ty = b.y - S(9), tx0 = a.x + S(8), tx1 = b.x - S(8);
        dl->AddLine(ImVec2(tx0, ty), ImVec2(tx1, ty), soft, S(3));
        dl->AddLine(ImVec2(tx0 + (tx1 - tx0) * (float)(f.t0 / end), ty), ImVec2(tx0 + (tx1 - tx0) * (float)(f.t1 / end), ty), ink, S(3));
        if (live && g_timelineRun) { const float px = tx0 + (tx1 - tx0) * (float)std::min(1.0, g_play / end); dl->AddLine(ImVec2(px, ty - S(4)), ImVec2(px, ty + S(4)), hot, S(2)); }
        // ports
        for (const Jack& j : mods[i].ins) { const ImVec2 p = port(i, false, j); dl->AddLine(p, ImVec2(p.x + S(6), p.y), ink, S(1.5f)); }
        for (const Jack& j : mods[i].outs) { const ImVec2 p = port(i, true, j); dl->AddLine(ImVec2(p.x - S(6), p.y), p, ink, S(1.5f)); }
        // a block that sounds feeds the master bus: a thick line from its right edge to the bar
        if (f.sounds) {
            const float y = b.y - S(22);
            const ImVec2 s0(b.x, y), s1(masterX, y);
            dl->AddLine(s0, s1, act[i] ? hot : soft, S(3.f));
            dl->AddTriangleFilled(ImVec2(masterX, y), ImVec2(masterX - S(8), y - S(5)), ImVec2(masterX - S(8), y + S(5)), act[i] ? hot : ink);
        }
    }
    outH = std::max(maxY, busBot - top + S(60)) + S(14) * (float)std::min(6, backCount) + S(30);
}

void drawScoreRoutingMap() {
    using namespace patchmap;
    loadColors();
    float pc[3] = {((patchRgb() >> 16) & 255) / 255.f, ((patchRgb() >> 8) & 255) / 255.f, (patchRgb() & 255) / 255.f};
    float bc[3] = {((paperRgb() >> 16) & 255) / 255.f, ((paperRgb() >> 8) & 255) / 255.f, (paperRgb() & 255) / 255.f};
    auto pack = [](const float* c) { return ((uint32_t)std::lround(c[0] * 255) << 16) | ((uint32_t)std::lround(c[1] * 255) << 8) | (uint32_t)std::lround(c[2] * 255); };
    if (ImGui::ColorEdit3("Patch##pm_patch", pc, ImGuiColorEditFlags_NoInputs)) { patchRgb() = pack(pc); saveColors(); }
    ImGui::SameLine();
    if (ImGui::ColorEdit3("Background##pm_paper", bc, ImGuiColorEditFlags_NoInputs)) { paperRgb() = pack(bc); saveColors(); }
    ImGui::SameLine();
    ImGui::SameLine();
    float lc[3] = {((liveRgb() >> 16) & 255) / 255.f, ((liveRgb() >> 8) & 255) / 255.f, (liveRgb() & 255) / 255.f};
    if (ImGui::ColorEdit3("Live##pm_live_col", lc, ImGuiColorEditFlags_NoInputs)) { liveRgb() = pack(lc); saveColors(); }
    if (ImGui::IsItemHovered()) helpTip("%s", "The colour of the Live light: the glowing jacks, the running pulses and the active wires / stages.");
    ImGui::SameLine();
    if (ImGui::SmallButton("Default##pm_def")) { patchRgb() = 0x000000u; paperRgb() = 0xFFFFFFu; liveRgb() = 0xED8026u; saveColors(); }
    ImGui::SameLine(0, S(20));
    static bool live = false;
    {   // Live: the sheet flashes with what really passes - a pulse runs along the cable from sender to receiver
        const bool was = live;
        if (was) pushBtnOn(ImVec4(0.80f, 0.20f, 0.18f, 1.f));
        if (ImGui::SmallButton(live ? "Live  (on)##pm_live" : "Live##pm_live")) live = !live;
        if (was) ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered()) helpTip("%s", "Show the traffic while the project plays: a sending jack lights up, a pulse travels along the cable, and the receiving jack lights up when it arrives.");
    }
    ImGui::SameLine(0, S(20));
    static int view = 0;   // 0 patch sheet, 1 schematic
    if (ImGui::RadioButton("Patch##pm_v0", view == 0)) view = 0;
    ImGui::SameLine();
    if (ImGui::RadioButton("Schematic##pm_v1", view == 1)) view = 1;
    ImGui::SameLine(0, S(20));
    static float zoom = 1.f;   // both views: the whole sheet is scaled (Ctrl + wheel over it works too)
    {
        int pct = zoom < 0.f ? 100 : (int)std::lround(zoom * 100.f);
        ImGui::SetNextItemWidth(S(140));
        if (ImGui::SliderInt("##pm_zoom", &pct, 30, 150, "zoom %d%%", ImGuiSliderFlags_AlwaysClamp)) zoom = pct / 100.f;
    }
    if (ImGui::IsItemHovered()) helpTip("%s", "Zoom the sheet (Ctrl + mouse wheel over the sheet). Double-click to type a value.");
    ImGui::SameLine();
    if (ImGui::SmallButton("Fit##pm_fit")) zoom = -1.f;   // fit to the window width on the next draw
    std::vector<Module> mods; std::vector<Cable> cables;
    build(mods, cables);
    const ImU32 ink = IM_COL32((patchRgb() >> 16) & 255, (patchRgb() >> 8) & 255, patchRgb() & 255, 255);
    const ImU32 paper = IM_COL32((paperRgb() >> 16) & 255, (paperRgb() >> 8) & 255, paperRgb() & 255, 255);
    // Both scrollbars are always there: a scrollbar that comes and goes changes the width the sheet is
    // laid out for, which changes the content size, which brings the scrollbar back (the window shook).
    ImGui::BeginChild("##patch_sheet", ImVec2(0, 0), true, ImGuiWindowFlags_HorizontalScrollbar |
                      ImGuiWindowFlags_AlwaysHorizontalScrollbar | ImGuiWindowFlags_AlwaysVerticalScrollbar |
                      (ImGui::GetIO().KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : 0));   // Ctrl + wheel zooms instead of scrolling
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float k = S(1.f);
    const float W = std::max(S(600), ImGui::GetWindowContentRegionMax().x - ImGui::GetWindowContentRegionMin().x);   // the fixed view width (not the scrolled content)
    // legend
    const float legendH = S(34);
    if (view == 0 || view == 1) {   // Patch = the block diagram, Schematic = the circuit sheet
        float h = 0.f;
        {   // the paper: the whole visible area (the background - not scaled)
            const ImVec2 wa = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
            dl->AddRectFilled(wa, ImVec2(wa.x + ws.x, wa.y + ws.y), paper);
        }
        // ZOOM: everything is drawn at 100 %, then the new vertices are scaled around the sheet's corner
        const int vtx0 = dl->VtxBuffer.Size;
        const float viewW = W;
        if (ImGui::IsWindowHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0.f)
            zoom = std::min(1.5f, std::max(0.3f, (zoom < 0.f ? 1.f : zoom) * (ImGui::GetIO().MouseWheel > 0 ? 1.1f : 1.f / 1.1f)));
        // measure first (draw into a throwaway list would cost; the height is computed inside: draw, then size)
        const float avail = ImGui::GetContentRegionAvail().y;
        if (mods.empty()) {
            dl->AddText(ImVec2(o.x + S(20), o.y + legendH + S(20)), ink, "No connections between tracks yet.");
            h = S(80);
        } else if (view == 0) {
            {   // the Patch legend
                float x = o.x + S(14); const float y = o.y + S(16);
                dl->AddText(ImVec2(x, y - S(8)), ink, "PATCH"); x += S(80);
                dl->AddLine(ImVec2(x, y - S(2)), ImVec2(x + S(40), y - S(2)), ink, S(5)); dl->AddLine(ImVec2(x, y - S(2)), ImVec2(x + S(40), y - S(2)), paper, S(2));
                dl->AddText(ImVec2(x + S(46), y - S(9)), ink, "audio (width = how much)"); x += S(220);
                for (float t = 0; t < S(40); t += S(10)) dl->AddLine(ImVec2(x + t, y - S(2)), ImVec2(x + t + S(6), y - S(2)), ink, S(1.2f));
                dl->AddText(ImVec2(x + S(46), y - S(9)), ink, "data: o number  [] MIDI  <> keys"); x += S(260);
                dl->AddText(ImVec2(x, y - S(9)), ink, "% = share of the piece the link is used");
            }
            drawBlockDiagram(dl, mods, cables, o, W, o.y + legendH + S(20), ink, paper, live, h);
            h += legendH + S(10);
        } else drawSchematic(dl, mods, cables, o, W, o.y + S(10), ink, paper, live, h);
        // the sheet's real width: the furthest vertex drawn
        float maxX = o.x + W;
        for (int v = vtx0; v < dl->VtxBuffer.Size; ++v) maxX = std::max(maxX, dl->VtxBuffer[v].pos.x);
        const float fullW = maxX - o.x + S(10), fullH = S(10) + h;
        if (zoom < 0.f) zoom = std::min(1.5f, std::max(0.3f, viewW / std::max(1.f, fullW)));   // Fit
        if (std::fabs(zoom - 1.f) > 1e-3f)
            for (int v = vtx0; v < dl->VtxBuffer.Size; ++v) {
                ImVec2& p = dl->VtxBuffer[v].pos;
                p.x = o.x + (p.x - o.x) * zoom;
                p.y = o.y + (p.y - o.y) * zoom;
            }
        ImGui::Dummy(ImVec2(std::floor(fullW * zoom), std::floor(std::max(fullH * zoom, avail - S(4)))));
        ImGui::EndChild();
        return;
    }
    // module layout: a grid, every module as tall as its jacks
    const float modW = S(190), rowH = S(20), head = S(28), gapX = S(90), gapY = S(70);
    const int cols = std::max(1, (int)((W - S(20)) / (modW + gapX)));
    std::vector<ImVec2> pos(mods.size());
    std::vector<float> hgt(mods.size());
    float colY[16] = {};
    float totalH = 0.f;
    for (size_t i = 0; i < mods.size(); ++i) {
        const int col = (int)(i % (size_t)cols);
        const int rows = (int)std::max(mods[i].ins.size(), mods[i].outs.size());
        hgt[i] = head + rowH * (float)std::max(1, rows) + S(10);
        pos[i] = ImVec2(o.x + S(20) + col * (modW + gapX), o.y + legendH + S(16) + colY[std::min(col, 15)]);
        colY[std::min(col, 15)] += hgt[i] + gapY;
        totalH = std::max(totalH, colY[std::min(col, 15)]);
    }
    const float H = std::max(ImGui::GetContentRegionAvail().y, legendH + totalH + S(40));
    dl->AddRectFilled(o, ImVec2(o.x + W, o.y + H), paper);
    {   // legend: the four cable kinds
        float x = o.x + S(14); const float y = o.y + S(16);
        dl->AddText(ImVec2(x, y - S(8)), ink, "PATCH SHEET"); x += S(110);
        for (int kd = 0; kd < 4; ++kd) {
            cable(dl, ImVec2(x, y - S(6)), ImVec2(x + S(46), y - S(6)), kd, ink, 0.4f * k);
            dl->AddText(ImVec2(x + S(52), y - S(13)), ink, kindName(kd));
            x += S(120);
        }
    }
    auto jackPos = [&](size_t m, bool out, const Jack& j) {
        const auto& v = out ? mods[m].outs : mods[m].ins;
        size_t idx = 0; for (size_t q = 0; q < v.size(); ++q) if (v[q].kind == j.kind && v[q].name == j.name) { idx = q; break; }
        return ImVec2(pos[m].x + (out ? modW : 0.f), pos[m].y + head + rowH * (float)idx + rowH * 0.5f + S(4));
    };
    if (mods.empty()) {
        dl->AddText(ImVec2(o.x + S(20), o.y + legendH + S(20)), ink, "No connections between tracks yet.");
        dl->AddText(ImVec2(o.x + S(20), o.y + legendH + S(40)), ink, "Send from one track and receive in another (caws / cawr, audio buses, MIDI, VSTe inputs).");
    }
    // modules
    for (size_t i = 0; i < mods.size(); ++i) {
        const ImVec2 a = pos[i], b(a.x + modW, a.y + hgt[i]);
        dl->AddRectFilled(a, b, paper, S(3));
        dl->AddRect(a, b, ink, S(3), 0, S(1.6f));
        dl->AddLine(ImVec2(a.x, a.y + head), ImVec2(b.x, a.y + head), ink, S(1.f));
        dl->PushClipRect(a, ImVec2(b.x - S(4), a.y + head), true);
        dl->AddText(ImVec2(a.x + S(8), a.y + S(7)), ink, mods[i].title.c_str());
        dl->PopClipRect();
        const ImVec2 ts = ImGui::CalcTextSize(mods[i].tag.c_str());
        dl->AddText(ImVec2(b.x - ts.x - S(8), a.y + S(7)), ink, mods[i].tag.c_str());
        for (size_t q = 0; q < mods[i].ins.size(); ++q) {
            const ImVec2 jp = jackPos(i, false, mods[i].ins[q]);
            dl->AddCircleFilled(jp, S(5.5f), paper); dl->AddCircle(jp, S(5.5f), ink, 16, S(1.6f)); dl->AddCircleFilled(jp, S(2.f), ink);
            dl->AddText(ImVec2(jp.x + S(10), jp.y - S(7)), ink, jackLabel(mods[i].ins[q]).c_str());
        }
        for (size_t q = 0; q < mods[i].outs.size(); ++q) {
            const ImVec2 jp = jackPos(i, true, mods[i].outs[q]);
            dl->AddCircleFilled(jp, S(5.5f), paper); dl->AddCircle(jp, S(5.5f), ink, 16, S(1.6f)); dl->AddCircleFilled(jp, S(2.f), ink);
            const std::string lb = jackLabel(mods[i].outs[q]);
            const ImVec2 ls = ImGui::CalcTextSize(lb.c_str());
            dl->AddText(ImVec2(jp.x - ls.x - S(10), jp.y - S(7)), ink, lb.c_str());
        }
    }
    // cables, on top. LIVE: every frame each cable asks its bridge "did anything pass since the last
    // frame?" (a counter). Yes: the sender jack lights, a pulse starts; when the pulse reaches the
    // other end the receiver lights. Audio keeps sending pulses while the signal lasts.
    struct Pulse { size_t cable; float t; };
    static std::vector<Pulse> pulses;
    static std::vector<std::uint64_t> seen;
    static std::vector<float> outGlow, inGlow, lastSend;
    if (seen.size() != cables.size()) { seen.assign(cables.size(), 0); outGlow.assign(cables.size(), 0.f); inGlow.assign(cables.size(), 0.f); lastSend.assign(cables.size(), -10.f); pulses.clear(); }
    const float dt = std::min(0.1f, ImGui::GetIO().DeltaTime);
    const float now = (float)ImGui::GetTime();
    const ImU32 hot = patchmap::liveCol();
    auto glowAt = [&](ImVec2 p, float g) {
        if (g <= 0.02f) return;
        const int a = (int)std::lround(std::min(1.f, g) * 255.f);
        dl->AddCircleFilled(p, S(12.f), patchmap::liveCol(a / 3));
        dl->AddCircleFilled(p, S(6.5f), patchmap::liveCol(a));
    };
    auto bezier = [&](ImVec2 a, ImVec2 b, float t) {
        const float dist = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
        const float sag = 25.f * k + dist * 0.18f;
        const ImVec2 c1(a.x + std::max(30.f * k, (b.x - a.x) * 0.3f), a.y + sag), c2(b.x - std::max(30.f * k, (b.x - a.x) * 0.3f), b.y + sag);
        const float u = 1.f - t;
        return ImVec2(u * u * u * a.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * b.x,
                      u * u * u * a.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * b.y);
    };
    for (size_t ci = 0; ci < cables.size(); ++ci) {
        const Cable& c = cables[ci];
        const ImVec2 a = jackPos((size_t)c.from, true, c.jack), b = jackPos((size_t)c.to, false, c.jack);
        if (live) {
            const int kind = c.jack.kind;
            std::string name = (kind == Midi || kind == Keys) ? std::string() : c.key;
            if (name == "@play" && g_timelineRun) patchact::hit(0, "@play");   // engine-internal audio: flowing while the transport plays
            const std::uint64_t h = (kind == Audio || kind == Number) && name.empty() ? seen[ci] : patchact::hits(kind, name);
            const bool ends = trackActiveNow(mods[(size_t)c.from].trackId) && trackActiveNow(mods[(size_t)c.to].trackId);
            if (h != seen[ci] && !ends) seen[ci] = h;   // traffic while a clip at either end is silent: not shown
            if (h != seen[ci]) {
                seen[ci] = h;
                outGlow[ci] = 1.f;
                const float gap = kind == Audio ? 0.18f : 0.04f;     // audio: a stream of pulses, events: one each (fast ones merge)
                if (now - lastSend[ci] >= gap && pulses.size() < 600) { pulses.push_back({ci, 0.f}); lastSend[ci] = now; }
            }
        }
        cable(dl, a, b, c.jack.kind, live && outGlow[ci] > 0.15f ? hot : ink, k);
        dl->AddCircleFilled(a, S(3.f), ink); dl->AddCircleFilled(b, S(3.f), ink);
        if (live) { glowAt(a, outGlow[ci]); glowAt(b, inGlow[ci]); }
        outGlow[ci] = std::max(0.f, outGlow[ci] - dt * 3.f);
        inGlow[ci] = std::max(0.f, inGlow[ci] - dt * 3.f);
    }
    if (live) {
        for (size_t i = 0; i < pulses.size();) {
            Pulse& p = pulses[i];
            if (p.cable >= cables.size()) { pulses[i] = pulses.back(); pulses.pop_back(); continue; }
            const Cable& c = cables[p.cable];
            const ImVec2 a = jackPos((size_t)c.from, true, c.jack), b = jackPos((size_t)c.to, false, c.jack);
            const float dist = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
            p.t += dt * std::max(0.7f, S(420.f) / std::max(S(40.f), dist));   // about 420 px / s, at most 1.4 s per cable
            if (p.t >= 1.f) { inGlow[p.cable] = 1.f; pulses[i] = pulses.back(); pulses.pop_back(); continue; }   // arrived: the receiver lights
            const ImVec2 q = bezier(a, b, p.t);
            dl->AddCircleFilled(q, S(8.f), patchmap::liveCol(80));
            dl->AddCircleFilled(q, S(4.5f), hot);
            ++i;
        }
        if (!g_timelineRun && pulses.empty())
            dl->AddText(ImVec2(o.x + S(14), o.y + H - S(24)), ink, "Live: press Play - the sheet shows what passes between the tracks.");
    } else { pulses.clear(); for (float& g : outGlow) g = 0.f; for (float& g : inGlow) g = 0.f; }
    ImGui::Dummy(ImVec2(W, H));
    ImGui::EndChild();
}

#include "app.h"
void drawScoreMapWindow() {
    if (!g_scoreMapOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(700), S(500)), ImGuiCond_FirstUseEver);
    winMaxPrepareT("Map score");
    if (ImGui::Begin("Map score", &g_scoreMapOpen, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Map score");
        drawScoreRoutingMap();
    }
    ImGui::End();
}
#include "app.h"
void drawScoreExportControls() {
    ImGui::TextUnformatted("Score");
    ImGui::SetNextItemWidth(S(260));
    caw_ui::combo("##score_export_type", &g_scoreExportType, "Overview (SVG)\0Full score (HTML)\0");
    ImGui::TextUnformatted("Color");
    ImGui::SetNextItemWidth(S(260));
    caw_ui::combo("##score_export_color", &g_scoreExportColor, "Colour\0Black and white\0");
    if (ImGui::Button("Export score")) generateScore(g_scoreExportType == 1, g_scoreExportColor == 1);
}
#include "app.h"
void drawScoreExportWindow() {
    if (!g_scoreExportOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(360), S(210)), ImGuiCond_FirstUseEver);
    winMaxPrepareT("Export score");
    if (ImGui::Begin("Export score", &g_scoreExportOpen, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Export score");
        drawScoreExportControls();
    }
    ImGui::End();
}
#include "app.h"
void drawCodeExportWindow() {
    if (!g_codeExportOpen) return;
    static int mode = 0, filter = 0;
    ImGui::SetNextWindowSize(ImVec2(S(570), S(330)), ImGuiCond_FirstUseEver);
    winMaxPrepareT("Export code");
    if (ImGui::Begin("Export code", &g_codeExportOpen, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Export code");
        ImGui::TextUnformatted("Format");
        ImGui::SetNextItemWidth(-1);
        caw_ui::combo("##code_export_format", &mode,
            "Separate raw clip files\0All raw clip code in one TXT\0Csound clip code in one ORC\0Csound instruments in one ORC\0Whole project as CSD\0");
        if (mode <= 1) {
            ImGui::TextUnformatted("Include");
            ImGui::SetNextItemWidth(-1);
            caw_ui::combo("##code_export_filter", &filter, "All clip code\0Csound clips only\0VST CAW clips only\0");
        }
        if (mode == 0) ImGui::TextWrapped("Writes one original source file per clip. VST CAW code stays separate from Csound.");
        else if (mode == 1) ImGui::TextWrapped("Combines the original clip text into one labelled TXT file.");
        else if (mode == 2) ImGui::TextWrapped("Combines raw Csound clip bodies. The file is not a standalone orchestra.");
        else if (mode == 3) ImGui::TextWrapped("Wraps Csound clips as instruments. Some code may still depend on project opcodes, files or CAW helpers.");
        else ImGui::TextWrapped("Generates a Csound project and score. SuperCollider and Pure Data clips are not included in Csound export. External files may be needed; CAW-hosted VST plugins do not run standalone in Csound.");
        ImGui::Spacing();
        ImGui::TextDisabled("SuperCollider and Pure Data audio export is not implemented yet.");
        ImGui::TextDisabled("A new folder is created, so existing exports are not overwritten.");
        if (ImGui::Button("Export code")) {
            exportCodeClips(static_cast<code_export::Mode>(mode), static_cast<code_export::Filter>(filter));
        }
    }
    ImGui::End();
}
#include "app.h"
void drawLogo(ImDrawList* dl, ImVec2 origin, float size) {
    const LogoVariant* best = nullptr;
    for (int i = 0; i < g_logoVariantsReady; ++i)
        if (!best || std::fabs(g_logoVariants[i].px - size) < std::fabs(best->px - size)) best = &g_logoVariants[i];
    if (best && std::fabs(best->px - size) < 2.f) {
        const ImVec2 p(std::floor(origin.x + .5f), std::floor(origin.y + .5f));   // whole pixels: 1:1, no blur
        dl->AddImage(ImGui::GetIO().Fonts->TexID, p, ImVec2(p.x + best->px, p.y + best->px), best->uv0, best->uv1);
        return;
    }
    if (g_logoReady)
        dl->AddImage(ImGui::GetIO().Fonts->TexID, origin, ImVec2(origin.x + size, origin.y + size), g_logoUv0, g_logoUv1);
}
#include "app.h"
void drawMainMenuBar() {
    if (!ImGui::BeginMenuBar()) return;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New project", keys::label(keys::Action::New))) newProject();
        if (ImGui::MenuItem("Open project...", keys::label(keys::Action::Open))) openProject();
        if (ImGui::MenuItem("Save", keys::label(keys::Action::Save))) saveProject(false);
        if (ImGui::MenuItem("Save As...")) saveProject(true);
        // A regular selectable opens the side popup on click, not hover.
        // Unlike BeginMenu, it never draws ImGui's arrow underneath the plus.
        const bool exportClicked = ImGui::Selectable("Export", false, ImGuiSelectableFlags_DontClosePopups);
        const ImVec2 exportA = ImGui::GetItemRectMin(), exportB = ImGui::GetItemRectMax();
        caw_ui::disclosure(ImGui::GetWindowDrawList(),
                           ImVec2(exportB.x - S(12), (exportA.y + exportB.y) * .5f),
                           ImGui::GetFontSize() * .19f, ImGui::GetColorU32(ImGuiCol_Text), false);
        if (exportClicked && !ImGui::IsPopupOpen("##export_flyout")) ImGui::OpenPopup("##export_flyout");
        ImGui::SetNextWindowPos(ImVec2(exportB.x, exportA.y), ImGuiCond_Appearing);
        bool exportAction = false;
        if (ImGui::BeginPopup("##export_flyout")) {
            if (ImGui::MenuItem("Audio export...", nullptr, false, true)) { g_audioExportOpen = true; exportAction = true; }
            if (g_renderActive && ImGui::MenuItem("Cancel audio export")) { cancelRender(); exportAction = true; }
            if (ImGui::MenuItem("Code clips...")) { g_codeExportOpen = true; exportAction = true; }
            if (ImGui::MenuItem("Score...")) { g_scoreExportOpen = true; exportAction = true; }
            if (ImGui::MenuItem("Console...")) { g_consoleExportOpen = true; exportAction = true; }
            ImGui::EndPopup();
        }
        if (exportAction) ImGui::CloseCurrentPopup();
        ImGui::Separator();
        if (ImGui::MenuItem("Exit", keys::label(keys::Action::Quit))) appRequestClose();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", keys::label(keys::Action::Undo), false, canUndo())) undo();
        if (ImGui::MenuItem("Redo", keys::label(keys::Action::Redo), false, canRedo())) redo();
        ImGui::Separator();
        if (ImGui::MenuItem("Select tool", keys::label(keys::Action::ToolSelect), g_tool == Tool::Select)) g_tool = Tool::Select;
        if (ImGui::MenuItem("Pen 1", keys::label(keys::Action::ToolPen), g_tool == Tool::Pen)) g_tool = Tool::Pen;
        if (ImGui::MenuItem("Pen 2", keys::label(keys::Action::ToolPen2), g_tool == Tool::Pen2)) g_tool = Tool::Pen2;
        if (ImGui::MenuItem("Cut tool", keys::label(keys::Action::ToolCut), g_tool == Tool::Cut)) g_tool = Tool::Cut;
        if (ImGui::MenuItem("Join MIDI regions", keys::label(keys::Action::Join), g_tool == Tool::Join)) runJoinTool();
        ImGui::Separator();
        int laneIndex = -1;
        Clip* clip = selectedClip(&laneIndex);
        if (ImGui::MenuItem("Duplicate selected clips", keys::label(keys::Action::Duplicate), false, !g_selClips.empty())) duplicateSelectedClips();
        if (ImGui::MenuItem("Duplicate clip as new instrument", nullptr, false, clip != nullptr)) duplicateClipAsNew(laneIndex, g_selClip);
        if (ImGui::MenuItem("Edit selected clip code", nullptr, false, clip != nullptr) && clip) clip->editorOpen = true;
        validateAutoSelection();
        if (ImGui::MenuItem("Delete selected automation points", keys::label(keys::Action::Delete), false, hasAutoSelection())) deleteSelectedAutoPoints();
        ImGui::Separator();
        if (ImGui::MenuItem("Key commands...")) g_keyEditorOpen = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Pool")) {
        if (ImGui::MenuItem("File")) g_audioPoolOpen = true;
        if (g_langCsound) {
            if (ImGui::MenuItem("UDO")) g_udoPoolOpen = true;
            if (ImGui::MenuItem("Instrument")) g_instrPoolOpen = true;
            if (ImGui::MenuItem("Orchestra")) g_orchestraOpen = true;
            if (ImGui::MenuItem("Includes")) g_includePoolOpen = true;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        ImGui::MenuItem("Monitor panel", nullptr, &g_showMonitor);
        ImGui::MenuItem("Help panel", nullptr, &g_helpOn);
        ImGui::Separator();
        ImGui::MenuItem("Master meter and gain", nullptr, &g_viewMeter);
        ImGui::MenuItem("Spectrum", nullptr, &g_viewSpectrum);
        ImGui::MenuItem("Signal scope", nullptr, &g_viewScope);
        ImGui::MenuItem("Console", nullptr, &g_viewConsole);
        if (ImGui::MenuItem("Virtual controller", keys::label(keys::Action::VirtualController))) openVirtualController();
        ImGui::Separator();
        ImGui::TextDisabled("Timeline");
        if (ImGui::MenuItem("Hide / show all automation lanes", keys::label(keys::Action::HideAutomation))) toggleHideAllAutomation();
        if (ImGui::MenuItem("Show all automation lanes", keys::label(keys::Action::ShowAutomation))) showAllAutomation();
        if (ImGui::MenuItem("Hide / show all MIDI lanes", keys::label(keys::Action::HideMidi))) toggleHideAllMidi();
        if (ImGui::MenuItem("Show all MIDI lanes", keys::label(keys::Action::ShowMidi))) showAllMidi();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Score")) {
        if (ImGui::MenuItem("Edit score")) g_scoreOpen = true;
        if (ImGui::MenuItem("Live")) g_scoreLiveOpen = true;
        if (ImGui::MenuItem("Map score")) g_scoreMapOpen = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Settings")) {
        if (ImGui::MenuItem("Engines...")) g_chooseLanguages = true;
        ImGui::Separator();
        static const char* tabs[] = {"General", "Audio", "MIDI", "Programs", "Editor", "Advanced", "Files"};
        static const int ids[] = {6, 0, 7, 1, 3, 4, 5};
        for (int i = 0; i < 7; ++i)
            if ((ids[i] != 4 || g_langCsound) && ImGui::MenuItem(tabs[i])) { g_settingsOpen = true; g_settingsGoto = ids[i]; }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("About CAW")) g_aboutOpen = true;
        ImGui::EndMenu();
    }
    ImGui::EndMenuBar();
    if (g_chooseLanguages) { ImGui::OpenPopup("Choose engines###caw_languages"); g_chooseLanguages = false; }
    if (ImGui::BeginPopupModal("Choose engines###caw_languages", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(ImVec4(0.93f, 0.50f, 0.15f, 1.f), "Select the engines");
        ImGui::Separator();
        ImGui::Checkbox("Csound", &g_langCsound);
        ImGui::Checkbox("Pure Data", &g_langPd);
        ImGui::Checkbox("SuperCollider", &g_langSc);
        ImGui::Checkbox("CAW: VST", &g_langVst);
        ImGui::Checkbox("CAW: sample", &g_langAudio);
        ImGui::Spacing();
        if (!g_langCsound && !g_langPd && !g_langSc && !g_langVst && !g_langAudio)
            ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.f), "DSP off: score only.");
        if (ImGui::Button("Continue", ImVec2(S(110), 0))) {
            // The engine set changed while DSP is running: stop EVERYTHING so the DSP button
            // honestly reads "off". The user presses DSP again to run the new set (a green DSP
            // that no longer matches the checked engines is what hid this before).
            const bool ranCsound = g_liveCsound;
            const bool ranPd = g_mixedPd || g_pdEngineOn;
            const bool ranSc = g_scEngineOn;
            const bool ranVst = g_vstEngineOn;
            const bool ranSample = g_sampleEngineOn;
            const bool anyRunning = ranCsound || ranPd || ranSc || ranVst || ranSample;
            const bool setChanged = anyRunning && (g_langCsound != ranCsound || g_langPd != ranPd || g_langSc != ranSc || g_langVst != ranVst || g_langAudio != ranSample);
            if (setChanged) {
                stopPlayback();   // Csound (+ the mixed PD engine on it)
                if (g_scEngineOn) stopScEngine();
                if (g_vstEngineOn) stopVstEngine();
                if (g_sampleEngineOn) {
                    g_sampleEngineOn = false;
                    cawaudio::engine().clearAll();
                    g_audioVoiceSig.clear();
                    closeSampleOutput();
                }
                if (g_pdTimelineMode) { pdTransport(false); g_timelineRun = false; }
                if (g_pdEngineOn || g_pdTimelineMode) {
                    g_pdTimelineEngine.stop(); g_pdPlayingClip = 0;
                    g_pdEngineOn = false; g_pdTimelineMode = false; g_pdTimelineEvents.clear();
                    g_pdResumeAfterReload = false;
                }
                logLine("[caw] The engine selection changed - DSP stopped. Press DSP to run the new set.");
                playNotice("Engine selection changed - DSP stopped. Press DSP to run the new set.", "DSP stopped");
            }
            else {
            if (!g_langSc && g_scEngineOn) stopScEngine();
            if (!g_langVst && g_vstEngineOn) stopVstEngine();   // unchecked: stop the sound, keep the plugins loaded
            if (!g_langAudio && g_sampleEngineOn) {   // unchecked: stop the sample engine like the others
                g_sampleEngineOn = false;
                cawaudio::engine().clearAll();
                g_audioVoiceSig.clear();
                closeSampleOutput();
                logLine("[caw] CAW: sample unchecked: the sample engine stopped.");
            }
            }
            g_languageChoiceMade = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (g_welcomeOpen) { ImGui::OpenPopup("Welcome to CAW###welcome_caw"); g_welcomeOpen = false; }
    if (ImGui::BeginPopupModal("Welcome to CAW###welcome_caw", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const float logoSize = S(220), bodyWidth = S(300);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        drawLogo(ImGui::GetWindowDrawList(), ImVec2(start.x + (bodyWidth - logoSize) * .5f, start.y), logoSize);
        ImGui::Dummy(ImVec2(bodyWidth, logoSize));
        const char* title = "CAW - Code Audio Workstation";
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (bodyWidth - ImGui::CalcTextSize(title).x) * .5f));
        ImGui::TextUnformatted(title);
        const char* version = "0.0.34 beta";
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (bodyWidth - ImGui::CalcTextSize(version).x) * .5f));
        ImGui::TextUnformatted(version);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (bodyWidth - S(100)) * .5f);
        if (ImGui::Button("Close##welcome", ImVec2(S(100), 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (g_aboutOpen) { ImGui::OpenPopup("About CAW###about_caw"); g_aboutOpen = false; }
    if (ImGui::BeginPopupModal("About CAW###about_caw", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        // logo on the left, name / version / author on its right
        const float aboutLogo = S(112);
        drawLogo(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), aboutLogo);
        ImGui::Dummy(ImVec2(aboutLogo, aboutLogo));
        ImGui::SameLine(0.f, S(18));
        ImGui::BeginGroup();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.f, (aboutLogo - ImGui::GetTextLineHeightWithSpacing() * 3.f) * .5f));
        ImGui::TextColored(ImVec4(0.93f, 0.50f, 0.15f, 1.f), "CAW - Code Audio Workstation");
        ImGui::TextDisabled("Version 0.0.57 beta");
        ImGui::TextDisabled("Parham Izadyar  -  parhamizadyar.net");
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::TextUnformatted("simple audio workstation written in C++, with a focus on code-based compositions and audio programming.");
        ImGui::TextUnformatted("Csound, SuperCollider and Pure Data can run at the same time in one project, with data passing between them.");
        ImGui::TextUnformatted("VSTs and audio files run and modulated by CAW’s own code, with project export to a musical score");
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(S(100), 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (g_confirmDeleteSelected) {
        ImGui::OpenPopup("Confirm track deletion");
        g_confirmDeleteSelected = false;
    }
    if (ImGui::BeginPopupModal("Confirm track deletion", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        int selectedCount = 0;
        for (const Track& t : g_proj.tracks) if (t.deleteSelected) ++selectedCount;
        ImGui::Text("Delete %d selected track(s)? Clips and automation on those tracks will be removed.", selectedCount);
        ImGui::Spacing();
        if (ImGui::Button("Delete", ImVec2(100, 0))) {
            const int draggedId = g_autoDragTrackId;
            const int selectedMidiTrack = g_midiSelectedTrackId;
            const bool removesDragged = std::any_of(g_proj.tracks.begin(), g_proj.tracks.end(),
                [draggedId](const Track& t) { return t.id == draggedId && t.deleteSelected; });
            const bool removesMidiTrack = std::any_of(g_proj.tracks.begin(), g_proj.tracks.end(),
                [selectedMidiTrack](const Track& t) { return t.id == selectedMidiTrack && t.deleteSelected; });
            g_proj.tracks.erase(std::remove_if(g_proj.tracks.begin(), g_proj.tracks.end(),
                [](const Track& t) { return t.deleteSelected; }), g_proj.tracks.end());
            pruneFolders();
            if (removesDragged) { g_autoDragTrackId = -1; g_autoDragPoint = -1; g_autoDragChannel.clear(); }
            if (removesMidiTrack) { g_midiSelectedTrackId = -1; g_midiSelectedNote = -1; g_midiDragTrackId = -1; g_midiDragNote = -1; }
            g_selTrack = g_selClip = -1;
            g_confirmDeleteSelected = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) {
            g_confirmDeleteSelected = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
#include "app.h"
void analyzeCurrentRaw() {
    // DC / infrasonic blocker on the ANALYSIS input only (the audio is untouched): analog-modeled
    // plugins put DC on their output, and the FFT window smears it across the lowest bins - a wall
    // of fake low-frequency bars that is not in the sound (user report). A one-pole blocker at
    // ~35 Hz removes it, exactly what a standard analyzer does before displaying.
    static float dcLx = 0.f, dcLy = 0.f, dcRx = 0.f, dcRy = 0.f;
    float blockedL[monitor_fft::size], blockedR[monitor_fft::size];
    for (int i = 0; i < monitor_fft::size; ++i) {
        const float l = g_rawLeft[i], r = g_rawRight[i];
        dcLy = (l - dcLx) + 0.995f * dcLy; dcLx = l; blockedL[i] = dcLy;
        dcRy = (r - dcRx) + 0.995f * dcRy; dcRx = r; blockedR[i] = dcRy;
    }
    float input[monitor_fft::size];
    for (int i = 0; i < monitor_fft::size; ++i)
        input[i] = g_fftChannel == 1 ? blockedR[i] : g_fftChannel == 2 ? (blockedL[i] + blockedR[i]) * 0.5f : blockedL[i];
    g_fftDb = monitor_fft::spectrum(input, monitor_fft::size);
}
#include "app.h"
void applyRawSamples(const float* left, const float* right) {
    const float inv = 1.f / g_rawFullScale;
    for (int i = 0; i < monitor_fft::size; ++i) {
        g_rawLeft[i] = left[i] * inv;
        g_rawRight[i] = right[i] * inv;
    }
    g_haveRaw = true;
    g_rawAge = 0.f;
    const auto work = monitor_work::select(g_showMonitor && g_viewSpectrum, g_specFreeze, g_analyzerMode, g_specStyle);
    if (!work.fft || g_specFreeze) return;
    // The analyzer pipeline runs at ~30 Hz, not per arriving frame. A standard RTA updates
    // 20-30 times a second; this cuts the FFT / band / peak work by several times with no
    // visual change (much less CPU, user request).
    static std::chrono::steady_clock::time_point last{};
    const auto now = std::chrono::steady_clock::now();
    if (last.time_since_epoch().count() != 0 && now - last < std::chrono::milliseconds(33)) return;
    last = now;
    analyzeCurrentRaw();
    if (g_analyzerMode == 0 && g_specStyle == 2) {   // the FFT line gets the same attack/release smoothing as the band view
        if (g_fftDbDisp.size() != g_fftDb.size()) g_fftDbDisp.assign(g_fftDb.size(), g_specDbFloor);
        // BOTH directions speed-limited (user request: smooth motion): a raw frame-to-frame jump
        // would read as flicker; the attack is fast but not instant.
        const float rise = g_specBetter ? 240.f : 800.f;     // dB per second
        const float fall = g_specBetter ? 45.f : 160.f;      // dB per second
        for (size_t k = 0; k < g_fftDb.size(); ++k) {
            const float v = g_fftDb[k];
            float& d = g_fftDbDisp[k];
            d = v > d ? std::min(v, d + rise * 0.033f) : std::max(v, d - fall * 0.033f);   // the pipeline is throttled to ~30 Hz
        }
    }
    if (work.thirdBands || work.columnBands || work.tonalPeaks) updateSpectrumDerived();
    if (work.history) {
        g_fftHistory.push_back(g_fftDb);
        if (g_fftHistory.size() > 120) g_fftHistory.pop_front();
    }
}
#include "app.h"
void applyMonitor(char tag, int start, const std::vector<float>& values) {
    if (start < 0) return;
    if (tag == 'B') {
        if (values.size() == (size_t)monitor_fft::size * 2)
            applyRawSamples(values.data(), values.data() + monitor_fft::size);
        return;
    }
    if (tag == 'U' || tag == 'V') {
        if (g_rawAssembler.push(tag, start, values, 1.f))
            applyRawSamples(g_rawAssembler.left, g_rawAssembler.right);
        return;
    }
    const float inv = 1.f / (float)std::max(0.0001, g_proj.cs.zdbfs);
    for (size_t i = 0; i < values.size(); ++i) {
        float v = values[i];
        if (tag == 'C') { recFeed(start + (int)i, v); continue; }   // live Rec value of a clip: used as it is
        if (!std::isfinite(v)) v = 0.f;
        v *= inv;
        const int idx = start + (int)i;
        if (tag == 'M') {
            if ((size_t)idx >= g_peakIn.size()) continue;
            g_peakIn[(size_t)idx] = v;
            if (v >= 0.99426f && (size_t)idx < g_meterClipHold.size())
                g_meterClipHold[(size_t)idx] = 1.5f;
        } else if (tag == 'S' && idx < kMeterBands) { g_bandAmp[idx] = v; g_haveBands = true; }
        else if (tag == 'L' && idx < kScopePoints) g_scopeStagingL[idx] = std::min(1.f, std::max(-1.f, v));
        else if (tag == 'R' && idx < kScopePoints) g_scopeStagingR[idx] = std::min(1.f, std::max(-1.f, v));
    }
    if (tag == 'R' && start + (int)values.size() >= kScopePoints) {
        std::copy(g_scopeStagingL, g_scopeStagingL + kScopePoints, g_scopeL);
        std::copy(g_scopeStagingR, g_scopeStagingR + kScopePoints, g_scopeR);
        g_scopeHasFrame = true;
    }
    g_monAge = 0.f;
    g_monSeen = true;
}
#include "app.h"
bool handleMonitorLine(const std::string& l) {
    size_t at = std::string::npos;
    for (const char* tagText : {"CAWM ", "CAWS ", "CAWL ", "CAWR ", "CAWC ", "CAWU ", "CAWV "}) {
        const size_t f = l.find(tagText);
        if (f != std::string::npos) { at = f; break; }
    }
    if (at == std::string::npos) return false;
    MonFrame fr;
    fr.tag = l[at + 3];
    if (fr.tag == 'U' || fr.tag == 'V') {
        if (!parseRawMonitorValues(l.data() + at + 5, l.data() + l.size(), fr.start, fr.values)) {
            // Queue an invalid chunk so the assembler discards the incomplete frame.
            fr.start = 0;
            fr.values.clear();
        }
    } else {
        std::istringstream in(l.substr(at + 5));
        if (!(in >> fr.start)) return true;
        float v = 0.f;
        while (in >> v) fr.values.push_back(v);
    }
    const auto due = std::chrono::steady_clock::now() + std::chrono::microseconds((long long)(engineOutputLatency() * 1e6));
    g_monHeld.emplace_back(due, std::move(fr));
    if (g_monHeld.size() > 100000) g_monHeld.clear();
    return true;
}
#include "app.h"
void pollMonitor() {
    if (g_monitorSocket != INVALID_SOCKET) {
        unsigned char data[65536];
        for (int n = 0; n < 256; ++n) {
            sockaddr_in from{};
            SockLen fromLen = sizeof(from);
            const int got = (int)recvfrom(g_monitorSocket, reinterpret_cast<char*>(data), sizeof(data), 0,
                                          reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (got == SOCKET_ERROR) break;
            if (from.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) continue;
            monitor_osc::Packet packet;
            if (!monitor_osc::decode(data, (size_t)got, packet)) continue;
            g_sectionSeen = true;
            bool& have = packet.kind == 'B' ? g_haveOscRawSeq : g_haveOscMeterSeq;
            uint32_t& last = packet.kind == 'B' ? g_oscRawSeq : g_oscMeterSeq;
            if (have && packet.sequence != last && !monitor_osc::newer(packet.sequence, last)) continue;
            if (have && packet.kind == 'B' && packet.sequence == last) continue;
            have = true; last = packet.sequence;
            MonFrame fr;
            fr.tag = packet.kind; fr.start = packet.start; fr.values = std::move(packet.values);
            const auto due = std::chrono::steady_clock::now() + std::chrono::microseconds((long long)(engineOutputLatency() * 1e6));
            g_monHeld.emplace_back(due, std::move(fr));
        }
    }
    const auto now = std::chrono::steady_clock::now();
    MonFrame newestRaw;
    bool haveNewestRaw = false;
    while (!g_monHeld.empty() && g_monHeld.front().first <= now) {
        MonFrame& frame = g_monHeld.front().second;
        if (frame.tag == 'B') { newestRaw = std::move(frame); haveNewestRaw = true; }
        else applyMonitor(frame.tag, frame.start, frame.values);
        g_monHeld.pop_front();
    }
    // If the UI paused, don't calculate FFTs for stale snapshots.
    if (haveNewestRaw) applyMonitor(newestRaw.tag, newestRaw.start, newestRaw.values);
}
#include "app.h"
void drawExportOptions(CsoundSettings& s) {
    s.renderFormat = std::min(4, std::max(0, s.renderFormat));
    // Render mode: offline (faster than real time) or real-time capture - global for every engine
    // (LKD freezes AND whole-project exports). Offline renders through each engine's own offline
    // pipeline; real-time plays the transport once and captures the final master mix.
    ImGui::SetNextItemWidth(S(180));
    if (caw_ui::beginCombo("Render mode", s.renderMode == 0 ? "Offline (faster than real time)" : "Real-time capture")) {
        if (ImGui::Selectable("Offline (faster than real time)", s.renderMode == 0)) s.renderMode = 0;
        if (ImGui::Selectable("Real-time capture", s.renderMode == 1)) s.renderMode = 1;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) helpTip(s.renderMode == 0
        ? "Offline: every engine renders through its own offline pipeline (Csound host, PD C++ host, SC NRT, sample engine) at full CPU speed. SuperCollider tracks need the NRT tools."
        : "Real-time: the transport plays once from the start and the final master mix (every engine live) is captured - works for all engines, but takes as long as the song.");
    const int kind = s.renderFormat < 3 ? 0 : s.renderFormat == 3 ? 1 : 2;
    const char* formats[] = {"WAV", "FLAC", "MP3"};
    ImGui::SetNextItemWidth(S(180));
    if (caw_ui::beginCombo("Format", formats[kind])) {
        for (int i = 0; i < 3; ++i) if (ImGui::Selectable(formats[i], i == kind)) {
            s.renderFormat = i == 0 ? 1 : i == 1 ? 3 : 4;
            std::filesystem::path p = s.renderFile.empty() ? "render.wav" : s.renderFile;
            p.replace_extension(renderExtension(s.renderFormat));
            s.renderFile = p.string();
        }
        ImGui::EndCombo();
    }
    if (s.renderFormat < 3) {
        const char* bits[] = {"16-bit PCM", "24-bit PCM", "32-bit float"};
        ImGui::SetNextItemWidth(S(180));
        if (caw_ui::beginCombo("Bit depth", bits[s.renderFormat])) {
            for (int i = 0; i < 3; ++i) if (ImGui::Selectable(bits[i], i == s.renderFormat)) s.renderFormat = i;
            ImGui::EndCombo();
        }
    } else if (s.renderFormat == 3) {
        ImGui::SetNextItemWidth(S(180));
        if (caw_ui::beginCombo("Bit depth", s.exportFlacBits == 16 ? "16-bit lossless" : "24-bit lossless")) {
            if (ImGui::Selectable("16-bit lossless", s.exportFlacBits == 16)) s.exportFlacBits = 16;
            if (ImGui::Selectable("24-bit lossless", s.exportFlacBits == 24)) s.exportFlacBits = 24;
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) helpTip("FLAC is lossless: its bitrate varies with the audio. Bit depth sets its precision.");
    } else {
        static const int rates[] = {8,16,24,32,40,48,56,64,80,96,112,128,144,160,192,224,256,320};
        if (cawMp3RateSupported(s.sr) && !cawMp3BitrateSupported(s.sr, s.exportMp3Kbps)) {
            int best = 0, delta = 100000;
            for (int rate : rates) if (cawMp3BitrateSupported(s.sr, rate) && std::abs(rate - s.exportMp3Kbps) < delta) {
                best = rate; delta = std::abs(rate - s.exportMp3Kbps);
            }
            if (best) s.exportMp3Kbps = best;
        }
        const std::string current = std::to_string(s.exportMp3Kbps) + " kbps";
        ImGui::SetNextItemWidth(S(180));
        if (caw_ui::beginCombo("Bitrate", current.c_str())) {
            for (int rate : rates) if (cawMp3BitrateSupported(s.sr, rate)) {
                const std::string label = std::to_string(rate) + " kbps";
                if (ImGui::Selectable(label.c_str(), s.exportMp3Kbps == rate)) s.exportMp3Kbps = rate;
            }
            ImGui::EndCombo();
        }
    }
    // EXPORT SOURCE: the master mixdown (as virtual) or the whole virtual bus (as real routing)
    ImGui::SetNextItemWidth(S(180));
    if (caw_ui::beginCombo("Source", s.exportSource == 0 ? "as virtual (master mixdown)" : "as real routing (virtual bus)")) {
        if (ImGui::Selectable("as virtual (master mixdown)", s.exportSource == 0)) s.exportSource = 0;
        if (ImGui::Selectable("as real routing (virtual bus)", s.exportSource == 1)) s.exportSource = 1;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) helpTip("as virtual: the export is the master mixdown (the Channels combo below decides its fold).\nas real routing: the export is the virtual soundcard bus - the whole project at the audio settings width N, every track at its routed positions (out<n> lines, Out source folds), like the live master but not folded to stereo.\nOffline export only; the real-time capture always captures the stereo master.");
    // CONVERT: when checked, the rendered channels fold to mono / stereo / quadro
    ImGui::Checkbox("Convert", &s.exportConvertOn);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(S(120));
    if (caw_ui::beginCombo("##conv_to", s.exportConvert == 1 ? "Mono" : s.exportConvert == 2 ? "Stereo" : "Quadro")) {
        if (ImGui::Selectable("Mono", s.exportConvert == 1)) s.exportConvert = 1;
        if (ImGui::Selectable("Stereo", s.exportConvert == 2)) s.exportConvert = 2;
        if (ImGui::Selectable("Quadro", s.exportConvert == 4)) s.exportConvert = 4;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) helpTip("When checked, the rendered channels fold to the chosen width (channel k -> k mod M summed, the virtual soundcard rule): Mono / Stereo / Quadro. Off = the source width passes through.");
    // ONE FILE vs SEPARATED
    ImGui::SetNextItemWidth(S(180));
    if (caw_ui::beginCombo("Files", s.exportSplit ? "Each channel separated" : "One file (all channels)")) {
        if (ImGui::Selectable("One file (all channels)", !s.exportSplit)) s.exportSplit = false;
        if (ImGui::Selectable("Each channel separated", s.exportSplit)) s.exportSplit = true;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) helpTip("One file: every channel in one file.\nEach channel separated: the export writes one mono file per channel, named <file>_1, <file>_2 ... (WAV formats).");
    const int channelChoice = s.exportChannels == 1 ? 0 : s.exportChannels == 2 ? 1 : s.exportChannels == 4 ? 2 : 3;
    const char* channels[] = {"Mono", "Stereo", "Quadro", "Other"};
    ImGui::SetNextItemWidth(S(180));
    if (caw_ui::beginCombo("Channels", channels[channelChoice])) {
        for (int i = 0; i < 4; ++i) if (ImGui::Selectable(channels[i], i == channelChoice))
            s.exportChannels = i == 0 ? 1 : i == 1 ? 2 : i == 2 ? 4 : 6;
        ImGui::EndCombo();
    }
    if (channelChoice == 3) {
        ImGui::SetNextItemWidth(S(100));
        if (ImGui::InputInt("Channel count", &s.exportChannels, 0, 0))
            s.exportChannels = std::min(64, std::max(1, s.exportChannels));
    }
    if (ImGui::IsItemHovered()) helpTip("Mono/stereo downmix the project; higher counts preserve channel order and add silence for missing channels.");
    if (s.renderFormat == 4 && s.exportChannels > 2) ImGui::TextDisabled("MP3 supports mono or stereo.");
    if (s.renderFormat == 3 && s.exportChannels > 8) ImGui::TextDisabled("FLAC supports up to 8 channels.");
}
#include "app.h"
void drawAudioExport() {
    if (!g_audioExportOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(560), S(410)), ImGuiCond_FirstUseEver);
    winMaxPrepareT("Audio export");
    if (ImGui::Begin("Audio export", &g_audioExportOpen, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Audio export");
        CsoundSettings& s = g_proj.cs;
        ImGui::TextUnformatted("Output file");
        ImGui::SetNextItemWidth(-S(105));
        inputStr("##export_file", s.renderFile, 0);
        ImGui::SameLine();
        if (ImGui::Button("Browse...")) {
            const std::string ext = renderExtension(s.renderFormat) + 1;
            const std::string chosen = plat::chooseFile(true, "Choose audio export file", "Audio file", {ext}, renderFilePath().string());
            if (!chosen.empty()) {
                std::filesystem::path path(chosen);
                path.replace_extension(renderExtension(s.renderFormat));
                s.renderFile = path.string();
            }
        }
        ImGui::PushID("audio_export_options");
        drawExportOptions(s);
        ImGui::PopID();
        ImGui::SetNextItemWidth(S(120));
        if (ImGui::InputDouble("Tail (seconds)", &s.tail, .5, 2, "%.1f"))
            s.tail = std::min(60.0, std::max(0.0, s.tail));
        ImGui::SetNextItemWidth(S(120));
        double expStart = s.exportStart;
        if (ImGui::InputDouble("Start (seconds)", &expStart, 0, 0, "%.2f")) s.exportStart = std::max(0.0, expStart);
        if (ImGui::IsItemHovered()) helpTip("The export begins here. 0 = the project start.");
        ImGui::SetNextItemWidth(S(120));
        double expEnd = s.exportEnd;
        if (ImGui::InputDouble("End (seconds)", &expEnd, 0, 0, "%.2f")) s.exportEnd = std::max(0.0, expEnd);
        if (ImGui::IsItemHovered()) helpTip("The export stops here. 0 = the project end (automatic).\nA value greater than 0 renders exactly that range - useful when the project runs long past the last clip.");
        ImGui::TextDisabled("Destination: %s", renderFilePath().string().c_str());
        if (!g_exportError.empty()) ImGui::TextColored(ImVec4(.98f, .43f, .34f, 1.f), "%s", g_exportError.c_str());
        if (g_renderActive) {
            if (ImGui::Button("Cancel export")) cancelRender();
        } else if (ImGui::Button("Export audio")) startRender();
    }
    ImGui::End();
}
#include "app.h"
void playNotice(const std::string& text, const std::string& shortText )
{
    logLine("[caw] " + text);
    g_playNotice = shortText.empty() ? text : shortText; g_playNoticeT = 10.0;
}
#include "app.h"
void logCsoundLine(const std::string& raw) {
    // Live-code results: the line numbers of a runtime-compiled snippet are not the CSD's line
    // numbers, so they must not be mapped onto clips / editor markers.
    if (raw.rfind("[caw] live code", 0) == 0) { logLine(raw); return; }
    static const std::regex pdClipError(R"re(PD clip\s+(\d+):\s*(.*))re");
    std::smatch pdMatch;
    if (std::regex_search(raw, pdMatch, pdClipError)) {
        logPdClipMessage(std::atoi(pdMatch[1].str().c_str()), pdMatch[2].str());
        return;
    }
    std::string text, name;
    int src = 0;
    const bool mapped = resolveOrcLine(raw, text, name, src);
    LogLine l = classifyLog(mapped ? text : raw);
    const bool errLine = l.level == kLogError;
    if (mapped && g_errCtx.left > 0) l.level = kLogError;
    const std::string mark = errLine ? raw : g_errCtx.text;
    if (errLine) { g_errCtx.left = 6; g_errCtx.text = raw; }
    else if (g_errCtx.left > 0) --g_errCtx.left;
    if (l.level == kLogError) {
        if (mapped) fillLoc(l, name, src, mark);
        else if (!l.clip.empty()) fillLoc(l, l.clip, 0, raw);
    }
    pushLog(std::move(l));
}
#include "app.h"
std::string clipLineMessage(const std::string& l) {
    std::string text, name;
    int src = 0;
    return resolveOrcLine(l, text, name, src) ? text : l;
}
#include "app.h"
void drawMarkItem(ImDrawList* dl, int trackIdx, const Track& track, const TrackMark& mk, float x0, float x1, float top, float bot, uint32_t rgb) {
    const ImU32 line = trackColor(trackIdx, 235, rgb), soft = trackColor(trackIdx, 80, rgb);
    const float rowH = bot - top;
    const float scale = (float)std::min(400, std::max(40, mk.size)) / 100.f;
    // on the timeline a shape or box is at most as big as its row; the score shows the full size
    const float h = std::min(rowH, rowH * scale);
    const float sTop = top + (rowH - h) * 0.5f, sBot = sTop + h;
    ImFont* font = g_markUiFont ? g_markUiFont : ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * (mk.font > 0 ? (float)mk.font / 9.f : 1.f);
    auto centered = [&](float cx, float cy, const char* t) {
        const ImVec2 sz = font->CalcTextSizeA(fs, FLT_MAX, 0.f, t);
        dl->AddText(font, fs, ImVec2(cx - sz.x * 0.5f, cy - sz.y * 0.5f), IM_COL32(240, 241, 245, 255), t);
    };
    if (track.kind == 2) {   // graph track: graphic-score shapes only
        const float tw = mk.text.empty() ? 0.f : font->CalcTextSizeA(fs, FLT_MAX, 0.f, mk.text.c_str()).x + S(8);
        const float textX = (float)markgfx::shapeRight(mk.shape, x0, sTop, x1, sBot, mk.ratio / 100.0) + S(4);
        dl->PushClipRect(ImVec2(x0, std::min(top, sTop)), ImVec2(std::max(std::max(x1, x0 + h) + S(2), textX + tw), std::max(bot, sBot)), true);
        dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, bot), trackColor(trackIdx, 26, rgb), S(3));   // always shown on the timeline: light background + thin border
        dl->AddRect(ImVec2(x0, top), ImVec2(x1, bot), trackColor(trackIdx, 110, rgb), S(3), 0, S(1.f));
        drawShapePrims(dl, mk.shape, x0, sTop, x1, sBot, line, soft, mk.ratio / 100.0);
        if (!mk.text.empty()) dl->AddText(font, fs, ImVec2(textX, (top + bot) * 0.5f - fs * 0.5f), IM_COL32(235, 236, 240, 255), mk.text.c_str());
        dl->PopClipRect();
        return;
    }
    const std::string label = mk.text;
    if (mk.type == 1) {   // letter box
        const float w = std::max(h, font->CalcTextSizeA(fs, FLT_MAX, 0.f, label.c_str()).x + S(12));
        dl->AddRectFilled(ImVec2(x0, sTop), ImVec2(x0 + w, sBot), soft, S(2));
        dl->AddRect(ImVec2(x0, sTop), ImVec2(x0 + w, sBot), line, S(2), 0, S(1.8f));
        centered(x0 + w * 0.5f, (sTop + sBot) * 0.5f, label.c_str());
    } else if (mk.type == 2) {   // cue
        const float cx = x0 + h * 0.5f, cy = (sTop + sBot) * 0.5f;
        if (mk.shape == 0) { dl->AddCircleFilled(ImVec2(cx, cy), h * 0.5f, soft); dl->AddCircle(ImVec2(cx, cy), h * 0.5f, line, 0, S(1.8f)); }
        else if (mk.shape == 1) { dl->AddRectFilled(ImVec2(x0, sTop), ImVec2(x0 + h, sBot), soft, S(2)); dl->AddRect(ImVec2(x0, sTop), ImVec2(x0 + h, sBot), line, S(2), 0, S(1.8f)); }
        else if (mk.shape == 2) {
            const ImVec2 d[4] = { ImVec2(x0, cy), ImVec2(cx, sTop), ImVec2(x0 + h, cy), ImVec2(cx, sBot) };
            dl->AddConvexPolyFilled(d, 4, soft); dl->AddPolyline(d, 4, line, ImDrawFlags_Closed, S(1.8f));
        } else if (mk.shape == 4) {   // [ Q ]
            const float t = std::min(S(5), h * 0.3f), xl = x0 + S(1), xr = x0 + h - S(1);
            const ImVec2 lb[4] = { ImVec2(xl + t, sTop), ImVec2(xl, sTop), ImVec2(xl, sBot), ImVec2(xl + t, sBot) };
            const ImVec2 rb[4] = { ImVec2(xr - t, sTop), ImVec2(xr, sTop), ImVec2(xr, sBot), ImVec2(xr - t, sBot) };
            dl->AddPolyline(lb, 4, line, 0, S(1.8f)); dl->AddPolyline(rb, 4, line, 0, S(1.8f));
        } else dl->AddLine(ImVec2(x0 + S(2), sBot - S(1)), ImVec2(x0 + h - S(2), sBot - S(1)), line, S(2));
        centered(cx, cy - (mk.shape == 3 ? S(1) : 0.f), "Q");
        if (!label.empty()) dl->AddText(font, fs, ImVec2(x0 + h + S(5), cy - fs * 0.5f), IM_COL32(235, 236, 240, 255), label.c_str());
    } else if (mk.type == 4) {   // span bracket: horizontal line, 90 degree ends, comment centred above (ends down) or below (ends up)
        const float tk = std::min(rowH * 0.35f, S(7.f) * scale), up = mk.shape == 1 ? 1.f : 0.f;
        const float yl = up > 0.5f ? top + tk + S(1) : bot - tk - S(1), ye = up > 0.5f ? top + S(1) : bot - S(1);
        const float xe = std::max(x1, x0 + S(24));
        const ImVec2 br[4] = { ImVec2(x0, ye), ImVec2(x0, yl), ImVec2(xe, yl), ImVec2(xe, ye) };
        dl->AddPolyline(br, 4, line, 0, S(1.8f));
        if (!label.empty()) {
            const ImVec2 sz = font->CalcTextSizeA(fs, FLT_MAX, 0.f, label.c_str());
            dl->AddText(font, fs, ImVec2((x0 + xe) * 0.5f - sz.x * 0.5f, up > 0.5f ? yl + S(2) : yl - sz.y - S(2)), IM_COL32(235, 236, 240, 255), label.c_str());
        }
    } else if (mk.type == 3) {   // code, coding-style font, colors of the chosen language
        dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, bot), IM_COL32(24, 25, 30, 255), S(3));
        dl->AddRect(ImVec2(x0, top), ImVec2(x1, bot), line, S(3), 0, S(1.2f));
        ImFont* mono = g_markCodeFont ? g_markCodeFont : (g_codeFonts[0] ? g_codeFonts[0] : font);
        const float cfs = fs * 0.85f;
        dl->PushClipRect(ImVec2(x0 + S(3), top), ImVec2(x1 - S(2), bot), true);
        float y = top + S(2);
        std::istringstream lines(label);
        std::string ln;
        while (std::getline(lines, ln) && y + cfs <= bot + 1.f) {
            float x = x0 + S(6);
            for (const markgfx::Tok& tk : markgfx::highlightLine(ln, mk.lang)) {
                dl->AddText(mono, cfs, ImVec2(x, y), codeTokColor(tk.kind), tk.text.c_str());
                x += mono->CalcTextSizeA(cfs, FLT_MAX, 0.f, tk.text.c_str()).x;
            }
            y += cfs + S(1);
        }
        dl->PopClipRect();
    } else {   // comment
        dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, bot), soft, S(3));
        dl->AddRect(ImVec2(x0, top), ImVec2(x1, bot), line, S(3), 0, S(1.5f));
        dl->AddRectFilled(ImVec2(x0, top), ImVec2(x0 + S(4), bot), trackColor(trackIdx, 255, rgb), S(2));
        dl->PushClipRect(ImVec2(x0 + S(6), top), ImVec2(x1 - S(2), bot), true);
        dl->AddText(font, fs, ImVec2(x0 + S(8), top + S(3)), IM_COL32(235, 236, 240, 255), label.c_str(), nullptr, std::max(S(20), x1 - x0 - S(12)));
        dl->PopClipRect();
    }
}
#include "app.h"
void drawConsolePanel(ImDrawList* dl, const PRect& r, ImU32 panel, ImU32 frame, ImU32 label) {
    int errCount = 0;
    for (const LogLine& l : g_log) if (l.level == kLogError) ++errCount;
    dl->AddRectFilled(r.a, r.b, panel, S(4));
    dl->AddRect(r.a, r.b, frame, S(4));
    dl->AddText(ImVec2(r.a.x + S(6), r.a.y + S(3)), label, "CONSOLE");

    if (r.b.x - r.a.x > S(430)) {   // Problems: only the errors, each with its clip, line and timeline time (click the red tag to jump there)
        ImGui::SetCursorScreenPos(ImVec2(r.b.x - S(330), r.a.y + S(1)));
        if (errCount > 0) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.38f, 1.f));
        // Pre-click snapshot: the pop must match the push on the click frame (post-click pops corrupted the style).
        const bool problemsOn = g_logProblems;
        if (problemsOn) pushBtnOn(ImVec4(0.55f, 0.22f, 0.18f, 1.f));
        if (ImGui::SmallButton((std::string("Problems ") + std::to_string(errCount) + "##logproblems").c_str())) g_logProblems = !g_logProblems;
        if (problemsOn) ImGui::PopStyleColor(3);
        if (errCount > 0) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) helpTip("Show only the errors. Every error tells the clip, the line of its code and where the clip starts on the timeline. Click the tag to open the clip at that line.");
    }
    ImGui::SetCursorScreenPos(ImVec2(r.b.x - S(196), r.a.y + S(1)));
    if (ImGui::SmallButton("Filter")) ImGui::OpenPopup("##consolefilter");
    if (ImGui::IsItemHovered()) helpTip("How much the console tells, and from which language or clip");
    ImGui::SameLine();
    // Pre-click snapshot: the pop must match the push on the click frame (post-click pops corrupted the style).
    const bool logAutoOn = g_logAuto;
    if (logAutoOn) pushBtnOn(ImVec4(0.93f, 0.50f, 0.15f, 0.85f));
    if (ImGui::SmallButton("Auto")) g_logAuto = !g_logAuto;
    if (logAutoOn) ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered()) helpTip("Auto-scroll: the console follows the newest line");
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) {
        g_log.clear();
        g_logSel.clear();
        g_scErrorLogIndex = -1;
    }
    if (ImGui::BeginPopup("##consolefilter")) {
        ImGui::TextDisabled("Detail");
        ImGui::RadioButton("Important: errors, warnings, what runs", &g_logDetail, kLogImportant);
        ImGui::RadioButton("Messages: + everything the app says", &g_logDetail, kLogMessage);
        ImGui::RadioButton("Everything: + raw output of Csound", &g_logDetail, kLogDetail);
        ImGui::MenuItem("Problems only (errors with clip, line and time)", nullptr, &g_logProblems);
        ImGui::Separator();
        ImGui::TextDisabled("Clip");
        ImGui::SetNextItemWidth(S(200));
        if (caw_ui::beginCombo("##logclip", g_logClip.empty() ? "All clips" : g_logClip.c_str())) {
            if (ImGui::Selectable("All clips", g_logClip.empty())) g_logClip.clear();
            for (const Track& t : g_proj.tracks)
                for (const Clip& c : t.clips)
                    if (ImGui::Selectable(c.name.c_str(), g_logClip == c.name)) g_logClip = c.name;
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(S(200));
        ImGui::InputTextWithHint("##logsearch", "search text", g_logSearch, sizeof g_logSearch);
        ImGui::EndPopup();
    }

    ImGui::SetCursorScreenPos(ImVec2(r.a.x + S(6), r.a.y + S(24)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.05f, 0.05f, 0.06f, 1.f));
    ImGui::BeginChild("##consolelog", ImVec2(r.b.x - r.a.x - S(12), r.b.y - r.a.y - S(30)), false,
                      ImGuiWindowFlags_HorizontalScrollbar);
    std::string needle = g_logSearch;
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    for (size_t li = 0; li < g_log.size(); ++li) {
        const LogLine& l = g_log[li];
        if (l.level < g_logDetail || (!g_logClip.empty() && l.clip != g_logClip)) continue;
        if (g_logProblems && l.level != kLogError) continue;
        if (!needle.empty()) {
            std::string low = l.text;
            std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (low.find(needle) == std::string::npos) continue;
        }
        ImVec4 col(0.80f, 0.80f, 0.83f, 1.f);
        if (l.level == kLogError) col = ImVec4(0.95f, 0.40f, 0.35f, 1.f);
        else if (l.text.find("arning") != std::string::npos || l.text.find("WARNING") != std::string::npos) col = ImVec4(0.95f, 0.80f, 0.35f, 1.f);
        else if (l.level >= kLogMessage) col = ImVec4(0.55f, 0.78f, 0.95f, 1.f);
        if (!l.clip.empty()) { ImGui::TextDisabled("%s", l.clip.c_str()); ImGui::SameLine(0, S(6)); }
        if (l.clipId >= 0 && l.level >= kLogImportant) {   // clip-linked error/warning, line when known, and timeline time
            ImGui::PushID((int)li);
            const bool isError = l.level == kLogError;
            ImGui::PushStyleColor(ImGuiCol_Button, isError ? ImVec4(0.55f, 0.22f, 0.12f, 0.55f) : ImVec4(0.50f, 0.38f, 0.10f, 0.50f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, isError ? ImVec4(0.75f, 0.30f, 0.15f, 0.85f) : ImVec4(0.72f, 0.52f, 0.12f, 0.82f));
            if (l.line > 0) {
                const std::string chip = "line " + std::string(l.lineApprox ? "~" : "") + std::to_string(l.line);
                if (ImGui::SmallButton(chip.c_str())) gotoClipLine(l.clipId, l.line);
                if (ImGui::IsItemHovered()) {
                    std::string tip = "Open clip " + l.clip;
                    tip += l.lineApprox
                        ? " at likely line " + std::to_string(l.line) + " (inferred from the engine error)"
                        : " at line " + std::to_string(l.line);
                    tip += " and show it on the timeline.";
                    if (!l.times.empty()) { tip += "\nThe clip starts at:"; for (size_t k = 0; k < l.times.size() && k < 8; ++k) tip += "\n  " + timeText(l.times[k]); }
                    if (l.playhead >= 0.0) tip += "\nPlayhead when this came: " + timeText(l.playhead);
                    helpTip("%s", tip.c_str());
                }
            } else if (!l.lineCandidates.empty()) {
                for (size_t candidateIndex = 0; candidateIndex < l.lineCandidates.size(); ++candidateIndex) {
                    const int candidate = l.lineCandidates[candidateIndex];
                    if (candidateIndex) ImGui::SameLine(0, S(3));
                    ImGui::PushID(candidate);
                    const std::string chip = "line ~" + std::to_string(candidate) + "?";
                    if (ImGui::SmallButton(chip.c_str())) gotoClipLine(l.clipId, candidate);
                    if (ImGui::IsItemHovered())
                        helpTip("Possible location only: Pure Data did not name the failing object. Open %s at line %d to inspect it.",
                                l.clip.c_str(), candidate);
                    ImGui::PopID();
                }
                ImGui::SameLine(0, S(6));
                ImGui::TextDisabled("possible");
            } else {
                if (ImGui::SmallButton("clip")) gotoClipLine(l.clipId, 0);
            }
            if (!l.times.empty()) {
                ImGui::SameLine(0, S(6));
                ImGui::TextDisabled("@ %s%s", timeText(l.times.front()).c_str(),
                    l.times.size() > 1 ? (" +" + std::to_string(l.times.size() - 1)).c_str() : "");
            }
            ImGui::PopStyleColor(2);
            ImGui::PopID();
            ImGui::SameLine(0, S(6));
        }
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(l.text.c_str());
        ImGui::PopStyleColor();
        // click a line to select it (Shift / Ctrl add more); Ctrl+C copies the selection
        ImGui::PushID((int)li + 900000);
        const ImVec2 la = ImGui::GetItemRectMin(), lb = ImGui::GetItemRectMax();
        const bool sel = g_logSel.count(li) > 0;
        if (sel) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(r.a.x, la.y), ImVec2(r.b.x, lb.y), IM_COL32(80, 120, 200, 70));
        if (ImGui::IsItemClicked(0) || (ImGui::IsMouseHoveringRect(ImVec2(r.a.x, la.y), ImVec2(r.b.x, lb.y)) && ImGui::IsMouseClicked(0) && ImGui::IsWindowHovered())) {
            const ImGuiIO& io = ImGui::GetIO();
            if (io.KeyShift && g_logAnchor < g_log.size()) { for (size_t k = std::min(g_logAnchor, li); k <= std::max(g_logAnchor, li); ++k) g_logSel.insert(k); }
            else if (io.KeyCtrl) { if (sel) g_logSel.erase(li); else g_logSel.insert(li); g_logAnchor = li; }
            else { g_logSel.clear(); g_logSel.insert(li); g_logAnchor = li; }
        }
        ImGui::PopID();
    }
    {   // copy / export
        const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        if (hovered && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) consoleCopy(false);
        if (hovered && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) { g_logSel.clear(); for (size_t k = 0; k < g_log.size(); ++k) g_logSel.insert(k); }
        if (hovered && ImGui::IsMouseClicked(1)) ImGui::OpenPopup("##console_ctx");
        if (ImGui::BeginPopup("##console_ctx")) {
            if (ImGui::MenuItem("Copy selected lines", "Ctrl+C", false, !g_logSel.empty())) consoleCopy(false);
            if (ImGui::MenuItem("Copy all shown")) consoleCopy(true);
            if (ImGui::MenuItem("Select all", "Ctrl+A")) { g_logSel.clear(); for (size_t k = 0; k < g_log.size(); ++k) g_logSel.insert(k); }
            ImGui::Separator();
            if (ImGui::MenuItem("Export as text file...")) g_consoleExportOpen = true;
            ImGui::EndPopup();
        }
    }
    if (g_logAuto && g_logDirty) ImGui::SetScrollHereY(1.0f);
    g_logDirty = false;
    ImGui::EndChild();
    ImGui::PopStyleColor();
}
#include "app.h"
void drawMeterPanel(float dt, float width, float belowH) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.07f, 0.08f, 1.f));
    ImGui::BeginChild("meterpanel", ImVec2(width, -belowH), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 org = ImGui::GetCursorScreenPos();
    const ImVec2 av = ImGui::GetContentRegionAvail();
    const int masterN = g_liveCsound ? g_engineMaster : masterChannels(g_proj.cs);
    const ImU32 panel = IM_COL32(14, 14, 16, 255), frame = IM_COL32(40, 40, 46, 255), label = IM_COL32(130, 130, 140, 255);

    if ((int)g_dispDb.size() != masterN) {
        g_dispDb.assign((size_t)masterN, -90.f);
        g_holdDb.assign((size_t)masterN, -90.f);
        g_holdT.assign((size_t)masterN, 0.f);
    }
    for (int ch = 0; ch < masterN; ++ch) {
        const float pk = (g_monAge < 0.5f && (size_t)ch < g_peakIn.size()) ? g_peakIn[(size_t)ch] : 0.f;
        const float d = 20.f * std::log10(std::max(pk, 1e-5f));
        g_dispDb[(size_t)ch] = std::max(d, g_dispDb[(size_t)ch] - 36.f * dt);
        if (d >= g_holdDb[(size_t)ch]) { g_holdDb[(size_t)ch] = d; g_holdT[(size_t)ch] = 1.5f; }
        else {
            g_holdT[(size_t)ch] -= dt;
            if (g_holdT[(size_t)ch] <= 0.f) g_holdDb[(size_t)ch] = std::max(d, g_holdDb[(size_t)ch] - 20.f * dt);
        }
    }

    {   // drag the left edge to resize the panel, double-click = automatic width again
        ImGui::SetCursorScreenPos(org);
        ImGui::InvisibleButton("##meter_resize", ImVec2(S(6), av.y));
        const bool active = ImGui::IsItemActive();
        if (ImGui::IsItemHovered() || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) g_meterW = 0.f;
        if (ImGui::IsItemActivated() && g_meterW <= 0.f) g_meterW = width / g_ui;
        if (active) g_meterW = std::min(700.f, std::max(120.f, g_meterW - ImGui::GetIO().MouseDelta.x / g_ui));
        if (active || ImGui::IsItemHovered()) dl->AddLine(ImVec2(org.x + S(2), org.y + S(6)), ImVec2(org.x + S(2), org.y + av.y - S(6)), active ? patchmap::liveCol() : IM_COL32(150, 150, 160, 255), S(2));
    }
    const ImVec2 mA(org.x + S(8), org.y + S(8)), mB(org.x + av.x - S(4), org.y + av.y - S(8));
    dl->AddRectFilled(mA, mB, panel, S(4));
    dl->AddRect(mA, mB, frame, S(4));
    const float fh = ImGui::GetTextLineHeight();
    const float gap = S(masterN > 8 ? 2.f : 8.f);
    const float bx0 = mA.x + S(34);
    const float availBars = std::max(S(8), (mB.x - mA.x) - S(34) - S(8));
    const float barW = std::max(S(2), std::min(S(20), (availBars - gap * (float)(masterN - 1)) / (float)masterN));
    const float barGroupW = barW * masterN + gap * std::max(0, masterN - 1);
    const float gainBoxW = std::min(std::max(S(42), barW * std::min(masterN, 2) + (masterN > 1 ? gap : 0.f)),
                                    std::max(S(42), mB.x - bx0));
    const bool legacyOutput = g_playing && !g_useCsoundApi;
    if (legacyOutput) ImGui::BeginDisabled();
    const float dbValue = g_proj.cs.masterGain <= 0.f ? -80.f : 20.f * std::log10(g_proj.cs.masterGain);
    int db = std::max(-80, (int)std::lround(dbValue));
    ImGui::SetCursorScreenPos(ImVec2(bx0 + (barGroupW - gainBoxW) * .5f, mA.y + S(6)));
    if (dbIntBox("##master_gain_db", db, -80, kMaxVolumeDb, gainBoxW, "")) {   // whole dB text box: double-click, then type
        g_proj.cs.masterGain = db <= -80 ? 0.f : std::pow(10.f, db / 20.f);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        helpTip(legacyOutput ? "Master gain requires CAW host audio. Restart with the Csound API." : "Master gain in whole dB: double-click, then type (-80 = silence, 0 is unity, no upper limit).");
    if (legacyOutput) ImGui::EndDisabled();
    ImGui::SameLine(0, S(3));
    ImGui::TextDisabled("dB");
    const float barTop = mA.y + S(12) + ImGui::GetFrameHeight(), barBot = mB.y - (fh + S(34));   // the peak numbers row, then the FX button (no L / R labels)
    auto dbY = [&](float d) {
        const float f = std::min(1.f, std::max(0.f, (d + 60.f) / 60.f));
        return barBot - std::pow(f, 1.8f) * std::max(0.f, barBot - barTop - S(12.f));
    };
    const bool roomForNumbers = barW + gap >= S(26);
    for (int ch = 0; ch < masterN; ++ch) {
        const float x0 = bx0 + ch * (barW + gap), x1 = x0 + barW;
        const bool clipped = (size_t)ch < g_meterClipHold.size() && g_meterClipHold[(size_t)ch] > 0.f;
        drawLedMeter(dl, x0, x1, barTop, barBot, g_dispDb[(size_t)ch], clipped, false, true);
        if (roomForNumbers) {
            char buf[16];
            if (g_holdDb[(size_t)ch] < -90.f) std::snprintf(buf, sizeof buf, "-inf");
            else std::snprintf(buf, sizeof buf, "%.1f", g_holdDb[(size_t)ch]);
            dl->AddText(ImVec2(x0, barBot + S(4)), IM_COL32(200, 200, 205, 255), buf);
        }
    }
    for (float tk : {0.f, -6.f, -12.f, -24.f, -48.f}) {
        const float y = dbY(tk);
        char buf[8];
        std::snprintf(buf, sizeof buf, "%d", (int)tk);
        if (y - fh * 0.5f > barTop) dl->AddText(ImVec2(mA.x + S(6), y - fh * 0.5f), label, buf);
        dl->AddLine(ImVec2(bx0 - S(4), y), ImVec2(bx0, y), label);
    }
    ImGui::SetCursorScreenPos(ImVec2(mA.x, barTop));
    if (ImGui::InvisibleButton("##meterreset", ImVec2(mB.x - mA.x, std::max(S(1), mB.y - barTop - S(30)))))
        for (int ch = 0; ch < masterN && (size_t)ch < g_meterClipHold.size(); ++ch) g_meterClipHold[(size_t)ch] = 0.f;
    if (ImGui::IsItemHovered()) helpTip("%d output channel(s). Red clip LEDs hold for 1.5 seconds.", masterN);

    // the FX button: under the master meter, same width and centering as the master gain box
    ImGui::SetCursorScreenPos(ImVec2(bx0 + (barGroupW - gainBoxW) * .5f - S(2), mB.y - S(28)));
    const bool wasMasterFxOpen = g_masterFxOpen;
    if (wasMasterFxOpen) pushBtnOn(ImVec4(0.20f, 0.42f, 0.24f, 1.f));
    if (ImGui::Button("FX##master", ImVec2(gainBoxW + S(4), 0))) g_masterFxOpen = !g_masterFxOpen;
    if (wasMasterFxOpen) ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered()) helpTip("Master FX: up to 8 VST effects, processed in order on the master mix (after every engine, before the master gain). Only for CAW's audio streams - a command-line Csound keeps its own output.");
    endChildTight();
    ImGui::PopStyleColor();
}
#include "app.h"
void drawMonitorSplitter() {
    ImGui::InvisibleButton("##monitor_splitter", ImVec2(-1, S(kMonitorSplitterH)));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const ImU32 color = ImGui::IsItemActive() ? patchmap::liveCol() :
                        (hovered ? IM_COL32(150, 150, 160, 255) : IM_COL32(75, 75, 84, 255));
    const float midY = (a.y + b.y) * 0.5f, midX = (a.x + b.x) * 0.5f;
    dl->AddLine(ImVec2(a.x, midY), ImVec2(b.x, midY), color, S(2));
    for (int k = -2; k <= 2; ++k) dl->AddCircleFilled(ImVec2(midX + k * S(8), midY), S(2), color);   // grip dots
    if (ImGui::IsItemActive()) {
        // the monitor may grow up to most of the window
        const float maxH = std::max(kMonitorMaxH, ImGui::GetIO().DisplaySize.y / g_ui - 230.f);
        g_monitorH = std::min(maxH, std::max(kMonitorMinH, g_monitorH - ImGui::GetIO().MouseDelta.y / g_ui));
    }
}
#include "app.h"
void drawMonitor(float dt) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.07f, 0.08f, 1.f));
    ImGui::BeginChild("monitor", ImVec2(0, S(g_monitorH)), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 org = ImGui::GetCursorScreenPos();
    const ImVec2 av = ImGui::GetContentRegionAvail();
    const int sr = g_proj.cs.sr;

    const ImU32 panel = IM_COL32(14, 14, 16, 255), frame = IM_COL32(40, 40, 46, 255);
    const ImU32 label = IM_COL32(130, 130, 140, 255);

    // ---------------- panel layout (only the visible ones, in the order the user arranged them)
    const float pad = S(8);
    const bool visible[kPanelCount] = {g_viewSpectrum, g_viewScope, g_viewConsole};
    std::vector<int> order;
    for (int k = 0; k < kPanelCount; ++k)
        if (visible[g_panelOrder[k]]) order.push_back(g_panelOrder[k]);
    const int n = (int)order.size();
    const float minW[kPanelCount] = {S(120), S(100), S(160)};
    const float flexWeight[kPanelCount] = {3.f, 2.f, 0.f};
    const float total = av.x - 2 * pad - pad * (float)std::max(0, n - 1);
    float pw[kPanelCount] = {0.f, 0.f, 0.f};
    {
        float fixedSum = 0.f, weightSum = 0.f;
        for (int id : order) {
            float fw = g_panelW[id] > 0.f ? S(g_panelW[id]) : 0.f;
            if (fw <= 0.f) {
                if (id == kPanelConsole) fw = std::max(S(260), av.x * 0.28f);
            }
            if (fw > 0.f) { pw[id] = std::max(minW[id], fw); fixedSum += pw[id]; }
            else weightSum += flexWeight[id];
        }
        const float flex = total - fixedSum;
        if (weightSum > 0.f) {
            for (int id : order) if (pw[id] <= 0.f) pw[id] = std::max(minW[id], flex * flexWeight[id] / weightSum);
        } else if (n > 0) {
            const int last = order.back();   // everything has a fixed width: the last panel takes what is left
            pw[last] = std::max(minW[last], pw[last] + flex);
        }
        float sum = 0.f;
        for (int id : order) sum += pw[id];
        if (sum > total && sum > 0.f) for (int id : order) pw[id] *= total / sum;   // window too small: shrink everything evenly
    }
    const float y0 = org.y + pad, y1 = org.y + av.y - pad;
    PRect pr[kPanelCount] = {};
    {
        float cx = org.x + pad;
        for (int id : order) {
            pr[id] = PRect{ImVec2(cx, y0), ImVec2(cx + pw[id], y1)};
            cx += pw[id] + pad;
        }
    }
    const PRect rs = pr[kPanelSpectrum], rc = pr[kPanelScope], rk = pr[kPanelConsole];

    // drag the gap between two neighbouring panels to resize them (double-click = automatic widths again)
    for (int k = 0; k + 1 < n; ++k) {
        const int ia = order[(size_t)k], ib = order[(size_t)k + 1];
        ImGui::SetCursorScreenPos(ImVec2(pr[ia].b.x, y0));
        ImGui::PushID(ia * 16 + ib + 7000);
        ImGui::InvisibleButton("##panel_split", ImVec2(pad, std::max(S(4), y1 - y0)));
        ImGui::PopID();
        const bool active = ImGui::IsItemActive();
        if (ImGui::IsItemHovered() || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
            for (int id = 0; id < kPanelCount; ++id) g_panelW[id] = 0.f;
        if (ImGui::IsItemActivated())
            for (int id : order) g_panelW[id] = pw[id] / g_ui;   // freeze the current widths, then move only the two neighbours
        if (active) {
            float dx = ImGui::GetIO().MouseDelta.x / g_ui;
            dx = std::max(dx, minW[ia] / g_ui - g_panelW[ia]);
            dx = std::min(dx, g_panelW[ib] - minW[ib] / g_ui);
            g_panelW[ia] += dx;
            g_panelW[ib] -= dx;
        }
        const float lx = pr[ia].b.x + pad * 0.5f;
        dl->AddLine(ImVec2(lx, y0 + S(6)), ImVec2(lx, y1 - S(6)),
                    active ? patchmap::liveCol() : (ImGui::IsItemHovered() ? IM_COL32(150, 150, 160, 255) : IM_COL32(60, 60, 68, 255)), S(2));
    }

    // ---------------- audio-rate analyzer: FFT, waveform, or spectrogram
    if (g_viewSpectrum) {
        const ImVec2 sA = rs.a, sB = rs.b;
        dl->AddRectFilled(sA, sB, IM_COL32(18, 21, 24, 255), S(5));
        dl->AddRect(sA, sB, IM_COL32(43, 49, 53, 255), S(5));
        dl->AddText(ImVec2(sA.x + S(10), sA.y + S(5)), IM_COL32(192, 200, 202, 255),
                    g_analyzerMode == 0 ? "SPECTRUM" : g_analyzerMode == 1 ? "WAVEFORM" : "SPECTROGRAM");
        const bool spectrumAvailable = (int)g_fftDb.size() == monitor_fft::bins && (g_rawAge < 0.6f || g_specFreeze);
        if (sB.x - sA.x > S(180)) {
            const char* state = g_specFreeze ? "HOLD" : g_rawAge < 0.6f ? "LIVE" : "WAIT";
            dl->AddText(ImVec2(sB.x - S(58), sA.y + S(5)), IM_COL32(111, 181, 171, 255), state);
        }
        const float x0 = sA.x + S(36), x1 = sB.x - S(18), py0 = sA.y + S(30), py1 = sB.y - S(24);
        const float w = x1 - x0, h = py1 - py0;
        const float analysisMax = std::max(100.f, std::min(18000.f, g_rawSampleRate * 0.5f));
        const float fHi = std::max(50.f, std::min(g_specMaxHz, analysisMax));
        const float fLo = std::max(25.f, std::min(g_specMinHz, fHi - 1.f));
        const bool logarithmic = g_specScale == 0;
        auto fx = [&](float f) { return x0 + monitor_math::frequencyPosition(f, fLo, fHi, logarithmic) * w; };
        auto dy = [&](float d) { return py1 - monitor_math::clamp01((d - g_specDbFloor) / -g_specDbFloor) * h; };
        if (w > S(40) && h > S(35)) {
            ImGui::PushClipRect(sA, sB, true);
            if (g_analyzerMode == 0) {
            if (g_specGrid) {
                const int gridStep = h >= S(230) ? 12 : 24;
                for (int d = 0; d >= (int)g_specDbFloor; d -= gridStep) {
                    const float yy = dy((float)d);
                    dl->AddLine(ImVec2(x0, yy), ImVec2(x1, yy), IM_COL32(48, 55, 58, 140));
                    char txt[12]; std::snprintf(txt, sizeof txt, "%d", d);
                    dl->AddText(ImVec2(sA.x + S(6), yy - S(6)), IM_COL32(103, 115, 118, 255), txt);
                }
                static const float ticks[] = {50, 100, 200, 500, 1000, 2000, 5000, 10000, 18000};
                float prevX = -10000.f;
                for (float f : ticks) {
                    if (f < fLo || f > fHi) continue;
                    const float px = fx(f);
                    if (px - prevX < S(34)) continue;
                    dl->AddLine(ImVec2(px, py0), ImVec2(px, py1), IM_COL32(44, 51, 54, 120));
                    char txt[12];
                    if (f >= 1000.f) std::snprintf(txt, sizeof txt, "%gk", f / 1000.f);
                    else std::snprintf(txt, sizeof txt, "%.0f", f);
                    const float textW = ImGui::CalcTextSize(txt).x;
                    const float textX = std::max(sA.x + S(3), std::min(px - textW * 0.5f, sB.x - textW - S(3)));
                    dl->AddText(ImVec2(textX, py1 + S(4)), IM_COL32(125, 137, 139, 255), txt);
                    prevX = px;
                }
            }
            // Smoothed FFT line: a MAX envelope over a +-1/6-octave window per point. The raw line
            // wiggles with window lobes and reads as noise; the envelope is what you can trust.
            const int samples = std::max(32, std::min(1200, (int)(w / S(2.f))));   // one point per ~2 px: the spline does the rest
            std::vector<ImVec2> curve;
            if (g_specStyle == 2 && spectrumAvailable) {
              curve.reserve((size_t)samples + 1);
              const float oct6 = std::pow(2.f, 1.f / 12.f);   // +-1 semitone max window
              for (int j = 0; j <= samples; ++j) {
                const float u = (float)j / samples;
                const float freq = monitor_math::frequencyAt(u, fLo, fHi, logarithmic);
                const int a = std::max(0, (int)std::ceil((freq / oct6) * monitor_fft::fftSize / g_rawSampleRate));
                const int b = std::min(monitor_fft::bins - 1, (int)std::floor((freq * oct6) * monitor_fft::fftSize / g_rawSampleRate));
                int wa = a, wb = b;
                if (wb < wa) {
                    // At low frequencies the +-1-semitone window is narrower than one FFT bin: an
                    // empty window used to drop the curve to the floor, which read as narrow
                    // spikes below ~100 Hz. Take the bin that owns the frequency instead.
                    wa = wb = std::max(0, std::min(monitor_fft::bins - 1,
                            (int)std::lround(freq * monitor_fft::fftSize / g_rawSampleRate)));
                }
                const float* src = g_fftDbDisp.size() == g_fftDb.size() ? g_fftDbDisp.data() : g_fftDb.data();
                float v = g_specDbFloor;
                if (b < a) {
                    // Narrower than one FFT bin (the low end on a log axis): interpolate BETWEEN the bins
                    // (cubic, no overshoot) instead of holding one bin - holding it drew flat steps.
                    v = monitor_math::sample(src, monitor_fft::bins, freq * monitor_fft::fftSize / g_rawSampleRate, true);
                } else {
                    for (int k = wa; k <= wb; ++k) v = std::max(v, src[(size_t)k]);
                }
                v = std::max(g_specDbFloor, std::min(0.f, v));   // the line never leaves the plot (below the floor or above 0 dB)
                curve.push_back(ImVec2(x0 + u * w, dy(v)));
              }
              if (curve.size() > 4) {   // a light 5-point smoothing along the (log) frequency axis: no visible stairs
                  std::vector<ImVec2> sm = curve;
                  for (size_t k = 2; k + 2 < curve.size(); ++k)
                      sm[k].y = (curve[k - 2].y + 2.f * curve[k - 1].y + 3.f * curve[k].y + 2.f * curve[k + 1].y + curve[k + 2].y) / 9.f;
                  curve.swap(sm);
              }
            }
            if (spectrumAvailable) {
                if (g_specStyle == 0) {
                    // Whole-spectrum underlay (user request): EVERY semitone slot is measured
                    // straight from the FFT (strongest bin in the slot), in BOTH Better and
                    // Realistic. With noise - where no tonal peak exists - the axis still fills
                    // completely, so the display never shows empty stretches. Fixed positions,
                    // one hue at low opacity: a backdrop for the peaks, not a second data source.
                    // The backdrop also moves calmly: its level is speed-limited in BOTH
                    // directions (attack AND release), slow in Better, quick in Realistic -
                    // raw noise bins would otherwise flicker frame to frame.
                    {
                        static std::vector<float> s_slotDisp;   // display level per semitone slot, indexed [n - kSlotBase]
                        static constexpr int kSlotBase = -64;   // semitone index of 25 Hz is about -62
                        static constexpr int kSlotCount = 192;
                        if (s_slotDisp.size() != (size_t)kSlotCount) s_slotDisp.assign((size_t)kSlotCount, g_specDbFloor);
                        const float slotDt = std::max(0.001f, ImGui::GetIO().DeltaTime);
                        const float up = g_specBetter ? 240.f : 620.f;    // dB per second rise
                        const float down = g_specBetter ? 90.f : 230.f;   // dB per second fall
                        const double slotHalf = std::pow(2.0, 0.5 / 12.0);
                        const int n0 = (int)std::ceil(12.0 * std::log2(std::max(1.0, (double)fLo) / 440.0));
                        const int n1 = (int)std::floor(12.0 * std::log2(std::max(1.0, (double)fHi) / 440.0));
                        for (int n = n0; n <= n1; ++n) {
                            const int si = n - kSlotBase;
                            if (si < 0 || si >= kSlotCount) continue;
                            const double slotHz = 440.0 * std::pow(2.0, n / 12.0);
                            const double blo = slotHz / slotHalf, bhi = slotHz * slotHalf;
                            if (bhi <= fLo || blo >= fHi) continue;
                            int a = std::max(1, (int)std::ceil(blo * monitor_fft::fftSize / g_rawSampleRate));
                            int b = std::min(monitor_fft::bins - 1, (int)std::floor(bhi * monitor_fft::fftSize / g_rawSampleRate));
                            float v = -160.f;
                            if (b < a) {
                                // narrower than one bin: take the bin that owns the slot center
                                const int c = std::max(1, std::min(monitor_fft::bins - 1,
                                        (int)std::lround(slotHz * monitor_fft::fftSize / g_rawSampleRate)));
                                v = g_fftDb[(size_t)c];
                            } else {
                                for (int i = a; i <= b; ++i) v = std::max(v, g_fftDb[(size_t)i]);
                            }
                            float& d = s_slotDisp[(size_t)si];
                            if (!g_specFreeze)
                                d = v > d ? std::min(v, d + up * slotDt) : std::max(v, d - down * slotDt);
                            if (d <= g_specDbFloor) continue;
                            const float sa = fx((float)std::max<double>(fLo, blo));
                            const float sb = fx((float)std::min<double>(fHi, bhi));
                            if (sb <= sa) continue;
                            const float top = dy(d);
                            if (top < py1) dl->AddRectFilled(ImVec2(sa, top), ImVec2(sb, py1), IM_COL32(121, 215, 192, 55));
                        }
                    }
                    // ONE color, always (designer pass): a two-tone display reads as two different
                    // data sources, which is exactly what confused the reading before.
                    const ImU32 peakCol = IM_COL32(121, 215, 192, 235);
                    if (g_specBetter) {
                        // Better view = the gliding cluster (user mockup, clean mode): ONE anchor
                        // column on the dominant tone, gliding calmly (its position comes from the
                        // tracker), and every detected harmonic LOCKED to the anchor's position
                        // (k x anchor) so the whole cluster glides together - never one bar down
                        // while the next goes up. One hue, two opacities: attention levels, not a
                        // second data source. (Everything else - the full spectrum - is the
                        // underlay above; no loose singles, they read as clutter in dense material.)
                        if (!g_tonePeaks.empty()) {
                            // Anchor stability (designer pass): the strongest peak flickers frame to
                            // frame in dense material, and every harmonic column is positioned
                            // relative to the anchor - an unstable anchor scatters the cluster. The
                            // anchor only changes when another tone is clearly stronger.
                            const monitor_peaks::Peak* anchor = &g_tonePeaks.front();
                            static double s_anchorHz = 0.0;
                            const monitor_peaks::Peak* strongest = anchor;
                            for (const auto& p : g_tonePeaks) if (p.db > strongest->db) strongest = &p;
                            if (s_anchorHz > 0.0) {
                                for (const auto& p : g_tonePeaks) {
                                    if (std::abs(std::log(std::max(1.0, p.frequency) / s_anchorHz)) < std::log(1.02)) {
                                        if (p.db >= strongest->db - 3.0) anchor = &p;   // stays unless beaten by > 3 dB
                                        break;
                                    }
                                }
                            }
                            s_anchorHz = anchor->frequency;
                            const double anchorHalf = std::pow(2.0, 0.75 / 12.0);   // +-3/4 semitone anchor column
                            const double harmHalf = std::pow(2.0, 0.5 / 12.0);      // +-1/2 semitone harmonic columns
                            const ImU32 anchorCol = IM_COL32(121, 215, 192, 242), harmCol = IM_COL32(121, 215, 192, 118);
                            for (size_t pi = 0; pi < g_tonePeaks.size(); ++pi) {
                                const monitor_peaks::Peak& peak = g_tonePeaks[pi];
                                if (peak.db <= g_specDbFloor) continue;
                                double lo, hi;
                                ImU32 col;
                                if (&peak == anchor) {
                                    lo = anchor->frequency / anchorHalf;
                                    hi = anchor->frequency * anchorHalf;
                                    col = anchorCol;
                                } else {
                                    const double r = peak.frequency / anchor->frequency;
                                    const int k = (int)std::lround(r);
                                    if (k < 2 || std::abs(r - (double)k) > 0.03) continue;   // not a harmonic of the anchor: the underlay already shows it
                                    lo = anchor->frequency * k / harmHalf;
                                    hi = anchor->frequency * k * harmHalf;
                                    col = harmCol;
                                }
                                if (hi <= fLo || lo >= fHi) continue;
                                const float a = fx((float)std::max<double>(fLo, lo));
                                const float b = fx((float)std::min<double>(fHi, hi));
                                if (b <= a) continue;
                                const float top = dy((float)peak.db);
                                if (top >= py1) continue;
                                dl->AddRectFilled(ImVec2(a, top), ImVec2(b, py1), col);
                            }
                        }
                    } else {
                        // Realistic: the raw estimated positions, every peak, one color.
                        for (const auto& peak : g_tonePeaks) {
                            const auto bounds = monitor_peaks::visualBounds(peak);
                            if (bounds.second <= fLo || bounds.first >= fHi || peak.db <= g_specDbFloor) continue;
                            const float a = fx((float)std::max<double>(fLo, bounds.first));
                            const float b = fx((float)std::min<double>(fHi, bounds.second));
                            if (b > a) dl->AddRectFilled(ImVec2(a, dy((float)peak.db)), ImVec2(b, py1), peakCol);
                        }
                    }
                } else if (g_specStyle == 3 && !g_columnBands.empty()) {
                    // STATIC band columns: fixed 1/6-octave slots whose x positions never move. Each
                    // slot is measured (nothing interpolated) and drawn as a separate column with a
                    // visible gap and a display smoother (fast attack, release-limited fall) so the
                    // picture reads like a standard RTA instead of flickering (designer pass).
                    if (g_columnDisp.size() != g_columnBands.size()) g_columnDisp.assign(g_columnBands.size(), g_specDbFloor);
                    if (!g_specFreeze) {
                        const float dt = std::max(0.001f, ImGui::GetIO().DeltaTime);
                        // Better: the fall takes its time (user request). Realistic: slower in
                        // general than raw, but responsive.
                        const float release = g_specBetter ? 35.f : 60.f;   // dB per second
                        for (size_t i = 0; i < g_columnBands.size(); ++i) {
                            const float v = (float)g_columnBands[i].db;
                            float& d = g_columnDisp[i];
                            d = v > d ? v : std::max(v, d - release * dt);  // attack instant, release smoothed
                        }
                    }
                    for (size_t i = 0; i < g_columnBands.size(); ++i) {
                        const auto& band = g_columnBands[i];
                        if (band.hi <= fLo || band.lo >= fHi) continue;
                        const float a = fx((float)std::max<double>(fLo, band.lo));
                        const float b = fx((float)std::min<double>(fHi, band.hi));
                        const float gap = std::min(S(1.5f), (b - a) * 0.12f);   // a visible gap between columns
                        if (b - a <= gap * 2) continue;
                        const float db = g_columnDisp[i];
                        if (db <= g_specDbFloor) continue;
                        const float top = dy(db);
                        // One uniform color for every column: the gaps make them noticeable, a
                        // second shade would read as different data (designer pass).
                        dl->AddRectFilled(ImVec2(a + gap, top), ImVec2(b - gap, py1), IM_COL32(121, 215, 192, 225));
                    }
                } else if (curve.size() > 1) {
                    // Smoothed FFT line: a soft fill under the max-envelope curve. The quads are
                    // hard-edged and share EXACT edges - neighbors partition the area, so no pixel
                    // is ever covered twice (an overlap would blend the fill twice and read as a
                    // lighter band of "different data" - the artifact this replaces). Each segment
                    // is split into sub-columns with interpolated tops so the staircase never
                    // visibly pokes above the polyline on descents.
                    for (size_t i = 0; i + 1 < curve.size(); ++i) {   // fill under the line: one exact trapezoid per segment
                        const ImVec2& p0 = curve[i];
                        const ImVec2& p1 = curve[i + 1];
                        if (std::min(p0.y, p1.y) >= py1) continue;
                        const ImVec2 quad[4] = {ImVec2(p0.x, py1), p0, p1, ImVec2(p1.x, py1)};
                        dl->AddConvexPolyFilled(quad, 4, IM_COL32(121, 215, 192, 60));
                    }
                    // Modern-style curve (user request): a Catmull-Rom spline through the envelope
                    // points rendered as one path stroke - smooth joins instead of straight
                    // segments, and the curve still passes exactly through every measured point.
                    dl->PathClear();
                    dl->PathLineTo(curve.front());
                    for (size_t i = 0; i + 1 < curve.size(); ++i) {
                        const ImVec2& p1 = curve[i];
                        const ImVec2& p2 = curve[i + 1];
                        const ImVec2& p0 = i > 0 ? curve[i - 1] : p1;
                        const ImVec2& p3 = i + 2 < curve.size() ? curve[i + 2] : p2;
                        // control points stay inside the plot, so the spline never dips under the floor (or above 0 dB)
                        const ImVec2 c1(p1.x + (p2.x - p0.x) / 6.f, std::min(py1, std::max(py0, p1.y + (p2.y - p0.y) / 6.f)));
                        const ImVec2 c2(p2.x - (p3.x - p1.x) / 6.f, std::min(py1, std::max(py0, p2.y - (p3.y - p1.y) / 6.f)));
                        dl->PathBezierCubicCurveTo(c1, c2, p2);
                    }
                    dl->PathStroke(IM_COL32(170, 240, 218, 245), 0, S(1.5f));
                }
                const int loBin = std::max(1, (int)std::ceil(fLo * monitor_fft::fftSize / g_rawSampleRate));
                const int hiBin = std::min(monitor_fft::bins - 2, (int)std::floor(fHi * monitor_fft::fftSize / g_rawSampleRate));
                if (hiBin >= loBin) {
                    const auto it = std::max_element(g_fftDb.begin() + loBin, g_fftDb.begin() + hiBin + 1);
                    const int peak = (int)(it - g_fftDb.begin());
                    if (*it > g_specDbFloor + 3.f) {
                        const float a = g_fftDb[(size_t)peak - 1], b = *it, c = g_fftDb[(size_t)peak + 1];
                        const float denom = a - 2 * b + c;
                        const float delta = std::abs(denom) > 1e-9f ? std::max(-0.5f, std::min(0.5f, 0.5f * (a - c) / denom)) : 0.f;
                        const float peakHz = (peak + delta) * g_rawSampleRate / monitor_fft::fftSize;
                        const float peakDb = b - 0.25f * (a - c) * delta;
                        char readout[80];
                        std::snprintf(readout, sizeof readout, "%s  %.1f Hz   %.1f dBFS", g_fftChannel == 0 ? "L" : g_fftChannel == 1 ? "R" : "MID", peakHz, peakDb);
                        const float tw = ImGui::CalcTextSize(readout).x;
                        if (tw + S(12) < w) dl->AddText(ImVec2(x1 - tw, py0 + S(5)), IM_COL32(166, 191, 184, 255), readout);
                    }
                }
            } else {
                dl->AddText(ImVec2(x0 + S(8), py0 + S(8)), IM_COL32(115, 129, 128, 255), "Waiting for complete audio frame");
            }
            } else if (g_analyzerMode == 1 && g_haveRaw && (g_rawAge < 0.6f || g_specFreeze)) {
                std::vector<ImVec2> points;
                points.reserve(monitor_fft::size);
                const float* waveformLeft = g_specFreeze ? g_analyzerFrozenLeft : g_rawLeft;
                const float* waveformRight = g_specFreeze ? g_analyzerFrozenRight : g_rawRight;
                for (int i = 0; i < monitor_fft::size; ++i) {
                    const float v = g_fftChannel == 1 ? waveformRight[i] : g_fftChannel == 2 ? (waveformLeft[i] + waveformRight[i]) * 0.5f : waveformLeft[i];
                    points.emplace_back(x0 + w * i / (monitor_fft::size - 1.f), (py0 + py1) * 0.5f - std::max(-1.f, std::min(1.f, v)) * h * 0.48f);
                }
                dl->AddPolyline(points.data(), (int)points.size(), IM_COL32(135, 223, 204, 240), 0, S(1));
                char duration[64]; std::snprintf(duration, sizeof duration, "%.1f ms, sample-level", 1000.0 * monitor_fft::size / g_rawSampleRate);
                dl->AddText(ImVec2(x0, py1 + S(3)), IM_COL32(103, 115, 118, 255), duration);
            } else if (g_analyzerMode == 2 && !g_fftHistory.empty() && (g_playing || g_specFreeze)) {
                const int rows = std::min(100, std::max(16, (int)h));
                for (size_t col = 0; col < g_fftHistory.size(); ++col) {
                    const float xa = x0 + w * (float)col / g_fftHistory.size();
                    const float xb = x0 + w * (float)(col + 1) / g_fftHistory.size() + 1;
                    for (int row = 0; row < rows; ++row) {
                        const float u = (float)row / rows;
                        const float hz = monitor_math::frequencyAt(u, fLo, fHi, logarithmic);
                        const float hz2 = monitor_math::frequencyAt((float)(row + 1) / rows, fLo, fHi, logarithmic);
                        const int a = std::max(0, (int)std::floor(hz * monitor_fft::fftSize / g_rawSampleRate));
                        const int b = std::min(monitor_fft::bins - 1, (int)std::ceil(hz2 * monitor_fft::fftSize / g_rawSampleRate));
                        float db = g_specDbFloor;
                        for (int k = a; k <= b; ++k) db = std::max(db, g_fftHistory[col][(size_t)k]);
                        const float q = monitor_math::clamp01((db - g_specDbFloor) / -g_specDbFloor);
                        const ImU32 color = IM_COL32((int)(q * 240), (int)(q * q * 180), (int)(q * 110), 255);
                        dl->AddRectFilled(ImVec2(xa, py1 - h * (row + 1) / rows), ImVec2(xb, py1 - h * row / rows + 1), color);
                    }
                }
                dl->AddText(ImVec2(x0, py1 + S(3)), IM_COL32(103, 115, 118, 255), "older                         now");
                char high[16], low[16];
                std::snprintf(high, sizeof high, "%.0fk", fHi / 1000.f);
                std::snprintf(low, sizeof low, "%.0f", fLo);
                dl->AddText(ImVec2(sA.x + S(4), py0), IM_COL32(145, 155, 158, 255), high);
                dl->AddText(ImVec2(sA.x + S(4), py1 - S(12)), IM_COL32(145, 155, 158, 255), low);
            }
            ImGui::PopClipRect();
        }
        ImGui::SetCursorScreenPos(ImVec2(sA.x, sA.y + S(22)));
        ImGui::InvisibleButton("##specmenu", ImVec2(std::max(1.f, sB.x - sA.x), std::max(1.f, sB.y - sA.y - S(22))));
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        if (g_analyzerMode == 0 && spectrumAvailable && ImGui::IsItemHovered() &&
            mouse.x >= x0 && mouse.x <= x1 && mouse.y >= py0 && mouse.y <= py1) {
            const float freq = monitor_math::frequencyAt((mouse.x - x0) / w, fLo, fHi, logarithmic);
            dl->AddLine(ImVec2(mouse.x, py0), ImVec2(mouse.x, py1), IM_COL32(165, 190, 182, 105));
            if (g_specStyle == 0) {
                const monitor_peaks::Peak* closest = nullptr;
                double distance = 1e30;
                for (const auto& peak : g_tonePeaks) {
                    const auto bounds = monitor_peaks::visualBounds(peak);
                    if (freq < bounds.first || freq > bounds.second) continue;
                    const double d = std::abs(std::log(freq / peak.frequency));
                    if (d < distance) { distance = d; closest = &peak; }
                }
                if (closest) ImGui::SetTooltip("%.1f Hz  |  %.1f dBFS\nEstimated tonal peak; visual width is not measured bandwidth.",
                                               closest->frequency, closest->db);
            } else if (g_specStyle == 3) {
                const auto found = std::find_if(g_columnBands.begin(), g_columnBands.end(),
                    [freq](const monitor_bands::Band& band) { return freq >= band.lo && freq < band.hi; });
                if (found != g_columnBands.end())
                    ImGui::SetTooltip("%.1f Hz band  |  %.1f dBFS\n%.1f to %.1f Hz; peak-sine reference%s", found->center, found->db, found->lo, found->hi,
                                  found->resolved ? "" : "\nNarrower than the analyzer resolves: level is for the whole window lobe.");
            } else {
                const float bin = freq * monitor_fft::fftSize / g_rawSampleRate;
                const float db = monitor_math::sample(g_fftDb.data(), monitor_fft::bins, bin, false);
                ImGui::SetTooltip("%.1f Hz   %.1f dBFS\nHann-window FFT sample", freq, db);
            }
        }
        if (ImGui::BeginPopupContextItem("##specmenu_popup")) {
            ImGui::TextDisabled("AUDIO ANALYZER");
            ImGui::Separator();
            if (ImGui::BeginMenu("View")) {
                if (ImGui::MenuItem("Spectrum: Tonal peaks", nullptr, g_analyzerMode == 0 && g_specStyle == 0)) { g_analyzerMode = 0; g_specStyle = 0; updateSpectrumDerived(); }
                if (ImGui::MenuItem("Spectrum: Static band columns", nullptr, g_analyzerMode == 0 && g_specStyle == 3)) { g_analyzerMode = 0; g_specStyle = 3; updateSpectrumDerived(); }
                if (ImGui::MenuItem("Spectrum: Smoothed FFT line", nullptr, g_analyzerMode == 0 && g_specStyle == 2)) { g_analyzerMode = 0; g_specStyle = 2; updateSpectrumDerived(); }
                ImGui::Separator();
                if (ImGui::MenuItem("Waveform", nullptr, g_analyzerMode == 1)) g_analyzerMode = 1;
                if (ImGui::MenuItem("Spectrogram", nullptr, g_analyzerMode == 2)) { if (g_analyzerMode != 2) g_fftHistory.clear(); g_analyzerMode = 2; }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Detail")) {
                if (ImGui::MenuItem("Better view", "calm, readable", g_specBetter)) { g_specBetter = true; monitor_peaks::resetTracking(); updateSpectrumDerived(); }
                if (ImGui::MenuItem("Realistic", "raw and fast", !g_specBetter)) { g_specBetter = false; monitor_peaks::resetTracking(); updateSpectrumDerived(); }
                ImGui::Separator();
                ImGui::TextDisabled("Better: calm motion, readable amounts of data.");
                ImGui::TextDisabled("Realistic: every peak, fast fall, short holds.");
                ImGui::EndMenu();
            }
            bool hold = g_specFreeze;
            if (ImGui::MenuItem("Hold display", nullptr, &hold)) {
                if (hold) {
                    std::copy(g_rawLeft, g_rawLeft + monitor_fft::size, g_analyzerFrozenLeft);
                    std::copy(g_rawRight, g_rawRight + monitor_fft::size, g_analyzerFrozenRight);
                    if (g_haveRaw) { analyzeCurrentRaw(); updateSpectrumDerived(); }
                }
                g_specFreeze = hold;
            }
            ImGui::BeginDisabled(g_specFreeze);
            if (ImGui::BeginMenu("Input")) {
                if (ImGui::MenuItem("Left", nullptr, g_fftChannel == 0)) { g_fftChannel = 0; g_fftHistory.clear(); g_fftDb.clear(); g_spectrumBands.clear(); g_columnBands.clear(); g_columnHold.clear(); g_columnDisp.clear(); g_tonePeaks.clear(); monitor_peaks::resetTracking(); }
                if (ImGui::MenuItem("Right", nullptr, g_fftChannel == 1)) { g_fftChannel = 1; g_fftHistory.clear(); g_fftDb.clear(); g_spectrumBands.clear(); g_columnBands.clear(); g_columnHold.clear(); g_columnDisp.clear(); g_tonePeaks.clear(); monitor_peaks::resetTracking(); }
                if (ImGui::MenuItem("Mid (L + R) / 2", nullptr, g_fftChannel == 2)) { g_fftChannel = 2; g_fftHistory.clear(); g_fftDb.clear(); g_spectrumBands.clear(); g_columnBands.clear(); g_columnHold.clear(); g_columnDisp.clear(); g_tonePeaks.clear(); monitor_peaks::resetTracking(); }
                ImGui::EndMenu();
            }
            ImGui::EndDisabled();
            if (ImGui::BeginMenu("Frequency scale")) {
                if (ImGui::MenuItem("Logarithmic", nullptr, g_specScale == 0)) g_specScale = 0;
                if (ImGui::MenuItem("Linear", nullptr, g_specScale == 1)) g_specScale = 1;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Frequency range")) {
                ImGui::SetNextItemWidth(S(170));
                ImGui::SliderFloat("Min Hz", &g_specMinHz, 25.f, 2000.f, "%.0f", ImGuiSliderFlags_Logarithmic);
                ImGui::SetNextItemWidth(S(170));
                ImGui::SliderFloat("Max Hz", &g_specMaxHz, 1000.f, 18000.f, "%.0f", ImGuiSliderFlags_Logarithmic);
                g_specMinHz = std::min(g_specMinHz, g_specMaxHz - 1.f);
                ImGui::TextDisabled("Available up to %.0f Hz", analysisMax);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Level range")) {
                for (int floor : {-60, -90, -120}) {
                    char text[24]; std::snprintf(text, sizeof text, "%d to 0 dB", floor);
                    if (ImGui::MenuItem(text, nullptr, g_specDbFloor == (float)floor)) g_specDbFloor = (float)floor;
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Appearance")) {
                ImGui::MenuItem("Grid", nullptr, &g_specGrid);
                ImGui::EndMenu();
            }
            ImGui::Separator();
            ImGui::TextDisabled("%d-sample Hann, zero padded to %d.", monitor_fft::size, monitor_fft::fftSize);
            ImGui::TextDisabled("Observation spacing %.2f Hz; zero padding does not improve resolution.", (float)g_rawSampleRate / monitor_fft::size);
            ImGui::TextDisabled("A new sound fades in over about %.0f ms; quiet high partials appear later.", 1000.0 * monitor_fft::size / g_rawSampleRate * 0.6);
            ImGui::TextDisabled("Tonal peaks are estimates; use band energy for unsuppressed data.");
            ImGui::EndPopup();
        }
    }

    // ---------------- signal: minimal multi-channel monitor
    if (g_viewScope) {
        const ImVec2 cA = rc.a, cB = rc.b;
        dl->AddRectFilled(cA, cB, IM_COL32(18, 21, 24, 255), S(5));
        dl->AddRect(cA, cB, IM_COL32(43, 49, 53, 255), S(5));
        dl->AddText(ImVec2(cA.x + S(10), cA.y + S(5)), IM_COL32(192, 200, 202, 255), "SIGNAL");
        if (cB.x - cA.x > S(150)) {
            const char* state = g_scopeFreeze ? "HOLD" : g_rawAge >= 0.6f ? "WAIT" : g_scopeDisplay ? "TRIG" : "LIVE";
            dl->AddText(ImVec2(cB.x - S(58), cA.y + S(5)), IM_COL32(111, 181, 171, 255), state);
        }
        const float x0 = cA.x + S(10), x1 = cB.x - S(10), py0 = cA.y + S(28), py1 = cB.y - S(20);
        const float w = x1 - x0, mid = (py0 + py1) * 0.5f, hh = (py1 - py0) * 0.47f;
        if (w > S(35) && hh > S(10)) {
            if (g_scopeGrid) {
                for (int i = 0; i <= 4; ++i) {
                    const float xx = x0 + w * (float)i / 4.f;
                    dl->AddLine(ImVec2(xx, py0), ImVec2(xx, py1), IM_COL32(44, 51, 54, 125));
                }
                for (int i = -1; i <= 1; ++i) {
                    const float yy = mid + hh * 0.5f * (float)i;
                    dl->AddLine(ImVec2(x0, yy), ImVec2(x1, yy),
                                i == 0 ? IM_COL32(68, 79, 81, 180) : IM_COL32(44, 51, 54, 125));
                }
            }
            const bool available = g_scopeFreeze ? g_scopeFrozenHasFrame : (g_haveRaw && g_rawAge < 0.6f);
            const float* left = g_scopeFreeze ? g_rawFrozenLeft : g_rawLeft;
            const float* right = g_scopeFreeze ? g_rawFrozenRight : g_rawRight;
            if (available) {
                const auto window = monitor_math::scopeWindow(left, right, monitor_fft::size, g_rawSampleRate,
                    (float)g_scopeMs, g_scopeDisplay == 1, g_scopeChannels);
                const int count = window.samples - 1;
                ImGui::PushClipRect(ImVec2(x0, py0), ImVec2(x1, py1), true);
                const int traces = g_scopeChannels == 0 ? 2 : 1;
                for (int trace = 0; trace < traces; ++trace) {
                    const int ch = g_scopeChannels == 0 ? 1 - trace : g_scopeChannels == 2 ? 1 : 0;
                    std::vector<ImVec2> points;
                    points.reserve((size_t)count + 1);
                    for (int i = 0; i <= count; ++i) {
                        const float u = (float)i / count;
                        const float pos = window.start + u * count;
                        const float l = monitor_math::sample(left, monitor_fft::size, pos, false);
                        const float r = monitor_math::sample(right, monitor_fft::size, pos, false);
                        const float v = g_scopeChannels == 3 ? (l + r) * 0.5f : ch == 0 ? l : r;
                        points.emplace_back(x0 + u * w, mid - std::max(-1.f, std::min(1.f, v)) * hh);
                    }
                    const ImU32 color = ch == 0 ? IM_COL32(135, 223, 204, 235) : IM_COL32(241, 167, 112, 195);
                    const ImU32 glow = ch == 0 ? IM_COL32(135, 223, 204, 30) : IM_COL32(241, 167, 112, 25);
                    dl->AddPolyline(points.data(), (int)points.size(), glow, 0, S(4.f));
                    dl->AddPolyline(points.data(), (int)points.size(), color, 0, S(1.5f));
                }
                ImGui::PopClipRect();
                char timeText[32];
                const float actual = 1000.f * (window.samples - 1.f) / g_rawSampleRate;
                if (actual >= 1000.f) std::snprintf(timeText, sizeof timeText, "%.2f s", actual / 1000.f);
                else std::snprintf(timeText, sizeof timeText, "%.1f ms", actual);
                dl->AddText(ImVec2(x0, py1 + S(3)), IM_COL32(103, 115, 118, 255), timeText);
                if (g_scopeDisplay == 1 && !window.triggered && w > S(125)) {
                    const char* text = "no trigger";
                    dl->AddText(ImVec2(x1 - ImGui::CalcTextSize(text).x, py1 + S(3)), IM_COL32(103, 115, 118, 255), text);
                }
            } else {
                dl->AddText(ImVec2(x0 + S(6), mid - S(7)), IM_COL32(101, 113, 116, 255), "Waiting for signal");
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(cA.x, cA.y + S(22)));
        ImGui::InvisibleButton("##scopemenu", ImVec2(std::max(1.f, cB.x - cA.x), std::max(1.f, cB.y - cA.y - S(22))));
        if (ImGui::BeginPopupContextItem("##scopemenu_popup")) {
            ImGui::TextDisabled("SIGNAL");
            ImGui::Separator();
            bool freeze = g_scopeFreeze;
            if (ImGui::MenuItem("Hold display", nullptr, &freeze)) {
                if (freeze) {
                    std::copy(g_rawLeft, g_rawLeft + monitor_fft::size, g_rawFrozenLeft);
                    std::copy(g_rawRight, g_rawRight + monitor_fft::size, g_rawFrozenRight);
                    g_scopeFrozenHasFrame = g_haveRaw && g_rawAge < 0.6f;
                }
                g_scopeFreeze = freeze;
            }
            if (ImGui::BeginMenu("Display")) {
                if (ImGui::MenuItem("Free-running sweep", nullptr, g_scopeDisplay == 0)) g_scopeDisplay = 0;
                if (ImGui::MenuItem("Triggered frames", nullptr, g_scopeDisplay == 1)) g_scopeDisplay = 1;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Channels")) {
                if (ImGui::MenuItem("Stereo overlay", nullptr, g_scopeChannels == 0)) g_scopeChannels = 0;
                if (ImGui::MenuItem("Left", nullptr, g_scopeChannels == 1)) g_scopeChannels = 1;
                if (ImGui::MenuItem("Right", nullptr, g_scopeChannels == 2)) g_scopeChannels = 2;
                if (ImGui::MenuItem("Mid (L + R)", nullptr, g_scopeChannels == 3)) g_scopeChannels = 3;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Time window")) {
                for (int ms : {2, 4, 6, 10, 20, 40}) {
                    char text[32]; std::snprintf(text, sizeof text, "%d ms", ms);
                    if (ImGui::MenuItem(text, nullptr, g_scopeMs == ms)) g_scopeMs = ms;
                }
                ImGui::TextDisabled("Max %.1f ms at this sample rate.", 1000.f * monitor_fft::size / g_rawSampleRate);
                ImGui::EndMenu();
            }
            ImGui::MenuItem("Grid", nullptr, &g_scopeGrid);
            ImGui::Separator();
            ImGui::TextDisabled("2048 consecutive audio-rate samples; up to 30 frames/s.");
            ImGui::EndPopup();
        }
    }

    // ---------------- console
    if (g_viewConsole) drawConsolePanel(dl, rk, panel, frame, label);

    if (n == 0) {
        dl->AddText(ImVec2(org.x + pad, org.y + pad), label, "All panels are hidden - use View to show them.");
    }

    // drag a panel title onto another panel to change the order
    {
        int dragFrom = -1, dragTo = -1;
        for (int id : order) {
            ImGui::SetCursorScreenPos(ImVec2(pr[id].a.x, pr[id].a.y));
            ImGui::PushID(id + 9000);
            const float panelWidth = pr[id].b.x - pr[id].a.x;
            const float gripW = id == kPanelConsole ? std::max(S(10), std::min(S(86), panelWidth - S(156))) : std::min(S(86), panelWidth);   // keep the console's Auto / Clear reachable
            ImGui::InvisibleButton("##panel_title", ImVec2(gripW, S(20)));
            ImGui::PopID();
            if (ImGui::IsItemHovered()) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); helpTip("Drag the title onto another panel to change the order"); }
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) {
                ImGui::SetDragDropPayload("CAW_PANEL", &id, sizeof(int));
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CAW_PANEL")) { dragFrom = *(const int*)payload->Data; dragTo = id; }
                ImGui::EndDragDropTarget();
            }
        }
        if (dragFrom >= 0 && dragTo >= 0 && dragFrom != dragTo) {
            int posFrom = 0, posTo = 0;
            for (int k = 0; k < kPanelCount; ++k) { if (g_panelOrder[k] == dragFrom) posFrom = k; if (g_panelOrder[k] == dragTo) posTo = k; }
            const int moved = g_panelOrder[posFrom];
            if (posFrom < posTo) for (int k = posFrom; k < posTo; ++k) g_panelOrder[k] = g_panelOrder[k + 1];
            else for (int k = posFrom; k > posTo; --k) g_panelOrder[k] = g_panelOrder[k - 1];
            g_panelOrder[posTo] = moved;
        }
    }

    endChildTight();
    ImGui::PopStyleColor();
}
#include "app.h"
void drawSettings() {
    if (!g_settingsOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(600), S(560)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(S(260), S(90)), ImGuiCond_FirstUseEver);
    winMaxPrepareT("Settings");
    if (ImGui::Begin("Settings", &g_settingsOpen, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Settings");
        CsoundSettings& s = g_proj.cs;
        const float labelW = S(170);
        auto row = [&](const char* name) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(name);
            ImGui::SameLine(labelW);
            ImGui::SetNextItemWidth(S(260));
        };
        const ImVec4 head(0.95f, 0.60f, 0.20f, 1.f);
        if (ImGui::BeginTabBar("##settings_tabs")) {

            if (ImGui::BeginTabItem("General", nullptr, g_settingsGoto == 6 ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::TextColored(head, "AUTOSAVE");
                ImGui::Checkbox("Autosave recovery copy", &s.autosaveEnabled);
                row("Every (minutes)");
                ImGui::SetNextItemWidth(S(100));
                if (ImGui::InputInt("##autosave_minutes", &s.autosaveMinutes, 1, 5))
                    s.autosaveMinutes = std::min(120, std::max(1, s.autosaveMinutes));
                ImGui::TextWrapped("A separate recovery file is saved next to the project. Unsaved projects use the CAW Autosaves folder in your home directory. The original project is never overwritten.");
                ImGui::TextColored(head, "PLUGIN WINDOWS");
                ImGui::Checkbox("Send audio & notes to plugin windows", &vstui::g_vstGuiSignal);
                ImGui::TextWrapped("EQ analyzers, scopes, synth meters and Kontakt keys in the plugin's own window follow what the engine plays. Turn this off if a plugin's window misbehaves - loading screens and sound are not affected, only the signal display.");
                ImGui::EndTabItem();
            }

            // ---------------------------------------------------------- Audio: sound card, sample rate, buffers, latency
            if (ImGui::BeginTabItem("Audio", nullptr, g_settingsGoto == 0 ? ImGuiTabItemFlags_SetSelected : 0)) {
                if (!g_audioDevicesReady && !g_pdEngineOn && !g_playing) refreshAudioDevices(false);
                ImGui::TextColored(head, "SOUND CARD");
                if (s.rtaudio != "portaudio") {   // one audio system only: PortAudio (ASIO / WASAPI / DirectSound ...)
                    s.rtaudio = "portaudio";
                    s.outDev = s.inDev = -1;
                    syncOptionsFromSettings(s);
                    refreshAudioDevices(g_languageChoiceMade && g_langCsound);
                }
                // Like Cabbage: first the device TYPE (ASIO / WASAPI / Core Audio / ALSA ...), then only the devices of that type.
                // EVERY driver type of this operating system is always listed (even when Csound's PortAudio found no device for it), so none is missing.
                struct DriverType { const char* name; const char* tag; bool win, mac, lin; };
                static const DriverType kDrivers[] = {
                    {"All",         "",            true,  true,  true },
                    {"ASIO",        "ASIO",        true,  false, false},
                    {"WASAPI",      "WASAPI",      true,  false, false},
                    {"DirectSound", "DirectSound", true,  false, false},
                    {"MME",         "MME",         true,  false, false},
                    {"WDM-KS",      "WDM-KS",      true,  false, false},
                    {"Core Audio",  "Core Audio",  false, true,  false},
                    {"ALSA",        "ALSA",        false, false, true },
                    {"JACK",        "JACK",        false, false, true },
                    {"OSS",         "OSS",         false, false, true },
                };
                static std::vector<int> osDrivers;   // indices into kDrivers that exist on this OS
                if (osDrivers.empty())
                    for (int i = 0; i < (int)(sizeof(kDrivers) / sizeof(kDrivers[0])); ++i)
                        if (plat::isWindows ? kDrivers[i].win : plat::isMac ? kDrivers[i].mac : kDrivers[i].lin) osDrivers.push_back(i);
                const int driverCount = (int)(sizeof(kDrivers) / sizeof(kDrivers[0]));
                static int devType = -1;   // index into kDrivers; 0 = All
                bool driverHasDevices[16] = {true};
                for (const AudioDevice& d : g_outDevs)
                    for (int t = 1; t < driverCount; ++t)
                        if (cawDeviceHasHostApi(d.name, kDrivers[t].tag)) driverHasDevices[t] = true;
                // Windows: the Windows default card lives in WASAPI. Other systems start with All (PortAudio's default device).
                const int defaultType = plat::isWindows ? 2 : 0;
                if (devType < 0) {
                    devType = (s.outDev < 0 && driverHasDevices[defaultType]) ? defaultType : 0;
                    for (const AudioDevice& d : g_outDevs)
                        if (d.id == s.outDev) for (int t = 1; t < driverCount; ++t)
                            if (cawDeviceHasHostApi(d.name, kDrivers[t].tag)) devType = t;
                }
                if (s.rtaudio == "portaudio") {
                    row("Audio device type");
                    auto typeLabel = [&](int t) { return std::string(kDrivers[t].name) + (t > 0 && !driverHasDevices[t] ? "  (no devices found)" : ""); };
                    if (caw_ui::beginCombo("##devtype", kDrivers[devType].name)) {
                        for (int t : osDrivers) {
                            if (!ImGui::Selectable(typeLabel(t).c_str(), devType == t)) continue;
                            devType = t;
                            const std::string tag = kDrivers[t].tag;
                            const bool isSystemDefaultType = plat::isWindows && tag == "WASAPI";   // -1 follows the Windows default card
                            bool okOut = s.outDev < 0 && (isSystemDefaultType || t == 0), okIn = s.inDev < 0;
                            for (const AudioDevice& d : g_outDevs) if (d.id == s.outDev && cawDeviceHasHostApi(d.name, tag)) okOut = true;
                            for (const AudioDevice& d : g_inDevs) if (d.id == s.inDev && cawDeviceHasHostApi(d.name, tag)) okIn = true;
                            if (t > 0 && !okOut) s.outDev = isSystemDefaultType ? -1 : pickDefaultDevice(g_outDevs, tag, false);
                            if (t > 0 && !okIn) s.inDev = isSystemDefaultType ? -1 : pickDefaultDevice(g_inDevs, tag, true);
                            if (tag == "ASIO") { s.bufHW = std::max(1024, s.bufSW * 4); }
                            syncOptionsFromSettings(s);
                        }
                        ImGui::EndCombo();
                    }
                    if (ImGui::IsItemHovered()) helpTip("Choose an available audio driver. Refresh the device list after connecting a soundcard.");
                    if (devType > 0 && !driverHasDevices[devType])
                        ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.3f, 1.f), "CAW found no %s output devices. Check the driver or choose All.", kDrivers[devType].name);
                }
                const std::string devTag = s.rtaudio == "portaudio" ? std::string(kDrivers[devType].tag) : std::string();
                const bool asioMode = s.rtaudio == "portaudio" && std::string(kDrivers[devType].tag) == "ASIO";
                row("Output device");
                if (devCombo("##out", s.outDev, g_outDevs, devTag)) syncOptionsFromSettings(s);
                if (ImGui::IsItemHovered()) helpTip("The device that plays the sound (-odac). System default or None are possible.");
                row("Input device");
                if (devCombo("##in", s.inDev, g_inDevs, devTag)) syncOptionsFromSettings(s);
                if (ImGui::IsItemHovered()) helpTip("The soundcard input: recording and monitoring on sample tracks (R / I), and Csound inch / in, PD adc~, SC SoundIn.");
                row("Record offset");
                ImGui::SetNextItemWidth(S(120));
                if (ImGui::InputInt("ms##recoff", &samplerec::recordOffsetMs(), 1, 10)) {
                    samplerec::recordOffsetMs() = std::max(-500, std::min(500, samplerec::recordOffsetMs()));
                    samplerec::saveRecordOffset();
                }
                if (ImGui::IsItemHovered()) helpTip("Recorded takes are moved earlier by the soundcard's input + output latency automatically. If takes still land late (or early), add (or subtract) milliseconds here. Saved for this computer.");
                row("");
                if (ImGui::Button("Refresh device list")) refreshAudioDevices(g_languageChoiceMade && g_langCsound);
                row("Test sound");
                const bool soundTestBusy = g_testSound.running() || g_playing || g_pdEngineOn || g_pdPreview.active() || g_scEngineOn;
                if (soundTestBusy) ImGui::BeginDisabled();
                if (ImGui::Button("Play test sound")) {
                    int selectedId = s.outDev;
                    if (selectedId == -1 && plat::isWindows) selectedId = pickDefaultDevice(g_outDevs, "WASAPI", false);   // elsewhere: PortAudio default (empty label)
                    std::string selected;
                    if (selectedId >= 0) {
                        selected = "<selected device missing>";
                        for (const auto& device : g_outDevs)
                            if (device.id == selectedId) { selected = device.name; break; }
                    }
                    g_testSound.start(selected, s.outDev == -2, s.sr, s.nchnls, s.bufSW, s.bufHW);
                }
                if (soundTestBusy) ImGui::EndDisabled();
                if (ImGui::IsItemHovered()) helpTip("Plays a quiet tone directly on the selected output. Stop other playback first if the device is busy.");
                ImGui::TextWrapped("Tests the selected output directly. Stop other playback first if the device is busy.");
                const std::string testMessage = g_testSound.message();
                if (!testMessage.empty()) ImGui::TextWrapped("%s", testMessage.c_str());

                ImGui::Spacing();
                ImGui::TextColored(head, "ENGINE");
                row("Sample rate");
                {
                    static const int rates[] = {44100, 48000, 88200, 96000, 192000};
                    if (caw_ui::beginCombo("##sr", (std::to_string(s.sr) + " Hz").c_str())) {
                        for (int r : rates) if (ImGui::Selectable((std::to_string(r) + " Hz").c_str(), s.sr == r)) s.sr = r;
                        ImGui::EndCombo();
                    }
                    if (ImGui::IsItemHovered()) helpTip("Use the sample rate of your sound card / ASIO driver (see its control panel). A different rate makes the system or the driver convert, which can crackle.");
                }
                row("Output channels");
                ImGui::SetNextItemWidth(S(160));
                if (caw_ui::beginCombo("##nchnls", (std::to_string(s.nchnls) + (s.nchnls == 1 ? " channel (mono)" : " channels")).c_str())) {
                    static const int chs[] = {1, 2, 3, 4, 5, 6, 7, 8};
                    for (int c : chs) if (ImGui::Selectable((std::to_string(c) + (c == 1 ? " channel (mono)" : " channels")).c_str(), s.nchnls == c)) s.nchnls = c;
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered()) helpTip("The project's output channels out1..outN - global for every engine, the master meter shows one bar each, and the export carries all of them.\nHearing follows the soundcard: a card with enough outputs plays each channel directly; a smaller card wraps them (out3 -> out1, out4 -> out2, ...), so you still hear everything as the card allows.\nApplies when the engines (re)start.");
                if (g_langCsound) {
                    row("Control period (ksmps)");
                    ImGui::InputInt("##ksmps", &s.ksmps, 0, 0);
                    s.ksmps = std::min(4096, std::max(1, s.ksmps));
                    ImGui::TextDisabled("kr = sr / ksmps = %.1f Hz", (double)s.sr / std::max(1, s.ksmps));
                } else if (g_langPd) ImGui::TextDisabled("PD: stereo output, 64-sample DSP ticks.");

                ImGui::Spacing();
                ImGui::TextColored(head, "BUFFER AND LATENCY");
                {
                    row("Audio buffer size");
                    {
                        static const int sizes[] = {32, 64, 128, 256, 512, 1024, 2048, 4096};
                        const double srv = (double)std::max(1000, s.sr);
                        char cur[64];
                        std::snprintf(cur, sizeof cur, "%d samples (%.1f ms)", s.bufSW, 1000.0 * s.bufSW / srv);
                        if (caw_ui::beginCombo("##bufsize", cur)) {
                            for (int n : sizes) {
                                char item[64];
                                std::snprintf(item, sizeof item, "%d samples (%.1f ms)", n, 1000.0 * n / srv);
                                if (ImGui::Selectable(item, s.bufSW == n)) { s.bufSW = n; s.bufHW = std::max(1024, n * 4);   /* Csound hardware buffer: at least 4 periods, 2 periods crackles */ syncOptionsFromSettings(s); }
                            }
                            ImGui::EndCombo();
                        }
                        if (ImGui::IsItemHovered()) helpTip("Like the buffer size in Cabbage: ONE number. With ASIO choose the buffer size of your ASIO driver (its control panel); the hardware buffer is set to twice that.\nSmaller = less latency but more risk of crackling.");
                    }
                    row("Sound sync (ms)");
                    ImGui::SliderInt("##syncms", &s.syncMs, -100, 400, "%d ms");
                    if (ImGui::IsItemHovered()) helpTip("The timeline and the meters are moved by the output latency so that you hear a note when the playhead reaches it.\nASIO drivers often have more latency than the buffer size says: raise this until the sound meets the playhead. Also moves the meters.");
                    const double srv = (double)std::max(1000, s.sr);
                    const double outMs = 1000.0 * (double)s.bufHW / srv;
                    ImGui::TextColored(ImVec4(0.55f, 0.85f, 0.60f, 1.f), "Output latency about %.1f ms (+ %d ms sync)", outMs, s.syncMs);
                    {
                        char btn[96];
                        std::snprintf(btn, sizeof btn, "Apply %.0f ms latency to the sync slider", outMs);
                        if (ImGui::Button(btn)) s.syncMs = std::min(400, std::max(-100, (int)std::lround(outMs)));
                        if (ImGui::IsItemHovered()) helpTip("Copies the output latency shown above into the Sound sync slider.");
                    }
                    if (asioMode) ImGui::TextDisabled("ASIO: ONE buffer size. It must be the buffer of the ASIO driver itself (its control panel, or Voicemeeter's ASIO buffer setting). -B (hardware ring) is set to 4x that automatically.");
                    if (!asioMode && caw_ui::treeNode("Advanced buffers (-b / -B)")) {
                        row("Software buffer (-b)");
                        if (ImGui::InputInt("##bufsw", &s.bufSW, 64, 256)) { s.bufSW = std::min(16384, std::max(16, s.bufSW)); syncOptionsFromSettings(s); }
                        row("Hardware buffer (-B)");
                        if (ImGui::InputInt("##bufhw", &s.bufHW, 256, 1024)) { s.bufHW = std::min(65536, std::max(16, s.bufHW)); syncOptionsFromSettings(s); }
                        ImGui::TextDisabled("Input latency about %.1f ms | round trip %.1f ms", outMs, outMs * 2.0);
                        ImGui::TreePop();
                    }
                    if (s.bufHW < s.bufSW) ImGui::TextColored(ImVec4(0.9f, 0.4f, 0.3f, 1.f), "-B should be at least as large as -b");
                    else if (!asioMode && s.bufHW % std::max(1, s.bufSW) != 0) ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.3f, 1.f), "-B should be a multiple of -b (e.g. 2 times), otherwise the sound can glitch");
                    if (g_langCsound) {
                        if (s.bufSW < s.ksmps) ImGui::TextColored(ImVec4(0.9f, 0.4f, 0.3f, 1.f), "-b should be at least ksmps");
                        else if (s.bufSW % std::max(1, s.ksmps) != 0) ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.3f, 1.f), "-b should be a multiple of ksmps");
                    }
                }
                if (g_langCsound) {
                    ImGui::Spacing();
                    ImGui::Checkbox("Send meter data from Csound (master, scope, spectrum, track meters)", &s.monitorFeed);
                    if (ImGui::IsItemHovered()) helpTip("Adds a small monitor instrument to the engine. Untick it if Csound reports an error about it, or to give a slow computer more room (less crackling). Applies on the next Run.");
                }
                ImGui::Spacing();
                ImGui::TextColored(head, "RENDER (LKD freeze + whole-project export)");
                row("Render mode");
                ImGui::SetNextItemWidth(S(240));
                if (caw_ui::beginCombo("##rendermode", s.renderMode == 0 ? "Offline (faster than real time)" : "Real-time capture")) {
                    if (ImGui::Selectable("Offline (faster than real time)", s.renderMode == 0)) s.renderMode = 0;
                    if (ImGui::Selectable("Real-time capture", s.renderMode == 1)) s.renderMode = 1;
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered()) helpTip(s.renderMode == 0
                    ? "Offline: every engine renders through its own offline pipeline (Csound host, PD C++ host, SC NRT, sample engine) at full CPU speed, silently and faster than the song. SuperCollider tracks need the NRT tools."
                    : "Real-time: the transport plays once (audibly) and the mix is captured - works for every engine, but takes as long as the song.");
                if (s.renderMode == 1) ImGui::TextDisabled("Real-time: LKD freezes need the track's engine running; the export plays the whole project once.");
                else ImGui::TextDisabled("Offline: no live engine needed (a Csound track needs Csound; SC needs the NRT tools).");
                ImGui::EndTabItem();
            }

            // ---------------------------------------------------------- MIDI
            if (ImGui::BeginTabItem("MIDI", nullptr, g_settingsGoto == 7 ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::TextColored(head, "MIDI");
                drawMidiSettings();
                ImGui::Spacing();
                ImGui::TextDisabled("Everything MIDI goes through one place: controller tracks, this MIDI input, the virtual");
                ImGui::TextDisabled("controller and the engines' MIDI out reach the VST tracks (their \"midi =\" routing line),");
                ImGui::TextDisabled("Csound (massign / ctrl7 / sensekey), PD ([notein] [ctlin] [r caw-key]), SC (~cawmidiin, ~cawkey)");
                ImGui::TextDisabled("and the MIDI output.");
                ImGui::EndTabItem();
            }
            // ---------------------------------------------------------- Programs
            if (ImGui::BeginTabItem("Programs", nullptr, g_settingsGoto == 1 ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::TextColored(head, "PROGRAMS");
                if (g_langCsound) {
                    static std::string csTestResult, csShownTyped, csShownExe;
                    ImGui::Spacing();
                    row("Csound");
                    if (ImGui::Button("Browse##csoundexe")) {
                        // The dialog opens in CAW's own folder: picking the csound.exe there
                        // (e.g. <CAW folder>\Csound\bin\csound.exe) is one click.
                        const auto path = plat::chooseFile(false, "Choose csound.exe", "Csound program", {"exe"}, plat::cawOwnFolder());
                        if (!path.empty()) { s.csoundExe = path; csTestResult.clear(); }
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Test##csoundexe")) {
                        // The same check the engine runs before Play: load the Csound library beside the
                        // chosen exe and compile tiny abs / sqrt / pow probe orchestras.
                        const bool ok = ensureCsoundMathProbe(true);
                        csTestResult = ok ? std::string("Test passed: the meters use ") + (g_mathHasAbs ? "abs" : "sqrt(x*x)") + "."
                                          : "Test failed: this Csound cannot compile abs or sqrt" + (g_mathProbeDetail.empty() ? std::string(".") : ": " + g_mathProbeDetail);
                        logLine("[caw] Csound test: " + csTestResult);
                    }
                    if (csShownTyped != s.csoundExe) { csShownTyped = s.csoundExe; csShownExe = csoundExePath(); }
                    ImGui::TextDisabled("%s. ", plat::csoundProgramName());
                    ImGui::TextWrapped("CAW will use: %s", csShownExe.empty() ? "(no Csound found - Browse for a csound.exe)" : csShownExe.c_str());
                    if (!csTestResult.empty()) ImGui::TextWrapped("%s", csTestResult.c_str());
                }
                if (g_langSc) {
                    ImGui::Spacing();
                    row("SuperCollider language (sclang)");
                    if (g_scEngine.embedded()) ImGui::BeginDisabled();
                    ImGui::SetNextItemWidth(S(330));
                    if (inputStr("##sc_sclang", g_scLangPath, 0)) saveScLangPath();
                    ImGui::SameLine();
                    if (ImGui::Button("Browse##scsclang")) {
                        const auto path = plat::chooseFile(false, "Choose SuperCollider language", "SuperCollider language", plat::isWindows ? std::vector<std::string>{"exe"} : std::vector<std::string>{}, "");
                        if (!path.empty()) { g_scLangPath = path; saveScLangPath(); }
                    }
                    if (g_scEngine.embedded()) ImGui::EndDisabled();
                    ImGui::TextDisabled(plat::isWindows ? "Choose sclang.exe from the CAW SuperCollider build. CAW embeds libscsynth and shares its PortAudio output with Csound and PD." : "Choose sclang from CAW's SuperCollider build (~/.caw_deps/supercollider/runtime-x64/SuperCollider/sclang). A normal SuperCollider install does not work.");
                    row("SuperCollider synthesis library");
                    if (g_scEngine.embedded()) ImGui::BeginDisabled();
                    ImGui::SetNextItemWidth(S(330));
                    if (inputStr("##sc_synthlib", g_scSynthPath, 0)) saveScSynthPath();
                    ImGui::SameLine();
                    if (ImGui::Button("Browse##scsynthlib")) {
                        const char* extension = plat::isWindows ? "dll" : plat::isMac ? "dylib" : "so";
                        const auto path = plat::chooseFile(false, "Choose libscsynth", "SuperCollider synthesis library", {extension}, "");
                        if (!path.empty()) { g_scSynthPath = path; saveScSynthPath(); }
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Auto##scsynthlib")) { g_scSynthPath.clear(); saveScSynthPath(); }
                    if (g_scEngine.embedded()) ImGui::EndDisabled();
                    ImGui::TextDisabled(plat::isWindows ? "Usually libscsynth.dll beside sclang.exe. Auto finds it in CAW's cached build/runtime folders." : "Usually libscsynth.so / .dylib beside sclang. Auto finds it in ~/.caw_deps/supercollider.");
                }
                if (g_langPd) {
                    static std::string pdTestResult;
                    ImGui::Spacing();
                    row("Pure Data library");
                    if (g_pdEngineOn || g_pdPreview.active()) ImGui::BeginDisabled();
                    ImGui::SetNextItemWidth(S(245));
                    if (inputStr("##pd_library", g_pdLibraryPath, 0)) { savePdLibraryPath(); pdTestResult.clear(); }
                    ImGui::SameLine();
                    if (ImGui::Button("Browse##pdlib")) {
                        const auto path = plat::chooseFile(false, "Choose libpd library", "Library", plat::isWindows ? std::vector<std::string>{"dll"} : plat::isMac ? std::vector<std::string>{"dylib"} : std::vector<std::string>{"so"}, "");
                        if (!path.empty()) { g_pdLibraryPath = path; savePdLibraryPath(); pdTestResult.clear(); }
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Test##pdlib")) {
                        std::string error;
                        pdTestResult = testPdLibrary(error) ? "Library test passed." : "Library test failed: " + error;
                        logLine("[caw] " + pdTestResult);
                    }
                    if (g_pdEngineOn || g_pdPreview.active()) ImGui::EndDisabled();
                    ImGui::TextDisabled("Select the libpd library. The test checks loading, symbols and a test patch.");
                    if (!pdTestResult.empty()) ImGui::TextWrapped("%s", pdTestResult.c_str());
                }
                row("MP3 encoder");
                ImGui::TextDisabled("Automatic: native encoder, bundled FFmpeg, or FFmpeg on PATH.");
#ifdef CAW_VST3
                ImGui::Spacing();
                ImGui::TextColored(head, "VST3 PLUGINS");
                {
                    const auto plugins = vstui::catalogSnapshot();
                    std::set<std::string> bundles;
                    for (const auto& info : plugins) bundles.insert(info.path);
                    const bool scanDone = vstui::catalog().done;
                    if (!scanDone && plugins.empty())
                        ImGui::TextDisabled("Scanning the VST3 folders...");
                    else
                        ImGui::TextDisabled("%d plugin%s in %d .vst3 file%s.", (int)plugins.size(), plugins.size() == 1 ? "" : "s",
                                            (int)bundles.size(), bundles.size() == 1 ? "" : "s");
                }
                if (ImGui::Button("Scan VST3 plugins##vstscan")) {
                    // A scan already done is restarted; the very first one runs from scratch.
                    if (vstui::catalog().done) vstui::startScan(true); else vstui::startScan();
                }
                ImGui::SameLine();
                if (ImGui::Button("Add folder...##vstaddfolder")) {
                    const auto dir = plat::chooseFolder("Choose a VST3 folder");
                    if (!dir.empty()) {
                        auto dirs = caw::vst3ExtraDirs();
                        if (std::find(dirs.begin(), dirs.end(), dir) == dirs.end()) {
                            dirs.push_back(dir);
                            caw::setVst3ExtraDirs(dirs);
                        }
                        if (vstui::catalog().done) vstui::startScan(true); else vstui::startScan();
                    }
                }
                ImGui::TextDisabled("The standard VST3 folders are always scanned. Add any folder that holds .vst3 files or bundles.");
                {
                    auto dirs = caw::vst3ExtraDirs();
                    int removeAt = -1;
                    for (size_t i = 0; i < dirs.size(); ++i) {
                        ImGui::PushID((int)i);
                        ImGui::SetNextItemWidth(S(330));
                        inputStr("##vstdir", dirs[i], ImGuiInputTextFlags_ReadOnly);
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Remove##vstdir")) removeAt = (int)i;
                        ImGui::PopID();
                    }
                    if (removeAt >= 0) {
                        dirs.erase(dirs.begin() + removeAt);
                        caw::setVst3ExtraDirs(dirs);
                        if (vstui::catalog().done) vstui::startScan(true); else vstui::startScan();
                    }
                }
#endif
                ImGui::EndTabItem();
            }

            // ---------------------------------------------------------- Editor
            if (ImGui::BeginTabItem("Editor", nullptr, g_settingsGoto == 3 ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::TextColored(head, "PROGRAM INTERFACE");
                row("Program font size");
                ImGui::SliderFloat("##program_font_size", &g_proj.cs.programFontSize, 12.f, 26.f, "%.0f px");
                ImGui::TextColored(head, "CODE EDITOR");
                row("Code font size");
                ImGui::SliderFloat("##editor_font_size", &g_proj.cs.editorFontSize, 10.f, 30.f, "%.0f px");
                row("Font style");
                const char* editorStyles[] = {"Regular", "Bold", "Italic"};
                g_proj.cs.editorFontStyle = std::min(2, std::max(0, g_proj.cs.editorFontStyle));
                if (caw_ui::beginCombo("##editor_font_style", editorStyles[g_proj.cs.editorFontStyle])) {
                    for (int i = 0; i < 3; ++i)
                        if (ImGui::Selectable(editorStyles[i], g_proj.cs.editorFontStyle == i)) g_proj.cs.editorFontStyle = i;
                    ImGui::EndCombo();
                }
                ImGui::TextDisabled("Source is syntax-highlighted live while you edit.");
                ImGui::TextColored(head, "PLUGIN WINDOWS");
                if (ImGui::Checkbox("Windows compatibility scaling (all VST editors)", &vstui::g_editorSystemScaling))
                    vstui::applyEditorSystemScaling(g_proj, vstui::g_editorSystemScaling);   // only the windows are recreated: patches and sound keep running
                if (ImGui::IsItemHovered()) helpTip("General for every VST / VSTi editor: let Windows scale the plugin window (bitmap scaling). Turn off if an editor is cropped, draws blurry or mouse clicks land on the wrong knob. Changing it reopens the visible editors.");
                ImGui::EndTabItem();
            }

            // ---------------------------------------------------------- Advanced: the raw Csound options + header
            if (g_langCsound && ImGui::BeginTabItem("Advanced", nullptr, g_settingsGoto == 4 ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::TextColored(head, "CSOUND OPTIONS + HEADER (type here)");
                ImGui::TextDisabled("Everything on the Audio tab is also written here. Type any Csound flag (a line starting with -) or a header value.");
                static std::string text;
                static bool editing = false;
                if (!editing) text = engineSettingsToText(s);
                const ImVec2 boxSize(-FLT_MIN, S(230));
                if (inputMulti("##engine_text", text, boxSize, 0)) applyEngineText(s, text);
                editing = ImGui::IsItemActive();
                const std::string problems = engineTextProblems(text);
                if (!problems.empty()) ImGui::TextColored(ImVec4(0.9f, 0.4f, 0.3f, 1.f), "%s", problems.c_str());
                const std::string effective = s.options.empty() ? defaultOptions(s) : s.options;
                if (effective.find("-odac") == std::string::npos && effective.find("-o") == std::string::npos)
                    ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.3f, 1.f), "No -odac in the options: Csound will not play to the sound card.");
                ImGui::TextDisabled(
                    "Options: any Csound flag, e.g.  -odac -+rtaudio=portaudio -b1024 -B4096 -d\n"
                    "sr / ksmps / kr   sample rate, samples per control period (kr = sr / ksmps)\n"
                    "nchnls / nchnls_i number of output / input channels\n"
                    "0dbfs             value of digital full scale (1 = floating point -1..1)\n"
                    "A4                tuning of A4 in Hz (440 default)\n"
                    "-b N / -B N       software / hardware buffer in sample frames; -odacN picks the output device");
                ImGui::EndTabItem();
            }

            // ---------------------------------------------------------- Files: project media references
            if (ImGui::BeginTabItem("Files", nullptr, g_settingsGoto == 5 ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::TextColored(head, "PROJECT FILES");
                ImGui::TextWrapped("File stores named references. CAW saves each path but does not copy the file.");
                ImGui::Spacing();
                ImGui::TextDisabled("File storage");
                {   // one combo, the "FX only" style the VSTe audio-out mode uses: where CAW saves the files it creates
                    static const char* storeModes[] = {"CAW folder (user directory)", "Inside the project folder"};
                    int storeMode = g_renderInProjectFolder ? 1 : 0;
                    if (caw_ui::combo("##file_storage", &storeMode, storeModes, 2))
                        g_renderInProjectFolder = storeMode == 1;
                    if (ImGui::IsItemHovered())
                        helpTip("Pick where CAW saves the files it creates (renders and other exports). Each kind gets its own folder inside exports.");
                }
                ImGui::Spacing();
                if (ImGui::Button("Open File pool")) g_audioPoolOpen = true;
                ImGui::SameLine();
                if (ImGui::Button("Open Includes")) g_includePoolOpen = true;
                ImGui::SameLine();
                ImGui::TextDisabled("%zu file(s), %zu include(s)", g_proj.audioPool.size(), g_proj.includes.size());
                ImGui::Separator();
                if (g_proj.audioPool.empty() && g_proj.includes.empty()) {
                    ImGui::TextDisabled("No files or includes in this project yet.");
                } else {
                    ImGui::BeginChild("##settings_files_list", ImVec2(0, 0), true);
                    for (const AudioAsset& asset : g_proj.audioPool) {
                        std::error_code ec;
                        const bool exists = !asset.path.empty() && std::filesystem::exists(std::filesystem::path(asset.path), ec);
                        ImGui::TextColored(exists ? ImVec4(0.55f, 0.85f, 0.60f, 1.f) : ImVec4(0.95f, 0.55f, 0.35f, 1.f),
                                           "%s", exists ? "Available" : "Missing");
                        ImGui::SameLine();
                        ImGui::Text("%s", asset.name.c_str());
                        ImGui::Indent(S(18));
                        ImGui::TextWrapped("%s", asset.path.c_str());
                        if (!exists) ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.35f, 1.f), "File not found on this computer");
                        ImGui::Unindent(S(18));
                    }
                    for (const IncludeAsset& asset : g_proj.includes) {
                        std::error_code ec;
                        const bool exists = !asset.path.empty() && std::filesystem::exists(std::filesystem::path(asset.path), ec);
                        ImGui::TextColored(exists ? ImVec4(0.55f, 0.85f, 0.60f, 1.f) : ImVec4(0.95f, 0.55f, 0.35f, 1.f),
                                           "%s", exists ? "Available" : "Missing");
                        ImGui::SameLine();
                        ImGui::Text("%s  (%s)", asset.name.c_str(), asset.score ? "Score include" : "Orchestra include");
                        ImGui::Indent(S(18));
                        ImGui::TextWrapped("%s", asset.path.c_str());
                        if (!exists) ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.35f, 1.f), "File not found on this computer");
                        ImGui::Unindent(S(18));
                    }
                    ImGui::EndChild();
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
            g_settingsGoto = -1;
        }
    }
    ImGui::End();
}
#include "app.h"
void drawUdoPool() {
    if (!g_udoPoolOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(920), S(600)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(S(220), S(100)), ImGuiCond_FirstUseEver);
    bool open = g_udoPoolOpen;
    winMaxPrepareT("UDO");
    if (ImGui::Begin("UDO", &open, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("UDO");
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) g_textEditorFocused = true;
        ImGui::TextDisabled("Project-wide Csound opcodes, available to every instrument.");
        if (ImGui::Button("Add UDO template")) {
            const auto entries = projectUdoEntries();
            std::set<std::string> used;
            for (const UdoPoolEntry& entry : entries) used.insert(entry.name);
            std::string name = "MyUDO";
            for (int n = 2; used.count(name); ++n) name = "MyUDO" + std::to_string(n);
            if (!g_proj.udoCode.empty() && g_proj.udoCode.back() != '\n') g_proj.udoCode.push_back('\n');
            g_proj.udoCode += "\nopcode " + name + ", a, a\naIn xin\nxout aIn\nendop\n";
            scanUserOpcodes(g_proj.udoCode);
            g_udoPoolSelected = (int)projectUdoEntries().size() - 1;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Select a name to edit only that opcode.");
        ImGui::Separator();

        const std::vector<UdoPoolEntry> entries = projectUdoEntries();
        if (entries.empty()) g_udoPoolSelected = -1;
        else if (g_udoPoolSelected < 0 || g_udoPoolSelected >= (int)entries.size()) g_udoPoolSelected = 0;
        ImGui::BeginChild("##udo_name_list", ImVec2(S(g_udoSidebarWidth), 0), true);
        ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "UDO NAMES");
        ImGui::Separator();
        if (entries.empty()) {
            ImGui::TextWrapped("No UDOs found yet. Add a template to get started.");
        } else {
            for (size_t i = 0; i < entries.size(); ++i) {
                ImGui::PushID((int)i);
                if (ImGui::Selectable(entries[i].name.c_str(), g_udoPoolSelected == (int)i, ImGuiSelectableFlags_SpanAllColumns))
                    g_udoPoolSelected = (int)i;
                ImGui::TextDisabled("%s <- %s", entries[i].outputs.c_str(), entries[i].inputs.c_str());
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        poolSplitter("##udo_splitter", g_udoSidebarWidth);
        ImGui::BeginChild("##udo_source", ImVec2(0, 0), false);
        if (g_udoPoolSelected >= 0 && g_udoPoolSelected < (int)entries.size()) {
            const UdoPoolEntry& selected = entries[(size_t)g_udoPoolSelected];
            ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "%s", selected.name.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s <- %s", selected.outputs.c_str(), selected.inputs.c_str());
            ImGui::Separator();
            std::string source = selected.source;
            const bool hasTrailingNewline = !source.empty() && source.back() == '\n';
            const int style = std::min(2, std::max(0, g_proj.cs.editorFontStyle));
            if (g_codeFonts[style]) ImGui::PushFont(g_codeFonts[style]);
            ImGui::SetWindowFontScale(g_proj.cs.editorFontSize / g_proj.cs.programFontSize);
            const int editorKey = -200001 - g_udoPoolSelected;
            if (codeEditorBody(g_codeEditors, editorKey, source, 0.f, 0, false)) {
                if (hasTrailingNewline && (source.empty() || source.back() != '\n')) source.push_back('\n');
                g_proj.udoCode.replace(selected.begin, selected.end - selected.begin, source);
                scanUserOpcodes(g_proj.udoCode);
            }
            ImGui::SetWindowFontScale(1.f);
            if (g_codeFonts[style]) ImGui::PopFont();
        } else {
            ImGui::TextDisabled("Add a UDO template to get started.");
        }
        ImGui::EndChild();
    }
    ImGui::End();
    g_udoPoolOpen = open;
}
#include "app.h"
void drawInstrPool() {
    if (!g_instrPoolOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(920), S(600)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(S(220), S(100)), ImGuiCond_FirstUseEver);
    bool open = g_instrPoolOpen;
    winMaxPrepareT("Instrument pool");
    if (ImGui::Begin("Instrument pool", &open, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Instrument pool");
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) g_textEditorFocused = true;
        ImGui::TextDisabled("Project-wide instr definitions. Schedule them from clip code; use names distinct from clips.");
        if (ImGui::Button("Add instrument template")) {
            std::set<std::string> used;
            for (const std::string& source : g_proj.instrPool) used.insert(poolInstrName(source));
            for (const Track& t : g_proj.tracks) for (const Clip& c : t.clips) used.insert(c.name);
            std::string name = "PoolInstr";
            for (int n = 2; used.count(name); ++n) name = "PoolInstr" + std::to_string(n);
            g_proj.instrPool.push_back("instr " + name + "\n; Add Csound code here\nendin\n");
            g_instrPoolSelected = (int)g_proj.instrPool.size() - 1;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Select an instrument to edit it.");
        ImGui::Separator();
        if (g_proj.instrPool.empty()) g_instrPoolSelected = -1;
        else if (g_instrPoolSelected < 0 || g_instrPoolSelected >= (int)g_proj.instrPool.size()) g_instrPoolSelected = 0;
        ImGui::BeginChild("##instr_name_list", ImVec2(S(g_instrSidebarWidth), 0), true);
        ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "INSTRUMENTS");
        ImGui::Separator();
        for (size_t i = 0; i < g_proj.instrPool.size(); ++i) {
            ImGui::PushID((int)i);
            const std::string name = poolInstrName(g_proj.instrPool[i]);
            if (ImGui::Selectable(name.c_str(), g_instrPoolSelected == (int)i, ImGuiSelectableFlags_SpanAllColumns))
                g_instrPoolSelected = (int)i;
            ImGui::PopID();
        }
        ImGui::EndChild();
        poolSplitter("##instr_splitter", g_instrSidebarWidth);
        ImGui::BeginChild("##instr_source", ImVec2(0, 0), false);
        if (g_instrPoolSelected >= 0 && g_instrPoolSelected < (int)g_proj.instrPool.size()) {
            const int idx = g_instrPoolSelected;
            const std::string name = poolInstrName(g_proj.instrPool[(size_t)idx]);
            ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "%s", name.c_str());
            ImGui::SameLine();
            if (ImGui::Button("Remove instrument")) {
                g_proj.instrPool.erase(g_proj.instrPool.begin() + idx);
                g_instrPoolSelected = -1;
                g_codeEditors.clear();
            } else {
                ImGui::Separator();
                const int style = std::min(2, std::max(0, g_proj.cs.editorFontStyle));
                if (g_codeFonts[style]) ImGui::PushFont(g_codeFonts[style]);
                ImGui::SetWindowFontScale(g_proj.cs.editorFontSize / g_proj.cs.programFontSize);
                (void)codeEditorBody(g_codeEditors, -300001 - idx, g_proj.instrPool[(size_t)idx], 0.f, 0, false);
                ImGui::SetWindowFontScale(1.f);
                if (g_codeFonts[style]) ImGui::PopFont();
            }
        } else ImGui::TextDisabled("Add an instrument template to get started.");
        ImGui::EndChild();
    }
    ImGui::End();
    g_instrPoolOpen = open;
}
#include "app.h"
void drawAudioPool() {
    if (!g_audioPoolOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(820), S(540)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(S(260), S(120)), ImGuiCond_FirstUseEver);
    bool open = g_audioPoolOpen;
    winMaxPrepareT("File pool");
    if (ImGui::Begin("File pool", &open, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("File pool");
        if (ImGui::Button("Add file")) {
            const std::string picked = chooseAudioPath();
            if (!picked.empty()) {
                std::error_code ec;
                std::filesystem::path p = std::filesystem::absolute(std::filesystem::path(picked), ec);
                if (ec) p = std::filesystem::path(picked);
                std::string name = p.filename().string();
                if (name.empty()) name = "File";
                const auto samePath = std::find_if(g_proj.audioPool.begin(), g_proj.audioPool.end(),
                    [&](const AudioAsset& a) { return a.path == p.string(); });
                if (samePath != g_proj.audioPool.end()) {
                    g_audioPoolSelected = (int)std::distance(g_proj.audioPool.begin(), samePath);
                } else {
                    g_proj.audioPool.push_back({name, p.string()});
                    g_audioPoolSelected = (int)g_proj.audioPool.size() - 1;
                }
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Files stay on disk. Refer to their names with cawfile in code.");
        ImGui::Separator();

        if (g_proj.audioPool.empty()) g_audioPoolSelected = -1;
        else if (g_audioPoolSelected < 0 || g_audioPoolSelected >= (int)g_proj.audioPool.size()) g_audioPoolSelected = 0;
        ImGui::BeginChild("##audio_list", ImVec2(S(g_audioSidebarWidth), 0), true);
        ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "FILES");
        ImGui::Separator();
        if (g_proj.audioPool.empty()) {
            ImGui::TextWrapped("Add a file to see it here.");
        } else {
            for (size_t i = 0; i < g_proj.audioPool.size(); ++i) {
                const AudioAsset& asset = g_proj.audioPool[i];
                std::error_code ec;
                const bool exists = !asset.path.empty() && std::filesystem::exists(std::filesystem::path(asset.path), ec);
                ImGui::PushID((int)i);
                if (ImGui::Selectable(asset.name.c_str(), g_audioPoolSelected == (int)i, ImGuiSelectableFlags_SpanAllColumns))
                    g_audioPoolSelected = (int)i;
                ImGui::TextColored(exists ? ImVec4(0.55f, 0.85f, 0.60f, 1.f) : ImVec4(0.95f, 0.52f, 0.35f, 1.f),
                                   "%s", exists ? "Available" : "Missing");
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        poolSplitter("##audio_splitter", g_audioSidebarWidth);
        ImGui::BeginChild("##audio_details", ImVec2(0, 0), false);

        if (g_audioPoolSelected >= 0 && g_audioPoolSelected < (int)g_proj.audioPool.size()) {
            AudioAsset& asset = g_proj.audioPool[(size_t)g_audioPoolSelected];
            ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "SELECTED FILE");
            ImGui::Separator();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Name");
            ImGui::SameLine(S(80));
            ImGui::SetNextItemWidth(std::max(S(80), std::min(S(360), ImGui::GetContentRegionAvail().x - S(120))));
            inputStr("##audio_pool_name", asset.name, 0);
            if (ImGui::Button("Change file...")) {
                const std::string picked = chooseAudioPath();
                if (!picked.empty()) {
                    std::error_code ec;
                    const std::filesystem::path absolute = std::filesystem::absolute(std::filesystem::path(picked), ec);
                    asset.path = (ec ? std::filesystem::path(picked) : absolute).string();
                }
            }
            ImGui::TextDisabled("File path");
            ImGui::TextWrapped("%s", asset.path.c_str());
            ImGui::Spacing();
            ImGui::TextWrapped("Sfile cawfile \"%s\"", asset.name.c_str());
            if (ImGui::Button("Remove from list")) {
                g_proj.audioPool.erase(g_proj.audioPool.begin() + g_audioPoolSelected);
                if (g_proj.audioPool.empty()) g_audioPoolSelected = -1;
                else g_audioPoolSelected = std::min(g_audioPoolSelected, (int)g_proj.audioPool.size() - 1);
            }
        } else {
            ImGui::TextDisabled("Select a file on the left, or add one.");
        }
        ImGui::EndChild();
    }
    ImGui::End();
    g_audioPoolOpen = open;
}
#include "app.h"
void drawOrchestraPool() {
    if (!g_orchestraOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(850), S(560)), ImGuiCond_FirstUseEver);
    bool open = g_orchestraOpen;
    winMaxPrepareT("Orchestra");
    if (ImGui::Begin("Orchestra", &open, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Orchestra");
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) g_textEditorFocused = true;
        ImGui::TextDisabled("PROJECT ORCHESTRA");
        ImGui::TextDisabled("Global variables, tables and orchestra code shared by every clip.");
        ImGui::Separator();
        const int style = std::min(2, std::max(0, g_proj.cs.editorFontStyle));
        if (g_codeFonts[style]) ImGui::PushFont(g_codeFonts[style]);
        ImGui::SetWindowFontScale(g_proj.cs.editorFontSize / g_proj.cs.programFontSize);
        (void)codeEditorBody(g_codeEditors, -400001, g_proj.orchestraCode, 0.f, 0, false);
        ImGui::SetWindowFontScale(1.f);
        if (g_codeFonts[style]) ImGui::PopFont();
    }
    ImGui::End();
    g_orchestraOpen = open;
}
#include "app.h"
void drawIncludePool() {
    if (!g_includePoolOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(860), S(560)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(S(280), S(130)), ImGuiCond_FirstUseEver);
    bool open = g_includePoolOpen;
    winMaxPrepareT("Includes");
    if (ImGui::Begin("Includes", &open, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Includes");
        if (ImGui::Button("Add include...")) {
            const std::string picked = chooseIncludePath();
            if (!picked.empty()) {
                std::error_code ec;
                std::filesystem::path p = std::filesystem::absolute(std::filesystem::path(picked), ec);
                if (ec) p = std::filesystem::path(picked);
                const auto samePath = std::find_if(g_proj.includes.begin(), g_proj.includes.end(),
                    [&](const IncludeAsset& a) { return a.path == p.string(); });
                if (samePath != g_proj.includes.end()) {
                    g_includeSelected = (int)std::distance(g_proj.includes.begin(), samePath);
                } else {
                    std::string ext = p.extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                    g_proj.includes.push_back({p.filename().string(), p.string(), ext == ".sco"});
                    g_includeSelected = (int)g_proj.includes.size() - 1;
                }
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled(".udo / .txt files default to Orchestra; .sco files default to Score.");
        ImGui::Separator();

        if (g_proj.includes.empty()) g_includeSelected = -1;
        else if (g_includeSelected < 0 || g_includeSelected >= (int)g_proj.includes.size()) g_includeSelected = 0;
        ImGui::BeginChild("##include_list", ImVec2(S(g_includeSidebarWidth), 0), true);
        ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "INCLUDED FILES");
        ImGui::Separator();
        if (g_proj.includes.empty()) {
            ImGui::TextWrapped("Add a .udo, .sco, or .txt file.");
        } else {
            for (size_t i = 0; i < g_proj.includes.size(); ++i) {
                const IncludeAsset& asset = g_proj.includes[i];
                std::error_code ec;
                const bool exists = !asset.path.empty() && std::filesystem::exists(std::filesystem::path(asset.path), ec);
                ImGui::PushID((int)i);
                if (ImGui::Selectable(asset.name.c_str(), g_includeSelected == (int)i, ImGuiSelectableFlags_SpanAllColumns))
                    g_includeSelected = (int)i;
                ImGui::TextDisabled("%s · %s", asset.score ? "Score" : "Orchestra", exists ? "Available" : "Missing");
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        poolSplitter("##include_splitter", g_includeSidebarWidth);
        ImGui::BeginChild("##include_details", ImVec2(0, 0), false);
        if (g_includeSelected >= 0 && g_includeSelected < (int)g_proj.includes.size()) {
            IncludeAsset& asset = g_proj.includes[(size_t)g_includeSelected];
            ImGui::TextColored(ImVec4(0.95f, 0.60f, 0.20f, 1.f), "%s", asset.name.c_str());
            ImGui::Separator();
            ImGui::TextDisabled("Full path");
            ImGui::TextWrapped("%s", asset.path.c_str());
            ImGui::Spacing();
            ImGui::TextUnformatted("Csound section");
            ImGui::SameLine();
            int section = asset.score ? 1 : 0;
            if (comboFit(S(160), "##include_section", &section, "Orchestra\0Score\0")) asset.score = section == 1;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Orchestra includes are emitted inside <CsInstruments>; score includes are emitted inside <CsScore>.");
            if (asset.score) ImGui::TextDisabled("Score includes should omit an `e` terminator; CAW closes the generated score.");
            if (ImGui::Button("Change file...")) {
                const std::string picked = chooseIncludePath();
                if (!picked.empty()) {
                    std::error_code ec;
                    const std::filesystem::path p = std::filesystem::absolute(std::filesystem::path(picked), ec);
                    asset.path = (ec ? std::filesystem::path(picked) : p).string();
                    asset.name = std::filesystem::path(asset.path).filename().string();
                    std::string ext = std::filesystem::path(asset.path).extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                    asset.score = ext == ".sco";
                }
            }
            ImGui::SameLine();
            const bool remove = ImGui::Button("Remove from list");
            Clip* clip = selectedClip();
            ImGui::Separator();
            ImGui::TextWrapped("Generated as: #include \"%s\"", std::filesystem::path(asset.path).generic_string().c_str());
            if (clip) ImGui::TextDisabled("Applies to the project, including clip %s.", clip->name.c_str());
            if (remove) {
                g_proj.includes.erase(g_proj.includes.begin() + g_includeSelected);
                if (g_proj.includes.empty()) g_includeSelected = -1;
                else g_includeSelected = std::min(g_includeSelected, (int)g_proj.includes.size() - 1);
            }
        } else {
            ImGui::TextDisabled("Select an include on the left, or add a file.");
        }
        ImGui::EndChild();
    }
    ImGui::End();
    g_includePoolOpen = open;
}
#include "app.h"
void drawMasterFxWindow();   // defined below the clip editors (called from the window batch)
#include "app.h"
void drawMasterFxWindow() {
    if (!g_masterFxOpen) return;
    ImGui::SetNextWindowSize(ImVec2(S(680), S(460)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(S(320), S(120)), ImGuiCond_FirstUseEver);
    bool open = g_masterFxOpen;
    winMaxPrepareT("Master FX###master_fx");
    if (ImGui::Begin("Master FX###master_fx", &open, ImGuiWindowFlags_NoCollapse)) {
        winMaxTitleButtonT("Master FX###master_fx");
        ImGui::TextColored(ImVec4(1.f, .66f, .20f, 1.f), "MASTER FX");
        ImGui::SameLine();
        ImGui::TextDisabled("effects in order on the master mix (after every engine, before the master gain)");
        if (ImGui::IsItemHovered()) helpTip("Load effects top to bottom: the signal flows 1 -> 2 -> ... The checkbox bypasses an effect (the order is kept), III opens its editor, - removes it. Works while the engine plays. Runs on CAW's audio streams; a command-line Csound keeps its own output.");
        const auto snapshot = masterfx::rack().view();
#ifdef CAW_VST3
        vstui::startScan();   // the catalog is the same one the VSTe panel scans; without this the list would be empty
#endif
        const auto plugins = vstui::catalogSnapshot();
        const bool scanDone = vstui::catalog().done;
        // Like the VSTe inserts: only the lines in use are shown (line 1 is always there), + adds the next one.
        int loaded = 0;
        for (int i = 0; i < masterfx::kSlots; ++i) if (snapshot[(size_t)i].loaded || !snapshot[(size_t)i].name.empty()) loaded = i + 1;
        static int wantRows = 1;
        const int rows = std::min(masterfx::kSlots, std::max(1, std::max(wantRows, loaded)));
        for (int i = 0; i < rows; ++i) {
            ImGui::PushID(i);
            const masterfx::SlotView& sv = snapshot[(size_t)i];
            bool on = sv.on && sv.loaded;
            if (!sv.loaded) ImGui::BeginDisabled();
            if (ImGui::Checkbox("##mfx_on", &on)) masterfx::rack().setOn(i, on);   // off = bypassed, the chain keeps its order
            if (!sv.loaded) ImGui::EndDisabled();
            if (ImGui::IsItemHovered()) helpTip("Turn this effect on / off (bypass). The chain order is kept; works while the engine plays.");
            ImGui::SameLine();
            if (ImGui::SmallButton("-##mfx_remove")) {   // remove: the slot is freed, the chain order closes the gap, the row disappears
                masterfx::rack().clear(i);
                wantRows = std::max(1, rows - 1);
            }
            if (ImGui::IsItemHovered()) helpTip("Remove this effect from the master chain (the row disappears).");
            ImGui::SameLine();
            ImGui::TextDisabled("%d", i + 1);
            ImGui::SameLine();
            const std::string current = sv.name.empty() ? "(empty) - choose an effect..." : sv.name;
            ImGui::SetNextItemWidth(std::max(S(160), ImGui::GetContentRegionAvail().x - (sv.loaded ? S(48) : S(8))));
            if (caw_ui::beginCombo("##mfx_pick", current.c_str())) {
                static char filter[128] = "";
                if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                if (ImGui::InputTextWithHint("##mfx_filter", "search...", filter, sizeof filter)) {}
                std::string low = filter;
                for (char& ch : low) ch = (char)std::tolower((unsigned char)ch);
                if (!scanDone) ImGui::TextDisabled("Scanning plugin types...");
                int visible = 0;
                for (const caw::PluginInfo& info : plugins) {
                    if (info.kind == 1) continue;   // effects only: an instrument on the master would just drone
                    std::string low2 = info.name;
                    for (char& ch : low2) ch = (char)std::tolower((unsigned char)ch);
                    if (!low.empty() && low2.find(low) == std::string::npos) continue;
                    ++visible;
                    const std::string rowId = "##mfxrow" + info.path + "##" + info.classId;
                    if (ImGui::Selectable((info.name + rowId).c_str(), info.path == sv.path && info.classId == sv.classId)) {
                        const std::string err = masterfx::rack().load(i, info.path, info.classId, info.name, (double)g_proj.cs.sr, 4096);
                        if (!err.empty()) logLine("[caw] Master FX slot " + std::to_string(i + 1) + ": " + info.name + " failed: " + err);
                        else logLine("[caw] Master FX slot " + std::to_string(i + 1) + ": " + info.name);
                        ImGui::CloseCurrentPopup();
                    }
                }
                if (scanDone && visible == 0) ImGui::TextDisabled("No effects match.");
                ImGui::EndCombo();
            }
            if (sv.loaded) {
                ImGui::SameLine();
                if (ImGui::SmallButton(sv.editorVisible ? "III*" : "III")) {   // open the effect's editor window (the * marks an editor that is already open)
                    std::string err;
                    if (!masterfx::rack().showEditor(i, sv.name + " (Master FX " + std::to_string(i + 1) + ")", err)) logLine("[caw] Master FX editor: " + err);
                }
                if (ImGui::IsItemHovered()) helpTip("Open this effect's editor window.");
            }
            ImGui::PopID();
        }
        if (rows < masterfx::kSlots) {
            if (ImGui::SmallButton("+##mfx_add")) wantRows = rows + 1;   // the next line, like "+" under the VSTe inputs
            if (ImGui::IsItemHovered()) helpTip("Add another effect to the master chain, up to 8.");
            ImGui::SameLine();
        }
        ImGui::TextDisabled("%d / %d", loaded, masterfx::kSlots);
    }
    ImGui::End();
    g_masterFxOpen = open;
}
#include "app.h"
float helpPanelHeight() { return g_helpOn ? S(66) : 0.f; }
#include "app.h"
void drawHelpPanel() {
    if (!g_helpOn) return;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.11f, 0.14f, 1.f));
    ImGui::BeginChild("##helppanel", ImVec2(0, helpPanelHeight()), false);
    ImGui::SetCursorPos(ImVec2(S(8), S(3)));
    ImGui::PushTextWrapPos(0.f);
    if (g_helpShown.empty()) ImGui::TextColored(ImVec4(0.55f, 0.58f, 0.65f, 1.f), "Hover over a control for help.");
    else ImGui::TextUnformatted(g_helpShown.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}
#include "app.h"

#include "app.h"
// ---- Edit > Key commands...: every CAW shortcut in one list. Click a key and press the new
// combination; Esc cancels, Backspace / Del clears it. Saved for this computer (~/.caw_keys).
void drawKeyEditor() {
    if (!g_keyEditorOpen) return;
    static int listening = -1;
    ImGui::SetNextWindowSize(ImVec2(S(520), S(560)), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Key commands###caw_keys", &g_keyEditorOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    static char filter[64] = "";
    ImGui::SetNextItemWidth(S(220)); ImGui::InputTextWithHint("##key_filter", "search", filter, sizeof filter);
    ImGui::SameLine();
    if (ImGui::Button("Reset all")) { for (size_t i = 0; i < keys::table().size(); ++i) keys::table()[i] = keys::defs()[i].def; keys::save(); }
    ImGui::Separator();
    std::string f = filter; for (char& c : f) c = (char)std::tolower((unsigned char)c);
    // the new combination while listening
    if (listening >= 0) {
        ImGuiIO& io = ImGui::GetIO();
        for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
            const ImGuiKey key = (ImGuiKey)k;
            if (key == ImGuiKey_LeftCtrl || key == ImGuiKey_RightCtrl || key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift ||
                key == ImGuiKey_LeftAlt || key == ImGuiKey_RightAlt || key == ImGuiKey_LeftSuper || key == ImGuiKey_RightSuper ||
                key == ImGuiKey_ReservedForModCtrl || key == ImGuiKey_ReservedForModShift || key == ImGuiKey_ReservedForModAlt || key == ImGuiKey_ReservedForModSuper ||
                (key >= ImGuiKey_MouseLeft && key <= ImGuiKey_MouseWheelY)) continue;
            if (!ImGui::IsKeyPressed(key, false)) continue;
            if (key == ImGuiKey_Escape && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) { listening = -1; break; }
            keys::Combo c; c.key = key; c.ctrl = io.KeyCtrl; c.shift = io.KeyShift; c.alt = io.KeyAlt;
            if ((key == ImGuiKey_Backspace) && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) c.key = ImGuiKey_None;   // clear
            keys::table()[(size_t)listening] = c;
            keys::save();
            listening = -1;
            break;
        }
    }
    g_vctlKeys = g_vctlKeys || listening >= 0;   // waiting for a combination: no shortcut runs meanwhile
    if (ImGui::BeginTable("##keys_table", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV, ImVec2(-1, -1))) {
        ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthFixed, S(150));
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, S(60));
        ImGui::TableHeadersRow();
        const char* group = "";
        for (size_t i = 0; i < keys::defs().size(); ++i) {
            const keys::Def& d = keys::defs()[i];
            std::string name = d.name; for (char& c : name) c = (char)std::tolower((unsigned char)c);
            if (!f.empty() && name.find(f) == std::string::npos) continue;
            if (std::strcmp(group, d.group) != 0) {
                group = d.group;
                ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextDisabled("%s", group);
            }
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(d.name);
            ImGui::TableNextColumn();
            // a combination used by another command is shown in orange
            bool clash = false;
            const keys::Combo& mine = keys::table()[i];
            for (size_t j = 0; j < keys::table().size() && mine.key != ImGuiKey_None; ++j) {
                const keys::Combo& o = keys::table()[j];
                if (j != i && o.key == mine.key && o.ctrl == mine.ctrl && o.shift == mine.shift && o.alt == mine.alt) clash = true;
            }
            ImGui::PushID((int)i);
            const std::string btn = listening == (int)i ? std::string("press a key...") : keys::text(mine);
            if (clash) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.62f, 0.25f, 1.f));
            if (ImGui::Button(btn.c_str(), ImVec2(-1, 0))) listening = (int)i;
            if (clash) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) helpTip("%s", clash ? "Click, then press the new key combination. Orange: another command uses the same keys."
                                                            : "Click, then press the new key combination (Esc cancels, Backspace clears).");
            ImGui::TableNextColumn();
            if (ImGui::SmallButton("default")) { keys::table()[i] = d.def; keys::save(); }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
    if (!g_keyEditorOpen) listening = -1;
}

#include "app.h"
// ---- console text: what a line looks like in a copy / an export
static std::string consoleLineText(const LogLine& l, bool withClip, bool withTime) {
    std::string s;
    if (withTime && l.playhead >= 0.0) s += "[" + timeText(l.playhead) + "] ";
    if (withClip && !l.clip.empty()) s += l.clip + (l.line > 0 ? ":" + std::to_string(l.line) : std::string()) + "  ";
    return s + l.text;
}
// Lines that pass a filter: kind 0 = what the console shows now, 1 everything, 2 errors only, 3 errors + warnings
static bool consoleLinePasses(const LogLine& l, int kind, const std::string& clip) {
    if (!clip.empty() && l.clip != clip) return false;
    const bool warn = l.text.find("arning") != std::string::npos || l.text.find("WARNING") != std::string::npos;
    if (kind == 0) return l.level >= g_logDetail && (!g_logProblems || l.level == kLogError) && (g_logClip.empty() || l.clip == g_logClip);
    if (kind == 2) return l.level == kLogError;
    if (kind == 3) return l.level == kLogError || warn;
    return true;
}
void consoleCopy(bool allShown) {
    std::string out;
    for (size_t i = 0; i < g_log.size(); ++i) {
        if (allShown ? !consoleLinePasses(g_log[i], 0, std::string()) : !g_logSel.count(i)) continue;
        out += consoleLineText(g_log[i], true, false); out += '\n';
    }
    ImGui::SetClipboardText(out.c_str());
}

// ---- File > Export > Console... (and the console's right-click): which lines, what with them, where
void drawConsoleExport() {
    if (!g_consoleExportOpen) return;
    static int kind = 0; static bool withClip = true, withTime = true, onlySel = false;
    static std::string clip;
    ImGui::SetNextWindowSize(ImVec2(S(420), 0), ImGuiCond_Appearing);
    if (!ImGui::Begin("Export console###caw_console_export", &g_consoleExportOpen, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) { ImGui::End(); return; }
    ImGui::TextDisabled("Which lines");
    ImGui::RadioButton("As the console shows them now (detail + filter)", &kind, 0);
    ImGui::RadioButton("Everything", &kind, 1);
    ImGui::RadioButton("Errors only", &kind, 2);
    ImGui::RadioButton("Errors and warnings", &kind, 3);
    ImGui::Checkbox("Only the selected lines", &onlySel);
    ImGui::SetNextItemWidth(S(220));
    if (caw_ui::beginCombo("##ce_clip", clip.empty() ? "All clips" : clip.c_str())) {
        if (ImGui::Selectable("All clips", clip.empty())) clip.clear();
        for (const Track& t : g_proj.tracks) for (const Clip& c : t.clips) if (ImGui::Selectable(c.name.c_str(), clip == c.name)) clip = c.name;
        ImGui::EndCombo();
    }
    ImGui::Separator();
    ImGui::TextDisabled("Each line with");
    ImGui::Checkbox("the clip name and code line", &withClip);
    ImGui::Checkbox("the timeline time (when it came during play)", &withTime);
    size_t n = 0;
    for (size_t i = 0; i < g_log.size(); ++i) if ((!onlySel || g_logSel.count(i)) && consoleLinePasses(g_log[i], kind, clip)) ++n;
    ImGui::Text("%zu lines", n);
    if (ImGui::Button("Export...", ImVec2(S(120), 0)) && n > 0) {
        std::string path = plat::chooseFile(true, "Export console", "Text file", {"txt", "log"}, "caw_console.txt");
        if (!path.empty()) {
            std::ofstream out(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
            out << "# CAW console - " << (g_projectPath.empty() ? std::string("(unsaved project)") : g_projectPath) << "\n";
            for (size_t i = 0; i < g_log.size(); ++i)
                if ((!onlySel || g_logSel.count(i)) && consoleLinePasses(g_log[i], kind, clip)) out << consoleLineText(g_log[i], withClip, withTime) << '\n';
            logLine(out ? "[caw] Console exported: " + path + " (" + std::to_string(n) + " lines)" : "[caw] Console export failed: " + path);
            g_consoleExportOpen = false;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy", ImVec2(S(80), 0))) {
        std::string o;
        for (size_t i = 0; i < g_log.size(); ++i) if ((!onlySel || g_logSel.count(i)) && consoleLinePasses(g_log[i], kind, clip)) { o += consoleLineText(g_log[i], withClip, withTime); o += '\n'; }
        ImGui::SetClipboardText(o.c_str());
    }
    ImGui::End();
}

#include "app.h"
// ---- Score > Live: the overview score of the project in a window, with the playhead running across
// it while the transport plays - you see where you are in the score as you hear it. The score is
// rebuilt when the project changes (at most twice a second while you edit).
static ImU32 primColor(uint32_t rgba) { return IM_COL32((rgba >> 24) & 255, (rgba >> 16) & 255, (rgba >> 8) & 255, rgba & 255); }
static void drawScorePrims(ImDrawList* dl, const ScorePage& pg, ImVec2 o, float k) {
    auto P = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
    for (const ScorePrim& p : pg.prims) {
        const ImU32 st = primColor(p.stroke), fi = primColor(p.fill);
        const float sw = std::max(0.6f, p.sw * k);
        switch (p.kind) {
        case ScorePrim::Line: if (p.stroke & 255) dl->AddLine(P(p.x, p.y), P(p.w, p.h), st, sw); break;
        case ScorePrim::Rect:
            if (p.fill & 255) dl->AddRectFilled(P(p.x, p.y), P(p.x + p.w, p.y + p.h), fi, p.round ? 3.f * k : 0.f);
            if (p.stroke & 255) dl->AddRect(P(p.x, p.y), P(p.x + p.w, p.y + p.h), st, p.round ? 3.f * k : 0.f, 0, sw);
            break;
        case ScorePrim::Polygon: case ScorePrim::Polyline: {
            std::vector<ImVec2> v;
            for (size_t i = 0; i + 1 < p.pts.size(); i += 2) v.push_back(P(p.pts[i], p.pts[i + 1]));
            if (v.size() < 2) break;
            if (p.kind == ScorePrim::Polygon && (p.fill & 255)) {
                if (primsConvex(v)) dl->AddConvexPolyFilled(v.data(), (int)v.size(), fi);
                else {   // concave (score shapes): a triangle fan from the centre - close enough for a preview
                    ImVec2 c(0, 0); for (const ImVec2& q : v) { c.x += q.x; c.y += q.y; }
                    c.x /= (float)v.size(); c.y /= (float)v.size();
                    for (size_t i = 0; i < v.size(); ++i) dl->AddTriangleFilled(c, v[i], v[(i + 1) % v.size()], fi);
                }
            }
            if (p.stroke & 255) dl->AddPolyline(v.data(), (int)v.size(), st, p.kind == ScorePrim::Polygon ? ImDrawFlags_Closed : 0, sw);
            break;
        }
        case ScorePrim::Circle: case ScorePrim::Ellipse: {
            const ImVec2 c = P(p.x, p.y);
            const float rx = p.w * k, ry = (p.kind == ScorePrim::Ellipse && p.h > 0 ? p.h : p.w) * k;
            if (std::fabs(rx - ry) < 0.5f && std::fabs(p.angle) < 0.01f) {
                if (p.fill & 255) dl->AddCircleFilled(c, rx, fi);
                if (p.stroke & 255) dl->AddCircle(c, rx, st, 0, sw);
            } else {
                const float a = p.angle * 3.14159265f / 180.f, ca = std::cos(a), sa = std::sin(a);
                std::vector<ImVec2> e;   // the ellipse as a polygon (works with every ImGui version)
                for (int i = 0; i < 32; ++i) {
                    const float u = 6.2831853f * (float)i / 32.f, ex = std::cos(u) * rx, ey = std::sin(u) * ry;
                    e.push_back(ImVec2(c.x + ex * ca - ey * sa, c.y + ex * sa + ey * ca));
                }
                if (p.fill & 255) dl->AddConvexPolyFilled(e.data(), (int)e.size(), fi);
                if (p.stroke & 255) dl->AddPolyline(e.data(), (int)e.size(), st, ImDrawFlags_Closed, sw);
            }
            break;
        }
        case ScorePrim::Text: {
            const float size = std::max(5.f, p.size * k);
            ImFont* font = ImGui::GetFont();
            const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, p.text.c_str());
            float x = o.x + p.x * k;
            if (p.anchor == 1) x -= ts.x * 0.5f; else if (p.anchor == 2) x -= ts.x;
            dl->AddText(font, size, ImVec2(x, o.y + p.y * k - size * 0.8f), (p.fill & 255) ? fi : IM_COL32(20, 20, 20, 255), p.text.c_str());
            break;
        }
        }
    }
}

void drawScoreLive() {
    if (!g_scoreLiveOpen) return;
    static std::vector<ScorePage> pages;
    static std::string sig, err;
    static double lastBuild = -10.0;
    static bool follow = true;
    static float zoom = 1.f;
    ImGui::SetNextWindowSize(ImVec2(S(1100), S(640)), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Score - live###caw_score_live", &g_scoreLiveOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    // rebuild when the project changed
    const std::string now = serializeProject(g_proj);
    const double t = ImGui::GetTime();
    if ((now != sig && t - lastBuild > 0.5) || pages.empty()) {
        ScoreRenderOptions opt; opt.detailed = false; opt.spectrum = nullptr; opt.probe = nullptr;
        std::vector<ScorePage> fresh; std::string e;
        if (buildScorePages(g_proj, g_projectPath.empty() ? "Untitled" : std::filesystem::u8path(g_projectPath).stem().u8string(), opt, fresh, e)) { pages = std::move(fresh); err.clear(); }
        else { pages.clear(); err = e; }
        sig = now; lastBuild = t;
    }
    ImGui::Checkbox("Follow playhead", &follow);
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(140)); ImGui::SliderFloat("##live_zoom", &zoom, 0.5f, 4.f, "zoom %.1fx");
    ImGui::SameLine(); ImGui::TextDisabled("%s  -  click the score to move the playhead", g_timelineRun ? "playing" : "stopped");
    if (pages.empty()) { ImGui::TextColored(ImVec4(0.95f, 0.6f, 0.3f, 1.f), "No score: %s", err.c_str()); ImGui::End(); return; }
    const ScorePage& pg = pages.front();
    const ScoreTimeAxis ax = scoreOverviewAxis(g_proj);
    ImGui::BeginChild("##live_canvas", ImVec2(-1, -1), false, ImGuiWindowFlags_HorizontalScrollbar);
    const float availW = ImGui::GetContentRegionAvail().x;
    const float k = availW / (float)pg.w * zoom;
    const ImVec2 size((float)pg.w * k, (float)pg.h * k);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##live_page", size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(o, ImVec2(o.x + size.x, o.y + size.y), IM_COL32(250, 250, 248, 255));
    drawScorePrims(dl, pg, o, k);
    // the playhead on the score
    const double tt = std::max(0.0, std::min(ax.end, g_play));
    const float px = o.x + (float)(ax.left + tt * (ax.right - ax.left) / std::max(1e-6, ax.end)) * k;
    dl->AddRectFilled(ImVec2(px - 1.5f, o.y), ImVec2(px + 1.5f, o.y + size.y), patchmap::liveCol(220));
    dl->AddTriangleFilled(ImVec2(px - 6, o.y), ImVec2(px + 6, o.y), ImVec2(px, o.y + 9), patchmap::liveCol());
    if (ImGui::IsItemClicked(0)) {   // click = move the playhead there
        const double x = (ImGui::GetIO().MousePos.x - o.x) / k;
        seekTimeline(std::max(0.0, std::min(ax.end, (x - ax.left) / (ax.right - ax.left) * ax.end)));
    }
    if (follow && zoom > 1.f && g_timelineRun) ImGui::SetScrollX(std::max(0.f, px - o.x - ImGui::GetWindowWidth() * 0.4f));
    ImGui::EndChild();
    ImGui::End();
}
