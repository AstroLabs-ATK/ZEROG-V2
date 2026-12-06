# ZERO-G SPACE universe Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the 2.5D row launcher with a 3D universe: stick x/y, held button z, log-scale "shrinking", planet bubbles with native-ratio art, warp strip.

**Architecture:** Platform-free header-only core (`universe.h`: layout, flight camera, projection, warp; `artcache.h`: art-level choice, hysteresis, budget, LRU) tested on PC. A thin vita2d `main.cpp` drives it. A JS port of the same maths powers a browser demo.

**Tech Stack:** C++17 headers, existing test harness (`tests/harness.h`), vita2d on VitaSDK, plain JS/Canvas for the demo.

**Spec:** `docs/superpowers/specs/2026-12-05-space-universe-design.md`

## Global Constraints

- Camera position and scale are `double`; relative offsets become `float` only for drawing.
- Camera always faces +z (no yaw/pitch). Roll limited to a small bank (<= 0.15 rad).
- Controls: left stick x/y; hold R forward z, hold L back z; Square shrink, Triangle grow (manual override); Cross launch; Select warp strip; Start Home; touch drag pans, two-finger pinch scales.
- Art levels: Far = 64x64 icon (always resident), Icon = `icon0.png` 128x128, Large = `startup.png` then `bg0.png`; at most about 4 Large resident; at most 1 Large load per frame; every file optional with fallback down the chain.
- Art is never stretched or cropped: fitted inside the disc at native aspect.
- Existing 472 tests stay green; ASan/UBSan clean. Nothing is run on a Vita; say so.
- Own title ID stays `ZEROSPACE1`. Last-played file stays `ux0:data/zerog_space/last.txt`.

## Review Focus

- Zero apps, one app, 500 apps: no crash, Home and warp still defined.
- Titles that start with digits, symbols or non-ASCII: land in group `#`, still warp-able.
- A 1-second frame hitch with full stick held: camera stays finite, never inside a planet.
- Warp to the planet you are already at, and cancelling a warp mid-flight.
- Art file missing or fails to decode: planet falls back to a lower level and stops retrying every frame.

---

### Task 1: Layout and warp targets

**Files:** Create `include/zerog/universe.h`, `tests/test_universe.cpp`; modify `Makefile` SRC, `tests/harness.h`, `tests/run_all.cpp`.

**Interfaces:**
- Produces (namespace `zerog::universe`): `struct V3d{double x,y,z;}`; `struct AppKey{uint32_t seed; char letter; bool recent;}` (letter is 'A'..'Z' or '#'); `struct Planet{V3d pos; double radius; uint32_t seed; int galaxy; char letter;}`; `struct Galaxy{V3d center; double radius; char label;}`; `struct WarpTarget{char label; int planet;}` (label 'R' for Recent is stored as `'*'`); `struct Universe{ void build(const AppKey* keys,int n); const std::vector<Planet>& planets(); const std::vector<Galaxy>& galaxies(); const std::vector<WarpTarget>& warpTargets(); V3d home() const; }`.
- Constants: `kPlanetRadius=1.0`, `kMinGap=0.6` (surface gap), home galaxy near origin.

- [ ] **Step 1: Failing tests** `U1a` deterministic (same keys, same positions twice); `U1b` no two planets overlap (centre distance >= r1+r2+kMinGap) for n=500; `U1c` n=0 and n=1 build with `warpTargets()` containing only valid planet indices and `home()` finite; `U1d` letters '3','_', 'é' go to group `#`; `U1e` every recent app lies in galaxy 0 and `warpTargets()[0].label=='*'` when any recent exists; `U1f` one warp target per non-empty letter group, each pointing at a planet whose `letter` matches.
- [ ] **Step 2: Run** `make test` expecting compile failure (header missing).
- [ ] **Step 3: Implement** `Universe::build`: group by letter; galaxy 0 = recent at origin; others on a golden-angle spiral around origin, galaxy radius from sqrt(count); planets placed by Poisson-style rejection with `hash32(seed)` driven jitter inside the galaxy sphere, retrying with growing radius until non-overlapping.
- [ ] **Step 4: Run tests**, expect all U1 pass and previous 472 still pass.
- [ ] **Step 5: Commit** `feat: universe layout and warp targets`.

### Task 2: Flight camera (movement, scale, collision)

**Files:** Modify `include/zerog/universe.h`, `tests/test_universe.cpp`.

