# ZERO-G PLAYER Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Vita WAV player with an XMB-style menu, two visualizer scenes, a sound check overlay and iFi-style format LEDs, in a muted-grey/jewel-tone palette.

**Architecture:** Platform-free header-only cores (`wav.h`, `resample.h`, `dither.h`, `playq.h`, `analyzer.h`, `library.h`, `xmb.h`, `palette.h`, `vis.h`) tested on PC; a thin vita2d/sceAudioOut app (`vita/player/main.cpp`) with reader, audio and draw threads; a browser demo that ports the analyzer, scenes and LED mapping and plays a dropped WAV.

**Tech Stack:** C++17 headers, existing harness (`tests/harness.h`), vita2d, plain JS/Canvas.

**Spec:** `docs/superpowers/specs/2026-12-05-wav-player-design.md`

## Global Constraints

- Output port: 48 kHz stereo 16-bit, 256-frame grains. Reader keeps about 1 s ahead (ring of 65536 frames). Audio never waits on drawing.
- Supported: PCM 16/24/32-bit, float 32, mono or stereo, WAVE_FORMAT_EXTENSIBLE. Everything else: error string, no crash.
- Rate LED: citrine 44.1/48 kHz, moonstone >= 88.2 kHz, grey other. Depth LED: citrine 16, aquamarine 24, moonstone 32 or float, grey unknown. Unsupported file: both off.
- Palette hexes exactly as in the spec. One jewel leads per view.
- Scenes emit at most 1500 primitives per frame. Fades on pause/seek/stop are 5 ms (240 frames).
- Data folder `ux0:data/zerog_player/`, title ID `ZEROPLAY1`, VPK "ZERO-G PLAYER". Existing 514 checks stay green. Nothing is run on a Vita; say so.

## Review Focus

- A zero-byte, header-only, truncated, odd-chunk or 0xFFFFFFFF-size WAV: error row or short track, never a crash or read outside the buffer.
- Mono files play centred on both channels; 8-bit or 64-bit float files give an "unsupported" reason.
- A full-scale 24-bit/float file does not clip after resampling and dithering (clamp, no wrap).
- A very long file (> 2 GB offset) and an SD read stall: ring rides it out or outputs silence cleanly, no crackle storm.
- An empty library or empty category: the menu still navigates and the player does not start.

---

### Task 1: WAV parser, decoder, LED mapping
**Files:** Create `include/zerog/wav.h`, `tests/test_wav.cpp`; wire `Makefile`, `tests/harness.h`, `tests/run_all.cpp` (`run_wav`).
**Interfaces:** Produces `namespace zerog::wav`: `enum Led{LedOff,LedGrey,LedCitrine,LedAquamarine,LedMoonstone}`; `struct LedPair{Led rate,depth;}`; `LedPair ledColors(uint32_t rate,uint16_t bits,bool isFloat)`; `struct Info{bool ok; char error[48]; uint16_t channels,bits; bool isFloat; uint32_t sampleRate,blockAlign; uint64_t dataOffset,dataBytes,frames; char title[64],artist[64];}`; `Info parse(const uint8_t* d,size_t size,uint64_t fileSize)`; `size_t decode(const Info&,const uint8_t* raw,size_t frames,float* outStereo)`.
- [ ] Tests first (`W1`..): every supported format round-trips known samples to the expected float; mono is duplicated; extensible works; odd chunk padding; data size 0 / 0xFFFFFFFF / larger than the file is clamped; truncated and 1000 random corruptions never read outside (run under ASan); unsupported (8-bit, 64-bit float, 3+ channels, RF64, ADPCM) gives an error; INFO title/artist read; every LED boundary (44100,48000,88200,96000,176400,192000,352800,384000, 22050, 32000, 0; 16/24/32/float/unknown).
- [ ] Run, see them fail; implement; run, see them pass.

### Task 2: Resampler and dither
**Files:** Create `include/zerog/resample.h`, `include/zerog/dither.h`, `tests/test_resample.cpp`; wire `run_resample`.
**Interfaces:** `namespace zerog::resample`: `class Polyphase{void init(uint32_t inRate,uint32_t outRate=48000,int tapsPerPhase=64); void reset(); size_t process(const float* inStereo,size_t inFrames,float* outStereo,size_t outCap); size_t outCapacityFor(size_t inFrames) const; bool passthrough() const;}`. `namespace zerog::dither`: `class Tpdf{explicit Tpdf(uint32_t seed=1); int16_t quant(float); void toInt16(const float* in,int16_t* out,size_t n);}`.
- [ ] Tests: 44.1k to 48k 1 kHz sine keeps amplitude within 0.01 dB; 96k to 48k attenuates a 30 kHz tone by more than 60 dB; output length is floor(N*L/M) within 1 over 10 s; chunked processing equals one-shot processing exactly; equal rates pass through bit-exactly; DC passes at unity; dither: zero input rms in [0.4,0.6] LSB, +1.0 clamps to 32767, -1.0 to -32768, NaN to 0, a full-scale sine never wraps.
- [ ] Implement (Kaiser beta 8.6 windowed sinc, phase decomposition for L/M = out/in reduced by gcd); pass.

