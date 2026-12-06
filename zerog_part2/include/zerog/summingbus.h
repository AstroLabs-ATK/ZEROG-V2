// Summing bus for ZERO-G SUMMER: up to 8 stems to one stereo pair.
//   Digital        plain double-precision sum (the Reference sum).
//   Voltage        passive voltage summing: every stem drives the shared bus node through (source impedance + mix resistor); the node has a load
//                  resistor and the L and R bus nodes are coupled by a large resistor (finite isolation). Weights come from a nodal solve of this
//                  resistor network (static gain matrix), then a make-up gain makes equal, ideal stems sum exactly like Digital. What remains of
//                  "passive summing" is what a resistor network really does: each stem's gain depends on the others' loading, resistor tolerance
//                  makes stems differ slightly, and a little of one side leaks into the other.
//   VirtualEarth   current summing into a virtual earth: no loading interaction; only each stem's own resistance sets its weight.
// Resistor tolerance is a seeded spread, repeatable. Component values are my own adjustable models, not measurements of any unit.
// Platform-free; tests: tests/test_summer_stage.cpp.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace zerog {
namespace bus {

enum class Mode { Digital, Voltage, VirtualEarth };
constexpr int kMaxStems = 8;
constexpr double kSourceZ[4] = {0.0, 50.0, 150.0, 600.0};
constexpr double kSumR[4] = {1000.0, 4700.0, 10000.0, 47000.0};
constexpr double kLoadR[4] = {10000.0, 47000.0, 100000.0, 1000000.0};
constexpr double kTolPct[4] = {0.0, 0.1, 0.5, 1.0};
constexpr double kCoupleR[4] = {0.0, 1000000.0, 470000.0, 100000.0};      // 0 = no coupling (perfect isolation)

struct Params {
  int sourceZ = 1, sumR = 1, load = 2, tolerance = 0, couple = 1;
  uint32_t seed = 1;
  float extraZ[kMaxStems] = {0, 0, 0, 0, 0, 0, 0, 0};    // additional source impedance per stem, ohms
};

class SummingBus {
 public:
  void prepare(int stems) { n_ = stems < 1 ? 1 : (stems > kMaxStems ? kMaxStems : stems); set(Mode::Digital, Params()); }
  void set(Mode m, const Params& p) {
    mode_ = m; p_ = p; auto cl = [](int v) { return v < 0 ? 0 : (v > 3 ? 3 : v); };
    const double zs = kSourceZ[cl(p.sourceZ)], rm = kSumR[cl(p.sumR)], rl = kLoadR[cl(p.load)], tol = kTolPct[cl(p.tolerance)] * 0.01, rc = kCoupleR[cl(p.couple)];
    uint32_t s = p.seed ? p.seed : 1u; double sg[2] = {0, 0};
    for (int i = 0; i < n_; ++i) for (int c = 0; c < 2; ++c) {
      s ^= s << 13; s ^= s >> 17; s ^= s << 5; const double u = double(s >> 8) / 16777216.0 * 2.0 - 1.0;
      const double ex = double(p.extraZ[i] < 0.f ? 0.f : p.extraZ[i]), R = zs + ex + rm * (1.0 + tol * u);
      g_[i][c] = 1.0 / R; sg[c] += g_[i][c]; v_[i][c] = (zs + rm) / R;
    }
    const double g0 = 1.0 / (zs + rm), gc = rc > 0.0 ? 1.0 / rc : 0.0, makeup = (double(n_) * g0 + 1.0 / rl) / g0;
    const double a = sg[0] + 1.0 / rl + gc, d = sg[1] + 1.0 / rl + gc, det = a * d - gc * gc;
    inv_[0][0] = d / det; inv_[1][1] = a / det; inv_[0][1] = inv_[1][0] = gc / det; mk_ = makeup;
  }
  Mode mode() const { return mode_; }
  // Effective weight of stem i's own channel c (0 = L, 1 = R) in the output of the same channel.
  double selfWeight(int i, int c) const { if (mode_ == Mode::Digital) return 1.0; if (mode_ == Mode::VirtualEarth) return v_[i][c]; return mk_ * inv_[c][c] * g_[i][c]; }
  // Weight of stem i's channel `from` in the output of the other channel (the leak).
  double leakWeight(int i, int from) const { if (mode_ != Mode::Voltage) return 0.0; return mk_ * inv_[1 - from][from] * g_[i][from]; }
  void process(const float* const* l, const float* const* r, size_t n, float* outL, float* outR) const {
    for (size_t k = 0; k < n; ++k) {
      double sl = 0.0, sr = 0.0;
      for (int i = 0; i < n_; ++i) {
        double a = l && l[i] ? double(l[i][k]) : 0.0, b = r && r[i] ? double(r[i][k]) : 0.0;
        if (!(a == a) || std::fabs(a) > 1e9) { a = 0.0; }
        if (!(b == b) || std::fabs(b) > 1e9) { b = 0.0; }
        if (mode_ == Mode::Digital) { sl += a; sr += b; }
        else if (mode_ == Mode::VirtualEarth) { sl += v_[i][0] * a; sr += v_[i][1] * b; }
        else { sl += g_[i][0] * a; sr += g_[i][1] * b; }
      }
      if (mode_ == Mode::Voltage) { const double ol = mk_ * (inv_[0][0] * sl + inv_[0][1] * sr), orr = mk_ * (inv_[1][0] * sl + inv_[1][1] * sr); sl = ol; sr = orr; }
      outL[k] = float(sl); outR[k] = float(sr);
    }
  }
 private:
  int n_ = 2; Mode mode_ = Mode::Digital; Params p_; double g_[kMaxStems][2] = {}, v_[kMaxStems][2] = {}, inv_[2][2] = {}, mk_ = 1.0;
};

}  // namespace bus
}  // namespace zerog
