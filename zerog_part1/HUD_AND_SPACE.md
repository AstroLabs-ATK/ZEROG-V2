# ZERO-G HUD and ZERO-G SPACE

**Status: PC-tested logic, Vita glue never run on a Vita.** The HUD core (`include/zerog/hud.h`), the flight/camera cores (`include/zerog/spacefly.h`, `universe.h`, `artcache.h`), the PARAM.SFO reader (`include/zerog/sfo.h`), the settings model and the plugins' private heap (`include/zerog/tinyheap.h`) have PC tests (514 checks, also under sanitizers). Everything that touches the Vita (hooks, drawing, launching) was only syntax-checked against vita-headers and taiHEN sources on a PC. Build logs you sent showed link problems; they are fixed in source but the fixed build has not been re-run yet.

## ZERO-G HUD
A user plugin that draws one line along the top of the game: `60 FPS  CPU 45%  38*C`. Bold deep-magenta text (RGB 200, 20, 120) with a thin dark edge so it stays readable; no background box.

- **FPS**: frames presented per second over the last half second (0 when the game stops presenting).
- **CPU**: load of the busiest core, from `sceKernelGetSystemInfo` idle counters. The busiest core is what limits a mostly single-threaded game.
- **Temp**: the **battery** sensor (`scePowerGetBatteryTemp`). It is not the processor's temperature and reacts slowly.
- **GPU**: not shown. No GPU-usage counter is available to user code, and the GPU clock stays fixed, so a number would tell you nothing.
- Hotkey in a game: hold **L + R + SELECT** for one second to show or hide it.
- **Live frame stats (new):** in the HUD app switch on "Show 1% low + worst frame" (adds `1% 42  WORST 38MS` to the line: the average rate of the slowest 1 % of the last ~10 s of frames, and the longest frame) and "Show frame-time graph" (one bar per frame, newest on the right; green up to 18.5 ms, amber up to 34 ms, red beyond; faint lines at 16.7 and 33.3 ms). Use the 1 % low, not the FPS number, to judge smoothness: a game can average 55 FPS and still stutter. "Log frames to file" appends one row every 5 s (`seconds,avg,low1,worst_ms,WxH`) to `ux0:data/zerog_hud/frames.csv` if the game's process may write there.
- **Hide dead pixels (new, experimental):** pixels you mark as dark in ZERO-G TEST are saved in `ux0:data/zerog_hud/pixels.txt`; with this on, the HUD lifts the four neighbours of each by 12 / 25 / 40 % (low / medium / high) on full-size 960 x 544 frames only. It can only make a dark dot less noticeable. It cannot repair a pixel and does nothing for a stuck-bright one.
- **Loaded note:** for the first 4 seconds of every app the HUD is on in, it prints `ZERO-G HUD LOADED ...` at the bottom. If you never see it, the plugin is not loaded or not hooking (check `*ALL` in config.txt).
- **Resolution page:** hold **L + R + START** for one second. It shows the size of the frame the game hands to the display (and what percent of 960 x 544 that is), the sizes of the colour buffers the game sets up (hook on `sceGxmColorSurfaceInit`), and any size change since the HUD started. Closes the same way or after 30 s. "Show resolution" in the app adds `WxH` to the HUD line.
- What the resolution page can and cannot prove: the display frame is the output buffer. A game that renders small and stretches it itself still presents 960 x 544, and then only the render-target list shows the smaller size. A game that sets its buffers up once before the plugin hooks (or never through that call) shows none. Nothing here has run on a Vita.
- Install: `zghud.suprx` to `ur0:tai/`, add `ur0:tai/zghud.suprx` under `*ALL` (or a game's title id) in `ur0:tai/config.txt`, install `zerog_hud.vpk`, reboot. The app sets side (left/right), size, which items show, and Celsius/Fahrenheit and saves to `ux0:data/zerog_hud/config.bin`, which the plugin re-reads every 10 s.
- Not verified: whether a game's process may read that file (if not, defaults are used), and which games present frames through the hooked call. Games that draw their own overlay, or present through another path, may not show it. Drawing is only done for 32-bit ABGR frames; other formats are skipped.
- Prior art: PSVshell does a similar job (reference only; it has no licence file, so no code was used).

## ZERO-G SPACE (universe version)
A launcher app (a VPK you open from LiveArea; it does **not** replace LiveArea, which would need system-file patches that can brick the console). Your apps are planet-sized bubbles in a 3D universe. You fly with the stick, move forward and back with the shoulder buttons, and the camera "shrinks" as you close in so a planet fills the screen. Design: `docs/superpowers/specs/2026-12-05-space-universe-design.md`. Plan: `docs/superpowers/plans/2026-12-05-space-universe.md`. Browser demo: `demo/universe_demo.html` (rebuild with `python3 demo/build_demo.py`; check the port with `node demo/parity.js`).

| Input | Action |
|---|---|
| Left stick | move x / y |
| Hold R / hold L | forward / back along z |
| Square / Triangle | shrink / grow by hand (size is automatic otherwise) |
| Cross | launch the planet in the reticle (it must be at least 60 px on screen) |
| Select | warp strip: left/right choose a letter (or `*` = Recent), Cross flies there, Circle or Select closes |
| Start | fly home (the Recent galaxy) |
| Hold Circle 1 s | quit |
| Front touch | one finger pans, two fingers pinch to change size |

- **Layout:** the Recent galaxy sits near the origin (your last 12 launches, kept in `ux0:data/zerog_space/recent.txt`; the older `last.txt` is still read). Every other letter group is its own galaxy on a spiral, A to Z inside it. A given app always lands in the same place.
- **Art:** each planet shows its art uncropped at its own aspect ratio, fitted inside a glass bubble. Far away it is a 48x48 shrink of `icon0.png` (loaded a few per frame, about 4 ms budget). Closer, `icon0.png` at 128x128. Very close, `sce_sys/livearea/contents/startup.png`, else `bg0.png`, decoded on a worker thread, at most about 4 resident and 8 MB. Any missing file falls back to the next level down. The LiveArea paths and sizes are from general knowledge and are **not checked on your device**.
- **Size:** the camera size follows the distance to the nearest surface, so speed scales with it. You cannot enter a planet (you are pushed out at 1.02 radii).
- **Tests:** `tests/test_universe.cpp` and `tests/test_artcache.cpp` (42 checks): layout without overlap for 500 apps, flight and scale limits at any frame time, projection, focus, warp (never enters a planet, 1.2 to 6 s), art level hysteresis, budget and failure fallback.
- **Not verified:** that any of this runs on a Vita. Not checked: the look and feel on the OLED, frame rate with 100+ apps, whether decoding PNGs on a second thread is safe with vita2d on your firmware (if it misbehaves, set the worker off and decode on the main thread), launching from a homebrew app, and the memory use of the textures. The browser demo is a port of the maths with made-up apps and art.
- Games installed on other storage (for example `grd0:` or `ur0:`) are not listed.

## Build fixes made after your CI logs
- Plugins: `-nostartfiles` plugins never run newlib's start-up, and newlib's `malloc` would reserve a 128 MB block inside the game. They now use a private 192 KB heap (`vita/common/plugin_rt.h`), define the two symbols the linker wanted (`__dso_handle`, `_free_vita_newlib`), build their global objects by hand in `module_start`, and use no `printf`-family call in the HUD.
- The audio plugin uses the ARM FPSCR flush-to-zero bit; the quick-menu plugin now links `SceAppMgr_stub`.
- All apps and plugins link with `-z noseparate-code`. The M1 app's `vita-elf-create: Cannot allocate 2740 bytes ... segment 1 overlaps` happens when the code and read-only data end up in separate segments with too little gap; this keeps them together. This is a best-evidence fix, not yet re-run.