### Task 3: Ring, transport, queue
**Files:** Create `include/zerog/playq.h`, `tests/test_playq.cpp`; wire `run_playq`.
**Interfaces:** `namespace zerog::play`: `class Ring{void init(size_t framesPow2); size_t write(const int16_t*,size_t frames); size_t read(int16_t*,size_t frames); size_t readable() const; size_t writable() const; void clear();}` (SPSC, atomics); `class Transport{void attach(Ring*); void play(); void pause(); void stopFade(); bool playing() const; void render(int16_t* out256x2,size_t frames); uint64_t framesPlayed() const; uint64_t underruns() const;}` (5 ms gain ramps); `enum Repeat{RepeatOff,RepeatOne,RepeatAll}`; `class Queue{void set(int count,int start); void setRepeat(Repeat); void setShuffle(bool,uint32_t seed); int current() const; int next(); int prev();}` (next returns -1 at the end when repeat off).
- [ ] Tests: two-thread producer/consumer delivers an increasing sequence with no loss or reorder under a randomly stalling producer; underruns output silence and are counted; pause ramps to zero in 240 frames with no step larger than 0.05 full scale per sample; gapless: two tracks written back to back come out with no inserted zero frames; queue: repeat off/one/all, shuffle visits every item once per cycle, prev/next at the ends.
- [ ] Implement; pass.

### Task 4: Analyzer
**Files:** Create `include/zerog/analyzer.h`, `tests/test_analyzer.cpp`; wire `run_analyzer`.
**Interfaces:** `namespace zerog::analyze`: `struct Readout{float bands[32]; float peakDb,rmsDb,peakHoldDb,correlation,width;}`; `class Analyzer{void init(float sampleRate=48000); void push(const float* stereo,size_t frames); void update(float dt); const Readout& read() const;}` (1024-point Hann FFT, 32 log bands 40 Hz to 16 kHz, 0..1 = -80..0 dB, fast attack and slow release).
- [ ] Tests: 1 kHz sine at -6 dBFS reads peak -6.0 +/-0.1 dB, RMS -9.0 +/-0.2 dB and the loudest band contains 1 kHz; band index rises with frequency; correlation +1 for mono, -1 for inverted, near 0 for independent noise; width 0 for mono and rises for wide material; silence gives bands near 0 and finite levels; release is frame-time independent (same state at 30 and 120 fps); NaN input is safe.
- [ ] Implement; pass.

### Task 5: Library and menu
**Files:** Create `include/zerog/library.h`, `include/zerog/xmb.h`, `tests/test_xmb.cpp`; wire `run_xmb`.
**Interfaces:** `namespace zerog::lib`: `bool isWav(const std::string&)`; `std::string categoryOf(const std::string& root,const std::string& path)` (first folder under root, else "Loose"); `bool naturalLess(const std::string&,const std::string&)`; `class Library{void add(const std::string& path,const std::string& title,uint32_t seconds); void finalize(); int categoryCount() const; const std::string& categoryName(int) const; const std::vector<int>& items(int cat) const; const Entry& entry(int) const; void touchRecent(int entry); std::string recentText() const; void loadRecent(const std::string&);}` with fixed columns Recent, All first, Settings last (Settings is added by the menu, not the library). `namespace zerog::xmb`: `struct Spring`; `class Menu{void setColumns(const std::vector<int>& counts); void step(float dt,int dx,int dy); int col() const,row() const; float colPos() const,rowPos() const;}` (remembers each column's row).
- [ ] Tests: `.WAV`/`.wav` accepted, others not; categories from paths; natural order (take2 before take10); recent keeps 30 newest unique; recent text round-trips; menu springs converge with no overshoot at any dt, finite for NaN/huge dt, row memory per column, clamped at the ends, empty columns navigable.
- [ ] Implement; pass.

### Task 6: Palette and scenes
**Files:** Create `include/zerog/palette.h`, `include/zerog/vis.h`, `tests/test_vis.cpp`; wire `run_vis`.
**Interfaces:** `namespace zerog::vis`: `struct Prim{uint8_t kind; float x0,y0,x1,y1; uint32_t col;}` (kinds `PLine,PRect,PCircle` with radius in x1); `using Frame=std::vector<Prim>`; `class Synthwave{void update(float dt,const analyze::Readout&); void draw(Frame&,float w,float h);}`; `class Tunnel{same}`; `void drawSoundCheck(Frame&,const analyze::Readout&,float w,float h)`; `void drawLeds(Frame&,wav::LedPair,float x,float y)`; `void drawScope(Frame&,const float* stereo,size_t frames,float x,float y,float w,float h)`; palette constants as ABGR `uint32_t` in `zerog::pal`.
- [ ] Tests: counts <= 1500 and all coordinates finite for loud, silent, NaN and huge readouts; silence frames are non-empty and consecutive frames are close (calm baseline); a louder low band raises the ridge and the sun size; LED colours equal the palette entries; sound check draws within the screen.
- [ ] Implement; pass.

### Task 7: Vita app
**Files:** Create `vita/player/main.cpp`, `vita/player/CMakeLists.txt`; modify `.github/workflows/vita.yml` (job `player`).
- [ ] Reader thread: open file, parse header, stream decode, resample, dither into the Ring; gapless hand-over to the next queue item. Audio thread: `sceAudioOutOutput` from `Transport::render`. Main: XMB, now playing, scenes, sound check, LEDs, controls from the spec, recent list file.
- [ ] Syntax-check against the local vita-headers and vita2d headers; add the CI job; do not claim it ran.

### Task 8: Browser demo
**Files:** Create `demo/player_demo.html` (template plus `demo/player_core.js` port of wav header read, LED map, analyzer, scenes), `demo/player_parity.js`.
- [ ] Drop a .wav (or use a built-in test tone), play it through WebAudio, drive the real analyzer/scenes port; parity check of analyzer and LED output against the C++ for a fixed synthetic signal; run headless, no console errors; publish as an artifact.

### Task 9: Docs and delivery
- [ ] `PLAYER.md`, `STATUS.md` update; full `make test` and `make test-san`; re-zip; honest report.
