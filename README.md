# CAW — Code Audio Workstation

A timeline DAW where every clip is **code**. Csound, Pure Data, SuperCollider, VST3 plugins and audio samples play side by side on one timeline, share automation lanes, and send audio and control values to each other. It also generates a musical score from the project.

- **Engines:** Csound (libcsound64) · Pure Data (libpd) · SuperCollider (libscsynth) · host engine (two separated engines: one for *.vst3 (effects and instruments) and another for sample tracks, plus the master host).
- **Live coding:** edit a clip while it plays, press **Run** (Alt+Enter), and the engine takes the new code at once (some functions are not live).
- **Virtual soundcard:** projects can be 1–64 channels; anything wider than your audio setting folds down (channel k → k mod N).
- **VST3 host:** VST3 instruments and effects, with their own editor windows on every system: Windows (HWND), macOS (Cocoa) and Linux (X11).
- **Platforms:** Windows (main, tested). macOS and Linux build with `build.sh` (see [Build](#build)); the Linux build runs, macOS and the Linux/macOS editor windows are new and not tested yet.

## Quick start

1. **Settings → Engines…:** tick the engines you want: **Csound**, **Pure Data**, **SuperCollider**, **CAW: VST**, **CAW: sample**. By default Csound and CAW: VST are ticked. Only ticked engines start. With none ticked, CAW only edits and makes scores.
2. **Settings → Programs:** set the paths to Csound, Pure Data and SuperCollider if CAW didn't find them. VST3 folders are scanned automatically.
3. **Settings → Audio:** pick the output device, sample rate and channel count (2 = stereo).
4. Press **DSP** to start the ticked engines. The status at the top right shows **DSP: starting…** and then **DSP: on**.
5. Add a track (**+**), choose its kind, right‑click the lane → **Add clip**, and write its code.
6. Press **Play**. Edit a clip and press **Run** (Alt+Enter) to apply the change live.
7. **Automation:** a name used in code with `cawget` appears in the track's **+** menu as a lane. Draw it, or record it with **R**.
8. **File → Export → Audio export…:** render the project to WAV, FLAC or MP3, either **offline** or as a **real-time capture** (see [Working with the engines](#working-with-the-engines)).

---

## Working with the engines

### DSP and the engines

**DSP** starts and stops every ticked engine together, mixed into one audio output.

- **DSP off:** **Play** only moves the playhead. A clip's **Run** plays that clip once, starting its engine first if needed.
- **DSP on:** **Play** sounds every engine. **Run** applies the edited code: a playing clip restarts with it, otherwise the new code is used the next time the playhead reaches the clip.
- A track whose engine isn't ticked is skipped on Play (with a message); the other engines still play. Changing the ticked engines while DSP is on stops everything; press DSP again.

| Engine | Plays | Runs on |
|---|---|---|
| Csound | Csound tracks (one Csound, every clip is an instrument) | `libcsound64` / `csound64.dll` |
| Pure Data | PD tracks (one isolated Pd instance per clip) | libpd built with `MULTI=true` |
| SuperCollider | SC tracks (`sclang` drives a `scsynth` inside CAW's audio callback) | CAW's own `libscsynth` |
| CAW: VST | VSTi and VSTe tracks | CAW's VST3 host |
| CAW: sample | sample tracks (audio files, grains, CAW code) | inside CAW |

Every engine writes into the project's channels `out1…outN`. They are mixed once, pass the master volume and master FX, and go to the audio device. If the device has fewer outputs, channel k plays on output k mod N (on stereo, `out3 → out1`, `out4 → out2`). If an engine faults while DSP is on, CAW catches it: that block goes silent, the console names the engine, and a line is written to `caw_crash.txt`.

### Track kinds

Right-click the track list to add one.

| Track | Its clips are |
|---|---|
| **Csound** | an instrument body (without the `instr` line); `p3` is the clip length |
| **Pure Data** | a `.pd` patch |
| **SuperCollider** | SC code |
| **VSTi** | CAW code (notes, parameters) and MIDI clips |
| **VSTe** | CAW code (parameters); audio comes from other tracks |
| **Sample** | an audio file and CAW code (rate, gain, grains) |
| **Controller** | MIDI and key events and CC lanes (no clips) |
| **Graph** | automation lines only |
| **Marker** | text boxes (comments, rehearsal letters, cues) for the score |

Every track has **M** (mute), **S** (solo), **LKD** (lock), **SCO** (how it appears in the score) and **+** (automation lanes, MIDI lane). Tracks can be gathered in folders (right-click → *New folder group…*).

### Clip code

**Csound** (instrument body):

```csound
kNote cawget "input1"          ; the automation lane "input1"
aEnv  linen 1, 0.02, p3, 0.1
aOut  oscili 0.2 * aEnv, cpsmidinn(48 + kNote * 24)
outch 1, aOut, 2, aOut
```

**CAW code** (VST and sample clips) is a small built-in language, no Csound needed:

```
every 0.5 { note 48 + int(rnd(12)), 100, 0.4 }   # pitch, velocity, length (s)
P1 = uni(lfo(0.2))                               # drive plugin parameter 1 (0..1)
p2 = cawget("cutoff")                            # bind parameter 2 to a lane
```

Sample clips add `rate`, `gain`, `reverse`, `lp`, `hp`, `drive`, `out1…` and grains: `every 0.1 { play: rnd(10), 0.2, 1, rnd(4) + 1 }`.

**x-fields (runs):** the **x-fields** button in a Csound, PD or SC clip plays several copies of the clip and gives each copy its own p-field values, without writing a loop. Set **Runs** (1–256) and one rule per p-field (4–60), for example `{p: 6, from: 60, to: 90}` (even spread), `{p: 6, from: 100, +100}` (add per copy), `{p: 6, from: 100, *2}` (multiply per copy).

### Connecting the engines

| | Csound | Pure Data | SuperCollider |
|---|---|---|---|
| **Audio bus** send | `cawbsend "name", aL, aR` | `[caws~ name]` | `~cawbsend.("name", sig)` |
| **Audio bus** receive | `aL, aR cawbrecv "name"` | `[cawr~ name]` | `~cawbrecv.("name")` |
| **Number** send | `caws kVal, "name"` | `[s $0-caws-name]` | `("CAWS name " ++ value).postln` |
| **Number** receive | `kVal cawr "name"` | `[r $0-cawr-name]` | `~cawr[\name]` |
| **Automation lane** | `kX cawget "name"` | `[r $0-cawget-name]` | `~cawget.("name")` |

A sample track's mix is available on the bus `smp_<track name>`; the microphone is the bus `mic`. Any track can feed a VSTe through its AUDIO INPUT list. The same automation lane drives every engine. Draw lanes with the Pen tool, or arm **W** on a lane so the code's `cawset` records into it while the transport plays.

### Recording, MIDI and samples

- **Sample tracks:** double-click the lane (or drag a file in) to add a sound. **R** records a microphone or guitar from the playhead on, with live monitoring through the track's effects and latency compensation; the take becomes a sample clip. Right-click a clip → **Edit sample…** opens the sound editor.
- **Sample codec:** right-click a sample clip → **Decode / encode…** turns a sound into editable text (partials, slices, or one character per sample) and back into sound.
- **MIDI:** controller tracks hold MIDI and key events and CC lanes (import `.mid` from any DAW, or record from a device). Their data reaches VST tracks, the engines and the MIDI-out device. The **virtual controller** turns the laptop keyboard and touchpad into a MIDI controller.

### Export and locking

**File → Export → Audio export…** renders WAV (16/24/32-bit), FLAC or MP3:

| | **Offline** | **Real-time capture** |
|---|---|---|
| How | each track by its engine's offline pipeline, then mixed | the transport plays once and the master mix is recorded |
| Speed | as fast as the CPU allows | as long as the song |
| DSP | not needed | needed |

You can export the master mix or the whole virtual soundcard, fold to mono/stereo/quadro, and write one file or one mono file per channel. **LKD** renders a track to a WAV and locks it: it then plays the WAV instead of running its engine (less CPU, a fixed sound, and the project plays on a computer without that engine). Press LKD again to unlock.

### The score

CAW draws a contemporary-music score of the project with its own renderer (no external library), as SVG and HTML. **Score → Map score** draws a patch sheet (Patch or Schematic view) of how tracks are connected, and **Live** animates the connections while the project plays. The **overview** puts the piece on one page; the **detailed** score writes A4 landscape pages (cover, systems, cue lists) that you can print to PDF. Notes, clip shapes, automation curves and markers are drawn, and **Render audio** adds the measured loudness and spectrum of each clip.

---

## Build

CAW is one program; the engines are separate libraries it loads at run time, so build CAW first and then only the engines you use. CAW's build downloads Dear ImGui, PortAudio, GLFW, the VST3 SDK and RtMidi by itself.

| System | CAW | Engines |
|---|---|---|
| Windows | `build.bat` → `build\Release\caw.exe` | `tools\windows\BUILD-CSOUND.bat`, `BUILD-LIBPD.bat`, `BUILD-LIBSCSYNTH.bat` |
| Linux | `./build.sh nostart` → `build/caw` | `tools/unix/build-csound.sh`, `build-libpd.sh`, `build-supercollider.sh` (or `build-engines.sh` for all three) |
| macOS | `./build.sh nostart` → `build/caw.app` | the same scripts as Linux (they use Homebrew) |

A normal SuperCollider install does not work with CAW; it needs CAW's driver from `tools/supercollider/`. Pure Data must be built with `MULTI=true` (the script does it). Installers: `installer/` (Windows setup, Linux AppImage, macOS dmg). The full steps and the common errors are in [HOW to Build.md](HOW%20to%20Build.md) and [HOW to Build detailed.md](HOW%20to%20Build%20detailed.md).

## Documentation

| File | What it covers |
|---|---|
| **[HOW to work with CAW.md](HOW%20to%20work%20with%20CAW.md)** | Using CAW: every track kind, clip code, p-fields, VST plugins, recording, MIDI, the virtual controller, connecting the engines, export and the score |
| **[HOW to Build.md](HOW%20to%20Build.md)** | Building CAW and the engines: the short version |
| **[HOW to Build detailed.md](HOW%20to%20Build%20detailed.md)** | Every build step, what each script does, the installers, and the common errors with their fixes |

## License

Add your license here. CAW uses Dear ImGui (MIT), PortAudio (MIT), GLFW (zlib), RtMidi (MIT-style) and the Steinberg VST3 SDK (MIT / GPLv3). FFmpeg is bundled on Windows (GPL): see `ffmpeg-licenses/`.
