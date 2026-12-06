# ZERO-G Vita backend: research and plan (draft 1, 2026-11-29)

Status: research only. Nothing in this file has been built. Every claim is marked
**[measured]** (from your B5 v4 run, `out/vita_B5v4_2026-11-29.csv`), **[sourced]** (a document I read, linked below),
or **[unverified]** (from memory or inference; check before relying on it).

## 1. What the backend has to do
The core (`include/zerog/*.h`) is portable C++17 and has no platform calls. The backend is everything around it on the Vita:

| Job | Vita API family | State |
|-----|-----------------|-------|
| Audio out at 48 kHz, steady, low latency | SceAudio | B5 opened a MAIN port, 256 frames, stereo, pinned high-priority thread, 0 late of 1500 blocks at 444 and 333 MHz **[measured]** |
| Threads and CPU placement | SceThreadmgr | Pinning to a core and priority 64 returned success **[measured]**; two cores in parallel gave 1.77x **[measured]** |
| Buttons, sticks, front and rear touch | SceCtrl, SceTouch | not tried (B2) |
| Motion (gyro, accelerometer) | SceMotion | not tried (B1) |
| Camera | SceCamera | not tried (B3); API details **[unverified]** |
| Files (samples, presets, logs) | SceIofilemgr | log writing works **[measured]** |
| Clock and power | ScePower | 444 and 333 MHz work, 500 refused without a plugin **[measured]** |
| Screen and UI | vita2d, SDL2 or raw GXM | not tried |
| USB MIDI or USB audio to the MPC | kernel plugin (third party) | not tried (B6); see section 6 |

## 2. Budget from your measurements (percent of one core at 48 kHz, 256-frame blocks)
| Chain | 444 MHz | 333 MHz | Worst block vs 5.33 ms deadline |
|-------|---------|---------|----------------------------------|
| Texture rack (six) | 18.6 % | 24.9 % | 21 % / 29 % |
| Character rack (five, Tube 2x) | 30.3 % | 40.5 % | 33 % / 44 % |
| Both racks, live audio, Tube 2x | 48.7 % | 65.1 % | 54 % / 71 % |
| Both racks, live audio, Tube 4x | 57.1 % | not run | 61 % |
Not included: synth voices, limiter, mixer, sample playback, UI, camera. Limits: one core, 8 s windows, tone-plus-noise input.
With `-O3 -ffast-math` the racks were 12-21 % cheaper (Iron and Worn about 2x), at slightly different numerics **[measured]**.
Lowering the memory bus to 166 MHz made no difference **[measured]**, so bus clock is a free power setting if it also saves power (not measured).

## 3. Proposed architecture (a proposal, nothing decided)
```
 input thread (60 Hz)  --\
 touch / buttons / gyro    \        lock-free param queue (SPSC)
 camera thread (5-10 Hz) ---+--> [ control state ] ----------------+
 UI thread (60 fps)      --/       (smoothed params)               |
                                                                   v
                          audio thread, core 0, priority 64:   process 256 or 128 frames
                          voices -> texture rack -> character rack -> limiter -> sceAudioOutOutput
                          (optional) rack worker on core 1 for a parallel chain
```
Rules the audio thread keeps: no allocation, no file I/O, no locks, no logging (same as the MPC SDK rules in your AGENTS.md); denormals set once at thread start (flush-to-zero made no measurable difference on this CPU, but it is free).

## 4. Findings from research
1. **Audio port.** `sceAudioOutOpenPort(type, len, freq, mode)`; the header lists a minimum length of 64 and a maximum of 65472 frames
   [S1], and port types MAIN, BGM, VOICE, VOICE_COMPRESSED [S1]. SDL's Vita backend notes the main port needs 48 kHz and
   falls back to the BGM port otherwise [S2]. I do not yet know whether `len` must be a multiple of 64 or whether
   `sceAudioOutOutput` blocks until the buffer is consumed: **[unverified]**, though B5's wall/expected of 0.9995 suggests it blocks.
2. **Latency choice.** B5 used 256 frames (5.3 ms). 128 frames (2.7 ms) halves the deadline, so the worst-block margin shrinks;
   64 is the documented floor. Do not pick below 128 until measured. Expected cost scales with block length but per-block overhead does not **[unverified]**.
3. **Threads.** `sceKernelCreateThread(name, entry, priority, stack, attr, cpuAffinityMask, opt)` takes an affinity mask [S3]; the main
   thread's stack size and affinity can be set by exporting `sceUserMainThreadStackSize` and `sceUserMainThreadCpuAffinityMask` [S4].
   Homebrew can raise the main-thread priority by passing a lower number (SDL uses -20 for time-critical on a related platform) [S5].
4. **Memory.** With newlib, the default heap is reported as 128 MiB, set by exporting `_newlib_heap_size_user` [S6]; sceLibc has a
   separate heap set by `sceLibcHeapSize` [S4]. How much RAM is really free to the app on a PCH-1000 is **[unverified]**: add a probe to B-series (allocate until failure).
