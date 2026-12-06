# ZERO-G SUMMER Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Vita VPK that streams up to 8 stems, sums them through circuit-derived passive models with an always-colouring clip gain stage per stem, finishes them, and writes a WAV and a report.

**Architecture:** A platform-free core in `include/zerog/` (writer, loudness, circuit solver, passive networks, clip stage, chain, offline renderer) tested on the PC with `make test`; a thin Vita app (`vita/summer/`) does file I/O, UI, mic recording and threads. Linear passive parts are netlists solved by nodal analysis, trapezoidal-discretised and precomputed per detent.

**Tech Stack:** C++17 header-only core, existing `wav.h`, `resample.h`, `dither.h`, `dsp.h`, `charrack.h`, `analyzer.h`; VitaSDK + vita2d for the app; the repo's `tests/harness.h` (`TRUE_`, `NEAR_`, `INFO_`).

**Spec:** `docs/superpowers/specs/2026-12-05-summing-mixer-design.md`

## Global Constraints
- Up to 8 stems; WAV 16/24/32-bit int and 32-bit float, mono or stereo, 44.1/48/88.2/96 kHz; stems streamed in blocks, never loaded whole.
- Output 24-bit, 16-bit (TPDF dithered) or 32-bit float WAV in `ux0:data/zerog_summer/out/`, written to a temp name and renamed when complete; inputs never overwritten; inputs read from `ux0:data/zerog_summer/in/`.
- Defaults: limiter ceiling -1.0 dBTP, loudness target -14 LUFS (defaults only), clip gain flavour Op-amp, depth subtle; all stages after the stem strip off; summing model Digital.
- Clip gain: -24 to +24 dB in 0.5 dB steps; never bypassed; unity small-signal gain at 0 dB; Reference switch gives the plain 64-bit sum (bit-exact).
- Core is platform-free: no allocation or file I/O in process paths, denormals flushed, deterministic (seeded).
- Never present anything as a named commercial unit; circuit values are adjustable models, not measurements. No GitHub code reused.
- Title ID `ZEROGSUM1` (9 characters), name "ZERO-G SUMMER", unsafe VPK, CI job `summer` in `.github/workflows/vita.yml` like the other apps. Nothing is installed or run on a Vita by the assistant. The project is not a git repo: no commits; the owner commits.
- Every test registered in `tests/harness.h`, `tests/run_all.cpp` and the `Makefile` `SRC` line. Report only what ran.

## Review Focus
1. Stems of different length, different sample rate, or mono: aligned, resampled, summed; the output length is the longest stem. (Task 6)
2. A stem containing clipping, NaN/Inf, or long silence: no NaN out, no denormal slowdown, report lists it. (Tasks 5, 6)
3. All-zero project: loudness is "silence", no division by zero, the limiter and target gain do nothing. (Tasks 2, 6)
4. Files shorter than one block, odd frame counts, 44.1 kHz projects: exact length, no read past the end. (Tasks 1, 6)
5. Cancel mid-render, or disk full: no partial file under the final name, the temp file is removed. (Task 7)

---
### Task 1: WAV writer
**Files:** Create `include/zerog/wavwrite.h`; Test `tests/test_summer_io.cpp`.
**Interfaces:** Produces `enum class wav::Fmt { Pcm16, Pcm24, Float32 }`; `std::vector<uint8_t> wav::makeHeader(Fmt, uint32_t rate, uint16_t channels, uint64_t frames)`; `size_t wav::encode(Fmt, const float* interleaved, size_t frames, uint16_t ch, uint8_t* out, size_t cap, dither::State* d)` (returns bytes, 0 if `cap` too small). Consumes `dither.h` TPDF.
- [ ] Failing tests: `SW1` header parses with `wav::parse` to the same rate/ch/frames/bits for each Fmt; `SW2` round trip through `wav::decode` is exact for Float32, within 1 LSB for Pcm24, within 1 LSB plus dither for Pcm16; `SW3` full-scale and NaN input clamp or write 0, never wrap; `SW4` `cap` too small returns 0 and writes nothing; `SW5` odd frame count and 1 frame work.
- [ ] Implement the signatures; run `make test`, expect SW1-SW5 pass.

