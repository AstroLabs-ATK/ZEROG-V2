# ZERO-G: tests to run on your PS Vita (PCH-1000) and MPC

Nothing here has been run on hardware yet. VitaSDK is not installed in my workspace and package installs are off,
so I have NOT built anything for the Vita. The device calls named below (sceCtrl, sceTouch, sceMotion, sceCamera,
sceAudioOut, sceKernelGetSystemTime, scePowerSetArmClockFrequency) are from memory and unverified until a build succeeds.

Order is cheapest first. Stop at the first test that fails and send me the result: later tests depend on earlier ones.

## How the tests get onto the Vita (pick one)
1. GitHub Actions: I write a workflow that builds with the VitaSDK docker image and produces `.vpk` files you download.
   No installs on your PC. (The image name and behaviour are unverified.)
2. VitaSDK on your PC (WSL2 recommended on Windows): install, `cmake` + `make`, copy the `.vpk` to the Vita with
   VitaShell over USB or FTP.
3. If you already have a VitaSDK setup, tell me and I will just give you source and commands.

Every test app writes a CSV into `ux0:data/zerog/` named `<testid>_<timestamp>.csv`. Copy the folder to your PC
with VitaShell (USB or FTP) and send me the files. Each CSV has a header row, so I can analyse it without guessing.

Known so far: system software 3.65 (reported by you), HENkaku, game-card slot holds a microSD adapter; card is read on the PC.
The SDK and loader behaviour on 3.65 is unverified until the first test app runs.

## Phase A: no code needed (about 15 minutes)

| ID | Do | Send back | Decides |
|----|----|-----------|---------|
| A1 | Settings > System > System Information: note the system software version. Open VitaShell, note free space on `ux0:`. | version, free GB | which plugin loader and builds are possible |
| A2 | Connect the Vita to your PC with the Sony cable and VitaShell USB mode. Does the PC see `ux0:`? | yes/no | whether the cable works for deploying files |
| A3 | Camera app: take 3 photos and a 10 s video of (a) your iPad showing a plain white screen, (b) your monitor showing a checker pattern, (c) a lamp. Use medium brightness. Copy them to the PC. | the files | flicker or banding on screens, glare, camera exposure behaviour |
| A4 | Headphone output baseline: put `sweep_20-20k_48k_24bit.wav` (or an mp3 of it) on the Vita, play it at max volume with all sound effects and EQ off, record the headphone jack into the MPC line input, then run `python ir_measure.py analyse rec.wav`. | `rec.wav` | how flat and quiet the Vita output is. First test of whether a Vita can be a sound source |

Notes: A4 only works if the Vita music player will play the file you give it; if it will not play WAV, make an mp3
and tell me, because lossy compression changes what the measurement means.

## Phase B: small homebrew test apps (I write them, you build)

| ID | App | What you do | Pass looks like | Decides |
|----|-----|-------------|-----------------|---------|
| B1 | Sensor logger, 100 Hz | Run each scenario 30 s: (1) flat on a table, (2) flat while you tap the table beside it, (3) in your hands lying in bed, (4) roll over while holding it, (5) face down on the table, (6) walk 10 steps holding it at chest height | gyro drift while still is small and steady, accelerometer shows 1 g, taps do not move the gyro much | table-mode thresholds, clutch thresholds, the sign convention for face-up, whether the compass is usable at all |
| B2 | Touch and chord tester, Frobisher-style | Try every combination: front only, rear only, front+rear pinch, with L, R, L+R held. Log max simultaneous fingers per surface. Then answer yes/no per chord: comfortable for one minute? reliable? | pinch detected every time; no phantom touches from your palm; max fingers matches the plan | whether the chord grammar is physically possible, and which chords to drop |
| B3 | Camera feature viewer | Point at a wall, then cover with your hand, then dim the room, then point at a rug or textured fabric. App shows the macro axes live and logs them | `detail` and `edgeDensity` stay within about 0.1 when only the lights change; `lightMean` follows; noise reads higher in dim light | whether the photo features survive the Vita camera's auto-exposure, and whether exposure can be locked |
| B4 | Anchor target reader | I generate the target image first (tag or star field) and test it offline against blur and shrinking. On device, show it on your iPad, phone and monitor, and read it at 0.3, 0.5, 1, 1.5 and 2 m | read in at least 95 % of frames at 1 m from the iPad | which screen to use, and how far you can walk |
| B5 | Audio core benchmark | Run the crusher, 2x and 4x oversampled saturator and limiter on 2 and 4 voices at 333 and 444 MHz for 10 minutes. App logs time used per audio grain against the deadline, and any dropouts | worst grain under 50 % of its deadline, zero dropouts | how many voices, whether 4x oversampling is affordable, whether the camera analysis fits alongside |
| B6 | USB MIDI with the MPC | Install the kernel plugin with the note-support patch, connect to the MPC USB-A port. Check the MPC lists the Vita as a MIDI device. MPC sends a note on every 1/16 at 120 BPM for 5 minutes; the Vita logs arrival times. Also send a note from the Vita back to the MPC | MPC sees the device; every note arrives; timing jitter (standard deviation) under 1 ms | whether the Vita can be an instrument for the MPC at all |

B6 is the riskiest: it installs a kernel plugin that I have only tested on a PC. Before B6:
- Back up your `ur0:tai/config.txt`.
- Confirm how to start the Vita without plugins on your setup (taiHEN has a way, but check it yourself first).
- I validated the source of that plugin by reading its security-relevant parts, not all of its roughly 5,000 lines, and I have not built or run it on a Vita.

## Phase C: the rest of the rig
- C1: does the MPC's RCA input accept line level, or only phono? (check the manual and the input settings)
- C2: which type of TRS MIDI jack does the FM-1 use (type A or B)?
- C3: record the Vita headphone output into the MPC and listen: is the noise floor and level acceptable for sampling?

## What each result changes
| Result | Decision it unlocks |
|--------|---------------------|
| B5 slow or dropouts | use 2x oversampling or lower voice count; drop live camera analysis to 5 Hz |
| B2 chord unreliable | move that gesture to buttons; keep scope buttons as hold-or-latch |
| B1 compass unusable | heading from gyro only, re-zeroed at anchor time |
| B3 exposure cannot be locked | photo features rely on ratios only; add the printed or on-screen calibration patch |
| B4 short range | keep walking tracking as a later phase; use the sky dome |
| B6 fails | fall back to the "click tone" or audio-only route via the headphone jack; the MPC still records it |