**Interfaces:**
- Consumes: `Universe`.
- Produces: `struct FlightInput{float sx=0, sy=0, z=0, shrink=0, pinch=0, dragX=0, dragY=0; bool warp=false; int warpTarget=-1; bool home=false, launch=false;}`; `class Flight{ void init(const Universe*); void step(double dt, const FlightInput&); V3d pos() const; double scale() const; double logScale() const; float roll() const; double speed() const; double nearestSurface() const; }`.
- Constants: `kMinLogScale=-9.0`, `kMaxLogScale=9.0`, `kBank=0.15`.

- [ ] **Step 1: Failing tests** `U2a` holding z forward for 3 s moves pos.z by roughly speed*3 and scale-proportional (speed halves when scale halves); `U2b` auto-scale: scale decreases as the camera approaches a planet surface and increases when leaving (monotonic over a straight approach); `U2c` camera never ends inside any planet (distance to centre >= radius*1.02) after flying straight at a planet for 20 s; `U2d` dt in {1e-6, 0.016, 1.0, 5.0, NaN, 1e9} and stick NaN/huge keep pos/scale finite and `logScale` within clamp; `U2e` manual shrink held lowers `logScale` below the auto target and releasing returns to auto within 3 s; `U2f` roll is bounded by `kBank` and returns to ~0 when sticks released; `U2g` no apps (n=0): flight works in empty space.
- [ ] **Step 2: Run** expect fail.
- [ ] **Step 3: Implement** `Flight::step`. Target log scale = `log(clamp(0.35*nearestSurface, e^kMin, e^kMax))`; ease `L` toward target with critically damped exact solution (reuse the form used in `spacefly.h`); manual shrink adds a held offset that decays when released. Velocity = input direction * `kBaseSpeed*scale()` smoothed with the same damper. After integrating, push the camera out of any planet to `radius*1.02` and cancel the inward velocity component.
- [ ] **Step 4: Run tests**; all pass.
- [ ] **Step 5: Commit** `feat: universe flight camera with log scale`.

### Task 3: Projection, focus and reach

**Files:** Modify `include/zerog/universe.h`, `tests/test_universe.cpp`.

**Interfaces:**
- Produces: `struct DrawPlanet{float sx,sy,sr,depth,alpha; int index; bool focused, reachable;}`; `void Flight::project(float w,float h,std::vector<DrawPlanet>& out,std::vector<Star>& stars) const`; reuse `space::Star`. `struct Hud{int focus; double distance; double scaleLog10;}` via `Hud Flight::hud() const`.
- Constants: `kNear=0.05` (relative), `kFarFade=400` (relative), focal = `0.9*h`.

- [ ] **Step 1: Failing tests** `U3a` a planet of radius r at relative depth d projects to `sr = focal*r/(scale*d)` and centred position (exact within 1e-3 px); `U3b` planets behind the camera are culled; `U3c` output is sorted far to near and finite across a 600-frame flight; `U3d` the planet under the screen centre is `focused`; `U3e` `reachable` is true only when `sr >= 60` px and the planet is focused; `U3f` stars stay finite and wrap with parallax.
- [ ] **Step 2: Run** expect fail.
- [ ] **Step 3: Implement** projection with fog alpha from depth; focus = smallest `hypot(sx-cx,sy-cy)/sr` with ratio < 1.2 (ties: nearest).
- [ ] **Step 4: Run tests**; all pass.
- [ ] **Step 5: Commit** `feat: universe projection and focus`.

### Task 4: Warp and Home

**Files:** Modify `include/zerog/universe.h`, `tests/test_universe.cpp`.

**Interfaces:**
- Produces: `void Flight::warpTo(int planet)`, `void Flight::goHome()`, `bool Flight::warping() const`; any stick/z/pinch input cancels a warp.

- [ ] **Step 1: Failing tests** `U4a` warp reaches within 3x radius of the target within 6 s of simulated time and leaves `warping()==false`; `U4b` the path never enters any planet (min over steps of distance minus radius > 0); `U4c` input mid-flight cancels it, camera stays finite; `U4d` warp to the nearest planet and to an invalid index (-1, n) are safe no-ops/clamped; `U4e` `goHome()` ends near `home()` with scale close to the auto scale; `U4f` flight duration grows with distance but never exceeds 6 s.
- [ ] **Step 2: Run** expect fail.
- [ ] **Step 3: Implement** smoothstep `u`; position from start to stand-off point `target - (0,0,radius*3)`; `L` follows `lerp(L0,L1,u) + bump*sin(pi*u)` with `bump = 0.35*log(1+distance/scale)` so it zooms out mid-flight; collision push-out each step.
- [ ] **Step 4: Run tests**; all pass.
- [ ] **Step 5: Commit** `feat: warp and home flights`.

