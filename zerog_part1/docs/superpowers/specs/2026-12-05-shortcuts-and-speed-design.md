# ZERO-G shortcuts and speed tools: design

Date: 2026-12-05. Status: draft for approval (builder-checked). Nothing here is built.

## Intent
The user wants the Vita (PCH-1000, HENkaku Ensō 3.65, SD2Vita) to have more shortcuts and to feel faster,
"all of them and more". They build each batch on CI and test it on their Vita before the next batch is made,
so every piece must be testable on its own and must say plainly what was and was not verified.

## Goals
- Shortcuts that work anywhere, including inside games (ZERO-G Combos).
- Faster boot and app launch by cleaning up the taiHEN plugin setup (ZERO-G Boot Doctor).
- Numbers instead of claims: measure storage and system speed before and after any change (ZERO-G Speedcheck).
- More free space and a tidier memory card without risk (ZERO-G Storage Tidy, the "and more" item).

## Non-goals
- Re-implementing tools that already do the job well: overclocking (PSVshell), render resolution (VitaGrafix),
  remapping (reVita), faster storage drivers (Turbo Storage, IOStaging), Wi-Fi tuning (Wi-Fi Turbo), CPU affinity
  (AffinityChanger), lock-screen skip (NoLockScreen). Speedcheck can measure them; nothing here replaces them.
- Replacing LiveArea or patching system files.
- Anything to do with piracy or DRM.

## Anti-goals (failure even if it "works")
- A Vita that will not boot, or a plugin that crashes games the user did not opt into.
- Any file deleted or rewritten without a backup and an undo.
- A speed claim shown to the user that was not measured on their device.
- Running or installing anything on the user's Vita on their behalf (they install and test themselves).

## Constraints
- Toolchain: VitaSDK in CI (`vitasdk/vitasdk:latest`, GCC 15.2), CMake, existing `.github/workflows/vita.yml`.
- Code style of the repo: header-only portable C++17 core in `include/zerog/`, PC tests in `tests/` run by `make test`,
  thin Vita glue in `vita/<app>/`. Apps use vita2d and the existing `xmb.h`/`palette.h` look.
- Plugins follow `vita/hud`: `-nostartfiles`, private heap from `vita/common/plugin_rt.h`, no newlib start-up,
  `unset(VITA_ELF_CREATE_FLAGS ...)` before every `vita_create_self`, and `zerog_vita_sce_headroom` if the
  "segment 1 overlaps" error appears.
- Unsafe apps (needed to write `ur0:`) must say so in their README.
- Recovery is always "hold L while powering on" (taiHEN skips plugins). Every plugin README repeats it.

## Approaches considered (the user picked "all of them, and more")
1. Combos (plugin): shortcuts anywhere. Biggest daily benefit, highest risk (runs inside games).
2. Boot Doctor (app): faster boot/launch by fixing `ur0:tai/config.txt`. App only, edits a boot-critical file.
3. Speedcheck (app): measurements. No risk, makes the others honest.
4. Storage Tidy (app, added as "more"): space and tidiness. App only, moves files, never deletes.
Delivery order (my call, so the user can test apps while plugin work waits for HUD to be confirmed):
**Wave A: Speedcheck, Boot Doctor, Storage Tidy. Wave B: Combos** (starting with a probe build).

---

## 1. ZERO-G Speedcheck (`ZEROGSPD1`, unsafe app: it lists `ux0:app` and writes outside its own folder)
What it measures, each run labelled and timestamped:
- Storage, for every mounted device found among `ux0:`, `uma0:`, `imc0:` (not `ur0:`: internal flash is small and
  we avoid wear; it gets a read-only directory-scan test only):
  sequential write and read of a 32 MiB file in 256 KiB blocks (MB/s), random 4 KiB reads over that file
  (operations/s, 2 s), and "many small files": create, stat, read and remove 200 files of 4 KiB (files/s).
  The test file lives in `<dev>data/zerog_speed/tmp/` and is always removed, also after a crash (checked at start).
- Directory scan: time to list `ux0:app/` and read each app's `sce_sys/param.sfo` (what launchers and VitaShell do).
- CPU and memory: reuse the B5 single-thread integer loop and a 16 MiB memcpy, so clock changes show up.
- Reported clock values from `scePowerGet*ClockFrequency` (shown as "reported", not proof).
Results: appended to `ux0:data/zerog_speed/results.csv` (one row per test per device). Screen shows the run and the
difference from the previous run with the same label set. Labels are picked from a fixed list ("baseline",
"after plugin change", "after Boot Doctor", "custom 1..3") so no on-screen keyboard is needed.
Honesty rules: each number shows its spread over 3 repeats; a change smaller than the spread is shown as "no clear change".
Cache effects: reads are done after writing a file larger than any OS cache we know of is assumed to hold;
the README states that this is an assumption.

