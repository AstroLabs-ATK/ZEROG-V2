# 8BitDo Pro 3 on the Vita (D-input, Bluetooth)

Status: patch written and tested on a PC against the recorded reports only. **Never built with VitaSDK, never run on a Vita.**

- `pro3/vitacontrol_pro3.patch` – adds a Pro 3 driver to Hydr8gon/VitaControl, commit `791a80bc21574f8265153998b4777343b0efd1c6`.
- `pro3/vitacontrol_bootguard.patch` – apply after the first one: boot guard (below). It also works with the unpatched plugin.
- `test/` – host test (`run_tests.sh`) that feeds both WebHID recordings (`pro3_probe.json`, `pro3_probe_run1.json`) through the real VitaControl code with sanitizers.
- `REVIEW.md` – source review of VitaControl, read this before installing anything.
- CI job `vitacontrol_pro3` builds the patched plugin from the pinned commit and prints its sha256.

## Layout used (report id 0x04, offsets include the id byte)
| Offset | Meaning |
|---|---|
| 1 | D-pad in the low nibble: 0..7 = N, NE, E, SE, S, SW, W, NW; 0x0F released (only N/E/S/W were recorded) |
| 2–5 | left X, left Y, right X, right Y; 0 = left/up, 255 = right/down; passed straight through |
| 6, 7 | analog R2, L2 |
| 8 | 0x01 A (east), 0x02 B (south), 0x04 PR, 0x08 X (north), 0x10 Y (west), 0x20 PL, 0x40 L1, 0x80 R1 |
| 9 | 0x01 L2, 0x02 R2, 0x04 select, 0x08 start, 0x10 star, 0x20 L3, 0x40 R3 |
| 10 | 0x01 an unnamed extra button |

Vita mapping: A→Circle, B→Cross, X→Triangle, Y→Square, L1/R1→L1/R1, L2/R2→L/R, select/start, L3/R3, D-pad. Star→EXT1, PL and PR→EXT2 (games ignore these). The unnamed extra button→PS button (a guess, change one line if it is something else). The Home button never appeared in the data. The motion sensor and battery bytes are not used.

## Unknowns
- The Vita must report the same vendor/product ids (0x2DC8:0x6009) as the PC did. If it does not, the plugin ignores the pad silently.
- The first read is started by an empty write, copied from the Xbox One class. If the Pro 3 does not answer it, no input arrives.
- Pairing: VitaControl hooks the Bluetooth stack to allow pairing devices the system does not know. That hook uses a hard-coded offset for one firmware family.

## Boot guard
What it does, in order:
1. At start, before any hook is installed, the plugin writes `ur0:tai/vitacontrol_pending`.
2. About 20 s after a normal start it deletes that file and writes `ok` to `ur0:tai/vitacontrol_status.txt` and `ux0:data/vitacontrol_status.txt`.
3. If the pending file is still there at the next start, the last start never finished (crash, hang, power cut). The plugin then installs **no hooks**, creates `ur0:tai/vitacontrol_disabled` and stays off on every later boot until you delete that file.
4. If it cannot write its pending file it also stays off (fail closed).

Holding L while powering on makes taiHEN skip plugins, so none of this runs and no file changes. A failed start followed by an L-held boot still leaves the pending file, so the next normal boot switches the plugin off.

**Known false alarm:** switching the Vita off within about 20 s of the plugin starting leaves the pending file and the next boot will switch the plugin off. Delete `ur0:tai/vitacontrol_disabled` (VitaShell) to turn it back on.

**Checking from the player:** ZERO-G PLAYER, Settings, "Controller plugin" row. It reads `ux0:data/vitacontrol_status.txt` and compares its clock stamp with the uptime to say running, switched off (and why), or not run this boot (skipped with L, or removed). It says "checking" in the first 30 s after boot. The SD card must be mounted for this copy to exist; the `ur0:tai` copy can be read in VitaShell.

**What the guard cannot do:** it cannot catch a plugin that crashes later than 20 s after start, or one that damages something without crashing. It cannot help if the Vita fails before taiHEN loads plugins. Test the L-held bypass with your current plugins before you try the new one.
