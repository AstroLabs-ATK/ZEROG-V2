// ZERO-G texture generator: planets as the control surface, and a photo as the seed. The four heaviest planets of a generated world become the four tracks; aiming at one
// selects it (input.h's Aimer); the photo's macro axes lean the learner's ranges so the first candidates already fit the picture. Platform-free, tested on the PC.
// Every mapping weight is a FIRST GUESS to tune by ear.
#pragma once
#include <algorithm>
#include <vector>
#include "input.h"
#include "vibes.h"
#include "world.h"

namespace zerog {
namespace gen {

// Leans the ranges toward the picture. strength 0 = no change, 1 = centre on the macro value. Widths are untouched, so the learner's floor still holds.
inline void leanRanges(Ranges& r, const Macros& m, float strength) {
  strength = clamp01(strength);
  struct Map { int param; int axis; bool invert; };
  static const Map layerMap[] = {{kTone, kAir, false}, {kSub, kWeight, false}, {kNoise, kGrit, false}, {kSpread, kSpace, false}, {kMotion, kMotion, false}, {kDrift, kChaos, false}, {kWave, kDensity, false}, {kPitch, kWeight, true}};
  static const Map rackMap[] = {{0, kMotion, false}, {1, kChaos, false}, {2, kGrit, false}, {3, kTilt, false}, {4, kWeight, false}, {5, kDensity, false}};
  for (int l = 0; l < 2; ++l) for (const Map& e : layerMap) { const int i = layerBase(l) + e.param; const float target = e.invert ? 1.f - m.v[e.axis] : m.v[e.axis]; r.c[i] = clampf(lerpf(r.c[i], target, strength), 0.f, 1.f); }
  for (const Map& e : rackMap) { const int i = slotIndex(e.param); r.c[i] = clampf(lerpf(r.c[i], m.v[e.axis], strength), 0.f, 1.f); }
}

// A hash that survives small changes to the picture: the features are rounded to coarse steps first. A value near a step edge can still flip it, so it is
// "usually the same", not always. (The exact hash in Features stays for bit-exact worlds.)
inline uint64_t looseHash(const Features& f) {
  auto q = [](float v, int n) { return uint64_t(clampf(v, 0.f, 0.9999f) * float(n)); };
  uint64_t h = 0; h = h * 8 + q(f.lightMean, 6); h = h * 8 + q(f.hue, 8); h = h * 8 + q(f.sat, 4); h = h * 8 + q(f.detail, 4); h = h * 8 + q(f.warm, 4); h = h * 8 + q(f.orientation, 4); h = h * 8 + q(f.entropy, 4); h = h * 8 + q(f.symLR, 4);
  return mix64(h + 0x51ED270Bull);
}

struct PlanetTracks { int idx[4] ; int n = 0; };

inline PlanetTracks assignTracks(const World& w, int maxTracks = 4) {
  PlanetTracks t; std::vector<int> order; for (size_t i = 0; i < w.planets.size(); ++i) order.push_back(int(i));
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return w.planets[size_t(a)].mass > w.planets[size_t(b)].mass; });
  t.n = int(std::min<size_t>(order.size(), size_t(std::max(0, std::min(maxTracks, 4))))); for (int i = 0; i < t.n; ++i) t.idx[i] = order[size_t(i)]; return t;
}
// Which track is the camera aiming at? -1 for none. `aimer` keeps its own stickiness between calls.
inline int aimedTrack(const World& w, const PlanetTracks& t, Vec3 origin, Vec3 aim, Aimer& aimer) {
  std::vector<Vec3> pos; for (int i = 0; i < t.n; ++i) pos.push_back(w.planets[size_t(t.idx[i])].pos);
  if (pos.empty()) return -1;
  return aimer.update(origin, aim, pos);
}
inline float defaultGain(const World& w, const PlanetTracks& t, int track) { if (track < 0 || track >= t.n) return 0.8f; return clampf(0.5f + 0.4f * w.planets[size_t(t.idx[track])].mass, 0.3f, 0.9f); }

}  // namespace gen
}  // namespace zerog
