# ZERO-G SUMMER: a summing mixer and finishing chain for the PS Vita (design)

Status: DRAFT for approval. Nothing is built. Date: 2026-12-05. Device: PS Vita PCH-1000 (OLED), HENkaku Ensō 3.65.

## Intent
The owner makes music on an MPC. They export or sample stems and want one app that sums them to a single stereo file and puts the final polish on it, the way a hardware summing mixer plus a mastering chain would: nothing is produced or sequenced in the app. It imports stems, sums, processes, meters, and writes a finished WAV. Because the app does one job it can spend all the CPU on quality, and because it can render offline it is not tied to a real-time deadline.

The owner also wants the DSP to be a different kind of DSP from the rest of ZERO-G: *passive, circuit-derived* processing like mastering gear (stepped controls, interacting bands, resistor summing), not independent active-style bands.

## Goals
1. Import up to 8 stereo stems (WAV 16/24/32-bit int and 32-bit float, mono or stereo, 44.1/48/88.2/96 kHz) from `ux0:data/zerog_summer/in/`; also record a stem from the mic or headset mic (clearly labelled low quality: the Vita has no line input).
2. Sum them with a switchable summing model, then a chain of optional stages (see Signal chain). Every stage after the stem strip is bypassable. **Every stem has a clip gain stage that is never transparent** (it colours the sound even at 0 dB); a global Reference switch takes all colour out for A/B, and in Reference mode with unity trims the output is the plain 64-bit sum (bit-exact test).
3. Live preview while turning controls (lighter settings), and an offline render at full quality (oversampling, 64-bit, two-pass loudness) to a 24-bit, 16-bit (dithered) or 32-bit float WAV.
4. Honest meters and checks: sample peak, true peak, LUFS (momentary, short-term, integrated), loudness range, phase correlation, spectrum, per-stem contribution, level-matched A/B against the plain sum.
5. A text report written next to each render saying what each stage did and the measured numbers.
6. New DSP approach "B": the linear passive networks (summing network, passive EQ, passive high/low-pass) are defined as circuits (R, L, C netlists), solved by nodal analysis, discretised with the trapezoidal rule, and **precomputed for every detent** of the stepped controls.

## Non-goals and anti-goals
- Not a DAW: no timeline, sequencing, synthesis, or recording multitrack. One song at a time.
- Not a clone of any named product. Descriptions such as "Pultec-style" or "Massive-Passive-style" mean "same kind of circuit behaviour", and the app must never present itself as, or be labelled as, a specific commercial unit.
- It must never change the loudness silently: A/B is level-matched by measured loudness, and the report says by how much.
- Never overwrite an input file. Output goes to `ux0:data/zerog_summer/out/`, written to a temp name and renamed when complete.
- No claim of "analogue sound" improvement beyond what is measured; subjective claims stay out of the app text.
- A failure mode that makes it technically work but defeat the purpose: a render that clips, has a different length than the stems, loses stereo balance, or adds DC.

## Constraints
- Vita: four ARM cores at up to 444 MHz, about 512 MB RAM shared with the system, limited free memory for an app, file I/O from `ux0:` (speed unknown until measured). Stems must be **streamed from disk in blocks**, never loaded whole (8 stereo stems of 4 minutes as 32-bit float is about 370 MB).
- Audio output for live preview: the Vita's 16-bit port at 48 kHz (existing `dither.h` conversion). The preview is for judging, not the final file.
- Plugin-style rules do not apply (this is an app) but the audio code keeps the project rules: no allocation or file I/O in the audio callback, denormals flushed, deterministic, platform-free core in `include/zerog/` with PC tests.
- Existing parts to reuse: `wav.h` (reader), `resample.h` Polyphase, `dither.h`, `dsp.h` (Oversampler, HalfbandOversampler4, TruePeak, Limiter), `charrack.h` (Comp, Tube, Iron, Tape), `analyzer.h`, `inputinsight.h`. New: WAV writer, LUFS meter, circuit solver, passive networks, summing models, render pipeline.
- Install: a VPK, unsafe mode like the other ZERO-G apps (title ID `ZEROGSUM1`, "ZERO-G SUMMER"). Nothing is installed or run on a Vita by the assistant; the owner installs and runs it.