5. **Motion.** `SceMotionSensorState` has accelerometer and gyro, and the headers document different at-rest readings for OLED and LCD models [S7]. Yours is an OLED (PCH-1000), so thresholds must be set from your own B1 data, not the LCD values.
6. **Graphics.** Three realistic options: `vita2d` (simple GPU 2D, no shader dependency), SDL2 (portable, has hints to disable the front or rear touch [S8]),
   `vitaGL` (OpenGL ES2 wrapper). vitaGL needs `libshacccg.suprx` extracted and decrypted on the console [S9], an extra step for you. For a texture
   instrument UI, `vita2d` or SDL2 is enough. Choice pending.
7. **Camera.** I could not find a usable reference for the Vita camera API in this pass **[unverified]**. B3 stays the way to learn what frame sizes, rates and exposure control exist.
8. **Existing project in the same space.** Intermynd's DS-8 Drumstream is a Vita drum synth and sampler that uses a USB audio/MIDI kernel plugin; its authors describe the plugin's latency as "decent, but not exceptional" [S10, S11].

## 5. Milestones (each ends in a test you can run)
| # | Deliverable | Pass looks like |
|---|-------------|-----------------|
| M1 | Audio engine skeleton: audio thread, param queue, both racks, limiter, a test voice. Logs worst block and late blocks | 0 late blocks for 10 min at 444 and 333 MHz; worst block under 60 % |
| M2 | Input layer: buttons, sticks, front and rear touch, gyro to param mapping, with a log mode | latency from touch to param change measured; no dropped events |
| M3 | Sample loading: WAV from `ux0:data/zerog/`, streaming off the audio thread | no underruns while loading in the background |
| M4 | UI shell (vita2d or SDL2): meters, rack toggles, clock profile | 60 fps with audio running, no extra late blocks |
| M5 | State and presets: save/load, crash-safe log | state survives power-off |
| M6 | Camera features feeding the macro axes (B3 results first) | features stable under auto-exposure |
| M7 | Optional USB MIDI/audio to the MPC | see section 6 |

## 6. USB MIDI and audio: what exists, and the risk
There is a third-party taiHEN kernel plugin, `psvita-usb-audio-midi` (MIT, 6 commits, 19 stars at the time I read it [S11]).
It claims MIDI clock and transport in both directions, 10-channel 48 kHz S16 audio out of the Vita (master plus eight tracks) and stereo in [S10, S11].
An app takes a process-owned "lease" on the USB device, and releasing it or closing the app restores the previous USB state [S11].
Cautions, all from its README [S11]: experimental, use at your own risk, do not run alongside `vita-udcd-uvc` or `vitastick`,
hold L at boot to skip plugins if there is a conflict, the USB product ID is not assigned, and the plugin version must match the app (v0.2 is not compatible with DS-8 v0.6.x [S10]).
**I have not reviewed its source** beyond its README: per your standing rule, validate before recommending. The earlier B6 plan said I read the security-relevant parts of a similar plugin; that was a different review. I would do a fresh read of the repo (kernel hooks, memory handling, build provenance) before you install anything.
You install it yourself on the Vita; I never do.

## 7. Decisions (2026-11-30)
Decided by you: **2** (no Tube oversampling: ship Tube at 1x, "we will need the cpu"). Defaults I proposed and you did not object to: 1, 3, 4, 5, 6. Change any of them and this table is the place to do it.
| # | Decision | Value | Basis |
|---|----------|-------|-------|
| 1 | Block length | 256 frames; make it a compile-time constant and measure 128 in M1 | worst block 2.89 ms of 5.33 ms, both racks, Tube 2x, 444 MHz **[measured]** |
| 2 | Tube oversampling | **1x (decided by you)**. Tube 1x: about 3.2 % of a core at 444 MHz in the module test (O2, noise) **[measured]**; Tube 2x 10.0 %, 4x 18.4 % | CPU headroom for synth, UI and camera. Cost: more aliasing. Plain tanh(4x) on a 9 kHz sine alias level is -11.8 dB re the fundamental without oversampling and -81.2 dB with 4x **[measured, tanh test D2h/D2i, not the Tube module; 2x not measured]** |
| 3 | Compiler flags | stay `-O2`; revisit `-O3 -ffast-math` only if the budget gets tight | fast-math changes numerics and can weaken NaN and denormal safety **[unverified for this code]** |
| 4 | UI toolkit | `vita2d` | no shader library step; `vitaGL` needs `libshacccg.suprx` [S9] |
| 5 | MPC link | not required at launch; headphone out first; M7 later, after a source review | plugin source not reviewed [S11] |
| 6 | Second core | keep free for synth, UI, camera; racks on core 0 | 1.77x parallel gain exists **[measured]** but is not needed |
Open follow-ups: measure the Character rack with Tube 1x directly (the Tube 2x figure of 30.3 % and the no-Tube figure of 21.0 % bracket it; my estimate is about 24 % **[unverified]**); decide whether aliasing at 1x is acceptable by ear.

