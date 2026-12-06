// ZERO-G texture generator: the learner. Each dial has a range the randomiser may draw from. Keeping a candidate pulls every range toward its values and narrows
// it; discarding pushes the range away from them. A width floor stops any range collapsing to one value, so the generator keeps a spread of sounds.
// This learns what YOU keep; it knows nothing about what sounds good. Platform-free, tested on the PC.
#pragma once
#include <cstdio>
#include <string>
#include "cascade.h"

namespace zerog {
namespace gen {

struct Ranges {
  static constexpr float kMinHalf = 0.06f;   // a range is never narrower than 0.12 of the dial
  float c[kParams], w[kParams]; int keeps = 0, discards = 0;
  Ranges() { reset(); }
  void reset() { for (int i = 0; i < kParams; ++i) { c[i] = 0.5f; w[i] = 0.5f; } keeps = discards = 0; }
  float lo(int i) const { return std::max(0.f, c[i] - w[i]); }
  float hi(int i) const { return std::min(1.f, c[i] + w[i]); }
  void keep(const ParamSet& p) {
    for (int i = 0; i < kParams; ++i) { const float v = clamp01(p.v[i]); c[i] += 0.3f * (v - c[i]); w[i] = std::max(kMinHalf, std::max(w[i] * 0.85f, std::fabs(v - c[i]))); c[i] = clampf(c[i], 0.f, 1.f); }
    ++keeps;
  }
  void discard(const ParamSet& p) {
    for (int i = 0; i < kParams; ++i) { const float v = clamp01(p.v[i]); if (std::fabs(v - c[i]) < 0.5f * w[i]) c[i] = clampf(c[i] - 0.1f * (v - c[i]) - (v == c[i] ? 0.02f : 0.f), 0.f, 1.f); }
    ++discards;
  }
  std::string serialize() const { std::string s = "ranges " + std::to_string(keeps) + " " + std::to_string(discards) + "\n"; char b[48]; for (int i = 0; i < kParams; ++i) { snprintf(b, sizeof b, "%.4f %.4f\n", c[i], w[i]); s += b; } return s; }
  bool parse(const std::string& t) {
    Ranges r; int k, d, n = 0; if (sscanf(t.c_str(), "ranges %d %d\n%n", &k, &d, &n) < 2 || n <= 0) return false;
    const char* p = t.c_str() + n; for (int i = 0; i < kParams; ++i) { float c, w; int m = 0; if (sscanf(p, "%f %f\n%n", &c, &w, &m) != 2 || m <= 0) return false; if (!(c == c) || !(w == w)) return false;
      r.c[i] = clampf(c, 0.f, 1.f); r.w[i] = clampf(w, kMinHalf, 0.5f); p += m; }
    r.keeps = std::max(0, k); r.discards = std::max(0, d); *this = r; return true;
  }
};

// Draws a ParamSet: dials are visited in a shuffled order, each drawn inside its range (centre-weighted), and every move cascades. Same Rng -> same result.
inline ParamSet randomise(const Ranges& r, const Cascade& cas, Rng& rng) {
  ParamSet p; int order[kParams]; for (int i = 0; i < kParams; ++i) order[i] = i;
  for (int i = kParams - 1; i > 0; --i) std::swap(order[i], order[int(rng.next() % uint64_t(i + 1))]);
  for (int k = 0; k < kParams; ++k) { const int i = order[k]; const float u = 0.5f * (rng.uniform() + rng.uniform()); cas.turn(p, i, r.lo(i) + (r.hi(i) - r.lo(i)) * u); }
  for (int i = 0; i < kParams; ++i) p.v[i] = clampf(p.v[i], r.lo(i), r.hi(i));   // the cascade may not leave the learned range
  return p;
}

}  // namespace gen
}  // namespace zerog
