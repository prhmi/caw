# CAW — Code Audio Workstation

CAW is a timeline DAW where every clip is **code**. Csound, Pure Data, SuperCollider, VST3 plugins, audio samples and MIDI controller data play side by side on one timeline. They share automation lanes, send audio, control numbers and MIDI to each other, and CAW can draw a musical score of the whole project.

## What's inside

- **Five engines in one mix:** Csound 7, Pure Data (libpd), SuperCollider (CAW's own libscsynth), a VST3 host for instruments and effects, and a sample engine. Press **DSP** and they all play into one virtual soundcard of 1–64 channels.
- **Live coding:** edit a clip while it plays and press **Run**. The engine takes the new code at once.
- **One MIDI path for everything:** controller tracks (import `.mid` from Cubase or any DAW, with all CC data), MIDI devices in and out, a virtual controller made from the laptop keyboard and touchpad, and the engines' own MIDI out.
- **Recording:** record a microphone or guitar into a sample track while you hear it through the track's effects, with latency compensation. Record MIDI, CC and keys onto controller tracks.
- **Sound as text:** the sample codec turns a sound into editable text (partials, slices or one character per sample) and back into sound.
- **Score:** CAW's own renderer draws a contemporary score (staff and graphic notation) as SVG / HTML.
- **Systems:** Windows (main, tested). Linux builds and runs; macOS builds. Plugin editor windows work on all three.

## Documentation

| File | What it covers |
|---|---|
| **[HOW to work with CAW.md](HOW%20to%20work%20with%20CAW.md)** | Using CAW: the first steps, every track kind, clip code, p-fields, VST plugins, recording, MIDI and controller tracks, the virtual controller, connecting the engines, export and the score |
| **[HOW to Build.md](HOW%20to%20Build.md)** | Building CAW and the engines: the short version, the commands for Windows, Linux and macOS |
| **[HOW to Build detailed.md](HOW%20to%20Build%20detailed.md)** | Every build step, what each script does, where files go, the installers, and the common errors with their fixes |

## License

Add your license here. CAW uses Dear ImGui (MIT), PortAudio (MIT), GLFW (zlib), RtMidi (MIT-style) and the Steinberg VST3 SDK (MIT / GPLv3). FFmpeg is bundled on Windows (GPL): see `ffmpeg-licenses/`.
