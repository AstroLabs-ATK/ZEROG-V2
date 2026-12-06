# ZERO-G PERF: per-game clocks and graphics, with a test first

**State: written and unit-tested on a PC. Never built with VitaSDK and never run on a Vita.** Nothing here has touched your Vita.

## What it is, and what it is not
ZERO-G PERF is a VPK that lists your installed games and, for each one, writes two small settings files that two existing plugins read:

| Setting | Written for | Read by | When it takes effect |
|---|---|---|---|
| CPU / GPU / BUS / XBAR clocks | `ur0:data/PSVshell/profiles/<TITLEID>` | **PSVshell** (Electry) | next time the game starts |
| Render scale (IB), FPS cap | a marked block in `ux0:data/VitaGrafix/config.txt` | **VitaGrafix** (Electry) | next time the game starts |

It does **not** change clocks or resolution itself, and nothing is live: there is no scroll wheel or hotkey for render resolution, because VitaGrafix patches a game's graphics set-up once, at launch. There is also no "CPU % limit" in this stack: nothing on the Vita caps CPU load. The closest levers are lower clocks and an FPS cap.

## Needs
1. PSVshell installed (3.65 quick installs include it) and **one profile saved in it by you** (open it with SELECT+UP, press X on "save profile"). The app copies that file's layout and version tag, because the layout depends on how PSVshell was compiled (40 or 28 bytes) and cannot be known from source. Without that file the app writes nothing and says why. PSVshellPlus profiles are in a different format and are refused.
2. VitaGrafix installed, for render scale and FPS. Only games with a patch in the official list can use them; the row says "no patch for this game" otherwise.
3. The VPK installs as an **unsafe** app (it must write `ur0:`). If the write fails it saves a copy in `ux0:data/zerog_perf/out/` for you to copy over with VitaShell.

## Using it
Pick a game, then: left/right changes a row, Cross toggles "game default" / manual on a clock, Triangle cycles presets (Stock, Battery saver, Balanced, Max performance), Square runs the test, Start (hold) applies, "Reset" removes the profile and the graphics block.

## The test (Square)
1. The app benchmarks itself for 3 s at its current clocks (a single-thread integer loop, which tracks the CPU clock).
2. It saves a trial profile under its **own** title id, relaunches itself so PSVshell applies it, and benchmarks again.
3. The result says whether the second score rose as the clock change predicts: "Faster as expected", "less than the clock suggests", "The clock did not really change", or "Slower". That check is the point: PSVshell *reports* the clock it was asked for, so the benchmark is what shows it took effect.
4. If the app crashes or the Vita hangs during the second run, the next launch finds the unfinished test, removes the trial profile and warns you. A battery temperature of 55 C stops a test (50 C warns). Those limits are this project's choice, not Sony's.
5. A CPU clock above 444 MHz can only be applied after a passed test **for those exact clocks**, and needs a 1.5 s hold.

## About 500 MHz (read before using)
- 444 MHz is Sony's own top step. 500 MHz is beyond it. Sources disagree on what the chip really runs at: PSVshell shows 500; one forum post says the limit is about 498; LOLIcon's author says about 494. Treat "500" as a label.
- From the PSVshell source (commit 9a47b0e): for any request above 444 it first sets 444, then writes a clock multiplier through `ScePervasive` and patches a stored frequency value. It is a hack on undocumented firmware functions. Its own changelog mentions a rare crash while a 500 MHz profile was being applied.
- Heat, battery life and long-term wear at overclock are **not** something I can measure. A crash at 500 is the likely failure; hardware damage is possible in principle and I cannot rule it out. You apply it; I do not.
- LOLIcon is a different overclock plugin and reportedly conflicts with PSVshell. Do not load both.
- "I believe I have it unlocked": whether yours is cannot be confirmed from here. If PSVshell is installed and the test says "Faster as expected" at 500, it is. If it says "did not really change", it is not applying.
- PSP/PSX games run on separate emulation hardware and are unaffected by these clocks.

