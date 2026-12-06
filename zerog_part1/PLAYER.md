# ZERO-G PLAYER

A WAV player for the PS Vita in the ZERO-G look: an XMB-style browser (columns left/right, tracks up/down, like the PSP) and a retrofuturistic visualizer. Muted greys with jewel tones; the format LEDs next to the time show what the file's header says.

**Status: the cores are tested on a PC; the Vita app is syntax-checked only. Nothing has been built into a VPK or run on a Vita.**

## Use (once built and installed by you)
Put files in `ux0:data/zerog_player/<folder>/*.wav`. Each top-level folder becomes a column (for example `Beats`, `Demos`, `Published`). `Recent` (last 30) and `All` are added automatically; files directly in the root go under `Loose`.

| Where | Button | Action |
|-------|--------|--------|
| Menu | left / right, up / down | column, row |
| Menu | Cross | play the highlighted row (the rest of the column queues behind it) |
| Menu | hold Circle 1 s | quit |
| Now playing | Cross or Start | pause / resume |
| Now playing | L / R | previous (restarts the track if past 3 s) / next |
| Now playing | d-pad left / right | seek -10 s / +10 s |
| Now playing | Triangle | switch scene (synthwave horizon / ZERO-G star tunnel) |
| Now playing | Square | sound check overlay (peak, RMS, hold, 32-band spectrum, correlation, mono warning) |
| Now playing | Circle | back to the menu (music keeps playing) |
| Settings column | Cross | repeat off/one/all, shuffle |

## What it plays
PCM 16, 24 and 32 bit and 32-bit float, mono or stereo, 1 kHz to 768 kHz, including WAVE_FORMAT_EXTENSIBLE. Other files (8-bit, 64-bit float, ADPCM, RF64) appear in red as "unsupported" and are skipped. The app does not play in the background; leaving it stops the sound.

## Format LEDs
Two small glow dots next to the time, fading over about 0.3 s when the track changes.

| Dot | Colour | Meaning |
|-----|--------|---------|
| Left (sample rate) | gold | 44.1 or 48 kHz |
| | white | 88.2 kHz and up |
| | grey | any other rate |
| Right (bit depth) | gold | 16 bit |
| | cyan | 24 bit |
| | white | 32 bit (PCM or float) |
| | grey | anything else |

Both are dark for an unsupported file. They show the format **read from the file**. The Vita's output port is fixed at 48 kHz stereo 16-bit, so everything else is resampled (polyphase) and dithered (TPDF) before it plays.

## How it works
- Reader thread: file, decode, resample to 48 kHz, dither, ring buffer. Audio thread: ring buffer to the audio port, 256-frame grains, 5 ms fades on pause/seek. Draw thread: UI, FFT, scenes. The audio thread never waits on drawing.
- Gapless: the reader opens the next file and keeps writing into the same ring; a boundary marker tells the UI when the next track actually starts.
- Cores (all in `include/zerog/`, tested on a PC): `wav.h`, `resample.h`, `dither.h`, `playq.h`, `analyzer.h`, `library.h`, `xmb.h`, `palette.h`, `vis.h`. App: `vita/player/main.cpp`. Design: `docs/superpowers/specs/2026-12-05-wav-player-design.md`.
- Browser demo: `demo/player_demo.html` (built by `demo/build_player_demo.py` from `player_core.js`; checked against the C++ by `demo/player_parity.js`).

## Not verified (needs a real Vita)
- That it builds: CI job `player` in `.github/workflows/vita.yml` is the first real compile with the VitaSDK. Names such as thread priorities and stub library names come from memory of the SDK.
- Frame rate: the FFT plus about 150 to 400 primitives per frame is estimated to be small, but unmeasured. The tunnel draws rings as line segments, which is the most expensive part.
- SD2Vita read stalls: the ring holds about 0.7 s of audio at 48 kHz; a longer stall would cause a dropout (the transport counts underruns, and the app does not show them yet).
- Whether the ZERO-G FX plugin processes this app's audio: it should if the plugin is loaded for the app, but that was not tested.
- How the colours look on the OLED (the demo only shows them on a PC screen).
- Library rescan needs an app restart in this version. Tag editing and playlists are not included.
- **Album cover:** on the now-playing screen the player shows a `.jpg` or `.jpeg` from the track's own folder, top right. Choice order: a picture named like the song (`02 Song.jpg`), then `cover`, `folder`, `front`, `album`, `albumart`, then the first other jpg. Case does not matter. Limits: 2048 px on a side and 4 megapixels (a bigger picture is skipped with a note on screen); PNG is not read. Untested on a Vita: decode time (a hitch of tens of milliseconds when an album changes is expected) and CMYK or unusual JPEGs.