### Task 2: Loudness meter (ITU-R BS.1770 style)
**Files:** Create `include/zerog/loudness.h`; Test `tests/test_summer_loud.cpp`.
**Interfaces:** Produces `class loud::Meter { void prepare(double sr); void reset(); void feed(const float* l, const float* r, size_t n); double momentary() const; double shortTerm() const; double integrated() const; double range() const; }` (LUFS/LU, `-INFINITY` when silent). K-weighting coefficients are computed for the project rate from the standard's filter parameters.
- [ ] Before writing the tests, fetch the published 48 kHz K-weighting coefficients and a few reference test results (EBU Tech 3341/3342 or ITU-R BS.1770 text) from the official source and note the source in the file header; if they cannot be fetched, say so and mark the checks "analytic only".
- [ ] Failing tests: `LU1` computed 48 kHz coefficients equal the published ones (1e-4); `LU2` a sine of known level gives the analytically expected LUFS (tolerance stated); `LU3` stereo identical channels read 3.01 dB above a single channel; `LU4` gating: 10 s of -20 LUFS then 10 s silence integrated equals the first part; `LU5` all-zero input returns `-INFINITY`, no NaN; `LU6` the same signal at 44.1/48/96 kHz agrees within 0.1 LU; `LU7` loudness range of constant level is 0.
- [ ] Implement; `make test`.

### Task 3: Circuit solver (approach B core)
**Files:** Create `include/zerog/circuit.h`; Test `tests/test_summer_circuit.cpp`.
**Interfaces:** Produces `struct circ::Netlist` (nodes; elements `R, C, L` between nodes; one input voltage source; one probe node; helper `addR/addC/addL`), `std::complex<double> circ::analytic(const Netlist&, double f)` (complex nodal solve at s=jω), `class circ::System { static System build(const Netlist&, double sr); void reset(); double process(double x); std::complex<double> response(double f) const; bool stable() const; }` (trapezoidal rule = bilinear; double precision state space).
- [ ] Failing tests: `CS1` RC low-pass: analytic matches the closed form; `CS2` discretised response at frequency f equals analytic at the bilinear-warped frequency (1e-6), and is within 0.1 dB of analytic below fs/8; `CS3` series-resonant LC is stable, peaks at the right frequency; `CS4` every built system has all poles inside the unit circle; `CS5` impulse response of a decaying system reaches below 1e-30 without denormals when flushed; `CS6` a netlist with a floating node or no path to the probe is rejected, not solved.
- [ ] Implement: assemble the modified nodal matrices, discretise with the trapezoidal rule, store the state-space matrices; `make test`.

### Task 4: Passive EQ and passive filters
**Files:** Create `include/zerog/passiveeq.h`; Test `tests/test_summer_eq.cpp`.
**Interfaces:** Consumes `circ::Netlist/System`. Produces `struct eq::Settings` (stepped integer indices: low shelf boost, low shelf atten, corner, two bells {freq, bandwidth, boost, cut}, high boost {freq, bandwidth}, high atten corner, HPF corner, LPF corner, mode LR|MS) and `class eq::PassiveEq { void prepare(double sr); void set(const Settings&); void process(float* l, float* r, size_t n); }`; detent tables are `constexpr` arrays in the header with a one-line reason per table; each section is a netlist; make-up gain stage is switchable clean or `Tube`; changing a detent crossfades old to new over about 12 ms (raised cosine).
- [ ] Failing tests: `PE1` every detent of every section builds a stable system; `PE2` the built response matches `circ::analytic` of the same netlist (tolerance reported); `PE3` low shelf boost and atten set together give a different curve from the sum in dB of each alone, in the direction of a dip-and-lift (the interaction is real); `PE4` all sections at zero gives unity within 0.01 dB after make-up; `PE5` a detent change produces no sample step larger than a stated bound (no click); `PE6` mid/side mode leaves the mono sum of a mono signal unchanged when the side settings differ; `PE7` silence after noise costs no more than noise (denormals); `PE8` NaN input yields finite output.
- [ ] Implement; `make test`.

