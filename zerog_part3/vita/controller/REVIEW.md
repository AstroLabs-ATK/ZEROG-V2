# Source review: Hydr8gon/VitaControl @ 791a80b

A review lowers risk, it does not prove the code safe. Done by reading all 1,736 lines of source on a PC. Nothing was run.

**Source.** https://github.com/Hydr8gon/VitaControl, 9 commits, last 2023-12-29 (Sean Maas). Not a GitHub fork; README says it builds on ds34vita (MERLev), ds3vita and ds4vita (xerpi). No LICENSE file in the repo. No binaries, blobs or minified code tracked; only .cpp/.h/.yml/.md/CMake.

**What it touches.** Kernel plugin (`*KERNEL` in `ur0:tai/config.txt`). Hooks SceBt (one offset hook), SceCtrl (exports plus six offset hooks), SceTouch, SceMotion. Imports only Bt, Ctrl, KernelSuspend, Sysclib, Sysmem, Threadmgr and taiHEN stubs. Searched for network, file I/O, module loading, syscalls, `strcpy`/`sprintf`: none present. User-memory copies are fixed size (1 byte for battery, `sizeof(SceMotionState)` for motion).

**Findings**
1. **Firmware-specific hard-coded offsets** (SceBt `0x22999C8-0x2280000`, SceCtrl `0x3928`…`0x4E14`, all thumb). Offset hooks are not checked by taiHEN. On a firmware where those offsets differ, the plugin patches the wrong code, and as a boot-time kernel plugin that can stop the Vita booting. The README names no firmware. I could not check the offsets against a 3.65 SceBt/SceCtrl binary. Many people run this on 3.65 Enso, but that is hearsay, not something I verified.
2. The pairing hook dereferences `*(uint32_t*)ptr0` and `ptr1` without null checks (only `ptr0` itself is checked). Existing code, unchanged by the patch.
3. `controllers[]` is read by control hooks and freed by the Bluetooth callback thread without locking. A disconnect while a game polls could touch freed memory (the slot is cleared right after the free, so the window is small). `request` and `buffer` are static and shared by all controllers, so more than one controller at once is not safe by design. Existing code.
4. **Release binaries.** The project's workflow rebuilds a "Rolling Release" from the latest master with third-party actions and an SDK bootstrap script. That binary is not tied to a commit, so use our CI job (pinned commit) instead.

**Claims vs code.** README's controller list matches the code (DS3, DS4, DualSense and Edge, Xbox One, Switch Pro). No 8BitDo support existed before the patch.

**The patch.** Adds one class that reads fixed offsets 0–10 of the 256-byte static buffer, ignores any report that is not id 0x04 or shorter than the struct, and sends one 4-byte zero write in its constructor (as the Xbox One class does). It adds one `DECL_CONTROLLER(0x2DC8, 0x6009, …)` line and a CMake source entry. No hook, no core logic changed. The host test runs 76 checks with ASan/UBSan, 0 failures.

**The boot-guard patch.** Adds the first file access to the plugin: reads, writes and deletes four fixed paths (`ur0:tai/vitacontrol_pending`, `…_disabled`, `…_status.txt`, `ux0:data/vitacontrol_status.txt`), reads the real-time clock, and waits up to 20 s on the existing event flag. No path comes from outside. Adds two stub libraries (SceIofilemgrForDriver, SceRtcForDriver). In safe mode the module stays loaded with no hooks and one short thread. `guard.h` has no kernel dependencies and is tested on a PC with an in-memory file system (26 checks). `main.cpp` was only syntax-checked against the Vita headers (with the 32-bit pointer casts relaxed), not compiled for ARM.

**Not reviewed / remaining risk.** taiHEN, the firmware and the Vita SDK. Whether the patched plugin compiles with VitaSDK (CI not run yet). Anything on real hardware. Offset correctness (finding 1).

**Your own checks before installing.** Build through the CI job and note the sha256 it prints. Keep a copy of `ur0:tai/config.txt`. If the Vita misbehaves at boot, hold L while powering on to skip plugins (taiHEN's documented recovery), then remove the `vitacontrol.skprx` line.
