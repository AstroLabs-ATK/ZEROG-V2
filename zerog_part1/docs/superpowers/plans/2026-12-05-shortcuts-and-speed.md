# Shortcuts and speed tools Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build Speedcheck, Boot Doctor, Storage Tidy and the Combos probe as one CI batch the user installs and tests.

**Architecture:** Portable logic in header-only `include/zerog/{taicfg,speedstat,tidy}.h` with PC tests run by `make test`; thin vita2d apps in `vita/{speed,doctor,tidy}/` and a probe plugin + app in `vita/combos_probe/`; one CI job each.

**Tech Stack:** C++17, VitaSDK (GCC 15.2), vita2d, taiHEN, CMake, GitHub Actions.

**Spec:** `docs/superpowers/specs/2026-12-05-shortcuts-and-speed-design.md`

## Global Constraints
- Title ids exactly 9 characters: `ZEROGSPD1`, `ZEROGDOC1`, `ZEROGTDY1`, `ZEROGPRB1`.
- Never delete user files or config lines: comment lines with `# zerog-doctor:`; move files to `ux0:zerog_trash/<stamp>/`.
- Backups before any write: `ur0:data/zerog_doctor/backup/config_<YYYYMMDD_HHMMSS>.txt` (+ `.src` holding the source path).
- Holds: 1.5 s for apply / empty trash.
- Plugins: `-nostartfiles`, `vita/common/plugin_rt.h`, `unset(VITA_ELF_CREATE_FLAGS[ CACHE])`/`VITA_MAKE_FSELF_FLAGS` before every `vita_create_self`.
- Apps: same CMake shape as `vita/perf/CMakeLists.txt`; every app UNSAFE (all need paths outside their sandbox).
- Speedcheck never writes to `ur0:`; test files in `<dev>data/zerog_speed/tmp/`, removed at start and end.

## Review Focus
1. Config with CRLF line endings, no trailing newline, tabs, `#` comments and unknown lines: must round-trip byte-for-byte when nothing is changed (test TC1).
2. Both `ux0:tai/config.txt` and `ur0:tai/config.txt` present: the `ux0:` one is live (TC6).
3. Apply then undo returns exactly the original bytes (TC5).
4. Spread larger than the difference: verdict "no clear change", not "faster" (SP3).
5. Data folder whose title id exists on a cartridge/other device, or protected paths: never offered (TD2, TD3).

---

### Task 1: taiHEN config model (`include/zerog/taicfg.h`)
**Files:** Create `include/zerog/taicfg.h`, `tests/test_taicfg.cpp`; Modify `Makefile`, `tests/run_all.cpp`, `tests/harness.h` (declare `run_taicfg`).
**Interfaces (namespace `zerog::taicfg`):**
- `struct Line { std::string text; std::string eol; }` and `struct Config { std::vector<Line> lines; }`
- `Config parse(const std::string& bytes)`; `std::string serialize(const Config&)` (exact round trip)
- `enum Kind { MissingFile, Duplicate, UserPluginInAll, OnUx0, WrongSection, HenkakuMissing }`
- `struct Finding { Kind kind; int line; std::string section, path; bool fixable; }`
- `std::vector<Finding> analyze(const Config&, const std::function<bool(const std::string&)>& exists)`
- `bool applyFix(Config&, const Finding&, std::string& newPath)` (MissingFile/Duplicate: prefix `# zerog-doctor: `; OnUx0: rewrite `ux0:tai/X` -> `ur0:tai/X`, returns newPath for the copy; others refuse)
- `int liveConfig(bool ux0Exists, bool ur0Exists)` -> 0 none, 1 ux0, 2 ur0
- `std::vector<int> sectionCounts(const Config&, std::vector<std::string>& names)`
Tests TC1..TC7: round trip (CRLF/LF/no final newline), each finding kind, never touches `*KERNEL` or henkaku lines, fix + undo identity, live-config rule, `*ALL` user plugin reported not fixable.

### Task 2: speed statistics (`include/zerog/speedstat.h`)
**Interfaces (namespace `zerog::speed`):** `struct Stat { double median, lo, hi; }`; `Stat summarize(std::vector<double>)`;
`enum Change { NoBaseline, NoClearChange, Faster, Slower }`; `Change compare(const Stat& before, const Stat& after, bool higherIsBetter)` (clear only if ranges do not overlap AND median differs by >= 3 %);
`std::string csvRow(const char* stamp, const char* label, const char* dev, const char* test, const Stat&, const char* unit)`; `bool parseCsvRow(const std::string&, Row&)`.
Tests SP1..SP4: median/range of odd/even sets, overlap -> no clear change, direction for MB/s vs ms, CSV round trip with commas in label refused.

### Task 3: tidy rules (`include/zerog/tidy.h`)
**Interfaces (namespace `zerog::tidy`):** `bool isTitleId(const std::string&)` (4 uppercase letters + 5 digits);
`enum What { OrphanData, Installer, TempFile, EmptyDir, Large }`; `struct Item { What what; std::string path; uint64_t bytes; bool preselect; }`;
`bool isProtected(const std::string& path)`; `std::vector<Item> classify(const std::vector<Entry>& files, const std::set<std::string>& installedIds)` where `Entry{path, bytes, isDir, emptyDir}`;
`std::string trashPath(const std::string& stamp, const std::string& path)`; `std::string manifestLine(src, dst)`; `bool parseManifestLine(...)`.
Tests TD1..TD5: title id pattern, protected roots, orphan not preselected and installed ids never listed, installer/temp detection, trash path/manifest round trip.

### Task 4: Speedcheck app (`vita/speed/`)
`main.cpp` + `CMakeLists.txt` (`ZEROGSPD1`, UNSAFE). Devices found by `sceIoDopen` of `ux0:`, `uma0:`, `imc0:`. Tests per spec, 3 repeats, results via Task 2 into `ux0:data/zerog_speed/results.csv`; screen lists each test with median, range and change vs. last run with the same label. Label row: baseline / after plugin change / after Boot Doctor / custom 1-3.

### Task 5: Boot Doctor app (`vita/doctor/`)
`ZEROGDOC1`, UNSAFE. Uses Task 1. Screens: findings list; detail with before/after line; 1.5 s hold to apply (backup, temp write, rename); "Undo last change"; plugins-per-section summary.

### Task 6: Storage Tidy app (`vita/tidy/`)
`ZEROGTDY1`, UNSAFE. Uses Task 3. Scan `ux0:data`, `ux0:downloads`, `ux0:download`, `ux0:` root, `ux0:temp`; installed ids from `ux0:app`, `ur0:app`, `uma0:app`, `ux0:pspemu/PSP/GAME`, `gro0:app`. Tick items, move to trash (manifest), restore, empty trash (1.5 s hold), large-file list (info only).

### Task 7: Combos probe (`vita/combos_probe/`)
Plugin `zgprobe.suprx` (user plugin, for `*main` or `*ALL`): thread polls pad every 100 ms, logs to `ux0:data/zerog_combos/probe.txt`: process name, buttons seen, and on L+R+DOWN held 1 s tries `sceAppMgrLaunchAppByUri` (VitaShell `VITASHELL`), `sceAVConfigGetSystemVol`, `sceAVConfigGetDisplayMaxBrightness`, logging return codes. Off after 5 minutes. App `ZEROGPRB1` shows the log and install steps.

### Task 8: CI + docs
Add jobs `speed`, `doctor`, `tidy`, `combos_probe` to `.github/workflows/vita.yml` (same shape as `perf`, with the merge step). `SHORTCUTS_AND_SPEED.md` with install, recovery (hold L), what is and is not verified.