### Tube anti-aliasing experiments (agreed 2026-11-30, all to be measured before they are kept)
- **ADAA1** on the Tube table (one antiderivative table per colour, drive-independent: y = F(d*x)/d). Desktop alias test: about 6-17 dB better than 1x at high drive and high pitch, less than 2x there **[measured, desktop, prototype in /tmp, not in the repo]**. Vita CPU cost **[not measured]**.
- **Band split**: only the band below a crossover goes through the Tube, the highs pass dry. You may drop this later by ear.
- **Dynamic version of the band split** (your idea): move the crossover down when drive times high-band energy is high. Open questions: detector speed, filter-modulation artifacts, tone change. **[not built]**
- Float Tube rows in B5 are inconsistent (4x cheaper than 2x) and need a recheck before they inform any choice **[unverified]**.

### M1 build status (2026-11-30)
Written: `include/zerog/engine.h` (tested on PC) and `vita/m1_audio/` (PC stand-in run only). Not done: a Vita run.
Boot sequence: hold L for 333 MHz; 2 s self-test at 128 frames (needs zero late blocks and worst block under 90 % of
its deadline), else 256; offline cost measurement of each Tube mode (best of three, differential against Tube off,
written into the cost bank); then live audio with the governor. Log: `ux0:data/zerog/M1_log.csv`, `M1_DONE.txt` on a clean exit.
Controls: Cross tube mode, Circle voice, Square texture on/off, Triangle character on/off, R governor, Start+Select quit.
Thermal soak (added 2026-12-05): Select starts it, L+Select also loads the two spare cores; Select again stops it. Worst-case chain
(everything on, 4x Tube, governor off) for up to 15 min. One `THERM` row every 5 s: raw and converted battery temperature, battery %,
load, late blocks, and every 30 s a fixed-workload clock probe (`probe_vs_start` above 1.1 means the clock slowed: throttling).
It stops by itself above 48 C battery temperature or under 10 % battery. Limits: the only temperature the app can read is the BATTERY's
(a slow proxy; the SoC die temperature is not available to a user app as far as I know), and the unit of the raw value is not verified
(values above 200 are taken as centi-degrees). Only a before/after comparison on the same console would show what the paste did; there is
no baseline from before the paste, so compare against room temperature at the start and the rise per minute.

What to check on the Vita: the SELFTEST rows (does 128 pass?), the TUBECOST rows (replace the ADAA, split and dynamic ESTIMATES),
late blocks and EVENT rows during a few minutes of play, and by ear whether ADAA, split and dynamic sound better than 1x.

## 7b. Original open decisions (kept for reference)
1. Latency target: 256 frames (measured safe) or try 128?
2. Default Tube oversampling: 2x (10 % of a core) or 4x (18 %)?
3. Compiler flags: ship `-O3 -ffast-math` for the racks (12-21 % cheaper, slightly different numerics), or stay on plain `-O2`?
4. UI toolkit: `vita2d`, SDL2, or vitaGL?
5. Is the MPC link required at launch (adds M7 and a kernel plugin), or is headphone out to the MPC enough for now?
6. Do you want the second core used for a parallel rack, or kept free for the synth and UI?

## Sources
- S1 https://docs.vitasdk.org/group__SceAudioUser.html and https://docs.vitasdk.org/audioout_8h.html (audio API: granularity 64 to 65472, port types)
- S2 SDL Vita audio backend note (main port needs 48 kHz): search result in this session (gitlink mirror of libsdl-org/SDL)
- S3 https://docs.vitasdk.org/kernel_2threadmgr_2thread_8h.html (sceKernelCreateThread with cpuAffinityMask)
- S4 https://www.github.com/vitasdk/vita-toolchain (exports `sceUserMainThreadStackSize`, `sceUserMainThreadCpuAffinityMask`, `sceLibcHeapSize`)
- S5 SDL PSP thread priority mapping (-10 high, -20 time critical): search result, hg.libsdl.org (a different platform; Vita value **[unverified]**)
- S6 https://vita-rust.github.io/book/dev/mem.html (newlib heap 128 MiB default, `_newlib_heap_size_user`)
- S7 https://docs.vitasdk.org/group__SceMotionUser.html
- S8 https://wiki.libsdl.org/SDL2/README-vita (touch hints, Vita has two touchscreens)
- S9 https://github.com/TheOfficialFloW/vitaGL (needs libshacccg.suprx)
- S10 https://www.gamebrew.org/wiki/USB_Audio_and_MIDI_Vita
- S11 https://github.com/intermynd-instruments/psvita-usb-audio-midi
