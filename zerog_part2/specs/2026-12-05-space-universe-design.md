# ZERO-G SPACE: the universe redesign (design)

Status: DRAFT, waiting for the user's approval. Nothing is built from this yet.
Date: 2026-12-05. Target: PS Vita PCH-1000, HENkaku Ensō 3.65, VitaSDK + vita2d.

## Intent and why

The current launcher is a horizontal row of bubbles with some depth spread. The user wants it to feel like
flying through space: real depth on x, y and z, and a sense of scale. You can "shrink" until each app is a
planet-sized bubble, with its artwork shown in its original aspect ratio and at high definition when you are close.
The user said they understand more development of the idea is needed.

## Goals

1. Left stick moves on x/y. A held button moves along z (forward and back). Moving on all three together works.
2. The universe holds 100+ apps. Each app is a planet-sized bubble. Getting close makes its art sharper.
3. Art keeps its native aspect ratio (no stretching, no square-cropping).
4. One specific app is always reachable in a few seconds: free flight plus a **warp strip** (letters, plus recent).
5. Launch from the nearest centred bubble with Cross, as today (`psgm:play?titleid=...`).
6. Everything that can be tested without a Vita is tested on PC first (camera, scale, warp path, LOD choice, budgets).

## Non-goals

- No true 3D meshes, no rotation of the planets, no lighting engine on the Vita. Planets are camera-facing quads/discs
  with baked shading (it reads as a sphere, it is not one).
- No free-look (yaw/pitch). The camera always faces +z. This is deliberate (see anti-goals).
- No networking, no editing LiveArea itself. This is the homebrew launcher app (`ZEROSPACE1`) only.

## Anti-goals (things that would make it a failure even if it "works")

- Getting lost with no obvious way back. Warp and a one-press **Home** are always available.
- Motion that makes the user queasy: no roll beyond a small bank, capped acceleration, no hard stops mid-air.
- Hitching while art streams in. Loading must never stall a frame.
- Blurry planets up close. If the sharp art is missing the planet must fall back gracefully, not look broken.

## Constraints

- Vita memory: textures live in a small VRAM/CDRAM budget. Only a few large textures can be resident (cap about 4 large, about 120 small).
- `icon0.png` is 128x128 only. Larger art comes from the app's LiveArea: `sce_sys/livearea/contents/bg0.png`
  (typically 840x500) and `startup.png` (about 280x158). **This is from general knowledge, not yet checked on the
  user's device.** The app must treat every file as optional and fall back down the chain.
- Float precision: a camera that spans galaxy-to-planet scales needs double for camera position and scale; relative
  offsets are converted to float for drawing.
- Existing rules still apply: private heap discipline is for the plugins only; this app is a normal VitaSDK app.
- The sandbox cannot run a Vita. PC tests prove the maths and budgets only.

## Approaches considered

| | A. Perspective billboards with a log-scale camera (recommended) | B. Real 3D with vitaGL | C. Keep the 2.5D row, add more depth |
|---|---|---|---|
| What it is | Each planet is a textured, shaded disc drawn by vita2d at a perspective-projected position and size. The camera has a position (x,y,z) and a **log scale**. | Sphere meshes with textures, real lighting. | Today's layout with more parallax. |
| Fits "universe + shrink" | Yes: scale is a first-class camera value | Yes | No: no true z travel, no scale |
| Risk on an unverified Vita build | Low: same vita2d path already in the project | High: new dependency, shaders, build and driver unknowns | Lowest |
| Art in native ratio | Easy (quad is sized from the image) | Harder (UV and sphere mapping distorts it) | Easy |
| Cost | Moderate | Large | Small |

Chosen: **A**. It matches the user's words (art in its original ratio), reuses the code that already exists, and keeps
the unverified surface small. B is the upgrade path if A looks flat on the real screen. Marked as the builder's call, not
something the user agreed to.

## Design

