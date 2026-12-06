# Texture modules: 6 built (v0.5), 1 proposed

Update: Worn (P4), Vinyl (P5) and Grain Stutter (P7) are now built and tested; Smear (P6) is the only one left. See `TEXTURE_RESEARCH.md`, `CHARACTER_RACK.md`, `MPC_TEXTURE_INSERT.md`.

Built and tested (`include/zerog/texture.h`, tests `TX*`/`TW*`/`TD*`/`TN*`/`TR*`, `make bench-texture`).
Each is one amount knob plus at most one selector, with a latching enable (12 ms click-free crossfade).
Fully off means no work and the input passes unchanged (Wobble: the input delayed by its fixed 4 ms centre).

| # | Module | Knob | Selector | Cost (host, 1 core @48k) | Status |
|---|---|---|---|---|---|
| 1 | **Wobble** wow + flutter | pitch deviation 0..0.42 % RMS | none | 0.16 % | built |
| 2 | **Dropout** tape level dips with HF loss | rate 0.2..5 /s, depth 6..24 dB | none | 0.03 % | built |
| 3 | **Noise Bed** | level -78..-40 dBFS (Dust: rate and peak) | Hiss / Tape / Dust, Static / Follow / Duck | 0.06-0.09 % (Dust ~0.2 %) | built |
| | Rack: Wobble -> Dropout -> Noise Bed | 3 amounts + 3 enables | | 0.33 % all on | built |

Numbers are host timings only. The Vita and the MPC are slower; neither was measured.

## Seven proposals (for you to pick from)

Fit key: **MPC** = good as a standalone insert (fits the 3+3 Knob FX rule: one knob, one or two shift knobs);
**ZG** = good as a ZERO-G stage (can be driven by the photo/world state); both = either.

| # | Proposal | What it does | One knob | Fit | Cost guess | Risk / note |
|---|---|---|---|---|---|---|
| P1 | **Wobble** (built) | slow pitch drift plus fast flutter | depth | both | low | the world can drive depth from orbit speed |
| P2 | **Dropout** (built) | random dips that dull the highs | rate/depth | both | very low | great as a ZG "event"; seed from the world seed |
| P3 | **Noise Bed** (built) | hiss, tape or dust under the signal, level-following or ducking | level | both | low | Follow/Duck is what makes it feel alive, not static hiss |
| P4 | **Worn** | band-limits and softens: HF roll-off with a slow-moving corner, mild head-bump, small 2nd-harmonic | wear | both | low (a few biquads) | needs a gain-compensated mix so it does not just get quieter |
| P5 | **Dust Pad** (vinyl surface) | crackle plus low rumble plus a slow warp (pitch bend per rotation, 0.55 Hz at 33 rpm) | age | MPC first | low | reuses Wobble's delay line; Dust type already exists |
| P6 | **Smear** | short diffusion (all-pass chain) and a small feedback shimmer | smear | ZG first | medium | easy to overdo; keep it on a switch, not an always-on |
| P7 | **Grain Stutter** | grabs 30-120 ms slices and repeats or reverses them on a random clock | chance | ZG first | medium (needs a ring buffer) | most "performance" of the set; clicks unless slices are windowed |

Switch-style variants for the quick insert idea (each is a latching toggle with no knob; amount is preset):
**Cassette** (Wobble 0.4 + Worn 0.5 + Tape noise), **Dusty** (Dust Pad), **Broken** (Dropout 0.7 + Wobble 0.7).
These are just rack presets; they cost nothing extra.

## My suggestion (not a decision)
* MPC plugins: Wobble, Dropout and Noise Bed as three small inserts, or one "Texture Rack" plugin with three
  enables (uses the existing Knob FX layout: amounts on the knobs, enables on pads).
* ZERO-G stages: the whole rack, driven by the world state (Wobble depth from orbit speed, Dropout seeded from the
  world seed, Noise Follow from the playing level).
* Next to build if you pick one: P4 Worn (smallest, biggest tonal change) then P5 Dust Pad.

## What I did not check
* No listening tests; the amounts (0.4 % wow, 24 dB dips, -40 dBFS noise) are my starting guesses.
* Cost numbers for P4 to P7 are estimates, not measurements.
* Not built or run on the MPC or the Vita.
* Dropout events are one at a time (a new one cannot start while one is running); real tape overlaps more.