### Task 5: Clip gain stage and summing bus
**Files:** Create `include/zerog/clipstage.h`, `include/zerog/summingbus.h`; Test `tests/test_summer_stage.cpp`.
**Interfaces:** Produces `enum class stage::Flavour { OpAmp, Transformer, Tube }`, `enum class stage::Depth { Subtle, Medium, Strong }`, `class stage::ClipStage { void prepare(double sr, int oversample); void set(Flavour, Depth, float clipGainDb); void process(float* l, float* r, size_t n); }` (reuses `Iron` and `Tube`; Op-amp is a symmetric soft saturator with ADAA); `enum class bus::Mode { Digital, Voltage, VirtualEarth }`, `struct bus::Params { int sourceZ, sumR, load, tolerance; }`, `class bus::SummingBus { void prepare(int stems); void set(Mode, Params); void process(const float* const* l, const float* const* r, size_t n, float* outL, float* outR); }` where Voltage and VirtualEarth are a static gain matrix from a resistor-netlist nodal solve (loading and crosstalk follow from it) with make-up gain at unity for equal inputs.
- [ ] Failing tests: `CG1` at 0 dB clip gain and -18 dBFS, 1 kHz sine, every flavour at Subtle has total harmonic distortion of at least -70 dB (not transparent) and every flavour at Strong below -35 dB (not wrecked); `CG2` small-signal gain at 0 dB within 0.1 dB of unity; `CG3` harmonics rise with clip gain in every flavour; `CG4` fingerprints differ: Op-amp odd-dominant, Tube even-dominant, Transformer more distortion at 60 Hz than at 5 kHz; `CG5` DC added below a stated limit; `CG6` NaN and Inf in give finite out, silence after noise costs no more than noise; `SB1` Digital mode equals the plain sum exactly; `SB2` Voltage mode: each stem's gain depends on the others' loading, in the direction the netlist says, and the leak into other channels is non-zero but below a stated bound; `SB3` Virtual-earth mode has no loading interaction; `SB4` equal inputs sum to the same level as Digital within 0.01 dB in both passive modes; `SB5` a seeded tolerance spread is repeatable.
- [ ] Implement; `make test`.

### Task 6: The chain
**Files:** Create `include/zerog/summerchain.h`; Test `tests/test_summer_chain.cpp`.
**Interfaces:** Consumes Tasks 2-5, `resample.h`, `charrack.h` (`Comp`, `Tape`, `Tube`, `Iron`), `dsp.h` (`Limiter`, `TruePeak`), `dither.h`. Produces `struct chain::StemSettings { stage::Flavour; stage::Depth; float clipGainDb, trimDb, pan; bool polarity, mute, solo; float monoBelowHz; }` and `struct chain::Settings` (per-stage on/off and values, Reference switch, target LUFS, ceiling, dither, format) with `class chain::Chain { void prepare(double sr, int stems, bool offline, int oversample); void process(const float* const* l, const float* const* r, size_t n, float* outL, float* outR); report fields (peak, true peak per stem; clip counts; DC; correlation) }`. Two-pass loudness lives in the renderer (Task 7); the chain exposes `setGainDb` for the exact pass-2 gain before the limiter.
- [ ] Failing tests: `CH1` Reference mode with unity trims is bit-identical to the plain 64-bit sum; `CH2` a stem at a different rate is resampled to the project rate and summed in time (impulse lands at the right frame); `CH3` mono stem in a stereo project is centred at -3 dB pan law; `CH4` stems of different lengths: the output is the longest and shorter stems end cleanly; `CH5` solo and mute behave (solo wins, mute silences); `CH6` mono-below keeps the mono sum intact; `CH7` the limiter output never exceeds the ceiling at 4x oversampling over a loud test mix; `CH8` all-zero stems give all-zero output and no NaN; `CH9` a stem containing NaN does not contaminate the sum and is flagged in the report; `CH10` correlation guard reports a polarity-opposed pair.
- [ ] Implement the stages in the spec order; `make test`.

