# Building the ZERO-G Vita apps and plugins

This folder is source + scripts. It contains **no prebuilt VPKs** because nothing here could be built in the environment that wrote it (no VitaSDK).
What was verified: the shared C++ code and logic with `make test` (721 checks, also under ASan/UBSan) and `sh vita/suite/pc_check.sh`. The Vita-specific files
(`vita/*/main.cpp`, plugin glue, CMake files, `build_all.sh`) have **not been compiled with VitaSDK**; expect to fix small build errors on the first run, and tell me the log.

## Option 1: GitHub Actions (no install)
Push this folder to a GitHub repository. `.github/workflows/vita.yml` builds each app in the `vitasdk/vitasdk` container and uploads artifacts:
`zerog_setup_vpk`, `zerog_fx`, `zerog_hud`, `zerog_suite_vpk`, `zerog_space_vpk`, `zerog_player_vpk`, `zerog_perf_vpk`, `zerog_pack_with_usb` (plugins + `zerog_pack/` folder).
If a job fails, open its log and send it; jobs are independent.

## Option 2: Docker on your PC
Windows: install Docker Desktop, open this folder, double-click `build_docker.bat`. Linux/macOS: `sh build_docker.sh`.
Output goes to `dist/`: `dist/vpk/*.vpk`, `dist/plugins/*`, and `dist/zerog_pack/` (copy that folder to `ux0:data/` on the Vita).

## Option 3: local VitaSDK
`export VITASDK=/usr/local/vitasdk`, then `sh build_all.sh` (add `nousb` to skip the USB bridge). Needs cmake, make, python3.

## Single apps
`cd vita/<app> && cmake -S . -B build && cmake --build build`. For the FX plugin with USB:
`sh vita/usb/build_upstream.sh build/usb` then
`cd vita/fx && cmake -S . -B build -DZGUSB_UPSTREAM_DIR=<abs>/vita/usb/upstream -DZGUSB_UPSTREAM_BUILD=<abs>/build/usb/b && cmake --build build`.

## PC tests
`make test` (normal), `make test-san` (ASan + UBSan), `sh vita/suite/pc_check.sh` (the combined test app links and smoke-runs on PC).

## Known build risk (from earlier CI)
Linking vita2d needs its extra stubs after it (`SceSharedFb_stub`, `SceAppMgr_stub`); the m1 and suite CMake files put them there, but that fix was never confirmed by a green build. Without vita2d the suite still builds, with no screen/menu.
Third-party: upstream psvita-usb-audio-midi (MIT) in `vita/usb/upstream/`, licence in `NOTICE.md`.