## 2. ZERO-G Boot Doctor (`ZEROGDOC1`, unsafe app)
Finds the live config: taiHEN uses `ux0:tai/config.txt` when it exists and ignores `ur0:tai/config.txt`.
Boot Doctor reads both, edits only the live one, and if both exist warns at the top that the `ur0:` copy is not
being used (it never merges or deletes either). Backups go to `ur0:data/zerog_doctor/backup/` with the source
path recorded, so undo restores the right file. Then it lists findings, most important first:
| Finding | Why it matters | Offered fix |
|---|---|---|
| Line points to a file that does not exist | taiHEN tries and fails every boot/launch | comment the line out |
| Same plugin listed twice in one section | loaded twice, may crash | comment the duplicate |
| User plugin under `*ALL` | loaded into every app and game, adds launch time and crash surface | report only, with the list of games it touches (moving it to per-game sections is the user's call) |
| Plugin file on `ux0:` | slower to load at boot than `ur0:` (community guidance; not measured here) | copy file to `ur0:tai/` and change the path, original left in place |
| Kernel plugin (`.skprx`) outside `*KERNEL`, or user plugin (`.suprx`) inside it | will not load / may hang | report only |
| `henkaku.suprx`/`henkaku.skprx` lines missing or moved | Ensō/HENkaku settings may break | report only, never touched |
Applying: shows the exact before/after lines, needs a 1.5 s hold, writes a backup
`ur0:data/zerog_doctor/backup/config_<YYYYMMDD_HHMMSS>.txt` first, writes the new file to a temp name, then renames.
"Undo last change" restores the newest backup. It never deletes a line (only comments with `# zerog-doctor:`),
never edits `*KERNEL` lines, never deletes plugin files. After a change it tells the user to reboot and how to recover
(hold L). Speedcheck before/after is suggested on the result screen.
Also lists: total plugins per section and an estimate of how many plugins each game loads.

## 3. ZERO-G Storage Tidy (`ZEROGTDY1`, unsafe app)
Finds, with sizes:
- `ux0:data/<TITLEID>`-style folders (name matches a title id pattern) whose title is not found in `ux0:app`,
  `ur0:app`, `uma0:app`, `ux0:pspemu` or an inserted cartridge. These are shown as "not installed here, may belong
  to a cartridge or another device", never pre-selected; the user ticks each one.
- Leftover installer files: `*.vpk` and `*.pkg` under `ux0:downloads/`, `ux0:download/` and `ux0:` root, plus `ux0:temp/`.
- Empty folders under `ux0:data/`.
- Large files list (top 20 over 100 MB) for the user to judge; no action offered.
Action: "move to trash" moves the chosen items into `ux0:zerog_trash/<YYYYMMDD_HHMMSS>/` keeping their paths,
and writes a manifest. "Restore" moves them back. "Empty trash" is a separate screen with the total size and a
1.5 s hold. Never touches `ux0:app`, `ux0:patch`, `ux0:addcont`, `ux0:license`, `ux0:user`, `ur0:`, `vs0:`,
`os0:`, or save data. Unknown folders are reported, never offered for moving.

## 4. ZERO-G Combos (plugin + settings app `ZEROGCMB1`), Wave B
Purpose: user-defined button combos that work in games and on LiveArea.
Actions (v1): return to LiveArea, launch a chosen app, screenshot, mute/unmute, brightness up/down,
toggle ZERO-G FX, show/hide ZERO-G HUD, suspend. Combos are a held chord (e.g. L+R+Down for 0.5 s); default combos
avoid START (some games soft-reset with it) and the system's own PS-button chords.
Config: `ur0:data/zerog_combos/config.txt`, plain text, written by the settings app, re-read when changed.
Off by default: the plugin does nothing until at least one combo is saved in the app.
**Architecture is decided by a probe first** (milestone B0), because it depends on facts not checked yet:
- Can a user plugin in SceShell (`*main`) read buttons while a game is in front? If not, the combo detector must
  be a kernel plugin (as reVita is) or live in each game process (`*ALL`).
- Which process may launch another app or return to LiveArea (`sceAppMgr*` from a game process vs. SceShell).
- Which screenshot, volume and brightness calls are callable from user mode on 3.65.
B0 is built in the same batch as Wave A (my call: it only logs, and it is only loaded if the user adds it under
`*main` for one boot and removes it afterwards). B0 is a tiny plugin + app that logs these answers to `ux0:data/zerog_combos/probe.txt`; the user runs it and sends
the file. B1 (the real plugin) is designed from that file, and that design gets a short addendum here first.

## Shared pieces (PC-tested headers)
- `include/zerog/taicfg.h`: taiHEN config parser and rewriter (sections, comments, CRLF/LF, paths, unknown lines kept
  byte-for-byte). Tests: round-trip of real-world configs, each finding, apply/undo.
- `include/zerog/speedstat.h`: timing statistics (median, spread, "clear change" rule), CSV rows.
- `include/zerog/tidy.h`: rule engine on a virtual file list (what is offered, what is protected), trash manifest.
- `include/zerog/combos.h`: chord matcher (hold time, release, no double fire, conflicts), config parser.
- Vita glue: `vita/speed/`, `vita/doctor/`, `vita/tidy/`, later `vita/combos/`; one CI job each in `vita.yml`.

## Decided by the user
- Build all four, plus more ("lets do them all and more").
- User builds and tests each batch before the next one is made.

## My calls (correct any)
- Wave order and title ids above; Storage Tidy as the "and more".
- Never delete: comment out lines, move files to a trash folder.
- Combos waits for a probe build and for HUD to be confirmed on hardware.
- Fixed label list in Speedcheck instead of an on-screen keyboard.
- One CI batch: Speedcheck, Boot Doctor, Storage Tidy and the Combos probe (B0) together; the user tests them and
  reports before B1 (the real Combos plugin) is designed.
- Speedcheck is unsafe and skips write tests on `ur0:`.
- Boot Doctor edits whichever taiHEN config is live (`ux0:` wins when present).
- Storage Tidy treats a data folder as installed if its title is on any device or cartridge; others are never pre-selected.

## Left to the builder
- Exact screen layouts (follow the PERF/PLAYER XMB style), file-scan pacing, error wording.

## Later ideas (not in this design)
Per-game auto-actions (brightness/volume/FX preset when a game starts), battery-saver switch at low charge,
a ZERO-G quick-menu row for the tools.
