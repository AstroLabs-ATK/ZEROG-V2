# MPC: one tight texture insert (plan, not built yet)

Goal from you: one insert that packs many characters, because the MPC has few inserts. All six texture modules fit one plugin.
The character rack stays ZERO-G only.

**Suggested name:** Texture Rack. **Latency:** 192 samples (4 ms) reported to the MPC, constant whatever is switched on (Wobble's centre delay).

## Parameter map (order is permanent once shipped; append only)
| # | Name (<= 12) | Type | Notes |
|---|---|---|---|
| 0 | Trim | knob, +-6 dB | harmless trim, as the SDK rule requires |
| 1 | Power | switch | whole insert, bit-exact bypass delayed by the latency |
| 2 | Wobble | knob 0..1 | |
| 3 | Worn | knob | |
| 4 | Dropout | knob | |
| 5 | Vinyl | knob | |
| 6 | Noise | knob | |
| 7 | Stutter | knob | |
| 8-13 | Wobble On, Worn On, Dropout On, Vinyl On, Noise On, Stutter On | six switches | each a 12 ms click-free crossfade |
| 14 | Vinyl RPM | choice 33 / 45 | |
| 15 | Noise Type | choice Hiss / Tape / Dust | |
| 16 | Noise Mode | choice Static / Follow / Duck | |
| 17 | Stutter Size | choice 40 / 80 / 160 ms | |
| 18 | Mix | knob | dry/wet around the chain, dry delayed by the latency |

Knob FX (max 3 + 3, permanent once chosen): knobs Wobble, Worn, Noise; shift knobs Vinyl, Dropout, Stutter. Enables and selectors live on the screen pages.
Pages: ONE (Wobble, Worn, Dropout), TWO (Vinyl, Noise, Stutter), SWITCHES, MIX.
Programs (positional values, built from the existing modules): Cassette (Wobble 0.4 + Worn 0.5 + Noise Tape), Dusty (Vinyl 0.6 + Worn 0.3), Broken (Dropout 0.7 + Wobble 0.7 + Stutter 0.3), Off.

Rules that already hold in the code: no allocation after prepare; no per-sample transcendentals (the control-rate `exp` / `pow` calls run every 16-32 samples or on a parameter change; the
only per-event call is `std::exp` for a crackle click, at most 400 times a second); deterministic; denormal-safe.
Needs checking before shipping: `std::exp` per Vinyl click against the repo rule (swap for `exp2Fast` from the SDK if you want it strict), and the hardware CPU with all six on (host: about 0.5 % of a laptop core).
