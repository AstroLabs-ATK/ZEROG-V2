// Per-stem clip gain stage for ZERO-G SUMMER. It is NEVER transparent: a clip gain (-24..+24 dB in 0.5 dB steps) scales the stem in front of a
// level-dependent saturator, and the saturator colours the stem even at 0 dB. Small-signal gain is exactly the clip gain (slope 1 at the origin).
// The shapers work relative to a calibration level Ar = -18 dBFS (u = x * gain / Ar), so a stem at -18 dBFS sees THD of about
//    Subtle -62 dB, Medium -52 dB, Strong -40 dB   (dominant harmonic of the flavour; calibrated by measurement in tests CG1).
//   OpAmp        symmetric tanh (odd harmonics), first-order antiderivative anti-aliasing (ADAA)
//   Transformer  a milder broadband tanh plus a stronger bend of the band below ~150 Hz (more distortion at low frequency than high)
//   Tube         asymmetric tanh bias (even harmonics, 2nd dominant) with a 5 Hz DC blocker, ADAA
// All state is double; denormals are flushed; NaN/Inf input becomes 0. No oversampling: ADAA keeps aliasing low at these drives (reported in
// tests, not claimed to be alias-free). Platform-free; tests: tests/test_summer_stage.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace zerog {
namespace stage {

enum class Flavour { OpAmp, Transformer, Tube };
enum class Depth { Subtle, Medium, Strong };
constexpr double kCalLevel = 0.12589254117941673;     // -18 dBFS

namespace detail {
inline double logcosh(double x) { const double a = std::fabs(x); return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453; }
// First-order ADAA of f(u) = tanh(k u) / k whose antiderivative is log(cosh(k u)) / k^2. Returns the filtered output given previous input.
struct AdaaTanh {
  double up = 0.0, Fp = 0.0;
  double run(double u, double k) {
    const double F = logcosh(k * u) / (k * k), du = u - up; double y;
    if (std::fabs(du) < 1e-7) y = std::tanh(k * 0.5 * (u + up)) / k; else y = (F - Fp) / du;
    up = u; Fp = F; return y;
  }
};
// First-order ADAA of the biased tube curve g(u) = (tanh(k u + b) - tanh b) / (k sech^2 b).
struct AdaaTube {
  double up = 0.0, Fp = 0.0;
  double run(double u, double k, double b) {
    const double th = std::tanh(b), n = k * (1.0 - th * th);
    const double F = (logcosh(k * u + b) / k - u * th) / n, du = u - up; double y;
    if (std::fabs(du) < 1e-7) y = (std::tanh(k * 0.5 * (u + up) + b) - th) / n; else y = (F - Fp) / du;
    up = u; Fp = F; return y;
  }
};
}  // namespace detail

class ClipStage {
 public:
  void prepare(double sr) {
    sr_ = sr > 8000.0 ? sr : 48000.0; smoothA_ = 1.0 - std::exp(-1.0 / (0.005 * sr_)); lpA_ = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 150.0 / sr_); dcA_ = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 5.0 / sr_);
    for (auto& c : ch_) { c = Chan(); }
    set(flavour_, depth_, gainDb_); gain_ = target_;
  }
  void set(Flavour f, Depth d, float clipGainDb) {
    flavour_ = f; depth_ = d; float db = clipGainDb != clipGainDb ? 0.f : clipGainDb; db = db < -24.f ? -24.f : (db > 24.f ? 24.f : db); db = std::floor(db * 2.f + 0.5f) * 0.5f; gainDb_ = db; target_ = std::pow(10.0, double(db) / 20.0);
    const int di = int(d);
    static const double kOp[3] = {0.0974, 0.173, 0.35};
    static const double kTfB[3] = {0.0877, 0.156, 0.315}, kTfL[3] = {0.206, 0.366, 0.74};
    static const double kTb[3] = {2.9e-3, 9.2e-3, 3.6e-2};
    kOp_ = kOp[di]; kTfB_ = kTfB[di]; kTfL_ = kTfL[di]; kTb_ = kTb[di]; bTb_ = 0.6;
  }
  float clipGainDb() const { return gainDb_; }
  void process(float* l, float* r, size_t n) {
    float* ch[2] = {l, r};
    for (size_t i = 0; i < n; ++i) {
      gain_ += smoothA_ * (target_ - gain_);
      for (int c = 0; c < 2; ++c) {
        if (!ch[c]) continue;
        double x = double(ch[c][i]); if (!(x == x) || std::fabs(x) > 1e6) x = 0.0;
        const double u = x * gain_ / kCalLevel; Chan& s = ch_[c]; double y;
        switch (flavour_) {
          case Flavour::OpAmp: y = s.a.run(u, kOp_); break;
          case Flavour::Transformer: {
            s.lp += lpA_ * (u + 1e-25 - s.lp);
            y = s.a.run(u, kTfB_) + (s.b.run(s.lp, kTfL_) - s.lp);
            break;
          }
          default: {
            y = s.t.run(u, kTb_, bTb_);
            s.dc += dcA_ * (y - s.dc); y -= s.dc; if (std::fabs(s.dc) < 1e-30) s.dc = 0.0;
            break;
          }
        }
        if (std::fabs(s.lp) < 1e-30) s.lp = 0.0;
        ch[c][i] = float(y * kCalLevel);
      }
    }
  }
 private:
  struct Chan { detail::AdaaTanh a, b; detail::AdaaTube t; double lp = 0.0, dc = 0.0; };
  double sr_ = 48000.0, smoothA_ = 0.01, lpA_ = 0.02, dcA_ = 0.0007, gain_ = 1.0, target_ = 1.0, kOp_ = 0.1, kTfB_ = 0.07, kTfL_ = 0.2, kTb_ = 3e-3, bTb_ = 0.6; float gainDb_ = 0.f;
  Flavour flavour_ = Flavour::OpAmp; Depth depth_ = Depth::Subtle; Chan ch_[2];
};

}  // namespace stage
}  // namespace zerog