## Approaches considered
A. **Wave digital filters** for the passive parts. Faithful and the band interaction comes free, but non-series/parallel topologies need R-type adaptors, which are more work and slower.
B. **Nodal analysis, trapezoidal discretisation, precomputed per detent** (chosen). The circuit is written as a netlist, solved on the PC-testable core, and each stepped setting becomes a fixed state-space system at run time. Cheap, exact for the circuit defined, checkable against the analytic frequency response of the same circuit, and the same solver does the summing network and passive filters.
C. **Fit biquads to curves.** Cheap, but it cannot reproduce interaction between controls and is what the rest of ZERO-G already does.
Chosen: B (owner's choice, 2026-12-05). WDF stays an option later for any element that must vary continuously.

## Signal chain (order)
0. **Import and prepare** (per stem): read in blocks; sample-rate conversion to the project rate (project rate = highest stem rate, default 48 kHz; polyphase); optional DC removal; zero-pad to the longest stem; report clips (|x| ≥ 1.0), DC offset, and apparent polarity opposition between stems (correlation below -0.8 over the file).
1. **Stem strip**, in this order:
   a. **Clip gain stage (always non-transparent)**: clip gain (-24 to +24 dB in 0.5 dB steps) drives a gain stage that is **never bypassed and never clean**: at 0 dB clip gain it still adds a small, fixed, measurable amount of harmonic colour and gentle frequency-dependent change, and it adds more as the stem is pushed harder (as a real input stage does). Choose a flavour per stem (no "off"): *Op-amp* (gentle symmetric soft saturation, mostly odd harmonics), *Transformer* (`Iron`: low-frequency-dependent saturation, thicker lows), *Tube* (`Tube`: even-harmonic colour). A depth step (subtle / medium / strong) sets how much; **subtle is still non-transparent** (see tests). Nominal level: -18 dBFS = the reference where the stage is at its stated amount of colour; louder stems get more. Nonlinear, so it runs oversampled in the offline render and with ADAA or the cheapest suitable method in the live preview. Its small-signal gain at 0 dB clip gain is unity (it adds colour, not loudness), so the owner sets level with clip gain and trim, not by surprise.
   b. **Trim** (dB, after the stage): output level of the stem into the summing network.
   c. Pan or balance (constant-power, -3 dB), polarity flip, "mono below" frequency (side signal high-passed, off by default), mute, solo.
   A global **Reference** switch (for A/B only) takes the clip gain stages and every other colouring stage out of the path and gives the plain 64-bit sum with unity trims, so the owner can always hear and measure what the colour is doing; the bit-exact test applies to Reference mode.
2. **Summing network** (the new DSP): model switch
   - *Digital*: ideal 64-bit sum (reference).
   - *Passive voltage sum*: each stem through a source impedance and a summing resistor to a common bus with a load; the gain of each stem depends on the others (loading) and a little of each stem leaks into the other channel and other stems' sources, an effect that follows from the netlist. A make-up gain restores unity.
   - *Virtual-earth (current) sum*: an ideal virtual earth: no loading interaction, with the same netlist run in current mode.
   Parameters (stepped): source impedance, summing resistor value, load, resistor tolerance spread (a fixed seeded pattern per stem, off by default). All values are adjustable models, **not measurements of any unit**.
3. **Console feel** (optional, off by default): transformer (`Iron`), tube stage (`Tube`, oversampled), and a drive/headroom control; each its own switch plus an amount.
4. **Passive EQ** (new DSP): stepped controls, matched left/right or mid/side:
   - low shelf boost and attenuation at stepped corner frequencies (boost and cut both available, so they interact),
   - two bell sections (low-mid, high-mid) with stepped frequency and stepped bandwidth, boost and cut,
   - high boost at stepped frequencies with stepped bandwidth, plus high attenuation at stepped corners,
   - passive 12 dB/octave high-pass and low-pass at stepped corners.
   Each section is an R, L, C netlist; the make-up gain after the network restores level and is itself a stage (tube or clean, switchable). Moving a stepped control crossfades between the old and new precomputed system over about 12 ms so there are no clicks.
5. **Bus compressor** (`Comp`): stepped ratio, attack and release; sidechain high-pass; dry/wet mix (parallel).
6. **Tape stage** (`Tape`): optional.
7. **Width and mono compatibility**: mid/side width; "mono below" on the master; a correlation guard that warns (never silently changes) when correlation goes negative.
8. **Finishing**: lookahead limiter with true-peak detection and a ceiling (default -1.0 dBTP); loudness target (offline two-pass: measure integrated LUFS, apply the exact gain before the limiter, re-measure, report); dither (TPDF, optional noise-shaped) when writing 16-bit.

## Render modes
- **Live preview**: runs the chain in real time on a worker thread with the cheap settings (no oversampling, float). Meters and A/B work live. If it cannot keep up it says so and stops stages in a fixed, visible order the owner can see; it never glitches silently.
- **Offline render**: 64-bit floats, nonlinear stages oversampled 4x (8x selectable), limiter true-peak 4x, two-pass loudness. Runs as fast as it can with a progress bar, a cancel, and an estimate of time left; writes the WAV and the report.

## Screens (first sketch; layout is the builder's call within the existing XMB/Player conventions)
```
STEMS        kick.wav   -3.0 dB  pan C   [S][M]  peak -6.1   LUFS -18.2
             bass.wav   -1.5 dB  pan C   mono<120Hz
             ...
SUMMING      model: Digital | Voltage | Virtual-earth     source Z  sum R  load  tolerance
FEEL         transformer [off]  tube [off]  drive
EQ           LF boost/atten  LMF  HMF  HF boost/atten  HPF LPF   L/R | M/S   makeup
BUS          ratio  attack  release  mix        TAPE [off]        WIDTH   mono<
FINISH       ceiling -1.0 dBTP   target -14 LUFS   dither TPDF   format 24-bit
METERS       peak  true peak  LUFS M/S/I  LRA  correlation  spectrum     A/B level-matched
RENDER       quality: preview | offline 4x | offline 8x       [Render]  [Cancel]
```

## Measurements and tests (PC, `make test`)
- Circuit solver: for each passive network the discretised system's frequency response matches the analytic Laplace response of the same netlist within a stated tolerance (and the tolerance is reported, not loosened to pass); stability (all poles inside the unit circle) for every detent; interaction test (boost and cut together differ from the sum of each alone, in the expected direction).
- Clip gain stage: at 0 dB clip gain and -18 dBFS a 1 kHz sine shows harmonics above a stated floor (non-transparent: total harmonic distortion at least -70 dB for *subtle*) and below a stated ceiling (not wrecked: below -35 dB), every flavour; harmonics rise as clip gain rises; small-signal gain at 0 dB is unity within 0.1 dB; flavour fingerprints differ (Op-amp mostly odd, Tube mostly even, Transformer more at low frequency); no denormals, no DC added beyond a stated limit; Reference mode is bit-exact.
- Bit-exact Reference mode (every colouring stage out, unity trims) gives the plain sum; summing is order-independent within float error; mono-below keeps the mono sum intact (existing mono-safe idea).
- WAV writer round trip with the reader (16/24/32f, odd lengths); never reads or writes out of bounds.
- LUFS: a known-answer test with a calibrated sine (analytic expected value), gating on silence, and (if reference vectors can be obtained from the published standard) those too. LUFS is only called correct once checked against known answers.
- True peak: inter-sample peak from the existing detector; the offline limiter's output never exceeds the ceiling at 4x.
- Denormals: silence after noise costs no more than noise.
- Level-matched A/B: gain applied equals the measured loudness difference.
- ASan/UBSan pass.
- Not testable on the PC and stated as unverified until the owner runs it: file speed, RAM, CPU headroom of the live preview, whether the app can write under `ux0:data/zerog_summer/`, the mic recording path.

## Left to the builder
Stem count limit within 8; exact detent tables (frequency and bandwidth values, picked to be musically spread and checked by test); netlist topologies for the EQ sections (derived from circuit theory, not copied from any product or from GitHub code; the sources read so far are descriptions and papers, no code was read or reused); component value defaults; project/preset file format (small text); UI layout; naming of presets.

## Calls I made (for the owner to check)
- 8 stems maximum; project rate = highest stem rate.
- All stages after the stem strip are off by default and the summing model is "Digital". The clip gain stage is the one exception: it is always on by design (default flavour Op-amp, depth subtle), so even the first render has a little colour; the Reference switch gives the plain sum.
- Console feel off by default; passive summing models are options, not defaults.
- Limiter ceiling -1.0 dBTP and a -14 LUFS target as defaults only.
- Offline render is the quality reference; the live preview is allowed to be lower quality and says so on screen.
- Unsafe-mode VPK like the other ZERO-G apps.

## Sources behind the design choices (descriptions only, no code reused)
- Passive EQs use only resistors, capacitors and inductors; make-up gain restores level (UAD Pultec article; Sonarworks).
- Published wave-digital-filter model of the Pultec EQP-1A passive stage (Barrera, Lizarraga-Seijas, Font, SMC 2024) and of stepped passive RLC graphic EQs (Werner et al., DAFx 2024), for the idea of simulating the passive netlist.
- Passive summing needs a make-up amplifier and has limits on crosstalk and isolation compared to active summing (Sound On Sound reviews of analogue summing mixers).
