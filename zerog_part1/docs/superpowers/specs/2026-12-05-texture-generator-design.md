# ZERO-G Texture Generator: design (draft for approval)

Status: nothing in this document is built. Everything for the Vita stays unverified until a CI log shows a build and the owner runs it.

## Intent
A Vita app (VPK) that makes textures: two layers per instance, several instances on a mixer, each track with its own processing. It maximises randomness at every step
(vault lock / clock), links dials so one move cascades into others, learns from keep and discard choices which ranges still sound good, makes several
candidates for you to choose between, and names them from a themed list. It reuses the ZERO-G core.

## Goals
- Reuse, not rewrite: engine.h (queue, cost bank, governor, limiter), texture.h, charrack.h, world.h, orbit.h, input.h, analyzer.h, xmb.h.
- Every new rule is a platform-free header with PC tests, like the rest of ZERO-G.
- Never overload the audio thread: the cost bank and governor decide how many layers or tracks run; the learner and randomiser stay off the audio thread.
- A result can be recalled exactly from its seed (vault combination).

## Non-goals (first version)
- No MPC version. No reverb or granular engine until the core works. No claim about sound quality before the owner listens.

## Anti-goals
- A learner that collapses to one sound (a minimum range width is enforced).
- Random changes that click or jump: every change goes through ramps.
- Calling anything "working on the Vita" without a log.

## Approaches (all three are in scope, built in this order)
1. Core first (PC-tested headers), then wire into the M1 engine. Recommended base.
2. Thin Vita app early: one layer, a few knobs, the candidate picker, to get a CI build and a first listen.
3. Planets as the control surface: each planet is a layer or a track; aim cone selects it (input.h); camera or photo seeds the start (features.h, world.h). Built last because it depends on the untested SPACE app.

## Parts
| Part | New file | Reuses |
|---|---|---|
| Layer voice (synth-style, large parameter set) | layer.h | dsp.h, texture.h |
| Instance = 2 layers, mixer with tracks | mixer.h | engine.h |
| Parameter registry with ranges and links (cascade) | cascade.h | world.h macro axes |
| Vault lock randomiser (seed + combination, tumbler steps) | vault.h | orbit.h tumbler, gears |
| Learner: keep/discard votes narrow per-parameter ranges, with a floor | vibes.h | StyleControls |
| Candidate batch (N results from N seeds) | batch.h | vault.h |
| Name list (themed, no repeats until exhausted) | names.h | none |
| Vita app | vita/texgen/ | M1 audio thread, xmb.h, palette.h |

## Improvements proposed from what the project already shows
1. Replace the cubic resampler with a windowed-sinc one before any tape or varispeed stage (finding 4: 12 dB SNR at 15 kHz).
2. Make the photo hash tolerant (a perceptual hash) so a re-saved or retaken picture gives the same world (finding 5).
3. Use the measured cost data (B5, M1) to recalibrate the cost bank, which over-predicts (60.4 % predicted vs 48.8 % measured). Only after more runs.
4. Gesture record and replay (M2) and a last-known-good preset (M5) from STATUS.md: keep the last good candidate if a change makes the sound unusable.
5. Save and recall candidates as small text files so choices survive a crash, and add an undo for the learner.

## Builder's calls (mine, to confirm)
- Parameter ranges and link weights are first guesses; the learner starts neutral.
- Name theme and list size: the owner chooses.
- Track count: set by measurement (M1-style load test), not guessed. Per-effect cost at 444 MHz is 3 to 8 % of one core (B5).

## Open questions for the owner
1. Name theme?
2. Is each planet a layer, a track, or an instance?
3. Should the camera seed the start values, or only a chosen photo?