### World and camera
- World: planets placed in galaxies (clusters). Camera state: position `(x,y,z)` and `L = log(scale)`, all in double.
- Relative position of a planet to the camera is `(P - C) / scale`. Perspective: `screen = centre + f * rel.xy / rel.z`.
- Painter's order by depth, back to front. Planets behind the camera or beyond a far plane are culled. Distance fog fades far ones.
- **Auto-scale (my call):** the camera scale follows the distance to the nearest planet surface, smoothly, so you
  naturally "shrink" as you approach and "grow" as you leave. Speed scales with the same value, so crossing a planet and
  crossing a galaxy both take similar time. Manual override: hold Square to shrink, hold Triangle to grow; auto
  resumes when released. Scale is clamped to a safe range so floats never overflow.

### Controls (my proposal, easy to change)
| Input | Action |
|---|---|
| Left stick | move x/y |
| Hold R / hold L | move forward / back along z (stick still works at the same time) |
| Hold Square / Triangle (rare) | manual shrink / grow |
| Cross | launch the planet under the reticle (must be within reach) |
| Select (or touch the top-left letter chip) | open the **warp strip** |
| Start | **Home** (fly back to the Recent galaxy) |
| Front touch drag | pan x/y with momentum. Two-finger pinch: scale |
Note: the warp strip is on Select because the shoulders are used for z.

### Layout of the universe (my call)
- **Home galaxy** near the origin: the most recently played apps (from the existing last-played data when available).
- Other galaxies on spiral arms, one per letter group (A-C, D-F, ...), apps sorted A-Z inside each. This makes the warp
  strip meaningful: a letter is a place.
- Seeds are fixed so the same app always sits in the same place (you learn where things are).

### Warp
- The strip lists the letter groups and a Recent entry. Choosing one starts an automatic flight: zoom out, glide across,
  zoom in and settle near the target. It uses a smooth easing path, can be cancelled by any stick input, and never
  passes through a planet (the path is checked against nearby planets and lifted if needed).

### Planet look
- A planet is a circular glass bubble. Inside it the art is drawn **uncropped at its native aspect ratio**, fitted inside
  the disc (letterboxed on a dark ground when the ratio is not square). Baked rim light, soft atmosphere glow, small specular.
- The look is built with the procedural renderer (shading as small shared textures: rim, glow, specular), and the
  frontend-design rules for colour and type: deep space blue/black, the existing vintage magenta used sparingly as the
  accent (reticle, selected name), one clean sans for names. One memorable element: the planet that is in the reticle
  "wakes up": its glow brightens and its art sharpens in.

### Art levels (LOD) and streaming
1. Far: a 64x64 downscale of `icon0.png`, always resident for every app.
2. Near: full `icon0.png` (128x128) for planets within a medium range.
3. Close: `startup.png`, then `bg0.png` if present, for at most about 4 planets nearest the reticle.
Rules: hysteresis so levels never flicker; at most one large load per frame; a worker thread decodes and the main thread
uploads; loads are cancelled when the planet leaves range; a hard budget on resident bytes with least-recently-used eviction.
Any missing file falls back to the next level down.

### UI chrome
- Reticle at screen centre. The name of the planet under it. A tiny scale readout ("galaxy ... planet") so size is felt.
- The existing HUD plugin is independent and unchanged.

## Testing (PC, before any Vita)
- Camera: critically damped motion has no overshoot; same result at 30 and 60 fps timesteps.
- Scale: auto-scale is monotonic in distance, clamped, and stays finite across extreme positions; no NaN or inf.
- Projection: a planet of known size at known distance projects to the expected radius and position; behind-camera culled.
- Warp: always arrives within a tolerance, is cancelable, and never crosses a planet.
- LOD: hysteresis (no flicker), at most N large textures, resident bytes under the cap, eviction order is LRU.
- Layout: deterministic from the seed; every app gets a unique spot; no two planets overlap.
- Existing 472 tests stay green; ASan/UBSan builds run.

## What is left to the builder
- Exact numbers (galaxy spacing, planet radius, speeds, fog) tuned in the PC preview, then adjusted after the user tries it.
- Whether a 30 fps cap is needed once the real draw cost is known.
- The art-level thresholds, after seeing real sizes on the user's screen.

## Honest status
Nothing here has been built or run on a Vita. LiveArea file paths and sizes are from general knowledge and must be checked
on the user's device. The look and feel, frame rate, streaming smoothness and launching all need the user's own testing.
