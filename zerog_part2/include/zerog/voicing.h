// Fixed "voicing" curve for ZERO-G SUMMER: three RBJ biquads (low shelf 120 Hz, wide bell 2 kHz Q 0.5, high shelf 8 kHz) in double.
// No analysis and no reference: the curve is a gentle built-in shape scaled by `amount`, plus three trims of +-6 dB.
//   gain(low shelf)  = amount * 1.0 + lowDb      gain(bell) = amount * 0.8 + midDb      gain(high shelf) = amount * 1.2 + highDb   (dB)
// The base numbers (1.0, 0.8, 1.2 dB) are MY adjustable default shape (a little low weight, a little presence, a little air); they are not a copy
// of any plugin, engineer or published curve. Changes crossfade over 12 ms (raised cosine) with the filter state carried over; at amount 0 and
// zero trims the processor is bypassed and the audio is bit-identical. Optional mid/side application. Platform-free; tests: tests/test_summer_voicing.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>

namespace zerog {
namespace voice {

struct Settings {
  float amount = 0.5f;                       // 0..1 scales the built-in shape
  float lowDb = 0.f, midDb = 0.f, highDb = 0.f;   // -6..+6 each
  bool onMid = true, onSide = true;          // true,true = plain stereo; otherwise the filter runs in mid/side and only the chosen part is shaped
};

class Voicing {
 public:
  void prepare(double sr) { sr_ = sr > 8000.0 ? sr : 48000.0; fadeLen_ = std::max(1, int(0.012 * sr_)); cur_ = Bank(); prev_ = Bank(); fade_ = fadeLen_; st_ = Settings(); st_.amount = 0.f; design(cur_, st_); }
  void set(const Settings& in) {
    Settings s = in; s.amount = clampf(s.amount, 0.f, 1.f); s.lowDb = clampf(s.lowDb, -6.f, 6.f); s.midDb = clampf(s.midDb, -6.f, 6.f); s.highDb = clampf(s.highDb, -6.f, 6.f);
    if (s.amount == st_.amount && s.lowDb == st_.lowDb && s.midDb == st_.midDb && s.highDb == st_.highDb && s.onMid == st_.onMid && s.onSide == st_.onSide) return;
    prev_ = cur_; st_ = s; design(cur_, st_); fade_ = 0;
  }
  void process(float* l, float* r, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      double x0 = (l[i] == l[i] && std::fabs(l[i]) < 1e6f) ? double(l[i]) : 0.0, x1 = (r[i] == r[i] && std::fabs(r[i]) < 1e6f) ? double(r[i]) : 0.0;
      if (!cur_.on && !(fade_ < fadeLen_ && prev_.on)) { l[i] = float(x0); r[i] = float(x1); continue; }
      double a = x0, b = x1; const bool ms = !(st_.onMid && st_.onSide);
      if (ms) { a = 0.5 * (x0 + x1); b = 0.5 * (x0 - x1); }
      const bool d0 = !ms || st_.onMid, d1 = !ms || st_.onSide;
      double na = a, nb = b; run(cur_, na, nb, d0, d1);
      if (fade_ < fadeLen_) {
        double oa = a, ob = b; run(prev_, oa, ob, d0, d1); ++fade_; const double w = 0.5 - 0.5 * std::cos(3.14159265358979323846 * double(fade_) / double(fadeLen_));
        na = w * na + (1.0 - w) * oa; nb = w * nb + (1.0 - w) * ob;
      }
      if (ms) { x0 = na + nb; x1 = na - nb; } else { x0 = na; x1 = nb; }
      l[i] = float(x0); r[i] = float(x1);
    }
  }
  // Exact digital response of the current curve (what process() applies in plain stereo mode).
  std::complex<double> response(double f) const {
    if (!cur_.on) return std::complex<double>(1.0, 0.0);
    const std::complex<double> z = std::polar(1.0, -2.0 * 3.14159265358979323846 * f / sr_), z2 = z * z; std::complex<double> h(1.0, 0.0);
    for (int k = 0; k < 3; ++k) { const Bq& q = cur_.q[k]; h *= (q.b0 + q.b1 * z + q.b2 * z2) / (1.0 + q.a1 * z + q.a2 * z2); }
    return h;
  }
  bool bypassed() const { return !cur_.on; }
 private:
  struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s[2][2] = {}; };
  struct Bank { Bq q[3]; bool on = false; };
  static float clampf(float v, float lo, float hi) { return v != v ? 0.f : (v < lo ? lo : (v > hi ? hi : v)); }
  static void run(Bank& b, double& x0, double& x1, bool do0, bool do1) {
    if (!b.on) return;
    double* v[2] = {&x0, &x1}; const bool use[2] = {do0, do1};
    for (int c = 0; c < 2; ++c) {
      if (!use[c]) continue;
      double x = *v[c];
      for (int k = 0; k < 3; ++k) { Bq& q = b.q[k]; const double y = q.b0 * x + q.s[c][0]; q.s[c][0] = q.b1 * x - q.a1 * y + q.s[c][1]; q.s[c][1] = q.b2 * x - q.a2 * y; x = y; } *v[c] = x; }
  }
  void design(Bank& b, const Settings& s) {
    const double g[3] = {double(s.amount) * 1.0 + double(s.lowDb), double(s.amount) * 0.8 + double(s.midDb), double(s.amount) * 1.2 + double(s.highDb)};
    b.on = std::fabs(g[0]) > 1e-9 || std::fabs(g[1]) > 1e-9 || std::fabs(g[2]) > 1e-9;
    const double pi = 3.14159265358979323846;
    for (int k = 0; k < 3; ++k) {
      Bq& q = b.q[k]; const double st00 = q.s[0][0], st01 = q.s[0][1], st10 = q.s[1][0], st11 = q.s[1][1];
      const double A = std::pow(10.0, g[k] / 40.0); const double f0 = k == 0 ? 120.0 : (k == 1 ? 2000.0 : 8000.0);
      const double w0 = 2.0 * pi * std::min(f0, 0.45 * sr_) / sr_, cw = std::cos(w0), sw = std::sin(w0); double b0, b1, b2, a0, a1, a2;
      if (k == 1) { const double alpha = sw / (2.0 * 0.5); b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A; a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A; }
      else {
        const double alpha = sw / 2.0 * std::sqrt(2.0), sA = 2.0 * std::sqrt(A) * alpha;     // shelf slope S = 1
        if (k == 0) { b0 = A * ((A + 1) - (A - 1) * cw + sA); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sA); a0 = (A + 1) + (A - 1) * cw + sA; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sA; }
        else { b0 = A * ((A + 1) + (A - 1) * cw + sA); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sA); a0 = (A + 1) - (A - 1) * cw + sA; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sA; }
      }
      q.b0 = b0 / a0; q.b1 = b1 / a0; q.b2 = b2 / a0; q.a1 = a1 / a0; q.a2 = a2 / a0; q.s[0][0] = st00; q.s[0][1] = st01; q.s[1][0] = st10; q.s[1][1] = st11;
    }
  }
  double sr_ = 48000.0; int fadeLen_ = 576, fade_ = 576; Settings st_; Bank cur_, prev_;
};

}  // namespace voice
}  // namespace zerog
