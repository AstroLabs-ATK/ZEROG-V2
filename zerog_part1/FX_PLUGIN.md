# ZERO-G FX: system-wide audio effects for a PS Vita (HENkaku Ensō 3.65)

**Status: written and tested on the PC only. Nothing here has been built with the VitaSDK or run on a Vita.** The DSP (`include/zerog/fxchain.h`), the port-routing logic (`vita/fx/audio/portmux.h`) and the settings model (`vita/fx/app/appmodel.h`) have PC tests (415 checks pass, also under sanitizers). The taiHEN, kernel and QuickMenuReborn glue was syntax-checked against vita-headers and taiHEN sources with a host compiler, nothing more.

## What it does
Processes the audio of the game you are playing before it reaches the speaker or headphones: 5-band EQ, a vintage stage set (Leveler, Tube, Iron transformer, Tape), a compressor, stereo width / mono, a mid-preserving headphone crossfeed, output gain, a −1 dBFS limiter and TPDF dither. Tube anti-aliasing has six modes (plain, ADAA, ADAA with a 6 kHz split, ADAA with a dynamic split, 2x, 4x). Presets: Flat, Warm, Tape, Punch, Headphones, Loud. A load guard sheds the costliest stages (Tape, Iron, Leveler, Tube, Compressor in that order) if the DSP starts using too much of the game's audio time.

Only 48 kHz stereo 16-bit ports of type MAIN or BGM, 64 to 1024 frames, are processed (at most two at once). Everything else passes through untouched. The plugin never writes into the game's buffer; it hands the real function a private copy.

## Parts
| Part | File | Where it runs | Job |
|---|---|---|---|
| Kernel mailbox | `zgfx_kernel.skprx` | kernel | Holds the settings and the status; no audio, no hooks, no files |
| Audio hook | `zgfx_audio.suprx` | inside each game | Hooks `sceAudioOutOpenPort/Output/ReleasePort/SetConfig`, runs the chain |
| Settings app | `ZERO-G FX.vpk` | LiveArea app | Full control of every parameter, live status, save |
| Boot plugin | `zgfx_boot.suprx` | shell | Restores saved settings after a restart |
| Quick-menu widgets | `zgfx_qmr.suprx` | shell (via QuickMenuReborn) | On/off, preset, Bass, Treble, Vintage, Compressor, Width, "Open ZERO-G FX" |

The mailbox is a kernel syscall rather than a file because it is not known whether plugins inside retail games can read or write files.

## Install (by hand; nothing here installs itself)
1. Get the files from the CI artifacts `zerog_fx` (and `zerog_fx_qmr` if you want the Quick Menu block).
2. Copy `zgfx_kernel.skprx`, `zgfx_audio.suprx` and `zgfx_boot.suprx` to `ur0:tai/`.
3. Edit `ur0:tai/config.txt` (keep a backup of the original):
   ```
   *KERNEL
   ur0:tai/zgfx_kernel.skprx
   *ALL
   ur0:tai/zgfx_audio.suprx
   *main
   ur0:tai/zgfx_boot.suprx
   ```
   `*ALL` loads the audio hook into every application. To limit it, use a game's title id section instead. If you use the Quick Menu widgets, do not add `zgfx_boot.suprx`; the widget plugin does the same restore.
4. Install the VPK with VitaShell. Reboot.
5. Open **ZERO-G FX**, set "Effects" on, then **Save**. If the kernel plugin is not loaded the app cannot talk to it: it checks `tai/config.txt` first and shows a red banner instead of calling it. If a start crashed on that first call it leaves `ux0:data/zerog_fx/first_call.txt`, and the next start stays in offline mode (Triangle retries).

### Quick Menu entry (optional)
Needs the QuickMenuReborn plugin. Install it from its own README (https://github.com/Ibrahim778/QuickMenuReborn): plugin under `*main`, a folder `QuickMenuReborn` on `ur0:` containing `qmr_plugin.rco`. Put `zgfx_qmr.suprx` into that folder. Review notes: the plugin is MIT, and the project does not publish a build from CI I could verify; compare the release file's hash with the author's release page and run it through VirusTotal before use. The source that CI builds against was reviewed at commit a3e067e.

## Recovery if the Vita will not boot
Hold the power button until it turns off, then hold **R + power** to enter Safe Mode and choose **Rebuild database / Start the PS Vita system** (Safe Mode boots without plugins). Then remove the lines you added from `ur0:tai/config.txt`. The kernel module is kept deliberately small (a mutex and byte copies) to keep the boot risk low; it is still a kernel plugin and a mistake can cost a boot loop.

## What is not verified
- Whether any of it builds: VitaSDK names and the generated QuickMenuReborn stubs (`vita-libs-gen`) are unproven. CI jobs `fx` and `fx_qmr` are independent so a QuickMenuReborn problem cannot block the rest.
- Whether the hooks catch your game's audio: some games use other output paths (BGM port types, voice, other libraries).
- CPU cost on the Vita: the PC numbers are informational. Tube ADAA, split and dynamic costs are ESTIMATES. The hook runs in the game's audio thread, so the cost is the game's cost; use the load guard and watch the status line in the app.
- Quick Menu layout: sizes and positions are guesses, and the slider range is assumed to be 0 to 1. Presets overwrite what the sliders show until you move them again.
- "Open ZERO-G FX" uses an app-launch call that may be refused from the shell.
- Sound quality has not been judged by ear.

## Overlap with EQVita
EQVita (GPL-3, used here as a reference only; no code copied) already offers a system-wide EQ on the speaker. This project adds the compressor, vintage stages, oversampling modes, the load guard and the Quick Menu block, and works per game port rather than per output device. Running both at once would double-process; use one.