### Task 5: Art cache policy

**Files:** Create `include/zerog/artcache.h`, `tests/test_artcache.cpp`; modify `Makefile`, `tests/harness.h`, `tests/run_all.cpp`.

**Interfaces:**
- Produces (namespace `zerog::art`): `enum Level{None=0,Far=1,Icon=2,Large=3}`; `struct Request{int index; Level level;}`; `class Cache{ void init(int n, size_t largeBudgetBytes, int maxLarge); void update(const universe::DrawPlanet* items,int count,uint64_t frame, std::vector<Request>& loads, std::vector<int>& evicts); void onLoaded(int index, Level l, size_t bytes); void onFailed(int index, Level l); Level resident(int index) const; size_t residentBytes() const; }`.
- Thresholds: Icon when `sr>=40` (drop below 32), Large when `sr>=160` (drop below 128), only for the nearest `maxLarge` focused-first items.

- [ ] **Step 1: Failing tests** `A1a` hysteresis: `sr` wobbling 158..162 does not toggle Large more than once; `A1b` at most one Large request per `update`; `A1c` resident Large count never exceeds `maxLarge` and bytes stay within budget after eviction (LRU, never evict a visible focused planet); `A1d` `onFailed(i, Large)` stops further Large requests for `i` and falls back to Icon; `A1e` planets leaving range are queued for eviction; `A1f` `n=0` and indices out of range are safe.
- [ ] **Step 2: Run** expect fail.
- [ ] **Step 3: Implement** per-app state `{resident, failedMask, lastUsed}`.
- [ ] **Step 4: Run tests**; all pass.
- [ ] **Step 5: Commit** `feat: art level cache policy`.

### Task 6: Vita app

**Files:** Modify `vita/space/main.cpp` (rewrite), keep `vita/space/CMakeLists.txt` (header-only deps).

**Interfaces:** Consumes `Universe`, `Flight`, `Cache`, `sfo.h`.

- [ ] **Step 1:** Implement apps list as before, plus `AppKey` from title first letter and recent flag from `last.txt` (last played only for now; extend later). Build `Universe`, `Flight`, `Cache`.
- [ ] **Step 2:** Input mapping per Global Constraints; analog dead zone 0.2; touch drag and two-finger pinch.
- [ ] **Step 3:** Draw: stars, planets back to front (glow, glass body, art fitted at native ratio inside the disc, rim, focus wake-up), reticle, name, scale readout, warp strip overlay.
- [ ] **Step 4:** Execute `Cache` requests: Far/Icon from `icon0.png`; Large tries `startup.png` then `bg0.png`; load at most one Large per frame; on failure call `onFailed`. Free textures only after `vita2d_wait_rendering_done()`.
- [ ] **Step 5:** Syntax-check with a small stub header set for the used psp2/vita2d calls if practical; otherwise state it is unchecked. Commit `feat: space launcher universe app`.

### Task 7: Browser demo and parity

**Files:** Create `demo/universe_demo.html` (JS port of Tasks 1-4, procedural fake app names/art), `demo/parity.js`.

- [ ] **Step 1:** Port `hash32`, layout, flight, projection, warp to JS.
- [ ] **Step 2:** Parity check: `node demo/parity.js` prints layout positions for a fixed seed list; a C++ test dump prints the same; compare for equality within 1e-6.
- [ ] **Step 3:** Render with Canvas: keyboard/gamepad mapping equals the Vita's (WASD/arrows, R/F forward/back, Q/E shrink/grow, Space launch demo, Tab warp strip, H home). Check in a browser that it runs without console errors.
- [ ] **Step 4:** Publish as an artifact for the user. Commit `feat: browser demo`.

### Task 8: Docs, CI, delivery

**Files:** Modify `docs/HUD_AND_SPACE.md`, `docs/STATUS.md`, `.github/workflows/vita.yml` only if needed.

- [ ] **Step 1:** Update docs with controls, art levels, unverified list. Step 2: full `make test` and `make test-san` green. Step 3: re-zip `zerog_vita_src.zip`, send. Step 4: report honestly.
