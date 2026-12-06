# ZERO-G PLAYER: a WAV player with an XMB-style menu and a retrofuturistic visualizer (design)

Status: APPROVED by the user on 2026-12-05 (with the palette note below).
Date: 2026-12-05. Target: PS Vita PCH-1000 (OLED, HENkaku Ensō 3.65, SD2Vita), VitaSDK + vita2d.

## Intent and why

The user is an audio engineer and producer. The library is WAV files: published tracks by other artists, the user's own
beats, and demos. They want to listen on the Vita with the PSP-style horizontal category menu, ZERO-G styling, and a
retrofuturistic visualizer driven by the real audio. Demos next to finished tracks is a normal use, so the player also
offers a quiet sound check overlay.

## Goals

1. Plays .wav files from the SD card: PCM 16/24/32-bit and 32-bit float, mono or stereo, WAVE_FORMAT_EXTENSIBLE too.
2. Correct sound: 44.1 kHz and other rates are resampled to the Vita's 48 kHz with a proper polyphase filter; 24-bit and float are
   dithered to 16-bit for the output port; no clipping surprises; no pops on pause, seek or track change.
3. Gapless play from one track to the next. Seek. Previous/next. Repeat and shuffle.
4. Menu: XMB style. Categories run horizontally, the items of the selected category run vertically. Categories come from the
   user's own folders.
5. Two visualizer scenes (switchable) plus a sound check overlay (toggle).
6. **Format LEDs:** two small glowing dots in the now-playing view, in the spirit of the iFi hip-dac 3: one shows the file's sample-rate class, one shows its bit depth, each in its own colour (see Design).
7. Everything that can be tested without a Vita is tested on PC first (parser, converters, resampler, analyzer, queue, menu, scenes, LED mapping).

## Non-goals

- No background playback while other apps run. (A plugin could do it; it is risky and out of scope.)
- No other formats (mp3, flac, ogg, aac). A clear "unsupported" row is shown instead.
- No tag editing, no playlists file format, no network, no changing the system volume.
- No custom GPU shaders (CRT bloom etc.); everything is vita2d primitives so the build risk stays small.

## Anti-goals (a failure even if it "works")

- Crackles or dropouts. Audio must never wait on drawing: reading, audio output and drawing run on separate threads and the
  frame rate may drop before the sound does.
- A file that sounds wrong: wrong 24-bit scaling, swapped channels, wrong speed for 44.1 kHz material.
- A bad or truncated file crashing the app. It must show an error row and move on.
- A visualizer that looks the same whatever is playing, or flickers on silence.

## Constraints

- Vita output ports are 48 kHz stereo 16-bit. The reader keeps about 1 s of audio ahead in a ring buffer.
- Streaming from SD (SD2Vita) can stall; the ring must ride through short stalls. Files are read with 64-bit offsets.
- The existing ZERO-G FX plugin hooks system audio. Whether it also processes this app has not been verified on a device.
- Own title ID `ZEROPLAY1`, data folder `ux0:data/zerog_player/`. Styling (user's direction: muted grey with jewel tones): graphite ground `#17181C`, panel `#22242A`, text `#C9CBD1`, dim text `#7C808A`; jewels kept muted: rubellite `#B03A74` (the ZERO-G magenta, softened, main accent), ruby `#A3283F`, sapphire `#3E64A0`, emerald `#2F8466`, amethyst `#7A5299`, citrine `#D2A53C`, aquamarine `#45B5AD`, moonstone `#E8E6E1`. One jewel leads per view; the rest stay grey.
- The sandbox cannot run a Vita. PC tests prove the maths, parsing and budgets only.

## Approaches considered

| | A. One app, vita2d primitives, CPU FFT (recommended) | B. Plugin that plays under other games | C. Build it inside the SPACE launcher |
|---|---|---|---|
| What | A normal VPK with a reader thread, an audio thread and a draw loop | A taiHEN plugin with its own player | A "music" galaxy in the universe app |
| Risk | Low: same libraries as the launcher | High: kernel/plugin memory limits, hooks, no UI | Medium: couples two apps, bigger scope |
| Fits "XMB scrolling + visualizer" | Yes | No (no screen) | Partly |

Chosen: **A**. This is the builder's call, not something the user has agreed to.

## Design

### Library and menu
- Scan `ux0:data/zerog_player/` recursively for `.wav` (case-insensitive). The first folder level becomes a category (for example
  `Beats`, `Demos`, `Published`). Files directly in the root go to "Loose". Two fixed categories: **Recent** (last 30 played)
  and **All**. A **Settings** column holds repeat, shuffle, visualizer scene, sound check default.
- Items sort naturally (so `take2` precedes `take10`). Row shows the title (embedded INFO tag if present, else the file name),
  the length, and a small sample-rate/bit-depth tag.
- XMB feel: the selected column glides to the centre, the others sit smaller and dimmer, the selected row is large with a glass
  bubble beside it holding a mini waveform, rows above and below fade. All motion uses critically damped springs (the same family
  as the launcher), stable at any frame time.

### Playback engine (platform-free, tested)
- `wav.h`: bounds-checked RIFF/WAVE parser (fmt, extensible, data, LIST/INFO); tolerates odd-sized chunk padding, a zero or
  0xFFFFFFFF data size from streaming writers, truncated files, and refuses anything unsupported with a reason string.
- `resample.h`: polyphase windowed-sinc (Kaiser) for any ratio to 48 kHz (44.1 kHz = 160/147), with measured passband flatness
  and alias rejection in the tests.
- `dither.h`: TPDF dither to 16-bit with clamping.
- `playq.h`: single-producer single-consumer ring buffer, track queue, gapless hand-over, repeat/shuffle, seek, 5 ms fades on
  pause/seek/stop.
- `analyzer.h`: windowed 1024-point FFT mapped to log-spaced bands with fast-attack/slow-release ballistics and peak hold; peak
  and RMS in dBFS; stereo correlation and width. The analyzer reads a copy of the audio being played.

### Visualizer
All scenes are written as functions that turn the analyzer's output plus time into a list of simple primitives (line, rect,
circle). That keeps them testable (finite, bounded count per frame) and lets the browser demo reuse the same maths.
1. **Synthwave horizon:** a perspective grid rolling toward a striped sun; the terrain ridge in the distance is shaped by the
   spectrum; a magenta phosphor oscilloscope crosses the lower third; the sun pulses on low-band energy. Rubellite leads; the
   sun's stripes go from rubellite to citrine; the grid is sapphire-grey; the scope is aquamarine; everything else stays quiet.
