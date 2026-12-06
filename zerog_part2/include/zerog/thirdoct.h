// 1/3-octave analyzer for ZERO-G SUMMER's Meters page: 31 bands, centres 1000 * 10^(k/10) for k = -17..13 (about 20 Hz .. 20 kHz).
// Each band is two cascaded RBJ band-pass biquads (0 dB at centre, one-third-octave wide), run in double. The reading is the smoothed
// mean square of the band (125 ms one-pole) in dBFS RMS, so a full-scale sine reads -3.01 dB at its band centre. Display only: it never
// changes audio. Default analyses the mono sum (L+R)/2 to save CPU (out-of-phase content cancels, by design); perChannel analyses both.
// Bands whose upper edge is above the Nyquist frequency are not analysed and read -120. Platform-free; tests: tests/test_summer_third.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace zerog {
namespace third {

constexpr int kBands = 31;
constexpr float kFloorDb = -120.0f;
inline double centre(int band) { return 1000.0 * std::pow(10.0, double(band - 17) / 10.0); }

class Analyzer {
 public:
  void prepare(double sr, bool perChannel = false) {
    sr_ = sr > 8000.0 ? sr : 48000.0; per_ = perChannel;
    const double w = 3.14159265358979323846;
    for (int b = 0; b < kBands; ++b) {
      const double fc = centre(b); active_[b] = fc * std::pow(2.0, 1.0 / 6.0) < 0.5 * sr_;
      const double w0 = 2.0 * w * fc / sr_, s = std::sin(w0);
      const double bwOct = 1.0 / 3.0, q = 1.0 / (2.0 * std::sinh(0.34657359027997264 * bwOct * w0 / (s > 1e-9 ? s : 1e-9)));
      const double alpha = s / (2.0 * q), a0 = 1.0 + alpha;
      Bq& c = coef_[b]; c.b0 = alpha / a0; c.b1 = 0.0; c.b2 = -alpha / a0; c.a1 = -2.0 * std::cos(w0) / a0; c.a2 = (1.0 - alpha) / a0;
    }
    smoothA_ = 1.0 - std::exp(-1.0 / (0.125 * sr_));
    reset();
  }
  void reset() { for (int b = 0; b < kBands; ++b) { ms_[b] = 0.0; hold_[b] = 0.0; holdAge_[b] = 0.0; for (int c = 0; c < 2; ++c) for (int k = 0; k < 2; ++k) for (int j = 0; j < 2; ++j) st_[b][c][k][j] = 0.0; } }
  void feed(const float* l, const float* r, size_t n) {
    if (sr_ == 0.0) prepare(48000.0);
    const int chans = per_ ? 2 : 1;
    for (size_t i = 0; i < n; ++i) {
      double x[2] = {l ? double(l[i]) : 0.0, r ? double(r[i]) : 0.0};
      for (int c = 0; c < 2; ++c) if (!(x[c] == x[c]) || std::fabs(x[c]) > 1e6) x[c] = 0.0;
      double in[2] = {per_ ? x[0] : 0.5 * (x[0] + x[1]), x[1]};
      for (int b = 0; b < kBands; ++b) {
        if (!active_[b]) continue;
        double p = 0.0;
        for (int c = 0; c < chans; ++c) { double y = run(coef_[b], st_[b][c][0], in[c] + 1e-25); y = run(coef_[b], st_[b][c][1], y); p += y * y; }
        p /= double(chans);
        ms_[b] += smoothA_ * (p - ms_[b]);
        if (ms_[b] < 1e-30) ms_[b] = 0.0;
      }
    }
    elapsed_ += double(n) / sr_;
    updateHold(double(n) / sr_);
  }
  // dbOut[kBands]: smoothed band level in dBFS RMS (-120 floor).
  void read(float* dbOut) const { for (int b = 0; b < kBands; ++b) dbOut[b] = toDb(ms_[b]); }
  // Peak-hold of the smoothed levels: holds 1 s, then falls 15 dB per second.
  void readHold(float* dbOut) const { for (int b = 0; b < kBands; ++b) dbOut[b] = toDb(hold_[b]); }
  bool bandActive(int b) const { return b >= 0 && b < kBands && active_[b]; }
 private:
  struct Bq { double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
  static double run(const Bq& q, double* s, double x) { const double y = q.b0 * x + s[0]; s[0] = q.b1 * x - q.a1 * y + s[1]; s[1] = q.b2 * x - q.a2 * y; return y; }
  static float toDb(double ms) { return ms > 1e-12 ? std::max(kFloorDb, float(10.0 * std::log10(ms))) : kFloorDb; }
  void updateHold(double dt) {
    const double fall = std::pow(10.0, -15.0 * dt / 10.0);   // power factor for 15 dB per second
    for (int b = 0; b < kBands; ++b) {
      if (ms_[b] >= hold_[b]) { hold_[b] = ms_[b]; holdAge_[b] = 0.0; }
      else { holdAge_[b] += dt; if (holdAge_[b] > 1.0) hold_[b] *= fall; if (hold_[b] < 1e-30) hold_[b] = 0.0; }
    }
  }
  double sr_ = 0.0, smoothA_ = 0.0, elapsed_ = 0.0; bool per_ = false;
  bool active_[kBands] = {};
  Bq coef_[kBands]; double st_[kBands][2][2][2] = {}; double ms_[kBands] = {}, hold_[kBands] = {}, holdAge_[kBands] = {};
};

}  // namespace third
}  // namespace zerog
