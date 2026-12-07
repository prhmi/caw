# How to work with CAW

This guide explains how to use CAW: the first steps, every kind of track, the clip code of each engine, p-fields, VST plugins, recording, MIDI, the virtual controller, connecting engines, export and the score. To build CAW, see **[HOW to Build.md](HOW%20to%20Build.md)**.

## Contents

1. [First steps](#1-first-steps)
2. [The DSP button and the engines](#2-the-dsp-button-and-the-engines)
3. [Track kinds](#3-track-kinds)
4. [Csound clips](#4-csound-clips)
5. [P-fields and runs (the x-fields box)](#5-p-fields-and-runs-the-x-fields-box)
6. [CAW code (VST and sample clips)](#6-caw-code-vst-and-sample-clips)
7. [VST plugins](#7-vst-plugins)
8. [Sample tracks: recording, monitoring, the codec](#8-sample-tracks-recording-monitoring-the-codec)
9. [MIDI: controller tracks, devices, engines](#9-midi-controller-tracks-devices-engines)
10. [The virtual controller](#10-the-virtual-controller)
11. [Connecting engines: audio, numbers, lanes](#11-connecting-engines-audio-numbers-lanes)
12. [Export and locking tracks](#12-export-and-locking-tracks)
13. [The score](#13-the-score)
14. [Keyboard shortcuts](#14-keyboard-shortcuts)

---

## 1. First steps

1. **Settings → Engines…:** tick the engines you want: **Csound**, **Pure Data**, **SuperCollider**, **CAW: VST**, **CAW: sample**. By default Csound and CAW: VST are ticked. Only ticked engines start; with none ticked, CAW only edits and makes scores.
2. **Settings → Programs:** set the paths to Csound, Pure Data and SuperCollider if CAW didn't find them. VST3 folders are scanned automatically.
3. **Settings → Audio:** choose the output device, the input device (for recording), the sample rate and the channel count (2 = stereo).
4. **Settings → MIDI** (optional): choose a MIDI input (keyboard / controller) and a MIDI output.
5. Press **DSP**. The status at the top right shows **DSP: starting…**, then **DSP: on**.
6. Right-click the track list and add a track. Double-click its lane to add a clip, then write the clip's code.
7. Press **Play** (or Space). Edit a clip and press **Run** (Alt+Enter) to apply the change while it plays.

---

## 2. The DSP button and the engines

**DSP** starts and stops every engine ticked in **Settings → Engines**, together, mixed into one audio output.

- **DSP off:** **Play** moves the playhead, but nothing sounds. A clip's **Run** plays that clip once, starting its engine first if needed.
- **DSP on:** **Play** sounds every engine. **Run** only *applies* the edited code: a clip that is playing restarts with it, otherwise the new code is used the next time the playhead reaches the clip.
- **A track whose engine isn't ticked** is skipped on Play, with a message such as *"Enable SuperCollider in Settings > Engines"*. The other engines still play.
- **Changing the ticked engines while DSP is on** stops everything. Press DSP again.

| Engine | Plays | Runs on |
|---|---|---|
| Csound | Csound tracks (one Csound with every clip as an instrument) | `libcsound64` / `csound64.dll` |
| Pure Data | PD tracks (one isolated Pd instance per clip) | libpd built with `MULTI=true` |
| SuperCollider | SC tracks: `sclang` drives a `scsynth` running inside CAW's audio callback | CAW's own `libscsynth` |
| CAW: VST | VSTi and VSTe tracks | CAW's VST3 host |
| CAW: sample | sample tracks (audio files, grains, CAW code) | inside CAW |

**The virtual soundcard:** every engine writes into the project's channels `out1…outN` (1–64). They're mixed once, put through the master volume and master FX, and sent to the audio device. If the device has fewer outputs, the extra channels fold onto it: channel k plays on output k mod N (on stereo, `out3 → out1`, `out4 → out2`).

**If an engine faults** (a bad build, a broken plugin, a corrupt patch) while DSP is on, CAW catches it instead of crashing: that one audio block goes silent, the console says which engine faulted, and a line is added to `caw_crash.txt` next to `caw.exe`. The app keeps running - turn the engine off in Settings > Engines if it keeps happening, and send `caw_crash.txt` (and `caw_crash.dmp` if present) when reporting it.

---

## 3. Track kinds

Right-click the track list to add one:

| Track | Its clips are | Sound / data |
|---|---|---|
| **Csound** | an instrument body | `out` / `outch`, `nchnls` channels |
| **Pure Data** | a `.pd` patch | `[dac~ 1..8]` |
| **SuperCollider** | SC code | its bus channels |
| **VSTi** | CAW code (notes, parameters) + MIDI clips | the plugin's outputs |
| **VSTe** | CAW code (parameters); audio comes from other tracks | the effect's outputs |
| **Sample** | an audio file + CAW code (rate, gain, grains) | the file's channels |
| **Controller** | MIDI and key events, CC lanes (no clips); one slim value meter per lane, in the lane's colour | MIDI to VSTs, engines, MIDI out |
| **Graph** | automation lines only (score / control) | a Csound channel named like the track |
| **Marker** | text boxes (comments, rehearsal letters, cues) | the score only |

**Every track** has M (mute), S (solo), **LKD** (lock, see [12](#12-export-and-locking-tracks)), **SCO** (how it appears in the score; sample tracks set their lane height there, **Y 50–400 %**; graph and controller tracks set the height of all their lines at once) and **+** (add automation lanes or the MIDI lane). A track's **channel format** (VSTi/VSTe: Mono / Stereo / 4 / 6 / 8 ch) is its width; wider tracks fold onto the audio setting like the virtual soundcard.

**Folders:** right-click → *New folder group…* collects tracks under one foldable header.

---

## 4. Csound clips

Write only the instrument **body**, without the `instr` line. Each clip is its own instrument (its own name). `p3` is the clip length.

```csound
kNote cawget "input1"          ; the automation lane "input1"
aEnv  linen 1, 0.02, p3, 0.1
aOut  oscili 0.2 * aEnv, cpsmidinn(48 + kNote * 24)
outch 1, aOut, 2, aOut
```

| Command | Meaning |
|---|---|
| `kX cawget "name"` | read the automation lane `name` (it appears in the track's **+** menu) |
| `cawset kX, "name"` | write the lane `name` while recording (**W** on the lane) |
| `caws kX, "name"` / `kX cawr "name"` | send / receive a number shared with every engine |
| `cawbsend "name", aL, aR` / `aL, aR cawbrecv "name"` | send / receive audio on a CAW bus |
| `cawsa "VSTeTrack", aL, aR` | send audio into a VSTe track |
| `aL, aR cawra "Bus"` | read the audio a VST track sent to `Bus` |
| `chnset kVal, "score"` | plot a value under this clip in the score |
| `midiout`, `noteondur`, `outkc` … | MIDI out to the VST tracks and the MIDI-out device ([9](#9-midi-controller-tracks-devices-engines)) |
| `massign`, `notnum`, `ctrl7`, `sensekey` … | MIDI and keys from controller tracks, the MIDI-in device and the virtual controller |

**MIDI on:** **MIDI on** in the clip window gives the clip a MIDI lane. Its notes start the clip with `p4` = pitch and `p5` = velocity. **Edit MIDI** opens the piano roll.

**Project-wide code** (Pool menu): orchestra header, UDOs, instrument pool and `#include` files are shared by every Csound clip.

---

## 5. P-fields and runs (the x-fields box)

A clip normally plays once over its whole length. The **x-fields** button in the clip window (Csound, PD and SC clips) makes it play several **copies** and gives each copy its own p-field values, without writing any loop.

**Runs** is the number of copies, 1–256. Each line in the box below it sets one p-field:

| Rule | Copies get | Example with Runs = 3 |
|---|---|---|
| `{p: 6, from: 60, to: 90}` | an even spread from the first to the last copy | 60, 75, 90 |
| `{p: 6, from: 100, +100}` | add per copy | 100, 200, 300 |
| `{p: 6, from: 400, -100}` | subtract per copy | 400, 300, 200 |
| `{p: 6, from: 100, *2}` | multiply per copy | 100, 200, 400 |
| `{p: 6, from: 800, /2}` | divide per copy | 800, 400, 200 |
| `{p: 6, from: 440}` | the same value for every copy | 440, 440, 440 |

- P-fields **4 to 60** can be set. A p-field without a line is passed on unchanged; for a MIDI clip that keeps `p4` = pitch and `p5` = velocity.
- `from` may be any Csound expression in a Csound clip, for example `{p: 7, from: rnd(1), +0.1}`. Inside, `indx` is the copy number (0, 1, 2 …) and `iRun` the number of runs.

**Csound:** all copies start together at the clip start and each lasts the whole clip (`p3`). Read the values in the body as usual:

```csound
; Runs = 4,  x-fields:  {p: 6, from: 220, *1.5}   {p: 7, from: -0.6, to: 0.6}
aSig vco2 0.1, p6            ; 220, 330, 495, 742.5 Hz
aL, aR pan2 aSig, (p7 + 1) / 2
outch 1, aL, 2, aR
```

The same thing written by hand, in the clip code, is a **launcher**: a line that schedules copies of the clip itself. Everything down to the block holding the last `"this"` line runs once at the start; everything after it is the sound of each copy:

```csound
indx = 0
while indx < 4 do
  schedule "this", indx * 0.5, 2, p4 + indx * 2, p5 * 0.8   ; or  cawRun "this", ...
  indx += 1
od
aSig oscili 0.1, cpsmidinn(p4)                              ; the voice of every copy
outch 1, aSig, 2, aSig
```

`cawRun p4 + indx, p5` (without `"this"`) is the one-line form: Runs copies at the clip start, with the given maths for p4, p5, … in order.

**Pure Data:** with Runs > 1 the clip's length is split into equal slots, and each copy is triggered in its own slot. Before each trigger the patch receives the values on local receivers: `[r $0-caw-p1]` (instance), `[r $0-caw-p2]` (start), `[r $0-caw-p3]` (length), `[r $0-caw-p4]`, `[r $0-caw-p5]`, `[r $0-caw-p6]` …, `[r $0-caw-run]` (copy number), then a bang on `[r $0-caw-trigger]`. In PD only numbers are allowed in `from`, `to` and the operators (no expressions).

**SuperCollider:** Runs splits the clip into equal slots like PD; the code reads `~cawp4` and `~cawp5`, and `~cawnoteduration` is the slot length.

---

## 6. CAW code (VST and sample clips)

A small language that runs inside CAW (no Csound needed):

```
seed 0                          # new random numbers every run (seed 5 = the same every run)
every 0.5 {                     # run the block every 0.5 s
  note 48 + int(rnd(12)), 100, 0.4    # pitch, velocity, length (s)
}
when P3 > 0.8 { cc 1, 127 }     # while true
P1 = uni(lfo(0.2))              # drive the picked plugin parameter 1 (0..1)
p2 = cawget("cutoff")           # bind parameter 2 to the automation lane "cutoff"
x += 1                          # your own variables (start at 0)
```

| Item | Meaning |
|---|---|
| `P1`…`P8` | the 8 plugin parameters picked in **Parameter mapping…** (0..1, read and write) |
| `every t { }` · `when c { }` · `once { }` | timed, conditional and one-shot blocks |
| `note p, v, len` · `cc n, v` · `msg s, d1, d2` | MIDI notes, controllers, raw MIDI |
| `pitch` `vel` `dur` `time` | the starting MIDI note and velocity, the clip length, seconds since the clip started |
| `lfo(f)` `tri(f)` `saw(f)` `sqr(f)` | oscillators (−1..1); `uni(x)` maps to 0..1 |
| `rnd(n)` `rnd(a,b)` · `seed N` | random numbers and their sequence |
| `smooth(x,t)` `line(a,b)` `clip(x,lo,hi)` | smoothing, a ramp over the clip, limits |
| `level(in)` | VSTe: the loudness of the incoming sound |
| `mtof(n)` `min` `max` `abs` `sin` `cos` `int` `sqrt` | maths |

**Sample clips** add:

```
rate = smooth(lfo(0.2) * 0.3 + 1)    # length scale 0.25..4 (0.5 = half as long, double speed)
gain = smooth(line(1, 0))            # fade out (0..2)
reverse = 1                          # play backwards
normalize = 1                        # scale the file to full level first
lp = 2000   hp = 80   drive = 1      # simple filters and saturation
out1 = in1                           # routing: a mono file on both outputs
out2 = in1
every 0.1 { play: rnd(10), 0.2, 1, rnd(4) + 1 }   # grains: start (s), length, speed (<0 = reverse), output
```

---

## 7. VST plugins

Pick a `.vst3` in the track's VST panel. **Open / Show** opens the plugin's own editor window; closing it keeps the plugin and its settings. Knob moves reach the sound live and are saved with the project.

- **Parameter mapping…** picks up to 8 parameters as `P1`…`P8`, for CAW code, automation lanes and controller-track CAW lanes. **Learn:** arm a slot, turn a knob in the editor.
- **VSTe inputs** (AUDIO INPUT in the panel): tick the source tracks (Csound, PD, SC, sample, another VST). Each one is *insert* or *sidechain*. Up to 8 effects can be chained on one VSTe track, each with its own bypass.
- **Routing…** sets the plugin's outputs and which MIDI it hears. Press **Run** (Ctrl+Enter) to apply it live:

```
out1 = in1          # plugin channel 1 -> track output 1
out2 = in2
out4 = in2          # out3 has no line: it stays silent
midi = all          # MIDI channels this track hears: all | 2 | 1, 3 | off   (default: VSTi all, VSTe off)
p1 = cc20           # CC 20 moves P1 instead of going to the plugin
```

| System | Editor window | Plugin folders scanned |
|---|---|---|
| Windows | native window | `C:\Program Files\Common Files\VST3`, `%LOCALAPPDATA%\Programs\Common\VST3` |
| macOS | Cocoa window | `/Library/Audio/Plug-Ins/VST3`, `~/Library/Audio/Plug-Ins/VST3` |
| Linux | X11 window (X11 or XWayland) | `~/.vst3`, `/usr/lib/vst3`, `/usr/local/lib/vst3` |

More folders: **Settings → Programs → VST3**. A plugin must be built for the system it runs on.

---

## 8. Sample tracks: recording, monitoring, the codec

**Adding sounds:** double-click the lane to choose a file, or drag one from the file manager. WAV is read directly; other formats (mp3, flac, ogg…) go through FFmpeg. Right-click a clip → **Edit sample…** opens the sound editor: zoom to single samples, cut, fade, normalize, reverse, save.

**Recording a microphone or guitar:**

| Button | What it does |
|---|---|
| **○** (monitor; filled ● while on) | You hear the input live **through the track**: its volume, meter and every VSTe effect on it. Use headphones. Works with the transport stopped, for rehearsing. |
| **R** (record) | Records from the playhead on. It turns monitoring on and starts the timeline, so you hear yourself with the effects and the other tracks. Click **R** again or press **Stop**: the take becomes a sample clip. |

- The **dry** input is recorded; the effects stay live on the track, so you can still change the amp sound. To print the effects, **LKD** the track later.
- **Latency compensation:** the take is moved earlier by the input + output latency the driver reports. If it still lands a little off, set **Settings → Audio → Record offset** (ms, saved for this computer).
- Takes go to `Recordings/` next to the project (the temp folder if the project isn't saved). For low latency use a small buffer (128–256) and, on Windows, ASIO.

**Sample codec** (right-click a sample clip → **Decode / encode…**): the sound becomes text, you change it any way you like, and **Encode → clip** turns it back into sound. Each encode writes a new `<name>.cawcodec<N>.wav`; the original is never changed.

| Mode | One line is | Try |
|---|---|---|
| **Partials** | `@0.120  220.0:0.31  440.5:0.12 …` (a moment: frequency:level of the strongest peaks) | multiply frequencies, delete partials, add your own, stretch times |
| **Slices** | `src len speed gain rev`, played in line order | reorder, repeat, reverse, speed up |
| **Text** | one character per sample (`!` = −1, `O` = 0, `~` = +1) | type words, paste text, copy blocks |

The mode is picked with the **+** button.

**Play bar** (under Decode / Encode). Find text (letters, numbers, anything) and a replace text, then:

| Tool | What it does |
|---|---|
| **Replace all** | every match → the replace text (the count of matches is shown) |
| **Scatter** | takes every match out and puts each one back at a random position |
| **Repeat** (+ count) | inserts the find text (or the replace text) that many times at random positions |
| **Shuffle letters** | the characters of each line change place; with a find text, only those characters move |
| **Jitter numbers** (± %) | every number moves by up to that percent |
| **Random digits** | every digit becomes a random digit |
| **Shuffle / Reverse / Repeat lines** | the lines change order, or random lines are copied in |

Tools only touch the content lines (the `#` lines stay) unless **whole text** is on.

**History** (right of the text): every Decode, Encode, tool and typing burst is a step. Click a step to go back to that text, then Encode it. A new change after going back drops the later steps.

---

## 9. MIDI: controller tracks, devices, engines

### Controller tracks

**Add controller track** makes a track for MIDI and key data:

- **Import a `.mid`:** drag it onto the timeline, or **+ → Import MIDI file…** on a controller track. A Cubase (or any DAW) export with several tracks becomes one controller track per MIDI track: notes and program changes as events, and every CC, pitch bend and aftertouch as its own editable lane. The tempo map is applied. **+ → Export as MIDI file…** writes a track back out.
- **+ on the track:**
  - **CC:** type the controller number (0–127) and click **+**. **+ Pitch bend** and **+ Aftertouch** add those lanes. This is the standard DAW way and reaches every parameter a plugin maps to MIDI.
  - **CAW automation (P1..P8):** each VSTi / VSTe parameter is listed with a **+**; the lane moves that picked parameter directly.
  - **MIDI channel** of the track's lanes, **Import / Export**, **Clear events**.
- **R:** arm the track and press Play. The MIDI input and the virtual controller are recorded: notes with their length, CCs into lanes, ASCII keys as events.
- **SND:** opens **Sends**, where this track's notes and its CC / automation lanes go - two separate
  lists, so a destination can get the notes without the CC lanes, or the other way round. Each list
  targets a **track** (every clip of it) or a **clip** by name, like a VSTe's audio inputs.
  - **Notes** reach a VSTi / VSTe, Csound or Pure Data target the EXACT way a MIDI clip assigned to
    that same clip already does - a direct scheduled note, not a live MIDI message - so no `massign`
    line or MIDI channel setup is needed on the Csound side. A sample track target is triggered the
    same way its own MIDI lane triggers it. SuperCollider has no such per-clip mechanism, so it still
    receives these notes live, through `~cawmidiin`.
  - **CC lanes** reach a VST target as either MIDI CC or the plugin's own parameters P1..P8 (the
    **+** button next to a VST destination picks which). For **Parameters**, a **PARAMETER MAP**
    section appears below the sends, listing this track's own lanes with a dropdown per lane
    showing the target VST's actual **Learn-mapped** parameter names (the same 8 slots its own
    Parameters window fills with Learn or a pick) - so `cc1` can drive "Cutoff" and `cc2` can drive
    "Resonance" by name, not by guessing which lane order lines up with which slot. "use lane
    order" keeps the old default (the lane's own position among this track's lanes picks P1, P2 ...).
  - **CC lanes to an engine target (Csound / Pure Data / SuperCollider) are NOT written into the
    clip for you.** The destination clip reads a lane with the exact same `cawr` hub read any clip
    already uses to read a value another clip sent, under the name **`<lane>_<ControllerTrackName>`**
    - the lane (`cc1`, `bend`, `at`, ...) plus the sending controller track's own name, so two
    controller tracks can both use `cc1` without colliding. For a controller track named
    `Controller2` sending its `cc1` lane:
    - Csound: `kVal cawr "cc1_Controller2"`
    - Pure Data: `[r $0-cawr-cc1_Controller2]`
    - SuperCollider: `~cawr["cc1_Controller2"]`
  - With no send configured (either list empty), that kind of data goes everywhere, as before: every
    VST track and every engine.

### MIDI devices

**Settings → MIDI:** choose one **MIDI input** and one **MIDI output** (saved for this computer). The input plays the VST tracks, reaches the engines and is recorded on armed controller tracks. The output plays external synths, or other programs through a virtual MIDI port.

### One MIDI path

Everything MIDI in CAW goes through one place, so nothing loops or plays twice:

| From | Goes to |
|---|---|
| controller tracks, virtual controller | VST tracks (`midi =` routing), Csound, PD, SC, MIDI out |
| MIDI input device | VST tracks, Csound, PD, SC (not sent on to the MIDI output, to avoid hardware loops) |
| Csound / PD / SC MIDI out | VST tracks, MIDI out (never back into the engines) |

### MIDI in the engines

| Engine | Send MIDI | Receive MIDI | Receive ASCII keys |
|---|---|---|---|
| **Csound** | `midiout`, `noteondur`, `noteondur2`, `midion`, `outkc`, `outkpb` … | `massign`, `notnum`, `veloc`, `ctrl7`, `midiin` … | `sensekey` |
| **Pure Data** | `[noteout]` `[ctlout]` `[bendout]` `[pgmout]` `[touchout]` `[polytouchout]` | `[notein]` `[ctlin]` `[bendin]` `[pgmin]` `[touchin]` `[polytouchin]` | `[r caw-key]` (press), `[r caw-keyup]` (release) |
| **SuperCollider** | `~cawmidi`, like a `MIDIOut`: `Pbind(\type, \midi, \midiout, ~cawmidi, …)` or `~cawmidi.noteOn(0, 60, 100)` | `~cawmidiin = { |st, d1, d2| … }`, `~cawnoteon`, `~cawnoteoff`, `~cawcc`, `~cawccval[n]` | `~cawkey = { |code, down| … }` |

CAW opens Csound's MIDI in and out itself (as `-M0 -Q0`, through Csound's host MIDI callbacks) unless you typed your own `-M` / `-Q` in Csound's options, so Csound's MIDI goes through CAW. For a hardware MIDI port, choose it in Settings → MIDI rather than in Csound's options.

**Several plugins from one clip:** send on different MIDI channels and give each VSTi its own `midi = <channel>` line.

---

## 10. The virtual controller

**View → Virtual controller** (Alt+K) turns the laptop keyboard and touchpad into a controller. It plays while its window has the focus.

- **Keyboard sends:** *MIDI notes*, *ASCII keys*, or *both*.
  - Notes: two piano rows, `Z S X D C V G B H N J M` and `Q 2 W 3 E R 5 T 6 Y 7 U I` (one octave higher). `-` / `+` change the octave, Esc stops all notes. Velocity and channel are set in the window; a small piano shows the held keys.
  - ASCII: every key goes to the engines as its character code: Csound `sensekey`, PD `[r caw-key]`, SC `~cawkey`.
- **X/Y pad:** drag with the touchpad or mouse. X and Y each send a CC of your choice (128 = pitch bend). **Click = note** plays the pad's note while you hold.
- Everything it sends goes the same way as a MIDI device, so it can play VSTs and engines, and be recorded on an armed controller track.
- **While the window has the focus, CAW's own keyboard shortcuts are off** (Space, M, S, 1/8/3/4, Ctrl+S…), so every key plays. Alt+K still closes it.

**Touchpad map** (button in the window): the touchpad's gestures as CAW code, the same language as VST clips. It runs every frame while the controller has the focus, and the gestures don't scroll or zoom CAW meanwhile.

```
when fingers == 2 { cc 1, int(sy * 127) }     # two-finger scroll = mod wheel
when zoom != 0 { cc 74, int(zoomv * 127) }    # pinch = cutoff
when tap == 1 { note 60, 100, 0.2 }           # tap = a note
when fingers == 3 { cc 11, int(x * 127) }     # three fingers: pad x = expression
```

| Value | Meaning |
|---|---|
| `fingers` | fingers touching (0..5) |
| `x` `y` | position on the pad, 0..1 |
| `scrollx` `scrolly` | scroll this frame (+/−) |
| `sx` `sy` | scroll kept as a 0..1 value |
| `zoom` · `zoomv` | pinch this frame (+ = fingers apart) · kept as 0..1 |
| `rotate` | rotation this frame (radians) |
| `tap` | 1 on the frame of a tap |

What each system reports: Windows gives scroll, pinch, rotate, tap and (on precision touchpads that expose touch contacts) the finger count. macOS and Linux give scroll and pinch (as Ctrl+scroll). Where the system doesn't report the finger count, scrolling counts as `fingers == 2`.

---

## 11. Connecting engines: audio, numbers, lanes

**Audio buses** (stereo, one block of delay between engines):

| Engine | Send | Receive |
|---|---|---|
| Csound | `cawbsend "name", aL, aR` | `aL, aR cawbrecv "name"` |
| Pure Data | `[caws~ name]` | `[cawr~ name]` |
| SuperCollider | `~cawbsend.("name", sig)` | `~cawbrecv.("name")` |
| Sample track | its mix is on `smp_<track name>` automatically | — |

The **microphone** is the bus `mic`, and each engine's own input: Csound `inch`, PD `[adc~ 1 2]`, SC `SoundIn.ar([0, 1])`. Any track can feed a **VSTe** through the VSTe's AUDIO INPUT list.

**Control numbers** (the CAW hub: one shared number per name):

| Engine | Send | Receive |
|---|---|---|
| Csound | `caws kVal, "name"` | `kVal cawr "name"` |
| Pure Data | `[s $0-caws-name]` | `[r $0-cawr-name]` |
| SuperCollider | `("CAWS name " ++ value).postln` | `~cawr[\name]` |

**Automation lanes:** the same lane drives every engine.

| Engine | Reads the lane `name` |
|---|---|
| Csound | `kX cawget "name"` |
| Pure Data | `[r $0-cawget-name]` |
| SuperCollider | `~cawget.("name")` |
| VST | `p2 = cawget("name")`, or **Parameter mapping…** |

Draw lanes with the Pen tool (Pen 2 draws freehand). Dragging dots: they can't pass their neighbours; hold **Shift** to keep the time (move up/down only), **Ctrl** to keep the value (move left/right only). Or record them: arm **W** on a lane and the code's `cawset` writes it while the transport plays.

---

## 12. Export and locking tracks

**File → Export → Audio export…** renders the project to WAV (16/24/32-bit), FLAC or MP3, in one of two modes:

| | **Offline** | **Real-time capture** |
|---|---|---|
| How | each track by its engine's offline pipeline, then mixed | the transport plays once and the master mix is recorded |
| Speed | as fast as the CPU allows | as long as the song |
| DSP | not needed | needed; the export starts the ticked engines |
| Best for | final mixes, long pieces | an exact copy of playback, live input |

Settings: **Source** (master mixdown, or the whole virtual soundcard with every track at its routed outputs), **Convert** (fold to mono / stereo / quadro), **Files** (one file or one mono file per channel), **Channels**, **Start / End / Tail**.

**LKD (lock / freeze)** renders a track into a WAV and locks it. It then plays the WAV instead of running its engine: less CPU, a fixed sound, and the project plays on a computer without that engine. On a VSTe, LKD renders the effect with its sources. Press LKD again to unlock.

---

## 13. The score

**Score → Map score** draws a **patch sheet** of the project, like an analog patch diagram. Every track that sends to or receives from *another* track is a module with input jacks (left) and output jacks (right), and every connection is a cable. Connections inside one track are left out. CAW finds them by reading the clips:

| Cable | Line | Found from |
|---|---|---|
| audio | solid | `cawbsend`/`cawbrecv`, `cawsa`/`cawra`, `[caws~]`/`[cawr~]`, `~cawbsend`/`~cawbrecv`, sample tracks' `smp_<name>`, VSTe audio inputs |
| number | dashed | `caws`/`cawr`, `[s $0-caws-x]`/`[r $0-cawr-x]`, `"CAWS x"`/`~cawr[\x]` |
| MIDI | dotted | engine MIDI out → VST tracks; controller tracks → VST tracks and engine MIDI in (`massign`, `[notein]`, `~cawmidiin`) |
| keys | dash-dot | controller tracks with key events → `sensekey`, `[r caw-key]`, `~cawkey` |

Two tracks of the same engine are connected too.

**Patch / Schematic** (at the top) switches between two drawings of the same connections. **Zoom** (30–150 %) scales the sheet, **Fit** fits it to the window width, and Ctrl + mouse wheel over the sheet zooms too.

**Patch** is a block diagram of the piece:
- **Blocks by role**, each with a symbol: **SOURCE** (makes sound, oscillator), **PROCESSOR** (audio in → out, filter, double frame), **CONTROL** (data only, knob, rounded dashed box), **OUTPUT** (speaker).
- In every block: engine, clip count, the first comment line of its first clip, and a **time strip** (where in the piece it plays).
- **Wires:** audio is a thick band whose width shows how much the link is used; data is thin dashed (number), dotted (MIDI) or dash-dot (keys), with ▶ ○ ■ ◆ at the input. The **%** = share of the piece in which both ends play. Everything that sounds feeds the **MASTER** bar on the right.

**Schematic** draws the project like an electronics schematic (Moog service-sheet style):
- Every track is a circuit stage (U1, U2 …) of component symbols for what its code does: oscillator **Q**, noise **N**, **LFO**, op-amp **IC** (VCA / envelope), **R/C** filter, **DLY** (with feedback loop), **REV** (spring), **SEQ** (clock), **MIDI** (5-pin socket), **U** box for VST and sample tracks; each part with its designator and its opcode as the value.
- Links run on rails above the receiving stage: audio as a heavy wire into the input; a number through a resistor **R**, MIDI through a capacitor **C**, keys through a diode **D** into a control pin, each with its name and %.
- An **OUT BUS** feeds a terminal strip (MASTER L / R, GROUND); NOTE lines and a title block close the sheet.

**Live** (button at the top, works in both views): a connection animates only while the clips at **both ends are playing** (a muted or not-soloed track never does). While the project plays, the sheet shows the traffic. When a track sends, its output jack lights up and an orange pulse travels along the cable; when the pulse arrives, the receiving jack lights up. Audio buses pulse as long as a signal passes, numbers flash each time the value changes, MIDI and keys flash per message. Audio into and out of VSTe tracks (`cawsa`, `cawra`, AUDIO INPUT) runs inside the engines and is shown as flowing whenever the transport plays.

**Patch**, **Background** and **Live** set the colours: the drawing, the paper and the Live light (default black on white with an orange light, saved for this computer); **Default** resets all three.

**Score → Live** opens the overview score of the project in a window. While the transport plays, an orange line runs across the score at the playhead, so you see where you are while you hear it. Click the score to move the playhead there. **Zoom** enlarges it; with **Follow playhead** on, the view scrolls along. The score is rebuilt by itself when you change the project.

CAW draws a **contemporary-music score** of the project: a mix of staff notation and graphic notation. **No external library is used.** The whole renderer is CAW's own C++ code (`score_svg.cpp`, `marks_gfx.h`):

- It builds the score as a list of shapes (lines, rectangles, curves, text).
- The same list is written to **SVG** files and drawn in CAW's live **Score** preview window.
- Note heads, sharps, flats, quarter-tones and koron are drawn as vector curves, not with a music font.

**Two kinds of score:**

| Kind | Result |
|---|---|
| **Overview** | the whole piece on one page |
| **Detailed (full score)** | A4 landscape pages: a cover, then systems reading left to right and top to bottom, then cue-list pages. Each clip gets a cue number, time and parameters |

The full score is written as one SVG per page, plus an **HTML** file holding all pages. Open it and print (Ctrl+P, A4 landscape) to get a **PDF**.

**Where the content comes from:**

| Source | Shown as |
|---|---|
| tracks and clips | one lane per track (tracks with the same name share a lane), clip names, cue numbers, times |
| MIDI clips and written notes | notes on a staff with clefs; quarter-tones and koron |
| automation lanes | curves under their track |
| markers | comments, rehearsal letters, cues (Q), code shown in a monospace font |
| graph tracks | graphic shapes: grain cloud, glissando, swell… |
| **Render audio** (measured) | the real loudness shape and spectral centroid of every clip |
| the rendered WAV (optional) | a spectrogram strip |

**Written notes:** a clip can carry hand-written notes. Space separates notes, `:` gives a relative length, `-` is a rest, `+` makes a chord:
```
C4 E4:2 - G3+D4        # Cq4 quarter sharp, Eqb4 quarter flat, Bd3 koron
```

**Measured shapes:** without measurement, clip shapes are drawn from their envelopes. With **Render audio** and score analysis on, CAW adds a hidden Csound instrument (`CawScoreProbe`) to the render. Every 50 ms it writes the following for each clip:
- loudness, with Csound's `rms`;
- spectral centroid, with `pvsanal` + `pvscent`;
- anything the clip sends to the score.

The score then draws the real sound.

```csound
chnset kVal, "score"     ; plot a number or signal on the score under this clip
chnset Stext, "score"    ; write text on the score
```

Named streams can be set up under **Edit cawscore**. A signal stream is plotted as a min/max envelope plus its own spectrum frames, taken with `pvsanal` and grouped into logarithmic bands.

**Spectrogram:** CAW reads the rendered WAV itself (16/24/32-bit or float) and mixes it to mono. It then runs its own FFT: 4096 points, or 8192 at 96 kHz and above, with a Hann window and about 12 columns per second. The result is grouped into 40 logarithmic bands from 40 Hz to 16 kHz, with a 70 dB range.

**Options:** colour or black-and-white, overview or detailed, spectrum on/off, and lanes merged by track name.


---

## 14. Keyboard shortcuts

**Edit → Key commands…** lists every shortcut. Click a key, then press the new combination (Esc cancels, Backspace clears it). A combination that another command also uses is shown in orange; **default** restores one, **Reset all** restores everything. Your keys are saved for this computer. The menus always show the current keys.

The defaults:

| Keys | Action |
|---|---|
| Space | play / stop (Ctrl+Space also works while typing) |
| Alt+Enter | Run: apply the clip's code |
| Alt+Left | go to the start |
| F | follow the playhead: off / page / centred |
| 1 · 8 · 9 · 3 · C · 4 · Q | Select · Pen 1 · Pen 2 · Cut · Cut on/off · Join · align clip starts |
| M · S · Shift+M · Shift+S | mute / solo the selected track · unmute all · clear all solos |
| Ctrl+D · Del · Ctrl+A · Esc | duplicate clips · delete · select all dots of a lane · clear selection |
| Ctrl+Z · Ctrl+Y | undo / redo (Ctrl+Shift+Z also redoes) |
| Ctrl+S · Ctrl+O · Ctrl+N · Ctrl+Q | save · open · new project · exit |
| Alt+K | the virtual controller |
| Alt+H · Alt+J · Alt+M · Alt+N | hide/show all automation lanes · show all · hide/show all MIDI lanes · show all |

**Console:** click a line to select it (Shift / Ctrl for more). Ctrl+C copies, Ctrl+A selects all. Right-click for **Copy**, **Copy all shown** and **Export as text file…**. **File → Export → Console…** opens the same export: choose which lines (as shown now, everything, errors only, errors and warnings, only the selected ones, one clip), whether each line carries its clip name / code line and its timeline time, then **Export…** or **Copy**.
