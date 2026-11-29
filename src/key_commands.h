#pragma once
// KEY COMMANDS (Edit > Key commands...): every CAW shortcut is an action with a key combination
// the user can change. Saved for this computer in ~/.caw_keys (one "action ctrl shift alt key" per line).
// Code asks keys::pressed(Action::X) instead of testing a fixed key.
#include "imgui.h"
#include <array>
#include <cstdio>
#include <fstream>
#include <string>

namespace keys {

enum class Action {
    Play, Run, GoToStart, Follow,
    ToolSelect, ToolPen, ToolPen2, ToolCut, CutToggle, Join, Align,
    Mute, Solo, UnmuteAll, UnsoloAll,
    Duplicate, Delete, SelectAllDots, Escape,
    Undo, Redo, Save, Open, New, Quit,
    VirtualController, HideAutomation, ShowAutomation, HideMidi, ShowMidi,
    Count
};

struct Combo { ImGuiKey key = ImGuiKey_None; bool ctrl = false, shift = false, alt = false; };
struct Def { const char* id; const char* name; const char* group; Combo def; };

inline const std::array<Def, (size_t)Action::Count>& defs() {
    static const std::array<Def, (size_t)Action::Count> d = {{
        {"play", "Play / stop", "Transport", {ImGuiKey_Space}},
        {"run", "Run clip code", "Transport", {ImGuiKey_Enter, false, false, true}},
        {"start", "Go to start", "Transport", {ImGuiKey_LeftArrow, false, false, true}},
        {"follow", "Follow playhead", "Transport", {ImGuiKey_F}},
        {"tool_select", "Select tool", "Tools", {ImGuiKey_1}},
        {"tool_pen", "Pen 1", "Tools", {ImGuiKey_8}},
        {"tool_pen2", "Pen 2", "Tools", {ImGuiKey_9}},
        {"tool_cut", "Cut tool", "Tools", {ImGuiKey_3}},
        {"cut_toggle", "Cut tool on / off", "Tools", {ImGuiKey_C}},
        {"join", "Join MIDI regions", "Tools", {ImGuiKey_4}},
        {"align", "Align clip starts (Q)", "Tools", {ImGuiKey_Q}},
        {"mute", "Mute selected track", "Tracks", {ImGuiKey_M}},
        {"solo", "Solo selected track", "Tracks", {ImGuiKey_S}},
        {"unmute_all", "Unmute all tracks", "Tracks", {ImGuiKey_M, false, true}},
        {"unsolo_all", "Clear all solos", "Tracks", {ImGuiKey_S, false, true}},
        {"duplicate", "Duplicate selected clips", "Edit", {ImGuiKey_D, true}},
        {"delete", "Delete selection", "Edit", {ImGuiKey_Delete}},
        {"select_dots", "Select all dots of a lane", "Edit", {ImGuiKey_A, true}},
        {"escape", "Clear selection / Select tool", "Edit", {ImGuiKey_Escape}},
        {"undo", "Undo", "Edit", {ImGuiKey_Z, true}},
        {"redo", "Redo", "Edit", {ImGuiKey_Y, true}},
        {"save", "Save", "File", {ImGuiKey_S, true}},
        {"open", "Open project", "File", {ImGuiKey_O, true}},
        {"new", "New project", "File", {ImGuiKey_N, true}},
        {"quit", "Exit", "File", {ImGuiKey_Q, true}},
        {"vctl", "Virtual controller", "View", {ImGuiKey_K, false, false, true}},
        {"hide_auto", "Hide / show all automation lanes", "View", {ImGuiKey_H, false, false, true}},
        {"show_auto", "Show all automation lanes", "View", {ImGuiKey_J, false, false, true}},
        {"hide_midi", "Hide / show all MIDI lanes", "View", {ImGuiKey_M, false, false, true}},
        {"show_midi", "Show all MIDI lanes", "View", {ImGuiKey_N, false, false, true}},
    }};
    return d;
}

inline std::array<Combo, (size_t)Action::Count>& table() {
    static std::array<Combo, (size_t)Action::Count> t = [] { std::array<Combo, (size_t)Action::Count> a{}; for (size_t i = 0; i < a.size(); ++i) a[i] = defs()[i].def; return a; }();
    return t;
}
inline Combo& get(Action a) { return table()[(size_t)a]; }

inline std::string text(const Combo& c) {
    if (c.key == ImGuiKey_None) return "-";
    std::string s;
    if (c.ctrl) s += "Ctrl+";
    if (c.shift) s += "Shift+";
    if (c.alt) s += "Alt+";
    const char* n = ImGui::GetKeyName(c.key);
    return s + (n && *n ? n : "?");
}
inline const char* label(Action a) { static std::array<std::string, (size_t)Action::Count> cache; cache[(size_t)a] = text(get(a)); return cache[(size_t)a].c_str(); }

// The combination is pressed now: exactly these modifiers (Shift+M is not M).
inline bool pressed(Action a, bool repeat = false) {
    const Combo& c = get(a);
    if (c.key == ImGuiKey_None) return false;
    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl != c.ctrl || io.KeyShift != c.shift || io.KeyAlt != c.alt) return false;
    if (ImGui::IsKeyPressed(c.key, repeat)) return true;
    if (c.key == ImGuiKey_Enter && ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, repeat)) return true;
    if (c.key == ImGuiKey_Delete && ImGui::IsKeyPressed(ImGuiKey_Backspace, repeat)) return true;   // Backspace deletes too (as before)
    return false;
}

inline std::string file() {
#ifdef _WIN32
    const char* h = std::getenv("USERPROFILE");
#else
    const char* h = std::getenv("HOME");
#endif
    return h ? std::string(h) + "/.caw_keys" : std::string();
}
inline void save() {
    const std::string f = file(); if (f.empty()) return;
    std::ofstream out(f, std::ios::trunc);
    for (size_t i = 0; i < table().size(); ++i) {
        const Combo& c = table()[i];
        out << defs()[i].id << ' ' << (int)c.key << ' ' << c.ctrl << ' ' << c.shift << ' ' << c.alt << '\n';
    }
}
inline void load() {
    const std::string f = file(); if (f.empty()) return;
    std::ifstream in(f);
    std::string id; int k = 0, ct = 0, sh = 0, al = 0;
    while (in >> id >> k >> ct >> sh >> al)
        for (size_t i = 0; i < defs().size(); ++i)
            if (id == defs()[i].id) { table()[i] = {(ImGuiKey)k, ct != 0, sh != 0, al != 0}; break; }
}

}  // namespace keys