### Task 7: Offline renderer and report
**Files:** Create `include/zerog/summerrender.h`; Test `tests/test_summer_render.cpp`.
**Interfaces:** Produces abstract `render::Source { virtual size_t read(float* interleaved, size_t frames) = 0; rate(); channels(); }` and `render::Sink { virtual bool write(const uint8_t*, size_t) = 0; virtual bool commit() = 0; virtual void abort() = 0; }` (the Vita app implements them on files; tests on memory), `class render::Renderer { bool begin(...); bool step(); float progress() const; void cancel(); std::string report() const; }`; pass 1 measures integrated LUFS, pass 2 applies the exact gain to the target before the limiter, measures again and reports the final LUFS and true peak.
- [ ] Failing tests: `RN1` rendering synthetic stems reaches the target LUFS within 0.5 LU unless the ceiling prevents it, and then the report says so; `RN2` cancel before `commit` calls `abort`, no output committed; `RN3` a sink whose `write` fails (disk full) aborts cleanly; `RN4` output length equals the longest stem; `RN5` report lists every stage setting and the measured numbers; `RN6` two renders with the same settings are byte-identical; `RN7` an all-zero project renders without gain changes and reports silence.
- [ ] Implement; `make test`.

### Task 8: Vita app and CI
**Files:** Create `vita/summer/main.cpp`, `vita/summer/CMakeLists.txt`; Modify `.github/workflows/vita.yml` (job `summer`, same shape as `lab`), `STATUS.md`, `README.md`; Create `SUMMER.md`.
**Interfaces:** Consumes everything above; follows the ZERO-G LAB page navigation (Select + left/right) and the Player/XMB look. Pages: Stems, Summing, Feel, EQ, Bus, Finish, Meters, Render. Stems come from `ux0:data/zerog_summer/in/` (file list), a record-from-mic button labelled low quality; live preview on a worker thread through the 16-bit port with the existing dither conversion; render with progress and cancel; writes the report next to the WAV.
- [ ] Host syntax check with the usual `g++ -fsyntax-only ... -Dmain=zg_main vita/summer/main.cpp` against vita-headers and vita2d; fix every error and warning.
- [ ] Add CI job and docs; `make test` and `make test-san`; update the cumulative zip and send it with `vita.yml`.
- [ ] Report honestly: only the core is PC-tested; the app is syntax-checked only; list the Vita unknowns from the spec.

## Amendments (approved by the user 2026-12-05, after the first plan)
Each addition is folded into the task named; every new test is registered like the others.
- **Calibration level (Task 6, `chain::Settings.calLevelDbfs`, default -18):** scales every stem on the way in so the clip stage and passive summing see a consistent level. Test `CH11`: a stem at -30 dBFS and one at -6 dBFS, both calibrated to the same reference, produce clip-stage distortion within 3 dB of each other at the same clip gain setting.
- **Loudness-matched A/B (Tasks 2, 7):** `render::Renderer::compareGainDb()` returns the gain that matches processed to Reference by integrated LUFS. Test `RN8`: after matching, the two differ by less than 0.1 LU.
- **Per-stem delay and auto-align (Task 6):** `StemSettings.delaySamples` (-2048..+2048) and `chain::estimateOffset(const float* a, const float* b, size_t n, int maxLag)` by cross-correlation against stem 1. Tests `CH12` a stem delayed by 37 samples is recovered as 37 and cancels when subtracted; `CH13` uncorrelated stems report "no confident offset" and change nothing.
- **Null file (Task 7):** the renderer can write Reference-sum minus processed (loudness-matched) to `<name>_null.wav`. Test `RN9`: with every stage off the null file is all zeros.
- **Settings and report recall (Task 7):** `render::saveSettings/loadSettings` as a small text file beside the WAV. Test `RN10`: save, load, render again is byte-identical to the first render.
- **Resampler quality (Task 6):** test `CH14` a swept sine resampled 44.1 to 48 kHz and 96 to 48 kHz keeps aliasing and imaging products below a stated level (the level is reported, not assumed); if `resample.h` fails it, replace it with a windowed-sinc design in this task.
- **Keep awake and time estimate (Task 8, app only):** `sceKernelPowerTick` during a render, estimated time remaining from the measured rate; flagged unverified until run on a Vita.
- **1/3-octave visualizer of the coloured sum (user request, new Task 2b):** `include/zerog/thirdoct.h`, `class third::Analyzer { void prepare(double sr); void feed(const float* l, const float* r, size_t n); void read(float dbOut[31]); }` with the 31 standard 1/3-octave centres from 20 Hz to 20 kHz (base-10 ratio, k = -17..13; corrected from 25 Hz, which gives only 30 bands), band-pass filters in double, smoothed with fast attack and slow release, a peak-hold option, and a reading of the processed output only (display only; it never changes the audio and nothing is compared to anything). Tests in `tests/test_summer_third.cpp`: `TO1` a sine at each band centre reads highest in that band and at least 20 dB above bands two away; `TO2` a sine's level reads within 1 dB of its true RMS level at the centre; `TO3` white noise reads a flat slope of +3 dB per octave across bands within 1.5 dB (equal energy per Hz); `TO4` silence reads at or below -120 dB, no NaN; `TO5` the same result at 44.1 and 96 kHz within 1 dB; `TO6` NaN input does not poison later readings. The Meters page in Task 8 draws it and the existing correlation and LUFS readouts.
- **Voicing curve (new Task 4b):** a fixed built-in shape with low/mid/high trims; no reference file, no tilt mode, no spectrum matching (user decision).
- **Inspired by God Particle's published behaviour (marketing and reviews only, no internals known; ideas not copies):** an `Amount` macro scaling all colour stages (Task 6, test `CH15` Amount 0 equals Reference within 0.01 dB); an input "target zone" meter that shows whether stems sit near the calibration level (Task 8, user confirmed); gentle 3-band dynamics, off by default (Task 6, tests `CH16` unity at settings off, `CH17` crossover bands sum flat within 0.1 dB); mid-band stereo width with mono below a corner (Task 6, test `CH18` bass stays mono, mono sum unchanged); program-dependent adaptive limiter release (Task 6, test `CH19` the ceiling is never exceeded and release is faster on sparse peaks than on dense material).

