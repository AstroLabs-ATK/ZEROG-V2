# ZERO-G TEXGEN (texture generator)

**Status: written and tested on the PC only (the new `TG*` checks). The Vita app has been syntax-checked against the Vita headers with a host compiler. It has not been built by the VitaSDK or run on a Vita, and nothing has been judged by ear.**

## What it is
Four tracks. Each track has two synth layers (Level, Pitch, Wave, Tone, Reso, Motion, Rate, Drift, Sub, Noise, Spread) and a texture rack (Wobble, Dropout, NoiseBed, Worn, Vinyl, Stutter),
28 dials in all (`cascade.h`). Dials are linked: turning one moves others, one pass and at most two hops, so it cannot loop. All link weights are first guesses.

- **Vault** (`vault.h`): three dials of 0 to 99. The combination plus a step number gives every random draw, so a result is recalled exactly from its code, for example `37-81-04`.
- **Learner** (`vibes.h`): keep or discard a candidate and each dial's range moves toward or away from it. A width floor (0.12 of the dial) stops it collapsing to one sound.
  It learns what you keep; it does not know what sounds good. The learned ranges are saved in `ux0:data/zerog_texgen/ranges.txt`.
- **Candidates and names** (`batch.h`, `names.h`): five at a time, each with a galactic name (576 combinations, no repeats until all are used).
- **Mixer** (`layer.h`): tracks sum with gain, pan and mute. The layer cost (2 % of a core at 444 MHz) is an ESTIMATE; the texture costs come from your B5 run.
  If the audio thread is slow three blocks in a row, the app drops a track and says so on screen.
- **Photo and planets** (`planets.h`): optional `ux0:data/zerog_texgen/seed.jpg` leans the first candidates toward the picture (strength 0.4), sets the vault from a tolerant hash of the picture,
  and draws the four heaviest planets of its world as the tracks. The tolerant hash usually survives a 1 % change but can flip near a step edge.
  Aiming at a planet by moving the Vita is not in this version; L/R pick the track.

## Controls
L/R track, up/down candidate, Cross audition, Square keep (also saved as a file in `ux0:data/zerog_texgen/kept/`), Start discard, Triangle new batch, Circle mute,
left/right turn the vault dial (Select + left/right picks the dial), Select + Cross restore the track's previous sound, Select + Start for 1 s quits.

## Safety
The master level is soft-clipped and held near -9 dBFS peak. Start with the headphone volume low. It is unsafe homebrew (it writes to `ux0:data/`).

## Not done
Per-layer looper and chop, granular engine, reverb, a real tape stage and the better resampler (the cubic one is weak at high frequencies; the generator does not use it yet),
motion-sensor aiming, live camera. The load for four full tracks has not been measured on a Vita: run an M1-style test before trusting it.

## Update: one sound at a time, and all tracks play
- **No batches.** Cross = next random sound (it plays on the selected track straight away), Square = previous sound (history of up to 200), Triangle = keep (teaches the learner, saves to `kept/`, and is the sound "near" can stay close to), Start = dislike (teaches the learner, drops it, moves on), Circle = mute track, L/R track, left/right vault dial (Select picks the dial), Select + Square restores the track's previous sound.
- **Style.** Select + Triangle cycles: *learned* (default, ranges from what you kept and discarded), *near this sound* (a window around the sound on the selected track; up/down makes it tighter or looser), *free* (the whole of every dial).
- **Fix: tracks 2-4 were silenced.** The app limited playback to the tracks that fit a 55 % CPU budget computed from my unmeasured cost estimate; a random 4-track set estimates at about 118 % of a core, so it usually allowed one track. That estimate no longer decides. Every track with a sound plays, and the audio thread drops a track only if blocks really run late (3 in a row over 85 % of the deadline). The screen now says "Playing N of M tracks" and shows TRACK DROPPED when the real timing check drops one. PC tests LY1-LY3 and ST1-ST12. Not run on a Vita: if it starts dropping tracks there, that is real overload and the numbers on that line are the first measurement of layer cost.

## Update: solo, and you choose what gets dropped
- **Select + Circle** solos the selected track (only soloed tracks are heard; several can be soloed). **Select + Cross** drops the selected track for good, and again brings it back. Circle alone is still mute.
- If the audio thread measures the CPU running short (3 blocks in a row over 85 % of the deadline) it **warns on screen** and suspends the most expensive audible track *temporarily* (shown red, "SUSPENDED (CPU)") so the sound does not glitch while you decide. It never drops anything for good. Any change you make (a solo, a drop, a new sound) lifts the suspension; if it is still too slow it comes back within 3 blocks.
- Workflow: solo each track in turn to hear what it adds, then drop the one you can live without. A soloed set costs less CPU, so soloing is also the quickest way to check whether a track is the problem.
- PC-tested (SO1-SO6): who is audible, which track is suspended, that a lone track is never suspended. Not run on a Vita.
