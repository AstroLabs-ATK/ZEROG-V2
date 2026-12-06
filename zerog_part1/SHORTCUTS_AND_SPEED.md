# ZERO-G Speedcheck, Boot Doctor, Storage Tidy and the Combos probe

**State: the rules are tested on a PC (`make test`: taiHEN config, timing statistics, tidy rules). The Vita apps were only
syntax-checked against vita-headers on a PC. None of it has been built with VitaSDK or run on a Vita yet.**
Design: `docs/superpowers/specs/2026-12-05-shortcuts-and-speed-design.md`. Plan: `docs/superpowers/plans/2026-12-05-shortcuts-and-speed.md`.

All three apps are **unsafe** homebrew (they read or write outside their own folder), so "Enable Unsafe Homebrew" must be on in HENkaku settings.
If anything stops your Vita from starting: **hold L while powering on** (taiHEN then skips plugins).

## ZERO-G SPEEDCHECK (`ZEROGSPD1`)
Measures, 3 times each, and saves to `ux0:data/zerog_speed/results.csv`:
| Test | What | Unit |
|---|---|---|
| seq_write / seq_read | 32 MB file in 256 KB blocks, on `ux0:`, `uma0:`, `imc0:` (whichever exist) | MB/s |
| rand_4k_read | 4 KB reads at random places in that file for 2 s | ops/s |
| small_files | create, read and remove 200 files of 4 KB | files/s |
| app_scan | list `ux0:app` (and `ur0:app`) and read every `param.sfo` (what launchers do) | ms (lower is better) |
| cpu_loop / memcpy | the same integer loop as ZERO-G PERF; 8 MB memory copies | iter/ms, MB/s |

Pick a label (baseline, after plugin change, after Boot Doctor, custom 1-3) and press Cross. Each result is compared with the last run
that had the **same label**: "better"/"worse" only when the ranges of the 3 repeats do not overlap and the medians differ by at least 3 %;
otherwise "no clear change". Nothing is written to `ur0:`. Not known: how much the system's file cache speeds up the read right after the
write (so seq_read may look better than a cold read).

**Use:** run "baseline", install or change something, reboot, run again with the label that says what you changed.

## ZERO-G BOOT DOCTOR (`ZEROGDOC1`)
Checks the taiHEN config that is really used (`ux0:tai/config.txt` if it exists, otherwise `ur0:tai/config.txt`; it warns when both exist).
| Finding | Fix offered |
|---|---|
| plugin type in the wrong section (.skprx outside *KERNEL, .suprx inside) | none, information only |
| file not found | comments the line out (not for *KERNEL lines) |
| same plugin twice in one section | comments out the second |
| no henkaku line at all | none |
| user plugin under *ALL (loaded into every app and game) | none: moving it to single games is your call |
| plugin on `ux0:` | copies it to `ur0:tai/` and changes the path; the original file stays |
Every fix shows the line before and after, needs Cross held for 1.5 s, and saves the whole old file to `ur0:data/zerog_doctor/backup/` first.
"Undo last change" puts the newest backup back (each undo goes one step further back). Henkaku lines and *KERNEL lines are never changed.
Reboot after a change. Not measured: how much faster boot gets; use Speedcheck and a stopwatch.

## ZERO-G STORAGE TIDY (`ZEROGTDY1`)
Lists, with sizes: installer files (`.vpk`, `.pkg`) in `ux0:downloads`, `ux0:download` and the root of `ux0:`; files in `ux0:temp`; empty
folders in `ux0:data`; folders in `ux0:data` named like a Vita title id (PCSE00120) whose game is not found in `ux0:app`, `ur0:app`, `uma0:app`,
the cartridge or `ux0:pspemu/PSP/GAME` (shown **unticked**: they may belong to a cartridge you have not inserted); and the 20 largest files
over 100 MB in `ux0:data` (information only).
Hold Square (0.5 s) to move ticked items into `ux0:zerog_trash/<time>/` with a list of where they came from. Triangle opens the trash:
Cross puts a batch back (never over a file that is there now), holding Square for 1.5 s deletes that batch for good.
Never touched: `ux0:app`, `patch`, `addcont`, `license`, `user` (saves), `appmeta`, `tai`, `pspemu`, `picture`, `music`, `video`, anything
outside `ux0:`, and data folders whose names are not title ids (most homebrew).

## ZERO-G COMBOS PROBE (`ZEROGPRB1` + `zgprobe.suprx`)
Not the shortcut plugin yet: a small test that finds out what a shortcut plugin is allowed to do on **your** Vita. Steps are on the app's
screen: add `ur0:tai/zgprobe.suprx` under `*main` (optionally also `*ALL`), reboot, press some buttons in a game, hold **L + R + DOWN**
for 1 s in a game and on the LiveArea (VitaShell may open: that is one of the tests), then send `ux0:data/zerog_combos/probe.txt` and
remove the line again. It changes no setting and stops after 5 minutes. The real Combos plugin is designed from that file.

## Also fixed in this batch
- `vita/space`: title id changed to `ZEROGSPC1` (it had 10 characters; Vita title ids have 9).