### Task 4b: Voicing curve (fixed target curve, no measuring, no reference)
Ruling (user, 2026-12-05): no reference file, no tilt mode, no spectrum matching. The "target curve" is a fixed, built-in voicing shape with three broad trims. It never analyses the audio.
**Files:** Create `include/zerog/voicing.h`; Test `tests/test_summer_voicing.cpp`.
**Interfaces:** Produces `struct voice::Settings { float amount /*0..1, default 0.5*/; float lowDb, midDb, highDb /* each -6..+6, default 0 */; bool onMid /*apply to mid only*/ , onSide; }` and `class voice::Voicing { void prepare(double sr); void set(const Settings&); void process(float* l, float* r, size_t n); std::complex<double> response(double f) const; }`. Built from three RBJ-style biquads (low shelf, wide bell, high shelf) in double precision, whose base shape is my own gentle default (a slight low lift, a small low-mid dip, a presence lift, an air shelf, each at most 1.5 dB at amount 1) scaled by `amount`, then the three trims add to it. The base shape is an adjustable default I chose, not a copy of any plugin or engineer; it is documented in the header with its numbers. Changes crossfade over about 12 ms.
- [ ] Failing tests: `VC1` amount 0 and all trims 0 is bit-identical to the input; `VC2` `response()` at 60 Hz, 400 Hz, 3 kHz and 12 kHz matches the stated target gains within 0.3 dB; `VC3` total gain at any frequency never exceeds +-7.5 dB; `VC4` the trims move the right region (low trim changes 60 Hz by more than 10 kHz, high trim the reverse); `VC5` stable at 44.1, 48, 96 kHz; `VC6` a settings change produces no step larger than a stated bound; `VC7` NaN input gives finite output and silence after noise costs no more than noise.
- [ ] Implement; `make test`.

## Self-review
- Spec coverage: import/resample/align (6), stem strip with clip stage (5, 6), summing models (5), console feel, EQ, bus compressor, tape, width, finishing (4, 6, 7), render modes and report (7), meters (2, 6, 8), UI, CI, docs (8), tests listed per task. Mic recording is in the app task only (cannot be PC-tested; stated unverified).
- Type consistency: `stage::`, `bus::`, `eq::`, `circ::`, `loud::`, `chain::`, `render::` names are used the same way in later tasks.
- Proportion: one task per module, tests named with the assertions that matter; bodies left to the implementer.
