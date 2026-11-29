#pragma once
// TOUCHPAD GESTURES for the virtual controller.
//
// What the operating system reports, per system:
//   Windows : two-finger scroll (WM_MOUSEWHEEL / WM_MOUSEHWHEEL), pinch (WM_GESTURE GID_ZOOM, or
//             Ctrl+wheel on precision touchpads), rotate (GID_ROTATE), and the number of touching
//             fingers through WM_POINTER (precision touchpads that expose touch contacts).
//   macOS   : scroll with phase, pinch (magnify), rotate, smart zoom; finger count from the touches.
//   Linux   : scroll (smooth wheel); pinch / swipe need libinput gestures (not available to a normal
//             window) - scroll works, pinch is read from Ctrl+wheel.
// Everything ends in ONE state (gesture::st()), which the platform layer writes and the virtual
// controller reads. The pad in the window also writes x / y / pressure while the touchpad drags it.
//
// The MAPPING runs in CAW code (vst_script.h): the gesture values are ready-made variables, the
// script sends what you want with note / cc / msg, and can set keys with key(code).
//   fingers  how many fingers touch (0..5)        x y      pad position 0..1 (the window's pad)
//   scrollx scrolly  this frame's scroll (+/-)    zoom     this frame's pinch (+ = apart)
//   rotate   this frame's rotation (radians)      tap      1 on the frame of a tap
//   sx sy    accumulated scroll, 0..1 (wraps)     zoomv    accumulated zoom 0..1
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace gesture {

struct State {
    std::mutex m;
    // per-frame deltas (the platform layer adds, the controller takes and clears them)
    double scrollX = 0, scrollY = 0, zoom = 0, rotate = 0;
    int taps = 0;
    int fingers = 0;           // currently touching (0 = unknown / none)
    bool fingerCountKnown = false;
};
inline State& st() { static State s; return s; }

inline void addScroll(double dx, double dy) { std::lock_guard<std::mutex> l(st().m); st().scrollX += dx; st().scrollY += dy; }
inline void addZoom(double z) { std::lock_guard<std::mutex> l(st().m); st().zoom += z; }
inline void addRotate(double r) { std::lock_guard<std::mutex> l(st().m); st().rotate += r; }
inline void addTap() { std::lock_guard<std::mutex> l(st().m); ++st().taps; }
inline void setFingers(int n) { std::lock_guard<std::mutex> l(st().m); st().fingers = std::max(0, std::min(10, n)); st().fingerCountKnown = true; }

struct Frame { double scrollX, scrollY, zoom, rotate; int taps, fingers; bool fingerCountKnown; };
inline Frame take() {
    std::lock_guard<std::mutex> l(st().m);
    State& s = st();
    Frame f{s.scrollX, s.scrollY, s.zoom, s.rotate, s.taps, s.fingers, s.fingerCountKnown};
    s.scrollX = s.scrollY = s.zoom = s.rotate = 0; s.taps = 0;
    return f;
}

// When a gesture source sends events, the virtual controller takes them and the app's own
// scroll / zoom must not ALSO react (set while the controller window is focused).
inline std::atomic<bool>& captured() { static std::atomic<bool> c{false}; return c; }

}  // namespace gesture