2. **ZERO-G space:** the launcher's star tunnel in pearl greys, with amethyst and sapphire spectrum rings travelling down it and emerald and ruby glass bubbles kicking on the beat.
Silence draws a calm, slowly moving baseline, never a blank or flickering screen.
- **Sound check overlay (toggle):** peak and RMS in dBFS with a hold line, a 1/3-octave-style spectrum strip, stereo width and a
  mono-compatibility warning. Off by default; remembered.

### Format LEDs (new)
Inspired by the iFi hip-dac 3, whose two LEDs change colour with the incoming format. That unit's LED shows **sample-rate class**
(yellow = PCM 44.1/48 kHz, white = PCM 88.2 kHz and up), not bit depth, so this player shows both with two dots:
| LED | Meaning | Colours (my mapping) |
|---|---|---|
| Rate | sample rate of the file | **citrine** (yellow) 44.1 or 48 kHz (as on the hip-dac 3); **moonstone** (white) 88.2 kHz and above; **dim grey** unusual rates (for example 22.05 kHz, 32 kHz) |
| Depth | bit depth of the file | **citrine** 16-bit; **aquamarine** (cyan) 24-bit (the user's pick); **moonstone** 32-bit PCM or 32-bit float; **dim grey** unknown |
- The dots are small (about 10 px) with a soft glow, next to the time readout; they fade to the new colour over about 0.3 s at each track change, and the legend is in Settings. Subtle on purpose.
- Honest limit: the iFi LEDs show what the DAC is receiving. These show what the player **read from the file**. The Vita's output is always
  converted to 16-bit 48 kHz, so for a 24-bit/96 kHz file the dots say "white, cyan" while the Vita plays 16-bit/48 kHz.
- DSD, MQA and MP3-type colours are not used (not supported formats); an unsupported file shows both dots off.
- Pure function `ledColors(sampleRate, bitsPerSample, isFloat)` in the parser header, tested for every boundary (44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, odd rates, 16/24/32/float, unknown).

### Controls (my proposal, easy to change)
| Where | Input | Action |
|---|---|---|
| Menu | left/right, up/down | change category / item |
| Menu | Cross | play the item (and queue the rest of the column) |
| Now playing | Cross | pause / resume |
| Now playing | L / R | previous / next track |
| Now playing | d-pad left/right | seek -10 s / +10 s (hold to scrub) |
| Now playing | Triangle | switch scene |
| Now playing | Square | sound check overlay on/off |
| Now playing | Circle | back to the menu (music keeps playing) |
| Anywhere | Start | pause / resume |
| Hold Circle in the menu | | quit |

### Not decided here, left to the builder
- Exact springs, colours inside the palette, grid density and ridge height, tuned in the browser preview.
- Whether the analyzer runs on its own thread or in the draw loop, after the real cost is measured.
- Sizes of the read chunks and ring buffer.

## Testing (PC, before any Vita)
- Parser: valid files for every supported format, plus truncated, zero-length, odd-chunk, huge-chunk-size and random-corruption
  cases under ASan/UBSan; nothing reads outside the buffer.
- Converters: 24-bit and 32-bit PCM and float produce the expected 16-bit values; a full-scale sine does not clip; dither noise
  is the expected size.
- Resampler: a 1 kHz sine at 44.1 kHz comes out at 1 kHz at 48 kHz with correct amplitude; tones above Nyquist are rejected;
  output length matches the ratio exactly over a long file; no discontinuity at chunk boundaries.
- Queue: no underruns with a stalling reader up to the ring's depth; gapless hand-over has no gap or overlap; fades remove pops.
- Analyzer: known sines land in the expected bands, levels read the expected dBFS, correlation is +1 for mono and -1 for inverted.
- Menu and scenes: spring convergence at any dt, NaN/huge input safe, primitive counts under budget.
- LED mapping: every rate and depth boundary above returns the stated colour; unknown or unsupported returns off/grey, never garbage.
- The existing 514 checks stay green; sanitizer builds stay clean.

## Honest status
Nothing here is built or run on a Vita. Not known: whether the FX plugin processes this app, the real frame rate and the CPU
cost of the FFT plus drawing on the Vita, SD read stalls on SD2Vita, and how the scenes look on the OLED. Those need the user's own testing.