## Render scale
The ladder is 0.5x to 2.0x of 960x544 (480x272 up to 1920x1088). Which values a game tolerates is a per-game matter: the official patch list has each game's own patch, and some games only work at specific sizes. Too high can crash or glitch the game. The app only writes `IB=WxH` (and `FPS=n`), between `# zerog-perf begin/end <TITLEID>` comment lines. VitaGrafix stops reading at the first invalid line, so the writer produces only valid lines, and your first config is backed up once as `config.txt.zerog-backup`.

## Sources reviewed (validate-sources)
- Electry/PSVshell, master `9a47b0e` (2019-12-21; tags v1.0, v1.1, v1.2beta exist; no licence file in the repo; GameBrew lists the licence as "Mixed"): read `main.c`, `oc.c`, `profile.c`. Checked: the 500 MHz mechanism, the profile struct and file path, version tag `PSVS0100`.
- Electry/VitaGrafix master `65b6ee3` (GPL-3.0) and Electry/VitaGrafixPatchlist `0091bf1` (2026-09-03): read the config parser, the line reader (comments and blank lines are ignored; the first invalid line aborts) and the patch feature tags `@FB @IB @FPS @MSAA`.
- Not reviewed: the compiled releases you would actually install, any binary, `gui.c`, `perf.c`. Check release files against the maker's hashes and scan them yourself.
- Mismatch to know about: GameBrew lists PSVshell "1.2beta, 2020/10"; the canonical master I read says v1.1. Releases may differ from master, which is another reason the profile tag is copied from your own file.

## Not verified
Nothing was built or run on a Vita. In particular: the VPK has not been compiled with VitaSDK; the relaunch with `sceAppMgrLoadExec` is untested; I could not confirm that an app can write `ur0:data/PSVshell/profiles/` on your setup; whether PSVshell applies a profile to this app at relaunch; and the benchmark thresholds are my own heuristics, not measured on hardware.

## Frame data advice (from the HUD log)
Open a game in Perf and choose the last row, "Frame data advice". Perf reads `ux0:data/zerog_hud/sessions/<TITLEID>.csv` (the HUD's best-minute file) first, and falls back to `ux0:data/zerog_hud/frames.csv`; it takes the last 10 minutes for that game and lists suggestions.
Choosing a line that says "stage" puts the change into the editor; nothing is saved until you hold Apply as usual.

To collect data: in the HUD app set "Frame log for Perf" to **best minute** (no constant logging), play the game normally for a few minutes, then open Perf.
In best-minute mode the HUD keeps a rolling 12-row (one minute) window, scores each window for dropped frames against the best average seen, busy core and long frames, and keeps only the most intense one (a new window must beat it by 10 %). It rewrites `sessions/<TITLEID>.csv` at most every 30 s and at most 8 times per session; a game that never struggles produces one smooth minute, which Perf reads as 'leave it alone'. Setting **all (every 5 s)** appends to `frames.csv` as before. Needs one full minute of play; the first 5 s row is skipped. Not verified on a Vita: whether a game's process may write there. A row is written every 5 s, with the title id,
average and 1 % low fps, worst frame, display size, main render size, CPU clock, busiest-core load and battery temperature. Rows from older HUD versions (no `v2,` start) are ignored.

What the advice does (logic in `include/zerog/frameadvice.h`, tested on the PC):
- fewer than 6 rows: asks for more data;
- smooth (1 % low not under 85 % of the target for at least 90 % of rows): leaves the game alone, and may offer one render-scale step up as a test;
- dropping: a busy core (85 % or more) points at the CPU (up to 444 MHz, never beyond); otherwise at the GPU (222 MHz); it also offers one render-scale step down and, for a game averaging
  well under 60 (or 24), a steady 30 (or 20) fps cap;
- battery at 50 C or more: tells you to cool down and offers no clock increase;
- it also warns when the game rendered at a size or fps different from what Perf asked for ("may not be applying").

Honest limits: the log cannot prove whether a game is CPU or GPU limited; the busiest-core reading is only a clue. All thresholds are first guesses. The target fps is inferred from the data
(an average clearly above 30 means a 60 fps game dropping) unless you set an FPS cap. Nothing has been run on a Vita. The HUD reads the game's title id with `sceAppMgrAppParamGetString`;
if that call is refused inside a game, no rows are written (the log stays empty rather than guess).
