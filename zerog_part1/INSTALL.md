# Installing ZERO-G on the Vita (3.65 HENkaku / Enso)

Nothing here has been run on a Vita yet. Do it in this order and stop at the first thing that looks wrong.
The plugin files are **not** supposed to go into config.txt. Only their *paths* go in config.txt; the files themselves live in `ur0:tai/`.

## Why your earlier attempt failed (the three usual causes)
1. **`ux0:tai` has no config and you were editing the wrong one.** With Enso, the real config is `ur0:tai/config.txt`. `ux0:tai/` often does not exist; do not create a config there unless you know you need it (a `ux0:tai/config.txt` can take priority over the ur0 one - unverified).
2. **`ur0:` would not accept the copy.** ur0: is write-protected unless HENkaku Settings > **Enable unsafe homebrew** is ON (then restart the app you copy with). VitaShell needs it too. The ZERO-G Setup app is an "unsafe" VPK, so it can write there once that setting is on.
3. **A `.suprx` was put under `*KERNEL`.** taiHEN only loads kernel plugins (`.skprx`) from `*KERNEL`; a `.suprx` there is silently skipped. `zgfx_kernel.skprx` goes under `*KERNEL`; `zgfx_audio.suprx` goes under `*ALL`.

## Easy way: ZERO-G Setup
1. HENkaku Settings > turn on **Enable unsafe homebrew**.
2. Copy the `zerog_pack` folder to `ux0:data/` (so you have `ux0:data/zerog_pack/zgfx_kernel.skprx` etc.) with USB/FTP/VitaShell.
3. Install `zerog_setup.vpk` with VitaShell. Open **ZERO-G Setup**.
4. **Check** first. It lists the config.txt files it found, anything misplaced, and which files are in the pack.
5. **Install / repair**, confirm with Cross. It makes `ur0:tai` if missing, copies the files and verifies them byte for byte, saves `config.txt.zerog-backup` (once), then adds each path to the right section. It never creates a config.txt from nothing.
6. Restart the Vita. Setup also writes `ux0:data/zerog/setup_log.txt`.
- **Remove lines** takes our lines out of config.txt (files stay). **Undo** restores the first backup.

## By hand (no Setup app)
1. Make sure `ur0:tai/` exists; copy the files from `zerog_pack/` into it (VitaShell, with unsafe homebrew on).
2. Open `ur0:tai/config.txt` and add the lines from `config_snippet.txt` under the headers that already exist:
   - `*KERNEL`: `ur0:tai/zgfx_kernel.skprx` (and `ur0:tai/psvita_usb_audio_midi.skprx` if you built the USB bridge)
   - `*ALL`: `ur0:tai/zgfx_audio.suprx`, `ur0:tai/zghud.suprx`
   - `*main`: `ur0:tai/zgfx_boot.suprx`
   Do not add `psvita_usb_audio_midi_client.suprx` anywhere; just leave it in `ur0:tai/`.
3. If `ux0:tai/config.txt` exists, make the same edit there.
4. Restart. If it will not boot: hold **R + power** for Safe Mode and restore the backup from VitaShell / reset taiHEN config.

## Then
Install `zerog_fx.vpk`, open it, set effects / the **USB bridge** switch, Save. Install `zerog_suite.vpk` to run the benchmark + audio test; it writes one file, `ux0:data/zerog/ZEROG_REPORT.txt`.
USB bridge: do not run it with vitastick, vita-udcd-uvc or VitaShell USB mode. It takes over MTP while a game is playing with the switch on.
If anything crashes: remove the newest line from config.txt first.
