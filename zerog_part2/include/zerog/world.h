#pragma once
// Picture features -> macro axes -> style controls -> finite-but-vast world settings.
// Every mapping weight here is a FIRST GUESS that needs tuning by ear.
#include "common.h"
#include "features.h"

namespace zerog {

enum Axis { kWeight = 0, kAir, kGrit, kSpace, kMotion, kTilt, kDensity, kChaos, kAxisCount };

struct Macros {
  std::array<float, kAxisCount> v{};
};

inline const char* axisName(int i) {
  static const char* n[kAxisCount] = {"weight", "air", "grit", "space", "motion", "tilt", "density", "chaos"};
  return n[i];
}

// What the picture says, before any style control. Each category is shaped on its own first;
// the macro axes are the combination.
inline Macros pictureMacros(const Features& f, float motionEnergy = -1.f) {
  Macros m;
  m.v[kWeight] = clamp01(0.55f * (1.f - f.lightMean) + 0.30f * f.shadowShare + 0.15f * f.warm);
  m.v[kAir] = clamp01(0.50f * f.lightMean + 0.30f * f.highlightShare + 0.20f * (1.f - f.warm));
  m.v[kGrit] = clamp01(0.45f * f.detail + 0.25f * f.edgeDensity + 0.15f * f.sat + 0.15f * f.noise);
  m.v[kSpace] = clamp01(0.50f * (1.f - f.detail) + 0.30f * f.symLR + 0.20f * f.lightSpread);
  float mo = 0.5f * f.orientStrength + 0.3f * f.repeatStrength + 0.2f * f.edgeDensity;
  if (motionEnergy >= 0.f) mo = 0.5f * mo + 0.5f * clamp01(motionEnergy);
  m.v[kMotion] = clamp01(mo);
  m.v[kTilt] = clamp01(f.warm);
  m.v[kDensity] = clamp01(0.5f * f.entropy + 0.3f * clamp01(f.colourCount * 2.5f) + 0.2f * f.edgeDensity);
  m.v[kChaos] = clamp01(0.5f * f.noise + 0.3f * f.entropy + 0.2f * (1.f - f.symLR));
  return m;
}

inline Macros quantise(Macros m, int steps = 64) {
  for (auto& x : m.v) x = std::round(clamp01(x) * float(steps - 1)) / float(steps - 1);
  return m;
}

// ---- finite, curated choices ("voicing")
constexpr int kScaleCount = 9;
inline const char* scaleName(int i) {
  static const char* n[kScaleCount] = {"phrygian", "harmonic minor", "natural minor", "minor pentatonic", "blues",
                                      "dorian",   "mixolydian",     "major pentatonic", "lydian"};
  return n[i];
}
constexpr int kCrusherFamilies = 8;
inline const char* crusherName(int i) {
  static const char* n[kCrusherFamilies] = {"clean 24", "warm 16", "dusty 12", "sampler 12/26k",
                                           "crunch 10", "grit 8",  "lofi 6",   "broken 4"};
  return n[i];
}
inline int allowedSubdivision(int i) {
  static const int s[8] = {3, 4, 5, 6, 7, 8, 12, 16};
  return s[i];
}

struct Voicing {
  int root = 0;          // pitch class 0..11
  int scale = 0;         // index into scaleName
  int crusherFamily = 0;
  int subdivision = 0;   // steps per repeat, 0 = free / unquantised
};

inline Voicing voice(const Features& f) {
  Voicing v;
  v.root = f.hueStrength >= 0.15f ? int(f.hue * 12.f) % 12 : int(f.hash % 12u);  // colourless photo: hash picks
  float bright = clamp01(0.5f * f.lightMean + 0.5f * f.warm);
  v.scale = std::min(kScaleCount - 1, int(bright * float(kScaleCount)));
  float g = clamp01(0.6f * f.detail + 0.2f * f.noise + 0.2f * (1.f - f.lightMean));
  v.crusherFamily = std::min(kCrusherFamilies - 1, int(g * float(kCrusherFamilies)));
  if (f.repeatStrength < 0.35f || f.repeatPeriod <= 0.f) {
    v.subdivision = 0;
  } else {
    float reps = 1.f / f.repeatPeriod;
    float best = 1e9f;
    for (int i = 0; i < 8; ++i) {
      float d = std::fabs(reps - float(allowedSubdivision(i)));
      if (d < best) {
        best = d;
        v.subdivision = allowedSubdivision(i);
      }
    }
  }
  return v;
}

// ---- style controls: lock, deviation, lean, range, focus
struct StyleControls {
  bool locked = false;
  Macros style{};                   // S: the locked vibe
  float deviation = 1.f;            // how much a new picture may pull away from S (0..1)
  float stepCap = 1.f;              // max per-axis change one picture may cause
  float lean = 0.5f;                // -1 mirrors the picture's pull, 0 = on style, +1 = full pull
  float range = 0.5f;               // 0..1 -> max per-axis distance from S (soft limit)
  std::array<float, kAxisCount> focus{{1, 1, 1, 1, 1, 1, 1, 1}};
  float focusStrict = 0.f;          // 0 = ignore focus, 1 = axes with focus 0 are frozen
};

inline Macros applyStyle(const StyleControls& sc, const Macros& P) {
  if (!sc.locked) return P;
  Macros out;
  const float rmax = 0.05f + 0.95f * clamp01(sc.range);
  for (int i = 0; i < kAxisCount; ++i) {
    float w = lerpf(1.f, clamp01(sc.focus[size_t(i)]), clamp01(sc.focusStrict));
    float d = clampf(P.v[size_t(i)] - sc.style.v[size_t(i)], -sc.stepCap, sc.stepCap);
    float delta = sc.lean * (clamp01(sc.deviation) * w * d);
    float soft = rmax * std::tanh(delta / rmax);
    out.v[size_t(i)] = clamp01(sc.style.v[size_t(i)] + soft);
  }
  return out;
}

// ---- world
enum class Arrangement { Cluster, Ring, Scatter };

struct Planet {
  Vec3 pos;            // unit-sphere space (|pos| <= 1)
  float mass = 0.5f;
  int type = 0;        // 0..5
  float ecc = 0.1f;
  float phase = 0.f;
  float periodBeats = 8.f;
};

struct World {
  Macros macros;
  Voicing voicing;
  Arrangement arrangement = Arrangement::Cluster;
  std::vector<Planet> planets;
  uint64_t seed = 0;
};

// variation 0: same picture + same controls -> bit-identical world, entropyBits ignored.
// variation > 0: entropyBits (sensor noise, capture time, ...) feeds the seed and jitters the macros.
inline World generateWorld(const Features& f, const StyleControls& sc, float variation, uint64_t entropyBits,
                           float motionEnergy = -1.f) {
  World w;
  Macros m = applyStyle(sc, pictureMacros(f, motionEnergy));
  variation = clamp01(variation);
  w.seed = variation > 0.f ? mix64(f.hash ^ mix64(entropyBits)) : f.hash;
  Rng rng(w.seed);
  for (int i = 0; i < kAxisCount; ++i) {
    float j = rng.gauss();  // always drawn so the sequence does not depend on variation
    m.v[size_t(i)] = clamp01(m.v[size_t(i)] + variation * 0.15f * j);
  }
  w.macros = quantise(m);
  w.voicing = voice(f);
  const int count = 3 + std::min(9, int(w.macros.v[kDensity] * 9.999f));
  if (f.symLR > 0.75f && f.symUD > 0.75f) w.arrangement = Arrangement::Ring;
  else if (f.edgeDensity > 0.25f) w.arrangement = Arrangement::Scatter;
  else w.arrangement = Arrangement::Cluster;
  const int typeBase = int(f.hue * 6.f) % 6;
  Vec3 centre{(f.comX - 0.5f) * 0.6f, 0.f, (f.comY - 0.5f) * 0.6f};
  for (int i = 0; i < count; ++i) {
    Planet p;
    switch (w.arrangement) {
      case Arrangement::Ring: {
        float ang = 2.f * kPi * (float(i) + rng.range(-0.2f, 0.2f)) / float(count);
        float r = rng.range(0.55f, 0.7f);
        p.pos = {r * std::cos(ang), rng.range(-0.15f, 0.15f), r * std::sin(ang)};
        break;
      }
      case Arrangement::Scatter: {
        Vec3 best;
        for (int tries = 0; tries < 30; ++tries) {
          Vec3 c;
          int guard = 0;
          do {
            c = {rng.range(-1.f, 1.f), rng.range(-1.f, 1.f), rng.range(-1.f, 1.f)};
          } while (length(c) > 1.f && ++guard < 20);
          if (length(c) > 1.f) c = normalized(c);
          best = c;
          bool ok = true;
          for (const Planet& q : w.planets)
            if (length(q.pos - c) < 0.2f) ok = false;
          if (ok) break;
        }
        p.pos = best;
        break;
      }
      case Arrangement::Cluster:
      default: {
        Vec3 c = centre + Vec3{rng.gauss() * 0.25f, rng.gauss() * 0.15f, rng.gauss() * 0.25f};
        p.pos = length(c) > 1.f ? normalized(c) : c;
        break;
      }
    }
    float u = rng.uniform();
    p.mass = clampf((0.2f + 0.8f * u * u) * (0.5f + 0.5f * f.detail), 0.05f, 1.f);
    p.type = (typeBase + i) % 6;
    p.ecc = rng.range(0.05f, 0.2f + 0.5f * w.macros.v[kMotion]);
    p.phase = rng.range(0.f, 2.f * kPi);
    p.periodBeats = float(4 << int(rng.uniform() * 4.f));
    w.planets.push_back(p);
  }
  return w;
}

// ---- where the space is built (independent of the picture and the style)
struct Anchor {
  Vec3 origin;
  float yaw = 0.f;     // radians, set from the heading when the anchor is placed
  float scale = 1.f;   // metres per unit
  float height = 0.f;  // vertical offset in metres
  Vec3 toWorld(Vec3 p) const {
    float c = std::cos(yaw), s = std::sin(yaw);
    Vec3 r{p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
    r = r * scale;
    return {origin.x + r.x, origin.y + height + r.y, origin.z + r.z};
  }
};

}  // namespace zerog
