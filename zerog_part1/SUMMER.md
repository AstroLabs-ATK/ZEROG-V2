# ZERO-G SUMMER (title ID `ZEROGSUM1`, unsafe VPK)

A pure summing-mixer / final-polish app for the PS Vita (PCH-1000 target). It imports up to 8 stems (WAV, 16/24/32-bit or float, mono or stereo) from `ux0:data/zerog_summer/in`, sums them to one stereo WAV through a per-stem clip gain stage, a modelled summing bus, passive-EQ models, voicing, three-band dynamics, compressor, tape, mid-band width and an adaptive true-peak limiter, and writes the result plus a report to `ux0:data/zerog_summer/out`. No reverb, no stem separation, no reference-file or spectrum matching.

## Honest status
| What | State |
|------|-------|
| DSP core (`clipstage.h`, `summingbus.h`, `summerchain.h`, `summerrender.h`, `summerio.h`, loudness, 1/3-octave, circuit solver, passive EQ, voicing) | **Tested on a PC**: 1074 checks pass, 0 fail (`make test`); ASan run clean through 1063 checks, rerun for the rest pending |
| `vita/summer/main.cpp` (UI, preview thread, mic recorder, render driver) | **Host syntax check only** against the VitaSDK and vita2d headers I had. Never compiled with vitasdk, never run on a Vita |
| VPK | **Not built.** CI job `summer` builds it; I cannot read CI, so paste the log if it fails |
| Sound | **Not judged by ear.** Circuit values are my own adjustable models, not measurements of any unit |

## Unknown until it runs on the Vita
- CPU cost of 8 stems with every stage on (PC: about 0.03 s CPU per audio second for 4 stems; not a Vita number). The Meters page shows CPU % and under-runs; a render is not real-time, so heavy settings only affect live preview.
- File read/write speed from the memory card, render time (the Render page shows an estimate after 2 %).
- Console mic quality (recordings are labelled low quality), UI layout on the real screen.
- LRA against EBU 3342; the resampler on real material.

## Live EQ changes
In live preview the passive EQ is redesigned by a worker thread (`eqasync.h`) so the audio thread never allocates; a change is heard a few milliseconds late and a restart (Triangle) keeps the EQ's ringing state. Renders design synchronously. Not timed on a Vita.

## Pages (SELECT + left/right changes page)
Stems, Clip, Summing, Tone (Iron/Tube/EQ/voicing), Dynamics (3-band, compressor, tape), Width, Finish (limiter, target, dither, null file, settings save/load), Meters, Render.

## Meters
31-band 1/3-octave of the processed sum, momentary and short-term LUFS, peak, L/R correlation, per-stem input RMS with a +-3 dB target zone around your calibration level, CPU load and under-runs. START plays/pauses (turn the volume down first), Triangle restarts, Square toggles Reference (plain sum, same delay as the limiter latency), Circle toggles loudness-matched A/B once a render with "Also measure Reference" has produced the matching gain.

## Outputs (`ux0:data/zerog_summer/out`)
`mix_<stamp>.wav`, `.report.txt` (per-stem peak/clips/DC, correlations, limiter reduction, final LUFS and true peak), `.settings.txt` (reloadable), and optional `_null.wav` (32-bit float, reference minus processed, loudness matched). Files are written to `.zgtmp` and renamed on success; a cancelled or failed render leaves nothing behind.

## Install
Copy the VPK from the CI artifact to the Vita and install with VitaShell. Needs HENkaku and the unsafe-homebrew prompt accepted (it writes to `ux0:data`).

## Not done
Settings recall is manual (Finish page Save/Load). No Vita run has happened, so none of the above has been confirmed there.
